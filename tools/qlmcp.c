/*
 * qlmcp.c - a debugger inside sQLux for tools/ql_mcp.py (make mcp; Development Kit for the Sinclair QL).
 *
 * tools/setup-linux.sh copies this file into src/sQLux/src; tools/patches/sqlux-qlshot.patch calls
 *   qlmcp_check()  from ExecuteLoop, before each instruction, while qlmcp_armed is set;
 *   qlmcp_poll()   from QLRun, between two steps of the emulation (also while the 68008 is in STOP);
 * qlshot.c calls qlmcp_init() from the SDL event loop (once) and qlmcp_frame() at every frame.
 * Without QLMCP_SOCK in the environment nothing of this is active.
 *
 * QLMCP_SOCK is the path of a Unix socket. One client at a time sends commands, one per line;
 * every answer is "ok" or "err <text>", then lines of data, then a line ".":
 *   status                    state, why it stopped, pc, frames, instructions
 *   regs                      d0-d7 a0-a7 usp ssp sr pc (only while stopped)
 *   setreg NAME HEX           d0-d7 a0-a7 usp ssp sr pc (only while stopped)
 *   peek ADDR LEN             hex bytes, "--" for the I/O area $18000-$1BFFF (not read: side effects)
 *   poke ADDR HEX             write bytes (RAM and ROM areas; not the I/O area)
 *   pause                     stop between two instructions (answers when stopped, at most 1 s)
 *   cont                      run on (a breakpoint at the current pc is passed)
 *   step N                    execute N instructions, then stop (answers when stopped)
 *   frames N                  run N frames, then stop (answers at once)
 *   wait MS                   wait until stopped, at most MS milliseconds (answers the state)
 *   bp add ADDR | bp del ADDR | bp clear | bp list
 *   watch add ADDR SIZE       stop after an instruction changed the byte/word/long at ADDR
 *   watch del ADDR | watch clear
 *   keys SCRIPT               keys as in make shot's KEYS (type TEXT; key NAME; wait N), played by qlshot
 *   keysbusy                  1 while keys are still being typed
 *   shot PATH                 the screen as PNG
 *   save PATH                 the whole QL into a file (only while stopped)
 *   load PATH                 back to it (only while stopped); breakpoints and watches stay
 *   reset                     reset the QL (and run on)
 *   quit                      end sQLux
 * Addresses and values are hex (with or without $ or 0x).
 * When a client disconnects, its breakpoints and watches are deleted and a stopped QL runs on.
 */
#include <SDL.h>
#include <errno.h>
#include <signal.h>
#include <stdarg.h>
#include <stdbool.h>      /* before C23 (Apple's clang, GCC 14) bool is no keyword */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

#include "QL68000.h"
#include "memaccess.h"
#include "QL_screen.h"
#include "QFilesPriv.h"
#include "emudisk.h"
#include "driver.h"

extern uint32_t mem_limit;              /* memaccess.c */
extern uint64_t ql_total_instructions;  /* iexl_general.c */
extern void emulatorRequestReset(void); /* unixstuff.c */
int qlshot_png(const char *name);        /* qlshot.c */
void qlshot_keys(const char *script);
int qlshot_keys_busy(void);
int qlshot_frames(void);
void ql_ipc_state(int32_t *s, int set);                         /* general.c, the kit's patch */
void ql_frame_state(int64_t *elapsed, int32_t *sync, int set);  /* unixstuff.c, the kit's patch */
void ql_hw_reset(void);
void ql_update_ipl(void);
void KillSound(void);
extern int display_mode;
extern volatile bool is_display_blank;
extern struct DRV Drivers[];
void CloseAllMdvFiles(short drive, int filesys);

volatile int qlmcp_armed;               /* read by ExecuteLoop before each instruction */

#define MAXBP 32
#define MAXW 8
static uint32_t bp[MAXBP];
static int nbp;
static struct { uint32_t addr; int size; uint32_t val; } wt[MAXW];
static int nwt;

static SDL_mutex *mx;
static SDL_cond *cv;
static int active;
static volatile int halted;             /* the emulation thread waits in qlmcp_poll */
static volatile int halt_req;           /* stop at the next instruction: 1 pause, 2 frames */
static char reason[160] = "running";
static uint32_t skip_pc = UINT32_MAX;   /* pass a breakpoint here once (after cont/step) */
static long steps_left = -1;            /* step N: instructions still to execute */
static long frames_left = -1;           /* frames N */
static uint32_t last_pc;                /* the pc of the instruction before */

/* a command for the emulation thread: the client thread waits until it is done */
static char cmd[4096];
static char *out;
static size_t out_len, out_cap;
static volatile int cmd_pending, cmd_done;

static uint32_t cur_pc(void) { return (uint32_t)((uint8_t *)pc - (uint8_t *)memBase); }

static void rearm(void)
{
	qlmcp_armed = nbp || nwt || halt_req || cmd_pending || steps_left >= 0 || skip_pc != UINT32_MAX;
}

static void say(const char *fmt, ...)
{
	va_list ap;
	char line[1024];
	va_start(ap, fmt);
	int n = vsnprintf(line, sizeof line, fmt, ap);
	va_end(ap);
	if (n < 0)
		return;
	if (n >= (int)sizeof line)
		n = sizeof line - 1;
	if (out_len + n + 1 >= out_cap) {
		out_cap = (out_len + n + 1) * 2 + 4096;
		out = realloc(out, out_cap);
	}
	memcpy(out + out_len, line, n);
	out_len += n;
	out[out_len] = 0;
}

static int is_io(uint32_t a) { return a >= QL_INTERNAL_IO_BASE && a < QL_INTERNAL_IO_BASE + QL_INTERNAL_IO_SIZE; }
static int byte_at(uint32_t a)
{
	if (a >= mem_limit || is_io(a))
		return -1;
	return ((uint8_t *)memBase)[a];
}
static uint32_t value_at(uint32_t a, int size)
{
	uint32_t v = 0;
	for (int i = 0; i < size; i++)
		v = v << 8 | (uint8_t)byte_at(a + i);
	return v;
}

static void stop_here(const char *fmt, ...)
{
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(reason, sizeof reason, fmt, ap);
	va_end(ap);
	halt_req = 0;
	steps_left = -1;
	frames_left = -1;
	halted = 1;
}

/* ---- commands, run on the emulation thread */
static const char *regname[] = { "d0", "d1", "d2", "d3", "d4", "d5", "d6", "d7",
				 "a0", "a1", "a2", "a3", "a4", "a5", "a6", "a7" };

static void state(void)
{
	say("state %s\n", halted ? "stopped" : "running");
	say("reason %s\n", reason);
	say("pc %06x\n", cur_pc());
	say("frames %d\n", qlshot_frames());
	say("instructions %llu\n", (unsigned long long)ql_total_instructions);
	say("cpu %s\n", stopped ? "STOP (waits for an interrupt)" : "runs");
}

/* freeze and restore: a head of lines "NAME HEX", then the memory from 0 to RAMTOP. Everything that belongs to the QL is in there;
 * what sQLux holds for it (open files, the serial line) is not.
 *
 * sQLux keeps addresses of its own in the channel blocks of the files and of its devices (SER, PAR ...). They are good only in the
 * same sQLux while the channel is open, so a state comes back only when its channels are open now too. Files that were opened after
 * the freeze are closed. */
#define FILE_ID 0x28b07ae4	/* QL_files.c: MDV_ID */
#define CHANNELS 64
struct chan { uint32_t at, id; void *host; };

/* the files and the devices of sQLux that are open in this memory; QDOS's channel table: Technical Guide p.166 */
static int channels(uint8_t *m, struct chan *c)
{
	int n = 0;
	uint32_t base = RL(m + ql_sysvars + 0x78), top = RL(m + ql_sysvars + 0x7c);
	if (base < 0x20000 || top < base || top > (uint32_t)RTOP - 4 || top - base > 4096)
		return 0;
	for (uint32_t p = base; p < top && n < CHANNELS; p += 4) {
		uint32_t a = RL(m + p);
		if ((a & 1) || a < 0x20000 || a > (uint32_t)RTOP - 256)
			continue;
		uint8_t *f = m + a + 0x1e;	/* QL_files.c: MacFile() */
		if ((uint32_t)GET_ID(f) == FILE_ID && GET_OPEN(f))
			c[n++] = (struct chan){ a, FILE_ID, GET_FCB(f) };
		else if ((uint32_t)DGET_ID(m + a) == DRV_ID)
			c[n++] = (struct chan){ a, DRV_ID, DGET_PRIV(m + a) };
	}
	return n;
}

static uint32_t this_sqlux(void)
{
	static uint32_t t;
	if (!t)
		t = ((uint32_t)SDL_GetPerformanceCounter() ^ (uint32_t)getpid() << 16) | 1;
	return t;
}

/* are the state's channels open now? NULL, or why not */
static const char *channels_fit(uint8_t *m, uint32_t whose)
{
	static struct chan was[CHANNELS], now[CHANNELS];
	int files = 0, nw = channels(m, was), nn = channels((uint8_t *)memBase, now);
	for (int i = 0; i < nw; i++) {
		int j = 0;
		while (j < nn && memcmp(&was[i], &now[j], sizeof was[i]))
			j++;
		files += was[i].id == FILE_ID;
		if (j == nn || whose != this_sqlux())
			return was[i].id == FILE_ID ? "a file was open when this state was saved, and it is closed now" :
				"a device of sQLux (SER, PAR ...) was open when this state was saved, and it is closed now";
	}
	for (int j = 0; j < nn; j++) {
		int i = 0;
		while (i < nw && memcmp(&was[i], &now[j], sizeof was[i]))
			i++;
		if (i < nw)
			continue;
		if (now[j].id != FILE_ID)
			return "a device of sQLux (SER, PAR ...) has been opened since: end the program that uses it";
		if (files)
			return "another file has been opened since: end the program that uses it";
	}
	return NULL;
}

static const char state_mark[] = "RETROWORKBENCH-SQLUX-STATE 1\n";

static int state_save(const char *path)
{
	int32_t ipc[6], sync;
	int64_t elapsed;
	FILE *f = fopen(path, "wb");
	if (!f)
		return -1;
	ql_ipc_state(ipc, 0);
	ql_frame_state(&elapsed, &sync, 0);
	fprintf(f, "%s", state_mark);
	for (int i = 0; i < 16; i++)
		fprintf(f, "%s %x\n", regname[i], (uint32_t)reg[i]);
	fprintf(f, "usp %x\nssp %x\nsr %x\npc %x\n", (uint32_t)usp, (uint32_t)ssp, (uint16_t)GetSR(), cur_pc());
	fprintf(f, "stop %x\ndotrace %x\nint %x\n", stopped, doTrace, theInt & 0xff);
	for (int i = 0; i < 6; i++)
		fprintf(f, "ipc%d %x\n", i, (uint32_t)ipc[i]);
	fprintf(f, "elapsed %x\nsync %x\n", (uint32_t)elapsed, sync);
	fprintf(f, "mode %x\nblank %x\nscrlo %x\nscrhi %x\n", display_mode, is_display_blank, (uint32_t)qlscreen.qm_lo, (uint32_t)qlscreen.qm_hi);
	for (int i = 0; i < MAXDEV; i++)
		fprintf(f, "file%d %x\n", i, qdevs[i].ref);
	for (int i = 0; Drivers[i].open && i < 16; i++)
		fprintf(f, "driver%d %x\n", i, (uint32_t)Drivers[i].ref);
	fprintf(f, "sqlux %x\n", this_sqlux());
	fprintf(f, "ramtop %x\n\n", (uint32_t)RTOP);
	int bad = fwrite(memBase, 1, RTOP, f) != (size_t)RTOP;
	return fclose(f) || bad ? -1 : 0;
}

#define HEADS 80
static struct { char name[12]; uint32_t v; } head[HEADS];
static uint32_t head_of(const char *name, int *missing)
{
	for (int i = 0; i < HEADS; i++)
		if (!strcmp(head[i].name, name))
			return head[i].v;
	*missing = 1;
	return 0;
}

/* NULL, or why not; until all of it has been looked at nothing changes */
static const char *state_load(const char *path)
{
	static char why[80];
	char line[80];
	int n = 0, missing = 0;
	FILE *f = fopen(path, "rb");
	if (!f)
		return "no such file";
	memset(head, 0, sizeof head);
	if (!fgets(line, sizeof line, f) || strcmp(line, state_mark)) {
		fclose(f);
		return "no state file of this sQLux";
	}
	while (fgets(line, sizeof line, f) && line[0] != '\n')
		if (n < HEADS && sscanf(line, "%11s %x", head[n].name, &head[n].v) == 2)
			n++;
	uint32_t v[16];
	for (int i = 0; i < 16; i++)
		v[i] = head_of(regname[i], &missing);
	uint32_t susp = head_of("usp", &missing), sssp = head_of("ssp", &missing), sr = head_of("sr", &missing);
	uint32_t spc = head_of("pc", &missing), top = head_of("ramtop", &missing), stop = head_of("stop", &missing);
	uint32_t dotrace = head_of("dotrace", &missing), ints = head_of("int", &missing);
	uint32_t mode = head_of("mode", &missing), blank = head_of("blank", &missing), lo = head_of("scrlo", &missing), hi = head_of("scrhi", &missing);
	int64_t elapsed = head_of("elapsed", &missing);
	int32_t sync = (int32_t)head_of("sync", &missing), ipc[6];
	for (int i = 0; i < 6; i++) {
		snprintf(line, sizeof line, "ipc%d", i);
		ipc[i] = (int32_t)head_of(line, &missing);
	}
	const char *no = missing ? "no whole state file" : NULL;
	if (!no && top != (uint32_t)RTOP) {
		snprintf(why, sizeof why, "that QL had %u KB up to RAMTOP, this one has %u KB", top >> 10, (uint32_t)RTOP >> 10);
		no = why;
	}
	uint8_t *m = no ? NULL : malloc(top);
	if (!no && (!m || fread(m, 1, top, f) != top))
		no = "no whole state file";
	else if (!no && memcmp(m, memBase, QL_INTERNAL_IO_BASE))
		no = "that QL had another ROM";
	fclose(f);
	if (!no)
		no = channels_fit(m, head_of("sqlux", &missing));
	uint32_t refs[MAXDEV], drefs[16];
	for (int i = 0; i < MAXDEV; i++) {
		snprintf(line, sizeof line, "file%d", i);
		refs[i] = head_of(line, &missing);
	}
	for (int i = 0; Drivers[i].open && i < 16; i++) {
		snprintf(line, sizeof line, "driver%d", i);
		drefs[i] = head_of(line, &missing);
	}
	if (!no && missing)
		no = "no whole state file";
	if (no) {
		free(m);
		return no;
	}
	struct chan was[CHANNELS];
	int files = 0;
	for (int i = channels(m, was); i-- > 0;)
		files += was[i].id == FILE_ID;
	for (int fs = 0; !files && fs < MAXDEV; fs++)
		for (short d = 0; qdevs[fs].qname && d < 8; d++)
			CloseAllMdvFiles(d, fs);
	for (int i = 0; i < MAXDEV; i++)
		qdevs[i].ref = (int)refs[i];
	for (int i = 0; Drivers[i].open && i < 16; i++)
		Drivers[i].ref = (w32)drefs[i];
	memcpy(memBase, m, top);
	free(m);
	KillSound();
	ql_hw_reset();
	/* the flags without PutSR, which would let an interrupt in at once */
	for (int i = 0; i < 16; i++)
		reg[i] = v[i];
	usp = susp;
	ssp = sssp;
	iMask = sr >> 8 & 7;
	trace = (sr & 0x8000) != 0;
	supervisor = (sr & 0x2000) != 0;
	xflag = (sr & 16) != 0;
	negative = (sr & 8) != 0;
	zero = (sr & 4) != 0;
	overflow = (sr & 2) != 0;
	carry = (sr & 1) != 0;
	exception = 0;
	badCodeAddress = false;
	SetPC(spc);
	stopped = stop;
	doTrace = dotrace;
	theInt = ints;
	ql_ipc_state(ipc, 1);
	ql_update_ipl();
	display_mode = mode;
	is_display_blank = blank;
	qlscreen.qm_lo = lo;
	qlscreen.qm_hi = hi;
	ql_frame_state(&elapsed, &sync, 1);
	extraFlag = false;
	nInst = nInst2 = 0;
	for (int i = 0; i < nwt; i++)
		wt[i].val = value_at(wt[i].addr, wt[i].size);
	skip_pc = UINT32_MAX;
	last_pc = spc;
	snprintf(reason, sizeof reason, "restored");
	return NULL;
}

static void resume(void)
{
	skip_pc = cur_pc();
	halted = 0;
	snprintf(reason, sizeof reason, "running");
}

static int run_command(char *c)
{
	char *arg = strchr(c, ' ');
	if (arg)
		*arg++ = 0;
	else
		arg = c + strlen(c);

	if (!strcmp(c, "status")) {
		say("ok\n");
		state();
	} else if (!strcmp(c, "regs")) {
		if (!halted)
			return say("err running - pause first\n"), 0;
		say("ok\n");
		for (int i = 0; i < 16; i++)
			say("%s %08x\n", regname[i], reg[i]);
		say("usp %08x\nssp %08x\n", supervisor ? usp : reg[15], supervisor ? reg[15] : ssp);
		say("sr %04x\npc %06x\n", (uint16_t)GetSR(), cur_pc());
	} else if (!strcmp(c, "setreg")) {
		char name[8];
		unsigned long v;
		if (!halted)
			return say("err running - pause first\n"), 0;
		if (sscanf(arg, "%7s %lx", name, &v) != 2)
			return say("err setreg NAME HEX\n"), 0;
		int done = 0;
		for (int i = 0; i < 16; i++)
			if (!strcmp(name, regname[i]))
				reg[i] = v, done = 1;
		if (!strcmp(name, "pc"))
			SetPC(v), done = 1;
		if (!strcmp(name, "sr"))
			PutSR(v), done = 1;
		if (!strcmp(name, "usp")) {
			if (supervisor) usp = v; else reg[15] = v;
			done = 1;
		}
		if (!strcmp(name, "ssp")) {
			if (supervisor) reg[15] = v; else ssp = v;
			done = 1;
		}
		if (!done)
			return say("err no register %s\n", name), 0;
		say("ok\n");
	} else if (!strcmp(c, "peek")) {
		unsigned long a, n;
		if (sscanf(arg, "%lx %lx", &a, &n) != 2 || n > 0x10000)
			return say("err peek ADDR LEN (hex, at most 10000)\n"), 0;
		say("ok\n");
		for (unsigned long i = 0; i < n; i++) {
			int b = byte_at(a + i);
			if (b < 0)
				say("--");
			else
				say("%02x", b);
		}
		say("\n");
	} else if (!strcmp(c, "poke")) {
		unsigned long a;
		int k = 0;
		if (sscanf(arg, "%lx %n", &a, &k) != 1)
			return say("err poke ADDR HEX\n"), 0;
		const char *h = arg + k;
		int n = 0;
		while (h[0] && h[1]) {
			unsigned b;
			if (*h == ' ') { h++; continue; }
			if (sscanf(h, "%2x", &b) != 1)
				return say("err bad hex at '%s'\n", h), 0;
			if (a + n >= mem_limit || is_io(a + n))
				return say("err $%lx: not RAM/ROM\n", a + n), 0;
			((uint8_t *)memBase)[a + n] = b;
			n++;
			h += 2;
		}
		say("ok\n%d bytes\n", n);
	} else if (!strcmp(c, "pause")) {
		if (!halted)
			stop_here("pause");
		say("ok\n");
		state();
	} else if (!strcmp(c, "cont")) {
		if (halted)
			resume();
		say("ok\n");
	} else if (!strcmp(c, "step")) {
		long n = atol(arg);
		if (!halted)
			return say("err running - pause first\n"), 0;
		resume();
		steps_left = n > 0 ? n : 1;
		say("ok\n");
	} else if (!strcmp(c, "frames")) {
		long n = atol(arg);
		frames_left = n > 0 ? n : 1;
		if (halted)
			resume();
		say("ok\n");
	} else if (!strcmp(c, "bp") || !strcmp(c, "watch")) {
		char sub[8];
		unsigned long a = 0;
		int size = 1;
		int na = sscanf(arg, "%7s %lx %d", sub, &a, &size);
		if (na < 1)
			return say("err %s add|del|clear|list\n", c), 0;
		int w = c[0] == 'w';
		if (!strcmp(sub, "add") && na >= 2) {
			if (w) {
				if (nwt == MAXW)
					return say("err at most %d watches\n", MAXW), 0;
				if (size != 1 && size != 2 && size != 4)
					return say("err size 1, 2 or 4\n"), 0;
				wt[nwt].addr = a;
				wt[nwt].size = size;
				wt[nwt].val = value_at(a, size);
				nwt++;
			} else {
				if (nbp == MAXBP)
					return say("err at most %d breakpoints\n", MAXBP), 0;
				bp[nbp++] = a;
			}
		} else if (!strcmp(sub, "del") && na >= 2) {
			int found = 0;
			if (w) {
				for (int i = 0; i < nwt; i++)
					if (wt[i].addr == a)
						wt[i--] = wt[--nwt], found = 1;
			} else {
				for (int i = 0; i < nbp; i++)
					if (bp[i] == a)
						bp[i--] = bp[--nbp], found = 1;
			}
			if (!found)
				return say("err none at %lx\n", a), 0;
		} else if (!strcmp(sub, "clear")) {
			if (w) nwt = 0; else nbp = 0;
		} else if (strcmp(sub, "list")) {
			return say("err %s add|del|clear|list\n", c), 0;
		}
		say("ok\n");
		for (int i = 0; i < nbp; i++)
			say("bp %06x\n", bp[i]);
		for (int i = 0; i < nwt; i++)
			say("watch %06x %d\n", wt[i].addr, wt[i].size);
	} else if (!strcmp(c, "save") || !strcmp(c, "load")) {
		const char *no;
		if (!halted)
			return say("err running - pause first\n"), 0;
		no = c[0] == 's' ? (state_save(arg) ? "the file cannot be written" : NULL) : state_load(arg);
		if (no)
			return say("err %s\n", no), 0;
		say("ok\n");
		state();
	} else if (!strcmp(c, "reset")) {
		emulatorRequestReset();
		if (halted)
			resume();
		say("ok\n");
	} else {
		say("err unknown command '%s'\n", c);
	}
	return 0;
}

/* emulation thread: a command waiting? */
static void serve(void)
{
	if (!cmd_pending)
		return;
	SDL_LockMutex(mx);
	out_len = 0;
	run_command(cmd);
	cmd_pending = 0;
	cmd_done = 1;
	rearm();
	SDL_CondBroadcast(cv);
	SDL_UnlockMutex(mx);
}

/* ExecuteLoop, before the instruction at pc: 1 = stop */
int qlmcp_check(void)
{
	uint32_t p = cur_pc();
	if (cmd_pending)
		serve();
	if (halted)
		return 1;
	if (halt_req) {
		stop_here(halt_req == 2 ? "frames" : "pause");
		goto stopped;
	}
	for (int i = 0; i < nwt; i++) {
		uint32_t v = value_at(wt[i].addr, wt[i].size);
		if (v != wt[i].val) {
			stop_here("watch %06x: %0*x -> %0*x (by the instruction at $%06X)", wt[i].addr,
				  wt[i].size * 2, wt[i].val, wt[i].size * 2, v, last_pc);
			wt[i].val = v;
			goto stopped;
		}
	}
	/* the first instruction after cont/step passes a breakpoint at its own address */
	int pass = p == skip_pc;
	skip_pc = UINT32_MAX;
	if (!pass) {
		for (int i = 0; i < nbp; i++)
			if (bp[i] == p) {
				stop_here("breakpoint %06x", p);
				goto stopped;
			}
	}
	if (steps_left >= 0 && steps_left-- == 0) {
		stop_here("step");
		goto stopped;
	}
	last_pc = p;
	rearm();
	return 0;
stopped:
	rearm();
	SDL_LockMutex(mx);
	SDL_CondBroadcast(cv);
	SDL_UnlockMutex(mx);
	return 1;
}

/* QLRun, between two steps: commands; while stopped, wait here */
void qlmcp_poll(void)
{
	if (!active)
		return;
	serve();
	if (halt_req && !halted) {
		stop_here(halt_req == 2 ? "frames" : "pause (the 68008 was in STOP)");
		rearm();
		SDL_LockMutex(mx);
		SDL_CondBroadcast(cv);
		SDL_UnlockMutex(mx);
	}
	/* only a command that lets the QL run ends this loop: one more turn of QLRun while stopped would let an
	 * interrupt in, and the pc would move */
	while (halted) {
		SDL_LockMutex(mx);
		if (halted && !cmd_pending)
			SDL_CondWaitTimeout(cv, mx, 100);
		SDL_UnlockMutex(mx);
		serve();
	}
	/* watches: the value as it is now, so that changes while stopped do not count */
	for (int i = 0; i < nwt; i++)
		wt[i].val = value_at(wt[i].addr, wt[i].size);
}

/* emulation thread, a new frame */
void qlmcp_frame(void)
{
	if (active && frames_left > 0 && --frames_left == 0) {
		halt_req = 2;
		frames_left = -1;
		rearm();
	}
}

/* ---- the socket (its own thread) */
static int wait_halted(int ms)
{
	uint32_t end = SDL_GetTicks() + ms;
	SDL_LockMutex(mx);
	while (!halted && SDL_GetTicks() < end)
		SDL_CondWaitTimeout(cv, mx, 20);
	SDL_UnlockMutex(mx);
	return halted;
}

/* hand a command to the emulation thread and wait for its answer */
static void ask(const char *c)
{
	SDL_LockMutex(mx);
	snprintf(cmd, sizeof cmd, "%s", c);
	cmd_done = 0;
	cmd_pending = 1;
	qlmcp_armed = 1;
	SDL_CondBroadcast(cv);
	uint32_t end = SDL_GetTicks() + 2000;
	while (!cmd_done && SDL_GetTicks() < end)
		SDL_CondWaitTimeout(cv, mx, 20);
	if (!cmd_done) {
		cmd_pending = 0;
		out_len = 0;
		say("err the emulation does not answer\n");
	}
	SDL_UnlockMutex(mx);
}

static void reply(int fd, const char *s)
{
	size_t n = strlen(s);
	while (n) {
		ssize_t k = write(fd, s, n);
		if (k <= 0)
			return;
		s += k;
		n -= k;
	}
}

static void client(int fd)
{
	char line[sizeof cmd];
	size_t n = 0;
	for (;;) {
		char ch;
		ssize_t k = read(fd, &ch, 1);
		if (k <= 0)
			return;
		if (ch == '\r')
			continue;
		if (ch != '\n') {
			if (n < sizeof line - 1)
				line[n++] = ch;
			continue;
		}
		line[n] = 0;
		n = 0;
		char *c = line;
		char *res = NULL;
		if (!strncmp(c, "keys ", 5)) {
			qlshot_keys(c + 5);
			res = strdup("ok\n");
		} else if (!strcmp(c, "keysbusy")) {
			res = strdup(qlshot_keys_busy() ? "ok\n1\n" : "ok\n0\n");
		} else if (!strncmp(c, "shot ", 5)) {
			res = strdup(qlshot_png(c + 5) ? "err cannot write the PNG\n" : "ok\n");
		} else if (!strncmp(c, "wait ", 5)) {
			wait_halted(atoi(c + 5));
			ask("status");
		} else if (!strcmp(c, "pause")) {
			halt_req = 1;
			qlmcp_armed = 1;
			wait_halted(1000);
			ask("status");
		} else if (!strncmp(c, "step", 4)) {
			ask(c);
			if (!strncmp(out, "ok", 2)) {
				wait_halted(2000);
				ask("status");
			}
		} else if (!strcmp(c, "quit")) {
			reply(fd, "ok\n.\n");
			fflush(stdout);
			_exit(0);
		} else {
			ask(c);
		}
		if (res) {
			reply(fd, res);
			free(res);
		} else {
			SDL_LockMutex(mx);
			res = strdup(out ? out : "err\n");
			SDL_UnlockMutex(mx);
			reply(fd, res);
			free(res);
		}
		reply(fd, ".\n");
	}
}

static int server(void *path)
{
	int s = socket(AF_UNIX, SOCK_STREAM, 0);
	struct sockaddr_un a = { .sun_family = AF_UNIX };
	snprintf(a.sun_path, sizeof a.sun_path, "%s", (const char *)path);
	unlink(a.sun_path);
	mode_t um = umask(077);         /* the socket: owner only */
	int bad = s < 0 || bind(s, (struct sockaddr *)&a, sizeof a) || listen(s, 1);
	umask(um);
	if (bad) {
		fprintf(stderr, "qlmcp: socket %s: %s\n", a.sun_path, strerror(errno));
		return 1;
	}
	printf("qlmcp: listening on %s\n", a.sun_path);
	fflush(stdout);
	for (;;) {
		int fd = accept(s, NULL, NULL);
		if (fd < 0)
			continue;
		client(fd);
		close(fd);
		/* the agent has gone: no breakpoints left behind, a stopped QL runs on */
		ask("bp clear");
		ask("watch clear");
		ask("cont");
	}
	return 0;
}

/* SDL event loop (main thread), once */
void qlmcp_init(void)
{
	const char *path = getenv("QLMCP_SOCK");
	if (!path || !*path)
		return;
	signal(SIGPIPE, SIG_IGN);
	mx = SDL_CreateMutex();
	cv = SDL_CreateCond();
	active = 1;
	if (getenv("QLMCP_HALT")) {      /* stop before the first instruction (QLMCP_HALT=1) */
		halt_req = 1;
		rearm();
	}
	SDL_CreateThread(server, "qlmcp", strdup(path));
}

/*
 * qlshot.c - headless runs of sQLux for `make shot` (Development Kit for the Sinclair QL and FujiNet).
 *
 * tools/setup-linux.sh copies this file into src/sQLux/src and applies tools/patches/sqlux-qlshot.patch,
 * which calls qlshot_frame_start() from QLSDLFrameStart (emulation thread, once per emulated frame)
 * and qlshot_tick() from the SDL event loop (main thread). Without QLSHOT_OUT in the environment
 * both do nothing, so the same binary is the normal emulator for `make run`.
 *
 *   QLSHOT_OUT     output prefix: <prefix>.png (the screen at the end), <prefix>.peek (PEEK dump)
 *   QLSHOT_FRAMES  emulated frames to run (50 = 1 s with PAL), default 500
 *   QLSHOT_KEYS    script, commands separated by ';' (\; = a ';' in the text):
 *                    wait N        wait N frames (wait Nms: N milliseconds)
 *                    type TEXT     type TEXT (US layout, upper case and symbols with SHIFT; \n = ENTER)
 *                    key NAME      press one key: RETURN ENTER SPACE ESC TAB UP DOWN LEFT RIGHT
 *                                  F1..F5 BACKSPACE, a single character, or CTRL+x / ALT+x / SHIFT+x
 *                    joy DIR       joystick CTL1, which the QL wires into the keyboard matrix as the
 *                                  cursor keys and SPACE: up down left right fire
 *                    shot NAME     write the screen now to <prefix>-NAME.png
 *                  wait, type, key and joy are the key script core every kit of the family understands.
 *   QLSHOT_PEEK    addr:len (C syntax, e.g. 0x28000:64) - hex dump of QL memory at the end
 *
 * Every key is held 2 frames and released for 2 frames (the 8049 IPC scans the keyboard each frame).
 *
 * For make mcp (tools/qlmcp.c, QLMCP_SOCK) the same key player types the keys the debugger gets
 * (qlshot_keys), qlshot_png writes its screenshots, and qlmcp_init/qlmcp_frame are called from here.
 */
#include <SDL.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "QL_screen.h"
#include "memaccess.h"

void QLSDProcessKey(SDL_Keysym *keysym, int pressed);
void QLSDLWritePixels(uint32_t *pixelPtr32);

#define HOLD 2

static volatile int frame;            /* emulated frames since start */
static int active = -1;               /* -1 not checked yet, 0 off, 1 on */
static const char *out, *script, *peek;
static int frames_end = 500;
static const char *pos;               /* next command in script */
static int busy_until;                /* frame at which the current step is done */

/* the current typed key sequence: up to 64 (sym, mods) pairs pressed one after the other */
static struct { SDL_Keycode sym; int mods; } seq[256];
static int seq_n, seq_i, seq_phase;   /* phase 0 = press next, 1 = release */

static const char *mcp_script;        /* keys from qlmcp (copy), NULL = none */
static char *mcp_next;                /* the next script, handed over by qlmcp's thread */
static SDL_SpinLock mcp_lock;

void qlmcp_init(void);
void qlmcp_frame(void);

void qlshot_frame_start(void) { frame++; qlmcp_frame(); }
int qlshot_frames(void) { return frame; }

/* ---- PNG writer (stored deflate blocks, no zlib needed) */
static uint32_t crc_table[256];
static uint32_t crc(uint32_t c, const uint8_t *p, size_t n)
{
	if (!crc_table[1])
		for (uint32_t i = 0; i < 256; i++) {
			uint32_t k = i;
			for (int j = 0; j < 8; j++)
				k = k & 1 ? 0xedb88320u ^ (k >> 1) : k >> 1;
			crc_table[i] = k;
		}
	c = ~c;
	while (n--)
		c = crc_table[(c ^ *p++) & 0xff] ^ (c >> 8);
	return ~c;
}
static void be32(uint8_t *p, uint32_t v) { p[0] = v >> 24; p[1] = v >> 16; p[2] = v >> 8; p[3] = v; }
static void chunk(FILE *f, const char *type, const uint8_t *data, uint32_t len)
{
	uint8_t b[4];
	be32(b, len); fwrite(b, 1, 4, f);
	uint32_t c = crc(0, (const uint8_t *)type, 4);
	c = crc(c, data, len);
	fwrite(type, 1, 4, f);
	if (len)
		fwrite(data, 1, len, f);
	be32(b, c); fwrite(b, 1, 4, f);
}

static int write_png(const char *name)
{
	int w = qlscreen.xres, h = qlscreen.yres;
	uint32_t *px = calloc((size_t)w * h, 4);
	size_t raw_len = (size_t)h * (1 + w * 3);
	uint8_t *raw = malloc(raw_len);
	size_t nblk = (raw_len + 65534) / 65535;
	uint8_t *z = malloc(2 + raw_len + nblk * 5 + 4);
	if (!px || !raw || !z)
		return -1;
	QLSDLWritePixels(px);           /* RGBA32: bytes R G B A */
	uint8_t *r = raw;
	for (int y = 0; y < h; y++) {
		*r++ = 0;
		const uint8_t *s = (const uint8_t *)(px + (size_t)y * w);
		for (int x = 0; x < w; x++, s += 4) {
			*r++ = s[0]; *r++ = s[1]; *r++ = s[2];
		}
	}
	size_t zl = 0;
	z[zl++] = 0x78; z[zl++] = 0x01;
	uint32_t a = 1, b = 0;
	for (size_t off = 0; off < raw_len; off += 65535) {
		size_t n = raw_len - off < 65535 ? raw_len - off : 65535;
		z[zl++] = off + n >= raw_len;
		z[zl++] = n; z[zl++] = n >> 8; z[zl++] = ~n; z[zl++] = (~n) >> 8;
		memcpy(z + zl, raw + off, n); zl += n;
		for (size_t i = 0; i < n; i++) {
			a = (a + raw[off + i]) % 65521;
			b = (b + a) % 65521;
		}
	}
	be32(z + zl, (b << 16) | a); zl += 4;

	FILE *f = fopen(name, "wb");
	if (!f)
		return -1;
	uint8_t ihdr[13];
	be32(ihdr, w); be32(ihdr + 4, h);
	ihdr[8] = 8; ihdr[9] = 2; ihdr[10] = ihdr[11] = ihdr[12] = 0;
	fwrite("\x89PNG\r\n\x1a\n", 1, 8, f);
	chunk(f, "IHDR", ihdr, 13);
	chunk(f, "IDAT", z, zl);
	chunk(f, "IEND", NULL, 0);
	fclose(f);
	free(px); free(raw); free(z);
	printf("qlshot: frame %d: %s (%dx%d)\n", frame, name, w, h);
	return 0;
}

/* ---- keys: US layout (KBD = US) */
static const char shifted[] = "~`!1@2#3$4%5^6&7*8(9)0_-+={[}]|\\:;\"'<,>.?/";

static void seq_add(SDL_Keycode sym, int mods)
{
	if (seq_n < (int)(sizeof seq / sizeof seq[0])) {
		seq[seq_n].sym = sym;
		seq[seq_n].mods = mods;
		seq_n++;
	}
}

static void add_char(char c)
{
	if (c >= 'A' && c <= 'Z') {
		seq_add(c - 'A' + 'a', KMOD_LSHIFT);
		return;
	}
	for (const char *p = shifted; *p; p += 2)
		if (*p == c) {
			seq_add(p[1], KMOD_LSHIFT);
			return;
		}
	seq_add((unsigned char)c, 0);
}

static SDL_Keycode key_name(const char *n)
{
	static const struct { const char *n; SDL_Keycode k; } t[] = {
		{ "RETURN", SDLK_RETURN }, { "ENTER", SDLK_RETURN }, { "SPACE", SDLK_SPACE },
		{ "ESC", SDLK_ESCAPE }, { "TAB", SDLK_TAB }, { "UP", SDLK_UP }, { "DOWN", SDLK_DOWN },
		{ "LEFT", SDLK_LEFT }, { "RIGHT", SDLK_RIGHT }, { "F1", SDLK_F1 }, { "F2", SDLK_F2 },
		{ "F3", SDLK_F3 }, { "F4", SDLK_F4 }, { "F5", SDLK_F5 }, { "BACKSPACE", SDLK_BACKSPACE },
	};
	for (size_t i = 0; i < sizeof t / sizeof t[0]; i++)
		if (!strcasecmp(n, t[i].n))
			return t[i].k;
	return n[0] && !n[1] ? (SDL_Keycode)(unsigned char)n[0] : 0;
}

static void mod_key(SDL_Keycode sym, int pressed)
{
	SDL_Keysym k = { 0 };
	k.sym = sym;
	QLSDProcessKey(&k, pressed);
}

static void press(int i, int pressed)
{
	int m = seq[i].mods;
	SDL_Keysym k = { 0 };
	k.sym = seq[i].sym;
	k.mod = m;
	if (pressed) {
		if (m & KMOD_LSHIFT) mod_key(SDLK_LSHIFT, 1);
		if (m & KMOD_LCTRL)  mod_key(SDLK_LCTRL, 1);
		if (m & KMOD_LALT)   mod_key(SDLK_LALT, 1);
		QLSDProcessKey(&k, 1);
	} else {
		QLSDProcessKey(&k, 0);
		if (m & KMOD_LALT)   mod_key(SDLK_LALT, 0);
		if (m & KMOD_LCTRL)  mod_key(SDLK_LCTRL, 0);
		if (m & KMOD_LSHIFT) mod_key(SDLK_LSHIFT, 0);
	}
}

/* parse the next command; returns 0 at the end of the script */
static int next_command(void)
{
	char cmd[512];
	while (pos && *pos) {
		/* up to the next ';' - "\;" is a ';' in the text */
		size_t n = 0;
		while (*pos && *pos != ';') {
			if (pos[0] == '\\' && pos[1] == ';')
				pos++;
			if (n < sizeof cmd - 1)
				cmd[n++] = *pos;
			pos++;
		}
		cmd[n] = 0;
		if (*pos)
			pos++;

		char *c = cmd;
		while (*c == ' ')
			c++;
		char *end = c + strlen(c);
		while (end > c && end[-1] == ' ')
			*--end = 0;
		if (!*c)
			continue;

		if (!strncmp(c, "wait ", 5)) {
			char *unit;
			long n = strtol(c + 5, &unit, 10);
			if (!strcmp(unit, "ms"))
				n = (n * 50 + 500) / 1000;      /* 50 frames a second */
			busy_until = frame + (int)n;
			return 1;
		}
		if (!strncmp(c, "type ", 5)) {
			seq_n = seq_i = seq_phase = 0;
			for (const char *p = c + 5; *p; p++) {
				if (p[0] == '\\' && p[1] == 'n') {
					seq_add(SDLK_RETURN, 0);
					p++;
				} else
					add_char(*p);
			}
			busy_until = frame;
			return 1;
		}
		if (!strncmp(c, "joy ", 4)) {
			static const struct { const char *n; SDL_Keycode k; } j[] = {
				{ "up", SDLK_UP }, { "down", SDLK_DOWN }, { "left", SDLK_LEFT },
				{ "right", SDLK_RIGHT }, { "fire", SDLK_SPACE },
			};
			SDL_Keycode sym = 0;
			for (size_t i = 0; i < sizeof j / sizeof j[0]; i++)
				if (!strcasecmp(c + 4, j[i].n))
					sym = j[i].k;
			if (!sym) {
				fprintf(stderr, "qlshot: joy up, down, left, right or fire, not '%s'\n", c + 4);
				continue;
			}
			seq_n = seq_i = seq_phase = 0;
			seq_add(sym, 0);
			busy_until = frame;
			return 1;
		}
		if (!strncmp(c, "key ", 4)) {
			char *k = c + 4;
			int mods = 0;
			for (;;) {
				if (!strncasecmp(k, "CTRL+", 5)) { mods |= KMOD_LCTRL; k += 5; }
				else if (!strncasecmp(k, "ALT+", 4)) { mods |= KMOD_LALT; k += 4; }
				else if (!strncasecmp(k, "SHIFT+", 6)) { mods |= KMOD_LSHIFT; k += 6; }
				else break;
			}
			SDL_Keycode sym = key_name(k);
			if (!sym) {
				fprintf(stderr, "qlshot: unknown key '%s'\n", k);
				continue;
			}
			seq_n = seq_i = seq_phase = 0;
			if (!mods && k[0] && !k[1])
				add_char(k[0]);
			else
				seq_add(sym, mods);
			busy_until = frame;
			return 1;
		}
		if (!strncmp(c, "shot ", 5)) {
			char name[1024];
			snprintf(name, sizeof name, "%s-%s.png", out, c + 5);
			write_png(name);
			continue;
		}
		fprintf(stderr, "qlshot: unknown command '%s'\n", c);
	}
	return 0;
}

int qlshot_png(const char *name) { return write_png(name); }

/* qlmcp's thread: play these keys (replaces what is still being typed) */
void qlshot_keys(const char *s)
{
	char *c = strdup(s);
	SDL_AtomicLock(&mcp_lock);
	free(mcp_next);
	mcp_next = c;
	SDL_AtomicUnlock(&mcp_lock);
}

int qlshot_keys_busy(void) { return mcp_next || mcp_script; }

static void finish(void)
{
	char name[1024];
	snprintf(name, sizeof name, "%s.png", out);
	write_png(name);
	if (peek && *peek) {
		char *colon;
		unsigned long addr = strtoul(peek, &colon, 0);
		unsigned long len = *colon == ':' ? strtoul(colon + 1, NULL, 0) : 16;
		snprintf(name, sizeof name, "%s.peek", out);
		FILE *f = fopen(name, "w");
		for (unsigned long i = 0; f && i < len; i += 16) {
			fprintf(f, "%06lx:", addr + i);
			for (unsigned long j = i; j < i + 16 && j < len; j++)
				fprintf(f, " %02x", (uint8_t)ReadByte(addr + j));
			fprintf(f, "\n");
		}
		if (f) {
			fclose(f);
			printf("qlshot: memory %s -> %s\n", peek, name);
		}
	}
	fflush(stdout);
	fflush(stderr);
	_exit(0);
}

/* main thread, from the SDL event loop (at least every 10 ms) */
void qlshot_tick(void)
{
	if (active < 0) {
		qlmcp_init();
		out = getenv("QLSHOT_OUT");
		active = out && *out;
		if (!active)
			return;
		script = getenv("QLSHOT_KEYS");
		peek = getenv("QLSHOT_PEEK");
		if (getenv("QLSHOT_FRAMES"))
			frames_end = atoi(getenv("QLSHOT_FRAMES"));
		pos = script;
		busy_until = 0;
		seq_n = seq_i = 0;
		printf("qlshot: %d frames, keys '%s'\n", frames_end, script ? script : "");
	}
	if (!active) {
		/* make mcp: keys from qlmcp */
		if (mcp_next) {
			SDL_AtomicLock(&mcp_lock);
			free((char *)mcp_script);
			mcp_script = pos = mcp_next;
			mcp_next = NULL;
			SDL_AtomicUnlock(&mcp_lock);
			busy_until = frame;
			seq_n = seq_i = seq_phase = 0;
		}
		if (!mcp_script)
			return;
	} else if (frame >= frames_end) {
		finish();
	}
	if (frame < busy_until)
		return;
	if (seq_i < seq_n) {
		press(seq_i, seq_phase == 0);
		if (seq_phase == 0) {
			seq_phase = 1;
		} else {
			seq_phase = 0;
			seq_i++;
		}
		busy_until = frame + HOLD;
		return;
	}
	if (!next_command() && !active && mcp_script) {
		free((char *)mcp_script);
		mcp_script = NULL;
	}
}

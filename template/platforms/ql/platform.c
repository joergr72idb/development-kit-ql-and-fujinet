/* The QL's machine layer: the rp_ calls of retro_platform.h, through the program's console
 * window (QDOS screen calls: a window scrolls by itself). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <qdos.h>
#include "retro_platform.h"

/* C68's start-up: the console window (border colour and width, paper, ink, width, height, x, y)
   and no "press a key" message at the end */
WINDOWDEF_t _condetails = { 0, 0, 0, 7, 480, 250, 16, 3 };
char *_endmsg = 0;

static chanid_t con;

/* The frame clock: QDOS has only a clock in seconds, but calls a list of tasks at every 50 Hz
   interrupt, with A3 = 8 bytes before the task's link (QL Technical Guide p.37). This block is one of
   them. It lives in the common heap and belongs to the system, not to this job: so it does no harm
   should the job be removed from outside (RJOB) before stop_clock. */
struct clock_block {
    long unused[2];
    QL_LINK_t link;                     /* at 8 */
    volatile unsigned long ticks;       /* at 16 */
    unsigned short code[3];
};
static struct clock_block *frames;

static void stop_clock(void)
{
    if (frames) {
        mt_rpoll(&frames->link);
        mt_rechp(frames);
        frames = 0;
    }
}

static void start_clock(void)
{
    long got;
    char *p = mt_alchp(sizeof(struct clock_block), &got, 0);

    if ((long)p <= 0)                   /* out of memory: a QDOS error code */
        return;
    frames = (struct clock_block *)p;
    frames->ticks = 0;
    frames->code[0] = 0x52AB;           /* addq.l #1,16(a3) */
    frames->code[1] = 16;
    frames->code[2] = 0x4E75;           /* rts */
    frames->link.l_rtn = (void (*)(void))frames->code;
    mt_lpoll(&frames->link);
    atexit(stop_clock);
}

unsigned char rp_init(void)
{
    start_clock();
    con = (chanid_t)fgetchid(stdout);
    sd_curs(con, -1);                   /* no cursor */
    sd_clear(con, -1);
    return RP_OK | RP_NO_NETWORK;       /* no network calls in this start; the n1_ driver adds them */
}

void rp_exit(void)
{
    stop_clock();                       /* the window stays on the screen when the job ends */
}

void rp_clear(void)
{
    sd_clear(con, -1);
}

void rp_print(const char *s)
{
    io_sstrg(con, -1, (void *)s, (short)strlen(s));     /* QDOS: '\n' (10) is a new line */
}

/* the QL's key codes -> the codes of retro_platform.h. Checked in sQLux (the QL's own ROM). */
static unsigned char key_code(unsigned char c)
{
    switch (c) {
    case 208: return RP_KEY_UP;
    case 216: return RP_KEY_DOWN;
    case 192: return RP_KEY_LEFT;
    case 200: return RP_KEY_RIGHT;
    case 194: return RP_KEY_DEL;        /* CTRL + left: delete to the left */
    case 10:  return RP_KEY_ENTER;      /* ENTER */
    case 27:  return RP_KEY_ESC;
    }
    if (c >= 'a' && c <= 'z')
        return c - 'a' + 'A';
    return c;
}

unsigned char rp_key(void)
{
    char c;

    return io_fbyte(con, 0, &c) == 0 ? key_code((unsigned char)c) : RP_KEY_NONE;
}

unsigned char rp_wait_key(void)
{
    char c;

    io_fbyte(con, -1, &c);
    return key_code((unsigned char)c);
}

void rp_text(unsigned char row, unsigned char col, const char *s, unsigned char width)
{
    char line[RP_COLS];
    QLRECT_t r;
    unsigned char i;

    if (row >= RP_ROWS || col >= RP_COLS)
        return;
    if (width > RP_COLS - col)
        width = RP_COLS - col;
    for (i = 0; i < width; ++i)
        line[i] = *s ? *s++ : ' ';
    sd_chenq(con, -1, &r);              /* where the cursor is, in characters */
    sd_pos(con, -1, col, row);
    io_sstrg(con, -1, line, width);     /* QDOS scrolls only before the next character */
    sd_pos(con, -1, r.q_x, r.q_y);
}

unsigned int rp_clock(void)
{
    return frames ? (unsigned int)frames->ticks : 0;
}

/* The QL's joystick port CTL1 is wired to the cursor keys and SPACE: row 1 of the keyboard matrix */
unsigned char rp_stick(void)
{
    unsigned char k = (unsigned char)keyrow(1);

    if (k & 0x04) return RP_KEY_UP;
    if (k & 0x80) return RP_KEY_DOWN;
    if (k & 0x02) return RP_KEY_LEFT;
    if (k & 0x10) return RP_KEY_RIGHT;
    return 0;
}

unsigned char rp_fire(void)
{
    return (keyrow(1) & 0x40) != 0;
}

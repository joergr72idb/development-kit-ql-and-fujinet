/* The QL's machine layer: the rp_ calls of retro_platform.h, through the program's console
 * window (QDOS screen calls: a window scrolls by itself). */
#include <stdio.h>
#include <string.h>
#include <qdos.h>
#include "retro_platform.h"

/* C68's start-up: the console window (border colour and width, paper, ink, width, height, x, y)
   and no "press a key" message at the end */
WINDOWDEF_t _condetails = { 0, 0, 0, 7, 480, 250, 16, 3 };
char *_endmsg = 0;

static chanid_t con;

unsigned char rp_init(void)
{
    con = (chanid_t)fgetchid(stdout);
    sd_curs(con, -1);                   /* no cursor */
    sd_clear(con, -1);
    return RP_OK | RP_NO_NETWORK;       /* no network calls in this start; the n1_ driver adds them */
}

void rp_exit(void)
{
    /* nothing to undo: the window stays on the screen when the job ends */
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

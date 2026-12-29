/* SPDX-License-Identifier: GPL-3.0-only, from Quest of the Four (clients/ql/network.c)
 * QL: fujinet-lib's network calls through the QDOS driver n1_
 * (see fujinet-network.h). C68.
 *
 * network_status() does the reading: it takes whatever has arrived on the channel (IO.FSTRG
 * with timeout 0, i.e. only what is already in the driver's queue) into buf[] and reports that
 * count, so the core's "how many bytes wait" is exact. network_read_nb() hands them out.
 */
#include <string.h>
#include <qdos.h>
#include "fujinet-network.h"

#define DD_TICKS 0x50                   /* fndrv.asm: frame counter in the definition block */

static chanid_t ch = -1;
static unsigned char buf[512];
static uint16_t have, pos;              /* bytes in buf, next unread */
static uint8_t eof;
static char *ddb;                       /* fndrv's driver definition block */

/* fndrv's definition block: the driver list (SV_DRLST) holds the links at $18 of each block,
   fndrv has 'FNQL' at $28 */
static char *find_driver(void)
{
    char *sv, *link;
    long ver;

    mt_inf(&sv, &ver);
    for (link = *(char **)(sv + 0x44); link; link = *(char **)link)
        if (*(long *)(link + 0x10) == 0x464E514CL)
            return link - 0x18;
    return 0;
}

uint8_t network_init(void)
{
    ddb = find_driver();
    return ddb ? FN_ERR_OK : FN_ERR_NO_DEVICE;
}

unsigned long fn_ticks(void)
{
    return ddb ? *(unsigned long *)(ddb + DD_TICKS) : 0;
}

/* "N:TCP://..." or "N1:TCP://..." -> "n1_TCP://..." */
uint8_t network_open(const char *devicespec, uint8_t mode, uint8_t trans)
{
    char name[80];
    int tries;
    const char *rest = strchr(devicespec, ':');
    char unit = devicespec[1] >= '1' && devicespec[1] <= '8' ? devicespec[1] : '1';

    (void)mode;
    (void)trans;
    if (!rest || strlen(rest) > sizeof name - 4)
        return FN_ERR_IO_ERROR;
    name[0] = 'n';
    name[1] = unit;
    name[2] = '_';
    strcpy(name + 3, rest + 1);
    have = pos = 0;
    eof = 0;
    /* a close is finished by fndrv's job, a moment later: until then the unit is in use (ERR.IU) */
    for (tries = 0; (ch = io_open(name, 0)) == -9 && tries < 100; ++tries)
        mt_susjb(-1, 2, 0);             /* OPEN: read/write (FujiNet mode 12) */
    return ch < 0 ? FN_ERR_IO_ERROR : FN_ERR_OK;
}

uint8_t network_close(const char *devicespec)
{
    (void)devicespec;
    if (ch >= 0)
        io_close(ch);
    ch = -1;
    return FN_ERR_OK;
}

uint8_t network_status(const char *devicespec, uint16_t *bw, uint8_t *c, uint8_t *err)
{
    int r;

    (void)devicespec;
    if (ch < 0)
        return FN_ERR_IO_ERROR;
    if (pos >= have) {                  /* everything handed out: fetch what has arrived, one trap */
        have = pos = 0;
        r = io_fstrg(ch, 0, buf, sizeof buf);
        if (r > 0)
            have = (uint16_t)r;
        else if (r == -10)              /* ERR.EF: the connection ended */
            eof = 1;
        else if (r < 0 && r != -1)      /* anything but "not complete": an error */
            return FN_ERR_IO_ERROR;
    }
    *bw = have - pos;
    *c = !eof;
    *err = 0;
    return FN_ERR_OK;
}

int16_t network_read_nb(const char *devicespec, void *dst, uint16_t len)
{
    uint16_t n = have - pos;

    (void)devicespec;
    if (n > len)
        n = len;
    memcpy(dst, buf + pos, n);
    pos += n;
    return (int16_t)n;
}

uint8_t network_write(const char *devicespec, const void *src, uint16_t len)
{
    (void)devicespec;
    if (ch < 0)
        return FN_ERR_IO_ERROR;
    return io_sstrg(ch, -1, (void *)src, (short)len) < 0 ? FN_ERR_IO_ERROR : FN_ERR_OK;
}

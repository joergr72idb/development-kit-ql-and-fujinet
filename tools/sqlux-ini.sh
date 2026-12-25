#!/bin/sh
# Writes an sqlux.ini for make run / make shot:  tools/sqlux-ini.sh <ini> <win1 dir> <ram1 dir> [ser2 device]
# Minerva 1.98 (GPL, comes with sQLux), 896K (RAMTOP=256: an unexpanded 128K QL), US keyboard, real QL speed (SPEED = 1: 7.5 MHz 68008).
# ROM=file puts an image (max 16K) into the ROM port at $C000.
K="$(cd "$(dirname "$0")/.." && pwd)"
cat > "$1" <<INI
SYSROM = Minerva_1.98a1.bin
ROMDIR = $K/opt/sqlux/roms/
RAMTOP = ${RAMTOP:-896}
FAST_STARTUP = 1
SKIP_BOOT = 1
KBD = US
SPEED = ${SPEED:-1}
SOUND = ${SOUND:-0}
DEVICE = WIN1,$2/
DEVICE = RAM1,$3/,clean
INI
[ -z "$4" ] || echo "SER2 = $4" >> "$1"
# WIN_SIZE=2x (1x 2x 3x max full): the window zoom for make run
[ -z "$WIN_SIZE" ] || echo "WIN_SIZE = $WIN_SIZE" >> "$1"
# INI_EXTRA: more lines for sqlux.ini (a patched sQLux's own options, e.g. fujinet-ql's FUJINET = <device>)
[ -z "$INI_EXTRA" ] || printf '%s\n' "$INI_EXTRA" >> "$1"
# sQLux loads ROMPORT as ROMDIR/name, so the image needs a path relative to ROMDIR
[ -z "$ROM" ] || echo "ROMPORT = $(python3 -c 'import os,sys; print(os.path.relpath(*sys.argv[1:]))' "$ROM" "$K/opt/sqlux/roms")" >> "$1"

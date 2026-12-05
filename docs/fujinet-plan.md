# FujiNet for the Sinclair QL - first plan (draft, 2026-12-05)

Nothing of this exists yet. This is the starting point for planning, written alongside the kit.
Model: [fujinet-cpc](https://github.com/joergr72idb/fujinet-cpc) (fujiversal board: RP2350 on the
bus + ESP32-S3 running FujiNet, emulator first, then hardware).

## Where a FujiNet can connect

| Port | What it offers | Verdict |
|---|---|---|
| SER2 (RS-232) | works with an unmodified QL and with FujiNet-PC over a serial link | prototype only: reception runs through the 8049 IPC and loses characters at higher baud rates on a real QL |
| ROM port (cartridge slot, $0C000-$0FFFF, 16K) | read-only bus window: a ROM for the driver, and data from the QL to the board by decoding the address of reads (as QL-SD does) | **main candidate** - same idea as fujiversal's ROM on the CPC; works on every QL without opening it |
| Expansion slot (68008 bus, left side) | full read/write bus | most capable, but collides with Trump Card / Gold Card, larger board; later |
| QLNET (ZX-Net) | bit-banged by the CPU | too slow, no |

## Phases

0. **This kit** - done 2026-12-05: xtc68 + C68 runtime, sQLux, headless `make shot`.
1. **Driver logic over SER2** - a QDOS device driver (e.g. `N1_` channels: open/read/write/close
   mapped to FujiNet network commands) talking to FujiNet-PC through a pty (`SER2=/dev/pts/N`).
   Proves the protocol and the driver structure, not speed (sQLux does not emulate the IPC's
   serial reception: no character loss here).
2. **ROM-port model in sQLux** - a new device on the ROM port address range ($0C000-$0FFFF) that
   serves a driver ROM and decodes reads as commands/data, bridged to FujiNet-PC (the counterpart
   of the CPCSE board <-> BoIP bridge in fujinet-cpc). sQLux's BDI device (`sqlux_bdi.c`, registers at
   $18100 - an emulator-only interface, not a ROM-port model) shows how a device hooks into the
   memory map.
3. **Hardware** - a fujiversal-style ROM-port board, tested on the friend's real QL.

## Open questions (check before any hardware design)

- ROM port timing at 7.5 MHz on the 68008: /ROMOE and address valid times vs. what the RP2350 can
  answer (the CPC's ROMDIS problem has no direct counterpart - the QL ROM port has no write line and
  no ROMDIS; the board only has to answer reads in its window).
- How QL-SD encodes writes as reads - read its documentation before inventing a scheme.
- Which QL the friend has: ROM version (JM/JS/MGx/Minerva), expansions (Trump Card, Gold Card) -
  the driver must run on the plain QDOS ROM too, not only on Minerva.
- Real SER2 limits on that QL (baud rate without loss) - decides whether phase 1 is also useful as a
  simple real-hardware variant.

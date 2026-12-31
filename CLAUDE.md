# CLAUDE.md - Development kit for the Sinclair QL (and FujiNet, planned)

Toolchain only - real programs live in their own project folders and point `DEV` here.

- `tools/setup-linux.sh` builds everything into `opt/` (sources `src/`, logs `build/logs/`), pinned:
  xtc68 `XTC68_REV` (codeberg stronnag), C68 runtime 424frun1.zip, sQLux `SQLUX_REV` (master, 2.0.0-rc4 -
  the v1.1.2 tag is far behind). Linux tested 2026-12-05 (Ubuntu 26.04 x86_64, gcc 15).
- macOS (2026-12-26, Apple Silicon, macOS 27): `tools/setup-macos.sh` (Homebrew). qltools is built with
  `make -C Unix` (on the case-insensitive APFS disk `make unix` finds the folder Unix/ "up to date").
  sQLux without `-DSDL2_DIR=tools/cmake` (the pkg-config shim drops -L/opt/homebrew/lib, SDL2main not
  found). Makefile: `DARWIN`, `SETUP`, `M68K` (m68k-elf on macOS), and SDL_HEADLESS adds
  `SDL_VIDEO_EXTERNAL_CONTEXT=1` on macOS - SDL3's offscreen driver otherwise fails with "Could not
  initialize OpenGL / GLES library" (SDL3 gives macOS windows OpenGL by default). sqlux-ini.sh uses
  python3's os.path.relpath (BSD realpath has no --relative-to).
- xtc68 needs meson: a private copy in `src/meson-venv` (pip). Its meson build needs
  `CFLAGS=-U_FORTIFY_SOURCE` on Debian/Ubuntu. The C68 runtime is installed by xtc68's `sdk-install.sh`
  from the unzipped `INCLUDE_*`/`LIB_*` files into `opt/xtc68/share/qdos`.
- `qcc` calls `qcpp`/`c68`/`as68`/`qld` from the PATH: put `opt/xtc68/bin` on it (the Makefile exports it).
- The setup applies `tools/patches/xtc68-exit-codes.patch` (qcc's binary is built from `src/cc/cc.c`, NOT the
  unused `qcc.c`): qcc passes on a failed pass's exit code, qld fails on undefined symbols and writes no program.
- `tools/patches/xtc68-char-division.patch` (2026-12-28, gen68k.c g_div): char divisors go through a register; before, DIVU/DIVS
  took a word from the byte's address. sQLux allows word access at odd addresses, so it hides such bugs. Checked with 17 kinds
  of char division against GCC on the PC, with and without -O; the macOS setup has the patch too, not run there.
- sQLux CMake: Ubuntu's sdl2-config.cmake fails on the hardened /usr (EXISTS) - `-DSDL2_DIR=tools/cmake`
  (pkg-config shim). The setup re-applies `tools/patches/sqlux-qlshot.patch` after `git checkout -f`;
  check it still applies when bumping `SQLUX_REV`.
- `make shot`: tools/qlshot.c inside sQLux, driven by env vars (QLSHOT_OUT/FRAMES/KEYS/PEEK), SDL offscreen
  driver. Frames are emulated frames (counted in QLSDLFrameStart). Keys are injected by calling
  QLSDProcessKey from the event thread (shift/ctrl/alt as separate key events, since sQLux tracks them in
  sdl_*state). Hold 2 + release 2 frames works (tested: letters, digits, all US shifted symbols).
  The QL boots in ~100 frames. Tested 2026-12-05: hello (C + as68 MT.INF) shows "QDOS version: 1.98";
  `PRINT 6*7` = 42; PEEK 0x28000 = D254 (system variables).
- Key script core (2026-12-17, same in all 8 kits): qlshot.c `wait Nms` (x50/1000 frames), `type` with `\n` =
  ENTER, `joy DIR` = cursor keys + SPACE (CTL1 is wired into the keyboard matrix - Service Manual p.11; which keys:
  common QL knowledge, the library has no table). After editing qlshot.c: cp into src/sQLux/src, `cmake --build
  build/sqlux`, copy build/sqlux/sqlux to opt/sqlux/ (setup does it from scratch). Tested: CODE(INKEY$) = 208, 32, 27.
- `build/shot.txt` (2026-12-17): tools/qltext.py finds the font in the ROM by its format (Technical Guide p.126:
  lowest char, count-1, 9 bytes, pixels bits 6-2, blank top row; Minerva 1.98: $1F, $60 at $B5AE - one char fewer
  than the guide's default $61) and searches every pixel position (paper = the cell's top left pixel, exact
  6x10 shape incl. blank top row/left column), sizes 1x/2x wide and high, via per-colour row bitmasks (~1.5 s).
  Lines = same pixel row, spaces from the line's pitch, indent x/6; lone punctuation lines dropped (cursor).
  Tested: hello job window over BASIC, PRINT, 2/5 spaces, CSIZE 1,0 and 2,1, INK 0 PAPER 7, MODE 8.
  `QLROM` in the Makefile must follow sqlux-ini.sh's SYSROM.
- sQLux reads `sqlux.ini` from the current folder: each mode has its own folder (build/run, build/shot-run),
  written by tools/sqlux-ini.sh. WIN1_ = a host folder (build/ql by default); XTcc trailers are read, so
  C68 executables run with `EXEC_W win1_name` straight from the host folder.
- ROM images: GNU as + objcopy from apt (`binutils-m68k-linux-gnu`, tested 2.46; `M68K_AS`, `M68K_OBJCOPY`),
  since v1.1 (2026-12-23). vasm (up to v1.0, built from the GitHub mirror StarWolf3000/vasm-mirror) is gone:
  the mirror was purged 2026-12-08 (only a "Purge" commit), the author sends the source by email only.
  Don't look for other source mirrors. GNU as's MRI mode can't take Motorola files (no `org`, trouble with
  `*`): samples are written in GNU syntax (`%a0`, `|` comments, `0x`). romhello.s = vasm's romhello.asm
  byte for byte (checked). opt/vasm on an old setup is no longer used by the kit (fujinet-ql still uses it).
- ROM port: `ROM=file` -> `ROMPORT` in sqlux.ini. sQLux loads it as ROMDIR/name, so sqlux-ini.sh writes a
  path relative to opt/sqlux/roms (realpath --relative-to, GNU). Images < 16K load with a warning.
  samples/romhello.s (2026-12-05, vasm until v1.0): header $4AFB0001 + procedure list, HELLO prints in #1 via UT_MTEXT
  with the channel ID from the SuperBASIC channel table (BV_CHBAS $30(a6), entry $28 long) - tested.
- Serial: sQLux does NOT emulate serial reception through the 8049 IPC (docs, `IPC_ROM`): SER2 is a clean
  host pipe. A real QL loses characters at higher baud rates - emulator serial tests prove logic only.
- sQLux's BDI (`sqlux_bdi.c`, $18100 registers) is an emulator-only block device, not a ROM-port model.
- **MCP (2026-12-09):** tools/ql_mcp.py (stdio, stdlib only, `.mcp.json` name `ql`) talks to tools/qlmcp.c inside
  sQLux (socket build/mcp/ql.sock from `QLMCP_SOCK`; `make mcp`). Commands run on the emulation thread: the
  socket thread hands them over (cmd_pending) and waits; ExecuteLoop calls qlmcp_check() before each
  instruction only while `qlmcp_armed` (breakpoints, watches, step, pause, a command), QLRun calls qlmcp_poll()
  each pass (also while the 68008 is in STOP: a pause is served there) and waits in it while stopped.
  Keys go through qlshot's player (qlshot_keys), screenshots through its PNG writer. A disconnect clears
  breakpoints/watches and resumes. The breakpoint at the current pc is passed once after cont/step.
  `qlmcp_poll` leaves its loop only when the QL runs again (2026-12-30): until v1.10 a command that came at the wrong moment let QLRun take one
  more turn while stopped, an interrupt got in and the pc moved (88 of 351 pauses with a busy PC, 0 of 275 since). Load: one busy loop per core.
- `breakpoint` watch `write:ADDR` (2026-12-29) = the form of the Atari XL and C64 kits, for the workbench's inspector. Without a size 4 bytes at even
  addresses (C68's int is big-endian: one byte at its address misses 3 -> 2), so a neighbour of a char stops it too; a plain address keeps 1. `read:` is refused.
- `chips` (2026-12-30): tools/ql_chips.py, from QDOS's system variables; sQLux unchanged. SV_TMODE and SV_SOUND never change: sQLux takes the MT.BAUD and
  MT.IPCOM traps itself (QLtraps.c). `write:` watches take these variables' own size. `set_register` takes C V Z N X. Test: `RWB_INSPECT=chips_ql tools/itest.sh`.
- Musashi's disassembler (downloaded and compiled) was refused by Claude Code's auto mode as running fresh
  third-party code: tools/m68kdis.py is the kit's own (checked: vasm -> m68kdis -> vasm, identical bytes).
- qld map: `qcc -ms` -> qld `-MS` (qcc's `-m` options go to qld) writes NAME.MAP next to the program, symbols
  as program offsets (upper case). Job code = job header + $68 (SV_JBBAS $68/SV_JBTOP $6C in the sysvars at
  $28000). C68's startup renames the job to `C_Program` and relocates: find_job compares bytes 0-5 and $28-$3F.
  start_program watches the job table slot QDOS will use (first free, else SV_JBTOP) - stops when the job
  exists, before it is loaded; then a breakpoint at _MAIN.
- FujiNet plan: docs/fujinet-plan.md (ROM port is the main candidate, SER2 for driver logic first).
- `retrokit.json` (2026-12-17) describes the kit for tools that drive several kits (format 0.1, see README):
  keep it in step when targets, variables, ports, outputs, key commands or the MCP server change.
- `make new` (2026-12-22): `template/core/` is a copy of the Retro Workbench's `template/core/` (its `tools/sync-template.sh` writes it, its unit test checks it): change it there, not here. `template/platforms/*/` is this kit's own. Its Makefile links with `-ms` (2026-12-28): qld's map `build/ql/NAME.MAP` for the workbench's inspector; the program is unchanged.
- `make new` layer, colours/own characters/sound (2026-12-28, from the example game Solder Bugs): `rp_colour`,
  `rp_shape`, `rp_tone`. Test: the workbench's `platform/test/show.c` (and `layer.c`) as core/main.c. 8 pixels a character (60 columns).
  qltext.py: with that pitch the left part of a D is also a "[": the match with more ink wins.

- `make new` network (2026-12-29): `core/rp_net.h/.c/.mk`; `rp_net.mk` sets NETWORK when a core file includes rp_net.h and rewrites `build/network` when that changes. Test: the workbench's `platform/test/net.c` as core/main.c with `net_server.py`.
- Template with network: qcc cuts long paths off, so the Makefile copies `lib/fujinet/network.c` to build/net_fujinet.c (not build/network.c: make would build build/network from it). network_open waits while the unit is in use: fndrv's job finishes a close a moment later.
- `freeze`/`restore` (2026-12-31): qlmcp.c `save`/`load`, sQLux has no state of its own: memory 0-RAMTOP, registers, IPC link (`ql_ipc_state`, general.c), position in the frame
  (`ql_frame_state`, unixstuff.c), screen mode, the drivers' addresses. `QLSDLRestored` (SDL2screen.c) draws the picture at once, else a shot after it shows the old one.
  sQLux keeps host pointers of open files and SER/PAR in the channel blocks: `channels_fit` refuses a state whose channels are closed now. Same steps afterwards, checked over
  300000 instructions. The 8049 emulation (`IPC_ROM`) and microdrive images are not in it. Test: `RWB_INSPECT=investigate_ql`, `freeze_ql`.

## Reference library (local, never in git)

- Before stating registers, addresses, timings or ROM/BIOS/OS calls, search the private reference
  library first: `cd ../reference && _tools/find.sh PATTERN ql` (QL books). Name the source with book
  and PDF page (e.g. "Programmierlexikon für den Atari ST p.90"). The text is OCR: check hex values
  and tables on the PDF page itself. If the library is missing (another computer) or has nothing,
  say so instead of guessing.

# CLAUDE.md - Development kit for the Sinclair QL (and FujiNet, planned)

Toolchain only - real programs live in their own project folders and point `DEV` here.

- `tools/setup-linux.sh` builds everything into `opt/` (sources `src/`, logs `build/logs/`), pinned:
  xtc68 `XTC68_REV` (codeberg stronnag), C68 runtime 424frun1.zip, sQLux `SQLUX_REV` (master, 2.0.0-rc4 -
  the v1.1.2 tag is far behind). Linux only so far (tested 2026-12-05, Ubuntu 26.04 x86_64, gcc 15).
- xtc68 needs meson: a private copy in `src/meson-venv` (pip). Its meson build needs
  `CFLAGS=-U_FORTIFY_SOURCE` on Debian/Ubuntu. The C68 runtime is installed by xtc68's `sdk-install.sh`
  from the unzipped `INCLUDE_*`/`LIB_*` files into `opt/xtc68/share/qdos`.
- `qcc` calls `qcpp`/`c68`/`as68`/`qld` from the PATH: put `opt/xtc68/bin` on it (the Makefile exports it).
- sQLux CMake: Ubuntu's sdl2-config.cmake fails on the hardened /usr (EXISTS) - `-DSDL2_DIR=tools/cmake`
  (pkg-config shim). The setup re-applies `tools/patches/sqlux-qlshot.patch` after `git checkout -f`;
  check it still applies when bumping `SQLUX_REV`.
- `make shot`: tools/qlshot.c inside sQLux, driven by env vars (QLSHOT_OUT/FRAMES/KEYS/PEEK), SDL offscreen
  driver. Frames are emulated frames (counted in QLSDLFrameStart). Keys are injected by calling
  QLSDProcessKey from the event thread (shift/ctrl/alt as separate key events, since sQLux tracks them in
  sdl_*state). Hold 2 + release 2 frames works (tested: letters, digits, all US shifted symbols).
  The QL boots in ~100 frames. Tested 2026-12-05: hello (C + as68 MT.INF) shows "QDOS version: 1.98";
  `PRINT 6*7` = 42; PEEK 0x28000 = D254 (system variables).
- sQLux reads `sqlux.ini` from the current folder: each mode has its own folder (build/run, build/shot-run),
  written by tools/sqlux-ini.sh. WIN1_ = a host folder (build/ql by default); XTcc trailers are read, so
  C68 executables run with `EXEC_W win1_name` straight from the host folder.
- vasm/vlink: sun.hasenbraten.de answers 403 to curl - not in the kit; as68 (in xtc68) is the assembler.
- Serial: sQLux does NOT emulate serial reception through the 8049 IPC (docs, `IPC_ROM`): SER2 is a clean
  host pipe. A real QL loses characters at higher baud rates - emulator serial tests prove logic only.
- sQLux's BDI (`sqlux_bdi.c`, $18100 registers) is an emulator-only block device, not a ROM-port model.
- FujiNet plan: docs/fujinet-plan.md (ROM port is the main candidate, SER2 for driver logic first).

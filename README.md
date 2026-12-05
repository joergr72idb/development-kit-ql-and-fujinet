# Development Kit for the Sinclair QL and FujiNet

A self-contained toolchain for Linux for Sinclair QL programs, tested in an emulator. Everything is
built into `opt/` inside this folder. It is the fifth kit beside the
[Atari XL](https://github.com/joergr72idb/development-kit-atari-xl-and-fujinet),
[C64](https://github.com/joergr72idb/development-kit-c64-and-fujinet),
[CPC](https://github.com/joergr72idb/development-kit-cpc-and-m4) and
[Apple II](https://github.com/joergr72idb/development-kit-apple2-and-fujinet) kits.

**Status:** there is no FujiNet for the QL yet. This kit is the base for planning and prototyping one
(see [docs/fujinet-plan.md](docs/fujinet-plan.md)); the FujiNet part of the name is the goal, not a
feature.

**Vibe coded:** this kit - the setup script, Makefile, tools, samples and docs - was generated with
[Claude Code](https://claude.com/claude-code), Anthropic's AI coding assistant, from prompts; every commit
carries a `Co-Authored-By: Claude` line. The tools it builds are other people's work (see below).

| Tool | Version | What it is |
|---|---|---|
| [xtc68](https://codeberg.org/stronnag/xtc68) | git 2066992 | C68 cross compiler for POSIX: `qcc` (driver), `c68`, `as68` (68000 assembler), `qld` (linker) |
| [C68 runtime](https://sinclairql.net/djw/c/index.html) | 4.24f | headers and libraries (`424frun1.zip`, freeware, from Dilwyn Jones' C68 page) |
| [vasm](https://github.com/StarWolf3000/vasm-mirror) | 2.0f (mirror a13e7e7) | 68000 assembler, Motorola syntax (`vasmm68k_mot`): ROM images with `-Fbin` |
| [sQLux](https://github.com/SinclairQL/sQLux) | git be8ec9a (2.0.0-rc4) | QL emulator (SDL2) with Minerva 1.98 ROM (GPL), Toolkit II, host folders as QDOS drives |

## Setup and use

```sh
tools/setup-linux.sh       # checks the apt packages, then builds everything missing into opt/ (~1 min)
make                       # the samples: build/ql/hello (C + a QDOS call in assembler), build/romhello.rom
make run                   # sQLux in a window; WIN1_ is build/ql
make shot KEYS='wait 100; type exec_w win1_hello; key RETURN' FRAMES=300   # headless, see below
```

Linux needs these packages first (`setup-linux.sh` lists the missing ones and stops):
`sudo apt install build-essential git cmake ninja-build pkg-config python3-venv libsdl2-dev curl unzip`

xtc68 builds with meson; the setup script installs its own copy into `src/meson-venv` (pip), so no
system package is needed for it. macOS is not done yet (sQLux and xtc68 both support it).

`make run` options: `ROM=build/romhello.rom` puts a 16K image into the ROM port at $C000, `DIR=path` maps another folder as `WIN1_`, `BOOT='basic line'` runs a SuperBASIC
line at start, `SPEED=0` runs unlimited instead of a 7.5 MHz QL, `SER2=/dev/pts/N` connects QL `ser2`
to a host serial device or pty, `SOUND=1` turns sound on.

A C68 program: `qcc -O -o build/ql/prog prog.c [asm.s]` (with `opt/xtc68/bin` on the PATH - the
Makefile sets it). The executable keeps its job header in an `XTcc` trailer, which sQLux reads, so
it starts directly from the host folder: `EXEC_W win1_prog`. Assembler for `as68`: `.text`,
`.globl _name`, Motorola syntax; C68 returns results in D0 and expects D2-D7/A2-A5 preserved
(see `samples/qdosver.s`).

A ROM for the ROM port: `samples/romhello.asm` (vasm, `-Fbin`, `org $c000`, filled to 16K). It has the
QDOS ROM header (`$4AFB0001`, offset of the SuperBASIC procedure list, offset of an init routine, name
line), so at boot QDOS links its procedure `HELLO`, which prints a line in `#1` through `UT_MTEXT`.
This is the frame a FujiNet driver ROM would start from. Try it:
`make shot ROM=build/romhello.rom KEYS='wait 100; type hello; key RETURN' FRAMES=250`.
vasm is free for non-commercial use (its `LICENSE`): the setup builds it from the GitHub mirror of
sun.hasenbraten.de, nothing of it is in this repository.

## Headless runs: `make shot`

For checking a program without watching it (scripts, AI assistants): `make shot` runs sQLux without a
window (SDL offscreen driver), types `KEYS` and after `FRAMES` emulated frames (default 500, 50 = 1 s)
writes `build/shot.png` (the screen, 512x256). `PEEK=addr:len` (C syntax, e.g. `0x28000:32`) dumps
QL memory at the end into `build/shot.peek`. The log is `build/logs/shot.log`.

`KEYS`: commands separated by `;` - `wait N` (frames), `type TEXT` (US layout; upper case and symbols
are typed with SHIFT; `\;` is a `;` in the text), `key NAME` (RETURN SPACE ESC TAB UP DOWN LEFT RIGHT
F1-F5 BACKSPACE, a character, `CTRL+x`, `ALT+x`, `SHIFT+x`), `shot NAME` (an extra screenshot
`build/shot-NAME.png` at that moment). Each key is held 2 frames and released 2 frames, so typing
costs 4 frames per character. In a Makefile command line write `$` as `$$`.

The QL boots in about 100 frames (Minerva, F1/F2 screen skipped). Note the QL character set:
CHR$ 96 (`` ` ``) is `£`.

It is `tools/qlshot.c`, compiled into sQLux by the setup script together with
`tools/patches/sqlux-qlshot.patch` (two hooks: one call per emulated frame, one per event loop
pass). Without `QLSHOT_OUT` in the environment it does nothing, so the same binary is `make run`'s
emulator.

## Notes

- Each mode has its own folder with its `sqlux.ini` (sQLux reads it from the current folder):
  `build/run`, `build/shot-run`. Written by `tools/sqlux-ini.sh`. Nothing goes into the home folder.
- `RAM1_` is a temporary folder (`build/*/ram1`), cleaned when sQLux exits.
- SDL2 is found through `tools/cmake/SDL2Config.cmake` (pkg-config) instead of the system's
  `sdl2-config.cmake`, which fails when `/usr` is not readable (hardened systems).
- **Serial in the emulator is not the real QL's serial.** On a QL, reception runs through the 8049
  IPC and is known to lose characters at higher baud rates; sQLux connects `SER1`/`SER2` straight to
  the host device ("Serial reception through the IPC is not emulated yet", sQLux docs, `IPC_ROM`).
  A serial driver that works here proves the logic, not the speed.

## Built on the work of others

This kit is only glue: a setup script that downloads and builds other people's software at fixed
versions, plus a Makefile and settings that wire it together; the one addition is the headless
`qlshot` hook in sQLux. **A warm thank you to all their maintainers and contributors!**

- [xtc68](https://codeberg.org/stronnag/xtc68) - the C68 cross compiler (Jonathan Hudson and contributors)
- [C68 for QDOS](https://sinclairql.net/djw/c/index.html) - the compiler and its runtime (Dave Walker and the C68 team), hosted by Dilwyn Jones
- [sQLux](https://github.com/SinclairQL/sQLux) - the emulator (Graeme Gregory and contributors), based on uQLX by Richard Zidlicky; its own licence (`COPYRIGHT` in its sources)
- [vasm](http://sun.hasenbraten.de/vasm/) - the assembler (Volker Barthelmann, Frank Wille), via the [GitHub mirror](https://github.com/StarWolf3000/vasm-mirror) by StarWolf3000
- [Minerva](https://github.com/SinclairQL/sQLux/tree/master/roms) - the QL ROM (GPL, thanks to Tony Firshman)

**Underneath:** Debian/Ubuntu packages, [SDL](https://github.com/libsdl-org/SDL),
[CMake](https://github.com/Kitware/CMake), [Ninja](https://github.com/ninja-build/ninja) and
[Meson](https://github.com/mesonbuild/meson).

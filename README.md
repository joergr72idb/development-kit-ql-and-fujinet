# Development Kit for the Sinclair QL and FujiNet

> **Made with AI:** most of this project was built together with Claude, Anthropic's AI assistant:
> much of the code, the documentation and the texts. The idea, the testing and the decisions about
> what goes in are mine. If you'd rather not spend your time on AI-assisted work, that's completely
> fine - thanks for stopping by!

A self-contained toolchain for Linux and macOS for Sinclair QL programs, tested in an emulator. Everything is
built into `opt/` inside this folder. It is one of eight kits for classic
computers (see [The other kits](#the-other-kits)).

**Status:** there is no FujiNet for the QL yet, only an unofficial experiment that runs in the
emulator: [fujinet-ql](https://github.com/joergr72idb/fujinet-ql). This kit is the base for planning and prototyping one
(see [docs/fujinet-plan.md](docs/fujinet-plan.md)); the FujiNet part of the name is the goal, not a
feature.

***Still looking for a cheap Sinclair QL for testing - and maybe to build a FujiNet interface for it
some day...***

**Vibe coded:** this kit - the setup script, Makefile, tools, samples and docs - was generated with
[Claude Code](https://claude.com/claude-code), Anthropic's AI coding assistant, from prompts; every commit
carries a `Co-Authored-By: Claude` line. The tools it builds are other people's work (see below).

| Tool | Version | What it is |
|---|---|---|
| [xtc68](https://codeberg.org/stronnag/xtc68) | git 2066992 | C68 cross compiler for POSIX: `qcc` (driver), `c68`, `as68` (68000 assembler), `qld` (linker) |
| [C68 runtime](https://sinclairql.net/djw/c/index.html) | 4.24f | headers and libraries (`424frun1.zip`, freeware, from Dilwyn Jones' C68 page) |
| [GNU Binutils](https://www.gnu.org/software/binutils/) for the 68000 | 2.46 (apt, tested) | `m68k-linux-gnu-as` + `objcopy` (package `binutils-m68k-linux-gnu`): ROM images |
| [sQLux](https://github.com/SinclairQL/sQLux) | git be8ec9a (2.0.0-rc4) | QL emulator (SDL2) with Minerva 1.98 ROM (GPL), Toolkit II, host folders as QDOS drives |

## Setup and use

```sh
tools/setup-linux.sh       # checks the apt packages, then builds everything missing into opt/ (~1 min)
tools/setup-macos.sh       # macOS: Homebrew packages, then the same builds
make                       # the samples: build/ql/hello (C + a QDOS call in assembler), build/romhello.rom
make run                   # sQLux in a window; WIN1_ is build/ql
make shot KEYS='wait 100; type exec_w win1_hello; key RETURN' FRAMES=300   # headless, see below
make shot PROGRAM=$PWD/build/ql/hello FRAMES=300   # the same: its folder is WIN1_, EXEC_W at start
```

`PROGRAM=file` names the program for `run`, `shot` and `mcp` the same way in every kit, for scripts
and tools that drive several kits; here the program's folder becomes `WIN1_` (`DIR`), `run` and `shot` start it with
`EXEC_W win1_name` as the `BOOT` line, and `mcp`'s `start_program` runs it (`PROG`). `DIR=`, `PROG=`
and `BOOT=` still work and win. Use an absolute path when the program is not in the kit folder (`make -C` changes into the kit first).

`make check` tells whether the kit is ready: every tool, ROM and system program the targets need,
as `ok`, `MISSING` (with the command that fixes it) or `optional`. It fails (make exits non-zero) when
something required is missing, so scripts and tools can test a kit before they use it.

`make versions` lists what the kit has really built on this computer, one `name: version` line
per part: the kit's own commit, every source checkout in `src/` with its tag or commit
(`(patched)` where the kit applies a patch), versions in download names, tools from the system's
packages. The setup builds pinned versions only; paste this list into a bug report.

Tags (`v1.0`, `v1.1`, ...) mark tested sets: the kit with exactly the tool versions its setup
pins, checked with `make check` and a shot. `git checkout v1.0` gives the kit as it was tested;
the tag's message lists the versions (`git show v1.0`). `main` may be newer and not tested yet.

`SHOT_MS=ms` sets how long `make shot` runs, in milliseconds, the same way in every kit (for scripts
and tools that drive several kits). Here it becomes emulated frames from power-on: 50 per second. Each kit keeps its own
starting point, and `KEYS` keep their own syntax and units.

Linux needs these packages first (`setup-linux.sh` lists the missing ones and stops):
`sudo apt install build-essential git cmake ninja-build pkg-config python3-venv libsdl2-dev curl unzip`

A setup that was stopped or failed halfway: run it again. A part that was not finished (`opt/.NAME-unfinished` is there)
begins once more from the beginning, the finished parts stay, and `make check` names a half-built one.

xtc68 builds with meson; the setup script installs its own copy into `src/meson-venv` (pip), so no
system package is needed for it.

macOS (Apple Silicon, macOS 27, tested 2026-12-26): `tools/setup-macos.sh` installs the Homebrew
packages itself (cmake, ninja, meson, pkgconf, sdl2, m68k-elf-binutils) and builds the same pinned
versions. Differences: GNU as is Homebrew's `m68k-elf-as`/`m68k-elf-objcopy` (2.47; the Makefile picks
them), sQLux links Homebrew's SDL2 through its own CMake config, and `make shot` sets
`SDL_VIDEO_EXTERNAL_CONTEXT=1` (SDL3 behind sdl2-compat would give the offscreen window OpenGL,
which it cannot create). Tested: `make`, both `make shot` examples on this page.

The setup applies `tools/patches/xtc68-exit-codes.patch` to xtc68. Without it `qcc` exits with 0
after a failed compile, assembly or link (it passed `system()`'s wait status to `exit()`, so exit
code 1 arrived as 256 = 0), and `qld` wrote a program with undefined symbols: `make` went on and
`make shot` ran the old program. With it, every failed pass fails the build, and a failed link
leaves no program file. After pulling this change run `tools/setup-linux.sh xtc68` once.

A second patch, `tools/patches/xtc68-char-division.patch` (2026-12-28), fixes C68 itself: `/` and `%` by an
`unsigned char` or `signed char` in memory (a parameter, global, struct member or `*pointer`) read a
whole word there, and an `unsigned char` divisor was set to 0 by it. The result was wrong, and at an odd address a real
QL's 68008 raises an address error, which sQLux does not. With the patch the divisor goes through a
register. Existing kits: run `tools/setup-linux.sh xtc68` (or `tools/setup-macos.sh xtc68`) and rebuild your programs.
With an unpatched C68, make the divisor an `unsigned int`.

`make run` options: `ROM=build/romhello.rom` puts a 16K image into the ROM port at $C000, `DIR=path` maps another folder as `WIN1_`, `BOOT='basic line'` runs a SuperBASIC
line at start, `SPEED=0` runs unlimited instead of a 7.5 MHz QL, `SER2=/dev/pts/N` connects QL `ser2`
to a host serial device or pty, `SOUND=1` turns sound on.

A C68 program: `qcc -O -o build/ql/prog prog.c [asm.s]` (with `opt/xtc68/bin` on the PATH - the
Makefile sets it). The executable keeps its job header in an `XTcc` trailer, which sQLux reads, so
it starts directly from the host folder: `EXEC_W win1_prog`. Assembler for `as68`: `.text`,
`.globl _name`, Motorola syntax; C68 returns results in D0 and expects D2-D7/A2-A5 preserved
(see `samples/qdosver.s`).

A ROM for the ROM port: `samples/romhello.s` (GNU as syntax, position independent, `objcopy -O binary`,
filled to 16K). It has the
QDOS ROM header (`$4AFB0001`, offset of the SuperBASIC procedure list, offset of an init routine, name
line), so at boot QDOS links its procedure `HELLO`, which prints a line in `#1` through `UT_MTEXT`.
This is the frame a FujiNet driver ROM would start from. Try it:
`make shot ROM=build/romhello.rom KEYS='wait 100; type hello; key RETURN' FRAMES=250`.
GNU as comes from the distribution (`sudo apt install binutils-m68k-linux-gnu`, macOS: `brew install m68k-elf-binutils`); `make check` names
the tested version (2.46) and prints a note when yours differs. Its syntax is GNU's: registers with `%`
(`%a0`), comments with `|`, hex as `0x`, `.word`/`.long`/`.ascii`. Up to `v1.0` the kit used vasm, built
from a GitHub mirror; that mirror was emptied in December 2026 (vasm's author no longer offers its
source for public download), so `v1.0` no longer sets up from scratch - use `v1.1` or newer. GNU as
gives the same 16K ROM, byte for byte.

## Headless runs: `make shot`

For checking a program without watching it (scripts, AI assistants): `make shot` runs sQLux without a
window (SDL offscreen driver), types `KEYS` and after `FRAMES` emulated frames (default 500, 50 = 1 s)
writes `build/shot.png` (the screen, 512x256) and `build/shot.txt` (the screen's text). `PEEK=addr:len` (C syntax, e.g. `0x28000:32`) dumps
QL memory at the end into `build/shot.peek`. The log is `build/logs/shot.log`.

`KEYS`: commands separated by `;` - `wait N` (frames; `wait Nms`: milliseconds), `type TEXT` (US
layout; upper case and symbols are typed with SHIFT; `\n` is ENTER, `\;` is a `;` in the text), `key NAME`
(RETURN SPACE ESC TAB UP DOWN LEFT RIGHT F1-F5 BACKSPACE, a character, `CTRL+x`, `ALT+x`, `SHIFT+x`),
`joy DIR` (joystick CTL1: the QL wires it into the keyboard as the cursor keys and SPACE - up, down,
left, right, fire), `shot NAME` (an extra screenshot
`build/shot-NAME.png` at that moment). Each key is held 2 frames and released 2 frames, so typing
costs 4 frames per character. In a Makefile command line write `$` as `$$`. `wait`, `type`, `key`
and `joy` are the key script core: they mean the same in every kit (`wait 500ms` is half a second
everywhere).

The QL boots in about 100 frames (Minerva, F1/F2 screen skipped). Note the QL character set:
CHR$ 96 (`` ` ``) is `£`.

`build/shot.txt`: the QL keeps no text in memory, and its windows can start at any pixel, so
`tools/qltext.py` looks for the ROM font's characters at every position of the screenshot (any paper
and ink, so also inverse text; CSIZE 0-3, mode 4 and 8, double height). Characters on the same pixel
row make a line, in screen order, indented by x/6 spaces. Plain ASCII as in the other kits; graphics
and redefined characters are left out.

It is `tools/qlshot.c`, compiled into sQLux by the setup script together with
`tools/patches/sqlux-qlshot.patch` (two hooks: one call per emulated frame, one per event loop
pass). Without `QLSHOT_OUT` in the environment it does nothing, so the same binary is `make run`'s
emulator.

## Debugging with an AI agent (MCP)

`tools/ql_mcp.py` is an [MCP](https://modelcontextprotocol.io) server (stdio, Python standard
library only) that lets an AI agent such as Claude Code drive the emulated QL and debug a program in
it. sQLux has no debugger of its own, so the kit adds one: `tools/qlmcp.c`, compiled into sQLux
like `qlshot` (two more hooks: before each instruction while a breakpoint, watch or step is set, and
in the emulation thread's loop). It answers on a Unix socket, `build/mcp/ql.sock` (owner only), and
does nothing without `QLMCP_SOCK` in the environment. The disassembler is `tools/m68kdis.py`
(68000, classic Motorola syntax, as as68 reads it).

```sh
make mcp                         # sQLux in a window, WIN1_ = build/ql
make mcp PROG=hello              # start_program's default: EXEC_W win1_hello
make mcp MCP_HIDDEN=1            # no window
make mcp DIR=../myprog PROG=x    # another program folder as WIN1_
```

The kit's `.mcp.json` registers the server as `ql` for Claude Code started in this folder (it asks
once whether to use it). `make mcp` has to be running before the agent uses the tools.

| Tools | |
|---|---|
| `screenshot`, `type_text`, `press_key`, `run_frames`, `reset`, `quit` | the QL as a user sees it; keys as in `make shot` (US layout, `CTRL+SPACE`, `ALT+RETURN`, F1-F5), 4 frames a key; `run_frames` 50 = 1 s of QL time |
| `registers`, `set_register`, `read_memory`, `write_memory`, `disassemble` | addresses as `$28000`, `0x28000`, a register (`a6`) or a symbol, with offsets (`a6+$68`, `_MAIN+4`); the I/O area $18000-$1BFFF is not read (side effects) |
| `chips` | what QDOS has written into the ZX8301 and ZX8302, with its meaning, as JSON, from its system variables: picture, interrupts, network station, keyboard. The serial speed and the sound are not there: sQLux does `BAUD` and `BEEP` itself |
| `freeze`, `restore` | the whole QL in a file (memory, registers, screen mode, interrupts, with a checksum) and back, running or stopped, also in a sQLux started later; breakpoints stay. Not in it: the files on WIN1_ and the other end of the serial line. A state with an open file or SER comes back only while that is still open. Needs sQLux built by kit `v1.13` or later: `tools/setup-linux.sh sqlux` (macOS: `tools/setup-macos.sh sqlux`) |
| `breakpoint`, `wait_for_stop`, `continue`, `pause`, `step` | breakpoints (stop before the instruction) and watches (stop after an instruction changed a byte/word/long, with its address; `watch` = an address with `size`, or `write:ADDR` as in the other kits, 4 bytes without a `size`); `step` into or over (`bsr`/`jsr`/`trap`/`dbcc` as one) |
| `jobs`, `start_program`, `load_symbols` | the QDOS job table (name, code, saved PC); `start_program` types `EXEC_W win1_NAME`, stops as soon as QDOS has created the job, loads `NAME.MAP` for the job's address and stops at `_MAIN` |

Symbols: link with `qcc -ms` (the kit's samples do): qld writes `NAME.MAP` next to the program with
its symbols as offsets in the program (C names upper case: `_MAIN`, `_PRINTF`). QDOS loads a program
wherever there is room; the symbols are moved to the job's code (its header + $68). C68 renames
every job to `C_Program`, so the job is found by comparing its code with the program file.

A session (tested 2026-12-09 on Debian 13, with and without a window):

| Tool call | Answer |
|---|---|
| `start_program` with `hello` | `EXEC_W win1_hello`, job code at $0DBC78, 315 symbols, stopped at `_MAIN` ($0DBEF0, `link a6,#-$4`) |
| `step` ×3, `step` over | `jsr _qdos_version` as one step, back in `_MAIN+$14` |
| `disassemble` `_QDOS_VERSION` | the same instructions as `samples/qdosver.s` (`moveq #0,d0`, `trap #1`, ...) |
| `breakpoint` watch `$28030` size 2 | stopped by the frame interrupt's counter (`addq.w #1,-(a0)` in Minerva's ROM) |
| `type_text` `CLS: FOR i=1 TO 3: PRINT i*i: END FOR i` | 1, 4, 9 in the screenshot |
| `jobs` | SuperBASIC and `C_Program` (hello) with their code addresses |

The disassembler was checked against vasm (up to `v1.0` the kit's assembler): 111 instructions of
every group, re-assembled from its output, gave the same 320 bytes.

When the agent's connection ends, its breakpoints and watches are deleted and a stopped QL runs on.

## Notes

- Each mode has its own folder with its `sqlux.ini` (sQLux reads it from the current folder):
  `build/run`, `build/shot-run`, `build/mcp`. Written by `tools/sqlux-ini.sh`. Nothing goes into the home folder.
- `RAM1_` is a temporary folder (`build/*/ram1`), cleaned when sQLux exits.
- SDL2 is found through `tools/cmake/SDL2Config.cmake` (pkg-config) instead of the system's
  `sdl2-config.cmake`, which fails when `/usr` is not readable (hardened systems).
- **Serial in the emulator is not the real QL's serial.** On a QL, reception runs through the 8049
  IPC and is known to lose characters at higher baud rates; sQLux connects `SER1`/`SER2` straight to
  the host device ("Serial reception through the IPC is not emulated yet", sQLux docs, `IPC_ROM`).
  A serial driver that works here proves the logic, not the speed.

## A new project: `make new`

```sh
make new DIR=../my-game              # NAME=mygame for the program (default: the folder's name)
cd ../my-game/platforms/ql && make run
```

writes a small C project that builds, runs and shoots at once:

- `my-game/core/` - the program (`main.c`: says hello, counts keys until RETURN) and
  `retro_platform.h`, the calls it may use: `rp_init`, `rp_clear`, `rp_print`, `rp_text`
  (text at a fixed place), `rp_clock` (a clock, `RP_HZ` counts a second), `rp_key`, `rp_wait_key`,
  `rp_stick` and `rp_fire` (joystick: CTL1, which the QL wires to the cursor keys and SPACE), `rp_exit`,
  and for games `rp_colour` (six colours), `rp_shape` (own characters) and `rp_tone` (sound).
  Here: white, red and green in mode 4, 60 columns, sound: the QL's second processor; `make run` has the sound on.
  The rules for portable C on all the kits' compilers are in that file.
- `my-game/platforms/ql/` - this machine's layer (`platform.c`, `platform.h`) and a `Makefile` with
  `make`, `make run`, `make shot`, `make disk`, `make clean` and `make program` (prints the program's path).

**The network** is there when a C file in `core/` says `#include "rp_net.h"`: `rp_net_get(host, path, answer, size)` fetches a
text from a web server; `rp_net_open`, `rp_net_send`, `rp_net_read` and `rp_net_close` are one TCP connection for a protocol
of your own. The same calls work on all nine machines; the rules are in `core/rp_net.h`. Without that line the
program stays as small as before. Here it uses [fujinet-ql](https://github.com/joergr72idb/fujinet-ql) with `lib/fujinet/`, in the emulator: the setup fetches it and builds its FujiNet-PC (part `fujinet`). A clone of your own next to the project or in its `devkits/` comes first.
Plain HTTP only. The network code is GPL-3, so a program that you pass on with it has to be GPL-3 too.

`core/` is the same in every kit with `make new`. Run `make new DIR=../my-game` in another kit (e.g.
`development-kit-zx-spectrum-and-spectranet`) and `platforms/zx-spectrum/` joins the project around the same core; files
already in `core/` are kept (only a `retro_platform.h` from an older kit that you did not change is
brought up to date, because the new machine needs its new calls). The project's Makefiles find the kit in `my-game/devkits/` or next to
the project folder; from anywhere else: `make DEV=/path/to/this/kit`.

The program is `build/ql/NAME`, in a 480 x 250 console window (80 x 25 characters). The key codes
(cursor keys 192-216, CTRL + left = delete, ENTER = 10) were checked in sQLux, which runs the QL's own
ROM.

`make` also writes qld's map, `build/ql/NAME.MAP`: the functions and global variables (in capitals, no
static ones). The Retro Workbench's inspector reads it, and `start_program` and `load_symbols` of `make
mcp` find it by themselves.

`build/NAME.lines` (since 2026-12-29) says which C line every address of the program belongs to: the Retro Workbench's
inspector shows the line and takes `main.c:24` as a breakpoint. `tools/clines.py` writes it at every build, from C68's `-g`; the program is compiled and linked once more for it;
the program itself is the same without it.

## Disk images: `make disk`

```sh
make disk PROGRAM=/path/to/game                    # -> /path/to/game.img     # IMAGE=path: somewhere else
```

A QL floppy image (DS/DD 720 KB, QDOS's QL5A format) with the program and a `BOOT` file (`10 EXEC_W flp1_game`), so the QL starts it when it boots from `flp1_`. [qltools](https://github.com/NormanDunbar/qltools) writes it (`tools/setup-linux.sh qltools`); it keeps C68 programs executable with the data space from their XTcc trailer. A `.` in the name becomes `_`. sQLux reads such images: `DEVICE = FLP1,game.img,qdos-native` (and `BOOT_DEVICE = FLP1`). Tested: sQLux boots the image and the `BOOT` file starts `hello`.
The Retro Workbench runs it after every good build when the project file says `"disk": true`.

## The kit for tools: `retrokit.json`

`retrokit.json` describes this kit for scripts and tools that drive several kits the same way
(format version 0.1): the machine and its screen, the languages and network library, the setup
script and its parts, the program formats and how a program is given (`PROGRAM=`), the commands
(`make check`, `make`, `make run`, `make shot`, `make mcp`, `make stop`), what a shot writes and how
long it runs (`SHOT_MS=`), the key script commands (with the core `wait Nms`, `type`, `key`, `joy`
that every kit understands), the MCP server and the ports. In a command, `{file}`, `{ms}` and
`{keys}` stand for the values a tool fills in. Every kit of the family has one in its top folder.

## The other kits

The same kind of kit - toolchain, emulator, headless `make shot` and an MCP server for AI agents - for other machines:

| Kit | Built on |
|---|---|
| [Atari 8-bit (XL/XE) and FujiNet](https://github.com/joergr72idb/development-kit-atari-xl-and-fujinet) | cc65, fujinet-lib, FastBasic, atari800 |
| [Commodore 64 and FujiNet](https://github.com/joergr72idb/development-kit-c64-and-fujinet) | cc65, fujinet-lib, VICE with FujiNet |
| [Amstrad CPC and the M4 board](https://github.com/joergr72idb/development-kit-cpc-and-m4) | SDCC, RASM, CPCSyntaxError with M4 |
| [Apple II and FujiNet](https://github.com/joergr72idb/development-kit-apple2-and-fujinet) | cc65, fujinet-lib, FujiNet Go Apple II |
| [Atari ST and STinG](https://github.com/joergr72idb/development-kit-atari-st-and-sting) | GCC (m68k-atari-mintelf), Hatari, EmuTOS |
| [IBM PC/AT and FujiNet](https://github.com/joergr72idb/development-kit-pc-and-fujinet) | Open Watcom, fujinet-lib, 86Box |
| [ZX Spectrum and the Spectranet](https://github.com/joergr72idb/development-kit-zx-spectrum-and-spectranet) | z88dk, Fuse |

## Built on the work of others

This kit is only glue: a setup script that downloads and builds other people's software at fixed
versions, plus a Makefile and settings that wire it together; the additions are the headless
`qlshot` hook and the `qlmcp` debugger in sQLux. **A warm thank you to all their maintainers and contributors!**

- [xtc68](https://codeberg.org/stronnag/xtc68) - the C68 cross compiler (Jonathan Hudson and contributors)
- [C68 for QDOS](https://sinclairql.net/djw/c/index.html) - the compiler and its runtime (Dave Walker and the C68 team), hosted by Dilwyn Jones
- [sQLux](https://github.com/SinclairQL/sQLux) - the emulator (Graeme Gregory and contributors), based on uQLX by Richard Zidlicky; its own licence (`COPYRIGHT` in its sources)
- [qltools](https://github.com/NormanDunbar/qltools) - QL floppy images for `make disk` (Giuseppe Zanetti, Richard Zidlicky, Jonathan Hudson, Norman Dunbar and others; "copyrighted software, but freely distributable", its `docs/changes.txt`)
- [GNU Binutils](https://www.gnu.org/software/binutils/) - the assembler for ROM images (`as`, `objcopy`; the GNU project, GPL), from the distribution
- [vasm](http://sun.hasenbraten.de/vasm/) by Volker Barthelmann and Frank Wille was the kit's assembler up to `v1.0`, thanks
- [Minerva](https://github.com/SinclairQL/sQLux/tree/master/roms) - the QL ROM by Laurence Reeves, released
  under the GPL by TF Services (Tony Firshman); comes with sQLux
- Toolkit II - the SuperBASIC extensions by Tony Tebby, freely available; comes with sQLux

**Underneath:** Debian/Ubuntu packages, [SDL](https://github.com/libsdl-org/SDL),
[CMake](https://github.com/Kitware/CMake), [Ninja](https://github.com/ninja-build/ninja) and
[Meson](https://github.com/mesonbuild/meson).

## Build your own reference library

The manuals of the time - programmer's references, technical guides, ROM listings, the
datasheets of the chips - are the best source for registers, addresses, timings and ROM or
operating system calls: better than memory, and much better than an AI's guess. This repository
cannot ship them, because most are still under copyright. **Everyone has to build their own
library.** Many Sinclair QL books and manuals are scanned on the Internet Archive
([archive.org](https://archive.org)); check the rights for each one before you download it.

Keep the PDFs next to the repositories, outside git, for example `../reference/<machine>/`, with a
text version of each (OCR, e.g. `ocrmypdf` and `pdftotext`) so that `grep` finds a register in
seconds. This repository's `CLAUDE.md` tells an AI agent to search that folder before it states a
hardware fact, and to name book and page; without the folder it says so instead of guessing.

## Licence

`lib/fujinet/` (the network code for programs): GPL-3.0. The kit's other files (scripts, samples, Makefile, MCP server, disassembler): MIT, see
[LICENSE](LICENSE). Each part it builds keeps its own licence (the `tools/patches/xtc68-*.patch`
files are offered under xtc68's). `tools/patches/sqlux-qlshot.patch`,
`tools/qlshot.c` and `tools/qlmcp.c` are built into sQLux and are offered under sQLux's licence as
well (its `COPYRIGHT`, which covers enhancements to the emulator and allows no further
restrictions).

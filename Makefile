# Development kit for the Sinclair QL (+ FujiNet, planned): xtc68 (C68 cross compiler: qcc, c68, as68, qld)
# with the C68 4.24f runtime, vasm (68000 assembler, Motorola syntax) and sQLux (emulator, Minerva 1.98
# ROM). All tools live in opt/ (built by tools/setup-linux.sh).
#
#   make              the samples: build/ql/hello (C + an assembler QDOS call), build/romhello.rom (vasm)
#   ROM=file          put a ROM image (16K) into the ROM port at $C000 (run and shot), e.g. ROM=build/romhello.rom
#   make run          start sQLux; WIN1_ = build/ql (or DIR=path/to/folder), BOOT='basic line' runs at start
#   make shot KEYS='wait 100; type exec_w win1_hello; key RETURN'
#                     headless run (no window): types KEYS, after FRAMES emulated frames (default 500,
#                     50 = 1 s) the screen -> build/shot.png; PEEK=addr:len dumps QL memory -> build/shot.peek.
#                     KEYS: wait N | type TEXT | key NAME (RETURN SPACE ESC TAB UP DOWN LEFT RIGHT F1-F5,
#                     CTRL+x ALT+x SHIFT+x) | shot NAME (extra screenshot build/shot-NAME.png)
#   SER2=/dev/pts/N   connect QL ser2 to a host serial device / pty (run and shot)
#   SPEED=0           unlimited speed instead of a real 7.5 MHz QL

DEV    := $(CURDIR)
QCC    := $(DEV)/opt/xtc68/bin/qcc
SQLUX  := $(DEV)/opt/sqlux/sqlux
VASM   := $(DEV)/opt/vasm/vasmm68k_mot
export PATH := $(DEV)/opt/xtc68/bin:$(PATH)

DIR    ?= $(DEV)/build/ql
FRAMES ?= 500
KEYS   ?=
PEEK   ?=
BOOT   ?=
SER2   ?=
ROM    ?=
export ROM
SDL_HEADLESS := SDL_VIDEODRIVER=offscreen SDL_AUDIODRIVER=dummy

.PHONY: all run shot clean

all: build/ql/hello build/romhello.rom

build/ql/hello: samples/hello.c samples/qdosver.s
	mkdir -p build/ql
	$(QCC) -O -o $@ samples/hello.c samples/qdosver.s

build/romhello.rom: samples/romhello.asm
	mkdir -p build
	$(VASM) -quiet -Fbin -m68000 -o $@ $<

# sQLux reads sqlux.ini from the current folder: each mode gets its own folder in build/
run:
	mkdir -p build/run build/run/ram1 "$(DIR)"
	tools/sqlux-ini.sh build/run/sqlux.ini "$(abspath $(DIR))" $(DEV)/build/run/ram1 "$(SER2)"
	cd build/run && $(SQLUX) -f sqlux.ini $(if $(BOOT),-b '$(BOOT)')

shot:
	mkdir -p build/shot-run build/shot-run/ram1 build/logs "$(DIR)"
	tools/sqlux-ini.sh build/shot-run/sqlux.ini "$(abspath $(DIR))" $(DEV)/build/shot-run/ram1 "$(SER2)"
	rm -f build/shot.png build/shot-*.png build/shot.peek
	cd build/shot-run && $(SDL_HEADLESS) QLSHOT_OUT=$(DEV)/build/shot QLSHOT_FRAMES=$(FRAMES) \
	  QLSHOT_KEYS='$(KEYS)' QLSHOT_PEEK='$(PEEK)' timeout 600 $(SQLUX) -f sqlux.ini $(if $(BOOT),-b '$(BOOT)') \
	  > $(DEV)/build/logs/shot.log 2>&1 || { cat $(DEV)/build/logs/shot.log; exit 1; }
	@grep 'qlshot' build/logs/shot.log
	@echo "screenshot: build/shot.png"

clean:
	rm -rf build/ql build/romhello.rom build/shot* build/run

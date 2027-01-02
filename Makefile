# Development kit for the Sinclair QL (+ FujiNet, planned): xtc68 (C68 cross compiler: qcc, c68, as68, qld)
# with the C68 4.24f runtime, GNU as for the 68000 (ROM images; apt: binutils-m68k-linux-gnu) and sQLux
# (emulator, Minerva 1.98 ROM). The tools live in opt/ (built by tools/setup-linux.sh or
# tools/setup-macos.sh), GNU as comes from apt or Homebrew.
#
#   make              the samples: build/ql/hello (C + an assembler QDOS call), build/romhello.rom (GNU as)
#   ROM=file          put a ROM image (16K) into the ROM port at $C000 (run and shot), e.g. ROM=build/romhello.rom
#   SHOT_MS=ms        how long make shot runs, in milliseconds (the unit every kit understands)
#   make check        is the kit ready? tools, ROMs, system programs: ok / MISSING + the fix
#   make run          start sQLux; WIN1_ = build/ql (or DIR=path/to/folder), BOOT='basic line' runs at start
#   make shot KEYS='wait 100; type exec_w win1_hello; key RETURN'
#                     headless run (no window): types KEYS, after FRAMES emulated frames (default 500,
#                     50 = 1 s) the screen -> build/shot.png; PEEK=addr:len dumps QL memory -> build/shot.peek.
#                     KEYS: wait N | type TEXT | key NAME (RETURN SPACE ESC TAB UP DOWN LEFT RIGHT F1-F5,
#                     CTRL+x ALT+x SHIFT+x) | shot NAME (extra screenshot build/shot-NAME.png)
#   PROGRAM=path/name a QDOS program of your own (e.g. a C68 executable) for run, shot and mcp: its folder
#                     becomes WIN1_ (DIR), run and shot start it with EXEC_W win1_name (unless BOOT is
#                     given), mcp's start_program runs it (PROG) - the name every kit understands
#   make new DIR=../my-game   a new C project from template/: my-game/core/ (the program, shared by the
#                     kits) + my-game/platforms/ql/ (this machine's layer + Makefile); NAME=name for the
#                     program (default: the folder's name). Another kit's make new adds its machine.
#   make disk PROGRAM=path/name   a QL floppy image (720 KB, QL5A) with the program and a BOOT file that starts
#                     it (EXEC_W flp1_name): IMAGE=path (default: beside the program, .img); qltools
#   SER2=/dev/pts/N   connect QL ser2 to a host serial device / pty (run and shot)
#   SPEED=0           unlimited speed instead of a real 7.5 MHz QL
#   make mcp          sQLux for an AI agent: tools/ql_mcp.py (.mcp.json) drives and debugs it through the
#                     socket build/mcp/ql.sock (tools/qlmcp.c inside sQLux); MCP_HIDDEN=1 without a window,
#                     PROG=name: the program in DIR that the agent's start_program runs (EXEC_W win1_name)

DEV    := $(CURDIR)
QCC    := $(DEV)/opt/xtc68/bin/qcc
SQLUX  ?= $(DEV)/opt/sqlux/sqlux
# the system ROM (tools/sqlux-ini.sh's SYSROM): its font reads the text of a shot (tools/qltext.py)
QLROM  := $(DEV)/opt/sqlux/roms/Minerva_1.98a1.bin
# GNU as + objcopy for the 68000 (Debian/Ubuntu package binutils-m68k-linux-gnu, Homebrew
# m68k-elf-binutils on macOS) - from PATH
DARWIN  := $(filter Darwin,$(shell uname -s))
SETUP   := tools/setup-$(if $(DARWIN),macos,linux).sh
M68K    := $(if $(DARWIN),m68k-elf,m68k-linux-gnu)
M68K_PKG := $(if $(DARWIN),brew install m68k-elf-binutils,sudo apt install binutils-m68k-linux-gnu)
M68K_AS      ?= $(M68K)-as
M68K_OBJCOPY ?= $(M68K)-objcopy
export PATH := $(DEV)/opt/xtc68/bin:$(PATH)

DIR    ?= $(DEV)/build/ql
FRAMES ?= 500
# SHOT_MS=ms: how long make shot runs, in milliseconds - the unit all kits share; here
# 50 frames per second, counted from power-on (emulated frames) (FRAMES= still works and wins)
SHOT_MS ?=
ifneq ($(SHOT_MS),)
ifneq ($(shell printf '%s' '$(SHOT_MS)' | grep -x '[0-9][0-9]*'),$(SHOT_MS))
$(error SHOT_MS=$(SHOT_MS): a number of milliseconds, e.g. SHOT_MS=5000)
endif
ifeq ($(origin FRAMES),file)
FRAMES := $(shell echo $$(( ($(SHOT_MS) * 50 + 500) / 1000 )))
endif
endif
KEYS   ?=
PEEK   ?=
PROG   ?=
MCP_HIDDEN ?=
BOOT   ?=
SER2   ?=
# PROGRAM=file: see above (DIR=, PROG= and BOOT= still work and win)
PROGRAM ?=
ifneq ($(PROGRAM),)
ifeq ($(origin DIR),file)
DIR    := $(abspath $(dir $(PROGRAM)))
endif
ifeq ($(origin PROG),file)
PROG   := $(notdir $(PROGRAM))
endif
ifeq ($(origin BOOT),file)
run shot: BOOT := EXEC_W win1_$(notdir $(PROGRAM))
endif
endif
ROM    ?=
export ROM
# macOS: SDL3 (behind sdl2-compat) gives every window OpenGL by default, which the offscreen driver
# cannot create - SDL_VIDEO_EXTERNAL_CONTEXT=1 turns that default off
SDL_HEADLESS := SDL_VIDEODRIVER=offscreen SDL_AUDIODRIVER=dummy$(if $(DARWIN), SDL_VIDEO_EXTERNAL_CONTEXT=1)

.PHONY: all run shot mcp clean check disk new versions

all: build/ql/hello build/romhello.rom

build/ql/hello: samples/hello.c samples/qdosver.s
	mkdir -p build/ql
	$(QCC) -O -ms -o $@ samples/hello.c samples/qdosver.s

build/romhello.rom: samples/romhello.s
	mkdir -p build
	$(M68K_AS) -m68000 -o build/romhello.o $<
	$(M68K_OBJCOPY) -O binary build/romhello.o $@

# sQLux reads sqlux.ini from the current folder: each mode gets its own folder in build/
run:
	mkdir -p build/run build/run/ram1 "$(DIR)"
	tools/sqlux-ini.sh build/run/sqlux.ini "$(abspath $(DIR))" $(DEV)/build/run/ram1 "$(SER2)"
	cd build/run && $(SQLUX) -f sqlux.ini $(if $(BOOT),-b '$(BOOT)')

shot:
	mkdir -p build/shot-run build/shot-run/ram1 build/logs "$(DIR)"
	tools/sqlux-ini.sh build/shot-run/sqlux.ini "$(abspath $(DIR))" $(DEV)/build/shot-run/ram1 "$(SER2)"
	rm -f build/shot.png build/shot-*.png build/shot.peek build/shot.txt
	cd build/shot-run && $(SDL_HEADLESS) QLSHOT_OUT=$(DEV)/build/shot QLSHOT_FRAMES=$(FRAMES) \
	  QLSHOT_KEYS='$(KEYS)' QLSHOT_PEEK='$(PEEK)' timeout 600 $(SQLUX) -f sqlux.ini $(if $(BOOT),-b '$(BOOT)') \
	  > $(DEV)/build/logs/shot.log 2>&1 || { cat $(DEV)/build/logs/shot.log; exit 1; }
	@grep 'qlshot' build/logs/shot.log
	@python3 -I tools/qltext.py build/shot.png $(QLROM) build/shot.txt
	@echo "screenshot: build/shot.png, text screen: build/shot.txt"

# the socket and what the MCP server needs to know (WIN1_, PROG) in build/mcp; sQLux ends with quit
mcp:
	mkdir -p build/mcp build/mcp/ram1 build/logs "$(DIR)"
	tools/sqlux-ini.sh build/mcp/sqlux.ini "$(abspath $(DIR))" $(DEV)/build/mcp/ram1 "$(SER2)"
	printf '{"win1": "%s", "prog": "%s"}\n' "$(abspath $(DIR))" "$(PROG)" > build/mcp/session.json
	cd build/mcp && $(if $(MCP_HIDDEN),$(SDL_HEADLESS)) QLMCP_SOCK=$(DEV)/build/mcp/ql.sock \
	  $(SQLUX) -f sqlux.ini $(if $(BOOT),-b '$(BOOT)') 2>&1 | tee $(DEV)/build/logs/mcp.log

# make check: is the kit ready? Every tool, ROM and system program the targets need: ok, MISSING
# (with the command that fixes it) or optional; it fails (make exits non-zero) when something required is missing
# make versions: what this kit has built on this computer, one "name: version" line per part
# (git checkouts in src/, versions in download names, tools from apt/brew) - for bug reports
versions:
	@tools/versions.sh 'GNU as (68000)=$(M68K_AS) --version'
	@d=opt/fujinet-ql; [ ! -e $$d/.git ] || echo "fujinet-ql: $$(git -C $$d describe --tags --always)"

check:
	@ok=1; \
	need() { if [ -n "$$1" ] && [ -e "$$1" ]; then printf 'ok        %s\n' "$$2"; else printf 'MISSING   %s - %s\n' "$$2" "$$3"; ok=0; fi; }; \
	cmd()  { if command -v "$$1" >/dev/null 2>&1; then printf 'ok        %s\n' "$$1"; else printf 'MISSING   %s - %s\n' "$$1" "$$2"; ok=0; fi; }; \
	may()  { if [ -e "$$1" ]; then printf 'ok        %s\n' "$$2"; else printf 'optional  %s - %s\n' "$$2" "$$3"; fi; }; \
	tested() { v=$$($$2 2>/dev/null | grep -oE '[0-9]+\.[0-9]+(\.[0-9]+)?' | head -1); [ -n "$$v" ] || return 0; \
	  if [ "$$v" = "$$3" ]; then printf 'ok        %s %s (the tested version)\n' "$$1" "$$v"; \
	  else printf 'note      %s %s here, the kit was tested with %s: builds and shots may differ\n' "$$1" "$$v" "$$3"; fi; }; \
	for u in $(DEV)/opt/.*-unfinished; do [ -e "$$u" ] || continue; n=$${u##*/.}; \
	  printf 'MISSING   %s is only half built - run %s again\n' "$${n%-unfinished}" '$(SETUP)'; ok=0; done; \
	may '$(QLTOOLS)' 'qltools (make disk)' 'not there: $(SETUP) qltools'; \
	need '$(QCC)' 'xtc68 qcc' '$(SETUP) xtc68'; \
	need '$(DEV)/opt/xtc68/share/qdos/lib' 'C68 runtime' '$(SETUP) c68'; \
	cmd '$(M68K_AS)' '$(M68K_PKG) (GNU as for the 68000: ROM images)'; \
	cmd '$(M68K_OBJCOPY)' '$(M68K_PKG)'; \
	tested 'GNU as (68000)' '$(M68K_AS) --version' '2.46'; \
	need '$(SQLUX)' 'sQLux' '$(SETUP) sqlux'; \
	need '$(QLROM)' 'Minerva 1.98 ROM (also the font for build/shot.txt)' '$(SETUP) sqlux'; \
	may '$(DEV)/opt/fujinet-ql/build/fujinet-pc/fujinet' 'fujinet-ql (the network, rp_net.h)' 'not there: $(SETUP)'; \
	cmd 'python3' '$(if $(DARWIN),xcode-select --install,sudo apt install python3)'; \
	if [ $$ok = 1 ]; then echo "the kit is ready"; else echo "the kit is NOT ready: see MISSING above"; exit 1; fi

clean:
	rm -rf build/ql build/romhello.rom build/romhello.o build/shot* build/run build/mcp

# make new: core/ only where a file is missing (a second kit keeps the project's own program);
# DIR and NAME only from the command line (WSL sets NAME in the environment: the computer's
# name; the QL kit has a DIR of its own)
NEW_MACHINE := ql
NEW_NAME     = $(shell printf %s '$(if $(filter command line,$(origin NAME)),$(NAME),$(notdir $(abspath $(DIR))))' | tr A-Z a-z | tr -cd a-z0-9)
new:
	@[ '$(origin DIR)' = 'command line' ] || { echo 'usage: make new DIR=../my-game [NAME=mygame]'; exit 2; }
	@[ ! -e '$(DIR)/platforms/$(NEW_MACHINE)' ] || { echo '$(DIR)/platforms/$(NEW_MACHINE) exists already'; exit 1; }
	@n='$(NEW_NAME)'; n=$${n:-hello}; t='$(DIR)/platforms/$(NEW_MACHINE)'; \
	mkdir -p '$(DIR)/core' "$$t" || exit 1; \
	sh template/update-core.sh '$(DIR)/core' || exit 1; \
	for f in template/core/*; do \
	    if cmp -s "$$f" '$(DIR)/core/'$${f##*/}; then :; \
	    elif [ -e '$(DIR)/core/'$${f##*/} ]; then echo "$(DIR)/core/$${f##*/} is there already: kept"; \
	    else cp "$$f" '$(DIR)/core/' || exit 1; fi; done; \
	for f in template/platforms/$(NEW_MACHINE)/* template/platforms/$(NEW_MACHINE)/.gitignore; do \
	    sed "s/@NAME@/$$n/g" "$$f" > "$$t/$${f##*/}" || exit 1; done; \
	echo "$$t: $$n for the $(NEW_MACHINE) - next: cd $$t && make run"; \
	case '$(abspath $(DIR))' in '$(abspath ..)'/*) ;; *) \
	    echo "(the project is not next to this kit: build there with make DEV=$(CURDIR))";; esac

# make disk: the program on a QL floppy image of its own (DS/DD, 720 KB, QDOS's QL5A format), for a
# disk interface with a Gotek, a FujiNet or sQLux (DEVICE = FLP1,file,qdos-native). qltools writes
# C68 programs as executables with the data space from their XTcc trailer. A BOOT file starts the
# program when the QL boots from flp1_. qltools turns '.' in a name into '_' (QDOS style).
QLTOOLS := $(DEV)/opt/qltools/qltools
IMAGE   ?= $(basename $(PROGRAM)).img
QLNAME  := $(shell printf '%s' '$(notdir $(PROGRAM))' | tr . _)
disk:
	@[ -f '$(PROGRAM)' ] || { echo "make disk: PROGRAM=file is missing or does not exist"; exit 2; }
	@[ -x '$(QLTOOLS)' ] || { echo "make disk needs qltools: $(SETUP) qltools"; exit 2; }
	@mkdir -p '$(dir $(IMAGE))'
	@if [ '$(suffix $(PROGRAM))' = .img ]; then [ '$(abspath $(PROGRAM))' = '$(abspath $(IMAGE))' ] || cp '$(PROGRAM)' '$(IMAGE)'; else \
	  rm -rf build/disk '$(IMAGE)' && mkdir -p build/disk && cp '$(PROGRAM)' 'build/disk/$(QLNAME)' && \
	  printf '10 EXEC_W flp1_%s\n' '$(QLNAME)' > build/disk/BOOT && \
	  '$(QLTOOLS)' '$(abspath $(IMAGE))' -fdd '$(shell printf '%.10s' '$(QLNAME)')' >/dev/null && \
	  ( cd build/disk && '$(QLTOOLS)' '$(abspath $(IMAGE))' -W BOOT '$(QLNAME)' ) >/dev/null && rm -rf build/disk; fi
	@echo "disk image: $(IMAGE)"

# @NAME@ - Sinclair QL (xtc68/C68), made with `make new` of development-kit-ql-and-fujinet.
#
#   make           build/ql/@NAME@ (a QDOS program): the C files in ../../core/ together with platform.c
#   make run       the kit's sQLux with the program (its folder is WIN1_, EXEC_W win1_@NAME@)
#   make shot      a run without a window in the kit: build/shot.png + build/shot.txt
#                  (SHOT_MS=20000, KEYS='wait 15000ms; type AB; key ENTER')
#   make disk      @NAME@.img, a QL floppy with the program and a BOOT file (the kit's make disk)
#   make program   prints the program's path (for tools)
#   make clean
#
# The kit is looked for in ../../devkits/ and next to the project folder; or make DEV=/path/to/kit.

KIT     := development-kit-ql-and-fujinet
NAME    := @NAME@
TOP     := $(abspath ../..)
DEV     ?= $(firstword $(wildcard $(TOP)/devkits/$(KIT) $(abspath $(TOP)/../$(KIT))))
ifeq ($(DEV),)
$(error the QL kit $(KIT) is neither in $(TOP)/devkits/ nor next to $(TOP): make DEV=/path/to/kit)
endif
QCC     := $(DEV)/opt/xtc68/bin/qcc
export PATH := $(DEV)/opt/xtc68/bin:$(PATH)
SHOT_MS ?= 20000
KEYS    ?=

CORE    := $(wildcard ../../core/*.c)
HDRS    := $(wildcard ../../core/*.h) platform.h
PROG    := build/ql/$(NAME)

.PHONY: all run shot disk program clean
.DELETE_ON_ERROR:
all: $(PROG)

$(PROG): $(CORE) platform.c $(HDRS)
	mkdir -p build/ql
	$(QCC) -O -ms -I. -I../../core -o $@ $(CORE) platform.c

run: $(PROG)
	SOUND=4 $(MAKE) -C $(DEV) run PROGRAM=$(CURDIR)/$(PROG)

shot: $(PROG)
	$(MAKE) -C $(DEV) shot PROGRAM=$(CURDIR)/$(PROG) SHOT_MS=$(SHOT_MS) KEYS='$(KEYS)'
	mkdir -p build && cp $(DEV)/build/shot.png $(DEV)/build/shot.txt build/

disk: $(PROG)
	$(MAKE) -C $(DEV) disk PROGRAM=$(CURDIR)/$(PROG) IMAGE=$(CURDIR)/$(NAME).img

program:
	@echo $(CURDIR)/$(PROG)

clean:
	rm -rf build $(NAME).img

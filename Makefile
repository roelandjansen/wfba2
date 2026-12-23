# SPDX-License-Identifier: GPL-3.0-or-later
#
# wfba2 top-level Makefile (Linux, SDL2)
#
# make [DEBUG=1]
# make test
# make shot            renders the main window to build/<variant>/shot.png
# make static          build/<variant>/wfba2-static: SDL2 linked in (glibc, X11 / Wayland,
#                      ALSA / PulseAudio stay shared), and stripped copies to compare sizes
# make static SDL2_SRC=build   the same with SDL2 built from source (tools/sdl2-static.sh,
#                      build/sdl2-static): only glibc linked; for distributions without
#                      a static libSDL2.a (openSUSE Tumbleweed)
# make dist-static     make dist with the static program: ...-linux-<arch>-static.tar.gz
# make deploy-static   make deploy with that archive (SDL2_SRC=build works for both)
# make install-static  make install with the static program (make uninstall removes it)
#                      SDL2_SRC not given: system where a libSDL2.a is found, else build
# make dist            build/<variant>/dist/wfba2-<version>-linux-<arch>.tar.gz: the program,
#                      its rig files and the licences
# make deploy          make dist unpacked into DEPLOY_DIR (~/wfba2, replaced whole), with the
#                      menu entry and a desktop launcher: the archive tested in one step
# make install         the program, rig files, menu entry and icon under PREFIX (/usr/local);
#                      run it as root yourself, or PREFIX=~/.local; DESTDIR for staging
# make uninstall       removes them again (same PREFIX)
# make clean
#

DEBUG ?= 0

ifeq ($(DEBUG),1)
BUILD ?= build/debug
else
BUILD ?= build/release
endif

.DEFAULT_GOAL := all

include mk/flags.mk
include mk/app.mk
include mk/wfba2.mk

.PHONY: all clean test shot dist deploy install uninstall

# keep object files of test programs (otherwise removed as intermediates)
.SECONDARY:

all: $(OUT)

clean:
	rm -rf -- $(BUILD)

-include $(DEPS)

# SPDX-License-Identifier: GPL-3.0-or-later
#
# wfba2's own sources, program, tests and the screenshot target
#

SRC_WFBA2_APP := $(wildcard src/app/*.c)
SRC_WFBA2_UI  := $(wildcard src/ui/*.c)
SRC_WFBA2     := src/main.c $(SRC_WFBA2_APP) $(SRC_WFBA2_UI)
SRC_FAKERIG_LIB := tools/fakerig/fakerig.c

# wfba2 code: "app/...", "ui/..." from src/, the core from the submodule root
C_WFBA2_FLAGS := $(C_STD_FLAGS) $(C_WARN_FLAGS) $(C_OPT_FLAGS) $(C_SAN_FLAGS) -MMD -MP \
	-Isrc -Itools -I$(APP)

# UI code also sees LVGL and SDL (as system headers: their warnings are not ours)
C_WFBA2_UI_FLAGS := -DLV_CONF_INCLUDE_SIMPLE -Isrc/ui -I$(BUILD)/gen -isystem $(APP)/third_party/lvgl $(C_SDL_CFLAGS)

$(OBJDIR)/src/app/%.o: src/app/%.c
	@mkdir -p -- $(dir $@)
	$(CC) $(C_WFBA2_FLAGS) -I$(BUILD)/gen -c -o $@ $<

$(OBJDIR)/src/ui/%.o: src/ui/%.c
	@mkdir -p -- $(dir $@)
	$(CC) $(C_WFBA2_FLAGS) $(C_WFBA2_UI_FLAGS) -c -o $@ $<

$(OBJDIR)/src/main.o: src/main.c
	@mkdir -p -- $(dir $@)
	$(CC) $(C_WFBA2_FLAGS) $(C_WFBA2_UI_FLAGS) -c -o $@ $<


#
# Help > About: the wfba2 and libx6100_app commits, in a header rewritten only when
# they change (so a commit rebuilds the one file that shows them)
#

C_VERSION_H := $(BUILD)/gen/version.h

.PHONY: FORCE
FORCE:

$(C_VERSION_H): FORCE
	@mkdir -p -- $(dir $@)
	@printf '#define WFBA2_VERSION "%s"\n#define WFBA2_CORE_VERSION "%s"\n' \
		"$$(git describe --tags --match 'v[0-9]*' --always --dirty 2>/dev/null || printf 'unknown')" \
		"$$(git -C $(APP) describe --tags --match 'v[0-9]*' --always --dirty 2>/dev/null || printf 'unknown')" > $@.tmp
	@if cmp -s -- $@.tmp $@; then rm -f -- $@.tmp; else mv -f -- $@.tmp $@; fi

$(OBJDIR)/src/ui/ui_about.o $(OBJDIR)/src/app/fdv_glue.o: $(C_VERSION_H)
OBJS := $(call objs,$(SRC_WFBA2) $(SRC_APP) $(SRC_APP_AUDIO) $(SRC_LVGL))
DEPS := $(OBJS:.o=.d)

OUT := $(BUILD)/wfba2

#
# FreeDV RADE (2026-12-24; libx6100_app additions 91 / 92): rade_c built from source by the core's tools/rade-build.sh
# under build/rade (once, both variants), its static archives linked into the program.
# Its Opus (1.6.1, with the vocoders) then serves the core too: the core's own copy
# (1.5.2) is left out of the program, the same API. make RADE=0 builds without it (the
# FreeDV window then says so); the tests always link the stub
#
RADE ?= 1
RADE_DIR := build/rade
# The call sign text (FreeDV reliable text, freedv-backend: C++) first, then RADE and Opus
RADE_LIBS := $(RADE_DIR)/install/lib/librade_text.a $(RADE_DIR)/install/lib/librade_internal.a \
	$(RADE_DIR)/install/lib/libopus.a
# rade_text is C++: its runtime (libc++ on macOS)
C_CXX_RT := $(if $(filter Darwin,$(shell uname -s)),-lc++,-lstdc++)
FDV_OBJ := $(OBJDIR)/$(APP)/core/fdv.o
FDV_STUB_OBJ := $(OBJDIR)/$(APP)/core/fdv_stub.o

ifeq ($(RADE),1)
OBJS_PROG := $(filter-out $(call objs,$(SRC_OPUS)),$(OBJS))
LIBS_PROG := $(RADE_LIBS)
LDLIBS_PROG := $(C_CXX_RT)

$(RADE_LIBS) &:
	$(APP)/tools/rade-build.sh $(RADE_DIR) >/dev/null

$(FDV_OBJ): $(APP)/core/fdv.c $(RADE_LIBS)
	@mkdir -p -- $(dir $@)
	$(CC) $(C_CORE_FLAGS) -DFDV_RADE -isystem $(RADE_DIR)/install/include -c -o $@ $<
else
OBJS_PROG := $(OBJS)
LIBS_PROG :=
LDLIBS_PROG :=

$(FDV_OBJ): $(APP)/core/fdv.c
	@mkdir -p -- $(dir $@)
	$(CC) $(C_CORE_FLAGS) -c -o $@ $<
endif

$(FDV_STUB_OBJ): $(APP)/core/fdv.c
	@mkdir -p -- $(dir $@)
	$(CC) $(C_CORE_FLAGS) -c -o $@ $<

#
# C4FM's speech (2027-01-02; libx6100_app addition 96): mbelib built from source by the
# core's tools/mbe-build.sh under build/mbe (once, both variants) and linked in. make MBE=0
# builds without it: call signs, modes and the heard list, no speech; the tests always do
#
MBE ?= 1
MBE_DIR := build/mbe
MBE_LIBS := $(MBE_DIR)/install/lib/libmbe.a
C4FM_OBJ := $(OBJDIR)/$(APP)/core/c4fm.o
C4FM_STUB_OBJ := $(OBJDIR)/$(APP)/core/c4fm_stub.o

ifeq ($(MBE),1)
LIBS_PROG += $(MBE_LIBS)

$(MBE_LIBS):
	$(APP)/tools/mbe-build.sh $(MBE_DIR) "$(CC)" >/dev/null

$(C4FM_OBJ): $(APP)/core/c4fm.c $(MBE_LIBS)
	@mkdir -p -- $(dir $@)
	$(CC) $(C_CORE_FLAGS) -DC4FM_MBE -isystem $(MBE_DIR)/install/include -c -o $@ $<
endif

$(C4FM_STUB_OBJ): $(APP)/core/c4fm.c
	@mkdir -p -- $(dir $@)
	$(CC) $(C_CORE_FLAGS) -c -o $@ $<

$(OUT): $(OBJS_PROG) $(LIBS_PROG)
	$(CC) $(LDFLAGS_ALL) -o $@ $(OBJS_PROG) $(LIBS_PROG) $(LDLIBS_PROG) $(LDLIBS_ALL)

#
# make static (2026-12-23): SDL2 linked in (libSDL2.a), the rest shared: glibc and the
# desktop libraries SDL talks to (X11 / Wayland, ALSA / PulseAudio), which have no static
# library on most distributions and belong to the machine it runs on anyway. Also a
# stripped copy, the size to compare with a stripped normal build
#

C_COMMA := ,
STATIC_OUT := $(BUILD)/wfba2-static
# rade_text's C++ runtime inside too on Linux (2026-12-31): a build on a new distribution would
# otherwise ask for its libstdc++, and a desktop without one would not start it
LDLIBS_STATIC_PROG := $(if $(filter Darwin,$(shell uname -s)),$(LDLIBS_PROG),$(if $(LDLIBS_PROG),-static-libgcc -Wl$(C_COMMA)-Bstatic -lstdc++ -Wl$(C_COMMA)-Bdynamic))
C_SDL_STATIC_DEPS := $(filter-out -lSDL2,$(shell pkg-config --libs --static sdl2 2>/dev/null))

.PHONY: static
static: $(STATIC_OUT)
	strip -o $(STATIC_OUT)-stripped $(STATIC_OUT)
	strip -o $(OUT)-stripped $(OUT)
	@ls -l $(OUT) $(OUT)-stripped $(STATIC_OUT) $(STATIC_OUT)-stripped | awk '{ printf "%10d  %s\n", $$5, $$9 }'

# system: the distribution's libSDL2.a; build: SDL2 from source (below). Not given: system
# where the compiler finds a libSDL2.a, else build (2026-12-23: plain make dist-static on
# openSUSE Tumbleweed stopped at "cannot find -lSDL2")
C_SYS_SDL2_A := $(shell $(CC) -print-file-name=libSDL2.a 2>/dev/null)
SDL2_SRC ?= $(if $(filter /%,$(C_SYS_SDL2_A)),system,build)

# SDL2_SRC as last linked (2026-12-23): rewritten only when it changes, so switching
# between system and build relinks the static program
SDL2_SRC_STAMP := $(BUILD)/sdl2-src.stamp

.PHONY: FORCE
FORCE:

$(SDL2_SRC_STAMP): FORCE
	@mkdir -p $(BUILD)
	@if [ "$$(cat $@ 2>/dev/null)" != "$(SDL2_SRC)" ]; then printf '%s\n' "$(SDL2_SRC)" > $@; fi

ifeq ($(SDL2_SRC),build)
#
# SDL2_SRC=build (2026-12-23): SDL2 from source, static, by tools/sdl2-static.sh under
# build/sdl2-static (shared by both variants, built once). It loads X11 / Wayland / ALSA /
# PulseAudio itself at start, so only glibc is linked; for distributions without a static
# libSDL2.a (openSUSE Tumbleweed). Its link flags come from its sdl2.pc, read when linking
#
SDL2_STATIC_DIR := build/sdl2-static
SDL2_STATIC_LIB := $(SDL2_STATIC_DIR)/install/lib/libSDL2.a

$(SDL2_STATIC_LIB):
	tools/sdl2-static.sh $(SDL2_STATIC_DIR) >/dev/null

$(STATIC_OUT): $(OBJS_PROG) $(LIBS_PROG) $(OUT) $(SDL2_STATIC_LIB) $(SDL2_SRC_STAMP)
	$(CC) $(LDFLAGS_ALL) -o $@ $(OBJS_PROG) $(LIBS_PROG) $(LDLIBS_STATIC_PROG) $(SDL2_STATIC_LIB) \
		$$(PKG_CONFIG_PATH=$(SDL2_STATIC_DIR)/install/lib/pkgconfig pkg-config --libs --static sdl2 | \
		sed -e 's/-lSDL2//' -e 's/-L[^ ]*//g') -lm -lpthread -ldl
else
$(STATIC_OUT): $(OBJS_PROG) $(LIBS_PROG) $(OUT) $(SDL2_SRC_STAMP)
	$(CC) $(LDFLAGS_ALL) -o $@ $(OBJS_PROG) $(LIBS_PROG) $(LDLIBS_STATIC_PROG) -Wl,-Bstatic -lSDL2 -Wl,-Bdynamic $(C_SDL_STATIC_DEPS) -lm -lpthread -ldl
endif

#
# Unit tests: each tests/*.c is one program, linked with wfba2's app layer and the core
#

SRC_TESTS := $(wildcard tests/*.c)
TEST_BINS := $(patsubst tests/%.c,$(BUILD)/tests/%,$(SRC_TESTS))
DEPS += $(patsubst %.o,%.d,$(call objs,$(SRC_TESTS)))

$(OBJDIR)/tests/%.o: tests/%.c
	@mkdir -p -- $(dir $@)
	$(CC) $(C_WFBA2_FLAGS) -c -o $@ $<

$(BUILD)/tests/%: $(OBJDIR)/tests/%.o $(call objs,$(SRC_WFBA2_APP)) $(FDV_STUB_OBJ) $(C4FM_STUB_OBJ) \
		$(filter-out $(FDV_OBJ) $(C4FM_OBJ),$(call objs,$(SRC_FAKERIG_LIB) $(SRC_APP) $(SRC_APP_AUDIO)))
	@mkdir -p -- $(dir $@)
	$(CC) $(LDFLAGS_ALL) -o $@ $^ $(LDLIBS_ALL)

test: $(TEST_BINS)
	@if [ -z "$(TEST_BINS)" ]; then printf '%s\n' 'no tests'; fi
	@for T in $(TEST_BINS); do printf 'run %s\n' "$$T"; "$$T" || exit 1; done

#
# Render the main window without a display (SDL dummy video) to a PNG
#

shot: $(OUT)
	SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy WFBA2_CONFIG_DIR=$(BUILD)/shot-config \
		$(OUT) --shot $(BUILD)/shot.ppm
	pnmtopng $(BUILD)/shot.ppm > $(BUILD)/shot.png
	@printf 'wrote %s\n' "$(BUILD)/shot.png"

#
# fakerig: a fake Icom LAN radio (tools/fakerig), also linked into the tests
#

SRC_FAKERIG     := tools/fakerig/main.c $(SRC_FAKERIG_LIB)
FAKERIG         := $(BUILD)/fakerig
DEPS            += $(patsubst %.o,%.d,$(call objs,$(SRC_FAKERIG)))

$(OBJDIR)/tools/fakerig/%.o: tools/fakerig/%.c
	@mkdir -p -- $(dir $@)
	$(CC) $(C_WFBA2_FLAGS) -c -o $@ $<

$(FAKERIG): $(filter-out $(FDV_OBJ) $(C4FM_OBJ),$(call objs,$(SRC_FAKERIG) $(SRC_APP))) $(FDV_STUB_OBJ) $(C4FM_STUB_OBJ)
	$(CC) $(LDFLAGS_ALL) -o $@ $^ $(LDLIBS_ALL)

all: $(FAKERIG)

#
# The release archive: the program, the rig files it reads, the licences (tools/dist.sh)
#

dist: $(OUT)
	tools/dist.sh $(OUT) $(APP) $(BUILD)/dist

#
# make deploy: make dist, unpacked into DEPLOY_DIR (replaced as a whole), the menu entry
# and a desktop launcher pointing at it (tools/deploy.sh); for testing the archive here
#

DEPLOY_DIR ?= $(HOME)/wfba2

deploy: dist
	tools/deploy.sh "$(BUILD)/dist/$$(cat $(BUILD)/dist/LATEST)" "$(DEPLOY_DIR)"

#
# make dist-static / deploy-static (2026-12-23): the same with the static program (make
# static, SDL2_SRC as there), the archive named ...-static, SDL2's licence in licences/.
# deploy-static replaces DEPLOY_DIR as deploy does
#

# SDL2's licence: from the source build, else the distribution's copy (recursive: looked up
# when the archive is made, after SDL2 is built)
SDL2_LICENCE = $(firstword $(wildcard $(SDL2_STATIC_DIR)/SDL2-*/LICENSE.txt) \
	$(wildcard /usr/share/doc/libsdl2-dev/copyright /usr/share/doc/libsdl2-2.0-0/copyright \
	/usr/share/licenses/SDL2/LICENSE.txt /usr/share/licenses/libSDL2-2_0-0/LICENSE.txt))

.PHONY: dist-static deploy-static
dist-static: $(STATIC_OUT)
	tools/dist.sh $(STATIC_OUT) $(APP) $(BUILD)/dist -static $(SDL2_LICENCE)

deploy-static: dist-static
	tools/deploy.sh "$(BUILD)/dist/$$(cat $(BUILD)/dist/LATEST)" "$(DEPLOY_DIR)"

#
# make install / make uninstall under PREFIX (tools/install.sh); no elevation is done here
#

PREFIX ?= /usr/local
DESTDIR ?=

install: $(OUT)
	tools/install.sh install $(OUT) $(APP) $(PREFIX) $(DESTDIR)

# make install-static (2026-12-23): the same with the static program and SDL2's licence;
# make uninstall removes either
.PHONY: install-static
install-static: $(STATIC_OUT)
	WFBA2_SDL2_LICENCE="$(SDL2_LICENCE)" tools/install.sh install $(STATIC_OUT) $(APP) $(PREFIX) $(DESTDIR)

uninstall:
	tools/install.sh uninstall $(PREFIX) $(DESTDIR)

# SPDX-License-Identifier: GPL-3.0-or-later
#
# Sources taken from the libx6100_app submodule, built with wfba2's flags:
#
#	core/, model/            libx6100_app, GPL-3.0-or-later, -Werror as there
#	platform/native/audio_sdl.c   SDL2 RX / TX audio (from phase 2)
#	third_party/opus         libopus 1.5.2, BSD, float build, no DNN
#	third_party/adpcm        adpcm-xq, BSD
#	third_party/lvgl         LVGL 9.2.2, MIT, configured by src/ui/lv_conf.h
#
# The submodule itself is never modified.
#

# Override to build against another libx6100_app checkout: make APP=../libx6100_app BUILD=build/dev
APP ?= third_party/libx6100_app

ifeq ($(wildcard $(APP)/core/session.h),)
$(error $(APP) is missing: run git submodule update --init --recursive)
endif

# The submodule at another commit than wfba2 records (a git pull does not move it):
# stop with what to run, not with compile errors. Not for APP=..., not outside git
ifeq ($(APP),third_party/libx6100_app)
C_SUBMODULE_STATE := $(shell git submodule status -- $(APP) 2>/dev/null | cut -c1)
ifeq ($(C_SUBMODULE_STATE),+)
$(error $(APP) is not at the commit wfba2 needs: run git submodule update --init --recursive)
endif
ifeq ($(C_SUBMODULE_STATE),-)
$(error $(APP) is not checked out: run git submodule update --init --recursive)
endif
endif

SRC_CORE := $(wildcard $(APP)/core/*.c) $(wildcard $(APP)/model/*.c)

C_OPUS_DIR := $(APP)/third_party/opus

include $(C_OPUS_DIR)/silk_sources.mk
include $(C_OPUS_DIR)/celt_sources.mk
include $(C_OPUS_DIR)/opus_sources.mk

SRC_OPUS := $(addprefix $(C_OPUS_DIR)/,$(SILK_SOURCES) $(SILK_SOURCES_FLOAT) $(CELT_SOURCES) \
	$(OPUS_SOURCES) $(OPUS_SOURCES_FLOAT))

SRC_ADPCM := $(APP)/third_party/adpcm/adpcm-lib.c $(APP)/third_party/adpcm/adpcm-dns.c

SRC_LVGL := $(shell find $(APP)/third_party/lvgl/src -name '*.c' | sort)

# The core includes "core/..." and "model/..." from the submodule root
C_CORE_FLAGS := $(C_STD_FLAGS) $(C_WARN_FLAGS) $(C_OPT_FLAGS) $(C_SAN_FLAGS) -MMD -MP -I$(APP)

C_OPUS_FLAGS := -DOPUS_BUILD -DUSE_ALLOCA -DHAVE_LRINTF -DHAVE_LRINT '-DPACKAGE_VERSION="1.5.2"' \
	-I$(C_OPUS_DIR)/include -I$(C_OPUS_DIR)/celt -I$(C_OPUS_DIR)/silk -I$(C_OPUS_DIR)/silk/float

# Not our code, kept unmodified: no -Werror / -Wconversion
C_TP_FLAGS := -std=gnu11 -w $(C_TP_OPT) $(C_SAN_FLAGS) -MMD -MP

C_LVGL_FLAGS := -DLV_CONF_INCLUDE_SIMPLE -Isrc/ui -I$(APP)/third_party/lvgl $(C_SDL_CFLAGS)

$(OBJDIR)/$(APP)/core/%.o: $(APP)/core/%.c
	@mkdir -p -- $(dir $@)
	$(CC) $(C_CORE_FLAGS) -c -o $@ $<

$(OBJDIR)/$(APP)/model/%.o: $(APP)/model/%.c
	@mkdir -p -- $(dir $@)
	$(CC) $(C_CORE_FLAGS) -c -o $@ $<

$(OBJDIR)/$(C_OPUS_DIR)/%.o: $(C_OPUS_DIR)/%.c
	@mkdir -p -- $(dir $@)
	$(CC) $(C_TP_FLAGS) $(C_OPUS_FLAGS) -c -o $@ $<

$(OBJDIR)/$(APP)/third_party/adpcm/%.o: $(APP)/third_party/adpcm/%.c
	@mkdir -p -- $(dir $@)
	$(CC) $(C_TP_FLAGS) -c -o $@ $<

$(OBJDIR)/$(APP)/third_party/lvgl/%.o: $(APP)/third_party/lvgl/%.c
	@mkdir -p -- $(dir $@)
	$(CC) $(C_TP_FLAGS) $(C_LVGL_FLAGS) -c -o $@ $<

# The core with its codecs: what the wfba2 program and the tests link against
SRC_APP := $(SRC_CORE) $(SRC_OPUS) $(SRC_ADPCM)

# SDL2 RX / TX audio of the native target: wfba2 and its tests (not fakerig)
SRC_APP_AUDIO := $(APP)/platform/native/audio_sdl.c

$(OBJDIR)/$(APP)/platform/native/%.o: $(APP)/platform/native/%.c
	@mkdir -p -- $(dir $@)
	$(CC) $(C_CORE_FLAGS) $(C_SDL_CFLAGS) -c -o $@ $<

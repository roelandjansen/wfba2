# SPDX-License-Identifier: GPL-3.0-or-later
#
# Compiler, flags and SDL2
#

CC ?= cc

C_STD_FLAGS  := -std=c11 -D_POSIX_C_SOURCE=200809L

# macOS hides mkdtemp() and friends behind _DARWIN_C_SOURCE when a strict
# POSIX level is requested; Linux/glibc exposes them already.
ifeq ($(shell uname -s),Darwin)
C_STD_FLAGS  += -D_DARWIN_C_SOURCE
endif
C_WARN_FLAGS := -Wall -Wextra -Werror -Wshadow -Wconversion

ifeq ($(DEBUG),1)
C_OPT_FLAGS := -O0 -g3
C_SAN_FLAGS := -fsanitize=address,undefined -fno-omit-frame-pointer
C_TP_OPT    := -O1 -g
else
C_OPT_FLAGS := -O2 -g -DNDEBUG
C_SAN_FLAGS :=
C_TP_OPT    := -O2 -g -DNDEBUG
endif

C_SDL_CFLAGS := $(patsubst -I%,-isystem %,$(shell pkg-config --cflags sdl2 2>/dev/null))
C_SDL_LIBS   := $(shell pkg-config --libs sdl2 2>/dev/null)

ifeq ($(C_SDL_LIBS),)
$(error SDL2 not found via pkg-config, install the SDL2 development package)
endif

OBJDIR := $(BUILD)/obj

# Objects for a list of sources: build/<variant>/obj/<path>.o
objs = $(patsubst %.c,$(OBJDIR)/%.o,$(1))

LDFLAGS_ALL := $(C_SAN_FLAGS)
LDLIBS_ALL  := $(C_SDL_LIBS) -lm -lpthread -ldl

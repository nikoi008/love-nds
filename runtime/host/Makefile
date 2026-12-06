# love-nds host test build (Linux / macOS / MSYS2 with gcc or clang).
#
#   make            -> build/lnds-host (AddressSanitizer + UBSan)
#   make SAN=       -> without sanitizers
#   make CMOD_DIR=d BIN=build/lnds-host-c
#                   -> also link a game's inline C (the .c files lovends
#                      wrote to d with `lovends stage --c-out d`)
#
# Compiles the portable runtime (source/ minus *_ds.c and main.c) with the
# same Lua configuration as the DS build, plus the host replacements in
# this directory. Needs libpng and zlib.

CC      ?= cc
SAN     ?= -fsanitize=address,undefined -fno-omit-frame-pointer -fno-sanitize-recover=undefined
OPT     ?= -O1 -g

SRC     := ../source
BUILD   := build
BIN     ?= $(BUILD)/lnds-host
CMOD_DIR ?=

PORTABLE := $(filter-out %_ds.c,$(wildcard $(SRC)/core/*.c $(SRC)/gfx/*.c \
            $(SRC)/input/*.c $(SRC)/lnds/*.c $(SRC)/fs/*.c $(SRC)/audio/*.c))
LUA      := $(wildcard $(SRC)/lua/*.c)
HOST     := $(wildcard *.c)
# The ARM7 sound driver and the WavPack decoder run in the host build too,
# against the software sound chip in snd7_hw_host.c.
ARM7     := ../arm7/snd7.c ../arm7/mstream.c
WAVPACK  := $(wildcard ../vendor/wavpack/*.c)

OBJS    := $(patsubst $(SRC)/%.c,$(BUILD)/src/%.o,$(PORTABLE) $(LUA)) \
           $(patsubst %.c,$(BUILD)/host/%.o,$(HOST)) \
           $(patsubst ../arm7/%.c,$(BUILD)/arm7/%.o,$(ARM7)) \
           $(patsubst ../vendor/wavpack/%.c,$(BUILD)/wavpack/%.o,$(WAVPACK))
CMOD_OBJS := $(if $(CMOD_DIR),$(patsubst $(CMOD_DIR)/%.c,$(BUILD)/cmod/%.o,$(wildcard $(CMOD_DIR)/*.c)))

DEFINES := -DLNDS_HOST -DLUA_32BITS=1 -DLNDS_LUA51_TOSTRING -DLUA_USE_POSIX
CFLAGS  := -std=gnu11 $(OPT) -Wall -Wextra $(SAN) $(DEFINES) \
           -I. -I$(SRC) -I$(SRC)/lua -I../arm7 -I../common -I../vendor/wavpack \
           -I$(BUILD)/gen
LDLIBS  := -lpng -lz -lm

.PHONY: all clean

all: $(BIN)

$(BIN): $(OBJS) $(CMOD_OBJS)
	$(CC) $(CFLAGS) -o $@ $^ $(LDLIBS)

# Same symbols as BlocksDS' bin2c generates for prelude/*.bin (name_bin,
# name_bin_size, 4-byte aligned).
PRELUDE_H := $(patsubst ../prelude/%.bin,$(BUILD)/gen/%_bin.h,$(wildcard ../prelude/*.bin))

$(BUILD)/gen/%_bin.h: ../prelude/%.bin
	@mkdir -p $(dir $@)
	@size=$$(wc -c < $<); \
	{ echo '#pragma once'; echo '#include <stdint.h>'; \
	  echo "#define $*_bin_size ($$size)"; \
	  echo "static const uint8_t $*_bin[$$size] __attribute__((aligned(4))) = {"; \
	  xxd -i < $<; echo '};'; } > $@

$(BUILD)/src/lnds/vm.o $(BUILD)/src/lnds/l_font.o: $(PRELUDE_H)

$(BUILD)/src/%.o: $(SRC)/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c -o $@ $<

$(BUILD)/host/%.o: %.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c -o $@ $<

$(BUILD)/arm7/%.o: ../arm7/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c -o $@ $<

# A game's inline C: built like on the DS, at the runtime's warning level.
$(BUILD)/cmod/%.o: $(CMOD_DIR)/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c -o $@ $<

# Third-party decoder: not held to our warning level.
$(BUILD)/wavpack/%.o: ../vendor/wavpack/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -w -c -o $@ $<

clean:
	rm -rf $(BUILD)

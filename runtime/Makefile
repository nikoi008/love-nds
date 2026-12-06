# love-nds runtime: a combined ARM9 + ARM7 BlocksDS ROM project.
#
#   ARM9  game, Lua, graphics, input, audio feeding   (source/, prelude/)
#   ARM7  sound driver and WavPack music decoder       (arm7/, vendor/wavpack/)
#
# Build (from an MSYS2 shell):
#   source env.sh
#   make                    -> runtime.nds
#   make GAME=../examples/x -> put a game into the ROM's own NitroFS
#   make CMOD_DIR=build/cmod/x -> also link a game's inline C (see below)
#
# This file only chooses sources, defines and libraries; the compiling is done
# by BlocksDS's own rom_arm9arm7 makefiles, so toolchain updates are picked up.

BLOCKSDS            ?= /opt/wonderful/thirdparty/blocksds/core
BLOCKSDSEXT         ?= /opt/wonderful/thirdparty/blocksds/external
WONDERFUL_TOOLCHAIN ?= /opt/wonderful

NAME          := runtime
GAME_TITLE    := love-nds runtime
GAME_SUBTITLE := LOVE for Nintendo DS
GAME_AUTHOR   := love-nds
GAME_ICON     ?= $(BLOCKSDS)/sys/icon.gif

# The game directory packed into NitroFS. Overridable: make GAME=../examples/x
GAME       ?= ../examples/hello
NITROFSDIR := $(GAME)

MK := $(BLOCKSDS)/sys/default_makefiles/rom_arm9arm7

# Lua: 32-bit integers and floats. Measured on melonDS (docs/verification.md):
# 1.15-1.57x faster than int64/double on every benchmark, half the peak heap.
DEFINES := -DLUA_32BITS=1 -DLNDS_LUA51_TOSTRING

# Test-only switches, e.g. make TEST_DEFINES=-DLNDS_TEST_AUTORESTART=120
# (make clean first: the BlocksDS makefiles do not track flag changes).
DEFINES += $(TEST_DEFINES)

ifeq ($(VERBOSE),1)
V :=
else
V := @
endif

ROM := $(NAME).nds
ARM9_ELF := build/arm9.elf

# Inline C (docs/inline-c.md): lovends writes the C from a game's --[[C
# blocks into CMOD_DIR/src and runs `make CMOD_DIR=...`. Those files are
# compiled into the ARM9 binary, which is linked to CMOD_DIR/arm9.elf and
# packed into CMOD_DIR/runtime.nds; the runtime's own objects in build/arm9
# are shared, and build/arm9.elf and runtime.nds are left alone.
CMOD_DIR ?=
ARM9_SOURCEDIRS := source
ARM9_OUT :=
ifneq ($(CMOD_DIR),)
ARM9_SOURCEDIRS += $(CMOD_DIR)/src
ARM9_ELF := $(CMOD_DIR)/arm9.elf
ARM9_OUT := ELF=$(ARM9_ELF) MAP=$(CMOD_DIR)/arm9.map
ROM := $(CMOD_DIR)/runtime.nds
endif

# Variables the BlocksDS sub-makefiles read (they take them with ?=).
# -Wextra on our own code; the vendored Lua and WavPack are warning-clean at
# -Wall or ignored by it.
EXPORT_COMMON := BLOCKSDS="$(BLOCKSDS)" BLOCKSDSEXT="$(BLOCKSDSEXT)" \
                 WONDERFUL_TOOLCHAIN="$(WONDERFUL_TOOLCHAIN)"
ARM9_VARS := SOURCEDIRS="$(ARM9_SOURCEDIRS)" INCLUDEDIRS="source source/lua common" \
             BINDIRS="prelude" DEFINES="$(DEFINES)" LIBS="-lnds9" CFLAGS="-Wextra"
ARM7_VARS := SOURCEDIRS="arm7 vendor/wavpack" \
             INCLUDEDIRS="arm7 common vendor/wavpack" LIBS="-lnds7"

.PHONY: all clean arm9 arm7

all: $(ROM)

arm9:
	$(V)+env $(EXPORT_COMMON) $(ARM9_VARS) $(MAKE) -f $(MK)/Makefile.arm9 --no-print-directory $(ARM9_OUT)

arm7:
	$(V)+env $(EXPORT_COMMON) $(ARM7_VARS) $(MAKE) -f $(MK)/Makefile.arm7 --no-print-directory

# Combine the title strings.
GAME_FULL_TITLE := $(GAME_TITLE);$(GAME_SUBTITLE);$(GAME_AUTHOR)

$(ROM): arm9 arm7
	@echo "  NDSTOOL $@"
	$(V)$(BLOCKSDS)/tools/ndstool/ndstool -c $@ \
		-7 build/arm7.elf -9 $(ARM9_ELF) \
		-b $(GAME_ICON) "$(GAME_FULL_TITLE)" \
		-d $(NITROFSDIR)

clean:
	@echo "  CLEAN"
	$(V)env $(EXPORT_COMMON) $(ARM9_VARS) $(MAKE) -f $(MK)/Makefile.arm9 clean --no-print-directory
	$(V)env $(EXPORT_COMMON) $(ARM7_VARS) $(MAKE) -f $(MK)/Makefile.arm7 clean --no-print-directory
	$(V)rm -rf build $(ROM)

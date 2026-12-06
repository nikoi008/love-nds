# love-nds runtime: a combined ARM9 + ARM7 BlocksDS ROM project.
#
#   ARM9  game, Lua, graphics, input, audio feeding   (source/, prelude/)
#   ARM7  sound driver and WavPack music decoder       (arm7/, vendor/wavpack/)
#
# Build (from an MSYS2 shell):
#   source env.sh
#   make                    -> runtime.nds
#   make GAME=../examples/x -> put a game into the ROM's own NitroFS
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

# Variables the BlocksDS sub-makefiles read (they take them with ?=).
# -Wextra on our own code; the vendored Lua and WavPack are warning-clean at
# -Wall or ignored by it.
EXPORT_COMMON := BLOCKSDS="$(BLOCKSDS)" BLOCKSDSEXT="$(BLOCKSDSEXT)" \
                 WONDERFUL_TOOLCHAIN="$(WONDERFUL_TOOLCHAIN)"
ARM9_VARS := SOURCEDIRS="source" INCLUDEDIRS="source source/lua common" \
             BINDIRS="prelude" DEFINES="$(DEFINES)" LIBS="-lnds9" CFLAGS="-Wextra"
ARM7_VARS := SOURCEDIRS="arm7 vendor/wavpack" \
             INCLUDEDIRS="arm7 common vendor/wavpack" LIBS="-lnds7"

.PHONY: all clean arm9 arm7

all: $(ROM)

arm9:
	$(V)+env $(EXPORT_COMMON) $(ARM9_VARS) $(MAKE) -f $(MK)/Makefile.arm9 --no-print-directory

arm7:
	$(V)+env $(EXPORT_COMMON) $(ARM7_VARS) $(MAKE) -f $(MK)/Makefile.arm7 --no-print-directory

# Combine the title strings.
GAME_FULL_TITLE := $(GAME_TITLE);$(GAME_SUBTITLE);$(GAME_AUTHOR)

$(ROM): arm9 arm7
	@echo "  NDSTOOL $@"
	$(V)$(BLOCKSDS)/tools/ndstool/ndstool -c $@ \
		-7 build/arm7.elf -9 build/arm9.elf \
		-b $(GAME_ICON) "$(GAME_FULL_TITLE)" \
		-d $(NITROFSDIR)

clean:
	@echo "  CLEAN"
	$(V)env $(EXPORT_COMMON) $(ARM9_VARS) $(MAKE) -f $(MK)/Makefile.arm9 clean --no-print-directory
	$(V)env $(EXPORT_COMMON) $(ARM7_VARS) $(MAKE) -f $(MK)/Makefile.arm7 clean --no-print-directory
	$(V)rm -rf build $(ROM)

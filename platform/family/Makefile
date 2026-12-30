# SPDX-License-Identifier: GPL-3.0-only
# Andamento's family host on the Daisy Seed: one of Theo's FM-1 firmwares (family/<NAME>, its adapter <NAME>.c and its
# source list <NAME>.mk here) with the board's own code, platform/daisy/main.cpp, unchanged (fam_core.c gives it
# tessera_core.h). One firmware a build:
#   make NAME=insular LIBDAISY_DIR=~/src/libDaisy     build/insular/insular_daisy.bin (and .elf, .map), and the memory check
#   make NAME=insular program-dfu                      flash it over USB (the Daisy bootloader's DFU window)
# Needs arm-none-eabi-gcc and a built libDaisy (its own `make`), as platform/daisy.

NAME ?= insular
TARGET = $(NAME)_daisy
APP_TYPE ?= BOOT_QSPI
LIBDAISY_DIR ?= ../../../libDaisy
TOP = ../..
DAISY = ../daisy

include $(NAME).mk
# each firmware its own build folder: theirs share file names (engine.c, synth.c, ui.c ..), whose objects would otherwise
# be taken for another's. (override: libDaisy's Makefile sets BUILD_DIR = build, and its rule makes it with a plain mkdir)
override BUILD_DIR = build/$(NAME)
$(shell mkdir -p build)
# the board's SD card (card.cpp, as Andamento's own build): the firmware's flash is kept there (fam_core.c). FatFs's long
# names need its code page's tables, which libdaisy.a leaves out
CPP_SOURCES = $(DAISY)/main.cpp $(DAISY)/card.cpp
C_SOURCES = fam_core.c $(NAME).c $(addprefix $(TOP)/,$(FAM_SRC)) $(LIBDAISY_DIR)/Middlewares/Third_Party/FatFs/src/option/ccsbcs.c
C_INCLUDES = -I. -I$(DAISY) -I../andamento $(addprefix -I$(TOP)/,$(FAM_INC)) \
    -I$(LIBDAISY_DIR)/Middlewares/Patched/ST/STM32_USB_Device_Library/Class/CDC/Inc   # (main.cpp: its USB state)
# (the firmwares' warnings are checked by their own builds; a call to a function this build lacks still stops it)
CFLAGS += -w
C_STANDARD += -Werror=implicit-function-declaration

ifneq ($(APP_TYPE),BOOT_QSPI)
$(error platform/family: tessera_daisy.lds is the BOOT_QSPI memory map; other APP_TYPEs need their own)
endif
LDSCRIPT = $(DAISY)/tessera_daisy.lds
# SLOT=1: linked to start at this firmware's slot in platform/chooser/slots.mk instead, for the chooser (platform/chooser:
# every firmware in the flash at once), in build/slot/<NAME>/; `make NAME=reel SLOT=1 program-dfu` writes that slot
# alone. Without SLOT: at 0x90040000, where the bootloader starts it, as the one firmware on the Seed
ifdef SLOT
include ../chooser/slots.mk
ifeq ($(SLOT_ORIGIN_$(NAME)),)
$(error platform/family: no slot $(NAME) in platform/chooser/slots.mk)
endif
override BUILD_DIR = build/slot/$(NAME)
$(shell mkdir -p build/slot)
LDSCRIPT = $(BUILD_DIR)/slot.lds
.DEFAULT_GOAL := all                    # (the rule below is not the goal)
FLASH_ADDRESS = $(SLOT_ORIGIN_$(NAME))
$(BUILD_DIR)/slot.lds: $(DAISY)/tessera_daisy.lds ../chooser/slots.mk
	@mkdir -p $(BUILD_DIR)
	sed 's/ORIGIN = 0x90040000, LENGTH = 7936K/ORIGIN = $(SLOT_ORIGIN_$(NAME)), LENGTH = $(SLOT_SIZE_$(NAME))/' $< > $@
	grep -q 'ORIGIN = $(SLOT_ORIGIN_$(NAME)),' $@
$(BUILD_DIR)/$(TARGET).elf: $(BUILD_DIR)/slot.lds
endif

SYSTEM_FILES_DIR = $(LIBDAISY_DIR)/core
include $(SYSTEM_FILES_DIR)/Makefile

# ITCM (tessera_daisy.lds includes itcm.ld): the firmware's voices (FAM_HOT, its units that run for every sample; or, in a
# firmware that is one unit, as Achuma, its functions in the section .fam_hot) and the host's block, while they fit in
# 60 KB; the rest runs from QSPI through the cache
LDFLAGS += -L$(BUILD_DIR)
$(BUILD_DIR)/$(TARGET).elf: $(BUILD_DIR)/itcm.ld
$(BUILD_DIR)/itcm.ld: $(NAME).mk Makefile
	@mkdir -p $(BUILD_DIR)
	printf '/* platform/family/Makefile: %s */\n%s\n*fam_core.o(.text.tessera_core_block)\n' "$(NAME)" \
	    "$(foreach u,$(FAM_HOT),*$(u).o(.text .text.*)) *(.fam_hot .fam_hot.*)" > $@

.PHONY: memcheck
all: memcheck
memcheck: $(BUILD_DIR)/$(TARGET).elf
	python3 $(DAISY)/memcheck.py $<
	@arm-none-eabi-size -A $< | awk '$$1 == ".itcm_text" { print "ITCM: " $$2 " B" }'

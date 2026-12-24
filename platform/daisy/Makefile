# SPDX-License-Identifier: GPL-3.0-only
# Andamento: Tessera's core on a Daisy Seed (platform/daisy/README.md).
#   make LIBDAISY_DIR=~/src/libDaisy          build/tessera_daisy.bin (and .elf, .map), and the memory check
#   make program-dfu                           flash it over USB (the Daisy bootloader's DFU window)
# Needs arm-none-eabi-gcc and a built libDaisy (its own `make`). The tables are made here at 48 kHz.

TARGET = tessera_daisy
# the Daisy bootloader runs it from the 8 MB QSPI flash
APP_TYPE ?= BOOT_QSPI
LIBDAISY_DIR ?= ../../../libDaisy
TESSERA = ../..
GEN = build/gen

CPP_SOURCES = main.cpp
C_SOURCES = tessera_core.c
C_INCLUDES = -I$(GEN) -I$(TESSERA)/firmware/src -I. \
    -I$(LIBDAISY_DIR)/Middlewares/Patched/ST/STM32_USB_Device_Library/Class/CDC/Inc   # (main.cpp: its USB state)
C_DEFS = -DMELODEE_USB_HOST=0 -DMELODEE_USB_AUDIO=0 -DMELODEE_ACCESS=0 -DMELODEE_PLAITS=1

# libDaisy's QSPI memory map with Tessera's audio path in ITCM and DTCM (tessera_daisy.lds)
ifneq ($(APP_TYPE),BOOT_QSPI)
$(error platform/daisy: tessera_daisy.lds is the BOOT_QSPI memory map; other APP_TYPEs need their own)
endif
LDSCRIPT = tessera_daisy.lds

SYSTEM_FILES_DIR = $(LIBDAISY_DIR)/core
include $(SYSTEM_FILES_DIR)/Makefile

# Tessera's warnings are checked by its own builds, so the kinds its sources raise here are off (after libDaisy's
# flags, whose -Wall would turn them back on). A call to a function this build lacks stops it: under -w it compiled as
# an implicit declaration and failed only at the link, or not at all while nothing called it yet
CFLAGS += -Wno-unused-function -Wno-unused-variable -Wno-misleading-indentation -Wno-enum-compare -Wno-parentheses
C_STANDARD += -Werror=implicit-function-declaration   # (C only: C_STANDARD is libDaisy's C-only flags)

# MACRO's C++: Plaits and stmlib (firmware/third_party/mi) and macro_glue.cc, the list and flags in plaits_sources.sh.
# libDaisy's rules know only .cpp, so .cc gets its own, into build/mi/ (Plaits' file names are not unique by name alone
# across folders forever). Not libDaisy's CPPFLAGS: its forced -include stm32h7xx.h clashes with Plaits' TEST (a
# register of that name); -fno-math-errno lets sqrtf be the FPU's vsqrt. They run from QSPI, not ITCM: itcm_pick.py
# reads only tessera_core.o
PLAITS_SRC := $(shell sh plaits_sources.sh $(TESSERA))
PLAITS_OBJ := $(patsubst $(TESSERA)/%.cc,$(BUILD_DIR)/mi/%.o,$(PLAITS_SRC))
OBJECTS += $(PLAITS_OBJ)
$(BUILD_DIR)/$(TARGET).elf: $(PLAITS_OBJ)
$(BUILD_DIR)/mi/%.o: $(TESSERA)/%.cc plaits_sources.sh
	@mkdir -p $(dir $@)
	$(CXX) -c $(MCU) $(OPT) $(CPP_STANDARD) -fno-exceptions -fno-rtti -fno-threadsafe-statics -fno-math-errno \
	    -fdata-sections -ffunction-sections -w $(shell sh plaits_sources.sh --flags $(TESSERA)) $< -o $@

# ITCM: what fits of the audio path, picked from the compiled core (itcm_pick.py; tessera_daisy.lds includes it)
LDFLAGS += -L$(BUILD_DIR)
$(BUILD_DIR)/$(TARGET).elf: $(BUILD_DIR)/itcm.ld tessera_daisy.lds
$(BUILD_DIR)/itcm.ld: $(BUILD_DIR)/tessera_core.o itcm_pick.py
	python3 itcm_pick.py $< $@

# after the link: nothing left uncopied, and where the audio path landed (memcheck.py)
.PHONY: memcheck
all: memcheck
memcheck: $(BUILD_DIR)/$(TARGET).elf
	python3 memcheck.py $<

# the generated headers, as tools/build.py makes them, with the tables at the Daisy's 48 kHz
GEN_HEADERS = $(GEN)/melodee_tables.h $(GEN)/melodee_fm6.h $(GEN)/pid_help.h $(GEN)/x0x_drum_tables.h
$(BUILD_DIR)/tessera_core.o: $(GEN_HEADERS)
$(GEN)/melodee_tables.h: $(TESSERA)/tools/gen_tables.py
	@mkdir -p $(GEN)
	MELODEE_FS=48000 python3 $< $@
$(GEN)/melodee_fm6.h: $(TESSERA)/tools/gen_fm6_patches.py
	@mkdir -p $(GEN)
	python3 $< $@
$(GEN)/pid_help.h: $(TESSERA)/tools/gen_help.py
	@mkdir -p $(GEN)
	python3 $< $@
$(GEN)/x0x_drum_tables.h: $(TESSERA)/tools/gen_909_tables.py
	@mkdir -p $(GEN)
	python3 $< $@

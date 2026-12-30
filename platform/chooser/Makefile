# SPDX-License-Identifier: GPL-3.0-only
# Andamento's firmware chooser and every firmware with it, for the Daisy Seed (README.md here):
#   make LIBDAISY_DIR=~/src/libDaisy      the chooser (build/chooser.bin), Andamento's firmware and the seven family ports
#                                         each built for its slot (slots.mk), and build/andamento_all.bin: all of them
#                                         in one file, to write at 0x90040000
#   make program-all                      write andamento_all.bin over USB (the Daisy bootloader's DFU window)
#   make program-dfu                      the chooser alone (each firmware alone: its own Makefile with SLOT, README.md)
# Needs arm-none-eabi-gcc and a built libDaisy (its own `make`), as platform/daisy.

TARGET = chooser
APP_TYPE ?= BOOT_QSPI
LIBDAISY_DIR ?= ../../../libDaisy
include slots.mk

CPP_SOURCES = main.cpp ../daisy/card.cpp
C_SOURCES = chooser.c $(LIBDAISY_DIR)/Middlewares/Third_Party/FatFs/src/option/ccsbcs.c
C_INCLUDES = -I. -I../andamento
# each slot's place and size, from slots.mk, for main.cpp
C_DEFS = $(foreach s,$(SLOTS),-DSLOT_ORIGIN_$(s)=$(SLOT_ORIGIN_$(s))u -DSLOT_SIZE_$(s)=$(patsubst %K,%,$(SLOT_SIZE_$(s)))u*1024u)
CFLAGS += -w
C_STANDARD += -Werror=implicit-function-declaration

ifneq ($(APP_TYPE),BOOT_QSPI)
$(error platform/chooser: the chooser is where the bootloader jumps: BOOT_QSPI)
endif
# libDaisy's QSPI layout, cut to the chooser's 256 KB: a chooser that grows into Andamento's slot stops its own link
LDSCRIPT = build/chooser.lds
$(shell mkdir -p build)
.DEFAULT_GOAL := everything

SYSTEM_FILES_DIR = $(LIBDAISY_DIR)/core
include $(SYSTEM_FILES_DIR)/Makefile

$(BUILD_DIR)/chooser.lds: $(SYSTEM_FILES_DIR)/STM32H750IB_qspi.lds slots.mk
	sed 's/ORIGIN = 0x90040000, LENGTH = 7936K/ORIGIN = $(CHOOSER_ORIGIN), LENGTH = $(CHOOSER_SIZE)/' $< > $@
	grep -q 'ORIGIN = $(CHOOSER_ORIGIN), LENGTH = $(CHOOSER_SIZE)' $@
$(BUILD_DIR)/$(TARGET).elf: $(BUILD_DIR)/chooser.lds

# every firmware for its slot, then all in one file
PORTS = $(filter-out andamento,$(SLOTS))
ALL_BIN = $(BUILD_DIR)/andamento_all.bin
.PHONY: everything slots $(SLOTS) program-all
everything: all slots
	python3 pack.py $(ALL_BIN) $(CHOOSER_ORIGIN) $(CHOOSER_SIZE) $(BUILD_DIR)/$(TARGET).bin \
	    $(SLOT_ORIGIN_andamento) $(SLOT_SIZE_andamento) ../daisy/build/slot/tessera_daisy.bin \
	    $(foreach s,$(PORTS),$(SLOT_ORIGIN_$(s)) $(SLOT_SIZE_$(s)) ../family/build/slot/$(s)/$(s)_daisy.bin)
slots: $(SLOTS)
andamento:
	$(MAKE) -C ../daisy SLOT=andamento LIBDAISY_DIR=$(abspath $(LIBDAISY_DIR))
$(PORTS):
	$(MAKE) -C ../family NAME=$@ SLOT=1 LIBDAISY_DIR=$(abspath $(LIBDAISY_DIR))
program-all:
	dfu-util -a 0 -s $(CHOOSER_ORIGIN):leave -D $(ALL_BIN) -d ,0483:$(USBPID)

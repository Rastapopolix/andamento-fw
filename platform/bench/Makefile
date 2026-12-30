# SPDX-License-Identifier: GPL-3.0-only
# Andamento's bench test (README.md here): a small firmware that tests the board a part at a time, over USB serial.
#   make LIBDAISY_DIR=~/src/libDaisy      build/andamento_bench.bin, for the Daisy bootloader (as the firmware)
#   make program-dfu                      flash it over USB (the bootloader's DFU window; needs dfu-util), or the web
#                                         programmer (README.md: Flash)
# (Only for the Daisy bootloader, in the QSPI flash: at about 145 KB it is too big for the chip's own 128 KB.)
# Needs arm-none-eabi-gcc and a built libDaisy (its own `make`). No Tessera core, no generated headers.

TARGET = andamento_bench
APP_TYPE ?= BOOT_QSPI
LIBDAISY_DIR ?= ../../../libDaisy
TESSERA = ../../tessera

CPP_SOURCES = bench.cpp
# FatFs's long names need its code page's tables, which libdaisy.a leaves out (as platform/daisy)
C_SOURCES = bench_screens.c $(LIBDAISY_DIR)/Middlewares/Third_Party/FatFs/src/option/ccsbcs.c
C_INCLUDES = -I. -I../daisy -I../andamento -I$(TESSERA)/firmware/src \
    -I$(LIBDAISY_DIR)/Middlewares/Patched/ST/STM32_USB_Device_Library/Class/CDC/Inc   # (bench.cpp: the USB state)
OPT = -O2

SYSTEM_FILES_DIR = $(LIBDAISY_DIR)/core
include $(SYSTEM_FILES_DIR)/Makefile

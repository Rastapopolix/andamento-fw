# Soft Wax's sources for Andamento: none apart, as platform/family/softwax.c includes app/wax_ui.c (which includes the rest,
# dsp/ with it); its voices, mix and echoes are marked SW_HOT, .fam_hot, for ITCM. Its dsp/ takes Tessera's fastmath.h (x0x),
# bside.c the 5 x 7 face and ATLAS's drum maps (tessera/firmware/src).
# Read by platform/family/Makefile and tests/and_tests.sh (family job): one line each, paths from the repo top
FAM_INC = family/softwax/app family/softwax/dsp tessera/firmware/src/x0x tessera/firmware/src
FAM_SRC =
FAM_HOT =

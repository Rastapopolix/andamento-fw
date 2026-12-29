# Rinse's sources for Andamento: none apart, as platform/family/rinse.c includes app/rinse_ui.c (which includes the rest,
# dsp/ with it); its voices and mix are marked RN_HOT, .fam_hot, for ITCM. Its dsp/ takes Tessera's fastmath.h (x0x).
# Read by platform/family/Makefile and tests/and_tests.sh (family job): one line each, paths from the repo top
FAM_INC = family/rinse/app tessera/firmware/src/x0x
FAM_SRC =
FAM_HOT =

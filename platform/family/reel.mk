# Reel's sources for Andamento: none apart, as platform/family/reel.c includes app/reel_ui.c (which includes the rest,
# dsp/ with it); its voices, mix and echoes are marked SW_HOT, .fam_hot, for ITCM. Its dsp/ takes Tessera's fastmath.h (x0x).
# Read by platform/family/Makefile and tests/and_tests.sh (family job): one line each, paths from the repo top
FAM_INC = family/reel/app tessera/firmware/src/x0x
FAM_SRC =
FAM_HOT =

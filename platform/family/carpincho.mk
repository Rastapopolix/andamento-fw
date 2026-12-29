# Carpincho's sources for Andamento (platform/family/carpincho.c is its adapter): as its web/build.sh lists them, each its
# own unit; FAM_HOT the units that run for every sample (ITCM on the board). Read by platform/family/Makefile and tests/and_tests.sh (family job): one line each, paths from the repo top
FAM_INC = family/carpincho/src
FAM_SRC = family/carpincho/src/engine.c family/carpincho/src/synth.c family/carpincho/src/ui.c family/carpincho/src/out.c family/carpincho/src/run.c
FAM_HOT = synth

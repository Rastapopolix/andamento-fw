# Insular's sources for Andamento (platform/family/insular.c is its adapter): as its web/build.sh lists them, each its
# own unit; FAM_HOT the units that run for every sample (ITCM on the board). Read by platform/family/Makefile and tests/and_tests.sh (family job): one line each, paths from the repo top
FAM_INC = family/insular/src
FAM_SRC = family/insular/src/engine.c family/insular/src/synth.c family/insular/src/ui.c family/insular/src/out.c family/insular/src/run.c family/insular/src/save.c
FAM_HOT = synth

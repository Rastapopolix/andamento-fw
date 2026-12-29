# Ferric's sources for Andamento (platform/family/ferric.c is its adapter, and includes the stand-in tape, web/wtape.c): as
# its web/build.sh lists them, each its own unit; FAM_HOT the units that run for every sample (ITCM on the board). Read by platform/family/Makefile and tests/and_tests.sh (family job): one line each, paths from the repo top
FAM_INC = family/ferric/src
FAM_SRC = family/ferric/src/tape.c family/ferric/src/wire.c family/ferric/src/synth.c family/ferric/src/ui.c
FAM_HOT = synth ferric

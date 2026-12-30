#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
# Andamento's host tests: the PC builds of Andamento's own code (platform/andamento) and of the shared core, all at the
# Daisy Seed's 48 kHz. No FM-1 package, JieLi toolchain or AC79 SDK is needed (tests/run_tests.sh, Tessera's runner,
# still wants them until the FM-1 is trimmed out of this tree). Run from anywhere:
#   tests/and_tests.sh                every job (the gate before a pull request; CI runs this)
#   tests/and_tests.sh regress and_ui only the jobs named
#   tests/and_tests.sh -v             every job's whole output (default: a line per job, a failure's own output)
#   tests/and_tests.sh --list         the job names
#   GOLDEN_UPDATE=1 tests/and_tests.sh regress   rewrites tests/golden_48k.txt: only after an intended change of sound
# Needs a C compiler (CC, default cc), Python 3 and Pillow (the generated headers; the screens' PNGs).
#
# ANDAMENTO (48 kHz, the virtual prototype's build flags, as web/andamento/build.sh):
#   oled_render   the SSD1322 driver through a model of the controller, each frame read back (tests/oled_render.c)
#   and_keys      the 16 keys and their RGB lights           and_home     HOME, DEPTH, the 8 lanes, ENERGY's arc
#   and_out       8 tracks: SOUND, MIDI, CV / gate           and_ui     both screens on every page, their layout
#   and_pics      the generators' pictures on GEN            and_master   the master bus (tilt EQ, compressor)
#   and_texture   the texture engine                     and_macro    the MACRO engine (Plaits, C++: needs c++)
#   and_project   the project (.tsp + XPID): new, round trip, Tessera's demos, unknown pids, clamping, refusals
#   and_mods      MOD's MODS and MATRIX: a mod made by the encoders, FUNC's jumps, MODE THRESH CLOCK, the grid, YES
#   and_files     projects on the SD card (a card in memory): names, a save a power cut can't half-write, PROJECTS's
#                 LOAD / SAVE / AUTO, autosave OFF by default, LAST at power-on, the page's screens
#   and_voice     the shared voice stage (tessera/firmware/src/vstage.c): filter types, CUT, RES, ENV, KEY, DRIVE, VEL
#   and_link      the panel over USB MIDI, both ends: and_link.c, and the page's seed.js (needs Node)
#   and_scan      the panel's shift registers: every input, bounce, fast turns, a panel part built
#   and_din       MIDI on the jacks: running status, clock inside a message, SysEx, a full queue
#   board_out     the board's CV DAC words, gate byte, lights and power-fail warning (platform/daisy/board_out.h)
#   bench         the bench test's names (against the panel's map), encoders, CV calibration, commands, MIDI in words
#                 (platform/bench/bench.h)
#   daisy_core    the Seed's own core with its own flags, played over USB: every track's sound, tracks 5..8 out
#   family        each of Theo's FM-1 firmwares in family/ on Andamento's family host (platform/family): sound, both
#                 screens, the controls, lights, MIDI (tests/family_test.c); and a firmware's own, if it has them
#                 (tests/family_<name>_test.c: Soft Wax's tempo, MIDI clock and pitch at 48 kHz); each one's flash kept on
#                 the SD card (tests/family_save_test.c: a fresh card, the next power-on, no card, a damaged file)
#   chooser       the power-on firmware chooser (platform/chooser/chooser.c): FIRMWARE.AND, which firmware starts, the
#                 list (keys, DATA, empty slots), FUNC through the scan, its screens
#   The screens' PNGs go to build/oled (tests/oled_render.py).
# CORE at 48 kHz (Tessera's core and its tests, from the tessera/ submodule, with the tables made at MELODEE_FS=48000,
# as platform/daisy/Makefile makes them; Andamento's own jobs above add platform/andamento/core_options.txt):
#   regress       golden renders (every engine x preset, voice modes, FX, a 4-track mix) against tests/golden_48k.txt,
#                 health (clipping, DC, level, voices freed, silence), voices and routing. (Its CPU budget counts
#                 instructions on macOS only; elsewhere it is not checked.)
#   fs_test       every engine in tune at 48 kHz as at 44.1, the 808 metal and PHYS decays
#   gen_test chain_test entries_test planner_test split_test recipes_test: the generators and the long-form layers
#   pid_test cord_test help_pack_test tables_test: parameter ids, cords, help texts, readouts
#   mod_test mod_spread_test fm6_test drum_test chord_test: modulation, FM6, the 808, chord keys
# Not here yet (their checks still assume 44.1 kHz in numbers or a baseline; tests/run_tests.sh runs them at 44.1):
#   tessera_test (tests/tessera_baseline.txt is 44.1 kHz's), follow_test, cordclock_test, noise_test, fx_test
#   (reverb rate conversion: 11025 Hz is FS / 4 only at 44.1).
set -u
cd "$(dirname "$0")/.."
OUT=build/andamento/host
LOG=$OUT/log
GEN=build/andamento/gen
CC="${CC:-cc} -ffp-contract=off -Wall -Wno-unused-function"
T=tessera                                         # Tessera's core: the submodule (git submodule update --init)
OPTS=$(cat platform/andamento/core_options.txt)     # Andamento's core options, as platform/daisy/Makefile builds them
CORE="-w -I$GEN -I$T/firmware/src -I$T/platform/core -I$T/tests -Itests"   # (the core's tests: as Tessera runs them)
AND="$CORE $OPTS -DMELODEE_USB_AUDIO=1 -DMELODEE_ACCESS=0 -DMELODEE_LOOK=1 -DMELODEE_FM6=1 -DMELODEE_PHYS=1"
PARALLEL=${PARALLEL:-$(getconf _NPROCESSORS_ONLN 2>/dev/null || echo 4)}
QUIET=1
PIL=0; python3 -c "import PIL" 2>/dev/null && PIL=1

JOBS="oled_render and_keys and_home and_out and_ui and_mods and_pics and_master and_texture and_macro and_project and_files and_voice and_link and_scan and_din board_out bench daisy_core family chooser
    regress fs_test gen_test chain_test entries_test planner_test split_test recipes_test
    pid_test cord_test help_pack_test tables_test mod_test mod_spread_test fm6_test drum_test chord_test"
WANT=
for a; do
    case $a in
        -v | --verbose) QUIET=0 ;;
        --list) echo $JOBS; exit 0 ;;
        -*) echo "usage: tests/and_tests.sh [-v] [--list] [JOB...]"; exit 2 ;;
        *) case " $(echo $JOBS) " in *" $a "*) WANT="$WANT $a" ;; *) echo "no job $a (--list)"; exit 2 ;; esac ;;
    esac
done
WANT=${WANT:-$JOBS}

# ------------------------------------------------------------------ setup ---
# the generated headers once, before the jobs (each used to make them itself, racing the others): build/gen at
# 44.1 kHz (fs_test compares against it) and build/andamento/gen at 48 (web/andamento/build.sh --headers)
mkdir -p "$OUT" "$LOG"
rm -f "$LOG"/*
start=$(date +%s)
[ -f $T/tools/gen_scales.py ] || { echo "tessera/ is empty: git submodule update --init"; exit 1; }
(cd $T && python3 tools/gen_scales.py --check) || exit 1
sh web/andamento/build.sh --headers > "$LOG/headers.txt" 2>&1 || { cat "$LOG/headers.txt"; echo "headers FAILED"; exit 1; }
[ -f $T/build/gen/x0x_drum_tables.h ] || python3 $T/tools/gen_909_tables.py $T/build/gen/x0x_drum_tables.h > /dev/null || exit 1

# ------------------------------------------------------------------- jobs ---
# In a job: build OUT SRC FLAGS... (tests/SRC.c -> $OUT/OUT), then the commands; a failure is a line in $LOG/<job>.fail.
fail() { echo "$1" >> "$LOG/$J.fail"; }
build() {
    local out=$1 src=tests/$2.c; shift 2
    [ -f "$src" ] || src=$T/$src                   # (Andamento's own tests here, the core's in the submodule)
    $CC "$@" -o "$OUT/$out" "$src" -lm -pthread || { fail "compile $src"; return 1; }
}
pngs() { [ $PIL = 0 ] || python3 tests/oled_render.py build/oled > /dev/null || fail "tests/oled_render.py"; }
# t TITLE FLAGS... [-- ARGS...]: tests/$J.c built with FLAGS and run with ARGS
t() {
    local title=$1 flags=; shift
    while [ $# -gt 0 ] && [ "$1" != -- ]; do flags="$flags $1"; shift; done
    [ $# -gt 0 ] && shift
    echo "== $title"
    build "$J" "$J" $flags || return
    "$OUT/$J" "$@" || fail "$title"
}
job_oled_render() {
    mkdir -p build/oled/ppm
    t "Andamento screen (platform/andamento): the SSD1322 driver through a model of the controller, the frame read back" \
        -O1 -- build/oled && pngs
}
job_and_keys() { echo "== Andamento keys: SCALE, CHROM, STEP, MUTE, their RGB lights, ENERGY, activity"
    build and_keys and_keys_test -O1 $AND && { "$OUT/and_keys" || fail "and_keys"; }; }
job_and_home() { J0=and_home_test screen_of "Andamento home: HOME and NO, DEPTH, the 8 lanes, ENERGY's arc FREE and planned, a rest"; }
job_and_out() { J0=and_out_test screen_of "Andamento outputs: 8 tracks, SOUND, MIDI CH, CV / gate, STOP, MUTE, keys, MIX OUT, 1..4 unchanged"; }
job_and_ui() { J0=and_ui_test screen_of "Andamento screens: the page and dial screens on every page, their layout, a setting turned"; }
job_and_mods() { J0=and_mods_test screen_of "Andamento MODS and MATRIX: a mod made by the encoders, MODE, THRESH, CLOCK, the grid, YES between"; }
job_and_files() { J0=and_files_test screen_of "Andamento projects on the SD card: names, cut-off saves, LOAD / SAVE / AUTO, autosave, power-on"; }
job_and_pics() { J0=and_pics_test screen_of "Andamento pictures: every generator's on GEN, drawn and inside its rows"; }
screen_of() {                                     # an and_*_test.c whose binary is the job's name
    mkdir -p build/oled/ppm
    echo "== $1"
    build "$J" "$J0" -O1 $AND && { "$OUT/$J" build/oled || fail "$1"; } && pngs
}
job_and_voice() { echo "== Andamento voice stage (vstage.c): FILTER LP LP4 BP HP, CUT, RES, ENV, KEY, DRIVE, VEL, every engine, the project file"
    build and_voice and_voice_test -O1 $AND && { "$OUT/and_voice" || fail "and_voice"; }; }
job_and_link() { echo "== Andamento panel over USB MIDI: the screens, lights and inputs there and back, a page gone, garbage, notes in"
    build and_link and_link_test -O1 $AND && { "$OUT/and_link" "$OUT/link.bin" || fail "and_link"; }
    if command -v node > /dev/null; then node tests/and_link_test.mjs "$OUT/link.bin" || fail "tests/and_link_test.mjs"; else echo "(no Node: the page's end not tested)"; fi; }
DAISY="-w -Ibuild/andamento/gen -I$T/firmware/src -I$T/platform/core -Iplatform/daisy $OPTS -DMELODEE_USB_HOST=0 -DMELODEE_USB_AUDIO=0 -DMELODEE_ACCESS=0 -DMELODEE_LOOK=1 -DMELODEE_FM6=1 -DMELODEE_PHYS=1"
job_and_scan() { echo "== Andamento's shift registers: every input to its control, bounce, fast turns, order, a part-built panel"
    build and_scan and_scan_test -O1 $DAISY && { "$OUT/and_scan" || fail "and_scan"; }; }
job_and_din() { echo "== Andamento MIDI on the jacks: in (running status, clock inside, SysEx), out (order, a full queue)"
    build and_din and_din_test -O1 $DAISY && { "$OUT/and_din" || fail "and_din"; }; }
job_board_out() { echo "== Andamento's board outputs: the DAC8565's words, CV to code, the 595's byte, the lights, the power-fail warning"
    build board_out board_out_test -O1 -Wall && { "$OUT/board_out" || fail "board_out"; }; }
job_bench() { echo "== Andamento's bench test: the inputs' names against the map, encoders, CV calibration, commands, MIDI"
    build bench bench_test -O1 $DAISY && { "$OUT/bench" || fail "bench"; }; }
job_daisy_core() { echo "== the Seed's core on the PC: the figure, tracks 1..4 from the page's keys and MIDI, tracks 5..8 out"
    build daisy_core daisy_core_test -O1 -w -Ibuild/andamento/gen -I$T/firmware/src -I$T/platform/core -Iplatform/daisy $OPTS -DMELODEE_USB_HOST=0 -DMELODEE_USB_AUDIO=0 -DMELODEE_ACCESS=0 -DMELODEE_LOOK=1 -DMELODEE_FM6=1 -DMELODEE_PHYS=1 && { "$OUT/daisy_core" || fail "daisy_core"; }; }
job_family() { echo "== Andamento's family host: each FM-1 firmware in family/ (platform/family/<name>.mk), its sound, screens, controls"
    mkdir -p build/oled/ppm
    local mk name inc src
    for mk in platform/family/*.mk; do
        name=$(basename "$mk" .mk)
        [ -f "family/$name/README.md" ] || { fail "family/$name is empty: git submodule update --init"; continue; }
        inc=$(sed -n 's/^FAM_INC = //p' "$mk"); src=$(sed -n 's/^FAM_SRC = //p' "$mk")
        $CC -O1 -w -Iplatform/family -Iplatform/daisy $(for i in $inc; do printf -- "-I%s " "$i"; done) -o "$OUT/family_$name" tests/family_test.c "platform/family/$name.c" $src -lm \
            || { fail "compile family $name"; continue; }
        "$OUT/family_$name" build/oled || fail "family $name"
        # its flash on the SD card: a fresh card, the same card at the next power-on, no card, a damaged file
        $CC -O1 -w -Iplatform/family -Iplatform/daisy $(for i in $inc; do printf -- "-I%s " "$i"; done) -o "$OUT/family_${name}_save" tests/family_save_test.c "platform/family/$name.c" $src -lm \
            || { fail "compile family_save $name"; continue; }
        for ph in first again none damaged; do
            "$OUT/family_${name}_save" $ph "$OUT/family_${name}.sav" || fail "family_save $name $ph"
        done
        [ -f "tests/family_${name}_test.c" ] || continue      # (a firmware's own checks on the host: its tempo, its pitch)
        $CC -O1 -w -Iplatform/family -Iplatform/daisy $(for i in $inc; do printf -- "-I%s " "$i"; done) -o "$OUT/family_${name}_own" "tests/family_${name}_test.c" $src -lm \
            || { fail "compile family_${name}_test"; continue; }
        "$OUT/family_${name}_own" || fail "family_${name}_test"
    done
    pngs; }
job_chooser() { echo "== Andamento's firmware chooser: FIRMWARE.AND, what starts at power-on, the list, FUNC held, its screens"
    mkdir -p build/oled/ppm
    build chooser chooser_test -O1 && { "$OUT/chooser" build/oled || fail "chooser"; } && pngs; }
job_and_master() { echo "== Andamento master bus: MIX 0 bit-identical, bypass, compressor, release, makeup, tilt, determinism"
    build and_master and_master_test -O1 $AND && { "$OUT/and_master" || fail "and_master"; }; }
job_and_texture() { echo "== Andamento texture engine: MIX 0 bit-identical, capture, FREEZE, DENS, AT_GRAINS bound, determinism"
    build and_texture and_texture_test -O1 $AND && { "$OUT/and_texture" || fail "and_texture"; }; }
job_and_project() { echo "== Andamento project (.tsp, its settings in XPID): new, round trip, Tessera's demos, unknown pids, clamped, refused"
    build and_project and_project_test -O1 $AND && { "$OUT/and_project" || fail "and_project"; }; }
job_and_macro() { echo "== Andamento MACRO (eng_macro.c, Plaits): every model plays, pitch at 48 kHz, HIT, every knob, arena memory, cost"
    command -v c++ > /dev/null || { fail "no c++ (Plaits is C++)"; return; }
    local f o objs= flags; flags=$(sh platform/daisy/plaits_sources.sh --flags $T)
    mkdir -p "$OUT/mi"
    for f in $(sh platform/daisy/plaits_sources.sh $T); do      # (Plaits as platform/daisy builds it, for this computer)
        o=$OUT/mi/$(echo "$f" | tr / _).o
        c++ -O2 -std=c++11 -fno-exceptions -fno-rtti -fno-threadsafe-statics -w $flags -c "$f" -o "$o" ||
            { fail "compile $f"; return; }
        objs="$objs $o"
    done
    $CC -O2 $CORE -DMELODEE_PLAITS=1 -c $T/tests/macro_test.c -o "$OUT/macro_test.o" &&
        c++ -o "$OUT/and_macro" "$OUT/macro_test.o" $objs -lm -pthread || { fail "compile tests/macro_test.c"; return; }
    "$OUT/and_macro" || fail "and_macro"
}

job_regress() {
    t "regression at 48 kHz: golden renders (tests/golden_48k.txt), health, voices, routing" -O2 $CORE -- \
        tests/golden_48k.txt "$OUT/cpu_48k.txt"
}
job_fs_test() { echo "== sample rate: every engine in tune at 48 kHz as at 44.1 (FS, tools/gen_tables.py)"
    (cd $T && python3 tests/fs_test.py "../$OUT/fs") || fail "tests/fs_test.py"; }
job_gen_test() { t "GEN: each generator on its own: ranges, rests, draws per step, determinism, mutation, sections" -O2 $CORE; }
job_chain_test() { t "FORM CHAIN: order, counts, FOLLOW / OWN, SKIP, WANDER, OFF unchanged" -O2 $CORE; }
job_entries_test() { t "ENTRIES: tracks out and back on the phrase lines, DWELL, anchors, breakdowns, CUT / FADE, OFF unchanged" -O2 $CORE; }
job_planner_test() { t "PIECE: the planner's SHAPEs, FREE unchanged, ENERGY / Entries / the CHAIN steered, END, tempo" -O2 $CORE; }
job_split_test() { t "SPLIT: TIMING's SPLIT on generators, STEP and drums; SPLIT 0 unchanged" -O1 $CORE; }
job_recipes_test() { t "RECIPES: GENERATIVE.md's Krell and Long gates played" -O2 $CORE; }
job_pid_test() { t "PARAMETER IDS: every setting numbered, ranges, get/set, frozen against tests/pid_ids.txt" -O1 $CORE -- \
    $T/tests/pid_ids.txt $T/docs/PARAMETERS.md; }
job_cord_test() { t "CORDS: the destination table (tests/cord_dests.txt), LAG, DRIFT, buses" -O1 $CORE -- $T/tests/cord_dests.txt; }
job_help_pack_test() { t "HELP: the packed help texts expand to pid.c's" -O1 $CORE; }
job_tables_test() { t "TABLES: the computed readouts (TIME, LFO Hz, CUTOFF, dB) equal the tables they replace" -O1 $CORE; }
job_mod_test() { mkdir -p "$OUT/mod_demo"
    t "modulation matrix: off = bit-identical, the math, MIDI CC1 / CC11 / aftertouch, demos" -DMELODEE_LEGACY_EXTRAS=1 -O2 $CORE -- \
        "$OUT/mod_demo"; }
job_mod_spread_test() { t "matrix S&H / SLEW / DEPTH, SPREAD: off = bit-identical, stereo sides and routing" -O2 $CORE; }
job_fm6_test() { mkdir -p "$OUT/fm6_demo"
    t "FM6: the DX7's algorithms, pitch, levels, envelopes, modulation, macros, patches, demos" -O2 $CORE -- "$OUT/fm6_demo"; }
job_drum_test() { mkdir -p "$OUT/drum_demo"
    t "DRUM: 808 instruments, velocity, hat choke, release, eight lanes, demos" -O2 $CORE -- "$OUT/drum_demo"; }
job_chord_test() { t "chord keys: diatonic and fixed chords, voicings, MONO root, releases, ARP, MIDI IN" -O1 $CORE; }

# ---------------------------------------------------------------- running ---
# each job in the background (PARALLEL at once), its output in $LOG/<job>.log; printed in order once all have ended
run_job() { J=$1; "job_$1" > "$LOG/$1.log" 2>&1; touch "$LOG/$1.done"; }
report() {
    local j=$1 l=$LOG/$1.log title
    title=$(sed -n '1s/^== //p' "$l")
    if [ ! -f "$LOG/$j.fail" ]; then
        if [ $QUIET = 1 ]; then printf 'ok    %-16s %.90s\n' "$j" "$title"; else cat "$l"; fi
        return
    fi
    printf 'FAIL  %-16s %s\n' "$j" "$title"
    if [ $QUIET = 0 ] || [ "$(wc -l < "$l")" -le 60 ]; then
        sed 's/^/  | /' "$l"
    else
        grep -n -i -E 'fail|error|changed|crash|assert|differ|mismatch' "$l" | head -25 | sed 's/^/  | line /'
        echo "  | ... the last 30 of $(wc -l < "$l") lines:"
        tail -n 30 "$l" | sed 's/^/  | /'
    fi
    sed 's/^/  failed: /' "$LOG/$j.fail"
    echo "  full log: $l"
    sed "s/^/$j: /" "$LOG/$j.fail" >> "$LOG/failed"
}
trap 'kill $(jobs -p) 2>/dev/null; exit 130' INT TERM
for j in $WANT; do
    while [ "$(jobs -rp | wc -l)" -ge "$PARALLEL" ]; do wait -n; done
    run_job "$j" &
done
wait
for j in $WANT; do report "$j"; done
secs=$(($(date +%s) - start))
n=$(echo $WANT | wc -w)
if [ -s "$LOG/failed" ]; then
    echo "ANDAMENTO HOST TESTS FAILED ($n jobs, $secs s):"
    sed 's/^/  /' "$LOG/failed"
    exit 1
fi
echo "ANDAMENTO HOST TESTS PASSED ($n jobs, $secs s)"

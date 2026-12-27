#!/bin/zsh
# Interrupts at any time: does every one show the program at an x64 instruction, with the right registers and flags, and does the program go on correctly?
# resume/run.sh [PROGRAMS 150] [SEED 1] [AVX 1] [ROUNDS 1] [TICK 1] [HITS 200] [LOOPS 40000]
#   CPUS=2        a second processor sends the interrupts instead of the Mac's timer
#   TURNED=1      programs that are mostly loops with their test at the top
#   VAG_RESUME=N  0 to 3, for the engine: how it goes back into a block
H=${0:A:h}; . $H/../common.sh
asm+=(-Wno-everything)
python3 $H/gen.py ${1:-150} ${2:-1} ${3:-1} > $O/progs.s || exit 1
clang $kernel -DAVX=${3:-1} -DROUNDS=${4:-1} -DTICK=${5:-1} -DTIMES=200000 -DHITS=${6:-200} -DLOOPS=${7:-40000} -DFAST=${FAST:-0} -I$K -c $H/resume.c -o $O/resume.o &&
    clang $asm -c $O/progs.s -o $O/progs.o && clang $asm -c $H/cases.s -o $O/cases.o && clang $asm -c $K/kstubs.s -o $O/kstubs.o && clang $asm -c $H/start.s -o $O/start.o &&
    link_kernel $O/kernel $upper $O/start.o $O/resume.o $O/kstubs.o $O/progs.o $O/cases.o || exit 1
mode=(--kernel); [[ -n "$CPUS" ]] && mode=(--smp $CPUS)
export ENGINE_TZCNT=1
engine $mode $O/kernel 2>&1 | tee $O/said
finish $pipestatus[1] 'done, 0 failures' '^(FAIL|INCONCLUSIVE)'

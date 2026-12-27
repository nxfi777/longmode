#!/bin/zsh
# Random pushes, pops and changes of rsp against a model, with page faults and interrupts at any time: stackruns/run.sh [SEED 1] [PROGRAMS 20000] [LOOPED 600]
#   CPUS=2              with a second processor, which sends the interrupts instead of the Mac's timer
#   STYLE=0..3          only random programs, functions, programs on their own stack page, or programs right before the end of a page
#   NEAR=N              how many of the last kind come at the end (6000)
#   TICK=N              microseconds between interrupts (3)
#   ALL=1               a line for each failure instead of stopping after four
#   SHOW=N              lists program N
#   OLD=1               for engines without merged stack updates: a fault in the second of two pushes may show the lower slot's address
#   VAG_STACK_MOVES=0   for the engine: no merged stack updates
H=${0:A:h}; . $H/../common.sh
clang $kernel -Di8=__INT8_TYPE__ -Di32=__INT32_TYPE__ -Di64=__INT64_TYPE__ -DSEED=${1:-1}ULL -DONCE=${2:-20000} -DLOOPED=${3:-600} -DFAST=${FAST:-0} -DOLD=${OLD:-0} -DSTYLE=${STYLE:--1} \
    -DNEAR=${NEAR:-6000} -DTICK=${TICK:-3} -DALL=${ALL:-0} -DSHOW=${SHOW:--1} -I$K -c $H/st.c -o $O/st.o &&
    clang $asm -c $K/kstubs.s -o $O/kstubs.o && clang $asm -c $T/resume/start.s -o $O/start.o && link_kernel $O/kernel $upper $O/start.o $O/st.o $O/kstubs.o || exit 1
mode=(--kernel); [[ -n "$CPUS" ]] && mode=(--smp $CPUS)
engine $mode $O/kernel | tee $O/said
finish $pipestatus[1] '^PASS' '^FAIL'

#!/bin/zsh
# The idle state that Windows uses on Microsoft's own hypervisor (the guest idle register), in QEMU with the engine, as in the app: guestidle/run.sh [ROUNDS 40]
#   FAST=0              strict flags (without it as in the app)
#   VAG_GUEST_IDLE=0    not announced to the system
#   ON=plain            QEMU's own emulator, where this sleep is over at once
#   CC=2                megabytes for translated code, so that they fill up all the time
H=${0:A:h} FAST=${FAST:-1}; . $H/../common.sh
early=0; [[ "$ON" == plain ]] && early=1
clang $kernel -DEARLY=$early -DROUNDS=${1:-40} ${TRACE:+-DTRACE} -c $H/idle.c -o $O/a.o && link_kernel $O/kernel $upper $O/a.o || exit 1
export LC_HVDBT_CC_MB=${CC:-2} X87=${X87:-accurate}
LIMIT=${LIMIT:-60} in_qemu 2 $windows $O/kernel 2>&1 | tee $O/said
[[ "$ON" == plain ]] || (( $(joined) == 1 )) || { print "FAIL: the engine doesn't run both processors"; exit 1 }
finish 0 '^END: PASS' 'WRONG|FAIL'

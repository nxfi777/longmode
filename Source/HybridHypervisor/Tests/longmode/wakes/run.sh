#!/bin/zsh
# Sleeping processors and what wakes them, in QEMU with the engine, as in the app: wakes/run.sh [SEED 1] [TENTHS of a second for each part, 40]
# Every interrupt from another processor, a timer or a device has to arrive once.
#   CPUS=8     how many processors
#   FAST=0     strict flags (without it as in the app)
#   ON=plain   QEMU's own emulator, the reference
#   LATE=150   fails if half of the timers of one length end later than that, in microseconds
#   STILL=3000 how many milliseconds nothing may move before it says LOST
#   IDLE=1     they also sleep in Hyper-V's guest idle register
#   PARTS=63   which of the six parts, a bit each (8: only the one in which nobody sleeps)
H=${0:A:h} FAST=${FAST:-1}; . $H/../common.sh
n=${CPUS:-8}
clang $kernel -DCPUS=$n -DSEED=${1:-1} -DTENTHS=${2:-40} -DLATE=${LATE:-0} -DSTILL=${STILL:-3000} -DIDLE=${IDLE:-0} -DPARTS=${PARTS:-63} -c $H/wakes.c -o $O/a.o && link_kernel $O/kernel $upper $O/a.o || exit 1
features=; [[ "$IDLE" == 1 ]] && features=$windows
LIMIT=${LIMIT:-120} in_qemu $n "$features" $O/kernel 2>&1 | tee $O/said
[[ "$ON" == plain ]] || (( $(joined) == n - 1 )) || { print "FAIL: not every processor runs on the engine"; exit 1 }
finish 0 '^END: PASS' 'LOST|WRONG|LATE|FAIL'

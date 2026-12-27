#!/bin/zsh
# Non-maskable interrupts between processors, in QEMU with the engine, as in the app: nmi/run.sh [SEED 1] [TENTHS of a second for each part, 10]
# With them Windows stops all processors for a debugger or a crash dump. One that is lost and Windows waits for ever.
#   CPUS=4     how many processors
#   FAST=0     strict flags (without it as in the app)
#   ON=plain   QEMU's own emulator, the reference
#   STILL=2000 how many milliseconds one may take before it says LOST
#   IDLE=1     they also sleep in Hyper-V's guest idle register
#   PARTS=128  only some of the ways to be stopped, a bit each (128: in a jump to itself)
H=${0:A:h} FAST=${FAST:-1}; . $H/../common.sh
n=${CPUS:-4}
clang $kernel -DCPUS=$n -DSEED=${1:-1} -DTENTHS=${2:-10} -DSTILL=${STILL:-2000} -DIDLE=${IDLE:-0} -DPARTS=${PARTS:-0xFFFFFFFF}u -DLOOP=${LOOP:--1} -c $H/nmi.c -o $O/a.o && link_kernel $O/kernel $upper $O/a.o || exit 1
features=; [[ "$IDLE" == 1 ]] && features=$windows
LIMIT=${LIMIT:-60} in_qemu $n "$features" $O/kernel 2>&1 | tee $O/said
[[ "$ON" == plain ]] || (( $(joined) == n - 1 )) || { print "FAIL: not every processor runs on the engine"; exit 1 }
finish 0 '^END: PASS' 'LOST|WRONG|FAIL'

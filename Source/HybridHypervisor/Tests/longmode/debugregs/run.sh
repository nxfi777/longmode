#!/bin/zsh
# What debuggers need: the trap flag and the debug registers. debugregs/run.sh [SEED 1] [PROGRAMS 1000]
#   ON=qemu    in QEMU with the engine, as in the app (with FAST=1, unless FAST=0); ON=plain: QEMU's own emulator, the reference. Without it: the engine alone.
#   MANY=1, 2  CPUS=4 processors at once, each with its own breakpoints; with TICK=1 they interrupt each other
#   TICK=N     a timer interrupt every N microseconds (engine alone)
#   SHARED=1   the code lies at addresses where the engine shares it between address spaces, as Windows' libraries do
#   ONLY=N     1: the cases written by hand, 2: random programs, 3: how fast, 4 (with MANY=1): writes into code that others run while QEMU stops them all
#   SMP=2      a machine with so many processors, whether the test uses them or not (QEMU translates atomic instructions in another way then)
#   MORE=...   more options for the compiler
H=${0:A:h} on=${ON:-alone}
[[ $on == qemu ]] && FAST=${FAST:-1}
[[ $on == plain ]] && FAST=0
. $H/../common.sh
[[ "$MANY" == [12] ]] && CPUS=${CPUS:-4}
reference=0 hybrid=0; [[ $on == plain ]] && reference=1; [[ $on == qemu ]] && hybrid=1
kernel+=(-DSEED=${1:-1} -DPROGRAMS=${2:-1000} -DREF=$reference -DHYBRID=$hybrid -DTICK=${TICK:-0} -DFAST=${FAST:-0} -DONLY=${ONLY:-0} -DMANY=${MANY:-0} -DCPUS=${CPUS:-1} ${=MORE})
[[ "$SHARED" == 1 ]] && kernel+=(-DHIGH=1) && export ENGINE_SHARE=1 ENGINE_SHARE_PFN=1 VAG_PT_FREE_ANYWHERE=1
clang $kernel -I$K -c $H/debugregs.c -o $O/a.o && clang $asm -c $K/kstubs.s -o $O/b.o && { [[ "$MANY" == [12] ]] || clang $asm -c $K/kentry.s -o $O/c.o } && link_kernel $O/kernel $upper $O/c.o(N) $O/a.o $O/b.o || exit 1
LIMIT=${LIMIT:-300}
if [[ $on == alone ]]; then
    mode=(--kernel); [[ "$MANY" == [12] ]] && mode=(--smp $CPUS)
    export ENGINE_TZCNT=1
    engine $mode $O/kernel | tee $O/said
    r=$pipestatus[1]
else
    in_qemu ${SMP:-${CPUS:-1}} "" $O/kernel | tee $O/said
    r=$pipestatus[1]
    r=$(( r == 1 ? 0 : r )) # the test's exit device ends QEMU with 2 * code + 1
fi
[[ $r == 0 ]] && ! grep -q '^END' $O/said && r="it ended too early" # a QEMU that gives up, or a kernel that resets, has the same codes
[[ $r == 0 ]] && { print "PASS $on seed ${1:-1}"; exit 0 }
print "FAIL $on seed ${1:-1} ($r)"
exit 1

#!/bin/zsh
# A breakpoint (int3) on a conditional jump: does the debugger see the right flags, and does the jump go the right way afterwards? breakpoint/run.sh
H=${0:A:h}; . $H/../common.sh
clang $kernel -I$K -c $H/bp.c -o $O/a.o && clang $asm -c $K/kstubs.s -o $O/b.o && clang $asm -c $K/kentry.s -o $O/c.o && link_kernel $O/kernel $upper $O/c.o $O/a.o $O/b.o || exit 1
LIMIT=${LIMIT:-60} engine --kernel $O/kernel | tee $O/said
finish $pipestatus[1] '^PASS' '^FAIL'

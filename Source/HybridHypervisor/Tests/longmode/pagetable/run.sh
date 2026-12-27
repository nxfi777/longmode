#!/bin/zsh
# Random changes of page tables against a model: pagetable/run.sh [PROCESSORS 1, or qemu: the harness that plays QEMU, with a hole in its memory] [SEED 1] [ROUNDS 300000]
H=${0:A:h}; . $H/../common.sh
clang $kernel -DSEED=${2:-1}ULL -DROUNDS=${3:-300000} -c $H/pt.c -o $O/pt.o && link_kernel $O/kernel 0xFFFF800000200000 $O/pt.o || exit 1
. $T/common/processors.sh

#!/bin/zsh
# Code and data in the same pages, both changed at random, against a model: codestores/run.sh [PROCESSORS 1, or qemu: the harness that plays QEMU] [SEED 1] [ROUNDS 20000]
H=${0:A:h}; . $H/../common.sh
clang $kernel -DSEED=${2:-1}ULL -DROUNDS=${3:-20000} -c $H/cs.c -o $O/cs.o && link_kernel $O/kernel 0xFFFF800000200000 $O/cs.o || exit 1
. $T/common/processors.sh

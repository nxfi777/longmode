#!/bin/zsh
# Random instructions on parts of registers, in the engine and under Rosetta: bytes/run.sh [SEED 1] [FUNCTIONS 4000] [ROUNDS 60].
# On a difference it looks for the function, prints it and leaves the files where it says.
H=${0:A:h}; . $H/../common.sh
seed=${1:-1} count=${2:-4000} rounds=${3:-60}
python3 $H/make.py $seed $count $O/b.s && clang $program -mno-sse -c $O/b.s -o $O/b.o && clang $program -mno-sse -c $H/t.c -o $O/t.o && for_rosetta $O/t.o $O/b.o || { print "FAIL: it can't be built"; exit 1 }
one() { for_engine $1 $rounds 0xFFFF800004000000 $O/t.o $O/b.o && in_engine $1 } # WHICH
. $T/common/search.sh

#!/bin/zsh
# Random loops in the engine and under Rosetta: loops/run.sh [SEED 1] [FUNCTIONS 2500] [ROUNDS 40]
#   AVX=1   with 256-bit vectors too
#   RING=3  as a user program, whose blocks take in the arms of forward jumps. Without it: in ring 0, beside another processor.
# On a difference it looks for the function, prints it and leaves the files where it says.
H=${0:A:h}; . $H/../common.sh
seed=${1:-1} count=${2:-2500} rounds=${3:-40}
program+=(-mno-sse)
[[ "$AVX" == 1 ]] && { program+=(-DAVX); export ENGINE_TZCNT=1 }
python3 $H/make.py $seed $count $O/b.s ${AVX:-0} && clang $program -c $O/b.s -o $O/b.o 2> /dev/null && clang $program -c $H/t.c -o $O/t.o && for_rosetta $O/t.o $O/b.o || { print "FAIL: it can't be built"; exit 1 }
if [[ "$RING" == 3 ]]; then
    clang $program -c $H/flat.c -o $O/flat.o &&
        ld -arch x86_64 -preload -e _flat_start -no_uuid -pagezero_size 0 -segaddr __TEXT 0x100000000000 -segaddr __DATA 0x100010000000 -o $O/flat $O/flat.o $O/b.o $package/.build/images/flatlibc.o || exit 1
    one() { engine $O/flat $1 $rounds 2> $O/err | number }
else
    one() { for_engine $1 $rounds 0xFFFF800004000000 $O/t.o $O/b.o && in_engine $1 }
fi
. $T/common/search.sh

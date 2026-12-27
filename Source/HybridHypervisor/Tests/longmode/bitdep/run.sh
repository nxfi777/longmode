#!/bin/zsh
# pext and pdep against their definition and against Rosetta: bitdep/run.sh [MASKS 200000]
H=${0:A:h}; . $H/../common.sh
n=${1:-200000}
export ENGINE_TZCNT=1
clang $program -mbmi2 -mno-sse -c $H/t.c -o $O/t.o && for_rosetta $O/t.o && for_engine 0 $n 0xFFFF800000200000 $O/t.o || exit 1
want=$($O/rosetta 0 $n)
got=$(in_engine 0)
[[ -n "$got" && "$want" == "$got" && "$want" != bad* ]] && { print "PASS $n masks: $got"; exit 0 }
print "FAIL want $want got $got"
exit 1

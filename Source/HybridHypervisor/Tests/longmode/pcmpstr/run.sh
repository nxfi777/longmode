#!/bin/zsh
# pcmpistri, the instruction behind fast text searches, against Rosetta: pcmpstr/run.sh [STRINGS 20000]. If the sums of all differ, it says for which immediates.
H=${0:A:h}; . $H/../common.sh
n=${1:-20000}
clang $program -msse4.2 -c $H/t.c -o $O/t.o && for_rosetta $O/t.o || exit 1
one() { for_engine $1 $2 0xFFFF800000200000 $O/t.o && in_engine $1 } # WHICH STRINGS
want=$($O/rosetta 0 $n)
got=$(one 0 $n)
[[ -n "$got" && "$want" == "$got" ]] && { print "PASS 128 immediates on $n pairs of strings: $got"; exit 0 }
bad=
for i in {1..128}; do [[ $($O/rosetta $i 2000) == $(one $i 2000) ]] || bad+=" $(printf 0x%02x $((i - 1)))"; done
print "FAIL want $want got $got; different:$bad"
exit 1

# The end of bytes/run.sh and loops/run.sh: compares the sum over all functions and, if it differs, each function by itself.
want=$(limited 100 $O/rosetta 0 $rounds)
got=$(one 0)
[[ -n "$got" && "$want" == "$got" ]] && { print "PASS seed $seed, $count functions, $rounds rounds: $got"; exit 0 }
leave=1
print "FAIL seed $seed: want $want got $got ($O)"
[[ -f $O/err ]] && tail -2 $O/err
[[ -z "$got" || -z "$want" ]] && exit 1
for w in {1..$count}; do
    a=$($O/rosetta $w $rounds) b=$(one $w)
    if [[ "$a" != "$b" ]]; then
        print "function $((w - 1)): want $a got $b"
        awk "/^_bytes_$((w - 1)):/{p=1} p; p && /retq/{exit}" $O/b.s
        exit 1
    fi
    rm -f $O/guest$w.o $O/kernel$w
done
exit 1

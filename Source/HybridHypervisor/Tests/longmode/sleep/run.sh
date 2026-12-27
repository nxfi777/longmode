#!/bin/zsh
# engine_sleep and engine_sleep_wake (Sources/CEngine/api_atomics.c) by themselves: sleep/run.sh [ROUNDS 20000]
# A sleeper and a waker with random times. No wake-up may be lost or doubled, no sleep may end early without a cause (a clock left over), and the clock is on time.
H=${0:A:h}; . $H/../common.sh
python3 - $package/Sources/CEngine/api_atomics.c $O/part.h <<'P' || exit 1
import sys
s = open(sys.argv[1]).read(); i = s.index("int engine_sleep_open(void) {"); j = s.index("\n}\n", s.index("bool engine_sleep(int queue")) + 3
open(sys.argv[2], "w").write(s[i:j])
P
clang -O2 -Wall -I$O $H/test.c -o $O/t && $O/t ${1:-20000}

#!/bin/zsh
# The exact wait of QEMU's main loop (util/qemu-timer.c) against poll(): pollclock/run.sh [ROUNDS 3000] [THREADS 4]
H=${0:A:h}; . $H/../common.sh
glib=$(brew --prefix)/opt/glib gettext=$(brew --prefix)/opt/gettext
python3 - $root/Source/vendor/qemu/util/qemu-timer.c $O/part.h <<'P' || exit 1
import sys
s = open(sys.argv[1]).read(); i = s.index("#ifdef __APPLE__\n#include <sys/event.h>"); j = s.index("#endif\n\nint qemu_poll_ns", i)
open(sys.argv[2], "w").write(s[i:j] + "#endif\n")
P
clang -O2 -Wall -Wno-unused-value -I$O -I$glib/include/glib-2.0 -I$glib/lib/glib-2.0/include -I$gettext/include -L$glib/lib -lglib-2.0 $H/test.c -o $O/t && $O/t ${1:-3000} ${2:-4}

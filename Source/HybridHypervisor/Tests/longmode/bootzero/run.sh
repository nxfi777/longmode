#!/bin/zsh
# Which memory is still zero? Asks as Windows' boot loader does and checks the answer: with 1 GB, with 5 GB (a part lies above 4 GB), and switched off (VAG_BOOT_ZERO=0). bootzero/run.sh
H=${0:A:h}; . $H/../common.sh
use_qemu
bad=0
for how in "0 1G" "0 5G" "1 1G"; do
    off=${how% *} memory=${how#* }
    clang $kernel -DEXPECT_OFF=$off -c $H/bz.c -o $O/bz.o && clang $asm -c $H/start.s -o $O/start.o &&
        ld -arch x86_64 -preload -e _go64 -no_uuid -pagezero_size 0 -segaddr __TEXT 0x101000 -segaddr __DATA 0x110000 -o $O/bz $O/bz.o && python3 $H/image.py $O/start.o $O/bz $O/bz.img || exit 1
    print "== $memory$( [[ $off == 1 ]] && print ', switched off')"
    LC_HVDBT=1 VAG_BOOT_ZERO=$(( 1 - off )) limited 60 $QEMU -accel tcg,thread=multi -machine q35 -m $memory -cpu qemu64,hv-relaxed=on,hv-vpindex=on,hv-time=on -display none -nodefaults -no-reboot \
        -L $root/Source/vendor/qemu/pc-bios -debugcon stdio -device isa-debug-exit,iobase=0xf4,iosize=4 -kernel $O/bz.img > $O/said 2>&1
    r=$?
    cat $O/said
    [[ $r == 5 ]] || { print "FAIL (ended with $r)"; bad=1 }
    # The engine may only start at the last step, not in the page that the calls go through.
    [[ $off == 1 ]] || python3 -c 'import sys; a, b, c = open(sys.argv[1], errors="replace").read().partition("now something else"); sys.exit(not (b and "hvdbt:" not in a and "hvdbt:" in c))' $O/said ||
        { print "FAIL: the engine started at the wrong place, or not at all"; bad=1 }
done
[[ $bad == 0 ]] && print "PASS all"
exit $bad

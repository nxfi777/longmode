# Every run.sh here reads this file first. It says where the engine and QEMU are, and how a small x64 kernel for them is built and started.
#   ENGINE=FOLDER  another engine (a folder with a Package.swift, built with build.sh release) instead of this one
#   QEMU=FILE      another QEMU, already signed for virtual machines, instead of the one scripts/build.sh made
#   FAST=1         the way the app runs the engine: flags that nobody reads may be missing when a program is interrupted
#   LIMIT=SECONDS  how long a run may take
#   KEEP=FOLDER    keeps the files that a test makes
T=${${(%):-%x}:A:h}
root=${T:h:h:h:h}
package=${${ENGINE:-$T:h:h}:A}
run=$package/.build/release/engine-run
G=$T/common
K=$T:h/x86/kernel
O=$(mktemp -d "${TMPDIR:-/tmp}/longmode.XXXXXX")
trap '[[ -z "$KEEP" ]] || { mkdir -p "$KEEP"; cp -R $O/. "$KEEP" }; [[ -n "$leave" ]] || rm -rf $O' EXIT
[[ "$FAST" == 1 ]] && export ENGINE_FAST_FLAGS=1 LC_HVDBT_FAST_FLAGS=1

# ---- Building ----

bare=(-march=x86-64 -O2 -ffreestanding -fno-builtin -fno-stack-protector -fno-asynchronous-unwind-tables -mno-red-zone)
program=(-target x86_64-apple-macos11 $bare -Wno-unused)
kernel=(-target x86_64-apple-macos10.9 $bare -fno-unwind-tables -static -w -mno-sse -mno-avx)
asm=(-target x86_64-apple-macos10.9)
upper=0xFFFF800000C00000 # where a kernel's data begins, for the engine's own small test kernel

link_kernel() { # OUT DATA OBJECT...: linked where 64-bit systems have their kernels
    ld -arch x86_64 -preload -e _kstart -no_uuid -pagezero_size 0 -segaddr __TEXT 0xFFFF800000100000 -segaddr __DATA $2 -o $1 ${@:3}
}

# Some tests are a function program(which, times, memory) that ends in one number. It runs under Rosetta, whose answer counts, and in the engine as a small kernel beside a second processor.
for_rosetta() { # OBJECT...
    clang -O2 -target x86_64-apple-macos11 -Wl,-no_fixup_chains -o $O/rosetta $G/host.c "$@" 2> /dev/null
}
for_engine() { # WHICH TIMES DATA OBJECT...
    clang $program -mno-sse -DWHICH=$1 -DTIMES=$2ULL -c $G/guest.c -o $O/guest$1.o && link_kernel $O/kernel$1 $3 $O/guest$1.o ${@:4}
}
in_engine() { engine --smp 2 $O/kernel$1 2> $O/err | number } # WHICH
number() { grep -aoE '[0-9a-f]{16}' | head -1 }

# ---- Running ----

limited() { # SECONDS COMMAND...: QEMU doesn't end at an alarm of its own
    perl -e 'my $t = shift; my $p = fork; exec @ARGV unless $p; $SIG{ALRM} = sub { print STDERR "stopped after $t seconds\n"; kill 9, $p }; alarm $t; waitpid $p, 0; exit($? >> 8 || ($? ? 124 : 0))' "$@"
}
engine() { # ARGUMENTS of engine-run
    [[ -x $run ]] || { print -u2 "The engine isn't built. Run: zsh $package/build.sh release"; return 2 }
    ENGINE_ALARM=${LIMIT:-170} limited $(( ${LIMIT:-170} + 30 )) $run "$@"
}

use_qemu() { # [PROGRAM]: a copy of QEMU, or of one of its tools, with the right to start virtual machines, and with its libraries and its firmware beside it
    [[ -z "$QEMU" ]] || return 0
    local name=${1:-qemu-system-x86_64} at=$root/build/tests
    local made=$root/build/qemu/$name
    [[ -x $made ]] || { print -u2 "There is no $made. Run scripts/build.sh, and for QEMU's tools: ninja -C build/qemu $name"; exit 2 }
    QEMU=$at/bin/$name
    mkdir -p $at/bin $at/share
    [[ $at/lib -ef $root/build/runtime/lib ]] || ln -sfn $root/build/runtime/lib $at/lib
    [[ $at/share/qemu -ef $root/Source/vendor/qemu/pc-bios ]] || ln -sfn $root/Source/vendor/qemu/pc-bios $at/share/qemu
    [[ $QEMU -nt $made ]] && return
    cp -f $made $QEMU.$$ && codesign --force --sign - --entitlements $root/Source/support/QEMU.entitlements $QEMU.$$ 2> /dev/null && mv -f $QEMU.$$ $QEMU
}
windows=,hv_relaxed,hv_time,hv_vapic,hv_spinlocks=0x1fff,hv_vpindex,hv_runtime,hv_synic,hv_stimer,hv_stimer_direct # what Windows finds on Microsoft's own hypervisor
in_qemu() { # PROCESSORS FEATURES KERNEL [MORE...]: with the engine as in the app; ON=plain takes QEMU's own emulator, the reference
    use_qemu
    clang $asm -c $G/start.s -o $O/start.o && python3 $G/image.py $O/start.o $3 1024 $O/image || return 1
    [[ "$ON" == plain ]] || export LC_HVDBT=1 LC_HVDBT_TIGHT=1 VAG_X87_MODE=${X87:-balanced}
    limited ${LIMIT:-170} $QEMU -accel tcg,thread=multi -machine q35 -m 1G -smp $1 -cpu max$2 -display none -nodefaults -no-reboot -serial null -L $root/Source/vendor/qemu/pc-bios \
        -debugcon stdio -device isa-debug-exit,iobase=0xf4,iosize=4 -kernel $O/image ${@:4}
}
joined() { grep -cE 'vCPU [0-9]+ joins at rip' $O/said } # how many processors besides the first run on the engine

finish() { # CODE GOOD [BAD]: the test passed if the code is 0, a line of what it said fits GOOD and none fits BAD
    if [[ $1 == 0 ]] && grep -Eq "$2" $O/said && ! { [[ -n "$3" ]] && grep -Eq "$3" $O/said }; then exit 0; fi
    print "FAIL ($1)"
    exit 1
}

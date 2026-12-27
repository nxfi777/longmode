# The end of pagetable/run.sh, codestores/run.sh and sharedcode/run.sh: starts the kernel on so many processors. The harness that plays QEMU ends with a code about its own image, so only what the test says counts there.
mode=(--smp ${1:-1})
[[ "$1" == qemu ]] && { mode=(--hybrid); export ENGINE_HYBRID_SMP=1 }
engine $mode $O/kernel 2>&1 | tee $O/said
r=$pipestatus[1]
[[ "$1" == qemu && $r != 124 && $r != 142 ]] && r=0
finish $r '^PASS' '^FAIL|^WRONG'

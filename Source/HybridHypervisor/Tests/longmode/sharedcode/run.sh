#!/bin/zsh
# The same pages of code in several address spaces, changed and mapped anew all the time, against a model:
# sharedcode/run.sh [PROCESSORS 1] [SEED 1] [ROUNDS 20000] [CHANGES 20 of 64 rounds, of each kind, at most 30]
# PROCESSORS is 1 to 8, or qemu for the harness that plays QEMU, or vm1 to vm8: in QEMU itself, as in the app (there ON=plain takes QEMU's own emulator, the reference).
#   NO_SHARE=1   without code shared between address spaces, which Windows gets
#   PROGRAMS=3   address spaces come and go more often and say which of so many programs they run
#   NEWS=1       new address spaces more often
#   ONLY32=1     ring 3 runs 32-bit code only
#   HIGH=1       ring 3's pages lie where 64-bit Windows has its DLLs, all 64-bit code
#   SHARE_PT=1   two address spaces each have one page table in common; 2, with HIGH: also the table above it
#   KOWN=1       ring 0's pages lie in a part of the kernel's half that differs from space to space and is exchanged while others are in the space, like Windows' sessions
#   SHOOT=1      whoever changes a mapping waits till all others have flushed, as operating systems do
#   HVFLUSH=1    it has Hyper-V flush for all of them, as Windows does; WINDOWS=1: and says it is Windows
#   INTR=1       only with vm: a batch runs with interrupts on, from a timer at any time and with SHOOT for every change, and what they flush has to be new when they go back
#   MIDWAY=1     functions in ring 0 that wait for changes before they return; 2: and flush by themselves then, so that all that has been told has to be seen
H=${0:A:h}; . $H/../common.sh
vm=0; [[ "$1" == vm* ]] && vm=${1#vm}
clang $kernel -DSEED=${2:-1}ULL -DROUNDS=${3:-20000} -DCHANGES=${4:-20} -DSHOOT=${SHOOT:-0} -DPROGRAMS=${PROGRAMS:-0} -DONLY32=${ONLY32:-0} -DNEWS=${NEWS:-0} -DSHARE_PT=${SHARE_PT:-0} -DHIGH=${HIGH:-0} \
    -DKOWN=${KOWN:-0} -DHVFLUSH=${HVFLUSH:-0} -DINTR=${INTR:-0} -DVM=$vm -DMIDWAY=${MIDWAY:-0} -DWINDOWS=${WINDOWS:-0} -c $H/sc.c -o $O/sc.o && link_kernel $O/kernel 0xFFFF800000200000 $O/sc.o || exit 1
[[ -n "$PROGRAMS" && -z "$VAG_MON_FAST" ]] && export VAG_MON_FAST=65663 # all of the monitor's shortcuts, and "this is Windows"
if [[ -n "$NO_SHARE" ]]; then export LC_HVDBT_NO_SHARE=1; else export ENGINE_SHARE=1 ENGINE_SHARE_PFN=1 VAG_PT_FREE_ANYWHERE=1; fi
if (( vm )); then
    features=; [[ "$HVFLUSH" == 1 ]] && features=$windows,hv_tlbflush,hv_tlbflush_ext,hv_frequencies
    in_qemu $vm "$features" $O/kernel > $O/said 2>&1
    grep -vE 'joins at rip|^\[?hvdbt|^HVDBT' $O/said
    [[ "$ON" == plain ]] || (( $(joined) == vm - 1 )) || { print "FAIL: not every processor runs on the engine"; exit 1 }
    finish 0 '^PASS ' '^FAIL|^WRONG'
fi
[[ "$HVFLUSH" == 1 ]] && export ENGINE_HYPERV=1
. $T/common/processors.sh

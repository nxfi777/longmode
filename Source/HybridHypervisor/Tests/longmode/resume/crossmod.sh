#!/bin/zsh
# Code that one processor changes while another is running it: resume/crossmod.sh [ROUNDS 600 of each kind]
#   SHARED=1      with code shared between address spaces, which is what Windows gets
#   VAG_RESUME=N  0 to 3, for the engine
H=${0:A:h}; . $H/../common.sh
[[ "$SHARED" == 1 ]] && export ENGINE_SHARE=1 ENGINE_SHARE_PFN=1 VAG_PT_FREE_ANYWHERE=1
clang $kernel -DROUNDS=${1:-600} -I$K -c $H/crossmod.c -o $O/crossmod.o && clang $asm -c $K/kstubs.s -o $O/kstubs.o && clang $asm -c $H/start.s -o $O/start.o &&
    link_kernel $O/kernel $upper $O/start.o $O/crossmod.o $O/kstubs.o || exit 1
engine --smp 2 $O/kernel | tee $O/said
finish $pipestatus[1] '^PASS' '^FAIL'

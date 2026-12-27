#!/bin/zsh
# Builds the test driver and the program that asks it: build.sh LLVM_MINGW
# LLVM_MINGW is an unpacked llvm-mingw for macOS, from https://github.com/mstorsjo/llvm-mingw/releases
set -e
[[ -x $1/bin/x86_64-w64-mingw32-clang ]] || { print -u2 "usage: build.sh LLVM_MINGW"; exit 1 }
bin=${1:A}/bin
out=${0:A:h:h:h:h:h}/build/windows-driver
mkdir -p $out
cd ${0:A:h}
$bin/x86_64-w64-mingw32-clang -O2 -ffreestanding -fno-stack-protector -fasynchronous-unwind-tables -fms-extensions -Wall -Wno-unused-value -Wno-microsoft-anon-tag -isystem ${1:A}/generic-w64-mingw32/include/ddk -g -gcodeview -c lmtest.c -o $out/lmtest.o
$bin/x86_64-w64-mingw32-clang -c bare.s -o $out/bare.o
# Windows 11 refuses a driver with the flag "terminal server aware" (status c0000018). lld sets it for every program unless told not to.
$bin/x86_64-w64-mingw32-clang -nostdlib -Wl,--subsystem,native -Wl,--entry,DriverEntry -Wl,--dynamicbase -Wl,--nxcompat -Wl,--high-entropy-va -Wl,--disable-tsaware -Wl,--pdb=$out/lmtest.pdb $out/lmtest.o $out/bare.o -lntoskrnl -lhal -o $out/lmtest.sys
$bin/x86_64-w64-mingw32-clang -O2 -static ask.c -o $out/ask.exe
cp test.ps1 $out/
print -r "Copy what is in $out to C:\lm in Windows, then run C:\lm\test.ps1 there as an administrator."

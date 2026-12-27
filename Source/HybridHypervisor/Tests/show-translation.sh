#!/bin/zsh
# What the translator makes of a piece of x64 code, side by side: show-translation.sh FILE.s   (Intel syntax, one function)
# Needs only Apple's command line tools. No virtual machine is started.
set -e
H="${0:a:h}" C="${0:a:h:h}/Sources/CEngine" T=$(mktemp -d "${TMPDIR:-/tmp}/show-translation.XXXXXX")
trap 'rm -rf "$T"' EXIT
Z="$C/generated/zydis"
[[ -f "$Z/include/Zydis/Zydis.h" ]] || python3 "$H/../../scripts/prepare-zydis.py" --dest "$Z" # the pinned decoder library, as build.sh gets it
B="${SHOW_TRANSLATION_BIN:-$H/../.build/show-translation}"
if [[ ! -x "$B" || "$H/show-translation.c" -nt "$B" || -n $(find "$C" -name '*.[ch]' -newer "$B" -print -quit) ]]; then
  mkdir -p "${B:h}"
  flags=(-O1 -std=gnu17 -target arm64-apple-macosx15.0 -march=armv8.5-a+crc -w -I"$C/include" -I"$C" -I"$Z/include" -I"$Z/zycore/include" -I"$Z/src"
    -DZYDIS_STATIC_BUILD -DZYCORE_STATIC_BUILD -DZYDIS_MINIMAL_MODE -DZYDIS_DISABLE_ENCODER -DZYDIS_DISABLE_FORMATTER -DZYDIS_DISABLE_AVX512
    -DZYDIS_DISABLE_KNC -DZYDIS_DISABLE_SEGMENT)
  for f in $C/*.c $C/generated/**/*.c(N); do [[ $f == */monitor_blob.c || $f == */translate.c ]] || print -r -- "$f"; done |
    xargs -P 4 -I{} sh -c 'o="$1/$(echo "$2" | tr "/ " "__").o"; shift 2; exec clang "$@" -c "'{}'" -o "$o"' sh "$T" {} $flags
  clang $flags "$H/show-translation.c" "$T"/*.o -o "$B"
fi
{ print ".intel_syntax noprefix"; cat "$1" } > "$T/in.s"
clang -target x86_64-apple-macos11 -c "$T/in.s" -o "$T/in.o"
python3 -I - "$T/in.o" "$T/in.bin" <<'PY'
import struct, sys
d = open(sys.argv[1], "rb").read(); n, at = struct.unpack_from("<I", d, 16)[0], 32
for _ in range(n):
    cmd, size = struct.unpack_from("<II", d, at)
    if cmd == 0x19:
        for s in range(struct.unpack_from("<I", d, at + 64)[0]):
            name, seg, addr, length, off = struct.unpack_from("<16s16sQQI", d, at + 72 + 80 * s)
            if name.rstrip(b"\0") == b"__text": open(sys.argv[2], "wb").write(d[off:off + length])
    at += size
PY
"$B" "$T/in.bin" "$T/out.bin"
print "\nx64"; xcrun llvm-objdump -d --no-show-raw-insn --x86-asm-syntax=intel "$T/in.o" | sed -n '/^ /p'
python3 -I -c 'import struct,sys; b=open(sys.argv[1],"rb").read(); print(".text"); [print(".inst 0x%08x" % w) for w in struct.unpack("<%dI" % (len(b)//4), b)]' "$T/out.bin" > "$T/out.s"
clang -target arm64-apple-macos13 -march=armv8.5-a -c "$T/out.s" -o "$T/out.o"
print "\nARM"; xcrun llvm-objdump -d --no-show-raw-insn --mattr=+v8.5a "$T/out.o" | sed -n '/^ /p'

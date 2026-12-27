#!/usr/bin/env python3
"""Random functions made of loops (shapes.py), on registers, memory and vectors: make.py SEED FUNCTIONS OUT.s [AVX 0]. A function takes a pointer to its memory in rdi: registers and vectors at the start,
operands from 512, results from 2048. r11 counts the passes, so that every loop ends. Flags are read only where the manuals define them, so two correct machines agree on everything stored."""

import random, sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from shapes import loop, arms, CC

R = random.Random(int(sys.argv[1]))
N = int(sys.argv[2])
AVX = len(sys.argv) > 4 and sys.argv[4] == "1"
o = [".text"]
labels = 0
G = ["ax", "bx", "cx", "dx", "si", "r8", "r9", "r10"]
NV = 8


def name(r, sz):
    if r[0] == "r":
        return r + {1: "b", 2: "w", 4: "d", 8: ""}[sz]
    return {1: r[0] + "l" if r[1] == "x" else r + "l", 2: r, 4: "e" + r, 8: "r" + r}[sz]


SUF = {1: "b", 2: "w", 4: "l", 8: "q"}


def lab():
    global labels
    labels += 1
    return f"L{labels}"


def reg(sz):
    return "%" + name(R.choice(G), sz)


def x():
    return f"%xmm{R.randrange(NV)}"


def y():
    return f"%ymm{R.randrange(NV)}"


def mem(sz, step=None):
    """Somewhere in the 1024 bytes of operands: at a fixed place, or at one a register chooses (which is masked first)."""
    if R.random() < 0.7:
        return [], f"{512 + (R.randrange(0, 1024 // sz) * sz if step or R.random() < 0.7 else R.randrange(0, 1024 - sz))}(%rdi)"
    i = R.choice(G)
    s = R.choice([1, 2, 4, 8]) if sz < 16 else 1
    m = 0x1F0 if sz >= 16 else 63
    return [f"andl ${m & -32 if sz == 32 else m}, %{name(i, 4)}"], f"{512}(%rdi,%{name(i, 8)},{s})"


def insn():
    k = R.random()
    sz = R.choice([1, 2, 4, 4, 4, 8, 8])
    s = SUF[sz]
    if k < 0.16:
        return [f"mov{s} {reg(sz)}, {reg(sz)}"]
    if k < 0.22:
        p, m = mem(sz)
        return p + [f"mov{s} {m}, {reg(sz)}"]
    if k < 0.27:
        p, m = mem(sz)
        return p + [f"mov{s} {reg(sz)}, {m}"]
    if k < 0.33:
        p, m = mem(1)
        return p + [f"movzbl {m}, {reg(4)}"]
    if k < 0.37:
        return [
            R.choice(
                [f"movzbl {reg(1)}, {reg(4)}", f"movsbq {reg(1)}, {reg(8)}", f"movslq {reg(4)}, {reg(8)}", f"movzwl {reg(2)}, {reg(4)}"]
            )
        ]
    if k < 0.43:
        sz = R.choice([4, 8])
        return [f"lea{SUF[sz]} {R.randrange(-99, 99)}({reg(8)},{reg(8)},{R.choice([1, 2, 4, 8])}), {reg(sz)}"]
    if k < 0.56:
        return [f"{R.choice(['add', 'sub', 'and', 'or', 'xor'])}{s} {R.choice([reg(sz), '$%d' % R.randrange(-128, 128)])}, {reg(sz)}"]
    if k < 0.60:
        return [f"{R.choice(['inc', 'dec', 'not', 'neg'])}{s} {reg(sz)}"]
    if k < 0.64:
        return [f"{R.choice(['shl', 'shr', 'sar', 'rol', 'ror'])}{s} ${R.randrange(1, 8 * sz)}, {reg(sz)}"]
    if k < 0.66:
        return cond() + [f"set{R.choice(CC)} {reg(1)}"]
    if k < 0.68:
        return cond() + [f"cmov{R.choice(CC)}{SUF[max(sz, 2)]} {reg(max(sz, 2))}, {reg(max(sz, 2))}"]
    if k < 0.70:
        p, m = mem(sz)
        return p + [f"{R.choice(['add', 'xor', 'sub'])}{s} {reg(sz)}, {m}"]
    if k < 0.78:
        p, m = mem(16, 1)
        return p + [R.choice([f"movdqa {m}, {x()}", f"movdqu {m}, {x()}", f"pcmpeqb {m}, {x()}", f"movdqa {x()}, {m}"])]
    if k < 0.88:
        return [
            f"{R.choice(['pcmpeqb', 'pcmpeqw', 'pcmpeqd', 'pcmpgtb', 'pcmpgtw', 'pand', 'por', 'pxor', 'pandn', 'paddb', 'psubb', 'pminub', 'pmaxub', 'movdqa', 'punpcklbw', 'pshufd $%d,' % R.randrange(256)])} {x()}, {x()}"
        ]
    if k < 0.91:
        return [f"{R.choice(['psrlw', 'psllw', 'psrld', 'pslldq', 'psrldq'])} ${R.randrange(1, 15)}, {x()}"]
    if AVX and k < 0.96:
        q = R.random()
        if q < 0.3:
            p, m = mem(32, 1)
            return p + [R.choice([f"vmovdqu {m}, {y()}", f"vpcmpeqb {m}, {y()}, {y()}", f"vmovdqu {y()}, {m}"])]
        if q < 0.7:
            return [f"{R.choice(['vpcmpeqb', 'vpcmpgtb', 'vpcmpeqw', 'vpand', 'vpor', 'vpxor', 'vpaddb', 'vpminub'])} {y()}, {y()}, {y()}"]
        if q < 0.75:
            return [f"vpcmpeqb {x()}, {x()}, {x()}"]
        return [f"vpmovmskb {R.choice([y(), y(), x()])}, {reg(4)}"]
    if k < 0.98:
        return [f"pmovmskb {x()}, {reg(4)}"]
    r = reg(4)
    return [f"orl $0x10000, {r}", f"bsfl {r}, {R.choice([r, r, reg(4)])}"]


def cond():
    sz = R.choice([1, 1, 2, 4, 4, 8])
    s = SUF[sz]
    k = R.random()
    if k < 0.3:
        return [f"test{s} {(r := reg(sz))}, {r}"]
    if k < 0.4:
        return [f"cmp{s} $0, {reg(sz)}"]
    if k < 0.55:
        return [f"cmp{s} {reg(sz)}, {reg(sz)}"]
    if k < 0.65:
        return [f"cmp{s} ${R.randrange(-128, 128)}, {reg(sz)}"]
    if k < 0.72:
        p, m = mem(sz)
        return p + [f"cmp{s} {R.choice([reg(sz), '$%d' % R.randrange(-128, 128)])}, {m}"]
    if k < 0.78:
        return [f"{R.choice(['add', 'sub', 'and', 'or', 'xor'])}{s} {reg(sz)}, {reg(sz)}"]
    if AVX and k < 0.84:
        r = reg(4)
        return [
            f"vpcmpeqb {y()}, {y()}, {(a := y())}",
            f"vpmovmskb {R.choice([a, a, y()])}, {r}",
            R.choice([f"testl {r}, {r}", f"cmpl $-1, {r}", f"cmpl $0, {r}"]),
        ]
    if k < 0.9:  # a search
        r = reg(4)
        a = x()
        p, m = mem(16, 1)
        return (
            p
            + R.choice(
                [[f"pcmpeqb {x()}, {a}"], [f"pcmpeqb {m}, {a}"], [f"pcmpeqb {x()}, {a}", f"por {x()}, {a}"], [f"pxor {x()}, {a}"], []]
            )
            + [f"pmovmskb {a}, {r}"]
            + ([f"movl {reg(4)}, {reg(4)}"] if R.random() < 0.2 else [])
            + [R.choice([f"testl {r}, {r}", f"testl {r}, {r}", f"cmpl $0, {r}", f"cmpl $0xFFFF, {r}", f"xorl $0xFFFF, {r}"])]
        )
    return [f"testb ${R.choice([1, 2, 4, 128, 0x7F])}, {reg(1)}"]


def budget():
    return [R.choice(["subl $1, %r11d", "subl $1, %r11d", "addl $-1, %r11d"])]


def load():
    return [f"movl {512 + 4 * R.randrange(256)}(%rdi), {reg(4)}"]


def search(n):
    r = reg(4)
    return [f"pmovmskb %xmm{n}, {r}", f"testl {r}, {r}"]


def after(cc):
    return [f"set{cc} {R.choice([reg(1), '%d(%%rdi)' % (512 + R.randrange(1024))])}"]


for f in range(N):
    o.append(f".p2align {R.choice([2, 4, 5])}, 0x90\n_bytes_{f}:\n    pushq %rbx")
    o += (
        [f"    movq {8 * i}(%rdi), %{name(r, 8)}" for i, r in enumerate(G)]
        + [f"    vmovdqu {128 + 32 * i}(%rdi), %ymm{i}" if AVX else f"    movdqu {128 + 32 * i}(%rdi), %xmm{i}" for i in range(NV)]
        + ["    movl 64(%rdi), %r11d"]
    )
    for _ in range(R.choice([1, 1, 2, 3])):
        o += [
            l if l.endswith(":") else "    " + l
            for l in (arms(R, lab, insn, cond, budget, load, search) if R.random() < 0.3 else loop(R, lab, insn, cond, budget, after))
            + insn()
        ]
    o += [f"    movq %{name(r, 8)}, {2048 + 8 * i}(%rdi)" for i, r in enumerate(G)] + [
        f"    vmovdqu %ymm{i}, {2112 + 32 * i}(%rdi)" if AVX else f"    movdqu %xmm{i}, {2112 + 32 * i}(%rdi)" for i in range(NV)
    ]
    o += (["    vzeroupper"] if AVX else []) + ["    movl %r11d, 2368(%rdi)", "    popq %rbx", "    retq"]
o += [
    ".globl _bytes_count, _bytes_table",
    ".section __DATA,__const",
    ".p2align 3",
    f"_bytes_count: .long {N}",
    ".p2align 3",
    "_bytes_table:",
] + [f"    .quad _bytes_{f}" for f in range(N)]
open(sys.argv[3], "w").write("\n".join(o) + "\n")

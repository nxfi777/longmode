#!/usr/bin/env python3
"""Random ring 3 programs for the interrupt test, as assembly: gen.py COUNT SEED AVX(0|1) > progs.s
Each is a loop of one block with up to 150 instructions of the kinds the translator remembers things about: flags left for later, stack slots known to be in a
register, address and vector scratch registers, constants, zero-extended registers, pushes and pops. r15 points to the data page, rcx counts down, rbp and rsp are frame pointers.
TURNED=1 in the environment: with loops of the shapes in ../loops/shapes.py inside, among them those the translator turns round."""

import os, random, sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "loops"))
from shapes import loop

TURNED = os.environ.get("TURNED") == "1"
labels = 0
count, seed, avx = int(sys.argv[1]), int(sys.argv[2]), int(sys.argv[3])
R = random.Random(seed)
G = ["ax", "bx", "dx", "si", "di"]
N = [8, 9, 10, 11, 12, 13, 14]
regs = [("r" + g, "e" + g, g, g[0] + "l" if g[1] == "x" else g + "l") for g in G] + [(f"r{n}", f"r{n}d", f"r{n}w", f"r{n}b") for n in N]


def reg(sz):
    return "%" + R.choice(regs)[{8: 0, 4: 1, 2: 2, 1: 3}[sz]]


def suf(sz):
    return {8: "q", 4: "l", 2: "w", 1: "b"}[sz]


def slot(sz):
    return R.choice([f"{8 * R.randrange(0, R.choice([12, 12, 31]))}(%rsp)", f"{-8 * R.randrange(1, 12)}(%rbp)"])


def xmm(n=16):
    return f"%xmm{R.randrange(n)}"


def ymm():
    return f"%ymm{R.randrange(16)}"


CC = ["o", "no", "b", "ae", "e", "ne", "be", "a", "s", "ns", "p", "np", "l", "ge", "le", "g"]


def quiet():  # leaves the flags alone
    k = R.randrange(20)
    s = R.choice([4, 8, 8])
    if k < 3:
        return [f"mov{suf(s)} {reg(s)}, {slot(s)}"]
    if k < 6:
        return [f"mov{suf(s)} {slot(s)}, {reg(s)}"]
    if k == 6:
        return [f"leaq {R.randrange(-200, 200)}({reg(8)},{reg(8)},{R.choice([1, 2, 4, 8])}), {reg(8)}"]
    if k == 7:
        return [f"movl ${R.randrange(1 << 31)}, {reg(4)}"]
    if k == 8:
        return [f"movzbl {reg(1)}, {reg(4)}"]
    if k == 9:
        return [f"movslq {reg(4)}, {reg(8)}"]
    if k == 10:
        return [f"bswapq {reg(8)}"]
    if k == 11:
        return [f"notq {reg(8)}"]
    if k == 12:
        a = R.sample(regs, R.randrange(1, 5))
        return [f"pushq %{r[0]}" for r in a] + ([quiet_reg()] if R.random() < 0.5 else []) + [f"popq %{r[0]}" for r in R.sample(a, len(a))]
    if k == 13:
        return [f"movq {reg(8)}, {xmm()}"]
    if k == 14:
        return [f"movq {xmm()}, {reg(8)}"]
    if k == 15:
        return [f"mov{suf(s)} {R.randrange(0, 60) * 8}(%r15), {reg(s)}"]
    if k == 17:  # one address with an index, used a few times
        i, j = R.sample(regs, 2)
        m = R.choice([1, 2, 4])
        out = [f"movzbl {reg(1)}, %{i[1]}"]
        for _ in range(R.randrange(2, 4)):
            out += [f"mov{suf(s)} {8 * R.randrange(4)}(%r15,%{i[0]},{m}), %{j[0 if s == 8 else 1]}"] + (
                [f"leaq {R.randrange(1, 99)}(%{j[0]}), %{j[0]}"] if R.random() < 0.5 else []
            )
        return out
    if k == 18:  # a few numbers next to the code
        return sum(
            (
                [f"mov{suf(s)} Lnumbers+{8 * R.randrange(8)}(%rip), {reg(s)}"] + ([quiet_reg()] if R.random() < 0.5 else [])
                for _ in range(R.randrange(1, 4))
            ),
            [],
        )
    return vec()


def quiet_reg():
    return f"leaq {R.randrange(1, 99)}({reg(8)}), {reg(8)}"


def vec():
    k = R.randrange(12 if avx else 8)
    if k == 0:
        return [f"paddq {xmm()}, {xmm()}"]
    if k == 1:
        return [f"pxor {xmm()}, {xmm()}"]
    if k == 2:
        return [f"pshufd ${R.randrange(256)}, {xmm()}, {xmm()}"]
    if k == 3:
        return [f"pmuludq {xmm()}, {xmm()}"]
    if k == 4:
        return [f"movdqu {xmm()}, {16 * R.randrange(6)}(%rsp)"]
    if k == 5:
        return [f"movdqu {16 * R.randrange(6)}(%rsp), {xmm()}"]
    if k == 6:
        return [f"cvtsi2sdq {reg(8)}, {xmm()}"]
    if k == 7:
        return [f"punpcklqdq {xmm()}, {xmm()}"]
    if k == 8:
        return [f"vpaddq {ymm()}, {ymm()}, {ymm()}"]
    if k == 9:
        return [f"vpxor {ymm()}, {ymm()}, {ymm()}"]
    if k == 10:
        return [f"vpermq ${R.randrange(256)}, {ymm()}, {ymm()}"]
    return [f"vextracti128 $1, {ymm()}, {xmm()}"]


def sets():  # (instructions, flags that are defined after them: a mask of CF PF AF ZF SF OF)
    k = R.randrange(9)
    s = R.choice([1, 2, 4, 4, 8, 8, 8])
    f = suf(s)
    if k < 3:
        op = R.choice(["add", "sub", "cmp", "add", "sub"])
        a = R.choice([reg(s), f"${R.randrange(-120, 120)}", slot(s)])
        return [f"{op}{f} {a}, {reg(s)}"], 0x8D5
    if k == 3:
        return [f"{R.choice(['and', 'or', 'xor', 'test'])}{f} {reg(s)}, {reg(s)}"], 0x8C5
    if k == 4:
        return [f"cmp{f} ${R.randrange(-120, 120)}, {slot(s)}"], 0x8D5
    if k == 5:
        return [f"neg{f} {reg(s)}"], 0x8D5
    if k == 6:
        return [f"add{f} {reg(s)}, {slot(s)}"], 0x8D5
    if k == 7:
        return [f"add{f} {reg(s)}, {reg(s)}", f"{R.choice(['inc', 'dec'])}{f} {reg(s)}"], 0x8D5
    return [f"cmp{f} {slot(s)}, {reg(s)}"], 0x8D5


def reads(mask):
    k = R.randrange(7)
    s = R.choice([4, 8])
    if k == 0:
        return [f"set{R.choice(CC)} {reg(1)}"]
    if k == 1:
        return [f"cmov{R.choice(CC)}{suf(s)} {reg(s)}, {reg(s)}"]
    if k == 2:
        return [f"{R.choice(['adc', 'sbb'])}{suf(s)} {reg(s)}, {reg(s)}"]
    if k == 3:
        r = reg(8)
        return ["pushfq", f"popq {r}", f"andl ${mask}, %{[x for x in regs if '%' + x[0] == r][0][1]}"]
    if k == 4:  # a short jump
        n = R.randrange(1 << 30)
        body = sum((quiet() for _ in range(R.randrange(1, 4))), [])
        return [f"j{R.choice(CC)} Lj{n}"] + body + [f"Lj{n}:"]
    if k == 5:
        return [f"set{R.choice(CC)} {slot(1)}"]
    return [f"rcl{suf(s)} $1, {reg(s)}"]


def other():
    k = R.randrange(6)
    s = R.choice([4, 8])
    if k == 0:
        return [f"imul{suf(s)} {reg(s)}, {reg(s)}"]
    if k == 1:
        return [f"{R.choice(['shl', 'shr', 'sar', 'rol', 'ror'])}{suf(s)} ${R.randrange(1, 31)}, {reg(s)}"]
    if k == 2:
        return [f"{R.choice(['shl', 'shr', 'sar'])}{suf(s)} %cl, {reg(s)}"]
    if k == 3:
        return [f"mul{suf(s)} {reg(s)}"]
    if k == 4:
        return [R.choice(["cltd", "cqto"])]
    return [f"{R.choice(['add', 'or', 'xor', 'sub'])}{suf(s)} ${R.randrange(-100, 100)}, {slot(s)}"]


def lab():
    global labels
    labels += 1
    return f"Lt{labels}"


def all_set():
    while True:
        i, mask = sets()
        if mask & 0x8C5 == 0x8C5:
            return i


def search():
    x = xmm()
    r = R.choice(regs)[1]
    return [
        f"{R.choice(['pcmpeqb', 'pcmpgtb', 'pcmpeqw', 'pxor'])} {xmm()}, {x}",
        f"pmovmskb {x}, %{r}",
        f"{R.choice([f'testl %{r}, %{r}', f'cmpl $0xFFFF, %{r}'])}",
    ]


def inner():
    return [f"movl ${R.randrange(1, 12)}, 0x818(%r15)"] + loop(
        R,
        lab,
        lambda: other() if R.random() < 0.3 else quiet(),
        lambda: search() if R.random() < 0.25 else all_set(),
        lambda: ["subl $1, 0x818(%r15)"],
        lambda cc: [f"set{cc} {R.choice([reg(1), slot(1)])}"],
    )


print(".text\n.p2align 12\n.globl _progs, _progs_end, _prog_at\n_progs:")
for p in range(count):
    print(f"Lprog{p}:\n    movq 0x800(%r15), %rcx\n    movq $0, 0x808(%r15)")
    print("".join(f"    movq {8 * i}(%r15), %{r[0]}\n" for i, r in enumerate(regs)), end="")
    print(
        "".join(
            (f"    vmovdqu {32 * i + 0x200}(%r15), %ymm{i}\n" if avx else f"    movdqu {16 * i + 0x200}(%r15), %xmm{i}\n")
            for i in range(16)
        ),
        end="",
    )
    print("    movq %rsp, %rbp\n    subq $256, %rsp")
    print("".join(f"    movq {8 * i}(%r15), %rax\n    movq %rax, {8 * i}(%rsp)\n" for i in range(32)), end="")
    print(f"    movq (%r15), %rax\n    .p2align 4\nLloop{p}:")
    want = R.randrange(10, 150)
    out = []
    while len(out) < want:
        k = R.random()
        if TURNED and R.random() < 0.12:
            out += inner()
        elif k < 0.45:
            out += quiet()
        elif k < 0.85:
            i, mask = sets()
            out += i
            for _ in range(R.choice([0, 0, 0, 1, 1, 2, 4])):
                out += quiet()
            out += reads(mask)
        else:
            out += other()
    print("\n".join("    " + i if not i.endswith(":") else i for i in out))
    print(f"    decq %rcx\n    jnz Lloop{p}")
    print("".join(f"    movq %{r[0]}, {0x900 + 8 * i}(%r15)\n" for i, r in enumerate(regs)), end="")
    print(
        "".join(
            (f"    vmovdqu %ymm{i}, {32 * i + 0xA00}(%r15)\n" if avx else f"    movdqu %xmm{i}, {16 * i + 0xA00}(%r15)\n")
            for i in range(16)
        ),
        end="",
    )
    print("".join(f"    movq {8 * i}(%rsp), %rax\n    movq %rax, {0xC00 + 8 * i}(%r15)\n" for i in range(32)), end="")
    print("    movq %rbp, %rsp\n    xorl %edi, %edi\n    movl $1, %eax\n    syscall")
print(".p2align 3\nLnumbers: .quad " + ", ".join(hex(R.getrandbits(64)) for _ in range(8)))
print(".p2align 12\n_progs_end:\n.data\n.p2align 3\n_prog_at:")
for p in range(count):
    print(f"    .quad Lprog{p} - _progs")
print("    .quad -1")

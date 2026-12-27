#!/usr/bin/env python3
"""Random runs of instructions that write parts of registers: make.py SEED FUNCTIONS OUT.s
Byte, second-byte, word, 32- and 64-bit instructions on a few registers, among them everything the translator uses to know that a register's upper bits are zero (movzx, xor r,r, constants, and,
shr, setcc after them). Every function takes a pointer to its registers and memory in rdi, loads them, runs, and stores all registers in full and the flags that are defined. A flag is read only where
the manuals define it, so two correct machines agree on everything stored."""

import random, sys

R = random.Random(int(sys.argv[1]))
N = int(sys.argv[2])
o = [".text"]
G = ["ax", "bx", "cx", "dx", "si", "r8", "r9", "r10"]  # rdi: memory; rsp, rbp stay as they are


def n8(r):
    return r[0] + "l" if r[1] == "x" else r + "l" if r[0] != "r" else r + "b"


def n8h(r):
    return r[0] + "h"


def n16(r):
    return r + "w" if r[0] == "r" else r


def n32(r):
    return r + "d" if r[0] == "r" else "e" + r


def n64(r):
    return r if r[0] == "r" else "r" + r


NAME = {1: n8, 2: n16, 4: n32, 8: n64}
SUF = {1: "b", 2: "w", 4: "l", 8: "q"}
C, P, Z, S, O = 1, 2, 4, 8, 16
ALL = C | P | Z | S | O
CC = [
    ("o", O),
    ("no", O),
    ("b", C),
    ("ae", C),
    ("e", Z),
    ("ne", Z),
    ("be", C | Z),
    ("a", C | Z),
    ("s", S),
    ("ns", S),
    ("p", P),
    ("np", P),
    ("l", S | O),
    ("ge", S | O),
    ("le", S | O | Z),
    ("g", S | O | Z),
]
for f in range(N):
    valid = 0
    body = []
    lab = 0
    pend = []

    def e(s):
        body.append("    " + s)

    def reg(sz, high=True):  # a register's name; for bytes sometimes ah, bh, ch, dh
        r = R.choice(G)
        if sz == 1 and high and r in ("ax", "bx", "cx", "dx") and R.random() < 0.22:
            return "%" + n8h(r), True
        return "%" + NAME[sz](r), False

    def rex(n):
        n = n.strip("%")
        return n in ("sil", "dil") or n[0] == "r"

    def two(sz):  # ah.. can't stand beside a register that needs a REX prefix
        while True:
            (a, h), (b, k) = reg(sz), reg(sz)
            if not ((h and rex(b)) or (k and rex(a))):
                return a, b

    def mem(sz):
        return f"{R.randrange(0, 256 - sz)}(%rdi)"

    def imm(sz):
        return R.choice(
            [0, 1, -1, 2, 0x7F, -128, R.randrange(-128, 128)]
            if sz == 1
            else [0, 1, -1, 0xFF, 0x80, R.randrange(-128, 128), R.randrange(-32768, 32768)]
            if sz == 2
            else [0, 1, -1, 0xFF, 0xFFFF, 0x100, R.randrange(-128, 128), R.randrange(-(2**31), 2**31)]
        )

    def size():
        return R.choices([1, 2, 4, 8], [6, 2, 4, 2])[0]

    for i in range(R.randrange(8, 40)):
        k = R.random()
        sz = size()
        s = SUF[sz]
        if R.random() < 0.10:  # a register with known zeros, a write to a part of it, then a use that shows a wrong belief about it
            r = R.choice(["ax", "bx", "cx", "dx"])
            t = R.choice([x for x in G if x != r])
            q = R.randrange(6)
            w = "w" if R.random() < 0.3 else "b"
            b8, b32 = n8(r), n32(r)
            if q == 0:
                e(f"movz{w}l {mem(1 if w == 'b' else 2)}, %{b32}")
            elif q == 1:
                e(f"movz{w}l %{n8(t) if w == 'b' else n16(t)}, %{b32}")
            elif q == 2:
                n = R.choice([23, 24, 25, 15, 16, 17, 26, 7, 8, 9])
                e(f"shrl ${n}, %{b32}")
                valid = C | P | Z | S
            elif q == 3:
                e(f"movl ${R.choice([0, 1, 0xFF, 0x100, 0x1FF, 0xFFFF, 0x10000, R.randrange(256), R.randrange(65536)])}, %{b32}")
            elif q == 4:
                e(f"andl ${R.choice([0xFF, 0x7F, 0x1FF, 0x100, 0xFFFF, 0x1FFFF])}, %{b32}")
                valid = ALL
            else:
                e(f"xorl %{b32}, %{b32}")
                valid = ALL
            for _ in range(R.randrange(0, 3)):
                q = R.randrange(9)
                h = n8h(r)
                o8 = R.choice(["al", "bl", "cl", "dl", "ah", "bh", "ch", "dh"])
                if q == 0:
                    e(f"movb {mem(1)}, %{h}")
                elif q == 1:
                    e(f"movb %{o8}, %{h}")
                elif q == 2:
                    e(f"{R.choice(['add', 'or', 'xor', 'sub'])}b %{o8}, %{R.choice([h, b8])}")
                    valid = ALL
                elif q == 3:
                    e(f"{R.choice(['inc', 'dec', 'not', 'neg'])}b %{R.choice([h, b8])}")
                    valid = 0
                elif q == 4:
                    e(f"movw {mem(2)}, %{n16(r)}")
                elif q == 5:
                    e(f"{R.choice(['add', 'or', 'xor', 'sub'])}w %{n16(t)}, %{n16(r)}")
                    valid = ALL
                elif q == 6:
                    e(f"movb ${R.randrange(-128, 128)}, %{R.choice([h, b8])}")
                elif q == 7:
                    e(
                        f"{R.choice(['shl', 'rol', 'ror', 'shr'])}{R.choice(['b', 'w', 'l'])} $1, %{b8}".replace(
                            f"w $1, %{b8}", f"w $1, %{n16(r)}"
                        ).replace(f"l $1, %{b8}", f"l $1, %{b32}")
                    )
                    valid = 0
                else:
                    e(f"xchgb %{h}, %{b8}")
            q = R.randrange(6)
            u = n32(R.choice(G))
            if q == 0:
                e(f"movzbl %{b8}, %{u}")
            elif q == 1:
                e(f"movzwl %{n16(r)}, %{u}")
            elif q == 2:
                e(f"cmpb {mem(1)}, %{b8}")
                valid = ALL
            elif q == 3:
                e(f"orb %{b8}, %{n8(t)}")
                valid = ALL
            elif q == 4:
                e(f"movzbq %{b8}, %{n64(r)}")
            else:
                e(f"xorw %{n16(r)}, %{n16(t)}")
                valid = ALL
            continue
        if k < 0.13:  # something that leaves zeros above
            r = n32(R.choice(G))
            q = R.randrange(8)
            if q == 0:
                e(f"xorl %{r}, %{r}")
                valid = ALL
            elif q == 1:
                e(f"movzbl {mem(1)}, %{r}")
            elif q == 2:
                e(f"movzwl {mem(2)}, %{r}")
            elif q == 3:
                e(f"movzbl {reg(1, False)[0]}, %{r}")
            elif q == 4:
                e(f"movl ${R.choice([0, 1, 0xFF, 0x100, 0xFFFF, R.randrange(256)])}, %{r}")
            elif q == 5:
                e(f"andl ${R.choice([0xFF, 0xF, 0x80, 0xFFFF, 0xFF00])}, %{r}")
                valid = ALL
            elif q == 6:
                e(f"shrl ${R.choice([24, 16, 25, 31, 8, 1])}, %{r}")
                valid = C | P | Z | S
            else:
                e(f"movzwl {reg(2)[0]}, %{r}")
        elif k < 0.40:  # arithmetic
            op = R.choice(["add", "sub", "and", "or", "xor", "or", "xor", "and", "cmp", "test", "adc", "sbb"])
            if op in ("adc", "sbb") and not valid & C:
                op = "add"
            q = R.random()
            if q < 0.4:
                a, b = two(sz)
            elif q < 0.6:
                a, b = "$%d" % imm(sz), reg(sz)[0]
            elif q < 0.8:
                a, b = mem(sz), reg(sz)[0]
            elif q < 0.9:
                a, b = reg(sz)[0], mem(sz)
            else:
                a, b = "$%d" % imm(sz), mem(sz)
            if op == "test" and a.endswith("(%rdi)"):
                a, b = b, a
            e(f"{op}{s} {a}, {b}")
            valid = ALL
        elif k < 0.55:  # moves
            q = R.random()
            if q < 0.35:
                a, b = two(sz)
                e(f"mov{s} {a}, {b}")
            elif q < 0.5:
                e(f"mov{s} ${imm(sz)}, {reg(sz)[0]}")
            elif q < 0.7:
                e(f"mov{s} {mem(sz)}, {reg(sz)[0]}")
            elif q < 0.85:
                e(f"mov{s} {reg(sz)[0]}, {mem(sz)}")
            elif q < 0.95:
                a, b = reg(1)
                d = R.choice([2, 4, 8])
                t = R.choice(G)
                if b and (t[0] == "r" or d == 8):
                    a = reg(1, False)[0]
                e(f"mov{R.choice('zs')}b{SUF[d]} {a}, %{NAME[d](t)}")
            else:
                e(f"mov{R.choice('zs')}wl {reg(2)[0]}, %{n32(R.choice(G))}")
        elif k < 0.70:  # a condition into a byte, or a conditional move
            cs = [c for c, u in CC if u & valid == u]
            if not cs:
                a, b = two(sz)
                e(f"cmp{s} {a}, {b}")
                valid = ALL
                cs = [c for c, u in CC]
            c = R.choice(cs)
            if R.random() < 0.7:
                e(f"set{c} {reg(1)[0] if R.random() < 0.9 else mem(1)}")
            else:
                d = R.choice([2, 4, 4, 8])
                e(f"cmov{c}{SUF[d]} {mem(d) if R.random() < 0.25 else '%' + NAME[d](R.choice(G))}, %{NAME[d](R.choice(G))}")
        elif k < 0.80:  # one operand, and shifts
            q = R.random()
            a = reg(sz)[0] if R.random() < 0.85 else mem(sz)
            if q < 0.3:
                e(f"{R.choice(['inc', 'dec'])}{s} {a}")
                valid = valid & C | P | Z | S | O
            elif q < 0.4:
                e(f"neg{s} {a}")
                valid = ALL
            elif q < 0.5:
                e(f"not{s} {a}")
            elif q < 0.9:
                n = R.choice(
                    [1, 2, 3, 4, 7]
                    + ([8, 15] if sz > 1 else [])
                    + ([16, 24, 25, 31] if sz > 2 else [])
                    + ([32, 48, 56, 63] if sz > 4 else [])
                )
                e(f"{R.choice(['shl', 'shr', 'shr', 'sar'])}{s} ${n}, {a}")
                valid = C | P | Z | S | (O if n == 1 else 0)
            else:
                e(f"{R.choice(['rol', 'ror'])}{s} ${R.choice([1, 3, 7])}, {a}")
                valid &= P | Z | S
        elif k < 0.88:  # the ones the tracking treats one by one
            q = R.randrange(9)
            r = R.choice(G)
            if q == 0:
                d = R.choice([2, 4, 8])
                e(f"imul{SUF[d]} %{NAME[d](R.choice(G))}, %{NAME[d](r)}")
                valid = C | O
            elif q == 1:
                d = R.choice([4, 8])
                e(f"bswap{SUF[d]} %{NAME[d](r)}")
            elif q == 2:
                d = R.choice([2, 4, 8])
                e(f"{R.choice(['bt', 'bts', 'btr', 'btc'])}{SUF[d]} ${R.randrange(d * 8)}, %{NAME[d](r)}")
                valid = valid & Z | C
            elif q == 3:
                d = R.choice([4, 8])
                e(f"{R.choice(['bt', 'bts', 'btr', 'btc'])}{SUF[d]} %{NAME[d](R.choice(G))}, %{NAME[d](r)}")
                valid = valid & Z | C
            elif q == 4:
                e(R.choice(["cbtw", "cwtl", "cltq", "cwtd", "cltd", "cqto"]))
            elif q == 5:
                a, b = two(sz)
                e(f"xchg{s} {a}, {b}")
            elif q == 6:
                d = R.choice([4, 8])
                e(f"lea{SUF[d]} {R.randrange(-300, 300)}(%{n64(R.choice(G))},%{n64(R.choice(G))},{R.choice([1, 2, 4, 8])}), %{NAME[d](r)}")
            elif q == 7:
                e(f"pushq %{n64(R.choice(G))}")
                e(f"popq %{n64(r)}")
            else:
                d = R.choice([4, 8])
                e(
                    f"imul{SUF[d]} ${R.randrange(-(2**31), 2**31) if R.random() < 0.3 else R.randrange(-300, 300)}, %{NAME[d](R.choice(G))}, %{NAME[d](r)}"
                )
                valid = C | O
        elif k < 0.97 and len(pend) < 3:  # a branch over what follows
            cs = [c for c, u in CC if u & valid == u]
            if cs:
                lab += 1
                e(f"j{R.choice(cs)} L{f}_{lab}")
                pend.append([lab, R.randrange(1, 7), valid])
        for p in pend[:]:  # labels come due; behind one only what is defined on both ways is
            p[1] -= 1
            if p[1] <= 0:
                body.append(f"L{f}_{p[0]}:")
                valid &= p[2]
                pend.remove(p)
    for p in pend:
        body.append(f"L{f}_{p[0]}:")
        valid &= p[2]
    o += (
        [".p2align 4", f".globl _bytes_{f}", f"_bytes_{f}:", "    pushq %rbx"]
        + [f"    movq {256 + 8 * i}(%rdi), %{n64(r)}" for i, r in enumerate(G)]
        + body
    )
    for i, (c, u) in enumerate(CC[::2]):  # what the flags are at the end, one by one
        if u & valid == u:
            o.append(f"    set{c} {384 + i}(%rdi)")
    o += [f"    movq %{n64(r)}, {320 + 8 * i}(%rdi)" for i, r in enumerate(G)] + ["    popq %rbx", "    retq"]
o += (
    [".const" if False else ".data", ".globl _bytes_table", ".p2align 3", "_bytes_table:"]
    + [f"    .quad _bytes_{f}" for f in range(N)]
    + [".globl _bytes_count", "_bytes_count: .long %d" % N]
)
open(sys.argv[3], "w").write("\n".join(o) + "\n")

#!/usr/bin/env python3
"""Writes the C source for run.py: FUNCTIONS small functions of ordinary kinds (fields of structures, tests, short loops, calls, small copies, some floating point), and one that calls all of them once.
No data outside the stack and what is passed in, so that the machine code can be copied anywhere and run there: gen.py FUNCTIONS SEED"""

import random, sys

n, seed = int(sys.argv[1]), int(sys.argv[2])
r = random.Random(seed)
print("""#include <stdint.h>
typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32; typedef uint64_t u64; typedef int32_t i32; typedef int64_t i64;
typedef struct S { u64 q[8]; u32 d[16]; u16 w[16]; u8 b[32]; double x[8]; struct S *next; struct { u64 a, b, c, d; } r[4]; } S;
#define N __attribute__((noinline))
static N u64 leaf0(S *s, u64 a) { return s->q[1] + a; } static N u32 leaf1(S *s, u32 a) { return a > s->d[3] ? a - s->d[3] : a + 1; } static N void leaf2(S *s, u32 k) { s->b[k & 31]++; }""")
Q = lambda: f"s->q[{r.randrange(8)}]"
D = lambda: f"s->d[{r.randrange(16)}]"
W = lambda: f"s->w[{r.randrange(16)}]"
B = lambda: f"s->b[{r.randrange(32)}]"
X = lambda: f"s->x[{r.randrange(8)}]"


def value(depth=0):
    k = r.randrange(12)
    if k < 4 or depth > 1:
        return r.choice(["a", "b", Q(), D(), W(), B(), str(r.randrange(1, 5000))])
    return (
        f"({value(depth + 1)} {r.choice(['+', '-', '&', '|', '^', '+', '+', '*'])} {value(depth + 1)})"
        if k < 10
        else f"({value(depth + 1)} {r.choice(['>>', '<<'])} {r.randrange(1, 9)})"
    )


def test():
    return r.choice(
        [
            f"{D()} {r.choice(['>', '<', '==', '!='])} (u32){value(1)}",
            f"{Q()} & {1 << r.randrange(12)}",
            f"(i32){value(1)} < {r.randrange(100)}",
            f"{B()} == {r.randrange(256)}",
            "a > b",
            f"!{W()}",
        ]
    )


def stmt(i, depth):
    k = r.randrange(20)
    if k < 6:
        return f"{r.choice([Q, D, W, B, D, Q])()} {r.choice(['=', '+=', '^=', '=', '='])} {value()};"
    if k < 9:
        return f"{r.choice(['a', 'b'])} = {value()};"
    if k < 13 and depth < 2:
        return f"if ({test()}) {{ {body(i, depth + 1, 1 + r.randrange(3))} }}" + (
            f" else {{ {body(i, depth + 1, 1 + r.randrange(2))} }}" if r.randrange(2) else ""
        )
    if k == 13 and depth < 1:
        return f"for (u32 i = 0; i < {r.randrange(2, 5)}; i++) {{ {body(i, 2, 1 + r.randrange(2))} s->d[i] += (u32)a; }}"
    if k < 16:
        return r.choice(
            [
                f"a += leaf0(s, {value()});",
                f"b ^= leaf1(s, (u32){value()});",
                "leaf2(s, (u32)a);",
                f"a = f{r.randrange(i)}(s, b, a);" if i and depth == 0 and r.randrange(6) == 0 else "b++;",
            ]
        )
    if k == 16:
        return f"s->r[{r.randrange(4)}] = s->r[{r.randrange(4)}];"
    if k == 17:
        return f"{X()} = {X()} {r.choice(['+', '*', '-'])} {X()};"
    if k == 18:
        return f"{X()} += (double)(i32){D()};"
    return f"if (s->next && {test()}) {{ s->next->q[{r.randrange(8)}] += a; }}"


def body(i, depth, m):
    return " ".join(stmt(i, depth) for _ in range(m))


for i in range(n):
    print(f"static N u64 f{i}(S *s, u64 a, u64 b) {{ {body(i, 0, 3 + r.randrange(8))} return a ^ b; }}")
for j in range(0, n, 50):
    print(
        f"static N u64 g{j}(S *s, u64 a) {{ "
        + " ".join(f"a = f{i}(s, a, {r.randrange(1000)});" for i in range(j, min(n, j + 50)))
        + " return a; }"
    )
print("u64 everything(S *s, u64 a) { " + " ".join(f"a += g{j}(s, a);" for j in range(0, n, 50)) + " return a; }")

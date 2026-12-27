"""Loops as compilers and people write them, above all with the test at the top and a jump back at the bottom: a second way out, `continue` to the top or to the bottom, loops in loops, tests that read
flags set at the bottom, code between the loop and what comes after it, and flags of the way out read behind the loop. Used by make.py (against Rosetta) and by ../resume/gen.py (under interrupts)."""

CC = ["o", "no", "b", "ae", "e", "ne", "be", "a", "s", "ns", "p", "np", "l", "ge", "le", "g"]


def loop(R, lab, insn, cond, budget, after, depth=0):
    """lab(): a new label. insn(): instructions that do anything but jump. cond(): instructions after which all flags but AF are defined. budget(): instructions that count the passes and set the sign flag after the
    last. after(cc): one that reads a condition. Everything returns a list of lines."""
    top, out, bottom = lab(), lab(), lab()
    far = lab() if R.random() < 0.3 else None
    o = []
    clean = True
    used = False
    old_flags = R.random() < 0.12
    cc = R.choice(CC)
    for _ in range(R.choice([0, 0, 1, 2])):
        o += insn()
    if old_flags:
        o += cond()
    o.append(top + ":")
    counted = R.random() < 0.25 and not old_flags
    if old_flags:
        o.append(f"j{cc} {out}")
    elif counted:  # nothing but the count
        for _ in range(R.choice([0, 0, 1, 2])):
            o += insn()
        o += budget() + [f"js {out}"]
    elif R.random() < 0.92:
        for _ in range(R.choice([0, 0, 0, 1, 1, 2, 3, 5])):
            o += insn()
        o += cond() + [f"j{R.choice(CC)} {out}"]
    items = R.choice([0, 1, 1, 2, 2, 3, 4, 6])
    at = R.randrange(items + 1)
    for i in range(items + 1):
        if i == at and not counted:
            o += budget() + [f"js {R.choice([out, out, far or out])}"]
        if i == items:
            break
        k = R.random()
        if k < 0.45:
            o += insn()
        elif k < 0.60:
            skip = lab()
            o += cond() + [f"j{R.choice(CC)} {skip}"] + insn() + [skip + ":"]
        elif k < 0.70:  # (behind the count, or it might go round for ever)
            if counted or i > at:
                used = True
                o += cond() + [f"j{R.choice(CC)} {bottom}"]
        elif k < 0.76:
            if not old_flags and (counted or i > at):
                o += cond() + [f"j{R.choice(CC)} {top}"]
        elif k < 0.90:
            o += cond() + [f"j{R.choice(CC)} {R.choice([out, far or out])}"]
        elif k < 0.96 and depth < 2:
            o += loop(R, lab, insn, cond, budget, after, depth + 1)
        else:
            skip = lab()
            o += [f"jmp {skip}"] + insn() + [skip + ":"]
    if used:
        o.append(bottom + ":")
    if old_flags:
        o += cond()
    if R.random() < 0.9:
        o.append(f"jmp {top}")
    else:
        o += cond() + [f"j{R.choice(CC)} {top}"]
    if far:
        o.append(far + ":")
        for _ in range(R.randrange(3)):
            o += insn()
            clean = False
        if R.random() < 0.3:
            skip = lab()
            o += [f"jmp {skip}", out + ":"] + insn() + [skip + ":"]
            clean = False
            out = None
    if out:
        o.append(out + ":")
    if clean and R.random() < 0.6:
        o += after(R.choice(CC)) + (after(R.choice(CC)) if R.random() < 0.4 else [])
    return o


def arms(R, lab, insn, cond, budget, load, search):
    """Two ways that meet again, the second of them with a loop in it. What comes behind (load(), then an instruction that sets all flags) is short enough for the translator to give each way its own copy
    of it. search(n): instructions that look at vector n's bytes and leave the zero flag; (vector n first holds a comparison's result, and at the end of a pass no longer)."""
    other, top, end = lab(), lab(), lab()
    n = R.randrange(4)
    o = cond() + [f"j{R.choice(CC)} {other}"]
    for _ in range(R.randrange(1, 4)):
        o += insn()
    o += ["movl %r8d, %r9d", f"jmp {end}", other + ":"]
    for _ in range(R.randrange(0, 2)):
        o += insn()
    o += (
        [f"pcmpeqb %xmm{(n + 1) % 4}, %xmm{n}", top + ":"]
        + search(n)
        + [f"j{R.choice(['e', 'ne'])} {(skip := lab())}"]
        + ["leal 3(%r9,%r9), %r9d", skip + ":", f"{R.choice(['psrlw $1', 'paddb %xmm4', 'pxor %xmm5'])}, %xmm{n}"]
    )
    for _ in range(R.randrange(0, 2)):
        o += insn()
    return o + budget() + [f"jns {top}", end + ":"] + load() + cond()

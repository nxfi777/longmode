#!/usr/bin/env python3
"""A very small debugger for the Windows kernel. It tests that Longmode stops where it should when someone asks from outside.

It speaks Microsoft's kernel debugging protocol over a serial port (KDCOM), as far as these tests need it.
README.md says how to connect it.

  KD_RVA=... kd.py SOCKET check               registers, memory, breakpoints, watchpoints, single steps
  KD_RVA=... kd.py SOCKET endurance SECONDS   stops Windows and lets it go on, as often as it can
  KD_RVA=... kd.py SOCKET crash SECONDS       crashes Windows as WinDbg's .crash does, and waits until it is back
             kd.py SOCKET stay                stays connected and lets Windows go on whenever it stops

KD_RVA says where this Windows has the parts of its kernel that the tests need. where.ps1 prints it.
`check` needs the Python package capstone, to know where each single step has to lead."""
import os
import random
import socket
import struct
import sys
import time

ALL = 0xFFFFFFFFFFFFFFFF
FIRST = 0x80800000                                                  # number of the first packet; after it 0x80800001 and back
MANIPULATE, DEBUG_IO, ACKNOWLEDGE, RESEND, RESET, STATE_CHANGE, FILE_IO = 2, 3, 4, 5, 6, 7, 11
READ, WRITE, GET_CONTEXT, SET_CONTEXT, SET_BREAKPOINT, REMOVE_BREAKPOINT = 0x3130, 0x3131, 0x3132, 0x3133, 0x3134, 0x3135
READ_CONTROL, WRITE_CONTROL, CONTINUE, GET_VERSION, READ_MSR = 0x3137, 0x3138, 0x313C, 0x3146, 0x3152
HANDLED, NOT_HANDLED = 0x00010002, 0x80010001
BREAKPOINT, STEP = 0x80000003, 0x80000004                           # hardware breakpoints and watchpoints report themselves as a step
EXCEPTION, DRIVERS = 0x3030, 0x3031
REGISTERS = ("rax", "rcx", "rdx", "rbx", "rsp", "rbp", "rsi", "rdi", *(f"r{i}" for i in range(8, 16)), "rip")


class Lost(Exception):
    """Windows didn't answer in time, or the port was closed."""


class Kernel:
    def __init__(self, path):
        self.port = socket.socket(socket.AF_UNIX)
        self.port.connect(path)
        self.port.settimeout(0.2)
        self.buffer = bytearray()
        self.number, self.seen = FIRST, None                        # of our next packet, of the last one from Windows
        self.waiting = []                                           # packets that came while we waited for another
        self.text, self.twice = [], 0                               # what Windows printed, and how many packets were sent twice
        self.level = self.cpu = 0
        self.stop, self.breakpoints, self.greeted = None, {}, False
        self.dr7, self.passed = 0, []                               # hardware breakpoints that are on, and stops that weren't meant for us
        self.door = None                                            # where Windows stops when it is asked to

    # The line: packets with a number and a sum, each one acknowledged

    def need(self, n, end):
        while len(self.buffer) < n:
            if time.monotonic() > end:
                raise Lost(f"no answer ({len(self.buffer)} of {n} bytes: {bytes(self.buffer[:24]).hex()})")
            try:
                new = self.port.recv(65536)
            except socket.timeout:
                continue
            if not new:
                raise Lost("the port was closed")
            self.buffer += new

    def packet(self, end):
        """The next packet: (has content, type, number, content)"""
        while True:
            self.need(4, end)
            if self.buffer[:4] in (b"0000", b"iiii"):
                break
            del self.buffer[0]
        self.need(16, end)
        lead, kind, size, number, total = struct.unpack("<4sHHII", bytes(self.buffer[:16]))
        if lead == b"iiii":
            del self.buffer[:16]
            return False, kind, number, b""
        self.need(17 + size, end)
        content, tail = bytes(self.buffer[16:16 + size]), self.buffer[16 + size]
        del self.buffer[:17 + size]
        if tail != 0xAA or sum(content) & 0xFFFFFFFF != total:
            self.control(RESEND, 0)
            self.twice += 1
            return self.packet(end)
        return True, kind, number, content

    def control(self, kind, number):
        self.port.sendall(struct.pack("<4sHHII", b"iiii", kind, 0, number, 0))

    def take(self, packet):
        _, kind, number, content = packet
        self.control(ACKNOWLEDGE, number & ~0x800)
        if number & 0x800:
            self.number = FIRST                                     # Windows has started to count again
        elif number == self.seen:
            return                                                  # sent twice
        self.seen = number & ~0x800
        if kind == DEBUG_IO:
            self.text.append(content[16:].decode("latin1").strip("\0\r\n "))
        else:
            self.waiting.append((kind, content))

    def count_again(self):
        self.number, self.seen = FIRST, None

    def send(self, kind, content, wait=6):
        packet = struct.pack("<4sHHII", b"0000", kind, len(content), self.number, sum(content) & 0xFFFFFFFF) + content + b"\xaa"
        end = time.monotonic() + wait
        self.port.sendall(packet)
        while True:
            answer = self.packet(end)
            if answer[0]:
                self.take(answer)
            elif answer[1] == ACKNOWLEDGE and answer[2] == self.number:
                self.number ^= 1
                return
            elif answer[1] == RESEND:
                self.twice += 1
                self.port.sendall(packet)
            elif answer[1] == RESET:
                self.count_again()

    def receive(self, wait):
        end = time.monotonic() + wait
        while not self.waiting:
            packet = self.packet(end)
            if packet[0]:
                self.take(packet)
            elif packet[1] == RESET:
                self.count_again()
        return self.waiting.pop(0)

    def ask(self, what, details=b"", data=b"", cpu=None, answer=True):
        self.send(MANIPULATE, struct.pack("<IHHII", what, self.level, self.cpu if cpu is None else cpu, 0x103, 0) + details.ljust(40, b"\0") + data)
        while answer:
            kind, content = self.receive(8)
            if kind == FILE_IO:
                self.no_file(content)
            elif kind == MANIPULATE and struct.unpack_from("<I", content)[0] == what:
                return struct.unpack_from("<I", content, 8)[0], content[16:56], content[56:]
            else:
                raise Lost(f"packet {kind} instead of the answer to {what:x}: {content[:16].hex()}")

    def no_file(self, content):
        """Windows asks the debugger for a newer copy of a driver. We have none."""
        self.send(FILE_IO, content[:4] + struct.pack("<I", 0xC000000F) + content[8:64].ljust(56, b"\0"))

    # What a debugger does

    def wait_for_stop(self, wait, every=False):
        """The next stop at something of ours. Windows also reports drivers that come and go, exceptions of programs, and now and then
        answers a request to stop twice. It goes on after those, unless every one is wanted."""
        while True:
            stop = self.next_stop(wait)
            if every or stop["code"] in (BREAKPOINT, STEP) and stop["pc"] != self.door:
                return stop
            self.passed.append(describe(stop))
            self.go(dr7=self.dr7, handled=stop["code"] in (0, BREAKPOINT))    # an exception belongs to a program, and its own handler has it next

    def next_stop(self, wait):
        while True:
            kind, content = self.receive(wait)
            if kind == FILE_IO:
                self.no_file(content)
            elif kind == STATE_CHANGE:
                break
        why, self.level, self.cpu, cpus = struct.unpack_from("<IHHI", content)
        thread, pc = struct.unpack_from("<QQ", content, 16)
        self.stop = {"why": why, "cpu": self.cpu, "cpus": cpus, "thread": thread, "pc": pc,
                     "code": struct.unpack_from("<I", content, 32)[0] if why == EXCEPTION else 0,
                     "dr6": struct.unpack_from("<Q", content, 192)[0] if len(content) >= 200 else 0}
        return self.stop

    def break_in(self, wait=15):
        """Asks Windows to stop, and waits until it does, at the int3 that it has for this"""
        self.door = None
        self.port.sendall(b"b")
        if not self.greeted:
            try:                                                    # a new debugger: from here on both sides count from the beginning
                self.next_stop(3)
            except Lost:
                pass
            self.control(RESET, 0)
            self.waiting.clear()
            self.greeted = True
        while True:
            stop = self.wait_for_stop(wait)
            if stop["code"] == BREAKPOINT and stop["pc"] not in self.breakpoints.values() and self.read(stop["pc"], 1) == b"\xcc":
                self.door = stop["pc"]
                return stop
            self.passed.append(describe(stop))                      # something else was on its way already
            self.go()

    def go(self, step=False, dr7=0, handled=True):
        at = self.stop
        if at and at["code"] == BREAKPOINT and at["pc"] not in self.breakpoints.values() and self.read(at["pc"], 1) == b"\xcc":
            context = bytearray(self.context())                     # an int3 that belongs to Windows: go on behind it
            struct.pack_into("<Q", context, 0xF8, at["pc"] + 1)
            self.set_context(context)
        self.dr7 = dr7
        self.ask(CONTINUE, struct.pack("<IIQQQ", HANDLED if handled else NOT_HANDLED, int(step), dr7, 0, 0), answer=False)

    def step(self, wait=15):
        self.go(step=True)
        return self.wait_for_stop(wait)

    def must(self, *question, **more):
        status, details, data = self.ask(*question, **more)
        assert not status, f"{question[0]:x} answers {status:x}"
        return details, data

    def read(self, address, size):
        found = b""
        while size:
            status, details, data = self.ask(READ, struct.pack("<QII", address & ALL, min(size, 0x800), 0))
            got = struct.unpack_from("<I", details, 12)[0]
            if status or not got:
                raise Lost(f"reading {address:x}: {status:x}")
            found += data[:got]
            address += got
            size -= got
        return found

    def number_at(self, address):
        return struct.unpack("<Q", self.read(address, 8))[0]

    def write(self, address, data):
        status, details, _ = self.ask(WRITE, struct.pack("<QII", address, len(data), 0), data)
        return not status and struct.unpack_from("<I", details, 12)[0] == len(data)

    def context(self, cpu=None):
        return self.must(GET_CONTEXT, cpu=cpu)[1]

    def set_context(self, context):
        self.must(SET_CONTEXT, bytes(context[0x30:0x34]), bytes(context))

    def registers(self, cpu=None):
        return dict(zip(REGISTERS, struct.unpack_from("<17Q", self.context(cpu), 0x78)))

    def control_registers(self, cpu):
        """CR0, CR2, CR3, CR4, DR0 to DR3, DR6, DR7 and the tables, as the kernel keeps them for each processor while it is stopped"""
        return bytearray(self.must(READ_CONTROL, struct.pack("<QII", 2, 0xD8, 0), cpu=cpu)[1])

    def watch(self, address):
        """Puts an address into DR0 of all processors. DR7 comes with go()."""
        for cpu in range(self.stop["cpus"]):
            registers = self.control_registers(cpu)
            struct.pack_into("<Q", registers, 32, address)
            self.must(WRITE_CONTROL, struct.pack("<QII", 2, len(registers), 0), bytes(registers), cpu=cpu)

    def msr(self, number):
        _, low, high = struct.unpack_from("<III", self.must(READ_MSR, struct.pack("<III", number, 0, 0))[0])
        return high << 32 | low

    def set_breakpoint(self, address):
        assert not self.stop or self.stop["pc"] != address, "Windows stands right there: one step first"
        handle = struct.unpack_from("<I", self.must(SET_BREAKPOINT, struct.pack("<QI", address, 0))[0], 8)[0]
        self.breakpoints[handle] = address
        return handle

    def remove_breakpoint(self, handle):
        self.breakpoints.pop(handle, None)
        status = self.ask(REMOVE_BREAKPOINT, struct.pack("<I", handle))[0]
        assert status in (0, 0xC0000001), hex(status)               # C0000001: Windows has taken it away already, because it stopped there

    def version(self):
        got = struct.unpack_from("<HHBBHHBBBBHQQQ", self.must(GET_VERSION)[0])
        return {"build": got[1], "machine": got[5], "base": got[11]}


def describe(stop):
    what = {EXCEPTION: f"exception {stop['code']:x}", DRIVERS: "a driver was loaded or unloaded"}.get(stop["why"], f"event {stop['why']:x}")
    return f"{what}, at {stop['pc']:x}, processor {stop['cpu']}"


def places(kernel, base):
    """Where the kernel has what we need: a function that takes a name. A real debugger reads that from Microsoft's symbols."""
    known = dict(x.split("=") for x in os.environ["KD_RVA"].split(","))
    return lambda name: base + int(known[name], 16)


def check(kernel):
    import capstone
    from capstone import x86
    decoder = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_64)
    decoder.detail = True
    results = []

    odd = []

    def result(what, got, wanted, more=""):
        results.append(got == wanted)
        print(f"{'ok   ' if results[-1] else 'WRONG'}  {what:<66} {got}   {more}".rstrip(), flush=True)
        for line in odd[:5]:
            print("        ", line)
        odd.clear()

    def in_kernel(address):
        return address >> 47 == 0x1FFFF

    together = 0

    def one_step():
        """One instruction further on the same thread. Another processor may have come to the breakpoint at the same moment, and waited for its turn."""
        nonlocal together
        thread, now = kernel.stop["thread"], kernel.step()
        while now["thread"] != thread:
            together += 1
            kernel.go()
            now = kernel.wait_for_stop(15)
        return now

    # Stopping it, registers, memory
    begin = time.monotonic()
    stop = kernel.break_in()
    result("breaking in: Windows stops", f"{stop['code']:x}", f"{BREAKPOINT:x}", f"after {(time.monotonic() - begin) * 1000:.0f} ms, processor {stop['cpu']} of {stop['cpus']}")
    cpus, version = stop["cpus"], kernel.version()
    base = version["base"]
    find = places(kernel, base)
    result("the kernel is x64", f"{version['machine']:x}", "8664", f"build {version['build']}, kernel at {base:x}")
    result("it stopped in the kernel", in_kernel(stop["pc"]), True, f"{stop['pc']:x}")
    at = [kernel.registers(cpu)["rip"] for cpu in range(cpus)]      # a processor that was running a program stands in the program
    result("registers of all processors", sum(a > 0xFFFF and a >> 47 in (0, 0x1FFFF) for a in at), cpus, f"{sum(map(in_kernel, at))} in the kernel")
    control = [struct.unpack_from("<4Q", kernel.control_registers(cpu)) for cpu in range(cpus)]
    result("paging and PAE are on, on all processors", sum(cr0 >> 31 & cr4 >> 5 & 1 for cr0, _, _, cr4 in control), cpus)
    result("rdmsr c0000080: long mode", f"{kernel.msr(0xC0000080):x}", "d01")
    where = find("NtBuildNumber")
    before = kernel.read(where, 4)
    written = kernel.write(where, b"\x44\x33\x22\x11") and kernel.read(where, 4) == b"\x44\x33\x22\x11"
    kernel.write(where, before)
    result("writing to the kernel's memory, and back", written and kernel.read(where, 4) == before, True)

    # Breakpoints
    target = find("NtCreateFile")
    original = kernel.read(target, 16)
    length = next(decoder.disasm(original, target)).size
    right = 0
    for _ in range(20):
        handle = kernel.set_breakpoint(target)
        placed = kernel.read(target, 1) == b"\xcc"
        kernel.go()
        stop = kernel.wait_for_stop(20)
        good = placed and stop["code"] == BREAKPOINT and stop["pc"] == target
        kernel.remove_breakpoint(handle)
        after = one_step()
        good = good and after["code"] == STEP and after["pc"] == target + length
        right += good
        if not good:
            odd.append(f"{describe(stop)}, and after a step {describe(after)}")
    result("bp nt!NtCreateFile: 20 stops there, each with a step behind it", right, 20)
    result("  the instruction is back", kernel.read(target, 16) == original, True)

    # Single steps: each one has to lead to where the instruction says
    handle = kernel.set_breakpoint(target)
    kernel.go()
    pc = kernel.wait_for_stop(20)["pc"]
    kernel.remove_breakpoint(handle)
    known, steps, begin = {}, 0, time.monotonic()
    while steps < 500:
        if pc not in known:
            known[pc] = next(decoder.disasm(kernel.read(pc, 16), pc))
        instruction, now = known[pc], one_step()
        steps += 1
        following, groups, to = pc + instruction.size, set(instruction.groups), now["pc"]
        if groups & {capstone.CS_GRP_JUMP, capstone.CS_GRP_CALL}:
            goal = instruction.operands[0]
            if goal.type == x86.X86_OP_IMM:
                good = to == goal.imm & ALL or to == following and instruction.mnemonic not in ("jmp", "call")
            elif goal.type == x86.X86_OP_MEM and goal.mem.base == x86.X86_REG_RIP:
                good = to == kernel.number_at(following + goal.mem.disp)
            else:
                good = in_kernel(to)
        elif groups & {capstone.CS_GRP_RET, capstone.CS_GRP_IRET}:
            good = in_kernel(to)
        else:
            good = to == following or instruction.mnemonic.startswith("rep") and to == pc
        if not good or now["code"] != STEP:
            odd.append(f"{pc:x} {instruction.mnemonic} {instruction.op_str} led to {to:x} ({now['code']:x})")
        if capstone.CS_GRP_IRET in groups:
            break                                                   # back in the program
        pc = to
    result(f"{steps} single steps, wrong ones", len(odd), 0, f"{(time.monotonic() - begin) * 1000 / steps:.1f} ms each, over this protocol")

    # Hardware breakpoint on code. DR6 says which of the four it was, but that can't be judged from here. It belongs to the
    # processor, and Windows may have moved the thread to another one before it reports. And if two threads come at once,
    # one of them waits, and Windows clears DR6 everywhere before it goes on with the first
    kernel.watch(target)
    right = named = 0
    for _ in range(20):
        kernel.go(dr7=0x402)
        stop = kernel.wait_for_stop(20)
        good = stop["code"] == STEP and stop["pc"] == target
        named += stop["dr6"] & 1
        after = one_step()
        good = good and after["pc"] == target + length
        right += good
        if not good:
            odd.append(f"{describe(stop)}, DR6 {stop['dr6']:x}, and after a step {describe(after)}")
    result("ba e1 nt!NtCreateFile: 20 stops there", right, 20, f"DR6 still named it {named} times")

    # Watchpoint on the field that holds a processor's current thread. Every change of threads writes it,
    # and the instruction before the stop has to be the one that did
    gs = kernel.msr(0xC0000101)
    field, cpu, right, writers = gs + 0x188, kernel.cpu, 0, set()
    kernel.watch(field)
    for _ in range(20):
        kernel.go(dr7=0x90402)
        stop = kernel.wait_for_stop(20)
        registers, code, writer = kernel.registers(), kernel.read(stop["pc"] - 15, 15), None
        for size in range(1, 16):
            for x in decoder.disasm(code[15 - size:], stop["pc"] - size, 1):
                if x.size == size and x.operands and x.operands[0].type == x86.X86_OP_MEM:
                    m = x.operands[0].mem
                    address = m.disp + (registers.get(x.reg_name(m.base), 0) if m.base else 0) + (gs if m.segment == x86.X86_REG_GS else 0)
                    address += registers.get(x.reg_name(m.index), 0) * m.scale if m.index else 0
                    if address & ALL == field:
                        writer = f"{x.mnemonic} {x.op_str}"
        writers.add(writer)
        good = stop["code"] == STEP and writer is not None and stop["cpu"] == cpu and kernel.number_at(field) == stop["thread"]
        right += good
        if not good:
            odd.append(f"{describe(stop)}, DR6 {stop['dr6']:x}, thread {stop['thread']:x}, in the field {kernel.number_at(field):x}")
    result("ba w8 on a processor's current thread: 20 stops right behind it", right, 20, ", ".join(map(str, writers)))
    kernel.watch(0)

    # And Windows goes on
    kernel.go()
    times = []
    right = 0
    for _ in range(10):
        time.sleep(0.4)
        begin = time.monotonic()
        right += in_kernel(kernel.break_in()["pc"])
        times.append(time.monotonic() - begin)
        kernel.go()
    result("breaking in ten more times", right, 10, f"{sorted(times)[5] * 1000:.0f} ms each")
    if together:
        print(f"({together} times two processors came to a breakpoint at the same moment.)")
    if kernel.passed:
        print(f"(Windows reported something else {len(kernel.passed)} times, the first time: {kernel.passed[0]}.)")
    print(f"{len(results)} checks, {results.count(False)} wrong. {kernel.twice} packets were sent twice.")
    return results.count(False)


def endurance(kernel, seconds):
    stop = kernel.break_in()
    target = places(kernel, kernel.version()["base"])("NtCreateFile")
    count, longest, end = {"break-ins": 0, "breakpoints": 0, "steps": 0}, 0, time.monotonic() + float(seconds)
    random.seed(5)
    try:
        while time.monotonic() < end:
            if random.random() < 0.5:
                kernel.go()
                time.sleep(random.choice((0, 0, 0.001, 0.003, 0.02)))
                begin = time.monotonic()
                stop = kernel.break_in()
                longest = max(longest, time.monotonic() - begin)
                count["break-ins"] += 1
                continue
            if stop["pc"] == target:
                stop = kernel.step()
                count["steps"] += 1
            handle = kernel.set_breakpoint(target)
            kernel.go()
            stop = kernel.wait_for_stop(20)
            kernel.remove_breakpoint(handle)
            count["breakpoints"] += 1
            for _ in range(random.randrange(4)):
                stop = kernel.step()
                count["steps"] += 1
        kernel.go()
    except Lost as why:
        print(f"LOST after {sum(count.values())} stops {count}: {why}")
        return 1
    print(f"{sum(count.values())} stops, none lost: {count}. The longest break-in took {longest * 1000:.0f} ms.")
    return 0


def tell(stop):
    print(time.strftime("%H:%M:%S"), describe(stop), flush=True)


def crash(kernel, seconds):
    kernel.break_in()
    base = kernel.version()["base"]
    context = bytearray(kernel.context())
    stack = (struct.unpack_from("<Q", context, 0x98)[0] - 0x200 & ~15) - 8
    kernel.write(stack, struct.pack("<Q", kernel.stop["pc"]) + bytes(40))
    struct.pack_into("<Q", context, 0x98, stack)
    struct.pack_into("<Q", context, 0xF8, places(kernel, base)("KeBugCheckEx"))
    struct.pack_into("<QQ", context, 0x80, 0xE2, 0)                 # MANUALLY_INITIATED_CRASH and four zeros
    struct.pack_into("<QQ", context, 0xB8, 0, 0)
    kernel.set_context(context)
    kernel.ask(CONTINUE, struct.pack("<IIQQQ", HANDLED, 0, 0, 0, 0), answer=False)
    begin, printed = time.monotonic(), 0
    while time.monotonic() < begin + float(seconds):
        try:
            tell(kernel.wait_for_stop(1, every=True))
            now = kernel.version()["base"] if kernel.stop["code"] else base
            kernel.go()
            if now != base:
                print(f"Windows is back after {time.monotonic() - begin:.0f} s, with its kernel at {now:x}.")
                return 0
        except Lost as why:
            if "closed" in str(why):
                print(f"The port was closed after {time.monotonic() - begin:.0f} s: Windows restarts, and the app starts QEMU anew.")
                return 0
        for text in kernel.text[printed:]:
            print("Windows says:", " | ".join(line.strip() for line in text.splitlines() if line.strip())[:200], flush=True)
        printed = len(kernel.text)
    print("Windows didn't come back.")
    return 1


def stay(kernel):
    kernel.control(RESET, 0)
    printed = 0
    while True:
        try:
            stop = kernel.wait_for_stop(1, every=True)
            tell(stop)
            kernel.go(handled=stop["code"] in (0, BREAKPOINT, STEP))    # anything else belongs to a program, and its own handler has it next
        except Lost as why:
            if "closed" in str(why):
                print("The port was closed.")
                return 0
        for text in kernel.text[printed:]:
            print("Windows says:", text, flush=True)
        printed = len(kernel.text)


if __name__ == "__main__":
    commands = {"check": (check, 0), "endurance": (endurance, 1), "crash": (crash, 1), "stay": (stay, 0)}
    if len(sys.argv) < 3 or sys.argv[2] not in commands or len(sys.argv) != 3 + commands[sys.argv[2]][1]:
        sys.exit(__doc__)
    if sys.argv[2] != "stay" and "KD_RVA" not in os.environ:
        sys.exit("Run where.ps1 in Windows and put the line it prints in front of this command.")
    try:
        sys.exit(commands[sys.argv[2]][0](Kernel(sys.argv[1]), *sys.argv[3:]))
    except KeyboardInterrupt:
        sys.exit("Stopped. If Windows stands still now, connect again.")

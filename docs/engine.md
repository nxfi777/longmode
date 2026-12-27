# How the engine works

An Apple chip can't run x64 code. Longmode turns the code into Arm code piece by piece, when it is about to run for the first time, and keeps the result. That part is not unusual. What is less usual is where the translated code runs: inside a virtual machine of its own, next to a very small kernel that plays the parts of an x64 processor that ordinary code never sees, such as page tables, interrupts and debug registers. Windows' kernel is translated the same way as any program.

The engine is Hybrid Hypervisor. [Sam Henri Gold](https://samhenri.gold) invented it, [Virtual Intel Mac](https://github.com/nfzerox/VirtualIntelMacOnAppleSilicon) published it first, and it came to us through [Virtual Aero Glass](https://github.com/HongyuS/VirtualAeroGlassOnAppleSilicon). [What we changed](#what-longmode-changed) is further down.

## The parts

| Part | Where it runs | What it does |
|---|---|---|
| The app, `Source/VirtualIntelMac` | macOS | What you see and click on, the settings, the clipboard. Starts one QEMU per virtual machine. |
| QEMU, `Source/vendor/qemu` | macOS | Disk, network, sound, graphics, firmware. It also has a slower emulator for everything the engine doesn't take: 16-bit code, code without paging, and the firmware, up to the first instruction of Windows' boot manager. |
| The translator, `HybridHypervisor/Sources/CEngine` | macOS, inside QEMU's process | Reads x64 code and writes Arm code. |
| The monitor, `HybridHypervisor/Monitor` | the virtual machine, at Arm's level EL1 | Page faults, system calls, interrupts, timers, page tables, debug registers. |
| The translated code | the virtual machine, at Arm's level EL0 | Everything Windows and its programs do. |

Windows' kernel runs at EL0 too. A stray store in a driver can't reach the monitor's tables.

Of the processor time that one start of Windows and eight program starts take, 64% goes to translated code, 16% to the monitor and 15% to the translator.

## A piece of code

The translator takes a *block*: x64 instructions from one address on, along the likely way, with several exits. Each x64 register has a fixed Arm register, so nothing has to be loaded or stored between two blocks.

| x64 | Arm |
|---|---|
| `rax` `rcx` `rdx` `rbx` `rsp` `rbp` `rsi` `rdi` | `x0` to `x7` |
| `r8` to `r15` | `x8` to `x15` |
| `xmm0` to `xmm15` | `v0` to `v15` |
| the processor's own state | `x18` points to it |

This loop adds up an array:

| x64 | Arm | |
|---|---|---|
| `add rax, [rcx]` | `ldr x16, [x1]`<br>`add x0, x0, x16` | Arm can't add from memory, so it loads first. |
| `add rcx, 8` | `adds x1, x1, #8`<br>`cfinv` | Sets the carry flag. The engine keeps that flag the way Arm leaves it after a subtraction, so an add has to flip it. |
| `dec rdx` | `sub x2, x2, #1` | `dec` leaves the carry flag alone, so the one from the `add` has to survive. |
| `jne sum` | `cbnz x2, sum` | Tests the counter itself. The flags of the last `dec` follow when the loop ends. |

You can look at any piece of code this way. Only Apple's command line tools are needed, and no virtual machine starts:

```
Source/HybridHypervisor/Tests/show-translation.sh sum.s
```

`sum.s` holds one function in Intel syntax.

## Memory

**Addresses.** An x64 address is used as it is. The monitor builds Arm page tables that say the same as Windows' own, so the chip's own hardware does every lookup. Windows' tables are write-protected. When Windows changes one, the store faults into the monitor, and the monitor changes the Arm side with it.

**Order.** x64 promises other processors a stricter order of loads and stores than Arm does. Apple's chips have a switch for exactly that order, made for Rosetta, and macOS 15 opened it to virtual machines. The engine turns it on, so a load stays one plain load.

**Code that changes.** Every page that translated code came from is watched. When its contents or its place in memory change, all blocks from it are thrown away, on all processors. This is the part where a mistake is hardest to see: old code runs on, and usually nothing happens. We found and closed nine ways in which it could.

**Nothing is saved to disk.** Translated code stays in memory for as long as the virtual machine runs, also while it is paused, and is gone when Windows shuts down. Saving it would win less than it seems. [For the first start of x64dbg, System Informer and WinDbg](measurements.md#what-a-first-start-waits-for), translating took 0.1 to 0.9 seconds, added up over all processors. Waiting for an external drive took 1 to 3.5. And after each restart Windows loads its code at other addresses, so every saved block would have to be found, checked and adjusted before it could run.

## Stopping in the right place

A debugger wants to see x64, never Arm. For every block the engine keeps a list of which Arm instruction belongs to which x64 instruction. After an interrupt or a fault in the middle of a block, the monitor looks the place up, puts the x64 registers and flags together and hands them to Windows. Afterwards the program goes on in the middle of the same block.

**Breakpoints on data** use the chip's own watchpoints. Those report before the access and x64 reports after it, so the engine runs that one instruction by itself and reports at its end. Everything else in the program keeps its full speed.

**Breakpoints on code** end a block just before their address. The block that begins there asks first.

**Single steps** translate one instruction at a time.

This holds for programs, 64-bit and 32-bit. Hardware breakpoints on kernel addresses, breakpoints on ports and single steps in the kernel still go to QEMU's emulator. They stop at the right place, and [a driver of ours checks that](../Source/HybridHypervisor/Tests/windows-driver), but it is slow. `int3` doesn't need any of this and works everywhere.

**Stopping everything.** When a debugger outside wants to stop Windows, or when Windows writes a crash dump, one processor sends all others an interrupt that can't be refused. The engine leaves its translated code at the next place where every register and flag is known, and QEMU's emulator delivers it. [How to stop the kernel from outside](../Source/HybridHypervisor/Tests/windows-debugger)

## What Longmode changed

About 5,400 lines of the engine and 1,600 of QEMU. [`QEMU_CHANGES.md`](../Source/vendor/QEMU_CHANGES.md) goes through QEMU file by file.

- **Debugging.** In the original, one hardware breakpoint sent the whole program to QEMU's emulator, 12 to 680 times slower, and a data breakpoint could end the virtual machine. `Monitor/debug.c` is new.
- **Translating.** Several processors can translate at once. Before, they waited for one lock, and half of the processor time went to translating.
- **Better code.** Fewer flags are kept, runs of `push` and `pop` move the stack pointer once, loops are turned round, text searches run without an inner loop, and kernel code comes in larger blocks.
- **Return points.** A `ret` goes straight into the middle of the block that made the call.
- **Sleep and timers.** An idle processor sleeps inside the virtual machine, and its timers are exact. macOS groups the timers of ordinary threads, which made every timer in Windows up to a quarter late.
- **The disk.** The virtual processor starts a read itself, and finishes it at once if macOS has the data in memory. At a start, what the last start read is fetched in advance.
- **Starting.** The engine takes over at the first instruction of Windows' boot manager instead of at the kernel.
- **Old code.** The nine ways mentioned above.
- **Sleep.** The virtual machine doesn't offer it to Windows, which would never wake up again.
- **Interrupts that can't be refused.** The original forgets one that arrives while a processor is on its way into the engine. Then Windows hangs when a debugger wants to stop it.
- **Sound.** The Mac's microphone is open only while Windows records. Before, it was in use for as long as Windows ran.
- **The processor Windows sees** has no ADX and GFNI. On this chip programs are faster without them.

## Switches

Each change can be turned off for one start. Start the app from Terminal with the switch in front, then start your machine:

```
VAG_DEBUG_REGS=0 build/Longmode.app/Contents/MacOS/Longmode
```

They are for finding out which change causes a problem. If one of them makes a difference for you, please say which one in your report.

| Switch | What it turns off |
|---|---|
| `VAG_DEBUG_REGS=0` | breakpoints and single steps inside the engine |
| `VAG_OUTSIDE=0` | several processors translating at the same time |
| `VAG_FLAG_DEOPT=0` | keeping fewer flags |
| `VAG_STACK_MOVES=0` | one stack update for a run of `push` or `pop` |
| `VAG_STRING_LOOK=0` | text searches without an inner loop |
| `VAG_TURN_LOOPS=0` | loops turned round |
| `VAG_BYTE_BITS=0` | byte masks from a constant |
| `VAG_FWD_KERNEL=0` | larger blocks in the kernel |
| `VAG_RET_POINTS=0` | return points |
| `VAG_RESUME=0` | going on in the middle of a block after an interrupt |
| `VAG_PT_FILL_FREE=0`, `VAG_PT_AGE_KEEP=0`, `VAG_PT_STORE_FILL=0` | three shortcuts when Windows changes a page table |
| `VAG_MON_FAST=N` | seven shortcuts in the monitor, one bit for each (127 is all of them, 0 is none) |
| `VAG_WAKE=0` | sleeping, waking and timers inside the virtual machine |
| `VAG_GUEST_IDLE=0` | the idle state Windows uses on Microsoft's own hypervisor |
| `VAG_TIMER_WAIT=0` | exact timers in QEMU's main loop |
| `VAG_EARLY=0` | taking over at the boot manager |
| `VAG_BOOT_ZERO=0` | telling Windows' loader which memory is still zero |
| `VAG_BOOT_READS=0` | reading in advance at a start. The list of what the last start read is kept with the machine. |
| `VAG_READ_CACHED=0` | finishing a read at once when macOS has the data in memory |
| `VAG_NVME_DIRECT=0` | starting disk requests on the virtual processor's own thread |
| `VAG_NVME_REST=0` | the short pauses for a processor that keeps getting its answers at once (another number: microseconds between two pauses, normally 3000) |
| `VAG_SATA_PORTS=all` | leaving out SATA ports that have nothing attached |
| `VAG_SLEEP=1` | a virtual machine without sleep, because Windows [doesn't wake up again](known-issues.md#you-may-notice-these) |
| `QEMU_AUDIO_SILENCE_SUSPEND=0` | closing sound devices that nobody uses |

One more switch is there for work on drivers. `VAG_COM1` connects Windows' first serial port to a socket instead of the log file, for [a kernel debugger](../Source/HybridHypervisor/Tests/windows-debugger). It takes what QEMU's `-serial` takes, for example `VAG_COM1=unix:/tmp/kd,server=on,wait=off`.

The names begin with `VAG` because they grew inside Virtual Aero Glass. They stay that way so that both projects can compare results.

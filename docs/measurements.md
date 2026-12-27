# Measurements

"Before" is Virtual Aero Glass at commit `5870e15`. Its engine and its QEMU are the same files as in v3.0.0-beta.1, which Longmode is built on. "Longmode" is our engine of 27 December 2026, the one in this repository. Both ran in the same app, with the same Windows, taking turns.

The Mac: M4 Pro with 12 cores, 24 GB, macOS 26, on mains power. The virtual machine: Windows 11 Pro 26H2 for x64 (build 26300.9457), 8 virtual processors, 4 GB, its disk image on an external USB SSD.

These are one Mac and one Windows. If yours behaves differently, please [tell us](https://github.com/nxfi777/longmode/issues).

## Starting Windows and opening debuggers

Four runs per engine. Each value is a median, with the lowest and highest run in brackets. macOS' file cache was emptied before every start.

| | Before | Longmode | Longmode ÷ before |
|---|---|---|---|
| From power-on to the Start menu | 30.3 s (29.0 to 33.5) | 12.6 s (12.4 to 13.6) | 0.42 |
| x64dbg, first start | 3.2 s (3.2 to 3.7) | 2.7 s (2.3 to 3.0) | 0.83 |
| x64dbg, opened again | 1.0 s (0.8 to 1.3) | 0.7 s (0.6 to 1.0) | 0.67 |
| WinDbg, first start | 6.6 s (6.2 to 8.9) | 5.2 s (4.8 to 5.7) | 0.79 |
| WinDbg, opened again | 3.9 s (3.0 to 5.0) | 2.4 s (2.2 to 3.2) | 0.60 |
| Processor time for all of it: the start and eight program starts | 306 s (300 to 311) | 185 s (165 to 199) | 0.60 |

A start counts from the moment QEMU runs until Windows creates the Start menu's process. A program start counts until its window can be used.

The engine can also be told to keep less translated code and so use less of the Mac's memory. There the original has to throw its translations away and begin again, so the difference is larger: 33.0 s before and 12.2 s with Longmode until the Start menu.

### What a first start waits for

With Longmode's engine, on an external USB SSD. For the second column the program's files were read into memory before its first start, so what is left has nothing to do with the drive. The last column is what the engine's own counters say about the first start.

| | First start, from the drive | First start, files already in memory | Opened again | Translating new code |
|---|---|---|---|---|
| x64dbg | 2.3 s (1.9 and 2.7) | 1.3 s (1.1 to 1.5) | 0.8 s (0.6 to 1.3) | 0.26 s |
| System Informer | 4.3 s (3.3 and 5.2) | 0.8 s (0.5 to 1.3) | 0.2 s (0.1 to 0.2) | 0.13 s |
| WinDbg | 5.4 s (4.3 and 6.5) | 3.5 s (2.7 to 4.3) | 2.4 s (1.9 to 3.0) | 0.94 s |
| Edge | 1.0 s (0.5 and 1.5) | 0.9 s (0.5 to 1.6) | 0.4 s (0.3 to 0.4) | 0.49 s |

Means of two, three, three and two runs. The Mac had other work at the time, so the values are rough. Translating is added up over all processors and up to about four seconds longer than the start itself, so on the clock it is less. It is the most that translations saved on disk could win.

## Debugging

"Before" is not the original here. It is an early build of ours that still had the original's way of handling breakpoints, because the original itself could end the virtual machine in this test.

| | Before | Longmode |
|---|---|---|
| Speed of a loop with a hardware breakpoint set, compared with no breakpoint | 0.1 to 8% | 100% |
| One single step | 286 µs | 35 µs |
| Hitting a hardware breakpoint | 450 µs | 40 µs |
| Hitting a watchpoint (write) | 475 µs | 39 µs |
| Hitting `int3` | 499 µs | 137 µs |

Every stop wakes the debugger and then the program again, so these times move with whatever else the Mac is doing. Single steps came out between 26 and 40 µs, hits between 26 and 66 µs.

Do they stop where they should? In x64dbg and in WinDbg's engine, driven by their own command files, 50 of 50 breakpoints and 50 of 50 watchpoints were right, and so were the hardware breakpoints and the steps. A test program of our own checks 29 more cases, for example two watchpoints hit at once, and passes them all.

### In the kernel

Here QEMU's emulator does the work, in Longmode as in the original, and that is much slower. We measured it with [a driver of our own](../Source/HybridHypervisor/Tests/windows-driver), which handles its stops itself. No debugger has to wake up, so don't compare these times with the ones above.

| | Longmode |
|---|---|
| One single step | 0.2 ms |
| Hitting a hardware breakpoint | 10 µs |
| Hitting a watchpoint (write) | 41 to 45 µs |
| Speed of other kernel code while a hardware breakpoint is set | less than 1% |
| Speed of other kernel code while a watchpoint is set | 38% |

All 25 checks of that driver were right, each time we ran them.

### From outside

[A small debugger of our own](../Source/HybridHypervisor/Tests/windows-debugger) stops Windows through its first serial port, with the protocol that WinDbg speaks. Windows had four processors here.

| | Longmode |
|---|---|
| Stopping Windows | 12 to 29 ms, mostly about 20 |
| One single step, with the messages there and back | 11 to 21 ms |
| Breakpoints, hardware breakpoints and watchpoints, 20 of each | all in the right place |
| 500 single steps, each compared with the instruction it ran | all right |
| Stopping again and again for a minute | 445 stops, none lost |
| Crashing Windows, as WinDbg's `.crash` does | the dump is saved, and Windows answers again 44 seconds after the restart |

## Programs that only compute

Here the original was good already, and there was little to gain.

| | Before | Longmode | Longmode ÷ before |
|---|---|---|---|
| CoreMark, one thread | 56,011 | 56,828 | 1.01 |
| CoreMark, eight threads | 403,509 | 389,416 | 0.97 |
| 7-Zip, one thread | 7,563 | 7,718 | 1.02 |
| 7-Zip, eight threads | 66,306 | 69,346 | 1.05 |
| Stockfish, one thread | 951,617 | 951,172 | 1.00 |
| Stockfish, eight threads | 7,462,562 | 7,393,082 | 0.99 |
| Cinebench R23, eight threads | 8,067 | 7,860 | 0.97 |

These are the programs' own scores, higher is better, four values per engine. They depend on what else the Mac is doing, and the two engines can't be told apart by them. The page's "100%" stands for this table: its geometric mean is 1.00.

Against Rosetta, Apple's own translator, in processor cycles for the same x64 program: 0.94 for 13 small programs together, and 1.03 to 1.13 for programs of 59 to 902 KB made of random functions. Lower is better, 1.00 is Rosetta.

## Windows with nothing to do

Four minutes after a start, 60 windows of five seconds. The load of the whole QEMU process on one processor core:

| | Before | Longmode |
|---|---|---|
| Median, calm Mac | 6% | 3% |
| Median, busy Mac | 16% | 6% |

The calm Mac's Longmode value comes from an earlier build of ours. The final one was measured on the busy Mac only, and used the same share of the original's cycles there: 46% against 45%.

## Reading from the disk

4 KB reads of data that macOS already has in memory:

| Reads under way at once | Before, reads a second | Longmode |
|---|---|---|
| 1 | 21,565 | 57,246 |
| 8 | 24,128 | 76,823 |
| 32 | 22,906 | 65,308 |

This is the better of two rounds. When the data has to come from the drive, the drive decides.

## Small operations in Windows

Nanoseconds, the mean of three runs.

| | Before | Longmode | Longmode ÷ before |
|---|---|---|---|
| A system call | 282 | 223 | 0.79 |
| Setting and clearing an event | 318 | 253 | 0.80 |
| First touch of a fresh page | 1,432 | 1,104 | 0.77 |
| Changing a page's protection | 2,388 | 2,150 | 0.90 |
| Mapping and unmapping a file | 52,435 | 42,812 | 0.82 |
| Opening a file | 9,938 | 9,462 | 0.95 |
| A thread switch on one processor | 828 | 749 | 0.90 |
| Waking a thread on another processor | 6,536 | 3,619 | 0.55 |
| Starting and ending a thread | 142,667 | 121,127 | 0.85 |
| Running new code | 2,883 | 2,606 | 0.90 |
| Running changed code | 6,063 | 4,508 | 0.74 |
| A system call, all processors at once | 592 | 619 | 1.05 |
| First touch, all processors at once | 4,941 | 5,094 | 1.03 |
| Changing protection, all processors at once | 25,452 | 28,487 | 1.12 |

The last row scatters from 17,000 to 37,000 with both engines.

Some operations are a little slower than in the original when nothing else happens. Going into the monitor costs 4 to 5 ns more, and the first write to a clean page takes 236 ns instead of 221.

## Where the processor time goes now

One start of Windows and eight program starts, one run, with the engine's own counters on. They count the time of the eight virtual processors, without waiting for work: 175 seconds, and 435 before. This isn't the processor time of the first table, because time spent waiting for a lock counts here.

| | Share |
|---|---|
| Translated code: Windows and its programs | 64% |
| The monitor: page tables, system calls, interrupts, faults | 16% |
| Translating new code | 15% |
| Everything else that leaves the virtual machine | 5% |

## Network

We changed nothing here, so there is no comparison. This is only a check that it works, with a server on the same Mac. Windows had four processors.

| | |
|---|---|
| From the Mac to Windows, 512 MB, three times | 641 to 734 MB/s |
| From Windows to the Mac, 256 MB, three times | 176 to 271 MB/s |
| 200 MB of random data, received four times at once and sent back | all eight checksums right |

Windows gets its address by itself and reaches the internet through the Mac's own connection.

## What hasn't been measured

- 3D graphics, sound quality and USB.
- Windows versions other than 11 for x64.
- Parallels, UTM and a real x64 PC. We don't claim to be faster than any of them.
- Macs other than the one above.

The Mac was never empty: other programs stayed open. A run only counted when the Mac's load was 6.5 or less at its start, by the same rule for both engines. Times on the clock move with that load. Processor time and cycles hardly do, so trust those first.

Results of translated instructions were compared with Rosetta, with QEMU's emulator and with fixed values from the tests, not with a real x64 processor.

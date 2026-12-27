# What Longmode changes in QEMU

QEMU is free software under the GNU General Public License, version 2 or later. Its licence texts are in [`qemu/COPYING`](qemu/COPYING), [`qemu/COPYING.LIB`](qemu/COPYING.LIB) and [`qemu/LICENSE`](qemu/LICENSE), and they apply to everything below.

**Never send any of this to the QEMU project.** It was written with AI, and [QEMU doesn't take large changes made that way](https://www.qemu.org/docs/master/devel/llm-usage.html). Please don't report bugs of this version there either. Report them to Longmode.

`qemu/` starts from QEMU's own source at the commit named in [`QEMU_UPSTREAM`](QEMU_UPSTREAM). Virtual Aero Glass and the projects before it changed that source; their versions are in the import on the branch `upstream`. In December 2026 Longmode changed these 24 files. Each one says so in its first line. `git log -p -- Source/vendor/qemu` shows every line.

| File in `qemu/` | Change |
|---|---|
| `target/i386/tcg/system/hvdbt.c` | The engine takes over at the first instruction of Windows' boot manager instead of at the kernel. Debug registers and the trap flag of programs go to the engine. Old flag bits no longer survive when QEMU takes the processor back. A non-maskable interrupt that arrives while a processor enters the engine is no longer forgotten. |
| `target/i386/tcg/system/misc_helper.c` | Hyper-V's guest idle register, and the call with which Windows' loader asks which memory is still zero. |
| `target/i386/cpu.c`, `target/i386/cpu.h`, `target/i386/kvm/hyperv-proto.h`, `include/hw/hyperv/hyperv-proto.h` | Offers both to Windows. `VAG_CPU_HIDE` hides processor features. |
| `target/i386/tcg/bpt_helper.c`, `target/i386/tcg/system/bpt_helper.c`, `accel/tcg/watchpoint.c` | A data breakpoint reports every register it meets, as a trap after the instruction, together with a single step. |
| `target/i386/tcg/seg_helper.c`, `target/i386/tcg/system/seg_helper.c`, `target/i386/tcg/helper-tcg.h` | Hardware interrupts push the resume flag as it is. |
| `accel/tcg/cpu-exec.c` | Flags survive a fault or a watchpoint in QEMU's one-at-a-time step. |
| `hw/nvme/ctrl.c`, `hw/nvme/nvme.h` | The guest's processor starts disk requests itself, and finishes them at once when the data is already in memory. |
| `block/block-backend.c`, `include/system/block-backend-io.h` | The part of the block layer this needs. |
| `block/file-posix.c`, `include/block/raw-aio.h` | Finds out whether macOS has the data in memory. Reads in advance what the last start of Windows read. |
| `hw/ide/ahci.c` | Offers only the SATA ports that have a drive. |
| `audio/sdlaudio.c` | Sound devices nobody uses are closed, without holding QEMU's global lock. The Mac's microphone is open only while Windows records. |
| `util/qemu-timer.c` | Exact timers in the main loop on macOS. |
| `util/qemu-thread-posix.c` | The disk threads run in macOS' normal class instead of the slow one. |
| `system/vl.c` | Starts the reading in advance. |

[`docs/engine.md`](../../docs/engine.md) lists the environment variables that switch these changes off one by one.

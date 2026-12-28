<h1>
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="brand/wordmark-on-dark.svg">
    <img src="brand/wordmark-on-light.svg" alt="Longmode" width="430">
  </picture>
</h1>

**x64 Windows, down to the kernel.**

Longmode is a virtual machine for Macs with Apple silicon. It runs the Intel and AMD edition of Windows 11 by turning x64 code into Arm code. The kernel, the drivers and the programs are all x64, so WinDbg and x64dbg have a whole x64 system in front of them.

It is a young project: [Virtual Aero Glass](https://github.com/HongyuS/VirtualAeroGlassOnAppleSilicon) with a reworked engine. You build it yourself. There is no ready-made download.

## Is it for you?

**Yes**, if you debug x64 programs or drivers and the computer in front of you is a Mac.

**No**, if you only want to use x64 programs. Choose Windows on Arm for that, for example in Parallels Desktop. Microsoft supports it, and it has an emulator for them. The emulator is for programs only: ["Any kernel mode components must be compiled as Arm64"](https://learn.microsoft.com/en-us/windows/arm/apps-on-arm-x86-emulation), says Microsoft, and x64dbg [starts there with a warning](https://github.com/x64dbg/x64dbg/blob/e77968e1d34efdda59ca50260a4d1dcfdfbca5fa/src/gui/Src/Gui/MainWindow.cpp#L1067) that the system isn't supported.

**No**, if it is about games with kernel anti-cheat. They refuse virtual machines, and we won't help anyone around that.

## What works

We tested this with Windows 11 Pro 26H2 for x64, on an M4 Pro with macOS 26:

- Windows itself, from power-on to the Start menu in 12.6 seconds
- x64dbg and WinDbg on 64-bit programs, with breakpoints, watchpoints and single steps
- WinDbg on the running Windows kernel ("Attach to kernel", "Local")
- stopping the kernel from outside, over a serial port, with breakpoints, watchpoints and single steps. We tested it with [a small debugger of our own](Source/HybridHypervisor/Tests/windows-debugger), not yet with WinDbg on a second computer.
- Windows' own x64 drivers, and drivers with a test signature. [One of ours](Source/HybridHypervisor/Tests/windows-driver) tests the kernel from the inside.
- programs that compute: 7-Zip, Stockfish, CoreMark, Cinebench
- the network, through the Mac's own connection

The rest comes from Virtual Aero Glass, and we haven't tested it: setting up Windows in the app's own window (we did it with scripts), other versions of Windows, accelerated 3D graphics, USB and shared folders.

## What doesn't

- **Sleep.** Windows wouldn't wake up again, so Longmode doesn't offer it any. Shut Windows down when you're done.
- **WinDbg's window can lag behind.** The last lines stay invisible until it draws itself again. [One command in Windows cures it.](docs/known-issues.md#you-may-notice-these)
- **Secure Boot, unless you sign the drivers yourself.** The graphics driver isn't signed by Microsoft, so Windows runs in test mode with Secure Boot off. [A new Windows can trust your own signature](docs/secure-boot.md) and leave test mode, but the kernel debugger needs Secure Boot off again.
- **Hardware breakpoints slow the kernel.** They stop where they should. But while one is set in the kernel, kernel code runs at less than 1% of its speed. `int3`, the kind that WinDbg's `bp` sets, doesn't slow anything.
- **Hyper-V and Memory integrity.** They need a processor that can run virtual machines itself. Windows doesn't see one here.
- **Safety.** Nobody has reviewed the engine for security. Don't run malware in it.

[All 19 known faults](docs/known-issues.md), with what each can do to you.

## Speed

Virtual Aero Glass was fast at computing already. Starting Windows, opening tools and stepping through code were slow, so that is what we worked on.

| | Before | Longmode |
|---|---|---|
| A hardware breakpoint in a program | 450 µs | 40 µs |
| A single step in a program | 286 µs | 35 µs |
| From power-on until the Start menu runs | 30.3 s | 12.6 s |
| Opening WinDbg again | 3.9 s | 2.4 s |
| Computing, seven benchmarks | 100% | 100% |

"Before" is Virtual Aero Glass. For breakpoints and steps it is an early build of ours with the original's breakpoint code, because the original could crash in that test. The Start menu counts from the moment Windows starts its process. [How this was measured, and everything else we measured](docs/measurements.md)

## Build it

You need macOS 26, [Xcode](https://apps.apple.com/app/xcode/id497799835) 26 or later, [Homebrew](https://brew.sh), and [Windows 11 for x64](https://www.microsoft.com/software-download/windows11) with a licence of your own. Nobody has tried macOS 27 yet.

```
brew install glib libusb ninja pixman sdl2-compat
git clone https://github.com/nxfi777/longmode
cd longmode
scripts/build.sh
open build/Longmode.app
```

The script installs nothing and never asks for a password. It builds the engine, QEMU and the app. The graphics libraries, the firmware, the virtual TPM and the Windows drivers come ready-made from Virtual Aero Glass, and it compares their checksums. [Every step, what to do when one fails, and the first start](docs/BUILDING.md)

## How it works

Every x64 processor starts as if it were an Intel 8086 from 1978. The way out leads through protected mode. There the system sets a bit in a register called EFER and turns on paging, and the processor answers by setting another. AMD named that state long mode. Apple's chips have no such switch, so Longmode gives them one: it turns x64 code into Arm code as it runs, inside a virtual machine of its own, and keeps the rest of the processor in step with it.

[How the engine works, what we changed, and a switch for every change](docs/engine.md)

## Where it comes from

Three projects came before this one, each built on the last. Almost all of the code here is theirs and QEMU's.

- **Hybrid Hypervisor**, the engine, was invented by [Sam Henri Gold](https://samhenri.gold).
- **[Virtual Intel Mac](https://github.com/nfzerox/VirtualIntelMacOnAppleSilicon)** by nfzerox is the app around it, for the Intel versions of macOS.
- **[Virtual Aero Glass](https://github.com/HongyuS/VirtualAeroGlassOnAppleSilicon)** by HongyuS adapted that app to run Windows, with accelerated graphics. It names [AotianNeo](https://github.com/AotianNeo/VirtualIntelMacOnAppleSilicon) as the source of many ideas in the engine.

Longmode adds about 7,000 lines, not counting its tests. They were written with AI. We compared what they compute with Rosetta and with QEMU's emulator, not yet with a real x64 processor.

[QEMU](https://www.qemu.org) does the disk, the network, the sound and the other devices. Its own emulator takes the processor's first steps, up to Windows' boot manager, and hardware breakpoints in the kernel. QEMU [doesn't take large changes written with AI](https://www.qemu.org/docs/master/devel/llm-usage.html), so please don't send ours there.

## Taking part

Reports are the best help, above all from other Macs and other versions of Windows. [How to report, how to test a change, and what to know before you send one](CONTRIBUTING.md)

## Licence

MIT for the app and the engine. QEMU, with our changes to it, is under the GPL, version 2 or later. Other parts have licences of their own: [who made what, under which licence](THIRD_PARTY_NOTICES.md).

Longmode has no connection with Microsoft, Apple, AMD, Intel, QEMU or the authors of the projects it builds on. Windows is a trademark of Microsoft.

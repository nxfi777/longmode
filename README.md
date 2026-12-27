<h1>
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="brand/wordmark-on-dark.svg">
    <img src="brand/wordmark-on-light.svg" alt="Longmode" width="430">
  </picture>
</h1>

**x64 Windows, down to the kernel.**

Longmode runs the Intel and AMD edition of Windows 11 on a Mac with Apple silicon. The kernel, the drivers and the programs are all x64, so WinDbg and x64dbg have a whole x64 system in front of them.

It is a young project: [Virtual Aero Glass](https://github.com/HongyuS/VirtualAeroGlassOnAppleSilicon) with a reworked engine. You build it yourself. There is no ready-made download.

## Is it for you?

**Yes**, if you debug x64 programs or drivers and the computer in front of you is a Mac.

**No**, if you want to use x64 programs. Take Windows on Arm for that, for example in Parallels Desktop. Microsoft supports it, and it has an emulator for them. The emulator is for programs only: ["Any kernel mode components must be compiled as Arm64"](https://learn.microsoft.com/en-us/windows/arm/apps-on-arm-x86-emulation), says Microsoft, and x64dbg [starts there with a warning](https://github.com/x64dbg/x64dbg/blob/e77968e1d34efdda59ca50260a4d1dcfdfbca5fa/src/gui/Src/Gui/MainWindow.cpp#L1067) that the system isn't supported.

**No**, if it is about games with kernel anti-cheat. They refuse virtual machines, and we won't help anyone around that.

## What works

We tested this with Windows 11 Pro 26H2 for x64, on an M4 Pro with macOS 26:

- Windows itself, from power-on to the Start menu in 12.6 seconds
- x64dbg and WinDbg on 64-bit programs, with breakpoints, watchpoints and single steps
- WinDbg on the running Windows kernel ("Attach to kernel", "Local")
- Windows' own x64 drivers, and drivers with a test signature. [One of ours](Source/HybridHypervisor/Tests/windows-driver) tests the kernel from the inside.
- programs that compute: 7-Zip, Stockfish, CoreMark, Cinebench

The rest comes from Virtual Aero Glass, and we haven't tested it: other versions of Windows, accelerated 3D graphics, networking, USB and shared folders.

## What doesn't

- **Sleep.** Windows doesn't come back from it, so turn it off in Windows.
- **WinDbg's window can lag behind.** The last lines stay invisible until it draws itself again. [One command in Windows cures it.](docs/known-issues.md#you-may-notice-these)
- **Secure Boot.** The graphics driver isn't signed by Microsoft. Windows runs in test mode, with Secure Boot off.
- **Fast breakpoints in the kernel.** They stop where they should. But while a hardware breakpoint is set there, kernel code runs at less than 1% of its speed.
- **Stopping the kernel from a second computer**, over the network or a serial port. Nobody has tried it yet.
- **Safety.** Nobody has reviewed the engine for security. Don't run malware in it.

[All 18 known faults](docs/known-issues.md), with what each can do to you.

## Speed

Virtual Aero Glass was fast at computing already. Starting Windows, opening tools and stepping through code were slow, so that is what we worked on.

| | Before | Longmode |
|---|---|---|
| Hitting a hardware breakpoint | 450 µs | 40 µs |
| A single step | 286 µs | 35 µs |
| From power-on to the Start menu | 30.3 s | 12.6 s |
| Load on one core while Windows idles | 6% | 3% |
| Opening WinDbg again | 3.9 s | 2.4 s |
| Computing, seven benchmarks | 100% | 100% |

[How this was measured, and everything else we measured](docs/measurements.md)

## Build it

You need macOS 26, [Xcode](https://apps.apple.com/app/xcode/id497799835) 26 or later, [Homebrew](https://brew.sh), and [Windows 11 for x64](https://www.microsoft.com/software-download/windows11) with a licence of your own.

```
brew install glib libusb ninja pixman sdl2-compat
git clone https://github.com/nxfi777/longmode
cd longmode
scripts/build.sh
open build/Longmode.app
```

The script installs nothing and never asks for a password. It downloads the parts that aren't ours to publish and compares their checksums. [Every step, what to do when one fails, and the first start](docs/BUILDING.md)

## How it works

Every x64 processor starts as if it were an Intel 8086 from 1978. To get out of there, the system sets a bit in a register called EFER and turns on paging, and the processor answers by setting another. AMD named that state long mode. Apple's chips have no such switch, so Longmode gives them one: it turns x64 code into Arm code as it runs, inside a virtual machine of its own, and keeps the rest of the processor in step with it.

[How the engine works, what we changed, and a switch for every change](docs/engine.md)

## Where it comes from

Three projects came before this one, each built on the last. Almost all of the code here is theirs and QEMU's.

- **Hybrid Hypervisor**, the engine, was invented by [Sam Henri Gold](https://samhenri.gold).
- **[Virtual Intel Mac](https://github.com/nfzerox/VirtualIntelMacOnAppleSilicon)** by nfzerox is the app around it, for the Intel versions of macOS.
- **[Virtual Aero Glass](https://github.com/HongyuS/VirtualAeroGlassOnAppleSilicon)** by HongyuS made that run Windows, with accelerated graphics. It names [AotianNeo](https://github.com/AotianNeo/VirtualIntelMacOnAppleSilicon) as the source of many ideas in the engine.

Longmode adds about 7,000 lines. They were written with AI and tested against the original.

[QEMU](https://www.qemu.org) does the disk, the network, the sound and everything else a computer has besides its processor. It [doesn't take large changes written with AI](https://www.qemu.org/docs/master/devel/llm-usage.html), so please don't send ours there.

## Taking part

Reports are the best help, above all from other Macs and other versions of Windows. [How to report, how to test a change, and what to know before you send one](CONTRIBUTING.md)

## Licence

MIT for the app and the engine. QEMU, with our changes to it, is under the GPL, version 2 or later. Other parts have licences of their own: [who made what, under which licence](THIRD_PARTY_NOTICES.md).

Longmode has no connection with Microsoft, Apple, AMD, Intel, QEMU or the authors of the projects it builds on. Windows is a trademark of Microsoft.

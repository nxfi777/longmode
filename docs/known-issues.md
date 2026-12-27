# Known issues

What we know to be wrong, in the order in which you are likely to notice it. All of it was there before Longmode, unless it says otherwise. If you meet something that isn't here, please [report it](https://github.com/nxfi777/longmode/issues).

## You may notice these

**Windows doesn't come back from its own sleep.** The picture stays frozen after waking and the session is lost: in 9 of 9 tries we looked at, 5 with the original engine and 4 with ours. The fault is in the graphics driver inside Windows (`viogpu3d`). It stops its screen clock when Windows falls asleep and never starts it again. On battery Windows falls asleep by itself after 10 idle minutes. Until the driver is repaired, turn sleep off: Settings, System, Power, "Never".

**The window of WinDbg can lag behind.** The last few lines stay invisible, or the prompt still says `*BUSY*`, until something makes the window draw itself again. It can happen to every program that Windows draws with WPF. In our test it happened in every round, with the original engine too, and never without the graphics card, so the fault is in the accelerated graphics. Until it is found, let these programs draw without it. [Microsoft has a switch](https://learn.microsoft.com/en-us/dotnet/desktop/wpf/graphics-multimedia/graphics-rendering-registry-settings) for that. Type this in a console in Windows and start WinDbg again:

```
reg add HKCU\SOFTWARE\Microsoft\Avalon.Graphics /v DisableHWAcceleration /t REG_DWORD /d 1 /f
```

**Secure Boot has to be off, and Windows runs in test mode.** The graphics driver isn't signed by Microsoft.

**A breakpoint in the kernel makes the kernel slow.** Breakpoints, watchpoints and single steps of 64-bit programs run inside the engine at full speed. In the kernel they stop at the right place too, but QEMU's emulator takes over, as in the original. While a hardware breakpoint is set on a kernel address, kernel code on that processor runs at less than 1% of its speed. With a watchpoint it is 38%. A single step takes about 0.2 ms. ([The test](../Source/HybridHypervisor/Tests/windows-driver))

**Nobody has tried to stop the kernel from a second computer.** WinDbg reads the running kernel from inside the same Windows. Breaking into it over the network or a serial port should work, because the parts for it are there, but we don't know.

**Disk reads stop for a moment while Windows writes a lot.** Windows asks the drive to empty its cache and sends no reads until that is done. An external USB drive needed 40 to 190 ms for it, about every two seconds. The Mac's internal drive takes 0.3 ms.

**Graphics commands hold up everything else** for 9 to 69 ms at a time while the desktop appears, about ten times in a start. The first sound after ten quiet seconds does the same for 20 to 40 ms. Both hold a lock that all of QEMU shares.

**A sound that begins out of silence has a gap** of about 53 ms after its first 46 ms. Recordings of a second or so have now and then a gap of a few milliseconds. We haven't looked for the cause of either.

## A debugger can show these

**Some arithmetic flags are old.** The engine doesn't keep flags that no instruction reads. When a program stops at a data breakpoint, about 1 in 100 stops shows such a flag with its earlier value. The engine has a mode that keeps them all, but it is slower and the app doesn't offer it yet.

**CR2 is 8 bytes too low** when a page fault hits two pushes that the engine has merged into one store. The page is the right one.

**The resume flag isn't set** in what ordinary faults put on the stack.

## You will probably never meet these

- **After a power cut a write could be missing that Windows was told is safe.** QEMU's emulated drive ignores the "forced" mark of a single write. The next flush covers it. 82 of 6,161 writes in one session had the mark.
- **After a flush for all processors, another one still finishes the translated block it is in**, a few dozen instructions.
- **A processor that changes the very next instruction it will run** may run the old one, if another processor's store has just ended the same block. It needs a system that changes code without telling the other processors. Windows tells them.
- **Locked instructions across a 16-byte line aren't atomic towards other processors** when QEMU's emulator runs them.
- **A fault in the middle of an overlapping copy** of known length starts the copy over.
- **A change to the line of the old interrupt chip** (LINT0) takes effect at the processor's next stop. Windows doesn't use that chip once it runs.
- **`info virtio-status` in QEMU's monitor ends the virtual machine.** Neither Windows nor the app sends that command.
- **The engine's switch for experiments with the size of its code store** (`LC_HVDBT_CC_MB`) accepts more than 250, although one part of the store has no room for more. The app never sets it.

## It is not a wall

Nobody has reviewed the engine for security, and it is written in C. Don't run malware in it and don't treat it as a barrier between Windows and your Mac. If you find a way out of the virtual machine, please report it privately: on GitHub under "Security", "Report a vulnerability".

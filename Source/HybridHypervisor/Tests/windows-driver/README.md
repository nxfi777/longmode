# A driver for the Windows kernel

A small x64 driver that does what drivers and kernel debuggers need, and checks each result: ring 0 and the register EFER on every processor, deferred calls, `int3`, 2,002 single steps, a hardware breakpoint hit 1,000 times, a watchpoint hit 500 times, a wild pointer, and code that it rewrites 20,000 times. It also measures how long a stop takes.

It is a test for Longmode, and a starting point if you want to load a driver of your own: `build.sh` makes it on the Mac, `test.ps1` signs and loads it in Windows.

```
Source/HybridHypervisor/Tests/windows-driver/build.sh LLVM_MINGW
```

Use a Windows you can throw away. The script makes Windows trust a certificate that it creates, and a driver with a mistake in it stops Windows.

**The result on 27 December 2026**, Windows 11 Pro 26H2, M4 Pro: all 25 lines right, three times in a row. A stop at a hardware breakpoint took about 10 µs, at a watchpoint 41 µs, at a single step 200 µs. While a hardware breakpoint was set, other code in the kernel ran at less than 1% of its speed, and with a watchpoint at 38%. No debugger has to be woken here, so these times can't be compared with [the table for programs](../../../../docs/measurements.md#debugging).

**The kernel debugger** works on the same Windows. In an administrator's console, then restart:

```
bcdedit /debug on
bcdedit /dbgsettings local
```

After that `kd -kl`, or in WinDbg "Attach to kernel" and "Local", reads the running kernel. `rdmsr c0000080` shows the register this project is named after.

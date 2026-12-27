# A debugger outside Windows

To step through a driver from its first line, the debugger has to be on another computer and stop all of Windows from there. `kd.py` is a very small debugger of that kind. It speaks the protocol that WinDbg speaks over a serial port, and checks that Longmode stops where it should.

## Connect it

In Windows, in an administrator's console:

```
bcdedit /debug on
bcdedit /dbgsettings serial debugport:1 baudrate:115200
```

Copy `where.ps1` into Windows as well and run it. It prints one line that starts with `KD_RVA=`. The line says where your version of the kernel has the three things that `kd.py` looks for, so it changes with Windows' updates.

```
powershell -ExecutionPolicy Bypass -File where.ps1
```

Shut Windows down and quit the app. Then start the app from Terminal, with the first serial port on a socket:

```
VAG_COM1=unix:/tmp/kd,server=on,wait=off build/Longmode.app/Contents/MacOS/Longmode
```

Start your machine and wait for the desktop. That takes about a minute longer than usual, because Windows looks for its debugger first. Now it can be stopped from outside. Put the line from `where.ps1` in front of the command:

```
build/prefix/python/bin/pip install capstone
KD_RVA=… build/prefix/python/bin/python Source/HybridHypervisor/Tests/windows-debugger/kd.py /tmp/kd check
```

| | |
|---|---|
| `check` | registers, memory, breakpoints, watchpoints and single steps |
| `endurance 60` | stops Windows and lets it go on, for 60 seconds, as often as it can |
| `crash 180` | crashes Windows as WinDbg's `.crash` does, and waits until it is back |
| `stay` | stays connected and lets Windows go on whenever it stops |

**After a debugger has been there, Windows waits for one.** It stops at the next driver that loads, for example, and stands still until somebody answers. Leave `kd.py /tmp/kd stay` running, or restart Windows. `bcdedit /debug off` ends it for good, from the next start on.

When Windows restarts, the app starts QEMU anew. The connection ends there and has to be made again.

## What came out

On 27 December 2026, with Windows 11 Pro 26H2, four processors, and `Longmode.app` on an M4 Pro:

- `check`: 13 checks, none wrong. Stopping Windows took about 20 ms, a single step 11 to 21 ms.
- `endurance 60`: 445 stops, none lost.
- `crash`: Windows saved its state, restarted by itself and answered again 44 seconds later. The dump and the entry in the event log were there, with code `0xE2`, a crash started by hand.

When a hardware breakpoint stops Windows, the register DR6 should name it. In about 12 of 100 stops it doesn't, although Windows stopped in the right place. We followed 600 of these stops through the engine. The mark was always set, but Windows had moved the thread to another processor before it reported the stop, or had cleared the register after another processor's stop. So `check` counts these cases, but doesn't call them wrong.

## With WinDbg

We haven't tried that yet. WinDbg needs a computer of its own, and that computer's serial port has to end at the same socket. `VAG_COM1` takes everything that [QEMU's `-serial`](https://www.qemu.org/docs/master/system/invocation.html#hxtool-9) takes, so it can also be a TCP port. If you get it to work, please tell us how.

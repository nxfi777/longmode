# Taking part

## Report a fault

First look through the [18 known faults](docs/known-issues.md). If yours isn't there, open an issue and tell us:

- what you did, what you expected, and what happened instead
- the Mac: chip, memory, version of macOS
- the Windows: edition and version. `winver` shows it
- the program it happened in, with its version, if there is one
- whether it also happens in [Virtual Aero Glass](https://github.com/HongyuS/VirtualAeroGlassOnAppleSilicon). It opens the same virtual machine. Make a copy of the machine first, and never run it in both apps at once.

Most of our changes can be switched off one at a time. If one switch makes the fault go away, you have found half of it: [the list of switches](docs/engine.md). This is how to use one:

```
VAG_DEBUG_REGS=0 build/Longmode.app/Contents/MacOS/Longmode
```

"Export Diagnostics…" in the app's settings collects the logs. It takes out your user name, network addresses and passwords. Still, read the file before you attach it, because issues are public.

A wrong result in a program is worth more to us than a crash. Please send the program, or the shortest piece of it that still goes wrong.

## Report a security problem

If a program in Windows can get at your Mac, or at another program's memory, please don't open an issue. [This is the way instead](SECURITY.md).

## Change something

| Where | What |
|---|---|
| `Source/HybridHypervisor/Monitor` | The part of the engine that runs inside the virtual machine: page tables, interrupts, finding translated code |
| `Source/HybridHypervisor/Sources` | The part that runs on the Mac: turning x64 code into Arm code, and the connection to QEMU |
| `Source/vendor/qemu` | QEMU. The bridge to the engine is `target/i386/tcg/system/hvdbt.c` |
| `Source/VirtualIntelMac` | The app |

`scripts/build.sh` builds everything, and after a change only what the change needs. [Building](docs/BUILDING.md) has the details.

### Test it

```
python3 Source/HybridHypervisor/Tests/longmode/check.py
```

These are 43 checks, and they take about a minute and a half. No Windows is needed. The tests let the engine run programs made up at random and compare every register, flag and byte of memory with what Rosetta or QEMU's own emulator makes of them, or with a model. With `--all` there are 326, which takes about 16 minutes. Four more join in after `brew install lld`.

If you change what a translated instruction does, or when a page or a piece of code counts as changed, run `--all`. A mistake there doesn't crash. It makes a program calculate wrongly some hours later.

If it's about speed, measure before and after, more than once and in turns. [How we did it](docs/measurements.md)

These tests of the app need neither Windows nor a disc:

```
cd Source
python3 -m unittest tests/test_{vag_ctl,vim_display_metal,graphics_settings_ui,win_guest_tools_installer,win7_pe_imports,win7_kernel_stack_audit,check_wddm_kernel_safety}.py
```

**Leave the other six files in `Source/tests` alone unless you can restart your Mac.** They mount small disc images. On macOS 26.6 that once hung in the system itself, and until the restart no disk could be mounted or ejected.

### Before you send it

- **One thing at a time**, and in the text why it's needed and how you tested it.
- **AI is fine.** Our own changes were written with it. Say that you used it, and test as if you didn't trust it.
- **Changes to QEMU stay here.** [QEMU doesn't take large changes made with AI](https://www.qemu.org/docs/master/devel/llm-usage.html), and many of the lines around yours were. Never send them there. What QEMU itself gets wrong, report to QEMU only if it also happens with a QEMU you didn't get from us.
- **Folders, files and symbols in the source keep their old names** (`VirtualIntelMac`, `VAG_…`). It looks odd, but it lets us take over new releases of Virtual Aero Glass.
- **Nothing that belongs to Microsoft or Apple**: no Windows files, disk images, symbols or memory dumps. Not in issues either.
- **The licence** is that of the file you change: GPL, version 2 or later, in `Source/vendor/qemu`, and MIT in the app and the engine. By sending a change you say that you may give it away under that licence.

We don't take anything that hides the virtual machine from anti-cheat or copy protection.

## Take over a new release of Virtual Aero Glass

The branch `upstream` holds the original's releases, reduced to the files Longmode uses. `main` has our changes on top. With `TAG` as the name of the new release:

```
git worktree add ../longmode-upstream upstream
scripts/import-upstream.sh TAG ../release
rsync -a --delete --exclude /.git ../release/ ../longmode-upstream/
git -C ../longmode-upstream add --all --force
git -C ../longmode-upstream commit -m "Import Virtual Aero Glass TAG"
git merge upstream
python3 scripts/rename.py
```

Conflicts are normal in `Monitor/monitor.c` and the translator, because both projects work there. Afterwards run `check.py --all`.

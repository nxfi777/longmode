# Secure Boot with your own signature

Two drivers that Longmode puts into Windows aren't signed by Microsoft: the one for graphics and the one for shared folders. That is why Windows normally runs in test mode here, with Secure Boot off.

A freshly installed Windows 11 can do without test mode. You sign the two drivers yourself, and Windows trusts your signature. Microsoft made this for companies that write their own drivers, and calls it [custom kernel signers](https://learn.microsoft.com/en-us/windows/security/application-security/application-control/app-control-for-business/design/custom-kernel-signers).

## Set it up

You need Windows 11 for x64, version 24H2 or later, in any edition but Home, with Microsoft's update of April 2026. A new disc image has it. An installed Windows can't be switched over, so this makes a new virtual machine.

```
brew install osslsigncode pipx
pipx install virt-firmware
scripts/secure-boot.py keys
scripts/secure-boot.py machine ~/Downloads/Windows11.iso "Windows 11 Secure Boot"
```

Then open the machine in Longmode. Windows installs itself.

## What the script does

1. **It makes three keys**, once, in `~/.longmode-keys`. The first is the platform key, which says who owns the firmware. The second signs the rule, the third signs drivers.
2. **It turns Secure Boot on** in the firmware of the new machine, with your platform key, your rule key and all of Microsoft's keys.
3. **It signs the two drivers** with your driver key. The signature with which they came is replaced, so Windows trusts you and not the people who built them.
4. **It writes a rule**: Windows loads drivers signed by Microsoft or by you, and no others. Programs aren't affected. The rule is made from Microsoft's own example ([how](../scripts/driver-policy.ps1)) and signed with your rule key. It goes onto the boot partition before Windows Setup begins, because Windows looks for it once, at its very first start, and keeps that answer for good.

Your keys never leave the Mac. Whoever has them can load drivers into your Windows, so keep the folder to yourself. If you lose it, this Windows keeps running, but you can't add drivers or change the rule.

## What is different then

**Your own drivers.** `scripts/secure-boot.py sign my.sys` signs one, and Windows loads it, without test mode.

**Other people's test drivers don't load.** Their certificate isn't in the rule, whatever you import in Windows.

**No kernel debugging.** Secure Boot protects the start options, so `bcdedit /debug on` and `bcdedit /set testsigning on` are refused. For WinDbg on the kernel, [turn Secure Boot off for a while](#for-the-kernel-debugger).

**The tools for Windows** have to come from the script. The disc that the app offers carries the drivers with the old signature, and they wouldn't load. After an update of Longmode, `scripts/secure-boot.py tools Tools.iso` makes a disc with yours. Start `tools\InstallTools.bat` on it as administrator.

**Games with kernel anti-cheat still don't run.** They refuse virtual machines, and Secure Boot doesn't change that.

## For the kernel debugger

Shut Windows down and turn Secure Boot off:

```
scripts/secure-boot.py off "<your machine>.vintelmac"
```

Start Windows, run `bcdedit /set testsigning on` as administrator, and restart. Now it is an ordinary Windows in test mode, and `bcdedit /debug on` works. Until that restart, the picture stays at 1280 × 800.

To go back, shut Windows down and turn Secure Boot on:

```
scripts/secure-boot.py on "<your machine>.vintelmac"
```

Windows still trusts your signature then, and it has left test mode.

## If Windows doesn't start

With Secure Boot on, Windows needs the rule on the boot partition. If somebody deletes it, you land in the firmware's boot menu. Turn Secure Boot off as above and start Windows. Then put the rule back, in a console as administrator:

```
mountvol S: /S
copy C:\vag\tools\secure-boot\*.cip S:\EFI\Microsoft\Boot\CiPolicies\Active\
mountvol S: /D
```

Shut Windows down and turn Secure Boot on again.

## What we checked

Windows 11 Pro, version 26H2, build 26300.9457, on an M4 Pro, 28 December 2026. Secure Boot was on and test mode was off.

- Graphics ran at full resolution with Direct3D 11, also after restarts. The driver for shared folders loaded; we didn't share a folder.
- [Our test driver](../Source/HybridHypervisor/Tests/windows-driver), signed with the driver key, loaded and passed its 25 checks. With a stranger's signature Windows refused it (error 4551), and without one too (error 577).
- We turned Secure Boot off, on and off again, with the kernel debugger's switch in between.
- We deleted the rule, saw that Windows didn't start, and repaired it as described above.

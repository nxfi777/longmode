# Building Longmode

One script does it, from a fresh clone to an app you can open. It installs nothing on your Mac and never asks for a password.

## What you need

- A Mac with Apple silicon and macOS 26 or later. We have built it on macOS 26.6 with an M4 Pro and Xcode 27.0. macOS 27 should work and hasn't been tried.
- Xcode 26 or later from the App Store, opened once so that it can finish its setup. The command line tools alone aren't enough.
- [Homebrew](https://brew.sh), and from it `brew install glib libusb ninja pixman sdl2-compat`
- 3 GB of free space.

## Build

```
git clone https://github.com/nxfi777/longmode
cd longmode
scripts/build.sh
open build/Longmode.app
```

The folder's path must not contain a space, because QEMU's build can't handle one. `JOBS=4 scripts/build.sh` leaves more of the Mac to you while it runs. After a change, run the script again. It does only what the change needs.

The downloads are 130 MB. After them, the build takes about two and a half minutes on an M4 Pro.

## What the script does

1. **Checks what is there** and says how to get what isn't.
2. **Downloads the parts we don't build**, each with a fixed checksum or commit:
   - Virtual Aero Glass 3.0.0-beta.1, for its graphics libraries, the virtual TPM, the firmware and the disc with the tools for Windows.
   - On macOS 26 also its version 2.3-alpha.5. The graphics layer of the newer release needs macOS 27.
   - A few header files of libepoxy, virglrenderer, libslirp and ANGLE.
3. **Prepares the runtime.** Homebrew's glib and libusb take the place of the original's, which need macOS 27 too. Then it loads every library once to see that all of them work on your Mac.
4. **Builds the engine** (`Source/HybridHypervisor`).
5. **Builds QEMU** with the engine inside (`Source/vendor/qemu`).
6. **Builds the app** (`Source/VirtualIntelMac`).
7. **Puts it all together** and signs it for your Mac only. The result won't open on another one without a warning, and it isn't meant to be passed on.

Everything lands in `build/`, `Source/Build/` and `Source/HybridHypervisor/.build/`. Delete these three folders to start over.

The graphics libraries and the tools for Windows can be built from source as well. We haven't tried it. Virtual Aero Glass [describes how](https://github.com/HongyuS/VirtualAeroGlassOnAppleSilicon/blob/v3.0.0-beta.1/docs/BUILDING.md).

## When a step fails

**"... isn't the file it should be"**: the download was cut short, or somebody changed the file. Run the script again. If it happens twice, please report it and don't work around it.

**A download is gone.** If you have the file from somewhere else, put it into `build/downloads/` as `VirtualAeroGlass-3.0.0-beta.1.zip` or `VirtualAeroGlass-2.3-alpha.5.zip`. The checksum decides whether it is the right one.

**"... needs ..., which Longmode doesn't have"**, **"... doesn't load"** or **"... doesn't start"**: Homebrew's glib or libusb has changed in a way we don't know yet. Please report it with the whole message.

**"... has shaders for macOS 27"**: the graphics layer is too new for your macOS. Windows would start with a frozen picture, so the script stops here.

**The engine or QEMU isn't built**: the reason is in `build/engine.log` or `build/qemu.log`.

**The app isn't built**: the reason is in `Source/Build/build-app.log`. Often Xcode only wants its licence accepted, so open it once.

## The first start

1. Get the disc image from Microsoft: [Windows 11 for x64 devices](https://www.microsoft.com/software-download/windows11). The Arm version doesn't work here. You need a licence of your own.
2. Create a new virtual machine and drop the ISO file on the window. "Express Install" puts in Windows, the drivers and the tools by itself.

We haven't tried step 2 in Longmode yet. The window comes from Virtual Aero Glass, and our own Windows was set up by scripts with the same setup files. If it fails for you, please [report it](https://github.com/nxfi777/longmode/issues).

If you already use Virtual Aero Glass: Longmode has its own settings and its own folder in Application Support, and both can stay installed. It opens the same virtual machines. Make a copy of yours first, and never run one machine in both apps at once.

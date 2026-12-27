# Who made what, and under which licence

## The app and the engine

Everything outside the folders in the next table is under the [MIT licence](LICENSE). These people made it:

| Who | What |
|---|---|
| [Sam Henri Gold](https://samhenri.gold) | invented Hybrid Hypervisor, the engine |
| [nfzerox](https://github.com/nfzerox/VirtualIntelMacOnAppleSilicon) | Virtual Intel Mac: the app, and accelerated graphics for Intel versions of macOS |
| [HongyuS](https://github.com/HongyuS/VirtualAeroGlassOnAppleSilicon) | Virtual Aero Glass: all that makes the app and the engine run Windows |
| [AotianNeo](https://github.com/AotianNeo/VirtualIntelMacOnAppleSilicon) | many ideas in the engine, and parts of its code and of the window |
| Damon Lu, Ely Wright, Nihaal Sharma, UrkiMimi, Zach Bennoui, いえなが | contributions to these projects, as their About window says |
| [yang05051](https://github.com/yang05051/VirtualIntelMacOnAppleSilicon), [Ry6000](https://github.com/Ry6000/VirtualIntelMacOnAppleSilicon), [timi2506](https://github.com/timi2506/VirtualIntelMacOnAppleSilicon) | work that Virtual Aero Glass builds on, as its README says |
| Longmode contributors | the changes listed in [docs/engine.md](docs/engine.md), the documents, the page, the name and the logo |

## Other people's work in this repository

| Folder | What it is | Licence |
|---|---|---|
| `Source/vendor/qemu` | [QEMU](https://www.qemu.org), changed by the projects above and by Longmode. [What we changed](Source/vendor/QEMU_CHANGES.md) | GPL, version 2 or later. Some files have other licences that go with it: [LICENSE](Source/vendor/qemu/LICENSE) |
| `Source/vendor/qemu/pc-bios` | Firmware for virtual computers, exactly as QEMU ships it | One for each file. [Its README](Source/vendor/qemu/pc-bios/README) says where the sources are, and [QEMU_UPSTREAM](Source/vendor/QEMU_UPSTREAM) which version |
| `Source/vendor/usbredir` | [usbredir](https://www.spice-space.org/usbredir.html) | Libraries: LGPL, version 2.1 or later. Programs: GPL, version 2 or later |
| `Source/vendor/win7-drivers` | Setup files for the Windows drivers [viogpu-wddm](https://github.com/utmapp/viogpu-wddm) and [virtio-win](https://github.com/virtio-win/kvm-guest-drivers-windows) | BSD, 3 clauses. Red Hat and contributors |
| `Source/vendor/patches` | What Virtual Aero Glass changes in seven other projects | That of the project each one changes, in the next table |
| `Source/VirtualIntelMac/Assets.xcassets/*Icon.imageset` | Pictures of the Windows versions, from [dashboard-icons](https://github.com/homarr-labs/dashboard-icons) | Apache 2.0. The logos they show belong to Microsoft |
| `site/fonts` | Archivo and Martian Mono | [SIL Open Font License 1.1](site/fonts/OFL.txt) |

## What the build downloads

None of this is in the repository. `scripts/build.sh` fetches it, takes GLib and libusb from your Homebrew, and puts all of it into the app on your Mac. If you want to pass on a finished `Longmode.app`, you have to meet the terms of every one of them, and QEMU's.

| Part | Licence |
|---|---|
| [Zydis](https://github.com/zyantific/zydis), which reads x86 instructions for the engine | MIT |
| [DXMT](https://github.com/HongyuS/dxmt), Direct3D on Metal. By Feifan He for CodeWeavers and others | LGPL, version 2.1 or later |
| [KosmicKrisp](https://github.com/LunarG/KosmicKrisp) and [Mesa](https://github.com/utmapp/mesa), Vulkan and OpenGL | [MIT](Source/vendor/licenses/Mesa-LICENSE.txt) |
| [virglrenderer](https://github.com/utmapp/virglrenderer), [libepoxy](https://github.com/utmapp/libepoxy), [d3dmetal-native](https://github.com/utmapp/d3dmetal-native) | MIT |
| [ANGLE](https://chromium.googlesource.com/angle/angle) | BSD, 3 clauses |
| [swtpm](https://github.com/stefanberger/swtpm) and [libtpms](https://github.com/stefanberger/libtpms), the virtual TPM | BSD, 3 clauses. The TPM 2.0 code has the Trusted Computing Group's own licence |
| [OVMF](https://github.com/tianocore/edk2), the UEFI firmware | BSD, 2 clauses, with a patent grant |
| [SDL](https://www.libsdl.org) and sdl2-compat | zlib |
| [GLib](https://docs.gtk.org/glib/), JSON-GLib, gettext, [libusb](https://libusb.info) | LGPL, version 2.1 or later |
| [libslirp](https://gitlab.freedesktop.org/slirp/libslirp), PCRE2 | BSD, 3 clauses |
| pixman, libX11, libxcb, libXau, libXdmcp | MIT |
| OpenSSL | Apache 2.0 |
| [libfdt](https://gitlab.com/qemu-project/dtc) and [keycodemapdb](https://gitlab.com/qemu-project/keycodemapdb), which QEMU's build fetches | GPL, version 2 or later, or BSD, as you like |

`VirtualAeroGlassTools.iso`, the disc with the tools for Windows, is one of these downloads. On it are:

| Part | Licence |
|---|---|
| The tools themselves, by HongyuS | MIT |
| Drivers from viogpu-wddm and virtio-win | BSD, 3 clauses |
| Mesa | MIT |
| [Vulkan Loader](https://github.com/KhronosGroup/Vulkan-Loader) | Apache 2.0 |
| [WinFsp](https://github.com/winfsp/winfsp) by Bill Zissimopoulos: its own signed installer, unchanged | GPL, version 3, with [an exception for free software](https://github.com/winfsp/winfsp/blob/master/License.txt) |
| [YY-Thunks](https://github.com/Chuyu-Team/YY-Thunks) | MIT |
| `dxil.dll` from the Windows SDK, signed by Microsoft | Microsoft's terms |

## What isn't here and won't be

- **Windows.** You get it from Microsoft, with a licence of your own.
- **Updates for Windows.** The app fetches the ones it needs from Microsoft's Update Catalog.
- **Apple's D3DMetal.** Whoever wants to use it brings a copy, under Apple's terms.
- **Anything by Apple from the projects before this one**, such as their pictures of macOS versions.

Windows, Microsoft and Hyper-V are trademarks of Microsoft. Mac, macOS, Metal, Rosetta and Apple silicon are trademarks of Apple. AMD, Intel and all other names belong to their owners. They're used here only to say what the software works with.

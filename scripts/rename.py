#!/usr/bin/env python3
"""Give the app its own name after merging a new release of Virtual Aero Glass.

    scripts/rename.py            change what still carries the old name
    scripts/rename.py --check    only report it; exit code 1 if there is any

Changed: every place where people meet the app (windows, menus, translations, logs, its folder in Application Support), its
identifiers, and the names of the files the build scripts make.

Kept on purpose: folder, file and symbol names in the source, so that merging stays easy; the document type of virtual
machines, so that both apps open the same ones; everything about the tools inside Windows, which are the original's own
signed files; and the credits.
"""
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parents[1]
APP = "Source/VirtualIntelMac"
OLD, NEW = "Virtual Aero Glass", "Longmode"

# Where the plain name is replaced.
NAMED = [f"{APP}/**/*.{ending}" for ending in ("m", "h", "mm", "xib", "strings", "xcstrings")] + [
    "Source/support/App-Info.plist",
    "Source/VirtualIntelMac-Info.plist",
    "Source/scripts/build-app",
    "Source/scripts/package-vag-runtime.py",
    "Source/scripts/test-localization",
    "Source/probes/localization-tests.m",
    "Source/probes/localization-integration-tests.m",
    "Source/tools/vag-ctl.py",
    "Source/tools/vag-vm-create.py",
    "Source/tools/vag_iso_inspect.py",
    "Source/tests/test_d3dmetal_manager.py",
    "Source/tests/test_express_install_ux.py",
    "Source/tests/test_graphics_settings_ui.py",
    "Source/tests/test_vag_ctl.py",
    "Source/tests/test_vag_vm_create.py",
    "Source/tests/test_windows_profiles.py",
]
# Never touched, wherever they stand.
KEEP = [
    OLD + " by HongyuS",            # credits
    "HongyuS的" + OLD,
    '@"' + OLD + '",@"https://github.com/HongyuS/',
    OLD + " Tools",                 # the disc inside Windows
    OLD + " Guest Tools",
    OLD + " Express",               # names of steps in Windows' answer file, which the original's scripts look for
    "'-scheme', '" + OLD + "'",     # names inside the Xcode project
    OLD + ".build/",
]
# Exact changes: file, old text, new text.
EXACT = [
    ("Source/VirtualAeroGlass.xcodeproj/project.pbxproj", 'PRODUCT_NAME = "Virtual Aero Glass";', "PRODUCT_NAME = Longmode;"),
    ("Source/VirtualAeroGlass.xcodeproj/project.pbxproj", "PRODUCT_BUNDLE_IDENTIFIER = com.hongyus.virtualaeroglass;",
     "PRODUCT_BUNDLE_IDENTIFIER = dev.longmode.Longmode;"),
    (f"{APP}/VIMUpdateChecker.m", "VirtualAeroGlass-UpdateChecker", "Longmode-UpdateChecker"),
    (f"{APP}/VIMUpdateChecker.m", '@"VirtualAeroGlass.zip"', '@"Longmode.zip"'),
    (f"{APP}/VIMUpdateChecker.m", '@"com.hongyus.virtualaeroglass"', '@"dev.longmode.Longmode"'),
    ("Source/scripts/package-vag-runtime.py", "com.hongyus.virtualaeroglass.", "dev.longmode."),
    ("Source/tests/test_windows_profiles.py", "com.hongyus.virtualaeroglass.", "dev.longmode."),
    ("Source/scripts/build-app", "'VirtualAeroGlass.zip'", "'Longmode.zip'"),
    ("Source/scripts/build-app", "'VirtualAeroGlass.dmg'", "'Longmode.dmg'"),
    ("Source/tools/vag-vm-create.py", '"VirtualAeroGlass/1.0"', '"Longmode/1.0"'),
    # a document that isn't here
    ("Source/scripts/win7_cert_validation.py", "see docs/CI-SIGNING.md or ", "see "),
    ("Source/scripts/Win7DriverSigning.ps1", "see docs/CI-SIGNING.md or ", "see "),
]


def renamed(text: str) -> str:
    marks = {}
    for i, kept in enumerate(KEEP):
        mark = f"\x00{i}\x00"
        marks[mark] = kept
        text = text.replace(kept, mark)
    text = text.replace(OLD, NEW)
    for mark, kept in marks.items():
        text = text.replace(mark, kept)
    return text


def main() -> int:
    check = "--check" in sys.argv[1:]
    left = 0
    files = sorted({p for pattern in NAMED for p in ROOT.glob(pattern) if p.is_file()} | {ROOT / f for f, _, _ in EXACT})
    for path in files:
        name = str(path.relative_to(ROOT))
        with open(path, encoding="utf-8", newline="") as f:
            before = f.read()
        after = renamed(before) if any(path.match(p.replace("**/", "")) for p in NAMED) else before
        for f, old, new in EXACT:
            if f == name:
                after = after.replace(old, new)
        if after == before:
            continue
        lines = sum(a != b for a, b in zip(before.split("\n"), after.split("\n")))
        left += lines
        print(f"{'still' if check else 'changed'} {lines:4} lines  {name}")
        if not check:
            with open(path, "w", encoding="utf-8", newline="") as f:
                f.write(after)
    if check:
        print("The old name is gone." if not left else f"{left} lines still carry the old name.")
        return bool(left)
    print(f"{left} lines changed.")
    return 0


if __name__ == "__main__":
    sys.exit(main())

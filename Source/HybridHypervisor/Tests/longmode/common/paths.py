"""Where the engine and QEMU are, for the tests in Python. ENGINE=FOLDER and QEMU=FILE name others, as in common.sh."""

import os, subprocess
from pathlib import Path

TESTS = Path(__file__).resolve().parents[1]
ROOT = TESTS.parents[3]
PACKAGE = Path(os.environ.get("ENGINE") or TESTS.parents[1]).resolve()
RUN = PACKAGE / ".build/release/engine-run"
IMAGES = PACKAGE / ".build/images"


def qemu(tool="qemu-system-x86_64"):
    """A copy of QEMU or one of its tools, with its libraries beside it and the right to start virtual machines."""
    if tool == "qemu-system-x86_64" and os.environ.get("QEMU"):
        return Path(os.environ["QEMU"])
    script = f'. "{TESTS}/common.sh"; use_qemu {tool}; print -r -- $QEMU'
    return Path(subprocess.run(["zsh", "-c", script], check=True, capture_output=True, text=True).stdout.strip())

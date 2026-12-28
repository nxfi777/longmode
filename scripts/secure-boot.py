#!/usr/bin/env python3
"""A Windows 11 with Secure Boot on and test mode off that loads drivers you signed yourself.

  scripts/secure-boot.py keys                      make your keys, once, in ~/.longmode-keys
  scripts/secure-boot.py machine ISO NAME [...]    set up a new virtual machine that trusts them (more options: Source/tools/vag-vm-create.py)
  scripts/secure-boot.py sign FILE...              sign drivers of your own for that Windows (.sys, .cat)
  scripts/secure-boot.py tools FILE.iso            the disc with the tools for Windows, signed by you, for an update of that Windows
  scripts/secure-boot.py off | on MACHINE          turn Secure Boot off for the kernel debugger, and on again (MACHINE: its .vintelmac folder)

It uses Microsoft's "custom kernel signers". Needs osslsigncode (brew install osslsigncode) and virt-fw-vars (pipx install
virt-firmware). What it changes, and what stops working: docs/secure-boot.md"""
import base64, fcntl, hashlib, importlib.util, os, re, shutil, subprocess, sys, tempfile, uuid, zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
KEYS = Path(os.environ.get("LONGMODE_KEYS") or Path.home() / ".longmode-keys")
APP = Path(os.environ.get("LONGMODE_APP") or ROOT / "build/Longmode.app")
OPENSSL = "/usr/bin/openssl"

# The rule "Windows loads drivers signed by Microsoft or by us". Microsoft's own tools made it, from Microsoft's own example
# (driver-policy.ps1). The places of the two certificates and of the rule's number are filled with 11, 22 and 33.
RULE = zlib.decompress(base64.b64decode("""
eNrjYGBgMEYDT76z6/lIKvhuP5nvsuzoIhMGhSsTWBgggBeIGcEsZiDmYnAAkjwgMS5tNkYWxiZzLmY2FL4tCyMqn5URTT0ryDw2uLn4AbJaRhLUMpGglpkItawkqGUhQS0fCeHAR0I4
8JEQDnwkuJeLgTigAMSCBACx5igRAMSEHTeU3QyleRog6RhZDQNSeMHCApYPWKE0G5Rmh9IcUJoTSsPCh4eBeACyUwSIAxjyGXIYMhmSGSoZPBnyGNKAfBAQA2IYv4ghlyGRoQSoKh8o
gnCjJ0MK3N0guw0YjIDQBEwyUGg+yI9+QNFchlS4HRpA7ANWkw4UzwfangqMq3yGcqCIApBXBDShDChWxFCMEp70ACzQ+GLDUtahA1hcIscjAC+BPRg="""))


def run(*cmd, **kw):
    r = subprocess.run([str(c) for c in cmd], capture_output=True, **kw)
    if r.returncode: sys.exit(f"{Path(str(cmd[0])).name} failed:\n{(r.stdout + r.stderr).decode(errors='replace')[-1500:]}")
    return r.stdout


def tool(name, how):
    return shutil.which(name) or sys.exit(f"{name} is missing. Get it with: {how}")


# ---- keys

def keys():
    if KEYS.exists(): sys.exit(f"{KEYS} is there already. Windows machines that trust these keys need them, so nothing was changed.")
    KEYS.mkdir(mode=0o700)
    (KEYS / "owner-guid").write_text(str(uuid.uuid4()))
    ca = "basicConstraints=critical,CA:TRUE\nkeyUsage=critical,digitalSignature,keyCertSign,cRLSign"
    leaf = "basicConstraints=critical,CA:FALSE\nkeyUsage=critical,digitalSignature\nextendedKeyUsage=codeSigning"
    for name, title, use in (("platform", "Longmode own platform key", ca), ("policy", "Longmode own policy key", ca), ("drivers", "Longmode own driver signing", leaf)):
        f = KEYS / name; c = f.with_suffix(".cnf")
        c.write_text(f"[req]\ndistinguished_name=dn\nprompt=no\nx509_extensions=e\n[dn]\nCN={title}\n[e]\nsubjectKeyIdentifier=hash\n{use}\n")
        run(OPENSSL, "req", "-x509", "-newkey", "rsa:2048", "-sha256", "-nodes", "-days", 7300, "-config", c, "-keyout", f"{f}.key", "-out", f"{f}.pem")
        run(OPENSSL, "x509", "-in", f"{f}.pem", "-outform", "DER", "-out", f"{f}.cer"); c.unlink()
    for f in KEYS.iterdir(): f.chmod(0o600)
    print(f"Your keys are in {KEYS}. Whoever has them can load drivers into your Windows, so never pass that folder on.")


def key(name):
    f = KEYS / name
    if not f.with_suffix(".key").exists(): sys.exit(f"no keys in {KEYS} yet: run scripts/secure-boot.py keys")
    return f


# ---- the rule file

def tlv(b, at=0):  # where the content of a DER element starts and ends
    n = b[at + 1]; k = n & 0x7F if n >= 0x80 else 0; s = at + 2 + k
    return s, s + (int.from_bytes(b[at + 2:s], "big") if k else n)


def der(tag, *parts):
    c = b"".join(parts); n = len(c)
    if n >= 0x80: b = n.to_bytes((n.bit_length() + 7) // 8, "big")
    return bytes([tag]) + (bytes([n]) if n < 0x80 else bytes([0x80 | len(b)]) + b) + c


def signed_part(cert):  # a rule knows a certificate by the hash of this part
    a, _ = tlv(cert); _, e = tlv(cert, a)
    return cert[a:e]


def rule(folder):
    """Writes the rule for our keys, signed with the policy key exactly as Microsoft's signtool does it."""
    number = uuid.uuid4(); b = RULE
    for mark, new, times in ((b"\x11" * 32, hashlib.sha256(signed_part(key("policy").with_suffix(".cer").read_bytes())).digest(), 1),
                             (b"\x22" * 32, hashlib.sha256(signed_part(key("drivers").with_suffix(".cer").read_bytes())).digest(), 1), (b"\x33" * 16, number.bytes_le, 3)):
        assert b.count(mark) == times
        b = b.replace(mark, new)
    signed, policy, sha256, rsa, kind, digest = (bytes.fromhex(x) for x in ("06092a864886f70d010702", "06092b0601040182374f01", "0609608648016503040201",
                                                                            "06092a864886f70d010101", "06092a864886f70d010903", "06092a864886f70d010904"))
    cert = key("policy").with_suffix(".cer").read_bytes(); null = b"\x05\x00"; one = b"\x02\x01\x01"
    p, _ = tlv(cert); p, _ = tlv(cert, p); _, p = tlv(cert, p); _, e = tlv(cert, p); serial = cert[p:e]; _, p = tlv(cert, e); _, e = tlv(cert, p); issuer = cert[p:e]
    says = der(0x30, kind, der(0x31, policy)) + der(0x30, digest, der(0x31, der(0x04, hashlib.sha256(b).digest())))
    sig = run(OPENSSL, "dgst", "-sha256", "-sign", key("policy").with_suffix(".key"), input=der(0x31, says))
    signer = der(0x30, one, der(0x30, issuer, serial), der(0x30, sha256, null), der(0xA0, says), der(0x30, rsa, null), der(0x04, sig))
    out = der(0x30, signed, der(0xA0, der(0x30, one, der(0x31, der(0x30, sha256, null)), der(0x30, policy, der(0xA0, der(0x04, b))), der(0xA0, cert), der(0x31, signer))))
    f = Path(folder) / ("{%s}.cip" % str(number).upper())
    f.parent.mkdir(parents=True, exist_ok=True); f.write_bytes(out)
    return f


# ---- drivers and the tools for Windows

def sign(files):
    s = tool("osslsigncode", "brew install osslsigncode"); k = key("drivers")
    for f in map(Path, files):
        t = f.with_name(f.name + ".signed")
        run(s, "sign", "-h", "sha256", "-certs", f"{k}.pem", "-key", f"{k}.key", "-n", "Longmode driver", "-in", f, "-out", t)
        os.replace(t, f)
        if b"Number of verified signatures: 1" not in run(s, "verify", "-CAfile", f"{k}.pem", "-in", f): sys.exit(f"{f}: the signature doesn't verify")


def tools(out, first=True):
    """The app's disc for Windows as a folder, with our signature on its two drivers and, for the first installation, the rule file beside them."""
    iso = APP / "Contents/Resources/Runtime/VirtualAeroGlassTools.iso"
    if not iso.exists(): sys.exit(f"{iso} is missing: build the app first (scripts/build.sh), or name one in LONGMODE_APP")
    out.mkdir(parents=True); run("/usr/bin/tar", "-xf", iso, "-C", out)
    for p in out.rglob("*"): p.chmod(0o755 if p.is_dir() else 0o644)
    for d in list((out / "drivers").iterdir()):
        if not re.search(r"viogpu3d$|modern-x64$", d.name): shutil.rmtree(d)   # drivers for other versions of Windows
    sign(p for p in sorted((out / "drivers").rglob("*")) if p.suffix.lower() in (".sys", ".cat"))
    shutil.rmtree(out / "cert"); (out / "cert").mkdir()
    cert = key("drivers").with_suffix(".cer").read_bytes(); (out / "cert/LongmodeOwnDrivers.cer").write_bytes(cert)
    v = out / "VERSION.txt"
    v.write_bytes(re.sub(rb"DriverCertThumbprint=\w+", b"DriverCertThumbprint=" + hashlib.sha1(cert).hexdigest().upper().encode(), v.read_bytes()))
    # With Secure Boot on, Windows refuses test mode. The installer has to go on without it.
    b = next(p for p in (out / "InstallTools.bat", out / "tools/InstallTools.bat") if p.exists()); t = b.read_bytes().decode("ascii").replace("\r\n", "\n")
    for old, new in (('set "BCD_OUT=%TEMP%\\vag_bcdedit_%RANDOM%_%RANDOM%.log"\n', '''"%SYSNATIVE%\\reg.exe" query "HKLM\\SYSTEM\\CurrentControlSet\\Control\\SecureBoot\\State" /v UEFISecureBootEnabled 2>nul | "%SYSNATIVE%\\findstr.exe" /C:"0x1" >nul
if not errorlevel 1 (
    echo       Secure Boot is on, so Windows stays out of test mode.
    >> "%INSTALL_LOG%" echo [OK] Secure Boot is on; test mode left off
    set "SECURE_BOOT=1"
    goto :step3_pnp
)
'''), ('if "%SKIP_DRIVER%"=="0" if "%HAS_BCDEDIT%"=="1" (\n    echo NOTE: The "Test Mode"', "if not defined SECURE_BOOT ")):
        if t.count(old) != 1: sys.exit("InstallTools.bat has changed; this script has to be adapted")
        t = t.replace(old, new + old)
    b.write_bytes(t.replace("\n", "\r\n").encode("ascii"))
    if first: rule(out / "secure-boot")
    sums = out / "SHA256SUMS.txt"
    if sums.exists():
        sums.write_bytes("".join(f"{hashlib.sha256(p.read_bytes()).hexdigest()}  {p.relative_to(out).as_posix()}\r\n" for p in sorted(out.rglob("*")) if p.is_file() and p != sums).encode())


def disc(out):
    if out.exists(): sys.exit(f"{out} is there already")
    with tempfile.TemporaryDirectory() as t:
        tools(Path(t) / "tools", first=False)
        run("/usr/bin/hdiutil", "makehybrid", "-quiet", "-iso", "-joliet", "-default-volume-name", "LONGMODE_TOOLS", "-o", out, Path(t) / "tools")
    print(f"{out}\nPut it into the machine's drive in Longmode. In Windows, start tools\\InstallTools.bat on it as administrator.")


# ---- the virtual machine

def empty():
    return next((APP / "Contents/Resources/Runtime").rglob("OVMF_VARS.fd"), None) or sys.exit(f"{APP} is missing: build the app first (scripts/build.sh), or name one in LONGMODE_APP")


def firmware(out):
    """The firmware's store with Secure Boot on: our platform key, our policy key and everything Microsoft's Windows needs."""
    f = tool("virt-fw-vars", "pipx install virt-firmware"); owner = (KEYS / "owner-guid").read_text().strip()
    run(f, "-i", empty(), "-o", out, "--set-pk", owner, f"{key('platform')}.pem", "--add-kek", owner, f"{key('policy')}.pem", "--microsoft-kek", "all", "--microsoft-db", "all", "--enroll-microsoft", "--sb")
    if b"SecureBootEnable" not in run(f, "-i", out, "--print"): sys.exit("the firmware's store has no Secure Boot switch")


def machine(iso, name, more, described=None):
    src = ROOT / "Source/tools"; sys.path.insert(0, str(src)); sys.dont_write_bytecode = True
    spec = importlib.util.spec_from_file_location("vag_vm_create", src / "vag-vm-create.py")
    maker = importlib.util.module_from_spec(spec); sys.modules[spec.name] = maker; spec.loader.exec_module(maker)
    with tempfile.TemporaryDirectory() as t:
        t = Path(t); firmware(t / "vars.fd"); tools(t / "tools")
        a = maker.build_parser().parse_args(["create", "--iso", str(iso), "--name", name, "--guest-tools", str(t / "tools"), "--qemu-img", str(APP / "Contents/Resources/Runtime/bin/qemu-img"), "--app", str(APP), *more])
        r = maker.create_vm_from_args(a, pre_inspected=described); vm = Path(r["vm_bundle"]); d = r["machine_plist"]
        edition = ((r["express"] or {}).get("autounattend") or {}).get("sku_id", "")
        if d["Guest"] != "win11" or d["GuestArch"] != "x64" or int(d["GuestBuild"]) < 26100 or edition.startswith("core"):   # Microsoft's name for Home
            shutil.rmtree(vm); sys.exit("Only Windows 11 for x64 can do this, version 24H2 or later, in any edition but Home. Nothing was set up.")
        shutil.copyfile(t / "vars.fd", vm / "State/OVMF_VARS.fd")
    print(f"{vm}\nOpen it in Longmode. Windows installs itself. On an M4 Pro that takes about twelve minutes.")
    return vm


def switch(vm, on):
    """Swaps the firmware's store with the keys for the empty one, or back. Windows keeps its trust in the rule meanwhile."""
    store = Path(vm).expanduser() / "State/OVMF_VARS.fd"; kept = store.with_name("OVMF_VARS.secure-boot.fd")
    if not store.exists(): sys.exit(f"{vm} is no virtual machine with a firmware store")
    with open(store.with_name("Session.lock"), "a") as lock:
        try: fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except OSError: sys.exit("Shut this Windows down first.")
        if on == (key("platform").with_suffix(".cer").read_bytes() in store.read_bytes()): sys.exit(f"Secure Boot is {'on' if on else 'off'} already.")
        if on and not kept.exists(): sys.exit("This machine was set up without your keys. Only a new one can trust them: scripts/secure-boot.py machine")
        if on: os.replace(kept, store)
        else: new = empty(); os.replace(store, kept); shutil.copyfile(new, store)
    print("Secure Boot is on again." if on else 'Secure Boot is off. Start Windows, run "bcdedit /set testsigning on" as administrator and restart it. Until then its graphics driver doesn\'t load.')


if __name__ == "__main__":
    a = sys.argv[1:]
    if a == ["keys"]: keys()
    elif len(a) > 1 and a[0] == "sign": sign(a[1:]); print("signed:", *a[1:])
    elif len(a) > 2 and a[0] == "machine": machine(a[1], a[2], a[3:])
    elif len(a) == 2 and a[0] == "tools" and a[1].endswith(".iso"): disc(Path(a[1]))
    elif len(a) == 2 and a[0] in ("on", "off"): switch(a[1], a[0] == "on")
    else: sys.exit(__doc__)

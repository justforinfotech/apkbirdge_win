"""Run only on original offline CI fixtures, not on third-party APKs."""
import pathlib
import subprocess
import sys
from hashlib import sha256
from tempfile import TemporaryDirectory
from zipfile import ZipFile, ZIP_STORED, ZIP_DEFLATED

exe, regular, fresh, unsupported = (pathlib.Path(a).resolve() for a in sys.argv[1:])
identity = sha256(exe.read_bytes()).digest()


def check(path, status, want):
    v = subprocess.run([str(exe), str(path)], timeout=15, capture_output=True, text=True)
    assert v.returncode == status and v.stdout.strip() == want, (v.returncode, v.stdout, v.stderr)
    assert sha256(exe.read_bytes()).digest() == identity


check(regular, 0, "11")
assert fresh.stat().st_size > 262144
check(fresh, 0, "17")
check(unsupported, 1, "-4")
with TemporaryDirectory() as folder:
    path = pathlib.Path(folder) / "invalid.apk"
    path.write_bytes(b"not an apk" * 6)
    check(path, 1, "-2")
    path.write_bytes(b"\0" * 262145)
    check(path, 1, "-2")  # Large total size alone is not a read error.
    with ZipFile(path, "w", compression=ZIP_STORED) as apk:
        apk.writestr("classes.dex", bytes(262145))
    check(path, 1, "-6")
    with ZipFile(path, "w", compression=ZIP_DEFLATED) as apk:
        apk.writestr("classes.dex", bytes(112))
    check(path, 1, "-2")
    with ZipFile(path, "w", compression=ZIP_STORED) as apk:
        apk.writestr("classes.dex", bytes(128))
    path.write_bytes(path.read_bytes()[:80])
    check(path, 1, "-2")
    path.write_bytes(b"")
    check(path, 2, "")
print(f"PASS: signed {fresh.stat().st_size}-byte owned APK ran; unsupported, malformed, truncated, compressed and oversized DEX inputs stopped")

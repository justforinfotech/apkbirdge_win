"""Run only on original offline CI fixtures, not on third-party APKs."""
import pathlib
import subprocess
import sys
from hashlib import sha256
from tempfile import TemporaryDirectory

exe, regular, fresh, unsupported = (pathlib.Path(a).resolve() for a in sys.argv[1:])
identity = sha256(exe.read_bytes()).digest()


def check(path, status, want):
    v = subprocess.run([str(exe), str(path)], timeout=15, capture_output=True, text=True)
    assert v.returncode == status and v.stdout.strip() == want, (v.returncode, v.stdout, v.stderr)
    assert sha256(exe.read_bytes()).digest() == identity


check(regular, 0, "11")
check(fresh, 0, "17")
check(unsupported, 1, "-4")
with TemporaryDirectory() as folder:
    path = pathlib.Path(folder) / "invalid.apk"
    path.write_bytes(b"not an apk" * 6)
    check(path, 1, "-2")
    path.write_bytes(b"\0" * 262145)
    check(path, 2, "")
print("PASS: fixed module ran both owned DEX fixtures, including the newly signed +7 input; unsupported, malformed and oversized inputs stopped")

"""Test the same runner executable against all builds plus a renamed & changed APK."""
from hashlib import sha256
from pathlib import Path
import subprocess
from sys import argv
from tempfile import TemporaryDirectory

runner = Path(argv[1]).resolve()
fixtures = Path(argv[2]).resolve()
binary_hash = sha256(runner.read_bytes()).hexdigest()
print(f"runner SHA-256: {binary_hash}", flush=True)


def check(apk, status, lines, error=""):
    r = subprocess.run([str(runner), "--headless", str(apk)], capture_output=True,
                       timeout=10, text=True, encoding="utf-8")
    if (r.returncode, r.stdout.splitlines(), r.stderr.strip()) != (status, lines, error):
        raise SystemExit(f"FAIL {apk.name}: rc={r.returncode}, stdout={r.stdout!r}, stderr={r.stderr!r}")
    if sha256(runner.read_bytes()).hexdigest() != binary_hash:
        raise SystemExit("FAIL: runner bytes changed")
    print(f"PASS {apk.name}: {lines} {error}".rstrip(), flush=True)


for name, lines in (("a", ["0", "1", "2"]), ("b", ["0", "2", "4"])):
    check(fixtures / f"{name}.apk", 0, lines)
check(fixtures / "unsupported.apk", 1, ["0"], "apkbridge: unsupported API: Ljava/lang/Math;->abs(I)I")
with TemporaryDirectory() as temp:
    renamed = Path(temp) / "unrelated-name.apk"
    renamed.write_bytes((fixtures / "b.apk").read_bytes())
    check(renamed, 0, ["0", "2", "4"])
    altered = bytearray(renamed.read_bytes())
    altered[len(altered) // 2] ^= 1
    tampered = Path(temp) / "changed.apk"
    tampered.write_bytes(altered)
    check(tampered, 1, [], "apkbridge: unapproved APK SHA-256")
    wrong = Path(temp) / "nonapk.apk"
    wrong.write_bytes(b"not an approved APK")
    check(wrong, 1, [], "apkbridge: unapproved APK SHA-256")

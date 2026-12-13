"""Metadata-only inspection and unchanged execution gate."""
from hashlib import sha256
from pathlib import Path
import subprocess
from sys import argv
from tempfile import TemporaryDirectory
from zipfile import ZipFile

runner, fixtures = [Path(x).resolve() for x in argv[1:]]


def check(path, line, examined):
    p = subprocess.run([str(runner), "--inspect", str(path)], check=True, text=True,
                       capture_output=True, timeout=10)
    status, count, digest = p.stdout.splitlines()
    assert status == line and not p.stderr, p
    if examined:
        data = path.read_bytes()
        assert int(count) == len(data) and digest == sha256(data).hexdigest(), p
    else:
        assert count == "0" and digest == "", p
    print("PASS", status)


check(fixtures / "a.apk", "approved fixture", True)
with TemporaryDirectory() as directory:
    path = Path(directory)
    bad = path / "nonfixture.apk"
    with ZipFile(bad, "w") as archive:
        archive.writestr("classes.dex", b"not executed")
    check(bad, "ZIP header present; not an approved fixture", True)
    result = subprocess.run([str(runner), "--headless", str(bad)], capture_output=True,
                            text=True, timeout=10)
    assert result.returncode == 1 and not result.stdout and "unapproved APK SHA-256" in result.stderr
    bad.write_bytes(b"not a zip")
    check(bad, "no local ZIP header", True)
    with bad.open("wb") as large:
        large.truncate(32*1024*1024+1)
    check(bad, "inspection size limit reached", False)
    check(path / "missing.apk", "local regular file unavailable", False)

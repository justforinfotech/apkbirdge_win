"""Check DEX-derived geometry and colors for two APKs with identical behavior."""
from hashlib import sha256
from pathlib import Path
import subprocess
from sys import argv
from tempfile import TemporaryDirectory

runner = Path(argv[1]).resolve()
fixtures = Path(argv[2]).resolve()
identity = sha256(runner.read_bytes()).hexdigest()
styles = {
    "a": "ff14213d ffffe9ae ffffc857 ff14213d 24 24 24 24 52 128 17 22 56",
    "b": "ffe4f4e9 ff1a4835 ff1a4835 ffffffff 38 38 38 38 36 90 3 18 72",
}


def check(path, expected):
    actual = subprocess.check_output([str(runner), "--style", str(path)], text=True).strip()
    if actual != expected:
        raise SystemExit(f"Incorrect display model for {path.name}: {actual!r}")
    labels = subprocess.check_output([str(runner), "--headless", str(path)], text=True).splitlines()
    if labels != ["0", "1", "2"] or sha256(runner.read_bytes()).hexdigest() != identity:
        raise SystemExit(f"Incorrect counter or changed runner for {path.name}: {labels!r}")
    print(f"PASS {path.name}: {actual}; {labels}")


print(f"Runner SHA-256: {identity}")
for variant, expected in styles.items():
    check(fixtures / f"styled-{variant}.apk", expected)
with TemporaryDirectory() as directory:
    # Swap the name, not the contents. The display must follow DEX, not the filename.
    renamed = Path(directory) / "styled-a.apk"
    renamed.write_bytes((fixtures / "styled-b.apk").read_bytes())
    check(renamed, styles["b"])

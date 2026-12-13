"""Prove identical DEX produces two layouts, with controls changing only their own team."""
from hashlib import sha256
from pathlib import Path
import subprocess
from sys import argv
from tempfile import TemporaryDirectory
from zipfile import ZipFile

runner, fixture = map(lambda item: Path(item).resolve(), argv[1:])
a, b = (fixture / f"score-{x}.apk" for x in "ab")
identity = sha256(runner.read_bytes()).hexdigest()
with ZipFile(a) as left, ZipFile(b) as right:
    assert left.read("classes.dex") == right.read("classes.dex")
    assert left.read("res/raw/board.txt") != right.read("res/raw/board.txt")
    print("Same DEX SHA-256:", sha256(left.read("classes.dex")).hexdigest())

expected_a = ["Match scoreboard|131d30|24|18", "Blue team|29466f|e9f2ff|36|+1:1|-1:-1",
              "Gold team|745219|fff2cb|36|+1:1|-1:-1", "0 0", "1 0", "0 0", "0 1", "0 0"]
expected_b = ["Away and home|e6f3ea|36|14", "Away team|612d57|fdebfa|32|-2:-2|+2:2",
              "Home team|174a36|e6fff1|42|-1:-1|+3:3", "10 5", "8 5", "10 5", "10 4", "10 7"]


def check(path, want):
    proc = subprocess.run([str(runner), "--board", str(path)], check=True, capture_output=True, text=True)
    lines = [line.strip() for line in proc.stdout.splitlines()]
    assert lines == want, lines
    assert sha256(runner.read_bytes()).hexdigest() == identity
    print(f"PASS {path.name}: {lines}")


print("Same runner SHA-256:", identity)
check(a, expected_a)
check(b, expected_b)
with TemporaryDirectory() as temp:
    renamed = Path(temp) / a.name
    renamed.write_bytes(b.read_bytes())
    check(renamed, expected_b)

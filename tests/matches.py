"""Two different match resources, one runner and one identical scoring DEX."""
from hashlib import sha256
from pathlib import Path
import subprocess
from sys import argv
from tempfile import TemporaryDirectory
from zipfile import ZipFile

runner = Path(argv[1]).resolve()
folder = Path(argv[2]).resolve()
a, b = [folder / f"score-match-{v}.apk" for v in "ab"]
identity = sha256(runner.read_bytes()).hexdigest()
with ZipFile(a) as one, ZipFile(b) as two:
    assert one.read("classes.dex") == two.read("classes.dex")
    assert one.read("res/raw/board.txt") != two.read("res/raw/board.txt")
    print("Identical DEX:", sha256(one.read("classes.dex")).hexdigest())

end_a = "3/3 0 0 | 1:2:2 | 0:0:0 | 0:0:0"
end_b = "2/2 3 0 | 3:4:2 | 3:0:1"
want_a = ["0/3 0 0", "0/3 2 0", "0/3 1 0", "0/3 1 2", "1/3 0 0 | 1:2:2", "2/3 0 0 | 1:2:2 | 0:0:0"] + [end_a]*3 + ["0/3 0 0"]
want_b = ["0/2 0 0", "0/2 0 0", "0/2 3 0", "0/2 3 4", "1/2 0 0 | 3:4:2"] + [end_b]*3 + ["0/2 0 0"]


def check(path, expected):
    got = subprocess.check_output([str(runner), "--match", str(path)], text=True).splitlines()
    assert got == expected, got
    assert sha256(runner.read_bytes()).hexdigest() == identity
    print("PASS", path.name, "clamp, team isolation, win/draw/history, round cap, lockout and restart")


check(a, want_a)
check(b, want_b)
with TemporaryDirectory() as temp:
    renamed = Path(temp) / a.name
    renamed.write_bytes(b.read_bytes())
    check(renamed, want_b)

"""Join aapt2's manifest/resources with d8's DEX before alignment/signing."""
from pathlib import Path
from sys import argv
from zipfile import ZIP_STORED, ZipFile, ZipInfo

root = Path(argv[1])
with ZipFile(root / "manifest.apk") as base, ZipFile(root / "unsigned.apk", "w") as result:
    # The P0 loader only reads a stored first entry after whole-APK admission.
    result.writestr(ZipInfo("classes.dex"), (root / "dex/classes.dex").read_bytes(), ZIP_STORED)
    for name in sorted(base.namelist()):
        result.writestr(ZipInfo(name), base.read(name), ZIP_STORED)

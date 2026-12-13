"""Build-time allowlist, only from this project's signed fixture builds."""
from hashlib import sha256
from pathlib import Path
import re
import subprocess
import os

sdk = Path(os.environ["ANDROID_SDK_ROOT"])
# Read the effective MAIN/LAUNCHER activity from the packaged APK, not a hand-written name.
aapt = sdk / "build-tools/35.0.0/aapt2"
root = Path("out/fixtures")
rows = []
for name in ("a", "b", "unsupported", "styled-a", "styled-b", "score-a", "score-b", "score-match-a", "score-match-b"):
    apk = root / (name + ".apk")
    badging = subprocess.run([str(aapt), "dump", "badging", str(apk)], check=True,
                             text=True, stdout=subprocess.PIPE).stdout
    activity = re.findall(r"^launchable-activity: name='([\w.]+)'", badging, re.M)
    if len(activity) != 1 or not re.fullmatch(r"[A-Za-z0-9_.]+", activity[0]):
        raise ValueError(f"{apk}: expected one launcher activity")
    if re.search(r"^uses-permission(?:-|:)", badging, re.M):
        raise ValueError(f"{apk}: unexpectedly requests permissions")
    descriptor = "L" + activity[0].replace(".", "/") + ";"
    rows.append((apk.name, sha256(apk.read_bytes()).hexdigest(), descriptor))
(root / "sha256.txt").write_text("".join(f"{digest}  {name}\n" for name, digest, _ in rows), encoding="ascii")
(root / "approved_fixtures.hpp").write_text(
    "#pragma once\n#include <string_view>\n"
    "struct ApprovedFixture { std::string_view sha256, launcher; };\n"
    "inline constexpr ApprovedFixture kApprovedFixtures[] = {\n" +
    "".join(f'    {{\"{digest}\", \"{descriptor}\"}},\n' for _, digest, descriptor in rows) + "};\n",
    encoding="ascii")

"""Admission of the one pinned owned APK as data. This does not launch it."""
from dataclasses import dataclass
from hashlib import sha256
from pathlib import Path
import re
import subprocess
from tempfile import TemporaryDirectory

from preflight import inspect, Unsupported

EXPECTED_SHA256 = '73555f8720bf35a28b1f90d59722df6314094f5d2548050cef70c8548f22fa33'
EXPECTED_SIGNER = '3ff3752ac93e8a4b1f1be9b117f36afc717e1d4a8e8c4b680500057aa8a19d4d'
PACKAGE = 'org.owned.daybook'
ACTIVITY = PACKAGE + '.DaybookActivity'
CAP = 256 * 1024
OWNED_FIXTURES = {
    EXPECTED_SHA256: (EXPECTED_SIGNER, PACKAGE, ACTIVITY),
    '46d7a341c1c3291e016193981b0f9ff7379b1cf2b18586facc992ee161cf5e91': (
        'b424b7666ed121758e572618ead1271ad9005b0c8c0ed00ec9d8a69b4214f234',
        'org.owned.board', 'org.owned.board.BoardActivity'),
}


@dataclass(frozen=True)
class OwnedAdmission:
    digest: str
    signer: str
    package: str
    activity: str
    apk_bytes: bytes


def admit(path, apksigner, *, adapter=False):
    with Path(path).open('rb') as source:
        contents = source.read(CAP + 1)
    digest=sha256(contents).hexdigest()
    if not 0 < len(contents) <= CAP or digest not in OWNED_FIXTURES:
        raise Unsupported('not an exact pinned owned fixture')
    signer, package, activity = OWNED_FIXTURES[digest]
    # Verify the bytes already read and pinned, never reopen the source path.
    with TemporaryDirectory(prefix='apkbridge-owned-only-') as directory:
        snapshot = Path(directory) / 'owned.apk'
        snapshot.write_bytes(contents)
        signer_command = apksigner if isinstance(apksigner, tuple) else (apksigner,)
        outcome = subprocess.run([*(str(Path(a).resolve(strict=True)) if i == 0 else str(a) for i,a in enumerate(signer_command)),
                                  *([] if adapter else ['verify', '--verbose', '--print-certs']), str(snapshot)],
                                 capture_output=True, encoding='utf-8', timeout=12)
        if adapter:
            verified=outcome.stdout.splitlines()==[signer]
        else:
            signers = re.findall(r'^Signer #\d+ certificate SHA-256 digest: ([0-9a-f]{64})$', outcome.stdout, re.M)
            verified=(signers==[signer] and 'Verified using v2 scheme (APK Signature Scheme v2): true' in outcome.stdout.splitlines())
        if outcome.returncode or not verified:raise Unsupported('owned fixture did not verify with expected v2 signer')
        metadata = inspect(snapshot)
    if (metadata['package'], metadata['launcher_candidates'], metadata['dex_entries'],
        metadata['native_code_present']) != (package, [activity], ['classes.dex'], False):
        raise Unsupported('owned fixture metadata does not match the reviewed fixture')
    return OwnedAdmission(digest, signer, package, activity, contents)

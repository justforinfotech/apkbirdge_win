#!/usr/bin/env bash
set -euo pipefail
p=out/fixtures/fresh-wasm-test
mkdir -p "$p/classes" "$p/dex"
export PATH="$JAVA_HOME/bin:$PATH"
bt="$ANDROID_SDK_ROOT/build-tools/35.0.0"
jar="$ANDROID_SDK_ROOT/platforms/android-35/android.jar"
printf '%s\n' 'package org.apkbridge.fixture;' 'final class Step { static int next(int n) { return n + 7; } static int start() { return 10; } static String title() { return "Owned trail counter"; } static String button() { return "Advance by seven"; } }' > "$p/Step.java"
# The original Android Activity also uses those exact UI and state methods.
python3 - "$p" <<'PYFIXTURE'
from pathlib import Path
import sys
p=Path(sys.argv[1]); source=Path('fixtures/src/org/apkbridge/fixture/CounterActivity.java').read_text()
source=source.replace('super.onCreate(state);','super.onCreate(state); setTitle(Step.title()); count = Step.start();')
source=source.replace('label.setText("0");','label.setText(Integer.toString(count));').replace('button.setText("Add");','button.setText(Step.button());')
(p/'CounterActivity.java').write_text(source)
PYFIXTURE
javac --release 8 -classpath "$jar" -d "$p/classes" "$p/CounterActivity.java" "$p/Step.java"
"$bt/d8" --release --min-api 23 --lib "$jar" --output "$p/dex" "$p/classes/org/apkbridge/fixture/"*.class
"$bt/aapt2" link -I "$jar" --manifest fixtures/AndroidManifest.xml -o "$p/manifest.apk"
python3 fixtures/package.py "$p"
# Add an original, inert asset before alignment and signing. The total APK is
# larger than 256 KiB, but its stored DEX is identical to the small fixture.
python3 - "$p/unsigned.apk" <<'PYASSET'
import sys
from zipfile import ZipFile, ZIP_STORED
with ZipFile(sys.argv[1], 'a', compression=ZIP_STORED) as apk:
    apk.writestr('assets/owned-test-data.bin', bytes(512 * 1024))
PYASSET
"$bt/zipalign" -f -P 16 4 "$p/unsigned.apk" "$p/aligned.apk"
"$bt/apksigner" sign --ks out/fixtures/test-keystore.p12 --ks-pass pass:fixture-only --key-pass pass:fixture-only \
  --v4-signing-enabled false --out out/fixtures/wasm-owned-fresh.apk "$p/aligned.apk"
"$bt/apksigner" verify out/fixtures/wasm-owned-fresh.apk

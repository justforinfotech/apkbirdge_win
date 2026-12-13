#!/usr/bin/env bash
set -euo pipefail
p=out/fixtures/fresh-wasm-test
mkdir -p "$p/classes" "$p/dex"
export PATH="$JAVA_HOME/bin:$PATH"
bt="$ANDROID_SDK_ROOT/build-tools/35.0.0"
jar="$ANDROID_SDK_ROOT/platforms/android-35/android.jar"
printf '%s\n' 'package org.apkbridge.fixture;' 'final class Step { static int next(int n) { return n + 7; } }' > "$p/Step.java"
javac --release 8 -classpath "$jar" -d "$p/classes" fixtures/src/org/apkbridge/fixture/CounterActivity.java "$p/Step.java"
"$bt/d8" --release --min-api 23 --lib "$jar" --output "$p/dex" "$p/classes/org/apkbridge/fixture/"*.class
"$bt/aapt2" link -I "$jar" --manifest fixtures/AndroidManifest.xml -o "$p/manifest.apk"
python3 fixtures/package.py "$p"
"$bt/zipalign" -f -P 16 4 "$p/unsigned.apk" "$p/aligned.apk"
"$bt/apksigner" sign --ks out/fixtures/test-keystore.p12 --ks-pass pass:fixture-only --key-pass pass:fixture-only \
  --v4-signing-enabled false --out out/fixtures/wasm-owned-fresh.apk "$p/aligned.apk"
"$bt/apksigner" verify out/fixtures/wasm-owned-fresh.apk

#!/usr/bin/env bash
# Run on Linux with SDK Platform 35 revision 2, Build Tools 35.0.0 and JDK 17.
set -euo pipefail
cd -- "$(dirname -- "$0")/.."
: "${ANDROID_SDK_ROOT:?Set ANDROID_SDK_ROOT to your Android SDK}" "${JAVA_HOME:?Set JAVA_HOME to your JDK 17}"
export PATH="$JAVA_HOME/bin:$PATH"
TOOLS="$ANDROID_SDK_ROOT/build-tools/35.0.0"
PLATFORM="$ANDROID_SDK_ROOT/platforms/android-35"
grep -q '^Pkg.Revision=35\.0\.0$' "$TOOLS/source.properties"
grep -q '^Pkg.Revision=2$' "$PLATFORM/source.properties"
[[ $(javac -version 2>&1) == 'javac 17.'* ]]
mkdir -p out/fixtures
# A local throwaway signing key, used only for the self-authored test APKs.
KEY=out/fixtures/test-keystore.p12
if [[ ! -e "$KEY" ]]; then
    (umask 077; keytool -genkeypair -keystore "$KEY" -storetype PKCS12 \
        -storepass fixture-only -keypass fixture-only -alias fixture \
        -dname 'CN=APKBridge P0 Fixture' -keyalg RSA -keysize 2048 -validity 3650)
fi
for name in a b unsupported styled-a styled-b score-a score-b score-match-a score-match-b; do
    temp="out/fixtures/$name-build"
    rm -rf -- "$temp"
    mkdir -p "$temp/classes" "$temp/dex"
    if [[ "$name" == score-* ]]; then
        mode=${name#score-}
        "$TOOLS/aapt2" compile --dir "fixtures/score/$mode" -o "$temp/resources.zip"
        "$TOOLS/aapt2" link -I "$PLATFORM/android.jar" --manifest fixtures/AndroidManifest.xml \
            --java "$temp" -o "$temp/manifest.apk" "$temp/resources.zip"
        javac --release 8 -classpath "$PLATFORM/android.jar" -d "$temp/classes" \
            fixtures/score/src/org/apkbridge/fixture/*.java "$temp/org/apkbridge/fixture/R.java"
        mapfile -t classes < <(find "$temp/classes" -name '*.class' | sort)
        "$TOOLS/d8" --release --min-api 23 --lib "$PLATFORM/android.jar" --output "$temp/dex" "${classes[@]}"
    else
    case "$name" in
        a|styled-a|styled-b) expr='n + 1';;
        b) expr='n + 2';;
        unsupported) expr='Math.abs(n + 1)';;
    esac
    printf '%s\n' 'package org.apkbridge.fixture;' "final class Step { static int next(int n) { return $expr; } }" > "$temp/Step.java"
    activity=fixtures/src/org/apkbridge/fixture/CounterActivity.java
    if [[ "$name" == styled-* ]]; then
        # Each APK carries the calls and values as executable DEX, not in the allowlist.
        sed -e "/setContentView(layout)/e cat fixtures/styles/$name.java.inc" "$activity" > "$temp/CounterActivity.java"
        activity="$temp/CounterActivity.java"
    fi
    javac --release 8 -classpath "$PLATFORM/android.jar" -d "$temp/classes" \
        "$activity" "$temp/Step.java"
    "$TOOLS/d8" --release --min-api 23 --lib "$PLATFORM/android.jar" --output "$temp/dex" \
        "$temp/classes/org/apkbridge/fixture/CounterActivity.class" "$temp/classes/org/apkbridge/fixture/Step.class"
    "$TOOLS/aapt2" link -I "$PLATFORM/android.jar" --manifest fixtures/AndroidManifest.xml -o "$temp/manifest.apk"
    fi
    python3 fixtures/package.py "$temp"
    "$TOOLS/zipalign" -f -P 16 4 "$temp/unsigned.apk" "$temp/aligned.apk"
    "$TOOLS/apksigner" sign --ks "$KEY" --ks-pass pass:fixture-only --key-pass pass:fixture-only \
        --v4-signing-enabled false --out "out/fixtures/$name.apk" "$temp/aligned.apk"
    "$TOOLS/apksigner" verify --verbose "out/fixtures/$name.apk"
    "$TOOLS/zipalign" -c -P 16 4 "out/fixtures/$name.apk"
done
python3 fixtures/approve.py

#!/usr/bin/env bash
set -euo pipefail
cd -- "$(dirname -- "$0")/.."
: "${ANDROID_SDK_ROOT:?}" "${JAVA_HOME:?}"
export PATH="$JAVA_HOME/bin:$PATH"
ANALYZER="$ANDROID_SDK_ROOT/cmdline-tools/19.0/bin/apkanalyzer"
for name in a b unsupported styled-a styled-b; do
    apk="out/fixtures/$name.apk"
    [[ $("$ANALYZER" dex list "$apk") == classes.dex ]]
    "$ANALYZER" manifest print "$apk" > "out/fixtures/$name-manifest.xml"
    for class in CounterActivity Step; do
        "$ANALYZER" dex code --class "org.apkbridge.fixture.$class" "$apk"
    done > "out/fixtures/$name-code.txt"
done

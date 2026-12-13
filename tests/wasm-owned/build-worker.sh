#!/usr/bin/env bash
# Reproduce the freestanding worker. Use Zig 0.15.2; no libc or WASI.
set -euo pipefail
cd "$(dirname "$0")"
: "${ZIG:=zig}"
"$ZIG" cc -target wasm32-freestanding -O2 -nostdlib -Wl,--no-entry -Wl,-z,stack-size=65536 \
  -Wl,--export=input -Wl,--export=run -Wl,--export=text_output -Wl,--export-memory \
  -Wl,--initial-memory=393216 -Wl,--max-memory=393216 worker.c -o worker.wasm

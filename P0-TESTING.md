# APKBridge P0: build and test

This is an offline, fixture-only prototype. It is not a general Android runtime or a sandbox. Use only these locally built test APKs. Keep the executable and its matching APKs together: rebuilding or signing the APKs again can change the admission hashes.

## Build the Android fixtures

On Linux or WSL, install JDK 17, Python 3 and these Android SDK packages: `platforms;android-35` revision 2, `build-tools;35.0.0`, `cmdline-tools;19.0`. Set `ANDROID_SDK_ROOT` and `JAVA_HOME`, then run:

```bash
./fixtures/build.sh
./fixtures/inspect.sh
(cd out/fixtures && sha256sum -c sha256.txt)
```

The result is two offline counter APKs and a third signed APK that intentionally calls an unsupported method. The signing key is local test material in the ignored `out/` directory. Do not reuse it. The build reads the launcher from the packaged manifest and generates the runner's admission header. The stored first ZIP entry is `classes.dex`; the loader accepts only the exact APK hashes from this fixture build. The hash only gates admission, and the embedded DEX supplies counter behavior.

To confirm real Android behavior if a test phone is available, install and test A, then uninstall it before installing B: the two alternatives share the package name. This step has not yet been run.

## Build and run the shared engine

On Linux with a C++20 compiler:

```bash
cmake -S . -B build/linux -DCMAKE_BUILD_TYPE=Release
cmake --build build/linux
python3 tests/headless.py build/linux/apkbridge out/fixtures
```

On Windows, copy the source tree plus the generated `out/fixtures/approved_fixtures.hpp` and the three matching APKs to a Windows x64 desktop, or use the separately prepared test bundle. To build from source, use PowerShell with CMake and Visual Studio 2022 C++ tools:

```powershell
cmake -S . -B build/windows -G "Visual Studio 17 2022" -A x64
cmake --build build/windows --config Release
py -3 tests/headless.py build/windows/Release/apkbridge.exe out/fixtures
```

## Windows correctness: real button

Use an interactive, unlocked Windows x64 desktop. The examples below assume the prepared bundle layout (`bin`, `fixtures`, `tests`). For a source build, replace `bin` with `build/windows/Release` and `fixtures` with `out/fixtures` in the commands.

```powershell
py -3 tests/headless.py .\bin\apkbridge.exe .\fixtures
Get-FileHash .\bin\apkbridge.exe -Algorithm SHA256
.\bin\apkbridge.exe .\fixtures\a.apk --trace-clicks
```

1. Verify the label starts at `0`; click the actual **Add** button twice with the mouse. Verify `1`, then `2`, and save the console lines showing `WM_COMMAND BN_CLICKED` followed by the DEX result and label. Close and relaunch A to verify it resets to `0`.
2. Repeat with `.\bin\apkbridge.exe .\fixtures\b.apk --trace-clicks`. Verify `0`, `2`, `4`, then `0` again on relaunch. Hash the executable again to show it has not changed.
3. Do not substitute a posted `WM_COMMAND` or a direct listener call for the real input path. Record a failure and stop if either sequence or reset is wrong. No performance run counts until these checks pass.

## Windows measurements

Use the same x64 desktop and release binaries, with no extra workload or overlay. Record the CPU, RAM, storage and Windows build. The warm harness runs a warmup plus 30 fresh process starts separately for each APK and for each comparable native baseline. The readiness event follows first paint with the button armed; QPC measures its observation as a proxy, not a claim about presentation to screen. The harness samples `PrivateUsage` five seconds after readiness as private committed bytes and records working set separately. The 29th sorted time is nearest-rank p95 for 30 attempts. A failed or missing sample is recorded and prevents the harness from reporting passing gates. The memory gate uses the maximum observed 5-second sample for each APK.

```powershell
py -3 tests/windows_bench.py --bin-dir .\bin --fixtures .\fixtures --output warm.jsonl --host-note "CPU; RAM; storage; Windows build"
```

For a first-post-reboot observation, reboot before the run without opening the APK or executable. Record one case each time, with separate reboots and output files. These samples are separate from warm-run statistics.

```powershell
py -3 tests/windows_bench.py --bin-dir .\bin --fixtures .\fixtures --output cold-apk-a.jsonl --host-note "CPU; RAM; storage; Windows build" --cold-first-case apk-a
```

`apk-b`, `native-a` and `native-b` are the other cold case names. Save the raw JSONL files. Stop or re-scope if correctness fails, startup p95 exceeds 500 ms or 5-second private commit exceeds 50 MiB. These are targets, not results. See `evidence/` for the local Linux checks and built-DEX inspection. Native Windows correctness and performance have not been run.

References: [DEX format](https://source.android.com/docs/core/runtime/dex-format), [Dalvik bytecode](https://source.android.com/docs/core/runtime/dalvik-bytecode), [Win32 BN_CLICKED](https://learn.microsoft.com/en-us/windows/win32/controls/bn-clicked), [QueryPerformanceCounter](https://learn.microsoft.com/en-us/windows/win32/api/profileapi/nf-profileapi-queryperformancecounter) and [PROCESS_MEMORY_COUNTERS_EX](https://learn.microsoft.com/en-us/windows/win32/api/psapi/ns-psapi-process_memory_counters_ex).

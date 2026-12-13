# apkbridge: P0 prototype plan

## Goal

Prove that one unchanged Windows x64 executable can open two real, self-authored Android APKs and execute their embedded DEX behavior, without a guest OS, a virtual machine, a full-device emulator, or an Android installation on Windows. A small bytecode interpreter is in scope. This is a plan, not a working prototype or a general Android-compatibility claim.

## Fixtures and runner

- Build two versions of a small Java Android app with one Activity, a counter label and a button. Both start at zero. Two clicks produce `0 → 1 → 2` in fixture A and `0 → 2 → 4` in fixture B. Use a programmatic UI and no accounts, network, permissions, JNI, or third-party app code.
- Pin the build tools and use APK Analyzer to inspect the fixture APKs, identify `classes.dex` and the launcher Activity, and inventory the instructions and calls needed for this example. The runner only needs the fixture's DEX subset and Android API calls. For P0, launcher metadata can be generated at build time from the manifest and bound to an approved fixture hash. General manifest and resource support is out of scope.
- Use native C++ and Win32 for the runner. Map the fixture's label and button calls onto Win32 controls, and route the button notification back into the DEX listener. The counter logic must come from the APK, not from the Windows runner. Use the exact same runner binary for A and B without rebuilding it.
- Accept only approved, self-authored fixtures. Stop with a clear error on unapproved inputs, parse failures, unsupported instructions, or unsupported API calls. This is not a sandbox for untrusted code. Third-party APKs, production accounts, private services, and broad Android framework support are outside P0.

## Milestones

1. Build both fixtures and document their expected behavior. Check reference behavior on a physical Android device if available. Prepare a simple native Win32 comparison app with equivalent controls.
2. Execute both fixtures' counter logic headlessly through the same DEX runner.
3. Connect the Win32 button and label and verify both two-click sequences without rebuilding the runner. A native-only reimplementation is a performance baseline, not proof of APK execution.
4. Measure startup and memory before deciding whether to continue.

## Measures and stop criteria

On one documented Windows x64 machine, measure 30 fresh process starts in release builds and compare with the simple Win32 baseline. Report median and p95 elapsed time from just before launch to first paint with click handling armed, using that signal as a readiness proxy. Separate first post-reboot launch from runs with a warm OS cache. Record the host, fixture and runner revisions, and any failed starts. Measure private committed memory for the runner process five seconds after readiness; report working set separately if collected.

Proposed gates: startup p95 at or below **500 ms** and idle private committed memory at or below **50 MiB**. These are test targets, not results. Timebox P0 to **two engineering days**. If either counter test fails or a performance target is missed, report the first blocker and any measurements obtained before expanding scope.

## References

- Android Open Source Project: [DEX format](https://source.android.com/docs/core/runtime/dex-format), [Dalvik bytecode](https://source.android.com/docs/core/runtime/dalvik-bytecode)
- Android Developers: [APK Analyzer](https://developer.android.com/tools/apkanalyzer)
- Microsoft: [Win32 button notification](https://learn.microsoft.com/en-us/windows/win32/controls/bn-clicked), [QueryPerformanceCounter](https://learn.microsoft.com/en-us/windows/win32/api/profileapi/nf-profileapi-queryperformancecounter), [process memory counters](https://learn.microsoft.com/en-us/windows/win32/api/psapi/ns-psapi-process_memory_counters_ex)

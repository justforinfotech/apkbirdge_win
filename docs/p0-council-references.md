# P0 council references

Primary documentation used to check the [council review](p0-council-review.md). These sources describe formats, tools and platform behavior. They do not verify this prototype, its scope decisions, or its performance targets.

## Android

- **Android Open Source Project, [Dalvik executable format](https://source.android.com/docs/core/runtime/dex-format).** Specifies the DEX file structure, headers, and sections. Use it to check the exact DEX version and structures present in the fixtures.
- **Android Open Source Project, [Dalvik bytecode format](https://source.android.com/docs/core/runtime/dalvik-bytecode).** Specifies the register-based execution model and instruction semantics. Use it to check the opcodes emitted by the pinned fixture builds.
- **Android Developers, [APK Analyzer command-line documentation](https://developer.android.com/tools/apkanalyzer).** Documents manifest printing, APK and DEX inspection, and disassembly of selected classes or methods. It does not automatically prove runtime reachability.
- **Android Open Source Project, [Android runtime and Dalvik](https://source.android.com/docs/core/runtime).** Describes ART as a managed runtime that executes DEX. It is not a reference for a complete Windows-hosted Android UI or an Android framework port.
- **Android Open Source Project, [Application Sandbox](https://source.android.com/docs/security/app-sandbox).** Describes the Android app isolation boundary, including its per-app UID and Linux kernel enforcement. A fixture allowlist is not an equivalent boundary.

## Windows

- **Microsoft Learn, [BN_CLICKED notification](https://learn.microsoft.com/en-us/windows/win32/controls/bn-clicked).** The button's parent receives the click notification via `WM_COMMAND`. This documents the Win32 leg of the planned end-to-end test, not its DEX callback or label update.
- **Microsoft Learn, [Acquiring high-resolution time stamps](https://learn.microsoft.com/en-us/windows/win32/sysinfo/acquiring-high-resolution-time-stamps).** Explains using `QueryPerformanceCounter` for local elapsed intervals. [QueryPerformanceCounter API reference](https://learn.microsoft.com/en-us/windows/win32/api/profileapi/nf-profileapi-queryperformancecounter) gives the API contract. The first-paint-plus-input-armed signal is a project-defined proxy.
- **Microsoft Learn, [PROCESS_MEMORY_COUNTERS_EX](https://learn.microsoft.com/en-us/windows/win32/api/psapi/ns-psapi-process_memory_counters_ex).** Defines `PrivateUsage` as process commit charge in bytes and `WorkingSetSize` as current working set in bytes. The +5-second sampling point and 50 MiB target are project choices.

The QPC API reference is also listed in the [original P0 plan](../README.md). The other links above are the primary sources recorded for the council cross-check. No claim is made about what any individual reviewer browsed.

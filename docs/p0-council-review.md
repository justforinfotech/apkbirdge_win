# P0 council review

**13 December 2026 · Advisory review, not a test report**

The council recommends a conditional **go** for the two-engineering-day experiment in the [P0 plan](../README.md). Keep the Windows x64 runner small: execute only the DEX subset needed by self-authored fixtures and map their few UI calls to native Win32 controls. Defer an ART port and general Android app support. The review did not build fixtures or a runner, run tests, or collect benchmarks.

## What the five rounds changed

Claude Haiku 5.5 (via Duck.ai), Gemini and ChatGPT each responded in all five rounds. The points below summarize their advice, not independent experimental evidence.

### 1. Choose the smallest experiment

Start with a narrow DEX interpreter and a small fixture-specific Android API shim, not an ART port. The reviewers identified three main risks: the emitted instructions and calls may be broader than the Java code suggests; a runner could appear to pass by hardcoding the expected counter; and a startup measurement could look better than the actual experience if it omits failures or stops before the window is ready.

### 2. Separate inventory, execution and rejection

Pin the Android build tools and inspect the generated APKs and DEX. Use [APK Analyzer](p0-council-references.md#android) to inspect the manifest, DEX entries and selected methods; document the instructions and calls reachable along the tested paths. Disassembly is an inventory, not proof that those paths execute. Even a small source-level choice such as `StringBuilder` can add calls; base scope on the emitted bytecode, not a Java coding rule. The reviewers clarified that ART executes DEX and does not supply the additional Android framework or Windows UI work this prototype needs.

### 3. Try to disprove the A/B result

- Record one runner executable hash. Run both approved APKs through the same loading, parsing, interpreter and UI-binding code; do not rebuild or choose counter behavior by file name, hash, metadata or fixture identity. An allowlist can admit a fixture. Its counter behavior must come from DEX.
- Prove the behavior headlessly before wiring the UI. Then use a real click on the Win32 button and trace the resulting `BN_CLICKED` notification via `WM_COMMAND` through the DEX callback and back to the label. Verify two clicks give `0 → 1 → 2` for A and `0 → 2 → 4` for B, and that a fresh launch starts at zero. Calling the listener or injecting `WM_COMMAND` alone does not test the button path.
- Include a valid, self-authored negative fixture that is admitted, parses, and reaches an intentionally unsupported instruction or API. Check that it stops and reports that specific reason. Rejecting an unapproved hash or malformed file is a different test. A blinded third positive variant was discussed and left optional; it does not replace the negative fixture.

### 4. Define the measurements before running them

- Run 30 fresh release-process starts **per positive APK** on the same documented Windows x64 host. Use a comparable native Win32 control app with the same harness. Record the Windows build, hardware, runner and fixture revisions, and cache conditions. Keep the initial post-reboot launch separate from the ordinary fresh-process series.
- Use `QueryPerformanceCounter` just before launch through a first-paint signal with input handling armed. Label it a readiness proxy. Report median and p95 separately for A and B; nearest-rank p95 of 30 complete starts is the 29th sorted time. Record every failed or missing readiness signal and do not claim a pass from the successful subset alone.
- Sample the whole runner process's `PrivateUsage` five seconds after readiness. It is private committed memory; report working set separately if collected. The plan's targets remain **p95 ≤ 500 ms** and **idle private commit ≤ 50 MiB**. Neither is a measured result.

### 5. Keep the go/no-go decision narrow

The reviewers backed proceeding with the fixture-only experiment, not a wider runtime. Stop or re-scope at the first blocker if the headless proof cannot support the UI work, correctness or performance misses its gates, or the two-day timebox expires. Record the blocker and any measurements already obtained before expanding scope.

## What this does not establish

No support for arbitrary APKs, general Android app compatibility or isolation for untrusted code is claimed. P0 stays on original offline fixtures, with no third-party APKs, private services, production accounts or security-control bypass. Even a full pass would establish compatibility only for the tested fixtures and host. The committed [P0 plan](../README.md) remains the baseline; this note records council recommendations and does not change it.

[Primary references and what they verify](p0-council-references.md)

# Windows x64 launcher build

The workflow in `.github/workflows/build-windows-exe.yml` builds the Windows EXE and creates one downloadable artifact, `apkbridge-windows-x64`, on its run page. Download the entire artifact, extract it and double-click `APKBridge-Launcher.exe`. See `START-HERE.txt` for the mouse-only test. No Python is needed to use the artifact.

The Linux prep job generates the fixture APKs and the allowlist header together; the Windows job builds against that header and includes the corresponding APKs in the same artifact. It supplies a fresh, local test signing key on every run and does not upload it. Do not mix sample APKs between runs: their whole-file hashes can differ. The unsupported-API fixture is used by the automated headless test but is not shipped to the user-facing bundle.

The Windows job checks both sequences, renamed B, an admitted-but-unsupported control, and the hash gate on its runner executable in headless mode. A passing Actions build is not an interactive Windows test or a benchmark. Verify the file picker, real button clicks, persistence and removal on Windows x64 separately before merging. Build and test changes remain on their review branch until approved.

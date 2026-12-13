"""Measure native Win32 readiness and process private commit on a Windows x64 desktop."""
import argparse
import ctypes as C
from ctypes import wintypes as W
from hashlib import sha256
import json
import math
import os
from pathlib import Path
import platform
import statistics
import subprocess
import time
from uuid import uuid4


class MemoryCounters(C.Structure):
    _fields_ = [("cb", W.DWORD), ("PageFaultCount", W.DWORD)] + [
        (name, C.c_size_t) for name in (
            "PeakWorkingSetSize", "WorkingSetSize", "QuotaPeakPagedPoolUsage", "QuotaPagedPoolUsage",
            "QuotaPeakNonPagedPoolUsage", "QuotaNonPagedPoolUsage", "PagefileUsage",
            "PeakPagefileUsage", "PrivateUsage",
        )
    ]


def win_apis():
    if os.name != "nt" or platform.machine().upper() not in ("AMD64", "X86_64") or C.sizeof(C.c_void_p) != 8:
        raise SystemExit("Run this harness in 64-bit Python on a Windows x64 interactive desktop.")
    k = C.WinDLL("kernel32", use_last_error=True)
    p = C.WinDLL("psapi", use_last_error=True)
    k.CreateEventW.argtypes = (C.c_void_p, W.BOOL, W.BOOL, W.LPCWSTR)
    k.CreateEventW.restype = W.HANDLE
    k.CloseHandle.argtypes = (W.HANDLE,)
    k.CloseHandle.restype = W.BOOL
    k.WaitForSingleObject.argtypes = (W.HANDLE, W.DWORD)
    k.WaitForSingleObject.restype = W.DWORD
    k.OpenProcess.argtypes = (W.DWORD, W.BOOL, W.DWORD)
    k.OpenProcess.restype = W.HANDLE
    p.GetProcessMemoryInfo.argtypes = (W.HANDLE, C.POINTER(MemoryCounters), W.DWORD)
    p.GetProcessMemoryInfo.restype = W.BOOL
    return k, p


def measure(k, p, exe, argument, case, trial, mode):
    event_name = "Local\\apkbridge-ready-" + uuid4().hex
    row = {"case": case, "trial": trial, "mode": mode}
    child = None
    event = k.CreateEventW(None, True, False, event_name)
    if not event:
        row["error"] = f"CreateEventW failed: {C.get_last_error()}"
        return row
    try:
        # perf_counter_ns is backed by QueryPerformanceCounter on Windows.
        start = time.perf_counter_ns()
        child = subprocess.Popen([str(exe), argument, "--ready-event", event_name],
                                 stdout=subprocess.DEVNULL, stderr=subprocess.PIPE)
        deadline = start + 5_000_000_000
        while True:
            rc = k.WaitForSingleObject(event, 10)
            observed = time.perf_counter_ns()
            if rc == 0:
                break
            if rc != 258:
                raise C.WinError(C.get_last_error())
            if child.poll() is not None:
                raise RuntimeError(f"exited before readiness: {child.returncode}")
            if observed >= deadline:
                raise TimeoutError("no readiness signal within 5 seconds")
        if child.poll() is not None:
            raise RuntimeError("child exited at readiness")
        row["startup_ms"] = (observed - start) / 1_000_000
        sample = observed + 5_000_000_000
        time.sleep(max(0, sample - time.perf_counter_ns()) / 1_000_000_000)
        if child.poll() is not None:
            raise RuntimeError("child exited before memory sample")
        handle = k.OpenProcess(0x0400 | 0x0010, False, child.pid)  # QUERY_INFORMATION | VM_READ
        if not handle:
            raise C.WinError(C.get_last_error())
        try:
            mem = MemoryCounters()
            mem.cb = C.sizeof(mem)
            if not p.GetProcessMemoryInfo(handle, C.byref(mem), mem.cb):
                raise C.WinError(C.get_last_error())
            row["sample_ms_after_readiness"] = (time.perf_counter_ns() - observed) / 1_000_000
            row["private_commit_bytes"] = mem.PrivateUsage
            row["working_set_bytes"] = mem.WorkingSetSize
        finally:
            k.CloseHandle(handle)
    except (OSError, RuntimeError) as exc:
        row["error"] = str(exc)
    finally:
        if child is not None:
            if child.poll() is None:
                try:
                    child.terminate()
                except ProcessLookupError:
                    pass
            _, err = child.communicate(timeout=5)
            if err:
                row["stderr"] = err.decode("utf-8", errors="replace").strip()
        k.CloseHandle(event)
    return row


def summary(rows):
    complete = [r for r in rows if "error" not in r and "private_commit_bytes" in r]
    result = {"attempted": len(rows), "complete": len(complete), "failures": len(rows)-len(complete)}
    if len(rows) == 30 and len(complete) == 30:
        starts = sorted(r["startup_ms"] for r in complete)
        mem = sorted(r["private_commit_bytes"] for r in complete)
        result.update(startup_median_ms=statistics.median(starts), startup_p95_ms=starts[math.ceil(.95*len(starts))-1],
                      median_private_commit_mib=statistics.median(mem)/2**20, max_private_commit_mib=max(mem)/2**20)
        if rows[0]["case"].startswith("apk-"):
            result["startup_target_pass"] = result["startup_p95_ms"] <= 500
            result["memory_target_pass_using_max"] = max(mem) <= 50*2**20
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--bin-dir", type=Path, required=True)
    parser.add_argument("--fixtures", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--host-note", required=True, help="Record CPU, RAM, disk and Windows build (avoid hostname or personal info)")
    parser.add_argument("--cold-first-case", choices=["apk-a", "apk-b", "native-a", "native-b"],
                        help="One first post-reboot run; start before opening any fixture or runner. Reboot again for each separate case.")
    args = parser.parse_args()
    k, p = win_apis()
    cases = {
        "apk-a": (args.bin_dir / "apkbridge.exe", str((args.fixtures / "a.apk").resolve())),
        "apk-b": (args.bin_dir / "apkbridge.exe", str((args.fixtures / "b.apk").resolve())),
        "native-a": (args.bin_dir / "apkbridge-baseline.exe", "1"),
        "native-b": (args.bin_dir / "apkbridge-baseline.exe", "2"),
    }
    paths = [cases["apk-a"][0], cases["native-a"][0], args.fixtures / "a.apk", args.fixtures / "b.apk"]
    if not all(path.is_file() for path in paths):
        parser.error("runner, baseline and both fixtures must exist")
    with args.output.open("x", encoding="utf-8") as log:
        if args.cold_first_case:
            case = args.cold_first_case
            # Do not open either executable or APK for hashing before the cold measurement.
            rows = [measure(k, p, cases[case][0].resolve(), cases[case][1], case, 1, "post-reboot")]
        else:
            rows = []
        meta = {"type": "metadata", "windows": platform.version(), "host_note": args.host_note,
                "hashes": {path.name: sha256(path.read_bytes()).hexdigest() for path in paths},
                "readiness": "QPC before CreateProcess to observed controlled first paint + input armed event",
                "private_commit": "PrivateUsage sampled at readiness + 5 seconds"}

        def record(item):
            print(json.dumps(item, sort_keys=True), file=log, flush=True)

        record(meta)
        if args.cold_first_case:
            record(rows[0])
        else:
            order = list(cases)
            for trial in range(31):
                # Rotate case ordering; trial 0 explicitly warms each case without scoring it.
                for case in order[trial % len(order):] + order[:trial % len(order)]:
                    exe, argument = cases[case]
                    row = measure(k, p, exe.resolve(), argument, case, trial, "warm" if trial else "warmup")
                    record(row)
                    if trial:
                        rows.append(row)
            totals = {case: summary([r for r in rows if r["case"] == case]) for case in cases}
            record({"type": "summary", "cases": totals})
            print(json.dumps(totals, indent=2))
    return int(any("error" in r for r in rows))


if __name__ == "__main__":
    raise SystemExit(main())

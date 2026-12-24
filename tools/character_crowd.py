"""M06g crowd workload, timing limits and independent camera-space probes."""
from __future__ import annotations

import ctypes
import json
import math
from pathlib import Path
import re
import shutil
import struct

from graphics_probe import sha256
from offscreen_smoke import COLOR_TOLERANCE, DEPTH_TOLERANCE, close_values, integer, require
from process_runner import run_process
from shader_pipeline import contained

MODES = {"crowd": (1920, 1080), "crowd-reduced": (1280, 720)}
CAPTURES = (0, 120, 240)
MEASURED = 300
TIMEOUT = 120
MIB = 1024 * 1024
VARIANT = "variant.shkchar"
FOCUSED = 1 | (1 << 16)
ALL_ACTORS = 0xFFFFFFFF


def host_inventory(output: Path) -> dict:
    """Sample other work before starting the only native measurement child."""
    wsl = run_process(["wsl.exe", "-d", "Ubuntu", "--", "cat", "/proc/meminfo"], timeout=15)
    available = re.search(r"^MemAvailable:\s+(\d+) kB", wsl.stdout, re.M)
    require(wsl.returncode == 0 and not wsl.cleanup_errors and available is not None,
            "Unable to record available WSL memory")
    script = """
        $ErrorActionPreference = 'Stop'
        Add-Type -AssemblyName Microsoft.VisualBasic
        $all = Get-Process
        $work = $all | Where-Object {
            $_.ProcessName -match '^(Shark.*|SceneRenderSmoke|cl|link|cmake|ninja|clang.*|vmmemWSL)$'
        }
        [pscustomobject]@{
            windows_available_bytes = (New-Object Microsoft.VisualBasic.Devices.ComputerInfo).AvailablePhysicalMemory
            process_count = $all.Count
            processes_over_1gib = @($all | Where-Object { $_.WorkingSet64 -gt 1GB }).Count
            concurrent_workloads = @($work | Select-Object ProcessName,WorkingSet64)
        } | ConvertTo-Json -Compress
    """
    windows = run_process(["powershell.exe", "-NoProfile", "-NonInteractive", "-Command", script], timeout=15)
    require(windows.returncode == 0 and not windows.cleanup_errors, "Windows inventory unavailable")
    info = json.loads(windows.stdout)
    require(not any(task["ProcessName"].lower() == "scenerendersmoke"
                    for task in info["concurrent_workloads"]), "Another scene fixture is running")
    return dict(info, wsl_available_bytes=int(available[1]) * 1024,
                disk_free_bytes=shutil.disk_usage(output).free)


def supervisor_peak() -> int:
    from ctypes import wintypes

    class Counters(ctypes.Structure):
        _fields_ = [("cb", wintypes.DWORD), ("faults", wintypes.DWORD),
                    ("peak_working_set", ctypes.c_size_t), ("other", ctypes.c_size_t * 7)]

    kernel = ctypes.WinDLL("kernel32", use_last_error=True)
    kernel.GetCurrentProcess.restype = wintypes.HANDLE
    kernel.K32GetProcessMemoryInfo.argtypes = (wintypes.HANDLE, ctypes.POINTER(Counters), wintypes.DWORD)
    counters = Counters(ctypes.sizeof(Counters))
    if not kernel.K32GetProcessMemoryInfo(kernel.GetCurrentProcess(), ctypes.byref(counters), counters.cb):
        raise ctypes.WinError(ctypes.get_last_error())
    return counters.peak_working_set


def check_fields(row: dict, expected: dict, additional: set[str], message: str) -> None:
    require(set(row) == set(expected) | additional and
            close_values({key: row[key] for key in expected}, expected), message)


def check_profile(profile: dict, adapter: dict, mode: str) -> None:
    reduced = mode == "crowd-reduced"
    require((adapter["vendor_id"] == 0x8086 and adapter["kind"] == "integrated") if reduced else
            (adapter["vendor_id"] == 0x10DE and adapter["kind"] == "discrete" and
             "RTX 4070 Laptop" in adapter["name"]), "Wrong device for the selected crowd profile")
    width, height = MODES[mode]
    expected = {"kind": "crowd-profile", "quality": "reduced" if reduced else "standard",
                "extent": {"width": width, "height": height}, "release": True, "seed": 1337,
                "warmup": 60, "measured": MEASURED, "players": 16, "npcs": 16, "focused": 2}
    limits = {"variant_bytes": 2 * MIB, "resident_rig_bytes": 64 * MIB, "fixture_bytes": 32 * MIB}
    check_fields(profile, expected, set(limits), "Incorrect Release crowd workload")
    for key, limit in limits.items():
        require(integer(profile[key], limit) and profile[key] > 0, f"Invalid or over-budget {key}")


def nonnegative(value: object) -> bool:
    return type(value) in (int, float) and math.isfinite(value) and value >= 0


def timings(values: list[float]) -> dict:
    """Nearest-rank percentiles of all measured frames, with no outlier removal."""
    require(len(values) == MEASURED and all(nonnegative(v) for v in values), "Invalid timing samples")
    samples = sorted(values)
    return {**{f"p{p}": samples[math.ceil(p * MEASURED / 100) - 1] for p in (50, 95, 99)},
            "max": samples[-1]}


def meets_frame_target(mode: str, timing: dict) -> bool:
    return mode == "crowd-reduced" or (timing["p95"] <= 33.33 and timing["p99"] <= 50)


def measure(frames: list[dict]) -> dict:
    require(len(frames) == MEASURED, "Incomplete frame sequence")
    stages = ("observation_ms", "prepare_ms", "record_ms", "submit_ms", "wait_ms", "readback_ms", "frame_ms")
    metrics = ("max_mesh_error_pixels", "max_mesh_depth_error", "max_pose_age_seconds")
    extra = {"pose_bytes", "submitted", "completed", "created_resources", "retired_resources",
             "reusable_resources",
             *stages, *metrics}
    previous = held_total = reduced_total = switches = 0
    for index, row in enumerate(frames):
        reduced, held = row["reduced_mask"], row["held_mask"]
        variant = not 105 <= index < 135
        require(integer(reduced, ALL_ACTORS) and integer(held, ALL_ACTORS) and
                not ((reduced | held) & FOCUSED) and (variant or not reduced) and
                (index not in CAPTURES or not held), f"Invalid detail selection at frame {index}")
        # One unique static plane, shared cube and full strip. The reduced strip
        # is charged once when present. All 65 draws and both joints are uploaded.
        low = 6 if reduced else 0
        uploads = 65 * 80 + 64 * 64 + (4 + 24 + 8 + low) * 52 + (6 + 36 + 18 + low) * 4
        expected = {"kind": "crowd-frame", "frame": index, "tick": (60 + index) // 3,
                    "origin_x": 1024. if index >= 210 else 0.,
                    "correction_x": .2 if index >= 180 else 0., "variant": variant,
                    "motion_swap": index >= 150, "visible_mask": ALL_ACTORS,
                    "locomotion_mask": 0x55555555 if index >= 150 else 0xAAAAAAAA,
                    "reduced_mask": reduced, "held_mask": held, "draws": 65,
                    "uploads": uploads, "submitted_indices": 6 + 32 * 54 - 12 * reduced.bit_count(),
                    "evaluated_poses": 32 - held.bit_count()}
        check_fields(row, expected, extra, f"Wrong motion, visibility or workload at frame {index}")
        require(integer(row["pose_bytes"], 8 * MIB) and row["pose_bytes"] > 0 and
                integer(row["submitted"]) and row["submitted"] > previous and
                integer(row["completed"]) and row["completed"] == row["submitted"] and
                integer(row["reusable_resources"]) and row["reusable_resources"] > 0 and
                integer(row["created_resources"]) and row["created_resources"] > 0 and
                integer(row["retired_resources"]) and row["retired_resources"] == row["created_resources"],
                f"Pose, submission or resource lifetime failure at frame {index}")
        require(all(nonnegative(row[key]) for key in (*stages, *metrics)) and
                row["frame_ms"] > 0 and row["observation_ms"] + row["prepare_ms"] <= row["frame_ms"] and
                row["max_mesh_error_pixels"] <= .75 and row["max_mesh_depth_error"] <= .0005 and
                row["max_pose_age_seconds"] < .1 and bool(row["max_pose_age_seconds"]) == bool(held),
                f"Invalid timings or LOD error at frame {index}")
        previous = row["submitted"]
        held_total += held.bit_count()
        reduced_total += reduced.bit_count()
        if index and variant and frames[index - 1]["variant"]:
            switches += (reduced ^ frames[index - 1]["reduced_mask"]).bit_count()
    require(held_total and switches and any(row["reduced_mask"] for row in frames[:105]) and
            any(row["reduced_mask"] for row in frames[135:]), "Missing LOD transitions or streaming recovery")
    return {"timings": {key: timings([row[key] for row in frames]) for key in stages},
            "maxima": {key: max(row[key] for row in frames)
                       for key in (*metrics, "uploads", "pose_bytes", "submitted_indices")},
            "worst_frame": max(frames, key=lambda row: row["frame_ms"])["frame"],
            "evaluated_poses": MEASURED * 32 - held_total, "held_poses": held_total,
            "reduced_draws": reduced_total, "mesh_changes_while_resident": switches}


def check_complete(row: dict) -> None:
    expected = {"kind": "complete", "status": "PASS", "qualification": "PASS",
                "requirement_m06": "NOT_RUN", "cases": MEASURED, "teardown_calls": 5,
                "overflow_rejected": True, "recovered": True, "blocking_waits": 0}
    check_fields(row, expected, {"diagnostics", "resources", "viewport", "peak_working_set",
                                 "device_peak_bytes", "variant_load_ms", "handoff_ms"},
                 "Crowd overflow, recovery or streaming failed")
    require(nonnegative(row["variant_load_ms"]) and nonnegative(row["handoff_ms"]) and
            row["handoff_ms"] <= 2, "Invalid variant load latency or excessive owner handoff")
    require(integer(row["peak_working_set"], 2048 * MIB) and row["peak_working_set"] > 0 and
            integer(row["device_peak_bytes"], 512 * MIB) and row["device_peak_bytes"] > 0,
            "Client working set or device allocation outside budget")


def probes(width: int, height: int, frame: int):
    """Fixed phase-zero poses. Project with a 90 degree vertical FOV and 1..100 depth."""
    def project(x, y, depth, color):
        scale = height / (2 * depth)
        return (math.floor(width / 2 + x * scale), math.floor(height / 2 - y * scale),
                color, (100 - 100 / depth) / 99)

    yield project(0, 0, 60, (255, 255, 255, 255))
    yield 1, 1, (0, 0, 0, 255), 1.
    for actor in range(32):
        row, col = divmod(actor, 8)
        depth = (3.6, 10, 17, 26)[row]
        moving = (actor % 2 == 1) != (frame >= 150)
        x = (col - 3.5) * width * depth / (4 * height) - .5 + (.06 if moving else 0)
        y = (1.5 - row) * depth / 2 - .65 + (0 if moving else .04)
        if actor == 0 and frame >= 180:
            x += .2
        color = (255, 0, 0, 255) if actor < 16 else (0, 0, 255, 255)
        # Sample near each edge as well as the centre so a stale motion pose
        # or placement changes the observed coverage of the near actors.
        margin = 1.5 * 2 * depth / height
        for u, v in ((.5, .5), (margin, .5), (1 - margin, .5), (.5, margin), (.5, 1 - margin)):
            yield project(x + u, y + v, depth, color)
        yield project(x + .75, y + 1.18, depth - .125, (0, 255, 0, 255))


def compare(color: bytes, depth: bytes, extent: tuple[int, int], frame: int) -> dict:
    width, height = extent
    require(len(color) == len(depth) == width * height * 4, "Incorrect crowd capture size")
    require(all(0 <= value <= 1 for value, in struct.iter_unpack("<f", depth)),
            "Nonfinite or out-of-range depth in crowd capture")
    max_color = max_depth = checked = failures = 0
    examples = []
    for x, y, expected, z in probes(width, height, frame):
        require(0 <= x < width and 0 <= y < height, "Crowd probe outside capture")
        offset = 4 * (x + y * width)
        actual = color[offset:offset + 4]
        observed = struct.unpack_from("<f", depth, offset)[0]
        color_error = max(abs(a - b) for a, b in zip(actual, expected, strict=True))
        depth_error = abs(observed - z)
        max_color, max_depth = max(max_color, color_error), max(max_depth, depth_error)
        checked += 1
        if color_error > COLOR_TOLERANCE or depth_error > DEPTH_TOLERANCE:
            failures += 1
            if len(examples) < 8:
                examples.append({"x": x, "y": y, "expected": expected, "observed": list(actual),
                                 "expected_depth": z, "observed_depth": observed})
    return {"status": "FAIL" if failures else "PASS", "frame": frame, "checked_pixels": checked,
            "failed_pixels": failures, "max_color_error": max_color, "max_depth_error": max_depth,
            "color_tolerance_bytes": COLOR_TOLERANCE, "depth_tolerance": DEPTH_TOLERANCE,
            "examples": examples}


def read_captures(path: Path, extent: tuple[int, int], variant_bytes: int) -> list[dict]:
    files = {f"crowd{index}.{ext}" for index in CAPTURES for ext in ("rgba8", "d32f")}
    require({entry.name for entry in path.iterdir()} == files | {VARIANT} and
            contained(path, VARIANT).stat().st_size == variant_bytes,
            "Unexpected capture inventory or streamed variant size")
    captures = []
    for frame in CAPTURES:
        color, depth = (contained(path, f"crowd{frame}.{ext}") for ext in ("rgba8", "d32f"))
        require(color.stat().st_size == depth.stat().st_size == math.prod(extent) * 4,
                "Incorrect crowd readback extent or format")
        comparison = compare(color.read_bytes(), depth.read_bytes(), extent, frame)
        comparison.update(color_sha256=sha256(color), depth_sha256=sha256(depth))
        captures.append(comparison)
    return captures

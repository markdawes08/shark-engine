"""Qualify the bounded scene viewport on one explicit GPU using independent readbacks."""
from __future__ import annotations

import argparse
from datetime import datetime, timezone
from functools import lru_cache
import json
import math
from pathlib import Path
import re
import struct
import sys
import time

import character_crowd as crowd
import graphics_device_smoke as foundation
import offscreen_smoke as raster
import offscreen_faults
import shader_pipeline
from graphics_probe import (Unavailable, check_layer_process, finite_float, layer_environment,
                            reject_constant, sha256, unique_object, validation_tools)
from presentation_faults import FATAL_PREFIX, FATAL_SUFFIX, clean
from process_runner import ProcessResult, run_process
from toolchain_report import ROOT, collect, command_output

NAMES = ("ortho", "perspective", "resized", "restored", "empty")
EXTENTS = ((96, 80), (96, 80), (128, 96), (96, 80), (96, 80))
GENERATIONS = (1, 1, 2, 3, 3)
FAULTS = ("partial-creation", "submission-timeout", "recording-error")
PHYSICS_NAMES = ("initial", "reset", "previous", "interpolated", "current",
                 "falling", "teleported", "retargeted")
PHYSICS_EXTENT = (128, 96)
SPAWNING_LIFETIMES, SPAWNING_CYCLES = 2, 4
SPAWNING_CASES = SPAWNING_LIFETIMES * SPAWNING_CYCLES * 2
CHARACTER_NAMES = ("bind", "animated", "resized", "static")
CHARACTER_EXTENTS = ((128, 96), (128, 96), (96, 80), (96, 80))
CHARACTER_GENERATIONS = (1, 1, 2, 2)
EQUIPMENT_NAMES = ("equipped", "replaced", "detached", "lod", "retained")
EQUIPMENT_EXTENT = (128, 96)
SKINNED_MODES = ("character", "equipment", *crowd.MODES)
TIMEOUT_SECONDS = 45
require = raster.require
integer = raster.integer


def source_inputs() -> dict[str, str]:
    inputs = foundation.source_inputs()
    del inputs["tests/graphics_device_smoke.cpp"]
    for name in ("tests/scene_render_smoke.cpp", "tests/character_crowd.hpp",
                 "tests/fixtures/gltf_character/rig.gltf", "tests/fixtures/gltf_character/rig.bin",
                 "engine_tools/CMakeLists.txt"):
        inputs[name] = sha256(ROOT / name)
    for path in (ROOT / "engine_tools").rglob("*"):
        if path.is_file() and path.suffix in (".cpp", ".hpp"):
            inputs[path.relative_to(ROOT).as_posix()] = sha256(path)
    return dict(sorted(inputs.items()))


def fixture(case: int) -> dict:
    require(type(case) is int and 0 <= case < 5, "Unknown scene viewport case")
    width, height = EXTENTS[case]
    return {"name": NAMES[case], "extent": {"width": width, "height": height},
            "draw_count": 0 if case == 4 else 5, "color_file": NAMES[case] + ".rgba8",
            "depth_file": NAMES[case] + ".d32f"}


@lru_cache(maxsize=5)
def reference(case: int) -> raster.Reference:
    """Literal fixture geometry/projection; no engine matrices or child inputs are trusted."""
    width, height = EXTENTS[case]
    count = width * height
    rgba = bytearray((0, 0, 0, 255) * count)
    depth = [1.] * count
    checked = [True] * count
    layers = [[] for _ in range(count)]
    positions = ((-.5, -.5), (.5, -.5), (.5, .5), (-.5, .5))
    gradient = ((1, 0, 0, 1), (0, 1, 0, 1), (0, 0, 1, 1), (1, 1, 1, 1))
    # tx,ty,z,sx,sy,colors,factor,reversed,double-sided; hidden/frustum-rejected
    # instances are deliberately absent, while the single-sided backface remains.
    draws = (
        (-.85, 0, -2, 1.2, 1.2, gradient, (.5, 1, .25, 1), False, False),
        (-.85, 0, -4, 1.2, 1.2, ((.125, .25, 1, 1),) * 4, (1,) * 4, False, False),
        (.85, 0, -2, -1.2, 1.2, gradient, (.5, 1, .25, 1), False, False),
        (0, 1.25, -3, .8, .5, ((1, 1, 0, 1),) * 4, (1,) * 4, True, False),
        (0, -1.25, -3, .8, .5, ((0, 1, 1, .5),) * 4, (1,) * 4, True, True),
    ) if case != 4 else ()
    for tx, ty, z, sx, sy, colors, factor, reversed_winding, double_sided in draws:
        vertices = []
        for (x, y), color in zip(positions, colors, strict=True):
            x, y = tx + sx * x, ty + sy * y
            if case == 1:
                clip = (x / ((width / height) * -z), -y / -z, 9 / 8 + 9 / (8 * z), 1 / -z)
            else:
                clip = (x / ((width / height) * 2), -y / 2, (-z - 1) / 8, 1.)
            require(-1 <= clip[0] <= 1 and -1 <= clip[1] <= 1 and 0 <= clip[2] <= 1,
                    "Fixed scene reference requires no clipping")
            vertices.append(raster.snap_vertex(((clip[0] + 1) * width / 2,
                                                (clip[1] + 1) * height / 2, clip[2], clip[3], *color)))
        triangles = ((0, 2, 1), (0, 3, 2)) if reversed_winding else ((0, 1, 2), (0, 2, 3))
        for triangle in triangles:
            a, b, c = (vertices[index] for index in triangle)
            area = raster.edge(a, b, c)
            front = area > 0 if sx < 0 else area < 0
            if not front and not double_sided:
                continue
            lengths = [math.hypot(q[0]-p[0], q[1]-p[1]) for p, q in ((b,c),(c,a),(a,b))]
            for y in range(max(0, math.floor(min(a[1],b[1],c[1])-1)), min(height, math.ceil(max(a[1],b[1],c[1])+1))):
                for x in range(max(0, math.floor(min(a[0],b[0],c[0])-1)), min(width, math.ceil(max(a[0],b[0],c[0])+1))):
                    pixel = y * width + x
                    point = (x+.5,y+.5)
                    weights = [raster.edge(p,q,point)/area for p,q in ((b,c),(c,a),(a,b))]
                    distances = [weight*abs(area)/length for weight,length in zip(weights,lengths,strict=True)]
                    if min(distances) >= -1 and min(abs(value) for value in distances) <= 1:
                        checked[pixel] = False
                    if min(weights) < 0:
                        continue
                    z_value = sum(weight*vertex[2] for weight,vertex in zip(weights,(a,b,c),strict=True))
                    reciprocal_w = sum(weight*vertex[3] for weight,vertex in zip(weights,(a,b,c),strict=True))
                    color = [sum(weight*vertex[3]*vertex[channel+4] for weight,vertex in zip(weights,(a,b,c),strict=True)) / reciprocal_w * factor[channel] for channel in range(4)]
                    layers[pixel].append(z_value)
                    if z_value <= depth[pixel]:
                        depth[pixel] = z_value
                        rgba[pixel*4:pixel*4+4] = bytes(max(0,min(255,round(channel*255))) for channel in color)
    foreground = sum(ok and z < 1 for ok,z in zip(checked,depth,strict=True))
    background = sum(ok and z == 1 for ok,z in zip(checked,depth,strict=True))
    occlusion = sum(checked[index] and any(z > depth[index]+1e-4 for z in samples) for index,samples in enumerate(layers))
    require(foreground+background >= math.ceil(count*.65), "Reference edge exclusions exceed fixed budget")
    if case != 4:
        require(foreground >= count*.08 and occlusion >= 30, "Reference lacks foreground/depth overlap")
    return raster.Reference(width,height,bytes(rgba),tuple(depth),tuple(checked),foreground,background,occlusion)


def rows_from(result: ProcessResult) -> list[dict]:
    require(not result.timed_out and not result.cleanup_errors, "Child deadline or process cleanup failure")
    require(len(result.stdout.encode("utf-8")) <= 1024*1024, "Native output exceeds byte budget")
    rows = [json.loads(line,object_pairs_hook=unique_object,parse_constant=reject_constant,parse_float=finite_float)
            for line in result.stdout.splitlines()]
    require(all(isinstance(row,dict) for row in rows), "Native rows must be objects")
    return rows


def physics_fixture(case: int) -> dict:
    """Literal fixed-input poses; independent of the native scene and matrices."""
    require(type(case) is int and 0 <= case < 8, "Unknown physics presentation case")
    # 60 Hz, gravity -600: semi-implicit displacement at tick n is n*(n+1)/12.
    # Reset starts at Y=1; tick6 endpoints -1.5/-2.5 interpolate to -2.
    # Teleport resets velocity/endpoints to Y=2 before tick7.
    dynamic_y = (2., 1., 1., 11/12, 5/6, -2., 2., 23/12)[case]
    kinematic_y = (0., 0., 0., .5, 1., 1., 1., .5)[case]
    camera_x = (0., 0., 0., .5, 1., 1., 1., .5)[case]
    static_x, static_y = (0. if case == 0 else 1.), (-2. if case < 6 else 2.)
    return {"name": PHYSICS_NAMES[case], "extent": {"width": 128, "height": 96},
            "draw_count": 3, "tick": (0, 0, 1, 1, 1, 6, 6, 7)[case],
            "alpha": (1., 0., 0., .5, 1., .5, 0., .5)[case],
            "positions": {"dynamic_child": [-1.5, dynamic_y, -3.],
                          "static_child": [static_x, static_y, -3.],
                          "kinematic_child": [2., kinematic_y, -3.]},
            "camera_x": camera_x, "render_preserved_revision": True,
            "color_file": PHYSICS_NAMES[case] + ".rgba8",
            "depth_file": PHYSICS_NAMES[case] + ".d32f"}


@lru_cache(maxsize=8)
def physics_reference(case: int) -> raster.Reference:
    """Three literal .75x.5 colored quads, ortho height8, near1/far9.

    All geometry is at Z=-3, giving depth .25. The rigid dynamic root's visual
    child has local X=.5; the selected Camera is a child of the kinematic rig.
    Fixed border exclusions match the existing one-pixel raster policy.
    """
    expected = physics_fixture(case)
    width, height = PHYSICS_EXTENT
    rgba = bytearray((0, 0, 0, 255) * width * height)
    depth, checked = [1.] * (width * height), [True] * (width * height)
    colors = (("dynamic_child", (255, 0, 0, 255)), ("static_child", (0, 255, 0, 255)),
              ("kinematic_child", (0, 0, 255, 255)))
    for key, color in colors:
        x, y, z = expected["positions"][key]
        require(z == -3., "Fixed physics reference depth changed")
        cx, cy = 64 + 12 * (x - expected["camera_x"]), 48 - 12 * y
        left, right, top, bottom = cx-4.5, cx+4.5, cy-3, cy+3
        require(0 < left < right < width and 0 < top < bottom < height,
                "Physics oracle requires unclipped fixed geometry")
        for py in range(height):
            for px in range(width):
                sx, sy = px + .5, py + .5
                index = py * width + px
                if left-1 <= sx <= right+1 and top-1 <= sy <= bottom+1 and min(
                        abs(sx-left), abs(sx-right), abs(sy-top), abs(sy-bottom)) <= 1:
                    checked[index] = False
                if left <= sx < right and top <= sy < bottom:
                    rgba[index*4:index*4+4] = bytes(color)
                    depth[index] = .25
    foreground = sum(ok and z < 1 for ok, z in zip(checked, depth, strict=True))
    background = sum(ok and z == 1 for ok, z in zip(checked, depth, strict=True))
    require(foreground >= 60 and foreground+background >= width*height*.95,
            "Physics reference lacks bounded known foreground/background")
    return raster.Reference(width, height, bytes(rgba), tuple(depth), tuple(checked),
                            foreground, background, 0)


def spawning_fixture(case: int) -> dict:
    require(type(case) is int and 0 <= case < SPAWNING_CASES, "Unknown spawn lifetime case")
    lifetime, within = divmod(case, SPAWNING_CYCLES * 2)
    cycle, phase = divmod(within, 2)
    closed = cycle == SPAWNING_CYCLES - 1
    phase_name = "empty" if phase else "occupied"
    name = f"life-{lifetime}-cycle-{cycle}-{phase_name}"
    return {"name": name, "lifetime": lifetime, "cycle": cycle, "phase": phase_name,
            "extent": {"width": 128, "height": 96}, "draw_count": 0 if phase else 1,
            "tick": cycle+1, "owners_closed": closed, "entities": 0 if closed else 2,
            "initialized_scripts": 0 if closed else 1, "bodies": 0, "queued_logs": 0,
            "spawned_entities": 2, "created_bodies": 1, "created_scripts": 2,
            "removed_entities": 2, "removed_bodies": 1, "destroyed_scripts": 2,
            "stale_rejected": True, "render_preserved_revision": True,
            "color_file": name + ".rgba8", "depth_file": name + ".d32f"}


@lru_cache(maxsize=2)
def spawning_reference(occupied: bool) -> raster.Reference:
    """Literal red .75x.5 quad at (0,0,-3), ortho height8, near1/far9.

    No reported Scene transform, runtime identity or native matrix drives this
    oracle. Empty frames must clear every pixel after actor destruction.
    """
    require(type(occupied) is bool, "Spawn oracle expects an occupied/empty state")
    width, height = PHYSICS_EXTENT
    count = width * height
    rgba = bytearray((0, 0, 0, 255) * count)
    depth, checked = [1.] * count, [True] * count
    if occupied:
        left, right, top, bottom = 59.5, 68.5, 45., 51.
        for py in range(height):
            for px in range(width):
                sx, sy = px+.5, py+.5
                index = py*width+px
                if left-1 <= sx <= right+1 and top-1 <= sy <= bottom+1 and min(
                        abs(sx-left), abs(sx-right), abs(sy-top), abs(sy-bottom)) <= 1:
                    checked[index] = False
                if left <= sx < right and top <= sy < bottom:
                    rgba[index*4:index*4+4] = bytes((255, 0, 0, 255))
                    depth[index] = .25
    foreground = sum(ok and z < 1 for ok, z in zip(checked, depth, strict=True))
    background = sum(ok and z == 1 for ok, z in zip(checked, depth, strict=True))
    require((foreground >= 20 if occupied else foreground == 0) and
            foreground+background >= count*.95, "Spawn oracle lost fixed foreground/clear coverage")
    return raster.Reference(width, height, bytes(rgba), tuple(depth), tuple(checked),
                            foreground, background, 0)


def check_identity(row: dict, mode: str, device: str, validation: str, lock: str, digest: str, fault: str="") -> None:
    expected = {"kind":"identity","schema_version":1,"assignment_13":"NOT_RUN","mode":mode,
                "dependency_lock_sha256":lock,"source_sha256":digest,"selection":device,
                "validation":validation,"fault":fault}
    require(set(row)=={*expected,"compiler"} and raster.close_values({key:row[key] for key in expected},expected)
            and isinstance(row["compiler"],str) and bool(row["compiler"]), "Native identity does not match inputs")


def character_fixture(case: int) -> dict:
    name = CHARACTER_NAMES[case]
    width, height = CHARACTER_EXTENTS[case]
    static = name == "static"
    return {"name": name, "extent": {"width": width, "height": height},
            "draw_count": 1 if static else 5, "vertices": 4 if static else 12,
            "palettes": 0 if static else 2,
            "color_file": name + ".rgba8", "depth_file": name + ".d32f"}


def equipment_fixture(case: int) -> dict:
    name = EQUIPMENT_NAMES[case]
    width, height = EQUIPMENT_EXTENT
    detached = name == "detached"
    return {"name": name, "extent": {"width": width, "height": height},
            "draw_count": 5 if detached else 7, "vertices": 12 if detached else 16,
            "palettes": 2, "color_file": name + ".rgba8", "depth_file": name + ".d32f"}


def rendered_characters(extent: tuple[int, int], phases: tuple[float, ...],
                        equipment: str = "", body_channel: int = 255) -> raster.Reference:
    """Rasterize independent fixture geometry from analytic pose and attachment values."""
    width, height = extent
    count = width * height
    rgba = bytearray((0, 0, 0, 255) * count)
    depth, checked = [1.] * count, [True] * count
    overlap = [False] * count
    corners = ((-.5, -.5), (.5, -.5), (.5, .5), (-.5, .5))
    backdrop = tuple((4 * x, .5 * y, -2.9375) for x, y in corners)
    draws = [(backdrop, bytes((0, 0, 255, 255)))]
    equipment_color = {"A": bytes((128, 128, 0, 255)), "B": bytes((64, 128, 191, 255))}
    body_color, prop_color = bytes((body_channel, 0, 0, 255)), bytes((0, body_channel, 0, 255))
    for actor, tip_delta in enumerate(phases):
        center, sign = (-1, 1) if actor == 0 else (1, -1)
        # The tip moves by the same amount on X and Z. Skin vertices weight only
        # that shift, while rigid pieces inherit the full node transform.
        body = tuple((center + sign * (x + tip_delta * weight), y, -3 + tip_delta * weight)
                     for (x, y), weight in zip(corners, (0., .25, 1., .75), strict=True))
        prop = tuple((center + sign * (.5 * x + tip_delta), .5 * y + 1.5, -3 + tip_delta)
                     for x, y in corners)
        draws.extend(((body, body_color), (prop, prop_color)))
        if equipment:
            # The socket offsets the tip's rest Y by -.5 and adds .125 in Z.
            # A is offset along +X,+Y, B rotates the scaled quad a quarter turn.
            local = ((.25 + .5 * x, .125 + .75 * y) for x, y in corners) if equipment == "A" else (
                (-.25 - .75 * y, -.125 + .5 * x) for x, y in corners)
            attachment = tuple((center + sign * (tip_delta + x), y, -2.875 + tip_delta)
                               for x, y in local)
            draws.append((attachment, equipment_color[equipment]))
    for coordinates, color in draws:
        projected = [raster.snap_vertex((width / 2 + x * height / 4, height / 2 - y * height / 4,
                                        (-z - 1) / 8)) for x, y, z in coordinates]
        for triangle in ((0, 1, 2), (0, 2, 3)):
            a, b, c = (projected[index] for index in triangle)
            area = raster.edge(a, b, c)
            edges = ((b, c), (c, a), (a, b))
            lengths = [math.hypot(q[0] - p[0], q[1] - p[1]) for p, q in edges]
            for y in range(math.floor(min(a[1], b[1], c[1]) - 1),
                           math.ceil(max(a[1], b[1], c[1]) + 1)):
                for x in range(math.floor(min(a[0], b[0], c[0]) - 1),
                               math.ceil(max(a[0], b[0], c[0]) + 1)):
                    require(0 <= x < width and 0 <= y < height, "Character oracle needs no clipping")
                    pixel = y * width + x
                    weights = [raster.edge(p, q, (x+.5, y+.5)) / area for p, q in edges]
                    distances = [weight * abs(area) / length
                                 for weight, length in zip(weights, lengths, strict=True)]
                    if min(distances) >= -1 and min(abs(value) for value in distances) <= 1:
                        checked[pixel] = False
                    if min(weights) < 0:
                        continue
                    z_value = sum(weight * vertex[2]
                                  for weight, vertex in zip(weights, (a, b, c), strict=True))
                    overlap[pixel] |= depth[pixel] < 1 and abs(z_value - depth[pixel]) > 1e-4
                    if z_value <= depth[pixel]:
                        depth[pixel] = z_value
                        rgba[pixel*4:pixel*4+4] = color
    foreground = sum(ok and z < 1 for ok, z in zip(checked, depth, strict=True))
    background = sum(ok and z == 1 for ok, z in zip(checked, depth, strict=True))
    occlusion = sum(ok and crossed for ok, crossed in zip(checked, overlap, strict=True))
    def visible(color: bytes) -> int:
        return sum(ok and rgba[index*4:index*4+4] == color for index, ok in enumerate(checked))

    require(foreground + background >= count * .85 and visible(bytes((0, 0, 255, 255))) > 100 and
            (visible(body_color) > 100 and visible(prop_color) > 60 and occlusion >= 100
             if phases else visible(body_color) == visible(prop_color) == occlusion == 0),
            "Character oracle lost deformed, rigid, static or overlap coverage")
    if equipment:
        require(visible(equipment_color[equipment]) > 40,
                "Equipment oracle lost visible attachment coverage")
    return raster.Reference(width, height, bytes(rgba), tuple(depth), tuple(checked),
                            foreground, background, occlusion)


@lru_cache(maxsize=4)
def character_reference(case: int) -> raster.Reference:
    phases = (0., 0.) if case == 0 else (.25, .5) if case < 3 else ()
    return rendered_characters(CHARACTER_EXTENTS[case], phases)


@lru_cache(maxsize=len(EQUIPMENT_NAMES))
def equipment_reference(case: int) -> raster.Reference:
    name = EQUIPMENT_NAMES[case]
    if name in ("equipped", "retained"):
        return rendered_characters(EQUIPMENT_EXTENT, (0., 0.), "A")
    if name in ("replaced", "lod"):
        return rendered_characters(EQUIPMENT_EXTENT, (.25, .5), "B", 128)
    return rendered_characters(EQUIPMENT_EXTENT, (.375, .5), body_channel=128)


def inspect_character(result: ProcessResult, device: str, validation: str, lock: str,
                      digest: str, readbacks: Path, mode: str = "character"
                      ) -> tuple[list[dict], list[str], list[dict]]:
    rows, errors, comparisons = [], [], []
    equipment = mode == "equipment"
    names = EQUIPMENT_NAMES if equipment else CHARACTER_NAMES
    extents = (EQUIPMENT_EXTENT,) * len(names) if equipment else CHARACTER_EXTENTS
    generations = (1,) * len(names) if equipment else CHARACTER_GENERATIONS
    fixture_for_case = equipment_fixture if equipment else character_fixture
    reference_for_case = equipment_reference if equipment else character_reference
    try:
        require(result.returncode == 0 and not result.stderr,
                "Character rendering failed or emitted diagnostics")
        rows = rows_from(result)
        require(len(rows) == len(names) + 3, "Character readback omitted a phase")
        check_identity(rows[0], mode, device, validation, lock, digest)
        require(set(rows[1]) == {"kind", "adapter"} and rows[1]["kind"] == "adapter" and
                not foundation.adapter_errors(rows[1]["adapter"], require_supported=True) and
                rows[1]["adapter"]["uuid"] == device, "Wrong character rendering adapter")
        previous, files = 0, set()
        extra = {"kind", "submitted", "completed", "created_resources", "retired_resources",
                 "subpixel_precision_bits", "resources", "viewport"}
        for case, row in enumerate(rows[2:-1]):
            expected = fixture_for_case(case)
            require(set(row) == {*expected, *extra} and row["kind"] == mode + "-case" and
                    raster.close_values({key: row[key] for key in expected}, expected),
                    "Character draw counts or readback identity differ")
            require(integer(row["submitted"]) and row["submitted"] > previous and
                    integer(row["completed"]) and row["completed"] == row["submitted"] and
                    integer(row["created_resources"]) and row["created_resources"] > 0 and
                    integer(row["retired_resources"]) and row["retired_resources"] == row["created_resources"] and
                    row["subpixel_precision_bits"] == 8, "Character frame did not complete and retire")
            previous = row["submitted"]
            resource_state(row["resources"], 5)
            check_viewport(row["viewport"], extents[case], generations[case], case+1)
            paths = [shader_pipeline.contained(readbacks, expected[field])
                     for field in ("color_file", "depth_file")]
            for path in paths:
                files.add(path.name)
                require(path.is_file() and
                        path.stat().st_size == math.prod(extents[case]) * 4,
                        "Wrong character readback extent or format")
            comparison = raster.compare_readback(paths[0].read_bytes(), paths[1].read_bytes(),
                                                reference_for_case(case))
            comparison.update(name=expected["name"], color_sha256=sha256(paths[0]),
                              depth_sha256=sha256(paths[1]))
            comparisons.append(comparison)
            if comparison["status"] != "PASS":
                errors.append(expected["name"] + " failed fixed character color/depth tolerances")
        require({path.name for path in readbacks.iterdir()} == files, "Unexpected character readback files")
        status = "PASS" if validation == "required" else "NOT_RUN"
        expected = {"kind": "complete", "status": status, "qualification": status,
                    "requirement_m06": "NOT_RUN", "cases": len(names),
                    "recovered_faults": 0 if equipment else 2,
                    "teardown_calls": 5}
        require(set(rows[-1]) == {*expected, "diagnostics", "viewport", "resources"} and
                raster.close_values({key: rows[-1][key] for key in expected}, expected),
                "Character lifecycle or fault recovery incomplete")
        clean(rows[-1]["diagnostics"])
        resource_state(rows[-1]["resources"], 0)
        check_viewport(rows[-1]["viewport"], extents[-1], generations[-1], len(names), True)
        if equipment:
            require(all(comparisons[0][key] == comparisons[-1][key]
                        for key in ("color_sha256", "depth_sha256")),
                    "Retained equipment packet changed after its source owners were released")
    except (OSError, ValueError, TypeError, KeyError, OverflowError, RecursionError) as error:
        errors.append(str(error))
    return rows, errors, comparisons


def inspect_crowd(result: ProcessResult, device: str, lock: str, digest: str, readbacks: Path,
                  mode: str, report: dict) -> tuple[list[dict], list[str], list[dict]]:
    rows, errors, comparisons = [], [], []
    try:
        require(result.returncode == 0 and not result.stderr,
                "Native crowd fixture failed or emitted diagnostics")
        rows = rows_from(result)
        require(len(rows) == crowd.MEASURED + 4, "Incomplete crowd run")
        check_identity(rows[0], mode, device, "required", lock, digest)
        require(set(rows[1]) == {"kind", "adapter"} and rows[1]["kind"] == "adapter" and
                not foundation.adapter_errors(rows[1]["adapter"], require_supported=True) and
                rows[1]["adapter"]["uuid"] == device, "Wrong crowd rendering adapter")
        profile, final = rows[2], rows[-1]
        crowd.check_profile(profile, rows[1]["adapter"], mode)
        report.update(crowd.measure(rows[3:-1]), client_peak_bytes=final["peak_working_set"],
                      device_peak_bytes=final["device_peak_bytes"], handoff_ms=final["handoff_ms"],
                      variant_load_ms=final["variant_load_ms"])
        extent = crowd.MODES[mode]
        comparisons = crowd.read_captures(readbacks, extent, profile["variant_bytes"])
        report["variant_sha256"] = sha256(shader_pipeline.contained(readbacks, crowd.VARIANT))
        for comparison in comparisons:
            if comparison["status"] != "PASS":
                errors.append(f"Crowd capture {comparison['frame']} failed fixed color/depth tolerances")
        crowd.check_complete(final)
        clean(final["diagnostics"])
        resource_state(final["resources"], 0)
        check_viewport(final["viewport"], extent, 1, 60 + crowd.MEASURED + 1, True)
        if not crowd.meets_frame_target(mode, report["timings"]["frame_ms"]):
            errors.append("RTX crowd exceeded p95 33.33 ms or p99 50 ms")
    except (OSError, ValueError, TypeError, KeyError, OverflowError, RecursionError) as error:
        errors.append(str(error))
    return rows, errors, comparisons


def check_viewport(value: object, extent: tuple[int,int], generation: int, frames: int, closed: bool=False) -> None:
    expected = {"extent":dict(zip(("width","height"),(0,0) if closed else extent)),"generation":generation,
                "retired_generations":generation if closed else generation-1,"rendered_frames":frames,
                "live_target_resources":0 if closed else 5,"pending":False}
    require(raster.close_values(value,expected), "Viewport generation, target ownership or completion differs")


def inspect_physics(result: ProcessResult, device: str, validation: str, lock: str,
                    digest: str, readbacks: Path) -> tuple[list[dict], list[str], list[dict]]:
    rows, errors, comparisons = [], [], []
    try:
        require(result.returncode == 0 and not result.stderr,
                "Physics scene fixture failed or emitted diagnostics")
        rows = rows_from(result)
        require(len(rows) == 11, "Physics scene fixture omitted a phase")
        check_identity(rows[0], "physics", device, validation, lock, digest)
        require(set(rows[1]) == {"kind", "adapter"} and rows[1]["kind"] == "adapter" and
                not foundation.adapter_errors(rows[1]["adapter"], require_supported=True) and
                rows[1]["adapter"]["uuid"] == device, "Wrong physics rendering adapter")
        previous, files = 0, set()
        for case, row in enumerate(rows[2:10]):
            expected = physics_fixture(case)
            extra = {"kind", "submitted", "completed", "created_resources", "retired_resources",
                     "subpixel_precision_bits", "viewport"}
            require(set(row) == {*expected, *extra} and row["kind"] == "physics-case" and
                    raster.close_values({key: row[key] for key in expected}, expected),
                    "Physics native poses, interpolation or descendant/camera extraction differ")
            require(integer(row["submitted"]) and row["submitted"] > previous and
                    integer(row["completed"]) and row["completed"] == row["submitted"] and
                    integer(row["created_resources"]) and row["created_resources"] > 0 and
                    integer(row["retired_resources"]) and row["retired_resources"] == row["created_resources"] and
                    row["subpixel_precision_bits"] == 8, "Physics readback retained incomplete resources")
            previous = row["submitted"]
            check_viewport(row["viewport"], PHYSICS_EXTENT, 1, case+1)
            paths = [shader_pipeline.contained(readbacks, expected[field])
                     for field in ("color_file", "depth_file")]
            for path in paths:
                files.add(path.name)
                require(path.is_file() and path.stat().st_size == 128*96*4,
                        "Physics readback extent/format differs")
            comparison = raster.compare_readback(paths[0].read_bytes(), paths[1].read_bytes(),
                                                physics_reference(case))
            comparison.update(name=expected["name"], color_sha256=sha256(paths[0]),
                              depth_sha256=sha256(paths[1]))
            comparisons.append(comparison)
            if comparison["status"] != "PASS":
                errors.append(expected["name"] + " failed fixed physics color/depth tolerances")
        require({path.name for path in readbacks.iterdir()} == files, "Unexpected physics readback files")
        status = "PASS" if validation == "required" else "NOT_RUN"
        expected = {"kind": "complete", "status": status, "qualification": status,
                    "assignment_18": "NOT_RUN", "cases": 8, "completed_ticks": 7,
                    "physics_closed": True}
        require(set(rows[-1]) == {*expected, "diagnostics", "viewport"} and
                raster.close_values({key: rows[-1][key] for key in expected}, expected),
                "Physics owner completion changed or claimed assignment acceptance")
        clean(rows[-1]["diagnostics"])
        check_viewport(rows[-1]["viewport"], PHYSICS_EXTENT, 1, 8, True)
    except (OSError, ValueError, TypeError, KeyError, OverflowError, RecursionError) as error:
        errors.append(str(error))
    return rows, errors, comparisons


def inspect_spawning(result: ProcessResult, device: str, validation: str, lock: str,
                     digest: str, readbacks: Path) -> tuple[list[dict], list[str], list[dict]]:
    rows, errors, comparisons = [], [], []
    try:
        require(result.returncode == 0 and not result.stderr,
                "Spawn rendering fixture failed or emitted diagnostics")
        rows = rows_from(result)
        require(len(rows) == SPAWNING_CASES+3, "Spawn rendering omitted a lifetime or phase")
        check_identity(rows[0], "spawning", device, validation, lock, digest)
        require(set(rows[1]) == {"kind", "adapter"} and rows[1]["kind"] == "adapter" and
                not foundation.adapter_errors(rows[1]["adapter"], require_supported=True) and
                rows[1]["adapter"]["uuid"] == device, "Wrong spawn rendering adapter")
        previous_submission, previous_revision, files, instances = 0, 0, set(), []
        for case, row in enumerate(rows[2:-1]):
            expected = spawning_fixture(case)
            extra = {"kind", "scene_instance", "snapshot_revision", "submitted", "completed",
                     "created_resources", "retired_resources", "subpixel_precision_bits",
                     "resources", "viewport"}
            require(set(row) == {*expected, *extra} and row["kind"] == "spawning-case" and
                    raster.close_values({key: row[key] for key in expected}, expected),
                    "Spawn mutation effects, bounded capacity or lifetime inputs differ")
            require(integer(row["scene_instance"]) and row["scene_instance"] > 0 and
                    integer(row["snapshot_revision"]) and row["snapshot_revision"] > 0,
                    "Spawn rendering lacks a checked source revision")
            if case % (SPAWNING_CYCLES*2) == 0:
                require(row["scene_instance"] not in instances, "Reload reused an old Scene incarnation")
                instances.append(row["scene_instance"])
                previous_revision = 0
            require(row["scene_instance"] == instances[-1] and
                    row["snapshot_revision"] > previous_revision,
                    "Spawn snapshots crossed owners or reused a pre-mutation revision")
            previous_revision = row["snapshot_revision"]
            require(integer(row["submitted"]) and row["submitted"] > previous_submission and
                    integer(row["completed"]) and row["completed"] == row["submitted"] and
                    integer(row["created_resources"]) and row["created_resources"] > 0 and
                    integer(row["retired_resources"]) and
                    row["retired_resources"] == row["created_resources"] and
                    type(row["subpixel_precision_bits"]) is int and row["subpixel_precision_bits"] == 8,
                    "Spawn rendering retained transient resources or incomplete work")
            previous_submission = row["submitted"]
            resource_state(row["resources"], 5)
            check_viewport(row["viewport"], PHYSICS_EXTENT, 1, case+1)
            paths = [shader_pipeline.contained(readbacks, expected[field])
                     for field in ("color_file", "depth_file")]
            for path in paths:
                files.add(path.name)
                require(path.is_file() and path.stat().st_size == 128*96*4,
                        "Spawn readback extent/format differs")
            comparison = raster.compare_readback(paths[0].read_bytes(), paths[1].read_bytes(),
                                                spawning_reference(expected["phase"] == "occupied"))
            comparison.update(name=expected["name"], color_sha256=sha256(paths[0]),
                              depth_sha256=sha256(paths[1]))
            comparisons.append(comparison)
            if comparison["status"] != "PASS":
                errors.append(expected["name"] + " failed fixed spawn color/depth tolerances")
        require({path.name for path in readbacks.iterdir()} == files, "Unexpected spawn readback files")
        status = "PASS" if validation == "required" else "NOT_RUN"
        expected = {"kind": "complete", "status": status, "qualification": status,
                    "assignment_21": "NOT_RUN", "cases": SPAWNING_CASES,
                    "closed_lifetimes": SPAWNING_LIFETIMES,
                    "unique_roots": SPAWNING_LIFETIMES*SPAWNING_CYCLES, "teardown_calls": 5}
        require(set(rows[-1]) == {*expected, "diagnostics", "resources", "viewport"} and
                raster.close_values({key: rows[-1][key] for key in expected}, expected),
                "Spawn lifetime completion changed or claimed assignment acceptance")
        clean(rows[-1]["diagnostics"])
        resource_state(rows[-1]["resources"], 0)
        check_viewport(rows[-1]["viewport"], PHYSICS_EXTENT, 1, SPAWNING_CASES, True)
    except (OSError, ValueError, TypeError, KeyError, OverflowError, RecursionError) as error:
        errors.append(str(error))
    return rows, errors, comparisons


def inspect_result(result: ProcessResult, mode: str, device: str, validation: str, lock: str,
                   digest: str, readbacks: Path | None=None) -> tuple[list[dict],list[str],list[dict]]:
    rows, errors, comparisons = [], [], []
    try:
        require(result.returncode==0 and not result.stderr, "Scene fixture failed or emitted diagnostics")
        rows=rows_from(result)
        require(len(rows)==(2 if mode=="describe" else 8), "Wrong scene case count")
        check_identity(rows[0],mode,"" if mode=="describe" else device,validation,lock,digest)
        if mode=="describe":
            expected={"kind":"description","status":"PASS","qualification":"NOT_RUN","device_accessed":False,"cases":5,"faults":list(FAULTS)}
            require(set(rows[1])=={*expected,"native_graphics_available"} and type(rows[1]["native_graphics_available"]) is bool and
                    raster.close_values({key:rows[1][key] for key in expected},expected), "Description accessed graphics or changed workload")
            return rows,errors,comparisons
        require(mode=="render" and readbacks is not None, "Native comparison needs readback directory")
        require(set(rows[1])=={"kind","adapter"} and rows[1]["kind"]=="adapter", "Missing adapter row")
        require(not foundation.adapter_errors(rows[1]["adapter"],require_supported=True) and rows[1]["adapter"]["uuid"]==device,"Wrong or unsupported selected device")
        previous=0
        expected_files=set()
        for case,row in enumerate(rows[2:7]):
            expected=fixture(case)
            require(set(row)=={*expected,"kind","submitted","completed","created_resources","retired_resources","subpixel_precision_bits","viewport"} and row["kind"]=="case" and
                    raster.close_values({key:row[key] for key in expected},expected), "Native fixture inputs differ")
            require(integer(row["submitted"]) and row["submitted"]>previous and integer(row["completed"]) and row["completed"]==row["submitted"], "Readback lacks completed submission")
            previous=row["submitted"]
            require(integer(row["created_resources"]) and row["created_resources"]>0 and integer(row["retired_resources"]) and row["created_resources"]==row["retired_resources"], "Transient resources remain live")
            require(type(row["subpixel_precision_bits"]) is int and row["subpixel_precision_bits"]==8,"Reference requires current-PC8bit subpixel profile")
            check_viewport(row["viewport"],EXTENTS[case],GENERATIONS[case],case+1)
            paths=[shader_pipeline.contained(readbacks,expected[field]) for field in ("color_file","depth_file")]
            for path in paths:
                expected_files.add(path.name)
                require(path.is_file() and path.stat().st_size==EXTENTS[case][0]*EXTENTS[case][1]*4,"Wrong readback extent/format")
            comparison=raster.compare_readback(paths[0].read_bytes(),paths[1].read_bytes(),reference(case))
            comparison.update(name=expected["name"],color_sha256=sha256(paths[0]),depth_sha256=sha256(paths[1]))
            comparisons.append(comparison)
            if comparison["status"]!="PASS": errors.append(expected["name"]+" failed fixed color/depth tolerances")
        require({path.name for path in readbacks.iterdir()}==expected_files,"Unexpected readback files")
        complete=rows[-1]
        status="PASS" if validation=="required" else "NOT_RUN"
        expected={"kind":"complete","status":status,"qualification":status,"assignment_13":"NOT_RUN","cases":5}
        require(set(complete)=={*expected,"diagnostics","viewport"} and raster.close_values({key:complete[key] for key in expected},expected),"Wrong completion state")
        clean(complete["diagnostics"])
        check_viewport(complete["viewport"],EXTENTS[-1],3,5,True)
    except (OSError,ValueError,TypeError,KeyError,OverflowError,RecursionError) as error:
        errors.append(str(error))
    return rows,errors,comparisons


def resource_state(value: object, target: int, *, pending: str="") -> None:
    fields={"target","frame","submitted","recording","swapchains","offscreen","queue_workers"}
    require(isinstance(value,dict) and set(value)==fields and all(integer(item) for item in value.values()),"Invalid native resource counters")
    require(value["target"]==target and value["swapchains"]==value["offscreen"]==value["queue_workers"]==0 and
            (value["frame"]>0 if pending else value["frame"]==0) and value["submitted"]==int(pending=="submission-timeout") and
            value["recording"]==int(pending=="recording-error"),"Retained native owners differ from fault state")


def inspect_fault(result: ProcessResult, fault: str, device: str, lock: str, digest: str) -> tuple[list[dict],list[str]]:
    rows,errors=[],[]
    try:
        fatal=fault=="recording-error"
        require(fault in FAULTS and result.returncode==(86 if fatal else 1),"Fault lost expected nonzero exit")
        rows=rows_from(result)
        require([row.get("kind") for row in rows]==(["identity","ready","fault","retained","terminated"] if fatal else ["identity","ready","fault","retired","recovered","closed"]),"Incomplete fault lifecycle")
        check_identity(rows[0],"fault",device,"required",lock,digest,fault)
        require(not foundation.adapter_errors(rows[1]["adapter"],require_supported=True) and rows[1]["adapter"]["uuid"]==device,"Wrong fault adapter")
        resource_state(rows[1]["resources"],5 if fault=="partial-creation" else 0)
        if fault=="partial-creation": check_viewport(rows[1]["viewport"],EXTENTS[0],1,1)
        observed=rows[2]
        require(observed.get("fired") is True and type(observed.get("teardown_calls")) is int and observed["teardown_calls"]==0,"Fault missing or teardown premature")
        operation={"partial-creation":"graphics.test.scene_partial_creation","submission-timeout":"graphics.scene.wait_timeout","recording-error":"graphics.test.scene_recording_error"}[fault]
        offscreen_faults.owned_error(observed["error"],operation)
        resource_state(observed["resources"],5,pending="" if fault=="partial-creation" else fault)
        if fatal:
            retained=rows[3]
            resource_state(retained["resources"],5,pending=fault)
            offscreen_faults.owned_error(retained["error"],"graphics.scene.drain")
            require(type(retained["teardown_calls"]) is int and retained["teardown_calls"]==0 and raster.close_values(rows[4],{"kind":"terminated","expected":True,"teardown_calls":0}),"Fatal path released unresolved owners")
            require(result.stderr==FATAL_PREFIX+retained["error"]["message"]+FATAL_SUFFIX,"Wrong fatal diagnostic")
            checked=rows[1:4]
        else:
            require(not result.stderr,"Recovered fault emitted stderr")
            resource_state(rows[3]["resources"],5)
            require(type(rows[3]["teardown_calls"]) is int and rows[3]["teardown_calls"]==0,"Drain destroyed the device")
            recovered=rows[4]
            require(all(integer(recovered[key]) for key in ("submitted","completed","created_resources","retired_resources")) and recovered["submitted"]>0 and recovered["completed"]==recovered["submitted"] and
                    recovered["created_resources"]>0 and recovered["retired_resources"]==recovered["created_resources"],"Recovery lacks completed GPU work")
            require(isinstance(recovered["center_rgba8"],list) and len(recovered["center_rgba8"])==4 and all(integer(channel,255) for channel in recovered["center_rgba8"]) and recovered["center_rgba8"][:3]==[0,255,255] and abs(recovered["center_rgba8"][3]-128)<=1 and type(recovered["center_depth"]) in (int,float) and math.isfinite(recovered["center_depth"]) and abs(recovered["center_depth"]-.25)<=1e-5,"Recovery known pixel mismatch")
            check_viewport(recovered["viewport"],EXTENTS[0],1,2 if fault=="partial-creation" else 1)
            resource_state(rows[5]["resources"],0)
            check_viewport(rows[5]["viewport"],EXTENTS[0],1,2 if fault=="partial-creation" else 1,True)
            require(type(rows[5]["teardown_calls"]) is int and rows[5]["teardown_calls"]==5,"Recovered device teardown incomplete")
            checked=rows[1:]
        for row in checked: clean(row["diagnostics"])
    except (ValueError,TypeError,KeyError,IndexError,OverflowError,RecursionError) as error:
        errors.append(str(error))
    return rows,errors


def verified_shader_recipe(root: Path, recipe_name: str) -> tuple[dict, dict[str, dict]]:
    manifest=shader_pipeline.verify(root)
    recipe=shader_pipeline.recipe(ROOT/"shaders"/recipe_name)
    require(manifest["inputs"]["recipe"]==recipe and manifest["inputs"]["toolchain"]["lock_sha256"]==sha256(ROOT/"dependencies.lock.json") and
            manifest["inputs"]["pipeline_sha256"]==sha256(ROOT/"tools/shader_pipeline.py"),"Stale scene shader recipe/toolchain")
    sources=shader_pipeline.source_closure(ROOT/"shaders",recipe)
    require(manifest["inputs"]["sources"]=={name:{"sha256":shader_pipeline.digest(data),"bytes":len(data)} for name,data in sources.items()},"Stale scene shader sources")
    return manifest, {row["id"]:row for row in manifest["shaders"]}


def shader_inputs(root: Path) -> tuple[dict,Path,Path]:
    manifest, rows = verified_shader_recipe(root, "scene_recipe.json")
    require(set(rows)=={"scene-unlit-vs","scene-unlit-ps"},"Wrong scene shader pair")
    return manifest,shader_pipeline.contained(root,rows["scene-unlit-vs"]["file"]),shader_pipeline.contained(root,rows["scene-unlit-ps"]["file"])


def skin_shader_inputs(root: Path) -> tuple[dict, Path]:
    manifest, rows = verified_shader_recipe(root, "character_scene_recipe.json")
    require(set(rows) == {"scene-skinned-vs"}, "Wrong character vertex shader")
    return manifest, shader_pipeline.contained(root, rows["scene-skinned-vs"]["file"])


def cli_checks(executable: Path) -> int:
    errors=[]
    lock,digest=sha256(ROOT/"dependencies.lock.json"),foundation.source_digest(source_inputs())
    for flag in ("--describe","--help"):
        result=run_process([str(executable),flag],cwd=executable.parent,timeout=5)
        errors.extend(inspect_result(result,"describe","auto","required",lock,digest)[1])
    for arguments in ([],["--render"],["--physics"],["--spawning"],*(["--"+mode] for mode in SKINNED_MODES),["--describe","extra"],["--native-fault","unknown","--device","0"*32,"--vertex","x","--pixel","y"]):
        result=run_process([str(executable),*arguments],cwd=executable.parent,timeout=5)
        try:
            rows=rows_from(result)
            require(result.returncode!=0 and not result.stderr and len(rows)==1 and rows[0]["error"]["operation"]=="scene-render-smoke.arguments","Malformed CLI did not reject before GPU access")
        except (ValueError,KeyError) as error: errors.append(str(error))
    print(json.dumps({"status":"FAIL" if errors else "PASS","device_accessed":False,"errors":errors}))
    return int(bool(errors))


def main() -> int:
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--executable",type=Path,required=True)
    parser.add_argument("--mode",choices=("describe","render","physics","spawning",*SKINNED_MODES,"faults"),default="describe")
    parser.add_argument("--cli-only",action="store_true")
    parser.add_argument("--device",default="auto")
    parser.add_argument("--shaders",type=Path)
    parser.add_argument("--skin-shaders",type=Path)
    parser.add_argument("--validation",choices=("required","off"),default="required")
    parser.add_argument("--validation-manifest",type=Path)
    parser.add_argument("--build-dir",type=Path)
    parser.add_argument("--output",type=Path)
    args=parser.parse_args()
    executable=args.executable.resolve()
    if not executable.is_file(): parser.error("Requires built SceneRenderSmoke executable")
    is_crowd = args.mode in crowd.MODES
    if is_crowd and (args.validation != "required" or not args.build_dir or
                     not executable.is_relative_to(args.build_dir.resolve())):
        parser.error("Crowd measurement requires validation and the executable's Release --build-dir")
    if (args.mode in SKINNED_MODES) != (args.skin_shaders is not None):
        parser.error("Only character, equipment and crowd modes require --skin-shaders")
    if args.cli_only:
        if args.mode!="describe" or args.device!="auto" or args.shaders or args.output or args.validation_manifest or args.validation!="required": parser.error("CLI-only accepts no native inputs")
        return cli_checks(executable)
    if sys.platform!="win32" or args.output is None: parser.error("Requires Windows and fresh --output")
    if args.mode!="describe" and (not re.fullmatch(r"[0-9a-f]{32}",args.device) or args.shaders is None): parser.error("Native mode needs explicit UUID and verified --shaders")
    if args.mode=="describe" and (args.device!="auto" or args.shaders or args.validation!="required"): parser.error("Description uses no GPU inputs")
    if args.mode=="faults" and args.validation!="required": parser.error("Fault qualification requires validation")
    output=args.output.absolute()
    try:
        shader_pipeline.no_links(output); output.mkdir(parents=True,exist_ok=False)
    except (OSError,ValueError) as error: parser.error(str(error))
    checkpoint = {"spawning": "21e", "physics": "18e", "character": "M06c",
                  "equipment": "M06f"}.get(args.mode, "13d")
    timeout = crowd.TIMEOUT if is_crowd else TIMEOUT_SECONDS
    summary={"schema_version":1,"checkpoint":"M06g" if is_crowd else checkpoint,"assignment_13":"NOT_RUN","status":"FAIL","qualification":"NOT_RUN","mode":args.mode,
             "started_utc":datetime.now(timezone.utc).isoformat(),"timeout_seconds_per_child":timeout,"runs":[],"errors":[]}
    started=time.monotonic(); exit_code=1
    try:
        lock=sha256(ROOT/"dependencies.lock.json"); inputs=source_inputs(); digest=foundation.source_digest(inputs)
        summary.update(dependency_lock_sha256=lock,source_sha256=digest,input_sha256=inputs,executable_sha256=sha256(executable),
                       git_revision=command_output(["git","rev-parse","HEAD"]),git_status=command_output(["git","status","--short"]))
        tool_names=("scene_render_smoke.py","character_crowd.py","offscreen_smoke.py","offscreen_faults.py","presentation_faults.py","shader_pipeline.py","graphics_device_smoke.py","graphics_probe.py","process_runner.py","toolchain_report.py","windows_unelevated.py")
        summary["tool_inputs"]={name:sha256(ROOT/"tools"/name) for name in tool_names}
        manifest=None; validation=None
        skin_manifest = skinned_vertex = None
        if args.mode in SKINNED_MODES:
            skin_manifest, skinned_vertex = skin_shader_inputs(args.skin_shaders.absolute())
            summary["skin_shader_manifest"] = skin_manifest
        if args.mode!="describe":
            manifest,vertex,pixel=shader_inputs(args.shaders.absolute()); summary["shader_manifest"]=manifest
            if args.validation=="required":
                if args.validation_manifest is None: raise Unavailable("Required validation needs locked --validation-manifest")
                validation=validation_tools(args.validation_manifest.resolve(),lock)
                summary["validation_tools"]={"manifest_path":str(args.validation_manifest.resolve()),"manifest_sha256":sha256(args.validation_manifest),"receipt":validation}
                summary["process_security"]=check_layer_process()
        settings=output/"vk_layer_settings.txt"; settings.write_text("# Required core/synchronization and NVRHI validation; no overrides.\n",encoding="utf-8")
        implicit=output/"implicit-layers-empty"; implicit.mkdir()
        environment,summary["layer_environment"]=layer_environment(validation,settings,implicit)
        toolchain = collect(args.build_dir.resolve() if args.build_dir else None)
        (output/"environment.json").write_text(json.dumps(toolchain,indent=2)+"\n",encoding="utf-8")
        if is_crowd:
            require(toolchain.get("cmake_inputs", {}).get("CMAKE_BUILD_TYPE") == "Release",
                    "Crowd measurement requires a Release build")
            summary["crowd"] = {"before": crowd.host_inventory(output)}
        modes=FAULTS if args.mode=="faults" else (args.mode,)
        for mode in modes:
            command=[str(executable),"--native-fault",mode] if args.mode=="faults" else [str(executable),"--"+mode]
            if args.mode!="describe": command += ["--device",args.device,"--vertex",str(vertex),"--pixel",str(pixel)]
            if args.mode in ("render", "physics", "spawning", *SKINNED_MODES): command += ["--output",str(output/"readbacks"),"--validation",args.validation]
            if args.mode in SKINNED_MODES:
                command += ["--skinned-vertex", str(skinned_vertex)]
            result=run_process(command,cwd=executable.parent,timeout=timeout,env=environment)
            (output/(mode+".jsonl")).write_text(result.stdout,encoding="utf-8"); (output/(mode+".stderr.log")).write_text(result.stderr,encoding="utf-8")
            comparisons=[]
            if args.mode=="faults": rows,errors=inspect_fault(result,mode,args.device,lock,digest)
            elif args.mode=="physics": rows,errors,comparisons=inspect_physics(result,args.device,args.validation,lock,digest,output/"readbacks")
            elif args.mode=="spawning": rows,errors,comparisons=inspect_spawning(result,args.device,args.validation,lock,digest,output/"readbacks")
            elif is_crowd:
                rows, errors, comparisons = inspect_crowd(
                    result, args.device, lock, digest, output/"readbacks", mode, summary["crowd"])
            elif args.mode in SKINNED_MODES:
                rows, errors, comparisons = inspect_character(
                    result, args.device, args.validation, lock, digest, output/"readbacks", mode)
            else: rows,errors,comparisons=inspect_result(result,mode,args.device,args.validation,lock,digest,output/"readbacks")
            summary["runs"].append({"mode":mode,"command":command,"process_exit_code":result.returncode,"timed_out":result.timed_out,"cleanup_errors":list(result.cleanup_errors),"records":rows,"comparisons":comparisons,"errors":errors})
            summary["errors"].extend(errors)
            if not is_crowd and args.mode in ("render", "physics", "spawning", *SKINNED_MODES):
                fixtures = {"spawning": spawning_fixture, "physics": physics_fixture,
                            "render": fixture, "character": character_fixture,
                            "equipment": equipment_fixture}
                oracles = {"spawning": lambda case: spawning_reference(spawning_fixture(case)["phase"] == "occupied"),
                           "physics": physics_reference, "render": reference, "character": character_reference,
                           "equipment": equipment_reference}
                for case in range(len(comparisons)):
                    expected, oracle = fixtures[args.mode](case), oracles[args.mode](case)
                    raw=(output/"readbacks"/expected["color_file"]).read_bytes()
                    raster.write_png(output/(expected["name"]+".png"),oracle.width,oracle.height,raw)
                    raster.write_png(output/(expected["name"]+"-reference.png"),oracle.width,oracle.height,oracle.color)
        require(source_inputs()==inputs and sha256(executable)==summary["executable_sha256"],"Compiled inputs changed during run")
        require({name:sha256(ROOT/"tools"/name) for name in tool_names}==summary["tool_inputs"],"Verification tools changed during run")
        if validation is not None: require(validation_tools(args.validation_manifest.resolve(),lock)==validation,"Validation tools changed during run")
        if manifest is not None: require(shader_inputs(args.shaders.absolute())[0]==manifest,"Shaders changed during run")
        if skin_manifest is not None:
            require(skin_shader_inputs(args.skin_shaders.absolute())[0] == skin_manifest,
                    "Character shader changed during run")
        if is_crowd and integer(summary["crowd"].get("client_peak_bytes")):
            report = summary["crowd"]
            # Count the scratch variant and reserve space for the final summary fields.
            retained = sum(path.stat().st_size for path in output.rglob("*") if path.is_file())
            retained += len(json.dumps(summary, indent=2).replace("\n", "\r\n")) + 1024
            peak = crowd.supervisor_peak()
            combined = peak + report["client_peak_bytes"]
            report.update(supervisor_peak_bytes=peak, combined_peak_bound_bytes=combined,
                          evidence_bound_bytes=retained)
            require(0 < peak <= 512 * crowd.MIB and combined <= 2560 * crowd.MIB and
                    retained <= 256 * crowd.MIB, "Crowd supervisor or evidence exceeded budget")
            if not summary["errors"]:
                shader_pipeline.contained(output/"readbacks", crowd.VARIANT).unlink()
        if not summary["errors"]:
            summary["status"]="NOT_RUN" if args.validation=="off" else "PASS"
            if args.mode!="describe" and args.validation=="required": summary["qualification"]="PASS"
            exit_code=0
    except Unavailable as error: summary.update(status="NOT_RUN",errors=[str(error)]); exit_code=3
    except (OSError,ValueError,TypeError,KeyError) as error: summary["errors"].append(str(error))
    finally:
        summary.update(exit_code=exit_code,elapsed_seconds=round(time.monotonic()-started,3),finished_utc=datetime.now(timezone.utc).isoformat())
        (output/"summary.json").write_text(json.dumps(summary,indent=2)+"\n",encoding="utf-8")
    print(json.dumps({"status":summary["status"],"qualification":summary["qualification"],"exit_code":exit_code,"summary":str(output/"summary.json")}))
    return exit_code

if __name__=="__main__": raise SystemExit(main())

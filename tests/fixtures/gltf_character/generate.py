"""Reproduce the original Shark M06a rig and its companion buffer offline."""
import json
from pathlib import Path
import struct


root = Path(__file__).resolve().parent
binary = bytearray()
views = []


def view(layout, *values, **fields):
    data = struct.pack("<" + layout, *values)
    views.append({"buffer": 0, "byteOffset": len(binary), "byteLength": len(data), **fields})
    binary.extend(data)


view("12f", 0, 0, 0, 1, 0, 0, 0, 1, 0, 1, 1, 0, target=34962)
view("32B", 0, 0, 0, 0, 255, 0, 0, 0,
     0, 1, 0, 0, 170, 85, 0, 0,
     1, 0, 0, 0, 204, 51, 0, 0,
     1, 0, 0, 0, 255, 0, 0, 0, byteStride=8, target=34962)
identity = [1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1]
inverse_tip = identity.copy()
inverse_tip[13] = -1
view("32f", *identity, *inverse_tip)
view("2f", 0, 1)
view("8f", 0, 0, 0, 1, 0, 0, 1, 0)
view("6f", 0, 0, 0, 0.25, 0, 0)
document = {
    "asset": {"version": "2.0", "generator": "Shark original two-joint strip"},
    "buffers": [{"uri": "rig.bin", "byteLength": len(binary)}],
    "bufferViews": views,
    "accessors": [
        {"bufferView": 0, "componentType": 5126, "count": 4, "type": "VEC3",
         "min": [0, 0, 0], "max": [1, 1, 0]},
        {"bufferView": 1, "componentType": 5121, "count": 4, "type": "VEC4"},
        {"bufferView": 1, "byteOffset": 4, "componentType": 5121, "normalized": True,
         "count": 4, "type": "VEC4"},
        {"bufferView": 2, "componentType": 5126, "count": 2, "type": "MAT4"},
        {"bufferView": 3, "componentType": 5126, "count": 2, "type": "SCALAR",
         "min": [0], "max": [1]},
        {"bufferView": 4, "componentType": 5126, "count": 2, "type": "VEC4"},
        {"bufferView": 5, "componentType": 5126, "count": 2, "type": "VEC3"},
    ],
    "meshes": [{"primitives": [{"mode": 5, "attributes": {
        "POSITION": 0, "JOINTS_0": 1, "WEIGHTS_0": 2}}]}],
    "nodes": [{"name": "Tip", "translation": [0, 1, 0]},
              {"name": "Strip", "mesh": 0, "skin": 0},
              {"name": "Root", "children": [0]}],
    "skins": [{"name": "Rig", "joints": [2, 0], "skeleton": 2, "inverseBindMatrices": 3}],
    "animations": [{"name": "Turn", "samplers": [
        {"input": 4, "output": 5, "interpolation": "LINEAR"},
        {"input": 4, "output": 6, "interpolation": "STEP"}],
        "channels": [{"sampler": 0, "target": {"node": 0, "path": "rotation"}},
                     {"sampler": 1, "target": {"node": 2, "path": "translation"}}]}],
    "scenes": [{"nodes": [1, 2]}],
    "scene": 0,
}
(root / "rig.bin").write_bytes(binary)
(root / "rig.gltf").write_text(json.dumps(document, indent=2) + "\n", encoding="utf-8", newline="\n")

# Two-joint strip

Shark contributors authored this offline fixture on 2026-12-12 under the
[MIT license](LICENSE). It uses original geometry and animation data. Run
`generate.py` to reproduce `rig.gltf` and `rig.bin` with Python 3.11 or later.
Tests read the saved files directly and build malformed variants in memory.

The four vertices of a unit strip carry interleaved byte joint indices and
normalized byte weights. Generating flat normals expands them in the order
0, 1, 2, 2, 1, 3. The source node order is Tip, Strip, Root. Traversal visits
Strip, Root, Tip, so source indices cannot be used as output references. Tip
starts one meter above Root and its inverse bind translates down one meter.
Over one second Turn rotates Tip by half a turn about Z using LINEAR keys and
moves Root by 0.25 m along X at the final STEP key.

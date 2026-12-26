# M07h. Connected HUD components

2026-12-26. Started at `0ff5632` on `main`, after
[M07g](M07g-wayfarer-social.md). See
[ADR 0097](../architecture/0097-wayfarer-connected-hud.md), the
[HUD contract](../wayfarer-connected-hud.md) and the
[M07 plan](../roadmap/reference-game-plan.md).

## Delivered

`ConnectedHud` reads the existing entry, combat and movement owners.
It retains confirmed health, target and cooldown observations, separates
pending actions and prediction, and keeps the last display during recovery.
A new session or combat life needs a new HUD owner.
The client pump routes one frame at a time, returning unrelated frames and
retaining partial-update errors and any already produced combat effects.
The loopback development server and connected client provide an actual
two-process path. The client displays a prepared static scene and the live
HUD. Tab cycles through confirmed targets. A host-supplied UI capture flag suppresses movement while connection
polling and rendering continue. A separate unit test checks held input.

Disconnected inventory inspections can be collected once by a trusted host
with fenced delivery. The original request, session and writer remain in the
receipt, including through a regional cut.

A server host can publish quest progress from an original, ready inventory
inspection to the actual current player. The bounded WQ v1 message uses
player wire kind 16. Its session, epoch, stream, life and bag revision
fence the client observation. The client host must pass frames received
from the bound TLS transport. Older clients reject the new kind, so sending
requires a compatible client.

The client-only `SharkWayfarerClient` target appends a depth-free
Shark Five overlay to a prepared viewport request. The scene and existing
skin data remain intact. Geometry, clipping and upload limits are checked.
The [coverage manifest](../coverage/requirements.json) maps the new
operations to the connected and viewport cases.

## Verification

Windows Debug passed 11/11 in 23.27 s
(`out/M07h-work/regression.xml`). The selection covers HUD state, quest
publication over real local TLS, handoff, quest and entry regressions,
network wire and mTLS direction, viewport preparation, boundary and scene
qualification. The final viewport layout test passed separately with the
real viewport request validator (`out/M07h-work/layout.xml`). The final
pump, layout and coverage selection passed 3/3 in 13.29 s
(`out/M07h-work/host-final.xml`). Target cycling's focused layout/input
test passed in `target-layout.xml`. The host recovery and affected server
selection passed 10/10 in 22.13 s (`out/M07h-work/host-regression.xml`).
The final HUD, boundary and coverage selection passed 5/5 in 25.01 s
(`out/M07h-work/completion.xml`).
The client and server dependency checks and their boundary fixture passed.
The final native client and server boundary output is in `boundary-final.log`.
An initial direct invocation selected the MSYS CMake instead of the native
tool and failed path checks. A later wrapper invocation was malformed and
created an ignored root CMake cache and `CMakeFiles`; native
`shark_check_runtime_boundary` then passed.

WSL2 Ubuntu ASan/UBSan passed 8/8 in 17.29 s
(`out/M07h-work/wsl-checked/tests.xml`) for the connected state, network
and regional paths. The separate development-server build and startup smoke
also passed in that environment (`out/M07h-work/wsl-dev/smoke.log`).
The layout fixture is client-only and was tested on Windows.

The offscreen fixture used explicit adapter UUIDs, required Vulkan validation,
the pinned scene shaders and a 160 by 120 readback. It passed 28 assertions
each on the RTX 4070 Laptop (driver 32.0.16.1656) and Intel UHD
(32.0.101.7088). The independent raw check found 3,150 changed color pixels
on each GPU, unchanged scene depth and a maximum one-byte color difference
between GPUs. Validation reported zero warnings, errors or dropped messages.
See `gpu-rtx-standard.log`, `gpu-intel-standard.log`,
`gpu-independent.log` and the raw files under `out/M07h-work/`.
The pinned validation DLL SHA-256 is
`d0af365418cf7d1a126bf40bded958cc5bc8acb348bf68779ab64919c83e4e05`.
The test shader fixture SHA-256 is
`e8604dbb9774846f6a5752f18f4887a9dc40479bac615b8b17b09ad0bdff42ad`.
The separate-process test passed serially on both GPUs with required
validation, a previously prepared local package and the test certificates.
RTX rendered 98 frames and advanced from server tick 32 to 101. Intel
rendered 96 frames and advanced from tick 26 to 98. Both received quest
and combat updates while the simulated UI capture flag held movement.
No validation diagnostics were reported. See
`connected-rtx-target.log` and `connected-intel-target.log`.
A synthetic held-key test separately checks input suppression. This does
not replace actual UI focus interaction.

Two earlier RTX launches failed to find validation because the elevated
loader ignored its layer path. The successful serial runs used the existing
standard-user helper and pinned layer. Evidence and failed logs are retained.
The first GPU fixture build also rejected a deprecated filesystem call.
Replacing it with the supported path constructor fixed the build.
One later connected-client run exited without its expected report, with no
diagnostic. A repeat of the unchanged binary and the final rebuilt runs
passed. The CLI now flushes and checks report output, but the original cause
remains unknown. Preserve `connected-rtx-final.log`.
Manual UI and audible checks remain paused.

## Remaining M07h work

The standalone connected client currently displays a static prepared scene.
Integrate dynamic replica rendering.
Replace the host-supplied capture flag with actual UI focus routing, and
complete the relevant actual display checks when manual UI testing resumes.
Do not call M07h or full REQ-M07 complete from these results. M07i remains
the inventory, trade, party and chat controls checkpoint.

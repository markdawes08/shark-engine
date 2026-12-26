# M07h. Connected replica display

2026-12-26. Continued from the [connected HUD handoff](M07h-wayfarer-hud.md)
at `16fa4d8` on `main`. Follow [ADR 0098](../architecture/0098-wayfarer-connected-replicas.md)
and the [replica contract](../wayfarer-connected-replicas.md).

## Delivered

The local development host publishes each authorized player's existing
interest stream and accepts replication controls through the regional owner.
The connected client applies the stream to its bound `ReplicaClient`, returns
ACKs or requests resynchronization using the shared session sequence, and
renders the current presentation sample as bounded, depth-tested box proxies.
Baseline loss or disconnection removes those proxies. The HUD remains the last
overlay. The client keeps sampling changed poses through the interpolation
endpoint, retaining the endpoint rebuild while minimized. Viewport construction
checks the full candidate before publishing it.

The host now spawns its two development characters above the resident cell's
floor. It also preserves terminal entry exchanges long enough to send their
queued rejection and logs entry or transport failures.

These are visual development proxies, including the local player's public
replica. They do not identify combat targets or provide character rigs or
equipment. The server world and arbitrary prepared scene do not share a
verified world/frame identity; placement assumes numerically aligned frames.
This is not qualification of seamless rendering or alignment. Actual UI focus,
visual picking and the remaining M07h work stay open.

## Verification

Windows Debug passed 10/10 selected boundary, Wayfarer entry/HUD, regional,
replication and viewport tests (`out/M07h-replicas/regression.xml`). The
scene-qualification fixture passed separately (`coverage-test.log`). The focused
viewport layout and sampling test passed after the interpolation change
(`sampling-test.log`). Retained WSL2 Ubuntu ASan/UBSan rebuilt the changed
development host and passed 8/8
selected boundary, Wayfarer, regional and replication checks
(`out/M07h-replicas/wsl-final-host.log`).

The offscreen proxy fixture passed 35 assertions on each local GPU, with
required Vulkan validation and no diagnostics. Independent 160 by 120 readbacks
showed 220 changed color pixels and 220 changed depth pixels on each device;
the two color results matched. These controlled-camera readbacks establish the
proxy rendering path, not visibility in an arbitrary prepared package.
See `gpu-rtx.log`, `gpu-intel.log` and `gpu-independent.log` under
`out/M07h-replicas/`.

The final separate-process fixture passed on RTX and Intel with two authenticated
clients, the prepared local package and required validation. Both clients
observed two replicas. Client B sent nine scripted movement commands through
the normal predictor on each run, while stationary client A observed three
committed horizontal changes on RTX and five on Intel for retained opaque
replica IDs. A then returned to one replica after B disconnected. A mismatched
account and certificate received the entry rejection before the two valid
clients connected. No graphics diagnostics were reported. The opaque IDs do
not identify which player changed position independently of the fixture's
controlled inputs. See `process-sampling-rtx.log`, `process-sampling-intel.log`
and their process directories under `out/M07h-replicas/`.

Earlier two-client runs failed because client B was rejected before entry.
The diagnostic run `process-rtx3` recorded the unavailable traversal footprint;
the unbound body had been spawned intersecting the floor and could leave the
resident vertical cell before entry. Moving both stored and native spawn
centers above the floor fixed the observed failure. A direct build attempt
without the MSVC environment also failed; the Windows developer wrapper
subsequently built the targets. Preserve these logs with the passing evidence.

Manual UI and audible testing remain paused. Full REQ-M07 remains NOT_RUN;
M07h still needs real focus routing and the outstanding display work described
above. M07i remains the inventory, equipment, trade, party and chat controls
checkpoint.

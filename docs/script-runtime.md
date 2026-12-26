# Script runtime and Lua API v1

21c adds [deferred runtime spawning](runtime-spawning.md) through an explicit
trusted-host grant. Owned template/source captures permit checked dynamic script
admission and removal; unrelated out-of-band inventory changes still reject.

19c adds [ScriptRuntime](../engine/core/include/shark/script_runtime.hpp), a
creating-thread Core owner over private Lua VMs. The caller supplies owned,
bounded source snapshots for enabled Script references in an existing Scene.
Core does no file I/O: the caller must establish ProjectFiles containment,
typed-path exclusion and source freshness before constructing snapshots. There
is no player script-upload endpoint or new scheduler. [Packaged snapshots](standalone-export.md#client-scripts)
support inert CPU inspection and [offline Runtime play](runtime-scenes.md#packaged-play).
The terminal `scene.run` remains a static integrity runner. The shared
[preview](physics-preview.md) runs client-presentation scripts for Editor and
terminal authors from captured project source.

## Lifecycle and limits

Creation captures enabled Script references and compiles their source in stable
entity-identity order, with one VM per entity. Each VM exposes optional globals
`on_init`, `on_update`, `on_fixed_update`, `on_contact_enter`, `on_contact_exit` and `on_destroy`; a missing callback
is a no-op, and a non-function callback fails. The owner calls `start`, `update`,
`fixed_update` and `stop` explicitly on the creating thread and supplies the
same Scene each time. A weak Scene lease admits only one ScriptRuntime owner;
it expires on stop, close, destruction or failed creation without retaining a
Scene pointer. The lease is separate from the physics write lease. Enabled Script
identity, generation, scope and settings are rechecked at each pass; out-of-band
changes require a new owner. Only checked runtime spawning adopts dynamic entries.
Start and update run in stable identity order; teardown follows reverse actual
initialization order. A stale or changed entity is not called
at teardown: it is counted as discarded with an owned contextual error. Explicit
`stop` rejects while deferred Scene mutations are pending, without consuming
callbacks; the host can drain and retry, or use `close` to discard remaining
callbacks and report their count. Logs remain drainable after stop or close.

M04d adds checked server-host `suspend_entity`/`resume_entity` subtree lifecycle.
Suspend destroys in reverse order, releases VMs and cleans transitive
requester-owned runtime roots while preserving source records and mutation-ID
watermarks. Resume creates fresh VMs from the original captured sources after
body initialization. Suspended entries receive no update/contact callbacks.
Cleanup remains possible after spawn-grant revocation; resume of spawned entries
still requires the active grant. Owned lifecycle reports retain partial effects.
The [gameplay lifecycle contract](gameplay-lifecycle.md) connects these operations
to authoritative disconnect, death, reconnect and respawn.
`ScriptRuntimeStats::instance` is a nonzero process-local incarnation, stable
through VM suspension/resume and stop. A replacement owner gets a fresh identity;
this observation is not gameplay authority.

The host calls fixed updates from an existing scheduler. The first tick may be
zero; subsequent ticks must be consecutive and fit a signed 64-bit Lua integer.
Host-supplied deltas must be finite, between zero and one second inclusive. A
callback failure faults the owner and stops the pass. Earlier effects and Lua
state are not rolled back; explicit stop still attempts eligible teardown and
reports failures. A failed load does not publish a runtime. New Script components
or changed source/settings are not silently adopted into a live owner outside
the explicit runtime spawning path.

At most 64 source snapshots of 32 KiB each and 2 MiB total are admitted. Configured
instance count is at most 64; total possible VM memory is at most 64 MiB and the
sum of per-pass instruction budgets at most ten million. Default configuration
allows 16 VMs, 4 MiB each and 100,000 instructions per call. Up to 256 owned log
entries and 64 KiB of message text may be queued; each nonempty valid UTF-8 log
message is at most 256 bytes without controls. A full log sink fails the current
callback. As in [19a](lua-vm.md), the instruction hook does not meter native
library work or guarantee a wall-clock deadline; this is not a hostile-code
sandbox.

## Authority and API

The host explicitly chooses a profile. `server_gameplay` requires a Region Scene;
`client_presentation` accepts an Authored or Replica Scene and cannot attach to a
Region Scene. A Scene scope is not itself proof of authentication or distributed
ownership: the trusted host must own the actual region and authority fence.
Client scripts cannot write Scene state. Server scripts may change the checked
self Name only in `on_fixed_update`; load, init, frame update and destroy cannot
write it. Existing Scene write/physics leases remain authoritative and can
reject the operation. The checked [Lua physics surface](physics-lua.md) requires an explicit host-supplied world and has its own server/contact authority rules. No binding exposes native registry pointers, networking, inventory, currency or arbitrary file access.

Every script starts with `shark.api_version == 1`. This is ordinary mutable
per-VM Lua data for discovery, not an authority token. The implemented functions
have exact argument counts and types:

| Entry | Behavior |
| --- | --- |
| `shark.entity.name()` | Read checked self Name. |
| `shark.entity.position()` | Return self's local translation as x, y, z; not a global cell position. |
| `shark.entity.camera_near()` | Return checked Camera near clip; fail if absent. |
| `shark.entity.set_name(text)` | Set a valid Name only in server fixed update. |
| `shark.audio.play()`, `pause()`, `resume()`, `stop()` | Control the enabled AudioSource on self during [client play](audio-play.md#lua-api-v1). |
| `shark.audio.set_volume(value)`, `shark.audio.set_looping(enabled)` | Supply a finite number in [0, 1] or a boolean respectively. Overrides stay local to this attachment. |
| `shark.hud.show(score, paused, game_over, restart)` | Set the [play HUD](play-hud.md#lua) in a client init, update, fixed or contact callback. Pass an int32 or nil and three booleans. |
| `shark.input.action(name)` | Read a declared action in a client fixed callback with host input. |
| `shark.time.tick()` | Return the host's current fixed tick. |
| `shark.time.delta()` | Return the current host-supplied delta in seconds. |
| `shark.log.info(text)` | Append a bounded owned log entry. |
| `shark.math.clamp(value, minimum, maximum)` | Clamp finite numbers; reject invalid types, nonfinite values and reversed ranges. |

Each entity operation resolves its owned generational reference again and never
retains component pointers. API and callback errors include script/entity context.
The [coverage manifest](coverage/requirements.json) maps these entries to their
valid/invalid fixtures and a real Lua exercise in FeatureWorld.

## Reading actions

```lua
function on_fixed_update()
    local jump = shark.input.action("jump")
    if jump.pressed then shark.log.info("jump") end
end
```

Each lookup returns a fresh table with boolean `held`, `pressed`, `released`
and `repeated` fields. A tap can be both pressed and released in one tick.
Changing the table cannot affect another read. An unknown name, wrong
argument count or type, missing frame, server profile or other callback
raises a script error.

The client host passes a [frame](input-actions.md) to
`ScriptRuntime::fixed_update`, with or without its physics world. Its tick
is the callback tick. The frame is borrowed only during that call. Existing
tick-only overloads still run scripts that do not need input. [Play
operations](physics-preview.md#play-input) supply frames even on idle ticks.

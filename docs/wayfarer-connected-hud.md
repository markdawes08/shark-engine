# Wayfarer connected HUD

`ConnectedHud` binds an accepted [entry](wayfarer-entry.md) to its matching
CombatClient and optional MovementPredictor. The host refreshes it after
those owners consume verified server frames. Its snapshot retains confirmed
health, targets, cooldown and results alongside separately marked prediction,
pending actions and recovery. Target selection accepts only the current
confirmed target list. The host reports an action as pending only after
admission. A watermark without a retained outcome displays an unknown
result, not an invented success.

On a dropped connection, call `recover` and retain the last display as stale.
Construct a new HUD for a new session or combat life. Internal region handoff
keeps the original binding. Reading or composing the HUD does not advance or
pause gameplay.

The regional host may publish quest progress after taking a ready
`InspectInventory` receipt. `publish_quest_view` checks the actual player,
session and writer. The bounded quest frame contains no other player's
inventory. The client host demultiplexes frames from the same verified TLS
connection and passes the quest frame to `receive_quests`. The HUD checks
the session, epoch, stream, life and bag revision before replacing its display.
The new message kind has no capability negotiation. Publish it only to a
client that supports it, because older clients reject unknown kinds.

`ConnectedHudPump` reads at most one frame from that connection per call.
It routes combat and quest frames to their existing owners and returns
unrelated frames for the host to dispatch. On a partial update it retains
the original frame, error and any already produced combat effects. The host
polls TLS and schedules gameplay independently of this display work.

The optional `SharkWayfarerClient` target appends an overlay with connection,
health, selected target, action status and the first quest. Text scales to
the framebuffer and clips at its edge. The existing viewport validates the
result and owns GPU resources. Small views below 64 pixels preserve the scene
without an overlay.

The standalone `WayfarerDevHost` and `WayfarerConnected` processes run a
local development session using explicitly supplied test credentials. The
client renders a prepared scene with the live HUD and
[development replica proxies](wayfarer-connected-replicas.md). It can suppress
movement while a host-supplied UI capture flag is set, while continuing to
pump the connection and render. Tab cycles through confirmed targets while
the window has input focus. Actual UI focus integration remains open. Manual UI testing
remains paused. The [handoff](handoffs/M07h-wayfarer-hud.md) records the
implementation and next work.

`WayfarerDevHost SCRATCH_DIR TLS_FIXTURE_DIR DURATION_MS` creates a fresh
database under the supplied scratch directory and prints a JSON line with
the loopback port, DNS name and two account and character IDs. The repository
fixtures under `tests/fixtures/network` are public test credentials for
local development only. The host runs for at most 600,000 milliseconds.

Start `WayfarerConnected` with `--package` pointing to a prepared startup
file and `--ca`, `--certificate`, `--key`, `--dns`, `--port`,
`--account` and `--character` matching the host output and fixtures.
Optional `--device`, `--duration-ms` and `--validation` select the GPU,
duration and graphics validation. `--hidden --ui-focus` is used by the
automated process test. Use fresh scratch data and preserve the test-only
credential boundary.

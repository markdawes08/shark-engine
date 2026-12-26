# Wayfarer connected replicas

`WayfarerDevHost` publishes the existing interest stream for each authorized
connected player and routes that player's replication controls back through the
regional owner. `WayfarerConnected` binds a `ReplicaClient` to its accepted
session, applies verified replication frames and sends acknowledgements or a
resynchronization request with the shared session sequence. It drops the
baseline on a replication gap or lost connection. A new session needs a new
replica owner.

The viewport samples the replica history with a 100 ms presentation delay and
continues sampling changed poses through the final endpoint, including after
restoring an iconified window. It appends a bounded box for each current
replica, including the local player's public replica. Full replicated
transforms and the scene render origin are applied before the existing camera
projection. The boxes are depth tested, and the HUD is added afterward. A
candidate exceeding viewport limits is rejected as a whole. These boxes are
visual only; they do not grant authority or identify combat targets.

The prepared package's scene and the development server's world currently have
no verified shared world or origin identity. This prototype assumes that their
numeric coordinate frames align. It does not validate the assumption or provide
real character rigs, equipment, or picking. Use a deliberately aligned scene
when evaluating it; a proxy outside the camera's view need not be visible.
The connected HUD and host options are described in the
[HUD contract](wayfarer-connected-hud.md).

For automated local checks, `--test-movement` supplies a short +X input through
the normal movement predictor after entry. UI capture suppresses it. The final
process report includes replica update, peak and final counts, and the number
of proxy instances installed into viewport requests. It also counts horizontal
position changes for the same opaque replica ID. These counts do not prove
visibility or identify which player moved.

# Assignment 19: Lua scripting checkpoints

Base: `16a0f63`, initially clean `main`. REQ-19 passes under current-machine
scope; see the [19d handoff](../handoffs/19d-script-preview.md). These checkpoints follow the
[testing policy](../testing-policy.md), not repeated full-project matrices.

| Checkpoint | Scope |
| --- | --- |
| 19a | Pin and privately integrate Lua; implement a bounded, owner-thread VM with controlled libraries, protected execution and useful errors. Verify portable CPU behavior, sanitizers and affected dependency boundaries. |
| 19b | Add Script component, persistence and shared human/terminal authoring using the existing retained owner and history. |
| 19c | Connect ordered lifecycle callbacks and a small checked entity/log/math/time API, separating server gameplay from client presentation; maintain the Lua manifest and FeatureWorld coverage. |
| 19d | Qualify diagnostics, runaway recovery, editing and execution through connected human and terminal workflows, with affected subsystem closure. |

19b records shared Script settings, prepared v4 compatibility and
the original Runtime and export restrictions. The [19c handoff](../handoffs/19c-script-runtime.md)
records the Core lifecycle and checked server/client API. The [19d handoff](../handoffs/19d-script-preview.md) records scoped source
capture, connected preview and recovery. [23c](../handoffs/23c-client-script-packages.md)
adds client script export and inspection. [23d](../handoffs/23d-packaged-runtime-play.md)
runs the validated bundle through the same offline simulation as preview.

Physics-specific scripting, queries and contact callbacks belong to assignment 20.
No player connection gains script upload or arbitrary server execution authority;
render-frame code cannot grant authoritative gameplay outcomes. Source remains
text, native Lua values stay private, and this VM is not a complete hostile-code
sandbox. One existing scheduler/Scene owner remains authoritative.

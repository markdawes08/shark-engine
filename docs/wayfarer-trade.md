# Wayfarer trade

Two living players on one persistent regional world can exchange a quantity
from one unequipped stack each. The host owns a single
[TradeServer](../games/wayfarer/server/include/shark/wayfarer/trade.hpp)
on the world thread. Keep the world and character authority alive through
the last settlement. There are 16 slots and each account can occupy one.

## Offer and confirm

1. Call `open` with two distinct players' current grants and actual ready
   TLS transports. The host gets a fresh trade ID and revision 1. Opening
   records neither approval. Keep the participant order stable for display.
2. For `offer`, supply the sender's command, inventory revision, stack ID
   and positive count. The host supplies its settled [inventory](wayfarer-inventory.md).
   Resolve the definition and limit from that stack. Each edit increments
   the trade revision and clears both confirmations, even for a repeated
   selection. Show the two offers and confirmation flags from `TradeView`.
3. Call `confirm` with the sender first and the other actual peer second.
   Both offers must be present. Each distinct approval targets the same
   revision. The second approval submits the pair. Two flags mean submitted.
   Wait for the worker outcome before reporting an exchange.
4. Before submission either participant may `cancel`. On disconnect or life
   change the host can `discard` a draft. A new session or life cannot
   inherit an approval. Discard unused drafts before closing the host.

Each player command uses the normal shared session sequence. Recheck the
grant, ready session, epoch, character and living target. An expired command,
foreign transport, stale revision or duplicate confirmation cannot edit the
draft or spend another sequence. A busy account prevents final admission.
A draft reserves no items. If a reward or other mutation gets there first,
the original bag sequences or revisions can fail. Inspect the bags again
and request fresh approvals for a new exchange.

## Commit and recovery

Keep the original offer order, trade ID and revision, both owners, inventory
sequences, bag revisions, stack IDs, definitions, limits and quantities.
Only the trusted server constructs a `TradeRequest`. The store checks both
owners and regional writers. Each bag gives up its offered units before
testing incoming capacity on a private copy. A full swap can free two slots.
Partial sums, excess quantities, incompatible limits and equipped stacks
cannot result in a partial exchange. Incoming units stack normally and new
stacks get recipient-local IDs. Gear, power and claimed quests stay intact.

One successful SQLite commit advances both sequences and bag revisions.
A business rejection advances both sequences alone and records the first
failing side's status in offer order. Malformed requests, stale writers,
sequence gaps and mismatches do not write. One ticket reserves both accounts
until a terminal take. A regional handoff retains both original admission
contexts, request, result and ticket. Wait for the frozen cut to resolve.

Call `take` with the trade ID even after a disconnect. No outcome means
keep polling the same ticket, including after a deadline. A terminal take
releases the slot. Save its original `trade.request` for reconciliation.
Delivery is host-only, normally `fenced`. Check the outcome and status.
Use authorized inventory reads for each player's current view.

After an uncertain write, drain and [recover](durable-recovery.md) before
retrying. The trusted host can resubmit that exact pair through
`RegionWorld::submit_trade` with both current peers and a fresh session
command, then use `take_trade`. The store executes a rolled-back pair only
if both sequences are still next. If committed, either retained receipt
resolves the original outcome without another debit. A changed request or
two expired receipts fail. Never assign replacement sequences to settle
uncertainty. Preserve the original request outside a process if recovery
must survive host loss. Drafts and runtime tickets are in memory.

See [ADR 0095](architecture/0095-wayfarer-trade.md) and the
[connected fixture](../tests/wayfarer_trade_cases.hpp). Player controls
and presentation follow in the [M07 plan](roadmap/reference-game-plan.md).

# ADR 0095. Wayfarer trades

Accepted 2026-12-26 for [M07f](../roadmap/reference-game-plan.md).

## Decision

Keep player consent in the [Wayfarer server](../wayfarer-trade.md). Each
player offers a quantity from one unequipped stack. Bind the participants
to their live sessions and combat lives. An edit invalidates both approvals.
Reserve both accounts on one worker ticket only when the second player
confirms the same revision. Drafts never lock a bag.

Use the [inventory journal](0092-wayfarer-inventory.md) of each character.
Each records the entire exchange at its own next sequence. The two sequences
and exact ordered request let either retained receipt resolve a retry.
SQLite commits the pair together. Two independent item grants could pay
one side twice or lose items if the owner stopped between writes. The
existing balance transfer service cannot represent stacks or equipment.

A submitted transaction belongs to the regional host. Its result can be
collected without either original connection. A successful exchange gives
no permission to send private information to a replacement session. Refresh
each player's own inventory through normal authorization.

## Consequences

Both current writers must belong to the same store. A new write rechecks
both inside the transaction. An earlier bag mutation can invalidate an offer,
so the host may need to reopen a negotiation. There is no escrow, currency,
offline trade or transfer between independent stores.

Schema 5 stays in place. Inventory payload v4 retains paired receipts in the
existing row limit. Servers that support only v1 through v3 cannot open a
database containing v4. Co-located cuts use version 7. The portable child
image and player wire formats are unchanged.

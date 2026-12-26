#pragma once

#include "shark/server/regions.hpp"
#include "shark/wayfarer/quest_view.hpp"

namespace shark::wayfarer {
// Publish only the original ready inventory completion for this still-current
// player. The trusted host obtains the completion by draining the world ticket.
[[nodiscard]] Result<void>
publish_quest_view(server::RegionWorld& world, storage::CharacterAuthority& authority,
                   const server::RegionGrant& grant, net::TlsTransport& transport,
                   const storage::RuntimeCompletion& completion, MonotonicTime now);
} // namespace shark::wayfarer

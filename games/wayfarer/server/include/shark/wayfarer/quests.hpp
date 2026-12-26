#pragma once

#include "shark/server/regions.hpp"
#include "shark/wayfarer/catalog.hpp"

#include <span>

namespace shark::wayfarer {

// The host supplies the authored-to-live identities from its world setup.
// Grants and combat lives may rotate without changing these bindings.
struct QuestNpc {
    AuthoredEntityId authored;
    WorldEntityId entity;
};

// Capture a committed event on the regional owner before the next tick.
// An earlier bag operation may still be waiting for a worker receipt.
class QuestChange final {
  public:
    [[nodiscard]] static Result<QuestChange> accept(const server::RegionWorld& world,
                                                    const server::RegionGrant& player,
                                                    const storage::Inventory& inventory,
                                                    QuestId quest, const Catalog& catalog,
                                                    std::span<const QuestNpc> bindings);

    [[nodiscard]] static Result<QuestChange> credit(const server::RegionWorld& world,
                                                    const server::RegionGrant& player,
                                                    const storage::Inventory& inventory,
                                                    QuestId quest);

    // Assign an operation only after earlier work settles. Repeated calls
    // return the same request, even after a reconnect or a newer observation.
    [[nodiscard]] Result<storage::InventoryRequest> prepare(const storage::Inventory& settled);

  private:
    QuestChange(const storage::Inventory& inventory, auto action)
        : observed_(inventory.high_watermark),
          request_{inventory.owner, 0, inventory.revision, action} {}
    std::uint64_t observed_;
    storage::InventoryRequest request_;
};

} // namespace shark::wayfarer

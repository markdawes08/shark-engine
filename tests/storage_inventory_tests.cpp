#include "fixtures/storage/fixture.hpp"
#include "store_test_hooks.hpp"

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <memory>
#include <utility>

namespace {
using namespace shark;
using namespace shark::storage;
using storage_fixture::account;
using storage_fixture::identity;
using storage_fixture::take;
using storage_fixture::world;
namespace fs = std::filesystem;
using Status = InventoryStatus;

const ItemDefinitionId rations{identity(500)};
const ItemDefinitionId axe{identity(501)};

struct Fixture {
    const fs::path parent = fs::current_path();
    const fs::path root = parent / ("shark-inventory-" + take(generate_stable_id()).to_string());
    const fs::path path = root / "World.db";
    std::unique_ptr<Store> store;
    InventoryOwner owner;
    RegionWriter writer;

    Fixture() : owner(create()), writer(claim(owner.character)) {}
    InventoryOwner create() {
        REQUIRE(fs::create_directory(root));
        store = take(Store::create(path, world()));
        take(store->provision_account(account()));
        const auto row =
            take(store->create_character(account(), 1, {Name{"Traveller"}, {world(), {}, {}}}));
        return {take(store->metadata()).id, row.account, row.character};
    }
    RegionWriter claim(net::CharacterId character) {
        const auto row = take(store->character(account(), character));
        return take(store->claim_region(character, row.entity, RegionId{identity(3)},
                                        RegionInstanceId{identity(4)}))
            .writer;
    }
    ~Fixture() {
        store.reset();
        std::error_code ignored;
        if (root.parent_path() == parent &&
            root.filename().string().starts_with("shark-inventory-"))
            fs::remove_all(root, ignored);
    }
    void reopen() {
        store.reset();
        store = take(Store::open(path, world()));
    }
    Inventory read() const {
        auto result = take(store->inventory({owner, 0, 0, InspectInventory{}}, writer));
        REQUIRE(result.status == Status::observed);
        CHECK_FALSE(result.replayed);
        return std::move(result.snapshot);
    }
    Inventory apply(std::uint64_t sequence, std::uint64_t revision, auto action,
                    Status expected = Status::committed) {
        auto result = take(store->inventory({owner, sequence, revision, action}, writer));
        REQUIRE(result.status == expected);
        CHECK_FALSE(result.replayed);
        CHECK(result.snapshot.high_watermark == sequence);
        return std::move(result.snapshot);
    }
};
} // namespace

TEST_CASE("inventory fills partial stacks in slot order and conserves split and merged units",
          "[storage-inventory]") {
    Fixture f;
    CHECK(f.read() == Inventory{f.owner});
    f.apply(1, 1, GrantItem{rations, 13, 10});
    f.apply(2, 2, SplitStack{1, 4, 5});
    CHECK(f.apply(3, 3, GrantItem{rations, 6, 10}) ==
          Inventory{f.owner,
                    4,
                    3,
                    3,
                    {{0, 1, rations, 10, 10}, {1, 2, rations, 4, 10}, {4, 3, rations, 5, 10}}});
    f.apply(4, 4, MergeStacks{3, 2, 2});
    f.apply(5, 5, MergeStacks{3, 2, 3});
    f.apply(6, 6, SplitStack{1, 4, 2});
    f.apply(7, 7, MergeStacks{4, 2, 2}, Status::capacity_exceeded);
    f.apply(8, 7, SplitStack{3, 2, 1}, Status::missing_stack);
    f.apply(9, 7, SplitStack{4, 2, 2}, Status::insufficient_units);
    f.reopen();
    CHECK(f.read() ==
          Inventory{f.owner,
                    7,
                    9,
                    4,
                    {{0, 1, rations, 8, 10}, {1, 2, rations, 9, 10}, {4, 4, rations, 2, 10}}});
    CHECK(take(f.store->operation_stream(account())).high_watermark == 0);
}

TEST_CASE("a grant must fit in full even when some existing stacks have space",
          "[storage-inventory]") {
    Fixture f;
    auto expected = f.apply(1, 1, GrantItem{rations, 149, 10});
    REQUIRE(expected.stacks.size() == 15);
    expected.high_watermark = 2;
    CHECK(f.apply(2, 2, GrantItem{rations, 12, 10}, Status::capacity_exceeded) == expected);
    f.apply(3, 2, GrantItem{axe, 1, 1});
    f.apply(4, 3, GrantItem{axe, 1, 1}, Status::capacity_exceeded);
    f.apply(5, 3, GrantItem{rations, 1, 11}, Status::incompatible_item);
    f.apply(6, 3, MergeStacks{16, 15, 1}, Status::incompatible_item);
    f.apply(7, 3, GrantItem{rations, 1, 10});
    f.reopen();
    const auto full = f.read();
    REQUIRE(full.stacks.size() == 16);
    for (std::uint16_t i = 0; i < 15; ++i)
        CHECK(full.stacks[i] == ItemStack{i, i + 1U, rations, 10, 10});
    CHECK(full.stacks.back() == ItemStack{15, 16, axe, 1, 1});
}

TEST_CASE("inventory keeps eight exact outcomes through pruning and restart",
          "[storage-inventory]") {
    Fixture f;
    const InventoryRequest occupied{f.owner, 3, 3, SplitStack{1, 5, 1}};
    f.apply(1, 1, GrantItem{rations, 7, 20});
    f.apply(2, 2, SplitStack{1, 5, 3});
    auto failed = take(f.store->inventory(occupied, f.writer));
    REQUIRE(failed.status == Status::occupied_slot);
    CHECK(failed.snapshot.revision == 3);
    CHECK_FALSE(failed.replayed);
    f.apply(4, 3, MergeStacks{2, 1, 3});
    for (std::uint64_t sequence = 5; sequence <= 10; ++sequence)
        f.apply(sequence, sequence - 1, GrantItem{rations, 1, 20});
    f.reopen();
    failed.replayed = true;
    CHECK(take(f.store->inventory(occupied, f.writer)) == failed);
    CHECK_FALSE(f.store->inventory({f.owner, 3, 3, SplitStack{1, 5, 2}}, f.writer));
    CHECK_FALSE(f.store->inventory({f.owner, 12, 10, GrantItem{axe, 1, 1}}, f.writer));
    f.apply(11, 3, SplitStack{1, 5, 1}, Status::stale_revision);
    f.reopen();
    CHECK_FALSE(f.store->inventory(occupied, f.writer));
    CHECK(f.read() == Inventory{f.owner, 10, 11, 2, {{0, 1, rations, 13, 20}}});
}

TEST_CASE("inventory validates durable ownership and the current writer even on retry",
          "[storage-inventory]") {
    Fixture f;
    take(f.store->provision_account(account(2)));
    const InventoryRequest grant{f.owner, 1, 1, GrantItem{axe, 1, 1}};
    auto foreign = grant;
    foreign.owner.account = account(2);
    CHECK_FALSE(f.store->inventory(foreign, f.writer));
    CHECK_FALSE(f.store->inventory({f.owner, 1, 1, SplitStack{1, 16, 1}}, f.writer));
    CHECK_FALSE(f.store->inventory({f.owner, 1, 1, MergeStacks{1, 1, 1}}, f.writer));
    CHECK_FALSE(f.store->inventory({f.owner, 1, 1, GrantItem{axe, 0, 1}}, f.writer));
    const auto first = take(f.store->inventory(grant, f.writer));
    REQUIRE(first.status == Status::committed);
    const auto original = f.writer;
    f.writer = take(f.store->commit_region({RegionTransferId{identity(42)}, original,
                                            RegionId{identity(5)}, RegionInstanceId{identity(6)},
                                            20, 7, 6, 40, take(sha256({}))}))
                   .writer;
    CHECK_FALSE(f.store->inventory(grant, original));
    CHECK_FALSE(f.store->inventory({f.owner, 2, 2, GrantItem{axe, 1, 1}}, original));
    CHECK(take(f.store->inventory(grant, f.writer)) ==
          InventoryResult{Status::committed, first.snapshot, true});
    take(f.store->revoke_account(account()));
    CHECK_FALSE(f.store->inventory(grant, f.writer));
}

TEST_CASE("inventory commit uncertainty resolves to one durable grant", "[storage-inventory]") {
    for (const auto phase : {detail::WritePhase::after_write, detail::WritePhase::after_commit}) {
        CAPTURE(phase);
        Fixture f;
        const InventoryRequest grant{f.owner, 1, 1, GrantItem{rations, 4, 10}};
        static thread_local detail::WritePhase fault;
        fault = phase;
        detail::set_write_fault_hook([](detail::WritePhase at) noexcept { return at == fault; });
        const auto result = f.store->inventory(grant, f.writer);
        detail::set_write_fault_hook(nullptr);
        REQUIRE_FALSE(result);
        CHECK(result.error().code == ErrorCode::io_failure);
        f.reopen();
        const bool committed = phase == detail::WritePhase::after_commit;
        CHECK(f.read().high_watermark == (committed ? 1U : 0U));
        CHECK(take(f.store->inventory(grant, f.writer)).replayed == committed);
        CHECK(f.read() == Inventory{f.owner, 2, 1, 1, {{0, 1, rations, 4, 10}}});
    }
}

TEST_CASE("inventory backup retains receipts and rejects corrupt or reassigned payloads",
          "[storage-inventory]") {
    Fixture f;
    const auto second =
        take(f.store->create_character(account(), 2, {Name{"Scout"}, {world(), {}, {}}}));
    const auto other = f.claim(second.character);
    const InventoryRequest grant{f.owner, 1, 1, GrantItem{axe, 1, 1}};
    const auto original = take(f.store->inventory(grant, f.writer));
    CHECK_FALSE(f.store->inventory(grant, other));
    const InventoryOwner other_owner{f.owner.store, account(), other.character};
    const auto second_grant =
        take(f.store->inventory({other_owner, 1, 1, GrantItem{rations, 2, 10}}, other));
    CHECK(second_grant.snapshot == Inventory{other_owner, 2, 1, 1, {{0, 1, rations, 2, 10}}});
    f.store.reset();
    REQUIRE(fs::create_directory(f.root / "backup"));
    const auto backup = f.root / "backup" / "World.db";
    take(Store::backup(f.path, backup, f.owner.store, world()));
    {
        auto copy = take(Store::open(backup, world()));
        CHECK(take(copy->inventory(grant, f.writer)) ==
              InventoryResult{Status::committed, original.snapshot, true});
    }
    f.reopen();
    f.apply(2, 1, GrantItem{axe, 1, 1}, Status::stale_revision);
    f.store.reset();
    // Only the operation history changed. Equality must still include it.
    CHECK_FALSE(Store::migrate(f.path, backup, f.owner.store, world()));
    storage_fixture::execute(
        backup, "UPDATE shark_inventories SET payload=substr(payload,1,length(payload)-1)");
    storage_fixture::execute(f.path, "UPDATE shark_inventories SET payload=(SELECT payload FROM "
                                     "shark_inventories ORDER BY character_id LIMIT 1)");
    for (const auto& path : {backup, f.path}) {
        CHECK_FALSE(Store::open(path, world()));
        CHECK_FALSE(Store::inspect_snapshot(path, f.owner.store, world()));
    }
}

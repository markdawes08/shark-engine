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
const ItemDefinitionId coat{identity(502)};
const ItemDefinitionId sword{identity(503)};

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

struct TradeFixture : Fixture {
    RegionWriter peer_writer = add_peer();
    InventoryOwner peer{owner.store, account(2), peer_writer.character};

    RegionWriter add_peer() {
        take(store->provision_account(account(2)));
        const auto row =
            take(store->create_character(account(2), 1, {Name{"Trader"}, {world(), {}, {}}}));
        return take(store->claim_region(row.character, row.entity, RegionId{identity(5)},
                                        RegionInstanceId{identity(6)}))
            .writer;
    }
    Inventory other() const {
        return take(store->inventory({peer, 0, 0, InspectInventory{}}, peer_writer)).snapshot;
    }
    TradeResult exchange(const TradeRequest& request) {
        return take(store->trade(request, writer, peer_writer));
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

TEST_CASE("equipment uses the original bag slots and keeps its visible revision across restart",
          "[storage-inventory]") {
    Fixture f;
    const auto check_payload = [&](const char* expected) {
        f.store.reset();
        storage_fixture::Connection db{f.path, SQLITE_OPEN_READONLY};
        CHECK(storage_fixture::query(db, "SELECT substr(payload,1,1) FROM shark_inventories") ==
              expected);
    };
    const auto axes = f.apply(1, 1, GrantItem{axe, 14, 1});
    f.apply(2, 2, GrantItem{coat, 1, 1});
    const auto full = f.apply(3, 3, GrantItem{sword, 1, 1});
    CHECK(full.stacks.size() == inventory_slots);
    check_payload(R"([[{"blob":"01"}]])");
    f.reopen();
    CHECK(take(f.store->equipment(f.writer)) == EquipmentState{});

    const auto weapon = EquipmentSlot::weapon;
    const auto armor = EquipmentSlot::armor;
    const auto first = f.apply(4, 4, EquipStack{1, axe, weapon, 6});
    CHECK(first.weapon == EquippedStack{1, 6});
    CHECK(first.equipment_revision == 2);
    f.apply(5, 5, EquipStack{15, coat, armor, 3});
    const auto replaced = f.apply(6, 6, EquipStack{2, axe, weapon, 8});
    CHECK(replaced.weapon == EquippedStack{2, 8});
    CHECK(replaced.armor == EquippedStack{15, 3});
    CHECK(replaced.equipment_revision == 3);
    CHECK(replaced.stacks == full.stacks);
    CHECK(take(f.store->equipment(f.writer)) ==
          EquipmentState{3, EquipmentItem{axe, 8}, EquipmentItem{coat, 3}});

    check_payload(R"([[{"blob":"02"}]])");
    f.reopen();
    CHECK(take(f.store->inventory({f.owner, 1, 1, GrantItem{axe, 14, 1}}, f.writer)) ==
          InventoryResult{Status::committed, axes, true});
    CHECK(take(f.store->inventory({f.owner, 4, 4, EquipStack{1, axe, weapon, 6}}, f.writer)) ==
          InventoryResult{Status::committed, first, true});
    CHECK_FALSE(f.store->inventory({f.owner, 4, 4, EquipStack{1, axe, weapon, 7}}, f.writer));
    CHECK(f.read() == replaced);

    const auto swap = f.apply(7, 7, EquipStack{16, sword, weapon, 100});
    CHECK(swap.equipment_revision == 4);
    f.apply(8, 8, GrantItem{axe, 1, 1}, Status::capacity_exceeded);
    const auto removed = f.apply(9, 8, UnequipStack{16, weapon});
    CHECK_FALSE(removed.weapon);
    CHECK(removed.equipment_revision == 5);
    CHECK(removed.stacks == full.stacks);
    // Advance the base past both equip actions while retaining the unequip.
    for (std::uint64_t seq = 10; seq <= 15; ++seq)
        f.apply(seq, 9, GrantItem{axe, 1, 1}, Status::capacity_exceeded);
    f.store.reset();
    REQUIRE(fs::create_directory(f.root / "backup"));
    const auto backup = f.root / "backup" / "World.db";
    take(Store::backup(f.path, backup, f.owner.store, world()));
    auto copy = take(Store::open(backup, world()));
    CHECK(take(copy->equipment(f.writer)) ==
          EquipmentState{5, std::nullopt, EquipmentItem{coat, 3}});
    CHECK(take(copy->inventory({f.owner, 9, 8, UnequipStack{16, weapon}}, f.writer)) ==
          InventoryResult{Status::committed, removed, true});
    CHECK_FALSE(copy->inventory({f.owner, 7, 7, EquipStack{16, sword, weapon, 100}}, f.writer));
}

TEST_CASE("equipment rejects mismatches and stale operations without displacing owned gear",
          "[storage-inventory]") {
    Fixture f;
    const auto weapon = EquipmentSlot::weapon;
    const auto armor = EquipmentSlot::armor;
    f.apply(1, 1, GrantItem{axe, 2, 1});
    f.apply(2, 2, GrantItem{rations, 1, 10});
    CHECK_FALSE(f.store->inventory({f.owner, 3, 3, EquipStack{1, axe, weapon, 101}}, f.writer));
    CHECK_FALSE(f.store->inventory({f.owner, 3, 3, EquipStack{1, axe, {}, 1}}, f.writer));
    CHECK_FALSE(f.store->inventory({f.owner, 3, 3, UnequipStack{0, armor}}, f.writer));
    auto expected = f.apply(3, 3, EquipStack{1, axe, weapon, 0});
    f.apply(4, 4, EquipStack{3, rations, armor, 1}, Status::incompatible_item);
    f.apply(5, 4, EquipStack{2, sword, weapon, 6}, Status::incompatible_item);
    f.apply(6, 4, EquipStack{8, sword, weapon, 6}, Status::missing_stack);
    f.apply(7, 4, EquipStack{1, axe, weapon, 6}, Status::occupied_slot);
    f.apply(8, 4, EquipStack{2, axe, armor, 6}, Status::incompatible_item);
    f.apply(9, 4, UnequipStack{2, weapon}, Status::incompatible_item);
    f.apply(10, 4, UnequipStack{1, armor}, Status::incompatible_item);
    f.apply(11, 2, UnequipStack{1, weapon}, Status::stale_revision);
    f.reopen();
    expected.high_watermark = 11;
    CHECK(f.read() == expected);
    CHECK(take(f.store->inventory({f.owner, 11, 2, UnequipStack{1, weapon}}, f.writer)) ==
          InventoryResult{Status::stale_revision, expected, true});
}

TEST_CASE("quest progress pins the target, defeat order and original reward",
          "[storage-inventory]") {
    Fixture f;
    const QuestDefinitionId quest{identity(600)};
    const WorldEntityId giver{identity(601)}, wolf{identity(602)};
    const StartQuest rule{quest, giver, wolf, 2, {rations, 2, 10}};
    const CreditDefeat first{quest, wolf, net::CombatTargetId{identity(603)}, 0};
    const ClaimQuest claim{quest};
    CHECK_FALSE(f.store->inventory({f.owner, 1, 1, StartQuest{quest, giver, giver, 1, rule.reward}},
                                   f.writer));
    CHECK_FALSE(f.store->inventory({f.owner, 1, 1, StartQuest{quest, giver, wolf, 1, {axe, 2, 1}}},
                                   f.writer));
    f.apply(1, 1, first, Status::missing_quest);
    f.apply(2, 1, rule);
    f.apply(3, 2, StartQuest{quest, giver, wolf, 1, {axe, 1, 1}}, Status::quest_conflict);
    f.apply(4, 2, CreditDefeat{quest, giver, net::CombatTargetId{identity(603)}, 0},
            Status::quest_conflict);
    f.apply(5, 2, first);
    f.apply(6, 3, claim, Status::quest_incomplete);
    f.apply(7, 3, first, Status::quest_conflict);
    f.apply(8, 3, CreditDefeat{quest, wolf, net::CombatTargetId{identity(603)}, 1},
            Status::quest_conflict);
    const auto ready =
        f.apply(9, 3, CreditDefeat{quest, wolf, net::CombatTargetId{identity(604)}, 1});
    CHECK(ready.quests ==
          std::vector<QuestProgress>{{rule, 2, net::CombatTargetId{identity(604)}, false}});
    f.reopen();
    CHECK(f.read() == ready);
    CHECK_FALSE(f.store->inventory(
        {f.owner, 9, 3, CreditDefeat{quest, wolf, net::CombatTargetId{identity(605)}, 1}},
        f.writer));

    // Slot 0 has room for only one ration. The whole reward must wait.
    const ItemDefinitionId berries{identity(606)};
    f.apply(10, 4, GrantItem{rations, 9, 10});
    f.apply(11, 5, GrantItem{axe, 13, 1});
    f.apply(12, 6, GrantItem{berries, 2, 2});
    auto full = f.apply(13, 7, SplitStack{15, 15, 1});
    full.high_watermark = 14;
    CHECK(f.apply(14, 8, claim, Status::capacity_exceeded) == full);
    f.apply(15, 8, MergeStacks{16, 15, 1});
    CHECK(take(f.store->inventory({f.owner, 14, 8, claim}, f.writer)) ==
          InventoryResult{Status::capacity_exceeded, full, true});
    const InventoryRequest original{f.owner, 16, 9, claim};
    detail::set_write_fault_hook(
        [](detail::WritePhase at) noexcept { return at == detail::WritePhase::after_commit; });
    const auto uncertain = f.store->inventory(original, f.writer);
    detail::set_write_fault_hook(nullptr);
    REQUIRE_FALSE(uncertain);
    CHECK(uncertain.error().code == ErrorCode::io_failure);
    f.reopen();
    const auto paid = take(f.store->inventory(original, f.writer));
    REQUIRE(paid.replayed);
    REQUIRE(paid.status == Status::committed);
    CHECK(paid.snapshot.quests ==
          std::vector<QuestProgress>{{rule, 2, net::CombatTargetId{identity(604)}, true}});
    REQUIRE(paid.snapshot.stacks.size() == inventory_slots);
    CHECK(paid.snapshot.stacks.front() == ItemStack{0, 1, rations, 10, 10});
    CHECK(paid.snapshot.stacks.back() == ItemStack{15, 17, rations, 1, 10});
    for (std::uint64_t i = 17; i <= 24; ++i)
        f.apply(i, 10, rule, Status::quest_conflict);
    f.reopen();
    CHECK_FALSE(f.store->inventory(original, f.writer));
    auto expected = paid.snapshot;
    expected.high_watermark = 25;
    CHECK(f.apply(25, 10, claim, Status::already_claimed) == expected);
}

TEST_CASE("a full quest journal fits alongside full equipment, stacks and history",
          "[storage-inventory]") {
    Fixture f;
    f.apply(1, 1, GrantItem{axe, 15, 1});
    f.apply(2, 2, GrantItem{coat, 1, 1});
    f.apply(3, 3, EquipStack{1, axe, EquipmentSlot::weapon, 6});
    f.apply(4, 4, EquipStack{16, coat, EquipmentSlot::armor, 3});
    const auto rule = [](unsigned i) {
        return StartQuest{QuestDefinitionId{identity(610 + i)},
                          WorldEntityId{identity(701)},
                          WorldEntityId{identity(702)},
                          maximum_defeats,
                          {rations, 10, 10}};
    };
    std::uint64_t seq = 5;
    for (unsigned i = 0; i < maximum_quests; ++i) {
        const auto start = rule(i);
        f.apply(seq, seq, start);
        ++seq;
        f.apply(seq, seq,
                CreditDefeat{start.quest, start.target, net::CombatTargetId{identity(730 + i)}, 0});
        ++seq;
    }
    auto expected = f.read();
    CHECK(expected.quests.size() == maximum_quests);
    for (unsigned i = 0; i < inventory_history; ++i)
        f.apply(seq + i, seq, rule(30 + i), Status::capacity_exceeded);
    expected.high_watermark += inventory_history;
    f.reopen();
    CHECK(f.read() == expected);
}

TEST_CASE("trade checks both full bags and retains the original rejection and owned gear",
          "[storage-inventory]") {
    TradeFixture f;
    const StartQuest rule{QuestDefinitionId{identity(800)},
                          WorldEntityId{identity(801)},
                          WorldEntityId{identity(802)},
                          1,
                          {rations, 2, 10}};
    f.apply(1, 1, rule);
    f.apply(2, 2, CreditDefeat{rule.quest, rule.target, net::CombatTargetId{identity(803)}, 0});
    f.apply(3, 3, ClaimQuest{rule.quest});
    f.apply(4, 4, GrantItem{axe, 15, 1});
    auto first = f.apply(5, 5, EquipStack{2, axe, EquipmentSlot::weapon, 6});
    auto second =
        take(f.store->inventory({f.peer, 1, 1, GrantItem{coat, 16, 1}}, f.peer_writer)).snapshot;
    REQUIRE(first.stacks.size() == inventory_slots);
    REQUIRE(second.stacks.size() == inventory_slots);

    const TradeRequest stale{TradeId{identity(810)},
                             3,
                             {f.owner, 6, 6, 1, rule.reward},
                             {f.peer, 2, 1, 1, {coat, 1, 1}}};
    CHECK(f.exchange(stale) == TradeResult{Status::stale_revision, false});
    const TradeRequest worn{TradeId{identity(811)},
                            3,
                            {f.owner, 7, 6, 2, {axe, 1, 1}},
                            {f.peer, 3, 2, 1, {coat, 1, 1}}};
    CHECK(f.exchange(worn) == TradeResult{Status::equipped_stack, false});
    // Giving away only one ration leaves no slot for the incoming coat.
    const TradeRequest partial{TradeId{identity(812)},
                               4,
                               {f.owner, 8, 6, 1, {rations, 1, 10}},
                               {f.peer, 4, 2, 1, {coat, 1, 1}}};
    CHECK(f.exchange(partial) == TradeResult{Status::capacity_exceeded, false});
    first.high_watermark = 8;
    second.high_watermark = 4;
    CHECK(f.read() == first);
    CHECK(f.other() == second);

    const TradeRequest swap{TradeId{identity(813)},
                            3,
                            {f.owner, 9, 6, 1, rule.reward},
                            {f.peer, 5, 2, 1, {coat, 1, 1}}};
    REQUIRE(f.exchange(swap) == TradeResult{Status::committed, false});
    first.stacks.front() = {0, 17, coat, 1, 1};
    second.stacks.front() = {0, 17, rations, 2, 10};
    for (auto* bag : {&first, &second}) {
        ++bag->last_stack;
        ++bag->high_watermark;
        ++bag->revision;
    }
    f.reopen();
    CHECK(f.exchange(partial) == TradeResult{Status::capacity_exceeded, true});
    CHECK(f.exchange(swap) == TradeResult{Status::committed, true});
    CHECK(f.read() == first);
    CHECK(f.other() == second);
    CHECK_FALSE(f.store->inventory({f.owner, 9, 6, GrantItem{coat, 1, 1}}, f.writer));

    // The quieter participant can reconcile until both receipts expire.
    for (std::uint64_t i = 1; i <= inventory_history; ++i)
        f.apply(9 + i, 7, GrantItem{sword, 1, 1}, Status::capacity_exceeded);
    f.reopen();
    CHECK(f.exchange(swap) == TradeResult{Status::committed, true});
    for (std::uint64_t i = 1; i <= inventory_history; ++i)
        REQUIRE(take(f.store->inventory({f.peer, 5 + i, 3, GrantItem{sword, 1, 1}}, f.peer_writer))
                    .status == Status::capacity_exceeded);
    f.reopen();
    CHECK_FALSE(f.store->trade(swap, f.writer, f.peer_writer));
    CHECK(f.read().stacks == first.stacks);
    CHECK(f.other().stacks == second.stacks);
}

TEST_CASE("trade recovers both inventories together after interruption", "[storage-inventory]") {
    for (const auto phase :
         {detail::WritePhase::after_source_debit, detail::WritePhase::after_commit}) {
        CAPTURE(phase);
        TradeFixture f;
        const auto before = f.apply(1, 1, GrantItem{rations, 6, 10});
        const auto peer_before =
            take(f.store->inventory({f.peer, 1, 1, GrantItem{sword, 1, 1}}, f.peer_writer))
                .snapshot;
        const TradeRequest trade{TradeId{identity(820)},
                                 3,
                                 {f.owner, 2, 2, 1, {rations, 2, 10}},
                                 {f.peer, 2, 2, 1, {sword, 1, 1}}};
        auto bad = trade;
        ++bad.second.sequence;
        CHECK_FALSE(f.store->trade(bad, f.writer, f.peer_writer));
        bad = trade;
        bad.second.owner.account = account(3);
        CHECK_FALSE(f.store->trade(bad, f.writer, f.peer_writer));
        auto stale = f.peer_writer;
        ++stale.epoch;
        CHECK_FALSE(f.store->trade(trade, f.writer, stale));

        static thread_local detail::WritePhase fault;
        fault = phase;
        detail::set_write_fault_hook([](detail::WritePhase at) noexcept { return at == fault; });
        const auto result = f.store->trade(trade, f.writer, f.peer_writer);
        detail::set_write_fault_hook(nullptr);
        REQUIRE_FALSE(result);
        CHECK(result.error().code == ErrorCode::io_failure);
        f.reopen();
        const bool committed = phase == detail::WritePhase::after_commit;
        const Inventory after{f.owner, 3, 2, 2, {{0, 1, rations, 4, 10}, {1, 2, sword, 1, 1}}};
        const Inventory peer_after{f.peer, 3, 2, 2, {{0, 2, rations, 2, 10}}};
        CHECK(f.read() == (committed ? after : before));
        CHECK(f.other() == (committed ? peer_after : peer_before));
        CHECK(f.exchange(trade) == TradeResult{Status::committed, committed});
        bad = trade;
        ++bad.first.item.count;
        CHECK_FALSE(f.store->trade(bad, f.writer, f.peer_writer));
        CHECK_FALSE(f.store->trade(trade, f.writer, stale));
        CHECK(f.read() == after);
        CHECK(f.other() == peer_after);
    }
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

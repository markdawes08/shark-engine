#include "inventory.hpp"

#include <algorithm>
#include <array>
#include <string_view>

namespace shark::storage::detail {
namespace {
using Bytes = std::vector<std::byte>;
using View = std::span<const std::byte>;

// Version 2 appends the equipment revision and two references to each bag.
// Full bags and eight maximal equip receipts still fit the schema 5 row.
constexpr std::size_t bag_bytes = 25 + inventory_slots * (1 + 8 + 36 + 2 + 2) + 8 + 2 * (8 + 1);
constexpr std::size_t receipt_bytes = 8 + 8 + 1 + 8 + 36 + 1 + 1 + 1;
static_assert(maximum_equipment_power <= 255);
static_assert(1 + 3 * 36 + 2 * bag_bytes + 1 + inventory_history * receipt_bytes + 32 <=
              maximum_inventory_bytes);

// Version 3 packs UUIDs into 16 bytes and verifies the replayed bag by digest.
// A checkpoint can hold all 16 quests,
// each with its own resolved reward and last credited life.
constexpr std::size_t rule_bytes = 4 * 16 + 1 + 2 + 2;
constexpr std::size_t checkpoint_bytes = 25 + inventory_slots * (1 + 8 + 16 + 2 + 2) + 8 +
                                         2 * (8 + 1) + 1 +
                                         maximum_quests * (rule_bytes + 1 + 16 + 1);
static_assert(maximum_defeats <= 255 && maximum_quests <= 255);
static_assert(1 + 3 * 16 + checkpoint_bytes + 1 + inventory_history * (8 + 8 + 1 + rule_bytes + 1) +
                  2 * 32 <=
              maximum_inventory_bytes);

// Version 4 stores a complete paired request per journal. The row header
// identifies this owner. The peer character identifies its immutable account
// in the same store. Two independent verdicts determine one terminal status.
constexpr std::size_t offer_bytes = 8 + 8 + 8 + 16 + 2 + 2;
constexpr std::size_t trade_bytes = 1 + 16 + 8 + 16 + 2 * offer_bytes + 2;
static_assert(1 + 3 * 16 + checkpoint_bytes + 1 + inventory_history * trade_bytes + 2 * 32 <=
              maximum_inventory_bytes);

unsigned payload_version(const InventoryLedger& ledger) {
    unsigned version = ledger.base.equipment_revision != 1 ? 2U : 1U;
    if (!ledger.base.quests.empty())
        version = 3;
    for (const auto& row : ledger.receipts) {
        const auto* request = std::get_if<InventoryRequest>(&row.operation);
        if (!request)
            return 4;
        const auto& action = request->action;
        if (std::holds_alternative<StartQuest>(action) ||
            std::holds_alternative<CreditDefeat>(action) ||
            std::holds_alternative<ClaimQuest>(action))
            version = 3;
        if (std::holds_alternative<EquipStack>(action) ||
            std::holds_alternative<UnequipStack>(action))
            version = std::max(version, 2U);
    }
    return version;
}

struct Writer {
    Bytes bytes;
    unsigned version;
    void number(std::uint64_t value, unsigned width) {
        while (width)
            bytes.push_back(static_cast<std::byte>((value >> (8 * --width)) & 255));
    }
    void identity(const StableId& value) {
        if (version >= 3) {
            bytes.insert(bytes.end(), value.bytes().begin(), value.bytes().end());
            return;
        }
        const auto text = value.to_string();
        const auto raw = std::as_bytes(std::span{text});
        bytes.insert(bytes.end(), raw.begin(), raw.end());
    }
    void id(const auto& value) {
        identity(value.value());
    }
    void rule(const StartQuest& start) {
        id(start.quest);
        id(start.giver);
        id(start.target);
        number(start.required, 1);
        id(start.reward.item);
        number(start.reward.count, 2);
        number(start.reward.limit, 2);
    }
    void bag(const Inventory& value) {
        number(value.revision, 8);
        number(value.high_watermark, 8);
        number(value.last_stack, 8);
        number(value.stacks.size(), 1);
        for (const auto& row : value.stacks) {
            number(row.slot, 1);
            number(row.id, 8);
            id(row.item);
            number(row.count, 2);
            number(row.limit, 2);
        }
        if (version >= 2) {
            number(value.equipment_revision, 8);
            for (const auto* slot : {&value.weapon, &value.armor}) {
                number(*slot ? (*slot)->stack : 0, 8);
                if (*slot)
                    number((*slot)->power, 1);
            }
        }
        if (version >= 3) {
            number(value.quests.size(), 1);
            for (const auto& progress : value.quests) {
                rule(progress.rule);
                number(progress.defeats, 1);
                if (progress.last_life)
                    id(*progress.last_life);
                number(progress.claimed, 1);
            }
        }
    }
    void trade(const TradeRecord& value, const InventoryOwner& owner) {
        const auto& request = value.request;
        const bool first = request.first.owner == owner;
        const auto& local = first ? request.first : request.second;
        const auto& peer = first ? request.second : request.first;
        number(local.sequence, 8);
        number(local.expected_revision, 8);
        number(first ? 9 : 10, 1);
        id(request.id);
        number(request.revision, 8);
        id(peer.owner.character);
        number(peer.sequence, 8);
        number(peer.expected_revision, 8);
        for (const auto* offer : {&local, &peer}) {
            number(offer->stack, 8);
            id(offer->item.item);
            number(offer->item.count, 2);
            number(offer->item.limit, 2);
        }
        number(static_cast<std::uint8_t>(value.first_status), 1);
        number(static_cast<std::uint8_t>(value.second_status), 1);
    }
    void operation(const InventoryRequest& request) {
        number(request.sequence, 8);
        number(request.expected_revision, 8);
        if (const auto* grant = std::get_if<GrantItem>(&request.action)) {
            number(1, 1);
            id(grant->item);
            number(grant->count, 2);
            number(grant->limit, 2);
        } else if (const auto* split = std::get_if<SplitStack>(&request.action)) {
            number(2, 1);
            number(split->source, 8);
            number(split->destination_slot, 1);
            number(split->count, 2);
        } else if (const auto* merge = std::get_if<MergeStacks>(&request.action)) {
            number(3, 1);
            number(merge->source, 8);
            number(merge->destination, 8);
            number(merge->count, 2);
        } else if (const auto* equip = std::get_if<EquipStack>(&request.action)) {
            number(4, 1);
            number(equip->stack, 8);
            id(equip->item);
            number(static_cast<std::uint8_t>(equip->slot), 1);
            number(equip->power, 1);
        } else if (const auto* unequip = std::get_if<UnequipStack>(&request.action)) {
            number(5, 1);
            number(unequip->stack, 8);
            number(static_cast<std::uint8_t>(unequip->slot), 1);
        } else if (const auto* start = std::get_if<StartQuest>(&request.action)) {
            number(6, 1);
            rule(*start);
        } else if (const auto* credit = std::get_if<CreditDefeat>(&request.action)) {
            number(7, 1);
            id(credit->quest);
            id(credit->target);
            id(credit->life);
            number(credit->expected_defeats, 1);
        } else {
            number(8, 1);
            id(std::get<ClaimQuest>(request.action).quest);
        }
    }
};

Result<ContentDigest> bag_digest(const Inventory& bag) {
    Writer canonical{{}, 3};
    canonical.bytes.reserve(checkpoint_bytes);
    canonical.bag(bag);
    return sha256(canonical.bytes);
}

struct Malformed {};
struct Reader {
    View bytes;
    unsigned version{};
    View consume(std::size_t count) {
        if (bytes.size() < count)
            throw Malformed{};
        const auto result = bytes.first(count);
        bytes = bytes.subspan(count);
        return result;
    }
    std::uint64_t number(unsigned width) {
        std::uint64_t value = 0;
        for (const auto byte : consume(width))
            value = (value << 8) | std::to_integer<unsigned>(byte);
        return value;
    }
    std::uint16_t units() {
        return static_cast<std::uint16_t>(number(2));
    }
    template <typename T> T id() {
        std::array<char, 36> text{};
        if (version >= 3) {
            // Keep UUIDv4 and variant checks in StableId::parse for every version.
            constexpr char digits[] = "0123456789abcdef";
            std::size_t pos = 0;
            for (const auto byte : consume(16)) {
                if (pos == 8 || pos == 13 || pos == 18 || pos == 23)
                    text[pos++] = '-';
                const auto n = std::to_integer<unsigned>(byte);
                text[pos++] = digits[n >> 4];
                text[pos++] = digits[n & 15];
            }
        } else {
            const auto raw = consume(text.size());
            std::copy_n(reinterpret_cast<const char*>(raw.data()), raw.size(), text.begin());
        }
        const auto value = StableId::parse(std::string_view{text.data(), text.size()});
        if (!value)
            throw Malformed{};
        return T{value.value()};
    }
    StartQuest rule() {
        return {id<QuestDefinitionId>(),
                id<WorldEntityId>(),
                id<WorldEntityId>(),
                static_cast<std::uint32_t>(number(1)),
                {id<ItemDefinitionId>(), units(), units()}};
    }
    Inventory bag(InventoryOwner owner) {
        Inventory result{owner, number(8), number(8), number(8)};
        const auto size = number(1);
        if (size > inventory_slots || !result.revision ||
            result.revision > maximum_durable_revision ||
            result.high_watermark > maximum_durable_revision ||
            result.last_stack > maximum_durable_revision ||
            result.revision - 1 > result.high_watermark || (size == 0 && result.last_stack))
            throw Malformed{};
        for (std::uint64_t i = 0; i < size; ++i) {
            const ItemStack row{static_cast<std::uint16_t>(number(1)), number(8),
                                id<ItemDefinitionId>(), units(), units()};
            if (row.slot >= inventory_slots || !row.id || row.id > result.last_stack ||
                !row.count || row.count > row.limit || row.limit > maximum_stack_units ||
                (!result.stacks.empty() && result.stacks.back().slot >= row.slot))
                throw Malformed{};
            for (const auto& other : result.stacks)
                if (other.id == row.id || (other.item == row.item && other.limit != row.limit))
                    throw Malformed{};
            result.stacks.push_back(row);
        }
        if (version >= 2) {
            result.equipment_revision = number(8);
            for (auto* slot : {&result.weapon, &result.armor}) {
                if (const auto stack = number(8))
                    *slot = EquippedStack{stack, static_cast<std::uint32_t>(number(1))};
            }
            const auto equipped = static_cast<unsigned>(result.weapon.has_value()) +
                                  static_cast<unsigned>(result.armor.has_value());
            if (result.equipment_revision <= equipped ||
                (result.equipment_revision == 2 && !equipped) || !project_equipment(result))
                throw Malformed{};
        }
        std::uint64_t quest_edits = 0;
        std::uint64_t rewards = 0;
        if (version >= 3) {
            const auto count = number(1);
            if (count > maximum_quests)
                throw Malformed{};
            for (std::uint64_t i = 0; i < count; ++i) {
                QuestProgress progress{rule(), static_cast<std::uint32_t>(number(1))};
                if (progress.defeats)
                    progress.last_life = id<net::CombatTargetId>();
                const auto claimed = number(1);
                if (!valid_quest_rule(progress.rule) || progress.defeats > progress.rule.required ||
                    claimed > 1 || (claimed && progress.defeats != progress.rule.required) ||
                    std::ranges::any_of(result.quests, [&](const auto& prior) {
                        return prior.rule.quest == progress.rule.quest;
                    }))
                    throw Malformed{};
                progress.claimed = claimed != 0;
                result.quests.push_back(progress);
                quest_edits += 1 + progress.defeats;
                rewards += claimed;
            }
        }
        // A claim or trade creates at most one new stack. All operations
        // except a grant create fewer than a bag's worth of stack IDs.
        // A committed trade always receives a positive quantity.
        const auto other_ids = result.last_stack - std::min(rewards, result.last_stack);
        const auto minimum_grants = (other_ids + inventory_slots - 1) / inventory_slots;
        if ((!size && (rewards || result.revision != 1 + quest_edits)) ||
            result.equipment_revision > result.revision ||
            minimum_grants + rewards + quest_edits > result.revision - result.equipment_revision)
            throw Malformed{};
        return result;
    }
    TradeRecord trade(InventoryOwner owner, std::span<const CharacterRecord> characters,
                      std::uint64_t sequence, std::uint64_t revision, bool first) {
        const auto trade_id = id<TradeId>();
        const auto offer_revision = number(8);
        const auto character = id<net::CharacterId>();
        const auto found = std::ranges::find(characters, character, &CharacterRecord::character);
        if (found == characters.end())
            throw Malformed{};
        const auto peer_sequence = number(8);
        const auto peer_revision = number(8);
        const TradeOffer local{
            owner, sequence, revision, number(8), {id<ItemDefinitionId>(), units(), units()}};
        const TradeOffer peer{{owner.store, found->account, character},
                              peer_sequence,
                              peer_revision,
                              number(8),
                              {id<ItemDefinitionId>(), units(), units()}};
        return {{trade_id, offer_revision, first ? local : peer, first ? peer : local},
                static_cast<InventoryStatus>(number(1)),
                static_cast<InventoryStatus>(number(1))};
    }
    InventoryRequest request(InventoryOwner owner, std::uint64_t sequence, std::uint64_t revision,
                             std::uint64_t kind) {
        if ((kind > 3 && version == 1) || (kind > 5 && version == 2))
            throw Malformed{};
        switch (kind) {
        case 1:
            return {owner, sequence, revision, GrantItem{id<ItemDefinitionId>(), units(), units()}};
        case 2:
            return {owner, sequence, revision,
                    SplitStack{number(8), static_cast<std::uint16_t>(number(1)), units()}};
        case 3:
            return {owner, sequence, revision, MergeStacks{number(8), number(8), units()}};
        case 4:
            return {owner, sequence, revision,
                    EquipStack{number(8), id<ItemDefinitionId>(),
                               static_cast<EquipmentSlot>(number(1)),
                               static_cast<std::uint32_t>(number(1))}};
        case 5:
            return {owner, sequence, revision,
                    UnequipStack{number(8), static_cast<EquipmentSlot>(number(1))}};
        case 6:
            return {owner, sequence, revision, rule()};
        case 7:
            return {owner, sequence, revision,
                    CreditDefeat{id<QuestDefinitionId>(), id<WorldEntityId>(),
                                 id<net::CombatTargetId>(), static_cast<std::uint32_t>(number(1))}};
        case 8:
            return {owner, sequence, revision, ClaimQuest{id<QuestDefinitionId>()}};
        default:
            throw Malformed{};
        }
    }
};
} // namespace

Result<Bytes> encode_inventory(const InventoryLedger& ledger) {
    Writer out{{}, payload_version(ledger)};
    out.bytes.reserve(maximum_inventory_bytes);
    out.number(out.version, 1);
    out.id(ledger.base.owner.store);
    out.id(ledger.base.owner.account);
    out.id(ledger.base.owner.character);
    out.bag(ledger.base);
    out.number(ledger.receipts.size(), 1);
    for (const auto& row : ledger.receipts) {
        if (const auto* trade = std::get_if<TradeRecord>(&row.operation)) {
            out.trade(*trade, ledger.base.owner);
        } else {
            out.operation(std::get<InventoryRequest>(row.operation));
            out.number(static_cast<std::uint8_t>(row.result.status), 1);
        }
    }
    if (out.version >= 3) {
        const auto current = bag_digest(ledger.current());
        if (!current)
            return current.error();
        out.bytes.insert(out.bytes.end(), current.value().bytes.begin(),
                         current.value().bytes.end());
    } else {
        out.bag(ledger.current());
    }
    auto digest = sha256(out.bytes);
    if (!digest)
        return digest.error();
    out.bytes.insert(out.bytes.end(), digest.value().bytes.begin(), digest.value().bytes.end());
    return std::move(out.bytes);
}

Result<InventoryLedger> decode_inventory(InventoryOwner owner, View bytes,
                                         std::span<const CharacterRecord> characters) {
    try {
        constexpr auto suffix = ContentDigest{}.bytes.size();
        if (bytes.size() <= suffix || bytes.size() > maximum_inventory_bytes)
            throw Malformed{};
        Reader in{bytes.first(bytes.size() - suffix)};
        auto digest = sha256(in.bytes);
        if (!digest)
            return digest.error();
        in.version = static_cast<unsigned>(in.number(1));
        if (!std::ranges::equal(digest.value().bytes, bytes.last(suffix)) || in.version < 1 ||
            in.version > 4 || in.id<StoreId>() != owner.store ||
            in.id<net::AccountId>() != owner.account ||
            in.id<net::CharacterId>() != owner.character)
            throw Malformed{};
        InventoryLedger ledger{in.bag(owner)};
        const auto count = in.number(1);
        if (!count || count > inventory_history ||
            (count < inventory_history && ledger.base.high_watermark))
            throw Malformed{};
        for (std::uint64_t i = 0; i < count; ++i) {
            const auto sequence = in.number(8);
            const auto revision = in.number(8);
            const auto kind = in.number(1);
            if (in.version == 4 && (kind == 9 || kind == 10)) {
                if (!ledger.replay_trade(
                        in.trade(owner, characters, sequence, revision, kind == 9)))
                    throw Malformed{};
                continue;
            }
            const auto applied = ledger.apply(in.request(owner, sequence, revision, kind));
            if (!applied || applied.value().replayed ||
                static_cast<std::uint8_t>(applied.value().status) != in.number(1))
                throw Malformed{};
        }
        if (in.version == 4 && payload_version(ledger) != 4)
            throw Malformed{};
        if (in.version >= 3) {
            const auto current = bag_digest(ledger.current());
            if (!current)
                return current.error();
            if (!std::ranges::equal(current.value().bytes, in.consume(suffix)))
                throw Malformed{};
        } else if (ledger.current() != in.bag(owner)) {
            throw Malformed{};
        }
        if (!in.bytes.empty())
            throw Malformed{};
        return ledger;
    } catch (const Malformed&) {
        return Error{ErrorCode::invalid_configuration,
                     "Invalid inventory or retained operation history",
                     {.operation = "storage.inventory.decode"}};
    }
}
} // namespace shark::storage::detail

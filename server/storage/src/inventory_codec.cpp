#include "inventory.hpp"

#include <algorithm>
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

struct Writer {
    Bytes bytes;
    bool equipment;
    void number(std::uint64_t value, unsigned width) {
        while (width)
            bytes.push_back(static_cast<std::byte>((value >> (8 * --width)) & 255));
    }
    void id(const auto& value) {
        const auto text = value.value().to_string();
        const auto raw = std::as_bytes(std::span{text});
        bytes.insert(bytes.end(), raw.begin(), raw.end());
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
        if (equipment) {
            number(value.equipment_revision, 8);
            for (const auto* slot : {&value.weapon, &value.armor}) {
                number(*slot ? (*slot)->stack : 0, 8);
                if (*slot)
                    number((*slot)->power, 1);
            }
        }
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
        } else {
            const auto& unequip = std::get<UnequipStack>(request.action);
            number(5, 1);
            number(unequip.stack, 8);
            number(static_cast<std::uint8_t>(unequip.slot), 1);
        }
    }
};

struct Malformed {};
struct Reader {
    View bytes;
    bool equipment{};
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
        const auto raw = consume(36);
        const auto value = StableId::parse(
            std::string_view{reinterpret_cast<const char*>(raw.data()), raw.size()});
        if (!value)
            throw Malformed{};
        return T{value.value()};
    }
    Inventory bag(InventoryOwner owner) {
        Inventory result{owner, number(8), number(8), number(8)};
        const auto size = number(1);
        if (size > inventory_slots || !result.revision ||
            result.revision > maximum_durable_revision ||
            result.high_watermark > maximum_durable_revision ||
            result.last_stack > maximum_durable_revision ||
            result.revision - 1 > result.high_watermark || (size == 0) != (result.revision == 1) ||
            (size == 0 && result.last_stack))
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
        if (equipment) {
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
        // Grants create at most one bag's worth of IDs per revision. A visible
        // equipment change must have consumed a separate inventory revision.
        const auto minimum_grants = (result.last_stack + inventory_slots - 1) / inventory_slots;
        if (result.equipment_revision > result.revision ||
            minimum_grants > result.revision - result.equipment_revision)
            throw Malformed{};
        return result;
    }
    InventoryRequest request(InventoryOwner owner) {
        const auto sequence = number(8);
        const auto revision = number(8);
        switch (number(1)) {
        case 1:
            return {owner, sequence, revision, GrantItem{id<ItemDefinitionId>(), units(), units()}};
        case 2:
            return {owner, sequence, revision,
                    SplitStack{number(8), static_cast<std::uint16_t>(number(1)), units()}};
        case 3:
            return {owner, sequence, revision, MergeStacks{number(8), number(8), units()}};
        case 4:
            if (!equipment)
                throw Malformed{};
            return {owner, sequence, revision,
                    EquipStack{number(8), id<ItemDefinitionId>(),
                               static_cast<EquipmentSlot>(number(1)),
                               static_cast<std::uint32_t>(number(1))}};
        case 5:
            if (!equipment)
                throw Malformed{};
            return {owner, sequence, revision,
                    UnequipStack{number(8), static_cast<EquipmentSlot>(number(1))}};
        default:
            throw Malformed{};
        }
    }
};
} // namespace

Result<Bytes> encode_inventory(const InventoryLedger& ledger) {
    // Preserve the original format for bags without equipment history.
    const bool equipment = ledger.base.equipment_revision != 1 ||
                           std::ranges::any_of(ledger.receipts, [](const auto& receipt) {
                               return std::holds_alternative<EquipStack>(receipt.request.action) ||
                                      std::holds_alternative<UnequipStack>(receipt.request.action);
                           });
    Writer out{{}, equipment};
    out.bytes.reserve(maximum_inventory_bytes);
    out.number(equipment ? 2 : 1, 1);
    out.id(ledger.base.owner.store);
    out.id(ledger.base.owner.account);
    out.id(ledger.base.owner.character);
    out.bag(ledger.base);
    out.number(ledger.receipts.size(), 1);
    for (const auto& row : ledger.receipts) {
        out.operation(row.request);
        out.number(static_cast<std::uint8_t>(row.result.status), 1);
    }
    out.bag(ledger.current());
    auto digest = sha256(out.bytes);
    if (!digest)
        return digest.error();
    out.bytes.insert(out.bytes.end(), digest.value().bytes.begin(), digest.value().bytes.end());
    return std::move(out.bytes);
}

Result<InventoryLedger> decode_inventory(InventoryOwner owner, View bytes) {
    try {
        constexpr auto suffix = ContentDigest{}.bytes.size();
        if (bytes.size() <= suffix || bytes.size() > maximum_inventory_bytes)
            throw Malformed{};
        Reader in{bytes.first(bytes.size() - suffix)};
        auto digest = sha256(in.bytes);
        if (!digest)
            return digest.error();
        const auto version = in.number(1);
        if (!std::ranges::equal(digest.value().bytes, bytes.last(suffix)) ||
            (version != 1 && version != 2) || in.id<StoreId>() != owner.store ||
            in.id<net::AccountId>() != owner.account ||
            in.id<net::CharacterId>() != owner.character)
            throw Malformed{};
        in.equipment = version == 2;
        InventoryLedger ledger{in.bag(owner)};
        const auto count = in.number(1);
        if (!count || count > inventory_history ||
            (count < inventory_history && ledger.base.high_watermark))
            throw Malformed{};
        for (std::uint64_t i = 0; i < count; ++i) {
            const auto applied = ledger.apply(in.request(owner));
            if (!applied || applied.value().replayed ||
                static_cast<std::uint8_t>(applied.value().status) != in.number(1))
                throw Malformed{};
        }
        if (ledger.current() != in.bag(owner) || !in.bytes.empty())
            throw Malformed{};
        return ledger;
    } catch (const Malformed&) {
        return Error{ErrorCode::invalid_configuration,
                     "Invalid inventory or retained operation history",
                     {.operation = "storage.inventory.decode"}};
    }
}
} // namespace shark::storage::detail

#include "inventory.hpp"

#include <algorithm>
#include <string_view>

namespace shark::storage::detail {
namespace {
using Bytes = std::vector<std::byte>;
using View = std::span<const std::byte>;

// Version 1, canonical UUID text and big-endian integers. Even a full
// checkpoint, eight maximal operations and a full head fit the SQL row.
constexpr std::size_t bag_bytes = 25 + inventory_slots * (1 + 8 + 36 + 2 + 2);
static_assert(1 + 3 * 36 + 2 * bag_bytes + 1 + inventory_history * (8 + 8 + 1 + 36 + 2 + 2 + 1) +
                  32 <=
              maximum_inventory_bytes);

struct Writer {
    Bytes bytes;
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
        } else {
            const auto& merge = std::get<MergeStacks>(request.action);
            number(3, 1);
            number(merge.source, 8);
            number(merge.destination, 8);
            number(merge.count, 2);
        }
    }
};

struct Malformed {};
struct Reader {
    View bytes;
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
            (size == 0 && result.last_stack) ||
            (result.last_stack + inventory_slots - 1) / inventory_slots > result.revision - 1)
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
        default:
            throw Malformed{};
        }
    }
};
} // namespace

Result<Bytes> encode_inventory(const InventoryLedger& ledger) {
    Writer out;
    out.bytes.reserve(maximum_inventory_bytes);
    out.number(1, 1);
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
        if (!std::ranges::equal(digest.value().bytes, bytes.last(suffix)) || in.number(1) != 1 ||
            in.id<StoreId>() != owner.store || in.id<net::AccountId>() != owner.account ||
            in.id<net::CharacterId>() != owner.character)
            throw Malformed{};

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

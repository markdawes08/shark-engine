#include "shark/wayfarer/equipment.hpp"

#include <algorithm>
#include <array>
#include <string_view>
#include <utility>

namespace shark::wayfarer {
namespace {
using Bytes = std::vector<std::byte>;
constexpr std::size_t base_bytes = 68;
static_assert(base_bytes + 2 * 16 == equipment_maximum_bytes);
static_assert(equipment_maximum_bytes <= net::wire_max_payload);

Error invalid(const char* operation) {
    return {
        ErrorCode::invalid_argument, "Invalid Wayfarer equipment view", {.operation = operation}};
}

Error conflict(const char* message) {
    return {ErrorCode::conflict, message, {.operation = "wayfarer.equipment.apply"}};
}

bool valid(const EquipmentView& view) {
    return view.ownership_epoch && view.revision && (!view.weapon || view.weapon != view.armor);
}

void append(Bytes& bytes, std::uint64_t value) {
    for (unsigned i = 8; i > 0; --i)
        bytes.push_back(static_cast<std::byte>((value >> ((i - 1) * 8)) & 0xffU));
}

void append(Bytes& bytes, const StableId& id) {
    bytes.insert(bytes.end(), id.bytes().begin(), id.bytes().end());
}

std::uint64_t number(std::span<const std::byte, 8> field) {
    std::uint64_t value = 0;
    for (const auto byte : field)
        value = (value << 8U) | std::to_integer<std::uint64_t>(byte);
    return value;
}

// Use the same canonical UUIDv4 validation as the catalog and entry codecs.
Result<StableId> identity(std::span<const std::byte, 16> field) {
    constexpr char digits[] = "0123456789abcdef";
    std::array<char, 36> text{};
    std::size_t position = 0;
    for (std::size_t i = 0; i < field.size(); ++i) {
        if (i == 4 || i == 6 || i == 8 || i == 10)
            text[position++] = '-';
        const auto value = std::to_integer<unsigned>(field[i]);
        text[position++] = digits[value >> 4U];
        text[position++] = digits[value & 15U];
    }
    return StableId::parse(std::string_view{text.data(), text.size()});
}

bool visible(const net::CombatState& state, net::CombatTargetId target) {
    return state.self == target ||
           std::ranges::find(state.targets, target, &net::CombatTargetState::id) !=
               state.targets.end();
}
} // namespace

Result<Bytes> encode_equipment_view(const EquipmentView& view) {
    if (!valid(view))
        return invalid("wayfarer.equipment.encode");
    const auto flags = (view.weapon ? 1U : 0U) | (view.armor ? 2U : 0U);
    Bytes bytes{std::byte{'W'}, std::byte{'E'}, std::byte{equipment_protocol_version},
                static_cast<std::byte>(flags)};
    bytes.reserve(equipment_maximum_bytes);
    append(bytes, view.session.value());
    append(bytes, view.ownership_epoch);
    append(bytes, view.stream.value());
    append(bytes, view.target.value());
    append(bytes, view.revision);
    if (view.weapon)
        append(bytes, view.weapon->value());
    if (view.armor)
        append(bytes, view.armor->value());
    return bytes;
}

Result<EquipmentView> decode_equipment_view(std::span<const std::byte> bytes) {
    constexpr auto operation = "wayfarer.equipment.decode";
    if (bytes.size() < base_bytes || bytes[0] != std::byte{'W'} || bytes[1] != std::byte{'E'} ||
        bytes[2] != std::byte{equipment_protocol_version})
        return invalid(operation);
    const auto flags = std::to_integer<unsigned>(bytes[3]);
    const bool weapon = (flags & 1U) != 0;
    const bool armor = (flags & 2U) != 0;
    if (flags > 3 || bytes.size() != base_bytes + (weapon ? 16U : 0U) + (armor ? 16U : 0U))
        return invalid(operation);
    const auto session = identity(bytes.subspan<4, 16>());
    const auto stream = identity(bytes.subspan<28, 16>());
    const auto target = identity(bytes.subspan<44, 16>());
    if (!session || !stream || !target)
        return invalid(operation);
    EquipmentView result{net::SessionId{session.value()}, number(bytes.subspan<20, 8>()),
                         net::CombatStreamId{stream.value()}, net::CombatTargetId{target.value()},
                         number(bytes.subspan<60, 8>())};
    if (weapon) {
        const auto item = identity(bytes.subspan<base_bytes, 16>());
        if (!item)
            return invalid(operation);
        result.weapon = ItemId{item.value()};
    }
    if (armor) {
        const auto item = identity(bytes.last<16>());
        if (!item)
            return invalid(operation);
        result.armor = ItemId{item.value()};
    }
    if (!valid(result))
        return invalid(operation);
    return result;
}

EquipmentClient::EquipmentClient(const net::CombatState& state, net::CombatTargetId target,
                                 CharacterAppearance appearance)
    : appearance_(std::move(appearance)), self_(state.self), tick_(state.completed_tick),
      last_{state.session, state.ownership_epoch, state.stream, target, 0} {}

Result<EquipmentClient> EquipmentClient::create(const net::CombatState& state,
                                                net::CombatTargetId target,
                                                CharacterAppearance appearance) {
    if (auto checked = net::validate_combat_state(state); !checked)
        return checked.error();
    if (!visible(state, target))
        return invalid("wayfarer.equipment.create");
    return EquipmentClient{state, target, std::move(appearance)};
}

Result<EquipmentUpdate> EquipmentClient::apply(const net::CombatState& state,
                                               const EquipmentView& view,
                                               const CharacterAnimator& animator,
                                               const PreparedAssets& assets,
                                               std::span<const EquipmentVisual> visuals,
                                               std::uint64_t expected_appearance_revision) {
    if (auto checked = net::validate_combat_state(state); !checked)
        return checked.error();
    if (!valid(view))
        return invalid("wayfarer.equipment.apply");
    if (state.session != last_.session || state.ownership_epoch != last_.ownership_epoch ||
        state.stream != last_.stream || state.self != self_ || state.completed_tick < tick_ ||
        view.session != state.session || view.ownership_epoch != state.ownership_epoch ||
        view.stream != state.stream || view.target != last_.target || !visible(state, view.target))
        return conflict("Equipment binding is stale or outside the current combat view");
    if (appearance_.revision() != expected_appearance_revision || view.revision < last_.revision)
        return conflict("Stale appearance or equipment revision");
    if (view.revision == last_.revision) {
        if (view != last_)
            return conflict("Equipment choices changed at the same revision");
        tick_ = state.completed_tick;
        return EquipmentUpdate::duplicate;
    }

    if (visuals.size() > maximum_items)
        return conflict("Equipment mapping exceeds the catalog limit");
    std::vector<CharacterEquipment> next;
    next.reserve(2);
    for (const auto& mapping : visuals) {
        if (mapping.item == view.weapon || mapping.item == view.armor) {
            const auto slot = mapping.item == view.weapon ? Slot::weapon : Slot::armor;
            if (mapping.slot != slot ||
                std::ranges::count(visuals, mapping.item, &EquipmentVisual::item) != 1)
                return conflict("Equipment mapping is ambiguous or uses the wrong slot");
            next.push_back(mapping.attachment);
        }
    }
    if (next.size() != (view.weapon ? 1U : 0U) + (view.armor ? 1U : 0U))
        return conflict("Missing local equipment mapping");

    if (auto replaced = appearance_.replace(animator, assets, next, appearance_.tint(),
                                            expected_appearance_revision);
        !replaced)
        return replaced.error();
    last_ = view;
    tick_ = state.completed_tick;
    return EquipmentUpdate::applied;
}
} // namespace shark::wayfarer

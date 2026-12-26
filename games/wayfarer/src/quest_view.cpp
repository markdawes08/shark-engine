#include "shark/wayfarer/quest_view.hpp"

#include <array>
#include <string_view>

namespace shark::wayfarer {
namespace {
Error invalid() {
    return {ErrorCode::invalid_argument, "Invalid quest progress view", {"wayfarer.quest.view"}};
}
void integer(std::vector<std::byte>& out, std::uint64_t value) {
    for (unsigned i = 8; i; --i)
        out.push_back(static_cast<std::byte>((value >> ((i - 1) * 8)) & 255U));
}
std::uint64_t read(std::span<const std::byte> bytes) {
    std::uint64_t value = 0;
    for (const auto b : bytes)
        value = (value << 8) | std::to_integer<unsigned>(b);
    return value;
}
Result<StableId> identity(std::span<const std::byte> bytes) {
    constexpr char digits[] = "0123456789abcdef";
    std::array<char, 36> text{};
    std::size_t pos = 0;
    for (std::size_t i = 0; i < 16; ++i) {
        if (i == 4 || i == 6 || i == 8 || i == 10)
            text[pos++] = '-';
        const auto v = std::to_integer<unsigned>(bytes[i]);
        text[pos++] = digits[v >> 4];
        text[pos++] = digits[v & 15];
    }
    return StableId::parse(std::string_view{text.data(), text.size()});
}
bool valid(const HudQuestObservation& view) {
    if (!view.ownership_epoch || !view.revision || view.quests.size() > maximum_quests)
        return false;
    for (std::size_t i = 0; i < view.quests.size(); ++i) {
        const auto& q = view.quests[i];
        if (!q.required || q.required > maximum_defeats || q.defeats > q.required ||
            (q.claimed && q.defeats != q.required))
            return false;
        for (std::size_t j = 0; j < i; ++j)
            if (view.quests[j].quest == q.quest)
                return false;
    }
    return true;
}
} // namespace

Result<std::vector<std::byte>> encode_quest_view(const HudQuestObservation& view) {
    if (!valid(view))
        return invalid();
    std::vector<std::byte> out{std::byte{'W'}, std::byte{'Q'}, std::byte{1}, std::byte{0}};
    out.reserve(quest_view_maximum_bytes);
    out.insert(out.end(), view.session.value().bytes().begin(), view.session.value().bytes().end());
    integer(out, view.ownership_epoch);
    out.insert(out.end(), view.stream.value().bytes().begin(), view.stream.value().bytes().end());
    out.insert(out.end(), view.life.value().bytes().begin(), view.life.value().bytes().end());
    integer(out, view.revision);
    out.push_back(static_cast<std::byte>(view.quests.size()));
    for (const auto& q : view.quests) {
        out.insert(out.end(), q.quest.value().bytes().begin(), q.quest.value().bytes().end());
        out.push_back(static_cast<std::byte>(q.defeats));
        out.push_back(static_cast<std::byte>(q.required));
        out.push_back(static_cast<std::byte>(q.claimed ? 1 : 0));
    }
    return out;
}

Result<HudQuestObservation> decode_quest_view(std::span<const std::byte> bytes) {
    if (bytes.size() < 69 || bytes[0] != std::byte{'W'} || bytes[1] != std::byte{'Q'} ||
        bytes[2] != std::byte{1} || bytes[3] != std::byte{0})
        return invalid();
    auto session = identity(bytes.subspan(4, 16));
    auto stream = identity(bytes.subspan(28, 16));
    auto life = identity(bytes.subspan(44, 16));
    const auto count = std::to_integer<unsigned>(bytes[68]);
    if (!session || !stream || !life || count > maximum_quests || bytes.size() != 69 + count * 19)
        return invalid();
    HudQuestObservation result{
        net::SessionId{session.value()},     read(bytes.subspan(20, 8)),
        net::CombatStreamId{stream.value()}, net::CombatTargetId{life.value()},
        read(bytes.subspan(60, 8)),          {}};
    result.quests.reserve(count);
    for (unsigned index = 0; index < count; ++index) {
        const auto row = bytes.subspan(69 + index * 19, 19);
        auto quest = identity(row.first(16));
        const auto claimed = std::to_integer<unsigned>(row[18]);
        if (!quest || claimed > 1)
            return invalid();
        result.quests.push_back({QuestId{quest.value()}, std::to_integer<unsigned>(row[16]),
                                 std::to_integer<unsigned>(row[17]), claimed != 0});
    }
    if (!valid(result))
        return invalid();
    return result;
}

Result<void> ConnectedHud::receive_quests(EntryClient& entry, net::TlsTransport& transport,
                                          const net::Frame& frame) {
    auto entered = entry.snapshot();
    if (!entered)
        return entered.error();
    if (entered.value().phase != EntryPhase::in_world || !entered.value().world ||
        entered.value().world->session.session != session_.session ||
        entered.value().world->session.ownership_epoch != session_.ownership_epoch)
        return invalid();
    if (auto checked = entry.receive(transport); !checked)
        return checked;
    if (frame.kind != net::MessageKind::quest_view)
        return invalid();
    auto view = decode_quest_view(frame.payload);
    if (!view)
        return view.error();
    return quests(view.value());
}
} // namespace shark::wayfarer

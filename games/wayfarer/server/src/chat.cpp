#include "shark/wayfarer/chat.hpp"
#include "shark/name.hpp"

#include <algorithm>
#include <limits>

namespace shark::wayfarer {
namespace {
Error reject(const char* message) {
    return {ErrorCode::conflict, message, {.operation = "wayfarer.chat"}};
}
} // namespace

void ChatServer::expire(MonotonicTime now) {
    for (auto& row : messages_)
        if (row && now - row->created >= chat_lifetime)
            row.reset();
    for (auto& row : rates_)
        if (row && now - row->start >= chat_window)
            row.reset();
}

Result<void> ChatServer::send(server::TradePeer sender, server::TradePeer recipient,
                              const net::SessionEnvelope& command, std::string_view text,
                              MonotonicTime now) {
    if (owner_ != std::this_thread::get_id() || now < last_time_ || now < MonotonicTime::zero())
        return reject("Chat requires the owner thread and a monotonic clock");
    auto first = world_.social_participant(sender, authority_, now);
    if (!first)
        return first.error();
    auto second = world_.social_participant(recipient, authority_, now);
    if (!second)
        return second.error();
    if (first.value().owner.account == second.value().owner.account ||
        first.value().session != command.session ||
        first.value().epoch != command.ownership_epoch ||
        first.value().owner.character != command.character)
        return reject("Chat sender or recipient is invalid");
    auto party = parties_.shared_revision(sender, recipient, now);
    if (!party)
        return party.error();
    if (!party.value())
        return reject("Chat requires current shared party membership");
    if (text.empty() || text.size() > chat_maximum_bytes)
        return reject("Chat text exceeds its byte limit");
    Name checked{std::string{text}};
    if (auto valid = validate_name(checked); !valid)
        return valid.error();
    expire(now);
    auto queue =
        std::find_if(messages_.begin(), messages_.end(), [](const auto& row) { return !row; });
    if (queue == messages_.end() || next_sequence_ == std::numeric_limits<std::uint64_t>::max())
        return reject("Chat message capacity is full");
    auto rate = std::find_if(rates_.begin(), rates_.end(), [&](const auto& row) {
        return row && row->account == first.value().owner.account;
    });
    if (rate == rates_.end())
        rate = std::find_if(rates_.begin(), rates_.end(), [](const auto& row) { return !row; });
    if (rate == rates_.end() || (*rate && (*rate)->count >= chat_window_messages))
        return reject("Chat rate limit exceeded");
    Pending candidate{
        first.value(),
        second.value(),
        *party.value(),
        now,
        next_sequence_ + 1,
        {first.value().owner.character, second.value().owner.character, std::move(checked.value)}};
    if (auto admitted = authority_.apply(sender.transport, net::HeartbeatRequest{command}, now);
        !admitted)
        return admitted.error();
    if (!*rate)
        *rate = Rate{first.value().owner.account, now, 0};
    ++(*rate)->count;
    ++next_sequence_;
    queue->emplace(std::move(candidate));
    last_time_ = now;
    return {};
}

Result<std::optional<ChatMessage>>
ChatServer::take(server::TradePeer sender, server::TradePeer recipient, MonotonicTime now) {
    if (owner_ != std::this_thread::get_id() || now < last_time_ || now < MonotonicTime::zero())
        return reject("Chat requires the owner thread and a monotonic clock");
    auto first = world_.social_participant(sender, authority_, now);
    if (!first)
        return first.error();
    auto second = world_.social_participant(recipient, authority_, now);
    if (!second)
        return second.error();
    auto party = parties_.shared_revision(sender, recipient, now);
    if (!party)
        return party.error();
    if (!party.value() || first.value().owner.account == second.value().owner.account)
        return reject("Chat requires current shared party membership");
    expire(now);
    last_time_ = now;
    auto found = messages_.end();
    for (auto row = messages_.begin(); row != messages_.end(); ++row) {
        if (!*row || (*row)->sender.owner != first.value().owner ||
            (*row)->recipient.owner != second.value().owner)
            continue;
        if ((*row)->sender != first.value() || (*row)->recipient != second.value() ||
            (*row)->party != *party.value()) {
            row->reset();
            continue;
        }
        if (found == messages_.end() || (*row)->sequence < (*found)->sequence)
            found = row;
    }
    if (found == messages_.end())
        return std::optional<ChatMessage>{};
    auto result = std::move((*found)->message);
    found->reset();
    return std::optional<ChatMessage>{std::move(result)};
}
} // namespace shark::wayfarer

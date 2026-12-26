#include "shark/wayfarer/entry_client.hpp"

#include <algorithm>
#include <utility>

namespace shark::wayfarer {
namespace {

Error conflict(const char* operation, const char* message) {
    return {ErrorCode::conflict, message, {.operation = operation}};
}

Result<void> send_request(net::TlsTransport& transport, const EntryRequest& request) {
    auto encoded = encode_entry_request(request);
    if (!encoded)
        return std::move(encoded).error();
    return transport.send(net::MessageKind::entry_request, encoded.value());
}

} // namespace

Result<void> EntryClient::check_owner(const char* operation) const {
    if (owner_ != std::this_thread::get_id())
        return conflict(operation, "World entry requires its creating thread");
    return {};
}

void EntryClient::clear(EntryPhase phase) noexcept {
    // Keep the connection watermark even after disconnect. A late reply on a
    // retired connection must never be consumed by a later selection.
    request_.reset();
    selected_.reset();
    state_ = EntrySnapshot{phase};
}

Result<void> EntryClient::check_connection(net::TlsTransport& transport) {
    auto connection = transport.client_connection_id();
    if (!connection)
        return std::move(connection).error();
    if (connection.value() != last_connection_)
        return conflict("wayfarer.entry.connection", "This exchange belongs to another connection");
    auto stats = transport.stats();
    if (!stats)
        return std::move(stats).error();
    if (stats.value().state != net::TransportState::ready) {
        clear(EntryPhase::recovering);
        return conflict("wayfarer.entry.connection", "The world entry connection was lost");
    }
    return {};
}

Result<void> EntryClient::begin(net::TlsTransport& transport, net::AccountId account) {
    constexpr auto operation = "wayfarer.entry.begin";
    if (auto checked = check_owner(operation); !checked)
        return checked;
    if (state_.phase != EntryPhase::disconnected && state_.phase != EntryPhase::rejected &&
        state_.phase != EntryPhase::recovering)
        return conflict(operation, "Disconnect before beginning another world entry");
    auto connection = transport.client_connection_id();
    if (!connection)
        return std::move(connection).error();
    if (connection.value() <= last_connection_)
        return conflict(operation, "World entry requires a newer connection");
    auto id = generate_stable_id();
    if (!id)
        return std::move(id).error();
    const RosterRequest request{EntryId{id.value()}, account};
    if (auto sent = send_request(transport, request); !sent)
        return sent;
    last_connection_ = connection.value();
    request_ = request;
    state_.phase = EntryPhase::listing;
    return {};
}

Result<void> EntryClient::select(net::TlsTransport& transport, net::CharacterId character) {
    constexpr auto operation = "wayfarer.entry.select";
    if (auto checked = check_owner(operation); !checked)
        return checked;
    if (state_.phase != EntryPhase::selecting)
        return conflict(operation, "Select a character from a current roster");
    if (auto checked = check_connection(transport); !checked)
        return checked;
    const auto& roster = *state_.roster;
    if (std::ranges::find(roster.characters, character, &CharacterChoice::character) ==
        roster.characters.end())
        return conflict(operation, "Character is absent from this roster");
    const EnterRequest request{roster.request, {roster.account, character}, roster.revision};
    if (auto sent = send_request(transport, request); !sent)
        return sent;
    selected_ = character;
    state_.phase = EntryPhase::entering;
    return {};
}

Result<void> EntryClient::receive(net::TlsTransport& transport) {
    constexpr auto operation = "wayfarer.entry.receive";
    if (auto checked = check_owner(operation); !checked)
        return checked;
    if (!request_ && state_.phase != EntryPhase::in_world)
        return conflict(operation, "No current world entry connection");
    if (auto checked = check_connection(transport); !checked)
        return checked;
    if (state_.phase == EntryPhase::in_world)
        return {};
    auto frame = transport.receive();
    if (!frame) {
        clear(EntryPhase::recovering);
        return std::move(frame).error();
    }
    if (!frame.value())
        return {};

    // Once consumed, an invalid reply cannot be retried. Treat any missing
    // confirmation as uncertain and discard the entire local binding.
    const auto unexpected = [&]() -> Result<void> {
        clear(EntryPhase::recovering);
        return conflict(operation, "Unexpected reply for the current world entry");
    };
    if (frame.value()->kind != net::MessageKind::entry_reply ||
        state_.phase == EntryPhase::selecting)
        return unexpected();
    auto reply = decode_entry_reply(frame.value()->payload);
    if (!reply) {
        clear(EntryPhase::recovering);
        return std::move(reply).error();
    }
    const auto id = std::visit([](const auto& value) { return value.request; }, reply.value());
    if (id != request_->request)
        return unexpected();
    if (auto* roster = std::get_if<RosterReply>(&reply.value())) {
        if (state_.phase != EntryPhase::listing || roster->account != request_->account)
            return unexpected();
        state_.roster = std::move(*roster);
        state_.phase = EntryPhase::selecting;
    } else if (auto* entered = std::get_if<EnteredWorld>(&reply.value())) {
        if (state_.phase != EntryPhase::entering || entered->session.account != request_->account ||
            entered->session.character != selected_)
            return unexpected();
        clear(EntryPhase::in_world);
        state_.world = std::move(*entered);
    } else {
        clear(std::holds_alternative<EntryRejected>(reply.value()) ? EntryPhase::rejected
                                                                   : EntryPhase::recovering);
    }
    return {};
}

Result<void> EntryClient::disconnect() {
    if (auto checked = check_owner("wayfarer.entry.disconnect"); !checked)
        return checked;
    clear(EntryPhase::disconnected);
    return {};
}

Result<EntrySnapshot> EntryClient::snapshot() const {
    constexpr auto operation = "wayfarer.entry.snapshot";
    if (auto checked = check_owner(operation); !checked)
        return std::move(checked).error();
    try {
        return state_;
    } catch (...) {
        return Error{ErrorCode::execution_failed,
                     "Cannot copy the world entry snapshot",
                     {.operation = operation}};
    }
}

} // namespace shark::wayfarer

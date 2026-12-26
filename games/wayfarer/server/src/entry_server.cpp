#include "shark/wayfarer/entry_server.hpp"

#include <algorithm>
#include <utility>

namespace shark::wayfarer {
namespace {
static_assert(entry_maximum_characters == storage::maximum_characters_per_account);

Error conflict(const char* message) {
    return {ErrorCode::conflict, message, {.operation = "wayfarer.entry.server"}};
}

EntryReply denied(AdmissionReport& report, EntryId request, Error error) {
    report.error = std::move(error);
    if (report.error->code == ErrorCode::execution_failed)
        return EntryRecovering{request};
    return EntryRejected{request};
}

struct Failure {
    Error error;
};

template <class T> T checked(Result<T> value) {
    if (!value)
        throw Failure{std::move(value).error()};
    return std::move(value).value();
}
} // namespace

EntryServer::EntryServer(storage::CharacterAuthority& authority, server::RegionWorld& world,
                         ScriptRuntime* scripts)
    : authority_(authority), world_(world), scripts_(scripts) {}

EntryReply EntryServer::list(net::TlsTransport& transport, const RosterRequest& request,
                             MonotonicTime now) {
    if (request_)
        return EntryRejected{request.request};
    auto roster = authority_.selection_roster(transport, request.account, now);
    if (!roster)
        return denied(report_, request.request, std::move(roster).error());
    request_ = request;
    revision_ = roster.value().revision;
    RosterReply choices{request.request, request.account, revision_, {}};
    choices.characters.reserve(roster.value().characters.size());
    for (auto& row : roster.value().characters)
        choices.characters.push_back({row.character, std::move(row.name)});
    return choices;
}

EntryReply EntryServer::enter(net::TlsTransport& transport, const EnterRequest& request,
                              MonotonicTime now) {
    if (!request_ || request.request != request_->request ||
        request.login.account != request_->account || request.roster_revision != revision_)
        return EntryRejected{request.request};

    // Selection can arrive much later. Recheck the same live peer, revocation,
    // roster membership and the region before replacing any session.
    auto roster = authority_.selection_roster(transport, request.login.account, now);
    if (!roster)
        return denied(report_, request.request, std::move(roster).error());
    if (roster.value().revision != revision_)
        return EntryRejected{request.request};
    const auto& choices = roster.value().characters;
    const auto selected = std::ranges::find(choices, request.login.character,
                                            &storage::SelectionCharacter::character);
    if (selected == choices.end())
        return EntryRejected{request.request};

    const auto entry =
        checked(world_.prepare_entry(authority_, roster.value().account, *selected, now));
    auto login = authority_.apply(transport, request.login, now);
    if (!login)
        return denied(report_, request.request, std::move(login).error());
    report_.session = login.value();
    const net::SessionEnvelope first{login.value().session, login.value().ownership_epoch, 1,
                                     login.value().character};
    report_.session = checked(authority_.apply(transport, net::SetReadyRequest{first, true}, now));
    if (entry.detached) {
        auto resumed =
            checked(world_.reconnect(*entry.detached, authority_, transport, now, scripts_));
        report_.reconnect = std::move(resumed.gameplay);
        if (report_.reconnect->error)
            throw Failure{*report_.reconnect->error};
        report_.grant = resumed.grant;
    } else {
        report_.grant = checked(world_.bind(authority_, transport, entry.entity, now)).grant;
    }
    if (checked(world_.current_writer(*report_.grant)) != entry.writer)
        throw Failure{conflict("Writer changed during world entry")};
    // Publish only the ordinary, visibility-filtered baseline for this observer.
    auto state = checked(world_.view(*report_.grant, authority_, transport, now));
    return EnteredWorld{request.request, *report_.session, std::move(state)};
}

void EntryServer::retire_session() {
    if (report_.session) {
        // Revoke only the exact new session. Never remove the regional actor
        // or release its writer to compensate for an uncertain publication.
        auto revoked = authority_.revoke_session(report_.session->session);
        if (!revoked)
            report_.error = std::move(revoked).error();
        report_.session.reset();
    }
}

Result<AdmissionPhase> EntryServer::receive(net::TlsTransport& transport, MonotonicTime now) {
    if (owner_ != std::this_thread::get_id())
        return conflict("Entry requires its creating thread");
    if (report_.phase != AdmissionPhase::waiting && report_.phase != AdmissionPhase::selecting)
        return conflict("This exchange is finished");
    auto peer = transport.authenticated_peer();
    if (!peer)
        return std::move(peer).error();
    if (connection_ && peer.value().connection_id != connection_)
        return conflict("Entry belongs to another connection");
    connection_ = peer.value().connection_id;

    try {
        auto frame = checked(transport.receive());
        if (!frame)
            return report_.phase;
        if (frame->kind != net::MessageKind::entry_request)
            throw Failure{conflict("Expected a world entry request")};
        const auto request = checked(decode_entry_request(frame->payload));
        auto reply = [&]() -> EntryReply {
            if (const auto* query = std::get_if<RosterRequest>(&request))
                return list(transport, *query, now);
            const auto& selection = std::get<EnterRequest>(request);
            try {
                return enter(transport, selection, now);
            } catch (Failure& failure) {
                report_.error = std::move(failure.error);
                retire_session();
                return EntryRecovering{selection.request};
            }
        }();
        const auto bytes = checked(encode_entry_reply(reply));
        if (auto sent = transport.send(net::MessageKind::entry_reply, bytes); !sent)
            throw Failure{std::move(sent).error()};
        if (std::holds_alternative<RosterReply>(reply))
            report_.phase = AdmissionPhase::selecting;
        else if (std::holds_alternative<EnteredWorld>(reply))
            report_.phase = AdmissionPhase::entered;
        else if (std::holds_alternative<EntryRejected>(reply))
            report_.phase = AdmissionPhase::rejected;
        else
            report_.phase = AdmissionPhase::recovering;
        return report_.phase;
    } catch (Failure& failure) {
        report_.error = std::move(failure.error);
    } catch (...) {
        report_.error = Error{ErrorCode::execution_failed,
                              "Cannot complete world entry",
                              {.operation = "wayfarer.entry.server"}};
    }
    report_.phase = AdmissionPhase::failed;
    retire_session();
    return *report_.error;
}

Result<AdmissionReport> EntryServer::report() const {
    if (owner_ != std::this_thread::get_id())
        return conflict("Entry requires its creating thread");
    return report_;
}

} // namespace shark::wayfarer

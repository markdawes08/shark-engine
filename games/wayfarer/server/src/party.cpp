#include "shark/wayfarer/party.hpp"

#include <algorithm>

namespace shark::wayfarer {
namespace {
Error reject(const char* message) {
    return {ErrorCode::conflict, message, {.operation = "wayfarer.party"}};
}
bool matches(const storage::InventoryOwner& a, const storage::InventoryOwner& b) {
    return a == b;
}
} // namespace

PartyView PartyServer::Party::view() const {
    PartyView result{id, revision, members.front()->character, {}};
    result.members.reserve(maximum_party_members);
    for (const auto& member : members)
        if (member)
            result.members.push_back(member->character);
    return result;
}

PartyServer::Party* PartyServer::find(PartyId id) {
    for (auto& slot : parties_)
        if (slot && slot->id == id)
            return &*slot;
    return nullptr;
}

PartyServer::Party* PartyServer::membership(const storage::InventoryOwner& owner) {
    for (auto& slot : parties_)
        if (slot)
            for (const auto& member : slot->members)
                if (member && matches(*member, owner))
                    return &*slot;
    return nullptr;
}

Result<server::TradeParticipant> PartyServer::authorize(server::TradePeer sender,
                                                        MonotonicTime now) {
    if (owner_ != std::this_thread::get_id())
        return reject("Party access requires the owner thread");
    return world_.social_participant(sender, authority_, now);
}

Result<void> PartyServer::admit(server::TradePeer sender,
                                const server::TradeParticipant& participant,
                                const net::SessionEnvelope& command, MonotonicTime now) {
    if (command.session != participant.session || command.ownership_epoch != participant.epoch ||
        command.character != participant.owner.character)
        return reject("Party command belongs to another session");
    auto result = authority_.apply(sender.transport, net::HeartbeatRequest{command}, now);
    if (!result)
        return result.error();
    return {};
}

Result<PartyView> PartyServer::create(server::TradePeer sender, const net::SessionEnvelope& command,
                                      MonotonicTime now) {
    auto participant = authorize(sender, now);
    if (!participant)
        return participant.error();
    if (membership(participant.value().owner))
        return reject("Player already belongs to a party");
    auto free = std::ranges::find_if(parties_, [](const auto& slot) { return !slot; });
    if (free == parties_.end())
        return reject("Party capacity reached");
    auto key = generate_stable_id();
    if (!key)
        return key.error();
    Party candidate{PartyId{key.value()}, 1, {}, {}};
    if (find(candidate.id))
        return reject("Duplicate party identifier");
    candidate.members[0] = participant.value().owner;
    auto output = candidate.view();
    if (auto admitted = admit(sender, participant.value(), command, now); !admitted)
        return admitted.error();
    *free = std::move(candidate);
    return output;
}

Result<PartyView> PartyServer::invite(server::TradePeer leader, server::TradePeer target,
                                      const net::SessionEnvelope& command, PartyId id,
                                      std::uint64_t revision, MonotonicTime now) {
    auto sender = authorize(leader, now);
    if (!sender)
        return sender.error();
    auto invited = authorize(target, now);
    if (!invited)
        return invited.error();
    auto* party = find(id);
    if (!party || party->revision != revision ||
        party->revision >= storage::maximum_durable_revision ||
        *party->members[0] != sender.value().owner || membership(invited.value().owner) ||
        invited.value().owner.store != sender.value().owner.store ||
        invited.value().owner.account == sender.value().owner.account || party->members.back())
        return reject("Invitation requires the current leader and an available player and slot");
    auto candidate = *party;
    candidate.invitation = invited.value();
    ++candidate.revision;
    auto output = candidate.view();
    if (auto admitted = admit(leader, sender.value(), command, now); !admitted)
        return admitted.error();
    *party = std::move(candidate);
    return output;
}

Result<PartyView> PartyServer::accept(server::TradePeer sender, const net::SessionEnvelope& command,
                                      PartyId id, std::uint64_t revision, MonotonicTime now) {
    auto participant = authorize(sender, now);
    if (!participant)
        return participant.error();
    auto* party = find(id);
    if (!party || party->revision != revision ||
        party->revision >= storage::maximum_durable_revision || !party->invitation ||
        *party->invitation != participant.value() || membership(participant.value().owner) ||
        party->members.back())
        return reject("Invitation is stale or belongs to another session");
    auto candidate = *party;
    auto free = std::ranges::find_if(candidate.members, [](const auto& member) { return !member; });
    *free = participant.value().owner;
    candidate.invitation.reset();
    ++candidate.revision;
    auto output = candidate.view();
    if (auto admitted = admit(sender, participant.value(), command, now); !admitted)
        return admitted.error();
    *party = std::move(candidate);
    return output;
}

Result<PartyView> PartyServer::leave(server::TradePeer sender, const net::SessionEnvelope& command,
                                     PartyId id, std::uint64_t revision, MonotonicTime now) {
    auto participant = authorize(sender, now);
    if (!participant)
        return participant.error();
    auto* party = find(id);
    if (!party || party->revision != revision ||
        party->revision >= storage::maximum_durable_revision ||
        membership(participant.value().owner) != party)
        return reject("Party membership or revision changed");
    auto candidate = *party;
    auto position = std::ranges::find_if(candidate.members, [&](const auto& member) {
        return member && *member == participant.value().owner;
    });
    std::move(position + 1, candidate.members.end(), position);
    candidate.members.back().reset();
    candidate.invitation.reset();
    ++candidate.revision;
    // The closed-party observation identifies its departing leader and no members.
    auto output = candidate.members[0] ? candidate.view() : party->view();
    if (!candidate.members[0]) {
        output.revision = candidate.revision;
        output.members.clear();
    }
    if (auto admitted = admit(sender, participant.value(), command, now); !admitted)
        return admitted.error();
    if (candidate.members[0])
        *party = std::move(candidate);
    else
        for (auto& slot : parties_)
            if (slot && &*slot == party) {
                slot.reset();
                break;
            }
    return output;
}

Result<PartyView> PartyServer::view(server::TradePeer sender, PartyId id, MonotonicTime now) {
    auto participant = authorize(sender, now);
    if (!participant)
        return participant.error();
    auto* party = find(id);
    if (!party || membership(participant.value().owner) != party)
        return reject("Party view requires current membership");
    return party->view();
}

Result<bool> PartyServer::same_party(server::TradePeer sender, server::TradePeer recipient,
                                     MonotonicTime now) {
    auto stamp = shared_revision(sender, recipient, now);
    if (!stamp)
        return stamp.error();
    return stamp.value().has_value();
}

Result<std::optional<PartyStamp>> PartyServer::shared_revision(server::TradePeer sender,
                                                               server::TradePeer recipient,
                                                               MonotonicTime now) {
    auto a = authorize(sender, now);
    if (!a)
        return a.error();
    auto b = authorize(recipient, now);
    if (!b)
        return b.error();
    const auto* first = membership(a.value().owner);
    if (first && first == membership(b.value().owner))
        return std::optional<PartyStamp>{PartyStamp{first->id, first->revision}};
    return std::optional<PartyStamp>{};
}

Result<void> PartyServer::forget(PartyId id, MonotonicTime now) {
    if (owner_ != std::this_thread::get_id())
        return reject("Party access requires the owner thread");
    if (auto active = world_.social_context(authority_, now); !active)
        return active.error();
    for (auto& slot : parties_)
        if (slot && slot->id == id) {
            slot.reset();
            return {};
        }
    return reject("Unknown party");
}

} // namespace shark::wayfarer

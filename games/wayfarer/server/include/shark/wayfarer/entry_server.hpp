#pragma once

#include "shark/server/regions.hpp"
#include "shark/wayfarer/entry_wire.hpp"

#include <optional>
#include <thread>

namespace shark::wayfarer {

enum class AdmissionPhase { waiting, selecting, entered, rejected, recovering, failed };

// Trusted host observations only. A queued reply does not guarantee delivery.
// Keep any reconnect effect prefix even if the response could not be sent.
struct AdmissionReport {
    AdmissionPhase phase{AdmissionPhase::waiting};
    std::optional<server::RegionGrant> grant{};
    std::optional<net::SessionSnapshot> session{};
    std::optional<server::CombatReconnectReport> reconnect{};
    std::optional<Error> error{};
};

// One exchange per accepted player connection on the regional owner thread.
// The host owns and polls the actual transport and keeps the borrowed authority,
// persistent world and optional script owner alive. Stop pumping at a terminal
// phase. On loss, omit the old connection from the next normal regional step.
class EntryServer final {
  public:
    EntryServer(storage::CharacterAuthority& authority, server::RegionWorld& world,
                ScriptRuntime* scripts = nullptr);
    EntryServer(const EntryServer&) = delete;
    EntryServer& operator=(const EntryServer&) = delete;

    // Consume at most one real entry frame. Never consumes post-entry traffic.
    [[nodiscard]] Result<AdmissionPhase> receive(net::TlsTransport& transport, MonotonicTime now);
    [[nodiscard]] Result<AdmissionReport> report() const;

  private:
    [[nodiscard]] EntryReply list(net::TlsTransport& transport, const RosterRequest& request,
                                  MonotonicTime now);
    [[nodiscard]] EntryReply enter(net::TlsTransport& transport, const EnterRequest& request,
                                   MonotonicTime now);
    void retire_session();

    storage::CharacterAuthority& authority_;
    server::RegionWorld& world_;
    ScriptRuntime* scripts_;
    const std::thread::id owner_{std::this_thread::get_id()};
    std::uint64_t connection_{};
    std::optional<RosterRequest> request_;
    std::uint64_t revision_{};
    AdmissionReport report_;
};

} // namespace shark::wayfarer

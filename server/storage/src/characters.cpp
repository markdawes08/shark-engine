#include "shark/storage/characters.hpp"
#include "durable_worker.hpp"
#include "inventory.hpp"

#include <algorithm>
#include <array>
#include <limits>
#include <thread>
#include <type_traits>
#include <utility>

namespace shark::storage {
namespace {
Error rejected(const char* operation, const char* message = "Character operation rejected",
               ErrorCode code = ErrorCode::conflict) {
    return {code, message, {.operation = operation}};
}

Result<std::unique_ptr<net::SessionAuthority>> hydrate(const DurableRegistry& records,
                                                       const net::SessionLimits& limits) {
    if (records.accounts.size() > limits.accounts ||
        records.characters.size() > limits.characters ||
        records.certificates.size() > limits.certificates) {
        return rejected("storage.characters.create_authority",
                        "Durable registry exceeds session admission capacity",
                        ErrorCode::invalid_configuration);
    }
    auto sessions = net::SessionAuthority::create(limits);
    if (!sessions)
        return sessions.error();
    for (const auto& account : records.accounts)
        if (auto result = sessions.value()->provision_account(account.account); !result)
            return result.error();
    for (const auto& character : records.characters)
        if (auto result =
                sessions.value()->assign_character(character.account, character.character);
            !result)
            return result.error();
    for (const auto& enrollment : records.certificates)
        if (auto result =
                sessions.value()->enroll_certificate(enrollment.account, enrollment.certificate);
            !result)
            return result.error();
    for (const auto& enrollment : records.certificates)
        if (enrollment.revoked)
            if (auto result = sessions.value()->revoke_certificate(enrollment.certificate); !result)
                return result.error();
    for (const auto& account : records.accounts)
        if (account.revoked)
            if (auto result = sessions.value()->revoke_account(account.account); !result)
                return result.error();
    return sessions;
}

bool needs_reconciliation(const Error& error) {
    return error.code == ErrorCode::io_failure || error.code == ErrorCode::execution_failed ||
           error.code == ErrorCode::invalid_configuration;
}
} // namespace

struct CharacterAuthority::Impl {
    std::unique_ptr<Store> store;
    std::unique_ptr<net::SessionAuthority> sessions;
    net::SessionLimits limits;
    WorldId world;
    std::thread::id thread;
    bool faulted{false};
    struct Membership {
        net::AccountId account;
        std::uint64_t revision;
    };
    struct Binding {
        net::AccountId account;
        net::CharacterId character;
        WorldEntityId entity;
        // Publishing a committed checkpoint must not need an allocation.
        // Store validates the UTF-8 size and forbids embedded NUL.
        std::array<char, maximum_name_bytes + 1> name{};
        EquipmentState equipment{};

        void publish_name(const Name& value) noexcept {
            *std::copy(value.value.begin(), value.value.end(), name.begin()) = '\0';
        }
    };
    struct Pending {
        RuntimeTicket ticket;
        std::optional<net::SessionSnapshot> session;
        std::optional<EntityReference> entity;
        MonotonicTime deadline;
        std::optional<TransferRequest> transfer;
        std::optional<Result<RuntimeValue>> outcome;
        bool timed_out{false};
        std::optional<RegionWriter> writer{};
        bool control{false};
        std::optional<RegionTransferRequest> region_transfer{};
        std::optional<detail::ClaimRegion> claim{};
        std::optional<RuntimeSaveRequest> save{};
        std::vector<RegionTransferRequest> region_transfers{};
        std::optional<InventoryRequest> inventory{};
        std::optional<RuntimeTrade> trade{};

        bool controls(const auto& matches) const {
            return control && ((claim && matches(claim->character)) ||
                               (region_transfer && matches(region_transfer->source.character)) ||
                               std::ranges::any_of(region_transfers, [&](const auto& request) {
                                   return matches(request.source.character);
                               }));
        }
    };
    std::unique_ptr<detail::RuntimeWorker> worker;
    std::filesystem::path runtime_path;
    std::optional<StoreId> expected_store;
    std::optional<RuntimeId> runtime_id;
    RuntimeLimits runtime_limits;
    std::vector<Membership> memberships;
    std::vector<Binding> bindings;
    std::vector<RegionOwnership> region_owners;
    std::array<std::optional<Pending>, maximum_runtime_pending> pending{};
    std::uint64_t last_ticket{0};
    MonotonicTime last_time{0};

    Impl(std::unique_ptr<Store> owned_store, std::unique_ptr<net::SessionAuthority> owned_sessions,
         net::SessionLimits session_limits, WorldId store_world)
        : store(std::move(owned_store)), sessions(std::move(owned_sessions)),
          limits(session_limits), world(store_world), thread(std::this_thread::get_id()) {
        memberships.reserve(maximum_durable_accounts);
        bindings.reserve(maximum_durable_characters);
        region_owners.reserve(maximum_durable_characters);
    }

    ~Impl() {
        // Join before releasing retained owner outcomes and admission context.
        worker.reset();
    }

    void add_binding(const CharacterRecord& record) {
        bindings.push_back({record.account, record.character, record.entity});
        bindings.back().publish_name(record.state.name);
    }

    void hydrate_bindings(const DurableRegistry& records) {
        memberships.clear();
        bindings.clear();
        for (const auto& account : records.accounts)
            memberships.push_back({account.account, account.roster_revision});
        for (const auto& character : records.characters)
            add_binding(character);
    }

    void publish_save(const CharacterRecord& saved) {
        const auto row = std::ranges::find(bindings, saved.character, &Binding::character);
        if (row == bindings.end() || row->account != saved.account || row->entity != saved.entity) {
            faulted = true;
            return;
        }
        row->publish_name(saved.state.name);
    }

    void publish_equipment(const InventoryResult& result) {
        // Replays return a historical bag. A fresh commit with the same visual
        // revision can still change power when swapping two copies of an item.
        if (result.replayed || result.status != InventoryStatus::committed)
            return;
        const auto& bag = result.snapshot;
        const auto row = std::ranges::find(bindings, bag.owner.character, &Binding::character);
        const auto state = detail::project_equipment(bag);
        if (row == bindings.end() || row->account != bag.owner.account || !state ||
            state->revision < row->equipment.revision) {
            faulted = true;
            return;
        }
        row->equipment = *state;
    }

    std::size_t retained() const {
        return static_cast<std::size_t>(std::count_if(
            pending.begin(), pending.end(), [](const auto& slot) { return slot.has_value(); }));
    }

    Result<void> owner(const char* operation) const {
        if (std::this_thread::get_id() != thread)
            return rejected(operation, "Character authority requires its creating thread");
        return {};
    }

    Result<void> check(const char* operation, bool maintenance = false) const {
        if (auto checked = owner(operation); !checked)
            return checked;
        if (faulted) {
            return rejected(operation, "Character authority requires reopen and reconciliation",
                            ErrorCode::execution_failed);
        }
        if (maintenance && runtime_id && retained() != 0)
            return rejected(operation,
                            "Blocking storage maintenance requires no retained runtime work");
        return {};
    }

    template <typename T> Result<T> call(detail::StoreCommand command) const {
        if (auto checked = check("storage.characters.maintenance", true); !checked)
            return checked.error();
        auto result =
            worker ? worker->execute(std::move(command)) : detail::execute_store(*store, command);
        if (!result)
            return std::move(result).error();
        if constexpr (std::is_void_v<T>) {
            if (!std::holds_alternative<std::monostate>(result.value()))
                return rejected("storage.characters.maintenance", "Unexpected storage result",
                                ErrorCode::execution_failed);
            return {};
        } else {
            auto* value = std::get_if<T>(&result.value());
            if (!value)
                return rejected("storage.characters.maintenance", "Unexpected storage result",
                                ErrorCode::execution_failed);
            return std::move(*value);
        }
    }

    Error storage_error(Error error) {
        if (needs_reconciliation(error)) {
            faulted = true;
        }
        return error;
    }

    // Publication follows durable commit and is preflighted against the sole
    // session owner's limits. An unexpected cache failure cannot leave admission
    // open with durable state different from its authorization view.
    Result<void> publish(Result<void> result) {
        if (!result) {
            faulted = true;
            return rejected("storage.characters.publish",
                            "Durable change committed; reopen authority to reconcile",
                            ErrorCode::execution_failed);
        }
        return {};
    }

    Result<net::SessionSnapshot> current(net::TlsTransport& transport,
                                         const net::SessionEnvelope& envelope, MonotonicTime now,
                                         const char* operation, bool maintenance = true) {
        if (auto checked = check(operation, maintenance); !checked) {
            return checked.error();
        }
        auto result = sessions->current(transport, now);
        if (!result) {
            return result.error();
        }
        const auto& session = result.value();
        if (!session.ready || !session.active || session.session != envelope.session ||
            session.character != envelope.character ||
            session.ownership_epoch != envelope.ownership_epoch ||
            session.last_sequence == std::numeric_limits<std::uint64_t>::max() ||
            envelope.sequence != session.last_sequence + 1) {
            return rejected(operation);
        }
        return result;
    }

    Result<void> runtime_time(MonotonicTime now) {
        if (now.count() < 0 || now < last_time)
            return rejected("storage.runtime.time", "Runtime observations must not regress",
                            ErrorCode::invalid_argument);
        last_time = now;
        return {};
    }

    Result<void> submission_preflight(MonotonicTime deadline, MonotonicTime now) {
        constexpr auto operation = "storage.runtime.submit";
        if (!runtime_id || !worker)
            return rejected(operation, "Runtime submission requires open_runtime",
                            ErrorCode::invalid_configuration);
        if (now.count() < 0 || now < last_time || deadline <= now ||
            deadline - now > std::chrono::seconds{60})
            return rejected(operation, "Runtime deadline must be within sixty monotonic seconds",
                            ErrorCode::invalid_argument);
        for (auto& slot : pending)
            if (slot && now >= slot->deadline) {
                slot->timed_out = true;
                faulted = true;
            }
        if (faulted) {
            last_time = now;
            return rejected(operation, "A retained operation requires reconciliation",
                            ErrorCode::execution_failed);
        }
        if (retained() >= runtime_limits.pending ||
            last_ticket == std::numeric_limits<std::uint64_t>::max())
            return rejected(operation, "Runtime request capacity or ticket sequence is exhausted");
        return {};
    }

    RuntimeStats stats() const {
        RuntimeStats result{runtime_limits.pending, 0, 0, 0, 0, faulted};
        for (const auto& slot : pending)
            if (slot) {
                ++result.retained;
                if (slot->outcome)
                    ++result.completed;
                else
                    ++result.unsettled;
                if (slot->timed_out)
                    ++result.timed_out;
            }
        return result;
    }

    Result<EntityReference> binding(const Scene& scene, EntityHandle handle,
                                    const net::SessionSnapshot& session) const {
        auto reference = scene.reference(handle);
        if (!reference)
            return reference.error();
        const auto* scope = std::get_if<RegionSceneScope>(&reference.value().scope);
        const auto* identity = std::get_if<WorldEntityId>(&reference.value().identity);
        const auto found =
            std::find_if(bindings.begin(), bindings.end(), [&](const Binding& value) {
                return value.account == session.account && value.character == session.character;
            });
        if (!scope || scope->world != world || !identity || found == bindings.end() ||
            found->entity != *identity)
            return rejected("storage.runtime.scene",
                            "Runtime intent requires its owned authoritative world entity");
        return reference;
    }

    Result<RuntimeTicket> submit(net::TlsTransport& transport, const net::SessionEnvelope& envelope,
                                 Scene& scene, EntityHandle entity, detail::StoreCommand command,
                                 MonotonicTime deadline, MonotonicTime now);
    bool gameplay_pending(net::AccountId account) const {
        return std::ranges::any_of(pending, [&](const auto& slot) {
            return slot && !slot->control &&
                   ((slot->session && slot->session->account == account) ||
                    (slot->trade && slot->trade->second_session.account == account));
        });
    }
    // submission_preflight reserved capacity on this same owner thread.
    Result<RuntimeTicket> enqueue(Pending&& candidate, detail::StoreCommand&& command,
                                  MonotonicTime now) {
        const auto position =
            std::find_if(pending.begin(), pending.end(), [](const auto& slot) { return !slot; });
        const auto index = static_cast<std::size_t>(position - pending.begin());
        const auto ticket = candidate.ticket;
        last_time = now;
        last_ticket = ticket.sequence;
        position->emplace(std::move(candidate));
        if (auto submitted = worker->submit({index, ticket.sequence}, std::move(command));
            !submitted) {
            position->reset();
            faulted = true;
            return submitted.error();
        }
        return ticket;
    }
    const RegionOwnership* region_owner(net::CharacterId character) const {
        const auto found =
            std::find_if(region_owners.begin(), region_owners.end(),
                         [&](const auto& record) { return record.writer.character == character; });
        return found == region_owners.end() ? nullptr : &*found;
    }
    bool ownership_pending(net::CharacterId character) const {
        return std::ranges::any_of(pending, [&](const auto& slot) {
            return slot && slot->controls([&](auto controlled) { return controlled == character; });
        });
    }
    Result<void> writer_check(net::CharacterId character, WorldEntityId entity,
                              const std::optional<RegionWriter>& writer) const {
        const auto* current_owner = region_owner(character);
        if ((current_owner && (!writer || *writer != current_owner->writer)) ||
            (!current_owner && writer) ||
            (writer && (writer->character != character || writer->entity != entity)))
            return rejected("storage.runtime.writer",
                            "Regional writer is stale, missing or foreign");
        return {};
    }
    void publish_owner(const RegionOwnership& value) {
        auto found = std::find_if(region_owners.begin(), region_owners.end(), [&](const auto& row) {
            return row.writer.character == value.writer.character;
        });
        if (found == region_owners.end())
            region_owners.push_back(value);
        else
            *found = value;
    }
    Result<void> hydrate_owners() {
        region_owners.clear();
        for (auto& value : bindings) {
            auto row = call<std::optional<detail::RegionalState>>(
                detail::ReadRegionalState{value.character});
            if (!row)
                return row.error();
            if (row.value()) {
                publish_owner(row.value()->ownership);
                value.equipment = row.value()->equipment;
            }
        }
        return {};
    }
    Result<RuntimeTicket> submit_control(net::CharacterId character, detail::StoreCommand command,
                                         std::optional<detail::ClaimRegion> claim,
                                         std::optional<RegionTransferRequest> transfer,
                                         MonotonicTime deadline, MonotonicTime now,
                                         std::vector<RegionTransferRequest> transfers = {});
};

CharacterAuthority::CharacterAuthority(std::unique_ptr<Impl> impl) noexcept
    : impl_(std::move(impl)) {}
CharacterAuthority::~CharacterAuthority() = default;

Result<std::unique_ptr<CharacterAuthority>>
CharacterAuthority::create(std::unique_ptr<Store> store, const net::SessionLimits& limits) {
    constexpr auto operation = "storage.characters.create_authority";
    if (!store) {
        return rejected(operation, "A durable store owner is required",
                        ErrorCode::invalid_argument);
    }
    auto metadata = store->metadata();
    if (!metadata) {
        return metadata.error();
    }
    auto registry = store->registry();
    if (!registry) {
        return registry.error();
    }
    auto sessions = hydrate(registry.value(), limits);
    if (!sessions)
        return sessions.error();
    auto impl = std::make_unique<Impl>(std::move(store), std::move(sessions).value(), limits,
                                       metadata.value().world);
    impl->hydrate_bindings(registry.value());
    impl->expected_store = metadata.value().id;
    if (auto hydrated = impl->hydrate_owners(); !hydrated)
        return hydrated.error();
    return std::unique_ptr<CharacterAuthority>(new CharacterAuthority(std::move(impl)));
}

Result<std::unique_ptr<CharacterAuthority>>
CharacterAuthority::open_runtime(const std::filesystem::path& path, StoreId expected_store,
                                 WorldId expected_world, const net::SessionLimits& limits,
                                 RuntimeLimits runtime_limits) {
    if (runtime_limits.pending == 0 || runtime_limits.pending > maximum_runtime_pending)
        return rejected("storage.runtime.open", "Runtime capacity must be from one through sixteen",
                        ErrorCode::invalid_argument);
    auto identity = generate_stable_id();
    if (!identity)
        return identity.error();
    auto worker = detail::RuntimeWorker::open(path, expected_store, expected_world);
    if (!worker)
        return worker.error();
    auto registry = worker.value()->execute(detail::ReadRegistry{});
    if (!registry)
        return registry.error();
    const auto& records = std::get<DurableRegistry>(registry.value());
    auto sessions = hydrate(records, limits);
    if (!sessions)
        return sessions.error();
    auto impl =
        std::make_unique<Impl>(nullptr, std::move(sessions).value(), limits, expected_world);
    impl->worker = std::move(worker).value();
    impl->runtime_path = path;
    impl->expected_store = expected_store;
    impl->runtime_id = RuntimeId{identity.value()};
    impl->runtime_limits = runtime_limits;
    impl->hydrate_bindings(records);
    if (auto hydrated = impl->hydrate_owners(); !hydrated)
        return hydrated.error();
    return std::unique_ptr<CharacterAuthority>(new CharacterAuthority(std::move(impl)));
}

Result<StoreMetadata> CharacterAuthority::metadata() const {
    if (auto result = impl_->check("storage.characters.metadata", true); !result) {
        return result.error();
    }
    return impl_->call<StoreMetadata>(detail::ReadMetadata{});
}

Result<std::optional<RegionOwnership>>
CharacterAuthority::region_ownership(net::CharacterId character) const {
    if (auto checked = impl_->check("storage.characters.region_ownership"); !checked)
        return checked.error();
    const auto* found = impl_->region_owner(character);
    return found ? std::optional<RegionOwnership>{*found} : std::nullopt;
}

Result<RegionWriter> CharacterAuthority::entry_writer(net::CharacterId character) const {
    constexpr auto operation = "storage.characters.entry_writer";
    if (auto checked = impl_->check(operation); !checked)
        return checked.error();
    const auto* owner = impl_->region_owner(character);
    if (!owner)
        return rejected(operation, "Character has no regional writer");
    if (impl_->ownership_pending(character))
        return rejected(operation, "Resolve the retained regional ownership control first");
    return owner->writer;
}

Result<EquipmentState> CharacterAuthority::equipment(const RegionWriter& writer) const {
    constexpr auto operation = "storage.characters.equipment";
    const auto current = entry_writer(writer.character);
    if (!current)
        return current.error();
    if (current.value() != writer)
        return rejected(operation, "Equipment requires the current regional writer");
    const auto row =
        std::ranges::find(impl_->bindings, writer.character, &Impl::Binding::character);
    if (row == impl_->bindings.end() || row->entity != writer.entity)
        return rejected(operation, "Missing equipment binding", ErrorCode::execution_failed);
    return row->equipment;
}

Result<std::vector<RuntimePendingCut>> CharacterAuthority::runtime_pending() const {
    if (auto checked = impl_->owner("storage.runtime.pending_cut"); !checked)
        return checked.error();
    if (!impl_->runtime_id)
        return rejected("storage.runtime.pending_cut", "Runtime capture requires open_runtime");
    std::vector<RuntimePendingCut> result;
    result.reserve(impl_->retained());
    for (const auto& slot : impl_->pending)
        if (slot)
            result.push_back({slot->ticket, slot->session, slot->entity, slot->deadline,
                              slot->transfer, slot->writer, slot->region_transfer, slot->control,
                              slot->timed_out, slot->outcome, slot->save, slot->region_transfers,
                              slot->inventory, slot->trade});
    return result;
}

Result<RuntimeTicket> CharacterAuthority::Impl::submit_control(
    net::CharacterId character, detail::StoreCommand command,
    std::optional<detail::ClaimRegion> claim, std::optional<RegionTransferRequest> transfer,
    MonotonicTime deadline, MonotonicTime now, std::vector<RegionTransferRequest> transfers) {
    constexpr auto operation = "storage.runtime.region_control";
    if (auto checked = check(operation); !checked)
        return checked.error();
    if (auto checked = submission_preflight(deadline, now); !checked)
        return checked.error();
    const auto found = std::find_if(bindings.begin(), bindings.end(),
                                    [&](const auto& row) { return row.character == character; });
    if (found == bindings.end())
        return rejected(operation, "Regional control requires a durable character binding");
    std::vector<net::AccountId> accounts{found->account};
    for (const auto& request : transfers) {
        const auto binding = std::find_if(bindings.begin(), bindings.end(), [&](const auto& row) {
            return row.character == request.source.character && row.entity == request.source.entity;
        });
        if (binding == bindings.end())
            return rejected(operation, "Regional batch has a foreign character/entity");
        if (std::find(accounts.begin(), accounts.end(), binding->account) == accounts.end())
            accounts.push_back(binding->account);
    }
    const auto overlaps = [&](net::CharacterId controlled) {
        const auto binding = std::find_if(bindings.begin(), bindings.end(), [&](const auto& row) {
            return row.character == controlled;
        });
        return binding != bindings.end() &&
               std::find(accounts.begin(), accounts.end(), binding->account) != accounts.end();
    };
    for (const auto& slot : pending) {
        if (slot && slot->controls(overlaps))
            return rejected(operation, "Account already has a retained regional control");
    }
    const RuntimeTicket ticket{*runtime_id, last_ticket + 1};
    Pending candidate{ticket, std::nullopt, std::nullopt, deadline, std::nullopt, std::nullopt};
    candidate.control = true;
    candidate.claim = claim;
    candidate.region_transfer = transfer;
    candidate.region_transfers = std::move(transfers);
    return enqueue(std::move(candidate), std::move(command), now);
}

Result<RuntimeTicket> CharacterAuthority::submit_region_claim(net::CharacterId character,
                                                              WorldEntityId entity, RegionId region,
                                                              RegionInstanceId instance,
                                                              MonotonicTime deadline,
                                                              MonotonicTime now) {
    if (auto checked = impl_->owner("storage.runtime.region_claim"); !checked)
        return checked.error();
    const auto found = std::find_if(impl_->bindings.begin(), impl_->bindings.end(),
                                    [&](const auto& row) { return row.character == character; });
    if (found == impl_->bindings.end() || found->entity != entity)
        return rejected("storage.runtime.region_claim", "Regional claim has a foreign entity");
    const detail::ClaimRegion claim{character, entity, region, instance};
    return impl_->submit_control(character, claim, claim, std::nullopt, deadline, now);
}

Result<RuntimeTicket> CharacterAuthority::submit_region_commit(const RegionTransferRequest& request,
                                                               MonotonicTime deadline,
                                                               MonotonicTime now) {
    if (auto checked = impl_->check("storage.runtime.region_commit"); !checked)
        return checked.error();
    const auto* current = impl_->region_owner(request.source.character);
    if (!current || (current->writer != request.source && current->last_transfer != request))
        return rejected("storage.runtime.region_commit", "Regional commit has a stale source");
    return impl_->submit_control(request.source.character, request, std::nullopt, request, deadline,
                                 now);
}

Result<RuntimeTicket>
CharacterAuthority::submit_region_commits(std::span<const RegionTransferRequest> requests,
                                          MonotonicTime deadline, MonotonicTime now) {
    constexpr auto operation = "storage.runtime.region_commits";
    if (auto checked = impl_->check(operation); !checked)
        return checked.error();
    if (requests.empty() || requests.size() > 32)
        return rejected(operation, "Regional batch requires one through 32 writers");
    const auto& first = requests.front();
    for (std::size_t index = 0; index < requests.size(); ++index) {
        const auto& request = requests[index];
        const auto* current = impl_->region_owner(request.source.character);
        if (!current || (current->writer != request.source && current->last_transfer != request) ||
            request.cut_digest != first.cut_digest || request.cut_tick != first.cut_tick ||
            request.destination_instance != first.destination_instance ||
            request.applied_input > request.accepted_input ||
            (request.source.region == request.destination &&
             request.source.instance == request.destination_instance))
            return rejected(operation, "Regional batch has stale or inconsistent source context");
        for (std::size_t previous = 0; previous < index; ++previous)
            if (requests[previous].source.character == request.source.character ||
                requests[previous].transfer == request.transfer)
                return rejected(operation, "Regional batch repeats a character or transfer ID");
    }
    std::vector<RegionTransferRequest> original{requests.begin(), requests.end()};
    detail::StoreCommand command{detail::CommitRegions{original}};
    return impl_->submit_control(first.source.character, std::move(command), std::nullopt,
                                 std::nullopt, deadline, now, std::move(original));
}

Result<RuntimeCompletion> CharacterAuthority::take_region(RuntimeTicket ticket, MonotonicTime now) {
    constexpr auto operation = "storage.runtime.region_take";
    if (auto checked = impl_->owner(operation); !checked)
        return checked.error();
    if (!impl_->runtime_id || ticket.owner != *impl_->runtime_id || ticket.sequence == 0)
        return rejected(operation, "Unknown regional control owner or ticket");
    const auto position =
        std::find_if(impl_->pending.begin(), impl_->pending.end(),
                     [&](const auto& slot) { return slot && slot->ticket == ticket; });
    if (position == impl_->pending.end() || !(**position).control)
        return rejected(operation, "Ticket is not a retained regional control");
    if (auto observed = poll(now); !observed)
        return observed.error();
    auto& slot = **position;
    RuntimeCompletion completion{
        ticket,       slot.timed_out ? RuntimeDelivery::timed_out : RuntimeDelivery::pending,
        std::nullopt, std::nullopt,
        std::nullopt, slot.region_transfer};
    completion.region_transfers = slot.region_transfers;
    if (!slot.outcome)
        return completion;
    if (!slot.timed_out)
        completion.delivery = !*slot.outcome && needs_reconciliation(slot.outcome->error())
                                  ? RuntimeDelivery::reconciliation_required
                                  : RuntimeDelivery::ready;
    completion.outcome = std::move(slot.outcome);
    position->reset();
    return completion;
}

Result<void> CharacterAuthority::provision_account(net::AccountId account) {
    constexpr auto operation = "storage.characters.provision";
    if (auto result = impl_->check(operation, true); !result) {
        return result;
    }
    auto stats = impl_->sessions->stats();
    if (!stats) {
        return stats.error();
    }
    if (stats.value().accounts >= impl_->limits.accounts) {
        return rejected(operation, "Account admission capacity exhausted");
    }
    auto stored = impl_->call<AccountRecord>(detail::ProvisionAccount{account});
    if (!stored) {
        return impl_->storage_error(stored.error());
    }
    impl_->memberships.push_back({account, stored.value().roster_revision});
    return impl_->publish(impl_->sessions->provision_account(account));
}

Result<void>
CharacterAuthority::enroll_certificate(net::AccountId account,
                                       const net::CertificateFingerprint& certificate) {
    constexpr auto operation = "storage.characters.enroll";
    if (auto result = impl_->check(operation, true); !result) {
        return result;
    }
    auto stats = impl_->sessions->stats();
    if (!stats) {
        return stats.error();
    }
    if (stats.value().certificates >= impl_->limits.certificates) {
        return rejected(operation, "Certificate admission capacity exhausted");
    }
    auto stored = impl_->call<void>(detail::EnrollCertificate{account, certificate});
    if (!stored) {
        return impl_->storage_error(stored.error());
    }
    return impl_->publish(impl_->sessions->enroll_certificate(account, certificate));
}

Result<void> CharacterAuthority::revoke_account(net::AccountId account) {
    if (auto result = impl_->check("storage.characters.revoke_account", true); !result) {
        return result;
    }
    auto stored = impl_->call<void>(detail::RevokeAccount{account});
    if (!stored) {
        return impl_->storage_error(stored.error());
    }
    return impl_->publish(impl_->sessions->revoke_account(account));
}

Result<void>
CharacterAuthority::revoke_certificate(const net::CertificateFingerprint& certificate) {
    if (auto result = impl_->check("storage.characters.revoke_certificate", true); !result) {
        return result;
    }
    auto stored = impl_->call<void>(detail::RevokeCertificate{certificate});
    if (!stored) {
        return impl_->storage_error(stored.error());
    }
    return impl_->publish(impl_->sessions->revoke_certificate(certificate));
}

Result<bool> CharacterAuthority::revoke_session(net::SessionId session) {
    if (auto result = impl_->check("storage.characters.revoke_session"); !result) {
        return result.error();
    }
    return impl_->sessions->revoke_session(session);
}

Result<EconomyRecord> CharacterAuthority::initialize_economy(net::AccountId account,
                                                             net::CharacterId character,
                                                             const EconomyState& initial) {
    if (auto result = impl_->check("storage.characters.initialize_economy", true); !result) {
        return result.error();
    }
    auto stored =
        impl_->call<EconomyRecord>(detail::InitializeEconomy{account, character, initial});
    if (!stored) {
        return impl_->storage_error(stored.error());
    }
    return stored;
}

Result<CharacterRoster> CharacterAuthority::roster(net::TlsTransport& transport,
                                                   net::AccountId account, MonotonicTime now) {
    if (auto result = impl_->check("storage.characters.roster", true); !result) {
        return result.error();
    }
    auto admitted = impl_->sessions->authorize_account(transport, account, now);
    if (!admitted) {
        return admitted.error();
    }
    auto stored = impl_->call<CharacterRoster>(detail::ReadRoster{admitted.value()});
    if (!stored) {
        return impl_->storage_error(stored.error());
    }
    return stored;
}

Result<SelectionRoster> CharacterAuthority::selection_roster(net::TlsTransport& transport,
                                                             net::AccountId account,
                                                             MonotonicTime now) {
    constexpr auto operation = "storage.characters.selection_roster";
    if (auto result = impl_->check(operation); !result)
        return result.error();
    auto admitted = impl_->sessions->authorize_account(transport, account, now);
    if (!admitted)
        return admitted.error();
    const auto owner =
        std::ranges::find(impl_->memberships, admitted.value(), &Impl::Membership::account);
    if (owner == impl_->memberships.end())
        return impl_->storage_error(
            rejected(operation, "Missing durable membership", ErrorCode::execution_failed));
    SelectionRoster result{owner->account, owner->revision, {}};
    result.characters.reserve(maximum_characters_per_account);
    for (const auto& row : impl_->bindings)
        if (row.account == owner->account)
            result.characters.push_back({row.character, row.entity, Name{row.name.data()}});
    std::ranges::sort(result.characters, {}, &SelectionCharacter::character);
    return result;
}

Result<CharacterRecord> CharacterAuthority::create_character(net::TlsTransport& transport,
                                                             net::AccountId account,
                                                             std::uint64_t expected_roster_revision,
                                                             const CharacterState& initial,
                                                             MonotonicTime now) {
    constexpr auto operation = "storage.characters.create";
    if (auto result = impl_->check(operation, true); !result) {
        return result.error();
    }
    auto admitted = impl_->sessions->authorize_account(transport, account, now);
    if (!admitted) {
        return admitted.error();
    }
    auto stats = impl_->sessions->stats();
    if (!stats) {
        return stats.error();
    }
    if (stats.value().characters >= impl_->limits.characters) {
        return rejected(operation, "Character admission capacity exhausted");
    }
    const auto owner =
        std::ranges::find(impl_->memberships, admitted.value(), &Impl::Membership::account);
    if (owner == impl_->memberships.end())
        return impl_->storage_error(
            rejected(operation, "Missing durable membership", ErrorCode::execution_failed));
    auto stored = impl_->call<CharacterRecord>(
        detail::CreateCharacter{admitted.value(), expected_roster_revision, initial});
    if (!stored) {
        return impl_->storage_error(stored.error());
    }
    if (auto result = impl_->publish(
            impl_->sessions->assign_character(admitted.value(), stored.value().character));
        !result) {
        return result.error();
    }
    impl_->add_binding(stored.value());
    owner->revision = expected_roster_revision + 1;
    return stored;
}

Result<net::SessionSnapshot> CharacterAuthority::apply(net::TlsTransport& transport,
                                                       const net::SessionRequest& request,
                                                       MonotonicTime now) {
    if (auto result = impl_->check("storage.characters.session"); !result) {
        return result.error();
    }
    return impl_->sessions->apply(transport, request, now);
}

Result<net::SessionSnapshot> CharacterAuthority::authorize_entity(net::TlsTransport& transport,
                                                                  const Scene& scene,
                                                                  EntityHandle entity,
                                                                  MonotonicTime now) {
    constexpr auto operation = "storage.characters.authorize_entity";
    if (auto result = impl_->check(operation); !result)
        return result.error();
    auto session = impl_->sessions->current(transport, now);
    if (!session)
        return session.error();
    if (!session.value().ready || !session.value().active)
        return rejected(operation, "Gameplay requires a live ready character session");
    if (auto reference = impl_->binding(scene, entity, session.value()); !reference)
        return reference.error();
    return session;
}

Result<net::ReplicationPublication> CharacterAuthority::publish_replication(
    net::ReplicationServer& publisher, Scene& scene, std::span<const EntityHandle> published,
    net::TlsTransport& transport, MonotonicTime now, std::size_t available_framed_bytes) {
    constexpr auto operation = "storage.characters.replication.publish";
    if (auto checked = impl_->check(operation); !checked)
        return checked.error();
    SceneQueryOptions query;
    query.page_size = 1;
    query.scan_budget = 1;
    auto observation = scene.query_entities(query);
    if (!observation)
        return observation.error();
    const auto* scope = std::get_if<RegionSceneScope>(&observation.value().scope());
    if (!scope || scope->world != impl_->world)
        return rejected(operation,
                        "Replication source must belong to the durable authoritative world");
    return publisher.publish(scene, published, *impl_->sessions, transport, now,
                             available_framed_bytes);
}

Result<net::ReplicationControlResult>
CharacterAuthority::control_replication(net::ReplicationServer& publisher,
                                        net::TlsTransport& transport,
                                        const net::ReplicationControl& control, MonotonicTime now) {
    constexpr auto operation = "storage.characters.replication.control";
    if (auto checked = impl_->check(operation); !checked)
        return checked.error();
    return publisher.control(*impl_->sessions, transport, control, now);
}

Result<net::InterestPublishResult>
CharacterAuthority::publish_interest(net::InterestServer& publisher, Scene& scene,
                                     std::span<const net::InterestEntry> catalog,
                                     net::TlsTransport& transport, MonotonicTime now) {
    constexpr auto operation = "storage.characters.interest.publish";
    if (auto checked = impl_->check(operation); !checked)
        return checked.error();
    SceneQueryOptions options;
    options.fields = {false, false, false};
    options.page_size = 1;
    options.scan_budget = 1;
    auto page = scene.query_entities(options);
    if (!page)
        return page.error();
    const auto* scope = std::get_if<RegionSceneScope>(&page.value().scope());
    if (!scope || scope->world != impl_->world)
        return rejected(operation, "Interest requires the durable authoritative world");
    return publisher.publish(scene, catalog, *impl_->sessions, transport, now);
}

Result<net::ReplicationControlResult> CharacterAuthority::control_interest(
    net::InterestServer& publisher, Scene& scene, std::span<const net::InterestEntry> catalog,
    net::TlsTransport& transport, const net::ReplicationControl& control, MonotonicTime now) {
    constexpr auto operation = "storage.characters.interest.control";
    if (auto checked = impl_->check(operation); !checked)
        return checked.error();
    SceneQueryOptions options;
    options.fields = {false, false, false};
    options.page_size = 1;
    options.scan_budget = 1;
    auto page = scene.query_entities(options);
    if (!page)
        return page.error();
    const auto* scope = std::get_if<RegionSceneScope>(&page.value().scope());
    if (!scope || scope->world != impl_->world)
        return rejected(operation, "Interest requires the durable authoritative world");
    return publisher.control(scene, catalog, *impl_->sessions, transport, control, now);
}

Result<CharacterRecord> CharacterAuthority::load(net::TlsTransport& transport,
                                                 const net::SessionEnvelope& authority,
                                                 MonotonicTime now) {
    auto session = impl_->current(transport, authority, now, "storage.characters.load");
    if (!session) {
        return session.error();
    }
    auto admitted = impl_->sessions->apply(transport, net::HeartbeatRequest{authority}, now);
    if (!admitted) {
        return admitted.error();
    }
    auto stored = impl_->call<CharacterRecord>(
        detail::ReadCharacter{session.value().account, session.value().character});
    if (!stored) {
        return impl_->storage_error(stored.error());
    }
    return stored;
}

Result<CharacterRecord> CharacterAuthority::save(net::TlsTransport& transport,
                                                 const net::SessionEnvelope& authority,
                                                 std::uint64_t expected_revision,
                                                 const CharacterState& accepted_state,
                                                 MonotonicTime now) {
    constexpr auto operation = "storage.characters.save";
    auto session = impl_->current(transport, authority, now, operation);
    if (!session) {
        return session.error();
    }
    if (auto result = validate_character_state(accepted_state, impl_->world); !result) {
        return result.error();
    }
    auto admitted = impl_->sessions->apply(transport, net::HeartbeatRequest{authority}, now);
    if (!admitted) {
        return admitted.error();
    }
    auto saved = impl_->call<CharacterRecord>(detail::SaveCharacter{
        session.value().account, session.value().character, expected_revision, accepted_state});
    if (!saved) {
        return impl_->storage_error(saved.error());
    }
    impl_->publish_save(saved.value());
    if (impl_->faulted)
        return rejected(operation, "Saved character binding requires reconciliation",
                        ErrorCode::execution_failed);
    return saved;
}

Result<EconomyRecord> CharacterAuthority::economy(net::TlsTransport& transport,
                                                  const net::SessionEnvelope& authority,
                                                  MonotonicTime now) {
    auto session = impl_->current(transport, authority, now, "storage.characters.economy");
    if (!session) {
        return session.error();
    }
    auto admitted = impl_->sessions->apply(transport, net::HeartbeatRequest{authority}, now);
    if (!admitted) {
        return admitted.error();
    }
    auto stored = impl_->call<EconomyRecord>(
        detail::ReadEconomy{session.value().account, session.value().character});
    if (!stored) {
        return impl_->storage_error(stored.error());
    }
    return stored;
}

Result<OperationStream> CharacterAuthority::operation_stream(net::TlsTransport& transport,
                                                             const net::SessionEnvelope& authority,
                                                             MonotonicTime now) {
    auto session = impl_->current(transport, authority, now, "storage.characters.operation_stream");
    if (!session) {
        return session.error();
    }
    auto admitted = impl_->sessions->apply(transport, net::HeartbeatRequest{authority}, now);
    if (!admitted) {
        return admitted.error();
    }
    auto stored =
        impl_->call<OperationStream>(detail::ReadOperationStream{session.value().account});
    if (!stored) {
        return impl_->storage_error(stored.error());
    }
    return stored;
}

Result<TransferResult> CharacterAuthority::transfer(net::TlsTransport& transport,
                                                    const net::SessionEnvelope& authority,
                                                    const TransferRequest& request,
                                                    MonotonicTime now) {
    constexpr auto operation = "storage.characters.transfer";
    auto session = impl_->current(transport, authority, now, operation);
    if (!session) {
        return session.error();
    }
    // Durable retry identity is separate from the live command envelope. A new
    // session may resolve an owned old operation; copied account/character IDs
    // never authorize it, even if its retained receipt exists.
    if (request.operation.actor != session.value().account ||
        request.source != session.value().character) {
        return rejected(operation);
    }
    if (auto result = validate_transfer_request(request); !result) {
        return result.error();
    }
    auto admitted = impl_->sessions->apply(transport, net::HeartbeatRequest{authority}, now);
    if (!admitted) {
        return admitted.error();
    }
    auto stored = impl_->call<TransferResult>(request);
    if (!stored) {
        return impl_->storage_error(stored.error());
    }
    return stored;
}

Result<RuntimeTicket> CharacterAuthority::Impl::submit(net::TlsTransport& transport,
                                                       const net::SessionEnvelope& envelope,
                                                       Scene& scene, EntityHandle entity,
                                                       detail::StoreCommand command,
                                                       MonotonicTime deadline, MonotonicTime now) {
    constexpr auto operation = "storage.runtime.submit";
    if (auto checked = check(operation); !checked)
        return checked.error();
    if (auto checked = submission_preflight(deadline, now); !checked)
        return checked.error();
    auto session = current(transport, envelope, now, operation, false);
    if (!session)
        return session.error();
    if (gameplay_pending(session.value().account))
        return rejected(operation, "Account already has a retained runtime operation");
    auto reference = binding(scene, entity, session.value());
    if (!reference)
        return reference.error();
    const RuntimeTicket ticket{*runtime_id, last_ticket + 1};
    Pending candidate{ticket,   session.value(), std::move(reference).value(),
                      deadline, std::nullopt,    std::nullopt};
    // Retain the exact request and writer the worker will receive. Preflight
    // owner and writer before spending the shared live session sequence.
    if (auto* saved = std::get_if<detail::SaveCharacter>(&command)) {
        saved->account = session.value().account;
        saved->character = session.value().character;
        candidate.save = RuntimeSaveRequest{saved->revision, saved->state};
        candidate.writer = saved->writer;
    } else if (const auto* transfer = std::get_if<detail::FencedTransfer>(&command)) {
        if (transfer->request.operation.actor != session.value().account ||
            transfer->request.source != session.value().character)
            return rejected(operation);
        candidate.transfer = transfer->request;
        candidate.writer = transfer->writer;
    } else if (const auto* inventory = std::get_if<detail::FencedInventory>(&command)) {
        const auto& bag = inventory->request.owner;
        if (expected_store != bag.store || bag.account != session.value().account ||
            bag.character != session.value().character || ownership_pending(bag.character))
            return rejected(operation);
        candidate.inventory = inventory->request;
        candidate.writer = inventory->writer;
    } else {
        return rejected(operation, "Unknown gameplay storage command", ErrorCode::invalid_argument);
    }
    if (auto checked =
            writer_check(session.value().character,
                         std::get<WorldEntityId>(candidate.entity->identity), candidate.writer);
        !checked)
        return checked.error();
    auto admitted = sessions->apply(transport, net::HeartbeatRequest{envelope}, now);
    if (!admitted)
        return admitted.error();
    return enqueue(std::move(candidate), std::move(command), now);
}

Result<RuntimeTicket>
CharacterAuthority::submit_save(net::TlsTransport& transport, const net::SessionEnvelope& authority,
                                Scene& scene, EntityHandle entity, std::uint64_t expected_revision,
                                const CharacterState& accepted_state, MonotonicTime deadline,
                                MonotonicTime now, std::optional<RegionWriter> writer) {
    if (auto checked = impl_->check("storage.runtime.save"); !checked)
        return checked.error();
    if (auto validated = validate_character_state(accepted_state, impl_->world); !validated)
        return validated.error();
    if (expected_revision == 0 || expected_revision > maximum_durable_revision)
        return rejected("storage.runtime.save", "Invalid expected character revision",
                        ErrorCode::invalid_argument);
    if (auto checked = impl_->submission_preflight(deadline, now); !checked)
        return checked.error();
    // Fill the IDs from the validated current session; the temporary values are
    // replaced inside submit before the command can reach the worker.
    auto session = impl_->current(transport, authority, now, "storage.runtime.save", false);
    if (!session)
        return session.error();
    return impl_->submit(transport, authority, scene, entity,
                         detail::SaveCharacter{session.value().account, session.value().character,
                                               expected_revision, accepted_state, writer},
                         deadline, now);
}

Result<RuntimeTicket> CharacterAuthority::submit_transfer(net::TlsTransport& transport,
                                                          const net::SessionEnvelope& authority,
                                                          Scene& scene, EntityHandle entity,
                                                          const TransferRequest& request,
                                                          MonotonicTime deadline, MonotonicTime now,
                                                          std::optional<RegionWriter> writer) {
    if (auto checked = impl_->check("storage.runtime.transfer"); !checked)
        return checked.error();
    if (auto validated = validate_transfer_request(request); !validated)
        return validated.error();
    return impl_->submit(transport, authority, scene, entity,
                         detail::FencedTransfer{request, writer}, deadline, now);
}

Result<RuntimeTicket> CharacterAuthority::submit_inventory(
    net::TlsTransport& transport, const net::SessionEnvelope& authority, Scene& scene,
    EntityHandle entity, const InventoryRequest& request, MonotonicTime deadline, MonotonicTime now,
    const RegionWriter& writer) {
    if (auto checked = impl_->check("storage.runtime.inventory"); !checked)
        return checked.error();
    if (auto validated = validate_inventory_request(request); !validated)
        return validated.error();
    return impl_->submit(transport, authority, scene, entity,
                         detail::FencedInventory{request, writer}, deadline, now);
}

Result<RuntimeTicket> CharacterAuthority::submit_trade(
    net::TlsTransport& first, net::TlsTransport& second, const net::SessionEnvelope& confirmation,
    Scene& scene, EntityHandle first_entity, EntityHandle second_entity,
    const TradeRequest& request, MonotonicTime deadline, MonotonicTime now,
    const RegionWriter& first_writer, const RegionWriter& second_writer) {
    constexpr auto operation = "storage.runtime.trade";
    if (auto checked = impl_->check(operation); !checked)
        return checked.error();
    if (auto valid = validate_trade_request(request); !valid)
        return valid.error();
    if (auto checked = impl_->submission_preflight(deadline, now); !checked)
        return checked.error();
    const bool confirms_first = confirmation.character == request.first.owner.character;
    if (!confirms_first && confirmation.character != request.second.owner.character)
        return rejected(operation, "Confirmation must belong to a trade participant");

    struct Participant {
        net::SessionSnapshot session;
        EntityReference entity;
    };
    const auto participant = [&](net::TlsTransport& transport, EntityHandle entity,
                                 const InventoryOwner& owner,
                                 const RegionWriter& writer) -> Result<Participant> {
        auto live = owner.character == confirmation.character
                        ? impl_->current(transport, confirmation, now, operation, false)
                        : impl_->sessions->current(transport, now);
        if (!live)
            return live.error();
        const auto& session = live.value();
        if (!session.active || !session.ready || owner.store != impl_->expected_store ||
            owner.account != session.account || owner.character != session.character)
            return rejected(operation, "Trade requires both ready inventory owners");
        if (impl_->gameplay_pending(owner.account) || impl_->ownership_pending(owner.character))
            return rejected(operation, "Trade requires both accounts and writers to be settled");
        auto reference = impl_->binding(scene, entity, session);
        if (!reference)
            return reference.error();
        if (auto valid = impl_->writer_check(
                owner.character, std::get<WorldEntityId>(reference.value().identity), writer);
            !valid)
            return valid.error();
        return Participant{session, std::move(reference).value()};
    };
    auto a = participant(first, first_entity, request.first.owner, first_writer);
    if (!a)
        return a.error();
    auto b = participant(second, second_entity, request.second.owner, second_writer);
    if (!b)
        return b.error();

    // No borrowed transport or Scene access crosses the worker boundary.
    detail::StoreCommand command = detail::FencedTrade{request, first_writer, second_writer};
    auto admitted = impl_->sessions->apply(confirms_first ? first : second,
                                           net::HeartbeatRequest{confirmation}, now);
    if (!admitted)
        return admitted.error();
    (confirms_first ? a : b).value().session = admitted.value();
    const RuntimeTicket ticket{*impl_->runtime_id, impl_->last_ticket + 1};
    Impl::Pending candidate{ticket,   a.value().session, a.value().entity,
                            deadline, std::nullopt,      std::nullopt};
    candidate.writer = first_writer;
    candidate.trade = RuntimeTrade{request, second_writer, b.value().session, b.value().entity};
    return impl_->enqueue(std::move(candidate), std::move(command), now);
}

Result<RuntimeStats> CharacterAuthority::poll(MonotonicTime now) {
    constexpr auto operation = "storage.runtime.poll";
    if (auto checked = impl_->owner(operation); !checked)
        return checked.error();
    if (!impl_->runtime_id)
        return rejected(operation, "Runtime polling requires open_runtime",
                        ErrorCode::invalid_configuration);
    if (auto checked = impl_->runtime_time(now); !checked)
        return checked.error();
    if (impl_->worker) {
        while (auto token = impl_->worker->poll()) {
            if (token->slot >= impl_->pending.size() || !impl_->pending[token->slot] ||
                impl_->pending[token->slot]->ticket.sequence != token->sequence ||
                impl_->pending[token->slot]->ticket.owner != *impl_->runtime_id) {
                impl_->faulted = true;
                return rejected(operation,
                                "Completion identity does not match its retained operation",
                                ErrorCode::execution_failed);
            }
            auto& slot = *impl_->pending[token->slot];
            auto result = impl_->worker->take(*token);
            if (!result) {
                slot.outcome.emplace(impl_->storage_error(std::move(result).error()));
            } else if (auto* saved = std::get_if<CharacterRecord>(&result.value());
                       saved && slot.save) {
                // Keep the committed name even if the original gameplay
                // session has since been replaced and delivery will be fenced.
                impl_->publish_save(*saved);
                slot.outcome.emplace(RuntimeValue{std::move(*saved)});
            } else if (auto* transferred = std::get_if<TransferResult>(&result.value());
                       transferred && slot.transfer) {
                slot.outcome.emplace(RuntimeValue{std::move(*transferred)});
            } else if (auto* inventory = std::get_if<InventoryResult>(&result.value());
                       inventory && slot.inventory &&
                       inventory->snapshot.owner == slot.inventory->owner) {
                impl_->publish_equipment(*inventory);
                slot.outcome.emplace(RuntimeValue{std::move(*inventory)});
            } else if (auto* trade = std::get_if<TradeResult>(&result.value());
                       trade && slot.trade) {
                // Equipped stacks never participate in an exchange.
                slot.outcome.emplace(RuntimeValue{*trade});
            } else if (auto* claimed = std::get_if<RegionOwnership>(&result.value());
                       claimed && slot.control && slot.claim) {
                impl_->publish_owner(*claimed);
                slot.outcome.emplace(RuntimeValue{std::move(*claimed)});
            } else if (auto* committed = std::get_if<RegionTransferResult>(&result.value());
                       committed && slot.control && slot.region_transfer) {
                impl_->publish_owner({committed->writer, committed->request});
                slot.outcome.emplace(RuntimeValue{std::move(*committed)});
            } else if (auto* batch_committed =
                           std::get_if<std::vector<RegionTransferResult>>(&result.value());
                       batch_committed && slot.control && !slot.region_transfers.empty()) {
                std::array<std::size_t, 32> indices{};
                bool valid = batch_committed->size() == slot.region_transfers.size() &&
                             batch_committed->size() <= indices.size();
                for (std::size_t index = 0; valid && index < batch_committed->size(); ++index) {
                    const auto& value = (*batch_committed)[index];
                    auto expected = value.request.source;
                    expected.region = value.request.destination;
                    expected.instance = value.request.destination_instance;
                    if (expected.epoch == maximum_durable_revision) {
                        valid = false;
                        break;
                    }
                    ++expected.epoch;
                    const auto found =
                        std::find_if(impl_->region_owners.begin(), impl_->region_owners.end(),
                                     [&](const auto& row) {
                                         return row.writer.character == value.writer.character;
                                     });
                    valid = value.request == slot.region_transfers[index] &&
                            value.writer == expected && found != impl_->region_owners.end();
                    if (valid)
                        indices[index] =
                            static_cast<std::size_t>(found - impl_->region_owners.begin());
                }
                if (!valid) {
                    impl_->faulted = true;
                    slot.outcome.emplace(
                        rejected(operation, "Committed regional batch has unexpected identities",
                                 ErrorCode::execution_failed));
                } else {
                    // All results are validated before any cache publication.
                    // Owned fixed-size row assignments and vector move cannot fail.
                    static_assert(std::is_nothrow_copy_assignable_v<RegionOwnership>);
                    slot.outcome.emplace(RuntimeValue{std::move(*batch_committed)});
                    const auto& values =
                        std::get<std::vector<RegionTransferResult>>(slot.outcome->value());
                    for (std::size_t index = 0; index < values.size(); ++index)
                        impl_->region_owners[indices[index]] = {values[index].writer,
                                                                values[index].request};
                }
            } else {
                impl_->faulted = true;
                slot.outcome.emplace(rejected(operation,
                                              "Completion has an unexpected operation kind",
                                              ErrorCode::execution_failed));
            }
        }
    }
    for (auto& slot : impl_->pending)
        if (slot && now >= slot->deadline) {
            slot->timed_out = true;
            impl_->faulted = true;
        }
    return impl_->stats();
}

Result<RuntimeStats> CharacterAuthority::runtime_stats() const {
    if (auto checked = impl_->owner("storage.runtime.stats"); !checked)
        return checked.error();
    if (!impl_->runtime_id)
        return rejected("storage.runtime.stats", "Runtime statistics require open_runtime",
                        ErrorCode::invalid_configuration);
    return impl_->stats();
}

Result<RuntimeCompletion> CharacterAuthority::take(RuntimeTicket ticket,
                                                   net::TlsTransport& transport, Scene& scene,
                                                   MonotonicTime now,
                                                   std::optional<RegionWriter> current_writer) {
    constexpr auto operation = "storage.runtime.take";
    if (auto checked = impl_->owner(operation); !checked)
        return checked.error();
    if (!impl_->runtime_id || ticket.owner != *impl_->runtime_id || ticket.sequence == 0)
        return rejected(operation, "Unknown runtime owner or ticket");
    const auto position =
        std::find_if(impl_->pending.begin(), impl_->pending.end(),
                     [&](const auto& slot) { return slot && slot->ticket == ticket; });
    if (position == impl_->pending.end())
        return rejected(operation, "Runtime ticket is not retained");
    if ((**position).trade)
        return rejected(operation, "Bilateral trades require take_trade");
    if ((**position).control || !(**position).session || !(**position).entity)
        return rejected(operation, "Regional controls require take_region");
    if (auto result = poll(now); !result)
        return result.error();
    auto& slot = **position;
    if (auto checked =
            impl_->writer_check(slot.session->character,
                                std::get<WorldEntityId>(slot.entity->identity), current_writer);
        !checked)
        return checked.error();
    RuntimeCompletion completion{
        ticket, slot.timed_out ? RuntimeDelivery::timed_out : RuntimeDelivery::pending,
        slot.transfer, std::nullopt};
    completion.writer = slot.writer;
    completion.save = slot.save;
    completion.inventory = slot.inventory;
    completion.session = slot.session;
    completion.entity = slot.entity;
    if (!slot.outcome)
        return completion;
    auto live = impl_->sessions->current(transport, now);
    const bool authorized = live && live.value().active && live.value().ready &&
                            live.value().session == slot.session->session &&
                            live.value().account == slot.session->account &&
                            live.value().character == slot.session->character &&
                            live.value().ownership_epoch == slot.session->ownership_epoch;
    auto resolved = scene.resolve(*slot.entity);
    if (!slot.timed_out) {
        if (!authorized || !resolved)
            completion.delivery = RuntimeDelivery::fenced;
        else {
            completion.delivery = !*slot.outcome && needs_reconciliation(slot.outcome->error())
                                      ? RuntimeDelivery::reconciliation_required
                                      : RuntimeDelivery::ready;
        }
    }
    // Settlement is a trusted owner result even when its player/scene delivery
    // is fenced or late. Retain it for explicit reconciliation, never publish it
    // to gameplay merely because a durable operation completed.
    completion.outcome = std::move(slot.outcome);
    position->reset();
    return completion;
}

Result<RuntimeCompletion> CharacterAuthority::take_inventory_fenced(RuntimeTicket ticket,
                                                                    MonotonicTime now) {
    constexpr auto operation = "storage.runtime.inventory_fenced_take";
    if (auto checked = impl_->owner(operation); !checked)
        return checked.error();
    if (!impl_->runtime_id || ticket.owner != *impl_->runtime_id || ticket.sequence == 0)
        return rejected(operation, "Unknown inventory owner or ticket");
    const auto position =
        std::find_if(impl_->pending.begin(), impl_->pending.end(),
                     [&](const auto& slot) { return slot && slot->ticket == ticket; });
    if (position == impl_->pending.end() || !(**position).inventory)
        return rejected(operation, "Ticket is not a retained inventory operation");
    if (auto observed = poll(now); !observed)
        return observed.error();
    auto& slot = **position;
    RuntimeCompletion completion{
        ticket, slot.timed_out ? RuntimeDelivery::timed_out : RuntimeDelivery::pending,
        std::nullopt, std::nullopt};
    completion.writer = slot.writer;
    completion.session = slot.session;
    completion.entity = slot.entity;
    completion.inventory = slot.inventory;
    if (!slot.outcome)
        return completion;
    if (!slot.timed_out)
        completion.delivery = !*slot.outcome && needs_reconciliation(slot.outcome->error())
                                  ? RuntimeDelivery::reconciliation_required
                                  : RuntimeDelivery::fenced;
    completion.outcome = std::move(slot.outcome);
    position->reset();
    return completion;
}

Result<RuntimeCompletion> CharacterAuthority::take_trade(RuntimeTicket ticket, MonotonicTime now) {
    constexpr auto operation = "storage.runtime.trade_take";
    if (auto checked = impl_->owner(operation); !checked)
        return checked.error();
    if (!impl_->runtime_id || ticket.owner != *impl_->runtime_id || ticket.sequence == 0)
        return rejected(operation, "Unknown trade owner or ticket");
    const auto position =
        std::find_if(impl_->pending.begin(), impl_->pending.end(),
                     [&](const auto& slot) { return slot && slot->ticket == ticket; });
    if (position == impl_->pending.end() || !(**position).trade)
        return rejected(operation, "Ticket is not a retained trade");
    if (auto observed = poll(now); !observed)
        return observed.error();
    auto& slot = **position;
    RuntimeCompletion completion{
        ticket, slot.timed_out ? RuntimeDelivery::timed_out : RuntimeDelivery::pending,
        std::nullopt, std::nullopt};
    completion.writer = slot.writer;
    completion.session = slot.session;
    completion.entity = slot.entity;
    completion.trade = slot.trade;
    if (!slot.outcome)
        return completion;
    // Recovery must be able to drain this ticket after either participant
    // disconnects. A trusted settlement cannot authorize delivery to a player.
    if (!slot.timed_out)
        completion.delivery = !*slot.outcome && needs_reconciliation(slot.outcome->error())
                                  ? RuntimeDelivery::reconciliation_required
                                  : RuntimeDelivery::fenced;
    completion.outcome = std::move(slot.outcome);
    position->reset();
    return completion;
}

Result<void> CharacterAuthority::recover() {
    constexpr auto operation = "storage.runtime.recover";
    if (auto checked = impl_->owner(operation); !checked)
        return checked;
    if (!impl_->runtime_id || !impl_->expected_store)
        return rejected(operation, "Runtime recovery requires open_runtime",
                        ErrorCode::invalid_configuration);
    if (impl_->retained() != 0)
        return rejected(operation,
                        "Settle and take every retained runtime outcome before recovery");
    auto identity = generate_stable_id();
    if (!identity)
        return identity.error();
    impl_->faulted = true;
    impl_->worker.reset(); // Joins; the old Store is destroyed on its worker.
    auto worker =
        detail::RuntimeWorker::open(impl_->runtime_path, *impl_->expected_store, impl_->world);
    if (!worker)
        return worker.error();
    auto registry = worker.value()->execute(detail::ReadRegistry{});
    if (!registry)
        return registry.error();
    const auto& records = std::get<DurableRegistry>(registry.value());
    auto sessions = hydrate(records, impl_->limits);
    if (!sessions)
        return sessions.error();
    impl_->sessions = std::move(sessions).value();
    impl_->hydrate_bindings(records);
    impl_->worker = std::move(worker).value();
    impl_->runtime_id = RuntimeId{identity.value()};
    impl_->last_ticket = 0;
    impl_->faulted = false;
    if (auto hydrated = impl_->hydrate_owners(); !hydrated) {
        impl_->faulted = true;
        return hydrated;
    }
    return {};
}

} // namespace shark::storage

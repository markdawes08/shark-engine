#pragma once

#include "project_session.hpp"

#include <nlohmann/json.hpp>

#include <functional>
#include <utility>

namespace shark::editor {

// One local draft over the same project-scoped commands as SharkAuthor.
// Only the service validates definitions, resolves NPCs and publishes files.
class WayfarerPanel final {
  public:
    using Request = std::function<Result<tools::AuthoringProtocolReply>(
        ProjectSession&, std::string_view method, std::string_view parameters)>;
    explicit WayfarerPanel(ProjectSession& session, Request request = {})
        : session_(session), request_(std::move(request)) {}

    [[nodiscard]] bool loaded() const noexcept {
        return !baseline_.is_null();
    }
    [[nodiscard]] bool uncertain() const noexcept {
        return !pending_.is_null();
    }
    [[nodiscard]] bool has_changes() const noexcept {
        return uncertain() || catalog_ != baseline_;
    }
    [[nodiscard]] const nlohmann::json& catalog() const noexcept {
        return catalog_;
    }
    [[nodiscard]] nlohmann::json& draft() noexcept {
        return catalog_;
    }
    [[nodiscard]] const nlohmann::json& npcs() const noexcept {
        return npcs_;
    }
    [[nodiscard]] const std::string& notice() const noexcept {
        return notice_;
    }
    [[nodiscard]] Result<void> load();
    [[nodiscard]] Result<void> validate();
    [[nodiscard]] Result<void> write();
    [[nodiscard]] Result<void> reconcile();
    [[nodiscard]] Result<void> discard();
    [[nodiscard]] Result<void> add_item();
    [[nodiscard]] Result<void> add_quest();

  private:
    [[nodiscard]] bool current() const noexcept;
    [[nodiscard]] Result<void> read(bool reconciling);
    [[nodiscard]] Result<nlohmann::json> call(std::string_view method, std::string_view parameters);

    ProjectSession& session_;
    Request request_;
    std::uint64_t scene_instance_{};
    nlohmann::json catalog_, baseline_, pending_, npcs_, revision_;
    std::string notice_;
};
} // namespace shark::editor

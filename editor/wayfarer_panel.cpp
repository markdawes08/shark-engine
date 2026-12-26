#include "wayfarer_panel.hpp"

#include <shark/stable_id.hpp>

namespace shark::editor {
namespace {
using Json = nlohmann::json;
Error conflict(const char* message) {
    return {ErrorCode::conflict, message, {.operation = "editor.wayfarer"}};
}
Error incomplete() {
    return {ErrorCode::execution_failed,
            "Cannot confirm the Wayfarer operation. Check the draft before continuing.",
            {.operation = "editor.wayfarer"}};
}
template <class F> Result<void> boundary(F&& operation) {
    try {
        return operation();
    } catch (...) {
        return incomplete();
    }
}
} // namespace

bool WayfarerPanel::current() const noexcept {
    return loaded() && session_.state_current() && session_.state().open &&
           session_.state().revision.scene_instance == scene_instance_;
}

Result<Json> WayfarerPanel::call(std::string_view method, std::string_view parameters) {
    auto reply =
        request_ ? request_(session_, method, parameters) : session_.request(method, parameters);
    if (!reply)
        return std::move(reply).error();
    bool rejected = false;
    auto result = checked_result(reply.value(), &rejected);
    // Only a definitive rejection by the project owner can release a sent
    // draft without a publication receipt or an explicit readback.
    if (rejected && method == "wayfarer.write")
        pending_ = nullptr;
    return result;
}

Result<void> WayfarerPanel::load() {
    if (has_changes())
        return conflict("Write or discard the Wayfarer draft before reloading.");
    return read(false);
}
Result<void> WayfarerPanel::reconcile() {
    if (!current() || !uncertain())
        return conflict("There is no pending Wayfarer write for this scene.");
    return read(true);
}
Result<void> WayfarerPanel::read(bool reconciling) {
    return boundary([&]() -> Result<void> {
        if (!session_.state_current() || !session_.state().open)
            return conflict("Open or refresh the project before reading Wayfarer.");
        const auto instance = session_.state().revision.scene_instance;
        auto result = call("wayfarer.read", "{}");
        if (!result)
            return result.error();
        auto& observed = result.value();
        auto& revision = observed.at("revision");
        auto& catalog = observed.at("catalog");
        auto& npcs = observed.at("npcs");
        if ((!revision.is_null() && !revision.is_string()) || !npcs.is_array() ||
            !catalog.at("items").is_array() || !catalog.at("quests").is_array() ||
            catalog.at("project_id") != session_.state().project_id ||
            catalog.at("scene_id") != session_.state().scene_id)
            return incomplete();
        if (reconciling && (revision.is_null() || catalog != pending_))
            return conflict("The file differs from the submitted catalog. Keep or discard the "
                            "draft before reloading.");
        if (!reconciling)
            catalog_ = catalog;
        baseline_ = std::move(catalog);
        npcs_ = std::move(npcs);
        revision_ = std::move(revision);
        scene_instance_ = instance;
        pending_ = nullptr;
        notice_ = reconciling           ? "Saved content matches. Original durability is unknown."
                  : revision_.is_null() ? "New catalog. Write to create the file."
                                        : "Loaded Wayfarer.sharkgame.";
        return {};
    });
}
Result<void> WayfarerPanel::validate() {
    return boundary([&]() -> Result<void> {
        if (!current() || uncertain())
            return conflict("Load a catalog or reconcile the pending write first.");
        auto result = call("wayfarer.validate", Json{{"catalog", catalog_}}.dump());
        if (!result)
            return result.error();
        if (result.value().at("valid") != true)
            return incomplete();
        notice_ = "Catalog validated against the active scene.";
        return {};
    });
}
Result<void> WayfarerPanel::write() {
    return boundary([&]() -> Result<void> {
        if (!current() || uncertain() || !has_changes())
            return conflict("There is no writable Wayfarer draft.");
        if (session_.state().dirty)
            return conflict("Save the scene before writing the catalog.");
        const auto parameters =
            Json{{"catalog", catalog_}, {"expected_revision", revision_}}.dump();
        pending_ = catalog_;
        auto result = call("wayfarer.write", parameters);
        if (!result)
            return result.error();
        auto& revision = result.value().at("revision");
        const auto& publication = result.value().at("publication");
        if (!revision.is_string() || publication.at("published") != true ||
            publication.at("bytes").get<std::uint64_t>() == 0)
            return incomplete();
        notice_ = "Written (" + publication.at("durability").get<std::string>() + ").";
        revision_ = std::move(revision);
        baseline_ = std::move(pending_);
        return {};
    });
}
Result<void> WayfarerPanel::discard() {
    catalog_ = baseline_ = pending_ = npcs_ = revision_ = nullptr;
    notice_.clear();
    return {};
}
Result<void> WayfarerPanel::add_item() {
    return boundary([&]() -> Result<void> {
        if (!current() || uncertain())
            return conflict("Load a catalog or reconcile the pending write first.");
        auto& items = catalog_.at("items");
        if (items.size() >= 32)
            return conflict("A catalog holds up to 32 items.");
        const auto id = generate_stable_id();
        if (!id)
            return id.error();
        items.push_back({{"id", id.value().to_string()},
                         {"name", "New item"},
                         {"stack_limit", 1},
                         {"slot", "none"},
                         {"power", 0}});
        return {};
    });
}
Result<void> WayfarerPanel::add_quest() {
    return boundary([&]() -> Result<void> {
        if (!current() || uncertain())
            return conflict("Load a catalog or reconcile the pending write first.");
        auto& quests = catalog_.at("quests");
        const auto& items = catalog_.at("items");
        if (quests.size() >= 16)
            return conflict("A catalog holds up to 16 quests.");
        if (npcs_.size() < 2 || items.empty())
            return conflict("A quest needs two named scene entities and a reward item.");
        const auto id = generate_stable_id();
        if (!id)
            return id.error();
        quests.push_back({{"id", id.value().to_string()},
                          {"name", "New quest"},
                          {"giver", npcs_.at(0).at("id")},
                          {"target", npcs_.at(1).at("id")},
                          {"count", 1},
                          {"reward_item", items.at(0).at("id")},
                          {"reward_count", 1}});
        return {};
    });
}
} // namespace shark::editor

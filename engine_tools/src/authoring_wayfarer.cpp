#include "authoring_wayfarer.hpp"

#include "shark/wayfarer/catalog.hpp"
#include "source_json.hpp"

#include <limits>
#include <utility>
#include <vector>

namespace shark::tools {
namespace {
using Json = nlohmann::json;
namespace game = shark::wayfarer;
constexpr auto format = "shark.wayfarer";

[[noreturn]] void invalid(std::string path, std::string message) {
    throw Error{ErrorCode::invalid_configuration,
                std::move(message),
                {.operation = "wayfarer.decode", .path = std::move(path)}};
}

void fields(const Json& value, const std::string& path,
            std::initializer_list<const char*> required) {
    if (!value.is_object())
        invalid(path, "Expected an object");
    for (const auto key : required) {
        if (!value.contains(key))
            invalid(path + "/" + key, "Missing field");
    }
    if (value.size() != required.size())
        invalid(path, "Unknown field in Wayfarer source");
}

const std::string& text(const Json& row, const char* key, const std::string& path) {
    const auto& value = row.at(key);
    if (!value.is_string())
        invalid(path + "/" + key, "Expected a string");
    return value.get_ref<const std::string&>();
}

template <class Id> Id identity(const Json& row, const char* key, const std::string& path) {
    auto value = StableId::parse(text(row, key, path));
    if (!value)
        invalid(path + "/" + key, value.error().message);
    return Id{value.value()};
}

std::uint32_t number(const Json& row, const char* key, const std::string& path) {
    const auto& value = row.at(key);
    if (!value.is_number_unsigned() ||
        value.get<std::uint64_t>() > std::numeric_limits<std::uint32_t>::max())
        invalid(path + "/" + key, "Expected an unsigned 32-bit integer");
    return value.get<std::uint32_t>();
}

game::Slot slot(const Json& item, const std::string& path) {
    const auto& name = text(item, "slot", path);
    if (name == "none")
        return game::Slot::none;
    if (name == "weapon")
        return game::Slot::weapon;
    if (name == "armor")
        return game::Slot::armor;
    invalid(path + "/slot", "Expected none, weapon or armor");
}

Result<game::Catalog> decode(const Json& value, const SceneDocument& scene) {
    try {
        fields(value, "",
               {"format", "schema_version", "project_id", "scene_id", "items", "quests"});
        if (value.at("format") != format)
            invalid("/format", "Expected shark.wayfarer");
        if (number(value, "schema_version", "") != 1)
            invalid("/schema_version", "Unsupported Wayfarer schema");
        if (identity<ProjectId>(value, "project_id", "") != scene.project)
            invalid("/project_id", "Catalog belongs to another project");
        if (identity<SceneId>(value, "scene_id", "") != scene.scene)
            invalid("/scene_id", "Open the scene that owns this catalog");
        const auto& items = value.at("items");
        const auto& quests = value.at("quests");
        if (!items.is_array() || items.size() > game::maximum_items)
            invalid("/items", "Expected up to 32 items");
        if (!quests.is_array() || quests.size() > game::maximum_quests)
            invalid("/quests", "Expected up to 16 quests");
        game::Catalog result;
        for (const auto& item : items) {
            const auto path = "/items/" + std::to_string(result.items.size());
            fields(item, path, {"id", "name", "stack_limit", "slot", "power"});
            result.items.push_back(
                {identity<game::ItemId>(item, "id", path), Name{text(item, "name", path)},
                 number(item, "stack_limit", path), slot(item, path), number(item, "power", path)});
        }
        for (const auto& quest : quests) {
            const auto path = "/quests/" + std::to_string(result.quests.size());
            fields(quest, path,
                   {"id", "name", "giver", "target", "count", "reward_item", "reward_count"});
            result.quests.push_back(
                {identity<game::QuestId>(quest, "id", path), Name{text(quest, "name", path)},
                 identity<AuthoredEntityId>(quest, "giver", path),
                 identity<AuthoredEntityId>(quest, "target", path), number(quest, "count", path),
                 identity<game::ItemId>(quest, "reward_item", path),
                 number(quest, "reward_count", path)});
        }
        return result;
    } catch (Error& error) {
        return std::move(error);
    }
}

Error too_many_npcs() {
    return {ErrorCode::invalid_configuration,
            "Wayfarer supports scenes of up to 1024 entities",
            {.operation = "wayfarer.npcs", .path = "/entities"}};
}

Json record(Json properties) {
    Json required = Json::array();
    for (auto it = properties.begin(); it != properties.end(); ++it)
        required.push_back(it.key());
    return {{"type", "object"},
            {"properties", std::move(properties)},
            {"required", std::move(required)},
            {"additionalProperties", false}};
}
} // namespace

Json AuthoringWayfarer::schema(const Json& id) {
    const Json name{
        {"type", "string"}, {"minLength", 1}, {"maximum_utf8_bytes", game::maximum_name_bytes}};
    const Json stack{{"type", "integer"}, {"minimum", 1}, {"maximum", game::maximum_stack}};
    const auto item = record(
        {{"id", id},
         {"name", name},
         {"stack_limit", stack},
         {"slot", {{"enum", {"none", "weapon", "armor"}}}},
         {"power", {{"type", "integer"}, {"minimum", 0}, {"maximum", game::maximum_power}}}});
    const auto quest = record(
        {{"id", id},
         {"name", name},
         {"giver", id},
         {"target", id},
         {"count", {{"type", "integer"}, {"minimum", 1}, {"maximum", game::maximum_defeats}}},
         {"reward_item", id},
         {"reward_count", stack}});
    auto schema = record(
        {{"format", {{"const", format}}},
         {"schema_version", {{"const", 1}}},
         {"project_id", id},
         {"scene_id", id},
         {"items", {{"type", "array"}, {"items", item}, {"maxItems", game::maximum_items}}},
         {"quests", {{"type", "array"}, {"items", quest}, {"maxItems", game::maximum_quests}}}});
    schema["description"] =
        "Use the open project and scene IDs and unique definition IDs. Gear stacks to "
        "one. Other items have zero power. Choose distinct NPC IDs from "
        "wayfarer.read and a reward that fits one item stack.";
    return schema;
}

Result<Json> AuthoringWayfarer::read(ProjectFiles& files, const SceneDocument& scene) {
    if (scene.entities.size() > maximum_npcs)
        return too_many_npcs();
    auto observed = files.read_wayfarer();
    if (!observed)
        return observed.error();
    Json catalog{{"format", format},
                 {"schema_version", 1},
                 {"project_id", scene.project.value().to_string()},
                 {"scene_id", scene.scene.value().to_string()},
                 {"items", Json::array()},
                 {"quests", Json::array()}};
    Json token = nullptr;
    if (observed.value()) {
        auto parsed =
            detail::parse_source_json(files.revision_bytes(*observed.value()), maximum_bytes, 1024);
        if (!parsed)
            return parsed.error();
        catalog = std::move(parsed).value();
        const auto decoded = decode(catalog, scene);
        if (!decoded)
            return decoded.error();
        // An NPC may have been removed. Allow inspection and repair, but require
        // all references to resolve again before publishing a replacement.
        if (auto result = game::validate_definitions(decoded.value()); !result)
            return result.error();
        auto fresh = generate_stable_id();
        if (!fresh)
            return fresh.error();
        token = fresh.value().to_string();
    }
    Json npcs = Json::array();
    for (const auto& entity : scene.entities)
        npcs.push_back({{"id", entity.id.value().to_string()}, {"name", entity.name.value}});
    token_ = token.is_null() ? std::string{} : token.get<std::string>();
    revision_ = std::move(observed).value();
    return Json{{"catalog", std::move(catalog)},
                {"revision", std::move(token)},
                {"npcs", std::move(npcs)},
                {"path", filename}};
}

Result<void> AuthoringWayfarer::validate(const Json& value, const SceneDocument& scene) {
    const auto catalog = decode(value, scene);
    if (!catalog)
        return catalog.error();
    if (scene.entities.size() > maximum_npcs)
        return too_many_npcs();
    std::vector<AuthoredEntityId> npcs;
    npcs.reserve(scene.entities.size());
    for (const auto& entity : scene.entities)
        npcs.push_back(entity.id);
    return game::validate(catalog.value(), npcs);
}

Result<FileCommit> AuthoringWayfarer::write(ProjectFiles& files, const Json& value,
                                            std::optional<std::string> expected) {
    if (expected && (!revision_ || *expected != token_))
        return Error{ErrorCode::conflict,
                     "Read the current Wayfarer catalog before replacing it",
                     {.operation = "wayfarer.write", .path = "/params/expected_revision"}};
    auto fresh = generate_stable_id();
    if (!fresh)
        return fresh.error();
    auto token = fresh.value().to_string();
    auto saved = files.write_wayfarer(value.dump(2) + "\n", expected ? revision_ : std::nullopt);
    if (!saved)
        return saved.error();
    token_ = std::move(token);
    revision_ = saved.value().revision;
    return saved;
}

} // namespace shark::tools

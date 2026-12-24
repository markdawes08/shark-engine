#include "character_presentation.hpp"

#include "asset_cache_format.hpp"

#include <algorithm>
#include <cmath>
#include <set>

namespace shark::tools {
namespace {
using Json = nlohmann::json;

struct Failure {
    Error error;
};
void require(bool valid, const char* message) {
    if (!valid)
        throw Failure{
            {ErrorCode::invalid_configuration, message, {"asset.character.presentation"}}};
}
template <class T> T take(Result<T> value) {
    if (!value)
        throw Failure{std::move(value).error()};
    return std::move(value).value();
}
void take(Result<void> value) {
    if (!value)
        throw Failure{std::move(value).error()};
}
template <class T, class F> Result<T> checked(F&& fn) {
    try {
        return fn();
    } catch (Failure& error) {
        return std::move(error.error);
    } catch (...) {
        return Error{ErrorCode::execution_failed,
                     "Cannot prepare character presentation",
                     {"asset.character.presentation"}};
    }
}

struct Profile {
    std::optional<CharacterPlayback> playback;
    CharacterDetail detail{CharacterDetail::full};
    Transform placement{};
    CharacterTint body{character_neutral_tint};
    std::vector<CharacterSocket> sockets;
    std::vector<CharacterEquipment> items;
};

void fields(const Json& object, std::initializer_list<std::string_view> keys) {
    require(object.is_object(), "Expected a character settings object");
    for (const auto& [key, value] : object.items()) {
        static_cast<void>(value);
        require(std::find(keys.begin(), keys.end(), key) != keys.end(), "Unknown character field");
    }
}
double number(const Json& value, double low, double high) {
    require(value.is_number(), "Expected numeric character field");
    const auto x = value.get<double>();
    require(std::isfinite(x) && x >= low && x <= high, "Character field outside supported range");
    return x;
}
std::uint32_t index(const Json& value, std::uint32_t limit) {
    require(value.is_number_integer(), "Expected integer character index");
    return static_cast<std::uint32_t>(number(value, 0, limit));
}
CharacterTint tint(const Json& object) {
    auto result = character_neutral_tint;
    if (object.contains("tint")) {
        const auto& rgba = object.at("tint");
        require(rgba.is_array() && rgba.size() == 4, "Tint requires four RGBA channels");
        for (std::size_t k = 0; k < 4; ++k)
            result[k] = static_cast<float>(number(rgba[k], 0, 1));
    }
    return result;
}
Transform placement(const Json& object) {
    Transform result;
    if (object.contains("position")) {
        const auto& xyz = object.at("position");
        require(xyz.is_array() && xyz.size() == 3, "Position requires three coordinates");
        result.translation = {number(xyz[0], -8192, 8192), number(xyz[1], -8192, 8192),
                              number(xyz[2], -8192, 8192)};
    }
    if (object.contains("scale"))
        result.scale = math::Vec3{number(object.at("scale"), 0.001, 100)};
    return result;
}
Profile parse(const Json& value) {
    fields(value, {"clip", "seconds", "loop", "lod", "tint", "position", "scale", "attachments"});
    Profile result;
    if (value.contains("clip")) {
        require(!value.contains("loop") || value.at("loop").is_boolean(), "Loop must be boolean");
        result.playback =
            CharacterPlayback{index(value.at("clip"), character_maximum_clips - 1),
                              value.contains("seconds") ? number(value.at("seconds"), 0, 3600) : 0,
                              value.value("loop", false) ? CharacterPlaybackMode::loop
                                                         : CharacterPlaybackMode::clamp};
    } else {
        require(!value.contains("seconds") && !value.contains("loop"),
                "Clip time or looping requires a clip");
    }
    result.body = tint(value);
    result.placement = placement(value);
    if (value.contains("lod")) {
        const auto& level = value.at("lod");
        require(level == "full" || level == "standard" || level == "reduced",
                "Unknown character LOD policy");
        if (level != "full")
            result.detail =
                level == "standard" ? CharacterDetail::standard : CharacterDetail::reduced;
    }
    if (value.contains("attachments")) {
        const auto& items = value.at("attachments");
        require(items.is_array() && items.size() <= 8, "Expected at most eight rigid attachments");
        std::set<std::uint32_t> ids;
        for (const auto& item : items) {
            fields(item, {"socket", "joint", "mesh", "position", "scale", "tint"});
            require(item.contains("socket") && item.contains("joint") && item.contains("mesh"),
                    "An attachment requires socket, joint and mesh");
            const auto socket = index(item.at("socket"), 65535);
            require(socket && ids.insert(socket).second, "Expected unique positive socket IDs");
            const auto& mesh = item.at("mesh");
            require(mesh == "cube" || mesh == "plane", "Unknown rigid attachment mesh");
            result.sockets.push_back(
                {socket, index(item.at("joint"), UINT32_MAX), placement(item)});
            result.items.push_back(
                {socket,
                 mesh == "cube" ? builtin_cube_asset_id() : builtin_plane_asset_id(),
                 0,
                 {},
                 tint(item)});
        }
    }
    return result;
}

// Split each triangle at its centroid without changing the original split
// corners. Never drop joint contributions to make the new vertex fit.
void refine(PreparedPrimitive& mesh, CharacterPrimitive& skin) {
    const auto indices = std::move(mesh.indices);
    mesh.indices.clear();
    mesh.indices.reserve(indices.size() * 3);
    for (std::size_t i = 0; i < indices.size(); i += 3) {
        const auto a = indices[i], b = indices[i + 1], c = indices[i + 2];
        require(a != b && b != c && a != c, "Fan refinement requires distinct triangle corners");
        auto center = mesh.vertices[a];
        auto average = [&](auto member) {
            auto& output = center.*member;
            for (std::size_t k = 0; k < output.size(); ++k)
                output[k] = static_cast<float>((static_cast<double>((mesh.vertices[a].*member)[k]) +
                                                (mesh.vertices[b].*member)[k] +
                                                (mesh.vertices[c].*member)[k]) /
                                               3.0);
        };
        average(&PreparedVertex::position);
        average(&PreparedVertex::color);
        average(&PreparedVertex::texcoord0);
        average(&PreparedVertex::texcoord1);
        const auto m = static_cast<std::uint32_t>(mesh.vertices.size());
        mesh.vertices.push_back(center);
        mesh.indices.insert(mesh.indices.end(), {a, b, m, b, c, m, c, a, m});
        if (skin.influences.empty())
            continue;
        CharacterInfluence blended{};
        std::size_t count = 0;
        for (auto corner : {a, b, c}) {
            const auto& influence = skin.influences[corner];
            for (std::size_t k = 0; k < 4; ++k) {
                if (influence.weights[k] == 0.0F)
                    continue;
                std::size_t slot = 0;
                while (slot < count && blended.joints[slot] != influence.joints[k])
                    ++slot;
                require(slot < 4, "Fan centroid would require more than four joints");
                if (slot == count)
                    blended.joints[count++] = influence.joints[k];
                blended.weights[slot] += influence.weights[k] / 3.0F;
            }
        }
        skin.influences.push_back(blended);
    }
}
} // namespace

namespace detail {
Json presentation_schema() {
    const auto range = [](const char* type, double low, double high) {
        return Json{{"type", type}, {"minimum", low}, {"maximum", high}};
    };
    const auto array = [&](unsigned size, double low, double high) {
        return Json{{"type", "array"},
                    {"minItems", size},
                    {"maxItems", size},
                    {"items", range("number", low, high)}};
    };
    Json common{{"position", array(3, -8192, 8192)},
                {"scale", range("number", 0.001, 100)},
                {"tint", array(4, 0, 1)}};
    auto attachment = common;
    attachment["socket"] = range("integer", 1, 65535);
    attachment["joint"] = range("integer", 0, UINT32_MAX);
    attachment["joint"]["description"] = "Original glTF joint node index";
    attachment["mesh"] = {{"enum", {"cube", "plane"}}};
    common["clip"] = range("integer", 0, character_maximum_clips - 1);
    common["seconds"] = range("number", 0, 3600);
    common["loop"] = {{"type", "boolean"}};
    common["lod"] = {{"enum", {"full", "standard", "reduced"}}};
    common["attachments"] = {{"type", "array"},
                             {"maxItems", 8},
                             {"items",
                              {{"type", "object"},
                               {"properties", attachment},
                               {"required", {"socket", "joint", "mesh"}},
                               {"additionalProperties", false}}}};
    return {{"type", "object"},
            {"additionalProperties", false},
            {"properties", common},
            {"dependentRequired", {{"seconds", {"clip"}}, {"loop", {"clip"}}}}};
}
Result<void> validate_presentation(const Json& value) {
    return checked<void>([&]() -> Result<void> {
        static_cast<void>(parse(value));
        return {};
    });
}
} // namespace detail

Result<CharacterAsset> refine_character_mesh(const CharacterAsset& source) {
    return checked<CharacterAsset>([&] {
        take(validate_character_asset(source));
        std::size_t triangles = 0;
        for (const auto& mesh : source.geometry.meshes)
            for (const auto& primitive : mesh.primitives)
                triangles += primitive.indices.size() / 3;
        // Even without skinning, vertices and indices alone must fit the encoded cap.
        require(triangles <= character_maximum_payload_bytes / (18 * 4 + 9 * 4),
                "Refined character exceeds geometry budget");
        auto detailed = source;
        for (std::size_t m = 0; m < detailed.meshes.size(); ++m)
            for (std::size_t p = 0; p < detailed.meshes[m].primitives.size(); ++p)
                refine(detailed.geometry.meshes[m].primitives[p], detailed.meshes[m].primitives[p]);
        return take(decode_character_asset(take(encode_character_asset(detailed))));
    });
}

Result<CharacterPresentation> prepare_character_presentation(const CharacterAsset& source,
                                                             std::string_view settings_json) {
    return checked<CharacterPresentation>([&] {
        const auto settings = Json::parse(take(detail::canonical_import_object(settings_json)));
        const auto profile =
            settings.contains("presentation") ? parse(settings.at("presentation")) : Profile{};
        auto rig = take(CharacterAnimation::create(source));
        std::shared_ptr<const CharacterAnimation> coarse;
        if (profile.detail != CharacterDetail::full) {
            coarse = rig;
            rig = take(CharacterAnimation::create(take(refine_character_mesh(source))));
        }
        auto animator = take(CharacterAnimator::create(rig));
        if (profile.playback)
            take(animator.play(*profile.playback));
        auto appearance = take(CharacterAppearance::create(rig, profile.sockets));
        const auto assets = take(PreparedAssets::create());
        take(appearance.replace(animator, *assets, profile.items, profile.body,
                                appearance.revision()));
        return CharacterPresentation{std::move(rig),
                                     std::move(coarse),
                                     std::move(appearance),
                                     profile.playback,
                                     take(transform_matrix(profile.placement)),
                                     profile.detail};
    });
}
} // namespace shark::tools

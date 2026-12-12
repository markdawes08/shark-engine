#include "shark/character_asset.hpp"

#include "prepared_codec.hpp"

#include <bitset>

namespace shark {
namespace {
using namespace prepared_detail;
constexpr std::string_view magic = "SHKCHAR1";
constexpr auto absent = std::numeric_limits<std::uint32_t>::max();

void name_charge(Reader& budget, const std::string& name) {
    require(name.size() <= character_maximum_name_bytes && detail::valid_utf8(name, true),
            "Invalid character asset name");
    budget.charge(name.size() + 1);
}

// All nodes are in parent-first order. A bit per explicit skeleton root
// propagates with its descendants, avoiding a hierarchy walk for every joint.
struct Hierarchy {
    math::Mat4 world{1.0};
    std::size_t root{};
    std::bitset<character_maximum_skins> skeletons;
};

void validate_rig(const CharacterAsset& asset, Reader& budget) {
    require(!asset.nodes.empty() && asset.nodes.size() <= character_maximum_nodes &&
                !asset.skins.empty() && asset.skins.size() <= character_maximum_skins &&
                asset.meshes.size() == asset.geometry.meshes.size(),
            "Invalid character node, skin or mesh inventory");
    budget.charge(asset.nodes.size(), sizeof(CharacterNode));
    budget.charge(asset.skins.size(), sizeof(CharacterSkin));
    budget.charge(asset.meshes.size(), sizeof(CharacterMesh));
    std::vector<Hierarchy> hierarchy(asset.nodes.size());
    std::bitset<character_maximum_nodes> sources;
    for (std::size_t i = 0; i < asset.skins.size(); ++i) {
        const auto& skin = asset.skins[i];
        name_charge(budget, skin.name);
        require(skin.source_skin < sources.size() && !sources.test(skin.source_skin),
                "Invalid or duplicate character skin source index");
        sources.set(skin.source_skin);
        require(!skin.joints.empty() && skin.joints.size() <= character_maximum_joints &&
                    skin.inverse_bind_matrices.size() == skin.joints.size(),
                "Invalid character joint or inverse-bind inventory");
        budget.charge(skin.joints.size(), sizeof(std::uint32_t) + sizeof(math::Mat4));
        if (skin.skeleton) {
            require(*skin.skeleton < hierarchy.size(), "Character skeleton node is missing");
            hierarchy[*skin.skeleton].skeletons.set(i);
        }
    }
    sources.reset();
    std::bitset<character_maximum_skins> used_skins;
    // Validate shared geometry once against the smallest bound palette. Zero
    // denotes a rigid mesh and cannot be mixed with skinned instances.
    std::vector<std::optional<std::size_t>> palettes(asset.meshes.size());
    for (std::size_t i = 0; i < asset.nodes.size(); ++i) {
        const auto& node = asset.nodes[i];
        name_charge(budget, node.name);
        require(node.source_node < sources.size() && !sources.test(node.source_node),
                "Invalid or duplicate character node source index");
        sources.set(node.source_node);
        auto& current = hierarchy[i];
        current.root = i;
        current.world = take(transform_matrix(node.local));
        if (node.parent) {
            require(*node.parent < i, "Character parent must precede its child");
            const auto& parent = hierarchy[*node.parent];
            current.world = parent.world * current.world;
            current.root = parent.root;
            current.skeletons |= parent.skeletons;
        }
        take(inverse_transform_matrix(current.world));
        require(!node.skin || (node.mesh && *node.skin < asset.skins.size()),
                "Character skin binding requires a mesh and an existing skin");
        if (node.mesh) {
            require(*node.mesh < palettes.size(), "Character mesh binding is out of range");
            auto& bound = palettes[*node.mesh];
            const auto count = node.skin ? asset.skins[*node.skin].joints.size() : 0;
            if (node.skin)
                used_skins.set(*node.skin);
            require(!bound || (*bound == 0) == (count == 0),
                    "A character mesh cannot mix rigid and skinned instances");
            bound = std::min(bound.value_or(count), count);
        }
    }
    require(used_skins.count() == asset.skins.size(), "Unreferenced character skin");
    for (std::size_t i = 0; i < asset.skins.size(); ++i) {
        const auto& skin = asset.skins[i];
        std::bitset<character_maximum_nodes> joints;
        for (std::size_t j = 0; j < skin.joints.size(); ++j) {
            const auto joint = skin.joints[j];
            require(joint < hierarchy.size() && !joints.test(joint),
                    "Invalid or duplicate character joint");
            joints.set(joint);
            require(hierarchy[joint].root == hierarchy[skin.joints.front()].root &&
                        (!skin.skeleton || hierarchy[joint].skeletons.test(i)),
                    "Character joints must descend from a common skeleton root");
            take(inverse_transform_matrix(skin.inverse_bind_matrices[j]));
        }
    }
    for (std::size_t i = 0; i < asset.meshes.size(); ++i) {
        const auto& primitives = asset.meshes[i].primitives;
        const auto& geometry = asset.geometry.meshes[i].primitives;
        require(palettes[i] && primitives.size() == geometry.size(),
                "Unreferenced character mesh or mismatched primitive count");
        budget.charge(primitives.size(), sizeof(CharacterPrimitive));
        const auto palette = *palettes[i];
        for (std::size_t j = 0; j < primitives.size(); ++j) {
            const auto& influences = primitives[j].influences;
            require(influences.size() == (palette ? geometry[j].vertices.size() : 0),
                    "Character influences disagree with the final vertex count");
            budget.charge(influences.size(), sizeof(CharacterInfluence));
            for (const auto& value : influences) {
                double sum{};
                for (std::size_t k = 0; k < value.weights.size(); ++k) {
                    const auto weight = value.weights[k];
                    require(value.joints[k] < palette && weight >= 0 && weight <= 1,
                            "Invalid character joint index or weight");
                    if (weight > 0)
                        for (std::size_t prior = 0; prior < k; ++prior)
                            require(value.weights[prior] == 0 ||
                                        value.joints[k] != value.joints[prior],
                                    "Duplicate positive character joint influence");
                    sum += weight;
                }
                require(std::abs(sum - 1.0) <= 1e-5, "Character weights must sum to one");
            }
        }
    }
}

void validate_track(const CharacterTrack& track) {
    require(track.interpolation == CharacterInterpolation::step ||
                track.interpolation == CharacterInterpolation::linear,
            "Unsupported character track interpolation");
    const CharacterKey* previous = nullptr;
    for (const auto& key : track.keys) {
        require(key.time >= 0 && key.time <= character_maximum_duration_seconds &&
                    (!previous || key.time > previous->time),
                "Character key times must be bounded and strictly increasing");
        const auto& value = key.value;
        for (const auto component : value)
            require(std::isfinite(component), "Character keys must be finite");
        if (track.path == CharacterPath::rotation) {
            double squared{};
            for (const auto component : value)
                squared += static_cast<double>(component) * component;
            require(std::abs(std::sqrt(squared) - 1.0) <= 1e-4,
                    "Character rotation key must be a unit quaternion");
        } else {
            require(value[3] == 0, "Character translation and scale keys require zero padding");
            if (track.path == CharacterPath::scale) {
                for (std::size_t axis = 0; axis < 3; ++axis) {
                    require(std::abs(value[axis]) >= transform_minimum_scale,
                            "Character scale key is below the minimum magnitude");
                    if (previous && track.interpolation == CharacterInterpolation::linear)
                        require(std::signbit(previous->value[axis]) == std::signbit(value[axis]),
                                "Linear character scale track crosses zero");
                }
            }
        }
        previous = &key;
    }
}

void validate(const CharacterAsset& asset) {
    require(asset.geometry.asset != builtin_cube_asset_id() &&
                asset.geometry.asset != builtin_plane_asset_id(),
            "Character asset cannot replace engine built-ins");
    Reader budget{{}, character_maximum_decoded_bytes};
    budget.charge(sizeof(CharacterAsset) - sizeof(PreparedMeshAsset));
    budget.charge(take(validated_mesh_bytes(asset.geometry)));
    validate_rig(asset, budget);
    require(asset.clips.size() <= character_maximum_clips, "Too many character clips");
    budget.charge(asset.clips.size(), sizeof(CharacterClip));
    std::bitset<character_maximum_nodes> sources;
    std::size_t tracks{};
    std::size_t keys{};
    for (const auto& clip : asset.clips) {
        name_charge(budget, clip.name);
        require(clip.source_animation < sources.size() && !sources.test(clip.source_animation),
                "Invalid or duplicate character clip source index");
        sources.set(clip.source_animation);
        require(!clip.tracks.empty() && clip.tracks.size() <= character_maximum_tracks - tracks,
                "Invalid character track count");
        budget.charge(clip.tracks.size(), sizeof(CharacterTrack));
        tracks += clip.tracks.size();
        std::bitset<character_maximum_nodes * 3> channels;
        for (const auto& track : clip.tracks) {
            const auto path = static_cast<std::size_t>(track.path);
            require(track.node < asset.nodes.size() && path < 3,
                    "Invalid character track target or path");
            const auto channel = 3U * track.node + path;
            require(!channels.test(channel), "Duplicate character track target and path");
            channels.set(channel);
            require(!track.keys.empty() && track.keys.size() <= character_maximum_keys - keys,
                    "Invalid character key count");
            budget.charge(track.keys.size(), sizeof(CharacterKey));
            keys += track.keys.size();
            validate_track(track);
        }
    }
}

void write_transform(Writer& writer, const Transform& local) {
    const auto t = take(canonicalize_transform(local));
    for (const auto value :
         {t.translation.x, t.translation.y, t.translation.z, t.rotation.x, t.rotation.y,
          t.rotation.z, t.rotation.w, t.scale.x, t.scale.y, t.scale.z})
        writer.f64(value);
}
Transform read_transform(Reader& reader) {
    Transform value;
    for (int i = 0; i < 3; ++i)
        value.translation[i] = reader.f64();
    const auto x = reader.f64();
    const auto y = reader.f64();
    const auto z = reader.f64();
    value.rotation = math::Quat{reader.f64(), x, y, z};
    for (int i = 0; i < 3; ++i)
        value.scale[i] = reader.f64();
    return take(canonicalize_transform(value));
}
std::optional<std::uint32_t> reference(Reader& reader) {
    const auto value = reader.u32();
    if (value == absent)
        return {};
    return value;
}

} // namespace

Result<void> validate_character_asset(const CharacterAsset& asset) {
    return boundary<void>("character.validate", [&] { validate(asset); });
}

Result<std::vector<std::byte>> encode_character_asset(const CharacterAsset& asset) {
    return boundary<std::vector<std::byte>>("character.encode", [&] {
        validate(asset);
        Writer writer{character_maximum_payload_bytes - envelope_bytes};
        const auto count = [&](std::size_t size) {
            // All counts have already passed their stricter inventory bounds.
            writer.u32(static_cast<std::uint32_t>(size));
        };
        const auto geometry = take(encode_prepared_mesh(asset.geometry));
        count(geometry.size());
        writer.raw(geometry);
        count(asset.nodes.size());
        for (const auto& node : asset.nodes) {
            writer.u32(node.source_node);
            writer.text(node.name, character_maximum_name_bytes);
            writer.u32(node.parent.value_or(absent));
            writer.u32(node.mesh.value_or(absent));
            writer.u32(node.skin.value_or(absent));
            write_transform(writer, node.local);
        }
        count(asset.skins.size());
        for (const auto& skin : asset.skins) {
            writer.u32(skin.source_skin);
            writer.text(skin.name, character_maximum_name_bytes);
            writer.u32(skin.skeleton.value_or(absent));
            count(skin.joints.size());
            for (std::size_t i = 0; i < skin.joints.size(); ++i) {
                writer.u32(skin.joints[i]);
                for (int column = 0; column < 4; ++column)
                    for (int row = 0; row < 4; ++row)
                        writer.f64(skin.inverse_bind_matrices[i][column][row]);
            }
        }
        count(asset.meshes.size());
        for (const auto& mesh : asset.meshes) {
            count(mesh.primitives.size());
            for (const auto& primitive : mesh.primitives) {
                count(primitive.influences.size());
                for (const auto& vertex : primitive.influences) {
                    for (const auto joint : vertex.joints)
                        writer.integer(joint, 2);
                    for (const auto weight : vertex.weights)
                        writer.f32(weight);
                }
            }
        }
        count(asset.clips.size());
        for (const auto& clip : asset.clips) {
            writer.u32(clip.source_animation);
            writer.text(clip.name, character_maximum_name_bytes);
            count(clip.tracks.size());
            for (const auto& track : clip.tracks) {
                writer.u32(track.node);
                writer.u8(static_cast<std::uint8_t>(track.path));
                writer.u8(static_cast<std::uint8_t>(track.interpolation));
                count(track.keys.size());
                for (const auto& key : track.keys) {
                    writer.f32(key.time);
                    for (const auto component : key.value)
                        writer.f32(component);
                }
            }
        }
        return wrap(magic, writer.output, character_maximum_payload_bytes, character_asset_version);
    });
}

Result<CharacterAsset> decode_character_asset(std::span<const std::byte> payload) {
    return boundary<CharacterAsset>("character.decode", [&] {
        Reader reader{
            unwrap(payload, magic, character_maximum_payload_bytes, character_asset_version),
            character_maximum_decoded_bytes};
        reader.charge(sizeof(CharacterAsset) - sizeof(PreparedMeshAsset));
        const auto mesh_bytes = reader.u32();
        auto geometry = take(decode_prepared_mesh(reader.raw(mesh_bytes)));
        reader.charge(take(validated_mesh_bytes(geometry)));
        CharacterAsset result{std::move(geometry), {}, {}, {}, {}};
        const auto nodes = reader.count(character_maximum_nodes, 100, sizeof(CharacterNode));
        result.nodes.reserve(nodes);
        for (std::size_t i = 0; i < nodes; ++i)
            result.nodes.push_back({reader.u32(), reader.text(character_maximum_name_bytes),
                                    reference(reader), reference(reader), reference(reader),
                                    read_transform(reader)});
        const auto skins = reader.count(character_maximum_skins, 148, sizeof(CharacterSkin));
        result.skins.reserve(skins);
        for (std::size_t i = 0; i < skins; ++i) {
            CharacterSkin skin{
                reader.u32(), reader.text(character_maximum_name_bytes), reference(reader), {}, {}};
            const auto joints = reader.count(character_maximum_joints, 132,
                                             sizeof(std::uint32_t) + sizeof(math::Mat4));
            skin.joints.reserve(joints);
            skin.inverse_bind_matrices.reserve(joints);
            for (std::size_t j = 0; j < joints; ++j) {
                skin.joints.push_back(reader.u32());
                math::Mat4 matrix{1.0};
                for (int column = 0; column < 4; ++column)
                    for (int row = 0; row < 4; ++row)
                        matrix[column][row] = reader.f64();
                skin.inverse_bind_matrices.push_back(matrix);
            }
            result.skins.push_back(std::move(skin));
        }
        const auto meshes = reader.count(result.geometry.meshes.size(), 8, sizeof(CharacterMesh));
        require(meshes == result.geometry.meshes.size(), "Character mesh table size mismatch");
        result.meshes.reserve(meshes);
        for (const auto& mesh : result.geometry.meshes) {
            CharacterMesh skinning;
            const auto primitives =
                reader.count(mesh.primitives.size(), 4, sizeof(CharacterPrimitive));
            require(primitives == mesh.primitives.size(),
                    "Character primitive table size mismatch");
            skinning.primitives.reserve(primitives);
            for (const auto& primitive : mesh.primitives) {
                CharacterPrimitive entry;
                const auto count =
                    reader.count(primitive.vertices.size(), 24, sizeof(CharacterInfluence));
                entry.influences.reserve(count);
                for (std::size_t i = 0; i < count; ++i) {
                    CharacterInfluence vertex;
                    for (auto& joint : vertex.joints)
                        joint = static_cast<std::uint16_t>(reader.integer(2));
                    for (auto& weight : vertex.weights)
                        weight = reader.f32();
                    entry.influences.push_back(vertex);
                }
                skinning.primitives.push_back(std::move(entry));
            }
            result.meshes.push_back(std::move(skinning));
        }
        const auto clips = reader.count(character_maximum_clips, 42, sizeof(CharacterClip));
        result.clips.reserve(clips);
        std::size_t tracks{};
        std::size_t keys{};
        for (std::size_t i = 0; i < clips; ++i) {
            CharacterClip clip{reader.u32(), reader.text(character_maximum_name_bytes), {}};
            const auto count =
                reader.count(character_maximum_tracks - tracks, 30, sizeof(CharacterTrack));
            tracks += count;
            clip.tracks.reserve(count);
            for (std::size_t j = 0; j < count; ++j) {
                CharacterTrack track{reader.u32(),
                                     static_cast<CharacterPath>(reader.u8()),
                                     static_cast<CharacterInterpolation>(reader.u8()),
                                     {}};
                const auto total =
                    reader.count(character_maximum_keys - keys, 20, sizeof(CharacterKey));
                keys += total;
                track.keys.reserve(total);
                for (std::size_t k = 0; k < total; ++k) {
                    CharacterKey key;
                    key.time = reader.f32();
                    for (auto& value : key.value)
                        value = reader.f32();
                    track.keys.push_back(key);
                }
                clip.tracks.push_back(std::move(track));
            }
            result.clips.push_back(std::move(clip));
        }
        reader.finish();
        validate(result);
        return result;
    });
}

} // namespace shark

#include "shark/prepared_startup.hpp"

#include "prepared_codec.hpp"

#include <set>

namespace shark {
namespace {
using namespace prepared_detail;
constexpr std::string_view magic = "SHKSTRT1";
constexpr std::string_view scripts_magic = "SHKSCRP1";
constexpr std::uint32_t client_profile = 1;
constexpr std::size_t script_record_minimum = 16 + 4 + script_minimum_source_path_bytes + 4;
static_assert(prepared_scripts_maximum_instances <= ScriptRuntimeConfig{}.max_scripts);

void validate(const PreparedStartup& value) {
    take(validate_name(value.name));
    require(value.target == prepared_startup_target, "Unsupported prepared startup target");
    require(value.meshes.size() <= prepared_assets_maximum_count - 2,
            "Prepared startup exceeds its mesh count bound");
    require(value.scene_file.bytes >= envelope_bytes &&
                value.scene_file.bytes <= prepared_scene_maximum_payload_bytes,
            "Prepared startup scene length is outside bounds");
    for (const auto& shader : {value.vertex_shader, value.pixel_shader})
        require(shader.bytes >= 20 && shader.bytes <= prepared_startup_shader_maximum_bytes &&
                    shader.bytes % 4 == 0,
                "Prepared startup shader length is outside bounds");
    std::size_t remaining = prepared_assets_maximum_bytes - value.scene_file.bytes;
    std::optional<AssetId> previous;
    for (const auto& mesh : value.meshes) {
        require(mesh.asset != builtin_cube_asset_id() && mesh.asset != builtin_plane_asset_id() &&
                    (!previous || *previous < mesh.asset),
                "Prepared startup mesh IDs must be sorted, unique and not reserved");
        require(mesh.file.bytes >= envelope_bytes &&
                    mesh.file.bytes <= prepared_mesh_maximum_payload_bytes &&
                    mesh.file.bytes <= remaining,
                "Prepared startup mesh length exceeds its file or aggregate bound");
        remaining -= mesh.file.bytes;
        previous = mesh.asset;
    }
    if (value.scripts) {
        require(value.scripts->bytes >= envelope_bytes + 92 + script_record_minimum &&
                    value.scripts->bytes <= prepared_scripts_maximum_bytes &&
                    value.scripts->bytes <= remaining,
                "Prepared scripts exceed file or aggregate limits");
        remaining -= value.scripts->bytes;
    }
    if (!value.audio)
        return;
    require(value.audio->size() <= prepared_audio_maximum_clips,
            "Prepared startup exceeds its audio clip count bound");
    previous.reset();
    for (const auto& clip : *value.audio) {
        require(clip.asset != builtin_cube_asset_id() && clip.asset != builtin_plane_asset_id() &&
                    (!previous || *previous < clip.asset) &&
                    std::none_of(value.meshes.begin(), value.meshes.end(),
                                 [&](const auto& mesh) { return mesh.asset == clip.asset; }),
                "Expected sorted unique audio assets distinct from meshes");
        require(clip.file.bytes >= 68 && clip.file.bytes <= prepared_audio_maximum_bytes &&
                    clip.file.bytes % 4 == 0 && clip.file.bytes <= remaining,
                "Prepared audio exceeds file or aggregate limits");
        remaining -= clip.file.bytes;
        previous = clip.asset;
    }
}

void validate_sources(std::span<const PreparedScript> scripts) {
    require(scripts.size() <= prepared_scripts_maximum_instances,
            "Too many prepared script sources");
    std::set<AssetId> ids;
    std::set<std::string> folded;
    std::string_view previous;
    for (const auto& [asset, source] : scripts) {
        require(asset != builtin_cube_asset_id() && asset != builtin_plane_asset_id() &&
                    ids.insert(asset).second,
                "Reserved or duplicate prepared script asset");
        require(source.path.size() <= script_maximum_source_path_bytes && previous < source.path,
                "Expected sorted unique script source paths");
        take(validate_script({source.path, true}));
        auto key = source.path;
        for (auto& c : key)
            if (c >= 'A' && c <= 'Z')
                c = static_cast<char>(c + ('a' - 'A'));
        require(folded.insert(std::move(key)).second, "Aliased prepared script paths");
        previous = source.path;
        require(source.text.size() <= script_runtime_maximum_source_bytes &&
                    !source.text.starts_with('\x1b') &&
                    source.text.find('\0') == std::string::npos && detail::valid_utf8(source.text),
                "Expected bounded UTF-8 Lua text, without bytecode or NUL");
    }
}
void validate_bundle(const PreparedStartup& startup, std::span<const PreparedScript> scripts) {
    validate(startup);
    require(!scripts.empty(), "A prepared script bundle cannot be empty");
    validate_sources(scripts);
    for (const auto& script : scripts) {
        require(std::none_of(startup.meshes.begin(), startup.meshes.end(),
                             [&](const auto& mesh) { return mesh.asset == script.asset; }),
                "Script asset conflicts with a prepared mesh");
        if (startup.audio)
            require(std::none_of(startup.audio->begin(), startup.audio->end(),
                                 [&](const auto& clip) { return clip.asset == script.asset; }),
                    "Script asset conflicts with a prepared audio clip");
    }
}
void write_file(Writer& writer, const PreparedFileIdentity& value) {
    writer.u32(value.bytes);
    writer.raw(value.digest.bytes);
}
PreparedFileIdentity read_file(Reader& reader) {
    PreparedFileIdentity value;
    value.bytes = reader.u32();
    const auto digest = reader.raw(value.digest.bytes.size());
    std::copy(digest.begin(), digest.end(), value.digest.bytes.begin());
    return value;
}
} // namespace

std::string prepared_startup_mesh_path(AssetId asset) {
    return "content/" + asset.value().to_string() + ".sharkmesh";
}

std::string prepared_startup_audio_path(AssetId asset) {
    return "content/audio/" + asset.value().to_string() + ".sharkpcm";
}

Result<std::vector<std::byte>> encode_prepared_startup(const PreparedStartup& value) {
    return boundary<std::vector<std::byte>>("prepared.startup.encode", [&] {
        validate(value);
        Writer writer{prepared_startup_maximum_bytes - envelope_bytes};
        writer.id(value.project);
        writer.id(value.world.value());
        writer.id(value.scene.value());
        writer.id(value.camera.value());
        writer.text(value.name.value, maximum_name_bytes);
        writer.text(value.target, 64);
        write_file(writer, value.scene_file);
        write_file(writer, value.vertex_shader);
        write_file(writer, value.pixel_shader);
        writer.u32(static_cast<std::uint32_t>(value.meshes.size()));
        for (const auto& mesh : value.meshes) {
            writer.id(mesh.asset.value());
            write_file(writer, mesh.file);
        }
        if (value.audio)
            writer.u8(value.scripts ? 1 : 0);
        if (value.scripts)
            write_file(writer, *value.scripts);
        if (value.audio) {
            writer.u32(static_cast<std::uint32_t>(value.audio->size()));
            for (const auto& clip : *value.audio) {
                writer.id(clip.asset.value());
                write_file(writer, clip.file);
                writer.raw(clip.key.bytes);
            }
        }
        const auto version = value.audio ? 3U : value.scripts ? 2U : 1U;
        return wrap(magic, writer.output, prepared_startup_maximum_bytes, version);
    });
}

Result<PreparedStartup> decode_prepared_startup(std::span<const std::byte> payload) {
    return boundary<PreparedStartup>("prepared.startup.decode", [&] {
        Reader header{payload, 0};
        static_cast<void>(header.raw(8));
        const auto version = header.u32();
        require(version >= 1 && version <= 3, "Unsupported startup version (expected 1, 2 or 3)");
        Reader reader{unwrap(payload, magic, prepared_startup_maximum_bytes, version),
                      prepared_startup_maximum_bytes};
        PreparedStartup result{reader.id(),
                               WorldId{reader.id()},
                               SceneId{reader.id()},
                               AuthoredEntityId{reader.id()},
                               Name{reader.text(maximum_name_bytes)},
                               reader.text(64),
                               read_file(reader),
                               read_file(reader),
                               read_file(reader),
                               {}};
        const auto count =
            reader.count(prepared_assets_maximum_count - 2, 52, sizeof(PreparedStartupMesh));
        result.meshes.reserve(count);
        for (std::size_t i = 0; i < count; ++i)
            result.meshes.push_back({AssetId{reader.id()}, read_file(reader)});
        if (version == 2)
            result.scripts = read_file(reader);
        if (version == 3) {
            const auto has_scripts = reader.u8();
            require(has_scripts <= 1, "Invalid startup script presence flag");
            if (has_scripts)
                result.scripts = read_file(reader);
            const auto clips =
                reader.count(prepared_audio_maximum_clips, 84, sizeof(PreparedStartupAudio));
            auto& audio = result.audio.emplace();
            audio.reserve(clips);
            for (std::size_t i = 0; i < clips; ++i) {
                PreparedStartupAudio clip{AssetId{reader.id()}, read_file(reader), {}};
                const auto key = reader.raw(clip.key.bytes.size());
                std::copy(key.begin(), key.end(), clip.key.bytes.begin());
                audio.push_back(clip);
            }
        }
        reader.finish();
        validate(result);
        return result;
    });
}
Result<std::vector<std::byte>> encode_prepared_scripts(const PreparedStartup& startup,
                                                       std::span<const PreparedScript> scripts) {
    return boundary<std::vector<std::byte>>("prepared.scripts.encode", [&] {
        validate_bundle(startup, scripts);
        Writer writer{prepared_scripts_maximum_bytes - envelope_bytes};
        writer.u32(script_api_version);
        writer.u32(client_profile);
        writer.id(startup.project);
        writer.id(startup.world.value());
        writer.id(startup.scene.value());
        writer.raw(startup.scene_file.digest.bytes);
        writer.u32(static_cast<std::uint32_t>(scripts.size()));
        for (const auto& [asset, source] : scripts) {
            writer.id(asset.value());
            writer.text(source.path, script_maximum_source_path_bytes);
            writer.text(source.text, script_runtime_maximum_source_bytes);
        }
        return wrap(scripts_magic, writer.output, prepared_scripts_maximum_bytes);
    });
}

Result<std::vector<PreparedScript>> decode_prepared_scripts(const PreparedStartup& startup,
                                                            std::span<const std::byte> payload) {
    return boundary<std::vector<PreparedScript>>("prepared.scripts.decode", [&] {
        require(startup.scripts && payload.size() <= prepared_scripts_maximum_bytes &&
                    startup.scripts->bytes == payload.size() &&
                    startup.scripts->digest == take(sha256(payload)),
                "Prepared scripts differ from the startup inventory");
        Reader reader{unwrap(payload, scripts_magic, prepared_scripts_maximum_bytes),
                      prepared_scripts_maximum_bytes};
        require(reader.u32() == script_api_version && reader.u32() == client_profile,
                "Expected Lua API v1 and client presentation scripts");
        require(reader.id() == startup.project && reader.id() == startup.world.value() &&
                    reader.id() == startup.scene.value(),
                "Prepared script project, world or scene mismatch");
        const auto digest = reader.raw(startup.scene_file.digest.bytes.size());
        require(std::equal(digest.begin(), digest.end(), startup.scene_file.digest.bytes.begin()),
                "Prepared scripts are for a different scene revision");
        const auto count = reader.count(prepared_scripts_maximum_instances, script_record_minimum,
                                        sizeof(PreparedScript));
        std::vector<PreparedScript> scripts;
        scripts.reserve(count);
        for (std::size_t i = 0; i < count; ++i)
            scripts.push_back({AssetId{reader.id()},
                               {reader.text(script_maximum_source_path_bytes),
                                reader.text(script_runtime_maximum_source_bytes)}});
        reader.finish();
        validate_bundle(startup, scripts);
        return scripts;
    });
}

Result<void> validate_prepared_scripts(const Scene& scene,
                                       std::span<const PreparedScript> scripts) {
    return boundary<void>("prepared.scripts.validate", [&] {
        validate_sources(scripts);
        SceneQueryOptions options;
        options.fields = {false, false, false, false, false, false, true};
        auto page = take(scene.query_entities(options));
        std::size_t instances = 0;
        std::set<std::string> required;
        for (;;) {
            for (const auto& entity : page.entities()) {
                if (!entity.script || !entity.script->enabled)
                    continue;
                require(++instances <= prepared_scripts_maximum_instances,
                        "Too many enabled client script instances");
                required.insert(entity.script->source);
            }
            if (!page.next_cursor())
                break;
            page = take(scene.continue_query(*page.next_cursor()));
        }
        require(required.size() == scripts.size() &&
                    std::equal(required.begin(), required.end(), scripts.begin(),
                               [](const auto& path, const auto& script) {
                                   return path == script.source.path;
                               }),
                "Prepared scripts must match every enabled scene source exactly");
    });
}
} // namespace shark

#include "export_content_stage.hpp"
#include "project_path_overlap.hpp"
#include "shark/prepared_scene.hpp"
#include "shark/prepared_startup.hpp"

#include <algorithm>
#include <array>
#include <fstream>
#include <set>
#include <system_error>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

namespace shark::tools {
namespace {
namespace fs = std::filesystem;
using Json = nlohmann::json;
struct Failure {
    Error error;
};
std::string utf8(const fs::path& path) {
    const auto value = path.u8string();
    return {reinterpret_cast<const char*>(value.data()), value.size()};
}
fs::path native_path(std::string_view value) {
    return fs::path{std::u8string{reinterpret_cast<const char8_t*>(value.data()), value.size()}};
}
[[noreturn]] void fail(const char* message, ErrorCode code = ErrorCode::invalid_argument,
                       const fs::path& path = {}) {
    throw Failure{{code, message, {.operation = "content.export.stage", .path = utf8(path)}}};
}
template <typename T> T take(Result<T> value) {
    if (!value)
        throw Failure{std::move(value).error()};
    return std::move(value).value();
}
template <typename T, typename F> Result<T> boundary(F&& function) {
    try {
        return function();
    } catch (Failure& error) {
        return std::move(error.error);
    } catch (const fs::filesystem_error&) {
        return Error{ErrorCode::io_failure,
                     "Cannot access export staging paths",
                     {.operation = "content.export.stage"}};
    } catch (...) {
        return Error{ErrorCode::execution_failed,
                     "Cannot stage export content",
                     {.operation = "content.export.stage"}};
    }
}
// These are private staging inputs, not a hostile filesystem sandbox. As with
// ProjectFiles, uncooperative topology changes must not race inspection/open.
void no_links(const fs::path& absolute) {
    fs::path current;
    for (const auto& part : absolute) {
        current /= part;
        std::error_code error;
        const auto status = fs::symlink_status(current, error);
        if (error == std::errc::no_such_file_or_directory)
            continue;
        if (error)
            fail("Cannot inspect export path", ErrorCode::io_failure, current);
        if (fs::is_symlink(status))
            fail("Export paths must not contain links", ErrorCode::invalid_path, current);
#ifdef _WIN32
        const auto attributes = GetFileAttributesW(current.c_str());
        if (attributes != INVALID_FILE_ATTRIBUTES &&
            (attributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0)
            fail("Export paths must not contain reparse points", ErrorCode::invalid_path, current);
#endif
    }
}

fs::path existing_regular(const fs::path& input) {
    const auto absolute = fs::absolute(input);
    no_links(absolute);
    if (!fs::is_regular_file(absolute) || fs::hard_link_count(absolute) != 1)
        fail("Export input must be a single-link regular file", ErrorCode::invalid_path, absolute);
    return fs::canonical(absolute);
}

std::vector<std::byte> read_shader(const fs::path& file) {
    const auto checked = existing_regular(file);
    const auto size = fs::file_size(checked);
    if (size < 20 || size > prepared_startup_shader_maximum_bytes || size % 4 != 0)
        fail("Shader exceeds the prepared shader size contract", ErrorCode::invalid_argument, file);
    std::vector<std::byte> result(static_cast<std::size_t>(size));
    std::ifstream stream{checked, std::ios::binary};
    if (!stream.read(reinterpret_cast<char*>(result.data()),
                     static_cast<std::streamsize>(result.size())) ||
        stream.peek() != std::char_traits<char>::eof())
        fail("Cannot read an unchanged complete shader", ErrorCode::io_failure, file);
    constexpr std::array magic{std::byte{0x03}, std::byte{0x02}, std::byte{0x23}, std::byte{0x07}};
    if (!std::equal(magic.begin(), magic.end(), result.begin()))
        fail("Shader is not little-endian SPIR-V", ErrorCode::invalid_argument, file);
    return result;
}

fs::path fresh_output(const fs::path& input, const fs::path& project_root) {
    const auto absolute = fs::absolute(input);
    no_links(absolute);
    if (absolute.filename().empty())
        fail("Export staging output needs a directory name", ErrorCode::invalid_path, absolute);
    static_cast<void>(take(ProjectPath::parse(utf8(absolute.filename()))));
    if (fs::exists(absolute))
        fail("Export staging output already exists", ErrorCode::conflict, absolute);
    const auto parent = fs::canonical(absolute.parent_path());
    if (!fs::is_directory(parent))
        fail("Export staging parent must exist", ErrorCode::invalid_path, parent);
    for (auto ancestor = parent; !ancestor.empty();) {
        if (fs::equivalent(ancestor, project_root))
            fail("Export staging must be outside the source project root",
                 ErrorCode::path_outside_root, absolute);
        const auto next = ancestor.parent_path();
        if (next == ancestor)
            break;
        ancestor = next;
    }
    const auto result = parent / absolute.filename();
    if (!fs::create_directory(result))
        fail("Cannot create fresh export staging directory", ErrorCode::conflict, result);
    return result;
}

PreparedFileIdentity identity(std::span<const std::byte> payload) {
    return {static_cast<std::uint32_t>(payload.size()), take(sha256(payload))};
}

void write_file(const fs::path& root, std::string_view relative, std::span<const std::byte> bytes,
                Json& files) {
    const auto relative_path = take(ProjectPath::parse(relative));
    const auto destination = root / native_path(relative_path.text());
    no_links(destination.parent_path());
    fs::create_directories(destination.parent_path());
    if (fs::exists(destination))
        fail("Export staging file unexpectedly exists", ErrorCode::conflict, destination);
    std::ofstream stream{destination, std::ios::binary};
    stream.write(reinterpret_cast<const char*>(bytes.data()),
                 static_cast<std::streamsize>(bytes.size()));
    stream.close();
    if (!stream)
        fail("Cannot write complete export staging file", ErrorCode::io_failure, destination);
    files[std::string{relative}] = {{"sha256", take(sha256(bytes)).to_hex()},
                                    {"bytes", bytes.size()}};
}

struct ScriptCapture {
    std::vector<PreparedScript> sources;
    std::vector<ScriptExportRevision> revisions;
};

ScriptCapture capture_scripts(const PreparedClientExport& candidate, const ExportProject& project,
                              std::vector<ClientExportSource>& attribution) {
    if (candidate.request().target.side != AssetAudience::client ||
        project.document.project != candidate.project() ||
        project.document.world != candidate.world() ||
        project.document.startup_scene != candidate.scene())
        fail("Wrong script export project or target", ErrorCode::conflict);
    const auto scene = take(decode_prepared_scene(candidate.scene_payload()));
    std::size_t enabled = 0;
    std::set<std::string> paths;
    for (const auto& entity : scene.entities) {
        if (!candidate.request().resolve_audio && (entity.audio_source || entity.audio_listener)) {
            ErrorContext context{.operation = "content.export.stage",
                                 .entity_id = entity.id.value().to_string()};
            if (entity.audio_source)
                context.asset_id = entity.audio_source->clip.value().to_string();
            throw Failure{{ErrorCode::capability_unavailable,
                           "Viewport-only preparation cannot package an audio scene",
                           std::move(context)}};
        }
        if (entity.script && entity.script->enabled) {
            if (++enabled > prepared_scripts_maximum_instances)
                fail("Client export supports at most 16 enabled scripts",
                     ErrorCode::invalid_configuration);
            paths.insert(entity.script->source);
        }
    }
    if (paths.size() > client_export_maximum_sources - attribution.size())
        fail("Script and import closure exceeds the source limit",
             ErrorCode::invalid_configuration);

    ScriptCapture result;
    for (const auto& name : paths) {
        auto path = take(ProjectPath::parse(name));
        auto sidecar = take(asset_sidecar_path(path));
        for (const auto* file : {&path, &sidecar}) {
            if (overlaps(*file, project.path) ||
                std::any_of(project.document.scenes.begin(), project.document.scenes.end(),
                            [&](const auto& entry) { return overlaps(*file, entry.path); }))
                fail("Script input overlaps an owned project or scene path", ErrorCode::conflict,
                     native_path(file->text()));
        }
        auto read = take(project.files.read_asset_metadata(sidecar));
        const auto& meta = read.source.document;
        // Asset metadata has already passed the strict schema reader. Compare
        // its compact JSON to require exactly one integer setting.
        if (meta.project != candidate.project() || meta.kind != "script" ||
            meta.importer != "shark.lua" || meta.audience != AssetAudience::client ||
            !meta.dependencies.empty() ||
            meta.settings_json != Json{{"api_version", script_api_version}}.dump())
            fail("Expected this project's client script, shark.lua API v1 and no dependencies",
                 ErrorCode::invalid_configuration, native_path(sidecar.text()));
        if (std::any_of(attribution.begin(), attribution.end(),
                        [&](const auto& entry) { return entry.asset == meta.asset; }))
            fail("Script asset ID overlaps another export source", ErrorCode::conflict,
                 native_path(sidecar.text()));
        auto source = take(project.files.read_text(path));
        const auto bytes = std::as_bytes(std::span{source.text.data(), source.text.size()});
        attribution.push_back({meta.asset, take(sha256(bytes)), meta.origin, meta.license});
        result.sources.push_back({meta.asset, {name, std::move(source.text)}});
        result.revisions.push_back({std::move(path), std::move(source.revision), std::move(sidecar),
                                    std::move(read.revision)});
    }
    // A script need not be in the explicit catalog. If present, check both
    // directions so changing an ID at a known path cannot bypass the revision.
    if (!result.sources.empty()) {
        std::vector<std::string> names;
        for (const auto& revision : result.revisions)
            names.push_back(folded_path(revision.sidecar));
        std::optional<std::size_t> offset = 0;
        while (offset) {
            const auto page =
                take(project.catalog.query(candidate.request().catalog_revision, *offset));
            for (const auto& record : page.records) {
                const auto name = folded_path(record.sidecar);
                for (std::size_t i = 0; i < names.size(); ++i) {
                    const bool same_asset = record.metadata.asset == result.sources[i].asset;
                    if (!same_asset && name != names[i])
                        continue;
                    const auto& revision = result.revisions[i];
                    if (!same_asset || record.sidecar != revision.sidecar ||
                        !record.source_present || record.metadata_revision != revision.metadata)
                        fail("Script differs from the retained asset catalog", ErrorCode::conflict,
                             native_path(revision.sidecar.text()));
                }
            }
            offset = page.next_offset;
        }
    }
    return result;
}

} // namespace

Result<fs::path> checked_export_file(const fs::path& input) {
    return boundary<fs::path>([&] { return existing_regular(input); });
}
Result<ExportContentStage>
stage_client_export(const PreparedClientExport& candidate, const ExportProject& project,
                    const fs::path& project_root, const fs::path& vertex_shader,
                    const fs::path& pixel_shader, const fs::path& output_path) {
    return boundary<ExportContentStage>([&] {
        std::vector<ClientExportSource> attribution(candidate.sources().begin(),
                                                    candidate.sources().end());
        auto scripts = capture_scripts(candidate, project, attribution);
        const auto vertex_file = existing_regular(vertex_shader);
        const auto pixel_file = existing_regular(pixel_shader);
        auto vertex = read_shader(vertex_file);
        auto pixel = read_shader(pixel_file);
        auto startup = PreparedStartup{candidate.project().value(),
                                       candidate.world(),
                                       candidate.scene(),
                                       candidate.request().camera,
                                       candidate.name(),
                                       std::string{prepared_startup_target},
                                       identity(candidate.scene_payload()),
                                       identity(vertex),
                                       identity(pixel),
                                       {}};
        for (const auto& mesh : candidate.meshes())
            startup.meshes.push_back({mesh.asset, identity(mesh.payload)});
        if (candidate.has_audio()) {
            auto& audio = startup.audio.emplace();
            for (const auto& clip : candidate.audio()) {
                const auto source =
                    std::ranges::find(candidate.sources(), clip.asset, &ClientExportSource::asset);
                if (source == candidate.sources().end())
                    fail("Missing audio attribution", ErrorCode::conflict);
                audio.push_back({clip.asset, identity(clip.payload), source->key});
            }
        }
        std::vector<std::byte> bundle;
        if (!scripts.sources.empty()) {
            bundle = take(encode_prepared_scripts(startup, scripts.sources));
            startup.scripts = identity(bundle);
        }
        const auto startup_bytes = take(encode_prepared_startup(startup));
        const auto output = fresh_output(output_path, project_root);
        Json inventory = Json::object();
        write_file(output, "bin/" + std::string{prepared_startup_filename}, startup_bytes,
                   inventory);
        write_file(output, "bin/" + std::string{prepared_startup_scene_path},
                   candidate.scene_payload(), inventory);
        write_file(output, "bin/" + std::string{prepared_startup_vertex_path}, vertex, inventory);
        write_file(output, "bin/" + std::string{prepared_startup_pixel_path}, pixel, inventory);
        for (const auto& mesh : candidate.meshes())
            write_file(output, "bin/" + prepared_startup_mesh_path(mesh.asset), mesh.payload,
                       inventory);
        for (const auto& clip : candidate.audio())
            write_file(output, "bin/" + prepared_startup_audio_path(clip.asset), clip.payload,
                       inventory);
        if (startup.scripts)
            write_file(output, "bin/" + std::string{prepared_startup_scripts_path}, bundle,
                       inventory);
        std::sort(attribution.begin(), attribution.end(),
                  [](const auto& a, const auto& b) { return a.asset < b.asset; });
        Json sources = Json::array();
        for (const auto& item : attribution)
            sources.push_back({{"asset", item.asset.value().to_string()},
                               {"key", item.key.to_hex()},
                               {"origin", item.origin},
                               {"license", item.license}});
        Json content = {{"format", "shark.client-export-content"},
                        {"schema_version", startup.audio ? 3 : (startup.scripts ? 2 : 1)},
                        {"project", candidate.project().value().to_string()},
                        {"world", candidate.world().value().to_string()},
                        {"scene", candidate.scene().value().to_string()},
                        {"camera", candidate.request().camera.value().to_string()},
                        {"name", candidate.name().value},
                        {"target", candidate.request().target.id},
                        {"dirty", candidate.dirty()},
                        {"files", std::move(inventory)},
                        {"sources", std::move(sources)}};

        return ExportContentStage{std::move(content), vertex_file,
                                  pixel_file,         std::move(vertex),
                                  std::move(pixel),   std::move(scripts.revisions)};
    });
}
Result<void> validate_export_content_stage(const ExportContentStage& stage, ProjectFiles& files) {
    return boundary<void>([&]() -> Result<void> {
        for (const auto& script : stage.scripts) {
            if (take(files.read_asset_metadata(script.sidecar)).revision != script.metadata)
                fail("Script metadata changed during export", ErrorCode::conflict,
                     native_path(script.sidecar.text()));
            if (take(files.read_text(script.source)).revision != script.text)
                fail("Script source changed during export", ErrorCode::conflict,
                     native_path(script.source.text()));
        }
        if (read_shader(stage.vertex_path) != stage.vertex ||
            read_shader(stage.pixel_path) != stage.pixel)
            fail("Shader inputs changed during export", ErrorCode::conflict);
        return {};
    });
}
} // namespace shark::tools

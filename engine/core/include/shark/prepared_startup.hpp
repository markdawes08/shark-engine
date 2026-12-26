#pragma once

#include "shark/audio_clip.hpp"
#include "shark/content_digest.hpp"
#include "shark/prepared_scene.hpp"
#include "shark/script_runtime.hpp"

namespace shark {

inline constexpr std::size_t prepared_startup_maximum_bytes = 64 * 1024;
inline constexpr std::size_t prepared_startup_shader_maximum_bytes = 4 * 1024 * 1024;
inline constexpr std::string_view prepared_startup_target = "windows-x86_64";
inline constexpr std::string_view prepared_startup_filename = "startup.sharkstart";
inline constexpr std::string_view prepared_startup_scene_path = "content/startup.sharkscene";
inline constexpr std::string_view prepared_startup_scripts_path = "content/startup.sharkscripts";
inline constexpr std::size_t prepared_scripts_maximum_bytes = 1024 * 1024;
inline constexpr std::size_t prepared_scripts_maximum_instances = 16;
inline constexpr std::size_t prepared_audio_maximum_clips = 32;
inline constexpr std::size_t prepared_audio_maximum_bytes =
    64 + audio_clip_maximum_samples * sizeof(float);
inline constexpr std::string_view prepared_startup_vertex_path = "assets/scene-vs.spv";
inline constexpr std::string_view prepared_startup_pixel_path = "assets/scene-ps.spv";

struct PreparedFileIdentity {
    std::uint32_t bytes{};
    ContentDigest digest{};
    bool operator==(const PreparedFileIdentity&) const = default;
};
struct PreparedStartupMesh {
    AssetId asset;
    PreparedFileIdentity file;
    bool operator==(const PreparedStartupMesh&) const = default;
};
struct PreparedStartupAudio {
    AssetId asset;
    PreparedFileIdentity file;
    ContentDigest key; // Import cache identity used by the attribution inventory.
    bool operator==(const PreparedStartupAudio&) const = default;
};
struct PreparedAudioClip {
    AssetId asset;
    std::vector<std::byte> payload;
};

// Engine-owned development startup inventory. Project is the source project's
// stable identity, not a runtime authority or a Tools owner. Paths are fixed by
// this format; source paths, history and import settings are never serialized.
struct PreparedStartup {
    StableId project;
    WorldId world;
    SceneId scene;
    AuthoredEntityId camera;
    Name name;
    std::string target{prepared_startup_target};
    PreparedFileIdentity scene_file{};
    PreparedFileIdentity vertex_shader{};
    PreparedFileIdentity pixel_shader{};
    // Strictly ascending asset IDs, excluding the two engine built-ins.
    std::vector<PreparedStartupMesh> meshes{};
    // Absent in v1. A v2 descriptor always binds one client source bundle.
    std::optional<PreparedFileIdentity> scripts{};
    // Present in v3, even if the scene only has listeners. Includes disabled sources.
    std::optional<std::vector<PreparedStartupAudio>> audio{};
    bool operator==(const PreparedStartup&) const = default;
};

// Sorted by logical source path. The package reader never opens those paths.
struct PreparedScript {
    AssetId asset;
    ScriptSourceSnapshot source;
};

// Encode first, then bind the returned bytes to startup.scripts. Decoding requires
// that exact identity. Validate the enabled dependency set against the loaded Scene
// before publishing a generation. These operations never compile or execute Lua.
[[nodiscard]] Result<std::vector<std::byte>>
encode_prepared_scripts(const PreparedStartup& startup, std::span<const PreparedScript> scripts);
[[nodiscard]] Result<std::vector<PreparedScript>>
decode_prepared_scripts(const PreparedStartup& startup, std::span<const std::byte> payload);
[[nodiscard]] Result<void> validate_prepared_scripts(const Scene& scene,
                                                     std::span<const PreparedScript> scripts);

[[nodiscard]] std::string prepared_startup_mesh_path(AssetId asset);
[[nodiscard]] std::string prepared_startup_audio_path(AssetId asset);
[[nodiscard]] Result<std::vector<std::byte>> encode_prepared_startup(const PreparedStartup& value);
[[nodiscard]] Result<PreparedStartup> decode_prepared_startup(std::span<const std::byte> payload);

} // namespace shark

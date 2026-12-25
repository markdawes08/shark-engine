#include "shark/tools/audio_asset.hpp"

#include "asset_cache_format.hpp"
#include "audio_decode.hpp"
#include "prepared_codec.hpp"

#include <nlohmann/json.hpp>

namespace shark::tools {
namespace {
using namespace shark::prepared_detail;
using Json = nlohmann::json;

std::optional<AudioLoop> settings(std::string_view text) {
    const auto object = Json::parse(take(detail::canonical_import_object(text)));
    if (object.empty())
        return {};
    require(object.size() == 1 && object.contains("loop"),
            "Expected only optional audio loop settings");
    const auto& loop = object.at("loop");
    require(loop.is_object() && loop.size() == 2 && loop.contains("begin_frame") &&
                loop.contains("end_frame"),
            "Expected audio loop begin_frame and end_frame");
    const auto frame = [&](const char* field) {
        const auto& value = loop.at(field);
        require(value.is_number_unsigned() &&
                    value.get<std::uint64_t>() <= audio_clip_maximum_samples,
                "Audio loop frames must be bounded unsigned integers");
        return value.get<std::uint32_t>();
    };
    const AudioLoop result{frame("begin_frame"), frame("end_frame")};
    require(result.begin_frame < result.end_frame, "Audio loop must be nonempty");
    return result;
}

std::string normalized(std::optional<AudioLoop> loop) {
    if (!loop)
        return "{}";
    return Json{{"loop", {{"begin_frame", loop->begin_frame}, {"end_frame", loop->end_frame}}}}
        .dump();
}
} // namespace

const AssetImporterInfo& AudioAssetImporter::info() const noexcept {
    static const AssetImporterInfo value{
        "shark.audio", 1, "audio", audio_clip_version,
        R"({"type":"object","additionalProperties":false,"properties":{"loop":{"type":"object","additionalProperties":false,"required":["begin_frame","end_frame"],"properties":{"begin_frame":{"type":"integer","minimum":0,"maximum":479999},"end_frame":{"type":"integer","minimum":1,"maximum":480000}}}}})"};
    return value;
}

Result<std::string> AudioAssetImporter::normalize_settings(std::string_view json) const {
    return boundary<std::string>("asset.audio.settings",
                                 [&] { return normalized(settings(json)); });
}

Result<std::vector<std::byte>> AudioAssetImporter::import(const AssetImportInput& input) {
    return boundary<std::vector<std::byte>>("asset.audio.import", [&] {
        take(detail::validate_target(input.target));
        require(input.kind == info().kind && input.target.side == AssetAudience::client &&
                    input.dependencies.empty() && !input.source.empty() &&
                    input.source.size() <= asset_import_maximum_source_bytes,
                "Expected a single bounded client audio source without dependencies");
        const auto loop = settings(input.settings_json);
        auto clip = take(detail::decode_audio(input.source, input.stop));
        if (input.stop.stop_requested())
            fail("Audio import cancelled", ErrorCode::execution_failed);
        clip.loop = loop;
        return take(prepare_audio_clip(clip));
    });
}

Result<void> AudioAssetImporter::validate_payload(const AssetArtifact& artifact) const {
    return boundary<void>("asset.audio.validate", [&] {
        take(detail::validate_target(artifact.target));
        require(artifact.kind == info().kind && artifact.importer == info().id &&
                    artifact.importer_version == info().version &&
                    artifact.payload_version == info().payload_version &&
                    artifact.audience == AssetAudience::client &&
                    artifact.target.side == AssetAudience::client && artifact.dependencies.empty(),
                "Expected a client audio artifact");
        const auto clip = take(load_audio_clip(artifact.payload));
        require(take(detail::hash_text(normalized(clip.loop))) == artifact.settings_digest,
                "Audio loop differs from cached settings");
    });
}
} // namespace shark::tools

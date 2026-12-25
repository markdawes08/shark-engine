#pragma once

#include "shark/tools/asset_import.hpp"

namespace shark::tools {

// One captured client WAV or Ogg Vorbis stream, without external dependencies.
// Payloads are read by shark::load_audio_clip. No device is involved in import.
class AudioAssetImporter final : public AssetImporter {
  public:
    [[nodiscard]] const AssetImporterInfo& info() const noexcept override;
    [[nodiscard]] Result<std::string> normalize_settings(std::string_view json) const override;
    [[nodiscard]] Result<std::vector<std::byte>> import(const AssetImportInput& input) override;
    [[nodiscard]] Result<void> validate_payload(const AssetArtifact& artifact) const override;
};

} // namespace shark::tools

#pragma once

#include "shark/tools/project_files.hpp"

#include <nlohmann/json_fwd.hpp>

namespace shark::tools {

// A project has at most one outstanding catalog revision. Prepare a copy for
// dispatch and publish it only after the protocol has encoded the response.
class AuthoringWayfarer final {
  public:
    static constexpr std::string_view filename = "Wayfarer.sharkgame";
    static constexpr std::size_t maximum_bytes = 32 * 1024;
    static constexpr std::size_t maximum_npcs = 1024;

    [[nodiscard]] static nlohmann::json schema(const nlohmann::json& id);
    [[nodiscard]] Result<nlohmann::json> read(ProjectFiles& files, const SceneDocument& scene);
    [[nodiscard]] static Result<void> validate(const nlohmann::json& value,
                                               const SceneDocument& scene);
    [[nodiscard]] Result<FileCommit> write(ProjectFiles& files, const nlohmann::json& value,
                                           std::optional<std::string> expected);
    [[nodiscard]] const std::string& token() const noexcept {
        return token_;
    }

  private:
    std::string token_;
    std::optional<FileRevision> revision_;
};

} // namespace shark::tools

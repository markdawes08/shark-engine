#pragma once

#include <nlohmann/json.hpp>

#include "shark/tools/character_presentation.hpp"

namespace shark::tools::detail {
[[nodiscard]] nlohmann::json presentation_schema();
[[nodiscard]] Result<void> validate_presentation(const nlohmann::json& value);
} // namespace shark::tools::detail

#pragma once

#include "shark/project_path.hpp"

namespace shark::tools {
inline std::string folded_path(const ProjectPath& path) {
    auto value = path.text();
    for (auto& c : value)
        if (c >= 'A' && c <= 'Z')
            c = static_cast<char>(c + ('a' - 'A'));
    return value;
}

// A typed file must not also serve as another file or its directory.
inline bool overlaps(const ProjectPath& left, const ProjectPath& right) {
    const auto a = folded_path(left);
    const auto b = folded_path(right);
    return a == b || a.starts_with(b + '/') || b.starts_with(a + '/');
}
} // namespace shark::tools

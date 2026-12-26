#pragma once

#include <shark/client/scene_viewport.hpp>
#include <shark/net/replication.hpp>

#include <array>
#include <cmath>
#include <limits>

namespace shark::wayfarer::detail {

// Development proxies are presentation-only and have no mapping to combat IDs.
inline Result<void> append_replica_geometry(client::SceneViewportRequest& request,
                                            const RenderScene& scene,
                                            const net::ReplicaPresentationSnapshot& replicas) {
    if (!replicas.has_baseline)
        return {};
    constexpr std::array<std::array<float, 3>, 8> cube{{
        {{-.25F, -.5F, -.25F}},
        {{.25F, -.5F, -.25F}},
        {{.25F, .5F, -.25F}},
        {{-.25F, .5F, -.25F}},
        {{-.25F, -.5F, .25F}},
        {{.25F, -.5F, .25F}},
        {{.25F, .5F, .25F}},
        {{-.25F, .5F, .25F}},
    }};
    constexpr std::array<std::uint32_t, 36> triangles{{
        0, 1, 2, 0, 2, 3, 4, 6, 5, 4, 7, 6, 0, 4, 5, 0, 5, 1,
        3, 2, 6, 3, 6, 7, 0, 3, 7, 0, 7, 4, 1, 5, 6, 1, 6, 2,
    }};
    const auto invalid = [] {
        return Error{ErrorCode::invalid_argument,
                     "Replica proxies exceed viewport limits",
                     {.operation = "wayfarer.replica.viewport"}};
    };
    const auto count = replicas.entities.size();
    if (request.vertices.size() > client::scene_viewport_maximum_vertices ||
        request.indices.size() > client::scene_viewport_maximum_indices ||
        request.draws.size() > client::scene_viewport_maximum_draws ||
        count > net::replication_max_entities ||
        count * cube.size() > client::scene_viewport_maximum_vertices - request.vertices.size() ||
        count * triangles.size() >
            client::scene_viewport_maximum_indices - request.indices.size() ||
        count > client::scene_viewport_maximum_draws - request.draws.size())
        return invalid();
    auto candidate = request;
    for (const auto& replica : replicas.entities) {
        auto world = net::replicated_matrix(replica.pose);
        for (int axis = 0; axis < 3; ++axis)
            world[3][axis] -= scene.origin().scene_local_offset[axis];
        const auto clip = scene.camera().view_projection * world;
        client::SceneViewportDraw draw;
        for (int column = 0; column < 4; ++column)
            for (int row = 0; row < 4; ++row) {
                const auto value = clip[column][row];
                if (!std::isfinite(value) || std::abs(value) > std::numeric_limits<float>::max())
                    return invalid();
                draw.transform[static_cast<std::size_t>(column * 4 + row)] =
                    static_cast<float>(value);
            }
        draw.double_sided = true;
        draw.first_index = static_cast<std::uint32_t>(candidate.indices.size());
        draw.index_count = static_cast<std::uint32_t>(triangles.size());
        const auto base = static_cast<std::uint32_t>(candidate.vertices.size());
        for (const auto& point : cube)
            candidate.vertices.push_back({point, {0.1F, 0.75F, 0.9F, 1.0F}});
        if (!candidate.skin_vertices.empty())
            candidate.skin_vertices.resize(candidate.vertices.size());
        for (auto index : triangles)
            candidate.indices.push_back(base + index);
        candidate.draws.push_back(draw);
    }
    if (auto valid = client::validate_scene_viewport_request(candidate); !valid)
        return valid.error();
    request = std::move(candidate);
    return {};
}
} // namespace shark::wayfarer::detail

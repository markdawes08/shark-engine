#include "character_lod_packing.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <new>
#include <numeric>

namespace shark::client {
namespace {
Error invalid(const char* message, ErrorCode code = ErrorCode::invalid_argument) {
    return {code, message, {.operation = "graphics.character.lod"}};
}

// Keep the error test in homogeneous coordinates. Even with perspective,
// the change of each component after division is bounded by
// (abs(delta_component) + abs(delta_w)) / minimum_w inside the frustum.
struct Projection {
    glm::dvec2 minimum{std::numeric_limits<double>::max()};
    glm::dvec2 maximum{std::numeric_limits<double>::lowest()};
    std::array<bool, 6> outside{true, true, true, true, true, true};
    bool inside{true};
    double pixels{};
    double depth{};

    bool include(glm::dvec4 p, double margin) {
        const std::array distances{p.w + p.x, p.w - p.x, p.w + p.y, p.w - p.y, p.z, p.w - p.z};
        if (!std::isfinite(margin))
            return false;
        for (std::size_t i = 0; i < distances.size(); ++i) {
            if (!std::isfinite(distances[i]))
                return false;
            outside[i] &= distances[i] < -margin;
            inside &= distances[i] > margin;
        }
        if (inside) {
            const auto point = glm::dvec2{p} / p.w;
            minimum = glm::min(minimum, point);
            maximum = glm::max(maximum, point);
        }
        return true;
    }

    void fan(const std::array<glm::dvec4, 4>& points, glm::dvec2 half_extent) {
        const auto& [a, b, c, m] = points;
        const double w = std::min({a.w, b.w, c.w, m.w});
        const auto delta = glm::abs(m - (a + b + c) / 3.0) / w;
        const auto error = half_extent * (glm::dvec2{delta} + delta.w);
        pixels = std::max(pixels, std::hypot(error.x, error.y));
        depth = std::max(depth, delta.z + delta.w);
        // A collapsed or folded projected triangle could erase a silhouette
        // even with a tiny absolute error. Keep the original in that case.
        const auto center = glm::dvec2{m} / m.w;
        std::array<double, 3> areas{};
        for (std::size_t i = 0; i < 3; ++i) {
            const auto& next = points[(i + 1) % 3];
            const auto u = glm::dvec2{points[i]} / points[i].w - center;
            const auto v = glm::dvec2{next} / next.w - center;
            areas[i] = u.x * v.y - u.y * v.x;
        }
        if (areas[0] * areas[1] <= 0 || areas[0] * areas[2] <= 0)
            inside = false;
    }
};

// Compute visibility from actual indexed, posed geometry including rigid
// nodes and equipment. A bind-pose box cannot bound an arbitrary clip.
Result<Projection> inspect(const RenderScene& scene, const CharacterLodActor& actor,
                           const CharacterAnimator& animator, std::size_t& inspected) {
    auto placement = actor.actor_to_scene;
    placement[3] -= glm::dvec4{scene.origin().scene_local_offset, 0.0};
    const auto camera = scene.camera().view_projection * placement;
    const auto& asset = actor.rig->asset();
    const auto& pose = animator.pose();
    const glm::dvec2 half_extent{scene.viewport().width * .5, scene.viewport().height * .5};
    Projection projection;
    const auto visit = [&](const PreparedPrimitive& primitive, const math::Mat4& clip,
                           std::span<const CharacterInfluence> skin,
                           std::span<const math::Mat4> palette, bool fans) {
        if (primitive.indices.size() > 2 * scene_viewport_maximum_submitted_indices - inspected)
            return false;
        inspected += primitive.indices.size();
        double magnitude = 1;
        for (int i = 0; i < 4; ++i)
            for (int j = 0; j < 4; ++j)
                magnitude = std::max(magnitude, std::abs(clip[i][j]));
        double joint_scale = 1;
        for (const auto& joint : palette)
            for (int i = 0; i < 4; ++i)
                for (int j = 0; j < 3; ++j)
                    joint_scale = std::max(joint_scale, std::abs(joint[i][j]));
        const auto point = [&](std::size_t offset, glm::dvec4& result) {
            const auto index = primitive.indices[offset];
            const auto& v = primitive.vertices[index].position;
            const glm::dvec4 local{v[0], v[1], v[2], 1.0};
            if (skin.empty()) {
                result = clip * local;
            } else {
                const auto& row = skin[index];
                math::Vec3 deformed{0};
                for (std::size_t lane = 0; lane < row.weights.size(); ++lane)
                    if (row.weights[lane] > 0)
                        deformed += math::Vec3{palette[row.joints[lane]] * local} *
                                    static_cast<double>(row.weights[lane]);
                result = clip * glm::dvec4{deformed, 1.0};
            }
            const double scale = 1 + std::abs(local.x) + std::abs(local.y) + std::abs(local.z);
            return projection.include(result, 128 * std::numeric_limits<float>::epsilon() *
                                                  magnitude * joint_scale * scale);
        };
        if (fans) {
            for (std::size_t i = 0; i < primitive.indices.size(); i += 9) {
                std::array<glm::dvec4, 4> points{};
                if (!point(i, points[0]) || !point(i + 3, points[1]) || !point(i + 6, points[2]) ||
                    !point(i + 2, points[3]))
                    return false;
                if (projection.inside)
                    projection.fan(points, half_extent);
            }
        } else {
            glm::dvec4 position{};
            for (std::size_t i = 0; i < primitive.indices.size(); ++i)
                if (!point(i, position))
                    return false;
        }
        return true;
    };
    for (std::size_t i = 0; i < asset.nodes.size(); ++i) {
        const auto& node = asset.nodes[i];
        if (!node.mesh)
            continue;
        const auto mesh = *node.mesh;
        const auto& geometry = asset.geometry.meshes[mesh];
        const auto clip = node.skin ? camera : camera * pose.node_to_asset[i];
        std::span<const math::Mat4> palette;
        if (node.skin)
            palette = pose.skin_palettes[*node.skin];
        for (std::size_t j = 0; j < geometry.primitives.size(); ++j) {
            const auto& primitive = geometry.primitives[j];
            const bool fans =
                actor.mesh &&
                actor.mesh->reduced().asset().geometry.meshes[mesh].primitives[j].indices.size() <
                    primitive.indices.size();
            if (!visit(primitive, clip, asset.meshes[mesh].primitives[j].influences, palette, fans))
                return invalid("Character projection is nonfinite or exceeds the inspection limit");
        }
    }
    if (actor.appearance) {
        auto items = actor.appearance->evaluate(animator);
        if (!items)
            return std::move(items).error();
        for (const auto& item : items.value())
            for (const auto& primitive : item.asset->meshes[item.mesh_index].primitives)
                if (!visit(primitive, camera * item.item_to_asset, {}, {}, false))
                    return invalid(
                        "Attachment projection is nonfinite or exceeds the inspection limit");
    }
    return projection;
}

std::size_t pose_bytes(const CharacterPose& pose) {
    auto bytes =
        pose.locals.size() * sizeof(Transform) + pose.node_to_asset.size() * sizeof(math::Mat4);
    for (const auto& palette : pose.skin_palettes)
        bytes += palette.size() * sizeof(math::Mat4);
    return bytes;
}

bool may_hold(const CharacterLodActor& actor, const CharacterAnimator& shown,
              std::optional<CharacterPlayback> last, double age) {
    if (actor.priority == CharacterPriority::focused || age >= .1 || !actor.playback || !last ||
        !shown.playback())
        return false;
    const auto& next = *actor.playback;
    const auto& clip = actor.rig->asset().clips[next.clip];
    const auto start = shown.playback()->seconds;
    if (next.clip != last->clip || next.mode != last->mode || next.seconds < last->seconds ||
        next.seconds < start || next.seconds - start >= .1 ||
        next.seconds >= actor.rig->clip_duration(next.clip).value())
        return false;
    // Never delay a discrete authored change.
    for (const auto& track : clip.tracks) {
        if (track.interpolation == CharacterInterpolation::step) {
            const auto key = std::ranges::upper_bound(track.keys, start, {}, &CharacterKey::time);
            if (key != track.keys.end() && key->time <= next.seconds)
                return false;
        }
    }
    return true;
}

} // namespace

Result<CharacterLodFrame> CharacterLodViewport::prepare(const RenderScene& scene,
                                                        const ShaderArtifact& vertex,
                                                        const ShaderArtifact& pixel,
                                                        const ShaderArtifact& skinned_vertex,
                                                        std::span<const CharacterLodActor> actors,
                                                        double seconds, CharacterLodLimits limits) {
    if (!std::isfinite(seconds) || seconds < last_time_ ||
        actors.size() > scene_viewport_maximum_characters || limits.visible_actors == 0 ||
        limits.visible_actors > scene_viewport_maximum_characters ||
        limits.submitted_indices > scene_viewport_maximum_submitted_indices ||
        limits.pose_bytes > 8 * 1024 * 1024 || limits.upload_bytes > 8 * 1024 * 1024 ||
        (limits.quality != CharacterQuality::standard &&
         limits.quality != CharacterQuality::reduced))
        return invalid("Invalid character LOD limits, time or actor count");
    try {
        const double mesh_threshold = limits.quality == CharacterQuality::standard ? 80.0 : 120.0;
        const double pose_threshold = mesh_threshold * .5;
        const auto viewport = scene.viewport();
        CharacterLodFrame frame;
        std::vector<Entry> next;
        std::vector<SceneViewportCharacter> visible;
        std::vector<std::size_t> order(actors.size());
        std::iota(order.begin(), order.end(), std::size_t{0});
        std::ranges::sort(order, [&](std::size_t a, std::size_t b) {
            if (actors[a].priority != actors[b].priority)
                return actors[a].priority < actors[b].priority;
            return actors[a].instance < actors[b].instance;
        });
        next.reserve(actors.size());
        visible.reserve(actors.size());
        frame.decisions.resize(actors.size());
        std::size_t required{};
        std::vector<std::size_t> decorative;
        for (const auto index : order) {
            const auto& actor = actors[index];
            if (!actor.rig || !actor.instance ||
                std::ranges::find(actors.first(index), actor.instance,
                                  &CharacterLodActor::instance) != actors.first(index).end() ||
                (actor.mesh && &actor.mesh->source() != actor.rig.get()) ||
                (actor.priority != CharacterPriority::focused &&
                 actor.priority != CharacterPriority::gameplay &&
                 actor.priority != CharacterPriority::decorative))
                return invalid("Invalid character LOD identity, rig, geometry or priority");
            if (auto valid = validate_transform_matrix(actor.actor_to_scene); !valid)
                return std::move(valid).error();
            if (actor.playback &&
                (!std::isfinite(actor.playback->seconds) || actor.playback->seconds < 0 ||
                 !actor.rig->clip_duration(actor.playback->clip) ||
                 (actor.playback->mode != CharacterPlaybackMode::loop &&
                  actor.playback->mode != CharacterPlaybackMode::clamp)))
                return invalid("Invalid character LOD playback");
            const bool optional = actor.priority == CharacterPriority::decorative;
            const bool focused = actor.priority == CharacterPriority::focused;
            const auto found = std::ranges::find(previous_, actor.instance, &Entry::instance);
            const bool retained = scene.revision().scene_instance == scene_instance_ &&
                                  found != previous_.end() &&
                                  found->animator->animation() == actor.rig.get();
            auto& decision = frame.decisions[index];
            decision.instance = actor.instance;
            const auto cost = pose_bytes(actor.rig->rest_pose());
            if (optional && (visible.size() == limits.visible_actors ||
                             cost > limits.pose_bytes - frame.pose_bytes)) {
                decision.visibility = CharacterVisibility::over_budget;
                continue;
            }
            const double animation_limit =
                pose_threshold * (retained && found->distant ? 1.2 : 1.0);
            const double mesh_limit =
                mesh_threshold * (retained && found->reduced_mesh ? 1.2 : 1.0);
            bool hold =
                retained && found->distant &&
                may_hold(actor, *found->animator, found->requested, seconds - found->sampled_at);
            std::shared_ptr<const CharacterAnimator> animator;
            Projection projected;
            for (;;) {
                if (hold) {
                    animator = found->animator;
                } else {
                    auto sampled = CharacterAnimator::create(actor.rig);
                    if (!sampled)
                        return std::move(sampled).error();
                    if (actor.playback) {
                        auto played = sampled.value().play(*actor.playback);
                        if (!played)
                            return std::move(played).error();
                    }
                    animator =
                        std::make_shared<const CharacterAnimator>(std::move(sampled).value());
                    ++frame.evaluated_poses;
                }
                auto result = inspect(scene, actor, *animator, frame.inspected_indices);
                if (!result)
                    return std::move(result).error();
                projected = result.value();
                if (projected.inside) {
                    const auto span = projected.maximum - projected.minimum;
                    decision.extent_pixels =
                        std::max(span.x * viewport.width, span.y * viewport.height) * .5;
                } else {
                    decision.extent_pixels =
                        static_cast<double>(std::max(viewport.width, viewport.height));
                }
                // Never cull from a stale pose or hold through a close-up.
                if (!hold || (projected.inside && decision.extent_pixels <= animation_limit &&
                              (!optional || decision.extent_pixels >= 1)))
                    break;
                hold = false;
            }
            if (std::ranges::any_of(projected.outside, [](bool excluded) { return excluded; })) {
                decision.visibility = CharacterVisibility::outside;
                continue;
            }
            if (optional && decision.extent_pixels < 1) {
                decision.visibility = CharacterVisibility::subpixel;
                continue;
            }
            if (visible.size() == limits.visible_actors ||
                cost > limits.pose_bytes - frame.pose_bytes)
                return invalid("Required character count or pose storage exceeds budget",
                               ErrorCode::conflict);
            frame.pose_bytes += cost;
            decision.mesh_error_pixels = projected.pixels;
            decision.mesh_depth_error = projected.depth;
            decision.reduced_mesh = !focused && actor.mesh && projected.inside &&
                                    decision.extent_pixels <= mesh_limit &&
                                    projected.pixels <= .75 && projected.depth <= .0005;
            decision.held_pose = hold;
            decision.pose_age_seconds = hold ? seconds - found->sampled_at : 0.0;
            const bool distant =
                !focused && projected.inside && decision.extent_pixels <= animation_limit;
            visible.push_back({animator.get(), actor.actor_to_scene, actor.appearance,
                               decision.reduced_mesh ? actor.mesh.get() : nullptr});
            next.push_back({actor.instance, std::move(animator), hold ? found->sampled_at : seconds,
                            actor.playback, distant, decision.reduced_mesh});
            if (optional)
                decorative.push_back(index);
            else
                ++required;
        }

        detail::CharacterPacking budget{limits, required};
        auto packed = detail::pack_lod(scene, vertex, pixel, skinned_vertex, visible, budget);
        if (!packed)
            return std::move(packed).error();
        frame.request = std::move(packed).value();
        frame.upload_bytes = budget.upload_bytes;
        frame.submitted_indices = budget.submitted_indices;
        while (next.size() > budget.admitted) {
            const auto index = decorative[next.size() - required - 1];
            frame.decisions[index] = {actors[index].instance, CharacterVisibility::over_budget};
            frame.pose_bytes -= pose_bytes(next.back().animator->pose());
            next.pop_back();
        }
        previous_.swap(next);
        last_time_ = seconds;
        scene_instance_ = scene.revision().scene_instance;
        return frame;
    } catch (const std::bad_alloc&) {
        return invalid("Character LOD allocation failed", ErrorCode::execution_failed);
    }
}
} // namespace shark::client

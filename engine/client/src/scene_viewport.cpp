#include "shark/client/scene_viewport.hpp"

#include "character_lod_packing.hpp"
#include "play_hud.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <new>

namespace shark::client {
namespace {
Error invalid(const char* message) {
    return {ErrorCode::invalid_argument, message, {.operation = "graphics.scene.prepare"}};
}
bool factor(const std::array<float, 4>& value) {
    return std::all_of(value.begin(), value.end(),
                       [](float v) { return std::isfinite(v) && v >= 0 && v <= 1; });
}
Result<void> shader_pair(const ShaderArtifact& vertex, const ShaderArtifact& pixel) {
    if (vertex.stage != ShaderStage::vertex || pixel.stage != ShaderStage::pixel)
        return invalid("Scene shaders must be vertex then pixel stages");
    if (auto result = validate_shader_artifact(vertex, ShaderInterface::scene_unlit); !result)
        return result;
    return validate_shader_artifact(pixel, ShaderInterface::scene_unlit);
}
Result<void> metadata(WindowExtent extent, SceneRevision revision, const RenderOrigin& origin) {
    if (extent.width == 0 || extent.height == 0 || extent.width > scene_viewport_maximum_extent ||
        extent.height > scene_viewport_maximum_extent)
        return invalid("Scene viewport extent must be 1..2048 in each dimension");
    if (revision.scene_instance == 0 || origin.generation == 0)
        return invalid("Scene and render origin must have nonzero identities");
    for (int axis = 0; axis < 3; ++axis)
        if (!std::isfinite(origin.scene_local_offset[axis]))
            return invalid("Render origin offset must be finite");
    if (origin.world_anchor)
        return validate_world_position(*origin.world_anchor);
    return {};
}
Result<std::array<float, 16>> pack_matrix(const math::Mat4& matrix) {
    std::array<float, 16> result{};
    for (int column = 0; column < 4; ++column) {
        for (int row = 0; row < 4; ++row) {
            const double value = matrix[column][row];
            if (!std::isfinite(value) || std::abs(value) > std::numeric_limits<float>::max())
                return invalid("Scene clip transform cannot be represented as finite floats");
            const auto packed = static_cast<float>(value);
            if (value != 0 && (packed == 0 || std::fpclassify(packed) == FP_SUBNORMAL))
                return invalid(
                    "Scene clip transform would underflow or require GPU float denormals");
            result[static_cast<std::size_t>(column * 4 + row)] = packed;
        }
    }
    return result;
}

using PositionBound = std::array<double, 3>;
constexpr double float_margin = 1.0 + 32.0 * std::numeric_limits<float>::epsilon();
constexpr double skin_weight_tolerance = 1e-5;

bool normal_float(float value) {
    return std::isfinite(value) && std::fpclassify(value) != FP_SUBNORMAL;
}

double row_bound(const std::array<float, 16>& matrix, const PositionBound& position,
                 std::size_t row) {
    double magnitude = std::abs(static_cast<double>(matrix[12 + row]));
    for (std::size_t axis = 0; axis < position.size(); ++axis)
        magnitude += std::abs(static_cast<double>(matrix[axis * 4 + row])) * position[axis];
    return magnitude;
}

using PaletteBounds = std::array<PositionBound, scene_viewport_maximum_skin_palettes>;
Result<PaletteBounds> skin_bounds(const SceneViewportRequest& request,
                                  const PositionBound& position) {
    PaletteBounds bounds{};
    std::size_t joints = 0;
    for (std::size_t i = 0; i < request.skin_palettes.size(); ++i) {
        const auto& palette = request.skin_palettes[i];
        if (palette.empty() || palette.size() > character_maximum_joints ||
            palette.size() > scene_viewport_maximum_joint_matrices - joints)
            return invalid("Scene joint palette exceeds its upload budget");
        joints += palette.size();
        auto& bound = bounds[i];
        for (const auto& packed : palette) {
            if (!std::ranges::all_of(packed, normal_float))
                return invalid("Scene joint matrix requires finite normal floats or zero");
            math::Mat4 matrix{1.0};
            for (int column = 0; column < 4; ++column)
                for (int row = 0; row < 4; ++row)
                    matrix[column][row] = packed[static_cast<std::size_t>(column * 4 + row)];
            if (auto valid = validate_transform_matrix(matrix); !valid)
                return valid.error();
            for (std::size_t axis = 0; axis < bound.size(); ++axis)
                bound[axis] = std::max(bound[axis], row_bound(packed, position, axis));
        }
        for (auto& axis : bound) {
            // Bound the absolute sum before cancellation, with allowance for
            // four weighted lanes and rounding in the vertex shader.
            axis *= (1.0 + skin_weight_tolerance) * float_margin;
            if (axis > render_coordinate_limit)
                return invalid("Scene joint palette can exceed the asset-space coordinate bound");
        }
    }
    return bounds;
}
} // namespace

Result<void> validate_scene_viewport_request(const SceneViewportRequest& request) {
    if (auto valid = metadata(request.extent, request.scene_revision, request.origin); !valid)
        return valid;
    if (request.draws.size() > scene_viewport_maximum_draws ||
        request.vertices.size() > scene_viewport_maximum_vertices ||
        request.indices.size() > scene_viewport_maximum_indices)
        return invalid("Scene viewport exceeds its draw or geometry budget");
    if (request.draws.empty()) {
        if (!request.vertices.empty() || !request.indices.empty())
            return invalid("An empty scene draw must not contain unused geometry");
    } else if (request.vertices.size() < 3 || request.indices.size() < 3 ||
               request.indices.size() % 3 != 0) {
        return invalid("Scene viewport geometry must contain complete indexed triangles");
    }
    const bool skinned = !request.skin_palettes.empty();
    if (request.skin_palettes.size() > scene_viewport_maximum_skin_palettes ||
        request.skinned_vertex_shader.has_value() != skinned ||
        (skinned ? request.skin_vertices.size() != request.vertices.size()
                 : !request.skin_vertices.empty()))
        return invalid("Scene joint palettes, shader and influence rows must agree");

    PositionBound maximum_position{};
    PositionBound maximum_skin_position{};
    for (const auto& vertex : request.vertices) {
        for (std::size_t axis = 0; axis < vertex.position.size(); ++axis) {
            const auto position = vertex.position[axis];
            if (!std::isfinite(position) || std::abs(position) > render_coordinate_limit)
                return invalid("Scene viewport position is outside the bounded finite range");
            maximum_position[axis] =
                std::max(maximum_position[axis], std::abs(static_cast<double>(position)));
        }
        if (!factor(vertex.color))
            return invalid("Scene viewport vertex color must be finite in [0,1]");
    }
    for (std::size_t i = 0; i < request.skin_vertices.size(); ++i) {
        const auto& influence = request.skin_vertices[i];
        if (!factor(influence.weights))
            return invalid("Scene skin weights must be finite in [0,1]");
        double sum = 0.0;
        for (std::size_t lane = 0; lane < influence.weights.size(); ++lane) {
            if (influence.joints[lane] >= character_maximum_joints)
                return invalid("Scene skin influence exceeds the maximum joint slot");
            const auto weight = influence.weights[lane];
            sum += weight;
            if (weight == 0.0F)
                continue;
            for (std::size_t prior = 0; prior < lane; ++prior)
                if (influence.weights[prior] > 0.0F &&
                    influence.joints[prior] == influence.joints[lane])
                    return invalid("Scene vertex repeats a positively weighted joint");
        }
        if (sum == 0.0) {
            if (influence.joints != std::array<std::uint16_t, 4>{})
                return invalid("Rigid vertex rows must carry zero joint slots");
        } else {
            if (std::abs(sum - 1.0) > skin_weight_tolerance)
                return invalid("Scene skin weights must sum to one");
            for (std::size_t axis = 0; axis < maximum_skin_position.size(); ++axis)
                maximum_skin_position[axis] =
                    std::max(maximum_skin_position[axis],
                             std::abs(static_cast<double>(request.vertices[i].position[axis])));
        }
    }
    auto bounds = skin_bounds(request, maximum_skin_position);
    if (!bounds)
        return std::move(bounds).error();
    std::array<bool, scene_viewport_maximum_skin_palettes> used_palettes{};
    for (const auto index : request.indices)
        if (index >= request.vertices.size())
            return invalid("Scene viewport index does not address an uploaded vertex");
    std::size_t submitted_indices = 0;
    for (const auto& draw : request.draws) {
        if (draw.index_count == 0 || draw.index_count % 3 != 0 || draw.first_index % 3 != 0 ||
            draw.first_index > request.indices.size() ||
            draw.index_count > request.indices.size() - draw.first_index)
            return invalid("Scene viewport draw range must contain complete uploaded triangles");
        if (draw.hud && (&draw != &request.draws.back() || !draw.double_sided || draw.mirrored ||
                         draw.palette_index || draw.transform != detail::hud_transform ||
                         draw.index_count != request.indices.size() - draw.first_index))
            return invalid("HUD requires a final unskinned overlay with an identity transform");
        if (draw.index_count > scene_viewport_maximum_submitted_indices - submitted_indices)
            return invalid("Scene viewport exceeds its submitted triangle work budget");
        submitted_indices += draw.index_count;
        if (!std::ranges::all_of(draw.transform, normal_float))
            return invalid("Scene viewport transform must contain finite normal floats or zero");
        auto position_bound = maximum_position;
        if (draw.palette_index) {
            const auto palette = *draw.palette_index;
            if (palette >= request.skin_palettes.size() || !draw.double_sided || draw.mirrored)
                return invalid("Skinned draw requires a valid palette and disabled face culling");
            used_palettes[palette] = true;
            position_bound = bounds.value()[palette];
            for (const auto index :
                 std::span{request.indices}.subspan(draw.first_index, draw.index_count)) {
                const auto& influence = request.skin_vertices[index];
                if (influence.weights == std::array<float, 4>{} ||
                    std::ranges::any_of(influence.joints, [&](std::uint16_t joint) {
                        return joint >= request.skin_palettes[palette].size();
                    }))
                    return invalid(
                        "Skinned draw vertex exceeds its joint palette or lacks weights");
            }
        } else if (skinned) {
            for (const auto index :
                 std::span{request.indices}.subspan(draw.first_index, draw.index_count))
                if (request.skin_vertices[index].weights != std::array<float, 4>{})
                    return invalid("Rigid draw refers to a skinned vertex");
        }
        // Preclude overflow in shader products/sums, including cancellation in
        // the final value. Use actual uploaded coordinate maxima and a float
        // arithmetic margin. Skinned draws use their palette's output bound.
        constexpr double safe_sum =
            std::numeric_limits<float>::max() / (1.0 + 8.0 * std::numeric_limits<float>::epsilon());
        for (std::size_t row = 0; row < 4; ++row)
            if (row_bound(draw.transform, position_bound, row) > safe_sum)
                return invalid("Scene viewport transform can overflow shader clip arithmetic");
        if (!factor(draw.base_color))
            return invalid("Scene viewport base color must be finite in [0,1]");
    }
    if (!std::ranges::all_of(std::span{used_palettes}.first(request.skin_palettes.size()),
                             [](bool used) { return used; }))
        return invalid("Scene viewport contains an unused joint palette");
    if (request.skinned_vertex_shader)
        if (auto valid = validate_shader_artifact(*request.skinned_vertex_shader,
                                                  ShaderInterface::scene_skinned);
            !valid)
            return valid;
    return shader_pair(request.vertex_shader, request.pixel_shader);
}

namespace {

struct DrawSource {
    const PreparedPrimitive* primitive;
    std::span<const CharacterInfluence> influences;
    SceneViewportDraw draw;
};

struct GeometryUpload {
    std::uint32_t first_index{};
    std::uint32_t index_count{};
    bool packed{false};
};

Result<SceneViewportDraw> rigid_character_draw(const math::Mat4& placement,
                                               const math::Mat4& actor_clip,
                                               const math::Mat4& part_to_asset,
                                               bool camera_mirrored) {
    const auto world = placement * part_to_asset;
    if (auto valid = validate_transform_matrix(world); !valid)
        return std::move(valid).error();
    // Normalized columns preserve orientation through scale and shear.
    glm::dmat3 basis{world};
    for (int column = 0; column < 3; ++column) {
        const auto& v = basis[column];
        basis[column] /= std::max({std::abs(v.x), std::abs(v.y), std::abs(v.z)});
    }
    auto transform = pack_matrix(actor_clip * part_to_asset);
    if (!transform)
        return std::move(transform).error();
    SceneViewportDraw draw;
    draw.transform = transform.value();
    draw.mirrored = (glm::determinant(basis) < 0.0) != camera_mirrored;
    return draw;
}

struct ScenePacking {
    std::vector<DrawSource> draws;
    std::map<const PreparedPrimitive*, GeometryUpload> uploads;
    std::size_t vertices{};
    std::size_t indices{};
    std::size_t submitted_indices{};
    std::size_t joints{};
    bool exhausted{};

    Error capacity(const char* message) {
        exhausted = true;
        return invalid(message);
    }

    std::size_t upload_bytes() const {
        const auto stride =
            sizeof(SceneViewportVertex) + (joints ? sizeof(SceneViewportSkinVertex) : 0);
        return vertices * stride + indices * sizeof(std::uint32_t) + joints * 16 * sizeof(float) +
               draws.size() * 20 * sizeof(float);
    }

    Result<void> add(const PreparedPrimitive& primitive, SceneViewportDraw draw,
                     std::span<const CharacterInfluence> influences = {},
                     const CharacterTint& tint = character_neutral_tint) {
        if (draws.size() == scene_viewport_maximum_draws)
            return capacity("Scene viewport exceeds its draw budget");
        if (primitive.indices.size() > scene_viewport_maximum_submitted_indices - submitted_indices)
            return capacity("Scene viewport exceeds its submitted triangle work budget");
        submitted_indices += primitive.indices.size();
        if (!uploads.contains(&primitive)) {
            if (primitive.vertices.size() > scene_viewport_maximum_vertices - vertices ||
                primitive.indices.size() > scene_viewport_maximum_indices - indices)
                return capacity("Scene viewport exceeds its unique geometry budget");
            vertices += primitive.vertices.size();
            indices += primitive.indices.size();
            uploads.emplace(&primitive, GeometryUpload{});
        }
        for (std::size_t channel = 0; channel < tint.size(); ++channel)
            draw.base_color[channel] = primitive.material.base_color[channel] * tint[channel];
        draw.double_sided = draw.palette_index.has_value() || primitive.material.double_sided;
        draws.push_back({&primitive, influences, draw});
        return {};
    }

    Result<void> add_character(SceneViewportRequest& request, const RenderCameraMatrices& camera,
                               const SceneViewportCharacter& character) {
        if (!character.animator || !character.animator->animation())
            return invalid("Scene character requires a live animator");
        if (auto valid = validate_transform_matrix(character.actor_to_scene); !valid)
            return valid;
        auto placement = character.actor_to_scene;
        const auto translation = math::Vec3{placement[3]} - request.origin.scene_local_offset;
        for (int axis = 0; axis < 3; ++axis)
            if (!std::isfinite(translation[axis]) ||
                std::abs(translation[axis]) > render_coordinate_limit)
                return invalid("Character render placement exceeds its origin-relative bound");
        placement[3] = glm::dvec4{translation, 1.0};
        const auto* rig = character.animator->animation();
        if (character.reduced_mesh && &character.reduced_mesh->source() != rig)
            return invalid("Reduced mesh belongs to another character rig");
        const auto& asset =
            (character.reduced_mesh ? character.reduced_mesh->reduced() : *rig).asset();
        const auto& pose = character.animator->pose();
        std::vector<CharacterAttachmentPose> attachments;
        auto body_tint = character_neutral_tint;
        if (character.appearance) {
            auto evaluated = character.appearance->evaluate(*character.animator);
            if (!evaluated)
                return std::move(evaluated).error();
            attachments = std::move(evaluated).value();
            body_tint = character.appearance->tint();
        }
        std::array<std::optional<std::uint32_t>, character_maximum_skins> palettes{};
        const auto actor_clip = camera.view_projection * placement;
        for (std::size_t i = 0; i < asset.nodes.size(); ++i) {
            const auto& node = asset.nodes[i];
            if (!node.mesh)
                continue;
            SceneViewportDraw draw;
            if (node.skin) {
                auto& slot = palettes[*node.skin];
                if (!slot) {
                    const auto& palette = pose.skin_palettes[*node.skin];
                    if (request.skin_palettes.size() == scene_viewport_maximum_skin_palettes ||
                        palette.size() > scene_viewport_maximum_joint_matrices - joints)
                        return capacity("Scene viewport exceeds its joint palette upload budget");
                    slot = static_cast<std::uint32_t>(request.skin_palettes.size());
                    joints += palette.size();
                    auto& packed = request.skin_palettes.emplace_back();
                    packed.reserve(palette.size());
                    for (const auto& matrix : palette) {
                        auto value = pack_matrix(matrix);
                        if (!value)
                            return std::move(value).error();
                        packed.push_back(value.value());
                    }
                }
                draw.palette_index = slot;
                auto transform = pack_matrix(actor_clip);
                if (!transform)
                    return std::move(transform).error();
                draw.transform = transform.value();
            } else {
                auto rigid = rigid_character_draw(placement, actor_clip, pose.node_to_asset[i],
                                                  camera.mirrored);
                if (!rigid)
                    return std::move(rigid).error();
                draw = rigid.value();
            }
            const auto& mesh = asset.geometry.meshes[*node.mesh];
            const auto& skinning = asset.meshes[*node.mesh];
            for (std::size_t primitive = 0; primitive < mesh.primitives.size(); ++primitive)
                if (auto added = add(mesh.primitives[primitive], draw,
                                     skinning.primitives[primitive].influences, body_tint);
                    !added)
                    return added;
        }
        // The serialized appearance owner retains these meshes through packing.
        for (const auto& attachment : attachments) {
            auto draw = rigid_character_draw(placement, actor_clip, attachment.item_to_asset,
                                             camera.mirrored);
            if (!draw)
                return std::move(draw).error();
            for (const auto& primitive : attachment.asset->meshes[attachment.mesh_index].primitives)
                if (auto added = add(primitive, draw.value(), {}, attachment.tint); !added)
                    return added;
        }
        return {};
    }

    void pack(SceneViewportRequest& request) {
        const bool skinned = !request.skin_palettes.empty();
        request.vertices.reserve(vertices);
        request.indices.reserve(indices);
        request.draws.reserve(draws.size());
        if (skinned)
            request.skin_vertices.reserve(vertices);
        // Pack in draw order. A primitive shared by multiple actors is uploaded once.
        for (auto& source : draws) {
            auto& range = uploads.at(source.primitive);
            if (!range.packed) {
                const auto base = static_cast<std::uint32_t>(request.vertices.size());
                range.first_index = static_cast<std::uint32_t>(request.indices.size());
                range.index_count = static_cast<std::uint32_t>(source.primitive->indices.size());
                for (const auto& vertex : source.primitive->vertices)
                    request.vertices.push_back({vertex.position, vertex.color});
                for (const auto index : source.primitive->indices)
                    request.indices.push_back(base + index);
                if (skinned) {
                    if (source.influences.empty())
                        request.skin_vertices.resize(request.vertices.size());
                    else
                        for (const auto& influence : source.influences)
                            request.skin_vertices.push_back({influence.joints, influence.weights});
                }
                range.packed = true;
            }
            source.draw.first_index = range.first_index;
            source.draw.index_count = range.index_count;
            request.draws.push_back(source.draw);
        }
    }
};

Result<SceneViewportRequest> prepare_request(const RenderScene& scene,
                                             const ShaderArtifact& vertex_shader,
                                             const ShaderArtifact& pixel_shader,
                                             std::span<const SceneViewportCharacter> characters,
                                             const ShaderArtifact* skinned_vertex_shader,
                                             detail::CharacterPacking* budget = nullptr,
                                             const PlayHud& hud = {}) {
    try {
        const WindowExtent extent{scene.viewport().width, scene.viewport().height};
        if (auto valid = metadata(extent, scene.revision(), scene.origin()); !valid)
            return valid.error();
        if (auto valid = shader_pair(vertex_shader, pixel_shader); !valid)
            return valid.error();
        const auto projection = pack_matrix(scene.camera().projection);
        if (!projection)
            return projection.error();
        const auto& p = projection.value();
        const bool perspective = scene.camera().projection[2][3] == -1.0;
        const float near_clip = p[14] / p[10];
        const float far_clip = perspective ? p[14] / (1.0F + p[10]) : (p[14] - 1.0F) / p[10];
        if (!std::isfinite(near_clip) || !std::isfinite(far_clip) || far_clip <= near_clip ||
            (perspective && near_clip <= 0.0F))
            return invalid("Float projection cannot preserve distinct finite clipping planes");
        const auto& source = scene.camera().projection;
        const double source_near = source[3][2] / source[2][2];
        const double source_far =
            perspective ? source[3][2] / (1.0 + source[2][2]) : (source[3][2] - 1.0) / source[2][2];
        const auto close_clip = [](double actual, double expected) {
            return std::abs(actual - expected) <=
                   scene_viewport_clip_absolute_tolerance +
                       scene_viewport_clip_relative_tolerance * std::abs(expected);
        };
        if (!close_clip(near_clip, source_near) || !close_clip(far_clip, source_far))
            return invalid(
                "Float projection moves clip distances beyond the declared precision budget");
        if (characters.size() > scene_viewport_maximum_characters)
            return invalid("Scene viewport exceeds its character budget");
        SceneViewportRequest result;
        result.extent = extent;
        result.scene_revision = scene.revision();
        result.origin = scene.origin();
        result.vertex_shader = vertex_shader;
        result.pixel_shader = pixel_shader;
        ScenePacking packing;
        for (const auto& record : scene.records()) {
            auto transform = pack_matrix(scene.camera().view_projection * record.world_matrix);
            if (!transform) {
                auto error = std::move(transform).error();
                error.context.asset_id = record.asset->asset.value().to_string();
                error.context.entity_id = std::visit(
                    [](const auto& id) { return id.value().to_string(); }, record.entity.identity);
                return error;
            }
            SceneViewportDraw draw;
            draw.transform = transform.value();
            draw.mirrored = record.mirrored != scene.camera().mirrored;
            for (const auto& primitive : record.asset->meshes[record.mesh_index].primitives)
                if (auto added = packing.add(primitive, draw); !added)
                    return std::move(added).error();
        }
        const auto fits = [&] {
            return !budget || (packing.upload_bytes() <= budget->limits.upload_bytes &&
                               packing.submitted_indices <= budget->limits.submitted_indices);
        };
        if (!fits())
            return invalid("Static draws exceed the character frame budget");
        for (const auto& character : characters) {
            const auto draw_count = packing.draws.size(),
                       palette_count = result.skin_palettes.size();
            const auto vertices = packing.vertices, indices = packing.indices;
            const auto joints = packing.joints, submitted = packing.submitted_indices;
            auto added = packing.add_character(result, scene.camera(), character);
            if (!added && (!budget || !packing.exhausted))
                return std::move(added).error();
            if (budget && (!added || !fits())) {
                if (budget->admitted < budget->required)
                    return Error{ErrorCode::conflict,
                                 "Required actors exceed the character frame budget",
                                 {.operation = "graphics.character.lod"}};
                // No more geometry is added. Unreferenced upload keys vanish
                // with the local table. Pack only the last complete prefix.
                packing.draws.resize(draw_count);
                result.skin_palettes.resize(palette_count);
                packing.vertices = vertices;
                packing.indices = indices;
                packing.joints = joints;
                packing.submitted_indices = submitted;
                break;
            }
            if (budget)
                ++budget->admitted;
        }
        if (budget) {
            budget->upload_bytes = packing.upload_bytes();
            budget->submitted_indices = packing.submitted_indices;
        }
        if (!result.skin_palettes.empty()) {
            if (!skinned_vertex_shader)
                return invalid("Scene characters require a precompiled skinning shader");
            result.skinned_vertex_shader = *skinned_vertex_shader;
        }
        packing.pack(result);
        if (hud != PlayHud{}) {
            if (auto packed = detail::append_hud(result, hud, packing.submitted_indices); !packed)
                return std::move(packed).error();
        }
        if (auto valid = validate_scene_viewport_request(result); !valid)
            return valid.error();
        return result;
    } catch (const std::bad_alloc&) {
        return Error{ErrorCode::execution_failed,
                     "Scene viewport preparation allocation failed",
                     {.operation = "graphics.scene.prepare"}};
    }
}
} // namespace

Result<SceneViewportRequest> detail::pack_lod(const RenderScene& scene,
                                              const ShaderArtifact& vertex,
                                              const ShaderArtifact& pixel,
                                              const ShaderArtifact& skinned_vertex,
                                              std::span<const SceneViewportCharacter> characters,
                                              detail::CharacterPacking& budget) {
    return prepare_request(scene, vertex, pixel, characters, &skinned_vertex, &budget);
}

Result<SceneViewportRequest> make_play_viewport_request(const RenderScene& scene,
                                                        const ShaderArtifact& vertex_shader,
                                                        const ShaderArtifact& pixel_shader,
                                                        const PlayHud& hud) {
    return prepare_request(scene, vertex_shader, pixel_shader, {}, nullptr, nullptr, hud);
}

Result<SceneViewportRequest> make_scene_viewport_request(const RenderScene& scene,
                                                         const ShaderArtifact& vertex_shader,
                                                         const ShaderArtifact& pixel_shader) {
    return prepare_request(scene, vertex_shader, pixel_shader, {}, nullptr);
}

Result<SceneViewportRequest>
make_scene_viewport_request(const RenderScene& scene, const ShaderArtifact& vertex_shader,
                            const ShaderArtifact& pixel_shader,
                            std::span<const SceneViewportCharacter> characters,
                            const ShaderArtifact& skinned_vertex_shader) {
    return prepare_request(scene, vertex_shader, pixel_shader, characters, &skinned_vertex_shader);
}

} // namespace shark::client

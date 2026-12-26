#include "inspector_widget.hpp"

#include <algorithm>
#include <array>
#include <imgui.h>
#include <string>

namespace shark::editor {
namespace {
template <std::size_t N> void copy_text(std::array<char, N>& buffer, std::string_view text) {
    const auto count = std::min(text.size(), N - 1);
    std::copy_n(text.data(), count, buffer.data());
    buffer[count] = '\0';
}
void show_error(const Error& error) {
    ImGui::TextColored({1, .55F, .43F, 1}, "%s", error.message.c_str());
    const auto code = error_code_name(error.code);
    ImGui::TextDisabled("%.*s", static_cast<int>(code.size()), code.data());
    if (!error.context.path.empty())
        ImGui::TextWrapped("%s", error.context.path.c_str());
    if (!error.context.entity_id.empty())
        ImGui::TextWrapped("Entity: %s", error.context.entity_id.c_str());
}
void field_label(const PropertySchema& property) {
    ImGui::TextUnformatted(property.display_name.c_str());
    if (property.unit == PropertyUnit::meters) {
        ImGui::SameLine();
        ImGui::TextDisabled("(meters)");
    } else if (property.unit == PropertyUnit::radians) {
        ImGui::SameLine();
        ImGui::TextDisabled("(radians)");
    } else if (property.unit == PropertyUnit::kilograms) {
        ImGui::SameLine();
        ImGui::TextDisabled("(kg)");
    }
    ImGui::SetNextItemWidth(-1);
}
bool vector_field(math::Vec3& value) {
    std::array<double, 3> input{value.x, value.y, value.z};
    if (!ImGui::InputScalarN("##value", ImGuiDataType_Double, input.data(), 3, nullptr, nullptr,
                             "%.9g"))
        return false;
    value = {input[0], input[1], input[2]};
    return true;
}

// An empty or partially typed clip UUID is a valid draft, but cannot form an AssetId.
struct AudioSourceDraft {
    std::string clip;
    double volume{1.0};
    bool looping{false};
    bool spatial{true};
    double min_distance{1.0};
    double max_distance{50.0};
    bool enabled{true};
    bool play_on_start{false};
    bool operator==(const AudioSourceDraft&) const = default;
};

bool edit_presence(bool present) {
    if (ImGui::SmallButton(present ? "Remove component from draft" : "Add component to draft"))
        return !present;
    return present;
}
template <typename T> bool edit_presence(std::optional<T>& component) {
    const bool present = edit_presence(component.has_value());
    if (present && !component)
        component.emplace();
    else if (!present)
        component.reset();
    return present;
}
} // namespace

struct InspectorWidget::Impl {
    InspectorPanel& panel;
    ScenePanel& scene;
    const decltype(component_schemas()) schemas{component_schemas()};
    std::optional<tools::AuthoringHistoryStatus> history;
    std::optional<SceneRevision> history_observation;
    std::optional<Error> history_error;
    std::optional<Error> error;
    std::string notice;
    std::optional<SceneSelection> loaded;
    std::array<char, maximum_name_bytes + 1> name{};
    std::array<char, 4097> script_source{};
    std::array<char, 37> asset{};
    std::array<char, 37> baseline_asset{};
    std::optional<MeshRenderer> original_mesh;
    bool mesh_present{false};
    std::uint32_t mesh_index{0};
    bool mesh_visible{true};
    std::optional<AudioSourceDraft> source;
    std::optional<AudioSourceDraft> baseline_source;

    Impl(InspectorPanel& inspector, ScenePanel& owner) : panel(inspector), scene(owner) {}

    bool mesh_changed() const noexcept {
        if (!loaded)
            return false;
        if (mesh_present != original_mesh.has_value())
            return true;
        if (!mesh_present)
            return false;
        return !original_mesh || std::string_view(asset.data()) != baseline_asset.data() ||
               mesh_index != original_mesh->mesh_index || mesh_visible != original_mesh->visible;
    }
    bool changed() const noexcept {
        return panel.dirty() || mesh_changed() || source != baseline_source;
    }
    void load_buffers() {
        source.reset();
        baseline_source.reset();
        if (!panel.draft()) {
            loaded.reset();
            original_mesh.reset();
            mesh_present = false;
            name.fill('\0');
            script_source.fill('\0');
            asset.fill('\0');
            baseline_asset.fill('\0');
            return;
        }
        const auto& draft = *panel.draft();
        loaded = draft.selection;
        copy_text(name, draft.name.value);
        copy_text(script_source, draft.script ? draft.script->source : "");
        original_mesh = draft.mesh_renderer;
        mesh_present = original_mesh.has_value();
        copy_text(asset, original_mesh ? original_mesh->asset.value().to_string() : "");
        baseline_asset = asset;
        mesh_index = original_mesh ? original_mesh->mesh_index : 0;
        mesh_visible = original_mesh ? original_mesh->visible : true;
        if (draft.audio_source) {
            const auto& value = *draft.audio_source;
            source = AudioSourceDraft{value.clip.value().to_string(),
                                      value.volume,
                                      value.looping,
                                      value.spatial,
                                      value.min_distance,
                                      value.max_distance,
                                      value.enabled,
                                      value.play_on_start};
            baseline_source = source;
        }
    }
    void reload() {
        const auto result = panel.refresh();
        if (!result) {
            error = result.error();
            return;
        }
        load_buffers();
        error.reset();
        notice.clear();
    }
    void read_history() {
        history_observation = scene.revision();
        const auto result = scene.history(scene.revision());
        if (!result) {
            history.reset();
            history_error = result.error();
        } else {
            history = result.value();
            history_error.reset();
        }
    }
    bool result(Result<SceneEditReceipt> receipt, bool inspector) {
        if (!receipt) {
            error = receipt.error();
            notice.clear();
            return false;
        }
        error = receipt.value().refresh_error;
        notice = receipt.value().changed ? "Scene updated" : "No change";
        if (inspector && !receipt.value().refresh_error)
            load_buffers();
        read_history();
        return receipt.value().changed;
    }
    bool apply() {
        if (!panel.draft())
            return false;
        if (mesh_present) {
            auto parsed = StableId::parse(asset.data());
            if (!parsed) {
                error = parsed.error();
                return false;
            }
            panel.draft()->mesh_renderer =
                MeshRenderer{AssetId{parsed.value()}, mesh_index, mesh_visible};
        } else {
            panel.draft()->mesh_renderer.reset();
        }
        if (source) {
            const auto parsed = StableId::parse(source->clip);
            if (!parsed) {
                error = parsed.error();
                error->context.path = "AudioSource.clip";
                return false;
            }
            panel.draft()->audio_source =
                AudioSource{AssetId{parsed.value()}, source->volume,       source->looping,
                            source->spatial,         source->min_distance, source->max_distance,
                            source->enabled,         source->play_on_start};
        } else {
            panel.draft()->audio_source.reset();
        }
        return result(panel.apply(), true);
    }
    void property(const PropertySchema& field, InspectorValues& draft) {
        ImGui::PushID(static_cast<int>(field.id));
        field_label(field);
        switch (field.id) {
        case PropertyId::name_value:
            if (ImGui::InputText("##value", name.data(), name.size()))
                draft.name.value = name.data();
            break;
        case PropertyId::transform_translation:
            vector_field(draft.transform.translation);
            break;
        case PropertyId::transform_rotation: {
            auto& rotation = draft.transform.rotation;
            std::array<double, 4> values{rotation.x, rotation.y, rotation.z, rotation.w};
            if (ImGui::InputScalarN("##value", ImGuiDataType_Double, values.data(), 4, nullptr,
                                    nullptr, "%.9g"))
                rotation = {values[3], values[0], values[1], values[2]};
            ImGui::TextDisabled("Quaternion x, y, z, w");
            break;
        }
        case PropertyId::transform_scale:
            vector_field(draft.transform.scale);
            ImGui::TextDisabled("Signed scale; each magnitude must be at least 1e-6");
            break;
        case PropertyId::camera_projection: {
            auto& camera = *draft.camera;
            const auto& options = std::get<EnumerationConstraints>(field.constraints).values;
            const auto value = static_cast<std::uint32_t>(camera.projection);
            const auto selected =
                std::find_if(options.begin(), options.end(),
                             [&](const auto& item) { return item.value == value; });
            if (ImGui::BeginCombo("##value",
                                  selected == options.end() ? "Unknown" : selected->key.c_str())) {
                for (const auto& option : options)
                    if (ImGui::Selectable(option.key.c_str(), option.value == value))
                        camera.projection = static_cast<CameraProjection>(option.value);
                ImGui::EndCombo();
            }
            break;
        }
        case PropertyId::camera_vertical_fov_radians:
            ImGui::InputDouble("##value", &draft.camera->vertical_fov_radians, 0, 0, "%.9g");
            break;
        case PropertyId::camera_orthographic_height:
            ImGui::InputDouble("##value", &draft.camera->orthographic_height, 0, 0, "%.9g");
            break;
        case PropertyId::camera_near_clip:
            ImGui::InputDouble("##value", &draft.camera->near_clip, 0, 0, "%.9g");
            break;
        case PropertyId::camera_far_clip:
            ImGui::InputDouble("##value", &draft.camera->far_clip, 0, 0, "%.9g");
            break;
        case PropertyId::rigid_body_motion:
        case PropertyId::rigid_body_shape: {
            auto& body = *draft.rigid_body;
            const auto value = field.id == PropertyId::rigid_body_motion
                                   ? static_cast<std::uint32_t>(body.motion)
                                   : static_cast<std::uint32_t>(body.shape);
            const auto& options = std::get<EnumerationConstraints>(field.constraints).values;
            const auto found =
                std::find_if(options.begin(), options.end(),
                             [&](const auto& option) { return option.value == value; });
            if (ImGui::BeginCombo("##value",
                                  found == options.end() ? "Unknown" : found->key.c_str())) {
                for (const auto& option : options)
                    if (ImGui::Selectable(option.key.c_str(), option.value == value)) {
                        if (field.id == PropertyId::rigid_body_motion)
                            body.motion = static_cast<BodyMotion>(option.value);
                        else
                            body.shape = static_cast<ColliderShape>(option.value);
                    }
                ImGui::EndCombo();
            }
            break;
        }
        case PropertyId::rigid_body_half_extents:
            vector_field(draft.rigid_body->half_extents);
            break;
        case PropertyId::rigid_body_radius:
            ImGui::InputDouble("##value", &draft.rigid_body->radius);
            break;
        case PropertyId::rigid_body_half_height:
            ImGui::InputDouble("##value", &draft.rigid_body->half_height);
            break;
        case PropertyId::rigid_body_mass:
            ImGui::InputDouble("##value", &draft.rigid_body->mass);
            break;
        case PropertyId::rigid_body_friction:
            ImGui::InputDouble("##value", &draft.rigid_body->friction);
            break;
        case PropertyId::rigid_body_restitution:
            ImGui::InputDouble("##value", &draft.rigid_body->restitution);
            break;
        case PropertyId::rigid_body_collision_layer:
            ImGui::InputScalar("##value", ImGuiDataType_U32, &draft.rigid_body->collision_layer);
            break;
        case PropertyId::rigid_body_collision_mask:
            ImGui::InputScalar("##value", ImGuiDataType_U32, &draft.rigid_body->collision_mask);
            break;
        case PropertyId::rigid_body_is_trigger:
            ImGui::Checkbox("##value", &draft.rigid_body->is_trigger);
            break;
        case PropertyId::mesh_renderer_asset:
            ImGui::InputText("##value", asset.data(), asset.size());
            break;
        case PropertyId::mesh_renderer_mesh_index:
            ImGui::InputScalar("##value", ImGuiDataType_U32, &mesh_index);
            break;
        case PropertyId::mesh_renderer_visible:
            ImGui::Checkbox("##value", &mesh_visible);
            break;
        case PropertyId::script_source:
            if (ImGui::InputText("##value", script_source.data(), script_source.size()))
                draft.script->source = script_source.data();
            break;
        case PropertyId::script_enabled:
            ImGui::Checkbox("##value", &draft.script->enabled);
            break;
        case PropertyId::audio_source_clip: {
            std::array<char, 128> clip{};
            copy_text(clip, source->clip);
            if (ImGui::InputText("##value", clip.data(), clip.size()))
                source->clip = clip.data();
            break;
        }
        case PropertyId::audio_source_volume:
            ImGui::InputDouble("##value", &source->volume, 0, 0, "%.9g");
            break;
        case PropertyId::audio_source_looping:
            ImGui::Checkbox("##value", &source->looping);
            break;
        case PropertyId::audio_source_spatial:
            ImGui::Checkbox("##value", &source->spatial);
            break;
        case PropertyId::audio_source_min_distance:
            ImGui::InputDouble("##value", &source->min_distance, 0, 0, "%.9g");
            break;
        case PropertyId::audio_source_max_distance:
            ImGui::InputDouble("##value", &source->max_distance, 0, 0, "%.9g");
            break;
        case PropertyId::audio_source_enabled:
            ImGui::Checkbox("##value", &source->enabled);
            break;
        case PropertyId::audio_source_play_on_start:
            ImGui::Checkbox("##value", &source->play_on_start);
            break;
        case PropertyId::audio_listener_enabled:
            ImGui::Checkbox("##value", &draft.audio_listener->enabled);
            break;
        }
        ImGui::PopID();
    }
    bool component_present(ComponentSchemaId id, InspectorValues& draft) {
        switch (id) {
        case ComponentSchemaId::name:
        case ComponentSchemaId::transform:
            return true;
        case ComponentSchemaId::camera:
            return edit_presence(draft.camera);
        case ComponentSchemaId::mesh_renderer:
            mesh_present = edit_presence(mesh_present);
            return mesh_present;
        case ComponentSchemaId::rigid_body:
            return edit_presence(draft.rigid_body);
        case ComponentSchemaId::script: {
            const bool added = !draft.script;
            if (!edit_presence(draft.script))
                return false;
            if (added)
                copy_text(script_source, draft.script->source);
            return true;
        }
        case ComponentSchemaId::audio_source:
            return edit_presence(source);
        case ComponentSchemaId::audio_listener:
            return edit_presence(draft.audio_listener);
        }
        return false;
    }
    void components() {
        auto& draft = *panel.draft();
        for (const auto& schema : schemas) {
            ImGui::PushID(static_cast<int>(schema.id));
            if (ImGui::CollapsingHeader(schema.display_name.c_str(),
                                        ImGuiTreeNodeFlags_DefaultOpen)) {
                const bool present = schema.required || component_present(schema.id, draft);
                if (present)
                    for (const auto& field : schema.properties)
                        property(field, draft);
                if (present && schema.id == ComponentSchemaId::camera)
                    ImGui::TextWrapped("Both projection modes' fields must be valid. Far clip must "
                                       "exceed near clip.");
                if (present && schema.id == ComponentSchemaId::rigid_body)
                    ImGui::TextWrapped(
                        "Bodies require a root and positive uniform scale. Capsule half height "
                        "excludes end caps. Both masks must include the other layer (0-15); "
                        "triggers detect without response. Play uses a separate runtime copy.");
                if (present && schema.id == ComponentSchemaId::mesh_renderer)
                    ImGui::TextWrapped("Supply an existing asset UUID. This reference does not "
                                       "import or resolve content.");
                if (present && schema.id == ComponentSchemaId::script)
                    ImGui::TextWrapped("Project script reference. Play runs the saved source on a "
                                       "frozen preview copy.");
                if (present && schema.id == ComponentSchemaId::audio_source)
                    ImGui::TextWrapped("Enter a clip asset UUID. Volume ranges from 0 to 1. "
                                       "Maximum distance must exceed minimum distance.");
            }
            ImGui::PopID();
        }
    }
    bool draw(bool blocked) {
        bool mutated = false;
        ImGui::TextUnformatted("INSPECTOR AND HISTORY");
        if (!history_observation || *history_observation != scene.revision())
            read_history();
        ImGui::BeginDisabled(blocked || scene.needs_reconciliation());
        if (ImGui::Button("Refresh history"))
            read_history();
        const bool can_move = history && scene.current() && history->synchronized;
        ImGui::BeginDisabled(!can_move || !history->next_undo);
        if (ImGui::Button("Undo"))
            mutated = result(scene.undo(history->next_undo->ticket, history->revision), false);
        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::BeginDisabled(!history || !scene.current() || !history->synchronized ||
                             !history->next_redo);
        if (ImGui::Button("Redo"))
            mutated =
                result(scene.redo(history->next_redo->ticket, history->revision), false) || mutated;
        ImGui::EndDisabled();
        if (history) {
            ImGui::SameLine();
            ImGui::TextDisabled("%zu undo / %zu redo", history->undo_entries,
                                history->redo_entries);
            if (!history->synchronized)
                ImGui::TextWrapped("History conflicts with the current scene. Reconcile through "
                                   "the shared owner before editing.");
        }
        if (history_error)
            show_error(*history_error);
        ImGui::Separator();
        if (!loaded && panel.draft())
            load_buffers();
        ImGui::BeginDisabled(!scene.selection() || !scene.current());
        if (ImGui::Button(panel.draft() ? "Reload selection / discard draft" : "Inspect selection"))
            reload();
        ImGui::EndDisabled();
        if (panel.draft()) {
            ImGui::TextWrapped("Entity: %s",
                               panel.draft()->selection.id.value().to_string().c_str());
            if (panel.stale())
                ImGui::TextWrapped("Selection or scene revision changed. Draft is retained; reload "
                                   "explicitly before applying.");
            if (changed())
                ImGui::TextColored({1, .73F, .34F, 1}, "Unapplied inspector edits");
            ImGui::TextWrapped("Apply commits all component changes together. Save scene saves "
                               "applied changes only.");
            ImGui::BeginDisabled(panel.stale());
            ImGui::BeginDisabled(!changed());
            if (ImGui::Button("Apply changes"))
                mutated = apply() || mutated;
            ImGui::EndDisabled();
            components();
            ImGui::EndDisabled();
        } else {
            ImGui::TextWrapped("Select an entity in the hierarchy, then inspect it.");
        }
        ImGui::EndDisabled();
        if (error)
            show_error(*error);
        if (!notice.empty())
            ImGui::TextWrapped("%s", notice.c_str());
        return mutated;
    }
};

InspectorWidget::InspectorWidget(InspectorPanel& panel, ScenePanel& scene)
    : impl_(std::make_unique<Impl>(panel, scene)) {}
InspectorWidget::~InspectorWidget() = default;
bool InspectorWidget::draw(bool blocked) {
    return impl_->draw(blocked);
}
bool InspectorWidget::has_changes() const noexcept {
    return impl_->changed();
}
void InspectorWidget::discard_draft() noexcept {
    impl_->panel.discard();
    impl_->load_buffers();
    impl_->error.reset();
    impl_->notice.clear();
}

} // namespace shark::editor

#include "../editor/gizmo_widget.hpp"
#include "../editor/gui_adapter.hpp"
#include "../editor/viewport_gizmo.hpp"
#include "../editor/workspace_panel.hpp"
#include "gpu_shader_fixture.hpp"

#include <shark/tools/project_files.hpp>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <imgui.h>
#include <imgui_internal.h>
#include <nlohmann/json.hpp>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <numbers>
#include <string_view>

namespace {
using namespace shark;
using namespace shark::editor;
using namespace shark::tools;
using namespace shark::client;

template <typename T> T take(Result<T> result) {
    INFO((result ? std::string{} : result.error().message));
    INFO((result ? std::string{} : result.error().context.operation));
    REQUIRE(result);
    return std::move(result).value();
}
void accepted(Result<void> result) {
    REQUIRE(result);
}
void accepted(InputEventResult result) {
    REQUIRE(result == InputEventResult::accepted);
}
StableId stable(std::string_view text) {
    return take(StableId::parse(text));
}

struct ProjectFixture {
    std::filesystem::path root = std::filesystem::temp_directory_path() /
                                 ("shark-gizmo-gui-" + take(generate_stable_id()).to_string());
    AuthoredEntityId camera{stable("17c00000-0000-4000-8000-000000000001")};
    AuthoredEntityId entity{stable("17c00000-0000-4000-8000-000000000002")};
    AuthoredEntityId other{stable("17c00000-0000-4000-8000-000000000003")};
    ProjectFixture() {
        REQUIRE(std::filesystem::create_directory(root));
        auto files = take(ProjectFiles::open(root));
        ProjectDocument project{ProjectId{stable("17c00000-0000-4000-8000-000000000004")},
                                WorldId{stable("17c00000-0000-4000-8000-000000000005")},
                                {"Gizmo GUI"},
                                SceneId{stable("17c00000-0000-4000-8000-000000000006")},
                                {{SceneId{stable("17c00000-0000-4000-8000-000000000006")},
                                  take(ProjectPath::parse("Scene.sharkscene"))}}};
        SceneDocument scene{project.project, project.startup_scene, {}, {}};
        SourceEntity view{camera, {}, {"View"}};
        view.camera = Camera{CameraProjection::orthographic, 1, 8, 1, 10};
        scene.entities.push_back(view);
        SourceEntity selected{entity, {}, {"Selected"}};
        selected.transform.translation = {0, 0, -4};
        selected.mesh_renderer = MeshRenderer{builtin_cube_asset_id()};
        scene.entities.push_back(selected);
        scene.entities.push_back(SourceEntity{other, {}, {"Other"}});
        static_cast<void>(take(files->write_scene(project, scene, {})));
        static_cast<void>(take(
            files->write_project(take(ProjectPath::parse("Project.sharkproject")), project, {})));
    }
    ~ProjectFixture() {
        std::error_code ignored;
        std::filesystem::remove_all(root, ignored);
    }
};
struct Workspace {
    ProjectFixture fixture;
    std::unique_ptr<ProjectSession> session{
        take(ProjectSession::create(fixture.root, "Project.sharkproject"))};
    ScenePanel panel{*session};
    GizmoWidget widget{panel};
    InputState input;
    Workspace() {
        accepted(panel.refresh());
        accepted(panel.select(fixture.entity));
        accepted(input.on_focus(true));
        accepted(input.on_cursor(340, 260));
    }
    AuthoringViewportRequest request() const {
        AuthoringViewportRequest result{fixture.camera, panel.revision()};
        result.viewport = {640, 360};
        result.target = {"windows-client", AssetAudience::client};
        return result;
    }
    RenderScene snapshot() {
        return take(session->viewport_snapshot(request()));
    }
};

class HeadlessGui {
  public:
    HeadlessGui() : previous_(ImGui::GetCurrentContext()), context_(ImGui::CreateContext()) {
        REQUIRE(context_);
        ImGui::SetCurrentContext(context_);
        auto& io = ImGui::GetIO();
        io.IniFilename = nullptr;
        io.LogFilename = nullptr;
        unsigned char* pixels = nullptr;
        int width = 0;
        int height = 0;
        io.Fonts->GetTexDataAsRGBA32(&pixels, &width, &height);
        REQUIRE(pixels);
        io.Fonts->SetTexID(static_cast<ImTextureID>(1));
    }
    ~HeadlessGui() {
        ImGui::DestroyContext(context_);
        ImGui::SetCurrentContext(previous_);
    }
    GizmoFrameResult draw(Workspace& work, const RenderScene& scene, bool blocked = false,
                          const GizmoPreviewValidator& validate = {}) {
        GraphicsWindowFrame frame;
        frame.state.content = {1200, 800};
        frame.state.framebuffer = {2400, 1200};
        frame.input = work.input.capture();
        feed_gui_input(frame, 1.0F / 60.0F);
        ImGui::NewFrame();
        ImGui::SetNextWindowPos({80, 60});
        ImGui::SetNextWindowSize({1000, 700});
        ImGui::Begin("Gizmo fixture", nullptr,
                     ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings);
        work.widget.controls(blocked);
        ImGui::SetCursorScreenPos(image_position);
        const auto scale = ImGui::GetIO().DisplayFramebufferScale;
        ImGui::Image(static_cast<ImTextureID>(2), {640.0F / scale.x, 360.0F / scale.y});
        const auto minimum = ImGui::GetItemRectMin();
        const auto maximum = ImGui::GetItemRectMax();
        rectangle = {minimum.x, minimum.y, maximum.x - minimum.x, maximum.y - minimum.y};
        auto result = work.widget.overlay(frame.input, rectangle, scene, ImGui::IsItemHovered(),
                                          blocked, validate);
        ImGui::End();
        ImGui::Render();
        const auto& vertex = shark::test::shaders::scene_vs_words;
        const auto& pixel = shark::test::shaders::scene_ps_words;
        const auto viewport = take(make_scene_viewport_request(
            scene, {ShaderStage::vertex, "vsScene", {vertex.begin(), vertex.end()}},
            {ShaderStage::pixel, "psScene", {pixel.begin(), pixel.end()}}));
        const auto captured =
            take(capture_gui_draw(*ImGui::GetDrawData(), {2400, 1200}, &viewport));
        CHECK_FALSE(captured.draws.empty());
        return result;
    }
    void warm(Workspace& work, const RenderScene& scene) {
        static_cast<void>(draw(work, scene));
        static_cast<void>(draw(work, scene));
        CHECK(rectangle.x == 180);
        CHECK(rectangle.y == 140);
        CHECK(rectangle.width == 320);
        CHECK(rectangle.height == 240);
    }
    ViewportRectangle rectangle;
    ImVec2 image_position{180, 140};

  private:
    ImGuiContext* previous_;
    ImGuiContext* context_;
};

void press(Workspace& work, double x = 380, double y = 260) {
    accepted(work.input.on_cursor(x, y));
    accepted(work.input.on_mouse_button(MouseButton::left, ButtonAction::press));
}
} // namespace

TEST_CASE("Gizmo widget consumes image handles and commits one snapped undo group",
          "[editor-gui]") {
    Workspace work;
    accepted(work.widget.configure(TransformOperation::translate, TransformSpace::world,
                                   {.translation = 1}));
    const auto revision = work.panel.revision();
    const auto scene = work.snapshot();
    HeadlessGui gui;
    accepted(work.input.on_cursor(50, 50));
    gui.warm(work, scene);
    std::size_t previews = 0;
    const GizmoPreviewValidator validate = [&](const AuthoringTransformPreview& preview) {
        auto request = work.request();
        request.transform_preview = preview;
        const auto snapshot = work.session->viewport_snapshot(request);
        if (!snapshot)
            return Result<void>{snapshot.error()};
        CHECK(snapshot.value().revision() == revision);
        REQUIRE(snapshot.value().transform_preview());
        CHECK(snapshot.value().transform_preview()->local == preview.local);
        REQUIRE(snapshot.value().records().size() == 1);
        CHECK(transform_matrices_equivalent(snapshot.value().records()[0].world_matrix,
                                            take(transform_matrix(preview.local))));
        CHECK_FALSE(work.session->state().dirty);
        CHECK(take(work.panel.history(revision)).undo_entries == 0);
        ++previews;
        return Result<void>{};
    };
    // Enter and press in the same frame, after the previous up frame outside
    // the image. A genuine fresh press must not require an extra hovered frame.
    press(work);
    auto result = gui.draw(work, scene, false, validate);
    REQUIRE(result.consumed);
    REQUIRE_FALSE(result.error);
    CHECK(result.trace.reason == "gesture_started");
    CHECK(result.trace.hit == 0);
    CHECK(result.trace.pivot.has_value());
    CHECK(result.trace.tips[0].has_value());
    REQUIRE(work.widget.preview());
    accepted(work.input.on_cursor(402.5, 260));
    result = gui.draw(work, scene, false, validate);
    REQUIRE_FALSE(result.error);
    CHECK(work.widget.preview()->local.translation.x == Catch::Approx(1));
    accepted(work.input.on_cursor(425, 260));
    result = gui.draw(work, scene, false, validate);
    REQUIRE_FALSE(result.error);
    CHECK(work.widget.preview()->local.translation.x == Catch::Approx(2));
    CHECK(work.panel.revision() == revision);
    accepted(work.input.on_mouse_button(MouseButton::left, ButtonAction::release));
    result = gui.draw(work, scene, false, validate);
    REQUIRE(result.consumed);
    REQUIRE(result.receipt);
    CHECK(result.trace.reason == "gesture_released");
    CHECK(result.receipt->changed);
    CHECK(previews == 4);
    CHECK_FALSE(work.widget.preview());
    CHECK_FALSE(work.widget.has_changes());
    const auto after = take(work.panel.inspect(work.fixture.entity, work.panel.revision()));
    CHECK(after.transform.translation.x == Catch::Approx(2));
    CHECK(after.transform.translation.y == 0);
    CHECK(after.transform.translation.z == -4);
    const auto history = take(work.panel.history(work.panel.revision()));
    REQUIRE(history.next_undo);
    CHECK(history.undo_entries == 1);
    CHECK(history.next_undo->command_count == 1);
    static_cast<void>(take(work.panel.undo(history.next_undo->ticket, history.revision)));
    CHECK(take(work.panel.inspect(work.fixture.entity, work.panel.revision()))
              .transform.translation.x == 0);
}

TEST_CASE("Gizmo fast input uses owned endpoints and never invents a press", "[editor-gui]") {
    Workspace work;
    accepted(work.widget.configure(TransformOperation::translate, TransformSpace::world,
                                   {.translation = 1}));
    const auto revision = work.panel.revision();
    const auto scene = work.snapshot();
    HeadlessGui gui;
    gui.warm(work, scene);
    bool complete = false, post_release_motion = false, ambiguous = false, missing = false,
         focus_lost = false;
    std::optional<MouseButton> navigation_button;
    bool navigation_release_only = false, navigation_held = false, auxiliary_only = false;
    SECTION("Motion before the first held capture still begins at the original handle") {}
    SECTION("A complete press motion release commits exactly once") {
        complete = true;
    }
    SECTION("Later cursor motion cannot replace the release endpoint") {
        complete = true;
        post_release_motion = true;
    }
    SECTION("Release repress cannot merge distinct gestures") {
        ambiguous = true;
    }
    SECTION("A cursor observed after the press cannot invent its origin") {
        missing = true;
    }
    SECTION("Focus cancellation dominates a complete quick gesture") {
        complete = true;
        focus_lost = true;
    }
    SECTION("A complete right cycle cancels a complete left gesture") {
        complete = true;
        navigation_button = MouseButton::right;
    }
    SECTION("A complete middle cycle cancels a complete left gesture") {
        complete = true;
        navigation_button = MouseButton::middle;
    }
    SECTION("A complete auxiliary cycle cancels a complete left gesture") {
        complete = true;
        navigation_button = MouseButton::button_4;
    }
    SECTION("An auxiliary cycle alone is not consumed as a gizmo gesture") {
        navigation_button = MouseButton::button_4;
        auxiliary_only = true;
    }
    SECTION("An earlier right hold releasing with the left gesture cancels it") {
        complete = true;
        navigation_button = MouseButton::right;
        navigation_release_only = true;
    }
    SECTION("A middle hold cancels and consumes a complete left gesture") {
        complete = true;
        navigation_button = MouseButton::middle;
        navigation_held = true;
    }
    if (navigation_release_only) {
        accepted(work.input.on_mouse_button(*navigation_button, ButtonAction::press));
        static_cast<void>(work.input.capture());
    }
    if (missing) {
        accepted(work.input.on_focus(false));
        static_cast<void>(work.input.capture());
        accepted(work.input.on_focus(true));
        static_cast<void>(work.input.capture());
        accepted(work.input.on_mouse_button(MouseButton::left, ButtonAction::press));
    } else if (!auxiliary_only)
        press(work, 380, 260);
    accepted(work.input.on_cursor(425, 260));
    if (complete || ambiguous)
        accepted(work.input.on_mouse_button(MouseButton::left, ButtonAction::release));
    if (post_release_motion)
        accepted(work.input.on_cursor(480, 350));
    if (ambiguous)
        accepted(work.input.on_mouse_button(MouseButton::left, ButtonAction::press));
    if (focus_lost) {
        accepted(work.input.on_focus(false));
        accepted(work.input.on_focus(true));
        accepted(work.input.on_cursor(425, 260));
    }
    if (navigation_button) {
        if (!navigation_release_only)
            accepted(work.input.on_mouse_button(*navigation_button, ButtonAction::press));
        if (!navigation_held)
            accepted(work.input.on_mouse_button(*navigation_button, ButtonAction::release));
    }
    auto result = gui.draw(work, scene);
    if (ambiguous || missing || focus_lost || navigation_button) {
        if (navigation_button)
            CHECK(result.consumed == !auxiliary_only);
        CHECK_FALSE(result.receipt);
        CHECK_FALSE(work.widget.has_changes());
        CHECK_FALSE(work.widget.preview());
        CHECK_FALSE(work.session->state().dirty);
        CHECK(work.panel.revision() == revision);
        CHECK(take(work.panel.history(revision)).undo_entries == 0);
        accepted(work.input.on_cursor(430, 260));
        CHECK_FALSE(gui.draw(work, scene).receipt);
        CHECK_FALSE(work.widget.preview());
        return;
    }
    REQUIRE(result.consumed);
    REQUIRE_FALSE(result.error);
    if (!complete) {
        REQUIRE(work.widget.preview());
        CHECK(work.widget.preview()->local.translation.x == 2);
        CHECK_FALSE(work.session->state().dirty);
        accepted(work.input.on_mouse_button(MouseButton::left, ButtonAction::release));
        result = gui.draw(work, scene);
    }
    REQUIRE(result.receipt);
    CHECK(result.receipt->changed);
    CHECK_FALSE(work.widget.has_changes());
    CHECK(take(work.panel.inspect(work.fixture.entity, work.panel.revision()))
              .transform.translation.x == 2);
    const auto history = take(work.panel.history(work.panel.revision()));
    CHECK(history.undo_entries == 1);
    REQUIRE(history.next_undo);
    CHECK(history.next_undo->command_count == 1);
    static_cast<void>(take(work.panel.undo(history.next_undo->ticket, history.revision)));
    CHECK(take(work.panel.inspect(work.fixture.entity, work.panel.revision()))
              .transform.translation.x == 0);
}

TEST_CASE("Gizmo widget cancellation never resumes a held gesture or writes a preview",
          "[editor-gui]") {
    Workspace work;
    accepted(work.widget.configure(TransformOperation::translate, TransformSpace::local));
    const auto scene = work.snapshot();
    const auto revision = work.panel.revision();
    HeadlessGui gui;
    gui.warm(work, scene);
    press(work);
    REQUIRE(gui.draw(work, scene).consumed);
    accepted(work.input.on_cursor(425, 260));
    REQUIRE(gui.draw(work, scene).consumed);
    REQUIRE(work.widget.preview());
    bool blocked = false;
    bool repress = false;
    std::optional<RenderScene> changed_camera;
    SECTION("Escape") {
        accepted(work.input.on_key(Key::escape, ButtonAction::press));
    }
    SECTION("Focus loss") {
        accepted(work.input.on_focus(false));
    }
    SECTION("Modal or text ownership") {
        blocked = true;
    }
    SECTION("Selection away and back") {
        accepted(work.panel.select(work.fixture.other));
        accepted(work.panel.select(work.fixture.entity));
    }
    SECTION("Explicit tab image or close cancellation") {
        work.widget.cancel();
    }
    SECTION("Release and repress between snapshots") {
        accepted(work.input.on_mouse_button(MouseButton::left, ButtonAction::release));
        accepted(work.input.on_mouse_button(MouseButton::left, ButtonAction::press));
        repress = true;
    }
    SECTION("Image relocation") {
        gui.image_position.x += 10;
    }
    SECTION("Display camera changes") {
        auto request = work.request();
        request.view_camera =
            RenderViewCamera{Camera{CameraProjection::orthographic, 1, 9, 1, 10}, math::Mat4{1}};
        changed_camera = take(work.session->viewport_snapshot(request));
    }
    const auto cancelled = gui.draw(work, changed_camera ? *changed_camera : scene, blocked);
    if (repress)
        CHECK(cancelled.consumed);
    CHECK_FALSE(cancelled.receipt);
    CHECK_FALSE(work.widget.preview());
    CHECK_FALSE(work.widget.has_changes());
    CHECK(work.panel.revision() == revision);
    CHECK_FALSE(work.session->state().dirty);
    CHECK(take(work.panel.history(revision)).undo_entries == 0);
    // A held button with no fresh press cannot recreate the discarded intent.
    accepted(work.input.on_focus(true));
    accepted(work.input.on_cursor(430, 260));
    const auto continued = gui.draw(work, scene);
    CHECK_FALSE(continued.receipt);
    CHECK_FALSE(work.widget.preview());
    if (repress) {
        accepted(work.input.on_mouse_button(MouseButton::left, ButtonAction::release));
        CHECK_FALSE(gui.draw(work, scene).receipt);
        press(work);
        const auto restarted = gui.draw(work, scene);
        CHECK(restarted.consumed);
        CHECK_FALSE(restarted.error);
        REQUIRE(work.widget.preview());
        work.widget.cancel();
        CHECK(take(work.panel.history(revision)).undo_entries == 0);
    }
}

TEST_CASE("Gizmo widget rotation rings and scale handles use the shared transform path",
          "[editor-gui]") {
    Workspace work;
    HeadlessGui gui;
    const auto scene = work.snapshot();
    auto operation = TransformOperation::scale;
    tools::TransformSnap snap;
    SECTION("World rotation with degree-equivalent snapping") {
        operation = TransformOperation::rotate;
        snap.rotation_radians = std::numbers::pi / 12;
    }
    SECTION("Local signed scale") {
        snap.scale = .5;
    }
    accepted(work.widget.configure(operation, TransformSpace::local, snap));
    gui.warm(work, scene);
    const auto observation = take(work.panel.observe_transform(*work.panel.selection()));
    const auto geometry = take(
        make_viewport_gizmo(scene, observation, operation, TransformSpace::local, gui.rectangle));
    const auto axis = operation == TransformOperation::rotate ? std::size_t{2} : std::size_t{0};
    REQUIRE(geometry.axes()[axis].visible);
    const auto start =
        geometry.axes()[axis].points[operation == TransformOperation::rotate ? 0 : 1];
    press(work, start.x, start.y);
    REQUIRE_FALSE(gui.draw(work, scene).error);
    if (operation == TransformOperation::rotate) {
        const auto end = geometry.axes()[axis].points[16];
        accepted(work.input.on_cursor(end.x, end.y));
    } else {
        // Two handle lengths back gives a cumulative factor of -1, retaining
        // supported reflection rather than clamping scale to positive values.
        accepted(work.input.on_cursor(start.x - 2 * (start.x - geometry.pivot().x), start.y));
    }
    REQUIRE_FALSE(gui.draw(work, scene).error);
    accepted(work.input.on_mouse_button(MouseButton::left, ButtonAction::release));
    const auto result = gui.draw(work, scene);
    REQUIRE(result.receipt);
    const auto transform =
        take(work.panel.inspect(work.fixture.entity, work.panel.revision())).transform;
    if (operation == TransformOperation::rotate) {
        const auto matrix = take(transform_matrix(transform));
        CHECK(matrix[0][0] == Catch::Approx(0).margin(1e-10));
        CHECK(matrix[0][1] == Catch::Approx(1));
        CHECK(matrix[1][0] == Catch::Approx(-1));
    } else {
        CHECK(transform.scale.x == Catch::Approx(-1));
        CHECK(transform.scale.y == 1);
        CHECK(transform.scale.z == 1);
    }
    CHECK(transform.translation.z == -4);
    CHECK(take(work.panel.history(work.panel.revision())).undo_entries == 1);
}

TEST_CASE("Gizmo widget render rejection and mode changes cannot commit an older candidate",
          "[editor-gui]") {
    Workspace work;
    accepted(work.widget.configure(TransformOperation::translate, TransformSpace::world));
    const auto scene = work.snapshot();
    const auto revision = work.panel.revision();
    HeadlessGui gui;
    gui.warm(work, scene);
    press(work);
    REQUIRE_FALSE(gui.draw(work, scene).error);
    accepted(work.input.on_cursor(425, 260));
    REQUIRE_FALSE(gui.draw(work, scene).error);
    REQUIRE(work.widget.preview());
    SECTION("Rejected render validation at release") {
        accepted(work.input.on_mouse_button(MouseButton::left, ButtonAction::release));
        const auto result = gui.draw(work, scene, false, [](const AuthoringTransformPreview&) {
            return Result<void>{Error{ErrorCode::invalid_argument,
                                      "Render candidate rejected",
                                      {.operation = "test.gizmo.render"}}};
        });
        CHECK(result.consumed);
        REQUIRE(result.error);
        CHECK(result.error->context.operation == "test.gizmo.render");
        CHECK_FALSE(result.receipt);
    }
    SECTION("Changing tool discards the previous gesture") {
        accepted(work.widget.configure(TransformOperation::scale, TransformSpace::local));
        accepted(work.input.on_mouse_button(MouseButton::left, ButtonAction::release));
        CHECK_FALSE(gui.draw(work, scene).receipt);
    }
    CHECK_FALSE(work.widget.preview());
    CHECK_FALSE(work.widget.has_changes());
    CHECK(work.panel.revision() == revision);
    CHECK_FALSE(work.session->state().dirty);
    CHECK(take(work.panel.history(revision)).undo_entries == 0);
}

TEST_CASE("Gizmo scale gestures cross rejected snapped zero without committing an older pose",
          "[editor-gui]") {
    Workspace work;
    accepted(
        work.widget.configure(TransformOperation::scale, TransformSpace::local, {.scale = .5}));
    const auto scene = work.snapshot();
    const auto revision = work.panel.revision();
    const auto initial = take(work.panel.inspect(work.fixture.entity, revision)).transform;
    const auto source_bytes = [&] {
        std::ifstream source{work.fixture.root / "Scene.sharkscene", std::ios::binary};
        REQUIRE(source);
        return std::string{std::istreambuf_iterator<char>{source}, {}};
    };
    const auto saved_source = source_bytes();
    HeadlessGui gui;
    gui.warm(work, scene);
    const auto observed = take(work.panel.observe_transform(*work.panel.selection()));
    const auto geometry = take(make_viewport_gizmo(scene, observed, TransformOperation::scale,
                                                   TransformSpace::local, gui.rectangle));
    REQUIRE(geometry.axes()[0].visible);
    const auto tip = geometry.axes()[0].points[1];
    const auto shaft = tip.x - geometry.pivot().x;
    REQUIRE(shaft > 0);
    std::size_t previews = 0;
    const GizmoPreviewValidator validate = [&](const AuthoringTransformPreview& preview) {
        auto request = work.request();
        request.transform_preview = preview;
        const auto captured = work.session->viewport_snapshot(request);
        if (!captured)
            return Result<void>{captured.error()};
        REQUIRE(captured.value().transform_preview());
        CHECK(captured.value().transform_preview()->local == preview.local);
        ++previews;
        return Result<void>{};
    };
    press(work, tip.x, tip.y);
    REQUIRE_FALSE(gui.draw(work, scene, false, validate).error);
    accepted(work.input.on_cursor(tip.x + .5 * shaft, tip.y));
    REQUIRE_FALSE(gui.draw(work, scene, false, validate).error);
    REQUIRE(work.widget.preview());
    CHECK(work.widget.preview()->local.scale.x == Catch::Approx(1.5));
    CHECK(previews == 2);

    // This is a separate captured position in the zero snap interval, not a
    // pointer jump from positive directly to negative scale.
    accepted(work.input.on_cursor(geometry.pivot().x, tip.y));
    const auto invalid = gui.draw(work, scene, false, validate);
    CHECK(invalid.consumed);
    REQUIRE(invalid.error);
    CHECK(invalid.error->code == ErrorCode::invalid_argument);
    CHECK_FALSE(invalid.receipt);
    CHECK_FALSE(work.widget.preview());
    CHECK(work.widget.has_changes());
    CHECK(previews == 2);
    CHECK(work.panel.revision() == revision);
    CHECK_FALSE(work.session->state().dirty);
    CHECK(take(work.panel.inspect(work.fixture.entity, revision)).transform == initial);
    CHECK(take(work.panel.history(revision)).undo_entries == 0);
    CHECK(source_bytes() == saved_source);

    SECTION("Corrected negative scale commits one group and undoes once") {
        accepted(work.input.on_cursor(tip.x - 3 * shaft, tip.y));
        REQUIRE_FALSE(gui.draw(work, scene, false, validate).error);
        REQUIRE(work.widget.preview());
        CHECK(work.widget.preview()->local.scale.x == Catch::Approx(-2));
        accepted(work.input.on_mouse_button(MouseButton::left, ButtonAction::release));
        const auto committed = gui.draw(work, scene, false, validate);
        REQUIRE_FALSE(committed.error);
        REQUIRE(committed.receipt);
        CHECK(committed.receipt->changed);
        CHECK_FALSE(work.widget.has_changes());
        CHECK_FALSE(work.widget.preview());
        CHECK(previews == 4);
        const auto transform =
            take(work.panel.inspect(work.fixture.entity, work.panel.revision())).transform;
        CHECK(transform.translation == initial.translation);
        CHECK(transform.rotation == initial.rotation);
        CHECK((transform.scale == math::Vec3{-2, 1, 1}));
        const auto history = take(work.panel.history(work.panel.revision()));
        REQUIRE(history.next_undo);
        CHECK(history.undo_entries == 1);
        CHECK(history.next_undo->command_count == 1);
        static_cast<void>(take(work.panel.undo(history.next_undo->ticket, history.revision)));
        CHECK(take(work.panel.inspect(work.fixture.entity, work.panel.revision())).transform ==
              initial);
    }
    SECTION("Releasing invalid scale rejects without the prior positive candidate") {
        accepted(work.input.on_mouse_button(MouseButton::left, ButtonAction::release));
        const auto released = gui.draw(work, scene, false, validate);
        CHECK(released.consumed);
        REQUIRE(released.error);
        CHECK(released.error->code == ErrorCode::invalid_argument);
        CHECK_FALSE(released.receipt);
        CHECK_FALSE(work.widget.has_changes());
        CHECK_FALSE(work.widget.preview());
        CHECK(work.panel.revision() == revision);
        CHECK_FALSE(work.session->state().dirty);
        CHECK(take(work.panel.inspect(work.fixture.entity, revision)).transform == initial);
        CHECK(take(work.panel.history(revision)).undo_entries == 0);
        CHECK(previews == 2);
    }
    CHECK(source_bytes() == saved_source);
}

TEST_CASE("Physics workspace controls submit bounded preview overlays and queries",
          "[editor-gui]") {
    using namespace shark;
    using namespace shark::editor;
    using namespace shark::tools;
    using namespace shark::client;
    // Exercise the actual WorkspacePanel and ImGui draw list, without a native window or GPU.
    const auto root = std::filesystem::temp_directory_path() /
                      ("shark-physics-gui-" + take(generate_stable_id()).to_string());
    REQUIRE(std::filesystem::create_directory(root));
    struct Cleanup {
        std::filesystem::path root;
        ~Cleanup() {
            std::error_code ignored;
            std::filesystem::remove_all(root, ignored);
        }
    } cleanup{root};
    const AuthoredEntityId camera{stable("20d00000-0000-4000-8000-000000000001")};
    const AuthoredEntityId actor{stable("20d00000-0000-4000-8000-000000000002")};
    {
        auto files = take(ProjectFiles::open(root));
        ProjectDocument project{ProjectId{stable("20d00000-0000-4000-8000-000000000003")},
                                WorldId{stable("20d00000-0000-4000-8000-000000000004")},
                                {"Physics GUI"},
                                SceneId{stable("20d00000-0000-4000-8000-000000000005")},
                                {{SceneId{stable("20d00000-0000-4000-8000-000000000005")},
                                  take(ProjectPath::parse("Scene.sharkscene"))}}};
        SceneDocument scene{project.project, project.startup_scene, {}, {}};
        SourceEntity view{camera, {}, {"View"}};
        view.camera = Camera{CameraProjection::orthographic, 1, 8, 1, 20};
        scene.entities.push_back(view);
        SourceEntity body{actor, {}, {"Physics actor"}};
        body.transform.translation = {0, 0, -4};
        body.rigid_body = RigidBody{};
        body.rigid_body->motion = BodyMotion::dynamic_body;
        body.mesh_renderer = MeshRenderer{builtin_cube_asset_id()};
        body.script = Script{"scripts/main.lua", true};
        REQUIRE(std::filesystem::create_directory(root / "scripts"));
        static_cast<void>(
            take(files->write_text(take(ProjectPath::parse("scripts/main.lua")), R"lua(
            function on_fixed_update()
                local forward = shark.input.action("move.forward")
                local primary = shark.input.action("primary")
                local jump = shark.input.action("jump")
                shark.log.info(jump.pressed and "jump" or primary.held and "primary" or forward.pressed and "press"
                    or forward.held and "held" or forward.released and "release" or "idle")
            end
        )lua",
                                   {})));
        scene.entities.push_back(body);
        static_cast<void>(take(files->write_scene(project, scene, {})));
        static_cast<void>(take(
            files->write_project(take(ProjectPath::parse("Project.sharkproject")), project, {})));
    }
    auto session = take(ProjectSession::create(root, "Project.sharkproject"));
    const auto revision = session->state().revision;
    const auto& vertex_words = shark::test::shaders::scene_vs_words;
    const auto& pixel_words = shark::test::shaders::scene_ps_words;
    const ShaderArtifact vertex{
        ShaderStage::vertex, "vsScene", {vertex_words.begin(), vertex_words.end()}};
    const ShaderArtifact pixel{
        ShaderStage::pixel, "psScene", {pixel_words.begin(), pixel_words.end()}};
    auto* previous = ImGui::GetCurrentContext();
    auto* context = ImGui::CreateContext();
    REQUIRE(context);
    struct GuiCleanup {
        ImGuiContext* previous;
        ImGuiContext* current;
        ~GuiCleanup() {
            ImGui::DestroyContext(current);
            ImGui::SetCurrentContext(previous);
        }
    } gui_cleanup{previous, context};
    ImGui::SetCurrentContext(context);
    auto& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;
    unsigned char* pixels = nullptr;
    int width = 0, height = 0;
    io.Fonts->GetTexDataAsRGBA32(&pixels, &width, &height);
    REQUIRE(pixels);
    io.Fonts->SetTexID(static_cast<ImTextureID>(1));
    InputState input;
    accepted(input.on_focus(true));
    WorkspacePanel workspace{*session, vertex, pixel};
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    MonotonicTime now{};
    auto draw = [&](bool blocked = false) {
        GraphicsWindowFrame frame;
        frame.state.content = {1800, 1200};
        frame.state.framebuffer = {1800, 1200};
        frame.input = input.capture();
        frame.state.focused = frame.input.focused;
        feed_gui_input(frame, 1.0F / 60.0F);
        ImGui::NewFrame();
        ImGui::SetNextWindowPos({0, 0});
        ImGui::SetNextWindowSize({1800, 1200});
        ImGui::Begin("Physics workspace fixture", nullptr,
                     ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings);
        now += std::chrono::milliseconds{17};
        workspace.draw(frame, blocked, now);
        ImGui::End();
        ImGui::Render();
        if (workspace.viewport()) {
            const auto captured =
                take(capture_gui_draw(*ImGui::GetDrawData(), {1800, 1200}, workspace.viewport()));
            CHECK_FALSE(captured.draws.empty());
        }
    };
    auto activate = [&](ImGuiID id) {
        REQUIRE(id != 0);
        ImGui::ActivateItemByID(id);
        draw();
    };
    auto find_window = [](std::string_view needle, std::string_view exclude = {}) -> ImGuiWindow* {
        for (auto* window : GImGui->Windows) {
            const std::string_view name{window->Name};
            if (name.find(needle) != std::string_view::npos &&
                (exclude.empty() || name.find(exclude) == std::string_view::npos))
                return window;
        }
        return nullptr;
    };
    auto color_count = [](ImU32 color) {
        std::size_t count = 0;
        const auto* data = ImGui::GetDrawData();
        for (int i = 0; i < data->CmdListsCount; ++i)
            for (const auto& vertex_value : data->CmdLists[i]->VtxBuffer)
                if (vertex_value.col == color)
                    ++count;
        return count;
    };
    draw();
    auto* root_window = ImGui::FindWindowByName("Physics workspace fixture");
    auto* hierarchy = find_window("/Hierarchy_", "Hierarchy rows");
    auto* rows = find_window("Hierarchy rows");
    REQUIRE(root_window);
    REQUIRE(hierarchy);
    REQUIRE(rows);
    const auto camera_id = rows->GetID(camera.value().to_string().c_str());
    activate(ImHashStr("##entity", 0, camera_id));
    activate(hierarchy->GetID("View through camera"));
    draw();
    REQUIRE(workspace.viewport());
    const auto status = [&] {
        const auto reply = take(session->request("scene.physics", R"({"op":"status"})"));
        REQUIRE_FALSE(reply.failed);
        return nlohmann::json::parse(reply.json).at("result");
    };
    activate(root_window->GetID("Play"));
    CHECK(status().at("play_state") == "running");
    SECTION("Only fresh actions after explicit viewport focus reach the running script") {
        const auto* viewport = find_window("/Viewport_");
        REQUIRE(viewport);
        accepted(input.on_cursor(viewport->Pos.x + viewport->Size.x * .5F,
                                 viewport->Pos.y + viewport->Size.y * .75F));
        const auto observe = [&](std::string_view expected) {
            draw();
            const auto logs = status().at("last_operation").at("script_logs");
            REQUIRE_FALSE(logs.empty());
            CHECK(logs.front().at("message").get<std::string>() == expected);
        };
        accepted(input.on_key(Key::w, ButtonAction::press));
        observe("idle");
        accepted(input.on_mouse_button(MouseButton::left, ButtonAction::press));
        observe("idle");
        accepted(input.on_mouse_button(MouseButton::left, ButtonAction::release));
        observe("idle");
        accepted(input.on_key(Key::w, ButtonAction::release));
        observe("idle");
        accepted(input.on_key(Key::w, ButtonAction::press));
        observe("press");
        observe("held");
        accepted(input.on_key(Key::space, ButtonAction::press));
        observe("jump");
        accepted(input.on_key(Key::space, ButtonAction::release));
        observe("held");
        accepted(input.on_mouse_button(MouseButton::left, ButtonAction::press));
        observe("primary");
        accepted(input.on_mouse_button(MouseButton::left, ButtonAction::release));
        accepted(input.on_key(Key::left_control, ButtonAction::press));
        observe("release");
        accepted(input.on_key(Key::left_control, ButtonAction::release));
        observe("idle");
        accepted(input.on_mouse_button(MouseButton::left, ButtonAction::press));
        observe("idle");
        accepted(input.on_mouse_button(MouseButton::left, ButtonAction::release));
        observe("idle");
        accepted(input.on_key(Key::w, ButtonAction::release));
        accepted(input.on_key(Key::w, ButtonAction::press));
        observe("press");
        accepted(input.on_focus(false));
        draw();
        CHECK(status().at("timing").at("blocked") == true);
        accepted(input.on_focus(true));
        accepted(input.on_cursor(viewport->Pos.x + viewport->Size.x * .5F,
                                 viewport->Pos.y + viewport->Size.y * .75F));
        draw();
        observe("release");
        accepted(input.on_key(Key::space, ButtonAction::press));
        observe("idle");
        accepted(input.on_key(Key::space, ButtonAction::release));
        observe("idle");
        accepted(input.on_mouse_button(MouseButton::left, ButtonAction::press));
        observe("idle");
        accepted(input.on_mouse_button(MouseButton::left, ButtonAction::release));
        observe("idle");
        accepted(input.on_key(Key::w, ButtonAction::press));
        observe("press");
        draw(true);
        CHECK(status().at("timing").at("blocked") == true);
        draw();
        observe("release");
        observe("idle");
        accepted(input.on_mouse_button(MouseButton::left, ButtonAction::press));
        observe("idle");
        accepted(input.on_mouse_button(MouseButton::left, ButtonAction::release));
        observe("idle");
        accepted(input.on_key(Key::space, ButtonAction::press));
        observe("jump");
        accepted(input.on_key(Key::space, ButtonAction::release));
        observe("idle");
        GImGui->WantTextInputNextFrame = 1;
        accepted(input.on_key(Key::space, ButtonAction::press));
        observe("idle");
        REQUIRE(io.WantTextInput);
        accepted(input.on_key(Key::space, ButtonAction::release));
        observe("idle");
        accepted(input.on_key(Key::space, ButtonAction::press));
        observe("idle");
        accepted(input.on_key(Key::space, ButtonAction::release));
    }
    SECTION("Paused single steps and inspection preserve the overlay") {
        activate(root_window->GetID("Pause"));
        CHECK(status().at("play_state") == "paused");
        REQUIRE(workspace.viewport());
        REQUIRE_FALSE(workspace.viewport()->draws.empty());
        CHECK(workspace.viewport()->draws.back().hud);
        activate(root_window->GetID("Physics inspection"));
        const auto cyan = IM_COL32(80, 230, 230, 255);
        const auto yellow = IM_COL32(255, 240, 100, 255);
        const auto pink = IM_COL32(255, 100, 220, 255);
        CHECK(color_count(cyan) == 0);
        activate(root_window->GetID("Show physics debug overlay"));
        CHECK(color_count(cyan) > 0);
        activate(root_window->GetID("Inspect physics query"));
        CHECK(color_count(yellow) > 0);
        CHECK(color_count(pink) > 0);
        activate(root_window->GetID("Show physics debug overlay"));
        CHECK(color_count(cyan) == 0);
        CHECK(color_count(yellow) == 0);
        CHECK(color_count(pink) == 0);
        const auto paused_tick = std::stoull(status().at("tick").get<std::string>());
        activate(root_window->GetID("Step one tick"));
        CHECK(status().at("tick").get<std::string>() == std::to_string(paused_tick + 1));
        activate(root_window->GetID("Resume"));
        CHECK(status().at("play_state") == "running");
        REQUIRE(workspace.viewport());
        REQUIRE_FALSE(workspace.viewport()->draws.empty());
        CHECK_FALSE(workspace.viewport()->draws.back().hud);
    }
    activate(root_window->GetID("Stop"));
    CHECK(status().at("play_state") == "edit");
    CHECK(session->state().revision == revision);
}

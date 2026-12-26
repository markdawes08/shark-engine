if(MSVC)
    # Test executables retain /DEBUG symbols, but do not need a separate large
    # incremental-link database per binary. Application link settings are unchanged.
    add_link_options(/INCREMENTAL:NO)
endif()

add_executable(CoreLuaTests lua_vm_tests.cpp)
target_include_directories(CoreLuaTests PRIVATE "${PROJECT_SOURCE_DIR}/engine/core/src")
target_link_libraries(CoreLuaTests PRIVATE EngineCore Catch2::Catch2WithMain)
shark_configure_target(CoreLuaTests)
shark_classify_target(CoreLuaTests test)
add_test(NAME shark.core.lua COMMAND CoreLuaTests "[core-lua]" --rng-seed 1337)
set_tests_properties(shark.core.lua PROPERTIES LABELS "cpu;lua;unit;server" TIMEOUT 60)

add_executable(ScriptRuntimeTests script_runtime_tests.cpp)
target_link_libraries(ScriptRuntimeTests PRIVATE EngineCore Catch2::Catch2WithMain)
shark_configure_target(ScriptRuntimeTests)
shark_classify_target(ScriptRuntimeTests test)
add_test(NAME shark.core.script-runtime COMMAND ScriptRuntimeTests "[script-runtime]" --rng-seed 1337)
set_tests_properties(shark.core.script-runtime PROPERTIES LABELS "cpu;script;unit;integration;server" TIMEOUT 60)

add_executable(RuntimeSpawnTests runtime_spawn_tests.cpp)
target_link_libraries(RuntimeSpawnTests PRIVATE EngineCore Catch2::Catch2WithMain)
shark_configure_target(RuntimeSpawnTests)
shark_classify_target(RuntimeSpawnTests test)
add_test(NAME shark.core.runtime-spawning COMMAND RuntimeSpawnTests "[runtime-spawning]" --rng-seed 1337)
set_tests_properties(shark.core.runtime-spawning PROPERTIES LABELS "cpu;physics;unit;server" TIMEOUT 60)

add_executable(CorePhysicsTests core_physics_tests.cpp core_physics_body_tests.cpp core_physics_simulation_tests.cpp core_physics_contact_tests.cpp core_physics_query_tests.cpp physics_static_mesh_tests.cpp core_physics_transfer_tests.cpp)
target_link_libraries(CorePhysicsTests PRIVATE EngineCore SharkPhysics_jolt Catch2::Catch2WithMain)
shark_configure_target(CorePhysicsTests)
shark_classify_target(CorePhysicsTests test)
add_test(NAME shark.core.physics COMMAND CorePhysicsTests "[core-physics],[static-mesh-physics]" --rng-seed 1337)
set_tests_properties(shark.core.physics PROPERTIES LABELS "cpu;physics;unit;integration" TIMEOUT 60)

# This consumer deliberately receives only Core's public usage requirements.
add_executable(PhysicsPublicExample ../examples/physics_world.cpp)
target_link_libraries(PhysicsPublicExample PRIVATE EngineCore)
shark_configure_target(PhysicsPublicExample)
shark_classify_target(PhysicsPublicExample test)
add_test(NAME shark.core.physics-public-example COMMAND PhysicsPublicExample)
set_tests_properties(shark.core.physics-public-example PROPERTIES LABELS "cpu;physics;boundary" TIMEOUT 15)

add_executable(Tests
    bootstrap_tests.cpp
    core_digest_tests.cpp
    core_error_tests.cpp
    core_identity_tests.cpp
    core_input_action_tests.cpp
    core_hierarchy_tests.cpp
    core_path_tests.cpp
    core_render_component_tests.cpp
    core_scene_tests.cpp
    core_scene_edit_tests.cpp
    core_scene_query_tests.cpp
    core_schema_tests.cpp
    core_net_wire_tests.cpp
    core_net_fault_tests.cpp
    core_net_transport_tests.cpp
    core_net_mtls_tests.cpp
    core_net_session_tests.cpp
    core_net_movement_wire_tests.cpp
    core_movement_prediction_tests.cpp
    core_combat_wire_tests.cpp
    core_projectile_wire_tests.cpp
    core_combat_client_tests.cpp
    combat_rule_tests.cpp
    core_net_interpolation_tests.cpp
    core_net_replication_tests.cpp
    core_net_replication_wire_tests.cpp
    net_interest_tests.cpp
    net_adversity_tests.cpp
    core_time_tests.cpp
    core_transform_tests.cpp
    core_work_tests.cpp
    core_world_position_tests.cpp
    server_application_tests.cpp
    server_timing_tests.cpp
    shutdown_signal_tests.cpp
    server_tests.cpp)
target_link_libraries(Tests PRIVATE EngineCore Catch2::Catch2WithMain)
target_include_directories(Tests PRIVATE "${PROJECT_SOURCE_DIR}/engine/core/src")
if(TARGET EngineClient)
    add_executable(WayfarerHudLayoutTests wayfarer_hud_layout_tests.cpp wayfarer_connected_input_tests.cpp
        wayfarer_replica_geometry_tests.cpp)
    target_link_libraries(WayfarerHudLayoutTests PRIVATE SharkWayfarerClient Catch2::Catch2WithMain)
    shark_configure_target(WayfarerHudLayoutTests)
    shark_classify_target(WayfarerHudLayoutTests test)
    add_test(NAME shark.wayfarer.hud-layout COMMAND WayfarerHudLayoutTests "[wayfarer-hud-layout]" --rng-seed 1337)
    set_tests_properties(shark.wayfarer.hud-layout PROPERTIES LABELS "cpu;client;unit" TIMEOUT 60)
    add_executable(WayfarerHudGpuTests wayfarer_hud_gpu_tests.cpp wayfarer_replica_gpu_tests.cpp)
    target_link_libraries(WayfarerHudGpuTests PRIVATE SharkWayfarerClient Catch2::Catch2WithMain)
    shark_configure_target(WayfarerHudGpuTests)
    shark_classify_target(WayfarerHudGpuTests test)
    target_sources(Tests PRIVATE gui_draw_tests.cpp client_audio_buffer_tests.cpp client_audio_mixer_tests.cpp)
    target_sources(Tests PRIVATE client_scene_audio_tests.cpp client_combat_audio_tests.cpp)
    target_sources(Tests PRIVATE client_audio_output_tests.cpp)
    add_test(NAME shark.client.audio-output COMMAND Tests "[audio-output]" --rng-seed 1337)
    set_tests_properties(shark.client.audio-output PROPERTIES LABELS "cpu;client;integration" TIMEOUT 15)
    if(WIN32)
        # Explicit probe only. Ordinary builds and CTest never play a tone.
        add_executable(AudioDeviceSmoke EXCLUDE_FROM_ALL audio_device_smoke.cpp)
        target_link_libraries(AudioDeviceSmoke PRIVATE EngineClient)
        shark_configure_target(AudioDeviceSmoke)
        shark_classify_target(AudioDeviceSmoke test)
    endif()
    add_test(NAME shark.client.combat-audio COMMAND Tests "[combat-audio]" --rng-seed 1337)
    set_tests_properties(shark.client.combat-audio PROPERTIES LABELS "cpu;client;integration" TIMEOUT 15)
    add_test(NAME shark.client.scene-audio COMMAND Tests "[scene-audio]" --rng-seed 1337)
    set_tests_properties(shark.client.scene-audio PROPERTIES LABELS "cpu;client;integration" TIMEOUT 30)
    add_test(NAME shark.client.audio-mixer COMMAND Tests "[audio-mixer]" --rng-seed 1337)
    set_tests_properties(shark.client.audio-mixer PROPERTIES LABELS "cpu;client;unit" TIMEOUT 15)
    add_test(NAME shark.client.audio-buffer COMMAND Tests "[audio-buffer]" --rng-seed 1337)
    set_tests_properties(shark.client.audio-buffer PROPERTIES LABELS "cpu;client;unit" TIMEOUT 15)
    add_executable(RuntimeSceneLifecycle runtime_scene_lifecycle.cpp)
    target_link_libraries(RuntimeSceneLifecycle PRIVATE EngineClient)
    target_include_directories(RuntimeSceneLifecycle PRIVATE "${PROJECT_SOURCE_DIR}")
    if(SHARK_NATIVE_GRAPHICS)
        target_compile_definitions(RuntimeSceneLifecycle PRIVATE SHARK_RUNTIME_SCENE_NATIVE=1)
        target_include_directories(RuntimeSceneLifecycle PRIVATE "${PROJECT_SOURCE_DIR}/engine/client/src")
    endif()
    shark_configure_target(RuntimeSceneLifecycle)
    shark_classify_target(RuntimeSceneLifecycle test)
    target_sources(Tests PRIVATE client_scene_content_tests.cpp client_scene_launch_tests.cpp client_prepared_package_tests.cpp)
    target_sources(Tests PRIVATE client_input_tests.cpp client_window_tests.cpp client_window_launch_tests.cpp client_frame_tests.cpp client_graphics_tests.cpp client_presentation_tests.cpp client_presentation_launch_tests.cpp client_queue_waiter_tests.cpp client_gpu_resources_tests.cpp client_offscreen_tests.cpp client_shader_bundle_tests.cpp client_scene_viewport_tests.cpp)
    target_include_directories(Tests PRIVATE "${PROJECT_SOURCE_DIR}/engine/client/src" "${PROJECT_SOURCE_DIR}/engine/audio/src")
    target_link_libraries(Tests PRIVATE EngineClient)
endif()

if(TARGET EngineTools)
    add_executable(EditorGizmoTests editor_gizmo_tests.cpp ../editor/viewport_gizmo.cpp ../editor/viewport_navigation.cpp)
    target_link_libraries(EditorGizmoTests PRIVATE EngineTools Catch2::Catch2WithMain)
    target_include_directories(EditorGizmoTests PRIVATE "${PROJECT_SOURCE_DIR}/editor")
    shark_configure_target(EditorGizmoTests)
    shark_classify_target(EditorGizmoTests test)
    add_test(NAME shark.editor.gizmo COMMAND EditorGizmoTests "[editor-gizmo]" --rng-seed 1337)
    set_tests_properties(shark.editor.gizmo PROPERTIES LABELS "cpu;editor;unit" TIMEOUT 60 WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}")
    add_executable(TransformManipulationTests transform_manipulation_tests.cpp)
    target_link_libraries(TransformManipulationTests PRIVATE EngineTools Catch2::Catch2WithMain)
    shark_configure_target(TransformManipulationTests)
    shark_classify_target(TransformManipulationTests test)
    add_test(NAME shark.tools.transform-manipulation COMMAND TransformManipulationTests "[transform-manipulation]" --rng-seed 1337)
    set_tests_properties(shark.tools.transform-manipulation PROPERTIES LABELS "cpu;tools;unit" TIMEOUT 60 WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}")
    add_executable(EditorTransformDragTests editor_transform_drag_tests.cpp ../editor/transform_drag.cpp ../editor/scene_panel.cpp ../editor/project_session.cpp ../editor/console_log.cpp)
    target_link_libraries(EditorTransformDragTests PRIVATE EngineTools nlohmann_json::nlohmann_json Catch2::Catch2WithMain)
    target_include_directories(EditorTransformDragTests PRIVATE "${PROJECT_SOURCE_DIR}/editor")
    shark_configure_target(EditorTransformDragTests)
    shark_classify_target(EditorTransformDragTests test)
    add_test(NAME shark.editor.transform-drag COMMAND EditorTransformDragTests "[editor-transform-drag]" --rng-seed 1337)
    set_tests_properties(shark.editor.transform-drag PROPERTIES LABELS "cpu;editor;unit;integration" TIMEOUT 60 WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}")
    add_executable(EditorViewportNavigationTests editor_viewport_navigation_tests.cpp ../editor/viewport_navigation.cpp)
    target_link_libraries(EditorViewportNavigationTests PRIVATE EngineCore Catch2::Catch2WithMain)
    target_include_directories(EditorViewportNavigationTests PRIVATE "${PROJECT_SOURCE_DIR}/editor")
    shark_configure_target(EditorViewportNavigationTests)
    shark_classify_target(EditorViewportNavigationTests test)
    add_test(NAME shark.editor.viewport-navigation COMMAND EditorViewportNavigationTests "[editor-viewport-navigation]" --rng-seed 1337)
    set_tests_properties(shark.editor.viewport-navigation PROPERTIES LABELS "cpu;editor;unit;integration" TIMEOUT 60 WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}")
    add_executable(EditorHandoff editor_handoff.cpp ../editor/asset_panel.cpp ../editor/inspector_panel.cpp ../editor/scene_panel.cpp ../editor/project_session.cpp ../editor/console_log.cpp ../editor/transform_drag.cpp ../editor/viewport_gizmo.cpp ../editor/viewport_navigation.cpp)
    target_link_libraries(EditorHandoff PRIVATE EngineTools nlohmann_json::nlohmann_json)
    target_include_directories(EditorHandoff PRIVATE "${PROJECT_SOURCE_DIR}/editor")
    shark_configure_target(EditorHandoff)
    shark_classify_target(EditorHandoff test)
    add_executable(EditorAssetPanelTests editor_asset_panel_tests.cpp ../editor/asset_panel.cpp ../editor/project_session.cpp ../editor/console_log.cpp)
    target_link_libraries(EditorAssetPanelTests PRIVATE EngineTools nlohmann_json::nlohmann_json Catch2::Catch2WithMain)
    target_include_directories(EditorAssetPanelTests PRIVATE "${PROJECT_SOURCE_DIR}/editor")
    shark_configure_target(EditorAssetPanelTests)
    shark_classify_target(EditorAssetPanelTests test)
    add_test(NAME shark.editor.assets COMMAND EditorAssetPanelTests "[editor-assets]" --rng-seed 1337)
    set_tests_properties(shark.editor.assets PROPERTIES LABELS "cpu;editor;unit;integration" TIMEOUT 60 WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}")
    add_executable(EditorInspectorTests editor_inspector_tests.cpp ../editor/inspector_panel.cpp ../editor/scene_panel.cpp ../editor/project_session.cpp ../editor/console_log.cpp)
    target_link_libraries(EditorInspectorTests PRIVATE EngineTools nlohmann_json::nlohmann_json Catch2::Catch2WithMain)
    target_include_directories(EditorInspectorTests PRIVATE "${PROJECT_SOURCE_DIR}/editor")
    shark_configure_target(EditorInspectorTests)
    shark_classify_target(EditorInspectorTests test)
    add_test(NAME shark.editor.inspector COMMAND EditorInspectorTests "[editor-inspector]" --rng-seed 1337)
    set_tests_properties(shark.editor.inspector PROPERTIES LABELS "cpu;editor;unit;integration" TIMEOUT 60 WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}")
    add_executable(EditorPhysicsTests editor_physics_tests.cpp editor_physics_debug_tests.cpp ../editor/script_panel.cpp ../editor/physics_panel.cpp ../editor/physics_debug.cpp ../editor/scene_panel.cpp ../editor/project_session.cpp ../editor/console_log.cpp)
    add_executable(EditorPrefabTests editor_prefab_tests.cpp ../editor/prefab_panel.cpp ../editor/script_panel.cpp ../editor/physics_panel.cpp ../editor/physics_debug.cpp ../editor/scene_panel.cpp ../editor/project_session.cpp ../editor/console_log.cpp)
    target_link_libraries(EditorPrefabTests PRIVATE EngineTools nlohmann_json::nlohmann_json Catch2::Catch2WithMain)
    target_include_directories(EditorPrefabTests PRIVATE "${PROJECT_SOURCE_DIR}/editor")
    shark_configure_target(EditorPrefabTests)
    shark_classify_target(EditorPrefabTests test)
    add_test(NAME shark.editor.prefabs COMMAND EditorPrefabTests "[editor-prefabs]" --rng-seed 1337)
    set_tests_properties(shark.editor.prefabs PROPERTIES LABELS "cpu;editor;unit;integration" TIMEOUT 60 WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}")
    target_link_libraries(EditorPhysicsTests PRIVATE EngineTools nlohmann_json::nlohmann_json Catch2::Catch2WithMain)
    target_include_directories(EditorPhysicsTests PRIVATE "${PROJECT_SOURCE_DIR}/editor")
    if(TARGET EngineClient)
        target_sources(EditorPhysicsTests PRIVATE runtime_play_parity_tests.cpp)
        set_property(TARGET EditorPhysicsTests PROPERTY SHARK_CLIENT_HOST TRUE)
        target_link_libraries(EditorPhysicsTests PRIVATE EngineClient)
        target_include_directories(EditorPhysicsTests PRIVATE "${PROJECT_SOURCE_DIR}/engine_tools/src")
    endif()
    shark_configure_target(EditorPhysicsTests)
    shark_classify_target(EditorPhysicsTests test)
    add_test(NAME shark.editor.physics COMMAND EditorPhysicsTests "[editor-physics]" --rng-seed 1337)
    set_tests_properties(shark.editor.physics PROPERTIES LABELS "cpu;editor;physics;unit;integration" TIMEOUT 60 WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}")
    add_executable(EditorScenePanelTests editor_scene_panel_tests.cpp ../editor/scene_panel.cpp ../editor/project_session.cpp ../editor/console_log.cpp)
    target_link_libraries(EditorScenePanelTests PRIVATE EngineTools nlohmann_json::nlohmann_json Catch2::Catch2WithMain)
    target_include_directories(EditorScenePanelTests PRIVATE "${PROJECT_SOURCE_DIR}/editor")
    shark_configure_target(EditorScenePanelTests)
    shark_classify_target(EditorScenePanelTests test)
    add_test(NAME shark.editor.scene-panel COMMAND EditorScenePanelTests "[editor-scene-panel]" --rng-seed 1337)
    set_tests_properties(shark.editor.scene-panel PROPERTIES LABELS "cpu;editor;unit;integration" TIMEOUT 60 WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}")
    add_executable(AuthoringViewportTests authoring_viewport_tests.cpp)
    target_link_libraries(AuthoringViewportTests PRIVATE EngineTools nlohmann_json::nlohmann_json Catch2::Catch2WithMain)
    shark_configure_target(AuthoringViewportTests)
    shark_classify_target(AuthoringViewportTests test)
    add_test(NAME shark.tools.authoring-viewport COMMAND AuthoringViewportTests "[authoring-viewport]" --rng-seed 1337)
    set_tests_properties(shark.tools.authoring-viewport PROPERTIES LABELS "cpu;tools;unit;integration" TIMEOUT 60 WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}")
    add_executable(EditorProjectSessionTests editor_project_session_tests.cpp ../editor/wayfarer_panel.cpp editor_console_tests.cpp ../editor/project_session.cpp ../editor/console_log.cpp)
    target_link_libraries(EditorProjectSessionTests PRIVATE EngineTools nlohmann_json::nlohmann_json Catch2::Catch2WithMain)
    target_include_directories(EditorProjectSessionTests PRIVATE "${PROJECT_SOURCE_DIR}/editor")
    shark_configure_target(EditorProjectSessionTests)
    shark_classify_target(EditorProjectSessionTests test)
    add_test(NAME shark.editor.wayfarer COMMAND EditorProjectSessionTests "[wayfarer]" --rng-seed 1337)
    add_test(NAME shark.editor.project-session COMMAND EditorProjectSessionTests "[editor-project-session]" --rng-seed 1337)
    set_tests_properties(shark.editor.project-session shark.editor.wayfarer PROPERTIES LABELS "cpu;editor;unit;integration" TIMEOUT 60 WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}")
endif()
if(TARGET Shark::ImGui)
    add_executable(EditorGuiTests editor_gui_tests.cpp editor_inspector_gui_tests.cpp editor_asset_gui_tests.cpp editor_viewport_gui_tests.cpp editor_gizmo_gui_tests.cpp ../editor/gui_adapter.cpp ../editor/inspector_widget.cpp ../editor/inspector_panel.cpp ../editor/scene_panel.cpp ../editor/project_session.cpp ../editor/console_log.cpp ../editor/asset_widget.cpp ../editor/asset_panel.cpp ../editor/console_widget.cpp ../editor/workspace_panel.cpp ../editor/script_panel.cpp ../editor/viewport_navigation.cpp ../editor/viewport_gizmo.cpp ../editor/gizmo_widget.cpp ../editor/transform_drag.cpp ../editor/physics_panel.cpp ../editor/physics_debug.cpp)
    target_sources(EditorGuiTests PRIVATE ../editor/prefab_panel.cpp ../editor/world_cell_panel.cpp ../editor/wayfarer_panel.cpp)
    set_property(TARGET EditorGuiTests PROPERTY SHARK_CLIENT_HOST TRUE)
    target_link_libraries(EditorGuiTests PRIVATE EngineClient EngineTools nlohmann_json::nlohmann_json Shark::ImGui Catch2::Catch2WithMain)
    target_include_directories(EditorGuiTests PRIVATE "${PROJECT_SOURCE_DIR}/editor")
    shark_configure_target(EditorGuiTests)
    shark_classify_target(EditorGuiTests test)
    add_test(NAME shark.editor.gui-adapter COMMAND EditorGuiTests "[editor-gui]" --rng-seed 1337)
    set_tests_properties(shark.editor.gui-adapter PROPERTIES LABELS "cpu;editor;unit" TIMEOUT 60)
    add_test(NAME shark.editor.dependencies COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/tests/test_editor_dependencies.py"
        --archive "${SHARK_IMGUI_ARCHIVE_INPUT}" --cmake "${CMAKE_COMMAND}" --ninja "${CMAKE_MAKE_PROGRAM}")
    set_tests_properties(shark.editor.dependencies PROPERTIES LABELS "cpu;editor;boundary" TIMEOUT 120 WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}")
    add_executable(GuiRenderSmoke gui_render_smoke.cpp)
    target_link_libraries(GuiRenderSmoke PRIVATE EngineClient)
    target_include_directories(GuiRenderSmoke PRIVATE "${PROJECT_SOURCE_DIR}")
    shark_configure_target(GuiRenderSmoke)
    shark_classify_target(GuiRenderSmoke test)
endif()
if(TARGET EngineClient)
    add_test(NAME shark.client.gui-draw COMMAND Tests "[gui]" --rng-seed 1337)
    set_tests_properties(shark.client.gui-draw PROPERTIES LABELS "cpu;client;unit" TIMEOUT 60)
endif()
target_compile_definitions(Tests PRIVATE
    SHARK_NETWORK_FIXTURE_DIRECTORY="${PROJECT_SOURCE_DIR}/tests/fixtures/network"
    SHARK_EXPECTED_VERSION="${PROJECT_VERSION}"
    SHARK_INJECT_TEST_FAILURE=$<BOOL:${SHARK_INJECT_TEST_FAILURE}>)
shark_configure_target(Tests)
shark_classify_target(Tests test)

if(TARGET EngineStorage)
    add_executable(ServerMovementTests server_movement_tests.cpp wayfarer_wire_tests.cpp
        wayfarer_equipment_visual_tests.cpp)
    target_link_libraries(ServerMovementTests PRIVATE EngineStorage SharkWayfarerServer Catch2::Catch2WithMain)
    target_include_directories(ServerMovementTests PRIVATE "${PROJECT_SOURCE_DIR}/server/storage/src")
    target_compile_definitions(ServerMovementTests PRIVATE
        SHARK_NETWORK_FIXTURE_DIRECTORY="${PROJECT_SOURCE_DIR}/tests/fixtures/network"
        SHARK_REGION_SERVER="$<TARGET_FILE:Server>"
        SHARK_MOVEMENT_SCRATCH="${CMAKE_CURRENT_BINARY_DIR}/movement-scratch")
    add_dependencies(ServerMovementTests Server)
    shark_configure_target(ServerMovementTests)
    shark_classify_target(ServerMovementTests test)
    add_test(NAME shark.wayfarer.entry COMMAND ServerMovementTests "[wayfarer-entry]" --rng-seed 1337)
    set_tests_properties(shark.wayfarer.entry PROPERTIES LABELS "cpu;server;integration" TIMEOUT 60)
    add_test(NAME shark.wayfarer.inventory COMMAND ServerMovementTests "[wayfarer-inventory]" --rng-seed 1337)
    set_tests_properties(shark.wayfarer.inventory PROPERTIES LABELS "cpu;server;integration" TIMEOUT 60)
    add_test(NAME shark.wayfarer.equipment COMMAND ServerMovementTests "[wayfarer-equipment]" --rng-seed 1337)
    set_tests_properties(shark.wayfarer.equipment PROPERTIES LABELS "cpu;server;physics;integration" TIMEOUT 60)
    add_test(NAME shark.wayfarer.quests COMMAND ServerMovementTests "[wayfarer-quests]" --rng-seed 1337)
    set_tests_properties(shark.wayfarer.quests PROPERTIES LABELS "cpu;server;physics;integration" TIMEOUT 60)
    add_test(NAME shark.wayfarer.trade COMMAND ServerMovementTests "[wayfarer-trade]" --rng-seed 1337)
    set_tests_properties(shark.wayfarer.trade PROPERTIES LABELS "cpu;server;integration" TIMEOUT 60)
    add_test(NAME shark.wayfarer.social COMMAND ServerMovementTests "[wayfarer-social]" --rng-seed 1337)
    set_tests_properties(shark.wayfarer.social PROPERTIES LABELS "cpu;server;integration" TIMEOUT 60)
    add_test(NAME shark.wayfarer.hud COMMAND ServerMovementTests "[wayfarer-hud]" --rng-seed 1337)
    set_tests_properties(shark.wayfarer.hud PROPERTIES LABELS "cpu;server;integration" TIMEOUT 60)
    add_test(NAME shark.server.movement COMMAND ServerMovementTests "[server-movement]" --rng-seed 1337)
    set_tests_properties(shark.server.movement PROPERTIES LABELS "cpu;server;physics;integration" TIMEOUT 60)
    add_test(NAME shark.server.combat COMMAND ServerMovementTests "[server-combat]" --rng-seed 1337)
    set_tests_properties(shark.server.combat PROPERTIES LABELS "cpu;server;physics;integration" TIMEOUT 60)
    add_test(NAME shark.server.gameplay-lifecycle COMMAND ServerMovementTests "[gameplay-lifecycle]" --rng-seed 1337)
    set_tests_properties(shark.server.gameplay-lifecycle PROPERTIES LABELS "cpu;server;physics;script;integration" TIMEOUT 60)
    add_test(NAME shark.server.regions COMMAND ServerMovementTests "[server-regions]" --rng-seed 1337)
    set_tests_properties(shark.server.regions PROPERTIES LABELS "cpu;server;physics;integration" TIMEOUT 60)
    add_test(NAME shark.server.transfer COMMAND ServerMovementTests "[server-transfer]" --rng-seed 1337)
    set_tests_properties(shark.server.transfer PROPERTIES LABELS "cpu;server;physics;integration" TIMEOUT 60)
    add_test(NAME shark.server.region-process COMMAND ServerMovementTests "[server-region-process]" --rng-seed 1337)
    set_tests_properties(shark.server.region-process PROPERTIES LABELS "cpu;server;physics;script;process;integration" TIMEOUT 120)
    if(TARGET EngineTools)
        add_executable(PlayAcceptanceTests play_acceptance_tests.cpp
            ../editor/physics_panel.cpp ../editor/project_session.cpp ../editor/console_log.cpp)
        target_link_libraries(PlayAcceptanceTests PRIVATE EngineTools EngineStorage
            nlohmann_json::nlohmann_json Catch2::Catch2WithMain)
        target_compile_definitions(PlayAcceptanceTests PRIVATE
            SHARK_NETWORK_FIXTURE_DIRECTORY="${PROJECT_SOURCE_DIR}/tests/fixtures/network"
            SHARK_MOVEMENT_SCRATCH="${CMAKE_CURRENT_BINARY_DIR}/play-scratch")
        shark_configure_target(PlayAcceptanceTests)
        shark_classify_target(PlayAcceptanceTests test)
        add_test(NAME shark.server.play-acceptance COMMAND PlayAcceptanceTests "[play-acceptance]" --rng-seed 1337)
        set_tests_properties(shark.server.play-acceptance PROPERTIES LABELS "cpu;editor;server;physics;integration"
            WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}" TIMEOUT 60)

        add_executable(SeamlessWorldTests seamless_world_tests.cpp)
        target_link_libraries(SeamlessWorldTests PRIVATE EngineTools EngineAudio EngineStorage Catch2::Catch2WithMain)
        if(WIN32)
            target_link_libraries(SeamlessWorldTests PRIVATE Psapi)
        endif()
        target_include_directories(SeamlessWorldTests PRIVATE "${PROJECT_SOURCE_DIR}/server/storage/src")
        target_compile_definitions(SeamlessWorldTests PRIVATE
            SHARK_CHARACTER_FIXTURE_DIRECTORY="${PROJECT_SOURCE_DIR}/tests/fixtures/gltf_character"
            SHARK_NETWORK_FIXTURE_DIRECTORY="${PROJECT_SOURCE_DIR}/tests/fixtures/network"
            SHARK_REGION_SERVER="$<TARGET_FILE:Server>"
            SHARK_MOVEMENT_SCRATCH="${CMAKE_CURRENT_BINARY_DIR}/seamless-scratch")
        add_dependencies(SeamlessWorldTests Server)
        shark_configure_target(SeamlessWorldTests)
        shark_classify_target(SeamlessWorldTests test)
        add_test(NAME shark.server.seamless-world COMMAND SeamlessWorldTests "[seamless-world]" --rng-seed 1337)
        set_tests_properties(shark.server.seamless-world PROPERTIES LABELS "cpu;server;tools;physics;integration;process" TIMEOUT 180)
    endif()
    add_executable(RegionImageTests region_image_tests.cpp)
    target_link_libraries(RegionImageTests PRIVATE EngineStorage Catch2::Catch2WithMain)
    shark_configure_target(RegionImageTests)
    shark_classify_target(RegionImageTests test)
    add_test(NAME shark.server.region-image COMMAND RegionImageTests "[server-region-image]" --rng-seed 1337)
    set_tests_properties(shark.server.region-image PROPERTIES LABELS "cpu;server;unit" TIMEOUT 60)
    add_executable(GameplayProbe gameplay_probe.cpp)
    target_link_libraries(GameplayProbe PRIVATE EngineStorage)
    shark_configure_target(GameplayProbe)
    shark_classify_target(GameplayProbe test)
    add_executable(StorageTests storage_tests.cpp storage_records_tests.cpp storage_inventory_tests.cpp storage_region_ownership_tests.cpp storage_region_process_tests.cpp)
    target_link_libraries(StorageTests PRIVATE EngineStorage SharkSQLite Catch2::Catch2WithMain)
    target_include_directories(StorageTests PRIVATE "${PROJECT_SOURCE_DIR}/server/storage/src")
    shark_configure_target(StorageTests)
    shark_classify_target(StorageTests test)
    add_test(NAME shark.storage.store COMMAND StorageTests "[storage]" --rng-seed 1337)
    set_tests_properties(shark.storage.store PROPERTIES LABELS "cpu;unit;server;integration" TIMEOUT 60)
    add_test(NAME shark.storage.inventory COMMAND StorageTests "[storage-inventory]" --rng-seed 1337)
    set_tests_properties(shark.storage.inventory PROPERTIES LABELS "cpu;unit;server;integration" TIMEOUT 60)
    add_test(NAME shark.storage.region-ownership COMMAND StorageTests "[storage-region-ownership]" --rng-seed 1337)
    set_tests_properties(shark.storage.region-ownership PROPERTIES LABELS "cpu;unit;server;integration" TIMEOUT 60)
    add_test(NAME shark.storage.region-process COMMAND StorageTests "[storage-region-process]" --rng-seed 1337)
    set_tests_properties(shark.storage.region-process PROPERTIES LABELS "cpu;unit;server;integration" TIMEOUT 60)

    add_executable(StorageProcess storage_process.cpp)
    target_link_libraries(StorageProcess PRIVATE EngineStorage SharkSQLite)
    target_include_directories(StorageProcess PRIVATE "${PROJECT_SOURCE_DIR}/server/storage/src")
    shark_configure_target(StorageProcess)
    shark_classify_target(StorageProcess test)

    add_executable(StorageCharacterTests storage_character_tests.cpp)
    target_link_libraries(StorageCharacterTests PRIVATE EngineStorage Catch2::Catch2WithMain)
    target_include_directories(StorageCharacterTests PRIVATE "${PROJECT_SOURCE_DIR}/server/storage/src")
    target_compile_definitions(StorageCharacterTests PRIVATE
        SHARK_NETWORK_FIXTURE_DIRECTORY="${PROJECT_SOURCE_DIR}/tests/fixtures/network")
    shark_configure_target(StorageCharacterTests)
    shark_classify_target(StorageCharacterTests test)
    add_test(NAME shark.storage.characters COMMAND StorageCharacterTests "[storage-characters]" --rng-seed 1337)
    set_tests_properties(shark.storage.characters PROPERTIES LABELS "cpu;unit;server;integration" TIMEOUT 60)

    add_executable(StorageCharacterProbe storage_character_probe.cpp)
    target_link_libraries(StorageCharacterProbe PRIVATE EngineStorage)
    shark_configure_target(StorageCharacterProbe)
    shark_classify_target(StorageCharacterProbe test)

    add_executable(StorageTransactionTests storage_transaction_tests.cpp)
    target_link_libraries(StorageTransactionTests PRIVATE EngineStorage SharkSQLite Catch2::Catch2WithMain)
    target_include_directories(StorageTransactionTests PRIVATE "${PROJECT_SOURCE_DIR}/server/storage/src")
    shark_configure_target(StorageTransactionTests)
    shark_classify_target(StorageTransactionTests test)
    add_test(NAME shark.storage.transactions COMMAND StorageTransactionTests "[storage-transactions]" --rng-seed 1337)
    set_tests_properties(shark.storage.transactions PROPERTIES LABELS "cpu;unit;server;integration" TIMEOUT 90)

    add_executable(StorageRecoveryTests storage_recovery_tests.cpp)
    target_link_libraries(StorageRecoveryTests PRIVATE EngineStorage Catch2::Catch2WithMain)
    target_include_directories(StorageRecoveryTests PRIVATE "${PROJECT_SOURCE_DIR}/server/storage/src")
    target_compile_definitions(StorageRecoveryTests PRIVATE
        SHARK_NETWORK_FIXTURE_DIRECTORY="${PROJECT_SOURCE_DIR}/tests/fixtures/network")
    shark_configure_target(StorageRecoveryTests)
    shark_classify_target(StorageRecoveryTests test)
    add_test(NAME shark.storage.recovery COMMAND StorageRecoveryTests "[storage-recovery]" --rng-seed 1337)
    set_tests_properties(shark.storage.recovery PROPERTIES LABELS "cpu;unit;server;integration" TIMEOUT 120)

    add_executable(StorageRecoveryProbe storage_recovery_probe.cpp storage_recovery_vfs.cpp)
    target_link_libraries(StorageRecoveryProbe PRIVATE EngineStorage SharkSQLite)
    target_include_directories(StorageRecoveryProbe PRIVATE "${PROJECT_SOURCE_DIR}/server/storage/src")
    shark_configure_target(StorageRecoveryProbe)
    shark_classify_target(StorageRecoveryProbe test)

    add_executable(StorageMigrationTests storage_migration_tests.cpp)
    target_link_libraries(StorageMigrationTests PRIVATE EngineStorage SharkSQLite Catch2::Catch2WithMain)
    target_include_directories(StorageMigrationTests PRIVATE "${PROJECT_SOURCE_DIR}/server/storage/src")
    target_compile_definitions(StorageMigrationTests PRIVATE
        SHARK_STORAGE_FIXTURE_DIRECTORY="${PROJECT_SOURCE_DIR}/tests/fixtures/storage"
        SHARK_NETWORK_FIXTURE_DIRECTORY="${PROJECT_SOURCE_DIR}/tests/fixtures/network")
    shark_configure_target(StorageMigrationTests)
    shark_classify_target(StorageMigrationTests test)
    add_test(NAME shark.storage.migration COMMAND StorageMigrationTests "[storage-migration]" --rng-seed 1337)
    set_tests_properties(shark.storage.migration PROPERTIES LABELS "cpu;unit;server;integration" TIMEOUT 120)

    add_executable(StorageMigrationProbe storage_migration_probe.cpp storage_recovery_vfs.cpp)
    target_link_libraries(StorageMigrationProbe PRIVATE EngineStorage SharkSQLite)
    target_include_directories(StorageMigrationProbe PRIVATE "${PROJECT_SOURCE_DIR}/server/storage/src")
    target_compile_definitions(StorageMigrationProbe PRIVATE
        SHARK_STORAGE_FIXTURE_DIRECTORY="${PROJECT_SOURCE_DIR}/tests/fixtures/storage")
    shark_configure_target(StorageMigrationProbe)
    shark_classify_target(StorageMigrationProbe test)

    add_executable(StorageIntegrationProbe storage_integration_probe.cpp storage_recovery_vfs.cpp)
    target_link_libraries(StorageIntegrationProbe PRIVATE EngineStorage SharkSQLite)
    target_include_directories(StorageIntegrationProbe PRIVATE "${PROJECT_SOURCE_DIR}/server/storage/src")
    shark_configure_target(StorageIntegrationProbe)
    shark_classify_target(StorageIntegrationProbe test)

    add_executable(StorageTransactionProbe storage_transaction_probe.cpp)
    target_link_libraries(StorageTransactionProbe PRIVATE EngineStorage)
    shark_configure_target(StorageTransactionProbe)
    shark_classify_target(StorageTransactionProbe test)
endif()

add_executable(RenderMathTests render_math_tests.cpp)
target_link_libraries(RenderMathTests PRIVATE EngineCore Catch2::Catch2WithMain)
target_include_directories(RenderMathTests PRIVATE "${PROJECT_SOURCE_DIR}/engine/core/src")
shark_configure_target(RenderMathTests)
shark_classify_target(RenderMathTests test)
add_test(NAME shark.core.render-math COMMAND RenderMathTests "[render-math]" --rng-seed 1337)
set_tests_properties(shark.core.render-math PROPERTIES LABELS "cpu;unit" TIMEOUT 60)

add_executable(SceneRenderTests scene_render_tests.cpp)
target_link_libraries(SceneRenderTests PRIVATE EngineCore Catch2::Catch2WithMain)
shark_configure_target(SceneRenderTests)
shark_classify_target(SceneRenderTests test)
add_test(NAME shark.core.scene-render COMMAND SceneRenderTests "[scene-render]" --rng-seed 1337)
set_tests_properties(shark.core.scene-render PROPERTIES LABELS "cpu;unit;integration" TIMEOUT 60)

add_executable(PreparedAssetsTests prepared_assets_tests.cpp)
target_link_libraries(PreparedAssetsTests PRIVATE EngineCore Catch2::Catch2WithMain)
shark_configure_target(PreparedAssetsTests)
shark_classify_target(PreparedAssetsTests test)
add_test(NAME shark.core.prepared-assets COMMAND PreparedAssetsTests "[prepared-assets]" --rng-seed 1337)
set_tests_properties(shark.core.prepared-assets PROPERTIES LABELS "cpu;unit" TIMEOUT 60)

add_executable(CharacterAnimationTests character_animation_tests.cpp)
target_link_libraries(CharacterAnimationTests PRIVATE EngineCore Catch2::Catch2WithMain)
shark_configure_target(CharacterAnimationTests)
shark_classify_target(CharacterAnimationTests test)
add_test(NAME shark.core.character-animation COMMAND CharacterAnimationTests "[character-animation]" --rng-seed 1337)
set_tests_properties(shark.core.character-animation PROPERTIES LABELS "cpu;unit" TIMEOUT 60)

add_executable(CharacterAppearanceTests character_appearance_tests.cpp)
target_link_libraries(CharacterAppearanceTests PRIVATE EngineCore Catch2::Catch2WithMain)
shark_configure_target(CharacterAppearanceTests)
shark_classify_target(CharacterAppearanceTests test)
add_test(NAME shark.core.character-appearance COMMAND CharacterAppearanceTests "[character-appearance]" --rng-seed 1337)
set_tests_properties(shark.core.character-appearance PROPERTIES LABELS "cpu;unit" TIMEOUT 60)

add_executable(PreparedStartupTests prepared_startup_tests.cpp)
target_link_libraries(PreparedStartupTests PRIVATE EngineCore Catch2::Catch2WithMain)
shark_configure_target(PreparedStartupTests)
shark_classify_target(PreparedStartupTests test)
add_test(NAME shark.core.prepared-startup COMMAND PreparedStartupTests "[prepared-startup]" --rng-seed 1337)
set_tests_properties(shark.core.prepared-startup PROPERTIES LABELS "cpu;unit;integration" TIMEOUT 60)

add_executable(PreparedSceneTests prepared_scene_tests.cpp)
target_link_libraries(PreparedSceneTests PRIVATE EngineCore Catch2::Catch2WithMain)
shark_configure_target(PreparedSceneTests)
shark_classify_target(PreparedSceneTests test)
add_test(NAME shark.core.prepared-scene COMMAND PreparedSceneTests "[prepared-scene]" --rng-seed 1337)
set_tests_properties(shark.core.prepared-scene PROPERTIES LABELS "cpu;unit;integration" TIMEOUT 60)

add_executable(WorldCellTests world_cell_tests.cpp)
target_link_libraries(WorldCellTests PRIVATE EngineCore Catch2::Catch2WithMain)
shark_configure_target(WorldCellTests)
shark_classify_target(WorldCellTests test)
add_test(NAME shark.core.world-cell COMMAND WorldCellTests "[world-cell]" --rng-seed 1337)
set_tests_properties(shark.core.world-cell PROPERTIES LABELS "cpu;unit;server;integration" TIMEOUT 60)

add_executable(WorldCellResidencyTests world_cell_residency_tests.cpp world_cell_io_tests.cpp world_cell_streaming_tests.cpp)
target_link_libraries(WorldCellResidencyTests PRIVATE EngineCore Catch2::Catch2WithMain)
shark_configure_target(WorldCellResidencyTests)
shark_classify_target(WorldCellResidencyTests test)
add_test(NAME shark.core.world-cell-residency COMMAND WorldCellResidencyTests "[world-cell-residency],[world-cell-io]" --rng-seed 1337)
set_tests_properties(shark.core.world-cell-residency PROPERTIES LABELS "cpu;unit;server;integration" TIMEOUT 60)

add_executable(WorldTraversalTests world_geometry_tests.cpp world_navigation_tests.cpp world_traversal_tests.cpp)
target_link_libraries(WorldTraversalTests PRIVATE EngineCore Catch2::Catch2WithMain)
shark_configure_target(WorldTraversalTests)
shark_classify_target(WorldTraversalTests test)
add_test(NAME shark.core.world-traversal COMMAND WorldTraversalTests "[world-geometry],[world-navigation],[world-traversal]" --rng-seed 1337)
set_tests_properties(shark.core.world-traversal PROPERTIES LABELS "cpu;physics;unit;server;integration" TIMEOUT 60)

if(TARGET EngineTools)
    add_executable(ClientExportTests client_export_tests.cpp)
    target_link_libraries(ClientExportTests PRIVATE EngineTools nlohmann_json::nlohmann_json Catch2::Catch2WithMain)
    target_include_directories(ClientExportTests PRIVATE "${PROJECT_SOURCE_DIR}/engine_tools/src")
    shark_configure_target(ClientExportTests)
    shark_classify_target(ClientExportTests test)
    add_test(NAME shark.tools.client-export COMMAND ClientExportTests "[client-export]" --rng-seed 1337)
    set_tests_properties(shark.tools.client-export PROPERTIES LABELS "cpu;unit;tooling;integration" TIMEOUT 60)
    add_executable(RuntimeScenePrepare runtime_scene_prepare.cpp)
    target_link_libraries(RuntimeScenePrepare PRIVATE EngineTools)
    shark_configure_target(RuntimeScenePrepare)
    shark_classify_target(RuntimeScenePrepare test)
    add_executable(PreparedContentTests prepared_content_tests.cpp)
    target_link_libraries(PreparedContentTests PRIVATE EngineTools Catch2::Catch2WithMain)
    shark_configure_target(PreparedContentTests)
    shark_classify_target(PreparedContentTests test)
    add_test(NAME shark.tools.prepared-content COMMAND PreparedContentTests "[prepared-content]" --rng-seed 1337)
    set_tests_properties(shark.tools.prepared-content PROPERTIES LABELS "cpu;unit;tooling;integration" TIMEOUT 60)

    add_executable(WorldCellToolsTests world_cell_tools_tests.cpp world_geometry_tools_tests.cpp)
    target_link_libraries(WorldCellToolsTests PRIVATE EngineTools Catch2::Catch2WithMain)
    shark_configure_target(WorldCellToolsTests)
    shark_classify_target(WorldCellToolsTests test)
    add_test(NAME shark.tools.world-cell COMMAND WorldCellToolsTests "[world-cell-tools],[world-geometry-tools]" --rng-seed 1337)
    set_tests_properties(shark.tools.world-cell PROPERTIES LABELS "cpu;unit;tooling;integration" TIMEOUT 60)

    add_executable(GltfMaterialTests gltf_material_tests.cpp)
    target_link_libraries(GltfMaterialTests PRIVATE EngineTools Catch2::Catch2WithMain)
    target_include_directories(GltfMaterialTests PRIVATE "${PROJECT_SOURCE_DIR}/engine_tools/src")
    shark_configure_target(GltfMaterialTests)
    shark_classify_target(GltfMaterialTests test)
    add_test(NAME shark.tools.gltf-materials COMMAND GltfMaterialTests "[gltf-materials]" --rng-seed 1337)
    set_tests_properties(shark.tools.gltf-materials PROPERTIES LABELS "cpu;unit;tooling;integration" TIMEOUT 60)

    add_executable(GltfAssetTests gltf_asset_tests.cpp)
    target_link_libraries(GltfAssetTests PRIVATE EngineTools Catch2::Catch2WithMain)
    shark_configure_target(GltfAssetTests)
    shark_classify_target(GltfAssetTests test)
    add_test(NAME shark.tools.gltf-assets COMMAND GltfAssetTests "[gltf-assets]" --rng-seed 1337)
    set_tests_properties(shark.tools.gltf-assets PROPERTIES LABELS "cpu;unit;tooling;integration" TIMEOUT 90)

    add_executable(GltfCharacterTests gltf_character_tests.cpp character_asset_tests.cpp)
    target_link_libraries(GltfCharacterTests PRIVATE EngineTools nlohmann_json::nlohmann_json Catch2::Catch2WithMain)
    target_include_directories(GltfCharacterTests PRIVATE "${PROJECT_SOURCE_DIR}/engine_tools/src")
    target_compile_definitions(GltfCharacterTests PRIVATE
        SHARK_CHARACTER_FIXTURE_DIRECTORY="${PROJECT_SOURCE_DIR}/tests/fixtures/gltf_character")
    shark_configure_target(GltfCharacterTests)
    shark_classify_target(GltfCharacterTests test)
    add_test(NAME shark.tools.gltf-character COMMAND GltfCharacterTests "[gltf-character]" --rng-seed 1337)
    set_tests_properties(shark.tools.gltf-character PROPERTIES LABELS "cpu;unit;tooling;integration" TIMEOUT 90)

    add_executable(AudioAssetTests audio_asset_tests.cpp)
    target_link_libraries(AudioAssetTests PRIVATE EngineTools Catch2::Catch2WithMain)
    target_compile_definitions(AudioAssetTests PRIVATE
        SHARK_AUDIO_FIXTURE_DIR="${PROJECT_SOURCE_DIR}/tests/fixtures/audio")
    shark_configure_target(AudioAssetTests)
    shark_classify_target(AudioAssetTests test)
    add_test(NAME shark.tools.audio-asset COMMAND AudioAssetTests "[audio-asset]" --rng-seed 1337)
    set_tests_properties(shark.tools.audio-asset PROPERTIES LABELS "cpu;unit;tooling" TIMEOUT 30)

    add_executable(GltfImportTests gltf_import_tests.cpp)
    target_link_libraries(GltfImportTests PRIVATE EngineTools Catch2::Catch2WithMain)
    target_compile_definitions(GltfImportTests PRIVATE
        SHARK_GLTF_CORPUS_DIRECTORY="${PROJECT_SOURCE_DIR}/tests/fixtures")
    shark_configure_target(GltfImportTests)
    shark_classify_target(GltfImportTests test)
    add_test(NAME shark.tools.gltf-import COMMAND GltfImportTests "[gltf-import]" --rng-seed 1337)
    set_tests_properties(shark.tools.gltf-import PROPERTIES LABELS "cpu;unit;tooling;integration" TIMEOUT 90)

    add_executable(GltfTextureTests gltf_texture_tests.cpp)
    target_link_libraries(GltfTextureTests PRIVATE EngineTools Catch2::Catch2WithMain)
    target_include_directories(GltfTextureTests PRIVATE "${PROJECT_SOURCE_DIR}/engine_tools/src")
    target_compile_definitions(GltfTextureTests PRIVATE
        SHARK_GLTF_TEXTURE_FIXTURE_DIRECTORY="${PROJECT_SOURCE_DIR}/tests/fixtures/gltf_textures")
    shark_configure_target(GltfTextureTests)
    shark_classify_target(GltfTextureTests test)
    add_test(NAME shark.tools.gltf-textures COMMAND GltfTextureTests "[gltf-textures]" --rng-seed 1337
        --reporter xml --out "${CMAKE_CURRENT_BINARY_DIR}/gltf-texture-cases.xml")
    set_tests_properties(shark.tools.gltf-textures PROPERTIES LABELS "cpu;unit;tooling;integration" TIMEOUT 90)
    add_test(NAME shark.tooling.image-dependencies
        COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/tests/test_image_dependencies.py"
            --archive "${SHARK_IMAGE_ARCHIVE_INPUT}" --cmake "${CMAKE_COMMAND}" --ninja "${CMAKE_MAKE_PROGRAM}")
    set_tests_properties(shark.tooling.image-dependencies PROPERTIES LABELS "cpu;tooling;boundary" TIMEOUT 60)

    add_executable(GltfGeometryTests gltf_geometry_tests.cpp)
    target_link_libraries(GltfGeometryTests PRIVATE EngineTools Catch2::Catch2WithMain)
    target_include_directories(GltfGeometryTests PRIVATE "${PROJECT_SOURCE_DIR}/engine_tools/src")
    target_compile_definitions(GltfGeometryTests PRIVATE
        SHARK_GLTF_GEOMETRY_FIXTURE_DIRECTORY="${PROJECT_SOURCE_DIR}/tests/fixtures/gltf_geometry")
    shark_configure_target(GltfGeometryTests)
    shark_classify_target(GltfGeometryTests test)
    add_test(NAME shark.tools.gltf-geometry COMMAND GltfGeometryTests "[gltf-geometry]" --rng-seed 1337
        --reporter xml --out "${CMAKE_CURRENT_BINARY_DIR}/gltf-geometry-cases.xml")
    set_tests_properties(shark.tools.gltf-geometry PROPERTIES LABELS "cpu;unit;tooling;integration" TIMEOUT 60)

    add_executable(GltfSourceTests gltf_source_tests.cpp)
    target_link_libraries(GltfSourceTests PRIVATE EngineTools Catch2::Catch2WithMain)
    target_include_directories(GltfSourceTests PRIVATE "${PROJECT_SOURCE_DIR}/engine_tools/src")
    target_compile_definitions(GltfSourceTests PRIVATE
        SHARK_GLTF_FIXTURE_DIRECTORY="${PROJECT_SOURCE_DIR}/tests/fixtures/gltf_source")
    shark_configure_target(GltfSourceTests)
    shark_classify_target(GltfSourceTests test)
    add_test(NAME shark.tools.gltf-source COMMAND GltfSourceTests "[gltf-source]" --rng-seed 1337
        --reporter xml --out "${CMAKE_CURRENT_BINARY_DIR}/gltf-source-cases.xml")
    set_tests_properties(shark.tools.gltf-source PROPERTIES LABELS "cpu;unit;tooling;integration" TIMEOUT 60)

    add_test(NAME shark.tooling.gltf-dependencies
        COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/tests/test_gltf_dependencies.py"
            --archive "${SHARK_CGLTF_ARCHIVE_INPUT}" --cmake "${CMAKE_COMMAND}" --ninja "${CMAKE_MAKE_PROGRAM}")
    set_tests_properties(shark.tooling.gltf-dependencies PROPERTIES LABELS "cpu;tooling;boundary" TIMEOUT 60)

    add_executable(AssetImportJobsTests asset_import_jobs_tests.cpp)
    target_link_libraries(AssetImportJobsTests PRIVATE EngineTools Catch2::Catch2WithMain)
    target_include_directories(AssetImportJobsTests PRIVATE "${PROJECT_SOURCE_DIR}/engine_tools/src")
    shark_configure_target(AssetImportJobsTests)
    shark_classify_target(AssetImportJobsTests test)
    add_test(NAME shark.tools.asset-import-jobs COMMAND AssetImportJobsTests "[asset-import-jobs]" --rng-seed 1337
        --reporter xml --out "${CMAKE_CURRENT_BINARY_DIR}/asset-import-jobs-cases.xml")
    set_tests_properties(shark.tools.asset-import-jobs PROPERTIES LABELS "cpu;unit;tooling;integration" TIMEOUT 90)

    add_executable(AssetImportTests asset_import_tests.cpp)
    target_link_libraries(AssetImportTests PRIVATE EngineTools Catch2::Catch2WithMain)
    target_include_directories(AssetImportTests PRIVATE "${PROJECT_SOURCE_DIR}/engine_tools/src")
    shark_configure_target(AssetImportTests)
    shark_classify_target(AssetImportTests test)
    add_test(NAME shark.tools.asset-import COMMAND AssetImportTests "[asset-import]" --rng-seed 1337
        --reporter xml --out "${CMAKE_CURRENT_BINARY_DIR}/asset-import-cases.xml")
    set_tests_properties(shark.tools.asset-import PROPERTIES LABELS "cpu;unit;tooling;integration" TIMEOUT 90)
    add_executable(AssetImportProcess asset_import_process.cpp)
    target_link_libraries(AssetImportProcess PRIVATE EngineTools)
    target_include_directories(AssetImportProcess PRIVATE "${PROJECT_SOURCE_DIR}/engine_tools/src")
    shark_configure_target(AssetImportProcess)
    shark_classify_target(AssetImportProcess test)

    add_executable(AssetCatalogTests asset_catalog_tests.cpp)
    target_link_libraries(AssetCatalogTests PRIVATE EngineTools Catch2::Catch2WithMain)
    target_include_directories(AssetCatalogTests PRIVATE "${PROJECT_SOURCE_DIR}/engine_tools/src")
    shark_configure_target(AssetCatalogTests)
    shark_classify_target(AssetCatalogTests test)
    add_test(NAME shark.tools.asset-catalog COMMAND AssetCatalogTests "[assets]" --rng-seed 1337
        --reporter xml --out "${CMAKE_CURRENT_BINARY_DIR}/asset-catalog-cases.xml")
    set_tests_properties(shark.tools.asset-catalog PROPERTIES LABELS "cpu;unit;tooling;integration" TIMEOUT 60)

    add_executable(RigidBodyTests rigid_body_tests.cpp)
    target_link_libraries(RigidBodyTests PRIVATE EngineTools Catch2::Catch2WithMain)
    target_compile_definitions(RigidBodyTests PRIVATE SHARK_RIGID_BODY_SCRATCH="${CMAKE_CURRENT_BINARY_DIR}/rigid-body-scratch")
    shark_configure_target(RigidBodyTests)
    shark_classify_target(RigidBodyTests test)
    add_test(NAME shark.tools.rigid-body COMMAND RigidBodyTests "[rigid-body]" --rng-seed 1337)
    set_tests_properties(shark.tools.rigid-body PROPERTIES LABELS "cpu;physics;unit;integration" TIMEOUT 60)

    add_executable(FeatureWorldTests feature_world_tests.cpp)
    target_link_libraries(FeatureWorldTests PRIVATE EngineTools Catch2::Catch2WithMain)
    target_compile_definitions(FeatureWorldTests PRIVATE
        SHARK_FEATUREWORLD_DIRECTORY="${PROJECT_SOURCE_DIR}/assets/FeatureWorld"
        SHARK_FEATUREWORLD_SCRATCH="${CMAKE_CURRENT_BINARY_DIR}")
    shark_configure_target(FeatureWorldTests)
    shark_classify_target(FeatureWorldTests test)
    add_test(NAME shark.tools.featureworld COMMAND FeatureWorldTests "[featureworld]" --rng-seed 1337
        --reporter xml --out "${CMAKE_CURRENT_BINARY_DIR}/featureworld-cases.xml")
    set_tests_properties(shark.tools.featureworld PROPERTIES LABELS "cpu;unit;tooling;integration" TIMEOUT 60)

    add_executable(SceneRunnerTests scene_runner_tests.cpp)
    target_link_libraries(SceneRunnerTests PRIVATE EngineTools Catch2::Catch2WithMain)
    shark_configure_target(SceneRunnerTests)
    shark_classify_target(SceneRunnerTests test)
    add_test(NAME shark.tools.scene-runner COMMAND SceneRunnerTests "[scene-runner]" --rng-seed 1337
        --reporter xml --out "${CMAKE_CURRENT_BINARY_DIR}/scene-runner-cases.xml")
    set_tests_properties(shark.tools.scene-runner PROPERTIES LABELS "cpu;unit;tooling;integration" TIMEOUT 60)

    add_executable(SourceDocumentTests source_document_tests.cpp)
    target_link_libraries(SourceDocumentTests PRIVATE EngineTools Catch2::Catch2WithMain)
    target_compile_definitions(SourceDocumentTests PRIVATE
        SHARK_SOURCE_FIXTURE_DIRECTORY="${PROJECT_SOURCE_DIR}/tests/fixtures/source_documents")
    shark_configure_target(SourceDocumentTests)
    shark_classify_target(SourceDocumentTests test)
    add_test(NAME shark.tools.source-documents COMMAND SourceDocumentTests "[source-documents]" --rng-seed 1337)
    set_tests_properties(shark.tools.source-documents PROPERTIES LABELS "cpu;unit;tooling" TIMEOUT 60)

    add_executable(PrefabDocumentTests prefab_document_tests.cpp)
    target_link_libraries(PrefabDocumentTests PRIVATE EngineTools Catch2::Catch2WithMain)
    target_compile_definitions(PrefabDocumentTests PRIVATE
        SHARK_PREFAB_FIXTURE_DIRECTORY="${PROJECT_SOURCE_DIR}/tests/fixtures/prefabs")
    shark_configure_target(PrefabDocumentTests)
    shark_classify_target(PrefabDocumentTests test)
    add_test(NAME shark.tools.prefab-documents COMMAND PrefabDocumentTests "[prefab-documents]" --rng-seed 1337)
    set_tests_properties(shark.tools.prefab-documents PROPERTIES LABELS "cpu;unit;tooling" TIMEOUT 60)

    add_executable(PrefabInstanceTests prefab_instance_tests.cpp)
    target_link_libraries(PrefabInstanceTests PRIVATE EngineTools Catch2::Catch2WithMain)
    target_include_directories(PrefabInstanceTests PRIVATE "${PROJECT_SOURCE_DIR}/engine_tools/src")
    shark_configure_target(PrefabInstanceTests)
    shark_classify_target(PrefabInstanceTests test)
    add_test(NAME shark.tools.prefab-instances COMMAND PrefabInstanceTests "[prefab-instances]" --rng-seed 1337)
    set_tests_properties(shark.tools.prefab-instances PROPERTIES LABELS "cpu;unit;tooling;integration" TIMEOUT 60)

    add_executable(PrefabAcceptanceTests prefab_acceptance_tests.cpp prefab_authoring_acceptance_tests.cpp)
    target_link_libraries(PrefabAcceptanceTests PRIVATE EngineTools Catch2::Catch2WithMain)
    target_compile_definitions(PrefabAcceptanceTests PRIVATE
        SHARK_PREFAB_ACCEPTANCE_SCRATCH="${CMAKE_CURRENT_BINARY_DIR}/prefab-acceptance")
    shark_configure_target(PrefabAcceptanceTests)
    shark_classify_target(PrefabAcceptanceTests test)
    add_test(NAME shark.tools.prefab-acceptance COMMAND PrefabAcceptanceTests "[prefab-acceptance]" --rng-seed 1337)
    set_tests_properties(shark.tools.prefab-acceptance PROPERTIES LABELS "cpu;tooling;physics;integration" TIMEOUT 60 WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}")

    add_executable(AuthoredSceneTests authored_scene_tests.cpp)
    target_link_libraries(AuthoredSceneTests PRIVATE EngineTools Catch2::Catch2WithMain)
    target_include_directories(AuthoredSceneTests PRIVATE "${PROJECT_SOURCE_DIR}/engine_tools/src")
    shark_configure_target(AuthoredSceneTests)
    shark_classify_target(AuthoredSceneTests test)
    add_test(NAME shark.tools.authored-scene COMMAND AuthoredSceneTests "[authored-scene]" --rng-seed 1337)
    set_tests_properties(shark.tools.authored-scene PROPERTIES LABELS "cpu;unit;tooling;integration" TIMEOUT 60)

    add_executable(AuthoringCommandTests authoring_command_tests.cpp authoring_allocation_fault.cpp)
    target_link_libraries(AuthoringCommandTests PRIVATE EngineTools Catch2::Catch2WithMain)
    target_include_directories(AuthoringCommandTests PRIVATE "${PROJECT_SOURCE_DIR}/engine_tools/src")
    shark_configure_target(AuthoringCommandTests)
    shark_classify_target(AuthoringCommandTests test)
    add_test(NAME shark.tools.authoring-retries COMMAND AuthoringCommandTests "[authoring-retries]" --rng-seed 1337)
    set_tests_properties(shark.tools.authoring-retries PROPERTIES LABELS "cpu;unit;tooling;integration" TIMEOUT 60)
    add_test(NAME shark.tools.authoring-history COMMAND AuthoringCommandTests "[authoring-history]" --rng-seed 1337)
    set_tests_properties(shark.tools.authoring-history PROPERTIES LABELS "cpu;unit;tooling;integration" TIMEOUT 60)
    add_test(NAME shark.tools.authoring-batches COMMAND AuthoringCommandTests "[authoring-batches]" --rng-seed 1337)
    set_tests_properties(shark.tools.authoring-batches PROPERTIES LABELS "cpu;unit;tooling;integration" TIMEOUT 60)
    add_test(NAME shark.tools.authoring-commands COMMAND AuthoringCommandTests "[authoring-commands]" --rng-seed 1337)
    set_tests_properties(shark.tools.authoring-commands PROPERTIES LABELS "cpu;unit;tooling;integration" TIMEOUT 60)

    add_executable(ProjectFilesTests project_files_tests.cpp)
    target_link_libraries(ProjectFilesTests PRIVATE EngineTools Catch2::Catch2WithMain)
    target_include_directories(ProjectFilesTests PRIVATE "${PROJECT_SOURCE_DIR}/engine_tools/src")
    shark_configure_target(ProjectFilesTests)
    shark_classify_target(ProjectFilesTests test)
    add_test(NAME shark.tools.project-files COMMAND ProjectFilesTests "[project-files]" --rng-seed 1337)
    set_tests_properties(shark.tools.project-files PROPERTIES LABELS "cpu;unit;tooling;integration" TIMEOUT 90)

    add_executable(PersistenceIntegrationTests persistence_integration_tests.cpp)
    target_link_libraries(PersistenceIntegrationTests PRIVATE EngineTools Catch2::Catch2WithMain)
    target_include_directories(PersistenceIntegrationTests PRIVATE "${PROJECT_SOURCE_DIR}/engine_tools/src")
    target_compile_definitions(PersistenceIntegrationTests PRIVATE
        SHARK_SOURCE_FIXTURE_DIRECTORY="${PROJECT_SOURCE_DIR}/tests/fixtures/source_documents")
    shark_configure_target(PersistenceIntegrationTests)
    shark_classify_target(PersistenceIntegrationTests test)
    add_test(NAME shark.tools.persistence-integration COMMAND PersistenceIntegrationTests "[persistence-integration]" --rng-seed 1337)
    set_tests_properties(shark.tools.persistence-integration PROPERTIES LABELS "cpu;tooling;integration" TIMEOUT 90)

    add_executable(AuthoringIntegrationTests authoring_integration_tests.cpp)
    target_link_libraries(AuthoringIntegrationTests PRIVATE EngineTools Catch2::Catch2WithMain)
    target_include_directories(AuthoringIntegrationTests PRIVATE "${PROJECT_SOURCE_DIR}/engine_tools/src")
    target_compile_definitions(AuthoringIntegrationTests PRIVATE
        SHARK_SOURCE_FIXTURE_DIRECTORY="${PROJECT_SOURCE_DIR}/tests/fixtures/source_documents")
    shark_configure_target(AuthoringIntegrationTests)
    shark_classify_target(AuthoringIntegrationTests test)
    add_test(NAME shark.tools.authoring-integration COMMAND AuthoringIntegrationTests "[authoring-integration]" --rng-seed 1337)
    set_tests_properties(shark.tools.authoring-integration PROPERTIES LABELS "cpu;tooling;integration" TIMEOUT 90)

    add_executable(ProjectFilesProcess project_files_process.cpp)
    target_link_libraries(ProjectFilesProcess PRIVATE EngineTools)
    target_include_directories(ProjectFilesProcess PRIVATE "${PROJECT_SOURCE_DIR}/engine_tools/src")
    shark_configure_target(ProjectFilesProcess)
    shark_classify_target(ProjectFilesProcess test)

    add_executable(AuthoringRetryProbe authoring_retry_probe.cpp)
    target_link_libraries(AuthoringRetryProbe PRIVATE EngineTools)
    shark_configure_target(AuthoringRetryProbe)
    shark_classify_target(AuthoringRetryProbe test)
endif()

# Explicit registration avoids executing a sanitizer binary during the build.
add_test(NAME shark.unit COMMAND Tests "[bootstrap]" --rng-seed 1337)
set_tests_properties(shark.unit PROPERTIES LABELS "cpu;unit" TIMEOUT 10)
add_test(NAME shark.failure-sentinel COMMAND Tests "[failure-sentinel]" --rng-seed 1337)
set_tests_properties(shark.failure-sentinel PROPERTIES LABELS "cpu;unit" TIMEOUT 10)
add_test(NAME shark.server.unit COMMAND Tests "[server]" --rng-seed 1337)
set_tests_properties(shark.server.unit PROPERTIES LABELS "cpu;server;unit" TIMEOUT 10)
add_test(NAME shark.core.contracts COMMAND Tests "[core]" --rng-seed 1337)
add_test(NAME shark.core.content-digest COMMAND Tests "[content-digest]" --rng-seed 1337)
set_tests_properties(shark.core.content-digest PROPERTIES LABELS "cpu;unit;server" TIMEOUT 15)
set_tests_properties(shark.core.contracts PROPERTIES LABELS "cpu;unit" TIMEOUT 15)
add_test(NAME shark.core.lifecycle COMMAND Tests "[lifecycle]" --rng-seed 1337)
set_tests_properties(shark.core.lifecycle PROPERTIES LABELS "cpu;unit;server" TIMEOUT 15)
add_test(NAME shark.core.input-actions COMMAND Tests "[input-actions]" --rng-seed 1337)
set_tests_properties(shark.core.input-actions PROPERTIES LABELS "cpu;unit" TIMEOUT 15)
add_test(NAME shark.core.timing COMMAND Tests "[timing]" --rng-seed 1337)
set_tests_properties(shark.core.timing PROPERTIES LABELS "cpu;unit;server" TIMEOUT 20)
add_test(NAME shark.core.work COMMAND Tests "[work]" --rng-seed 1337)
set_tests_properties(shark.core.work PROPERTIES LABELS "cpu;unit;server" TIMEOUT 20)
add_test(NAME shark.core.scene-edit COMMAND Tests "[scene-edit]" --rng-seed 1337)
set_tests_properties(shark.core.scene-edit PROPERTIES LABELS "cpu;unit;server" TIMEOUT 30)
add_test(NAME shark.core.scene COMMAND Tests "[scene]" --rng-seed 1337)
set_tests_properties(shark.core.scene PROPERTIES LABELS "cpu;unit;server" TIMEOUT 20)
add_test(NAME shark.core.world-position COMMAND Tests "[world-position]" --rng-seed 1337)
set_tests_properties(shark.core.world-position PROPERTIES LABELS "cpu;unit;server" TIMEOUT 20)
add_test(NAME shark.core.hierarchy COMMAND Tests "[hierarchy]" --rng-seed 1337)
set_tests_properties(shark.core.hierarchy PROPERTIES LABELS "cpu;unit;server" TIMEOUT 30)
add_test(NAME shark.core.transform COMMAND Tests "[transform]" --rng-seed 1337)
set_tests_properties(shark.core.transform PROPERTIES LABELS "cpu;unit;server" TIMEOUT 20)
add_test(NAME shark.core.schema COMMAND Tests "[schema]" --rng-seed 1337)
add_test(NAME shark.core.render-components COMMAND Tests "[render-components]" --rng-seed 1337)
set_tests_properties(shark.core.render-components PROPERTIES LABELS "cpu;unit;scene" TIMEOUT 30)
set_tests_properties(shark.core.schema PROPERTIES LABELS "cpu;unit;server" TIMEOUT 20)
add_test(NAME shark.core.scene-query COMMAND Tests "[scene-query]" --rng-seed 1337)
set_tests_properties(shark.core.scene-query PROPERTIES LABELS "cpu;unit;server" TIMEOUT 20)
add_test(NAME shark.core.net-wire COMMAND Tests "[net-wire]" --rng-seed 1337)
set_tests_properties(shark.core.net-wire PROPERTIES LABELS "cpu;unit;server" TIMEOUT 20)
add_test(NAME shark.core.net-fault COMMAND Tests "[net-fault]" --rng-seed 1337)
set_tests_properties(shark.core.net-fault PROPERTIES LABELS "cpu;unit;server" TIMEOUT 20)
add_test(NAME shark.core.net-transport COMMAND Tests "[net-transport]" --rng-seed 1337)
set_tests_properties(shark.core.net-transport PROPERTIES LABELS "cpu;unit;server" TIMEOUT 30)
add_test(NAME shark.core.net-mtls COMMAND Tests "[net-mtls]" --rng-seed 1337)
set_tests_properties(shark.core.net-mtls PROPERTIES LABELS "cpu;unit;server" TIMEOUT 30)
add_test(NAME shark.core.net-session COMMAND Tests "[net-session]" --rng-seed 1337)
add_test(NAME shark.core.net-movement-wire COMMAND Tests "[net-movement-wire]" --rng-seed 1337)
set_tests_properties(shark.core.net-movement-wire PROPERTIES LABELS "cpu;unit;server" TIMEOUT 20)
add_test(NAME shark.core.movement-prediction COMMAND Tests "[movement-prediction]" --rng-seed 1337)
set_tests_properties(shark.core.movement-prediction PROPERTIES LABELS "cpu;unit;integration" TIMEOUT 30)
add_test(NAME shark.core.combat-rules COMMAND Tests "[combat-rules]" --rng-seed 1337)
set_tests_properties(shark.core.combat-rules PROPERTIES LABELS "cpu;lua;unit;server" TIMEOUT 30)
add_test(NAME shark.core.combat-wire COMMAND Tests "[combat-wire],[projectile-wire]" --rng-seed 1337)
set_tests_properties(shark.core.combat-wire PROPERTIES LABELS "cpu;unit;server" TIMEOUT 20)
add_test(NAME shark.core.combat-client COMMAND Tests "[combat-client]" --rng-seed 1337)
set_tests_properties(shark.core.combat-client PROPERTIES LABELS "cpu;unit" TIMEOUT 30)
add_test(NAME shark.core.net-interpolation COMMAND Tests "[net-interpolation]" --rng-seed 1337)
set_tests_properties(shark.core.net-interpolation PROPERTIES LABELS "cpu;unit" TIMEOUT 20)
set_tests_properties(shark.core.net-session PROPERTIES LABELS "cpu;unit;server" TIMEOUT 30)
add_test(NAME shark.core.net-replication-wire COMMAND Tests "[net-replication-wire]" --rng-seed 1337)
set_tests_properties(shark.core.net-replication-wire PROPERTIES LABELS "cpu;unit;server" TIMEOUT 20)
add_test(NAME shark.core.net-replication COMMAND Tests "[net-replication]" --rng-seed 1337)
set_tests_properties(shark.core.net-replication PROPERTIES LABELS "cpu;unit;server" TIMEOUT 30)
add_test(NAME shark.core.net-interest COMMAND Tests "[net-interest]" --rng-seed 1337)
set_tests_properties(shark.core.net-interest PROPERTIES LABELS "cpu;unit;server" TIMEOUT 30)
add_test(NAME shark.core.net-adversity COMMAND Tests "[net-adversity]" --rng-seed 1337)
set_tests_properties(shark.core.net-adversity PROPERTIES LABELS "cpu;unit;server" TIMEOUT 60)
if(TARGET EngineClient)
    add_executable(PresentationFaults presentation_faults.cpp)
    target_include_directories(PresentationFaults PRIVATE "${PROJECT_SOURCE_DIR}"
        "${PROJECT_SOURCE_DIR}/engine/client/src")
    target_link_libraries(PresentationFaults PRIVATE EngineClient)
    target_compile_definitions(PresentationFaults PRIVATE
        SHARK_FAULT_NATIVE_GRAPHICS=$<BOOL:${SHARK_NATIVE_GRAPHICS}>)
    shark_configure_target(PresentationFaults)
    shark_classify_target(PresentationFaults test)
    add_test(NAME shark.client.input COMMAND Tests "[input]" --rng-seed 1337)
    set_tests_properties(shark.client.input PROPERTIES LABELS "cpu;unit;client" TIMEOUT 15)
    add_test(NAME shark.client.window COMMAND Tests "[window]" --rng-seed 1337)
    set_tests_properties(shark.client.window PROPERTIES LABELS "cpu;unit;client" TIMEOUT 20)
    add_test(NAME shark.client.frame COMMAND Tests "[frame]" --rng-seed 1337)
    set_tests_properties(shark.client.frame PROPERTIES LABELS "cpu;unit;client" TIMEOUT 20)
    add_test(NAME shark.client.graphics COMMAND Tests "[graphics-device]" --rng-seed 1337)
    set_tests_properties(shark.client.graphics PROPERTIES LABELS "cpu;unit;client" TIMEOUT 20)
    add_test(NAME shark.client.presentation COMMAND Tests "[presentation]" --rng-seed 1337)
    set_tests_properties(shark.client.presentation PROPERTIES LABELS "cpu;unit;client" TIMEOUT 20)
    add_test(NAME shark.client.gpu-resources COMMAND Tests "[gpu-resources]" --rng-seed 1337)
    set_tests_properties(shark.client.gpu-resources PROPERTIES LABELS "cpu;unit;client" TIMEOUT 20)
    add_test(NAME shark.client.offscreen COMMAND Tests "[offscreen]" --rng-seed 1337)
    set_tests_properties(shark.client.offscreen PROPERTIES LABELS "cpu;unit;client" TIMEOUT 20)
    add_test(NAME shark.client.scene-viewport COMMAND Tests "[scene-viewport]" --rng-seed 1337)
    set_tests_properties(shark.client.scene-viewport PROPERTIES LABELS "cpu;unit;client" TIMEOUT 60)
    add_test(NAME shark.client.scene-content COMMAND Tests "[scene-content]" --rng-seed 1337)
    set_tests_properties(shark.client.scene-content PROPERTIES LABELS "cpu;unit;client" TIMEOUT 60)
    add_test(NAME shark.client.prepared-package COMMAND Tests "[prepared-package]" --rng-seed 1337)
    set_tests_properties(shark.client.prepared-package PROPERTIES LABELS "cpu;unit;client;integration" TIMEOUT 60)
    add_test(NAME shark.client.scene-launch COMMAND Tests "[scene-launch]" --rng-seed 1337)
    set_tests_properties(shark.client.scene-launch PROPERTIES LABELS "cpu;unit;client" TIMEOUT 30)
    add_test(NAME shark.client.shader-bundle COMMAND Tests "[shader-bundle]" --rng-seed 1337)
    set_tests_properties(shark.client.shader-bundle PROPERTIES LABELS "cpu;unit;client" TIMEOUT 20)
    if(SHARK_NATIVE_WINDOW)
        # Explicit developer smoke, never launched by ordinary display-free CTest.
        add_executable(WindowSmoke window_smoke.cpp)
        target_include_directories(WindowSmoke PRIVATE "${PROJECT_SOURCE_DIR}/engine/client/src")
        target_link_libraries(WindowSmoke PRIVATE EngineClient)
        shark_configure_target(WindowSmoke)
        shark_classify_target(WindowSmoke test)
    endif()
    if(SHARK_NATIVE_GRAPHICS)
        # Explicit native device qualification; ordinary CTest stays GPU-free.
        add_executable(GraphicsDeviceSmoke graphics_device_smoke.cpp)
        target_include_directories(GraphicsDeviceSmoke PRIVATE "${PROJECT_SOURCE_DIR}")
        target_link_libraries(GraphicsDeviceSmoke PRIVATE EngineClient)
        shark_configure_target(GraphicsDeviceSmoke)
        shark_classify_target(GraphicsDeviceSmoke test)
        foreach(shark_offscreen_fixture IN ITEMS OffscreenSmoke OffscreenFaults CubeSmoke CubeFaults SceneRenderSmoke)
            if(shark_offscreen_fixture STREQUAL "OffscreenSmoke")
                set(shark_offscreen_source offscreen_smoke.cpp)
            elseif(shark_offscreen_fixture STREQUAL "CubeSmoke")
                set(shark_offscreen_source cube_smoke.cpp)
            elseif(shark_offscreen_fixture STREQUAL "CubeFaults")
                set(shark_offscreen_source cube_faults.cpp)
            elseif(shark_offscreen_fixture STREQUAL "SceneRenderSmoke")
                set(shark_offscreen_source scene_render_smoke.cpp)
            else()
                set(shark_offscreen_source offscreen_faults.cpp)
            endif()
            add_executable(${shark_offscreen_fixture} ${shark_offscreen_source})
            target_include_directories(${shark_offscreen_fixture} PRIVATE "${PROJECT_SOURCE_DIR}"
                "${PROJECT_SOURCE_DIR}/engine/client/src")
            target_link_libraries(${shark_offscreen_fixture} PRIVATE EngineClient)
            if(shark_offscreen_fixture STREQUAL "SceneRenderSmoke" AND TARGET EngineTools)
                set_property(TARGET SceneRenderSmoke PROPERTY SHARK_CLIENT_HOST TRUE)
                target_link_libraries(SceneRenderSmoke PRIVATE EngineTools Psapi)
                target_compile_definitions(SceneRenderSmoke PRIVATE
                    SHARK_CHARACTER_FIXTURE_DIRECTORY="${PROJECT_SOURCE_DIR}/tests/fixtures/gltf_character")
            endif()
            shark_configure_target(${shark_offscreen_fixture})
            shark_classify_target(${shark_offscreen_fixture} test)
        endforeach()
        add_executable(PresentationSmoke presentation_smoke.cpp)
        target_include_directories(PresentationSmoke PRIVATE "${PROJECT_SOURCE_DIR}")
        target_link_libraries(PresentationSmoke PRIVATE EngineClient)
        shark_configure_target(PresentationSmoke)
        shark_classify_target(PresentationSmoke test)
        add_executable(PresentationStress presentation_stress.cpp)
        target_include_directories(PresentationStress PRIVATE "${PROJECT_SOURCE_DIR}"
            "${PROJECT_SOURCE_DIR}/engine/client/src")
        target_link_libraries(PresentationStress PRIVATE EngineClient Psapi)
        shark_configure_target(PresentationStress)
        shark_classify_target(PresentationStress test)
        if(SHARK_SANITIZER STREQUAL "none")
            string(TOLOWER "${CMAKE_BUILD_TYPE}" shark_presentation_profile)
        else()
            set(shark_presentation_profile "asan")
        endif()
        target_compile_definitions(PresentationStress PRIVATE
            SHARK_GRAPHICS_PROFILE="${shark_presentation_profile}")

        file(SHA256 "${PROJECT_SOURCE_DIR}/dependencies.lock.json" shark_graphics_lock_sha256)
        file(GLOB_RECURSE shark_graphics_source_paths CONFIGURE_DEPENDS
            RELATIVE "${PROJECT_SOURCE_DIR}"
            "${PROJECT_SOURCE_DIR}/engine/core/*"
            "${PROJECT_SOURCE_DIR}/engine/client/*")
        list(FILTER shark_graphics_source_paths INCLUDE REGEX "(\\.(cpp|hpp|manifest)|/CMakeLists\\.txt)$")
        file(GLOB shark_graphics_cmake_paths CONFIGURE_DEPENDS RELATIVE "${PROJECT_SOURCE_DIR}"
            "${PROJECT_SOURCE_DIR}/cmake/*.cmake")
        list(APPEND shark_graphics_source_paths ${shark_graphics_cmake_paths}
            "CMakeLists.txt" "dependencies.lock.json" "engine/CMakeLists.txt"
            "tests/CMakeLists.txt" "tests/graphics_device_smoke.cpp" "probes/graphics/report.hpp")
        list(REMOVE_DUPLICATES shark_graphics_source_paths)
        list(SORT shark_graphics_source_paths)
        set(shark_graphics_source_material "")
        foreach(shark_graphics_source IN LISTS shark_graphics_source_paths)
            file(SHA256 "${PROJECT_SOURCE_DIR}/${shark_graphics_source}" shark_graphics_file_sha256)
            string(APPEND shark_graphics_source_material "${shark_graphics_source}\n${shark_graphics_file_sha256}\n")
            set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
                "${PROJECT_SOURCE_DIR}/${shark_graphics_source}")
        endforeach()
        string(SHA256 shark_graphics_source_sha256 "${shark_graphics_source_material}")
        target_compile_definitions(GraphicsDeviceSmoke PRIVATE
            SHARK_GRAPHICS_LOCK_SHA256="${shark_graphics_lock_sha256}"
            SHARK_GRAPHICS_SOURCE_SHA256="${shark_graphics_source_sha256}"
            SHARK_GRAPHICS_COMPILER="${CMAKE_CXX_COMPILER_ID}-${CMAKE_CXX_COMPILER_VERSION}")
        # Both fixtures hash their actual compiled inputs independently. Keep
        # this substitution in step with presentation_smoke.source_inputs().
        list(REMOVE_ITEM shark_graphics_source_paths "tests/graphics_device_smoke.cpp")
        list(APPEND shark_graphics_source_paths "tests/presentation_smoke.cpp")
        list(SORT shark_graphics_source_paths)
        set(shark_graphics_source_material "")
        foreach(shark_graphics_source IN LISTS shark_graphics_source_paths)
            file(SHA256 "${PROJECT_SOURCE_DIR}/${shark_graphics_source}" shark_graphics_file_sha256)
            string(APPEND shark_graphics_source_material "${shark_graphics_source}\n${shark_graphics_file_sha256}\n")
            set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
                "${PROJECT_SOURCE_DIR}/${shark_graphics_source}")
        endforeach()
        string(SHA256 shark_graphics_source_sha256 "${shark_graphics_source_material}")
        target_compile_definitions(PresentationSmoke PRIVATE
            SHARK_GRAPHICS_LOCK_SHA256="${shark_graphics_lock_sha256}"
            SHARK_GRAPHICS_SOURCE_SHA256="${shark_graphics_source_sha256}"
            SHARK_GRAPHICS_COMPILER="${CMAKE_CXX_COMPILER_ID}-${CMAKE_CXX_COMPILER_VERSION}")
        list(REMOVE_ITEM shark_graphics_source_paths "tests/presentation_smoke.cpp")
        foreach(shark_fixture IN ITEMS PresentationStress PresentationFaults OffscreenSmoke OffscreenFaults CubeSmoke CubeFaults SceneRenderSmoke)
            if(shark_fixture STREQUAL "PresentationStress")
                set(shark_fixture_source "tests/presentation_stress.cpp")
            elseif(shark_fixture STREQUAL "PresentationFaults")
                set(shark_fixture_source "tests/presentation_faults.cpp")
            elseif(shark_fixture STREQUAL "OffscreenSmoke")
                set(shark_fixture_source "tests/offscreen_smoke.cpp")
            elseif(shark_fixture STREQUAL "CubeSmoke")
                set(shark_fixture_source "tests/cube_smoke.cpp")
            elseif(shark_fixture STREQUAL "CubeFaults")
                set(shark_fixture_source "tests/cube_faults.cpp")
            elseif(shark_fixture STREQUAL "SceneRenderSmoke")
                set(shark_fixture_source "tests/scene_render_smoke.cpp")
            else()
                set(shark_fixture_source "tests/offscreen_faults.cpp")
            endif()
            set(shark_fixture_sources ${shark_graphics_source_paths} "${shark_fixture_source}")
            if(shark_fixture STREQUAL "SceneRenderSmoke")
                file(GLOB_RECURSE shark_crowd_tools CONFIGURE_DEPENDS RELATIVE "${PROJECT_SOURCE_DIR}"
                    "${PROJECT_SOURCE_DIR}/engine_tools/*.cpp" "${PROJECT_SOURCE_DIR}/engine_tools/*.hpp")
                list(APPEND shark_fixture_sources ${shark_crowd_tools} "engine_tools/CMakeLists.txt"
                    "tests/character_crowd.hpp" "tests/fixtures/gltf_character/rig.gltf"
                    "tests/fixtures/gltf_character/rig.bin")
            endif()
            list(SORT shark_fixture_sources)
            set(shark_fixture_material "")
            foreach(shark_source IN LISTS shark_fixture_sources)
                file(SHA256 "${PROJECT_SOURCE_DIR}/${shark_source}" shark_file_sha256)
                string(APPEND shark_fixture_material "${shark_source}\n${shark_file_sha256}\n")
                set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
                    "${PROJECT_SOURCE_DIR}/${shark_source}")
            endforeach()
            string(SHA256 shark_fixture_sha256 "${shark_fixture_material}")
            target_compile_definitions(${shark_fixture} PRIVATE
                SHARK_GRAPHICS_LOCK_SHA256="${shark_graphics_lock_sha256}"
                SHARK_GRAPHICS_SOURCE_SHA256="${shark_fixture_sha256}"
                SHARK_GRAPHICS_COMPILER="${CMAKE_CXX_COMPILER_ID}-${CMAKE_CXX_COMPILER_VERSION}")
        endforeach()
    endif()
endif()

foreach(shark_application IN ITEMS Runtime Editor)
    if(TARGET "${shark_application}")
        string(TOLOWER "${shark_application}" shark_application_lower)
        add_test(NAME "shark.${shark_application_lower}.cli"
            COMMAND "${CMAKE_COMMAND}"
                "-DSHARK_EXECUTABLE=$<TARGET_FILE:${shark_application}>"
                "-DSHARK_APPLICATION=${shark_application}"
                "-DSHARK_VERSION=${PROJECT_VERSION}"
                "-DSHARK_EDITOR_GUI=$<TARGET_EXISTS:Shark::ImGui>"
                -P "${CMAKE_CURRENT_SOURCE_DIR}/CheckCli.cmake")
        set_tests_properties("shark.${shark_application_lower}.cli" PROPERTIES
            LABELS "cpu;integration" TIMEOUT 30)
        add_test(NAME "shark.${shark_application_lower}.window-cli"
            COMMAND "${CMAKE_COMMAND}"
                "-DSHARK_EXECUTABLE=$<TARGET_FILE:${shark_application}>"
                "-DSHARK_NATIVE_WINDOW=${SHARK_NATIVE_WINDOW}"
                -P "${CMAKE_CURRENT_SOURCE_DIR}/CheckWindowCli.cmake")
        set_tests_properties("shark.${shark_application_lower}.window-cli" PROPERTIES
            LABELS "cpu;integration;client" TIMEOUT 30)
        add_test(NAME "shark.${shark_application_lower}.presentation-cli"
            COMMAND "${CMAKE_COMMAND}"
                "-DSHARK_EXECUTABLE=$<TARGET_FILE:${shark_application}>"
                "-DSHARK_NATIVE_GRAPHICS=${SHARK_NATIVE_GRAPHICS}"
                -P "${CMAKE_CURRENT_SOURCE_DIR}/CheckPresentationLaunchCli.cmake")
        set_tests_properties("shark.${shark_application_lower}.presentation-cli" PROPERTIES
            LABELS "cpu;integration;client" TIMEOUT 30)
    endif()
endforeach()
add_test(NAME shark.boundary.fixture
    COMMAND "${CMAKE_COMMAND}"
        "-DSHARK_SOURCE=${PROJECT_SOURCE_DIR}"
        "-DSHARK_FIXTURE_BINARY=${CMAKE_CURRENT_BINARY_DIR}/boundary-fixture"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/CheckBoundaryFixture.cmake")
set_tests_properties(shark.boundary.fixture PROPERTIES LABELS "cpu;boundary" TIMEOUT 30)

# Repository checks are supplied by the foundation tooling without making them
# dependencies of the runtime-only configuration.
set(Python3_FIND_STRATEGY LOCATION)
set(Python3_FIND_REGISTRY NEVER)
set(Python3_FIND_FRAMEWORK NEVER)
find_package(Python3 3.11 COMPONENTS Interpreter REQUIRED)
if(TARGET SceneRunner)
    add_test(NAME shark.tools.scene-qualification
        COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/tests/test_scene_qualification_process.py"
            --runner "$<TARGET_FILE:SceneRunner>" --build-dir "${PROJECT_BINARY_DIR}"
            --output "${CMAKE_CURRENT_BINARY_DIR}/scene-qualification.json")
    set_tests_properties(shark.tools.scene-qualification PROPERTIES LABELS "cpu;tooling;integration" TIMEOUT 90)

    add_test(NAME shark.tools.scene-execution
        COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/tests/test_scene_execution_process.py"
            --runner "$<TARGET_FILE:SceneRunner>"
            --output "${CMAKE_CURRENT_BINARY_DIR}/scene-execution-process.json")
    set_tests_properties(shark.tools.scene-execution PROPERTIES LABELS "cpu;tooling;integration" TIMEOUT 90)

    add_test(NAME shark.tooling.scene-execution-evidence
        COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/tests/test_scene_execution.py" -v)
    set_tests_properties(shark.tooling.scene-execution-evidence PROPERTIES LABELS "cpu;tooling;integration" TIMEOUT 90)

    add_test(NAME shark.tools.featureworld-process
        COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/tests/test_feature_world_process.py"
            --runner "$<TARGET_FILE:SceneRunner>"
            --fixture "${PROJECT_SOURCE_DIR}/assets/FeatureWorld"
            --manifest "${PROJECT_SOURCE_DIR}/docs/coverage/requirements.json"
            --output "${CMAKE_CURRENT_BINARY_DIR}/featureworld-process.json")
    set_tests_properties(shark.tools.featureworld-process PROPERTIES LABELS "cpu;tooling;integration" TIMEOUT 60)

    add_test(NAME shark.tools.scene-runner-process
        COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/tests/test_scene_runner_process.py"
            --runner "$<TARGET_FILE:SceneRunner>"
            --output "${CMAKE_CURRENT_BINARY_DIR}/scene-runner-process.json")
    set_tests_properties(shark.tools.scene-runner-process PROPERTIES LABELS "cpu;tooling;integration" TIMEOUT 60)
endif()
if(TARGET EngineStorage)
    add_test(NAME shark.server.gameplay-process
        COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/test_gameplay.py"
            --probe "$<TARGET_FILE:GameplayProbe>"
            --fixtures "${PROJECT_SOURCE_DIR}/tests/fixtures/network"
            --output "${CMAKE_CURRENT_BINARY_DIR}/gameplay-process.json")
    set_tests_properties(shark.server.gameplay-process PROPERTIES LABELS "cpu;server;physics;integration" TIMEOUT 240)
    add_test(NAME shark.storage.process
        COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/tests/test_storage_process.py"
            --probe "$<TARGET_FILE:StorageProcess>"
            --output "${CMAKE_CURRENT_BINARY_DIR}/storage-process.json")
    set_tests_properties(shark.storage.process PROPERTIES LABELS "cpu;integration;server" TIMEOUT 90)
    add_test(NAME shark.storage.characters-process
        COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/tests/test_storage_characters_process.py"
            --probe "$<TARGET_FILE:StorageCharacterProbe>"
            --fixtures "${PROJECT_SOURCE_DIR}/tests/fixtures/network"
            --output "${CMAKE_CURRENT_BINARY_DIR}/storage-characters-process.json")
    set_tests_properties(shark.storage.characters-process PROPERTIES LABELS "cpu;integration;server" TIMEOUT 180)
    add_test(NAME shark.storage.transactions-process
        COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/tests/test_storage_transactions_process.py"
            --probe "$<TARGET_FILE:StorageTransactionProbe>"
            --fixtures "${PROJECT_SOURCE_DIR}/tests/fixtures/network"
            --output "${CMAKE_CURRENT_BINARY_DIR}/storage-transactions-process.json")
    set_tests_properties(shark.storage.transactions-process PROPERTIES LABELS "cpu;integration;server" TIMEOUT 180)
    add_test(NAME shark.storage.recovery-process
        COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/tests/test_storage_recovery_process.py"
            --probe "$<TARGET_FILE:StorageRecoveryProbe>"
            --output "${CMAKE_CURRENT_BINARY_DIR}/storage-recovery-process.json")
    set_tests_properties(shark.storage.recovery-process PROPERTIES LABELS "cpu;integration;server" TIMEOUT 240)

    add_test(NAME shark.storage.migration-process
        COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/tests/test_storage_migration_process.py"
            --probe "$<TARGET_FILE:StorageMigrationProbe>"
            --fixtures "${PROJECT_SOURCE_DIR}/tests/fixtures/storage"
            --output "${CMAKE_CURRENT_BINARY_DIR}/storage-migration-process.json")
    set_tests_properties(shark.storage.migration-process PROPERTIES LABELS "cpu;integration;server" TIMEOUT 240)

    add_test(NAME shark.storage.integration-process
        COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/tests/test_storage_integration_process.py"
            --probe "$<TARGET_FILE:StorageIntegrationProbe>"
            --fixtures "${PROJECT_SOURCE_DIR}/tests/fixtures/network"
            --storage-fixtures "${PROJECT_SOURCE_DIR}/tests/fixtures/storage"
            --output "${CMAKE_CURRENT_BINARY_DIR}/storage-integration-process.json")
    set_tests_properties(shark.storage.integration-process PROPERTIES LABELS "cpu;integration;server" TIMEOUT 300)
endif()
if(TARGET ProjectFilesProcess)
    add_test(NAME shark.tools.asset-import-process
        COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/tests/test_asset_import_process.py"
            --probe "$<TARGET_FILE:AssetImportProcess>"
            --output "${CMAKE_CURRENT_BINARY_DIR}/asset-import-process.json")
    set_tests_properties(shark.tools.asset-import-process PROPERTIES LABELS "cpu;tooling;integration" TIMEOUT 120)
    add_test(NAME shark.tools.asset-jobs-process
        COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/tests/test_asset_jobs_process.py"
            --probe "$<TARGET_FILE:AssetImportProcess>"
            --output "${CMAKE_CURRENT_BINARY_DIR}/asset-jobs-process.json")
    set_tests_properties(shark.tools.asset-jobs-process PROPERTIES LABELS "cpu;tooling;integration" TIMEOUT 150)
    add_test(NAME shark.tools.gltf-process
        COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/tests/test_asset_jobs_process.py"
            --probe "$<TARGET_FILE:AssetImportProcess>" --gltf
            --output "${CMAKE_CURRENT_BINARY_DIR}/gltf-process.json")
    set_tests_properties(shark.tools.gltf-process PROPERTIES LABELS "cpu;tooling;integration" TIMEOUT 90)
    add_test(NAME shark.tools.project-files-process
        COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/tests/test_project_files_process.py"
            --probe "$<TARGET_FILE:ProjectFilesProcess>"
            --output "${CMAKE_CURRENT_BINARY_DIR}/project-files-process.json")
    set_tests_properties(shark.tools.project-files-process PROPERTIES LABELS "cpu;tooling;integration" TIMEOUT 90)
endif()

if(TARGET AuthoringRetryProbe)
    add_test(NAME shark.tools.authoring-retries-process
        COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/tests/test_authoring_retries_process.py"
            --probe "$<TARGET_FILE:AuthoringRetryProbe>"
            --output "${CMAKE_CURRENT_BINARY_DIR}/authoring-retries-process.json" --rng-seed 1337)
    set_tests_properties(shark.tools.authoring-retries-process PROPERTIES LABELS "cpu;tooling;integration" TIMEOUT 90)
endif()
add_executable(NetworkProbe network_probe.cpp)
target_link_libraries(NetworkProbe PRIVATE EngineCore)
shark_configure_target(NetworkProbe)
shark_classify_target(NetworkProbe test)
add_test(NAME shark.core.net-process
    COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/test_network_transport.py"
        --probe "$<TARGET_FILE:NetworkProbe>"
        --fixtures "${PROJECT_SOURCE_DIR}/tests/fixtures/network"
        --output "${CMAKE_CURRENT_BINARY_DIR}/network-process.json")
set_tests_properties(shark.core.net-process PROPERTIES LABELS "cpu;integration;server" TIMEOUT 60)
add_executable(SessionProbe session_probe.cpp)
target_link_libraries(SessionProbe PRIVATE EngineCore)
shark_configure_target(SessionProbe)
shark_classify_target(SessionProbe test)
add_test(NAME shark.core.net-sessions-process
    COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/test_network_sessions.py"
        --probe "$<TARGET_FILE:SessionProbe>"
        --fixtures "${PROJECT_SOURCE_DIR}/tests/fixtures/network"
        --output "${CMAKE_CURRENT_BINARY_DIR}/network-sessions.json")
set_tests_properties(shark.core.net-sessions-process PROPERTIES LABELS "cpu;integration;server" TIMEOUT 90)
add_executable(ReplicationProbe replication_probe.cpp)
target_link_libraries(ReplicationProbe PRIVATE EngineCore)
shark_configure_target(ReplicationProbe)
shark_classify_target(ReplicationProbe test)
add_test(NAME shark.core.net-replication-process
    COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/test_network_replication.py"
        --probe "$<TARGET_FILE:ReplicationProbe>"
        --fixtures "${PROJECT_SOURCE_DIR}/tests/fixtures/network"
        --output "${CMAKE_CURRENT_BINARY_DIR}/replication-process.json")
set_tests_properties(shark.core.net-replication-process PROPERTIES LABELS "cpu;integration;server" TIMEOUT 90)
add_executable(NetInterestProbe net_interest_probe.cpp)
target_link_libraries(NetInterestProbe PRIVATE EngineCore)
shark_configure_target(NetInterestProbe)
shark_classify_target(NetInterestProbe test)
add_test(NAME shark.core.net-interest-process
    COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/test_net_interest.py"
        --probe "$<TARGET_FILE:NetInterestProbe>"
        --fixtures "${PROJECT_SOURCE_DIR}/tests/fixtures/network"
        --output "${CMAKE_CURRENT_BINARY_DIR}/interest-process.json")
set_tests_properties(shark.core.net-interest-process PROPERTIES LABELS "cpu;integration;server" TIMEOUT 120)
add_executable(NetAdversityProbe net_adversity_probe.cpp)
target_link_libraries(NetAdversityProbe PRIVATE EngineCore)
shark_configure_target(NetAdversityProbe)
shark_classify_target(NetAdversityProbe test)
add_test(NAME shark.core.net-adversity-process
    COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/test_net_adversity.py"
        --probe "$<TARGET_FILE:NetAdversityProbe>"
        --fixtures "${PROJECT_SOURCE_DIR}/tests/fixtures/network"
        --output "${CMAKE_CURRENT_BINARY_DIR}/adversity-process.json")
set_tests_properties(shark.core.net-adversity-process PROPERTIES LABELS "cpu;integration;server" TIMEOUT 360)
foreach(shark_tooling_fixture IN ITEMS presentation-stress presentation-faults runtime-package shader-pipeline offscreen-smoke offscreen-faults cube-smoke cube-faults scene-render-smoke runtime-scene-smoke)
    string(REPLACE "-" "_" shark_tooling_source "${shark_tooling_fixture}")
    add_test(NAME "shark.tooling.${shark_tooling_fixture}"
        COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/tests/test_${shark_tooling_source}.py" -v)
    set_tests_properties("shark.tooling.${shark_tooling_fixture}" PROPERTIES
        LABELS "cpu;tooling" TIMEOUT 30 WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}")
endforeach()
if(TARGET RuntimeScenePrepare)
    set(shark_export_runtime_argument)
    if(TARGET Runtime)
        list(APPEND shark_export_runtime_argument --runtime "$<TARGET_FILE:Runtime>")
    endif()
    add_test(NAME shark.tools.client-export-process
        COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/tests/test_client_export_process.py"
            --exporter "$<TARGET_FILE:ExportContent>" --prepare "$<TARGET_FILE:RuntimeScenePrepare>"
            ${shark_export_runtime_argument} -v)
    set_tests_properties(shark.tools.client-export-process PROPERTIES
        LABELS "cpu;integration;tooling" TIMEOUT 60 WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}")
    add_test(NAME shark.tools.runtime-scene-prepare
        COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/runtime_scene_smoke.py"
            --prepare-only --prepare-executable "$<TARGET_FILE:RuntimeScenePrepare>")
    set_tests_properties(shark.tools.runtime-scene-prepare PROPERTIES
        LABELS "cpu;integration;tooling" TIMEOUT 60 WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}")
endif()
if(TARGET SharkAuthor)
    if(TARGET EditorHandoff)
        add_test(NAME shark.editor.handoff-process
            COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/tests/test_editor_handoff_process.py"
                --author "$<TARGET_FILE:SharkAuthor>" --editor-handoff "$<TARGET_FILE:EditorHandoff>"
                --scratch-parent "${CMAKE_CURRENT_BINARY_DIR}/editor-handoff" -v)
        set_tests_properties(shark.editor.handoff-process PROPERTIES
            LABELS "cpu;editor;integration" TIMEOUT 120 WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}")
    endif()
    add_executable(AuthoringProtocolTests authoring_protocol_tests.cpp authoring_protocol_file_tests.cpp)
    add_executable(AuthoringWorldCellTests authoring_world_cell_tests.cpp ../editor/project_session.cpp ../editor/console_log.cpp ../editor/world_cell_panel.cpp)
    target_link_libraries(AuthoringWorldCellTests PRIVATE EngineTools nlohmann_json::nlohmann_json Catch2::Catch2WithMain)
    target_include_directories(AuthoringWorldCellTests PRIVATE "${PROJECT_SOURCE_DIR}/engine_tools/src")
    shark_configure_target(AuthoringWorldCellTests)
    shark_classify_target(AuthoringWorldCellTests test)
    add_test(NAME shark.tools.world-cell-authoring COMMAND AuthoringWorldCellTests "[world-cell-authoring]" --rng-seed 1337)
    set_tests_properties(shark.tools.world-cell-authoring PROPERTIES LABELS "cpu;tooling;editor;integration" TIMEOUT 60 WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}")
    add_executable(AuthoringPrefabTests authoring_prefab_tests.cpp)
    target_link_libraries(AuthoringPrefabTests PRIVATE EngineTools nlohmann_json::nlohmann_json Catch2::Catch2WithMain)
    shark_configure_target(AuthoringPrefabTests)
    shark_classify_target(AuthoringPrefabTests test)
    add_test(NAME shark.tools.authoring-prefabs
        COMMAND AuthoringPrefabTests "[authoring-prefabs]" --rng-seed 1337)
    set_tests_properties(shark.tools.authoring-prefabs PROPERTIES
        LABELS "cpu;tooling;unit;integration" TIMEOUT 60 WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}")
    target_link_libraries(AuthoringProtocolTests PRIVATE EngineTools Catch2::Catch2WithMain)
    target_include_directories(AuthoringProtocolTests PRIVATE "${PROJECT_SOURCE_DIR}/engine_tools/src")
    shark_configure_target(AuthoringProtocolTests)
    shark_classify_target(AuthoringProtocolTests test)
    add_test(NAME shark.tools.authoring-protocol
        COMMAND AuthoringProtocolTests "[authoring-protocol]" --rng-seed 1337)
    set_tests_properties(shark.tools.authoring-protocol PROPERTIES LABELS "cpu;unit;tooling" TIMEOUT 60)
    add_test(NAME shark.tools.authoring-protocol-process
        COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/tests/test_authoring_protocol_process.py"
            --author "$<TARGET_FILE:SharkAuthor>" -v)
    set_tests_properties(shark.tools.authoring-protocol-process PROPERTIES
        LABELS "cpu;tooling;integration" TIMEOUT 60 WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}")
    add_test(NAME shark.tools.authoring-prefab-process
        COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tests/authoring_prefab_process.py"
            --author "$<TARGET_FILE:SharkAuthor>")
    set_tests_properties(shark.tools.authoring-prefab-process PROPERTIES
        LABELS "cpu;tooling;integration" TIMEOUT 60 WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}")
    add_test(NAME shark.tools.authoring-editing-process
        COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/tests/test_authoring_editing_process.py"
            --author "$<TARGET_FILE:SharkAuthor>" -v)
    set_tests_properties(shark.tools.authoring-editing-process PROPERTIES
        LABELS "cpu;tooling;integration" TIMEOUT 60 WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}")
    add_test(NAME shark.tools.authoring-import-process
        COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/tests/test_authoring_import_process.py"
            --author "$<TARGET_FILE:SharkAuthor>" -v)
    set_tests_properties(shark.tools.authoring-import-process PROPERTIES
        LABELS "cpu;tooling;integration" TIMEOUT 60 WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}")
    add_test(NAME shark.tools.authoring-execution-process
        COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/tests/test_authoring_execution_process.py"
            --author "$<TARGET_FILE:SharkAuthor>" -v)
    set_tests_properties(shark.tools.authoring-execution-process PROPERTIES
        LABELS "cpu;tooling;integration" TIMEOUT 60 WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}")
    add_test(NAME shark.tools.authoring-workflow-process
        COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/tests/test_authoring_workflow_process.py"
            --author "$<TARGET_FILE:SharkAuthor>" -v)
    set_tests_properties(shark.tools.authoring-workflow-process PROPERTIES
        LABELS "cpu;tooling;integration" TIMEOUT 60 WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}")
    if(WIN32)
        add_test(NAME shark.tools.authoring-export-controls
            COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/tests/test_authoring_export_controls.py"
                --author "$<TARGET_FILE:SharkAuthor>" -v)
        set_tests_properties(shark.tools.authoring-export-controls PROPERTIES
            LABELS "cpu;tooling;integration" TIMEOUT 60 WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}")
    endif()
endif()
set_tests_properties(shark.tooling.runtime-package PROPERTIES LABELS "cpu;tooling;boundary")
if(TARGET OffscreenSmoke)
    add_test(NAME shark.client.offscreen-cli
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/check_offscreen_cli.py"
            --executable "$<TARGET_FILE:OffscreenSmoke>")
    set_tests_properties(shark.client.offscreen-cli PROPERTIES
        LABELS "cpu;integration;client" TIMEOUT 30 WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}")
endif()
if(TARGET SceneRenderSmoke)
    add_test(NAME shark.client.scene-render-cli
        COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/scene_render_smoke.py"
            --executable "$<TARGET_FILE:SceneRenderSmoke>" --cli-only)
    set_tests_properties(shark.client.scene-render-cli PROPERTIES
        LABELS "cpu;integration;client" TIMEOUT 30 WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}")
endif()
if(TARGET CubeSmoke)
    add_test(NAME shark.client.cube-cli
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/check_cube_cli.py"
            --executable "$<TARGET_FILE:CubeSmoke>")
    set_tests_properties(shark.client.cube-cli PROPERTIES
        LABELS "cpu;integration;client" TIMEOUT 30 WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}")
endif()
if(TARGET CubeFaults)
    add_test(NAME shark.client.cube-faults-cli
        COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/cube_faults.py"
            --executable "$<TARGET_FILE:CubeFaults>" --cli-only)
    set_tests_properties(shark.client.cube-faults-cli PROPERTIES
        LABELS "cpu;integration;client" TIMEOUT 30 WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}")
endif()
if(TARGET OffscreenFaults)
    add_test(NAME shark.client.offscreen-faults-cli
        COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/offscreen_faults.py"
            --executable "$<TARGET_FILE:OffscreenFaults>" --cli-only)
    set_tests_properties(shark.client.offscreen-faults-cli PROPERTIES
        LABELS "cpu;integration;client" TIMEOUT 30 WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}")
endif()
if(TARGET PresentationFaults)
    add_test(NAME shark.client.presentation-faults
        COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/presentation_faults.py"
            --executable "$<TARGET_FILE:PresentationFaults>" --mode cpu)
    set_tests_properties(shark.client.presentation-faults PROPERTIES
        LABELS "cpu;integration;client" TIMEOUT 45 WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}")
endif()
if(TARGET PresentationStress)
    add_test(NAME shark.client.presentation-stress-cli
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/check_presentation_stress_cli.py"
            --executable "$<TARGET_FILE:PresentationStress>")
    set_tests_properties(shark.client.presentation-stress-cli PROPERTIES
        LABELS "cpu;integration;client" TIMEOUT 30 WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}")
endif()
add_test(NAME shark.tooling.graphics-device-evidence
    COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/tests/test_graphics_device_smoke.py" -v)
set_tests_properties(shark.tooling.graphics-device-evidence PROPERTIES
    LABELS "cpu;tooling" TIMEOUT 15 WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}")
add_test(NAME shark.tooling.presentation-evidence
    COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/tests/test_presentation_smoke.py" -v)
set_tests_properties(shark.tooling.presentation-evidence PROPERTIES
    LABELS "cpu;tooling" TIMEOUT 15 WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}")
if(TARGET GraphicsDeviceSmoke)
    add_test(NAME shark.client.graphics-cli
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/check_graphics_device_cli.py"
            --executable "$<TARGET_FILE:GraphicsDeviceSmoke>")
    set_tests_properties(shark.client.graphics-cli PROPERTIES
        LABELS "cpu;integration;client" TIMEOUT 30 WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}")
endif()
if(TARGET PresentationSmoke)
    add_test(NAME shark.client.presentation-cli
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/check_presentation_cli.py"
            --executable "$<TARGET_FILE:PresentationSmoke>")
    set_tests_properties(shark.client.presentation-cli PROPERTIES
        LABELS "cpu;integration;client" TIMEOUT 30 WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}")
endif()
if(TARGET Server)
    add_test(NAME shark.server.lifecycle
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/check_server.py"
            --executable "$<TARGET_FILE:Server>" --expected-version "${PROJECT_VERSION}")
    set_tests_properties(shark.server.lifecycle PROPERTIES LABELS "cpu;server;integration" TIMEOUT 60)
endif()
add_test(NAME shark.tooling.processes
    COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/tests/test_process_runner.py" -v)
set_tests_properties(shark.tooling.processes PROPERTIES LABELS "cpu;tooling" TIMEOUT 30
    WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}")
add_test(NAME shark.tooling.sources
    COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/tests/test_clean_source.py" -v)
set_tests_properties(shark.tooling.sources PROPERTIES LABELS "cpu;tooling" TIMEOUT 15
    WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}")
add_test(NAME shark.contract
    COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/validate_contract.py" --self-test)
set_tests_properties(shark.contract PROPERTIES LABELS "cpu;contract" TIMEOUT 30
    WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}")
if(EXISTS "${PROJECT_SOURCE_DIR}/tools/check_repository.py")
    add_test(NAME shark.repository
        COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/check_repository.py")
    set_tests_properties(shark.repository PROPERTIES LABELS "cpu;contract" TIMEOUT 30
        WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}")
endif()

add_test(NAME shark.tooling.server-closure
    COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/tests/test_server_closure.py" -v)
set_tests_properties(shark.tooling.server-closure PROPERTIES
    LABELS "cpu;tooling;boundary;server" TIMEOUT 30
    WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}")
add_test(NAME shark.boundary.headers
    COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/tests/check_server_header_fixture.py"
        --cmake "${CMAKE_COMMAND}" --ninja "${CMAKE_MAKE_PROGRAM}" --compiler "${CMAKE_CXX_COMPILER}"
        --source-dir "${PROJECT_SOURCE_DIR}/tests/boundary_fixture/header_leak"
        --build-dir "${CMAKE_CURRENT_BINARY_DIR}/header-fixture")
set_tests_properties(shark.boundary.headers PROPERTIES LABELS "cpu;tooling;boundary;server" TIMEOUT 60
    WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}")
add_test(NAME shark.tooling.headless-environment
    COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/tests/test_headless_environment.py" -v)
set_tests_properties(shark.tooling.headless-environment PROPERTIES LABELS "cpu;tooling;server" TIMEOUT 15
    WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}")

add_test(NAME shark.tooling.graphics-evidence
    COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/tests/test_graphics_probe.py" -v)
set_tests_properties(shark.tooling.graphics-evidence PROPERTIES LABELS "cpu;tooling" TIMEOUT 15
    WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}")

# Nested disconnected configures may use only their parent graph's inputs.
set(shark_audio_fixture_args)
if(TARGET SharkMiniaudio OR TARGET SharkMiniaudioWasapi OR TARGET SharkAudioCodecs)
    list(APPEND shark_audio_fixture_args --audio-archives "${SHARK_AUDIO_ARCHIVE_DIR}")
endif()
if(TARGET EngineClient)
    list(APPEND shark_audio_fixture_args --client-audio)
endif()
set(shark_storage_fixture_args)
if(TARGET EngineStorage)
    list(APPEND shark_storage_fixture_args --sqlite-archive "${SHARK_SQLITE_ARCHIVE_INPUT}")
    set(shark_storage_json_fixture_args)
    if(TARGET EngineTools)
        list(APPEND shark_storage_json_fixture_args --json-archive "${SHARK_JSON_ARCHIVE_INPUT}"
            --cgltf-archive "${SHARK_CGLTF_ARCHIVE_INPUT}" --image-archive "${SHARK_IMAGE_ARCHIVE_INPUT}")
    endif()
    add_test(NAME shark.tooling.storage-dependencies
        COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/tests/test_storage_dependencies.py"
            --cmake "${CMAKE_COMMAND}" --ninja "${CMAKE_MAKE_PROGRAM}"
            --compiler "${CMAKE_CXX_COMPILER}" --c-compiler "${CMAKE_C_COMPILER}"
            --entt-archive "${SHARK_EnTT_ARCHIVE}" --glm-archive "${SHARK_GLM_ARCHIVE_INPUT}"
            --mbedtls-archive "${SHARK_MbedTLS_ARCHIVE_INPUT}"
            --jolt-archive "${SHARK_JOLT_ARCHIVE_INPUT}"
            --lua-archive "${SHARK_LUA_ARCHIVE_INPUT}"
            --sqlite-archive "${SHARK_SQLITE_ARCHIVE_INPUT}"
            ${shark_storage_json_fixture_args} ${shark_audio_fixture_args} -v)
    set_tests_properties(shark.tooling.storage-dependencies PROPERTIES
        LABELS "cpu;tooling;boundary;server" TIMEOUT 240 WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}")
endif()

add_test(NAME shark.tooling.graphics-dependencies
    COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/tests/test_graphics_dependencies.py"
        --cmake "${CMAKE_COMMAND}" --ninja "${CMAKE_MAKE_PROGRAM}"
        --compiler "${CMAKE_CXX_COMPILER}" --entt-archive "${SHARK_EnTT_ARCHIVE}"
        --glm-archive "${SHARK_GLM_ARCHIVE_INPUT}" --c-compiler "${CMAKE_C_COMPILER}"
        --mbedtls-archive "${SHARK_MbedTLS_ARCHIVE_INPUT}"
        --jolt-archive "${SHARK_JOLT_ARCHIVE_INPUT}" --lua-archive "${SHARK_LUA_ARCHIVE_INPUT}"
        ${shark_storage_fixture_args} ${shark_audio_fixture_args} -v)
set_tests_properties(shark.tooling.graphics-dependencies PROPERTIES LABELS "cpu;tooling;boundary" TIMEOUT 240
    WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}")

add_test(NAME shark.tooling.scene-dependencies
    COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/tests/test_scene_dependencies.py"
        --cmake "${CMAKE_COMMAND}" --ninja "${CMAKE_MAKE_PROGRAM}"
        --compiler "${CMAKE_CXX_COMPILER}" --entt-archive "${SHARK_EnTT_ARCHIVE}"
        --glm-archive "${SHARK_GLM_ARCHIVE_INPUT}" --c-compiler "${CMAKE_C_COMPILER}"
        --mbedtls-archive "${SHARK_MbedTLS_ARCHIVE_INPUT}"
        --jolt-archive "${SHARK_JOLT_ARCHIVE_INPUT}" --lua-archive "${SHARK_LUA_ARCHIVE_INPUT}" ${shark_storage_fixture_args} -v)
set_tests_properties(shark.tooling.scene-dependencies PROPERTIES LABELS "cpu;tooling;boundary;server" TIMEOUT 240
    WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}")

add_test(NAME shark.tooling.physics-dependencies
    COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/tests/test_physics_dependencies.py"
        --archive "${SHARK_JOLT_ARCHIVE_INPUT}" -v)
set_tests_properties(shark.tooling.physics-dependencies PROPERTIES LABELS "cpu;tooling;boundary;physics" TIMEOUT 60
    WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}")

add_test(NAME shark.tooling.lua-dependencies
    COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/tests/test_lua_dependency.py"
        --archive "${SHARK_LUA_ARCHIVE_INPUT}" -v)
set_tests_properties(shark.tooling.lua-dependencies PROPERTIES LABELS "cpu;tooling;boundary;lua" TIMEOUT 60
    WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}")

if(TARGET EngineTools)
    add_test(NAME shark.tooling.source-document-dependencies
        COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/tests/test_source_document_dependencies.py"
            --cmake "${CMAKE_COMMAND}" --ninja "${CMAKE_MAKE_PROGRAM}"
            --compiler "${CMAKE_CXX_COMPILER}" --c-compiler "${CMAKE_C_COMPILER}"
            --entt-archive "${SHARK_EnTT_ARCHIVE}" --glm-archive "${SHARK_GLM_ARCHIVE_INPUT}"
            --mbedtls-archive "${SHARK_MbedTLS_ARCHIVE_INPUT}" --json-archive "${SHARK_JSON_ARCHIVE_INPUT}"
            --jolt-archive "${SHARK_JOLT_ARCHIVE_INPUT}"
            --lua-archive "${SHARK_LUA_ARCHIVE_INPUT}"
            --cgltf-archive "${SHARK_CGLTF_ARCHIVE_INPUT}"
            --image-archive "${SHARK_IMAGE_ARCHIVE_INPUT}"
            --scratch-parent "${CMAKE_BINARY_DIR}/tooling-scratch"
            ${shark_storage_fixture_args} ${shark_audio_fixture_args} -v)
    set_tests_properties(shark.tooling.source-document-dependencies PROPERTIES
        LABELS "cpu;tooling;boundary" TIMEOUT 240 WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}")
endif()

add_test(NAME shark.tooling.graphics-tools
    COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/tests/test_graphics_tools.py" -v)
set_tests_properties(shark.tooling.graphics-tools PROPERTIES LABELS "cpu;tooling" TIMEOUT 15
    WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}")

add_test(NAME shark.tooling.graphics-validation
    COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/tests/test_graphics_validation.py" -v)
set_tests_properties(shark.tooling.graphics-validation PROPERTIES LABELS "cpu;tooling" TIMEOUT 30
    WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}")

add_test(NAME shark.tooling.graphics-package
    COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/tests/test_graphics_package.py" -v)
set_tests_properties(shark.tooling.graphics-package PROPERTIES LABELS "cpu;tooling;boundary" TIMEOUT 30
    WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}")

add_test(NAME shark.tooling.graphics-package-linux
    COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/tests/test_graphics_package_linux.py" -v)
set_tests_properties(shark.tooling.graphics-package-linux PROPERTIES LABELS "cpu;tooling;boundary" TIMEOUT 30
    WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}")

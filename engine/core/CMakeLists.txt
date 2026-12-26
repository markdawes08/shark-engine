configure_file(../version_config.hpp.in "${CMAKE_CURRENT_BINARY_DIR}/generated/version_config.hpp" @ONLY)
add_library(EngineCore STATIC
    src/audio_clip.cpp
    src/audio_components.cpp
    src/bootstrap.cpp
    src/content_digest.cpp
    src/combat_rules.cpp
    src/crypto_runtime.cpp
    src/error.cpp
    src/input_actions.cpp
    src/log.cpp
    src/lua_vm.cpp
    src/name.cpp
    src/offline_simulation.cpp
    src/physics.cpp
    src/physics_components.cpp
    src/character_animation.cpp
    src/character_appearance.cpp
    src/character_asset.cpp
    src/prepared_assets.cpp
    src/prepared_scene.cpp
    src/prepared_startup.cpp
    src/project_path.cpp
    src/render_components.cpp
    src/render_math.cpp
    src/runtime_prefab.cpp
    src/scene.cpp
    src/scene_render.cpp
    src/schema.cpp
    src/script_components.cpp
    src/script_runtime.cpp
    src/net_wire.cpp
    src/net_fault_link.cpp
    src/net_transport.cpp
    src/net_session.cpp
    src/net_session_wire.cpp
    src/net_movement_wire.cpp
    src/net_movement_prediction.cpp
    src/net_combat_wire.cpp
    src/net_combat_client.cpp
    src/net_character_motion.cpp
    src/net_replication.cpp
    src/net_replication_wire.cpp
    src/net_interest.cpp
    src/server_application.cpp
    src/server_config.cpp
    src/shutdown_signals.cpp
    src/stable_id.cpp
    src/time.cpp
    src/transform.cpp
    src/world_cell.cpp
    src/world_cell_io.cpp
    src/world_cell_residency.cpp
    src/world_geometry.cpp
    src/world_navigation.cpp
    src/world_traversal.cpp
    src/world_position.cpp)
target_include_directories(EngineCore PUBLIC ../include include PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")
# Standard-library sleeping and ordinary worker synchronization use the OS thread
# runtime. No fetched dependency, worker pool or presentation service is introduced.
find_package(Threads REQUIRED)
get_target_property(shark_threads_global Threads::Threads IMPORTED_GLOBAL)
if(NOT shark_threads_global)
    set_property(TARGET Threads::Threads PROPERTY IMPORTED_GLOBAL TRUE)
endif()
shark_classify_target(Threads::Threads core)
target_link_libraries(EngineCore PUBLIC Threads::Threads SharkMath)
target_link_libraries(EngineCore PRIVATE EnTT::EnTT SharkTLS_mbedtls SharkPhysics_jolt SharkLua)
if(WIN32)
    # Windows OS entropy for persistent UUIDs; no third-party or presentation dependency.
    find_library(SHARK_WINDOWS_BCRYPT_LIBRARY NAMES bcrypt REQUIRED)
    add_library(SharkWindowsEntropy STATIC IMPORTED GLOBAL)
    set_target_properties(SharkWindowsEntropy PROPERTIES
        IMPORTED_LOCATION "${SHARK_WINDOWS_BCRYPT_LIBRARY}")
    shark_classify_target(SharkWindowsEntropy core)
    target_link_libraries(EngineCore PRIVATE SharkWindowsEntropy)
endif()
shark_configure_target(EngineCore)
shark_classify_target(EngineCore core)

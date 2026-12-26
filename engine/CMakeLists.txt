add_subdirectory(core)

if(SHARK_BUILD_CLIENT OR SHARK_BUILD_TOOLS)
    add_subdirectory(audio)
endif()

# Gate window and graphics presentation independently of offline audio.
if(SHARK_BUILD_CLIENT)
    add_subdirectory(client)
    add_library(Engine INTERFACE)
    target_link_libraries(Engine INTERFACE EngineClient)
    shark_classify_target(Engine client)
endif()

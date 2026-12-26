# CPU playback is shared by client Runtime and the headless authoring host.
add_library(EngineAudio STATIC src/audio_buffer.cpp src/audio_mixer.cpp
    src/scene_audio.cpp src/offline_audio.cpp src/combat_audio.cpp)
target_include_directories(EngineAudio PUBLIC include)
target_link_libraries(EngineAudio PUBLIC EngineCore PRIVATE SharkMiniaudio)
shark_configure_target(EngineAudio)
shark_classify_target(EngineAudio audio)

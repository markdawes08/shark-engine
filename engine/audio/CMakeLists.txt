# Compile the mixer and its private implementation with matching miniaudio flags.
function(shark_playback_library target dependency domain)
    add_library(${target} STATIC src/audio_buffer.cpp src/audio_mixer.cpp
        src/scene_audio.cpp src/offline_audio.cpp src/combat_audio.cpp)
    target_include_directories(${target} PUBLIC include)
    target_link_libraries(${target} PUBLIC EngineCore PRIVATE ${dependency})
    # Reject accidental links to two different implementations in a mixed host.
    set_property(TARGET ${target} PROPERTY INTERFACE_SHARK_AUDIO_PROFILE ${domain})
    set_property(TARGET ${target} APPEND PROPERTY COMPATIBLE_INTERFACE_STRING SHARK_AUDIO_PROFILE)
    shark_configure_target(${target})
    shark_classify_target(${target} ${domain})
endfunction()

if(TARGET SharkMiniaudio)
    shark_playback_library(EngineAudio SharkMiniaudio audio)
endif()
if(TARGET SharkMiniaudioWasapi)
    shark_playback_library(EngineAudioWasapi SharkMiniaudioWasapi client)
    target_sources(EngineAudioWasapi PRIVATE ../client/src/audio_output_win32.cpp)
endif()

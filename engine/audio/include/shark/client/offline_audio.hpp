#pragma once

#include "shark/offline_simulation.hpp"
#include "shark/prepared_startup.hpp"

namespace shark::client {

// The simulation owns the mixer through its sink. Only the bounded observation
// survives stop. A disengaged audio span is the legacy non-audio profile.
struct ClientSimulation {
    std::unique_ptr<OfflineSimulation> simulation;
    std::shared_ptr<const PlayAudioStats> audio;
};

[[nodiscard]] Result<ClientSimulation>
start_client_simulation(std::unique_ptr<LoadedPreparedScene> loaded,
                        std::span<const ScriptSourceSnapshot> scripts,
                        std::optional<std::span<const PreparedAudioClip>> audio);
} // namespace shark::client

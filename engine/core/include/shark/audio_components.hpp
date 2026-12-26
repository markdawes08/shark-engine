#pragma once

#include "shark/asset_id.hpp"

namespace shark {

inline constexpr double audio_source_maximum_distance = 1'000'000.0;

// Presentation data only. The client resolves clip references and owns voices.
// Distances are in meters, measured from the listener to the source.
struct AudioSource {
    AssetId clip;
    double volume{1.0};
    bool looping{false};
    bool spatial{true};
    double min_distance{1.0};
    double max_distance{50.0};
    bool enabled{true};
    bool play_on_start{false};
    bool operator==(const AudioSource&) const = default;
};

struct AudioListener {
    bool enabled{true};
    bool operator==(const AudioListener&) const = default;
};

[[nodiscard]] Result<AudioSource> validate_audio_source(AudioSource source);
[[nodiscard]] Result<AudioListener> validate_audio_listener(AudioListener listener);

} // namespace shark

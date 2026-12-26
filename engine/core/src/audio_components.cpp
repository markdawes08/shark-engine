#include "shark/audio_components.hpp"

#include <cmath>

namespace shark {

Result<AudioSource> validate_audio_source(AudioSource source) {
    // AssetId guarantees a non-nil UUIDv4. Content resolution belongs to Client.
    if (!std::isfinite(source.volume) || source.volume < 0.0 || source.volume > 1.0)
        return Error{ErrorCode::invalid_argument,
                     "Audio volume must be finite and in [0, 1]",
                     {"audio-source.validate"}};
    if (!std::isfinite(source.min_distance) || !std::isfinite(source.max_distance) ||
        source.min_distance < 0.0 || source.min_distance >= source.max_distance ||
        source.max_distance > audio_source_maximum_distance)
        return Error{ErrorCode::invalid_argument,
                     "Audio distances must be finite with 0 <= min < max <= 1000000 meters",
                     {"audio-source.validate"}};
    return source;
}

Result<AudioListener> validate_audio_listener(AudioListener listener) {
    // All local states are valid. Active listener selection belongs to Client.
    return listener;
}

} // namespace shark

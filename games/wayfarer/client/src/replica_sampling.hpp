#pragma once

#include <shark/net/replication.hpp>

#include <chrono>
#include <optional>

namespace shark::wayfarer::detail {

inline constexpr MonotonicTime replica_sample_delay = std::chrono::milliseconds{100};

// Retain the final rebuild until it is installed, including while iconified.
class ReplicaSamplingWindow {
  public:
    void changed(MonotonicTime now) {
        until_ = now + replica_sample_delay;
    }
    void clear() {
        until_.reset();
    }
    [[nodiscard]] bool pending() const {
        return until_.has_value();
    }
    void installed(MonotonicTime now) {
        if (until_ && now >= *until_)
            until_.reset();
    }

  private:
    std::optional<MonotonicTime> until_;
};

} // namespace shark::wayfarer::detail

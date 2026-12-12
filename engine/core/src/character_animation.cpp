#include "shark/character_animation.hpp"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <new>

namespace shark {
namespace {

Error animation_error(const char* operation, const char* message,
                      ErrorCode code = ErrorCode::invalid_argument) {
    return {code, message, {.operation = operation}};
}

Error allocation_error(const char* operation) {
    return animation_error(operation, "Character animation allocation failed",
                           ErrorCode::execution_failed);
}

Error pose_error(Error error, const char* operation, std::string location) {
    error.context.operation = operation;
    error.message = std::move(location) + ": " + error.message;
    return error;
}

Result<CharacterPose> compose_pose(const CharacterAsset& asset, std::vector<Transform> locals,
                                   const char* operation) {
    CharacterPose pose{std::move(locals), {}, {}};
    pose.node_to_asset.reserve(asset.nodes.size());
    for (std::size_t i = 0; i < asset.nodes.size(); ++i) {
        auto local = canonicalize_transform(pose.locals[i]);
        if (!local)
            return pose_error(std::move(local).error(), operation, "Node " + std::to_string(i));
        pose.locals[i] = local.value();
        auto matrix = transform_matrix(local.value());
        if (!matrix)
            return pose_error(std::move(matrix).error(), operation, "Node " + std::to_string(i));
        if (const auto parent = asset.nodes[i].parent) {
            matrix.value() = pose.node_to_asset[*parent] * matrix.value();
            auto valid = validate_transform_matrix(matrix.value());
            if (!valid)
                return pose_error(std::move(valid).error(), operation, "Node " + std::to_string(i));
        }
        pose.node_to_asset.push_back(matrix.value());
    }
    pose.skin_palettes.reserve(asset.skins.size());
    for (const auto& skin : asset.skins) {
        auto& palette = pose.skin_palettes.emplace_back();
        palette.reserve(skin.joints.size());
        for (std::size_t slot = 0; slot < skin.joints.size(); ++slot) {
            const auto matrix =
                pose.node_to_asset[skin.joints[slot]] * skin.inverse_bind_matrices[slot];
            auto valid = validate_transform_matrix(matrix);
            if (!valid)
                return pose_error(std::move(valid).error(), operation,
                                  "Skin " + std::to_string(pose.skin_palettes.size() - 1) +
                                      ", joint slot " + std::to_string(slot));
            palette.push_back(matrix);
        }
    }
    return pose;
}

math::Quat key_rotation(const CharacterKey& key) {
    const auto& v = key.value;
    // Normalize each endpoint without changing its authored hemisphere.
    return glm::normalize(math::Quat{v[3], v[0], v[1], v[2]});
}

void sample_track(Transform& local, const CharacterTrack& track, double seconds) {
    const auto next =
        std::upper_bound(track.keys.begin(), track.keys.end(), seconds,
                         [](double time, const CharacterKey& key) { return time < key.time; });
    const auto& first = next == track.keys.begin() ? track.keys.front() : *std::prev(next);
    const bool interpolate = next != track.keys.end() && seconds > first.time &&
                             track.interpolation == CharacterInterpolation::linear;
    const auto alpha =
        interpolate ? (seconds - first.time) / (static_cast<double>(next->time) - first.time) : 0.0;
    if (track.path == CharacterPath::rotation) {
        local.rotation = key_rotation(first);
        if (interpolate)
            local.rotation = glm::slerp(local.rotation, key_rotation(*next), alpha);
    } else {
        const math::Vec3 start{first.value[0], first.value[1], first.value[2]};
        auto& channel = track.path == CharacterPath::translation ? local.translation : local.scale;
        channel = start;
        if (interpolate) {
            const math::Vec3 end{next->value[0], next->value[1], next->value[2]};
            for (int axis = 0; axis < 3; ++axis)
                channel[axis] = std::lerp(start[axis], end[axis], alpha);
        }
    }
}

bool compatible_scales(std::span<const Transform> first, std::span<const Transform> second) {
    for (std::size_t i = 0; i < first.size(); ++i)
        for (int axis = 0; axis < 3; ++axis)
            if (std::signbit(first[i].scale[axis]) != std::signbit(second[i].scale[axis]))
                return false;
    return true;
}

void blend_locals(std::span<const Transform> source, std::span<Transform> destination,
                  double alpha) {
    for (std::size_t i = 0; i < source.size(); ++i) {
        auto& target = destination[i];
        const auto& from = source[i];
        for (int axis = 0; axis < 3; ++axis) {
            target.translation[axis] =
                std::lerp(from.translation[axis], target.translation[axis], alpha);
            target.scale[axis] = std::lerp(from.scale[axis], target.scale[axis], alpha);
        }
        target.rotation = glm::slerp(from.rotation, target.rotation, alpha);
    }
}

bool valid_seconds(double time) {
    return std::isfinite(time) && time >= 0.0;
}

} // namespace

CharacterAnimation::CharacterAnimation(const CharacterAsset& asset, CharacterPose rest,
                                       std::vector<double> durations)
    : asset_(asset), rest_(std::move(rest)), durations_(std::move(durations)) {}

Result<std::shared_ptr<const CharacterAnimation>>
CharacterAnimation::create(const CharacterAsset& asset) {
    constexpr auto operation = "character.animation.create";
    try {
        auto valid = validate_character_asset(asset);
        if (!valid) {
            auto error = std::move(valid).error();
            error.context.operation = operation;
            return error;
        }
        std::vector<Transform> locals;
        locals.reserve(asset.nodes.size());
        for (const auto& node : asset.nodes)
            locals.push_back(node.local);
        auto rest = compose_pose(asset, std::move(locals), operation);
        if (!rest)
            return std::move(rest).error();

        std::vector<double> durations;
        durations.reserve(asset.clips.size());
        for (const auto& clip : asset.clips) {
            double end = 0.0;
            for (const auto& track : clip.tracks)
                end = std::max(end, static_cast<double>(track.keys.back().time));
            durations.push_back(end);
        }
        return std::shared_ptr<const CharacterAnimation>{
            new const CharacterAnimation{asset, std::move(rest).value(), std::move(durations)}};
    } catch (const std::bad_alloc&) {
        return allocation_error(operation);
    }
}

const CharacterAsset& CharacterAnimation::asset() const noexcept {
    return asset_;
}

const CharacterPose& CharacterAnimation::rest_pose() const noexcept {
    return rest_;
}

Result<double> CharacterAnimation::clip_duration(std::uint32_t clip) const {
    if (clip >= durations_.size())
        return animation_error("character.animation.duration", "Character clip is out of range");
    return durations_[clip];
}

Result<CharacterPlayback> CharacterAnimation::resolve(CharacterPlayback playback) const {
    constexpr auto operation = "character.animation.sample";
    if (playback.clip >= durations_.size())
        return animation_error(operation, "Character clip is out of range");
    if (!valid_seconds(playback.seconds) || (playback.mode != CharacterPlaybackMode::clamp &&
                                             playback.mode != CharacterPlaybackMode::loop))
        return animation_error(operation, "Invalid character playback time or mode");
    const auto seconds = playback.seconds;
    playback.seconds = 0.0;
    return step(playback, seconds);
}

CharacterPlayback CharacterAnimation::step(CharacterPlayback playback, double delta) const {
    const auto duration = durations_[playback.clip];
    if (duration == 0.0) {
        playback.seconds = 0.0;
    } else if (playback.mode == CharacterPlaybackMode::loop) {
        // Preserve the old phase even when delta is too large to add it directly.
        playback.seconds = std::fmod(playback.seconds + std::fmod(delta, duration), duration);
    } else {
        playback.seconds =
            delta >= duration - playback.seconds ? duration : playback.seconds + delta;
    }
    return playback;
}

std::vector<Transform> CharacterAnimation::sample_locals(CharacterPlayback resolved) const {
    auto locals = rest_.locals;
    for (const auto& track : asset_.clips[resolved.clip].tracks)
        sample_track(locals[track.node], track, resolved.seconds);
    return locals;
}

Result<CharacterPose> CharacterAnimation::sample(CharacterPlayback playback) const {
    constexpr auto operation = "character.animation.sample";
    try {
        auto resolved = resolve(playback);
        if (!resolved)
            return std::move(resolved).error();
        return compose_pose(asset_, sample_locals(resolved.value()), operation);
    } catch (const std::bad_alloc&) {
        return allocation_error(operation);
    }
}

CharacterAnimator::CharacterAnimator(std::shared_ptr<const CharacterAnimation> animation,
                                     CharacterPose rest)
    : animation_(std::move(animation)), pose_(std::move(rest)) {}

Result<CharacterAnimator>
CharacterAnimator::create(std::shared_ptr<const CharacterAnimation> animation) {
    constexpr auto operation = "character.animator.create";
    if (!animation)
        return animation_error(operation, "Character animator requires a validated animation");
    try {
        return CharacterAnimator{animation, animation->rest_pose()};
    } catch (const std::bad_alloc&) {
        return allocation_error(operation);
    }
}

const CharacterAnimation* CharacterAnimator::animation() const noexcept {
    return animation_.get();
}

const CharacterPose& CharacterAnimator::pose() const noexcept {
    return pose_;
}

std::optional<CharacterPlayback> CharacterAnimator::playback() const noexcept {
    return animation_ ? playback_ : std::nullopt;
}

bool CharacterAnimator::transitioning() const noexcept {
    return animation_ && transition_.has_value();
}

Result<void> CharacterAnimator::play(CharacterPlayback playback, double transition_seconds) {
    constexpr auto operation = "character.animator.play";
    if (!animation_ || !valid_seconds(transition_seconds) ||
        transition_seconds > character_maximum_duration_seconds)
        return animation_error(operation, "Invalid character animator or transition duration");
    try {
        auto resolved = animation_->resolve(playback);
        if (!resolved) {
            auto error = std::move(resolved).error();
            error.context.operation = operation;
            return error;
        }
        auto candidate = compose_pose(animation_->asset(),
                                      animation_->sample_locals(resolved.value()), operation);
        if (!candidate)
            return std::move(candidate).error();

        if (transition_seconds == 0.0) {
            pose_ = std::move(candidate).value();
            transition_.reset();
        } else {
            if (!compatible_scales(pose_.locals, candidate.value().locals))
                return animation_error(operation, "Character transition would cross a zero scale");
            Transition next;
            next.duration = transition_seconds;
            if (!transition_ && playback_)
                next.source = playback_;
            else
                next.frozen_source = pose_.locals;
            transition_ = std::move(next);
        }
        playback_ = resolved.value();
        return {};
    } catch (const std::bad_alloc&) {
        return allocation_error(operation);
    }
}

Result<void> CharacterAnimator::advance(double seconds) {
    constexpr auto operation = "character.animator.advance";
    if (!animation_ || !valid_seconds(seconds))
        return animation_error(operation, "Invalid character animator or elapsed time");
    if (!playback_ || seconds == 0.0)
        return {};
    try {
        const auto destination = animation_->step(*playback_, seconds);
        auto locals = animation_->sample_locals(destination);
        auto source = transition_ ? transition_->source : std::nullopt;
        double elapsed{};
        if (transition_) {
            const auto remaining = transition_->duration - transition_->elapsed;
            elapsed = seconds >= remaining ? transition_->duration : transition_->elapsed + seconds;
            if (elapsed < transition_->duration) {
                std::vector<Transform> moving_source;
                if (source) {
                    source = animation_->step(*source, seconds);
                    moving_source = animation_->sample_locals(*source);
                }
                const auto& from = source ? moving_source : transition_->frozen_source;
                if (!compatible_scales(from, locals))
                    return animation_error(operation,
                                           "Character transition would cross a zero scale");
                blend_locals(from, locals, elapsed / transition_->duration);
            }
        }
        auto candidate = compose_pose(animation_->asset(), std::move(locals), operation);
        if (!candidate)
            return std::move(candidate).error();

        pose_ = std::move(candidate).value();
        playback_ = destination;
        if (transition_ && elapsed < transition_->duration) {
            transition_->elapsed = elapsed;
            transition_->source = source;
        } else {
            transition_.reset();
        }
        return {};
    } catch (const std::bad_alloc&) {
        return allocation_error(operation);
    }
}

} // namespace shark

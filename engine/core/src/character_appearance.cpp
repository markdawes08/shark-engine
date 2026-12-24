#include "shark/character_appearance.hpp"

#include <algorithm>
#include <bitset>
#include <cmath>
#include <limits>
#include <new>

namespace shark {
namespace {

Error failure(const char* operation, const char* message,
              ErrorCode code = ErrorCode::invalid_argument) {
    return {code, message, {.operation = operation}};
}

Error context(Error error, const char* operation) {
    error.context.operation = operation;
    return error;
}

Error allocation_failure(const char* operation) {
    return failure(operation, "Character appearance allocation failed",
                   ErrorCode::execution_failed);
}

bool valid_tint(const CharacterTint& tint) {
    return std::ranges::all_of(
        tint, [](float value) { return std::isfinite(value) && value >= 0.0F && value <= 1.0F; });
}

} // namespace

CharacterAppearance::CharacterAppearance(std::shared_ptr<const CharacterAnimation> animation)
    : animation_(std::move(animation)) {}

Result<CharacterAppearance>
CharacterAppearance::create(std::shared_ptr<const CharacterAnimation> animation,
                            std::span<const CharacterSocket> sockets) {
    constexpr auto operation = "character.appearance.create";
    if (!animation || sockets.size() > character_maximum_sockets)
        return failure(operation, "Character sockets require a rig and a bounded inventory");
    try {
        CharacterAppearance result{std::move(animation)};
        const auto& asset = result.animation_->asset();
        std::array<std::optional<std::uint32_t>, character_maximum_nodes> source_joints{};
        for (const auto& skin : asset.skins)
            for (const auto node : skin.joints)
                source_joints[asset.nodes[node].source_node] = node;
        result.sockets_.reserve(sockets.size());
        for (const auto& socket : sockets) {
            if (socket.id == 0 || socket.source_node >= source_joints.size() ||
                !source_joints[socket.source_node])
                return failure(operation, "Character socket requires a nonzero ID and a rig joint");
            auto local = transform_matrix(socket.local);
            if (!local)
                return context(std::move(local).error(), operation);
            const Socket resolved{socket.id, *source_joints[socket.source_node], local.value()};
            if (auto rest =
                    result.compose_socket(result.animation_->rest_pose(), resolved, operation);
                !rest)
                return std::move(rest).error();
            result.sockets_.push_back(resolved);
        }
        std::ranges::sort(result.sockets_, {}, &Socket::id);
        if (std::ranges::adjacent_find(result.sockets_, {}, &Socket::id) != result.sockets_.end())
            return failure(operation, "Duplicate character socket ID");
        return result;
    } catch (const std::bad_alloc&) {
        return allocation_failure(operation);
    }
}

std::uint64_t CharacterAppearance::revision() const noexcept {
    return revision_;
}

CharacterTint CharacterAppearance::tint() const noexcept {
    return tint_;
}

Result<void> CharacterAppearance::check_animator(const CharacterAnimator& animator,
                                                 const char* operation) const {
    if (!animation_ || animator.animation() != animation_.get())
        return failure(operation, "Character appearance and animator must share the exact rig",
                       ErrorCode::conflict);
    return {};
}

std::vector<CharacterAppearance::Socket>::const_iterator
CharacterAppearance::find_socket(std::uint32_t id) const {
    const auto found = std::ranges::lower_bound(sockets_, id, {}, &Socket::id);
    return found != sockets_.end() && found->id == id ? found : sockets_.end();
}

Result<math::Mat4> CharacterAppearance::compose_socket(const CharacterPose& pose,
                                                       const Socket& socket,
                                                       const char* operation) const {
    auto result = pose.node_to_asset[socket.node] * socket.local;
    if (auto valid = validate_transform_matrix(result); !valid)
        return context(std::move(valid).error(), operation);
    return result;
}

Result<math::Mat4> CharacterAppearance::compose_item(const CharacterPose& pose, const Item& item,
                                                     const char* operation) const {
    auto socket = compose_socket(pose, sockets_[item.socket_index], operation);
    if (!socket)
        return std::move(socket).error();
    auto result = socket.value() * item.local;
    if (auto valid = validate_transform_matrix(result); !valid)
        return context(std::move(valid).error(), operation);
    return result;
}

Result<math::Mat4> CharacterAppearance::socket_pose(const CharacterAnimator& animator,
                                                    std::uint32_t socket) const {
    constexpr auto operation = "character.appearance.socket";
    if (auto valid = check_animator(animator, operation); !valid)
        return std::move(valid).error();
    const auto found = find_socket(socket);
    if (found == sockets_.end())
        return failure(operation, "Character socket is absent from the rig");
    return compose_socket(animator.pose(), *found, operation);
}

Result<std::vector<CharacterAttachmentPose>>
CharacterAppearance::evaluate(const CharacterAnimator& animator) const {
    constexpr auto operation = "character.appearance.evaluate";
    try {
        if (auto valid = check_animator(animator, operation); !valid)
            return std::move(valid).error();
        std::vector<CharacterAttachmentPose> result;
        result.reserve(equipment_.size());
        for (const auto& item : equipment_) {
            auto matrix = compose_item(animator.pose(), item, operation);
            if (!matrix)
                return std::move(matrix).error();
            result.push_back({sockets_[item.socket_index].id, item.asset, item.mesh_index,
                              matrix.value(), item.tint});
        }
        return result;
    } catch (const std::bad_alloc&) {
        return allocation_failure(operation);
    }
}

Result<void> CharacterAppearance::replace(const CharacterAnimator& animator,
                                          const PreparedAssets& assets,
                                          std::span<const CharacterEquipment> equipment,
                                          CharacterTint tint, std::uint64_t expected_revision) {
    constexpr auto operation = "character.appearance.replace";
    try {
        if (auto valid = check_animator(animator, operation); !valid)
            return valid;
        if (expected_revision != revision_ ||
            revision_ == std::numeric_limits<std::uint64_t>::max())
            return failure(operation, "Character appearance revision is stale or exhausted",
                           ErrorCode::conflict);
        if (equipment.size() > sockets_.size() || !valid_tint(tint))
            return failure(operation, "Character equipment inventory or body tint is invalid");

        std::bitset<character_maximum_sockets> used;
        std::vector<Item> candidate;
        candidate.reserve(equipment.size());
        for (const auto& item : equipment) {
            const auto found = find_socket(item.socket);
            if (found == sockets_.end() || !valid_tint(item.tint))
                return failure(operation, "Character equipment socket or tint is invalid");
            const auto slot = static_cast<std::size_t>(found - sockets_.begin());
            if (used.test(slot))
                return failure(operation, "Character equipment repeats a socket");
            used.set(slot);
            auto asset = assets.resolve({item.asset, item.mesh_index});
            if (!asset)
                return context(std::move(asset).error(), operation);
            auto local = transform_matrix(item.local);
            if (!local)
                return context(std::move(local).error(), operation);
            Item next{slot, std::move(asset).value(), item.mesh_index, local.value(), item.tint};
            if (auto matrix = compose_item(animator.pose(), next, operation); !matrix)
                return std::move(matrix).error();
            candidate.push_back(std::move(next));
        }
        std::ranges::sort(candidate, {}, &Item::socket_index);
        equipment_ = std::move(candidate);
        tint_ = tint;
        ++revision_;
        return {};
    } catch (const std::bad_alloc&) {
        return allocation_failure(operation);
    }
}

} // namespace shark

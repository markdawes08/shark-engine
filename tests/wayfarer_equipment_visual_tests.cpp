#include <shark/wayfarer/equipment.hpp>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <string>
#include <utility>

namespace {
using namespace shark;
using namespace shark::net;
using namespace shark::wayfarer;

template <class T> T take(Result<T> result) {
    if (!result)
        UNSCOPED_INFO(result.error().message);
    REQUIRE(result);
    return std::move(result).value();
}
template <class Id> Id id(char suffix) {
    return Id{StableId::parse(std::string{"70000000-0000-4000-8000-00000000000"} + suffix).value()};
}
const auto axe = id<ItemId>('2');
const auto coat = id<ItemId>('3');
const auto session = id<SessionId>('4');
const auto stream = id<CombatStreamId>('5');
const auto peer = id<CombatTargetId>('6');

// Both sockets share one bone in this rig. The item offsets and mesh choices
// belong to the client and are never present in a server message.
std::shared_ptr<const CharacterAnimation> rig(const PreparedAssets& assets) {
    const auto plane = take(assets.find(builtin_plane_asset_id()));
    CharacterAsset value{{id<AssetId>('7'), plane->meshes}, {}, {}, {}, {}};
    value.nodes = {{8, "bone"}, {9, "body", 0, 0, 0}};
    value.skins = {{0, "skin", 0, {0}, {math::Mat4{1}}}};
    value.meshes.resize(1);
    auto& influences = value.meshes.front().primitives.emplace_back().influences;
    influences.resize(plane->meshes.front().primitives.front().vertices.size(),
                      {{0, 0, 0, 0}, {1, 0, 0, 0}});
    return take(CharacterAnimation::create(value));
}
} // namespace

TEST_CASE("Wayfarer equipment sends only canonical visual choices for one life",
          "[wayfarer-equipment]") {
    EquipmentView view{session, 8, stream, peer, 0x0102030405060708ULL, axe, coat};
    auto bytes = take(encode_equipment_view(view));
    REQUIRE(bytes.size() == 100);
    CHECK(bytes[3] == std::byte{3});
    CHECK(bytes[27] == std::byte{8});
    CHECK(bytes[60] == std::byte{1});
    CHECK(bytes[67] == std::byte{8});
    CHECK(bytes[83] == std::byte{2});
    CHECK(bytes[99] == std::byte{3});
    CHECK(take(decode_equipment_view(bytes)) == view);
    for (std::size_t n = 0; n < bytes.size(); ++n)
        CHECK_FALSE(decode_equipment_view(std::span{bytes}.first(n)));
    for (const auto index : {0U, 1U, 2U, 3U, 10U, 34U, 50U, 74U, 90U}) {
        auto invalid = bytes;
        invalid[index] = std::byte{0xff};
        CHECK_FALSE(decode_equipment_view(invalid));
    }
    bytes.push_back(std::byte{0});
    CHECK_FALSE(decode_equipment_view(bytes));
    bytes.pop_back();
    bytes.back() = std::byte{2};
    CHECK_FALSE(decode_equipment_view(bytes));
    view.weapon.reset();
    CHECK(take(decode_equipment_view(take(encode_equipment_view(view)))) == view);
    view.armor.reset();
    CHECK(take(decode_equipment_view(take(encode_equipment_view(view)))) == view);
    view.revision = 0;
    CHECK_FALSE(encode_equipment_view(view));
}

TEST_CASE("Wayfarer visual updates preserve a complete appearance across rejected changes",
          "[wayfarer-equipment]") {
    CombatState state{session,
                      8,
                      stream,
                      10,
                      id<CombatTargetId>('8'),
                      100,
                      0,
                      0,
                      MovementState{session, 8, id<MovementStreamId>('9'), 10, 0, {}, {}},
                      {{peer, 100, 0}},
                      {}};
    const auto assets = take(PreparedAssets::create());
    const auto animation = rig(*assets);
    auto animator = take(CharacterAnimator::create(animation));
    const std::array sockets{CharacterSocket{1, 8}, CharacterSocket{2, 8}};
    auto appearance = take(CharacterAppearance::create(animation, sockets));
    constexpr CharacterTint tint{1, 0.5F, 1, 1};
    REQUIRE(appearance.replace(animator, *assets, {}, tint, 1));
    auto client = take(EquipmentClient::create(state, peer, std::move(appearance)));
    const auto& current = client.appearance();
    const std::array mapping{EquipmentVisual{axe, Slot::weapon, {1, builtin_cube_asset_id()}},
                             EquipmentVisual{coat, Slot::armor, {2, builtin_plane_asset_id()}}};
    const auto apply = [&](const EquipmentView& update, std::span<const EquipmentVisual> visuals) {
        return client.apply(state, update, animator, *assets, visuals, current.revision());
    };
    EquipmentView view{session, 8, stream, peer, 2, axe};
    REQUIRE(take(apply(view, mapping)) == EquipmentUpdate::applied);
    CHECK(take(apply(view, mapping)) == EquipmentUpdate::duplicate);
    CHECK(current.revision() == 3);
    auto next = view;
    next.armor = coat;
    CHECK_FALSE(apply(next, mapping));
    next.revision = 4;
    CHECK_FALSE(client.apply(state, next, animator, *assets, mapping, 2));
    CHECK_FALSE(apply(next, std::span{mapping}.first<1>()));
    auto broken = mapping;
    broken[1].slot = Slot::weapon;
    CHECK_FALSE(apply(next, broken));
    broken = mapping;
    broken[1].attachment.mesh_index = 999;
    CHECK_FALSE(apply(next, broken));
    CHECK(current.revision() == 3);
    const auto prior = take(current.evaluate(animator));
    REQUIRE(prior.size() == 1);
    CHECK(prior.front().asset->asset == builtin_cube_asset_id());
    CHECK(current.tint() == tint);
    REQUIRE(take(apply(next, mapping)) == EquipmentUpdate::applied);
    const auto attached = take(current.evaluate(animator));
    REQUIRE(attached.size() == 2);
    CHECK(attached.back().asset->asset == builtin_plane_asset_id());
    CHECK_FALSE(apply(view, mapping));
    state.targets.clear();
    CHECK_FALSE(apply(next, mapping));
    state.targets.push_back({peer, 100, 0});
    next.target = state.self;
    CHECK_FALSE(apply(next, mapping));
    next = {session, 8, stream, peer, 5};
    ++next.ownership_epoch;
    CHECK_FALSE(apply(next, mapping));
    --next.ownership_epoch;
    REQUIRE(take(apply(next, {})) == EquipmentUpdate::applied);
    CHECK(take(current.evaluate(animator)).empty());
    CHECK(current.tint() == tint);
    CHECK(current.revision() == 5);
}

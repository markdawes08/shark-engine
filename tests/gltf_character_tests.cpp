// Original Shark fixtures and in-memory variants, MIT, see fixtures/gltf_character/LICENSE.
#include "shark/character_animation.hpp"
#include "shark/tools/gltf_asset.hpp"
#include "shark/tools/gltf_character.hpp"

#include "gltf_source_test_port.hpp"

#include <catch2/catch_test_macros.hpp>
#include <nlohmann/json.hpp>

#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <span>
#include <stop_token>
#include <string>
#include <utility>
#include <vector>

namespace {
using namespace shark;
using namespace shark::tools;
using Json = nlohmann::json;
namespace parser = shark::tools::detail;

template <class T> T take(Result<T> value) {
    if (!value)
        UNSCOPED_INFO(value.error().message);
    REQUIRE(value);
    return std::move(value).value();
}
std::string read_fixture(const char* name) {
    std::ifstream in{std::filesystem::path{SHARK_CHARACTER_FIXTURE_DIRECTORY} / name,
                     std::ios::binary};
    REQUIRE(in.is_open());
    return {std::istreambuf_iterator<char>{in}, std::istreambuf_iterator<char>{}};
}
std::span<const std::byte> bytes(const std::string& value) {
    return std::as_bytes(std::span{value.data(), value.size()});
}
struct Rig {
    AssetId asset{take(StableId::parse("06000000-0000-4000-8000-000000000001"))};
    AssetId dependency{take(StableId::parse("06000000-0000-4000-8000-000000000002"))};
    ProjectPath root = take(ProjectPath::parse("models/rig.gltf"));
    ProjectPath resource = take(ProjectPath::parse("models/rig.bin"));
    Json document = Json::parse(read_fixture("rig.gltf"));
    std::string buffer = read_fixture("rig.bin");

    Result<CharacterAsset> convert(std::stop_token stop = {}) const {
        const auto json = document.dump();
        const std::array external{GltfExternalSource{resource, dependency, bytes(buffer)}};
        return convert_gltf_character({root, bytes(json), external, stop}, asset);
    }
    void reject() const {
        const auto result = convert();
        REQUIRE_FALSE(result);
        CHECK_FALSE(result.error().message.empty());
        CHECK(result.error().context.operation == "asset.gltf.character.convert");
        CHECK(result.error().context.path == root.text());
        CHECK(parser::gltf_live_allocations() == 0);
    }
    void write_float(std::size_t offset, float value) {
        const auto bits = std::bit_cast<std::uint32_t>(value);
        for (unsigned i = 0; i < 4; ++i)
            buffer.at(offset + i) = static_cast<char>((bits >> (8U * i)) & 255U);
    }
    std::size_t append_view(std::size_t length) {
        auto& views = document["bufferViews"];
        views.push_back({{"buffer", 0}, {"byteOffset", buffer.size()}, {"byteLength", length}});
        buffer.resize(buffer.size() + length);
        document["buffers"][0]["byteLength"] = buffer.size();
        return views.size() - 1;
    }
};
} // namespace

TEST_CASE("Character conversion keeps joint and track references through node and strip remapping",
          "[gltf-character]") {
    const Rig rig;
    const auto json = read_fixture("rig.gltf");
    const std::array external{GltfExternalSource{rig.resource, rig.dependency, bytes(rig.buffer)}};
    const GltfSourceInput input{rig.root, bytes(json), external};
    CHECK_FALSE(inspect_gltf_source(input));
    CHECK_FALSE(convert_gltf_asset(input));
    CHECK_FALSE(convert_gltf_character(input, rig.asset, {1}));
    const auto result = take(convert_gltf_character(input, rig.asset));
    CHECK(result.geometry.asset == rig.asset);
    REQUIRE(result.nodes.size() == 3);
    CHECK(result.nodes[0].source_node == 1);
    CHECK(result.nodes[0].mesh == 0);
    CHECK(result.nodes[0].skin == 0);
    CHECK(result.nodes[1].source_node == 2);
    CHECK(result.nodes[2].source_node == 0);
    CHECK(result.nodes[2].parent == 1);
    CHECK(result.nodes[2].local.translation == math::Vec3{0, 1, 0});
    REQUIRE(result.skins.size() == 1);
    const auto& skin = result.skins.front();
    CHECK(skin.skeleton == 1);
    CHECK(skin.joints == std::vector<std::uint32_t>{1, 2});
    REQUIRE(skin.inverse_bind_matrices.size() == 2);
    auto inverse_tip = math::Mat4{1.0};
    inverse_tip[3][1] = -1;
    CHECK(skin.inverse_bind_matrices[0] == math::Mat4{1.0});
    CHECK(skin.inverse_bind_matrices[1] == inverse_tip);
    REQUIRE(result.geometry.meshes.size() == 1);
    REQUIRE(result.geometry.meshes[0].primitives.size() == 1);
    const auto& primitive = result.geometry.meshes[0].primitives[0];
    REQUIRE(result.meshes.size() == 1);
    REQUIRE(result.meshes[0].primitives.size() == 1);
    const auto& influences = result.meshes[0].primitives[0].influences;
    REQUIRE(influences.size() == 6);
    REQUIRE(primitive.vertices.size() == 6);
    CHECK(primitive.indices == std::vector<std::uint32_t>{0, 1, 2, 3, 4, 5});
    constexpr std::array corners{0U, 1U, 2U, 2U, 1U, 3U};
    constexpr std::array tip_weights{0.0F, 1.0F / 3.0F, 0.8F, 1.0F};
    for (std::size_t i = 0; i < corners.size(); ++i) {
        CAPTURE(i);
        const auto corner = corners[i];
        CHECK(primitive.vertices[i].position == std::array<float, 3>{static_cast<float>(corner % 2),
                                                                     static_cast<float>(corner / 2),
                                                                     0});
        CHECK(primitive.vertices[i].normal == std::array<float, 3>{0, 0, 1});
        const auto& influence = influences[i];
        float tip = 0;
        for (std::size_t j = 0; j < 4; ++j)
            if (influence.joints[j] == 1)
                tip += influence.weights[j];
        CHECK(std::abs(tip - tip_weights[corner]) < 1e-6F);
    }
    REQUIRE(result.clips.size() == 1);
    const auto& clip = result.clips.front();
    CHECK(clip.name == "Turn");
    REQUIRE(clip.tracks.size() == 2);
    const auto& rotation = clip.tracks[0];
    CHECK(rotation.node == 2);
    CHECK(rotation.path == CharacterPath::rotation);
    CHECK(rotation.interpolation == CharacterInterpolation::linear);
    CHECK(rotation.keys == std::vector<CharacterKey>{{0, {0, 0, 0, 1}}, {1, {0, 0, 1, 0}}});
    const auto& translation = clip.tracks[1];
    CHECK(translation.node == 1);
    CHECK(translation.path == CharacterPath::translation);
    CHECK(translation.interpolation == CharacterInterpolation::step);
    CHECK(translation.keys == std::vector<CharacterKey>{{0, {0, 0, 0, 0}}, {1, {.25F, 0, 0, 0}}});

    const auto loaded = take(decode_character_asset(take(encode_character_asset(result))));
    const auto animation = take(CharacterAnimation::create(loaded));
    REQUIRE(animation->rest_pose().skin_palettes.size() == 1);
    CHECK(animation->rest_pose().skin_palettes[0] ==
          std::vector<math::Mat4>{math::Mat4{1.0}, math::Mat4{1.0}});
    const auto mid = take(animation->sample({0, 0.5}));
    // A quarter turn about the tip's bind location at (0, 1, 0).
    const auto moved = mid.skin_palettes.at(0).at(1) * glm::dvec4{1.0, 1.0, 0.0, 1.0};
    CHECK(glm::length(moved - glm::dvec4{0.0, 2.0, 0.0, 1.0}) < 1e-9);
    const auto endpoint = take(animation->sample({0, 1.0}));
    CHECK(endpoint.node_to_asset.at(1)[3][0] == 0.25);
    CHECK(take(animation->sample({0, 1.0, CharacterPlaybackMode::loop})) == animation->rest_pose());
}

TEST_CASE("A textured GLB keeps the skin through tangent generation and cache reload",
          "[gltf-character]") {
    Rig rig;
    auto& doc = rig.document;
    doc["buffers"][0].erase("uri");
    auto& primitive = doc["meshes"][0]["primitives"][0];
    const auto attribute = [&](const char* key, const char* type, std::size_t width) {
        const auto offset = rig.buffer.size();
        const auto view = rig.append_view(4 * width);
        primitive["attributes"][key] = doc["accessors"].size();
        doc["accessors"].push_back(
            {{"bufferView", view}, {"componentType", 5126}, {"count", 4}, {"type", type}});
        return offset;
    };
    const auto normals = attribute("NORMAL", "VEC3", 12);
    const auto uvs = attribute("TEXCOORD_0", "VEC2", 8);
    for (std::size_t i = 0; i < 4; ++i) {
        rig.write_float(normals + i * 12 + 8, 1.0F);
        rig.write_float(uvs + i * 8, static_cast<float>(i % 2));
        rig.write_float(uvs + i * 8 + 4, static_cast<float>(i / 2));
    }
    primitive["material"] = 0;
    const auto png = read_fixture("../gltf_textures/gamma-alpha.png");
    const auto image = rig.append_view(png.size());
    rig.buffer.replace(rig.buffer.size() - png.size(), png.size(), png);
    doc["images"] = Json::array({{{"bufferView", image}, {"mimeType", "image/png"}}});
    doc["textures"] = Json::array({{{"source", 0}}});
    doc["materials"] = Json::array({{{"normalTexture", {{"index", 0}}}}});
    auto json = doc.dump();
    while (json.size() % 4)
        json.push_back(' ');
    std::string glb{"glTF"};
    const auto word = [&](std::size_t value) {
        for (unsigned i = 0; i < 4; ++i)
            glb.push_back(static_cast<char>((value >> (8U * i)) & 255U));
    };
    word(2);
    word(28 + json.size() + rig.buffer.size());
    word(json.size());
    glb += "JSON" + json;
    word(rig.buffer.size());
    glb.append("BIN\0", 4);
    glb += rig.buffer;
    GltfCharacterImporter importer;
    const AssetTargetProfile target{"character-test", AssetAudience::client};
    const auto payload = take(importer.import(
        {rig.asset, importer.info().kind, bytes(glb), R"({"path":"models/rig.glb"})", target, {}}));
    const auto loaded = take(decode_gltf_character_asset(payload));
    const auto& output = loaded.appearance.geometry.primitives.at(0);
    CHECK_FALSE(output.generated_normals);
    CHECK(output.generated_tangents);
    CHECK(loaded.appearance.textures.images.at(0).mips.size() == 2);
    const auto& rows = loaded.character.meshes.at(0).primitives.at(0).influences;
    REQUIRE(rows.size() == 6);
    CHECK(rows[2] == rows[3]);
    CHECK(rows[1] == rows[4]);
}

TEST_CASE("Character skin accepts four influences at the 128-joint boundary", "[gltf-character]") {
    Rig rig;
    auto& nodes = rig.document["nodes"];
    auto& skin = rig.document["skins"][0];
    skin.erase("inverseBindMatrices");
    const auto add_joint = [&] {
        const auto index = nodes.size();
        nodes.push_back(Json::object());
        nodes[2]["children"].push_back(index);
        skin["joints"].push_back(index);
    };
    for (unsigned i = 2; i < 128; ++i)
        add_joint();
    // Four nonzero weights on vertex zero, including the last legal joint slot.
    rig.buffer.replace(48, 8, "\x7f\x01\x02\x03\x64\x50\x37\x14", 8);
    const auto result = take(rig.convert());
    const auto& palette = result.skins.at(0);
    REQUIRE(palette.joints.size() == 128);
    CHECK(palette.inverse_bind_matrices == std::vector<math::Mat4>(128, math::Mat4{1.0}));
    const auto& first = result.meshes.at(0).primitives.at(0).influences.at(0);
    CHECK(first.joints == std::array<std::uint16_t, 4>{127, 1, 2, 3});
    CHECK(first.weights[3] > 0);
    add_joint();
    rig.reject();
}

TEST_CASE("Unsplit character vertices keep normalized short weights and signed rotation keys",
          "[gltf-character]") {
    Rig rig;
    const auto start = rig.buffer.size();
    const auto view = rig.append_view(64);
    rig.document["bufferViews"][view]["byteStride"] = 16;
    auto& accessors = rig.document["accessors"];
    for (std::size_t i = 1; i <= 2; ++i) {
        accessors[i]["bufferView"] = view;
        accessors[i]["componentType"] = 5123;
    }
    accessors[2]["byteOffset"] = 8;
    for (std::size_t i = 0; i < 4; ++i) {
        // Joint 1 has weight 0xcccc / 65535, joint 0 has 0x3333 / 65535.
        rig.buffer.replace(start + i * 16, 12, "\x01\0\0\0\0\0\0\0\xcc\xcc\x33\x33", 12);
    }
    const auto normal_start = rig.buffer.size();
    const auto normals = rig.append_view(48);
    for (std::size_t i = 0; i < 4; ++i)
        rig.write_float(normal_start + i * 12 + 8, 1.0F);
    rig.document["meshes"][0]["primitives"][0]["attributes"]["NORMAL"] = accessors.size();
    accessors.push_back(
        {{"bufferView", normals}, {"componentType", 5126}, {"type", "VEC3"}, {"count", 4}});
    accessors[5]["componentType"] = 5120;
    accessors[5]["normalized"] = true;
    rig.buffer.replace(216, 8, "\0\0\0\x7f\0\0\x81\0", 8);
    const auto result = take(rig.convert());
    const auto& rows = result.meshes.at(0).primitives.at(0).influences;
    REQUIRE(rows.size() == 4);
    CHECK(rows[0].joints[0] == 1);
    CHECK(std::abs(rows[0].weights[0] - .8F) < 1e-6F);
    CHECK(result.clips.at(0).tracks.at(0).keys.at(1).value == std::array<float, 4>{0, 0, -1, 0});
    rig.buffer.at(start + 8) = static_cast<char>(0xcb);
    rig.reject();
}

TEST_CASE("Character scale channels permit reflections without interpolating through zero",
          "[gltf-character]") {
    Rig rig;
    auto& animation = rig.document["animations"][0];
    animation["channels"][1]["target"]["path"] = "scale";
    animation["samplers"][1].erase("interpolation"); // default LINEAR
    for (std::size_t offset = 248; offset < 272; offset += 4)
        rig.write_float(offset, 1);
    rig.write_float(260, -1);
    rig.reject();
    animation["samplers"][1]["interpolation"] = "STEP";
    const auto result = take(rig.convert());
    const auto& track = result.clips.at(0).tracks.at(1);
    CHECK(track.path == CharacterPath::scale);
    CHECK(track.keys.at(1).value == std::array<float, 4>{-1, 1, 1, 0});
    rig.write_float(260, 0);
    rig.reject();
}

TEST_CASE("Character sparse weights replace invalid float data before validation",
          "[gltf-character]") {
    Rig rig;
    const auto start = rig.buffer.size();
    const auto base = rig.append_view(64);
    for (std::size_t i = 0; i < 4; ++i)
        rig.write_float(start + i * 16, 1.0F);
    auto& weights = rig.document["accessors"][2];
    weights = {{"bufferView", base}, {"type", "VEC4"}, {"componentType", 5126}, {"count", 4}};
    const auto invalid = start + 2 * 16;
    rig.write_float(invalid, -.25F);
    rig.write_float(invalid + 4, 1.25F);
    rig.reject();
    rig.write_float(invalid, std::numeric_limits<float>::quiet_NaN());
    rig.reject();
    const auto index = rig.buffer.size();
    const auto indices = rig.append_view(4);
    rig.buffer[index] = 2;
    const auto offset = rig.buffer.size();
    const auto values = rig.append_view(16);
    rig.write_float(offset, .25F);
    rig.write_float(offset + 4, .75F);
    weights["sparse"] = {{"count", 1},
                         {"indices", {{"bufferView", indices}, {"componentType", 5121}}},
                         {"values", {{"bufferView", values}}}};
    const auto result = take(rig.convert());
    const auto& rows = result.meshes.at(0).primitives.at(0).influences;
    CHECK(rows.at(2).weights == std::array<float, 4>{.25F, .75F, 0, 0});
    CHECK(rows.at(2) == rows.at(3));
}

TEST_CASE("Character source rejects invalid binds, palettes, tracks and unsupported features",
          "[gltf-character]") {
    const Rig valid;
    const auto reject = [&](const char* pointer, Json value) {
        CAPTURE(pointer);
        auto rig = valid;
        rig.document[Json::json_pointer{pointer}] = std::move(value);
        rig.reject();
    };
    reject("/skins/0/joints/1", 2);
    reject("/skins/0/skeleton", 1);
    reject("/nodes/0/rotation", Json::array({0, 0, 0, 2}));
    reject("/accessors/3/count", 1);
    reject("/accessors/1/normalized", true);
    reject("/accessors/2/normalized", false);
    reject("/meshes/0/primitives/0/attributes", {{"POSITION", 0}, {"JOINTS_0", 1}});
    reject("/meshes/0/primitives/0/attributes/JOINTS_1", 1);
    reject("/meshes/0/primitives/0/attributes/WEIGHTS_1", 2);
    reject("/meshes/0/primitives/0/targets", Json::array({{{"POSITION", 0}}}));
    reject("/animations/0/samplers/0/interpolation", "CUBICSPLINE");
    reject("/animations/0/channels/0/target/path", "weights");
    reject("/animations/0/channels/0/target/node", 50);
    reject("/animations/0/channels/1", valid.document.at("animations")[0].at("channels")[0]);
    reject("/accessors/4/max/0", 2);
    reject("/accessors/5/count", 1);
    reject("/scenes/0/nodes", Json::array({1}));
    reject("/extensionsRequired", Json::array({"KHR_draco_mesh_compression"}));
    for (const auto& [offset, value] :
         std::array<std::pair<std::size_t, unsigned>, 4>{{{48, 2}, {51, 2}, {57, 0}, {52, 254}}}) {
        CAPTURE(offset);
        auto rig = valid;
        rig.buffer.at(offset) = static_cast<char>(value);
        rig.reject();
    }
    for (const auto& [offset, value] : std::array<std::pair<std::size_t, float>, 5>{
             {{80, 0.0F}, {92, 1.0F}, {212, 0.0F}, {212, 3601.0F}, {216, 2.0F}}}) {
        CAPTURE(offset, value);
        auto rig = valid;
        rig.write_float(offset, value);
        if (offset == 212)
            rig.document["accessors"][4]["max"][0] = value;
        rig.reject();
    }
}

TEST_CASE(
    "Character parser releases its owned allocations on cancellation and every failed allocation",
    "[gltf-character]") {
    struct Reset {
        ~Reset() {
            parser::gltf_fail_allocation(std::nullopt);
        }
    } reset;
    const Rig rig;
    std::stop_source stop;
    stop.request_stop();
    CHECK_FALSE(rig.convert(stop.get_token()));
    CHECK(parser::gltf_live_allocations() == 0);
    parser::gltf_fail_allocation(std::nullopt);
    REQUIRE(rig.convert());
    const auto allocations = parser::gltf_allocation_attempts();
    REQUIRE(allocations > 0);
    REQUIRE(allocations < 512);
    for (std::size_t i = 0; i < allocations; ++i) {
        CAPTURE(i);
        parser::gltf_fail_allocation(i);
        rig.reject();
    }
    parser::gltf_fail_allocation(std::nullopt);
    CHECK(rig.convert());
    CHECK(parser::gltf_live_allocations() == 0);
}

#include <shark/client/gpu_resources.hpp>
#include <shark/stable_id.hpp>

#include "gpu_shader_fixture.hpp"
#include "skinned_shader_fixture.hpp"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <limits>
#include <span>
#include <stdexcept>
#include <string>
#include <system_error>
#include <vector>

namespace {

using namespace shark::client;

using namespace shark::test::shaders;

ShaderArtifact vertex_shader() {
    return {ShaderStage::vertex, "vsMain", {vs_words.begin(), vs_words.end()}};
}

ShaderArtifact pixel_shader() {
    return {ShaderStage::pixel, "psMain", {ps_words.begin(), ps_words.end()}};
}

ShaderArtifact scene_vertex_shader() {
    return {ShaderStage::vertex, "vsScene", {scene_vs_words.begin(), scene_vs_words.end()}};
}

ShaderArtifact scene_pixel_shader() {
    return {ShaderStage::pixel, "psScene", {scene_ps_words.begin(), scene_ps_words.end()}};
}

std::vector<std::byte> encode(const ShaderArtifact& artifact) {
    std::vector<std::byte> bytes;
    for (const auto word : artifact.words) {
        for (std::uint32_t shift = 0; shift < 32; shift += 8) {
            bytes.push_back(static_cast<std::byte>((word >> shift) & 0xffU));
        }
    }
    return bytes;
}

std::size_t instruction(const ShaderArtifact& artifact, std::uint32_t opcode, std::uint32_t operand,
                        std::size_t operand_index = 1) {
    for (std::size_t offset = 5; offset < artifact.words.size();) {
        const auto count = artifact.words[offset] >> 16U;
        if ((artifact.words[offset] & 0xffffU) == opcode && count > operand_index &&
            artifact.words[offset + operand_index] == operand) {
            return offset;
        }
        offset += count;
    }
    throw std::runtime_error("fixture instruction missing");
}

OffscreenRequest valid_request() {
    OffscreenRequest request;
    request.vertices = {
        {{-1, -1, 0.5F}, {0, 0}}, {{1, -1, 0.5F}, {1, 0}}, {{0, 1, 0.5F}, {0.5F, 1}}};
    request.indices = {0, 1, 2};
    request.texture_extent = {1, 1};
    request.texture_rgba8 = {255, 128, 64, 255};
    request.vertex_shader = vertex_shader();
    request.pixel_shader = pixel_shader();
    return request;
}

class ShaderFiles final {
  public:
    ShaderFiles() {
        auto id = shark::generate_stable_id();
        if (!id) {
            throw std::runtime_error("cannot obtain temporary fixture identity");
        }
        path = std::filesystem::temp_directory_path() / ("shark-shader-" + id.value().to_string());
        if (!std::filesystem::create_directory(path)) {
            throw std::runtime_error("shader fixture directory already exists");
        }
    }
    ShaderFiles(const ShaderFiles&) = delete;
    ShaderFiles& operator=(const ShaderFiles&) = delete;
    ~ShaderFiles() {
        std::error_code error;
        std::filesystem::remove_all(path, error);
    }
    std::filesystem::path path;
};

} // namespace

// Shared only by the CPU graphics-owner seam tests in this test executable.
namespace shark::client::test {
OffscreenRequest offscreen_request_fixture() {
    return valid_request();
}
} // namespace shark::client::test

TEST_CASE("Owned shader artifacts decode real pinned compiler output", "[client][gpu-resources]") {
    for (const auto& shader : {vertex_shader(), pixel_shader()}) {
        REQUIRE(validate_shader_artifact(shader));
        auto bytes = encode(shader);
        auto decoded = decode_shader_artifact(bytes, shader.stage);
        REQUIRE(decoded);
        CHECK(decoded.value().words == shader.words);
        CHECK(decoded.value().entry_point == shader.entry_point);
        bytes[0] = std::byte{0};
        CHECK(validate_shader_artifact(decoded.value()));
        CHECK_FALSE(decode_shader_artifact(bytes, shader.stage));
    }
}

TEST_CASE("Scene shader profile loads real artifacts without accepting cube interfaces",
          "[client][gpu-resources]") {
    ShaderFiles files;
    for (const auto& shader : {scene_vertex_shader(), scene_pixel_shader()}) {
        REQUIRE(validate_shader_artifact(shader, ShaderInterface::scene_unlit));
        CHECK_FALSE(validate_shader_artifact(shader));
        const auto bytes = encode(shader);
        const auto decoded =
            decode_shader_artifact(bytes, shader.stage, ShaderInterface::scene_unlit);
        REQUIRE(decoded);
        CHECK(decoded.value().words == shader.words);
        CHECK(decoded.value().entry_point == shader.entry_point);
        CHECK_FALSE(decode_shader_artifact(bytes, shader.stage));
        const auto path = files.path / (shader.entry_point + ".spv");
        {
            std::ofstream stream(path, std::ios::binary);
            stream.write(reinterpret_cast<const char*>(bytes.data()),
                         static_cast<std::streamsize>(bytes.size()));
            REQUIRE(stream.good());
        }
        const auto loaded = load_shader_artifact(path, shader.stage, ShaderInterface::scene_unlit);
        REQUIRE(loaded);
        CHECK(loaded.value().words == shader.words);
        CHECK_FALSE(load_shader_artifact(path, shader.stage));
        CHECK_FALSE(validate_shader_artifact(shader, static_cast<ShaderInterface>(123)));
    }
    CHECK_FALSE(validate_shader_artifact(vertex_shader(), ShaderInterface::scene_unlit));
    CHECK_FALSE(validate_shader_artifact(pixel_shader(), ShaderInterface::scene_unlit));
}

TEST_CASE("Scene shader layout requires the exact matrix and material constant members",
          "[client][gpu-resources]") {
    auto shader = scene_vertex_shader();
    const auto factor = instruction(shader, 72, 1, 2);
    const auto structure_id = shader.words[factor + 1];
    const auto structure = instruction(shader, 30, structure_id);
    SECTION("factor offset") {
        shader.words[factor + 4] = 80;
    }
    SECTION("factor type") {
        shader.words[structure + 3] = shader.words[structure + 2];
    }
    SECTION("factor cannot be a matrix") {
        shader.words.insert(shader.words.end(), {(4U << 16) | 72U, structure_id, 1, 4});
    }
    SECTION("factor cannot have matrix stride") {
        shader.words.insert(shader.words.end(), {(5U << 16) | 72U, structure_id, 1, 7, 16});
    }
    SECTION("third member decoration") {
        shader.words[factor + 2] = 2;
    }
    SECTION("third member type") {
        shader.words[structure] = (5U << 16) | 30U;
        shader.words.insert(shader.words.begin() + static_cast<std::ptrdiff_t>(structure + 4),
                            shader.words[structure + 3]);
    }
    SECTION("matrix offset") {
        const auto matrix = instruction(shader, 72, 0, 2);
        shader.words[matrix + 4] = 16;
    }
    SECTION("matrix layout") {
        shader.words[instruction(shader, 72, 4, 3) + 3] = 5;
    }
    SECTION("descriptor slot") {
        shader.words[instruction(shader, 71, 33, 2) + 3] = 257;
    }
    REQUIRE_FALSE(validate_shader_artifact(shader, ShaderInterface::scene_unlit));
}

TEST_CASE("Skinned vertex shader requires a read-only bounded palette interface",
          "[client][gpu-resources]") {
    ShaderArtifact shader{ShaderStage::vertex,
                          "vsSkinned",
                          {scene_skinned_vs_words.begin(), scene_skinned_vs_words.end()}};
    REQUIRE(validate_shader_artifact(shader, ShaderInterface::scene_skinned));
    const auto bytes = encode(shader);
    const auto decoded =
        decode_shader_artifact(bytes, ShaderStage::vertex, ShaderInterface::scene_skinned);
    REQUIRE(decoded);
    CHECK(decoded.value().words == shader.words);
    CHECK_FALSE(decode_shader_artifact(bytes, ShaderStage::pixel, ShaderInterface::scene_skinned));
    CHECK_FALSE(decode_shader_artifact(bytes, ShaderStage::vertex, ShaderInterface::scene_unlit));

    SECTION("array stride") {
        shader.words[instruction(shader, 71, 6, 2) + 3] = 32;
    }
    SECTION("member offset") {
        const auto read_only = instruction(shader, 72, 24, 3);
        const auto block = shader.words[read_only + 1];
        const auto offset = instruction(shader, 72, block);
        REQUIRE(shader.words[offset + 3] == 35);
        shader.words[offset + 4] = 16;
    }
    SECTION("write permission") {
        const auto offset = instruction(shader, 72, 24, 3);
        const auto count = shader.words[offset] >> 16U;
        shader.words.erase(shader.words.begin() + static_cast<std::ptrdiff_t>(offset),
                           shader.words.begin() + static_cast<std::ptrdiff_t>(offset + count));
    }
    SECTION("signed joint attributes") {
        shader.words[instruction(shader, 21, 0, 3) + 3] = 1;
    }
    SECTION("descriptor binding") {
        for (std::size_t offset = 5; offset < shader.words.size();) {
            const auto count = shader.words[offset] >> 16U;
            if ((shader.words[offset] & 0xffffU) == 71U && count == 4 &&
                shader.words[offset + 2] == 33 && shader.words[offset + 3] == 0) {
                shader.words[offset + 3] = 1;
                break;
            }
            offset += count;
        }
    }
    CHECK_FALSE(validate_shader_artifact(shader, ShaderInterface::scene_skinned));
}

TEST_CASE("Scene shader stages require color interfaces and no pixel descriptors",
          "[client][gpu-resources]") {
    auto shader = scene_vertex_shader();
    SECTION("vertex color location") {
        for (std::size_t offset = 5; offset < shader.words.size();) {
            const auto count = shader.words[offset] >> 16U;
            if ((shader.words[offset] & 0xffffU) == 71U && count == 4 &&
                shader.words[offset + 2] == 30 && shader.words[offset + 3] == 1) {
                shader.words[offset + 3] = 2;
                break;
            }
            offset += count;
        }
    }
    SECTION("pixel color type") {
        shader = scene_pixel_shader();
        shader.words[instruction(shader, 23, 4, 3) + 3] = 3;
    }
    SECTION("pixel descriptor profile") {
        shader = pixel_shader();
        shader.entry_point = "psScene";
        const auto entry = instruction(shader, 15, 4);
        shader.words[entry + 3] = 0x63537370U; // psSc
        shader.words[entry + 4] = 0x00656e65U; // ene\0
    }
    REQUIRE_FALSE(validate_shader_artifact(shader, ShaderInterface::scene_unlit));
}

TEST_CASE("Shader artifact file loading reports paths and owns its bytes",
          "[client][gpu-resources]") {
    ShaderFiles files;
    const auto path = files.path / std::filesystem::path(u8"cube space \u03bb.spv");
    const auto missing = load_shader_artifact(path, ShaderStage::vertex);
    REQUIRE_FALSE(missing);
    CHECK(missing.error().code == shark::ErrorCode::io_failure);
    CHECK(missing.error().context.operation == "shader.load");
    CHECK_FALSE(missing.error().context.path.empty());
    const auto bytes = encode(vertex_shader());
    {
        std::ofstream output(path, std::ios::binary);
        output.write(reinterpret_cast<const char*>(bytes.data()),
                     static_cast<std::streamsize>(bytes.size()));
        REQUIRE(output.good());
    }
    auto loaded = load_shader_artifact(path, ShaderStage::vertex);
    REQUIRE(loaded);
    CHECK(loaded.value().words == vertex_shader().words);
    CHECK_FALSE(load_shader_artifact(path, ShaderStage::pixel));
    {
        std::ofstream output(path, std::ios::binary | std::ios::trunc);
        output << "bad";
    }
    CHECK(validate_shader_artifact(loaded.value()));
    const auto malformed = load_shader_artifact(path, ShaderStage::vertex);
    REQUIRE_FALSE(malformed);
    CHECK(malformed.error().code == shark::ErrorCode::invalid_argument);
    CHECK_FALSE(malformed.error().context.path.empty());
    {
        std::ofstream output(path, std::ios::binary | std::ios::trunc);
        output.seekp(4 * 1024 * 1024);
        output.put('x');
        REQUIRE(output.good());
    }
    CHECK_FALSE(load_shader_artifact(path, ShaderStage::vertex));
}

TEST_CASE("Shader reader rejects malformed bounded binary framing", "[client][gpu-resources]") {
    CHECK_FALSE(decode_shader_artifact({}, ShaderStage::vertex));
    auto shader = vertex_shader();
    auto bytes = encode(shader);
    bytes.pop_back();
    CHECK_FALSE(decode_shader_artifact(bytes, ShaderStage::vertex));
    bytes.resize(4U * 1024U * 1024U + 4U);
    CHECK_FALSE(decode_shader_artifact(bytes, ShaderStage::vertex));
    SECTION("byte order") {
        shader.words[0] = 0x03022307;
    }
    SECTION("unsupported version") {
        shader.words[1] = 0x00010700;
    }
    SECTION("schema") {
        shader.words[4] = 1;
    }
    SECTION("zero bound") {
        shader.words[3] = 0;
    }
    SECTION("oversized bound") {
        shader.words[3] = 65537;
    }
    SECTION("zero length instruction") {
        shader.words[5] = 17;
    }
    SECTION("truncated instruction") {
        shader.words[5] = 0xffff0011;
    }
    SECTION("truncated tail") {
        shader.words.pop_back();
    }
    CHECK_FALSE(validate_shader_artifact(shader));
}

TEST_CASE("Shader file paths reject malformed native encoding before opening",
          "[client][gpu-resources]") {
    ShaderFiles files;
    const auto path = files.path / "cube.spv";
    const auto bytes = encode(vertex_shader());
    {
        std::ofstream output(path, std::ios::binary);
        output.write(reinterpret_cast<const char*>(bytes.data()),
                     static_cast<std::streamsize>(bytes.size()));
        REQUIRE(output.good());
    }
    REQUIRE(load_shader_artifact(path, ShaderStage::vertex));
    auto nul_native = path.native();
    nul_native.push_back(std::filesystem::path::value_type{});
    nul_native += std::filesystem::path("ignored-suffix").native();
    std::vector<std::filesystem::path> invalid{
        {}, std::filesystem::path(nul_native), std::filesystem::path(std::string(4097, 'x'))};
    std::u8string oversized_utf8;
    for (std::size_t index = 0; index < 2049; ++index) {
        oversized_utf8 += u8"\u03bb";
    }
    invalid.emplace_back(oversized_utf8);
#if defined(_WIN32)
    invalid.emplace_back(std::wstring{static_cast<wchar_t>(0xd800)});
    invalid.emplace_back(std::wstring{static_cast<wchar_t>(0xdc00)});
    invalid.emplace_back(std::wstring{static_cast<wchar_t>(0xd800), L'x'});
#else
    invalid.emplace_back(std::string("\xc0\x80"));
    invalid.emplace_back(std::string("\xed\xa0\x80"));
    invalid.emplace_back(std::string("\xf4\x90\x80\x80"));
    invalid.emplace_back(std::string("\xc2"));
    invalid.emplace_back(std::string("\xe0\x80\x80"));
    invalid.emplace_back(std::string("\xc2x"));
#endif
    for (const auto& candidate : invalid) {
        const auto result = load_shader_artifact(candidate, ShaderStage::vertex);
        REQUIRE_FALSE(result);
        CHECK(result.error().code == shark::ErrorCode::invalid_path);
        CHECK(result.error().context.operation == "shader.load");
        CHECK(result.error().context.path.empty());
    }
    const auto directory = load_shader_artifact(files.path, ShaderStage::vertex);
    REQUIRE_FALSE(directory);
    CHECK(directory.error().code == shark::ErrorCode::io_failure);
    CHECK(directory.error().context.path.size() <= 4096);
}

TEST_CASE("Shader reader rejects stage entry and interface mutations", "[client][gpu-resources]") {
    auto shader = vertex_shader();
    SECTION("stage") {
        shader.stage = ShaderStage::pixel;
    }
    SECTION("unsupported stage") {
        shader.stage = static_cast<ShaderStage>(123);
    }
    SECTION("entry contract") {
        shader.entry_point = "main";
    }
    SECTION("entry payload") {
        shader.words[instruction(shader, 15, 0) + 3] = 0x616d;
    }
    SECTION("interface ID out of bound") {
        shader.words[instruction(shader, 15, 0) + 5] = shader.words[3];
    }
    SECTION("missing interface variable") {
        shader.words[instruction(shader, 15, 0) + 5] = 1;
    }
    SECTION("duplicate interface variable") {
        shader.words[instruction(shader, 15, 0) + 5] = 3;
    }
    SECTION("vertex position float width") {
        shader.words[instruction(shader, 23, 15) + 3] = 4;
    }
    SECTION("vertex UV location") {
        shader.words[instruction(shader, 71, 3) + 3] = 2;
    }
    SECTION("interstage UV width") {
        shader.words[instruction(shader, 23, 17) + 3] = 3;
    }
    SECTION("position builtin") {
        shader.words[instruction(shader, 71, 4) + 3] = 1;
    }
    SECTION("unsupported decoration group") {
        shader.words.push_back((1U << 16) | 73U);
    }
    const auto result = validate_shader_artifact(shader);
    REQUIRE_FALSE(result);
    CHECK(result.error().code == shark::ErrorCode::invalid_argument);
    CHECK(result.error().context.operation == "shader.layout");
}

TEST_CASE("Shader reader rejects mismatched descriptor and matrix layouts",
          "[client][gpu-resources]") {
    auto shader = vertex_shader();
    SECTION("set") {
        shader.words[instruction(shader, 71, 34, 2) + 3] = 1;
    }
    SECTION("binding") {
        shader.words[instruction(shader, 71, 33, 2) + 3] = 257;
    }
    SECTION("duplicate set decoration") {
        shader.words.insert(shader.words.end(), {(4U << 16) | 71U, 6, 34, 0});
    }
    SECTION("duplicate type") {
        shader.words.insert(shader.words.end(), {(3U << 16) | 22U, 10, 32});
    }
    SECTION("member offset") {
        shader.words[instruction(shader, 72, 35, 3) + 4] = 16;
    }
    SECTION("member stride") {
        shader.words[instruction(shader, 72, 7, 3) + 4] = 32;
    }
    SECTION("member major order") {
        shader.words[instruction(shader, 72, 4, 3) + 3] = 5;
    }
    SECTION("member index") {
        shader.words[instruction(shader, 72, 35, 3) + 2] = 1;
    }
    SECTION("matrix dimension") {
        shader.words[instruction(shader, 24, 13) + 3] = 3;
    }
    SECTION("descriptor type") {
        shader.words[instruction(shader, 32, 14) + 3] = 12;
    }
    SECTION("pointer storage class") {
        shader.words[instruction(shader, 32, 14) + 2] = 0;
    }
    REQUIRE_FALSE(validate_shader_artifact(shader));
}

TEST_CASE("Pixel stage requires exact texture sampler and color interfaces",
          "[client][gpu-resources]") {
    auto shader = pixel_shader();
    SECTION("texture array") {
        shader.words[instruction(shader, 25, 6) + 5] = 1;
    }
    SECTION("texture dimension") {
        shader.words[instruction(shader, 25, 6) + 3] = 2;
    }
    SECTION("storage image") {
        shader.words[instruction(shader, 25, 6) + 7] = 2;
    }
    SECTION("texture component type") {
        shader.words[instruction(shader, 22, 9) + 2] = 64;
    }
    SECTION("sampler binding") {
        const auto offset = instruction(shader, 71, 5);
        shader.words[offset + 3] = 1; // First decoration is DescriptorSet.
    }
    SECTION("color width") {
        shader.words[instruction(shader, 23, 10) + 3] = 3;
    }
    SECTION("sampler type") {
        shader.words[instruction(shader, 32, 12) + 3] = 6;
    }
    REQUIRE_FALSE(validate_shader_artifact(shader));
}

TEST_CASE("Offscreen request validates bounded owned triangle uploads", "[client][gpu-resources]") {
    auto request = valid_request();
    REQUIRE(validate_offscreen_request(request));
    SECTION("zero target extent") {
        request.extent.width = 0;
    }
    SECTION("oversized target extent") {
        request.extent.height = 1025;
    }
    SECTION("zero texture extent") {
        request.texture_extent.height = 0;
    }
    SECTION("overflowing texture extent") {
        request.texture_extent = {std::numeric_limits<std::uint32_t>::max(),
                                  std::numeric_limits<std::uint32_t>::max()};
    }
    SECTION("short upload") {
        request.texture_rgba8.pop_back();
    }
    SECTION("trailing upload") {
        request.texture_rgba8.push_back(0);
    }
    SECTION("too few vertices") {
        request.vertices.pop_back();
    }
    SECTION("too many vertices") {
        request.vertices.resize(65537);
    }
    SECTION("index outside vertex storage") {
        request.indices[2] = 3;
    }
    SECTION("incomplete triangle") {
        request.indices.pop_back();
    }
    SECTION("too many indices") {
        request.indices.resize(196611);
    }
    SECTION("infinite vertex") {
        request.vertices[0].position[0] = std::numeric_limits<float>::infinity();
    }
    SECTION("NaN UV") {
        request.vertices[0].uv[1] = std::numeric_limits<float>::quiet_NaN();
    }
    SECTION("NaN matrix") {
        request.transform[12] = std::numeric_limits<float>::quiet_NaN();
    }
    SECTION("wrong stage") {
        request.pixel_shader = vertex_shader();
    }
    SECTION("mutated loaded artifact") {
        request.vertex_shader.words[0] = 0;
    }
    REQUIRE_FALSE(validate_offscreen_request(request));
}

TEST_CASE("Offscreen upload accepts the documented finite boundary", "[client][gpu-resources]") {
    auto request = valid_request();
    request.extent = {1024, 1024};
    request.texture_extent = {1024, 1024};
    request.texture_rgba8.resize(1024U * 1024U * 4U);
    request.vertices.resize(65536);
    request.indices.resize(196608, 65535);
    REQUIRE(validate_offscreen_request(request));
}

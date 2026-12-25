#include "graphics_scene.hpp"

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <limits>
#include <type_traits>

namespace shark::client::detail {
namespace {
Error failure(const char* operation, const char* message) {
    return {ErrorCode::execution_failed, message, {.operation = operation}};
}
template <class Handle, class Resources> Handle checked(Handle handle, Resources& resources) {
    if (!handle)
        throw failure("graphics.scene.create", "NVRHI resource creation returned no handle");
    ++resources.created;
    return handle;
}
nvrhi::TextureDesc target_desc(WindowExtent extent, nvrhi::Format format, const char* name) {
    return nvrhi::TextureDesc()
        .setWidth(extent.width)
        .setHeight(extent.height)
        .setFormat(format)
        .setIsRenderTarget(true)
        .setDebugName(name)
        .enableAutomaticStateTracking(format == nvrhi::Format::D32
                                          ? nvrhi::ResourceStates::DepthWrite
                                          : nvrhi::ResourceStates::RenderTarget);
}
std::size_t pipeline_index(const SceneViewportDraw& draw) noexcept {
    if (draw.hud)
        return 3U;
    return draw.double_sided ? 2U : draw.mirrored ? 1U : 0U;
}
struct Constants {
    std::array<float, 16> transform;
    std::array<float, 4> base_color;
};
static_assert(std::is_standard_layout_v<Constants> && sizeof(Constants) == 80);
static_assert(offsetof(Constants, base_color) == 64);
static_assert(std::is_standard_layout_v<SceneViewportVertex> && sizeof(SceneViewportVertex) == 28);
static_assert(std::is_standard_layout_v<SceneViewportSkinVertex> &&
              sizeof(SceneViewportSkinVertex) == 24);
static_assert(offsetof(SceneViewportSkinVertex, weights) == 8);
static_assert(sizeof(std::array<float, 16>) == 4 * sizeof(std::array<float, 4>));

void read_rows(nvrhi::IDevice& device, nvrhi::IStagingTexture* staging, WindowExtent extent,
               void* destination) {
    std::size_t pitch = 0;
    const auto* mapped = static_cast<const std::byte*>(device.mapStagingTexture(
        staging, nvrhi::TextureSlice(), nvrhi::CpuAccessMode::Read, &pitch));
    const auto unmap = [&device, staging](const std::byte*) {
        device.unmapStagingTexture(staging);
    };
    const std::unique_ptr<const std::byte, decltype(unmap)> guard(mapped, unmap);
    const auto packed_pitch = static_cast<std::size_t>(extent.width) * 4;
    if (!mapped || pitch < packed_pitch ||
        pitch > std::numeric_limits<std::size_t>::max() / extent.height)
        throw failure("graphics.scene.readback", "Invalid staging mapping or row pitch");
    if (pitch == packed_pitch) {
        std::memcpy(destination, mapped, packed_pitch * extent.height);
        return;
    }
    auto* output = static_cast<std::byte*>(destination);
    for (std::uint32_t row = 0; row < extent.height; ++row)
        std::memcpy(output + row * packed_pitch, mapped + row * pitch, packed_pitch);
}

std::unique_ptr<SceneTarget> create_target(nvrhi::IDevice& device, WindowExtent extent,
                                           bool fail_partial, nvrhi::ITexture* color,
                                           bool capture) {
    auto target = std::make_unique<SceneTarget>();
    target->extent = extent;
    target->color =
        color ? nvrhi::TextureHandle(color)
              : checked(device.createTexture(target_desc(extent, nvrhi::Format::RGBA8_UNORM,
                                                         "Shark scene viewport color")),
                        *target);
    target->depth = checked(
        device.createTexture(target_desc(extent, nvrhi::Format::D32, "Shark scene viewport depth")),
        *target);
    if (fail_partial)
        throw failure("graphics.test.scene_partial_creation",
                      "Injected failure after creating candidate scene attachments");
    if (capture) {
        target->color_readback = checked(
            device.createStagingTexture(target->color->getDesc(), nvrhi::CpuAccessMode::Read),
            *target);
        target->depth_readback = checked(
            device.createStagingTexture(target->depth->getDesc(), nvrhi::CpuAccessMode::Read),
            *target);
    }
    target->framebuffer = checked(device.createFramebuffer(nvrhi::FramebufferDesc()
                                                               .addColorAttachment(target->color)
                                                               .setDepthAttachment(target->depth)),
                                  *target);
    return target;
}
} // namespace

std::unique_ptr<SceneTarget> create_scene_target(nvrhi::IDevice& device, WindowExtent extent,
                                                 bool fail_partial) {
    return create_target(device, extent, fail_partial, nullptr, true);
}
std::unique_ptr<SceneTarget> create_sampled_scene_target(nvrhi::IDevice& device,
                                                         WindowExtent extent, bool fail_partial) {
    return create_target(device, extent, fail_partial, nullptr, false);
}
std::unique_ptr<SceneTarget> create_window_scene_target(nvrhi::IDevice& device,
                                                        nvrhi::ITexture* color, WindowExtent extent,
                                                        bool capture, bool fail_partial) {
    return create_target(device, extent, fail_partial, color, capture);
}

bool SceneFrameResources::fits(const SceneViewportRequest& request) const {
    const auto same = [](const ShaderArtifact& a, const ShaderArtifact& b) {
        return a.stage == b.stage && a.entry_point == b.entry_point && a.words == b.words;
    };
    if (!layout || commands || submitted || unretired_recording ||
        draws.size() != request.draws.size() || draws.empty() ||
        skin_palettes.size() != request.skin_palettes.size() ||
        !same(layout->vertex, request.vertex_shader) ||
        !same(layout->pixel, request.pixel_shader) ||
        layout->skinned.has_value() != request.skinned_vertex_shader.has_value() ||
        (layout->skinned && !same(*layout->skinned, *request.skinned_vertex_shader)) ||
        vertices->getDesc().byteSize < request.vertices.size() * sizeof(SceneViewportVertex) ||
        indices->getDesc().byteSize < request.indices.size() * sizeof(std::uint32_t) ||
        (skin_vertices && skin_vertices->getDesc().byteSize <
                              request.skin_vertices.size() * sizeof(SceneViewportSkinVertex)))
        return false;
    for (std::size_t i = 0; i < skin_palettes.size(); ++i)
        if (skin_palettes[i]->getDesc().byteSize !=
            request.skin_palettes[i].size() * sizeof(std::array<float, 16>))
            return false;
    for (std::size_t i = 0; i < draws.size(); ++i) {
        const auto& draw = request.draws[i];
        const auto& variant = draw.palette_index ? skinned : rigid;
        if (draw.palette_index != draws[i].palette || !variant.pipelines[pipeline_index(draw)])
            return false;
    }
    return true;
}

std::unique_ptr<SceneFrameResources> create_scene_frame(nvrhi::IDevice& device,
                                                        const SceneViewportRequest& request,
                                                        const SceneTarget& target,
                                                        bool fail_partial, bool own_commands) {
    auto frame = std::make_unique<SceneFrameResources>();
    auto& resources = *frame;
    if (own_commands)
        resources.commands = checked(device.createCommandList(), resources);
    if (fail_partial && request.skin_palettes.empty())
        throw failure("graphics.test.scene_partial_creation",
                      "Injected failure while creating a candidate scene frame");
    if (request.draws.empty())
        return frame;

    if (own_commands)
        resources.layout.emplace(SceneFrameResources::Layout{
            request.vertex_shader, request.pixel_shader, request.skinned_vertex_shader});
    const auto shader = [&device, &resources](const ShaderArtifact& artifact,
                                              nvrhi::ShaderType type) {
        nvrhi::ShaderDesc desc;
        desc.shaderType = type;
        desc.entryName = artifact.entry_point;
        desc.debugName = "Shark offline scene shader";
        return checked(device.createShader(desc, artifact.words.data(),
                                           artifact.words.size() * sizeof(std::uint32_t)),
                       resources);
    };
    resources.pixel_shader = shader(request.pixel_shader, nvrhi::ShaderType::Pixel);
    const std::array attributes{
        nvrhi::VertexAttributeDesc()
            .setName("POSITION")
            .setFormat(nvrhi::Format::RGB32_FLOAT)
            .setOffset(static_cast<std::uint32_t>(offsetof(SceneViewportVertex, position)))
            .setElementStride(sizeof(SceneViewportVertex)),
        nvrhi::VertexAttributeDesc()
            .setName("COLOR")
            .setFormat(nvrhi::Format::RGBA32_FLOAT)
            .setOffset(static_cast<std::uint32_t>(offsetof(SceneViewportVertex, color)))
            .setElementStride(sizeof(SceneViewportVertex))};
    const auto create_layouts = [&](ScenePipelineResources& variant, const ShaderArtifact& artifact,
                                    std::span<const nvrhi::VertexAttributeDesc> inputs,
                                    bool skinned) {
        variant.vertex_shader = shader(artifact, nvrhi::ShaderType::Vertex);
        variant.input_layout = checked(
            device.createInputLayout(inputs.data(), static_cast<std::uint32_t>(inputs.size()),
                                     variant.vertex_shader),
            resources);
        nvrhi::BindingLayoutDesc layout;
        layout
            .setVisibility(skinned ? nvrhi::ShaderType::Vertex
                                   : nvrhi::ShaderType::Vertex | nvrhi::ShaderType::Pixel)
            .addItem(nvrhi::BindingLayoutItem::ConstantBuffer(0));
        if (skinned)
            layout.addItem(nvrhi::BindingLayoutItem::StructuredBuffer_SRV(0));
        variant.binding_layout = checked(device.createBindingLayout(layout), resources);
    };
    if (std::any_of(request.draws.begin(), request.draws.end(),
                    [](const SceneViewportDraw& draw) { return !draw.palette_index; }))
        create_layouts(resources.rigid, request.vertex_shader, attributes, false);
    if (request.skinned_vertex_shader) {
        const std::array skinned_attributes{
            attributes[0], attributes[1],
            nvrhi::VertexAttributeDesc()
                .setName("BLENDINDICES")
                .setFormat(nvrhi::Format::RGBA16_UINT)
                .setOffset(static_cast<std::uint32_t>(offsetof(SceneViewportSkinVertex, joints)))
                .setElementStride(sizeof(SceneViewportSkinVertex))
                .setBufferIndex(1),
            nvrhi::VertexAttributeDesc()
                .setName("BLENDWEIGHT")
                .setFormat(nvrhi::Format::RGBA32_FLOAT)
                .setOffset(static_cast<std::uint32_t>(offsetof(SceneViewportSkinVertex, weights)))
                .setElementStride(sizeof(SceneViewportSkinVertex))
                .setBufferIndex(1)};
        create_layouts(resources.skinned, *request.skinned_vertex_shader, skinned_attributes, true);
        resources.skin_vertices = checked(
            device.createBuffer(
                nvrhi::BufferDesc()
                    .setByteSize(request.skin_vertices.size() * sizeof(SceneViewportSkinVertex))
                    .setIsVertexBuffer(true)
                    .setDebugName("Shark scene skin influences")
                    .enableAutomaticStateTracking(nvrhi::ResourceStates::VertexBuffer)),
            resources);
        resources.skin_palettes.reserve(request.skin_palettes.size());
        for (const auto& palette : request.skin_palettes) {
            // Each binding uses the entire buffer at offset zero. The shader
            // reads four float4 columns per joint. Mesh instances sharing this
            // palette bind the same buffer.
            resources.skin_palettes.push_back(checked(
                device.createBuffer(nvrhi::BufferDesc()
                                        .setByteSize(palette.size() * sizeof(palette.front()))
                                        .setStructStride(sizeof(std::array<float, 4>))
                                        .setDebugName("Shark scene joint palette")
                                        .enableAutomaticStateTracking(
                                            nvrhi::ResourceStates::NonPixelShaderResource)),
                resources));
            if (fail_partial)
                throw failure("graphics.test.scene_partial_creation",
                              "Injected failure after creating a candidate skin palette");
        }
    }
    resources.vertices = checked(
        device.createBuffer(nvrhi::BufferDesc()
                                .setByteSize(request.vertices.size() * sizeof(SceneViewportVertex))
                                .setIsVertexBuffer(true)
                                .setDebugName("Shark scene vertices")
                                .enableAutomaticStateTracking(nvrhi::ResourceStates::VertexBuffer)),
        resources);
    resources.indices = checked(
        device.createBuffer(nvrhi::BufferDesc()
                                .setByteSize(request.indices.size() * sizeof(std::uint32_t))
                                .setIsIndexBuffer(true)
                                .setDebugName("Shark scene indices")
                                .enableAutomaticStateTracking(nvrhi::ResourceStates::IndexBuffer)),
        resources);

    resources.draws.reserve(request.draws.size());
    for (const auto& draw : request.draws) {
        auto& variant = draw.palette_index ? resources.skinned : resources.rigid;
        const auto index = pipeline_index(draw);
        if (!variant.pipelines[index]) {
            nvrhi::GraphicsPipelineDesc pipeline;
            pipeline.setVertexShader(variant.vertex_shader)
                .setPixelShader(resources.pixel_shader)
                .setInputLayout(variant.input_layout)
                .addBindingLayout(variant.binding_layout);
            pipeline.renderState.depthStencilState.setDepthTestEnable(!draw.hud)
                .setDepthWriteEnable(!draw.hud)
                .setDepthFunc(nvrhi::ComparisonFunc::LessOrEqual);
            auto& raster = pipeline.renderState.rasterState;
            raster.setFrontCounterClockwise(!draw.mirrored).setCullBack().enableDepthClip();
            if (draw.double_sided)
                raster.setCullNone();
            variant.pipelines[index] = checked(
                device.createGraphicsPipeline(pipeline, target.framebuffer->getFramebufferInfo()),
                resources);
        }
        SceneDrawResources value;
        value.palette = draw.palette_index;
        value.constants =
            checked(device.createBuffer(
                        nvrhi::BufferDesc()
                            .setByteSize(sizeof(Constants))
                            .setIsConstantBuffer(true)
                            .setDebugName("Shark scene draw constants")
                            .enableAutomaticStateTracking(nvrhi::ResourceStates::ConstantBuffer)),
                    resources);
        nvrhi::BindingSetDesc bindings;
        bindings.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, value.constants));
        if (draw.palette_index)
            bindings.addItem(nvrhi::BindingSetItem::StructuredBuffer_SRV(
                0, resources.skin_palettes[*draw.palette_index]));
        value.bindings =
            checked(device.createBindingSet(bindings, variant.binding_layout), resources);
        resources.draws.push_back(std::move(value));
    }
    return frame;
}

namespace {
void record_frame(SceneFrameResources& resources, const SceneViewportRequest& request,
                  const SceneTarget& target, nvrhi::ICommandList& commands, bool upload,
                  bool clear_color) {
    if (upload && !request.draws.empty()) {
        // The complete draw inventory is known before recording. Transition
        // all uploads in two batches. Lazy per-binding transitions would
        // force Vulkan to end and restart rendering between successive draws.
        const auto transition = [&](bool writing) {
            using State = nvrhi::ResourceStates;
            const auto set = [&](nvrhi::IBuffer* buffer, State reading) {
                commands.setBufferState(buffer, writing ? State::CopyDest : reading);
            };
            set(resources.vertices, State::VertexBuffer);
            set(resources.indices, State::IndexBuffer);
            if (resources.skin_vertices)
                set(resources.skin_vertices, State::VertexBuffer);
            for (const auto& palette : resources.skin_palettes)
                set(palette, State::NonPixelShaderResource);
            for (const auto& draw : resources.draws)
                set(draw.constants, State::ConstantBuffer);
            commands.commitBarriers();
        };
        transition(true);
        commands.writeBuffer(resources.vertices, request.vertices.data(),
                             request.vertices.size() * sizeof(SceneViewportVertex));
        commands.writeBuffer(resources.indices, request.indices.data(),
                             request.indices.size() * sizeof(std::uint32_t));
        if (resources.skin_vertices) {
            commands.writeBuffer(resources.skin_vertices, request.skin_vertices.data(),
                                 request.skin_vertices.size() * sizeof(SceneViewportSkinVertex));
            for (std::size_t index = 0; index < request.skin_palettes.size(); ++index) {
                const auto& palette = request.skin_palettes[index];
                commands.writeBuffer(resources.skin_palettes[index], palette.data(),
                                     palette.size() * sizeof(palette.front()));
            }
        }
        for (std::size_t index = 0; index < request.draws.size(); ++index) {
            const Constants constants{request.draws[index].transform,
                                      request.draws[index].base_color};
            commands.writeBuffer(resources.draws[index].constants, &constants, sizeof(constants));
        }
        transition(false);
    }
    if (clear_color)
        commands.clearTextureFloat(target.color, nvrhi::AllSubresources, nvrhi::Color(0, 0, 0, 1));
    commands.clearDepthStencilTexture(target.depth, nvrhi::AllSubresources, true, 1.0F, false, 0);
    for (std::size_t index = 0; index < request.draws.size(); ++index) {
        const auto& draw = request.draws[index];
        const auto& variant = draw.palette_index ? resources.skinned : resources.rigid;
        nvrhi::GraphicsState state;
        state.setPipeline(variant.pipelines[pipeline_index(draw)])
            .setFramebuffer(target.framebuffer)
            .addBindingSet(resources.draws[index].bindings)
            .addVertexBuffer(
                nvrhi::VertexBufferBinding().setBuffer(resources.vertices).setSlot(0).setOffset(0))
            .setIndexBuffer(nvrhi::IndexBufferBinding()
                                .setBuffer(resources.indices)
                                .setFormat(nvrhi::Format::R32_UINT)
                                .setOffset(0));
        if (draw.palette_index)
            state.addVertexBuffer(nvrhi::VertexBufferBinding()
                                      .setBuffer(resources.skin_vertices)
                                      .setSlot(1)
                                      .setOffset(0));
        // Cancel NVRHI's native Vulkan Y inversion; the supplied projection
        // already contains the sole Y flip. Native viewport height is positive.
        state.viewport.addViewport(nvrhi::Viewport(0.0F, static_cast<float>(target.extent.width),
                                                   static_cast<float>(target.extent.height), 0.0F,
                                                   0.0F, 1.0F));
        state.viewport.addScissorRect(nvrhi::Rect(0, static_cast<int>(target.extent.width), 0,
                                                  static_cast<int>(target.extent.height)));
        commands.setGraphicsState(state);
        commands.drawIndexed(nvrhi::DrawArguments()
                                 .setVertexCount(draw.index_count)
                                 .setStartIndexLocation(draw.first_index));
    }
    if (target.color_readback) {
        commands.copyTexture(target.color_readback, nvrhi::TextureSlice(), target.color,
                             nvrhi::TextureSlice());
        commands.copyTexture(target.depth_readback, nvrhi::TextureSlice(), target.depth,
                             nvrhi::TextureSlice());
    }
}
} // namespace
void record_scene_frame(SceneFrameResources& resources, const SceneViewportRequest& request,
                        const SceneTarget& target) {
    record_frame(resources, request, target, *resources.commands, true, true);
    resources.commands->close();
}
void record_window_scene_frame(SceneFrameResources& resources, const SceneViewportRequest& request,
                               const SceneTarget& target, nvrhi::ICommandList& commands,
                               bool upload) {
    record_frame(resources, request, target, commands, upload, false);
}
void record_sampled_scene_frame(SceneFrameResources& resources, const SceneViewportRequest& request,
                                const SceneTarget& target, nvrhi::ICommandList& commands,
                                bool upload) {
    record_frame(resources, request, target, commands, upload, true);
    // The following GUI draw samples the completed linear color attachment in
    // this same command list. Automatic tracking records the render-to-read edge.
    commands.setTextureState(target.color, nvrhi::AllSubresources,
                             nvrhi::ResourceStates::ShaderResource);
    commands.commitBarriers();
}

OffscreenReadback read_scene_frame(nvrhi::IDevice& device, const SceneFrameResources& frame,
                                   const SceneTarget& target) {
    return read_scene_target(device, target, frame.submitted, frame.created);
}
OffscreenReadback read_scene_target(nvrhi::IDevice& device, const SceneTarget& target,
                                    std::uint64_t submitted, std::uint32_t created,
                                    OffscreenReadback recycle) {
    OffscreenReadback result;
    result.rgba8 = std::move(recycle.rgba8);
    result.depth = std::move(recycle.depth);
    result.extent = target.extent;
    const auto pixels = static_cast<std::size_t>(target.extent.width) * target.extent.height;
    result.rgba8.resize(pixels * 4);
    result.depth.resize(pixels);
    read_rows(device, target.color_readback, target.extent, result.rgba8.data());
    read_rows(device, target.depth_readback, target.extent, result.depth.data());
    result.submitted = submitted;
    result.completed = submitted;
    result.created_resources = created;
    return result;
}
} // namespace shark::client::detail

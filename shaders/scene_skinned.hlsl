#include "scene_unlit.hlsl"

// Four consecutive asset-space columns per joint, in the skin's slot order.
[[vk::binding(0, 0)]] StructuredBuffer<float4> jointColumns : register(t0);

struct SkinnedVertexInput {
    [[vk::location(0)]] float3 position : POSITION;
    [[vk::location(1)]] float4 color : COLOR0;
    [[vk::location(2)]] uint4 joints : BLENDINDICES0;
    [[vk::location(3)]] float4 weights : BLENDWEIGHT0;
};

SceneVertexOutput vsSkinned(SkinnedVertexInput input) {
    float3 position = 0.0;
    [unroll]
    for (uint lane = 0; lane < 4; ++lane) {
        uint column = 4 * input.joints[lane];
        float3 transformed = jointColumns[column].xyz * input.position.x +
                             jointColumns[column + 1].xyz * input.position.y +
                             jointColumns[column + 2].xyz * input.position.z +
                             jointColumns[column + 3].xyz;
        position += input.weights[lane] * transformed;
    }
    SceneVertexOutput output;
    output.position = mul(scene.worldViewProjection, float4(position, 1.0));
    output.color = input.color * scene.baseColor;
    return output;
}

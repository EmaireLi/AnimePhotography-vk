#include "shader_data.slang"

[[vk::binding(0, 0)]]
StructuredBuffer<ShaderData> frameData;
[[vk::binding(1,0)]] StructuredBuffer<float4x4> jointPalette;
[[vk::binding(2,0)]] StructuredBuffer<GpuMaterial> materials;

[[vk::binding(0,1)]] Sampler2D textures[];
struct ShadowInput {
    [[vk::location(2)]] float2 uv:TEXCOORD0;
    [[vk::location(4)]] uint material:TEXCOORD2;
    [[vk::location(0)]] float3 position : POSITION;
    [[vk::location(3)]] uint objectIndex : TEXCOORD1;
    [[vk::location(5)]] uint4 joints : BLENDINDICES;
    [[vk::location(6)]] float4 weights : BLENDWEIGHT;
    [[vk::location(7)]] uint morphRow : TEXCOORD10;
};

struct ShadowVertex { float4 position:SV_Position; float2 uv:TEXCOORD0; nointerpolation uint material:TEXCOORD1; };
[shader("vertex")]
ShadowVertex shadow_vertex(
    ShadowInput input
) {
    float3 localPosition = input.position;
    if (input.objectIndex == 0 && frameData[0].characterParams.w > 0.5) {
        localPosition += evaluate_expression_morph(frameData,input.morphRow);
        float4x4 skin =
            jointPalette[input.joints.x] * input.weights.x +
            jointPalette[input.joints.y] * input.weights.y +
            jointPalette[input.joints.z] * input.weights.z +
            jointPalette[input.joints.w] * input.weights.w;
        if (dot(input.weights, 1.0) > 0.0001) {
            localPosition = mul(skin, float4(localPosition, 1.0)).xyz;
        }
    }
    float4 worldPosition = mul(
        frameData[0].model[input.objectIndex],
        float4(localPosition, 1.0)
    );
    ShadowVertex vertex;
    vertex.position=mul(frameData[0].lightViewProjection, worldPosition);
    vertex.uv=input.uv;
    vertex.material=input.material;
    return vertex;
}

[shader("fragment")]
void shadow_cutout(ShadowVertex input){
    uint m=input.material;
    float4 params=materials[m].Render;
    if(uint(round(params.z))!=1) return;
    uint tex=uint(round(materials[m].Material.x));
    float alpha=materials[m].BaseColor.a*(tex?textures[NonUniformResourceIndex(tex-1)].Sample(input.uv).a:1.);
    clip(alpha-cutoutThreshold(params,alpha));
}

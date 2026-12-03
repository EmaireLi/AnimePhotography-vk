#include "shader_data.slang"

[[vk::binding(0, 0)]]
StructuredBuffer<ShaderData> frameData;
[[vk::binding(1,0)]] StructuredBuffer<float4x4> jointPalette;
[[vk::binding(2,0)]] StructuredBuffer<GpuMaterial> materials;

struct OutlineInput {
    [[vk::location(0)]] float3 position : POSITION;
    [[vk::location(3)]] uint objectIndex : TEXCOORD1;
    [[vk::location(4)]] uint materialIndex : TEXCOORD2;
    [[vk::location(5)]] uint4 joints : BLENDINDICES;
    [[vk::location(6)]] float4 weights : BLENDWEIGHT;
    [[vk::location(7)]] uint morphRow : TEXCOORD10;
    [[vk::location(8)]] float4 outlineNormalScale : TEXCOORD3;
};

struct OutlineVSOutput {
    [[vk::location(1)]] float3 worldNormal:TEXCOORD1;
    float4 position : SV_POSITION;
    [[vk::location(0)]] nointerpolation uint materialIndex : TEXCOORD0;
};

[shader("vertex")]
OutlineVSOutput outline_vertex(
    OutlineInput input
) {
    OutlineVSOutput output;
    output.worldNormal=float3(0,1,0);
    output.materialIndex = input.materialIndex;

    // Materials with OutlineWidthMode == None (eyes, lashes, brows, highlights)
    // or zero masked width collapse outside clip space so they never smear facial details.
    if (input.outlineNormalScale.w <= 0.0001 || frameData[0].characterStyle.y <= 0.001) {
        output.position = float4(0.0, 0.0, 2.0, 1.0);
        return output;
    }

    float3 localPosition = input.position;
    float3 smoothNormal = input.outlineNormalScale.xyz;
    localPosition += evaluate_expression_morph(frameData,input.morphRow);
    smoothNormal += evaluate_expression_morph(frameData,input.morphRow,12);

    float4x4 skin =
        jointPalette[input.joints.x] * input.weights.x +
        jointPalette[input.joints.y] * input.weights.y +
        jointPalette[input.joints.z] * input.weights.z +
        jointPalette[input.joints.w] * input.weights.w;
    if (dot(input.weights, 1.0) > 0.0001) {
        localPosition = mul(skin, float4(localPosition, 1.0)).xyz;
        smoothNormal = mul((float3x3)skin, smoothNormal);
    }

    float4x4 model = frameData[0].model[input.objectIndex];
    output.worldNormal=normalize(mul((float3x3)model,smoothNormal));
    float4 viewPosition = mul(
        frameData[0].view,
        mul(model, float4(localPosition, 1.0))
    );
    float3 viewNormal = normalize(
        mul((float3x3)mul(frameData[0].view, model), smoothNormal)
    );

    // Projection-aware pixel scaling keeps ink lines delicate in close-ups and
    // legible in full-body framing, modulated by VRoid's per-vertex outline mask.
    float projScaleY = max(abs(frameData[0].projection[1][1]), 0.25);
    float pixelWorldSize = max(-viewPosition.z, 0.15) * 2.0 / (projScaleY * frameData[0].renderExtent.y);
    float normalizedMask = clamp(input.outlineNormalScale.w / 0.075, 0.0, 2.0);
    float logicalWidth = frameData[0].characterStyle.y * normalizedMask * 0.85;
    float guarded = max(logicalWidth, smoothstep(0., .6, logicalWidth));
    float extrusion = pixelWorldSize * guarded * frameData[0].renderExtent.y / frameData[0].renderExtent.w;

    viewPosition.xyz += viewNormal * extrusion;
    viewPosition.z -= clamp(max(-viewPosition.z, .2) * .00016, .00004, .0015);
    output.position = mul(frameData[0].projection, viewPosition);
    return output;
}

[shader("fragment")]
float4 outline_fragment(
    OutlineVSOutput input
) : SV_TARGET {
    float3 matOutline = materials[input.materialIndex].OutlineColor.rgb;
    float3 baseOutline = lerp(matOutline, frameData[0].characterOutline.rgb, 0.45);
    float mixFactor=materials[input.materialIndex].OutlineColor.a;
    float3 illumination=frameData[0].lightColorEnabled[0].rgb+
        .3*frameData[0].probeControl.x*evaluateProbe(frameData,normalize(input.worldNormal))/3.141593;
    return float4(baseOutline*lerp(1.,clamp(illumination,.35,2.),mixFactor),1.);
}

// Custom Dear ImGui fragment shader for Option S1 (sRGB vertex color -> linear FP32)
[[vk::binding(0, 0)]] Texture2D<float4> _Texture;
[[vk::binding(0, 1)]] SamplerState _Sampler;

struct PSInput {
    [[vk::location(0)]] float4 color : COLOR0;
    [[vk::location(1)]] float2 uv    : TEXCOORD0;
};

float3 srgbToLinear(float3 c) {
    float3 low  = c / 12.92;
    float3 high = pow((c + 0.055) / 1.055, 2.4);
    return select(c <= 0.04045, low, high);
}

[shader("fragment")]
float4 imgui_srgb_fragment(PSInput input) : SV_Target0 {
    float4 tex = _Texture.Sample(_Sampler, input.uv);
    // Convert ONLY vertex Color.rgb from sRGB -> linear.
    // Filmstrip thumbnails are VK_FORMAT_R8G8B8A8_SRGB (GPU sampler linearizes tex.rgb).
    // Font atlas is VK_FORMAT_R8G8B8A8_UNORM with RGB=(1,1,1) and linear coverage in tex.a.
    float3 linearVertRgb = srgbToLinear(saturate(input.color.rgb));
    return float4(linearVertRgb * tex.rgb, input.color.a * tex.a);
}

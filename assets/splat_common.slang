#include "shader_data.slang"
struct Gaussian { float4 posAlpha, scale, q, rgb, sh[3]; };
struct Projected { float4 centerDepth, axes, rgba; };
[[vk::binding(0,0)]] StructuredBuffer<ShaderData> frame;
[[vk::binding(1,0)]] StructuredBuffer<Gaussian> source;
#ifdef SPLAT_GRAPHICS
[[vk::binding(2,0)]] StructuredBuffer<Projected> projected;
[[vk::binding(3,0)]] StructuredBuffer<uint2> inputKeys;
[[vk::binding(6,0)]] StructuredBuffer<uint> draw;
#else
[[vk::binding(2,0)]] RWStructuredBuffer<Projected> projected;
[[vk::binding(3,0)]] RWStructuredBuffer<uint2> inputKeys;
[[vk::binding(4,0)]] RWStructuredBuffer<uint2> outputKeys;
[[vk::binding(5,0)]] RWStructuredBuffer<uint> bins;
[[vk::binding(6,0)]] RWStructuredBuffer<uint> draw;
#endif
struct Params {uint count, groups, shift, width, height;};
[[vk::push_constant]] ConstantBuffer<Params> p;

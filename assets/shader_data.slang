struct GpuMaterial {
    float4 BaseColor;
    float4 ShadeColor;
    float4 Material;
    float4 Render;
    float4 ExtraTex;
    float4 Emission;
    float4 OutlineColor;
    float4 Matcap;
    float4 Rim;
    float4 Normal;
};
struct ShaderData {
    float4x4 projection;
    float4x4 view;
    float4x4 model[8];
    float4 materialColor[8];
    float4 characterParams;
    float4 characterStyle;
    float4 characterOutline;
    float4x4 lightViewProjection;
    float4 lightPositionIntensity[3];
    float4 lightColorEnabled[3];
    float4 lightDirectionRole[3];
    uint4 selectionAndPadding;
    // x: enabled, y: depth bias, z: PCF radius in texels, w: strength.
    float4 shadowParams;
    float4 colorGrade;
    float4 postProcess;
    float4 depthOfField;
    float4 bloom;
    // near plane, far plane, cropped sensor height in metres, reserved
    float4 atmosphere; // gradation, gobo mode, frequency, penumbra
    float4 cameraClip;
    float4x4 invViewProj;
    float4 eyeGround, environment;
    float4 expressionWeights[3];
    float4* morphAddress;
    uint2 reserved;
    float4 optics,lutMin,lutScale;
    float4x4 splatModel,splatInverse;
    float4 splatTuning, anime, occlusion;
    float4 irisUvBounds[2];
    float4 renderExtent, aaSettings;
    float4 probeSH[9],probeControl; // internal XY / logical ZW; samples / edge AA
};

float cutoutThreshold(float4 params,float alpha) {
    return (uint(round(params.w)) & 4u) ? max(.06,params.x*.52-min(fwidth(alpha),.22)) : params.x;
}

float3 evaluate_expression_morph(StructuredBuffer<ShaderData> frame, uint row,uint offset=0) {
    float3 delta=0;
    if(row!=0) {
        [unroll] for(uint c=0;c<12;++c)
            delta+=frame[0].morphAddress[(row-1)*24+c+offset].xyz*frame[0].expressionWeights[c/4][c%4];
    }
    return delta;
}

#include "probe_basis.slang"
float3 evaluateProbe(StructuredBuffer<ShaderData> frame,float3 n){
    float3 sum=0;
    [unroll]for(uint i=0;i<9;++i)sum+=basisSH(i,n)*frame[0].probeSH[i].rgb;
    return max(0.,sum);
}

#include "shader_data.slang"

[[vk::binding(0, 2)]]
StructuredBuffer<ShaderData> frameData;
[[vk::binding(1,2)]] StructuredBuffer<float4x4> jointPalette;
[[vk::binding(2,2)]] StructuredBuffer<GpuMaterial> materials;

struct VSInput {
    [[vk::location(9)]] float4 tangent:TANGENT;
    [[vk::location(0)]] float3 Pos : POSITION;
    [[vk::location(1)]] float3 Normal : NORMAL;
    [[vk::location(2)]] float2 UV : TEXCOORD0;
    [[vk::location(3)]] uint ObjectIndex : TEXCOORD1;
    [[vk::location(4)]] uint MaterialIndex : TEXCOORD2;
    [[vk::location(5)]] uint4 Joints : BLENDINDICES;
    [[vk::location(6)]] float4 Weights : BLENDWEIGHT;
    [[vk::location(7)]] uint morphRow : TEXCOORD10;
    [[vk::location(8)]] float4 OutlineNormalScale : TEXCOORD3;
};

struct VSOutput {
    [[vk::location(10)]] float4 tangent:TEXCOORD11;
    float4 Pos : SV_POSITION;
    [[vk::location(0)]] float3 Normal : NORMAL;
    [[vk::location(1)]] float2 UV : TEXCOORD0;
    [[vk::location(2)]] float3 ViewPos : TEXCOORD1;
    [[vk::location(3)]] float3 ViewVec : TEXCOORD2;
    [[vk::location(4)]] float3 SmoothNormal : TEXCOORD3;
    [[vk::location(5)]] nointerpolation uint InstanceIndex : TEXCOORD4;
    [[vk::location(6)]] float4 ShadowPos : TEXCOORD5;
    [[vk::location(9)]] float3 irisDisk:TEXCOORD9; // xy: iris coordinates, z: skinned forward facing
    [[vk::location(8)]] float3 WorldPosition : TEXCOORD7;
    [[vk::location(7)]] nointerpolation uint MaterialIndex : TEXCOORD6;
};

[[vk::binding(0, 0)]]
Sampler2D textures[];

[[vk::binding(0, 1)]]
Sampler2D shadowMap;

[[vk::binding(1,1)]] Sampler2D hairDepthImage;

float linearHair(float z) {
    float2 clip=frameData[0].cameraClip.xy;
    return clip.x*clip.y/(clip.y-z*(clip.y-clip.x));
}
float hairCoverage(VSOutput input,float3 L) {
    uint w,h;hairDepthImage.GetDimensions(w,h);
    float face=-input.ViewPos.z;
    float2 proj=float2(frameData[0].projection[0][0],frameData[0].projection[1][1]);
    float2 center=input.Pos.xy+.5*float2(w,h)*proj*L.xy*.013*frameData[0].anime.y/max(face,.25);
    float2 radius=max(frameData[0].renderExtent.y/frameData[0].renderExtent.w,abs(proj)*float2(w,h)*.0015/max(face,.25));
    float coverage=0;
    static const float2 taps[5]={float2(0,0),float2(.8,.5),float2(-.5,.8),float2(-.8,-.5),float2(.5,-.8)};
    for(int i=0;i<5;++i) {
        int2 p=int2(clamp(center+taps[i]*radius,0,float2(w-1,h-1)));
        float gap=face-linearHair(hairDepthImage.Load(int3(p,0)).r);
        coverage+=smoothstep(.004,.016,gap)*(1-smoothstep(.09,.14,gap));
    }
    return coverage*.2;
}

float sample_shadow_pcf(float4 shadowPos) {
    float3 shadowNdc = shadowPos.xyz / max(abs(shadowPos.w), 0.00001);
    float2 shadowUv = shadowNdc.xy * 0.5 + 0.5;
    if (frameData[0].shadowParams.x < 0.5 ||
        any(shadowUv < 0.0) || any(shadowUv > 1.0) ||
        shadowNdc.z < 0.0 || shadowNdc.z > 1.0) {
        return 1.0;
    }

    static const float2 poissonDisk[16] = {
        float2(-0.94201624, -0.39906216), float2( 0.94558609, -0.76890725),
        float2(-0.09418410, -0.92938870), float2( 0.34495938,  0.29387760),
        float2(-0.91588581,  0.45771432), float2(-0.81544232, -0.87912464),
        float2(-0.38277543,  0.27676845), float2( 0.97484398,  0.75648379),
        float2( 0.44323325, -0.97511554), float2( 0.53742981, -0.47373420),
        float2(-0.26496911, -0.41893023), float2( 0.79197514,  0.19090188),
        float2(-0.24188840,  0.99706507), float2(-0.81409955,  0.91437590),
        float2( 0.19984126,  0.78641367), float2( 0.14383161, -0.14100790)
    };

    float texel = 1.0 / 2048.0;
    float spread = texel * (1.2 + frameData[0].shadowParams.z * 1.15);
    float litSamples = 0.0;
    for (int i = 0; i < 16; ++i) {
        float sampledDepth = shadowMap.SampleLevel(
            shadowUv + poissonDisk[i] * spread,
            0.0
        ).r;
        litSamples += (shadowNdc.z - frameData[0].shadowParams.y <= sampledDepth)
            ? 1.0
            : 0.0;
    }
    return lerp(1.0, litSamples / 16.0, frameData[0].shadowParams.w);
}

[shader("vertex")]
VSOutput vertex_main(
    VSInput input
) {
    VSOutput output;
    uint instanceIndex = input.ObjectIndex;
    float3 localPosition = input.Pos;
    float3 localNormal = input.Normal;
    float3 tangent=input.tangent.xyz;
    float3 browForward=float3(0,0,-1);
    float3 localSmoothNormal = input.OutlineNormalScale.xyz;

    if (instanceIndex == 0 && frameData[0].characterParams.w > 0.5) {
        localPosition += evaluate_expression_morph(frameData,input.morphRow);
        float3 nd=evaluate_expression_morph(frameData,input.morphRow,12);
        localNormal+=nd;localSmoothNormal+=nd;

        float4x4 skin =
            jointPalette[input.Joints.x] * input.Weights.x +
            jointPalette[input.Joints.y] * input.Weights.y +
            jointPalette[input.Joints.z] * input.Weights.z +
            jointPalette[input.Joints.w] * input.Weights.w;
        if (dot(input.Weights, 1.0) > 0.0001) {
            localPosition = mul(skin, float4(localPosition, 1.0)).xyz;
            localNormal = mul((float3x3)skin, localNormal);
            tangent=mul((float3x3)skin,tangent);
            browForward=mul((float3x3)skin,browForward);
            localSmoothNormal = mul((float3x3)skin, localSmoothNormal);
        }
    }

    float4x4 model = frameData[0].model[instanceIndex];
    float4 worldPos = mul(model, float4(localPosition, 1.0));
    float4 viewPos = mul(frameData[0].view, worldPos);
    float3x3 viewModel = (float3x3)mul(frameData[0].view, model);

    output.Pos = mul(frameData[0].projection, viewPos);
    output.tangent=float4(mul(viewModel,tangent),input.tangent.w);
    output.Normal = mul(viewModel, localNormal);
    output.SmoothNormal = mul(viewModel, localSmoothNormal);
    output.UV = input.UV;
    float4 bounds=frameData[0].irisUvBounds[input.Pos.x<0?0:1];
    output.irisDisk=float3(2*(input.UV-bounds.xy)/max(bounds.zw-bounds.xy,.00001)-1,
        dot(normalize(mul(viewModel,browForward)),normalize(-viewPos.xyz)));
    output.InstanceIndex = instanceIndex;
    output.MaterialIndex = input.MaterialIndex;
    output.ShadowPos = mul(frameData[0].lightViewProjection, worldPos);
    output.WorldPosition = worldPos.xyz;
    output.ViewPos = viewPos.xyz;
    output.ViewVec = -viewPos.xyz;

    if(instanceIndex==4) {
        output.Pos=float4(input.Pos.xy,1,1);
        float4 far=mul(frameData[0].invViewProj,output.Pos);
        output.WorldPosition=far.xyz/far.w;
    }
    return output;
}

float key_cookie(float4 shadowPos, float4 settings) {
    int mode = int(settings.y);
    if (mode == 0) return 1;
    float2 p = shadowPos.xy / shadowPos.w * (5 / settings.z);
    p = float2(0.94*p.x-0.34*p.y, 0.34*p.x+0.94*p.y);
    float edge = 0.014 + settings.w * 0.15;
    float opening;
    if (mode == 3) {
        float canopy = sin(4*p.x+sin(3*p.y)) + cos(5*p.y+sin(2*p.x))
                     + 0.48*sin(9*p.x+6*p.y);
        opening = smoothstep(-edge*4, edge*4, canopy);
    } else {
        float2 bars = abs(frac(p*float2(1, mode==2 ? 3.0 : 0.85)+0.34)-0.5);
        float distance = mode==2 ? bars.y : min(bars.x,bars.y);
        opening = smoothstep(0.085-edge,0.085+edge,distance);
    }
    return lerp(0.13, 1.0, opening);
}

[[vk::binding(2,1)]] SamplerCube glossProbe;
float3 sample_environment(float3 direction,float lod) {
    direction=normalize(direction);
    float4 env=frameData[0].environment;
    float2 uv=float2((atan2(direction.z,direction.x)+env.y)/6.2831853+.5,
                     acos(clamp(direction.y,-1.,1.))/3.14159265);
    return textures[NonUniformResourceIndex(uint(env.x))].SampleLevel(float2(frac(uv.x),uv.y),lod).rgb;
}

struct CatcherVertex {float4 Pos:SV_POSITION;float3 WorldPosition:TEXCOORD0;};
[shader("vertex")]
CatcherVertex catcherVertex(uint id:SV_VertexID){
    CatcherVertex o;o.Pos=float4(float2((id<<1)&2,id&2)*2-1,1,1);
    float4 far=mul(frameData[0].invViewProj,o.Pos);o.WorldPosition=far.xyz/far.w;return o;
}
struct GroundSample {float4 color:SV_Target;float depth:SV_Depth;};
[shader("fragment")]
GroundSample catcher(CatcherVertex input){
    float3 eye=frameData[0].eyeGround.xyz;
    float3 ray=normalize(input.WorldPosition-eye);
    clip(-ray.y-.0001);
    float3 ground=eye+ray*((.16-eye.y)/ray.y);
    float visibility=sample_shadow_pcf(mul(frameData[0].lightViewProjection,float4(ground,1)));
    float4 clipPos=mul(frameData[0].projection,mul(frameData[0].view,float4(ground,1)));
    GroundSample result;result.depth=clipPos.z/clipPos.w;
    result.color=float4(0,0,0,(1-visibility)*.68);return result;
}
[shader("fragment")]
float4 fragment_main(
    VSOutput input
) : SV_TARGET {
    if(input.InstanceIndex==4) {
        float4 eye=frameData[0].eyeGround;
        float3 ray=normalize(input.WorldPosition-eye.xyz);
        float3 sky=sample_environment(ray,0)*frameData[0].environment.z;
        if(eye.w==2 && ray.y<-.0001) {
            float3 ground=eye.xyz-ray*((eye.y-.16)/ray.y);
            float4 shadow=mul(frameData[0].lightViewProjection,float4(ground,1));
            float visibility=sample_shadow_pcf(shadow);
            float2 feet=mul(frameData[0].model[0],float4(0,0,0,1)).xz;
            if(all(abs(ground.xz-feet)<3)) {
                // Penumbra grows away from the shoes, retaining contact at the sole.
                float width=.006+min(length(ground.xz-feet)*.035,.09);
                float2 spread=float2(width,width);
                [unroll] for(uint i=0;i<4;++i) {
                    float3 offset=float3((i&1)?spread.x:-spread.x,0,(i&2)?spread.y:-spread.y);
                    visibility+=sample_shadow_pcf(mul(frameData[0].lightViewProjection,float4(ground+offset,1)));
                }
                visibility*=.2;
            }
            sky*=lerp(1.,visibility,.64);
        }
        return float4(sky,1);
    }
    float3 N = normalize(input.Normal);
    float3 V = normalize(input.ViewVec);
    bool isCharacter = input.InstanceIndex == 0 && frameData[0].characterParams.w > 0.5;
    uint materialIndex = input.MaterialIndex;

    if (input.InstanceIndex == 3) {
        float radius = length(input.UV);
        if (radius > 1) discard;
        return float4(frameData[0].materialColor[3].rgb * (1 - 0.6*smoothstep(0.35,1.0,radius)), 1);
    }
    float cookie = key_cookie(input.ShadowPos, frameData[0].atmosphere);
    float keyVisibility = sample_shadow_pcf(input.ShadowPos);

    if (!isCharacter) {
        float3 diffuseLight = float3(0.08, 0.085, 0.105);
        if (input.InstanceIndex == 1) {
            float3 delta = input.WorldPosition - float3(0, 1.45, -2.8);
            diffuseLight += float3(0.22, 0.21, 0.24) * frameData[0].atmosphere.x * exp(-dot(delta, delta) * 0.14);
        }
        float3 specularLight = 0.0;
        for (uint lightIndex = 0; lightIndex < 3; ++lightIndex) {
            float3 toLight =
                frameData[0].lightPositionIntensity[lightIndex].xyz - input.ViewPos;
            float distanceSquared = max(dot(toLight, toLight), 0.01);
            float3 L = toLight * rsqrt(distanceSquared);
            float3 lightToSurface = -L;
            float directionFactor = smoothstep(
                -0.25,
                0.72,
                dot(lightToSurface, frameData[0].lightDirectionRole[lightIndex].xyz)
            );
            float attenuation = 1.0 / (1.0 + 0.048 * distanceSquared);
            float strength =
                frameData[0].lightPositionIntensity[lightIndex].w *
                frameData[0].lightColorEnabled[lightIndex].w *
                attenuation *
                lerp(0.35, 1.0, directionFactor);
            if (lightIndex == 0) {
                strength *= keyVisibility * cookie;
            }
            float3 lightColor = frameData[0].lightColorEnabled[lightIndex].rgb;
            float ndotl = max(dot(N, L), 0.0);
            diffuseLight += lightColor * ndotl * strength * 0.165;

            float3 H = normalize(L + V);
            float specular = pow(max(dot(N, H), 0.0), 32.0);
            specularLight += lightColor * specular * strength * 0.018;
        }

        float3 surfaceRgb = input.InstanceIndex == 0
            ? textures[0].Sample(input.UV).rgb
            : frameData[0].materialColor[input.InstanceIndex].rgb;
        if(input.InstanceIndex==2 && frameData[0].environment.x>=0) {
            float3x3 toWorld=transpose((float3x3)frameData[0].view);
            diffuseLight+=.32*frameData[0].probeControl.x*evaluateProbe(frameData,mul(toWorld,N))/3.14159265;
            specularLight+=.09*frameData[0].probeControl.x*glossProbe.SampleLevel(mul(toWorld,reflect(-V,N)),3.).rgb;
        }
        return float4(surfaceRgb * diffuseLight + specularLight * lerp(surfaceRgb, 1.0, 0.15), 1.0);
    }

    float4 materialParameters = materials[materialIndex].Material;
    float4 renderParameters = materials[materialIndex].Render;
    float4 extraTextures = materials[materialIndex].ExtraTex;

    uint blendMode = (uint)round(renderParameters.z);
    uint matFlags = (uint)round(renderParameters.w);
    bool isFaceOrEye = (matFlags & 1u) != 0u;
    bool isEyeHighlight = (matFlags & 2u) != 0u;
    bool isHair = (matFlags & 4u) != 0u;

    uint mainTexIdx = (uint)round(materialParameters.x);
    float4 mainSample = mainTexIdx > 0u
        ? textures[NonUniformResourceIndex(mainTexIdx - 1u)].Sample(input.UV)
        : float4(1.0, 1.0, 1.0, 1.0);

    float4 baseAlbedo = materials[materialIndex].BaseColor * mainSample;
    // Preserve fractional coverage on the hair atlas after mip filtering.
    float cutoff = cutoutThreshold(renderParameters,baseAlbedo.a);
    if (blendMode == 1u) {
        if (frameData[0].aaSettings.x > 1) {
            baseAlbedo.a = saturate((baseAlbedo.a-cutoff)/max(fwidth(baseAlbedo.a),.0001)+.5);
            clip(baseAlbedo.a-.01);
        } else clip(baseAlbedo.a-cutoff);
    }
    if (blendMode >= 2u && baseAlbedo.a < 0.004) {
        discard;
    }

    uint shadeTexIdx = (uint)round(extraTextures.x);
    float3 shadeTexRgb = shadeTexIdx > 0u
        ? textures[NonUniformResourceIndex(shadeTexIdx - 1u)].Sample(input.UV).rgb
        : mainSample.rgb;
    float3 shadeAlbedo = materials[materialIndex].ShadeColor.rgb * shadeTexRgb;

    // Soften facial normals toward a clean spherical proxy and suppress shadow-map
    // self-occlusion on the face/hair so bangs never cast jagged blocks over eyes.
    float3 smoothN = dot(input.SmoothNormal, input.SmoothNormal) > 1.0e-6
        ? normalize(input.SmoothNormal)
        : N;
    float3 toonN = smoothN;
    if (isFaceOrEye) {
        float3 faceProxy = normalize(float3(
            smoothN.x * 0.42,
            smoothN.y * 0.30 + 0.10,
            max(smoothN.z, 0.58)
        ));
        toonN = normalize(lerp(smoothN, faceProxy, 0.26));
    }
    float4 nm=materials[materialIndex].Normal;
    if(nm.x>0){
        float3 dp1=ddx(input.ViewPos),dp2=ddy(input.ViewPos);
        float2 du=ddx(input.UV),dv=ddy(input.UV);
        float3 p=cross(dp2,N),q=cross(N,dp1);
        float3 T=p*du.x+q*dv.x,B=p*du.y+q*dv.y;
        float inv=rsqrt(max(max(dot(T,T),dot(B,B)),1e-12));
        if(abs(input.tangent.w)>.5){
            T=normalize(input.tangent.xyz-N*dot(N,input.tangent.xyz));
            B=cross(N,T)*input.tangent.w;inv=1;
        }
        float3 ts=textures[NonUniformResourceIndex(uint(nm.x)-1)].Sample(input.UV).xyz*2-1;
        float3 perturb=(T*ts.x+B*ts.y)*inv*nm.y;
        N=normalize(N*ts.z+perturb);
        toonN=normalize(toonN*ts.z+perturb);
    }
    if (dot(toonN, V) < 0.0 && blendMode > 0u) {
        toonN = -toonN;
    }

    float charKeyVis = (isFaceOrEye || isHair)
        ? 1.0
        : lerp(1.0, keyVisibility, 0.22);

    float3 shadeIrradiance = float3(0.052, 0.055, 0.069);
    float3 litIrradiance = 0.0;
    float3 rimIrradiance = 0.0;

    float shift = clamp(materialParameters.z, -1.0, 1.0);
    float threshold = clamp(0.47 + shift * 0.26, 0.18, 0.80);
    float softness = max(
        frameData[0].characterStyle.x + (1.0 - materialParameters.w) * 0.055,
        0.015
    );

    float viewFacing = saturate(abs(dot(smoothN, V)));
    float fresnel = pow(1.0 - viewFacing, isHair ? 2.5 : 3.6);

    float3 animeLight=0;
    for (uint lightIndex = 0; lightIndex < 3; ++lightIndex) {
        float3 toLight =
            frameData[0].lightPositionIntensity[lightIndex].xyz - input.ViewPos;
        float distanceSquared = max(dot(toLight, toLight), 0.01);
        float3 L = toLight * rsqrt(distanceSquared);
        float3 lightToSurface = -L;
        float directionFactor = smoothstep(
            -0.25,
            0.72,
            dot(lightToSurface, frameData[0].lightDirectionRole[lightIndex].xyz)
        );
        float attenuation = 1.0 / (1.0 + 0.052 * distanceSquared);
        float strength =
            frameData[0].lightPositionIntensity[lightIndex].w *
            frameData[0].lightColorEnabled[lightIndex].w *
            attenuation *
            lerp(0.32, 1.0, directionFactor);

        float3 lightColor = frameData[0].lightColorEnabled[lightIndex].rgb;
        float rawNdotL = dot(toonN, L);
        float halfLambert = rawNdotL * 0.5 + 0.5;
        float cel = smoothstep(
            threshold - softness,
            threshold + softness,
            halfLambert
        );
        if (lightIndex == 0) {
            strength *= cookie;
            cel *= charKeyVis;
        }

        if((matFlags&16u)!=0 && lightIndex!=1) {
            float transition=1-smoothstep(softness,softness+.14,abs(halfLambert-threshold));
            float back=smoothstep(-.12,.8,dot(-L,V))*pow(1-viewFacing,2.);
            animeLight+=frameData[0].anime.z*strength*float3(.115,.032,.019)*
                (transition*.32+back*.95)*baseAlbedo.rgb;
        }
        if((matFlags&32u)!=0 && lightIndex!=1) {
            float3 H=normalize(L+V);
            float2 spot=input.irisDisk.xy-float2(H.x,-H.y)*.57;
            float glint=1-smoothstep(.065,.135,length(spot));
            animeLight+=frameData[0].anime.w*min(strength,5.)*(lightIndex==0?.68:.19)*lightColor*glint;
        }
        float wrap = saturate((rawNdotL + 0.32) / 1.32);
        shadeIrradiance += lightColor * strength * wrap * (lightIndex == 1 ? 0.075 : 0.026);
        if (lightIndex == 2) cel *= 0.30;
        if (isFaceOrEye) cel *= lerp(0.35, 1.0, smoothstep(-0.18, 0.65, rawNdotL));
        litIrradiance += lightColor * (strength * 0.21 * cel);

        float backAlign = saturate(dot(-L, V) * 0.65 + 0.35) *
            saturate(rawNdotL * 0.45 + 0.60);
        float rimRoleBoost = lightIndex == 2u ? 1.35 : 0.18;
        rimIrradiance += lightColor * (strength * 0.21 * fresnel * backAlign * rimRoleBoost);
    }

    float3 totalLight = shadeIrradiance + litIrradiance;
    if (isEyeHighlight) {
        float3 highlightRgb = baseAlbedo.rgb * max(totalLight, float3(1.08, 1.08, 1.10));
        return float4(highlightRgb, baseAlbedo.a);
    }

    float litRatio = saturate(
        dot(litIrradiance, float3(0.299, 0.587, 0.114)) /
        max(dot(totalLight, float3(0.299, 0.587, 0.114)), 0.001) * 1.55
    );
    float shadowStrength = saturate(frameData[0].characterParams.z);
    float3 effectiveShade = lerp(baseAlbedo.rgb, shadeAlbedo, shadowStrength);
    float3 shadedAlbedo = lerp(effectiveShade, baseAlbedo.rgb, litRatio);

    // Preserve a gentle light-vs-shadow tonal step even when _ShadeColor is pale.
    float tonalStep = lerp(1.0, lerp(0.74, 1.0, litRatio), shadowStrength * 0.65);
    float3 color = shadedAlbedo * totalLight * tonalStep;

    // Clamped MatCap (_SphereAdd) hair sheen + rim contour without cylinder-edge wrap artifacts.
    uint sphereTexIdx = (uint)round(extraTextures.y);
    if (sphereTexIdx > 0u && (isHair || materials[materialIndex].Normal.w>0)) {
        float2 matcapUv = clamp(
            float2(N.x * 0.46 + 0.5, 0.5 - N.y * 0.46),
            float2(0.06, 0.06),
            float2(0.94, 0.94)
        );
        float3 sphereRgb = textures[NonUniformResourceIndex(sphereTexIdx - 1u)]
            .Sample(matcapUv).rgb;
        color += sphereRgb * materials[materialIndex].Matcap.rgb * totalLight * 0.08;
    }

    float4 rimParams=materials[materialIndex].Rim;
    color+=rimParams.rgb*pow(saturate(1-dot(N,V)+nm.z),max(.001,rimParams.w))*lerp(1.,totalLight,materials[materialIndex].Matcap.w);
    color += rimIrradiance * lerp(float3(1.0, 1.0, 1.0), baseAlbedo.rgb, 0.45) *
        (isFaceOrEye ? 0.18 : (isHair ? 1.0 : 0.75));

    uint emissionTexIdx = (uint)round(extraTextures.z);
    float3 emissionRgb = materials[materialIndex].Emission.rgb;
    if (emissionTexIdx > 0u) {
        emissionRgb *= textures[NonUniformResourceIndex(emissionTexIdx - 1u)]
            .Sample(input.UV).rgb;
    }
    color += emissionRgb;

    if(frameData[0].probeControl.x>0){
        float3x3 toWorld=transpose((float3x3)frameData[0].view);
        float3 nw=mul(toWorld,N);
        float3 irradiance=evaluateProbe(frameData,nw);
        float3 reflection=glossProbe.SampleLevel(mul(toWorld,reflect(-V,N)),isHair?1.5:(isFaceOrEye?.65:3.)).rgb;
        float rim=pow(1.-saturate(dot(N,V)),3.);
        float shadowTint=1.+frameData[0].probeControl.y*(1.-litRatio);
        color+=frameData[0].probeControl.x*(.38*shadowTint*baseAlbedo.rgb*irradiance/3.14159265+reflection*(.018+.13*rim));
    }
    if((matFlags&8u)!=0 && frameData[0].anime.x>0) {
        float3 L=normalize(frameData[0].lightPositionIntensity[0].xyz-input.ViewPos);
        float weight=hairCoverage(input,L)*frameData[0].anime.x*frameData[0].lightColorEnabled[0].w*
            saturate(frameData[0].lightPositionIntensity[0].w);
        float3 tint=lerp(float3(.88,.69,.70),saturate(materials[materialIndex].ShadeColor.rgb),.22);
        color*=lerp(1.,tint,weight);
    }
    return float4(color+animeLight, baseAlbedo.a);
}

[shader("fragment")]
void hairDepth(VSOutput i) {
    if(i.InstanceIndex!=0) discard;
    uint m=i.MaterialIndex;
    uint tex=(uint)round(materials[m].Material.x);
    float a=materials[m].BaseColor.a*(tex?textures[NonUniformResourceIndex(tex-1)].Sample(i.UV).a:1.);
    float4 params=materials[m].Render;
    if(params.z>.5) clip(a-(params.z<1.5?cutoutThreshold(params,a):.004));
}

struct BrowLayer {float4 color:SV_Target;float depth:SV_Depth;};
[shader("fragment")]
BrowLayer browOverlay(VSOutput i) {
    if(i.InstanceIndex!=0) discard;
    float hair=hairDepthImage.Load(int3(i.Pos.xy,0)).r;
    float gap=-i.ViewPos.z-linearHair(hair);
    float facing=smoothstep(.55,.9,i.irisDisk.z)*
                 smoothstep(.15,.65,dot(normalize(i.Normal),normalize(i.ViewVec)));
    uint tex=(uint)round(materials[i.MaterialIndex].Material.x);
    float4 base=materials[i.MaterialIndex].BaseColor;
    if(tex) base*=textures[NonUniformResourceIndex(tex-1)].Sample(i.UV);
    float alpha=base.a*frameData[0].occlusion.z*facing*smoothstep(.002,.01,gap)*(1-smoothstep(.035,.065,gap));
    clip(alpha-.003);
    BrowLayer result;result.color=float4(base.rgb,alpha);result.depth=max(0.,hair-.000001);return result;
}

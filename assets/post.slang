#include "shader_data.slang"

struct PostVSOutput {
    float4 position : SV_POSITION;
    [[vk::location(0)]] float2 uv : TEXCOORD0;
};

[[vk::binding(0, 0)]]
Sampler2D hdrColor;

[[vk::binding(1, 0)]]
Sampler2D depthTexture;

[shader("vertex")]
PostVSOutput post_vertex(uint vertexId : SV_VertexID) {
    PostVSOutput output;
    float2 uv = float2((vertexId << 1) & 2, vertexId & 2);
    output.position = float4(uv * 2.0 - 1.0, 0.0, 1.0);
    output.uv = uv;
    return output;
}

[[vk::binding(4,0)]] Texture2DMS<float4> multisampledColor;
[shader("fragment")]
float4 msaa_resolve(PostVSOutput input,uniform ShaderData* data):SV_Target {
    float3 weighted=0;
    float weights=0;
    for(uint i=0;i<uint(data->aaSettings.x);++i){
        float3 rgb=multisampledColor.Load(int2(input.position.xy),i).rgb;
        float weight=rcp(1+max(0.,max(rgb.r,max(rgb.g,rgb.b))));
        weighted+=rgb*weight;
        weights+=weight;
    }
    return float4(weighted/weights,1);
}

float3 apply_white_balance(float3 color, float kelvin, float tint) {
    // A deliberately small, stable photographic control. A later color pipeline can
    // replace this approximation without changing the UI or ShotState contract.
    float temperature = clamp((kelvin - 6500.0) / 4500.0, -1.0, 1.0);
    float greenMagenta = clamp(tint, -1.0, 1.0);
    float3 balance = float3(
        1.0 + temperature * 0.12 + greenMagenta * 0.03,
        1.0 - greenMagenta * 0.08,
        1.0 - temperature * 0.12 + greenMagenta * 0.03
    );
    return max(color * balance, 0.0);
}

float3 aces_fitted(float3 color) {
    const float a = 2.51;
    const float b = 0.03;
    const float c = 2.43;
    const float d = 0.59;
    const float e = 0.14;
    return saturate((color * (a * color + b)) / (color * (c * color + d) + e));
}

float linear_depth(float deviceDepth, float nearPlane, float farPlane) {
    return (nearPlane * farPlane) /
        max(farPlane - deviceDepth * (farPlane - nearPlane), 0.00001);
}

// Sensor and lens distances are in metres. Store the radius in normalized
// picture heights so a portrait crop and a 4K export keep the same blur.
float coc_radius(float z, uniform ShaderData* data) {
    float f = data->depthOfField.w * 0.001;
    float focus = max(data->depthOfField.y, f + 0.001);
    return min(data->optics.x==2 ? .034 : .018, 0.5 * f*f * abs(z-focus) /
        (data->depthOfField.z * z * (focus-f) * data->cameraClip.z));
}

float depth_at(float2 uv, uniform ShaderData* data) {
    return linear_depth(depthTexture.SampleLevel(uv, 0).r, data->cameraClip.x, data->cameraClip.y);
}

// Area samples are fixed in sensor coordinates, so freeze and export use the same aperture.
static const float2 circleAperture[32]={
    float2(0.125000,0.000000),float2(-0.159645,0.146248),float2(0.024436,-0.278438),float2(0.201222,0.262459),
    float2(-0.369268,-0.065318),float2(0.349802,-0.222516),float2(-0.117002,0.435242),float2(-0.223136,-0.429634),
    float2(0.484115,0.176798),float2(-0.503641,0.207896),float2(0.242788,-0.518824),float2(0.179414,0.572001),
    float2(-0.540757,-0.313380),float2(0.634370,-0.139464),float2(-0.387146,0.550675),float2(-0.089440,-0.690200),
    float2(0.549072,0.462758),float2(-0.738878,0.030555),float2(0.538955,-0.536332),float2(-0.036058,0.779792),
    float2(-0.512818,-0.614527),float2(0.812360,0.109302),float2(-0.688311,0.478909),float2(0.188086,-0.836061),
    float2(0.435033,0.759191),float2(-0.850448,-0.271316),float2(0.826102,-0.381680),float2(-0.357888,0.855156),
    float2(-0.319407,-0.888034),float2(0.849909,0.446688),float2(-0.944035,0.248844),float2(0.536596,-0.834530)
};
static const float2 hexAperture[32]={
    float2(0.108253,0.000000),float2(-0.144972,0.132807),float2(0.023347,-0.266029),float2(0.175758,0.229245),
    float2(-0.324760,-0.057445),float2(0.341647,-0.217328),float2(-0.104878,0.390142),float2(-0.193433,-0.372444),
    float2(0.446339,0.163002),float2(-0.471865,0.194779),float2(0.211039,-0.450978),float2(0.159203,0.507563),
    float2(-0.540251,-0.313086),float2(0.562500,-0.123664),float2(-0.336615,0.478801),float2(-0.083910,-0.647525),
    float2(0.505629,0.426145),float2(-0.640434,0.026484),float2(0.483531,-0.481178),float2(-0.035158,0.760326),
    float2(-0.450750,-0.540150),float2(0.709864,0.095511),float2(-0.658636,0.458262),float2(0.170625,-0.758446),
    float2(0.376752,0.657482),float2(-0.773082,-0.246634),float2(0.788095,-0.364120),float2(-0.312466,0.746622),
    float2(-0.281072,-0.781452),float2(0.831508,0.437018),float2(-0.845484,0.222867),float2(0.465238,-0.723552)
};
static const float2 heartAperture[96]={
    float2(0.000000,-0.266667),float2(-0.525000,0.466667),float2(-0.787500,-0.022222),float2(0.262500,0.711111),
    float2(-0.262500,-0.511111),float2(0.787500,0.222222),float2(-0.393750,-0.185185),float2(0.656250,0.548148),
    float2(0.393750,0.059259),float2(0.590625,-0.103704),float2(-0.721875,0.629630),float2(-0.196875,0.140741),
    float2(0.853125,0.874074),float2(0.196875,0.385185),float2(-0.590625,-0.239506),float2(0.459375,0.493827),
    float2(-0.065625,-0.728395),float2(0.032812,-0.483951),float2(-0.492188,0.249383),float2(0.557813,0.982716),
    float2(0.295313,-0.158025),float2(-0.229688,0.575309),float2(-0.360938,-0.402469),float2(0.689063,0.330864),
    float2(-0.098437,-0.076543),float2(0.951562,0.656790),float2(0.098437,0.167901),float2(-0.426563,0.901235),
    float2(-0.689063,0.412346),float2(-0.820312,0.520988),float2(-0.295312,0.032099),float2(0.754687,0.765432),
    float2(0.492188,0.276543),float2(0.541406,0.113580),float2(-0.771094,0.846914),float2(0.278906,-0.375309),
    float2(-0.246094,0.358025),float2(0.147656,-0.049383),float2(-0.377344,0.683951),float2(-0.639844,0.195062),
    float2(0.410156,0.928395),float2(-0.114844,-0.293827),float2(0.935156,0.439506),float2(-0.442969,-0.257613),
    float2(0.607031,0.475720),float2(0.344531,-0.013169),float2(-0.180469,0.720165),float2(-0.836719,0.231276),
    float2(-0.574219,0.557202),float2(-0.049219,0.068313),float2(0.049219,0.312757),float2(-0.738281,-0.094650),
    float2(0.311719,0.638683),float2(-0.213281,-0.583539),float2(0.836719,0.149794),float2(-0.869531,0.883128),
    float2(0.180469,-0.339095),float2(-0.344531,0.394239),float2(0.442969,-0.230453),float2(-0.082031,0.502881),
    float2(-0.410156,-0.474897),float2(0.639844,0.258436),float2(-0.672656,0.991770),float2(-0.147656,-0.148971),
    float2(0.902344,0.584362),float2(0.246094,0.095473),float2(-0.278906,0.828807),float2(-0.541406,0.339918),
    float2(-0.016406,-0.800823),float2(0.008203,-0.556379),float2(-0.516797,0.176955),float2(0.533203,0.910288),
    float2(0.270703,0.421399),float2(0.139453,0.530041),float2(0.664453,0.041152),float2(-0.648047,0.774486),
    float2(0.401953,-0.447737),float2(-0.123047,0.285597),float2(0.073828,-0.121811),float2(-0.451172,0.611523),
    float2(-0.713672,0.122634),float2(0.336328,0.855967),float2(-0.188672,-0.366255),float2(0.861328,0.367078),
    float2(-0.319922,-0.040329),float2(0.730078,0.693004),float2(0.467578,0.204115),float2(0.566016,-0.248560),
    float2(-0.746484,0.484774),float2(-0.221484,-0.004115),float2(0.828516,0.729218),float2(0.172266,0.240329),
    float2(-0.615234,-0.167078),float2(0.434766,0.566255),float2(-0.090234,-0.655967),float2(0.106641,-0.411523)
};

float3 sample_depth_of_field(float2 uv, float2 texel, uniform ShaderData* data) {
    float3 center = hdrColor.SampleLevel(uv, 0).rgb;
    if (data->depthOfField.x < 0.5) return center;
    float z = depth_at(uv, data);
    float radius = coc_radius(z, data);
    float logicalTexel=1./data->renderExtent.w;
    if (radius < 0.65 * logicalTexel) return center;
    float3 sum = center;
    float total = 1;
    int samples=data->optics.x==2 ? 96 : 32;
    for (int i=0;i<samples;++i) {
        float2 aperture=data->optics.x==2 ? heartAperture[i] :
            (data->optics.x==1 ? hexAperture[i] : circleAperture[i]);
        float r=radius*length(aperture);
        float2 location=uv+radius*aperture/float2(data->postProcess.z,1);
        // Match color and depth on the same texel to avoid cross-edge interpolation.
        location = (floor(location / texel) + 0.5) * texel;
        float neighbor = depth_at(location, data);
        float neighborRadius = coc_radius(neighbor, data);
        float foreground = smoothstep(0.002*z, 0.025*z, z-neighbor);
        float sharp = 1 - smoothstep(0.65*logicalTexel, 2.5*logicalTexel, neighborRadius);
        float weight = (1 - foreground*sharp) *
            smoothstep(r*0.45, r + 0.000001, neighborRadius + 0.4*logicalTexel);
        weight*=1-smoothstep(.005*z,.035*z,neighbor-z)*(1-smoothstep(.001,.005,radius));
        sum += weight * hdrColor.SampleLevel(location, 0).rgb;
        total += weight;
    }
    return sum / total;
}

[[vk::binding(2,0)]] Sampler2D bloomTexture;
[[vk::binding(3,0)]] Sampler3D filmLut;

float3 filter_down(float2 uv,bool prefilter,float threshold,float scale) {
    uint w,h; hdrColor.GetDimensions(w,h);
    float2 px=1./float2(w,h);
    float3 sum=0; float total=0;
    static const float2 offsets[13]={float2(-2,-2),float2(0,-2),float2(2,-2),
        float2(-2,0),float2(0,0),float2(2,0),float2(-2,2),float2(0,2),float2(2,2),
        float2(-1,-1),float2(1,-1),float2(-1,1),float2(1,1)};
    static const float filterWeights[13]={1,2,1,2,4,2,1,2,1,4,4,4,4};
    [unroll] for(int i=0;i<13;i++) {
        float3 c=hdrColor.SampleLevel(uv+px*scale*offsets[i],0).rgb;
        float luma=dot(c,float3(.2126,.7152,.0722));
        float weight=filterWeights[i]/(prefilter ? 1.+.12*luma : 1.);
        if(prefilter) {
            float knee=max(.001,threshold*.4);
            float soft=clamp(luma-threshold+knee,0.,2*knee);
            c*=max(luma-threshold,soft*soft/(4*knee))/max(luma,.0001);
        }
        sum+=c*weight;total+=weight;
    }
    return sum/total;
}
[shader("fragment")]
float4 prefilter(PostVSOutput input,uniform ShaderData* data):SV_TARGET {
    return float4(filter_down(input.uv,true,data->bloom.y,data->renderExtent.y/data->renderExtent.w),1);
}
[shader("fragment")]
float4 downsample(PostVSOutput input,uniform ShaderData* data):SV_TARGET {
    return float4(filter_down(input.uv,false,0,data->renderExtent.y/data->renderExtent.w),1);
}
[shader("fragment")]
float4 upsample(PostVSOutput input,uniform ShaderData* data):SV_TARGET {
    uint w,h; hdrColor.GetDimensions(w,h); float2 px=(data->renderExtent.y/data->renderExtent.w)/float2(w,h);
    // Four bilinear taps exactly reconstruct a normalized separable 3x3 tent at the tap center.
    float3 sum=.25*(hdrColor.SampleLevel(input.uv+px*float2(-.5,-.5),0).rgb+
                    hdrColor.SampleLevel(input.uv+px*float2( .5,-.5),0).rgb+
                    hdrColor.SampleLevel(input.uv+px*float2(-.5, .5),0).rgb+
                    hdrColor.SampleLevel(input.uv+px*float2( .5, .5),0).rgb);
    return float4(lerp(depthTexture.SampleLevel(input.uv,0).rgb,sum,.55),1);
}
[shader("fragment")]
float4 post_fragment(
    PostVSOutput input,
    uniform ShaderData* data
) : SV_TARGET {
    uint textureWidth = 1;
    uint textureHeight = 1;
    hdrColor.GetDimensions(textureWidth, textureHeight);
    float2 texelSize = 1.0 / float2(textureWidth, textureHeight);
    float3 color = sample_depth_of_field(
        input.uv,
        texelSize,
        data
    );
    if(data->bloom.x>.5) color+=data->bloom.z*bloomTexture.SampleLevel(input.uv,0).rgb;
    float3 baseline=aces_fitted(color);
    float2 edgeUv=input.uv-.5;
    float2 fringe=edgeUv*dot(edgeUv,edgeUv)*data->optics.z*.005;
    if(data->optics.z>0) {
        float3 center=hdrColor.SampleLevel(input.uv,0).rgb;
        color.r+=hdrColor.SampleLevel(input.uv+fringe,0).r-center.r;
        color.b+=hdrColor.SampleLevel(input.uv-fringe,0).b-center.b;
    }

    color *= exp2(data->colorGrade.x);
    color = apply_white_balance(
        color,
        data->colorGrade.y,
        data->colorGrade.z
    );
    color = aces_fitted(color);

    float luminance = dot(color, float3(0.2126, 0.7152, 0.0722));
    color = lerp(luminance.xxx, color, data->postProcess.x);
    color = (color - 0.5) * data->colorGrade.w + 0.5;

    float2 centered = input.uv * 2.0 - 1.0;
    centered.x *= data->postProcess.z;
    float edge = saturate(dot(centered, centered) * 0.34);
    float vignette = 1.0 - edge * edge * data->postProcess.y;
    color *= vignette;

    if(data->optics.w>0) {
        float n=data->lutMin.w;
        float3 uvw=(saturate((color-data->lutMin.xyz)*data->lutScale.xyz)*(n-1)+.5)/n;
        color=lerp(color,filmLut.SampleLevel(uvw,0).rgb,data->optics.w);
    }
    float noise=frac(52.9829189*frac(dot(input.position.xy,float2(.06711056,.00583715))))-.5;
    color+=noise*data->optics.y*.14*sqrt(max(.01,color));
    if(input.uv.x<data->postProcess.w) color=baseline;
    if(data->cameraClip.w>.5) {
        float l=dot(color,float3(.2126,.7152,.0722));
        if(length(float2(ddx(l),ddy(l)))>.045 && coc_radius(depth_at(input.uv,data),data)*textureHeight<.85) color=lerp(color,float3(.08,1,.65),.85);
    }
    return float4(max(color,0.),1.);

}

// FXAA on the graded image. Trace both ends of the strongest edge and offset
// across it only when the nearer endpoint is on the opposite side of the mean.
float luma_at(float2 uv) {
    return sqrt(max(0, dot(hdrColor.SampleLevel(uv, 0).rgb, float3(0.299,0.587,0.114))));
}

[shader("fragment")]
float4 aa_fragment(PostVSOutput input,uniform ShaderData* data) : SV_TARGET {
    if(data->aaSettings.y<.5) return hdrColor.SampleLevel(input.uv,0);
    uint w,h;
    hdrColor.GetDimensions(w,h);
    float2 px = 1.0 / float2(w,h), uv = input.uv;
    float2 dx = float2(px.x,0), dy = float2(0,px.y);
    float m = luma_at(uv), n = luma_at(uv-dy), s = luma_at(uv+dy);
    float e = luma_at(uv+dx), west = luma_at(uv-dx);
    float high = max(m,max(max(n,s),max(e,west)));
    float range = high - min(m,min(min(n,s),min(e,west)));
    if (range < max(0.035,high*0.115)) return hdrColor.SampleLevel(uv,0);
    float nw=luma_at(uv-dx-dy), ne=luma_at(uv+dx-dy);
    float sw=luma_at(uv-dx+dy), se=luma_at(uv+dx+dy);
    bool horiz = 2*abs(n+s-2*m)+abs(nw+sw-2*west)+abs(ne+se-2*e) >=
                 2*abs(west+e-2*m)+abs(nw+ne-2*n)+abs(sw+se-2*s);
    float a = horiz?n:west, b = horiz?s:e;
    bool neg = abs(a-m)>abs(b-m);
    float other = neg?a:b, mid = 0.5*(m+other);
    float2 normal = (horiz?dy:dx)*(neg?-1:1), tangent = horiz?dx:dy;
    float2 edge = uv + normal*0.5;
    float d0=1,d1=1,v0=0,v1=0;
    bool done0=false,done1=false;
    // Quality preset 39 search distances. Preserve isolated glints and dark lashes.
    if (m > max(max(n,s),max(e,west))+.12 || m < min(min(n,s),min(e,west))-.12)
        return hdrColor.SampleLevel(uv,0);
    static const float strides[12]={1,1,1,1,1.5,2,2,2,2,4,8,0};
    for (int i=0;i<12;++i) {
        if (!done0) { v0=luma_at(edge-tangent*d0)-mid; done0=abs(v0)>=0.25*abs(other-m); }
        if (!done1) { v1=luma_at(edge+tangent*d1)-mid; done1=abs(v1)>=0.25*abs(other-m); }
        if (done0 && done1) break;
        float stepSize = strides[i];
        if (!done0) d0+=stepSize;
        if (!done1) d1+=stepSize;
    }
    float edgeOffset = ((d0<d1?v0:v1)*(m-mid)<0) ? 0.5-min(d0,d1)/(d0+d1) : 0;
    float sub = saturate(abs((2*(n+s+west+e)+nw+ne+sw+se)/12-m)/range);
    sub = smoothstep(0,1,sub);
    return hdrColor.SampleLevel(uv + normal * max(edgeOffset,0.30*sub*sub), 0);
}

[shader("fragment")]
float mergeDepth(PostVSOutput input):SV_Depth {
    int3 pixel=int3(input.position.xy,0);
    float hard=depthTexture.Load(pixel).r;
    if(hard<.99999) return hard;
    float2 sums=hdrColor.Load(pixel).rg;
    return sums.y>=.30 ? saturate(sums.x/sums.y) : hard;
}

float3 aoPoint(float2 uv,float4 lens) {
    float z=linear_depth(depthTexture.SampleLevel(uv,0).r,lens.z,lens.w);
    return float3((uv*2-1)*lens.xy*z,-z);
}
// Integrate the cosine lobe between the two visible horizons of a view-aligned slice.
float horizonCosine(float2 uv,float2 ray,float3 center,float3 view,float4 lens,float radius,float base) {
    float horizon=base;
    for(int j=1;j<=3;++j) {
        float3 delta=aoPoint(uv+ray*(j*j/9.),lens)-center;
        float dist=length(delta);
        float elevation=dot(delta,view)/max(dist,.0001);
        horizon=max(horizon,lerp(base,elevation,saturate(1-dist/radius)));
    }
    return clamp(horizon,-1.,1.);
}
float cosineArc(float h,float n) {
    return .25*(cos(n)-cos(2*h-n)+2*h*sin(n));
}
float sliceOcclusion(float2 uv,float2 ray,float3 c,float3 normal,float4 lens,float radius) {
    float3 view=normalize(-c);
    float3 tangent=float3(ray*lens.xy,0);
    tangent=normalize(tangent-view*dot(tangent,view));
    float n=atan2(dot(normal,tangent),dot(normal,view));
    float upper=clamp(n+1.570796,0.,3.141593),lower=clamp(n-1.570796,-3.141593,0.);
    float h1=acos(horizonCosine(uv,ray,c,view,lens,radius,cos(upper)));
    float h2=-acos(horizonCosine(uv,-ray,c,view,lens,radius,cos(lower)));
    float open=cosineArc(upper,n)+cosineArc(lower,n);
    return saturate((open-cosineArc(h1,n)-cosineArc(h2,n))/max(.02,open));
}
[shader("fragment")]
float gtao(PostVSOutput i,uniform ShaderData* data):SV_Target {
    if(data->occlusion.x<=0 || depthTexture.SampleLevel(i.uv,0).r>=.9999) return 1;
    uint w,h;depthTexture.GetDimensions(w,h);
    float2 texel=1./float2(w,h);
    float radius=data->occlusion.y;
    float tangent=.5*data->cameraClip.z/(data->depthOfField.w*.001);
    float4 lens=float4(tangent*data->postProcess.z,-tangent,data->cameraClip.xy);
    float2 uv=i.uv;
    float3 c=aoPoint(uv,lens);
    float3 right=aoPoint(uv+float2(texel.x,0),lens)-c,left=c-aoPoint(uv-float2(texel.x,0),lens);
    float3 down=aoPoint(uv+float2(0,texel.y),lens)-c,up=c-aoPoint(uv-float2(0,texel.y),lens);
    float3 normal=normalize(cross(abs(down.z)<abs(up.z)?down:up,abs(right.z)<abs(left.z)?right:left)+1e-8);
    if(dot(normal,-c)<0) normal=-normal;
    float scale=data->renderExtent.y/data->renderExtent.w;
    float pixels=clamp(.5*h*radius/(abs(lens.y)*max(-c.z,.1)),2.*scale,96.*scale);
    float angle=frac(dot(floor(i.position.xy),float2(.618034,.414214)))*1.570796;
    float2 axis=float2(cos(angle),sin(angle)),perp=float2(-axis.y,axis.x);
    float2 step=texel*pixels;
    float blocked=.5*(sliceOcclusion(uv,axis*step,c,normal,lens,radius)+
                      sliceOcclusion(uv,perp*step,c,normal,lens,radius));
    return 1.-blocked;
}

[shader("fragment")]
float aoBlur(PostVSOutput i,uniform ShaderData* data):SV_Target {
    uint w,h;hdrColor.GetDimensions(w,h);int2 size=int2(w,h),p=int2(i.uv*size);
    if(data->occlusion.x<=0) return 1;
    float center=depth_at(i.uv,data),sum=0,weights=0;
    for(int y=-1;y<=1;++y) for(int x=-1;x<=1;++x) {
        int2 q=clamp(p+int2(x,y),0,size-1);
        float diff=abs(depth_at((q+.5)/size,data)-center);
        float weight=exp2(-diff/max(.002,.09*data->occlusion.y))*((x==0?2:1)*(y==0?2:1));
        sum+=hdrColor.Load(int3(q,0)).r*weight;weights+=weight;
    }
    return sum/max(weights,.00001);
}

[shader("fragment")]
float4 aoComposite(PostVSOutput i,uniform ShaderData* data):SV_Target {
    float3 rgb=hdrColor.Load(int3(i.position.xy,0)).rgb;
    if(data->occlusion.x<=0) return float4(rgb,1);
    float z=depth_at(i.uv,data);
    uint w,h;bloomTexture.GetDimensions(w,h);
    float2 coord=i.uv*float2(w,h)-.5;
    int2 base=int2(floor(coord));float2 f=frac(coord);
    float weightSum=0,sum=0;
    for(int y=0;y<2;++y) for(int x=0;x<2;++x) {
        int2 q=clamp(base+int2(x,y),0,int2(w-1,h-1));
        float diff=abs(depth_at((q+.5)/float2(w,h),data)-z);
        float weight=(x?f.x:1-f.x)*(y?f.y:1-f.y)*exp2(-diff/max(.002,.08*data->occlusion.y));
        sum+=bloomTexture.Load(int3(q,0)).r*weight;weightSum+=weight;
    }
    float visibility=(sum+.001)/(weightSum+.001);
    float luma=dot(rgb,float3(.2126,.7152,.0722));
    float protection=1-smoothstep(.45,1.45,luma);
    float peach=smoothstep(.18,.58,luma)*smoothstep(.015,.14,rgb.r-rgb.b)*
                (1-smoothstep(.28,.58,rgb.r-rgb.g));
    float amount=(1-visibility)*data->occlusion.x*protection*(1-.38*peach);
    return float4(rgb*lerp(1.,float3(.64,.50,.62),amount),1);
}

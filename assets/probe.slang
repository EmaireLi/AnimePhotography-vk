#include "probe_basis.slang"
[[vk::binding(0,0)]] Sampler2D panorama;
[[vk::binding(1,0)]] [vk::image_format("rgba16f")] RWTexture2DArray<float4> rawFaces;
[[vk::binding(2,0)]] SamplerCube radiance;
[[vk::binding(3,0)]] [vk::image_format("rgba16f")] RWTexture2DArray<float4> filtered;
[[vk::binding(4,0)]] RWStructuredBuffer<float4> sums;
struct Params {float rotation,exposure;uint mip,source;};
[[vk::push_constant]] ConstantBuffer<Params> params;
float3 direction(uint face,float2 p){
    switch(face){
    case 0:return normalize(float3(1,-p.y,-p.x));
    case 1:return normalize(float3(-1,-p.y,p.x));
    case 2:return normalize(float3(p.x,1,p.y));
    case 3:return normalize(float3(p.x,-1,-p.y));
    case 4:return normalize(float3(p.x,-p.y,1));
    default:return normalize(float3(-p.x,-p.y,-1));
    }
}
[shader("compute")][numthreads(8,8,1)]
void probeConvert(uint3 id:SV_DispatchThreadID){
    float3 n=direction(id.z,(id.xy+.5)/64.-1);
    float2 uv=float2((atan2(n.z,n.x)+params.rotation)/6.2831853+.5,acos(clamp(n.y,-1.,1.))/3.14159265);
    float3 c=params.source==2?float3(.25,.5,1):params.source==1?panorama.SampleLevel(float2(frac(uv.x),uv.y),0).rgb*params.exposure:float3(.18,.22,.28);
    rawFaces[id]=float4(c,1);
}
float area(float2 p){return atan2(p.x*p.y,sqrt(1.+dot(p,p)));}
[shader("compute")][numthreads(32,1,1)]
void probeProject(uint3 id:SV_DispatchThreadID){
    uint row=id.x,face=id.y,b=id.z;
    float3 sum=0;
    for(uint x=0;x<128;++x){
        float2 lo=float2(x,row)/64.-1,hi=lo+1./64.;
        float omega=area(hi)-area(float2(lo.x,hi.y))-area(float2(hi.x,lo.y))+area(lo);
        sum+=rawFaces[uint3(x,row,face)].rgb*(omega*basisSH(b,direction(face,(lo+hi)*.5)));
    }
    sums[9+(b*6+face)*128+row]=float4(sum,0);
}
[shader("compute")][numthreads(1,1,1)]
void probeReduce(uint3 id:SV_DispatchThreadID){
    uint b=id.x;
    float3 sum=0;
    for(uint i=0;i<768;++i)sum+=sums[9+b*768+i].rgb;
    sums[b]=float4(sum*(b==0?3.14159265:b<=3?2.09439510:.785398163),0);
}
[shader("compute")][numthreads(8,8,1)]
void probeFilter(uint3 id:SV_DispatchThreadID){
    uint size=128>>params.mip;
    float3 n=direction(id.z,(id.xy+.5)*(2./size)-1);
    if(params.mip==0){filtered[id]=float4(radiance.SampleLevel(n,0).rgb,1);return;}
    float3 t=normalize(cross(abs(n.z)<.999?float3(0,0,1):float3(0,1,0),n)),b=cross(n,t);
    float alpha=params.mip*params.mip/16.;
    float3 sum=0;float weight=0;
    for(uint i=0;i<64;++i){
        float phi=6.2831853*(i/64.),u=reversebits(i)*2.3283064365e-10;
        float cosine=sqrt((1.-u)/(1.+(alpha*alpha-1.)*u));
        float3 h=n*cosine+sqrt(max(0.,1.-cosine*cosine))*(t*cos(phi)+b*sin(phi));
        float3 l=reflect(-n,h);float w=max(0.,dot(l,n));
        sum+=w*radiance.SampleLevel(l,0).rgb;weight+=w;
    }
    filtered[id]=float4(sum/max(weight,.0001),1);
}

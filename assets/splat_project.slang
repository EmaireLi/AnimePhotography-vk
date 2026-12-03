#include "splat_common.slang"
float3 rotateAxis(float4 q,float3 v){return v+2*cross(q.xyz,cross(q.xyz,v)+q.w*v);}
[shader("compute")] [numthreads(128,1,1)]
void project(uint id:SV_DispatchThreadID){
    if(id>=p.count)return;
    inputKeys[id]=uint2(0xffffffff,id);
    Gaussian g=source[id];
    float4x4 mv=mul(frame[0].view,frame[0].splatModel);
    float3 v=mul(mv,float4(g.posAlpha.xyz,1)).xyz;
    float4 clip=mul(frame[0].projection,float4(v,1));
    float alpha=min(.995,g.posAlpha.w*frame[0].splatTuning.y);
    if(!all(isfinite(clip)) || clip.w<=0 || clip.z<=0 || clip.z>=clip.w || alpha<1./255.)return;
    float2 size=float2(p.width,p.height);
    float2 focal=.5*size*float2(frame[0].projection[0][0],frame[0].projection[1][1]);
    float scale=frame[0].renderExtent.y/frame[0].renderExtent.w;
    float variance=.3*scale*scale;
    float a=variance,b=0,c=variance;
    [unroll]for(uint i=0;i<3;++i){
        float3 axis=0;axis[i]=g.scale[i]*frame[0].splatTuning.z;
        float3 t=mul((float3x3)mv,rotateAxis(g.q,axis));
        float2 d=focal/clip.w*(t.xy+v.xy*(t.z/clip.w));
        a+=d.x*d.x;b+=d.x*d.y;c+=d.y*d.y;
    }
    if(!all(isfinite(float3(a,b,c))))return;
    float mid=.5*(a+c), delta=length(float2(.5*(a-c),b));
    float angle=delta>1.e-8?.5*atan2(2*b,a-c):0;
    float2 major=float2(cos(angle),sin(angle)),minor=float2(-major.y,major.x);
    float2 radii=min(sqrt(max(float2(mid+delta,mid-delta),variance)),128. * scale);
    float4 axes=float4(major*radii.x*2/size,minor*radii.y*2/size);
    float3 ndc=clip.xyz/clip.w;
    if(any(abs(ndc.xy)>1+3*(abs(axes.xy)+abs(axes.zw))))return;
    float3 eye=mul(frame[0].splatInverse,float4(frame[0].eyeGround.xyz,1)).xyz;
    float3 dir=normalize(g.posAlpha.xyz-eye);
    Projected outp;
    outp.centerDepth=float4(ndc,clip.w);
    outp.axes=axes;
    outp.rgba=float4(max(0,g.rgb.xyz+.488602512*(-dir.y*g.sh[0].xyz+dir.z*g.sh[1].xyz-dir.x*g.sh[2].xyz))*frame[0].splatTuning.x,alpha);
    projected[id]=outp;
    inputKeys[id]=uint2(~asuint(clip.w),id);

}
// Each block owns four 32-bit lane masks per digit. Popcount gives an
// input-order rank independent of subgroup size and scheduling.
groupshared uint masks[64];
[shader("compute")] [numthreads(128,1,1)]
void histogram(uint tid:SV_GroupIndex,uint block:SV_GroupID,uint id:SV_DispatchThreadID){
    if(tid<16)masks[tid]=0;
    GroupMemoryBarrierWithGroupSync();
    if(id<p.count)InterlockedAdd(masks[(inputKeys[id].x>>p.shift)&15],1);
    GroupMemoryBarrierWithGroupSync();
    if(tid<16)bins[tid*p.groups+block]=masks[tid];
}
[shader("compute")] [numthreads(16,1,1)]
void prefix(uint digit:SV_GroupIndex){
    uint sum=0;
    for(uint b=0;b<p.groups;++b){
        uint k=digit*p.groups+b,n=bins[k];bins[k]=sum;sum+=n;
    }
    masks[digit]=sum;GroupMemoryBarrierWithGroupSync();
    uint base=0;for(uint d=0;d<digit;++d)base+=masks[d];
    bins[16*p.groups+digit]=base;
    // Invalid entries have the reserved UINT_MAX key. Valid positive camera
    // distances inside the near/far clip interval never use the top digit F.
    if(p.shift==28 && digit==15)draw[1]=base;
}
[shader("compute")] [numthreads(128,1,1)]
void scatter(uint tid:SV_GroupIndex,uint block:SV_GroupID,uint id:SV_DispatchThreadID){
    if(tid<64)masks[tid]=0;
    GroupMemoryBarrierWithGroupSync();
    uint2 key=0;uint digit=0,word=tid>>5,bit=1u<<(tid&31);
    if(id<p.count){key=inputKeys[id];digit=(key.x>>p.shift)&15;InterlockedOr(masks[4*digit+word],bit);}
    GroupMemoryBarrierWithGroupSync();
    if(id<p.count){
        uint rank=countbits(masks[4*digit+word]&(bit-1));
        for(uint i=0;i<word;++i)rank+=countbits(masks[4*digit+i]);
        outputKeys[bins[16*p.groups+digit]+bins[digit*p.groups+block]+rank]=key;
    }
}

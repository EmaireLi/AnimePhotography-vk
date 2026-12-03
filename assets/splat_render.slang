#define SPLAT_GRAPHICS
#include "splat_common.slang"
struct Varying { float4 pos:SV_Position; float2 local:TEXCOORD0; nointerpolation float4 rgba:COLOR0; };
Varying quad(uint v,uint instance,bool core){
    static const float2 corners[6]={float2(-1,-1),float2(1,-1),float2(1,1),float2(-1,-1),float2(1,1),float2(-1,1)};
    Projected s=projected[inputKeys[instance].y];
    Varying o;o.local=(core?sqrt(max(0.,2*log(max(s.rgba.a,.45)/.45))):3.)*corners[v];o.rgba=s.rgba;
    o.pos=float4(s.centerDepth.xy+s.axes.xy*o.local.x+s.axes.zw*o.local.y,s.centerDepth.z,1);
    return o;
}
[shader("vertex")]
Varying splatVertex(uint v:SV_VertexID,uint i:SV_InstanceID){return quad(v,i,false);}
[shader("vertex")]
Varying coreVertex(uint v:SV_VertexID,uint i:SV_InstanceID){return quad(v,draw[1]-1-i,true);}
float density(Varying i){return i.rgba.a*exp(-.5*dot(i.local,i.local));}
[shader("fragment")]
float4 probeSplat(Varying i):SV_Target {
    float a=density(i);clip(a-1./255.);
    float peak=max(i.rgba.r,max(i.rgba.g,i.rgba.b));
    return float4(i.rgba.rgb/(1.+max(0.,peak-4.)*.125),a);
}
[shader("fragment")]
float4 splatColor(Varying i):SV_Target {float alpha=density(i);clip(alpha-1./255.);return float4(i.rgba.rgb,alpha);}
[shader("fragment")]
void splatCore(Varying i){clip(density(i)-.45);}

[shader("vertex")]
Varying accumVertex(uint v:SV_VertexID,uint i:SV_InstanceID) {
    Varying o=quad(v,i,false);
    o.rgba.r=o.pos.z;
    return o;
}
[shader("fragment")]
float2 splatAccum(Varying i):SV_Target {
    float alpha=density(i);
    clip(alpha-1./255.);
    return float2(alpha*i.rgba.r,alpha);
}

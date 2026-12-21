#include "standardConstants.h"

// Static prelit terrain, matching the ambient world path.
struct Input {
    float4 position : POSITION;
    float4 color : COLOR0;
    float2 uv : TEXCOORD0;
#ifdef TERRAIN_DUAL
    float2 uv1 : TEXCOORD1;
#endif
};

struct Output {
    float4 position : POSITION;
    float4 color : COLOR0;
    float3 uvFog : TEXCOORD0;
    float2 lightUV : TEXCOORD1;
    float3 world : TEXCOORD2;
};

Output main(Input i)
{
    Output o;
    o.position = mul(combinedMat, i.position);
    o.world = mul(worldMat, i.position).xyz;
    o.color = saturate(i.color + float4(ambientLight.rgb * surfAmbient, 0)) * matCol;
    o.uvFog = float3(i.uv, clamp((o.position.w - fogEnd)*fogRange, fogDisable, 1.0));
#ifdef TERRAIN_DUAL
    o.lightUV = i.uv1;
#else
    o.lightUV = 0;
#endif
    return o;
}

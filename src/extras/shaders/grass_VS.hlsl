#include "standardConstants.h"

// Grass tufts. The vertex buffers hold static world-space vertices; wind, the push from the
// player and the thinning with distance are all done here, so a cell is never re-uploaded.
float4 grassEye    : register(c41); // xyz = camera position, w = draw distance in metres
float4 grassWind   : register(c42); // xy = wind direction, z = sway amplitude in metres, w = time in seconds
float4 grassFade   : register(c43); // x = 1 / fade span, y = share of the draw distance lost by the highest rank,
                                    // z = range of the packed offset in metres, w = brightness at the root
float4 grassLight  : register(c44); // rgb = ambient light, a = overall brightness
float4 grassPusher : register(c45); // xyz = position of the player or his vehicle, w = 1 / radius (0 = none)

struct Input {
    float4 position : POSITION;
    float4 prelit   : COLOR0;    // rgb = prelight of the ground under the tuft, a = sway weight (0 at the root)
    float4 tint     : COLOR1;    // rgb = colour of the ground texture, a = rank used for thinning
    float2 uv       : TEXCOORD0;
    float4 offset   : TEXCOORD1; // xyz = vertex minus root, packed into 0..1; w = phase
};

struct Output {
    float4 position : POSITION;
    float4 color : COLOR0;
    float3 uvFog : TEXCOORD0;
};

Output main(Input i)
{
    Output o;
    float3 off = (i.offset.xyz*2.0 - 1.0)*grassFade.z;
    float3 root = i.position.xyz - off;
    float sway = i.prelit.a;

    // Tufts shrink into their root instead of fading, so alpha blending is never needed.
    // A higher rank shrinks earlier, which thins the field towards the draw distance.
    float range = grassEye.w*(1.0 - i.tint.a*grassFade.y);
    float grow = saturate((range - distance(root, grassEye.xyz))*grassFade.x);

    float phase = i.offset.w*6.2832 + dot(root.xy, float2(0.37, 0.23));
    float wave = sin(grassWind.w*1.7 + phase) + 0.45*sin(grassWind.w*4.1 + phase*1.9);
    float2 bend = grassWind.xy*((wave*0.5 + 0.6)*grassWind.z);

    float3 away = root - grassPusher.xyz;
    float push = saturate(1.0 - length(away)*grassPusher.w);
    bend += away.xy*rsqrt(max(dot(away.xy, away.xy), 0.0001))*(push*0.45);

    float k = sway*sway*grow;
    float3 p = root + off*grow;
    p.xy += bend*k;
    p.z -= (dot(bend, bend)*0.8 + push*0.2)*k;

    o.position = mul(combinedMat, float4(p, 1.0));
    // Same lighting as the prelit ground it stands on (terrain_VS.hlsl).
    float3 lit = saturate(i.prelit.rgb + grassLight.rgb);
    o.color = float4(lit*i.tint.rgb*(lerp(grassFade.w, 1.0, sway)*grassLight.a), 1.0);
    o.uvFog = float3(i.uv, clamp((o.position.w - fogEnd)*fogRange, fogDisable, 1.0));
    return o;
}

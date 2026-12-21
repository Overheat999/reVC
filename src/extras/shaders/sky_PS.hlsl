#include "skycommon.h"

// Compiled twice: sky_PS (high) and sky_lo_PS with SKY_LOW defined (no stars).
float4 skyMisc     : register(c6); // x = star intensity, y = lightning flash
float4 skyFlashDir : register(c7); // xyz = direction to the lightning bolt, w = 1 when there is one

float4 main(float3 rayIn : TEXCOORD0, float2 vpos : VPOS) : COLOR
{
    float3 ray = normalize(rayIn);
    float band;
    float3 col = SkyColour(ray, band);

#ifndef SKY_LOW
    [branch] if(skyMisc.x > 0.0){
        // Hashed cells on a stereographic map of the upper hemisphere; about one cell in forty holds a star.
        float2 p = ray.xy / (1.0 + max(ray.z, 0.0)) * 140.0;
        float2 cell = floor(p);
        float h = frac(sin(dot(cell, float2(127.1, 311.7))) * 43758.5453);
        float2 centre = (float2(frac(h*17.13), frac(h*91.7)) - 0.5) * 0.6;
        float2 d = frac(p) - 0.5 - centre;
        float star = step(0.975, h) * saturate(1.0 - dot(d, d)*35.0);
        col += star * (0.5 + 0.5*frac(h*53.3)) * skyMisc.x * saturate(ray.z*6.0);
    }
#endif

    col = lerp(col, skyFog.rgb, skyFog.w);
    // Leave headroom for the additive bolt, rain and the final colour filter.
    // With Ace Rain disabled, retain the original full-screen flash.
    float facing = saturate(dot(ray, skyFlashDir.xyz));
    float lobe = facing*facing;
    lobe *= lobe;
    float flash = 0.045 + 0.19*lobe*lobe;
    float3 litSky = lerp(col, float3(0.83, 0.88, 1.0), flash);
    col = lerp(col, lerp(1.0, litSky, skyFlashDir.w), skyMisc.y);
    // Interleaved gradient noise, one 8-bit step: hides banding in the slow gradient.
    col += (frac(52.9829189 * frac(dot(vpos, float2(0.06711056, 0.00583715)))) - 0.5) / 255.0;
    return float4(col, 1.0);
}

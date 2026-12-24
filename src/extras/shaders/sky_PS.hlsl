#include "skycommon.h"

// Compiled twice: sky_PS (high) and sky_lo_PS with SKY_LOW defined (no stars, unlit clouds).
sampler2D Noise    : register(s0);  // r = large cloud shapes, g = detail; tiles in both directions
float4 skyMisc     : register(c6);  // x = star intensity, y = lightning flash
float4 skyFlashDir : register(c7);  // xyz = direction to the lightning bolt, w = 1 when there is one
float4 cloudPos    : register(c8);  // xyz = camera position, w = altitude of the cloud layer
float4 cloudUV     : register(c9);  // xy = wind offset in metres, z = 1 / noise tile size, w = 1 / fade distance
float4 cloudCtl    : register(c10); // x = threshold, y = softness, z = layer opacity, w = darkening of thick cloud
float4 cloudTop    : register(c11); // rgb = cloud colour on the side facing the sun
float4 cloudBottom : register(c12); // rgb = cloud colour on the far side

float4 main(float3 rayIn : TEXCOORD0, float2 vpos : VPOS) : COLOR
{
    float3 ray = normalize(rayIn);
    float band;
    float3 col = SkyColour(ray, band);

    // Flat cloud layer. Where the view ray meets the layer's plane gives noise coordinates
    // that are fixed in the world, so the clouds show parallax and drift with the wind.
    // The gradients are taken here because they are not allowed inside the branch.
    float reach = (cloudPos.w - cloudPos.z) / max(ray.z, 0.001);
    float2 uv = (cloudPos.xy + ray.xy*reach + cloudUV.xy) * cloudUV.z;
    float2 uvdx = ddx(uv);
    float2 uvdy = ddy(uv);
    float cloud = 0.0;
    [branch] if(cloudCtl.z > 0.0 && ray.z > 0.0){
        float low = tex2Dgrad(Noise, uv, uvdx, uvdy).r;
        float n = low*0.65 + tex2Dgrad(Noise, uv*3.7 + 0.37, uvdx*3.7, uvdy*3.7).g*0.35;
        float cover = smoothstep(cloudCtl.x, cloudCtl.x + cloudCtl.y, n);
        float lit = 0.5;
#ifndef SKY_LOW
        // Thinner cloud towards the sun means this side faces it.
        lit = saturate(0.5 + (low - tex2Dgrad(Noise, uv + sunDirVis.xy*0.03, uvdx, uvdy).r) * 3.0 * sunDirVis.w);
#endif
        float3 cloudCol = lerp(cloudBottom.rgb, cloudTop.rgb, lit) * (1.0 - cloudCtl.w*cover);
        // Fades with distance and stays out of the horizon band, which belongs to the fog colour.
        cloud = cover * exp(-reach*cloudUV.w) * cloudCtl.z * (1.0 - band);
        col = lerp(col, cloudCol, cloud);
    }

#ifndef SKY_LOW
    [branch] if(skyMisc.x > 0.0){
        // Hashed cells on a stereographic map of the upper hemisphere; about one cell in forty holds a star.
        float2 p = ray.xy / (1.0 + max(ray.z, 0.0)) * 140.0;
        float2 cell = floor(p);
        float h = frac(sin(dot(cell, float2(127.1, 311.7))) * 43758.5453);
        float2 centre = (float2(frac(h*17.13), frac(h*91.7)) - 0.5) * 0.6;
        float2 d = frac(p) - 0.5 - centre;
        float star = step(0.975, h) * saturate(1.0 - dot(d, d)*35.0);
        col += star * (0.5 + 0.5*frac(h*53.3)) * skyMisc.x * saturate(ray.z*6.0) * (1.0 - cloud);
    }
#endif

    col = lerp(col, skyFog.rgb, skyFog.w);
    // Attenuate sky background well below the horizon so cracks in ground meshes don't glow cyan.
    float groundDip = smoothstep(-0.18, -0.38, ray.z);
    col *= lerp(1.0, 0.22, groundDip);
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

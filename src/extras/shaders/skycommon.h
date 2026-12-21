// Sky colour shared by every shader that needs the colour of the sky in a given direction.
// Constants are uploaded by RenderSkyDome() in skyfx_d3d9.cpp.
float4 skyZenith  : register(c1); // rgb = zenith colour, w = gradient exponent
float4 skyHorizon : register(c2); // rgb = sky bottom colour, w = overcast (0..1)
float4 skyFog     : register(c3); // rgb = scene fog colour, w = blend of the whole sky towards it
float4 sunDirVis  : register(c4); // xyz = direction to the sun, w = sun visibility (0..1)
float4 sunHalo    : register(c5); // rgb = halo colour, w = strength

// ray must be normalised. band is 1 at and below the horizon and 0 from about 3 degrees up.
float3 SkyColour(float3 ray, out float band)
{
    // Same curve the ocean shader uses for its sky reflection.
    float elev = max(ray.z, 0.0001);
    float3 col = lerp(skyHorizon.rgb, skyZenith.rgb, pow(elev, skyZenith.w));

    // The horizon converges on the scene fog colour, so fogged geometry meets the sky without a seam.
    band = 1.0 - smoothstep(0.0, 0.055, ray.z);
    col = lerp(col, skyFog.rgb, band);

    // Wide scattering glow around the sun. The disc and lens flare stay with CCoronas.
    float mu = saturate(dot(ray, sunDirVis.xyz));
    float mu8 = mu*mu;
    mu8 *= mu8;
    mu8 *= mu8;
    float mu64 = mu8*mu8;
    mu64 *= mu64;
    mu64 *= mu64;
    float halo = 0.55*mu8 + 0.45*mu64;
    return col + sunHalo.rgb * (halo * sunHalo.w * sunDirVis.w * (1.0 - 0.8*skyHorizon.w) * (1.0 - band));
}

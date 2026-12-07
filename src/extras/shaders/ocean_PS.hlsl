sampler2D oceanNormalTex : register(s1);

float4 fogColor      : register(c0); // uploaded automatically by librw flushCache
float4 camPosTime    : register(c1); // xyz = camPos, w = timeSec
float4 sunDirWeather : register(c2); // xyz = sunDir, w = weatherCalm (0.2..1.0)
float4 skyHorizon    : register(c3); // rgb = horizon/skyBottom, w = altBlend (0..1)
float4 skyZenith     : register(c4); // rgb = skyTop, w = unused
float4 sunCol        : register(c5); // rgb = sun corona/core tint, w = sunHorizonVis (0..1)
float4 deepOceanCol  : register(c6); // rgb = deep ocean base tint, w = F0
float4 waveScales    : register(c7); // xyz = invScales (1/36, 1/128, 1/440), w = fresnelPow
float4 waveSpeeds    : register(c8); // x = windScale, y = wideGain, z = sparkGain, w = bumpStrength

struct PS_in
{
	float4 WorldFog : TEXCOORD0;
	float4 Color    : COLOR0;
};

float4 main(PS_in input) : COLOR
{
	float3 worldPos = input.WorldFog.xyz;
	float fogFactor = saturate(input.WorldFog.w);

	float3 toCam = camPosTime.xyz - worldPos;
	float dist = length(toCam);
	float3 V = toCam / max(dist, 0.001);

	float t = camPosTime.w * waveSpeeds.x;
	float2 p = worldPos.xy;

	// Rotated UVs for 3 non-commensurate wave layers (zero tiling grid at any altitude)
	// Layer 1 rotated +37 deg: cos=0.798636, sin=0.601815
	float2 p1 = float2(p.x * 0.798636 - p.y * 0.601815, p.x * 0.601815 + p.y * 0.798636);
	// Layer 2 rotated -23 deg: cos=0.920505, sin=-0.390731
	float2 p2 = float2(p.x * 0.920505 + p.y * 0.390731, -p.x * 0.390731 + p.y * 0.920505);

	float2 uv0 = p  * waveScales.x + t * float2( 0.024,  0.015);
	float2 uv1 = p1 * waveScales.y + t * float2(-0.011,  0.019);
	float2 uv2 = p2 * waveScales.z + t * float2( 0.004, -0.005);

	float4 s0 = tex2D(oceanNormalTex, uv0);
	float4 s1 = tex2D(oceanNormalTex, uv1);
	float4 s2 = tex2D(oceanNormalTex, uv2);

	// Distance-based normal fade eliminates high-altitude moire & shimmer
	float fadeDet = 1.0 - smoothstep(450.0, 2600.0, dist);
	float fadeMid = 1.0 - smoothstep(1800.0, 8500.0, dist);

	float2 n0 = (s0.rg * 2.0 - 1.0) * (0.34 * fadeDet);
	float2 n1 = (s1.rg * 2.0 - 1.0) * (0.26 * fadeMid);
	float2 n2 = (s2.rg * 2.0 - 1.0) * 0.16;

	float2 nXY = (n0 + n1 + n2) * waveSpeeds.w;
	float3 N = normalize(float3(nXY.x, nXY.y, 1.0));

	// Coastal Vice City waterways vs deep open ocean color split
	float2 islandNorm = (p - float2(-400.0, 0.0)) * float2(1.0 / 1700.0, 1.0 / 1950.0);
	float rIsland = length(islandNorm);
	float deepMix = saturate(smoothstep(0.65, 1.18, rIsland) + skyHorizon.w * 0.72);

	// Modulate water slightly by swell height (alpha channel) for rich depth variation
	float swellShade = lerp(0.84, 1.12, s2.a);
	float3 coastalCol = input.Color.rgb * float3(0.30, 0.42, 0.48) * swellShade;
	float3 deepCol = deepOceanCol.rgb * lerp(0.86, 1.12, s1.a);
	float3 waterBase = lerp(coastalCol, deepCol, deepMix);

	// Schlick Fresnel sky reflection (grazing edge catches horizon; steeper look reflects darker zenith)
	float NdotV = saturate(dot(N, V));
	float fresnel = deepOceanCol.w + (1.0 - deepOceanCol.w) * pow(1.0 - NdotV, waveScales.w);
	float3 skyRefl = lerp(skyHorizon.rgb, skyZenith.rgb, pow(NdotV, 0.34)) * lerp(0.92, 0.62, saturate(NdotV * 1.6));

	float3 L = normalize(sunDirWeather.xyz);
	float diff = 0.56 + 0.44 * saturate(dot(N, L));
	float3 baseSea = lerp(waterBase * diff, skyRefl, fresnel);

	// Dual-scale solar specular glint path
	float3 H = normalize(L + V);
	float NdotH = saturate(dot(N, H));
	float crestMask = 0.42 + 0.58 * s0.b;
	float sunVis = sunDirWeather.w * sunCol.w;

	float wideGlint = pow(NdotH, 42.0) * waveSpeeds.y;
	float sparkGlint = pow(NdotH, 320.0) * waveSpeeds.z * crestMask * (0.25 + 0.75 * fadeDet);
	float3 glintRGB = sunCol.rgb * ((wideGlint + sparkGlint) * sunVis);

	float3 seaColor = baseSea + glintRGB;
	float3 finalRGB = lerp(fogColor.rgb, seaColor, fogFactor);

	return float4(finalRGB, input.Color.a);
}

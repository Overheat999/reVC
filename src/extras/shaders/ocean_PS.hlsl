sampler2D oceanNormalTex : register(s1);
sampler2D oceanShoreTex  : register(s2);

float4 fogColor      : register(c0); // uploaded automatically by librw flushCache
float4 camPosTime    : register(c1); // xyz = camPos, w = timeSec
float4 sunDirWeather : register(c2); // xyz = sunDir, w = weatherCalm (0.2..1.0)
float4 skyHorizon    : register(c3); // rgb = horizon/skyBottom, w = altBlend (0..1)
float4 skyZenith     : register(c4); // rgb = skyTop, w = dayScale
float4 sunCol        : register(c5); // rgb = sun corona/core tint, w = sunHorizonVis (0..1)
float4 deepOceanCol  : register(c6); // rgb = deep ocean base tint, w = F0
float4 waveScales    : register(c7); // xyz = invScales (1/36, 1/128, 1/440), w = fresnelPow
float4 waveSpeeds    : register(c8); // x = windScale, y = wideGain, z = sparkGain, w = bumpStrength
float4 oceanExtra    : register(c9); // x = overcast, y = windFoamGain, z = moonFactor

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

	float2 t0 = s0.rg * 2.0 - 1.0;
	float2 t1 = s1.rg * 2.0 - 1.0;
	float2 t2 = s2.rg * 2.0 - 1.0;

	float2 n0 = t0 * (0.34 * fadeDet);
	// Layer 1 (+37 deg UV: cos=0.798636, sin=0.601815) -> M1^T
	float2 n1 = float2( t1.x * 0.798636 + t1.y * 0.601815,
	                   -t1.x * 0.601815 + t1.y * 0.798636) * (0.26 * fadeMid);
	// Layer 2 (-23 deg UV: cos=0.920505, sin=-0.390731) -> M2^T
	float2 n2 = float2( t2.x * 0.920505 - t2.y * 0.390731,
	                    t2.x * 0.390731 + t2.y * 0.920505) * 0.16;

	float2 nXY = (n0 + n1 + n2) * waveSpeeds.w;
	float3 N = normalize(float3(nXY.x, nXY.y, 1.0));

	// Coastal distance field (X in [-2448, +1648], Y in [-2048, +2048])
	float2 shoreUV = float2((p.x + 2448.0) * (1.0 / 4096.0), (p.y + 2048.0) * (1.0 / 4096.0));
	float4 shore = tex2D(oceanShoreTex, shoreUV);
	float shoreMeters = shore.r * 96.0;

	// Three-tier Miami water palette (turquoise shallows -> bay -> deep ocean)
	float2 islandNorm = (p - float2(-400.0, 0.0)) * float2(1.0 / 1700.0, 1.0 / 1950.0);
	float rIsland = length(islandNorm);
	float deepMix = max(smoothstep(0.25, 0.98, shore.g), smoothstep(0.65, 1.18, rIsland));

	float swellShade = lerp(0.84, 1.12, s2.a);
	float shallowMix = 1.0 - smoothstep(0.08, 0.47, shore.r);
	float3 shallowCol = float3(0.045, 0.34, 0.36) * skyZenith.w;
	float3 coastalCol = input.Color.rgb * float3(0.30, 0.42, 0.48) * swellShade;
	float3 shallowBay = lerp(coastalCol, shallowCol, shallowMix);
	float3 deepCol = deepOceanCol.rgb * lerp(0.86, 1.12, s1.a);
	float3 waterBase = lerp(shallowBay, deepCol, deepMix);

	// Schlick Fresnel + physical reflection vector sky gradient
	float NdotV = saturate(dot(N, V));
	float fresnel = deepOceanCol.w + (1.0 - deepOceanCol.w) * pow(1.0 - NdotV, waveScales.w);
	float3 R = reflect(-V, N);
	float reflElev = saturate(R.z);
	float3 skyRefl = lerp(skyHorizon.rgb, skyZenith.rgb, pow(reflElev, 0.42)) * lerp(0.95, 0.68, reflElev);

	float3 L = normalize(sunDirWeather.xyz);
	float diff = 0.56 + 0.44 * saturate(dot(N, L)) * sunCol.w;
	float3 baseSea = lerp(waterBase * diff, skyRefl, fresnel);

	// Backlit wave crest emerald subsurface scattering (SSS)
	float backSun = pow(saturate(dot(V, -L)), 3.0) * sunCol.w * (1.0 - saturate(L.z * 2.2));
	float3 sssCol = float3(0.03, 0.28, 0.24) * (backSun * s1.a * (0.35 + 0.65 * (1.0 - fresnel)));
	baseSea += sssCol * sunCol.rgb;

	// Dual-scale solar specular glint path with overcast split & distance-adaptive spark
	float3 H = normalize(L + V);
	float NdotH = saturate(dot(N, H));
	float crestMask = 0.42 + 0.58 * s0.b;
	float sunVis = sunCol.w;

	float sparkExp = lerp(96.0, 320.0, fadeDet);
	float wideGlint = pow(NdotH, 42.0) * waveSpeeds.y * sunDirWeather.w;
	float sparkGlint = pow(NdotH, sparkExp) * waveSpeeds.z * crestMask * (0.25 + 0.75 * fadeDet) * (1.0 - 0.92 * oceanExtra.x);
	float3 glintRGB = sunCol.rgb * ((wideGlint + sparkGlint) * sunVis);

	// Clear-night moonlight silver glitter path
	if (oceanExtra.z > 0.001) {
		float3 moonL = float3(0.45, -0.55, 0.70) * (1.0 / 0.996243);
		float3 moonH = normalize(moonL + V);
		float moonNdotH = saturate(dot(N, moonH));
		float moonWide = pow(moonNdotH, 36.0) * 0.42;
		float moonSpark = pow(moonNdotH, lerp(80.0, 220.0, fadeDet)) * 0.95 * crestMask * (0.25 + 0.75 * fadeDet);
		glintRGB += float3(0.16, 0.21, 0.30) * ((moonWide + moonSpark) * oceanExtra.z);
	}

	float3 seaColor = baseSea + glintRGB;

	// Shore surf foam (0..16 m from coast) + wind whitecaps
	float shoreFoam = 0.0;
	if (shoreMeters < 16.0 && fadeDet > 0.02) {
		float surfZone = 1.0 - smoothstep(1.5, 15.5, shoreMeters);
		// Match the CPU's 1000-unit phase wrap with exactly 374 surf cycles.
		float surfWave = sin(shoreMeters * 0.82 - camPosTime.w * (374.0 * 6.2831853 / 1000.0) + s0.a * 2.4);
		shoreFoam = surfZone * smoothstep(0.25, 0.88, surfWave) * (0.45 + 0.55 * s0.b) * fadeDet;
	}
	float whitecap = smoothstep(0.68, 0.92, s0.b * 0.58 + s1.a * 0.42) * oceanExtra.y * fadeMid;
	float foamMask = saturate(shoreFoam * 0.85 + whitecap);
	float3 foamCol = max(skyHorizon.rgb * 0.72 + sunCol.rgb * (0.35 * sunVis), float3(0.18, 0.20, 0.22));
	seaColor = lerp(seaColor, foamCol, foamMask);

	float3 finalRGB = lerp(fogColor.rgb, seaColor, fogFactor);
	// Keep shallow coastal water clear, while smoothly turning deeper open sea opaque at all altitudes.
	float shoreFade = lerp(0.62, 1.0, smoothstep(0.0, 10.0, shoreMeters));
	// A 128 m tile switches to opaque blending at 500 m from its centre.
	shoreFade = lerp(shoreFade, 1.0, smoothstep(300.0, 400.0, length(toCam.xy)));
	float deepOpaque = max(smoothstep(24.0, 88.0, shoreMeters), deepMix);
	float waterAlpha = lerp(input.Color.a, 1.0, deepOpaque);
	float outAlpha = waterAlpha * shoreFade;

	return float4(finalRGB, outAlpha);
}

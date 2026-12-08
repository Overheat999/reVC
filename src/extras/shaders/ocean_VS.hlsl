#include "standardConstants.h"

float4 oceanWaveVS : register(c41); // x = waveAngle, y = windAmp, z = fadeEndDist, w = invFadeSpan
float4 oceanCamXY  : register(c42); // xy = camPos.xy

struct VS_in
{
	float4 Position : POSITION;
	float4 Color    : COLOR0;
	float2 TexCoord : TEXCOORD0;
};

struct VS_out
{
	float4 Position : POSITION;
	float4 WorldFog : TEXCOORD0;
	float4 Color    : COLOR0;
};

VS_out main(in VS_in input)
{
	VS_out output;

	float4 worldPos = input.Position;
	if (oceanWaveVS.y > 0.0001) {
		float2 dxy = worldPos.xy - oceanCamXY.xy;
		float hDist = length(dxy);
		float wNear = saturate((oceanWaveVS.z - hDist) * oceanWaveVS.w);
		float phase = (worldPos.x + worldPos.y + 16.0) * (6.2831853 / 32.0) + oceanWaveVS.x;
		worldPos.z += sin(phase) * oceanWaveVS.y * wNear;
	}

	output.Position = mul(combinedMat, worldPos);
	output.WorldFog.xyz = worldPos.xyz;
	output.WorldFog.w = (fogDisable > 0.5) ? 1.0 : ((output.Position.w - fogEnd) * fogRange);
	output.Color = input.Color;

	return output;
}

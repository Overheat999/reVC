#include "standardConstants.h"

struct VS_in
{
	float4 Position : POSITION;
	float3 Normal   : NORMAL;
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

	output.Position = mul(combinedMat, input.Position);
	output.WorldFog.xyz = input.Position.xyz;
	output.WorldFog.w = clamp((output.Position.w - fogEnd) * fogRange, fogDisable, 1.0);
	output.Color = input.Color;

	return output;
}

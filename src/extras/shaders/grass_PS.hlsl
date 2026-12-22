sampler2D Tuft : register(s0);
float4 fogColor : register(c0);

// The tuft texture has no alpha channel, so librw never switches blending on for it:
// red = blade shade, blue = coverage.
float4 main(float4 color : COLOR0, float3 uvFog : TEXCOORD0) : COLOR
{
    float4 t = tex2D(Tuft, uvFog.xy);
    clip(t.b - 0.5);
    return float4(lerp(fogColor.rgb, color.rgb*t.r, uvFog.z), 1.0);
}

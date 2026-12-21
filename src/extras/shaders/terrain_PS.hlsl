sampler2D Diffuse : register(s0);
sampler2D Light : register(s1);
float4 fogColor : register(c0);
float4 lm : register(c1);
float4 eyeSea : register(c2);
float4 sunHeight : register(c3);
float4 strength : register(c4); // macro, detail, material, sun visibility
float4 tuning : register(c5);   // warmth, wet absorption, rotated blend

// Four lattice corners in parallel. Keep cell coordinates small enough
// for the fractional hash to remain stable across the entire map.
float noise(float2 p)
{
    float2 i = floor(p), f = frac(p);
    f = f*f*(3-2*f);
    float4 h = frac(dot(i,float2(0.1031,0.11369)) + float4(0,0.1031,0.11369,0.21679));
    h *= h + 33.33;
    h = frac(h*(h+h));
    float2 rows = lerp(h.xz,h.yw,f.x);
    return lerp(rows.x,rows.y,f.y)*2-1;
}

float4 main(float4 color : COLOR0, float3 uvFog : TEXCOORD0,
            float2 lightUV : TEXCOORD1, float3 world : TEXCOORD2) : COLOR
{
    float3 dx = ddx(world), dy = ddy(world);
    float3 N = cross(dx,dy);
    N *= rsqrt(max(dot(N,N),1e-18));
    N *= N.z < 0 ? -1 : 1;
    float flat = smoothstep(0.35,0.75,N.z);
    float2 p = world.xy;
    float broad = noise(p/37);
    float fine = noise(mul(float2x2(0.8,0.6,-0.6,0.8),p)/13);
    // Reuse the diffuse sampler only on known seamless, repeating textures.
    float2x2 basis = float2x2(0.8,-0.6,0.6,0.8) * (strength.z == 1 ? 0.052 : 0.079);
    // Break up the straight repeat grid without warping painted borders.
    // Keep UVs continuous across faces with different slope masks.
    float2 drift = float2(fine,broad) * (0.38*tuning.z);
    float4 base = tex2D(Diffuse, uvFog.xy + drift);
    [branch] if(tuning.z > 0){
        float3 rotated = tex2Dgrad(Diffuse,mul(basis,p)-drift,mul(basis,dx.xy),mul(basis,dy.xy)).rgb;
        base.rgb = lerp(base.rgb,rotated,flat*tuning.z*(0.94+0.24*broad));
    }
    float4 col = base * color;
    if(lm.x != 0)
        col.rgb *= 1 + lm.rgb * (tex2D(Light, lightUV).rgb - 1);
    col.a *= lm.a;

    float3 view = eyeSea.xyz-world;
    float dist2 = dot(view,view);
    float footprint = max(dot(dx,dx),dot(dy,dy));
    float patch = broad*0.58 + fine*0.42;
    float grain = 0;
    float fade = (1-smoothstep(144,1225,dist2))*(1-smoothstep(0.000025,0.000625,footprint));
    [branch] if(fade > 0)
        grain = noise(p*32)*fade*strength.y;
    float3 tint = 1 + patch*strength.x;
    float shine = 0;
    [branch] if(strength.z == 1 || strength.z == 4){
        tint *= 1 + tuning.x*float3(0.04,0.01,-0.05);
        // Eastern beach and northern coast, not inland sand or golf bunkers.
        float coast = max(smoothstep(450,520,p.x),smoothstep(1400,1490,p.y));
        float h = world.z-eyeSea.w + 0.1*fine;
        float wet = coast*(1-smoothstep(-0.15,sunHeight.w,h));
        tint *= 1 - wet*tuning.y;
        float3 H = sunHeight.xyz + view*rsqrt(max(dist2,0.0001));
        H *= rsqrt(max(dot(H,H),0.0001));
        shine = 0.09*wet*strength.w*pow(saturate(dot(H,N)),32);
    }else if(strength.z == 2 || strength.z == 5){
        tint += float3(0.35,0.08,-0.28)*strength.x*fine;
        grain *= 0.67;
    }else{
        // Distant mixed golf atlas: luminance only.
        tint = 1 + patch*strength.x*0.7;
        grain = 0;
    }
    col.rgb = lerp(col.rgb, col.rgb*(tint+grain)+shine, flat);
    col.rgb = lerp(fogColor.rgb, col.rgb, uvFog.z);
    return col;
}

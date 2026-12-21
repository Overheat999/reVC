// Full-screen sky quad. The vertex buffer already holds clip-space positions.
float4 skyRight   : register(c41); // screen right in world space, scaled by the horizontal view window
float4 skyUp      : register(c42); // screen up in world space, scaled by the vertical view window
float4 skyForward : register(c43); // view direction in world space

struct Output {
    float4 position : POSITION;
    float3 ray : TEXCOORD0;
};

Output main(float3 position : POSITION)
{
    Output o;
    o.position = float4(position, 1.0);
    o.ray = skyForward.xyz + position.x*skyRight.xyz + position.y*skyUp.xyz;
    return o;
}

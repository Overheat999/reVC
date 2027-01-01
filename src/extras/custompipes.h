#ifndef __GTA_CUSTOMPIPES_H__
#define __GTA_CUSTOMPIPES_H__

#ifdef LIBRW
#ifdef EXTENDED_PIPELINES

namespace CustomPipes {


extern rw::TexDictionary *neoTxd;

struct CustomMatExt
{
	rw::Texture *glossTex;
	bool haveGloss;
#ifdef RW_D3D9
	int8 terrainKind;
	char terrainName[32];
#endif
};
extern rw::int32 CustomMatOffset;
inline CustomMatExt *GetCustomMatExt(rw::Material *mat) {
	return PLUGINOFFSET(CustomMatExt, mat, CustomMatOffset);
}


struct Color
{
	float r, g, b, a;
	Color(void) {}
	Color(float r, float g, float b, float a) : r(r), g(g), b(b), a(a) {}
};

class InterpolatedValue
{
public:
	virtual void Read(char *s, int line, int field) = 0;
};

class InterpolatedFloat : public InterpolatedValue
{
public:
	float data[24][NUMWEATHERS];
	float curInterpolator;
	float curVal;

	InterpolatedFloat(float init);
	void Read(char *s, int line, int field);
	float Get(void);
};

class InterpolatedColor : public InterpolatedValue
{
public:
	Color data[24][NUMWEATHERS];
	float curInterpolator;
	Color curVal;

	InterpolatedColor(const Color &init);
	void Read(char *s, int line, int field);
	Color Get(void);
};

class InterpolatedLight : public InterpolatedColor
{
public:
	InterpolatedLight(const Color &init) : InterpolatedColor(init) {}
	void Read(char *s, int line, int field);
};

char *ReadTweakValueTable(char *fp, InterpolatedValue &interp);





void CustomPipeRegister(void);
void CustomPipeRegisterGL(void);
void CustomPipeInit(void);
void CustomPipeShutdown(void);
void SetTxdFindCallback(void);
void ResetTxdFindCallback(void);

extern bool bRenderingEnvMap;
extern int32 EnvMapSize;
extern rw::Camera *EnvMapCam;
extern rw::Texture *EnvMapTex;
extern rw::Texture *EnvMaskTex;
void EnvMapRender(void);

enum {
	VEHICLEPIPE_MATFX,
	VEHICLEPIPE_NEO
};
extern int32 VehiclePipeSwitch;
extern float VehicleShininess;
extern float VehicleSpecularity;
extern InterpolatedFloat Fresnel;
extern InterpolatedFloat Power;
extern InterpolatedLight DiffColor;
extern InterpolatedLight SpecColor;
extern rw::ObjPipeline *vehiclePipe;
void CreateVehiclePipe(void);
void DestroyVehiclePipe(void);
void AttachVehiclePipe(rw::Atomic *atomic);
void AttachVehiclePipe(rw::Clump *clump);

extern bool LightmapEnable;
#ifdef RW_D3D9
extern bool TerrainShaderEnable;
extern float TerrainMacro, TerrainDetail, TerrainBlend, SandWarmth, WetSandHeight, WetSandAbsorption;
#endif
extern float LightmapMult;
extern InterpolatedFloat WorldLightmapBlend;
extern rw::ObjPipeline *worldPipe;
void CreateWorldPipe(void);
void DestroyWorldPipe(void);
void AttachWorldPipe(rw::Atomic *atomic);
void AttachWorldPipe(rw::Clump *clump);

extern bool GlossEnable;
extern float GlossMult;
extern rw::ObjPipeline *glossPipe;
void CreateGlossPipe(void);
void DestroyGlossPipe(void);
void AttachGlossPipe(rw::Atomic *atomic);
void AttachGlossPipe(rw::Clump *clump);
rw::Texture *GetGlossTex(rw::Material *mat);

extern bool RimlightEnable;
extern float RimlightMult;
extern InterpolatedColor RampStart;
extern InterpolatedColor RampEnd;
extern InterpolatedFloat Offset;
extern InterpolatedFloat Scale;
extern InterpolatedFloat Scaling;
extern rw::ObjPipeline *rimPipe;
extern rw::ObjPipeline *rimSkinPipe;
void CreateRimLightPipes(void);
void DestroyRimLightPipes(void);
void AttachRimPipe(rw::Atomic *atomic);
void AttachRimPipe(rw::Clump *clump);

}

#endif

namespace WorldRender{
void ClearForFrame(void);
void AtomicFirstPass(RpAtomic *atomic, int pass);
void AtomicFullyTransparent(RpAtomic *atomic, int pass, int fadeAlpha);
void RenderBlendPass(int pass);
}

#if defined(ACE_OCEAN_SHADER) && defined(RW_D3D9)
namespace CustomPipes {
extern bool OceanShaderEnable;
void SetOceanNormalTexture(rw::Texture *tex);
void SetOceanShoreTexture(rw::Texture *tex);
void DestroyOceanShaders(void);
void BeginOceanFrame(void);
bool IsOceanShaderActive(void);
bool ShouldRenderLegacySunReflection(void);
void SetOceanNearWaveParams(float waveAngle, float windAmp, float fadeEndDist, float invFadeSpan);
float OceanVertexOffset(float x, float y);
bool RenderOceanBuffer(const void *verts, int32 numVerts, const uint16 *indices, int32 numIndices);
}
#endif

#if defined(ACE_SKY_WEATHER) && defined(RW_D3D9)
namespace CustomPipes {
struct SkyDomeParams
{
	float right[3];		// screen right in world space, scaled by the horizontal view window
	float up[3];		// screen up in world space, scaled by the vertical view window
	float forward[3];	// view direction in world space
	float zenith[3];
	float gradientExp;
	float horizon[3];
	float overcast;
	float fog[3];
	float fogBlend;
	float sunDir[3];
	float sunVis;
	float sunHalo[3];
	float haloStrength;
	float starIntensity;
	float flash;
	float flashDir[4];	// direction to the lightning bolt; w = 1 when there is one
	rw::Texture *cloudNoise;	// nil when there is no cloud layer
	float cloudPos[4];	// camera position; w = altitude of the cloud layer
	float cloudUV[4];	// xy = wind offset in metres, z = 1 / noise tile size, w = 1 / fade distance
	float cloudCtl[4];	// x = threshold, y = softness, z = layer opacity, w = darkening of thick cloud
	float cloudTop[3];
	float cloudBottom[3];
};
// quality is a CSkyFx::QUALITY_* value. Returns false if nothing was drawn.
bool RenderSkyDome(const SkyDomeParams &params, int32 quality);
void DestroySkyResources(void);
// Resolves a CSkyFx::QUALITY_* value; AUTO is low on Intel adapters.
bool IsSkyLowQuality(int32 quality);
}
#endif

#if defined(ACE_GRASS) && defined(RW_D3D9)
namespace CustomPipes {
struct GrassVertex
{
	float x, y, z;
	uint32 prelit;	// rgb = ground prelight, a = sway weight
	uint32 tint;	// rgb = ground colour, a = thinning rank
	float u, v;
	uint32 offset;	// rgb = vertex minus root packed into bytes, a = phase
};
struct GrassFrameParams
{
	float eye[4];		// camera position; w = draw distance
	float wind[4];		// xy = direction, z = amplitude in metres, w = time in seconds
	float fade[4];		// 1 / fade span, thinning share, offset range in metres, root brightness
	float light[4];		// ambient rgb, overall brightness
	float pusher[4];	// position; w = 1 / radius
	rw::Texture *tuft;
};
// A cell buffer lives in the managed pool: it survives a device reset.
void *CreateGrassCellBuffer(const GrassVertex *verts, int32 numVerts);
void DestroyGrassCellBuffer(void *buffer);
// Returns false if the shaders or the shared index buffer are unavailable.
bool BeginGrass(const GrassFrameParams &params, int32 maxQuadsPerCell);
void DrawGrassCell(void *buffer, int32 numQuads);
void EndGrass(void);
void DestroyGrassResources(void);
}
#endif

#endif // LIBRW

#endif // __GTA_CUSTOMPIPES_H__

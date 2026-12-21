#include "common.h"

#ifdef ACE_SKY_WEATHER
#include "main.h"
#include "Camera.h"
#include "Game.h"
#include "Renderer.h"
#include "Timecycle.h"
#include "Timer.h"
#include "Weather.h"
#include "World.h"
#include "ZoneCull.h"
#include "Atmosphere.h"
#include "SkyFx.h"
#if defined(LIBRW) && defined(RW_D3D9)
#include "custompipes.h"
#endif

// Matches the sky reflection curve in ocean_PS.hlsl, so the sea reflects the sky that is drawn.
#define SKY_GRADIENT_EXPONENT (0.42f)

// Rain. Speeds are metres per second, distances metres, times seconds.
#define RAIN_FALL_SPEED (14.0f)
#define RAIN_WIND_SPEED (6.0f)		// horizontal drift per unit of CWeather::Wind
#define RAIN_WIND_DIR_X (-0.7071f)	// blows towards the north-west
#define RAIN_WIND_DIR_Y (0.7071f)
#define RAIN_MAX_STRETCH (1.85f)		// streaks lengthen with speed, up to this factor
#define RAIN_TILE_ASPECT (2.0f)		// texture tile height / width at rest
#define RAIN_SMOOTH_TIME (8.0f)		// CWeather::Rain steps between 0 and 0.5 at hour boundaries
#define RAIN_VELOCITY_SMOOTH_TIME (0.15f)
#define RAIN_TELEPORT_DISTANCE (60.0f)	// a larger camera move in one frame is a cut, not motion
#define RAIN_ROOF_HEIGHT (30.0f)
#define RAIN_ROOF_LEVEL (0.2f)		// near layers under cover
#define RAIN_ROOF_FADE_TIME (0.3f)
#define RAIN_NIGHT_LEVEL (0.30f)
#define RAIN_COLOUR_R (200)
#define RAIN_COLOUR_G (200)
#define RAIN_COLOUR_B (255)
#define RAIN_TEX_SIZE (256)
#define RAIN_TEX_STREAKS (72)

// Lightning. Lengths are fractions of the distance to the bolt.
#define BOLT_DISTANCE (0.62f)		// of the far clip, so the top of the bolt stays inside it
#define BOLT_TOP (0.84f)
#define BOLT_HALF_WIDTH (0.006f)
#define BOLT_COLOUR_R (190)
#define BOLT_COLOUR_G (205)
#define BOLT_COLOUR_B (255)

bool CSkyFx::Enable = true;
int32 CSkyFx::Quality = CSkyFx::QUALITY_AUTO;
float CSkyFx::SunHaloStrength = 0.35f;
bool CSkyFx::RainEnable = true;
float CSkyFx::RainStrength = 1.0f;
bool CSkyFx::ms_bSkyDrawn;

// Private generator: drawing must not advance the game's random sequence.
struct SkyRandom
{
	uint32 state;
	uint32 Bits(void) { state = state * 1664525U + 1013904223U; return state >> 8; }
	float Unit(void) { return Bits() * (1.0f / 16777216.0f); }
	int Below(int n) { return (int)(Bits() % (uint32)n); }
};

static bool
UseLowQuality(void)
{
#if defined(LIBRW) && defined(RW_D3D9)
	return CustomPipes::IsSkyLowQuality(CSkyFx::Quality);
#else
	return CSkyFx::Quality == CSkyFx::QUALITY_LOW;
#endif
}

/*
 * Lightning bolt
 */

enum {
	BOLT_MAIN_NODES = 14,
	BOLT_BRANCHES = 2,
	BOLT_BRANCH_NODES = 5,
	BOLT_SUBDIVISIONS = 3,
	BOLT_MAX_SEGMENTS = BOLT_SUBDIVISIONS * (BOLT_MAIN_NODES - 1 + BOLT_BRANCHES * (BOLT_BRANCH_NODES - 1)),
	BOLT_MAX_NODES = BOLT_MAX_SEGMENTS + 1 + BOLT_BRANCHES
};

static RwIm3DVertex s_aBoltVerts[BOLT_MAX_NODES * 3];
static RwImVertexIndex s_aBoltIndices[BOLT_MAX_SEGMENTS * 12];
static int s_nBoltVerts;
static int s_nBoltIndices;
static bool s_bBoltValid;
static uint32 s_uBoltStart;
static CVector s_vecBoltDir;

// A camera-facing strip with a bright centre line and dark edges, which reads as a soft line
// under additive blending.
static void
AddBoltStrip(const CVector *anchors, int count, const CVector &cam, float halfWidth, float brightness)
{
	// Preserve every fork joint. Small seeded bends keep the thinner branches
	// distinct from straight rain streaks for the duration of the burst.
	CVector points[(BOLT_MAIN_NODES - 1) * BOLT_SUBDIVISIONS + 1];
	SkyRandom detail = { CWeather::LightningStart * 747796405U + (uint32)s_nBoltVerts + 1U };
	int numPoints = 0;
	for(int i = 0; i < count - 1; i++){
		const CVector step = (anchors[i + 1] - anchors[i]) * (1.0f / BOLT_SUBDIVISIONS);
		CVector across = CrossProduct(step, anchors[i] - cam);
		if(across.MagnitudeSqr() > 0.000001f)
			across.Normalise();
		points[numPoints++] = anchors[i];
		for(int j = 1; j < BOLT_SUBDIVISIONS; j++)
			points[numPoints++] = anchors[i] + step * j + across * ((detail.Unit() - 0.5f) * halfWidth * 3.0f);
	}
	points[numPoints++] = anchors[count - 1];
	const int first = s_nBoltVerts;
	const uint8 r = (uint8)(BOLT_COLOUR_R * brightness);
	const uint8 g = (uint8)(BOLT_COLOUR_G * brightness);
	const uint8 b = (uint8)(BOLT_COLOUR_B * brightness);
	for(int i = 0; i < numPoints; i++){
		const CVector along = points[Min(i + 1, numPoints - 1)] - points[Max(i - 1, 0)];
		CVector side = CrossProduct(along, points[i] - cam);
		if(side.MagnitudeSqr() < 0.000001f)
			side = CVector(1.0f, 0.0f, 0.0f);
		side.Normalise();
		// Narrow the branches towards the tip without losing their roots.
		const float taper = count == BOLT_MAIN_NODES ? 1.0f : 1.0f - 0.65f * i / (numPoints - 1);
		side = side * (halfWidth * taper);
		const CVector left = points[i] - side;
		const CVector right = points[i] + side;
		RwIm3DVertex *v = &s_aBoltVerts[s_nBoltVerts];
		RwIm3DVertexSetPos(&v[0], left.x, left.y, left.z);
		RwIm3DVertexSetRGBA(&v[0], 0, 0, 0, 255);
		RwIm3DVertexSetPos(&v[1], points[i].x, points[i].y, points[i].z);
		RwIm3DVertexSetRGBA(&v[1], r, g, b, 255);
		RwIm3DVertexSetPos(&v[2], right.x, right.y, right.z);
		RwIm3DVertexSetRGBA(&v[2], 0, 0, 0, 255);
		for(int j = 0; j < 3; j++){
			RwIm3DVertexSetU(&v[j], 0.0f);
			RwIm3DVertexSetV(&v[j], 0.0f);
		}
		s_nBoltVerts += 3;
	}
	for(int i = 0; i < numPoints - 1; i++){
		const int a = first + i * 3;
		RwImVertexIndex *index = &s_aBoltIndices[s_nBoltIndices];
		index[0] = a;     index[1] = a + 3; index[2] = a + 1;
		index[3] = a + 1; index[4] = a + 3; index[5] = a + 4;
		index[6] = a + 1; index[7] = a + 4; index[8] = a + 2;
		index[9] = a + 2; index[10] = a + 4; index[11] = a + 5;
		s_nBoltIndices += 12;
	}
}

static void
BuildBolt(void)
{
	const CVector cam = TheCamera.GetPosition();
	// Seeded by the burst, so a bolt keeps its shape if it has to be rebuilt.
	SkyRandom rnd = { CWeather::LightningStart * 2654435761U + 12345U };
	const float azimuth = rnd.Unit() * TWOPI;
	const float dist = Clamp(CTimeCycle::GetFarClip() * BOLT_DISTANCE, 300.0f, 2500.0f);
	const CVector toward(Sin(azimuth), Cos(azimuth), 0.0f);
	const CVector side(toward.y, -toward.x, 0.0f);
	const CVector top = cam + toward * dist + CVector(0.0f, 0.0f, dist * BOLT_TOP);
	// Ends below ground level for a camera on the ground, so the bolt always reaches the skyline.
	const float bottomZ = Min(cam.z - dist * 0.05f, 12.0f);

	CVector trunk[BOLT_MAIN_NODES];
	float offset = 0.0f;
	for(int i = 0; i < BOLT_MAIN_NODES; i++){
		const float t = i / (float)(BOLT_MAIN_NODES - 1);
		trunk[i] = top + side * offset;
		trunk[i].z = top.z + (bottomZ - top.z) * t;
		// Clamp() is a macro that evaluates its argument more than once: draw the random step first.
		const float wander = offset + (rnd.Unit() - 0.5f) * dist * 0.07f;
		offset = Clamp(wander, -dist * 0.12f, dist * 0.12f);
	}

	s_nBoltVerts = 0;
	s_nBoltIndices = 0;
	AddBoltStrip(trunk, BOLT_MAIN_NODES, cam, dist * BOLT_HALF_WIDTH, 1.0f);
	for(int b = 0; b < BOLT_BRANCHES; b++){
		CVector branch[BOLT_BRANCH_NODES];
		const float sign = b == 0 ? -1.0f : 1.0f;
		branch[0] = trunk[3 + b * 3 + rnd.Below(3)];
		for(int i = 1; i < BOLT_BRANCH_NODES; i++){
			const float sideways = sign * dist * (0.03f + 0.04f * rnd.Unit());
			const float down = dist * (0.03f + 0.03f * rnd.Unit());
			branch[i] = branch[i - 1] + side * sideways - CVector(0.0f, 0.0f, down);
		}
		AddBoltStrip(branch, BOLT_BRANCH_NODES, cam, dist * BOLT_HALF_WIDTH * 0.72f, 0.76f);
	}

	// The sky brightens around the middle of the bolt.
	s_vecBoltDir = trunk[BOLT_MAIN_NODES / 2] - cam;
	s_vecBoltDir.Normalise();
	s_bBoltValid = true;
}

// Safe to call more than once per frame. The bolt belongs to the layered rain: with that
// switched off the sky keeps the vanilla full-screen flash.
static void
UpdateLightning(void)
{
	if(!CSkyFx::RainEnable || !CWeather::LightningBurst){
		s_bBoltValid = false;
		return;
	}
	if(!s_bBoltValid || s_uBoltStart != CWeather::LightningStart){
		s_uBoltStart = CWeather::LightningStart;
		BuildBolt();
	}
}

/*
 * Rain
 */

enum {
	RAIN_LAYERS = 3,
	RAIN_LAYERS_LOW = 2,
	RAIN_SEGMENTS = 16,
	RAIN_RINGS = 4,
	RAIN_VERTS_PER_LAYER = RAIN_RINGS * (RAIN_SEGMENTS + 1),
	RAIN_INDICES_PER_LAYER = (RAIN_RINGS - 1) * RAIN_SEGMENTS * 6
};

// Each layer is a tube around the camera, aligned with the rain's motion relative to the
// camera, with a cone at both ends so the streaks converge when looking along it. The
// cones fade to nothing before the texture gets squeezed enough to shimmer.
static const float s_aRainRadius[RAIN_LAYERS] = { 5.0f, 11.0f, 22.0f };
static const float s_aRainTileWidth[RAIN_LAYERS] = { 1.8f, 2.4f, 3.6f };
static const float s_aRainWeight[RAIN_LAYERS] = { 0.20f, 0.17f, 0.13f };
// Rings along the axis, in units of the layer radius.
static const float s_aRainRingAxial[RAIN_RINGS] = { -5.0f, -2.0f, 2.0f, 5.0f };
static const float s_aRainRingRadius[RAIN_RINGS] = { 0.3f, 1.0f, 1.0f, 0.3f };
static const float s_aRainRingLevel[RAIN_RINGS] = { 0.0f, 1.0f, 1.0f, 0.0f };

static RwIm3DVertex s_aRainVerts[RAIN_LAYERS * RAIN_VERTS_PER_LAYER];
static RwImVertexIndex s_aRainIndices[RAIN_LAYERS * RAIN_INDICES_PER_LAYER];
static bool s_bRainIndicesBuilt;
static float s_aRainPhase[RAIN_LAYERS];
static bool s_bRainPrimed;
static float s_fRainSmoothed;
static float s_fRainRoof = 1.0f;
static bool s_bRainCovered;
static CVector s_vecRainPrevCam;
static CVector s_vecRainCamVel;
static RwTexture *s_pRainTex;
static bool s_bRainTexFailed;

// Separate streaks that wrap in both directions. The vanilla raindrop4 texture is unbroken
// vertical lines, which show no motion when scrolled.
static RwTexture*
GetRainTexture(void)
{
	if(s_pRainTex)
		return s_pRainTex;
	if(s_bRainTexFailed)
		return gpRainDropTex;

	enum { TEX_SIZE = RAIN_TEX_SIZE, TEX_MASK = RAIN_TEX_SIZE - 1 };
	static uint8 lum[TEX_SIZE * TEX_SIZE];
	memset(lum, 0, sizeof(lum));
	SkyRandom rnd = { 0x5EED1234U };
	for(int i = 0; i < RAIN_TEX_STREAKS; i++){
		const int x = rnd.Below(TEX_SIZE);
		const int y0 = rnd.Below(TEX_SIZE);
		const int length = 24 + rnd.Below(67);
		const int peak = 90 + rnd.Below(166);
		for(int j = 0; j < length; j++){
			// brightest in the middle, 35% at both ends
			const float t = j / (float)(length - 1);
			const int value = (int)(peak * (0.35f + 0.65f * (1.0f - Abs(2.0f * t - 1.0f))));
			const int soft = value * 3 / 10;
			uint8 *row = &lum[((y0 + j) & TEX_MASK) * TEX_SIZE];
			if(row[x] < value) row[x] = value;
			if(row[(x + 1) & TEX_MASK] < soft) row[(x + 1) & TEX_MASK] = soft;
			if(row[(x - 1) & TEX_MASK] < soft) row[(x - 1) & TEX_MASK] = soft;
		}
	}

	RwRaster *raster = RwRasterCreate(TEX_SIZE, TEX_SIZE, 0, rwRASTERTYPETEXTURE | rwRASTERFORMAT8888);
	if(raster){
		uint8 *locked = RwRasterLock(raster, 0, rwRASTERLOCKWRITE);
		if(locked && (raster->stride == 0 || raster->stride >= TEX_SIZE * 4)){
			const int32 stride = raster->stride > 0 ? raster->stride : TEX_SIZE * 4;
			for(int y = 0; y < TEX_SIZE; y++){
				RwUInt32 *row = (RwUInt32*)(locked + y * stride);
				for(int x = 0; x < TEX_SIZE; x++){
					const RwUInt32 value = lum[y * TEX_SIZE + x];
					row[x] = value | (value << 8) | (value << 16) | 0xFF000000U;
				}
			}
			if(RwRasterUnlock(raster))
				s_pRainTex = RwTextureCreate(raster);
		}else if(locked)
			RwRasterUnlock(raster);
		if(s_pRainTex){
			RwTextureSetAddressing(s_pRainTex, rwTEXTUREADDRESSWRAP);
			RwTextureSetFilterMode(s_pRainTex, rwFILTERLINEAR);
		}else
			RwRasterDestroy(raster);
	}
	if(s_pRainTex == nil){
		s_bRainTexFailed = true;
		debug("SkyFx: cannot build the rain texture; using the vanilla streak texture.\n");
		return gpRainDropTex;
	}
	return s_pRainTex;
}

static void
BuildRainIndices(void)
{
	RwImVertexIndex *index = s_aRainIndices;
	for(int layer = 0; layer < RAIN_LAYERS; layer++)
		for(int ring = 0; ring < RAIN_RINGS - 1; ring++)
			for(int i = 0; i < RAIN_SEGMENTS; i++){
				const int a = layer * RAIN_VERTS_PER_LAYER + ring * (RAIN_SEGMENTS + 1) + i;
				const int c = a + RAIN_SEGMENTS + 1;
				index[0] = a;     index[1] = c; index[2] = a + 1;
				index[3] = a + 1; index[4] = c; index[5] = c + 1;
				index += 6;
			}
	s_bRainIndicesBuilt = true;
}

// Advances the smoothed state and returns the overall rain level for this frame.
static float
UpdateRain(const CVector &cam, float dt)
{
	const float target = Clamp(CWeather::Rain, 0.0f, 1.0f);
	if(!s_bRainPrimed){
		s_fRainSmoothed = target;
		s_vecRainCamVel = CVector(0.0f, 0.0f, 0.0f);
		s_fRainRoof = 1.0f;
		s_bRainCovered = false;
		s_bRainPrimed = true;
	}else if(dt > 0.0f){
		s_fRainSmoothed += (target - s_fRainSmoothed) * Min(1.0f, dt / RAIN_SMOOTH_TIME);
		const CVector move = cam - s_vecRainPrevCam;
		if(move.MagnitudeSqr() < SQR(RAIN_TELEPORT_DISTANCE)){
			const CVector velocity = move * (1.0f / dt);
			s_vecRainCamVel += (velocity - s_vecRainCamVel) * Min(1.0f, dt / RAIN_VELOCITY_SMOOTH_TIME);
		}
	}
	s_vecRainPrevCam = cam;

	// Fades in cull zones without rain, in cutscenes and when looking straight down, as vanilla does.
	const float zone = (64 - CTimeCycle::GetFogReduction()) / 64.0f;
	const float level = CSkyFx::RainStrength * Clamp(s_fRainSmoothed * 2.0f, 0.0f, 1.5f) * zone;

	if(level > 0.0f){
		// Thin out the near layers under a roof, bridge or awning.
		if((CTimer::GetFrameCounter() & 7) == 0){
			CColPoint point;
			CEntity *entity = nil;
			const CVector above(cam.x, cam.y, cam.z + RAIN_ROOF_HEIGHT);
			s_bRainCovered = CWorld::ProcessVerticalLine(above, cam.z + 0.6f, point, entity,
				true, false, false, false, true, false, nil);
		}
		const float roofTarget = s_bRainCovered ? RAIN_ROOF_LEVEL : 1.0f;
		s_fRainRoof += (roofTarget - s_fRainRoof) * Min(1.0f, dt / RAIN_ROOF_FADE_TIME);
	}
	return level;
}

static int
BuildRainLayers(const CVector &cam, float dt, float level)
{
	// Unlit rain would glow at night; follow the ambient light instead.
	const float ambient = (CTimeCycle::GetAmbientRed() + CTimeCycle::GetAmbientGreen() + CTimeCycle::GetAmbientBlue()) / 3.0f;
	const float light = CAtmosphere::GetLightningFlash() > 0.0f ? 0.74f :
	                    Clamp(RAIN_NIGHT_LEVEL + 1.6f * ambient, RAIN_NIGHT_LEVEL, 1.0f);

	// Motion of the rain as the camera sees it: falling, drifting with the wind, minus the camera's own motion.
	const float wind = RAIN_WIND_SPEED * CWeather::Wind;
	const CVector relative = CVector(RAIN_WIND_DIR_X * wind, RAIN_WIND_DIR_Y * wind, -RAIN_FALL_SPEED) - s_vecRainCamVel;
	float speed = relative.Magnitude();
	CVector axis(0.0f, 0.0f, -1.0f);
	if(speed > 1.0f)
		axis = relative * (1.0f / speed);
	else
		speed = 1.0f;
	const CVector reference = Abs(axis.y) < 0.9f ? CVector(0.0f, 1.0f, 0.0f) : CVector(1.0f, 0.0f, 0.0f);
	CVector e1 = CrossProduct(axis, reference);
	e1.Normalise();
	const CVector e2 = CrossProduct(axis, e1);
	// Keep walking-speed streaks unchanged. Above 1.5x, compress the
	// length smoothly and limit texture travel to avoid apparent reversal.
	const float ratio = Max(speed / RAIN_FALL_SPEED, 1.0f);
	const float excess = Max(ratio - 1.5f, 0.0f);
	const float range = RAIN_MAX_STRETCH - 1.5f;
	const float stretch = Min(ratio, 1.5f) + range * excess / (range + excess);
	const float speedFade = 1.0f - 0.32f * Clamp(excess / 5.0f, 0.0f, 1.0f);
	const float scrollSpeed = Min(speed, 2.0f * RAIN_FALL_SPEED * stretch);

	const int numLayers = UseLowQuality() ? RAIN_LAYERS_LOW : RAIN_LAYERS;
	RwIm3DVertex *vert = s_aRainVerts;
	for(int layer = 0; layer < numLayers; layer++){
		const float radius = s_aRainRadius[layer];
		const float tileHeight = s_aRainTileWidth[layer] * RAIN_TILE_ASPECT * stretch;
		// A whole number of tiles around the tube, so the seam does not show.
		const float tilesAround = (float)(int)(TWOPI * radius / s_aRainTileWidth[layer] + 0.5f);
		// Kept as a fraction of a tile: an integer shift is invisible with wrap addressing.
		s_aRainPhase[layer] += scrollSpeed * dt / tileHeight;
		s_aRainPhase[layer] -= (float)(int)s_aRainPhase[layer];
		const float layerLevel = level * light * speedFade * s_aRainWeight[layer] * (layer < 2 ? s_fRainRoof : 1.0f);

		for(int ring = 0; ring < RAIN_RINGS; ring++){
			const float along = s_aRainRingAxial[ring] * radius;
			const float ringRadius = s_aRainRingRadius[ring] * radius;
			const float bright = Min(layerLevel * s_aRainRingLevel[ring], 1.0f);
			const uint8 r = (uint8)(RAIN_COLOUR_R * bright);
			const uint8 g = (uint8)(RAIN_COLOUR_G * bright);
			const uint8 b = (uint8)(RAIN_COLOUR_B * bright);
			// The rain moves towards +axis, so its texture coordinate falls behind by the phase.
			const float v = along / tileHeight - s_aRainPhase[layer] + 0.37f * layer;
			const CVector centre = cam + axis * along;
			for(int i = 0; i <= RAIN_SEGMENTS; i++){
				const float angle = TWOPI * i / RAIN_SEGMENTS;
				const CVector pos = centre + (e1 * Cos(angle) + e2 * Sin(angle)) * ringRadius;
				RwIm3DVertexSetPos(vert, pos.x, pos.y, pos.z);
				RwIm3DVertexSetRGBA(vert, r, g, b, 255);
				RwIm3DVertexSetU(vert, tilesAround * i / RAIN_SEGMENTS + 0.21f * layer);
				RwIm3DVertexSetV(vert, v);
				vert++;
			}
		}
	}
	return numLayers;
}

bool
CSkyFx::RenderRain(void)
{
	UpdateLightning();
	if(!RainEnable)
		return false;
	// Vanilla draws no rain while the game code is paused.
	if(CTimer::GetIsCodePaused())
		return true;

	const CVector cam = TheCamera.GetPosition();
	const float dt = CTimer::GetIsPaused() ? 0.0f : Clamp(CTimer::GetTimeStepInSeconds(), 0.0f, 0.1f);
	const float level = UpdateRain(cam, dt);
	const bool drawRain = level >= 0.01f;
	const bool drawBolt = s_bBoltValid && s_nBoltIndices > 0 && CAtmosphere::GetLightningFlash() > 0.0f;
	if(!drawRain && !drawBolt)
		return true;

	PUSH_RENDERGROUP("CSkyFx::RenderRain");

	void *prevZTest = nil;
	void *prevZWrite = nil;
	void *prevVtxAlpha = nil;
	void *prevFogEnable = nil;
	void *prevTexRaster = nil;
	void *prevTexAddress = nil;
	void *prevSrcBlend = nil;
	void *prevDestBlend = nil;
	void *prevCullMode = nil;
	RwRenderStateGet(rwRENDERSTATEZTESTENABLE, &prevZTest);
	RwRenderStateGet(rwRENDERSTATEZWRITEENABLE, &prevZWrite);
	RwRenderStateGet(rwRENDERSTATEVERTEXALPHAENABLE, &prevVtxAlpha);
	RwRenderStateGet(rwRENDERSTATEFOGENABLE, &prevFogEnable);
	RwRenderStateGet(rwRENDERSTATETEXTURERASTER, &prevTexRaster);
	RwRenderStateGet(rwRENDERSTATETEXTUREADDRESS, &prevTexAddress);
	RwRenderStateGet(rwRENDERSTATESRCBLEND, &prevSrcBlend);
	RwRenderStateGet(rwRENDERSTATEDESTBLEND, &prevDestBlend);
	RwRenderStateGet(rwRENDERSTATECULLMODE, &prevCullMode);

	// Additive and depth-tested, like the vanilla streaks: walls hide the rain behind them.
	RwRenderStateSet(rwRENDERSTATEZTESTENABLE, (void*)TRUE);
	RwRenderStateSet(rwRENDERSTATEZWRITEENABLE, (void*)FALSE);
	RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, (void*)TRUE);
	RwRenderStateSet(rwRENDERSTATEFOGENABLE, (void*)FALSE);
	RwRenderStateSet(rwRENDERSTATESRCBLEND, (void*)rwBLENDONE);
	RwRenderStateSet(rwRENDERSTATEDESTBLEND, (void*)rwBLENDONE);
	RwRenderStateSet(rwRENDERSTATECULLMODE, (void*)rwCULLMODECULLNONE);

	if(drawBolt){
		RwRenderStateSet(rwRENDERSTATETEXTURERASTER, nil);
		if(RwIm3DTransform(s_aBoltVerts, s_nBoltVerts, nil, 0)){
			RwIm3DRenderIndexedPrimitive(rwPRIMTYPETRILIST, s_aBoltIndices, s_nBoltIndices);
			RwIm3DEnd();
		}
	}

	if(drawRain){
		if(!s_bRainIndicesBuilt)
			BuildRainIndices();
		const int numLayers = BuildRainLayers(cam, dt, level);
		RwTexture *texture = GetRainTexture();
		RwRenderStateSet(rwRENDERSTATETEXTURERASTER, texture ? RwTextureGetRaster(texture) : nil);
		RwRenderStateSet(rwRENDERSTATETEXTUREADDRESS, (void*)rwTEXTUREADDRESSWRAP);
		if(texture && RwIm3DTransform(s_aRainVerts, numLayers * RAIN_VERTS_PER_LAYER, nil, rwIM3D_VERTEXUV)){
			RwIm3DRenderIndexedPrimitive(rwPRIMTYPETRILIST, s_aRainIndices, numLayers * RAIN_INDICES_PER_LAYER);
			RwIm3DEnd();
		}
	}

	RwRenderStateSet(rwRENDERSTATEZTESTENABLE, prevZTest);
	RwRenderStateSet(rwRENDERSTATEZWRITEENABLE, prevZWrite);
	RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, prevVtxAlpha);
	RwRenderStateSet(rwRENDERSTATEFOGENABLE, prevFogEnable);
	RwRenderStateSet(rwRENDERSTATETEXTURERASTER, prevTexRaster);
	RwRenderStateSet(rwRENDERSTATETEXTUREADDRESS, prevTexAddress);
	RwRenderStateSet(rwRENDERSTATESRCBLEND, prevSrcBlend);
	RwRenderStateSet(rwRENDERSTATEDESTBLEND, prevDestBlend);
	RwRenderStateSet(rwRENDERSTATECULLMODE, prevCullMode);

	POP_RENDERGROUP();
	return true;
}

/*
 * Sky
 */

void
CSkyFx::Shutdown(void)
{
#if defined(LIBRW) && defined(RW_D3D9)
	CustomPipes::DestroySkyResources();
#endif
	if(s_pRainTex){
		RwTextureDestroy(s_pRainTex);
		s_pRainTex = nil;
	}
	s_bRainTexFailed = false;
	s_bRainPrimed = false;
	s_bBoltValid = false;
	ms_bSkyDrawn = false;
}

bool
CSkyFx::RenderSky(void)
{
	ms_bSkyDrawn = false;
	// First thing in the frame, so the sky and the bolt drawn later agree on where the lightning is.
	UpdateLightning();
#if defined(LIBRW) && defined(RW_D3D9)
	if(!Enable || gbShowCollisionPolys || Scene.camera == nil)
		return false;
	const RwV2d *view = RwCameraGetViewWindow(Scene.camera);
	if(view == nil || !(view->x > 0.0f && view->y > 0.0f))
		return false;

	// Screen-space basis in world coordinates. Built from forward and up so it does not
	// depend on the handedness of the camera matrix's own right vector.
	CVector forward = TheCamera.GetForward();
	CVector right = CrossProduct(forward, TheCamera.GetUp());
	if(forward.MagnitudeSqr() < 0.0001f || right.MagnitudeSqr() < 0.0001f)
		return false;
	forward.Normalise();
	right.Normalise();
	const CVector up = CrossProduct(right, forward);

	// Closed interiors take their sky colours from the timecycle but have no sun or stars.
	const bool outside = CGame::CanSeeOutSideFromCurrArea();
	const CVector &sun = CTimeCycle::GetSunDirection();

	CustomPipes::SkyDomeParams params;
	params.right[0] = right.x * view->x;
	params.right[1] = right.y * view->x;
	params.right[2] = right.z * view->x;
	params.up[0] = up.x * view->y;
	params.up[1] = up.y * view->y;
	params.up[2] = up.z * view->y;
	params.forward[0] = forward.x;
	params.forward[1] = forward.y;
	params.forward[2] = forward.z;
	params.zenith[0] = CTimeCycle::GetSkyTopRed() / 255.0f;
	params.zenith[1] = CTimeCycle::GetSkyTopGreen() / 255.0f;
	params.zenith[2] = CTimeCycle::GetSkyTopBlue() / 255.0f;
	params.gradientExp = SKY_GRADIENT_EXPONENT;
	params.horizon[0] = CTimeCycle::GetSkyBottomRed() / 255.0f;
	params.horizon[1] = CTimeCycle::GetSkyBottomGreen() / 255.0f;
	params.horizon[2] = CTimeCycle::GetSkyBottomBlue() / 255.0f;
	params.overcast = CAtmosphere::GetOvercast();
	// The scene fog colour set by DefinedState(), so distant geometry meets the sky without a seam.
	params.fog[0] = CTimeCycle::GetFogRed() / 255.0f;
	params.fog[1] = CTimeCycle::GetFogGreen() / 255.0f;
	params.fog[2] = CTimeCycle::GetFogBlue() / 255.0f;
	params.fogBlend = CAtmosphere::GetSkyFogBlend();
	params.sunDir[0] = sun.x;
	params.sunDir[1] = sun.y;
	params.sunDir[2] = sun.z;
	params.sunVis = outside ? CAtmosphere::GetSunHorizonVisibility() * CAtmosphere::GetSunVisibility() : 0.0f;
	params.sunHalo[0] = CTimeCycle::GetSunCoronaRed() / 255.0f;
	params.sunHalo[1] = CTimeCycle::GetSunCoronaGreen() / 255.0f;
	params.sunHalo[2] = CTimeCycle::GetSunCoronaBlue() / 255.0f;
	params.haloStrength = SunHaloStrength;
	params.starIntensity = outside ? CAtmosphere::GetStarIntensity() : 0.0f;
	params.flash = CAtmosphere::GetLightningFlash();
	// With a bolt the flash is strongest around it; without one the whole sky flashes as in vanilla.
	params.flashDir[0] = s_bBoltValid ? s_vecBoltDir.x : 0.0f;
	params.flashDir[1] = s_bBoltValid ? s_vecBoltDir.y : 0.0f;
	params.flashDir[2] = s_bBoltValid ? s_vecBoltDir.z : 0.0f;
	params.flashDir[3] = s_bBoltValid ? 1.0f : 0.0f;

	void *prevZTest = nil;
	void *prevZWrite = nil;
	void *prevVtxAlpha = nil;
	void *prevCullMode = nil;
	RwRenderStateGet(rwRENDERSTATEZTESTENABLE, &prevZTest);
	RwRenderStateGet(rwRENDERSTATEZWRITEENABLE, &prevZWrite);
	RwRenderStateGet(rwRENDERSTATEVERTEXALPHAENABLE, &prevVtxAlpha);
	RwRenderStateGet(rwRENDERSTATECULLMODE, &prevCullMode);

	RwRenderStateSet(rwRENDERSTATEZTESTENABLE, (void*)FALSE);
	RwRenderStateSet(rwRENDERSTATEZWRITEENABLE, (void*)FALSE);
	RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, (void*)FALSE);
	RwRenderStateSet(rwRENDERSTATECULLMODE, (void*)rwCULLMODECULLNONE);

	ms_bSkyDrawn = CustomPipes::RenderSkyDome(params, Quality);

	RwRenderStateSet(rwRENDERSTATEZTESTENABLE, prevZTest);
	RwRenderStateSet(rwRENDERSTATEZWRITEENABLE, prevZWrite);
	RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, prevVtxAlpha);
	RwRenderStateSet(rwRENDERSTATECULLMODE, prevCullMode);
#endif
	return ms_bSkyDrawn;
}

#endif

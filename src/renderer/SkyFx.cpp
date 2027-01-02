#include "common.h"

#ifdef ACE_SKY_WEATHER
#include "main.h"
#include "Camera.h"
#include "CutsceneMgr.h"
#include "Game.h"
#include "PlayerPed.h"
#include "Renderer.h"
#include "Replay.h"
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
#define RAIN_SMOOTH_TIME (8.0f)		// CWeather::Rain steps between 0 and 0.5 at hour boundaries
#define RAIN_VELOCITY_SMOOTH_TIME (0.15f)
#define RAIN_TELEPORT_DISTANCE (60.0f)	// a larger camera move in one frame is a cut, not motion
#define RAIN_ROOF_HEIGHT (30.0f)
#define RAIN_ROOF_LEVEL (0.2f)		// near box under cover
#define RAIN_ROOF_FADE_TIME (0.3f)
#define RAIN_NIGHT_LEVEL (0.30f)
#define RAIN_COLOUR_R (200)
#define RAIN_COLOUR_G (200)
#define RAIN_COLOUR_B (255)
#define RAIN_TEX_WIDTH (32)
#define RAIN_TEX_HEIGHT (64)

// Lightning. Lengths are fractions of the distance to the bolt.
#define BOLT_DISTANCE (0.62f)		// of the far clip, so the top of the bolt stays inside it
#define BOLT_TOP (0.84f)
#define BOLT_HALF_WIDTH (0.006f)
#define BOLT_COLOUR_R (190)
#define BOLT_COLOUR_G (205)
#define BOLT_COLOUR_B (255)

// Cloud layer. Distances are metres, times seconds.
#define CLOUD_ALTITUDE (900.0f)
#define CLOUD_FADE_START (600.0f)	// camera altitude where the layer starts to fade out
#define CLOUD_FADE_END (850.0f)		// and where it is gone: from close by, a flat layer gives itself away
#define CLOUD_TILE_SIZE (6000.0f)	// world size of one repeat of the noise texture
#define CLOUD_FADE_DISTANCE (9000.0f)
#define CLOUD_LOW_WEIGHT (0.65f)	// share of the large shapes in the combined noise; sky_PS.hlsl uses the same
#define CLOUD_MID_SCALE (3.7f)		// the detail repeats this many times per tile; sky_PS.hlsl uses the same
#define CLOUD_MID_SHIFT (0.37f)
#define CLOUD_OFFSET_WRAP (60000.0f)	// 10 tiles, a whole number of repeats at both noise scales
#define CLOUD_COVER_FAIR (0.35f)
#define CLOUD_COVER_EXTRA_SUNNY (0.15f)
#define CLOUD_COVER_OVERCAST (0.98f)
#define CLOUD_SOFT_FAIR (0.24f)		// width of the cloud edge, in noise units
#define CLOUD_SOFT_OVERCAST (0.32f)
#define CLOUD_OPACITY_FAIR (0.72f)	// lets some sky bleed through, close to vanilla fluffy clouds
#define CLOUD_OPACITY_OVERCAST (0.92f)
#define CLOUD_THICK_DARKEN_FAIR (0.14f)
#define CLOUD_THICK_DARKEN_OVERCAST (0.30f)	// thick cloud is darker underneath
#define CLOUD_BRIGHT_CAP (0.82f)	// headroom for bright sunny clouds under VC's colour filter
#define CLOUD_FLAT_SHADE (0.75f)	// underside cool-gray shading when timecyc top/bottom match
#define CLOUD_SMOOTH_TIME (20.0f)	// CWeather::CloudCoverage can step from 0 to 1 at an hour boundary
#define CLOUD_DRIFT_SPEED (6.0f)
#define CLOUD_DRIFT_WIND (10.0f)	// extra drift per unit of CWeather::Wind
#define CLOUD_SUN_BLOCK (0.85f)		// share of sunlight lost when cloud fully covers the sun
#define CLOUD_SUN_SMOOTH_TIME (1.0f)

bool CSkyFx::Enable = true;
int32 CSkyFx::Quality = CSkyFx::QUALITY_AUTO;
float CSkyFx::SunHaloStrength = 0.35f;
bool CSkyFx::RainEnable = true;
float CSkyFx::RainStrength = 1.0f;
bool CSkyFx::CloudEnable = true;
float CSkyFx::CloudAmount = 1.0f;
bool CSkyFx::ms_bSkyDrawn;
bool CSkyFx::ms_bCloudLayerDrawn;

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
	RAIN_BOXES = 2,
	RAIN_NEAR_DROPS = 640,
	RAIN_MID_DROPS = 560,
	RAIN_MAX_DROPS = RAIN_NEAR_DROPS + RAIN_MID_DROPS,
	RAIN_BATCH_DROPS = 512,
	RAIN_BATCH_VERTS = RAIN_BATCH_DROPS * 4,
	RAIN_BATCH_INDICES = RAIN_BATCH_DROPS * 6
};

struct RainBoxConfig
{
	int offset;
	int countHigh;
	int countLow;
	float halfX, halfY, halfZ;
	float baseWidth;	// half-width of the quad in metres
	float baseLen;		// full streak length at rest in metres
	float bright;
	bool affectedByRoof;
};

// bright is a number to tune in the game; the two below are a first setting.
static constexpr RainBoxConfig s_aRainBoxes[RAIN_BOXES] = {
	// Near box right around the camera and player: crisp streaks, dims under roofs.
	{ 0, RAIN_NEAR_DROPS, 360, 10.0f, 10.0f, 8.0f, 0.018f, 0.90f, 1.0f, true },
	// Mid box filling streets and skyline; stays bright outside when player is under cover.
	{ RAIN_NEAR_DROPS, RAIN_MID_DROPS, 280, 24.0f, 24.0f, 15.0f, 0.036f, 1.45f, 0.6f, false }
};
// A row that is one value short puts its last value into the field before and compiles.
static_assert(s_aRainBoxes[0].bright > 0.0f && s_aRainBoxes[0].affectedByRoof &&
              s_aRainBoxes[1].bright > 0.0f && !s_aRainBoxes[1].affectedByRoof,
              "every rain box gives its brightness and whether a roof dims it");

struct RainDrop
{
	CVector pos;
	float speedScale;
	float lenScale;
	float alpha;
};

static RainDrop s_aRainDrops[RAIN_MAX_DROPS];
static bool s_bRainDropsSeeded;
static RwIm3DVertex s_aRainVerts[RAIN_BATCH_VERTS];
static RwImVertexIndex s_aRainIndices[RAIN_BATCH_INDICES];
static bool s_bRainIndicesBuilt;
static bool s_bRainPrimed;
static float s_fRainSmoothed;
static float s_fRainRoof = 1.0f;
static bool s_bRainCovered;
static bool s_bRoofCheckPending;
static uint32 s_nRoofCheckMs;
static CVector s_vecRainPrevCam;
static CVector s_vecRainCamVel;
static RwTexture *s_pRainTex;
static bool s_bRainTexFailed;

// Soft single raindrop streak that fades to zero on all four borders so clamped quads never
// show hard edges or tiling seams.
static RwTexture*
GetRainTexture(void)
{
	if(s_pRainTex)
		return s_pRainTex;
	if(s_bRainTexFailed)
		return gpRainDropTex;

	RwRaster *raster = RwRasterCreate(RAIN_TEX_WIDTH, RAIN_TEX_HEIGHT, 0, rwRASTERTYPETEXTURE | rwRASTERFORMAT8888);
	if(raster){
		uint8 *locked = RwRasterLock(raster, 0, rwRASTERLOCKWRITE);
		if(locked && (raster->stride == 0 || raster->stride >= RAIN_TEX_WIDTH * 4)){
			const int32 stride = raster->stride > 0 ? raster->stride : RAIN_TEX_WIDTH * 4;
			for(int y = 0; y < RAIN_TEX_HEIGHT; y++){
				const float v = (y + 0.5f) / (float)RAIN_TEX_HEIGHT;
				float along;
				if(v < 0.72f){
					const float t = v / 0.72f;
					along = t * (0.4f + 0.6f * t);
				}else{
					const float t = (1.0f - v) / 0.28f;
					along = t * t;
				}
				RwUInt32 *row = (RwUInt32*)(locked + y * stride);
				for(int x = 0; x < RAIN_TEX_WIDTH; x++){
					const float u = (x + 0.5f) / (float)RAIN_TEX_WIDTH;
					const float nx = 2.0f * u - 1.0f;
					float across = Max(0.0f, 1.0f - nx * nx);
					across *= across;
					const int val = Clamp((int)(255.0f * along * across + 0.5f), 0, 255);
					const RwUInt32 c = (RwUInt32)val;
					row[x] = c | (c << 8) | (c << 16) | 0xFF000000U;
				}
			}
			if(RwRasterUnlock(raster))
				s_pRainTex = RwTextureCreate(raster);
		}else if(locked)
			RwRasterUnlock(raster);
		if(s_pRainTex){
			RwTextureSetAddressing(s_pRainTex, rwTEXTUREADDRESSCLAMP);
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
	for(int i = 0; i < RAIN_BATCH_DROPS; i++){
		const RwImVertexIndex base = (RwImVertexIndex)(i * 4);
		index[0] = base + 0; index[1] = base + 1; index[2] = base + 2;
		index[3] = base + 1; index[4] = base + 3; index[5] = base + 2;
		index += 6;
	}
	s_bRainIndicesBuilt = true;
}

static float
WrapRainOffset(float delta, float half)
{
	const float span = 2.0f * half;
	delta = fmodf(delta + half, span);
	if(delta < 0.0f)
		delta += span;
	return delta - half;
}

static void
SeedRainDrops(const CVector &cam)
{
	SkyRandom rnd = { 0x5EED1234U };
	for(int b = 0; b < RAIN_BOXES; b++){
		const RainBoxConfig &box = s_aRainBoxes[b];
		for(int i = 0; i < box.countHigh; i++){
			RainDrop &drop = s_aRainDrops[box.offset + i];
			drop.pos.x = cam.x + (rnd.Unit() * 2.0f - 1.0f) * box.halfX;
			drop.pos.y = cam.y + (rnd.Unit() * 2.0f - 1.0f) * box.halfY;
			drop.pos.z = cam.z + (rnd.Unit() * 2.0f - 1.0f) * box.halfZ;
			drop.speedScale = 0.80f + 0.45f * rnd.Unit();
			drop.lenScale = 0.75f + 0.50f * rnd.Unit();
			drop.alpha = 0.50f + 0.50f * rnd.Unit();
		}
	}
	s_bRainDropsSeeded = true;
}

// True while the camera travels with the player, which makes the player's velocity the
// observer's. Not so in a replay, with a remote-controlled car, or with a scripted, cinematic,
// free or debug camera: there the camera's own movement is what the eye sees.
static bool
RainFollowsPlayer(void)
{
	if(CCutsceneMgr::IsRunning() || CReplay::IsPlayingBack() || FindPlayerPed() == nil)
		return false;
	if(CWorld::Players[CWorld::PlayerInFocus].IsPlayerInRemoteMode())
		return false;
	return TheCamera.WhoIsInControlOfTheCamera == CAMCONTROL_GAME && TheCamera.m_bLookingAtPlayer &&
		!TheCamera.WorldViewerBeingUsed && TheCamera.Cams[TheCamera.ActiveCam].Mode != CCam::MODE_DEBUG;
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
		s_bRoofCheckPending = true;
		s_bRainPrimed = true;
	}else if(dt > 0.0f){
		s_fRainSmoothed += (target - s_fRainSmoothed) * Min(1.0f, dt / RAIN_SMOOTH_TIME);
		// Use the player's velocity in gameplay so orbiting the camera with the mouse does not tilt the rain.
		CVector observerVel(0.0f, 0.0f, 0.0f);
		if(RainFollowsPlayer())
			observerVel = FindPlayerSpeed() * 50.0f;
		else{
			const CVector move = cam - s_vecRainPrevCam;
			if(move.MagnitudeSqr() < SQR(RAIN_TELEPORT_DISTANCE))
				observerVel = move * (1.0f / dt);
		}
		const float obsSpeed = observerVel.Magnitude();
		if(obsSpeed > 45.0f)
			observerVel *= 45.0f / obsSpeed;
		s_vecRainCamVel += (observerVel - s_vecRainCamVel) * Min(1.0f, dt / RAIN_VELOCITY_SMOOTH_TIME);
	}
	s_vecRainPrevCam = cam;

	if(!s_bRainDropsSeeded)
		SeedRainDrops(cam);

	// Fades in cull zones without rain, in cutscenes and when looking straight down, as vanilla does.
	const float zone = (64 - CTimeCycle::GetFogReduction()) / 64.0f;
	const float level = CSkyFx::RainStrength * Clamp(s_fRainSmoothed * 2.0f, 0.0f, 1.5f) * zone;

	if(level > 0.0f){
		// Thin out the near box under a roof, bridge or awning.
		// Sample at 20 Hz in game time. Skip missed samples, but keep the fractional interval.
		const uint32 now = CTimer::GetTimeInMilliseconds();
		const uint32 interval = 50;
		const uint32 elapsed = now - s_nRoofCheckMs;
		if(s_bRoofCheckPending || now < s_nRoofCheckMs || elapsed >= interval){
			s_nRoofCheckMs = s_bRoofCheckPending || now < s_nRoofCheckMs ? now : now - elapsed % interval;
			s_bRoofCheckPending = false;
			CColPoint point;
			CEntity *entity = nil;
			const CVector above(cam.x, cam.y, cam.z + RAIN_ROOF_HEIGHT);
			s_bRainCovered = CWorld::ProcessVerticalLine(above, cam.z + 0.6f, point, entity,
				true, false, false, false, true, false, nil);
		}
		const float roofTarget = s_bRainCovered ? RAIN_ROOF_LEVEL : 1.0f;
		s_fRainRoof += (roofTarget - s_fRainRoof) * Min(1.0f, dt / RAIN_ROOF_FADE_TIME);
	}else{
		s_bRoofCheckPending = true;
	}
	return level;
}

static void
FlushRainBatch(int batchDrops)
{
	if(batchDrops <= 0)
		return;
	if(RwIm3DTransform(s_aRainVerts, batchDrops * 4, nil, rwIM3D_VERTEXUV)){
		RwIm3DRenderIndexedPrimitive(rwPRIMTYPETRILIST, s_aRainIndices, batchDrops * 6);
		RwIm3DEnd();
	}
}

static void
RenderRainDrops(const CVector &cam, float dt, float level)
{
	// Unlit rain would glow at night; follow the ambient light instead.
	const float ambient = (CTimeCycle::GetAmbientRed() + CTimeCycle::GetAmbientGreen() + CTimeCycle::GetAmbientBlue()) / 3.0f;
	const float light = CAtmosphere::GetLightningFlash() > 0.0f ? 0.74f :
	                    Clamp(RAIN_NIGHT_LEVEL + 1.6f * ambient, RAIN_NIGHT_LEVEL, 1.0f);

	const float wind = RAIN_WIND_SPEED * CWeather::Wind;
	const float windX = RAIN_WIND_DIR_X * wind;
	const float windY = RAIN_WIND_DIR_Y * wind;

	const CVector camFwd = TheCamera.GetForward();
	const CVector camRight = TheCamera.GetRight();
	const CVector camUp = TheCamera.GetUp();
	const bool low = UseLowQuality();

	int batchDrops = 0;
	RwIm3DVertex *vert = s_aRainVerts;

	for(int b = 0; b < RAIN_BOXES; b++){
		const RainBoxConfig &box = s_aRainBoxes[b];
		const int count = low ? box.countLow : box.countHigh;
		const float boxBright = level * light * box.bright * (box.affectedByRoof ? s_fRainRoof : 1.0f);
		if(boxBright <= 0.004f)
			continue;

		for(int i = 0; i < count; i++){
			RainDrop &drop = s_aRainDrops[box.offset + i];
			const CVector fallVel(windX, windY, -RAIN_FALL_SPEED * drop.speedScale);
			if(dt > 0.0f)
				drop.pos += fallVel * dt;

			CVector toDrop;
			toDrop.x = WrapRainOffset(drop.pos.x - cam.x, box.halfX);
			toDrop.y = WrapRainOffset(drop.pos.y - cam.y, box.halfY);
			toDrop.z = WrapRainOffset(drop.pos.z - cam.z, box.halfZ);
			drop.pos = cam + toDrop;

			// Quick cull behind the camera (with margin exceeding max mid-box streak half-length).
			if(DotProduct(toDrop, camFwd) < -2.5f)
				continue;

			const float distSq = toDrop.MagnitudeSqr();
			if(distSq < SQR(0.35f))
				continue;
			const float dist = sqrtf(distSq);

			const float edge = Max(Max(Abs(toDrop.x) / box.halfX, Abs(toDrop.y) / box.halfY), Abs(toDrop.z) / box.halfZ);
			const float edgeFade = Clamp((1.0f - edge) / 0.35f, 0.0f, 1.0f);
			const float nearFade = Clamp((dist - 0.35f) / 1.5f, 0.0f, 1.0f);
			const float bright = Min(boxBright * drop.alpha * edgeFade * nearFade, 1.0f);
			if(bright < 0.008f)
				continue;

			const CVector relVel = fallVel - s_vecRainCamVel;
			float relSpeed = relVel.Magnitude();
			const CVector dir = relSpeed > 0.5f ? relVel * (1.0f / relSpeed) : CVector(0.0f, 0.0f, -1.0f);
			const CVector viewDir = toDrop * (1.0f / dist);
			CVector side = CrossProduct(dir, viewDir);
			const float sinA = side.Magnitude();
			CVector screenUp;
			if(sinA > 0.001f){
				side *= (1.0f / sinA);
				screenUp = CrossProduct(viewDir, side);
			}else{
				// Looking straight along the rain direction: draw a soft round droplet with no hole or flip.
				side = camRight;
				screenUp = camUp;
			}

			const float stretch = Clamp(relSpeed / RAIN_FALL_SPEED, 0.8f, 2.2f);
			const float halfW = Max(box.baseWidth, dist * 0.0022f);
			const float halfWidth = halfW * (1.0f + 0.35f * (1.0f - sinA));
			const float halfLen = Max(0.5f * box.baseLen * drop.lenScale * stretch * sinA, halfW * 1.4f);

			const CVector tail = drop.pos - screenUp * halfLen;
			const CVector head = drop.pos + screenUp * halfLen;
			const CVector sw = side * halfWidth;

			const uint8 r = (uint8)(RAIN_COLOUR_R * bright);
			const uint8 g = (uint8)(RAIN_COLOUR_G * bright);
			const uint8 bl = (uint8)(RAIN_COLOUR_B * bright);

			RwIm3DVertexSetPos(vert + 0, tail.x - sw.x, tail.y - sw.y, tail.z - sw.z);
			RwIm3DVertexSetRGBA(vert + 0, r, g, bl, 255);
			RwIm3DVertexSetU(vert + 0, 0.0f);
			RwIm3DVertexSetV(vert + 0, 0.0f);

			RwIm3DVertexSetPos(vert + 1, tail.x + sw.x, tail.y + sw.y, tail.z + sw.z);
			RwIm3DVertexSetRGBA(vert + 1, r, g, bl, 255);
			RwIm3DVertexSetU(vert + 1, 1.0f);
			RwIm3DVertexSetV(vert + 1, 0.0f);

			RwIm3DVertexSetPos(vert + 2, head.x - sw.x, head.y - sw.y, head.z - sw.z);
			RwIm3DVertexSetRGBA(vert + 2, r, g, bl, 255);
			RwIm3DVertexSetU(vert + 2, 0.0f);
			RwIm3DVertexSetV(vert + 2, 1.0f);

			RwIm3DVertexSetPos(vert + 3, head.x + sw.x, head.y + sw.y, head.z + sw.z);
			RwIm3DVertexSetRGBA(vert + 3, r, g, bl, 255);
			RwIm3DVertexSetU(vert + 3, 1.0f);
			RwIm3DVertexSetV(vert + 3, 1.0f);

			vert += 4;
			batchDrops++;
			if(batchDrops == RAIN_BATCH_DROPS){
				FlushRainBatch(batchDrops);
				batchDrops = 0;
				vert = s_aRainVerts;
			}
		}
	}
	FlushRainBatch(batchDrops);
}

void
CSkyFx::SnapRain(void)
{
	s_fRainSmoothed = Clamp(CWeather::Rain, 0.0f, 1.0f);
}

void
CSkyFx::ResetRain(void)
{
	// The next frame takes the rain level, the observer and the cover as the session then has them.
	s_bRainPrimed = false;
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
		RwTexture *texture = GetRainTexture();
		RwRenderStateSet(rwRENDERSTATETEXTURERASTER, texture ? RwTextureGetRaster(texture) : nil);
		RwRenderStateSet(rwRENDERSTATETEXTUREADDRESS, (void*)rwTEXTUREADDRESSCLAMP);
		if(texture)
			RenderRainDrops(cam, dt, level);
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
 * Cloud layer
 */

#if defined(LIBRW) && defined(RW_D3D9)

enum {
	CLOUD_TEX_SIZE = 256,
	CLOUD_TEX_MASK = CLOUD_TEX_SIZE - 1,
	CLOUD_TEX_TEXELS = CLOUD_TEX_SIZE * CLOUD_TEX_SIZE,
	CLOUD_HISTOGRAM_BINS = 4096
};

// The two noise channels stay in memory: the sun's visibility is worked out on the CPU
// from the same data the shader samples.
static uint8 s_aCloudLow[CLOUD_TEX_TEXELS];
static uint8 s_aCloudMid[CLOUD_TEX_TEXELS];
static RwTexture *s_pCloudTex;
static bool s_bCloudTexFailed;
static bool s_bCloudPrimed;
static float s_fCloudCover;
static float s_fCloudDeck;
static float s_fCloudSunVis = 1.0f;
static float s_fCloudOffsetX;
static float s_fCloudOffsetY;

static float
SkySmoothStep(float edge0, float edge1, float x)
{
	const float t = Clamp((x - edge0) / (edge1 - edge0), 0.0f, 1.0f);
	return t * t * (3.0f - 2.0f * t);
}

static float
CloudLattice(int x, int y, int period, uint32 seed)
{
	uint32 h = (uint32)(x % period) * 374761393U + (uint32)(y % period) * 668265263U + seed * 2246822519U;
	h = (h ^ (h >> 13)) * 1274126177U;
	h ^= h >> 16;
	return (h & 0xFFFFFF) * (1.0f / 16777216.0f);
}

// Value noise that repeats after `period` cells. u and v are in 0..1.
static float
CloudTileNoise(float u, float v, int period, uint32 seed)
{
	const float x = u * period;
	const float y = v * period;
	const int x0 = (int)x;
	const int y0 = (int)y;
	float fx = x - x0;
	float fy = y - y0;
	fx = fx * fx * (3.0f - 2.0f * fx);
	fy = fy * fy * (3.0f - 2.0f * fy);
	const float a = CloudLattice(x0, y0, period, seed);
	const float b = CloudLattice(x0 + 1, y0, period, seed);
	const float c = CloudLattice(x0, y0 + 1, period, seed);
	const float d = CloudLattice(x0 + 1, y0 + 1, period, seed);
	const float row0 = a + (b - a) * fx;
	const float row1 = c + (d - c) * fx;
	return row0 + (row1 - row0) * fy;
}

// Fractal noise, then spread evenly over 0..255. With every value equally common, the
// share of sky a threshold covers can be calculated instead of tuned by eye.
static void
BuildCloudChannel(uint8 *out, uint32 seed, int octaves)
{
	static float value[CLOUD_TEX_TEXELS];
	static uint32 histogram[CLOUD_HISTOGRAM_BINS];
	static uint8 remap[CLOUD_HISTOGRAM_BINS];

	float total = 0.0f;
	float amplitude = 1.0f;
	for(int i = 0; i < octaves; i++){
		total += amplitude;
		amplitude *= 0.5f;
	}
	for(int y = 0; y < CLOUD_TEX_SIZE; y++)
		for(int x = 0; x < CLOUD_TEX_SIZE; x++){
			const float u = (x + 0.5f) / CLOUD_TEX_SIZE;
			const float v = (y + 0.5f) / CLOUD_TEX_SIZE;
			float sum = 0.0f;
			int period = 4;
			amplitude = 1.0f;
			for(int i = 0; i < octaves; i++){
				sum += amplitude * CloudTileNoise(u, v, period, seed + i);
				amplitude *= 0.5f;
				period *= 2;
			}
			value[y * CLOUD_TEX_SIZE + x] = sum / total;
		}

	memset(histogram, 0, sizeof(histogram));
	for(int i = 0; i < CLOUD_TEX_TEXELS; i++){
		const int bin = (int)(value[i] * CLOUD_HISTOGRAM_BINS);
		histogram[Min(bin, CLOUD_HISTOGRAM_BINS - 1)]++;
	}
	uint32 below = 0;
	for(int i = 0; i < CLOUD_HISTOGRAM_BINS; i++){
		remap[i] = (uint8)((below + histogram[i] * 0.5f) * 255.0f / CLOUD_TEX_TEXELS + 0.5f);
		below += histogram[i];
	}
	for(int i = 0; i < CLOUD_TEX_TEXELS; i++){
		const int bin = (int)(value[i] * CLOUD_HISTOGRAM_BINS);
		out[i] = remap[Min(bin, CLOUD_HISTOGRAM_BINS - 1)];
	}
}

static RwTexture*
GetCloudNoise(void)
{
	if(s_pCloudTex || s_bCloudTexFailed)
		return s_pCloudTex;

	BuildCloudChannel(s_aCloudLow, 0x51A7C10DU, 4);
	BuildCloudChannel(s_aCloudMid, 0x0B5E55EDU, 5);

	// Working copies, reduced in place from each mip level to the next.
	static uint8 low[CLOUD_TEX_TEXELS];
	static uint8 mid[CLOUD_TEX_TEXELS];
	memcpy(low, s_aCloudLow, sizeof(low));
	memcpy(mid, s_aCloudMid, sizeof(mid));

	// Mip levels matter here: towards the horizon the layer is seen at a very shallow angle.
	// No alpha channel: librw turns on alpha blending for a stage 0 texture that has one,
	// and the sky is a full-screen pass.
	RwRaster *raster = RwRasterCreate(CLOUD_TEX_SIZE, CLOUD_TEX_SIZE, 0,
		rwRASTERTYPETEXTURE | rwRASTERFORMAT888 | rwRASTERFORMATMIPMAP);
	if(raster){
		bool ok = true;
		const int32 numLevels = raster->getNumLevels();
		int32 size = CLOUD_TEX_SIZE;
		for(int32 level = 0; ok && level < numLevels; level++){
			uint8 *locked = RwRasterLock(raster, level, rwRASTERLOCKWRITE);
			// While locked, the raster's stride is that of the locked level.
			if(locked && raster->stride >= size * 4){
				const int32 stride = raster->stride;
				for(int32 y = 0; y < size; y++){
					RwUInt32 *row = (RwUInt32*)(locked + y * stride);
					for(int32 x = 0; x < size; x++)
						row[x] = ((RwUInt32)mid[y * size + x] << 8) | ((RwUInt32)low[y * size + x] << 16) | 0xFF000000U;
				}
				ok = RwRasterUnlock(raster) != nil;
			}else{
				if(locked)
					RwRasterUnlock(raster);
				ok = false;
			}
			if(size > 1){
				// 2x2 box filter. Each write lands below the texels still to be read.
				const int32 half = size / 2;
				for(int32 y = 0; y < half; y++)
					for(int32 x = 0; x < half; x++){
						const int32 i = 2 * y * size + 2 * x;
						low[y * half + x] = (low[i] + low[i + 1] + low[i + size] + low[i + size + 1] + 2) / 4;
						mid[y * half + x] = (mid[i] + mid[i + 1] + mid[i + size] + mid[i + size + 1] + 2) / 4;
					}
				size = half;
			}
		}
		if(ok)
			s_pCloudTex = RwTextureCreate(raster);
		if(s_pCloudTex){
			RwTextureSetAddressing(s_pCloudTex, rwTEXTUREADDRESSWRAP);
			RwTextureSetFilterMode(s_pCloudTex, rwFILTERLINEARMIPLINEAR);
		}else
			RwRasterDestroy(raster);
	}
	if(s_pCloudTex == nil){
		s_bCloudTexFailed = true;
		debug("SkyFx: cannot build the cloud texture; keeping the vanilla clouds.\n");
	}
	return s_pCloudTex;
}

static void
DestroyCloudLayer(void)
{
	if(s_pCloudTex){
		RwTextureDestroy(s_pCloudTex);
		s_pCloudTex = nil;
	}
	s_bCloudTexFailed = false;
	s_bCloudPrimed = false;
	s_fCloudSunVis = 1.0f;
}

// Noise value that the given share of the layer exceeds. The combined noise is
// CLOUD_LOW_WEIGHT of one evenly spread channel plus the rest of another, which gives a
// trapezoid distribution.
static float
CloudCoverThreshold(float cover)
{
	const float a = CLOUD_LOW_WEIGHT;
	const float b = 1.0f - CLOUD_LOW_WEIGHT;
	const float below = 1.0f - cover;
	if(below <= b / (2.0f * a))
		return Sqrt(below * 2.0f * a * b);
	if(below <= 1.0f - b / (2.0f * a))
		return below * a + b * 0.5f;
	return 1.0f - Sqrt(cover * 2.0f * a * b);
}

// Bilinear, wrapping, 0..1. Matches the top mip level of the texture.
static float
SampleCloudChannel(const uint8 *data, float u, float v)
{
	const float x = (u - Floor(u)) * CLOUD_TEX_SIZE - 0.5f;
	const float y = (v - Floor(v)) * CLOUD_TEX_SIZE - 0.5f;
	const float floorX = Floor(x);
	const float floorY = Floor(y);
	const float fx = x - floorX;
	const float fy = y - floorY;
	const int x0 = (int)floorX & CLOUD_TEX_MASK;
	const int y0 = (int)floorY & CLOUD_TEX_MASK;
	const int x1 = (x0 + 1) & CLOUD_TEX_MASK;
	const int y1 = (y0 + 1) & CLOUD_TEX_MASK;
	const float row0 = data[y0 * CLOUD_TEX_SIZE + x0] + (data[y0 * CLOUD_TEX_SIZE + x1] - data[y0 * CLOUD_TEX_SIZE + x0]) * fx;
	const float row1 = data[y1 * CLOUD_TEX_SIZE + x0] + (data[y1 * CLOUD_TEX_SIZE + x1] - data[y1 * CLOUD_TEX_SIZE + x0]) * fx;
	return (row0 + (row1 - row0) * fy) * (1.0f / 255.0f);
}

// The combined noise at a point of the layer, the way sky_PS.hlsl computes it.
static float
CloudNoiseAt(float worldX, float worldY)
{
	const float u = (worldX + s_fCloudOffsetX) * (1.0f / CLOUD_TILE_SIZE);
	const float v = (worldY + s_fCloudOffsetY) * (1.0f / CLOUD_TILE_SIZE);
	return CLOUD_LOW_WEIGHT * SampleCloudChannel(s_aCloudLow, u, v) +
	       (1.0f - CLOUD_LOW_WEIGHT) * SampleCloudChannel(s_aCloudMid, u * CLOUD_MID_SCALE + CLOUD_MID_SHIFT, v * CLOUD_MID_SCALE + CLOUD_MID_SHIFT);
}

// Fills the cloud part of the sky parameters and updates the sun's visibility.
// Leaves params.cloudNoise nil when there is no cloud layer this frame.
static void
SetupCloudLayer(CustomPipes::SkyDomeParams &params, const CVector &sun, bool outside)
{
	params.cloudNoise = nil;
	for(int i = 0; i < 4; i++)
		params.cloudPos[i] = params.cloudUV[i] = params.cloudCtl[i] = 0.0f;
	for(int i = 0; i < 3; i++)
		params.cloudTop[i] = params.cloudBottom[i] = 0.0f;
	if(!CSkyFx::CloudEnable || !outside)
		return;
	RwTexture *noise = GetCloudNoise();
	if(noise == nil)
		return;

	// Cover follows the weather. Cloudy, rainy, foggy and hurricane weather all report full cloud coverage.
	const float deckTarget = SkySmoothStep(0.15f, 0.75f, Clamp(CWeather::CloudCoverage, 0.0f, 1.0f));
	const float fair = CLOUD_COVER_FAIR + (CLOUD_COVER_EXTRA_SUNNY - CLOUD_COVER_FAIR) * Clamp(CWeather::ExtraSunnyness, 0.0f, 1.0f);
	const float coverTarget = fair + (CLOUD_COVER_OVERCAST - fair) * deckTarget;
	const float dt = CTimer::GetIsPaused() ? 0.0f : Clamp(CTimer::GetTimeStepInSeconds(), 0.0f, 0.1f);
	if(!s_bCloudPrimed){
		s_fCloudCover = coverTarget;
		s_fCloudDeck = deckTarget;
		s_fCloudSunVis = 1.0f;
		s_bCloudPrimed = true;
	}else{
		const float blend = Min(1.0f, dt / CLOUD_SMOOTH_TIME);
		s_fCloudCover += (coverTarget - s_fCloudCover) * blend;
		s_fCloudDeck += (deckTarget - s_fCloudDeck) * blend;
		// A cloud keeps its noise coordinates, so moving it downwind means moving the offset upwind.
		const float drift = (CLOUD_DRIFT_SPEED + CLOUD_DRIFT_WIND * CWeather::Wind) * dt;
		s_fCloudOffsetX -= RAIN_WIND_DIR_X * drift;
		s_fCloudOffsetY -= RAIN_WIND_DIR_Y * drift;
		if(s_fCloudOffsetX > CLOUD_OFFSET_WRAP) s_fCloudOffsetX -= CLOUD_OFFSET_WRAP;
		if(s_fCloudOffsetX < -CLOUD_OFFSET_WRAP) s_fCloudOffsetX += CLOUD_OFFSET_WRAP;
		if(s_fCloudOffsetY > CLOUD_OFFSET_WRAP) s_fCloudOffsetY -= CLOUD_OFFSET_WRAP;
		if(s_fCloudOffsetY < -CLOUD_OFFSET_WRAP) s_fCloudOffsetY += CLOUD_OFFSET_WRAP;
	}

	const CVector cam = TheCamera.GetPosition();
	const float cover = Clamp(s_fCloudCover * CSkyFx::CloudAmount, 0.0f, CLOUD_COVER_OVERCAST);
	const float soft = CLOUD_SOFT_FAIR + (CLOUD_SOFT_OVERCAST - CLOUD_SOFT_FAIR) * s_fCloudDeck;
	// The edge is centred on the threshold, so half of it is cloud.
	const float threshold = CloudCoverThreshold(cover) - soft * 0.5f;
	const float maxOpacity = CLOUD_OPACITY_FAIR + (CLOUD_OPACITY_OVERCAST - CLOUD_OPACITY_FAIR) * s_fCloudDeck;
	const float opacity = cover > 0.0f ? (1.0f - SkySmoothStep(CLOUD_FADE_START, CLOUD_FADE_END, cam.z)) * maxOpacity : 0.0f;

	// How much cloud lies between the camera and the sun.
	float blocked = 0.0f;
	if(opacity > 0.0f && sun.z > 0.05f){
		const float reach = (CLOUD_ALTITUDE - cam.z) / sun.z;
		const float noiseAtSun = CloudNoiseAt(cam.x + sun.x * reach, cam.y + sun.y * reach);
		blocked = SkySmoothStep(threshold, threshold + soft, noiseAtSun) * expf(-reach / CLOUD_FADE_DISTANCE) * opacity;
	}
	const float visible = 1.0f - CLOUD_SUN_BLOCK * blocked;
	s_fCloudSunVis += (visible - s_fCloudSunVis) * Min(1.0f, dt / CLOUD_SUN_SMOOTH_TIME);
	CAtmosphere::SetSunVisibility(s_fCloudSunVis);

	params.cloudNoise = noise;
	params.cloudPos[0] = cam.x;
	params.cloudPos[1] = cam.y;
	params.cloudPos[2] = cam.z;
	params.cloudPos[3] = CLOUD_ALTITUDE;
	params.cloudUV[0] = s_fCloudOffsetX;
	params.cloudUV[1] = s_fCloudOffsetY;
	params.cloudUV[2] = 1.0f / CLOUD_TILE_SIZE;
	params.cloudUV[3] = 1.0f / CLOUD_FADE_DISTANCE;
	params.cloudCtl[0] = threshold;
	params.cloudCtl[1] = soft;
	params.cloudCtl[2] = opacity;
	params.cloudCtl[3] = CLOUD_THICK_DARKEN_FAIR + (CLOUD_THICK_DARKEN_OVERCAST - CLOUD_THICK_DARKEN_FAIR) * s_fCloudDeck;
	float topR = CTimeCycle::GetFluffyCloudsTopRed() / 255.0f;
	float topG = CTimeCycle::GetFluffyCloudsTopGreen() / 255.0f;
	float topB = CTimeCycle::GetFluffyCloudsTopBlue() / 255.0f;
	float botR = CTimeCycle::GetFluffyCloudsBottomRed() / 255.0f;
	float botG = CTimeCycle::GetFluffyCloudsBottomGreen() / 255.0f;
	float botB = CTimeCycle::GetFluffyCloudsBottomBlue() / 255.0f;
	// Vanilla sunny noon sets both top and bottom fluffy clouds to pure (255,255,255),
	// which clips under VC's colour filter and hides the lit/shadow shading in sky_PS.hlsl.
	const float topLum = 0.299f * topR + 0.587f * topG + 0.114f * topB;
	const float flatDist = Max(Max(fabsf(topR - botR), fabsf(topG - botG)), fabsf(topB - botB));
	const float flat = Clamp(1.0f - flatDist / 0.35f, 0.0f, 1.0f);
	const float brightScale = 1.0f - (1.0f - CLOUD_BRIGHT_CAP) * Clamp((topLum - 0.65f) / 0.35f, 0.0f, 1.0f) * (1.0f - s_fCloudDeck);
	topR *= brightScale;
	topG *= brightScale;
	topB *= brightScale;
	botR *= brightScale;
	botG *= brightScale;
	botB *= brightScale;
	const float shadeMix = flat * CLOUD_FLAT_SHADE * (1.0f - s_fCloudDeck);
	if(shadeMix > 0.0f){
		const float lum = topLum * brightScale;
		botR += (lum * 0.72f - botR) * shadeMix;
		botG += (lum * 0.79f - botG) * shadeMix;
		botB += (lum * 0.88f - botB) * shadeMix;
	}
	params.cloudTop[0] = topR;
	params.cloudTop[1] = topG;
	params.cloudTop[2] = topB;
	params.cloudBottom[0] = botR;
	params.cloudBottom[1] = botG;
	params.cloudBottom[2] = botB;
}

#endif

/*
 * Sky
 */

void
CSkyFx::Shutdown(void)
{
#if defined(LIBRW) && defined(RW_D3D9)
	CustomPipes::DestroySkyResources();
	DestroyCloudLayer();
#endif
	CAtmosphere::SetSunVisibility(1.0f);
	ms_bCloudLayerDrawn = false;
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
	ms_bCloudLayerDrawn = false;
	// Stays at 1 unless the cloud layer below finds cloud in front of the sun.
	CAtmosphere::SetSunVisibility(1.0f);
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
	// Before the sun parameters: the halo fades when cloud covers the sun.
	SetupCloudLayer(params, sun, outside);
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
	ms_bCloudLayerDrawn = ms_bSkyDrawn && params.cloudNoise != nil;
	if(!ms_bCloudLayerDrawn)
		CAtmosphere::SetSunVisibility(1.0f);

	RwRenderStateSet(rwRENDERSTATEZTESTENABLE, prevZTest);
	RwRenderStateSet(rwRENDERSTATEZWRITEENABLE, prevZWrite);
	RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, prevVtxAlpha);
	RwRenderStateSet(rwRENDERSTATECULLMODE, prevCullMode);
#endif
	return ms_bSkyDrawn;
}

#endif

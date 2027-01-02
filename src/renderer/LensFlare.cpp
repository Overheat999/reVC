#define WITHD3D
#include "common.h"

#ifdef ACE_LENS_FLARE
#include "main.h"
#include "Camera.h"
#include "Coronas.h"
#include "Draw.h"
#include "Game.h"
#include "General.h"
#include "Sprite.h"
#include "Timecycle.h"
#include "Timer.h"
#include "Weather.h"
#ifdef ACE_SKY_WEATHER
#include "Atmosphere.h"
#endif
#include "LensFlare.h"

int32 CLensFlare::Mode = CLensFlare::MODE_FULL;
float CLensFlare::Intensity = 1.0f;

enum {
	FLARE_CELL = 128,
	FLARE_ATLAS_W = 4 * FLARE_CELL,
	FLARE_ATLAS_H = 2 * FLARE_CELL,
	FLARE_RAY_BINS = 96,
	FLARE_MAX_QUADS = 16
};

// Atlas cells, four to a row.
enum {
	CELL_GLOW,
	CELL_RING,
	CELL_HEX,
	CELL_DISC,
	CELL_STAR,
	CELL_STREAK,
	NUM_FLARE_CELLS
};

struct FlareElement
{
	uint8 cell;
	float pos;	// along the sun-to-centre axis: 0 = sun, 1 = screen centre
	float width;	// in screen heights
	float aspect;	// height / width
	float r, g, b;
	float strength;
	uint8 ghost;	// ghosts fade when the sun sits on the screen centre
	uint8 fullOnly;	// skipped in MODE_LITE
};

static const FlareElement s_aElements[] = {
	{ CELL_GLOW,   0.00f, 0.950f, 1.00f, 1.00f, 1.00f, 1.00f, 0.50f, 0, 0 },
	{ CELL_GLOW,   0.00f, 2.600f, 1.00f, 1.00f, 1.00f, 1.00f, 0.09f, 0, 1 },
	{ CELL_STAR,   0.00f, 0.780f, 1.00f, 1.00f, 1.00f, 1.00f, 0.85f, 0, 0 },
	{ CELL_STREAK, 0.00f, 2.200f, 0.07f, 0.55f, 0.72f, 1.00f, 0.55f, 0, 0 },
	{ CELL_DISC,   0.35f, 0.045f, 1.00f, 1.00f, 0.85f, 0.60f, 0.20f, 1, 0 },
	{ CELL_HEX,    0.55f, 0.110f, 1.00f, 0.60f, 1.00f, 0.70f, 0.11f, 1, 0 },
	{ CELL_DISC,   0.80f, 0.030f, 1.00f, 1.00f, 1.00f, 1.00f, 0.24f, 1, 0 },
	{ CELL_HEX,    1.22f, 0.200f, 1.00f, 0.50f, 0.70f, 1.00f, 0.08f, 1, 0 },
	{ CELL_RING,   1.45f, 0.140f, 1.00f, 1.00f, 0.60f, 0.50f, 0.10f, 1, 0 },
	{ CELL_DISC,   1.70f, 0.070f, 1.00f, 0.70f, 0.60f, 1.00f, 0.13f, 1, 0 },
	// Chromatic ring: the same ring three times, slightly larger for each colour.
	{ CELL_RING,   2.05f, 0.420f, 1.00f, 1.00f, 0.00f, 0.00f, 0.07f, 1, 1 },
	{ CELL_RING,   2.05f, 0.435f, 1.00f, 0.00f, 1.00f, 0.00f, 0.07f, 1, 1 },
	{ CELL_RING,   2.05f, 0.450f, 1.00f, 0.00f, 0.00f, 1.00f, 0.07f, 1, 1 }
};

static RwTexture *s_pFlareTex;
static bool s_bFlareTexFailed;
static float s_fSunInView;	// smoothed
static float s_fSunTarget;	// latest measurement
static bool s_bMeasured;

// ---------------------------------------------------------------- atlas

static float
FlareSmoothStep(float edge0, float edge1, float x)
{
	const float t = Clamp((x - edge0) / (edge1 - edge0), 0.0f, 1.0f);
	return t * t * (3.0f - 2.0f * t);
}

static float
FlareHash01(uint32 n)
{
	n *= 0x9E3779B1U;
	n ^= n >> 15;
	n *= 0x85EBCA77U;
	n ^= n >> 13;
	return (n & 0xFFFF) / 65535.0f;
}

// x and y run over -1..1 across the cell.
static float
FlareCellValue(int32 cell, float x, float y, const float *rays)
{
	const float r = Sqrt(x * x + y * y);
	switch(cell){
	case CELL_GLOW: {
		const float f = Max(1.0f - r, 0.0f);
		return f * f * (0.22f + 0.78f * expf(-9.0f * r * r));
	}
	case CELL_RING: {
		const float d = (r - 0.80f) / 0.055f;
		return expf(-d * d) + 0.10f * FlareSmoothStep(0.80f, 0.55f, r);
	}
	case CELL_HEX: {
		const float d = Max(Abs(x) * 0.8660254f + Abs(y) * 0.5f, Abs(y)) / 0.86f;
		return FlareSmoothStep(1.0f, 0.93f, d) * (0.50f + 0.50f * d * d);
	}
	case CELL_DISC: {
		const float d = r / 0.90f;
		return FlareSmoothStep(1.0f, 0.82f, d) * (0.45f + 0.55f * d * d);
	}
	case CELL_STAR: {
		const float a = atan2f(y, x);
		const float spikes = powf(Abs(cosf(a * 3.0f)), 48.0f) + 0.45f * powf(Abs(cosf(a * 7.0f + 1.3f)), 80.0f);
		// Irregular fine rays from a table of hashed strengths, one per angular bin.
		const float bins = (a / TWOPI + 0.5f) * FLARE_RAY_BINS;
		int32 b0 = (int32)floorf(bins);
		const float f = bins - b0;
		b0 = ((b0 % FLARE_RAY_BINS) + FLARE_RAY_BINS) % FLARE_RAY_BINS;
		const float fine = rays[b0] * (1.0f - f) + rays[b0 + 1] * f;
		const float fall = Max(1.0f - r, 0.0f);
		return (spikes + 0.35f * fine) * fall * fall * 0.085f / (0.05f + r);
	}
	default: {	// CELL_STREAK
		const float fall = Max(1.0f - Abs(x), 0.0f);
		const float core = y / 0.035f;
		const float wide = y / 0.13f;
		return expf(-core * core) * fall * fall + 0.15f * expf(-wide * wide) * fall * fall * fall;
	}
	}
}

static RwTexture*
GetFlareTexture(void)
{
	if(s_pFlareTex || s_bFlareTexFailed)
		return s_pFlareTex;

	float rays[FLARE_RAY_BINS + 1];
	for(int32 i = 0; i < FLARE_RAY_BINS; i++){
		const float h = FlareHash01(i + 17);
		rays[i] = h * h * h;
	}
	rays[FLARE_RAY_BINS] = rays[0];

	// No alpha channel and no mip levels: the elements are drawn additively and magnified.
	RwRaster *raster = RwRasterCreate(FLARE_ATLAS_W, FLARE_ATLAS_H, 0, rwRASTERTYPETEXTURE | rwRASTERFORMAT888);
	if(raster){
		uint8 *locked = RwRasterLock(raster, 0, rwRASTERLOCKWRITE);
		bool ok = false;
		if(locked && raster->stride >= FLARE_ATLAS_W * 4){
			const int32 stride = raster->stride;
			for(int32 y = 0; y < FLARE_ATLAS_H; y++){
				RwUInt32 *row = (RwUInt32*)(locked + y * stride);
				for(int32 x = 0; x < FLARE_ATLAS_W; x++){
					const int32 cell = (y / FLARE_CELL) * 4 + x / FLARE_CELL;
					const int32 cx = x % FLARE_CELL, cy = y % FLARE_CELL;
					float v = 0.0f;
					// The outermost texel ring of each cell stays black so cells do not bleed.
					if(cell < NUM_FLARE_CELLS && cx > 0 && cy > 0 && cx < FLARE_CELL - 1 && cy < FLARE_CELL - 1)
						v = FlareCellValue(cell,
							(cx + 0.5f) / FLARE_CELL * 2.0f - 1.0f,
							(cy + 0.5f) / FLARE_CELL * 2.0f - 1.0f, rays);
					const RwUInt32 b = (RwUInt32)(Clamp(v, 0.0f, 1.0f) * 255.0f + 0.5f);
					row[x] = 0xFF000000U | (b << 16) | (b << 8) | b;
				}
			}
			ok = true;
		}
		if(locked)
			ok = RwRasterUnlock(raster) != nil && ok;
		if(ok)
			s_pFlareTex = RwTextureCreate(raster);
		if(s_pFlareTex){
			RwTextureSetAddressing(s_pFlareTex, rwTEXTUREADDRESSCLAMP);
			RwTextureSetFilterMode(s_pFlareTex, rwFILTERLINEAR);
		}else
			RwRasterDestroy(raster);
	}
	if(s_pFlareTex == nil){
		s_bFlareTexFailed = true;
		debug("LensFlare: cannot build the flare texture; keeping the vanilla sun flare.\n");
	}
	return s_pFlareTex;
}

// ---------------------------------------------------------------- sun occlusion

static void
SetFlareVertex(RwIm2DVertex *v, float x, float y, float screenZ, float cameraZ, float tu, float tv,
	uint8 r, uint8 g, uint8 b)
{
	const float recipZ = 1.0f / cameraZ;
	RwIm2DVertexSetScreenX(v, x);
	RwIm2DVertexSetScreenY(v, y);
	RwIm2DVertexSetScreenZ(v, screenZ);
	RwIm2DVertexSetCameraZ(v, cameraZ);
	RwIm2DVertexSetRecipCameraZ(v, recipZ);
	RwIm2DVertexSetU(v, tu, recipZ);
	RwIm2DVertexSetV(v, tv, recipZ);
	RwIm2DVertexSetIntRGBA(v, r, g, b, 255);
}

#if defined(LIBRW) && defined(RW_D3D9)

enum { SUN_QUERY_TIMEOUT_FRAMES = 60 };

static IDirect3DQuery9 *s_pQueryVisible;
static IDirect3DQuery9 *s_pQueryTotal;
static bool s_bQueryPending;
static bool s_bQueryUnsupported;
static uint32 s_uQueryFrame;
static uint32 s_uQueryRetryTime;

static void
ReleaseSunQueries(void)
{
	rw::d3d::setOcclusionQueryReleaseCallback(nil);
	if(s_pQueryVisible)
		s_pQueryVisible->Release();
	if(s_pQueryTotal)
		s_pQueryTotal->Release();
	s_pQueryVisible = nil;
	s_pQueryTotal = nil;
	s_bQueryPending = false;
	s_bMeasured = false;
}

static bool
EnsureSunQueries(void)
{
	IDirect3DDevice9 *device = rw::d3d::d3ddevice;
	if(s_bQueryUnsupported || device == nil || !rw::d3d::isSceneActive())
		return false;
	if(s_pQueryVisible && s_pQueryTotal)
		return true;
	if(CTimer::GetTimeInMillisecondsPauseMode() - s_uQueryRetryTime < 2000U)
		return false;
	// A nil output pointer only asks whether the query type exists.
	if(device->CreateQuery(D3DQUERYTYPE_OCCLUSION, nil) == D3DERR_NOTAVAILABLE){
		s_bQueryUnsupported = true;
		debug("LensFlare: no occlusion queries on this adapter; using the vanilla line-of-sight test.\n");
		return false;
	}
	if(FAILED(device->CreateQuery(D3DQUERYTYPE_OCCLUSION, &s_pQueryVisible)) ||
	   FAILED(device->CreateQuery(D3DQUERYTYPE_OCCLUSION, &s_pQueryTotal))){
		ReleaseSunQueries();
		s_uQueryRetryTime = CTimer::GetTimeInMillisecondsPauseMode();
		return false;
	}
	// Reset invalidates the pair. Recreate it lazily on the next sun pass.
	rw::d3d::setOcclusionQueryReleaseCallback(ReleaseSunQueries);
	return true;
}

// Reads the pair issued on an earlier frame. Never waits for the GPU.
static void
PollSunQueries(void)
{
	if(!s_bQueryPending)
		return;
	DWORD visible = 0, total = 0;
	const HRESULT hrVisible = s_pQueryVisible->GetData(&visible, sizeof(visible), 0);
	const HRESULT hrTotal = s_pQueryTotal->GetData(&total, sizeof(total), 0);
	if(hrVisible == S_OK && hrTotal == S_OK){
		s_bQueryPending = false;
		s_bMeasured = true;
		s_fSunTarget = total > 0 ? Min((float)visible / (float)total, 1.0f) : 0.0f;
	}else if(FAILED(hrVisible) || FAILED(hrTotal) ||
	         CTimer::GetFrameCounter() - s_uQueryFrame > SUN_QUERY_TIMEOUT_FRAMES){
		// Device lost, or a driver that never answers. Recreated on a later frame.
		ReleaseSunQueries();
		s_uQueryRetryTime = CTimer::GetTimeInMillisecondsPauseMode();
	}
}

// Draws a small square on the sun twice without touching the colour buffer: once depth
// tested, once not. The ratio of the two pixel counts is the share of the sun in view.
static void
IssueSunQueries(float x, float y, float radius)
{
	if(s_bQueryPending || !EnsureSunQueries())
		return;

	const float nearZ = CDraw::GetNearClipZ();
	const float farZ = CDraw::GetFarClipZ();
	const float cameraZ = 0.98f * farZ;
	const float nearScreenZ = RwIm2DGetNearScreenZ();
	const float farScreenZ = RwIm2DGetFarScreenZ();
	// Same mapping as CSprite::RenderOneXLUSprite.
	const float screenZ = nearScreenZ + (cameraZ - nearZ) * (farScreenZ - nearScreenZ) * farZ / ((farZ - nearZ) * cameraZ);

	RwIm2DVertex quad[4];
	SetFlareVertex(&quad[0], x - radius, y - radius, screenZ, cameraZ, 0.0f, 0.0f, 0, 0, 0);
	SetFlareVertex(&quad[1], x - radius, y + radius, screenZ, cameraZ, 0.0f, 0.0f, 0, 0, 0);
	SetFlareVertex(&quad[2], x + radius, y + radius, screenZ, cameraZ, 0.0f, 0.0f, 0, 0, 0);
	SetFlareVertex(&quad[3], x + radius, y - radius, screenZ, cameraZ, 0.0f, 0.0f, 0, 0, 0);

	// Blend factors zero/one leave the colour buffer as it is.
	RwRenderStateSet(rwRENDERSTATETEXTURERASTER, nil);
	RwRenderStateSet(rwRENDERSTATEFOGENABLE, (void*)FALSE);
	RwRenderStateSet(rwRENDERSTATEZWRITEENABLE, (void*)FALSE);
	RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, (void*)TRUE);
	RwRenderStateSet(rwRENDERSTATESRCBLEND, (void*)rwBLENDZERO);
	RwRenderStateSet(rwRENDERSTATEDESTBLEND, (void*)rwBLENDONE);

	bool ok = SUCCEEDED(s_pQueryVisible->Issue(D3DISSUE_BEGIN));
	if(ok){
		RwRenderStateSet(rwRENDERSTATEZTESTENABLE, (void*)TRUE);
		RwIm2DRenderPrimitive(rwPRIMTYPETRIFAN, quad, 4);
		ok = SUCCEEDED(s_pQueryVisible->Issue(D3DISSUE_END));
	}
	if(ok)
		ok = SUCCEEDED(s_pQueryTotal->Issue(D3DISSUE_BEGIN));
	if(ok){
		RwRenderStateSet(rwRENDERSTATEZTESTENABLE, (void*)FALSE);
		RwIm2DRenderPrimitive(rwPRIMTYPETRIFAN, quad, 4);
		ok = SUCCEEDED(s_pQueryTotal->Issue(D3DISSUE_END));
	}
	if(ok){
		s_bQueryPending = true;
		s_uQueryFrame = CTimer::GetFrameCounter();
	}else{
		ReleaseSunQueries();
		s_uQueryRetryTime = CTimer::GetTimeInMillisecondsPauseMode();
	}
}

#else

static void ReleaseSunQueries(void) { s_bMeasured = false; }
static void PollSunQueries(void) {}
static void IssueSunQueries(float, float, float) {}

#endif

// ---------------------------------------------------------------- front end

bool
CLensFlare::IsActive(void)
{
	return Mode != MODE_OFF && !s_bFlareTexFailed;
}

bool
CLensFlare::HasMeasuredSun(void)
{
	return IsActive() && s_bMeasured;
}

float
CLensFlare::GetSunInView(void)
{
	return s_fSunInView;
}

void
CLensFlare::Shutdown(void)
{
	ReleaseSunQueries();
	if(s_pFlareTex){
		RwTextureDestroy(s_pFlareTex);
		s_pFlareTex = nil;
	}
	s_bFlareTexFailed = false;
	s_fSunInView = 0.0f;
	s_fSunTarget = 0.0f;
}

static void
AddFlareQuad(RwIm2DVertex *verts, RwImVertexIndex *indices, int32 quad, const FlareElement &e,
	float x, float y, float halfW, float halfH, uint8 r, uint8 g, uint8 b)
{
	const float nearZ = RwCameraGetNearClipPlane(Scene.camera);
	const float screenZ = RwIm2DGetNearScreenZ();
	// Half a texel inside the cell, so bilinear filtering never reads a neighbour.
	const float u0 = ((e.cell % 4) * FLARE_CELL + 0.5f) / FLARE_ATLAS_W;
	const float u1 = ((e.cell % 4 + 1) * FLARE_CELL - 0.5f) / FLARE_ATLAS_W;
	const float v0 = ((e.cell / 4) * FLARE_CELL + 0.5f) / FLARE_ATLAS_H;
	const float v1 = ((e.cell / 4 + 1) * FLARE_CELL - 0.5f) / FLARE_ATLAS_H;
	RwIm2DVertex *v = &verts[quad * 4];
	SetFlareVertex(&v[0], x - halfW, y - halfH, screenZ, nearZ, u0, v0, r, g, b);
	SetFlareVertex(&v[1], x - halfW, y + halfH, screenZ, nearZ, u0, v1, r, g, b);
	SetFlareVertex(&v[2], x + halfW, y + halfH, screenZ, nearZ, u1, v1, r, g, b);
	SetFlareVertex(&v[3], x + halfW, y - halfH, screenZ, nearZ, u1, v0, r, g, b);
	RwImVertexIndex *i = &indices[quad * 6];
	const RwImVertexIndex base = (RwImVertexIndex)(quad * 4);
	i[0] = base; i[1] = base + 1; i[2] = base + 2;
	i[3] = base; i[4] = base + 2; i[5] = base + 3;
}

void
CLensFlare::Render(void)
{
	if(Mode == MODE_OFF || Scene.camera == nil){
		s_fSunInView = 0.0f;
		return;
	}
	RwTexture *tex = GetFlareTexture();
	if(tex == nil)
		return;

	PUSH_RENDERGROUP("CLensFlare::Render");
	PollSunQueries();

	// Save cull mode and disable culling so CCW screen-space quads are never culled.
	void *prevCull = nil;
	RwRenderStateGet(rwRENDERSTATECULLMODE, &prevCull);
	RwRenderStateSet(rwRENDERSTATECULLMODE, (void*)rwCULLMODECULLNONE);

	const float screenW = (float)RwRasterGetWidth(RwCameraGetRaster(Scene.camera));
	const float screenH = (float)RwRasterGetHeight(RwCameraGetRaster(Scene.camera));
	const CVector &sun = CTimeCycle::GetSunDirection();
	const bool outside = CGame::CanSeeOutSideFromCurrArea() && !CGame::IsInInterior();

	// Same anchor as CCoronas::DoSunAndMoon.
	CVector sunPos = TheCamera.GetPosition() + sun * 150.0f;
	CVector screen;
	float spriteW, spriteH;
	const bool inFront = outside && sun.z > 0.0f &&
		CSprite::CalcScreenCoors(sunPos, &screen, &spriteW, &spriteH, true);

	if(inFront)
		IssueSunQueries(screen.x, screen.y, Max(4.0f, 0.012f * screenH));
	else
		s_fSunTarget = 0.0f;	// behind the camera, below the horizon or indoors

	// Without a measurement, follow the vanilla corona: one ray against buildings, faded.
	const float target = s_bMeasured || !inFront ? s_fSunTarget : CCoronas::GetSunCoronaFade();
	s_fSunInView += (target - s_fSunInView) * Min(CTimer::GetTimeStepInSeconds() * 12.0f, 1.0f);

	float weather = (1.0f - Clamp(CWeather::Foggyness, 0.0f, 1.0f)) * (1.0f - Clamp(CWeather::Rain, 0.0f, 1.0f));
#ifdef ACE_SKY_WEATHER
	weather *= CAtmosphere::GetSunVisibility() * CAtmosphere::GetSunHorizonVisibility();
#else
	weather *= CCoronas::SunBlockedByClouds ? 0.0f : Clamp((sun.z + 0.05f) / 0.20f, 0.0f, 1.0f);
#endif
	const float level = Clamp(Intensity, 0.0f, 2.0f) * s_fSunInView * weather;

	if(inFront && level > 0.004f){
		// Half sun colour, half white: warm at dusk without tinting the ghosts away.
		const float sunR = 0.5f + 0.5f * CTimeCycle::GetSunCoronaRed() / 255.0f;
		const float sunG = 0.5f + 0.5f * CTimeCycle::GetSunCoronaGreen() / 255.0f;
		const float sunB = 0.5f + 0.5f * CTimeCycle::GetSunCoronaBlue() / 255.0f;

		const float centreX = 0.5f * screenW, centreY = 0.5f * screenH;
		const float offCentre = Sqrt(sq(screen.x - centreX) + sq(screen.y - centreY)) / screenH;
		const float ghosts = Clamp((offCentre - 0.04f) / 0.20f, 0.0f, 1.0f) *
			(1.0f - Clamp((offCentre - 0.75f) / 0.45f, 0.0f, 1.0f));

		static RwIm2DVertex verts[FLARE_MAX_QUADS * 4];
		static RwImVertexIndex indices[FLARE_MAX_QUADS * 6];
		int32 numQuads = 0;
		for(uint32 i = 0; i < ARRAY_SIZE(s_aElements) && numQuads < FLARE_MAX_QUADS; i++){
			const FlareElement &e = s_aElements[i];
			if(e.fullOnly && Mode != MODE_FULL)
				continue;
			const float k = e.strength * level * (e.ghost ? ghosts : 1.0f) * 255.0f;
			if(k < 1.0f)
				continue;
			const float halfW = 0.5f * e.width * screenH;
			AddFlareQuad(verts, indices, numQuads++, e,
				screen.x + (centreX - screen.x) * e.pos,
				screen.y + (centreY - screen.y) * e.pos,
				halfW, halfW * e.aspect,
				(uint8)Min(e.r * sunR * k, 255.0f),
				(uint8)Min(e.g * sunG * k, 255.0f),
				(uint8)Min(e.b * sunB * k, 255.0f));
		}

		if(numQuads > 0){
			RwRenderStateSet(rwRENDERSTATEFOGENABLE, (void*)FALSE);
			RwRenderStateSet(rwRENDERSTATEZTESTENABLE, (void*)FALSE);
			RwRenderStateSet(rwRENDERSTATEZWRITEENABLE, (void*)FALSE);
			RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, (void*)TRUE);
			RwRenderStateSet(rwRENDERSTATESRCBLEND, (void*)rwBLENDONE);
			RwRenderStateSet(rwRENDERSTATEDESTBLEND, (void*)rwBLENDONE);
			RwRenderStateSet(rwRENDERSTATETEXTUREFILTER, (void*)rwFILTERLINEAR);
			RwRenderStateSet(rwRENDERSTATETEXTUREADDRESS, (void*)rwTEXTUREADDRESSCLAMP);
			RwRenderStateSet(rwRENDERSTATETEXTURERASTER, RwTextureGetRaster(tex));
			RwIm2DRenderIndexedPrimitive(rwPRIMTYPETRILIST, verts, numQuads * 4, indices, numQuads * 6);
		}
	}

	// Leave the states the way CCoronas::RenderReflections leaves them.
	RwRenderStateSet(rwRENDERSTATETEXTURERASTER, nil);
	RwRenderStateSet(rwRENDERSTATEZWRITEENABLE, (void*)TRUE);
	RwRenderStateSet(rwRENDERSTATEZTESTENABLE, (void*)TRUE);
	RwRenderStateSet(rwRENDERSTATESRCBLEND, (void*)rwBLENDSRCALPHA);
	RwRenderStateSet(rwRENDERSTATEDESTBLEND, (void*)rwBLENDINVSRCALPHA);
	RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, (void*)FALSE);
	RwRenderStateSet(rwRENDERSTATECULLMODE, prevCull);
	POP_RENDERGROUP();
}

#endif

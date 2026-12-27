#include "common.h"

#ifdef ACE_GRASS
#include "main.h"
#include "Camera.h"
#include "Coronas.h"
#include "Game.h"
#include "General.h"
#include "ModelInfo.h"
#include "PlayerInfo.h"
#include "Renderer.h"
#include "Timecycle.h"
#include "Timer.h"
#include "Vehicle.h"
#include "Weather.h"
#include "World.h"
#include "custompipes.h"
#include "SkyFx.h"
#include "Grass.h"

bool CGrass::Enable = true;
int32 CGrass::Quality = CGrass::QUALITY_AUTO;
float CGrass::Brightness = 1.22f;

#if defined(LIBRW) && defined(RW_D3D9)
#include <vector>
#include <algorithm>

using CustomPipes::GrassVertex;

enum {
	TUFT_CELL = 128,		// texels per tuft variant
	TUFT_ATLAS = 2 * TUFT_CELL,	// four variants, 2 x 2
	TUFT_TEXELS = TUFT_ATLAS * TUFT_ATLAS,
	TUFT_BLADES = 26,

	GRASS_CELL = 16,		// metres
	MAX_GRASS_CELLS = 64,
	MAX_GRASS_MODELS = 96,		// models that do carry grass
	BARE_TABLE_SIZE = 4096,		// direct-mapped memory of models that carry none
	MAX_NEAR_BUILDINGS = 96,
	MAX_TUFTS_PER_CELL = 700,
	MAX_QUADS_PER_CELL = MAX_TUFTS_PER_CELL * 3,
	MAX_TUFTS_PER_TRIANGLE = 6000,

	GROUND_GRID = 16,
	MAX_GROUND_TEX = 16
};

#define GRASS_OFFSET_RANGE (1.0f)	// metres covered by the packed vertex-minus-root offset
#define GRASS_LEAN (0.40f)		// outward lean of a blade card, as a share of its height
#define GRASS_ROOT_BRIGHTNESS (0.78f)
#define GRASS_MIN_UP (0.80f)		// steeper triangles grow nothing

struct GrassSettings
{
	float range;		// metres
	float fadeSpan;		// metres over which a tuft shrinks away
	float thinning;		// share of the range lost by the highest rank
	float density;		// tufts per square metre
	int32 quads;		// cards per tuft
	int32 buildsPerFrame;
};

static const GrassSettings s_aSettings[2] = {
	{ 32.0f,  8.0f, 0.55f, 1.2f, 2, 1 },	// low
	{ 48.0f, 10.0f, 0.55f, 2.0f, 3, 2 }	// high
};

// ---------------------------------------------------------------- random numbers

static uint32
GrassHash(uint32 x)
{
	x ^= x >> 16;
	x *= 0x7FEB352DU;
	x ^= x >> 15;
	x *= 0x846CA68BU;
	x ^= x >> 16;
	return x;
}

// Next value in 0..1 of a small counter-based generator.
static float
GrassRand(uint32 &state)
{
	state = GrassHash(state + 0x9E3779B9U);
	return (state >> 8) * (1.0f / 16777216.0f);
}

// ---------------------------------------------------------------- tuft texture

static float s_aTuftShade[TUFT_TEXELS];
static float s_aTuftCover[TUFT_TEXELS];
static RwTexture *s_pTuftTex;
static bool s_bTuftTexFailed;

// Paints one tuft: blades are quadratic curves that fan out from the bottom centre and taper
// to a point. The two outermost texel columns and the top rows stay empty.
static void
BuildTuftVariant(int32 originX, int32 originY, uint32 seed)
{
	const float S = (float)TUFT_CELL;
	const float bottom = S - 1.0f;
	for(int32 b = 0; b < TUFT_BLADES; b++){
		const float baseX = S * 0.5f + (GrassRand(seed) - 0.5f) * S * 0.46f;
		const float r = GrassRand(seed);
		const float height = Min(S * (0.46f + 0.50f * r * (2.0f - r)), S - 4.0f);
		const float lean = Clamp(0.55f * (baseX - S * 0.5f) / (S * 0.23f) + 0.6f * (GrassRand(seed) * 2.0f - 1.0f), -1.6f, 1.6f);
		const float width = S * (0.022f + 0.022f * GrassRand(seed));
		const float shade = 0.74f + 0.26f * GrassRand(seed);
		const float tipX = Clamp(baseX + lean * height * 0.42f, 4.0f, S - 5.0f);
		const float ctlX = baseX + lean * height * 0.10f;
		const float ctlY = bottom - height * 0.62f;
		const float tipY = bottom - height;
		const int32 steps = (int32)(height * 2.0f);
		for(int32 i = 0; i <= steps; i++){
			const float t = (float)i / steps;
			const float w0 = (1.0f - t) * (1.0f - t), w1 = 2.0f * (1.0f - t) * t, w2 = t * t;
			const float px = w0 * baseX + w1 * ctlX + w2 * tipX;
			const float py = w0 * bottom + w1 * ctlY + w2 * tipY;
			const float half = 0.5f * width * powf(1.0f - t, 0.75f) + 0.35f;
			const int32 y = (int32)py;
			if(y < 2 || y >= TUFT_CELL)
				continue;
			const int32 xEnd = (int32)(px + half + 2.0f);
			for(int32 x = (int32)(px - half - 1.0f); x < xEnd; x++){
				if(x < 2 || x >= TUFT_CELL - 2)
					continue;
				const float d = Abs(x + 0.5f - px);
				const float k = Clamp(half - d + 0.5f, 0.0f, 1.0f);
				if(k <= 0.0f)
					continue;
				// Lighter towards the tip and along the midrib.
				const float s = shade * (0.82f + 0.18f * t) * (1.0f - 0.18f * Min(d / half, 1.0f));
				const int32 n = (originY + y) * TUFT_ATLAS + originX + x;
				s_aTuftShade[n] = s_aTuftShade[n] * (1.0f - k) + s * k;
				s_aTuftCover[n] = Max(s_aTuftCover[n], k);
			}
		}
	}
}

// Copies the shade of covered texels into their empty neighbours, so bilinear filtering does
// not pull black into the edge of a blade.
static void
SpreadTuftShade(void)
{
	static uint8 filled[TUFT_TEXELS];
	static uint8 grown[TUFT_TEXELS];
	for(int32 i = 0; i < TUFT_TEXELS; i++)
		filled[i] = s_aTuftCover[i] > 0.0f;
	for(int32 pass = 0; pass < 6; pass++){
		memcpy(grown, filled, sizeof(grown));
		for(int32 y = 1; y < TUFT_ATLAS - 1; y++)
			for(int32 x = 1; x < TUFT_ATLAS - 1; x++){
				const int32 i = y * TUFT_ATLAS + x;
				if(filled[i])
					continue;
				static const int32 step[4] = { 1, -1, TUFT_ATLAS, -TUFT_ATLAS };
				float sum = 0.0f;
				int32 num = 0;
				for(int32 n = 0; n < 4; n++)
					if(filled[i + step[n]]){
						sum += s_aTuftShade[i + step[n]];
						num++;
					}
				if(num){
					s_aTuftShade[i] = sum / num;
					grown[i] = 1;
				}
			}
		memcpy(filled, grown, sizeof(filled));
	}
}

static RwTexture*
GetTuftTexture(void)
{
	if(s_pTuftTex || s_bTuftTexFailed)
		return s_pTuftTex;

	memset(s_aTuftShade, 0, sizeof(s_aTuftShade));
	memset(s_aTuftCover, 0, sizeof(s_aTuftCover));
	for(int32 v = 0; v < 4; v++)
		BuildTuftVariant((v & 1) * TUFT_CELL, (v >> 1) * TUFT_CELL, 0x6A55U + v * 977U);
	SpreadTuftShade();

	int32 covered = 0;
	for(int32 i = 0; i < TUFT_TEXELS; i++)
		covered += s_aTuftCover[i] >= 0.5f;
	const float coverTarget = covered / (float)TUFT_TEXELS;

	// No alpha channel: librw turns on alpha blending for a stage 0 texture that has one.
	// Red and green carry the blade shade, blue the coverage the pixel shader clips against.
	RwRaster *raster = RwRasterCreate(TUFT_ATLAS, TUFT_ATLAS, 0,
		rwRASTERTYPETEXTURE | rwRASTERFORMAT888 | rwRASTERFORMATMIPMAP);
	if(raster){
		bool ok = true;
		const int32 numLevels = raster->getNumLevels();
		int32 size = TUFT_ATLAS;
		for(int32 level = 0; ok && level < numLevels; level++){
			uint8 *locked = RwRasterLock(raster, level, rwRASTERLOCKWRITE);
			// While locked, the raster's stride is that of the locked level.
			if(locked && raster->stride >= size * 4){
				const int32 stride = raster->stride;
				for(int32 y = 0; y < size; y++){
					RwUInt32 *row = (RwUInt32*)(locked + y * stride);
					for(int32 x = 0; x < size; x++){
						const RwUInt32 s = (RwUInt32)(Clamp(s_aTuftShade[y * size + x], 0.0f, 1.0f) * 255.0f + 0.5f);
						const RwUInt32 c = (RwUInt32)(Clamp(s_aTuftCover[y * size + x], 0.0f, 1.0f) * 255.0f + 0.5f);
						row[x] = 0xFF000000U | (s << 16) | (s << 8) | c;
					}
				}
				ok = RwRasterUnlock(raster) != nil;
			}else{
				if(locked)
					RwRasterUnlock(raster);
				ok = false;
			}
			if(size > 1){
				// 2x2 box filter in place: each write lands below the texels still to be read.
				// The shade is weighted by coverage so empty texels do not darken it.
				const int32 half = size / 2;
				for(int32 y = 0; y < half; y++)
					for(int32 x = 0; x < half; x++){
						const int32 i = 2 * y * size + 2 * x;
						const float c0 = s_aTuftCover[i], c1 = s_aTuftCover[i + 1];
						const float c2 = s_aTuftCover[i + size], c3 = s_aTuftCover[i + size + 1];
						const float w0 = Max(c0, 0.001f), w1 = Max(c1, 0.001f), w2 = Max(c2, 0.001f), w3 = Max(c3, 0.001f);
						const float shade = (s_aTuftShade[i] * w0 + s_aTuftShade[i + 1] * w1 +
							s_aTuftShade[i + size] * w2 + s_aTuftShade[i + size + 1] * w3) / (w0 + w1 + w2 + w3);
						s_aTuftShade[y * half + x] = shade;
						s_aTuftCover[y * half + x] = (c0 + c1 + c2 + c3) * 0.25f;
					}
				size = half;
				// The texture is alpha tested: rescale the coverage of this level so the same
				// share of texels passes the test, otherwise distant tufts thin out.
				float lo = 0.25f, hi = 8.0f;
				for(int32 n = 0; n < 12; n++){
					const float mid = 0.5f * (lo + hi);
					int32 pass = 0;
					for(int32 i = 0; i < size * size; i++)
						pass += s_aTuftCover[i] * mid >= 0.5f;
					if(pass < coverTarget * size * size)
						lo = mid;
					else
						hi = mid;
				}
				for(int32 i = 0; i < size * size; i++)
					s_aTuftCover[i] = Min(s_aTuftCover[i] * hi, 1.0f);
			}
		}
		if(ok)
			s_pTuftTex = RwTextureCreate(raster);
		if(s_pTuftTex){
			RwTextureSetAddressing(s_pTuftTex, rwTEXTUREADDRESSCLAMP);
			RwTextureSetFilterMode(s_pTuftTex, rwFILTERLINEARMIPLINEAR);
		}else
			RwRasterDestroy(raster);
	}
	if(s_pTuftTex == nil){
		s_bTuftTexFailed = true;
		debug("Grass: cannot build the tuft texture; no grass tufts.\n");
	}
	return s_pTuftTex;
}

// ---------------------------------------------------------------- ground textures

enum {
	PROFILE_NONE,
	PROFILE_LAWN,
	PROFILE_ROUGH,
	PROFILE_PAINTED,	// the texture itself paints grass next to dirt or sand
	NUM_GRASS_PROFILES
};

struct GrassProfile
{
	float density;	// multiplies the quality's tufts per square metre
	float height;	// metres, before the per-tuft size variation
	float width;
};

static const GrassProfile s_aProfiles[NUM_GRASS_PROFILES] = {
	{ 0.0f, 0.00f, 0.00f },
	{ 1.0f, 0.38f, 0.70f },
	{ 1.3f, 0.50f, 0.80f },
	{ 0.8f, 0.34f, 0.65f }
};

// The only place that decides which ground grows tufts. Putting greens and fairways are mown
// and stay out; so do the LOD textures.
static const struct { const char *name; uint8 profile; } s_aGroundNames[] = {
	{ "Grass_128HV", PROFILE_LAWN },
	{ "Grass_64HV", PROFILE_LAWN },
	{ "grassgrn256", PROFILE_LAWN },
	{ "golf_heavygrass", PROFILE_ROUGH },
	{ "Bow_church_grass_gen", PROFILE_PAINTED },
	{ "dt_bmx_grass", PROFILE_PAINTED },
	{ "dt_dirttrack_grass", PROFILE_PAINTED },
	{ "dt_dirttrack_grassend", PROFILE_PAINTED },
	{ "dt_grass_sand", PROFILE_PAINTED }
};

struct GroundTex
{
	char name[32];
	uint8 profile;
	uint8 colour[GROUND_GRID * GROUND_GRID][3];
	uint8 grassy[GROUND_GRID * GROUND_GRID];
};

static GroundTex s_aGround[MAX_GROUND_TEX];
static int32 s_nGround;

static bool CanReadBack(rw::Raster *raster);

// Reduces the texture to a small grid of colours. Tileable grass uses one average colour;
// a painted texture keeps the grid and marks which blocks are grass coloured.
static void
SampleGround(GroundTex *ground, rw::Raster *raster)
{
	for(int32 i = 0; i < GROUND_GRID * GROUND_GRID; i++){
		ground->colour[i][0] = 84;
		ground->colour[i][1] = 112;
		ground->colour[i][2] = 48;
		ground->grassy[i] = 1;
	}
	if(raster == nil || !CanReadBack(raster)){
		debug("Grass: skipping unsupported ground raster %.32s; using default colour.\n", ground->name);
		return;
	}
	rw::Image *img = raster->toImage();
	if(img == nil){
		debug("Grass: ground readback failed for %.32s; using default colour.\n", ground->name);
		return;
	}
	img->unpalettize();
	if((img->depth == 24 || img->depth == 32) && img->pixels && img->width > 0 && img->height > 0){
		static uint32 sum[GROUND_GRID * GROUND_GRID][3];
		static uint32 num[GROUND_GRID * GROUND_GRID];
		memset(sum, 0, sizeof(sum));
		memset(num, 0, sizeof(num));
		const int32 stepX = Max(img->width / 64, 1);
		const int32 stepY = Max(img->height / 64, 1);
		for(int32 y = 0; y < img->height; y += stepY)
			for(int32 x = 0; x < img->width; x += stepX){
				const uint8 *p = img->pixels + y * img->stride + x * img->bpp;
				const int32 block = (y * GROUND_GRID / img->height) * GROUND_GRID + x * GROUND_GRID / img->width;
				sum[block][0] += p[0];
				sum[block][1] += p[1];
				sum[block][2] += p[2];
				num[block]++;
			}
		uint32 total[3] = { 0, 0, 0 };
		uint32 totalNum = 0;
		for(int32 i = 0; i < GROUND_GRID * GROUND_GRID; i++){
			if(num[i] == 0)
				continue;
			for(int32 c = 0; c < 3; c++){
				ground->colour[i][c] = (uint8)(sum[i][c] / num[i]);
				total[c] += sum[i][c];
			}
			totalNum += num[i];
		}
		if(ground->profile == PROFILE_PAINTED){
			for(int32 i = 0; i < GROUND_GRID * GROUND_GRID; i++){
				const float r = ground->colour[i][0], g = ground->colour[i][1], b = ground->colour[i][2];
				ground->grassy[i] = g > r * 1.04f && g > b * 1.20f && r + g + b > 60.0f;
			}
		}else if(totalNum > 0){
			for(int32 i = 0; i < GROUND_GRID * GROUND_GRID; i++)
				for(int32 c = 0; c < 3; c++)
					ground->colour[i][c] = (uint8)(total[c] / totalNum);
		}
	}
	img->destroy();
}

// Returns the index into s_aGround, or -1 if tufts do not grow on this texture.
static int32
FindGround(rw::Texture *tex)
{
	for(int32 i = 0; i < s_nGround; i++)
		if(!strncmp(s_aGround[i].name, tex->name, sizeof(s_aGround[i].name)))
			return i;
	uint8 profile = PROFILE_NONE;
	for(uint32 i = 0; i < ARRAY_SIZE(s_aGroundNames); i++)
		if(!_strnicmp(tex->name, s_aGroundNames[i].name, sizeof(tex->name))){
			profile = s_aGroundNames[i].profile;
			break;
		}
	if(profile == PROFILE_NONE || s_nGround == MAX_GROUND_TEX)
		return -1;
	GroundTex *ground = &s_aGround[s_nGround];
	memset(ground->name, 0, sizeof(ground->name));
	strncpy(ground->name, tex->name, sizeof(ground->name));
	ground->profile = profile;
	SampleGround(ground, tex->raster);
	return s_nGround++;
}

// ---------------------------------------------------------------- per-model grass triangles

struct GrassTri
{
	rw::V3d p[3];		// model space
	rw::RGBA c[3];		// prelight
	rw::TexCoords t[3];
	int32 ground;		// index into s_aGround
};

struct GrassModel
{
	int32 modelId;		// model index + 1; 0 = free slot
	rw::Geometry *geo;	// only ever compared, never dereferenced from here
	int32 numVertices;
	uint32 lastUsed;
	float maxZ;		// highest grass vertex, model space
	std::vector<GrassTri> tris;
};

static GrassModel s_aModels[MAX_GRASS_MODELS];

// Most buildings carry no grass. They are remembered here so they never take a cache slot.
struct BareModel
{
	int32 modelId;		// model index + 1; 0 = empty
	rw::Geometry *geo;	// only ever compared
};

static BareModel s_aBare[BARE_TABLE_SIZE];

// ---------------------------------------------------------------- covered grass
// Some ground models keep a grass layer under a gravel or concrete copy of the same faces
// (the mansion drive, a few alleys). The world is drawn with a LESSEQUAL depth test and with
// back faces culled (CRenderer sets CULLBACK through SetCullMode) unless gBackfaceCulling is
// off. Of two triangles on the same three points, the player looking down sees:
//  - when they face the same way, the one drawn later;
//  - when they face opposite ways, the one whose front faces up (with culling off, the later one).
// A triangle's front is the side cross(p1 - p0, p2 - p0) points to; every second triangle of a
// strip is wound the other way. Draw order within a building is mesh order; the new renderer
// (gbNewRenderer, AtomicFirstPass in custompipes_d3d9.cpp) draws the opaque meshes first and
// defers the ones that need blending. Both settings are read when a model is cached.

extern bool gBackfaceCulling;	// RwHelper.cpp

struct TriKey
{
	rw::Texture *texture;	// borrowed only during the cover scan
	int32 q[9];		// the three corners on a 1 cm grid, sorted so winding and first corner do not matter
	uint32 order;		// draw order of the mesh holding the triangle
	int32 up;		// +1: the front faces up, -1: it faces down
};

// Any strict weak ordering that agrees with equality will do for sort and lower_bound.
static bool
TriKeyLess(const TriKey &a, const TriKey &b)
{
	return memcmp(a.q, b.q, sizeof(a.q)) < 0;
}

static void
MakeTriKey(TriKey &key, const rw::V3d p[3], uint32 order, int32 up)
{
	key.texture = nil;
	int32 c[3][3];
	for(int32 n = 0; n < 3; n++){
		c[n][0] = (int32)floorf(p[n].x * 100.0f + 0.5f);
		c[n][1] = (int32)floorf(p[n].y * 100.0f + 0.5f);
		c[n][2] = (int32)floorf(p[n].z * 100.0f + 0.5f);
	}
	int32 idx[3] = { 0, 1, 2 };
	std::sort(idx, idx + 3, [&c](int32 a, int32 b){ return memcmp(c[a], c[b], sizeof(c[a])) < 0; });
	for(int32 n = 0; n < 3; n++)
		memcpy(&key.q[n * 3], c[idx[n]], sizeof(c[0]));
	key.order = order;
	key.up = up;
}

// +1 when the front of the triangle, in its drawn winding, faces up.
static int32
FrontFacesUp(const rw::V3d &p0, const rw::V3d &p1, const rw::V3d &p2, bool flipped)
{
	const float z = (p1.x - p0.x) * (p2.y - p0.y) - (p1.y - p0.y) * (p2.x - p0.x);
	return (z >= 0.0f) != flipped ? 1 : -1;
}

// Same names FindGround grows tufts on, without registering anything.
static bool
IsGrassTexture(const rw::Texture *tex)
{
	for(uint32 i = 0; i < ARRAY_SIZE(s_aGroundNames); i++)
		if(!_strnicmp(tex->name, s_aGroundNames[i].name, sizeof(tex->name)))
			return s_aGroundNames[i].profile != PROFILE_NONE;
	return false;
}

// The flag the D3D9 pipelines use to switch on blending and alpha test for a texture.
static bool
RasterHasAlpha(rw::Raster *raster)
{
	return raster != nil && GETD3DRASTEREXT(raster)->hasAlpha;
}

// A texture with an alpha channel whose texels are all (nearly) opaque still hides what is
// under it. Read once per texture.
struct SolidTexEntry
{
	rw::Raster *raster;	// with the fields below, so a reused address is not mistaken for the old texture
	int32 width, height, format;
	char name[32];
	bool solid;
};
static std::vector<SolidTexEntry> s_solidTex;

// librw's D3D9 rasterToImage returns nil without unlocking for some formats (C565, C4444, LUM8),
// which would leave the texture locked; only the formats it reads back are asked for:
// DXT, and C8888, C1555, C888, C555 with or without a palette.
static bool
CanReadBack(rw::Raster *raster)
{
	if(GETD3DRASTEREXT(raster)->customFormat)	// DXT
		return true;
	const int32 fmt = raster->format & 0xF00;
	return fmt == rw::Raster::C8888 || fmt == rw::Raster::C1555 ||
	       fmt == rw::Raster::C888 || fmt == rw::Raster::C555;
}

static bool
TextureIsSolid(rw::Texture *tex)
{
	if(tex == nil || !RasterHasAlpha(tex->raster))
		return true;
	rw::Raster *raster = tex->raster;
	for(uint32 i = 0; i < s_solidTex.size(); i++){
		const SolidTexEntry &e = s_solidTex[i];
		if(e.raster == raster && e.width == raster->width && e.height == raster->height &&
		   e.format == raster->format && !strncmp(e.name, tex->name, sizeof(e.name)))
			return e.solid;
	}
	bool solid = false;	// unreadable: assume holes, so the grass stays
	rw::Image *img = CanReadBack(raster) ? raster->toImage() : nil;
	if(img){
		img->unpalettize();
		if(img->depth == 24)
			solid = true;
		else if(img->depth == 32 && img->pixels && img->width > 0 && img->height > 0){
			solid = true;
			const int32 stepX = Max(img->width / 64, 1);
			const int32 stepY = Max(img->height / 64, 1);
			for(int32 y = 0; y < img->height && solid; y += stepY)
				for(int32 x = 0; x < img->width; x += stepX)
					if(img->pixels[y * img->stride + x * img->bpp + 3] < 250){
						solid = false;
						break;
					}
		}
		img->destroy();
	}
	if(s_solidTex.size() >= 256)
		s_solidTex.clear();
	SolidTexEntry entry;
	entry.raster = raster;
	entry.width = raster->width;
	entry.height = raster->height;
	entry.format = raster->format;
	memset(entry.name, 0, sizeof(entry.name));
	strncpy(entry.name, tex->name, sizeof(entry.name));
	entry.solid = solid;
	s_solidTex.push_back(entry);
	return solid;
}

// Mirrors the test the new renderer's AtomicFirstPass uses to defer a mesh to the blend pass:
// material alpha, texture alpha, and vertex alpha over the vertex range the mesh was instanced with.
static bool
MeshNeedsBlending(const rw::Geometry *geo, const rw::Mesh *mesh)
{
	const rw::Material *mat = mesh->material;
	if(mat == nil || mat->color.alpha != 255)
		return true;
	if(mat->texture && RasterHasAlpha(mat->texture->raster))
		return true;
	if(mesh->numIndices == 0)
		return false;
	uint32 lo = 0xFFFF, hi = 0;
	for(uint32 i = 0; i < mesh->numIndices; i++){
		lo = Min(lo, (uint32)mesh->indices[i]);
		hi = Max(hi, (uint32)mesh->indices[i]);
	}
	for(uint32 v = lo; v <= hi && v < (uint32)geo->numVertices; v++)
		if(geo->colors[v].alpha != 255)
			return true;
	return false;
}

// While a building fades in or out the new renderer draws all of its meshes in mesh order
// (AtomicFullyTransparent); those few frames are not modelled.
static uint32
MeshDrawOrder(const rw::Geometry *geo, const rw::Mesh *mesh, uint32 meshIndex)
{
#ifdef NEW_RENDERER
	if(gbNewRenderer && MeshNeedsBlending(geo, mesh))
		return 0x10000u + meshIndex;
#endif
	return meshIndex;
}

// Drops every grass triangle that a fully opaque, non-grass triangle on the same three points
// hides from a player looking down. grassOrder[t] and grassUp[t] belong to model->tris[t].
static std::vector<TriKey> s_covers;		// scratch for RemoveCoveredGrass
static std::vector<uint32> s_grassOrder;	// scratch for BuildGrassModel: draw order per grass triangle
static std::vector<int32> s_grassUp;		// scratch for BuildGrassModel: facing per grass triangle

static void
RemoveCoveredGrass(GrassModel *model, rw::Geometry *geo,
                   const std::vector<uint32> &grassOrder, const std::vector<int32> &grassUp)
{
	std::vector<TriKey> &covers = s_covers;
	covers.clear();
	const bool culled = gBackfaceCulling;
	const rw::V3d *verts = geo->morphTargets[0].vertices;
	const bool strip = (geo->meshHeader->flags & rw::MeshHeader::TRISTRIP) != 0;
	const uint32 step = strip ? 1 : 3;
	rw::Mesh *mesh = geo->meshHeader->getMeshes();
	for(uint32 m = 0; m < geo->meshHeader->numMeshes; m++, mesh++){
		rw::Material *mat = mesh->material;
		if(mat == nil || mat->color.alpha != 255)
			continue;
		if(mat->texture && IsGrassTexture(mat->texture))
			continue;
		const uint32 order = MeshDrawOrder(geo, mesh, m);
		for(uint32 i = 0; i + 2 < mesh->numIndices; i += step){
			const uint16 v[3] = { mesh->indices[i], mesh->indices[i + 1], mesh->indices[i + 2] };
			if(v[0] == v[1] || v[1] == v[2] || v[0] == v[2])
				continue;
			if(v[0] >= geo->numVertices || v[1] >= geo->numVertices || v[2] >= geo->numVertices)
				continue;
			// A corner that blends lets the grass under it show through.
			if(geo->colors[v[0]].alpha != 255 || geo->colors[v[1]].alpha != 255 || geo->colors[v[2]].alpha != 255)
				continue;
			const rw::V3d p[3] = { verts[v[0]], verts[v[1]], verts[v[2]] };
			TriKey key;
			MakeTriKey(key, p, order, FrontFacesUp(p[0], p[1], p[2], strip && (i & 1)));
			key.texture = mat->texture;
			covers.push_back(key);
		}
	}
	if(covers.empty())
		return;
	std::sort(covers.begin(), covers.end(), TriKeyLess);

	uint32 kept = 0;
	model->maxZ = -100000.0f;
	for(uint32 t = 0; t < model->tris.size(); t++){
		TriKey key;
		MakeTriKey(key, model->tris[t].p, grassOrder[t], grassUp[t]);
		bool hidden = false;
		for(std::vector<TriKey>::const_iterator it = std::lower_bound(covers.begin(), covers.end(), key, TriKeyLess);
		    it != covers.end() && !TriKeyLess(key, *it) && !hidden; ++it){
			// Only read/decompress a texture if the matching face could actually win.
			const bool visible = (it->up == key.up || !culled) ?
				it->order > key.order : it->up > 0;
			hidden = visible && TextureIsSolid(it->texture);
		}
		if(hidden)
			continue;
		if(kept != t)
			model->tris[kept] = model->tris[t];
		for(int32 n = 0; n < 3; n++)
			model->maxZ = Max(model->maxZ, model->tris[kept].p[n].z);
		kept++;
	}
	model->tris.resize(kept);
	covers.clear();
}

// Reads what librw renders: the meshes, not the triangle list, whose material ids are stale
// in some converted models.
static void
BuildGrassModel(GrassModel *model, rw::Geometry *geo)
{
	model->tris.clear();
	model->geo = geo;
	model->numVertices = geo->numVertices;
	model->maxZ = -100000.0f;
	if(geo->meshHeader == nil || geo->numMorphTargets < 1 || geo->numTexCoordSets < 1 ||
	   geo->colors == nil || geo->texCoords[0] == nil || geo->morphTargets[0].vertices == nil ||
	   !(geo->flags & rw::Geometry::PRELIT) || (geo->flags & rw::Geometry::NORMALS))
		return;

	const rw::V3d *verts = geo->morphTargets[0].vertices;
	const bool strip = (geo->meshHeader->flags & rw::MeshHeader::TRISTRIP) != 0;
	std::vector<uint32> &grassOrder = s_grassOrder;	// draw order of the mesh each grass triangle came from
	std::vector<int32> &grassUp = s_grassUp;	// which way its front faces
	grassOrder.clear();
	grassUp.clear();
	rw::Mesh *mesh = geo->meshHeader->getMeshes();
	for(uint32 m = 0; m < geo->meshHeader->numMeshes; m++, mesh++){
		rw::Material *mat = mesh->material;
		if(mat == nil || mat->texture == nil || mat->color.alpha != 255)
			continue;
		const int32 ground = FindGround(mat->texture);
		if(ground < 0)
			continue;
		const uint32 order = MeshDrawOrder(geo, mesh, m);
		const uint32 step = strip ? 1 : 3;
		for(uint32 i = 0; i + 2 < mesh->numIndices; i += step){
			const uint16 v[3] = { mesh->indices[i], mesh->indices[i + 1], mesh->indices[i + 2] };
			if(v[0] == v[1] || v[1] == v[2] || v[0] == v[2])
				continue;
			if(v[0] >= geo->numVertices || v[1] >= geo->numVertices || v[2] >= geo->numVertices)
				continue;
			GrassTri tri;
			for(int32 n = 0; n < 3; n++){
				tri.p[n] = verts[v[n]];
				tri.c[n] = geo->colors[v[n]];
				tri.t[n] = geo->texCoords[0][v[n]];
				model->maxZ = Max(model->maxZ, tri.p[n].z);
			}
			tri.ground = ground;
			model->tris.push_back(tri);
			grassOrder.push_back(order);
			grassUp.push_back(FrontFacesUp(tri.p[0], tri.p[1], tri.p[2], strip && (i & 1)));
		}
	}
	if(!model->tris.empty())
		RemoveCoveredGrass(model, geo, grassOrder, grassUp);
}

// Unknown models are read here first, so one without grass never takes a cache slot.
static GrassModel s_scratchModel;

// Returns nil for a model without grass, or when every cache slot is in use this frame.
static GrassModel*
GetGrassModel(int32 modelIndex, rw::Geometry *geo)
{
	const uint32 frame = CTimer::GetFrameCounter();
	BareModel *bare = &s_aBare[modelIndex & (BARE_TABLE_SIZE - 1)];
	if(bare->modelId == modelIndex + 1 && bare->geo == geo)
		return nil;

	GrassModel *slot = nil;
	for(int32 i = 0; i < MAX_GRASS_MODELS; i++){
		GrassModel *model = &s_aModels[i];
		if(model->modelId == modelIndex + 1){
			model->lastUsed = frame;
			// A model that was streamed out and back in has a new geometry.
			if(model->geo != geo || model->numVertices != geo->numVertices)
				BuildGrassModel(model, geo);
			if(!model->tris.empty())
				return model;
			// The reloaded model no longer has grass.
			model->modelId = 0;
			bare->modelId = modelIndex + 1;
			bare->geo = geo;
			return nil;
		}
		// A free slot, or else the one unused for longest; never one used this frame.
		if(model->modelId == 0 || (model->lastUsed != frame &&
		   (slot == nil || (slot->modelId != 0 && model->lastUsed < slot->lastUsed))))
			slot = model;
	}

	BuildGrassModel(&s_scratchModel, geo);
	if(s_scratchModel.tris.empty()){
		bare->modelId = modelIndex + 1;
		bare->geo = geo;
		return nil;
	}
	if(slot == nil)
		return nil;	// every slot is in use this frame; the model is read again next frame
	slot->tris.swap(s_scratchModel.tris);
	slot->modelId = modelIndex + 1;
	slot->geo = geo;
	slot->numVertices = s_scratchModel.numVertices;
	slot->maxZ = s_scratchModel.maxZ;
	slot->lastUsed = frame;
	return slot;
}

// ---------------------------------------------------------------- nearby ground

struct NearBuilding
{
	CEntity *entity;	// valid for this frame only: the list is rebuilt from the sectors every frame
	GrassModel *model;
	CVector centre;
	float radius;
	float top;		// world height of the highest grass on it
};

static NearBuilding s_aNear[MAX_NEAR_BUILDINGS];
static int32 s_nNear;

static void
ScanBuildingList(CPtrList &list, const CVector &cam, float reach)
{
	for(CPtrNode *node = list.first; node; node = node->next){
		CEntity *e = (CEntity*)node->item;
		if(e->m_scanCode == CWorld::GetCurrentScanCode())
			continue;
		e->m_scanCode = CWorld::GetCurrentScanCode();
		if(e->m_rwObject == nil || e->bIsBIGBuilding || !e->bIsVisible || !IsAreaVisible(e->m_area))
			continue;
		CBaseModelInfo *info = CModelInfo::GetModelInfo(e->GetModelIndex());
		if(info == nil || info->GetModelType() != MITYPE_SIMPLE)
			continue;
		RpAtomic *atomic = ((CSimpleModelInfo*)info)->m_atomics[0];
		if(atomic == nil || atomic->geometry == nil)
			continue;
		const CVector centre = e->GetBoundCentre();
		const float radius = e->GetBoundRadius();
		if((centre - cam).MagnitudeSqr2D() > sq(reach + radius))
			continue;
		GrassModel *model = GetGrassModel(e->GetModelIndex(), atomic->geometry);
		if(model == nil || s_nNear == MAX_NEAR_BUILDINGS)
			continue;
		NearBuilding &b = s_aNear[s_nNear++];
		b.entity = e;
		b.model = model;
		b.centre = centre;
		b.radius = radius;
		// Ground pieces are never tilted, so the model-space height carries over.
		b.top = e->GetPosition().z + model->maxZ + 1.0f;
	}
}

// Buildings come from the world sectors rather than the renderer's visible list, so what a
// cell contains does not depend on where the camera looks.
static void
ScanBuildings(const CVector &cam, float reach)
{
	s_nNear = 0;
	CWorld::AdvanceCurrentScanCode();
	const int32 x0 = Clamp(CWorld::GetSectorIndexX(cam.x - reach), 0, NUMSECTORS_X - 1);
	const int32 x1 = Clamp(CWorld::GetSectorIndexX(cam.x + reach), 0, NUMSECTORS_X - 1);
	const int32 y0 = Clamp(CWorld::GetSectorIndexY(cam.y - reach), 0, NUMSECTORS_Y - 1);
	const int32 y1 = Clamp(CWorld::GetSectorIndexY(cam.y + reach), 0, NUMSECTORS_Y - 1);
	for(int32 y = y0; y <= y1; y++)
		for(int32 x = x0; x <= x1; x++){
			CSector *sector = CWorld::GetSector(x, y);
			ScanBuildingList(sector->m_lists[ENTITYLIST_BUILDINGS], cam, reach);
			ScanBuildingList(sector->m_lists[ENTITYLIST_BUILDINGS_OVERLAP], cam, reach);
		}
}

static bool
BuildingTouchesCell(const NearBuilding &b, int32 cx, int32 cy)
{
	const float x0 = (float)(cx * GRASS_CELL), y0 = (float)(cy * GRASS_CELL);
	const float dx = b.centre.x - Clamp(b.centre.x, x0, x0 + GRASS_CELL);
	const float dy = b.centre.y - Clamp(b.centre.y, y0, y0 + GRASS_CELL);
	return dx * dx + dy * dy <= b.radius * b.radius;
}

// Identifies what a cell would be built from. 0 means no grass ground touches the cell.
static uint32
CellSignature(int32 cx, int32 cy, uint32 settingsKey, float *top)
{
	uint32 h = 0;
	bool any = false;
	*top = -100000.0f;
	for(int32 i = 0; i < s_nNear; i++){
		const NearBuilding &b = s_aNear[i];
		if(!BuildingTouchesCell(b, cx, cy))
			continue;
		const uintptr e = (uintptr)b.entity, g = (uintptr)b.model->geo;
		h = GrassHash(h ^ (uint32)e ^ (uint32)((uint64)e >> 32));
		h = GrassHash(h ^ (uint32)g ^ (uint32)((uint64)g >> 32));
		h = GrassHash(h ^ (uint32)b.model->tris.size());
		*top = Max(*top, b.top);
		any = true;
	}
	return any ? (GrassHash(h ^ settingsKey) | 1U) : 0;
}

// ---------------------------------------------------------------- cells

struct GrassCell
{
	bool used;
	int32 cx, cy;
	uint32 signature;
	uint32 failedSignature, failedAt;
	uint32 lastUsed;
	void *buffer;		// nil when the cell holds no tufts
	int32 numQuads;
	float minZ, maxZ;
};

static const uint32 GRASS_CELL_RETRY_MS = 2000U;
static GrassCell s_aCells[MAX_GRASS_CELLS];
static std::vector<GrassVertex> s_cellVerts;

static uint32
PackColour(float r, float g, float b, float a)
{
	return ((uint32)(Clamp(a, 0.0f, 1.0f) * 255.0f + 0.5f) << 24) |
	       ((uint32)(Clamp(r, 0.0f, 1.0f) * 255.0f + 0.5f) << 16) |
	       ((uint32)(Clamp(g, 0.0f, 1.0f) * 255.0f + 0.5f) << 8) |
	        (uint32)(Clamp(b, 0.0f, 1.0f) * 255.0f + 0.5f);
}

static void
AddTuftVertex(const CVector &root, const CVector &off, float u, float v, float sway,
	const float *prelit, const float *tint, float rank, float phase)
{
	GrassVertex vert;
	vert.x = root.x + off.x;
	vert.y = root.y + off.y;
	vert.z = root.z + off.z;
	vert.prelit = PackColour(prelit[0], prelit[1], prelit[2], sway);
	vert.tint = PackColour(tint[0], tint[1], tint[2], rank);
	vert.u = u;
	vert.v = v;
	vert.offset = PackColour(off.x / GRASS_OFFSET_RANGE * 0.5f + 0.5f,
	                         off.y / GRASS_OFFSET_RANGE * 0.5f + 0.5f,
	                         off.z / GRASS_OFFSET_RANGE * 0.5f + 0.5f, phase);
	s_cellVerts.push_back(vert);
}

// normal is the unit normal of the ground triangle, pointing up.
static void
AddTuft(const CVector &root, const CVector &normal, const GrassProfile &profile, int32 quads,
	const float *prelit, const float *groundColour, uint32 &rng)
{
	const float size = 0.75f + 0.5f * GrassRand(rng);
	const float yaw = GrassRand(rng) * PI;
	const float rank = GrassRand(rng);
	const float phase = GrassRand(rng);
	const float shade = 0.88f + 0.24f * GrassRand(rng);
	const int32 variant = (int32)(GrassRand(rng) * 4.0f) & 3;
	const float tint[3] = { groundColour[0] * shade, groundColour[1] * shade, groundColour[2] * shade };

	const float half = 0.5f * profile.width * size;
	const float height = profile.height * size;
	// One and a half texels inside the variant's cell, so mip levels do not bleed.
	const float inset = 1.5f / TUFT_CELL;
	const float u0 = ((variant & 1) + inset) * 0.5f, u1 = ((variant & 1) + 1.0f - inset) * 0.5f;
	const float vTop = ((variant >> 1) + inset) * 0.5f, vBottom = ((variant >> 1) + 1.0f - inset) * 0.5f;

	for(int32 q = 0; q < quads; q++){
		const float angle = yaw + q * PI / quads;
		const float ax = Cos(angle), ay = Sin(angle);
		const float side = (q & 1) ? -1.0f : 1.0f;
		// The bottom edge follows the slope of the ground triangle.
		CVector left(-ax * half, -ay * half, 0.0f);
		CVector right(ax * half, ay * half, 0.0f);
		left.z = -(normal.x * left.x + normal.y * left.y) / normal.z;
		right.z = -(normal.x * right.x + normal.y * right.y) / normal.z;
		const CVector rise(-ay * side * GRASS_LEAN * height, ax * side * GRASS_LEAN * height, height);
		AddTuftVertex(root, left, u0, vBottom, 0.0f, prelit, tint, rank, phase);
		AddTuftVertex(root, right, u1, vBottom, 0.0f, prelit, tint, rank, phase);
		AddTuftVertex(root, right + rise, u1, vTop, 1.0f, prelit, tint, rank, phase);
		AddTuftVertex(root, left + rise, u0, vTop, 1.0f, prelit, tint, rank, phase);
	}
}

static GrassCell*
FindCell(int32 cx, int32 cy)
{
	for(int32 i = 0; i < MAX_GRASS_CELLS; i++)
		if(s_aCells[i].used && s_aCells[i].cx == cx && s_aCells[i].cy == cy)
			return &s_aCells[i];
	return nil;
}

// A free slot, or the one unused for longest. nil if every slot was used this frame.
static GrassCell*
AllocCell(void)
{
	const uint32 frame = CTimer::GetFrameCounter();
	GrassCell *best = nil;
	for(int32 i = 0; i < MAX_GRASS_CELLS; i++){
		GrassCell *cell = &s_aCells[i];
		if(!cell->used)
			return cell;
		if(cell->lastUsed != frame && (best == nil || cell->lastUsed < best->lastUsed))
			best = cell;
	}
	if(best){
		CustomPipes::DestroyGrassCellBuffer(best->buffer);
		*best = GrassCell{};
	}
	return best;
}

// Scatters tufts over every grass triangle that reaches into the cell. The positions depend
// only on the triangle, so neighbouring cells agree on which tufts belong to whom.
static void
BuildCell(GrassCell *cell, int32 cx, int32 cy, uint32 signature, const GrassSettings &set)
{
	const float x0 = (float)(cx * GRASS_CELL), y0 = (float)(cy * GRASS_CELL);
	const float x1 = x0 + GRASS_CELL, y1 = y0 + GRASS_CELL;
	s_cellVerts.clear();
	int32 numTufts = 0;
	float minZ = 100000.0f, maxZ = -100000.0f;

	for(int32 n = 0; n < s_nNear && numTufts < MAX_TUFTS_PER_CELL; n++){
		const NearBuilding &b = s_aNear[n];
		if(!BuildingTouchesCell(b, cx, cy))
			continue;
		const CMatrix &mat = b.entity->GetMatrix();
		const std::vector<GrassTri> &tris = b.model->tris;
		for(uint32 t = 0; t < tris.size() && numTufts < MAX_TUFTS_PER_CELL; t++){
			const GrassTri &tri = tris[t];
			const CVector p0 = mat * CVector(tri.p[0].x, tri.p[0].y, tri.p[0].z);
			const CVector p1 = mat * CVector(tri.p[1].x, tri.p[1].y, tri.p[1].z);
			const CVector p2 = mat * CVector(tri.p[2].x, tri.p[2].y, tri.p[2].z);
			if(Max(p0.x, Max(p1.x, p2.x)) < x0 || Min(p0.x, Min(p1.x, p2.x)) >= x1 ||
			   Max(p0.y, Max(p1.y, p2.y)) < y0 || Min(p0.y, Min(p1.y, p2.y)) >= y1)
				continue;
			CVector normal = CrossProduct(p1 - p0, p2 - p0);
			const float twiceArea = normal.Magnitude();
			if(twiceArea < 0.04f)
				continue;
			normal *= 1.0f / twiceArea;
			if(normal.z < 0.0f)
				normal = -normal;
			if(normal.z < GRASS_MIN_UP)
				continue;

			const GroundTex &ground = s_aGround[tri.ground];
			const GrassProfile &profile = s_aProfiles[ground.profile];
			// Fewer tufts as the ground gets steeper.
			const float slope = 0.25f + 0.75f * (normal.z - GRASS_MIN_UP) / (1.0f - GRASS_MIN_UP);
			const float expected = 0.5f * twiceArea * set.density * profile.density * slope;
			// Seeded by the triangle itself: the same tufts whichever cell is built first.
			const CVector mid = (p0 + p1 + p2) * (1.0f / 3.0f);
			uint32 seed = GrassHash((uint32)(int32)(mid.x * 8.0f) * 73856093U ^
			                        (uint32)(int32)(mid.y * 8.0f) * 19349663U ^
			                        (uint32)(int32)(mid.z * 8.0f) * 83492791U);
			int32 count = (int32)expected;
			if(GrassRand(seed) < expected - count)
				count++;
			count = Min(count, MAX_TUFTS_PER_TRIANGLE);

			for(int32 i = 0; i < count && numTufts < MAX_TUFTS_PER_CELL; i++){
				uint32 rng = GrassHash(seed + (uint32)i * 0x51ED27U);
				// Uniform point on the triangle.
				const float s = Sqrt(GrassRand(rng));
				const float r = GrassRand(rng);
				const float b0 = 1.0f - s, b1 = s * (1.0f - r), b2 = s * r;
				const CVector pos = p0 * b0 + p1 * b1 + p2 * b2;
				// Half-open interval: a tuft on a cell border belongs to exactly one cell.
				if(pos.x < x0 || pos.x >= x1 || pos.y < y0 || pos.y >= y1)
					continue;

				const float u = tri.t[0].u * b0 + tri.t[1].u * b1 + tri.t[2].u * b2;
				const float v = tri.t[0].v * b0 + tri.t[1].v * b1 + tri.t[2].v * b2;
				const int32 gx = (int32)((u - floorf(u)) * GROUND_GRID) & (GROUND_GRID - 1);
				const int32 gy = (int32)((v - floorf(v)) * GROUND_GRID) & (GROUND_GRID - 1);
				const int32 block = gy * GROUND_GRID + gx;
				if(!ground.grassy[block])
					continue;

				const float prelit[3] = {
					(tri.c[0].red * b0 + tri.c[1].red * b1 + tri.c[2].red * b2) / 255.0f,
					(tri.c[0].green * b0 + tri.c[1].green * b1 + tri.c[2].green * b2) / 255.0f,
					(tri.c[0].blue * b0 + tri.c[1].blue * b1 + tri.c[2].blue * b2) / 255.0f
				};
				const float colour[3] = {
					ground.colour[block][0] / 255.0f,
					ground.colour[block][1] / 255.0f,
					ground.colour[block][2] / 255.0f
				};
				AddTuft(pos, normal, profile, set.quads, prelit, colour, rng);
				minZ = Min(minZ, pos.z);
				maxZ = Max(maxZ, pos.z + profile.height * 1.25f);
				numTufts++;
			}
		}
	}

	cell->used = true;
	cell->cx = cx;
	cell->cy = cy;
	cell->lastUsed = CTimer::GetFrameCounter();

	// Keep the last drawable cell until its replacement is ready. An empty build is valid.
	void *buffer = nil;
	if(!s_cellVerts.empty()){
		buffer = CustomPipes::CreateGrassCellBuffer(&s_cellVerts[0], (int32)s_cellVerts.size());
		if(!buffer){
			if(cell->failedSignature != signature)
				debug("Grass: vertex buffer failed for cell (%d, %d); retry scheduled.\n", cx, cy);
			cell->failedSignature = signature;
			cell->failedAt = CTimer::GetTimeInMillisecondsPauseMode();
			return;
		}
	}
	CustomPipes::DestroyGrassCellBuffer(cell->buffer);
	cell->buffer = buffer;
	cell->numQuads = (int32)s_cellVerts.size() / 4;
	cell->signature = signature;
	cell->failedSignature = 0;
	cell->minZ = minZ;
	cell->maxZ = maxZ;
}

static void
ClearCells(void)
{
	for(int32 i = 0; i < MAX_GRASS_CELLS; i++){
		CustomPipes::DestroyGrassCellBuffer(s_aCells[i].buffer);
		s_aCells[i] = GrassCell{};
	}
}

// ---------------------------------------------------------------- front end

static bool
UseLowGrass(void)
{
	if(CGrass::Quality == CGrass::QUALITY_LOW)
		return true;
	if(CGrass::Quality == CGrass::QUALITY_HIGH)
		return false;
#ifdef ACE_SKY_WEATHER
	return CustomPipes::IsSkyLowQuality(CSkyFx::QUALITY_AUTO);	// Intel adapters
#else
	return false;
#endif
}

// Drops every cached model and cell; they are rebuilt from the loaded geometry as needed.
static void
ForgetGrassModels(void)
{
	ClearCells();
	for(int32 i = 0; i < MAX_GRASS_MODELS; i++){
		s_aModels[i].modelId = 0;
		s_aModels[i].tris.clear();
	}
	memset(s_aBare, 0, sizeof(s_aBare));
	s_solidTex.clear();
	s_nNear = 0;
}

void
CGrass::Shutdown(void)
{
	ClearCells();
	for(int32 i = 0; i < MAX_GRASS_MODELS; i++){
		s_aModels[i].modelId = 0;
		std::vector<GrassTri>().swap(s_aModels[i].tris);
	}
	std::vector<GrassTri>().swap(s_scratchModel.tris);
	std::vector<SolidTexEntry>().swap(s_solidTex);
	std::vector<TriKey>().swap(s_covers);
	std::vector<uint32>().swap(s_grassOrder);
	std::vector<int32>().swap(s_grassUp);
	memset(s_aBare, 0, sizeof(s_aBare));
	std::vector<GrassVertex>().swap(s_cellVerts);
	s_nGround = 0;
	s_nNear = 0;
	if(s_pTuftTex){
		RwTextureDestroy(s_pTuftTex);
		s_pTuftTex = nil;
	}
	s_bTuftTexFailed = false;
	CustomPipes::DestroyGrassResources();
}

void
CGrass::Render(void)
{
	if(!Enable || Scene.camera == nil || gbShowCollisionPolys)
		return;
#ifdef EXTENDED_PIPELINES
	if(CustomPipes::bRenderingEnvMap)
		return;
#endif
	if(CGame::IsInInterior() || !CGame::CanSeeOutSideFromCurrArea())
		return;
	RwTexture *tuft = GetTuftTexture();
	if(tuft == nil)
		return;
	{
		int32 renderKey = gBackfaceCulling ? 1 : 0;
#ifdef NEW_RENDERER
		if(gbNewRenderer)
			renderKey |= 2;
#endif
		static int32 s_lastRenderKey = -1;
		if(renderKey != s_lastRenderKey){
			if(s_lastRenderKey != -1)
				ForgetGrassModels();
			s_lastRenderKey = renderKey;
		}
	}

	const bool low = UseLowGrass();
	const GrassSettings &set = s_aSettings[low ? 0 : 1];
	const uint32 settingsKey = low ? 0x1001U : 0x2002U;
	const uint32 frame = CTimer::GetFrameCounter();
	const uint32 now = CTimer::GetTimeInMillisecondsPauseMode();
	const CVector cam = TheCamera.GetPosition();

	// A cell counts as in range by its nearest point; a building touching its farthest
	// corner can be one cell diagonal (16 * sqrt 2 m) further out.
	ScanBuildings(cam, set.range + 2.0f * GRASS_CELL);
	if(s_nNear == 0)
		return;

	struct Pending { int32 cx, cy; uint32 signature; float dist; GrassCell *cell; };
	static Pending pending[MAX_GRASS_CELLS];
	static GrassCell *draw[MAX_GRASS_CELLS];
	int32 numPending = 0, numDraw = 0;

	const int32 cx0 = (int32)floorf((cam.x - set.range) / GRASS_CELL);
	const int32 cx1 = (int32)floorf((cam.x + set.range) / GRASS_CELL);
	const int32 cy0 = (int32)floorf((cam.y - set.range) / GRASS_CELL);
	const int32 cy1 = (int32)floorf((cam.y + set.range) / GRASS_CELL);
	for(int32 cy = cy0; cy <= cy1; cy++)
		for(int32 cx = cx0; cx <= cx1; cx++){
			const float x0 = (float)(cx * GRASS_CELL), y0 = (float)(cy * GRASS_CELL);
			const float dx = cam.x - Clamp(cam.x, x0, x0 + GRASS_CELL);
			const float dy = cam.y - Clamp(cam.y, y0, y0 + GRASS_CELL);
			const float dist = Sqrt(dx * dx + dy * dy);
			if(dist > set.range)
				continue;
			float top;
			const uint32 signature = CellSignature(cx, cy, settingsKey, &top);
			// Nothing to grow on, or the camera is a whole draw distance above the ground here.
			if(signature == 0 || cam.z - top > set.range)
				continue;

			GrassCell *cell = FindCell(cx, cy);
			if(cell)
				cell->lastUsed = frame;
			const bool retryPending = cell && cell->failedSignature == signature && now - cell->failedAt < GRASS_CELL_RETRY_MS;
			if(!retryPending && (cell == nil || cell->signature != signature) && numPending < MAX_GRASS_CELLS){
				Pending &p = pending[numPending++];
				p.cx = cx;
				p.cy = cy;
				p.signature = signature;
				p.dist = dist;
				p.cell = cell;
			}
			// A stale cell keeps drawing its old tufts until it is rebuilt.
			if(cell && numDraw < MAX_GRASS_CELLS)
				draw[numDraw++] = cell;
		}

	// Build the nearest cells first, a few per frame, so streaming in never causes a hitch.
	for(int32 n = 0; n < set.buildsPerFrame && numPending > 0; n++){
		int32 best = 0;
		for(int32 i = 1; i < numPending; i++)
			if(pending[i].dist < pending[best].dist)
				best = i;
		Pending p = pending[best];
		pending[best] = pending[--numPending];
		GrassCell *cell = p.cell ? p.cell : AllocCell();
		if(cell == nil)
			break;
		BuildCell(cell, p.cx, p.cy, p.signature, set);
		if(p.cell == nil && numDraw < MAX_GRASS_CELLS)
			draw[numDraw++] = cell;
	}
	if(numDraw == 0)
		return;

	CustomPipes::GrassFrameParams params;
	params.eye[0] = cam.x;
	params.eye[1] = cam.y;
	params.eye[2] = cam.z;
	params.eye[3] = set.range;
	// Vice City's wind has a strength but no direction. The time wraps where both sway
	// frequencies of the vertex shader complete whole cycles.
	params.wind[0] = 0.8f;
	params.wind[1] = 0.6f;
	params.wind[2] = 0.02f + 0.10f * Clamp(CWeather::Wind, 0.0f, 1.0f);
	params.wind[3] = fmodf(CTimer::GetTimeInMilliseconds() * 0.001f, TWOPI * 10.0f);
	params.fade[0] = 1.0f / set.fadeSpan;
	params.fade[1] = set.thinning;
	params.fade[2] = GRASS_OFFSET_RANGE;
	params.fade[3] = GRASS_ROOT_BRIGHTNESS;
	// The ambient light the prelit world gets (SetAmbientColours).
	params.light[0] = CTimeCycle::GetAmbientRed() * CCoronas::LightsMult;
	params.light[1] = CTimeCycle::GetAmbientGreen() * CCoronas::LightsMult;
	params.light[2] = CTimeCycle::GetAmbientBlue() * CCoronas::LightsMult;
	params.light[3] = Brightness;
	CVehicle *vehicle = FindPlayerVehicle();
	CVector pusher = vehicle ? vehicle->GetPosition() : FindPlayerCoors();
	if(vehicle == nil)
		pusher.z -= 1.0f;	// the ped's position is at its waist
	params.pusher[0] = pusher.x;
	params.pusher[1] = pusher.y;
	params.pusher[2] = pusher.z;
	params.pusher[3] = 1.0f / (vehicle ? Max(vehicle->GetBoundRadius() * 0.8f, 1.5f) : 0.9f);
	params.tuft = tuft;

	PUSH_RENDERGROUP("CGrass::Render");
	void *prevCull = nil, *prevVertexAlpha = nil, *prevFog = nil;
	RwRenderStateGet(rwRENDERSTATECULLMODE, &prevCull);
	RwRenderStateGet(rwRENDERSTATEVERTEXALPHAENABLE, &prevVertexAlpha);
	RwRenderStateGet(rwRENDERSTATEFOGENABLE, &prevFog);
	RwRenderStateSet(rwRENDERSTATECULLMODE, (void*)rwCULLMODECULLNONE);
	RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, (void*)FALSE);
	RwRenderStateSet(rwRENDERSTATEFOGENABLE, (void*)TRUE);
	RwRenderStateSet(rwRENDERSTATEZTESTENABLE, (void*)TRUE);
	RwRenderStateSet(rwRENDERSTATEZWRITEENABLE, (void*)TRUE);

	if(CustomPipes::BeginGrass(params, MAX_QUADS_PER_CELL)){
		const float halfCell = 0.5f * GRASS_CELL;
		for(int32 i = 0; i < numDraw; i++){
			const GrassCell *cell = draw[i];
			if(cell->buffer == nil || cell->numQuads <= 0 || cam.z - cell->maxZ > set.range)
				continue;
			const float halfZ = 0.5f * (cell->maxZ - cell->minZ);
			const CVector centre(cell->cx * GRASS_CELL + halfCell, cell->cy * GRASS_CELL + halfCell, cell->minZ + halfZ);
			// One metre of slack for tufts that lean or sway over the border.
			if(!TheCamera.IsSphereVisible(centre, Sqrt(2.0f * halfCell * halfCell + halfZ * halfZ) + 1.0f))
				continue;
			CustomPipes::DrawGrassCell(cell->buffer, cell->numQuads);
		}
		CustomPipes::EndGrass();
	}

	RwRenderStateSet(rwRENDERSTATECULLMODE, prevCull);
	RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, prevVertexAlpha);
	RwRenderStateSet(rwRENDERSTATEFOGENABLE, prevFog);
	POP_RENDERGROUP();
}

#else

void CGrass::Render(void) {}
void CGrass::Shutdown(void) {}

#endif
#endif

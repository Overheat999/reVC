#include "common.h"

#ifdef EXTENDED_RENDER_DISTANCE

#include "DistantCars.h"
#include "Camera.h"
#include "Clock.h"
#include "Coronas.h"
#include "Game.h"
#include "PathFind.h"
#include "PlayerInfo.h"
#include "RenderBuffer.h"
#include "Timecycle.h"
#include "Timer.h"
#include "Vehicle.h"
#include "VisibilityPlugins.h"
#include "Weather.h"
#include "Zones.h"

#include <math.h>
#include <vector>

bool CDistantCars::gbEnabled = true;

namespace
{
constexpr int32 kMaxDistantCars = 1024;
constexpr float kMinSegmentLen = 8.0f;
constexpr float kNodeEndMargin = 3.2f;
constexpr float kBoxMaxDrawDist = 920.0f;
constexpr float kGridCellSize = 256.0f;
constexpr float kGridOrigin = -3072.0f;
constexpr int32 kGridDim = 24;

struct DistantRoadSegment
{
	uint16 nodeA;
	uint16 nodeB;
	CVector posA;
	CVector center;
	CVector fwd;
	CVector right;
	float length;
	float radius;
	float dividerHalfW;
	uint8 numLeftLanes;
	uint8 numRightLanes;
	uint8 spawnRate;
	uint8 speedLimit;
	uint32 seed;
};

struct DistantCarInstance
{
	CVector pos;
	CVector fwd;
	CVector right;
	float distCam;
	float bodyAlpha;
	float lightAlpha;
	uint8 paintIdx;
};

static std::vector<DistantRoadSegment> s_roadSegments;
static std::vector<DistantCarInstance> s_visibleCars;
static std::vector<uint32> s_roadGridCells[kGridDim * kGridDim];
static float s_fMaxSegRadius = 64.0f;
static bool s_bRoadCacheBuilt = false;

static inline int32
CoordToGridCell(float v)
{
	return Clamp((int32)Floor((v - kGridOrigin) / kGridCellSize), 0, kGridDim - 1);
}

static const uint8 kCarPalette[10][3] = {
	{ 168,  46,  42 }, // coral red
	{  48,  86, 138 }, // ocean blue
	{ 212, 198, 168 }, // cream white
	{  56,  62,  68 }, // charcoal
	{ 148, 154, 160 }, // metallic silver
	{ 186, 136,  44 }, // taxi gold
	{  42, 108,  84 }, // teal green
	{ 118,  44,  78 }, // burgundy
	{ 196, 110,  58 }, // sunset orange
	{  92,  82,  68 }, // warm bronze
};

static inline uint32
HashU32(uint32 x)
{
	x ^= x >> 16;
	x *= 0x7feb352du;
	x ^= x >> 15;
	x *= 0x846ca68bu;
	x ^= x >> 16;
	return x;
}

static inline void
SetIm3DVert(RwIm3DVertex *v, const CVector &p, uint8 r, uint8 g, uint8 b, uint8 a, float u = 0.0f, float vCoord = 0.0f)
{
	RwIm3DVertexSetPos(v, p.x, p.y, p.z);
	RwIm3DVertexSetRGBA(v, r, g, b, a);
	RwIm3DVertexSetU(v, u);
	RwIm3DVertexSetV(v, vCoord);
}

static CCarPathLink *
FindCarLinkForEdge(int32 linkIdx)
{
	if(linkIdx < 0 || linkIdx >= NUM_PATHCONNECTIONS)
		return nil;
	int16 connIdx = ThePaths.m_carPathConnections[linkIdx];
	if(connIdx >= 0 && connIdx < ThePaths.m_numCarPathLinks)
		return &ThePaths.m_carPathLinks[connIdx];
	return nil;
}

static bool
ShouldExcludeDistantRoadPoint(const CVector &pt)
{
	if(CZone *infoZone = CTheZones::FindInformationZoneForPosition(&pt)){
		if(strncmp(infoZone->name, "GOLF", 4) == 0 && pt.z < 16.0f)
			return true;
		if(strcmp(infoZone->name, "AIRPORT") == 0)
			return true;
	}
	// GOLFC and A_PORT use ZONE_DEFAULT (0), so include default zones in lookup.
	if(CZone *navZone = CTheZones::FindSmallestNavigationZoneForPosition(&pt, true, true)){
		if(strcmp(navZone->name, "GOLFC") == 0 && pt.z < 16.0f)
			return true;
		if(strcmp(navZone->name, "A_PORT") == 0 && pt.y < -250.0f)
			return true;
	}
	// Cover runway/apron/terminal edges just outside info/nav zone boxes without touching eastern avenues (x > -1200).
	if(pt.x >= -1960.0f && pt.x <= -1200.0f && pt.y >= -1800.0f && pt.y <= -260.0f)
		return true;
	return false;
}

static void
BuildRoadSegmentCache(void)
{
	s_roadSegments.clear();
	for(int32 g = 0; g < kGridDim * kGridDim; g++)
		s_roadGridCells[g].clear();
	s_fMaxSegRadius = 64.0f;
	if(ThePaths.m_numCarPathNodes <= 0)
		return;

	s_roadSegments.reserve(ThePaths.m_numCarPathNodes);

	for(int32 i = 0; i < ThePaths.m_numCarPathNodes; i++){
		CPathNode &nodeA = ThePaths.m_pathNodes[i];
		if(nodeA.bWaterPath || nodeA.numLinks == 0)
			continue;

		CVector posA = nodeA.GetPosition();
		if(posA.z <= -1.0f)
			continue;

		for(int32 l = 0; l < nodeA.numLinks; l++){
			int32 linkSlot = nodeA.firstLink + l;
			uint16 nodeBIdx = ThePaths.ConnectedNode(linkSlot);
			if(nodeBIdx <= (uint16)i || nodeBIdx >= (uint16)ThePaths.m_numCarPathNodes)
				continue;

			CPathNode &nodeB = ThePaths.m_pathNodes[nodeBIdx];
			if(nodeB.bWaterPath)
				continue;

			CVector posB = nodeB.GetPosition();
			if(posB.z <= -1.0f)
				continue;

			CVector delta = posB - posA;
			float len = delta.Magnitude();
			float len2D = Sqrt(SQR(delta.x) + SQR(delta.y));
			if(len < kMinSegmentLen || len2D < 4.0f)
				continue;

			DistantRoadSegment seg;
			seg.nodeA = (uint16)i;
			seg.nodeB = nodeBIdx;
			seg.posA = posA;
			seg.center = (posA + posB) * 0.5f;
			if(ShouldExcludeDistantRoadPoint(posA) ||
			   ShouldExcludeDistantRoadPoint(posB) ||
			   ShouldExcludeDistantRoadPoint(seg.center))
				continue;
			seg.fwd = delta * (1.0f / len);
			seg.right = CVector(delta.y / len2D, -delta.x / len2D, 0.0f);
			seg.length = len;
			seg.radius = len * 0.5f;
			seg.spawnRate = Min(nodeA.spawnRate, nodeB.spawnRate);
			if(seg.spawnRate == 0)
				continue;
			seg.speedLimit = Max(nodeA.speedLimit, nodeB.speedLimit);
			seg.seed = HashU32(((uint32)i << 16) ^ (uint32)nodeBIdx ^ 0x9e3779b9u);

			uint8 leftLanes = 1;
			uint8 rightLanes = 1;
			float divHalfW = Max(nodeA.GetDividerWidth(), nodeB.GetDividerWidth());
			if(CCarPathLink *clink = FindCarLinkForEdge(linkSlot)){
				// Match CarCtrl lane polarity: pathNodeIndex == nodeBIdx means the link is oriented A -> B.
				bool forwardMatchesB = (clink->pathNodeIndex == nodeBIdx);
				if(forwardMatchesB){
					rightLanes = (uint8)Max((int)0, (int)clink->numLeftLanes);
					leftLanes = (uint8)Max((int)0, (int)clink->numRightLanes);
				}else{
					rightLanes = (uint8)Max((int)0, (int)clink->numRightLanes);
					leftLanes = (uint8)Max((int)0, (int)clink->numLeftLanes);
				}
				if(leftLanes == 0 && rightLanes == 0)
					continue;
				if(clink->width > 0)
					divHalfW = Max(divHalfW, clink->width / (2.0f * 8.0f));
			}
			seg.numLeftLanes = (uint8)Min((int)leftLanes, 3);
			seg.numRightLanes = (uint8)Min((int)rightLanes, 3);
			seg.dividerHalfW = Clamp(divHalfW, 0.0f, 6.0f);

			uint32 segIdx = (uint32)s_roadSegments.size();
			s_roadSegments.push_back(seg);
			int32 gx = CoordToGridCell(seg.center.x);
			int32 gy = CoordToGridCell(seg.center.y);
			s_roadGridCells[gy * kGridDim + gx].push_back(segIdx);
			s_fMaxSegRadius = Max(s_fMaxSegRadius, seg.radius);
		}
	}
	s_bRoadCacheBuilt = true;
}

static float
ComputeNightLightIntensity(void)
{
	float hour = (float)CClock::GetHours() + (float)CClock::GetMinutes() / 60.0f;
	float timeFactor = 0.0f;
	if(hour >= 19.5f || hour < 5.5f)
		timeFactor = 1.0f;
	else if(hour >= 17.5f)
		timeFactor = (hour - 17.5f) / 2.0f;
	else if(hour < 7.0f)
		timeFactor = 1.0f - (hour - 5.5f) / 1.5f;

	float ambLum = (CTimeCycle::GetAmbientRed() + CTimeCycle::GetAmbientGreen() + CTimeCycle::GetAmbientBlue()) / 3.0f;
	float darkBoost = Clamp((0.45f - ambLum) * 2.0f, 0.0f, 1.0f);
	float rainBoost = Clamp(CWeather::Rain * 0.45f, 0.0f, 0.45f);
	return Clamp(Max(timeFactor, Max(darkBoost, rainBoost)), 0.0f, 1.0f);
}

static void
EmitSimpleCarHull(const DistantCarInstance &car, uint8 fogR, uint8 fogG, uint8 fogB, float boxBright)
{
	// 10-vertex, 14-triangle two-tier silhouette: lower body box + inset cabin top
	const CVector &f = car.fwd;
	const CVector &r = car.right;
	const CVector up(0.0f, 0.0f, 1.0f);

	const float halfLen = 2.05f;
	const float halfW = 0.90f;
	const float beltZ = 0.72f;
	const float roofZ = 1.32f;

	CVector flb = car.pos + f * halfLen - r * halfW;
	CVector frb = car.pos + f * halfLen + r * halfW;
	CVector rrb = car.pos - f * halfLen + r * halfW;
	CVector rlb = car.pos - f * halfLen - r * halfW;

	CVector flt = flb + up * beltZ;
	CVector frt = frb + up * beltZ;
	CVector rrt = rrb + up * beltZ;
	CVector rlt = rlb + up * beltZ;

	CVector cabF = car.pos + f * 0.80f + up * roofZ;
	CVector cabR = car.pos - f * 1.15f + up * roofZ;
	CVector rCab = r * 0.66f;

	CVector cfl = cabF - rCab;
	CVector cfr = cabF + rCab;
	CVector crr = cabR + rCab;
	CVector crl = cabR - rCab;

	const uint8 *pal = kCarPalette[car.paintIdx];
	float fogMix = Clamp((car.distCam - 260.0f) / 900.0f, 0.0f, 0.55f);
	uint8 bodyR = (uint8)Clamp((pal[0] * boxBright) * (1.0f - fogMix) + fogR * fogMix, 0.0f, 255.0f);
	uint8 bodyG = (uint8)Clamp((pal[1] * boxBright) * (1.0f - fogMix) + fogG * fogMix, 0.0f, 255.0f);
	uint8 bodyB = (uint8)Clamp((pal[2] * boxBright) * (1.0f - fogMix) + fogB * fogMix, 0.0f, 255.0f);
	uint8 darkR = (uint8)(bodyR * 0.55f);
	uint8 darkG = (uint8)(bodyG * 0.55f);
	uint8 darkB = (uint8)(bodyB * 0.55f);
	uint8 roofR = (uint8)Min(255, (int)(bodyR * 1.12f));
	uint8 roofG = (uint8)Min(255, (int)(bodyG * 1.12f));
	uint8 roofB = (uint8)Min(255, (int)(bodyB * 1.12f));
	uint8 a = (uint8)Clamp(car.bodyAlpha * 255.0f, 0.0f, 255.0f);

	// 12 verts, 18 tris (4 lower sides + 4 cabin sides + roof cap)
	RwImVertexIndex *idx = nil;
	RwIm3DVertex *v = nil;
	RenderBuffer::StartStoring(54, 12, &idx, &v);

	SetIm3DVert(&v[0],  flb, darkR, darkG, darkB, a);
	SetIm3DVert(&v[1],  frb, darkR, darkG, darkB, a);
	SetIm3DVert(&v[2],  rrb, darkR, darkG, darkB, a);
	SetIm3DVert(&v[3],  rlb, darkR, darkG, darkB, a);
	SetIm3DVert(&v[4],  flt, bodyR, bodyG, bodyB, a);
	SetIm3DVert(&v[5],  frt, bodyR, bodyG, bodyB, a);
	SetIm3DVert(&v[6],  rrt, bodyR, bodyG, bodyB, a);
	SetIm3DVert(&v[7],  rlt, bodyR, bodyG, bodyB, a);
	SetIm3DVert(&v[8],  cfl, roofR, roofG, roofB, a);
	SetIm3DVert(&v[9],  cfr, roofR, roofG, roofB, a);
	SetIm3DVert(&v[10], crr, roofR, roofG, roofB, a);
	SetIm3DVert(&v[11], crl, roofR, roofG, roofB, a);

	static const RwImVertexIndex kCarTris[54] = {
		// lower perimeter
		0, 1, 5,  0, 5, 4,
		1, 2, 6,  1, 6, 5,
		2, 3, 7,  2, 7, 6,
		3, 0, 4,  3, 4, 7,
		// cabin sides & windshield/rear glass
		4, 5, 9,  4, 9, 8,
		5, 6, 10, 5, 10, 9,
		6, 7, 11, 6, 11, 10,
		7, 4, 8,  7, 8, 11,
		// roof cap
		8, 9, 10, 8, 10, 11,
	};
	for(int32 k = 0; k < 54; k++)
		idx[k] = kCarTris[k];

	RenderBuffer::StopStoring();
}

static void
EmitLightQuad(const CVector &center, const CVector &camRight, const CVector &camUp, float halfSize,
              uint8 r, uint8 g, uint8 b, uint8 a)
{
	if(a < 4)
		return;
	RwImVertexIndex *idx = nil;
	RwIm3DVertex *v = nil;
	RenderBuffer::StartStoring(6, 4, &idx, &v);

	CVector rx = camRight * halfSize;
	CVector uy = camUp * halfSize;
	SetIm3DVert(&v[0], center - rx + uy, r, g, b, a, 0.0f, 0.0f);
	SetIm3DVert(&v[1], center + rx + uy, r, g, b, a, 1.0f, 0.0f);
	SetIm3DVert(&v[2], center + rx - uy, r, g, b, a, 1.0f, 1.0f);
	SetIm3DVert(&v[3], center - rx - uy, r, g, b, a, 0.0f, 1.0f);

	idx[0] = 0; idx[1] = 1; idx[2] = 2;
	idx[3] = 0; idx[4] = 2; idx[5] = 3;
	RenderBuffer::StopStoring();
}
} // namespace

void
CDistantCars::Init(void)
{
	gbEnabled = true;
	s_roadSegments.clear();
	s_visibleCars.clear();
	for(int32 g = 0; g < kGridDim * kGridDim; g++)
		s_roadGridCells[g].clear();
	s_fMaxSegRadius = 64.0f;
	s_bRoadCacheBuilt = false;
}

void
CDistantCars::Shutdown(void)
{
	s_roadSegments.clear();
	s_visibleCars.clear();
	for(int32 g = 0; g < kGridDim * kGridDim; g++)
		s_roadGridCells[g].clear();
	s_fMaxSegRadius = 64.0f;
	s_bRoadCacheBuilt = false;
}

void
CDistantCars::Render(void)
{
	if(!gbEnabled || CGame::IsInInterior())
		return;

	if(!s_bRoadCacheBuilt)
		BuildRoadSegmentCache();
	if(s_roadSegments.empty())
		return;

	CVector camPos = TheCamera.GetPosition();
	float vehFadeDist = Sqrt(Max(1.0f, CVisibilityPlugins::ms_vehicleFadeDist));
	float fadeInStart = Max(180.0f, vehFadeDist - 25.0f);
	CVehicle *pPlayVeh = FindPlayerVehicle();
	if(pPlayVeh && camPos.z > 145.0f &&
	   (pPlayVeh->IsHeli() || pPlayVeh->IsPlane() ||
#ifdef ACE_COMBAT_FLIGHT_MODEL
	    CVehicle::GetAircraftSpec(pPlayVeh) != nil ||
#endif
	    (pPlayVeh->pHandling && (pPlayVeh->pHandling->Flags & (HANDLING_IS_HELI | HANDLING_IS_PLANE))))){
		// Real traffic cuts out above z = 200 m while vehMult pushes fadeInStart to 325 m;
		// blend fadeInStart down to 145 m as altitude rises past 145-210 m so streets below stay populated.
		float airBlend = Clamp((camPos.z - 145.0f) / 65.0f, 0.0f, 1.0f);
		fadeInStart = fadeInStart * (1.0f - airBlend) + 145.0f * airBlend;
	}
	float fadeInEnd = fadeInStart + 55.0f;
	float maxDrawDist = Clamp(CTimeCycle::GetFarClip() * 0.94f, 600.0f, 1850.0f);
	float fadeOutStart = Max(fadeInEnd + 100.0f, maxDrawDist - 240.0f);

	double timeSec = (double)CTimer::GetTimeInMilliseconds() * 0.001;
	float nightLight = ComputeNightLightIntensity();
	float boxBright = Clamp(0.32f + ((CTimeCycle::GetAmbientRed() + CTimeCycle::GetAmbientGreen() + CTimeCycle::GetAmbientBlue()) / 3.0f) * 0.85f, 0.32f, 1.05f);

	s_visibleCars.clear();
	if((int32)s_visibleCars.capacity() < kMaxDistantCars)
		s_visibleCars.reserve(kMaxDistantCars);

	float queryMargin = maxDrawDist + s_fMaxSegRadius;
	int32 minGx = CoordToGridCell(camPos.x - queryMargin);
	int32 maxGx = CoordToGridCell(camPos.x + queryMargin);
	int32 minGy = CoordToGridCell(camPos.y - queryMargin);
	int32 maxGy = CoordToGridCell(camPos.y + queryMargin);
	int32 spanX = maxGx - minGx + 1;
	int32 spanY = maxGy - minGy + 1;
	size_t cellCount = (size_t)spanX * (size_t)spanY;
	size_t stride = 97u % cellCount;
	if(stride == 0)
		stride = 1;
	auto gcdSize = [](size_t a, size_t b) {
		while(b != 0) { size_t t = a % b; a = b; b = t; }
		return a;
	};
	while(gcdSize(stride, cellCount) != 1)
		stride++;

	for(size_t cellStep = 0; cellStep < cellCount && (int32)s_visibleCars.size() < kMaxDistantCars; cellStep++){
		size_t localCell = (cellStep * stride) % cellCount;
		int32 gx = minGx + (int32)(localCell % (size_t)spanX);
		int32 gy = minGy + (int32)(localCell / (size_t)spanX);
		const std::vector<uint32> &cellSegs = s_roadGridCells[gy * kGridDim + gx];
		for(size_t segItem = 0; segItem < cellSegs.size() && (int32)s_visibleCars.size() < kMaxDistantCars; segItem++){
			const DistantRoadSegment &seg = s_roadSegments[cellSegs[segItem]];
		if(ThePaths.m_pathNodes[seg.nodeA].bDisabled || ThePaths.m_pathNodes[seg.nodeB].bDisabled)
			continue;

		CVector toSeg = seg.center - camPos;
		float centerDistSq = toSeg.MagnitudeSqr();
		float minBand = Max(0.0f, fadeInStart - seg.radius);
		float maxBand = maxDrawDist + seg.radius;
		if(centerDistSq < SQR(minBand) || centerDistSq > SQR(maxBand))
			continue;

		if(!TheCamera.IsSphereVisible(seg.center, seg.radius + 4.0f))
			continue;

		float usableLen = seg.length - kNodeEndMargin * 2.0f;
		if(usableLen < 4.0f)
			continue;

		float spawnScale = Clamp((seg.spawnRate + 3.0f) / 14.0f, 0.35f, 1.0f);
		float carSpeed = 10.5f + seg.speedLimit * 4.2f; // ~10.5 .. 23 m/s

		auto emitLane = [&](int32 dirSign, uint8 laneCount) {
			if(laneCount == 0)
				return;
			bool twoWay = (seg.numLeftLanes > 0 && seg.numRightLanes > 0);
			CVector laneFwd = (dirSign > 0) ? seg.fwd : -seg.fwd;
			float spacing = 125.0f / spawnScale;
			float expectedCars = usableLen / spacing;

			for(uint8 lane = 0; lane < laneCount; lane++){
				float lateral = twoWay
					? ((dirSign > 0 ? 1.0f : -1.0f) * (seg.dividerHalfW + LANE_WIDTH * (0.48f + lane)))
					: ((lane - 0.5f * (laneCount - 1)) * LANE_WIDTH);
				CVector laneShift = seg.right * lateral;
				uint32 laneHash = HashU32(seg.seed ^ ((uint32)(dirSign > 0 ? 1 : 2) << 12) ^ ((uint32)lane << 4));
				int32 carsPerLane = (int32)expectedCars;
				if((expectedCars - (float)carsPerLane) > ((float)((laneHash >> 8) & 0xFFu) / 256.0f))
					carsPerLane++;
				carsPerLane = Clamp(carsPerLane, 0, 2);

				for(int32 c = 0; c < carsPerLane && (int32)s_visibleCars.size() < kMaxDistantCars; c++){
					uint32 carHash = HashU32(laneHash + (uint32)c * 0x9e3779b1u);
					float phase = (float)(carHash & 0xFFFFu) / 65535.0f;
					double jitterSpeed = (double)carSpeed * (0.90 + 0.20 * ((double)((carHash >> 16) & 255) / 255.0));
					float along = (float)fmod((double)phase * (double)seg.length + timeSec * jitterSpeed, (double)seg.length);
					if(dirSign < 0)
						along = seg.length - along;
					if(along < kNodeEndMargin || along > seg.length - kNodeEndMargin)
						continue;

					CVector pos = seg.posA + seg.fwd * along + laneShift;
					pos.z += 0.25f;

					float d = (pos - camPos).Magnitude();
					if(d < fadeInStart || d > maxDrawDist)
						continue;

					float inFrac = Clamp((d - fadeInStart) / Max(1.0f, fadeInEnd - fadeInStart), 0.0f, 1.0f);
					float outFrac = (d > fadeOutStart) ? Clamp((maxDrawDist - d) / Max(1.0f, maxDrawDist - fadeOutStart), 0.0f, 1.0f) : 1.0f;
					float alpha = inFrac * outFrac;
					if(alpha <= 0.02f)
						continue;

					float bodyAlpha = alpha * ((d > kBoxMaxDrawDist) ? 0.0f : Clamp((kBoxMaxDrawDist - d) / 140.0f, 0.0f, 1.0f));
					float lightAlpha = alpha * nightLight;
					if(bodyAlpha <= 0.03f && lightAlpha <= 0.03f)
						continue;

					DistantCarInstance inst;
					inst.pos = pos;
					inst.fwd = laneFwd;
					inst.right = (dirSign > 0) ? seg.right : -seg.right;
					inst.distCam = d;
					inst.bodyAlpha = bodyAlpha;
					inst.lightAlpha = lightAlpha;
					inst.paintIdx = (uint8)((carHash >> 24) % 10);
					s_visibleCars.push_back(inst);
				}
			}
		};

		emitLane(1, seg.numRightLanes);
		emitLane(-1, seg.numLeftLanes);
		}
	}

	if(s_visibleCars.empty())
		return;

	void *prevZTest = nil;
	void *prevZWrite = nil;
	void *prevVtxAlpha = nil;
	void *prevFogEnable = nil;
	void *prevFogColor = nil;
	void *prevTexRaster = nil;
	void *prevSrcBlend = nil;
	void *prevDestBlend = nil;
	void *prevCullMode = nil;

	RwRenderStateGet(rwRENDERSTATEZTESTENABLE, &prevZTest);
	RwRenderStateGet(rwRENDERSTATEZWRITEENABLE, &prevZWrite);
	RwRenderStateGet(rwRENDERSTATEVERTEXALPHAENABLE, &prevVtxAlpha);
	RwRenderStateGet(rwRENDERSTATEFOGENABLE, &prevFogEnable);
	RwRenderStateGet(rwRENDERSTATEFOGCOLOR, &prevFogColor);
	RwRenderStateGet(rwRENDERSTATETEXTURERASTER, &prevTexRaster);
	RwRenderStateGet(rwRENDERSTATESRCBLEND, &prevSrcBlend);
	RwRenderStateGet(rwRENDERSTATEDESTBLEND, &prevDestBlend);
	RwRenderStateGet(rwRENDERSTATECULLMODE, &prevCullMode);

	// Pass 1: Low-poly vehicle hulls (260m .. 920m)
	uint8 fogR = (uint8)Clamp(CTimeCycle::GetFogRed(), 0, 255);
	uint8 fogG = (uint8)Clamp(CTimeCycle::GetFogGreen(), 0, 255);
	uint8 fogB = (uint8)Clamp(CTimeCycle::GetFogBlue(), 0, 255);

	RwRenderStateSet(rwRENDERSTATEZTESTENABLE, (void*)TRUE);
	RwRenderStateSet(rwRENDERSTATEZWRITEENABLE, (void*)TRUE);
	RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, (void*)TRUE);
	RwRenderStateSet(rwRENDERSTATEFOGENABLE, (void*)TRUE);
	RwRenderStateSet(rwRENDERSTATEFOGCOLOR, (void*)(uintptr)RWRGBALONG(fogR, fogG, fogB, 255));
	RwRenderStateSet(rwRENDERSTATESRCBLEND, (void*)rwBLENDSRCALPHA);
	RwRenderStateSet(rwRENDERSTATEDESTBLEND, (void*)rwBLENDINVSRCALPHA);
	RwRenderStateSet(rwRENDERSTATETEXTURERASTER, nil);
	RwRenderStateSet(rwRENDERSTATECULLMODE, (void*)rwCULLMODECULLNONE);

	// Pass 1a: Opaque hulls (alpha >= 0.85) write depth cleanly
	RenderBuffer::ClearRenderBuffer();
	for(size_t i = 0; i < s_visibleCars.size(); i++){
		if(s_visibleCars[i].bodyAlpha >= 0.85f)
			EmitSimpleCarHull(s_visibleCars[i], fogR, fogG, fogB, boxBright);
	}
	RenderBuffer::RenderStuffInBuffer();

	// Pass 1b: Fading hulls (0.03 < alpha < 0.85) blend without writing depth
	RwRenderStateSet(rwRENDERSTATEZWRITEENABLE, (void*)FALSE);
	RenderBuffer::ClearRenderBuffer();
	for(size_t i = 0; i < s_visibleCars.size(); i++){
		float a = s_visibleCars[i].bodyAlpha;
		if(a > 0.03f && a < 0.85f)
			EmitSimpleCarHull(s_visibleCars[i], fogR, fogG, fogB, boxBright);
	}
	RenderBuffer::RenderStuffInBuffer();

	// Pass 2: Additive headlight / taillight flow streams
	if(gpCoronaTexture[0] && nightLight > 0.05f){
		RwRenderStateSet(rwRENDERSTATEZWRITEENABLE, (void*)FALSE);
		RwRenderStateSet(rwRENDERSTATEFOGCOLOR, (void*)(uintptr)RWRGBALONG(0, 0, 0, 255));
		RwRenderStateSet(rwRENDERSTATEDESTBLEND, (void*)rwBLENDONE);
		RwRenderStateSet(rwRENDERSTATETEXTURERASTER, RwTextureGetRaster(gpCoronaTexture[0]));

		CVector camRight = TheCamera.GetRight();
		CVector camUp = TheCamera.GetUp();
		const CVector worldUp(0.0f, 0.0f, 1.0f);

		RenderBuffer::ClearRenderBuffer();
		for(size_t i = 0; i < s_visibleCars.size(); i++){
			const DistantCarInstance &car = s_visibleCars[i];
			if(car.lightAlpha <= 0.03f)
				continue;

			CVector toCarDir = (car.pos - camPos) * (1.0f / Max(1.0f, car.distCam));
			float facingDot = DotProduct(car.fwd, toCarDir); // < 0 means approaching camera

			float headFactor = Clamp(0.55f - facingDot * 0.45f, 0.22f, 1.0f);
			float tailFactor = Clamp(0.55f + facingDot * 0.45f, 0.25f, 1.0f);
			float quadHalf = Clamp(0.58f + car.distCam * 0.0023f, 0.58f, 3.6f);

			uint8 headA = (uint8)Clamp(car.lightAlpha * headFactor * 235.0f, 0.0f, 255.0f);
			uint8 tailA = (uint8)Clamp(car.lightAlpha * tailFactor * 230.0f, 0.0f, 255.0f);

			CVector fPos = car.pos + car.fwd * 2.10f + worldUp * 0.52f;
			CVector rPos = car.pos - car.fwd * 2.10f + worldUp * 0.60f;
			CVector lat  = car.right * 0.66f;

			EmitLightQuad(fPos - lat, camRight, camUp, quadHalf, 255, 240, 196, headA);
			EmitLightQuad(fPos + lat, camRight, camUp, quadHalf, 255, 240, 196, headA);
			EmitLightQuad(rPos - lat, camRight, camUp, quadHalf * 0.92f, 255, 36, 20, tailA);
			EmitLightQuad(rPos + lat, camRight, camUp, quadHalf * 0.92f, 255, 36, 20, tailA);
		}
		RenderBuffer::RenderStuffInBuffer();
	}

	RwRenderStateSet(rwRENDERSTATECULLMODE, prevCullMode);
	RwRenderStateSet(rwRENDERSTATEDESTBLEND, prevDestBlend);
	RwRenderStateSet(rwRENDERSTATESRCBLEND, prevSrcBlend);
	RwRenderStateSet(rwRENDERSTATETEXTURERASTER, prevTexRaster);
	RwRenderStateSet(rwRENDERSTATEFOGCOLOR, prevFogColor);
	RwRenderStateSet(rwRENDERSTATEFOGENABLE, prevFogEnable);
	RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, prevVtxAlpha);
	RwRenderStateSet(rwRENDERSTATEZWRITEENABLE, prevZWrite);
	RwRenderStateSet(rwRENDERSTATEZTESTENABLE, prevZTest);
}

#endif // EXTENDED_RENDER_DISTANCE

#include "common.h"

#ifdef USS_NIMITZ_CARRIER

#include <cmath>
#include "NimitzMgr.h"
#include "Automobile.h"
#include "Building.h"
#include "CarCtrl.h"
#include "Collision.h"
#include "CutsceneMgr.h"
#include "DMAudio.h"
#include "Entity.h"
#include "Font.h"
#include "ForkText.h"
#include "Frontend.h"
#include "Hud.h"
#include "InteractPoints.h"
#include "Messages.h"
#include "ModelIndices.h"
#include "ModelInfo.h"
#include "Object.h"
#include "Pad.h"
#include "Ped.h"
#include "PlayerInfo.h"
#include "PlayerPed.h"
#include "Pools.h"
#include "Radar.h"
#include "RadarIcons.h"
#include "Replay.h"
#include "SpecialFX.h"
#include "Streaming.h"
#include "Text.h"
#include "Timer.h"
#include "Vehicle.h"
#include "UiFocus.h"
#include "World.h"
#include "soundlist.h"

namespace {

// ============================================================================
// 1. Carrier Geometry & Timing Constants (Site 2: NW Ocean, Yaw = 180 deg)
// ============================================================================
static const CVector kCarrierOrigin(-1780.0f, 1050.0f, 4.0f);
static const float   kCarrierYawDeg       = 180.0f; // Local +Y -> World -Y (Stern), Local -Y -> World +Y (Bow North)

static const float   kActivateDist        = 540.0f; // Spawn dynamic parts & display aircraft within 540 m
static const float   kDeactivateDist      = 760.0f; // Despawn unowned parts & aircraft beyond 760 m
static const float   kInteractRange       = 250.0f; // Max carrier-center distance for markers & hotkeys

static const float   kElevUpOriginZ       =   4.0f;
static const float   kElevDownOriginZ     = -10.0f; // Keep the original 14 m stroke.
static const float   kElevSpeedMps        =   2.8f; // 5.0 s full travel
static const float   kElevTopLocalZ       =  25.16f; // Search centre only; the actual COL supplies the height.

static const float   kJbdDownPitchDeg     =   0.0f;
static const float   kJbdUpPitchDeg       =  60.0f; // Positive X rotation lifts local +Y panel upward
static const float   kJbdSpeedDegPerSec   =  30.0f; // 2.0 s full travel

static const uint32  kAircraftRespawnMs   = 90000;  // 90 s respawn cooldown after player takes/destroys a slot
static const float   kSpotClearRadius     =  10.0f; // Do not spawn on top of existing vehicle/player
static const float   kSlotDriftDistSq     = 144.0f; // 12 m drift hands ownership to world
static const float   kSlotVerticalDrift   =   5.0f;
static const float   kRespawnPlayerSafeSq = 256.0f; // 16 m player standoff before respawning a taken slot

static const uint32  kMarkerIdBase        = 0x4E4D5430u; // 'NMT0'

// Consoles: one ring on the deck, used by standing at it and pressing G.
static const InteractKind kElevatorConsole = {  40, 170, 255, 175, 1.35f, 1024, 0.15f, false, 2.2f, 2.5f, 0.0f };
static const InteractKind kJbdConsole      = { 255, 160,  40, 185, 1.35f, 1024, 0.15f, false, 2.2f, 2.5f, 0.0f };

enum {
	NUM_ELEVATORS = 4,
	NUM_JBDS      = 4,
};

enum eNimitzSpotZone {
	ZONE_FLIGHT_DECK = 0,
	ZONE_HANGAR_DECK = 1,
	ZONE_WATERLINE   = 2,
};

struct ElevatorDef {
	const char *modelName;
	// Local footprint AABB from nimitz.col (used to compute world AABB at Yaw=180)
	float locMinX, locMaxX;
	float locMinY, locMaxY;
	// Control console local positions (Flight Deck & Hangar Deck)
	float ctrlDeckLocX,   ctrlDeckLocY,   ctrlDeckLocZ;
	float ctrlHangarLocX, ctrlHangarLocY, ctrlHangarLocZ;
};

static const ElevatorDef kElevatorDefs[NUM_ELEVATORS] = {
	{ "wnimitze1", -49.23f, -26.30f, -44.95f, -12.29f,  -24.0f, -28.5f, 25.16f,  -23.5f, -28.5f, 11.36f },
	{ "wnimitze2", -48.53f, -26.30f,  14.75f,  47.41f,  -24.0f,  31.0f, 25.16f,  -23.5f,  31.0f, 11.36f },
	{ "wnimitze3", -48.47f, -26.70f, 116.58f, 148.32f,  -24.0f, 132.5f, 25.16f,  -23.5f, 132.5f, 11.36f },
	{ "wnimitze4",  23.38f,  45.62f, 121.55f, 154.21f,   20.5f, 138.0f, 25.16f,   20.5f, 138.0f, 11.36f },
};

struct JbdDef {
	const char *modelName;
	float locX, locY, locZ;
	float deltaYawDeg;
};

static const JbdDef kJbdDefs[NUM_JBDS] = {
	{ "wnimitzn", -24.455445f, -49.780002f, 25.20f, -1.0f },
	{ "wnimitzn",   0.444825f, -42.732925f, 25.20f, -1.0f },
	{ "wnimitzn",  19.512828f,  83.092491f, 25.20f, -1.0f },
	{ "wnimitzs",  37.540000f,  99.830000f, 25.20f,  0.0f },
};

// Island west-base JBD control console local position
static const CVector kJbdCtrlLocal(-23.0f, 62.0f, 25.16f);

struct AircraftSpotDef {
	eNimitzSpotZone zone;
	bool  bIsReservedHeli;
	int32 defaultModelId;
	float locX, locY, locFloorZ;
	float worldHeadingDeg;
};

static const AircraftSpotDef kAircraftSpotDefs[] = {
	// Flight Deck: 4x F/A-18C
	{ ZONE_FLIGHT_DECK, false, MI_F18,     -14.0f, -95.0f, 25.16f,   0.0f }, // #0 Bow Cat 1 (facing North)
	{ ZONE_FLIGHT_DECK, false, MI_F18,     -34.0f, -68.0f, 25.16f,  35.0f }, // #1 Starboard Bow
	{ ZONE_FLIGHT_DECK, false, MI_F18,     -34.0f,   1.0f, 25.16f,  55.0f }, // #2 Starboard Mid (between E1 & E2)
	{ ZONE_FLIGHT_DECK, false, MI_F18,     -26.0f, 166.0f, 25.16f,  35.0f }, // #3 Starboard Aft
	// Flight Deck: 1x F-5F
	{ ZONE_FLIGHT_DECK, false, MI_F5F,      28.0f, -66.0f, 25.16f, 345.0f }, // #4 Port Bow
	// Flight Deck: 1x Reserved Helicopter Interface Slot (Fwd of Island)
	{ ZONE_FLIGHT_DECK, true,  NIMITZ_RESERVED_HELI_MODEL, -15.0f, 35.0f, 25.16f, 0.0f }, // #5 Reserved Heli
	// Hangar Deck: 4x F/A-18C (facing East 270 deg toward Starboard Elevators E1/E2/E3)
	{ ZONE_HANGAR_DECK, false, MI_F18,       6.0f, -28.0f, 11.36f, 270.0f }, // #6 Hangar Fwd  -> E1
	{ ZONE_HANGAR_DECK, false, MI_F18,       6.0f,  30.0f, 11.36f, 270.0f }, // #7 Hangar Mid1 -> E2
	{ ZONE_HANGAR_DECK, false, MI_F18,       6.0f,  76.0f, 11.36f, 270.0f }, // #8 Hangar Mid2
	{ ZONE_HANGAR_DECK, false, MI_F18,       6.0f, 132.0f, 11.36f, 270.0f }, // #9 Hangar Aft  -> E3
#if NIMITZ_ENABLE_RESCUE_SEASPAR
	// Waterline rescue helicopter beside Elevator 2
	{ ZONE_WATERLINE,   false, MI_SEASPAR, -62.0f,  31.0f,  2.15f,   0.0f }, // #10 Rescue Sea Sparrow
#endif
};

static const int32 NUM_AIRCRAFT_SPOTS = (int32)ARRAY_SIZE(kAircraftSpotDefs);
static const int32 kReservedHeliSlotIdx = 5;

// ============================================================================
// 2. Runtime State
// ============================================================================
struct ElevatorState {
	int32    modelId;
	CObject *pObj;
	int32    savedObjRef;
	float    curZ;
	float    targetZ;
	bool     bModelPinned;
};

struct JbdState {
	int32    modelId;
	CObject *pObj;
	int32    savedObjRef;
	float    curPitchDeg;
	float    targetPitchDeg;
};

struct AircraftSlotState {
	CVehicle *pVeh;
	int32     savedVehRef;
	int32     spawnedModelId;
	uint32    respawnReadyMs;
};

static bool              s_bInitialised      = false;
static bool              s_bAssetPresent     = false;
static bool              s_bStaticPurged     = false;
static bool              s_bActiveZone       = false;
static bool              s_bJbdModelsPinned  = false;
static int32             s_nJbdModelN        = -1;
static int32             s_nJbdModelS        = -1;
static int32             s_nReservedHeliModel  = NIMITZ_RESERVED_HELI_MODEL;
static int16             s_nReservedHeliColor1 = NIMITZ_RESERVED_HELI_COLOR1;
static int16             s_nReservedHeliColor2 = NIMITZ_RESERVED_HELI_COLOR2;

static ElevatorState     s_aElevators[NUM_ELEVATORS];
static JbdState          s_aJbds[NUM_JBDS];
static AircraftSlotState s_aAircraft[NUM_AIRCRAFT_SPOTS];

// ============================================================================
// 3. Coordinate & Reference Helpers
// ============================================================================
static CVector
LocalToWorld(float lx, float ly, float lz)
{
	// Carrier Yaw = 180 deg around +Z: (wx, wy, wz) = (CX - lx, CY - ly, CZ + lz)
	const float rad = DEGTORAD(kCarrierYawDeg);
	const float c = Cos(rad);
	const float s = Sin(rad);
	return CVector(
		kCarrierOrigin.x + lx * c - ly * s,
		kCarrierOrigin.y + lx * s + ly * c,
		kCarrierOrigin.z + lz);
}

static CVector
WorldToLocal(const CVector &w)
{
	const float rad = DEGTORAD(kCarrierYawDeg);
	const float c = Cos(rad);
	const float s = Sin(rad);
	const float dx = w.x - kCarrierOrigin.x;
	const float dy = w.y - kCarrierOrigin.y;
	return CVector(
		dx * c + dy * s,
		-dx * s + dy * c,
		w.z - kCarrierOrigin.z);
}

static void
GetElevatorWorldAABB(int32 idx, float &minX, float &maxX, float &minY, float &maxY)
{
	const ElevatorDef &d = kElevatorDefs[idx];
	CVector p0 = LocalToWorld(d.locMinX, d.locMinY, 0.0f);
	CVector p1 = LocalToWorld(d.locMaxX, d.locMaxY, 0.0f);
	minX = Min(p0.x, p1.x);
	maxX = Max(p0.x, p1.x);
	minY = Min(p0.y, p1.y);
	maxY = Max(p0.y, p1.y);
}

template<typename T>
static void
SetNimitzEntityRef(T *&slotPtr, T *newPtr)
{
	if(slotPtr == newPtr)
		return;
	if(slotPtr)
		slotPtr->CleanUpOldReference((CEntity**)&slotPtr);
	slotPtr = newPtr;
	if(slotPtr)
		slotPtr->RegisterReference((CEntity**)&slotPtr);
}

template<typename T>
static void
RestoreNimitzEntityRef(T *&slotPtr, T *pEntity)
{
	slotPtr = nil;
	if(pEntity)
		pEntity->CleanUpOldReference((CEntity**)&slotPtr);
	SetNimitzEntityRef(slotPtr, pEntity);
}

static CObject*
ResolveElevatorObject(ElevatorState &e)
{
	if(e.pObj && e.savedObjRef >= 0){
		CObject *pByRef = CPools::GetObject(e.savedObjRef);
		if(pByRef == e.pObj && pByRef->GetModelIndex() == e.modelId)
			return pByRef;
	}
	return nil;
}

static CObject*
ResolveJbdObject(JbdState &j)
{
	if(j.pObj && j.savedObjRef >= 0){
		CObject *pByRef = CPools::GetObject(j.savedObjRef);
		if(pByRef == j.pObj && pByRef->GetModelIndex() == j.modelId)
			return pByRef;
	}
	return nil;
}

static CVehicle*
ResolveAircraftSlot(AircraftSlotState &s)
{
	if(s.pVeh && s.savedVehRef >= 0){
		CVehicle *pByRef = CPools::GetVehicle(s.savedVehRef);
		if(pByRef == s.pVeh && pByRef->GetModelIndex() == s.spawnedModelId)
			return pByRef;
	}
	return nil;
}

static bool
IsTimeReached(uint32 now, uint32 target)
{
	return (int32)(now - target) >= 0;
}

static int32
GetSlotTargetModel(int32 idx)
{
	if(kAircraftSpotDefs[idx].bIsReservedHeli)
		return s_nReservedHeliModel;
	return kAircraftSpotDefs[idx].defaultModelId;
}

// ============================================================================
// 4. Defensive Purge of Legacy Static IPL Moving Parts (if user kept 13-line IPL)
// ============================================================================
static void
PurgeLegacyStaticParts(void)
{
	if(s_bStaticPurged || !s_bAssetPresent)
		return;
	s_bStaticPurged = true;

	auto isDynamicPartModel = [](int32 mi) -> bool {
		if(mi < 0)
			return false;
		for(int32 i = 0; i < NUM_ELEVATORS; i++)
			if(mi == s_aElevators[i].modelId)
				return true;
		return mi == s_nJbdModelN || mi == s_nJbdModelS;
	};

	CBuildingPool *pool = CPools::GetBuildingPool();
	if(!pool)
		return;

	const int32 size = pool->GetSize();
	for(int32 i = 0; i < size; i++){
		CBuilding *b = pool->GetSlot(i);
		if(!b || !isDynamicPartModel(b->GetModelIndex()))
			continue;
		const CVector diff = b->GetPosition() - kCarrierOrigin;
		if(diff.MagnitudeSqr2D() < SQR(300.0f)){
			CWorld::Remove(b);
			b->DeleteRwObject();
			b->bIsVisible = false;
			b->bUsesCollision = false;
		}
	}
}

// ============================================================================
// 5. Dynamic CObject Creation, Transform Sync, and Elevator Rider Lifting
// ============================================================================
static void
ConfigureCarrierObject(CObject *obj)
{
	obj->ObjectCreatedBy = CONTROLLED_SUB_OBJECT; // Skipped by SaveObjectPool & mission cleanup; immune to eviction
	obj->SetIsStatic(true);                       // Never added to ms_listMovingEntityPtrs -> immune to ProcessBuoyancy
	obj->bInfiniteMass = true;
	obj->m_phy_flagA08 = true;
	obj->bAffectedByGravity = false;
	obj->bUsesCollision = true;
	obj->bExplosionProof = true;
	obj->bBulletProof = true;
	obj->bFireProof = true;
	obj->bCollisionProof = true;
	obj->m_area = AREA_MAIN_MAP;
}

static void
ApplyElevatorTransform(int32 idx, bool bUpdateSectors)
{
	CObject *obj = ResolveElevatorObject(s_aElevators[idx]);
	if(!obj)
		return;
	CMatrix &m = obj->GetMatrix();
	m.SetRotateZ(DEGTORAD(kCarrierYawDeg));
	m.SetTranslateOnly(kCarrierOrigin.x, kCarrierOrigin.y, s_aElevators[idx].curZ);
	m.UpdateRW();
	obj->UpdateRwFrame();
	if(bUpdateSectors)
		obj->RemoveAndAdd();
}

static void
ApplyJbdTransform(int32 idx, bool bUpdateSectors)
{
	CObject *obj = ResolveJbdObject(s_aJbds[idx]);
	if(!obj)
		return;
	const JbdDef &def = kJbdDefs[idx];
	CVector wpos = LocalToWorld(def.locX, def.locY, def.locZ);
	CMatrix &m = obj->GetMatrix();
	m.SetRotate(DEGTORAD(s_aJbds[idx].curPitchDeg), 0.0f, DEGTORAD(kCarrierYawDeg + def.deltaYawDeg));
	m.SetTranslateOnly(wpos);
	m.UpdateRW();
	obj->UpdateRwFrame();
	if(bUpdateSectors)
		obj->RemoveAndAdd();
}

static bool
OnElevator(CObject *elevator, const CVector &pos, CVehicle *vehicle, CPed *ped)
{
	if(!elevator || (!vehicle && !ped))
		return false;
	const float z = elevator->GetPosition().z + kElevTopLocalZ;
	const float base = pos.z - (vehicle ? vehicle->GetDistanceFromCentreOfMassToBaseOfModel() : FEET_OFFSET);
	if(Abs(base - z) > 1.1f)
		return false;

	// Cast only against this moving part. The fixed deck also covers the
	// notches in its rectangle. The outer ramps slope down to local Z 24.75.
	const CColLine line(CVector(pos.x, pos.y, z + 0.2f), CVector(pos.x, pos.y, z - 0.41f));
	float dist = 1.0f;
	CColPoint hit;
	if(!CCollision::ProcessVerticalLine(line, elevator->GetMatrix(), *elevator->GetColModel(), hit, dist, false, false, nil) ||
	   Abs(hit.normal.z) < 0.8f)
		return false;
	const float gap = base - hit.point.z;
	if(vehicle){
		if(vehicle->IsCar() && ((CAutomobile*)vehicle)->m_nWheelsOnGround == 0 && Abs(vehicle->m_vecMoveSpeed.z) > 0.03f)
			return false;
		return gap >= -0.45f && gap <= 0.55f;
	}
	if(ped->m_pCurrentPhysSurface == elevator || ped->m_pCurSurface == elevator)
		return Abs(gap) <= 0.85f;
	return !ped->m_pCurSurface && !ped->m_pCurrentPhysSurface && ped->bIsStanding && Abs(gap) <= 0.35f;
}

static bool
RidingElevator(CVehicle *vehicle)
{
	for(int32 i = 0; i < NUM_ELEVATORS; i++)
		if(OnElevator(ResolveElevatorObject(s_aElevators[i]), vehicle->GetPosition(), vehicle, nil))
			return true;
	return false;
}

static void
LiftEntitiesOnElevator(int32 idx, float dz)
{
	if(Abs(dz) < 1e-5f)
		return;

	CObject *elevObj = ResolveElevatorObject(s_aElevators[idx]);
	if(!elevObj)
		return;

	float minX, maxX, minY, maxY;
	GetElevatorWorldAABB(idx, minX, maxX, minY, maxY);

	// 1. Vehicles riding the elevator platform (do NOT rely on CAutomobile::m_aGroundPhysical, which ProcessControl clears each frame)
	CVehiclePool *vpool = CPools::GetVehiclePool();
	const int32 vcnt = vpool->GetSize();
	for(int32 i = 0; i < vcnt; i++){
		CVehicle *v = vpool->GetSlot(i);
		if(!v)
			continue;
		const CVector &pos = v->GetPosition();
		if(pos.x < minX || pos.x > maxX || pos.y < minY || pos.y > maxY)
			continue;
		if(!OnElevator(elevObj, pos, v, nil))
			continue;

		CVector newPos = pos;
		newPos.z += dz;
		v->SetPosition(newPos);
		if(dz > 0.0f && v->m_vecMoveSpeed.z < 0.0f)
			v->m_vecMoveSpeed.z = 0.0f;
		if(v->GetIsStatic()){
			v->SetIsStatic(false);
			v->AddToMovingList();
		}
		v->GetMatrix().UpdateRW();
		v->UpdateRwFrame();
		v->RemoveAndAdd();
	}

	// 2. On-foot peds (including Tommy) supported by the elevator platform
	CPedPool *ppool = CPools::GetPedPool();
	const int32 pcnt = ppool->GetSize();
	for(int32 i = 0; i < pcnt; i++){
		CPed *p = ppool->GetSlot(i);
		if(!p || p->bInVehicle || p->m_attachedTo)
			continue;
		const CVector &pos = p->GetPosition();
		if(pos.x < minX || pos.x > maxX || pos.y < minY || pos.y > maxY)
			continue;
		if(!OnElevator(elevObj, pos, nil, p))
			continue;

		CVector newPos = pos;
		newPos.z += dz;
		p->SetPosition(newPos);
		if(dz > 0.0f && p->m_vecMoveSpeed.z < 0.0f)
			p->m_vecMoveSpeed.z = 0.0f;
		p->GetMatrix().UpdateRW();
		p->UpdateRwFrame();
		p->RemoveAndAdd();
	}
}

static void
DestroyElevator(int32 idx)
{
	ElevatorState &e = s_aElevators[idx];
	CObject *obj = ResolveElevatorObject(e);
	SetNimitzEntityRef(e.pObj, (CObject*)nil);
	e.savedObjRef = -1;
	if(obj){
		CWorld::Remove(obj);
		delete obj;
	}
	if(e.bModelPinned && e.modelId >= 0){
		CStreaming::SetModelIsDeletable(e.modelId);
		e.bModelPinned = false;
	}
}

static void
DestroyAllJbds(void)
{
	for(int32 i = 0; i < NUM_JBDS; i++){
		JbdState &j = s_aJbds[i];
		CObject *obj = ResolveJbdObject(j);
		SetNimitzEntityRef(j.pObj, (CObject*)nil);
		j.savedObjRef = -1;
		if(obj){
			CWorld::Remove(obj);
			delete obj;
		}
	}
	if(s_bJbdModelsPinned){
		if(s_nJbdModelN >= 0) CStreaming::SetModelIsDeletable(s_nJbdModelN);
		if(s_nJbdModelS >= 0) CStreaming::SetModelIsDeletable(s_nJbdModelS);
		s_bJbdModelsPinned = false;
	}
}

static void
EnsureDynamicPartsSpawned(void)
{
	// 4 Elevators
	for(int32 i = 0; i < NUM_ELEVATORS; i++){
		ElevatorState &e = s_aElevators[i];
		if(e.modelId < 0)
			continue;
		if(ResolveElevatorObject(e))
			continue;
		if(!CStreaming::HasModelLoaded(e.modelId)){
			CStreaming::RequestModel(e.modelId, STREAMFLAGS_DONT_REMOVE);
			e.bModelPinned = true;
			continue;
		}
		e.bModelPinned = true;
		CObject *obj = new CObject(e.modelId, false);
		if(!obj)
			continue;
		ConfigureCarrierObject(obj);
		obj->CreateRwObject();
		SetNimitzEntityRef(e.pObj, obj);
		e.savedObjRef = CPools::GetObjectRef(obj);
		ApplyElevatorTransform(i, false);
		CWorld::Add(obj);
	}

	// 4 Jet Blast Deflectors
	if(s_nJbdModelN >= 0 && s_nJbdModelS >= 0){
		bool bAllLoaded = CStreaming::HasModelLoaded(s_nJbdModelN) && CStreaming::HasModelLoaded(s_nJbdModelS);
		if(!bAllLoaded){
			CStreaming::RequestModel(s_nJbdModelN, STREAMFLAGS_DONT_REMOVE);
			CStreaming::RequestModel(s_nJbdModelS, STREAMFLAGS_DONT_REMOVE);
			s_bJbdModelsPinned = true;
		}else{
			s_bJbdModelsPinned = true;
			for(int32 i = 0; i < NUM_JBDS; i++){
				JbdState &j = s_aJbds[i];
				if(j.modelId < 0 || ResolveJbdObject(j))
					continue;
				CObject *obj = new CObject(j.modelId, false);
				if(!obj)
					continue;
				ConfigureCarrierObject(obj);
				obj->CreateRwObject();
				SetNimitzEntityRef(j.pObj, obj);
				j.savedObjRef = CPools::GetObjectRef(obj);
				ApplyJbdTransform(i, false);
				CWorld::Add(obj);
			}
		}
	}
}

// ============================================================================
// 6. Display Aircraft Spawning, Ownership Handoff, and Safe Despawn
// ============================================================================
static bool
IsPlayerBoardedVehicle(const CVehicle *pVeh)
{
	if(!pVeh)
		return false;
	if(FindPlayerVehicle() == pVeh || pVeh->GetStatus() == STATUS_PLAYER || pVeh->bHasBeenOwnedByPlayer)
		return true;
	if(pVeh->pDriver && pVeh->pDriver->IsPlayer())
		return true;
	for(int32 i = 0; i < pVeh->m_nNumMaxPassengers; i++)
		if(pVeh->pPassengers[i] && pVeh->pPassengers[i]->IsPlayer())
			return true;
	return false;
}

static bool
IsPlayerApproachingOrInVehicle(const CVehicle *pVeh)
{
	if(IsPlayerBoardedVehicle(pVeh))
		return true;
	CPlayerPed *pPlayer = FindPlayerPed();
	return pPlayer &&
		(pPlayer->m_pMyVehicle == pVeh || pPlayer->m_carInObjective == pVeh || pPlayer->m_pSeekTarget == pVeh);
}

static void
ReleaseAircraftSlotToWorld(int32 idx, uint32 nowMs)
{
	AircraftSlotState &slot = s_aAircraft[idx];
	CVehicle *pVeh = ResolveAircraftSlot(slot);
	if(pVeh)
		SetNimitzEntityRef(slot.pVeh, (CVehicle*)nil);
	else
		slot.pVeh = nil;
	slot.savedVehRef = -1;
	slot.spawnedModelId = -1;
	slot.respawnReadyMs = nowMs + kAircraftRespawnMs;
	if(!slot.respawnReadyMs)
		slot.respawnReadyMs = 1; // zero denotes a first spawn

	if(pVeh && pVeh->VehicleCreatedBy == PERMANENT_VEHICLE){
		// Exact CCarCtrl counter transfer: PERMANENT_VEHICLE -> RANDOM_VEHICLE
		CCarCtrl::UpdateCarCount(pVeh, true);
		pVeh->VehicleCreatedBy = RANDOM_VEHICLE;
		CCarCtrl::UpdateCarCount(pVeh, false);
		pVeh->bExtendedRange = false;
	}
}

static void
DestroyAircraftSlot(int32 idx)
{
	AircraftSlotState &slot = s_aAircraft[idx];
	CVehicle *pVeh = ResolveAircraftSlot(slot);
	if(slot.spawnedModelId >= 0 && (!pVeh || IsPlayerApproachingOrInVehicle(pVeh))){
		ReleaseAircraftSlotToWorld(idx, CTimer::GetTimeInMilliseconds());
		return;
	}
	SetNimitzEntityRef(slot.pVeh, (CVehicle*)nil);
	slot.savedVehRef = -1;
	slot.spawnedModelId = -1;

	if(!pVeh)
		return;
	CWorld::Remove(pVeh);
	delete pVeh;
}

static bool
BodyIntersects(const CMatrix &a, const CColModel &body, const CMatrix &b, CColModel &other)
{
	// Borrow only the rigid spheres. Suspension lines are not body contacts.
	CColModel probe;
	probe.ownsCollisionVolumes = false;
	probe.boundingSphere = body.boundingSphere;
	probe.boundingBox = body.boundingBox;
	probe.numSpheres = body.numSpheres;
	probe.spheres = body.spheres;
	CColPoint contacts[MAX_COLLISION_POINTS];
	return CCollision::ProcessColModels(a, probe, b, other, contacts, nil, nil) > 0;
}

static bool
IsSpawnAreaClear(const CMatrix &pose, CColModel &model, const CVehicle *spawning = nil)
{
	const CVector centre = pose * model.boundingSphere.center;
	CVehiclePool *vpool = CPools::GetVehiclePool();
	const int32 vcnt = vpool->GetSize();
	for(int32 i = 0; i < vcnt; i++){
		CVehicle *v = vpool->GetSlot(i);
		if(!v || v == spawning)
			continue;
		const CVector d = v->GetPosition() - pose.GetPosition();
		if(Abs(d.z) < 5.0f && d.MagnitudeSqr2D() < SQR(kSpotClearRadius))
			return false;
		CColModel *other = v->GetColModel();
		if(!other || (v->GetBoundCentre() - centre).MagnitudeSqr() >= SQR(model.boundingSphere.radius + other->boundingSphere.radius))
			continue;
		if(BodyIntersects(pose, model, v->GetMatrix(), *other) ||
		   BodyIntersects(v->GetMatrix(), *other, pose, model))
			return false;
	}
	return true;
}

static void
UpdateAircraftSlots(uint32 nowMs, const CVector &playerPos)
{
	for(int32 i = 0; i < NUM_AIRCRAFT_SPOTS; i++){
		const AircraftSpotDef &def = kAircraftSpotDefs[i];
		AircraftSlotState &slot = s_aAircraft[i];
		const int32 targetModel = GetSlotTargetModel(i);
		CVehicle *pVeh = ResolveAircraftSlot(slot);

		// Existing managed display vehicle checks
		if(pVeh){
			// Hand off to world only once player actually boards, moves it away, or wrecks it (not during cancellable walk-up)
			const CVector spotWorld = LocalToWorld(def.locX, def.locY, def.locFloorZ);
			const bool bPlayerTook = IsPlayerBoardedVehicle(pVeh);
			const bool bWrecked    = (pVeh->GetStatus() == STATUS_WRECKED || pVeh->m_fHealth <= 0.0f);
			const float baseZ = pVeh->GetPosition().z - (def.zone == ZONE_WATERLINE ? 0.0f : pVeh->GetDistanceFromCentreOfMassToBaseOfModel());
			const bool bMovedAway = (pVeh->GetPosition() - spotWorld).MagnitudeSqr2D() > kSlotDriftDistSq ||
				(Abs(baseZ - spotWorld.z) > kSlotVerticalDrift && !RidingElevator(pVeh));
			if(bPlayerTook || bWrecked || bMovedAway){
				ReleaseAircraftSlotToWorld(i, nowMs);
				continue;
			}
			// If reserved heli model was changed or disabled at runtime, wait until player is not walking up to enter it
			if(targetModel != slot.spawnedModelId){
				if(!IsPlayerApproachingOrInVehicle(pVeh))
					DestroyAircraftSlot(i);
				continue;
			}
			continue;
		}

		if(slot.spawnedModelId >= 0){
			ReleaseAircraftSlotToWorld(i, nowMs);
			continue;
		}

		// Reserved/disabled slot (guard against invalid or non-CAutomobile model IDs)
		if(targetModel < 0 || targetModel >= MODELINFOSIZE ||
		   !CModelInfo::GetModelInfo(targetModel) || !CModelInfo::IsCarModel(targetModel))
			continue;

		// Respect respawn cooldown
		if(slot.respawnReadyMs != 0 && !IsTimeReached(nowMs, slot.respawnReadyMs))
			continue;

		// Never spawn directly on top of the player on any path (initial spawn, reset, or post-cooldown respawn)
		CVector spotWorld = LocalToWorld(def.locX, def.locY, def.locFloorZ);
		const CVector dp = playerPos - spotWorld;
		const float playerStandoffSq = (slot.respawnReadyMs != 0) ? kRespawnPlayerSafeSq : SQR(kSpotClearRadius);
		if(Abs(dp.z) < 6.0f && dp.MagnitudeSqr2D() < playerStandoffSq)
			continue;

		// Check pool headroom (leave safe margin for traffic/AirUnitMgr)
		if(CPools::GetVehiclePool()->GetNoOfFreeSpaces() < 14)
			continue;

		// Stream vehicle model gently without DONT_REMOVE
		if(!CStreaming::HasModelLoaded(targetModel)){
			CStreaming::RequestModel(targetModel, 0);
			continue;
		}

		// Verify deck/hangar collision is actually loaded right below this spot before spawning
		float spawnGroundZ = spotWorld.z;
		if(def.zone != ZONE_WATERLINE){
			bool bFoundGround = false;
			const float probeStartZ = (def.zone == ZONE_HANGAR_DECK) ? (spotWorld.z + 3.0f) : (spotWorld.z + 4.0f);
			const float gZ = CWorld::FindGroundZFor3DCoord(spotWorld.x, spotWorld.y, probeStartZ, &bFoundGround);
			if(!bFoundGround || Abs(gZ - spotWorld.z) > 1.2f)
				continue;
			spawnGroundZ = gZ;
		}

		CColModel *col = CModelInfo::GetColModel(targetModel);
		if(!col || !col->spheres || col->numSpheres <= 0)
			continue;
		const float heading = DEGTORAD(def.worldHeadingDeg);
		const bool prepared = col->lines != nil;
		const float predictedZ = def.zone == ZONE_WATERLINE ? spotWorld.z : spawnGroundZ - col->boundingBox.min.z + 0.08f;
		CMatrix pose;
		pose.SetRotateZ(heading);
		pose.SetTranslateOnly(spotWorld.x, spotWorld.y, predictedZ);
		if(prepared && !IsSpawnAreaClear(pose, *col))
			continue;

		CAutomobile *pAuto = new CAutomobile(targetModel, PERMANENT_VEHICLE);
		if(!pAuto)
			continue;

		pAuto->bLightsOn = false;
		pAuto->bEngineOn = false;
		pAuto->bIsStatic = false;
		pAuto->bUsesCollision = true;
		pAuto->bCanBeDamaged = true;
		pAuto->bExtendedRange = true;
		pAuto->m_nDoorLock = CARLOCK_UNLOCKED;
		pAuto->SetStatus(STATUS_ABANDONED);

		if(def.bIsReservedHeli){
			if(s_nReservedHeliColor1 >= 0) pAuto->m_currentColour1 = (uint8)s_nReservedHeliColor1;
			if(s_nReservedHeliColor2 >= 0) pAuto->m_currentColour2 = (uint8)s_nReservedHeliColor2;
		}

		const float baseOffset = pAuto->GetDistanceFromCentreOfMassToBaseOfModel();
		const float finalZ = (def.zone == ZONE_WATERLINE) ? spotWorld.z : (spawnGroundZ + baseOffset + 0.08f);
		pAuto->SetPosition(spotWorld.x, spotWorld.y, finalZ);
		pAuto->SetOrientation(0.0f, 0.0f, heading);
		// The first constructor calibrates the shared COL. The new plane already occupies a pool slot.
		if((!prepared || predictedZ != finalZ) && !IsSpawnAreaClear(pAuto->GetMatrix(), *col, pAuto)){
			delete pAuto;
			continue;
		}
		pAuto->m_vecMoveSpeed = CVector(0.0f, 0.0f, 0.0f);
		pAuto->m_vecTurnSpeed = CVector(0.0f, 0.0f, 0.0f);
		pAuto->GetMatrix().UpdateRW();
		pAuto->UpdateRwFrame();
		CWorld::Add(pAuto);

		SetNimitzEntityRef(slot.pVeh, (CVehicle*)pAuto);
		slot.savedVehRef = CPools::GetVehicleRef(pAuto);
		slot.spawnedModelId = targetModel;
		slot.respawnReadyMs = 0;
	}
}

// ============================================================================
// 7. Markers, Prompts & Keyboard Interaction (G = Active Console/Elev, J = All JBDs)
// ============================================================================
static void
ProcessControlsAndMarkers(const CVector &playerPos)
{
	// The markers are there while the player is playing. The prompts and the keys also wait
	// for a UI in front of the game (the phone) to close.
	if(!CUiFocus::IsPlayerInControl())
		return;
	const bool bKeys = CUiFocus::HotkeysAllowed();

	const CVector localPos = WorldToLocal(playerPos);
	const bool bOnFlightDeckLayer = (localPos.z >= 18.0f);
	const CVector jbdCtrlPos = LocalToWorld(kJbdCtrlLocal.x, kJbdCtrlLocal.y, kJbdCtrlLocal.z);

	// Draw single-ring markers only for the player's current deck layer (4-5 / 32 slots instead of 27 / 32)
	for(int32 i = 0; i < NUM_ELEVATORS; i++){
		const ElevatorDef &d = kElevatorDefs[i];
		if(bOnFlightDeckLayer)
			CInteractPoints::DrawMarker(kElevatorConsole, kMarkerIdBase + (uint32)(i * 2),
			                            LocalToWorld(d.ctrlDeckLocX, d.ctrlDeckLocY, d.ctrlDeckLocZ));
		else
			CInteractPoints::DrawMarker(kElevatorConsole, kMarkerIdBase + (uint32)(i * 2 + 1),
			                            LocalToWorld(d.ctrlHangarLocX, d.ctrlHangarLocY, d.ctrlHangarLocZ));
	}
	if(bOnFlightDeckLayer)
		CInteractPoints::DrawMarker(kJbdConsole, kMarkerIdBase + 8u, jbdCtrlPos);

	// Detect if player (on foot or inside an aircraft) is on an elevator or at a console
	int32 activeElev = -1;
	bool  atJbdConsole = false;
	CVehicle *pPlayerVeh = FindPlayerVehicle();

	for(int32 i = 0; i < NUM_ELEVATORS; i++){
		// 1) Standing or taxiing directly on elevator i
		float minX, maxX, minY, maxY;
		GetElevatorWorldAABB(i, minX, maxX, minY, maxY);
		if(playerPos.x >= minX && playerPos.x <= maxX &&
		   playerPos.y >= minY && playerPos.y <= maxY &&
		   OnElevator(ResolveElevatorObject(s_aElevators[i]), playerPos, pPlayerVeh, FindPlayerPed())){
			activeElev = i;
			break;
		}
		// 2) Standing at deck or hangar console beside elevator i
		const ElevatorDef &d = kElevatorDefs[i];
		if(CInteractPoints::IsAt(kElevatorConsole, LocalToWorld(d.ctrlDeckLocX, d.ctrlDeckLocY, d.ctrlDeckLocZ), playerPos) ||
		   CInteractPoints::IsAt(kElevatorConsole, LocalToWorld(d.ctrlHangarLocX, d.ctrlHangarLocY, d.ctrlHangarLocZ), playerPos)){
			activeElev = i;
			break;
		}
	}

	if(activeElev < 0)
		atJbdConsole = CInteractPoints::IsAt(kJbdConsole, jbdCtrlPos, playerPos);

	// Update non-spammy contextual HUD prompt. While a UI is in front the keys do not work,
	// so no prompt is put up; one that is up runs out by itself.
	if(activeElev < 0 && !atJbdConsole)
		CInteractPoints::HidePrompt(INTERACT_CARRIER);
	else if(bKeys){
		if(activeElev >= 0)
			CInteractPoints::ShowPrompt(INTERACT_CARRIER, 10 + activeElev, "carrier.elevator", activeElev + 1);
		else
			CInteractPoints::ShowPrompt(INTERACT_CARRIER, 20, "carrier.jbd");
	}

	const bool bInCarrierBounds =
		localPos.x >= -65.0f && localPos.x <= 65.0f &&
		localPos.y >= -220.0f && localPos.y <= 225.0f &&
		localPos.z >= 9.0f && localPos.z <= 36.0f;
	const bool bSlowOrOnDeck = !pPlayerVeh ||
		(pPlayerVeh->IsCar() && ((CAutomobile*)pPlayerVeh)->m_nWheelsOnGround > 0) ||
		pPlayerVeh->m_vecMoveSpeed.MagnitudeSqr() < SQR(0.35f);
	const bool bCanUseJbdHotkey = atJbdConsole || (bInCarrierBounds && bSlowOrOnDeck);

	const bool bPressG = CUiFocus::HotkeyJustDown('G');
	const bool bPressJ = CUiFocus::HotkeyJustDown('J');

	if(bPressG && activeElev >= 0){
		ElevatorState &e = s_aElevators[activeElev];
		const float midZ = 0.5f * (kElevUpOriginZ + kElevDownOriginZ);
		e.targetZ = (e.targetZ > midZ) ? kElevDownOriginZ : kElevUpOriginZ;
		DMAudio.PlayFrontEndSound(SOUND_FRONTEND_ENTER_OR_ADJUST, 0);
	}

	if((bPressJ && bCanUseJbdHotkey) || (bPressG && atJbdConsole)){
		const float midP = 0.5f * (kJbdUpPitchDeg + kJbdDownPitchDeg);
		const float nextPitch = (s_aJbds[0].targetPitchDeg > midP) ? kJbdDownPitchDeg : kJbdUpPitchDeg;
		for(int32 i = 0; i < NUM_JBDS; i++)
			s_aJbds[i].targetPitchDeg = nextPitch;
		DMAudio.PlayFrontEndSound(SOUND_FRONTEND_ENTER_OR_ADJUST, 0);
	}
}

static void
StepMechanicalAnimations(void)
{
	const float dt = CTimer::GetTimeStepInSeconds();
	if(dt <= 0.0f)
		return;

	// Smooth Elevator motion + synchronized entity lifting
	for(int32 i = 0; i < NUM_ELEVATORS; i++){
		ElevatorState &e = s_aElevators[i];
		if(!ResolveElevatorObject(e))
			continue;
		const float diff = e.targetZ - e.curZ;
		if(Abs(diff) > 1e-4f){
			const float maxStep = kElevSpeedMps * dt;
			const float dz = Clamp(diff, -maxStep, maxStep);
			const float prevZ = e.curZ;
			e.curZ += dz;
			if(Abs(e.targetZ - e.curZ) < 1e-3f)
				e.curZ = e.targetZ;
			LiftEntitiesOnElevator(i, e.curZ - prevZ);
			ApplyElevatorTransform(i, true);
		}
	}

	// Smooth Jet Blast Deflector pitch rotation
	for(int32 i = 0; i < NUM_JBDS; i++){
		JbdState &j = s_aJbds[i];
		if(!ResolveJbdObject(j))
			continue;
		const float diff = j.targetPitchDeg - j.curPitchDeg;
		if(Abs(diff) > 1e-3f){
			const float maxStep = kJbdSpeedDegPerSec * dt;
			j.curPitchDeg += Clamp(diff, -maxStep, maxStep);
			if(Abs(j.targetPitchDeg - j.curPitchDeg) < 1e-2f)
				j.curPitchDeg = j.targetPitchDeg;
			ApplyJbdTransform(i, true);
		}
	}
}

} // anonymous namespace

// ============================================================================
// 8. Public CNimitzMgr Interface
// ============================================================================
void
CNimitzMgr::Init(void)
{
	if(s_bInitialised)
		Shutdown();

	s_bInitialised     = true;
	s_bAssetPresent    = false;
	s_bStaticPurged    = false;
	s_bActiveZone      = false;
	s_bJbdModelsPinned = false;
	s_nJbdModelN       = -1;
	s_nJbdModelS       = -1;

	for(int32 i = 0; i < NUM_ELEVATORS; i++){
		s_aElevators[i].modelId      = -1;
		s_aElevators[i].pObj         = nil;
		s_aElevators[i].savedObjRef  = -1;
		s_aElevators[i].curZ         = kElevUpOriginZ;
		s_aElevators[i].targetZ      = kElevUpOriginZ;
		s_aElevators[i].bModelPinned = false;
	}
	for(int32 i = 0; i < NUM_JBDS; i++){
		s_aJbds[i].modelId        = -1;
		s_aJbds[i].pObj           = nil;
		s_aJbds[i].savedObjRef    = -1;
		s_aJbds[i].curPitchDeg    = kJbdDownPitchDeg;
		s_aJbds[i].targetPitchDeg = kJbdDownPitchDeg;
	}
	for(int32 i = 0; i < NUM_AIRCRAFT_SPOTS; i++){
		s_aAircraft[i].pVeh           = nil;
		s_aAircraft[i].savedVehRef    = -1;
		s_aAircraft[i].spawnedModelId = -1;
		s_aAircraft[i].respawnReadyMs = 0;
	}

	// Resolve models by name so custom IDE IDs never break C++ code and missing assets fail silently
	int hullId = -1;
	if(!CModelInfo::GetModelInfo("wnimitz1", &hullId) || hullId < 0)
		return;

	bool bAllElevFound = true;
	for(int32 i = 0; i < NUM_ELEVATORS; i++){
		int id = -1;
		if(CModelInfo::GetModelInfo(kElevatorDefs[i].modelName, &id) && id >= 0)
			s_aElevators[i].modelId = id;
		else
			bAllElevFound = false;
	}

	int jbdN = -1, jbdS = -1;
	CModelInfo::GetModelInfo("wnimitzn", &jbdN);
	CModelInfo::GetModelInfo("wnimitzs", &jbdS);
	s_nJbdModelN = jbdN;
	s_nJbdModelS = jbdS;
	for(int32 i = 0; i < NUM_JBDS; i++){
		int id = -1;
		if(CModelInfo::GetModelInfo(kJbdDefs[i].modelName, &id) && id >= 0)
			s_aJbds[i].modelId = id;
	}

	if(!bAllElevFound)
		return;

	s_bAssetPresent = true;
	PurgeLegacyStaticParts();
}

void
CNimitzMgr::Shutdown(void)
{
	if(!s_bInitialised)
		return;

	for(int32 i = 0; i < NUM_AIRCRAFT_SPOTS; i++)
		DestroyAircraftSlot(i);
	for(int32 i = 0; i < NUM_ELEVATORS; i++)
		DestroyElevator(i);
	DestroyAllJbds();

	s_bActiveZone     = false;
	s_bAssetPresent   = false;
	s_bStaticPurged   = false;
	s_bInitialised    = false;
}

// The carrier on the radar and the map: one blip that shows when the carrier is near, with the
// carrier's own icon (RadarIcons.h). The blip is known by that icon, which nothing else uses, so
// no handle has to outlive a load or a replay.
static bool
IsCarrierBlip(int32 arrayIndex, int32 icon)
{
	const sRadarTrace &trace = CRadar::ms_RadarTrace[arrayIndex];
	return trace.m_bInUse && trace.m_eRadarSprite == icon;
}

static void
EnsureRadarBlip(void)
{
	const int32 icon = CRadarIcons::Find("carrier");
	if(icon < 0)
		return;   // the icon is not installed: nothing on the radar
	for(int32 i = 0; i < NUMRADARBLIPS; i++)
		if(IsCarrierBlip(i, icon))
			return;
	const int32 blip = CRadar::SetShortRangeCoordBlip(BLIP_COORD, kCarrierOrigin, RADAR_TRACE_GREEN, BLIP_DISPLAY_BLIP_ONLY);
	if(blip != -1)
		CRadar::SetBlipSprite(blip, icon);
}

bool
CNimitzMgr::OwnsRadarBlip(int32 arrayIndex)
{
	const int32 icon = CRadarIcons::Find("carrier");
	return icon >= 0 && arrayIndex >= 0 && arrayIndex < NUMRADARBLIPS && IsCarrierBlip(arrayIndex, icon);
}

void
CNimitzMgr::Update(void)
{
	if(!s_bInitialised || !s_bAssetPresent)
		return;
#ifdef GTA_REPLAY
	if(CReplay::IsPlayingBack())
		return;
#endif

	EnsureRadarBlip();

	const CVector playerPos = FindPlayerCoors();
	const float dist2D = (playerPos - kCarrierOrigin).Magnitude2D();

	if(!s_bActiveZone){
		if(dist2D <= kActivateDist)
			s_bActiveZone = true;
		else
			return;
	}else if(dist2D >= kDeactivateDist){
		for(int32 i = 0; i < NUM_AIRCRAFT_SPOTS; i++)
			DestroyAircraftSlot(i);
		for(int32 i = 0; i < NUM_ELEVATORS; i++)
			DestroyElevator(i);
		DestroyAllJbds();
		s_bActiveZone = false;
		CInteractPoints::HidePrompt(INTERACT_CARRIER);
		return;
	}

	EnsureDynamicPartsSpawned();
	StepMechanicalAnimations();

	if(!CCutsceneMgr::IsRunning()){
		const uint32 nowMs = CTimer::GetTimeInMilliseconds();
		UpdateAircraftSlots(nowMs, playerPos);
		if(dist2D <= kInteractRange)
			ProcessControlsAndMarkers(playerPos);
		else
			CInteractPoints::HidePrompt(INTERACT_CARRIER);
	}
}

bool
CNimitzMgr::IsCarrierPresent(void)
{
	return s_bInitialised && s_bAssetPresent;
}

bool
CNimitzMgr::IsManagedVehicle(const CVehicle *pVeh)
{
	if(!s_bInitialised || !pVeh)
		return false;
	for(int32 i = 0; i < NUM_AIRCRAFT_SPOTS; i++){
		if(s_aAircraft[i].pVeh == pVeh && ResolveAircraftSlot(s_aAircraft[i]) == pVeh)
			return true;
	}
	return false;
}

CVector
CNimitzMgr::GetCarrierOrigin(void)
{
	return kCarrierOrigin;
}

CVector
CNimitzMgr::GetReservedHeliSpotWorldPos(void)
{
	const AircraftSpotDef &d = kAircraftSpotDefs[kReservedHeliSlotIdx];
	return LocalToWorld(d.locX, d.locY, d.locFloorZ);
}

void
CNimitzMgr::SetReservedHeliModel(int32 modelId, int16 color1, int16 color2)
{
	s_nReservedHeliModel  = modelId;
	s_nReservedHeliColor1 = color1;
	s_nReservedHeliColor2 = color2;
	if(s_bInitialised){
		AircraftSlotState &slot = s_aAircraft[kReservedHeliSlotIdx];
		slot.respawnReadyMs = 0;
		if(CVehicle *pVeh = ResolveAircraftSlot(slot)){
			if(slot.spawnedModelId == modelId && !IsPlayerApproachingOrInVehicle(pVeh)){
				if(color1 >= 0) pVeh->m_currentColour1 = (uint8)color1;
				if(color2 >= 0) pVeh->m_currentColour2 = (uint8)color2;
			}
		}
	}
}

int32
CNimitzMgr::GetReservedHeliModel(void)
{
	return s_nReservedHeliModel;
}

#ifdef GTA_REPLAY
void
CNimitzMgr::SaveForReplay(void)
{
	if(!s_bInitialised || !s_bAssetPresent)
		return;

	for(int32 i = 0; i < NUM_ELEVATORS; i++){
		CObject *obj = ResolveElevatorObject(s_aElevators[i]);
		s_aElevators[i].savedObjRef = obj ? CPools::GetObjectRef(obj) : -1;
	}
	for(int32 i = 0; i < NUM_JBDS; i++){
		CObject *obj = ResolveJbdObject(s_aJbds[i]);
		s_aJbds[i].savedObjRef = obj ? CPools::GetObjectRef(obj) : -1;
	}
	for(int32 i = 0; i < NUM_AIRCRAFT_SPOTS; i++){
		CVehicle *veh = ResolveAircraftSlot(s_aAircraft[i]);
		s_aAircraft[i].savedVehRef = veh ? CPools::GetVehicleRef(veh) : -1;
	}
}

void
CNimitzMgr::RestoreAfterReplay(void)
{
	if(!s_bInitialised || !s_bAssetPresent)
		return;

	for(int32 i = 0; i < NUM_ELEVATORS; i++){
		ElevatorState &e = s_aElevators[i];
		CObject *obj = (e.savedObjRef >= 0) ? CPools::GetObject(e.savedObjRef) : nil;
		if(obj && obj->GetModelIndex() != e.modelId)
			obj = nil;
		RestoreNimitzEntityRef(e.pObj, obj);
		if(!obj){
			e.savedObjRef = -1;
			continue;
		}
		if(e.modelId >= 0){
			CStreaming::RequestModel(e.modelId, STREAMFLAGS_DONT_REMOVE);
			e.bModelPinned = true;
			if(!obj->m_rwObject && CStreaming::HasModelLoaded(e.modelId))
				obj->CreateRwObject();
		}
		ApplyElevatorTransform(i, false);
	}

	for(int32 i = 0; i < NUM_JBDS; i++){
		JbdState &j = s_aJbds[i];
		CObject *obj = (j.savedObjRef >= 0) ? CPools::GetObject(j.savedObjRef) : nil;
		if(obj && obj->GetModelIndex() != j.modelId)
			obj = nil;
		RestoreNimitzEntityRef(j.pObj, obj);
		if(!obj){
			j.savedObjRef = -1;
			continue;
		}
		if(j.modelId >= 0){
			CStreaming::RequestModel(j.modelId, STREAMFLAGS_DONT_REMOVE);
			s_bJbdModelsPinned = true;
			if(!obj->m_rwObject && CStreaming::HasModelLoaded(j.modelId))
				obj->CreateRwObject();
		}
		ApplyJbdTransform(i, false);
	}

	for(int32 i = 0; i < NUM_AIRCRAFT_SPOTS; i++){
		AircraftSlotState &s = s_aAircraft[i];
		CVehicle *veh = (s.savedVehRef >= 0) ? CPools::GetVehicle(s.savedVehRef) : nil;
		if(veh && veh->GetModelIndex() != s.spawnedModelId)
			veh = nil;
		RestoreNimitzEntityRef(s.pVeh, veh);
		if(!veh)
			s.savedVehRef = -1;
	}
}
#endif

#endif // USS_NIMITZ_CARRIER

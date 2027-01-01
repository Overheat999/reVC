#include "common.h"
#include "VehicleConfig.h"
#include "HandlingMgr.h"
#include "VehicleWeaponMgr.h"


#include <cmath>
#include "Automobile.h"
#include "Camera.h"
#include "Coronas.h"
#include "CutsceneMgr.h"
#include "DMAudio.h"
#include "Explosion.h"
#include "Font.h"
#include "Frontend.h"
#include "General.h"
#include "ModelIndices.h"
#include "ModelInfo.h"
#include "NodeName.h"
#include "Pad.h"
#include "Particle.h"
#include "Ped.h"
#include "Plane.h"
#include "PlayerInfo.h"
#include "PlayerPed.h"
#include "PointLights.h"
#include "Pools.h"
#include "RenderBuffer.h"
#include "Replay.h"
#include "Shadows.h"
#include "SpecialFX.h"
#include "Sprite.h"
#include "Sprite2d.h"
#include "Text.h"
#include "Timer.h"
#include "Vehicle.h"
#include "WaterLevel.h"
#include "Weapon.h"
#include "World.h"
#include "main.h"
#ifdef MODERN_TPS_COMBAT
#include "TpsCombat.h"
#endif
#ifdef AIR_UNIT_MANAGER
#include "AirUnitMgr.h"
#endif
#ifdef DEBUGMENU
#include "debugmenu.h"
#endif

namespace {

// ============================================================================
// 1. Registry for compatible CAutomobile models only
// ============================================================================
CVehicleWeaponSpec MakeBuiltinRhinoSpec(void)
{
	CVehicleWeaponSpec s = {};
	s.modelId = MI_RHINO;
	s.kind = VEHWEP_TANK_CANNON;
	s.turretCarNode = CAR_WINDSCREEN;
	strncpy(s.barrelFrameName, "barrel", sizeof(s.barrelFrameName) - 1);
	s.turretPivotLocal = CVector(0.0f, -1.394f, 1.296f);
	s.muzzleOffsetLocal = CVector(0.0f, 3.207f, 0.683f);
	s.yawRateDegS = 48.0f;
	s.pitchRateDegS = 24.0f;
	s.minPitchDeg = -8.0f;
	s.maxPitchDeg = 22.0f;
	s.full360Yaw = true;
	s.minYawDeg = -180.0f;
	s.maxYawDeg = 180.0f;
	s.invertTurretNodeYaw = false;
	s.playTurretServoAudio = true;
	s.fireIntervalMs = 1800u;
	s.muzzleSpeedMps = 185.0f;
	s.gravityMps2 = 9.8f;
	s.maxRange = 260.0f;
	s.spreadDeg = 0.0f;
	s.directDamage = 0.0f;
	s.splashRadius = 0.0f;
	s.recoilTurnScale = 1.0f;
	s.recoilPushScale = 1.0f;
	s.automaticFire = false;
	s.useMouseFreeCam = true;
	return s;
}

CVehicleWeaponSpec s_aWeaponSpecs[MAX_VEHICLE_WEAPON_SPECS];
int32 s_nWeaponSpecCount = 0;
bool s_registryEnabled = false;
int16 s_aWeaponSpecIdxByModel[MODELINFOSIZE];
bool  s_bWeaponRegistrySeeded = false;

void EnsureBuiltinSeeded(void)
{
	if (s_bWeaponRegistrySeeded)
		return;
	s_aWeaponSpecs[0] = MakeBuiltinRhinoSpec();
	s_nWeaponSpecCount = 1;
	for (int32 i = 0; i < MODELINFOSIZE; ++i)
		s_aWeaponSpecIdxByModel[i] = -1;
	s_aWeaponSpecIdxByModel[MI_RHINO] = 0;
	s_bWeaponRegistrySeeded = true;
}

const char *SpecError(const CVehicleWeaponSpec &spec)
{
	if (!memchr(spec.barrelFrameName, 0, sizeof(spec.barrelFrameName)) ||
	    !memchr(spec.fireShotWav, 0, sizeof(spec.fireShotWav)) ||
	    !memchr(spec.servoLoopWav, 0, sizeof(spec.servoLoopWav)))
		return "unterminated name";
	if ((spec.fireShotWav[0] && !VehicleConfig::AudioPath(spec.fireShotWav, sizeof(spec.fireShotWav))) ||
	    (spec.servoLoopWav[0] && !VehicleConfig::AudioPath(spec.servoLoopWav, sizeof(spec.servoLoopWav))))
		return "invalid weapon audio path";
	if (spec.kind < VEHWEP_TANK_CANNON || spec.kind > VEHWEP_SAM)
		return "unsupported kind";
	if (spec.turretCarNode != -1 && spec.turretCarNode != CAR_WINDSCREEN)
		return "invalid car node index";
	const CVector &a = spec.turretPivotLocal;
	const CVector &b = spec.muzzleOffsetLocal;
	const float values[] = {
		a.x, a.y, a.z, b.x, b.y, b.z, spec.yawRateDegS, spec.pitchRateDegS,
		spec.minPitchDeg, spec.maxPitchDeg, spec.minYawDeg, spec.maxYawDeg,
		spec.muzzleSpeedMps, spec.gravityMps2, spec.maxRange, spec.spreadDeg,
		spec.directDamage, spec.splashRadius, spec.recoilTurnScale, spec.recoilPushScale
	};
	for (float v : values)
		if (!std::isfinite(v))
			return "non-finite value";
	if (spec.minPitchDeg > spec.maxPitchDeg || (!spec.full360Yaw && spec.minYawDeg > spec.maxYawDeg))
		return "inverted bounds";
	if (spec.fireIntervalMs == 0 || spec.yawRateDegS <= 0.0f || spec.pitchRateDegS <= 0.0f ||
	    spec.muzzleSpeedMps <= 0.0f || spec.maxRange <= 0.0f || spec.gravityMps2 < 0.0f ||
	    spec.spreadDeg < 0.0f || spec.directDamage < 0.0f || spec.splashRadius < 0.0f ||
	    spec.recoilTurnScale < 0.0f || spec.recoilPushScale < 0.0f)
		return "invalid numeric range";
	return nil;
}

struct TurretTuning
{
	float hudOpacity = 0.90f;
	bool  showCrosshair = true;
	bool  showGroundDust = true;
	bool  enableRecoilRocking = true;
};
TurretTuning s_tuning;

// ============================================================================
// 2. Active Projectile, Muzzle Blast & Impact Light Pools (Zero Heap Alloc)
// ============================================================================
constexpr int32 kMaxProjectiles   = 24;
constexpr int32 kMaxMuzzleFlashes = 8;
constexpr int32 kMaxImpactLights  = 8;
constexpr int32 kMaxAutoImpacts   = 16;
constexpr int32 kMaxVehicleSlots  = 4;
constexpr uint32 kLifetimeMs = 2600u;
constexpr int32 kMaxPreviewSteps = 256;

struct VehProjectile
{
	bool active = false;
	eVehicleWeaponKind kind = VEHWEP_NONE;
	int32 ownerVehRef = -1;
	int32 ownerPedRef = -1;
	CVector pos = CVector(0.0f, 0.0f, 0.0f);
	CVector prevPos = CVector(0.0f, 0.0f, 0.0f);
	CVector velMps = CVector(0.0f, 0.0f, 0.0f);
	float gravityMps2 = 0.0f;
	float distTravelled = 0.0f;
	float maxRange = 200.0f;
	float directDamage = 0.0f;
	float splashRadius = 0.0f;
	uint32 spawnMs = 0;
	uint32 lastSmokeMs = 0;
};

struct MuzzleBlastFx
{
	bool active = false;
	eVehicleWeaponKind kind = VEHWEP_NONE;
	int32 vehRef = -1;
	CVector worldPos = CVector(0.0f, 0.0f, 0.0f);
	CVector worldDir = CVector(0.0f, 1.0f, 0.0f);
	uint32 startMs = 0;
	uint32 flashDurationMs = 115;
	uint32 ventEndMs = 850;
	uint32 nextVentAgeMs = 0;
};

struct ImpactLightFx
{
	bool active = false;
	CVector pos = CVector(0.0f, 0.0f, 0.0f);
	uint32 startMs = 0;
	uint32 durationMs = 230;
	float maxRadius = 30.0f;
};

struct AutocannonImpactFx
{
	bool active = false;
	bool hitMetal = false;
	bool hitWater = false;
	CVector pos = CVector(0.0f, 0.0f, 0.0f);
	CVector normal = CVector(0.0f, 0.0f, 1.0f);
	uint32 startMs = 0;
	uint32 flashMs = 135;
	uint32 smokeEndMs = 460;
	uint32 nextSmokeMs = 0;
	float coreSize = 1.25f;
	float lightRadius = 15.0f;
};

struct VehicleFireSlot
{
	int32 vehRef = -1;
	uint32 lastFireMs = 0;
	uint32 lastTriggerFrame = 0;
	bool triggerHeld = false;
	uint32 lastUsedFrame = 0;
	bool hasFireTime = false; // Zero is a valid timestamp after clock wrap.

	bool IsReady(uint32 now, uint32 intervalMs) const
	{
		return !hasFireTime || now - lastFireMs >= intervalMs;
	}
};

constexpr int32 kSamRackSize = 4;
constexpr uint32 kSamRackReloadMs = 8000u;
constexpr float kSamDetectRange = 2000.0f;
constexpr float kSamMinAcquireRange = 25.0f;
constexpr float kSamMinHoldRange = 18.0f;
constexpr float kSamLockConeDeg = 18.0f;
constexpr float kSamHoldConeDeg = 28.0f;
constexpr float kSamLockTimeMs = 1350.0f;
constexpr uint32 kSamHoldGraceMs = 300u;
constexpr uint32 kSamMissileLifetimeMs = 5800u; // ~1500m max flight @ 260m/s
constexpr uint32 kSamManualHoldMs = 6000u;  // a target chosen with the switch key is kept this long
constexpr int32 kSamRackMemory = 4;         // launchers whose rack is remembered after the player left

struct SamState
{
	int32 ownerVehRef = -1;
	int32 targetRef = -1;
	int32 nextRef = -1;
	int32 lockState = 0; // Mirrors eFighterLockState: 0=NONE, 1=TRACKING, 2=ACQUIRING, 3=LOCKED
	float lockProgress = 0.0f;
	float targetDist = 0.0f;
	CVector targetPos = CVector(0.0f, 0.0f, 0.0f);
	uint32 holdGraceStartMs = 0;
	bool holdGraceActive = false;
	uint32 lastUpdateFrame = 0;
	uint32 lastCycleMs = 0;
	int32 visitedRefs[16] = {};
	int32 visitedCount = 0;
	int32 readyMissiles = kSamRackSize;
	int32 nextTubeIdx = 0;
	uint32 reloadStartMs = 0;
	bool reloading = false;
	uint32 manualPickMs = 0;
	bool manualPick = false; // the target was chosen with the switch key
	uint32 tubeBlockedMs = 0;
	bool tubeBlockedSaid = false;
};

// What a launcher had loaded when the player moved to another one, so that changing
// vehicles neither refills a rack nor skips its reload.
struct SamRack
{
	int32 vehRef = -1;
	int32 readyMissiles = kSamRackSize;
	int32 nextTubeIdx = 0;
	uint32 reloadStartMs = 0;
	bool reloading = false;
	uint32 storedMs = 0;
};

struct VehicleRuntime
{
	VehProjectile projectiles[kMaxProjectiles];
	MuzzleBlastFx flashes[kMaxMuzzleFlashes];
	ImpactLightFx lights[kMaxImpactLights];
	AutocannonImpactFx autoImpacts[kMaxAutoImpacts];
	VehicleFireSlot slots[kMaxVehicleSlots];
	SamState sam;
	SamRack samRacks[kSamRackMemory];
	uint32 lastAutoImpactSfxMs = 0;
	CVector lastAutoImpactSfxPos = CVector(0.0f, 0.0f, 0.0f);
};

struct VehicleHudFrame
{
	int32 vehRef = -1;
	uint32 frame = 0;
	bool valid = false;
	bool ready = true;
	CVector worldPos = CVector(0.0f, 0.0f, 0.0f);
	float progress = 1.0f;
};

VehicleRuntime s_live;
VehicleHudFrame s_hud;
#ifdef GTA_REPLAY
VehicleRuntime s_replayBackup;
bool s_hasReplayBackup = false;
#endif

CVehicle *ResolveVehicle(int32 ref)
{
	return ref >= 0 && CPools::GetVehiclePool() ? CPools::GetVehicle(ref) : nil;
}

bool CanReadVehicleInput(const CVehicle *veh)
{
	if (!veh || CReplay::IsPlayingBack() || CTimer::GetIsPaused() ||
	    CCutsceneMgr::IsRunning() || CCutsceneMgr::IsCutsceneProcessing() ||
	    FrontEndMenuManager.GetIsMenuActive() || TheCamera.WorldViewerBeingUsed ||
	    TheCamera.m_WideScreenOn || TheCamera.WhoIsInControlOfTheCamera != CAMCONTROL_GAME)
		return false;
	CPlayerInfo &info = CWorld::Players[CWorld::PlayerInFocus];
	CPlayerPed *player = FindPlayerPed();
	CPad *pad = CPad::GetPad(0);
	return player && veh == FindPlayerVehicle() && veh->pDriver == player &&
	       veh->GetStatus() == STATUS_PLAYER && info.m_WBState == WBSTATE_PLAYING &&
	       !info.IsPlayerInRemoteMode() && pad && !pad->ArePlayerControlsDisabled();
}

#ifdef FREE_CAM
bool IsFollowTarget(const CVehicle *veh)
{
	const CCam &cam = TheCamera.Cams[TheCamera.ActiveCam];
	return cam.Mode == CCam::MODE_CAM_ON_A_STRING && cam.CamTargetEntity == veh && !CVehicle::bCheat5;
}
#endif

// ============================================================================
// 3. Geometry, Node Lookup & Ballistic Helpers
// ============================================================================
struct FrameSearchCtx
{
	const char *targetName;
	RwFrame *found;
};

RwFrame *FindNamedChildFrameCB(RwFrame *frame, void *data)
{
	FrameSearchCtx *ctx = static_cast<FrameSearchCtx *>(data);
	if (ctx->found || !frame)
		return frame;
	const char *name = GetFrameNodeName(frame);
	if (name && CGeneral::faststricmp(name, ctx->targetName) == 0) {
		ctx->found = frame;
		return frame;
	}
	RwFrameForAllChildren(frame, FindNamedChildFrameCB, data);
	return frame;
}

RwFrame *FindBarrelFrame(CAutomobile *car, const CVehicleWeaponSpec &spec)
{
	if (!car || spec.barrelFrameName[0] == '\0')
		return nil;
	RwFrame *root = (spec.turretCarNode >= 0 && spec.turretCarNode < NUM_CAR_NODES && car->m_aCarNodes[spec.turretCarNode])
		? car->m_aCarNodes[spec.turretCarNode]
		: (car->m_rwObject ? RpClumpGetFrame(car->GetClump()) : nil);
	if (!root)
		return nil;
	FrameSearchCtx ctx = { spec.barrelFrameName, nil };
	RwFrameForAllChildren(root, FindNamedChildFrameCB, &ctx);
	return ctx.found;
}

VehicleFireSlot *FindOrAllocFireSlot(CVehicle *veh)
{
	const int32 ref = CPools::GetVehicleRef(veh);
	const uint32 frame = CTimer::GetFrameCounter();
	VehicleFireSlot *freeSlot = nil;
	VehicleFireSlot *oldest = &s_live.slots[0];
	for (VehicleFireSlot &slot : s_live.slots) {
		if (slot.vehRef == ref) {
			slot.lastUsedFrame = frame;
			return &slot;
		}
		if (!freeSlot && !ResolveVehicle(slot.vehRef))
			freeSlot = &slot;
		if (frame - slot.lastUsedFrame > frame - oldest->lastUsedFrame)
			oldest = &slot;
	}
	VehicleFireSlot *chosen = freeSlot ? freeSlot : oldest;
	*chosen = VehicleFireSlot{};
	chosen->vehRef = ref;
	chosen->lastUsedFrame = frame;
	return chosen;
}

const VehicleFireSlot *FindFireSlot(int32 ref)
{
	for (const VehicleFireSlot &slot : s_live.slots) {
		if (slot.vehRef == ref)
			return &slot;
	}
	return nil;
}

void ComputeTurretMuzzleWorld(CAutomobile *car, const CVehicleWeaponSpec &spec,
                              CVector &outPivotWorld, CVector &outMuzzleWorld, CVector &outDirWorld)
{
	const float yaw = car->m_fCarGunLR;
	const float pitch = car->m_fCarGunUD;
	const float cY = Cos(yaw), sY = Sin(yaw);
	const float cP = Cos(pitch), sP = Sin(pitch);

	// Matches GTA VC SetRotateZ(yaw) on (0, 1, 0): (-sin(yaw), cos(yaw), 0)
	const CVector localDir(-sY * cP, cY * cP, sP);

	// Elevate muzzle offset around turret pivot X axis, then yaw around Z axis
	const CVector &mo = spec.muzzleOffsetLocal;
	const CVector pitched(
		mo.x,
		mo.y * cP - mo.z * sP,
		mo.y * sP + mo.z * cP);
	const CVector rotated(
		cY * pitched.x - sY * pitched.y,
		sY * pitched.x + cY * pitched.y,
		pitched.z);

	const CMatrix &mat = car->GetMatrix();
	outPivotWorld = mat * spec.turretPivotLocal;
	outMuzzleWorld = mat * (spec.turretPivotLocal + rotated);
	outDirWorld = Multiply3x3(mat, localDir);
	outDirWorld.Normalise();
}

void ComputeSamPodWorld(CAutomobile *car, const CVehicleWeaponSpec &spec,
                        CVector &outPodWorld, CVector &outDirWorld)
{
	const float yaw = car->m_fCarGunLR;
	const float pitch = car->m_fCarGunUD;
	const float cY = Cos(yaw), sY = Sin(yaw);
	const float cP = Cos(pitch), sP = Sin(pitch);

	const CVector localDir(-sY * cP, cY * cP, sP);
	// barrel_hi pitches around its own origin at muzzleOffsetLocal, so only turret yaw rotates the pod pivot.
	const CVector &mo = spec.muzzleOffsetLocal;
	const CVector inHull(
		cY * mo.x - sY * mo.y,
		sY * mo.x + cY * mo.y,
		mo.z);
	const CMatrix &mat = car->GetMatrix();
	outPodWorld = mat * (spec.turretPivotLocal + inHull);
	outDirWorld = Multiply3x3(mat, localDir);
	outDirWorld.Normalise();
}

void ComputeSamTubeLaunchWorld(CAutomobile *car, const CVehicleWeaponSpec &spec, int32 tubeIdx,
                               CVector &outPosWorld, CVector &outDirWorld)
{
	// Exact measured Strela-1M tube mouth offsets relative to barrel_hi pivot (1.15x BRDM-2 v2).
	static const CVector kStrelaTubesLocal[kSamRackSize] = {
		CVector(-1.044f, 1.358f, 0.166f), // L_outer
		CVector(-0.620f, 1.358f, 0.166f), // L_inner
		CVector( 0.620f, 1.358f, 0.166f), // R_inner
		CVector( 1.044f, 1.358f, 0.166f), // R_outer
	};
	const CVector &tube = kStrelaTubesLocal[Clamp(tubeIdx, 0, kSamRackSize - 1)];
	const float yaw = car->m_fCarGunLR;
	const float pitch = car->m_fCarGunUD;
	const float cY = Cos(yaw), sY = Sin(yaw);
	const float cP = Cos(pitch), sP = Sin(pitch);

	const CVector localDir(-sY * cP, cY * cP, sP);
	const CVector tubePitched(
		tube.x,
		tube.y * cP - tube.z * sP,
		tube.y * sP + tube.z * cP);
	const CVector inTurret = spec.muzzleOffsetLocal + tubePitched;
	const CVector inHull(
		cY * inTurret.x - sY * inTurret.y,
		sY * inTurret.x + cY * inTurret.y,
		inTurret.z);
	const CMatrix &mat = car->GetMatrix();
	outPosWorld = mat * (spec.turretPivotLocal + inHull);
	outDirWorld = Multiply3x3(mat, localDir);
	outDirWorld.Normalise();
}

void ApplyCannonRecoil(CAutomobile *car, const CVehicleWeaponSpec &spec, const CVector &muzzleDir);

void ResetSamLockTarget(SamState &sam)
{
	sam.targetRef = -1;
	sam.lockState = 0;
	sam.lockProgress = 0.0f;
	sam.targetDist = 0.0f;
	sam.holdGraceStartMs = 0;
	sam.holdGraceActive = false;
	sam.manualPick = false;
}

SamRack *FindSamRack(int32 vehRef)
{
	for (SamRack &rack : s_live.samRacks)
		if (rack.vehRef == vehRef)
			return &rack;
	return nil;
}

// The seeker is about to serve another launcher: keep what this one had in its tubes.
void StoreSamRack(const SamState &sam, uint32 now)
{
	if (sam.ownerVehRef < 0)
		return;
	SamRack *slot = FindSamRack(sam.ownerVehRef);
	if (!sam.reloading && sam.readyMissiles >= kSamRackSize) {
		if (slot)
			*slot = SamRack{}; // a full rack needs no memory
		return;
	}
	for (SamRack &rack : s_live.samRacks) {
		if (slot)
			break;
		if (rack.vehRef < 0 || !ResolveVehicle(rack.vehRef))
			slot = &rack;
	}
	if (!slot) {
		// All in use: the one stored longest ago gives way.
		slot = &s_live.samRacks[0];
		for (SamRack &rack : s_live.samRacks)
			if (now - rack.storedMs > now - slot->storedMs)
				slot = &rack;
	}
	slot->vehRef = sam.ownerVehRef;
	slot->readyMissiles = sam.readyMissiles;
	slot->nextTubeIdx = sam.nextTubeIdx;
	slot->reloadStartMs = sam.reloadStartMs;
	slot->reloading = sam.reloading;
	slot->storedMs = now;
}

// sam has just been reset for its owner: give it back the rack that launcher was left with.
void TakeSamRack(SamState &sam)
{
	SamRack *rack = FindSamRack(sam.ownerVehRef);
	if (!rack)
		return;
	sam.readyMissiles = rack->readyMissiles;
	sam.nextTubeIdx = rack->nextTubeIdx;
	sam.reloadStartMs = rack->reloadStartMs;
	sam.reloading = rack->reloading;
	*rack = SamRack{};
}

void UpdateSamSeeker(CAutomobile *car, const CVehicleWeaponSpec &spec, bool switchTarget)
{
#ifdef ACE_COMBAT_MISSILE_FCS
	SamState &sam = s_live.sam;
	const int32 ownerRef = CPools::GetVehicleRef(car);
	const uint32 now = CTimer::GetTimeInMilliseconds();
	if (sam.ownerVehRef != ownerRef) {
		StoreSamRack(sam, now);
		sam = SamState{};
		sam.ownerVehRef = ownerRef;
		TakeSamRack(sam);
	}
	const float dtSec = CTimer::GetTimeStepInSeconds();
	sam.lastUpdateFrame = CTimer::GetFrameCounter();

	if (sam.reloading) {
		if (now - sam.reloadStartMs >= kSamRackReloadMs) {
			sam.reloading = false;
			sam.readyMissiles = kSamRackSize;
			sam.nextTubeIdx = 0;
		}
	}

	const bool bLoaded = !sam.reloading && sam.readyMissiles > 0;
	CVector podW, boresight;
	ComputeSamPodWorld(car, spec, podW, boresight);
	const CVector origin = podW;

	if (sam.visitedCount > 0 && now - sam.lastCycleMs >= 1200u)
		sam.visitedCount = 0;

	// Scan only valid airborne targets (pure anti-air).
	struct SamCand { int32 ref; float distSq; float dot; bool hostile; bool inCone; };
	SamCand cands[64];
	int32 nCands = 0;
	const float lockMaxRange = spec.maxRange;
	const float cosLockCone = Cos(DEGTORAD(kSamLockConeDeg));
	CVehiclePool *pool = CPools::GetVehiclePool();
	if (pool) {
		for (int32 i = 0; i < pool->GetSize() && nCands < ARRAY_SIZE(cands); ++i) {
			CVehicle *v = pool->GetSlot(i);
			if (!v || v == car || !CFighterMissiles::IsValidAirTarget(v, false))
				continue;
			const CVector off = v->GetPosition() - origin;
			const float dSq = off.MagnitudeSqr();
			if (dSq < 1.0f || dSq > sq(kSamDetectRange))
				continue;
			const float d = Sqrt(dSq);
			const float dot = Clamp(DotProduct(boresight, off) / d, -1.0f, 1.0f);
			bool hostile = v->IsHeli() || v->GetModelIndex() == MI_POLMAV;
#ifdef AIR_UNIT_MANAGER
			if (CAirUnitMgr::IsHostileFighter(v))
				hostile = true;
#endif
			const bool inCone = (d >= kSamMinAcquireRange && d <= lockMaxRange && dot >= cosLockCone);
			cands[nCands++] = { CPools::GetVehicleRef(v), dSq, dot, hostile, inCone };
		}
	}

	// Validate existing target
	CVehicle *curTarget = ResolveVehicle(sam.targetRef);
	if (!curTarget || !CFighterMissiles::IsValidAirTarget(curTarget, false) ||
	    (curTarget->GetPosition() - origin).MagnitudeSqr() > sq(kSamDetectRange)) {
		ResetSamLockTarget(sam);
		curTarget = nil;
	}

	auto isVisited = [&](int32 ref) {
		for (int32 k = 0; k < sam.visitedCount; ++k)
			if (sam.visitedRefs[k] == ref) return true;
		return false;
	};
	auto remember = [&](int32 ref) {
		if (ref >= 0 && sam.visitedCount < ARRAY_SIZE(sam.visitedRefs) && !isVisited(ref))
			sam.visitedRefs[sam.visitedCount++] = ref;
	};

	// Prioritize targets inside lock cone & hostile air threats over distant ambient planes.
	auto better = [](const SamCand &a, const SamCand &b) {
		if (a.inCone != b.inCone) return a.inCone;
		if (a.hostile != b.hostile) return a.hostile;
		const int32 ba = (int32)(RADTODEG(Acos(Clamp(a.dot, -1.0f, 1.0f))) / 4.0f);
		const int32 bb = (int32)(RADTODEG(Acos(Clamp(b.dot, -1.0f, 1.0f))) / 4.0f);
		if (ba != bb) return ba < bb;
		return a.distSq < b.distSq;
	};

	// Compute next cycling candidate
	int32 bestAuto = -1;
	int32 bestAlt = -1;
	int32 bestUnvisited = -1;
	bool curInCone = false;
	bool curHostile = false;
	for (int32 i = 0; i < nCands; ++i) {
		if (bestAuto < 0 || better(cands[i], cands[bestAuto]))
			bestAuto = i;
		if (cands[i].ref == sam.targetRef) {
			curInCone = cands[i].inCone;
			curHostile = cands[i].hostile;
			continue;
		}
		if (bestAlt < 0 || better(cands[i], cands[bestAlt]))
			bestAlt = i;
		if (!isVisited(cands[i].ref) && (bestUnvisited < 0 || better(cands[i], cands[bestUnvisited])))
			bestUnvisited = i;
	}

	// A target the player chose stays for a while, even outside the cone: the automatic choice
	// below would otherwise take it back in the next frame.
	const bool manualHeld = sam.manualPick && now - sam.manualPickMs < kSamManualHoldMs;
	if (switchTarget && nCands > 1) {
		if (bestUnvisited < 0)
			sam.visitedCount = 0;
		const int32 pick = (bestUnvisited >= 0) ? bestUnvisited : bestAlt;
		if (pick >= 0) {
			remember(sam.targetRef);
			remember(cands[pick].ref);
			sam.lastCycleMs = now;
			sam.targetRef = cands[pick].ref;
			sam.lockState = FIGHTER_LOCK_TRACKING;
			sam.lockProgress = 0.0f;
			sam.holdGraceStartMs = 0;
			sam.holdGraceActive = false;
			sam.manualPick = true;
			sam.manualPickMs = now;
			curTarget = ResolveVehicle(sam.targetRef);
			if (!CCutsceneMgr::IsRunning() && !CTimer::GetIsUserPaused())
				DMAudio.PlayFrontEndSound(SOUND_FRONTEND_HIGHLIGHT_OPTION, 0);
		}
	} else if (bestAuto >= 0 &&
	           (!curTarget ||
	            (!manualHeld && sam.lockState <= FIGHTER_LOCK_TRACKING && !curInCone &&
	             (cands[bestAuto].inCone || (!curHostile && cands[bestAuto].hostile))))) {
		sam.targetRef = cands[bestAuto].ref;
		sam.lockState = FIGHTER_LOCK_TRACKING;
		sam.lockProgress = 0.0f;
		sam.holdGraceStartMs = 0;
		sam.holdGraceActive = false;
		sam.manualPick = false;
		curTarget = ResolveVehicle(sam.targetRef);
	}
	sam.nextRef = (bestUnvisited >= 0) ? cands[bestUnvisited].ref : (bestAlt >= 0 ? cands[bestAlt].ref : -1);

	if (!curTarget) {
		ResetSamLockTarget(sam);
		return;
	}

	sam.targetPos = curTarget->GetPosition();
	const CVector toTgt = sam.targetPos - origin;
	const float dist = toTgt.Magnitude();
	sam.targetDist = dist;
	if (dist < 1.0f || dist > kSamDetectRange) {
		ResetSamLockTarget(sam);
		return;
	}
	const CVector tgtDir = toTgt * (1.0f / dist);
	const float dot = DotProduct(boresight, tgtDir);
	const bool inAcquire = (dist >= kSamMinAcquireRange && dist <= lockMaxRange && dot >= cosLockCone);
	const bool inHold = (dist >= kSamMinHoldRange && dist <= lockMaxRange && dot >= Cos(DEGTORAD(kSamHoldConeDeg)));

	bool losClear = true;
	if (bLoaded && ((sam.lockState == FIGHTER_LOCK_LOCKED && inHold) || (sam.lockState != FIGHTER_LOCK_LOCKED && inAcquire))) {
		CEntity *prevIgnore = CWorld::pIgnoreEntity;
		CWorld::pIgnoreEntity = car;
		losClear = CWorld::GetIsLineOfSightClear(origin, sam.targetPos,
			true, false, false, false, false, true, false);
		CWorld::pIgnoreEntity = prevIgnore;
	}

	if (!bLoaded) {
		sam.lockState = FIGHTER_LOCK_TRACKING;
		sam.lockProgress = 0.0f;
		sam.holdGraceStartMs = 0;
		sam.holdGraceActive = false;
	} else if (sam.lockState == FIGHTER_LOCK_LOCKED) {
		if (inHold && losClear) {
			sam.holdGraceStartMs = 0;
			sam.holdGraceActive = false;
			sam.lockProgress = 1.0f;
		} else {
			if (!sam.holdGraceActive) {
				sam.holdGraceActive = true;
				sam.holdGraceStartMs = now;
			}
			if (dist > lockMaxRange || dist < kSamMinHoldRange || now - sam.holdGraceStartMs >= kSamHoldGraceMs) {
				sam.lockState = FIGHTER_LOCK_TRACKING;
				sam.lockProgress = 0.0f;
				sam.holdGraceStartMs = 0;
				sam.holdGraceActive = false;
			}
		}
	} else {
		if (inAcquire && losClear && std::isfinite(dtSec) && dtSec > 0.0f) {
			sam.lockState = FIGHTER_LOCK_ACQUIRING;
			sam.lockProgress += (dtSec * 1000.0f) / kSamLockTimeMs;
			if (sam.lockProgress >= 1.0f) {
				sam.lockProgress = 1.0f;
				sam.lockState = FIGHTER_LOCK_LOCKED;
				sam.holdGraceStartMs = 0;
				sam.holdGraceActive = false;
			}
		} else if (std::isfinite(dtSec) && dtSec > 0.0f) {
			sam.lockProgress = Max(0.0f, sam.lockProgress - dtSec * 1.1f);
			if (sam.lockProgress <= 0.001f) {
				sam.lockProgress = 0.0f;
				sam.lockState = FIGHTER_LOCK_TRACKING;
			}
		}
	}
#else
	(void)car; (void)spec; (void)switchTarget;
#endif
}

bool FireSamMissile(CAutomobile *car, const CVehicleWeaponSpec &spec)
{
#ifdef ACE_COMBAT_MISSILE_FCS
	SamState &sam = s_live.sam;
	if (sam.ownerVehRef != CPools::GetVehicleRef(car) || sam.lockState != FIGHTER_LOCK_LOCKED ||
	    sam.reloading || sam.readyMissiles <= 0)
		return false;
	CVehicle *target = ResolveVehicle(sam.targetRef);
	if (!target || !CFighterMissiles::IsValidAirTarget(target, false))
		return false;

	const int32 tubeIdx = sam.nextTubeIdx % kSamRackSize;
	CVector launchPos, launchDir;
	ComputeSamTubeLaunchWorld(car, spec, tubeIdx, launchPos, launchDir);

	// Orthonormal launch basis aligned with tube direction
	CVector refUp = (Abs(launchDir.z) < 0.92f) ? CVector(0.0f, 0.0f, 1.0f) : CVector(1.0f, 0.0f, 0.0f);
	CVector right = CrossProduct(launchDir, refUp);
	right.Normalise();
	CVector up = CrossProduct(right, launchDir);
	up.Normalise();
	CMatrix launchMat;
	launchMat.GetRight() = right;
	launchMat.GetForward() = launchDir;
	launchMat.GetUp() = up;
	launchMat.GetPosition() = launchPos;

	// CFighterMissiles uses units/frame (m/s / 50).
	const float carrierFwd = Max(0.0f, DotProduct(car->m_vecMoveSpeed, launchDir));
	const float speedUnits = Max(2.5f, spec.muzzleSpeedMps / 50.0f);
	const float launchSpeed = carrierFwd + 0.85f;
	const float accel = 0.45f;

	// The lock looks at buildings only. With a lamp post, a tree, a car, a ped or water so close in
	// front of the tube that the missile would be lost before it arms, the missile stays in the tube.
	if (CFighterMissiles::IsLaunchBlocked(car, launchPos, launchDir, launchSpeed, speedUnits, accel)) {
		const uint32 now = CTimer::GetTimeInMilliseconds();
		if (!sam.tubeBlockedSaid || now - sam.tubeBlockedMs >= 700u) {
			sam.tubeBlockedSaid = true;
			sam.tubeBlockedMs = now;
			DMAudio.PlayFrontEndSound(SOUND_FRONTEND_FAIL, 0);
		}
		return false;
	}

	// Drawn with the game's rocket model, as the rockets of the aircraft pods are.
	RpAtomic *missileAtomic = nil;
	int32 missileModelId = -1;
	CBaseModelInfo *missileInfo = CModelInfo::GetModelInfo(MI_MISSILE);
	if (missileInfo && missileInfo->GetRwObject() && RwObjectGetType(missileInfo->GetRwObject()) == rpATOMIC) {
		missileAtomic = (RpAtomic*)missileInfo->GetRwObject();
		missileModelId = MI_MISSILE;
	}
	CFighterMissiles::Spawn(missileAtomic, launchMat, launchDir, launchSpeed, car, car->pDriver, target,
		speedUnits, 62.0f, 55.0f, accel, missileModelId, false, kSamMissileLifetimeMs);

	// Strela-1M launch flash at tube mouth + solid-propellant backblast plume behind canister
	const RwRGBA flashCol = { 255, 226, 150, 255 };
	const RwRGBA plumeCol = { 215, 212, 205, 195 };
	const RwRGBA rearCol  = { 195, 192, 186, 175 };
	const CVector vehVel = car->m_vecMoveSpeed;
	CParticle::AddParticle(PARTICLE_GUNFLASH, launchPos + launchDir * 0.25f, vehVel, nil, 0.95f, flashCol, 0, 0, 0, 95);
	for (int32 i = 0; i < 6; ++i) {
		const CVector jitter(
			CGeneral::GetRandomNumberInRange(-0.08f, 0.08f),
			CGeneral::GetRandomNumberInRange(-0.08f, 0.08f),
			CGeneral::GetRandomNumberInRange(-0.06f, 0.08f));
		CParticle::AddParticle(PARTICLE_GUNSMOKE2, launchPos + launchDir * (0.15f * i),
			vehVel + launchDir * CGeneral::GetRandomNumberInRange(0.05f, 0.16f) + jitter,
			nil, CGeneral::GetRandomNumberInRange(0.55f, 1.05f), plumeCol,
			CGeneral::GetRandomNumberInRange(-2, 2), CGeneral::GetRandomNumberInRange(0, 359), 0, 680);
	}
	const CVector backPos = launchPos - launchDir * 2.55f;
	for (int32 i = 0; i < 8; ++i) {
		const CVector jitter(
			CGeneral::GetRandomNumberInRange(-0.14f, 0.14f),
			CGeneral::GetRandomNumberInRange(-0.14f, 0.14f),
			CGeneral::GetRandomNumberInRange(-0.10f, 0.14f));
		CParticle::AddParticle(PARTICLE_ENGINE_SMOKE2, backPos - launchDir * (0.28f * i),
			vehVel - launchDir * CGeneral::GetRandomNumberInRange(0.18f, 0.42f) + jitter,
			nil, CGeneral::GetRandomNumberInRange(0.85f, 1.55f), rearCol,
			CGeneral::GetRandomNumberInRange(-2, 2), CGeneral::GetRandomNumberInRange(0, 359), 0, 920);
	}
	ApplyCannonRecoil(car, spec, launchDir);
	if (car == FindPlayerVehicle()) {
		TheCamera.CamShake(0.14f, launchPos.x, launchPos.y, launchPos.z);
		CPad::GetPad(0)->StartShake_Distance(140, 95, launchPos.x, launchPos.y, launchPos.z);
	}
	DMAudio.PlayOneShot(car->m_audioEntityId, SOUND_WEAPON_SHOT_FIRED, 4.0f);

	sam.nextTubeIdx = (tubeIdx + 1) % kSamRackSize;
	sam.readyMissiles--;
	if (sam.readyMissiles <= 0) {
		sam.readyMissiles = 0;
		sam.reloading = true;
		sam.reloadStartMs = CTimer::GetTimeInMilliseconds();
		sam.lockState = FIGHTER_LOCK_TRACKING;
		sam.lockProgress = 0.0f;
		sam.holdGraceStartMs = 0;
		sam.holdGraceActive = false;
	}
	return true;
#else
	(void)car; (void)spec;
	return false;
#endif
}

void SetRibbonVertex(RwIm3DVertex *pVert, const CVector &pos, uint8 r, uint8 g, uint8 b, uint8 a)
{
	RwIm3DVertexSetPos(pVert, pos.x, pos.y, pos.z);
	RwIm3DVertexSetRGBA(pVert, r, g, b, a);
	RwIm3DVertexSetU(pVert, 0.0f);
	RwIm3DVertexSetV(pVert, 0.0f);
}

void EmitShellRibbon(const CVector &headPos, const CVector &tailPos, const CVector &sideAxis,
                     float halfWidth, uint8 hr, uint8 hg, uint8 hb, uint8 ha,
                     uint8 mr, uint8 mg, uint8 mb, uint8 ma)
{
	const CVector span = headPos - tailPos;
	const CVector neck = tailPos + span * 0.84f;
	const CVector mid  = tailPos + span * 0.40f;

	RwImVertexIndex *pIdx = nil;
	RwIm3DVertex *pVert = nil;
	RenderBuffer::StartStoring(12, 6, &pIdx, &pVert);

	SetRibbonVertex(&pVert[0], headPos, hr, hg, hb, ha);
	SetRibbonVertex(&pVert[1], neck - sideAxis * halfWidth, hr, hg, hb, ha);
	SetRibbonVertex(&pVert[2], neck + sideAxis * halfWidth, hr, hg, hb, ha);
	SetRibbonVertex(&pVert[3], mid  - sideAxis * (halfWidth * 0.65f), mr, mg, mb, ma);
	SetRibbonVertex(&pVert[4], mid  + sideAxis * (halfWidth * 0.65f), mr, mg, mb, ma);
	SetRibbonVertex(&pVert[5], tailPos, mr, mg, mb, 0);

	pIdx[0]  = 0; pIdx[1]  = 1; pIdx[2]  = 2;
	pIdx[3]  = 1; pIdx[4]  = 3; pIdx[5]  = 2;
	pIdx[6]  = 2; pIdx[7]  = 3; pIdx[8]  = 4;
	pIdx[9]  = 3; pIdx[10] = 5; pIdx[11] = 4;

	RenderBuffer::StopStoring();
}

// ============================================================================
// 4. Deep-Tuned GTA HD Muzzle Blast, Ground Dust Ring & Directional Recoil
// ============================================================================
void SpawnGroundShockwaveDust(CAutomobile *car, const CVector &muzzlePos)
{
	if (!s_tuning.showGroundDust || !car)
		return;
	const CVector probeStart(muzzlePos.x, muzzlePos.y, muzzlePos.z + 0.5f);
	CColPoint cp;
	CEntity *surfEnt = nil;
	if (!CWorld::ProcessVerticalLine(probeStart, muzzlePos.z - 6.5f, cp, surfEnt,
	        true, false, false, true, false, false, nil))
		return;

	// Do not spawn dirt shockwave on open water
	float waterZ = -1000.0f;
	if (CWaterLevel::GetWaterLevelNoWaves(cp.point.x, cp.point.y, cp.point.z + 0.5f, &waterZ) &&
	    waterZ >= cp.point.z - 0.1f)
		return;

	const RwRGBA dustCol = { 172, 160, 142, 155 };
	const RwRGBA mistCol = { 195, 186, 170, 115 };
	const int32 ringCount = 14;
	for (int32 i = 0; i < ringCount; ++i) {
		const float ang = (TWOPI * (float)i / (float)ringCount) + CGeneral::GetRandomNumberInRange(-0.14f, 0.14f);
		const float rad = CGeneral::GetRandomNumberInRange(3.2f, 5.2f);
		const CVector outDir(Cos(ang), Sin(ang), 0.0f);
		const CVector spawnPos(cp.point.x + outDir.x * rad, cp.point.y + outDir.y * rad, cp.point.z + 0.22f);
		const CVector vel = outDir * CGeneral::GetRandomNumberInRange(0.14f, 0.28f) +
		                    CVector(0.0f, 0.0f, CGeneral::GetRandomNumberInRange(0.02f, 0.065f));
		CParticle::AddParticle((i & 1) ? PARTICLE_CAR_DUST : PARTICLE_HELI_DUST,
			spawnPos, vel, nil, CGeneral::GetRandomNumberInRange(0.95f, 1.75f),
			(i & 1) ? dustCol : mistCol, CGeneral::GetRandomNumberInRange(-2, 2),
			CGeneral::GetRandomNumberInRange(0, 359), 0, CGeneral::GetRandomNumberInRange(650, 1150));
	}
}

void SpawnMuzzleBlast(CAutomobile *car, const CVehicleWeaponSpec &spec,
                      const CVector &muzzlePos, const CVector &muzzleDir)
{
	const uint32 now = CTimer::GetTimeInMilliseconds();

	// Register persistent muzzle flash & post-shot barrel smoke vent
	MuzzleBlastFx *slot = &s_live.flashes[0];
	for (MuzzleBlastFx &fx : s_live.flashes) {
		if (!fx.active) {
			slot = &fx;
			break;
		}
		if (fx.startMs < slot->startMs)
			slot = &fx;
	}
	slot->active = true;
	slot->kind = spec.kind;
	slot->vehRef = CPools::GetVehicleRef(car);
	slot->worldPos = muzzlePos;
	slot->worldDir = muzzleDir;
	slot->startMs = now;
	slot->flashDurationMs = (spec.kind == VEHWEP_TANK_CANNON) ? 120u : (spec.kind == VEHWEP_AUTOCANNON ? 75u : 45u);
	slot->ventEndMs = (spec.kind == VEHWEP_TANK_CANNON) ? 880u : 0u;
	slot->nextVentAgeMs = 130u;

	const CVector vehVel = car->m_vecMoveSpeed;

	// Construct local right/up around muzzle axis for symmetric muzzle-brake gas vents
	CVector side = CrossProduct(muzzleDir, CVector(0.0f, 0.0f, 1.0f));
	if (side.MagnitudeSqr() < 0.001f)
		side = CVector(1.0f, 0.0f, 0.0f);
	side.Normalise();
	CVector up = CrossProduct(side, muzzleDir);
	up.Normalise();

	if (spec.kind == VEHWEP_TANK_CANNON) {
		// A. Core white-hot & fiery forward jet
		const RwRGBA hotCore  = { 255, 225, 165, 255 };
		const RwRGBA fireCol  = { 255, 150,  52, 235 };
		const RwRGBA smokeCol = { 165, 158, 148, 175 };
		const RwRGBA darkSmk  = {  92,  88,  84, 155 };

		CParticle::AddParticle(PARTICLE_EXPLOSION_MFAST, muzzlePos + muzzleDir * 0.45f,
			vehVel + muzzleDir * 0.14f, nil, 1.35f, fireCol, 0, CGeneral::GetRandomNumberInRange(0, 359), 0, 150);
		CParticle::AddParticle(PARTICLE_GUNFLASH, muzzlePos + muzzleDir * 0.15f,
			vehVel, nil, 0.95f, hotCore, 0, 0, 0, 110);
		CParticle::AddParticle(PARTICLE_GUNFLASH, muzzlePos + muzzleDir * 0.85f,
			vehVel + muzzleDir * 0.12f, nil, 0.62f, fireCol, 0, 0, 0, 110);
		CParticle::AddParticle(PARTICLE_GUNFLASH, muzzlePos + muzzleDir * 1.45f,
			vehVel + muzzleDir * 0.18f, nil, 0.36f, fireCol, 0, 0, 0, 95);

		// B. High-pressure forward propellant plume
		for (int32 i = 0; i < 16; ++i) {
			const float t = (float)(i + 1) / 16.0f;
			const CVector spread =
				side * CGeneral::GetRandomNumberInRange(-0.08f, 0.08f) +
				up   * CGeneral::GetRandomNumberInRange(-0.06f, 0.08f);
			const CVector vel = vehVel + muzzleDir * CGeneral::GetRandomNumberInRange(0.18f, 0.68f) * t + spread;
			CParticle::AddParticle(PARTICLE_GUNSMOKE2, muzzlePos + muzzleDir * (0.25f + t * 1.4f),
				vel, nil, CGeneral::GetRandomNumberInRange(0.45f, 1.45f) * (0.4f + 0.6f * t),
				(i % 3 == 0) ? darkSmk : smokeCol, CGeneral::GetRandomNumberInRange(-3, 3),
				CGeneral::GetRandomNumberInRange(0, 359), 0, CGeneral::GetRandomNumberInRange(420, 820));
		}

		// C. Symmetric muzzle-brake lateral gas jets (signature modern MBT look)
		for (int32 sSign = -1; sSign <= 1; sSign += 2) {
			for (int32 j = 0; j < 4; ++j) {
				const float f = (float)(j + 1) / 4.0f;
				const CVector jetDir = side * ((float)sSign * CGeneral::GetRandomNumberInRange(0.22f, 0.42f) * f) +
				                       muzzleDir * CGeneral::GetRandomNumberInRange(0.02f, 0.10f) +
				                       up * CGeneral::GetRandomNumberInRange(-0.04f, 0.06f);
				CParticle::AddParticle(PARTICLE_GUNSMOKE2, muzzlePos + side * ((float)sSign * 0.25f),
					vehVel + jetDir, nil, CGeneral::GetRandomNumberInRange(0.55f, 1.15f),
					smokeCol, CGeneral::GetRandomNumberInRange(-2, 2),
					CGeneral::GetRandomNumberInRange(0, 359), 0, CGeneral::GetRandomNumberInRange(350, 680));
			}
		}

		// D. Ground shockwave dust ring beneath barrel
		SpawnGroundShockwaveDust(car, muzzlePos);
	} else if (spec.kind == VEHWEP_AUTOCANNON) {
		// Realistic M242 flash-suppressor blast: crisp white-amber dart + faint lateral wisps + light grey smoke
		const RwRGBA hotCore  = { 255, 244, 210, 255 };
		const RwRGBA flashCol = { 255, 188, 92, 235 };
		const RwRGBA smkCol   = { 128, 130, 132, 118 };
		const float jitter    = CGeneral::GetRandomNumberInRange(0.88f, 1.16f);
		CParticle::AddParticle(PARTICLE_GUNFLASH, muzzlePos + muzzleDir * 0.16f,
			vehVel, nil, 0.58f * jitter, hotCore, 0, 0, 0, 62);
		CParticle::AddParticle(PARTICLE_GUNFLASH, muzzlePos + muzzleDir * 0.62f,
			vehVel + muzzleDir * 0.08f, nil, 0.34f * jitter, flashCol, 0, 0, 0, 58);
		for (int32 sSign = -1; sSign <= 1; sSign += 2) {
			CParticle::AddParticle(PARTICLE_GUNSMOKE2, muzzlePos + side * ((float)sSign * 0.12f),
				vehVel + side * ((float)sSign * CGeneral::GetRandomNumberInRange(0.10f, 0.18f)) + muzzleDir * 0.04f,
				nil, CGeneral::GetRandomNumberInRange(0.28f, 0.44f), smkCol,
				0, CGeneral::GetRandomNumberInRange(0, 359), 0, 260);
		}
		for (int32 i = 0; i < 4; ++i) {
			const CVector spread =
				side * CGeneral::GetRandomNumberInRange(-0.04f, 0.04f) +
				up   * CGeneral::GetRandomNumberInRange(-0.03f, 0.05f);
			CParticle::AddParticle(PARTICLE_GUNSMOKE2, muzzlePos + muzzleDir * (0.20f + 0.14f * (float)i),
				vehVel + muzzleDir * CGeneral::GetRandomNumberInRange(0.10f, 0.28f) + spread,
				nil, CGeneral::GetRandomNumberInRange(0.32f, 0.62f), smkCol,
				0, CGeneral::GetRandomNumberInRange(0, 359), 0, CGeneral::GetRandomNumberInRange(260, 420));
		}
	} else {
		// Compact crisp flash & light smoke for turret MG
		const RwRGBA flashCol = { 255, 210, 120, 240 };
		const RwRGBA smkCol   = { 155, 152, 148, 120 };
		CParticle::AddParticle(PARTICLE_GUNFLASH, muzzlePos + muzzleDir * 0.15f,
			vehVel, nil, 0.28f, flashCol, 0, 0, 0, 70);
		for (int32 i = 0; i < 2; ++i) {
			CParticle::AddParticle(PARTICLE_GUNSMOKE2, muzzlePos + muzzleDir * 0.2f,
				vehVel + muzzleDir * CGeneral::GetRandomNumberInRange(0.08f, 0.24f),
				nil, 0.28f * CGeneral::GetRandomNumberInRange(0.6f, 1.2f), smkCol,
				0, CGeneral::GetRandomNumberInRange(0, 359), 0, 280);
		}
	}
}

void ApplyCannonRecoil(CAutomobile *car, const CVehicleWeaponSpec &spec, const CVector &muzzleDir)
{
	if (!car || !s_tuning.enableRecoilRocking)
		return;
	if (spec.recoilPushScale > 0.0f) {
		// Linear hull kickback scaled by vehicle mass (heavier feel than vanilla flat hop)
		const float pushMag = car->m_fMass * 0.048f * spec.recoilPushScale;
		car->ApplyMoveForce(-muzzleDir * pushMag);
	}
	if (spec.recoilTurnScale > 0.0f) {
		// Directional torque applied at turret elevation above center of mass:
		// firing forward rocks nose up; firing broadside rocks the heavy hull laterally.
		const CVector worldArm = Multiply3x3(car->GetMatrix(), CVector(0.0f, -0.35f, 1.65f));
		const CVector worldImpulse = -muzzleDir * (car->m_fTurnMass * 0.017f * spec.recoilTurnScale);
		car->ApplyTurnForce(worldImpulse, worldArm);
	}
	if (car == FindPlayerVehicle()) {
		const CVector p = car->GetPosition();
		if (spec.kind == VEHWEP_TANK_CANNON) {
			TheCamera.CamShake(0.42f, p.x, p.y, p.z);
			CPad::GetPad(0)->StartShake_Distance(220, 115, p.x, p.y, p.z);
		} else if (spec.kind == VEHWEP_AUTOCANNON) {
			TheCamera.CamShake(0.055f, p.x, p.y, p.z);
			CPad::GetPad(0)->StartShake_Distance(85, 52, p.x, p.y, p.z);
		}
	}
}

void SpawnImpactLight(const CVector &pos, float radius, uint32 durationMs)
{
	ImpactLightFx *slot = &s_live.lights[0];
	for (ImpactLightFx &l : s_live.lights) {
		if (!l.active) {
			slot = &l;
			break;
		}
		if (l.startMs < slot->startMs)
			slot = &l;
	}
	slot->active = true;
	slot->pos = pos;
	slot->startMs = CTimer::GetTimeInMilliseconds();
	slot->durationMs = durationMs;
	slot->maxRadius = radius;
}

void BuildNormalBasis(const CVector &rawNormal, CVector &outN, CVector &outT1, CVector &outT2)
{
	outN = rawNormal;
	if (outN.MagnitudeSqr() < 0.01f)
		outN = CVector(0.0f, 0.0f, 1.0f);
	outN.Normalise();
	const CVector ref = (Abs(outN.z) < 0.9f) ? CVector(0.0f, 0.0f, 1.0f) : CVector(1.0f, 0.0f, 0.0f);
	outT1 = CrossProduct(outN, ref);
	outT1.Normalise();
	outT2 = CrossProduct(outN, outT1);
	outT2.Normalise();
}

void SpawnAutocannonImpactFx(const CVector &pos, const CVector &normal, bool hitMetal, bool hitWater, float sizeScale = 1.0f)
{
	AutocannonImpactFx *slot = &s_live.autoImpacts[0];
	for (AutocannonImpactFx &fx : s_live.autoImpacts) {
		if (!fx.active) {
			slot = &fx;
			break;
		}
		if (fx.startMs < slot->startMs)
			slot = &fx;
	}
	const uint32 now = CTimer::GetTimeInMilliseconds();
	slot->active = true;
	slot->hitMetal = hitMetal;
	slot->hitWater = hitWater;
	slot->pos = pos;
	slot->normal = normal;
	slot->startMs = now;
	slot->flashMs = hitWater ? 95u : (uint32)CGeneral::GetRandomNumberInRange(115, 155);
	slot->smokeEndMs = hitWater ? 260u : (uint32)CGeneral::GetRandomNumberInRange(360, 560);
	slot->nextSmokeMs = now + 70u;
	slot->coreSize = (hitWater ? 0.85f : (hitMetal ? 1.38f : 1.18f) * CGeneral::GetRandomNumberInRange(0.88f, 1.16f)) * sizeScale;
	slot->lightRadius = (hitWater ? 8.5f : (hitMetal ? 16.5f : 14.0f) * CGeneral::GetRandomNumberInRange(0.90f, 1.14f)) * sizeScale;
}

void PlayAutocannonImpactAudio(const CVector &hitPos, bool playerShot, bool hitWater,
                               float pitchMult = 1.0f, float gainScale = 1.0f, float refDistOverride = 38.0f)
{
	const uint32 now = CTimer::GetTimeInMilliseconds();
	const bool tooClose = (now - s_live.lastAutoImpactSfxMs < 75u) &&
		((hitPos - s_live.lastAutoImpactSfxPos).MagnitudeSqr() < SQR(12.0f));
	if (tooClose)
		return;
	float pitchScale = 1.0f;
#ifdef USE_TIME_SCALE_FOR_AUDIO
	pitchScale = CTimer::GetIsPaused() ? 1.0f : CTimer::GetTimeScale();
#endif
	pitchScale *= Clamp(pitchMult, 0.5f, 1.5f);
	const float gain = (hitWater ? 0.72f : 1.25f) * Clamp(gainScale, 0.1f, 1.5f);
	const float refDist = hitWater ? Max(20.0f, refDistOverride * 0.68f) : Max(14.0f, refDistOverride);
	if (DMAudio.PlayGroundOneShotWav("audio/ifv_25mm_impact.wav", hitPos, playerShot, pitchScale, gain, 250.0f, refDist)) {
		s_live.lastAutoImpactSfxMs = now;
		s_live.lastAutoImpactSfxPos = hitPos;
	}
}

void DetonateProjectile(const VehProjectile &proj, const CVector &hitPos,
                        const CVector &hitNormal, CEntity *hitEntity, bool hitWater)
{
	CPed *ownerPed = (proj.ownerPedRef >= 0) ? CPools::GetPed(proj.ownerPedRef) : nil;
	CVehicle *ownerVeh = (proj.ownerVehRef >= 0) ? CPools::GetVehicle(proj.ownerVehRef) : nil;
	CEntity *culprit = ownerPed ? static_cast<CEntity *>(ownerPed) : static_cast<CEntity *>(ownerVeh);
#ifdef MODERN_TPS_COMBAT
	const auto isCurrentTpsDriver = [&]() {
		return ownerPed && ownerVeh
			&& CPools::GetPed(proj.ownerPedRef) == ownerPed
			&& CPools::GetVehicle(proj.ownerVehRef) == ownerVeh
			&& ownerPed == FindPlayerPed() && ownerVeh == FindPlayerVehicle()
			&& ownerVeh->pDriver == ownerPed && CanShowTpsFeedback();
	};
#endif

	if (hitWater) {
		const RwRGBA splashCol = { 218, 234, 245, 220 };
		if (proj.kind == VEHWEP_AUTOCANNON) {
			// Two-tier realistic HEI-T water detonation: narrow tall column + low spray ring + brief pop flash
			for (int32 i = 0; i < 6; ++i) {
				const float ang = CGeneral::GetRandomNumberInRange(0.0f, TWOPI);
				const float r = CGeneral::GetRandomNumberInRange(0.01f, 0.06f);
				const float vz = CGeneral::GetRandomNumberInRange(0.32f, 0.66f);
				CParticle::AddParticle(PARTICLE_WATERSPRAY,
					hitPos + CVector(Cos(ang) * 0.22f, Sin(ang) * 0.22f, 0.12f),
					CVector(Cos(ang) * r, Sin(ang) * r, vz), nil,
					CGeneral::GetRandomNumberInRange(0.75f, 1.55f),
					splashCol, 0, 0, 0, CGeneral::GetRandomNumberInRange(600, 1050));
			}
			for (int32 i = 0; i < 7; ++i) {
				const float ang = (TWOPI * (float)i) / 7.0f + CGeneral::GetRandomNumberInRange(-0.22f, 0.22f);
				const float r = CGeneral::GetRandomNumberInRange(0.09f, 0.20f);
				const float vz = CGeneral::GetRandomNumberInRange(0.10f, 0.22f);
				CParticle::AddParticle(PARTICLE_BOAT_SPLASH,
					hitPos + CVector(Cos(ang) * 0.55f, Sin(ang) * 0.55f, 0.10f),
					CVector(Cos(ang) * r, Sin(ang) * r, vz), nil,
					CGeneral::GetRandomNumberInRange(0.80f, 1.35f),
					splashCol, 0, 0, 0, CGeneral::GetRandomNumberInRange(500, 880));
			}
			const float waterVfxScale = (proj.splashRadius < 2.0f) ? 0.55f : 1.0f;
			SpawnAutocannonImpactFx(hitPos + CVector(0.0f, 0.0f, 0.25f), CVector(0.0f, 0.0f, 1.0f), false, true, waterVfxScale);
			PlayAutocannonImpactAudio(hitPos, ownerVeh == FindPlayerVehicle(), true);
			return;
		}
		const int32 cnt = (proj.kind == VEHWEP_TANK_CANNON) ? 16 : 6;
		for (int32 i = 0; i < cnt; ++i) {
			const float ang = CGeneral::GetRandomNumberInRange(0.0f, TWOPI);
			const float r = CGeneral::GetRandomNumberInRange(0.02f, proj.kind == VEHWEP_TANK_CANNON ? 0.16f : 0.08f);
			const float vz = CGeneral::GetRandomNumberInRange(0.18f, proj.kind == VEHWEP_TANK_CANNON ? 0.58f : 0.25f);
			CParticle::AddParticle((i & 1) ? PARTICLE_BOAT_SPLASH : PARTICLE_WATERSPRAY,
				hitPos + CVector(Cos(ang) * 0.4f, Sin(ang) * 0.4f, 0.15f),
				CVector(Cos(ang) * r, Sin(ang) * r, vz), nil,
				CGeneral::GetRandomNumberInRange(0.8f, proj.kind == VEHWEP_TANK_CANNON ? 2.4f : 1.0f),
				splashCol, 0, 0, 0, CGeneral::GetRandomNumberInRange(550, 1100));
		}
		if (proj.kind == VEHWEP_TANK_CANNON)
			CExplosion::AddExplosion(nil, culprit, EXPLOSION_TANK_GRENADE, hitPos, 0);
		return;
	}

#ifdef AERIAL_TARGETS_EXPANDED
	if (hitEntity && hitEntity->IsVehicle() && hitEntity->GetModelIndex() == MI_AIRTRAIN) {
		// Big buildings miss CWorld's vehicle blast pass. Use its centre damage, not the tank's zero directDamage.
		const float damage = proj.kind == VEHWEP_TANK_CANNON ? 1100.0f : proj.directDamage;
		CPlane::ApplyGunSegmentHit(CPools::GetVehiclePool()->GetJustIndex(static_cast<CVehicle *>(hitEntity)), hitPos, damage);
		hitEntity = nil;
	}
#endif

	if (proj.kind == VEHWEP_TANK_CANNON) {
#ifdef MODERN_TPS_COMBAT
		bool canReportHit = false;
		if (ownerPed == FindPlayerPed() && hitEntity && CanShowTpsFeedback()) {
			if (hitEntity->IsVehicle()) {
				CVehicle *v = static_cast<CVehicle *>(hitEntity);
				canReportHit = (v->GetStatus() != STATUS_WRECKED) && CanReportTpsVehicleDamage(v);
			} else if (hitEntity->IsPed()) {
				canReportHit = !static_cast<CPed *>(hitEntity)->DyingOrDead();
			}
		}
#endif
		// 1) Native tank explosion (pass nil explodingEntity like vanilla TankControl so
		//    aircraft hits don't double-spawn CAirExplosions or trip AirVigilante friendly-blast exemption)
		CExplosion::AddExplosion(nil, culprit, EXPLOSION_TANK_GRENADE, hitPos, 0);

		// 2) HDR multi-lobe volumetric fireball & billowing dark smoke plume
		CAirExplosions::Spawn(hitPos + CVector(0.0f, 0.0f, 0.45f), CVector(0.0f, 0.0f, 0.0f), 1.35f, 1, nil);
		SpawnImpactLight(hitPos + CVector(0.0f, 0.0f, 1.2f), 32.0f, 240u);

		// 3) High-energy sparks & surface debris spray along impact normal
		CVector n = hitNormal;
		if (n.MagnitudeSqr() < 0.01f)
			n = CVector(0.0f, 0.0f, 1.0f);
		n.Normalise();

		const RwRGBA sparkCol  = { 255, 200, 95, 255 };
		const RwRGBA debrisCol = { 70, 66, 62, 235 };
		for (int32 i = 0; i < 18; ++i) {
			const CVector rnd(
				CGeneral::GetRandomNumberInRange(-0.42f, 0.42f),
				CGeneral::GetRandomNumberInRange(-0.42f, 0.42f),
				CGeneral::GetRandomNumberInRange(0.08f, 0.48f));
			CParticle::AddParticle(PARTICLE_SPARK, hitPos + n * 0.25f,
				n * CGeneral::GetRandomNumberInRange(0.18f, 0.46f) + rnd,
				nil, CGeneral::GetRandomNumberInRange(0.25f, 0.55f), sparkCol, 0, 0, 0,
				CGeneral::GetRandomNumberInRange(260, 520));
		}
		for (int32 i = 0; i < 8; ++i) {
			const CVector rnd(
				CGeneral::GetRandomNumberInRange(-0.28f, 0.28f),
				CGeneral::GetRandomNumberInRange(-0.28f, 0.28f),
				CGeneral::GetRandomNumberInRange(0.16f, 0.42f));
			CParticle::AddParticle(PARTICLE_DEBRIS2, hitPos + n * 0.35f,
				n * 0.16f + rnd, nil, CGeneral::GetRandomNumberInRange(0.35f, 0.75f),
				debrisCol, CGeneral::GetRandomNumberInRange(-6, 6),
				CGeneral::GetRandomNumberInRange(0, 359), 0, CGeneral::GetRandomNumberInRange(700, 1250));
		}
#ifdef MODERN_TPS_COMBAT
		if (canReportHit && isCurrentTpsDriver()) {
			ScopedTpsGunSource source(ownerVeh, true);
			QueueTpsHitMarker(TPS_HIT, &hitPos);
		}
#endif
		return;
	}

	// Reserved MG / Autocannon impact backend
	if (hitEntity) {
		if (hitEntity->IsVehicle()) {
			CVehicle *v = static_cast<CVehicle *>(hitEntity);
#ifdef MODERN_TPS_COMBAT
			const bool wasWrecked = (v->GetStatus() == STATUS_WRECKED);
#endif
			v->InflictDamage(culprit, (proj.kind == VEHWEP_AUTOCANNON) ? WEAPONTYPE_HELICANNON : WEAPONTYPE_M60,
				proj.directDamage, hitPos);
#ifdef MODERN_TPS_COMBAT
			if (!wasWrecked && v != ownerVeh && isCurrentTpsDriver()) {
				ScopedTpsGunSource source(ownerVeh, true);
				if (CanReportTpsVehicleDamage(v))
					QueueTpsHitMarker(v->GetStatus() == STATUS_WRECKED ? TPS_KILL : TPS_HIT, &hitPos);
			}
#endif
		} else if (hitEntity->IsPed()) {
			CPed *p = static_cast<CPed *>(hitEntity);
#ifdef MODERN_TPS_COMBAT
			const bool wasDead = p->DyingOrDead();
#endif
			const float beforeHp = p->m_fHealth + p->m_fArmour;
			const float pedDirectDmg = (proj.kind == VEHWEP_AUTOCANNON)
				? Max(proj.directDamage, 150.0f) : proj.directDamage;
			p->InflictDamage(culprit, (proj.kind == VEHWEP_AUTOCANNON) ? WEAPONTYPE_HELICANNON : WEAPONTYPE_M60,
				pedDirectDmg, PEDPIECE_TORSO, 0);
#ifdef MODERN_TPS_COMBAT
			if (!wasDead && isCurrentTpsDriver()) {
				ScopedTpsGunSource source(ownerVeh, true);
				ScopedTpsGunImpact impact(&hitPos);
				ReportTpsPedDamage(p, culprit, WEAPONTYPE_M60, beforeHp, false);
			}
#endif
		}
	}
	if (proj.kind == VEHWEP_AUTOCANNON) {
		const bool isLight20mm = (proj.splashRadius < 2.0f);
		if (proj.splashRadius > 0.5f) {
			const float splashScale = isLight20mm ? 0.06f : 0.12f;
			CWorld::TriggerExplosion(hitPos, proj.splashRadius, 45.0f, culprit, true, EXPLOSION_GRENADE, hitEntity, splashScale);
		}

		const float vfxScale = isLight20mm ? 0.55f : 1.0f;
		CVehicleWeaponMgr::SpawnAutocannonImpact(hitPos, hitNormal, hitEntity, false,
			ownerVeh == FindPlayerVehicle(), vfxScale, 1.0f, 1.0f, 38.0f);
		return;
	}

	// Turret MG impact backend
	for (int32 i = 0; i < 6; ++i)
		CParticle::AddParticle(PARTICLE_SPARK, hitPos, hitNormal * 0.14f);
	CParticle::AddParticle(PARTICLE_BULLETHIT_SMOKE, hitPos, CVector(0.0f, 0.0f, 0.02f));
}

bool ReadSceneLine(CVehicle *ignore, const CVector &from, const CVector &to,
                   CColPoint &point, CEntity *&entity)
{
	CEntity *previous = CWorld::pIgnoreEntity;
	CWorld::pIgnoreEntity = ignore;
	const bool hit = CWorld::ProcessLineOfSight(from, to, point, entity,
		true, true, true, true, true, true, false);
	CWorld::pIgnoreEntity = previous;
	return hit;
}

enum class SceneStep { Moving, Solid, Water, Finished };

// Water is flat within each fine grid cell. Visit cells in flight order, including dry shore cells.
bool ReadWaterContact(const CVector &from, const CVector &to, CVector &contact)
{
	const CVector step = to - from;
	const auto firstEdge = [](float cell, float delta) {
		if (delta == 0.0f)
			return 2.0f;
		return (Floor(cell) + (delta > 0.0f ? 1.0f : 0.0f) - cell) * SMALL_SECTOR_SIZE / delta;
	};
	float tx = firstEdge(WATER_TO_SMALL_SECTOR_X(from.x + WATER_X_OFFSET), step.x);
	float ty = firstEdge(WATER_TO_SMALL_SECTOR_Y(from.y), step.y);
	for (float entry = 0.0f; entry < 1.0f;) {
		const float exit = Min(1.0f, Min(tx, ty));
		const CVector mid = from + step * ((entry + exit) * 0.5f);
		float level;
		if (CWaterLevel::GetOpenSeaLevelNoWaves(mid.x, mid.y, mid.z, &level)) {
			if (from.z + step.z * entry <= level) {
				contact = from + step * entry;
				return true;
			}
			if (step.z < 0.0f && from.z + step.z * exit <= level) {
				contact = from + step * Clamp((level - from.z) / step.z, entry, exit);
				return true;
			}
		}
		if (tx == exit)
			tx += SMALL_SECTOR_SIZE / Abs(step.x);
		if (ty == exit)
			ty += SMALL_SECTOR_SIZE / Abs(step.y);
		entry = exit;
	}
	// A shoreline at the endpoint belongs to a cell with no interior sample in this step.
	float level;
	if (CWaterLevel::GetOpenSeaLevelNoWaves(to.x, to.y, to.z, &level) && to.z <= level) {
		contact = to;
		return true;
	}
	return false;
}

SceneStep ReadShellContact(CVehicle *owner, const CVector &from, const CVector &to,
                           CColPoint &point, CEntity *&entity, float solidOffset)
{
	if ((to - from).MagnitudeSqr() == 0.0f)
		return SceneStep::Moving;
	bool solid = ReadSceneLine(owner, from, to, point, entity);
#ifdef AERIAL_TARGETS_EXPANDED
	int32 plane = -1;
	CVector planePos;
	if (CPlane::FindClosestGunSegmentHit(from, to, &planePos, &plane, true) &&
	    (!solid || (planePos - from).MagnitudeSqr() < (point.point - from).MagnitudeSqr())) {
		entity = CPools::GetVehiclePool()->GetSlot(plane);
		point.point = planePos;
		point.normal = from - to;
		point.normal.Normalise();
		solid = true;
		solidOffset = 0.0f;
	}
#endif
	CVector water;
	if (ReadWaterContact(from, to, water) &&
	    (!solid || (water - from).MagnitudeSqr() < (point.point - from).MagnitudeSqr())) {
		point.point = water;
		point.normal = CVector(0.0f, 0.0f, 1.0f);
		entity = nil;
		return SceneStep::Water;
	}
	if (!solid)
		return SceneStep::Moving;
	point.point += point.normal * solidOffset;
	return SceneStep::Solid;
}

void InitMotion(VehProjectile &p, CAutomobile *car, const CVehicleWeaponSpec &spec,
                const CVector &start, const CVector &dir)
{
	p.pos = p.prevPos = start;
	p.velMps = dir * spec.muzzleSpeedMps + car->m_vecMoveSpeed * 50.0f;
	p.gravityMps2 = spec.gravityMps2;
	p.distTravelled = 0.0f;
	p.maxRange = spec.maxRange;
}

// Advance only the supplied value. Effects and gameplay events belong to Update.
SceneStep StepScene(VehProjectile &p, CVehicle *owner, float dt, uint32 ageMs,
                    CColPoint &point, CEntity *&entity)
{
	if (ageMs >= kLifetimeMs || p.distTravelled >= p.maxRange)
		return SceneStep::Finished;

	p.prevPos = p.pos;
	p.velMps.z -= p.gravityMps2 * dt;
	const CVector step = p.velMps * dt;
	const float length = step.Magnitude();
	const float remaining = p.maxRange - p.distTravelled;
	const bool last = length >= remaining;
	const CVector nextPos = p.pos + step * (last ? remaining / length : 1.0f);
	const SceneStep contact = ReadShellContact(owner, p.prevPos, nextPos, point, entity, 0.08f);
	if (contact != SceneStep::Moving)
		return contact;
	p.pos = nextPos;
	p.distTravelled = last ? p.maxRange : p.distTravelled + length;
	return last ? SceneStep::Finished : SceneStep::Moving;
}

void PublishHudFrame(CAutomobile *car, const CVehicleWeaponSpec &spec, float dt)
{
	if (!s_tuning.showCrosshair || !FrontEndMenuManager.m_PrefsShowHud)
		return;
	const uint32 frame = CTimer::GetFrameCounter();
	const int32 ref = CPools::GetVehicleRef(car);
	if (s_hud.frame == frame && s_hud.vehRef == ref)
		return;
	s_hud = VehicleHudFrame{};
	s_hud.frame = frame;
	s_hud.vehRef = ref;
	if (const VehicleFireSlot *slot = FindFireSlot(ref)) {
		const uint32 now = CTimer::GetTimeInMilliseconds();
		s_hud.ready = slot->IsReady(now, spec.fireIntervalMs);
		if (!s_hud.ready)
			s_hud.progress = (float)(now - slot->lastFireMs) / (float)spec.fireIntervalMs;
	}
	// Trace the nominal (zero-spread) centerline trajectory without touching the random stream.
	if (!std::isfinite(dt) || dt <= 0.0f)
		return;
	CVector pivot, start, dir;
	ComputeTurretMuzzleWorld(car, spec, pivot, start, dir);
	CColPoint point;
	CEntity *entity = nil;
	if (ReadShellContact(car, pivot, start, point, entity, 0.15f) != SceneStep::Moving) {
		s_hud.worldPos = point.point;
		s_hud.valid = true;
		return;
	}
	VehProjectile view;
	InitMotion(view, car, spec, start, dir);
	const float previewDt = Max(dt, (kLifetimeMs + 1) * 0.001f / kMaxPreviewSteps);
	for (int32 i = 1; i <= kMaxPreviewSteps; ++i) {
		const uint32 ageMs = (uint32)(i * previewDt * 1000.0f);
		const SceneStep state = StepScene(view, car, previewDt, ageMs, point, entity);
		if (state == SceneStep::Moving)
			continue;
		if (state == SceneStep::Finished && view.distTravelled == 0.0f)
			return;
		s_hud.worldPos = state == SceneStep::Finished ? view.pos : point.point;
		s_hud.valid = true;
		return;
	}
}

bool SpawnProjectile(CAutomobile *car, const CVehicleWeaponSpec &spec,
                     const CVector &muzzlePos, const CVector &muzzleDir)
{
	VehProjectile *slot = nil;
	for (VehProjectile &p : s_live.projectiles) {
		if (!p.active) {
			slot = &p;
			break;
		}
	}
	if (!slot) {
		slot = &s_live.projectiles[0];
		for (VehProjectile &p : s_live.projectiles)
			if (p.spawnMs < slot->spawnMs)
				slot = &p;
	}

	CVector fireDir = muzzleDir;
	if (spec.spreadDeg > 0.01f) {
		const float rad = DEGTORAD(spec.spreadDeg);
		CVector r = CrossProduct(fireDir, CVector(0.0f, 0.0f, 1.0f));
		if (r.MagnitudeSqr() < 0.001f) r = CVector(1.0f, 0.0f, 0.0f);
		r.Normalise();
		CVector u = CrossProduct(r, fireDir);
		u.Normalise();
		fireDir += r * CGeneral::GetRandomNumberInRange(-rad, rad) +
		           u * CGeneral::GetRandomNumberInRange(-rad, rad);
		fireDir.Normalise();
	}

	const uint32 now = CTimer::GetTimeInMilliseconds();
	slot->active = true;
	slot->kind = spec.kind;
	slot->ownerVehRef = CPools::GetVehicleRef(car);
	slot->ownerPedRef = (car->pDriver) ? CPools::GetPedRef(car->pDriver) : -1;
	InitMotion(*slot, car, spec, muzzlePos, fireDir);
	slot->directDamage = spec.directDamage;
	slot->splashRadius = spec.splashRadius;
	slot->spawnMs = now;
	slot->lastSmokeMs = now;
	return true;
}

void FireVehicleWeapon(CAutomobile *car, const CVehicleWeaponSpec &spec)
{
	CVector pivotW, muzzleW, dirW;
	ComputeTurretMuzzleWorld(car, spec, pivotW, muzzleW, dirW);

	// Prevent muzzle spawning inside a flush wall: trace from turret pivot to muzzle tip
	CColPoint muzzleCp;
	CEntity *muzzleHit = nil;
	const SceneStep contact = ReadShellContact(car, pivotW, muzzleW, muzzleCp, muzzleHit, 0.15f);
	if (contact != SceneStep::Moving) {
		VehProjectile instant;
		instant.kind = spec.kind;
		instant.ownerVehRef = CPools::GetVehicleRef(car);
		instant.ownerPedRef = (car->pDriver) ? CPools::GetPedRef(car->pDriver) : -1;
		instant.directDamage = spec.directDamage;
		instant.splashRadius = spec.splashRadius;
		DetonateProjectile(instant, muzzleCp.point, muzzleCp.normal, muzzleHit, contact == SceneStep::Water);
	} else {
		SpawnProjectile(car, spec, muzzleW, dirW);
	}

	SpawnMuzzleBlast(car, spec, muzzleW, dirW);
	ApplyCannonRecoil(car, spec, dirW);

	float audioTag = 1.0f;
	if (spec.kind == VEHWEP_TURRET_MG) audioTag = 2.0f;
	else if (spec.kind == VEHWEP_AUTOCANNON) audioTag = 3.0f;
	DMAudio.PlayOneShot(car->m_audioEntityId, SOUND_WEAPON_SHOT_FIRED, audioTag);
}

// ============================================================================
// 5. Minimalist HUD Drawing Primitives
// ============================================================================
void DrawShadowedRect(float l, float t, float r, float b, const CRGBA &col, const CRGBA &shCol, float sh)
{
	CSprite2d::DrawRect(CRect(l + sh, t + sh, r + sh, b + sh), shCol);
	CSprite2d::DrawRect(CRect(l, t, r, b), col);
}

void DrawMinimalistCenterCross(float cx, float cy, const CRGBA &col, const CRGBA &shCol)
{
	const float gapX = SCREEN_SCALE_X(5.5f);
	const float gapY = SCREEN_SCALE_Y(5.5f);
	const float armX = SCREEN_SCALE_X(6.5f);
	const float armY = SCREEN_SCALE_Y(6.5f);
	const float t = Max(1.0f, SCREEN_SCALE_Y(0.85f));
	const float dot = Max(1.2f, SCREEN_SCALE_Y(1.1f));
	const float sh = Max(1.0f, SCREEN_SCALE_Y(0.8f));

	DrawShadowedRect(cx - gapX - armX, cy - t, cx - gapX, cy + t, col, shCol, sh);
	DrawShadowedRect(cx + gapX, cy - t, cx + gapX + armX, cy + t, col, shCol, sh);
	DrawShadowedRect(cx - t, cy - gapY - armY, cx + t, cy - gapY, col, shCol, sh);
	DrawShadowedRect(cx - t, cy + gapY, cx + t, cy + gapY + armY, col, shCol, sh);
	DrawShadowedRect(cx - dot, cy - dot, cx + dot, cy + dot, col, shCol, sh);
}

void DrawMinimalistBarrelReticle(float bx, float by, bool aligned, const VehicleHudFrame &hud, uint8 baseAlpha)
{
	const float rx = SCREEN_SCALE_X(9.5f);
	const float ry = SCREEN_SCALE_Y(9.5f);
	const float cornerX = SCREEN_SCALE_X(3.8f);
	const float cornerY = SCREEN_SCALE_Y(3.8f);
	const float t = Max(1.0f, SCREEN_SCALE_Y(1.0f));
	const float sh = Max(1.0f, SCREEN_SCALE_Y(0.8f));

	const bool ready = hud.ready;
	uint8 alpha = baseAlpha;
	if (!ready)
		alpha = (uint8)(baseAlpha * 0.58f);
	else if (!aligned)
		alpha = (uint8)(baseAlpha * 0.72f);

	const CRGBA col = (ready && aligned)
		? CRGBA(255, 242, 200, alpha) // Crisp warm-white lock-on-target glow
		: CRGBA(225, 232, 240, alpha);
	const CRGBA shCol(0, 0, 0, (uint8)(alpha * 0.65f));

	// Brackets mark a preview, not a confirmed hit.
	DrawShadowedRect(bx - rx, by - ry, bx - rx + cornerX, by - ry + t, col, shCol, sh);
	DrawShadowedRect(bx - rx, by - ry, bx - rx + t, by - ry + cornerY, col, shCol, sh);

	DrawShadowedRect(bx + rx - cornerX, by - ry, bx + rx, by - ry + t, col, shCol, sh);
	DrawShadowedRect(bx + rx - t, by - ry, bx + rx, by - ry + cornerY, col, shCol, sh);

	DrawShadowedRect(bx - rx, by + ry - t, bx - rx + cornerX, by + ry, col, shCol, sh);
	DrawShadowedRect(bx - rx, by + ry - cornerY, bx - rx + t, by + ry, col, shCol, sh);

	DrawShadowedRect(bx + rx - cornerX, by + ry - t, bx + rx, by + ry, col, shCol, sh);
	DrawShadowedRect(bx + rx - t, by + ry - cornerY, bx + rx, by + ry, col, shCol, sh);

	// Center micro-dot
	const float dot = Max(1.2f, SCREEN_SCALE_Y(1.15f));
	DrawShadowedRect(bx - dot, by - dot, bx + dot, by + dot, col, shCol, sh);

	// Ultra-thin reload bar beneath reticle while cycling
	if (!ready) {
		const float barW = SCREEN_SCALE_X(22.0f);
		const float barH = Max(1.5f, SCREEN_SCALE_Y(2.0f));
		const float barL = bx - barW * 0.5f;
		const float barT = by + ry + SCREEN_SCALE_Y(5.0f);
		CSprite2d::DrawRect(CRect(barL - sh, barT - sh, barL + barW + sh, barT + barH + sh), CRGBA(0, 0, 0, 120));
		CSprite2d::DrawRect(CRect(barL, barT, barL + barW * hud.progress, barT + barH),
			CRGBA(255, 215, 130, 215));
	}
}

void ResetAllRuntimeState(void)
{
	s_live = VehicleRuntime{};
	s_hud = VehicleHudFrame{};
#ifdef GTA_REPLAY
	s_replayBackup = VehicleRuntime{};
	s_hasReplayBackup = false;
#endif
}

} // namespace

// ============================================================================
// 6. Public CVehicleWeaponMgr Interface
// ============================================================================
CVehicleWeaponSpec
CVehicleWeaponMgr::BuiltinSpec(void)
{
	return MakeBuiltinRhinoSpec();
}

bool
CVehicleWeaponMgr::ValidFields(const CVehicleWeaponSpec &spec)
{
	const char *reason = SpecError(spec);
	if (reason) Error("Ground: invalid companion: %s\n", reason);
	return reason == nil;
}

bool
CVehicleWeaponMgr::ReplaceSpecs(const CVehicleWeaponSpec *rows, int32 n)
{
	if (!rows || n < 1 || n > MAX_VEHICLE_WEAPON_SPECS || rows[0].modelId != MI_RHINO ||
	    rows[0].kind != MakeBuiltinRhinoSpec().kind || rows[0].turretCarNode != CAR_WINDSCREEN) {
		Error("Ground: bad companion count or missing built-in entry\n");
		return false;
	}
	static int16 nextIndex[MODELINFOSIZE];
	for (auto &slot : nextIndex) slot = -1;
	for (int32 i = 0; i < n; ++i) {
		const int32 id = rows[i].modelId;
		if ((i && (!VehicleConfig::Candidate(id) || !VehicleConfig::IsRoad(id))) || !CModelInfo::GetModelInfo(id) || !CModelInfo::IsCarModel(id) ||
		    !mod_HandlingManager.IsGroundHandling(((CVehicleModelInfo *)CModelInfo::GetModelInfo(id))->m_handlingId) ||
		    nextIndex[id] != -1 || !ValidFields(rows[i])) {
			Error("Ground: rejected companion row %d (model %d)\n", i, id);
			return false;
		}
		nextIndex[id] = (int16)i;
	}
	for (int32 i = 0; i < n; ++i) s_aWeaponSpecs[i] = rows[i];
	memcpy(s_aWeaponSpecIdxByModel, nextIndex, sizeof(nextIndex));
	s_nWeaponSpecCount = n;
	s_bWeaponRegistrySeeded = true;
	s_registryEnabled = true;
	return true;
}

void
CVehicleWeaponMgr::Init(void)
{
	ResetAllRuntimeState();
	EnsureBuiltinSeeded();
	s_registryEnabled = CModelInfo::GetModelInfo(MI_RHINO) && CModelInfo::IsCarModel(MI_RHINO);
	if (!s_registryEnabled) Error("Ground: built-in model unavailable\n");
}

void
CVehicleWeaponMgr::Shutdown(void)
{
	ResetAllRuntimeState();
	s_registryEnabled = false;
}

const CVehicleWeaponSpec *
CVehicleWeaponMgr::GetSpec(const CVehicle *v)
{
	if (!s_registryEnabled || !v || v->m_vehType != VEHICLE_TYPE_CAR) return nil;
	const int32 id = v->GetModelIndex();
	if (id < 0 || id >= MODELINFOSIZE) return nil;
	const int16 i = s_aWeaponSpecIdxByModel[id];
	return i >= 0 && i < s_nWeaponSpecCount ? &s_aWeaponSpecs[i] : nil;
}

const char *
CVehicleWeaponMgr::GetFireShotWav(const CVehicle *v)
{
	const CVehicleWeaponSpec *spec = GetSpec(v);
	return spec && spec->fireShotWav[0] ? spec->fireShotWav : nil;
}

const char *
CVehicleWeaponMgr::GetServoLoopWav(const CVehicle *v)
{
	const CVehicleWeaponSpec *spec = GetSpec(v);
	return spec && spec->servoLoopWav[0] ? spec->servoLoopWav : nil;
}

bool
CVehicleWeaponMgr::UsesMouseView(const CEntity *pEnt)
{
#if defined(FREE_CAM) && defined(GTA_PC_CONTROLS)
	if (!pEnt || pEnt->GetType() != ENTITY_TYPE_VEHICLE ||
	    !CCamera::m_bUseMouse3rdPerson || !CVehicle::m_bDisableMouseSteering)
		return false;
#ifdef DETECT_PAD_INPUT_SWITCH
	if (CPad::IsAffectedByController)
		return false;
#endif
	const CVehicle *veh = static_cast<const CVehicle *>(pEnt);
	const CVehicleWeaponSpec *spec = GetSpec(veh);
	if (!spec || !spec->useMouseFreeCam || !IsFollowTarget(veh) || !CanReadVehicleInput(veh))
		return false;
	CPad *pad = CPad::GetPad(0);
	return TheCamera.Cams[TheCamera.ActiveCam].DirectionWasLooking == LOOKING_FORWARD &&
	       !pad->GetLookBehindForCar() && !pad->GetLookBehindForPed() &&
	       !pad->GetLookLeft() && !pad->GetLookRight();
#else
	(void)pEnt;
	return false;
#endif
}

bool
CVehicleWeaponMgr::UpdateCameraAim(CVehicle *pVeh, const CVector &camSource, const CVector &camFront)
{
	const CVehicleWeaponSpec *spec = GetSpec(pVeh);
	if (!spec || !UsesMouseView(pVeh))
		return false;

	CAutomobile *car = static_cast<CAutomobile *>(pVeh);
	const float dt = CTimer::GetTimeStepInSeconds();
	if (!std::isfinite(dt) || dt <= 0.0f)
		return true;

	// 1) Camera input
	CVector camDir = camFront;
	if (camDir.MagnitudeSqr() < 0.0001f)
		return true;
	camDir.Normalise();

	const float aimTraceRange = Min(spec->maxRange, 250.0f);
	CVector aimPoint = camSource + camDir * aimTraceRange;
	CColPoint aimCp;
	CEntity *aimEnt = nil;
	if (ReadSceneLine(car, camSource + camDir * 2.0f, aimPoint, aimCp, aimEnt)) {
		if ((aimCp.point - camSource).MagnitudeSqr() > sq(6.0f))
			aimPoint = aimCp.point;
	}

	// 2) Convert pivot -> aimPoint into vehicle local space
	const CVector pivotWorld = car->GetMatrix() * spec->turretPivotLocal;
	CVector toAimWorld = aimPoint - pivotWorld;
	if (toAimWorld.MagnitudeSqr() < 1.0f)
		toAimWorld = camDir * 50.0f;
	CVector localDir = Multiply3x3(toAimWorld, car->GetMatrix());
	localDir.Normalise();

	float desiredYaw = localDir.Heading();
	if (!spec->full360Yaw)
		desiredYaw = Clamp(desiredYaw, DEGTORAD(spec->minYawDeg), DEGTORAD(spec->maxYawDeg));

	float desiredPitch = Atan2(localDir.z, localDir.Magnitude2D());
	desiredPitch = Clamp(desiredPitch, DEGTORAD(spec->minPitchDeg), DEGTORAD(spec->maxPitchDeg));

	// 3) Rate-limited heavy mechanical horizontal traverse
	float curYaw = CGeneral::LimitRadianAngle(car->m_fCarGunLR);
	float yawDelta = CGeneral::LimitRadianAngle(desiredYaw - curYaw);
	const float maxYawStep = DEGTORAD(spec->yawRateDegS) * dt;
	const float appliedYawStep = Clamp(yawDelta, -maxYawStep, maxYawStep);
	curYaw = CGeneral::LimitRadianAngle(curYaw + appliedYawStep);
	if (!spec->full360Yaw)
		curYaw = Clamp(curYaw, DEGTORAD(spec->minYawDeg), DEGTORAD(spec->maxYawDeg));

	if (spec->playTurretServoAudio && Abs(appliedYawStep) > 0.0005f)
		DMAudio.PlayOneShot(car->m_audioEntityId, SOUND_CAR_TANK_TURRET_ROTATE, Abs(appliedYawStep));
	car->m_fCarGunLR = curYaw;

	// 4) Rate-limited vertical elevation / depression
	float curPitch = Clamp(car->m_fCarGunUD, DEGTORAD(spec->minPitchDeg), DEGTORAD(spec->maxPitchDeg));
	const float pitchDelta = desiredPitch - curPitch;
	const float maxPitchStep = DEGTORAD(spec->pitchRateDegS) * dt;
	curPitch += Clamp(pitchDelta, -maxPitchStep, maxPitchStep);
	car->m_fCarGunUD = Clamp(curPitch, DEGTORAD(spec->minPitchDeg), DEGTORAD(spec->maxPitchDeg));

	if (spec->kind != VEHWEP_SAM)
		PublishHudFrame(car, *spec, dt);
	return true;
}

bool
CVehicleWeaponMgr::ProcessVehicleControl(CAutomobile *pCar)
{
	const CVehicleWeaponSpec *spec = GetSpec(pCar);
	if (!spec)
		return false;

	if (!CanReadVehicleInput(pCar))
		return true;

	CPad *pad = CPad::GetPad(0);
	const bool mouseView = UsesMouseView(pCar);
	bool yawDrivenByCam = mouseView;
#ifdef FREE_CAM
	const bool legacyTurret = pCar->GetModelIndex() == MI_RHINO || pCar->GetModelIndex() == MI_FIRETRUCK;
	yawDrivenByCam = yawDrivenByCam || (legacyTurret && CCamera::bFreeCam && IsFollowTarget(pCar));
#endif
	const bool pitchDrivenByCam = mouseView;
	VehicleFireSlot *slot = FindOrAllocFireSlot(pCar);
	if (!yawDrivenByCam || !pitchDrivenByCam) {
		const float dt = CTimer::GetTimeStepInSeconds();
		if (!yawDrivenByCam) {
			const float lrInput = -pad->GetCarGunLeftRight() / 128.0f;
			if (Abs(lrInput) > 0.05f) {
				const float step = lrInput * DEGTORAD(spec->yawRateDegS) * dt;
				pCar->m_fCarGunLR = CGeneral::LimitRadianAngle(pCar->m_fCarGunLR + step);
				if (!spec->full360Yaw)
					pCar->m_fCarGunLR = Clamp(pCar->m_fCarGunLR, DEGTORAD(spec->minYawDeg), DEGTORAD(spec->maxYawDeg));
				if (spec->playTurretServoAudio)
					DMAudio.PlayOneShot(pCar->m_audioEntityId, SOUND_CAR_TANK_TURRET_ROTATE, Abs(step));
			}
		}
		if (!pitchDrivenByCam) {
			const float udInput = -pad->GetCarGunUpDown() / 128.0f;
			if (Abs(udInput) > 0.05f) {
				pCar->m_fCarGunUD = Clamp(pCar->m_fCarGunUD + udInput * DEGTORAD(spec->pitchRateDegS) * dt,
					DEGTORAD(spec->minPitchDeg), DEGTORAD(spec->maxPitchDeg));
			}
		}
	}

	if (spec->kind == VEHWEP_SAM) {
		const bool switchTarget =
			pad->GetTabJustDown()
#ifdef DETECT_PAD_INPUT_SWITCH
			|| (CPad::IsAffectedByController && pad->GetRightShockJustDown())
#else
			|| pad->GetRightShockJustDown()
#endif
			;
		UpdateSamSeeker(pCar, *spec, switchTarget);
	}

	bool wantFire = spec->automaticFire ? pad->GetCarGunFired() : pad->CarGunJustDown();
#ifdef GTA_PC_CONTROLS
	if (mouseView && !wantFire)
		wantFire = spec->automaticFire ? pad->GetLeftMouse() : pad->GetLeftMouseJustDown();
#endif

	const uint32 now = CTimer::GetTimeInMilliseconds();
	const bool autoCannon = spec->kind == VEHWEP_AUTOCANNON && spec->automaticFire;
	const uint32 frame = CTimer::GetFrameCounter();
	const bool continuous = slot->triggerHeld && frame - slot->lastTriggerFrame == 1u;
	slot->triggerHeld = autoCannon && wantFire;
	slot->lastTriggerFrame = frame;
	if (wantFire && slot->IsReady(now, spec->fireIntervalMs)) {
		if (spec->kind == VEHWEP_SAM) {
			if (FireSamMissile(pCar, *spec)) {
				slot->lastFireMs = now;
				slot->hasFireTime = true;
			}
		} else {
			// Carry only continuous fire's sub-interval remainder, never bank a burst.
			const uint32 late = now - slot->lastFireMs - spec->fireIntervalMs;
			slot->lastFireMs = continuous && slot->hasFireTime && late < spec->fireIntervalMs
				? now - late : now;
			slot->hasFireTime = true;
			if (pCar->GetModelIndex() == MI_RHINO)
				CWorld::Players[CWorld::PlayerInFocus].m_nTimeTankShotGun = now;
			FireVehicleWeapon(pCar, *spec);
		}
	}
	return true;
}

bool
CVehicleWeaponMgr::PreRenderVehicleTurret(CAutomobile *pCar)
{
	const CVehicleWeaponSpec *spec = GetSpec(pCar);
	if (!spec)
		return false;

	if (spec->turretCarNode >= 0 && spec->turretCarNode < NUM_CAR_NODES && pCar->m_aCarNodes[spec->turretCarNode]) {
		CMatrix m;
		m.Attach(RwFrameGetMatrix(pCar->m_aCarNodes[spec->turretCarNode]));
		const CVector pos = m.GetPosition();
		const float yaw = spec->invertTurretNodeYaw ? -pCar->m_fCarGunLR : pCar->m_fCarGunLR;
		m.SetRotateZ(yaw);
		m.Translate(pos);
		m.UpdateRW();
	}

	// If a custom SA tank/IFV model provides an independent barrel sub-frame, elevate it automatically
	if (RwFrame *barrelFrame = FindBarrelFrame(pCar, *spec)) {
		CMatrix bm;
		bm.Attach(RwFrameGetMatrix(barrelFrame));
		const CVector bPos = bm.GetPosition();
		bm.SetRotateX(pCar->m_fCarGunUD);
		bm.Translate(bPos);
		bm.UpdateRW();
	}
	return true;
}

void
CVehicleWeaponMgr::Update(void)
{
	if (CReplay::IsPlayingBack())
		return;

	s_hud = VehicleHudFrame{};
	const uint32 now = CTimer::GetTimeInMilliseconds();
	const float dtSec = CTimer::GetTimeStepInSeconds();
	if (s_live.sam.ownerVehRef >= 0) {
		CVehicle *samVeh = ResolveVehicle(s_live.sam.ownerVehRef);
		const CVehicleWeaponSpec *samSpec = GetSpec(samVeh);
		if (!samVeh || !samSpec || samSpec->kind != VEHWEP_SAM) {
			s_live.sam = SamState{};
		} else {
			if (s_live.sam.reloading && now - s_live.sam.reloadStartMs >= kSamRackReloadMs) {
				s_live.sam.reloading = false;
				s_live.sam.readyMissiles = kSamRackSize;
				s_live.sam.nextTubeIdx = 0;
			}
			if (samVeh != FindPlayerVehicle() || samVeh->GetStatus() != STATUS_PLAYER) {
				ResetSamLockTarget(s_live.sam);
				s_live.sam.nextRef = -1;
				s_live.sam.visitedCount = 0;
			}
		}
	}
	if (!std::isfinite(dtSec) || dtSec <= 0.0f)
		return;

	for (VehProjectile &p : s_live.projectiles) {
		if (!p.active)
			continue;
		CColPoint cp;
		CEntity *hitEnt = nil;
		const SceneStep state = StepScene(p, ResolveVehicle(p.ownerVehRef), dtSec, now - p.spawnMs, cp, hitEnt);
		if (state != SceneStep::Moving) {
			if (state != SceneStep::Finished)
				DetonateProjectile(p, cp.point, cp.normal, hitEnt, state == SceneStep::Water);
			p.active = false;
			continue;
		}
		if (p.kind == VEHWEP_TANK_CANNON && now - p.lastSmokeMs >= 28u) {
			p.lastSmokeMs = now;
			const RwRGBA trailCol = { 215, 210, 202, 85 };
			CParticle::AddParticle(PARTICLE_GUNSMOKE2, p.pos, CVector(0.0f, 0.0f, 0.015f),
				nil, 0.24f, trailCol, 0, CGeneral::GetRandomNumberInRange(0, 359), 0, 320);
		} else if (p.kind == VEHWEP_AUTOCANNON && now - p.lastSmokeMs >= 45u) {
			p.lastSmokeMs = now;
			const RwRGBA trailCol = { 188, 186, 180, 52 };
			CParticle::AddParticle(PARTICLE_GUNSMOKE2, p.pos, CVector(0.0f, 0.0f, 0.01f),
				nil, 0.14f, trailCol, 0, CGeneral::GetRandomNumberInRange(0, 359), 0, 210);
		}
	}

	for (MuzzleBlastFx &fx : s_live.flashes) {
		if (!fx.active)
			continue;
		const uint32 elapsed = now - fx.startMs;
		CVehicle *v = ResolveVehicle(fx.vehRef);
		const CVehicleWeaponSpec *spec = GetSpec(v);
		if (!spec || spec->kind != fx.kind || elapsed > Max(fx.flashDurationMs, fx.ventEndMs)) {
			fx.active = false;
			continue;
		}

		if (fx.ventEndMs > 0 && elapsed >= fx.nextVentAgeMs && elapsed <= fx.ventEndMs) {
			CAutomobile *car = static_cast<CAutomobile *>(v);
			CVector pivotW;
			ComputeTurretMuzzleWorld(car, *spec, pivotW, fx.worldPos, fx.worldDir);
			fx.nextVentAgeMs = elapsed + 95u;
			const float lifeFade = 1.0f - (float)(elapsed - 120u) / (float)Max(1u, fx.ventEndMs - 120u);
			const RwRGBA ventCol = { 175, 178, 182, (uint8)(95.0f * lifeFade) };
			const CVector drift = car->m_vecMoveSpeed * 0.5f +
			                      fx.worldDir * 0.03f + CVector(0.0f, 0.0f, 0.045f);
			CParticle::AddParticle(PARTICLE_ENGINE_SMOKE2, fx.worldPos, drift, nil,
				0.32f + 0.35f * (1.0f - lifeFade), ventCol, 0,
				CGeneral::GetRandomNumberInRange(0, 359), 0, 520);
		}
	}
	for (ImpactLightFx &l : s_live.lights)
		if (l.active && now - l.startMs >= l.durationMs)
			l.active = false;
	for (AutocannonImpactFx &fx : s_live.autoImpacts) {
		if (!fx.active)
			continue;
		const uint32 elapsed = now - fx.startMs;
		if (elapsed >= Max(fx.flashMs, fx.smokeEndMs)) {
			fx.active = false;
			continue;
		}
		if (!fx.hitWater && now >= fx.nextSmokeMs && elapsed < fx.smokeEndMs) {
			fx.nextSmokeMs = now + 115u;
			const float progress = (float)elapsed / (float)Max(1u, fx.smokeEndMs);
			const uint8 alpha = (uint8)((1.0f - progress * 0.55f) * (fx.hitMetal ? 115.0f : 145.0f));
			const RwRGBA plumeCol = fx.hitMetal
				? RwRGBA{ 56, 56, 58, alpha }
				: RwRGBA{ 96, 92, 86, alpha };
			const CVector jitter(
				CGeneral::GetRandomNumberInRange(-0.22f, 0.22f),
				CGeneral::GetRandomNumberInRange(-0.22f, 0.22f),
				0.06f + 0.08f * progress);
			const CVector vel = fx.normal * 0.03f + CVector(
				CGeneral::GetRandomNumberInRange(-0.02f, 0.02f),
				CGeneral::GetRandomNumberInRange(-0.02f, 0.02f),
				CGeneral::GetRandomNumberInRange(0.035f, 0.075f));
			CParticle::AddParticle((progress < 0.45f) ? PARTICLE_GUNSMOKE2 : PARTICLE_ENGINE_SMOKE2,
				fx.pos + jitter + fx.normal * (0.28f + 0.65f * progress), vel, nil,
				CGeneral::GetRandomNumberInRange(0.65f, 1.15f) + 0.55f * progress,
				plumeCol, CGeneral::GetRandomNumberInRange(-2, 2),
				CGeneral::GetRandomNumberInRange(0, 359), 0,
				CGeneral::GetRandomNumberInRange(780, 1280));
		}
	}
}

void
CVehicleWeaponMgr::SubmitLights(void)
{
	if (CReplay::IsPlayingBack() || CTimer::GetIsPaused())
		return;

	const uint32 now = CTimer::GetTimeInMilliseconds();
	const CVector zero(0.0f, 0.0f, 0.0f);
	for (int32 i = 0; i < kMaxMuzzleFlashes; ++i) {
		const MuzzleBlastFx &fx = s_live.flashes[i];
		if (!fx.active)
			continue;
		const uint32 elapsed = now - fx.startMs;
		if (elapsed >= fx.flashDurationMs)
			continue;
		CVehicle *veh = ResolveVehicle(fx.vehRef);
		const CVehicleWeaponSpec *spec = GetSpec(veh);
		if (!spec || spec->kind != fx.kind)
			continue;
		CVector pivot, pos, dir;
		ComputeTurretMuzzleWorld(static_cast<CAutomobile *>(veh), *spec, pivot, pos, dir);
		const float fade = 1.0f - (float)elapsed / (float)fx.flashDurationMs;
		const float core = fade * fade;
		const bool heavy = fx.kind == VEHWEP_TANK_CANNON;
		const float radius = (heavy ? 26.0f : 10.0f) * (0.45f + 0.55f * fade);
		CPointLights::AddLight(CPointLights::LIGHT_POINT, pos + dir * 0.8f, zero, radius,
			core, 0.68f * core, 0.28f * core, CPointLights::FOG_NONE, false);
		const CVector center = pos + dir * 0.35f;
		const float sz = (heavy ? 3.2f : 1.1f) * (0.55f + 0.45f * fade);
		const uint32 id = 0x7A4000u + (uint32)i * 2u;
		CCoronas::RegisterCorona(id, 255, 245, 212, (uint8)(255.0f * core),
			center, sz * 0.45f, 260.0f, CCoronas::TYPE_STAR, CCoronas::FLARE_NONE,
			CCoronas::REFLECTION_OFF, CCoronas::LOSCHECK_OFF, CCoronas::STREAK_OFF, 0.0f);
		CCoronas::RegisterCorona(id + 1u, 255, 155, 68, (uint8)(190.0f * fade),
			center, sz, 260.0f, CCoronas::TYPE_NORMAL, CCoronas::FLARE_NONE,
			CCoronas::REFLECTION_OFF, CCoronas::LOSCHECK_OFF, CCoronas::STREAK_OFF, 0.0f);
	}
	for (const ImpactLightFx &l : s_live.lights) {
		const uint32 elapsed = now - l.startMs;
		if (!l.active || elapsed >= l.durationMs)
			continue;
		const float fade = 1.0f - (float)elapsed / (float)l.durationMs;
		const float p = fade * fade;
		CPointLights::AddLight(CPointLights::LIGHT_POINT, l.pos, zero,
			l.maxRadius * (0.4f + 0.6f * fade), p, 0.56f * p, 0.18f * p, CPointLights::FOG_NONE, false);
	}
	for (int32 i = 0; i < kMaxAutoImpacts; ++i) {
		const AutocannonImpactFx &fx = s_live.autoImpacts[i];
		if (!fx.active)
			continue;
		const uint32 elapsed = now - fx.startMs;
		if (elapsed >= fx.flashMs)
			continue;
		const float fade = 1.0f - (float)elapsed / (float)fx.flashMs;
		const float p = fade * fade;
		// Crisp dynamic flash light
		CPointLights::AddLight(CPointLights::LIGHT_POINT, fx.pos + fx.normal * 0.35f, zero,
			fx.lightRadius * (0.45f + 0.55f * fade),
			fx.hitWater ? 0.65f * p : p,
			fx.hitWater ? 0.45f * p : 0.60f * p,
			fx.hitWater ? 0.22f * p : 0.20f * p,
			CPointLights::FOG_NONE, false);
		// Dual-layer corona: sharp white-amber star core (~55ms) + tight orange outer halo (~flashMs)
		const uint32 id = 0x7A4400u + (uint32)i * 2u;
		if (elapsed < 60u) {
			const float coreFade = 1.0f - (float)elapsed / 60.0f;
			const float coreP = coreFade * coreFade;
			CCoronas::RegisterCorona(id, 255, 246, 220, (uint8)(255.0f * coreP),
				fx.pos, fx.coreSize * (0.45f + 0.55f * coreFade), 260.0f,
				CCoronas::TYPE_STAR, CCoronas::FLARE_NONE,
				CCoronas::REFLECTION_OFF, CCoronas::LOSCHECK_OFF, CCoronas::STREAK_OFF, 0.0f);
		}
		CCoronas::RegisterCorona(id + 1u, 255, 160, 66, (uint8)((fx.hitWater ? 135.0f : 195.0f) * p),
			fx.pos, fx.coreSize * (0.75f + 0.70f * (1.0f - fade)), 260.0f,
			CCoronas::TYPE_NORMAL, CCoronas::FLARE_NONE,
			CCoronas::REFLECTION_OFF, CCoronas::LOSCHECK_OFF, CCoronas::STREAK_OFF, 0.0f);
	}
	for (int32 i = 0; i < kMaxProjectiles; ++i) {
		const VehProjectile &p = s_live.projectiles[i];
		if (!p.active)
			continue;
		const bool heavy = p.kind == VEHWEP_TANK_CANNON;
		const float d = (TheCamera.GetPosition() - p.pos).Magnitude();
		const float sz = (heavy ? 1.45f : 0.75f) * Clamp(1.0f + d * 0.004f, 1.0f, 2.2f);
		CCoronas::RegisterCorona(0x7A4200u + (uint32)i, 255, 225, 145, 255,
			p.pos, sz, 280.0f, CCoronas::TYPE_STAR, CCoronas::FLARE_NONE,
			CCoronas::REFLECTION_OFF, CCoronas::LOSCHECK_OFF, CCoronas::STREAK_OFF, 0.0f);
		if (heavy)
			CPointLights::AddLight(CPointLights::LIGHT_POINT, p.pos, zero,
				14.0f, 0.85f, 0.48f, 0.14f, CPointLights::FOG_NONE, false);
	}
}

void
CVehicleWeaponMgr::Render(void)
{
	if (CReplay::IsPlayingBack())
		return;
	bool anyProj = false;
	for (const VehProjectile &p : s_live.projectiles) {
		if (p.active) {
			anyProj = true;
			break;
		}
	}
	if (!anyProj)
		return;

	void *prevZWrite = nil, *prevZTest = nil, *prevVtxAlpha = nil;
	void *prevFogEnable = nil, *prevFogColor = nil;
	void *prevSrcBlend = nil, *prevDestBlend = nil;
	void *prevTexRaster = nil, *prevCullMode = nil;
	RwRenderStateGet(rwRENDERSTATEZWRITEENABLE, &prevZWrite);
	RwRenderStateGet(rwRENDERSTATEZTESTENABLE, &prevZTest);
	RwRenderStateGet(rwRENDERSTATEVERTEXALPHAENABLE, &prevVtxAlpha);
	RwRenderStateGet(rwRENDERSTATEFOGENABLE, &prevFogEnable);
	RwRenderStateGet(rwRENDERSTATEFOGCOLOR, &prevFogColor);
	RwRenderStateGet(rwRENDERSTATESRCBLEND, &prevSrcBlend);
	RwRenderStateGet(rwRENDERSTATEDESTBLEND, &prevDestBlend);
	RwRenderStateGet(rwRENDERSTATETEXTURERASTER, &prevTexRaster);
	RwRenderStateGet(rwRENDERSTATECULLMODE, &prevCullMode);

	RwRenderStateSet(rwRENDERSTATEZWRITEENABLE, (void *)FALSE);
	RwRenderStateSet(rwRENDERSTATEZTESTENABLE, (void *)TRUE);
	RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, (void *)TRUE);
	RwRenderStateSet(rwRENDERSTATEFOGENABLE, (void *)TRUE);
	RwRenderStateSet(rwRENDERSTATEFOGCOLOR, (void *)(uintptr)RWRGBALONG(0, 0, 0, 255));
	RwRenderStateSet(rwRENDERSTATESRCBLEND, (void *)rwBLENDSRCALPHA);
	RwRenderStateSet(rwRENDERSTATEDESTBLEND, (void *)rwBLENDONE);
	RwRenderStateSet(rwRENDERSTATETEXTURERASTER, nil);
	RwRenderStateSet(rwRENDERSTATECULLMODE, (void *)rwCULLMODECULLNONE);

	RenderBuffer::ClearRenderBuffer();

	const CVector camPos = TheCamera.GetPosition();
	for (const VehProjectile &p : s_live.projectiles) {
		if (!p.active)
			continue;

		CVector dir = p.velMps;
		if (dir.MagnitudeSqr() < 0.01f)
			continue;
		dir.Normalise();

		const bool isCannon = (p.kind == VEHWEP_TANK_CANNON);
		const bool isAuto   = (p.kind == VEHWEP_AUTOCANNON);
		const float sheathLen = Min(isCannon ? 9.5f : (isAuto ? 7.0f : 5.5f), Max(1.2f, p.distTravelled));
		const float coreLen   = sheathLen * 0.62f;

		const CVector headPos   = p.pos;
		const CVector sheathEnd = p.pos - dir * sheathLen;
		const CVector coreEnd   = p.pos - dir * coreLen;

		const CVector toCam = camPos - headPos;
		const float camDist = toCam.Magnitude();
		const float distScale = Clamp(1.0f + camDist * 0.0055f, 1.0f, 2.8f);

		CVector axis1 = CrossProduct(dir, toCam);
		if (axis1.MagnitudeSqr() > 0.0001f)
			axis1.Normalise();
		else
			axis1 = (Abs(dir.z) < 0.9f) ? CrossProduct(dir, CVector(0.0f, 0.0f, 1.0f)) : CVector(1.0f, 0.0f, 0.0f);
		axis1.Normalise();
		CVector axis2 = CrossProduct(axis1, dir);
		axis2.Normalise();

		const float outerW = (isCannon ? 0.23f : (isAuto ? 0.14f : 0.08f)) * distScale;
		const float coreW  = (isCannon ? 0.078f : (isAuto ? 0.048f : 0.028f)) * distScale;

		// Outer fiery orange-amber sheath (2 crossed planes)
		EmitShellRibbon(headPos + dir * 0.35f, sheathEnd, axis1, outerW, 255, 175, 48, 195, 255, 80, 16, 85);
		EmitShellRibbon(headPos + dir * 0.35f, sheathEnd, axis2, outerW, 255, 175, 48, 195, 255, 80, 16, 85);
		// Inner white-hot glowing core
		EmitShellRibbon(headPos + dir * 0.20f, coreEnd,   axis1, coreW,  255, 252, 232, 255, 255, 210, 120, 150);
		EmitShellRibbon(headPos + dir * 0.20f, coreEnd,   axis2, coreW,  255, 252, 232, 255, 255, 210, 120, 150);
	}

	RenderBuffer::RenderStuffInBuffer();

	RwRenderStateSet(rwRENDERSTATECULLMODE, prevCullMode);
	RwRenderStateSet(rwRENDERSTATETEXTURERASTER, prevTexRaster);
	RwRenderStateSet(rwRENDERSTATEDESTBLEND, prevDestBlend);
	RwRenderStateSet(rwRENDERSTATESRCBLEND, prevSrcBlend);
	RwRenderStateSet(rwRENDERSTATEFOGCOLOR, prevFogColor);
	RwRenderStateSet(rwRENDERSTATEFOGENABLE, prevFogEnable);
	RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, prevVtxAlpha);
	RwRenderStateSet(rwRENDERSTATEZTESTENABLE, prevZTest);
	RwRenderStateSet(rwRENDERSTATEZWRITEENABLE, prevZWrite);
}

void
CVehicleWeaponMgr::DrawMinimalistHud(void)
{
	if (!s_tuning.showCrosshair || !FrontEndMenuManager.m_PrefsShowHud)
		return;
	CVehicle *veh = FindPlayerVehicle();
	const CVehicleWeaponSpec *spec = GetSpec(veh);
	const bool isSam = spec && spec->kind == VEHWEP_SAM;
	const bool mouseView = UsesMouseView(veh);
	if (!mouseView && !(isSam && CanReadVehicleInput(veh)))
		return;

	const uint8 baseAlpha = (uint8)Clamp(s_tuning.hudOpacity * 255.0f, 40.0f, 255.0f);
	// CSprite2d::DrawRect also changes the raster, shading and depth states.
	void *zTest = nil, *zWrite = nil, *alpha = nil, *src = nil, *dst = nil, *raster = nil, *shade = nil;
	RwRenderStateGet(rwRENDERSTATEZTESTENABLE, &zTest);
	RwRenderStateGet(rwRENDERSTATEZWRITEENABLE, &zWrite);
	RwRenderStateGet(rwRENDERSTATEVERTEXALPHAENABLE, &alpha);
	RwRenderStateGet(rwRENDERSTATESRCBLEND, &src);
	RwRenderStateGet(rwRENDERSTATEDESTBLEND, &dst);
	RwRenderStateGet(rwRENDERSTATETEXTURERASTER, &raster);
	RwRenderStateGet(rwRENDERSTATESHADEMODE, &shade);
	RwRenderStateSet(rwRENDERSTATESRCBLEND, (void *)rwBLENDSRCALPHA);
	RwRenderStateSet(rwRENDERSTATEDESTBLEND, (void *)rwBLENDINVSRCALPHA);

	const float cx = SCREEN_WIDTH * 0.5f;
	const float cy = SCREEN_HEIGHT * 0.5f;
	if (mouseView) {
		const CRGBA centerCol(255, 255, 255, (uint8)(baseAlpha * 0.78f));
		const CRGBA centerSh(0, 0, 0, (uint8)(baseAlpha * 0.55f));
		DrawMinimalistCenterCross(cx, cy, centerCol, centerSh);
	}

	if (isSam) {
#ifdef ACE_COMBAT_MISSILE_FCS
		CAutomobile *car = static_cast<CAutomobile *>(veh);
		const SamState &sam = s_live.sam;
		const uint32 now = CTimer::GetTimeInMilliseconds();
		const float t = Max(1.0f, SCREEN_SCALE_Y(1.0f));
		const float sh = Max(1.0f, SCREEN_SCALE_Y(0.8f));
		const CRGBA shCol(0, 0, 0, (uint8)(baseAlpha * 0.65f));
		const CRGBA samGreen(125, 245, 165, baseAlpha);
		wchar wBuf[48];
		auto printSamText = [&](float x, float y, const char *label, const CRGBA &col) {
			CFont::SetJustifyOff();
			CFont::SetBackgroundOff();
			CFont::SetBackGroundOnlyTextOff();
			CFont::SetSlant(0.0f);
			CFont::SetRightJustifyOff();
			CFont::SetCentreOn();
			CFont::SetCentreSize(SCREEN_WIDTH);
			CFont::SetFontStyle(FONT_STANDARD);
			CFont::SetPropOn();
			CFont::SetDropShadowPosition(1);
			CFont::SetDropColor(shCol);
			CFont::SetColor(col);
			CFont::SetScale(SCREEN_SCALE_X(0.32f), SCREEN_SCALE_Y(0.60f));
			AsciiToUnicode(label, wBuf);
			CFont::PrintString(Clamp(x, SCREEN_SCALE_X(28.0f), SCREEN_WIDTH - SCREEN_SCALE_X(28.0f)),
				Clamp(y, SCREEN_SCALE_Y(22.0f), SCREEN_HEIGHT - SCREEN_SCALE_Y(22.0f)), wBuf);
			CFont::SetCentreOff();
		};

		// Turret boresight brackets + 4-tube rack pips & reload status
		CVector podW, dirW;
		ComputeSamPodWorld(car, *spec, podW, dirW);
		RwV3d boreScr{};
		float bSx = 0.0f, bSy = 0.0f;
		const bool boreOk = CSprite::CalcScreenCoors(podW + dirW * 200.0f, &boreScr, &bSx, &bSy, true) && boreScr.z > 0.0f;
		const float br = SCREEN_SCALE_Y(18.0f);
		float pipCenterX = cx;
		float pipY = cy + SCREEN_SCALE_Y(34.0f);
		if (boreOk) {
			const float bx = Clamp(boreScr.x, SCREEN_SCALE_X(40.0f), SCREEN_WIDTH - SCREEN_SCALE_X(40.0f));
			const float by = Clamp(boreScr.y, SCREEN_SCALE_Y(40.0f), SCREEN_HEIGHT - SCREEN_SCALE_Y(40.0f));
			const float cr = SCREEN_SCALE_Y(5.0f);
			const CRGBA boreCol = (sam.lockState == FIGHTER_LOCK_LOCKED)
				? CFighterMissiles::GetFcsLockColour(FIGHTER_LOCK_LOCKED)
				: CRGBA(190, 235, 200, (uint8)(baseAlpha * 0.80f));
			DrawShadowedRect(bx - br, by - br, bx - br + cr, by - br + t, boreCol, shCol, sh);
			DrawShadowedRect(bx - br, by - br, bx - br + t, by - br + cr, boreCol, shCol, sh);
			DrawShadowedRect(bx + br - cr, by - br, bx + br, by - br + t, boreCol, shCol, sh);
			DrawShadowedRect(bx + br - t, by - br, bx + br, by - br + cr, boreCol, shCol, sh);
			DrawShadowedRect(bx - br, by + br - t, bx - br + cr, by + br, boreCol, shCol, sh);
			DrawShadowedRect(bx - br, by + br - cr, bx - br + t, by + br, boreCol, shCol, sh);
			DrawShadowedRect(bx + br - cr, by + br - t, bx + br, by + br, boreCol, shCol, sh);
			DrawShadowedRect(bx + br - t, by + br - cr, bx + br, by + br, boreCol, shCol, sh);
			pipCenterX = bx;
			pipY = by + br + SCREEN_SCALE_Y(6.0f);
		}

		// 4 ready-missile tube pips below boresight (or lower-center when turret faces behind camera)
		const float pipW = SCREEN_SCALE_X(6.0f), pipH = SCREEN_SCALE_Y(3.0f), pipGap = SCREEN_SCALE_X(3.0f);
		const float rowW = kSamRackSize * pipW + (kSamRackSize - 1) * pipGap;
		for (int32 i = 0; i < kSamRackSize; ++i) {
			const float px = pipCenterX - rowW * 0.5f + i * (pipW + pipGap);
			const bool filled = (!sam.reloading && i < sam.readyMissiles);
			const CRGBA pCol = filled ? samGreen : CRGBA(110, 120, 115, (uint8)(baseAlpha * 0.55f));
			DrawShadowedRect(px, pipY, px + pipW, pipY + pipH, pCol, shCol, sh);
		}
		if (sam.reloading) {
			const float prog = Clamp((float)(now - sam.reloadStartMs) / (float)kSamRackReloadMs, 0.0f, 1.0f);
			const float barY = pipY + pipH + SCREEN_SCALE_Y(3.0f);
			CSprite2d::DrawRect(CRect(pipCenterX - rowW * 0.5f - sh, barY - sh, pipCenterX + rowW * 0.5f + sh, barY + t * 2.0f + sh), shCol);
			CSprite2d::DrawRect(CRect(pipCenterX - rowW * 0.5f, barY, pipCenterX - rowW * 0.5f + rowW * prog, barY + t * 2.0f),
				CRGBA(255, 210, 110, 225));
			printSamText(pipCenterX, barY + SCREEN_SCALE_Y(4.0f), "RELOAD", CRGBA(255, 210, 110, 235));
		} else if (sam.lockState != FIGHTER_LOCK_LOCKED) {
			printSamText(pipCenterX, pipY + pipH + SCREEN_SCALE_Y(4.0f),
				sam.lockState == FIGHTER_LOCK_ACQUIRING ? "ACQ" : "NO LOCK",
				sam.lockState == FIGHTER_LOCK_ACQUIRING ? CRGBA(255, 220, 70, 235) : CRGBA(205, 215, 210, 200));
		}

		// Target lock box or off-screen directional arrow
		if (sam.ownerVehRef == CPools::GetVehicleRef(veh) && sam.lockState != FIGHTER_LOCK_NONE &&
		    CTimer::GetFrameCounter() - sam.lastUpdateFrame <= 4) {
			const eFighterLockState lState = static_cast<eFighterLockState>(sam.lockState);
			const CRGBA tCol = CFighterMissiles::GetFcsLockColour(lState);
			char details[32];
			snprintf(details, sizeof(details), "AIR %dM", Max(0, (int32)(sam.targetDist + 0.5f)));
			RwV3d tScr{};
			float tw = 0.0f, th = 0.0f;
			const float edgeX = SCREEN_SCALE_X(24.0f), edgeY = SCREEN_SCALE_Y(24.0f);
			const bool inFront = CSprite::CalcScreenCoors(sam.targetPos, &tScr, &tw, &th, false);
			const bool onScreen = inFront && tScr.x >= edgeX && tScr.x <= SCREEN_WIDTH - edgeX &&
			                      tScr.y >= edgeY && tScr.y <= SCREEN_HEIGHT - edgeY;
			if (onScreen) {
				const float tx = tScr.x, ty = tScr.y;
				const float hx = SCREEN_SCALE_X(13.0f), hy = SCREEN_SCALE_Y(13.0f);
				const float lt = t * 1.4f;
				DrawShadowedRect(tx - hx, ty - hy, tx + hx, ty - hy + lt, tCol, shCol, sh);
				DrawShadowedRect(tx - hx, ty + hy - lt, tx + hx, ty + hy, tCol, shCol, sh);
				DrawShadowedRect(tx - hx, ty - hy, tx - hx + lt, ty + hy, tCol, shCol, sh);
				DrawShadowedRect(tx + hx - lt, ty - hy, tx + hx, ty + hy, tCol, shCol, sh);
				if (lState == FIGHTER_LOCK_ACQUIRING) {
					const float sc = 2.2f - 1.2f * Clamp(sam.lockProgress, 0.0f, 1.0f);
					const float ohX = hx * sc, ohY = hy * sc;
					const float cL = SCREEN_SCALE_Y(7.0f);
					CSprite2d::DrawRect(CRect(tx - ohX, ty - ohY, tx - ohX + cL, ty - ohY + t), tCol);
					CSprite2d::DrawRect(CRect(tx - ohX, ty - ohY, tx - ohX + t, ty - ohY + cL), tCol);
					CSprite2d::DrawRect(CRect(tx + ohX - cL, ty - ohY, tx + ohX, ty - ohY + t), tCol);
					CSprite2d::DrawRect(CRect(tx + ohX - t, ty - ohY, tx + ohX, ty - ohY + cL), tCol);
					CSprite2d::DrawRect(CRect(tx - ohX, ty + ohY - t, tx - ohX + cL, ty + ohY), tCol);
					CSprite2d::DrawRect(CRect(tx - ohX, ty + ohY - cL, tx - ohX + t, ty + ohY), tCol);
					CSprite2d::DrawRect(CRect(tx + ohX - cL, ty + ohY - t, tx + ohX, ty + ohY), tCol);
					CSprite2d::DrawRect(CRect(tx + ohX - t, ty + ohY - cL, tx + ohX, ty + ohY), tCol);
				} else if (lState == FIGHTER_LOCK_LOCKED) {
					const float ohX = hx + SCREEN_SCALE_X(3.5f), ohY = hy + SCREEN_SCALE_Y(3.5f);
					CSprite2d::DrawRect(CRect(tx - ohX, ty - ohY, tx + ohX, ty - ohY + t), tCol);
					CSprite2d::DrawRect(CRect(tx - ohX, ty + ohY - t, tx + ohX, ty + ohY), tCol);
					CSprite2d::DrawRect(CRect(tx - ohX, ty - ohY, tx - ohX + t, ty + ohY), tCol);
					CSprite2d::DrawRect(CRect(tx + ohX - t, ty - ohY, tx + ohX, ty + ohY), tCol);
					printSamText(tx, ty - hy - SCREEN_SCALE_Y(16.0f), "LOCK", tCol);
				}
				printSamText(tx, ty + hy + SCREEN_SCALE_Y(4.0f), details, tCol);
			} else {
				const CVector rel = sam.targetPos - TheCamera.GetPosition();
				const float dx = inFront ? tScr.x - cx : -DotProduct(rel, TheCamera.GetRight());
				const float dy = inFront ? tScr.y - cy : -DotProduct(rel, TheCamera.GetUp());
				const float len = Sqrt(dx * dx + dy * dy);
				const float ux = len > 0.001f ? dx / len : 0.0f;
				const float uy = len > 0.001f ? dy / len : 1.0f;
				const float ax = cx + ux * SCREEN_WIDTH * 0.40f;
				const float ay = cy + uy * SCREEN_HEIGHT * 0.39f;
				const float tail = SCREEN_SCALE_X(7.0f), width = SCREEN_SCALE_X(6.5f);
				const float tip = SCREEN_SCALE_X(9.0f), notch = SCREEN_SCALE_X(3.0f);
				CSprite2d::Draw2DPolygon(ax - ux * tail + uy * width + sh, ay - uy * tail - ux * width + sh,
					ax - ux * notch + sh, ay - uy * notch + sh, ax + ux * tip + sh, ay + uy * tip + sh,
					ax - ux * tail - uy * width + sh, ay - uy * tail + ux * width + sh, shCol);
				CSprite2d::Draw2DPolygon(ax - ux * tail + uy * width, ay - uy * tail - ux * width,
					ax - ux * notch, ay - uy * notch, ax + ux * tip, ay + uy * tip,
					ax - ux * tail - uy * width, ay - uy * tail + ux * width, tCol);
				printSamText(ax - ux * SCREEN_SCALE_X(28.0f), ay - uy * SCREEN_SCALE_Y(30.0f), details, tCol);
			}
		}
#endif
	} else {
		RwV3d screenPos;
		float scaleX = 0.0f, scaleY = 0.0f;
		if (s_hud.valid && s_hud.frame == CTimer::GetFrameCounter() && ResolveVehicle(s_hud.vehRef) == veh &&
		    CSprite::CalcScreenCoors(s_hud.worldPos, &screenPos, &scaleX, &scaleY, true) &&
		    screenPos.z > 0.0f &&
		    screenPos.x >= 0.0f && screenPos.x <= SCREEN_WIDTH &&
		    screenPos.y >= 0.0f && screenPos.y <= SCREEN_HEIGHT) {
			const float dx = screenPos.x - cx;
			const float dy = screenPos.y - cy;
			const bool aligned = (dx * dx + dy * dy) <= sq(SCREEN_SCALE_Y(14.0f));

			DrawMinimalistBarrelReticle(screenPos.x, screenPos.y, aligned, s_hud, baseAlpha);
		}
	}

	RwRenderStateSet(rwRENDERSTATESHADEMODE, shade);
	RwRenderStateSet(rwRENDERSTATETEXTURERASTER, raster);
	RwRenderStateSet(rwRENDERSTATEDESTBLEND, dst);
	RwRenderStateSet(rwRENDERSTATESRCBLEND, src);
	RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, alpha);
	RwRenderStateSet(rwRENDERSTATEZWRITEENABLE, zWrite);
	RwRenderStateSet(rwRENDERSTATEZTESTENABLE, zTest);
}

void
CVehicleWeaponMgr::SpawnAutocannonImpact(const CVector &hitPos, const CVector &hitNormal,
                                         CEntity *hitEntity, bool hitWater,
                                         bool playerShot, float sizeScale, float pitchMult,
                                         float audioGainScale, float audioRefDist)
{
	const float sc = Clamp(sizeScale, 0.5f, 2.0f);
	if (hitWater) {
		SpawnAutocannonImpactFx(hitPos + CVector(0.0f, 0.0f, 0.25f), CVector(0.0f, 0.0f, 1.0f), false, true, sc);
		PlayAutocannonImpactAudio(hitPos, playerShot, true, pitchMult, audioGainScale, audioRefDist);
		return;
	}

	CVector n, t1, t2;
	BuildNormalBasis(hitNormal, n, t1, t2);
	const bool hitMetal = hitEntity && hitEntity->IsVehicle();
	const bool hitPed   = hitEntity && hitEntity->IsPed();

	// 1) Crisp, tight military HEI-T flash core + soot-edged secondary puff (avoid cartoony huge orange fireball)
	const RwRGBA hotCore  = { 255, 240, 198, 255 };
	const RwRGBA blastCol = { 235, 140, 52, 225 };
	const RwRGBA sootCol  = { 58, 56, 54, 195 };
	const RwRGBA dustCol  = { 152, 146, 136, 168 };
	const RwRGBA sparkCol = hitMetal ? RwRGBA{ 255, 222, 128, 255 } : RwRGBA{ 255, 185, 82, 255 };
	const RwRGBA debCol   = hitMetal ? RwRGBA{ 48, 46, 44, 245 }    : RwRGBA{ 86, 80, 72, 235 };

	CParticle::AddParticle(PARTICLE_EXPLOSION_MFAST, hitPos + n * 0.14f,
		n * 0.04f, nil, CGeneral::GetRandomNumberInRange(0.68f, 0.92f) * sc,
		hotCore, 0, CGeneral::GetRandomNumberInRange(0, 359), 0, 170);
	const CVector subOff = t1 * CGeneral::GetRandomNumberInRange(-0.24f, 0.24f) +
	                       t2 * CGeneral::GetRandomNumberInRange(-0.24f, 0.24f) + n * 0.22f;
	CParticle::AddParticle(PARTICLE_EXPLOSION_MEDIUM, hitPos + subOff,
		n * 0.06f + CVector(0.0f, 0.0f, 0.03f), nil, CGeneral::GetRandomNumberInRange(0.48f, 0.68f) * sc,
		blastCol, CGeneral::GetRandomNumberInRange(-2, 2), CGeneral::GetRandomNumberInRange(0, 359), 0, 260);
	CParticle::AddParticle(PARTICLE_GUNSMOKE2, hitPos + n * 0.25f,
		n * 0.08f + CVector(0.0f, 0.0f, 0.05f), nil, CGeneral::GetRandomNumberInRange(0.75f, 1.15f) * sc,
		sootCol, CGeneral::GetRandomNumberInRange(-2, 2), CGeneral::GetRandomNumberInRange(0, 359), 0, 680);

	// 2) Material-specific shrapnel, sparks & dust plume
	if (hitMetal) {
		for (int32 i = 0; i < 16; ++i) {
			const bool ricochet = (i >= 10);
			const float ang = CGeneral::GetRandomNumberInRange(0.0f, TWOPI);
			const float rad = ricochet ? CGeneral::GetRandomNumberInRange(0.32f, 0.56f)
			                           : CGeneral::GetRandomNumberInRange(0.06f, 0.28f);
			const float out = ricochet ? CGeneral::GetRandomNumberInRange(0.05f, 0.18f)
			                           : CGeneral::GetRandomNumberInRange(0.18f, 0.44f);
			const CVector vel = n * out + (t1 * Cos(ang) + t2 * Sin(ang)) * rad;
			CParticle::AddParticle(PARTICLE_SPARK, hitPos + n * 0.16f, vel, nil,
				CGeneral::GetRandomNumberInRange(0.18f, 0.36f) * sc, sparkCol, 0, 0, 0,
				CGeneral::GetRandomNumberInRange(220, 440));
		}
		for (int32 i = 0; i < 4; ++i) {
			const float ang = CGeneral::GetRandomNumberInRange(0.0f, TWOPI);
			const CVector vel = n * CGeneral::GetRandomNumberInRange(0.16f, 0.30f) +
				(t1 * Cos(ang) + t2 * Sin(ang)) * CGeneral::GetRandomNumberInRange(0.10f, 0.28f) +
				CVector(0.0f, 0.0f, 0.10f);
			CParticle::AddParticle(PARTICLE_DEBRIS2, hitPos + n * 0.22f, vel, nil,
				CGeneral::GetRandomNumberInRange(0.18f, 0.36f) * sc, debCol,
				CGeneral::GetRandomNumberInRange(-8, 8), CGeneral::GetRandomNumberInRange(0, 359), 0,
				CGeneral::GetRandomNumberInRange(550, 950));
		}
	} else if (hitPed) {
		for (int32 i = 0; i < 5; ++i) {
			const float ang = CGeneral::GetRandomNumberInRange(0.0f, TWOPI);
			const CVector vel = n * CGeneral::GetRandomNumberInRange(0.10f, 0.26f) +
				(t1 * Cos(ang) + t2 * Sin(ang)) * CGeneral::GetRandomNumberInRange(0.05f, 0.18f);
			CParticle::AddParticle(PARTICLE_SPARK, hitPos + n * 0.12f, vel, nil,
				CGeneral::GetRandomNumberInRange(0.14f, 0.24f) * sc, sparkCol, 0, 0, 0,
				CGeneral::GetRandomNumberInRange(140, 260));
		}
		for (int32 i = 0; i < 3; ++i) {
			const CVector vel = n * CGeneral::GetRandomNumberInRange(0.05f, 0.14f) +
				t1 * CGeneral::GetRandomNumberInRange(-0.08f, 0.08f) +
				t2 * CGeneral::GetRandomNumberInRange(-0.08f, 0.08f) + CVector(0.0f, 0.0f, 0.03f);
			CParticle::AddParticle(PARTICLE_GUNSMOKE2, hitPos + n * 0.18f, vel, nil,
				CGeneral::GetRandomNumberInRange(0.55f, 0.90f) * sc, dustCol,
				0, CGeneral::GetRandomNumberInRange(0, 359), 0, 560);
		}
	} else {
		for (int32 i = 0; i < 7; ++i) {
			const float ang = (TWOPI * (float)i) / 7.0f + CGeneral::GetRandomNumberInRange(-0.22f, 0.22f);
			const CVector radial = t1 * Cos(ang) + t2 * Sin(ang);
			const CVector vel = radial * CGeneral::GetRandomNumberInRange(0.14f, 0.26f) + n * 0.035f;
			CParticle::AddParticle((i & 1) ? PARTICLE_CAR_DUST : PARTICLE_HELI_DUST,
				hitPos + radial * 0.35f + n * 0.14f, vel, nil,
				CGeneral::GetRandomNumberInRange(0.65f, 1.15f) * sc, dustCol,
				0, CGeneral::GetRandomNumberInRange(0, 359), 0,
				CGeneral::GetRandomNumberInRange(360, 620));
		}
		for (int32 i = 0; i < 5; ++i) {
			const float ang = CGeneral::GetRandomNumberInRange(0.0f, TWOPI);
			const CVector vel = n * CGeneral::GetRandomNumberInRange(0.14f, 0.32f) +
				(t1 * Cos(ang) + t2 * Sin(ang)) * CGeneral::GetRandomNumberInRange(0.04f, 0.14f);
			CParticle::AddParticle(PARTICLE_HELI_DUST, hitPos + n * 0.20f, vel, nil,
				CGeneral::GetRandomNumberInRange(0.60f, 1.10f) * sc, dustCol,
				0, CGeneral::GetRandomNumberInRange(0, 359), 0,
				CGeneral::GetRandomNumberInRange(520, 880));
		}
		for (int32 i = 0; i < 10; ++i) {
			const float ang = CGeneral::GetRandomNumberInRange(0.0f, TWOPI);
			const CVector vel = n * CGeneral::GetRandomNumberInRange(0.14f, 0.38f) +
				(t1 * Cos(ang) + t2 * Sin(ang)) * CGeneral::GetRandomNumberInRange(0.06f, 0.26f);
			CParticle::AddParticle(PARTICLE_SPARK, hitPos + n * 0.14f, vel, nil,
				CGeneral::GetRandomNumberInRange(0.16f, 0.30f) * sc, sparkCol, 0, 0, 0,
				CGeneral::GetRandomNumberInRange(180, 360));
		}
		for (int32 i = 0; i < 6; ++i) {
			const float ang = CGeneral::GetRandomNumberInRange(0.0f, TWOPI);
			const CVector vel = n * CGeneral::GetRandomNumberInRange(0.16f, 0.34f) +
				(t1 * Cos(ang) + t2 * Sin(ang)) * CGeneral::GetRandomNumberInRange(0.08f, 0.24f) +
				CVector(0.0f, 0.0f, 0.10f);
			CParticle::AddParticle(PARTICLE_DEBRIS2, hitPos + n * 0.20f, vel, nil,
				CGeneral::GetRandomNumberInRange(0.22f, 0.44f) * sc, debCol,
				CGeneral::GetRandomNumberInRange(-7, 7), CGeneral::GetRandomNumberInRange(0, 359), 0,
				CGeneral::GetRandomNumberInRange(600, 1050));
		}
	}

	// 3) Dedicated zero-heap flash/smoke pool + HEI-T impact audio + subtle near-camera shake
	SpawnAutocannonImpactFx(hitPos + n * 0.18f, n, hitMetal, false, sc);
	PlayAutocannonImpactAudio(hitPos, playerShot, false, pitchMult, audioGainScale, audioRefDist);
	const float camDist = (TheCamera.GetPosition() - hitPos).Magnitude();
	if (camDist < 36.0f * sc) {
		const float falloff = 1.0f - camDist / (36.0f * sc);
		TheCamera.CamShake((0.06f + 0.08f * falloff) * sc, hitPos.x, hitPos.y, hitPos.z);
		CPad::GetPad(0)->StartShake_Distance((uint8)Min(255.0f, (90.0f * falloff + 40.0f) * sc), 60, hitPos.x, hitPos.y, hitPos.z);
	}
}

bool
CVehicleWeaponMgr::GetAudioTagForVehicle(const CVehicle *pVeh, float &outTag)
{
	const CVehicleWeaponSpec *spec = GetSpec(pVeh);
	if (!spec)
		return false;
	if (spec->kind == VEHWEP_TANK_CANNON) outTag = 1.0f;
	else if (spec->kind == VEHWEP_TURRET_MG) outTag = 2.0f;
	else if (spec->kind == VEHWEP_AUTOCANNON) outTag = 3.0f;
	else if (spec->kind == VEHWEP_SAM) outTag = 4.0f;
	else return false;
	return true;
}

bool
CVehicleWeaponMgr::GetSamHudInfo(const CVehicle *pVeh, int32 &outLockState, float &outLockProgress)
{
	const CVehicleWeaponSpec *spec = GetSpec(pVeh);
	if (!spec || spec->kind != VEHWEP_SAM)
		return false;
	const SamState &sam = s_live.sam;
	if (sam.ownerVehRef != CPools::GetVehicleRef(const_cast<CVehicle *>(pVeh)) ||
	    sam.lockState == 0 || CTimer::GetFrameCounter() - sam.lastUpdateFrame > 4)
		return false;
	outLockState = sam.lockState;
	outLockProgress = sam.lockProgress;
	return true;
}

#ifdef GTA_REPLAY
void
CVehicleWeaponMgr::SaveForReplay(void)
{
	if (s_hasReplayBackup) {
		Error("VehicleWeaponMgr: duplicate replay save at frame %u\n", CTimer::GetFrameCounter());
		return;
	}
	s_replayBackup = s_live;
	s_hasReplayBackup = true;
	s_live = VehicleRuntime{};
	s_hud = VehicleHudFrame{};
}

void
CVehicleWeaponMgr::RestoreAfterReplay(void)
{
	if (!s_hasReplayBackup)
		return;

	// The pools and clock have been copied back; Mode is still MODE_PLAYBACK.
	s_live = s_replayBackup;
	s_hasReplayBackup = false;
	s_replayBackup = VehicleRuntime{};
	s_hud = VehicleHudFrame{};
	for (VehicleFireSlot &slot : s_live.slots)
		if (!GetSpec(ResolveVehicle(slot.vehRef)))
			slot = VehicleFireSlot{};
	for (MuzzleBlastFx &fx : s_live.flashes) {
		if (!fx.active)
			continue;
		const CVehicleWeaponSpec *spec = GetSpec(ResolveVehicle(fx.vehRef));
		if (!spec || spec->kind != fx.kind)
			fx = MuzzleBlastFx{};
	}
	for (VehProjectile &p : s_live.projectiles) {
		if (!p.active)
			continue;
		if (!GetSpec(ResolveVehicle(p.ownerVehRef)))
			p.ownerVehRef = -1;
		if (p.ownerPedRef >= 0 && (!CPools::GetPedPool() || !CPools::GetPed(p.ownerPedRef)))
			p.ownerPedRef = -1;
	}
	{
		const CVehicleWeaponSpec *samSpec = GetSpec(ResolveVehicle(s_live.sam.ownerVehRef));
		if (!samSpec || samSpec->kind != VEHWEP_SAM)
			s_live.sam = SamState{};
	}
}
#endif

#ifdef DEBUGMENU
void
CVehicleWeaponMgr::RegisterDebugMenu(void)
{
	EnsureBuiltinSeeded();
	CVehicleWeaponSpec &rhino = s_aWeaponSpecs[0];
	DebugMenuAddVar("Vehicle Weapons", "Rhino Yaw Rate (deg/s)", &rhino.yawRateDegS, nil, 2.0f, 15.0f, 140.0f);
	DebugMenuAddVar("Vehicle Weapons", "Rhino Pitch Rate (deg/s)", &rhino.pitchRateDegS, nil, 2.0f, 8.0f, 90.0f);
	DebugMenuAddVar("Vehicle Weapons", "Rhino Min Pitch (deg)", &rhino.minPitchDeg, nil, 1.0f, -25.0f, 0.0f);
	DebugMenuAddVar("Vehicle Weapons", "Rhino Max Pitch (deg)", &rhino.maxPitchDeg, nil, 1.0f, 5.0f, 55.0f);
	DebugMenuAddVar("Vehicle Weapons", "Rhino Shell Speed (m/s)", &rhino.muzzleSpeedMps, nil, 5.0f, 80.0f, 320.0f);
	DebugMenuAddVar("Vehicle Weapons", "Rhino Gravity (m/s^2)", &rhino.gravityMps2, nil, 0.5f, 0.0f, 25.0f);
	DebugMenuAddVar("Vehicle Weapons", "Rhino Recoil Rock Scale", &rhino.recoilTurnScale, nil, 0.1f, 0.0f, 2.5f);
	DebugMenuAddVarBool8("Vehicle Weapons", "Show Minimalist Crosshair", &s_tuning.showCrosshair, nil);
	DebugMenuAddVar("Vehicle Weapons", "Crosshair Opacity", &s_tuning.hudOpacity, nil, 0.05f, 0.25f, 1.0f);
	DebugMenuAddVarBool8("Vehicle Weapons", "Muzzle Ground Dust Ring", &s_tuning.showGroundDust, nil);
	DebugMenuAddVarBool8("Vehicle Weapons", "Directional Recoil Rocking", &s_tuning.enableRecoilRocking, nil);
}
#endif


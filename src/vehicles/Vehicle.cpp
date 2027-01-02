#include "common.h"
#include "GroundVehicleMgr.h"
#include "VehicleConfig.h"
#include "TpsCombat.h"
#include "main.h"
#include "debugmenu.h"

#include "General.h"
#include "Timer.h"
#include "CombatClock.h"
#include "Pad.h"
#include "Vehicle.h"
#include "Heli.h"
#include "Plane.h"
#include "Bike.h"
#include "Automobile.h"
#include "Boat.h"
#include "Pools.h"
#include "HandlingMgr.h"
#include "CarCtrl.h"
#include "Population.h"
#include "ModelIndices.h"
#include "World.h"
#include "Lights.h"
#include "PointLights.h"
#include "Renderer.h"
#include "VisibilityPlugins.h"
#include "DMAudio.h"
#include "Radar.h"
#include "Fire.h"
#include "Darkel.h"
#include "Streaming.h"
#include "Camera.h"
#include "Stats.h"
#include "Garages.h"
#include "Wanted.h"
#include "SurfaceTable.h"
#include "Particle.h"
#include "WaterLevel.h"
#include "Timecycle.h"
#include "Weather.h"
#include "Coronas.h"
#include "SaveBuf.h"
#include "FileMgr.h"
#include "ModelInfo.h"
#include "VehicleModelInfo.h"
#ifdef AIR_UNIT_MANAGER
#include "AirUnitMgr.h"
#endif
#include "SpecialFX.h"
#ifdef GTA_REPLAY
#include "Replay.h"
#endif
#include "Weapon.h"

static void ClearAceRuntimeSlot(CVehicle *pVeh);
static void ClearHeliRuntimeSlot(CVehicle *pVeh);

struct CHeliYawRampState
{
	CVehicle *pVeh;
	float fRamp;
	int8 nSign;
};
static CHeliYawRampState s_heliYawRamp = { nil, 0.0f, 0 };

static void
ResetHeliYawRampState(CVehicle *pMatchVeh = nil)
{
	if(pMatchVeh && s_heliYawRamp.pVeh != pMatchVeh)
		return;
	if(s_heliYawRamp.pVeh)
		s_heliYawRamp.pVeh->CleanUpOldReference((CEntity**)&s_heliYawRamp.pVeh);
	s_heliYawRamp.pVeh = nil;
	s_heliYawRamp.fRamp = 0.0f;
	s_heliYawRamp.nSign = 0;
}

static void
BindHeliYawRampVehicle(CVehicle *pVeh)
{
#ifdef GTA_REPLAY
	if(CReplay::IsPlayingBack())
		return;
#endif
	if(s_heliYawRamp.pVeh == pVeh)
		return;
	ResetHeliYawRampState();
	s_heliYawRamp.pVeh = pVeh;
	if(pVeh)
		pVeh->RegisterReference((CEntity**)&s_heliYawRamp.pVeh);
}

bool CVehicle::bWheelsOnlyCheat;
bool CVehicle::bAllDodosCheat;
bool CVehicle::bCheat3;
bool CVehicle::bCheat4;
bool CVehicle::bCheat5;
bool CVehicle::bCheat8;
bool CVehicle::bCheat9;
bool CVehicle::bCheat10;
bool CVehicle::bHoverCheat;
bool CVehicle::bAllTaxisHaveNitro;
bool CVehicle::m_bDisableMouseSteering = true;
bool CVehicle::bDisableRemoteDetonation;
bool CVehicle::bDisableRemoteDetonationOnContact;
#ifndef MASTER
bool CVehicle::m_bDisplayHandlingInfo;
#endif

void *CVehicle::operator new(size_t sz) throw() { return CPools::GetVehiclePool()->New();  }
void *CVehicle::operator new(size_t sz, int handle) throw() { return CPools::GetVehiclePool()->New(handle); }
void CVehicle::operator delete(void *p, size_t sz) throw() { CPools::GetVehiclePool()->Delete((CVehicle*)p); }
void CVehicle::operator delete(void *p, int handle) throw() { CPools::GetVehiclePool()->Delete((CVehicle*)p); }

#ifdef FIX_BUGS
// I think they meant that
#define DAMAGE_FLEE_IN_CAR_PROBABILITY_VALUE (MYRAND_MAX * 35 / 100)
#define DAMAGE_FLEE_ON_FOOT_PROBABILITY_VALUE (MYRAND_MAX * 70 / 100)
#else
#define DAMAGE_FLEE_IN_CAR_PROBABILITY_VALUE (35000)
#define DAMAGE_FLEE_ON_FOOT_PROBABILITY_VALUE (70000)
#endif
#define DAMAGE_HEALTH_TO_FLEE_ALWAYS (200.0f)
#define DAMAGE_HEALTH_TO_CATCH_FIRE (250.0f)


CVehicle::CVehicle(uint8 CreatedBy)
{
	int i;

	m_nCurrentGear = 1;
	m_fChangeGearTime = 0.0f;
	m_fSteerInput = 0.0f;
	m_type = ENTITY_TYPE_VEHICLE;
	VehicleCreatedBy = CreatedBy;
	m_nRouteSeed = 0;
	bIsLocked = false;
	bIsLawEnforcer = false;
	bIsAmbulanceOnDuty = false;
	bIsFireTruckOnDuty = false;
#ifdef FIX_BUGS
	bIsHandbrakeOn = false;
#endif
	CCarCtrl::UpdateCarCount(this, false);
	m_fHealth = 1000.0f;
	bEngineOn = true;
	bFreebies = true;
	pDriver = nil;
	m_nNumPassengers = 0;
	m_nNumGettingIn = 0;
	m_nGettingInFlags = 0;
	m_nGettingOutFlags = 0;
	m_nNumMaxPassengers = ARRAY_SIZE(pPassengers);
	for(i = 0; i < m_nNumMaxPassengers; i++)
		pPassengers[i] = nil;
	m_nBombTimer = 0;
	m_pBlowUpEntity = nil;
	m_nPacManPickupsCarried = 0;
	bComedyControls = false;
	bCraneMessageDone = false;
	bExtendedRange = false;
	bTakeLessDamage = false;
	bIsDamaged = false;
	bFadeOut = false;
	bIsBeingCarJacked = false;
	m_nTimeOfDeath = 0;
	m_pCarFire = nil;
	bHasBeenOwnedByPlayer = false;
	bCreateRoadBlockPeds = false;
	bCanBeDamaged = true;
	bUsingSpecialColModel = false;
	bOccupantsHaveBeenGenerated = false;
	bGunSwitchedOff = false;
	m_nGunFiringTime = 0;
	m_nTimeBlocked = 0;
	bLightsOn = false;
	bVehicleColProcessed = false;
	m_numPedsUseItAsCover = 0;
	bIsCarParkVehicle = false;
	bHasAlreadyBeenRecorded = false;
	m_bSirenOrAlarm = false;
	m_nCarHornTimer = 0;
	m_nCarHornPattern = 0;
	m_nCarHornDelay = 0;
	bPartOfConvoy = false;
	bHeliMinimumTilt = false;
	bAudioChangingGear = false;
	bIsDrowning = false;
	bTyresDontBurst = false;
	bCreatedAsPoliceVehicle = false;
	bRestingOnPhysical = false;
	bParking = false;
	bCanPark = CGeneral::GetRandomNumberInRange(0.0f, 1.0f) < 0.0f;	// never true. probably doesn't work very well
	bIsVan = false;
	bIsBus = false;
	bIsBig = false;
	bLowVehicle = false;

	m_bombType = CARBOMB_NONE;
	bDriverLastFrame = false;
	m_pBombRigger = nil;

	m_nSetPieceExtendedRangeTime = 0;
	m_nAlarmState = 0;
	m_nDoorLock = CARLOCK_UNLOCKED;
	m_nLastWeaponDamage = -1;
	m_pLastDamageEntity = nil;
	m_fMapObjectHeightAhead = m_fMapObjectHeightBehind = 0.0f;
	m_audioEntityId = DMAudio.CreateEntity(AUDIOTYPE_PHYSICAL, this);
	if(m_audioEntityId >= 0)
		DMAudio.SetEntityStatus(m_audioEntityId, TRUE);
	//m_nRadioStation = CGeneral::GetRandomNumber() % NUM_RADIOS;
	switch(GetModelIndex()){
	case MI_HUNTER:
	case MI_ANGEL:
	case MI_FREEWAY:
		m_nRadioStation = V_ROCK;
		break;
	case MI_RCBARON:
	case MI_RCBANDIT:
	case MI_RCRAIDER:
	case MI_RCGOBLIN:
	case MI_TOPFUN:
	case MI_CADDY:
	case MI_BAGGAGE:
		m_nRadioStation = RADIO_OFF;
		break;
	default:
		m_nRadioStation = CGeneral::GetRandomNumber() % NUM_RADIOS;
		break;
	}
	m_pCurGroundEntity = nil;
	m_bRainAudioCounter = 0;
	m_bRainSamplesCounter = 0;
	m_comedyControlState = 0;
	m_aCollPolys[0].valid = false;
	m_aCollPolys[1].valid = false;
	AutoPilot.m_nCarMission = MISSION_NONE;
	AutoPilot.m_nTempAction = TEMPACT_NONE;
	AutoPilot.m_nTimeToStartMission = CTimer::GetTimeInMilliseconds();
	AutoPilot.m_bStayInCurrentLevel = false;
	AutoPilot.m_bIgnorePathfinding = false;
	AutoPilot.m_nSwitchDistance = 20;
}

CVehicle::~CVehicle()
{
	SetDamageReference(m_pLastDamageEntity, nil);
	SetDamageReference(m_pBlowUpEntity, nil);
	m_nAlarmState = 0;
	if (m_audioEntityId >= 0){
		DMAudio.DestroyEntity(m_audioEntityId);
		m_audioEntityId = -5;
	}
	const int32 ref = CPools::GetVehicleRef(this);
#ifdef DEBUGMENU
	DebugMenuResetVehicleColours(ref);
#endif
	CRadar::ClearBlipForEntity(BLIP_CAR, ref);
	if (pDriver)
		pDriver->FlagToDestroyWhenNextProcessed();
	for (int i = 0; i < m_nNumMaxPassengers; i++){
		if (pPassengers[i])
			pPassengers[i]->FlagToDestroyWhenNextProcessed();
	}
	if (m_pCarFire)
		m_pCarFire->Extinguish();
	CCarCtrl::UpdateCarCount(this, true);
	if (bIsAmbulanceOnDuty){
		CCarCtrl::NumAmbulancesOnDuty--;
		bIsAmbulanceOnDuty = false;
	}
	if (bIsFireTruckOnDuty){
		CCarCtrl::NumFiretrucksOnDuty--;
		bIsFireTruckOnDuty = false;
	}
#ifdef GTA_REPLAY
	if (!CReplay::IsPlayingBack())
#endif
	{
		CCarCtrl::RemoveFromInterestingVehicleList(this);
#ifdef FIGHTER_MISSILES
		CFighterMissiles::ClearLauncher(this);
#endif
		ClearAceRuntimeSlot(this);
		ClearHeliRuntimeSlot(this);
		ResetHeliYawRampState(this);
	}
}

void
CVehicle::SetModelIndex(uint32 id)
{
	CEntity::SetModelIndex(id);
	m_aExtras[0] = CVehicleModelInfo::ms_compsUsed[0];
	m_aExtras[1] = CVehicleModelInfo::ms_compsUsed[1];
	m_nNumMaxPassengers = CVehicleModelInfo::GetMaximumNumberOfPassengersFromNumberOfDoors(id);
}

bool
CVehicle::SetupLighting(void)
{
	ActivateDirectional();
	SetAmbientColoursForPedsCarsAndObjects();

	if(bRenderScorched){
		WorldReplaceNormalLightsWithScorched(Scene.world, 0.1f);
	}else{
		CVector coors = GetPosition();
		float lighting = CPointLights::GenerateLightsAffectingObject(&coors);
		if(lighting != 1.0f){
			SetAmbientAndDirectionalColours(lighting);
			return true;
		}
	}

	return false;
}

void
CVehicle::RemoveLighting(bool reset)
{
	CRenderer::RemoveVehiclePedLights(this, reset);
}

bool
CVehicle::IsClearToDriveAway(void)
{
	CColPoint point;
	float length = GetColModel()->boundingBox.GetSize().y;
	CEntity *ent = nil;
	CVector front = GetForward() * (length*0.5f + 3.0f);
	return !CWorld::ProcessLineOfSight(GetPosition() + front, GetPosition(),
			point, ent, true, true, false, false, false, true, true) ||
		ent == this;
}

float
CVehicle::GetHeightAboveRoad(void)
{
	return -1.0f * GetColModel()->boundingBox.min.z;
}

#ifdef EXTENDED_AIRSPACE
static void
ApplyAirspaceSoftBoundary(CVehicle *pVeh)
{
	if(pVeh->GetStatus() != STATUS_PLAYER && pVeh->GetStatus() != STATUS_PLAYER_REMOTE)
		return;

	const float fSoftStart = EXTENDED_AIRSPACE_LIMIT - 800.0f;
	const float fZoneWidth = 800.0f;
	float fExcessX = 0.0f;
	float fExcessY = 0.0f;
	CVector pos = pVeh->GetPosition();

	if(pos.x > fSoftStart)
		fExcessX = pos.x - fSoftStart;
	else if(pos.x < -fSoftStart)
		fExcessX = pos.x + fSoftStart;

	if(pos.y > fSoftStart)
		fExcessY = pos.y - fSoftStart;
	else if(pos.y < -fSoftStart)
		fExcessY = pos.y + fSoftStart;

	if(fExcessX == 0.0f && fExcessY == 0.0f)
		return;

	CVector vecInward(-fExcessX, -fExcessY, 0.0f);
	float fExcess = vecInward.Magnitude();
	if(fExcess <= 0.001f)
		return;
	vecInward *= (1.0f / fExcess);

	float t = Clamp(fExcess / fZoneWidth, 0.0f, 1.5f);
	float fOutSpeed = -DotProduct(pVeh->m_vecMoveSpeed, vecInward);
	if(fOutSpeed > 0.0f){
		float fDamp = Clamp(0.04f * t * CTimer::GetTimeStep(), 0.0f, 0.5f);
		pVeh->m_vecMoveSpeed += vecInward * (fOutSpeed * fDamp);
	}

	pVeh->ApplyMoveForce(vecInward * ((0.008f * t + 0.025f * t * t) * pVeh->m_fMass * CTimer::GetTimeStep()));

	CVector vecFwdHoriz(pVeh->GetForward().x, pVeh->GetForward().y, 0.0f);
	float fFwdLen = vecFwdHoriz.Magnitude();
	if(fFwdLen > 0.05f){
		vecFwdHoriz *= (1.0f / fFwdLen);
		CVector vecCross = CrossProduct(vecFwdHoriz, vecInward);
		float fHeadingDot = DotProduct(vecFwdHoriz, vecInward);
		float fTurnAmount = vecCross.z;
		if(fHeadingDot < 0.0f && Abs(fTurnAmount) < 0.25f)
			fTurnAmount = (fTurnAmount >= 0.0f) ? 0.25f : -0.25f;
		pVeh->m_vecTurnSpeed.z += fTurnAmount * (0.012f * t) * CTimer::GetTimeStep();
	}
}
#endif

struct CAirFireClock
{
	uint32 phaseMs, firedMs, frame;
	bool held, fired;
};

static bool
BeginAirFire(CAirFireClock &c, bool held, uint32 now, uint32 interval)
{
	const uint32 frame = CTimer::GetFrameCounter();
	const bool continuous = c.held && frame - c.frame <= 1u;
	c.frame = frame;
	c.held = held;
	if(!held)
		return false;
	if(!continuous)
		c.phaseMs = c.fired ? c.firedMs : now - interval;
	const uint32 elapsed = now - c.phaseMs;
	if(elapsed < interval)
		return false;
	if(!continuous || elapsed / interval >= 4u)
		c.phaseMs = now - interval;
	return true;
}

static void
CommitAirRound(CAirFireClock &c, uint32 now, uint32 interval)
{
	c.phaseMs += interval;
	c.firedMs = now;
	c.fired = true;
}

struct CUnguidedRocketState
{
	int32 nRocketsLeft;
	CAirFireClock fire;
	uint32 nRocketReloadStartMs;
	uint8 nRocketStep;
	bool bRocketReloading;
	bool bRocketAlternate;
	bool bInitialized;
};

enum {
	MAX_AIRCRAFT_SPECS = VEHICLEMODELSIZE,
	MAX_ACE_RUNTIME_SLOTS = 48
};

struct CAceRuntimeSlot
{
	CVehicle *pVeh;
	float fThrottle;
	float fAirbrakeDeploy;
	float fCtrlRoll;
	float fCtrlPitch;
	float fCtrlYaw;
	uint32 nLastAccessFrame;
	CUnguidedRocketState rockets;
	CAirFireClock gun;
};

static CAircraftSpec s_aAircraftSpecs[MAX_AIRCRAFT_SPECS];
static int32 s_nNumAircraftSpecs = 0;
static int16 s_aSpecIdxByModel[MODELINFOSIZE];
static bool s_bAircraftSpecsInitialised = false;
static CAceRuntimeSlot s_aAceRuntimeSlots[MAX_ACE_RUNTIME_SLOTS];

static CAceRuntimeSlot *GetOrAllocAceRuntimeSlot(CVehicle *pVeh, float fDefaultThrottle);

static void
PopulateBuiltinAircraftSpecs(void)
{
	s_nNumAircraftSpecs = 0;
	memset(s_aAircraftSpecs, 0, sizeof(s_aAircraftSpecs));

	// 1. FIGHTER (MI_FIGHTER) - F-16 Fighting Falcon Benchmark
	{
		CAircraftSpec &s = s_aAircraftSpecs[s_nNumAircraftSpecs++];
		strncpy(s.szName, "FIGHTER", sizeof(s.szName) - 1);
		s.nModelId = MI_FIGHTER;
		s.bIsJet             = true;
		s.bInstantEntry      = true;
		s.fExplosionDamageScale = 0.20f; // 4 full-hit missiles (~1100*0.20*4=880 -> 120 HP) to catch fire

		// Surface & Landing Gear (F-16 exact tuned benchmark)
		s.fGroundSpoolRate   = 0.013f;
		s.fGroundThrust      = 0.0058f; // ~1.48 G runway thrust
		s.fRotateSpeed       = 0.58f;   // ~104 km/h V_R
		s.fTakeoffSpeed      = 0.95f;   // ~171 km/h V_LOF
		s.fRotatePitchMult   = 0.85f;
		s.fTaxiSpeedCutoff   = 0.14f;   // ~25 km/h
		s.fTaxiWheelMult     = 0.20f;
		s.fMaxReverseSpeed   = 0.068f;  // ~12 km/h pushback cap
		s.fReverseWheelMult  = 0.35f;
		s.fLowSpeedSteerDeg  = 32.0f;
		s.fHighSpeedSteerDeg = 2.0f;
		s.fSteerTaperStart   = 0.14f;   // ~25 km/h
		s.fSteerTaperEnd     = 0.65f;   // ~117 km/h
		s.fSurfaceYawMult    = 2.0f;
		s.bDisableHandbrake  = true;
		s.bTwoStageTakeoff   = true;
		s.fGearGroundZ       = -2.210f; // Verified F-16 DFF visual tire bottom Z

		// Airborne Aerodynamics & 6-DOF Flight Control (decoupled from CPhysical::ApplyAirResistance)
		s.fMaxAirSpeed       = 2.48f;   // ~446 km/h level full-AB top speed
		s.fThrustAccel       = 0.0118f; // ~3.01 G high energy-retention thrust
		s.fCruiseSpeed       = 0.95f;   // ~171 km/h
		s.fStallSpeed        = 0.65f;   // ~117 km/h
		s.fRollRate          = 0.036f;  // ~103 deg/s crispest roll rate
		s.fPitchRate         = 0.0172f; // ~49.3 deg/s sustained rate fighter pitch
		s.fYawRate           = 0.0042f; // ~12.0 deg/s
		s.fRollDamping       = 0.82f;
		s.fPitchDamping      = 0.80f;
		s.fYawDamping        = 0.86f;
		s.fVelAlignRate      = 0.050f;
		s.fInducedDrag       = 0.0042f; // Best energy retention (~250 km/h sustained pull)
		s.fClimbPenalty      = 0.0020f; // ~174 km/h 90-deg climb
		s.fAirbrakeQuad      = 0.0032f;
		s.fAirbrakeBase      = 0.0009f;
		s.fIdleThrottle      = 0.16f;   // ~179 km/h level idle cruise (v_max * sqrt(0.16))
		s.fIdleDecay         = 0.0060f;
		s.fMaxAltitude       = 5000.0f;

		// Weapons & Fire Control System (FCS) - builtin F-16 baseline matching DATA/AIRCRAFT.INI
		s.bHasMissiles       = true;
		s.bIndependentMissiles = true;
		s.nPylonCount        = 2;
		s.aPylonNodes[0]     = CAR_WING_LR;
		s.aPylonNodes[1]     = CAR_WING_RR;
		s.aPylonOffsets[0]   = CVector(-3.26f, -4.46f, -1.00f);
		s.aPylonOffsets[1]   = CVector( 3.36f, -4.61f, -0.99f);
		s.fMissileSpeed      = 5.50f;   // 275 m/s
		s.fMissileAccel      = 0.32f;
		s.fSeekerFovDeg      = 52.0f;
		s.fMissileMaxTurnRate= 58.0f;
		s.nMissileReloadMs   = 4000;    // 4000 ms
		s.fLockRange         = 1650.0f;
		s.fDetectRange       = 2500.0f;
		s.fLockConeDeg       = 19.0f;
		s.bHasGun            = true;
		s.nGunFireIntervalMs = 30;
		s.nGunWeaponType     = WEAPONTYPE_HELICANNON;
		s.fGunRange          = 300.0f;
		s.fGunDamage         = 135.0f;
		s.nGunMaxAmmo        = 500;
		s.nGunReloadMs       = 15000;
		s.vecGunOffset       = CVector(-0.68f, -0.62f, -0.22f);
		strncpy(s.szGunLoopAudioWav, "audio/jet_vulcan_loop.wav", sizeof(s.szGunLoopAudioWav) - 1);
		strncpy(s.szGunEndAudioWav, "audio/jet_vulcan_end.wav", sizeof(s.szGunEndAudioWav) - 1);
		s.bHasRwr            = true;
		s.bHasFlares         = true;
		s.nFlareSalvos       = 4;
		s.nFlareReloadMs     = 30000;
		s.nFlareCooldownMs   = 2200;
		strncpy(s.szRwrLockWav, "audio/rwr_lock_loop.wav", sizeof(s.szRwrLockWav) - 1);
		strncpy(s.szRwrMissileWav, "audio/rwr_missile_loop.wav", sizeof(s.szRwrMissileWav) - 1);
		strncpy(s.szRwrVoiceLockWav, "audio/rwr_voice_lock.wav", sizeof(s.szRwrVoiceLockWav) - 1);
		strncpy(s.szRwrVoiceMissileWav, "audio/rwr_voice_missile.wav", sizeof(s.szRwrVoiceMissileWav) - 1);
		strncpy(s.szFlareAudioWav, "audio/jet_flare_dispense.wav", sizeof(s.szFlareAudioWav) - 1);

		// Jet Exhaust VFX, Audio & Chase Camera - builtin F-16 baseline matching DATA/AIRCRAFT.INI
		s.bHasJetExhaust     = true;
		s.nExhaustNozzles    = 1;
		s.fExhaustSpacingX   = 0.0f;
		s.vecExhaustOffset   = CVector(-0.02f, -10.55f, -0.44f);
		s.fExhaustRadius     = 0.38f;
		s.fCruiseFlameLen    = 0.95f;
		s.fAbFlameLen        = 5.40f;
		s.fAbThreshold       = 0.65f;
		s.bHasJetAudio       = true;
		strncpy(s.szCruiseAudioWav, "audio/jet_cruise.wav", sizeof(s.szCruiseAudioWav) - 1);
		strncpy(s.szAfterburnerAudioWav, "audio/jet_afterburner.wav", sizeof(s.szAfterburnerAudioWav) - 1);
		s.fVfxMaxSpeed       = 2.48f;
		s.fCamRollCoupling   = 0.18f;
		s.fCamFovMaxAdd      = 18.0f;
		s.fCamSpeedPullback  = 2.20f;
	}

	// 2. SKIMMER (MI_SKIMMER) - Single-Engine Piston Utility Floatplane (benchmarked vs F-16)
	{
		CAircraftSpec &s = s_aAircraftSpecs[s_nNumAircraftSpecs++];
		strncpy(s.szName, "SKIMMER", sizeof(s.szName) - 1);
		s.nModelId           = MI_SKIMMER;
		s.bIsJet             = false;
		s.bInstantEntry      = false;
		s.fExplosionDamageScale = 1.0f;

		// Surface (Water Float Step & Rudder)
		s.fGroundSpoolRate   = 0.0055f;
		s.fGroundThrust      = 0.0038f;
		s.fRotateSpeed       = 0.32f;   // ~58 km/h step unstick
		s.fTakeoffSpeed      = 0.42f;   // ~76 km/h water liftoff
		s.fRotatePitchMult   = 1.00f;
		s.fTaxiSpeedCutoff   = 0.28f;
		s.fTaxiWheelMult     = 0.40f;
		s.fMaxReverseSpeed   = 0.045f;
		s.fReverseWheelMult  = 0.30f;
		s.fLowSpeedSteerDeg  = 24.0f;
		s.fHighSpeedSteerDeg = 3.0f;
		s.fSteerTaperStart   = 0.10f;
		s.fSteerTaperEnd     = 0.36f;
		s.fSurfaceYawMult    = 1.85f;
		s.bDisableHandbrake  = false;
		s.bTwoStageTakeoff   = true;

		// Airborne Aerodynamics & 6-DOF Flight Control
		s.fMaxAirSpeed       = 0.96f;   // ~173 km/h (twin-float drag penalty)
		s.fThrustAccel       = 0.0034f; // Restores realistic ~16 deg max climb
		s.fCruiseSpeed       = 0.46f;   // ~83 km/h full wing lift
		s.fStallSpeed        = 0.30f;   // ~54 km/h high-lift bush wing stall
		s.fRollRate          = 0.0112f; // ~32.1 deg/s calm weighted floatplane roll
		s.fPitchRate         = 0.0102f; // ~29.2 deg/s steady elevator pitch
		s.fYawRate           = 0.0036f; // ~10.3 deg/s propwash rudder authority
		s.fRollDamping       = 0.74f;
		s.fPitchDamping      = 0.76f;
		s.fYawDamping        = 0.76f;
		s.fVelAlignRate      = 0.115f;
		s.fInducedDrag       = 0.0065f;
		s.fClimbPenalty      = 0.0014f;
		s.fAirbrakeQuad      = 0.0048f;
		s.fAirbrakeBase      = 0.0014f;
		s.fIdleThrottle      = 0.18f;   // ~73.3 km/h gentle approach idle
		s.fIdleDecay         = 0.0075f;
		s.fMaxAltitude       = 1600.0f; // Unpressurized piston service ceiling

		// Weapons & FCS (unarmed utility aircraft)
		s.bHasMissiles       = false;
		s.nPylonCount        = 0;
		s.aPylonNodes[0]     = -1;
		s.aPylonNodes[1]     = -1;
		s.fMissileSpeed      = 0.0f;
		s.fMissileAccel      = 0.0f;
		s.fSeekerFovDeg      = 0.0f;
		s.fMissileMaxTurnRate= 0.0f;
		s.nMissileReloadMs   = 10000;
		s.fLockRange         = 0.0f;
		s.fDetectRange       = 0.0f;
		s.fLockConeDeg       = 0.0f;
		s.bHasGun            = false;
		s.nGunFireIntervalMs = 80;
		s.nGunWeaponType     = WEAPONTYPE_M4;
		s.fGunRange          = 220.0f;
		s.fGunDamage         = 15.0f;
		s.nGunMaxAmmo        = 500;
		s.nGunReloadMs       = 15000;
		s.vecGunOffset       = CVector(0.0f, 1.5f, 0.0f);
		s.szGunLoopAudioWav[0] = '\0';
		s.szGunEndAudioWav[0] = '\0';
		s.bHasRwr            = false;
		s.bHasFlares         = false;
		s.nFlareSalvos       = 0;
		s.nFlareReloadMs     = 30000;
		s.nFlareCooldownMs   = 2200;
		s.szRwrLockWav[0]    = '\0';
		s.szRwrMissileWav[0] = '\0';
		s.szRwrVoiceLockWav[0] = '\0';
		s.szRwrVoiceMissileWav[0] = '\0';
		s.szFlareAudioWav[0] = '\0';

		// VFX, Audio & Chase Camera
		s.bHasJetExhaust     = false;
		s.nExhaustNozzles    = 0;
		s.fExhaustSpacingX   = 0.0f;
		s.vecExhaustOffset   = CVector(0.0f, 0.0f, 0.0f);
		s.fExhaustRadius     = 0.0f;
		s.fCruiseFlameLen    = 0.0f;
		s.fAbFlameLen        = 0.0f;
		s.fAbThreshold       = 1.0f;
		s.bHasJetAudio       = false;
		s.szCruiseAudioWav[0] = '\0';
		s.szAfterburnerAudioWav[0] = '\0';
		s.fVfxMaxSpeed       = 0.96f;
		s.fCamRollCoupling   = 0.09f;
		s.fCamFovMaxAdd      = 8.0f;
		s.fCamSpeedPullback  = 1.15f;
	}

	// 3. DODO (MI_DODO) - Light Land-Based Piston Trainer (Cessna 152/172 class)
	{
		CAircraftSpec &s = s_aAircraftSpecs[s_nNumAircraftSpecs];
		s = s_aAircraftSpecs[1]; // Start from SKIMMER piston baseline
		s_nNumAircraftSpecs++;
		strncpy(s.szName, "DODO", sizeof(s.szName) - 1);
		s.nModelId           = MI_DODO;
		s.fGroundSpoolRate   = 0.0065f;
		s.fGroundThrust      = 0.0032f;
		s.fRotateSpeed       = 0.36f;   // ~65 km/h
		s.fTakeoffSpeed      = 0.46f;   // ~83 km/h
		s.fRotatePitchMult   = 0.78f;
		s.fTaxiSpeedCutoff   = 0.14f;
		s.fTaxiWheelMult     = 0.18f;
		s.fMaxReverseSpeed   = 0.045f;
		s.fReverseWheelMult  = 0.35f;
		s.fLowSpeedSteerDeg  = 20.0f;
		s.fHighSpeedSteerDeg = 2.0f;
		s.fSteerTaperStart   = 0.08f;
		s.fSteerTaperEnd     = 0.36f;
		s.fSurfaceYawMult    = 1.25f;
		s.bDisableHandbrake  = true;
		s.bTwoStageTakeoff   = true;
		s.fMaxAirSpeed       = 1.04f;   // ~187 km/h
		s.fThrustAccel       = 0.0038f;
		s.fCruiseSpeed       = 0.46f;   // ~83 km/h
		s.fStallSpeed        = 0.30f;   // ~54 km/h
		s.fRollRate          = 0.0120f; // ~34.4 deg/s steady trainer roll
		s.fPitchRate         = 0.0112f; // ~32.1 deg/s steady climb-capable pitch
		s.fYawRate           = 0.0036f;
		s.fRollDamping       = 0.74f;
		s.fPitchDamping      = 0.76f;
		s.fYawDamping        = 0.76f;
		s.fVelAlignRate      = 0.125f;
		s.fInducedDrag       = 0.0065f;
		s.fClimbPenalty      = 0.0012f;
		s.fAirbrakeQuad      = 0.0055f;
		s.fAirbrakeBase      = 0.0018f;
		s.fIdleThrottle      = 0.18f;   // ~79.4 km/h gentle landing idle
		s.fIdleDecay         = 0.0090f;
		s.fVfxMaxSpeed       = 1.04f;
	}

	// 4. F18 (MI_F18) - F/A-18 Hornet Twin-Engine Carrier Multirole Fighter
	{
		CAircraftSpec &s = s_aAircraftSpecs[s_nNumAircraftSpecs];
		s = s_aAircraftSpecs[0]; // Start from FIGHTER (F-16) benchmark
		s_nNumAircraftSpecs++;
		strncpy(s.szName, "F18", sizeof(s.szName) - 1);
		s.nModelId           = MI_F18;
		s.fExplosionDamageScale = 0.18f;
		// Carrier takeoff & low-speed envelope
		s.fGroundThrust      = 0.0064f;
		s.fRotateSpeed       = 0.50f;   // ~90 km/h
		s.fTakeoffSpeed      = 0.84f;   // ~151 km/h
		s.fLowSpeedSteerDeg  = 36.0f;
		s.fGearGroundZ       = -2.138f; // Verified F/A-18 DFF visual tire bottom Z

		// High-AoA pointing, tightest sustained radius & lowest stall edge
		s.fMaxAirSpeed       = 2.32f;   // ~418 km/h
		s.fThrustAccel       = 0.0108f;
		s.fCruiseSpeed       = 0.84f;   // ~151 km/h
		s.fStallSpeed        = 0.52f;   // ~94 km/h
		s.fRollRate          = 0.031f;  // ~89 deg/s
		s.fPitchRate         = 0.0185f; // ~53.0 deg/s
		s.fYawRate           = 0.0050f; // ~14.3 deg/s
		s.fRollDamping       = 0.84f;
		s.fPitchDamping      = 0.81f;
		s.fYawDamping        = 0.85f;
		s.fVelAlignRate      = 0.043f;
		s.fInducedDrag       = 0.0056f;
		s.fClimbPenalty      = 0.0020f;
		s.fAirbrakeQuad      = 0.0036f;

		// Outer underwing missile pylons & upper-nose Vulcan cannon (CAR_WING_LR / CAR_WING_RR)
		s.bIndependentMissiles = true;
		s.aPylonOffsets[0]   = CVector(-4.18f, -3.00f, -0.88f);
		s.aPylonOffsets[1]   = CVector( 4.09f, -3.08f, -0.88f);
		s.fMissileSpeed      = 5.45f;
		s.fSeekerFovDeg      = 56.0f;
		s.fMissileMaxTurnRate= 64.0f;
		s.fLockRange         = 1550.0f;
		s.fDetectRange       = 2400.0f;
		s.fLockConeDeg       = 22.0f;
		s.vecGunOffset       = CVector(0.04f, 5.25f, 0.27f);

		// Twin side-by-side afterburner nozzles
		s.nExhaustNozzles    = 2;
		s.fExhaustSpacingX   = 0.530f;
		s.vecExhaustOffset   = CVector(-0.085f, -8.18f, -0.71f);
		s.fExhaustRadius     = 0.23f;
		s.fCruiseFlameLen    = 0.58f;
		s.fAbFlameLen        = 3.20f;
		s.fVfxMaxSpeed       = 2.32f;
		s.fCamSpeedPullback  = 2.35f;
	}

	// 5. SU27 (MI_SU27) - Sukhoi Su-27 Flanker Twin-Engine Air Superiority Fighter (AL-31F)
	{
		CAircraftSpec &s = s_aAircraftSpecs[s_nNumAircraftSpecs];
		s = s_aAircraftSpecs[0]; // Start from FIGHTER benchmark
		s_nNumAircraftSpecs++;
		strncpy(s.szName, "SU27", sizeof(s.szName) - 1);
		s.nModelId           = MI_SU27;
		s.fExplosionDamageScale = 0.16f;
		s.fGroundThrust      = 0.0058f;
		s.fRotateSpeed       = 0.54f;   // ~97 km/h
		s.fTakeoffSpeed      = 0.88f;   // ~158 km/h
		s.fLowSpeedSteerDeg  = 34.0f;
		s.fGearGroundZ       = -2.114f; // Verified Su-27 DFF visual tire bottom Z

		s.fMaxAirSpeed       = 2.60f;   // ~468 km/h fastest Mach 2.35 air superiority speed
		s.fThrustAccel       = 0.0118f; // Twin AL-31F afterburning thrust
		s.fCruiseSpeed       = 0.86f;   // ~155 km/h full-authority Flanker LERX handling
		s.fStallSpeed        = 0.54f;   // ~97 km/h high-alpha edge without TVC
		s.fRollRate          = 0.028f;  // ~80 deg/s weighted heavy-fighter roll
		s.fPitchRate         = 0.0188f; // ~53.9 deg/s high-alpha LERX pitch
		s.fYawRate           = 0.0046f; // ~13.2 deg/s twin-fin rudder authority
		s.fRollDamping       = 0.85f;
		s.fPitchDamping      = 0.82f;
		s.fYawDamping        = 0.86f;
		s.fVelAlignRate      = 0.040f;  // Signature Flanker ~28 deg nose pointing
		s.fInducedDrag       = 0.0054f;
		s.fClimbPenalty      = 0.0018f;

		s.bIndependentMissiles = true;
		s.aPylonOffsets[0]   = CVector(-3.47f, -2.36f, -0.44f);
		s.aPylonOffsets[1]   = CVector( 3.48f, -2.50f, -0.44f);
		s.fMissileSpeed      = 5.85f;
		s.fMissileAccel      = 0.340f;
		s.fSeekerFovDeg      = 54.0f;
		s.fMissileMaxTurnRate= 56.0f;
		s.nMissileReloadMs   = 3900;
		s.fLockRange         = 1850.0f;
		s.fDetectRange       = 2800.0f;
		s.fLockConeDeg       = 19.0f;
		s.nGunFireIntervalMs = 45;      // 30mm GSh-30-1 heavy cannon
		s.fGunRange          = 330.0f;
		s.fGunDamage         = 215.0f;
		s.nGunMaxAmmo        = 240;
		s.nGunReloadMs       = 14000;
		s.vecGunOffset       = CVector(0.58f, 5.78f, 0.25f);

		s.nExhaustNozzles    = 2;
		s.fExhaustSpacingX   = 1.158f;
		s.vecExhaustOffset   = CVector(-0.012f, -7.44f, -0.34f);
		s.fExhaustRadius     = 0.42f;
		s.fCruiseFlameLen    = 0.85f;
		s.fAbFlameLen        = 4.60f;
		s.fVfxMaxSpeed       = 2.60f;
		s.fCamSpeedPullback  = 2.40f;
	}

	// 6. MIG29 (MI_MIG29) - Mikoyan MiG-29 Fulcrum Twin-Engine Frontline Fighter (RD-33)
	{
		CAircraftSpec &s = s_aAircraftSpecs[s_nNumAircraftSpecs];
		s = s_aAircraftSpecs[0]; // Start from FIGHTER benchmark
		s_nNumAircraftSpecs++;
		strncpy(s.szName, "MIG29", sizeof(s.szName) - 1);
		s.nModelId           = MI_MIG29;
		s.fGroundThrust      = 0.0066f; // Fastest short-field twin RD-33 scramble thrust
		s.fRotateSpeed       = 0.48f;   // ~86 km/h
		s.fTakeoffSpeed      = 0.80f;   // ~144 km/h
		s.fLowSpeedSteerDeg  = 35.0f;
		s.fGearGroundZ       = -2.187f; // Verified MiG-29 DFF visual tire bottom Z

		s.fMaxAirSpeed       = 2.52f;   // ~454 km/h Mach 2.25 frontline interceptor speed
		s.fThrustAccel       = 0.0124f; // Punchiest twin RD-33 acceleration & vertical climb
		s.fCruiseSpeed       = 0.85f;   // ~153 km/h responsive cornering
		s.fStallSpeed        = 0.54f;   // ~97 km/h forgiving LERX low-speed handling
		s.fRollRate          = 0.034f;  // ~97.4 deg/s nimble compact-span roll
		s.fPitchRate         = 0.0182f; // ~52.1 deg/s agile cornering pitch
		s.fYawRate           = 0.0046f; // ~13.2 deg/s twin-fin rudder authority
		s.fRollDamping       = 0.84f;
		s.fPitchDamping      = 0.81f;
		s.fYawDamping        = 0.85f;
		s.fVelAlignRate      = 0.047f;
		s.fInducedDrag       = 0.0049f;
		s.fClimbPenalty      = 0.0018f;
		s.fIdleThrottle      = 0.15f;   // ~175.7 km/h level idle cruise

		s.bIndependentMissiles = true;
		s.aPylonOffsets[0]   = CVector(-3.52f, -2.35f, -0.86f);
		s.aPylonOffsets[1]   = CVector( 3.52f, -2.29f, -0.91f);
		s.fMissileSpeed      = 5.40f;
		s.fMissileAccel      = 0.330f;
		s.fSeekerFovDeg      = 60.0f;
		s.fMissileMaxTurnRate= 66.0f;
		s.nMissileReloadMs   = 3900;
		s.fLockRange         = 1450.0f;
		s.fDetectRange       = 2300.0f;
		s.fLockConeDeg       = 24.0f;
		s.nGunFireIntervalMs = 45;      // 30mm GSh-30-1 heavy cannon
		s.fGunRange          = 330.0f;
		s.fGunDamage         = 215.0f;
		s.nGunMaxAmmo        = 180;
		s.nGunReloadMs       = 13000;
		s.vecGunOffset       = CVector(-0.68f, 4.05f, -0.12f); // Port LERX leading-edge 30mm GSh-30-1 cannon

		s.nExhaustNozzles    = 2;
		s.fExhaustSpacingX   = 0.833f;
		s.vecExhaustOffset   = CVector(0.010f, -6.58f, -0.792f);
		s.fExhaustRadius     = 0.39f;
		s.fCruiseFlameLen    = 0.72f;
		s.fAbFlameLen        = 3.85f;
		s.fVfxMaxSpeed       = 2.52f;
		s.fCamSpeedPullback  = 2.25f;
	}

	// 7. SHAMAL (MI_SHAMAL) - Twin-Engine Business / Regional Jet (Civil, Unarmed)
	{
		CAircraftSpec &s = s_aAircraftSpecs[s_nNumAircraftSpecs];
		s = s_aAircraftSpecs[0]; // Start from FIGHTER benchmark, disable all combat/afterburner systems
		s_nNumAircraftSpecs++;
		strncpy(s.szName, "SHAMAL", sizeof(s.szName) - 1);
		s.nModelId           = MI_SHAMAL;
		s.bIsJet             = true;
		s.bInstantEntry      = false;  // Civil jet boards via left airstair cabin door
		s.fExplosionDamageScale = 0.35f;

		s.fGroundSpoolRate   = 0.009f; // High-bypass turbofan spool-up
		s.fGroundThrust      = 0.0044f;
		s.fRotateSpeed       = 0.55f;  // ~99 km/h smooth nose rotation
		s.fTakeoffSpeed      = 0.78f;  // ~140 km/h wing liftoff
		s.fRotatePitchMult   = 0.78f;
		s.fLowSpeedSteerDeg  = 34.0f;
		s.fHighSpeedSteerDeg = 2.0f;
		s.fGearGroundZ       = 0.0f; // Shamal has genuine wheel_*_dummy frames

		s.fMaxAirSpeed       = 1.95f;  // ~351 km/h civil Mach 0.78 cruise
		s.fThrustAccel       = 0.0072f; // 0.90 G_VC civil twin-turbofan thrust (non-afterburning)
		s.fCruiseSpeed       = 0.78f;
		s.fStallSpeed        = 0.46f;  // ~83 km/h forgiving stall margin well below V_LOF
		s.fRollRate          = 0.016f; // ~46 deg/s business jet bank
		s.fPitchRate         = 0.0118f;// ~34 deg/s steady pitch authority
		s.fYawRate           = 0.0030f;
		s.fRollDamping       = 0.87f;  // Heavy civil jet roll inertia
		s.fPitchDamping      = 0.85f;  // Heavy civil jet pitch inertia
		s.fYawDamping        = 0.88f;
		s.fVelAlignRate      = 0.056f;
		s.fInducedDrag       = 0.0070f;
		s.fClimbPenalty      = 0.0040f;// Shallow business jet climb (~37 deg max sustained climb)
		s.fAirbrakeQuad      = 0.0036f;
		s.fAirbrakeBase      = 0.0011f;
		s.fIdleThrottle      = 0.10f;  // ~111 km/h approach idle below V_LOF for natural touchdown
		s.fMaxAltitude       = 3600.0f;

		// No radar, FCS missiles, gun, RWR, flares, or afterburner flame
		s.bHasMissiles       = false;
		s.bIndependentMissiles = false;
		s.nPylonCount        = 0;
		s.fMissileSpeed      = 0.0f;
		s.fMissileAccel      = 0.0f;
		s.fSeekerFovDeg      = 0.0f;
		s.fMissileMaxTurnRate = 0.0f;
		s.fLockRange         = 0.0f;
		s.fDetectRange       = 0.0f;
		s.fLockConeDeg       = 0.0f;
		s.bHasGun            = false;
		s.nGunMaxAmmo        = 0;
		s.szGunLoopAudioWav[0] = '\0';
		s.szGunEndAudioWav[0] = '\0';
		s.bHasRwr            = false;
		s.bHasFlares         = false;
		s.nFlareSalvos       = 0;
		s.szRwrLockWav[0]    = '\0';
		s.szRwrMissileWav[0] = '\0';
		s.szRwrVoiceLockWav[0] = '\0';
		s.szRwrVoiceMissileWav[0] = '\0';
		s.szFlareAudioWav[0] = '\0';

		s.bHasJetExhaust     = false;
		s.nExhaustNozzles    = 0;
		s.bHasJetAudio       = true;
		memset(s.szCruiseAudioWav, 0, sizeof(s.szCruiseAudioWav));
		strncpy(s.szCruiseAudioWav, "audio/shamal_turbofan_cruise.wav", sizeof(s.szCruiseAudioWav) - 1);
		memset(s.szAfterburnerAudioWav, 0, sizeof(s.szAfterburnerAudioWav));
		strncpy(s.szAfterburnerAudioWav, "audio/shamal_turbofan_takeoff.wav", sizeof(s.szAfterburnerAudioWav) - 1);
		s.fAbThreshold       = 0.72f;
		s.fVfxMaxSpeed       = 1.95f;
		s.fCamRollCoupling   = 0.06f;
		s.fCamFovMaxAdd      = 11.0f;
		s.fCamSpeedPullback  = 1.65f;
	}

	// 8. SU25 (MI_SU25) - Sukhoi Su-25 Frogfoot CAS Attack Jet
	{
		CAircraftSpec &s = s_aAircraftSpecs[s_nNumAircraftSpecs++];
		s = s_aAircraftSpecs[0];
		memset(s.szName, 0, sizeof(s.szName));
		strncpy(s.szName, "SU25", sizeof(s.szName) - 1);
		s.nModelId = MI_SU25;
		s.fExplosionDamageScale = 0.12f; // "Flying Tank" armored titanium bathtub
		s.fGroundSpoolRate   = 0.0115f;
		s.fGroundThrust      = 0.0056f;
		s.fRotateSpeed       = 0.46f;
		s.fTakeoffSpeed      = 0.72f;
		s.fRotatePitchMult   = 0.86f;
		s.fLowSpeedSteerDeg  = 35.0f;
		s.fGearGroundZ       = -2.200f; // Verified Su-25 DFF visual tire bottom Z
		s.fMaxAirSpeed       = 2.08f;
		s.fThrustAccel       = 0.0088f;
		s.fCruiseSpeed       = 0.72f;
		s.fStallSpeed        = 0.45f;
		s.fRollRate          = 0.0295f;
		s.fPitchRate         = 0.0174f;
		s.fYawRate           = 0.0046f;
		s.fRollDamping       = 0.83f;
		s.fPitchDamping      = 0.81f;
		s.fYawDamping        = 0.85f;
		s.fVelAlignRate      = 0.056f;
		s.fInducedDrag       = 0.0052f;
		s.fClimbPenalty      = 0.0026f;
		s.fAirbrakeQuad      = 0.0055f;
		s.fAirbrakeBase      = 0.0014f;
		s.fIdleThrottle      = 0.12f;
		s.fIdleDecay         = 0.0065f;
		s.fMaxAltitude       = 3200.0f;

		s.bHasMissiles       = false;
		s.nPylonCount        = 0;
		s.bHasRockets        = true;
		s.nRocketCapacity    = 48;
		s.nRocketIntervalMs  = 75;
		s.nRocketReloadMs    = 12000;
		s.fRocketSpeed       = 4.20f;
		s.fRocketAccel       = 0.25f;
		s.fRocketSpread      = 0.014f;
		s.vecRocketPodOffset = CVector(3.15f, -1.34f, -0.72f);
		s.nRocketStations    = 6;
		s.aRocketStations[0] = CVector(-1.906f, -1.18f, -0.645f); // pod_in_l_in muzzle
		s.aRocketStations[1] = CVector( 1.764f, -1.24f, -0.629f); // pod_in_r_in muzzle
		s.aRocketStations[2] = CVector(-2.873f, -1.37f, -0.664f); // pod_in_l_out muzzle
		s.aRocketStations[3] = CVector( 2.726f, -1.35f, -0.635f); // pod_in_r_out muzzle
		s.aRocketStations[4] = CVector(-3.801f, -1.37f, -0.903f); // pod_mid_l muzzle
		s.aRocketStations[5] = CVector( 3.697f, -1.37f, -0.903f); // pod_mid_r muzzle

		s.bHasGun            = true;
		s.nGunFireIntervalMs = 28;
		s.nGunWeaponType     = WEAPONTYPE_HELICANNON;
		s.fGunRange          = 420.0f;
		s.fGunDamage         = 210.0f;
		s.nGunMaxAmmo        = 250;
		s.nGunReloadMs       = 15000;
		s.vecGunOffset       = CVector(-0.25f, 3.66f, -0.66f); // Port lower chin GSh-30-2 muzzle
		memset(s.szGunLoopAudioWav, 0, sizeof(s.szGunLoopAudioWav));
		strncpy(s.szGunLoopAudioWav, "audio/su25_gsh302_loop.wav", sizeof(s.szGunLoopAudioWav) - 1);
		memset(s.szGunEndAudioWav, 0, sizeof(s.szGunEndAudioWav));
		strncpy(s.szGunEndAudioWav, "audio/su25_gsh302_end.wav", sizeof(s.szGunEndAudioWav) - 1);

		s.bHasRwr            = true;
		s.bHasFlares         = true;
		s.nFlareSalvos       = 7;
		s.nFlareReloadMs     = 30000;
		s.nFlareCooldownMs   = 1800;

		s.bHasJetExhaust     = true;
		s.nExhaustNozzles    = 2;
		s.fExhaustSpacingX   = 0.799f;
		s.vecExhaustOffset   = CVector(-0.065f, -6.42f, -0.802f); // Calibrated to both R-95Sh circular nozzle rims
		s.fExhaustRadius     = 0.27f;
		s.fCruiseFlameLen    = 0.45f;
		s.fAbFlameLen        = 0.60f;
		s.fAbThreshold       = 0.72f;
		s.bHasJetAudio       = true;
		memset(s.szCruiseAudioWav, 0, sizeof(s.szCruiseAudioWav));
		strncpy(s.szCruiseAudioWav, "audio/su25_engine_cruise.wav", sizeof(s.szCruiseAudioWav) - 1);
		memset(s.szAfterburnerAudioWav, 0, sizeof(s.szAfterburnerAudioWav));
		strncpy(s.szAfterburnerAudioWav, "audio/su25_engine_mil.wav", sizeof(s.szAfterburnerAudioWav) - 1);
		s.fVfxMaxSpeed       = 2.08f;
		s.fCamRollCoupling   = 0.14f;
		s.fCamFovMaxAdd      = 14.0f;
		s.fCamSpeedPullback  = 2.05f;
	}
	// 9. F5F (MI_F5F) - Northrop F-5F Tiger II Unarmed Trainer/Aggressor (with RWR & Flares)
	{
		CAircraftSpec &s = s_aAircraftSpecs[s_nNumAircraftSpecs++];
		s = s_aAircraftSpecs[0];
		memset(s.szName, 0, sizeof(s.szName));
		strncpy(s.szName, "F5F", sizeof(s.szName) - 1);
		s.nModelId = MI_F5F;
		s.bInstantEntry      = true;
		s.fExplosionDamageScale = 0.24f;
		s.fGroundSpoolRate   = 0.0125f;
		s.fGroundThrust      = 0.0056f;
		s.fRotateSpeed       = 0.54f;
		s.fTakeoffSpeed      = 0.88f;
		s.fRotatePitchMult   = 0.86f;
		s.fLowSpeedSteerDeg  = 34.0f;
		s.fGearGroundZ       = -2.140f;
		s.fMaxAirSpeed       = 2.20f;
		s.fThrustAccel       = 0.0099f;
		s.fCruiseSpeed       = 0.86f;
		s.fStallSpeed        = 0.58f;
		s.fRollRate          = 0.0400f;
		s.fPitchRate         = 0.0176f;
		s.fYawRate           = 0.0044f;
		s.fRollDamping       = 0.78f;
		s.fPitchDamping      = 0.78f;
		s.fYawDamping        = 0.84f;
		s.fVelAlignRate      = 0.058f;
		s.fInducedDrag       = 0.0049f;
		s.fClimbPenalty      = 0.0025f;
		s.fAirbrakeQuad      = 0.0034f;
		s.fAirbrakeBase      = 0.0010f;
		s.fIdleThrottle      = 0.14f;
		s.fIdleDecay         = 0.0065f;
		s.fMaxAltitude       = 4400.0f;

		s.bHasMissiles       = false;
		s.nPylonCount        = 0;
		s.fMissileSpeed      = 0.0f;
		s.fMissileAccel      = 0.0f;
		s.fSeekerFovDeg      = 0.0f;
		s.fMissileMaxTurnRate = 0.0f;
		s.fLockRange         = 0.0f;
		s.fDetectRange       = 0.0f;
		s.fLockConeDeg       = 0.0f;
		s.bHasGun            = false;
		s.nGunMaxAmmo        = 0;
		s.bHasRockets        = false;
		s.nRocketStations    = 0;

		s.bHasRwr            = true;
		s.bHasFlares         = true;
		s.nFlareSalvos       = 3;
		s.nFlareReloadMs     = 30000;
		s.nFlareCooldownMs   = 2000;

		s.bHasJetExhaust     = true;
		s.nExhaustNozzles    = 2;
		s.fExhaustSpacingX   = 0.273f;
		s.vecExhaustOffset   = CVector(0.011f, -6.31f, -0.311f);
		s.fExhaustRadius     = 0.20f;
		s.fCruiseFlameLen    = 0.55f;
		s.fAbFlameLen        = 3.10f;
		s.fAbThreshold       = 0.65f;
		s.bHasJetAudio       = true;
		memset(s.szCruiseAudioWav, 0, sizeof(s.szCruiseAudioWav));
		strncpy(s.szCruiseAudioWav, "audio/jet_cruise.wav", sizeof(s.szCruiseAudioWav) - 1);
		memset(s.szAfterburnerAudioWav, 0, sizeof(s.szAfterburnerAudioWav));
		strncpy(s.szAfterburnerAudioWav, "audio/jet_afterburner.wav", sizeof(s.szAfterburnerAudioWav) - 1);
		s.fVfxMaxSpeed       = 2.20f;
		s.fCamRollCoupling   = 0.20f;
		s.fCamFovMaxAdd      = 16.0f;
		s.fCamSpeedPullback  = 2.05f;
	}
	// 10. F15E (MI_F15E) - McDonnell Douglas F-15E Strike Eagle (Twin F100-PW-229 BVR Strike Fighter)
	{
		CAircraftSpec &s = s_aAircraftSpecs[s_nNumAircraftSpecs++];
		s = s_aAircraftSpecs[0];
		memset(s.szName, 0, sizeof(s.szName));
		strncpy(s.szName, "F15E", sizeof(s.szName) - 1);
		s.nModelId = MI_F15E;
		s.bInstantEntry      = true;
		s.fExplosionDamageScale = 0.16f;
		s.fGroundSpoolRate   = 0.013f;
		s.fGroundThrust      = 0.0063f;
		s.fRotateSpeed       = 0.60f;
		s.fTakeoffSpeed      = 0.98f;
		s.fRotatePitchMult   = 0.84f;
		s.fLowSpeedSteerDeg  = 32.0f;
		s.fGearGroundZ       = -3.052f;
		s.fMaxAirSpeed       = 2.66f;
		s.fThrustAccel       = 0.0128f;
		s.fCruiseSpeed       = 0.96f;
		s.fStallSpeed        = 0.64f;
		s.fRollRate          = 0.0305f;
		s.fPitchRate         = 0.0162f;
		s.fYawRate           = 0.0044f;
		s.fRollDamping       = 0.85f;
		s.fPitchDamping      = 0.83f;
		s.fYawDamping        = 0.86f;
		s.fVelAlignRate      = 0.056f;
		s.fInducedDrag       = 0.0044f;
		s.fClimbPenalty      = 0.0017f;
		s.fAirbrakeQuad      = 0.0038f;
		s.fAirbrakeBase      = 0.0011f;
		s.fIdleThrottle      = 0.13f;
		s.fIdleDecay         = 0.0062f;
		s.fMaxAltitude       = 5000.0f;

		s.bHasMissiles       = true;
		s.bIndependentMissiles = true;
		s.nPylonCount        = 2;
		s.aPylonNodes[0]     = 14;
		s.aPylonNodes[1]     = 10;
		s.aPylonOffsets[0]   = CVector(-3.63f, -2.68f, -0.83f);
		s.aPylonOffsets[1]   = CVector(3.63f, -2.68f, -0.83f);
		s.fMissileSpeed      = 6.00f;
		s.fMissileAccel      = 0.350f;
		s.fSeekerFovDeg      = 54.0f;
		s.fMissileMaxTurnRate = 52.0f;
		s.nMissileReloadMs   = 3800;
		s.fLockRange         = 1950.0f;
		s.fDetectRange       = 2900.0f;
		s.fLockConeDeg       = 20.0f;
		s.bHasGun            = true;
		s.nGunFireIntervalMs = 30;
		s.nGunWeaponType     = 35;
		s.fGunRange          = 320.0f;
		s.fGunDamage         = 135.0f;
		s.nGunMaxAmmo        = 510;
		s.nGunReloadMs       = 15000;
		s.vecGunOffset       = CVector(1.75f, 2.20f, -0.20f);
		memset(s.szGunLoopAudioWav, 0, sizeof(s.szGunLoopAudioWav));
		strncpy(s.szGunLoopAudioWav, "audio/jet_vulcan_loop.wav", sizeof(s.szGunLoopAudioWav) - 1);
		memset(s.szGunEndAudioWav, 0, sizeof(s.szGunEndAudioWav));
		strncpy(s.szGunEndAudioWav, "audio/jet_vulcan_end.wav", sizeof(s.szGunEndAudioWav) - 1);
		s.bHasRwr            = true;
		s.bHasFlares         = true;
		s.nFlareSalvos       = 5;
		s.nFlareReloadMs     = 30000;
		s.nFlareCooldownMs   = 2000;

		s.bHasJetExhaust     = true;
		s.nExhaustNozzles    = 2;
		s.fExhaustSpacingX   = 0.753f;
		s.vecExhaustOffset   = CVector(0.000f, -8.37f, -0.668f);
		s.fExhaustRadius     = 0.40f;
		s.fCruiseFlameLen    = 0.85f;
		s.fAbFlameLen        = 4.90f;
		s.fAbThreshold       = 0.65f;
		s.bHasJetAudio       = true;
		memset(s.szCruiseAudioWav, 0, sizeof(s.szCruiseAudioWav));
		strncpy(s.szCruiseAudioWav, "audio/jet_cruise.wav", sizeof(s.szCruiseAudioWav) - 1);
		memset(s.szAfterburnerAudioWav, 0, sizeof(s.szAfterburnerAudioWav));
		strncpy(s.szAfterburnerAudioWav, "audio/jet_afterburner.wav", sizeof(s.szAfterburnerAudioWav) - 1);
		s.fVfxMaxSpeed       = 2.66f;
		s.fCamRollCoupling   = 0.16f;
		s.fCamFovMaxAdd      = 19.0f;
		s.fCamSpeedPullback  = 2.65f;
	}
	// 11. A6E (MI_A6E) - Grumman A-6E Intruder Heavy Carrier-Based Attack Jet (Pure Flight + RWR/Flares)
	{
		CAircraftSpec &s = s_aAircraftSpecs[s_nNumAircraftSpecs++];
		s = s_aAircraftSpecs[0];
		memset(s.szName, 0, sizeof(s.szName));
		strncpy(s.szName, "A6E", sizeof(s.szName) - 1);
		s.nModelId = MI_A6E;
		s.bInstantEntry      = true;
		s.fExplosionDamageScale = 0.15f;
		s.fGroundSpoolRate   = 0.0100f;
		s.fGroundThrust      = 0.0050f;
		s.fRotateSpeed       = 0.48f;
		s.fTakeoffSpeed      = 0.76f;
		s.fRotatePitchMult   = 0.80f;
		s.fLowSpeedSteerDeg  = 36.0f;
		s.fGearGroundZ       = -1.740f;
		s.fMaxAirSpeed       = 2.14f;
		s.fThrustAccel       = 0.0082f;
		s.fCruiseSpeed       = 0.78f;
		s.fStallSpeed        = 0.46f;
		s.fRollRate          = 0.0215f;
		s.fPitchRate         = 0.0142f;
		s.fYawRate           = 0.0038f;
		s.fRollDamping       = 0.87f;
		s.fPitchDamping      = 0.85f;
		s.fYawDamping        = 0.88f;
		s.fVelAlignRate      = 0.060f;
		s.fInducedDrag       = 0.0062f;
		s.fClimbPenalty      = 0.0031f;
		s.fAirbrakeQuad      = 0.0060f;
		s.fAirbrakeBase      = 0.0016f;
		s.fIdleThrottle      = 0.13f;
		s.fIdleDecay         = 0.0068f;
		s.fMaxAltitude       = 3600.0f;

		s.bHasMissiles       = false;
		s.nPylonCount        = 0;
		s.fMissileSpeed      = 0.0f;
		s.fMissileAccel      = 0.0f;
		s.fSeekerFovDeg      = 0.0f;
		s.fMissileMaxTurnRate = 0.0f;
		s.fLockRange         = 0.0f;
		s.fDetectRange       = 0.0f;
		s.fLockConeDeg       = 0.0f;
		s.bHasGun            = false;
		s.nGunMaxAmmo        = 0;
		s.bHasRockets        = false;
		s.nRocketStations    = 0;

		s.bHasRwr            = true;
		s.bHasFlares         = true;
		s.nFlareSalvos       = 6;
		s.nFlareReloadMs     = 30000;
		s.nFlareCooldownMs   = 1800;

		s.bHasJetExhaust     = true;
		s.nExhaustNozzles    = 2;
		s.fExhaustSpacingX   = 1.035f;
		s.vecExhaustOffset   = CVector(0.000f, -3.96f, -0.007f);
		s.fExhaustRadius     = 0.23f;
		s.fCruiseFlameLen    = 0.42f;
		s.fAbFlameLen        = 0.58f;
		s.fAbThreshold       = 0.75f;
		s.bHasJetAudio       = true;
		memset(s.szCruiseAudioWav, 0, sizeof(s.szCruiseAudioWav));
		strncpy(s.szCruiseAudioWav, "audio/su25_engine_cruise.wav", sizeof(s.szCruiseAudioWav) - 1);
		memset(s.szAfterburnerAudioWav, 0, sizeof(s.szAfterburnerAudioWav));
		strncpy(s.szAfterburnerAudioWav, "audio/su25_engine_mil.wav", sizeof(s.szAfterburnerAudioWav) - 1);
		s.fVfxMaxSpeed       = 2.14f;
		s.fCamRollCoupling   = 0.12f;
		s.fCamFovMaxAdd      = 12.0f;
		s.fCamSpeedPullback  = 2.25f;
	}
}

static int16
ResolveAircraftModelIdByName(const char *name)
{
	if(!name || !name[0])
		return -1;
	if(CGeneral::faststricmp(name, "FIGHTER") == 0)
		return MI_FIGHTER;
	if(CGeneral::faststricmp(name, "F18") == 0)
		return MI_F18;
	if(CGeneral::faststricmp(name, "SU27") == 0)
		return MI_SU27;
	if(CGeneral::faststricmp(name, "MIG29") == 0)
		return MI_MIG29;
	if(CGeneral::faststricmp(name, "SHAMAL") == 0)
		return MI_SHAMAL;
	if(CGeneral::faststricmp(name, "SU25") == 0)
		return MI_SU25;
	if(CGeneral::faststricmp(name, "F5F") == 0)
		return MI_F5F;
	if(CGeneral::faststricmp(name, "F15E") == 0)
		return MI_F15E;
	if(CGeneral::faststricmp(name, "A6E") == 0)
		return MI_A6E;
	if(CGeneral::faststricmp(name, "SKIMMER") == 0)
		return MI_SKIMMER;
	if(CGeneral::faststricmp(name, "DODO") == 0)
		return MI_DODO;

	int resolvedId = -1;
	if(CModelInfo::GetModelInfo(name, &resolvedId) != nil && resolvedId >= 0)
		return (int16)resolvedId;
	return -1;
}

static CAircraftSpec *
FindOrAddAircraftSpecByName(const char *name)
{
	for(int32 i = 0; i < s_nNumAircraftSpecs; i++){
		if(CGeneral::faststricmp(s_aAircraftSpecs[i].szName, name) == 0)
			return &s_aAircraftSpecs[i];
	}
	if(s_nNumAircraftSpecs >= MAX_AIRCRAFT_SPECS)
		return nil;

	CAircraftSpec &s = s_aAircraftSpecs[s_nNumAircraftSpecs++];
	s = s_aAircraftSpecs[0]; // Default to FIGHTER template until 'inherit' or fields override it
	s.fGearGroundZ = 0.0f;   // Require each aircraft section to declare its own DFF tire contact height
	memset(s.szName, 0, sizeof(s.szName));
	strncpy(s.szName, name, sizeof(s.szName) - 1);
	s.nModelId = ResolveAircraftModelIdByName(name);
	return &s;
}

static void
ApplyAircraftSpecKeyValue(CAircraftSpec *s, const char *key, const char *val)
{
	if(!s || !key[0] || !val[0])
		return;

	if(CGeneral::faststricmp(key, "inherit") == 0){
		for(int32 i = 0; i < s_nNumAircraftSpecs; i++){
			if(CGeneral::faststricmp(s_aAircraftSpecs[i].szName, val) == 0 && &s_aAircraftSpecs[i] != s){
				char savedName[24];
				int16 savedModelId = s->nModelId;
				memcpy(savedName, s->szName, sizeof(savedName));
				*s = s_aAircraftSpecs[i];
				memcpy(s->szName, savedName, sizeof(savedName));
				s->nModelId = savedModelId;
				s->fGearGroundZ = 0.0f; // Never inherit another model's calibrated DFF gear height
				break;
			}
		}
		return;
	}
	if(CGeneral::faststricmp(key, "model") == 0){
		int16 id = ResolveAircraftModelIdByName(val);
		if(id >= 0)
			s->nModelId = id;
		return;
	}
	if(CGeneral::faststricmp(key, "modelId") == 0){
		int id = atoi(val);
		if(id >= 0)
			s->nModelId = (int16)id;
		return;
	}

	float fVal = (float)atof(val);
	bool bVal = (atoi(val) != 0 || CGeneral::faststricmp(val, "true") == 0 || CGeneral::faststricmp(val, "yes") == 0);

	if(CGeneral::faststricmp(key, "bIsJet") == 0) s->bIsJet = bVal;
	else if(CGeneral::faststricmp(key, "bInstantEntry") == 0) s->bInstantEntry = bVal;
	else if(CGeneral::faststricmp(key, "fExplosionDamageScale") == 0) s->fExplosionDamageScale = Clamp(fVal, 0.0f, 10.0f);
	else if(CGeneral::faststricmp(key, "fGroundSpoolRate") == 0) s->fGroundSpoolRate = fVal;
	else if(CGeneral::faststricmp(key, "fGroundThrust") == 0) s->fGroundThrust = fVal;
	else if(CGeneral::faststricmp(key, "fRotateSpeed") == 0) s->fRotateSpeed = fVal;
	else if(CGeneral::faststricmp(key, "fTakeoffSpeed") == 0) s->fTakeoffSpeed = fVal;
	else if(CGeneral::faststricmp(key, "fRotatePitchMult") == 0) s->fRotatePitchMult = fVal;
	else if(CGeneral::faststricmp(key, "fTaxiSpeedCutoff") == 0) s->fTaxiSpeedCutoff = fVal;
	else if(CGeneral::faststricmp(key, "fTaxiWheelMult") == 0) s->fTaxiWheelMult = fVal;
	else if(CGeneral::faststricmp(key, "fMaxReverseSpeed") == 0) s->fMaxReverseSpeed = fVal;
	else if(CGeneral::faststricmp(key, "fReverseWheelMult") == 0) s->fReverseWheelMult = fVal;
	else if(CGeneral::faststricmp(key, "fLowSpeedSteerDeg") == 0) s->fLowSpeedSteerDeg = fVal;
	else if(CGeneral::faststricmp(key, "fHighSpeedSteerDeg") == 0) s->fHighSpeedSteerDeg = fVal;
	else if(CGeneral::faststricmp(key, "fSteerTaperStart") == 0) s->fSteerTaperStart = fVal;
	else if(CGeneral::faststricmp(key, "fSteerTaperEnd") == 0) s->fSteerTaperEnd = fVal;
	else if(CGeneral::faststricmp(key, "fSurfaceYawMult") == 0) s->fSurfaceYawMult = fVal;
	else if(CGeneral::faststricmp(key, "bDisableHandbrake") == 0) s->bDisableHandbrake = bVal;
	else if(CGeneral::faststricmp(key, "bTwoStageTakeoff") == 0) s->bTwoStageTakeoff = bVal;
	else if(CGeneral::faststricmp(key, "fGearGroundZ") == 0) s->fGearGroundZ = fVal;
	else if(CGeneral::faststricmp(key, "fMaxAirSpeed") == 0) s->fMaxAirSpeed = fVal;
	else if(CGeneral::faststricmp(key, "fThrustAccel") == 0) s->fThrustAccel = fVal;
	else if(CGeneral::faststricmp(key, "fCruiseSpeed") == 0) s->fCruiseSpeed = fVal;
	else if(CGeneral::faststricmp(key, "fStallSpeed") == 0) s->fStallSpeed = fVal;
	else if(CGeneral::faststricmp(key, "fRollRate") == 0) s->fRollRate = fVal;
	else if(CGeneral::faststricmp(key, "fPitchRate") == 0) s->fPitchRate = fVal;
	else if(CGeneral::faststricmp(key, "fYawRate") == 0) s->fYawRate = fVal;
	else if(CGeneral::faststricmp(key, "fRollDamping") == 0) s->fRollDamping = fVal;
	else if(CGeneral::faststricmp(key, "fPitchDamping") == 0) s->fPitchDamping = fVal;
	else if(CGeneral::faststricmp(key, "fYawDamping") == 0) s->fYawDamping = fVal;
	else if(CGeneral::faststricmp(key, "fVelAlignRate") == 0) s->fVelAlignRate = fVal;
	else if(CGeneral::faststricmp(key, "fInducedDrag") == 0) s->fInducedDrag = fVal;
	else if(CGeneral::faststricmp(key, "fClimbPenalty") == 0) s->fClimbPenalty = fVal;
	else if(CGeneral::faststricmp(key, "fAirbrakeQuad") == 0) s->fAirbrakeQuad = fVal;
	else if(CGeneral::faststricmp(key, "fAirbrakeBase") == 0) s->fAirbrakeBase = fVal;
	else if(CGeneral::faststricmp(key, "fIdleThrottle") == 0) s->fIdleThrottle = fVal;
	else if(CGeneral::faststricmp(key, "fIdleDecay") == 0) s->fIdleDecay = fVal;
	else if(CGeneral::faststricmp(key, "fMaxAltitude") == 0) s->fMaxAltitude = fVal;
	else if(CGeneral::faststricmp(key, "bHasMissiles") == 0) s->bHasMissiles = bVal;
	else if(CGeneral::faststricmp(key, "bIndependentMissiles") == 0) s->bIndependentMissiles = bVal;
	else if(CGeneral::faststricmp(key, "nPylonCount") == 0) s->nPylonCount = (int8)Clamp(atoi(val), 0, 2);
	else if(CGeneral::faststricmp(key, "nPylonNode0") == 0) s->aPylonNodes[0] = (int8)atoi(val);
	else if(CGeneral::faststricmp(key, "nPylonNode1") == 0) s->aPylonNodes[1] = (int8)atoi(val);
	else if(CGeneral::faststricmp(key, "fPylon0X") == 0) s->aPylonOffsets[0].x = fVal;
	else if(CGeneral::faststricmp(key, "fPylon0Y") == 0) s->aPylonOffsets[0].y = fVal;
	else if(CGeneral::faststricmp(key, "fPylon0Z") == 0) s->aPylonOffsets[0].z = fVal;
	else if(CGeneral::faststricmp(key, "fPylon1X") == 0) s->aPylonOffsets[1].x = fVal;
	else if(CGeneral::faststricmp(key, "fPylon1Y") == 0) s->aPylonOffsets[1].y = fVal;
	else if(CGeneral::faststricmp(key, "fPylon1Z") == 0) s->aPylonOffsets[1].z = fVal;
	else if(CGeneral::faststricmp(key, "fMissileSpeed") == 0) s->fMissileSpeed = fVal;
	else if(CGeneral::faststricmp(key, "fMissileAccel") == 0) s->fMissileAccel = fVal;
	else if(CGeneral::faststricmp(key, "fSeekerFovDeg") == 0) s->fSeekerFovDeg = fVal;
	else if(CGeneral::faststricmp(key, "fMissileMaxTurnRate") == 0) s->fMissileMaxTurnRate = fVal;
	else if(CGeneral::faststricmp(key, "nMissileReloadMs") == 0) s->nMissileReloadMs = (uint32)Max(500, atoi(val));
	else if(CGeneral::faststricmp(key, "fLockRange") == 0) s->fLockRange = fVal;
	else if(CGeneral::faststricmp(key, "fDetectRange") == 0) s->fDetectRange = fVal;
	else if(CGeneral::faststricmp(key, "fLockConeDeg") == 0) s->fLockConeDeg = fVal;
	else if(CGeneral::faststricmp(key, "bHasGun") == 0) s->bHasGun = bVal;
	else if(CGeneral::faststricmp(key, "nGunFireIntervalMs") == 0) s->nGunFireIntervalMs = (uint32)Max(25, atoi(val));
	else if(CGeneral::faststricmp(key, "nGunWeaponType") == 0) s->nGunWeaponType = Clamp(atoi(val), (int)WEAPONTYPE_UNARMED, (int)WEAPONTYPE_TOTALWEAPONS - 1);
	else if(CGeneral::faststricmp(key, "fGunRange") == 0) s->fGunRange = fVal;
	else if(CGeneral::faststricmp(key, "fGunDamage") == 0) s->fGunDamage = fVal;
	else if(CGeneral::faststricmp(key, "nGunMaxAmmo") == 0) s->nGunMaxAmmo = Max(1, atoi(val));
	else if(CGeneral::faststricmp(key, "nGunReloadMs") == 0) s->nGunReloadMs = (uint32)Max(500, atoi(val));
	else if(CGeneral::faststricmp(key, "fGunOffsetX") == 0) s->vecGunOffset.x = fVal;
	else if(CGeneral::faststricmp(key, "fGunOffsetY") == 0) s->vecGunOffset.y = fVal;
	else if(CGeneral::faststricmp(key, "fGunOffsetZ") == 0) s->vecGunOffset.z = fVal;
	else if(CGeneral::faststricmp(key, "szGunLoopAudioWav") == 0){
		memset(s->szGunLoopAudioWav, 0, sizeof(s->szGunLoopAudioWav));
		strncpy(s->szGunLoopAudioWav, val, sizeof(s->szGunLoopAudioWav) - 1);
	}
	else if(CGeneral::faststricmp(key, "szGunEndAudioWav") == 0){
		memset(s->szGunEndAudioWav, 0, sizeof(s->szGunEndAudioWav));
		strncpy(s->szGunEndAudioWav, val, sizeof(s->szGunEndAudioWav) - 1);
	}
	else if(CGeneral::faststricmp(key, "bHasRwr") == 0) s->bHasRwr = bVal;
	else if(CGeneral::faststricmp(key, "bHasFlares") == 0) s->bHasFlares = bVal;
	else if(CGeneral::faststricmp(key, "nFlareSalvos") == 0) s->nFlareSalvos = Max(1, atoi(val));
	else if(CGeneral::faststricmp(key, "nFlareReloadMs") == 0) s->nFlareReloadMs = (uint32)Max(1000, atoi(val));
	else if(CGeneral::faststricmp(key, "nFlareCooldownMs") == 0 || CGeneral::faststricmp(key, "fFlareCooldownMs") == 0) s->nFlareCooldownMs = (uint32)Max(400, atoi(val));
	else if(CGeneral::faststricmp(key, "szRwrLockWav") == 0){
		memset(s->szRwrLockWav, 0, sizeof(s->szRwrLockWav));
		strncpy(s->szRwrLockWav, val, sizeof(s->szRwrLockWav) - 1);
	}
	else if(CGeneral::faststricmp(key, "szRwrMissileWav") == 0){
		memset(s->szRwrMissileWav, 0, sizeof(s->szRwrMissileWav));
		strncpy(s->szRwrMissileWav, val, sizeof(s->szRwrMissileWav) - 1);
	}
	else if(CGeneral::faststricmp(key, "szRwrVoiceLockWav") == 0){
		memset(s->szRwrVoiceLockWav, 0, sizeof(s->szRwrVoiceLockWav));
		strncpy(s->szRwrVoiceLockWav, val, sizeof(s->szRwrVoiceLockWav) - 1);
	}
	else if(CGeneral::faststricmp(key, "szRwrVoiceMissileWav") == 0){
		memset(s->szRwrVoiceMissileWav, 0, sizeof(s->szRwrVoiceMissileWav));
		strncpy(s->szRwrVoiceMissileWav, val, sizeof(s->szRwrVoiceMissileWav) - 1);
	}
	else if(CGeneral::faststricmp(key, "szFlareAudioWav") == 0){
		memset(s->szFlareAudioWav, 0, sizeof(s->szFlareAudioWav));
		strncpy(s->szFlareAudioWav, val, sizeof(s->szFlareAudioWav) - 1);
	}
	else if(CGeneral::faststricmp(key, "bHasJetExhaust") == 0) s->bHasJetExhaust = bVal;
	else if(CGeneral::faststricmp(key, "nExhaustNozzles") == 0) s->nExhaustNozzles = (int8)Clamp(atoi(val), 0, 2);
	else if(CGeneral::faststricmp(key, "fExhaustSpacingX") == 0) s->fExhaustSpacingX = fVal;
	else if(CGeneral::faststricmp(key, "fExhaustOffsetX") == 0) s->vecExhaustOffset.x = fVal;
	else if(CGeneral::faststricmp(key, "fExhaustOffsetY") == 0) s->vecExhaustOffset.y = fVal;
	else if(CGeneral::faststricmp(key, "fExhaustOffsetZ") == 0) s->vecExhaustOffset.z = fVal;
	else if(CGeneral::faststricmp(key, "fExhaustRadius") == 0) s->fExhaustRadius = fVal;
	else if(CGeneral::faststricmp(key, "fCruiseFlameLen") == 0) s->fCruiseFlameLen = fVal;
	else if(CGeneral::faststricmp(key, "fAbFlameLen") == 0) s->fAbFlameLen = fVal;
	else if(CGeneral::faststricmp(key, "fAbThreshold") == 0) s->fAbThreshold = fVal;
	else if(CGeneral::faststricmp(key, "bHasJetAudio") == 0) s->bHasJetAudio = bVal;
	else if(CGeneral::faststricmp(key, "szCruiseAudioWav") == 0){
		memset(s->szCruiseAudioWav, 0, sizeof(s->szCruiseAudioWav));
		strncpy(s->szCruiseAudioWav, val, sizeof(s->szCruiseAudioWav) - 1);
	}
	else if(CGeneral::faststricmp(key, "szAfterburnerAudioWav") == 0){
		memset(s->szAfterburnerAudioWav, 0, sizeof(s->szAfterburnerAudioWav));
		strncpy(s->szAfterburnerAudioWav, val, sizeof(s->szAfterburnerAudioWav) - 1);
	}
	else if(CGeneral::faststricmp(key, "fVfxMaxSpeed") == 0) s->fVfxMaxSpeed = fVal;
	else if(CGeneral::faststricmp(key, "fCamRollCoupling") == 0) s->fCamRollCoupling = fVal;
	else if(CGeneral::faststricmp(key, "fCamFovMaxAdd") == 0) s->fCamFovMaxAdd = fVal;
	else if(CGeneral::faststricmp(key, "fCamSpeedPullback") == 0) s->fCamSpeedPullback = fVal;
	else if(CGeneral::faststricmp(key, "bHasRockets") == 0) s->bHasRockets = bVal;
	else if(CGeneral::faststricmp(key, "nRocketCapacity") == 0) s->nRocketCapacity = Max(1, atoi(val));
	else if(CGeneral::faststricmp(key, "nRocketIntervalMs") == 0) s->nRocketIntervalMs = (uint32)Max(25, atoi(val));
	else if(CGeneral::faststricmp(key, "nRocketReloadMs") == 0) s->nRocketReloadMs = (uint32)Max(500, atoi(val));
	else if(CGeneral::faststricmp(key, "fRocketSpeed") == 0) s->fRocketSpeed = fVal;
	else if(CGeneral::faststricmp(key, "fRocketAccel") == 0) s->fRocketAccel = fVal;
	else if(CGeneral::faststricmp(key, "fRocketSpread") == 0) s->fRocketSpread = fVal;
	else if(CGeneral::faststricmp(key, "fRocketPodX") == 0) s->vecRocketPodOffset.x = fVal;
	else if(CGeneral::faststricmp(key, "fRocketPodY") == 0) s->vecRocketPodOffset.y = fVal;
	else if(CGeneral::faststricmp(key, "fRocketPodZ") == 0) s->vecRocketPodOffset.z = fVal;
	else if(CGeneral::faststricmp(key, "nRocketStations") == 0) s->nRocketStations = (int8)Clamp(atoi(val), 0, (int)CAircraftSpec::MAX_AIRCRAFT_ROCKET_STATIONS);
	else{
		for(int32 st = 0; st < CAircraftSpec::MAX_AIRCRAFT_ROCKET_STATIONS; st++){
			char kBuf[32];
			sprintf(kBuf, "fRocketStation%dX", st);
			if(CGeneral::faststricmp(key, kBuf) == 0){ s->aRocketStations[st].x = fVal; break; }
			kBuf[15] = 'Y';
			if(CGeneral::faststricmp(key, kBuf) == 0){ s->aRocketStations[st].y = fVal; break; }
			kBuf[15] = 'Z';
			if(CGeneral::faststricmp(key, kBuf) == 0){ s->aRocketStations[st].z = fVal; break; }
		}
	}
}

static float
SanitizeSpecFloat(float v, float defVal, float minVal, float maxVal)
{
	if(!(v == v) || v < -1.0e20f || v > 1.0e20f)
		v = defVal;
	if(minVal > maxVal)
		maxVal = minVal;
	return Clamp(v, minVal, maxVal);
}

static void
SanitizeAircraftSpec(CAircraftSpec &s)
{
	s.fMaxAirSpeed  = SanitizeSpecFloat(s.fMaxAirSpeed,  2.00f, 0.20f, 8.0f);
	s.fStallSpeed   = SanitizeSpecFloat(s.fStallSpeed,   0.40f, 0.05f, s.fMaxAirSpeed * 0.85f);
	float cruiseMax = Max(s.fMaxAirSpeed, s.fStallSpeed + 0.05f);
	s.fCruiseSpeed  = SanitizeSpecFloat(s.fCruiseSpeed,  0.70f, s.fStallSpeed + 0.05f, cruiseMax);
	s.fRollDamping  = SanitizeSpecFloat(s.fRollDamping,  0.82f, 0.05f, 0.995f);
	s.fPitchDamping = SanitizeSpecFloat(s.fPitchDamping, 0.80f, 0.05f, 0.995f);
	s.fYawDamping   = SanitizeSpecFloat(s.fYawDamping,   0.85f, 0.05f, 0.995f);
	s.fVelAlignRate = SanitizeSpecFloat(s.fVelAlignRate, 0.05f, 0.001f, 0.95f);
	s.fVfxMaxSpeed  = SanitizeSpecFloat(s.fVfxMaxSpeed,  s.fMaxAirSpeed, 0.20f, 8.0f);
	if(s.fGearGroundZ < -0.1f)
		s.fGearGroundZ = SanitizeSpecFloat(s.fGearGroundZ, -2.20f, -6.0f, -0.5f);
	// Secondary weapon division: ground-attack rockets (bHasRockets) and air-to-air missiles are mutually exclusive
	if(s.bHasRockets && s.bHasMissiles){
		s.bHasMissiles = false;
		s.nPylonCount  = 0;
	}
	if(s.bHasRockets){
		s.nRocketCapacity   = Max(1, s.nRocketCapacity);
		s.nRocketIntervalMs = Max(25u, s.nRocketIntervalMs);
		s.nRocketReloadMs   = Max(500u, s.nRocketReloadMs);
		s.fRocketSpeed      = SanitizeSpecFloat(s.fRocketSpeed,  3.80f, 0.80f, 15.0f);
		s.fRocketAccel      = SanitizeSpecFloat(s.fRocketAccel,  0.22f, 0.0f,  5.0f);
		s.fRocketSpread     = SanitizeSpecFloat(s.fRocketSpread, 0.016f, 0.0f, 0.25f);
		s.vecRocketPodOffset.x = SanitizeSpecFloat(s.vecRocketPodOffset.x, 0.0f, -30.0f, 30.0f);
		s.vecRocketPodOffset.y = SanitizeSpecFloat(s.vecRocketPodOffset.y, 0.0f, -30.0f, 30.0f);
		s.vecRocketPodOffset.z = SanitizeSpecFloat(s.vecRocketPodOffset.z, 0.0f, -30.0f, 30.0f);
		int32 nSt = Clamp((int32)s.nRocketStations, 0, (int32)ARRAY_SIZE(s.aRocketStations));
		s.nRocketStations = (uint8)nSt;
		for(int32 i = 0; i < nSt; i++){
			s.aRocketStations[i].x = SanitizeSpecFloat(s.aRocketStations[i].x, 0.0f, -30.0f, 30.0f);
			s.aRocketStations[i].y = SanitizeSpecFloat(s.aRocketStations[i].y, 0.0f, -30.0f, 30.0f);
			s.aRocketStations[i].z = SanitizeSpecFloat(s.aRocketStations[i].z, 0.0f, -30.0f, 30.0f);
		}
	}
}

static void
RebuildAircraftSpecLookupTable(void)
{
	for(int32 i = 0; i < MODELINFOSIZE; i++)
		s_aSpecIdxByModel[i] = -1;

	// Iterate in reverse so custom aircraft.ini sections override built-in fallback specs
	for(int32 i = s_nNumAircraftSpecs - 1; i >= 0; i--){
		SanitizeAircraftSpec(s_aAircraftSpecs[i]);
		if(s_aAircraftSpecs[i].nModelId == -1){
			s_aAircraftSpecs[i].nModelId = ResolveAircraftModelIdByName(s_aAircraftSpecs[i].szName);
			if(s_aAircraftSpecs[i].nModelId < 0)
				debug("[AircraftSpec] Unresolved aircraft section/model '%s'\n", s_aAircraftSpecs[i].szName);
		}
		int32 modelId = s_aAircraftSpecs[i].nModelId;
		if(modelId >= 0 && modelId < MODELINFOSIZE && s_aSpecIdxByModel[modelId] < 0)
			s_aSpecIdxByModel[modelId] = (int16)i;
	}
}

bool
CVehicle::ReloadAircraftSpecs(void)
{
	if (!VehicleConfig::LoadingProfiles())
		return VehicleConfig::Fail("aircraft.ini", 0, "restart required");
	PopulateBuiltinAircraftSpecs();
	if (!VehicleConfig::ReadProfiles("aircraft.ini", false, FindOrAddAircraftSpecByName, ApplyAircraftSpecKeyValue))
		return false;
	RebuildAircraftSpecLookupTable();
	s_bAircraftSpecsInitialised = true;
	return true;
}

#define MAX_HELI_SPECS VEHICLEMODELSIZE
static CHeliSpec s_aHeliSpecs[MAX_HELI_SPECS];
static int32 s_nNumHeliSpecs = 0;
static int16 s_aHeliSpecIdxByModel[MODELINFOSIZE];
static bool s_bHeliSpecsInitialised = false;

static int16
ResolveHeliModelIdByName(const char *name)
{
	if(!name || !name[0])
		return -1;
	if(CGeneral::faststricmp(name, "MAVERICK") == 0) return MI_MAVERICK;
	if(CGeneral::faststricmp(name, "POLMAV") == 0)   return MI_POLMAV;
	if(CGeneral::faststricmp(name, "VCNMAV") == 0)   return MI_VCNMAV;
	if(CGeneral::faststricmp(name, "SPARROW") == 0)  return MI_SPARROW;
	if(CGeneral::faststricmp(name, "SEASPAR") == 0)  return MI_SEASPAR;
	if(CGeneral::faststricmp(name, "HUNTER") == 0)   return MI_HUNTER;
	if(CGeneral::faststricmp(name, "RCGOBLIN") == 0) return MI_RCGOBLIN;
	if(CGeneral::faststricmp(name, "RCRAIDER") == 0) return MI_RCRAIDER;

	int32 modelIdx = -1;
	CBaseModelInfo *mi = CModelInfo::GetModelInfo(name, &modelIdx);
	if(mi && modelIdx >= 0 && modelIdx < MODELINFOSIZE && mi->GetModelType() == MITYPE_VEHICLE)
		return (int16)modelIdx;
	return -1;
}

static CHeliSpec *
FindHeliSpecByName(const char *name)
{
	if(!name || !name[0])
		return nil;
	for(int32 i = 0; i < s_nNumHeliSpecs; i++){
		if(CGeneral::faststricmp(s_aHeliSpecs[i].szName, name) == 0)
			return &s_aHeliSpecs[i];
	}
	return nil;
}

static void
SetDefaultHeliSpec(CHeliSpec *s, const char *name)
{
	memset(s, 0, sizeof(CHeliSpec));
	if(name){
		strncpy(s->szName, name, sizeof(s->szName) - 1);
		s->szName[sizeof(s->szName) - 1] = '\0';
	}
	s->nModelId = ResolveHeliModelIdByName(s->szName);
	s->bIsRcHeli = false;
	s->bShowHud = true;
	s->fExplosionDamageScale = 0.85f;
	s->bHasGun = false;
	s->nGunFireIntervalMs = 55;
	s->nGunWeaponType = WEAPONTYPE_M4;
	s->fGunRange = 170.0f;
	s->fGunDamage = 48.0f;
	s->fGunSpread = 0.0085f;
	s->nGunMaxAmmo = 400;
	s->nGunReloadMs = 10000;
	s->bGunAutoAim = true;
	s->fGunAutoAimDeg = 18.0f;
	s->bGunExplosiveVfx = false;
	s->vecGunOffset = CVector(0.0f, 2.5f, -0.8f);
	s->bHasRockets = false;
	s->nRocketCapacity = 20;
	s->nRocketIntervalMs = 145;
	s->nRocketReloadMs = 7500;
	s->fRocketSpeed = 2.75f;
	s->fRocketAccel = 0.30f;
	s->fRocketSpread = 0.0080f;
	s->vecRocketPodOffset = CVector(2.50f, 1.00f, -0.50f);
	s->fMaxFwdPitchDeg = 24.0f;
	s->fMaxBackPitchDeg = 24.0f;
	s->fMaxRollDeg = 34.0f;
	s->fYawCmdScale = 0.85f;
	s->fYawBrakePow = 0.82f;
	s->fYawRampSec = 0.15f;
	s->fDescendThrustMult = 1.45f;
}

static CHeliSpec *
FindOrAddHeliSpecByName(const char *name)
{
	if(!name || !name[0])
		return nil;
	CHeliSpec *existing = FindHeliSpecByName(name);
	if(existing)
		return existing;
	if(s_nNumHeliSpecs >= MAX_HELI_SPECS)
		return nil;
	CHeliSpec &s = s_aHeliSpecs[s_nNumHeliSpecs++];
	SetDefaultHeliSpec(&s, name);
	return &s;
}

static void
InitBuiltinHeliSpecs(void)
{
	s_nNumHeliSpecs = 0;
	memset(s_aHeliSpecs, 0, sizeof(s_aHeliSpecs));

	CHeliSpec *mav = FindOrAddHeliSpecByName("MAVERICK");
	CHeliSpec *pol = FindOrAddHeliSpecByName("POLMAV");
	if(pol && mav){
		*pol = *mav;
		strncpy(pol->szName, "POLMAV", sizeof(pol->szName) - 1);
		pol->nModelId = MI_POLMAV;
	}
	CHeliSpec *vcn = FindOrAddHeliSpecByName("VCNMAV");
	if(vcn && mav){
		*vcn = *mav;
		strncpy(vcn->szName, "VCNMAV", sizeof(vcn->szName) - 1);
		vcn->nModelId = MI_VCNMAV;
	}
	CHeliSpec *sparrow = FindOrAddHeliSpecByName("SPARROW");
	if(sparrow && mav){
		*sparrow = *mav;
		strncpy(sparrow->szName, "SPARROW", sizeof(sparrow->szName) - 1);
		sparrow->nModelId = MI_SPARROW;
		sparrow->fMaxFwdPitchDeg = 27.0f;
		sparrow->fMaxBackPitchDeg = 25.0f;
		sparrow->fMaxRollDeg = 38.0f;
		sparrow->fYawCmdScale = 0.80f;
	}
	CHeliSpec *seaspar = FindOrAddHeliSpecByName("SEASPAR");
	if(seaspar && sparrow){
		*seaspar = *sparrow;
		strncpy(seaspar->szName, "SEASPAR", sizeof(seaspar->szName) - 1);
		seaspar->nModelId = MI_SEASPAR;
		seaspar->fYawRampSec = 0.16f;
		seaspar->bHasGun = true;
		seaspar->nGunFireIntervalMs = 55;
		seaspar->nGunWeaponType = WEAPONTYPE_M4;
		seaspar->fGunRange = 170.0f;
		seaspar->fGunDamage = 48.0f;
		seaspar->fGunSpread = 0.0085f;
		seaspar->nGunMaxAmmo = 400;
		seaspar->nGunReloadMs = 10000;
		seaspar->bGunAutoAim = true;
		seaspar->fGunAutoAimDeg = 16.0f;
		seaspar->bGunExplosiveVfx = false;
		seaspar->vecGunOffset = CVector(-0.50f, 2.40f, -0.785f);
	}
	CHeliSpec *hunter = FindOrAddHeliSpecByName("HUNTER");
	if(hunter && mav){
		*hunter = *mav;
		strncpy(hunter->szName, "HUNTER", sizeof(hunter->szName) - 1);
		hunter->nModelId = MI_HUNTER;
		hunter->fExplosionDamageScale = 0.35f;
		hunter->bHasGun = true;
		hunter->nGunFireIntervalMs = 100;
		hunter->nGunWeaponType = WEAPONTYPE_HELICANNON;
		hunter->fGunRange = 220.0f;
		hunter->fGunDamage = 165.0f;
		hunter->fGunSpread = 0.0065f;
		hunter->nGunMaxAmmo = 320;
		hunter->nGunReloadMs = 12000;
		hunter->bGunAutoAim = true;
		hunter->fGunAutoAimDeg = 28.0f;
		hunter->bGunExplosiveVfx = true;
		hunter->vecGunOffset = CVector(0.00f, 4.80f, -1.30f);
		strncpy(hunter->szGunLoopAudioWav, "audio/heli_m230_loop.wav", sizeof(hunter->szGunLoopAudioWav) - 1);
		strncpy(hunter->szGunEndAudioWav, "audio/heli_m230_end.wav", sizeof(hunter->szGunEndAudioWav) - 1);
		hunter->bHasRockets = true;
		hunter->nRocketCapacity = 20;
		hunter->nRocketIntervalMs = 145;
		hunter->nRocketReloadMs = 7500;
		hunter->fRocketSpeed = 2.75f;
		hunter->fRocketAccel = 0.30f;
		hunter->fRocketSpread = 0.0080f;
		hunter->vecRocketPodOffset = CVector(2.50f, 1.00f, -0.50f);
		hunter->fMaxFwdPitchDeg = 31.0f;
		hunter->fMaxBackPitchDeg = 25.0f;
		hunter->fMaxRollDeg = 40.0f;
		hunter->fYawCmdScale = 0.88f;
	}
	CHeliSpec *rcgob = FindOrAddHeliSpecByName("RCGOBLIN");
	if(rcgob && mav){
		*rcgob = *mav;
		strncpy(rcgob->szName, "RCGOBLIN", sizeof(rcgob->szName) - 1);
		rcgob->nModelId = MI_RCGOBLIN;
		rcgob->bIsRcHeli = true;
		rcgob->bShowHud = false;
		rcgob->fExplosionDamageScale = 0.60f;
		rcgob->fMaxFwdPitchDeg = 19.0f;
		rcgob->fMaxBackPitchDeg = 17.0f;
		rcgob->fMaxRollDeg = 22.0f;
		rcgob->fYawCmdScale = 0.65f;
		rcgob->fYawBrakePow = 0.78f;
		rcgob->fYawRampSec = 0.16f;
		rcgob->fDescendThrustMult = 1.35f;
	}
	CHeliSpec *rcraid = FindOrAddHeliSpecByName("RCRAIDER");
	if(rcraid && rcgob){
		*rcraid = *rcgob;
		strncpy(rcraid->szName, "RCRAIDER", sizeof(rcraid->szName) - 1);
		rcraid->nModelId = MI_RCRAIDER;
		// default.ide maps rcraider to $ RCCOPTER (fYaw = -0.002 vs RCGOBLIN -0.001, TurnRes.z = 0.998)
		rcraid->fYawCmdScale = 0.36f;
		rcraid->fYawBrakePow = 0.76f;
	}
}

static void
ApplyHeliSpecKeyValue(CHeliSpec *s, const char *key, const char *val)
{
	if(!s || !key || !val)
		return;
	if(CGeneral::faststricmp(key, "inherit") == 0){
		const CHeliSpec *parent = FindHeliSpecByName(val);
		if(parent && parent != s){
			char savedName[24];
			int16 savedModel = s->nModelId;
			strncpy(savedName, s->szName, sizeof(savedName) - 1);
			savedName[sizeof(savedName) - 1] = '\0';
			*s = *parent;
			strncpy(s->szName, savedName, sizeof(s->szName) - 1);
			s->szName[sizeof(s->szName) - 1] = '\0';
			s->nModelId = (savedModel >= 0) ? savedModel : ResolveHeliModelIdByName(s->szName);
		}
		return;
	}
	if(CGeneral::faststricmp(key, "model") == 0){
		int16 id = ResolveHeliModelIdByName(val);
		if(id >= 0)
			s->nModelId = id;
		return;
	}
	float fVal = (float)atof(val);
	bool bVal = (atoi(val) != 0 || CGeneral::faststricmp(val, "true") == 0 || CGeneral::faststricmp(val, "yes") == 0);

	if(CGeneral::faststricmp(key, "bIsRcHeli") == 0) { s->bIsRcHeli = bVal; return; }
	if(CGeneral::faststricmp(key, "bShowHud") == 0) { s->bShowHud = bVal; return; }
	if(CGeneral::faststricmp(key, "fExplosionDamageScale") == 0) { s->fExplosionDamageScale = fVal; return; }
	if(CGeneral::faststricmp(key, "bHasGun") == 0) { s->bHasGun = bVal; return; }
	if(CGeneral::faststricmp(key, "nGunFireIntervalMs") == 0) { s->nGunFireIntervalMs = (uint32)Max(10, atoi(val)); return; }
	if(CGeneral::faststricmp(key, "nGunWeaponType") == 0) { s->nGunWeaponType = Clamp(atoi(val), (int)WEAPONTYPE_UNARMED, (int)WEAPONTYPE_TOTALWEAPONS - 1); return; }
	if(CGeneral::faststricmp(key, "fGunRange") == 0) { s->fGunRange = fVal; return; }
	if(CGeneral::faststricmp(key, "fGunDamage") == 0) { s->fGunDamage = fVal; return; }
	if(CGeneral::faststricmp(key, "fGunSpread") == 0) { s->fGunSpread = fVal; return; }
	if(CGeneral::faststricmp(key, "nGunMaxAmmo") == 0) { s->nGunMaxAmmo = Max(1, atoi(val)); return; }
	if(CGeneral::faststricmp(key, "nGunReloadMs") == 0) { s->nGunReloadMs = (uint32)Max(500, atoi(val)); return; }
	if(CGeneral::faststricmp(key, "bGunAutoAim") == 0) { s->bGunAutoAim = bVal; return; }
	if(CGeneral::faststricmp(key, "fGunAutoAimDeg") == 0) { s->fGunAutoAimDeg = fVal; return; }
	if(CGeneral::faststricmp(key, "bGunExplosiveVfx") == 0) { s->bGunExplosiveVfx = bVal; return; }
	if(CGeneral::faststricmp(key, "fGunOffsetX") == 0) { s->vecGunOffset.x = fVal; return; }
	if(CGeneral::faststricmp(key, "fGunOffsetY") == 0) { s->vecGunOffset.y = fVal; return; }
	if(CGeneral::faststricmp(key, "fGunOffsetZ") == 0) { s->vecGunOffset.z = fVal; return; }
	if(CGeneral::faststricmp(key, "szGunLoopAudioWav") == 0) {
		strncpy(s->szGunLoopAudioWav, val, sizeof(s->szGunLoopAudioWav) - 1);
		s->szGunLoopAudioWav[sizeof(s->szGunLoopAudioWav) - 1] = '\0';
		return;
	}
	if(CGeneral::faststricmp(key, "szGunEndAudioWav") == 0) {
		strncpy(s->szGunEndAudioWav, val, sizeof(s->szGunEndAudioWav) - 1);
		s->szGunEndAudioWav[sizeof(s->szGunEndAudioWav) - 1] = '\0';
		return;
	}
	if(CGeneral::faststricmp(key, "bHasRockets") == 0) { s->bHasRockets = bVal; return; }
	if(CGeneral::faststricmp(key, "nRocketCapacity") == 0) { s->nRocketCapacity = Max(1, atoi(val)); return; }
	if(CGeneral::faststricmp(key, "nRocketIntervalMs") == 0) { s->nRocketIntervalMs = (uint32)Max(25, atoi(val)); return; }
	if(CGeneral::faststricmp(key, "nRocketReloadMs") == 0) { s->nRocketReloadMs = (uint32)Max(500, atoi(val)); return; }
	if(CGeneral::faststricmp(key, "fRocketSpeed") == 0) { s->fRocketSpeed = fVal; return; }
	if(CGeneral::faststricmp(key, "fRocketAccel") == 0) { s->fRocketAccel = fVal; return; }
	if(CGeneral::faststricmp(key, "fRocketSpread") == 0) { s->fRocketSpread = fVal; return; }
	if(CGeneral::faststricmp(key, "fRocketPodX") == 0) { s->vecRocketPodOffset.x = fVal; return; }
	if(CGeneral::faststricmp(key, "fRocketPodY") == 0) { s->vecRocketPodOffset.y = fVal; return; }
	if(CGeneral::faststricmp(key, "fRocketPodZ") == 0) { s->vecRocketPodOffset.z = fVal; return; }
	if(CGeneral::faststricmp(key, "fMaxFwdPitchDeg") == 0) { s->fMaxFwdPitchDeg = fVal; return; }
	if(CGeneral::faststricmp(key, "fMaxBackPitchDeg") == 0) { s->fMaxBackPitchDeg = fVal; return; }
	if(CGeneral::faststricmp(key, "fMaxRollDeg") == 0) { s->fMaxRollDeg = fVal; return; }
	if(CGeneral::faststricmp(key, "fYawCmdScale") == 0) { s->fYawCmdScale = fVal; return; }
	if(CGeneral::faststricmp(key, "fYawBrakePow") == 0) { s->fYawBrakePow = fVal; return; }
	if(CGeneral::faststricmp(key, "fYawRampSec") == 0) { s->fYawRampSec = fVal; return; }
	if(CGeneral::faststricmp(key, "fDescendThrustMult") == 0) { s->fDescendThrustMult = fVal; return; }
}

static void
SanitizeHeliSpec(CHeliSpec *s)
{
	auto finiteClamp = [](float v, float mn, float mx, float fb) {
		if(!(v == v && v > -1e9f && v < 1e9f))
			return fb;
		return Clamp(v, mn, mx);
	};
	s->nGunWeaponType       = Clamp(s->nGunWeaponType, (int32)WEAPONTYPE_UNARMED, (int32)WEAPONTYPE_TOTALWEAPONS - 1);
	s->nGunFireIntervalMs   = Max(10u, s->nGunFireIntervalMs);
	s->nGunMaxAmmo          = Max(1, s->nGunMaxAmmo);
	s->nGunReloadMs         = Max(500u, s->nGunReloadMs);
	s->nRocketCapacity      = Max(1, s->nRocketCapacity);
	s->nRocketIntervalMs    = Max(25u, s->nRocketIntervalMs);
	s->nRocketReloadMs      = Max(500u, s->nRocketReloadMs);
	s->fExplosionDamageScale = finiteClamp(s->fExplosionDamageScale, 0.05f, 5.0f, 0.85f);
	s->fGunRange            = finiteClamp(s->fGunRange, 20.0f, 800.0f, 170.0f);
	s->fGunDamage           = finiteClamp(s->fGunDamage, 1.0f, 1000.0f, 48.0f);
	s->fGunSpread           = finiteClamp(s->fGunSpread, 0.0f, 0.25f, 0.0085f);
	s->fGunAutoAimDeg       = finiteClamp(s->fGunAutoAimDeg, 4.0f, 45.0f, 18.0f);
	s->fRocketSpeed         = finiteClamp(s->fRocketSpeed, 0.5f, 8.0f, 2.75f);
	s->fRocketAccel         = finiteClamp(s->fRocketAccel, 0.01f, 2.0f, 0.30f);
	s->fRocketSpread        = finiteClamp(s->fRocketSpread, 0.0f, 0.25f, 0.0080f);
	s->fMaxFwdPitchDeg      = finiteClamp(s->fMaxFwdPitchDeg, 10.0f, 45.0f, 24.0f);
	s->fMaxBackPitchDeg     = finiteClamp(s->fMaxBackPitchDeg, 10.0f, 40.0f, 24.0f);
	s->fMaxRollDeg          = finiteClamp(s->fMaxRollDeg, 12.0f, 50.0f, 34.0f);
	s->fYawCmdScale         = finiteClamp(s->fYawCmdScale, 0.20f, 2.0f, 0.85f);
	s->fYawBrakePow         = finiteClamp(s->fYawBrakePow, 0.55f, 0.99f, 0.82f);
	s->fYawRampSec          = finiteClamp(s->fYawRampSec, 0.0f, 0.50f, 0.15f);
	s->fDescendThrustMult   = finiteClamp(s->fDescendThrustMult, 0.80f, 2.50f, 1.45f);
}

static void
RebuildHeliSpecLookupTable(void)
{
	for(int32 i = 0; i < MODELINFOSIZE; i++)
		s_aHeliSpecIdxByModel[i] = -1;
	for(int32 i = 0; i < s_nNumHeliSpecs; i++){
		SanitizeHeliSpec(&s_aHeliSpecs[i]);
		if(s_aHeliSpecs[i].nModelId < 0)
			s_aHeliSpecs[i].nModelId = ResolveHeliModelIdByName(s_aHeliSpecs[i].szName);
		int16 mid = s_aHeliSpecs[i].nModelId;
		if(mid >= 0 && mid < MODELINFOSIZE){
			CBaseModelInfo *mi = CModelInfo::GetModelInfo(mid);
			if(mi && mi->GetModelType() == MITYPE_VEHICLE){
				int32 vtype = ((CVehicleModelInfo*)mi)->m_vehicleType;
				if(vtype == VEHICLE_TYPE_HELI ||
				   (vtype == VEHICLE_TYPE_CAR &&
				    (mod_HandlingManager.GetHandlingData((tVehicleType)((CVehicleModelInfo*)mi)->m_handlingId)->Flags & HANDLING_IS_HELI)))
					s_aHeliSpecIdxByModel[mid] = (int16)i;
			}
		}
	}
}

bool
CVehicle::ReloadHeliSpecs(void)
{
	if (!VehicleConfig::LoadingProfiles())
		return VehicleConfig::Fail("heli.ini", 0, "restart required");
	InitBuiltinHeliSpecs();
	if (!VehicleConfig::ReadProfiles("heli.ini", true, FindOrAddHeliSpecByName, ApplyHeliSpecKeyValue))
		return false;
	RebuildHeliSpecLookupTable();
	s_bHeliSpecsInitialised = true;
	return true;
}

void
CVehicle::InitHeliSpecs(void)
{
	ReloadHeliSpecs();
}

const CHeliSpec *
CVehicle::GetHeliSpecByModel(int32 modelId)
{
	if (!VehicleConfig::Published() || !s_bHeliSpecsInitialised) return nil;
	if(modelId >= 0 && modelId < MODELINFOSIZE){
		int16 idx = s_aHeliSpecIdxByModel[modelId];
		if(idx >= 0 && idx < s_nNumHeliSpecs)
			return &s_aHeliSpecs[idx];
	}
	return nil;
}

const CHeliSpec *
CVehicle::GetHeliSpec(const CVehicle *pVeh)
{
	if(!pVeh)
		return nil;
	return GetHeliSpecByModel(pVeh->GetModelIndex());
}

void
CVehicle::InitAircraftSpecs(void)
{
	ReloadAircraftSpecs();
	InitHeliSpecs();
}

const CAircraftSpec *
CVehicle::GetAircraftSpecByModel(int32 modelId)
{
	if (!VehicleConfig::Published() || !s_bAircraftSpecsInitialised) return nil;
	if(modelId >= 0 && modelId < MODELINFOSIZE){
		int16 specIdx = s_aSpecIdxByModel[modelId];
		return (specIdx >= 0) ? &s_aAircraftSpecs[specIdx] : nil;
	}
	return nil;
}

const CAircraftSpec *
CVehicle::GetAircraftSpec(const CVehicle *pVeh)
{
	if(!pVeh)
		return nil;
	return GetAircraftSpecByModel(pVeh->GetModelIndex());
}

static const CAircraftSpec *
GetEffectiveAircraftSpec(const CVehicle *pVeh)
{
	const CAircraftSpec *spec = CVehicle::GetAircraftSpec(pVeh);
	if(spec || !pVeh)
		return spec;

	CVehicle *veh = const_cast<CVehicle*>(pVeh);
	const bool flyingCar = veh->IsCar() && !veh->IsRealHeli() &&
		(CVehicle::bAllDodosCheat || (veh->IsRealPlane() && veh->GetModelIndex() != MI_RCBARON));
	if(flyingCar || (veh->IsBoat() && CVehicle::bCheat8))
		return CVehicle::GetAircraftSpecByModel(MI_DODO);
	return nil;
}

static bool
AceCloseToGround(const CVehicle *pVeh, float probeUp, float maxAgl)
{
	const CVector &pos = const_cast<CVehicle*>(pVeh)->GetPosition();
	bool found = false;
	float gz = CWorld::FindGroundZFor3DCoord(pos.x, pos.y, pos.z + probeUp, &found);
	float agl = pos.z - gz;
	// Require ground to lie beneath (or at) origin so overhead bridges never trigger false landing
	return found && agl < maxAgl && agl >= -probeUp;
}

bool
CVehicle::IsAirborneAceCombatVehicle(const CVehicle *pVeh)
{
	if(!pVeh)
		return false;
	if(pVeh->GetStatus() != STATUS_PLAYER && pVeh->GetStatus() != STATUS_PLAYER_REMOTE)
		return false;
	if(!GetEffectiveAircraftSpec(pVeh))
		return false;

	if(pVeh->m_vehType == VEHICLE_TYPE_CAR){
		const CAutomobile *pAuto = (const CAutomobile*)pVeh;
		if(pAuto->m_nWheelsOnGround > 0 || pVeh->bIsInWater)
			return false;
		// Past 90 deg and near the surface counts as contact. Knife-edge and high inverted flight stay airborne.
		CVehicle *pMut = const_cast<CVehicle*>(pVeh);
		if(pMut->GetUp().z < -0.05f && pMut->GetPosition().z < 150.0f &&
		   AceCloseToGround(pVeh, 0.35f, 2.8f))
			return false;
		return true;
	}
	if(pVeh->m_vehType == VEHICLE_TYPE_BOAT){
		const CBoat *pBoat = (const CBoat*)pVeh;
		if(pVeh->bIsInWater || pBoat->bBoatInWater)
			return false;
		// ~22 km/h. A beached skimmer is slow; a low pass keeps flying.
		if(pVeh->m_vecMoveSpeed.Magnitude2D() < 0.12f && AceCloseToGround(pVeh, 0.35f, 2.2f))
			return false;
		return true;
	}
	return false;
}

void
CVehicle::ProcessPlayerAircraftGun(const CAircraftSpec *pSpec)
{
	if(!pSpec || !pSpec->bHasGun ||
#ifdef GTA_REPLAY
	   CReplay::IsPlayingBack() ||
#endif
	   (GetStatus() != STATUS_PLAYER && GetStatus() != STATUS_PLAYER_REMOTE)){
		for(CAceRuntimeSlot &s : s_aAceRuntimeSlots)
			if(s.pVeh == this)
				s.gun.held = false;
		CFighterVulcanTracers::SetFiringActive(this, false);
		return;
	}
	CAceRuntimeSlot *slot = GetOrAllocAceRuntimeSlot(this, pSpec->fIdleThrottle);
	if(!slot){
		CFighterVulcanTracers::SetFiringActive(this, false);
		return;
	}
	const CVector coronaPos = GetMatrix() * pSpec->vecGunOffset + GetForward() * 0.22f +
		m_vecMoveSpeed * CTimer::GetTimeStep();
	CCoronas::UpdateCoronaCoors((uint32)(uintptr)this + 95, coronaPos, 250.0f, 0.0f);
	CPad *pad = CPad::GetPad(0);
	const uint32 now = CTimer::GetTimeInMilliseconds();
	const int32 cap = pSpec->nGunMaxAmmo > 0 ? pSpec->nGunMaxAmmo : 500;
	const uint32 reload = pSpec->nGunReloadMs > 0 ? pSpec->nGunReloadMs : 15000u;
	const uint32 interval = pSpec->nGunFireIntervalMs > 0 ? pSpec->nGunFireIntervalMs : 16u;
	const bool ready = CFighterVulcanTracers::SyncAndConsumeRound(this, cap, reload, false);
	const bool held = ready && !pad->ArePlayerControlsDisabled() && (pad->GetLeftMouse() || pad->GetCircle());
	CAirFireClock &clock = slot->gun;
	const bool sustain = clock.held && CTimer::GetFrameCounter() - clock.frame <= 1u &&
		CFighterVulcanTracers::IsFiringActive(this);
	int32 rounds = 0;
	if(BeginAirFire(clock, held, now, interval)){
		while(rounds < 4 && now - clock.phaseMs >= interval){
			if(!CFighterVulcanTracers::SyncAndConsumeRound(this, cap, reload, true)){
				clock.held = false;
				break;
			}
			CommitAirRound(clock, now, interval);
			++rounds;
			CWeapon gun((eWeaponType)pSpec->nGunWeaponType, 5000);
			CVector source = GetMatrix() * pSpec->vecGunOffset + m_vecMoveSpeed * CTimer::GetTimeStep();
			gun.FireInstantHit(this, &source);
			++CStats::RoundsFiredByPlayer;
#ifdef AUDIO_OAL
			if(!pSpec->bHasJetAudio || !pSpec->szGunLoopAudioWav[0])
#endif
				DMAudio.PlayOneShot(m_audioEntityId, SOUND_WEAPON_SHOT_FIRED, 2.0f);
		}
	}
	CFighterVulcanTracers::SetFiringActive(this, rounds > 0 || (sustain && clock.held));
}

void
CVehicle::ProcessPlayerAircraftFlares(const CAircraftSpec *pSpec)
{
#ifdef FIGHTER_MISSILES
	CPad *pad = CPad::GetPad(0);
	if(pad->GetCharJustDown('X') || pad->GetMouseX1JustDown() || CPad::GetPrimaryL3JustDown())
		CFighterFlares::TryTriggerPlayerSalvo(this, pSpec);
#endif
}

static void
SetAceSlotVehicle(CAceRuntimeSlot &slot, CVehicle *pNewVeh)
{
	if(slot.pVeh == pNewVeh)
		return;
	if(slot.pVeh && IsVehiclePointerValid(slot.pVeh))
		slot.pVeh->CleanUpOldReference((CEntity**)&slot.pVeh);
	slot.gun = CAirFireClock{};
	slot.pVeh = pNewVeh;
	if(slot.pVeh)
		slot.pVeh->RegisterReference((CEntity**)&slot.pVeh);
}

static void
ClearAceRuntimeSlot(CVehicle *pVeh)
{
	if(!pVeh)
		return;
	for(int32 i = 0; i < MAX_ACE_RUNTIME_SLOTS; i++){
		if(s_aAceRuntimeSlots[i].pVeh == pVeh){
			SetAceSlotVehicle(s_aAceRuntimeSlots[i], nil);
			s_aAceRuntimeSlots[i].fThrottle = 0.0f;
			s_aAceRuntimeSlots[i].fAirbrakeDeploy = 0.0f;
			s_aAceRuntimeSlots[i].fCtrlRoll = 0.0f;
			s_aAceRuntimeSlots[i].fCtrlPitch = 0.0f;
			s_aAceRuntimeSlots[i].fCtrlYaw = 0.0f;
			s_aAceRuntimeSlots[i].nLastAccessFrame = 0;
			memset(&s_aAceRuntimeSlots[i].rockets, 0, sizeof(s_aAceRuntimeSlots[i].rockets));
		}
	}
}

static const CAceRuntimeSlot *
FindAceRuntimeSlot(const CVehicle *pVeh)
{
	if(!pVeh)
		return nil;
	for(int32 i = 0; i < MAX_ACE_RUNTIME_SLOTS; i++){
		if(s_aAceRuntimeSlots[i].pVeh == pVeh)
			return &s_aAceRuntimeSlots[i];
	}
	return nil;
}

static CAceRuntimeSlot *
GetOrAllocAceRuntimeSlot(CVehicle *pVeh, float fDefaultThrottle)
{
	if(!pVeh)
		return nil;

	uint32 curFrame = CTimer::GetFrameCounter();
	CVehicle *pPlayerVeh = FindPlayerVehicle();
	int32 emptyIdx = -1;
	int32 oldestIdx = -1;
	uint32 oldestFrame = 0xFFFFFFFF;

	for(int32 i = 0; i < MAX_ACE_RUNTIME_SLOTS; i++){
		// Reclaim slots whose CVehicle pointer is no longer valid or wrecked
		if(s_aAceRuntimeSlots[i].pVeh != nil && s_aAceRuntimeSlots[i].pVeh != pVeh){
			CVehicle *pSlotVeh = s_aAceRuntimeSlots[i].pVeh;
			if(!IsVehiclePointerValid(pSlotVeh) || pSlotVeh->GetStatus() == STATUS_WRECKED){
				SetAceSlotVehicle(s_aAceRuntimeSlots[i], nil);
				s_aAceRuntimeSlots[i].fThrottle = 0.0f;
				s_aAceRuntimeSlots[i].fAirbrakeDeploy = 0.0f;
				s_aAceRuntimeSlots[i].fCtrlRoll = 0.0f;
				s_aAceRuntimeSlots[i].fCtrlPitch = 0.0f;
				s_aAceRuntimeSlots[i].fCtrlYaw = 0.0f;
				s_aAceRuntimeSlots[i].nLastAccessFrame = 0;
				memset(&s_aAceRuntimeSlots[i].rockets, 0, sizeof(s_aAceRuntimeSlots[i].rockets));
			}
		}

		if(s_aAceRuntimeSlots[i].pVeh == pVeh){
			s_aAceRuntimeSlots[i].nLastAccessFrame = curFrame;
			return &s_aAceRuntimeSlots[i];
		}
		if(s_aAceRuntimeSlots[i].pVeh == nil){
			if(emptyIdx < 0)
				emptyIdx = i;
		}else if(s_aAceRuntimeSlots[i].pVeh != pPlayerVeh &&
		         s_aAceRuntimeSlots[i].nLastAccessFrame < oldestFrame){
			oldestFrame = s_aAceRuntimeSlots[i].nLastAccessFrame;
			oldestIdx = i;
		}
	}

	int32 fallbackIdx = (s_aAceRuntimeSlots[0].pVeh == pPlayerVeh) ? 1 : 0;
	int32 targetIdx = (emptyIdx >= 0) ? emptyIdx : ((oldestIdx >= 0) ? oldestIdx : fallbackIdx);
	SetAceSlotVehicle(s_aAceRuntimeSlots[targetIdx], pVeh);
	s_aAceRuntimeSlots[targetIdx].fThrottle = fDefaultThrottle;
	s_aAceRuntimeSlots[targetIdx].fAirbrakeDeploy = 0.0f;
	s_aAceRuntimeSlots[targetIdx].fCtrlRoll = 0.0f;
	s_aAceRuntimeSlots[targetIdx].fCtrlPitch = 0.0f;
	s_aAceRuntimeSlots[targetIdx].fCtrlYaw = 0.0f;
	s_aAceRuntimeSlots[targetIdx].nLastAccessFrame = curFrame;
	memset(&s_aAceRuntimeSlots[targetIdx].rockets, 0, sizeof(s_aAceRuntimeSlots[targetIdx].rockets));
	return &s_aAceRuntimeSlots[targetIdx];
}

float
CVehicle::GetAceCombatThrottle(const CVehicle *pVeh)
{
	if(!pVeh || !pVeh->bEngineOn || pVeh->GetStatus() == STATUS_WRECKED)
		return 0.0f;
	if(!pVeh->pDriver)
		return 0.12f;
	const CAceRuntimeSlot *pSlot = FindAceRuntimeSlot(pVeh);
	if(pSlot)
		return pSlot->fThrottle;
	const CAircraftSpec *spec = GetAircraftSpec(pVeh);
	return spec ? spec->fIdleThrottle : 0.16f;
}

void
CVehicle::SetAceCombatThrottle(CVehicle *pVeh, float throttle, float airbrake)
{
	if(!pVeh)
		return;
	CAceRuntimeSlot *pSlot = GetOrAllocAceRuntimeSlot(pVeh, Clamp(throttle, 0.0f, 1.0f));
	if(pSlot){
		pSlot->fThrottle = Clamp(throttle, 0.0f, 1.0f);
		pSlot->fAirbrakeDeploy = Clamp(airbrake, 0.0f, 1.0f);
	}
}

float
CVehicle::GetAceCombatAirbrake(const CVehicle *pVeh)
{
	if(!pVeh || pVeh->GetStatus() == STATUS_WRECKED)
		return 0.0f;
	const CAceRuntimeSlot *pSlot = FindAceRuntimeSlot(pVeh);
	return pSlot ? pSlot->fAirbrakeDeploy : 0.0f;
}

void
CVehicle::GetAceControlDeflections(const CVehicle *pVeh, float *pRoll, float *pPitch, float *pYaw)
{
	float r = 0.0f, p = 0.0f, y = 0.0f;
	if(pVeh && pVeh->GetStatus() != STATUS_WRECKED){
		const CAceRuntimeSlot *pSlot = FindAceRuntimeSlot(pVeh);
		if(pSlot){
			r = pSlot->fCtrlRoll;
			p = pSlot->fCtrlPitch;
			y = pSlot->fCtrlYaw;
		}
	}
	if(pRoll) *pRoll = r;
	if(pPitch) *pPitch = p;
	if(pYaw) *pYaw = y;
}

void
CVehicle::ResetAceCombatState(void)
{
	for(int32 i = 0; i < MAX_ACE_RUNTIME_SLOTS; i++)
		SetAceSlotVehicle(s_aAceRuntimeSlots[i], nil);
	memset(s_aAceRuntimeSlots, 0, sizeof(s_aAceRuntimeSlots));
	ResetCombatHeliState();
}

static bool
TraceBallisticRay(const CVehicle *pIgnoreVeh, const CVector &rayOrigin, const CVector &rayDir, float maxRange, CVector &outHitWorld)
{
	CVector rayEnd = rayOrigin + rayDir * maxRange;
	CColPoint colPoint;
	CEntity *hitEntity = nil;
	CEntity *prevIgnore = CWorld::pIgnoreEntity;
	CWorld::pIgnoreEntity = (CEntity*)pIgnoreVeh;
	bool bHit = CWorld::ProcessLineOfSight(rayOrigin, rayEnd, colPoint, hitEntity, true, true, true, true, false, false, false);
	CWorld::pIgnoreEntity = prevIgnore;

	float bestDist = bHit ? (colPoint.point - rayOrigin).Magnitude() : maxRange;
	outHitWorld = bHit ? colPoint.point : rayEnd;

	float baseSeaZ = 0.0f;
#ifdef EXTENDED_AIRSPACE
	baseSeaZ = CWaterLevel::GetOpenSeaBaseZ();
#endif
	if(rayDir.z < -0.005f && rayOrigin.z > baseSeaZ + 0.2f){
		float tEst = (baseSeaZ - rayOrigin.z) / rayDir.z;
		if(tEst > 1.0f && tEst < bestDist){
			CVector probePt = rayOrigin + rayDir * tEst;
			float seaZ = baseSeaZ;
			bool bSea = CWaterLevel::GetWaterLevelNoWaves(probePt.x, probePt.y, probePt.z, &seaZ);
#ifdef EXTENDED_AIRSPACE
			if(!bSea)
				bSea = CWaterLevel::GetOpenSeaLevelNoWaves(probePt.x, probePt.y, probePt.z, &seaZ);
#endif
			if(bSea){
				float tSea = (seaZ - rayOrigin.z) / rayDir.z;
				if(tSea > 1.0f && tSea < bestDist){
					CVector seaPt = rayOrigin + rayDir * tSea;
					seaPt.z = seaZ;
					outHitWorld = seaPt;
					return true;
				}
			}
		}
	}
	return bHit;
}

static void
GetUnguidedRocketStatus(const CUnguidedRocketState *state, int32 maxRockets, uint32 reloadMs,
	int32 *pOutLeft, bool *pOutReloading, float *pOutReloadProg)
{
	int32 cap = Max(1, maxRockets);
	uint32 relMs = Max(500u, reloadMs);
	int32 left = cap;
	bool reloading = false;
	float prog = 1.0f;

	if(state && state->bInitialized){
		uint32 nowMs = CTimer::GetTimeInMilliseconds();
		left = Clamp(state->nRocketsLeft, 0, cap);
		if(state->bRocketReloading){
			uint32 elapsed = nowMs - state->nRocketReloadStartMs;
			if(elapsed >= relMs){
				left = cap;
				reloading = false;
				prog = 1.0f;
			}else{
				reloading = true;
				prog = Clamp((float)elapsed / (float)relMs, 0.0f, 1.0f);
			}
		}
	}
	if(pOutLeft) *pOutLeft = left;
	if(pOutReloading) *pOutReloading = reloading;
	if(pOutReloadProg) *pOutReloadProg = prog;
}

static bool
TriggerManualUnguidedRocketReload(CUnguidedRocketState &state, int32 maxRockets, uint32 nowMs)
{
	int32 cap = Max(1, maxRockets);
	if(!state.bInitialized){
		state.nRocketsLeft = cap;
		state.bRocketReloading = false;
		state.bInitialized = true;
	}
	if(!state.bRocketReloading && state.nRocketsLeft < cap){
		state.bRocketReloading = true;
		state.fire.held = false;
		state.nRocketReloadStartMs = nowMs;
		state.nRocketsLeft = 0;
		return true;
	}
	return false;
}

static CVector
NextRocketOrigin(CVehicle *veh, const CUnguidedRocketState *s, const CVector &offset,
	const CVector *stations = nil, int32 count = 0)
{
	CVector local = offset;
	if(stations && count > 0)
		local = stations[s ? s->nRocketStep % count : 0];
	else if(s && s->bRocketAlternate)
		local.x = -local.x;
	return veh->GetMatrix() * local + veh->m_vecMoveSpeed * CTimer::GetTimeStep();
}

static void
ProcessUnguidedRocketPodStep(CVehicle *pVeh, CPed *pDriver, CUnguidedRocketState &state, bool bTriggerHeld,
	int32 rocketCapacity, uint32 rocketIntervalMs, uint32 rocketReloadMs,
	float rocketSpeed, float rocketAccel, float rocketSpread, const CVector &podOffset,
	const CVector *pStations = nil, int32 nStations = 0)
{
	if(!pVeh)
		return;
	uint32 nowMs = CTimer::GetTimeInMilliseconds();
	int32 cap = Max(1, rocketCapacity);
	uint32 relMs = Max(500u, rocketReloadMs);
	if(!state.bInitialized){
		state.nRocketsLeft = cap;
		state.bRocketReloading = false;
		state.bInitialized = true;
	}
	if(state.bRocketReloading && (uint32)(nowMs - state.nRocketReloadStartMs) >= relMs){
		state.bRocketReloading = false;
		state.nRocketsLeft = cap;
	}
	state.nRocketsLeft = Clamp(state.nRocketsLeft, 0, cap);

	const uint32 rktInt = Max(25u, rocketIntervalMs);
	const bool ready = bTriggerHeld && !state.bRocketReloading && state.nRocketsLeft > 0;
	if(!BeginAirFire(state.fire, ready, nowMs, rktInt))
		return;
	CommitAirRound(state.fire, nowMs, rktInt);
	state.nRocketsLeft--;
	if(state.nRocketsLeft <= 0){
		state.nRocketsLeft = 0;
		state.bRocketReloading = true;
		state.nRocketReloadStartMs = nowMs;
	}

	CMatrix launchMat = pVeh->GetMatrix();
	launchMat.GetPosition() = NextRocketOrigin(pVeh, &state, podOffset, pStations, nStations);
	if(pStations && nStations > 0)
		state.nRocketStep = (uint8)((state.nRocketStep + 1) % nStations);
	else
		state.bRocketAlternate = !state.bRocketAlternate;

	float spreadR = (CGeneral::GetRandomNumberInRange(-1.0f, 1.0f) + CGeneral::GetRandomNumberInRange(-1.0f, 1.0f)) * 0.5f * rocketSpread;
	float spreadU = (CGeneral::GetRandomNumberInRange(-1.0f, 1.0f) + CGeneral::GetRandomNumberInRange(-1.0f, 1.0f)) * 0.5f * rocketSpread;
	CVector launchDir = pVeh->GetForward() + pVeh->GetRight() * spreadR + pVeh->GetUp() * spreadU;
	launchDir.Normalise();

	RpAtomic *pRocketAtomic = nil;
	int32 atomicModelId = -1;
	CBaseModelInfo *pMisMi = CModelInfo::GetModelInfo(MI_MISSILE);
	if(pMisMi && pMisMi->GetRwObject() && RwObjectGetType(pMisMi->GetRwObject()) == rpATOMIC){
		pRocketAtomic = (RpAtomic*)pMisMi->GetRwObject();
		atomicModelId = MI_MISSILE;
	}

	float fwdSpeed = Max(0.0f, DotProduct(pVeh->m_vecMoveSpeed, pVeh->GetForward()));
#ifdef FIGHTER_MISSILES
#ifdef ACE_COMBAT_MISSILE_FCS
	CFighterMissiles::Spawn(pRocketAtomic, launchMat, launchDir, fwdSpeed, pVeh, pDriver, nil,
		rocketSpeed, 0.0f, 0.0f, rocketAccel, atomicModelId, true);
#else
	CFighterMissiles::Spawn(pRocketAtomic, launchMat, launchDir, fwdSpeed, pVeh, pDriver,
		rocketSpeed, 0.0f, 0.0f, rocketAccel, atomicModelId, true);
#endif
#endif
	CStats::RoundsFiredByPlayer++;
	DMAudio.PlayOneShot(pVeh->m_audioEntityId, SOUND_WEAPON_SHOT_FIRED, 1.0f);
}

void
CVehicle::GetAircraftRocketHudStatus(const CVehicle *pVeh, int32 maxRockets, uint32 reloadMs,
	int32 *pOutLeft, bool *pOutReloading, float *pOutReloadProg)
{
	const CAceRuntimeSlot *slot = FindAceRuntimeSlot(pVeh);
	GetUnguidedRocketStatus(slot ? &slot->rockets : nil, maxRockets, reloadMs, pOutLeft, pOutReloading, pOutReloadProg);
}

bool
CVehicle::ComputeAircraftRocketCCIP(const CVehicle *pVeh, const CAircraftSpec *pSpec, CVector &outImpactWorld)
{
	if(!pVeh || !pSpec || !pSpec->bHasRockets)
		return false;
	CVehicle *veh = (CVehicle*)pVeh;
	const CAceRuntimeSlot *slot = FindAceRuntimeSlot(pVeh);
	const CVector podCenter = NextRocketOrigin(veh, slot ? &slot->rockets : nil,
		pSpec->vecRocketPodOffset, pSpec->aRocketStations, (int32)pSpec->nRocketStations);
	CVector fwd = veh->GetForward();
	fwd.Normalise();
	return TraceBallisticRay(pVeh, podCenter, fwd, 460.0f, outImpactWorld);
}

void
CVehicle::ProcessPlayerAircraftManualReload(const CAircraftSpec *pSpec)
{
	if(!pSpec || (GetStatus() != STATUS_PLAYER && GetStatus() != STATUS_PLAYER_REMOTE))
		return;
	CPad *pad = CPad::GetPad(0);
	if(pad->ArePlayerControlsDisabled() || (!pad->GetCharJustDown('C') && !pad->GetMouseX2JustDown()))
		return;

	bool triggered = false;
	if(pSpec->bHasGun){
		int32 maxAmmo = (pSpec->nGunMaxAmmo > 0) ? pSpec->nGunMaxAmmo : 500;
		uint32 reloadMs = (pSpec->nGunReloadMs > 0) ? pSpec->nGunReloadMs : 15000;
		if(CFighterVulcanTracers::TriggerManualReload(this, maxAmmo, reloadMs))
			triggered = true;
	}
#ifdef FIGHTER_MISSILES
	if(pSpec->bHasRockets){
		CAceRuntimeSlot *slot = GetOrAllocAceRuntimeSlot(this, pSpec->fIdleThrottle);
		if(slot && TriggerManualUnguidedRocketReload(slot->rockets, pSpec->nRocketCapacity, CTimer::GetTimeInMilliseconds()))
			triggered = true;
	}
#endif
	if(triggered)
		DMAudio.PlayFrontEndSound(SOUND_FRONTEND_HIGHLIGHT_OPTION, 0);
}

void
CVehicle::ProcessPlayerAircraftRockets(const CAircraftSpec *pSpec)
{
#ifdef FIGHTER_MISSILES
	if(!pSpec || !pSpec->bHasRockets || (GetStatus() != STATUS_PLAYER && GetStatus() != STATUS_PLAYER_REMOTE))
		return;
	CAceRuntimeSlot *slot = GetOrAllocAceRuntimeSlot(this, pSpec->fIdleThrottle);
	if(!slot)
		return;
	CPad *pad = CPad::GetPad(0);
	bool wantRocket = false;
	if(!pad->ArePlayerControlsDisabled()){
#if defined(XINPUT) && defined(GTA_PC_CONTROLS) && defined(DETECT_PAD_INPUT_SWITCH)
		if(CPad::IsAffectedByController)
			wantRocket = CPad::GetPrimaryFlightRT(false);
		else
#endif
			wantRocket = (pad->GetChar(' ') != 0);
	}
	ProcessUnguidedRocketPodStep(this, pDriver, slot->rockets, wantRocket,
		pSpec->nRocketCapacity, pSpec->nRocketIntervalMs, pSpec->nRocketReloadMs,
		pSpec->fRocketSpeed, pSpec->fRocketAccel, pSpec->fRocketSpread, pSpec->vecRocketPodOffset,
		pSpec->aRocketStations, (int32)pSpec->nRocketStations);
#else
	(void)pSpec;
#endif
}

#define MAX_HELI_RUNTIME_SLOTS 8
struct CHeliRuntimeSlot
{
	CVehicle *pVeh;
	CUnguidedRocketState rockets;
	CAirFireClock gun;
	uint32 nLastAccessFrame;
	uint32 nAutoTargetCacheFrame;
	bool bAutoTargetCacheHit;
	CVector vecAutoTargetCacheMuzzle;
	CVector vecAutoTargetCachePos;
	CEntity *pAutoTargetCacheEnt;
};
static CHeliRuntimeSlot s_aHeliRuntimeSlots[MAX_HELI_RUNTIME_SLOTS];

static void
SetHeliSlotVehicle(CHeliRuntimeSlot &slot, CVehicle *pVeh)
{
	if(slot.pVeh != pVeh){
		if(slot.pVeh)
			slot.pVeh->CleanUpOldReference((CEntity**)&slot.pVeh);
		slot.pVeh = pVeh;
		if(slot.pVeh)
			slot.pVeh->RegisterReference((CEntity**)&slot.pVeh);
	}
}

static void
SetHeliSlotAutoTarget(CHeliRuntimeSlot &slot, CEntity *pEnt)
{
	if(slot.pAutoTargetCacheEnt != pEnt){
		if(slot.pAutoTargetCacheEnt)
			slot.pAutoTargetCacheEnt->CleanUpOldReference(&slot.pAutoTargetCacheEnt);
		slot.pAutoTargetCacheEnt = pEnt;
		if(slot.pAutoTargetCacheEnt)
			slot.pAutoTargetCacheEnt->RegisterReference(&slot.pAutoTargetCacheEnt);
	}
}

static void
ClearHeliRuntimeSlot(CVehicle *pVeh)
{
	if(!pVeh)
		return;
	for(int32 i = 0; i < MAX_HELI_RUNTIME_SLOTS; i++){
		if(s_aHeliRuntimeSlots[i].pVeh == pVeh){
			SetHeliSlotAutoTarget(s_aHeliRuntimeSlots[i], nil);
			SetHeliSlotVehicle(s_aHeliRuntimeSlots[i], nil);
			memset(&s_aHeliRuntimeSlots[i], 0, sizeof(s_aHeliRuntimeSlots[i]));
		}
	}
}

static CHeliRuntimeSlot *
FindHeliRuntimeSlot(const CVehicle *pVeh)
{
	if(!pVeh)
		return nil;
	for(int32 i = 0; i < MAX_HELI_RUNTIME_SLOTS; i++){
		if(s_aHeliRuntimeSlots[i].pVeh == pVeh)
			return &s_aHeliRuntimeSlots[i];
	}
	return nil;
}

static CHeliRuntimeSlot *
GetOrAllocHeliRuntimeSlot(CVehicle *pVeh, const CHeliSpec *pSpec)
{
	if(!pVeh || !pSpec)
		return nil;
	uint32 curFrame = CTimer::GetFrameCounter();
	int32 freeIdx = -1;
	int32 oldestIdx = 0;
	for(int32 i = 0; i < MAX_HELI_RUNTIME_SLOTS; i++){
		if(s_aHeliRuntimeSlots[i].pVeh == pVeh){
			s_aHeliRuntimeSlots[i].nLastAccessFrame = curFrame;
			return &s_aHeliRuntimeSlots[i];
		}
		if(!s_aHeliRuntimeSlots[i].pVeh && freeIdx < 0)
			freeIdx = i;
		if(s_aHeliRuntimeSlots[i].nLastAccessFrame < s_aHeliRuntimeSlots[oldestIdx].nLastAccessFrame)
			oldestIdx = i;
	}
	int32 targetIdx = (freeIdx >= 0) ? freeIdx : oldestIdx;
	SetHeliSlotAutoTarget(s_aHeliRuntimeSlots[targetIdx], nil);
	SetHeliSlotVehicle(s_aHeliRuntimeSlots[targetIdx], nil);
	memset(&s_aHeliRuntimeSlots[targetIdx], 0, sizeof(CHeliRuntimeSlot));
	SetHeliSlotVehicle(s_aHeliRuntimeSlots[targetIdx], pVeh);
	s_aHeliRuntimeSlots[targetIdx].rockets.nRocketsLeft = Max(1, pSpec->nRocketCapacity);
	s_aHeliRuntimeSlots[targetIdx].rockets.bInitialized = true;
	s_aHeliRuntimeSlots[targetIdx].nLastAccessFrame = curFrame;
	return &s_aHeliRuntimeSlots[targetIdx];
}

void
CVehicle::ResetCombatHeliState(void)
{
	for(int32 i = 0; i < MAX_HELI_RUNTIME_SLOTS; i++){
		SetHeliSlotAutoTarget(s_aHeliRuntimeSlots[i], nil);
		SetHeliSlotVehicle(s_aHeliRuntimeSlots[i], nil);
	}
	memset(s_aHeliRuntimeSlots, 0, sizeof(s_aHeliRuntimeSlots));
	ResetHeliYawRampState();
}

bool
CVehicle::ComputeCombatHeliRocketCCIP(const CVehicle *pHeli, const CHeliSpec *pSpec, CVector &outImpactWorld)
{
	if(!pHeli || !pSpec || !pSpec->bHasRockets)
		return false;
	CVehicle *veh = (CVehicle*)pHeli;
	const CHeliRuntimeSlot *slot = FindHeliRuntimeSlot(pHeli);
	const CVector podCenter = NextRocketOrigin(veh, slot ? &slot->rockets : nil, pSpec->vecRocketPodOffset);
	CVector fwd = veh->GetForward();
	fwd.Normalise();
	return TraceBallisticRay(pHeli, podCenter, fwd, 420.0f, outImpactWorld);
}

static bool
HeliGunVehicleEligible(CVehicle *v)
{
	if(!v->bIsVisible || !v->m_rwObject || v->GetStatus() == STATUS_WRECKED || v->m_fHealth <= 0.0f)
		return false;
	if(v->IsPlane()){
		const int16 id = v->GetModelIndex();
		return (id == MI_AIRTRAIN || id == MI_DEADDODO) && !static_cast<CPlane *>(v)->m_bHasBeenHit;
	}
	if(v->IsHeli()){
		CHeli *h = static_cast<CHeli *>(v);
		return h->m_heliStatus != 2 && h->m_heliStatus != 3 && h->bCanBeDamaged && !h->bBulletProof;
	}
#ifdef AIR_UNIT_MANAGER
	if(CAirUnitMgr::IsManagedVehicle(v))
		return CAirUnitMgr::IsTargetableVehicle(v);
#endif
	return true;
}

static bool
HeliGunPathClear(CVehicle *self, CEntity *candidate, const CVector &from, const CVector &to)
{
	CEntity *first = nil;
	CColPoint point;
	return !CWorld::TraceAircraftGun(self, from, to, point, first) || first == candidate;
}

bool
CVehicle::ComputeCombatHeliGunAutoTarget(const CVehicle *pHeli, const CHeliSpec *pSpec,
	const CVector &muzzlePos, CVector &outTargetPos, CEntity **pOutEntity)
{
	if(!pHeli || !pSpec || !pSpec->bHasGun || !pSpec->bGunAutoAim)
		return false;

	CVehicle *self = (CVehicle*)pHeli;
	uint32 curFrame = CTimer::GetFrameCounter();
	CHeliRuntimeSlot *cacheSlot = FindHeliRuntimeSlot(pHeli);
	if(cacheSlot && cacheSlot->nAutoTargetCacheFrame == curFrame &&
	   cacheSlot->vecAutoTargetCacheMuzzle == muzzlePos && cacheSlot->bAutoTargetCacheHit){
		CEntity *cached = cacheSlot->pAutoTargetCacheEnt;
		if(cached && IsEntityPointerValid(cached) &&
		   ((cached->IsVehicle() && HeliGunVehicleEligible(static_cast<CVehicle *>(cached))) ||
		    (cached->IsPed() && !static_cast<CPed *>(cached)->DyingOrDead())) &&
		   HeliGunPathClear(self, cached, muzzlePos, cacheSlot->vecAutoTargetCachePos)){
			outTargetPos = cacheSlot->vecAutoTargetCachePos;
			if(pOutEntity)
				*pOutEntity = cached;
			return true;
		}
	}

	float maxRange = Clamp(pSpec->fGunRange, 30.0f, 600.0f);
	float maxRangeSq = SQR(maxRange);
	float cosMaxCone = Cos(DEGTORAD(Clamp(pSpec->fGunAutoAimDeg, 4.0f, 45.0f)));

	CVector fwd = self->GetForward();
	fwd.Normalise();
	CPed *playerPed = FindPlayerPed();

	CEntity *bestEnt = nil;
	CVector bestPos(0.0f, 0.0f, 0.0f);
	float bestScore = 1e9f;

	auto evalCandidate = [&](CEntity *cand, const CVector &candPos, int32 priorityTier) {
		CVector to = candPos - muzzlePos;
		float dSq = to.MagnitudeSqr();
		if(dSq < SQR(6.0f) || dSq > maxRangeSq)
			return;
		float d = Sqrt(dSq);
		float dot = DotProduct(fwd, to * (1.0f / d));
		if(dot < cosMaxCone)
			return;
		// Lower score wins: tier weight dominates so cops/vehicles beat random pedestrians
		float score = (float)priorityTier * 1.5f + (1.0f - dot) * 4.0f + (d / maxRange) * 0.35f;
		if(score >= bestScore)
			return;
		if(!HeliGunPathClear(self, cand, muzzlePos, candPos))
			return;
		bestScore = score;
		bestEnt = cand;
		bestPos = candPos;
	};

	auto isHostilePed = [&](const CPed *ped) -> bool {
		return ped && (ped->m_nPedType == PEDTYPE_COP ||
		               ped->m_pSeekTarget == playerPed || ped->m_pSeekTarget == self);
	};

	// 1. Vehicles (police cars, boats, CHeli, real/managed enemy aircraft, traffic)
	int32 vehPoolSize = CPools::GetVehiclePool()->GetSize();
	for(int32 i = 0; i < vehPoolSize; i++){
		CVehicle *v = CPools::GetVehiclePool()->GetSlot(i);
		if(!v || v == self || !HeliGunVehicleEligible(v))
			continue;
		int32 tier = 2; // neutral vehicle
		if(v->IsHeli()){
			tier = 0; // hostile police/scripted heli
		}else if(v->bIsLawEnforcer || v->GetModelIndex() == MI_PREDATOR ||
		         v->GetModelIndex() == MI_RHINO || v->GetModelIndex() == MI_BARRACKS
		         || CGroundVehicleMgr::IsPriorityMilitaryTarget(v)
		        ){
			tier = 0; // hostile law enforcement / military vehicle
		}
#ifdef AIR_UNIT_MANAGER
		else if(CAirUnitMgr::IsHostileFighter(v)){
			tier = 0; // hostile airborne unit
		}
#endif
		else if((v->IsRealHeli() || v->IsRealPlane()) && v->pDriver && !v->pDriver->IsPlayer() &&
		        isHostilePed(v->pDriver)){
			tier = 0; // hostile piloted aircraft
		}
		evalCandidate(v, v->GetPosition(), tier);
	}

	// 2. Peds (cops & hostile shooters prioritized over civilians)
	int32 pedPoolSize = CPools::GetPedPool()->GetSize();
	for(int32 i = 0; i < pedPoolSize; i++){
		CPed *p = CPools::GetPedPool()->GetSlot(i);
		if(!p || p == playerPed || p->DyingOrDead() || p->bInVehicle || p->m_attachedTo == self)
			continue;
		int32 tier = isHostilePed(p) ? 1 : 3;
		evalCandidate(p, p->GetPosition() + CVector(0.0f, 0.0f, 0.25f), tier);
	}

	if(cacheSlot){
		cacheSlot->nAutoTargetCacheFrame = curFrame;
		cacheSlot->vecAutoTargetCacheMuzzle = muzzlePos;
		cacheSlot->bAutoTargetCacheHit = (bestEnt != nil);
		cacheSlot->vecAutoTargetCachePos = bestPos;
		SetHeliSlotAutoTarget(*cacheSlot, bestEnt);
	}

	if(!bestEnt)
		return false;
	outTargetPos = bestPos;
	if(pOutEntity)
		*pOutEntity = bestEnt;
	return true;
}

void
CVehicle::GetHeliRocketHudStatus(const CVehicle *pHeli, int32 maxRockets, uint32 reloadMs,
	int32 *pOutLeft, bool *pOutReloading, float *pOutReloadProg)
{
	const CHeliRuntimeSlot *slot = FindHeliRuntimeSlot(pHeli);
	GetUnguidedRocketStatus(slot ? &slot->rockets : nil, maxRockets, reloadMs, pOutLeft, pOutReloading, pOutReloadProg);
}

void
CVehicle::ProcessCombatHeliWeapons(const CHeliSpec *pSpec)
{
	if(!pSpec || pSpec->bIsRcHeli)
		return;
#ifdef AUDIO_OAL
	const bool bUseNativeMinigunSfx = (pSpec->nGunWeaponType == WEAPONTYPE_MINIGUN && !pSpec->szGunLoopAudioWav[0]);
#else
	const bool bUseNativeMinigunSfx = (pSpec->nGunWeaponType == WEAPONTYPE_MINIGUN);
#endif
	if(pSpec->bHasGun){
		const CVector coronaPos = GetMatrix() * pSpec->vecGunOffset + GetForward() * 0.22f + m_vecMoveSpeed * CTimer::GetTimeStep();
		CCoronas::UpdateCoronaCoors((uint32)(uintptr)this + 95, coronaPos, 250.0f, 0.0f);
	}
	CPad *pad = CPad::GetPad(0);
	if(GetStatus() != STATUS_PLAYER || !pad || pad->ArePlayerControlsDisabled()){
		if(CHeliRuntimeSlot *old = FindHeliRuntimeSlot(this)){
			old->gun.held = false;
			old->rockets.fire.held = false;
		}
		if(pSpec->bHasGun){
			const bool bWasGunFiring = CFighterVulcanTracers::IsFiringActive(this);
			CFighterVulcanTracers::SetFiringActive(this, false);
			if(bWasGunFiring && bUseNativeMinigunSfx)
				DMAudio.PlayOneShot(m_audioEntityId, SOUND_WEAPON_MINIGUN_3, 0.0f);
		}
		return;
	}

	CHeliRuntimeSlot *slot = GetOrAllocHeliRuntimeSlot(this, pSpec);
	if(!slot)
		return;
	uint32 nowMs = CTimer::GetTimeInMilliseconds();

	// C key or Mouse X2 manual tactical reload for both 30mm cannon and rocket pods (avoids 'R' radio station conflict)
	if(pad->GetCharJustDown('C') || pad->GetMouseX2JustDown()){
		bool triggered = false;
		if(pSpec->bHasGun && CFighterVulcanTracers::TriggerManualReload(this, pSpec->nGunMaxAmmo, pSpec->nGunReloadMs))
			triggered = true;
		if(pSpec->bHasRockets && TriggerManualUnguidedRocketReload(slot->rockets, pSpec->nRocketCapacity, nowMs))
			triggered = true;
		if(triggered)
			DMAudio.PlayFrontEndSound(SOUND_FRONTEND_HIGHLIGHT_OPTION, 0);
	}

	// 1) LMB / LCtrl: 30mm M230 / MG with smart auto-tracking + 30mm tracers/VFX/audio
	if(pSpec->bHasGun){
		bool wantGun = (pad->GetCarGunFired() != 0);
		uint32 fireInt = Max(10u, pSpec->nGunFireIntervalMs);
		bool firedAny = false;
		if(BeginAirFire(slot->gun, wantGun, nowMs, fireInt)){
			int32 roundsThisStep = 0;
			while(roundsThisStep < 4 && nowMs - slot->gun.phaseMs >= fireInt){
				if(!CFighterVulcanTracers::SyncAndConsumeRound(this, pSpec->nGunMaxAmmo, pSpec->nGunReloadMs, true)){
					slot->gun.held = false;
					break;
				}
				CommitAirRound(slot->gun, nowMs, fireInt);
				roundsThisStep++;
				firedAny = true;
				CWeapon gun((eWeaponType)pSpec->nGunWeaponType, 5000);
				CVector source = GetMatrix() * pSpec->vecGunOffset + m_vecMoveSpeed * CTimer::GetTimeStep();
				gun.FireInstantHit(this, &source);
				gun.AddGunshell(this, source, CVector2D(0.0f, 0.1f), 0.025f);
				CStats::RoundsFiredByPlayer++;
				if(!bUseNativeMinigunSfx
#ifdef AUDIO_OAL
				   && !pSpec->szGunLoopAudioWav[0]
#endif
				  )
					DMAudio.PlayOneShot(m_audioEntityId, SOUND_WEAPON_SHOT_FIRED, 2.0f);
			}
		}
		if(!firedAny)
			CFighterVulcanTracers::SyncAndConsumeRound(this, pSpec->nGunMaxAmmo, pSpec->nGunReloadMs, false);

		int32 roundsLeft = 0;
		bool isReloading = false;
		CFighterVulcanTracers::GetGunHudStatus(this, pSpec->nGunMaxAmmo, pSpec->nGunReloadMs, &roundsLeft, &isReloading, nil);
		if(isReloading) slot->gun.held = false;
		const bool bWasGunFiring = CFighterVulcanTracers::IsFiringActive(this);
		const bool bNowGunFiring = wantGun && !isReloading && roundsLeft > 0;
		CFighterVulcanTracers::SetFiringActive(this, bNowGunFiring);
		if(bUseNativeMinigunSfx){
			if(bNowGunFiring)
				DMAudio.PlayOneShot(m_audioEntityId, SOUND_WEAPON_MINIGUN_ATTACK, 0.0f);
			else if(bWasGunFiring)
				DMAudio.PlayOneShot(m_audioEntityId, SOUND_WEAPON_MINIGUN_3, 0.0f);
		}
	}

	// 2) Handbrake (default Space): 20-round fast alternating L/R unguided rockets along nose axis
	if(pSpec->bHasRockets){
		ProcessUnguidedRocketPodStep(this, pDriver, slot->rockets, (pad->GetHandBrake() != 0),
			pSpec->nRocketCapacity, pSpec->nRocketIntervalMs, pSpec->nRocketReloadMs,
			pSpec->fRocketSpeed, pSpec->fRocketAccel, pSpec->fRocketSpread, pSpec->vecRocketPodOffset);
	}
}

#ifdef GTA_REPLAY
static int32 s_aAceReplayVehRefs[MAX_ACE_RUNTIME_SLOTS];
static int32 s_aHeliReplayVehRefs[MAX_HELI_RUNTIME_SLOTS];
static int32 s_heliYawRampReplayRef = -1;
static bool s_bAceReplayBackupValid = false;

void
CVehicle::SaveAceRuntimeForReplay(void)
{
	CVehiclePool *pPool = CPools::GetVehiclePool();
	for(int32 i = 0; i < MAX_ACE_RUNTIME_SLOTS; i++){
		int32 ref = -1;
		CVehicle *pVeh = s_aAceRuntimeSlots[i].pVeh;
		if(pVeh && pPool && pPool->GetJustIndex_NoFreeAssert(pVeh) >= 0)
			ref = CPools::GetVehicleRef(pVeh);
		s_aAceReplayVehRefs[i] = ref;
	}
	for(int32 i = 0; i < MAX_HELI_RUNTIME_SLOTS; i++){
		CHeliRuntimeSlot &slot = s_aHeliRuntimeSlots[i];
		SetHeliSlotAutoTarget(slot, nil);
		slot.nAutoTargetCacheFrame = 0;

		int32 ref = -1;
		CVehicle *pVeh = slot.pVeh;
		if(pVeh && pPool && pPool->GetJustIndex_NoFreeAssert(pVeh) >= 0)
			ref = CPools::GetVehicleRef(pVeh);
		s_aHeliReplayVehRefs[i] = ref;
	}
	s_heliYawRampReplayRef = -1;
	if(s_heliYawRamp.pVeh && pPool && pPool->GetJustIndex_NoFreeAssert(s_heliYawRamp.pVeh) >= 0)
		s_heliYawRampReplayRef = CPools::GetVehicleRef(s_heliYawRamp.pVeh);
	s_bAceReplayBackupValid = true;
}

void
CVehicle::RestoreAceRuntimeAfterReplay(void)
{
	if(!s_bAceReplayBackupValid)
		return;
	s_bAceReplayBackupValid = false;
	for(CAceRuntimeSlot &s : s_aAceRuntimeSlots){
		s.gun.held = false;
		s.rockets.fire.held = false;
	}
	for(CHeliRuntimeSlot &s : s_aHeliRuntimeSlots){
		s.gun.held = false;
		s.rockets.fire.held = false;
	}
	for(int32 i = 0; i < MAX_ACE_RUNTIME_SLOTS; i++){
		int32 ref = s_aAceReplayVehRefs[i];
		CVehicle *pVeh = (ref >= 0 && CPools::GetVehiclePool()) ? CPools::GetVehicle(ref) : nil;
		if(pVeh && IsVehiclePointerValid(pVeh)){
			pVeh->CleanUpOldReference((CEntity**)&s_aAceRuntimeSlots[i].pVeh);
			s_aAceRuntimeSlots[i].pVeh = pVeh;
			pVeh->RegisterReference((CEntity**)&s_aAceRuntimeSlots[i].pVeh);
		}else{
			s_aAceRuntimeSlots[i].pVeh = nil;
		}
	}
	for(int32 i = 0; i < MAX_HELI_RUNTIME_SLOTS; i++){
		int32 ref = s_aHeliReplayVehRefs[i];
		CVehicle *pVeh = (ref >= 0 && CPools::GetVehiclePool()) ? CPools::GetVehicle(ref) : nil;
		if(pVeh && IsVehiclePointerValid(pVeh)){
			pVeh->CleanUpOldReference((CEntity**)&s_aHeliRuntimeSlots[i].pVeh);
			s_aHeliRuntimeSlots[i].pVeh = pVeh;
			pVeh->RegisterReference((CEntity**)&s_aHeliRuntimeSlots[i].pVeh);
		}else{
			s_aHeliRuntimeSlots[i].pVeh = nil;
		}
	}
	if(s_heliYawRampReplayRef >= 0 && CPools::GetVehiclePool()){
		CVehicle *pRampVeh = CPools::GetVehicle(s_heliYawRampReplayRef);
		if(pRampVeh && IsVehiclePointerValid(pRampVeh))
			pRampVeh->CleanUpOldReference((CEntity**)&s_heliYawRamp.pVeh);
	}
	s_heliYawRampReplayRef = -1;
	s_heliYawRamp.pVeh = nil;
	s_heliYawRamp.fRamp = 0.0f;
	s_heliYawRamp.nSign = 0;
}
#endif

static void
UpdateAceControlSurfaceSmooth(CAceRuntimeSlot *pSlot, float dt, float rollInput, float pitchCmd, float yawTarget)
{
	float fCtrlAlpha = 1.0f - Pow(0.70f, dt);
	pSlot->fCtrlRoll  = Clamp(pSlot->fCtrlRoll  + (rollInput - pSlot->fCtrlRoll)  * fCtrlAlpha, -1.0f, 1.0f);
	pSlot->fCtrlPitch = Clamp(pSlot->fCtrlPitch + (pitchCmd  - pSlot->fCtrlPitch) * fCtrlAlpha, -1.0f, 1.0f);
	pSlot->fCtrlYaw   = Clamp(pSlot->fCtrlYaw   + (yawTarget - pSlot->fCtrlYaw)   * fCtrlAlpha, -1.0f, 1.0f);
}

static void
AceCombatFlyingControl(CVehicle *pVeh, eFlightModel flightModel)
{
	if(pVeh->GetStatus() != STATUS_PLAYER && pVeh->GetStatus() != STATUS_PLAYER_REMOTE)
		return;

	if(pVeh->GetModelIndex() == MI_RCBARON && !pVeh->IsPlayerRCBaron())
		return;

	float dt = CTimer::GetTimeStep();
	if(dt <= 0.0f)
		return;

	const CAircraftSpec *spec = GetEffectiveAircraftSpec(pVeh);
	if(!spec)
		return;

	CPad *pad = CPad::GetPad(0);

	// 1. Expert Controls 3-Axis + Throttle/Airbrake input mapping (Keyboard + XInput)
	float fThrottleInput = Clamp(pad->GetAccelerate() / 255.0f, 0.0f, 1.0f);
	float fBrakeInput = Clamp(pad->GetBrake() / 255.0f, 0.0f, 1.0f);
	float fRollInput = Clamp(pad->GetSteeringLeftRight() / 128.0f, -1.0f, 1.0f);

	float fPitchInput = Clamp(pad->GetSteeringUpDown() / 128.0f, -1.0f, 1.0f);
#ifdef FREE_CAM
	if(!CCamera::bFreeCam || !CPad::IsAffectedByController)
#endif
	{
		if(Abs(pad->GetCarGunUpDown()) > 1)
			fPitchInput = Clamp(-pad->GetCarGunUpDown() / 128.0f, -1.0f, 1.0f);
	}
#ifdef INVERT_FLIGHT_PITCH
	float fPitchCmd = fPitchInput;
#else
	float fPitchCmd = -fPitchInput;
#endif

	float fYawInput = 0.0f;
#ifdef XINPUT
	if(!CPad::IsAffectedByController)
#endif
	{
		if(pad->GetLookLeft())
			fYawInput = -1.0f;
		else if(pad->GetLookRight())
			fYawInput = 1.0f;
	}
#ifdef XINPUT
	if(fYawInput == 0.0f && !pad->ArePlayerControlsDisabled() && CPad::IsAffectedByController){
		if(pad->NewState.LeftShoulder1 && !pad->NewState.RightShoulder1)
			fYawInput = -1.0f;
		else if(pad->NewState.RightShoulder1 && !pad->NewState.LeftShoulder1)
			fYawInput = 1.0f;
	}
#endif
#ifdef FREE_CAM
	if(fYawInput == 0.0f && (!CCamera::bFreeCam || !CPad::IsAffectedByController))
#else
	if(fYawInput == 0.0f)
#endif
	{
		if(Abs(pad->GetCarGunLeftRight()) > 1)
			fYawInput = Clamp(pad->GetCarGunLeftRight() / 128.0f, -1.0f, 1.0f);
	}

	// Per-vehicle persistent flight state (16-slot external table, zero CVehicle struct overhead)
	CAceRuntimeSlot *pSlot = GetOrAllocAceRuntimeSlot(pVeh, spec->fIdleThrottle);
	float &fAceThrottle = pSlot->fThrottle;
	float &fAirbrakeDeploy = pSlot->fAirbrakeDeploy;
	fAirbrakeDeploy += (fBrakeInput - fAirbrakeDeploy) * (1.0f - Pow(0.75f, dt));
	fAirbrakeDeploy = Clamp(fAirbrakeDeploy, 0.0f, 1.0f);

	CVector vecFwd = pVeh->GetForward();
	vecFwd.Normalise();
	float fForwSpeed = DotProduct(pVeh->m_vecMoveSpeed, vecFwd);

	// 2. Surface (Runway / Water) Takeoff & Landing Transition
	bool bOnSurface = !CVehicle::IsAirborneAceCombatVehicle(pVeh);

	float fMaxAirSpeed = Max(spec->fMaxAirSpeed, spec->fCruiseSpeed * 1.4f);
	float fThrustAccel = spec->fThrustAccel;

	if(bOnSurface){
		float fYawSurfaceTarget = Clamp(fYawInput + 0.55f * fRollInput, -1.0f, 1.0f);
		UpdateAceControlSurfaceSmooth(pSlot, dt, fRollInput, fPitchCmd, fYawSurfaceTarget);

		if(fThrottleInput > 0.01f)
			fAceThrottle = Min(1.0f, fAceThrottle + spec->fGroundSpoolRate * fThrottleInput * dt);
		else if(fBrakeInput > 0.01f)
			fAceThrottle = Max(0.0f, fAceThrottle - 0.06f * fBrakeInput * dt);
		else
			fAceThrottle = Max(0.0f, fAceThrottle - 0.03f * dt);

		// Forward jet/propeller taxi & takeoff thrust on runway/water
		if(fThrottleInput > 0.01f){
			float fSurfaceThrust = spec->fGroundThrust * fAceThrottle;
			if(fForwSpeed < Max(spec->fTakeoffSpeed * 1.35f, fMaxAirSpeed * 0.55f))
				pVeh->ApplyMoveForce(vecFwd * (fSurfaceThrust * pVeh->m_fMass * dt));
		}

		// Water rudder & runway aerodynamic rudder yaw trim
		float fSurfaceYaw = -fYawInput;
		if(pVeh->IsBoat() && fSurfaceYaw == 0.0f)
			fSurfaceYaw = -fRollInput * 0.85f;
		if(fSurfaceYaw != 0.0f && Abs(fForwSpeed) > 0.02f){
			CVector vecLocalTurn = Multiply3x3(pVeh->m_vecTurnSpeed, pVeh->GetMatrix());
			float fTargetYaw = fSurfaceYaw * (spec->fYawRate * spec->fSurfaceYawMult) *
			                   Clamp(Abs(fForwSpeed) / Max(spec->fTakeoffSpeed, 0.25f), 0.35f, 1.0f);
			vecLocalTurn.z += (fTargetYaw - vecLocalTurn.z) * (1.0f - Pow(spec->fYawDamping, dt));
			pVeh->m_vecTurnSpeed = Multiply3x3(pVeh->GetMatrix(), vecLocalTurn);
		}

		// Rotation & liftoff when pulling up above rotate/takeoff speed
		if(spec->bTwoStageTakeoff){
			if(fForwSpeed >= spec->fRotateSpeed && fPitchCmd > 0.1f && fBrakeInput < 0.1f){
				// Phase 1 (Rotate): smoothly raise the nose up to takeoff attitude without an instant vertical snap
				float fPitchCap = Clamp((0.26f - vecFwd.z) / 0.14f, 0.0f, 1.0f);
				if(fPitchCap > 0.0f){
					CVector vecLocalTurn = Multiply3x3(pVeh->m_vecTurnSpeed, pVeh->GetMatrix());
					float fTargetRot = fPitchCmd * spec->fPitchRate * spec->fRotatePitchMult * fPitchCap;
					vecLocalTurn.x += (fTargetRot - vecLocalTurn.x) * (1.0f - Pow(spec->fPitchDamping, dt));
					pVeh->m_vecTurnSpeed = Multiply3x3(pVeh->GetMatrix(), vecLocalTurn);
				}

				// Phase 2 (Liftoff): progressive aerodynamic wing lift once past liftoff speed with nose-up attitude
				float fMinAttitude = pVeh->IsBoat() ? 0.015f : 0.04f;
				if(fForwSpeed >= spec->fTakeoffSpeed && fAceThrottle > 0.35f && vecFwd.z > fMinAttitude){
					float fOverSpeed = Clamp((fForwSpeed - spec->fTakeoffSpeed) / Max(spec->fTakeoffSpeed * 0.40f, 0.20f), 0.0f, 1.0f);
					float fAttitude = Clamp(vecFwd.z / 0.18f, 0.35f, 1.0f);
					float fLiftMult = pVeh->IsBoat() ? (1.65f + 0.85f * fOverSpeed) : (1.18f + 0.55f * fOverSpeed);
					float fLiftAccel = GRAVITY * fLiftMult * fAttitude;
					pVeh->ApplyMoveForce(pVeh->GetUp() * (fLiftAccel * pVeh->m_fMass * dt));
				}
			}
		}else if(fForwSpeed >= spec->fTakeoffSpeed && fPitchCmd > 0.1f){
			CVector vecLocalTurn = Multiply3x3(pVeh->m_vecTurnSpeed, pVeh->GetMatrix());
			vecLocalTurn.x = Max(vecLocalTurn.x, fPitchCmd * spec->fPitchRate * 0.75f);
			pVeh->m_vecTurnSpeed = Multiply3x3(pVeh->GetMatrix(), vecLocalTurn);
			pVeh->m_vecMoveSpeed.z = Max(pVeh->m_vecMoveSpeed.z, 0.22f * fPitchCmd);
		}

		pVeh->GetMatrix().Reorthogonalise();
#ifdef EXTENDED_AIRSPACE
		ApplyAirspaceSoftBoundary(pVeh);
#endif
		return;
	}

	UpdateAceControlSurfaceSmooth(pSlot, dt, fRollInput, fPitchCmd, fYawInput);

	// 3. Airborne Throttle Spool, Thrust & Pure Quadratic Aerodynamic Drag
	if(fThrottleInput > 0.01f)
		fAceThrottle = Min(1.0f, fAceThrottle + 0.032f * fThrottleInput * dt);
	else if(fBrakeInput > 0.01f)
		fAceThrottle = Max(0.0f, fAceThrottle - 0.055f * fBrakeInput * dt);
	else{
		float fIdleTarget = spec->fIdleThrottle;
		float fIdleDecay = spec->fIdleDecay;
		if(fAceThrottle > fIdleTarget)
			fAceThrottle = Max(fIdleTarget, fAceThrottle - fIdleDecay * dt);
		else
			fAceThrottle = Min(fIdleTarget, fAceThrottle + 0.010f * dt);
	}

	const bool profiledPlane = CVehicle::GetAircraftSpec(pVeh) != nil;
	bool separateGravity = profiledPlane && pVeh->bAffectedByGravity;
#ifdef WALLCLIMB_CHEAT
	extern bool gGravityCheat;
	if(gGravityCheat && pVeh == FindPlayerVehicle())
		separateGravity = false;
#endif
	const float gravityStep = separateGravity ? GRAVITY * dt : 0.0f;
	pVeh->m_vecMoveSpeed.z += gravityStep;
	float fSpeed = pVeh->m_vecMoveSpeed.Magnitude();
	float fStallSpeed = spec->fStallSpeed;
	float fCruiseSpeed = Max(spec->fCruiseSpeed, fStallSpeed + 0.05f);
	float fPreControlAuth = Clamp(fSpeed / fCruiseSpeed, 0.25f, 1.0f);
	float fThrustForce = fThrustAccel * fAceThrottle;
	float fBaseDrag = (fThrustAccel / SQR(fMaxAirSpeed)) * SQR(fSpeed);
	float fAirbrakeDrag = (spec->fAirbrakeQuad * SQR(fSpeed) + spec->fAirbrakeBase) * fAirbrakeDeploy;
	float fInducedDrag = spec->fInducedDrag * Abs(fPitchCmd) * fPreControlAuth * SQR(fSpeed);
	float fClimbDrag = (vecFwd.z > 0.0f) ? (spec->fClimbPenalty * vecFwd.z) : 0.0f;

	pVeh->m_vecMoveSpeed += vecFwd * (fThrustForce * dt);

	float fCurSpeed = pVeh->m_vecMoveSpeed.Magnitude();
	if(fCurSpeed > 0.001f){
		float fTotalDrag = (fBaseDrag + fAirbrakeDrag + fInducedDrag + fClimbDrag) * dt;
		float fDecelSpeed = Max(0.0f, fCurSpeed - fTotalDrag);
		pVeh->m_vecMoveSpeed *= (fDecelSpeed / fCurSpeed);
	}

	// 4. Dynamic Aerodynamic Lift, Bank Drop (cos(Roll)), Stall & Ceiling
	pVeh->m_vecMoveSpeed.z -= gravityStep;
	fSpeed = pVeh->m_vecMoveSpeed.Magnitude();
	float fLiftFactor;
	if(fSpeed >= fCruiseSpeed){
		fLiftFactor = 1.0f;
	}else if(fSpeed >= fStallSpeed){
		fLiftFactor = 0.65f + 0.35f * ((fSpeed - fStallSpeed) / (fCruiseSpeed - fStallSpeed));
	}else{
		float fStallRatio = fSpeed / Max(fStallSpeed, 0.05f);
		fLiftFactor = 0.65f * fStallRatio * fStallRatio;
	}

#ifdef EXTENDED_AIRSPACE
	const float fGlobalMaxAlt = EXTENDED_AIRSPACE_MAX_ALTITUDE;
#else
	const float fGlobalMaxAlt = 5000.0f;
#endif
	float fMaxAlt = Min(spec->fMaxAltitude, fGlobalMaxAlt);
	if(pVeh->GetPosition().z > fMaxAlt){
		float fAltOver = Clamp((pVeh->GetPosition().z - fMaxAlt) / 250.0f, 0.0f, 1.0f);
		fLiftFactor *= (1.0f - fAltOver);
		if(pVeh->m_vecMoveSpeed.z > 0.0f)
			pVeh->m_vecMoveSpeed.z *= Pow(0.92f, dt);
	}

	// Lift acts along local GetUp(): cancels gravity when level; fighters retain partial inverted lift past 90 deg bank
	float upZ = pVeh->GetUp().z;
	if(upZ > 0.0f){
		CVector liftDir = pVeh->GetUp();
		if(profiledPlane && upZ < 0.15f){
			const float t = upZ / 0.15f;
			const float fade = t * t * (3.0f - 2.0f * t);
			liftDir.x *= fade;
			liftDir.y *= fade;
		}
		pVeh->m_vecMoveSpeed += liftDir * (GRAVITY * fLiftFactor * dt);
	}else if(spec->bIsJet){
		float invScale = Clamp(-upZ, 0.0f, 1.0f) * 0.45f;
		pVeh->m_vecMoveSpeed += CVector(0.0f, 0.0f, GRAVITY * fLiftFactor * invScale * dt);
	}

	// 5. Velocity Vector Alignment toward GetForward() (per-aircraft AoA turn responsiveness)
	float fPostSpeed = pVeh->m_vecMoveSpeed.Magnitude();
	if(fPostSpeed > 0.05f){
		CVector vecVelDir = pVeh->m_vecMoveSpeed * (1.0f / fPostSpeed);
		float fAlignScale = Clamp(fPostSpeed / fCruiseSpeed, 0.15f, 1.0f);
		float fAlignAlpha = 1.0f - Pow(1.0f - spec->fVelAlignRate * fAlignScale, dt);
		CVector vecAligned = vecVelDir * (1.0f - fAlignAlpha) + vecFwd * fAlignAlpha;
		float fAlignedLen = vecAligned.Magnitude();
		if(fAlignedLen > 0.001f)
			pVeh->m_vecMoveSpeed = vecAligned * (fPostSpeed / fAlignedLen);
	}

	// 6. Three-Axis Independent Angular Control + Stall Nose-Drop Torque
	// Note: CTimer::GetTimeStep() uses a 50Hz virtual tick timebase (dt = dt_sec * 50), and
	// CPhysical::ApplyTurnSpeed() integrates m_vecTurnSpeed * dt, so target angular rates
	// in rad/(50Hz-tick) match exact deg/s (= rate * 50 * RAD_TO_DEG) at any framerate.
	if(profiledPlane){
		const float room = fMaxAlt - pVeh->GetPosition().z;
		const float climbLimit = Max(-0.10f, room / Max(25.0f, dt));
		if(pVeh->m_vecMoveSpeed.z > climbLimit){
			pVeh->m_vecMoveSpeed.z = climbLimit;
			fPostSpeed = pVeh->m_vecMoveSpeed.Magnitude();
		}
	}
	float fControlAuth = Clamp(fPostSpeed / fCruiseSpeed, 0.25f, 1.0f);
	CVector vecLocalTurn = Multiply3x3(pVeh->m_vecTurnSpeed, pVeh->GetMatrix());

	float fTargetPitch = fPitchCmd * spec->fPitchRate * fControlAuth;
	if(fPitchCmd < 0.0f)
		fTargetPitch *= 0.78f;
	float fTargetRoll = fRollInput * spec->fRollRate * fControlAuth;
	float fTargetYaw = -fYawInput * spec->fYawRate * fControlAuth;

	float fPitchLerp = 1.0f - Pow(spec->fPitchDamping, dt);
	float fRollLerp  = 1.0f - Pow(spec->fRollDamping, dt);
	float fYawLerp   = 1.0f - Pow(spec->fYawDamping, dt);

	vecLocalTurn.x += (fTargetPitch - vecLocalTurn.x) * fPitchLerp;
	vecLocalTurn.y += (fTargetRoll  - vecLocalTurn.y) * fRollLerp;
	vecLocalTurn.z += (fTargetYaw   - vecLocalTurn.z) * fYawLerp;

	pVeh->m_vecTurnSpeed = Multiply3x3(pVeh->GetMatrix(), vecLocalTurn);

	if(fPostSpeed < fStallSpeed){
		const float stall = Clamp((fStallSpeed - fPostSpeed) / Max(fStallSpeed, 0.05f), 0.0f, 1.0f);
		float dropStep = dt;
		if(profiledPlane){
			const float rightZ = pVeh->GetRight().z;
			const float span = Sqrt(SQR(rightZ) + SQR(upZ));
			float pitchSide = span > 0.001f ? upZ / span : (upZ < 0.0f ? -1.0f : 1.0f);
			if(vecFwd.z < 0.0f)
				pitchSide *= Clamp(span / 0.15f, 0.0f, 1.0f);
			dropStep = pitchSide * fPitchLerp / (1.0f - spec->fPitchDamping);
		}
		pVeh->m_vecTurnSpeed += pVeh->GetRight() * (-ACE_STALL_PITCH_TORQUE * stall * dropStep);
	}

	float fTurnMagSq = pVeh->m_vecTurnSpeed.MagnitudeSqr();
	if(fTurnMagSq > SQR(0.15f))
		pVeh->m_vecTurnSpeed *= 0.15f / Sqrt(fTurnMagSq);

	pVeh->GetMatrix().Reorthogonalise();

#ifdef EXTENDED_AIRSPACE
	ApplyAirspaceSoftBoundary(pVeh);
#endif
}

bool
CVehicle::IsPlayerRCBaron(void) const
{
	if(GetModelIndex() != MI_RCBARON || bRemoveFromWorld)
		return false;
	if(GetStatus() == STATUS_PLAYER)
		return pDriver && pDriver == FindPlayerPed();
	const CPlayerInfo &player = CWorld::Players[CWorld::PlayerInFocus];
	return GetStatus() == STATUS_PLAYER_REMOTE && player.m_pRemoteVehicle == this &&
	       !player.m_bInRemoteMode;
}

bool
CVehicle::IsJetAircraft(const CVehicle *pVeh)
{
	if(!pVeh)
		return false;
	const CAircraftSpec *pSpec = GetAircraftSpec(pVeh);
	if(pSpec)
		return pSpec->bIsJet;
	int16 mi = pVeh->GetModelIndex();
	return (mi == MI_FIGHTER || mi == MI_F18 || mi == MI_SU27 || mi == MI_MIG29 || mi == MI_SHAMAL || mi == MI_SU25 || mi == MI_F5F || mi == MI_F15E || mi == MI_A6E);
}

bool
CVehicle::IsFixedWingAircraft(const CVehicle *pVeh)
{
	if(!pVeh || pVeh->GetStatus() == STATUS_WRECKED || pVeh->bIsDrowning)
		return false;
	int16 mi = pVeh->GetModelIndex();
	if(mi == MI_RCBARON)
		return false;
	if(pVeh->m_vehType == VEHICLE_TYPE_HELI ||
	   (pVeh->m_vehType == VEHICLE_TYPE_CAR && pVeh->pHandling != nil && ((CAutomobile*)pVeh)->IsRealHeli()))
		return false;
	if(IsJetAircraft(pVeh))
		return true;
	if(VehicleConfig::IsWaterPlane(mi) || mi == MI_DODO || (pVeh->pHandling != nil && ((CVehicle*)pVeh)->IsRealPlane()))
		return true;
	return GetAircraftSpec(pVeh) != nil;
}

bool
CVehicle::UsePlayerHeliStep(void)
{
	if(!IsCar() || !pHandling || !pFlyingHandling || !IsRealHeli() || !bAffectedByGravity)
		return false;
#ifdef WALLCLIMB_CHEAT
	extern bool gGravityCheat;
	if(gGravityCheat && this == FindPlayerVehicle())
		return false;
#endif
	if(GetStatus() == STATUS_PLAYER)
		return true;
	const CPlayerInfo &player = CWorld::Players[CWorld::PlayerInFocus];
	return GetStatus() == STATUS_PLAYER_REMOTE && player.m_pRemoteVehicle == this &&
	       !player.m_bInRemoteMode;
}

void
CVehicle::FlyingControl(eFlightModel flightModel)
{
	if(pFlyingHandling == nil)
		return;

	if(flightModel == FLIGHT_MODEL_DODO ||
	   flightModel == FLIGHT_MODEL_SEAPLANE ||
	   flightModel == FLIGHT_MODEL_PLANE_UNUSED ||
	   flightModel == FLIGHT_MODEL_PLANE){
		AceCombatFlyingControl(this, flightModel);
		return;
	}

	switch(flightModel){
	case FLIGHT_MODEL_DODO:
	{
		// This seems pretty magic

		// Move Left/Right
		float moveSpeed = m_vecMoveSpeed.Magnitude();
		float sideSpeed = DotProduct(m_vecMoveSpeed, GetRight());
		float sideImpulse = -1.0f * sideSpeed / moveSpeed;
		float fwdSpeed = DotProduct(m_vecMoveSpeed, GetForward());
		float magic = m_vecMoveSpeed.MagnitudeSqr() * sq(fwdSpeed);
		float turnImpulse = (sideImpulse*0.003f + m_fSteerAngle*0.001f) *
			magic*m_fTurnMass*CTimer::GetTimeStep();
		ApplyTurnForce(turnImpulse*GetRight(), -4.0f*GetForward());

		float impulse = sideImpulse*0.2f *
			magic*m_fMass*CTimer::GetTimeStep();
		ApplyMoveForce(impulse*GetRight());
		ApplyTurnForce(impulse*GetRight(), 2.0f*GetUp());


		// Move Up/Down
		moveSpeed = m_vecMoveSpeed.Magnitude();
		float upSpeed = DotProduct(m_vecMoveSpeed, GetUp());
		float upImpulse = -1.0f * upSpeed / moveSpeed;
		turnImpulse = (upImpulse*0.002f + -CPad::GetPad(0)->GetSteeringUpDown()/128.0f*0.001f) *
			magic*m_fTurnMass*CTimer::GetTimeStep();
		ApplyTurnForce(turnImpulse*GetUp(), -4.0f*GetForward());

		impulse = (upImpulse*3.5f + 0.5f)*0.05f *
			magic*m_fMass*CTimer::GetTimeStep();
#ifdef EXTENDED_AIRSPACE
		if(GRAVITY*m_fMass*CTimer::GetTimeStep() < impulse &&
		   GetPosition().z > EXTENDED_AIRSPACE_MAX_ALTITUDE)
			impulse = 0.9f*GRAVITY*m_fMass*CTimer::GetTimeStep();
#else
		if(GRAVITY*m_fMass*CTimer::GetTimeStep() < impulse &&
		   GetPosition().z > 100.0f)
			impulse = 0.9f*GRAVITY*m_fMass*CTimer::GetTimeStep();
#endif
		CVector com = Multiply3x3(GetMatrix(), m_vecCentreOfMass);
		ApplyMoveForce(impulse*GetUp());
		ApplyTurnForce(impulse*GetUp(), 2.0f*GetUp() + com);


		m_vecTurnSpeed.y *= Pow(0.9f, CTimer::GetTimeStep());


		moveSpeed = m_vecMoveSpeed.MagnitudeSqr();
#ifdef EXTENDED_AIRSPACE
		if(moveSpeed > SQR(2.5f))
			m_vecMoveSpeed *= 2.5f/Sqrt(moveSpeed);
#else
		if(moveSpeed > SQR(1.5f))
			m_vecMoveSpeed *= 1.5f/Sqrt(moveSpeed);
#endif

		float turnSpeed = m_vecTurnSpeed.MagnitudeSqr();
		if(turnSpeed > SQR(0.2f))
			m_vecTurnSpeed *= 0.2f/Sqrt(turnSpeed);
#ifdef EXTENDED_AIRSPACE
		ApplyAirspaceSoftBoundary(this);
#endif
		break;
	}

	case FLIGHT_MODEL_RCPLANE:
	case FLIGHT_MODEL_SEAPLANE:
	case FLIGHT_MODEL_PLANE_UNUSED:
	case FLIGHT_MODEL_PLANE:
	{
		const float rcDt = CTimer::GetTimeStep();
		if(rcDt <= 0.0f)
			return;
		const float rcRollBefore = DotProduct(m_vecTurnSpeed, GetForward());
		CPad *const rcPad = IsPlayerRCBaron() ? CPad::GetPad(0) : nil;
		float fSteerLR = rcPad ? rcPad->GetSteeringLeftRight() / 128.0f : 0.0f;
		float fSteerUD = rcPad ? rcPad->GetSteeringUpDown() / 128.0f : 0.0f;
#ifdef FREE_CAM
		if(!CCamera::bFreeCam || !CPad::IsAffectedByController)
#endif
		{
			const float gunUD = rcPad ? rcPad->GetCarGunUpDown() : 0.0f;
			if(Abs(gunUD) > 1.0f)
				fSteerUD = -gunUD / 128.0f;
		}
		const float major = Max(Abs(fSteerLR), Abs(fSteerUD));
		const float gain = major > 0.0f ? Sqrt(SQR(fSteerLR) + SQR(fSteerUD)) / major : 1.0f;
		fSteerLR *= gain;
		fSteerUD *= -gain;

		// thrust
		float fThrust = pFlyingHandling->fThrust;
		float fThrustFallOff = pFlyingHandling->fThrustFallOff;
		float fThrustFallOffBack = pFlyingHandling->fThrustFallOff * 8.0f;
#ifdef BETTER_ALLCARSAREDODO_CHEAT
		if (bAllDodosCheat && !IsRealPlane()) {
			fThrust = pHandling->Transmission.fEngineAcceleration
				* (pHandling->Transmission.nDriveType == '4' ? 4.0f : 2.0f);
			fThrust = 5.0f * Max(fThrust, pFlyingHandling->fThrust); //tweak: (cars engines too weak to thrust car on air)
			fThrustFallOff = Min(0.7f / pHandling->Transmission.fMaxVelocity, fThrustFallOff); //tweak: (use 0.7 instead of 1.0 to make cars 30% faster)
			fThrustFallOffBack = -1.0f / pHandling->Transmission.fMaxReverseVelocity;
		}
#endif
#ifdef EXTENDED_AIRSPACE
		float fMaxAirSpeed = IsJetAircraft() ? 3.6f : 2.2f;
		if (pHandling && pHandling->Transmission.fMaxVelocity > 0.0f)
			fMaxAirSpeed = Max(fMaxAirSpeed, pHandling->Transmission.fMaxVelocity * 1.5f);
		fMaxAirSpeed = Min(fMaxAirSpeed, 6.0f);
		if (IsRealPlane())
			fThrustFallOff = Min(fThrustFallOff, 0.85f / fMaxAirSpeed);
#endif
		float fForwSpeed = DotProduct(GetMoveSpeed(), GetForward());
		CVector vecTail = GetColModel()->boundingBox.min.y * GetForward();
		const float fPedalState = rcPad ? (rcPad->GetAccelerate() - rcPad->GetBrake()) / 255.0f : 0.0f;
		float fThrustAccel;
		if(fForwSpeed > 0.0f || fPedalState > 0.0f)
			fThrustAccel = (fPedalState - fThrustFallOff * fForwSpeed) * fThrust;
		else
			fThrustAccel = Min(fPedalState - fThrustFallOffBack * fForwSpeed, 0.0f) * fThrust;
		if(flightModel == FLIGHT_MODEL_PLANE_UNUSED)
			fThrustAccel *= 0.3f;
#ifdef EXTENDED_AIRSPACE
		else if(flightModel == FLIGHT_MODEL_PLANE && !IsJetAircraft())
			fThrustAccel *= 0.5f;
#else
		else if(flightModel == FLIGHT_MODEL_PLANE && !IsJetAircraft())
			fThrustAccel *= 0.1f;
#endif
		ApplyMoveForce(fThrustAccel * GetForward() * m_fMass * CTimer::GetTimeStep());

		// left/right
		float fSideSpeed = -DotProduct(GetMoveSpeed(), GetRight());
		float fSideSlipAccel = pFlyingHandling->fSideSlip * fSideSpeed * Abs(fSideSpeed);
		ApplyMoveForce(m_fMass * GetRight() * fSideSlipAccel * CTimer::GetTimeStep());

		float fYaw = -DotProduct(GetSpeed(vecTail), GetRight());
		float fYawAccel = pFlyingHandling->fYawStab * fYaw * Abs(fYaw) + pFlyingHandling->fYaw * fSteerLR * fForwSpeed;
		ApplyTurnForce(fYawAccel * GetRight() * m_fTurnMass * CTimer::GetTimeStep(), vecTail);

		float fSteerRoll = fSteerLR * pFlyingHandling->fRoll;
		ApplyTurnForce(GetRight() * fSteerRoll * fForwSpeed * m_fTurnMass * CTimer::GetTimeStep(), GetUp());

		// Q/E (LookLeft/LookRight) barrel roll maneuver
		float fBarrelRollInput = 0.0f;
		if(rcPad && rcPad->GetLookLeft())
			fBarrelRollInput = -1.0f;
		else if(rcPad && rcPad->GetLookRight())
			fBarrelRollInput = 1.0f;

		bool bBarrelRollActive = false;
		if (fBarrelRollInput != 0.0f) {
			if (flightModel == FLIGHT_MODEL_RCPLANE) {
				float fRcRollAccel = 0.5f * fBarrelRollInput * pFlyingHandling->fRoll;
				ApplyTurnForce(GetRight() * fRcRollAccel * fForwSpeed * m_fTurnMass * CTimer::GetTimeStep(), GetUp());
				bBarrelRollActive = (fForwSpeed > 0.15f);
			} else if (fForwSpeed > 0.25f) {
				float fRollAirSpeed = Clamp(fForwSpeed, 0.85f, 1.5f);
				float fBarrelRollAccel = 6.0f * fBarrelRollInput * pFlyingHandling->fRoll;
				ApplyTurnForce(GetRight() * fBarrelRollAccel * fRollAirSpeed * m_fTurnMass * CTimer::GetTimeStep(), GetUp());
				bBarrelRollActive = true;
			}
		}

		if(!bBarrelRollActive){
			const float rightZ = GetRight().z;
			const float upZ = GetUp().z;
			const float span = Sqrt(SQR(rightZ) + SQR(upZ));
			if(span > 0.001f && Abs(rightZ) > 0.00001f){
				const float rollCos = Clamp(Abs(upZ) / span, 0.0f, 1.0f);
				const float sign = rightZ > 0.0f ? -1.0f : 1.0f;
				const float restore = pFlyingHandling->fRollStab * sign * (1.0f - rollCos) *
				                      Max(0.0f, 1.0f - Abs(GetForward().z));
				ApplyTurnForce(restore * m_fTurnMass * rcDt * GetRight(), GetUp());
			}
		}

		// up/down
		float fTail = -DotProduct(GetSpeed(vecTail), GetUp());
		float fPitchAccel = pFlyingHandling->fPitchStab * fTail * Abs(fTail) + pFlyingHandling->fPitch * fSteerUD * fForwSpeed;
		ApplyTurnForce(fPitchAccel * m_fTurnMass * GetUp() * CTimer::GetTimeStep(), vecTail);

		float fLift = DotProduct(GetMoveSpeed(), GetUp()) / Max(0.01f, GetMoveSpeed().Magnitude()); //accel*angle
		float fLiftAccel = (pFlyingHandling->fFormLift - pFlyingHandling->fAttackLift * fLift) * SQR(fForwSpeed);
		float fLiftImpulse = fLiftAccel * m_fMass * CTimer::GetTimeStep();
#ifdef EXTENDED_AIRSPACE
		if (GRAVITY * CTimer::GetTimeStep() * m_fMass < fLiftImpulse &&
			GetPosition().z > EXTENDED_AIRSPACE_MAX_ALTITUDE)
			fLiftImpulse = CTimer::GetTimeStep() * 0.9f * GRAVITY * m_fMass;
		if (fLiftImpulse > GRAVITY * CTimer::GetTimeStep() * m_fMass * 1.45f)
			fLiftImpulse = GRAVITY * CTimer::GetTimeStep() * m_fMass * 1.45f;
#else
		if (GRAVITY * CTimer::GetTimeStep() * m_fMass < fLiftImpulse) {
			if (flightModel == FLIGHT_MODEL_RCPLANE && GetPosition().z > 50.0f)
				fLiftImpulse = CTimer::GetTimeStep() * 0.9f*GRAVITY * m_fMass;
			else if (flightModel == FLIGHT_MODEL_SEAPLANE && GetPosition().z > 80.0f)
				fLiftImpulse = CTimer::GetTimeStep() * 0.9f*GRAVITY * m_fMass;
			else if (IsJetAircraft() && GetPosition().z > 250.0f)
				fLiftImpulse = CTimer::GetTimeStep() * 0.9f * GRAVITY * m_fMass;
#ifdef BETTER_ALLCARSAREDODO_CHEAT
			else if(bAllDodosCheat && GetPosition().z > 170.0f)
				fLiftImpulse = CTimer::GetTimeStep() * 0.9f * GRAVITY * m_fMass;
#endif
		}
		if (IsJetAircraft() && fLiftImpulse > GRAVITY * CTimer::GetTimeStep() * m_fMass * 1.4f)
			fLiftImpulse = GRAVITY * CTimer::GetTimeStep() * m_fMass * 1.4f;
#endif
		if (bBarrelRollActive && GetUp().z < 0.0f)
			fLiftImpulse = 0.0f;
		ApplyMoveForce(fLiftImpulse * GetUp());

		const CVector &res = pFlyingHandling->vecTurnRes;
		CVector local = Multiply3x3(m_vecTurnSpeed, GetMatrix());
		const float drive = (local.y - rcRollBefore) / rcDt;
		const float trial = rcRollBefore + drive;
		const float k = res.y / (1.0f + pFlyingHandling->vecSpeedRes.y * SQR(trial));
		const float keep = Clamp(k, 0.0f, 1.0f);
		const float decay = Pow(keep, rcDt);
		const float driveGain = keep < 0.9999f ? keep * (1.0f - decay) / (1.0f - keep) : rcDt;
		local.x *= Pow(res.x, rcDt);
		local.y = rcRollBefore * decay + drive * driveGain;
		local.z *= Pow(res.z, rcDt);
		m_vecTurnSpeed = Multiply3x3(GetMatrix(), local);


#ifndef EXTENDED_AIRSPACE
		float fMaxAirSpeed = IsJetAircraft() ? 2.4f : 1.5f;
#endif
		float fMoveSpeed = m_vecMoveSpeed.MagnitudeSqr();
		if(fMoveSpeed > SQR(fMaxAirSpeed))
			m_vecMoveSpeed *= fMaxAirSpeed/Sqrt(fMoveSpeed);

		float fTurnSpeed = m_vecTurnSpeed.MagnitudeSqr();
		if(fTurnSpeed > SQR(0.2f))
			m_vecTurnSpeed *= 0.2f/Sqrt(fTurnSpeed);
#ifdef EXTENDED_AIRSPACE
		ApplyAirspaceSoftBoundary(this);
#endif
		break;
	}
	case FLIGHT_MODEL_RCHELI:
	case FLIGHT_MODEL_HELI:
	{
#ifdef RESTORE_ALLCARSHELI_CHEAT
		tFlyingHandlingData* flyingHandling = bAllCarCheat && !IsRealHeli() ? mod_HandlingManager.GetFlyingPointer(HANDLING_MAVERICK) : pFlyingHandling;
#else
		tFlyingHandlingData* flyingHandling = pFlyingHandling;
#endif
#ifdef EXTENDED_AIRSPACE
		float fBaseMoveRes = Min(0.9992f, 1.0f - (1.0f - flyingHandling->fMoveRes) * 0.5f);
		float rm = Pow(fBaseMoveRes, CTimer::GetTimeStep());
#else
		float rm = Pow(flyingHandling->fMoveRes, CTimer::GetTimeStep());
#endif
		const bool heliStep = UsePlayerHeliStep();
		const float gravityStep = GRAVITY * CTimer::GetTimeStep();
		if(heliStep)
			m_vecMoveSpeed.z += gravityStep;
		m_vecMoveSpeed *= rm;
		if(heliStep)
			m_vecMoveSpeed.z -= gravityStep;
		bool bActiveRemote = (GetStatus() == STATUS_PLAYER_REMOTE &&
		                      CWorld::Players[CWorld::PlayerInFocus].m_pRemoteVehicle == this &&
		                      !CWorld::Players[CWorld::PlayerInFocus].m_bInRemoteMode);
		if (GetStatus() != STATUS_PLAYER && !bActiveRemote) {
			ResetHeliYawRampState(this);
			return;
		}

		bool bRealHeliFlight = IsRealHeli();
		bool bRcHeli = (flightModel == FLIGHT_MODEL_RCHELI);
		const CHeliSpec *pHeliSpec = bRealHeliFlight ? GetHeliSpec(this) : nil;
		float rawDt = CTimer::GetTimeStep();
		if (rawDt <= 0.0f)
			break;
		float dt = Min(rawDt, 3.0f);

		float fThrustIn = (CPad::GetPad(0)->GetAccelerate() - CPad::GetPad(0)->GetBrake()) / 255.0f;
		float fRoll, fPitch, fYaw;
		bool bDigitalYaw = false;
		if (bCheat5) {
			fPitch = CPad::GetPad(0)->GetSteeringUpDown() / 128.0f;
			fRoll = CPad::GetPad(0)->GetLookLeft();
			if (CPad::GetPad(0)->GetLookRight())
				fRoll = -1.0f;
			fYaw = CPad::GetPad(0)->GetSteeringLeftRight() / 128.0f;
			bDigitalYaw = !CPad::IsAffectedByController;
		} else {
			fPitch = CPad::GetPad(0)->GetSteeringUpDown() / 128.0f;
			fRoll = -CPad::GetPad(0)->GetSteeringLeftRight() / 128.0f;
			fYaw = CPad::GetPad(0)->GetLookRight();
			if (CPad::GetPad(0)->GetLookLeft())
				fYaw = -1.0f;
			bDigitalYaw = (Abs(fYaw) > 0.05f);
#ifdef FREE_CAM
			if (!CCamera::bFreeCam || (CCamera::bFreeCam && !CPad::IsAffectedByController))
#endif
			if(Abs(CPad::GetPad(0)->GetCarGunLeftRight()) > 1.0f) {
				fYaw = CPad::GetPad(0)->GetCarGunLeftRight() / 128.0f;
				bDigitalYaw = !CPad::IsAffectedByController;
			}
		}
#ifdef FREE_CAM
		if(!CCamera::bFreeCam || (CCamera::bFreeCam && !CPad::IsAffectedByController))
#endif
		if(Abs(CPad::GetPad(0)->GetCarGunUpDown()) > 1.0f)
			fPitch = -CPad::GetPad(0)->GetCarGunUpDown() / 128.0f;
		bool bHornHeld = (CPad::GetPad(0)->GetHorn() != 0);
		bool bHasCyclicInput = !bHornHeld && (Abs(fPitch) > 0.05f || Abs(fRoll) > 0.05f);

		// Grounded idle guard for ALL real helis: settle firmly on roof/pad/water when collective & cyclic released
		if (bRealHeliFlight && IsCar()) {
			CAutomobile *pAuto = (CAutomobile*)this;
			bool bGrounded = bRcHeli
				? (pAuto->m_nWheelsOnGround >= 2 || bIsInWater)
				: (pAuto->m_nWheelsOnGround >= 3 || (GetModelIndex() == MI_SEASPAR && pAuto->bTouchingWater));
			if (bGrounded && fThrustIn <= 0.02f && !bHasCyclicInput && Abs(fYaw) < 0.05f) {
				m_vecMoveSpeed.x *= Pow(0.84f, dt);
				m_vecMoveSpeed.y *= Pow(0.84f, dt);
				if (m_vecMoveSpeed.z > 0.0f)
					m_vecMoveSpeed.z *= Pow(0.75f, dt);
				m_vecTurnSpeed *= Pow(0.80f, dt);
				ResetHeliYawRampState(this);
				break;
			}
		}

		float fUpSpeed = DotProduct(m_vecMoveSpeed, GetUp());
		float fThrust = fThrustIn;
		float descendMult = 2.0f;
		if (bRealHeliFlight) {
			descendMult = pHeliSpec ? pHeliSpec->fDescendThrustMult : (bRcHeli ? 1.35f : 1.45f);
		}
		if(fThrust < 0.0f)
			fThrust *= descendMult;
		float fTiltComp = (bRealHeliFlight && GetUp().z > 0.25f) ? (1.0f / Clamp(GetUp().z, 0.55f, 1.0f)) : 1.0f;
		if(flightModel == FLIGHT_MODEL_RCHELI){
			fThrust = flyingHandling->fThrust * fThrust + (bRealHeliFlight ? 0.50f * fTiltComp : 0.45f);
			ApplyMoveForce(GRAVITY * CVector(0.0f, 0.0f, 0.5f) * m_fMass * dt);
		}else
			fThrust = flyingHandling->fThrust * fThrust + (bRealHeliFlight ? fTiltComp : 0.95f);

		if(bRealHeliFlight && Abs(fThrustIn) < 0.05f){
			float vz = m_vecMoveSpeed.z;
			if(heliStep)
				vz += gravityStep * (bRcHeli ? 0.5f : 1.0f);
			fThrust -= Clamp(vz * (bRcHeli ? 5.5f : 3.5f), -0.60f, 0.60f);
		}else
			fThrust -= flyingHandling->fThrustFallOff * fUpSpeed;
#ifdef EXTENDED_AIRSPACE
		if(GetPosition().z > EXTENDED_AIRSPACE_MAX_ALTITUDE)
			fThrust *= 10.0f/(GetPosition().z - (EXTENDED_AIRSPACE_MAX_ALTITUDE - 10.0f));
#else
		if(flightModel == FLIGHT_MODEL_RCHELI && GetPosition().z > 40.0f)
			fThrust *= 10.0f/(GetPosition().z - 30.0f);
		else if(GetPosition().z > 80.0f)
			fThrust *= 10.0f/(GetPosition().z - 70.0f);
#endif
		ApplyMoveForce(GRAVITY * GetUp() * fThrust * m_fMass * dt);

		// Gentle horizontal auto-hover brake when cyclic is released (compensates EXTENDED_AIRSPACE half-drag)
		if (bRealHeliFlight && (!bHasCyclicInput || bHornHeld)) {
			float brakeKeep = bHornHeld ? (bRcHeli ? 0.88f : 0.92f) : (bRcHeli ? 0.905f : 0.955f);
			float b = Pow(brakeKeep, dt);
			m_vecMoveSpeed.x *= b;
			m_vecMoveSpeed.y *= b;
		}

		float fStabMult = (bRealHeliFlight && !bHasCyclicInput) ? 1.85f : 1.0f;
		if (GetUp().z > 0.0f){
			float upRight = Clamp(GetRight().z, -flyingHandling->fFormLift, flyingHandling->fFormLift);
			float upImpulseRight = -upRight * flyingHandling->fAttackLift * fStabMult * m_fTurnMass * dt;
			ApplyTurnForce(upImpulseRight * GetUp(), GetRight());

			float upFwd = Clamp(GetForward().z, -flyingHandling->fFormLift, flyingHandling->fFormLift);
			float upImpulseFwd = -upFwd * flyingHandling->fAttackLift * fStabMult * m_fTurnMass * dt;
			ApplyTurnForce(upImpulseFwd * GetUp(), GetForward());
		}else{
			float upRight = GetRight().z < 0.0f ? -flyingHandling->fFormLift : flyingHandling->fFormLift;
			float upImpulseRight = -upRight * flyingHandling->fAttackLift * m_fTurnMass * dt;
			ApplyTurnForce(upImpulseRight * GetUp(), GetRight());

			float upFwd = GetForward().z < 0.0f ? -flyingHandling->fFormLift : flyingHandling->fFormLift;
			float upImpulseFwd = -upFwd * flyingHandling->fAttackLift * m_fTurnMass * dt;
			ApplyTurnForce(upImpulseFwd * GetUp(), GetForward());
		}

		if(bHornHeld){
			fYaw = 0.0f;
			const float brakeMin = bRealHeliFlight ? -1.3f : -200.0f;
			fPitch = Clamp(flyingHandling->fPitchStab * DotProduct(m_vecMoveSpeed, GetForward()), brakeMin, 1.3f);
			fRoll = Clamp(flyingHandling->fRollStab * DotProduct(m_vecMoveSpeed, GetRight()), brakeMin, 1.3f);
		}
		if(bRealHeliFlight){
			// Soft attitude limits so helis don't over-pitch into ground or flip sideways
			const CHeliSpec *pLimSpec = GetHeliSpec(this);
			float maxFwdDeg  = pLimSpec ? Clamp(pLimSpec->fMaxFwdPitchDeg,  10.0f, 45.0f) : (bRcHeli ? 19.0f : 24.0f);
			float maxBackDeg = pLimSpec ? Clamp(pLimSpec->fMaxBackPitchDeg, 10.0f, 40.0f) : (bRcHeli ? 17.0f : 24.0f);
			float maxRollDeg = pLimSpec ? Clamp(pLimSpec->fMaxRollDeg,      12.0f, 50.0f) : (bRcHeli ? 22.0f : 34.0f);
			float maxFwdSin  = sinf(DEGTORAD(maxFwdDeg));
			float maxBackSin = sinf(DEGTORAD(maxBackDeg));
			float maxRollSin = sinf(DEGTORAD(maxRollDeg));
			if (GetForward().z < -maxFwdSin && fPitch < 0.0f)
				fPitch *= Clamp((GetForward().z + maxFwdSin + 0.06f) / 0.06f, 0.0f, 1.0f);
			else if (GetForward().z > maxBackSin && fPitch > 0.0f)
				fPitch *= Clamp((maxBackSin + 0.06f - GetForward().z) / 0.06f, 0.0f, 1.0f);
			float rollSin = GetRight().z;
			const float upZ = GetUp().z;
			const float rollNorm = Sqrt(rollSin * rollSin + upZ * upZ);
			if(upZ > 0.0f && rollNorm > 0.001f)
				rollSin = Clamp(rollSin / rollNorm, -1.0f, 1.0f);
			if(Abs(rollSin) > maxRollSin && rollSin * fRoll > 0.0f)
				fRoll *= Clamp((maxRollSin + 0.06f - Abs(rollSin)) / 0.06f, 0.0f, 1.0f);
		}
		ApplyTurnForce(fPitch * GetUp() * flyingHandling->fPitch * m_fTurnMass * dt, GetForward());
		ApplyTurnForce(fRoll * GetUp() * flyingHandling->fRoll * m_fTurnMass * dt, GetRight());

		float fSideSpeed = -DotProduct(GetMoveSpeed(), GetRight());
		float fSideSlipAccel = flyingHandling->fSideSlip * fSideSpeed * Abs(fSideSpeed);
		ApplyMoveForce(m_fMass * GetRight() * fSideSlipAccel * dt);
		float yawStabScale = bRealHeliFlight ? 0.15f : 1.0f;
		float yawCmdScale = 1.0f;
		float yawBrakePow = 1.0f;
		float yawRampSec = 0.0f;
		if (bRealHeliFlight) {
			yawCmdScale = pHeliSpec ? pHeliSpec->fYawCmdScale : (bRcHeli ? 0.65f : 0.85f);
			yawBrakePow = pHeliSpec ? pHeliSpec->fYawBrakePow : (bRcHeli ? 0.78f : 0.82f);
			yawRampSec  = pHeliSpec ? pHeliSpec->fYawRampSec  : 0.15f;
		}

		float fYawEff = fYaw;
		if (bRealHeliFlight) {
			BindHeliYawRampVehicle(this);
			int8 yawSign = (fYaw > 0.05f) ? 1 : ((fYaw < -0.05f) ? -1 : 0);
			if (bHornHeld || yawSign == 0) {
				s_heliYawRamp.fRamp = 0.0f;
				s_heliYawRamp.nSign = 0;
			} else if (bDigitalYaw && yawRampSec > 0.005f) {
				if (s_heliYawRamp.nSign != 0 && s_heliYawRamp.nSign != yawSign)
					s_heliYawRamp.fRamp = 0.0f;
				s_heliYawRamp.nSign = yawSign;
				float stepSec = dt / 50.0f; // CTimer::GetTimeStep() uses 1/50s tick units
				s_heliYawRamp.fRamp = Min(1.0f, s_heliYawRamp.fRamp + stepSec / yawRampSec);
				float rampMult = 0.28f + 0.72f * s_heliYawRamp.fRamp;
				fYawEff = fYaw * rampMult;
			} else {
				s_heliYawRamp.fRamp = 1.0f;
				s_heliYawRamp.nSign = yawSign;
			}
		}

		const float yawBefore = DotProduct(m_vecTurnSpeed, GetUp());
		float fYawAccel = flyingHandling->fYawStab * yawStabScale * fSideSpeed * Abs(fSideSpeed) + flyingHandling->fYaw * fYawEff * yawCmdScale;
		ApplyTurnForce(fYawAccel * GetRight() * m_fTurnMass * dt, -GetForward());

		ApplyTurnForce(fYawEff * yawCmdScale * GetForward() * flyingHandling->fYaw * m_fTurnMass * dt, GetRight());

		float rX = Pow(flyingHandling->vecTurnRes.x, CTimer::GetTimeStep());
		float rY = Pow(flyingHandling->vecTurnRes.y, CTimer::GetTimeStep());
		CVector vecTurnSpeed = Multiply3x3(m_vecTurnSpeed, GetMatrix());
		float fResistance = 0.0f;
		if(heliStep){
			const float drive = (vecTurnSpeed.z - yawBefore) / dt;
			const float yaw50 = yawBefore + drive;
			const float k = flyingHandling->vecTurnRes.z /
			                (1.0f + flyingHandling->vecSpeedRes.z * SQR(yaw50));
			const float keep = Clamp(2.0f * k - 1.0f, 0.0f, 1.0f);
			const float decay = Pow(keep, dt);
			const float gain = keep < 0.9999f ? keep * (1.0f - decay) / (1.0f - keep) : dt;
			vecTurnSpeed.z = yawBefore * decay + drive * gain;
		}else{
			const float rZ = Pow(flyingHandling->vecTurnRes.z, rawDt);
			const float mult = Pow(1.0f / (flyingHandling->vecSpeedRes.z * SQR(vecTurnSpeed.z) + 1.0f) * rZ, rawDt);
			fResistance = vecTurnSpeed.z * mult - vecTurnSpeed.z;
			vecTurnSpeed.z *= mult;
		}
		vecTurnSpeed.x *= rX;
		vecTurnSpeed.y *= rY;
		m_vecTurnSpeed = Multiply3x3(GetMatrix(), vecTurnSpeed);
		if(!heliStep)
			ApplyTurnForce(-GetRight() * fResistance * m_fTurnMass, GetForward() + Multiply3x3(GetMatrix(), m_vecCentreOfMass));
		if (bRealHeliFlight && (bHornHeld || Abs(fYaw) <= 0.05f) && yawBrakePow < 0.999f) {
			CVector localTurn = Multiply3x3(m_vecTurnSpeed, GetMatrix());
			localTurn.z *= Pow(yawBrakePow, dt);
			m_vecTurnSpeed = Multiply3x3(GetMatrix(), localTurn);
		}
#ifdef EXTENDED_AIRSPACE
		ApplyAirspaceSoftBoundary(this);
#endif
		break;
	}
	}
}

static CColModel rotorColModel;
static CColSphere rotorColSphere;
float ROTOR_SEMI_THICKNESS = 0.05f;
float ROTOR_TURN_SPEED = 0.2f;
float ROTOR_DISGUARD_MULT = 0.3f;
float ROTOR_COL_ELASTICITY = 1.0f;
float ROTOR_COL_TURNMULT = -0.001f;
float ROTOR_DEFAULT_DAMAGE = 100.0f;

bool
CVehicle::DoBladeCollision(CVector pos, CMatrix &matrix, int16 rotorType, float radius, float damageMult)
{
	CVector max(radius, radius, radius);
	CVector min(-radius, -radius, -radius);

	switch(rotorType){
	case ROTOR_TOP:
	case ROTOR_BOTTOM:
		min.z = -ROTOR_SEMI_THICKNESS;
		max.z = ROTOR_SEMI_THICKNESS;
		break;
	case ROTOR_FRONT:
	case ROTOR_BACK:
		min.y = -ROTOR_SEMI_THICKNESS;
		max.y = ROTOR_SEMI_THICKNESS;
		break;
	case ROTOR_RIGHT:
	case ROTOR_LEFT:
		min.x = -ROTOR_SEMI_THICKNESS;
		max.x = ROTOR_SEMI_THICKNESS;
		break;
	}

	min += pos;
	max += pos;
	rotorColModel.boundingBox.Set(min, max);
	rotorColModel.boundingSphere.Set(radius, pos);
	rotorColSphere.Set(radius, pos, 0, 0);
	rotorColModel.spheres = &rotorColSphere;
	rotorColModel.numSpheres = 1;

	pos = matrix * pos;
	bool hadCollision = false;
	int minX = CWorld::GetSectorIndexX(pos.x - radius);
	if(minX <= 0) minX = 0;

	int minY = CWorld::GetSectorIndexY(pos.y - radius);
	if(minY <= 0) minY = 0;

	int maxX = CWorld::GetSectorIndexX(pos.x + radius);
#ifdef FIX_BUGS
	if(maxX >= NUMSECTORS_X) maxX = NUMSECTORS_X - 1;
#else
	if(maxX >= NUMSECTORS_X) maxX = NUMSECTORS_X;
#endif

	int maxY = CWorld::GetSectorIndexY(pos.y + radius);
#ifdef FIX_BUGS
	if(maxY >= NUMSECTORS_Y) maxY = NUMSECTORS_Y - 1;
#else
	if(maxY >= NUMSECTORS_Y) maxY = NUMSECTORS_Y;
#endif

	CWorld::AdvanceCurrentScanCode();
	for(int curY = minY; curY <= maxY; curY++) {
		for(int curX = minX; curX <= maxX; curX++) {
			CSector *sector = CWorld::GetSector(curX, curY);
			if(BladeColSectorList(sector->m_lists[ENTITYLIST_BUILDINGS], rotorColModel, matrix, rotorType, damageMult))
				hadCollision = true;
			if(BladeColSectorList(sector->m_lists[ENTITYLIST_BUILDINGS_OVERLAP], rotorColModel, matrix, rotorType, damageMult))
				hadCollision = true;
			if(BladeColSectorList(sector->m_lists[ENTITYLIST_VEHICLES], rotorColModel, matrix, rotorType, damageMult))
				hadCollision = true;
			if(BladeColSectorList(sector->m_lists[ENTITYLIST_VEHICLES_OVERLAP], rotorColModel, matrix, rotorType, damageMult))
				hadCollision = true;
			if(BladeColSectorList(sector->m_lists[ENTITYLIST_PEDS], rotorColModel, matrix, rotorType, 0.0f))
				hadCollision = true;
			if(BladeColSectorList(sector->m_lists[ENTITYLIST_PEDS_OVERLAP], rotorColModel, matrix, rotorType, 0.0f))
				hadCollision = true;
			if(BladeColSectorList(sector->m_lists[ENTITYLIST_OBJECTS], rotorColModel, matrix, rotorType, damageMult))
				hadCollision = true;
			if(BladeColSectorList(sector->m_lists[ENTITYLIST_OBJECTS_OVERLAP], rotorColModel, matrix, rotorType, damageMult))
				hadCollision = true;
		}
	}
	rotorColModel.spheres = nil;
	rotorColModel.numSpheres = 0;

	return hadCollision;
}

bool
CVehicle::BladeColSectorList(CPtrList &list, CColModel &rotorColModel, CMatrix &matrix, int16 rotorType, float damageMult)
{
	int i;
	CVector axis;
	CVector turnSpeed(0.0f, 0.0f, 0.0f);
	switch(rotorType){
	case ROTOR_TOP:
		turnSpeed.z = -ROTOR_TURN_SPEED;
		axis = -matrix.GetUp();
		break;
	case ROTOR_BOTTOM:
		turnSpeed.z = ROTOR_TURN_SPEED;
		axis = matrix.GetUp();
		break;

	case ROTOR_FRONT:
		turnSpeed.y = -ROTOR_TURN_SPEED;
		axis = -matrix.GetForward();
		break;
	case ROTOR_BACK:
		turnSpeed.y = ROTOR_TURN_SPEED;
		axis = matrix.GetForward();
		break;

	case ROTOR_RIGHT:
		turnSpeed.x = -ROTOR_TURN_SPEED;
		axis = -matrix.GetRight();
		break;
	case ROTOR_LEFT:
		turnSpeed.x = ROTOR_TURN_SPEED;
		axis = matrix.GetRight();
		break;
	}
	turnSpeed = Multiply3x3(matrix, turnSpeed);
	CVector center = rotorColModel.boundingSphere.center;
	center = matrix*center;

	for(CPtrNode *node = list.first; node; node = node->next) {
		CEntity *entity = (CEntity *)node->item;
		if(entity == (CEntity*)this ||
		   !entity->bUsesCollision ||
		   entity->m_scanCode == CWorld::GetCurrentScanCode())
			continue;

		entity->m_scanCode = CWorld::GetCurrentScanCode();

		int numCollisions;
		CColModel *entityCol;
		if(entity->IsPed())
			entityCol = ((CPedModelInfo*)CModelInfo::GetModelInfo(entity->GetModelIndex()))->AnimatePedColModelSkinned(entity->GetClump());
		else
			entityCol = entity->GetColModel();
		if(entityCol)
			numCollisions = CCollision::ProcessColModels(matrix, rotorColModel, entity->GetMatrix(), *entityCol,
				CWorld::m_aTempColPts, nil, nil);
		else
			numCollisions = 0;

		if(numCollisions > 0 && entity->IsPed()){
			CPed *ped = (CPed*)entity;
			CVector2D dirToRotor = GetPosition() - entity->GetPosition();
			dirToRotor.Normalise();
			int localDir = ped->GetLocalDirection(dirToRotor);
			if(ped->m_attachedTo == nil){
				ped->bIsStanding = false;
				ped->ApplyMoveForce(-5.0f*dirToRotor.x, -5.0f*dirToRotor.y, 5.0f);
			}
			ped->InflictDamage(this, WEAPONTYPE_RUNOVERBYCAR, 1000.0f, PEDPIECE_TORSO, localDir);

			if(CGame::nastyGame && ped->GetIsOnScreen()){
				for(i = 0; i < 16; i++)
					CParticle::AddParticle(PARTICLE_BLOOD_SMALL, ped->GetPosition(), CVector(dirToRotor.x, dirToRotor.y, 1.0f) * 0.01f);
				CParticle::AddParticle(PARTICLE_TEST, ped->GetPosition(), CVector(0.0f, 0.0f, 0.02f), nil, 0.1f);
				CParticle::AddParticle(PARTICLE_TEST, ped->GetPosition()+CVector(0.0f, 0.0f, 0.2f), CVector(0.0f, 0.0f, -0.01f), nil, 0.1f);
			}
		}else if(numCollisions > 0 && entity->GetModelIndex() != MI_MISSILE){
			float impulse = 0.0f;
			bool hadCollision = false;
			float savedElasticity = m_fElasticity;
			m_fElasticity = ROTOR_COL_ELASTICITY;

			for(i = 0; i < numCollisions; i++){
				CVector colpos = CWorld::m_aTempColPts[i].point;
				CVector localColpos = colpos - center;
				float axisDir = DotProduct(axis, localColpos);
				float colDir = DotProduct(CWorld::m_aTempColPts[i].normal, localColpos);

				if(2.0f*ROTOR_SEMI_THICKNESS < Abs(axisDir) &&
				   ROTOR_DISGUARD_MULT*Abs(colDir) < Abs(axisDir))
					continue;

				hadCollision = true;
				colpos -= axisDir*axis;	// get rid of axis component

				CVector tangentSpeed = CrossProduct(turnSpeed, colpos - center);

				// Particles
				for(int j = 0; j < 4; j++){
					CParticle::AddParticle(PARTICLE_SPARK_SMALL, colpos, (tangentSpeed+m_vecMoveSpeed)/2.0f);
					CParticle::AddParticle(PARTICLE_SPARK, colpos, 0.1f*CWorld::m_aTempColPts[i].normal);
				}

				// Apply Collision
				if(IsCar()){
					CAutomobile *heli = (CAutomobile*)this;
					if(heli->m_aWheelSpeed[1] > 0.15f){
						ApplyCollision(CWorld::m_aTempColPts[i], impulse);
						ApplyTurnForce(m_fTurnMass*ROTOR_COL_TURNMULT*tangentSpeed, colpos - center);
						heli->m_aWheelSpeed[1] = 0.15f;
					}else if(heli->m_aWheelSpeed[1] < 0.075f && heli->m_aWheelSpeed[1] > 0.0f)
						heli->m_aWheelSpeed[1] *= -1.0f;
				}

				float damageImpulse = damageMult * Max(impulse, ROTOR_DEFAULT_DAMAGE*m_fMass/3000.0f);
				if(damageImpulse > m_fDamageImpulse)
					SetDamagedPieceRecord(0, damageImpulse, entity, CWorld::m_aTempColPts[i].normal);

			}

			if(hadCollision && !entity->IsPed())
				DMAudio.ReportCollision(this, entity, SURFACE_CAR_PANEL, SURFACE_TARMAC, 50.0f, 0.09f);
			m_fElasticity = savedElasticity;
		}
	}
	return false;
}


float fBurstSpeedMax = 0.3f;
float fBurstTyreMod = 0.13f;

void
CVehicle::ProcessWheel(CVector &wheelFwd, CVector &wheelRight, CVector &wheelContactSpeed, CVector &wheelContactPoint,
	int32 wheelsOnGround, float thrust, float brake, float adhesion, int8 wheelId, float *wheelSpeed, tWheelState *wheelState, uint16 wheelStatus)
{
	// BUG: using statics here is probably a bad idea
	static bool bAlreadySkidding = false;	// this is never reset
	static bool bBraking;
	static bool bDriving;

#ifdef FIX_SIGNIFICANT_BUGS
	bAlreadySkidding = false;
#endif

	// how much force we want to apply in these axes
	float fwd = 0.0f;
	float right = 0.0f;

	bBraking = brake != 0.0f;
	if(bBraking)
		thrust = 0.0f;
	bDriving = thrust != 0.0f;

	float contactSpeedFwd = DotProduct(wheelContactSpeed, wheelFwd);
	float contactSpeedRight = DotProduct(wheelContactSpeed, wheelRight);

	if(*wheelState != WHEEL_STATE_NORMAL)
		bAlreadySkidding = true;
	*wheelState = WHEEL_STATE_NORMAL;

	adhesion *= CTimer::GetTimeStep();
	if(bAlreadySkidding)
		adhesion *= pHandling->fTractionLoss;

	// moving sideways
	if(contactSpeedRight != 0.0f){
		// exert opposing force
		right = -contactSpeedRight/wheelsOnGround;
		// BUG?
		// contactSpeedRight is independent of framerate but right has timestep as a factor
		// so we probably have to fix this
		// fixing this causes jittery cars at 15fps, and causes the car to move backwards slowly at 18fps
		// at 19fps, the effects are gone ...
		//right *= CTimer::GetTimeStepFix();

		if(wheelStatus == WHEEL_STATUS_BURST){
			float fwdspeed = Min(contactSpeedFwd, fBurstSpeedMax);
			right += fwdspeed * CGeneral::GetRandomNumberInRange(-fBurstTyreMod, fBurstTyreMod);
		}
	}

	if(bDriving){
		fwd = thrust;

		// limit sideways force (why?)
		if(right > 0.0f){
			if(right > adhesion)
				right = adhesion;
		}else{
			if(right < -adhesion)
				right = -adhesion;
		}
	}else if(contactSpeedFwd != 0.0f){
		fwd = -contactSpeedFwd/wheelsOnGround;
#ifdef FIX_BUGS
		// contactSpeedFwd is independent of framerate but fwd has timestep as a factor
		// so we probably have to fix this
		// better get rid of it here too
		//fwd *= CTimer::GetTimeStepFix();
#endif

		if(!bBraking){
			if(m_fGasPedal < 0.01f){
				if(IsBike())
					brake = 0.6f * mod_HandlingManager.fWheelFriction / (pHandling->fMass + 200.0f);
				else if(pHandling->fMass < 500.0f)
					brake = 0.2f * mod_HandlingManager.fWheelFriction / pHandling->fMass;
				else if(GetModelIndex() == MI_RCBANDIT)
					brake = 0.2f * mod_HandlingManager.fWheelFriction / pHandling->fMass;
				else
					brake = mod_HandlingManager.fWheelFriction / pHandling->fMass;
#ifdef FIX_BUGS
				brake *= CTimer::GetTimeStepFix();
#endif
			}
		}

		if(brake > adhesion){
			if(Abs(contactSpeedFwd) > 0.005f)
				*wheelState = WHEEL_STATE_FIXED;
		}else {
			if(fwd > 0.0f){
				if(fwd > brake)
					fwd = brake;
			}else{
				if(fwd < -brake)
					fwd = -brake;
			}
		}
	}

	float speedSq = sq(right) + sq(fwd);
	if(sq(adhesion) < speedSq){
		if(*wheelState != WHEEL_STATE_FIXED){
			if(bDriving && contactSpeedFwd < 0.2f)
				*wheelState = WHEEL_STATE_SPINNING;
			else
				*wheelState = WHEEL_STATE_SKIDDING;
		}

		float l = Sqrt(speedSq);
		float tractionLoss = bAlreadySkidding ? 1.0f : pHandling->fTractionLoss;
		right *= adhesion * tractionLoss / l;
		fwd *= adhesion * tractionLoss / l;
	}

	if(fwd != 0.0f || right != 0.0f){
		CVector totalSpeed = fwd*wheelFwd + right*wheelRight;

		CVector turnDirection = totalSpeed;
		bool separateTurnForce = false;	// BUG: not initialized on PC
		if(pHandling->fSuspensionAntidiveMultiplier > 0.0f){
			if(bBraking){
				separateTurnForce = true;
				turnDirection = totalSpeed - pHandling->fSuspensionAntidiveMultiplier*fwd*wheelFwd;
			}else if(bDriving){
				separateTurnForce = true;
				turnDirection = totalSpeed - 0.5f*pHandling->fSuspensionAntidiveMultiplier*fwd*wheelFwd;
			}
		}

		CVector direction = totalSpeed;

		float speed = totalSpeed.Magnitude();
		float turnSpeed;
		if(separateTurnForce)
			turnSpeed = turnDirection.Magnitude();
		else
			turnSpeed = speed;
		direction.Normalise();
		if(separateTurnForce)
			turnDirection.Normalise();
		else
			turnDirection = direction;

		float impulse = speed*m_fMass;
		float turnImpulse = turnSpeed*GetMass(wheelContactPoint, turnDirection);

		ApplyMoveForce(impulse * direction);
		ApplyTurnForce(turnImpulse * turnDirection, wheelContactPoint);
	}
}

float fBurstBikeSpeedMax = 0.12f;
float fBurstBikeTyreMod = 0.05f;
float fTweakBikeWheelTurnForce = 2.0f;

void
CVehicle::ProcessBikeWheel(CVector &wheelFwd, CVector &wheelRight, CVector &wheelContactSpeed, CVector &wheelContactPoint,
	int32 wheelsOnGround, float thrust, float brake, float adhesion, float destabTraction, int8 wheelId, float *wheelSpeed, tWheelState *wheelState, eBikeWheelSpecial special, uint16 wheelStatus)
{
	// BUG: using statics here is probably a bad idea
	static bool bAlreadySkidding = false;	// this is never reset
	static bool bBraking;
	static bool bDriving;
	static bool bReversing;

#ifdef FIX_SIGNIFICANT_BUGS
	bAlreadySkidding = false;
#endif

	// how much force we want to apply in these axes
	float fwd = 0.0f;
	float right = 0.0f;

	bBraking = brake != 0.0f;
	if(bBraking)
		thrust = 0.0f;
	bDriving = thrust != 0.0f;
	bReversing = thrust < 0.0f;

	float contactSpeedFwd = DotProduct(wheelContactSpeed, wheelFwd);
	float contactSpeedRight;

	if(*wheelState != WHEEL_STATE_NORMAL)
		bAlreadySkidding = true;
	*wheelState = WHEEL_STATE_NORMAL;

	adhesion *= CTimer::GetTimeStep();
	if(bAlreadySkidding)
		adhesion *= pHandling->fTractionLoss;

	if(special == BIKE_WHEELSPEC_2 || special == BIKE_WHEELSPEC_3)
		contactSpeedRight = 0.0f;
	else
		contactSpeedRight = DotProduct(wheelContactSpeed, wheelRight);

	// moving sideways
	if(contactSpeedRight != 0.0f){
		// exert opposing force
		right = -contactSpeedRight/wheelsOnGround;
#ifdef FIX_BUGS
		// contactSpeedRight is independent of framerate but right has timestep as a factor
		// so we probably have to fix this
		// see above
		//right *= CTimer::GetTimeStepFix();
#endif

		if(wheelStatus == WHEEL_STATUS_BURST){
			float fwdspeed = Min(contactSpeedFwd, fBurstBikeSpeedMax);
			right += fwdspeed * CGeneral::GetRandomNumberInRange(-fBurstBikeTyreMod, fBurstBikeTyreMod);
		}
	}

	if(bDriving){
		fwd = thrust;

		// limit sideways force (why?)
		if(right > 0.0f){
			if(right > adhesion)
				right = adhesion;
		}else{
			if(right < -adhesion)
				right = -adhesion;
		}
	}else if(contactSpeedFwd != 0.0f){
		fwd = -contactSpeedFwd/wheelsOnGround;
#ifdef FIX_BUGS
		// contactSpeedFwd is independent of framerate but fwd has timestep as a factor
		// so we probably have to fix this
		// see above
		//fwd *= CTimer::GetTimeStepFix();
#endif

		if(!bBraking){
			if(m_fGasPedal < 0.01f){
				if(IsBike())
					brake = 0.6f * mod_HandlingManager.fWheelFriction / (pHandling->fMass + 200.0f);
				else if(pHandling->fMass < 500.0f)
					brake = mod_HandlingManager.fWheelFriction / m_fMass;
				else if(GetModelIndex() == MI_RCBANDIT)
					brake = 0.2f * mod_HandlingManager.fWheelFriction / m_fMass;
				else
					brake = mod_HandlingManager.fWheelFriction / m_fMass;
#ifdef FIX_BUGS
				brake *= CTimer::GetTimeStepFix();
#endif
			}
		}

		if(brake > adhesion){
			if(Abs(contactSpeedFwd) > 0.005f)
				*wheelState = WHEEL_STATE_FIXED;
		}else {
			if(fwd > 0.0f){
				if(fwd > brake)
					fwd = brake;
			}else{
				if(fwd < -brake)
					fwd = -brake;
			}
		}
	}

	float speedSq = sq(right) + sq(fwd);
	if(sq(adhesion) < speedSq){
		if(*wheelState != WHEEL_STATE_FIXED){
			if(bDriving && contactSpeedFwd < 0.2f)
				*wheelState = WHEEL_STATE_SPINNING;
			else
				*wheelState = WHEEL_STATE_SKIDDING;
		}

		float l = Sqrt(speedSq);
		float tractionLoss = bAlreadySkidding ? 1.0f : pHandling->fTractionLoss;
		right *= adhesion * tractionLoss / l;
		fwd *= adhesion * tractionLoss / l;

		if(destabTraction < 1.0f)
			right *= destabTraction;
	}else if(destabTraction < 1.0f){
		if(!bAlreadySkidding)
			destabTraction *= pHandling->fTractionLoss;
		if(sq(adhesion*destabTraction) < speedSq){
			float l = Sqrt(speedSq);
			right *= adhesion * destabTraction / l;
		}
	}

	if(fwd != 0.0f || right != 0.0f){
		CVector direction = fwd*wheelFwd + right*wheelRight;

		float speed = direction.Magnitude();
		direction.Normalise();

		float impulse = speed*m_fMass;
		float turnImpulse = speed*GetMass(wheelContactPoint, direction);
		CVector vTurnImpulse = turnImpulse * direction;
		ApplyMoveForce(impulse * direction);

		float turnRight = DotProduct(vTurnImpulse, GetRight());
		float contactRight = DotProduct(wheelContactPoint, GetRight());
		float contactFwd = DotProduct(wheelContactPoint, GetForward());

		if(wheelId != BIKEWHEEL_REAR || !bBraking && !bReversing)
			ApplyTurnForce((vTurnImpulse - turnRight*GetRight()) * fTweakBikeWheelTurnForce,
				wheelContactPoint - contactRight*GetRight());

		ApplyTurnForce(turnRight*GetRight(), contactFwd*GetForward());
	}
}

float
CVehicle::ProcessWheelRotation(tWheelState state, const CVector &fwd, const CVector &speed, float radius)
{
	float angularVelocity;
	switch(state){
	case WHEEL_STATE_SPINNING:
		angularVelocity = -1.1f;	// constant speed forward
		break;
	case WHEEL_STATE_FIXED:
		angularVelocity = 0.0f;		// not moving
		break;
	default:
		angularVelocity = -DotProduct(fwd, speed) / radius;	// forward speed
		break;
	}
	return angularVelocity * CTimer::GetTimeStep();
}

int
CVehicle::FindTyreNearestPoint(float x, float y)
{
	CVector pos = CVector(x - GetPosition().x, y - GetPosition().y, 0.0f);
	float fwd = DotProduct(GetForward(), pos);
	float right = DotProduct(GetRight(), pos);

	int piece;
	if(IsBike()){
		piece = fwd > 0.0f ? CAR_PIECE_WHEEL_LF : CAR_PIECE_WHEEL_LR;
	}else{
		piece = fwd > 0.0f ?
			right > 0.0f ? CAR_PIECE_WHEEL_RF : CAR_PIECE_WHEEL_LF :
			right > 0.0f ? CAR_PIECE_WHEEL_RR : CAR_PIECE_WHEEL_LR;
	}
	return piece - CAR_PIECE_WHEEL_LF;
}

// Compute Rhino MBT composite armor penetration by weapon caliber and impact aspect/top-attack angle.
static float
ComputeRhinoArmorDamage(CVehicle *pTank, CEntity *damagedBy, eWeaponType weaponType, float damage, const CVector &hitPos)
{
	switch (weaponType) {
	case WEAPONTYPE_GRENADE:
	case WEAPONTYPE_MOLOTOV:
	case WEAPONTYPE_ROCKET:
	case WEAPONTYPE_EXPLOSION:
		return damage * 0.28f; // ~3-4 direct rockets/RPG/bombs (~308 dmg) to torch & kill

	case WEAPONTYPE_FLAMETHROWER:
		return damage * 0.35f;

	case WEAPONTYPE_RAMMEDBYCAR:
		return damage * 0.15f;

	case WEAPONTYPE_MINIGUN:
		return damage * 0.06f; // ~8.4 dmg/rd

	case WEAPONTYPE_HELICANNON:
		if (damage < 160.0f)
			return damage * 0.06f; // 20mm Vulcan (F-16/F-18): light chip damage only
		{
			// 30mm AP cannons (Su-25/Su-27/MiG-29/Hunter): top-attack dive & rear engine deck bypass glacis
			float aspectMult = 0.28f; // Side hull baseline
			bool bValidHitPos = (hitPos.MagnitudeSqr() > 0.001f) &&
			                    ((hitPos - pTank->GetPosition()).MagnitudeSqr() <= SQR(16.0f));
			CVector refPos = bValidHitPos ? hitPos : pTank->GetPosition();
			if (bValidHitPos) {
				CVector delta = hitPos - pTank->GetPosition();
				const CMatrix &mat = pTank->GetMatrix();
				float localY = DotProduct(delta, mat.GetForward());
				float localZ = DotProduct(delta, mat.GetUp());
				if (localZ > 0.35f)
					aspectMult = 0.48f; // Turret roof / upper hull
				else if (localY < -1.4f)
					aspectMult = 0.44f; // Rear engine deck
				else if (localY > 1.2f)
					aspectMult = 0.16f; // Heavy front glacis
			}
			if (damagedBy) {
				CVector inDir = refPos - damagedBy->GetPosition();
				float dist = inDir.Magnitude();
				if (dist > 1.0f && (inDir.z / dist) < -0.35f)
					aspectMult = Max(aspectMult, 0.48f); // Steep dive / elevated gunship top-attack
			}
			return damage * aspectMult;
		}

	default:
		// Immune to all small arms, rifles, shotguns, Sea Sparrow MG, and melee
		return 0.0f;
	}
}

static float
ComputeLightArmorDamage(eWeaponType type, float damage)
{
	switch (type) {
	case WEAPONTYPE_M16A1:
		return 0.20f * damage;
	case WEAPONTYPE_M249:
		return 0.25f * damage;
	case WEAPONTYPE_M4:
	case WEAPONTYPE_RUGER:
	case WEAPONTYPE_M60:
	case WEAPONTYPE_MINIGUN:
		return 0.35f * damage;
	case WEAPONTYPE_HELICANNON:
	case WEAPONTYPE_GRENADE:
	case WEAPONTYPE_MOLOTOV:
	case WEAPONTYPE_FLAMETHROWER:
	case WEAPONTYPE_ROCKET:
	case WEAPONTYPE_EXPLOSION:
		return 0.55f * damage;
	case WEAPONTYPE_RAMMEDBYCAR:
		return 0.45f * damage;
	default:
		return 0.0f;
	}
}

void
CVehicle::InflictDamage(CEntity *damagedBy, eWeaponType weaponType, float damage, CVector pos)
{
	if (!bCanBeDamaged)
		return;
	if (GetStatus() != STATUS_PLAYER && bOnlyDamagedByPlayer && !IsPlayerAttacker(damagedBy))
		return;

	bool bFrightensDriver = false;
	switch (weaponType) {
	case WEAPONTYPE_UNARMED:
	case WEAPONTYPE_BRASSKNUCKLE:
	case WEAPONTYPE_SCREWDRIVER:
	case WEAPONTYPE_GOLFCLUB:
	case WEAPONTYPE_NIGHTSTICK:
	case WEAPONTYPE_KNIFE:
	case WEAPONTYPE_BASEBALLBAT:
	case WEAPONTYPE_HAMMER:
	case WEAPONTYPE_CLEAVER:
	case WEAPONTYPE_MACHETE:
	case WEAPONTYPE_KATANA:
	case WEAPONTYPE_CHAINSAW:
		if (bMeleeProof)
			return;
		break;
	case WEAPONTYPE_COLT45:
	case WEAPONTYPE_PYTHON:
	case WEAPONTYPE_SHOTGUN:
	case WEAPONTYPE_SPAS12_SHOTGUN:
	case WEAPONTYPE_STUBBY_SHOTGUN:
	case WEAPONTYPE_TEC9:
	case WEAPONTYPE_UZI:
	case WEAPONTYPE_SILENCED_INGRAM:
	case WEAPONTYPE_MP5:
	case WEAPONTYPE_M4:
	case WEAPONTYPE_RUGER:
	case WEAPONTYPE_M249:
	case WEAPONTYPE_M16A1:
	case WEAPONTYPE_SNIPERRIFLE:
	case WEAPONTYPE_LASERSCOPE:
	case WEAPONTYPE_M60:
	case WEAPONTYPE_MINIGUN:
	case WEAPONTYPE_HELICANNON:
	case WEAPONTYPE_UZI_DRIVEBY:
		if (bBulletProof)
			return;
		bFrightensDriver = true;
		break;
	case WEAPONTYPE_GRENADE:
	case WEAPONTYPE_MOLOTOV:
	case WEAPONTYPE_ROCKET:
	case WEAPONTYPE_EXPLOSION:
		if (bExplosionProof)
			return;
		bFrightensDriver = true;
		break;
	case WEAPONTYPE_FLAMETHROWER:
		if (bFireProof)
			return;
		break;
	case WEAPONTYPE_RAMMEDBYCAR:
		if (bCollisionProof)
			return;
		break;
	default:
		break;
	}

	if(bFrightensDriver && GetStatus() == STATUS_PLAYER && m_fHealth < 250.0f)
		return;

	const eGroundArmorClass armorCls = CGroundVehicleMgr::GetArmorClass(this);
	if (armorCls == GROUND_ARMOR_HEAVY_MBT) {
		damage = ComputeRhinoArmorDamage(this, damagedBy, weaponType, damage, pos) * CGroundVehicleMgr::GetArmorDamageScale(this);
		if (damage <= 0.0f)
			return;
	} else if (armorCls == GROUND_ARMOR_LIGHT) {
		damage = ComputeLightArmorDamage(weaponType, damage) * CGroundVehicleMgr::GetArmorDamageScale(this);
		if (damage <= 0.0f)
			return;
	}

	if(GetStatus() == STATUS_PLAYER && CStats::GetPercentageProgress() >= 100.0f)
		damage *= 0.5f;

	if(damage > 10.0f && IsPlayerAttacker(damagedBy) && GetStatus() != STATUS_WRECKED){
		CWorld::Players[CWorld::PlayerInFocus].m_nHavocLevel += 2;
		CWorld::Players[CWorld::PlayerInFocus].m_fMediaAttention += 1.0f;
		CStats::PropertyDestroyed += CGeneral::GetRandomNumberInRange(5, 25);
	}

	// Pop tires
	if(damagedBy && damagedBy->IsPed() && (IsCar() || IsBike())){
		int accuracy = 0;
		switch(weaponType){
		case WEAPONTYPE_COLT45:
			accuracy = 10;
			break;
		case WEAPONTYPE_PYTHON:
			if(!((CPed*)damagedBy)->IsPlayer())
				accuracy = 64;
			break;
		case WEAPONTYPE_SHOTGUN:
		case WEAPONTYPE_STUBBY_SHOTGUN:
		case WEAPONTYPE_M60:
		case WEAPONTYPE_HELICANNON:
			accuracy = 25;
			break;
		case WEAPONTYPE_TEC9:
		case WEAPONTYPE_UZI:
		case WEAPONTYPE_SILENCED_INGRAM:
		case WEAPONTYPE_MP5:
		case WEAPONTYPE_UZI_DRIVEBY:
			accuracy = 15;
			break;
		case WEAPONTYPE_M4:
		case WEAPONTYPE_RUGER:
		case WEAPONTYPE_M249:
		case WEAPONTYPE_M16A1:
			if(!((CPed*)damagedBy)->IsPlayer())
				accuracy = 15;
			break;
		}

		if(((CPed*)damagedBy)->IsPlayer() && (CCamera::m_bUseMouse3rdPerson || TheCamera.Using1stPersonWeaponMode()))
			accuracy = 0;

		if(accuracy != 0 && !bTyresDontBurst && (CGeneral::GetRandomNumber()&0x7F) < accuracy){
			if(IsBike())
				BurstTyre(FindTyreNearestPoint(pos.x, pos.y) + CAR_PIECE_WHEEL_LF, false);
			else if(GetVehicleAppearance() == VEHICLE_APPEARANCE_CAR)
				BurstTyre(FindTyreNearestPoint(pos.x, pos.y) + CAR_PIECE_WHEEL_LF, true);
		}
	}

	if (m_fHealth > 0.0f) {
		bool bAirUnitAdjusted = false;
#ifdef AIR_UNIT_MANAGER
		if (CAirUnitMgr::IsManagedVehicle(this)) {
			damage = CAirUnitMgr::AdjustIncomingDamage(this, weaponType, damage);
			bAirUnitAdjusted = true;
		}
#endif
		if (!bAirUnitAdjusted && (weaponType == WEAPONTYPE_EXPLOSION || weaponType == WEAPONTYPE_ROCKET)) {
			const CAircraftSpec *pDmgSpec = GetAircraftSpec(this);
			if (pDmgSpec)
				damage *= pDmgSpec->fExplosionDamageScale;
			else
			{
				const CHeliSpec *pHeliDmgSpec = GetHeliSpec(this);
				if (pHeliDmgSpec)
					damage *= pHeliDmgSpec->fExplosionDamageScale;
			}
		}
		if (VehicleCreatedBy == RANDOM_VEHICLE && pDriver &&
			!CGroundVehicleMgr::IsHeavyArmor(this) &&
			(GetStatus() == STATUS_SIMPLE || GetStatus() == STATUS_PHYSICS) &&
			AutoPilot.m_nCarMission == MISSION_CRUISE) {
			if (m_randomSeed < DAMAGE_FLEE_IN_CAR_PROBABILITY_VALUE) {
				CCarCtrl::SwitchVehicleToRealPhysics(this);
				AutoPilot.m_nDrivingStyle = DRIVINGSTYLE_AVOID_CARS;
				AutoPilot.m_nCruiseSpeed = GAME_SPEED_TO_CARAI_SPEED * pHandling->Transmission.fMaxCruiseVelocity;
				SetStatus(STATUS_PHYSICS);
			}
		}
		m_nLastWeaponDamage = weaponType;
		SetDamageReference(m_pLastDamageEntity, damagedBy);
		float oldHealth = m_fHealth;
		if (m_fHealth > damage) {
			m_fHealth -= damage;
			CHeli::NoteGunshipHullDamage(this, oldHealth, damagedBy);
#ifdef MODERN_TPS_COMBAT
			ReportTpsFighterVehicleDamage(damagedBy, this, weaponType, oldHealth);
			if(this != FindPlayerVehicle() && GetStatus() != STATUS_WRECKED && m_fHealth < oldHealth - .01f
				&& IsTpsAttributedGunSource(damagedBy) && IsTpsGunDamageMethod(weaponType)
				&& (IsTpsVehicleGunSource() || IsTpsAirVehicle(this)) && CanReportTpsVehicleDamage(this))
				QueueTpsHitMarker(TPS_HIT);
#endif
			if (VehicleCreatedBy == RANDOM_VEHICLE && !IsBoat() &&
				(!CGroundVehicleMgr::IsHeavyArmor(this) || m_fHealth < DAMAGE_HEALTH_TO_CATCH_FIRE)) {
				switch (GetStatus()) {
				case STATUS_SIMPLE:
				case STATUS_PHYSICS:
					if(AutoPilot.m_nDrivingStyle == DRIVINGSTYLE_PLOUGH_THROUGH ||
					   CGeneral::GetRandomNumberInRange(0.0f, 1.0f) > 0.5f && AutoPilot.m_nCarMission == MISSION_CRUISE){
						// Drive away like a maniac
						if(pDriver && pDriver->m_objective != OBJECTIVE_LEAVE_CAR){
							if(AutoPilot.m_nDrivingStyle != DRIVINGSTYLE_PLOUGH_THROUGH)
								AutoPilot.m_nCruiseSpeed *= 1.5f;
							AutoPilot.m_nDrivingStyle = DRIVINGSTYLE_PLOUGH_THROUGH;
						}
					}else{
						// Leave vehicle
						if (pDriver && pDriver->CharCreatedBy != MISSION_CHAR) {
							SetStatus(STATUS_ABANDONED);
							pDriver->bFleeAfterExitingCar = true;
							pDriver->SetObjective(OBJECTIVE_LEAVE_CAR, this);
							pDriver->Say(SOUND_PED_FLEE_SPRINT);
						}
						int time = 200;
						for (int i = 0; i < m_nNumMaxPassengers; i++) {
							if (pPassengers[i] &&
							    pPassengers[i]->m_objective != OBJECTIVE_LEAVE_CAR &&
							    pPassengers[i]->CharCreatedBy != MISSION_CHAR) {
								pPassengers[i]->bFleeAfterExitingCar = true;
								pPassengers[i]->SetObjective(OBJECTIVE_LEAVE_CAR, this);
								pPassengers[i]->m_objectiveTimer = CTimer::GetTimeInMilliseconds() + time;
								pPassengers[i]->Say(SOUND_PED_FLEE_SPRINT);
								time += 200;
							}
						}
					}
					break;
				default:
					break;
				}
			}
			if (oldHealth >= DAMAGE_HEALTH_TO_CATCH_FIRE && m_fHealth < DAMAGE_HEALTH_TO_CATCH_FIRE) {
				if (GetStatus() == STATUS_SIMPLE) {
					SetStatus(STATUS_PHYSICS);
					CCarCtrl::SwitchVehicleToRealPhysics(this);
				}
				m_lastBurnMs = uint16(CTimer::GetTimeInMilliseconds());
				if (IsCar()) {
					CAutomobile* pThisCar = (CAutomobile*)this;
					pThisCar->Damage.SetEngineStatus(ENGINE_STATUS_ON_FIRE);
					SetDamageReference(pThisCar->m_pSetOnFireEntity, damagedBy);
				} else if (IsBoat()) {
					SetDamageReference(((CBoat*)this)->m_pSetOnFireEntity, damagedBy);
				} else if (IsBike()) {
					((CBike*)this)->bIsOnFire = true;
					SetDamageReference(((CBike*)this)->m_pSetOnFireEntity, damagedBy);
				}
			}
		}
		else {
			m_fHealth = 0.0f;
			CHeli::NoteGunshipHullDamage(this, oldHealth, damagedBy);
			if (weaponType == WEAPONTYPE_EXPLOSION && !IsHeli()) {
				// between 1000 and 3047. Also not very nice: can't be saved by respray or cheat
				StartBombTimer(CombatClock::VehicleDelay(CGeneral::GetRandomNumber()), damagedBy);
			}
			else {
				BlowUpCar(damagedBy);
#ifdef MODERN_TPS_COMBAT
				ReportTpsFighterVehicleDamage(damagedBy, this, weaponType, oldHealth);
#endif
			}
		}
#ifdef AIR_VIGILANTE_MISSION
		if (bAirUnitAdjusted && m_fHealth < DAMAGE_HEALTH_TO_CATCH_FIRE)
			CAirUnitMgr::NoteVigilanteDamage(this);
#endif
	}
#ifdef FIX_BUGS // removing dumb case when shooting police car in player's own garage gives wanted level
	if (GetModelIndex() == MI_POLICE && damagedBy == FindPlayerPed() && damagedBy != nil && !bHasBeenOwnedByPlayer)
#else
	if (GetModelIndex() == MI_POLICE && damagedBy == FindPlayerPed())
#endif
		FindPlayerPed()->SetWantedLevelNoDrop(1);
}

void
CVehicle::DoFixedMachineGuns(void)
{
	if(TheCamera.Cams[TheCamera.ActiveCam].DirectionWasLooking == LOOKING_FORWARD){
		if(CPad::GetPad(0)->GetCarGunFired() && !bGunSwitchedOff){
			FireFixedMachineGuns();
		}else{
			if(CTimer::GetTimeInMilliseconds() > m_nGunFiringTime + 1400)
				m_nAmmoInClip = 20;
		}
	}
}

void
CVehicle::FireFixedMachineGuns(void)
{
	// A pursuing boat can lose its driver before its AI mission is cleared.
	if (!pDriver)
		return;

	if (CTimer::GetTimeInMilliseconds() <= m_nGunFiringTime + 150)
		return;
	const bool policeBurst = GetModelIndex() == MI_PREDATOR &&
		AutoPilot.m_nCarMission == MISSION_ATTACKPLAYER && !pDriver->IsPlayer();
	CVector source, target;
	float dx, dy, len;

	dx = GetForward().x;
	dy = GetForward().y;
	len = Sqrt(SQR(dx) + SQR(dy));
	if (len < 0.1f) len = 0.1f;
	dx /= len;
	dy /= len;

	m_nGunFiringTime = CTimer::GetTimeInMilliseconds();

	// Converge horizontally 45 m ahead of the boat, retaining vertical aim and spread.
	const CVector convergence = GetModelIndex() == MI_PREDATOR
		? CVector(dy, -dx, 0.0f) * (2.0f * 60.0f / (45.0f - 2.5f))
		: CVector(0.0f, 0.0f, 0.0f);
	source = GetMatrix() * CVector(2.0f, 2.5f, 1.0f);
	target = source + CVector(dx, dy, 0.0f) * 60.0f - convergence;
	target += CVector(
		((CGeneral::GetRandomNumber() & 0xFF) - 128) * 0.015f,
		((CGeneral::GetRandomNumber() & 0xFF) - 128) * 0.015f,
		((CGeneral::GetRandomNumber() & 0xFF) - 128) * 0.02f);
	CWeapon::DoTankDoomAiming(this, pDriver, &source, &target);
	FireOneInstantHitRound(&source, &target, 15, this);

	// The first impact can remove the driver before the second gun aims.
	if (pDriver) {
		source = GetMatrix() * CVector(-2.0f, 2.5f, 1.0f);
		target = source + CVector(dx, dy, 0.0f) * 60.0f + convergence;
		target += CVector(
			((CGeneral::GetRandomNumber() & 0xFF) - 128) * 0.015f,
			((CGeneral::GetRandomNumber() & 0xFF) - 128) * 0.015f,
			((CGeneral::GetRandomNumber() & 0xFF) - 128) * 0.02f);
		CWeapon::DoTankDoomAiming(this, pDriver, &source, &target);
		FireOneInstantHitRound(&source, &target, 15, this);
	}

	DMAudio.PlayOneShot(m_audioEntityId, SOUND_WEAPON_SHOT_FIRED, 0.0f);

	m_nAmmoInClip--;
	if (m_nAmmoInClip == 0) {
		m_nAmmoInClip = 20;
		m_nGunFiringTime = CTimer::GetTimeInMilliseconds() + 1400;
	} else if (policeBurst && m_nAmmoInClip % 4 == 0) {
		// Give a pursued boat time to turn between four-volley police bursts.
		m_nGunFiringTime += 1400;
	}
}

void
CVehicle::ActivateBomb(void)
{
	if(m_bombType == CARBOMB_TIMED){
		m_bombType = CARBOMB_TIMEDACTIVE;
		StartBombTimer(7000, FindPlayerPed());
		CGarages::TriggerMessage("GA_12", -1, 3000, -1);
		DMAudio.PlayOneShot(m_audioEntityId, SOUND_BOMB_TIMED_ACTIVATED, 1.0f);
	}else if(m_bombType == CARBOMB_ONIGNITION){
		m_bombType = CARBOMB_ONIGNITIONACTIVE;
		CGarages::TriggerMessage("GA_12", -1, 3000, -1);
		DMAudio.PlayOneShot(m_audioEntityId, SOUND_BOMB_ONIGNITION_ACTIVATED, 1.0f);
	}
}

void
CVehicle::ActivateBombWhenEntered(void)
{
	if(pDriver){
		if(!bDriverLastFrame && m_bombType == CARBOMB_ONIGNITIONACTIVE){
			// If someone enters the car and there is a bomb, detonate
			StartBombTimer(1000, m_pBombRigger);
			DMAudio.PlayOneShot(m_audioEntityId, SOUND_BOMB_TICK, 1.0f);
		}
		bDriverLastFrame = true;
	}else
		bDriverLastFrame = false;
}

void
CVehicle::ExtinguishCarFire(void)
{
	if(GetStatus() != STATUS_WRECKED)
		m_fHealth = Max(m_fHealth, 300.0f);
	if(m_pCarFire)
		m_pCarFire->Extinguish();
	if(IsCar()){
		CAutomobile *car = (CAutomobile*)this;
		if(car->Damage.GetEngineStatus() >= ENGINE_STATUS_ON_FIRE)
			car->Damage.SetEngineStatus(ENGINE_STATUS_ON_FIRE-10);
		car->m_fFireBlowUpTimer = 0.0f;
	}
}

bool
CVehicle::ShufflePassengersToMakeSpace(void)
{
	if (m_nNumPassengers >= m_nNumMaxPassengers)
		return false;
	if (pPassengers[1] &&
		!(m_nGettingInFlags & CAR_DOOR_FLAG_LR) &&
		IsRoomForPedToLeaveCar(CAR_DOOR_LR, nil)) {
		if (!pPassengers[2] && !(m_nGettingInFlags & CAR_DOOR_FLAG_RR)) {
			pPassengers[2] = pPassengers[1];
			pPassengers[1] = nil;
			pPassengers[2]->m_vehDoor = CAR_DOOR_RR;
			return true;
		}
		if (!pPassengers[0] && !(m_nGettingInFlags & CAR_DOOR_FLAG_RF)) {
			pPassengers[0] = pPassengers[1];
			pPassengers[1] = nil;
			pPassengers[0]->m_vehDoor = CAR_DOOR_RF;
			return true;
		}
		return false;
	}
	if (pPassengers[2] &&
		!(m_nGettingInFlags & CAR_DOOR_FLAG_RR) &&
		IsRoomForPedToLeaveCar(CAR_DOOR_RR, nil)) {
		if (!pPassengers[1] && !(m_nGettingInFlags & CAR_DOOR_FLAG_LR)) {
			pPassengers[1] = pPassengers[2];
			pPassengers[2] = nil;
			pPassengers[1]->m_vehDoor = CAR_DOOR_LR;
			return true;
		}
		if (!pPassengers[0] && !(m_nGettingInFlags & CAR_DOOR_FLAG_RF)) {
			pPassengers[0] = pPassengers[2];
			pPassengers[2] = nil;
			pPassengers[0]->m_vehDoor = CAR_DOOR_RF;
			return true;
		}
		return false;
	}
	if (pPassengers[0] &&
		!(m_nGettingInFlags & CAR_DOOR_FLAG_RF) &&
		IsRoomForPedToLeaveCar(CAR_DOOR_RF, nil)) {
		if (!pPassengers[1] && !(m_nGettingInFlags & CAR_DOOR_FLAG_LR)) {
			pPassengers[1] = pPassengers[0];
			pPassengers[0] = nil;
			pPassengers[1]->m_vehDoor = CAR_DOOR_LR;
			return true;
		}
		if (!pPassengers[2] && !(m_nGettingInFlags & CAR_DOOR_FLAG_RR)) {
			pPassengers[2] = pPassengers[0];
			pPassengers[0] = nil;
			pPassengers[2]->m_vehDoor = CAR_DOOR_RR;
			return true;
		}
		return false;
	}
	return false;
}

void
CVehicle::MakeNonDraggedPedsLeaveVehicle(CPed *ped1, CPed *ped2, CPlayerPed *&player, CCopPed *&cop)
{
	int i;
	player = nil;
	cop = nil;

	if(ped1->IsPlayer() && ped2->m_nPedType == PEDTYPE_COP &&
	   ((CPlayerPed*)ped1)->m_pWanted->GetWantedLevel() > 0 &&
	   ped2->m_pedInObjective == ped1){
		player = (CPlayerPed*)ped1;
		cop = (CCopPed*)ped2;
		return;
	}

	bool ped1IsDriver = ped1 == pDriver;

	// Just what the hell is this weird code?
	CPed *peds[9];
	CPed *peds2[9];
	int numPeds = 0;
	int numPeds2 = 0;
	for(i = 0; i < m_nNumMaxPassengers; i++){
		CPed *p = pPassengers[i];
		if(p && p != ped1 && !p->bStayInCarOnJack){
			peds[numPeds++] = p;
			// uhh what?
			if(i > 0 || ped1IsDriver)
				peds2[numPeds2++] = p;
		}
	}

	// So we're copying this array for no reason...
	CPed *peds3[9];
	int numPeds3 = 0;
	for(i = 0; i < numPeds; i++){
		if(peds[i]->IsPlayer() && ped2->m_nPedType == PEDTYPE_COP &&
		   ((CPlayerPed*)peds[i])->m_pWanted->GetWantedLevel() > 0 &&
		   ped2->m_pedInObjective == peds[i]){
			player = (CPlayerPed*)peds[i];
			cop = (CCopPed*)ped2;
			return;
		}
		peds3[numPeds3++] = peds[i];
	}

	int time = 1800;
	for(i = 0; i < numPeds3; i++){
		peds3[i]->m_leaveCarTimer = CTimer::GetTimeInMilliseconds() + time;
		peds3[i]->SetObjective(OBJECTIVE_LEAVE_CAR, this);
		time += CGeneral::GetRandomNumberInRange(300.0f, 600.0f);
	}

	if(IsCar() && numPeds2 > 0 && CGeneral::GetRandomTrueFalse())
		for(i = 0; i < numPeds2; i++)
			if(peds2[i]->IsFemale() || CGeneral::GetRandomTrueFalse()){
				peds2[i]->m_leaveCarTimer = CTimer::GetTimeInMilliseconds() + 10000;
				peds2[i]->bHeldHostageInCar = true;
				peds2[i]->bFleeAfterExitingCar = true;
			}
}

void
CVehicle::StartBombTimer(int16 delay, CEntity *source)
{
	m_nBombTimer = delay;
	m_lastBombMs = uint16(CTimer::GetTimeInMilliseconds());
	SetDamageReference(m_pBlowUpEntity, source);
}

uint32
CVehicle::BurnFrameMs(void)
{
	return CombatClock::Advance(m_lastBurnMs, CTimer::GetTimeInMilliseconds(), CTimer::GetGameFrameMs());
}

void
CVehicle::ProcessDelayedExplosion(void)
{
	if(m_nBombTimer == 0)
		return;

	const int tick = CombatClock::Advance(m_lastBombMs, CTimer::GetTimeInMilliseconds(), CTimer::GetGameFrameMs());
	int16 prev = m_nBombTimer;
	if(tick > m_nBombTimer)
		m_nBombTimer = 0;
	else
		m_nBombTimer -= tick;

	if(IsCar() && ((CAutomobile*)this)->m_bombType == CARBOMB_TIMEDACTIVE && (m_nBombTimer & 0xFE00) != (prev & 0xFE00))
		DMAudio.PlayOneShot(m_audioEntityId, SOUND_CAR_BOMB_TICK, 0.0f);

	if (m_nBombTimer == 0)
		BlowUpCar(m_pBlowUpEntity);
}

bool
CVehicle::IsLawEnforcementVehicle(void)
{
	if (CGroundVehicleMgr::IsLawEnforcement(this))
		return true;
	switch(GetModelIndex()){
	case MI_PATRIOT:
		// bIsLawEnforcer is cleared when the driver exits; retain the vehicle's origin.
		return VehicleCreatedBy == RANDOM_VEHICLE && bCreatedAsPoliceVehicle;
	case MI_POLICE:
	case MI_ENFORCER:
	case MI_PREDATOR:
	case MI_RHINO:
	case MI_BARRACKS:
	case MI_FBIRANCH:
	case MI_VICECHEE:
		return true;
	default:
		return false;
	}
}

bool
CVehicle::UsesSiren(void)
{
	if (CGroundVehicleMgr::HasSiren(this))
		return true;
	switch(GetModelIndex()){
	case MI_FIRETRUCK:
	case MI_AMBULAN:
	case MI_FBICAR:
	case MI_MRWHOOP:
	case MI_POLICE:
	case MI_ENFORCER:
	case MI_PREDATOR:
	case MI_FBIRANCH:
	case MI_VICECHEE:
		return true;
	default:
		return false;
	}
}

bool
CVehicle::IsVehicleNormal(void)
{
	if (!pDriver || m_nNumPassengers != 0 || GetStatus() == STATUS_WRECKED)
		return false;
	return GetModelInfo()->m_vehicleClass != -1;
}

bool
CVehicle::CarHasRoof(void)
{
	if((pHandling->Flags & HANDLING_HAS_NO_ROOF) == 0)
		return true;
	// component 0 is assumed to be a roof
	return m_aExtras[0] == 0 || m_aExtras[1] == 0;
}

bool
CVehicle::IsUpsideDown(void)
{
	if(GetUp().z > -0.9f)
		return false;
	return true;
}

bool
CVehicle::IsOnItsSide(void)
{
	if(GetRight().z < 0.8f && GetRight().z > -0.8f)
		return false;
	return true;
}

bool
CVehicle::CanBeDeleted(void)
{
	int i;

	if(m_nNumGettingIn || m_nGettingOutFlags)
		return false;

	if(pDriver){
		// This looks like it was inlined
		if(pDriver->CharCreatedBy == MISSION_CHAR)
			return false;
		if(pDriver->GetPedState() != PED_DRIVING &&
		   pDriver->GetPedState() != PED_DEAD)
			return false;
	}

	for(i = 0; i < ARRAY_SIZE(pPassengers); i++){
		// Same check as above
		if(pPassengers[i]){
			if(pPassengers[i]->CharCreatedBy == MISSION_CHAR)
				return false;
			if(pPassengers[i]->GetPedState() != PED_DRIVING &&
			   pPassengers[i]->GetPedState() != PED_DEAD)
				return false;
		}
		// and then again... probably because something was inlined
		if(pPassengers[i]){
			if(pPassengers[i]->GetPedState() != PED_DRIVING &&
			   pPassengers[i]->GetPedState() != PED_DEAD)
				return false;
		}
	}

	switch(VehicleCreatedBy){
	case RANDOM_VEHICLE: return true;
	case MISSION_VEHICLE: return false;
	case PARKED_VEHICLE: return true;
	case PERMANENT_VEHICLE: return false;
	}
	return true;
}

bool
CVehicle::CanPedOpenLocks(CPed *ped)
{
	if(m_nDoorLock == CARLOCK_LOCKED ||
	   m_nDoorLock == CARLOCK_LOCKED_INITIALLY ||
	   m_nDoorLock == CARLOCK_LOCKED_PLAYER_INSIDE ||
	   m_nDoorLock == CARLOCK_LOCKED_BUT_CAN_BE_DAMAGED)
		return false;
	if(ped->IsPlayer() && m_nDoorLock == CARLOCK_LOCKOUT_PLAYER_ONLY)
		return false;
	return true;
}

bool
CVehicle::CanDoorsBeDamaged(void)
{
	return m_nDoorLock == CARLOCK_NOT_USED ||
		m_nDoorLock == CARLOCK_UNLOCKED ||
		m_nDoorLock == CARLOCK_LOCKED_BUT_CAN_BE_DAMAGED;
}

bool
CVehicle::CanPedEnterCar(void)
{
	// can't enter when car is on side
	if(IsBike() || GetUp().z > 0.1f ||  GetUp().z < -0.1f){
		// also when car is moving too fast
		if(m_vecMoveSpeed.MagnitudeSqr() > sq(0.2f))
			return false;
		if(m_vecTurnSpeed.MagnitudeSqr() > sq(0.2f))
			return false;
		return true;
	}
	return false;
}

bool
CVehicle::CanPedExitCar(bool jumpExit)
{
	CVector up = GetUp();
	if(up.z > 0.1f || up.z < -0.1f){
		if (IsBoat())
			return true;
		// can't exit when car is moving too fast
		if(m_vecMoveSpeed.MagnitudeSqr() > 0.005f && !jumpExit)
			return false;
		// if car is slow enough, check turn speed
		if(Abs(m_vecTurnSpeed.x) > 0.01f ||
		   Abs(m_vecTurnSpeed.y) > 0.01f ||
		   Abs(m_vecTurnSpeed.z) > 0.01f)
			return false;
		return true;
	}else{
		// What is this? just > replaced by >= ??

		// can't exit when car is moving too fast
		if(m_vecMoveSpeed.MagnitudeSqr() >= 0.005f)
			return false;
		// if car is slow enough, check turn speed
		if(Abs(m_vecTurnSpeed.x) >= 0.01f ||
		   Abs(m_vecTurnSpeed.y) >= 0.01f ||
		   Abs(m_vecTurnSpeed.z) >= 0.01f)
			return false;
		return true;
	}
}

bool
CVehicle::HasInstantEntry(void) const
{
	if(m_vehType == VEHICLE_TYPE_BOAT || m_vehType == VEHICLE_TYPE_BIKE)
		return false;
	const CAircraftSpec *spec = GetAircraftSpec(this);
	return (spec && spec->bInstantEntry) || CGroundVehicleMgr::HasInstantEntry(this);
}

bool
CVehicle::CanPlayerEjectFromAircraft(void) const
{
	if(GetStatus() != STATUS_PLAYER || !pDriver || !pDriver->IsPlayer())
		return false;

	const CAircraftSpec *spec = GetAircraftSpec(this);
	return spec && spec->bInstantEntry && IsAirborneAceCombatVehicle(this);
}

bool
CVehicle::CanPedJumpOutCar(void)
{
	if(CanPlayerEjectFromAircraft())
		return true;
	if(GetUp().z < 0.3f)
		return false;
	float speed = m_vecMoveSpeed.MagnitudeSqr();
	return speed < 0.1f || speed > 0.5f ? false : true;
}

bool
CVehicle::CanPedJumpOffBike(void)
{
	if(pPassengers[0])
		return false;
	return m_vecMoveSpeed.MagnitudeSqr() < 0.07f ? false : true;
}

void
CVehicle::ChangeLawEnforcerState(uint8 enable)
{
	if (enable) {
		if (!bIsLawEnforcer) {
			bIsLawEnforcer = true;
			CCarCtrl::NumLawEnforcerCars++;
		}
	} else {
		if (bIsLawEnforcer) {
			bIsLawEnforcer = false;
			CCarCtrl::NumLawEnforcerCars--;
		}
	}
}

CPed*
CVehicle::SetUpDriver(void)
{
	if(pDriver)
		return pDriver;
	if(VehicleCreatedBy != RANDOM_VEHICLE)
		return nil;

	pDriver = CPopulation::AddPedInCar(this, true, true);
	if(!pDriver)
		return nil;
	pDriver->m_pMyVehicle = this;
	pDriver->m_pMyVehicle->RegisterReference((CEntity**)&pDriver->m_pMyVehicle);
	pDriver->bInVehicle = true;
	pDriver->SetPedState(PED_DRIVING);
	if(bIsBus)
		pDriver->bRenderPedInCar = false;
	return pDriver;
}

CPed*
CVehicle::SetupPassenger(int n)
{
	int i;

	if(pPassengers[n])
		return pPassengers[n];

	if((IsTaxi() || IsLimo()) && n == 0)
		pPassengers[0] = nil;
	else{
		CPed *passenger = CPopulation::AddPedInCar(this, false, true);
		if(!passenger)
			return nil;
		pPassengers[n] = passenger;
		passenger->m_pMyVehicle = this;
		passenger->m_pMyVehicle->RegisterReference((CEntity**)&pPassengers[n]->m_pMyVehicle);
		passenger->bInVehicle = true;
		passenger->SetPedState(PED_DRIVING);

		if(passenger->m_nPedType == PEDTYPE_CIVMALE || passenger->m_nPedType == PEDTYPE_CIVFEMALE)
			for(i = 0; i < n; i++)
				if(pPassengers[i] && pPassengers[n] &&
				   (pPassengers[i]->m_nPedType == PEDTYPE_CIVMALE || pPassengers[i]->m_nPedType == PEDTYPE_CIVFEMALE) &&
				   passenger->GetModelIndex() == pPassengers[i]->GetModelIndex()){
					pPassengers[n] = nil;
					CPopulation::RemovePed(passenger);
				}
	}
	if(bIsBus && pPassengers[n])
		pPassengers[n]->bRenderPedInCar = false;
	++m_nNumPassengers;
	return pPassengers[n];
}

void
CVehicle::SetDriver(CPed *driver)
{
	pDriver = driver;
	pDriver->RegisterReference((CEntity**)&pDriver);

	if(bFreebies && driver == FindPlayerPed()){
		bFreebies = false;
		switch(GetModelIndex()){
		case MI_AMBULAN:
			FindPlayerPed()->m_fHealth = Max(FindPlayerPed()->m_fHealth, Min(FindPlayerPed()->m_fHealth + 20.0f, CWorld::Players[0].m_nMaxHealth));
			break;

		case MI_TAXI:
		case MI_CABBIE:
		case MI_ZEBRA:
		case MI_KAUFMAN:
			CWorld::Players[CWorld::PlayerInFocus].m_nMoney += 12;
			break;

		case MI_POLICE:
			CStreaming::RequestModel(MI_SHOTGUN, STREAMFLAGS_DONT_REMOVE);
			bFreebies = true;
			break;

		case MI_ENFORCER:
			driver->m_fArmour = Max(driver->m_fArmour, CWorld::Players[0].m_nMaxArmour);
			break;

		case MI_CADDY:
			if(!(driver->IsPlayer() && ((CPlayerPed*)driver)->DoesPlayerWantNewWeapon(WEAPONTYPE_GOLFCLUB, true)))
				CStreaming::RequestModel(MI_GOLFCLUB, STREAMFLAGS_DONT_REMOVE);
			break;
		}
	}

	if(IsBike())
		ApplyMoveForce(-0.02f*driver->m_fMass * GetUp());
	else
		ApplyTurnForce(0.0f, 0.0f, -0.02f*driver->m_fMass,
			driver->GetPosition().x - GetPosition().x,
			driver->GetPosition().y - GetPosition().y,
			0.0f);
}

bool
CVehicle::AddPassenger(CPed *passenger)
{
	int i;

	if(IsBike())
		ApplyTurnForce(-0.02f*passenger->m_fMass * GetUp(), -0.1f*GetForward());
	else
		ApplyTurnForce(0.0f, 0.0f, -0.2f*passenger->m_fMass,
			passenger->GetPosition().x - GetPosition().x,
			passenger->GetPosition().y - GetPosition().y,
			0.0f);

	for(i = 0; i < m_nNumMaxPassengers; i++)
		if(pPassengers[i] == nil){
			pPassengers[i] = passenger;
			m_nNumPassengers++;
			return true;
		}
	return false;
}

bool
CVehicle::AddPassenger(CPed *passenger, uint8 n)
{
	if(bIsBus)
		return AddPassenger(passenger);

	if(IsBike())
		ApplyTurnForce(-0.02f*passenger->m_fMass * GetUp(), -0.1f*GetForward());
	else
		ApplyTurnForce(0.0f, 0.0f, -0.2f*passenger->m_fMass,
			passenger->GetPosition().x - GetPosition().x,
			passenger->GetPosition().y - GetPosition().y,
			0.0f);

	if(n < m_nNumMaxPassengers && pPassengers[n] == nil){
		pPassengers[n] = passenger;
		m_nNumPassengers++;
		return true;
	}
	return false;
}

void
CVehicle::RemoveDriver(void)
{
#ifdef FIX_BUGS
	if (GetStatus() != STATUS_WRECKED)
#endif
		SetStatus(STATUS_ABANDONED);
	if(pDriver == FindPlayerPed()){
		if(GetModelIndex() == MI_POLICE && CStreaming::HasModelLoaded(MI_SHOTGUN)){
			if(bFreebies){
				if(((CPlayerPed*)pDriver)->DoesPlayerWantNewWeapon(WEAPONTYPE_SHOTGUN, true))
					pDriver->GiveWeapon(WEAPONTYPE_SHOTGUN, 5, true);
				else
					pDriver->GrantAmmo(WEAPONTYPE_SHOTGUN, 5);
				bFreebies = false;
			}
			CStreaming::SetModelIsDeletable(MI_SHOTGUN);
		}else if(GetModelIndex() == MI_CADDY && CStreaming::HasModelLoaded(MI_GOLFCLUB)){
			if(((CPlayerPed*)pDriver)->DoesPlayerWantNewWeapon(WEAPONTYPE_GOLFCLUB, true))
				pDriver->GiveWeapon(WEAPONTYPE_GOLFCLUB, 1, true);
			CStreaming::SetModelIsDeletable(MI_GOLFCLUB);
		}
	}
	pDriver = nil;
}

void
CVehicle::RemovePassenger(CPed *p)
{
	if (IsTrain()){
		for (int i = 0; i < ARRAY_SIZE(pPassengers); i++){
			if (pPassengers[i] == p) {
				pPassengers[i] = nil;
				m_nNumPassengers--;
				return;
			}
		}
		return;
	}
	for (int i = 0; i < m_nNumMaxPassengers; i++){
		if (pPassengers[i] == p){
			pPassengers[i] = nil;
			m_nNumPassengers--;
			return;
		}
	}
}

bool
CVehicle::IsDriver(CPed *ped)
{
	return ped && ped == pDriver;
}

bool
CVehicle::IsDriver(int32 model)
{
	return pDriver && pDriver->GetModelIndex() == model;
}

bool
CVehicle::IsPassenger(CPed *ped)
{
	int i;
	if(ped == nil)
		return false;
	for(i = 0; i < 8; i++)
		if(pPassengers[i] == ped)
			return true;
	return false;
}

bool
CVehicle::IsPassenger(int32 model)
{
	int i;
	for(i = 0; i < 8; i++)
		if(pPassengers[i] && pPassengers[i]->GetModelIndex() == model)
			return true;
	return false;
}

void
CVehicle::UpdatePassengerList(void)
{
	int i;
	bool hasPassenger = false;
	if(m_nNumPassengers)
		for(i = 0; i < 8; i++)
			if(pPassengers[i]){
				hasPassenger = true;
				break;
			}
	if(!hasPassenger)
		m_nNumPassengers = 0;
}

void
CVehicle::ProcessCarAlarm(void)
{
	uint32 step;

	if(m_nAlarmState == 0 || m_nAlarmState == -1)
		return;

	step = CTimer::GetTimeStepInMilliseconds();
	if((uint16)m_nAlarmState < step){
		m_nAlarmState = 0;
		m_nCarHornTimer = 0;
	}else
		m_nAlarmState -= step;
}

bool
CVehicle::IsSphereTouchingVehicle(float sx, float sy, float sz, float radius)
{
	float x, y, z;
	// sphere relative to vehicle
	CVector sph = CVector(sx, sy, sz) - GetPosition();
	CColModel *colmodel = GetColModel();

	x = DotProduct(sph, GetRight());
	if(colmodel->boundingBox.min.x - radius > x ||
	   colmodel->boundingBox.max.x + radius < x)
		return false;
	y = DotProduct(sph, GetForward());
	if(colmodel->boundingBox.min.y - radius > y ||
	   colmodel->boundingBox.max.y + radius < y)
		return false;
	z = DotProduct(sph, GetUp());
	if(colmodel->boundingBox.min.z - radius > z ||
	   colmodel->boundingBox.max.z + radius < z)
		return false;

	return true;
}

RpMaterial*
SetCompAlphaCB(RpMaterial *material, void *data)
{
	uint32 alpha = (uint32)(uintptr)data;
	RwRGBA *col = (RwRGBA*)RpMaterialGetColor(material);	// get rid of const
	col->alpha = alpha;
	return material;
}

void
CVehicle::SetComponentAtomicAlpha(RpAtomic *atomic, int32 alpha)
{
	RpGeometry *geo = RpAtomicGetGeometry(atomic);
	RpGeometrySetFlags(geo, RpGeometryGetFlags(geo) | rpGEOMETRYMODULATEMATERIALCOLOR);
	RpGeometryForAllMaterials(geo, SetCompAlphaCB, (void*)(uintptr)(uint32)alpha);
}

void
CVehicle::UpdateClumpAlpha(void)
{
	int clumpAlpha = CVisibilityPlugins::GetClumpAlpha((RpClump*)m_rwObject);
	if(bFadeOut){
		clumpAlpha -= 8;
		if(clumpAlpha < 0)
			clumpAlpha = 0;
	}else if(clumpAlpha < 255){
		clumpAlpha += 16;
		if(clumpAlpha > 255)
			clumpAlpha = 255;
	}
	CVisibilityPlugins::SetClumpAlpha((RpClump*)m_rwObject, clumpAlpha);
}

void
CVehicle::HeliDustGenerate(CEntity *heli, float radius, float ground, int rnd)
{
	int i;
	float angle;
	CColPoint point;
	CEntity *entity;
	uint8 r, g, b;

	if(heli == nil)
		return;

	uint8 surface = SURFACE_TARMAC;
	int frm = CTimer::GetFrameCounter() & 7;
	float testLowZ = ground - 10.0f;
	float dustSize = 0.0f;
	float baseSize = 1.0f;
	float offset = 1.0f;	// when heli is tilted
	float particleZ = -101.0f;
	int n = 0;

	if(heli->GetModelIndex() == MI_RCGOBLIN || heli->GetModelIndex() == MI_RCRAIDER){
		radius = 3.0f;
		dustSize = 0.04f;
		baseSize = 0.07f;
		offset = 0.3f;
	}

	CVector heliPos = heli->GetPosition();

	if(heli->IsVehicle() && ((CVehicle*)heli)->IsCar()){
		heliPos.x -= (heliPos.z - ground)*heli->GetUp().x*offset*0.5f;
		heliPos.y -= (heliPos.z - ground)*heli->GetUp().y*offset*0.5f;
	}

	float steamSize = 0.25f * radius * baseSize;
	float splashSize = 0.3f * radius * baseSize;

	i = 0;
	for(i = 0; i < 32+rnd; i++){
		angle = i * TWOPI/32.0f;
		CVector pos(radius*Cos(angle), radius*Sin(angle), 0.0f);
		CVector dir = CVector(pos.x, pos.y, 1.0f)*0.01f;
		pos += heliPos;

		if(i < 32 && i == 4*frm){
			if(CWorld::ProcessVerticalLine(pos, testLowZ, point, entity, true, false, false, false, true, false, nil)){
				n = rnd;
				particleZ = point.point.z;
				surface = point.surfaceB;
			}else
				n = 0;

			float waterLevel = 0.0f;
			if(CWaterLevel::GetWaterLevel(pos, &waterLevel, false) && waterLevel > particleZ){
				surface = SURFACE_WATER;
				n = rnd;
				particleZ = waterLevel;
			}
		}

		if(n){
			pos.z = particleZ;
			if(surface == SURFACE_WATER){
				float red = (0.3*CTimeCycle::GetDirectionalRed() + CTimeCycle::GetAmbientRed_Obj())*255.0f/4.0f;
				float green = (0.3*CTimeCycle::GetDirectionalGreen() + CTimeCycle::GetAmbientGreen_Obj())*255.0f/4.0f;
				float blue = (0.3*CTimeCycle::GetDirectionalBlue() + CTimeCycle::GetAmbientBlue_Obj())*255.0f/4.0f;
				r = Clamp(red, 0.0f, 255.0f);
				g = Clamp(green, 0.0f, 255.0f);
				b = Clamp(blue, 0.0f, 255.0f);
				RwRGBA col1 = { r, g, b, (RwUInt8)CGeneral::GetRandomNumberInRange(8, 32) };
				RwRGBA col2 = { 255, 255, 255, 32 };

				if(n&1)
					CParticle::AddParticle(PARTICLE_STEAM_NY_SLOWMOTION, pos, dir, nil, steamSize, col2);
				else
					CParticle::AddParticle(PARTICLE_CAR_SPLASH, pos, dir, nil, splashSize, col1,
						CGeneral::GetRandomNumberInRange(0.0f, 10.0f),
						CGeneral::GetRandomNumberInRange(0.0f, 90.0f), 1);
			}else{
				switch(surface){
				default:
				case SURFACE_TARMAC:
					r = 10;
					g = 10;
					b = 10;
					break;
				case SURFACE_GRASS:
					r = 10;
					g = 10;
					b = 3;
					break;
				case SURFACE_GRAVEL:
					r = 10;
					g = 8;
					b = 7;
					break;
				case SURFACE_MUD_DRY:
					r = 10;
					g = 6;
					b = 3;
					break;
				case SURFACE_SAND:
				case SURFACE_SAND_BEACH:
					r = 10;
					g = 10;
					b = 7;
					break;
				}
				RwRGBA col = { r, g, b, 32 };
				if(heliPos.z - pos.z < 20.0f)
					CParticle::AddParticle(PARTICLE_HELI_DUST, pos, dir, nil, dustSize, col);
			}

			n--;
		}
	}
}

#define GLARE_MIN_DIST (13.0f)
#define GLARE_FULL_DIST (30.0f)
#define GLARE_MIN_ANGLE (0.99f)
#define GLARE_FULL_ANGLE (0.995f)

void
CVehicle::DoSunGlare(void)
{
	if(bRenderScorched || GetPosition().z < 0.0f ||
	   GetVehicleAppearance() != VEHICLE_APPEARANCE_CAR || CWeather::SunGlare <= 0.0f)
		return;

	CVector camDir = TheCamera.GetPosition() - GetPosition();
	float dist = camDir.Magnitude();
	camDir *= 2.0f/dist;
	CVector glareVec = camDir + CTimeCycle::GetSunDirection();
	CVector localGlareVec;
	localGlareVec.x = DotProduct(glareVec, GetRight());
	localGlareVec.y = DotProduct(glareVec, GetForward());
	localGlareVec.z = 0.0;
	localGlareVec.Normalise();

	CVector2D fwd2D = GetForward();
	fwd2D.Normalise();
	CVector2D camDir2D = camDir;
	camDir2D.Normalise();
	float fwdness = Abs(DotProduct2D(fwd2D, camDir2D));

	// check angle
	float strength;
	if(fwdness > GLARE_FULL_ANGLE)
		strength = 1.0f;
	else if(fwdness > GLARE_MIN_ANGLE)
		strength = (fwdness - GLARE_MIN_ANGLE)/(GLARE_FULL_ANGLE-GLARE_MIN_ANGLE);
	else
		return;
	// check distance
	if(dist > GLARE_FULL_DIST){
		// no max distance
	}else if(dist > GLARE_MIN_DIST)
		strength *= (dist - GLARE_MIN_DIST)/(GLARE_FULL_DIST - GLARE_MIN_DIST);
	else
		return;

	float intens = 0.8f * strength * CWeather::SunGlare;
	int r = intens * (CTimeCycle::GetSunCoreRed() + 2*255)/3.0f;
	int g = intens * (CTimeCycle::GetSunCoreGreen() + 2*255)/3.0f;
	int b = intens * (CTimeCycle::GetSunCoreBlue() + 2*255)/3.0f;

	CColModel *colmodel = GetColModel();
	CCollision::CalculateTrianglePlanes(colmodel);

	int i;
	for(i = 0; i < colmodel->numTriangles-2; i += 2){
		int a1 = colmodel->triangles[i].a;
		int b1 = colmodel->triangles[i].b;
		int c1 = colmodel->triangles[i].c;
		int a2 = colmodel->triangles[i+1].a;
		int b2 = colmodel->triangles[i+1].b;
		int c2 = colmodel->triangles[i+1].c;
		CVector vert1 = colmodel->vertices[a1].Get();
		CVector vert4;
		// Need an upward surface
		if(vert1.z <= 0.0f)
			continue;

		// trying to find a quad here
		int numTri2Verts = 0;
		if(a2 != a1 && a2 != b1 && a2 != c1){
			// a2 is not in tri1
			numTri2Verts++;
			vert4 = colmodel->vertices[a2].Get();
		}
		if(b2 != a1 && b2 != b1 && b2 != c1){
			// b2 is not in tri1
			numTri2Verts++;
			vert4 = colmodel->vertices[b2].Get();
		}
		if(c2 != a1 && c2 != b1 && c2 != c1){
			// c2 is not in tri1
			numTri2Verts++;
			vert4 = colmodel->vertices[c2].Get();
		}
		// Need exactly one vertex from tri2 for a quad with tri1
		if(numTri2Verts != 1)
			continue;

		CVector mid = (vert1 + colmodel->vertices[b1].Get() + colmodel->vertices[c1].Get() + vert4)/4.0f;
		float dy = mid.y - vert1.y;
		float dx = mid.x - vert1.x;
		float dist = 1.4f * Min(Abs(dx), Abs(dy));
		if(dist > 0.6f){
			CVector pos = GetMatrix() * (dist * localGlareVec + mid) + camDir;
			CCoronas::RegisterCorona((uintptr)this + 27 + i,
				r, g, b, 255,
				pos, 0.9f*CWeather::SunGlare, 90.0f,
				CCoronas::TYPE_STAR, CCoronas::FLARE_NONE,
				CCoronas::REFLECTION_OFF, CCoronas::LOSCHECK_OFF,
				CCoronas::STREAK_OFF, 0.0f);
		}
	}
}

void
CVehicle::KillPedsInVehicle(CEntity *culprit)
{
	const bool byPlayer = culprit != this && IsPlayerAttacker(culprit);
	const auto killOccupant = [&](CPed *ped) {
		if (!ped)
			return;
		if (!CHeli::AccountGunshipWreckPed(this, ped)
#ifdef AIR_VIGILANTE_MISSION
		    && CAirUnitMgr::ClaimVigilantePilotDeath(this, ped)
#endif
		    && !ped->m_bKillRegistered && !ped->DyingOrDead()) {
			ped->m_lastWepDam = WEAPONTYPE_EXPLOSION;
			SetDamageReference(ped->m_lastDamEntity, culprit);
			if (byPlayer && !ped->IsPlayer() && culprit != ped)
				CDarkel::RegisterKillByPlayer(ped, WEAPONTYPE_EXPLOSION);
			else
				CDarkel::RegisterKillNotByPlayer(ped, WEAPONTYPE_EXPLOSION, culprit);
		}
		if (ped->GetPedState() == PED_DRIVING) {
			ped->SetDead();
			if (!ped->IsPlayer())
				ped->FlagToDestroyWhenNextProcessed();
		} else if (!ped->DyingOrDead())
			ped->SetDie();
	};
	killOccupant(pDriver);
	for (int i = 0; i < m_nNumMaxPassengers; ++i)
		killOccupant(pPassengers[i]);
}

void
DestroyVehicleAndDriverAndPassengers(CVehicle* pVehicle)
{
	if (pVehicle->pDriver) {
		CDarkel::RegisterKillByPlayer(pVehicle->pDriver, WEAPONTYPE_UNIDENTIFIED);
		pVehicle->pDriver->FlagToDestroyWhenNextProcessed();
	}
	for (int i = 0; i < pVehicle->m_nNumMaxPassengers; i++) {
		if (pVehicle->pPassengers[i]) {
			CDarkel::RegisterKillByPlayer(pVehicle->pPassengers[i], WEAPONTYPE_UNIDENTIFIED);
			pVehicle->pPassengers[i]->FlagToDestroyWhenNextProcessed();
		}
	}
	CWorld::Remove(pVehicle);
	delete pVehicle;
}

void
CVehicle::Save(uint8*& buf)
{
	WriteSaveBuf(buf, GetRight().x);
	WriteSaveBuf(buf, GetRight().y);
	WriteSaveBuf(buf, GetRight().z);
	WriteSaveBuf(buf, GetForward().x);
	WriteSaveBuf(buf, GetForward().y);
	WriteSaveBuf(buf, GetForward().z);
	WriteSaveBuf(buf, GetUp().x);
	WriteSaveBuf(buf, GetUp().y);
	WriteSaveBuf(buf, GetUp().z);
	WriteSaveBuf(buf, GetPosition().x);
	WriteSaveBuf(buf, GetPosition().y);
	WriteSaveBuf(buf, GetPosition().z);
	SaveEntityFlags(buf);
	AutoPilot.Save(buf);
	WriteSaveBuf(buf, m_currentColour1);
	WriteSaveBuf(buf, m_currentColour2);
	WriteSaveBuf(buf, m_nAlarmState);
	WriteSaveBuf(buf, m_nNumMaxPassengers);
	WriteSaveBuf(buf, field_1D0[0]);
	WriteSaveBuf(buf, field_1D0[1]);
	WriteSaveBuf(buf, field_1D0[2]);
	WriteSaveBuf(buf, field_1D0[3]);
	WriteSaveBuf(buf, m_fSteerAngle);
	WriteSaveBuf(buf, m_fGasPedal);
	WriteSaveBuf(buf, m_fBrakePedal);
	WriteSaveBuf(buf, VehicleCreatedBy);
	uint8 flags = 0;
	if (bIsLawEnforcer) flags |= BIT(0);
	if (bIsLocked) flags |= BIT(3);
	if (bEngineOn) flags |= BIT(4);
	if (bIsHandbrakeOn) flags |= BIT(5);
	if (bLightsOn) flags |= BIT(6);
	if (bFreebies) flags |= BIT(7);
	WriteSaveBuf(buf, flags);
	WriteSaveBuf(buf, m_fHealth);
	WriteSaveBuf(buf, m_nCurrentGear);
	WriteSaveBuf(buf, m_fChangeGearTime);
	WriteSaveBuf(buf, m_nTimeOfDeath);
	WriteSaveBuf(buf, m_nBombTimer);
	WriteSaveBuf(buf, m_nDoorLock);
}

void
CVehicle::Load(uint8*& buf)
{
	CMatrix tmp;
	ReadSaveBuf(&tmp.GetRight().x, buf);
	ReadSaveBuf(&tmp.GetRight().y, buf);
	ReadSaveBuf(&tmp.GetRight().z, buf);
	ReadSaveBuf(&tmp.GetForward().x, buf);
	ReadSaveBuf(&tmp.GetForward().y, buf);
	ReadSaveBuf(&tmp.GetForward().z, buf);
	ReadSaveBuf(&tmp.GetUp().x, buf);
	ReadSaveBuf(&tmp.GetUp().y, buf);
	ReadSaveBuf(&tmp.GetUp().z, buf);
	ReadSaveBuf(&tmp.GetPosition().x, buf);
	ReadSaveBuf(&tmp.GetPosition().y, buf);
	ReadSaveBuf(&tmp.GetPosition().z, buf);
	m_matrix = tmp;
	LoadEntityFlags(buf);
	AutoPilot.Load(buf);
	ReadSaveBuf(&m_currentColour1, buf);
	ReadSaveBuf(&m_currentColour2, buf);
	ReadSaveBuf(&m_nAlarmState, buf);
	ReadSaveBuf(&m_nNumMaxPassengers, buf);
	ReadSaveBuf(&field_1D0[0], buf);
	ReadSaveBuf(&field_1D0[1], buf);
	ReadSaveBuf(&field_1D0[2], buf);
	ReadSaveBuf(&field_1D0[3], buf);
	ReadSaveBuf(&m_fSteerAngle, buf);
	ReadSaveBuf(&m_fGasPedal, buf);
	ReadSaveBuf(&m_fBrakePedal, buf);
	ReadSaveBuf(&VehicleCreatedBy, buf);
	uint8 flags;
	ReadSaveBuf(&flags, buf);
	bIsLawEnforcer = !!(flags & BIT(0));
	bIsLocked = !!(flags & BIT(3));
	bEngineOn = !!(flags & BIT(4));
	bIsHandbrakeOn = !!(flags & BIT(5));
	bLightsOn = !!(flags & BIT(6));
	bFreebies = !!(flags & BIT(7));
	ReadSaveBuf(&m_fHealth, buf);
	ReadSaveBuf(&m_nCurrentGear, buf);
	ReadSaveBuf(&m_fChangeGearTime, buf);
	ReadSaveBuf(&m_nTimeOfDeath, buf);
	ReadSaveBuf(&m_nBombTimer, buf);
	ReadSaveBuf(&m_nDoorLock, buf);
}

eVehicleAppearance
CVehicle::GetVehicleAppearance(void)
{
	uint32 flags = pHandling->Flags & 0xF0000;
	if (flags == 0)
		return VEHICLE_APPEARANCE_CAR;
	if (flags == HANDLING_IS_BIKE)
		return VEHICLE_APPEARANCE_BIKE;
	if (flags == HANDLING_IS_HELI)
		return VEHICLE_APPEARANCE_HELI;
	if (flags == HANDLING_IS_PLANE)
		return VEHICLE_APPEARANCE_PLANE;
	if (flags == HANDLING_IS_BOAT)
		return VEHICLE_APPEARANCE_BOAT;
	return VEHICLE_APPEARANCE_NONE;
}

bool
IsVehiclePointerValid(CVehicle* pVehicle)
{
	if (!pVehicle)
		return false;
	int index = CPools::GetVehiclePool()->GetJustIndex_NoFreeAssert(pVehicle);
#ifdef FIX_BUGS
	if (index < 0 || index >= NUMVEHICLES)
#else
	if (index < 0 || index > NUMVEHICLES)
#endif
		return false;
	return pVehicle->m_vehType == VEHICLE_TYPE_PLANE || pVehicle->m_entryInfoList.first;
}

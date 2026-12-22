#include "common.h"
#include "VehicleConfig.h"

#ifdef AIR_UNIT_MANAGER

#include <cmath>
#include "AirUnitMgr.h"
#include "Automobile.h"
#include "Boat.h"
#include "Camera.h"
#include "CarCtrl.h"
#include "CopPed.h"
#include "CutsceneMgr.h"
#include "Directory.h"
#include "DMAudio.h"
#include "FileMgr.h"
#include "Font.h"
#include "General.h"
#include "main.h"
#include "Messages.h"
#include "ModelInfo.h"
#include "ModelIndices.h"
#include "NodeName.h"
#include "Ped.h"
#include "Particle.h"
#include "PedType.h"
#include "Plane.h"
#include "Pools.h"
#include "Population.h"
#include "Replay.h"
#include "SpecialFX.h"
#include "Streaming.h"
#include "Timer.h"
#include "Vehicle.h"
#include "Wanted.h"
#include "WaterLevel.h"
#include "WeaponInfo.h"
#include "World.h"
#ifdef AIR_VIGILANTE_MISSION
#include "AirVigilanteMgr.h"
#include "AirVigRadio.h"

#include <sstream>
#endif
#ifdef JET_ENGINE_SFX
#include "sampman.h"
#endif

#define ACE_FORT_BAXTER_X            (-1680.0f)
#define ACE_FORT_BAXTER_Y            (-220.0f)
#define ACE_BAXTER_MIN_SCRAMBLE_DIST 1350.0f
#define ACE_BAXTER_MAX_SCRAMBLE_DIST 3000.0f
#define ACE_OFFSHORE_SPAWN_MIN_DIST  1950.0f
#define ACE_OFFSHORE_SPAWN_MAX_DIST  2250.0f
#define ACE_F18_SINGLE_RESPAWN_MS    45000
#define ACE_F18_WAVE_CLEAR_MIN_MS    35000
#define ACE_F18_AIRBORNE_ARM_MS      3000
#define ACE_F18_TOUCHDOWN_GRACE_MS   8000

static bool          s_bWantedDogfightEnabled = true;
static bool          s_bAmbientPatrolEnabled  = true;
static bool          s_bRouteTrafficEnabled   = false;
static uint32        s_nAirborneQualifiedMs   = 0;
static uint32        s_nLastFixedWingActiveMs = 0;
static bool          s_bScrambleEngaged       = false;
static bool          s_bWaveCooldownSynced    = false;
static uint32        s_nLastGlobalEnemyMslMs  = 0;
static CVector       s_vecSharedPairAnchor(0.0f, 0.0f, 340.0f);
static CVector       s_vecSharedPairFwd(0.0f, 1.0f, 0.0f);
static uint32        s_nSharedPairAnchorMs = 0;

enum eGuardCommsPool
{
	GUARD_POOL_NONE = -1,
	GUARD_POOL_SCRAMBLE = 0,
	GUARD_POOL_REINFORCE = 1,
	GUARD_POOL_ENGAGE = 2
};

struct CGuardCommsClip
{
	eGuardCommsPool pool;
	const char     *wavPath;
	const char     *subtitleAscii;
	uint32          subtitleMs;
};

static const CGuardCommsClip s_aGuardCommsClips[] = {
	// Wave 1 emergency scramble
	{ GUARD_POOL_SCRAMBLE,  "audio/comms_scramble_1.wav",
	  "~y~[GUARD 121.5]~w~ Guard 121.5, all decks alert five! Unidentified aircraft in restricted airspace. Trident flight, scramble!", 8000 },
	{ GUARD_POOL_SCRAMBLE,  "audio/comms_scramble_2.wav",
	  "~y~[GUARD 121.5]~w~ Attention rogue aircraft on Guard! Alter heading and land immediately, or you will be shot down!", 6800 },
	{ GUARD_POOL_SCRAMBLE,  "audio/comms_scramble_3.wav",
	  "~y~[GUARD 121.5]~w~ Trident Lead airborne, U.S. Navy! Unknown aircraft, turn back now! We are authorized to engage!", 8200 },
	{ GUARD_POOL_SCRAMBLE,  "audio/comms_scramble_4.wav",
	  "~y~[GUARD 121.5]~w~ This is Navy Air Patrol on Guard! Comply with landing vectors immediately, intruder! Final warning!", 8100 },
	// Wave 2+ reinforcements
	{ GUARD_POOL_REINFORCE, "audio/comms_reinforce_1.wav",
	  "~y~[GUARD 121.5]~w~ Trident flight is down! Launching standby Navy Hornets! Neutralize that bandit!", 5200 },
	{ GUARD_POOL_REINFORCE, "audio/comms_reinforce_2.wav",
	  "~y~[GUARD 121.5]~w~ Reserve Hornets away from the deck! All units, weapons free on the fugitive aircraft!", 6100 },
	{ GUARD_POOL_REINFORCE, "audio/comms_reinforce_3.wav",
	  "~y~[GUARD 121.5]~w~ Second wave airborne! Intercept vectors updated on Guard! Do not let him escape!", 7000 },
	{ GUARD_POOL_REINFORCE, "audio/comms_reinforce_4.wav",
	  "~y~[GUARD 121.5]~w~ Backup Hornets entering the sector! Taking over the intercept! Stand clear!", 6200 },
	// Close-range / visual engagement
	{ GUARD_POOL_ENGAGE,    "audio/comms_engage_1.wav",
	  "~y~[GUARD 121.5]~w~ Tally bandit! Hornets closing to missile range! Nowhere left to run!", 5900 },
	{ GUARD_POOL_ENGAGE,    "audio/comms_engage_2.wav",
	  "~y~[GUARD 121.5]~w~ Visual on the target aircraft! Flanking wide, boxing him in!", 4900 },
	{ GUARD_POOL_ENGAGE,    "audio/comms_engage_3.wav",
	  "~y~[GUARD 121.5]~w~ Guard frequency! You ignored all warnings! Locking weapons, opening fire!", 6800 },
	{ GUARD_POOL_ENGAGE,    "audio/comms_engage_4.wav",
	  "~y~[GUARD 121.5]~w~ Target is taking evasive action! Staying on his six! Weapons free!", 5800 },
	{ GUARD_POOL_ENGAGE,    "audio/comms_engage_5.wav",
	  "~y~[GUARD 121.5]~w~ Radar lock established! Navy Hornets moving in for the kill!", 4800 },
};

static const int32 s_nNumGuardCommsClips = (int32)(sizeof(s_aGuardCommsClips) / sizeof(s_aGuardCommsClips[0]));
static wchar s_aGuardSubtitleWide[sizeof(s_aGuardCommsClips) / sizeof(s_aGuardCommsClips[0])][256];
static bool  s_bGuardSubtitlesReady = false;

static int32           s_aGuardLastIdx[3] = { -1, -1, -1 };
static int32           s_nLastPlayedSubtitleIdx = -1;
static int32           s_nWantedWaveNumber = 0;
static bool            s_bAwaitingReinforceWave = false;
static eGuardCommsPool s_ePendingGuardPool = GUARD_POOL_NONE;
static uint32          s_nPendingGuardExpireMs = 0;
static uint32          s_nLastScramblePlayMs = 0;
static uint32          s_nLastEngagePlayMs = 0;
static uint32          s_nLastAnyCommsPlayMs = 0;

static void
EnsureGuardSubtitlesInitialised(void)
{
	if(s_bGuardSubtitlesReady)
		return;
	for(int32 i = 0; i < s_nNumGuardCommsClips; i++)
		AsciiToUnicode(s_aGuardCommsClips[i].subtitleAscii, s_aGuardSubtitleWide[i]);
	s_bGuardSubtitlesReady = true;
}

static void
ResetGuardCommsState(bool bClearAudio)
{
	if(bClearAudio){
#ifdef AIR_VIGILANTE_MISSION
		AirVigRadio::Stop(AirVigRadio::Owner::Guard);
#elif defined(JET_ENGINE_SFX)
		SampleManager.StopGuardCommsAudio();
#endif
		if(s_nLastPlayedSubtitleIdx >= 0 && s_nLastPlayedSubtitleIdx < s_nNumGuardCommsClips)
			CMessages::ClearThisPrint(s_aGuardSubtitleWide[s_nLastPlayedSubtitleIdx]);
		s_nLastPlayedSubtitleIdx = -1;
	}
	s_aGuardLastIdx[0] = -1;
	s_aGuardLastIdx[1] = -1;
	s_aGuardLastIdx[2] = -1;
	s_nWantedWaveNumber = 0;
	s_bAwaitingReinforceWave = false;
	s_ePendingGuardPool = GUARD_POOL_NONE;
	s_nPendingGuardExpireMs = 0;
	s_nLastScramblePlayMs = 0;
	s_nLastEngagePlayMs = 0;
	s_nLastAnyCommsPlayMs = 0;
}

static void
QueueGuardComms(eGuardCommsPool pool, uint32 nowMs, uint32 maxWaitMs)
{
	if(pool == GUARD_POOL_NONE)
		return;
	// Higher-priority Scramble / Reinforce may replace lower-priority pending Engage
	if(s_ePendingGuardPool != GUARD_POOL_NONE && pool == GUARD_POOL_ENGAGE)
		return;
	s_ePendingGuardPool = pool;
	s_nPendingGuardExpireMs = nowMs + maxWaitMs;
}

static int32
PickRandomGuardClipIndex(eGuardCommsPool pool)
{
	int32 matches[8];
	int32 nMatches = 0;
	for(int32 i = 0; i < s_nNumGuardCommsClips && nMatches < 8; i++){
		if(s_aGuardCommsClips[i].pool == pool)
			matches[nMatches++] = i;
	}
	if(nMatches <= 0)
		return -1;
	int32 lastIdx = s_aGuardLastIdx[(int32)pool];
	int32 rawIdx = CGeneral::GetRandomNumberInRange(0, nMatches);
	int32 slot = Clamp(rawIdx, 0, nMatches - 1);
	int32 pick = matches[slot];
	if(nMatches > 1 && pick == lastIdx){
		for(int32 retry = 0; retry < 4 && pick == lastIdx; retry++){
			rawIdx = CGeneral::GetRandomNumberInRange(0, nMatches);
			slot = Clamp(rawIdx, 0, nMatches - 1);
			pick = matches[slot];
		}
		if(pick == lastIdx){
			for(int32 k = 0; k < nMatches; k++){
				if(matches[k] != lastIdx){
					pick = matches[k];
					break;
				}
			}
		}
	}
	return pick;
}

static void
ServiceGuardCommsQueue(uint32 nowMs, bool bInFixedWing)
{
	if(!bInFixedWing){
		s_ePendingGuardPool = GUARD_POOL_NONE;
#ifdef AIR_VIGILANTE_MISSION
		AirVigRadio::Stop(AirVigRadio::Owner::Guard);
#elif defined(JET_ENGINE_SFX)
		SampleManager.StopGuardCommsAudio();
#endif
		return;
	}
	if(s_ePendingGuardPool == GUARD_POOL_NONE)
		return;
	if(nowMs >= s_nPendingGuardExpireMs){
		s_ePendingGuardPool = GUARD_POOL_NONE;
		return;
	}
#ifdef AIR_VIGILANTE_MISSION
	if(!AirVigRadio::Ready())
		return;
#elif defined(JET_ENGINE_SFX)
	if(SampleManager.IsGuardCommsPlaying() || SampleManager.IsGuardCommsRwrBusy())
		return;
#endif
	EnsureGuardSubtitlesInitialised();
	int32 clipIdx = PickRandomGuardClipIndex(s_ePendingGuardPool);
	if(clipIdx < 0){
		s_ePendingGuardPool = GUARD_POOL_NONE;
		return;
	}
	const CGuardCommsClip &clip = s_aGuardCommsClips[clipIdx];
#ifdef AIR_VIGILANTE_MISSION
	if(!AirVigRadio::TryPlay(AirVigRadio::Owner::Guard, clip.wavPath, clip.subtitleMs))
		return;
#elif defined(JET_ENGINE_SFX)
	SampleManager.PlayGuardCommsAudio(clip.wavPath, false);
#endif
	CMessages::AddMessageJumpQ(s_aGuardSubtitleWide[clipIdx], clip.subtitleMs, 0);
	s_aGuardLastIdx[(int32)s_ePendingGuardPool] = clipIdx;
	s_nLastPlayedSubtitleIdx = clipIdx;
	s_nLastAnyCommsPlayMs = nowMs;
	if(s_ePendingGuardPool == GUARD_POOL_SCRAMBLE)
		s_nLastScramblePlayMs = nowMs;
	else if(s_ePendingGuardPool == GUARD_POOL_ENGAGE)
		s_nLastEngagePlayMs = nowMs;
	s_ePendingGuardPool = GUARD_POOL_NONE;
}

struct CFighterDifficultyTuning
{
	float  attackTurnDegS;
	float  interceptMps;
	float  attackMinMps;
	float  attackMaxMps;
	float  leadFactor;
	float  evadeTurnDegS;
	uint32 evadeMinMs;
	uint32 evadeMaxMs;
	uint32 flareCooldownMs;
	int32  flarePairs;
	float  lockTimeSec;
	float  lockConeDeg;
	float  fireMinDist;
	float  fireMaxDist;
	uint32 missileCooldownMs;
	uint32 globalStaggerMs;
	float  missileSpeed;
	float  missileTurnDegS;
	float  missileFovDeg;
	float  accelMps2;
	float  decelMps2;
	float  turnDragFrac;
	float  climbDragMps;
	float  attackRangeAnchor;
	float  attackMatchSlope;
	float  closeBreakDist;
	uint32 extendMinMs;
	uint32 extendPostFireMs;
	uint32 extendMaxMs;
	float  extendExitDist;
	float  wingStandoffDist;
	float  wingAltOffset;
};

static const CFighterDifficultyTuning &
GetFighterDifficultyTuning(eFighterAiDifficulty diff)
{
	static const CFighterDifficultyTuning s_table[3] = {
		// AI_DIFF_NORMAL (6-star default: fair engagement, no flares, ~3.2G evade below missile break-lock)
		{ 30.0f,  96.0f, 74.0f,  88.0f, 0.55f, 24.0f, 2200, 3000,     0, 0, 2.60f, 16.0f, 240.0f, 1250.0f, 14000, 8000, 4.6f, 34.0f, 38.0f, 14.0f, 22.0f, 0.30f, 14.0f, 780.0f, 0.045f, 260.0f, 6000, 6500, 9500, 1450.0f, 380.0f, 140.0f },
		// AI_DIFF_HARD (demands maneuvering, ~4.8G evade + single-pair flare defense)
		{ 42.0f, 108.0f, 82.0f, 100.0f, 0.85f, 32.0f, 2600, 3800, 30000, 1, 1.85f, 22.0f, 165.0f, 1550.0f,  9500, 4500, 5.5f, 52.0f, 52.0f, 18.0f, 25.0f, 0.26f, 12.0f, 700.0f, 0.055f, 220.0f, 5200, 5800, 8500, 1350.0f, 320.0f, 110.0f },
		// AI_DIFF_ACE (relentless pursuit, ~7.2G evade + double-pair flare + throttle cut)
		{ 52.0f, 118.0f, 90.0f, 110.0f, 1.00f, 44.0f, 1800, 2800, 30000, 2, 1.20f, 28.0f, 130.0f, 1650.0f,  6000, 2200, 6.2f, 65.0f, 62.0f, 23.0f, 28.0f, 0.22f,  9.5f, 620.0f, 0.065f, 185.0f, 4200, 4800, 7200, 1200.0f, 260.0f,  90.0f },
	};
	int32 idx = Clamp((int32)diff, (int32)AI_DIFF_NORMAL, (int32)AI_DIFF_ACE);
	return s_table[idx];
}

static inline bool
IsFighterJetRole(eAirUnitRole role)
{
#ifdef AIR_VIGILANTE_MISSION
	if(role == AIRUNIT_ROLE_EVENT_ESCORT || role == AIRUNIT_ROLE_EVENT_INTERCEPT)
		return true;
#endif
	return role == AIRUNIT_ROLE_WANTED_FIGHTER || role == AIRUNIT_ROLE_EVENT_FIGHTER;
}

static RwObject *
GetFirstAtomicObjectCB(RwObject *object, void *data)
{
	RpAtomic **ppAtomic = (RpAtomic**)data;
	if(RwObjectGetType(object) == rpATOMIC){
		*ppAtomic = (RpAtomic*)object;
		return nil;
	}
	return object;
}

CAirUnitSlot CAirUnitMgr::s_aSlots[MAX_AIR_UNITS];
bool CAirUnitMgr::s_bInitialised = false;

static CPlaneNode *s_pLoopPathNodes = nil;
static int32 s_nLoopPathNodes = 0;
static float s_fLoopPathTotalLen = 0.0f;

struct CAirCorridorSpec
{
	const char *szPath;
	bool        bLoop;
};

struct CAirCorridorData
{
#ifdef AIR_VIGILANTE_MISSION
	AirVig::Route vigilanteRoute;
#endif
	CPlaneNode *pNodes;
	int32       nNodes;
	float       fTotalLen;
	bool        bLoop;
	bool        bLoadAttempted;
};

static const CAirCorridorSpec s_aCorridorSpecs[NUM_AIR_CORRIDORS] = {
	{ "data\\paths\\route_se_airport.dat",          false }, // AIR_CORRIDOR_R1_SE_AIRPORT
	{ "data\\paths\\route_n_to_s_eastbay.dat",      false }, // AIR_CORRIDOR_R2_N_TO_S_EASTBAY
	{ "data\\paths\\route_sw_port_low.dat",         false }, // AIR_CORRIDOR_R3_SW_PORT_LOW
	{ "data\\paths\\route_w_baxter_coast.dat",      false }, // AIR_CORRIDOR_R4_W_BAXTER_COAST
	{ "data\\paths\\route_e_offshore_bvr.dat",      false }, // AIR_CORRIDOR_R5_E_OFFSHORE_BVR
	{ "data\\paths\\route_nw_se_high.dat",          false }, // AIR_CORRIDOR_R6_NW_SE_HIGH
	{ "data\\paths\\route_central_bay_low.dat",     false }, // AIR_CORRIDOR_R7_CENTRAL_BAY_LOW
	{ "data\\paths\\route_east_beach_low.dat",      false }, // AIR_CORRIDOR_R8_EAST_BEACH_LOW
	{ "data\\paths\\route_orbit_airport_west.dat",  true  }, // AIR_CORRIDOR_R9_ORBIT_AIRPORT_WEST
	{ "data\\paths\\route_orbit_eastbay_cap.dat",   true  }, // AIR_CORRIDOR_R10_ORBIT_EASTBAY_CAP
};

static CAirCorridorData s_aCorridors[NUM_AIR_CORRIDORS];

static bool IsCorridorRole(eAirUnitRole role)
{
#ifdef AIR_VIGILANTE_MISSION
	return role == AIRUNIT_ROLE_ROUTE_PATROL || role == AIRUNIT_ROLE_EVENT_CORRIDOR;
#else
	return role == AIRUNIT_ROLE_ROUTE_PATROL;
#endif
}

#ifdef AIR_VIGILANTE_MISSION
static bool IsVigilanteRole(eAirUnitRole role)
{
	return role == AIRUNIT_ROLE_EVENT_CORRIDOR || role == AIRUNIT_ROLE_EVENT_ESCORT ||
		role == AIRUNIT_ROLE_EVENT_INTERCEPT;
}

static AirVig::Point ToAirVigPoint(const CVector &point)
{
	return {point.x, point.y, point.z};
}

static CVector ToVector(AirVig::Point point)
{
	return CVector(point.x, point.y, point.z);
}

#endif

static bool IsLethallyHitPilot(CPed *pilot)
{
	return pilot && (pilot->DyingOrDead() || pilot->m_objective == OBJECTIVE_LEAVE_CAR_AND_DIE);
}

static void
SetProfileHudTag(CAirUnitProfile &profile, const char *szTag)
{
	memset(profile.m_szHudTag, 0, sizeof(profile.m_szHudTag));
	const char *src = (szTag && szTag[0] != '\0') ? szTag : "AIR";
	strncpy(profile.m_szHudTag, src, sizeof(profile.m_szHudTag) - 1);
}

static void
ConfigureDefaultSlots(CAirUnitSlot *aSlots)
{
	for(int32 i = 0; i < MAX_AIR_UNITS; i++){
		aSlots[i].m_bConfigured = false;
		aSlots[i].m_profile.m_eRole = AIRUNIT_ROLE_NONE;
		aSlots[i].m_profile.m_eAiDifficulty = AI_DIFF_NORMAL;
		aSlots[i].m_profile.m_nVehModelId = -1;
		aSlots[i].m_profile.m_nPilotModelId = -1;
		aSlots[i].m_profile.m_nPilotPedType = PEDTYPE_CIVMALE;
		aSlots[i].m_profile.m_fMaxHealth = 1000.0f;
		aSlots[i].m_profile.m_fExplosionDamageScale = 1.0f;
		aSlots[i].m_profile.m_fCruiseSpeedKmh = 170.0f;
		aSlots[i].m_profile.m_fAltOffset = 40.0f;
		aSlots[i].m_profile.m_nRespawnMs = 120000;
		aSlots[i].m_profile.m_bNoRespawn = false;
		aSlots[i].m_profile.m_nCorridorId = AIR_CORRIDOR_NONE;
		aSlots[i].m_profile.m_bCorridorReverse = false;
		aSlots[i].m_profile.m_bDespawnOnRouteEnd = true;
		aSlots[i].m_profile.m_fEntryPathDist = 0.0f;
		SetProfileHudTag(aSlots[i].m_profile, "TGT");
	}

	// Slot 0: Permanent ambient two-island patrol MI_SKIMMER
	aSlots[0].m_bConfigured = true;
	aSlots[0].m_profile.m_eRole = AIRUNIT_ROLE_AMBIENT_PATROL;
	aSlots[0].m_profile.m_nVehModelId = MI_SKIMMER;
	aSlots[0].m_profile.m_nPilotModelId = MI_MALE01;
	aSlots[0].m_profile.m_nPilotPedType = PEDTYPE_CIVMALE;
	aSlots[0].m_profile.m_fMaxHealth = AIR_UNIT_SKIMMER_HEALTH;
	aSlots[0].m_profile.m_fExplosionDamageScale = AIR_UNIT_SKIMMER_EXP_SCALE;
	aSlots[0].m_profile.m_fCruiseSpeedKmh = AIR_UNIT_SKIMMER_SPEED_KMH;
	aSlots[0].m_profile.m_fAltOffset = AIR_UNIT_SKIMMER_ALT_OFFSET;
	aSlots[0].m_profile.m_nRespawnMs = AIR_UNIT_SKIMMER_RESPAWN_MS;
	aSlots[0].m_profile.m_bNoRespawn = false;
	SetProfileHudTag(aSlots[0].m_profile, "SKM");
	aSlots[0].m_nWingIndex = 0;

	// Slots 1..2: 6-Star dual F/A-18 interceptor pair (woken by UpdateWantedF18Director)
	for(int32 s = 1; s <= 2; s++){
		aSlots[s].m_bConfigured = true;
		aSlots[s].m_profile.m_eRole = AIRUNIT_ROLE_WANTED_FIGHTER;
		aSlots[s].m_profile.m_eAiDifficulty = AI_DIFF_NORMAL;
		aSlots[s].m_profile.m_nVehModelId = MI_F18;
		aSlots[s].m_profile.m_nPilotModelId = MI_SPECIAL21;
		aSlots[s].m_profile.m_nPilotPedType = PEDTYPE_CIVMALE;
		aSlots[s].m_profile.m_fMaxHealth = 1400.0f;
		aSlots[s].m_profile.m_fExplosionDamageScale = 0.60f;
		aSlots[s].m_profile.m_fCruiseSpeedKmh = 345.0f;
		aSlots[s].m_profile.m_fAltOffset = 320.0f;
		aSlots[s].m_profile.m_nRespawnMs = ACE_F18_SINGLE_RESPAWN_MS;
		aSlots[s].m_profile.m_bNoRespawn = false;
		SetProfileHudTag(aSlots[s].m_profile, "F18");
		aSlots[s].m_nWingIndex = s - 1;
	}

	// Slots 3..5: Optional ambient corridor patrols on R1/R7/R9 (dormant unless SetRouteTrafficEnabled(true))
	struct CAmbientCorridorPreset {
		int32 corridorId;
		int32 vehModelId;
		float cruiseKmh;
		float altOffset;
		float entryDist;
		const char *hudTag;
	};
	static const CAmbientCorridorPreset kPresets[3] = {
		{ AIR_CORRIDOR_R1_SE_AIRPORT,         MI_SHAMAL,  280.0f,  0.0f,  0.0f, "SHM" },
		{ AIR_CORRIDOR_R7_CENTRAL_BAY_LOW,    MI_DODO,    175.0f,  0.0f,  0.0f, "DOD" },
		{ AIR_CORRIDOR_R9_ORBIT_AIRPORT_WEST, MI_SKIMMER, 165.0f,  0.0f, -1.0f, "SKM" },
	};
	for(int32 p = 0; p < 3; p++){
		CAirUnitSlot &cSlot = aSlots[3 + p];
		cSlot.m_bConfigured = true;
		cSlot.m_profile.m_eRole = AIRUNIT_ROLE_ROUTE_PATROL;
		cSlot.m_profile.m_nVehModelId = kPresets[p].vehModelId;
		cSlot.m_profile.m_nPilotModelId = MI_MALE01;
		cSlot.m_profile.m_nPilotPedType = PEDTYPE_CIVMALE;
		cSlot.m_profile.m_fMaxHealth = 1000.0f;
		cSlot.m_profile.m_fExplosionDamageScale = 0.78f;
		cSlot.m_profile.m_fCruiseSpeedKmh = kPresets[p].cruiseKmh;
		cSlot.m_profile.m_fAltOffset = kPresets[p].altOffset;
		cSlot.m_profile.m_nRespawnMs = 45000;
		cSlot.m_profile.m_bNoRespawn = false;
		cSlot.m_profile.m_nCorridorId = kPresets[p].corridorId;
		cSlot.m_profile.m_bCorridorReverse = false;
		cSlot.m_profile.m_bDespawnOnRouteEnd = true;
		cSlot.m_profile.m_fEntryPathDist = kPresets[p].entryDist;
		SetProfileHudTag(cSlot.m_profile, kPresets[p].hudTag);
		cSlot.m_nWingIndex = 0;
	}
}

template<typename T>
static inline void
SetAirUnitEntityRef(T *&slotPtr, T *newPtr)
{
	if(slotPtr == newPtr)
		return;
	if(slotPtr)
		slotPtr->CleanUpOldReference((CEntity**)&slotPtr);
	slotPtr = newPtr;
	if(slotPtr)
		slotPtr->RegisterReference((CEntity**)&slotPtr);
}

void
CAirUnitMgr::ResetSlotRuntime(CAirUnitSlot &slot)
{
	int32 slotIdx = (int32)(&slot - s_aSlots);
	bool bIsAmbientCorridor = (slotIdx >= 0 && slotIdx < AIR_EVENT_SLOT_BEGIN && slot.m_profile.m_eRole == AIRUNIT_ROLE_ROUTE_PATROL);
	if(IsFighterJetRole(slot.m_profile.m_eRole))
		slot.m_eState = AIRSLOT_EMPTY;
	else if(slot.m_profile.m_eRole == AIRUNIT_ROLE_AMBIENT_PATROL && !s_bAmbientPatrolEnabled)
		slot.m_eState = AIRSLOT_EMPTY;
	else if(bIsAmbientCorridor && !s_bRouteTrafficEnabled)
		slot.m_eState = AIRSLOT_EMPTY;
	else
		slot.m_eState = slot.m_bConfigured ? AIRSLOT_REQUESTING : AIRSLOT_EMPTY;
	SetAirUnitEntityRef(slot.m_pVehicle, (CVehicle*)nil);
	SetAirUnitEntityRef(slot.m_pPilot, (CPed*)nil);
	slot.m_fPathDist = 0.0f;
	slot.m_nCurPathNode = 0;
	slot.m_fCurrentBank = 0.0f;
	slot.m_fCurrentMps = 0.0f;
	slot.m_fBurnPitchOffset = 0.0f;
	slot.m_nWreckTimeMs = 0;
	slot.m_nRespawnReadyMs = 0;
	slot.m_bPilotLost = false;
	slot.m_eTactic = AI_TAC_INTERCEPT;
	slot.m_nTacticEndMs = 0;
	slot.m_nExtendHardEndMs = 0;
	slot.m_nEvadeCooldownEndMs = 0;
	slot.m_fLockOnPlayerSec = 0.0f;
	slot.m_nLastMissileFireMs = 0;
	slot.m_nLastFlareMs = 0;
	slot.m_nEvadeSign = ((slot.m_nWingIndex & 1) == 0) ? 1 : -1;
	slot.m_bHasCustomSpawn = false;
	slot.m_vecCustomSpawnPos = CVector(0.0f, 0.0f, 0.0f);
	slot.m_vecCustomSpawnFwd = CVector(0.0f, 1.0f, 0.0f);
	slot.m_bEventForceDisengage = false;
	slot.m_bPendingDespawn = false;
	slot.m_bRouteCompleted = false;
#ifdef AIR_VIGILANTE_MISSION
	slot.m_bVigilanteDefeated = false;
	slot.m_bVigilantePilotClaimed = false;
#endif
	slot.m_nSavedPilotRef = -1;
	slot.m_pGearHiddenRwObj = nil;
}

static CVehicle *
ResolveAirUnitVehicle(const CAirUnitSlot &slot)
{
	if(slot.m_nSavedVehRef < 0 || !CPools::GetVehiclePool())
		return nil;

	CVehicle *pVeh = CPools::GetVehicle(slot.m_nSavedVehRef);
	if(!pVeh || pVeh->GetModelIndex() != slot.m_profile.m_nVehModelId || !IsVehiclePointerValid(pVeh))
		return nil;
	return pVeh;
}

static CPed *
ResolveAirUnitPilot(const CAirUnitSlot &slot)
{
	if(slot.m_nSavedPilotRef < 0 || !CPools::GetPedPool())
		return nil;

	CPed *pPilot = CPools::GetPed(slot.m_nSavedPilotRef);
	return pPilot && pPilot->IsPointerValid() ? pPilot : nil;
}

#ifdef AIR_VIGILANTE_MISSION
static bool
VigilanteDefeated(const CAirUnitSlot &slot, CVehicle *v)
{
	if(!v || v != slot.m_pVehicle || !IsVigilanteRole(slot.m_profile.m_eRole))
		return false;
	return slot.m_bVigilanteDefeated || v->GetStatus() == STATUS_WRECKED ||
		v->m_fHealth < 250.0f || slot.m_bPilotLost || IsLethallyHitPilot(ResolveAirUnitPilot(slot));
}

static void
ResolveVigilanteDefeat(CAirUnitSlot &slot, CVehicle *v)
{
	if(!v || slot.m_eState != AIRSLOT_ACTIVE || slot.m_bVigilanteDefeated ||
	   CReplay::IsPlayingBack() || v->GetStatus() == STATUS_PLAYER || v == FindPlayerVehicle() ||
	   !VigilanteDefeated(slot, v))
		return;
	slot.m_bVigilanteDefeated = true;
	slot.m_fLockOnPlayerSec = 0.0f;
	CAirVigilanteMgr::Report(slot.m_vigilanteKey, AirVig::Signal::Destroyed);
}

void
CAirUnitMgr::NoteVigilanteDamage(CVehicle *vehicle)
{
	CAirUnitSlot *slot = FindSlotByVehicle(vehicle);
	if(slot && IsVigilanteRole(slot->m_profile.m_eRole))
		ResolveVigilanteDefeat(*slot, vehicle);
}

bool
CAirUnitMgr::ClaimVigilantePilotDeath(CVehicle *vehicle, CPed *pilot)
{
	if(!vehicle || !pilot || vehicle->pDriver != pilot || pilot->IsPlayer())
		return true;
	CAirUnitSlot *slot = FindSlotByVehicle(vehicle);
	if(!slot || !IsVigilanteRole(slot->m_profile.m_eRole) || slot->m_pPilot != pilot ||
	   ResolveAirUnitPilot(*slot) != pilot || vehicle == FindPlayerVehicle() ||
	   vehicle->GetStatus() == STATUS_PLAYER)
		return true;
	if(CReplay::IsPlayingBack() || slot->m_bVigilantePilotClaimed)
		return false;
	slot->m_bVigilantePilotClaimed = true;
	slot->m_bPilotLost = true;
	vehicle->bEngineOn = false;
	ResolveVigilanteDefeat(*slot, vehicle);
	return true;
}
#endif

void
CAirUnitMgr::CleanupSlotEntities(CAirUnitSlot &slot)
{
	CVehicle *pVeh = ResolveAirUnitVehicle(slot);
	CPed *pPilot = ResolveAirUnitPilot(slot);
	bool bVehValid = pVeh && pVeh == slot.m_pVehicle;
	bool bPilotValid = pPilot && pPilot == slot.m_pPilot;
	if(bVehValid)
		SetAirUnitEntityRef(slot.m_pVehicle, (CVehicle*)nil);
	else
		slot.m_pVehicle = nil;
	if(bPilotValid)
		SetAirUnitEntityRef(slot.m_pPilot, (CPed*)nil);
	else
		slot.m_pPilot = nil;
	slot.m_nSavedVehRef = -1;
	slot.m_nSavedPilotRef = -1;
	slot.m_pGearHiddenRwObj = nil;

	if(bPilotValid){
		if(bVehValid && pVeh->pDriver == pPilot)
			pVeh->RemoveDriver();
		if(pPilot->m_pMyVehicle && IsVehiclePointerValid(pPilot->m_pMyVehicle))
			pPilot->m_pMyVehicle->CleanUpOldReference((CEntity**)&pPilot->m_pMyVehicle);
		pPilot->bInVehicle = false;
		pPilot->m_pMyVehicle = nil;
		CPopulation::RemovePed(pPilot);
	}

	if(bVehValid){
		// If player somehow hijacked the unit, do not delete player's vehicle
		if(pVeh != FindPlayerVehicle()){
			CWorld::Remove(pVeh);
			delete pVeh;
		}
	}
}

static CPlaneNode *
LoadAirPathSafe(const char *filename, int32 &outNumNodes, float &outTotalLen, bool bLoop
#ifdef AIR_VIGILANTE_MISSION
	, AirVig::Route *vigilanteRoute = nil
#endif
)
{
	outNumNodes = 0;
	outTotalLen = 0.0f;
	if(!filename || !filename[0])
		return nil;

	ssize_t len = CFileMgr::LoadFile(filename, work_buff, sizeof(work_buff) - 1, "r");
	if(len <= 0)
		return nil;
	work_buff[len] = '\0';
#ifdef AIR_VIGILANTE_MISSION
	if(vigilanteRoute){
		std::istringstream input(std::string(reinterpret_cast<const char *>(work_buff), len));
		if(!vigilanteRoute->Read(input, bLoop))
			return nil;
		const auto &path = vigilanteRoute->Nodes();
		outNumNodes = static_cast<int32>(path.size());
		outTotalLen = vigilanteRoute->Length();
		CPlaneNode *nodes = new CPlaneNode[outNumNodes];
		for(int32 i = 0; i < outNumNodes; ++i){
			const auto &node = path[i];
			nodes[i].p = CVector(node.point.x, node.point.y, node.point.z);
			nodes[i].t = node.distance;
			nodes[i].bOnGround = false;
		}
		return nodes;
	}
#endif

	const char *ptr = (const char *)work_buff;
	int32 parsedCount = 0;
	if(sscanf(ptr, "%d", &parsedCount) != 1 || parsedCount < 2 || parsedCount > 512)
		return nil;

	while(*ptr && *ptr != '\n')
		ptr++;
	if(*ptr == '\n')
		ptr++;

	CPlaneNode *nodes = new CPlaneNode[parsedCount];
	for(int32 i = 0; i < parsedCount; i++){
		if(!*ptr){
			delete[] nodes;
			return nil;
		}
		float x = 0.0f, y = 0.0f, z = 0.0f;
		if(sscanf(ptr, "%f %f %f", &x, &y, &z) != 3 ||
		   !std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z)){
			delete[] nodes;
			return nil;
		}
		nodes[i].p = CVector(x, y, z);
		nodes[i].t = 0.0f;
		nodes[i].bOnGround = false;
		while(*ptr && *ptr != '\n')
			ptr++;
		if(*ptr == '\n')
			ptr++;
	}

	float totalLen = 0.0f;
	for(int32 i = 0; i < parsedCount; i++){
		nodes[i].t = totalLen;
		float segLen = (nodes[(i + 1) % parsedCount].p - nodes[i].p).Magnitude2D();
		if(!bLoop && i == parsedCount - 1)
			segLen = 0.0f;
		totalLen += segLen;
	}
	if(totalLen <= 1.0f){
		delete[] nodes;
		return nil;
	}

	outNumNodes = parsedCount;
	outTotalLen = totalLen;
	return nodes;
}

static CVector
SamplePathNodes(const CPlaneNode *nodes, int32 numNodes, float totalLen, bool bLoop,
	float distAlong, float altOffset, bool bReverse, int32 &inOutNodeHint, bool *pOutCompleted)
{
	if(pOutCompleted)
		*pOutCompleted = false;
	if(!nodes || numNodes < 2 || totalLen <= 1.0f)
		return CVector(0.0f, 0.0f, 120.0f);

	float rawDist = 0.0f;
	if(bLoop){
		float wrapped = fmodf(distAlong, totalLen);
		if(wrapped < 0.0f)
			wrapped += totalLen;
		rawDist = bReverse ? (totalLen - wrapped) : wrapped;
		if(rawDist >= totalLen)
			rawDist -= totalLen;
	}else{
		if(pOutCompleted && distAlong >= totalLen)
			*pOutCompleted = true;
		float clamped = Clamp(distAlong, 0.0f, totalLen);
		rawDist = bReverse ? (totalLen - clamped) : clamped;
	}

	const int32 numSegs = bLoop ? numNodes : (numNodes - 1);
	auto matchSeg = [&](int32 segIdx) -> bool {
		float t0 = nodes[segIdx].t;
		float t1 = (segIdx + 1 < numNodes) ? nodes[segIdx + 1].t : totalLen;
		return (rawDist >= t0 && rawDist <= t1);
	};

	int32 seg = Clamp(inOutNodeHint, 0, numSegs - 1);
	if(!matchSeg(seg)){
		int32 nextSeg = (seg + 1) % numSegs;
		int32 prevSeg = (seg + numSegs - 1) % numSegs;
		if(matchSeg(nextSeg)){
			seg = nextSeg;
		}else if(matchSeg(prevSeg)){
			seg = prevSeg;
		}else{
			int32 lo = 0;
			int32 hi = numSegs - 1;
			while(lo < hi){
				int32 mid = (lo + hi + 1) / 2;
				if(nodes[mid].t <= rawDist)
					lo = mid;
				else
					hi = mid - 1;
			}
			seg = lo;
		}
	}

	inOutNodeHint = seg;
	int32 nextNode = (seg + 1) % numNodes;
	float t0 = nodes[seg].t;
	float t1 = (seg + 1 < numNodes) ? nodes[seg + 1].t : totalLen;
	float segLen = t1 - t0;
	float f = (segLen > 0.001f) ? Clamp((rawDist - t0) / segLen, 0.0f, 1.0f) : 0.0f;
	CVector pt = (1.0f - f) * nodes[seg].p + f * nodes[nextNode].p;
	pt.z += altOffset;
	return pt;
}

static void
SamplePathFrame(const CPlaneNode *nodes, int32 numNodes, float totalLen, bool bLoop,
	float distAlong, float altOffset, bool bReverse, int32 &inOutNodeHint,
	CVector &outPos, CVector &outFwd, CVector &outAheadFwd, bool *pOutCompleted)
{
	bool bDone = false;
	CVector basePos = SamplePathNodes(nodes, numNodes, totalLen, bLoop, distAlong, altOffset, bReverse, inOutNodeHint, &bDone);
	if(pOutCompleted)
		*pOutCompleted = bDone;

	if(bLoop){
		int32 h1 = inOutNodeHint;
		CVector frontPos = SamplePathNodes(nodes, numNodes, totalLen, true, distAlong + 28.0f, altOffset, bReverse, h1, nil);
		int32 h2 = h1;
		CVector aheadPos = SamplePathNodes(nodes, numNodes, totalLen, true, distAlong + 68.0f, altOffset, bReverse, h2, nil);
		outFwd = frontPos - basePos;
		if(outFwd.MagnitudeSqr() > 0.001f) outFwd.Normalise(); else outFwd = CVector(0.0f, 1.0f, 0.0f);
		outAheadFwd = aheadPos - basePos;
		if(outAheadFwd.MagnitudeSqr() > 0.001f) outAheadFwd.Normalise(); else outAheadFwd = outFwd;
		outPos = basePos;
		return;
	}

	float clampedDist = Clamp(distAlong, 0.0f, totalLen);
	float lookFront = clampedDist + 28.0f;
	if(lookFront <= totalLen){
		int32 h1 = inOutNodeHint;
		CVector frontPos = SamplePathNodes(nodes, numNodes, totalLen, false, lookFront, altOffset, bReverse, h1, nil);
		outFwd = frontPos - basePos;
	}else{
		int32 hBack = inOutNodeHint;
		float backDist = Max(0.0f, totalLen - 28.0f);
		CVector tailBack = SamplePathNodes(nodes, numNodes, totalLen, false, backDist, altOffset, bReverse, hBack, nil);
		int32 hEnd = hBack;
		CVector tailEnd = SamplePathNodes(nodes, numNodes, totalLen, false, totalLen, altOffset, bReverse, hEnd, nil);
		outFwd = tailEnd - tailBack;
	}
	if(outFwd.MagnitudeSqr() > 0.001f) outFwd.Normalise(); else outFwd = CVector(0.0f, 1.0f, 0.0f);

	float lookAhead = clampedDist + 68.0f;
	if(lookAhead <= totalLen){
		int32 h2 = inOutNodeHint;
		CVector aheadPos = SamplePathNodes(nodes, numNodes, totalLen, false, lookAhead, altOffset, bReverse, h2, nil);
		outAheadFwd = aheadPos - basePos;
		if(outAheadFwd.MagnitudeSqr() > 0.001f) outAheadFwd.Normalise(); else outAheadFwd = outFwd;
	}else{
		outAheadFwd = outFwd;
	}

	// Continue smoothly along the exit tangent once past totalLen rather than hovering motionless
	outPos = (distAlong > totalLen) ? (basePos + outFwd * (distAlong - totalLen)) : basePos;
}

static float
PickSafeRespawnFromNodes(const CPlaneNode *nodes, int32 numNodes, float altOffset)
{
	if(!nodes || numNodes < 2)
		return 0.0f;

	CVector camPos = TheCamera.GetPosition();
	int32 startIdx = CGeneral::GetRandomNumber() % numNodes;
	float bestDistSq = -1.0f;
	float bestPathT = nodes[startIdx].t;

	for(int32 k = 0; k < numNodes; k++){
		int32 idx = (startIdx + k) % numNodes;
		CVector pt = nodes[idx].p;
		pt.z += altOffset;
		float dSq = (pt - camPos).MagnitudeSqr2D();
		if(dSq > SQR(AIR_UNIT_RESPAWN_SAFE_DIST))
			return nodes[idx].t;
		if(dSq > bestDistSq){
			bestDistSq = dSq;
			bestPathT = nodes[idx].t;
		}
	}
	return bestPathT;
}

void
CAirUnitMgr::EnsurePatrolPathLoaded(void)
{
	if(s_pLoopPathNodes == nil){
		s_pLoopPathNodes = LoadAirPathSafe("data\\paths\\flight2.dat", s_nLoopPathNodes, s_fLoopPathTotalLen, true);
	}
}

void
CAirUnitMgr::FreePatrolPath(void)
{
	if(s_pLoopPathNodes){
		delete[] s_pLoopPathNodes;
		s_pLoopPathNodes = nil;
	}
	s_nLoopPathNodes = 0;
	s_fLoopPathTotalLen = 0.0f;
}

static void
FreeCorridors(void)
{
	for(int32 i = 0; i < NUM_AIR_CORRIDORS; i++){
		if(s_aCorridors[i].pNodes){
			delete[] s_aCorridors[i].pNodes;
			s_aCorridors[i].pNodes = nil;
		}
		s_aCorridors[i].nNodes = 0;
		s_aCorridors[i].fTotalLen = 0.0f;
		s_aCorridors[i].bLoop = s_aCorridorSpecs[i].bLoop;
		s_aCorridors[i].bLoadAttempted = false;
#ifdef AIR_VIGILANTE_MISSION
		s_aCorridors[i].vigilanteRoute = {};
#endif
	}
}

bool
CAirUnitMgr::EnsureCorridorsLoaded(void)
{
	bool bAllLoaded = true;
	for(int32 i = 0; i < NUM_AIR_CORRIDORS; i++){
		CAirCorridorData &cor = s_aCorridors[i];
		if(cor.pNodes == nil && !cor.bLoadAttempted){
			cor.bLoadAttempted = true;
			cor.bLoop = s_aCorridorSpecs[i].bLoop;
			cor.pNodes = LoadAirPathSafe(s_aCorridorSpecs[i].szPath, cor.nNodes, cor.fTotalLen, cor.bLoop
#ifdef AIR_VIGILANTE_MISSION
				, &cor.vigilanteRoute
#endif
			);
		}
		if(!cor.pNodes || cor.nNodes < 2 || cor.fTotalLen <= 1.0f)
			bAllLoaded = false;
	}
	return bAllLoaded;
}

bool
CAirUnitMgr::IsCorridorLoaded(int32 corridorId)
{
	if(corridorId < 0 || corridorId >= NUM_AIR_CORRIDORS)
		return false;
	if(!s_aCorridors[corridorId].pNodes && !s_aCorridors[corridorId].bLoadAttempted)
		EnsureCorridorsLoaded();
	const CAirCorridorData &cor = s_aCorridors[corridorId];
	return (cor.pNodes != nil && cor.nNodes >= 2 && cor.fTotalLen > 1.0f);
}

bool
CAirUnitMgr::IsCorridorLoop(int32 corridorId)
{
	if(corridorId < 0 || corridorId >= NUM_AIR_CORRIDORS)
		return false;
	return s_aCorridorSpecs[corridorId].bLoop;
}

float
CAirUnitMgr::GetCorridorTotalLength(int32 corridorId)
{
	if(!IsCorridorLoaded(corridorId))
		return 0.0f;
	return s_aCorridors[corridorId].fTotalLen;
}

int32
CAirUnitMgr::GetCorridorNodeCount(int32 corridorId)
{
	if(!IsCorridorLoaded(corridorId))
		return 0;
	return s_aCorridors[corridorId].nNodes;
}

const char *
CAirUnitMgr::GetCorridorFilename(int32 corridorId)
{
	if(corridorId < 0 || corridorId >= NUM_AIR_CORRIDORS)
		return "";
	return s_aCorridorSpecs[corridorId].szPath;
}

CVector
CAirUnitMgr::SampleCorridorPoint(int32 corridorId, float distAlong, float altOffset, bool bReverse,
	int32 &inOutNodeHint, bool *pOutCompleted)
{
	if(!IsCorridorLoaded(corridorId)){
		if(pOutCompleted)
			*pOutCompleted = false;
		return CVector(0.0f, 0.0f, 120.0f);
	}
	const CAirCorridorData &cor = s_aCorridors[corridorId];
	return SamplePathNodes(cor.pNodes, cor.nNodes, cor.fTotalLen, cor.bLoop,
		distAlong, altOffset, bReverse, inOutNodeHint, pOutCompleted);
}

float
CAirUnitMgr::FindCorridorEntryDist(int32 corridorId, const CVector &refPos, float upstreamDist, bool bReverse)
{
	if(!IsCorridorLoaded(corridorId))
		return 0.0f;
	const CAirCorridorData &cor = s_aCorridors[corridorId];
	const int32 numSegs = cor.bLoop ? cor.nNodes : (cor.nNodes - 1);
	float bestDistSq = 1e18f;
	float bestRawDist = 0.0f;

	for(int32 s = 0; s < numSegs; s++){
		int32 next = (s + 1) % cor.nNodes;
		CVector p0 = cor.pNodes[s].p;
		CVector p1 = cor.pNodes[next].p;
		CVector seg(p1.x - p0.x, p1.y - p0.y, 0.0f);
		float segSq = seg.MagnitudeSqr2D();
		float t = (segSq > 0.001f)
			? Clamp(((refPos.x - p0.x) * seg.x + (refPos.y - p0.y) * seg.y) / segSq, 0.0f, 1.0f)
			: 0.0f;
		CVector proj(p0.x + seg.x * t, p0.y + seg.y * t, 0.0f);
		float dx = refPos.x - proj.x;
		float dy = refPos.y - proj.y;
		float dSq = dx * dx + dy * dy;
		if(dSq < bestDistSq){
			bestDistSq = dSq;
			float t0 = cor.pNodes[s].t;
			float t1 = (s + 1 < cor.nNodes) ? cor.pNodes[s + 1].t : cor.fTotalLen;
			bestRawDist = t0 + (t1 - t0) * t;
		}
	}

	float distAlong = bReverse ? (cor.fTotalLen - bestRawDist) : bestRawDist;
	float entryDist = distAlong - Max(0.0f, upstreamDist);
	if(cor.bLoop){
		float wrapped = fmodf(entryDist, cor.fTotalLen);
		if(wrapped < 0.0f)
			wrapped += cor.fTotalLen;
		return wrapped;
	}
	return Clamp(entryDist, 0.0f, cor.fTotalLen);
}

CVector
CAirUnitMgr::SamplePatrolPoint(float pathDist, float altOffset, int32 &inOutNodeHint)
{
	return SamplePathNodes(s_pLoopPathNodes, s_nLoopPathNodes, s_fLoopPathTotalLen, true,
		pathDist, altOffset, false, inOutNodeHint, nil);
}

float
CAirUnitMgr::PickSafeRespawnPathDist(float altOffset)
{
	return PickSafeRespawnFromNodes(s_pLoopPathNodes, s_nLoopPathNodes, altOffset);
}

static RwObject *
HideAllFrameObjectsCB(RwObject *object, void *)
{
	if(RwObjectGetType(object) == rpATOMIC)
		RpAtomicSetFlags((RpAtomic*)object, 0);
	return object;
}

static RwFrame *
HideFrameHierarchyRecursive(RwFrame *frame, void *data)
{
	if(!frame)
		return nil;
	RwFrameForAllObjects(frame, HideAllFrameObjectsCB, data);
	RwFrameForAllChildren(frame, HideFrameHierarchyRecursive, data);
	return frame;
}

static bool
HasGearKeywordCI(const char *name)
{
	if(!name || !name[0])
		return false;
	char low[64];
	int32 i = 0;
	for(; name[i] && i < 63; i++)
		low[i] = (name[i] >= 'A' && name[i] <= 'Z') ? (char)(name[i] + 32) : name[i];
	low[i] = '\0';
	if(strstr(low, "chassis") || strstr(low, "body") || strstr(low, "wing") ||
	   strstr(low, "tail") || strstr(low, "windscreen") || strstr(low, "pylon"))
		return false;
	return (strstr(low, "wheel") != nil || strstr(low, "gear") != nil ||
	        strstr(low, "strut") != nil || strstr(low, "tyre") != nil || strstr(low, "tire") != nil);
}

static bool
ShouldHideAiLandingGear(CAutomobile *pAuto)
{
	if(!pAuto || pAuto->IsRealHeli())
		return false;
	switch(pAuto->GetModelIndex()){
	case MI_FIGHTER: case MI_F18:  case MI_SU27: case MI_MIG29:
	case MI_SHAMAL:  case MI_SU25: case MI_F5F:  case MI_F15E:
		return true;
	default:
		return false; // Keep fixed gear on MI_DODO, MI_SKIMMER, and all helis
	}
}

static RpAtomic *
HideAiGearNamedAtomicsCB(RpAtomic *atomic, void *data)
{
	const bool bIsShamal = (data != nil);
	RwFrame *f = RpAtomicGetFrame(atomic);
	for(int32 depth = 0; f && depth < 3; depth++, f = RwFrameGetParent(f)){
		const char *nm = GetFrameNodeName(f);
		if(HasGearKeywordCI(nm) || (bIsShamal && nm && CGeneral::faststricmp(nm, "misc_a") == 0)){
			RpAtomicSetFlags(atomic, 0);
			break;
		}
	}
	return atomic;
}

static void
HideAiAircraftLandingGear(CAutomobile *pAuto)
{
	if(!ShouldHideAiLandingGear(pAuto) || !pAuto->m_rwObject)
		return;
	static const int32 kAllWheelNodes[6] = {
		CAR_WHEEL_RF, CAR_WHEEL_RM, CAR_WHEEL_RB,
		CAR_WHEEL_LF, CAR_WHEEL_LM, CAR_WHEEL_LB
	};
	for(int32 w = 0; w < 6; w++){
		if(pAuto->m_aCarNodes[kAllWheelNodes[w]])
			HideFrameHierarchyRecursive(pAuto->m_aCarNodes[kAllWheelNodes[w]], nil);
	}
	RpClumpForAllAtomics((RpClump*)pAuto->m_rwObject, HideAiGearNamedAtomicsCB,
		(pAuto->GetModelIndex() == MI_SHAMAL) ? (void*)pAuto : nil);
}

static void
ComputeF18PairSpawnTransform(int32 wingIdx, CVector &outPos, CVector &outFwd)
{
	CVehicle *pPlayerVeh = FindPlayerVehicle();
	CVector playerPos = pPlayerVeh ? pPlayerVeh->GetPosition() : FindPlayerCoors();

	uint32 nowMs = CTimer::GetTimeInMilliseconds();
	if(s_nSharedPairAnchorMs == 0 || nowMs < s_nSharedPairAnchorMs || (nowMs - s_nSharedPairAnchorMs) > 1500u){
		s_nSharedPairAnchorMs = nowMs;

		CVector baxterPos(ACE_FORT_BAXTER_X, ACE_FORT_BAXTER_Y, 0.0f);
		CVector baxterToPlayer = playerPos - baxterPos;
		float distBaxter2D = baxterToPlayer.Magnitude2D();

		if(distBaxter2D >= ACE_BAXTER_MIN_SCRAMBLE_DIST && distBaxter2D <= ACE_BAXTER_MAX_SCRAMBLE_DIST){
			CVector dir2D(baxterToPlayer.x / distBaxter2D, baxterToPlayer.y / distBaxter2D, 0.0f);
			float spawnAlt = Clamp(playerPos.z + 110.0f, 300.0f, 520.0f);
			s_vecSharedPairAnchor = CVector(ACE_FORT_BAXTER_X, ACE_FORT_BAXTER_Y, spawnAlt) + dir2D * 160.0f;
		}else{
			CVector seaDir(playerPos.x, playerPos.y, 0.0f);
			if(seaDir.MagnitudeSqr2D() < 100.0f)
				seaDir = CVector(-1.0f, 0.2f, 0.0f);
			seaDir.Normalise();

			CVector camFwd = TheCamera.GetForward();
			camFwd.z = 0.0f;
			if(camFwd.MagnitudeSqr2D() > 0.001f)
				camFwd.Normalise();

			float baseAng = Atan2(seaDir.y, seaDir.x);
			float jitter = DEGTORAD(CGeneral::GetRandomNumberInRange(-32.0f, 32.0f));
			CVector candDir(Cos(baseAng + jitter), Sin(baseAng + jitter), 0.0f);
			if(DotProduct(candDir, camFwd) > Cos(DEGTORAD(42.0f))){
				float sideRot = baseAng + (CGeneral::GetRandomTrueFalse() ? DEGTORAD(75.0f) : DEGTORAD(-75.0f));
				candDir = CVector(Cos(sideRot), Sin(sideRot), 0.0f);
			}

			float spawnDist = CGeneral::GetRandomNumberInRange(ACE_OFFSHORE_SPAWN_MIN_DIST, ACE_OFFSHORE_SPAWN_MAX_DIST);
			float spawnAlt  = Clamp(playerPos.z + 120.0f, 280.0f, 650.0f);
			s_vecSharedPairAnchor = CVector(playerPos.x + candDir.x * spawnDist,
			                                playerPos.y + candDir.y * spawnDist, spawnAlt);
#ifdef EXTENDED_AIRSPACE
			const float kSafeLim = EXTENDED_AIRSPACE_WATER_LIMIT - 800.0f;
#else
			const float kSafeLim = 3600.0f;
#endif
			s_vecSharedPairAnchor.x = Clamp(s_vecSharedPairAnchor.x, -kSafeLim, kSafeLim);
			s_vecSharedPairAnchor.y = Clamp(s_vecSharedPairAnchor.y, -kSafeLim, kSafeLim);
		}

		CVector toPly = playerPos - s_vecSharedPairAnchor;
		toPly.z *= 0.35f;
		if(toPly.MagnitudeSqr() > 1.0f)
			toPly.Normalise();
		else
			toPly = CVector(0.0f, 1.0f, 0.0f);
		s_vecSharedPairFwd = toPly;
	}

	outFwd = s_vecSharedPairFwd;
	CVector right = CrossProduct(outFwd, CVector(0.0f, 0.0f, 1.0f));
	if(right.MagnitudeSqr() > 0.001f)
		right.Normalise();
	else
		right = CVector(1.0f, 0.0f, 0.0f);

	if(wingIdx > 0){
		float side = (wingIdx & 1) ? 1.0f : -1.0f;
		int32 tier = (wingIdx + 1) / 2;
		outPos = s_vecSharedPairAnchor + right * (side * 95.0f * (float)tier)
		       - outFwd * (65.0f * (float)tier) + CVector(0.0f, 0.0f, 25.0f * (float)wingIdx);
	}else{
		outPos = s_vecSharedPairAnchor;
	}
}

static void
UpdateWantedF18Director(CAirUnitSlot *aSlots, uint32 nowMs, float dtSec)
{
#ifdef AIR_VIGILANTE_MISSION
	if(CAirVigilanteMgr::IsActive()){
		s_nAirborneQualifiedMs = 0;
		s_ePendingGuardPool = GUARD_POOL_NONE;
		return; // Existing airborne fighters and their current transmission stay untouched.
	}
#endif
	CPlayerPed *pPlayer = FindPlayerPed();
	CVehicle *pPlayerVeh = FindPlayerVehicle();
	int32 wantedLv = (pPlayer && pPlayer->m_pWanted && !pPlayer->m_pWanted->IsIgnored())
		? pPlayer->m_pWanted->GetWantedLevel() : 0;

	bool bValidPlayerAlive = (pPlayer && pPlayer->GetPedState() != PED_DEAD && pPlayer->GetPedState() != PED_ARRESTED);
	bool bInFixedWing = bValidPlayerAlive && pPlayerVeh && CVehicle::IsFixedWingAircraft(pPlayerVeh);
	bool bHasAceSpec = (pPlayerVeh && CVehicle::GetAircraftSpec(pPlayerVeh) != nil);
	bool bAirborneNow = bInFixedWing &&
		(bHasAceSpec ? CVehicle::IsAirborneAceCombatVehicle(pPlayerVeh) : (pPlayerVeh->GetPosition().z > 24.0f));

	if(!s_bWantedDogfightEnabled || wantedLv < 6 || !bValidPlayerAlive){
		if(s_bScrambleEngaged)
			ResetGuardCommsState(true);
		s_bScrambleEngaged = false;
		s_nAirborneQualifiedMs = 0;
	}else if(bAirborneNow){
		s_nLastFixedWingActiveMs = nowMs;
		if(dtSec > 0.0f && s_nAirborneQualifiedMs < ACE_F18_AIRBORNE_ARM_MS)
			s_nAirborneQualifiedMs += CTimer::GetGameFrameMs();
		if(s_nAirborneQualifiedMs >= ACE_F18_AIRBORNE_ARM_MS)
			s_bScrambleEngaged = true;
	}else{
		s_nAirborneQualifiedMs = 0;
		if(s_bScrambleEngaged &&
		   nowMs >= s_nLastFixedWingActiveMs &&
		   (nowMs - s_nLastFixedWingActiveMs > ACE_F18_TOUCHDOWN_GRACE_MS)){
			s_bScrambleEngaged = false;
		}
	}

	for(int32 s = 1; s <= 2; s++){
		CAirUnitSlot &slot = aSlots[s];
		if(!slot.m_bConfigured || slot.m_profile.m_eRole != AIRUNIT_ROLE_WANTED_FIGHTER)
			continue;

		if(s_bScrambleEngaged){
			if(slot.m_eState == AIRSLOT_EMPTY){
				slot.m_eState = AIRSLOT_REQUESTING;
			}else if(slot.m_eState == AIRSLOT_ACTIVE && slot.m_eTactic == AI_TAC_DISENGAGE){
				slot.m_eTactic = AI_TAC_INTERCEPT;
			}
		}else{
			if(slot.m_eState == AIRSLOT_REQUESTING || slot.m_eState == AIRSLOT_COOLDOWN){
				slot.m_eState = AIRSLOT_EMPTY;
				slot.m_nRespawnReadyMs = 0;
			}else if(slot.m_eState == AIRSLOT_ACTIVE && slot.m_eTactic != AI_TAC_DISENGAGE){
				slot.m_eTactic = AI_TAC_DISENGAGE;
				slot.m_nTacticEndMs = nowMs + 16000;
				slot.m_fLockOnPlayerSec = 0.0f;
			}
		}
	}

	if(s_bScrambleEngaged){
		bool bSlot1Down = (aSlots[1].m_eState == AIRSLOT_WRECKED || aSlots[1].m_eState == AIRSLOT_COOLDOWN);
		bool bSlot2Down = (aSlots[2].m_eState == AIRSLOT_WRECKED || aSlots[2].m_eState == AIRSLOT_COOLDOWN);
		if(bSlot1Down && bSlot2Down){
			if(!s_bWaveCooldownSynced){
				uint32 minWaveReady = nowMs + ACE_F18_WAVE_CLEAR_MIN_MS;
				uint32 targetReady = Max(Max(aSlots[1].m_nRespawnReadyMs, aSlots[2].m_nRespawnReadyMs), minWaveReady);
				aSlots[1].m_nRespawnReadyMs = targetReady;
				aSlots[2].m_nRespawnReadyMs = targetReady;
				s_bWaveCooldownSynced = true;
			}
			if(s_nWantedWaveNumber >= 1)
				s_bAwaitingReinforceWave = true;
		}else{
			s_bWaveCooldownSynced = false;
		}

		bool bAnyWantedActiveAlive = false;
		bool bAnyWantedEngaging = false;
		CVector playerPos = pPlayerVeh ? pPlayerVeh->GetPosition() : FindPlayerCoors();
		for(int32 s = 1; s <= 2; s++){
			const CAirUnitSlot &wSlot = aSlots[s];
			if(!wSlot.m_bConfigured || wSlot.m_profile.m_eRole != AIRUNIT_ROLE_WANTED_FIGHTER)
				continue;
			if(wSlot.m_eState != AIRSLOT_ACTIVE || wSlot.m_bPilotLost ||
			   !wSlot.m_pVehicle || !IsVehiclePointerValid(wSlot.m_pVehicle) ||
			   wSlot.m_pVehicle->GetStatus() == STATUS_WRECKED)
				continue;
			bAnyWantedActiveAlive = true;
			if(wSlot.m_eTactic == AI_TAC_ATTACK &&
			   (wSlot.m_pVehicle->GetPosition() - playerPos).MagnitudeSqr() <=
			   SQR(GetFighterDifficultyTuning(wSlot.m_profile.m_eAiDifficulty).fireMaxDist))
				bAnyWantedEngaging = true;
		}

		if(bAnyWantedActiveAlive){
			if(s_nWantedWaveNumber == 0){
				s_nWantedWaveNumber = 1;
				s_bAwaitingReinforceWave = false;
				if(s_nLastScramblePlayMs == 0 || nowMs - s_nLastScramblePlayMs >= 20000u)
					QueueGuardComms(GUARD_POOL_SCRAMBLE, nowMs, 12000u);
			}else if(s_bAwaitingReinforceWave){
				s_nWantedWaveNumber++;
				s_bAwaitingReinforceWave = false;
				QueueGuardComms(GUARD_POOL_REINFORCE, nowMs, 12000u);
			}
		}

		if(bInFixedWing && bAnyWantedEngaging && s_nWantedWaveNumber >= 1 && !s_bAwaitingReinforceWave){
			bool bGlobalGapOk = (s_nLastAnyCommsPlayMs == 0 || nowMs - s_nLastAnyCommsPlayMs >= 11000u);
			bool bEngageGapOk = (s_nLastEngagePlayMs == 0 || nowMs - s_nLastEngagePlayMs >= 28000u);
			if(bGlobalGapOk && bEngageGapOk)
				QueueGuardComms(GUARD_POOL_ENGAGE, nowMs, 4000u);
		}
	}else{
		s_bWaveCooldownSynced = false;
		s_nWantedWaveNumber = 0;
		s_bAwaitingReinforceWave = false;
		s_ePendingGuardPool = GUARD_POOL_NONE;
	}

	ServiceGuardCommsQueue(nowMs, bInFixedWing);
}

static const CBaseModelInfo *
GetAirUnitModelInfo(int32 modelId)
{
	return modelId >= 0 && modelId < MODELINFOSIZE ? CModelInfo::GetModelInfo(modelId) : nil;
}

static bool
IsAirUnitVehicleModel(int32 modelId, bool allowSkimmer)
{
	const CBaseModelInfo *info = GetAirUnitModelInfo(modelId);
	if(!info || info->GetModelType() != MITYPE_VEHICLE)
		return false;

	const int32 vehicleType = static_cast<const CVehicleModelInfo*>(info)->m_vehicleType;
	return vehicleType == VEHICLE_TYPE_CAR ||
		(allowSkimmer && VehicleConfig::IsWaterPlane(modelId) && vehicleType == VEHICLE_TYPE_BOAT);
}

static bool
IsAirUnitPilotModel(int32 modelId)
{
	const CBaseModelInfo *info = GetAirUnitModelInfo(modelId);
	return info && info->GetModelType() == MITYPE_PED;
}

bool
CAirUnitMgr::SpawnSlotUnit(CAirUnitSlot &slot)
{
	int32 vehModel = slot.m_profile.m_nVehModelId;
	int32 pilotModel = slot.m_profile.m_nPilotModelId;
	bool bIsFighterJet = IsFighterJetRole(slot.m_profile.m_eRole);
	bool bIsRoutePatrol = IsCorridorRole(slot.m_profile.m_eRole);
#ifdef AIR_VIGILANTE_MISSION
	const bool escort = slot.m_profile.m_eRole == AIRUNIT_ROLE_EVENT_ESCORT;
	if(IsVigilanteRole(slot.m_profile.m_eRole) && !CAirVigilanteMgr::CanSpawn(slot.m_vigilanteKey))
		return false;
#endif
	if(!IsAirUnitVehicleModel(vehModel, !bIsFighterJet) || !IsAirUnitPilotModel(pilotModel))
		return false;
	if(bIsRoutePatrol){
		EnsureCorridorsLoaded();
		if(!IsCorridorLoaded(slot.m_profile.m_nCorridorId))
			return false;
	}else if(!bIsFighterJet){
		EnsurePatrolPathLoaded();
		if(!s_pLoopPathNodes || s_nLoopPathNodes < 2)
			return false;
	}

	bool bVehLoaded = CStreaming::HasModelLoaded(vehModel);
	if(!bVehLoaded)
		CStreaming::RequestModel(vehModel, 0);

	bool bPilotLoaded = false;
	if(pilotModel == MI_SPECIAL21){
		static int8 s_nFsfaInDir = -1;
		if(s_nFsfaInDir < 0 && CStreaming::ms_pExtraObjectsDir){
			uint32 fsfaOff = 0, fsfaSz = 0;
			s_nFsfaInDir = CStreaming::ms_pExtraObjectsDir->FindItem("FSfa", fsfaOff, fsfaSz) ? 1 : 0;
		}
		CBaseModelInfo *pSpecMi = CModelInfo::GetModelInfo(MI_SPECIAL21);
		const bool isFsfa = CGeneral::faststricmp(pSpecMi->GetModelName(), "FSfa") == 0;
		const uint8 specState = CStreaming::ms_aInfoForModel[MI_SPECIAL21].m_loadState;
		const bool bSlotOwnedByOther = !isFsfa &&
			(pSpecMi->GetNumRefs() > 0 || !CStreaming::CanRemoveModel(MI_SPECIAL21) ||
			 (specState != STREAMSTATE_NOTLOADED && specState != STREAMSTATE_LOADED));
		if(CStreaming::ms_pExtraObjectsDir && s_nFsfaInDir == 1 && !CCutsceneMgr::IsRunning() && !bSlotOwnedByOther){
			if(isFsfa && CStreaming::HasModelLoaded(MI_SPECIAL21))
				bPilotLoaded = true;
			else
				CStreaming::RequestSpecialModel(MI_SPECIAL21, "FSfa", 0);
		}else{
			pilotModel = MI_SWAT;
			if(!IsAirUnitPilotModel(pilotModel))
				return false;
			bPilotLoaded = CStreaming::HasModelLoaded(pilotModel);
			if(!bPilotLoaded)
				CStreaming::RequestModel(pilotModel, 0);
		}
	}else{
		bPilotLoaded = CStreaming::HasModelLoaded(pilotModel);
		if(!bPilotLoaded)
			CStreaming::RequestModel(pilotModel, 0);
	}
	if(!bVehLoaded || !bPilotLoaded)
		return false;

#ifdef AIR_VIGILANTE_MISSION
	if(slot.m_profile.m_eRole == AIRUNIT_ROLE_EVENT_CORRIDOR){
		AirVig::Entry entry;
		if(!CAirVigilanteMgr::RefreshEntry(slot.m_vigilanteKey, entry))
			return false;
		slot.m_profile.m_nCorridorId = entry.corridor;
		slot.m_profile.m_bCorridorReverse = entry.reverse;
		slot.m_profile.m_fEntryPathDist = entry.distance;
	}
#endif

	float startPathDist = 0.0f;
	int32 nodeHint = 0;
	CVector spawnPos(0.0f, 0.0f, 320.0f);
	CVector fwd(0.0f, 1.0f, 0.0f);
#ifdef AIR_VIGILANTE_MISSION
	const CAirUnitSlot *formingLead = nil;
	if(escort || slot.m_profile.m_eRole == AIRUNIT_ROLE_EVENT_INTERCEPT){
		const CAirUnitSlot *lead = escort ? FindVigilanteSlot(slot.m_vigilanteLead) : nil;
		if(lead && lead->m_eState == AIRSLOT_REQUESTING)
			return false;
		CVehicle *leadVeh = GetVigilanteVehicle(slot.m_vigilanteLead);
		if(lead && leadVeh && !IsLethallyHitPilot(ResolveAirUnitPilot(*lead))){
			const auto flat = AirVig::HorizontalForward(ToAirVigPoint(leadVeh->GetForward()));
			spawnPos = ToVector(AirVig::EscortPosition(ToAirVigPoint(leadVeh->GetPosition()), flat, slot.m_nWingIndex));
			fwd = ToVector(flat);
			formingLead = lead;
		}else{
			// The lead was destroyed while the escort was streaming. Spawn an interceptor
			// without affecting the shared six-star pair's spawn anchor.
			CVehicle *playerVehicle = FindPlayerVehicle();
			const CVector player = playerVehicle ? playerVehicle->GetPosition() : FindPlayerCoors();
#ifdef EXTENDED_AIRSPACE
			const float limit = EXTENDED_AIRSPACE_WATER_LIMIT - 800.0f;
#else
			const float limit = 3600.0f;
#endif
			CVector radial = ToVector(AirVig::HorizontalForward(ToAirVigPoint(player)));
			const CVector offshore = player + radial * 2100.0f;
			if(std::abs(offshore.x) > limit || std::abs(offshore.y) > limit)
				radial *= -1.0f;
			const float offset = 0.35f * (slot.m_nWingIndex - 1);
			const CVector outward(radial.x * Cos(offset) - radial.y * Sin(offset),
				radial.x * Sin(offset) + radial.y * Cos(offset), 0.0f);
			spawnPos = player + outward * 2100.0f;
			spawnPos.z = Clamp(player.z + 120.0f, 300.0f, 620.0f) + 45.0f * slot.m_nWingIndex;
			spawnPos.x = Clamp(spawnPos.x, -limit, limit);
			spawnPos.y = Clamp(spawnPos.y, -limit, limit);
			const CVector toward = player - spawnPos;
			fwd = ToVector(AirVig::HorizontalForward(ToAirVigPoint(toward)));
		}
	}else
#endif
	if(bIsFighterJet){
		if(slot.m_bHasCustomSpawn){
			spawnPos = slot.m_vecCustomSpawnPos;
			if(slot.m_vecCustomSpawnFwd.MagnitudeSqr() > 0.001f){
				fwd = slot.m_vecCustomSpawnFwd;
				fwd.Normalise();
			}else{
				CVehicle *pPlyVeh = FindPlayerVehicle();
				CVector pPos = pPlyVeh ? pPlyVeh->GetPosition() : FindPlayerCoors();
				fwd = pPos - spawnPos;
				fwd.z *= 0.35f;
				if(fwd.MagnitudeSqr() > 1.0f)
					fwd.Normalise();
				else
					fwd = CVector(0.0f, 1.0f, 0.0f);
			}
		}else{
			ComputeF18PairSpawnTransform(slot.m_nWingIndex, spawnPos, fwd);
		}
	}else if(bIsRoutePatrol){
		const CAirCorridorData &cor = s_aCorridors[slot.m_profile.m_nCorridorId];
		if(slot.m_profile.m_fEntryPathDist >= 0.0f){
			if(cor.bLoop){
				startPathDist = fmodf(slot.m_profile.m_fEntryPathDist, cor.fTotalLen);
				if(startPathDist < 0.0f)
					startPathDist += cor.fTotalLen;
			}else{
				startPathDist = Clamp(slot.m_profile.m_fEntryPathDist, 0.0f, Max(0.0f, cor.fTotalLen - 60.0f));
			}
		}else if(cor.bLoop){
			const float forwardDistance = PickSafeRespawnFromNodes(cor.pNodes, cor.nNodes, slot.m_profile.m_fAltOffset);
			startPathDist = slot.m_profile.m_bCorridorReverse
				? fmodf(cor.fTotalLen - forwardDistance, cor.fTotalLen)
				: forwardDistance;
		}
		CVector aheadFwd;
		SamplePathFrame(cor.pNodes, cor.nNodes, cor.fTotalLen, cor.bLoop,
			startPathDist, slot.m_profile.m_fAltOffset, slot.m_profile.m_bCorridorReverse,
			nodeHint, spawnPos, fwd, aheadFwd, nil);
	}else{
		startPathDist = PickSafeRespawnPathDist(slot.m_profile.m_fAltOffset);
		spawnPos = SamplePatrolPoint(startPathDist, slot.m_profile.m_fAltOffset, nodeHint);
		int32 frontHint = nodeHint;
		CVector aheadPos = SamplePatrolPoint(startPathDist + 30.0f, slot.m_profile.m_fAltOffset, frontHint);
		fwd = aheadPos - spawnPos;
		if(fwd.MagnitudeSqr() > 0.001f)
			fwd.Normalise();
		else
			fwd = CVector(0.0f, 1.0f, 0.0f);
	}

	CVector right = CrossProduct(fwd, CVector(0.0f, 0.0f, 1.0f));
	if(right.MagnitudeSqr() > 0.001f)
		right.Normalise();
	else
		right = CVector(1.0f, 0.0f, 0.0f);
	CVector up = CrossProduct(right, fwd);
	up.Normalise();

	CVehicle *pVeh = nil;
	CVector moveFwd = fwd;
	bool bHideFixedWingGear = false;
	if(VehicleConfig::IsWaterPlane(vehModel)){
		CBoat *pBoat = new CBoat(vehModel, MISSION_VEHICLE);
		if(!pBoat)
			return false;
		pBoat->m_fMovingSpeed = 0.25f;
		pBoat->bBoatInWater = false;
		pBoat->bPropellerInWater = false;
		pBoat->bTouchingWater = false;
		pBoat->m_bIsAnchored = false;
		pVeh = pBoat;
	}else if(bIsFighterJet || (bIsRoutePatrol && CModelInfo::IsCarModel(vehModel))){
		CAutomobile *pAuto = new CAutomobile(vehModel, MISSION_VEHICLE);
		if(!pAuto)
			return false;
		pAuto->m_nDoorLock = CARLOCK_LOCKED;
		if(ShouldHideAiLandingGear(pAuto)){
			HideAiAircraftLandingGear(pAuto);
			bHideFixedWingGear = true;
		}
		if(pAuto->IsRealHeli()){
			pAuto->m_aWheelSpeed[1] = 0.22f;
			if(spawnPos.z > 220.0f){
				spawnPos.z = 220.0f;
				if(moveFwd.z > 0.0f){
					moveFwd.z = 0.0f;
					if(moveFwd.MagnitudeSqr() > 0.001f)
						moveFwd.Normalise();
				}
			}
			fwd.z -= 0.20f;
			if(fwd.MagnitudeSqr() > 0.001f)
				fwd.Normalise();
			right = CrossProduct(fwd, CVector(0.0f, 0.0f, 1.0f));
			if(right.MagnitudeSqr() > 0.001f) right.Normalise(); else right = CVector(1.0f, 0.0f, 0.0f);
			up = CrossProduct(right, fwd);
			up.Normalise();
		}
		else{
			CVehicle::SetAceCombatThrottle(pAuto, bIsFighterJet ? 0.92f : 0.85f);
		}
		pVeh = pAuto;
	}else{
		return false;
	}

	pVeh->GetMatrix().GetRight() = right;
	pVeh->GetMatrix().GetForward() = fwd;
	pVeh->GetMatrix().GetUp() = up;
	pVeh->GetMatrix().GetPosition() = spawnPos;
	pVeh->SetStatus(STATUS_PHYSICS);
	pVeh->bIsLocked = true;
	pVeh->bEngineOn = true;
	pVeh->bUsesCollision = true;
	pVeh->bCanBeDamaged = true;
	pVeh->bIsInSafePosition = true;
	pVeh->m_fHealth = slot.m_profile.m_fMaxHealth;
	float spawnMps = bIsFighterJet
		? GetFighterDifficultyTuning(slot.m_profile.m_eAiDifficulty).interceptMps
		: (slot.m_profile.m_fCruiseSpeedKmh / 3.6f);
#ifdef AIR_VIGILANTE_MISSION
	if(formingLead)
		spawnMps = formingLead->m_fCurrentMps;
#endif
	float speedUnits = spawnMps / 50.0f;
	pVeh->m_vecMoveSpeed = moveFwd * speedUnits;
	pVeh->m_vecTurnSpeed = CVector(0.0f, 0.0f, 0.0f);
	pVeh->SetIsStatic(false);
	pVeh->GetMatrix().UpdateRW();
	pVeh->UpdateRwFrame();
	CWorld::Add(pVeh);
	// Note: CVehicle::CVehicle(MISSION_VEHICLE) already incremented NumMissionCars once.

	ePedType pedTypeToSpawn = (ePedType)slot.m_profile.m_nPilotPedType;
	int32 addPedArg = pilotModel;
	if(pedTypeToSpawn == PEDTYPE_COP){
		if(pilotModel == MI_ARMY)
			addPedArg = COP_ARMY;
		else
			pedTypeToSpawn = PEDTYPE_CIVMALE;
	}

	CPed *pPilot = CPopulation::AddPed(pedTypeToSpawn, addPedArg, spawnPos, 0);
	if(!pPilot){
		CWorld::Remove(pVeh);
		delete pVeh;
		return false;
	}
	{
		pPilot->CharCreatedBy = MISSION_CHAR;
		pPilot->bUsesCollision = false;
		if(pPilot->GetWeapon()->m_eWeaponType != WEAPONTYPE_UNARMED){
			pPilot->RemoveWeaponModel(CWeaponInfo::GetWeaponInfo(pPilot->GetWeapon()->m_eWeaponType)->m_nModelId);
		}
		pPilot->ClearWeapons();
		pPilot->AddInCarAnims(pVeh, true);
		pVeh->SetDriver(pPilot);
		pPilot->m_pMyVehicle = pVeh;
		pPilot->m_pMyVehicle->RegisterReference((CEntity**)&pPilot->m_pMyVehicle);
		pPilot->bInVehicle = true;
		pPilot->SetPedState(PED_DRIVING);
		pPilot->SetPedPositionInCar();
		pPilot->GetMatrix().UpdateRW();
		pPilot->UpdateRwFrame();
		pPilot->RemoveAndAdd();
		pPilot->bIsInSafePosition = true;
	}

	SetAirUnitEntityRef(slot.m_pVehicle, pVeh);
	SetAirUnitEntityRef(slot.m_pPilot, pPilot);
	slot.m_nSavedVehRef = CPools::GetVehicleRef(pVeh);
	slot.m_nSavedPilotRef = CPools::GetPedRef(pPilot);
	slot.m_pGearHiddenRwObj = bHideFixedWingGear ? pVeh->m_rwObject : nil;
	slot.m_fPathDist = startPathDist;
	slot.m_nCurPathNode = nodeHint;
	slot.m_fCurrentBank = 0.0f;
	slot.m_fCurrentMps = spawnMps;
	slot.m_fBurnPitchOffset = 0.0f;
	slot.m_nWreckTimeMs = 0;
	slot.m_nRespawnReadyMs = 0;
	slot.m_bPilotLost = false;
	slot.m_bRouteCompleted = false;
	uint32 nowSpawnMs = CTimer::GetTimeInMilliseconds();
	slot.m_eTactic = AI_TAC_INTERCEPT;
#ifdef AIR_VIGILANTE_MISSION
	if(formingLead)
		slot.m_eTactic = AI_TAC_ESCORT;
#endif
	slot.m_nTacticEndMs = nowSpawnMs + 2500;
	slot.m_nExtendHardEndMs = 0;
	slot.m_fLockOnPlayerSec = 0.0f;
	uint32 initBackoff = (uint32)Min(5000, Max(0, 5000 - slot.m_nWingIndex * 1500));
	slot.m_nLastMissileFireMs = (nowSpawnMs > initBackoff) ? (nowSpawnMs - initBackoff) : 1u;
	slot.m_nLastFlareMs = 0;
	slot.m_nEvadeSign = ((slot.m_nWingIndex & 1) == 0) ? 1 : -1;
	slot.m_bEventForceDisengage = false;
	slot.m_eState = AIRSLOT_ACTIVE;
	return true;
}

CAirUnitSlot *
CAirUnitMgr::FindSlotByVehicle(const CVehicle *pVeh)
{
	if(!pVeh)
		return nil;
	for(int32 i = 0; i < MAX_AIR_UNITS; i++){
		CAirUnitSlot &slot = s_aSlots[i];
		if(slot.m_bConfigured && slot.m_pVehicle == pVeh && ResolveAirUnitVehicle(slot) == pVeh)
			return &slot;
	}
	return nil;
}

void
CAirUnitMgr::Init(void)
{
	if(s_bInitialised)
		Shutdown();

	s_bWantedDogfightEnabled = true;
	s_bAmbientPatrolEnabled = true;
	s_bRouteTrafficEnabled = false;
	ConfigureDefaultSlots(s_aSlots);
	for(int32 i = 0; i < MAX_AIR_UNITS; i++)
		ResetSlotRuntime(s_aSlots[i]);
	EnsurePatrolPathLoaded();
	EnsureCorridorsLoaded();
	s_nAirborneQualifiedMs = 0;
	s_nLastFixedWingActiveMs = 0;
	s_bScrambleEngaged = false;
	s_bWaveCooldownSynced = false;
	s_nLastGlobalEnemyMslMs = 0;
	s_nSharedPairAnchorMs = 0;
	ResetGuardCommsState(false);
	s_bInitialised = true;
}

void
CAirUnitMgr::SetWantedDogfightEnabled(bool bEnabled)
{
	s_bWantedDogfightEnabled = bEnabled;
}

bool
CAirUnitMgr::IsWantedDogfightEnabled(void)
{
	return s_bWantedDogfightEnabled;
}

void
CAirUnitMgr::SetAmbientPatrolEnabled(bool bEnabled)
{
	s_bAmbientPatrolEnabled = bEnabled;
	if(!s_bInitialised)
		return;
	for(int32 i = 0; i < MAX_AIR_UNITS; i++){
		CAirUnitSlot &slot = s_aSlots[i];
		if(!slot.m_bConfigured || slot.m_profile.m_eRole != AIRUNIT_ROLE_AMBIENT_PATROL)
			continue;
		if(bEnabled){
			if(slot.m_eState == AIRSLOT_EMPTY)
				slot.m_eState = AIRSLOT_REQUESTING;
		}else{
			if(slot.m_eState == AIRSLOT_REQUESTING || slot.m_eState == AIRSLOT_COOLDOWN){
				slot.m_eState = AIRSLOT_EMPTY;
				slot.m_nRespawnReadyMs = 0;
			}
		}
	}
}

bool
CAirUnitMgr::IsAmbientPatrolEnabled(void)
{
	return s_bAmbientPatrolEnabled;
}

void
CAirUnitMgr::SetRouteTrafficEnabled(bool bEnabled)
{
	s_bRouteTrafficEnabled = bEnabled;
	if(!s_bInitialised)
		return;
	for(int32 i = 0; i < AIR_EVENT_SLOT_BEGIN; i++){
		CAirUnitSlot &slot = s_aSlots[i];
		if(!slot.m_bConfigured || slot.m_profile.m_eRole != AIRUNIT_ROLE_ROUTE_PATROL)
			continue;
		if(bEnabled){
			if(slot.m_eState == AIRSLOT_EMPTY)
				slot.m_eState = AIRSLOT_REQUESTING;
		}else{
			if(slot.m_eState == AIRSLOT_REQUESTING || slot.m_eState == AIRSLOT_COOLDOWN){
				slot.m_eState = AIRSLOT_EMPTY;
				slot.m_nRespawnReadyMs = 0;
			}
		}
	}
}

bool
CAirUnitMgr::IsRouteTrafficEnabled(void)
{
	return s_bRouteTrafficEnabled;
}

int32
CAirUnitMgr::SpawnRouteUnit(int32 corridorId, int32 vehModelId, float cruiseSpeedKmh,
	float altOffset, bool bReverse, float entryDist, bool bNoRespawn, bool bDespawnOnEnd,
	float maxHealth, float expDamageScale, const char *szHudTag, int32 pilotModelId, uint32 respawnMs)
{
	if(!s_bInitialised || !IsAirUnitVehicleModel(vehModelId, true) || !IsAirUnitPilotModel(pilotModelId) ||
	   !std::isfinite(entryDist))
		return -1;
	if(!IsCorridorLoaded(corridorId))
		return -1;

	for(int32 s = AIR_EVENT_SLOT_BEGIN; s < MAX_AIR_UNITS; s++){
		CAirUnitSlot &slot = s_aSlots[s];
		if(slot.m_bConfigured || slot.m_eState != AIRSLOT_EMPTY)
			continue;
		ConfigureRouteUnit(slot, AIRUNIT_ROLE_ROUTE_PATROL, corridorId, vehModelId, cruiseSpeedKmh,
			altOffset, bReverse, entryDist, bNoRespawn, bDespawnOnEnd, maxHealth, expDamageScale,
			szHudTag, pilotModelId, respawnMs);
		return s;
	}
	return -1;
}

void
CAirUnitMgr::ConfigureRouteUnit(CAirUnitSlot &slot, eAirUnitRole role, int32 corridorId,
	int32 vehModelId, float cruiseSpeedKmh, float altOffset, bool reverse, float entryDist,
	bool noRespawn, bool despawnOnEnd, float maxHealth, float expDamageScale,
	const char *hudTag, int32 pilotModelId, uint32 respawnMs)
{
	slot.m_bConfigured = true;
	slot.m_profile.m_eRole = role;
	slot.m_profile.m_eAiDifficulty = AI_DIFF_NORMAL;
	slot.m_profile.m_nVehModelId = vehModelId;
	slot.m_profile.m_nPilotModelId = pilotModelId;
	slot.m_profile.m_nPilotPedType = PEDTYPE_CIVMALE;
	slot.m_profile.m_fMaxHealth = Max(100.0f, maxHealth);
	slot.m_profile.m_fExplosionDamageScale = Max(0.05f, expDamageScale);
	slot.m_profile.m_fCruiseSpeedKmh = Max(40.0f, cruiseSpeedKmh);
	slot.m_profile.m_fAltOffset = altOffset;
	slot.m_profile.m_nRespawnMs = respawnMs;
	slot.m_profile.m_bNoRespawn = noRespawn;
	slot.m_profile.m_nCorridorId = corridorId;
	slot.m_profile.m_bCorridorReverse = reverse;
	slot.m_profile.m_bDespawnOnRouteEnd = despawnOnEnd;
	slot.m_profile.m_fEntryPathDist = entryDist;
	SetProfileHudTag(slot.m_profile, hudTag ? hudTag : "TGT");
	slot.m_nWingIndex = 0;
	ResetSlotRuntime(slot);
	slot.m_eState = AIRSLOT_REQUESTING;
}

#ifdef AIR_VIGILANTE_MISSION
AirVig::Routes
CAirUnitMgr::GetVigilanteRoutes()
{
	static_assert(AirVig::CorridorCount == NUM_AIR_CORRIDORS, "Vigilante corridor IDs must match AirUnitMgr");
	static_assert(AirVig::L1Routes == ((1u << AIR_CORRIDOR_R7_CENTRAL_BAY_LOW) |
		(1u << AIR_CORRIDOR_R8_EAST_BEACH_LOW) | (1u << AIR_CORRIDOR_R9_ORBIT_AIRPORT_WEST)),
		"L1 corridor mask must match AirUnitMgr");
	static_assert(AirVig::L5Routes == ((1u << AIR_CORRIDOR_R1_SE_AIRPORT) |
		(1u << AIR_CORRIDOR_R2_N_TO_S_EASTBAY) | (1u << AIR_CORRIDOR_R4_W_BAXTER_COAST)),
		"L5 corridor mask must match AirUnitMgr");
	EnsureCorridorsLoaded();
	AirVig::Routes routes{};
	for(int i = 0; i < NUM_AIR_CORRIDORS; ++i){
		if(IsCorridorLoaded(i))
			routes[i] = &s_aCorridors[i].vigilanteRoute;
	}
	return routes;
}

AirVig::FreeSlots
CAirUnitMgr::GetFreeVigilanteSlots()
{
	static_assert(AirVig::FirstSlot == AIR_EVENT_SLOT_BEGIN &&
		AirVig::FirstSlot + AirVig::SlotCount == MAX_AIR_UNITS, "Vigilante slot bounds must match AirUnitMgr");
	AirVig::FreeSlots free{};
	if(s_bInitialised){
		for(int i = 0; i < AirVig::SlotCount; ++i){
			const CAirUnitSlot &slot = s_aSlots[AirVig::FirstSlot + i];
			free[i] = !slot.m_bConfigured && slot.m_eState == AIRSLOT_EMPTY;
		}
	}
	return free;
}

static bool IsVigilanteKeyInRange(AirVig::Key key)
{
	return key.generation != 0 && key.slot >= AIR_EVENT_SLOT_BEGIN && key.slot < MAX_AIR_UNITS;
}

struct VigilanteAircraft {
	int32 model;
	const char *tag;
};

static const VigilanteAircraft kVigilanteAircraft[] = {
	{MI_DODO, "DODO"}, {MI_SKIMMER, "SKIMMER"}, {MI_MAVERICK, "MAV"}, {MI_SEASPAR, "SEASPAR"},
	{MI_SHAMAL, "SHAMAL"}, {MI_SU25, "SU-25"}, {MI_HUNTER, "HUNTER"},
	{MI_FIGHTER, "F-16C"}, {MI_F18, "F/A-18"}, {MI_MIG29, "MIG-29"}, {MI_SU27, "SU-27"}, {MI_F15E, "F-15E"},
};
static_assert(ARRAY_SIZE(kVigilanteAircraft) == static_cast<size_t>(AirVig::Model::F15E) + 1,
	"Every Vigilante model must have an engine mapping");

int32
CAirUnitMgr::VigilanteModelId(AirVig::Model model)
{
	return kVigilanteAircraft[static_cast<int>(model)].model;
}

bool
CAirUnitMgr::RequestVigilanteUnit(AirVig::Key key, const AirVig::Unit &unit, const AirVig::Entry &entry,
	AirVig::Key lead, int wingIndex)
{
	const auto &aircraft = kVigilanteAircraft[static_cast<int>(unit.model)];
	const bool corridor = unit.role == AirVig::Role::Corridor;
	const bool escort = unit.role == AirVig::Role::Escort;
	if(!s_bInitialised || !IsVigilanteKeyInRange(key) ||
		(corridor && !IsCorridorLoaded(entry.corridor)) || (escort && !FindVigilanteSlot(lead)) ||
		!IsAirUnitVehicleModel(aircraft.model, corridor) || !IsAirUnitPilotModel(MI_MALE01))
		return false;
	CAirUnitSlot &slot = s_aSlots[key.slot];
	if(slot.m_bConfigured || slot.m_eState != AIRSLOT_EMPTY)
		return false;
	const eAirUnitRole role = corridor ? AIRUNIT_ROLE_EVENT_CORRIDOR :
		(escort ? AIRUNIT_ROLE_EVENT_ESCORT : AIRUNIT_ROLE_EVENT_INTERCEPT);
	ConfigureRouteUnit(slot, role, entry.corridor, aircraft.model, unit.speedKmh, unit.altitudeOffset,
		entry.reverse, entry.distance, true, false, unit.health, unit.explosionScale, aircraft.tag, MI_MALE01, 0);
	slot.m_profile.m_eAiDifficulty = unit.grade == AirVig::Grade::Ace ? AI_DIFF_ACE :
		(unit.grade == AirVig::Grade::Hard ? AI_DIFF_HARD : AI_DIFF_NORMAL);
	slot.m_nWingIndex = wingIndex;
	slot.m_vigilanteKey = key;
	slot.m_vigilanteLead = lead;
	slot.m_vigilanteArmedHeli = unit.armedHeli;
	slot.m_bVigilanteDefeated = false;
	slot.m_bVigilantePilotClaimed = false;
	slot.m_vigilanteLastBurstMs = 0;
	return true;
}

const CAirUnitSlot *
CAirUnitMgr::FindVigilanteSlot(AirVig::Key key)
{
	if(!s_bInitialised || !IsVigilanteKeyInRange(key))
		return nil;
	const CAirUnitSlot &slot = s_aSlots[key.slot];
	return slot.m_bConfigured && IsVigilanteRole(slot.m_profile.m_eRole) && slot.m_vigilanteKey == key ? &slot : nil;
}

CVehicle *
CAirUnitMgr::GetVigilanteVehicle(AirVig::Key key)
{
	const CAirUnitSlot *slot = FindVigilanteSlot(key);
	if(!slot || slot->m_eState != AIRSLOT_ACTIVE || slot->m_bPilotLost)
		return nil;
	CVehicle *vehicle = ResolveAirUnitVehicle(*slot);
	if(VigilanteDefeated(*slot, vehicle))
		return nil;
	return vehicle && vehicle == slot->m_pVehicle && vehicle->GetStatus() != STATUS_WRECKED ? vehicle : nil;
}

bool
CAirUnitMgr::IsVigilanteVehicle(const CVehicle *vehicle)
{
	const CAirUnitSlot *slot = FindSlotByVehicle(vehicle);
	return slot && IsVigilanteRole(slot->m_profile.m_eRole);
}

bool
CAirUnitMgr::IsVigilanteCorridorVehicle(const CVehicle *vehicle)
{
	const CAirUnitSlot *slot = FindSlotByVehicle(vehicle);
	return slot && slot->m_profile.m_eRole == AIRUNIT_ROLE_EVENT_CORRIDOR;
}

bool
CAirUnitMgr::IsVigilanteExplosionSource(const CEntity *source)
{
	if(!source || !CAirVigilanteMgr::IsActive())
		return false;
	for(int32 i = AIR_EVENT_SLOT_BEGIN; i < MAX_AIR_UNITS; ++i){
		const CAirUnitSlot &slot = s_aSlots[i];
		if(!slot.m_bConfigured || !IsVigilanteRole(slot.m_profile.m_eRole))
			continue;
		if(source == slot.m_pVehicle && source == ResolveAirUnitVehicle(slot))
			return true;
		if(source == slot.m_pPilot && source == ResolveAirUnitPilot(slot))
			return true;
	}
	return false;
}

void
CAirUnitMgr::ReleaseVigilanteSlot(AirVig::Key key)
{
	if(!FindVigilanteSlot(key))
		return;
	CAirUnitSlot &slot = s_aSlots[key.slot];
	CleanupSlotEntities(slot);
	slot.m_bConfigured = false;
	slot.m_profile.m_eRole = AIRUNIT_ROLE_NONE;
	slot.m_vigilanteKey = {};
	slot.m_vigilanteLead = {};
	ResetSlotRuntime(slot);
}
#endif

void
CAirUnitMgr::ClearRouteUnits(bool bImmediate)
{
	if(!s_bInitialised)
		return;
	for(int32 s = AIR_EVENT_SLOT_BEGIN; s < MAX_AIR_UNITS; s++){
		CAirUnitSlot &slot = s_aSlots[s];
		if(!slot.m_bConfigured || slot.m_profile.m_eRole != AIRUNIT_ROLE_ROUTE_PATROL)
			continue;
		if(bImmediate || slot.m_eState != AIRSLOT_ACTIVE){
			CleanupSlotEntities(slot);
			slot.m_bConfigured = false;
			slot.m_eState = AIRSLOT_EMPTY;
			slot.m_nRespawnReadyMs = 0;
			slot.m_bPendingDespawn = false;
			slot.m_bRouteCompleted = false;
		}else{
			slot.m_profile.m_bNoRespawn = true;
			slot.m_bPendingDespawn = true;
		}
	}
}

int32
CAirUnitMgr::GetActiveRouteUnitCount(void)
{
	if(!s_bInitialised)
		return 0;
	int32 count = 0;
	for(int32 s = AIR_EVENT_SLOT_BEGIN; s < MAX_AIR_UNITS; s++){
		const CAirUnitSlot &slot = s_aSlots[s];
		if(slot.m_bConfigured && slot.m_profile.m_eRole == AIRUNIT_ROLE_ROUTE_PATROL &&
		   (slot.m_eState == AIRSLOT_REQUESTING || slot.m_eState == AIRSLOT_ACTIVE))
			count++;
	}
	return count;
}

bool
CAirUnitMgr::IsSlotRouteCompleted(int32 slotIdx)
{
	if(!s_bInitialised || slotIdx < 0 || slotIdx >= MAX_AIR_UNITS)
		return false;
	return s_aSlots[slotIdx].m_bConfigured && s_aSlots[slotIdx].m_bRouteCompleted;
}

CVehicle *
CAirUnitMgr::GetSlotVehicle(int32 slotIdx)
{
	if(!s_bInitialised || slotIdx < 0 || slotIdx >= MAX_AIR_UNITS)
		return nil;
	const CAirUnitSlot &slot = s_aSlots[slotIdx];
	if(!slot.m_bConfigured || (slot.m_eState != AIRSLOT_ACTIVE && slot.m_eState != AIRSLOT_WRECKED))
		return nil;
	if(!slot.m_pVehicle || !IsVehiclePointerValid(slot.m_pVehicle))
		return nil;
	return slot.m_pVehicle;
}

int32
CAirUnitMgr::SpawnEventFighter(int32 vehModelId, eFighterAiDifficulty diff, int32 wingIdx,
	bool bNoRespawn, float maxHealth, float expDamageScale,
	const char *szHudTag, int32 pilotModelId, uint32 respawnMs,
	const CVector *pSpawnPos, const CVector *pSpawnFwd)
{
	if(!s_bInitialised || !IsAirUnitVehicleModel(vehModelId, false) || !IsAirUnitPilotModel(pilotModelId))
		return -1;
	for(int32 s = AIR_EVENT_SLOT_BEGIN; s < MAX_AIR_UNITS; s++){
		CAirUnitSlot &slot = s_aSlots[s];
		if(slot.m_bConfigured || slot.m_eState != AIRSLOT_EMPTY)
			continue;
		slot.m_bConfigured = true;
		slot.m_profile.m_eRole = AIRUNIT_ROLE_EVENT_FIGHTER;
		slot.m_profile.m_eAiDifficulty = diff;
		slot.m_profile.m_nVehModelId = vehModelId;
		slot.m_profile.m_nPilotModelId = pilotModelId;
		slot.m_profile.m_nPilotPedType = PEDTYPE_CIVMALE;
		slot.m_profile.m_fMaxHealth = Max(100.0f, maxHealth);
		slot.m_profile.m_fExplosionDamageScale = Max(0.05f, expDamageScale);
		slot.m_profile.m_fCruiseSpeedKmh = 390.0f;
		slot.m_profile.m_fAltOffset = 320.0f;
		slot.m_profile.m_nRespawnMs = respawnMs;
		slot.m_profile.m_bNoRespawn = bNoRespawn;
		SetProfileHudTag(slot.m_profile, szHudTag ? szHudTag : "FTR");
		slot.m_nWingIndex = Max(0, wingIdx);
		ResetSlotRuntime(slot);
		if(pSpawnPos){
			slot.m_bHasCustomSpawn = true;
			slot.m_vecCustomSpawnPos = *pSpawnPos;
			slot.m_vecCustomSpawnFwd = pSpawnFwd ? *pSpawnFwd : CVector(0.0f, 0.0f, 0.0f);
		}
		slot.m_eState = AIRSLOT_REQUESTING;
		return s;
	}
	return -1;
}

void
CAirUnitMgr::ClearEventFighters(bool bImmediate)
{
	if(!s_bInitialised)
		return;
	uint32 nowMs = CTimer::GetTimeInMilliseconds();
	for(int32 s = AIR_EVENT_SLOT_BEGIN; s < MAX_AIR_UNITS; s++){
		CAirUnitSlot &slot = s_aSlots[s];
		if(!slot.m_bConfigured || slot.m_profile.m_eRole != AIRUNIT_ROLE_EVENT_FIGHTER)
			continue;
		if(bImmediate || slot.m_eState != AIRSLOT_ACTIVE){
			CleanupSlotEntities(slot);
			slot.m_bConfigured = false;
			slot.m_eState = AIRSLOT_EMPTY;
			slot.m_nRespawnReadyMs = 0;
			slot.m_bEventForceDisengage = false;
		}else if(!slot.m_bEventForceDisengage){
			slot.m_profile.m_bNoRespawn = true;
			slot.m_bEventForceDisengage = true;
			slot.m_eTactic = AI_TAC_DISENGAGE;
			slot.m_nTacticEndMs = nowMs + 16000;
			slot.m_fLockOnPlayerSec = 0.0f;
		}
	}
}

int32
CAirUnitMgr::GetActiveEventFighterCount(void)
{
	if(!s_bInitialised)
		return 0;
	int32 count = 0;
	for(int32 s = AIR_EVENT_SLOT_BEGIN; s < MAX_AIR_UNITS; s++){
		const CAirUnitSlot &slot = s_aSlots[s];
		if(slot.m_bConfigured && slot.m_profile.m_eRole == AIRUNIT_ROLE_EVENT_FIGHTER &&
		   (slot.m_eState == AIRSLOT_REQUESTING || slot.m_eState == AIRSLOT_ACTIVE))
			count++;
	}
	return count;
}

void
CAirUnitMgr::Shutdown(void)
{
#ifdef AIR_VIGILANTE_MISSION
	CAirVigilanteMgr::Shutdown();
#endif
	ResetGuardCommsState(true);
	for(int32 i = 0; i < MAX_AIR_UNITS; i++){
		CleanupSlotEntities(s_aSlots[i]);
		s_aSlots[i].m_bConfigured = false;
		s_aSlots[i].m_eState = AIRSLOT_EMPTY;
	}
	FreePatrolPath();
	FreeCorridors();
	s_bInitialised = false;
}

#ifdef GTA_REPLAY
static bool
IsSpawnedAirUnitSlot(const CAirUnitSlot &slot)
{
	return slot.m_bConfigured && (slot.m_eState == AIRSLOT_ACTIVE || slot.m_eState == AIRSLOT_WRECKED);
}

template<typename T>
static void
RestoreAirUnitEntityRef(T *&slotPtr, T *pEntity)
{
	// The restored pool can already contain a reference for this field at the same address.
	slotPtr = nil;
	if(pEntity)
		pEntity->CleanUpOldReference((CEntity**)&slotPtr);
	SetAirUnitEntityRef(slotPtr, pEntity);
}

void
CAirUnitMgr::SaveForReplay(void)
{
	if(!s_bInitialised)
		return;

	for(int32 i = 0; i < MAX_AIR_UNITS; i++){
		CAirUnitSlot &slot = s_aSlots[i];
		if(!IsSpawnedAirUnitSlot(slot))
			continue;

		CVehicle *pVeh = ResolveAirUnitVehicle(slot);
		CPed *pPilot = ResolveAirUnitPilot(slot);
		slot.m_nSavedVehRef = pVeh && pVeh == slot.m_pVehicle ? CPools::GetVehicleRef(pVeh) : -1;
		slot.m_nSavedPilotRef = pPilot && pPilot == slot.m_pPilot ? CPools::GetPedRef(pPilot) : -1;
	}
}

void
CAirUnitMgr::RestoreAfterReplay(void)
{
	if(!s_bInitialised)
		return;

	for(int32 i = 0; i < MAX_AIR_UNITS; i++){
		CAirUnitSlot &slot = s_aSlots[i];
		if(!IsSpawnedAirUnitSlot(slot))
			continue;

		CVehicle *pVeh = ResolveAirUnitVehicle(slot);
		CPed *pPilot = ResolveAirUnitPilot(slot);
		RestoreAirUnitEntityRef(slot.m_pVehicle, pVeh);
		RestoreAirUnitEntityRef(slot.m_pPilot, pPilot);

		if(!pVeh)
			slot.m_nSavedVehRef = -1;
		if(!pPilot)
			slot.m_nSavedPilotRef = -1;

		slot.m_pGearHiddenRwObj = nil;
		if(pVeh && pVeh->IsCar() && pVeh->m_rwObject && ShouldHideAiLandingGear((CAutomobile*)pVeh)){
			HideAiAircraftLandingGear((CAutomobile*)pVeh);
			slot.m_pGearHiddenRwObj = pVeh->m_rwObject;
		}
	}
}
#endif

void
CAirUnitMgr::Update(void)
{
	if(!s_bInitialised || CReplay::IsPlayingBack())
		return;

	uint32 now = CTimer::GetTimeInMilliseconds();
	float dtSec = CTimer::GetTimeStepInSeconds();
	UpdateWantedF18Director(s_aSlots, now, dtSec);

	for(int32 i = 0; i < MAX_AIR_UNITS; i++){
		CAirUnitSlot &slot = s_aSlots[i];
		if(!slot.m_bConfigured)
			continue;

#ifdef AIR_VIGILANTE_MISSION
		const bool vigilante = IsVigilanteRole(slot.m_profile.m_eRole);
		const bool backgroundHeld = i <= 2 && CAirVigilanteMgr::IsActive() &&
			(slot.m_profile.m_eRole == AIRUNIT_ROLE_AMBIENT_PATROL || slot.m_profile.m_eRole == AIRUNIT_ROLE_WANTED_FIGHTER);
		if(backgroundHeld && (slot.m_eState == AIRSLOT_REQUESTING || slot.m_eState == AIRSLOT_COOLDOWN))
			continue;
#endif
		switch(slot.m_eState){
		case AIRSLOT_REQUESTING:
#ifdef AIR_VIGILANTE_MISSION
			if(SpawnSlotUnit(slot) && vigilante)
				CAirVigilanteMgr::Report(slot.m_vigilanteKey, AirVig::Signal::Spawned);
#else
			SpawnSlotUnit(slot);
#endif
			break;

		case AIRSLOT_ACTIVE: {
			if(slot.m_bPendingDespawn){
#ifdef AIR_VIGILANTE_MISSION
				if(vigilante){
					CAirVigilanteMgr::Report(slot.m_vigilanteKey, AirVig::Signal::Lost);
					break;
				}
#endif
				CleanupSlotEntities(slot);
				bool bShouldRetire = (slot.m_profile.m_bNoRespawn || slot.m_bEventForceDisengage);
				slot.m_bEventForceDisengage = false;
				slot.m_bPendingDespawn = false;
				slot.m_bRouteCompleted = false;
				if(bShouldRetire){
					slot.m_bConfigured = false;
					slot.m_eState = AIRSLOT_EMPTY;
				}else{
					slot.m_eState = AIRSLOT_COOLDOWN;
					slot.m_nRespawnReadyMs = now + slot.m_profile.m_nRespawnMs;
				}
				break;
			}
			if(!slot.m_pVehicle || ResolveAirUnitVehicle(slot) != slot.m_pVehicle){
#ifdef AIR_VIGILANTE_MISSION
				if(vigilante)
					CAirVigilanteMgr::Report(slot.m_vigilanteKey, AirVig::Signal::Lost);
#endif
				CleanupSlotEntities(slot);
				slot.m_eState = AIRSLOT_COOLDOWN;
				slot.m_nRespawnReadyMs = now + slot.m_profile.m_nRespawnMs;
				break;
			}

			CVehicle *pVeh = slot.m_pVehicle;
			// If player hijacked this unit, detach from slot and schedule respawn
			if(pVeh->GetStatus() == STATUS_PLAYER || pVeh == FindPlayerVehicle()){
#ifdef AIR_VIGILANTE_MISSION
				if(vigilante)
					CAirVigilanteMgr::Report(slot.m_vigilanteKey, AirVig::Signal::Lost);
#endif
				if(pVeh->VehicleCreatedBy == MISSION_VEHICLE){
					// Move the vehicle between CCarCtrl buckets: it leaves the
					// mission count now, and its future destructor will decrement
					// the random count instead (spawn incremented the mission
					// count once, so the ledger stays balanced).
					CCarCtrl::UpdateCarCount(pVeh, true);
					pVeh->VehicleCreatedBy = RANDOM_VEHICLE;
					CCarCtrl::UpdateCarCount(pVeh, false);
					pVeh->bIsLocked = false;
				}
				CPed *pPilot = ResolveAirUnitPilot(slot);
				if(pPilot && pPilot == slot.m_pPilot){
					if(pPilot->CharCreatedBy == MISSION_CHAR)
						pPilot->CharCreatedBy = RANDOM_CHAR;
					SetAirUnitEntityRef(slot.m_pPilot, (CPed*)nil);
				}else{
					slot.m_pPilot = nil;
				}
				SetAirUnitEntityRef(slot.m_pVehicle, (CVehicle*)nil);
				slot.m_nSavedVehRef = -1;
				slot.m_nSavedPilotRef = -1;
				slot.m_pGearHiddenRwObj = nil;
				slot.m_eState = AIRSLOT_COOLDOWN;
				slot.m_nRespawnReadyMs = now + slot.m_profile.m_nRespawnMs;
				break;
			}

			// Keep unit in moving list so ProcessControl runs continuously even off-screen
			if(pVeh->GetIsStatic()){
				pVeh->SetIsStatic(false);
				pVeh->AddToMovingList();
			}

			// Detect pilot killed independently (e.g. sniper headshot)
#ifdef AIR_VIGILANTE_MISSION
			if(vigilante)
				ResolveVigilanteDefeat(slot, pVeh);
			if(vigilante && !slot.m_bPilotLost && pVeh->GetStatus() != STATUS_WRECKED){
				CPed *pilot = ResolveAirUnitPilot(slot);
				if(IsLethallyHitPilot(pilot)){
					slot.m_bPilotLost = true;
					pVeh->bEngineOn = false;
				}else if(!pilot || pVeh->pDriver != pilot){
					CAirVigilanteMgr::Report(slot.m_vigilanteKey, AirVig::Signal::Lost);
					break;
				}
			}
#endif
			if(!slot.m_bPilotLost){
				CPed *driver = pVeh->pDriver;
				if(!driver || !driver->IsPointerValid() ||
				   (IsFighterJetRole(slot.m_profile.m_eRole)
				        ? driver != ResolveAirUnitPilot(slot) || IsLethallyHitPilot(driver)
				        : driver->GetPedState() == PED_DEAD)){
					slot.m_fLockOnPlayerSec = 0.0f;
					slot.m_bPilotLost = true;
					pVeh->bEngineOn = false;
				}
			}

			// If ambient patrol or ambient corridor traffic disabled mid-flight, despawn cleanly once away from camera
			bool bAmbientDisabled = (slot.m_profile.m_eRole == AIRUNIT_ROLE_AMBIENT_PATROL && !s_bAmbientPatrolEnabled) ||
			                        (i < AIR_EVENT_SLOT_BEGIN && slot.m_profile.m_eRole == AIRUNIT_ROLE_ROUTE_PATROL && !s_bRouteTrafficEnabled);
			if(bAmbientDisabled
#ifdef AIR_VIGILANTE_MISSION
				&& !backgroundHeld
#endif
			){
				float camDistSq = (pVeh->GetPosition() - TheCamera.GetPosition()).MagnitudeSqr();
				if(!pVeh->GetIsOnScreen() || camDistSq > SQR(220.0f)){
					CleanupSlotEntities(slot);
					slot.m_eState = AIRSLOT_EMPTY;
					slot.m_nRespawnReadyMs = 0;
					break;
				}
			}

			// Detect vehicle blown up / wrecked, or pilot killed (unit ditched).
			// Both must leave ACTIVE: the unit is released to native falling/crashing
			// physics (ProcessManagedBoatFlight returns false on m_bPilotLost) and the
			// WRECKED flow below keeps it briefly, cleans it up and schedules a respawn.
			// Without this, a ditched unit stays ACTIVE forever and never respawns.
			if(pVeh->GetStatus() == STATUS_WRECKED || slot.m_bPilotLost){
#ifdef AIR_VIGILANTE_MISSION
				if(vigilante)
					CAirVigilanteMgr::Report(slot.m_vigilanteKey, AirVig::Signal::Destroyed);
#endif
				slot.m_eState = AIRSLOT_WRECKED;
				slot.m_nWreckTimeMs = now;
				slot.m_nRespawnReadyMs = now + slot.m_profile.m_nRespawnMs;
			}
			break;
		}

		case AIRSLOT_WRECKED: {
#ifdef AIR_VIGILANTE_MISSION
			if(vigilante)
				break; // Keep the generation and owner until this wave finishes.
#endif
			if(!slot.m_pVehicle || ResolveAirUnitVehicle(slot) != slot.m_pVehicle){
				CleanupSlotEntities(slot);
				slot.m_eState = AIRSLOT_COOLDOWN;
				break;
			}
			uint32 wreckElapsed = (now >= slot.m_nWreckTimeMs) ? (now - slot.m_nWreckTimeMs) : AIR_UNIT_WRECK_KEEP_MS;
			if(wreckElapsed >= AIR_UNIT_WRECK_KEEP_MS){
				float dSq = (slot.m_pVehicle->GetPosition() - TheCamera.GetPosition()).MagnitudeSqr();
				if(dSq > SQR(90.0f) || wreckElapsed >= AIR_UNIT_WRECK_KEEP_MS + 15000){
					CleanupSlotEntities(slot);
					slot.m_eState = AIRSLOT_COOLDOWN;
				}
			}
			break;
		}

		case AIRSLOT_COOLDOWN:
			if(slot.m_profile.m_bNoRespawn){
				CleanupSlotEntities(slot);
				slot.m_bConfigured = false;
				slot.m_eState = AIRSLOT_EMPTY;
				slot.m_nRespawnReadyMs = 0;
			}else if(slot.m_profile.m_eRole == AIRUNIT_ROLE_WANTED_FIGHTER && !s_bScrambleEngaged){
				slot.m_eState = AIRSLOT_EMPTY;
				slot.m_nRespawnReadyMs = 0;
			}else if(slot.m_profile.m_eRole == AIRUNIT_ROLE_AMBIENT_PATROL && !s_bAmbientPatrolEnabled){
				slot.m_eState = AIRSLOT_EMPTY;
				slot.m_nRespawnReadyMs = 0;
			}else if(i < AIR_EVENT_SLOT_BEGIN && slot.m_profile.m_eRole == AIRUNIT_ROLE_ROUTE_PATROL && !s_bRouteTrafficEnabled){
				slot.m_eState = AIRSLOT_EMPTY;
				slot.m_nRespawnReadyMs = 0;
			}else if(now >= slot.m_nRespawnReadyMs ||
			   (slot.m_nRespawnReadyMs > slot.m_profile.m_nRespawnMs &&
			    now < slot.m_nRespawnReadyMs - slot.m_profile.m_nRespawnMs)){
				slot.m_eState = AIRSLOT_REQUESTING;
			}
			break;

		default:
			break;
		}
	}
}

static void ApplyManagedFlightPose(CVehicle *pVeh, const CVector &position, const CVector &fwd,
	const CVector &moveSpeed, float bank)
{
	CVector baseRight = CrossProduct(fwd, CVector(0.0f, 0.0f, 1.0f));
	if(baseRight.MagnitudeSqr() > 0.001f)
		baseRight.Normalise();
	else
		baseRight = CVector(1.0f, 0.0f, 0.0f);
	CVector baseUp = CrossProduct(baseRight, fwd);
	baseUp.Normalise();
	CVector right = baseRight * Cos(bank) + baseUp * Sin(bank);
	right.Normalise();
	CVector up = CrossProduct(right, fwd);
	up.Normalise();

	pVeh->GetMatrix().GetRight() = right;
	pVeh->GetMatrix().GetForward() = fwd;
	pVeh->GetMatrix().GetUp() = up;
	pVeh->GetMatrix().GetPosition() = position;
	pVeh->m_vecMoveSpeed = moveSpeed;
	pVeh->m_vecTurnSpeed = CVector(0.0f, 0.0f, 0.0f);
	pVeh->bEngineOn = true;
	pVeh->bHasContacted = false;
	pVeh->bIsInSafePosition = true;
	pVeh->bWasPostponed = false;
	pVeh->bHasHitWall = false;
	pVeh->m_nCollisionRecords = 0;
	pVeh->bHasCollided = false;
	pVeh->m_nDamagePieceType = 0;
	pVeh->m_fDamageImpulse = 0.0f;
	pVeh->m_pDamageEntity = nil;

	pVeh->GetMatrix().UpdateRW();
	pVeh->UpdateRwFrame();
	pVeh->RemoveAndAdd();
	if(pVeh->pDriver && pVeh->pDriver->IsPointerValid()){
		pVeh->pDriver->SetPedPositionInCar();
		pVeh->pDriver->GetMatrix().UpdateRW();
		pVeh->pDriver->UpdateRwFrame();
		pVeh->pDriver->RemoveAndAdd();
		pVeh->pDriver->bIsInSafePosition = true;
	}
}

static bool
AdvanceCorridorKinematics(CAirUnitSlot &slot, CVehicle *pVeh, float dtSec, const CPlaneNode *nodes,
	int32 numNodes, float totalLen, bool bLoop, bool bReverse)
{
#ifdef AIR_VIGILANTE_MISSION
	if(slot.m_profile.m_eRole == AIRUNIT_ROLE_EVENT_CORRIDOR){
		if(CReplay::IsPlayingBack())
			return true;
		if(pVeh->GetStatus() == STATUS_PLAYER || pVeh == FindPlayerVehicle())
			return false;
		ResolveVigilanteDefeat(slot, pVeh);
		CPed *pilot = ResolveAirUnitPilot(slot);
		if(IsLethallyHitPilot(pilot)){
			slot.m_bPilotLost = true;
			pVeh->bEngineOn = false;
			return false;
		}
		if(!pilot || pVeh->pDriver != pilot)
			return true;
	}
#endif
	if(!nodes || numNodes < 2 || totalLen <= 1.0f)
		return false;

	float cruiseMps = slot.m_profile.m_fCruiseSpeedKmh / 3.6f;
	bool bBurning = (pVeh->m_fHealth < 250.0f);
	if(bBurning){
		cruiseMps *= 0.85f;
		slot.m_fBurnPitchOffset = Min(slot.m_fBurnPitchOffset + dtSec * 14.0f, 35.0f);
	}else{
		slot.m_fBurnPitchOffset = 0.0f;
	}

	slot.m_fPathDist += cruiseMps * dtSec;
	if(bLoop){
		slot.m_fPathDist = fmodf(slot.m_fPathDist, totalLen);
		if(slot.m_fPathDist < 0.0f)
			slot.m_fPathDist += totalLen;
	}

	float altOff = slot.m_profile.m_fAltOffset - slot.m_fBurnPitchOffset;
	CVector curPos, fwd, fwd2;
	bool bCompleted = false;
	SamplePathFrame(nodes, numNodes, totalLen, bLoop, slot.m_fPathDist, altOff, bReverse,
		slot.m_nCurPathNode, curPos, fwd, fwd2, &bCompleted);

	if(!bLoop && bCompleted){
		slot.m_bRouteCompleted = true;
#ifdef AIR_VIGILANTE_MISSION
		if(slot.m_profile.m_eRole == AIRUNIT_ROLE_EVENT_CORRIDOR){
			ResolveVigilanteDefeat(slot, pVeh);
			const bool heli = pVeh->IsCar() && pVeh->IsRealHeli();
			if(!VigilanteDefeated(slot, pVeh) && (!heli || pVeh->m_nBombTimer == 0))
				CAirVigilanteMgr::Report(slot.m_vigilanteKey, AirVig::Signal::Escaped);
			return true;
		}
#endif
		if(slot.m_profile.m_bDespawnOnRouteEnd){
			float camDistSq = (curPos - TheCamera.GetPosition()).MagnitudeSqr();
			if(!pVeh->GetIsOnScreen() || camDistSq > SQR(1400.0f) || slot.m_fPathDist > totalLen + 1500.0f){
				slot.m_bPendingDespawn = true;
				return true;
			}
		}
	}

	CVector moveFwd = fwd;
	bool bIsHeli = (pVeh->IsCar() && ((CAutomobile*)pVeh)->IsRealHeli());
	if(bIsHeli){
		if(curPos.z > 220.0f){
			curPos.z = 220.0f;
			if(moveFwd.z > 0.0f){
				moveFwd.z = 0.0f;
				if(moveFwd.MagnitudeSqr() > 0.001f)
					moveFwd.Normalise();
			}
		}
		fwd.z -= 0.20f;
		if(fwd.MagnitudeSqr() > 0.001f)
			fwd.Normalise();
	}

	if(bBurning){
		fwd.z -= 0.14f;
		if(fwd.MagnitudeSqr() > 0.001f)
			fwd.Normalise();
		moveFwd.z -= 0.14f;
		if(moveFwd.MagnitudeSqr() > 0.001f)
			moveFwd.Normalise();
	}

	CVector turnCross = CrossProduct(moveFwd, fwd2);
	float targetBank = Clamp(turnCross.z * 3.8f, -0.55f, 0.55f);
	if(bBurning){
		float wobble = Sin((float)(CTimer::GetTimeInMilliseconds() % 6283) * 0.005f) * 0.25f;
		targetBank += wobble;
	}
	float bankLerp = Min(1.0f, dtSec * 3.2f);
	slot.m_fCurrentBank += (targetBank - slot.m_fCurrentBank) * bankLerp;

	float speedGameUnits = cruiseMps / 50.0f;
	ApplyManagedFlightPose(pVeh, curPos, fwd, moveFwd * speedGameUnits, slot.m_fCurrentBank);
	slot.m_fCurrentMps = cruiseMps;
	return true;
}

static bool
AdvanceSlotCorridorFlight(CAirUnitSlot &slot, CVehicle *pVeh, float dtSec)
{
	if(IsCorridorRole(slot.m_profile.m_eRole)){
		int32 corId = slot.m_profile.m_nCorridorId;
		if(!CAirUnitMgr::IsCorridorLoaded(corId))
			return false;
		const CAirCorridorData &cor = s_aCorridors[corId];
		return AdvanceCorridorKinematics(slot, pVeh, dtSec,
			cor.pNodes, cor.nNodes, cor.fTotalLen, cor.bLoop, slot.m_profile.m_bCorridorReverse);
	}
	return AdvanceCorridorKinematics(slot, pVeh, dtSec,
		s_pLoopPathNodes, s_nLoopPathNodes, s_fLoopPathTotalLen, true, false);
}

#ifdef AIR_VIGILANTE_MISSION
static bool
VigilanteShotClear(CVehicle *heli, CEntity *expected, const CVector &from, const CVector &to)
{
	CColPoint point;
	CEntity *first = nil;
	CEntity *saved = CWorld::pIgnoreEntity;
	CWorld::pIgnoreEntity = heli;
	const bool hit = CWorld::ProcessLineOfSight(from, to, point, first,
		true, true, true, true, true, false, false, false);
	CWorld::pIgnoreEntity = saved;
	return !hit || first == expected;
}

static void ProcessVigilanteHeliFire(CAutomobile *heli, CAirUnitSlot &slot)
{
	if(VigilanteDefeated(slot, heli) || heli->m_nBombTimer != 0 || !heli->pDriver || heli->pDriver != ResolveAirUnitPilot(slot))
		return;
	const uint32 now = CTimer::GetTimeInMilliseconds();
	if(!slot.m_vigilanteArmedHeli || slot.m_bRouteCompleted || now - slot.m_vigilanteLastBurstMs < 320u)
		return;
	CPlayerPed *ped = FindPlayerPed();
	CVehicle *vehicle = FindPlayerVehicle();
	if(!ped || ped->DyingOrDead())
		return;
	const CVector muzzle = heli->GetPosition() + heli->GetForward() * 4.0f;
	const CVector target = vehicle ? vehicle->GetPosition() : ped->GetPosition();
	const CVector delta = target - muzzle;
	const float range = delta.Magnitude();
	if(range < 1.0f || range > 450.0f || DotProduct(delta, heli->GetForward()) < Cos(DEGTORAD(55.0f)) * range)
		return;
	CEntity *expected = vehicle ? static_cast<CEntity *>(vehicle) : static_cast<CEntity *>(ped);
	if(!VigilanteShotClear(heli, expected, muzzle, target))
		return;
	const CVector aim = target + CVector(CGeneral::GetRandomNumberInRange(-3.5f, 3.5f),
		CGeneral::GetRandomNumberInRange(-3.5f, 3.5f), CGeneral::GetRandomNumberInRange(-3.5f, 3.5f));
	CParticle::AddParticle(PARTICLE_HELI_ATTACK, muzzle, (aim - muzzle) * 0.15f);
	DMAudio.PlayOneShot(heli->m_audioEntityId, SOUND_WEAPON_SHOT_FIRED, 0.0f);
	slot.m_vigilanteLastBurstMs = now;
	if((aim - target).MagnitudeSqr() > SQR(vehicle ? 2.8f : 1.4f))
		return;
	if(!VigilanteShotClear(heli, expected, muzzle, aim))
		return;
	if(vehicle)
		vehicle->InflictDamage(heli, WEAPONTYPE_HELICANNON, 4.5f, aim);
	else
		ped->InflictDamage(heli, WEAPONTYPE_HELICANNON, 4.5f, PEDPIECE_TORSO, 0);
}
#endif

bool
CAirUnitMgr::ProcessManagedBoatFlight(CBoat *pBoat)
{
	if(!s_bInitialised || !pBoat)
		return false;

	CAirUnitSlot *pSlot = FindSlotByVehicle(pBoat);
	if(!pSlot || pSlot->m_eState != AIRSLOT_ACTIVE)
		return false;

	// If wrecked or pilot killed, release to native falling/crashing physics
	if(pBoat->GetStatus() == STATUS_WRECKED || pSlot->m_bPilotLost)
		return false;

	float dtSec = CTimer::GetTimeStepInSeconds();
	if(dtSec <= 0.0f)
		return true;

	if(!AdvanceSlotCorridorFlight(*pSlot, pBoat, dtSec))
		return false;
	if(pSlot->m_bPendingDespawn)
		return true;

	pBoat->m_fMovingSpeed = 0.25f;
	pBoat->m_fGasPedal = 1.0f;
	pBoat->m_fSteerAngle = Clamp(-pSlot->m_fCurrentBank * 0.7f, -0.5f, 0.5f);
	pBoat->bBoatInWater = false;
	pBoat->bPropellerInWater = false;
	pBoat->bIsInWater = false;
	return true;
}

static bool
ProcessManagedRouteAutomobileFlight(CAutomobile *pAuto, CAirUnitSlot &slot)
{
	if(pAuto->GetStatus() == STATUS_WRECKED || slot.m_bPilotLost)
		return false;

	float dtSec = CTimer::GetTimeStepInSeconds();
	if(dtSec <= 0.0f)
		return true;

	bool bIsHeli = pAuto->IsRealHeli();
	if(ShouldHideAiLandingGear(pAuto) && pAuto->m_rwObject && pAuto->m_rwObject != slot.m_pGearHiddenRwObj){
		HideAiAircraftLandingGear(pAuto);
		slot.m_pGearHiddenRwObj = pAuto->m_rwObject;
	}

	if(!AdvanceSlotCorridorFlight(slot, pAuto, dtSec))
		return false;
	if(slot.m_bPendingDespawn)
		return true;

	pAuto->m_fGasPedal = 1.0f;
	pAuto->m_fSteerAngle = Clamp(-slot.m_fCurrentBank * 0.65f, -DEGTORAD(20.0f), DEGTORAD(20.0f));
	if(bIsHeli){
#ifdef AIR_VIGILANTE_MISSION
		if(slot.m_profile.m_eRole == AIRUNIT_ROLE_EVENT_CORRIDOR)
			ProcessVigilanteHeliFire(pAuto, slot);
#endif
		pAuto->m_aWheelSpeed[1] = 0.22f;
		pAuto->m_aWheelRotation[1] = CGeneral::LimitRadianAngle(pAuto->m_aWheelRotation[1] + 0.55f * CTimer::GetTimeStep());
		pAuto->m_aWheelRotation[3] = CGeneral::LimitRadianAngle(pAuto->m_aWheelRotation[3] + 0.75f * CTimer::GetTimeStep());
	}
	else{
		CVehicle::SetAceCombatThrottle(pAuto, 0.85f);
	}
	return true;
}

#ifdef AIR_VIGILANTE_MISSION
bool
CAirUnitMgr::ProcessVigilanteEscort(CAutomobile *jet, CAirUnitSlot &slot, float dtSec)
{
	const CAirUnitSlot *lead = FindVigilanteSlot(slot.m_vigilanteLead);
	CVehicle *leadVehicle = GetVigilanteVehicle(slot.m_vigilanteLead);
	CVehicle *playerVehicle = FindPlayerVehicle();
	const CVector player = playerVehicle ? playerVehicle->GetPosition() : FindPlayerCoors();
	const bool leadAlive = lead && leadVehicle && !IsLethallyHitPilot(ResolveAirUnitPilot(*lead));
	bool lockedLead = false;
#if defined(FIGHTER_MISSILES) && defined(ACE_COMBAT_MISSILE_FCS)
	lockedLead = leadAlive && playerVehicle && CFighterMissiles::GetLockedTarget(playerVehicle) == leadVehicle;
#endif
	const AirVig::EscortMode mode = AirVig::EscortStep(AirVig::EscortMode::Forming,
		leadAlive ? AirVig::LeadStatus::Live : AirVig::LeadStatus::Gone,
		leadAlive ? lead->m_profile.m_fMaxHealth - leadVehicle->m_fHealth : 0.0f,
		slot.m_profile.m_fMaxHealth - jet->m_fHealth,
		(player - jet->GetPosition()).MagnitudeSqr(), lockedLead);
	if(mode == AirVig::EscortMode::Intercept){
		slot.m_eTactic = AI_TAC_INTERCEPT;
		slot.m_nTacticEndMs = CTimer::GetTimeInMilliseconds() + 2500;
		return false; // The normal fighter AI takes over immediately in this frame.
	}

	const auto forward = AirVig::HorizontalForward(ToAirVigPoint(leadVehicle->GetForward()));
	const CVector desired = ToVector(AirVig::EscortPosition(ToAirVigPoint(leadVehicle->GetPosition()), forward, slot.m_nWingIndex));
	const CVector initial = jet->GetPosition();
	const CVector predicted = initial + leadVehicle->m_vecMoveSpeed * (50.0f * dtSec);
	const CVector position = predicted + (desired - predicted) * Min(1.0f, dtSec * 5.0f);
	const CVector velocity = (position - initial) * (1.0f / (50.0f * dtSec));
	slot.m_fCurrentMps = velocity.Magnitude() * 50.0f;
	slot.m_fCurrentBank += (lead->m_fCurrentBank - slot.m_fCurrentBank) * Min(1.0f, dtSec * 3.2f);
	ApplyManagedFlightPose(jet, position, ToVector(forward), velocity, slot.m_fCurrentBank);
	CVehicle::SetAceCombatThrottle(jet, 0.85f);
	return true;
}
#endif

static bool FighterInMap(const CVector &p)
{
	return p.x >= WORLD_MIN_X && p.x < WORLD_MAX_X &&
	       p.y >= WORLD_MIN_Y && p.y < WORLD_MAX_Y;
}

static float FighterSurfaceZ(const CVector &p)
{
	float z = 0.0f, water;
	if(CWaterLevel::GetOpenSeaLevelNoWaves(p.x, p.y, p.z, &water))
		z = Max(z, water);
	if(FighterInMap(p)){
		CColPoint hit;
		CEntity *entity = nil;
		if(CWorld::ProcessVerticalLine(CVector(p.x, p.y, 1000.0f), -1000.0f, hit, entity,
		                              true, false, false, false, true, false, nil))
			z = Max(z, hit.point.z);
	}
	return z;
}

static bool FighterClearSegment(const CVector &a, const CVector &b)
{
#ifndef EXTENDED_AIRSPACE
	if(!FighterInMap(a) || !FighterInMap(b))
		return false;
#endif
	CEntity *saved = CWorld::pIgnoreEntity;
	CWorld::pIgnoreEntity = nil;
	const bool clear = CWorld::GetIsLineOfSightClear(a, b, true, false, false, true, true, false, false);
	CWorld::pIgnoreEntity = saved;
	return clear;
}

static CVector FighterRightOnPlane(const CVector &fwd, const CVector &hint)
{
	CVector right = hint - fwd * DotProduct(hint, fwd);
	if(right.MagnitudeSqr() < 1.0e-8f){
		const CVector ref = Abs(fwd.z) < 0.9f ? CVector(0, 0, 1) : CVector(0, 1, 0);
		right = CrossProduct(fwd, ref);
	}
	right.Normalise();
	return right;
}

bool
CAirUnitMgr::ProcessManagedFighterFlight(CAutomobile *pJet)
{
	if(!s_bInitialised || !pJet)
		return false;
	CAirUnitSlot *pSlot = FindSlotByVehicle(pJet);
	if(!pSlot || pSlot->m_eState != AIRSLOT_ACTIVE)
		return false;
#ifdef AIR_VIGILANTE_MISSION
	if(IsVigilanteRole(pSlot->m_profile.m_eRole) && CReplay::IsPlayingBack())
		return true;
#endif
	if(IsCorridorRole(pSlot->m_profile.m_eRole))
		return ProcessManagedRouteAutomobileFlight(pJet, *pSlot);
	if(!IsFighterJetRole(pSlot->m_profile.m_eRole))
		return false;

	if(pJet->GetStatus() == STATUS_WRECKED || pSlot->m_bPilotLost)
		return false;

	if(pJet->GetStatus() == STATUS_PLAYER || pJet == FindPlayerVehicle())
		return false;
	CPed *pilot = ResolveAirUnitPilot(*pSlot);
	const bool fatalPilot = pilot && pilot == pJet->pDriver && IsLethallyHitPilot(pilot);
	if(!pilot || pilot != pJet->pDriver || fatalPilot){
		if(fatalPilot)
			pSlot->m_bPilotLost = true;
		pSlot->m_fLockOnPlayerSec = 0.0f;
		pJet->bEngineOn = false;
		return false;
	}

	float dtSec = CTimer::GetTimeStepInSeconds();
	if(dtSec <= 0.0f)
		return true;

	if(ShouldHideAiLandingGear(pJet) && pJet->m_rwObject && pJet->m_rwObject != pSlot->m_pGearHiddenRwObj){
		HideAiAircraftLandingGear(pJet);
		pSlot->m_pGearHiddenRwObj = pJet->m_rwObject;
	}
#ifdef AIR_VIGILANTE_MISSION
	if(pSlot->m_eTactic == AI_TAC_ESCORT && ProcessVigilanteEscort(pJet, *pSlot, dtSec))
		return true;
#endif

	const CFighterDifficultyTuning &cfg = GetFighterDifficultyTuning(pSlot->m_profile.m_eAiDifficulty);
	bool bCrippled = (pJet->m_fHealth < 250.0f || pJet->m_nBombTimer != 0);
	uint32 nowMs = CTimer::GetTimeInMilliseconds();

	CVehicle *pPlayerVeh = FindPlayerVehicle();
	CVector myPos = pJet->GetPosition();
	CVector myFwd = pJet->GetForward();
	if(myFwd.MagnitudeSqr() > 0.001f)
		myFwd.Normalise();
	else
		myFwd = CVector(0.0f, 1.0f, 0.0f);

	if(pSlot->m_fCurrentMps <= 1.0f){
		float curMagMps = pJet->m_vecMoveSpeed.Magnitude() * 50.0f;
		pSlot->m_fCurrentMps = (curMagMps > 20.0f) ? curMagMps : cfg.interceptMps;
	}

	CVector playerPos = pPlayerVeh ? pPlayerVeh->GetPosition() : FindPlayerCoors();
	CVector playerVelMps = pPlayerVeh ? (pPlayerVeh->m_vecMoveSpeed * 50.0f) : CVector(0.0f, 0.0f, 0.0f);
	CVector toPlayer = playerPos - myPos;
	float distToPlayer = Max(toPlayer.Magnitude(), 1.0f);
	CVector dirToPlayer = toPlayer * (1.0f / distToPlayer);
	float playerSpeedMps = playerVelMps.Magnitude();
	bool bPlayerFixedWing = (pPlayerVeh != nil && CVehicle::IsFixedWingAircraft(pPlayerVeh));

	if(pSlot->m_eTactic == AI_TAC_DISENGAGE){
		float camDistSq = (myPos - TheCamera.GetPosition()).MagnitudeSqr();
		bool bBehindCam = DotProduct(myPos - TheCamera.GetPosition(), TheCamera.GetForward()) < 0.0f;
		if(camDistSq > SQR(1850.0f) || (bBehindCam && camDistSq > SQR(850.0f)) || nowMs >= pSlot->m_nTacticEndMs){
			pSlot->m_bPendingDespawn = true;
			return true;
		}
	}

	bool bThreatened = false;
#if defined(FIGHTER_MISSILES) && defined(ACE_COMBAT_MISSILE_FCS)
	bThreatened = CFighterMissiles::IsTargetThreatenedByPlayer(pJet);
#endif
	if(pSlot->m_eTactic != AI_TAC_DISENGAGE && !bCrippled && bThreatened && pSlot->m_eTactic != AI_TAC_EVADE &&
	   (pSlot->m_nEvadeCooldownEndMs == 0 || (int32)(nowMs - pSlot->m_nEvadeCooldownEndMs) >= 0)){
		pSlot->m_eTactic = AI_TAC_EVADE;
		pSlot->m_nTacticEndMs = nowMs + (uint32)CGeneral::GetRandomNumberInRange((int32)cfg.evadeMinMs, (int32)cfg.evadeMaxMs);
		pSlot->m_nEvadeSign = -pSlot->m_nEvadeSign;
		pSlot->m_fLockOnPlayerSec = 0.0f;
	}

#if defined(FIGHTER_MISSILES) && defined(ACE_COMBAT_MISSILE_FCS)
	if(!bCrippled && pSlot->m_eTactic != AI_TAC_DISENGAGE && cfg.flarePairs > 0 && cfg.flareCooldownMs > 0)
		CFighterMissiles::UpdateAiFlareDefense(pJet, nowMs, cfg.flareCooldownMs, cfg.flarePairs > 1, pSlot->m_nLastFlareMs);
#endif

	bool bLeadPressingClose = false;
	if(pSlot->m_nWingIndex > 0){
		for(int32 i = 0; i < MAX_AIR_UNITS; i++){
			const CAirUnitSlot &other = s_aSlots[i];
			if(&other == pSlot || !other.m_bConfigured || other.m_eState != AIRSLOT_ACTIVE)
				continue;
			if(other.m_profile.m_eRole != pSlot->m_profile.m_eRole || other.m_nWingIndex != 0)
				continue;
			if(!other.m_pVehicle || !IsVehiclePointerValid(other.m_pVehicle))
				continue;
			if(other.m_eTactic == AI_TAC_ATTACK && (other.m_pVehicle->GetPosition() - playerPos).Magnitude() < cfg.attackRangeAnchor){
				bLeadPressingClose = true;
				break;
			}
		}
	}

	if(pSlot->m_eTactic != AI_TAC_DISENGAGE){
		float enterAttackDist = Max(cfg.fireMaxDist * 0.90f, cfg.fireMinDist + 100.0f);
		if(pSlot->m_eTactic == AI_TAC_EVADE){
			if(nowMs >= pSlot->m_nTacticEndMs && !bThreatened){
				pSlot->m_eTactic = (distToPlayer > enterAttackDist) ? AI_TAC_INTERCEPT : AI_TAC_ATTACK;
				pSlot->m_nEvadeCooldownEndMs = nowMs + 1800;
			}else if(nowMs >= pSlot->m_nTacticEndMs + 1200){
				pSlot->m_eTactic = (distToPlayer < cfg.closeBreakDist) ? AI_TAC_EXTEND : AI_TAC_INTERCEPT;
				if(pSlot->m_eTactic == AI_TAC_EXTEND){
					pSlot->m_nTacticEndMs = nowMs + cfg.extendMinMs;
					pSlot->m_nExtendHardEndMs = nowMs + cfg.extendMaxMs;
				}
				pSlot->m_nEvadeCooldownEndMs = nowMs + 1800;
			}
		}else if(pSlot->m_eTactic == AI_TAC_EXTEND){
			bool bMinTimeAndDist = (nowMs >= pSlot->m_nTacticEndMs && distToPlayer >= cfg.extendExitDist);
			bool bHardTimeout = (pSlot->m_nExtendHardEndMs != 0)
				? (nowMs >= pSlot->m_nExtendHardEndMs)
				: (nowMs >= pSlot->m_nTacticEndMs + 4000);
			bool bFarEnough = (distToPlayer >= cfg.extendExitDist * 1.25f);
			if(bMinTimeAndDist || bHardTimeout || bFarEnough){
				pSlot->m_nExtendHardEndMs = 0;
				if(bHardTimeout && distToPlayer < cfg.closeBreakDist){
					pSlot->m_eTactic = AI_TAC_EVADE;
					pSlot->m_nTacticEndMs = nowMs + cfg.evadeMinMs;
					pSlot->m_nEvadeSign = -pSlot->m_nEvadeSign;
				}else{
					pSlot->m_eTactic = (distToPlayer > enterAttackDist) ? AI_TAC_INTERCEPT : AI_TAC_ATTACK;
				}
			}
		}else{
			if(distToPlayer < cfg.closeBreakDist || (bLeadPressingClose && distToPlayer < cfg.attackRangeAnchor * 0.95f)){
				pSlot->m_eTactic = AI_TAC_EXTEND;
				pSlot->m_nTacticEndMs = nowMs + cfg.extendMinMs;
				pSlot->m_nExtendHardEndMs = nowMs + cfg.extendMaxMs;
				pSlot->m_fLockOnPlayerSec = 0.0f;
			}else{
				float switchDist = (pSlot->m_eTactic == AI_TAC_ATTACK) ? (cfg.fireMaxDist + 80.0f) : enterAttackDist;
				pSlot->m_eTactic = (distToPlayer > switchDist) ? AI_TAC_INTERCEPT : AI_TAC_ATTACK;
			}
		}
	}

	CVector desiredDir = dirToPlayer;
	float aiThrottle = 0.85f;
	float targetMps  = cfg.interceptMps;
	float maxTurnDeg = cfg.attackTurnDegS;
	bool bFlareThrottleCut = false;

	if(pSlot->m_eTactic == AI_TAC_DISENGAGE){
		CVector seaOut(myPos.x, myPos.y, 0.0f);
		if(seaOut.MagnitudeSqr2D() < 100.0f)
			seaOut = CVector(-1.0f, 0.0f, 0.0f);
		seaOut.Normalise();
		desiredDir = seaOut * 0.86f + CVector(0.0f, 0.0f, 0.50f);
		aiThrottle = 1.0f;
		targetMps  = 142.0f;
		maxTurnDeg = 40.0f;
		pSlot->m_fLockOnPlayerSec = 0.0f;
	}else if(pSlot->m_eTactic == AI_TAC_EVADE){
		CVector beamRight(-dirToPlayer.y * (float)pSlot->m_nEvadeSign, dirToPlayer.x * (float)pSlot->m_nEvadeSign, 0.0f);
		if(beamRight.MagnitudeSqr() < 0.001f)
			beamRight = CVector((float)pSlot->m_nEvadeSign, 0.0f, 0.0f);
		beamRight.Normalise();
		float altBiasZ = (myPos.z < 260.0f) ? 0.34f : ((pSlot->m_nEvadeSign > 0) ? 0.22f : -0.14f);
		desiredDir = beamRight * 0.88f + (-dirToPlayer) * 0.25f + CVector(0.0f, 0.0f, altBiasZ);
		maxTurnDeg = cfg.evadeTurnDegS;
		targetMps  = cfg.attackMaxMps * 0.90f;
		aiThrottle = 0.95f;
		if(cfg.flarePairs >= 2 && pSlot->m_nLastFlareMs > 0 && nowMs - pSlot->m_nLastFlareMs < 750){
			aiThrottle = 0.45f;
			bFlareThrottleCut = true;
		}
		pSlot->m_fLockOnPlayerSec = 0.0f;
	}else if(pSlot->m_eTactic == AI_TAC_EXTEND){
		CVector sideDir(-dirToPlayer.y * (float)pSlot->m_nEvadeSign, dirToPlayer.x * (float)pSlot->m_nEvadeSign, 0.0f);
		if(sideDir.MagnitudeSqr() < 0.001f)
			sideDir = CVector(1.0f, 0.0f, 0.0f);
		sideDir.Normalise();
		float extClimbZ = (myPos.z < 420.0f) ? 0.28f : 0.08f;
		desiredDir = (-dirToPlayer) * 0.85f + sideDir * 0.42f + CVector(0.0f, 0.0f, extClimbZ);
		maxTurnDeg = cfg.evadeTurnDegS * 0.85f;
		targetMps  = cfg.interceptMps;
		aiThrottle = 0.92f;
		pSlot->m_fLockOnPlayerSec = 0.0f;
	}else{
		CVector rightFlank(-dirToPlayer.y, dirToPlayer.x, 0.0f);
		if(rightFlank.MagnitudeSqr() > 0.001f)
			rightFlank.Normalise();
		float flankScale = (pSlot->m_nWingIndex > 0) ? Clamp((distToPlayer - 240.0f) / 460.0f, 0.0f, 1.0f) : 0.0f;
		float wingSide = (pSlot->m_nWingIndex & 1) ? 1.0f : -1.0f;
		int32 wingTier = (pSlot->m_nWingIndex + 1) / 2;
		CVector wingOffset = (pSlot->m_nWingIndex > 0)
			? (rightFlank * (wingSide * 95.0f * (float)wingTier * flankScale) + CVector(0.0f, 0.0f, 25.0f * (float)pSlot->m_nWingIndex * flankScale))
			: CVector(0.0f, 0.0f, 0.0f);
		if(bLeadPressingClose)
			wingOffset += rightFlank * (wingSide * cfg.wingStandoffDist) + CVector(0.0f, 0.0f, cfg.wingAltOffset);
		float mslSpeedMps = Max(cfg.missileSpeed * 50.0f, 180.0f);
		float tLead = Clamp(distToPlayer / mslSpeedMps, 0.0f, 3.8f) * cfg.leadFactor;
		CVector leadPt = playerPos + playerVelMps * tLead + wingOffset;
		leadPt.z = Max(leadPt.z, (pSlot->m_eTactic == AI_TAC_INTERCEPT) ? 220.0f : 195.0f);
		desiredDir = leadPt - myPos;
		maxTurnDeg = cfg.attackTurnDegS;
		if(pSlot->m_eTactic == AI_TAC_INTERCEPT){
			targetMps  = cfg.interceptMps;
			aiThrottle = 0.94f;
		}else{
			targetMps  = Clamp(playerSpeedMps + (distToPlayer - cfg.attackRangeAnchor) * cfg.attackMatchSlope, cfg.attackMinMps, cfg.attackMaxMps);
			aiThrottle = Clamp(0.55f + (targetMps - cfg.attackMinMps) / Max(cfg.attackMaxMps - cfg.attackMinMps, 1.0f) * 0.35f, 0.55f, 0.92f);
		}
	}

	if(desiredDir.MagnitudeSqr() > 0.001f)
		desiredDir.Normalise();
	else
		desiredDir = myFwd;
	if(bCrippled){
		targetMps *= 0.85f;
		aiThrottle = Min(aiThrottle, 0.55f);
		pSlot->m_fBurnPitchOffset = Min(pSlot->m_fBurnPitchOffset + dtSec * 0.42f, 0.60f);
		desiredDir.z -= pSlot->m_fBurnPitchOffset;
		desiredDir.Normalise();
	}else{
		pSlot->m_fBurnPitchOffset = 0.0f;
	}

	// Full airspace look-ahead anti-collision separation + vertical stagger
	int32 mySlotIdx = (int32)(pSlot - s_aSlots);
	CVector totalRepulse(0.0f, 0.0f, 0.0f);
	bool bEmergencySep = false;
	const CVector myVelMps = pJet->m_vecMoveSpeed * 50.0f;

	for(int32 i = 0; i < MAX_AIR_UNITS; i++){
		const CAirUnitSlot &other = s_aSlots[i];
		if(&other == pSlot || !other.m_bConfigured)
			continue;
		if(other.m_eState != AIRSLOT_ACTIVE && other.m_eState != AIRSLOT_WRECKED)
			continue;
		if(!other.m_pVehicle || !IsVehiclePointerValid(other.m_pVehicle))
			continue;

		CVector otherPos = other.m_pVehicle->GetPosition();
		CVector otherVelMps = other.m_pVehicle->m_vecMoveSpeed * 50.0f;
		CVector sep = myPos - otherPos;
		const CVector rel = myVelMps - otherVelMps;
		const float v2 = rel.MagnitudeSqr();
		const float t = v2 > 1.0e-6f ? Clamp(-DotProduct(sep, rel) / v2, 0.0f, 0.85f) : 0.0f;
		const CVector closest = sep + rel * t;
		const float risk2 = closest.MagnitudeSqr();
		const float radius = 105.0f;
		if(risk2 >= SQR(radius))
			continue;
		const float risk = Sqrt(risk2);
		const float order = mySlotIdx < i ? 1.0f : -1.0f;
		CVector push;
		if(risk > 0.25f){
			push = closest / risk;
		}else if(rel.MagnitudeSqr2D() > 1.0e-6f){
			push = CVector(rel.y, -rel.x, 0.0f);
			push.Normalise();
		}else{
			push = CVector(order, 0.0f, 0.0f);
		}
		const float urg = (radius - risk) / radius;
		const float side = Abs(closest.z) > 0.25f ? (closest.z > 0.0f ? 1.0f : -1.0f) : order;
		totalRepulse += push * (urg * (mySlotIdx > i ? 1.15f : 0.65f))
		              + CVector(0.0f, 0.0f, side * 0.28f * urg);
		if(risk < 48.0f)
			bEmergencySep = true;
	}

	if(pPlayerVeh && pSlot->m_eTactic != AI_TAC_DISENGAGE && distToPlayer < 42.0f){
		float pUrg = (42.0f - distToPlayer) / 42.0f;
		float vertDodge = ((mySlotIdx & 1) ? 0.35f : 0.20f) * pUrg;
		totalRepulse += (-dirToPlayer) * (1.20f * pUrg) + CVector(0.0f, 0.0f, vertDodge);
		bEmergencySep = true;
	}

	float repulseMag = totalRepulse.Magnitude();
	if(repulseMag > 0.001f){
		if(repulseMag > 1.35f)
			totalRepulse *= (1.35f / repulseMag);
		desiredDir += totalRepulse;
		desiredDir.Normalise();
		if(bEmergencySep)
			maxTurnDeg = Max(maxTurnDeg, 58.0f);
	}

	const float clearance = 95.0f;
	const float hereZ = bCrippled ? 0.0f : FighterSurfaceZ(myPos);
	if(!bCrippled){
		const float speedCap = pSlot->m_eTactic == AI_TAC_DISENGAGE ? 142.0f : cfg.interceptMps * 1.06f;
		const float v = Max(pSlot->m_fCurrentMps, speedCap);
		const float flatLen = Min(1.0f, myFwd.Magnitude2D());
		const float drop = myFwd.z < 0.0f ? v * (1.0f - flatLen) / DEGTORAD(52.0f) : 0.0f;
		CVector heading(myFwd.x, myFwd.y, 0.0f);
		if(flatLen < 0.0001f)
			heading = CrossProduct(CVector(0, 0, 1), FighterRightOnPlane(myFwd, pJet->GetRight()));
		heading.Normalise();
		const CVector look = heading * (2.0f * v);
		float peak = hereZ;
		for(int k = 1; k <= 4; ++k){
			const float sample = FighterSurfaceZ(myPos + look * (0.25f * k));
			peak = Max(peak, sample);
		}
		const CVector low = myPos - CVector(0, 0, clearance);
		if(myPos.z <= peak + clearance + drop + v * dtSec + 3.0f ||
		   !FighterClearSegment(myPos, myPos + look) || !FighterClearSegment(low, low + look)){
			desiredDir = heading * 0.50f + CVector(0, 0, 0.85f);
			desiredDir.Normalise();
			maxTurnDeg = Max(maxTurnDeg, 52.0f);
		}
	}

	float alignDot = Clamp(DotProduct(myFwd, desiredDir), -1.0f, 1.0f);
	float angle = Acos(alignDot);
	float turnDemand = (pSlot->m_eTactic != AI_TAC_DISENGAGE) ? Clamp(angle / DEGTORAD(25.0f), 0.0f, 1.0f) : 0.0f;
	CVector newFwd = myFwd;
	if(angle > 0.001f){
		CVector perp = desiredDir - myFwd * alignDot;
		if(alignDot < 0.0f && perp.MagnitudeSqr() <= 1.0e-8f)
			perp = FighterRightOnPlane(myFwd, pJet->GetRight()) * (pSlot->m_nEvadeSign < 0 ? -1.0f : 1.0f);
		if(alignDot < 0.0f || perp.MagnitudeSqr() > 0.0001f){
			perp.Normalise();
			const float step = Min(angle, DEGTORAD(maxTurnDeg) * dtSec);
			newFwd = myFwd * Cos(step) + perp * Sin(step);
			newFwd.Normalise();
		}
	}

	float desiredMps = targetMps;
	if(pSlot->m_eTactic != AI_TAC_DISENGAGE){
		float minEnergyMps = Max(58.0f, cfg.attackMinMps * 0.72f);
		float maxEnergyMps = cfg.interceptMps * 1.06f;
		desiredMps = targetMps * (1.0f - cfg.turnDragFrac * turnDemand) - cfg.climbDragMps * newFwd.z;
		desiredMps = Clamp(desiredMps, minEnergyMps, maxEnergyMps);
	}
	float speedDelta = desiredMps - pSlot->m_fCurrentMps;
	float maxAccelStep = ((pSlot->m_eTactic == AI_TAC_DISENGAGE) ? 32.0f : cfg.accelMps2) * dtSec;
	float maxDecelStep = cfg.decelMps2 * dtSec;
	if(speedDelta > 0.0f)
		pSlot->m_fCurrentMps += Min(speedDelta, maxAccelStep);
	else
		pSlot->m_fCurrentMps += Max(speedDelta, -maxDecelStep);

	if(!bFlareThrottleCut){
		if(!bCrippled && speedDelta > 6.0f)
			aiThrottle = Max(aiThrottle, 0.96f);
		else if(speedDelta < -8.0f)
			aiThrottle = Min(aiThrottle, 0.50f);
	}

	const float oldBank = pSlot->m_fCurrentBank;
	const CVector oldBase = pJet->GetRight() * Cos(oldBank) - pJet->GetUp() * Sin(oldBank);
	const CVector baseRight = FighterRightOnPlane(newFwd, oldBase);
	const CVector baseUp = CrossProduct(baseRight, newFwd);
	const CVector level = CrossProduct(newFwd, CVector(0, 0, 1));
	float correction = 0.0f;
	if(level.MagnitudeSqr() > SQR(0.05f)){
		const float s = DotProduct(level, baseUp);
		const float c = DotProduct(level, baseRight);
		const float error = c < 0.0f && Abs(s) < 1.0e-6f ? PI : Atan2(s, c);
		const float limit = DEGTORAD(120.0f) * dtSec;
		correction = Clamp(error, -limit, limit);
	}
	const CVector turnCross = CrossProduct(myFwd, desiredDir);
	const float desiredBank = Clamp(turnCross.z * 2.9f, -1.28f, 1.28f);
	if(bCrippled)
		pSlot->m_fCurrentBank += dtSec * 2.8f * (float)pSlot->m_nEvadeSign;
	else
		pSlot->m_fCurrentBank += (desiredBank - oldBank) * Min(1.0f, dtSec * 4.2f);
	const float roll = pSlot->m_fCurrentBank + correction;
	CVector right = baseRight * Cos(roll) + baseUp * Sin(roll);
	right.Normalise();
	CVector up = CrossProduct(right, newFwd);
	up.Normalise();

	const float travel = pSlot->m_fCurrentMps * dtSec;
	CVector motion = newFwd * travel;
	bool safetyOverride = false;
	if(!bCrippled){
		const float gap = Clamp(myPos.z - hereZ, 0.0f, clearance);
		const float minZ = FighterSurfaceZ(myPos + motion) + gap;
		if(myPos.z + motion.z < minZ && minZ <= myPos.z){
			motion.z = minZ - myPos.z;
			safetyOverride = true;
		}
		if(myPos.z + motion.z < minZ || !FighterClearSegment(myPos, myPos + motion)){
			motion = CVector(0, 0, travel);
			if(!FighterClearSegment(myPos, myPos + motion))
				motion.z = 0.0f;
			safetyOverride = true;
		}
	}
	const CVector newPos = myPos + motion;
	pJet->GetMatrix().GetRight()    = right;
	pJet->GetMatrix().GetForward()  = newFwd;
	pJet->GetMatrix().GetUp()       = up;
	pJet->GetMatrix().GetPosition() = newPos;
	pJet->m_vecMoveSpeed = safetyOverride ? motion / (50.0f * dtSec) : newFwd * (pSlot->m_fCurrentMps / 50.0f);
	pJet->m_vecTurnSpeed = CVector(0.0f, 0.0f, 0.0f);
	pJet->bEngineOn = true;
	pJet->bIsInSafePosition = true;
	CVehicle::SetAceCombatThrottle(pJet, aiThrottle);

	pJet->bHasContacted = false;
	pJet->bWasPostponed = false;
	pJet->bHasHitWall = false;
	pJet->m_nCollisionRecords = 0;
	pJet->bHasCollided = false;
	pJet->m_nDamagePieceType = 0;
	pJet->m_fDamageImpulse = 0.0f;
	pJet->m_pDamageEntity = nil;

	pJet->GetMatrix().UpdateRW();
	pJet->UpdateRwFrame();
	pJet->RemoveAndAdd();
	if(pJet->pDriver && pJet->pDriver->IsPointerValid()){
		pJet->pDriver->SetPedPositionInCar();
		pJet->pDriver->GetMatrix().UpdateRW();
		pJet->pDriver->UpdateRwFrame();
		pJet->pDriver->RemoveAndAdd();
		pJet->pDriver->bIsInSafePosition = true;
	}

	// Radar lock + IR/Radar missile launch (enemy cannon disabled on all difficulties)
#if defined(FIGHTER_MISSILES) && defined(ACE_COMBAT_MISSILE_FCS)
	const bool bPlayerAirborneOrFast = pPlayerVeh &&
		(CVehicle::IsAirborneAceCombatVehicle(pPlayerVeh) || playerSpeedMps > 18.0f);
	const CVector aim = playerPos - newPos;
	const float range = aim.Magnitude();
	const bool bInLockWindow = !safetyOverride && !bCrippled && bPlayerFixedWing && bPlayerAirborneOrFast &&
		pPlayerVeh->m_fHealth > 0.0f && pPlayerVeh->m_nBombTimer == 0 &&
		pSlot->m_eTactic == AI_TAC_ATTACK && range >= cfg.fireMinDist && range <= cfg.fireMaxDist;
	if(bInLockWindow){
		const float aimDot = DotProduct(newFwd, aim) / range;
		if(aimDot >= Cos(DEGTORAD(cfg.lockConeDeg)) && FighterClearSegment(newPos, playerPos)){
			pSlot->m_fLockOnPlayerSec = Min(pSlot->m_fLockOnPlayerSec + dtSec, cfg.lockTimeSec);
			float lockProg = Clamp(pSlot->m_fLockOnPlayerSec / Max(cfg.lockTimeSec, 0.1f), 0.0f, 1.0f);
			CFighterRWR::NotifyEnemyRadarLock(pJet, lockProg);

			bool bUnitReady = (pSlot->m_nLastMissileFireMs == 0 ||
				(nowMs >= pSlot->m_nLastMissileFireMs && nowMs - pSlot->m_nLastMissileFireMs >= cfg.missileCooldownMs));
			bool bPairStaggerReady = (s_nLastGlobalEnemyMslMs == 0 ||
				(nowMs >= s_nLastGlobalEnemyMslMs && nowMs - s_nLastGlobalEnemyMslMs >= cfg.globalStaggerMs));
			if(pSlot->m_fLockOnPlayerSec >= cfg.lockTimeSec && bUnitReady && bPairStaggerReady){
				CMatrix mslMat = pJet->GetMatrix();
				RpAtomic *pMslAtom = nil;
				const CAircraftSpec *pF18Spec = CVehicle::GetAircraftSpec(pJet);
				int32 pylonSide = ((int32)(nowMs / 1000) + pSlot->m_nWingIndex) & 1;
				if(pF18Spec){
					int32 nodeIdx = (int32)pF18Spec->aPylonNodes[pylonSide];
					RwFrame *pWingNode = (nodeIdx >= 0 && nodeIdx < NUM_CAR_NODES) ? pJet->m_aCarNodes[nodeIdx] : nil;
					if(pWingNode)
						RwFrameForAllObjects(pWingNode, GetFirstAtomicObjectCB, &pMslAtom);
					if(pWingNode && pMslAtom)
						mslMat = CMatrix(RwFrameGetLTM(pWingNode));
					else
						mslMat.GetPosition() = pJet->GetMatrix() * pF18Spec->aPylonOffsets[pylonSide];
				}
				mslMat.GetPosition() += newFwd * 1.6f;
				if(!FighterClearSegment(mslMat.GetPosition(), playerPos))
					return true;
				float fwdUnits = DotProduct(pJet->m_vecMoveSpeed, newFwd);
				CFighterMissiles::Spawn(pMslAtom, mslMat, newFwd, fwdUnits, pJet, pSlot->m_pPilot,
					pPlayerVeh, cfg.missileSpeed, cfg.missileTurnDegS, cfg.missileFovDeg);
				if(pJet->m_audioEntityId >= 0)
					DMAudio.PlayOneShot(pJet->m_audioEntityId, SOUND_WEAPON_SHOT_FIRED, 1.0f);
				pSlot->m_nLastMissileFireMs = nowMs;
				s_nLastGlobalEnemyMslMs = nowMs;
				pSlot->m_fLockOnPlayerSec = 0.0f;
				pSlot->m_eTactic = AI_TAC_EXTEND;
				pSlot->m_nTacticEndMs = nowMs + cfg.extendPostFireMs;
				pSlot->m_nExtendHardEndMs = nowMs + cfg.extendMaxMs;
			}
		}else{
			pSlot->m_fLockOnPlayerSec = Max(0.0f, pSlot->m_fLockOnPlayerSec - dtSec * 1.4f);
		}
	}else{
		pSlot->m_fLockOnPlayerSec = Max(0.0f, pSlot->m_fLockOnPlayerSec - dtSec * 1.8f);
	}
#else
	(void)bPlayerFixedWing;
	(void)playerSpeedMps;
	(void)dirToPlayer;
	(void)bCrippled;
#endif

	return true;
}

CVehicle *
CAirUnitMgr::GetRenderableAirUnit(int32 slotIdx)
{
	if(!s_bInitialised || slotIdx < 0 || slotIdx >= MAX_AIR_UNITS)
		return nil;

	CAirUnitSlot &slot = s_aSlots[slotIdx];
	if(!slot.m_bConfigured || (slot.m_eState != AIRSLOT_ACTIVE && slot.m_eState != AIRSLOT_WRECKED))
		return nil;

	CVehicle *pVeh = slot.m_pVehicle;
	if(!pVeh || !IsVehiclePointerValid(pVeh) || !pVeh->bIsVisible || !pVeh->m_rwObject)
		return nil;

	return pVeh;
}

bool
CAirUnitMgr::IsPendingDespawn(const CVehicle *pVeh)
{
	CAirUnitSlot *pSlot = FindSlotByVehicle(pVeh);
	return pSlot && pSlot->m_bPendingDespawn;
}

bool
CAirUnitMgr::IsManagedVehicle(const CVehicle *pVeh)
{
	return FindSlotByVehicle(pVeh) != nil;
}

bool
CAirUnitMgr::IsLongRangeAirClump(const RpClump *pClump)
{
	if(!s_bInitialised || !pClump)
		return false;
	for(int32 i = 0; i < MAX_AIR_UNITS; i++){
		CAirUnitSlot &slot = s_aSlots[i];
		if(slot.m_bConfigured &&
		   (slot.m_eState == AIRSLOT_ACTIVE || slot.m_eState == AIRSLOT_WRECKED) &&
		   slot.m_pVehicle && IsVehiclePointerValid(slot.m_pVehicle) &&
		   (RpClump*)slot.m_pVehicle->m_rwObject == pClump){
			return true;
		}
	}
	return false;
}

static bool
IsSlotTargetableDirect(const CAirUnitSlot &slot)
{
	if(!slot.m_bConfigured || slot.m_eState != AIRSLOT_ACTIVE)
		return false;
	CVehicle *pVeh = slot.m_pVehicle;
	if(!pVeh || !IsVehiclePointerValid(pVeh))
		return false;
	if(!pVeh->bIsVisible || pVeh->GetStatus() == STATUS_WRECKED)
		return false;
	if(pVeh->m_fHealth <= 0.0f || pVeh->m_nBombTimer != 0)
		return false;
#ifdef AIR_VIGILANTE_MISSION
	if(VigilanteDefeated(slot, pVeh))
		return false;
#endif
	return true;
}

bool
CAirUnitMgr::IsTargetableVehicle(CVehicle *pVeh)
{
	CAirUnitSlot *pSlot = FindSlotByVehicle(pVeh);
	return pSlot && IsSlotTargetableDirect(*pSlot);
}

bool
CAirUnitMgr::IsHostileFighter(const CVehicle *pVeh)
{
	if(!pVeh)
		return false;
	for(int32 i = 0; i < MAX_AIR_UNITS; i++){
		const CAirUnitSlot &slot = s_aSlots[i];
		if(slot.m_pVehicle == pVeh && IsFighterJetRole(slot.m_profile.m_eRole))
			return true;
	}
	return false;
}

static CVehicle *
FindClosestAirUnitAlongSegment(const CVector &p0, const CVector &p1, float radius, const CEntity *pIgnore,
                               CAirUnitSlot *slots, CVector *pOutHit, bool projectile = false)
{
	CVector seg = p1 - p0;
	float segSqr = seg.MagnitudeSqr();
	float radiusSq = SQR(radius);
	CVehicle *bestVeh = nil;
	float bestProj = 2.0f;
	CVector bestHit = p1;

	bool bEnemyFighterShot = false;
	if(pIgnore && ((CEntity*)pIgnore)->IsVehicle()){
		for(int32 j = 0; j < MAX_AIR_UNITS; j++){
			if(slots[j].m_bConfigured && slots[j].m_pVehicle == pIgnore &&
			   IsFighterJetRole(slots[j].m_profile.m_eRole)){
				bEnemyFighterShot = true;
				break;
			}
		}
	}

	for(int32 i = 0; i < MAX_AIR_UNITS; i++){
		CAirUnitSlot &slot = slots[i];
		if(!IsSlotTargetableDirect(slot))
			continue;
		if(bEnemyFighterShot)
			continue;
		CVehicle *pVeh = slot.m_pVehicle;
		if(pVeh == pIgnore || pVeh->IsPlane())
			continue;

		float proj;
#ifdef FIGHTER_MISSILES
		if(projectile){
			if(!CFighterMissiles::TestVehicleFuse(pVeh, p0, p1, radius, proj))
				continue;
		}else
#else
		(void)projectile;
#endif
		{
			const CVector tPos = pVeh->GetPosition();
			proj = segSqr > 0.0001f ? Clamp(DotProduct(tPos - p0, seg) / segSqr, 0.0f, 1.0f) : 1.0f;
			if((tPos - (p0 + seg * proj)).MagnitudeSqr() > radiusSq)
				continue;
		}
		if(proj < bestProj){
			bestProj = proj;
			bestVeh = pVeh;
			bestHit = p0 + seg * proj;
		}
	}
	if(bestVeh && pOutHit)
		*pOutHit = bestHit;
	return bestVeh;
}

bool
CAirUnitMgr::TestRocketSegmentCollision(const CVector &p0, const CVector &p1, float proxRadius, CVector *pOutHit, const CEntity *pIgnore)
{
	if(!s_bInitialised)
		return false;
	return FindClosestAirUnitAlongSegment(p0, p1, proxRadius, pIgnore, s_aSlots, pOutHit, true) != nil;
}

CVehicle *
CAirUnitMgr::FindClosestGunSegmentHit(const CVector &p0, const CVector &p1, float grazeRadius, const CEntity *pShooter, CVector *pOutHit)
{
	if(!s_bInitialised)
		return nil;
	return FindClosestAirUnitAlongSegment(p0, p1, grazeRadius, pShooter, s_aSlots, pOutHit);
}

void
CAirUnitMgr::ApplyGunSegmentHit(CVehicle *pVeh, CEntity *pShooter, float damage, const CVector &hitPos)
{
	if(!pVeh)
		return;
	pVeh->InflictDamage(pShooter, WEAPONTYPE_HELICANNON, damage, hitPos);
	for(int32 sp = 0; sp < 8; sp++)
		CParticle::AddParticle(PARTICLE_SPARK, hitPos, CVector(0.0f, 0.0f, 0.05f));
	CParticle::AddParticle(PARTICLE_BULLETHIT_SMOKE, hitPos, CVector(0.0f, 0.0f, 0.0f));
}

bool
CAirUnitMgr::TestGunSegmentCollision(const CVector &p0, const CVector &p1, float grazeRadius, CEntity *pShooter, float damage, CVector *pOutHit)
{
	CVector hitPos;
	CVehicle *pVeh = FindClosestGunSegmentHit(p0, p1, grazeRadius, pShooter, &hitPos);
	if(!pVeh)
		return false;
	if(pOutHit)
		*pOutHit = hitPos;
	ApplyGunSegmentHit(pVeh, pShooter, damage, hitPos);
	return true;
}

const char *
CAirUnitMgr::GetHudTagForVehicle(const CVehicle *pVeh)
{
	CAirUnitSlot *pSlot = FindSlotByVehicle(pVeh);
	if(pSlot && pSlot->m_profile.m_szHudTag[0] != '\0')
		return pSlot->m_profile.m_szHudTag;
	return "AIR";
}

float
CAirUnitMgr::AdjustIncomingDamage(CVehicle *pVeh, eWeaponType weaponType, float damage)
{
	CAirUnitSlot *pSlot = FindSlotByVehicle(pVeh);
	if(!pSlot)
		return damage;
	if(weaponType == WEAPONTYPE_EXPLOSION || weaponType == WEAPONTYPE_ROCKET)
		return damage * pSlot->m_profile.m_fExplosionDamageScale;
	return damage;
}

void
CAirUnitMgr::OnVehicleWrecked(CVehicle *pVeh)
{
	CAirUnitSlot *pSlot = FindSlotByVehicle(pVeh);
	if(!pSlot)
		return;
	if(pSlot->m_eState == AIRSLOT_ACTIVE){
#ifdef AIR_VIGILANTE_MISSION
	if(IsVigilanteRole(pSlot->m_profile.m_eRole)){
			if(CReplay::IsPlayingBack())
				return;
			CAirVigilanteMgr::Report(pSlot->m_vigilanteKey, AirVig::Signal::Destroyed);
		}
#endif
		uint32 now = CTimer::GetTimeInMilliseconds();
		pSlot->m_eState = AIRSLOT_WRECKED;
		pSlot->m_nWreckTimeMs = now;
		pSlot->m_nRespawnReadyMs = now + pSlot->m_profile.m_nRespawnMs;
	}
}

#endif // AIR_UNIT_MANAGER

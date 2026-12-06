#include "common.h"

#ifdef AIR_UNIT_MANAGER

#include "AirUnitMgr.h"
#include "Automobile.h"
#include "Boat.h"
#include "Camera.h"
#include "CarCtrl.h"
#include "CopPed.h"
#include "CutsceneMgr.h"
#include "Directory.h"
#include "DMAudio.h"
#include "Font.h"
#include "General.h"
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
#ifdef JET_ENGINE_SFX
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
#ifdef JET_ENGINE_SFX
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
#ifdef JET_ENGINE_SFX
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
#ifdef JET_ENGINE_SFX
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
		{ 42.0f, 108.0f, 82.0f, 100.0f, 0.85f, 32.0f, 2600, 3800, 14000, 1, 1.85f, 22.0f, 165.0f, 1550.0f,  9500, 4500, 5.5f, 52.0f, 52.0f, 18.0f, 25.0f, 0.26f, 12.0f, 700.0f, 0.055f, 220.0f, 5200, 5800, 8500, 1350.0f, 320.0f, 110.0f },
		// AI_DIFF_ACE (relentless pursuit, ~7.2G evade + double-pair flare + throttle cut)
		{ 52.0f, 118.0f, 90.0f, 110.0f, 1.00f, 44.0f, 1800, 2800,  7500, 2, 1.20f, 28.0f, 130.0f, 1650.0f,  6000, 2200, 6.2f, 65.0f, 62.0f, 23.0f, 28.0f, 0.22f,  9.5f, 620.0f, 0.065f, 185.0f, 4200, 4800, 7200, 1200.0f, 260.0f,  90.0f },
	};
	int32 idx = Clamp((int32)diff, (int32)AI_DIFF_NORMAL, (int32)AI_DIFF_ACE);
	return s_table[idx];
}

static inline bool
IsFighterJetRole(eAirUnitRole role)
{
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
#ifdef FIGHTER_PLANE
	for(int32 s = 1; s <= 2; s++){
		aSlots[s].m_bConfigured = true;
		aSlots[s].m_profile.m_eRole = AIRUNIT_ROLE_WANTED_FIGHTER;
		aSlots[s].m_profile.m_eAiDifficulty = AI_DIFF_NORMAL;
		aSlots[s].m_profile.m_nVehModelId = MI_F18;
		aSlots[s].m_profile.m_nPilotModelId = MI_SPECIAL21;
		aSlots[s].m_profile.m_nPilotPedType = PEDTYPE_CIVMALE;
		aSlots[s].m_profile.m_fMaxHealth = 1200.0f;
		aSlots[s].m_profile.m_fExplosionDamageScale = 0.60f;
		aSlots[s].m_profile.m_fCruiseSpeedKmh = 345.0f;
		aSlots[s].m_profile.m_fAltOffset = 320.0f;
		aSlots[s].m_profile.m_nRespawnMs = ACE_F18_SINGLE_RESPAWN_MS;
		aSlots[s].m_profile.m_bNoRespawn = false;
		SetProfileHudTag(aSlots[s].m_profile, "F18");
		aSlots[s].m_nWingIndex = s - 1;
	}
#endif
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
	if(IsFighterJetRole(slot.m_profile.m_eRole))
		slot.m_eState = AIRSLOT_EMPTY;
	else if(slot.m_profile.m_eRole == AIRUNIT_ROLE_AMBIENT_PATROL && !s_bAmbientPatrolEnabled)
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
	slot.m_nAiFlarePairsLeft = 0;
	slot.m_nNextAiFlareMs = 0;
	slot.m_nEvadeSign = ((slot.m_nWingIndex & 1) == 0) ? 1 : -1;
	slot.m_bHasCustomSpawn = false;
	slot.m_vecCustomSpawnPos = CVector(0.0f, 0.0f, 0.0f);
	slot.m_vecCustomSpawnFwd = CVector(0.0f, 1.0f, 0.0f);
	slot.m_bEventForceDisengage = false;
	slot.m_bPendingDespawn = false;
	slot.m_nSavedVehRef = -1;
	slot.m_nSavedPilotRef = -1;
	slot.m_pGearHiddenRwObj = nil;
}

void
CAirUnitMgr::CleanupSlotEntities(CAirUnitSlot &slot)
{
	CVehicle *pVeh = slot.m_pVehicle;
	CPed *pPilot = slot.m_pPilot;
	bool bVehValid = (pVeh != nil && IsVehiclePointerValid(pVeh));
	bool bPilotValid = (pPilot != nil && pPilot->IsPointerValid());
	SetAirUnitEntityRef(slot.m_pVehicle, (CVehicle*)nil);
	SetAirUnitEntityRef(slot.m_pPilot, (CPed*)nil);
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

void
CAirUnitMgr::EnsurePatrolPathLoaded(void)
{
	if(s_pLoopPathNodes == nil){
		s_pLoopPathNodes = CPlane::LoadPath("data\\paths\\flight2.dat", s_nLoopPathNodes, s_fLoopPathTotalLen, true);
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

CVector
CAirUnitMgr::SamplePatrolPoint(float pathDist, float altOffset, int32 &inOutNodeHint)
{
	if(!s_pLoopPathNodes || s_nLoopPathNodes < 2 || s_fLoopPathTotalLen <= 1.0f)
		return CVector(0.0f, 0.0f, 120.0f);

	while(pathDist < 0.0f)
		pathDist += s_fLoopPathTotalLen;
	while(pathDist >= s_fLoopPathTotalLen)
		pathDist -= s_fLoopPathTotalLen;

	int32 cur = inOutNodeHint;
	if(cur < 0 || cur >= s_nLoopPathNodes)
		cur = 0;

	int32 guard = 0;
	while(guard < s_nLoopPathNodes){
		int32 next = (cur + 1) % s_nLoopPathNodes;
		float t0 = s_pLoopPathNodes[cur].t;
		float t1 = (next > 0) ? s_pLoopPathNodes[next].t : s_fLoopPathTotalLen;
		if(pathDist >= t0 && pathDist <= t1){
			inOutNodeHint = cur;
			float segLen = t1 - t0;
			float f = (segLen > 0.001f) ? Clamp((pathDist - t0) / segLen, 0.0f, 1.0f) : 0.0f;
			CVector p = (1.0f - f) * s_pLoopPathNodes[cur].p + f * s_pLoopPathNodes[next].p;
			p.z += altOffset;
			return p;
		}
		cur = next;
		guard++;
	}

	CVector fallback = s_pLoopPathNodes[0].p;
	fallback.z += altOffset;
	return fallback;
}

float
CAirUnitMgr::PickSafeRespawnPathDist(float altOffset)
{
	if(!s_pLoopPathNodes || s_nLoopPathNodes < 2 || s_fLoopPathTotalLen <= 1.0f)
		return 0.0f;

	CVector camPos = TheCamera.GetPosition();
	int32 startIdx = CGeneral::GetRandomNumber() % s_nLoopPathNodes;
	float bestDistSq = -1.0f;
	float bestPathT = s_pLoopPathNodes[startIdx].t;

	for(int32 k = 0; k < s_nLoopPathNodes; k++){
		int32 idx = (startIdx + k * 7) % s_nLoopPathNodes;
		CVector pt = s_pLoopPathNodes[idx].p;
		pt.z += altOffset;
		float dSq = (pt - camPos).MagnitudeSqr2D();
		if(dSq > SQR(AIR_UNIT_RESPAWN_SAFE_DIST))
			return s_pLoopPathNodes[idx].t;
		if(dSq > bestDistSq){
			bestDistSq = dSq;
			bestPathT = s_pLoopPathNodes[idx].t;
		}
	}
	return bestPathT;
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

static RpAtomic *
HideF18GearNamedAtomicsCB(RpAtomic *atomic, void *)
{
	RwFrame *f = RpAtomicGetFrame(atomic);
	for(int32 depth = 0; f && depth < 3; depth++, f = RwFrameGetParent(f)){
		if(HasGearKeywordCI(GetFrameNodeName(f))){
			RpAtomicSetFlags(atomic, 0);
			break;
		}
	}
	return atomic;
}

static void
HideAiF18LandingGear(CAutomobile *pJet)
{
	if(!pJet || !pJet->m_rwObject)
		return;
	static const int32 kAllWheelNodes[6] = {
		CAR_WHEEL_RF, CAR_WHEEL_RM, CAR_WHEEL_RB,
		CAR_WHEEL_LF, CAR_WHEEL_LM, CAR_WHEEL_LB
	};
	for(int32 w = 0; w < 6; w++){
		if(pJet->m_aCarNodes[kAllWheelNodes[w]])
			HideFrameHierarchyRecursive(pJet->m_aCarNodes[kAllWheelNodes[w]], nil);
	}
	RpClumpForAllAtomics((RpClump*)pJet->m_rwObject, HideF18GearNamedAtomicsCB, nil);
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
	CPlayerPed *pPlayer = FindPlayerPed();
	CVehicle *pPlayerVeh = FindPlayerVehicle();
	int32 wantedLv = (pPlayer && pPlayer->m_pWanted && !pPlayer->m_pWanted->IsIgnored())
		? pPlayer->m_pWanted->GetWantedLevel() : 0;

	bool bValidPlayerAlive = (pPlayer && pPlayer->GetPedState() != PED_DEAD && pPlayer->GetPedState() != PED_ARRESTED);
	bool bInFixedWing = bValidPlayerAlive && pPlayerVeh && CVehicle::IsFixedWingAircraft(pPlayerVeh);
#ifdef ACE_COMBAT_FLIGHT_MODEL
	bool bHasAceSpec = (pPlayerVeh && CVehicle::GetAircraftSpec(pPlayerVeh) != nil);
	bool bAirborneNow = bInFixedWing &&
		(bHasAceSpec ? CVehicle::IsAirborneAceCombatVehicle(pPlayerVeh) : (pPlayerVeh->GetPosition().z > 24.0f));
#else
	bool bAirborneNow = bInFixedWing && (pPlayerVeh->GetPosition().z > 24.0f);
#endif

	if(!s_bWantedDogfightEnabled || wantedLv < 6 || !bValidPlayerAlive){
		if(s_bScrambleEngaged)
			ResetGuardCommsState(true);
		s_bScrambleEngaged = false;
		s_nAirborneQualifiedMs = 0;
	}else if(bAirborneNow){
		s_nLastFixedWingActiveMs = nowMs;
		s_nAirborneQualifiedMs += (uint32)(dtSec * 1000.0f + 0.5f);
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

bool
CAirUnitMgr::SpawnSlotUnit(CAirUnitSlot &slot)
{
	int32 vehModel = slot.m_profile.m_nVehModelId;
	int32 pilotModel = slot.m_profile.m_nPilotModelId;
	if(vehModel < 0 || pilotModel < 0)
		return false;

	bool bIsFighterJet = IsFighterJetRole(slot.m_profile.m_eRole);
	if(!bIsFighterJet){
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
		if(s_nFsfaInDir < 0){
			uint32 fsfaOff = 0, fsfaSz = 0;
			s_nFsfaInDir = (CStreaming::ms_pExtraObjectsDir &&
			                CStreaming::ms_pExtraObjectsDir->FindItem("FSfa", fsfaOff, fsfaSz)) ? 1 : 0;
		}
		CBaseModelInfo *pSpecMi = CModelInfo::GetModelInfo(MI_SPECIAL21);
		bool bSlotOwnedByOther = (pSpecMi && pSpecMi->GetModelName()[0] != '\0' &&
		                          CGeneral::faststricmp(pSpecMi->GetModelName(), "FSfa") != 0 &&
		                          pSpecMi->GetNumRefs() > 0);
		if(s_nFsfaInDir == 1 && !CCutsceneMgr::IsRunning() && !bSlotOwnedByOther){
			if(pSpecMi && !CGeneral::faststricmp(pSpecMi->GetModelName(), "FSfa") && CStreaming::HasModelLoaded(MI_SPECIAL21))
				bPilotLoaded = true;
			else
				CStreaming::RequestSpecialModel(MI_SPECIAL21, "FSfa", 0);
		}else{
			pilotModel = MI_SWAT;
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

	float startPathDist = 0.0f;
	int32 nodeHint = 0;
	CVector spawnPos(0.0f, 0.0f, 320.0f);
	CVector fwd(0.0f, 1.0f, 0.0f);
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
	if(vehModel == MI_SKIMMER){
		CBoat *pBoat = new CBoat(vehModel, MISSION_VEHICLE);
		if(!pBoat)
			return false;
		pBoat->m_fMovingSpeed = 0.25f;
		pBoat->bBoatInWater = false;
		pBoat->bPropellerInWater = false;
		pBoat->bTouchingWater = false;
		pBoat->m_bIsAnchored = false;
		pVeh = pBoat;
	}else if(bIsFighterJet){
		CAutomobile *pAuto = new CAutomobile(vehModel, MISSION_VEHICLE);
		if(!pAuto)
			return false;
		pAuto->m_nDoorLock = CARLOCK_LOCKED;
		HideAiF18LandingGear(pAuto);
#ifdef ACE_COMBAT_FLIGHT_MODEL
		CVehicle::SetAceCombatThrottle(pAuto, 0.92f);
#endif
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
	float speedUnits = spawnMps / 50.0f;
	pVeh->m_vecMoveSpeed = fwd * speedUnits;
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
	slot.m_pGearHiddenRwObj = bIsFighterJet ? pVeh->m_rwObject : nil;
	slot.m_fPathDist = startPathDist;
	slot.m_nCurPathNode = nodeHint;
	slot.m_fCurrentBank = 0.0f;
	slot.m_fCurrentMps = spawnMps;
	slot.m_fBurnPitchOffset = 0.0f;
	slot.m_nWreckTimeMs = 0;
	slot.m_nRespawnReadyMs = 0;
	slot.m_bPilotLost = false;
	uint32 nowSpawnMs = CTimer::GetTimeInMilliseconds();
	slot.m_eTactic = AI_TAC_INTERCEPT;
	slot.m_nTacticEndMs = nowSpawnMs + 2500;
	slot.m_nExtendHardEndMs = 0;
	slot.m_fLockOnPlayerSec = 0.0f;
	uint32 initBackoff = (uint32)Min(5000, Max(0, 5000 - slot.m_nWingIndex * 1500));
	slot.m_nLastMissileFireMs = (nowSpawnMs > initBackoff) ? (nowSpawnMs - initBackoff) : 1u;
	slot.m_nLastFlareMs = 0;
	slot.m_nAiFlarePairsLeft = 0;
	slot.m_nNextAiFlareMs = 0;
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
		if(s_aSlots[i].m_bConfigured && s_aSlots[i].m_pVehicle == pVeh)
			return &s_aSlots[i];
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
	ConfigureDefaultSlots(s_aSlots);
	for(int32 i = 0; i < MAX_AIR_UNITS; i++)
		ResetSlotRuntime(s_aSlots[i]);
	EnsurePatrolPathLoaded();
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

int32
CAirUnitMgr::SpawnEventFighter(int32 vehModelId, eFighterAiDifficulty diff, int32 wingIdx,
	bool bNoRespawn, float maxHealth, float expDamageScale,
	const char *szHudTag, int32 pilotModelId, uint32 respawnMs,
	const CVector *pSpawnPos, const CVector *pSpawnFwd)
{
	if(!s_bInitialised || vehModelId < 0 || vehModelId >= MODELINFOSIZE ||
	   !CModelInfo::GetModelInfo(vehModelId) || !CModelInfo::IsCarModel(vehModelId))
		return -1;
	for(int32 s = AIR_EVENT_SLOT_BEGIN; s < MAX_AIR_UNITS; s++){
		CAirUnitSlot &slot = s_aSlots[s];
		if(slot.m_bConfigured || slot.m_eState != AIRSLOT_EMPTY)
			continue;
		slot.m_bConfigured = true;
		slot.m_profile.m_eRole = AIRUNIT_ROLE_EVENT_FIGHTER;
		slot.m_profile.m_eAiDifficulty = diff;
		slot.m_profile.m_nVehModelId = vehModelId;
		slot.m_profile.m_nPilotModelId = (pilotModelId >= 0) ? pilotModelId : MI_SPECIAL21;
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
	ResetGuardCommsState(true);
	for(int32 i = 0; i < MAX_AIR_UNITS; i++){
		CleanupSlotEntities(s_aSlots[i]);
		s_aSlots[i].m_bConfigured = false;
		s_aSlots[i].m_eState = AIRSLOT_EMPTY;
	}
	FreePatrolPath();
	s_bInitialised = false;
}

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

		// Rebind managed vehicle & pilot after instant replay pool restore
		if((slot.m_eState == AIRSLOT_ACTIVE || slot.m_eState == AIRSLOT_WRECKED) &&
		   (!slot.m_pVehicle || !IsVehiclePointerValid(slot.m_pVehicle)) && slot.m_nSavedVehRef != -1){
			CVehicle *pReboundVeh = CPools::GetVehicle(slot.m_nSavedVehRef);
			if(pReboundVeh && pReboundVeh->GetModelIndex() == slot.m_profile.m_nVehModelId){
				pReboundVeh->CleanUpOldReference((CEntity**)&slot.m_pVehicle);
				SetAirUnitEntityRef(slot.m_pVehicle, pReboundVeh);
				if(IsFighterJetRole(slot.m_profile.m_eRole)){
					HideAiF18LandingGear((CAutomobile*)pReboundVeh);
					slot.m_pGearHiddenRwObj = pReboundVeh->m_rwObject;
				}
				CPed *pReboundPilot = (slot.m_nSavedPilotRef != -1) ? CPools::GetPed(slot.m_nSavedPilotRef) : pReboundVeh->pDriver;
				if(pReboundPilot && pReboundPilot->IsPointerValid()){
					pReboundPilot->CleanUpOldReference((CEntity**)&slot.m_pPilot);
					SetAirUnitEntityRef(slot.m_pPilot, pReboundPilot);
				}
			}else{
				slot.m_nSavedVehRef = -1;
				slot.m_nSavedPilotRef = -1;
			}
		}

		switch(slot.m_eState){
		case AIRSLOT_REQUESTING:
			SpawnSlotUnit(slot);
			break;

		case AIRSLOT_ACTIVE: {
			if(slot.m_bPendingDespawn){
				CleanupSlotEntities(slot);
				if(slot.m_profile.m_bNoRespawn || slot.m_bEventForceDisengage)
					slot.m_bConfigured = false;
				slot.m_bEventForceDisengage = false;
				slot.m_bPendingDespawn = false;
				slot.m_eState = AIRSLOT_EMPTY;
				break;
			}
			if(!slot.m_pVehicle || !IsVehiclePointerValid(slot.m_pVehicle)){
				SetAirUnitEntityRef(slot.m_pVehicle, (CVehicle*)nil);
				CleanupSlotEntities(slot);
				slot.m_eState = AIRSLOT_COOLDOWN;
				slot.m_nRespawnReadyMs = now + slot.m_profile.m_nRespawnMs;
				break;
			}

			CVehicle *pVeh = slot.m_pVehicle;
			// If player hijacked this unit, detach from slot and schedule respawn
			if(pVeh->GetStatus() == STATUS_PLAYER || pVeh == FindPlayerVehicle()){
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
				if(slot.m_pPilot && slot.m_pPilot->IsPointerValid() && slot.m_pPilot->CharCreatedBy == MISSION_CHAR)
					slot.m_pPilot->CharCreatedBy = RANDOM_CHAR;
				SetAirUnitEntityRef(slot.m_pVehicle, (CVehicle*)nil);
				SetAirUnitEntityRef(slot.m_pPilot, (CPed*)nil);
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
			if(!slot.m_bPilotLost){
				if(!pVeh->pDriver || !pVeh->pDriver->IsPointerValid() || pVeh->pDriver->GetPedState() == PED_DEAD){
					slot.m_bPilotLost = true;
					pVeh->bEngineOn = false;
				}
			}

			// If ambient patrol disabled mid-flight, despawn cleanly once away from camera
			if(slot.m_profile.m_eRole == AIRUNIT_ROLE_AMBIENT_PATROL && !s_bAmbientPatrolEnabled){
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
				slot.m_eState = AIRSLOT_WRECKED;
				slot.m_nWreckTimeMs = now;
				slot.m_nRespawnReadyMs = now + slot.m_profile.m_nRespawnMs;
			}
			break;
		}

		case AIRSLOT_WRECKED: {
			bool bVehValid = (slot.m_pVehicle != nil && IsVehiclePointerValid(slot.m_pVehicle));
			if(!bVehValid){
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

	if(!s_pLoopPathNodes || s_nLoopPathNodes < 2 || s_fLoopPathTotalLen <= 1.0f)
		return false;

	float dtSec = CTimer::GetTimeStepInSeconds();
	if(dtSec <= 0.0f)
		return true;

	float cruiseMps = pSlot->m_profile.m_fCruiseSpeedKmh / 3.6f;
	bool bBurning = (pBoat->m_fHealth < 250.0f);
	if(bBurning){
		cruiseMps *= 0.85f;
		pSlot->m_fBurnPitchOffset = Min(pSlot->m_fBurnPitchOffset + dtSec * 14.0f, 35.0f);
	}else{
		pSlot->m_fBurnPitchOffset = 0.0f;
	}

	pSlot->m_fPathDist += cruiseMps * dtSec;
	while(pSlot->m_fPathDist >= s_fLoopPathTotalLen)
		pSlot->m_fPathDist -= s_fLoopPathTotalLen;

	float altOff = pSlot->m_profile.m_fAltOffset - pSlot->m_fBurnPitchOffset;
	CVector curPos = SamplePatrolPoint(pSlot->m_fPathDist, altOff, pSlot->m_nCurPathNode);
	int32 h1 = pSlot->m_nCurPathNode;
	CVector frontPos = SamplePatrolPoint(pSlot->m_fPathDist + 28.0f, altOff, h1);
	int32 h2 = h1;
	CVector aheadPos = SamplePatrolPoint(pSlot->m_fPathDist + 68.0f, altOff, h2);

	CVector fwd = frontPos - curPos;
	if(fwd.MagnitudeSqr() > 0.001f)
		fwd.Normalise();
	else
		fwd = pBoat->GetForward();

	if(bBurning){
		fwd.z -= 0.14f;
		fwd.Normalise();
	}

	CVector fwd2 = aheadPos - curPos;
	if(fwd2.MagnitudeSqr() > 0.001f)
		fwd2.Normalise();
	else
		fwd2 = fwd;

	CVector turnCross = CrossProduct(fwd, fwd2);
	float targetBank = Clamp(turnCross.z * 3.8f, -0.55f, 0.55f);
	if(bBurning){
		float wobble = Sin((float)(CTimer::GetTimeInMilliseconds() % 6283) * 0.005f) * 0.25f;
		targetBank += wobble;
	}
	float bankLerp = Min(1.0f, dtSec * 3.2f);
	pSlot->m_fCurrentBank += (targetBank - pSlot->m_fCurrentBank) * bankLerp;

	CVector baseRight = CrossProduct(fwd, CVector(0.0f, 0.0f, 1.0f));
	if(baseRight.MagnitudeSqr() > 0.001f)
		baseRight.Normalise();
	else
		baseRight = CVector(1.0f, 0.0f, 0.0f);
	CVector baseUp = CrossProduct(baseRight, fwd);
	baseUp.Normalise();
	float sinBank = Sin(pSlot->m_fCurrentBank);
	float cosBank = Cos(pSlot->m_fCurrentBank);
	CVector right = baseRight * cosBank + baseUp * sinBank;
	right.Normalise();
	CVector up = CrossProduct(right, fwd);
	up.Normalise();

	pBoat->GetMatrix().GetRight() = right;
	pBoat->GetMatrix().GetForward() = fwd;
	pBoat->GetMatrix().GetUp() = up;
	pBoat->GetMatrix().GetPosition() = curPos;

	float speedGameUnits = cruiseMps / 50.0f;
	pBoat->m_vecMoveSpeed = fwd * speedGameUnits;
	pBoat->m_vecTurnSpeed = CVector(0.0f, 0.0f, 0.0f);
	pBoat->m_fMovingSpeed = 0.25f;
	pBoat->m_fGasPedal = 1.0f;
	pBoat->m_fSteerAngle = Clamp(-pSlot->m_fCurrentBank * 0.7f, -0.5f, 0.5f);
	pBoat->bBoatInWater = false;
	pBoat->bPropellerInWater = false;
	pBoat->bIsInWater = false;
	pBoat->bEngineOn = true;

	// Update sector placement without mutating ms_listMovingEntityPtrs mid-traversal
	pBoat->bHasContacted = false;
	pBoat->bIsInSafePosition = true;
	pBoat->bWasPostponed = false;
	pBoat->bHasHitWall = false;
	pBoat->m_nCollisionRecords = 0;
	pBoat->bHasCollided = false;
	pBoat->m_nDamagePieceType = 0;
	pBoat->m_fDamageImpulse = 0.0f;
	pBoat->m_pDamageEntity = nil;

	pBoat->GetMatrix().UpdateRW();
	pBoat->UpdateRwFrame();
	pBoat->RemoveAndAdd();

	if(pBoat->pDriver && pBoat->pDriver->IsPointerValid()){
		pBoat->pDriver->SetPedPositionInCar();
		pBoat->pDriver->GetMatrix().UpdateRW();
		pBoat->pDriver->UpdateRwFrame();
		pBoat->pDriver->RemoveAndAdd();
		pBoat->pDriver->bIsInSafePosition = true;
	}

	return true;
}

bool
CAirUnitMgr::ProcessManagedFighterFlight(CAutomobile *pJet)
{
	if(!s_bInitialised || !pJet)
		return false;
	CAirUnitSlot *pSlot = FindSlotByVehicle(pJet);
	if(!pSlot || pSlot->m_eState != AIRSLOT_ACTIVE || !IsFighterJetRole(pSlot->m_profile.m_eRole))
		return false;

	if(pJet->GetStatus() == STATUS_WRECKED || pSlot->m_bPilotLost)
		return false;

	float dtSec = CTimer::GetTimeStepInSeconds();
	if(dtSec <= 0.0f)
		return true;

	if(pJet->m_rwObject && pJet->m_rwObject != pSlot->m_pGearHiddenRwObj){
		HideAiF18LandingGear(pJet);
		pSlot->m_pGearHiddenRwObj = pJet->m_rwObject;
	}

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
		if(cfg.flarePairs > 0 && cfg.flareCooldownMs > 0 &&
		   (pSlot->m_nLastFlareMs == 0 || nowMs - pSlot->m_nLastFlareMs >= cfg.flareCooldownMs)){
			pSlot->m_nLastFlareMs = nowMs;
			pSlot->m_nAiFlarePairsLeft = cfg.flarePairs;
			pSlot->m_nNextAiFlareMs = nowMs;
		}
	}

#ifdef FIGHTER_MISSILES
	if(!bCrippled && pSlot->m_nAiFlarePairsLeft > 0 && nowMs >= pSlot->m_nNextAiFlareMs){
		CFighterFlares::SpawnAiBurst(pJet);
		pSlot->m_nAiFlarePairsLeft--;
		pSlot->m_nNextAiFlareMs = nowMs + 280;
	}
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

	if(bCrippled){
		targetMps *= 0.85f;
		aiThrottle = Min(aiThrottle, 0.55f);
		pSlot->m_fBurnPitchOffset = Min(pSlot->m_fBurnPitchOffset + dtSec * 0.42f, 0.60f);
		desiredDir.z -= pSlot->m_fBurnPitchOffset;
	}else{
		pSlot->m_fBurnPitchOffset = 0.0f;
	}

	if(desiredDir.MagnitudeSqr() > 0.001f)
		desiredDir.Normalise();
	else
		desiredDir = myFwd;

	// Full airspace look-ahead anti-collision separation + vertical stagger
	int32 mySlotIdx = (int32)(pSlot - s_aSlots);
	CVector totalRepulse(0.0f, 0.0f, 0.0f);
	bool bEmergencySep = false;
	float mySpeedMps = pJet->m_vecMoveSpeed.Magnitude() * 50.0f;
	CVector myLookPos = myPos + myFwd * (Max(mySpeedMps, targetMps) * 0.85f);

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
		float sepDist = sep.Magnitude();
		if(sepDist > 260.0f)
			continue;

		CVector otherLookPos = otherPos + otherVelMps * 0.85f;
		CVector lookSep = myLookPos - otherLookPos;
		float lookDist = lookSep.Magnitude();
		float riskDist = Min(sepDist, lookDist);

		const float kSepRadius = 105.0f;
		if(riskDist < kSepRadius){
			CVector pushVec = (lookDist < sepDist && lookDist > 0.5f) ? lookSep : sep;
			float pushLen = pushVec.Magnitude();
			CVector pushDir;
			if(pushLen > 0.25f){
				pushDir = pushVec * (1.0f / pushLen);
			}else{
				float sign = (mySlotIdx < i) ? 1.0f : -1.0f;
				pushDir = CVector(sign * 0.8f, 0.0f, sign * 0.6f);
				pushDir.Normalise();
			}
			float urg = (kSepRadius - riskDist) / kSepRadius;
			float yieldMult = (mySlotIdx > i) ? 1.15f : 0.65f;
			float vertBreak = ((mySlotIdx & 1) ? 1.0f : -1.0f) * (0.28f * urg);
			totalRepulse += pushDir * (urg * yieldMult) + CVector(0.0f, 0.0f, vertBreak);
			if(riskDist < 48.0f)
				bEmergencySep = true;
		}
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

	// 95m hard floor terrain/sea avoidance
	float waterZ = 0.0f, floorZ = 0.0f;
	float probeX = myPos.x + myFwd.x * 90.0f;
	float probeY = myPos.y + myFwd.y * 90.0f;
	if(probeX > WORLD_MIN_X && probeX < WORLD_MAX_X && probeY > WORLD_MIN_Y && probeY < WORLD_MAX_Y){
		float gz = CWorld::FindGroundZForCoord(probeX, probeY);
		floorZ = Max(0.0f, gz);
	}else if(CWaterLevel::GetOpenSeaLevelNoWaves(myPos.x, myPos.y, myPos.z, &waterZ)){
		floorZ = waterZ;
	}

	if(!bCrippled && myPos.z < floorZ + 95.0f){
		float pullUp = Clamp((floorZ + 95.0f - myPos.z) / 55.0f, 0.0f, 1.0f);
		desiredDir = desiredDir * (1.0f - pullUp) + CVector(myFwd.x * 0.5f, myFwd.y * 0.5f, 0.85f) * pullUp;
		desiredDir.Normalise();
		maxTurnDeg = Max(maxTurnDeg, 52.0f);
	}

	float alignDot = Clamp(DotProduct(myFwd, desiredDir), -1.0f, 1.0f);
	float angle = Acos(alignDot);
	float turnDemand = (pSlot->m_eTactic != AI_TAC_DISENGAGE) ? Clamp(angle / DEGTORAD(25.0f), 0.0f, 1.0f) : 0.0f;
	CVector newFwd = myFwd;
	if(angle > 0.001f){
		CVector perp = desiredDir - myFwd * alignDot;
		if(perp.MagnitudeSqr() > 0.0001f){
			perp.Normalise();
			float step = Min(angle, DEGTORAD(maxTurnDeg) * dtSec);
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
		if(speedDelta > 6.0f)
			aiThrottle = Max(aiThrottle, 0.96f);
		else if(speedDelta < -8.0f)
			aiThrottle = Min(aiThrottle, 0.50f);
	}

	CVector turnCross = CrossProduct(myFwd, desiredDir);
	float desiredBank = Clamp(turnCross.z * 2.9f, -1.28f, 1.28f);
	if(bCrippled)
		pSlot->m_fCurrentBank += dtSec * 2.8f * (float)pSlot->m_nEvadeSign;
	else
		pSlot->m_fCurrentBank += (desiredBank - pSlot->m_fCurrentBank) * Min(1.0f, dtSec * 4.2f);

	CVector flatRight = CrossProduct(newFwd, CVector(0.0f, 0.0f, 1.0f));
	if(flatRight.MagnitudeSqr() > 0.0001f) flatRight.Normalise(); else flatRight = CVector(1.0f, 0.0f, 0.0f);
	CVector flatUp = CrossProduct(flatRight, newFwd);
	flatUp.Normalise();

	float sb = Sin(pSlot->m_fCurrentBank), cb = Cos(pSlot->m_fCurrentBank);
	CVector right = flatRight * cb + flatUp * sb;
	right.Normalise();
	CVector up = CrossProduct(right, newFwd);
	up.Normalise();

	CVector newPos = myPos + newFwd * (pSlot->m_fCurrentMps * dtSec);
	pJet->GetMatrix().GetRight()    = right;
	pJet->GetMatrix().GetForward()  = newFwd;
	pJet->GetMatrix().GetUp()       = up;
	pJet->GetMatrix().GetPosition() = newPos;
	pJet->m_vecMoveSpeed = newFwd * (pSlot->m_fCurrentMps / 50.0f);
	pJet->m_vecTurnSpeed = CVector(0.0f, 0.0f, 0.0f);
	pJet->bEngineOn = true;
	pJet->bIsInSafePosition = true;
#ifdef ACE_COMBAT_FLIGHT_MODEL
	CVehicle::SetAceCombatThrottle(pJet, aiThrottle);
#endif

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
#ifdef ACE_COMBAT_FLIGHT_MODEL
	bool bPlayerAirborneOrFast = (pPlayerVeh && (CVehicle::IsAirborneAceCombatVehicle(pPlayerVeh) || playerSpeedMps > 18.0f));
#else
	bool bPlayerAirborneOrFast = (pPlayerVeh && (pPlayerVeh->GetPosition().z > 24.0f || playerSpeedMps > 18.0f));
#endif
	bool bInLockWindow = !bCrippled && bPlayerFixedWing && bPlayerAirborneOrFast && pSlot->m_eTactic == AI_TAC_ATTACK &&
		distToPlayer >= cfg.fireMinDist && distToPlayer <= cfg.fireMaxDist;
	if(bInLockWindow){
		float aimDot = DotProduct(newFwd, dirToPlayer);
		float cosHalfCone = Cos(DEGTORAD(cfg.lockConeDeg));
		if(aimDot >= cosHalfCone){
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
#ifdef ACE_COMBAT_FLIGHT_MODEL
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
#endif
				mslMat.GetPosition() += newFwd * 1.6f;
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
                               CAirUnitSlot *slots, CVector *pOutHit)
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

		CVector tPos = pVeh->GetPosition();
		float proj = (segSqr > 0.0001f) ? Clamp(DotProduct(tPos - p0, seg) / segSqr, 0.0f, 1.0f) : 1.0f;
		CVector closest = p0 + seg * proj;
		if((tPos - closest).MagnitudeSqr() <= radiusSq && proj < bestProj){
			bestProj = proj;
			bestVeh = pVeh;
			bestHit = closest;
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
	return FindClosestAirUnitAlongSegment(p0, p1, proxRadius, pIgnore, s_aSlots, pOutHit) != nil;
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
		uint32 now = CTimer::GetTimeInMilliseconds();
		pSlot->m_eState = AIRSLOT_WRECKED;
		pSlot->m_nWreckTimeMs = now;
		pSlot->m_nRespawnReadyMs = now + pSlot->m_profile.m_nRespawnMs;
	}
}

#endif // AIR_UNIT_MANAGER

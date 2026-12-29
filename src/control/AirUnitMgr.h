#ifndef __GTA_AIRUNITMGR_H__
#define __GTA_AIRUNITMGR_H__

#include "common.h"
#include "WeaponType.h"
#include "ModelIndices.h"

#ifdef AIR_UNIT_MANAGER

#ifdef AIR_VIGILANTE_MISSION
#include "AirVigRules.h"
#endif

class CEntity;
class CVehicle;
class CAutomobile;
class CBoat;
class CPed;
namespace Comms { struct Channel; }

enum eFighterAiDifficulty
{
	AI_DIFF_NORMAL = 0, // Default for 6-star interceptors: fun & fair for regular players
	AI_DIFF_HARD   = 1, // Challenging dogfight maneuvering & occasional defensive flares
	AI_DIFF_ACE    = 2  // Ace-level lead pursuit, high-G break turns, frequent flares & agile missiles
};

enum eFighterAiTactic
{
	AI_TAC_INTERCEPT = 0,
	AI_TAC_ATTACK,
	AI_TAC_EXTEND,
	AI_TAC_EVADE,
	AI_TAC_DISENGAGE,
#ifdef AIR_VIGILANTE_MISSION
	AI_TAC_ESCORT,
#endif
};

enum eAirUnitRole
{
	AIRUNIT_ROLE_NONE = 0,
	AIRUNIT_ROLE_AMBIENT_PATROL,
	AIRUNIT_ROLE_WANTED_HELI,
	AIRUNIT_ROLE_WANTED_FIGHTER,
	AIRUNIT_ROLE_EVENT_FIGHTER,
	AIRUNIT_ROLE_ROUTE_PATROL,
#ifdef AIR_VIGILANTE_MISSION
	AIRUNIT_ROLE_EVENT_CORRIDOR,
	AIRUNIT_ROLE_EVENT_ESCORT,
	AIRUNIT_ROLE_EVENT_INTERCEPT,
#endif
};

// 0-based corridor indices (0..9); route bitmasks use (1u << corridorId) within 0x3FFu
enum eAirCorridorId
{
	AIR_CORRIDOR_NONE = -1,
	AIR_CORRIDOR_R1_SE_AIRPORT = 0,
	AIR_CORRIDOR_R2_N_TO_S_EASTBAY,
	AIR_CORRIDOR_R3_SW_PORT_LOW,
	AIR_CORRIDOR_R4_W_BAXTER_COAST,
	AIR_CORRIDOR_R5_E_OFFSHORE_BVR,
	AIR_CORRIDOR_R6_NW_SE_HIGH,
	AIR_CORRIDOR_R7_CENTRAL_BAY_LOW,
	AIR_CORRIDOR_R8_EAST_BEACH_LOW,
	AIR_CORRIDOR_R9_ORBIT_AIRPORT_WEST,
	AIR_CORRIDOR_R10_ORBIT_EASTBAY_CAP,
	NUM_AIR_CORRIDORS
};

enum eAirUnitSlotState
{
	AIRSLOT_EMPTY = 0,
	AIRSLOT_REQUESTING,
	AIRSLOT_ACTIVE,
	AIRSLOT_WRECKED,
	AIRSLOT_COOLDOWN
};

struct CAirUnitProfile
{
	eAirUnitRole m_eRole;
	eFighterAiDifficulty m_eAiDifficulty;
	int32 m_nVehModelId;
	int32 m_nPilotModelId;
	int32 m_nPilotPedType;
	float m_fMaxHealth;
	float m_fExplosionDamageScale;
	float m_fCruiseSpeedKmh;
	float m_fAltOffset;
	uint32 m_nRespawnMs;
	bool m_bNoRespawn;
	int32 m_nCorridorId;
	bool m_bCorridorReverse;
	bool m_bDespawnOnRouteEnd;
	float m_fEntryPathDist;
	char m_szHudTag[8];
};

struct CAirUnitSlot
{
	bool m_bConfigured;
	CAirUnitProfile m_profile;
	eAirUnitSlotState m_eState;
	CVehicle *m_pVehicle;
	CPed *m_pPilot;
	float m_fPathDist;
	int32 m_nCurPathNode;
	float m_fCurrentBank;
	float m_fCurrentMps;
	float m_fBurnPitchOffset;
	uint32 m_nWreckTimeMs;
	uint32 m_nRespawnReadyMs;
	uint32 m_nPilotRequestMs;
	bool m_bPilotLost;
	int32 m_nWingIndex;
	eFighterAiTactic m_eTactic;
	uint32 m_nTacticEndMs;
	uint32 m_nExtendHardEndMs;
	uint32 m_nEvadeCooldownEndMs;
	float m_fLockOnPlayerSec;
	uint32 m_nLastMissileFireMs;
	uint32 m_nLastFlareMs;
	int8 m_nEvadeSign;
	bool m_bHasCustomSpawn;
	CVector m_vecCustomSpawnPos;
	CVector m_vecCustomSpawnFwd;
	bool m_bEventForceDisengage;
	bool m_bPendingDespawn;
	bool m_bRouteCompleted;
	int32 m_nSavedVehRef;
	int32 m_nSavedPilotRef;
	RwObject *m_pGearHiddenRwObj;
#ifdef AIR_VIGILANTE_MISSION
	AirVig::Key m_vigilanteKey;
	AirVig::Key m_vigilanteLead;
	bool m_vigilanteArmedHeli;
	bool m_bVigilanteDefeated;
	bool m_bVigilantePilotClaimed;
	uint32 m_vigilanteLastBurstMs;
#endif
};

class CAirUnitMgr
{
	static CAirUnitSlot s_aSlots[MAX_AIR_UNITS];
	static bool s_bInitialised;

	static void ResetSlotRuntime(CAirUnitSlot &slot);
	static void CleanupSlotEntities(CAirUnitSlot &slot);
	static void EnsurePatrolPathLoaded(void);
	static void FreePatrolPath(void);
	static CVector SamplePatrolPoint(float pathDist, float altOffset, int32 &inOutNodeHint);
	static float PickSafeRespawnPathDist(float altOffset);
	static bool SpawnSlotUnit(CAirUnitSlot &slot);
	static CAirUnitSlot *FindSlotByVehicle(const CVehicle *pVeh);
#ifdef AIR_VIGILANTE_MISSION
	static const CAirUnitSlot *FindVigilanteSlot(AirVig::Key key);
	static bool ProcessVigilanteEscort(CAutomobile *jet, CAirUnitSlot &slot, float dtSec);
#endif
	static void ConfigureRouteUnit(CAirUnitSlot &slot, eAirUnitRole role, int32 corridorId,
		int32 vehModelId, float cruiseSpeedKmh, float altOffset, bool reverse, float entryDist,
		bool noRespawn, bool despawnOnEnd, float maxHealth, float expDamageScale,
		const char *hudTag, int32 pilotModelId, uint32 respawnMs);

public:
	static void Init(void);
	static void Shutdown(void);
	static void Update(void);
	static const Comms::Channel &GuardChannel();
#ifdef GTA_REPLAY
	static void SaveForReplay(void);
	static void RestoreAfterReplay(void);
#endif

	static bool ProcessManagedBoatFlight(CBoat *pBoat);
	static bool ProcessManagedFighterFlight(CAutomobile *pJet);
	static bool IsPendingDespawn(const CVehicle *pVeh);
	static void SetWantedDogfightEnabled(bool bEnabled);
	static bool IsWantedDogfightEnabled(void);
	static void SetAmbientPatrolEnabled(bool bEnabled);
	static bool IsAmbientPatrolEnabled(void);
	static void SetRouteTrafficEnabled(bool bEnabled);
	static bool IsRouteTrafficEnabled(void);
	static bool EnsureCorridorsLoaded(void);
	static bool IsCorridorLoaded(int32 corridorId);
	static bool IsCorridorLoop(int32 corridorId);
	static float GetCorridorTotalLength(int32 corridorId);
	static int32 GetCorridorNodeCount(int32 corridorId);
	static const char *GetCorridorFilename(int32 corridorId);
	static CVector SampleCorridorPoint(int32 corridorId, float distAlong, float altOffset, bool bReverse, int32 &inOutNodeHint, bool *pOutCompleted = nil);
	static float FindCorridorEntryDist(int32 corridorId, const CVector &refPos, float upstreamDist, bool bReverse);
	// Note: bDespawnOnEnd = true auto-retires ambient corridors (clears slot on despawn);
	// event/mission callers polling IsSlotRouteCompleted() should keep bDespawnOnEnd = false
	// and reclaim via ClearRouteUnits() once handled.
	static int32 SpawnRouteUnit(int32 corridorId, int32 vehModelId, float cruiseSpeedKmh,
		float altOffset = 0.0f, bool bReverse = false, float entryDist = 0.0f,
		bool bNoRespawn = true, bool bDespawnOnEnd = false, float maxHealth = 1000.0f,
		float expDamageScale = 0.78f, const char *szHudTag = "TGT",
		int32 pilotModelId = MI_MALE01, uint32 respawnMs = 60000);
	static void ClearRouteUnits(bool bImmediate = false);
	static int32 GetActiveRouteUnitCount(void);
	static bool IsSlotRouteCompleted(int32 slotIdx);
	static CVehicle *GetSlotVehicle(int32 slotIdx);
#ifdef AIR_VIGILANTE_MISSION
	static AirVig::Routes GetVigilanteRoutes();
	static AirVig::FreeSlots GetFreeVigilanteSlots();
	static int32 VigilanteModelId(AirVig::Model model);
	static bool RequestVigilanteUnit(AirVig::Key key, const AirVig::Unit &unit, const AirVig::Entry &entry,
		AirVig::Key lead, int wingIndex);
	static CVehicle *GetVigilanteVehicle(AirVig::Key key);
	static bool IsVigilanteVehicle(const CVehicle *vehicle);
	static void NoteVigilanteDamage(CVehicle *vehicle);
	static bool ClaimVigilantePilotDeath(CVehicle *vehicle, CPed *pilot);
	static bool IsVigilanteCorridorVehicle(const CVehicle *vehicle);
	static bool IsVigilanteExplosionSource(const CEntity *source);
	static void ReleaseVigilanteSlot(AirVig::Key key);
#endif
	static int32 SpawnEventFighter(int32 vehModelId, eFighterAiDifficulty diff, int32 wingIdx = 0,
		bool bNoRespawn = true, float maxHealth = 1400.0f, float expDamageScale = 0.60f,
		const char *szHudTag = "FTR", int32 pilotModelId = MI_SPECIAL21, uint32 respawnMs = 45000,
		const CVector *pSpawnPos = nil, const CVector *pSpawnFwd = nil);
	static void ClearEventFighters(bool bImmediate = false);
	static int32 GetActiveEventFighterCount(void);
	static CVehicle *GetRenderableAirUnit(int32 slotIdx);

	static bool IsManagedVehicle(const CVehicle *pVeh);
	static bool IsHostileFighter(const CVehicle *pVeh);
	static bool IsLongRangeAirClump(const RpClump *pClump);
	static bool IsTargetableVehicle(CVehicle *pVeh);
	static bool TestRocketSegmentCollision(const CVector &p0, const CVector &p1, float proxRadius, CVector *pOutHit, const CEntity *pIgnore = nil);
	static CVehicle *FindClosestGunSegmentHit(const CVector &p0, const CVector &p1, float grazeRadius, const CEntity *pShooter, CVector *pOutHit);
	static void ApplyGunSegmentHit(CVehicle *pVeh, CEntity *pShooter, float damage, const CVector &hitPos);
	static bool TestGunSegmentCollision(const CVector &p0, const CVector &p1, float grazeRadius, CEntity *pShooter, float damage, CVector *pOutHit);
	static const char *GetHudTagForVehicle(const CVehicle *pVeh);
	static float AdjustIncomingDamage(CVehicle *pVeh, eWeaponType weaponType, float damage);
	static void OnVehicleWrecked(CVehicle *pVeh);
};

#endif // AIR_UNIT_MANAGER

#endif // __GTA_AIRUNITMGR_H__

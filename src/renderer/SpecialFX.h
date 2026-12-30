#ifndef __GTA_SPECIALFX_H__
#define __GTA_SPECIALFX_H__

//file done

class CSpecialFX
{
public:
	static bool bVideoCam;
	static bool bLiftCam;
	static bool bSnapShotActive;
	static int32 SnapShotFrames;

	static void Render(void);
	static void Update(void);
	static void Init(void);
	static void Shutdown(void);
	static void AddWeaponStreak(int type);
	static void Render2DFXs();
};


class CRegisteredMotionBlurStreak
{
public:
	uintptr m_id;
	uint8 m_red;
	uint8 m_green;
	uint8 m_blue;
	CVector m_pos1[3];
	CVector m_pos2[3];
	bool m_isValid[3];

	void Update(void);
	void Render(void);
};


class CMotionBlurStreaks
{
	static CRegisteredMotionBlurStreak aStreaks[NUMMBLURSTREAKS];
public:
	static void Init(void);
	static void Update(void);
	static void RegisterStreak(uintptr id, uint8 r, uint8 g, uint8 b, CVector p1, CVector p2);
	static void Render(void);
};


struct CBulletTrace
{
	CVector m_vecStartPos;
	CVector m_vecEndPos;
	bool m_bInUse;
	uint32 m_nCreationTime;
	uint32 m_nLifeTime;
	float m_fThickness;
	uint8 m_fVisibility;

	void Update(void);
};


class CBulletTraces
{
public:
	static CBulletTrace aTraces[NUMBULLETTRACES];

	static void Init(void);
	static void Render(void);
	static void Update(void);
	static void AddTrace(CVector* start, CVector* end, float thickness, uint32 lifeTime, uint8 visibility);
	static void AddTrace(CVector* start, CVector* end, int32 weaponType, class CEntity* shooter);
};

enum
{
	MARKERTYPE_0 = 0,
	MARKERTYPE_ARROW,
	MARKERTYPE_2,
	MARKERTYPE_3,
	MARKERTYPE_CYLINDER,
	NUMMARKERTYPES,

	MARKERTYPE_INVALID = 0x101
};


class C3dMarker
{
public:
	CMatrix m_Matrix;
	RpAtomic *m_pAtomic;
	RpMaterial *m_pMaterial;
	uint16 m_nType;
	bool m_bIsUsed;
	bool m_bFindZOnNextPlacement;
	uint32 m_nIdentifier;
	RwRGBA m_Color;
	uint16 m_nPulsePeriod;
	int16 m_nRotateRate;
	uint32 m_nStartTime;
	float m_fPulseFraction;
	float m_fStdSize;
	float m_fSize;
	float m_fBrightness;
	float m_fCameraRange;

	bool AddMarker(uint32 identifier, uint16 type, float fSize, uint8 r, uint8 g, uint8 b, uint8 a, uint16 pulsePeriod, float pulseFraction, int16 rotateRate);
	void DeleteMarkerObject();
	void Render();
};


class C3dMarkers
{
public:
	static void Init();
	static void Shutdown();
	static C3dMarker *PlaceMarker(uint32 id, uint16 type, CVector &pos, float size, uint8 r, uint8 g, uint8 b, uint8 a, uint16 pulsePeriod, float pulseFraction, int16 rotateRate);
	static void PlaceMarkerSet(uint32 id, uint16 type, CVector &pos, float size, uint8 r, uint8 g, uint8 b, uint8 a, uint16 pulsePeriod, float pulseFraction, int16 rotateRate);
	static void Render();
	static void Update();

	static C3dMarker m_aMarkerArray[NUM3DMARKERS];
	static int32 NumActiveMarkers;
	static RpClump* m_pRpClumpArray[NUMMARKERTYPES];
};

enum
{
	BRIGHTLIGHT_INVALID,
	BRIGHTLIGHT_TRAFFIC_GREEN,
	BRIGHTLIGHT_TRAFFIC_YELLOW,
	BRIGHTLIGHT_TRAFFIC_RED,

	// white
	BRIGHTLIGHT_FRONT_LONG,
	BRIGHTLIGHT_FRONT_SMALL,
	BRIGHTLIGHT_FRONT_BIG,
	BRIGHTLIGHT_FRONT_TALL,

	// red
	BRIGHTLIGHT_REAR_LONG,
	BRIGHTLIGHT_REAR_SMALL,
	BRIGHTLIGHT_REAR_BIG,
	BRIGHTLIGHT_REAR_TALL,

	BRIGHTLIGHT_SIREN,	// unused

	BRIGHTLIGHT_FRONT = BRIGHTLIGHT_FRONT_LONG,
	BRIGHTLIGHT_REAR = BRIGHTLIGHT_REAR_LONG,
};


class CBrightLight
{
public:
	CVector m_pos;
	CVector m_up;
	CVector m_side;
	CVector m_front;
	float m_camDist;
	uint8 m_type;
	uint8 m_red;
	uint8 m_green;
	uint8 m_blue;
};


class CBrightLights
{
	static int NumBrightLights;
	static CBrightLight aBrightLights[NUMBRIGHTLIGHTS];
public:
	static void Init(void);
	static void RegisterOne(CVector pos, CVector up, CVector side, CVector front,
		uint8 type, uint8 red = 0, uint8 green = 0, uint8 blue = 0);
	static void Render(void);
	static void RenderOutGeometryBuffer(void);
};


enum
{
	SHINYTEXT_WALK = 1,
	SHINYTEXT_FLAT
};


class CShinyText
{
public:
	CVector m_verts[4];
	CVector2D m_texCoords[4];
	float m_camDist;
	uint8 m_type;
	uint8 m_red;
	uint8 m_green;
	uint8 m_blue;
};


class CShinyTexts 
{
	static int NumShinyTexts;
	static CShinyText aShinyTexts[NUMSHINYTEXTS];
public:
	static void Init(void);
	static void RegisterOne(CVector p0, CVector p1, CVector p2, CVector p3,
		float u0, float v0, float u1, float v1, float u2, float v2, float u3, float v3,
		uint8 type, uint8 red, uint8 green, uint8 blue, float maxDist); //not used
	static void Render(void);
	static void RenderOutGeometryBuffer(void);
};


class CMoneyMessage
{
	friend class CMoneyMessages;

	uint32	m_nTimeRegistered;
	CVector	m_vecPosition;
	wchar	m_aText[16];
	CRGBA	m_Colour;
	float	m_fSize;
	float	m_fOpacity;
public:
	void Render();
};


class CMoneyMessages
{
	static CMoneyMessage aMoneyMessages[NUMMONEYMESSAGES];
public:
	static void Init();
	static void Render();
	static void	RegisterOne(CVector vecPos, const char *pText, uint8 bRed, uint8 bGreen, uint8 bBlue, float fSize, float fOpacity);
};


class CSpecialParticleStuff
{
	static uint32 BoatFromStart;
public:
	static void CreateFoamAroundObject(CMatrix*, float, float, float, int32); //not used
	static void StartBoatFoamAnimation(); //not used
	static void UpdateBoatFoamAnimation(CMatrix*); //not used
};

#ifdef JET_EXHAUST_FX
#define MAX_JET_EXHAUSTS 64

struct CJetExhaustEntry
{
	CVector m_pos;
	CVector m_right;
	CVector m_fwd;
	CVector m_up;
	float m_radius;
	float m_throttle;
	float m_cruiseFlameLen;
	float m_abFlameLen;
	float m_abThreshold;
	uint32 m_seed;
};

class CJetExhausts
{
	static int NumExhausts;
	static CJetExhaustEntry aExhausts[MAX_JET_EXHAUSTS];
public:
	static void Init(void);
	static void Register(const CVector &pos, const CVector &right, const CVector &fwd, const CVector &up,
		float radius, float throttle, uint32 seed,
		float cruiseFlameLen = 0.95f,
		float abFlameLen = 5.40f,
		float abThreshold = 0.65f);
	static void Render(void);
};
#endif

class CVehicle;

#ifdef FIGHTER_MISSILES
#define MAX_FIGHTER_MISSILES 64
// A missile that meets something within this time of its launch, or (a guided one) this close
// to its launcher, is lost without going off.
#define FIGHTER_MISSILE_ARM_TIME_MS 80u
#define FIGHTER_MISSILE_ARM_RADIUS 14.0f

class CPed;

enum eFighterHitFeedback { FIGHTER_HIT_NONE, FIGHTER_HIT_DAMAGE, FIGHTER_HIT_DESTROYED };

#ifdef ACE_COMBAT_MISSILE_FCS
enum eFighterLockState
{
	FIGHTER_LOCK_NONE = 0,
	FIGHTER_LOCK_TRACKING,
	FIGHTER_LOCK_ACQUIRING,
	FIGHTER_LOCK_LOCKED
};

struct CFighterFCSState
{
	CVehicle *m_pOwnerVeh;
	CVehicle *m_pTarget;
	eFighterLockState m_eState;
	float m_fLockProgress;
	CVector m_vecTargetPos;
	CVector m_vecPrevTargetVel;
	bool m_bHasPrevTargetVel;
	float m_fSmoothLatG;
	float m_fOutOfDetectMs;
	uint32 m_nHighGMs;
	uint32 m_nHoldGraceStartMs;
	uint32 m_nLastToneMs;
	uint32 m_nLastUpdateFrame;
};
#endif

#define MAX_FIGHTER_LAUNCHERS 8
#define MAX_FIGHTER_PYLONS 2

struct CFighterLauncherSlot
{
	CVehicle *m_pVeh;
	bool m_bPylonLoaded[MAX_FIGHTER_PYLONS];
	uint32 m_nLastFireTimeMs[MAX_FIGHTER_PYLONS];
	uint8 m_nNextPylon;
	uint32 m_nLastAccessFrame;
};

struct CFighterMissile
{
	bool m_bActive;
	RpAtomic *m_pAtomic;
	CMatrix m_mat;
	CVector m_pos;
	CVector m_prevPos;
	CVector m_fwd;
	float m_fSpeed;
	float m_fTargetSpeed;
	float m_fAccel;
	uint32 m_nLaunchTimeMs;
	uint32 m_nExpireTimeMs;
	CVehicle *m_pOwnerVeh;
	CPed *m_pOwnerPed;
	int32 m_nOwnerModelId;
	bool m_bNoDrop;
#ifdef ACE_COMBAT_MISSILE_FCS
	CVehicle *m_pTarget;
	bool m_bHoming;
	bool m_bHasPrevSeeker;
	CVector m_vecPrevLosDir;
	CVector m_vecPrevTargetVel;
	float m_fSmoothLatG;
	float m_fMinDistToTarget;
	float m_fSeekerFovDeg;
	float m_fMaxTurnRateDegS;
	float m_fHighGMs;
	float m_fLosOverMs;
	float m_fPrevSeekerRange;
	bool m_bDecoyed;
	int32 m_nDecoySlot;
	uint32 m_nDecoyGeneration;
	CVehicle *m_pDecoyOwnerVeh;
	CVector m_vecDecoyPos;
	uint32 m_nNextFlareCheckMs;
	bool m_bAllowPlayerTarget;
	bool m_bAiFlareResponseUsed;
	bool m_bAiFlareFollowup;
#endif
};

class CFighterMissiles
{
	friend class CFighterRWR;
	static CFighterMissile aMissiles[MAX_FIGHTER_MISSILES];
	static CFighterLauncherSlot aLaunchers[MAX_FIGHTER_LAUNCHERS];
	static CFighterLauncherSlot *GetOrAllocLauncherSlot(CVehicle *pVeh);
#ifdef ACE_COMBAT_MISSILE_FCS
	static CFighterFCSState s_fcs;
#endif
public:
	static void Init(void);
	static void Shutdown(void);
	static void ClearLauncher(CVehicle *pVeh);
	static bool SyncLauncher(CVehicle *pVeh, uint32 nowMs, int32 nPylons, uint32 *pOutNeedShowMask, uint32 *pOutReadyMask = nil);
	static int32 GetNextReadyPylon(CVehicle *pVeh, int32 nPylons);
	static void MarkPylonFired(CVehicle *pVeh, int32 pylonIdx, uint32 nowMs, int32 nPylons);
	static void GetLauncherHudStatus(CVehicle *pVeh, int32 nPylons, bool *pOutReady, float *pOutProgress);
#ifdef MODERN_TPS_COMBAT
	static void ReportHitFeedback(CVehicle *fighter, eFighterHitFeedback type);
#endif
	static bool GetHitFeedback(CVehicle *fighter, eFighterHitFeedback &type, float &alpha, float &ageMs);
#ifdef ACE_COMBAT_MISSILE_FCS
	static bool IsValidAirTarget(CVehicle *pTarget, bool bAllowPlayer = false);
	static bool IsTargetThreatenedByPlayer(const CVehicle *pTargetVeh);
	static void UpdateAiFlareDefense(CVehicle *target, uint32 now, uint32 cooldownMs,
		bool allowFollowup, uint32 &lastFlareMs);
	static void ResetFCS(void);
	static void UpdateFCS(CVehicle *pFighter, bool bWeaponsLoaded, bool switchTarget);
	static CVehicle *GetLockedTarget(CVehicle *pFighter);
	static bool GetFCSHudInfo(CVehicle *pFighter, eFighterLockState *pOutState,
		CVector *pOutTargetPos, float *pOutDist, float *pOutProgress, const char **pOutTag = nil, bool *missionTarget = nil);
	struct CFcsHudContact
	{
		CVector pos;
		bool missionTarget;
		bool nextTarget;
	};
	static int32 GetSecondaryRadarTargets(CVehicle *pFighter, CFcsHudContact *out, int32 maxOut);
	static CRGBA GetFcsLockColour(eFighterLockState state);
	struct CAirRadarContact
	{
		CVector pos;
		bool    bHostile;
		bool    bPrimaryTarget;
		bool    bMissionCorridor;
		bool    bNextTarget;
		bool    bRadarOnlyMissionTarget;
		eFighterLockState lockState;
	};
	static int32 GetAirRadarContacts(CVehicle *pFighter, CAirRadarContact *pOutContacts, int32 maxOut, float maxRange);
	static int32 GetIncomingRadarMissiles(const CVehicle *pPlayerVeh, CVector *pOutPositions, int32 maxOut);
	static void Spawn(RpAtomic *pSrcAtomic, const CMatrix &worldMat, const CVector &initFwd,
		float initFwdSpeed, CVehicle *pOwnerVeh, CPed *pOwnerPed, CVehicle *pTarget = nil,
		float overrideMissileSpeed = 0.0f, float overrideTurnRateDegS = 0.0f, float overrideSeekerFovDeg = 0.0f,
		float overrideAccel = 0.0f, int32 atomicOwnerModelId = -1, bool bUnguidedRocket = false,
		uint32 overrideLifetimeMs = 0u);
#else
	static void Spawn(RpAtomic *pSrcAtomic, const CMatrix &worldMat, const CVector &initFwd,
		float initFwdSpeed, CVehicle *pOwnerVeh, CPed *pOwnerPed,
		float overrideMissileSpeed = 0.0f, float overrideTurnRateDegS = 0.0f, float overrideSeekerFovDeg = 0.0f,
		float overrideAccel = 0.0f, int32 atomicOwnerModelId = -1, bool bUnguidedRocket = false,
		uint32 overrideLifetimeMs = 0u);
#endif
	static void Update(void);
	static bool IsLaunchBlocked(CVehicle *owner, const CVector &pos, const CVector &dir,
		float initFwdSpeed, float cruiseSpeed, float accel);
	static bool TestVehicleFuse(CVehicle *v, const CVector &p0, const CVector &p1,
		float radius, float &fraction);
	static void Render(void);
#ifdef GTA_REPLAY
	static void SaveForReplay(void);
	static void RestoreAfterReplay(void);
#endif
};

#define MAX_ACTIVE_FLARES    64
#define FLARE_TRAIL_PTS      8

struct CFighterFlarePellet
{
	bool      m_bActive;
	CVehicle *m_pOwnerVeh;
	CVector   m_pos;
	CVector   m_prevPos;
	CVector   m_vel;
	CVector   m_trail[FLARE_TRAIL_PTS];
	int32     m_nTrailCount;
	uint32    m_nSpawnMs;
	uint32    m_nGeneration;
	uint32    m_nLifeMs;
	uint32    m_nLastTrailMs;
	float     m_fPhaseSeed;
};

#define MAX_FLARE_DISPENSERS 8

struct CFighterFlareDispenser
{
	CVehicle *m_pVeh;
	int32     m_nSalvosLeft;
	int32     m_nMaxSalvos;
	uint32    m_nReloadMs;
	bool      m_bReloading;
	uint32    m_nReloadStartMs;
	uint32    m_nLastTriggerMs;
	int32     m_nBurstPairsRemaining;
	uint32    m_nNextPairMs;
	uint32    m_nLastAccessFrame;
};

struct CAircraftSpec;

class CFighterFlares
{
	static CFighterFlarePellet    aPellets[MAX_ACTIVE_FLARES];
	static CFighterFlareDispenser aDispensers[MAX_FLARE_DISPENSERS];
	static CFighterFlareDispenser *GetOrAllocDispenser(CVehicle *pVeh, int32 maxSalvos, uint32 reloadMs);
	static CFighterFlareDispenser *FindDispenser(CVehicle *pVeh);
	static void EmitFlarePair(CVehicle *pVeh, bool bPlayAudio);
#ifdef ACE_COMBAT_MISSILE_FCS
	static const CFighterFlarePellet *TrackedPellet(const CFighterMissile &m);
#endif
public:
	static void Init(void);
	static void Shutdown(void);
	static void Update(void);
	static void Render(void);

	static bool CanTriggerPlayerSalvo(CVehicle *v, const CAircraftSpec *spec);
	static bool TryTriggerPlayerSalvo(CVehicle *v, const CAircraftSpec *spec);
	static void SpawnAiBurst(CVehicle *pAiVeh);
	static void GetHudStatus(CVehicle *pVeh, int32 maxSalvos, uint32 reloadMs,
		int32 *pOutSalvos, bool *pOutReloading, float *pOutReloadProg);
#ifdef ACE_COMBAT_MISSILE_FCS
	static bool TrySeduceMissile(CFighterMissile &m, float targetAfterburner01);
	static bool UpdateTrackedDecoy(CFighterMissile &m);
	static bool TestMissileSegmentNearFlare(const CFighterMissile &m, CVector &outHit);
#endif
#ifdef GTA_REPLAY
	static void SaveForReplay(void);
	static void RestoreAfterReplay(void);
#endif
};

enum eFighterRwrLevel
{
	FIGHTER_RWR_NONE = 0,
	FIGHTER_RWR_LOCKED = 1,
	FIGHTER_RWR_MISSILE = 2
};

class CFighterRWR
{
public:
	static void Init(void);
	static void Reset(void);
	static void NotifyEnemyRadarLock(CVehicle *pAttacker, float lockProgress01);
	static void Update(void);
	static bool IsHudBlinkOn(void);
	static eFighterRwrLevel GetHudThreat(CVehicle *pPlayerVeh, CVector *pOutThreatPos,
		float *pOutDist, float *pOutUrgency01, int32 *pOutIncomingCount = nil);
	static void ConsumeAudioTriggers(int32 *pOutLevel, float *pOutUrgency01,
		bool *pOutVoiceLock, bool *pOutVoiceMissile);
};
#endif

#define MAX_VULCAN_TRACERS 64

struct CFighterVulcanTracer
{
	bool    m_bActive;
	bool    m_bJustSpawned;
	CVector m_origin;
	CVector m_dir;
	CVector m_driftVel;
	float   m_dist;
	float   m_maxDist;
	float   m_speed;
	uint8   m_warmTint;
};

#define MAX_FIGHTER_GUN_SLOTS 8

struct CFighterGunState
{
	CVehicle *m_pVeh;
	int32     m_nAmmo;
	int32     m_nMaxAmmo;
	uint32    m_nReloadMs;
	bool      m_bReloading;
	uint32    m_nReloadStartMs;
	bool      m_bFiringNow;
	uint32    m_nLastAccessFrame;
};

class CFighterVulcanTracers
{
	static CFighterVulcanTracer aTracers[MAX_VULCAN_TRACERS];
	static CFighterGunState     aGunStates[MAX_FIGHTER_GUN_SLOTS];
	static CFighterGunState    *FindGunSlot(const CVehicle *pVeh);
	static CFighterGunState    *GetOrAllocGunSlot(CVehicle *pVeh, int32 maxAmmo, uint32 reloadMs);
public:
	static void Init(void);
	static void Shutdown(void);
	static void Spawn(const CVector &startPos, const CVector &endPos, const CVector &inheritVel);
	static void Update(void);
	static void Render(void);

	static bool SyncAndConsumeRound(CVehicle *pVeh, int32 maxAmmo, uint32 reloadMs, bool wantConsume);
	static bool TriggerManualReload(CVehicle *pVeh, int32 maxAmmo, uint32 reloadMs);
	static void SetFiringActive(CVehicle *pVeh, bool active);
	static bool IsFiringActive(const CVehicle *pVeh);
	static void GetGunHudStatus(CVehicle *pVeh, int32 maxAmmo, uint32 reloadMs, int32 *pOutAmmo, bool *pOutReloading, float *pOutReloadProg);
	static void GetGunSaveState(int32 *pOutVehRef, int32 *pOutAmmo, bool *pOutReloading, uint32 *pOutElapsedReloadMs);
	static void RestoreGunSaveState(int32 vehRef, int32 ammo, bool reloading, uint32 elapsedReloadMs);
#ifdef GTA_REPLAY
	static void SaveForReplay(void);
	static void RestoreAfterReplay(void);
#endif
};

class CWingtipVortices
{
public:
	static void Init(void);
	static void Shutdown(void);
	static void Update(void);
	static void Render(void);
};

class CAirExplosions
{
public:
	static void Init(void);
	static void Shutdown(void);
	static void Spawn(const CVector &pos, const CVector &inheritVelMps, float scale, int32 subBursts = 0, const void *ownerKey = nil);
	static void Update(void);
	static void Render(void);
};

#endif // __GTA_SPECIALFX_H__

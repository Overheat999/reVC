#ifndef __GTA_PLAYERINFO_H__
#define __GTA_PLAYERINFO_H__

#include "ColModel.h"
#include "Lists.h"

enum eWastedBustedState
{
	WBSTATE_PLAYING,
	WBSTATE_WASTED,
	WBSTATE_BUSTED,
	WBSTATE_FAILED_CRITICAL_MISSION,
};

enum eBustedAudioState
{
	BUSTEDAUDIO_NONE,
	BUSTEDAUDIO_LOADING,
	BUSTEDAUDIO_DONE
};

class CEntity;
class CPed;
class CVehicle;
class CPlayerPed;
class CCivilianPed;

class CPlayerInfo
{
public:
	CPlayerPed *m_pPed;
	CVehicle *m_pRemoteVehicle;
	CColModel m_ColModel;
	CVehicle *m_pVehicleEx;	// vehicle using the col model above
	char m_aPlayerName[70];
	int32 m_nMoney;
	int32 m_nVisibleMoney;
	int32 m_nCollectedPackages;
	int32 m_nTotalPackages;
	uint32 m_nLastBumpPlayerCarTimer;
	uint32 m_nUnusedTaxiTimer;
	bool m_bUnusedTaxiThing;
	uint32 m_nNextSexFrequencyUpdateTime;
	uint32 m_nNextSexMoneyUpdateTime;
	int32 m_nSexFrequency;
	CCivilianPed *m_pHooker;
	int8 m_WBState; // eWastedBustedState
	uint32 m_nWBTime;
	bool m_bInRemoteMode;
	bool field_D5;
	bool field_D6;
	uint32 m_nTimeLostRemoteCar;
	uint32 m_nTimeLastHealthLoss;
	uint32 m_nTimeLastArmourLoss;
	uint32 m_nTimeTankShotGun;
	int32 m_nUpsideDownCounter;
	int32 field_EC;
	int32 m_nTimeCarSpentOnTwoWheels;
	float m_nDistanceCarTravelledOnTwoWheels;
	int32 m_nTimeNotFullyOnGround;
	int32 m_nTimeSpentOnWheelie;
	float m_nDistanceTravelledOnWheelie;
	int32 m_nTimeSpentOnStoppie;
	float m_nDistanceTravelledOnStoppie;
	int32 m_nCancelWheelStuntTimer;
	int32 m_nLastTimeCarSpentOnTwoWheels;
	float m_nLastDistanceCarTravelledOnTwoWheels;
	int32 m_nLastTimeSpentOnWheelie;
	float m_nLastDistanceTravelledOnWheelie;
	int32 m_nLastTimeSpentOnStoppie;
	float m_nLastDistanceTravelledOnStoppie;
	int16 m_nTrafficMultiplier;
	int16 field_12A;
	float m_fRoadDensity;
	uint32 m_nPreviousTimeRewardedForExplosion;
	uint32 m_nExplosionsSinceLastReward;
	uint32 m_nHavocLevel;
	float m_fMediaAttention;
	bool m_bInfiniteSprint;
	bool m_bFastReload;
	bool m_bFireproof;
	uint8 m_nMaxHealth;
	uint8 m_nMaxArmour;
	bool m_bGetOutOfJailFree;
	bool m_bGetOutOfHospitalFree;
	bool m_bDriveByAllowed;
	uint8 m_nBustedAudioStatus;
	int16 m_nCurrentBustedAudio;
#ifdef GTA_PC
	char m_aSkinName[32];
	RwTexture *m_pSkinTexture;
#endif

	void MakePlayerSafe(bool);
	const CVector &GetPos();
	void Process(void);
	void KillPlayer(void);
	void ArrestPlayer(void);
	bool IsPlayerInRemoteMode(void);
	void PlayerFailedCriticalMission(void);
	void Clear(void);
	void BlowUpRCBuggy(bool);
	void CancelPlayerEnteringCars(CVehicle*);
	bool IsRestartingAfterDeath(void);
	bool IsRestartingAfterArrest(void);
	void EvaluateCarPosition(CEntity*, CPed*, float, float*, CVehicle**);
	void LoadPlayerInfo(uint8 *buf, uint32 size);
	void SavePlayerInfo(uint8 *buf, uint32* size);
	void FindClosestCarSectorList(CPtrList&, CPed*, float, float, float, float, float*, CVehicle**);
	void ProcessHealthRegen(void);
	static void ResetHealthRegenState(void);
	static bool IsHealthRegenActive(void);
	void ProcessSlowMo(bool windowFocused);
	static void ResetSlowMoState(void);
	static void StopSlowMo(bool immediate);
	static void RefillSlowMoFromPickup(void);
	static bool IsSlowMoActive(void);
	static float GetSlowMoEnergy(void);
	static float GetSlowMoBlend(void);
	static float GetSlowMoFlashAlpha(void);

#ifdef GTA_PC
	void LoadPlayerSkin();
	void SetPlayerSkin(const char *skin);
	void DeletePlayerSkin();
#endif
};

struct CHealthRegenPrefs
{
	bool  enabled    = true;
	float capPercent = 75.0f; // Recover up to 75% of m_nMaxHealth
	float delaySec   = 6.0f;  // Out-of-combat delay after last health/armour loss
	float ratePerSec = 9.0f;  // Health restored per second once active
};

extern CHealthRegenPrefs gHealthRegenPrefs;

enum eSlowMoKeyPreset
{
	SLOWMO_KEY_LALT = 0,
	SLOWMO_KEY_G    = 1,
	SLOWMO_KEY_MMB  = 2,
	SLOWMO_KEY_B    = 3,
	SLOWMO_KEY_T    = 4,
	SLOWMO_KEY_COUNT
};

struct CSlowMoPrefs
{
	bool  enabled          = true;
	float timeScale        = 0.35f;          // Unified 0.35x slow-motion across all modes
	float durationSec      = 10.0f;          // Full-bar real-time duration (seconds)
	float regenSec         = 30.0f;          // Empty-to-full natural real-time recharge (seconds)
	float minTriggerFrac   = 0.15f;          // Minimum energy fraction required to activate
	bool  filterEnabled    = true;           // Cool cyan screen tint & soft 4-edge vignette
	float filterStrength   = 1.0f;           // Visual filter intensity multiplier
	int32 triggerKeyPreset = SLOWMO_KEY_LALT;// Debug-menu / default key preset
	int32 customKeyCode    = 0;              // Optional reVC.ini override (e.g. rsRALT or 'H')
};

extern CSlowMoPrefs gSlowMoPrefs;

CPlayerPed *FindPlayerPed(void);
CVehicle *FindPlayerVehicle(void);
bool IsPlayerAttacker(const CEntity *source);
CVehicle *FindPlayerTrain(void);
CEntity *FindPlayerEntity(void);
CVector FindPlayerCoors(void);
const CVector &FindPlayerSpeed(void);
const CVector &FindPlayerCentreOfWorld(int32 player);
const CVector &FindPlayerCentreOfWorld_NoSniperShift(void);
float FindPlayerHeading(void);

#endif // __GTA_PLAYERINFO_H__

#ifndef __GTA_HELI_H__
#define __GTA_HELI_H__

#include "Vehicle.h"

class CObject;
class CAutomobile;
class CPed;

enum eHeliNodes
{
	HELI_CHASSIS = 1,
	HELI_TOPROTOR,
	HELI_BACKROTOR,
	HELI_TAIL,
	HELI_TOPKNOT,
	HELI_SKID_LEFT,
	HELI_SKID_RIGHT,
	NUM_HELI_NODES
};

enum
{
	HELI_RANDOM0,
	HELI_RANDOM1,
	HELI_SCRIPT,
	HELI_CATALINA,	// TODO 2 in VC
	NUM_HELIS
};

enum
{
	HELI_TYPE_RANDOM,
	HELI_TYPE_SCRIPT,
	HELI_TYPE_CATALINA,
};


class CHeli : public CVehicle
{
public:
	RwFrame *m_aHeliNodes[NUM_HELI_NODES];
	int8 m_heliStatus;
	float m_fSearchLightX;
	float m_fSearchLightY;
	uint32 m_nExplosionTimer;
	uint32 m_nShotDownTimeMs;
	float m_fRotation;
	float m_fAngularSpeed;
	float m_fTargetZ;
	float m_fSearchLightIntensity;
	int8 m_nHeliId;
	int8 m_heliType;
	int8 m_pathState;
	int8 m_numSwat;
	uint8 m_aSwatState[4];
	float m_aSearchLightHistoryX[6];
	float m_aSearchLightHistoryY[6];
	uint32 m_nSearchLightTimer;
	uint32 m_nShootTimer;
	uint32 m_nLastShotTime;
	uint32 m_nBulletDamage;
	float m_fRotorRotation;
	float m_fHeliDustZ[8];
	uint32 m_nPoliceShoutTimer;
	float m_fTargetOffset;
	bool m_bTestRight;

	static CHeli *pHelis[NUM_HELIS];
	static int16 NumRandomHelis;
	static uint32 TestForNewRandomHelisTimer;
	static bool CatalinaHeliOn;
	static bool CatalinaHasBeenShotDown;
	static bool ScriptHeliOn;

	CHeli(int32 id, uint8 CreatedBy);

	// from CEntity
	void SetModelIndex(uint32 id);
	void ProcessControl(void);
	void PreRender(void);
	void Render(void);
	void BlowUpCar(CEntity *ent);

	void PreRenderAlways(void);
	CObject *SpawnFlyingComponent(int32 component);
	CVector FindSwatPositionRelativeToHeli(int n);
	bool SendDownSwat(void);

	static void InitHelis(void);
	static CHeli *GenerateHeli(bool catalina); // out of class in III PC and later because of SecuROM
	static void UpdateHelis(void);
	static void SpecialHeliPreRender(void);
	static bool TestRocketCollision(CVector *coors, bool *newlyDowned = nil);
	static CHeli *FindClosestBulletCollision(CVector *line0, CVector *line1,
		CVector *bulletPos, bool clipped = false);
	static void ApplyBulletDamage(CHeli *heli, int32 damage);
	static bool TestBulletCollision(CVector *line0, CVector *line1, CVector *bulletPos, int32 damage);
	static bool TestSniperCollision(CVector *line0, CVector *line1);

	static void StartCatalinaFlyBy(void); // out of class in III PC and later because of SecuROM
	static void RemoveCatalinaHeli(void);
	static CHeli *FindPointerToCatalinasHeli(void);
	static void CatalinaTakeOff(void);
	static void MakeCatalinaHeliFlyAway(void);
	static bool HasCatalinaBeenShotDown(void);

	static void ActivateHeli(bool activate);
	enum GunshipWreck { WRECK_UNMANAGED, WRECK_PLAYER, WRECK_OTHER, WRECK_REPEAT };
	static void ShutdownGunship(void);
	static CVehicle *GetGunshipVehicle(void);
	static bool IsManagedGunship(const CVehicle *veh);
	static bool UsesPolMavStep(const CAutomobile *heli);
	static CPed *GetGunshipGunner(const CVehicle *veh);
	static bool IsGunshipGunner(const CPed *ped);
	static bool GunshipShotAllowed(const CPed *ped, const CVector &from, const CVector &to);
	static bool ClaimGunshipCrewDeath(const CPed *ped, CEntity *killer);
	static void NoteGunshipHullDamage(CVehicle *vehicle, float before, CEntity *source);
	static GunshipWreck OnGunshipBlowUp(CAutomobile *heli, CEntity *culprit);
	static bool AccountGunshipWreckPed(CVehicle *vehicle, CPed *ped);
	static void SaveGunshipsForReplay(void);
	static void RestoreGunshipsAfterReplay(void);
#ifdef DEBUGMENU
	static void RegisterGunshipDebugMenu(void);
#endif
};

#endif // __GTA_HELI_H__

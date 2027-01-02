#ifndef __GTA_WEAPON_H__
#define __GTA_WEAPON_H__

#include "WeaponType.h"

#define CAR_DRIVEBYAUTOAIMING_MAXDIST (2.5f)
#define DOOMAUTOAIMING_MAXDIST    (9000.0f)

class CEntity;
class CPhysical;
class CVehicle;
class CPed;
struct CColPoint;
class CWeaponInfo;

class CWeapon
{
public:
	eWeaponType m_eWeaponType;
	eWeaponState m_eWeaponState;
	int32 m_nAmmoInClip;
	int32 m_nAmmoTotal;
	uint32 m_nTimer;
	bool m_bAddRotOffset;
	uint8 m_reloadPose = 0; // Runtime only; occupies existing weapon padding.
	
	uint8 m_driveByPhase = 0; // 0: idle; 1..3: fractional deadline in thirds of a millisecond.
	bool m_driveByTopOff = false;

	static bool bPhotographHasBeenTaken;
	
	CWeapon() {
		m_bAddRotOffset = false;
	}
	CWeapon(eWeaponType type, int32 ammo);
	
	CWeaponInfo *GetInfo();

	static void InitialiseWeapons(void);
	static void ShutdownWeapons  (void);
	static void UpdateWeapons    (void);
	
	void Initialise(eWeaponType type, int32 ammo);
	void AddModelRefs(void) const;
	void Shutdown();
	
	bool Fire          (CEntity *shooter, CVector *fireSource);
	void UpdateDriveBy(CVehicle *shooter, bool left, bool right, bool firing, bool stowed);
	bool FireMelee     (CEntity *shooter, CVector &fireSource);
	bool FireInstantHit(CEntity *shooter, CVector *fireSource);
	
	static void AddGunFlashBigGuns(CVector start, CVector end);
	void AddGunshell   (CEntity *shooter, CVector const &source, CVector2D const &direction, float size);
	void DoBulletImpact(CEntity *shooter, CEntity *victim, CVector *source, CVector *target, CColPoint *point,
	                    CVector2D ahead, const CVector &rayOrigin, float customDamage = -1.0f);
	
	bool FireShotgun   (CEntity *shooter, CVector *fireSource);
	bool FireProjectile(CEntity *shooter, CVector *fireSource, float power);
	
	static void GenerateFlameThrowerParticles(CVector pos, CVector dir);
	
	bool FireAreaEffect       (CEntity *shooter, CVector *fireSource);
	bool LaserScopeDot        (CVector *pOutPos, float *pOutSize);
	bool FireSniper           (CEntity *shooter);
	bool TakePhotograph       (CEntity *shooter);
	bool FireM16_1stPerson    (CEntity *shooter);
	bool FireInstantHitFromCar(CVehicle *shooter, bool left, bool right);
	
	static void DoDoomAiming       (CEntity *shooter, CVector *source,   CVector *target);
	static void DoTankDoomAiming   (CEntity *shooter, CEntity *driver,   CVector *source, CVector *target);
	static void DoDriveByAutoAiming(CEntity *driver,  CVehicle *vehicle, CVector *source, CVector *target);
	
	void Reload(void);
	void Update(int32 audioEntity, CPed *pedToAdjustSound);
	bool IsTypeMelee  (void);
	bool IsType2Handed(void);
	
	static void MakePedsJumpAtShot(CPhysical *shooter, CVector *source, CVector *target);
	
	bool HitsGround(CEntity *holder, CVector *fireSource, CEntity *aimingTo);
	static void BlowUpExplosiveThings(CEntity *thing, CEntity *source);
	bool HasWeaponAmmoToBeUsed(void);
	
	static bool IsShotgun(int weapon) { return weapon == WEAPONTYPE_SHOTGUN || weapon == WEAPONTYPE_SPAS12_SHOTGUN || weapon == WEAPONTYPE_STUBBY_SHOTGUN; }

	static bool ProcessLineOfSight(CVector const &point1, CVector const &point2, CColPoint &point, CEntity *&entity, eWeaponType type, CEntity *shooter, bool checkBuildings, bool checkVehicles, bool checkPeds, bool checkObjects, bool checkDummies, bool ignoreSeeThrough, bool ignoreSomeObjects);

	static void CheckForShootingVehicleOccupant(CEntity **victim, CColPoint *point, eWeaponType weapon, CVector const& source, CVector const& target);
	static void ShootTyre(CVehicle *vehicle, uint8 wheel, const CEntity *shooter);

	void Save(uint8*& buf);
	void Load(uint8*& buf);
};
VALIDATE_SIZE(CWeapon, 0x18);

void FireOneInstantHitRound(CVector *source, CVector *target, int32 damage, CEntity *shooter);

#endif // __GTA_WEAPON_H__

#pragma once

#ifdef TACTICAL_NPC_COMBAT
class CEntity;
class CPed;
class CVehicle;
class CWeaponInfo;

class CNpcCombatAI
{
public:
	static void Reset();
	static void SaveForReplay();
	static void RestoreAfterReplay();
	static void Forget(CPed *ped);
	static void YieldToScript(CPed *ped);
	static void Update(CPed *ped);
	static bool CanGuardEngage(CPed *ped);
	static bool UsesCover(CPed *ped);
	static bool HasFireLine(CPed *ped);
	static bool IsSolidBlocked(CPed *ped);
	static bool IgnoreCoverObstacleHit(CPed *ped, CEntity *victim, const CVector &source, const CVector &hitPos);
	static bool CanFire(CPed *ped, const CVector &muzzle);
	static void ShotResult(CPed *ped, bool fired);
	static bool PrepareAttack(CPed *ped, CWeaponInfo *info, float distance, bool restricted);
	static bool ScheduleBurst(CPed *ped, bool close);
	static bool HoldPause(CPed *ped, float distance, bool restricted);
	static bool ApplySpread(CPed *ped, const CVector &source, CVector &end, int accuracyLoss);
	static void AdjustShotgunTarget(CPed *ped, CVector &targetPos);
	static bool CrouchAnimReady(CWeaponInfo *info);
	static bool ShouldReDuckInCover(CPed *ped);
	static void RegisterCoverVehicle(CPed *ped, CVehicle *veh);
	static bool IsCoverVehicleStillValid(CPed *ped);
	static bool IsProtectedHit(CPed *ped, CEntity *hit);
};
#endif

#pragma once

#ifdef TACTICAL_NPC_COMBAT
class CPed;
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
	static bool UsesCover(CPed *ped);
	static bool CanFire(CPed *ped);
	static bool PrepareAttack(CPed *ped, CWeaponInfo *info, float distance, bool restricted);
	static bool ScheduleBurst(CPed *ped, bool close);
	static bool HoldPause(CPed *ped, float distance, bool restricted);
	static bool ApplySpread(CPed *ped, const CVector &source, CVector &end, int accuracyLoss);
	static bool CrouchAnimReady(CWeaponInfo *info);
};
#endif

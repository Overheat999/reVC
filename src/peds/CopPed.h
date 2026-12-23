#ifndef __GTA_COPPED_H__
#define __GTA_COPPED_H__
#include "Ped.h"

class CPlayerPed;

enum eCopType
{
	COP_STREET = 0,
	COP_FBI = 1,
	COP_SWAT = 2,
	COP_HELI_SWAT = 3,
	COP_ARMY = 4,
	COP_MIAMIVICE = 5
};

class CCopPed : public CPed
{
public:
	CVehicle* m_nRoadblockVeh;
	float m_fDistanceToTarget;
	bool m_bIsInPursuit;
	bool m_bIsDisabledCop;
	int8 field_5FE;
	bool m_bBeatingSuspect;
	bool m_bStopAndShootDisabledZone;
	bool m_bDragsPlayerFromCar;
	bool m_bZoneDisabled;
	float m_fAbseilPos;
	eCopType m_nCopType;
	bool m_bThrowsSpikeTrap;
	CEntity *m_pRopeEntity;	// CHeli or 1
	uintptr m_nRopeID;
	uint32 m_nHassleTimer;
	uint32 field_61C;
	class CStinger *m_pStinger;
	int32 field_624;
	int8 field_628;

	CCopPed(eCopType, int32 modifier = 0, int32 variant = -1);
	~CCopPed();

	void EquipPatrolWeapon(void);
#ifdef TACTICAL_NPC_COMBAT
	static int PatrolSeatsAvailable();
	static void InvalidatePatrolCount();
	static void ResetPatrolPlanning();
	bool SeekElevatedPlayer();
	bool IsSeekingElevatedView() const;
#endif
	void SelectPatrolWeapon(void);
	void ClearPursuit(bool resumeAI = true);
	void ProcessControl(void);
	static bool CanArrestPlayer(CPed *target);
	bool ValidatePendingArrest(CPlayerPed *player);
	void SetArrestPlayer(CPed*);
	void SetPursuit();
	void ReleasePursuitSlot();
	void ArrestPlayer(void);
	void ScanForCrimes(void);
	void CopAI(void);
	void ProcessHeliSwat(void);
	void ProcessStingerCop(void);
};

VALIDATE_SIZE(CCopPed, 0x62C);

#endif // __GTA_COPPED_H__

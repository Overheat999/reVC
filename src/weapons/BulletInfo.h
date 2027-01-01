#ifndef __GTA_BULLETINFO_H__
#define __GTA_BULLETINFO_H__

#include "WeaponType.h"

class CEntity;

class CBulletInfo
{
	eWeaponType m_eWeaponType;
	CEntity* m_pSource;
	float m_fTimer; // big mistake
	bool m_bInUse;
	CVector m_vecPosition;
	CVector m_vecSpeed;
	int16 m_nDamage;
	void Retire();
public:
	enum {
		NUM_BULLETS = 100
	};
	struct SniperFrame {
		CVector start[NUM_BULLETS], end[NUM_BULLETS];
		int count;
	};
	static SniperFrame ms_sniperFrame;
	static void Initialise(void);
	static void Shutdown(void);
	static bool AddBullet(CEntity* pSource, eWeaponType type, CVector vecPosition, CVector vecSpeed);
	static void Update(void);
	static bool TestForSniperBullet(float x1, float x2, float y1, float y2, float z1, float z2);
};

extern CBulletInfo gaBulletInfo[CBulletInfo::NUM_BULLETS];

#endif // __GTA_BULLETINFO_H__

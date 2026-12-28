#pragma once

#include "common.h"

#ifdef MODERN_TPS_COMBAT
#include "WeaponType.h"

class CEntity;
class CPed;
class CPlayerPed;
class CVehicle;

enum eTpsCamProfile { TPS_CAM_LIGHT, TPS_CAM_RIFLE, TPS_CAM_HEAVY };
enum eTpsHitMarker { TPS_HIT_NONE, TPS_HIT, TPS_KILL, TPS_HEADSHOT };

struct CTpsWeaponTuning {
	eTpsCamProfile camProfile;
	bool isShotgun;
	bool stationaryFire;
	float moveCap, baseSpread, moveSpread, bloom, maxSpread, adsMult, pitchKick, yawKick;
};

struct CTpsCombatState {
	uint32 lastKickFrame;
	float aimBlend, recoilPitch, recoilYaw, killFov, shoulder, hold, bloom, bloomHold;
	float smoothRemainBeta, smoothRemainAlpha;
	float locomotionBlend;
	bool ownsAimPose;
	bool ownsAimFlags;
	float aimFlagsHeading;
};

struct CTpsCombatPrefs {
	bool fovPulse = true;
	bool killShake = true;
	bool hitSound = false; // Temporarily mute the reused frontend samples.
	float adsSensMult = 0.80f;
	float verticalSensRatio = 1.00f;
	float aimSmoothTimeMs = 0.0f;
};

extern CTpsCombatState gTpsCombat;
extern CTpsCombatPrefs gTpsPrefs;

const CTpsWeaponTuning *GetTpsWeaponTuning(eWeaponType weapon);
bool IsTpsGameplay();
bool IsModernTpsActive(CPlayerPed *player);
bool IsInTpsCombatStrafe(CPlayerPed *player);
bool IsTpsHeavyFireStance(CPlayerPed *player);
void UpdateTpsPlayer(CPlayerPed *player, bool advanceTimers);
void ResetTpsCamera();
void ResetTpsCombat();
void ApplyTpsAimPose(CPlayerPed *player, bool canEnterPose);
void ReleaseTpsAim(CPlayerPed *player);
void TpsFireKick(CPlayerPed *player);
float TpsSpread(CPlayerPed *player);
void GetTpsAimAngles(float &heading, float &pitch);
bool TpsAimRay(const CVector &muzzle, CVector &bridge, CVector &direction);
CVector TpsConeDirection(const CVector &direction, float spread);
bool TpsViewWindow(float &x, float &y);

bool IsFixedWingFlightHudVehicle(CVehicle *vehicle);
bool IsTpsAirVehicle(CVehicle *vehicle);
bool IsPlayerFixedWingShooter(CEntity *shooter);
bool CanShowTpsFeedback();
void QueueTpsHitMarker(eTpsHitMarker type, const CVector *impact = nil);
void UpdateTpsHitMarkers(float dt);
void ClearTpsHitMarkers();
eTpsHitMarker ReadTpsHitMarker(float &alpha, bool &worldSpace, CVector &position);

class ScopedTpsGunImpact {
	const CVector *previousImpact;
public:
	explicit ScopedTpsGunImpact(const CVector *impact);
	~ScopedTpsGunImpact();
	ScopedTpsGunImpact(const ScopedTpsGunImpact &) = delete;
	ScopedTpsGunImpact &operator=(const ScopedTpsGunImpact &) = delete;
};

class ScopedTpsGunSource {
	CEntity *previousSource;
	CEntity *previousVehicle;
public:
	explicit ScopedTpsGunSource(CEntity *shooter, bool driverAlias = false);
	~ScopedTpsGunSource();
	ScopedTpsGunSource(const ScopedTpsGunSource &) = delete;
	ScopedTpsGunSource &operator=(const ScopedTpsGunSource &) = delete;
};

bool IsTpsAttributedGunSource(const CEntity *source);
bool IsTpsGunDamageMethod(eWeaponType method);
bool IsTpsVehicleGunSource();
bool CanReportTpsVehicleDamage(CVehicle *vehicle);
void ReportTpsPedDamage(CPed *ped, CEntity *source, eWeaponType method, float before, bool headshot);
void ReportTpsVehicleWreck(CVehicle *vehicle, CEntity *source, bool firstWreck);
void ReportTpsFighterVehicleDamage(CEntity *shooter, CVehicle *vehicle, eWeaponType method, float before);
#endif

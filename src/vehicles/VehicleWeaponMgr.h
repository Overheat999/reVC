#pragma once

#include "common.h"


class CAutomobile;
class CEntity;
class CVehicle;

enum eVehicleWeaponKind
{
	VEHWEP_NONE = 0,
	VEHWEP_TANK_CANNON,   // Heavy ballistic shell + HD muzzle blast + recoil rocking
	VEHWEP_TURRET_MG,     // Reserved: coaxial / roof machine gun (7.62 / 12.7 mm)
	VEHWEP_AUTOCANNON,    // Reserved: 20-30 mm HE/AP autocannon with small splash
	VEHWEP_SAM,           // Lock-on-only surface-to-air missile launcher (pure anti-air)
};

enum {
	MAX_VEHICLE_WEAPON_SPECS = 64,
};

struct CVehicleWeaponSpec
{
	int32 modelId;
	eVehicleWeaponKind kind;

	// Turret & optional independent barrel nodes
	int32 turretCarNode;        // e.g. CAR_WINDSCREEN for vanilla MI_RHINO (-1 = none)
	char  barrelFrameName[32];  // Optional sub-frame name for custom SA models (e.g. "barrel", "" if merged)
	char  fireShotWav[64];      // Optional 3D one-shot WAV path (e.g. "audio/m1a2_120mm.wav", "" = stock SFX)
	char  servoLoopWav[64];     // Optional turret servo loop WAV path (e.g. "audio/m1a2_servo.wav", "" = stock SFX)

	// Local offsets in vehicle space (when turret is facing forward +Y)
	CVector turretPivotLocal;   // Turret rotation pivot
	CVector muzzleOffsetLocal;  // Muzzle position relative to turretPivotLocal

	// Mechanical traverse & elevation limits (degrees)
	float yawRateDegS;          // Horizontal turn rate (deg/s)
	float pitchRateDegS;        // Vertical elevation rate (deg/s)
	float minPitchDeg;          // Depression limit (negative = down, e.g. -8)
	float maxPitchDeg;          // Elevation limit (positive = up, e.g. +22)
	bool  full360Yaw;           // true = 360 deg turret, false = clamped [minYawDeg, maxYawDeg]
	float minYawDeg;
	float maxYawDeg;
	bool  invertTurretNodeYaw;  // false for Rhino, true if a custom model uses inverted Z rotation
	bool  playTurretServoAudio; // Play SOUND_CAR_TANK_TURRET_ROTATE while traversing

	// Ballistics & fire rate
	uint32 fireIntervalMs;      // Reload / cycle time in ms (Rhino = 1800 ms)
	float  muzzleSpeedMps;      // Shell / tracer speed (m/s)
	float  gravityMps2;         // Ballistic gravity (m/s^2)
	float  maxRange;            // Max flight distance (m)
	float  spreadDeg;           // Cone dispersion in degrees (0 for tank cannon)
	float  directDamage;        // Direct hit damage (MG / autocannon)
	float  splashRadius;        // Splash radius for autocannon (tank uses EXPLOSION_TANK_GRENADE)
	float  recoilTurnScale;     // Hull rocking torque multiplier
	float  recoilPushScale;     // Linear hull kickback multiplier
	bool   automaticFire;       // true = hold to fire (MG/autocannon), false = semi-auto (cannon)
	bool   useMouseFreeCam;     // Auto-enable stabilized mouse turret view without global bFreeCam
};

class CVehicleWeaponMgr
{
public:
	static void Init(void);
	static void Shutdown(void);
	static void Update(void);
	static void SubmitLights(void);
	static void Render(void);

	static CVehicleWeaponSpec BuiltinSpec(void);
	static bool ValidFields(const CVehicleWeaponSpec &spec);
	static bool ReplaceSpecs(const CVehicleWeaponSpec *rows, int32 count);
	static const char *GetFireShotWav(const CVehicle *pVeh);
	static const char *GetServoLoopWav(const CVehicle *pVeh);
	static const CVehicleWeaponSpec *GetSpec(const CVehicle *pVeh);
	static bool UsesMouseView(const CEntity *pEnt);

	static bool UpdateCameraAim(CVehicle *pVeh, const CVector &camSource, const CVector &camFront);

	// Vehicle control & node rotation hooks (called from CAutomobile)
	// Returns true if this vehicle's weapon system was handled.
	static bool ProcessVehicleControl(CAutomobile *pCar);
	static bool PreRenderVehicleTurret(CAutomobile *pCar);

	// Minimalist dual-layer HUD crosshair (called from CHud::Draw)
	static void DrawMinimalistHud(void);

	// Shared military autocannon HEI-T impact VFX & audio (25mm IFV & 30mm M230)
	static void SpawnAutocannonImpact(const CVector &hitPos, const CVector &hitNormal,
	                                  CEntity *hitEntity, bool hitWater,
	                                  bool playerShot, float sizeScale = 1.0f, float pitchMult = 1.0f,
	                                  float audioGainScale = 1.0f, float audioRefDist = 38.0f);

	// Audio tag query for AudioLogic.cpp (1.0=cannon, 2.0=MG, 3.0=autocannon, 4.0=SAM)
	static bool GetAudioTagForVehicle(const CVehicle *pVeh, float &outTag);

	// Live seeker lock state query for AudioLogic.cpp FCS seeker tones
	static bool GetSamHudInfo(const CVehicle *pVeh, int32 &outLockState, float &outLockProgress);

#ifdef GTA_REPLAY
	static void SaveForReplay(void);
	static void RestoreAfterReplay(void);
#endif

#ifdef DEBUGMENU
	static void RegisterDebugMenu(void);
#endif
};


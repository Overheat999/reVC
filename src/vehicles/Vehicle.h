#ifndef __GTA_VEHICLE_H__
#define __GTA_VEHICLE_H__

#include "Physical.h"
#include "AutoPilot.h"
#include "ModelIndices.h"
#include "AnimationId.h"
#include "WeaponType.h"
#include "Collision.h"
#include "HandlingMgr.h"

class CPed;
class CPlayerPed;
class CCopPed;
class CFire;

enum {
	RANDOM_VEHICLE = 1,
	MISSION_VEHICLE = 2,
	PARKED_VEHICLE = 3,
	PERMANENT_VEHICLE = 4,
};

enum eCarNodes
{
	CAR_WHEEL_RF = 1,
	CAR_WHEEL_RM,
	CAR_WHEEL_RB,
	CAR_WHEEL_LF,
	CAR_WHEEL_LM,
	CAR_WHEEL_LB,
	CAR_BUMP_FRONT,
	CAR_BUMP_REAR,
	CAR_WING_RF,
	CAR_WING_RR,
	CAR_DOOR_RF,
	CAR_DOOR_RR,
	CAR_WING_LF,
	CAR_WING_LR,
	CAR_DOOR_LF,
	CAR_DOOR_LR,
	CAR_BONNET,
	CAR_BOOT,
	CAR_WINDSCREEN,
	CAR_AILERON_L,
	CAR_AILERON_R,
	CAR_ELEVATOR_L,
	CAR_ELEVATOR_R,
	CAR_RUDDER,
	CAR_RUDDER_L,
	CAR_RUDDER_R,
	CAR_PROP_STATIC,
	CAR_PROP_MOVING,
	NUM_CAR_NODES,
};

enum {
	CAR_DOOR_FLAG_UNKNOWN = 0x0,
	CAR_DOOR_FLAG_LF = 0x1,
	CAR_DOOR_FLAG_LR = 0x2,
	CAR_DOOR_FLAG_RF = 0x4,
	CAR_DOOR_FLAG_RR = 0x8
};

enum eCarLock {
	CARLOCK_NOT_USED,
	CARLOCK_UNLOCKED,
	CARLOCK_LOCKED,
	CARLOCK_LOCKOUT_PLAYER_ONLY,
	CARLOCK_LOCKED_PLAYER_INSIDE,
	CARLOCK_LOCKED_INITIALLY,
	CARLOCK_FORCE_SHUT_DOORS,
	CARLOCK_LOCKED_BUT_CAN_BE_DAMAGED
};

enum eBombType
{
	CARBOMB_NONE,
	CARBOMB_TIMED,
	CARBOMB_ONIGNITION,
	CARBOMB_REMOTE,
	CARBOMB_TIMEDACTIVE,
	CARBOMB_ONIGNITIONACTIVE,
};

enum eDoors
{
	DOOR_BONNET = 0,
	DOOR_BOOT,
	DOOR_FRONT_LEFT,
	DOOR_FRONT_RIGHT,
	DOOR_REAR_LEFT,
	DOOR_REAR_RIGHT
};

enum ePanels
{
	VEHPANEL_FRONT_LEFT,
	VEHPANEL_FRONT_RIGHT,
	VEHPANEL_REAR_LEFT,
	VEHPANEL_REAR_RIGHT,
	VEHPANEL_WINDSCREEN,
	VEHBUMPER_FRONT,
	VEHBUMPER_REAR,
};

enum eLights
{
	VEHLIGHT_FRONT_LEFT,
	VEHLIGHT_FRONT_RIGHT,
	VEHLIGHT_REAR_LEFT,
	VEHLIGHT_REAR_RIGHT,
};

struct CAircraftSpec
{
	char szName[24];          // Profile name in aircraft.ini (e.g. "FIGHTER", "SKIMMER", "DODO")
	int16 nModelId;           // Resolved vehicle model index (MI_FIGHTER, MI_SKIMMER, etc.)
	bool bIsJet;              // True = turbofan/turbojet, False = piston/turboprop
	bool bInstantEntry;       // True = warp directly in/out of cockpit without enter/exit animation
	float fExplosionDamageScale; // Incoming explosion/rocket damage multiplier (1.0 = normal, 0.20 = ~4 rockets to catch fire)

	// --- Surface (Runway / Water) & Landing Gear ---
	float fGroundSpoolRate;   // Engine throttle spool-up rate on runway/water
	float fGroundThrust;      // Peak surface jet/propeller thrust acceleration
	float fRotateSpeed;       // Nose rotation speed V_R (1.0 = 180 km/h)
	float fTakeoffSpeed;      // Liftoff speed V_LOF
	float fRotatePitchMult;   // Pitch rate multiplier during Phase 1 rotation
	float fTaxiSpeedCutoff;   // Wheel drive torque taper cutoff speed
	float fTaxiWheelMult;     // Wheel drive torque multiplier at low speed
	float fMaxReverseSpeed;   // Maximum reverse taxi/pushback speed
	float fReverseWheelMult;  // Wheel torque multiplier in reverse
	float fLowSpeedSteerDeg;  // Nosewheel max steering angle at low taxi speed (degrees)
	float fHighSpeedSteerDeg; // Nosewheel max steering angle at high runway speed (degrees)
	float fSteerTaperStart;   // Forward speed where steering starts tapering down
	float fSteerTaperEnd;     // Forward speed where steering reaches fHighSpeedSteerDeg
	float fSurfaceYawMult;    // Aerodynamic rudder/water-rudder yaw multiplier on surface
	bool bDisableHandbrake;   // True = disable arcade 90-deg handbrake slide on runway
	bool bTwoStageTakeoff;    // True = realistic 2-stage Rotate -> Wing Lift takeoff
	float fGearGroundZ;       // Calibrated resting tire-bottom Z in model space (< -0.1 overrides fallback suspension; 0 = default)

	// --- Airborne Aerodynamics & 6-DOF Flight Control ---
	float fMaxAirSpeed;       // Level-flight full-power equilibrium top speed
	float fThrustAccel;       // Full-throttle forward thrust acceleration
	float fCruiseSpeed;       // Minimum cruise speed for 100% wing lift & full control authority
	float fStallSpeed;        // Aerodynamic stall onset speed
	float fRollRate;          // Max roll rate (rad / 50Hz-tick; ApplyTurnSpeed integrates * dt -> 0.035 ~= 100 deg/s)
	float fPitchRate;         // Max pitch rate (rad / 50Hz-tick)
	float fYawRate;           // Max yaw rate (rad / 50Hz-tick)
	float fRollDamping;       // Roll angular inertia / damping factor (0..1)
	float fPitchDamping;      // Pitch angular inertia / damping factor (0..1)
	float fYawDamping;        // Yaw angular inertia / damping factor (0..1)
	float fVelAlignRate;      // AoA velocity vector alignment rate (G-load turn tightness)
	float fInducedDrag;       // Speed bleed rate during high-G pitch/turn maneuvers
	float fClimbPenalty;      // Additional gravity climb deceleration factor
	float fAirbrakeQuad;      // High-speed aerodynamic airbrake quadratic drag coefficient
	float fAirbrakeBase;      // Low-speed airbrake base deceleration
	float fIdleThrottle;      // Minimum airborne engine idle throttle (0..1)
	float fIdleDecay;         // Airborne throttle spool-down rate when coasting
	float fMaxAltitude;       // Service ceiling altitude (meters)

	// --- Weapons & Fire Control System (FCS) ---
	bool bHasMissiles;          // True = HUD radar + guided missile fire control enabled
	bool bIndependentMissiles;  // True = fire one ready pylon per trigger with independent reload timers
	int8 nPylonCount;           // Number of wing pylons (0..2)
	int8 aPylonNodes[2];        // Car node indices for pylon atomics (e.g. CAR_WING_LR, CAR_WING_RR; -1 = offset)
	CVector aPylonOffsets[2];   // Local launch offsets when pylon node is absent
	float fMissileSpeed;        // Cruise speed of fired missiles (game units)
	float fMissileAccel;        // Missile boost acceleration per tick
	float fSeekerFovDeg;        // Missile seeker gimbal half-angle FOV (degrees)
	float fMissileMaxTurnRate;  // Missile max proportional turn rate (deg/s)
	uint32 nMissileReloadMs;    // Salvo reload cooldown (milliseconds)
	float fLockRange;           // Max radar missile lock range (meters)
	float fDetectRange;         // Max radar target detection range (meters)
	float fLockConeDeg;         // Radar lock-on cone half-angle (degrees)
	bool bHasRockets;           // True = alternating L/R unguided wing rocket pods enabled
	int32 nRocketCapacity;      // Total rockets per salvo load
	uint32 nRocketIntervalMs;   // Ripple fire interval (milliseconds)
	uint32 nRocketReloadMs;     // Auto-reload cooldown when empty (milliseconds)
	float fRocketSpeed;         // Rocket cruise speed (game units)
	float fRocketAccel;         // Rocket booster acceleration per tick
	float fRocketSpread;        // Random spread half-angle
	CVector vecRocketPodOffset; // Symmetric wing pod offset (X = half-span, Y, Z)
	enum { MAX_AIRCRAFT_ROCKET_STATIONS = 6 };
	int8 nRocketStations;       // 0 = symmetric ±vecRocketPodOffset; >0 = cycle explicit station muzzles
	CVector aRocketStations[MAX_AIRCRAFT_ROCKET_STATIONS]; // Exact pod muzzle exit positions (local XYZ)
	bool bHasGun;               // True = nose/wing autocannon enabled
	uint32 nGunFireIntervalMs;  // Autocannon fire interval (milliseconds)
	int32 nGunWeaponType;       // eWeaponType for cannon rounds (e.g. WEAPONTYPE_HELICANNON)
	float fGunRange;            // Base gun range in meters
	float fGunDamage;           // Damage per round
	int32 nGunMaxAmmo;          // Magazine capacity before reload (500)
	uint32 nGunReloadMs;        // Reload cooldown once magazine hits 0 (15000 ms)
	CVector vecGunOffset;       // Local cannon muzzle position
	char szGunLoopAudioWav[64]; // Looping rotary cannon WAV path
	char szGunEndAudioWav[64];  // Trigger-release barrel spin-down WAV path
	bool bHasRwr;               // True = RWR threat tone/voice & HUD warnings enabled
	bool bHasFlares;            // True = AN/ALE-47 IR flare countermeasures enabled
	int32 nFlareSalvos;         // Salvo charges before reload (default 6)
	uint32 nFlareReloadMs;      // Reload time when empty (default 30000 ms)
	uint32 nFlareCooldownMs;    // Min cooldown between salvos (default 2200 ms)
	char szRwrLockWav[64];      // RWR STT lock loop WAV
	char szRwrMissileWav[64];   // RWR missile launch loop WAV
	char szRwrVoiceLockWav[64]; // Bitchin' Betty radar lock callout WAV
	char szRwrVoiceMissileWav[64]; // Bitchin' Betty missile launch callout WAV
	char szFlareAudioWav[64];   // Flare cartridge dispense WAV

	// --- Jet Exhaust VFX, Audio & Chase Camera ---
	bool bHasJetExhaust;        // True = render afterburner flame cone & heat haze
	int8 nExhaustNozzles;       // 0 = none, 1 = single nozzle (F-16), 2 = twin nozzles (F-15/Su-27/Bizjet)
	float fExhaustSpacingX;     // Twin-nozzle X half-spacing from centerline (0 for single)
	CVector vecExhaustOffset;   // Local offset of nozzle exit (x, y, z)
	float fExhaustRadius;       // Nozzle outer radius (meters)
	float fCruiseFlameLen;      // Dry-thrust exhaust core length (meters)
	float fAbFlameLen;          // Full-afterburner shock-diamond plume length (meters)
	float fAbThreshold;         // Throttle threshold where afterburner ignites (e.g. 0.78)
	bool bHasJetAudio;          // True = dual-layer turbine + afterburner roar OpenAL audio
	char szCruiseAudioWav[64];  // Cruise turbine loop WAV path (relative to game root)
	char szAfterburnerAudioWav[64]; // Afterburner roar loop WAV path
	float fVfxMaxSpeed;         // Reference max speed for camera FOV & audio pitch normalization
	float fCamRollCoupling;     // Chase camera horizon bank follow ratio (0..0.5)
	float fCamFovMaxAdd;        // Max dynamic FOV expansion at top speed (degrees)
	float fCamSpeedPullback;    // Max camera distance pullback under acceleration (meters)
};

struct CHeliSpec
{
	char  szName[24];
	int16 nModelId;
	bool  bIsRcHeli;
	bool  bShowHud;
	float fExplosionDamageScale;

	bool   bHasGun;
	uint32 nGunFireIntervalMs;
	int32  nGunWeaponType;
	float  fGunRange;
	float  fGunDamage;
	float  fGunSpread;
	int32  nGunMaxAmmo;
	uint32 nGunReloadMs;
	bool   bGunAutoAim;
	float  fGunAutoAimDeg;
	bool   bGunExplosiveVfx;
	CVector vecGunOffset;
	char   szGunLoopAudioWav[64];
	char   szGunEndAudioWav[64];

	bool   bHasRockets;
	int32  nRocketCapacity;
	uint32 nRocketIntervalMs;
	uint32 nRocketReloadMs;
	float  fRocketSpeed;
	float  fRocketAccel;
	float  fRocketSpread;
	CVector vecRocketPodOffset;

	float  fMaxFwdPitchDeg;
	float  fMaxBackPitchDeg;
	float  fMaxRollDeg;

	float  fYawCmdScale;
	float  fYawBrakePow;
	float  fYawRampSec;
	float  fDescendThrustMult;
};

enum
{
	CAR_PIECE_BONNET = 1,
	CAR_PIECE_BOOT,
	CAR_PIECE_BUMP_FRONT,
	CAR_PIECE_BUMP_REAR,
	CAR_PIECE_DOOR_LF,
	CAR_PIECE_DOOR_RF,
	CAR_PIECE_DOOR_LR,
	CAR_PIECE_DOOR_RR,
	CAR_PIECE_WING_LF,
	CAR_PIECE_WING_RF,
	CAR_PIECE_WING_LR,
	CAR_PIECE_WING_RR,
	CAR_PIECE_WHEEL_LF,
	CAR_PIECE_WHEEL_RF,
	CAR_PIECE_WHEEL_LR,
	CAR_PIECE_WHEEL_RR,
	CAR_PIECE_WINDSCREEN,
};

enum tWheelState
{
	WHEEL_STATE_NORMAL,	// standing still or rolling normally
	WHEEL_STATE_SPINNING,	// rotating but not moving
	WHEEL_STATE_SKIDDING,
	WHEEL_STATE_FIXED,	// not rotating
};

enum eFlightModel
{
	FLIGHT_MODEL_DODO,
	FLIGHT_MODEL_RCPLANE,
	FLIGHT_MODEL_RCHELI,
	FLIGHT_MODEL_SEAPLANE,
	FLIGHT_MODEL_PLANE_UNUSED,
	FLIGHT_MODEL_PLANE,
	FLIGHT_MODEL_HELI
};

enum eVehicleAppearance
{
	VEHICLE_APPEARANCE_NONE,
	VEHICLE_APPEARANCE_CAR,
	VEHICLE_APPEARANCE_BIKE,
	VEHICLE_APPEARANCE_HELI,
	VEHICLE_APPEARANCE_BOAT,
	VEHICLE_APPEARANCE_PLANE,
};

// TODO: what is this even?
enum eBikeWheelSpecial
{
	BIKE_WHEELSPEC_0,	// both wheels on ground
	BIKE_WHEELSPEC_1,	// rear wheel on ground
	BIKE_WHEELSPEC_2,	// only front wheel on ground
	BIKE_WHEELSPEC_3,	// can't happen
};

enum
{
	ROTOR_TOP = 3,
	ROTOR_FRONT = 4,
	ROTOR_RIGHT = 5,
	ROTOR_LEFT = 7,
	ROTOR_BACK = 8,
	ROTOR_BOTTOM = 9,
};

class CVehicle : public CPhysical
{
public:
	tHandlingData *pHandling;
	tFlyingHandlingData *pFlyingHandling;
	CAutoPilot AutoPilot;
	uint8 m_currentColour1;
	uint8 m_currentColour2;
	int8 m_aExtras[2];
	int16 m_nAlarmState;
	int16 m_nRouteSeed;
	CPed *pDriver;
	CPed *pPassengers[8];
	uint8 m_nNumPassengers;
	int8 m_nNumGettingIn;
	int8 m_nGettingInFlags;
	int8 m_nGettingOutFlags;
	uint8 m_nNumMaxPassengers;
	float field_1D0[4];
	CEntity *m_pCurGroundEntity;
	CFire *m_pCarFire;
	float m_fSteerAngle;
	float m_fGasPedal;
	float m_fBrakePedal;
	uint8 VehicleCreatedBy;

	// cf. https://github.com/DK22Pac/plugin-sdk/blob/master/plugin_sa/game_sa/CVehicle.h from R*
	uint8 bIsLawEnforcer: 1; // Is this guy chasing the player at the moment
	uint8 bIsAmbulanceOnDuty: 1; // Ambulance trying to get to an accident
	uint8 bIsFireTruckOnDuty: 1; // Firetruck trying to get to a fire
	uint8 bIsLocked: 1; // Is this guy locked by the script (cannot be removed)
	uint8 bEngineOn: 1; // For sound purposes. Parked cars have their engines switched off (so do destroyed cars)
	uint8 bIsHandbrakeOn: 1; // How's the handbrake doing ?
	uint8 bLightsOn: 1; // Are the lights switched on ?
	uint8 bFreebies: 1; // Any freebies left in this vehicle ?

	uint8 bIsVan: 1; // Is this vehicle a van (doors at back of vehicle)
	uint8 bIsBus: 1; // Is this vehicle a bus
	uint8 bIsBig: 1; // Is this vehicle a bus
	uint8 bLowVehicle: 1; // Need this for sporty type cars to use low getting-in/out anims
	uint8 bComedyControls : 1; // Will make the car hard to control (hopefully in a funny way)
	uint8 bWarnedPeds : 1; // Has scan and warn peds of danger been processed?
	uint8 bCraneMessageDone : 1; // A crane message has been printed for this car allready
	uint8 bExtendedRange : 1; // This vehicle needs to be a bit further away to get deleted

	uint8 bTakeLessDamage : 1; // This vehicle is stronger (takes about 1/4 of damage)
	uint8 bIsDamaged : 1; // This vehicle has been damaged and is displaying all its components
	uint8 bHasBeenOwnedByPlayer : 1;// To work out whether stealing it is a crime
	uint8 bFadeOut : 1; // Fade vehicle out
	uint8 bIsBeingCarJacked : 1; // Fade vehicle out
	uint8 bCreateRoadBlockPeds : 1; // If this vehicle gets close enough we will create peds (coppers or gang members) round it
	uint8 bCanBeDamaged : 1; // Set to FALSE during cut scenes to avoid explosions
	uint8 bUsingSpecialColModel : 1;// Is player vehicle using special collision model, stored in player strucure

	uint8 bOccupantsHaveBeenGenerated : 1;  // Is true if the occupants have already been generated. (Shouldn't happen again)
	uint8 bGunSwitchedOff : 1;  // Level designers can use this to switch off guns on boats
	uint8 bVehicleColProcessed : 1;// Has ProcessEntityCollision been processed for this car?
	uint8 bIsCarParkVehicle : 1; // Car has been created using the special CAR_PARK script command
	uint8 bHasAlreadyBeenRecorded : 1; // Used for replays
	uint8 bPartOfConvoy : 1;
	uint8 bHeliMinimumTilt : 1; // This heli should have almost no tilt really
	uint8 bAudioChangingGear : 1; // sounds like vehicle is changing gear

	uint8 bIsDrowning : 1; // is vehicle occupants taking damage in water (i.e. vehicle is dead in water)
	uint8 bTyresDontBurst : 1; // If this is set the tyres are invincible
	uint8 bCreatedAsPoliceVehicle : 1;// True if this guy was created as a police vehicle (enforcer, policecar, miamivice car etc)
	uint8 bRestingOnPhysical : 1; // Dont go static cause car is sitting on a physical object that might get removed
	uint8 bParking : 1;
	uint8 bCanPark : 1;
#if (!defined GTA_PS2 || defined FIX_BUGS)
	uint8 m_bombType : 3;
#endif
	uint8 bDriverLastFrame : 1;

	int8 m_numPedsUseItAsCover;
	uint8 m_nAmmoInClip;    // Used to make the guns on boat do a reload (20 by default)
	int8 m_nPacManPickupsCarried;
	uint8 m_nRoadblockType;
	float m_fHealth;           // 1000.0f = full health. 250.0f = fire. 0 -> explode
	uint8 m_nCurrentGear;
	uint16 m_lastBurnMs = 0;
	float m_fChangeGearTime;
#if (!defined GTA_PS2 || defined FIX_BUGS)
	CEntity* m_pBombRigger;
#endif
	uint32 m_nSetPieceExtendedRangeTime;
	uint32 m_nGunFiringTime;    // last time when gun on vehicle was fired (used on boats)
	uint32 m_nTimeOfDeath;
	uint16 m_nTimeBlocked;
	int16 m_nBombTimer;        // goes down with each frame
	CEntity *m_pBlowUpEntity;
	float m_fMapObjectHeightAhead;	// front Z?
	float m_fMapObjectHeightBehind;	// rear Z?
	eCarLock m_nDoorLock;
	int8 m_nLastWeaponDamage; // see eWeaponType, -1 if no damage
	uint16 m_lastBombMs = 0;
	CEntity *m_pLastDamageEntity;
	uint8 m_nRadioStation;
	uint8 m_bRainAudioCounter;
	uint8 m_bRainSamplesCounter;
	uint32 m_nCarHornTimer;
	uint8 m_nCarHornPattern;
	bool m_bSirenOrAlarm;
	uint8 m_nCarHornDelay;
	int8 m_comedyControlState;
	CStoredCollPoly m_aCollPolys[2];     // poly which is under front/rear part of car
	float m_fSteerInput;
	eVehicleType m_vehType;

	static void *operator new(size_t) throw();
	static void *operator new(size_t sz, int slot) throw();
	static void operator delete(void*, size_t) throw();
	static void operator delete(void*, int) throw();

	CVehicle(void) {}	// FAKE
	CVehicle(uint8 CreatedBy);
	~CVehicle(void);
	// from CEntity
	void SetModelIndex(uint32 id);
	bool SetupLighting(void);
	void RemoveLighting(bool);
	void FlagToDestroyWhenNextProcessed(void) {}

	virtual void ProcessControlInputs(uint8) {}
	virtual void GetComponentWorldPosition(int32 component, CVector &pos) {}
	virtual bool IsComponentPresent(int32 component) { return false; }
	virtual void SetComponentRotation(int32 component, CVector rotation) {}
	virtual void OpenDoor(int32, eDoors door, float) {}
	virtual void ProcessOpenDoor(uint32, uint32, float) {}
	virtual bool IsDoorReady(eDoors door) { return false; }
	virtual bool IsDoorFullyOpen(eDoors door) { return false; }
	virtual bool IsDoorClosed(eDoors door) { return false; }
	virtual bool IsDoorMissing(eDoors door) { return false; }
	virtual bool IsDoorReady(uint32 door) { return false; }
	virtual bool IsDoorMissing(uint32 door) { return false; }
	virtual bool IsOpenTopCar(void) { return false; }
	virtual void RemoveRefsToVehicle(CEntity *ent) {}
	virtual void BlowUpCar(CEntity *ent) {}
	virtual bool SetUpWheelColModel(CColModel *colModel) { return false; }
	virtual void BurstTyre(uint8 tyre, bool applyForces) {}
	virtual bool IsRoomForPedToLeaveCar(uint32 component, CVector *forcedDoorPos) { return false; }
	virtual bool IsClearToDriveAway(void);
	virtual float GetHeightAboveRoad(void);
	virtual void PlayCarHorn(void) {}
	virtual void Save(uint8*& buf);
	virtual void Load(uint8*& buf);

	eVehicleAppearance GetVehicleAppearance(void);
	bool IsCar(void) { return m_vehType == VEHICLE_TYPE_CAR; }
	bool IsBoat(void) { return m_vehType == VEHICLE_TYPE_BOAT; }
	bool IsTrain(void) { return m_vehType == VEHICLE_TYPE_TRAIN; }
	bool IsHeli(void) { return m_vehType == VEHICLE_TYPE_HELI; }
	bool IsPlane(void) { return m_vehType == VEHICLE_TYPE_PLANE; }
	bool IsBike(void) { return m_vehType == VEHICLE_TYPE_BIKE; }

	static bool IsJetAircraft(const CVehicle *pVeh);
	bool IsJetAircraft(void) const { return IsJetAircraft(this); }
	static bool IsFixedWingAircraft(const CVehicle *pVeh);
	void FlyingControl(eFlightModel flightModel);
	bool UsePlayerHeliStep(void);
	static void InitAircraftSpecs(void);
	static bool ReloadAircraftSpecs(void);
	static const CAircraftSpec *GetAircraftSpec(const CVehicle *pVeh);
	static const CAircraftSpec *GetAircraftSpecByModel(int32 modelId);
	static bool IsAirborneAceCombatVehicle(const CVehicle *pVeh);
	bool IsPlayerRCBaron(void) const;
	bool CanPlayerEjectFromAircraft(void) const;
	bool HasInstantEntry(void) const;
	static float GetAceCombatThrottle(const CVehicle *pVeh);
	static void SetAceCombatThrottle(CVehicle *pVeh, float throttle, float airbrake = 0.0f);
	static float GetAceCombatAirbrake(const CVehicle *pVeh);
	static void GetAceControlDeflections(const CVehicle *pVeh, float *pRoll, float *pPitch, float *pYaw);
	static void ResetAceCombatState(void);
#ifdef GTA_REPLAY
	static void SaveAceRuntimeForReplay(void);
	static void RestoreAceRuntimeAfterReplay(void);
#endif
	void ProcessPlayerAircraftManualReload(const CAircraftSpec *pSpec);
	void ProcessPlayerAircraftGun(const CAircraftSpec *pSpec);
	void ProcessPlayerAircraftRockets(const CAircraftSpec *pSpec);
	void ProcessPlayerAircraftFlares(const CAircraftSpec *pSpec);
	static void GetAircraftRocketHudStatus(const CVehicle *pVeh, int32 maxRockets, uint32 reloadMs,
		int32 *pOutLeft, bool *pOutReloading, float *pOutReloadProg);
	static bool ComputeAircraftRocketCCIP(const CVehicle *pVeh, const CAircraftSpec *pSpec, CVector &outImpactWorld);
	static void InitHeliSpecs(void);
	static bool ReloadHeliSpecs(void);
	static const CHeliSpec *GetHeliSpec(const CVehicle *pVeh);
	static const CHeliSpec *GetHeliSpecByModel(int32 modelId);
	static void ResetCombatHeliState(void);
	static bool ComputeCombatHeliRocketCCIP(const CVehicle *pHeli, const CHeliSpec *pSpec, CVector &outImpactWorld);
	static bool ComputeCombatHeliGunAutoTarget(const CVehicle *pHeli, const CHeliSpec *pSpec,
		const CVector &muzzlePos, CVector &outTargetPos, CEntity **pOutEntity = nil);
	static void GetHeliRocketHudStatus(const CVehicle *pHeli, int32 maxRockets, uint32 reloadMs,
		int32 *pOutLeft, bool *pOutReloading, float *pOutReloadProg);
	void ProcessCombatHeliWeapons(const CHeliSpec *pSpec);
	bool DoBladeCollision(CVector pos, CMatrix &matrix, int16 rotorType, float radius, float damageMult);
	bool BladeColSectorList(CPtrList &list, CColModel &rotorColModel, CMatrix &matrix, int16 rotorType, float damageMult);

	void ProcessWheel(CVector &wheelFwd, CVector &wheelRight, CVector &wheelContactSpeed, CVector &wheelContactPoint,
		int32 wheelsOnGround, float thrust, float brake, float adhesion, int8 wheelId, float *wheelSpeed, tWheelState *wheelState, uint16 wheelStatus);
	void ProcessBikeWheel(CVector &wheelFwd, CVector &wheelRight, CVector &wheelContactSpeed, CVector &wheelContactPoint,
		int32 wheelsOnGround, float thrust, float brake, float adhesion, float destabTraction, int8 wheelId, float *wheelSpeed, tWheelState *wheelState, eBikeWheelSpecial special, uint16 wheelStatus);
	void ExtinguishCarFire(void);
	void StartBombTimer(int16 delay, CEntity *source);
	uint32 BurnFrameMs(void);
	void ProcessDelayedExplosion(void);
	float ProcessWheelRotation(tWheelState state, const CVector &fwd, const CVector &speed, float radius);
	int FindTyreNearestPoint(float x, float y);
	bool IsLawEnforcementVehicle(void);
	void ChangeLawEnforcerState(uint8 enable);
	bool UsesSiren(void);
	bool IsVehicleNormal(void);
	bool CarHasRoof(void);
	bool IsUpsideDown(void);
	bool IsOnItsSide(void);
	bool CanBeDeleted(void);
	bool CanPedOpenLocks(CPed *ped);
	bool CanDoorsBeDamaged(void);
	bool CanPedEnterCar(void);
	bool CanPedExitCar(bool jumpExit);
	bool CanPedJumpOutCar(void);
	bool CanPedJumpOffBike(void);
	// do these two actually return something?
	CPed *SetUpDriver(void);
	CPed *SetupPassenger(int n);
	void SetDriver(CPed *driver);
	bool AddPassenger(CPed *passenger);
	bool AddPassenger(CPed *passenger, uint8 n);
	void RemovePassenger(CPed *passenger);
	void RemoveDriver(void);
	bool IsDriver(CPed *ped);
	bool IsDriver(int32 model);
	bool IsPassenger(CPed *ped);
	bool IsPassenger(int32 model);
	void UpdatePassengerList(void);
	void ProcessCarAlarm(void);
	bool IsSphereTouchingVehicle(float sx, float sy, float sz, float radius);
	bool ShufflePassengersToMakeSpace(void);
	void MakeNonDraggedPedsLeaveVehicle(CPed *ped1, CPed *ped2, CPlayerPed *&player, CCopPed *&cop);
	void InflictDamage(CEntity *damagedBy, eWeaponType weaponType, float damage, CVector pos = CVector(0.0f, 0.0f, 0.0f));
	void DoFixedMachineGuns(void);
	void FireFixedMachineGuns(void);
	void ActivateBomb(void);
	void ActivateBombWhenEntered(void);
	void KillPedsInVehicle(CEntity *culprit);

	void SetComponentAtomicAlpha(RpAtomic *atomic, int32 alpha);
	void UpdateClumpAlpha(void);

	static void HeliDustGenerate(CEntity *heli, float radius, float ground, int rnd);
	void DoSunGlare(void);

	bool IsAlarmOn(void) { return m_nAlarmState != 0 && m_nAlarmState != -1 && GetStatus() != STATUS_WRECKED; }
	CVehicleModelInfo* GetModelInfo() { return (CVehicleModelInfo*)CModelInfo::GetModelInfo(GetModelIndex()); }
	bool IsTaxi(void) { return GetModelIndex() == MI_TAXI || GetModelIndex() == MI_CABBIE || GetModelIndex() == MI_ZEBRA || GetModelIndex() == MI_KAUFMAN; }
	bool IsLimo(void) { return GetModelIndex() == MI_STRETCH || GetModelIndex() == MI_LOVEFIST; }
	bool IsRealHeli(void) { return !!(pHandling->Flags & HANDLING_IS_HELI); }
	bool IsRealPlane(void) { return !!(pHandling->Flags & HANDLING_IS_PLANE); }

	static bool bWheelsOnlyCheat;
	static bool bAllDodosCheat;
	static bool bCheat3;
	static bool bCheat4;
	static bool bCheat5;
	static bool bCheat8;
	static bool bCheat9;
	static bool bCheat10;
	static bool bHoverCheat;
	static bool bAllTaxisHaveNitro;
	static bool m_bDisableMouseSteering;
	static bool bDisableRemoteDetonation;
	static bool bDisableRemoteDetonationOnContact;
#ifndef MASTER
	static bool m_bDisplayHandlingInfo;
#endif
};

void DestroyVehicleAndDriverAndPassengers(CVehicle* pVehicle);
bool IsVehiclePointerValid(CVehicle* pVehicle);

// Names of functions below are made up by us.

// Used in III and VC.
inline int8 GetCarDoorFlag(int32 carnode) {
	switch (carnode) {
	case CAR_DOOR_LF:
		return CAR_DOOR_FLAG_LF;
	case CAR_DOOR_LR:
		return CAR_DOOR_FLAG_LR;
	case CAR_DOOR_RF:
		return CAR_DOOR_FLAG_RF;
	case CAR_DOOR_RR:
		return CAR_DOOR_FLAG_RR;
	default:
		return CAR_DOOR_FLAG_UNKNOWN;
	}
}

// VC. Accounts the case numMaxPassengers == 0, only for m_nGettingInFlags.
inline int8 GetEnterCarDoorFlag(int32 carnode, uint8 numMaxPassengers) {
	switch (carnode) {
	case CAR_DOOR_RF:
		return CAR_DOOR_FLAG_RF;
	case CAR_DOOR_RR:
		return CAR_DOOR_FLAG_RR;
	case CAR_DOOR_LF:
		if (numMaxPassengers != 0)
			return CAR_DOOR_FLAG_LF;
		else
			return CAR_DOOR_FLAG_LF | CAR_DOOR_FLAG_LR;
	case CAR_DOOR_LR:
		if (numMaxPassengers != 0)
			return CAR_DOOR_FLAG_LR;
		else
			return CAR_DOOR_FLAG_LF | CAR_DOOR_FLAG_LR;
	default:
		return CAR_DOOR_FLAG_UNKNOWN;
	}
}

#endif // __GTA_VEHICLE_H__

#pragma once

#include "common.h"


class CVehicle;

enum eGroundArmorClass : uint8
{
	GROUND_ARMOR_NONE = 0,      // Vanilla car damage model
	GROUND_ARMOR_LIGHT = 1,     // Armored SUV / HMMWV / SWAT / IFV (small-arms immune, reduced MG/rocket)
	GROUND_ARMOR_HEAVY_MBT = 2, // Full Rhino-grade composite MBT armor (caliber + top-attack/rear-deck)
};

enum eGroundVehicleCategory : uint8
{
	GROUND_CAT_CAR = 0,
	GROUND_CAT_MILITARY = 1,
	GROUND_CAT_AFV = 2,
	GROUND_CAT_TANK = 3,
};

enum {
	MAX_GROUND_DEFAULT_COLOURS = 8,
};

struct CVehiclePaintSpec
{
	char texture[32], lodTexture[32];
	float saturation, brightness, blackLevel;
	float diffuse, reflection;
	bool enabled;
};

struct CGroundVehicleSpec
{
	CVehiclePaintSpec paint;
	char   szSectionName[32];    // Model name in default.ide (e.g. "rhino", "m1a2", "f40")
	char   szGameNameKey[16];    // GXT/display lookup key (defaults to mi->m_gameName)
	char   szAudioClone[24];     // Vanilla vehicle model name for engine/horn/door audio (e.g. "cheetah", "rhino")
	char   szEngineIdleWav[64];  // Optional idle/low-RPM engine loop WAV ("audio/...wav", "" = stock AudioClone)
	char   szEngineHighWav[64];  // Optional high-load/RPM engine loop WAV
	char   szTrackLoopWav[64];   // Optional tracked/heavy movement loop WAV
	wchar  wszNameEn[48];        // English display name (UTF-16)
	wchar  wszNameZh[48];        // Chinese display name (UTF-16, decoded from UTF-8)

	int32  nModelId;             // -1 only for a template or an unused slot
	int16  nAudioCloneIdx;       // Resolved index into aVehicleSettings [0..MI_LAST_VEHICLE-MI_FIRST_VEHICLE], -1 = default

	uint8  aDefaultColours1[MAX_GROUND_DEFAULT_COLOURS]; // Optional carcols.dat palette indices (primary)
	uint8  aDefaultColours2[MAX_GROUND_DEFAULT_COLOURS]; // Optional carcols.dat palette indices (secondary)
	uint8  nDefaultColourCount;  // 0 = keep carcols.dat as-is

	eGroundArmorClass      eArmorClass;
	eGroundVehicleCategory eCategory;
	float  fArmorDamageScale;    // Multiplier applied on top of ArmorClass damage (default 1.0f)
	float  fCollisionDamageScale;// Collision damage multiplier (default 1.0f, Rhino = 0.15f)

	bool   bIsTemplateOnly;      // true = abstract base section (e.g. [BASE_MBT]), not bound to a model
	bool   bBulletproofTyres;    // Immune to tyre bursts
	bool   bTrackedNoSteer;      // No front-wheel steering visual, sand-immune, skip OBBE_WHEEL cam
	bool   bCrushCars;           // BlowUpCarsInPath on high-speed ramming
	bool   bImmuneSelfBlast;     // Immune to own cannon near-blast & light civil car/barrel blasts
	bool   bNoPayNSpray;         // Disallow Pay 'n' Spray
	bool   bMilitaryRadio;       // Uses police/military radio channel
	bool   bNoHeadlights;        // Skip standard car headlight toggling
	bool   bDoorless;            // Mark all 4 doors DOOR_STATUS_MISSING on spawn & Fix()
	bool   bTurretWindscreen;    // CAR_WINDSCREEN is a metal turret, NOT glass (skip ATOMIC_FLAG_WINDSCREEN)
	bool   bHostileAirPriority;  // Count as tier-0 military target for heli auto-tracking
	bool   bMuteStockEngine;     // Mute AudioClone stock engine loop when custom engine WAV is loaded & active
	bool   bOverrideCarcols;     // Apply DefaultColours even when carcols.dat already defines entries
	bool   bLawEnforcement;      // IsLawEnforcementVehicle() & ScanForCrimes()
	bool   bLockInitially;       // CARLOCK_LOCKED_INITIALLY on spawn
	bool   bHasSiren;            // UsesSiren()
	bool   bInstantEntry;        // Warp directly in/out without enter/exit or door animation
	bool   bSealedCabin;         // Block NPCs/cops from pulling occupants out (SetCarJack)
};

class CGroundVehicleMgr
{
public:
	static void LoadSpecs(void);
	static bool ReloadSpecs(void);
	static void EnsureLoaded(void);

	// O(1) queries
	static const CGroundVehicleSpec *GetSpecByModelId(int32 modelId);
	static const CGroundVehicleSpec *GetSpec(const CVehicle *pVeh);

	// Audio & display
	static int32 GetAudioCloneIndex(const CVehicle *pVeh);
	static const char *GetEngineIdleWav(const CVehicle *pVeh);
	static const char *GetEngineHighWav(const CVehicle *pVeh);
	static const char *GetTrackLoopWav(const CVehicle *pVeh);
	static bool  MutesStockEngine(const CVehicle *pVeh);
	static bool  UsesMilitaryRadio(const CVehicle *pVeh);
	static wchar *LookupDisplayName(const char *key, bool bChinese);

	// Geometry / rendering / flags
	static bool  IsTurretWindscreenModelName(const char *modelName);
	static bool  IsTracked(const CVehicle *pVeh);
	static bool  IsDoorless(int32 modelId);
	static bool  SkipsHeadlights(const CVehicle *pVeh);

	// Armor / physics / gameplay
	static eGroundArmorClass GetArmorClass(const CVehicle *pVeh);
	static bool  IsHeavyArmor(const CVehicle *pVeh);
	static float GetArmorDamageScale(const CVehicle *pVeh);
	static float GetCollisionDamageScale(const CVehicle *pVeh);
	static bool  HasBulletproofTyres(const CVehicle *pVeh);
	static bool  CrushesCarsInPath(const CVehicle *pVeh);
	static bool  IsImmuneToSelfAndLightBlast(const CVehicle *pVeh);
	static bool  BlocksPayNSpray(const CVehicle *pVeh);
	static bool  IsPriorityMilitaryTarget(const CVehicle *pVeh);
	static bool  IsLawEnforcement(const CVehicle *pVeh);
	static bool  LocksInitially(int32 modelId);
	static bool  HasSiren(const CVehicle *pVeh);
	static bool  HasInstantEntry(const CVehicle *pVeh);
	static bool  HasSealedCabin(const CVehicle *pVeh);

	// Dynamic enumeration API (shared by Debug Menu & future 1986 Tactical Pager FLEET menu)
	static int32 GetCustomVehicleCount(void);
	static const CGroundVehicleSpec *GetCustomVehicleAt(int32 idx);

#ifdef DEBUGMENU
	static void RegisterDebugMenu(void);
#endif
};


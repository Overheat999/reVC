#ifndef __GTA_PROPERTYMGR_H__
#define __GTA_PROPERTYMGR_H__

#ifdef PROPERTY_MGR

class CObject;
class CPickup;
class CSaveWriter;
class CSaveReader;

// Properties this fork adds. data/properties.ini says what exists; the 'PROP' save chunk says
// what the player owns. Icons, radar blips and facilities are rebuilt from those two whenever
// they are missing and are never written into the base save blocks.
// The 15 vanilla properties stay with the script.
class CPropertyMgr
{
public:
	enum {
		MAX_PROPERTIES = 16,
		SAVE_TAG = 0x504F5250u,        // 'PROP'
		SAVE_VERSION = 1,
		SAVE_MAX_BYTES = 2 + 64 * 9,   // count, then hash + flags + rent per entry
	};

	// What an icon of a property is for. The buy spot shows one of the first three.
	enum {
		ROLE_NONE,
		ROLE_FORSALE,   // can be bought
		ROLE_LOCKED,    // waits for its UnlockMission
		ROLE_SAVE,      // save point of an owned safehouse
		ROLE_RENT,      // rent waiting to be collected
	};

	// Wired in through GameModules.cpp
	static void Init(void);        // GAMESTAGE_LOAD_DATA: read data/properties.ini
	static void EnsureAll(void);   // GAMESTAGE_WORLD_READY: build what is missing; Update repeats it until nothing is
	static void Update(void);      // GAMESTAGE_UPDATE
	static void RequestSetup(const char *why, uint32 delayMs);   // something of ours has to be rebuilt
	static bool IsSetupDone(void);

	static int32 GetCount(void);
	static bool IsOwned(int32 idx);
	static bool IsUnlocked(int32 idx);
	static wchar *GetName(int32 idx);   // in the UI language
	static void OnMissionPassed(const char *missionKey);   // CGameHooks::MissionPassed

	// Called from CPickup::Update; the Owns* three also tell CGameHooks what is left out of a save
	static bool OwnsPickup(const CPickup &pickup);
	static bool OwnsObject(const CObject *object);
	static int32 GetPickupRole(const CPickup &pickup, int32 *outIdx);
	static void UpdateRent(int32 idx, CPickup &pickup, uint32 elapsedMs);
	static int32 CollectRent(int32 idx);
	static void BuildBuyPrompt(int32 idx, wchar *dst);   // dst: gUString
	static wchar *GetLockedPrompt(int32 idx);
	static bool Purchase(int32 idx);          // false: nothing changed; a refusal is explained to the player
	static bool IsWaitingForStepOut(int32 idx);
	static void WaitForStepOut(int32 idx);    // the save point stays quiet until the player has left it
	static bool OwnsRadarBlip(int32 arrayIndex);

	// 'PROP' entry of the chunk table in SaveExtChunks.cpp
	static void SaveChunk(CSaveWriter &w);
	static bool LoadChunk(uint16 version, CSaveReader &r);
	static void ResetSaveState(void);

#ifdef DEBUGMENU
	static void RegisterDebugMenu(void);
#endif
};

#endif // PROPERTY_MGR

#endif // __GTA_PROPERTYMGR_H__

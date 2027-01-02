#ifndef __GTA_SELLERTRUCK_H__
#define __GTA_SELLERTRUCK_H__

class CSaveWriter;
class CSaveReader;
class CEntity;
class CVehicle;

// The arms dealer: a truck the player calls by phone that drives up, parks and sells weapons
// out of its back. The first service built on a driven ground unit (GroundUnitMgr.h); the
// shop itself is TruckShop.h, the rules of both are SellerRules.h.
//
// What he sells is data/seller.ini: a list of weapons in up to four tiers, each tier opened
// by a mission of the script. Prices and ammunition are the weapon shops'. Which tiers are
// open is in the save ('SELL'); the truck, the wait until the next call and an order under
// way are not.
class CSellerTruck
{
public:
	enum {
		SAVE_TAG = 0x4C4C4553u,   // 'SELL'
		SAVE_VERSION = 1,
	};

	static void LoadData(void);   // GAMESTAGE_LOAD_DATA: data/seller.ini
	static void Reset(void);      // GAMESTAGE_RESET: no truck, no wait; the tiers stay
	static void Update(void);     // GAMESTAGE_UPDATE, after CGroundUnitMgr::Update
	static void OnTyreShot(CVehicle *vehicle, const CEntity *source);
	static void OnMissionPassed(const char *missionKey);   // g_aMissionPassedHooks

	// The dealer's entry among the phone's contacts; called where the phone registers its own.
	static void RegisterPhoneService(void);

	// 'SELL' entry of the chunk table in SaveExtChunks.cpp: the open tiers, one uint32.
	static void SaveChunk(CSaveWriter &w);
	static bool LoadChunk(uint16 version, CSaveReader &r);
	static void ResetSaveState(void);

#ifdef DEBUGMENU
	static void RegisterDebugMenu(void);   // GAMESTAGE_DEBUG_MENU
#endif
};

#endif // __GTA_SELLERTRUCK_H__

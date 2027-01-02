#ifndef __GTA_CARSHOWROOM_H__
#define __GTA_CARSHOWROOM_H__

class CVehicle;

// Vehicle dealership showroom: a pink selector ring beside a recessed bay with one locked,
// invincible, immovable display vehicle (never owned by the player and never saved).
//
// Stepping into the ring opens a three-step menu styled after the airport hangar selector:
//   STEP_CATEGORY -> STEP_MODEL -> STEP_COLOR
//
// Prices come from CCarValues (data/car_values.ini) when present, with optional fallback
// prices from data/carshop.ini. Purchased vehicles are recorded in COwnedCars ('OCAR' v1,
// single primary colour). Black and near-black colours are excluded from the showroom palette.
// Only the current, fully spawned preview can be bought or repainted. Already-owned models
// with editable paint can be repainted for free. The display itself is never enterable.
class CCarShowroom
{
public:
	static void LoadData(void);          // GAMESTAGE_LOAD_DATA
	static void Reset(void);             // GAMESTAGE_RESET
	static void Update(void);            // GAMESTAGE_UPDATE
	static void RenderSign(void);        // RenderScene (opaque exterior signboard)
	static void ShutdownRender(void);    // GAMESTAGE_SHUTDOWN
	static void DrawMenu(void);          // Hud::Draw
	static bool IsMenuActive(void);      // Replay / hotkey guards

	// Ownership query for g_aRuntimeVehicleOwners (display car is never saved).
	static bool IsManagedVehicle(const CVehicle *vehicle);
	// Ownership query for g_aRuntimeRadarBlipOwners (blip is rebuilt after load).
	static bool OwnsRadarBlip(int32 arrayIndex);

#ifdef GTA_REPLAY
	static bool CanStartReplay(void);    // before changing mode or replacing the recording
	static void SaveForReplay(void);
	static void RestoreAfterReplay(void);
#endif
};

#endif // __GTA_CARSHOWROOM_H__

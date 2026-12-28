#ifndef __GTA_GROUNDUNITMGR_H__
#define __GTA_GROUNDUNITMGR_H__

#include "DeliveryRules.h"
#include "GameHooks.h"

class CVehicle;

// Ground units: vehicles the fork brings to the player at run time. A service orders one
// (the phone's mechanic is the first), the manager finds the place (DeliveryPoint.h), makes
// the vehicle there when the time has come, marks it with the arrow the game puts over mission
// cars, and lets it go when the player has taken it or has not come for it.
//
// What a unit is, for now: one empty car that appears at its place. Units that drive up, crews
// and boats come with the services that need them; an order then says more, the rest stays.
//
// A unit's vehicle is the manager's from the moment it is made until it is let go. While it
// waits it is a mission vehicle that no save holds (g_aRuntimeVehicleOwners) and its marker a
// blip no save holds (g_aRuntimeRadarBlipOwners); the marker shows over the car only, not on
// the radar. Let go, the car is an ordinary car of the world: taken by the player it is kept
// like any car he has driven, otherwise the engine takes it away in time. The manager never
// deletes a vehicle.

enum eGroundUnitEvent
{
	GROUNDUNIT_DELIVERED,   // the vehicle stands at its place and waits for the player
	GROUNDUNIT_FAILED,      // the order came to nothing: why says what was in the way
	GROUNDUNIT_CANCELLED,   // the order was dropped: the player went down, or Cancel
	GROUNDUNIT_TAKEN,       // the player sits in it
	GROUNDUNIT_EXPIRED,     // nobody came for it, or the same owner got another one
	GROUNDUNIT_DESTROYED,   // it was wrecked while it waited
};

struct GroundUnitOrder
{
	const char *owner;       // who orders, a string that stays. One vehicle waits per owner:
	                         // the next one delivered lets the one before go
	int32 model;             // a car
	uint32 delayMs;          // from the order to the vehicle, in game time
	uint32 waitMs;           // how long the vehicle waits for the player
	// May be nil. Asked right before the vehicle is made; false drops the order (GROUNDUNIT_FAILED).
	bool (*mayDeliver)(void);
	// May be nil. unit is the handle Order gave. After every event but GROUNDUNIT_DELIVERED the
	// unit is gone and the handle stands for nothing; a new order may be placed from here.
	void (*onEvent)(uint32 unit, eGroundUnitEvent event, Dispatch::eRefusal why);
};

class CGroundUnitMgr
{
public:
	enum { MAX_UNITS = 4 };

	static void Reset(void);        // GAMESTAGE_RESET: forget, touch nothing
	static void Update(void);       // GAMESTAGE_UPDATE
	static void EndSession(void);   // GAMESTAGE_SESSION_END: forget; the world goes with its vehicles
	static void OnPlayerDown(ePlayerDownReason reason);   // g_aPlayerDownHooks

	// Places an order. The place is looked for now, so that an order that cannot be met costs
	// nothing, and again when the vehicle is due. 0 when it is refused; why (may be nil) says why.
	static uint32 Order(const GroundUnitOrder &order, Dispatch::eRefusal *why = nil);
	// Drops an order that is not delivered yet, or lets a waiting vehicle go. No event.
	static void Cancel(uint32 unit);
	static bool IsOrdered(uint32 unit);     // on its way
	static bool IsWaiting(uint32 unit);     // delivered and not taken yet
	static CVehicle *GetVehicle(uint32 unit);   // of a waiting unit; nil otherwise

	static bool IsManagedVehicle(const CVehicle *vehicle);   // g_aRuntimeVehicleOwners
	static bool OwnsRadarBlip(int32 arrayIndex);             // g_aRuntimeRadarBlipOwners

#ifdef DEBUGMENU
	static void RegisterDebugMenu(void);   // GAMESTAGE_DEBUG_MENU
#endif
};

#endif // __GTA_GROUNDUNITMGR_H__

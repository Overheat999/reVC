#ifndef __GTA_GROUNDUNITMGR_H__
#define __GTA_GROUNDUNITMGR_H__

#include "DeliveryRules.h"
#include "DriveRules.h"
#include "GameHooks.h"

class CPed;
class CVehicle;

// Ground units: vehicles the fork brings to the player, or to a point, at run time. A service
// orders one (the phone's mechanic is the first) and the manager finds the place
// (DeliveryPoint.h). What the vehicle then does is one of two things.
//
// Placed: an empty car appears at its place when the time has come, marked with the arrow the
// game puts over mission cars, and is let go when the player has taken it or has not come.
//
// Driven: a car with a driver enters the world out of sight on the road network, drives to
// its place (GroundDrive.h), stands there as long as the order says and drives off. On the
// way a watchdog sees to it that it gets on (DriveRules.h). While it is the manager's it does
// one of four things: drive to a point, stand, cruise, leave. Crews that get out, units that
// follow, chase or patrol a route, and boats come with the services that need them.
//
// A unit's vehicle is the manager's from the moment it is made until it is let go. Until then
// it is a mission vehicle that no save holds (g_aRuntimeVehicleOwners) and its marker a blip
// no save holds (g_aRuntimeRadarBlipOwners); the marker shows over the car only, and on the
// radar when the order asks for it. Let go, the car is an ordinary car of the world, and so is its driver: taken by the
// player a placed car is kept like any car he has driven, otherwise the engine takes it away
// in time. The manager never deletes a vehicle.

enum eGroundUnitEvent
{
	GROUNDUNIT_DELIVERED,   // the vehicle stands at its place
	GROUNDUNIT_FAILED,      // the order came to nothing: why says what was in the way
	GROUNDUNIT_CANCELLED,   // the order was dropped: the player went down or too far away, or Cancel
	GROUNDUNIT_TAKEN,       // the player sits in it
	GROUNDUNIT_EXPIRED,     // nobody came for it, or the same owner got another one
	GROUNDUNIT_DESTROYED,   // it was wrecked
	// Of driven units only.
	GROUNDUNIT_BLOCKED,     // it did not get to its place, or cruising did not get on, and has driven off
	GROUNDUNIT_CREW_LOST,   // its driver is dead or out of his seat; the vehicle is left where it is
	GROUNDUNIT_LEFT,        // it has driven off: its time at the place was over, or Leave
};

struct GroundUnitOrder
{
	const char *owner;       // who orders, a string that stays. One placed vehicle waits per
	                         // owner: the next one delivered lets the one before go
	int32 model;             // a car
	uint32 delayMs;          // from the order to the vehicle, in game time
	uint32 waitMs;           // placed: how long the vehicle waits for the player.
	                         // Driven: how long it stands at its place before it leaves
	// May be nil. Asked right before the vehicle is made; false drops the order (GROUNDUNIT_FAILED).
	bool (*mayDeliver)(void);
	// May be nil. unit is the handle Order gave. After every event but GROUNDUNIT_DELIVERED the
	// unit is gone and the handle stands for nothing; a new order may be placed from here.
	void (*onEvent)(uint32 unit, eGroundUnitEvent event, Dispatch::eRefusal why);

	// The rest is for a driven unit. An order that leaves it out is for a placed one.
	bool driven;
	bool toPoint;            // to point instead of to the player
	CVector point;           // about a metre above the ground, as a ped's centre is
	int32 driverModel;       // a ped
	Drive::Profile profile;
	uint32 radarColour;      // 0: the arrow over the vehicle only. Otherwise a dot on the radar as well,
	                         // dot and arrow in this colour: 0xRRGGBBAA, not one of the values 1 to 6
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
	// Drops an order whose vehicle is not made yet, or lets the vehicle go. No event.
	static void Cancel(uint32 unit);
	static bool IsOrdered(uint32 unit);     // ordered, the vehicle is not made yet
	static bool IsOnTheWay(uint32 unit);    // driven: the vehicle drives to its place
	static bool IsWaiting(uint32 unit);     // the vehicle stands at its place
	static CVehicle *GetVehicle(uint32 unit);   // nil while it is only ordered
	static CPed *GetDriver(uint32 unit);        // of a driven unit that has its vehicle; nil when he is gone

	// What a driven unit that has its vehicle can be told; each takes the place of what it
	// was doing. DriveTo: to a place near point, GROUNDUNIT_DELIVERED when it stands there; a
	// reason instead of REFUSE_NONE when there is no such place, and the unit goes on as it was.
	// Hold: stand where it is for waitMs, then leave. Leave: drive off now, GROUNDUNIT_LEFT;
	// in a hurry it goes fast and round the traffic, as one that flees.
	// Hold and Leave are false for a unit that cannot be told so.
	static Dispatch::eRefusal DriveTo(uint32 unit, const CVector &point);
	static bool Hold(uint32 unit, uint32 waitMs);
	static bool Leave(uint32 unit, bool hurry = false);
	// Cruise: drive round the roads as traffic does, in the order's profile, and stay near a
	// centre: the player wherever he goes (centre nil), or a point, about a metre above the
	// ground as the order's is. Farther from it than radius (Drive::LeashRadius: 80 m at
	// least, and round the player three quarters of the profile's range at most) the unit is
	// sent back to a place near the centre, on any road of the network within 0.6 of the
	// radius, and cruises on from there. Told to cruise round a point far away, it drives
	// there first. It cruises until it is told something else or is over, and while it does
	// no event comes; a unit that is cruising already is only given its new leash. It is over
	// for the reasons any unit is, and GROUNDUNIT_BLOCKED when it does not get on. Round the
	// player a radius of about 100 m keeps it where the map is loaded.
	// A reason instead of REFUSE_NONE, and the unit goes on as it was: REFUSE_NOT_READY for a
	// unit that cannot be told so, and for a point one of the reasons that are about the roads.
	static Dispatch::eRefusal Cruise(uint32 unit, float radius, const CVector *centre = nil);
	static bool IsCruising(uint32 unit);

	static bool IsManagedVehicle(const CVehicle *vehicle);   // g_aRuntimeVehicleOwners
	static bool OwnsRadarBlip(int32 arrayIndex);             // g_aRuntimeRadarBlipOwners

#ifdef DEBUGMENU
	static void RegisterDebugMenu(void);   // GAMESTAGE_DEBUG_MENU
#endif
};

#endif // __GTA_GROUNDUNITMGR_H__

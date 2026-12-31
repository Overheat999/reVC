#ifndef __GTA_HOTCAR_H__
#define __GTA_HOTCAR_H__

#include "RandomEventRules.h"
#include "TaskMgr.h"

class CVehicle;

// The hot car: the first random event (RandomEventMgr.h).
//
// The offer. A buyer wants a certain car, one of the cars data/car_values.ini marks Hot. A
// ground unit (GroundUnitMgr.h) brings one onto the road near the player, with an ordinary
// driver, its doors unlocked, a dot on the radar and the arrow over it, and has it cruise
// round him as traffic does. The help box names the car and the price. The offer stands for
// two minutes; the player may leave it alone. With the driver out of his seat, however that
// came about, the unit is over and the car is this module's: it keeps its dot and waits for
// the player. When he sits at its wheel the task starts.
//
// The task. Two stars, a place 800 to 1500 m away on a road he can drive to, a ring on the
// ground there, a clock and the price on the screen. That far away the map is not in memory:
// the place is taken off the roads and settled, with ground and room, when the car is near.
// The price falls with the worst state the
// car has been in since he took it; no Pay 'n' Spray takes the car while the task runs. In
// the ring and standing, he is made to get out; out, the car is locked to him and paid for,
// his wanted level is cleared and the task has passed. A buyer killed before payment fails
// the task; an unloaded buyer is replaced. The task also fails with the car wrecked
// or in the water, runs out with the clock, and is cancelled when he leaves the car for more
// than 30 s or 50 m. However it ends short of passing, the car stays where it is, his.
//
// After the task. The buyer, who has stood at the roadside since the car was near, gets in
// and drives off as traffic; if he cannot within 15 s, the car stays where it is. Either way
// it stays locked to the player: sold is sold.
//
// Nothing of this is in the save. The rules are in HotCarRules.h.
class CHotCar
{
public:
	static void Reset(void);    // GAMESTAGE_RESET: forget, touch nothing
	static void Update(void);   // GAMESTAGE_UPDATE: the buyer and the car after the task
	static void OnPedKilled(CPed *victim, CEntity *killer, eWeaponType weapon, bool headshot);

	// The row of g_aRandomEvents.
	static bool Wants(void);
	static bool Offer(void);
	static RandEvent::eOffer Ask(void);
	static void Withdraw(void);

	// The row of g_aGameTasks, named kTaskName.
	static void TaskStart(void);
	static void TaskUpdate(void);
	static void TaskEnd(eTaskEnd why);

	// CGarages::IsCarSprayable: the car a task is bringing to its buyer.
	static bool BlocksPayNSpray(const CVehicle *vehicle);
	static bool HoldingForBuyer(const CVehicle *vehicle);
	static bool OwnsRadarBlip(int32 arrayIndex);   // g_aRuntimeRadarBlipOwners

#ifdef DEBUGMENU
	static void RegisterDebugMenu(void);   // GAMESTAGE_DEBUG_MENU
#endif
};

#endif // __GTA_HOTCAR_H__

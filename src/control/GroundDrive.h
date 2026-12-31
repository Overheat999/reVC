#ifndef __GTA_GROUNDDRIVE_H__
#define __GTA_GROUNDDRIVE_H__

#include "DeliveryPoint.h"
#include "DriveRules.h"

class CPed;
class CVehicle;

// A ground unit that drives: the engine side of DriveRules.h. It finds where the vehicle
// enters the world, makes it there with its driver, hands the drive to the engine's autopilot
// and takes the vehicle back out of the fork's hands. Which unit does what and when is
// GroundUnitMgr.h's business; nothing here remembers a vehicle.
//
// The driver is a mission character and the vehicle a mission vehicle: the engine neither
// takes them away nor lets anyone steal the car. Whoever calls Enter has to call Release.

// Where a vehicle enters the world, bound for a place.
struct DriveEntry
{
	DeliveryPoint point;   // on the road, in its lane, facing the way it will go; dist is from the place
	float route;           // to the place by road, in metres
	int32 arriveFrom;      // the node the way reaches the place's node by; -1 when it is too long to tell
};

class CGroundDrive
{
public:
	// The way by road from a road node to a place. False when there is none. second is the
	// node after fromNode on it; arriveFrom as in DriveEntry.
	static bool Route(int32 fromNode, const DeliveryPoint &place, float &route, int32 &second, int32 &arriveFrom);

	// The entry for a vehicle bound for place. report (may be nil) is filled in either way.
	static bool FindEntry(const DeliveryPoint &place, const Drive::EntryLimits &limits, DriveEntry &entry,
		Drive::EntryReport *report = nil);

	// Moves place into the lane of a vehicle that comes from arriveFrom, facing the way it
	// drives, when there is room there; otherwise place stays. centre is what place is near.
	static void FaceArrival(DeliveryPoint &place, int32 arriveFrom, const CVector &centre);

	// The road node nearest to a vehicle, for Route.
	static int32 NodeNear(CVehicle *vehicle);

	// Makes the vehicle at entry with its driver in the seat; both models have to be loaded
	// and the pools have room. The vehicle stands until DriveTo.
	static CVehicle *Enter(int32 model, int32 driverModel, const DriveEntry &entry, const Drive::Profile &profile,
		CPed **driver);

	static void DriveTo(CVehicle *vehicle, const CVector &place, const Drive::Profile &profile);
	// Every frame of a vehicle on its way: its speed over the last stretch. Of one that
	// cruises as well, where the place is not asked.
	static void Tend(CVehicle *vehicle, const CVector &place, const Drive::Profile &profile);
	// Joins the roads where the vehicle is and drives on along them as traffic does, at the
	// profile's speed and in its style, for as long as nothing else is asked of it.
	static void Cruise(CVehicle *vehicle, const Drive::Profile &profile);
	// A vehicle that cruises and goes round the traffic though its profile has it wait behind
	// it. The engine has a cruising car do so that has stood for 30 s (CCarAI::UpdateCarAI, one
	// car in eight) or nose to nose with another for 15 s (CCarCtrl::SlowCarDownForOtherCar),
	// and leaves it at that; GoRound does the same. EndRound gives it its profile's style
	// back; false, and nothing done, while the engine has it reverse or swerve.
	static bool GoesRound(const CVehicle *vehicle, const Drive::Profile &profile);
	static void GoRound(CVehicle *vehicle);
	// Backs up for ms, as the engine has a car do that stands against something, and then
	// goes on with what it was doing.
	static void BackUp(CVehicle *vehicle, uint32 ms);
	static bool EndRound(CVehicle *vehicle, const Drive::Profile &profile);
	// The autopilot has ended the drive.
	static bool HasStopped(const CVehicle *vehicle);
	// Stands where it is until told otherwise.
	static void Halt(CVehicle *vehicle);
	// Puts a vehicle on its way at an entry, as it stood there when it was made.
	static void Relocate(CVehicle *vehicle, const DriveEntry &entry);

	// Is the driver alive and in his seat?
	static bool HasDriver(const CVehicle *vehicle, const CPed *driver);
	// Does a red light or a raised bridge hold the vehicle?
	static bool IsHeldUp(CVehicle *vehicle);
	// Would the player see the vehicle jump: it is in the picture, or close to him?
	static bool IsWatched(CVehicle *vehicle);

	// Vehicle and driver become traffic: he drives on, the engine takes them away when they
	// are far enough. Without a driver in his seat the vehicle is left standing. Either may be
	// nil. The vehicle stays a mission vehicle: that is its owner's to change. In a hurry he
	// drives fast and round the traffic instead of with it.
	static void Release(CVehicle *vehicle, CPed *driver, bool hurry = false);
	// The driver of a vehicle that is gone was deleted with it, as a mission character.
	static void DriverGone(void);
};

#endif // __GTA_GROUNDDRIVE_H__

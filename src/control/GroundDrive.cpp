#include "common.h"

#include "GroundDrive.h"
#include "Automobile.h"
#include "CarCtrl.h"
#include "CivilianPed.h"
#include "ColStore.h"
#include "PathFind.h"
#include "PlayerInfo.h"
#include "PlayerPed.h"
#include "Population.h"
#include "Script.h"
#include "Timer.h"
#include "TrafficLights.h"
#include "World.h"
#include "Zones.h"

enum
{
	MAX_ENTRY_CANDIDATES = 48,   // the nearest to the place of the road nodes in the ring
	MAX_ROUTE_TRIES = 8,         // of them, in their order, this many are asked for their way by road
};

static const int32 kReleaseSpeed = 12;      // the cruise speed of a vehicle that has become traffic
static const int32 kFleeSpeed = 28;         // and of one that leaves in a hurry
static const float kWatchedDist = 40.0f;    // closer to the player than this he notices a vehicle jump, seen or not

bool
CGroundDrive::Route(int32 fromNode, const DeliveryPoint &place, float &route, int32 &second, int32 &arriveFrom)
{
	if (fromNode < 0 || fromNode >= ThePaths.m_numCarPathNodes ||
	    !CDeliveryPoint::IsOpenRoad(place.node) || fromNode == place.node)
		return false;
	CPathNode *way[MAX_ROUTE_NODES];
	int16 count = 0;
	float dist = 0.0f;
	// The way runs from fromNode (way[0]) to the place's node, or as far as way has room.
	ThePaths.DoPathSearch(PATH_CAR, ThePaths.m_pathNodes[fromNode].GetPosition(), fromNode, place.pos,
		way, &count, MAX_ROUTE_NODES, nil, &dist, 999999.9f, place.node);
	if (count < 2 || way[0] != &ThePaths.m_pathNodes[fromNode] || way[count - 1] != &ThePaths.m_pathNodes[place.node])
		return false;
	for (int32 i = 0; i < count; i++)
		if (way[i]->bWaterPath || (i > 0 && way[i]->bDisabled && !way[i - 1]->bDisabled))
			return false;
	route = dist;
	second = (int32)(way[1] - ThePaths.m_pathNodes);
	arriveFrom = (int32)(way[count - 2] - ThePaths.m_pathNodes);
	return true;
}

bool
CGroundDrive::FindEntry(const DeliveryPoint &place, const Drive::EntryLimits &limits, DriveEntry &entry,
	Drive::EntryReport *report)
{
	// The nodes of the road network in the ring around the place, nearest first. A node with
	// two links is on a road between junctions: the vehicle stands in a lane and has a way on.
	const int32 network = CDeliveryPoint::MainNetwork();
	int32 nodes[MAX_ENTRY_CANDIDATES];
	float nodeDist[MAX_ENTRY_CANDIDATES];
	int32 count = 0;
	for (int32 i = 0; i < ThePaths.m_numCarPathNodes; i++) {
		const CPathNode &node = ThePaths.m_pathNodes[i];
		if (node.numLinks != 2 || (uint8)node.group != network || !CDeliveryPoint::IsOpenRoad(i))
			continue;
		const float dx = node.x / 8.0f - place.pos.x, dy = node.y / 8.0f - place.pos.y;
		const float d2 = dx * dx + dy * dy;
		if (d2 < SQR(limits.minDist) || d2 > SQR(limits.maxDist))
			continue;
		const float d = Sqrt(d2);
		if (count == MAX_ENTRY_CANDIDATES && d >= nodeDist[count - 1])
			continue;
		int32 at = count < MAX_ENTRY_CANDIDATES ? count++ : count - 1;
		for (; at > 0 && nodeDist[at - 1] > d; at--) {
			nodes[at] = nodes[at - 1];
			nodeDist[at] = nodeDist[at - 1];
		}
		nodes[at] = i;
		nodeDist[at] = d;
	}

	const CVector player = FindPlayerCoors();
	Drive::Entry candidates[MAX_ENTRY_CANDIDATES];
	for (int32 i = 0; i < count; i++) {
		const CVector pos = ThePaths.m_pathNodes[nodes[i]].GetPosition();
		candidates[i].dist = nodeDist[i];
		candidates[i].fromPlayer = (pos - player).Magnitude2D();
		candidates[i].loaded = CColStore::HasCollisionLoaded(CVector2D(pos));
		candidates[i].visible = CDeliveryPoint::IsSeen(pos);
	}

	int32 order[MAX_ENTRY_CANDIDATES];
	Drive::EntryReport local;
	const int32 usable = Drive::RankEntries(candidates, count, limits, order, MAX_ENTRY_CANDIDATES, &local);
	bool found = false;
	for (int32 i = 0; i < usable && local.tried < MAX_ROUTE_TRIES && !found; i++) {
		const Drive::Entry &candidate = candidates[order[i]];
		const int32 node = nodes[order[i]];
		local.tried++;
		float route = 0.0f;
		int32 second = -1, arriveFrom = -1;
		if (!Route(node, place, route, second, arriveFrom) || !Drive::RouteOk(route, candidate.dist, limits)) {
			local.noRoute++;
			continue;
		}
		// In its lane, facing the node the way goes to next; not against a one-way road.
		DeliveryPoint spot;
		bool withTraffic = false;
		const bool ground = CDeliveryPoint::PointAtNode(node, second, false, place.pos, spot, &withTraffic);
		// Where the map is not loaded there is no ground to find and nothing to stand in the way.
		if (!withTraffic || (candidate.loaded && (!ground || !CDeliveryPoint::IsUsable(spot)))) {
			local.blocked++;
			continue;
		}
		entry.point = spot;
		entry.route = route;
		entry.arriveFrom = arriveFrom;
		found = true;
	}
	if (report != nil)
		*report = local;
	return found;
}

void
CGroundDrive::FaceArrival(DeliveryPoint &place, int32 arriveFrom, const CVector &centre)
{
	if (arriveFrom < 0 || place.node < 0)
		return;
	DeliveryPoint side;
	if (CDeliveryPoint::PointAtNode(place.node, arriveFrom, true, centre, side, nil) && CDeliveryPoint::IsUsable(side))
		place = side;
}

int32
CGroundDrive::NodeNear(CVehicle *vehicle)
{
	return ThePaths.FindNodeClosestToCoors(vehicle->GetPosition(), PATH_CAR, 999999.9f);
}

CVehicle *
CGroundDrive::Enter(int32 model, int32 driverModel, const DriveEntry &entry, const Drive::Profile &profile, CPed **driver)
{
	CAutomobile *car = new CAutomobile(model, MISSION_VEHICLE);
	CVector pos = entry.point.pos;
	pos.z += car->GetDistanceFromCentreOfMassToBaseOfModel();
	car->SetStatus(STATUS_PHYSICS);
	car->bIsLocked = false;
	car->m_nDoorLock = profile.locked ? CARLOCK_LOCKED : CARLOCK_UNLOCKED;
	car->bEngineOn = true;
	car->AutoPilot.m_nCarMission = MISSION_NONE;
	car->AutoPilot.m_nTempAction = TEMPACT_NONE;
	car->AutoPilot.m_nCruiseSpeed = 0;
	car->AutoPilot.m_nCurrentLane = car->AutoPilot.m_nNextLane = 0;
	car->m_nZoneLevel = CTheZones::GetLevelFromPosition(&pos);
	car->SetPosition(pos);
	car->SetOrientation(0.0f, 0.0f, entry.point.heading);
	car->m_vecMoveSpeed = CVector(0.0f, 0.0f, 0.0f);
	car->m_vecTurnSpeed = CVector(0.0f, 0.0f, 0.0f);
	car->GetMatrix().UpdateRW();
	car->UpdateRwFrame();
	// Without the map under it the vehicle would fall: it stands until the map is there (Tend),
	// as the cars a mission script makes do.
	if (!CColStore::HasCollisionLoaded(CVector2D(pos)))
		car->bIsStaticWaitingForCollision = true;
	CWorld::Add(car);

	// What the script command that makes a character in a car does.
	CCivilianPed *ped = new CCivilianPed(PEDTYPE_CIVMALE, driverModel);
	ped->CharCreatedBy = MISSION_CHAR;
	ped->bRespondsToThreats = false;
	ped->bAllowMedicsToReviveMe = false;
	ped->bIsPlayerFriend = false;
	ped->SetPosition(pos);
	ped->SetOrientation(0.0f, 0.0f, 0.0f);
	ped->m_nZoneLevel = car->m_nZoneLevel;
	CWorld::Add(ped);
	car->SetDriver(ped);
	ped->m_pMyVehicle = car;
	ped->m_pMyVehicle->RegisterReference((CEntity **)&ped->m_pMyVehicle);
	ped->bInVehicle = true;
	ped->SetPedState(PED_DRIVING);
	ped->bUsesCollision = false;
	ped->AddInCarAnims(car, true);
	CPopulation::ms_nTotalMissionPeds++;

	*driver = ped;
	return car;
}

void
CGroundDrive::DriveTo(CVehicle *vehicle, const CVector &place, const Drive::Profile &profile)
{
	// As CCarAI::GetCarToGoToCoors, with the profile's style and speed.
	vehicle->AutoPilot.m_nDrivingStyle = profile.lawful ? DRIVINGSTYLE_STOP_FOR_CARS : DRIVINGSTYLE_AVOID_CARS;
	vehicle->AutoPilot.m_nCruiseSpeed = (uint8)profile.speed;
	vehicle->AutoPilot.m_nTempAction = TEMPACT_NONE;
	vehicle->AutoPilot.m_nAntiReverseTimer = CTimer::GetTimeInMilliseconds();
	vehicle->bEngineOn = true;
	vehicle->SetStatus(STATUS_PHYSICS);
	vehicle->AutoPilot.m_nCarMission = CCarCtrl::JoinCarWithRoadSystemGotoCoors(vehicle, place, false) ?
		MISSION_GOTOCOORDS_STRAIGHT : MISSION_GOTOCOORDS;
}

static uint8
StyleOf(bool lawful)
{
	return lawful ? DRIVINGSTYLE_STOP_FOR_CARS : DRIVINGSTYLE_AVOID_CARS;
}

// The vehicle joins the roads where it is and drives on along them as traffic does: what
// CAR_WANDER_RANDOMLY has a script's car do.
static void
JoinTraffic(CVehicle *vehicle, bool lawful, int32 speed)
{
	vehicle->AutoPilot.m_nDrivingStyle = StyleOf(lawful);
	vehicle->AutoPilot.m_nCruiseSpeed = (uint8)speed;
	vehicle->AutoPilot.m_nAntiReverseTimer = CTimer::GetTimeInMilliseconds();
	vehicle->bEngineOn = true;
	vehicle->SetStatus(STATUS_PHYSICS);
	CCarCtrl::JoinCarWithRoadSystem(vehicle);
	vehicle->AutoPilot.m_nCarMission = MISSION_CRUISE;
}

void
CGroundDrive::Tend(CVehicle *vehicle, const CVector &place, const Drive::Profile &profile)
{
	if (vehicle->bIsStaticWaitingForCollision) {
		if (!CColStore::HasCollisionLoaded(CVector2D(vehicle->GetPosition())))
			return;
		vehicle->bIsStaticWaitingForCollision = false;
		if (!vehicle->GetIsStatic())
			vehicle->AddToMovingList();
	}
	// On the road the profile's speed; heading straight for the place, slower as it gets near.
	// The straight line is no measure before that: the road may pass the place close by.
	const uint8 mission = vehicle->AutoPilot.m_nCarMission;
	if (mission == MISSION_GOTOCOORDS)
		vehicle->AutoPilot.m_nCruiseSpeed = (uint8)profile.speed;
	else if (mission == MISSION_GOTOCOORDS_STRAIGHT)
		vehicle->AutoPilot.m_nCruiseSpeed = (uint8)Drive::ApproachSpeed(profile.speed, (place - vehicle->GetPosition()).Magnitude2D());
}

void
CGroundDrive::Cruise(CVehicle *vehicle, const Drive::Profile &profile)
{
	vehicle->AutoPilot.m_nTempAction = TEMPACT_NONE;
	JoinTraffic(vehicle, profile.lawful, profile.speed);
}

bool
CGroundDrive::GoesRound(const CVehicle *vehicle, const Drive::Profile &profile)
{
	return vehicle->AutoPilot.m_nDrivingStyle != StyleOf(profile.lawful);
}

void
CGroundDrive::GoRound(CVehicle *vehicle)
{
	vehicle->AutoPilot.m_nDrivingStyle = DRIVINGSTYLE_AVOID_CARS;
}

void
CGroundDrive::BackUp(CVehicle *vehicle, uint32 ms)
{
	// As CCarAI::UpdateCarAI does for a car that has stood against something for two seconds.
	vehicle->AutoPilot.m_nTempAction = TEMPACT_REVERSE;
	vehicle->AutoPilot.m_nTimeTempAction = CTimer::GetTimeInMilliseconds() + ms;
	vehicle->AutoPilot.m_nAntiReverseTimer = CTimer::GetTimeInMilliseconds();
}

bool
CGroundDrive::EndRound(CVehicle *vehicle, const Drive::Profile &profile)
{
	if (vehicle->AutoPilot.m_nTempAction != TEMPACT_NONE)
		return false;
	vehicle->AutoPilot.m_nDrivingStyle = StyleOf(profile.lawful);
	return true;
}

bool
CGroundDrive::HasStopped(const CVehicle *vehicle)
{
	// CCarAI::UpdateCarAI ends a drive to a point within 3 m of it.
	return vehicle->AutoPilot.m_nCarMission == MISSION_NONE;
}

void
CGroundDrive::Halt(CVehicle *vehicle)
{
	vehicle->AutoPilot.m_nCarMission = MISSION_STOP_FOREVER;
	vehicle->AutoPilot.m_nTempAction = TEMPACT_NONE;
	vehicle->AutoPilot.m_nCruiseSpeed = 0;
}

void
CGroundDrive::Relocate(CVehicle *vehicle, const DriveEntry &entry)
{
	CVector pos = entry.point.pos;
	pos.z += vehicle->GetDistanceFromCentreOfMassToBaseOfModel();
	vehicle->Teleport(pos);   // CAutomobile's: out of the world, moved, speeds and springs reset, back in; the driver goes with it
	vehicle->SetHeading(entry.point.heading);
	vehicle->GetMatrix().UpdateRW();
	vehicle->UpdateRwFrame();
}

bool
CGroundDrive::HasDriver(const CVehicle *vehicle, const CPed *driver)
{
	return driver != nil && vehicle->pDriver == driver && driver->bInVehicle &&
		driver->m_nPedState != PED_DIE && driver->m_nPedState != PED_DEAD;
}

bool
CGroundDrive::IsHeldUp(CVehicle *vehicle)
{
	if (vehicle->bIsStaticWaitingForCollision)
		return true;
	const uint8 style = vehicle->AutoPilot.m_nDrivingStyle;
	// Only these two styles stop at a red light (CCarCtrl::SteerAICarWithPhysicsFollowPath).
	if ((style == DRIVINGSTYLE_STOP_FOR_CARS || style == DRIVINGSTYLE_SLOW_DOWN_FOR_CARS) &&
	    CTrafficLights::ShouldCarStopForLight(vehicle, false))
		return true;
	return CTrafficLights::ShouldCarStopForBridge(vehicle);
}

bool
CGroundDrive::IsWatched(CVehicle *vehicle)
{
	const CVector pos = vehicle->GetPosition();
	return (pos - FindPlayerCoors()).MagnitudeSqr2D() < SQR(kWatchedDist) || CDeliveryPoint::IsSeen(pos);
}

void
CGroundDrive::Release(CVehicle *vehicle, CPed *driver, bool hurry)
{
	const bool seated = vehicle != nil && vehicle->GetStatus() != STATUS_WRECKED && HasDriver(vehicle, driver);
	// The driver becomes a character of the world and is counted as one (the script's way of
	// letting a mission character go). A dead one is then cleared away like any other.
	if (driver != nil && driver->CharCreatedBy == MISSION_CHAR)
		CTheScripts::CleanUpThisPed(driver);
	if (vehicle == nil)
		return;
	vehicle->m_nDoorLock = CARLOCK_UNLOCKED;
	if (vehicle->bIsStaticWaitingForCollision) {
		vehicle->bIsStaticWaitingForCollision = false;
		if (!vehicle->GetIsStatic())
			vehicle->AddToMovingList();
	}
	vehicle->AutoPilot.m_nTempAction = TEMPACT_NONE;
	if (seated) {
		JoinTraffic(vehicle, !hurry, hurry ? kFleeSpeed : kReleaseSpeed);
	} else if (vehicle->GetStatus() != STATUS_WRECKED) {
		vehicle->AutoPilot.m_nCarMission = MISSION_NONE;
		vehicle->AutoPilot.m_nCruiseSpeed = 0;
	}
}

void
CGroundDrive::DriverGone(void)
{
	// CPed's destructor does not take a mission character off this count; who made him does.
	if (CPopulation::ms_nTotalMissionPeds > 0)
		CPopulation::ms_nTotalMissionPeds--;
}

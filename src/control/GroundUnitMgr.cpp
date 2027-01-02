#include "common.h"

#include "GroundUnitMgr.h"
#include "Automobile.h"
#include "CarCtrl.h"
#include "ColStore.h"
#include "DeliveryPoint.h"
#include "General.h"
#include "GroundDrive.h"
#include "ModelIndices.h"
#include "ModelInfo.h"
#include "PlayerPed.h"
#include "Pools.h"
#include "Radar.h"
#include "Replay.h"
#include "Streaming.h"
#include "Timer.h"
#include "World.h"
#ifdef DEBUGMENU
#include "Font.h"
#include "Hud.h"
#include "Messages.h"
#include "debugmenu.h"
#endif

enum
{
	UNIT_FREE,
	UNIT_ORDERED,   // the order is in, the vehicle is not made yet
	UNIT_ENROUTE,   // driven: the vehicle drives to its place
	UNIT_WAITING,   // the vehicle stands at its place
	UNIT_CRUISING,  // driven: the vehicle drives round the roads near a centre
};

struct GroundUnit
{
	uint8 state;
	uint32 generation;      // high 24 bits of a handle; the slot plus one occupies the low byte
	GroundUnitOrder order;
	float ageMs;            // in this state, in game time; a replay does not count
	DeliveryPoint placed;   // ordered: the place found when the order came in.
	                        // Driven, with its vehicle: the place it drives to or stands at
	CVector centre;         // driven, with its vehicle: what that place is near
	int32 vehicleRef;       // with its vehicle: the vehicle, as the pool knows it
	int32 blip;             // with its vehicle: its marker; -1 for none
	int32 driverRef;        // driven: its driver, as the pool knows him; -1 for none
	Drive::Watch watch;     // en route, cruising
	float logMs;            // Profile::remote: since the last line in the log
	// Cruising.
	float leash;            // how far from its centre it goes before it is sent back
	bool leashPlayer;       // the centre is the player, wherever he goes; otherwise leashCentre
	CVector leashCentre;
	bool returning;         // it is on its way back to placed, which was found near centre
	float leashWaitMs;      // what is left of Drive::kLeashRetryMs
	Drive::Watch roam;      // not returning: does it get somewhere (Drive::RoamWatch)
	bool goingRound;        // not returning: it goes round the traffic though its profile says otherwise,
	CVector2D roundFrom;    // since it was here
};

static GroundUnit s_units[CGroundUnitMgr::MAX_UNITS];

static const float kModelWaitMs = 8000.0f;   // how long past its time an order waits for its models
static const int32 kVehiclePoolHeadroom = 8; // free vehicle slots a unit leaves for traffic and missions
static const int32 kPedPoolHeadroom = 8;     // and free ped slots
// The engine keeps the map's collision in memory about 120 m around the player (the col boxes
// are grown by that much, CFileLoader::LoadCollisionFile) and drops the rest. A unit's vehicle
// is not taken away with it, as traffic is: farther off than this it may be left without ground.
static const float kMapSureDist = 110.0f;

static uint32
HandleOf(const GroundUnit &unit)
{
	return (unit.generation << 8) | (uint32)(&unit - s_units + 1);
}

static GroundUnit *
Resolve(uint32 handle)
{
	const uint32 index = (handle & 0xFF) - 1;
	if (index >= CGroundUnitMgr::MAX_UNITS)
		return nil;
	GroundUnit *unit = &s_units[index];
	return unit->state != UNIT_FREE && unit->generation == (handle >> 8) ? unit : nil;
}

static void
Free(GroundUnit &unit)
{
	const uint32 next = (unit.generation + 1) & 0xFFFFFFu;
	unit = GroundUnit();
	unit.generation = next ? next : 1;
	unit.vehicleRef = -1;
	unit.blip = -1;
	unit.driverRef = -1;
}

static bool
HasVehicle(const GroundUnit &unit)
{
	return unit.state == UNIT_ENROUTE || unit.state == UNIT_WAITING || unit.state == UNIT_CRUISING;
}

static CVehicle *
VehicleOf(const GroundUnit &unit)
{
	return HasVehicle(unit) ? CPools::GetVehiclePool()->GetAt(unit.vehicleRef) : nil;
}

static CPed *
DriverOf(const GroundUnit &unit)
{
	return HasVehicle(unit) && unit.driverRef != -1 ? CPools::GetPedPool()->GetAt(unit.driverRef) : nil;
}

// Where the unit's marker is in the radar's table; -1 when the unit has none, or when what
// is in that slot now is not it.
static int32
BlipIndexOf(const GroundUnit &unit)
{
	if (!HasVehicle(unit) || unit.blip == -1 || (uint16)unit.blip >= NUMRADARBLIPS)
		return -1;
	const int32 index = CRadar::GetActualBlipArrayIndex(unit.blip);
	if (index == -1)
		return -1;
	const sRadarTrace &trace = CRadar::ms_RadarTrace[index];
	return trace.m_bInUse && trace.m_eBlipType == BLIP_CAR && trace.m_nEntityHandle == unit.vehicleRef ? index : -1;
}

// The vehicle becomes an ordinary car of the world and loses its marker. A driven unit's
// driver becomes an ordinary character: in his seat he drives off, and the engine takes both
// away when they are far enough.
static void
LetGo(GroundUnit &unit, bool hurry = false)
{
	if (BlipIndexOf(unit) != -1)
		CRadar::ClearBlip(unit.blip);
	unit.blip = -1;
	CVehicle *vehicle = VehicleOf(unit);
	if (unit.order.driven && HasVehicle(unit)) {
		CPed *driver = DriverOf(unit);
		if (driver == nil && unit.driverRef != -1)
			CGroundDrive::DriverGone();
		CGroundDrive::Release(vehicle, driver, hurry);
		unit.driverRef = -1;
	}
	if (vehicle != nil && vehicle->VehicleCreatedBy == MISSION_VEHICLE) {
		CCarCtrl::UpdateCarCount(vehicle, true);
		vehicle->VehicleCreatedBy = RANDOM_VEHICLE;
		CCarCtrl::UpdateCarCount(vehicle, false);
	}
}

// The unit is over: the slot is free before its owner hears of it, so that the owner may order again.
static void
End(GroundUnit &unit, eGroundUnitEvent event, Dispatch::eRefusal why)
{
	const GroundUnitOrder order = unit.order;
	const uint32 handle = HandleOf(unit);
	debug("Dispatch %s: unit %u over, event %d, reason %d\n", order.owner, handle, (int)event, (int)why);
	Free(unit);
	if (order.onEvent != nil)
		order.onEvent(handle, event, why);
}

static void
Stop(GroundUnit &unit, eGroundUnitEvent waitingEvent)
{
	if (unit.state == UNIT_ORDERED) {
		End(unit, GROUNDUNIT_CANCELLED, Dispatch::REFUSE_NONE);
	} else if (unit.state == UNIT_ENROUTE || unit.state == UNIT_CRUISING) {
		LetGo(unit);
		End(unit, GROUNDUNIT_CANCELLED, Dispatch::REFUSE_NONE);
	} else if (unit.state == UNIT_WAITING) {
		LetGo(unit);
		End(unit, waitingEvent, Dispatch::REFUSE_NONE);
	}
}

static void
LogSearch(const char *owner, Dispatch::eRefusal why, const DeliveryPoint &point, const Dispatch::Report &r)
{
	if (why == Dispatch::REFUSE_NONE)
		debug("Dispatch %s: place at %.0f m, %s; of %d spots %d usable, %d of them unseen\n",
			owner, point.dist, point.visible ? "in view" : "out of view", r.total, r.usable, r.unseen);
	else
		debug("Dispatch %s: refused, reason %d; %d spots: %d too far, %d other level, %d too close, %d blocked; %d nodes here are off the road network\n",
			owner, (int)why, r.total, r.tooFar, r.otherLevel, r.tooClose, r.blocked, r.offNetwork);
}

static void
LogEntry(const char *owner, bool found, const DriveEntry &entry, const Drive::EntryReport &r)
{
	if (found)
		debug("Drive %s: entry %.0f m from the place, %.0f m by road, %s; of %d nodes %d usable, %d of them unseen; %d tried\n",
			owner, entry.point.dist, entry.route, entry.point.visible ? "in view" : "out of view", r.total, r.usable, r.unseen, r.tried);
	else
		debug("Drive %s: no entry; %d nodes: %d out of the ring, %d near the player, %d far from him, %d where the map is not loaded, %d usable; %d tried: %d without a way, %d without room\n",
			owner, r.total, r.outOfRing, r.nearPlayer, r.farFromPlayer, r.notLoaded, r.usable, r.tried, r.noRoute, r.blocked);
}

static bool
IsCarModel(int32 model)
{
	CBaseModelInfo *info = CModelInfo::GetModelInfo(model);
	return info != nil && info->GetModelType() == MITYPE_VEHICLE &&
		((CVehicleModelInfo *)info)->m_vehicleType == VEHICLE_TYPE_CAR;
}

static bool
IsPedModel(int32 model)
{
	CBaseModelInfo *info = CModelInfo::GetModelInfo(model);
	return info != nil && info->GetModelType() == MITYPE_PED;
}

// What the unit's place is near: the order's point, or the player.
static CVector
CentreOf(const GroundUnitOrder &order)
{
	return order.driven && order.toPoint ? order.point : FindPlayerCoors();
}

static Dispatch::eRefusal
FindPlace(const GroundUnitOrder &order, DeliveryPoint &point, Dispatch::Report *report)
{
	Dispatch::Limits limits = Dispatch::DefaultLimits();
	limits.preferUnseen = !order.driven;
	if (!order.driven || !order.toPoint) {
		const Dispatch::eRefusal state = CDeliveryPoint::PlayerState();
		if (state != Dispatch::REFUSE_NONE)
			return state;
		return CDeliveryPoint::FindAround(FindPlayerCoors(), limits, point, report);
	}
	// Sent to a point, where the player is does not matter; whether the game is his does.
	if (CDeliveryPoint::PlayerState() == Dispatch::REFUSE_BUSY)
		return Dispatch::REFUSE_BUSY;
	return CDeliveryPoint::FindAround(order.point, limits, point, report);
}

static Drive::EntryLimits
EntryLimitsOf(const GroundUnitOrder &order)
{
	Drive::EntryLimits limits = order.profile.remote ? Drive::RemoteEntryLimits() : Drive::DefaultEntryLimits();
	limits.maxFromPlayer = order.profile.range;
	return limits;
}

// A driven unit with its vehicle is sent to a place near point: the place and what it is
// near are the unit's, and the autopilot has the drive. Otherwise the reason, and the unit
// goes on as it was. The watchdog is the caller's to start.
static Dispatch::eRefusal
SendTo(GroundUnit &unit, CVehicle *vehicle, const CVector &point, const Dispatch::Limits &limits)
{
	DeliveryPoint place;
	Dispatch::Report report = {};
	const Dispatch::eRefusal why = CDeliveryPoint::FindAround(point, limits, place, &report);
	LogSearch(unit.order.owner, why, place, report);
	if (why != Dispatch::REFUSE_NONE)
		return why;
	float route = 0.0f;
	int32 second = -1, arriveFrom = -1;
	const int32 start = CGroundDrive::NodeNear(vehicle);
	if (start != place.node && !CGroundDrive::Route(start, place, route, second, arriveFrom))
		return Dispatch::REFUSE_NO_ROAD;
	CGroundDrive::FaceArrival(place, arriveFrom, point);
	unit.placed = place;
	unit.centre = point;
	CGroundDrive::DriveTo(vehicle, place.pos, unit.order.profile);
	debug("Drive %s: unit %u sent on, %.0f m by road\n", unit.order.owner, HandleOf(unit), route);
	return Dispatch::REFUSE_NONE;
}

// The place for a unit whose vehicle is due: looked for again, and failing that the place of
// the order, if that is still good and what it was found near has not gone far from it.
static Dispatch::eRefusal
PlaceWhenDue(GroundUnit &unit, DeliveryPoint &point)
{
	Dispatch::Report report = {};
	const Dispatch::eRefusal why = FindPlace(unit.order, point, &report);
	LogSearch(unit.order.owner, why, point, report);
	if (why == Dispatch::REFUSE_NONE)
		return why;
	const CVector centre = CentreOf(unit.order);
	const float away = (unit.placed.pos - centre).Magnitude2D();
	if (!Dispatch::CanReusePlace(why, away, unit.placed.pos.z - (centre.z - 1.0f)) ||
	    !CDeliveryPoint::IsUsable(unit.placed))
		return why;
	point = unit.placed;
	debug("Dispatch %s: taking the place of the order\n", unit.order.owner);
	return Dispatch::REFUSE_NONE;
}

// A placed unit's time has come and its model is in.
static void
Deliver(GroundUnit &unit)
{
	if (unit.order.mayDeliver != nil && !unit.order.mayDeliver()) {
		End(unit, GROUNDUNIT_FAILED, Dispatch::REFUSE_BUSY);
		return;
	}
	DeliveryPoint point;
	const Dispatch::eRefusal why = PlaceWhenDue(unit, point);
	if (why != Dispatch::REFUSE_NONE) {
		End(unit, GROUNDUNIT_FAILED, why);
		return;
	}
	if (CPools::GetVehiclePool()->GetNoOfFreeSpaces() < kVehiclePoolHeadroom) {
		End(unit, GROUNDUNIT_FAILED, Dispatch::REFUSE_NOT_READY);
		return;
	}
	// Releasing the previous delivery may synchronously replace this order.
	const uint32 handle = HandleOf(unit);
	for (GroundUnit &other : s_units)
		if (&other != &unit && other.state == UNIT_WAITING && !other.order.driven &&
		    strcmp(other.order.owner, unit.order.owner) == 0)
			Stop(other, GROUNDUNIT_EXPIRED);
	if (Resolve(handle) != &unit || unit.state != UNIT_ORDERED)
		return;   // the owner heard of that and cancelled this one

	CAutomobile *car = new CAutomobile(unit.order.model, MISSION_VEHICLE);
	car->SetStatus(STATUS_ABANDONED);
	car->bIsLocked = false;
	car->m_nDoorLock = CARLOCK_UNLOCKED;
	car->bEngineOn = false;
	car->bHasBeenOwnedByPlayer = true;   // it is brought to him: getting in is no theft
	car->AutoPilot.m_nCarMission = MISSION_NONE;
	car->AutoPilot.m_nTempAction = TEMPACT_NONE;
	CVector pos = point.pos;
	pos.z += car->GetDistanceFromCentreOfMassToBaseOfModel();
	car->SetPosition(pos);
	car->SetOrientation(0.0f, 0.0f, point.heading);
	car->m_vecMoveSpeed = CVector(0.0f, 0.0f, 0.0f);
	car->m_vecTurnSpeed = CVector(0.0f, 0.0f, 0.0f);
	car->GetMatrix().UpdateRW();
	car->UpdateRwFrame();
	CWorld::Add(car);

	unit.state = UNIT_WAITING;
	unit.ageMs = 0.0f;
	unit.vehicleRef = CPools::GetVehicleRef(car);
	// The arrow over mission cars, and nothing on the radar. With every blip taken there is no arrow.
	unit.blip = CRadar::SetEntityBlip(BLIP_CAR, unit.vehicleRef, 0, BLIP_DISPLAY_MARKER_ONLY);
	if (unit.order.onEvent != nil)
		unit.order.onEvent(HandleOf(unit), GROUNDUNIT_DELIVERED, Dispatch::REFUSE_NONE);
}

// A driven unit's time has come and its models are in: the vehicle enters the world and sets out.
static void
SendOut(GroundUnit &unit)
{
	if (unit.order.mayDeliver != nil && !unit.order.mayDeliver()) {
		End(unit, GROUNDUNIT_FAILED, Dispatch::REFUSE_BUSY);
		return;
	}
	DeliveryPoint place;
	const Dispatch::eRefusal why = PlaceWhenDue(unit, place);
	if (why != Dispatch::REFUSE_NONE) {
		End(unit, GROUNDUNIT_FAILED, why);
		return;
	}
	DriveEntry entry;
	Drive::EntryReport report;
	const bool found = CGroundDrive::FindEntry(place, EntryLimitsOf(unit.order), entry, &report);
	LogEntry(unit.order.owner, found, entry, report);
	if (!found) {
		End(unit, GROUNDUNIT_FAILED, report.blocked > 0 ? Dispatch::REFUSE_BLOCKED : Dispatch::REFUSE_NO_ROAD);
		return;
	}
	if (CPools::GetVehiclePool()->GetNoOfFreeSpaces() < kVehiclePoolHeadroom ||
	    CPools::GetPedPool()->GetNoOfFreeSpaces() < kPedPoolHeadroom) {
		End(unit, GROUNDUNIT_FAILED, Dispatch::REFUSE_NOT_READY);
		return;
	}
	// The vehicle stands on the side of the road it comes along, facing the way it drives.
	const CVector centre = CentreOf(unit.order);
	CGroundDrive::FaceArrival(place, entry.arriveFrom, centre);

	CPed *driver = nil;
	CVehicle *vehicle = CGroundDrive::Enter(unit.order.model, unit.order.driverModel, entry, unit.order.profile, &driver);
	unit.state = UNIT_ENROUTE;
	unit.ageMs = 0.0f;
	unit.logMs = 0.0f;
	unit.placed = place;
	unit.centre = centre;
	unit.vehicleRef = CPools::GetVehicleRef(vehicle);
	unit.driverRef = CPools::GetPedRef(driver);
	// The arrow over mission cars, and a dot on the radar when the order names its colour.
	// With every blip taken there is neither.
	unit.blip = CRadar::SetEntityBlip(BLIP_CAR, unit.vehicleRef, 0,
		unit.order.radarColour != 0 ? BLIP_DISPLAY_BOTH : BLIP_DISPLAY_MARKER_ONLY);
	if (unit.order.radarColour != 0 && unit.blip != -1) {
		CRadar::ChangeBlipColour(unit.blip, (int32)unit.order.radarColour);
		CRadar::ChangeBlipScale(unit.blip, 3);   // the size of a mission's blips
	}
	Drive::StartWatch(unit.watch, vehicle->GetPosition().x, vehicle->GetPosition().y);
	CGroundDrive::DriveTo(vehicle, place.pos, unit.order.profile);
	debug("Drive %s: unit %u sets out, %.0f m by road, %s\n", unit.order.owner, HandleOf(unit), entry.route,
		unit.order.profile.lawful ? "lawful" : "in a hurry");
}

// A driven unit with its vehicle: is it over? If so it is ended, and its owner has heard.
static bool
EndIfOver(GroundUnit &unit, CVehicle *vehicle)
{
	Drive::Health health = { vehicle == nil, false, false, false };
	if (vehicle != nil) {
		const float range = unit.order.profile.range;
		const float away2 = (vehicle->GetPosition() - FindPlayerCoors()).MagnitudeSqr2D();
		health.wrecked = vehicle->GetStatus() == STATUS_WRECKED;
		health.driverLost = !CGroundDrive::HasDriver(vehicle, DriverOf(unit));
		health.outOfRange = range > 0.0f && away2 > SQR(range);
		// Without ground it would fall, and fall again wherever the engine puts it back. The
		// experiment is the exception: its vehicle stands until the map is there (Tend).
		if (!unit.order.profile.remote && away2 > SQR(kMapSureDist) &&
		    !CColStore::HasCollisionLoaded(CVector2D(vehicle->GetPosition())))
			health.outOfRange = true;
	}
	switch (Drive::WhyOver(health)) {
	case Drive::END_DESTROYED:
		LetGo(unit);
		End(unit, GROUNDUNIT_DESTROYED, Dispatch::REFUSE_NONE);
		return true;
	case Drive::END_CREW_LOST:
		LetGo(unit);
		// The player has thrown the driver out: his car now, kept like any he has driven.
		if (FindPlayerVehicle() == vehicle)
			CCarCtrl::RegisterVehicleOfInterest(vehicle);
		End(unit, GROUNDUNIT_CREW_LOST, Dispatch::REFUSE_NONE);
		return true;
	case Drive::END_OUT_OF_RANGE:
		LetGo(unit);
		End(unit, GROUNDUNIT_CANCELLED, Dispatch::REFUSE_NONE);
		return true;
	default:
		return false;
	}
}

// What the experiment is for: once a second, what the engine makes of a vehicle that far away.
static void
LogRemote(GroundUnit &unit, CVehicle *vehicle, float dist, float step)
{
	unit.logMs += step;
	if (unit.logMs < 1000.0f)
		return;
	unit.logMs = 0.0f;
	const CVector pos = vehicle->GetPosition();
	debug("Drive %s: unit %u remote, %.0f s: %.0f m to go, %.0f m from the player, status %d, mission %d, %.1f m/s, z %.1f, map %s%s\n",
		unit.order.owner, HandleOf(unit), unit.ageMs / 1000.0f, dist, (pos - FindPlayerCoors()).Magnitude2D(),
		(int)vehicle->GetStatus(), (int)vehicle->AutoPilot.m_nCarMission, vehicle->GetMoveSpeed().Magnitude() * 50.0f, pos.z,
		CColStore::HasCollisionLoaded(CVector2D(pos)) ? "loaded" : "not loaded",
		vehicle->bIsStaticWaitingForCollision ? ", standing until it is" : "");
}

static void
UpdateEnRoute(GroundUnit &unit, float step)
{
	unit.ageMs += step;
	CVehicle *vehicle = VehicleOf(unit);
	if (EndIfOver(unit, vehicle))
		return;
	const Drive::Profile &profile = unit.order.profile;
	const CVector place = unit.placed.pos;
	CGroundDrive::Tend(vehicle, place, profile);
	const CVector pos = vehicle->GetPosition();
	const float dist = (place - pos).Magnitude2D();
	if (profile.remote)
		LogRemote(unit, vehicle, dist, step);

	if (!CDeliveryPoint::IsOpenRoad(unit.placed.node)) {
		LetGo(unit);
		End(unit, GROUNDUNIT_BLOCKED, Dispatch::REFUSE_NO_ROAD);
		return;
	}
	// The autopilot can finish on a bridge above its target, or while still rolling.
	if (CGroundDrive::HasStopped(vehicle) || vehicle->AutoPilot.m_nCarMission == MISSION_STOP_FOREVER) {
		const float bottom = pos.z - vehicle->GetDistanceFromCentreOfMassToBaseOfModel();
		const bool here = Drive::IsAtPlace(dist) && Dispatch::CanMeet(dist, bottom - place.z);
		if (here)
			CGroundDrive::Halt(vehicle);
		if (here && !vehicle->bIsStaticWaitingForCollision && Drive::IsStationary(vehicle->GetMoveSpeed().Magnitude() * 50.0f)) {
			const float turned = CGeneral::LimitRadianAngle(vehicle->GetForward().Heading() - unit.placed.heading);
			debug("Drive %s: unit %u stands %.1f m from its place, %.0f degrees off the road's heading, after %.1f s\n",
				unit.order.owner, HandleOf(unit), dist, RADTODEG(Abs(turned)), unit.ageMs / 1000.0f);
			unit.state = UNIT_WAITING;
			unit.ageMs = 0.0f;
			if (unit.order.onEvent != nil)
				unit.order.onEvent(HandleOf(unit), GROUNDUNIT_DELIVERED, Dispatch::REFUSE_NONE);
			return;
		}
		// The autopilot ended its drive somewhere else: on again. The watchdog goes on counting.
		if (!here)
			CGroundDrive::DriveTo(vehicle, place, profile);
	}

	Drive::eStep todo = Drive::Step(unit.watch, pos.x, pos.y, step, CGroundDrive::IsHeldUp(vehicle), profile.watch);
	// The experiment's vehicle is never moved: what the engine makes of it is the question.
	if (todo == Drive::STEP_RELOCATE)
		todo = Drive::IfWatched(todo, profile.remote || CGroundDrive::IsWatched(vehicle));
	if (todo == Drive::STEP_REJOIN) {
		debug("Drive %s: unit %u does not get on, %.0f m to go: the order again\n", unit.order.owner, HandleOf(unit), dist);
		CGroundDrive::DriveTo(vehicle, place, profile);
	} else if (todo == Drive::STEP_RELOCATE) {
		DriveEntry entry;
		if (CGroundDrive::FindEntry(unit.placed, EntryLimitsOf(unit.order), entry) && !entry.point.visible) {
			CGroundDrive::Relocate(vehicle, entry);
			CGroundDrive::FaceArrival(unit.placed, entry.arriveFrom, unit.centre);
			Drive::Relocated(unit.watch, vehicle->GetPosition().x, vehicle->GetPosition().y);
			debug("Drive %s: unit %u does not get on, %.0f m to go: put at a new entry, %.0f m by road\n",
				unit.order.owner, HandleOf(unit), dist, entry.route);
		} else {
			debug("Drive %s: unit %u does not get on, %.0f m to go: no entry out of sight, the order again\n",
				unit.order.owner, HandleOf(unit), dist);
		}
		CGroundDrive::DriveTo(vehicle, unit.placed.pos, profile);
	} else if (todo == Drive::STEP_GIVE_UP) {
		debug("Drive %s: unit %u gives up %.0f m from its place after %.1f s\n", unit.order.owner, HandleOf(unit), dist,
			unit.ageMs / 1000.0f);
		LetGo(unit);
		End(unit, GROUNDUNIT_BLOCKED, Dispatch::REFUSE_BLOCKED);
	}
}

// The unit cruises from where it is.
static void
CruiseOn(GroundUnit &unit, CVehicle *vehicle)
{
	const CVector pos = vehicle->GetPosition();
	unit.returning = false;
	unit.goingRound = false;
	Drive::StartWatch(unit.watch, pos.x, pos.y);
	Drive::StartWatch(unit.roam, pos.x, pos.y);
	CGroundDrive::Cruise(vehicle, unit.order.profile);
}

static void
GiveUpCruise(GroundUnit &unit, float dist)
{
	debug("Drive %s: unit %u gives up %.0f m from its centre after %.1f s of cruising\n", unit.order.owner, HandleOf(unit), dist,
		unit.ageMs / 1000.0f);
	LetGo(unit);
	End(unit, GROUNDUNIT_BLOCKED, Dispatch::REFUSE_BLOCKED);
}

// A unit that cruises and does not get on is put at an entry out of sight, as one on its way
// to a place is, and drives to its centre from there. False, and nothing done, when there is
// no place near the centre or no entry the camera does not see.
static bool
MoveCruiser(GroundUnit &unit, CVehicle *vehicle, const CVector &centre)
{
	DeliveryPoint place;
	if (CDeliveryPoint::FindAround(centre, Dispatch::ReturnLimits(Drive::LeashReach(unit.leash)), place) != Dispatch::REFUSE_NONE)
		return false;
	DriveEntry entry;
	if (!CGroundDrive::FindEntry(place, EntryLimitsOf(unit.order), entry) || entry.point.visible)
		return false;
	CGroundDrive::Relocate(vehicle, entry);
	CGroundDrive::FaceArrival(place, entry.arriveFrom, centre);
	unit.placed = place;
	unit.centre = centre;
	unit.returning = true;
	unit.goingRound = false;
	unit.leashWaitMs = Drive::kLeashRetryMs;
	Drive::StartWatch(unit.watch, vehicle->GetPosition().x, vehicle->GetPosition().y);
	CGroundDrive::DriveTo(vehicle, place.pos, unit.order.profile);
	return true;
}

static void
UpdateCruise(GroundUnit &unit, float step)
{
	unit.ageMs += step;
	CVehicle *vehicle = VehicleOf(unit);
	if (EndIfOver(unit, vehicle))
		return;
	const Drive::Profile &profile = unit.order.profile;
	CGroundDrive::Tend(vehicle, unit.placed.pos, profile);
	const CVector pos = vehicle->GetPosition();
	const CVector centre = unit.leashPlayer ? FindPlayerCoors() : unit.leashCentre;
	const float dist = (pos - centre).Magnitude2D();
	if (unit.leashWaitMs > 0.0f)
		unit.leashWaitMs -= step;

	const bool arrived = unit.returning && CGroundDrive::HasStopped(vehicle);
	const float moved = unit.returning ? (centre - unit.centre).Magnitude2D() : 0.0f;
	Drive::eLeash leash = Drive::LeashStep(unit.returning, dist, unit.leash, arrived, moved, unit.leashWaitMs);
	if (leash == Drive::LEASH_SEND_BACK) {
		unit.leashWaitMs = Drive::kLeashRetryMs;
		if (SendTo(unit, vehicle, centre, Dispatch::ReturnLimits(Drive::LeashReach(unit.leash))) == Dispatch::REFUSE_NONE) {
			debug("Drive %s: unit %u is %.0f m from its centre: sent back\n", unit.order.owner, HandleOf(unit), dist);
			// Sent anew because its centre has gone on, it is watched on as it was.
			if (!unit.returning)
				Drive::StartWatch(unit.watch, pos.x, pos.y);
			unit.returning = true;
			return;
		}
		leash = Drive::LeashRefused(unit.returning, arrived);
	}
	if (leash == Drive::LEASH_CRUISE_ON) {
		debug("Drive %s: unit %u is %.0f m from its centre: cruises on\n", unit.order.owner, HandleOf(unit), dist);
		CruiseOn(unit, vehicle);
		return;
	}

	const bool held = CGroundDrive::IsHeldUp(vehicle);
	if (unit.returning) {
		// The way back is watched as the way to a place is.
		const Drive::eStep todo = Drive::Step(unit.watch, pos.x, pos.y, step, held, profile.watch);
		if (todo == Drive::STEP_NONE)
			return;
		if (Drive::ReturnWillDo(dist, unit.leash)) {
			debug("Drive %s: unit %u does not get back, %.0f m from its centre: cruises on\n", unit.order.owner, HandleOf(unit), dist);
			CruiseOn(unit, vehicle);
		} else if (todo == Drive::STEP_GIVE_UP) {
			GiveUpCruise(unit, dist);
		} else {
			debug("Drive %s: unit %u does not get back, %.0f m from its centre: the order again\n", unit.order.owner, HandleOf(unit), dist);
			CGroundDrive::DriveTo(vehicle, unit.placed.pos, profile);
		}
		return;
	}

	// Going round the traffic, by the engine's doing or by a strike below, it has its
	// profile's style back when that has taken it far enough.
	if (!CGroundDrive::GoesRound(vehicle, profile)) {
		unit.goingRound = false;
	} else if (!unit.goingRound) {
		unit.goingRound = true;
		unit.roundFrom = CVector2D(pos);
	} else if (Drive::RoundIsOver((CVector2D(pos) - unit.roundFrom).Magnitude()) && CGroundDrive::EndRound(vehicle, profile)) {
		unit.goingRound = false;
		debug("Drive %s: unit %u has got round, %.0f m from its centre\n", unit.order.owner, HandleOf(unit), dist);
	}

	const Drive::eStep spot = Drive::Step(unit.watch, pos.x, pos.y, step, held, Drive::CruiseWatch(profile.watch));
	Drive::eCruiseStep todo = Drive::CruiseStep(spot, unit.watch.strikes,
		Drive::Step(unit.roam, pos.x, pos.y, step, held, Drive::RoamWatch(profile.watch)));
	if (todo == Drive::CRUISE_MOVE) {
		if (!CGroundDrive::IsWatched(vehicle) && MoveCruiser(unit, vehicle, centre)) {
			debug("Drive %s: unit %u does not get on, %.0f m from its centre: put at a new entry\n", unit.order.owner, HandleOf(unit), dist);
			return;
		}
		todo = Drive::CruiseIfWatched(todo, true);
	}
	if (todo == Drive::CRUISE_GIVE_UP) {
		GiveUpCruise(unit, dist);
	} else if (todo != Drive::CRUISE_NONE) {
		debug("Drive %s: unit %u does not get on, %.0f m from its centre: %s\n", unit.order.owner, HandleOf(unit), dist,
			todo == Drive::CRUISE_BACK_UP ? "backs up and goes round the traffic" : "round the traffic");
		CGroundDrive::Cruise(vehicle, profile);
		CGroundDrive::GoRound(vehicle);
		if (todo == Drive::CRUISE_BACK_UP)
			CGroundDrive::BackUp(vehicle, (uint32)Drive::kBackUpMs);
	}
}

void
CGroundUnitMgr::Reset(void)
{
	for (GroundUnit &unit : s_units)
		Free(unit);
}

void
CGroundUnitMgr::EndSession(void)
{
	Reset();
}

void
CGroundUnitMgr::OnPlayerDown(ePlayerDownReason)
{
	for (GroundUnit &unit : s_units)
		Stop(unit, GROUNDUNIT_EXPIRED);
}

uint32
CGroundUnitMgr::Order(const GroundUnitOrder &order, Dispatch::eRefusal *why)
{
	GroundUnit *slot = nil;
	for (GroundUnit &unit : s_units)
		if (unit.state == UNIT_FREE && slot == nil)
			slot = &unit;

	DeliveryPoint point;
	Dispatch::Report report = {};
	Dispatch::eRefusal refusal = Dispatch::REFUSE_NOT_READY;
	const bool models = IsCarModel(order.model) && (!order.driven || IsPedModel(order.driverModel));
	if (slot != nil && models) {
		refusal = FindPlace(order, point, &report);
		LogSearch(order.owner, refusal, point, report);
		if (refusal == Dispatch::REFUSE_NONE && order.driven) {
			// A place no vehicle can drive to is no place for this order.
			DriveEntry entry;
			Drive::EntryReport entries;
			const bool found = CGroundDrive::FindEntry(point, EntryLimitsOf(order), entry, &entries);
			LogEntry(order.owner, found, entry, entries);
			if (!found)
				refusal = entries.blocked > 0 ? Dispatch::REFUSE_BLOCKED : Dispatch::REFUSE_NO_ROAD;
		}
	} else {
		debug("Dispatch %s: refused, %s\n", order.owner, slot == nil ? "every unit is in use" :
			IsCarModel(order.model) ? "the driver's model is not a ped" : "the model is not a car");
	}
	if (why != nil)
		*why = refusal;
	if (refusal != Dispatch::REFUSE_NONE)
		return 0;

	slot->state = UNIT_ORDERED;
	slot->order = order;
	slot->ageMs = 0.0f;
	slot->placed = point;
	CStreaming::RequestModel(order.model, 0);
	if (order.driven)
		CStreaming::RequestModel(order.driverModel, 0);
	return HandleOf(*slot);
}

void
CGroundUnitMgr::Cancel(uint32 handle)
{
	GroundUnit *unit = Resolve(handle);
	if (unit == nil)
		return;
	if (HasVehicle(*unit))
		LetGo(*unit);
	Free(*unit);
}

bool
CGroundUnitMgr::IsOrdered(uint32 handle)
{
	const GroundUnit *unit = Resolve(handle);
	return unit != nil && unit->state == UNIT_ORDERED;
}

bool
CGroundUnitMgr::IsOnTheWay(uint32 handle)
{
	const GroundUnit *unit = Resolve(handle);
	return unit != nil && unit->state == UNIT_ENROUTE;
}

bool
CGroundUnitMgr::IsWaiting(uint32 handle)
{
	const GroundUnit *unit = Resolve(handle);
	return unit != nil && unit->state == UNIT_WAITING;
}

CVehicle *
CGroundUnitMgr::GetVehicle(uint32 handle)
{
	const GroundUnit *unit = Resolve(handle);
	return unit != nil ? VehicleOf(*unit) : nil;
}

CPed *
CGroundUnitMgr::GetDriver(uint32 handle)
{
	const GroundUnit *unit = Resolve(handle);
	return unit != nil && unit->order.driven ? DriverOf(*unit) : nil;
}

Dispatch::eRefusal
CGroundUnitMgr::DriveTo(uint32 handle, const CVector &point)
{
	GroundUnit *unit = Resolve(handle);
	CVehicle *vehicle = unit != nil && unit->order.driven ? VehicleOf(*unit) : nil;
	// A wreck or a vehicle without its driver is over; the next Update says so.
	if (vehicle == nil || vehicle->GetStatus() == STATUS_WRECKED || !CGroundDrive::HasDriver(vehicle, DriverOf(*unit)))
		return Dispatch::REFUSE_NOT_READY;
	Dispatch::Limits limits = Dispatch::DefaultLimits();
	limits.preferUnseen = false;
	const Dispatch::eRefusal why = SendTo(*unit, vehicle, point, limits);
	if (why != Dispatch::REFUSE_NONE)
		return why;
	unit->state = UNIT_ENROUTE;
	unit->ageMs = 0.0f;
	Drive::StartWatch(unit->watch, vehicle->GetPosition().x, vehicle->GetPosition().y);
	return Dispatch::REFUSE_NONE;
}

bool
CGroundUnitMgr::Hold(uint32 handle, uint32 waitMs)
{
	GroundUnit *unit = Resolve(handle);
	CVehicle *vehicle = unit != nil && unit->order.driven ? VehicleOf(*unit) : nil;
	if (vehicle == nil)
		return false;
	CGroundDrive::Halt(vehicle);
	unit->state = UNIT_WAITING;
	unit->ageMs = 0.0f;
	unit->order.waitMs = waitMs;
	return true;
}

bool
CGroundUnitMgr::Leave(uint32 handle, bool hurry)
{
	GroundUnit *unit = Resolve(handle);
	if (unit == nil || !unit->order.driven || !HasVehicle(*unit))
		return false;
	LetGo(*unit, hurry);
	End(*unit, GROUNDUNIT_LEFT, Dispatch::REFUSE_NONE);
	return true;
}

Dispatch::eRefusal
CGroundUnitMgr::Cruise(uint32 handle, float radius, const CVector *centre)
{
	GroundUnit *unit = Resolve(handle);
	CVehicle *vehicle = unit != nil && unit->order.driven ? VehicleOf(*unit) : nil;
	// A wreck or a vehicle without its driver is over; the next Update says so.
	if (vehicle == nil || vehicle->GetStatus() == STATUS_WRECKED || !CGroundDrive::HasDriver(vehicle, DriverOf(*unit)))
		return Dispatch::REFUSE_NOT_READY;
	const float leash = Drive::LeashRadius(radius, unit->order.profile.range, centre == nil);
	if (centre != nil) {
		// A point that has no road near enough would never get its unit back.
		DeliveryPoint place;
		Dispatch::Report report = {};
		const Dispatch::eRefusal why = CDeliveryPoint::FindAround(*centre, Dispatch::ReturnLimits(Drive::LeashReach(leash)), place, &report);
		if (why != Dispatch::REFUSE_NONE) {
			LogSearch(unit->order.owner, why, place, report);
			return why;
		}
	}
	unit->leash = leash;
	unit->leashPlayer = centre == nil;
	unit->leashCentre = centre != nil ? *centre : CVector(0.0f, 0.0f, 0.0f);
	unit->leashWaitMs = 0.0f;   // far from its centre, it is sent there at once
	// Cruising already, it goes on as it does, on its new leash.
	if (unit->state != UNIT_CRUISING) {
		unit->state = UNIT_CRUISING;
		unit->ageMs = 0.0f;
		CruiseOn(*unit, vehicle);
	}
	debug("Drive %s: unit %u cruises within %.0f m of %s\n", unit->order.owner, handle, unit->leash,
		unit->leashPlayer ? "the player" : "a point");
	return Dispatch::REFUSE_NONE;
}

bool
CGroundUnitMgr::IsCruising(uint32 handle)
{
	const GroundUnit *unit = Resolve(handle);
	return unit != nil && unit->state == UNIT_CRUISING;
}

bool
CGroundUnitMgr::IsManagedVehicle(const CVehicle *vehicle)
{
	if (vehicle == nil)
		return false;
	for (const GroundUnit &unit : s_units)
		if (VehicleOf(unit) == vehicle)
			return true;
	return false;
}

bool
CGroundUnitMgr::OwnsRadarBlip(int32 arrayIndex)
{
	if (arrayIndex < 0)
		return false;
	for (const GroundUnit &unit : s_units)
		if (BlipIndexOf(unit) == arrayIndex)
			return true;
	return false;
}

void
CGroundUnitMgr::Update(void)
{
	if (CReplay::IsPlayingBack() || CDeliveryPoint::ServicesPaused())
		return;
	const float step = CTimer::GetTimeStep() * 20.0f;   // a time step of 50 is a second
	for (GroundUnit &unit : s_units) {
		if (unit.state == UNIT_ORDERED) {
			unit.ageMs += step;
			const bool car = CStreaming::HasModelLoaded(unit.order.model);
			const bool driver = !unit.order.driven || CStreaming::HasModelLoaded(unit.order.driverModel);
			if (!car)
				CStreaming::RequestModel(unit.order.model, 0);
			if (!driver)
				CStreaming::RequestModel(unit.order.driverModel, 0);
			if (unit.ageMs < (float)unit.order.delayMs)
				continue;
			if (!car || !driver) {
				if (unit.ageMs > (float)unit.order.delayMs + kModelWaitMs)
					End(unit, GROUNDUNIT_FAILED, Dispatch::REFUSE_NOT_READY);
				continue;
			}
			if (CDeliveryPoint::PlayerState() == Dispatch::REFUSE_BUSY)
				continue;
			if (unit.order.driven)
				SendOut(unit);
			else
				Deliver(unit);
		} else if (unit.state == UNIT_ENROUTE) {
			UpdateEnRoute(unit, step);
		} else if (unit.state == UNIT_CRUISING) {
			UpdateCruise(unit, step);
		} else if (unit.state == UNIT_WAITING && unit.order.driven) {
			unit.ageMs += step;
			if (EndIfOver(unit, VehicleOf(unit)))
				continue;
			if (unit.ageMs >= (float)unit.order.waitMs) {
				LetGo(unit);
				End(unit, GROUNDUNIT_LEFT, Dispatch::REFUSE_NONE);
			}
		} else if (unit.state == UNIT_WAITING) {
			unit.ageMs += step;
			CVehicle *vehicle = VehicleOf(unit);
			if (vehicle == nil) {
				// Gone with its blip: CVehicle's destructor clears that.
				End(unit, GROUNDUNIT_DESTROYED, Dispatch::REFUSE_NONE);
			} else if (vehicle->GetStatus() == STATUS_WRECKED) {
				LetGo(unit);
				End(unit, GROUNDUNIT_DESTROYED, Dispatch::REFUSE_NONE);
			} else if (vehicle->pDriver != nil || FindPlayerVehicle() == vehicle) {
				LetGo(unit);
				// What the engine does for a car the player gets into, and left out for this one
				// because it was still a mission vehicle then: keep it when he walks away from it.
				if (FindPlayerVehicle() == vehicle)
					CCarCtrl::RegisterVehicleOfInterest(vehicle);
				End(unit, GROUNDUNIT_TAKEN, Dispatch::REFUSE_NONE);
			} else if (unit.ageMs >= (float)unit.order.waitMs) {
				LetGo(unit);
				End(unit, GROUNDUNIT_EXPIRED, Dispatch::REFUSE_NONE);
			}
		}
	}
}

#ifdef DEBUGMENU
static void
DebugEvent(uint32, eGroundUnitEvent event, Dispatch::eRefusal why)
{
	if (event == GROUNDUNIT_FAILED)
		CHud::SetHelpMessage(CDeliveryPoint::RefusalText(why), true);
}

static void
DebugOrder(void)
{
	static const GroundUnitOrder order = { "debug", MI_ADMIRAL, 0, 180000, nil, DebugEvent };
	Dispatch::eRefusal why = Dispatch::REFUSE_NONE;
	if (CGroundUnitMgr::Order(order, &why) == 0)
		CHud::SetHelpMessage(CDeliveryPoint::RefusalText(why), true);
}

// What the search finds where the player stands, on the screen and in the log. Makes nothing.
static void
DebugExplain(void)
{
	static wchar shown[160];
	char line[160];
	DeliveryPoint point;
	Dispatch::Report r = {};
	const Dispatch::eRefusal why = CDeliveryPoint::Find(point, &r);
	LogSearch("explain", why, point, r);
	int32 groups = 0, networkNodes = 0, landNodes = 0;
	CDeliveryPoint::MainNetwork(&groups, &networkNodes, &landNodes);
	debug("Dispatch explain: the road network has %d of the %d road nodes on land; there are %d groups\n",
		networkNodes, landNodes, groups);
	int32 n;
	if (why == Dispatch::REFUSE_NONE)
		n = sprintf(line, "place %.0f m %s. spots %d: usable %d (unseen %d), far %d, level %d, close %d, blocked %d.",
			point.dist, point.visible ? "in view" : "out of view", r.total, r.usable, r.unseen,
			r.tooFar, r.otherLevel, r.tooClose, r.blocked);
	else
		n = sprintf(line, "refused, reason %d. spots %d: far %d, level %d, close %d, blocked %d.",
			(int)why, r.total, r.tooFar, r.otherLevel, r.tooClose, r.blocked);
	sprintf(line + n, " off net %d. net %d/%d of %d", r.offNetwork, networkNodes, landNodes, groups);
	AsciiToUnicode(line, shown);
	CMessages::AddMessageJumpQ(shown, 8000, 0);
}

static void
DebugClear(void)
{
	for (GroundUnit &unit : s_units)
		Stop(unit, GROUNDUNIT_EXPIRED);
}

// ---- driven units ----

static const char kDebugDriver[] = "drive";   // the owner of the debug menu's driven units
static bool s_debugLawful;

static void
DebugSay(const char *line)
{
	static wchar shown[200];
	AsciiToUnicode(line, shown);
	CMessages::AddMessageJumpQ(shown, 6000, 0);
}

static void
DebugDriveEvent(uint32 unit, eGroundUnitEvent event, Dispatch::eRefusal why)
{
	static const char *const names[] = {
		"stands at its place", "failed", "cancelled", "taken", "expired", "destroyed",
		"blocked, gave up", "lost its driver", "left",
	};
	char line[80];
	if (event == GROUNDUNIT_FAILED)
		sprintf(line, "Drive: unit %u failed, reason %d", unit, (int)why);
	else
		sprintf(line, "Drive: unit %u %s", unit, (uint32)event < ARRAY_SIZE(names) ? names[event] : "?");
	DebugSay(line);
}

// A Pony with an ordinary man at the wheel: to the player, to a point 60 m ahead of him, or
// to the player from a kilometre away.
static void
DebugDriveOrder(bool ahead, bool remote)
{
	GroundUnitOrder order = { kDebugDriver, MI_PONY, 0, 60000, nil, DebugDriveEvent };
	order.driven = true;
	order.driverModel = MI_MALE01;
	order.profile = Drive::DefaultProfile(s_debugLawful);
	if (ahead) {
		CVehicle *vehicle = FindPlayerVehicle();
		CVector forward = vehicle != nil ? vehicle->GetForward() : FindPlayerPed()->GetForward();
		forward.z = 0.0f;
		forward.Normalise();
		order.toPoint = true;
		order.point = FindPlayerCoors() + forward * 60.0f;
		bool found = false;
		const float ground = CWorld::FindGroundZFor3DCoord(order.point.x, order.point.y, order.point.z + 20.0f, &found);
		if (found)
			order.point.z = ground + 1.0f;
	}
	if (remote) {
		// The experiment: no rule about range, and time enough for a kilometre.
		order.profile.remote = true;
		order.profile.range = 0.0f;
		order.profile.watch.windowMs = 30000.0f;
		order.profile.watch.totalMs = 300000.0f;
	}
	Dispatch::eRefusal why = Dispatch::REFUSE_NONE;
	const uint32 unit = CGroundUnitMgr::Order(order, &why);
	char line[80];
	if (unit == 0)
		sprintf(line, "Drive: refused, reason %d", (int)why);
	else
		sprintf(line, "Drive: unit %u ordered, %s", unit, s_debugLawful ? "lawful" : "in a hurry");
	DebugSay(line);
}

static void DebugDriveToMe(void) { DebugDriveOrder(false, false); }
static void DebugDriveAhead(void) { DebugDriveOrder(true, false); }
static void DebugDriveFar(void) { DebugDriveOrder(false, true); }

static bool
IsDebugDriven(const GroundUnit &unit)
{
	return HasVehicle(unit) && unit.order.driven && strcmp(unit.order.owner, kDebugDriver) == 0;
}

static void
DebugDriveSend(void)
{
	char line[80];
	int32 sent = 0, refused = 0;
	for (GroundUnit &unit : s_units)
		if (IsDebugDriven(unit)) {
			if (CGroundUnitMgr::DriveTo(HandleOf(unit), FindPlayerCoors()) == Dispatch::REFUSE_NONE)
				sent++;
			else
				refused++;
		}
	sprintf(line, "Drive: %d sent to you, %d refused", sent, refused);
	DebugSay(line);
}

static void
DebugDriveHold(void)
{
	char line[80];
	int32 held = 0;
	for (GroundUnit &unit : s_units)
		if (IsDebugDriven(unit) && CGroundUnitMgr::Hold(HandleOf(unit), 30000))
			held++;
	sprintf(line, "Drive: %d stand for 30 s", held);
	DebugSay(line);
}

// Every debug unit cruises within 100 m of the player, or of the spot he stands on now.
static void
DebugDriveCruise(bool here)
{
	char line[80];
	const CVector spot = FindPlayerCoors();
	int32 told = 0, refused = 0;
	for (GroundUnit &unit : s_units)
		if (IsDebugDriven(unit)) {
			if (CGroundUnitMgr::Cruise(HandleOf(unit), 100.0f, here ? &spot : nil) == Dispatch::REFUSE_NONE)
				told++;
			else
				refused++;
		}
	sprintf(line, "Drive: %d cruise round %s, %d refused", told, here ? "this spot" : "you", refused);
	DebugSay(line);
}

static void DebugDriveCruiseMe(void) { DebugDriveCruise(false); }
static void DebugDriveCruiseHere(void) { DebugDriveCruise(true); }

static void
DebugDriveLeave(void)
{
	for (GroundUnit &unit : s_units)
		if (IsDebugDriven(unit))
			CGroundUnitMgr::Leave(HandleOf(unit));
}

static void
DebugDriveStyle(void)
{
	s_debugLawful = !s_debugLawful;
	DebugSay(s_debugLawful ? "Drive: the next unit is lawful: waits at lights and behind traffic" :
		"Drive: the next unit is in a hurry: round traffic and through lights");
}

// Where a driven unit would stand and where it would enter, on the screen and in the log. Makes nothing.
static void
DebugDriveExplain(void)
{
	char line[200];
	DeliveryPoint place;
	Dispatch::Report r = {};
	Dispatch::Limits placeLimits = Dispatch::DefaultLimits();
	placeLimits.preferUnseen = false;
	const Dispatch::eRefusal state = CDeliveryPoint::PlayerState();
	const Dispatch::eRefusal why = state != Dispatch::REFUSE_NONE ? state :
		CDeliveryPoint::FindAround(FindPlayerCoors(), placeLimits, place, &r);
	LogSearch("explain", why, place, r);
	if (why != Dispatch::REFUSE_NONE) {
		sprintf(line, "Drive: no place, reason %d", (int)why);
		DebugSay(line);
		return;
	}
	DriveEntry entry;
	Drive::EntryReport e;
	Drive::EntryLimits limits = Drive::DefaultEntryLimits();
	limits.maxFromPlayer = Drive::DefaultProfile(s_debugLawful).range;
	const bool found = CGroundDrive::FindEntry(place, limits, entry, &e);
	LogEntry("explain", found, entry, e);
	const int32 n = found ?
		sprintf(line, "entry %.0f m off, %.0f m by road, %s.", entry.point.dist, entry.route, entry.point.visible ? "in view" : "out of view") :
		sprintf(line, "no entry.");
	sprintf(line + n, " nodes %d: usable %d (unseen %d), ring %d, near %d, far %d, unloaded %d. tried %d: no way %d, no room %d",
		e.total, e.usable, e.unseen, e.outOfRing, e.nearPlayer, e.farFromPlayer, e.notLoaded, e.tried, e.noRoute, e.blocked);
	DebugSay(line);
}

void
CGroundUnitMgr::RegisterDebugMenu(void)
{
	DebugMenuAddCmd("Debug", "Dispatch: car here", DebugOrder);
	DebugMenuAddCmd("Debug", "Dispatch: explain here", DebugExplain);
	DebugMenuAddCmd("Debug", "Dispatch: clear", DebugClear);
	DebugMenuAddCmd("Debug", "Drive: car to me", DebugDriveToMe);
	DebugMenuAddCmd("Debug", "Drive: car to point ahead", DebugDriveAhead);
	DebugMenuAddCmd("Debug", "Drive: send to me", DebugDriveSend);
	DebugMenuAddCmd("Debug", "Drive: hold 30 s", DebugDriveHold);
	DebugMenuAddCmd("Debug", "Drive: cruise round me", DebugDriveCruiseMe);
	DebugMenuAddCmd("Debug", "Drive: cruise round this spot", DebugDriveCruiseHere);
	DebugMenuAddCmd("Debug", "Drive: leave now", DebugDriveLeave);
	DebugMenuAddCmd("Debug", "Drive: style", DebugDriveStyle);
	DebugMenuAddCmd("Debug", "Drive: explain", DebugDriveExplain);
	DebugMenuAddCmd("Debug", "Drive: far test 1 km", DebugDriveFar);
}
#endif

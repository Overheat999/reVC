#include "common.h"

#include "GroundUnitMgr.h"
#include "Automobile.h"
#include "CarCtrl.h"
#include "DeliveryPoint.h"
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
	UNIT_WAITING,   // the vehicle stands at its place
};

struct GroundUnit
{
	uint8 state;
	uint8 generation;       // goes up whenever the slot is freed: an old handle no longer fits
	GroundUnitOrder order;
	float ageMs;            // in this state, in game time; a replay does not count
	DeliveryPoint placed;   // ordered: the place found when the order came in
	int32 vehicleRef;       // waiting: the vehicle, as the pool knows it
	int32 blip;             // waiting: its marker; -1 for none
};

static GroundUnit s_units[CGroundUnitMgr::MAX_UNITS];

static const float kModelWaitMs = 8000.0f;   // how long past its time an order waits for its model
static const int32 kVehiclePoolHeadroom = 8; // free vehicle slots a delivery leaves for traffic and missions

static uint32
HandleOf(const GroundUnit &unit)
{
	return ((uint32)unit.generation << 8) | (uint32)(&unit - s_units + 1);
}

static GroundUnit *
Resolve(uint32 handle)
{
	const uint32 index = (handle & 0xFF) - 1;
	if (index >= CGroundUnitMgr::MAX_UNITS)
		return nil;
	GroundUnit *unit = &s_units[index];
	return unit->state != UNIT_FREE && unit->generation == (uint8)(handle >> 8) ? unit : nil;
}

static void
Free(GroundUnit &unit)
{
	const uint8 next = unit.generation + 1;
	unit = GroundUnit();
	unit.generation = next;
	unit.vehicleRef = -1;
	unit.blip = -1;
}

static CVehicle *
VehicleOf(const GroundUnit &unit)
{
	return unit.state == UNIT_WAITING ? CPools::GetVehiclePool()->GetAt(unit.vehicleRef) : nil;
}

// Where the unit's marker is in the radar's table; -1 when the unit has none, or when what
// is in that slot now is not it.
static int32
BlipIndexOf(const GroundUnit &unit)
{
	if (unit.state != UNIT_WAITING || unit.blip == -1 || (uint16)unit.blip >= NUMRADARBLIPS)
		return -1;
	const int32 index = CRadar::GetActualBlipArrayIndex(unit.blip);
	if (index == -1)
		return -1;
	const sRadarTrace &trace = CRadar::ms_RadarTrace[index];
	return trace.m_bInUse && trace.m_eBlipType == BLIP_CAR && trace.m_nEntityHandle == unit.vehicleRef ? index : -1;
}

// The vehicle becomes an ordinary car of the world and loses its marker.
static void
LetGo(GroundUnit &unit)
{
	if (BlipIndexOf(unit) != -1)
		CRadar::ClearBlip(unit.blip);
	unit.blip = -1;
	CVehicle *vehicle = VehicleOf(unit);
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

static bool
IsCarModel(int32 model)
{
	CBaseModelInfo *info = CModelInfo::GetModelInfo(model);
	return info != nil && info->GetModelType() == MITYPE_VEHICLE &&
		((CVehicleModelInfo *)info)->m_vehicleType == VEHICLE_TYPE_CAR;
}

// The order's time has come and its model is in.
static void
Deliver(GroundUnit &unit)
{
	if (unit.order.mayDeliver != nil && !unit.order.mayDeliver()) {
		End(unit, GROUNDUNIT_FAILED, Dispatch::REFUSE_BUSY);
		return;
	}
	DeliveryPoint point;
	Dispatch::Report report = {};
	Dispatch::eRefusal why = CDeliveryPoint::Find(point, &report);
	LogSearch(unit.order.owner, why, point, report);
	if (why != Dispatch::REFUSE_NONE) {
		// The player has gone where no vehicle follows, or the road around him has filled up:
		// the place found when the order came in, if it is still good and he is still near it.
		// Farther off nobody would find the vehicle: it has no blip on the radar.
		const float away = (unit.placed.pos - FindPlayerCoors()).Magnitude2D();
		if (Dispatch::TierOf(away, Dispatch::DefaultLimits()) == Dispatch::TIER_NONE || !CDeliveryPoint::IsUsable(unit.placed)) {
			End(unit, GROUNDUNIT_FAILED, why);
			return;
		}
		point = unit.placed;
		debug("Dispatch %s: taking the place of the order\n", unit.order.owner);
	}
	if (CPools::GetVehiclePool()->GetNoOfFreeSpaces() < kVehiclePoolHeadroom) {
		End(unit, GROUNDUNIT_FAILED, Dispatch::REFUSE_NOT_READY);
		return;
	}
	// One vehicle waits per owner.
	for (GroundUnit &other : s_units)
		if (&other != &unit && other.state == UNIT_WAITING && strcmp(other.order.owner, unit.order.owner) == 0)
			Stop(other, GROUNDUNIT_EXPIRED);
	if (unit.state != UNIT_ORDERED)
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
	if (slot != nil && IsCarModel(order.model)) {
		refusal = CDeliveryPoint::Find(point, &report);
		LogSearch(order.owner, refusal, point, report);
	} else {
		debug("Dispatch %s: refused, %s\n", order.owner, slot == nil ? "every unit is in use" : "the model is not a car");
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
	return HandleOf(*slot);
}

void
CGroundUnitMgr::Cancel(uint32 handle)
{
	GroundUnit *unit = Resolve(handle);
	if (unit == nil)
		return;
	if (unit->state == UNIT_WAITING)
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
	if (CReplay::IsPlayingBack())
		return;
	const float step = CTimer::GetTimeStep() * 20.0f;   // a time step of 50 is a second
	for (GroundUnit &unit : s_units) {
		if (unit.state == UNIT_ORDERED) {
			unit.ageMs += step;
			const bool loaded = CStreaming::HasModelLoaded(unit.order.model);
			if (!loaded)
				CStreaming::RequestModel(unit.order.model, 0);
			if (unit.ageMs < (float)unit.order.delayMs)
				continue;
			if (!loaded) {
				if (unit.ageMs > (float)unit.order.delayMs + kModelWaitMs)
					End(unit, GROUNDUNIT_FAILED, Dispatch::REFUSE_NOT_READY);
				continue;
			}
			// A cutscene holds the delivery up; it does not drop it.
			if (CDeliveryPoint::PlayerState() == Dispatch::REFUSE_BUSY)
				continue;
			Deliver(unit);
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

void
CGroundUnitMgr::RegisterDebugMenu(void)
{
	DebugMenuAddCmd("Debug", "Dispatch: car here", DebugOrder);
	DebugMenuAddCmd("Debug", "Dispatch: explain here", DebugExplain);
	DebugMenuAddCmd("Debug", "Dispatch: clear", DebugClear);
}
#endif

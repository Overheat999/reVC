#include "common.h"

#include "HotCar.h"
#include "CarCtrl.h"
#include "CarValues.h"
#include "CivilianPed.h"
#include "ColStore.h"
#include "DMAudio.h"
#include "DeliveryPoint.h"
#include "ForkText.h"
#include "General.h"
#include "GroundDrive.h"
#include "GroundUnitMgr.h"
#include "HotCarRules.h"
#include "Hud.h"
#include "InteractPoints.h"
#include "Messages.h"
#include "ModelIndices.h"
#include "ModelInfo.h"
#include "Pad.h"
#include "PathFind.h"
#include "PlayerInfo.h"
#include "PlayerPed.h"
#include "Pools.h"
#include "Population.h"
#include "Radar.h"
#include "RandomEventMgr.h"
#include "Replay.h"
#include "Script.h"
#include "Streaming.h"
#include "TaskHud.h"
#include "Text.h"
#include "Timer.h"
#include "Vehicle.h"
#include "Wanted.h"
#include "World.h"
#ifdef DEBUGMENU
#include "Font.h"
#include "debugmenu.h"
#endif

static_assert((int)HotCar::NUM_TIERS == (int)CCarValues::NUM_TIERS, "HotCarRules.h counts the tiers of data/car_values.ini");

static const char kOwner[] = "hotcar";          // as CGroundUnitMgr knows the order
static const char kEventName[] = "hotcar";      // the row of g_aRandomEvents
static const uint32 kBlipColour = 0xF2C230FFu;  // the car's dot and arrow and the buyer's dot: gold
// The manager's own clock for a unit that stands; the offer keeps its time itself.
static const uint32 kHoldMs = 60 * 60 * 1000;
static const uint32 kRingId = 0x48435230u;      // 'HCR0'
// Where the buyer may stand: along the lane from the middle of the ring, and to the right of
// the middle of the lane. Outside the ring a car is delivered in, at the kerb.
static const struct
{
	float along, side;
} kBuyerSpots[] = { { 7.0f, 3.2f }, { -7.0f, 3.2f }, { 7.0f, 4.6f }, { -7.0f, 4.6f } };
static const int32 kPedPoolHeadroom = 8;        // free ped slots the buyer leaves for traffic and missions

// The ring the car is brought into: the colour of the game's own, wide enough for a car.
static const InteractKind kRing = {
	SPHERE_MARKER_R, SPHERE_MARKER_G, SPHERE_MARKER_B, SPHERE_MARKER_A,
	3.5f, SPHERE_MARKER_PULSE_PERIOD, SPHERE_MARKER_PULSE_FRACTION, false, 5.0f, 4.0f, 0.0f
};

// Who drives the car: men of the street.
static const int32 kDrivers[] = {
	MI_MALE01, MI_HMYST, MI_HMOST, MI_BMYST, MI_BMOST, MI_WMYST, MI_WMOST,
	MI_HMYRI, MI_BMYRI, MI_WMYRI, MI_WMORI,
};
// Who buys it: men in suits.
static const int32 kBuyers[] = { MI_BMYBU, MI_WMYBU, MI_WMOBU, MI_HMYRI };

enum
{
	PHASE_NONE,
	PHASE_OFFER,      // the car is on its way or cruises, or stands without its driver
	PHASE_TASK,       // the player brings it to the buyer
	PHASE_HANDOVER,   // paid for; the buyer gets in
};

enum
{
	DROP_USUAL,   // HotCar::Numbers::dropMin to dropMax
	DROP_WIDER,
	DROP_NEAR,    // the debug menu's: 60 to 160 m
	MAX_DROP_TRIES = 6,   // road nodes in the ring that are asked for a place and a way
	MAX_SETTLE_TRIES = 20,
};
static const float kSettleIntervalMs = 500.0f;

static int32 s_phase;
static uint32 s_unit;         // offer: the car as CGroundUnitMgr knows it; 0 once its driver has lost it
static bool s_unitOver;       // offer: the unit has ended in a way that takes the car along
static bool s_driverLost;     // offer: the unit has ended and left the car behind; not taken over yet
static int32 s_carRef = -1;   // the car, as the pool knows it, from the moment it is on the road
static int32 s_carBlip = -1;  // offer, without the unit: its dot and arrow
static int32 s_value;         // what the buyer pays for it at its best
static float s_leftMs;        // offer: of its time. Task: of the time for the way
static DeliveryPoint s_point; // task: where the buyer is
static bool s_pointRough;     // task: taken off the roads while the map there was not in memory; settled when it is
static float s_settleWaitMs;
static int32 s_settleTries;
static bool s_carGone;        // task: it failed because the car is no longer in the world
static int32 s_pointBlip = -1;
static float s_worst;         // task: the lowest health the car has had
static float s_awayMs;        // task: for how long the player has been out of the car
static bool s_exiting;        // task: he has been told to get out and his controls are held
static float s_exitMs;
static bool s_exitTried;      // task: that did not work; he gets out by himself
static bool s_noBuyer;        // task: there was no place to bring the car to
static bool s_buyerKilled;
static int32 s_buyerModel = -1;
static int32 s_buyerRef = -1; // the buyer, as the pool knows him; -1 while he is not made
static int32 s_paid;
static float s_handoverMs;
static int32 s_debugTier = -1;   // the debug menu's: the tier of the next offer
static bool s_debugNear;         // and a buyer close by for the next task

static float
Roll(void)
{
	return CGeneral::GetRandomNumberInRange(0.0f, 1.0f);
}

static float
StepMs(void)
{
	return CTimer::GetTimeStep() * 20.0f;   // a time step of 50 is a second
}

static CVehicle *
Car(void)
{
	return s_carRef != -1 ? CPools::GetVehiclePool()->GetAt(s_carRef) : nil;
}

static CPed *
Buyer(void)
{
	return s_buyerRef != -1 ? CPools::GetPedPool()->GetAt(s_buyerRef) : nil;
}

// Where a blip of this module is in the radar's table; -1 when it has none there.
static int32
BlipIndex(int32 blip)
{
	if (blip == -1 || (uint16)blip >= NUMRADARBLIPS)
		return -1;
	return CRadar::GetActualBlipArrayIndex(blip);
}

static void
ClearBlip(int32 &blip)
{
	if (BlipIndex(blip) != -1)
		CRadar::ClearBlip(blip);
	blip = -1;
}

// Own variables only: the world may be half built or half gone.
static void
Forget(void)
{
	s_phase = PHASE_NONE;
	s_unit = 0;
	s_unitOver = false;
	s_driverLost = false;
	s_carRef = -1;
	s_carBlip = -1;
	s_pointBlip = -1;
	s_buyerRef = -1;
	s_buyerModel = -1;
	s_exiting = false;
	s_exitTried = false;
	s_noBuyer = false;
	s_buyerKilled = false;
	s_pointRough = false;
	s_carGone = false;
}

void
CHotCar::Reset(void)
{
	Forget();
	s_debugTier = -1;
	s_debugNear = false;
}

bool
CHotCar::BlocksPayNSpray(const CVehicle *vehicle)
{
	return s_phase == PHASE_TASK && vehicle != nil && vehicle == Car();
}

bool
CHotCar::OwnsRadarBlip(int32 arrayIndex)
{
	return arrayIndex >= 0 && (BlipIndex(s_carBlip) == arrayIndex || BlipIndex(s_pointBlip) == arrayIndex);
}

// The buyer is let go: an ordinary character again, who walks off. One the game has taken
// away already is taken off the count of mission characters, which his destructor leaves alone.
static void
LetBuyerGo(void)
{
	if (CPed *buyer = Buyer())
		CTheScripts::CleanUpThisPed(buyer);
	else if (s_buyerRef != -1)
		CGroundDrive::DriverGone();
	s_buyerRef = -1;
}

// ---------------------------------------------------------------------------
// The offer
// ---------------------------------------------------------------------------

static void
OnUnitEvent(uint32 unit, eGroundUnitEvent event, Dispatch::eRefusal)
{
	if (unit != s_unit)
		return;   // one this module has let go itself
	if (event == GROUNDUNIT_DELIVERED) {
		// It was to cruise and stands at a place instead: told again.
		CGroundUnitMgr::Cruise(unit, HotCar::DefaultNumbers().leash);
		return;
	}
	// The unit is over and its handle stands for nothing now.
	s_unit = 0;
	if (event == GROUNDUNIT_CREW_LOST)
		s_driverLost = true;   // the car is left where it is: Ask takes it over
	else
		s_unitOver = true;     // wrecked, or driven off as traffic
}

bool
CHotCar::Wants(void)
{
	if (s_phase != PHASE_NONE)
		return false;
	for (int32 i = 0; i < CCarValues::GetCount(); i++) {
		const CarValue *car = CCarValues::Get(i);
		if (car->hot && car->model >= 0)
			return true;
	}
	return false;
}

bool
CHotCar::Offer(void)
{
	if (s_phase != PHASE_NONE)
		return false;
	const HotCar::Numbers n = HotCar::DefaultNumbers();
	int32 counts[HotCar::NUM_TIERS] = {};
	for (int32 i = 0; i < CCarValues::GetCount(); i++) {
		const CarValue *car = CCarValues::Get(i);
		if (car->hot && car->model >= 0)
			counts[car->tier]++;
	}
	int32 tier = HotCar::PickTier(counts, Roll(), n);
	if (s_debugTier >= 0 && counts[s_debugTier] > 0)
		tier = s_debugTier;
	s_debugTier = -1;
	if (tier < 0)
		return false;
	int32 nth = HotCar::PickOf(counts[tier], Roll());
	const CarValue *wanted = nil;
	for (int32 i = 0; i < CCarValues::GetCount() && wanted == nil; i++) {
		const CarValue *car = CCarValues::Get(i);
		if (car->hot && car->model >= 0 && car->tier == tier && nth-- == 0)
			wanted = car;
	}
	if (wanted == nil)
		return false;

	GroundUnitOrder order = { kOwner, wanted->model, 0, kHoldMs, nil, OnUnitEvent };
	order.driven = true;
	order.driverModel = kDrivers[HotCar::PickOf(ARRAY_SIZE(kDrivers), Roll())];
	order.profile = Drive::DefaultProfile(true);
	order.profile.locked = false;
	order.profile.range = n.offerRange;
	order.radarColour = kBlipColour;
	Dispatch::eRefusal why = Dispatch::REFUSE_NONE;
	const uint32 unit = CGroundUnitMgr::Order(order, &why);
	if (unit == 0) {
		debug("HotCar: no %s can be brought here, reason %d\n", wanted->name, (int)why);
		return false;
	}
	Forget();
	s_phase = PHASE_OFFER;
	s_unit = unit;
	s_value = wanted->value;
	s_leftMs = n.offerMs;
	debug("HotCar: a %s for $%d is ordered\n", wanted->name, s_value);
	return true;
}

// The car is on the road: the player hears of it.
static void
Announce(CVehicle *car)
{
	static wchar shown[HELP_MSG_LENGTH];
	wchar pattern[HELP_MSG_LENGTH - 12];
	CVehicleModelInfo *info = (CVehicleModelInfo *)CModelInfo::GetModelInfo(car->GetModelIndex());
	CForkText::Fill(pattern, ARRAY_SIZE(pattern), CForkText::Get("hotcar.offer"), TheText.Get(info->m_gameName));
	CMessages::InsertNumberInString(pattern, s_value, -1, -1, -1, -1, -1, shown);
	CHud::SetHelpMessage(shown, false);
}

// The player is at the car's door or on his way into its seat.
static bool
GettingIn(CPlayerPed *player, CVehicle *car)
{
	return (player->EnteringCar() && player->m_pMyVehicle == car) ||
		(player->m_objective == OBJECTIVE_ENTER_CAR_AS_DRIVER && player->m_carInObjective == car);
}

RandEvent::eOffer
CHotCar::Ask(void)
{
	const HotCar::Numbers n = HotCar::DefaultNumbers();
	CPlayerPed *player = FindPlayerPed();
	if (s_phase != PHASE_OFFER || s_unitOver || player == nil) {
		// Over before the car was on the road, the player has heard of nothing.
		const bool heard = s_carRef != -1;
		Withdraw();
		return heard ? RandEvent::OFFER_GONE : RandEvent::OFFER_FAILED;
	}
	CVehicle *car = nil;
	if (s_unit != 0) {
		car = CGroundUnitMgr::GetVehicle(s_unit);
		if (car == nil)
			return RandEvent::OFFER_STANDS;   // ordered; the manager gives up by itself when the models do not come
		if (s_carRef == -1) {
			s_carRef = CPools::GetVehicleRef(car);
			Announce(car);
		}
		if (!CGroundUnitMgr::IsCruising(s_unit))
			CGroundUnitMgr::Cruise(s_unit, n.leash);
	} else {
		car = Car();
		if (car == nil || car->GetStatus() == STATUS_WRECKED || car->bIsDrowning) {
			Withdraw();
			return RandEvent::OFFER_GONE;
		}
		if (s_driverLost) {
			// The manager has let the car go as an ordinary one, without its marker. It stays
			// this module's to mark, and the engine is not to take it away meanwhile.
			s_driverLost = false;
			CCarCtrl::RegisterVehicleOfInterest(car);
			s_carBlip = CRadar::SetEntityBlip(BLIP_CAR, s_carRef, 0, BLIP_DISPLAY_BOTH);
			if (s_carBlip != -1) {
				CRadar::ChangeBlipColour(s_carBlip, (int32)kBlipColour);
				CRadar::ChangeBlipScale(s_carBlip, 3);
			}
		}
	}

	if (car->pDriver == player && player->bInVehicle) {
		if (s_unit != 0) {
			// He sits in a car the manager still has: let go without an event.
			const uint32 unit = s_unit;
			s_unit = 0;
			CGroundUnitMgr::Cancel(unit);
		}
		return RandEvent::OFFER_TAKEN_UP;
	}
	s_leftMs -= StepMs();
	const float dist = (car->GetPosition() - FindPlayerCoors()).Magnitude2D();
	if (HotCar::OfferOver(s_leftMs, dist, GettingIn(player, car), n)) {
		Withdraw();
		return RandEvent::OFFER_GONE;
	}
	return RandEvent::OFFER_STANDS;
}

void
CHotCar::Withdraw(void)
{
	if (s_phase != PHASE_OFFER)
		return;
	if (s_unit != 0) {
		// The car drives off as traffic.
		const uint32 unit = s_unit;
		s_unit = 0;
		if (!CGroundUnitMgr::Leave(unit))
			CGroundUnitMgr::Cancel(unit);   // ordered, not made yet
	} else if (CVehicle *car = Car()) {
		// Without its driver it stands where it is, an ordinary car. The player may be in it:
		// then it is his, kept as any car he has driven.
		if (FindPlayerVehicle() != car)
			CCarCtrl::RemoveFromInterestingVehicleList(car);
	}
	ClearBlip(s_carBlip);
	Forget();
}

// ---------------------------------------------------------------------------
// The task
// ---------------------------------------------------------------------------

// A place for the buyer: at a road node of the network in the ring, with a way to it by road
// that is not switched off (the script closes bridges that way). Where the map is in memory
// the place has room at the roadside. Farther off, and that is most of the ring, the engine
// has no ground to offer: the place is the lane at the node as the roads have it (rough), and
// SettlePoint looks at it again when the car is near.
static bool
FindDropOff(CVehicle *car, int32 ring, DeliveryPoint &point, bool &rough, float &route)
{
	const HotCar::Numbers n = HotCar::DefaultNumbers();
	const CVector from = car->GetPosition();
	const int32 network = CDeliveryPoint::MainNetwork();
	const int32 start = CGroundDrive::NodeNear(car);
	if (network < 0 || start < 0)
		return false;

	// A few nodes of the ring, each as likely as the others.
	int32 picks[MAX_DROP_TRIES];
	int32 seen = 0, count = 0;
	for (int32 i = 0; i < ThePaths.m_numCarPathNodes; i++) {
		CPathNode &node = ThePaths.m_pathNodes[i];
		if (node.numLinks != 2 || (uint8)node.group != network || !CDeliveryPoint::IsOpenRoad(i))
			continue;
		const float dist = (node.GetPosition() - from).Magnitude2D();
		if (ring == DROP_NEAR ? dist < 60.0f || dist > 160.0f : !HotCar::InDropRing(dist, ring == DROP_WIDER, n))
			continue;
		seen++;
		if (count < MAX_DROP_TRIES) {
			picks[count++] = i;
		} else {
			const int32 at = CGeneral::GetRandomNumberInRange(0, seen);
			if (at < MAX_DROP_TRIES)
				picks[at] = i;
		}
	}

	Dispatch::Limits limits = Dispatch::DefaultLimits();
	limits.preferUnseen = false;
	for (int32 i = 0; i < count; i++) {
		CVector centre = ThePaths.m_pathNodes[picks[i]].GetPosition();
		centre.z += 1.0f;
		DeliveryPoint place;
		const bool mapThere = CColStore::HasCollisionLoaded(CVector2D(centre));
		if (mapThere) {
			if (CDeliveryPoint::FindAround(centre, limits, place) != Dispatch::REFUSE_NONE)
				continue;
		} else {
			CDeliveryPoint::PointAtNode(picks[i], -1, false, centre, place);
		}
		int32 second, arriveFrom;
		float dist = 0.0f;
		if (!CGroundDrive::Route(start, place, dist, second, arriveFrom) ||
		    !HotCar::RouteOk(dist, (place.pos - from).Magnitude2D(), n))
			continue;
		point = place;
		rough = !mapThere;
		route = dist;
		debug("HotCar: the buyer is %.0f m away, %.0f m by road, %s; %d road nodes in the ring\n",
			(place.pos - from).Magnitude2D(), dist, rough ? "where the map is not in memory" : "at a place with room", seen);
		return true;
	}
	debug("HotCar: no place for a buyer; %d road nodes in the ring, %d asked\n", seen, count);
	return false;
}

// DoPathSearch can take a closed bridge even when an open route exists.
static int16 s_openNodes[NUM_PATHNODES];
static int32 s_openMetres[NUM_PATHNODES];

static int32
TraceOpenRoads(int32 start)
{
	const int32 count = ThePaths.m_numCarPathNodes;
	if (start < 0 || start >= count || ThePaths.m_pathNodes[start].bWaterPath)
		return 0;

	// Each node enters the queue once. Keep the length of the actual route found
	// (fewest links, not necessarily shortest), for the detour check and the clock.
	for (int32 i = 0; i < count; i++)
		s_openMetres[i] = -1;
	s_openMetres[start] = 0;
	s_openNodes[0] = (int16)start;
	int32 tail = 1, head = 0;
	for (int32 depth = 1; head < tail && depth < CGroundDrive::MAX_ROUTE_NODES; depth++) {
		const int32 end = tail;
		while (head < end) {
			const int32 at = s_openNodes[head++];
			const CPathNode &node = ThePaths.m_pathNodes[at];
			for (int32 j = 0; j < node.numLinks; j++) {
				const int32 link = node.firstLink + j;
				const int32 next = ThePaths.ConnectedNode(link);
				if (next < 0 || next >= count || s_openMetres[next] >= 0)
					continue;
				const CPathNode &to = ThePaths.m_pathNodes[next];
				// As above, allow leaving a disabled starting stretch, never entering one.
				if (to.bWaterPath || (to.bDisabled && !node.bDisabled))
					continue;
				s_openMetres[next] = s_openMetres[at] + ThePaths.m_distances[link];
				s_openNodes[tail++] = (int16)next;
			}
		}
	}

	return tail;
}

static bool
FindReachableDropOff(CVehicle *car, DeliveryPoint &point, bool &rough, float &route)
{
	const int32 network = CDeliveryPoint::MainNetwork();
	const int32 tail = TraceOpenRoads(CGroundDrive::NodeNear(car));
	if (network < 0 || tail == 0)
		return false;
	const HotCar::Numbers n = HotCar::DefaultNumbers();
	const CVector from = car->GetPosition();
	const int32 first = CGeneral::GetRandomNumberInRange(0, tail);
	for (int32 i = 0; i < tail; i++) {
		const int32 id = s_openNodes[(first + i) % tail];
		CPathNode &node = ThePaths.m_pathNodes[id];
		if (!CDeliveryPoint::IsOpenRoad(id) || node.numLinks != 2 || (uint8)node.group != network)
			continue;
		CVector centre = node.GetPosition();
		if (!HotCar::InDropRing((centre - from).Magnitude2D(), true, n))
			continue;
		centre.z += 1.0f;
		DeliveryPoint place;
		const bool loaded = CColStore::HasCollisionLoaded(CVector2D(centre));
		const bool ground = CDeliveryPoint::PointAtNode(id, -1, false, centre, place);
		const float dist = (place.pos - from).Magnitude2D();
		if (!HotCar::InDropRing(dist, true, n) || !HotCar::RouteOk((float)s_openMetres[id], dist, n))
			continue;
		if (loaded && (!ground || !CDeliveryPoint::IsUsable(place)))
			continue;
		point = place;
		rough = !loaded;
		route = (float)s_openMetres[id];
		debug("HotCar: reachable buyer %.0f m away, %.0f m by open roads\n", dist, route);
		return true;
	}
	return false;
}

// The buyer's dot on the radar, where s_point is now.
static void
MarkPoint(void)
{
	ClearBlip(s_pointBlip);
	s_pointBlip = CRadar::SetCoordBlip(BLIP_COORD, s_point.pos, 0, BLIP_DISPLAY_BLIP_ONLY);
	if (s_pointBlip != -1) {
		CRadar::ChangeBlipColour(s_pointBlip, (int32)kBlipColour);
		CRadar::ChangeBlipScale(s_pointBlip, 3);
	}
}

// Only promote the exact place checked for ground, clearance and an open route.
static bool
SettlePoint(CVehicle *car)
{
	Dispatch::Limits limits = Dispatch::DefaultLimits();
	limits.preferUnseen = false;
	limits.minDist = 0.0f;   // the lane at its own node first, if there is room
	CVector centre = s_point.pos;
	centre.z += 1.0f;
	DeliveryPoint place;
	if (CDeliveryPoint::FindAround(centre, limits, place, nil, car) != Dispatch::REFUSE_NONE ||
	    !CColStore::HasCollisionLoaded(CVector2D(place.pos)))
		return false;
	const int32 start = CGroundDrive::NodeNear(car);
	if (start != place.node) {
		int32 second, arriveFrom;
		float route;
		if (!CGroundDrive::Route(start, place, route, second, arriveFrom)) {
			if (!TraceOpenRoads(start))
				return false;
			route = (float)s_openMetres[place.node];
		}
		if (!HotCar::RouteOk(route, (place.pos - car->GetPosition()).Magnitude2D(), HotCar::DefaultNumbers()))
			return false;
	}
	debug("HotCar: the buyer's place is settled %.1f m from where the roads had it\n", (place.pos - s_point.pos).Magnitude());
	s_point = place;
	MarkPoint();
	s_pointRough = false;
	return true;
}

void
CHotCar::TaskStart(void)
{
	const HotCar::Numbers n = HotCar::DefaultNumbers();
	CVehicle *car = Car();
	CPlayerPed *player = FindPlayerPed();
	s_phase = PHASE_TASK;
	ClearBlip(s_carBlip);
	s_awayMs = 0.0f;
	s_exiting = false;
	s_exitTried = false;
	s_noBuyer = false;
	s_buyerRef = -1;
	s_buyerModel = -1;
	s_paid = 0;

	s_pointRough = false;
	s_settleWaitMs = 0.0f;
	s_settleTries = 0;
	s_carGone = false;

	float route = 0.0f;
	bool found = false;
	if (car != nil) {
		if (s_debugNear)
			found = FindDropOff(car, DROP_NEAR, s_point, s_pointRough, route);
		found = found || FindDropOff(car, DROP_USUAL, s_point, s_pointRough, route) ||
			FindDropOff(car, DROP_WIDER, s_point, s_pointRough, route) ||
			FindReachableDropOff(car, s_point, s_pointRough, route);
	}
	s_debugNear = false;
	if (!found) {
		s_noBuyer = true;
		CTaskMgr::End(TASKEND_CANCELLED);
		return;
	}
	s_worst = car->m_fHealth;
	s_leftMs = HotCar::TimeLimitMs(route, n);
	player->SetWantedLevelNoDrop(n.wanted);
	MarkPoint();
	s_buyerModel = kBuyers[HotCar::PickOf(ARRAY_SIZE(kBuyers), Roll())];
	CStreaming::RequestModel(s_buyerModel, 0);
	CHud::SetHelpMessage(CForkText::Get("hotcar.start"), false);
}

// The buyer is put at the roadside near the ring, at the first of kBuyerSpots that has
// ground and room. With none now, it is tried again in the next frame.
static void
PlaceBuyer(void)
{
	if (!CStreaming::HasModelLoaded(s_buyerModel)) {
		CStreaming::RequestModel(s_buyerModel, 0);
		return;
	}
	if (CPools::GetPedPool()->GetNoOfFreeSpaces() < kPedPoolHeadroom)
		return;
	const CVector along(-Sin(s_point.heading), Cos(s_point.heading), 0.0f);
	const CVector right(along.y, -along.x, 0.0f);
	CVector pos;
	bool room = false;
	for (int32 i = 0; i < (int32)ARRAY_SIZE(kBuyerSpots) && !room; i++) {
		pos = s_point.pos + along * kBuyerSpots[i].along + right * kBuyerSpots[i].side;
		bool found = false;
		const float ground = CWorld::FindGroundZFor3DCoord(pos.x, pos.y, pos.z + 2.0f, &found);
		if (!found || Abs(ground - s_point.pos.z) > 2.5f)
			continue;   // a wall or a drop
		pos.z = ground + 1.0f;
		room = CWorld::TestSphereAgainstWorld(pos, 0.7f, nil, true, true, true, true, false, false) == nil;
	}
	if (!room)
		return;

	// What the script command that makes a character does.
	CCivilianPed *ped = new CCivilianPed(PEDTYPE_CIVMALE, s_buyerModel);
	ped->CharCreatedBy = MISSION_CHAR;
	ped->bRespondsToThreats = false;
	ped->bAllowMedicsToReviveMe = false;
	ped->SetPosition(pos);
	ped->SetOrientation(0.0f, 0.0f, 0.0f);
	// He faces the road.
	ped->m_fRotationCur = ped->m_fRotationDest = CGeneral::LimitRadianAngle(s_point.heading + HALFPI);
	ped->SetHeading(ped->m_fRotationCur);
	CWorld::Add(ped);
	CPopulation::ms_nTotalMissionPeds++;
	s_buyerRef = CPools::GetPedRef(ped);
}

void
CHotCar::OnPedKilled(CPed *victim, CEntity *, eWeaponType, bool)
{
	// Don't end the task or release a ped inside damage processing.
	if (s_buyerRef != -1 && victim != nil && victim == Buyer() && !CReplay::IsPlayingBack())
		s_buyerKilled = true;
}

static HotCar::eBuyer
CheckBuyer(CPed *buyer)
{
	return HotCar::BuyerState(s_buyerKilled, buyer != nil, buyer && buyer->DyingOrDead(), buyer ? buyer->m_fHealth : 0.0f);
}

// A stale pool handle still accounts for one mission ped. Retire it once,
// then use the original model, placement checks and streaming retry path.
static CPed *
RestoreBuyer(void)
{
	if (s_buyerRef != -1)
		LetBuyerGo();
	PlaceBuyer();
	return Buyer();
}

// The car is in the ring and the player out of it: it changes hands.
static void
HandOver(CVehicle *car)
{
	s_paid = HotCar::Payout(s_value, s_worst, HotCar::DefaultNumbers());
	CWorld::Players[CWorld::PlayerInFocus].m_nMoney += s_paid;
	FindPlayerPed()->SetWantedLevel(0);
	car->m_nDoorLock = CARLOCK_LOCKOUT_PLAYER_ONLY;   // the buyer gets in, the player does not
	s_phase = PHASE_HANDOVER;
	s_handoverMs = 0.0f;
	debug("HotCar: delivered, worst health %.0f, $%d of $%d\n", s_worst, s_paid, s_value);
	CTaskMgr::End(TASKEND_PASSED);
}

static void
GiveControlsBack(void)
{
	if (s_exiting)
		CPad::GetPad(0)->SetEnablePlayerControls(PLAYERCONTROL_TASK);
	s_exiting = false;
}

void
CHotCar::TaskUpdate(void)
{
	const HotCar::Numbers n = HotCar::DefaultNumbers();
	const float step = StepMs();
	CVehicle *car = Car();
	CPlayerPed *player = FindPlayerPed();
	HotCar::eBuyer buyer = CheckBuyer(Buyer());
	if (buyer == HotCar::BUYER_DEAD) {
		s_buyerKilled = true;
		CTaskMgr::End(TASKEND_FAILED);
		return;
	}
	if (car == nil || car->GetStatus() == STATUS_WRECKED || car->bIsDrowning) {
		s_carGone = car == nil;   // into a garage, a crusher, or cleared away by a script
		CTaskMgr::End(TASKEND_FAILED);
		return;
	}
	if (car->m_fHealth < s_worst)
		s_worst = car->m_fHealth;
	s_leftMs -= step;
	if (s_leftMs <= 0.0f) {
		CTaskMgr::End(TASKEND_TIMEOUT);
		return;
	}
	CTaskHud::SetClock((int32)(s_leftMs / 1000.0f) + 1);
	CTaskHud::SetLine("hotcar.hud.pay", HotCar::Payout(s_value, s_worst, n));

	const CVector pos = car->GetPosition();
	const bool atWheel = car->pDriver == player && player->bInVehicle;
	// On his feet by his own doing: not in a door, and not being pulled out by somebody.
	const bool out = !player->bInVehicle && !player->EnteringCar() && player->GetPedState() != PED_EXIT_CAR &&
		player->GetPedState() != PED_DRAG_FROM_CAR;
	const bool standing = car->GetMoveSpeed().Magnitude() * 50.0f <= n.stopSpeed;

	const CVector fromPlayer = pos - FindPlayerCoors();
	if (atWheel)
		s_awayMs = 0.0f;
	else {
		if (!s_exiting)
			s_awayMs += step;
		if (HotCar::GivenUp(s_awayMs, fromPlayer.Magnitude2D(), n)) {
			CTaskMgr::End(TASKEND_CANCELLED);
			return;
		}
	}

	if (!s_pointRough && !CDeliveryPoint::IsOpenRoad(s_point.node)) {
		LetBuyerGo();
		buyer = HotCar::BUYER_MISSING;
		s_pointRough = true;
		s_settleWaitMs = 0.0f;
		s_settleTries = 0;
	}
	if (s_pointRough && CColStore::HasCollisionLoaded(CVector2D(s_point.pos))) {
		s_settleWaitMs -= step;
		if (s_settleWaitMs <= 0.0f && !SettlePoint(car)) {
			s_settleWaitMs = kSettleIntervalMs;
			if (++s_settleTries >= MAX_SETTLE_TRIES) {
				s_noBuyer = true;
				CTaskMgr::End(TASKEND_CANCELLED);
				return;
			}
		}
	}
	// The loaded roadside can be outside the original ring. Never start an
	// automatic exit at the tentative point or use it to complete delivery.
	const bool inRing = !s_pointRough && CInteractPoints::IsAt(kRing, s_point.pos, pos);
	if (!s_pointRough)
		CInteractPoints::DrawMarker(kRing, kRingId, s_point.pos);
	if (buyer == HotCar::BUYER_MISSING && !s_pointRough && (pos - s_point.pos).MagnitudeSqr2D() < SQR(n.buyerNear))
		buyer = CheckBuyer(RestoreBuyer());

	CPed *recipient = Buyer();
	const bool ready = buyer == HotCar::BUYER_READY && recipient && !recipient->bInVehicle && !recipient->EnteringCar() &&
		(recipient->GetPosition() - s_point.pos).MagnitudeSqr() <= SQR(n.buyerNear);
	if (ready && inRing && standing && out && !car->pDriver && !car->m_nNumGettingIn && !car->bIsBeingCarJacked &&
	    Dispatch::CanMeet(fromPlayer.Magnitude2D(), fromPlayer.z)) {
		GiveControlsBack();
		HandOver(car);
		return;
	}
	if (!inRing || !ready || (car->pDriver && !atWheel)) {
		// Never force the player out or hold his controls while waiting for a buyer.
		GiveControlsBack();
		s_exitTried = false;
	} else if (s_exiting) {
		s_exitMs += step;
		const HotCar::eExit exit = HotCar::ExitStep(out, s_exitMs, n);
		if (exit != HotCar::EXIT_WAIT) {
			// Out, he has his controls whether the car stands yet or not.
			GiveControlsBack();
			if (exit == HotCar::EXIT_GIVE_BACK) {
				s_exitTried = true;
				CHud::SetHelpMessage(CForkText::Get("hotcar.exit"), false);
			}
		}
	} else if (!s_exitTried && HotCar::Delivered(inRing, atWheel, car->GetMoveSpeed().Magnitude() * 50.0f, n)) {
		// He is made to get out, and cannot drive on meanwhile.
		s_exiting = true;
		s_exitMs = 0.0f;
		CPad::GetPad(0)->SetDisablePlayerControls(PLAYERCONTROL_TASK);
		player->SetObjective(OBJECTIVE_LEAVE_CAR, car);
	}

}

void
CHotCar::TaskEnd(eTaskEnd why)
{
	// Whatever ends the task, the player has his controls again.
	CPad::GetPad(0)->SetEnablePlayerControls(PLAYERCONTROL_TASK);
	s_exiting = false;
	CTaskHud::Clear();
	if (why == TASKEND_SESSION) {
		Forget();   // the world goes: say nothing, touch nothing
		return;
	}
	ClearBlip(s_pointBlip);
	if (why == TASKEND_PASSED) {
		CMessages::AddBigMessageWithNumber(CForkText::Get("hotcar.passed"), 5000, 0, s_paid, -1, -1, -1, -1, -1);
		DMAudio.PlayFrontEndSound(SOUND_PART_MISSION_COMPLETE, 0);
		return;   // the buyer has the car from here: Update
	}

	// The car stays where it is, the player's as any car he has driven.
	LetBuyerGo();
	if (wchar *text = CTaskMgr::EndText(why))
		CMessages::AddBigMessage(text, 2200, 4);
	const char *help = nil;
	if (why == TASKEND_FAILED)
		help = s_buyerKilled ? "hotcar.buyer_dead" : s_carGone ? "hotcar.gone" : "hotcar.wrecked";
	else if (why == TASKEND_TIMEOUT)
		help = "hotcar.late";
	else if (why == TASKEND_CANCELLED)
		help = s_noBuyer ? "hotcar.no_buyer" : "hotcar.left";
	if (help != nil)
		CHud::SetHelpMessage(CForkText::Get(help), false);
	Forget();
}

// ---------------------------------------------------------------------------
// After the task: the buyer takes the car
// ---------------------------------------------------------------------------

bool
CHotCar::HoldingForBuyer(const CVehicle *vehicle)
{
	// STATUS_ABANDONED normally releases the handbrake as the last door closes.
	return s_phase == PHASE_HANDOVER && vehicle != nil && vehicle == Car();
}

// SeekCar picks the nearer front door. If the seller is still standing at
// that door, approach the free side around the nearer end of the car first.
static bool
ApproachFreeDoor(CPed *buyer, CVehicle *car)
{
	CPlayerPed *player = FindPlayerPed();
	if (!player || player->bInVehicle || car->pDriver || car->pPassengers[0] || !car->IsCar() || !buyer->IsPedInControl())
		return false;
	const CVector left = CPed::GetPositionToOpenCarDoor(car, CAR_DOOR_LF);
	const CVector right = CPed::GetPositionToOpenCarDoor(car, CAR_DOOR_RF);
	const CVector seller = player->GetPosition();
	const bool leftBlocked = (seller - left).MagnitudeSqr() < SQR(1.2f);
	const bool rightBlocked = (seller - right).MagnitudeSqr() < SQR(1.2f);
	if (leftBlocked == rightBlocked)
		return false;
	const uint32 door = leftBlocked ? CAR_DOOR_RF : CAR_DOOR_LF;
	const float side = leftBlocked ? 1.0f : -1.0f;
	const CVector delta = buyer->GetPosition() - car->GetPosition();
	const float across = DotProduct(delta, car->GetRight()) * side;
	// The seller may have switched sides after the buyer began walking.
	// Leave a driver already approaching from the clear side alone.
	const bool seeking = buyer->m_objective == OBJECTIVE_ENTER_CAR_AS_DRIVER;
	if (seeking && across >= 0.0f)
		return false;
	const float width = car->GetColModel()->boundingBox.max.x;
	if (across >= width + 0.35f || ((car->m_nGettingInFlags | car->m_nGettingOutFlags) & GetCarDoorFlag(door)) ||
	    !car->IsRoomForPedToLeaveCar(door, nil))
		return false;

	const float along = DotProduct(delta, car->GetForward());
	const float end = along > 0.0f ? car->GetColModel()->boundingBox.max.y : -car->GetColModel()->boundingBox.min.y;
	const float corner = along > 0.0f ? end + 1.1f : -end - 1.1f;
	const float offset = across < 0.0f && Abs(along) < end + 0.5f ? -width - 0.9f : width + 0.9f;
	if (seeking)
		buyer->ClearObjective();
	buyer->SetSeek(car->GetPosition() + car->GetForward() * corner + car->GetRight() * (side * offset), 0.35f);
	return true;
}

void
CHotCar::Update(void)
{
	// A cutscene the script plays in the world stops the buyer with everything else.
	if (s_phase != PHASE_HANDOVER || CReplay::IsPlayingBack() || CDeliveryPoint::ServicesPaused())
		return;
	const HotCar::Numbers n = HotCar::DefaultNumbers();
	CVehicle *car = Car();
	CPed *buyer = Buyer();
	const bool usable = car != nil && car->GetStatus() != STATUS_WRECKED && !car->bIsDrowning;
	const HotCar::eBuyer state = CheckBuyer(buyer);
	const bool atWheel = usable && buyer && car->pDriver == buyer && buyer->bInVehicle;
	s_handoverMs += StepMs();
	switch (usable && (!car->pDriver || car->pDriver == buyer) ?
	        HotCar::HandoverStep(state, atWheel, s_handoverMs, n) : HotCar::HANDOVER_LEAVE_LOCKED) {
	case HotCar::HANDOVER_DRIVE_OFF:
		// Car and buyer become traffic, and the engine takes them away in time.
		CCarCtrl::RemoveFromInterestingVehicleList(car);
		CGroundDrive::Release(car, buyer);
		car->m_nDoorLock = CARLOCK_LOCKOUT_PLAYER_ONLY;   // sold is sold
		debug("HotCar: the buyer drives off after %.1f s\n", s_handoverMs / 1000.0f);
		s_buyerRef = -1;
		Forget();
		break;
	case HotCar::HANDOVER_LEAVE_LOCKED:
		if (car != nil)
			CCarCtrl::RemoveFromInterestingVehicleList(car);
		if (buyer && buyer->EnteringCar() && buyer->m_pMyVehicle == car)
			buyer->QuitEnteringCar();
		LetBuyerGo();
		debug("HotCar: no buyer at the wheel after %.1f s: the car stays, locked\n", s_handoverMs / 1000.0f);
		Forget();
		break;
	default:
		if (state == HotCar::BUYER_MISSING) {
			if ((car->GetPosition() - s_point.pos).MagnitudeSqr2D() < SQR(n.buyerNear))
				RestoreBuyer();
			break;
		}
		if (buyer->EnteringCar() || buyer->bInVehicle)
			break;
		// Reserve the rest of the existing 15 s for normal door seeking if
		// the approach is obstructed.
		if (s_handoverMs < 8000.0f && ApproachFreeDoor(buyer, car))
			break;
		if (buyer->m_objective != OBJECTIVE_ENTER_CAR_AS_DRIVER)
			buyer->SetObjective(OBJECTIVE_ENTER_CAR_AS_DRIVER, car);
		break;
	}
}

// ---------------------------------------------------------------------------
// Debug menu
// ---------------------------------------------------------------------------

#ifdef DEBUGMENU
static void
Say(const char *line)
{
	static wchar shown[200];
	AsciiToUnicode(line, shown);
	CMessages::AddMessageJumpQ(shown, 6000, 0);
	debug("HotCar: %s\n", line);
}

static void
DebugOffer(int32 tier)
{
	s_debugTier = tier;
	const bool made = CRandomEventMgr::OfferNow(kEventName);
	s_debugTier = -1;
	Say(made ? "a car is ordered; it is announced when it is on the road" :
		"no offer: one stands, a task runs, no car of that tier, or no road here");
}

static void DebugOfferLow(void) { DebugOffer(CCarValues::TIER_LOW); }
static void DebugOfferMid(void) { DebugOffer(CCarValues::TIER_MID); }
static void DebugOfferHigh(void) { DebugOffer(CCarValues::TIER_HIGH); }

static void
DebugNear(void)
{
	s_debugNear = !s_debugNear;
	Say(s_debugNear ? "the next car's buyer is 60 to 160 m from where it is taken" : "the next car's buyer is as far as the rules say");
}

static void
DebugStatus(void)
{
	static const char *const phases[] = { "idle", "offer", "task", "handover" };
	char line[200];
	CVehicle *car = Car();
	int32 hot = 0;
	for (int32 i = 0; i < CCarValues::GetCount(); i++)
		hot += CCarValues::Get(i)->hot && CCarValues::Get(i)->model >= 0;
	sprintf(line, "%s; %d of %d cars are hot; car %s, health %.0f, worst %.0f, $%d; %.0f s left; unit %u; buyer %s",
		phases[s_phase], hot, CCarValues::GetCount(), car != nil ? "there" : "none",
		car != nil ? car->m_fHealth : 0.0f, s_worst, s_value, s_leftMs / 1000.0f, s_unit,
		Buyer() != nil ? "there" : "none");
	Say(line);
}

void
CHotCar::RegisterDebugMenu(void)
{
	DebugMenuAddCmd("Debug", "Hot car: offer a low one", DebugOfferLow);
	DebugMenuAddCmd("Debug", "Hot car: offer a mid one", DebugOfferMid);
	DebugMenuAddCmd("Debug", "Hot car: offer a high one", DebugOfferHigh);
	DebugMenuAddCmd("Debug", "Hot car: buyer nearby", DebugNear);
	DebugMenuAddCmd("Debug", "Hot car: status", DebugStatus);
}
#endif

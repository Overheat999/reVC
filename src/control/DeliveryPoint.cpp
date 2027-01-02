#include "common.h"

#include "DeliveryPoint.h"
#include "Camera.h"
#include "CutsceneMgr.h"
#include "ForkText.h"
#include "Game.h"
#include "NimitzMgr.h"
#include "PathFind.h"
#include "PlayerInfo.h"
#include "PlayerPed.h"
#include "Replay.h"
#include "Vehicle.h"
#include "World.h"

enum { MAX_DELIVERY_CANDIDATES = 96 };   // the densest part of the map has 82 road nodes within reach

static const float kLaneReach = 13.0f;       // a spot is at most this far from its node: two lanes and a wide median
static const float kGroundTolerance = 2.5f;  // the ground under a spot against the height of its node
static const float kTrafficRadius = 4.0f;    // no vehicle and no ped within this of the spot
static const float kBodyRadius = 1.7f;       // a ball in the middle of where the car's body will be
static const float kBodyLift = 0.6f;         // and this far above the ground, so that a road going uphill is not in it
static const float kCarrierRadius = 200.0f;  // around the carrier's origin: the whole deck
static const float kFlyingHeight = 6.0f;     // an aircraft higher than this is flying; a parked jet's centre is 3 m up

bool
CDeliveryPoint::ServicesPaused(void)
{
	return CWorld::bProcessCutsceneOnly || CCutsceneMgr::IsRunning();
}

static bool
OpenLandNode(int32 index)
{
	if (index < 0 || index >= ThePaths.m_numCarPathNodes)
		return false;
	const CPathNode &node = ThePaths.m_pathNodes[index];
	return !node.bDisabled && !node.bWaterPath && node.numLinks > 0;
}

bool
CDeliveryPoint::IsOpenRoad(int32 index)
{
	if (!OpenLandNode(index))
		return false;
	const CPathNode &node = ThePaths.m_pathNodes[index];
	for (int32 i = 0; i < node.numLinks; i++)
		if (OpenLandNode(ThePaths.ConnectedNode(node.firstLink + i)))
			return true;
	return false;
}

Dispatch::eRefusal
CDeliveryPoint::PlayerState(void)
{
	CPlayerInfo &info = CWorld::Players[CWorld::PlayerInFocus];
	CPlayerPed *ped = FindPlayerPed();
	if (ped == nil || info.m_WBState != WBSTATE_PLAYING || ped->DyingOrDead() || ped->GetPedState() == PED_ARRESTED ||
	    CReplay::IsPlayingBack() || ServicesPaused() || info.IsPlayerInRemoteMode())
		return Dispatch::REFUSE_BUSY;
	if (CGame::IsInInterior())
		return Dispatch::REFUSE_INDOORS;

	const CVector pos = FindPlayerCoors();
#ifdef USS_NIMITZ_CARRIER
	if (CNimitzMgr::IsCarrierPresent() && (pos - CNimitzMgr::GetCarrierOrigin()).MagnitudeSqr2D() < SQR(kCarrierRadius))
		return Dispatch::REFUSE_CARRIER;
#endif
	CVehicle *vehicle = FindPlayerVehicle();
	if (vehicle == nil)
		return ped->bIsInWater ? Dispatch::REFUSE_WATER : Dispatch::REFUSE_NONE;
	if (vehicle->IsBoat() || vehicle->bIsInWater)
		return Dispatch::REFUSE_WATER;
	if (vehicle->IsRealHeli() || vehicle->IsRealPlane() || CVehicle::GetAircraftSpec(vehicle) != nil) {
		bool found = false;
		const float ground = CWorld::FindGroundZFor3DCoord(pos.x, pos.y, pos.z, &found);
		if (!found || pos.z - ground > kFlyingHeight)
			return Dispatch::REFUSE_FLYING;
	}
	return Dispatch::REFUSE_NONE;
}

// The ground under a spot of a road; false when there is none where the road should be.
static bool
GroundAt(CVector &pos)
{
	bool found = false;
	const float z = CWorld::FindGroundZFor3DCoord(pos.x, pos.y, pos.z + 2.0f, &found);
	if (!found || Abs(z - pos.z) > kGroundTolerance)
		return false;
	pos.z = z;
	return true;
}

// Where a vehicle stands at a road node: in the outermost lane of its direction, facing along
// the road. See CDeliveryPoint::PointAtNode for neighbour and away. False when the ground is
// missing; pos is then at the node's height.
static bool
SpotAtNode(int32 index, int32 neighbour, bool away, CVector &pos, float &heading, bool *withTraffic)
{
	CPathNode &node = ThePaths.m_pathNodes[index];
	pos = node.GetPosition();
	int32 slot = -1;
	for (int32 i = 0; i < node.numLinks; i++) {
		const int32 next = ThePaths.ConnectedNode(node.firstLink + i);
		if ((neighbour < 0 || next == neighbour) && OpenLandNode(next)) {
			slot = node.firstLink + i;
			break;
		}
	}
	if (slot < 0)
		return false;
	const bool given = neighbour >= 0;
	const int32 other = ThePaths.ConnectedNode(slot);
	// A link's left lanes lead to the node it names, its right lanes away from it
	// (CCarCtrl::GenerateOneRandomCar, CCarCtrl::PickNextNodeToFollowPath).
	const CCarPathLink &link = ThePaths.m_carPathLinks[ThePaths.m_carPathConnections[slot]];
	int32 ahead = link.pathNodeIndex == other ? link.numLeftLanes : link.numRightLanes;
	int32 back = link.pathNodeIndex == other ? link.numRightLanes : link.numLeftLanes;
	CVector along = ThePaths.m_pathNodes[other].GetPosition() - pos;
	along.z = 0.0f;
	if (along.MagnitudeSqr() < 0.01f)
		along = CVector(0.0f, 1.0f, 0.0f);
	along.Normalise();
	// Told which way to face, it does; left to itself it faces the way the traffic goes.
	if (given ? away : !Dispatch::FacesTraffic(ahead, back)) {
		along = CVector(-along.x, -along.y, 0.0f);
		const int32 lanes = ahead;
		ahead = back;
		back = lanes;
	}
	heading = along.Heading();
	if (withTraffic != nil)
		*withTraffic = Dispatch::FacesTraffic(ahead, back);

	const float offset = Dispatch::LaneOffset(ahead, back, node.GetDividerWidth());
	pos.x += along.y * offset;   // to the right of the way the vehicle faces
	pos.y -= along.x * offset;
	return GroundAt(pos);
}

// Nothing in the way of a vehicle standing at ground: no traffic and nobody near, and nothing
// solid where its body will be.
static bool
IsClear(const CVector &ground, const CVehicle *arriving = nil)
{
	int16 found = 0;
	CEntity *hit[3]; // the arriving car, its player, and at least one real obstacle
	CWorld::FindObjectsKindaColliding(CVector(ground.x, ground.y, ground.z + 1.0f), kTrafficRadius, false,
		&found, ARRAY_SIZE(hit), hit, false, true, true, false, false);
	for (int16 i = 0; i < found; i++)
		if (!arriving || (hit[i] != arriving && !(hit[i] == FindPlayerPed() && FindPlayerVehicle() == arriving)))
			return false;
	return CWorld::TestSphereAgainstWorld(CVector(ground.x, ground.y, ground.z + kBodyRadius + kBodyLift), kBodyRadius, nil,
		true, false, false, true, true, false) == nil;
}

// In the picture and not behind a building.
bool
CDeliveryPoint::IsSeen(const CVector &ground)
{
	const CVector centre(ground.x, ground.y, ground.z + 1.0f);
	return TheCamera.IsSphereVisible(centre, 3.0f) &&
		CWorld::GetIsLineOfSightClear(TheCamera.GetPosition(), centre, true, false, false, false, false, true);
}

// The engine numbers the groups of connected road nodes when the map is loaded
// (CPathFind::CountFloodFillGroups) and never again. In Vice City the golf course, the 4x4
// track on the north beach and the stadium floor are groups of their own.
int32
CDeliveryPoint::MainNetwork(int32 *groups, int32 *nodes, int32 *landNodes)
{
	int32 sizes[256] = {};
	int32 total = 0;
	for (int32 i = 0; i < ThePaths.m_numCarPathNodes; i++) {
		const CPathNode &node = ThePaths.m_pathNodes[i];
		if (node.bWaterPath || node.numLinks == 0)
			continue;
		sizes[(uint8)node.group]++;
		total++;
	}
	const int32 main = Dispatch::LargestGroup(sizes, ARRAY_SIZE(sizes));
	if (groups != nil) {
		*groups = 0;
		for (int32 size : sizes)
			*groups += size > 0;
	}
	if (nodes != nil)
		*nodes = main >= 0 ? sizes[main] : 0;
	if (landNodes != nil)
		*landNodes = total;
	return main;
}

Dispatch::eRefusal
CDeliveryPoint::Find(DeliveryPoint &point, Dispatch::Report *report)
{
	const Dispatch::eRefusal state = PlayerState();
	if (state != Dispatch::REFUSE_NONE)
		return state;
	return FindAround(FindPlayerCoors(), Dispatch::DefaultLimits(), point, report);
}

Dispatch::eRefusal
CDeliveryPoint::FindAround(const CVector &centre, const Dispatch::Limits &limits, DeliveryPoint &point,
	Dispatch::Report *report, const CVehicle *arriving)
{
	const float feet = centre.z - 1.0f;   // a ped's or a car's centre is about a metre above the ground

	// The nodes of the road network around the centre, nearest first.
	const int32 network = MainNetwork();
	int32 offNetwork = 0;
	int32 nodes[MAX_DELIVERY_CANDIDATES];
	float nodeDist[MAX_DELIVERY_CANDIDATES];
	int32 count = 0;
	const float reach = limits.maxDist + kLaneReach;
	for (int32 i = 0; i < ThePaths.m_numCarPathNodes; i++) {
		const CPathNode &node = ThePaths.m_pathNodes[i];
		// Not on water, and not where roads meet: a car parked there stands in the junction.
		if (node.numLinks > 2 || !OpenLandNode(i))
			continue;
		const float dx = node.x / 8.0f - centre.x, dy = node.y / 8.0f - centre.y;
		const float d2 = dx * dx + dy * dy;
		if (d2 > SQR(reach) || !IsOpenRoad(i))
			continue;
		if ((uint8)node.group != network) {
			offNetwork++;
			continue;
		}
		const float d = Sqrt(d2);
		if (count == MAX_DELIVERY_CANDIDATES && d >= nodeDist[count - 1])
			continue;
		int32 at = count < MAX_DELIVERY_CANDIDATES ? count++ : count - 1;
		for (; at > 0 && nodeDist[at - 1] > d; at--) {
			nodes[at] = nodes[at - 1];
			nodeDist[at] = nodeDist[at - 1];
		}
		nodes[at] = i;
		nodeDist[at] = d;
	}

	DeliveryPoint spots[MAX_DELIVERY_CANDIDATES];
	Dispatch::Candidate candidates[MAX_DELIVERY_CANDIDATES];
	for (int32 i = 0; i < count; i++) {
		DeliveryPoint &spot = spots[i];
		const bool ground = PointAtNode(nodes[i], -1, false, centre, spot);
		candidates[i].dist = spot.dist;
		candidates[i].dz = spot.pos.z - feet;
		candidates[i].clear = ground && IsClear(spot.pos, arriving);
		candidates[i].visible = spot.visible;
	}

	Dispatch::Report local;
	const int32 best = Dispatch::Pick(candidates, count, limits, &local);
	local.offNetwork = offNetwork;
	if (report != nil)
		*report = local;
	if (best < 0)
		return Dispatch::WhyNone(local);
	point = spots[best];
	return Dispatch::REFUSE_NONE;
}

bool
CDeliveryPoint::PointAtNode(int32 node, int32 neighbour, bool away, const CVector &centre, DeliveryPoint &point,
	bool *withTraffic)
{
	if (withTraffic)
		*withTraffic = false;
	if (!IsOpenRoad(node))
		return false;
	const bool ground = SpotAtNode(node, neighbour, away, point.pos, point.heading, withTraffic);
	point.dist = (point.pos - centre).Magnitude2D();
	point.visible = IsSeen(point.pos);
	point.node = node;
	return ground;
}

bool
CDeliveryPoint::IsUsable(const DeliveryPoint &point)
{
	CVector pos = point.pos;
	return IsOpenRoad(point.node) && GroundAt(pos) && IsClear(pos);
}

wchar *
CDeliveryPoint::RefusalText(Dispatch::eRefusal why)
{
	switch (why) {
	case Dispatch::REFUSE_INDOORS: return CForkText::Get("dispatch.refuse.indoors");
	case Dispatch::REFUSE_WATER: return CForkText::Get("dispatch.refuse.water");
	case Dispatch::REFUSE_FLYING: return CForkText::Get("dispatch.refuse.flying");
	case Dispatch::REFUSE_CARRIER: return CForkText::Get("dispatch.refuse.carrier");
	case Dispatch::REFUSE_NO_ROAD: return CForkText::Get("dispatch.refuse.no_road");
	case Dispatch::REFUSE_BLOCKED: return CForkText::Get("dispatch.refuse.blocked");
	case Dispatch::REFUSE_NOT_READY: return CForkText::Get("dispatch.refuse.not_ready");
	default: return CForkText::Get("dispatch.refuse.busy");
	}
}

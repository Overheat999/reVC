#pragma once

// Where a vehicle can be brought to the player: the rules of DeliveryPoint.h, which
// GroundUnitMgr.h delivers by. Free of engine types, so that checks/ForkChecks.cpp runs the same code.
//
// The engine side finds the road nodes around the player, or around the point a vehicle is
// sent to, and says of each how far it is, how much higher or lower, whether there is room and
// whether the camera sees it. These rules say which of them takes the vehicle, or why none does.

namespace Dispatch {

// Why nothing can be delivered. The first group is about the player, the second about the roads.
enum eRefusal
{
	REFUSE_NONE,
	REFUSE_BUSY,        // a cutscene, a replay, wasted or busted, a remote-controlled car
	REFUSE_INDOORS,
	REFUSE_WATER,       // in the water or in a boat
	REFUSE_FLYING,
	REFUSE_CARRIER,     // on the aircraft carrier
	REFUSE_NO_ROAD,     // no road near enough on the player's level
	REFUSE_BLOCKED,     // roads there are, but no room on them
	REFUSE_NOT_READY,   // nothing to do with the place: no free unit, no room in the pools, no model
	NUM_REFUSALS
};

struct Limits
{
	float nearDist;     // up to here from the player the vehicle comes to the player
	float maxDist;      // up to here it waits at the roadside. Equal to nearDist: there is no such tier
	float minDist;      // and not closer than this
	// A road counts as on the player's level when it is no more than levelBase higher or lower,
	// and levelSlope more for every metre it is farther away than levelFrom: a bridge overhead
	// is another level, a road down the hill is not.
	float levelBase;
	float levelFrom;
	float levelSlope;
	bool preferUnseen;  // pick out-of-view spots before nearer seen ones (for instant placement)
};

// Numbers to tune in the game. Read against the map: where two roads cross on different levels
// they are 12 m or more apart, and from the airport hangar the nearest road is 107 m away and
// 8 m lower. The roadside tier is switched off for now (maxDist = nearDist): a vehicle that far
// away is only found with a radar blip.
inline Limits
DefaultLimits(void)
{
	Limits l = { 50.0f, 50.0f, 8.0f, 10.0f, 30.0f, 0.1f, true };
	return l;
}

// For a vehicle that is sent back towards a point, to drive on from there (Drive::LeashStep):
// any road within reach will do, on whatever level, seen or not. Nobody has to find the
// vehicle where it gets to.
inline Limits
ReturnLimits(float reach)
{
	Limits l = DefaultLimits();
	l.nearDist = l.maxDist = reach;
	l.levelBase = 1.0e6f;
	l.preferUnseen = false;
	return l;
}

enum eTier
{
	TIER_NONE,       // too far from any road
	TIER_NEAR,
	TIER_ROADSIDE,
};

inline eTier
TierOf(float dist, const Limits &l)
{
	return dist <= l.nearDist ? TIER_NEAR : dist <= l.maxDist ? TIER_ROADSIDE : TIER_NONE;
}

// dz: how much higher (or, below 0, lower) than the ground under the player.
inline bool
SameLevel(float dist, float dz, const Limits &l)
{
	const float allowed = l.levelBase + (dist > l.levelFrom ? (dist - l.levelFrom) * l.levelSlope : 0.0f);
	return (dz < 0.0f ? -dz : dz) <= allowed;
}

inline bool
CanReusePlace(eRefusal why, float dist, float dz)
{
	const Limits l = DefaultLimits();
	return (why == REFUSE_NO_ROAD || why == REFUSE_BLOCKED) && dist >= l.minDist &&
		TierOf(dist, l) != TIER_NONE && SameLevel(dist, dz, l);
}

// For an actual meeting, allow a slope but not a different floor directly overhead.
inline bool
CanMeet(float dist, float dz)
{
	Limits l = DefaultLimits();
	l.levelBase = 2.5f;
	return SameLevel(dist, dz, l);
}

// A spot on a road where the vehicle could stand.
struct Candidate
{
	float dist;      // from the player, on the map
	float dz;        // its ground against the ground under the player
	bool clear;      // there is ground and nothing stands in the way
	bool visible;    // the camera sees it
};

// What became of the candidates; every one is counted once, under the first rule it fails.
// offNetwork is the caller's: road nodes in reach that never became candidates because they
// are not of the road network (LargestGroup).
struct Report
{
	int32 total;
	int32 tooFar;
	int32 otherLevel;
	int32 tooClose;
	int32 blocked;
	int32 usable;
	int32 unseen;    // of the usable ones
	int32 offNetwork;
};

// The candidate that takes the vehicle: when l.preferUnseen is set, one the camera does not
// see before one it sees; otherwise simply the nearest. -1 when none will do. report may be nil.
inline int32
Pick(const Candidate *c, int32 n, const Limits &l, Report *report)
{
	Report r = { n, 0, 0, 0, 0, 0, 0, 0 };
	int32 best = -1;
	for (int32 i = 0; i < n; i++) {
		if (TierOf(c[i].dist, l) == TIER_NONE) {
			r.tooFar++;
		} else if (!SameLevel(c[i].dist, c[i].dz, l)) {
			r.otherLevel++;
		} else if (c[i].dist < l.minDist) {
			r.tooClose++;
		} else if (!c[i].clear) {
			r.blocked++;
		} else {
			r.usable++;
			if (!c[i].visible)
				r.unseen++;
			if (best < 0 || (l.preferUnseen && c[i].visible != c[best].visible ? !c[i].visible : c[i].dist < c[best].dist))
				best = i;
		}
	}
	if (report != nil)
		*report = r;
	return best;
}

// Why Pick found nothing.
inline eRefusal
WhyNone(const Report &r)
{
	return r.tooClose + r.blocked > 0 ? REFUSE_BLOCKED : REFUSE_NO_ROAD;
}

// The road nodes come in groups that are connected within themselves; sizes[g] is how many
// nodes group g has. The road network is the group with the most nodes, of equals the first.
// The others are places no road leads to: a car put there could not be driven out, and none
// could have come. -1 when there is no node at all.
inline int32
LargestGroup(const int32 *sizes, int32 n)
{
	int32 best = -1;
	for (int32 g = 0; g < n; g++)
		if (sizes[g] > 0 && (best < 0 || sizes[g] > sizes[best]))
			best = g;
	return best;
}

// A vehicle at a road node faces along the road. ahead and back are the road's lanes in the
// direction it faces and in the other one. Does it face the way the traffic goes? Not on a
// one-way road that runs the other way.
inline bool
FacesTraffic(int32 ahead, int32 back)
{
	return ahead > 0 || back <= 0;
}

// How far to the right of the node that vehicle stands: in the middle of the outermost lane
// of its direction. halfMedian is half the strip between the two directions. A one-way road
// is laid out around its node.
inline float
LaneOffset(int32 ahead, int32 back, float halfMedian)
{
	const float lane = 5.0f;   // LANE_WIDTH of PathFind.h
	if (ahead <= 0 || back <= 0) {
		const int32 lanes = (ahead > 0 ? ahead : 0) + (back > 0 ? back : 0);
		return lanes > 1 ? (lanes - 1) * 0.5f * lane : 0.0f;
	}
	return halfMedian + (ahead - 0.5f) * lane;
}

} // namespace Dispatch

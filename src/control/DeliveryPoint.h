#ifndef __GTA_DELIVERYPOINT_H__
#define __GTA_DELIVERYPOINT_H__

#include "DeliveryRules.h"

class CVehicle;

// A place on a road near the player, or near any point, where a vehicle can be put: the
// engine side of DeliveryRules.h. It reads the road nodes, the ground, what stands around and
// the camera; which place is taken is decided by the rules.
struct DeliveryPoint
{
	CVector pos;       // on the ground, in the lane the vehicle stands in
	float heading;     // along the road, in radians
	float dist;        // from the player, or from the point it was looked for around, on the map
	bool visible;      // the camera sees it
	int32 node;        // the road node it is at
};

class CDeliveryPoint
{
public:
	static bool ServicesPaused(void);
	static bool IsOpenRoad(int32 node);

	// Is the player somewhere a vehicle can be brought to at all? REFUSE_NONE, or one of the
	// reasons that are about the player.
	static Dispatch::eRefusal PlayerState(void);

	// The place for a vehicle now, near the player. REFUSE_NONE and point, or the reason there
	// is none. report (may be nil) is filled in whenever the roads were looked at.
	static Dispatch::eRefusal Find(DeliveryPoint &point, Dispatch::Report *report = nil);

	// The same near any point, which is about a metre above the ground as a ped's centre is.
	// Says nothing about the player: only the reasons that are about the roads.
	static Dispatch::eRefusal FindAround(const CVector &centre, const Dispatch::Limits &limits, DeliveryPoint &point,
		Dispatch::Report *report = nil, const CVehicle *arriving = nil);

	// The place at a road node for a vehicle that faces the node's neighbour, or with away the
	// other way, as one that has come from there. neighbour -1: along the first open link,
	// the way its traffic goes. False for a closed road or missing ground. An open road
	// still gives a rough lane position when its ground is not loaded.
	// withTraffic (may be nil): does the vehicle face the way the traffic of its road goes?
	static bool PointAtNode(int32 node, int32 neighbour, bool away, const CVector &centre, DeliveryPoint &point,
		bool *withTraffic = nil);

	// The group (CPathNode::group, as a uint8) of the road network vehicles are delivered on;
	// -1 when the map has no roads. For the log, each may be nil: how many groups of road nodes
	// on land there are, how many nodes the network has, how many there are in all.
	static int32 MainNetwork(int32 *groups = nil, int32 *nodes = nil, int32 *landNodes = nil);

	// Is a point found earlier still good: road open, ground under it, nothing in the way?
	static bool IsUsable(const DeliveryPoint &point);

	// Is a point on the ground in the picture and not behind a building?
	static bool IsSeen(const CVector &ground);

	// The reason in words for the player, from data/text.ini; short enough for the phone's footer.
	static wchar *RefusalText(Dispatch::eRefusal why);
};

#endif // __GTA_DELIVERYPOINT_H__

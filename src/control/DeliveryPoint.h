#ifndef __GTA_DELIVERYPOINT_H__
#define __GTA_DELIVERYPOINT_H__

#include "DeliveryRules.h"

// A place on a road near the player where a vehicle can be put: the engine side of
// DeliveryRules.h. It reads the road nodes, the ground, what stands around and the camera;
// which place is taken is decided by the rules.
struct DeliveryPoint
{
	CVector pos;       // on the ground, in the lane the vehicle stands in
	float heading;     // along the road, in radians
	float dist;        // from the player, on the map
	bool visible;      // the camera sees it
};

class CDeliveryPoint
{
public:
	// Is the player somewhere a vehicle can be brought to at all? REFUSE_NONE, or one of the
	// reasons that are about the player.
	static Dispatch::eRefusal PlayerState(void);

	// The place for a vehicle now. REFUSE_NONE and point, or the reason there is none.
	// report (may be nil) is filled in whenever the roads were looked at.
	static Dispatch::eRefusal Find(DeliveryPoint &point, Dispatch::Report *report = nil);

	// The group (CPathNode::group, as a uint8) of the road network vehicles are delivered on;
	// -1 when the map has no roads. For the log, each may be nil: how many groups of road nodes
	// on land there are, how many nodes the network has, how many there are in all.
	static int32 MainNetwork(int32 *groups = nil, int32 *nodes = nil, int32 *landNodes = nil);

	// Is a point found earlier still good: ground under it, nothing in the way?
	static bool IsUsable(const DeliveryPoint &point);

	// The reason in words for the player, from data/text.ini; short enough for the phone's footer.
	static wchar *RefusalText(Dispatch::eRefusal why);
};

#endif // __GTA_DELIVERYPOINT_H__

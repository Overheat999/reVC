#pragma once

// The arithmetic of interaction points (InteractPoints.h). Free of engine types, so that
// checks/ForkChecks.cpp runs the same code.
namespace InteractRules {

// dx, dy, dz lead from the point to the player.

// At the point: closer than radius on the ground and than height above or below.
inline bool
At(float dx, float dy, float dz, float radius, float height)
{
	return dx * dx + dy * dy < radius * radius && (dz < 0.0f ? -dz : dz) < height;
}

// Out of the point again: farther than leaveRadius on the ground, at any height.
inline bool
Left(float dx, float dy, float leaveRadius)
{
	return dx * dx + dy * dy > leaveRadius * leaveRadius;
}

// A point is no longer where its ring lies: the ring is to go to it. Up to a centimetre the
// ring stays, so that a parked vehicle that trembles does not have the ground looked up
// again every frame. dx, dy lead from the ring to the point.
inline bool
Moved(float dx, float dy)
{
	return dx * dx + dy * dy > 0.01f * 0.01f;
}

// A point that acts by being walked into. True once, when the player is at it and ready
// holds; mustLeave then keeps it quiet until the player has left it. A player who is at
// the point while ready does not hold sets it off the moment ready does.
inline bool
WalkedInto(bool at, bool left, bool ready, bool &mustLeave)
{
	if (mustLeave) {
		if (left)
			mustLeave = false;
		return false;
	}
	if (!at || !ready)
		return false;
	mustLeave = true;
	return true;
}

} // namespace InteractRules

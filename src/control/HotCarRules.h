#pragma once

// The hot car: the rules of HotCar.h. Free of engine types, so that checks/ForkChecks.cpp
// runs the same code.
//
// A buyer wants a certain car. One of them drives round near the player (the offer). When
// the player sits at its wheel the task starts: bring it to the buyer in time, and the less
// it has suffered on the way the more it pays. These rules say which car, how long, how much,
// and what ends offer and task.

namespace HotCar {

enum { NUM_TIERS = 3 };   // of data/car_values.ini: low, mid, high

// Numbers to tune in the game.
struct Numbers
{
	int32 tierWeight[NUM_TIERS];   // how often a car of each tier is the one wanted
	float offerMs;        // the offer stands this long from the moment the car is on the road
	float offerRange;     // and until the player is this far from the car
	float leash;          // the car cruises within this of the player
	int32 wanted;         // stars for taking the car, when the player has fewer
	float dropMin;        // the buyer is this far from where the car was taken, at least
	float dropMax;        // and at most
	float dropWiderMin;   // when there is no place in that ring: in this one
	float dropWiderMax;
	float maxDetour;      // the way by road against the straight line, at most
	float baseMs;         // the time for the way: this,
	float metresPerSec;   // and the way by road at this speed
	float fullHealth;     // a car in this state pays its whole value
	float lowHealth;      // one in this state, or worse, its least
	float leastShare;     // of the value
	int32 roundTo;        // the pay is a multiple of this
	float awayMs;         // out of the car for longer than this, the player has given it up
	float awayDist;       // or farther from it than this
	float stopSpeed;      // in the ring and slower than this (m/s), the car is delivered
	float exitMs;         // the player is given this long to get out by himself being told to
	float buyerNear;      // the buyer is put at the roadside when the car is this near
	float handoverMs;     // and has this long to sit at the wheel once the player is out
};

inline Numbers
DefaultNumbers(void)
{
	Numbers n = {
		{ 50, 35, 15 },
		120000.0f, 400.0f, 100.0f, 2,
		800.0f, 1500.0f, 500.0f, 2000.0f, 3.0f,
		60000.0f, 8.0f,
		1000.0f, 250.0f, 0.2f, 10,
		30000.0f, 50.0f,
		2.0f, 5000.0f,
		100.0f, 15000.0f
	};
	return n;
}

// ---- which car -----------------------------------------------------------------------

// The tier of the car that is wanted: by weight, among the tiers that have a car.
// counts: how many cars each tier has. roll: 0 to 1. -1 when no tier has one.
inline int32
PickTier(const int32 *counts, float roll, const Numbers &n)
{
	int32 total = 0;
	for (int32 t = 0; t < NUM_TIERS; t++)
		if (counts[t] > 0 && n.tierWeight[t] > 0)
			total += n.tierWeight[t];
	if (total == 0)
		return -1;
	float at = roll * (float)total;
	int32 last = -1;
	for (int32 t = 0; t < NUM_TIERS; t++) {
		if (counts[t] <= 0 || n.tierWeight[t] <= 0)
			continue;
		last = t;
		if (at < (float)n.tierWeight[t])
			return t;
		at -= (float)n.tierWeight[t];
	}
	return last;
}

// One of count things. roll: 0 to 1.
inline int32
PickOf(int32 count, float roll)
{
	if (count <= 0)
		return -1;
	const int32 i = (int32)(roll * (float)count);
	return i < 0 ? 0 : i >= count ? count - 1 : i;
}

// ---- the offer -----------------------------------------------------------------------

// leftMs: what is left of Numbers::offerMs. dist: from the player to the car. gettingIn: he
// is at its door or on his way into the seat; an offer is not taken back under his hands.
inline bool
OfferOver(float leftMs, float dist, bool gettingIn, const Numbers &n)
{
	return !gettingIn && (leftMs <= 0.0f || dist > n.offerRange);
}

// ---- where to ------------------------------------------------------------------------

// dist: from where the car was taken, on the map. wider: the second try.
inline bool
InDropRing(float dist, bool wider, const Numbers &n)
{
	return wider ? dist >= n.dropWiderMin && dist <= n.dropWiderMax : dist >= n.dropMin && dist <= n.dropMax;
}

// route: the way there by road, 0 or less when there is none.
inline bool
RouteOk(float route, float dist, const Numbers &n)
{
	return route > 0.0f && route <= dist * n.maxDetour;
}

inline float
TimeLimitMs(float route, const Numbers &n)
{
	return n.baseMs + route / n.metresPerSec * 1000.0f;
}

// ---- what it pays --------------------------------------------------------------------

// worst: the lowest health the car has had since it was taken. Having it mended on the way
// does not bring the pay back.
inline int32
Payout(int32 value, float worst, const Numbers &n)
{
	float share = (worst - n.lowHealth) / (n.fullHealth - n.lowHealth);
	if (share < 0.0f)
		share = 0.0f;
	if (share > 1.0f)
		share = 1.0f;
	const float pay = (float)value * (n.leastShare + (1.0f - n.leastShare) * share);
	const int32 rounded = (int32)(pay / (float)n.roundTo + 0.5f) * n.roundTo;
	return rounded > value ? value : rounded;
}

// ---- the task ------------------------------------------------------------------------

// The player is not in the car. awayMs: for how long. dist: from him to it.
inline bool
GivenUp(float awayMs, float dist, const Numbers &n)
{
	return awayMs > n.awayMs || dist > n.awayDist;
}

// In the ring. speed: of the car, m/s.
inline bool
Delivered(bool inRing, bool atWheel, float speed, const Numbers &n)
{
	return inRing && atWheel && speed <= n.stopSpeed;
}

// The player has been told to get out; his controls are held meanwhile.
enum eExit
{
	EXIT_WAIT,
	EXIT_DONE,        // he is out: the car changes hands
	EXIT_GIVE_BACK,   // he did not get out in time: his controls back, and he is asked to get out himself
};

inline eExit
ExitStep(bool out, float ms, const Numbers &n)
{
	return out ? EXIT_DONE : ms > n.exitMs ? EXIT_GIVE_BACK : EXIT_WAIT;
}

// A kill can be reported before the next update, even if the body is gone by then.
enum eBuyer
{
	BUYER_MISSING,
	BUYER_READY,
	BUYER_DEAD,
};

inline eBuyer
BuyerState(bool killed, bool present, bool dying, float health)
{
	if (killed || (present && (dying || health <= 0.0f)))
		return BUYER_DEAD;
	return present ? BUYER_READY : BUYER_MISSING;
}

// The car is paid for and the buyer is to drive it off.
enum eHandover
{
	HANDOVER_WAIT,
	HANDOVER_DRIVE_OFF,     // he sits at the wheel: car and buyer become traffic
	HANDOVER_LEAVE_LOCKED,  // he is gone or did not get in: the car stays where it is, locked to the player
};

inline eHandover
HandoverStep(eBuyer buyer, bool atWheel, float ms, const Numbers &n)
{
	if (buyer == BUYER_DEAD)
		return HANDOVER_LEAVE_LOCKED;
	if (buyer == BUYER_READY && atWheel)
		return HANDOVER_DRIVE_OFF;
	return ms > n.handoverMs ? HANDOVER_LEAVE_LOCKED : HANDOVER_WAIT;
}

} // namespace HotCar

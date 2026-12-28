#pragma once

// Driving a ground unit to its place: the rules of GroundDrive.h, which GroundUnitMgr.h drives
// by. Free of engine types, so that checks/ForkChecks.cpp runs the same code.
//
// The engine's autopilot steers. These rules say where the vehicle enters the world, how fast
// it comes in, when it counts as stuck and what is done then, and what ends the unit.

namespace Drive {

// ---- how a unit drives ---------------------------------------------------------------

struct WatchLimits
{
	float windowMs;     // this long without getting on is one strike
	float gain;         // getting on: this many metres from where it was
	float totalMs;      // on the way at most, whatever happens
	int32 strikes;      // at this many strikes in a row it gives up
};

struct Profile
{
	int32 speed;        // the autopilot's cruise speed on the road
	bool lawful;        // waits at lights and behind traffic; otherwise goes round traffic and through lights
	bool locked;        // nobody gets in
	bool remote;        // an experiment of the debug menu: enters far away, where the map may not be loaded
	float range;        // the player farther than this from the vehicle: the unit is dropped. 0: never
	WatchLimits watch;
};

// Numbers to tune in the game. A lawful driver stands at a red light behind other cars, where
// nobody tells him that he is held up: his window is longer than a light is red.
inline Profile
DefaultProfile(bool lawful)
{
	Profile p;
	p.speed = lawful ? 12 : 18;
	p.lawful = lawful;
	p.locked = true;
	p.remote = false;
	p.range = 300.0f;
	p.watch.windowMs = lawful ? 20000.0f : 8000.0f;
	p.watch.gain = 5.0f;
	p.watch.totalMs = lawful ? 150000.0f : 90000.0f;
	p.watch.strikes = 3;
	return p;
}

// The cruise speed this far from the place, once the autopilot has left the road and heads
// straight for it (20 m before it). The autopilot holds its speed until 3 m before the point
// and then stands on the brake, so the last stretch is driven slowly.
inline int32
ApproachSpeed(int32 speed, float dist)
{
	const float slowFrom = 25.0f, slowAt = 10.0f;
	const int32 slow = 7;
	if (speed <= slow || dist >= slowFrom)
		return speed;
	if (dist <= slowAt)
		return slow;
	return slow + (int32)((speed - slow) * (dist - slowAt) / (slowFrom - slowAt));
}

// The autopilot has ended its drive: is that at the place? It ends within 3 m and the vehicle
// rolls on a little.
inline bool
IsAtPlace(float dist)
{
	return dist <= 12.0f;
}

// ---- where the vehicle enters the world ----------------------------------------------

struct EntryLimits
{
	float minDist;         // from the place it drives to, on the map
	float maxDist;
	float minFromPlayer;
	float maxFromPlayer;   // 0: as far as it likes. Set to Profile::range: beyond it the unit would be dropped at once
	float maxDetour;       // the way by road against the straight line
	float maxRoute;        // and the way by road at most, in metres
	bool needCollision;    // only where the map's collision is loaded: elsewhere a car has no ground
};

inline EntryLimits
DefaultEntryLimits(void)
{
	EntryLimits l = { 80.0f, 160.0f, 80.0f, 0.0f, 2.5f, 400.0f, true };
	return l;
}

// For Profile::remote.
inline EntryLimits
RemoteEntryLimits(void)
{
	EntryLimits l = { 900.0f, 1100.0f, 80.0f, 0.0f, 2.5f, 2750.0f, false };
	return l;
}

// A road node where the vehicle could enter.
struct Entry
{
	float dist;          // from the place, on the map
	float fromPlayer;
	bool loaded;         // the map's collision is in memory there
	bool visible;        // the camera sees it
};

// What became of the candidates; every one is counted once, under the first rule it fails.
// The last three are the caller's: of the usable ones, in their order, how many were tried,
// how many of those had no way to the place or too long a one, how many had no room.
struct EntryReport
{
	int32 total;
	int32 outOfRing;
	int32 nearPlayer;
	int32 farFromPlayer;
	int32 notLoaded;
	int32 usable;
	int32 unseen;        // of the usable ones
	int32 tried;
	int32 noRoute;
	int32 blocked;
};

// Is a the better entry? One the camera does not see before one it sees. Unseen: the nearest
// to the place, it has the shortest way. Seen: the farthest from the player, it shows least.
inline bool
EntryBefore(const Entry &a, const Entry &b)
{
	if (a.visible != b.visible)
		return !a.visible;
	return a.visible ? a.fromPlayer > b.fromPlayer : a.dist < b.dist;
}

// order gets the usable candidates, the best first, at most maxOrder of them; of equals the
// earlier one first. Returns how many. report may be nil.
inline int32
RankEntries(const Entry *e, int32 n, const EntryLimits &l, int32 *order, int32 maxOrder, EntryReport *report)
{
	EntryReport r = { n, 0, 0, 0, 0, 0, 0, 0, 0, 0 };
	int32 count = 0;
	for (int32 i = 0; i < n; i++) {
		if (e[i].dist < l.minDist || e[i].dist > l.maxDist) {
			r.outOfRing++;
		} else if (e[i].fromPlayer < l.minFromPlayer) {
			r.nearPlayer++;
		} else if (l.maxFromPlayer > 0.0f && e[i].fromPlayer > l.maxFromPlayer) {
			r.farFromPlayer++;
		} else if (l.needCollision && !e[i].loaded) {
			r.notLoaded++;
		} else {
			r.usable++;
			if (!e[i].visible)
				r.unseen++;
			if (count == maxOrder && (count == 0 || !EntryBefore(e[i], e[order[count - 1]])))
				continue;
			int32 at = count < maxOrder ? count++ : count - 1;
			for (; at > 0 && EntryBefore(e[i], e[order[at - 1]]); at--)
				order[at] = order[at - 1];
			order[at] = i;
		}
	}
	if (report != nil)
		*report = r;
	return count;
}

// route: the way by road from an entry to the place, in metres; dist: the straight line.
// A place across the water is near and a long way round.
inline bool
RouteOk(float route, float dist, const EntryLimits &l)
{
	return route > 0.0f && route <= l.maxRoute && route <= dist * l.maxDetour;
}

// ---- on the way ----------------------------------------------------------------------

// What is done about a vehicle that does not get on.
enum eStep
{
	STEP_NONE,
	STEP_REJOIN,      // the order is given again from where the vehicle stands
	STEP_RELOCATE,    // it is put at a new entry and sets out again
	STEP_GIVE_UP,
};

struct Watch
{
	float x, y;         // where the vehicle was when it last got on
	float stillMs;      // since then, time held up at a light or a bridge not counted
	float totalMs;      // on the way in all
	int32 strikes;      // windows in a row without getting on
};

inline void
StartWatch(Watch &w, float x, float y)
{
	w.x = x;
	w.y = y;
	w.stillMs = 0.0f;
	w.totalMs = 0.0f;
	w.strikes = 0;
}

// The vehicle was put somewhere else: that is no getting on, the strikes stay.
inline void
Relocated(Watch &w, float x, float y)
{
	w.x = x;
	w.y = y;
	w.stillMs = 0.0f;
}

// Called every frame of a vehicle on its way. held: a red light or a raised bridge stops it.
// The first strike gives the order again, the second puts the vehicle at a new entry, the
// last gives up.
inline eStep
Step(Watch &w, float x, float y, float stepMs, bool held, const WatchLimits &l)
{
	w.totalMs += stepMs;
	if (w.totalMs > l.totalMs)
		return STEP_GIVE_UP;
	const float dx = x - w.x, dy = y - w.y;
	if (dx * dx + dy * dy >= l.gain * l.gain) {
		w.x = x;
		w.y = y;
		w.stillMs = 0.0f;
		w.strikes = 0;
		return STEP_NONE;
	}
	if (held)
		return STEP_NONE;
	w.stillMs += stepMs;
	if (w.stillMs < l.windowMs)
		return STEP_NONE;
	w.stillMs = 0.0f;
	w.strikes++;
	if (w.strikes >= l.strikes)
		return STEP_GIVE_UP;
	return w.strikes == 2 ? STEP_RELOCATE : STEP_REJOIN;
}

// A vehicle the player would see jump is never put elsewhere: it gets the order again.
inline eStep
IfWatched(eStep step, bool watched)
{
	return step == STEP_RELOCATE && watched ? STEP_REJOIN : step;
}

// ---- what ends a unit that has a vehicle ---------------------------------------------

struct Health
{
	bool gone;          // the vehicle is no longer in the world
	bool wrecked;
	bool driverLost;    // dead, or not in his seat
	bool outOfRange;    // the player is farther away than Profile::range, or the map is not loaded where the vehicle is
};

enum eEnd
{
	END_NONE,
	END_DESTROYED,
	END_CREW_LOST,
	END_OUT_OF_RANGE,
};

// The first that holds, in this order: a wrecked vehicle's driver is dead too, and that is
// not the news.
inline eEnd
WhyOver(const Health &h)
{
	return h.gone || h.wrecked ? END_DESTROYED : h.driverLost ? END_CREW_LOST : h.outOfRange ? END_OUT_OF_RANGE : END_NONE;
}

} // namespace Drive

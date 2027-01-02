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

inline bool
IsStationary(float speedMps)
{
	return speedMps <= 0.5f;   // the autopilot's 0.01 game speed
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

// ---- cruising ------------------------------------------------------------------------

// A unit that cruises drives round the roads as traffic does, wherever they take it. A leash
// keeps it near a centre: farther from it than the radius, the unit is sent back to a place
// near the centre, and cruises on once it is well inside again.

const float kLeashMinRadius = 80.0f;    // less, and it would be turned round at every corner
const float kLeashInner = 0.6f;         // of the radius: this near the centre a unit on its way back cruises on,
                                        // and no farther from the centre is the place it is sent back to
const float kLeashStale = 0.5f;         // of the radius: the centre has gone this far since the unit was sent back
const float kLeashOfRange = 0.75f;      // of Profile::range: a leash round the player is no longer than that
const float kLeashRetryMs = 3000.0f;    // sent back, or with no place to be sent to: not again before this is over
const float kRoundDist = 25.0f;         // going round what was in its way has taken it this far: its own style again

// The radius a unit is held to. aroundPlayer: the centre is the player, and Profile::range
// ends the unit that far from him; the leash turns it round well before that.
inline float
LeashRadius(float radius, float range, bool aroundPlayer)
{
	if (aroundPlayer && range > 0.0f && radius > range * kLeashOfRange)
		radius = range * kLeashOfRange;
	return radius < kLeashMinRadius ? kLeashMinRadius : radius;
}

// How far from the centre the place may be that a unit is sent back to.
inline float
LeashReach(float radius)
{
	return radius * kLeashInner;
}

enum eLeash
{
	LEASH_KEEP,        // goes on as it does
	LEASH_SEND_BACK,   // to a place near the centre
	LEASH_CRUISE_ON,   // on its way back: cruises again
};

// Every frame of a unit that cruises. returning: it is on its way back. dist: from the
// centre, on the map. arrived: the drive back has ended. moved: how far the centre has gone
// since the unit was sent back. waitMs: what is left of kLeashRetryMs.
inline eLeash
LeashStep(bool returning, float dist, float radius, bool arrived, float moved, float waitMs)
{
	if (!returning)
		return dist > radius && waitMs <= 0.0f ? LEASH_SEND_BACK : LEASH_KEEP;
	if (dist <= LeashReach(radius))
		return LEASH_CRUISE_ON;
	// The drive back is over and the centre has gone on meanwhile: inside the leash that will do.
	if (arrived)
		return dist > radius ? LEASH_SEND_BACK : LEASH_CRUISE_ON;
	return moved > radius * kLeashStale && waitMs <= 0.0f ? LEASH_SEND_BACK : LEASH_KEEP;
}

// It should be sent back and there is no place near the centre. Cruising it cruises on; on
// its way back it keeps going where it was sent before, or cruises once that drive is over.
inline eLeash
LeashRefused(bool returning, bool arrived)
{
	return returning && arrived ? LEASH_CRUISE_ON : LEASH_KEEP;
}

// On its way back the watchdog has something to say (Step). Inside its leash the unit need
// not get to the place: it cruises on instead.
inline bool
ReturnWillDo(float dist, float radius)
{
	return dist <= radius;
}

const int32 kCruiseStrikes = 4;         // windows in a row without getting on: the last one ends a unit that cruises
const float kBackUpMs = 1500.0f;        // how long it backs up before it goes round

// Cruising has no end of its own: standing still counts against the unit, the time on the
// way does not. It is given one window more than a unit on its way to a place (CruiseStep).
inline WatchLimits
CruiseWatch(WatchLimits l)
{
	l.totalMs = 3.0e38f;
	l.strikes = kCruiseStrikes;
	return l;
}

// A unit that cruises gets somewhere. A car that goes to and fro on the spot gets on as
// CruiseWatch sees it; this watch asks for 30 m within a minute, and gives up the second time.
inline WatchLimits
RoamWatch(WatchLimits l)
{
	l.windowMs = 60000.0f;
	l.gain = 30.0f;
	l.totalMs = 3.0e38f;
	l.strikes = 2;
	return l;
}

// What is done about a unit that cruises and does not get on.
enum eCruiseStep
{
	CRUISE_NONE,
	CRUISE_GO_ROUND,   // joins the roads again and goes round the traffic, whatever its profile says
	CRUISE_BACK_UP,    // backs up first, then the same
	CRUISE_MOVE,       // is put on a road near its centre, out of sight, and drives in from there
	CRUISE_GIVE_UP,
};

// spot: what the watch for standing still says (CruiseWatch), and strikes how many windows in
// a row that makes; roam: what the watch for getting somewhere says (RoamWatch). Standing
// still it goes round what is in its way, then backs up and goes round, then is put
// elsewhere, and the fourth window ends it. Going to and fro it goes round.
inline eCruiseStep
CruiseStep(eStep spot, int32 strikes, eStep roam)
{
	if (spot == STEP_GIVE_UP || roam == STEP_GIVE_UP)
		return CRUISE_GIVE_UP;
	if (spot != STEP_NONE)
		return strikes <= 1 ? CRUISE_GO_ROUND : strikes == 2 ? CRUISE_BACK_UP : CRUISE_MOVE;
	return roam != STEP_NONE ? CRUISE_GO_ROUND : CRUISE_NONE;
}

// A unit that cannot be put elsewhere, because the player would see it jump or because there
// is no road out of sight to put it on, backs up once more instead.
inline eCruiseStep
CruiseIfWatched(eCruiseStep step, bool watched)
{
	return step == CRUISE_MOVE && watched ? CRUISE_BACK_UP : step;
}

// A unit that goes round the traffic though its profile says otherwise: by CruiseStep, or
// because the engine has a cruising car that stands too long do so. moved: how far that has
// taken it. Far enough, and it drives in its profile's style again.
inline bool
RoundIsOver(float moved)
{
	return moved >= kRoundDist;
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

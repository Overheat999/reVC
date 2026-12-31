#pragma once

// Random events: the rules of RandomEventMgr.h. Free of engine types, so that
// checks/ForkChecks.cpp runs the same code.
//
// An event is first an offer: something in the world the player may take up or leave alone.
// An offer holds nothing of the player's; he can save and start a mission of the script while
// it stands. When he takes it up, it becomes a task (TaskMgr.h), and from then on it is the
// task manager's. These rules say when an offer is made, which, and when it is taken back.

namespace RandEvent {

// Numbers to tune in the game.
struct Numbers
{
	float minGapMs;    // from the end of one event to the next offer, at least
	float maxGapMs;    // and at most
	float retryMs;     // an offer that was due and could not be made is tried again after this
	int32 maxWanted;   // with more stars than this no offer is made
};

inline Numbers
DefaultNumbers(void)
{
	Numbers n = { 8.0f * 60000.0f, 15.0f * 60000.0f, 10000.0f, 1 };
	return n;
}

// The world as an event sees it.
struct World
{
	bool playing;     // the player is alive, not arrested, and no replay runs
	bool slotFree;    // nothing has the player: no mission, cutscene, rampage or activity of the fork
	int32 wanted;
	bool indoors;
	bool offRoad;     // in an aircraft, in a boat or in the water
};

// Does the time to the next offer run? Only in free roam.
inline bool
ClockRuns(const World &w)
{
	return w.playing && w.slotFree;
}

// May an offer be made now? The clock has run out by then.
inline bool
MayOffer(const World &w, const Numbers &n)
{
	return ClockRuns(w) && w.wanted <= n.maxWanted && !w.indoors && !w.offRoad;
}

// An offer stands. Is it taken back? What keeps a new offer away does not take a standing
// one back, except that something else has the player now.
inline bool
MustWithdraw(const World &w)
{
	return !ClockRuns(w);
}

// roll: 0 to 1.
inline float
Gap(const Numbers &n, float roll)
{
	if (roll < 0.0f)
		roll = 0.0f;
	if (roll > 1.0f)
		roll = 1.0f;
	return n.minGapMs + (n.maxGapMs - n.minGapMs) * roll;
}

// Which of the events is offered: by weight, among those that want to be. -1 when none does.
inline int32
Pick(const int32 *weights, const bool *willing, int32 count, float roll)
{
	int32 total = 0;
	for (int32 i = 0; i < count; i++)
		if (willing[i] && weights[i] > 0)
			total += weights[i];
	if (total == 0)
		return -1;
	float at = roll * (float)total;
	int32 last = -1;
	for (int32 i = 0; i < count; i++) {
		if (!willing[i] || weights[i] <= 0)
			continue;
		last = i;
		if (at < (float)weights[i])
			return i;
		at -= (float)weights[i];
	}
	return last;   // roll was 1, or more
}

// What an event says of its offer, every frame it stands.
enum eOffer
{
	OFFER_STANDS,
	OFFER_GONE,      // the event has taken it back itself, or it has come to nothing
	OFFER_FAILED,    // it never got into the world, and the player has not heard of it
	OFFER_TAKEN_UP,  // the player has taken it up: its task starts
};

struct State
{
	float waitMs;    // to the next offer; runs in free roam only
	int32 offered;   // the event whose offer stands; -1 for none
	int32 running;   // the event whose task runs; -1 for none
};

inline void
Start(State &s, const Numbers &n, float roll)
{
	s.waitMs = Gap(n, roll);
	s.offered = -1;
	s.running = -1;
}

// What the manager does this frame.
enum eDo
{
	DO_NOTHING,
	DO_OFFER,      // pick an event and have it make its offer: then Offered or NotOffered
	DO_ASK,        // ask the event whose offer stands: then, unless it stands, OfferOver, OfferFailed or TakenUp
	DO_WITHDRAW,   // have that event take its offer back: then OfferOver
};

// enabled: events are switched on. Switched off, a standing offer is taken back.
inline eDo
Step(State &s, const World &w, float stepMs, const Numbers &n, bool enabled)
{
	if (s.offered >= 0)
		return MustWithdraw(w) || !enabled ? DO_WITHDRAW : DO_ASK;
	if (s.running >= 0 || !enabled || !ClockRuns(w))
		return DO_NOTHING;
	if (s.waitMs > 0.0f)
		s.waitMs -= stepMs;
	if (s.waitMs > 0.0f)
		return DO_NOTHING;
	if (!MayOffer(w, n)) {
		s.waitMs = n.retryMs;
		return DO_NOTHING;
	}
	return DO_OFFER;
}

inline void
Offered(State &s, int32 event)
{
	s.offered = event;
}

// No event wanted to make an offer, or the one picked could not.
inline void
NotOffered(State &s, const Numbers &n)
{
	s.waitMs = n.retryMs;
}

// The offer is gone and nothing came of it.
inline void
OfferOver(State &s, const Numbers &n, float roll)
{
	s.offered = -1;
	s.waitMs = Gap(n, roll);
}

// The offer could not be made after all: as one that was never made, it is tried again soon.
inline void
OfferFailed(State &s, const Numbers &n)
{
	s.offered = -1;
	s.waitMs = n.retryMs;
}

// The player has taken the offer up. started: its task runs. Otherwise the offer is over;
// the caller has the event take it back.
inline void
TakenUp(State &s, bool started, const Numbers &n, float roll)
{
	if (started) {
		s.running = s.offered;
		s.offered = -1;
	} else {
		OfferOver(s, n, roll);
	}
}

// A task has ended. ours: it is the task of the event that runs.
inline void
TaskEnded(State &s, bool ours, const Numbers &n, float roll)
{
	if (!ours || s.running < 0)
		return;
	s.running = -1;
	s.waitMs = Gap(n, roll);
}

} // namespace RandEvent

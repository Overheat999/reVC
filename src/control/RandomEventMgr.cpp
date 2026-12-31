#include "common.h"

#include "RandomEventMgr.h"
#include "ActivitySlot.h"
#include "DeliveryPoint.h"
#include "General.h"
#include "PlayerInfo.h"
#include "PlayerPed.h"
#include "Replay.h"
#include "Timer.h"
#include "Wanted.h"
#include "World.h"
#ifdef DEBUGMENU
#include "Font.h"
#include "Messages.h"
#include "debugmenu.h"
#endif

enum { MAX_RANDOM_EVENTS = 16 };

static RandEvent::State s_state = { 0.0f, -1, -1 };
static bool s_enabled = true;   // the debug menu's switch; not in the save

static float
Roll(void)
{
	return CGeneral::GetRandomNumberInRange(0.0f, 1.0f);
}

static int32
NumEvents(void)
{
	int32 count = 0;
	while (count < MAX_RANDOM_EVENTS && g_aRandomEvents[count].name != nil)
		count++;
	return count;
}

static RandEvent::World
Look(void)
{
	RandEvent::World w = { false, false, 0, false, false };
	CPlayerPed *ped = FindPlayerPed();
	w.slotFree = CActivitySlot::WhyBusy() == ACTIVITYBUSY_NO;
	if (ped == nil)
		return w;
	// A cutscene, a replay, wasted or busted, a remote-controlled car: he is not playing.
	const Dispatch::eRefusal state = CDeliveryPoint::PlayerState();
	w.playing = state != Dispatch::REFUSE_BUSY;
	w.wanted = ped->m_pWanted->GetWantedLevel();
	w.indoors = state == Dispatch::REFUSE_INDOORS;
	w.offRoad = state == Dispatch::REFUSE_WATER || state == Dispatch::REFUSE_FLYING || state == Dispatch::REFUSE_CARRIER;
	return w;
}

void
CRandomEventMgr::Reset(void)
{
	RandEvent::Start(s_state, RandEvent::DefaultNumbers(), Roll());
}

// The event makes its offer; which: -1 for the one the weights pick. False, and nothing
// changed, when none is made.
static bool
MakeOffer(int32 which)
{
	if (which < 0) {
		int32 weights[MAX_RANDOM_EVENTS];
		bool willing[MAX_RANDOM_EVENTS];
		const int32 count = NumEvents();
		for (int32 i = 0; i < count; i++) {
			weights[i] = g_aRandomEvents[i].weight;
			willing[i] = g_aRandomEvents[i].wants == nil || g_aRandomEvents[i].wants();
		}
		which = RandEvent::Pick(weights, willing, count, Roll());
	}
	if (which < 0 || !g_aRandomEvents[which].offer())
		return false;
	debug("Event %s: offered\n", g_aRandomEvents[which].name);
	RandEvent::Offered(s_state, which);
	return true;
}

void
CRandomEventMgr::Update(void)
{
	if (CReplay::IsPlayingBack())
		return;
	const RandEvent::Numbers n = RandEvent::DefaultNumbers();
	const float step = CTimer::GetTimeStep() * 20.0f;   // a time step of 50 is a second
	switch (RandEvent::Step(s_state, Look(), step, n, s_enabled)) {
	case RandEvent::DO_OFFER:
		if (!MakeOffer(-1))
			RandEvent::NotOffered(s_state, n);
		break;
	case RandEvent::DO_ASK: {
		const RandomEvent &event = g_aRandomEvents[s_state.offered];
		const RandEvent::eOffer said = event.ask();
		if (said == RandEvent::OFFER_GONE) {
			debug("Event %s: the offer is gone\n", event.name);
			RandEvent::OfferOver(s_state, n, Roll());
		} else if (said == RandEvent::OFFER_FAILED) {
			debug("Event %s: the offer could not be made after all\n", event.name);
			RandEvent::OfferFailed(s_state, n);
		} else if (said == RandEvent::OFFER_TAKEN_UP) {
			const GameTask *task = CTaskMgr::Find(event.task);
			const bool started = CTaskMgr::Start(task) == TASKSTART_OK;
			debug("Event %s: taken up, its task %s\n", event.name, started ? "runs" : "did not start");
			if (!started)
				event.withdraw();
			RandEvent::TakenUp(s_state, started, n, Roll());
			// A task that could not set itself up has ended in its start, before this
			// manager knew that it ran.
			if (started && CTaskMgr::Current() != task)
				RandEvent::TaskEnded(s_state, true, n, Roll());
		}
		break;
	}
	case RandEvent::DO_WITHDRAW:
		debug("Event %s: the offer is taken back\n", g_aRandomEvents[s_state.offered].name);
		g_aRandomEvents[s_state.offered].withdraw();
		RandEvent::OfferOver(s_state, n, Roll());
		break;
	default:
		break;
	}
}

void
CRandomEventMgr::OnTaskEnded(const GameTask *task, eTaskEnd)
{
	const bool ours = s_state.running >= 0 && task != nil && strcmp(task->name, g_aRandomEvents[s_state.running].task) == 0;
	RandEvent::TaskEnded(s_state, ours, RandEvent::DefaultNumbers(), Roll());
}

bool
CRandomEventMgr::OfferNow(const char *name)
{
	if (s_state.offered >= 0 || s_state.running >= 0 || CReplay::IsPlayingBack())
		return false;
	const int32 count = NumEvents();
	for (int32 i = 0; i < count; i++)
		if (strcmp(g_aRandomEvents[i].name, name) == 0)
			return MakeOffer(i);
	return false;
}

#ifdef DEBUGMENU
static void
Say(const char *line)
{
	static wchar shown[200];
	AsciiToUnicode(line, shown);
	CMessages::AddMessageJumpQ(shown, 6000, 0);
	debug("Events: %s\n", line);
}

static void
DebugOffer(void)
{
	if (s_state.offered >= 0 || s_state.running >= 0)
		Say("an offer stands or a task of an event runs");
	else
		Say(MakeOffer(-1) ? "an offer is made" : "no event could make an offer");
}

static void
DebugWithdraw(void)
{
	if (s_state.offered < 0) {
		Say("no offer stands");
		return;
	}
	g_aRandomEvents[s_state.offered].withdraw();
	RandEvent::OfferOver(s_state, RandEvent::DefaultNumbers(), Roll());
	Say("the offer is taken back");
}

static void
DebugSwitch(void)
{
	s_enabled = !s_enabled;
	Say(s_enabled ? "events are on" : "events are off: no offer is made, a standing one is taken back");
}

static void
DebugStatus(void)
{
	char line[160];
	const RandEvent::World w = Look();
	sprintf(line, "%s; offer: %s; task: %s; next in %.0f s; clock %s; an offer %s be made now",
		s_enabled ? "on" : "off",
		s_state.offered >= 0 ? g_aRandomEvents[s_state.offered].name : "none",
		s_state.running >= 0 ? g_aRandomEvents[s_state.running].name : "none",
		s_state.waitMs / 1000.0f, RandEvent::ClockRuns(w) ? "runs" : "stands",
		RandEvent::MayOffer(w, RandEvent::DefaultNumbers()) ? "may" : "may not");
	Say(line);
}

void
CRandomEventMgr::RegisterDebugMenu(void)
{
	DebugMenuAddCmd("Debug", "Events: offer now", DebugOffer);
	DebugMenuAddCmd("Debug", "Events: take offer back", DebugWithdraw);
	DebugMenuAddCmd("Debug", "Events: on/off", DebugSwitch);
	DebugMenuAddCmd("Debug", "Events: status", DebugStatus);
}
#endif

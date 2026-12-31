#ifndef __GTA_RANDOMEVENTMGR_H__
#define __GTA_RANDOMEVENTMGR_H__

#include "RandomEventRules.h"
#include "TaskMgr.h"

// Random events: things that offer themselves to the player in free roam.
//
// An event is a row of g_aRandomEvents (GameModules.cpp). Every 8 to 15 minutes of free roam
// the manager picks one and has it make its offer: the event puts something into the world
// and says every frame whether the offer still stands. An offer holds nothing: the player can
// leave it alone, save, and start a mission of the script, which takes the offer back. When he
// takes it up, the manager starts the event's task (a row of g_aGameTasks) and the task
// manager has it from there: the activity slot, wasted and busted, interruption, the end.
// One offer stands at a time, and none while a task of an event runs.
//
// Nothing of this is in the save: after a load there is no offer, and the wait starts anew.
//
// The rules are in RandomEventRules.h.

struct RandomEvent
{
	const char *name;       // unique; for the log and the debug menu
	int32 weight;           // against the other events that want to make an offer
	bool (*wants)(void);    // may be nil: always. Asked when an offer is due
	// Puts the offer into the world. False: it cannot now; the manager tries again later.
	bool (*offer)(void);
	// Every frame the offer stands. OFFER_GONE, OFFER_FAILED: the event has cleared it away already.
	// OFFER_TAKEN_UP: the task starts in this frame and finds what the offer left for it.
	RandEvent::eOffer (*ask)(void);
	// Takes the offer out of the world: something else has the player, or the task did not start.
	void (*withdraw)(void);
	const char *task;       // the name of the event's row of g_aGameTasks
};

// GameModules.cpp. Ends with a row whose name is nil.
extern const RandomEvent g_aRandomEvents[];

class CRandomEventMgr
{
public:
	static void Reset(void);    // GAMESTAGE_RESET: forget, call nothing; the events forget in rows of their own
	static void Update(void);   // GAMESTAGE_UPDATE, before CTaskMgr::Update
	static void OnTaskEnded(const GameTask *task, eTaskEnd why);   // g_aTaskEndedHooks

	// Has the named event make its offer now, whatever the clock and the rules about the player
	// say. False, and nothing changed, when an offer stands, a task of an event runs, there is
	// no such event or it cannot make its offer. For the debug menu.
	static bool OfferNow(const char *name);

#ifdef DEBUGMENU
	static void RegisterDebugMenu(void);   // GAMESTAGE_DEBUG_MENU
#endif
};

#endif // __GTA_RANDOMEVENTMGR_H__

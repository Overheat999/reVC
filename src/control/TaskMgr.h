#ifndef __GTA_TASKMGR_H__
#define __GTA_TASKMGR_H__

#ifndef FORK_CHECKS
#include "GameHooks.h"
#endif

// Tasks: things the player does from a start to an end, one at a time, written in C++.
//
// A task is a row of g_aGameTasks (GameModules.cpp). CTaskMgr runs it: takes the activity slot
// (ActivitySlot.h) when it starts, calls its update every frame, ends it when the player is
// wasted or busted, when the script starts a mission or a cutscene over it and when the session
// goes, and gives the slot back. What a task is about - its targets, its clock, what it pays -
// is the task's own business; it ends itself with CTaskMgr::End.
//
// The air vigilante is older than this and is not a row: it holds the slot by itself.
//
// Not here yet: tasks that offer themselves (random events). When the first one comes, a row
// gets a function that says whether it wants to start now (place, time, how long since the
// last), and Update asks the rows in turn while no task runs. Start and End stay as they are.

// How a task ended.
enum eTaskEnd
{
	TASKEND_PASSED,
	TASKEND_FAILED,
	TASKEND_TIMEOUT,
	TASKEND_CANCELLED,       // the player called it off
	TASKEND_PLAYER_WASTED,
	TASKEND_PLAYER_BUSTED,
	TASKEND_INTERRUPTED,     // a mission of the script, a cutscene or a rampage has taken the player
	TASKEND_SESSION,         // the session ends and the world goes: say nothing, pay nothing
	NUM_TASKENDS
};

enum eTaskStart
{
	TASKSTART_OK,          // start has run. A task that could not set itself up has ended itself by now
	TASKSTART_RUNNING,     // a task runs already
	TASKSTART_NO_PLAYER,   // the player is not playing, or a replay is
	TASKSTART_BUSY,        // the activity slot is not free: CActivitySlot::WhyBusy
	TASKSTART_REFUSED,     // the task's canStart said no
};

struct GameTask
{
	const char *name;           // unique; for CTaskMgr::Find, the log and listeners
	bool (*canStart)(void);     // may be nil. Asked last, when nothing else is in the way
	void (*start)(void);        // the slot is taken; set up. start, update and end are never nil
	void (*update)(void);       // every frame the task runs; not during a replay or the pause
	void (*end)(eTaskEnd why);  // once for every start: clean up, tell the player. It is called from
	                            // where the end comes about: the task's own update, the game logic
	                            // (wasted, busted), a script command (a critical mission failed) or
	                            // GAMESTAGE_SESSION_END, where the player may be gone already
};

// The task has ended and the slot is free again. A listener may start the next task. Not for
// TASKEND_SESSION: the session is going, and Start refuses (TASKSTART_NO_PLAYER) until the next one.
typedef void (*GameTaskEndedFn)(const GameTask *task, eTaskEnd why);

// GameModules.cpp. The tasks end with a row whose name is nil, the listeners with nil.
extern const GameTask g_aGameTasks[];
extern const GameTaskEndedFn g_aTaskEndedHooks[];

class CTaskMgr
{
public:
	static void Reset(void);        // GAMESTAGE_RESET: forget, call nothing
	static void Update(void);       // GAMESTAGE_UPDATE
	static void EndSession(void);   // GAMESTAGE_SESSION_END
	static void OnPlayerDown(ePlayerDownReason reason);   // g_aPlayerDownHooks

	static const GameTask *Find(const char *name);   // nil when there is no such row
	static eTaskStart Start(const GameTask *task);
	// Ends the task that runs; does nothing when none does, or when called from its end function.
	static void End(eTaskEnd why);

	static const GameTask *Current(void);   // nil for none; still the task inside its end function
	// How long the current task has run, in game time. A replay and the pause do not count.
	static uint32 RunningMs(void);

	// How it ended, in words for the player, from data/text.ini; nil for TASKEND_SESSION.
	static wchar *EndText(eTaskEnd why);
};

#endif // __GTA_TASKMGR_H__

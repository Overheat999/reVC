#ifndef FORK_CHECKS
#include "common.h"
#include "ActivitySlot.h"
#include "ForkText.h"
#include "PlayerInfo.h"
#include "PlayerPed.h"
#include "Replay.h"
#include "Timer.h"
#include "World.h"
#endif
#include "TaskMgr.h"
#include <cstring>

static const GameTask *s_runningTask;   // nil for none
static double s_taskRunningMs;
static bool s_taskEnding;               // the task's end function is being called
static bool s_taskSessionEnding;        // the session is going: nothing starts until the next one is reset

#ifndef FORK_CHECKS
// Why the player is not playing; NUM_TASKENDS when he is.
static eTaskEnd
PlayerOut(void)
{
	CPlayerPed *ped = FindPlayerPed();
	const int8 state = CWorld::Players[CWorld::PlayerInFocus].m_WBState;
	if (ped == nil || state == WBSTATE_WASTED || ped->DyingOrDead())
		return TASKEND_PLAYER_WASTED;
	if (state == WBSTATE_BUSTED || ped->GetPedState() == PED_ARRESTED)
		return TASKEND_PLAYER_BUSTED;
	if (state != WBSTATE_PLAYING)
		return TASKEND_INTERRUPTED;   // a critical mission of the script has been failed
	return NUM_TASKENDS;
}

wchar *
CTaskMgr::EndText(eTaskEnd why)
{
	switch (why) {
	case TASKEND_PASSED: return CForkText::Get("task.end.passed");
	case TASKEND_FAILED: return CForkText::Get("task.end.failed");
	case TASKEND_TIMEOUT: return CForkText::Get("task.end.timeout");
	case TASKEND_CANCELLED: return CForkText::Get("task.end.cancelled");
	case TASKEND_PLAYER_WASTED: return CForkText::Get("task.end.wasted");
	case TASKEND_PLAYER_BUSTED: return CForkText::Get("task.end.busted");
	case TASKEND_INTERRUPTED: return CForkText::Get("task.end.interrupted");
	default: return nil;
	}
}
#endif

void
CTaskMgr::Reset(void)
{
	s_runningTask = nil;
	s_taskRunningMs = 0.0;
	s_taskEnding = false;
	s_taskSessionEnding = false;
}

const GameTask *
CTaskMgr::Find(const char *name)
{
	for (const GameTask *task = g_aGameTasks; task->name != nil; task++)
		if (strcmp(task->name, name) == 0)
			return task;
	return nil;
}

const GameTask *
CTaskMgr::Current(void)
{
	return s_runningTask;
}

uint32
CTaskMgr::RunningMs(void)
{
	return (uint32)s_taskRunningMs;
}

eTaskStart
CTaskMgr::Start(const GameTask *task)
{
	if (task == nil)
		return TASKSTART_REFUSED;
	if (s_runningTask != nil)
		return TASKSTART_RUNNING;
	if (s_taskSessionEnding || CReplay::IsPlayingBack() || PlayerOut() != NUM_TASKENDS)
		return TASKSTART_NO_PLAYER;
	if (CActivitySlot::WhyBusy() != ACTIVITYBUSY_NO)
		return TASKSTART_BUSY;
	if (task->canStart != nil && !task->canStart())
		return TASKSTART_REFUSED;
	if (!CActivitySlot::Take(ACTIVITY_TASK))
		return TASKSTART_BUSY;
	s_runningTask = task;
	debug("Task %s: started\n", task->name);
	task->start();
	return TASKSTART_OK;
}

void
CTaskMgr::End(eTaskEnd why)
{
	if (s_runningTask == nil || s_taskEnding)
		return;
	const GameTask *task = s_runningTask;
	debug("Task %s: ended (%d) after %u ms\n", task->name, (int)why, RunningMs());
	s_taskEnding = true;
	task->end(why);
	s_taskEnding = false;
	s_runningTask = nil;
	s_taskRunningMs = 0.0;
	CActivitySlot::Release(ACTIVITY_TASK);
	for (const GameTaskEndedFn *fn = g_aTaskEndedHooks; *fn != nil; fn++)
		(*fn)(task, why);
}

void
CTaskMgr::Update(void)
{
	if (s_runningTask == nil || CReplay::IsPlayingBack())
		return;
	// An arrest comes by the signal first. A death shows here first: the ped is dying before
	// the game logic counts the player as wasted.
	const eTaskEnd out = PlayerOut();
	if (out != NUM_TASKENDS) {
		End(out);
		return;
	}
	if (CActivitySlot::Interrupted(ACTIVITY_TASK)) {
		End(TASKEND_INTERRUPTED);
		return;
	}
	s_taskRunningMs += CTimer::GetTimeStep() * 20.0f;   // a time step of 50 is a second
	s_runningTask->update();
}

void
CTaskMgr::EndSession(void)
{
	// Set first: a listener that hears of this end must not start the next task.
	s_taskSessionEnding = true;
	End(TASKEND_SESSION);
}

void
CTaskMgr::OnPlayerDown(ePlayerDownReason reason)
{
	End(reason == PLAYERDOWN_WASTED ? TASKEND_PLAYER_WASTED :
	    reason == PLAYERDOWN_BUSTED ? TASKEND_PLAYER_BUSTED : TASKEND_INTERRUPTED);
}

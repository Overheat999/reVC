#include "common.h"

#include "ActivitySlot.h"
#include "AirVigRules.h"
#include "CutsceneMgr.h"
#include "Darkel.h"
#include "ForkText.h"
#include "Hud.h"
#include "Script.h"

static Activity::Slot s_slot;

static int32
ReadFlag(uint32 offset)
{
	int32 value = 0;
	memcpy(&value, CTheScripts::ScriptSpace + offset, sizeof(value));
	return value;
}

static void
WriteFlag(uint32 offset, int32 value)
{
	memcpy(CTheScripts::ScriptSpace + offset, &value, sizeof(value));
}

// Is a thread of the script running a mission? Which threads count is AirVig::BlocksVigilante,
// the rule the air vigilante was written with and AirVigChecks covers.
static bool
MissionThreadRunning(void)
{
	if (CTheScripts::bAlreadyRunningAMissionScript)
		return true;
	for (CRunningScript *script = CTheScripts::pActiveScripts; script; script = script->next) {
		if (script->m_bIsActive && AirVig::BlocksVigilante(script->m_abScriptName,
			script->m_bMissionFlag, script->m_bIsMissionScript, script->m_bDeatharrestEnabled)) {
			debug("Activity slot: SCM thread %.8s at IP %u is a mission\n", script->m_abScriptName, script->m_nIp);
			return true;
		}
	}
	return false;
}

// threads: also look through the script's threads. The questions about the variable alone
// (a save, letting go) do without.
static Activity::World
Look(bool threads)
{
	Activity::World w;
	w.cutscene = CCutsceneMgr::IsRunning();
	w.rampage = CDarkel::FrenzyOnGoing();
	w.missionThread = threads && !w.cutscene && !w.rampage && MissionThreadRunning();
	w.flagOffset = Activity::UsableFlagOffset(CTheScripts::OnAMissionFlag,
		CTheScripts::GetSizeOfVariableSpace(), sizeof(CTheScripts::ScriptSpace));
	w.flagValue = w.flagOffset ? ReadFlag(w.flagOffset) : 0;
	return w;
}

void
CActivitySlot::Reset(void)
{
	s_slot = Activity::Slot();
}

eActivity
CActivitySlot::Holder(void)
{
	return s_slot.Holder();
}

eActivityBusy
CActivitySlot::WhyBusy(void)
{
	return s_slot.WhyBusy(Look(true));
}

wchar *
CActivitySlot::BusyText(eActivityBusy why)
{
	switch (why) {
	case ACTIVITYBUSY_NO: return nil;
	case ACTIVITYBUSY_ACTIVITY: return CForkText::Get("activity.busy.other");
	case ACTIVITYBUSY_CUTSCENE: return CForkText::Get("activity.busy.cutscene");
	case ACTIVITYBUSY_RAMPAGE: return CForkText::Get("activity.busy.rampage");
	case ACTIVITYBUSY_MISSION_FLAG: return CForkText::Get("activity.busy.mission_flag");
	default: return CForkText::Get("activity.busy.mission");
	}
}

bool
CActivitySlot::Take(eActivity who)
{
	const Activity::World w = Look(true);
	if (!s_slot.Take(who, w))
		return false;
	if (w.flagOffset)
		WriteFlag(w.flagOffset, 1);
	return true;
}

bool
CActivitySlot::Interrupted(eActivity who)
{
	// The threads are looked through even during a cutscene or a rampage: a mission that has
	// begun takes the variable with it, whatever else goes on.
	Activity::World w = Look(false);
	w.missionThread = MissionThreadRunning();
	return s_slot.Interrupted(who, w);
}

void
CActivitySlot::Release(eActivity who)
{
	if (const uint32 flag = s_slot.Release(who, Look(false)))
		WriteFlag(flag, 0);
}

bool
CActivitySlot::BlockSave(void)
{
	const char *key;
	switch (Holder()) {
	case ACTIVITY_NONE: return false;
	case ACTIVITY_AIR_VIGILANTE: key = "airvig.no_save"; break;
	default: key = "task.no_save"; break;
	}
	CHud::SetHelpMessage(CForkText::Get(key), false);
	return true;
}

uint32
CActivitySlot::MissionFlagOffsetForSave(void)
{
	return s_slot.OwnedFlag(Look(false));
}

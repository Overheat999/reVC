#pragma once

// The rules of the activity slot (ActivitySlot.h): who may have the player, what takes him away
// again, and whose the script's "on a mission" variable is. Free of engine types, so that
// checks/ForkChecks.cpp runs the same code.

// The fork's own activities. A mission of the script, a rampage and a cutscene are not in this
// list: they do not ask for the slot, the slot looks for them.
enum eActivity
{
	ACTIVITY_NONE,
	ACTIVITY_AIR_VIGILANTE,
	ACTIVITY_TASK,   // the task CTaskMgr runs
};

// What has the player, in the order it is looked for.
enum eActivityBusy
{
	ACTIVITYBUSY_NO,
	ACTIVITYBUSY_ACTIVITY,       // an activity of the fork holds the slot
	ACTIVITYBUSY_CUTSCENE,
	ACTIVITYBUSY_RAMPAGE,
	ACTIVITYBUSY_MISSION,        // a mission thread of the script runs
	ACTIVITYBUSY_MISSION_FLAG,   // no such thread, but the script's "on a mission" variable is set
};

namespace Activity {

// What the slot sees of the game at the moment it is asked.
struct World
{
	bool cutscene;
	bool rampage;
	bool missionThread;   // a thread of the script that is a mission
	uint32 flagOffset;    // where the script keeps "on a mission"; 0: it has declared no usable place
	int32 flagValue;      // what is there
};

// The offset the script has declared for "on a mission", if a variable can be there: behind the
// 8 bytes that open the variable space and wholly inside it and the script space. Otherwise 0.
inline uint32
UsableFlagOffset(uint32 declared, int32 variableSpace, uint32 scriptSpace)
{
	return variableSpace >= 12 && declared >= 8 && declared <= scriptSpace - 4 &&
		declared <= (uint32)(variableSpace - 4) ? declared : 0;
}

// One holder at a time. The holder sets the script's "on a mission" variable, which keeps the
// script from offering missions; the slot remembers that the variable is the holder's and stops
// saying so once somebody else has written to it.
class Slot
{
	eActivity m_holder = ACTIVITY_NONE;
	uint32 m_ownedFlag = 0;   // the variable the holder has set; 0: none, or it has been given up
public:
	eActivity Holder(void) const { return m_holder; }

	eActivityBusy WhyBusy(const World &w) const
	{
		if (m_holder != ACTIVITY_NONE)
			return ACTIVITYBUSY_ACTIVITY;
		if (w.cutscene)
			return ACTIVITYBUSY_CUTSCENE;
		if (w.rampage)
			return ACTIVITYBUSY_RAMPAGE;
		if (w.missionThread)
			return ACTIVITYBUSY_MISSION;
		if (w.flagOffset && w.flagValue != 0)
			return ACTIVITYBUSY_MISSION_FLAG;
		return ACTIVITYBUSY_NO;
	}

	// who takes the slot. True: the caller writes 1 to w.flagOffset, if there is one.
	bool Take(eActivity who, const World &w)
	{
		if (who == ACTIVITY_NONE || WhyBusy(w) != ACTIVITYBUSY_NO)
			return false;
		m_holder = who;
		m_ownedFlag = w.flagOffset;
		return true;
	}

	// The variable the holder has set and that is still as the holder left it; 0 for none.
	// A save writes 0 there, and so does the holder when it lets go.
	uint32 OwnedFlag(const World &w) const
	{
		return m_ownedFlag && m_ownedFlag == w.flagOffset && w.flagValue == 1 ? m_ownedFlag : 0;
	}

	// Asked by the holder every frame: has something else taken the player? The holder then ends
	// what it does and releases; until it has, it is still the holder.
	bool Interrupted(eActivity who, const World &w)
	{
		if (m_holder != who)
			return true;
		if (w.missionThread) {
			// The script has started a mission over the holder's head: the variable is that mission's.
			m_ownedFlag = 0;
			return true;
		}
		if (w.cutscene || w.rampage)
			return true;
		return m_ownedFlag && OwnedFlag(w) == 0;
	}

	// who lets go. Returns the variable the caller writes 0 to; 0 for none.
	uint32 Release(eActivity who, const World &w)
	{
		if (who == ACTIVITY_NONE || m_holder != who)
			return 0;
		const uint32 flag = OwnedFlag(w);
		m_holder = ACTIVITY_NONE;
		m_ownedFlag = 0;
		return flag;
	}
};

} // namespace Activity

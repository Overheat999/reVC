#ifndef __GTA_ACTIVITYSLOT_H__
#define __GTA_ACTIVITYSLOT_H__

#include "ActivityRules.h"

// The activity slot: one thing at a time has the player. That is a mission of the script, a
// rampage, a cutscene, or one of the fork's own activities (eActivity), which take this slot.
//
// An activity asks WhyBusy, takes the slot, asks Interrupted every frame and releases the slot
// when it ends. While the slot is held the engine treats the player as on a mission
// (CTheScripts::IsPlayerOnAMission), leaves the script's death and arrest handling alone, and
// does not save. The engine asks the slot and knows no activity by name.
//
// The rules are in ActivityRules.h.
class CActivitySlot
{
public:
	// GAMESTAGE_RESET: nobody holds the slot. Writes nothing to the script.
	static void Reset(void);

	static eActivity Holder(void);
	static bool IsHeld(void) { return Holder() != ACTIVITY_NONE; }

	// What has the player right now; ACTIVITYBUSY_NO when the slot can be taken.
	static eActivityBusy WhyBusy(void);
	// The same in words for the player, from data/text.ini; nil for ACTIVITYBUSY_NO.
	static wchar *BusyText(eActivityBusy why);

	// False, and nothing happens, when WhyBusy says anything but ACTIVITYBUSY_NO.
	static bool Take(eActivity who);
	// For the holder, every frame: true once something else has taken the player.
	// who is still the holder then, until it calls Release.
	static bool Interrupted(eActivity who);
	// Does nothing when who is not the holder.
	static void Release(eActivity who);

	// The player asks to save. True while the slot is held; tells the player why not.
	static bool BlockSave(void);
	// The script variable a save writes as 0: the holder's "on a mission". 0 for none.
	static uint32 MissionFlagOffsetForSave(void);
};

#endif // __GTA_ACTIVITYSLOT_H__

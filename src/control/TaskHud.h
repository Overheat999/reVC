#ifndef __GTA_TASKHUD_H__
#define __GTA_TASKHUD_H__

// What a task (TaskMgr.h) shows on the screen while it runs: a clock, and one line of text
// with a number in it, where a mission of the script has its timer and its counter. The
// script's own display reads variables of the script and is of no use to a task.
//
// A task sets what it shows, as often as it likes, and clears it when it ends. CHud::Draw
// asks every frame.
class CTaskHud
{
public:
	static void Reset(void);   // GAMESTAGE_RESET: nothing is shown

	static void SetClock(int32 seconds);   // shown as mm:ss; below 0: no clock
	// textKey: an entry of data/text.ini whose text has ~1~ where number goes; nil: no line.
	static void SetLine(const char *textKey, int32 number);
	static void Clear(void);

	// For CHud::Draw.
	static bool GetClock(int32 &seconds);
	static wchar *GetLine(void);   // nil for none; good until the next call
};

#endif // __GTA_TASKHUD_H__

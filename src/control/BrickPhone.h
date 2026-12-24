#pragma once

#include "common.h"

#ifdef BRICK_PHONE

// 1986 brick phone (phase 1): shell UI, input ownership, unlock, save block, UI audio
// and a contact registry. Phase 1 ships one working contact (police insider) and one
// placeholder (mechanic). Later contacts only register a PhoneServiceDesc.

struct PhoneSubItem
{
	char        id[24];       // passed back to onInvoke, e.g. "down1"
	wchar       label[32];    // about 6 CJK glyphs fit beside a badge
	wchar       badge[12];    // right-aligned text such as "$2000" (0-terminated, may be empty)
	uint32      cost;         // 0 = free; informational, the service does the charging
	bool        enabled;      // false = dimmed; confirming it plays phone_error.wav
};

// What a service shows comes from data/text.ini (CForkText::Get), which answers in the UI language.
struct PhoneServiceDesc
{
	const char  *id;                      // unique: "mechanic" / "bribe" / ...
	const char  *nameKey;                 // its name in the contact list: an entry of data/text.ini, e.g. "phone.bribe"
	bool        hideWhenLocked;           // true = not listed while locked, false = listed with [N/A]
	bool        (*isUnlocked)(void);      // nil = always locked
	const wchar *(*getStatusBadge)(void);                     // home screen badge, may be nil
	int32       (*getPageCount)(void);                        // nil or 0 = invoke directly with itemId ""
	const wchar *(*getPageTitle)(int32 pageIdx);              // nil = use the service name
	int32       (*buildPageItems)(int32 pageIdx, PhoneSubItem *outItems, int32 maxItems);
	// Return true when the order is accepted: the phone shows outLine1/outLine2 for 1.2 s and closes.
	// Return false to reject: outLine1 (if set) is shown in the footer with phone_error.wav.
	bool        (*onInvoke)(const char *itemId, wchar *outLine1, int32 l1Cap, wchar *outLine2, int32 l2Cap);
	// Optional, may be nil. They come last so an initialiser that stops early leaves them nil.
	void        (*onUpdate)(void);    // every frame the game is not paused, phone open or closed
	// Session start (new game, restart, after a load) and shutdown: forget the service's own state.
	// The world already belongs to the new session, so only forget; never act on what the old one held.
	void        (*onReset)(void);
};

class CPhoneServiceMgr
{
public:
	enum {
		kMaxServices = 8,
		kMaxSubItems = 8,
		kMaxDeliveries = 4,
	};

	static void Init(void);       // clears the registry, deliveries and cooldowns, then registers the built-ins
	static void Shutdown(void);
	static void Update(void);     // runs the delivery queue (game clock, so it pauses with the game)

	static bool RegisterService(const PhoneServiceDesc &desc);
	static int32 GetServiceCount(void);
	static const PhoneServiceDesc *GetService(int32 idx);

	// cb runs once after delayMs of game time. payload is copied (max 23 chars).
	static bool ScheduleDelivery(uint32 delayMs, void (*cb)(const char *payload), const char *payload);
	static void SetCooldown(const char *serviceId, uint32 durationMs);
	static uint32 GetCooldownMs(const char *serviceId);   // remaining, 0 = ready
	static void PlayUiSound(const char *wavName);         // file name under audio/, e.g. "phone_open.wav"
	static void ShowHelp(const char *textKey);            // help box; textKey is an entry of data/text.ini
};

class CSaveWriter;
class CSaveReader;

class CBrickPhoneUI
{
public:
	enum {
		SAVE_TAG = 0x4E4F4850u,   // 'PHON'
		SAVE_VERSION = 1,
	};

	static void Init(void);       // GAMESTAGE_SESSION_START: idempotent resource load + reset of everything but the save state
	static void Shutdown(void);
	static void Update(void);     // GAMESTAGE_UPDATE
	static void Draw(void);       // CHud::Draw

	// CPad::UpdatePads, right after the keyboard and mouse states are refreshed.
	// While the phone is open it takes its keys out of the pad state so no other system sees them.
	static void FilterPadInput(void);

	static bool IsOpen(void);
	static bool IsUnlocked(void);
	static void OnMissionPassed(const char *missionKey);   // CGameHooks::MissionPassed
	static void Close(void);        // slide out with sound
	static void ForceClose(void);   // instantly, no sound

	// 'PHON' entry of the chunk table in SaveExtChunks.cpp
	static void SaveChunk(CSaveWriter &w);
	static bool LoadChunk(uint16 version, CSaveReader &r);
	static void ResetSaveState(void);     // new-game state of everything SaveChunk writes
	static void OnChunkMissing(void);     // the save has no usable 'PHON' chunk

#ifdef DEBUGMENU
	static void RegisterDebugMenu(void);
#endif
};

#endif // BRICK_PHONE

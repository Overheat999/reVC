#include "common.h"

#ifdef BRICK_PHONE

#include "BrickPhone.h"
#include "Camera.h"
#include "Clock.h"
#include "DeliveryPoint.h"
#include "CutsceneMgr.h"
#include "Font.h"
#include "ForkText.h"
#include "Frontend.h"
#include "GameAudio.h"
#include "GroundUnitMgr.h"
#include "SellerTruck.h"
#include "Hud.h"
#include "ModelIndices.h"
#include "Pad.h"
#include "Ped.h"
#include "PlayerInfo.h"
#include "PlayerPed.h"
#include "Replay.h"
#include "SaveExtRegistry.h"
#include "Script.h"
#include "Sprite2d.h"
#include "Timer.h"
#include "TxdStore.h"
#include "UiFocus.h"
#include "Vehicle.h"
#include "Wanted.h"
#include "World.h"
#ifdef DEBUGMENU
#include "debugmenu.h"
#endif

// ============================================================================
// Tunables
// ============================================================================
namespace {

// Layout in pixels of a 1280x720 frame. Everything is multiplied by SCREEN_HEIGHT / 720
// on both axes, so the phone keeps its shape at any aspect ratio.
const float kRefHeight   = 720.0f;
const float kBodyW       = 330.0f;   // phone_body is 512x1024, drawn at 330x660
const float kBodyH       = 660.0f;
const float kMarginRight = 10.0f;    // texture edge to screen edge
const float kBottomTuck  = 178.0f;   // part of the texture that stays below the screen when open

// assets/phone_screen_coords.json
const float kLcdU0 = 0.24924f, kLcdV0 = 0.38568f, kLcdU1 = 0.75076f, kLcdV1 = 0.54425f;
const float kPadX = 0.072f, kPadTop = 0.088f, kPadBottom = 0.060f;
const float kLedU = 0.27123f, kLedV = 0.31920f;
const float kKeyU[3] = { 0.33159f, 0.50000f, 0.66841f };   // columns 1-2-3
const float kKeyV[3] = { 0.71283f, 0.76835f, 0.82387f };   // rows 123 / 456 / 789
const float kKeyHalfW = 0.075f, kKeyHalfH = 0.019f;        // key flash size, fraction of the body

// Line heights as fractions of the padded LCD height (they add up to 1.0):
// status + title + 4 rows + footer
const float kLineStatus = 0.12f;
const float kLineTitle  = 0.14f;
const float kLineRow    = 0.16f;
const float kLineFooter = 0.10f;
const int32 kVisibleRows = 4;

// CFont draws a FONT_STANDARD cell 20 * scaleY pixels high and a full-width CJK glyph 32 * scaleX wide.
const float kCellFill    = 0.94f;    // glyph cell height / line height
const float kGlyphAspect = 0.90f;    // CJK glyph width / height

const uint8 kScanlineAlpha = 28;     // 0 turns the LCD scanlines off

const uint32 kSlideMs        = 160;
const uint32 kCallScreenMs   = 1200;
const uint32 kFooterMsgMs    = 1500;
const uint32 kKeyFlashMs     = 90;
const uint32 kSoftBlockMs    = 200;   // tolerance for 1-2 airborne frames on stairs and kerbs
const uint32 kLockedHintMs   = 3000;  // min gap between "locked" help boxes
const float  kUiSoundGain    = 0.85f;

const uint32 kBribeDeliveryMs = 1800;
const uint32 kBribeCooldownMs = 30000;
const uint32 kBribeCostDown1  = 2000;
const uint32 kBribeCostClear  = 5000;

const int32  kMechanicModel      = MI_ADMIRAL;   // an ordinary four-door
const uint32 kMechanicCost       = 200;
const uint32 kMechanicDelayMs    = 4000;     // from the call to the car
const uint32 kMechanicWaitMs     = 180000;   // how long the car waits to be taken
const uint32 kMechanicCooldownMs = 30000;    // from one delivery to the next call

const CRGBA kColLcd(20, 13, 8, 255);
const CRGBA kColAmber(255, 176, 48, 255);
const CRGBA kColAmberDim(150, 100, 30, 255);

enum {
	PHONE_UNLOCK_LAW2 = 1 << 0,   // bits 1..31 are free for later one-off story switches
};

enum {
	SCREEN_CLOSED,
	SCREEN_HOME,      // contact list
	SCREEN_SERVICE,   // items of one contact
	SCREEN_CALL,      // receipt shown after an accepted order
};

enum {
	PHONE_OK,
	PHONE_BLOCK_SOFT,   // airborne / landing only; tolerated briefly while the phone is open
	PHONE_BLOCK_HARD,
};

// Keys the phone samples straight from the pad state.
enum {
	PK_UP      = 1 << 0,
	PK_DOWN    = 1 << 1,
	PK_LEFT    = 1 << 2,
	PK_RIGHT   = 1 << 3,
	PK_ENTER   = 1 << 4,
	PK_BACK    = 1 << 5,
	PK_ESC     = 1 << 6,
	PK_TOGGLE  = 1 << 7,    // T
	PK_LMB     = 1 << 8,
	PK_RMB     = 1 << 9,
	PK_WHEELUP = 1 << 10,
	PK_WHEELDN = 1 << 11,
	PK_DIGIT1  = 1 << 12,   // 1..9 use bits 12..20
	PK_DIGITS  = 0x1FF << 12,
	// T is sampled but not taken away from the game: nothing else reads it by default.
	PK_OWNED   = PK_UP | PK_DOWN | PK_LEFT | PK_RIGHT | PK_ENTER | PK_BACK | PK_ESC |
	             PK_LMB | PK_RMB | PK_WHEELUP | PK_WHEELDN | PK_DIGITS,
};

// ============================================================================
// State
// ============================================================================
struct ServiceTimer
{
	uint32 startMs, durationMs;

	uint32 Remaining(uint32 now) const
	{
		const uint32 elapsed = now - startMs;
		return elapsed < durationMs ? durationMs - elapsed : 0;
	}
};

struct Delivery
{
	ServiceTimer timer;
	void   (*cb)(const char *payload);
	char   payload[24];
	bool   active;
};

PhoneServiceDesc s_aServices[CPhoneServiceMgr::kMaxServices];
ServiceTimer s_aCooldowns[CPhoneServiceMgr::kMaxServices];
int32    s_numServices = 0;
Delivery s_aDeliveries[CPhoneServiceMgr::kMaxDeliveries];

CSprite2d s_bodySprite;
CSprite2d s_glassSprite;

uint32 s_unlockFlags = 0;
int32  s_screen = SCREEN_CLOSED;
int32  s_shownScreen = SCREEN_HOME;   // last open screen; still drawn while the phone slides away
float  s_slide = 0.0f;          // 0 = hidden, 1 = fully out

int32  s_cursor = 0;
int32  s_firstRow = 0;
int32  s_homeCursor = 0;        // cursor to restore when leaving a service
int32  s_curService = -1;       // index into s_aServices while on SCREEN_SERVICE
int32  s_page = 0;
int32  s_aHomeList[CPhoneServiceMgr::kMaxServices];
int32  s_numHome = 0;
PhoneSubItem s_aItems[CPhoneServiceMgr::kMaxSubItems];
int32  s_numItems = 0;

wchar  s_callLine1[32];
wchar  s_callLine2[32];
uint32 s_callEndMs = 0;
wchar  s_footerMsg[32];
uint32 s_footerEndMs = 0;
int32  s_flashKey = 0;          // 1..9
uint32 s_flashEndMs = 0;

uint32 s_lastUiMs = 0;
uint32 s_softBlockMs = 0;
uint32 s_lastLockedHintMs = 0;

// Input sampled by FilterPadInput.
uint32 s_keysRaw = 0;           // down this frame
uint32 s_keysPressed = 0;       // went down this frame
uint32 s_keysLatched = 0;       // owned keys still held since the phone had them

bool   s_bBribePending = false;
uint32 s_mechanicUnit = 0;   // the car on its way, as CGroundUnitMgr knows it; 0 for none

// ============================================================================
// Small helpers
// ============================================================================
int32
WLen(const wchar *s)
{
	int32 n = 0;
	while (s && s[n])
		n++;
	return n;
}

// Texts come from data/text.ini and can be longer than the screen's buffers. What does not fit is
// cut off in front of a '~' token rather than inside it: the font reads on until the next '~'.
void
WCopy(wchar *dst, int32 cap, const wchar *src)
{
	if (cap <= 0)
		return;
	int32 i = 0;
	int32 token = -1;   // where a token that is not closed yet starts
	for (; src && src[i] && i < cap - 1; i++) {
		dst[i] = src[i];
		if (src[i] == '~')
			token = token < 0 ? i : -1;
	}
	dst[token < 0 ? i : token] = 0;
}

void
WAppend(wchar *dst, int32 cap, const wchar *src)
{
	const int32 n = WLen(dst);
	WCopy(dst + n, cap - n, src);
}

void
WAppendAscii(wchar *dst, int32 cap, const char *src)
{
	int32 n = WLen(dst);
	for (; src && *src && n < cap - 1; src++)
		dst[n++] = (uint8)*src;
	dst[n] = 0;
}

void
SetFooterMsg(const wchar *msg, uint32 nowUi)
{
	WCopy(s_footerMsg, ARRAY_SIZE(s_footerMsg), msg);
	s_footerEndMs = nowUi + kFooterMsgMs;
}

int32
FindServiceIndex(const char *serviceId)
{
	if (!serviceId)
		return -1;
	for (int32 i = 0; i < s_numServices; i++) {
		if (strcmp(s_aServices[i].id, serviceId) == 0)
			return i;
	}
	return -1;
}

bool
IsServiceUnlocked(const PhoneServiceDesc &svc)
{
	return svc.isUnlocked != nil && svc.isUnlocked();
}

// ============================================================================
// Built-in contact: police insider (lowers the wanted level for cash)
// ============================================================================
CWanted *
GetPlayerWanted(void)
{
	CPlayerPed *ped = FindPlayerPed();
	return ped ? ped->m_pWanted : nil;
}

uint32
BribeCostFor(const char *itemId)
{
	return itemId && strcmp(itemId, "clear") == 0 ? kBribeCostClear : kBribeCostDown1;
}

bool
BribeIsUnlocked(void)
{
	return true;
}

const wchar *
BribeBadge(void)
{
	static wchar buf[12];
	const uint32 cooldown = CPhoneServiceMgr::GetCooldownMs("bribe");
	if (cooldown > 0) {
		char ascii[12];
		sprintf(ascii, "[%us]", (cooldown + 999) / 1000);
		buf[0] = 0;
		WAppendAscii(buf, ARRAY_SIZE(buf), ascii);
		return buf;
	}
	CWanted *wanted = GetPlayerWanted();
	if (!wanted || wanted->GetWantedLevel() == 0)
		return CForkText::Get("phone.badge.clean");
	return CForkText::Get("phone.badge.ready");
}

int32
BribePageCount(void)
{
	return 1;
}

int32
BribeBuildItems(int32 pageIdx, PhoneSubItem *outItems, int32 maxItems)
{
	if (pageIdx != 0 || maxItems < 2)
		return 0;
	CWanted *wanted = GetPlayerWanted();
	const int32 level = wanted ? wanted->GetWantedLevel() : 0;
	const int32 money = CWorld::Players[CWorld::PlayerInFocus].m_nMoney;
	const bool bFree = !s_bBribePending && CPhoneServiceMgr::GetCooldownMs("bribe") == 0;

	static const struct { const char *id; const char *textKey; } rows[2] = {
		{ "down1", "phone.bribe.down1" },
		{ "clear", "phone.bribe.clear" },
	};
	for (int32 i = 0; i < 2; i++) {
		PhoneSubItem &it = outItems[i];
		const uint32 cost = BribeCostFor(rows[i].id);
		strncpy(it.id, rows[i].id, sizeof(it.id) - 1);
		it.id[sizeof(it.id) - 1] = '\0';
		WCopy(it.label, ARRAY_SIZE(it.label), CForkText::Get(rows[i].textKey));
		char ascii[12];
		sprintf(ascii, "$%u", cost);
		it.badge[0] = 0;
		WAppendAscii(it.badge, ARRAY_SIZE(it.badge), ascii);
		it.cost = cost;
		it.enabled = bFree && level > 0 && money >= (int32)cost;
	}
	return 2;
}

void
BribeDeliver(const char *payload)
{
	s_bBribePending = false;
	const uint32 cost = BribeCostFor(payload);
	CPlayerInfo &pi = CWorld::Players[CWorld::PlayerInFocus];
	CWanted *wanted = GetPlayerWanted();
	// The money is taken here, not when the order is placed, so an order that gets lost
	// (wasted, busted, game saved and reloaded during the call) costs nothing.
	if (!wanted || !pi.m_pPed || pi.m_WBState != WBSTATE_PLAYING || pi.m_pPed->DyingOrDead() ||
	    pi.m_pPed->GetPedState() == PED_ARRESTED || pi.m_nMoney < (int32)cost) {
		CPhoneServiceMgr::ShowHelp("phone.help.bribe_failed");
		return;
	}
	const int32 level = wanted->GetWantedLevel();
	if (level == 0) {
		CPhoneServiceMgr::ShowHelp("phone.err.not_wanted");
		return;
	}
	const int32 newLevel = strcmp(payload, "clear") == 0 ? 0 : Max(level - 1, 0);
	wanted->CheatWantedLevel(newLevel);
	pi.m_nMoney -= (int32)cost;
	CPhoneServiceMgr::SetCooldown("bribe", kBribeCooldownMs);
	CPhoneServiceMgr::PlayUiSound("phone_delivered.wav");
	CPhoneServiceMgr::ShowHelp("phone.help.bribe_done");
}

bool
BribeInvoke(const char *itemId, wchar *outLine1, int32 l1Cap, wchar *outLine2, int32 l2Cap)
{
	CPlayerInfo &pi = CWorld::Players[CWorld::PlayerInFocus];
	CWanted *wanted = GetPlayerWanted();
	const uint32 cost = BribeCostFor(itemId);
	const char *err = nil;   // text key
	if (s_bBribePending)
		err = "phone.err.busy";
	else if (CPhoneServiceMgr::GetCooldownMs("bribe") > 0)
		err = "phone.err.cooldown";
	else if (!wanted || wanted->GetWantedLevel() == 0)
		err = "phone.err.not_wanted";
	else if (pi.m_nMoney < (int32)cost)
		err = "phone.err.no_money";
	else if (!CPhoneServiceMgr::ScheduleDelivery(kBribeDeliveryMs, BribeDeliver, itemId))
		err = "phone.err.busy";
	if (err) {
		WCopy(outLine1, l1Cap, CForkText::Get(err));
		return false;
	}
	s_bBribePending = true;
	WCopy(outLine1, l1Cap, CForkText::Get("phone.call.insider"));
	WCopy(outLine2, l2Cap, CForkText::Get("phone.call.hold"));
	return true;
}

// An order that was placed but not yet delivered is lost with the delivery queue.
void
BribeReset(void)
{
	s_bBribePending = false;
}

// ============================================================================
// Built-in contact: mechanic (brings a car to a road near the player)
// ============================================================================
bool
MechanicIsUnlocked(void)
{
	return true;
}

const wchar *
MechanicBadge(void)
{
	static wchar buf[12];
	if (s_mechanicUnit != 0)
		return CForkText::Get("phone.badge.coming");
	char ascii[12];
	const uint32 cooldown = CPhoneServiceMgr::GetCooldownMs("mechanic");
	if (cooldown > 0)
		sprintf(ascii, "[%us]", (cooldown + 999) / 1000);
	else
		sprintf(ascii, "$%u", kMechanicCost);
	buf[0] = 0;
	WAppendAscii(buf, ARRAY_SIZE(buf), ascii);
	return buf;
}

// Asked by the unit manager right before it makes the car.
bool
MechanicMayDeliver(void)
{
	return CWorld::Players[CWorld::PlayerInFocus].m_nMoney >= (int32)kMechanicCost;
}

void
MechanicEvent(uint32 unit, eGroundUnitEvent event, Dispatch::eRefusal)
{
	// A car that was delivered earlier is none of the phone's business any more.
	if (unit != s_mechanicUnit)
		return;
	s_mechanicUnit = 0;
	if (event == GROUNDUNIT_DELIVERED) {
		// The money is taken here, not when the order is placed, so an order that gets lost
		// (wasted, busted, a load during the call) costs nothing.
		CWorld::Players[CWorld::PlayerInFocus].m_nMoney -= (int32)kMechanicCost;
		CPhoneServiceMgr::SetCooldown("mechanic", kMechanicCooldownMs);
		CPhoneServiceMgr::PlayUiSound("phone_delivered.wav");
		CPhoneServiceMgr::ShowHelp("phone.help.car_delivered");
	} else if (event == GROUNDUNIT_FAILED) {
		CPhoneServiceMgr::ShowHelp("phone.help.car_failed");
	}
}

bool
MechanicInvoke(const char *, wchar *outLine1, int32 l1Cap, wchar *outLine2, int32 l2Cap)
{
	static const GroundUnitOrder order = {
		"mechanic", kMechanicModel, kMechanicDelayMs, kMechanicWaitMs, MechanicMayDeliver, MechanicEvent
	};
	const wchar *err = nil;
	if (s_mechanicUnit != 0)
		err = CForkText::Get("phone.err.busy");
	else if (CPhoneServiceMgr::GetCooldownMs("mechanic") > 0)
		err = CForkText::Get("phone.err.mechanic_busy");
	else if (!MechanicMayDeliver())
		err = CForkText::Get("phone.err.no_money");
	else {
		// The place is looked for now: where no car can be brought, the call costs nothing.
		Dispatch::eRefusal why = Dispatch::REFUSE_NONE;
		s_mechanicUnit = CGroundUnitMgr::Order(order, &why);
		if (s_mechanicUnit == 0)
			err = CDeliveryPoint::RefusalText(why);
	}
	if (err) {
		WCopy(outLine1, l1Cap, err);
		return false;
	}
	WCopy(outLine1, l1Cap, CForkText::Get("phone.call.mechanic"));
	WCopy(outLine2, l2Cap, CForkText::Get("phone.call.hold"));
	return true;
}

// The unit manager forgets its orders with the session as well.
void
MechanicReset(void)
{
	s_mechanicUnit = 0;
}

void
RegisterBuiltinServices(void)
{
	static const PhoneServiceDesc mechanic = {
		"mechanic", "phone.mechanic", false,
		MechanicIsUnlocked, MechanicBadge, nil, nil, nil, MechanicInvoke,
		nil, MechanicReset
	};
	static const PhoneServiceDesc bribe = {
		"bribe", "phone.bribe", false,
		BribeIsUnlocked, BribeBadge, BribePageCount, nil, BribeBuildItems, BribeInvoke,
		nil, BribeReset
	};
	CPhoneServiceMgr::RegisterService(mechanic);
	CPhoneServiceMgr::RegisterService(bribe);
	CSellerTruck::RegisterPhoneService();
}

// ============================================================================
// Gate: may the phone be used right now?
// ============================================================================
int32
GetPhoneBlock(void)
{
	// 1. The game and the other UIs: nothing of what the phone's rule in UiFocusRules.h names
	// is in the way, and while it is open no other UI has opened over it.
	if (s_screen != SCREEN_CLOSED ? !CUiFocus::MayStay(UIFOCUS_PHONE) : !CUiFocus::MayOpen(UIFOCUS_PHONE))
		return PHONE_BLOCK_HARD;

	// 2. Session layer: alive, not busted, not driving an RC vehicle.
	const CPlayerInfo &pi = CWorld::Players[CWorld::PlayerInFocus];
	if (pi.m_WBState != WBSTATE_PLAYING || pi.m_pRemoteVehicle != nil)
		return PHONE_BLOCK_HARD;

	// 3. Character layer.
	CPlayerPed *ped = FindPlayerPed();
	if (!ped || ped->bIsDrowning)
		return PHONE_BLOCK_HARD;

	if (ped->bInVehicle) {
		CVehicle *veh = ped->m_pMyVehicle;
		if (!veh || veh->bIsDrowning || veh->GetStatus() == STATUS_WRECKED)
			return PHONE_BLOCK_HARD;
		// The arrow keys and the mouse fly the aircraft.
		if (veh->IsRealPlane() || veh->IsRealHeli() || CVehicle::IsFixedWingAircraft(veh))
			return PHONE_BLOCK_HARD;
		if (ped->m_nPedState != PED_DRIVING && ped->m_nPedState != PED_PASSENGER)
			return PHONE_BLOCK_HARD;
		return PHONE_OK;
	}

	// On foot: IsPedInControl() already rejects falling, getting up, entering or leaving a car,
	// arrest, death and every other state above PED_STATES_NO_AI.
	if (!ped->IsPedInControl()) {
		if (ped->m_nPedState <= PED_STATES_NO_AI && ped->m_fHealth > 0.0f)
			return PHONE_BLOCK_SOFT;   // only bIsInTheAir / bIsLanding
		return PHONE_BLOCK_HARD;
	}

	switch (ped->m_nPedState) {
	case PED_AIM_GUN:
	case PED_ATTACK:
	case PED_FIGHT:
	case PED_SNIPER_MODE:
	case PED_ROCKET_MODE:
	case PED_ANSWER_MOBILE:
	case PED_FACE_PHONE:
	case PED_MAKE_CALL:
	case PED_ON_FIRE:
		return PHONE_BLOCK_HARD;
	default:
		return PHONE_OK;
	}
}

// ============================================================================
// Lists and input
// ============================================================================
void
RefreshLists(void)
{
	s_numHome = 0;
	for (int32 i = 0; i < s_numServices; i++) {
		if (s_aServices[i].hideWhenLocked && !IsServiceUnlocked(s_aServices[i]))
			continue;
		s_aHomeList[s_numHome++] = i;
	}

	s_numItems = 0;
	if (s_screen == SCREEN_SERVICE) {
		const bool bValid = s_curService >= 0 && s_curService < s_numServices &&
		                    IsServiceUnlocked(s_aServices[s_curService]) &&
		                    s_aServices[s_curService].buildPageItems != nil;
		if (!bValid) {
			s_screen = SCREEN_HOME;
			s_cursor = s_homeCursor;
			s_firstRow = 0;
		} else {
			const int32 n = s_aServices[s_curService].buildPageItems(s_page, s_aItems, CPhoneServiceMgr::kMaxSubItems);
			s_numItems = Clamp(n, 0, (int32)CPhoneServiceMgr::kMaxSubItems);
		}
	}

	const int32 count = s_screen == SCREEN_SERVICE ? s_numItems : s_numHome;
	s_cursor = count > 0 ? Clamp(s_cursor, 0, count - 1) : 0;
	if (s_cursor < s_firstRow)
		s_firstRow = s_cursor;
	if (s_cursor >= s_firstRow + kVisibleRows)
		s_firstRow = s_cursor - kVisibleRows + 1;
	s_firstRow = Clamp(s_firstRow, 0, Max(count - kVisibleRows, 0));
}

int32
GetServicePageCount(const PhoneServiceDesc &svc)
{
	return svc.getPageCount ? svc.getPageCount() : 0;
}

void
InvokeService(const PhoneServiceDesc &svc, const char *itemId, uint32 nowUi)
{
	wchar line1[32] = { 0 };
	wchar line2[32] = { 0 };
	if (svc.onInvoke && svc.onInvoke(itemId, line1, ARRAY_SIZE(line1), line2, ARRAY_SIZE(line2))) {
		WCopy(s_callLine1, ARRAY_SIZE(s_callLine1), line1);
		WCopy(s_callLine2, ARRAY_SIZE(s_callLine2), line2);
		s_screen = SCREEN_CALL;
		s_callEndMs = nowUi + kCallScreenMs;
		CPhoneServiceMgr::PlayUiSound("phone_dial_connect.wav");
	} else {
		CPhoneServiceMgr::PlayUiSound("phone_error.wav");
		SetFooterMsg(line1[0] ? line1 : CForkText::Get("phone.err.unavailable"), nowUi);
	}
}

void
ActivateCursor(uint32 nowUi)
{
	if (s_screen == SCREEN_HOME) {
		if (s_cursor >= s_numHome)
			return;
		const int32 svcIdx = s_aHomeList[s_cursor];
		const PhoneServiceDesc &svc = s_aServices[svcIdx];
		if (!IsServiceUnlocked(svc)) {
			CPhoneServiceMgr::PlayUiSound("phone_error.wav");
			SetFooterMsg(CForkText::Get("phone.err.not_open"), nowUi);
			return;
		}
		if (GetServicePageCount(svc) > 0 && svc.buildPageItems) {
			s_homeCursor = s_cursor;
			s_curService = svcIdx;
			s_page = 0;
			s_cursor = 0;
			s_firstRow = 0;
			s_screen = SCREEN_SERVICE;
			CPhoneServiceMgr::PlayUiSound("phone_nav.wav");
		} else {
			InvokeService(svc, "", nowUi);
		}
	} else if (s_screen == SCREEN_SERVICE) {
		if (s_cursor >= s_numItems)
			return;
		const PhoneSubItem &item = s_aItems[s_cursor];
		if (!item.enabled) {
			CPhoneServiceMgr::PlayUiSound("phone_error.wav");
			SetFooterMsg(CForkText::Get("phone.err.unavailable"), nowUi);
			return;
		}
		InvokeService(s_aServices[s_curService], item.id, nowUi);
	}
}

void
ProcessInput(uint32 pressed, uint32 nowUi)
{
	if (pressed & PK_ESC) {
		CBrickPhoneUI::Close();
		return;
	}
	if (s_screen == SCREEN_CALL) {
		if (pressed & (PK_BACK | PK_RMB))
			CBrickPhoneUI::Close();
		return;
	}

	const int32 count = s_screen == SCREEN_SERVICE ? s_numItems : s_numHome;

	if (pressed & (PK_BACK | PK_RMB)) {
		if (s_screen == SCREEN_SERVICE) {
			s_screen = SCREEN_HOME;
			s_cursor = s_homeCursor;
			s_firstRow = 0;
			CPhoneServiceMgr::PlayUiSound("phone_nav.wav");
		} else {
			CBrickPhoneUI::Close();
		}
		return;
	}

	if (count > 0 && (pressed & (PK_UP | PK_WHEELUP))) {
		s_cursor = (s_cursor + count - 1) % count;
		CPhoneServiceMgr::PlayUiSound("phone_nav.wav");
	} else if (count > 0 && (pressed & (PK_DOWN | PK_WHEELDN))) {
		s_cursor = (s_cursor + 1) % count;
		CPhoneServiceMgr::PlayUiSound("phone_nav.wav");
	}

	if (s_screen == SCREEN_SERVICE && (pressed & (PK_LEFT | PK_RIGHT))) {
		const int32 pages = GetServicePageCount(s_aServices[s_curService]);
		if (pages > 1) {
			s_page = (s_page + ((pressed & PK_RIGHT) ? 1 : pages - 1)) % pages;
			s_cursor = 0;
			s_firstRow = 0;
			CPhoneServiceMgr::PlayUiSound("phone_nav.wav");
			return;   // the item list is rebuilt next frame
		}
	}

	if (pressed & PK_DIGITS) {
		int32 digit = 1;
		while (digit < 9 && !(pressed & (PK_DIGIT1 << (digit - 1))))
			digit++;
		char wav[24];
		sprintf(wav, "phone_key_%d.wav", digit);
		CPhoneServiceMgr::PlayUiSound(wav);
		s_flashKey = digit;
		s_flashEndMs = nowUi + kKeyFlashMs;
		if (digit <= count) {
			s_cursor = digit - 1;
			ActivateCursor(nowUi);
		}
		return;
	}

	if (pressed & (PK_ENTER | PK_LMB))
		ActivateCursor(nowUi);
}

void
OpenPhone(void)
{
	s_screen = SCREEN_HOME;
	s_shownScreen = SCREEN_HOME;
	s_cursor = 0;
	s_firstRow = 0;
	s_homeCursor = 0;
	s_curService = -1;
	s_page = 0;
	s_softBlockMs = 0;
	s_footerEndMs = 0;
	s_flashEndMs = 0;
	CUiFocus::Take(UIFOCUS_PHONE);
	CPhoneServiceMgr::PlayUiSound("phone_open.wav");
}

void
LoadResources(void)
{
	if (s_bodySprite.m_pTexture && s_glassSprite.m_pTexture)
		return;

	int32 slot = CTxdStore::FindTxdSlot("phone");
	if (slot == -1) {
		// CTxdStore::LoadTxd(slot, filename) retries forever on a missing file, so probe first.
		RwStream *probe = RwStreamOpen(rwSTREAMFILENAME, rwSTREAMREAD, "MODELS/PHONE.TXD");
		if (probe == nil) {
			debug("BrickPhone: models/phone.txd not found, the phone body will not be drawn\n");
			return;
		}
		RwStreamClose(probe, nil);
		slot = CTxdStore::AddTxdSlot("phone");
		if (!CTxdStore::LoadTxd(slot, "MODELS/PHONE.TXD")) {
			debug("BrickPhone: models/phone.txd could not be read\n");
			CTxdStore::RemoveTxdSlot(slot);
			return;
		}
		CTxdStore::AddRef(slot);
	}
	CTxdStore::PushCurrentTxd();
	CTxdStore::SetCurrentTxd(slot);
	s_bodySprite.SetTexture("phone_body");
	s_glassSprite.SetTexture("phone_glass");
	CTxdStore::PopCurrentTxd();
}

void
ResetState(void)
{
	// s_unlockFlags is save state: the 'PHON' chunk resets and restores it (ResetSaveState, LoadChunk).
	s_screen = SCREEN_CLOSED;
	CUiFocus::Release(UIFOCUS_PHONE);
	s_slide = 0.0f;
	s_cursor = s_firstRow = s_homeCursor = s_page = 0;
	s_curService = -1;
	s_numHome = s_numItems = 0;
	s_callLine1[0] = s_callLine2[0] = s_footerMsg[0] = 0;
	s_callEndMs = s_footerEndMs = s_flashEndMs = 0;
	s_flashKey = 0;
	s_softBlockMs = 0;
	s_lastLockedHintMs = 0;
	s_lastUiMs = CTimer::GetTimeInMillisecondsPauseMode();
	s_keysPressed = 0;
	// Each service clears its own state in onReset (CPhoneServiceMgr::Init / Shutdown).
	// s_keysRaw and s_keysLatched describe the physical keys and stay as they are.
}

// ============================================================================
// Drawing helpers
// ============================================================================
void
SetLcdFont(float linePx, const CRGBA &col)
{
	const float cell = linePx * kCellFill;
	CFont::SetFontStyle(FONT_STANDARD);
	CFont::SetScale(cell / 32.0f * kGlyphAspect, cell / 20.0f);
	CFont::SetColor(col);
}

float
LcdTextY(float lineTop, float linePx)
{
	return lineTop + linePx * (1.0f - kCellFill) * 0.5f;
}

void
PrintLeft(float x, float y, float wrapX, const wchar *s)
{
	CFont::SetCentreOff();
	CFont::SetRightJustifyOff();
	CFont::SetWrapx(wrapX);
	CFont::PrintString(x, y, (wchar *)s);
}

void
PrintRight(float xRight, float y, float leftLimit, const wchar *s)
{
	CFont::SetCentreOff();
	CFont::SetRightJustifyOn();
	CFont::SetRightJustifyWrap(leftLimit);
	CFont::PrintString(xRight, y, (wchar *)s);
	CFont::SetRightJustifyOff();
}

void
PrintCentre(float xMid, float y, float width, const wchar *s)
{
	CFont::SetRightJustifyOff();
	CFont::SetCentreOn();
	CFont::SetCentreSize(width);
	CFont::PrintString(xMid, y, (wchar *)s);
	CFont::SetCentreOff();
}

void
SetSpriteStates(void)
{
	RwRenderStateSet(rwRENDERSTATEZTESTENABLE, (void *)FALSE);
	RwRenderStateSet(rwRENDERSTATEZWRITEENABLE, (void *)FALSE);
	RwRenderStateSet(rwRENDERSTATEFOGENABLE, (void *)FALSE);
	RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, (void *)TRUE);
	RwRenderStateSet(rwRENDERSTATESRCBLEND, (void *)rwBLENDSRCALPHA);
	RwRenderStateSet(rwRENDERSTATEDESTBLEND, (void *)rwBLENDINVSRCALPHA);
	RwRenderStateSet(rwRENDERSTATETEXTUREFILTER, (void *)rwFILTERLINEAR);
	RwRenderStateSet(rwRENDERSTATETEXTUREADDRESS, (void *)rwTEXTUREADDRESSCLAMP);
}

} // namespace

// ============================================================================
// CPhoneServiceMgr
// ============================================================================
void
CPhoneServiceMgr::Init(void)
{
	s_numServices = 0;
	memset(s_aCooldowns, 0, sizeof(s_aCooldowns));
	memset(s_aDeliveries, 0, sizeof(s_aDeliveries));
	RegisterBuiltinServices();
	// The deliveries were just dropped, so whatever a service was waiting for will not arrive.
	for (int32 i = 0; i < s_numServices; i++)
		if (s_aServices[i].onReset)
			s_aServices[i].onReset();
}

void
CPhoneServiceMgr::Shutdown(void)
{
	for (int32 i = 0; i < s_numServices; i++)
		if (s_aServices[i].onReset)
			s_aServices[i].onReset();
	s_numServices = 0;
	memset(s_aDeliveries, 0, sizeof(s_aDeliveries));
}

void
CPhoneServiceMgr::Update(void)
{
	if (CReplay::IsPlayingBack())
		return;
	const uint32 now = CTimer::GetTimeInMilliseconds();
	const bool paused = CDeliveryPoint::ServicesPaused();
	for (int32 i = 0; i < s_numServices; i++)
		if (s_aCooldowns[i].Remaining(now) == 0)
			s_aCooldowns[i].durationMs = 0;
	for (int32 i = 0; i < kMaxDeliveries; i++) {
		Delivery &d = s_aDeliveries[i];
		if (!d.active)
			continue;
		if (paused) {
			const uint32 frame = now - CTimer::GetPreviousTimeInMilliseconds();
			d.timer.startMs += Min(frame, now - d.timer.startMs);
			continue;
		}
		if (d.timer.Remaining(now))
			continue;
		// Copy first: the callback may schedule into this slot again.
		void (*cb)(const char *) = d.cb;
		char payload[sizeof(d.payload)];
		memcpy(payload, d.payload, sizeof(payload));
		d.active = false;
		if (cb)
			cb(payload);
	}
	if (paused)
		return;
	for (int32 i = 0; i < s_numServices; i++)
		if (s_aServices[i].onUpdate)
			s_aServices[i].onUpdate();
}

bool
CPhoneServiceMgr::RegisterService(const PhoneServiceDesc &desc)
{
	if (!desc.id || !desc.nameKey || s_numServices >= kMaxServices || FindServiceIndex(desc.id) != -1)
		return false;
	s_aCooldowns[s_numServices] = {};
	s_aServices[s_numServices++] = desc;
	return true;
}

int32
CPhoneServiceMgr::GetServiceCount(void)
{
	return s_numServices;
}

const PhoneServiceDesc *
CPhoneServiceMgr::GetService(int32 idx)
{
	return idx >= 0 && idx < s_numServices ? &s_aServices[idx] : nil;
}

bool
CPhoneServiceMgr::ScheduleDelivery(uint32 delayMs, void (*cb)(const char *payload), const char *payload)
{
	if (!cb)
		return false;
	for (int32 i = 0; i < kMaxDeliveries; i++) {
		Delivery &d = s_aDeliveries[i];
		if (d.active)
			continue;
		d.timer = { CTimer::GetTimeInMilliseconds(), delayMs };
		d.cb = cb;
		strncpy(d.payload, payload ? payload : "", sizeof(d.payload) - 1);
		d.payload[sizeof(d.payload) - 1] = '\0';
		d.active = true;
		return true;
	}
	return false;
}

void
CPhoneServiceMgr::SetCooldown(const char *serviceId, uint32 durationMs)
{
	const int32 idx = FindServiceIndex(serviceId);
	if (idx != -1)
		s_aCooldowns[idx] = { CTimer::GetTimeInMilliseconds(), durationMs };
}

uint32
CPhoneServiceMgr::GetCooldownMs(const char *serviceId)
{
	const int32 idx = FindServiceIndex(serviceId);
	if (idx == -1)
		return 0;
	return s_aCooldowns[idx].Remaining(CTimer::GetTimeInMilliseconds());
}

void
CPhoneServiceMgr::PlayUiSound(const char *wavName)
{
	GameAudio::PlayUiSound(wavName, kUiSoundGain);
}

void
CPhoneServiceMgr::ShowHelp(const char *textKey)
{
	CHud::SetHelpMessage(CForkText::Get(textKey), true);
}

// ============================================================================
// CBrickPhoneUI
// ============================================================================
void
CBrickPhoneUI::Init(void)
{
	LoadResources();
	ResetState();
	CPhoneServiceMgr::Init();
}

void
CBrickPhoneUI::Shutdown(void)
{
	s_bodySprite.Delete();
	s_glassSprite.Delete();
	const int32 slot = CTxdStore::FindTxdSlot("phone");
	if (slot != -1)
		CTxdStore::RemoveTxdSlot(slot);
	ResetState();
	CPhoneServiceMgr::Shutdown();
}

bool
CBrickPhoneUI::IsOpen(void)
{
	return s_screen != SCREEN_CLOSED;
}

bool
CBrickPhoneUI::IsUnlocked(void)
{
#ifdef USE_DEBUG_SCRIPT_LOADER
	// freeroam_miami.scm and main_d.scm have no story missions to unlock it.
	if (CTheScripts::ScriptToLoad != 0)
		return true;
#endif
	return (s_unlockFlags & PHONE_UNLOCK_LAW2) != 0;
}

void
CBrickPhoneUI::OnMissionPassed(const char *missionKey)
{
	// The key comes straight from the script and is not always 0-terminated.
	if (!missionKey || strncmp(missionKey, "LAW_2", KEY_LENGTH_IN_SCRIPT) != 0)
		return;
	if (s_unlockFlags & PHONE_UNLOCK_LAW2)
		return;
	s_unlockFlags |= PHONE_UNLOCK_LAW2;
	CPhoneServiceMgr::PlayUiSound("phone_delivered.wav");
	CPhoneServiceMgr::ShowHelp("phone.help.unlocked");
}

void
CBrickPhoneUI::Close(void)
{
	if (s_screen == SCREEN_CLOSED)
		return;
	s_screen = SCREEN_CLOSED;
	CUiFocus::Release(UIFOCUS_PHONE);
	CPhoneServiceMgr::PlayUiSound("phone_close.wav");
}

void
CBrickPhoneUI::ForceClose(void)
{
	s_screen = SCREEN_CLOSED;
	CUiFocus::Release(UIFOCUS_PHONE);
	s_slide = 0.0f;
}

void
CBrickPhoneUI::FilterPadInput(void)
{
	CKeyboardState &keys = CPad::NewKeyState;
	CMouseControllerState &mouse = CPad::NewMouseControllerState;

	uint32 raw = 0;
	if (keys.UP)     raw |= PK_UP;
	if (keys.DOWN)   raw |= PK_DOWN;
	if (keys.LEFT)   raw |= PK_LEFT;
	if (keys.RIGHT)  raw |= PK_RIGHT;
	if (keys.ENTER || keys.EXTENTER) raw |= PK_ENTER;
	if (keys.BACKSP) raw |= PK_BACK;
	if (keys.ESC)    raw |= PK_ESC;
	if (keys.VK_KEYS['T'] || keys.VK_KEYS['t']) raw |= PK_TOGGLE;
	if (mouse.LMB)     raw |= PK_LMB;
	if (mouse.RMB)     raw |= PK_RMB;
	if (mouse.WHEELUP) raw |= PK_WHEELUP;
	if (mouse.WHEELDN) raw |= PK_WHEELDN;
	for (int32 d = 0; d < 9; d++) {
		if (keys.VK_KEYS['1' + d])
			raw |= PK_DIGIT1 << d;
	}

	s_keysPressed = raw & ~s_keysRaw;
	s_keysRaw = raw;

	// Update() does not run while the game is paused, so a menu that opens over the phone
	// (lost focus, save pickup) has to be caught here, or the phone would keep the menu's keys.
	if (s_screen != SCREEN_CLOSED && (FrontEndMenuManager.m_bMenuActive || CTimer::GetIsPaused()))
		ForceClose();

	// A key the phone used stays hidden from the game until it is released once.
	// Without this, the Enter that confirms an order would also throw the player out of the car.
	if (s_screen != SCREEN_CLOSED)
		s_keysLatched |= raw & PK_OWNED;
	s_keysLatched &= raw;

	const uint32 hide = s_keysLatched;
	if (hide == 0)
		return;
	if (hide & PK_UP)     keys.UP = 0;
	if (hide & PK_DOWN)   keys.DOWN = 0;
	if (hide & PK_LEFT)   keys.LEFT = 0;
	if (hide & PK_RIGHT)  keys.RIGHT = 0;
	if (hide & PK_ENTER)  keys.ENTER = keys.EXTENTER = 0;
	if (hide & PK_BACK)   keys.BACKSP = 0;
	if (hide & PK_ESC)    keys.ESC = 0;
	if (hide & PK_LMB)     mouse.LMB = false;
	if (hide & PK_RMB)     mouse.RMB = false;
	if (hide & PK_WHEELUP) mouse.WHEELUP = false;
	if (hide & PK_WHEELDN) mouse.WHEELDN = false;
	for (int32 d = 0; d < 9; d++) {
		if (hide & (PK_DIGIT1 << d))
			keys.VK_KEYS['1' + d] = 0;
	}
}

void
CBrickPhoneUI::Update(void)
{
	// UI animation runs on the unscaled clock so slow motion does not stretch it.
	const uint32 nowUi = CTimer::GetTimeInMillisecondsPauseMode();
	const uint32 dtUi = Min(nowUi - s_lastUiMs, (uint32)100);
	s_lastUiMs = nowUi;

	CPhoneServiceMgr::Update();

	const uint32 pressed = s_keysPressed;
	s_keysPressed = 0;

	const int32 block = GetPhoneBlock();
	if (s_screen != SCREEN_CLOSED) {
		if (block == PHONE_BLOCK_HARD) {
			ForceClose();
		} else if (block == PHONE_BLOCK_SOFT) {
			s_softBlockMs += dtUi;
			if (s_softBlockMs > kSoftBlockMs)
				ForceClose();
		} else {
			s_softBlockMs = 0;
		}
	}

	if (pressed & PK_TOGGLE) {
		if (s_screen != SCREEN_CLOSED) {
			Close();
		} else if (block == PHONE_OK) {
			if (IsUnlocked()) {
				OpenPhone();
			} else if (nowUi - s_lastLockedHintMs > kLockedHintMs || s_lastLockedHintMs == 0) {
				s_lastLockedHintMs = nowUi;
				CPhoneServiceMgr::ShowHelp("phone.help.locked");
			}
		}
		// Otherwise ignore it silently: no sound over cutscenes, falls or arrests.
	} else if (s_screen != SCREEN_CLOSED) {
		RefreshLists();
		ProcessInput(pressed, nowUi);
	}

	if (s_screen == SCREEN_CALL && (int32)(nowUi - s_callEndMs) >= 0)
		Close();
	if (s_screen != SCREEN_CLOSED) {
		RefreshLists();   // keep the lists valid for Draw()
		s_shownScreen = s_screen;
	}

	const float step = (float)dtUi / (float)kSlideMs;
	if (s_screen != SCREEN_CLOSED)
		s_slide = Min(s_slide + step, 1.0f);
	else
		s_slide = Max(s_slide - step, 0.0f);
}

void
CBrickPhoneUI::Draw(void)
{
	if (s_slide <= 0.001f)
		return;

	const uint32 nowUi = CTimer::GetTimeInMillisecondsPauseMode();
	const float k = SCREEN_HEIGHT / kRefHeight;
	const float bodyW = kBodyW * k;
	const float bodyH = kBodyH * k;
	const float bodyX = SCREEN_WIDTH - kMarginRight * k - bodyW;
	const float openY = SCREEN_HEIGHT - bodyH + kBottomTuck * k;
	const float closedY = SCREEN_HEIGHT + 2.0f;
	const float t = s_slide * s_slide * (3.0f - 2.0f * s_slide);
	const float bodyY = closedY + (openY - closedY) * t;

	const float lx0 = bodyX + kLcdU0 * bodyW;
	const float ly0 = bodyY + kLcdV0 * bodyH;
	const float lx1 = bodyX + kLcdU1 * bodyW;
	const float ly1 = bodyY + kLcdV1 * bodyH;
	const float lcdW = lx1 - lx0;
	const float lcdH = ly1 - ly0;
	const float ix0 = lx0 + kPadX * lcdW;
	const float ix1 = lx1 - kPadX * lcdW;
	const float iy0 = ly0 + kPadTop * lcdH;
	const float innerH = lcdH * (1.0f - kPadTop - kPadBottom);
	const float hStatus = kLineStatus * innerH;
	const float hTitle = kLineTitle * innerH;
	const float hRow = kLineRow * innerH;
	const float hFooter = kLineFooter * innerH;
	const float yStatus = iy0;
	const float yTitle = yStatus + hStatus;
	const float yRows = yTitle + hTitle;
	const float yFooter = yRows + hRow * kVisibleRows;

	// Text queued by earlier HUD code must not end up under the phone glass.
	CFont::DrawFonts();

	RwUInt32 prevFilter = rwFILTERNEAREST;
	RwRenderStateGet(rwRENDERSTATETEXTUREFILTER, &prevFilter);

	// Layer 0: LCD background, scanlines, text.
	CSprite2d::DrawRect(CRect(lx0, ly0, lx1, ly1), kColLcd);
	if (kScanlineAlpha > 0) {
		const float pitch = 3.0f * k;
		for (float y = ly0; y < ly1; y += pitch)
			CSprite2d::DrawRect(CRect(lx0, y, lx1, Min(y + k, ly1)), CRGBA(0, 0, 0, kScanlineAlpha));
	}

	CFont::SetBackgroundOff();
	CFont::SetBackGroundOnlyTextOff();
	CFont::SetPropOn();
	CFont::SetJustifyOff();
	CFont::SetDropShadowPosition(0);

	wchar buf[48];
	char ascii[24];

	// Status line: SIG + signal bars on the left, game clock on the right.
	SetLcdFont(hStatus, kColAmberDim);
	buf[0] = 0;
	WAppendAscii(buf, ARRAY_SIZE(buf), "SIG");
	PrintLeft(ix0, LcdTextY(yStatus, hStatus), ix1, buf);
	sprintf(ascii, "%02d:%02d", CClock::GetHours(), CClock::GetMinutes());
	buf[0] = 0;
	WAppendAscii(buf, ARRAY_SIZE(buf), ascii);
	PrintRight(ix1, LcdTextY(yStatus, hStatus), ix0, buf);
	for (int32 i = 0; i < 4; i++) {
		const float bx = ix0 + lcdW * (0.17f + 0.030f * i);
		const float bh = hStatus * (0.25f + 0.17f * i);
		const float by = yStatus + hStatus * 0.86f;
		CSprite2d::DrawRect(CRect(bx, by - bh, bx + lcdW * 0.020f, by), kColAmberDim);
	}

	if (s_shownScreen == SCREEN_CALL) {
		SetLcdFont(hRow, kColAmber);
		PrintCentre((ix0 + ix1) * 0.5f, LcdTextY(yRows + hRow * 0.8f, hRow), ix1 - ix0, s_callLine1);
		SetLcdFont(hRow, kColAmberDim);
		PrintCentre((ix0 + ix1) * 0.5f, LcdTextY(yRows + hRow * 2.0f, hRow), ix1 - ix0, s_callLine2);
	} else {
		const bool bService = s_shownScreen == SCREEN_SERVICE && s_curService >= 0 && s_curService < s_numServices;
		const int32 count = bService ? s_numItems : s_numHome;

		// Title line: screen name on the left, cursor position on the right.
		const wchar *title = CForkText::Get("phone.contacts");
		if (bService) {
			const PhoneServiceDesc &svc = s_aServices[s_curService];
			title = CForkText::Get(svc.nameKey);
			if (svc.getPageTitle) {
				const wchar *pageTitle = svc.getPageTitle(s_page);
				if (pageTitle)
					title = pageTitle;
			}
		}
		SetLcdFont(hTitle, kColAmber);
		PrintLeft(ix0, LcdTextY(yTitle, hTitle), ix1, title);
		if (count > 0) {
			sprintf(ascii, "%d/%d", s_cursor + 1, count);
			buf[0] = 0;
			WAppendAscii(buf, ARRAY_SIZE(buf), ascii);
			PrintRight(ix1, LcdTextY(yTitle, hTitle), ix0, buf);
		}
		CSprite2d::DrawRect(CRect(ix0, yRows - k, ix1, yRows), kColAmberDim);

		// Rows.
		for (int32 v = 0; v < kVisibleRows; v++) {
			const int32 idx = s_firstRow + v;
			if (idx >= count)
				break;
			const float rowTop = yRows + hRow * v;
			const bool bSelected = idx == s_cursor;

			const wchar *label = nil;
			const wchar *badge = nil;
			bool bEnabled = true;
			if (bService) {
				const PhoneSubItem &item = s_aItems[idx];
				label = item.label;
				badge = item.badge;
				bEnabled = item.enabled;
			} else {
				const PhoneServiceDesc &svc = s_aServices[s_aHomeList[idx]];
				label = CForkText::Get(svc.nameKey);
				bEnabled = IsServiceUnlocked(svc);
				if (!bEnabled)
					badge = CForkText::Get("phone.badge.not_open");
				else if (svc.getStatusBadge)
					badge = svc.getStatusBadge();
			}

			CRGBA col = bEnabled ? kColAmber : kColAmberDim;
			if (bSelected) {
				CSprite2d::DrawRect(CRect(ix0 - 2.0f * k, rowTop, ix1 + 2.0f * k, rowTop + hRow), col);
				col = kColLcd;
			}
			SetLcdFont(hRow, col);
			sprintf(ascii, "%d. ", idx + 1);
			buf[0] = 0;
			WAppendAscii(buf, ARRAY_SIZE(buf), ascii);
			WAppend(buf, ARRAY_SIZE(buf), label);
			PrintLeft(ix0, LcdTextY(rowTop, hRow), ix1, buf);
			if (badge && badge[0])
				PrintRight(ix1, LcdTextY(rowTop, hRow), ix0, badge);
		}

		// Footer: only show a short message after an error (no idle key hint).
		if (s_footerMsg[0] && (int32)(nowUi - s_footerEndMs) < 0) {
			SetLcdFont(hFooter, kColAmber);
			PrintLeft(ix0, LcdTextY(yFooter, hFooter), ix1, s_footerMsg);
		}
	}

	// The text has to reach the screen before the glass and the body cover it.
	CFont::DrawFonts();

	// Layer 1: glass highlight. Layer 2: body (the screen opening is transparent).
	SetSpriteStates();
	if (s_glassSprite.m_pTexture)
		s_glassSprite.Draw(CRect(lx0, ly0, lx1, ly1), CRGBA(255, 255, 255, 255));
	if (s_bodySprite.m_pTexture)
		s_bodySprite.Draw(CRect(bodyX, bodyY, bodyX + bodyW, bodyY + bodyH), CRGBA(255, 255, 255, 255));

	// Layer 3: LED (amber idle, green during a call) and the 90 ms key flash.
	const float ledX = bodyX + kLedU * bodyW;
	const float ledY = bodyY + kLedV * bodyH;
	const float ledR = 3.5f * k;
	CSprite2d::DrawRect(CRect(ledX - ledR, ledY - ledR, ledX + ledR, ledY + ledR),
		s_shownScreen == SCREEN_CALL ? CRGBA(70, 255, 100, 230) : CRGBA(255, 150, 30, 200));
	if (s_flashKey >= 1 && s_flashKey <= 9 && (int32)(nowUi - s_flashEndMs) < 0) {
		const float cx = bodyX + kKeyU[(s_flashKey - 1) % 3] * bodyW;
		const float cy = bodyY + kKeyV[(s_flashKey - 1) / 3] * bodyH;
		CSprite2d::DrawRect(CRect(cx - kKeyHalfW * bodyW, cy - kKeyHalfH * bodyH,
			cx + kKeyHalfW * bodyW, cy + kKeyHalfH * bodyH), CRGBA(255, 255, 255, 80));
	}

	RwRenderStateSet(rwRENDERSTATETEXTURERASTER, nil);
	RwRenderStateSet(rwRENDERSTATETEXTUREFILTER, (void *)(uintptr_t)prevFilter);
}

// ============================================================================
// Save chunk 'PHON' v1: unlockFlags (u32) = 4 bytes.
// Later versions append fields; LoadChunk reads what the saved version has.
// ============================================================================
void
CBrickPhoneUI::SaveChunk(CSaveWriter &w)
{
	w.PutU32(s_unlockFlags);
}

bool
CBrickPhoneUI::LoadChunk(uint16 version, CSaveReader &r)
{
	uint32 flags = 0;
	if (!r.GetU32(flags))
		return false;
	s_unlockFlags = flags;
	return true;
}

void
CBrickPhoneUI::ResetSaveState(void)
{
	s_unlockFlags = 0;
}

void
CBrickPhoneUI::OnChunkMissing(void)
{
	// A save without a usable phone chunk keeps the phone available.
	s_unlockFlags |= PHONE_UNLOCK_LAW2;
}

#ifdef DEBUGMENU
void
CBrickPhoneUI::RegisterDebugMenu(void)
{
	DebugMenuAddCmd("Debug", "Unlock Brick Phone", []() { s_unlockFlags |= PHONE_UNLOCK_LAW2; });
	DebugMenuAddCmd("Debug", "Lock Brick Phone", []() { s_unlockFlags &= ~(uint32)PHONE_UNLOCK_LAW2; CBrickPhoneUI::ForceClose(); });
}
#endif

#endif // BRICK_PHONE

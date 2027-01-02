#include "common.h"

#ifdef PROPERTY_MGR

#include "PropertyMgr.h"
#include "DMAudio.h"
#include "DataFile.h"
#include "ForkText.h"
#include "Frontend.h"
#include "Hud.h"
#include "Messages.h"
#include "ModelIndices.h"
#include "ModelInfo.h"
#include "Object.h"
#include "Pickups.h"
#include "PlayerInfo.h"
#include "PlayerPed.h"
#include "Radar.h"
#include "Replay.h"
#include "SaveExtRegistry.h"
#include "Stats.h"
#include "Streaming.h"
#include "Text.h"
#include "Timer.h"
#include "World.h"
#include "main.h"
#include "soundlist.h"
#ifdef DEBUGMENU
#include "debugmenu.h"
#endif

namespace {

enum { FACILITY_NONE, FACILITY_HANGAR };
enum { STATE_OWNED = 1, STATE_UNLOCKED = 2 };
enum { SLOT_MAIN, SLOT_RENT };   // a property has at most one icon per slot
enum { KEY_PRICE = 1, KEY_BUYPOS = 2, KEY_RENTPOS = 4, KEY_HANGARBAY = 8, KEY_HANGARMENU = 16 };
enum {
	MAX_ORPHANS = 48,   // saved entries whose property is not in the data file right now
	MAX_SAVED = CPropertyMgr::MAX_PROPERTIES + MAX_ORPHANS,
	MAX_ID = 16,
	MAX_NAME = 32,
	MAX_RENT = 65535,   // CPickup keeps the rate in 16 bits and shows the amount through a 16-bit value
	SETUP_RETRY_MS = 2000,
};

static_assert(MAX_SAVED == 64 && CPropertyMgr::SAVE_MAX_BYTES == 2 + MAX_SAVED * 9, "'PROP' chunk limit");

const float kSaveStepOutRadius = 2.2f;

struct Property
{
	char id[MAX_ID];
	uint32 hash;
	wchar nameZh[MAX_NAME];
	wchar nameEn[MAX_NAME];
	uint32 price;
	CVector buyPos;
	bool bSavePoint;
	uint32 rent;      // per game day
	uint32 rentCap;
	CVector rentPos;
	char unlockMission[9];   // GXT key of a mission (up to KEY_LENGTH_IN_SCRIPT); empty: on sale from the start
	uint8 facility;
	CVector hangarBay;
	float hangarBayAngle;
	CVector hangarMenu;
	uint32 keysSeen;
	int32 line;
};

// One game day is 1,440,000 ms. Keep the numerator exact; only PROP v1 uses floats.
const uint64 RENT_UNITS = 1440000;
struct State
{
	uint8 flags;
	uint64 rentUnits;    // authoritative even if the icon is removed between checks
	bool bWaitStepOut;
	int32 blip;          // radar handle, -1: none
};

struct SavedEntry
{
	uint32 hash;
	uint8 flags;
	float revenue;
};

Property s_props[CPropertyMgr::MAX_PROPERTIES];
State s_state[CPropertyMgr::MAX_PROPERTIES];
int32 s_nProps;
SavedEntry s_orphans[MAX_ORPHANS];
int32 s_nOrphans;

bool s_bSetupDone;
bool s_bFirstSetup;
bool s_bFailureLogged;   // one line per streak of failed set-ups, not one per retry
uint32 s_retryMs;

wchar s_textBuf[192];
wchar s_nameBuf[MAX_NAME];

// ---------------------------------------------------------------------------
// Text
// ---------------------------------------------------------------------------

int32
AppendWide(wchar *dst, int32 pos, int32 cap, const wchar *src)
{
	while (*src != 0 && pos < cap - 1)
		dst[pos++] = *src++;
	dst[pos] = 0;
	return pos;
}

int32
AppendAscii(wchar *dst, int32 pos, int32 cap, const char *src)
{
	while (*src != '\0' && pos < cap - 1)
		dst[pos++] = (wchar)(uint8)*src++;
	dst[pos] = 0;
	return pos;
}

// A name from the data file, shown through the game's text. What is not valid UTF-8 becomes '?'
// and what does not fit is cut off. '~' would start a text token and the font does not expect
// control characters, so they become spaces.
void
DecodeName(const char *value, wchar *dst)
{
	DataFile::Utf8ToWide(value, dst, MAX_NAME);
	for (; *dst != 0; dst++) {
		if (*dst == '~' || *dst < 32 || *dst == 127)
			*dst = ' ';
	}
}

// ---------------------------------------------------------------------------
// data/properties.ini
// ---------------------------------------------------------------------------

const char kFile[] = "properties.ini";

void
Complain(int32 line, const char *what)
{
	DataFile::Warn(kFile, line, what);
}

// Plain decimal numbers separated by spaces or commas; no exponent, no locale.
bool
ParseNumbers(const char *s, float *out, int32 count)
{
	for (int32 i = 0; i < count; i++) {
		const char *gap = s;
		while (*s == ' ' || *s == '\t' || *s == ',')
			s++;
		if (i > 0 && s == gap)
			return false;   // two numbers need something between them
		bool negative = false;
		if (*s == '-' || *s == '+')
			negative = *s++ == '-';
		double value = 0.0;
		int32 digits = 0;
		for (; *s >= '0' && *s <= '9'; s++, digits++)
			value = value * 10.0 + (*s - '0');
		if (*s == '.') {
			double scale = 0.1;
			for (s++; *s >= '0' && *s <= '9'; s++, digits++) {
				value += (*s - '0') * scale;
				scale *= 0.1;
			}
		}
		if (digits == 0 || digits > 12 || value > 100000.0)
			return false;
		out[i] = (float)(negative ? -value : value);
	}
	while (*s == ' ' || *s == '\t')
		s++;
	return *s == '\0';
}

bool
ParseCount(const char *s, uint32 maxValue, uint32 *out)
{
	uint32 value = 0;
	int32 digits = 0;
	for (; *s >= '0' && *s <= '9'; s++, digits++) {
		if (digits >= 9)
			return false;
		value = value * 10 + (uint32)(*s - '0');
	}
	if (digits == 0 || *s != '\0' || value > maxValue)
		return false;
	*out = value;
	return true;
}

uint32
HashId(const char *id)
{
	uint32 hash = 2166136261u;   // FNV-1a
	for (; *id != '\0'; id++) {
		hash ^= (uint8)*id;
		hash *= 16777619u;
	}
	return hash;
}

bool
ValidId(const char *id)
{
	const size_t len = strlen(id);
	if (len == 0 || len >= MAX_ID)
		return false;
	for (size_t i = 0; i < len; i++) {
		const char c = id[i];
		if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_'))
			return false;
	}
	return true;
}

void
ClearProperty(Property &p, const char *id, int32 line)
{
	strcpy(p.id, id);
	p.hash = HashId(id);
	p.nameZh[0] = 0;
	p.nameEn[0] = 0;
	p.price = 0;
	p.buyPos = CVector(0.0f, 0.0f, 0.0f);
	p.bSavePoint = false;
	p.rent = 0;
	p.rentCap = 0;
	p.rentPos = CVector(0.0f, 0.0f, 0.0f);
	p.unlockMission[0] = '\0';
	p.facility = FACILITY_NONE;
	p.hangarBay = CVector(0.0f, 0.0f, 0.0f);
	p.hangarBayAngle = 0.0f;
	p.hangarMenu = CVector(0.0f, 0.0f, 0.0f);
	p.keysSeen = 0;
	p.line = line;
}

// One "key = value" line of a section. False: the value is unusable and the section is dropped.
bool
ApplyKey(Property &p, const char *key, const char *value, int32 line)
{
	float v[4];
	uint32 n = 0;
	if (DataFile::Same(key, "NameZh")) {
		DecodeName(value, p.nameZh);
	} else if (DataFile::Same(key, "NameEn")) {
		DecodeName(value, p.nameEn);
	} else if (DataFile::Same(key, "Price")) {
		if (!ParseCount(value, 99999999, &p.price))
			return false;
		p.keysSeen |= KEY_PRICE;
	} else if (DataFile::Same(key, "BuyPos")) {
		if (!ParseNumbers(value, v, 3))
			return false;
		p.buyPos = CVector(v[0], v[1], v[2]);
		p.keysSeen |= KEY_BUYPOS;
	} else if (DataFile::Same(key, "SavePoint")) {
		if (!ParseCount(value, 1, &n))
			return false;
		p.bSavePoint = n != 0;
	} else if (DataFile::Same(key, "Rent")) {
		if (!ParseCount(value, MAX_RENT, &p.rent))
			return false;
	} else if (DataFile::Same(key, "RentCap")) {
		if (!ParseCount(value, MAX_RENT, &p.rentCap))
			return false;
	} else if (DataFile::Same(key, "RentPos")) {
		if (value[0] == '\0')
			return true;
		if (!ParseNumbers(value, v, 3))
			return false;
		p.rentPos = CVector(v[0], v[1], v[2]);
		p.keysSeen |= KEY_RENTPOS;
	} else if (DataFile::Same(key, "UnlockMission")) {
		if (strlen(value) >= sizeof(p.unlockMission))
			return false;
		strcpy(p.unlockMission, value);
	} else if (DataFile::Same(key, "Facility")) {
		if (value[0] == '\0' || DataFile::Same(value, "none"))
			p.facility = FACILITY_NONE;
		else if (DataFile::Same(value, "hangar"))
			p.facility = FACILITY_HANGAR;
		else
			return false;
	} else if (DataFile::Same(key, "HangarBay")) {
		if (!ParseNumbers(value, v, 4))
			return false;
		p.hangarBay = CVector(v[0], v[1], v[2]);
		p.hangarBayAngle = v[3];
		p.keysSeen |= KEY_HANGARBAY;
	} else if (DataFile::Same(key, "HangarMenu")) {
		if (!ParseNumbers(value, v, 3))
			return false;
		p.hangarMenu = CVector(v[0], v[1], v[2]);
		p.keysSeen |= KEY_HANGARMENU;
	} else {
		Complain(line, "unknown key, ignored");
	}
	return true;
}

// Takes a finished section into the table if it is complete.
void
CommitProperty(const Property &p)
{
	const char *problem = nil;
	if ((p.keysSeen & (KEY_PRICE | KEY_BUYPOS)) != (KEY_PRICE | KEY_BUYPOS))
		problem = "Price and BuyPos are required, property dropped";
	else if (p.rent > 0 && !(p.keysSeen & KEY_RENTPOS))
		problem = "Rent needs RentPos, property dropped";
	else if (p.facility == FACILITY_HANGAR &&
	         (p.keysSeen & (KEY_HANGARBAY | KEY_HANGARMENU)) != (KEY_HANGARBAY | KEY_HANGARMENU))
		problem = "Facility = hangar needs HangarBay and HangarMenu, property dropped";
	else if (s_nProps >= CPropertyMgr::MAX_PROPERTIES)
		problem = "too many properties, property dropped";
	for (int32 i = 0; problem == nil && i < s_nProps; i++) {
		if (s_props[i].hash == p.hash)
			problem = "id is used twice or collides with another id, property dropped";
		else if (p.facility == FACILITY_HANGAR && s_props[i].facility == FACILITY_HANGAR)
			problem = "only one property can have the hangar, property dropped";
	}
	if (problem != nil) {
		Complain(p.line, problem);
		return;
	}
	Property &dst = s_props[s_nProps++];
	dst = p;
	if (dst.rent > 0 && (dst.rentCap == 0 || dst.rentCap < dst.rent))
		dst.rentCap = dst.rent;
	if (dst.rent == 0)
		dst.rentCap = 0;
	if (!dst.bSavePoint && dst.rent == 0 && dst.facility == FACILITY_NONE)
		Complain(p.line, "property has no save point, rent or facility; buying it does nothing");
}

void
LoadDataFile(void)
{
	s_nProps = 0;

	Property cur;
	bool present = false;
	// A ';' ends a line wherever it stands: no value of this file holds one.
	const bool ok = DataFile::ReadSections(kFile, true, present,
		[&](const char *id, int row) -> bool {
			if (!ValidId(id)) {
				Complain(row, "section name must be 1 to 15 characters of a-z, 0-9 and _");
				return false;
			}
			ClearProperty(cur, id, row);
			return true;
		},
		[&](const char *key, const char *value, int row) -> bool {
			return ApplyKey(cur, key, value, row);
		},
		[&]() {
			CommitProperty(cur);
		});
	if (!ok)
		s_nProps = 0;   // a file that cannot be read to its end counts as no file

	if (!present)
		debug("[Property] data/properties.ini not found: no properties, the hangar is unavailable\n");
	else
		debug("[Property] %d properties loaded from data/properties.ini\n", s_nProps);
}

// ---------------------------------------------------------------------------
// Icons and radar blips
// ---------------------------------------------------------------------------

const char kRoleChar[] = { '?', 'F', 'L', 'S', 'R' };

int32
RoleSlot(int32 role)
{
	return role == CPropertyMgr::ROLE_RENT ? SLOT_RENT : SLOT_MAIN;
}

uint8
RolePickupType(int32 role)
{
	switch (role) {
	case CPropertyMgr::ROLE_FORSALE: return PICKUP_PROPERTY_FORSALE;
	case CPropertyMgr::ROLE_LOCKED: return PICKUP_PROPERTY_LOCKED;
	case CPropertyMgr::ROLE_SAVE: return PICKUP_ONCE;
	case CPropertyMgr::ROLE_RENT: return PICKUP_ASSET_REVENUE;
	default: return PICKUP_NONE;
	}
}

int32
RoleModel(int32 role)
{
	switch (role) {
	case CPropertyMgr::ROLE_FORSALE: return MI_PICKUP_PROPERTY_FORSALE;
	case CPropertyMgr::ROLE_LOCKED: return MI_PICKUP_PROPERTY;
	case CPropertyMgr::ROLE_SAVE: return MI_PICKUP_SAVEGAME;
	case CPropertyMgr::ROLE_RENT: return MI_PICKUP_REVENUE;
	default: return -1;
	}
}

// An icon is recognised by its text key: "PM", the role letter, the property index as two hex digits.
void
MakeIconKey(char *key, int32 role, int32 idx)
{
	static const char hex[] = "0123456789ABCDEF";
	key[0] = 'P';
	key[1] = 'M';
	key[2] = kRoleChar[role];
	key[3] = hex[(idx >> 4) & 15];
	key[4] = hex[idx & 15];
	key[5] = key[6] = key[7] = '\0';
}

int32
HexValue(char c)
{
	if (c >= '0' && c <= '9')
		return c - '0';
	if (c >= 'A' && c <= 'F')
		return c - 'A' + 10;
	return -1;
}

// Role of an icon and the index its key names; ROLE_NONE for every pickup that is not ours.
int32
IconRole(const CPickup &pickup, int32 *outIdx)
{
	const char *key = pickup.m_sTextKey;
	if (pickup.m_eType == PICKUP_NONE || key[0] != 'P' || key[1] != 'M' || key[5] != '\0')
		return CPropertyMgr::ROLE_NONE;
	int32 role = CPropertyMgr::ROLE_NONE;
	for (int32 r = CPropertyMgr::ROLE_FORSALE; r <= CPropertyMgr::ROLE_RENT; r++) {
		if (key[2] == kRoleChar[r])
			role = r;
	}
	const int32 hi = HexValue(key[3]);
	const int32 lo = HexValue(key[4]);
	if (role == CPropertyMgr::ROLE_NONE || hi < 0 || lo < 0 || pickup.m_eType != RolePickupType(role))
		return CPropertyMgr::ROLE_NONE;
	if (outIdx != nil)
		*outIdx = hi * 16 + lo;
	return role;
}

CPickup *
FindIcon(int32 idx, int32 slot)
{
	for (int32 i = 0; i < NUMPICKUPS; i++) {
		CPickup &pickup = CPickups::aPickUps[i];
		int32 iconIdx = -1;
		const int32 role = IconRole(pickup, &iconIdx);
		if (role != CPropertyMgr::ROLE_NONE && iconIdx == idx && RoleSlot(role) == slot)
			return &pickup;
	}
	return nil;
}

void
RemoveIcon(CPickup &pickup)
{
	pickup.GetRidOfObjects();
	pickup.m_bRemoved = true;
	pickup.m_eType = PICKUP_NONE;
}

bool
EnsureModelLoaded(int32 modelId)
{
	CBaseModelInfo *info = modelId >= 0 && modelId < MODELINFOSIZE ? CModelInfo::GetModelInfo(modelId) : nil;
	if (!info)
		return false;
	if (!CStreaming::HasModelLoaded(modelId)) {
		if (!CStreaming::IsObjectInCdImage(modelId) || !CStreaming::HasTxdSource(info->GetTxdSlot()))
			return false;
		CStreaming::RequestModel(modelId, STREAMFLAGS_DONT_REMOVE);
		CStreaming::LoadAllRequestedModels(false);
	}
	return CStreaming::HasModelLoaded(modelId) && info->GetRwObject() != nil;
}

// Makes the icon in one slot of a property be `want`. False: try again later.
bool
EnsureIcon(int32 idx, int32 slot, int32 want)
{
	const Property &p = s_props[idx];
	State &st = s_state[idx];
	CPickup *found = nil;
	for (int32 i = 0; i < NUMPICKUPS; i++) {
		CPickup &pickup = CPickups::aPickUps[i];
		int32 iconIdx = -1;
		const int32 role = IconRole(pickup, &iconIdx);
		if (role == CPropertyMgr::ROLE_NONE || RoleSlot(role) != slot)
			continue;
		if (iconIdx == idx && role == want && found == nil) {
			found = &pickup;
			continue;
		}
		if (iconIdx == idx || iconIdx >= s_nProps) {
			// Wrong role for the state, a second copy, or an icon of a property that no longer exists.
			RemoveIcon(pickup);
		}
	}
	if (want == CPropertyMgr::ROLE_NONE)
		return true;
	if (!EnsureModelLoaded(RoleModel(want)))
		return false;

	if (found == nil) {
		char key[8];
		MakeIconKey(key, want, idx);
		int32 handle;
		if (want == CPropertyMgr::ROLE_RENT)
			handle = CPickups::GenerateNewOne(p.rentPos, MI_PICKUP_REVENUE, PICKUP_ASSET_REVENUE, p.rentCap, p.rent, false, key);
		else
			handle = CPickups::GenerateNewOne(p.buyPos, RoleModel(want), RolePickupType(want),
				want == CPropertyMgr::ROLE_FORSALE ? p.price : 0, 0, true, key);
		if (handle == -1)
			return false;
		found = &CPickups::aPickUps[handle & 0xFFFF];
		if (want == CPropertyMgr::ROLE_RENT)
			found->m_fRevenue = (float)(st.rentUnits / RENT_UNITS);
	} else if (found->m_pObject == nil) {
		found->GiveUsAPickUpObject(&found->m_pObject, &found->m_pExtraObject, -1, -1);
		if (found->m_pObject != nil)
			CWorld::Add(found->m_pObject);
	}
	return found->m_pObject != nil;
}

// sprite < 0: the property shows nothing on the radar.
bool
EnsureBlip(int32 idx, int32 sprite)
{
	State &st = s_state[idx];
	const bool bAlive = st.blip != -1 && CRadar::GetActualBlipArrayIndex(st.blip) != -1;
	if (sprite < 0) {
		if (bAlive)
			CRadar::ClearBlip(st.blip);
		st.blip = -1;
		return true;
	}
	if (!bAlive) {
		st.blip = CRadar::SetShortRangeCoordBlip(BLIP_COORD, s_props[idx].buyPos, RADAR_TRACE_GREEN, BLIP_DISPLAY_BLIP_ONLY);
		if (st.blip == -1)
			return false;
	}
	CRadar::SetBlipSprite(st.blip, sprite);
	return true;
}

int32
WantedMainRole(int32 idx)
{
	if (s_state[idx].flags & STATE_OWNED)
		return s_props[idx].bSavePoint ? CPropertyMgr::ROLE_SAVE : CPropertyMgr::ROLE_NONE;
	return CPropertyMgr::IsUnlocked(idx) ? CPropertyMgr::ROLE_FORSALE : CPropertyMgr::ROLE_LOCKED;
}

int32
WantedRentRole(int32 idx)
{
	return (s_state[idx].flags & STATE_OWNED) && s_props[idx].rent > 0 ? CPropertyMgr::ROLE_RENT : CPropertyMgr::ROLE_NONE;
}

bool
NotReady(int32 idx, const char *what)
{
	if (!s_bFailureLogged)
		debug("[Property] %s: %s not ready, trying again every %d ms\n", s_props[idx].id, what, SETUP_RETRY_MS);
	return false;
}

bool
EnsureProperty(int32 idx)
{
	const Property &p = s_props[idx];
	const bool bOwned = (s_state[idx].flags & STATE_OWNED) != 0;
	bool ok = true;

#ifdef AIRPORT_SAFEHOUSE
	if (p.facility == FACILITY_HANGAR && !CPickups::EnsureHangarFacility(bOwned, s_bFirstSetup))
		ok = NotReady(idx, "hangar bay");
#endif
	if (!EnsureIcon(idx, SLOT_MAIN, WantedMainRole(idx)))
		ok = NotReady(idx, "icon");
	if (!EnsureIcon(idx, SLOT_RENT, WantedRentRole(idx)))
		ok = NotReady(idx, "rent icon");
	// Owned safehouse: save sign. On sale, locked, or an owned business: nothing on the radar.
	// (A property sign on a blip of this kind is one the radar never draws.)
	if (!EnsureBlip(idx, bOwned && p.bSavePoint ? RADAR_SPRITE_SAVE : -1))
		ok = NotReady(idx, "radar blip");
	return ok;
}

} // namespace

// ---------------------------------------------------------------------------
// Life cycle
// ---------------------------------------------------------------------------

void
CPropertyMgr::Init(void)
{
	LoadDataFile();
	ResetSaveState();

#ifdef AIRPORT_SAFEHOUSE
	int32 hangar = -1;
	for (int32 i = 0; i < s_nProps && hangar == -1; i++) {
		if (s_props[i].facility == FACILITY_HANGAR)
			hangar = i;
	}
	if (hangar != -1) {
		const Property &p = s_props[hangar];
		CPickups::SetHangarPlace(hangar, p.hangarBay, p.hangarBayAngle, p.hangarMenu);
	} else {
		debug("[Property] no property has Facility = hangar: the hangar is unavailable\n");
		CPickups::SetHangarPlace(-1, CVector(0.0f, 0.0f, 0.0f), 0.0f, CVector(0.0f, 0.0f, 0.0f));
	}
#endif
}

// New-game state. Called by the save chunk table for a new game and at the start of every load;
// it only forgets, the radar and the pickups are cleared by their own modules at the same moments.
void
CPropertyMgr::ResetSaveState(void)
{
	for (int32 i = 0; i < MAX_PROPERTIES; i++) {
		s_state[i].flags = 0;
		s_state[i].rentUnits = 0;
		s_state[i].bWaitStepOut = false;
		s_state[i].blip = -1;
	}
	s_nOrphans = 0;
	s_bSetupDone = false;
	s_bFirstSetup = true;
	s_bFailureLogged = false;
	s_retryMs = 0;
}

void
CPropertyMgr::EnsureAll(void)
{
	if (s_bFirstSetup) {
		// A save made on a save point must not open the save menu the moment it is loaded.
		CPlayerPed *ped = FindPlayerPed();
		for (int32 i = 0; i < s_nProps; i++) {
			if (s_props[i].bSavePoint && (s_state[i].flags & STATE_OWNED))
				s_state[i].bWaitStepOut = !ped || Distance2D(ped->GetPosition(), s_props[i].buyPos) < kSaveStepOutRadius;
		}
	}

	bool ok = true;
	for (int32 i = 0; i < s_nProps; i++) {
		if (!EnsureProperty(i))
			ok = false;
	}
	s_bFirstSetup = false;
	s_bSetupDone = ok;
	s_bFailureLogged = !ok;
	if (!ok)
		s_retryMs = CTimer::GetTimeInMilliseconds() + SETUP_RETRY_MS;
}

void
CPropertyMgr::Update(void)
{
	// Nothing is built while a replay plays or while there is no player.
	// These are the two conditions under which CPickups::Update leaves the pickups alone.
	if (CReplay::IsPlayingBack() || FindPlayerPed() == nil)
		return;
	if (!s_bSetupDone) {
		if ((int32)(CTimer::GetTimeInMilliseconds() - s_retryMs) >= 0)
			EnsureAll();
	} else if ((CTimer::GetFrameCounter() & 63u) == 0) {
		// Something else may have cleared an icon (area clean-ups, a full pickup table).
		for (int32 i = 0; i < s_nProps; i++) {
			const int32 mainRole = WantedMainRole(i);
			const int32 rentRole = WantedRentRole(i);
			CPickup *mainIcon = FindIcon(i, SLOT_MAIN);
			CPickup *rentIcon = FindIcon(i, SLOT_RENT);
			if ((mainRole != ROLE_NONE) != (mainIcon != nil) || (rentRole != ROLE_NONE) != (rentIcon != nil)) {
				RequestSetup("icon missing", 0);
				break;
			}
		}
	}

	if (!FrontEndMenuManager.m_bMenuActive && !FrontEndMenuManager.m_bActivateSaveMenu) {
		CPlayerPed *ped = FindPlayerPed();
		for (int32 i = 0; ped != nil && i < s_nProps; i++) {
			if (s_state[i].bWaitStepOut && Distance2D(ped->GetPosition(), s_props[i].buyPos) > kSaveStepOutRadius)
				s_state[i].bWaitStepOut = false;
		}
	}
}

void
CPropertyMgr::RequestSetup(const char *why, uint32 delayMs)
{
	if (s_bSetupDone)
		debug("[Property] rebuilding icons: %s\n", why);
	s_bSetupDone = false;
	s_retryMs = CTimer::GetTimeInMilliseconds() + delayMs;
}

bool
CPropertyMgr::IsSetupDone(void)
{
	return s_bSetupDone;
}

// ---------------------------------------------------------------------------
// Queries
// ---------------------------------------------------------------------------

int32
CPropertyMgr::GetCount(void)
{
	return s_nProps;
}

bool
CPropertyMgr::IsOwned(int32 idx)
{
	return idx >= 0 && idx < s_nProps && (s_state[idx].flags & STATE_OWNED) != 0;
}

bool
CPropertyMgr::IsUnlocked(int32 idx)
{
	if (idx < 0 || idx >= s_nProps)
		return false;
	return s_props[idx].unlockMission[0] == '\0' || (s_state[idx].flags & STATE_UNLOCKED) != 0;
}

wchar *
CPropertyMgr::GetName(int32 idx)
{
	s_nameBuf[0] = 0;
	if (idx < 0 || idx >= s_nProps)
		return s_nameBuf;
	const Property &p = s_props[idx];
	const wchar *name = CText::IsUiChinese() && p.nameZh[0] != 0 ? p.nameZh : p.nameEn;
	if (name[0] == 0)
		name = p.nameZh;
	if (name[0] != 0)
		AppendWide(s_nameBuf, 0, MAX_NAME, name);
	else
		AppendAscii(s_nameBuf, 0, MAX_NAME, p.id);
	return s_nameBuf;
}

void
CPropertyMgr::OnMissionPassed(const char *missionKey)
{
	if (missionKey == nil)
		return;
	// Script keys are 8 bytes and not always terminated.
	char key[9];
	strncpy(key, missionKey, 8);
	key[8] = '\0';
	for (int32 i = 0; i < s_nProps; i++) {
		if (s_props[i].unlockMission[0] == '\0' || (s_state[i].flags & STATE_UNLOCKED))
			continue;
		if (DataFile::Same(key, s_props[i].unlockMission)) {
			s_state[i].flags |= STATE_UNLOCKED;
			RequestSetup("mission passed", 0);
		}
	}
}

// ---------------------------------------------------------------------------
// Pickup and radar hooks
// ---------------------------------------------------------------------------

bool
CPropertyMgr::OwnsPickup(const CPickup &pickup)
{
	return IconRole(pickup, nil) != ROLE_NONE;
}

int32
CPropertyMgr::GetPickupRole(const CPickup &pickup, int32 *outIdx)
{
	int32 idx = -1;
	const int32 role = IconRole(pickup, &idx);
	if (role == ROLE_NONE || idx < 0 || idx >= s_nProps)
		return ROLE_NONE;
	if (outIdx != nil)
		*outIdx = idx;
	return role;
}

void
CPropertyMgr::UpdateRent(int32 idx, CPickup &pickup, uint32 elapsedMs)
{
	if (!IsOwned(idx)) {
		pickup.m_fRevenue = 0.0f;
		return;
	}
	State &st = s_state[idx];
	st.rentUnits = Min(st.rentUnits + (uint64)elapsedMs * s_props[idx].rent, RENT_UNITS * s_props[idx].rentCap);
	pickup.m_fRevenue = (float)(st.rentUnits / RENT_UNITS);
}

int32
CPropertyMgr::CollectRent(int32 idx)
{
	if (!IsOwned(idx))
		return 0;
	State &st = s_state[idx];
	const int32 amount = (int32)(st.rentUnits / RENT_UNITS);
	st.rentUnits %= RENT_UNITS;
	return amount;
}

void
CPropertyMgr::BuildBuyPrompt(int32 idx, wchar *dst)
{
	CForkText::Fill(s_textBuf, (int32)ARRAY_SIZE(s_textBuf), CForkText::Get("property.buy"), GetName(idx));
	const int32 price = idx >= 0 && idx < s_nProps ? (int32)s_props[idx].price : 0;
	CMessages::InsertNumberInString(s_textBuf, price, 0, 0, 0, 0, 0, dst);
}

wchar *
CPropertyMgr::GetLockedPrompt(int32 idx)
{
	CForkText::Fill(s_textBuf, (int32)ARRAY_SIZE(s_textBuf), CForkText::Get("property.locked"), GetName(idx));
	return s_textBuf;
}

bool
CPropertyMgr::Purchase(int32 idx)
{
	if (idx < 0 || idx >= s_nProps || (s_state[idx].flags & STATE_OWNED))
		return false;
	const Property &p = s_props[idx];
	State &st = s_state[idx];

	// Everything that can fail comes before anything changes, so a refusal costs nothing.
	bool bReady = (!p.bSavePoint || EnsureModelLoaded(MI_PICKUP_SAVEGAME)) &&
		(p.rent == 0 || EnsureModelLoaded(MI_PICKUP_REVENUE));
#ifdef AIRPORT_SAFEHOUSE
	if (bReady && p.facility == FACILITY_HANGAR)
		bReady = CPickups::PrepareHangarPurchase();
#endif
	if (!bReady) {
		CHud::SetHelpMessage(CForkText::Get("property.fail"), true);
		DMAudio.PlayFrontEndSound(SOUND_FRONTEND_FAIL, 0);
		debug("[Property] %s: purchase refused before payment\n", p.id);
		return false;
	}

	st.flags |= STATE_OWNED;
	st.rentUnits = 0;
	st.bWaitStepOut = true;
#ifdef AIRPORT_SAFEHOUSE
	if (p.facility == FACILITY_HANGAR)
		CPickups::OnHangarPurchased();
#endif

	DMAudio.PlayFrontEndSound(SOUND_PICKUP_BONUS, 0);
	wchar *big = TheText.Get("PROP_A");
	if (big == nil || big[0] == 0 || strstr(UnicodeToAscii(big), "missing") != nil) {
		static wchar fallback[32];
		AppendAscii(fallback, 0, (int32)ARRAY_SIZE(fallback), "PROPERTY ACQUIRED!");
		big = fallback;
	}
	CMessages::AddBigMessage(big, 5000, 0);
	CHud::SetHelpMessage(p.bSavePoint ? TheText.Get("BUYSAVE") : nil, true);

	// The icons follow the new state on the next update.
	RequestSetup("purchase", 0);
	return true;
}

bool
CPropertyMgr::IsWaitingForStepOut(int32 idx)
{
	return idx < 0 || idx >= s_nProps || s_state[idx].bWaitStepOut;
}

void
CPropertyMgr::WaitForStepOut(int32 idx)
{
	if (idx >= 0 && idx < s_nProps)
		s_state[idx].bWaitStepOut = true;
}

// The object of one of our icons. It stays out of the saved object pool for the same reason the
// icon stays out of the saved pickups: both are built again after a load.
bool
CPropertyMgr::OwnsObject(const CObject *object)
{
	if (object == nil || !object->bIsPickup)
		return false;
	for (int32 i = 0; i < NUMPICKUPS; i++) {
		const CPickup &pickup = CPickups::aPickUps[i];
		if ((pickup.m_pObject == object || pickup.m_pExtraObject == object) && IconRole(pickup, nil) != ROLE_NONE)
			return true;
	}
	return false;
}

bool
CPropertyMgr::OwnsRadarBlip(int32 arrayIndex)
{
	for (int32 i = 0; i < s_nProps; i++) {
		if (s_state[i].blip != -1 && CRadar::GetActualBlipArrayIndex(s_state[i].blip) == arrayIndex)
			return true;
	}
	return false;
}

// ---------------------------------------------------------------------------
// Save chunk 'PROP' v1: count (u16), then per entry id hash (u32), flags (u8), rent not collected (float).
// Entries whose property is not in the data file are kept as they were and written back.
// ---------------------------------------------------------------------------

void
CPropertyMgr::SaveChunk(CSaveWriter &w)
{
	w.PutU16((uint16)(s_nProps + s_nOrphans));
	for (int32 i = 0; i < s_nProps; i++) {
		w.PutU32(s_props[i].hash);
		w.PutU8(s_state[i].flags & (STATE_OWNED | STATE_UNLOCKED));
		w.PutFloat((s_state[i].flags & STATE_OWNED) ? (float)((double)s_state[i].rentUnits / RENT_UNITS) : 0.0f);
	}
	for (int32 i = 0; i < s_nOrphans; i++) {
		w.PutU32(s_orphans[i].hash);
		w.PutU8(s_orphans[i].flags);
		w.PutFloat(s_orphans[i].revenue);
	}
}

bool
CPropertyMgr::LoadChunk(uint16 version, CSaveReader &r)
{
	uint16 count = 0;
	if (!r.GetU16(count) || count > MAX_SAVED)
		return false;
	// Read everything first, so a chunk that ends early changes nothing.
	SavedEntry entries[MAX_SAVED];
	for (int32 k = 0; k < count; k++) {
		if (!r.GetU32(entries[k].hash) || !r.GetU8(entries[k].flags) || !r.GetFloat(entries[k].revenue))
			return false;
		if (!(entries[k].revenue >= 0.0f && entries[k].revenue <= (float)MAX_RENT))
			entries[k].revenue = 0.0f;   // also catches NaN
	}

	for (int32 k = 0; k < count; k++) {
		int32 idx = -1;
		for (int32 i = 0; i < s_nProps && idx == -1; i++) {
			if (s_props[i].hash == entries[k].hash)
				idx = i;
		}
		if (idx != -1) {
			s_state[idx].flags = entries[k].flags & (STATE_OWNED | STATE_UNLOCKED);
			const double rent = Min(entries[k].revenue, (float)s_props[idx].rentCap);
			s_state[idx].rentUnits = (uint64)(rent * RENT_UNITS + 0.5);
		} else if (s_nOrphans < MAX_ORPHANS) {
			s_orphans[s_nOrphans++] = entries[k];
		}
	}
	return true;
}

#ifdef DEBUGMENU
void
CPropertyMgr::RegisterDebugMenu(void)
{
	DebugMenuAddCmd("Debug", "Properties: own all", []() {
		for (int32 i = 0; i < s_nProps; i++) {
			if (!(s_state[i].flags & STATE_OWNED))
				CStats::NumPropertyOwned++;
			s_state[i].flags |= STATE_OWNED | STATE_UNLOCKED;
		}
		CPropertyMgr::RequestSetup("debug menu", 0);
	});
	DebugMenuAddCmd("Debug", "Properties: unlock all", []() {
		for (int32 i = 0; i < s_nProps; i++)
			s_state[i].flags |= STATE_UNLOCKED;
		CPropertyMgr::RequestSetup("debug menu", 0);
	});
	DebugMenuAddCmd("Debug", "Properties: reset", []() {
		for (int32 i = 0; i < s_nProps; i++) {
			if ((s_state[i].flags & STATE_OWNED) && CStats::NumPropertyOwned > 0)
				CStats::NumPropertyOwned--;
			s_state[i].flags = 0;
			s_state[i].rentUnits = 0;
		}
		CPropertyMgr::RequestSetup("debug menu", 0);
	});
}
#endif

#endif // PROPERTY_MGR

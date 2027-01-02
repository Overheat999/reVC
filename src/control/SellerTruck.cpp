#include "common.h"

#include "SellerTruck.h"
#include "ActivitySlot.h"
#include "BrickPhone.h"
#include "DataFile.h"
#include "DeliveryPoint.h"
#include "Font.h"
#include "ForkText.h"
#include "GroundUnitMgr.h"
#include "GroundVehicleMgr.h"
#include "Hud.h"
#include "ModelIndices.h"
#include "ModelInfo.h"
#include "Pickups.h"
#include "PlayerInfo.h"
#include "PlayerPed.h"
#include "Replay.h"
#include "SaveExtRegistry.h"
#include "Script.h"
#include "SellerRules.h"
#include "Timer.h"
#include "TruckShop.h"
#include "Vehicle.h"
#include "Wanted.h"
#include "WeaponInfo.h"
#include "World.h"
#ifdef DEBUGMENU
#include "Messages.h"
#include "debugmenu.h"
#endif

static const char kFile[] = "seller.ini";
static const char kOwner[] = "seller";          // as CGroundUnitMgr knows the order
static const int32 kTruckModel = MI_PONY;
static const int32 kDriverModel = MI_BKA;        // a biker; MI_BKB is the other one
static const uint32 kBlipColour = 0xFC8AF2FFu;   // the dot on the radar and the arrow over the truck: vanilla pink (matches SPHERE_MARKER)
// The manager's own clock for a unit that stands; the dealer keeps his time himself (Seller::Tick).
static const uint32 kHoldMs = 60 * 60 * 1000;

// What the dealer can sell at all: the names data/seller.ini may use. No heavy weapons.
// WEAPONTYPE_ARMOUR is body armour, which is no weapon: see Installed and BuildOffer.
static const struct
{
	const char *name;
	eWeaponType weapon;
	const char *textKey;
} kSold[] = {
	{ "colt45",  WEAPONTYPE_COLT45,          "dealer.weapon.colt45" },
	{ "python",  WEAPONTYPE_PYTHON,          "dealer.weapon.python" },
	{ "shotgun", WEAPONTYPE_SHOTGUN,         "dealer.weapon.shotgun" },
	{ "spas12",  WEAPONTYPE_SPAS12_SHOTGUN,  "dealer.weapon.spas12" },
	{ "stubby",  WEAPONTYPE_STUBBY_SHOTGUN,  "dealer.weapon.stubby" },
	{ "tec9",    WEAPONTYPE_TEC9,            "dealer.weapon.tec9" },
	{ "uzi",     WEAPONTYPE_UZI,             "dealer.weapon.uzi" },
	{ "ingram",  WEAPONTYPE_SILENCED_INGRAM, "dealer.weapon.ingram" },
	{ "mp5",     WEAPONTYPE_MP5,             "dealer.weapon.mp5" },
	{ "m4",      WEAPONTYPE_M4,              "dealer.weapon.m4" },
	{ "m16a1",   WEAPONTYPE_M16A1,           "dealer.weapon.m16a1" },
	{ "ruger",   WEAPONTYPE_RUGER,           "dealer.weapon.ruger" },
	{ "sniper",  WEAPONTYPE_SNIPERRIFLE,     "dealer.weapon.sniper" },
	{ "laser",   WEAPONTYPE_LASERSCOPE,      "dealer.weapon.laser" },
	{ "grenade", WEAPONTYPE_GRENADE,         "dealer.weapon.grenade" },
	{ "molotov", WEAPONTYPE_MOLOTOV,         "dealer.weapon.molotov" },
	{ "armour",  WEAPONTYPE_ARMOUR,          "dealer.item.armour" },
};

// A line of the list as the file has it. cost and ammo -1: the weapon shops'.
struct Stock
{
	int32 sold;   // which of kSold
	int32 tier;
	int32 cost;
	int32 ammo;
};

static Stock s_stock[Seller::MAX_ITEMS];
static int32 s_numStock;
static char s_tierMission[Seller::MAX_TIERS][9];   // the mission that opens each tier; "" for none

static uint32 s_tiers;          // in the save: bit t - 1 for tier t whose mission was passed

static uint32 s_unit;           // the truck, as CGroundUnitMgr knows it; 0 for none
static bool s_parked;           // it stands at its place
static bool s_met;              // and the player was there when it arrived: the visit has begun
static bool s_debugCall;        // called from the debug menu: no charge, no wait afterwards
static bool s_attackedByPlayer;
static bool s_tyreShot;
static bool s_fetched;          // the models of what is on offer have been asked for
static bool s_openAsked;        // the debug menu has asked for the shop: it opens once the menu is shut
static bool s_wasShopOpen;      // last frame's CTruckShop::IsOpen(), to detect closing after browsing
static float s_leftMs;          // of the dealer's time at the place
static float s_healthParked;    // the truck's health when it stopped there
static float s_driverHealth;    // the dealer's when he was first seen; below 0: not seen yet
static float s_cooldownMs;      // until he can be called again
static bool s_angry;            // what that wait is for

// ---------------------------------------------------------------------------
// data/seller.ini
// ---------------------------------------------------------------------------

void
CSellerTruck::LoadData(void)
{
	s_numStock = 0;
	memset(s_tierMission, 0, sizeof(s_tierMission));

	int32 tier = -1;   // of a [tierN] section, from 0; -1: the section is a weapon
	bool seen[Seller::MAX_TIERS] = {};
	char mission[9];
	Stock cur;
	bool present = false;
	// A ';' ends a line wherever it stands: no value of this file holds one.
	const bool ok = DataFile::ReadSections(kFile, true, present,
		[&](const char *name, int row) -> bool {
			tier = -1;
			mission[0] = '\0';
			for (int32 t = 0; t < Seller::MAX_TIERS; t++) {
				char section[8];
				sprintf(section, "tier%d", t + 1);
				if (DataFile::Same(name, section))
					tier = t;
			}
			if (tier >= 0) {
				if (seen[tier]) {
					DataFile::Warn(kFile, row, "this tier is in the file already");
					return false;
				}
				seen[tier] = true;
				return true;
			}
			cur.sold = -1;
			cur.tier = 0;
			cur.cost = -1;
			cur.ammo = -1;
			for (int32 i = 0; i < ARRAY_SIZE(kSold); i++)
				if (DataFile::Same(name, kSold[i].name))
					cur.sold = i;
			if (cur.sold < 0) {
				DataFile::Warn(kFile, row, "not something the dealer sells; the section is one of tier1 to tier4, a weapon's name or armour");
				return false;
			}
			for (int32 i = 0; i < s_numStock; i++)
				if (s_stock[i].sold == cur.sold) {
					DataFile::Warn(kFile, row, "this weapon is on the list already");
					return false;
				}
			if (s_numStock == Seller::MAX_ITEMS) {
				DataFile::Warn(kFile, row, "the list is full");
				return false;
			}
			return true;
		},
		[&](const char *key, const char *value, int row) -> bool {
			if (tier >= 0) {
				if (DataFile::Same(key, "Mission") && DataFile::Identifier(value, sizeof(mission))) {
					strcpy(mission, value);
					return true;
				}
				DataFile::Warn(kFile, row, "a tier has one line: Mission = the script's key of a mission, 1 to 8 characters");
				return false;
			}
			if (DataFile::Same(key, "Tier") && DataFile::Integer(value, 1, Seller::MAX_TIERS, cur.tier))
				return true;
			if (DataFile::Same(key, "Cost") && DataFile::Integer(value, 1, 1000000, cur.cost))
				return true;
			if (DataFile::Same(key, "Ammo") && DataFile::Integer(value, 1, 9999, cur.ammo))
				return true;
			DataFile::Warn(kFile, row, "a weapon has Tier = 1 to 4 and may have Cost and Ammo, whole numbers above 0");
			return false;
		},
		[&]() {
			if (tier >= 0)
				strcpy(s_tierMission[tier], mission);
			else if (cur.tier != 0)
				s_stock[s_numStock++] = cur;
			else
				debug("Seller: %s in data/%s has no Tier and is left out\n", kSold[cur.sold].name, kFile);
		});
	if (!ok)
		s_numStock = 0;   // a file that cannot be read to its end counts as no file

	if (!present) {
		debug("Seller: data/%s not found: the dealer has nothing to sell\n", kFile);
		return;
	}
	debug("Seller: %d weapons on the list of data/%s\n", s_numStock, kFile);
	for (int32 t = 0; t < Seller::MAX_TIERS; t++) {
		if (s_tierMission[t][0] == '\0')
			debug("Seller: tier %d has no mission: only the debug menu opens it\n", t + 1);
		else if (strncmp(s_tierMission[t], "TODO_", 5) == 0)
			debug("Seller: tier %d still has the placeholder %s for its mission: only the debug menu opens it\n",
				t + 1, s_tierMission[t]);
	}
}

// ---------------------------------------------------------------------------
// What is on offer
// ---------------------------------------------------------------------------

static bool
FreeRoam(void)
{
#ifdef USE_DEBUG_SCRIPT_LOADER
	// freeroam_miami.scm and main_d.scm have no story missions to open a tier.
	return CTheScripts::ScriptToLoad != 0;
#else
	return false;
#endif
}

static bool
PhoneUnlocked(void)
{
#ifdef BRICK_PHONE
	return CBrickPhoneUI::IsUnlocked();
#else
	return false;
#endif
}

// The game has the weapon and it is none of the heavy ones, whatever the list says.
static bool
Installed(eWeaponType weapon)
{
	if (weapon == WEAPONTYPE_ARMOUR)
		return MI_PICKUP_BODYARMOUR >= 0 && CModelInfo::GetModelInfo(MI_PICKUP_BODYARMOUR) != nil;
	const CWeaponInfo *info = CWeaponInfo::GetWeaponInfo(weapon);
	if (info == nil || info->m_nWeaponSlot == WEAPONSLOT_HEAVY)
		return false;
	const int32 model = info->m_nModelId;
	if (IsExtendedWeaponType(weapon))
		return CWeaponInfo::IsExtendedModelAvailable(model);
	return model >= 0 && CModelInfo::GetModelInfo(model) != nil;
}

static int32
BuildOffer(TruckShopItem *items)
{
	Seller::Item rules[Seller::MAX_ITEMS];
	for (int32 i = 0; i < s_numStock; i++) {
		rules[i].tier = s_stock[i].tier;
		rules[i].installed = Installed(kSold[s_stock[i].sold].weapon);
	}
	int32 order[Seller::MAX_ITEMS];
	const int32 count = Seller::Offer(rules, s_numStock, Seller::OpenTiers(s_tiers, PhoneUnlocked(), FreeRoam()),
		order, Seller::MAX_ITEMS);
	for (int32 i = 0; i < count; i++) {
		const Stock &stock = s_stock[order[i]];
		const eWeaponType weapon = kSold[stock.sold].weapon;
		items[i].weapon = weapon;
		items[i].nameKey = kSold[stock.sold].textKey;
		items[i].armour = weapon == WEAPONTYPE_ARMOUR;
		if (items[i].armour) {
			// The armour pickup's model in the doorway; an Ammo line of the list says nothing.
			items[i].model = MI_PICKUP_BODYARMOUR;
			items[i].cost = stock.cost > 0 ? stock.cost : Seller::DefaultNumbers().armourCost;
			items[i].ammo = 0;
		} else {
			items[i].model = CWeaponInfo::GetWeaponInfo(weapon)->m_nModelId;
			items[i].cost = stock.cost > 0 ? stock.cost : CPickups::WeaponShopCost(weapon);
			items[i].ammo = stock.ammo > 0 ? stock.ammo : CPickups::WeaponShopAmmo(weapon);
		}
	}
	return count;
}

void
CSellerTruck::OnMissionPassed(const char *missionKey)
{
	if (missionKey == nil)
		return;
	// Script keys are 8 bytes and not always terminated.
	char key[9];
	strncpy(key, missionKey, 8);
	key[8] = '\0';
	debug("Seller: mission %s passed\n", key);
	for (int32 t = 0; t < Seller::MAX_TIERS; t++)
		if (s_tierMission[t][0] != '\0' && DataFile::Same(key, s_tierMission[t]) && !(s_tiers & (1u << t))) {
			s_tiers |= 1u << t;
			debug("Seller: tier %d is open\n", t + 1);
		}
}

// ---------------------------------------------------------------------------
// The call and the visit
// ---------------------------------------------------------------------------

static bool
OnMission(void)
{
	const eActivityBusy why = CActivitySlot::WhyBusy();
	return why != ACTIVITYBUSY_NO && why != ACTIVITYBUSY_CUTSCENE;
}

static int32
WantedLevel(void)
{
	CPlayerPed *player = FindPlayerPed();
	return player != nil && player->m_pWanted != nil ? player->m_pWanted->GetWantedLevel() : 0;
}

static bool
MayDeliver(void)
{
	return CWorld::Players[CWorld::PlayerInFocus].m_nMoney >= Seller::DefaultNumbers().callCost;
}

static void
Help(const char *textKey)
{
	CHud::SetHelpMessage(CForkText::Get(textKey), true);
}

static void
OnUnitEvent(uint32 unit, eGroundUnitEvent event, Dispatch::eRefusal)
{
	if (unit != s_unit)
		return;
	const Seller::Numbers numbers = Seller::DefaultNumbers();
	if (event == GROUNDUNIT_DELIVERED) {
		// Update checks this frame's damage, mission and wanted state before taking the fare.
		s_parked = true;
		return;
	}

	// The visit is over and the unit gone.
	CTruckShop::Close();
	const bool lost = event == GROUNDUNIT_DESTROYED || event == GROUNDUNIT_CREW_LOST;
	bool angry = false;
	const float wait = Seller::CooldownAfter(s_met, s_attackedByPlayer, lost, numbers, angry);
	if (!s_debugCall && wait > s_cooldownMs) {
		s_cooldownMs = wait;
		s_angry = angry;
	}
	debug("Seller: the visit is over, event %d, %s; next call in %.0f s%s\n", (int)event,
		s_met ? "the player had met him" : "the player never met him", s_cooldownMs / 1000.0f, s_angry ? ", he is angry" : "");
	if (!lost)
		Help(s_met ? "phone.help.dealer_left" : "phone.help.dealer_failed");
	s_unit = 0;
	s_parked = false;
	s_met = false;
	s_tyreShot = false;
	s_wasShopOpen = false;
}

// Places the order. False and why when he does not come.
static bool
Call(bool debugCall, const wchar **why)
{
	const Seller::Numbers numbers = Seller::DefaultNumbers();
	const Seller::Caller caller = { s_unit != 0, s_cooldownMs, s_angry, OnMission(), WantedLevel(),
		CWorld::Players[CWorld::PlayerInFocus].m_nMoney };
	const char *key = nil;
	switch (Seller::MayCall(caller, numbers, debugCall)) {
	case Seller::CALL_OK: break;
	case Seller::CALL_ACTIVE: key = "phone.err.busy"; break;
	case Seller::CALL_COOLDOWN: key = "phone.err.dealer_busy"; break;
	case Seller::CALL_ANGRY: key = "phone.err.dealer_angry"; break;
	case Seller::CALL_MISSION: key = "phone.err.on_mission"; break;
	case Seller::CALL_WANTED: key = "phone.err.wanted"; break;
	default: key = "phone.err.no_money"; break;
	}
	if (key != nil) {
		*why = CForkText::Get(key);
		return false;
	}

	GroundUnitOrder order = { kOwner, kTruckModel, 0, kHoldMs, debugCall ? nil : MayDeliver, OnUnitEvent };
	order.driven = true;
	order.driverModel = kDriverModel;
	order.profile = Drive::DefaultProfile(false);
	order.radarColour = kBlipColour;
	// The place and the way to it are looked for now: where no truck can come, the call costs nothing.
	Dispatch::eRefusal refusal = Dispatch::REFUSE_NONE;
	s_unit = CGroundUnitMgr::Order(order, &refusal);
	if (s_unit == 0) {
		*why = CDeliveryPoint::RefusalText(refusal);
		return false;
	}
	s_parked = false;
	s_met = false;
	s_debugCall = debugCall;
	s_attackedByPlayer = false;
	s_tyreShot = false;
	s_fetched = false;
	s_openAsked = false;
	s_wasShopOpen = false;
	s_driverHealth = -1.0f;
	return true;
}

// Shot at, blown up or struck: not a bump and not a fall.
static bool
IsWeaponHit(int32 weapon)
{
	return weapon >= 0 && weapon != WEAPONTYPE_RAMMEDBYCAR && weapon != WEAPONTYPE_RUNOVERBYCAR &&
		weapon != WEAPONTYPE_FALL && weapon != WEAPONTYPE_DROWNING;
}

void
CSellerTruck::OnTyreShot(CVehicle *vehicle, const CEntity *source)
{
	if (!s_unit || CReplay::IsPlayingBack() || CTruckShop::IsOpen() ||
	    !vehicle || vehicle != CGroundUnitMgr::GetVehicle(s_unit) ||
	    vehicle->bTyresDontBurst || CGroundVehicleMgr::HasBulletproofTyres(vehicle))
		return;
	// A tyre shot bypasses InflictDamage. Keep attribution even if a later pellet hits something else.
	s_tyreShot = true;
	if (IsPlayerAttacker(source))
		s_attackedByPlayer = true;
}

void
CSellerTruck::Reset(void)
{
	CTruckShop::Reset();
	s_unit = 0;
	s_parked = false;
	s_met = false;
	s_wasShopOpen = false;
	s_debugCall = false;
	s_attackedByPlayer = false;
	s_tyreShot = false;
	s_cooldownMs = 0.0f;
	s_angry = false;
}

void
CSellerTruck::Update(void)
{
	if (CReplay::IsPlayingBack())
		return;
	const float step = CTimer::GetTimeStep() * 20.0f;   // a time step of 50 is a second
	if (s_cooldownMs > 0.0f)
		s_cooldownMs = Max(0.0f, s_cooldownMs - step);
	if (s_unit == 0)
		return;
	if (CDeliveryPoint::ServicesPaused()) {
		if (CTruckShop::IsOpen())
			CTruckShop::Close();
		s_wasShopOpen = false;
		s_openAsked = false;
		return;
	}
	CVehicle *truck = CGroundUnitMgr::GetVehicle(s_unit);
	if (truck == nil) {
		// Ordered and not made yet. An order the manager has dropped without a word is none.
		if (!CGroundUnitMgr::IsOrdered(s_unit)) {
			CTruckShop::Close();
			s_unit = 0;
			s_parked = false;
			s_met = false;
			s_tyreShot = false;
			s_wasShopOpen = false;
		}
		return;
	}
	if (!FindPlayerPed()) {
		debug("Seller: cannot continue the visit without the player\n");
		CGroundUnitMgr::Leave(s_unit, false);
		return;
	}
	CPed *driver = CGroundUnitMgr::GetDriver(s_unit);
	if (driver != nil && s_driverHealth < 0.0f)
		s_driverHealth = driver->m_fHealth;

	const Seller::Numbers numbers = Seller::DefaultNumbers();
	const bool driverHurt = driver != nil && driver->m_fHealth < s_driverHealth - 0.5f;
	const bool truckHit = IsWeaponHit(truck->m_nLastWeaponDamage);
	// Keep the road health threshold through the arrival frame, until the visit actually begins.
	const Seller::Truck state = {
		s_met, CTruckShop::IsOpen(), truckHit || driverHurt || s_tyreShot,
		truck->m_fHealth, s_healthParked, (truck->GetPosition() - FindPlayerCoors()).Magnitude2D(),
		!s_debugCall && OnMission(), s_debugCall ? 0 : WantedLevel(), s_leftMs
	};
	const Seller::eLeave why = Seller::WhyLeave(state, numbers);
	if (why != Seller::STAY) {
		// Who hit last is only asked of what was hit by a weapon: a bump leaves its name too.
		if ((truckHit && IsPlayerAttacker(truck->m_pLastDamageEntity)) ||
		    (driverHurt && IsPlayerAttacker(driver->m_lastDamEntity)))
			s_attackedByPlayer = true;
		debug("Seller: he leaves, reason %d%s; health %.0f, %.0f m from the player, %.0f s left\n", (int)why,
			s_attackedByPlayer ? ", attacked by the player" : "", truck->m_fHealth, state.playerDist, s_leftMs / 1000.0f);
		CTruckShop::Close();
		CGroundUnitMgr::Leave(s_unit, Seller::Hurries(why));   // OnUnitEvent does the rest
		return;
	}
	if (!s_parked)
		return;
	if (!s_met) {
		const float bottom = truck->GetPosition().z - truck->GetDistanceFromCentreOfMassToBaseOfModel();
		CVehicle *vehicle = FindPlayerVehicle();
		const float playerZ = FindPlayerCoors().z - (vehicle ? vehicle->GetDistanceFromCentreOfMassToBaseOfModel() : FEET_OFFSET);
		if (!driver || !Seller::MetOnArrival(state.playerDist, numbers) ||
		    !Drive::IsStationary(truck->GetMoveSpeed().Magnitude() * 50.0f) ||
		    !Dispatch::CanMeet(state.playerDist, bottom - playerZ) ||
		    CDeliveryPoint::PlayerState() != Dispatch::REFUSE_NONE ||
		    (!s_debugCall && !MayDeliver())) {
			debug("Seller: cannot start visit, %.0f m, fare %d\n", state.playerDist, numbers.callCost);
			CGroundUnitMgr::Leave(s_unit, false);
			return;
		}
		if (!s_debugCall)
			CWorld::Players[CWorld::PlayerInFocus].m_nMoney -= numbers.callCost;
		s_met = true;
		s_leftMs = numbers.waitMs;
		s_healthParked = truck->m_fHealth;
		Help("phone.help.dealer_arrived");
#ifdef BRICK_PHONE
		CPhoneServiceMgr::PlayUiSound("phone_delivered.wav");
#endif
	}

	TruckShopItem items[Seller::MAX_ITEMS];
	const int32 count = BuildOffer(items);
	if (!s_fetched) {
		s_fetched = true;
		CTruckShop::Prefetch(items, count);
	}
	if (s_openAsked && !CTruckShop::IsOpen() && CTruckShop::Open(truck, driver))
		s_openAsked = false;
	const bool bought = CTruckShop::Update(truck, driver, items, count);
	const bool shopOpenAfter = CTruckShop::IsOpen();
	if (bought || (s_wasShopOpen && !shopOpenAfter))
		s_leftMs = Seller::AfterPurchase(s_leftMs, numbers);
	s_wasShopOpen = shopOpenAfter;
	s_leftMs = Seller::Tick(s_leftMs, step, shopOpenAfter);
}

// ---------------------------------------------------------------------------
// The save: which tiers are open
// ---------------------------------------------------------------------------

void
CSellerTruck::SaveChunk(CSaveWriter &w)
{
	w.PutU32(s_tiers);
}

bool
CSellerTruck::LoadChunk(uint16, CSaveReader &r)
{
	uint32 tiers = 0;
	if (!r.GetU32(tiers))
		return false;
	s_tiers = tiers & ((1u << Seller::MAX_TIERS) - 1);
	return true;
}

void
CSellerTruck::ResetSaveState(void)
{
	s_tiers = 0;
}

// ---------------------------------------------------------------------------
// The phone's contact
// ---------------------------------------------------------------------------

#ifdef BRICK_PHONE
static void
Copy(wchar *dst, int32 cap, const wchar *src)
{
	int32 n = 0;
	for (; src != nil && src[n] != 0 && n < cap - 1; n++)
		dst[n] = src[n];
	dst[n] = 0;
}

static bool
PhoneIsUnlocked(void)
{
	return true;   // with the phone
}

static const wchar *
PhoneBadge(void)
{
	static wchar badge[12];
	if (s_unit != 0)
		return CForkText::Get("phone.badge.coming");
	char ascii[12];
	if (s_cooldownMs > 0.0f)
		sprintf(ascii, "[%us]", (uint32)(s_cooldownMs + 999.0f) / 1000);
	else
		sprintf(ascii, "$%d", Seller::DefaultNumbers().callCost);
	AsciiToUnicode(ascii, badge);
	return badge;
}

static bool
PhoneInvoke(const char *, wchar *outLine1, int32 l1Cap, wchar *outLine2, int32 l2Cap)
{
	const wchar *why = nil;
	if (!Call(false, &why)) {
		Copy(outLine1, l1Cap, why);
		return false;
	}
	Copy(outLine1, l1Cap, CForkText::Get("phone.call.dealer"));
	Copy(outLine2, l2Cap, CForkText::Get("phone.call.hold"));
	return true;
}
#endif

void
CSellerTruck::RegisterPhoneService(void)
{
#ifdef BRICK_PHONE
	// The order and the wait are the dealer's own and go with the session (Reset).
	static const PhoneServiceDesc dealer = {
		"dealer", "phone.dealer", false,
		PhoneIsUnlocked, PhoneBadge, nil, nil, nil, PhoneInvoke,
		nil, nil
	};
	CPhoneServiceMgr::RegisterService(dealer);
#endif
}

// ---------------------------------------------------------------------------
// Debug menu
// ---------------------------------------------------------------------------

#ifdef DEBUGMENU
static void
Say(const char *line)
{
	static wchar shown[200];
	AsciiToUnicode(line, shown);
	CMessages::AddMessageJumpQ(shown, 6000, 0);
	debug("Seller: %s\n", line);
}

static void
DebugCall(void)
{
	const wchar *why = nil;
	if (Call(true, &why))
		Say("the dealer is called: no charge, no wait");
	else
		CHud::SetHelpMessage((wchar *)why, true);
}

static void
DebugUnlock(void)
{
	char line[80];
	const int32 tier = Seller::NextTier(s_tiers);
	if (tier != 0)
		s_tiers |= 1u << (tier - 1);
	sprintf(line, tier != 0 ? "tier %d is open" : "every tier is open already", tier);
	Say(line);
}

static void
DebugLock(void)
{
	s_tiers = 0;
	Say("no tier is open by a mission now; tier 1 still comes with the phone");
}

static void
DebugOpenShop(void)
{
	// The debug menu holds the input now: the shop opens when the menu is shut.
	s_openAsked = s_met && s_unit != 0;
	Say(s_openAsked ? "the shop opens when this menu is shut, on foot" : "no truck stands at its place");
}

static void
DebugNoWait(void)
{
	s_cooldownMs = 0.0f;
	s_angry = false;
	Say("the dealer can be called again");
}

static void
DebugStatus(void)
{
	char line[200];
	TruckShopItem items[Seller::MAX_ITEMS];
	const int32 count = BuildOffer(items);
	CVehicle *truck = s_unit != 0 ? CGroundUnitMgr::GetVehicle(s_unit) : nil;
	CPed *driver = s_unit != 0 ? CGroundUnitMgr::GetDriver(s_unit) : nil;
	sprintf(line, "%s; truck %.0f, dealer %.0f; %.0f s left; wait %.0f s%s; tiers %X, open %X; %d of %d on offer",
		s_unit == 0 ? "no truck" : s_parked ? "parked" : truck != nil ? "on the way" : "ordered",
		truck != nil ? truck->m_fHealth : 0.0f, driver != nil ? driver->m_fHealth : 0.0f,
		s_leftMs / 1000.0f, s_cooldownMs / 1000.0f, s_angry ? " (angry)" : "",
		s_tiers, Seller::OpenTiers(s_tiers, PhoneUnlocked(), FreeRoam()), count, s_numStock);
	Say(line);
}

void
CSellerTruck::RegisterDebugMenu(void)
{
	DebugMenuAddCmd("Debug", "Seller: call", DebugCall);
	DebugMenuAddCmd("Debug", "Seller: open shop", DebugOpenShop);
	DebugMenuAddCmd("Debug", "Seller: unlock next tier", DebugUnlock);
	DebugMenuAddCmd("Debug", "Seller: lock all", DebugLock);
	DebugMenuAddCmd("Debug", "Seller: no wait", DebugNoWait);
	DebugMenuAddCmd("Debug", "Seller: status", DebugStatus);
}
#endif

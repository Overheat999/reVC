#include "common.h"

#include "TruckShop.h"
#include "Automobile.h"
#include "Camera.h"
#include "DMAudio.h"
#include "Font.h"
#include "ForkText.h"
#include "Hud.h"
#include "InteractPoints.h"
#include "ModelInfo.h"
#include "Object.h"
#include "Pad.h"
#include "Pickups.h"
#include "PlayerInfo.h"
#include "PlayerPed.h"
#include "Pools.h"
#include "Script.h"
#include "SellerRules.h"
#include "Streaming.h"
#include "PointLights.h"
#include "Timer.h"
#include "UiFocus.h"
#include "Wanted.h"
#include "WeaponInfo.h"
#include "World.h"

// The ring behind the truck: vanilla shop/mission pink, matching the hangar's selector marker.
static const InteractKind kRing = {
	SPHERE_MARKER_R, SPHERE_MARKER_G, SPHERE_MARKER_B, SPHERE_MARKER_A,
	1.2f, SPHERE_MARKER_PULSE_PERIOD, SPHERE_MARKER_PULSE_FRACTION, false, 1.6f, 2.5f, 0.0f
};
static const uint32 kRingId = 0x534C5230u;   // 'SLR0'
static const bool kShowRing = true;          // false: no ring on the ground, the prompt alone says where to stand

static const float kSillZ = 0.2f;            // a body without rear doors: the doorway's middle above the vehicle's centre
static const float kTurnPerSecond = 1.2f;    // the weapon in the doorway, in radians
static const float kStickEdge = 80.0f;       // the left stick counts as pushed beyond this
// Where something stands behind the truck the camera comes closer, in these steps.
static const float kCameraBack[] = { 1.0f, 0.75f, 0.5f };

// What the shop changed and puts back.
struct Proofs
{
	bool bullet, fire, explosion, collision, melee;
};

static bool s_open;
static int32 s_cursor;
static int32 s_shown;           // what the help box says: line and state; -1 for nothing of the shop's
static int32 s_truckRef = -1;   // as the pools know them
static int32 s_driverRef = -1;
static CVector s_lookAt;        // where the camera was told to look
static CObject *s_goods;        // the weapon in the doorway
static int32 s_goodsModel = -1;
static float s_goodsAngle;
static Proofs s_playerProofs, s_truckProofs, s_driverProofs;
static bool s_playerIgnored, s_truckDamageable, s_truckTyresProtected;

static Proofs
TakeProofs(CEntity *entity)
{
	const Proofs was = { !!entity->bBulletProof, !!entity->bFireProof, !!entity->bExplosionProof,
		!!entity->bCollisionProof, !!entity->bMeleeProof };
	entity->bBulletProof = true;
	entity->bFireProof = true;
	entity->bExplosionProof = true;
	entity->bCollisionProof = true;
	entity->bMeleeProof = true;
	return was;
}

static void
GiveProofs(CEntity *entity, const Proofs &was)
{
	entity->bBulletProof = was.bullet;
	entity->bFireProof = was.fire;
	entity->bExplosionProof = was.explosion;
	entity->bCollisionProof = was.collision;
	entity->bMeleeProof = was.melee;
}

// Where a door of the car hinges, in the car's own axes. The door's frame hangs under the
// chassis frame, which hangs under the frame that is the car itself.
static bool
HingeOf(CAutomobile *car, int32 node, Seller::Point &at)
{
	RwFrame *frame = car->m_aCarNodes[node];
	if (frame == nil)
		return false;
	RwFrame *root = RpClumpGetFrame(car->GetClump());
	CVector pos(0.0f, 0.0f, 0.0f);
	for (int32 depth = 0; frame != nil && frame != root && depth < 6; depth++) {
		CMatrix mat(RwFrameGetMatrix(frame));
		pos += mat.GetPosition();
		frame = RwFrameGetParent(frame);
	}
	at.x = pos.x;
	at.y = pos.y;
	at.z = pos.z;
	return true;
}

static Seller::Layout
LayoutOfTruck(CVehicle *truck, float cameraBack)
{
	Seller::Point left = { 0.0f, 0.0f, 0.0f }, right = { 0.0f, 0.0f, 0.0f };
	bool hinges = false;
	if (truck->IsCar()) {
		CAutomobile *car = (CAutomobile *)truck;
		hinges = HingeOf(car, CAR_DOOR_LR, left) && HingeOf(car, CAR_DOOR_RR, right);
	}
	return Seller::LayoutOf(hinges, left, right, truck->GetColModel()->boundingBox.min.y, kSillZ,
		Seller::DefaultLayoutNumbers(), cameraBack);
}

static CVector
WorldOf(CVehicle *truck, const Seller::Point &point)
{
	return CInteractPoints::PointOn(truck, CVector(point.x, point.y, point.z));
}

// Both rear doors, 1: wide open, 0: shut.
static void
SetDoors(CVehicle *truck, float open)
{
	if (!truck->IsCar())
		return;
	CAutomobile *car = (CAutomobile *)truck;
	if (!car->IsDoorMissing(DOOR_REAR_LEFT))
		car->OpenDoor(CAR_DOOR_LR, DOOR_REAR_LEFT, open);
	if (!car->IsDoorMissing(DOOR_REAR_RIGHT))
		car->OpenDoor(CAR_DOOR_RR, DOOR_REAR_RIGHT, open);
}

// The camera behind the truck, looking at the doorway; nearer where something is in the way.
static void
AimCamera(CVehicle *truck)
{
	Seller::Layout layout = LayoutOfTruck(truck, Seller::DefaultLayoutNumbers().cameraBack);
	const CVector goods = WorldOf(truck, layout.goods);
	CVector camera = WorldOf(truck, layout.camera);
	CWorld::pIgnoreEntity = truck;
	for (int32 i = 0; i < ARRAY_SIZE(kCameraBack) &&
	     !CWorld::GetIsLineOfSightClear(goods, camera, true, true, false, true, false, false); i++) {
		layout = LayoutOfTruck(truck, kCameraBack[i]);
		camera = WorldOf(truck, layout.camera);
	}
	CWorld::pIgnoreEntity = nil;
	s_lookAt = goods;
	TheCamera.SetCamPositionForFixedMode(camera, CVector(0.0f, 0.0f, 0.0f));
	TheCamera.TakeControlNoEntity(goods, JUMP_CUT, CAMCONTROL_SCRIPT);
}

// Is the camera still where the shop put it? A script may have taken it since.
static bool
OwnsCamera(void)
{
	return TheCamera.WhoIsInControlOfTheCamera == CAMCONTROL_SCRIPT && TheCamera.m_bLookingAtVector &&
		(TheCamera.m_vecFixedModeVector - s_lookAt).MagnitudeSqr() < 0.01f;
}

static void
RemoveGoods(void)
{
	if (s_goods != nil) {
		CWorld::Remove(s_goods);
		delete s_goods;
	}
	s_goods = nil;
	s_goodsModel = -1;
}

// The weapon of the line the cursor is on hangs at pos and turns. Until its model is loaded
// the doorway is empty.
static void
ShowGoods(int32 model, const CVector &pos, float step)
{
	// Keep the cargo-bay dome light on continuously so switching or streaming weapons never flickers dark.
	CPointLights::AddLight(CPointLights::LIGHT_POINT,
		pos + CVector(0.0f, 0.0f, 0.35f), CVector(0.0f, 0.0f, 0.0f),
		3.5f, 0.9f, 0.85f, 0.7f, CPointLights::FOG_NONE, false);
	if (s_goodsModel != model)
		RemoveGoods();
	if (model < 0 || CModelInfo::GetModelInfo(model) == nil)
		return;
	if (s_goods == nil) {
		if (!CStreaming::HasModelLoaded(model)) {
			CStreaming::RequestModel(model, 0);
			return;
		}
		if (CPools::GetObjectPool()->GetNoOfFreeSpaces() < 8)
			return;
		// As a pickup's object is made, without what makes it a pickup: it does not glow.
		CObject *object = new CObject(model, false);
		if (object == nil)
			return;
		object->ObjectCreatedBy = MISSION_OBJECT;
		object->SetPosition(pos);
		object->SetOrientation(0.0f, 0.0f, s_goodsAngle);
		object->GetMatrix().UpdateRW();
		object->UpdateRwFrame();
		object->bAffectedByGravity = false;
		object->bExplosionProof = true;
		object->bUsesCollision = false;
		CWorld::Add(object);
		s_goods = object;
		s_goodsModel = model;
		return;
	}
	s_goodsAngle += kTurnPerSecond * step / 1000.0f;
	if (s_goodsAngle > TWOPI)
		s_goodsAngle -= TWOPI;
	s_goods->SetHeading(s_goodsAngle);
	s_goods->GetMatrix().UpdateRW();
	s_goods->UpdateRwFrame();
}

static void
Append(wchar *dst, int32 cap, const wchar *src)
{
	int32 n = 0;
	while (dst[n] != 0)
		n++;
	for (; *src != 0 && n < cap - 1; src++)
		dst[n++] = *src;
	dst[n] = 0;
}

static void
AppendAscii(wchar *dst, int32 cap, const char *src)
{
	wchar wide[64];
	AsciiToUnicode(src, wide);
	Append(dst, cap, wide);
}

static Seller::eBuy
PurchaseStatus(CPlayerPed *player, const CPlayerInfo &info, const TruckShopItem *items, int32 count)
{
	if (count <= 0)
		return Seller::BUY_NOTHING;
	const TruckShopItem &item = items[s_cursor];
	if (item.armour)
		return Seller::MayBuyArmour(info.m_nMoney, item.cost, count, player->m_fArmour, info.m_nMaxArmour);
	const eWeaponType type = (eWeaponType)item.weapon;
	const CWeapon &held = player->GetWeapon(player->GetWeaponSlot(type));
	return Seller::MayBuy(info.m_nMoney, item.cost, count, held.m_eWeaponType == type,
		held.m_nAmmoTotal, CWeaponInfo::GetAmmoLimit(type));
}

// The help box: the name of what the cursor is on, its price, what a purchase brings, why
// it cannot be bought now (may: what Seller::MayBuy says of it), and the keys.
static void
ShowLine(const TruckShopItem *items, int32 count, Seller::eBuy may)
{
	// Again when the game or a script has put another message in its place.
	const int32 code = count > 0 ? s_cursor * 4 + (int32)may : 0x10000;
	if (s_shown == code && CHud::m_HelpMessageOwner == INTERACT_SELLER)
		return;
	s_shown = code;
	wchar text[HELP_MSG_LENGTH];
	text[0] = 0;
	if (count > 0) {
		char numbers[48];
		Append(text, HELP_MSG_LENGTH, CForkText::Get(items[s_cursor].nameKey));
		if (items[s_cursor].armour)
			sprintf(numbers, "  $%d  ", items[s_cursor].cost);
		else
			sprintf(numbers, "  $%d  x%d  ", items[s_cursor].cost, items[s_cursor].ammo);
		AppendAscii(text, HELP_MSG_LENGTH, numbers);
		if (may == Seller::BUY_NO_MONEY || may == Seller::BUY_FULL) {
			const char *full = items[s_cursor].armour ? "dealer.armour_full" : "dealer.ammo_full";
			Append(text, HELP_MSG_LENGTH, CForkText::Get(may == Seller::BUY_FULL ? full : "dealer.no_money"));
			AppendAscii(text, HELP_MSG_LENGTH, "~w~  ");   // that text colours what follows it
		}
		Append(text, HELP_MSG_LENGTH, CForkText::Get("dealer.keys"));
	} else {
		Append(text, HELP_MSG_LENGTH, CForkText::Get("dealer.empty"));
	}
	// Not "quick": a quick message goes after a second and a half even when it is to stay.
	CHud::SetHelpMessage(text, false, true, INTERACT_SELLER);
}

// On his feet and free: not in a vehicle or on his way into one, not dying, not arrested.
static bool
OnFoot(CPlayerPed *player)
{
	return FindPlayerVehicle() == nil && !player->bInVehicle && !player->EnteringCar() &&
		!player->DyingOrDead() && player->GetPedState() != PED_ARRESTED;
}

void
CTruckShop::Reset(void)
{
	if (s_open)
		CUiFocus::Release(UIFOCUS_SHOP);   // gives the player's controls back
	s_open = false;
	s_cursor = 0;
	s_shown = -1;
	s_truckRef = -1;
	s_driverRef = -1;
	s_goods = nil;
	s_goodsModel = -1;
}

bool
CTruckShop::IsOpen(void)
{
	return s_open;
}

bool
CTruckShop::OwnsObject(const CObject *object)
{
	return object != nil && object == s_goods;
}

void
CTruckShop::Prefetch(const TruckShopItem *items, int32 count)
{
	for (int32 i = 0; i < count; i++)
		if (items[i].model >= 0 && CModelInfo::GetModelInfo(items[i].model) != nil &&
		    !CStreaming::HasModelLoaded(items[i].model))
			CStreaming::RequestModel(items[i].model, 0);
}

bool
CTruckShop::Open(CVehicle *truck, CPed *driver)
{
	CPlayerPed *player = FindPlayerPed();
	if (s_open || truck == nil || player == nil || !OnFoot(player) ||
	    !CUiFocus::MayOpen(UIFOCUS_SHOP) || !CUiFocus::Take(UIFOCUS_SHOP))
		return false;
	s_open = true;
	s_cursor = 0;
	s_shown = -1;
	s_truckRef = CPools::GetVehicleRef(truck);
	s_driverRef = driver != nil ? CPools::GetPedRef(driver) : -1;

	// Nothing hurts the player, the truck or its driver, and nobody minds the player. He is
	// not drawn while the shop holds the input: the camera sees to that (CUiFocus::HidesPlayer).
	s_playerProofs = TakeProofs(player);
	s_playerIgnored = !!player->m_pWanted->m_bIgnoredByEveryone;
	player->m_pWanted->m_bIgnoredByEveryone = true;
	s_truckProofs = TakeProofs(truck);
	s_truckDamageable = !!truck->bCanBeDamaged;
	s_truckTyresProtected = !!truck->bTyresDontBurst;
	truck->bCanBeDamaged = false;
	truck->bTyresDontBurst = true;
	if (driver != nil)
		s_driverProofs = TakeProofs(driver);
	// No replay starts meanwhile: CReplay::Update does nothing while a control bit like the
	// shop's is set, and starts its recording afresh.

	SetDoors(truck, 1.0f);
	AimCamera(truck);
	return true;
}

void
CTruckShop::Close(void)
{
	// The prompt at the ring too: the truck may be leaving with the player still in the ring.
	CInteractPoints::HidePrompt(INTERACT_SELLER);
	if (!s_open)
		return;
	s_open = false;
	RemoveGoods();
	if (CHud::m_HelpMessageOwner == INTERACT_SELLER)
		CHud::SetHelpMessage(nil, true);
	s_shown = -1;

	CVehicle *truck = s_truckRef != -1 ? CPools::GetVehiclePool()->GetAt(s_truckRef) : nil;
	CPed *driver = s_driverRef != -1 ? CPools::GetPedPool()->GetAt(s_driverRef) : nil;
	if (truck != nil) {
		SetDoors(truck, 0.0f);
		GiveProofs(truck, s_truckProofs);
		truck->bCanBeDamaged = s_truckDamageable;
		truck->bTyresDontBurst = s_truckTyresProtected;
	}
	if (driver != nil)
		GiveProofs(driver, s_driverProofs);
	CPlayerPed *player = FindPlayerPed();
	if (player != nil) {
		GiveProofs(player, s_playerProofs);
		player->m_pWanted->m_bIgnoredByEveryone = s_playerIgnored;
	}
	if (OwnsCamera())
		TheCamera.RestoreWithJumpCut();
	CUiFocus::Release(UIFOCUS_SHOP);
	s_truckRef = -1;
	s_driverRef = -1;
}

bool
CTruckShop::Update(CVehicle *truck, CPed *driver, const TruckShopItem *items, int32 count)
{
	CPlayerPed *player = FindPlayerPed();
	if (truck == nil || player == nil) {
		Close();
		return false;
	}
	const Seller::Layout layout = LayoutOfTruck(truck, Seller::DefaultLayoutNumbers().cameraBack);

	if (!s_open) {
		// The ring is there while the player plays; the key acts when no other UI is in front.
		const CVector ring = WorldOf(truck, layout.ring);
		const bool playing = CUiFocus::IsPlayerInControl();
		if (playing && kShowRing)
			CInteractPoints::DrawMarker(kRing, kRingId, ring);
		if (playing && OnFoot(player) && CInteractPoints::IsAt(kRing, ring, player->GetPosition())) {
			CInteractPoints::ShowPrompt(INTERACT_SELLER, 1, "dealer.prompt");
			if (CUiFocus::HotkeyJustDown('G'))
				Open(truck, driver);
		} else {
			CInteractPoints::HidePrompt(INTERACT_SELLER);
		}
		return false;
	}

	// Another UI has opened over the shop, a cutscene has begun, the player is no longer on
	// his feet, or the truck is not the one the shop was opened at.
	if (!CUiFocus::MayStay(UIFOCUS_SHOP) || !OnFoot(player) || CPools::GetVehicleRef(truck) != s_truckRef) {
		Close();
		return false;
	}

	if (s_cursor >= count)
		s_cursor = 0;
	CPad *pad = CPad::GetPad(0);
	const bool keys = pad->JustOutOfFrontend == 0;
	const bool left = keys && (pad->GetLeftJustDown() || pad->GetDPadLeftJustDown() ||
		pad->GetCharJustDown('A') || pad->GetCharJustDown('a') ||
		(pad->NewState.LeftStickX < -kStickEdge && pad->OldState.LeftStickX >= -kStickEdge));
	const bool right = keys && (pad->GetRightJustDown() || pad->GetDPadRightJustDown() ||
		pad->GetCharJustDown('D') || pad->GetCharJustDown('d') ||
		(pad->NewState.LeftStickX > kStickEdge && pad->OldState.LeftStickX <= kStickEdge));
	// Sprint buys and nothing else does: Return is the key to get into a car by default, and
	// that key leaves.
	const bool leave = keys && (pad->GetTriangleJustDown() || pad->GetBackspaceJustDown());
	// Nothing is sold before it is on show: a weapon whose model is not loaded would be
	// handed over without one.
	const bool buy = keys && !leave && left == right && pad->GetCrossJustDown() && count > 0 &&
		CStreaming::HasModelLoaded(items[s_cursor].model);
	if (leave) {
		CPad::ConsumeShopExit();
		Close();
		return false;
	}
	if (left != right)
		s_cursor = Seller::Move(s_cursor, left ? -1 : 1, count);

	bool bought = false;
	CPlayerInfo &info = CWorld::Players[CWorld::PlayerInFocus];
	if (buy) {
		const int32 cost = items[s_cursor].cost;
		switch (PurchaseStatus(player, info, items, count)) {
		case Seller::BUY_OK:
		{
			if (items[s_cursor].armour) {
				// As the armour pickup does.
				player->m_fArmour = info.m_nMaxArmour;
				info.m_nMoney -= cost;
				DMAudio.PlayFrontEndSound(SOUND_PICKUP_ARMOUR, 0);
				bought = true;
				break;
			}
			// A weapon of the same slot goes for the new one, as at a shop's counter.
			const int32 slot = player->GiveWeapon((eWeaponType)items[s_cursor].weapon, items[s_cursor].ammo);
			if (slot < 0) {
				DMAudio.PlayFrontEndSound(SOUND_GARAGE_NO_MONEY, 0);
				break;
			}
			info.m_nMoney -= cost;
			player->m_nSelectedWepSlot = (int8)slot;
			CPickups::PlayWeaponBought(items[s_cursor].model);
			bought = true;
			break;
		}
		case Seller::BUY_NO_MONEY:
		case Seller::BUY_FULL:
			DMAudio.PlayFrontEndSound(SOUND_GARAGE_NO_MONEY, 0);
			break;
		default:
			break;
		}
	}

	ShowGoods(count > 0 ? items[s_cursor].model : -1, WorldOf(truck, layout.goods), CTimer::GetTimeStep() * 20.0f);
	// What the line says of itself now, after the purchase if there was one.
	ShowLine(items, count, PurchaseStatus(player, info, items, count));
	return bought;
}

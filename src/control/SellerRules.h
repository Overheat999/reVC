#pragma once

// The arms dealer's truck: the rules of SellerTruck.h and TruckShop.h. Free of engine types,
// so that checks/ForkChecks.cpp runs the same code.
//
// The engine side says what it sees: the player's money and wanted level, the truck's health,
// what the dealer's list holds. These rules say whether he comes, what he offers, when he
// drives off and how long he stays away.

namespace Seller {

enum
{
	MAX_TIERS = 4,     // the list opens in this many steps
	MAX_ITEMS = 24,    // lines of the list
};

// Numbers to tune in the game.
struct Numbers
{
	int32 callCost;          // taken when the truck stands at its place
	float waitMs;            // how long he waits for a first purchase
	float afterPurchaseMs;   // after a purchase or closing the shop he waits this long before leaving
	float cooldownMs;        // from the end of one visit to the next call
	float angryCooldownMs;   // the same after the player has shot at him, or after he was lost
	float leaveDist;         // the player farther than this from the parked truck: he leaves
	float parkedDamage;      // health the parked truck loses to bumps before he leaves
	float roadHealth;        // on the way: below this he turns back
	int32 maxWanted;         // with more stars than this he does not come, and does not stay
	int32 armourCost;        // body armour, unless the list names a price: no weapon shop's table has one
};

inline Numbers
DefaultNumbers(void)
{
	Numbers n = { 100, 120000.0f, 15000.0f, 180000.0f, 300000.0f, 80.0f, 250.0f, 500.0f, 1, 200 };
	return n;
}

// ---- may he be called ----------------------------------------------------------------

enum eCall
{
	CALL_OK,
	CALL_ACTIVE,      // a truck is ordered or here
	CALL_COOLDOWN,
	CALL_ANGRY,       // the cooldown of a dealer who was shot at
	CALL_MISSION,
	CALL_WANTED,
	CALL_NO_MONEY,
};

struct Caller
{
	bool active;
	float cooldownMs;   // left
	bool angry;         // what the cooldown is for
	bool onMission;
	int32 wanted;
	int32 money;
};

// The first that holds, in this order. A call the debug menu makes is free and skips the
// cooldown, the mission, the stars and the money: only one truck at a time holds for it.
inline eCall
MayCall(const Caller &c, const Numbers &n, bool debug)
{
	if (c.active)
		return CALL_ACTIVE;
	if (debug)
		return CALL_OK;
	if (c.cooldownMs > 0.0f)
		return c.angry ? CALL_ANGRY : CALL_COOLDOWN;
	if (c.onMission)
		return CALL_MISSION;
	if (c.wanted > n.maxWanted)
		return CALL_WANTED;
	if (c.money < n.callCost)
		return CALL_NO_MONEY;
	return CALL_OK;
}

// The truck stands at its place. The player is there to meet it when he is no farther away
// than he may walk from it later: then the fare is due and the visit begins. Otherwise the
// dealer turns round, and the call has cost nothing.
inline bool
MetOnArrival(float playerDist, const Numbers &n)
{
	return playerDist <= n.leaveDist;
}

// ---- what he offers ------------------------------------------------------------------

// The tiers that are open, bit t - 1 for tier t. saved is what the save holds: the tiers
// whose mission was passed. Tier 1 opens with the phone as well, which the same mission
// unlocks: a save from before the dealer has the phone and no record of the mission. A game
// without story missions (free roam) has everything.
inline uint32
OpenTiers(uint32 saved, bool phoneUnlocked, bool freeRoam)
{
	const uint32 all = (1u << MAX_TIERS) - 1;
	if (freeRoam)
		return all;
	return (saved | (phoneUnlocked ? 1u : 0u)) & all;
}

// The lowest tier that is not in saved, for the debug menu; 0 when all are.
inline int32
NextTier(uint32 saved)
{
	for (int32 t = 1; t <= MAX_TIERS; t++)
		if (!(saved & (1u << (t - 1))))
			return t;
	return 0;
}

struct Item
{
	int32 tier;        // 1 .. MAX_TIERS
	bool installed;    // the game has the weapon's model
};

// offer gets the lines on offer, in the order of the list, at most max of them. Returns how many.
inline int32
Offer(const Item *items, int32 n, uint32 openTiers, int32 *offer, int32 max)
{
	int32 count = 0;
	for (int32 i = 0; i < n && count < max; i++)
		if (items[i].installed && items[i].tier >= 1 && items[i].tier <= MAX_TIERS &&
		    (openTiers & (1u << (items[i].tier - 1))))
			offer[count++] = i;
	return count;
}

// The line the cursor is on after a step to the left (-1) or right (+1): round and round.
inline int32
Move(int32 cursor, int32 step, int32 count)
{
	if (count <= 0)
		return 0;
	return ((cursor + step) % count + count) % count;
}

enum eBuy
{
	BUY_OK,
	BUY_NO_MONEY,
	BUY_NOTHING,    // nothing is on offer, or the line has no price
	BUY_FULL,       // all the armour or ammunition the player can carry
};

inline eBuy
MayBuy(int32 money, int32 cost, int32 count, bool sameWeapon, int32 ammo, int32 limit)
{
	if (count <= 0 || cost <= 0)
		return BUY_NOTHING;
	if (sameWeapon && ammo >= limit)
		return BUY_FULL;
	return money >= cost ? BUY_OK : BUY_NO_MONEY;
}

// Body armour is sold whole: a purchase fills it up to what the player can wear. Who wears
// that much already is told so, whatever money he has.
inline eBuy
MayBuyArmour(int32 money, int32 cost, int32 count, float armour, float maxArmour)
{
	if (count <= 0 || cost <= 0)
		return BUY_NOTHING;
	if (armour >= maxArmour)
		return BUY_FULL;
	return money >= cost ? BUY_OK : BUY_NO_MONEY;
}

// ---- when he drives off --------------------------------------------------------------

enum eLeave
{
	STAY,
	LEAVE_ATTACKED,   // truck or dealer was shot at, blown up or struck
	LEAVE_DAMAGED,    // bumped too often, or too battered on the way to arrive
	LEAVE_MISSION,    // the player has started a mission
	LEAVE_WANTED,
	LEAVE_FAR,        // the player has walked away
	LEAVE_TIMEOUT,
};

struct Truck
{
	bool parked;           // at its place; otherwise on the way
	bool shopOpen;         // the player is looking at the goods
	bool hitByWeapon;
	float health;          // the vehicle's, now
	float healthParked;    // and when it stopped at its place
	float playerDist;
	bool onMission;
	int32 wanted;
	float leftMs;          // of his time at the place
};

// The first that holds, in this order. While the player looks at the goods the dealer does
// not count the time and does not mind how far away the player's body stands.
inline eLeave
WhyLeave(const Truck &t, const Numbers &n)
{
	if (t.hitByWeapon)
		return LEAVE_ATTACKED;
	if (t.parked ? t.healthParked - t.health > n.parkedDamage : t.health < n.roadHealth)
		return LEAVE_DAMAGED;
	if (t.onMission)
		return LEAVE_MISSION;
	if (t.wanted > n.maxWanted)
		return LEAVE_WANTED;
	if (t.parked && !t.shopOpen) {
		if (t.playerDist > n.leaveDist)
			return LEAVE_FAR;
		if (t.leftMs <= 0.0f)
			return LEAVE_TIMEOUT;
	}
	return STAY;
}

// He drives off in a hurry when he was attacked.
inline bool
Hurries(eLeave why)
{
	return why == LEAVE_ATTACKED;
}

// His time at the place after a frame of stepMs, and after a purchase.
inline float
Tick(float leftMs, float stepMs, bool shopOpen)
{
	return shopOpen ? leftMs : leftMs - stepMs;
}

inline float
AfterPurchase(float, const Numbers &n)
{
	return n.afterPurchaseMs;
}

// How long he stays away after a visit that is over.
//   arrived          the truck stood at its place and the player met it: the visit was paid for
//   attackedByPlayer the player shot at truck or dealer
//   lost             truck wrecked or dealer dead, whoever did it
// A truck that never arrived and was not attacked by the player costs no wait: it cost no money.
inline float
CooldownAfter(bool arrived, bool attackedByPlayer, bool lost, const Numbers &n, bool &angry)
{
	angry = attackedByPlayer || lost;
	return angry ? n.angryCooldownMs : arrived ? n.cooldownMs : 0.0f;
}

// ---- where things are at the back of the truck ---------------------------------------

struct Point
{
	float x, y, z;   // in the vehicle's own axes: x to its right, y forward, z up
};

struct Layout
{
	Point ring;      // where the player stands to look at the goods; the ring lies on the ground under it
	Point goods;     // where the weapon on show hangs
	Point camera;
};

// The numbers of the layout, to tune in the game.
struct LayoutNumbers
{
	float ringBack;      // the ring behind the sill
	float goodsIn;       // the weapon inside the sill
	float goodsDown;     // and below the middle of the doorway
	float cameraBack;    // the camera behind the sill
	float cameraUp;      // and above the middle of the doorway
	float rearShare;     // rear doors hinge at the back: farther back than this share of the body's rear half
};

inline LayoutNumbers
DefaultLayoutNumbers(void)
{
	LayoutNumbers n = { 1.3f, 0.30f, 0.15f, 1.5f, 0.30f, 0.6f };
	return n;
}

// The sill is where the two rear doors hinge: the middle between the hinges, as far back as
// the one that is farther back. That holds for a van, whose rear doors are at its back. On a
// car they are passenger doors and hinge amidships; then, and without rear doors, the sill is
// the middle of the body's rear edge (boxMinY: the rear end of the body, below 0; sillZ: the
// height taken for the middle of the doorway).
// cameraBack may be less than the layout's: the engine side shortens it where something
// stands behind the truck.
inline Layout
LayoutOf(bool hinges, const Point &left, const Point &right, float boxMinY, float sillZ,
	const LayoutNumbers &n, float cameraBack)
{
	Point sill;
	const float rear = boxMinY * n.rearShare;
	if (hinges && left.y < rear && right.y < rear) {
		sill.x = (left.x + right.x) * 0.5f;
		sill.y = left.y < right.y ? left.y : right.y;
		sill.z = (left.z + right.z) * 0.5f;
	} else {
		sill.x = 0.0f;
		sill.y = boxMinY;
		sill.z = sillZ;
	}
	Layout l;
	l.ring.x = sill.x;
	l.ring.y = sill.y - n.ringBack;
	l.ring.z = sill.z;
	l.goods.x = sill.x;
	l.goods.y = sill.y + n.goodsIn;
	l.goods.z = sill.z - n.goodsDown;
	l.camera.x = sill.x;
	l.camera.y = sill.y - cameraBack;
	l.camera.z = sill.z + n.cameraUp;
	return l;
}

} // namespace Seller

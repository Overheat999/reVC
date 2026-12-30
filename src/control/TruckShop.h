#ifndef __GTA_TRUCKSHOP_H__
#define __GTA_TRUCKSHOP_H__

class CObject;
class CPed;
class CVehicle;

// The shop at the back of a parked truck: the engine side of SellerRules.h for what the
// player sees and does there. SellerTruck.h brings the truck and says what is on offer.
//
// A ring lies on the ground behind the truck. The player steps into it and presses G: the
// rear doors swing open, the camera looks into the back, the weapon the cursor is on hangs
// in the doorway and turns, and the help box names it with its price. Left and right change
// the line, sprint buys, enter/exit leaves. While the shop is open the player holds the
// input (UIFOCUS_SHOP), is not drawn (the camera stands where he does: CUiFocus::HidesPlayer)
// and nothing can hurt him, the truck or its driver; the world goes on.

// One line on offer: a weapon, or body armour.
struct TruckShopItem
{
	int32 weapon;          // eWeaponType
	int32 model;           // of the weapon or the armour, for the doorway
	const char *nameKey;   // its name: an entry of data/text.ini
	int32 cost;
	int32 ammo;            // what one purchase brings
	bool armour;           // body armour: a purchase fills the player's up; weapon and ammo say nothing
};

class CTruckShop
{
public:
	// GAMESTAGE_RESET: forget. The world of the session before is gone with all it held;
	// only the input goes back.
	static void Reset(void);

	static bool IsOpen(void);

	// Every frame the truck stands at its place: the ring, the prompt, the key that opens
	// the shop, and the shop while it is open. True when the player has bought something
	// this frame. driver may be nil.
	static bool Update(CVehicle *truck, CPed *driver, const TruckShopItem *items, int32 count);

	// Opens the shop wherever the player stands; for the debug menu. False when the input is
	// not to be had or the player sits in a vehicle.
	static bool Open(CVehicle *truck, CPed *driver);
	// Doors shut, camera and controls back, the player as he was; the prompt at the ring is
	// taken down as well. Safe to call when it is not open, and when truck and driver are gone.
	static void Close(void);

	// Asks for the models of the weapons on offer, so that the first look does not wait.
	static void Prefetch(const TruckShopItem *items, int32 count);

	// The weapon in the doorway is no part of a save.
	static bool OwnsObject(const CObject *object);   // g_aRuntimeObjectOwners
};

#endif // __GTA_TRUCKSHOP_H__

#ifndef __GTA_INTERACTPOINTS_H__
#define __GTA_INTERACTPOINTS_H__

// Interaction points: places the player walks up to, marked by a ring on the ground.
//
// A module describes its kind of point once (InteractKind) and then, every frame the point
// is there for the player:
//
//   CInteractPoints::DrawMarker(kind, id, point);
//   a point with a key    if (CInteractPoints::IsAt(kind, point, playerPos)) {
//                             CInteractPoints::ShowPrompt(owner, code, "text.key");
//                             if (CUiFocus::HotkeyJustDown('G')) ...
//                         } else
//                             CInteractPoints::HidePrompt(owner);
//   a walk-in point       if (CInteractPoints::WalkedInto(kind, point, playerPos, ready, latch)) ...
//   a point on a vehicle  const CVector point = CInteractPoints::PointOn(vehicle, offset);
//                         and then as above, every frame. The ring lies on the ground under
//                         the point and goes along when the vehicle moves.
//
// Nothing is registered and nothing is kept between frames except which prompt each owner
// has up, so a point exists exactly as long as its module draws it.
//
// The carrier's consoles and the hangar's selector circle are built from this.

class CEntity;

struct InteractKind
{
	uint8  red, green, blue, alpha;   // of the marker
	float  markerSize;
	uint16 pulsePeriod;
	float  pulseFraction;
	bool   tripleRing;    // the three rings of a mission start; otherwise one ring
	float  radius;        // the player is at the point within this distance on the ground
	float  height;        // and within this distance above or below
	float  leaveRadius;   // walk-in points: how far out the player goes before it acts again
};

// Who puts up prompts. A prompt is a help message that remembers who asked for it, so that
// taking it down leaves a message that came later from the game or a script alone.
enum eInteractOwner
{
	INTERACT_NOBODY,    // every help message that does not come from here
	INTERACT_CARRIER,
	INTERACT_SELLER,    // the arms dealer's truck: the prompt at its back and the shop's line
	NUM_INTERACT_OWNERS
};

class CInteractPoints
{
public:
	// GAMESTAGE_RESET, GAMESTAGE_REPLAY_RESTORE: no owner has a prompt up.
	static void Reset(void);

	// Where offset, given in the entity's own axes (x to its right, y forward, z up), is in
	// the world. For a point that belongs to a vehicle; asked every frame, since the vehicle
	// may have moved. The caller sees to it that the entity still exists.
	static CVector PointOn(CEntity *entity, const CVector &offset);

	// id: the C3dMarkers identifier, unique to the point. The ring is put on the ground under
	// the point, which is the ground of the map and not the top of a vehicle or an object, and
	// follows a point that moves.
	static void DrawMarker(const InteractKind &kind, uint32 id, const CVector &point);

	// who: the player's position, on foot or in a vehicle.
	static bool IsAt(const InteractKind &kind, const CVector &point, const CVector &who);

	// True once per visit, when who is at the point and ready holds. latch belongs to the
	// point and to the caller, who clears it when the session resets.
	static bool WalkedInto(const InteractKind &kind, const CVector &point, const CVector &who, bool ready, bool &latch);

	// code tells the owner's prompts apart and is not 0. Asking for the prompt that is up
	// already does nothing, so one that has timed out stays away until another has been up.
	// textKey: an entry of data/text.ini; number goes where the text has ~1~.
	static void ShowPrompt(eInteractOwner owner, int32 code, const char *textKey, int32 number = -1);
	static void HidePrompt(eInteractOwner owner);
};

#endif // __GTA_INTERACTPOINTS_H__

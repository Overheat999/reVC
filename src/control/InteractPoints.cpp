#include "common.h"

#include "InteractPoints.h"
#include "InteractRules.h"
#include "ColStore.h"
#include "Entity.h"
#include "ForkText.h"
#include "Hud.h"
#include "Messages.h"
#include "PlayerInfo.h"
#include "SpecialFX.h"
#include "World.h"

static int32 s_aPromptCode[NUM_INTERACT_OWNERS];   // 0: the owner has no prompt up

void
CInteractPoints::Reset(void)
{
	for (int32 i = 0; i < NUM_INTERACT_OWNERS; i++)
		s_aPromptCode[i] = 0;
}

CVector
CInteractPoints::PointOn(CEntity *entity, const CVector &offset)
{
	return entity->GetMatrix() * offset;
}

// C3dMarkers puts a ring on the ground where it is first placed and leaves it there. The
// rings of a point that has moved since, one that belongs to a vehicle, go to where it is now.
static void
FollowPoint(uint32 id, const CVector &point)
{
	for (int32 i = 0; i < NUM3DMARKERS; i++) {
		C3dMarker &ring = C3dMarkers::m_aMarkerArray[i];
		if (!ring.m_bIsUsed || ring.m_nIdentifier != id || ring.m_nType != MARKERTYPE_CYLINDER)
			continue;
		CVector &at = ring.m_Matrix.GetPosition();
		if (!InteractRules::Moved(point.x - at.x, point.y - at.y))
			continue;
		at = point;
		// The ground under it, found the way C3dMarkers::PlaceMarker finds it for a new ring.
		// Where the map is not loaded yet, PlaceMarker looks for it at its next call.
		ring.m_bFindZOnNextPlacement = true;
		const CVector &player = FindPlayerCentreOfWorld(0);
		if (SQR(player.x - point.x) + SQR(player.y - point.y) < SQR(100.0f) &&
		    CColStore::HasCollisionLoaded(CVector2D(point))) {
			const float ground = CWorld::FindGroundZFor3DCoord(point.x, point.y, point.z + 1.0f, nil);
			if (ground != 0.0f)
				at.z = ground - 0.05f * ring.m_fStdSize;
			ring.m_bFindZOnNextPlacement = false;
		}
	}
}

void
CInteractPoints::DrawMarker(const InteractKind &kind, uint32 id, const CVector &point)
{
	CVector pos = point;
	if (kind.tripleRing)
		C3dMarkers::PlaceMarkerSet(id, MARKERTYPE_CYLINDER, pos, kind.markerSize,
			kind.red, kind.green, kind.blue, kind.alpha, kind.pulsePeriod, kind.pulseFraction, 0);
	else
		C3dMarkers::PlaceMarker(id, MARKERTYPE_CYLINDER, pos, kind.markerSize,
			kind.red, kind.green, kind.blue, kind.alpha, kind.pulsePeriod, kind.pulseFraction, 1);
	FollowPoint(id, point);
}

bool
CInteractPoints::IsAt(const InteractKind &kind, const CVector &point, const CVector &who)
{
	return InteractRules::At(who.x - point.x, who.y - point.y, who.z - point.z, kind.radius, kind.height);
}

bool
CInteractPoints::WalkedInto(const InteractKind &kind, const CVector &point, const CVector &who, bool ready, bool &latch)
{
	return InteractRules::WalkedInto(IsAt(kind, point, who),
		InteractRules::Left(who.x - point.x, who.y - point.y, kind.leaveRadius), ready, latch);
}

void
CInteractPoints::ShowPrompt(eInteractOwner owner, int32 code, const char *textKey, int32 number)
{
	if (s_aPromptCode[owner] == code)
		return;
	s_aPromptCode[owner] = code;
	wchar text[HELP_MSG_LENGTH];
	CMessages::InsertNumberInString(CForkText::Get(textKey), number, -1, -1, -1, -1, -1, text);
	CHud::SetHelpMessage(text, true, false, owner);
}

void
CInteractPoints::HidePrompt(eInteractOwner owner)
{
	if (s_aPromptCode[owner] == 0)
		return;
	s_aPromptCode[owner] = 0;
	// Only while this owner's prompt is the last help message asked for.
	if (CHud::m_HelpMessageOwner == owner)
		CHud::SetHelpMessage(nil, true);
}

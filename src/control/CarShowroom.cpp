#include "common.h"

#include "CarShowroom.h"
#include "Automobile.h"
#include "Bike.h"
#include "Camera.h"
#include "CarValues.h"
#include "DMAudio.h"
#include "DataFile.h"
#include "Font.h"
#include "ForkText.h"
#include "Frontend.h"
#include "Game.h"
#include "General.h"
#include "Hud.h"
#include "InteractPoints.h"
#include "MapMode.h"
#include "ModelInfo.h"
#include "OwnedCars.h"
#include "Pad.h"
#include "PlayerPed.h"
#include "Pools.h"
#include "Radar.h"
#include "RadarIcons.h"
#include "Replay.h"
#include "RwHelper.h"
#include "Script.h"
#include "Sprite2d.h"
#include "Streaming.h"
#include "Text.h"
#include "Timecycle.h"
#include "Timer.h"
#include "UiFocus.h"
#include "Vehicle.h"
#include "VehicleModelInfo.h"
#include "Wanted.h"
#include "World.h"

namespace {

enum eShowroomStep
{
	STEP_CATEGORY = 0,
	STEP_MODEL,
	STEP_COLOR,
};

enum eShowroomNotice
{
	NOTICE_NONE = 0,
	NOTICE_NO_MONEY,
	NOTICE_GARAGE_FULL,
	NOTICE_MISSING_MODEL,
	NOTICE_LOADING,
	NOTICE_NOT_READY,
};

enum
{
	MAX_CATEGORIES = 8,
	MAX_CARS_PER_CAT = 24,
	MAX_PALETTE_COLORS = 32,
	SHOWROOM_MARKER_ID = 0x43534850u, // 'CSHP'
};

struct ShowroomCar
{
	char modelName[24];
	int32 modelId;
	int32 fallbackPrice;
};

struct ShowroomCategory
{
	char key[24];
	char nameKey[48];
	ShowroomCar cars[MAX_CARS_PER_CAT];
	int32 numCars;
};

struct ShowroomColor
{
	uint8 id;
	char nameKey[32];
};

// Same three-ring pink selector style as the Escobar hangar circle.
static const InteractKind kShowroomSelector = {
	SPHERE_MARKER_R, SPHERE_MARKER_G, SPHERE_MARKER_B, SPHERE_MARKER_A,
	1.5f, SPHERE_MARKER_PULSE_PERIOD, SPHERE_MARKER_PULSE_FRACTION, true,
	1.65f, 3.0f, 2.35f
};

static const float kSpawnRange = 140.0f;
static const float kDespawnRange = 175.0f;
static const int32 kDefaultPrice = 12000;
static const float kMinLuminance = 30.0f; // Exclude black and near-black in the shaded bay.

// Default layout inside washbuild021 bay (X=[-68.23..-53.31], Y=[-1408.97..-1388.94]), overridden by data/carshop.ini.
static CVector s_markerPos(-55.8f, -1402.8f, 9.5f);
static CVector s_bayPos(-60.5f, -1399.0f, 9.5f);
static float s_bayHeadingDeg = 245.0f;
static CVector s_camPos(-53.6f, -1394.8f, 11.75f);
static CVector s_camLookAt(-59.5f, -1400.7f, 10.75f);
static CVector s_camFallbackPos(-53.6f, -1397.8f, 11.75f);
// Exterior signboard centered above the washbuild021 doorway (X=-52.703, Y=[-1404.28..-1393.63], Z=[13.502..16.577]).
static CVector s_signPos(-52.703f, -1398.955f, 15.04f);
static CVector s_signSize(8.75f, 2.30f, 0.18f); // width (Y), height (Z), depth (+X)
static CSprite2d s_signSprite;
static bool s_bSignLoadTried = false;

static ShowroomCategory s_cats[MAX_CATEGORIES];
static int32 s_numCats = 0;

static ShowroomColor s_palette[MAX_PALETTE_COLORS];
static int32 s_numPalette = 0;

// Persistent in-memory showroom state (canceling keeps the last previewed car/colour).
static int32 s_displayModel = -1;
static int32 s_displayColour = 1; // white fallback

// Live display entity (never saved).
static CVehicle *s_pDisplayVeh = nil;
static int32 s_savedVehRef = -1;
static int32 s_spawnedModel = -1;
static int32 s_blip = -1;
static CVector s_spawnedPos(0.0f, 0.0f, 0.0f);
static float s_spawnedHeadingRad = 0.0f;

// Menu state machine.
static bool s_bMenuActive = false;
static bool s_bShowcaseHold = false;
static uint32 s_showcaseEndMs = 0;
static const char *s_showcaseMsgKey = nil;
static bool s_bWasFrontendBusy = false;
static bool s_bWaitStepOut = false;

static eShowroomStep s_step = STEP_CATEGORY;
static int32 s_catCursor = 0;
static int32 s_carCursor = 0;
static int32 s_colCursor = 0;

static eShowroomNotice s_notice = NOTICE_NONE;
static uint32 s_noticeEndMs = 0;

#ifdef GTA_REPLAY
static int32 s_replaySavedModel = -1;
static int32 s_replaySavedColour = 1;
#endif

static bool
ParseVec3(const char *s, CVector &out)
{
	char buf[128];
	strncpy(buf, s, sizeof(buf) - 1);
	buf[sizeof(buf) - 1] = '\0';
	char *p1 = buf;
	char *c1 = strchr(p1, ',');
	if (!c1) return false;
	*c1 = '\0';
	char *p2 = c1 + 1;
	char *c2 = strchr(p2, ',');
	if (!c2) return false;
	*c2 = '\0';
	char *p3 = c2 + 1;
	float x, y, z;
	if (!DataFile::Number(DataFile::Trim(p1), x) ||
	    !DataFile::Number(DataFile::Trim(p2), y) ||
	    !DataFile::Number(DataFile::Trim(p3), z))
		return false;
	out = CVector(x, y, z);
	return true;
}

static bool
IsColourAllowed(int32 colId)
{
	if (colId <= 0 || colId > 255)
		return false;
	const RwRGBA &c = CVehicleModelInfo::ms_vehicleColourTable[colId];
	if (c.alpha != 0xFF)
		return true; // palette not loaded yet; defer exact luminance check until runtime
	const float lum = 0.299f * c.red + 0.587f * c.green + 0.114f * c.blue;
	return lum >= kMinLuminance;
}

static bool
IsPaletteIndexAllowed(int32 idx)
{
	if (idx < 0 || idx >= s_numPalette)
		return false;
	return IsColourAllowed(s_palette[idx].id);
}

static int32
FindPaletteIndex(int32 colId)
{
	for (int32 i = 0; i < s_numPalette; i++)
		if (s_palette[i].id == colId)
			return i;
	return -1;
}

static int32
FirstAllowedColour(void)
{
	for (int32 i = 0; i < s_numPalette; i++)
		if (IsPaletteIndexAllowed(i))
			return s_palette[i].id;
	return 1; // white in VC carcols.dat
}

static int32
ResolveCarModel(ShowroomCar &car)
{
	if (car.modelId != -2)
		return car.modelId;
	for (int32 id = 0; id < MODELINFOSIZE; id++) {
		CBaseModelInfo *mi = CModelInfo::GetModelInfo(id);
		if (!mi || mi->GetModelType() != MITYPE_VEHICLE || CGeneral::faststricmp(mi->GetModelName(), car.modelName))
			continue;
		const int32 vt = ((CVehicleModelInfo *)mi)->m_vehicleType;
		if (vt == VEHICLE_TYPE_CAR || vt == VEHICLE_TYPE_BIKE) {
			car.modelId = id;
			return id;
		}
		break;
	}
	car.modelId = -1;
	return -1;
}

static int32
GetCarPrice(const ShowroomCar &car, int32 modelId)
{
	if (modelId >= 0) {
		const CarValue *cv = CCarValues::Find(modelId);
		if (cv && cv->value > 0)
			return cv->value;
	}
	return car.fallbackPrice > 0 ? car.fallbackPrice : kDefaultPrice;
}

static const wchar *
GetCarDisplayName(const ShowroomCar &car, int32 modelId)
{
	static wchar s_fallback[32];
	if (modelId >= 0) {
		CBaseModelInfo *base = CModelInfo::GetModelInfo(modelId);
		if (base && base->GetModelType() == MITYPE_VEHICLE) {
			const char *gxtKey = ((CVehicleModelInfo *)base)->m_gameName;
			if (gxtKey && gxtKey[0]) {
				wchar *txt = TheText.Get((char *)gxtKey);
				if (txt && txt[0])
					return txt;
			}
		}
	}
	AsciiToUnicode(car.modelName, s_fallback);
	return s_fallback;
}

static const wchar *
GetColourDisplayName(int32 paletteIdx)
{
	static wchar s_fallback[16];
	if (paletteIdx >= 0 && paletteIdx < s_numPalette) {
		if (s_palette[paletteIdx].nameKey[0])
			return CForkText::Get(s_palette[paletteIdx].nameKey);
		char buf[16];
		sprintf(buf, "#%d", s_palette[paletteIdx].id);
		AsciiToUnicode(buf, s_fallback);
		return s_fallback;
	}
	AsciiToUnicode("-", s_fallback);
	return s_fallback;
}

static void
ShowNotice(eShowroomNotice notice, uint32 durationMs = 2200)
{
	s_notice = notice;
	s_noticeEndMs = CTimer::GetTimeInMilliseconds() + durationMs;
}

static CVehicle *
ResolveDisplayVehicle(void)
{
	if (!s_pDisplayVeh || s_savedVehRef < 0)
		return nil;
	CVehicle *v = CPools::GetVehiclePool()->GetAt(s_savedVehRef);
	if (v != s_pDisplayVeh) {
		s_pDisplayVeh = nil;
		s_savedVehRef = -1;
		s_spawnedModel = -1;
		return nil;
	}
	return v;
}

static bool
DisplayInUse(const CVehicle *v)
{
	if (!v)
		return false;
	if (v->pDriver || v->m_nNumPassengers || v->m_nNumGettingIn || v->m_nGettingInFlags ||
	    v->m_nGettingOutFlags || v->bIsBeingCarJacked)
		return true;
	for (int32 i = 0; i < ARRAY_SIZE(v->pPassengers); i++)
		if (v->pPassengers[i])
			return true;
	return false;
}

static bool
DisplayReady(int32 model)
{
	CVehicle *v = ResolveDisplayVehicle();
	return model >= 0 && model == s_displayModel && model == s_spawnedModel &&
		v && v->GetModelIndex() == model && v->m_rwObject && !v->bRemoveFromWorld &&
		CStreaming::HasModelLoaded(model) && !DisplayInUse(v);
}

static void
RejectPreview(int32 model)
{
	if (model < 0)
		ShowNotice(NOTICE_MISSING_MODEL);
	else
		ShowNotice(CStreaming::HasModelLoaded(model) ? NOTICE_NOT_READY : NOTICE_LOADING, 900);
	DMAudio.PlayFrontEndSound(SOUND_FRONTEND_FAIL, 0);
}

static bool
DestroyDisplayVehicle(void)
{
	CVehicle *v = ResolveDisplayVehicle();
	// A vehicle destructor flags its occupants for removal, including the player.
	if (DisplayInUse(v))
		return false;
	if (v) {
		CWorld::Remove(v);
		delete v;
	}
	s_pDisplayVeh = nil;
	s_savedVehRef = -1;
	s_spawnedModel = -1;
	return true;
}

static void
LockDownDisplayVehicle(CVehicle *v)
{
	v->m_nDoorLock = CARLOCK_LOCKED;
	v->bBulletProof = true;
	v->bTyresDontBurst = true;
	v->bFireProof = true;
	v->bExplosionProof = true;
	v->bCollisionProof = true;
	v->bMeleeProof = true;
	v->bCanBeDamaged = false;
	v->bLightsOn = false;
	v->bEngineOn = false;
	v->bUsesCollision = true;
	v->SetIsStatic(true);
	v->bInfiniteMass = true;
	v->bIsFrozen = true;
	v->m_fHealth = 1000.0f;
	v->SetStatus(STATUS_ABANDONED);
	v->m_vecMoveSpeed = CVector(0.0f, 0.0f, 0.0f);
	v->m_vecTurnSpeed = CVector(0.0f, 0.0f, 0.0f);
}

static int32
FixedFactoryColour(int32 modelId)
{
	if (modelId < 0)
		return -1;
	CBaseModelInfo *base = CModelInfo::GetModelInfo(modelId);
	if (!base || base->GetModelType() != MITYPE_VEHICLE)
		return -1;
	// Cuban Hermes has a baked black+flames body and only one minor accent material; pin to carcols.dat (1,1).
	if (CGeneral::faststricmp(base->GetModelName(), "cuban") == 0)
		return 1;
	return -1;
}

static bool
HasEditablePaint(int32 modelId)
{
	if (modelId < 0)
		return false;
	if (FixedFactoryColour(modelId) >= 0)
		return false;
	CBaseModelInfo *base = CModelInfo::GetModelInfo(modelId);
	if (!base || base->GetModelType() != MITYPE_VEHICLE)
		return false;
	CVehicleModelInfo *mi = (CVehicleModelInfo *)base;
	// Some VC vehicles (e.g. sabretur, patriot, angel) have baked liveries with no editable paint materials.
	return (mi->m_materials1[0] != nil) || (mi->m_materials2[0] != nil);
}

static void
ApplyColourToVehicle(CVehicle *v, int32 colId)
{
	if (!v)
		return;
	const int32 fixed = FixedFactoryColour(v->GetModelIndex());
	if (fixed >= 0) {
		v->m_currentColour1 = (uint8)fixed;
		v->m_currentColour2 = (uint8)fixed;
		return;
	}
	if (!IsColourAllowed(colId))
		return;
	// Mirror single showroom colour onto secondary too so c2-dominant cars (rancher, hotring, hermes, esperant) visibly change.
	v->m_currentColour1 = (uint8)colId;
	v->m_currentColour2 = (uint8)colId;
}

static bool
OwnsShowroomCamera(void)
{
	return TheCamera.WhoIsInControlOfTheCamera == CAMCONTROL_CARSHOP &&
	       TheCamera.m_bLookingAtVector && TheCamera.m_iModeToGoTo == CCam::MODE_FIXED;
}

static void
ActivateShowroomCamera(void)
{
	CVector camPos = s_camPos;
	if (!CWorld::GetIsLineOfSightClear(camPos, s_camLookAt, true, false, false, false, false, false, false))
		camPos = s_camFallbackPos;
	TheCamera.SetCamPositionForFixedMode(camPos, CVector(0.0f, 0.0f, 0.0f));
	TheCamera.TakeControlNoEntity(s_camLookAt, JUMP_CUT, CAMCONTROL_CARSHOP);
}

struct PlayerProofs
{
	bool bullet, fire, explosion, collision, melee;
	bool ignoredByEveryone;
};

static bool s_bHasSavedPlayerSafety = false;
static PlayerProofs s_savedPlayerSafety;

static void
EnterPlayerSafeMode(CPlayerPed *pPed)
{
	if (!pPed || s_bHasSavedPlayerSafety)
		return;
	s_savedPlayerSafety.bullet = !!pPed->bBulletProof;
	s_savedPlayerSafety.fire = !!pPed->bFireProof;
	s_savedPlayerSafety.explosion = !!pPed->bExplosionProof;
	s_savedPlayerSafety.collision = !!pPed->bCollisionProof;
	s_savedPlayerSafety.melee = !!pPed->bMeleeProof;
	s_savedPlayerSafety.ignoredByEveryone = pPed->m_pWanted && !!pPed->m_pWanted->m_bIgnoredByEveryone;
	pPed->bBulletProof = true;
	pPed->bFireProof = true;
	pPed->bExplosionProof = true;
	pPed->bCollisionProof = true;
	pPed->bMeleeProof = true;
	if (pPed->m_pWanted)
		pPed->m_pWanted->m_bIgnoredByEveryone = true;
	s_bHasSavedPlayerSafety = true;
}

static void
LeavePlayerSafeMode(void)
{
	if (!s_bHasSavedPlayerSafety)
		return;
	CPlayerPed *pPed = FindPlayerPed();
	if (pPed) {
		pPed->bBulletProof = s_savedPlayerSafety.bullet;
		pPed->bFireProof = s_savedPlayerSafety.fire;
		pPed->bExplosionProof = s_savedPlayerSafety.explosion;
		pPed->bCollisionProof = s_savedPlayerSafety.collision;
		pPed->bMeleeProof = s_savedPlayerSafety.melee;
		if (pPed->m_pWanted)
			pPed->m_pWanted->m_bIgnoredByEveryone = s_savedPlayerSafety.ignoredByEveryone;
	}
	s_bHasSavedPlayerSafety = false;
}

static void
ResetMenuState(bool restorePlayer)
{
	s_bMenuActive = false;
	s_bShowcaseHold = false;
	s_showcaseEndMs = 0;
	s_showcaseMsgKey = nil;
	s_bWasFrontendBusy = false;
	s_notice = NOTICE_NONE;
	s_noticeEndMs = 0;
	if (restorePlayer)
		LeavePlayerSafeMode();
	else
		s_bHasSavedPlayerSafety = false;
	CUiFocus::Release(UIFOCUS_CARSHOP);
}

static void
CloseShowroomMenu(bool swallowExit = false)
{
	if (OwnsShowroomCamera() && FindPlayerPed())
		TheCamera.RestoreWithJumpCut();
	if (swallowExit)
		CPad::ConsumeShopExit();
	ResetMenuState(true);
}

static int32
FindDefaultDisplayModel(void)
{
	// Prefer the most recently owned car if it exists in this build.
	const int32 ownedCount = COwnedCars::GetCount();
	for (int32 i = ownedCount - 1; i >= 0; i--) {
		const int32 mid = COwnedCars::GetModel(i);
		if (mid >= 0) {
			CBaseModelInfo *base = CModelInfo::GetModelInfo(mid);
			if (base && base->GetModelType() == MITYPE_VEHICLE) {
				const int32 vt = ((CVehicleModelInfo *)base)->m_vehicleType;
				if (vt == VEHICLE_TYPE_CAR || vt == VEHICLE_TYPE_BIKE)
					return mid;
			}
		}
	}
	// Otherwise pick the first valid showroom car.
	for (int32 c = 0; c < s_numCats; c++) {
		for (int32 i = 0; i < s_cats[c].numCars; i++) {
			const int32 mid = ResolveCarModel(s_cats[c].cars[i]);
			if (mid >= 0)
				return mid;
		}
	}
	return -1;
}

static void
EnsureDisplayModelSelected(void)
{
	if (s_displayModel >= 0)
		return;
	s_displayModel = FindDefaultDisplayModel();
	if (!IsColourAllowed(s_displayColour))
		s_displayColour = FirstAllowedColour();
}

static bool
FindCarInCatalog(int32 modelId, int32 &outCat, int32 &outIdx)
{
	for (int32 c = 0; c < s_numCats; c++) {
		for (int32 i = 0; i < s_cats[c].numCars; i++) {
			if (ResolveCarModel(s_cats[c].cars[i]) == modelId) {
				outCat = c;
				outIdx = i;
				return true;
			}
		}
	}
	return false;
}

static void
PreviewCar(int32 modelId, int32 preferColour = -1)
{
	if (modelId < 0)
		return;
	s_displayModel = modelId;
	if (preferColour >= 0 && IsColourAllowed(preferColour)) {
		s_displayColour = preferColour;
	} else {
		const int32 owned = COwnedCars::Find(modelId);
		if (owned >= 0) {
			const Owned::Car *oc = COwnedCars::Get(owned);
			if (oc && (oc->flags & Owned::CAR_COLOURED) && IsColourAllowed(oc->colour))
				s_displayColour = oc->colour;
		}
	}
	if (!IsColourAllowed(s_displayColour))
		s_displayColour = FirstAllowedColour();
	CVehicle *cur = ResolveDisplayVehicle();
	if (cur && s_spawnedModel == modelId)
		ApplyColourToVehicle(cur, s_displayColour);
}

static void
UpdateDisplayVehicle(const CVector &playerPos)
{
	const float dist = (playerPos - s_bayPos).Magnitude2D();
	CVehicle *cur = ResolveDisplayVehicle();

	if (dist > kDespawnRange) {
		if (cur)
			DestroyDisplayVehicle();
		return;
	}

	if (DisplayInUse(cur))
		return;
	if (cur) {
		// Enforce locked/invincible/immovable state against any physics nudge.
		LockDownDisplayVehicle(cur);
		if ((cur->GetPosition() - s_spawnedPos).MagnitudeSqr() > 0.0004f) {
			cur->SetPosition(s_spawnedPos);
			cur->SetOrientation(0.0f, 0.0f, s_spawnedHeadingRad);
			cur->GetMatrix().UpdateRW();
			cur->UpdateRwFrame();
		}
	}

	if (dist > kSpawnRange)
		return;

	EnsureDisplayModelSelected();
	if (s_displayModel < 0)
		return;

	// Already displaying the requested model: just ensure colour matches.
	if (cur && s_spawnedModel == s_displayModel) {
		ApplyColourToVehicle(cur, s_displayColour);
		return;
	}

	// Keep an ordinary request queued, not pinned. Leave other owners' protected requests untouched.
	const CStreamingInfo &stream = CStreaming::ms_aInfoForModel[s_displayModel];
	if (stream.m_loadState != STREAMSTATE_LOADED) {
		if (stream.m_loadState == STREAMSTATE_NOTLOADED ||
		    (stream.m_loadState == STREAMSTATE_INQUEUE && !(stream.m_flags & (STREAMFLAGS_KEEP_IN_MEMORY | STREAMFLAGS_PRIORITY))))
			CStreaming::RequestModel(s_displayModel, STREAMFLAGS_DEPENDENCY);
		if (s_bMenuActive)
			ShowNotice(NOTICE_LOADING, 400);
		return;
	}

	// Check real bay floor collision before spawning.
	bool foundGround = false;
	const float gZ = CWorld::FindGroundZFor3DCoord(s_bayPos.x, s_bayPos.y, s_bayPos.z + 2.5f, &foundGround);
	if (!foundGround || Abs(gZ - s_bayPos.z) > 2.5f)
		return;

	CBaseModelInfo *base = CModelInfo::GetModelInfo(s_displayModel);
	if (!base || base->GetModelType() != MITYPE_VEHICLE)
		return;
	const int32 vt = ((CVehicleModelInfo *)base)->m_vehicleType;
	if (vt != VEHICLE_TYPE_CAR && vt != VEHICLE_TYPE_BIKE)
		return;

	// Replace old vehicle now that the new model is resident and collision is ready.
	if (cur && !DestroyDisplayVehicle())
		return;

	CVehicle *v = nil;
	if (vt == VEHICLE_TYPE_BIKE)
		v = new CBike(s_displayModel, MISSION_VEHICLE);
	else
		v = new CAutomobile(s_displayModel, MISSION_VEHICLE);
	if (!v) {
		if (s_bMenuActive)
			ShowNotice(NOTICE_NOT_READY, 400);
		return;
	}

	LockDownDisplayVehicle(v);
	ApplyColourToVehicle(v, s_displayColour);

	const float baseOff = v->GetDistanceFromCentreOfMassToBaseOfModel();
	const float finalZ = gZ + baseOff + (vt == VEHICLE_TYPE_BIKE ? 0.04f : 0.02f);
	s_spawnedPos = CVector(s_bayPos.x, s_bayPos.y, finalZ);
	s_spawnedHeadingRad = DEGTORAD(s_bayHeadingDeg);
	v->SetPosition(s_spawnedPos);
	v->SetOrientation(0.0f, 0.0f, s_spawnedHeadingRad);
	v->GetMatrix().UpdateRW();
	v->UpdateRwFrame();
	CWorld::Add(v);

	s_pDisplayVeh = v;
	s_savedVehRef = CPools::GetVehicleRef(v);
	s_spawnedModel = s_displayModel;
	if (s_notice == NOTICE_LOADING || s_notice == NOTICE_NOT_READY)
		s_notice = NOTICE_NONE;
}

static void
LoadDefaultPalette(void)
{
	static const uint8 kIds[] = { 1, 78, 75, 72, 14, 3, 27, 6, 46, 47, 2, 7, 59, 68, 37 };
	static const char *const kNames[] = {
		"carshop.col.white", "carshop.col.silver", "carshop.col.grey", "carshop.col.dgrey",
		"carshop.col.red", "carshop.col.crimson", "carshop.col.orange", "carshop.col.yellow",
		"carshop.col.green", "carshop.col.mint", "carshop.col.blue", "carshop.col.skyblue",
		"carshop.col.iceblue", "carshop.col.purple", "carshop.col.gold"
	};
	s_numPalette = 0;
	for (size_t i = 0; i < ARRAY_SIZE(kIds) && s_numPalette < MAX_PALETTE_COLORS; i++) {
		s_palette[s_numPalette].id = kIds[i];
		strcpy(s_palette[s_numPalette].nameKey, kNames[i]);
		s_numPalette++;
	}
}

static void
ParseCarList(ShowroomCategory &cat, const char *value)
{
	char buf[1024];
	strncpy(buf, value, sizeof(buf) - 1);
	buf[sizeof(buf) - 1] = '\0';
	char *tok = strtok(buf, ",");
	while (tok && cat.numCars < MAX_CARS_PER_CAT) {
		char *entry = DataFile::Trim(tok);
		if (entry[0]) {
			int32 price = 0;
			char *colon = strchr(entry, ':');
			if (colon) {
				*colon = '\0';
				DataFile::Integer(DataFile::Trim(colon + 1), 1, 10000000, price);
				entry = DataFile::Trim(entry);
			}
			if (DataFile::Identifier(entry, sizeof(cat.cars[0].modelName))) {
				ShowroomCar &car = cat.cars[cat.numCars++];
				strcpy(car.modelName, entry);
				car.modelId = -2;
				car.fallbackPrice = price;
			}
		}
		tok = strtok(nil, ",");
	}
}

static void
ParsePaletteList(const char *value)
{
	char buf[1024];
	strncpy(buf, value, sizeof(buf) - 1);
	buf[sizeof(buf) - 1] = '\0';
	s_numPalette = 0;
	char *tok = strtok(buf, ",");
	while (tok && s_numPalette < MAX_PALETTE_COLORS) {
		char *entry = DataFile::Trim(tok);
		if (entry[0]) {
			char *colon = strchr(entry, ':');
			char nameKey[32] = "";
			if (colon) {
				*colon = '\0';
				strncpy(nameKey, DataFile::Trim(colon + 1), sizeof(nameKey) - 1);
				entry = DataFile::Trim(entry);
			}
			int32 id = -1;
			if (DataFile::Integer(entry, 1, 255, id)) {
				s_palette[s_numPalette].id = (uint8)id;
				strcpy(s_palette[s_numPalette].nameKey, nameKey);
				s_numPalette++;
			}
		}
		tok = strtok(nil, ",");
	}
}

static void
DrawTrapezoid(float l, float t, float r, float b, const CRGBA &col)
{
	CSprite2d::Draw2DPolygon(
		SCREEN_SCALE_X(l + 4.0f), SCREEN_SCALE_Y(t),
		SCREEN_SCALE_X(r),        SCREEN_SCALE_Y(t - 6.0f),
		SCREEN_SCALE_X(l),        SCREEN_SCALE_Y(b),
		SCREEN_SCALE_X(r - 5.0f), SCREEN_SCALE_Y(b + 6.0f),
		col);
}

} // namespace

void
CCarShowroom::LoadData(void)
{
	s_numCats = 0;
	s_numPalette = 0;
	if (!MapMode::HasFeature(MAPFEAT_VC_SHOPS))
		return;

	static const char kFile[] = "carshop.ini";
	enum eSec { SEC_NONE, SEC_SHOP, SEC_PALETTE, SEC_CAT } secType = SEC_NONE;
	ShowroomCategory curCat;
	memset(&curCat, 0, sizeof(curCat));
	bool present = false;

	DataFile::ReadSections(kFile, true, present,
		[&](const char *name, int row) -> bool {
			(void)row;
			if (DataFile::Same(name, "shop")) {
				secType = SEC_SHOP;
				return true;
			}
			if (DataFile::Same(name, "palette")) {
				secType = SEC_PALETTE;
				return true;
			}
			if (s_numCats >= MAX_CATEGORIES || !DataFile::Identifier(name, sizeof(curCat.key))) {
				secType = SEC_NONE;
				return false;
			}
			memset(&curCat, 0, sizeof(curCat));
			strcpy(curCat.key, name);
			snprintf(curCat.nameKey, sizeof(curCat.nameKey), "carshop.cat.%s", name);
			secType = SEC_CAT;
			return true;
		},
		[&](const char *key, const char *value, int row) -> bool {
			(void)row;
			if (secType == SEC_SHOP) {
				if (DataFile::Same(key, "MarkerPos")) return ParseVec3(value, s_markerPos);
				if (DataFile::Same(key, "BayPos")) return ParseVec3(value, s_bayPos);
				if (DataFile::Same(key, "BayHeading")) return DataFile::Number(value, s_bayHeadingDeg, -360.0, 360.0);
				if (DataFile::Same(key, "CamPos")) return ParseVec3(value, s_camPos);
				if (DataFile::Same(key, "CamLookAt")) return ParseVec3(value, s_camLookAt);
				if (DataFile::Same(key, "CamFallbackPos")) return ParseVec3(value, s_camFallbackPos);
				if (DataFile::Same(key, "SignPos")) return ParseVec3(value, s_signPos);
				if (DataFile::Same(key, "SignSize")) return ParseVec3(value, s_signSize);
				return false;
			}
			if (secType == SEC_PALETTE) {
				if (DataFile::Same(key, "Colours")) {
					ParsePaletteList(value);
					return s_numPalette > 0;
				}
				return false;
			}
			if (secType == SEC_CAT) {
				if (DataFile::Same(key, "NameKey")) {
					strncpy(curCat.nameKey, value, sizeof(curCat.nameKey) - 1);
					curCat.nameKey[sizeof(curCat.nameKey) - 1] = '\0';
					return true;
				}
				if (DataFile::Same(key, "Cars")) {
					ParseCarList(curCat, value);
					return true;
				}
				return false;
			}
			return false;
		},
		[&]() {
			if (secType == SEC_CAT && curCat.numCars > 0 && s_numCats < MAX_CATEGORIES)
				s_cats[s_numCats++] = curCat;
			secType = SEC_NONE;
		});

	if (s_numPalette == 0)
		LoadDefaultPalette();
}

static void
ClearShowroomBlip(void)
{
	if (s_blip != -1) {
		CRadar::ClearBlip(s_blip);
		s_blip = -1;
	}
}

static void
EnsureShowroomBlip(void)
{
	const int32 icon = CRadarIcons::Find("carshop");
	if (icon < 0) {
		ClearShowroomBlip();
		return;
	}
	if (s_blip != -1) {
		const int32 idx = CRadar::GetActualBlipArrayIndex(s_blip);
		if (idx >= 0 && CRadar::ms_RadarTrace[idx].m_eRadarSprite == icon)
			return;
		ClearShowroomBlip();
	}
	s_blip = CRadar::SetCoordBlip(BLIP_COORD, s_markerPos, 0, BLIP_DISPLAY_BLIP_ONLY);
	if (s_blip != -1)
		CRadar::SetBlipSprite(s_blip, icon);
}

void
CCarShowroom::Reset(void)
{
	ResetMenuState(false);
	s_bWaitStepOut = false;
	s_pDisplayVeh = nil;
	s_savedVehRef = -1;
	s_spawnedModel = -1;
	s_blip = -1;
	s_displayModel = -1;
	s_displayColour = FirstAllowedColour();
	s_step = STEP_CATEGORY;
	s_catCursor = 0;
	s_carCursor = 0;
	s_colCursor = 0;
}

bool
CCarShowroom::IsMenuActive(void)
{
	return s_bMenuActive || s_bShowcaseHold;
}

bool
CCarShowroom::IsManagedVehicle(const CVehicle *vehicle)
{
	if (!vehicle || !s_pDisplayVeh)
		return false;
	return vehicle == s_pDisplayVeh && ResolveDisplayVehicle() == vehicle;
}

bool
CCarShowroom::OwnsRadarBlip(int32 arrayIndex)
{
	return arrayIndex >= 0 && s_blip != -1 && CRadar::GetActualBlipArrayIndex(s_blip) == arrayIndex;
}

void
CCarShowroom::Update(void)
{
	if (CReplay::IsPlayingBack())
		return;
	if (!MapMode::HasFeature(MAPFEAT_VC_SHOPS) || s_numCats <= 0) {
		ClearShowroomBlip();
		if (IsMenuActive())
			CloseShowroomMenu();
		return;
	}

	EnsureShowroomBlip();

	CPlayerPed *pPed = FindPlayerPed();
	CPad *pad = CPad::GetPad(0);

	const uint32 inTheWay = CUiFocus::InTheWay(UIFOCUS_CARSHOP);
	const bool bFrontendBusy = (inTheWay & UIBUSY_MENU) != 0;
	const bool bSuppressEdge = s_bWasFrontendBusy;
	s_bWasFrontendBusy = bFrontendBusy;
	const bool cutscene = (inTheWay & (UIBUSY_CUTSCENE | UIBUSY_WIDESCREEN)) != 0;

	if (pPed)
		UpdateDisplayVehicle(pPed->GetPosition());

	if (!IsMenuActive() && OwnsShowroomCamera())
		CloseShowroomMenu();

	if (IsMenuActive() &&
	    (!OwnsShowroomCamera() || !CUiFocus::MayStay(UIFOCUS_CARSHOP) ||
	     !pPed || pPed->bInVehicle || pPed->DyingOrDead() || pPed->GetPedState() == PED_ARRESTED ||
	     CTheScripts::IsPlayerOnAMission() || CWorld::Players[CWorld::PlayerInFocus].IsPlayerInRemoteMode())) {
		CloseShowroomMenu();
		return;
	}

	if (s_bShowcaseHold && !bFrontendBusy) {
		const bool bSkip = !bSuppressEdge && (
			pad->GetEnterJustDown() || pad->GetBackspaceJustDown() ||
			pad->GetCharJustDown('F') || pad->GetCharJustDown('f') ||
			pad->GetCharJustDown('W') || pad->GetCharJustDown('w') ||
			pad->GetCharJustDown('S') || pad->GetCharJustDown('s') ||
			pad->GetRightMouseJustDown() || pad->GetCrossJustDown() || pad->GetTriangleJustDown());
		if (bSkip || (int32)(CTimer::GetTimeInMilliseconds() - s_showcaseEndMs) >= 0)
			CloseShowroomMenu(bSkip);
		return;
	}

	if (s_bMenuActive && !bFrontendBusy) {
		if (pPed) {
			pPed->SetMoveSpeed(0.0f, 0.0f, 0.0f);
			pPed->SetTurnSpeed(0.0f, 0.0f, 0.0f);
		}
		if (bSuppressEdge)
			return;

		const bool bUp = pad->GetCharJustDown('W') || pad->GetCharJustDown('w') ||
		                 pad->GetUpJustDown() || pad->GetDPadUpJustDown() || pad->GetMouseWheelUpJustDown();
		const bool bDown = pad->GetCharJustDown('S') || pad->GetCharJustDown('s') ||
		                   pad->GetDownJustDown() || pad->GetDPadDownJustDown() || pad->GetMouseWheelDownJustDown();
		const bool bConfirm = pad->GetEnterJustDown() || pad->GetCrossJustDown();
		const bool bCancel = pad->GetBackspaceJustDown() || pad->GetCharJustDown('F') || pad->GetCharJustDown('f') ||
		                     pad->GetRightMouseJustDown() || pad->GetTriangleJustDown();

		if (s_step == STEP_CATEGORY) {
			if (bUp && s_numCats > 1) {
				s_catCursor = (s_catCursor - 1 + s_numCats) % s_numCats;
				DMAudio.PlayFrontEndSound(SOUND_FRONTEND_HIGHLIGHT_OPTION, 0);
			} else if (bDown && s_numCats > 1) {
				s_catCursor = (s_catCursor + 1) % s_numCats;
				DMAudio.PlayFrontEndSound(SOUND_FRONTEND_HIGHLIGHT_OPTION, 0);
			} else if (bConfirm && s_catCursor >= 0 && s_catCursor < s_numCats) {
				const ShowroomCategory &cat = s_cats[s_catCursor];
				int32 initIdx = 0;
				for (int32 i = 0; i < cat.numCars; i++) {
					if (ResolveCarModel(s_cats[s_catCursor].cars[i]) == s_displayModel) {
						initIdx = i;
						break;
					}
				}
				s_carCursor = initIdx;
				s_step = STEP_MODEL;
				const int32 mid = ResolveCarModel(s_cats[s_catCursor].cars[s_carCursor]);
				if (mid >= 0)
					PreviewCar(mid);
				DMAudio.PlayFrontEndSound(SOUND_FRONTEND_ENTER_OR_ADJUST, 0);
			} else if (bCancel) {
				DMAudio.PlayFrontEndSound(SOUND_FRONTEND_BACK, 0);
				CloseShowroomMenu(true);
			}
		} else if (s_step == STEP_MODEL) {
			ShowroomCategory &cat = s_cats[s_catCursor];
			if ((bUp || bDown) && cat.numCars > 1) {
				s_carCursor = bUp
					? (s_carCursor - 1 + cat.numCars) % cat.numCars
					: (s_carCursor + 1) % cat.numCars;
				const int32 mid = ResolveCarModel(cat.cars[s_carCursor]);
				if (mid >= 0)
					PreviewCar(mid);
				DMAudio.PlayFrontEndSound(SOUND_FRONTEND_HIGHLIGHT_OPTION, 0);
			} else if (bConfirm && s_carCursor >= 0 && s_carCursor < cat.numCars) {
				const int32 mid = ResolveCarModel(cat.cars[s_carCursor]);
				if (!DisplayReady(mid)) {
					RejectPreview(mid);
				} else {
					int32 colIdx = -1;
					const int32 owned = COwnedCars::Find(mid);
					if (owned >= 0) {
						const Owned::Car *oc = COwnedCars::Get(owned);
						if (oc && (oc->flags & Owned::CAR_COLOURED) && IsColourAllowed(oc->colour))
							colIdx = FindPaletteIndex(oc->colour);
					}
					if (colIdx < 0)
						colIdx = FindPaletteIndex(s_displayColour);
					if (colIdx < 0 || !IsPaletteIndexAllowed(colIdx)) {
						for (int32 i = 0; i < s_numPalette; i++) {
							if (IsPaletteIndexAllowed(i)) {
								colIdx = i;
								break;
							}
						}
					}
					s_colCursor = Max(0, colIdx);
					PreviewCar(mid, s_palette[s_colCursor].id);
					s_step = STEP_COLOR;
					DMAudio.PlayFrontEndSound(SOUND_FRONTEND_ENTER_OR_ADJUST, 0);
				}
			} else if (bCancel) {
				s_step = STEP_CATEGORY;
				DMAudio.PlayFrontEndSound(SOUND_FRONTEND_BACK, 0);
			}
		} else if (s_step == STEP_COLOR) {
			ShowroomCar &activeCar = s_cats[s_catCursor].cars[s_carCursor];
			const int32 activeMid = ResolveCarModel(activeCar);
			const bool ready = DisplayReady(activeMid);
			const bool bPaintable = ready && HasEditablePaint(activeMid);
			if (bPaintable && (bUp || bDown) && s_numPalette > 1) {
				const int32 dir = bUp ? -1 : 1;
				for (int32 step = 1; step <= s_numPalette; step++) {
					const int32 next = (s_colCursor + dir * step + s_numPalette) % s_numPalette;
					if (IsPaletteIndexAllowed(next)) {
						s_colCursor = next;
						break;
					}
				}
				if (activeMid >= 0)
					PreviewCar(activeMid, s_palette[s_colCursor].id);
				DMAudio.PlayFrontEndSound(SOUND_FRONTEND_HIGHLIGHT_OPTION, 0);
			} else if (bConfirm) {
				if (!ready) {
					RejectPreview(activeMid);
					return;
				}
				if (!IsPaletteIndexAllowed(s_colCursor)) {
					DMAudio.PlayFrontEndSound(SOUND_FRONTEND_FAIL, 0);
					return;
				}
				const int32 fixedCol = FixedFactoryColour(activeMid);
				const int32 col = fixedCol >= 0 ? fixedCol : (bPaintable ? s_palette[s_colCursor].id : -1);
				const int32 owned = COwnedCars::Find(activeMid);
				if (owned >= 0) {
					if (!bPaintable) {
						DMAudio.PlayFrontEndSound(SOUND_FRONTEND_FAIL, 0);
						return;
					}
					// Already owned: free repaint!
					COwnedCars::SetColour(owned, col);
					s_displayModel = activeMid;
					s_displayColour = col;
					s_showcaseMsgKey = "carshop.repainted";
					s_bMenuActive = false;
					s_bShowcaseHold = true;
					s_showcaseEndMs = CTimer::GetTimeInMilliseconds() + 900;
					DMAudio.PlayFrontEndSound(SOUND_FRONTEND_ENTER_OR_ADJUST, 0);
				} else {
					const int32 price = GetCarPrice(activeCar, activeMid);
					if (COwnedCars::GetCount() >= Owned::MAX_CARS) {
						ShowNotice(NOTICE_GARAGE_FULL);
						DMAudio.PlayFrontEndSound(SOUND_FRONTEND_FAIL, 0);
					} else if (CWorld::Players[CWorld::PlayerInFocus].m_nMoney < price) {
						ShowNotice(NOTICE_NO_MONEY);
						DMAudio.PlayFrontEndSound(SOUND_FRONTEND_FAIL, 0);
					} else if (COwnedCars::Add(activeMid, col) >= 0) {
						CWorld::Players[CWorld::PlayerInFocus].m_nMoney -= price;
						s_displayModel = activeMid;
						if (col >= 0)
							s_displayColour = col;
						s_showcaseMsgKey = "carshop.bought";
						s_bMenuActive = false;
						s_bShowcaseHold = true;
						s_showcaseEndMs = CTimer::GetTimeInMilliseconds() + 900;
						DMAudio.PlayFrontEndSound(SOUND_FRONTEND_ENTER_OR_ADJUST, 0);
					} else {
						DMAudio.PlayFrontEndSound(SOUND_FRONTEND_FAIL, 0);
					}
				}
			} else if (bCancel) {
				s_step = STEP_MODEL;
				DMAudio.PlayFrontEndSound(SOUND_FRONTEND_BACK, 0);
			}
		}
		return;
	}

	if (!bFrontendBusy && !cutscene && !CTheScripts::IsPlayerOnAMission()) {
		CInteractPoints::DrawMarker(kShowroomSelector, SHOWROOM_MARKER_ID, s_markerPos);
		if (pPed && !pPed->bInVehicle && !pPed->DyingOrDead() && pPed->GetPedState() != PED_ARRESTED &&
		    !CWorld::Players[CWorld::PlayerInFocus].IsPlayerInRemoteMode()) {
			const bool bReady = CUiFocus::MayOpen(UIFOCUS_CARSHOP) &&
				TheCamera.WhoIsInControlOfTheCamera == CAMCONTROL_GAME && TheCamera.m_bLookingAtPlayer;
			if (CInteractPoints::WalkedInto(kShowroomSelector, s_markerPos, pPed->GetPosition(), bReady, s_bWaitStepOut)) {
				EnsureDisplayModelSelected();
				int32 foundCat = 0, foundCar = 0;
				if (FindCarInCatalog(s_displayModel, foundCat, foundCar)) {
					s_catCursor = foundCat;
					s_carCursor = foundCar;
				}
				s_step = STEP_CATEGORY;
				s_bMenuActive = true;
				s_bShowcaseHold = false;
				s_notice = NOTICE_NONE;
				pPed->SetMoveSpeed(0.0f, 0.0f, 0.0f);
				pPed->SetTurnSpeed(0.0f, 0.0f, 0.0f);
				CUiFocus::Take(UIFOCUS_CARSHOP);
				EnterPlayerSafeMode(pPed);
				CHud::SetHelpMessage(nil, true);
				ActivateShowroomCamera();
				DMAudio.PlayFrontEndSound(SOUND_FRONTEND_MENU_STARTING, 0);
			}
		}
	}
}

static bool
EnsureSignTexture(void)
{
	if (s_signSprite.m_pTexture != nil)
		return true;
	if (s_bSignLoadTried)
		return false;
	s_bSignLoadTried = true;

	// This optional sign needs one texture, not a shared streaming slot.
	RwStream *stream = RwStreamOpen(rwSTREAMFILENAME, rwSTREAMREAD, "MODELS/CARSHOP.TXD");
	if (stream == nil) {
		debug("CarShowroom: models/carshop.txd not found, signboard disabled\n");
		return false;
	}
	RwTexDictionary *dict = nil;
	if (RwStreamFindChunk(stream, rwID_TEXDICTIONARY, nil, nil))
		dict = RwTexDictionaryGtaStreamRead(stream);
	RwStreamClose(stream, nil);
	if (dict == nil) {
		debug("CarShowroom: models/carshop.txd could not be read\n");
		return false;
	}

	RwTexture *texture = RwTexDictionaryFindNamedTexture(dict, "ocean_motors");
	if (texture != nil)
		s_signSprite.m_pTexture = RwTextureAddRef(texture); // Released by ShutdownRender.
	RwTexDictionaryDestroy(dict);
	if (s_signSprite.m_pTexture == nil) {
		debug("CarShowroom: texture 'ocean_motors' missing in models/carshop.txd\n");
		return false;
	}
	return true;
}

static void
ShadeSignFace(const CVector &normal, float baseR, float baseG, float baseB, uint8 &outR, uint8 &outG, uint8 &outB)
{
	const CVector &sun = CTimeCycle::GetSunDirection();
	const float ndl = Max(0.0f, normal.x * sun.x + normal.y * sun.y + normal.z * sun.z);
	// Non-illuminated painted enamel: follow world ambient + soft directional daylight.
	const float lr = Clamp(CTimeCycle::GetAmbientRed() + ndl * CTimeCycle::GetDirectionalRed() * 0.75f, 0.14f, 1.05f);
	const float lg = Clamp(CTimeCycle::GetAmbientGreen() + ndl * CTimeCycle::GetDirectionalGreen() * 0.75f, 0.14f, 1.05f);
	const float lb = Clamp(CTimeCycle::GetAmbientBlue() + ndl * CTimeCycle::GetDirectionalBlue() * 0.75f, 0.14f, 1.05f);
	outR = (uint8)Clamp((int32)(baseR * lr + 0.5f), 0, 255);
	outG = (uint8)Clamp((int32)(baseG * lg + 0.5f), 0, 255);
	outB = (uint8)Clamp((int32)(baseB * lb + 0.5f), 0, 255);
}

void
CCarShowroom::ShutdownRender(void)
{
	s_signSprite.Delete();
	s_bSignLoadTried = false;
}

void
CCarShowroom::RenderSign(void)
{
	if (!MapMode::HasFeature(MAPFEAT_VC_SHOPS) || CGame::currArea != AREA_MAIN_MAP)
		return;
	if (s_signSize.x <= 0.0f || s_signSize.y <= 0.0f || s_signSize.z <= 0.0f)
		return;
	const float distSqr = (TheCamera.GetPosition() - s_signPos).MagnitudeSqr();
	if (distSqr > sq(180.0f))
		return;
	if (!EnsureSignTexture())
		return;

	// Exterior wall face lies at s_signPos.x; offset back face slightly (+8 mm) to avoid Z-fighting.
	const float x0 = s_signPos.x + 0.008f;
	const float x1 = x0 + s_signSize.z;
	const float halfW = s_signSize.x * 0.5f;
	const float halfH = s_signSize.y * 0.5f;
	const float y0 = s_signPos.y - halfW; // south (left when looking -X into the bay)
	const float y1 = s_signPos.y + halfW; // north (right when looking -X into the bay)
	const float z0 = s_signPos.z - halfH;
	const float z1 = s_signPos.z + halfH;

	// Save and configure opaque 3D world render state.
	void *oldZTest = nil, *oldZWrite = nil, *oldAlpha = nil, *oldCull = nil;
	void *oldAddr = nil, *oldFilter = nil, *oldFog = nil, *oldRaster = nil;
	RwRenderStateGet(rwRENDERSTATEZTESTENABLE, &oldZTest);
	RwRenderStateGet(rwRENDERSTATEZWRITEENABLE, &oldZWrite);
	RwRenderStateGet(rwRENDERSTATEVERTEXALPHAENABLE, &oldAlpha);
	RwRenderStateGet(rwRENDERSTATECULLMODE, &oldCull);
	RwRenderStateGet(rwRENDERSTATETEXTUREADDRESS, &oldAddr);
	RwRenderStateGet(rwRENDERSTATETEXTUREFILTER, &oldFilter);
	RwRenderStateGet(rwRENDERSTATEFOGENABLE, &oldFog);
	RwRenderStateGet(rwRENDERSTATETEXTURERASTER, &oldRaster);

	RwRenderStateSet(rwRENDERSTATEZTESTENABLE, (void *)TRUE);
	RwRenderStateSet(rwRENDERSTATEZWRITEENABLE, (void *)TRUE);
	RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, (void *)FALSE);
	RwRenderStateSet(rwRENDERSTATECULLMODE, (void *)rwCULLMODECULLNONE);
	RwRenderStateSet(rwRENDERSTATETEXTUREADDRESS, (void *)rwTEXTUREADDRESSCLAMP);
	RwRenderStateSet(rwRENDERSTATETEXTUREFILTER, (void *)rwFILTERLINEARMIPLINEAR);
	RwRenderStateSet(rwRENDERSTATEFOGENABLE, (void *)TRUE);

	static const RwImVertexIndex kQuadIdx[6] = { 0, 1, 2, 2, 1, 3 };

	// 1. Front enameled face (+X), UV left-to-right from south (-Y) to north (+Y).
	uint8 fr, fg, fb;
	ShadeSignFace(CVector(1.0f, 0.0f, 0.0f), 255.0f, 255.0f, 255.0f, fr, fg, fb);
	RwIm3DVertex front[4];
	RwIm3DVertexSetPos(&front[0], x1, y0, z1);
	RwIm3DVertexSetU(&front[0], 0.0f); RwIm3DVertexSetV(&front[0], 0.0f);
	RwIm3DVertexSetRGBA(&front[0], fr, fg, fb, 255);
	RwIm3DVertexSetPos(&front[1], x1, y1, z1);
	RwIm3DVertexSetU(&front[1], 1.0f); RwIm3DVertexSetV(&front[1], 0.0f);
	RwIm3DVertexSetRGBA(&front[1], fr, fg, fb, 255);
	RwIm3DVertexSetPos(&front[2], x1, y0, z0);
	RwIm3DVertexSetU(&front[2], 0.0f); RwIm3DVertexSetV(&front[2], 1.0f);
	RwIm3DVertexSetRGBA(&front[2], fr, fg, fb, 255);
	RwIm3DVertexSetPos(&front[3], x1, y1, z0);
	RwIm3DVertexSetU(&front[3], 1.0f); RwIm3DVertexSetV(&front[3], 1.0f);
	RwIm3DVertexSetRGBA(&front[3], fr, fg, fb, 255);

	RwRenderStateSet(rwRENDERSTATETEXTURERASTER, RwTextureGetRaster(s_signSprite.m_pTexture));
	if (RwIm3DTransform(front, 4, nil, rwIM3D_VERTEXXYZ | rwIM3D_VERTEXRGBA | rwIM3D_VERTEXUV)) {
		RwIm3DRenderIndexedPrimitive(rwPRIMTYPETRILIST, (RwImVertexIndex *)kQuadIdx, 6);
		RwIm3DEnd();
	}

	// 2. Dark brushed metal/charcoal box sides (top, bottom, south, north).
	RwRenderStateSet(rwRENDERSTATETEXTURERASTER, nil);
	RwIm3DVertex sides[16];
	RwImVertexIndex sideIdx[24];
	auto EmitSide = [&](int32 q, const CVector &n, const CVector &a, const CVector &b, const CVector &c, const CVector &d) {
		uint8 sr, sg, sb;
		ShadeSignFace(n, 64.0f, 70.0f, 78.0f, sr, sg, sb);
		const int32 v = q * 4;
		RwIm3DVertexSetPos(&sides[v + 0], a.x, a.y, a.z); RwIm3DVertexSetRGBA(&sides[v + 0], sr, sg, sb, 255);
		RwIm3DVertexSetPos(&sides[v + 1], b.x, b.y, b.z); RwIm3DVertexSetRGBA(&sides[v + 1], sr, sg, sb, 255);
		RwIm3DVertexSetPos(&sides[v + 2], c.x, c.y, c.z); RwIm3DVertexSetRGBA(&sides[v + 2], sr, sg, sb, 255);
		RwIm3DVertexSetPos(&sides[v + 3], d.x, d.y, d.z); RwIm3DVertexSetRGBA(&sides[v + 3], sr, sg, sb, 255);
		const int32 ix = q * 6;
		sideIdx[ix + 0] = (RwImVertexIndex)(v + 0);
		sideIdx[ix + 1] = (RwImVertexIndex)(v + 1);
		sideIdx[ix + 2] = (RwImVertexIndex)(v + 2);
		sideIdx[ix + 3] = (RwImVertexIndex)(v + 2);
		sideIdx[ix + 4] = (RwImVertexIndex)(v + 1);
		sideIdx[ix + 5] = (RwImVertexIndex)(v + 3);
	};
	// Top (+Z), Bottom (-Z), South (-Y), North (+Y)
	EmitSide(0, CVector(0.0f, 0.0f, 1.0f),  CVector(x0, y0, z1), CVector(x0, y1, z1), CVector(x1, y0, z1), CVector(x1, y1, z1));
	EmitSide(1, CVector(0.0f, 0.0f, -1.0f), CVector(x1, y0, z0), CVector(x1, y1, z0), CVector(x0, y0, z0), CVector(x0, y1, z0));
	EmitSide(2, CVector(0.0f, -1.0f, 0.0f), CVector(x0, y0, z1), CVector(x1, y0, z1), CVector(x0, y0, z0), CVector(x1, y0, z0));
	EmitSide(3, CVector(0.0f, 1.0f, 0.0f),  CVector(x1, y1, z1), CVector(x0, y1, z1), CVector(x1, y1, z0), CVector(x0, y1, z0));

	if (RwIm3DTransform(sides, 16, nil, rwIM3D_VERTEXXYZ | rwIM3D_VERTEXRGBA)) {
		RwIm3DRenderIndexedPrimitive(rwPRIMTYPETRILIST, sideIdx, 24);
		RwIm3DEnd();
	}

	RwRenderStateSet(rwRENDERSTATEZTESTENABLE, oldZTest);
	RwRenderStateSet(rwRENDERSTATEZWRITEENABLE, oldZWrite);
	RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, oldAlpha);
	RwRenderStateSet(rwRENDERSTATECULLMODE, oldCull);
	RwRenderStateSet(rwRENDERSTATETEXTUREADDRESS, oldAddr);
	RwRenderStateSet(rwRENDERSTATETEXTUREFILTER, oldFilter);
	RwRenderStateSet(rwRENDERSTATEFOGENABLE, oldFog);
	RwRenderStateSet(rwRENDERSTATETEXTURERASTER, oldRaster);
}

void
CCarShowroom::DrawMenu(void)
{
	if (!IsMenuActive() || !OwnsShowroomCamera() || s_numCats <= 0 ||
	    FrontEndMenuManager.m_bMenuActive || FrontEndMenuManager.m_bActivateSaveMenu ||
	    CTimer::GetIsPaused() || CReplay::IsPlayingBack())
		return;

	if (s_bShowcaseHold) {
		const CFontDetails saved = CFont::Details;
		ShowroomCar &car = s_cats[s_catCursor].cars[s_carCursor];
		const wchar *name = GetCarDisplayName(car, ResolveCarModel(car));
		CFont::SetBackgroundOff();
		CFont::SetJustifyOff();
		CFont::SetCentreOff();
		CFont::SetRightJustifyOn();
		CFont::SetRightJustifyWrap(SCREEN_SCALE_X(32.0f));
		CFont::SetPropOn();
		CFont::SetFontStyle(FONT_STANDARD);
		CFont::SetScale(SCREEN_SCALE_X(0.68f), SCREEN_SCALE_Y(1.25f));
		CFont::SetAlphaFade(255.0f);
		CFont::SetDropShadowPosition(2);
		CFont::SetDropColor(CRGBA(0, 0, 0, 255));
		CFont::SetColor(CRGBA(255, 150, 225, 255));
		CFont::PrintString(SCREEN_WIDTH - SCREEN_SCALE_X(34.0f), SCREEN_HEIGHT - SCREEN_SCALE_Y(92.0f), (wchar *)name);
		if (s_showcaseMsgKey) {
			CFont::SetScale(SCREEN_SCALE_X(0.50f), SCREEN_SCALE_Y(0.96f));
			CFont::SetColor(CRGBA(97, 194, 247, 255));
			CFont::PrintString(SCREEN_WIDTH - SCREEN_SCALE_X(34.0f), SCREEN_HEIGHT - SCREEN_SCALE_Y(60.0f), CForkText::Get(s_showcaseMsgKey));
		}
		CFont::Details = saved;
		return;
	}

	const CFontDetails saved = CFont::Details;
	const bool bZh = CText::IsUiChinese();

	RwRenderStateSet(rwRENDERSTATETEXTURERASTER, nil);
	RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, (void *)TRUE);
	RwRenderStateSet(rwRENDERSTATESRCBLEND, (void *)rwBLENDSRCALPHA);
	RwRenderStateSet(rwRENDERSTATEDESTBLEND, (void *)rwBLENDINVSRCALPHA);

	// 1. Top-left HelpBox
	CSprite2d::DrawRect(CRect(
		SCREEN_SCALE_X(26.0f), SCREEN_SCALE_Y(24.0f),
		SCREEN_SCALE_X(520.0f), SCREEN_SCALE_Y(52.0f)),
		CRGBA(0, 0, 0, 205));

	CFont::SetBackgroundOff();
	CFont::SetBackGroundOnlyTextOff();
	CFont::SetPropOn();
	CFont::SetCentreOff();
	CFont::SetJustifyOff();
	CFont::SetRightJustifyOff();
	CFont::SetWrapx(SCREEN_SCALE_X(620.0f));
	CFont::SetFontStyle(FONT_STANDARD);
	CFont::SetScale(SCREEN_SCALE_X(0.46f), SCREEN_SCALE_Y(0.90f));
	CFont::SetDropShadowPosition(1);
	CFont::SetDropColor(CRGBA(0, 0, 0, 255));

	const wchar *helpText =
		s_step == STEP_CATEGORY ? CForkText::Get("carshop.help.cat") :
		s_step == STEP_MODEL ? CForkText::Get("carshop.help.model") :
		CForkText::Get("carshop.help.color");
	CRGBA helpCol(205, 205, 205, 255);
	if (s_notice != NOTICE_NONE && (int32)(CTimer::GetTimeInMilliseconds() - s_noticeEndMs) < 0) {
		if (s_notice == NOTICE_NO_MONEY)
			helpText = CForkText::Get("carshop.err.nomoney");
		else if (s_notice == NOTICE_GARAGE_FULL)
			helpText = CForkText::Get("carshop.err.full");
		else if (s_notice == NOTICE_MISSING_MODEL)
			helpText = CForkText::Get("carshop.err.missing");
		else if (s_notice == NOTICE_LOADING)
			helpText = CForkText::Get("carshop.loading");
		else if (s_notice == NOTICE_NOT_READY)
			helpText = CForkText::Get("carshop.err.notready");
		helpCol = CRGBA(255, 190, 90, 255);
	}
	CFont::SetColor(helpCol);
	CFont::PrintString(SCREEN_SCALE_X(34.0f), SCREEN_SCALE_Y(29.0f), (wchar *)helpText);

	// Build visible slice (max 8 rows, matching hangar selector).
	const int32 maxVisRows = 8;
	int32 totalRows = 0;
	int32 cursor = 0;
	const int32 activeColMid = (s_step == STEP_COLOR) ? ResolveCarModel(s_cats[s_catCursor].cars[s_carCursor]) : -1;
	const bool bStepColorFixed = activeColMid >= 0 &&
		CStreaming::HasModelLoaded(activeColMid) &&
		!HasEditablePaint(activeColMid);
	if (s_step == STEP_CATEGORY) {
		totalRows = s_numCats;
		cursor = s_catCursor;
	} else if (s_step == STEP_MODEL) {
		totalRows = s_cats[s_catCursor].numCars;
		cursor = s_carCursor;
	} else if (bStepColorFixed) {
		totalRows = 1;
		cursor = 0;
	} else {
		totalRows = s_numPalette;
		cursor = s_colCursor;
	}
	const int32 visRows = Min(totalRows, maxVisRows);
	int32 firstRow = 0;
	if (totalRows > maxVisRows)
		firstRow = Clamp(cursor - maxVisRows / 2, 0, totalRows - maxVisRows);

	const float panelLeft   = 30.0f;
	const float panelRight  = 342.0f;
	const float panelTop    = 112.0f;
	const float rowStartY   = 152.0f;
	const float rowStepY    = 28.0f;
	const float panelBottom = rowStartY + visRows * rowStepY + 18.0f;
	const float sh = 5.0f;

	// 2. VC tropical blue trapezoid backdrop + drop shadow
	DrawTrapezoid(panelLeft + sh, panelTop + sh, panelRight + sh, panelBottom + sh, CRGBA(0, 0, 0, 155));
	DrawTrapezoid(panelLeft, panelTop, panelRight, panelBottom, CRGBA(49, 101, 148, 185));

	// Highlight bar
	const int32 relSel = cursor - firstRow;
	if (relSel >= 0 && relSel < visRows) {
		const float hy0 = rowStartY + relSel * rowStepY - 2.0f;
		const float hy1 = hy0 + 24.0f;
		CSprite2d::Draw2DPolygon(
			SCREEN_SCALE_X(panelLeft + 8.0f),   SCREEN_SCALE_Y(hy0),
			SCREEN_SCALE_X(panelRight - 8.0f),  SCREEN_SCALE_Y(hy0 - 2.0f),
			SCREEN_SCALE_X(panelLeft + 6.0f),   SCREEN_SCALE_Y(hy1),
			SCREEN_SCALE_X(panelRight - 10.0f), SCREEN_SCALE_Y(hy1 + 2.0f),
			CRGBA(25, 130, 70, 230));
	}

	// 3. Header title
	const wchar *title =
		s_step == STEP_CATEGORY ? CForkText::Get("carshop.title") :
		s_step == STEP_MODEL ? CForkText::Get(s_cats[s_catCursor].nameKey) :
		CForkText::Get("carshop.title.color");
	CFont::SetFontStyle(bZh ? FONT_STANDARD : FONT_HEADING);
	CFont::SetScale(SCREEN_SCALE_X(bZh ? 0.72f : 0.76f), SCREEN_SCALE_Y(1.26f));
	CFont::SetDropShadowPosition(2);
	CFont::SetDropColor(CRGBA(20, 20, 20, 255));
	CFont::SetColor(CRGBA(255, 150, 225, 255));
	CFont::PrintString(SCREEN_SCALE_X(panelLeft + 14.0f), SCREEN_SCALE_Y(panelTop + 8.0f), (wchar *)title);

	if (totalRows > maxVisRows) {
		char pageAscii[20];
		wchar pageUni[20];
		sprintf(pageAscii, "%d/%d", cursor + 1, totalRows);
		AsciiToUnicode(pageAscii, pageUni);
		CFont::SetRightJustifyOn();
		CFont::SetRightJustifyWrap(SCREEN_SCALE_X(panelLeft + 10.0f));
		CFont::SetFontStyle(FONT_STANDARD);
		CFont::SetScale(SCREEN_SCALE_X(0.46f), SCREEN_SCALE_Y(0.90f));
		CFont::SetColor(CRGBA(180, 225, 255, 230));
		CFont::PrintString(SCREEN_SCALE_X(panelRight - 14.0f), SCREEN_SCALE_Y(panelTop + 14.0f), pageUni);
		CFont::SetRightJustifyOff();
	}

	// 4. Rows
	const int32 playerMoney = CWorld::Players[CWorld::PlayerInFocus].m_nMoney;
	for (int32 v = 0; v < visRows; v++) {
		const int32 idx = firstRow + v;
		const bool bSel = (idx == cursor);
		const float ry = rowStartY + v * rowStepY;

		CFont::SetRightJustifyOff();
		CFont::SetWrapx(SCREEN_SCALE_X(panelRight - 10.0f));
		CFont::SetFontStyle(FONT_STANDARD);
		CFont::SetScale(SCREEN_SCALE_X(0.54f), SCREEN_SCALE_Y(1.02f));
		CFont::SetDropShadowPosition(2);
		CFont::SetDropColor(CRGBA(0, 0, 0, 255));

		if (s_step == STEP_CATEGORY) {
			const ShowroomCategory &cat = s_cats[idx];
			CFont::SetColor(bSel ? CRGBA(255, 235, 250, 255) : CRGBA(255, 150, 225, 235));
			CFont::PrintString(SCREEN_SCALE_X(panelLeft + 16.0f), SCREEN_SCALE_Y(ry), CForkText::Get(cat.nameKey));

			char cntAscii[16];
			wchar cntUni[16];
			sprintf(cntAscii, "%d", cat.numCars);
			AsciiToUnicode(cntAscii, cntUni);
			CFont::SetRightJustifyOn();
			CFont::SetRightJustifyWrap(SCREEN_SCALE_X(panelLeft + 10.0f));
			CFont::SetScale(SCREEN_SCALE_X(0.46f), SCREEN_SCALE_Y(0.92f));
			CFont::SetColor(bSel ? CRGBA(255, 235, 250, 245) : CRGBA(180, 225, 255, 230));
			CFont::PrintString(SCREEN_SCALE_X(panelRight - 14.0f), SCREEN_SCALE_Y(ry + 2.0f), cntUni);
		} else if (s_step == STEP_MODEL) {
			ShowroomCar &car = s_cats[s_catCursor].cars[idx];
			const int32 mid = ResolveCarModel(car);
			const bool bOwned = mid >= 0 && COwnedCars::Find(mid) >= 0;
			const int32 price = GetCarPrice(car, mid);
			const bool bAfford = playerMoney >= price;

			CFont::SetColor(mid < 0 ? CRGBA(135, 135, 135, 205) :
			                bSel ? CRGBA(255, 235, 250, 255) : CRGBA(255, 150, 225, 235));
			CFont::PrintString(SCREEN_SCALE_X(panelLeft + 16.0f), SCREEN_SCALE_Y(ry), (wchar *)GetCarDisplayName(car, mid));

			const wchar *badge = nil;
			wchar priceUni[24];
			CRGBA rightCol;
			if (mid < 0) {
				badge = CForkText::Get("carshop.badge.missing");
				rightCol = CRGBA(155, 155, 155, 215);
			} else if (bOwned) {
				badge = CForkText::Get("carshop.badge.owned");
				rightCol = CRGBA(97, 194, 247, 255);
			} else {
				char priceAscii[24];
				sprintf(priceAscii, "$%d", price);
				AsciiToUnicode(priceAscii, priceUni);
				badge = priceUni;
				rightCol = bAfford
					? (bSel ? CRGBA(255, 245, 210, 255) : CRGBA(195, 245, 195, 235))
					: CRGBA(255, 120, 110, 235);
			}
			CFont::SetRightJustifyOn();
			CFont::SetRightJustifyWrap(SCREEN_SCALE_X(panelLeft + 10.0f));
			CFont::SetScale(SCREEN_SCALE_X(0.46f), SCREEN_SCALE_Y(0.92f));
			CFont::SetColor(rightCol);
			CFont::PrintString(SCREEN_SCALE_X(panelRight - 14.0f), SCREEN_SCALE_Y(ry + 2.0f), (wchar *)badge);
		} else if (bStepColorFixed) {
			ShowroomCar &car = s_cats[s_catCursor].cars[s_carCursor];
			const int32 mid = ResolveCarModel(car);
			const bool bOwned = mid >= 0 && COwnedCars::Find(mid) >= 0;
			CFont::SetColor(CRGBA(255, 235, 250, 255));
			CFont::PrintString(SCREEN_SCALE_X(panelLeft + 16.0f), SCREEN_SCALE_Y(ry), CForkText::Get("carshop.col.stock"));
			const wchar *rightTxt = nil;
			wchar priceUni[24];
			CRGBA rightCol(97, 194, 247, 255);
			if (bOwned) {
				rightTxt = CForkText::Get("carshop.badge.owned");
			} else {
				char priceAscii[24];
				sprintf(priceAscii, "$%d", GetCarPrice(car, mid));
				AsciiToUnicode(priceAscii, priceUni);
				rightTxt = priceUni;
				rightCol = playerMoney >= GetCarPrice(car, mid)
					? CRGBA(255, 245, 210, 255) : CRGBA(255, 120, 110, 235);
			}
			CFont::SetRightJustifyOn();
			CFont::SetRightJustifyWrap(SCREEN_SCALE_X(panelLeft + 10.0f));
			CFont::SetScale(SCREEN_SCALE_X(0.46f), SCREEN_SCALE_Y(0.92f));
			CFont::SetColor(rightCol);
			CFont::PrintString(SCREEN_SCALE_X(panelRight - 14.0f), SCREEN_SCALE_Y(ry + 2.0f), (wchar *)rightTxt);
		} else {
			const ShowroomColor &sc = s_palette[idx];
			const bool bAllowed = IsColourAllowed(sc.id);
			const RwRGBA &rgba = CVehicleModelInfo::ms_vehicleColourTable[sc.id];

			// Small swatch box on the left
			const float sx = panelLeft + 16.0f;
			const float sy = ry + 4.0f;
			CSprite2d::DrawRect(CRect(
				SCREEN_SCALE_X(sx - 1.0f), SCREEN_SCALE_Y(sy - 1.0f),
				SCREEN_SCALE_X(sx + 17.0f), SCREEN_SCALE_Y(sy + 15.0f)),
				CRGBA(0, 0, 0, 220));
			CSprite2d::DrawRect(CRect(
				SCREEN_SCALE_X(sx), SCREEN_SCALE_Y(sy),
				SCREEN_SCALE_X(sx + 16.0f), SCREEN_SCALE_Y(sy + 14.0f)),
				CRGBA(rgba.red, rgba.green, rgba.blue, 255));

			CFont::SetColor(!bAllowed ? CRGBA(135, 135, 135, 180) :
			                bSel ? CRGBA(255, 235, 250, 255) : CRGBA(255, 150, 225, 235));
			CFont::PrintString(SCREEN_SCALE_X(panelLeft + 40.0f), SCREEN_SCALE_Y(ry), (wchar *)GetColourDisplayName(idx));

			ShowroomCar &car = s_cats[s_catCursor].cars[s_carCursor];
			const int32 mid = ResolveCarModel(car);
			const int32 owned = mid >= 0 ? COwnedCars::Find(mid) : -1;
			const bool bSavedCol = owned >= 0 && COwnedCars::Get(owned) &&
			                       (COwnedCars::Get(owned)->flags & Owned::CAR_COLOURED) &&
			                       COwnedCars::Get(owned)->colour == sc.id;
			const wchar *rightTxt = nil;
			wchar priceUni[24];
			CRGBA rightCol(180, 225, 255, 230);
			if (bSavedCol) {
				rightTxt = CForkText::Get("carshop.badge.current");
				rightCol = CRGBA(97, 194, 247, 255);
			} else if (bSel && owned >= 0) {
				rightTxt = CForkText::Get("carshop.action.repaint");
				rightCol = CRGBA(140, 255, 165, 255);
			} else if (bSel && owned < 0) {
				char priceAscii[24];
				sprintf(priceAscii, "$%d", GetCarPrice(car, mid));
				AsciiToUnicode(priceAscii, priceUni);
				rightTxt = priceUni;
				rightCol = playerMoney >= GetCarPrice(car, mid)
					? CRGBA(255, 245, 210, 255) : CRGBA(255, 120, 110, 235);
			}
			if (rightTxt) {
				CFont::SetRightJustifyOn();
				CFont::SetRightJustifyWrap(SCREEN_SCALE_X(panelLeft + 10.0f));
				CFont::SetScale(SCREEN_SCALE_X(0.46f), SCREEN_SCALE_Y(0.92f));
				CFont::SetColor(rightCol);
				CFont::PrintString(SCREEN_SCALE_X(panelRight - 14.0f), SCREEN_SCALE_Y(ry + 2.0f), (wchar *)rightTxt);
			}
		}
	}

	CFont::Details = saved;
}

#ifdef GTA_REPLAY
bool
CCarShowroom::CanStartReplay(void)
{
	return !DisplayInUse(ResolveDisplayVehicle());
}

void
CCarShowroom::SaveForReplay(void)
{
	s_replaySavedModel = s_displayModel;
	s_replaySavedColour = s_displayColour;
	if (IsMenuActive())
		CloseShowroomMenu();
	ClearShowroomBlip();
	DestroyDisplayVehicle();
}

void
CCarShowroom::RestoreAfterReplay(void)
{
	s_displayModel = s_replaySavedModel;
	s_displayColour = s_replaySavedColour;
	s_pDisplayVeh = nil;
	s_savedVehRef = -1;
	s_spawnedModel = -1;
}
#endif

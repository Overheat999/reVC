#include "common.h"
#ifdef AIR_VIGILANTE_MISSION
#include "AirVigilanteMgr.h"
#endif

#include "main.h"

#include "Camera.h"
#include "Coronas.h"
#include "Darkel.h"
#include "Entity.h"
#include "Explosion.h"
#include "Font.h"
#include "Game.h"
#include "Garages.h"
#include "General.h"
#include "ModelIndices.h"
#include "Object.h"
#include "Pad.h"
#include "Pickups.h"
#include "PlayerPed.h"
#include "Wanted.h"
#include "DMAudio.h"
#include "Fire.h"
#include "PointLights.h"
#include "Pools.h"
#include "Replay.h"
#include "SaveBuf.h"
#include "Script.h"
#include "Shadows.h"
#include "SpecialFX.h"
#include "Sprite.h"
#include "Timer.h"
#include "WaterLevel.h"
#include "World.h"
#include "Hud.h"
#include "Messages.h"
#include "Streaming.h"
#include "SaveBuf.h"
#ifdef AIRPORT_SAFEHOUSE
#include "CarGen.h"
#include "CutsceneMgr.h"
#include "Frontend.h"
#include "ModelInfo.h"
#include "Radar.h"
#include "RwHelper.h"
#include "Sprite2d.h"
#include "Stats.h"
#include "Text.h"
#include "TxdStore.h"
#include <cmath>
#endif

#ifdef COMPATIBLE_SAVES
#define PICKUPS_SAVE_SIZE 0x4440
#else
#define PICKUPS_SAVE_SIZE sizeof(aPickUps)
#endif

CPickup CPickups::aPickUps[NUMPICKUPS];
int16 CPickups::NumMessages;
int32 CPickups::aPickUpsCollected[NUMCOLLECTEDPICKUPS];
int16 CPickups::CollectedPickUpIndex;

int32 CPickups::PlayerOnWeaponPickup;
int32 CollectPickupBuffer;

// PHIL2 creates these model/position pairs only after the mission succeeds.
static const struct {
	int16 model;
	CVector pos;
} PhilOriginalStock[] = {
	{ MI_M60, CVector(-1105.9f, 335.3f, 11.1f) },
	{ MI_ROCKETLAUNCHER, CVector(-1105.9f, 330.3f, 11.1f) },
	{ MI_MINIGUN, CVector(-1105.9f, 325.3f, 11.1f) },
	{ MI_BOMB, CVector(-1105.9f, 320.3f, 11.1f) }
};

static int32
FindPhilOriginalStockIndex(const CPickup &pickup)
{
	for (int32 i = 0; i < ARRAY_SIZE(PhilOriginalStock); ++i) {
		const auto &item = PhilOriginalStock[i];
		if (pickup.m_eModelIndex == item.model && (pickup.m_vecPos - item.pos).MagnitudeSqr() < SQR(0.75f))
			return i;
	}
	return -1;
}

static const CVector PhilM249Spots[] = {
	// The stock PHIL2 gun row has a five-metre pitch, leaving a 2.5 m gap on either side.
	CVector(-1105.9f, 327.8f, 11.1f),
	CVector(-1105.9f, 332.8f, 11.1f),
	CVector(-1105.9f, 322.8f, 11.1f)
};

static bool
IsPhilM249ShopPickup(const CPickup &pickup)
{
	if (pickup.m_eType != PICKUP_IN_SHOP || pickup.m_eModelIndex != MI_M249)
		return false;
	for (const CVector &spot : PhilM249Spots) {
		if ((pickup.m_vecPos - spot).MagnitudeSqr() < SQR(0.5f))
			return true;
	}
	return false;
}

static bool
IsPhilShopPickup(const CPickup &pickup)
{
	return pickup.m_eType == PICKUP_IN_SHOP &&
		(IsPhilM249ShopPickup(pickup) || FindPhilOriginalStockIndex(pickup) >= 0);
}

// unused
bool CPickups::bPickUpcamActivated;
CVehicle *CPickups::pPlayerVehicle;

#ifdef AIRPORT_SAFEHOUSE
static const CVector AIRPORT_SAFEHOUSE_POS(-1776.0f, -890.0f, 15.0f);
static const CVector AIRPORT_HANGAR_JET_POS(-1792.0f, -935.0f, 16.0f);
static const float AIRPORT_HANGAR_JET_ANGLE = 270.0f; // Facing East (+X) out of ap_hangar1_01 north bay
static const CVector AIRPORT_HANGAR_MENU_POS(-1775.0f, -921.0f, 15.0f); // Pink mission circle outside north bay door
static const uint32 AIRPORT_HANGAR_MARKER_ID = 0x484E4752u; // 'HNGR'
static const uint32 AIRPORT_SAFEHOUSE_PRICE = 100000;

struct HangarAircraftEntry {
	int32 modelId;          // Vehicle ModelIndex (e.g. MI_FIGHTER, MI_F18, MI_HUNTER...)
	uint8 unlockBit;        // Persistent bit index [0..31] stored in the 'HNGR' save chunk
	bool  bDefaultUnlocked; // true = unlocked with hangar purchase; false = requires UnlockHangarAircraft()
	const char *roleTag;    // Compact right-column code/tag
};

// Manual aircraft table: add new aircraft here anytime; set bDefaultUnlocked = false for mission rewards.
static const HangarAircraftEntry s_aHangarAircraft[] = {
	{ MI_FIGHTER,  0, true,  "F-16C"      },
	{ MI_F18,      1, true,  "F/A-18C"    },
	{ MI_DODO,     2, true,  "CESSNA 152" },
	{ MI_SU27,     3, true,  "SU-27"      },
	{ MI_MIG29,    4, true,  "MIG-29"     },
	{ MI_SHAMAL,   5, true,  "CIVIL JET"  },
	{ MI_SU25,     6, true,  "SU-25"      },
	{ MI_F5F,      7, true,  "F-5F"       },
	{ MI_F15E,     8, true,  "F-15E"      },
	{ MI_HUNTER,   9, true,  "AH-64D"     },
	{ MI_SEASPAR, 10, true,  "ARMED HELI" },
	{ MI_SPARROW, 11, true,  "SCOUT HELI" },
	{ MI_MAVERICK,12, true,  "CIVIL HELI" },
	{ MI_POLMAV,  13, true,  "POLICE"     },
	{ MI_VCNMAV,  14, true,  "NEWS HELI"  },
	{ MI_UH60,    15, true,  "UH-60"      },
	{ MI_AH6,     16, true,  "AH-6"       },
};
static const int32 NUM_HANGAR_AIRCRAFT = (int32)(sizeof(s_aHangarAircraft) / sizeof(s_aHangarAircraft[0]));

static bool s_bWaitAirportSaveStepOut = false;
static bool s_bAirportEnsuredThisSession = false;
static bool s_bAirportRetryPending = false;
static uint32 s_airportRetryMs = 0;

static int32 s_hangarSelectedModel = MI_F18;
static uint32 s_hangarUnlockedMask = 0;
static bool s_bWaitHangarMenuStepOut = false;
static bool s_bHangarMenuActive = false;
static int32 s_hangarFailure = HANGAR_SPAWN_OK;	// last failed selection, shown in the menu's help box
static uint32 s_hangarFailureEndMs = 0;
static bool s_bHangarShowcaseHold = false;
static uint32 s_hangarShowcaseEndMs = 0;
static bool s_bWasFrontendBusyForHangar = false;
static float s_fHangarMarkerGroundZ = 0.0f;
static bool s_bHangarMarkerGroundZValid = false;
static int32 s_hangarMenuCursor = 0;

static CVector
GetHangarMarkerPos()
{
	CVector pos = AIRPORT_HANGAR_MENU_POS;
	if (!s_bHangarMarkerGroundZValid) {
		bool bFound = false;
		float gz = CWorld::FindGroundZFor3DCoord(pos.x, pos.y, pos.z + 3.0f, &bFound);
		if (bFound && gz > 1.0f && Abs(gz - pos.z) < 6.0f) {
			s_fHangarMarkerGroundZ = gz;
			s_bHangarMarkerGroundZValid = true;
		}
	}
	if (s_bHangarMarkerGroundZValid)
		pos.z = s_fHangarMarkerGroundZ;
	return pos;
}

static int32
FindHangarAircraftIndex(int32 modelId)
{
	for (int32 i = 0; i < NUM_HANGAR_AIRCRAFT; i++) {
		if (s_aHangarAircraft[i].modelId == modelId)
			return i;
	}
	return -1;
}

static bool
IsHangarEntryUnlocked(int32 idx)
{
	if (idx < 0 || idx >= NUM_HANGAR_AIRCRAFT)
		return false;
	const HangarAircraftEntry &e = s_aHangarAircraft[idx];
	if (e.bDefaultUnlocked)
		return true;
	return (e.unlockBit < 32) && ((s_hangarUnlockedMask & (1u << e.unlockBit)) != 0);
}

bool
CPickups::IsAirportHangarSlot(const CVector &pos, float angle, int32 modelId)
{
	return (pos - AIRPORT_HANGAR_JET_POS).MagnitudeSqr() < SQR(0.01f) &&
		Abs(angle - AIRPORT_HANGAR_JET_ANGLE) < 0.01f &&
		modelId >= 0 && modelId < MODELINFOSIZE && FindHangarAircraftIndex(modelId) >= 0;
}

static bool
IsHangarVehicleModelValid(int32 modelId)
{
	if (modelId < 0 || modelId >= MODELINFOSIZE)
		return false;
	CBaseModelInfo *pInfo = CModelInfo::GetModelInfo(modelId);
	return pInfo && pInfo->GetModelType() == MITYPE_VEHICLE &&
		((CVehicleModelInfo *)pInfo)->m_vehicleType == VEHICLE_TYPE_CAR;
}

static bool
HasHangarAircraftSource(int32 modelId)
{
	return IsHangarVehicleModelValid(modelId) && CStreaming::IsObjectInCdImage(modelId) &&
		CStreaming::HasTxdSource(CModelInfo::GetModelInfo(modelId)->GetTxdSlot());
}

static bool
IsHangarAircraftReady(int32 modelId)
{
	if (!HasHangarAircraftSource(modelId) || !CStreaming::HasModelLoaded(modelId))
		return false;
	CBaseModelInfo *info = CModelInfo::GetModelInfo(modelId);
	const int32 slot = info->GetTxdSlot();
	RwObject *obj = info->GetRwObject();
	if (!obj || RwObjectGetType(obj) != rpCLUMP || !CStreaming::HasTxdLoaded(slot) ||
	    !CTxdStore::GetSlot(slot)->texDict)
		return false;
	RpClump *clump = (RpClump *)obj;
	const CColModel *col = info->GetColModel();
	if (!RpClumpGetFrame(clump) || !GetFirstAtomic(clump) || !col || !col->spheres ||
	    col->numSpheres <= 0 || (col->lines && col->numLines < 4))
		return false;
	for (int32 i = 0; i < col->numSpheres; i++) {
		const CColSphere &s = col->spheres[i];
		if (!std::isfinite(s.center.MagnitudeSqr()) || !std::isfinite(s.radius) || s.radius <= 0.0f)
			return false;
	}
	const CBox &box = col->boundingBox;
	return std::isfinite(box.min.MagnitudeSqr()) && std::isfinite(box.max.MagnitudeSqr()) &&
		box.min.x < box.max.x && box.min.y < box.max.y && box.min.z < box.max.z &&
		std::isfinite(col->boundingSphere.center.MagnitudeSqr()) &&
		std::isfinite(col->boundingSphere.radius) && col->boundingSphere.radius > 0.0f;
}

bool
CPickups::CanPlaceAirportEntity(CEntity &entity)
{
	if (!entity.GetColModel() || !CPools::GetEntryInfoNodePool() || !CPools::GetPtrNodePool())
		return false;
	const CRect bounds = entity.GetBoundRect();
	int x0, x1, y0, y1;
	if (!CWorld::GetClampedSectorBounds(bounds.left, bounds.top, bounds.right, bounds.bottom, x0, x1, y0, y1))
		return false;
	// CPhysical::Add consumes one pair per sector, plus a pointer for the moving list.
	const int32 sectors = (x1 - x0 + 1) * (y1 - y0 + 1);
	return CPools::GetEntryInfoNodePool()->GetNoOfFreeSpaces() >= sectors &&
		CPools::GetPtrNodePool()->GetNoOfFreeSpaces() >= sectors + (entity.GetIsStatic() ? 0 : 1);
}

static int32
GetValidSelectedHangarModel()
{
	int32 idx = FindHangarAircraftIndex(s_hangarSelectedModel);
	if (idx >= 0 && IsHangarEntryUnlocked(idx) && IsHangarVehicleModelValid(s_hangarSelectedModel))
		return s_hangarSelectedModel;
	for (int32 i = 0; i < NUM_HANGAR_AIRCRAFT; i++) {
		if (IsHangarEntryUnlocked(i) && IsHangarVehicleModelValid(s_aHangarAircraft[i].modelId))
			return s_aHangarAircraft[i].modelId;
	}
	return MI_F18;
}

static int32
EnsureAirportHangarCarGen(bool owned, int32 modelId)
{
	return CTheCarGenerators::EnsureCarGenerator(
		AIRPORT_HANGAR_JET_POS.x,
		AIRPORT_HANGAR_JET_POS.y,
		AIRPORT_HANGAR_JET_POS.z,
		AIRPORT_HANGAR_JET_ANGLE,
		modelId,
		owned);
}

static void
RetryAirportSetup(const char *stage)
{
	if (!s_bAirportRetryPending)
		debug("[Hangar] Setup deferred: %s\n", stage);
	s_bAirportEnsuredThisSession = false;
	s_bAirportRetryPending = true;
	s_airportRetryMs = CTimer::GetTimeInMilliseconds() + 2000;
}

static bool
OwnsHangarCamera()
{
	return TheCamera.WhoIsInControlOfTheCamera == CAMCONTROL_HANGAR &&
		TheCamera.m_bLookingAtVector && TheCamera.m_iModeToGoTo == CCam::MODE_FIXED;
}

static void
ResetHangarUI()
{
	s_bHangarMenuActive = false;
	s_bHangarShowcaseHold = false;
	s_hangarShowcaseEndMs = 0;
	s_bWasFrontendBusyForHangar = false;
	s_hangarMenuCursor = 0;
	s_hangarFailure = HANGAR_SPAWN_OK;
	s_hangarFailureEndMs = 0;
	CPad::GetPad(0)->SetEnablePlayerControls(PLAYERCONTROL_HANGAR);
}

static void
ResetAirportRuntime()
{
	ResetHangarUI();
	s_bAirportEnsuredThisSession = false;
	s_bAirportRetryPending = false;
	s_airportRetryMs = 0;
	s_bWaitAirportSaveStepOut = false;
	s_bWaitHangarMenuStepOut = false;
	s_bHangarMarkerGroundZValid = false;
}

static void
CloseAirportHangarMenu()
{
	if (OwnsHangarCamera() && FindPlayerPed())
		TheCamera.RestoreWithJumpCut();
	ResetHangarUI();
}

static void
ActivateHangarShowcaseCamera()
{
	CVector lookAt(-1791.5f, -935.0f, 15.8f);
	CVector camPos(-1774.5f, -930.0f, 16.8f);
	if (!CWorld::GetIsLineOfSightClear(camPos, lookAt, true, false, false, false, false, false, false))
		camPos = CVector(-1773.5f, -934.8f, 16.5f);

	TheCamera.SetCamPositionForFixedMode(camPos, CVector(0.0f, 0.0f, 0.0f));
	TheCamera.TakeControlNoEntity(lookAt, JUMP_CUT, CAMCONTROL_HANGAR);
}

static bool
IsHangarUiChinese()
{
	wchar *s = TheText.Get("FIGHTER");
	if (s) {
		for (int32 i = 0; s[i] != 0; i++) {
			if (s[i] >= 0x4E00)
				return true;
		}
	}
	return false;
}

static const wchar *
GetHangarEntryDisplayName(int32 idx, wchar *fallbackBuf)
{
	const HangarAircraftEntry &e = s_aHangarAircraft[idx];
	CBaseModelInfo *pBase = CModelInfo::GetModelInfo(e.modelId);
	if (pBase && pBase->GetModelType() == MITYPE_VEHICLE) {
		CVehicleModelInfo *pVehInfo = (CVehicleModelInfo *)pBase;
		if (pVehInfo->m_gameName[0] != '\0') {
			wchar *gxtName = TheText.Get(pVehInfo->m_gameName);
			if (gxtName && gxtName[0] != '\0' && strstr(UnicodeToAscii(gxtName), "missing") == nil)
				return gxtName;
		}
	}
	AsciiToUnicode(e.roleTag ? e.roleTag : "AIRCRAFT", fallbackBuf);
	return fallbackBuf;
}

void
CPickups::UnlockHangarAircraft(int32 modelId)
{
	int32 idx = FindHangarAircraftIndex(modelId);
	if (idx >= 0 && s_aHangarAircraft[idx].unlockBit < 32)
		s_hangarUnlockedMask |= (1u << s_aHangarAircraft[idx].unlockBit);
}

void
CPickups::LockHangarAircraft(int32 modelId)
{
	int32 idx = FindHangarAircraftIndex(modelId);
	if (idx >= 0 && s_aHangarAircraft[idx].unlockBit < 32) {
		s_hangarUnlockedMask &= ~(1u << s_aHangarAircraft[idx].unlockBit);
		s_hangarSelectedModel = GetValidSelectedHangarModel();
	}
}

bool
CPickups::IsHangarAircraftUnlocked(int32 modelId)
{
	return IsHangarEntryUnlocked(FindHangarAircraftIndex(modelId));
}

int32
CPickups::GetSelectedHangarAircraftModel()
{
	return GetValidSelectedHangarModel();
}

static void
LogHangarSelectFailure(const char *stage, int32 modelId, int32 genIdx)
{
	CBaseModelInfo *pInfo = (modelId >= 0 && modelId < MODELINFOSIZE) ? CModelInfo::GetModelInfo(modelId) : nil;
	int32 txdSlot = pInfo ? pInfo->GetTxdSlot() : -1;
	const bool validTxd = txdSlot >= 0 && txdSlot < TXDSTORESIZE;
	int32 txdLoaded = validTxd ? (CStreaming::HasTxdLoaded(txdSlot) ? 1 : 0) : -1;
	int32 cdSize = (modelId >= 0 && modelId < MODELINFOSIZE) ? (int32)CStreaming::ms_aInfoForModel[modelId].GetCdSize() : -1;
	int32 loadState = (modelId >= 0 && modelId < MODELINFOSIZE) ? (int32)CStreaming::ms_aInfoForModel[modelId].m_loadState : -1;
	int32 txdCdSize = validTxd ? (int32)CStreaming::ms_aInfoForModel[txdSlot + STREAM_OFFSET_TXD].GetCdSize() : -1;
	int32 txdState = validTxd ? (int32)CStreaming::ms_aInfoForModel[txdSlot + STREAM_OFFSET_TXD].m_loadState : -1;
	int32 freePool = CPools::GetVehiclePool() ? (int32)CPools::GetVehiclePool()->GetNoOfFreeSpaces() : -1;
	debug("[Hangar] Select fail stage=%s model=%d pInfo=%p type=%d loaded=%d state=%d cd=%d txd=%d txdLoaded=%d txdState=%d txdCd=%d gen=%d freeVeh=%d\n",
		stage, modelId, pInfo, pInfo ? pInfo->GetModelType() : -1,
		(modelId >= 0 && modelId < MODELINFOSIZE) ? (int32)CStreaming::HasModelLoaded(modelId) : -1,
		loadState, cdSize, txdSlot, txdLoaded, txdState, txdCdSize, genIdx, freePool);
}

bool
CPickups::PrepareHangarAircraft(int32 modelId, bool synchronous)
{
	static int32 lastAutoFailure = -1;
	const bool available = IsHangarAircraftUnlocked(modelId) && HasHangarAircraftSource(modelId);
	if (available && !CStreaming::HasModelLoaded(modelId)) {
		CStreaming::RequestModel(modelId, STREAMFLAGS_DEPENDENCY | (synchronous ? STREAMFLAGS_PRIORITY : 0));
		if (!synchronous)
			return false;
		CStreaming::LoadAllRequestedModels(true);
		if (!CStreaming::HasModelLoaded(modelId)) {
			CStreaming::RequestModel(modelId, STREAMFLAGS_DEPENDENCY | STREAMFLAGS_PRIORITY);
			CStreaming::LoadAllRequestedModels(false);
		}
	}
	if (available && IsHangarAircraftReady(modelId)) {
		lastAutoFailure = -1;
		return true;
	}
	if (synchronous || lastAutoFailure != modelId)
		LogHangarSelectFailure(available ? "invalid_loaded_aircraft" : "missing_or_locked", modelId, -1);
	if (!synchronous)
		lastAutoFailure = modelId;
	return false;
}

static void
SetHangarFailure(int32 reason)
{
	s_hangarFailure = reason;
	s_hangarFailureEndMs = CTimer::GetTimeInMilliseconds() + 3500;
}

bool
CPickups::SetSelectedHangarAircraft(int32 modelId, bool spawnNow)
{
	const bool owned = IsAirportSafehouseOwned();
	if (!IsHangarAircraftUnlocked(modelId) || !HasHangarAircraftSource(modelId) || (spawnNow && !owned)) {
		SetHangarFailure(HasHangarAircraftSource(modelId) ? HANGAR_SPAWN_UNAVAILABLE : HANGAR_SPAWN_NOT_READY);
		LogHangarSelectFailure("invalid_or_locked", modelId, -1);
		return false;
	}
	if (spawnNow) {
		int32 failure = HANGAR_SPAWN_UNAVAILABLE;
		const int32 genIdx = CTheCarGenerators::FindAirportHangar();
		if (genIdx < 0 || CTheCarGenerators::SpawnOrReplaceAtCarGenerator(genIdx, modelId, &failure) == nil) {
			SetHangarFailure(failure == HANGAR_SPAWN_OK ? HANGAR_SPAWN_UNAVAILABLE : failure);
			LogHangarSelectFailure(failure == HANGAR_SPAWN_BAY_BLOCKED ? "bay_blocked" : "cargen_spawn_failed", modelId, genIdx);
			return false;
		}
	} else if (owned && EnsureAirportHangarCarGen(true, modelId) < 0) {
		SetHangarFailure(HANGAR_SPAWN_UNAVAILABLE);
		LogHangarSelectFailure("cargen_unavailable", modelId, -1);
		return false;
	}
	s_hangarFailure = HANGAR_SPAWN_OK;
	s_hangarFailureEndMs = 0;
	s_hangarSelectedModel = modelId;
	return true;
}

void
CPickups::GetHangarSaveState(int32 *outSelectedModel, uint32 *outUnlockMask)
{
	if (outSelectedModel) *outSelectedModel = GetValidSelectedHangarModel();
	if (outUnlockMask) *outUnlockMask = s_hangarUnlockedMask;
}

void
CPickups::RestoreHangarSaveState(int32 selectedModel, uint32 unlockMask)
{
	s_hangarUnlockedMask = unlockMask;
	s_hangarSelectedModel = selectedModel;
	s_hangarSelectedModel = GetValidSelectedHangarModel();
	if (s_bAirportEnsuredThisSession && EnsureAirportHangarCarGen(IsAirportSafehouseOwned(), s_hangarSelectedModel) < 0)
		RetryAirportSetup("restore_generator");
}

// What RestoreHangarSaveState takes from a save, back at new-game values.
void
CPickups::ResetHangarSaveState()
{
	s_hangarSelectedModel = MI_F18;
	s_hangarUnlockedMask = 0;
}

bool
CPickups::IsAirportHangarMenuActive()
{
	return s_bHangarMenuActive || s_bHangarShowcaseHold;
}

void
CPickups::DrawAirportHangarMenu()
{
	if (!IsAirportHangarMenuActive() || !OwnsHangarCamera() || NUM_HANGAR_AIRCRAFT <= 0 ||
	    FrontEndMenuManager.m_bMenuActive || FrontEndMenuManager.m_bActivateSaveMenu ||
	    CTimer::GetIsPaused() || CReplay::IsPlayingBack())
		return;

	if (s_bHangarShowcaseHold) {
		const CFontDetails saved = CFont::Details;
		static wchar fallback[32];
		const wchar *name = GetHangarEntryDisplayName(s_hangarMenuCursor, fallback);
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
		CFont::PrintString(SCREEN_WIDTH - SCREEN_SCALE_X(34.0f), SCREEN_HEIGHT - SCREEN_SCALE_Y(70.0f), (wchar *)name);
		CFont::Details = saved;
		return;
	}

	const bool bZh = IsHangarUiChinese();
	// Pure UTF-16 hex constants keep source 100% ASCII-clean across MSVC locales
	static const wchar s_titleZh[] = { 0x57C3, 0x65AF, 0x79D1, 0x5DF4, 0x673A, 0x5E93, 0 }; // Escobar Hangar
	static const wchar s_titleEn[] = { 'E','S','C','O','B','A','R',' ','H','A','N','G','A','R', 0 };
	static const wchar s_helpZh[] = {
		'W','/','S',':',' ', 0x4E0A,0x4E0B,0x9009,0x62E9, ' ',' ',' ',
		'E','N','T','E','R',':',' ', 0x786E,0x8BA4,0x8C03,0x914D, ' ',' ',' ',
		'B','A','C','K','S','P','A','C','E','/','F',':',' ', 0x9000,0x51FA, 0
	};
	static const wchar s_helpEn[] = {
		'W','/','S',':',' ','S','e','l','e','c','t',' ',' ',' ',
		'E','N','T','E','R',':',' ','C','o','n','f','i','r','m',' ',' ',' ',
		'B','A','C','K','S','P','A','C','E','/','F',':',' ','E','x','i','t', 0
	};
	static const wchar s_activeZh[] = { '[', 0x5F53, 0x524D, 0x9A7B, 0x573A, ']', 0 }; // [Active]
	static const wchar s_activeEn[] = { '[','A','C','T','I','V','E',']', 0 };
	static const wchar s_lockedZh[] = { '[', 0x672A, 0x89E3, 0x9501, ']', 0 }; // [Locked]
	static const wchar s_lockedEn[] = { '[','L','O','C','K','E','D',']', 0 };
	static const wchar s_missingZh[] = { '[', 0x672A, 0x5B89, 0x88C5, ']', 0 }; // [Not installed]
	static const wchar s_missingEn[] = { '[','N','/','A',']', 0 };
	// Why the last selection failed (eHangarSpawnFailure)
	static const wchar s_failBlockedZh[] = { 0x673A, 0x4F4D, 0x88AB, 0x5360, 0x7528, 0xFF0C, 0x8BF7, 0x5148, 0x628A, 0x673A, 0x4F4D, 0x4E0A, 0x7684, 0x8F7D, 0x5177, 0x5F00, 0x8D70, 0 };
	static const wchar s_failBlockedEn[] = { 'B', 'a', 'y', ' ', 'o', 'c', 'c', 'u', 'p', 'i', 'e', 'd', '.', ' ', 'M', 'o', 'v', 'e', ' ', 't', 'h', 'e', ' ', 'v', 'e', 'h', 'i', 'c', 'l', 'e', ' ', 'o', 'u', 't', ' ', 'f', 'i', 'r', 's', 't', '.', 0 };
	static const wchar s_failNotReadyZh[] = { 0x8BE5, 0x673A, 0x578B, 0x6682, 0x672A, 0x5C31, 0x7EEA, 0xFF0C, 0x8BF7, 0x6362, 0x4E00, 0x67B6, 0 };
	static const wchar s_failNotReadyEn[] = { 'A', 'i', 'r', 'c', 'r', 'a', 'f', 't', ' ', 'n', 'o', 't', ' ', 'r', 'e', 'a', 'd', 'y', '.', ' ', 'P', 'i', 'c', 'k', ' ', 'a', 'n', 'o', 't', 'h', 'e', 'r', '.', 0 };
	static const wchar s_failUnavailableZh[] = { 0x673A, 0x5E93, 0x6682, 0x65F6, 0x65E0, 0x6CD5, 0x653E, 0x7F6E, 0x98DE, 0x673A, 0xFF0C, 0x8BF7, 0x7A0D, 0x540E, 0x518D, 0x8BD5, 0 };
	static const wchar s_failUnavailableEn[] = { 'H', 'a', 'n', 'g', 'a', 'r', ' ', 'b', 'u', 's', 'y', '.', ' ', 'T', 'r', 'y', ' ', 'a', 'g', 'a', 'i', 'n', ' ', 's', 'h', 'o', 'r', 't', 'l', 'y', '.', 0 };

	RwRenderStateSet(rwRENDERSTATETEXTURERASTER, nil);
	RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, (void *)TRUE);
	RwRenderStateSet(rwRENDERSTATESRCBLEND, (void *)rwBLENDSRCALPHA);
	RwRenderStateSet(rwRENDERSTATEDESTBLEND, (void *)rwBLENDINVSRCALPHA);

	// 1. Top-left vanilla black HelpBox prompt
	CSprite2d::DrawRect(CRect(
		SCREEN_SCALE_X(26.0f), SCREEN_SCALE_Y(24.0f),
		SCREEN_SCALE_X(475.0f), SCREEN_SCALE_Y(52.0f)),
		CRGBA(0, 0, 0, 205));

	CFont::SetBackgroundOff();
	CFont::SetBackGroundOnlyTextOff();
	CFont::SetPropOn();
	CFont::SetCentreOff();
	CFont::SetJustifyOff();
	CFont::SetRightJustifyOff();
	CFont::SetWrapx(SCREEN_SCALE_X(620.0f));
	CFont::SetFontStyle(FONT_STANDARD);
	CFont::SetScale(SCREEN_SCALE_X(0.48f), SCREEN_SCALE_Y(0.92f));
	CFont::SetDropShadowPosition(1);
	CFont::SetDropColor(CRGBA(0, 0, 0, 255));
	const wchar *helpText = bZh ? s_helpZh : s_helpEn;
	if (s_hangarFailure != HANGAR_SPAWN_OK && (int32)(CTimer::GetTimeInMilliseconds() - s_hangarFailureEndMs) < 0) {
		if (s_hangarFailure == HANGAR_SPAWN_BAY_BLOCKED)
			helpText = bZh ? s_failBlockedZh : s_failBlockedEn;
		else if (s_hangarFailure == HANGAR_SPAWN_NOT_READY)
			helpText = bZh ? s_failNotReadyZh : s_failNotReadyEn;
		else
			helpText = bZh ? s_failUnavailableZh : s_failUnavailableEn;
		CFont::SetColor(CRGBA(255, 190, 90, 255));
	} else
		CFont::SetColor(CRGBA(205, 205, 205, 255));
	CFont::PrintString(SCREEN_SCALE_X(34.0f), SCREEN_SCALE_Y(29.0f), (wchar *)helpText);

	// 2. Left-side authentic Vice City tilted trapezoid menu panel (max 8 visible rows with auto-scroll)
	const int32 maxVisRows = 8;
	const int32 visRows = Min(NUM_HANGAR_AIRCRAFT, maxVisRows);
	int32 firstRow = 0;
	if (NUM_HANGAR_AIRCRAFT > maxVisRows)
		firstRow = Clamp(s_hangarMenuCursor - maxVisRows / 2, 0, NUM_HANGAR_AIRCRAFT - maxVisRows);

	const float panelLeft   = 30.0f;
	const float panelRight  = 326.0f;
	const float panelTop    = 112.0f;
	const float rowStartY   = 152.0f;
	const float rowStepY    = 28.0f;
	const float panelBottom = rowStartY + visRows * rowStepY + 18.0f;
	const float sh = 5.0f;

	// Drop shadow + Vice City tropical blue trapezoid backdrop (Frontend.cpp LIST_BACKGROUND_COLOR)
	CSprite2d::Draw2DPolygon(
		SCREEN_SCALE_X(panelLeft + 4.0f + sh),  SCREEN_SCALE_Y(panelTop + sh),
		SCREEN_SCALE_X(panelRight + sh),        SCREEN_SCALE_Y(panelTop - 6.0f + sh),
		SCREEN_SCALE_X(panelLeft + sh),         SCREEN_SCALE_Y(panelBottom + sh),
		SCREEN_SCALE_X(panelRight - 5.0f + sh), SCREEN_SCALE_Y(panelBottom + 6.0f + sh),
		CRGBA(0, 0, 0, 155));

	CSprite2d::Draw2DPolygon(
		SCREEN_SCALE_X(panelLeft + 4.0f),  SCREEN_SCALE_Y(panelTop),
		SCREEN_SCALE_X(panelRight),        SCREEN_SCALE_Y(panelTop - 6.0f),
		SCREEN_SCALE_X(panelLeft),         SCREEN_SCALE_Y(panelBottom),
		SCREEN_SCALE_X(panelRight - 5.0f), SCREEN_SCALE_Y(panelBottom + 6.0f),
		CRGBA(49, 101, 148, 185));

	// Highlight bar behind selected row (Frontend.cpp SELECTIONBORDER_COLOR teal trapezoid)
	int32 relSel = s_hangarMenuCursor - firstRow;
	if (relSel >= 0 && relSel < visRows) {
		float hy0 = rowStartY + relSel * rowStepY - 2.0f;
		float hy1 = hy0 + 24.0f;
		CSprite2d::Draw2DPolygon(
			SCREEN_SCALE_X(panelLeft + 8.0f),   SCREEN_SCALE_Y(hy0),
			SCREEN_SCALE_X(panelRight - 8.0f),  SCREEN_SCALE_Y(hy0 - 2.0f),
			SCREEN_SCALE_X(panelLeft + 6.0f),   SCREEN_SCALE_Y(hy1),
			SCREEN_SCALE_X(panelRight - 10.0f), SCREEN_SCALE_Y(hy1 + 2.0f),
			CRGBA(25, 130, 70, 230));
	}

	// 3. Header title (Vice City Neon Pink HEADER_COLOR + dark offset shadow)
	CFont::SetFontStyle(bZh ? FONT_STANDARD : FONT_HEADING);
	CFont::SetScale(SCREEN_SCALE_X(bZh ? 0.72f : 0.78f), SCREEN_SCALE_Y(1.28f));
	CFont::SetDropShadowPosition(2);
	CFont::SetDropColor(CRGBA(20, 20, 20, 255));
	CFont::SetColor(CRGBA(255, 150, 225, 255));
	CFont::PrintString(SCREEN_SCALE_X(panelLeft + 14.0f), SCREEN_SCALE_Y(panelTop + 8.0f), (wchar *)(bZh ? s_titleZh : s_titleEn));

	if (NUM_HANGAR_AIRCRAFT > maxVisRows) {
		char pageAscii[20];
		wchar pageUni[20];
		sprintf(pageAscii, "%s%d/%d%s",
			firstRow > 0 ? "^ " : "",
			s_hangarMenuCursor + 1, NUM_HANGAR_AIRCRAFT,
			(firstRow + visRows < NUM_HANGAR_AIRCRAFT) ? " v" : "");
		AsciiToUnicode(pageAscii, pageUni);
		CFont::SetRightJustifyOn();
		CFont::SetRightJustifyWrap(SCREEN_SCALE_X(panelLeft + 10.0f));
		CFont::SetFontStyle(FONT_STANDARD);
		CFont::SetScale(SCREEN_SCALE_X(0.46f), SCREEN_SCALE_Y(0.90f));
		CFont::SetColor(CRGBA(180, 225, 255, 230));
		CFont::PrintString(SCREEN_SCALE_X(panelRight - 14.0f), SCREEN_SCALE_Y(panelTop + 14.0f), pageUni);
		CFont::SetRightJustifyOff();
	}

	// 4. Aircraft list rows
	const int32 activeModel = GetValidSelectedHangarModel();
	for (int32 v = 0; v < visRows; v++) {
		int32 idx = firstRow + v;
		const HangarAircraftEntry &entry = s_aHangarAircraft[idx];
		const bool bSelected = (idx == s_hangarMenuCursor);
		const bool bModelValid = HasHangarAircraftSource(entry.modelId);
		const bool bUnlocked = IsHangarEntryUnlocked(idx);
		const bool bAvailable = bModelValid && bUnlocked;
		const bool bStationed = bAvailable && (entry.modelId == activeModel);
		const float ry = rowStartY + v * rowStepY;

		wchar nameFallback[32];
		const wchar *dispName = GetHangarEntryDisplayName(idx, nameFallback);

		CRGBA leftCol;
		if (!bAvailable)
			leftCol = bSelected ? CRGBA(190, 190, 190, 240) : CRGBA(135, 135, 135, 205);
		else if (bSelected)
			leftCol = CRGBA(255, 235, 250, 255);
		else
			leftCol = CRGBA(255, 150, 225, 235);

		CFont::SetRightJustifyOff();
		CFont::SetWrapx(SCREEN_SCALE_X(panelRight - 10.0f));
		CFont::SetFontStyle(FONT_STANDARD);
		CFont::SetScale(SCREEN_SCALE_X(0.56f), SCREEN_SCALE_Y(1.05f));
		CFont::SetDropShadowPosition(2);
		CFont::SetDropColor(CRGBA(0, 0, 0, 255));
		CFont::SetColor(leftCol);
		CFont::PrintString(SCREEN_SCALE_X(panelLeft + 16.0f), SCREEN_SCALE_Y(ry), (wchar *)dispName);

		// Right status badge: [ACTIVE] / roleTag / [LOCKED] / [N/A]
		wchar tagBuf[24];
		const wchar *rightBadge = nil;
		CRGBA rightCol;
		if (!bModelValid) {
			rightBadge = bZh ? s_missingZh : s_missingEn;
			rightCol = CRGBA(155, 155, 155, 215);
		} else if (!bUnlocked) {
			rightBadge = bZh ? s_lockedZh : s_lockedEn;
			rightCol = CRGBA(155, 155, 155, 215);
		} else if (bStationed) {
			rightBadge = bZh ? s_activeZh : s_activeEn;
			rightCol = CRGBA(97, 194, 247, 255); // Vice City SLIDERON_COLOR cyan
		} else {
			AsciiToUnicode(entry.roleTag ? entry.roleTag : "", tagBuf);
			rightBadge = tagBuf;
			rightCol = bSelected ? CRGBA(255, 235, 250, 245) : CRGBA(195, 90, 165, 225);
		}

		CFont::SetRightJustifyOn();
		CFont::SetRightJustifyWrap(SCREEN_SCALE_X(panelLeft + 10.0f));
		CFont::SetScale(SCREEN_SCALE_X(0.46f), SCREEN_SCALE_Y(0.92f));
		CFont::SetColor(rightCol);
		CFont::PrintString(SCREEN_SCALE_X(panelRight - 14.0f), SCREEN_SCALE_Y(ry + 2.0f), (wchar *)rightBadge);
	}

	CFont::SetRightJustifyOff();
	CFont::SetWrapx(SCREEN_WIDTH);
	CFont::SetRightJustifyWrap(0.0f);
	CFont::SetDropShadowPosition(0);
}

static bool
EnsurePickupModelLoaded(int32 modelId)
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

static bool
EnsureAirportSafehouseBlip(const CVector &pos, bool owned)
{
	const int32 sprite = owned ? RADAR_SPRITE_SAVE : RADAR_SPRITE_PROPERTY;
	for (int32 i = 0; i < NUMRADARBLIPS; i++) {
		sRadarTrace &trace = CRadar::ms_RadarTrace[i];
		if (!trace.m_bInUse || trace.m_eBlipType != BLIP_COORD ||
		    (trace.m_eRadarSprite != RADAR_SPRITE_PROPERTY && trace.m_eRadarSprite != RADAR_SPRITE_SAVE))
			continue;
		float dx = trace.m_vecPos.x - pos.x;
		float dy = trace.m_vecPos.y - pos.y;
		if (dx * dx + dy * dy < 4.0f) {
			trace.m_eRadarSprite = sprite;
			trace.m_eBlipDisplay = BLIP_DISPLAY_BLIP_ONLY;
			trace.m_bShortRange = true;
			return true;
		}
	}
	int32 blipId = CRadar::SetShortRangeCoordBlip(BLIP_COORD, pos, RADAR_TRACE_GREEN, BLIP_DISPLAY_BLIP_ONLY);
	if (blipId == -1)
		return false;
	CRadar::SetBlipSprite(blipId, sprite);
	return true;
}

void
CPickups::EnsureAirportSafehouse()
{
	if (!s_bAirportEnsuredThisSession && !s_bAirportRetryPending) {
		CPlayerPed *ped = FindPlayerPed();
		s_bWaitAirportSaveStepOut = !ped || Distance2D(ped->GetPosition(), AIRPORT_SAFEHOUSE_POS) < 2.2f;
		s_bWaitHangarMenuStepOut = !ped || Distance2D(ped->GetPosition(), AIRPORT_HANGAR_MENU_POS) < 2.35f;
	}

	CPickup *pickup = nil;
	bool freeSlot = false;
	bool owned = false;
	for (int32 i = 0; i < NUMPICKUPS; i++) {
		CPickup &p = aPickUps[i];
		if (p.m_eType == PICKUP_NONE) {
			freeSlot = true;
			continue;
		}
		owned = strncmp(p.m_sTextKey, "AIRSAVE", 7) == 0;
		if (owned || strncmp(p.m_sTextKey, "AIRSH_", 6) == 0) {
			pickup = &p;
			break;
		}
	}

	const int32 genIdx = EnsureAirportHangarCarGen(owned, GetValidSelectedHangarModel());
	if (!pickup && !freeSlot) {
		RetryAirportSetup("pickup_slots_full");
		return;
	}
	if (!EnsurePickupModelLoaded(owned ? MI_PICKUP_SAVEGAME : MI_PICKUP_PROPERTY_FORSALE)) {
		RetryAirportSetup("pickup_model");
		return;
	}
	if (!pickup) {
		const int32 id = GenerateNewOne(AIRPORT_SAFEHOUSE_POS, MI_PICKUP_PROPERTY_FORSALE, PICKUP_PROPERTY_FORSALE,
			AIRPORT_SAFEHOUSE_PRICE, 0, true, (char *)"AIRSH_T");
		if (id == -1) {
			RetryAirportSetup("pickup_create");
			return;
		}
		pickup = &aPickUps[id & 0xFFFF];
	} else {
		pickup->m_vecPos = AIRPORT_SAFEHOUSE_POS;
		if (!pickup->m_pObject) {
			pickup->GiveUsAPickUpObject(&pickup->m_pObject, &pickup->m_pExtraObject, -1, -1);
			if (pickup->m_pObject)
				CWorld::Add(pickup->m_pObject);
		} else {
			pickup->m_pObject->SetPosition(AIRPORT_SAFEHOUSE_POS);
			pickup->m_pObject->GetMatrix().UpdateRW();
			pickup->m_pObject->UpdateRwFrame();
		}
	}
	if (!pickup->m_pObject) {
		RetryAirportSetup("pickup_object");
		return;
	}
	if (!EnsureAirportSafehouseBlip(pickup->m_vecPos, owned)) {
		RetryAirportSetup("radar_full");
		return;
	}
	if (genIdx < 0) {
		RetryAirportSetup("generator");
		return;
	}
	s_bAirportRetryPending = false;
	s_bAirportEnsuredThisSession = true;
}

static int32
StageAirportPurchase(CPickup &save)
{
	const int32 model = GetValidSelectedHangarModel();
	if (!EnsurePickupModelLoaded(MI_PICKUP_SAVEGAME) || !CPickups::PrepareHangarAircraft(model, true))
		return -1;
	const int32 genIdx = EnsureAirportHangarCarGen(false, model);
	if (genIdx < 0)
		return -1;

	save.m_eModelIndex = MI_PICKUP_SAVEGAME;
	save.m_eType = PICKUP_ONCE;
	save.m_nQuantity = 0;
	strncpy(save.m_sTextKey, "AIRSAVE", 8);
	save.m_bRemoved = false;
	save.m_bWasControlMessageShown = false;
	save.m_pObject = save.m_pExtraObject = nil;
	if (!save.GiveUsAPickUpObject(&save.m_pObject, &save.m_pExtraObject, -1, -1))
		return -1;
	return genIdx;
}

static void
AirportPurchaseFailed()
{
	static wchar zh[] = { 0x673A,0x5E93,0x6682,0x4E0D,0x53EF,0x7528,0xFF0C,0x672A,0x6263,0x6B3E,0 };
	static wchar en[64];
	AsciiToUnicode("Hangar unavailable. No money was taken.", en);
	CHud::SetHelpMessage(IsHangarUiChinese() ? zh : en, true);
	DMAudio.PlayFrontEndSound(SOUND_FRONTEND_FAIL, 0);
	CollectPickupBuffer = 0;
	debug("[Hangar] Purchase aborted before payment\n");
}

bool
CPickups::IsAirportSafehouseOwned()
{
	for (int32 i = 0; i < NUMPICKUPS; i++) {
		if (aPickUps[i].m_eType != PICKUP_NONE && strncmp(aPickUps[i].m_sTextKey, "AIRSAVE", 7) == 0)
			return true;
	}
	return false;
}
#endif
CVector CPickups::StaticCamCoors;
uint32 CPickups::StaticCamStartTime;

tPickupMessage CPickups::aMessages[NUMPICKUPMESSAGES];

uint16 AmmoForWeapon[WEAPONTYPE_TOTALWEAPONS + 1] = { 0,  1,  1,  1,   1,   1,   1,   1,   1,   1,  1,  1, 8,   8,   8,    8, 8,   68, 24,
													 32, 28, 20, 200, 120, 120, 120, 120, 120, 40, 28, 8, 300, 200, 1000, 1, 400, 36, 0 };

uint16 AmmoForWeapon_OnStreet[WEAPONTYPE_TOTALWEAPONS + 1] = { 0,  1,  1,  1,   1,  1,  1,  1,  1,  1,  1,  1, 4,   4,   4,   4, 4,   34, 12,
															  16, 14, 10, 100, 60, 60, 60, 60, 60, 20, 14, 4, 150, 100, 500, 1, 400, 36, 0 };

uint16 CostOfWeapon[WEAPONTYPE_TOTALWEAPONS + 3] = { 0,     10,    10,   10,   10,   10,    10,   10,    10,  10,  10,  10,   1000, 1000,
													1000,  500,   8000, 250,  400,  1200,  1250, 1250,  800, 800, 650, 1200, 5000, 400,
													10000, 10000, 8000, 8000, 8000, 10000, 1000, 11000, 500, 20,  10,  0 };

static uint16
GetWeaponShopAmmo(eWeaponType weapon)
{
	if (weapon == WEAPONTYPE_M249) return 300;
	if (weapon == WEAPONTYPE_M16A1) return 90;
	return uint32(weapon) < ARRAY_SIZE(AmmoForWeapon) ? AmmoForWeapon[weapon] : 0;
}

static uint16
GetWeaponStreetAmmo(eWeaponType weapon)
{
	if (weapon == WEAPONTYPE_M249) return 150;
	if (weapon == WEAPONTYPE_M16A1) return 45;
	return uint32(weapon) < ARRAY_SIZE(AmmoForWeapon_OnStreet) ? AmmoForWeapon_OnStreet[weapon] : 0;
}

static uint16
GetWeaponShopCost(eWeaponType weapon)
{
	if (weapon == WEAPONTYPE_M249) return 7500;
	if (weapon == WEAPONTYPE_M16A1) return 2000;
	return uint32(weapon) < ARRAY_SIZE(CostOfWeapon) ? CostOfWeapon[weapon] : 0;
}

struct PickupColor
{
	uint8 r,g,b;
	float unk;
};

static const PickupColor aPickupColors[] = {
	{ 128, 128, 128, 1.0f },
	{ 128, 128, 128, 1.0f },
	{ 97, 194, 247, 1.0f },
	{ 97, 194, 247, 1.0f },
	{ 97, 194, 247, 1.0f },
	{ 97, 194, 247, 1.0f },
	{ 97, 194, 247, 1.0f },
	{ 97, 194, 247, 1.0f },
	{ 97, 194, 247, 1.0f },
	{ 97, 194, 247, 1.0f },
	{ 97, 194, 247, 1.0f },
	{ 97, 194, 247, 1.0f },
	{ 27, 89, 130, 1.0f },
	{ 27, 89, 130, 1.0f },
	{ 27, 89, 130, 1.0f },
	{ 27, 89, 130, 1.0f },
	{ 27, 89, 130, 1.0f },
	{ 149, 194, 24, 1.0f },
	{ 149, 194, 24, 1.0f },
	{ 45, 155, 90, 1.0f },
	{ 45, 155, 90, 1.0f },
	{ 45, 155, 90, 1.0f },
	{ 255, 227, 79, 1.0f },
	{ 255, 227, 79, 1.0f },
	{ 255, 227, 79, 1.0f },
	{ 255, 227, 79, 1.0f },
	{ 254, 137, 0, 1.0f },
	{ 254, 137, 0, 1.0f },
	{ 249, 131, 215, 1.0f },
	{ 249, 131, 215, 1.0f },
	{ 164, 40, 178, 1.0f },
	{ 164, 40, 178, 1.0f },
	{ 164, 40, 178, 1.0f },
	{ 164, 40, 178, 1.0f },
	{ 69, 69, 69, 1.0f },
	{ 69, 69, 69, 1.0f },
	{ 69, 69, 69, 1.0f },
	{ 255, 100, 100, 1.0f },
	{ 128, 255, 128, 1.0f },
	{ 100, 100, 255, 1.0f },
	{ 255, 255, 100, 1.0f },
	{ 255, 100, 100, 1.0f },
	{ 100, 255, 100, 1.0f },
	{ 255, 255, 255, 1.0f }
};


static const PickupColor &
GetPickupColor(int16 colorId)
{
	if (colorId == WEAPONTYPE_M249) colorId = WEAPONTYPE_M60;
	if (colorId == WEAPONTYPE_M16A1) colorId = WEAPONTYPE_M4;
	return aPickupColors[uint32(colorId) < ARRAY_SIZE(aPickupColors) ? colorId : 0];
}

void
ModifyStringLabelForControlSetting(char *str)
{
	int len = (int)strlen(str);
	if (len <= 2)
		return;

	if (str[len - 2] != '_')
		return;

	switch (CPad::GetPad(0)->Mode) {
		case 0:
		case 1:
			str[len - 1] = 'L';
			break;
		case 2:
			str[len - 1] = 'T';
			break;
		case 3:
			str[len - 1] = 'C';
			break;
		default:
			return;
	}
}

void
CPickup::ExtractAmmoFromPickup(CPlayerPed *player)
{
	eWeaponType weaponType = CPickups::WeaponForModel(m_pObject->GetModelIndex());
	
	if (m_eType == PICKUP_IN_SHOP || !CWeaponInfo::IsWeaponSlotAmmoMergeable(CWeaponInfo::GetWeaponInfo(weaponType)->m_nWeaponSlot))
		return;

	uint32 ammo = m_nQuantity;
	if (ammo == 0) {
		if (!m_bWasAmmoCollected)
			ammo = GetWeaponStreetAmmo(weaponType);
		else
			goto removeAmmo;
	}
	player->GrantAmmo(weaponType, ammo);
	DMAudio.PlayOneShot(player->m_audioEntityId, SOUND_WEAPON_RELOAD, weaponType); // BUG? weapon type as volume, wtf?
removeAmmo:
	m_nQuantity = 0;
	m_bWasAmmoCollected = true;
}

void
CPickup::Remove()
{
	GetRidOfObjects();
	m_bRemoved = true;
	m_eType = PICKUP_NONE;
}

CObject *
CPickup::GiveUsAPickUpObject(CObject **ppObject, CObject **ppExtraObject, int32 handle, int32 extraHandle)
{
	CObject *&object = *ppObject;
	CObject *&extraObject = *ppExtraObject;

	object = extraObject = nil;

#ifdef AIRPORT_SAFEHOUSE
	const bool newAirportObject = handle < 0 &&
		((m_eModelIndex == MI_PICKUP_SAVEGAME && strncmp(m_sTextKey, "AIRSAVE", 7) == 0) ||
		 (m_eModelIndex == MI_PICKUP_PROPERTY_FORSALE && strncmp(m_sTextKey, "AIRSH_", 6) == 0));
	if (newAirportObject && (!CPools::GetObjectPool() || CPools::GetObjectPool()->GetNoOfFreeSpaces() == 0))
		return nil;
#endif

	int32 modelId = -1;
	if (CModelInfo::GetModelInfo(m_eModelIndex)->GetModelType() == MITYPE_WEAPON) {
		CWeaponInfo *weaponInfo = CWeaponInfo::GetWeaponInfo(((CWeaponModelInfo*)CModelInfo::GetModelInfo(m_eModelIndex))->GetWeaponInfo());
		modelId = weaponInfo->m_nModelId;
		if (modelId == m_eModelIndex)
			modelId = weaponInfo->m_nModel2Id;
	}

	if (handle >= 0) {
		CPools::MakeSureSlotInObjectPoolIsEmpty(handle);
		if (extraHandle >= 0)
			CPools::MakeSureSlotInObjectPoolIsEmpty(extraHandle);
		if (object == nil)
			object = new(handle) CObject(m_eModelIndex, false);

		if (extraHandle >= 0 && modelId != -1 && extraObject == nil)
			extraObject = new(extraHandle) CObject(modelId, false);
	} else {
		object = new CObject(m_eModelIndex, false);
		if (modelId != -1)
			extraObject = new CObject(modelId, false);
	}

	if (object == nil) return nil;
	object->ObjectCreatedBy = MISSION_OBJECT;
	object->SetPosition(m_vecPos);
	object->SetOrientation(0.0f, 0.0f, -HALFPI);
	object->GetMatrix().UpdateRW();
	object->UpdateRwFrame();

	object->bAffectedByGravity = false;
	object->bExplosionProof = true;
	object->bUsesCollision = false;
	object->bIsPickup = true;
	object->bAmmoCollected = m_bWasAmmoCollected;
	object->bHasPreRenderEffects = true;

#ifdef AIRPORT_SAFEHOUSE
	if (newAirportObject && !CPickups::CanPlaceAirportEntity(*object)) {
		delete object;
		delete extraObject;
		object = extraObject = nil;
		return nil;
	}
#endif

	if (extraObject) {
		extraObject->ObjectCreatedBy = MISSION_OBJECT;
		extraObject->SetPosition(m_vecPos);
		extraObject->SetOrientation(0.0f, 0.0f, -HALFPI);
		extraObject->GetMatrix().UpdateRW();
		extraObject->UpdateRwFrame();

		extraObject->bAffectedByGravity = false;
		extraObject->bExplosionProof = true;
		extraObject->bUsesCollision = false;
		extraObject->bIsPickup = true;
		extraObject->bAmmoCollected = true;
		extraObject->bHasPreRenderEffects = true;
		extraObject->m_nBonusValue = 0;
		extraObject->bPickupObjWithMessage = false;
		extraObject->bOutOfStock = false;
	}

	object->m_nBonusValue = (m_eModelIndex == MI_PICKUP_BONUS || m_eModelIndex == MI_PICKUP_CLOTHES) ? m_nQuantity : 0;

	switch (m_eType)
	{
	case PICKUP_IN_SHOP:
		object->bPickupObjWithMessage = true;
		object->bOutOfStock = false;
		if (m_eModelIndex == MI_PICKUP_HEALTH || m_eModelIndex == MI_PICKUP_ADRENALINE)
			object->m_nCostValue = 0;
		else
			object->m_nCostValue = GetWeaponShopCost(CPickups::WeaponForModel(m_eModelIndex));
		break;
	case PICKUP_ON_STREET:
	case PICKUP_ONCE:
	case PICKUP_ONCE_TIMEOUT:
	case PICKUP_COLLECTABLE1:
	case PICKUP_MONEY:
	case PICKUP_MINE_INACTIVE:
	case PICKUP_MINE_ARMED:
	case PICKUP_NAUTICAL_MINE_INACTIVE:
	case PICKUP_NAUTICAL_MINE_ARMED:
	case PICKUP_FLOATINGPACKAGE:
	case PICKUP_ON_STREET_SLOW:
		object->bPickupObjWithMessage = false;
		object->bOutOfStock = false;
		break;
	case PICKUP_IN_SHOP_OUT_OF_STOCK:
		object->bPickupObjWithMessage = false;
		object->bOutOfStock = true;
		object->bRenderScorched = true;
		break;
	case PICKUP_FLOATINGPACKAGE_FLOATING:
	default:
		break;
	}
	return object;
}

bool
CPickup::CanBePickedUp(CPlayerPed *player, int playerId)
{
	assert(m_pObject != nil);
	bool cannotBePickedUp =
		(m_pObject->GetModelIndex() == MI_PICKUP_BODYARMOUR && player->m_fArmour > CWorld::Players[playerId].m_nMaxArmour - 0.2f)
		|| (m_pObject->GetModelIndex() == MI_PICKUP_HEALTH && player->m_fHealth > CWorld::Players[playerId].m_nMaxHealth - 0.2f)
		|| (m_pObject->GetModelIndex() == MI_PICKUP_BRIBE && player->m_pWanted->GetWantedLevel() == 0)
		|| (m_pObject->GetModelIndex() == MI_PICKUP_KILLFRENZY && (CTheScripts::IsPlayerOnAMission() || CDarkel::FrenzyOnGoing() || !CGame::nastyGame))
		|| (m_eType == PICKUP_ASSET_REVENUE && m_fRevenue < 10.0f);
	return !cannotBePickedUp;
}

bool
CPickup::Update(CPlayerPed *player, CVehicle *vehicle, int playerId)
{
	bool result = false;
	float waterLevel;

#ifdef AIRPORT_SAFEHOUSE
	if (!m_pObject && !s_bAirportEnsuredThisSession &&
	    (strncmp(m_sTextKey, "AIRSAVE", 7) == 0 || strncmp(m_sTextKey, "AIRSH_", 6) == 0))
		return false; // The throttled setup path owns recreation while the model or pool is unavailable.
#endif

	if (IsExtendedWeaponModel(m_eModelIndex) && !CStreaming::HasModelLoaded(m_eModelIndex)) {
		if ((m_eType == PICKUP_ONCE_TIMEOUT || m_eType == PICKUP_ONCE_TIMEOUT_SLOW) &&
			CTimer::GetTimeInMilliseconds() > m_nTimer)
			Remove();
		else if (player && Distance2D(player->GetPosition(), m_vecPos) < 15.0f)
			CStreaming::RequestModel(m_eModelIndex, 0);
		return false;
	}

	if (m_pObject) {
		m_pObject->GetMatrix().GetPosition() = m_vecPos;
		if (m_pExtraObject)
			m_pExtraObject->GetMatrix().GetPosition() = m_vecPos;
	}
	if (m_eType == PICKUP_ASSET_REVENUE) {
		uint32 timePassed = CTimer::GetTimeInMilliseconds() - m_nTimer;
		m_nTimer = CTimer::GetTimeInMilliseconds();

		if (Distance(FindPlayerCoors(), m_vecPos) > 10.0f)
			m_fRevenue += float(timePassed * m_nMoneySpeed) / SQR(1200.0f);

		m_fRevenue = Min(m_fRevenue, m_nQuantity);

		m_pObject->m_nCostValue = m_fRevenue < 10 ? 0 : m_fRevenue;
	}

	if (m_bRemoved) {
		if (IsPhilShopPickup(*this)) {
			// Reuse the saved shop slot, so neither reloading nor repeated visits can duplicate it.
			if (player && int32(CTimer::GetTimeInMilliseconds() - m_nTimer) >= 0 &&
				Distance2D(player->GetPosition(), m_vecPos) > 3.0f) {
				GiveUsAPickUpObject(&m_pObject, &m_pExtraObject, -1, -1);
				if (m_pObject) {
					CWorld::Add(m_pObject);
					m_bRemoved = false;
				}
			}
			return false;
		}
		if (CTimer::GetTimeInMilliseconds() > m_nTimer) {
			// respawn pickup if we're far enough
			float dist = (FindPlayerCoors().x - m_vecPos.x) * (FindPlayerCoors().x - m_vecPos.x) + (FindPlayerCoors().y - m_vecPos.y) * (FindPlayerCoors().y - m_vecPos.y);
			if (dist > 100.0f || m_eType == PICKUP_IN_SHOP && dist > 2.4f) {
				m_pObject = GiveUsAPickUpObject(&m_pObject, &m_pExtraObject, -1, -1);
				if (m_pObject) {
					CWorld::Add(m_pObject);
					m_bRemoved = false;
				}
			}
		}
		return false;
	}

	if (!m_pObject) {
		GiveUsAPickUpObject(&m_pObject, &m_pExtraObject, -1, -1);
		if (m_pObject)
			CWorld::Add(m_pObject);
		if (m_pExtraObject)
			CWorld::Add(m_pExtraObject);
	}

	if (!m_pObject) return false;

	if (!IsMine()) {
		// let's check if we touched the pickup
		bool isPickupTouched = false;
		if (m_pObject->GetModelIndex() == MI_PICKUP_BRIBE) {
			if (vehicle != nil) {
				if (vehicle->IsSphereTouchingVehicle(m_pObject->GetPosition().x, m_pObject->GetPosition().y, m_pObject->GetPosition().z, 2.0f))
					isPickupTouched = true;
			}
			else {
				if (Abs(player->GetPosition().z - m_pObject->GetPosition().z) < 2.0f) {
					if ((player->GetPosition().x - m_pObject->GetPosition().x) * (player->GetPosition().x - m_pObject->GetPosition().x) +
						(player->GetPosition().y - m_pObject->GetPosition().y) * (player->GetPosition().y - m_pObject->GetPosition().y) < 1.8f)
						isPickupTouched = true;
				}
			}
		} else if (m_pObject->GetModelIndex() == MI_PICKUP_CAMERA) {
			if (vehicle != nil && vehicle->IsSphereTouchingVehicle(m_pObject->GetPosition().x, m_pObject->GetPosition().y, m_pObject->GetPosition().z, 2.0f)) {
				isPickupTouched = true;
			}
		} else if (vehicle == nil) {
			if (Abs(player->GetPosition().z - m_pObject->GetPosition().z) < 2.0f) {
				if ((player->GetPosition().x - m_pObject->GetPosition().x) * (player->GetPosition().x - m_pObject->GetPosition().x) +
					(player->GetPosition().y - m_pObject->GetPosition().y) * (player->GetPosition().y - m_pObject->GetPosition().y) < 1.8f)
					isPickupTouched = true;
			}
		}

		if (isPickupTouched) {
			eWeaponType weaponType = CPickups::WeaponForModel(m_pObject->GetModelIndex());
			if (IsValidWeaponType(weaponType) && CDarkel::FrenzyOnGoing()) {
				isPickupTouched = false;
				m_bWasControlMessageShown = false;
			} else if (IsValidWeaponType(weaponType) && weaponType != WEAPONTYPE_UNARMED) {
				uint32 slot = CWeaponInfo::GetWeaponInfo(weaponType)->m_nWeaponSlot;
				eWeaponType plrWeaponSlot = FindPlayerPed()->GetWeapon(slot).m_eWeaponType;
				if (plrWeaponSlot != weaponType) {
					if (CStreaming::ms_aInfoForModel[m_pObject->GetModelIndex()].m_loadState == STREAMSTATE_LOADED) {
						if (plrWeaponSlot == WEAPONTYPE_UNARMED ||
						(!IsPhilM249ShopPickup(*this) && FindPlayerPed()->GetWeapon(slot).m_nAmmoTotal == 0 &&
							!CWeaponInfo::IsWeaponSlotAmmoMergeable(slot))) {
							if (CTimer::GetTimeInMilliseconds() - FindPlayerPed()->m_nPadDownPressedInMilliseconds < 1500) {
								CPickups::PlayerOnWeaponPickup = 6;
								isPickupTouched = false;
							}
						} else {
							CPickups::PlayerOnWeaponPickup = 6;
							if (CWeaponInfo::IsWeaponSlotAmmoMergeable(slot)) {
								if (m_eType == PICKUP_ONCE_TIMEOUT || m_eType == PICKUP_ONCE || m_eType == PICKUP_ON_STREET) {
									ExtractAmmoFromPickup(player);
									FindPlayerPed()->GetWeapon(slot).Reload();
								}
							}
							if (!m_bWasControlMessageShown) {
								switch (CPad::GetPad(0)->Mode)
								{
								case 0:
								case 1:
									CHud::SetHelpMessage(TheText.Get("PU_CF1"), false);
									break;
								case 2:
									CHud::SetHelpMessage(TheText.Get("PU_CF3"), false);
									break;
								case 3:
									CHud::SetHelpMessage(TheText.Get("PU_CF4"), false);
									break;
								default:
									break;
								}
								m_bWasControlMessageShown = true;
							}
							if (CollectPickupBuffer == 0)
								isPickupTouched = false;
							if (CTimer::GetTimeInMilliseconds() - FindPlayerPed()->m_nPadDownPressedInMilliseconds < 1500)
								isPickupTouched = false;
						}
					} else
						isPickupTouched = false;
				}
			}
		} else
			m_bWasControlMessageShown = false;

		// if we didn't then we've got nothing to do
		if (isPickupTouched && CanBePickedUp(player, playerId)) {
			bool shake = m_pObject->GetModelIndex() != MI_PICKUP_PROPERTY && m_pObject->GetModelIndex() != MI_PICKUP_PROPERTY_FORSALE;
#ifdef AIRPORT_SAFEHOUSE
			const bool airportSave = m_pObject->GetModelIndex() == MI_PICKUP_SAVEGAME && strncmp(m_sTextKey, "AIRSAVE", 7) == 0;
			shake = shake && !airportSave;
#endif
			if (shake)
				CPad::GetPad(0)->StartShake(120, 100);

			eWeaponType weaponType = CPickups::WeaponForModel(m_pObject->GetModelIndex());
			switch (m_eType)
			{
			case PICKUP_IN_SHOP:
				if (IsPhilShopPickup(*this)) {
					const uint16 cost = GetWeaponShopCost(weaponType);
					if (CWorld::Players[playerId].m_nMoney < cost) {
						CGarages::TriggerMessage("PU_MONY", -1, 6000, -1);
						break;
					}
					if (!player->DoesPlayerWantNewWeapon(weaponType, false))
						break;
					const int32 slot = player->GiveWeapon(weaponType, GetWeaponShopAmmo(weaponType));
					if (slot < 0)
						break;

					CWorld::Players[playerId].m_nMoney -= cost;
					player->m_nSelectedWepSlot = slot;
					const int32 soundParam = m_eModelIndex == MI_M249 ? 0 : m_eModelIndex - MI_GRENADE;
					DMAudio.PlayFrontEndSound(SOUND_PICKUP_WEAPON_BOUGHT, soundParam);
					CollectPickupBuffer = 0;
					GetRidOfObjects();
					m_bRemoved = true;
					m_bWasControlMessageShown = false;
					m_nTimer = CTimer::GetTimeInMilliseconds() + 1500u;
					result = true;
					break;
				}
				if (CWorld::Players[playerId].m_nMoney < GetWeaponShopCost(weaponType))
					CGarages::TriggerMessage("PU_MONY", -1, 6000, -1);
				else {
					CWorld::Players[playerId].m_nMoney -= GetWeaponShopCost(weaponType);
					if (!CPickups::GivePlayerGoodiesWithPickUpMI(m_pObject->GetModelIndex(), playerId)) {
						if (!player->DoesPlayerWantNewWeapon(weaponType, false))
							break; 
						player->GiveWeapon(weaponType, GetWeaponShopAmmo(weaponType));
						player->m_nSelectedWepSlot = player->GetWeaponSlot(weaponType);
						DMAudio.PlayFrontEndSound(SOUND_PICKUP_WEAPON_BOUGHT, IsExtendedWeaponModel(m_pObject->GetModelIndex()) ? 0 : m_pObject->GetModelIndex() - MI_GRENADE);
					}
					result = true;
					Remove();
				}
				break;
			case PICKUP_ON_STREET:
			case PICKUP_ON_STREET_SLOW:
				if (!CPickups::GivePlayerGoodiesWithPickUpMI(m_pObject->GetModelIndex(), playerId)) {
					if (!player->DoesPlayerWantNewWeapon(weaponType, false))
						break;
					if (weaponType != WEAPONTYPE_UNARMED) {
						player->GiveWeapon(weaponType, m_nQuantity != 0 ? m_nQuantity : (m_bWasAmmoCollected ? 0 : GetWeaponStreetAmmo(weaponType)), true);

						if (player->m_nSelectedWepSlot == player->GetWeaponSlot(WEAPONTYPE_UNARMED)) 
							player->m_nSelectedWepSlot = player->GetWeaponSlot(weaponType);

						DMAudio.PlayFrontEndSound(SOUND_PICKUP_WEAPON, m_pObject->GetModelIndex() - MI_GRENADE);
					} else if (m_pObject->GetModelIndex() == MI_PICKUP_CAMERA && vehicle != nil) {
						DMAudio.PlayFrontEndSound(SOUND_PICKUP_BONUS, 0);
						CPickups::bPickUpcamActivated = true;
						CPickups::pPlayerVehicle = FindPlayerVehicle();
						CPickups::StaticCamCoors = m_pObject->GetPosition();
						CPickups::StaticCamStartTime = CTimer::GetTimeInMilliseconds();
					}
				}
				if (m_eType == PICKUP_ON_STREET)
					m_nTimer = CTimer::GetTimeInMilliseconds() + 30000;
				else if (m_eType == PICKUP_ON_STREET_SLOW) {
					if (MI_PICKUP_BRIBE == m_pObject->GetModelIndex())
						m_nTimer = CTimer::GetTimeInMilliseconds() + 300000;
					else
						m_nTimer = CTimer::GetTimeInMilliseconds() + 720000;
				}

				result = true;
				GetRidOfObjects();
				m_bRemoved = true;
				break;
			case PICKUP_ONCE:
			case PICKUP_ONCE_TIMEOUT:
			case PICKUP_ONCE_TIMEOUT_SLOW:
#ifdef AIRPORT_SAFEHOUSE
				if (airportSave) {
					if (!CWorld::Players[playerId].IsPlayerInRemoteMode() && !s_bWaitAirportSaveStepOut &&
					    !FrontEndMenuManager.m_bMenuActive && !FrontEndMenuManager.m_bActivateSaveMenu) {
						if (!CTheScripts::IsPlayerOnAMission()) {
							s_bWaitAirportSaveStepOut = true;
							FrontEndMenuManager.m_bActivateSaveMenu = true;
							CPad::GetPad(0)->StartShake(120, 100);
							FindPlayerPed()->SetMoveSpeed(0.0f, 0.0f, 0.0f);
							FindPlayerPed()->SetTurnSpeed(0.0f, 0.0f, 0.0f);
						} else if (!CHud::IsHelpMessageBeingDisplayed()) {
#ifdef AIR_VIGILANTE_MISSION
							if (CAirVigilanteMgr::BlockSave())
								break;
#endif
							CHud::SetHelpMessage(TheText.Get("SAVE1"), false);
						}
					}
					break;
				}
#endif
				if (!CPickups::GivePlayerGoodiesWithPickUpMI(m_pObject->GetModelIndex(), playerId)) {
					if (!player->DoesPlayerWantNewWeapon(weaponType, false)) {
						ExtractAmmoFromPickup(player);
						break;
					}

					if (weaponType != WEAPONTYPE_UNARMED) {
						player->GiveWeapon(weaponType, m_nQuantity != 0 ? m_nQuantity : (m_bWasAmmoCollected ? 0 : GetWeaponShopAmmo(weaponType)), true);
						if (player->m_nSelectedWepSlot == player->GetWeaponSlot(WEAPONTYPE_UNARMED))
							player->m_nSelectedWepSlot = player->GetWeaponSlot(weaponType);
					}
					if (MI_PICKUP_SAVEGAME != m_pObject->GetModelIndex())
						DMAudio.PlayFrontEndSound(SOUND_PICKUP_WEAPON, m_pObject->GetModelIndex() - MI_GRENADE);
				}
				result = true;
				Remove();
				break;
			case PICKUP_COLLECTABLE1:
				CWorld::Players[playerId].m_nCollectedPackages++;
				CWorld::Players[playerId].m_nMoney += 100;

				if (CWorld::Players[playerId].m_nCollectedPackages == CWorld::Players[playerId].m_nTotalPackages) {
					printf("All collectables have been picked up\n");
					CGarages::TriggerMessage("CO_ALL", -1, 5000, -1);
					CWorld::Players[CWorld::PlayerInFocus].m_nMoney += 100000;
				} else
					CGarages::TriggerMessage("CO_ONE", CWorld::Players[CWorld::PlayerInFocus].m_nCollectedPackages, 5000, CWorld::Players[CWorld::PlayerInFocus].m_nTotalPackages);

				result = true;
				Remove();
				DMAudio.PlayFrontEndSound(SOUND_PICKUP_HIDDEN_PACKAGE, 0);
				break;
			case PICKUP_MONEY:
				CWorld::Players[playerId].m_nMoney += m_nQuantity;
				sprintf(gString, "$%d", m_nQuantity);
#ifdef MONEY_MESSAGES
				CMoneyMessages::RegisterOne(m_vecPos + CVector(0.0f, 0.0f, 1.0f), gString, 0, 255, 0, 0.5f, 0.5f);
#endif
				result = true;
				Remove();
				DMAudio.PlayFrontEndSound(SOUND_PICKUP_MONEY, 0);
				player->Say(SOUND_PED_MUGGING);
				break;
			case PICKUP_ASSET_REVENUE:
				CWorld::Players[CWorld::PlayerInFocus].m_nMoney += m_fRevenue;
				m_fRevenue = 0.0f;
				DMAudio.PlayFrontEndSound(SOUND_PICKUP_MONEY, 0);
				break;
			case PICKUP_PROPERTY_LOCKED:
				if (!m_bWasControlMessageShown) {
					m_bWasControlMessageShown = true;
					CHud::SetHelpMessage(TheText.Get(m_sTextKey), false);
				}
				break;
			case PICKUP_PROPERTY_FORSALE:
#ifdef AIRPORT_SAFEHOUSE
				if (strncmp(m_sTextKey, "AIRSH_", 6) == 0) {
					ModifyStringLabelForControlSetting(m_sTextKey);
					wchar *pPrompt = TheText.Get(m_sTextKey);
					if (pPrompt && pPrompt[0] != '\0' && strstr(UnicodeToAscii(pPrompt), "missing") == nil) {
						CMessages::InsertNumberInString(pPrompt, m_nQuantity,
							0, 0, 0, 0, 0, gUString);
					} else {
						wchar promptSrc[128];
						AsciiToUnicode("Press the ~h~~k~~PED_ANSWER_PHONE~ ~w~button to purchase Airport Hangar for $~1~", promptSrc);
						CMessages::InsertNumberInString(promptSrc, m_nQuantity,
							0, 0, 0, 0, 0, gUString);
					}
				} else
#endif
				{
					ModifyStringLabelForControlSetting(m_sTextKey);
					CMessages::InsertNumberInString(TheText.Get(m_sTextKey), m_nQuantity,
						0, 0, 0, 0, 0, gUString);
				}
				if (!CHud::IsHelpMessageBeingDisplayed())
					CHud::SetHelpMessage(gUString, false);
				if (CollectPickupBuffer == 0)
					break;
				if (CTheScripts::IsPlayerOnAMission())
					CHud::SetHelpMessage(TheText.Get("PROP_2"), true);
				else {
					int32 &money = CWorld::Players[CWorld::PlayerInFocus].m_nMoney;
					if (money >= 0 && (uint32)money >= m_nQuantity) {
#ifdef AIRPORT_SAFEHOUSE
						if (strncmp(m_sTextKey, "AIRSH_", 6) == 0) {
							CPickup save = *this;
							const int32 genIdx = StageAirportPurchase(save);
							if (genIdx < 0) {
								AirportPurchaseFailed();
								break;
							}
							money -= (int32)m_nQuantity;
							DMAudio.PlayFrontEndSound(SOUND_PICKUP_BONUS, 0);
							wchar *pBig = TheText.Get("PROP_A");
							if (!pBig || pBig[0] == '\0' || strstr(UnicodeToAscii(pBig), "missing") != nil) {
								static wchar s_propAcqFallback[32];
								AsciiToUnicode("PROPERTY ACQUIRED!", s_propAcqFallback);
								pBig = s_propAcqFallback;
							}
							CMessages::AddBigMessage(pBig, 5000, 0);
							CHud::SetHelpMessage(TheText.Get("BUYSAVE"), true);
							CStats::PropertyBudget += (float)m_nQuantity;
#ifdef FORK_VERSIONED_SAVES
							CStats::AddPropertyAsOwned(15);
#else
							CStats::NumPropertyOwned++;
#endif

							GetRidOfObjects();
							*this = save;
							CWorld::Add(m_pObject);
							s_bWaitAirportSaveStepOut = true;
							CTheCarGenerators::CarGeneratorArray[genIdx].SwitchOn();
							CTheCarGenerators::GenerateEvenIfPlayerIsCloseCounter = 4;
							if (!EnsureAirportSafehouseBlip(m_vecPos, true))
								RetryAirportSetup("purchase_blip");
							break;
						}
#endif
						money -= (int32)m_nQuantity;
						CHud::SetHelpMessage(nil, true);
						result = true;
						Remove();
						break;
					}
					CHud::SetHelpMessage(TheText.Get("PROP_1"), true);
				}
				break;
			default:
				break;
			}
		}
	} else {
		switch (m_eType)
		{
		case PICKUP_MINE_INACTIVE:
			if (vehicle != nil && !vehicle->IsSphereTouchingVehicle(m_pObject->GetPosition().x, m_pObject->GetPosition().y, m_pObject->GetPosition().z, 2.0f)) {
				m_eType = PICKUP_MINE_ARMED;
				m_nTimer = CTimer::GetTimeInMilliseconds() + 10000;
			}
			break;
		case PICKUP_NAUTICAL_MINE_INACTIVE:
		{
			if (CWaterLevel::GetWaterLevel(m_pObject->GetPosition().x, m_pObject->GetPosition().y, m_pObject->GetPosition().z + 5.0f, &waterLevel, false))
				m_pObject->GetMatrix().GetPosition().z = waterLevel + 0.6f;

			m_pObject->GetMatrix().UpdateRW();
			m_pObject->UpdateRwFrame();

			bool touched = false;
			for (int32 i = CPools::GetVehiclePool()->GetSize()-1; i >= 0; i--) {
				CVehicle *vehicle = CPools::GetVehiclePool()->GetSlot(i);
				if (vehicle != nil && vehicle->IsSphereTouchingVehicle(m_pObject->GetPosition().x, m_pObject->GetPosition().y, m_pObject->GetPosition().z, 1.5f)) {
					touched = true;
#ifdef FIX_BUGS
					break; // added break here
#endif
				}
			}

			if (!touched) {
				m_eType = PICKUP_NAUTICAL_MINE_ARMED;
				m_nTimer = CTimer::GetTimeInMilliseconds() + 10000;
			}
			break;
		}
		case PICKUP_NAUTICAL_MINE_ARMED:
			if (CWaterLevel::GetWaterLevel(m_pObject->GetPosition().x, m_pObject->GetPosition().y, m_pObject->GetPosition().z + 5.0f, &waterLevel, false))
				m_pObject->GetMatrix().GetPosition().z = waterLevel + 0.6f;

			m_pObject->GetMatrix().UpdateRW();
			m_pObject->UpdateRwFrame();
			// no break here
		case PICKUP_MINE_ARMED:
		{
			bool explode = false;
			if (CTimer::GetTimeInMilliseconds() > m_nTimer)
				explode = true;
#ifdef FIX_BUGS
			else// added else here since vehicle lookup is useless
#endif
			{
				for (int32 i = CPools::GetVehiclePool()->GetSize()-1; i >= 0; i--) {
					CVehicle *vehicle = CPools::GetVehiclePool()->GetSlot(i);
					if (vehicle != nil && vehicle->IsSphereTouchingVehicle(m_pObject->GetPosition().x, m_pObject->GetPosition().y, m_pObject->GetPosition().z, 1.5f)) {
						explode = true;
#ifdef FIX_BUGS
						break; // added break here
#endif
					}
				}
			}
			if (explode) {
				CExplosion::AddExplosion(nil, nil, EXPLOSION_MINE, m_pObject->GetPosition(), 0);
				Remove();
			}
			break;
		}
		case PICKUP_FLOATINGPACKAGE:
			m_pObject->m_vecMoveSpeed.z -= 0.01f * CTimer::GetTimeStep();
			m_pObject->GetMatrix().GetPosition() += m_pObject->GetMoveSpeed() * CTimer::GetTimeStep();

			m_pObject->GetMatrix().UpdateRW();
			m_pObject->UpdateRwFrame();
			if (CWaterLevel::GetWaterLevel(m_pObject->GetPosition().x, m_pObject->GetPosition().y, m_pObject->GetPosition().z + 5.0f, &waterLevel, false) && waterLevel >= m_pObject->GetPosition().z)
				m_eType = PICKUP_FLOATINGPACKAGE_FLOATING;
			break;
		case PICKUP_FLOATINGPACKAGE_FLOATING:
			if (CWaterLevel::GetWaterLevel(m_pObject->GetPosition().x, m_pObject->GetPosition().y, m_pObject->GetPosition().z + 5.0f, &waterLevel, false))
				m_pObject->GetMatrix().GetPosition().z = waterLevel;

			m_pObject->GetMatrix().UpdateRW();
			m_pObject->UpdateRwFrame();
			if (vehicle != nil && vehicle->IsSphereTouchingVehicle(m_pObject->GetPosition().x, m_pObject->GetPosition().y, m_pObject->GetPosition().z, 2.0f)) {
				Remove();
				result = true;
				DMAudio.PlayFrontEndSound(SOUND_PICKUP_FLOAT_PACKAGE, 0);
			}
			break;
		default: break;
		}
	}

	if (!m_bRemoved && (m_eType == PICKUP_ONCE_TIMEOUT || m_eType == PICKUP_ONCE_TIMEOUT_SLOW || m_eType == PICKUP_MONEY) && CTimer::GetTimeInMilliseconds() > m_nTimer)
		Remove();
	
	return result;
}

void
CPickup::ProcessGunShot(CVector *vec1, CVector *vec2)
{
	CColLine line(*vec1, *vec2);
	if (m_pObject) {
		CColSphere sphere;
		sphere.radius = 4.0f;
		sphere.center = m_pObject->GetPosition();
		if (CCollision::TestLineSphere(line, sphere)) {
			CExplosion::AddExplosion(nil, nil, EXPLOSION_MINE, m_pObject->GetPosition(), 0);
			CWorld::Remove(m_pObject);
			delete m_pObject;
			m_pObject = nil;
			m_bRemoved = true;
			m_eType = PICKUP_NONE;
		}
	}
}

void
CPickup::GetRidOfObjects()
{
	if (m_pObject) {
		CWorld::Remove(m_pObject);
		delete m_pObject;
		m_pObject = nil;
	}
	if (m_pExtraObject) {
		CWorld::Remove(m_pExtraObject);
		delete m_pExtraObject;
		m_pExtraObject = nil;
	}
}

void
CPickups::Init(void)
{
	NumMessages = 0;
	for (int i = 0; i < NUMPICKUPS; i++) {
		aPickUps[i].m_eType = PICKUP_NONE;
		aPickUps[i].m_nIndex = 1;
		aPickUps[i].m_bRemoved = false;
		aPickUps[i].m_eModelIndex = 0;
		aPickUps[i].m_vecPos = CVector(0, 0, 0);
		aPickUps[i].m_pObject = nil;
		aPickUps[i].m_pExtraObject = nil;
	}

	for (int i = 0; i < NUMCOLLECTEDPICKUPS; i++)
		aPickUpsCollected[i] = 0;

	CollectedPickUpIndex = 0;
#ifdef AIRPORT_SAFEHOUSE
	ResetAirportRuntime();
	s_hangarSelectedModel = MI_F18;
	s_hangarUnlockedMask = 0;
#endif
}

bool
CPickups::TestForPickupsInBubble(CVector pos, float range)
{
	for (int i = 0; i < NUMPICKUPS; i++) {
		if ((aPickUps[i].m_vecPos - pos).Magnitude() < range)
			return true;
	}
	return false;
}

bool
CPickups::TryToMerge_WeaponType(CVector pos, eWeaponType weapon, uint8 type, uint32 quantity, bool unused) {
	for (int i = 0; i < NUMPICKUPS; i++) {
		if (aPickUps[i].m_eType == type && aPickUps[i].m_eModelIndex == ModelForWeapon(weapon))
			if ((aPickUps[i].m_vecPos - pos).Magnitude() < 7.5f) {
				aPickUps[i].m_nQuantity += quantity;
				return true;
			}
	}
	return false;
}

bool
CPickups::IsPickUpPickedUp(int32 pickupId)
{
	for (int i = 0; i < NUMCOLLECTEDPICKUPS; i++) {
		if (pickupId == aPickUpsCollected[i]) {
			aPickUpsCollected[i] = 0;
			return true;
		}
	}
	return false;
}

void
CPickups::PassTime(uint32 time)
{
	for (int i = 0; i < NUMPICKUPS; i++) {
		if (aPickUps[i].m_eType != PICKUP_NONE && aPickUps[i].m_eType != PICKUP_ASSET_REVENUE) {
			if (aPickUps[i].m_nTimer <= time)
				aPickUps[i].m_nTimer = 0;
			else
				aPickUps[i].m_nTimer -= time;
		}
	}
}

int32
CPickups::GetActualPickupIndex(int32 index)
{
	if (index == -1) return -1;

	// doesn't look nice
	if ((uint16)((index & 0xFFFF0000) >> 16) != aPickUps[(uint16)index].m_nIndex) return -1;
	return (uint16)index;
}

bool
CPickups::GivePlayerGoodiesWithPickUpMI(int16 modelIndex, int playerIndex)
{
	CPlayerPed *player;

	if (playerIndex <= 0) player = CWorld::Players[CWorld::PlayerInFocus].m_pPed;
	else player = CWorld::Players[playerIndex].m_pPed;

	if (modelIndex == MI_PICKUP_ADRENALINE) {
		CPlayerInfo::RefillSlowMoFromPickup();
		player->m_fCurrentStamina = player->m_fMaxStamina;
		DMAudio.PlayFrontEndSound(SOUND_PICKUP_ADRENALINE, 0);
		return true;
	} else if (modelIndex == MI_PICKUP_BODYARMOUR) {
		player->m_fArmour = CWorld::Players[playerIndex].m_nMaxArmour;
		DMAudio.PlayFrontEndSound(SOUND_PICKUP_ARMOUR, 0);
		return true;
	} else if (modelIndex == MI_PICKUP_INFO) {
		DMAudio.PlayFrontEndSound(SOUND_PICKUP_BONUS, 0);
		return true;
	} else if (modelIndex == MI_PICKUP_HEALTH) {
		player->m_fHealth = CWorld::Players[playerIndex].m_nMaxHealth;
		DMAudio.PlayFrontEndSound(SOUND_PICKUP_HEALTH, 0);
		return true;
	} else if (modelIndex == MI_PICKUP_BONUS) {
		DMAudio.PlayFrontEndSound(SOUND_PICKUP_BONUS, 0);
		return true;
	} else if (modelIndex == MI_PICKUP_BRIBE) {
		int32 level = Max(FindPlayerPed()->m_pWanted->GetWantedLevel() - 1, 0);
		player->SetWantedLevel(level);
		DMAudio.PlayFrontEndSound(SOUND_PICKUP_BONUS, 0);
		return true;
	} else if (modelIndex == MI_PICKUP_KILLFRENZY) {
		DMAudio.PlayFrontEndSound(SOUND_PICKUP_BONUS, 0);
		return true;
	}
	return false;
}

void
CPickups::RemovePickUp(int32 pickupIndex)
{
	int32 index = GetActualPickupIndex(pickupIndex);
	if (index == -1) return;

	if (aPickUps[index].m_pObject) {
		CWorld::Remove(aPickUps[index].m_pObject);
		delete aPickUps[index].m_pObject;
		aPickUps[index].m_pObject = nil;
	}
	if (aPickUps[index].m_pExtraObject) {
		CWorld::Remove(aPickUps[index].m_pExtraObject);
		delete aPickUps[index].m_pExtraObject;
		aPickUps[index].m_pExtraObject = nil;
	}
	aPickUps[index].m_eType = PICKUP_NONE;
	aPickUps[index].m_bRemoved = true;
}

int32
CPickups::GenerateNewOne(CVector pos, uint32 modelIndex, uint8 type, uint32 quantity, uint32 rate, bool highPriority, char* pText)
{
	if (IsExtendedWeaponModel(modelIndex) && !CWeaponInfo::IsExtendedModelAvailable(modelIndex))
		return -1;

	bool bFreeFound = false;
	int32 slot = 0;

	if (type == PICKUP_FLOATINGPACKAGE || type == PICKUP_NAUTICAL_MINE_INACTIVE || highPriority) {
		for (slot = NUMPICKUPS-1; slot >= 0; slot--) {
			if (aPickUps[slot].m_eType == PICKUP_NONE) {
				bFreeFound = true;
				break;
			}
		}
	}
	if (!bFreeFound) {
		for (slot = 0; slot < NUMGENERALPICKUPS; slot++) {
			if (aPickUps[slot].m_eType == PICKUP_NONE) {
				bFreeFound = true;
				break;
			}
		}
	}

	if (!bFreeFound) {
		for (slot = 0; slot < NUMGENERALPICKUPS; slot++) {
			if (aPickUps[slot].m_eType == PICKUP_MONEY) break;
		}

		if (slot >= NUMGENERALPICKUPS) {
			for (slot = 0; slot < NUMGENERALPICKUPS; slot++) {
				if (aPickUps[slot].m_eType == PICKUP_ONCE_TIMEOUT || aPickUps[slot].m_eType == PICKUP_ONCE_TIMEOUT_SLOW) break;
			}

			if (slot >= NUMGENERALPICKUPS) return -1;
			aPickUps[slot].GetRidOfObjects();
		}
	}

	if (slot >= NUMPICKUPS) return -1;

	aPickUps[slot].m_eType = type;
	aPickUps[slot].m_bRemoved = false;
	aPickUps[slot].m_nQuantity = quantity;
	aPickUps[slot].m_nMoneySpeed = rate;
	aPickUps[slot].m_fRevenue = 0.0f;
	aPickUps[slot].m_nTimer = CTimer::GetTimeInMilliseconds();
	aPickUps[slot].m_bWasAmmoCollected = highPriority;
	aPickUps[slot].m_bWasControlMessageShown = false;
	if (type == PICKUP_ONCE_TIMEOUT)
		aPickUps[slot].m_nTimer = CTimer::GetTimeInMilliseconds() + 20000;
	else if (type == PICKUP_ONCE_TIMEOUT_SLOW)
		aPickUps[slot].m_nTimer = CTimer::GetTimeInMilliseconds() + 120000;
	else if (type == PICKUP_MONEY)
		aPickUps[slot].m_nTimer = CTimer::GetTimeInMilliseconds() + 30000;
	else if (type == PICKUP_MINE_INACTIVE || type == PICKUP_MINE_ARMED) {
		aPickUps[slot].m_eType = PICKUP_MINE_INACTIVE;
		aPickUps[slot].m_nTimer = CTimer::GetTimeInMilliseconds() + 1500;
	} else if (type == PICKUP_NAUTICAL_MINE_INACTIVE || type == PICKUP_NAUTICAL_MINE_ARMED) {
		aPickUps[slot].m_eType = PICKUP_NAUTICAL_MINE_INACTIVE;
		aPickUps[slot].m_nTimer = CTimer::GetTimeInMilliseconds() + 1500;
	}
	aPickUps[slot].m_eModelIndex = modelIndex;
	if (pText)
		strncpy(aPickUps[slot].m_sTextKey, pText, 8);
	else
		aPickUps[slot].m_sTextKey[0] = '\0';

	aPickUps[slot].m_vecPos = pos;
	aPickUps[slot].m_pObject = aPickUps[slot].GiveUsAPickUpObject(&aPickUps[slot].m_pObject, &aPickUps[slot].m_pExtraObject, -1, -1);
	if (aPickUps[slot].m_pObject)
		CWorld::Add(aPickUps[slot].m_pObject);
	if (aPickUps[slot].m_pExtraObject)
		CWorld::Add(aPickUps[slot].m_pExtraObject);
	return GetNewUniquePickupIndex(slot);
}

int32
CPickups::GenerateNewOne_WeaponType(CVector pos, eWeaponType weaponType, uint8 type, uint32 quantity)
{
	return GenerateNewOne(pos, ModelForWeapon(weaponType), type, quantity);
}

int32
CPickups::GetNewUniquePickupIndex(int32 slot)
{
	if (aPickUps[slot].m_nIndex >= 0xFFFE)
		aPickUps[slot].m_nIndex = 1;
	else
		aPickUps[slot].m_nIndex++;
	return slot | (aPickUps[slot].m_nIndex << 16);
}

int32
CPickups::ModelForWeapon(eWeaponType weaponType)
{
	return CWeaponInfo::GetWeaponInfo(weaponType)->m_nModelId;
}

eWeaponType
CPickups::WeaponForModel(int32 model)
{
	if (model == MI_PICKUP_BODYARMOUR) return WEAPONTYPE_ARMOUR;
	if (model == MI_PICKUP_HEALTH) return WEAPONTYPE_HEALTH;
	if (model == MI_PICKUP_ADRENALINE) return WEAPONTYPE_ARMOUR;
	if (model == -1) return WEAPONTYPE_UNARMED;
	return ((CWeaponModelInfo*)CModelInfo::GetModelInfo(model))->GetWeaponInfo();
}

void
CPickups::AddToCollectedPickupsArray(int32 index)
{
	aPickUpsCollected[CollectedPickUpIndex++] = index | (aPickUps[index].m_nIndex << 16);
	if (CollectedPickUpIndex >= NUMCOLLECTEDPICKUPS)
		CollectedPickUpIndex = 0;
}

static void
EnsurePhilShopStock()
{
	CPlayerPed *player = FindPlayerPed();
	if (!player || CGame::IsInInterior() || CReplay::IsPlayingBack() ||
		Distance2D(player->GetPosition(), PhilM249Spots[0]) > 35.0f)
		return;

	uint32 seenOriginals = 0;
	uint32 existingOriginals = 0;
	bool hasM249 = false;
	bool occupied[ARRAY_SIZE(PhilM249Spots)] = {};
	int32 freeSlots = 0;
	for (int32 i = 0; i < NUMPICKUPS; ++i) {
		const CPickup &pickup = CPickups::aPickUps[i];
		const bool isShop = pickup.m_eType == PICKUP_IN_SHOP || pickup.m_eType == PICKUP_IN_SHOP_OUT_OF_STOCK;
		const bool isRetired = pickup.m_eType == PICKUP_NONE && pickup.m_bRemoved;
		if (isShop || isRetired) {
			const int32 item = FindPhilOriginalStockIndex(pickup);
			if (item >= 0) {
				seenOriginals |= 1u << item;
				if (isShop)
					existingOriginals |= 1u << item;
			}
		}
		if (pickup.m_eType == PICKUP_NONE) {
			freeSlots += i < NUMGENERALPICKUPS;
			continue;
		}
		hasM249 |= IsPhilM249ShopPickup(pickup);
		for (int32 j = 0; j < ARRAY_SIZE(PhilM249Spots); ++j) {
			if (Abs(pickup.m_vecPos.z - PhilM249Spots[j].z) < 1.6f &&
				Distance2D(pickup.m_vecPos, PhilM249Spots[j]) < 1.65f)
				occupied[j] = true;
		}
	}

	// Old purchases retired their pickup slots. Recover them only if the saved
	// M249 or distinct PHIL2 records establish that the shop already opened.
	if (!hasM249 && (seenOriginals & (seenOriginals - 1)) == 0)
		return;

	for (int32 i = 0; i < ARRAY_SIZE(PhilOriginalStock) && freeSlots > 0; ++i) {
		const auto &item = PhilOriginalStock[i];
		if (!(existingOriginals & (1u << i)) && Distance2D(player->GetPosition(), item.pos) > 3.0f) {
			if (CPickups::GenerateNewOne(item.pos, item.model, PICKUP_IN_SHOP, 0) != -1)
				--freeSlots;
		}
	}

	if (hasM249 || freeSlots == 0 || !CWeaponInfo::IsExtendedModelAvailable(MI_M249))
		return;
	// Publish the record before its model streams in, like the original stock.
	for (int32 i = 0; i < ARRAY_SIZE(PhilM249Spots); ++i) {
		if (occupied[i])
			continue;
		if (!CStreaming::HasModelLoaded(MI_M249))
			CStreaming::RequestModel(MI_M249, STREAMFLAGS_PRIORITY);
		CPickups::GenerateNewOne(PhilM249Spots[i], MI_M249, PICKUP_IN_SHOP, 0);
		return;
	}
}

void
CPickups::Update()
{
#ifdef FIX_BUGS // RIP speedrunning (solution from SA)
	if (CReplay::IsPlayingBack())
		return;
#endif
#ifdef AIRPORT_SAFEHOUSE
	if (!FindPlayerPed()) {
		if (IsAirportHangarMenuActive())
			ResetHangarUI();
		return;
	}
	// A temporary loss of the player can outlive the UI. Never restore over a new controller.
	if (!IsAirportHangarMenuActive() && OwnsHangarCamera())
		CloseAirportHangarMenu();
#endif
	if ((CTimer::GetFrameCounter() & 15u) == 0)
		EnsurePhilShopStock();
#ifdef AIRPORT_SAFEHOUSE
	if (!s_bAirportEnsuredThisSession &&
	    (!s_bAirportRetryPending || (int32)(CTimer::GetTimeInMilliseconds() - s_airportRetryMs) >= 0))
		EnsureAirportSafehouse();
#endif
#ifdef CAMERA_PICKUP
	if ( bPickUpcamActivated ) // taken from PS2
	{
		float dist = Distance2D(StaticCamCoors, FindPlayerCoors());
		float mult;
		if ( dist < 10.0f )
			mult = 1.0f - (dist / 10.0f );
		else
			mult = 0.0f;

		CVector pos = StaticCamCoors;
		pos.z += (pPlayerVehicle->GetColModel()->boundingBox.GetSize().z + 2.0f) * mult;

		if ( (CTimer::GetTimeInMilliseconds() - StaticCamStartTime) > 750 )
		{
			TheCamera.SetCamPositionForFixedMode(pos, CVector(0.0f, 0.0f, 0.0f));
			TheCamera.TakeControl(FindPlayerVehicle(), CCam::MODE_FIXED, JUMP_CUT, CAMCONTROL_SCRIPT);
		}

		if ( FindPlayerVehicle() != pPlayerVehicle || Distance(StaticCamCoors, FindPlayerCoors()) > 40.0f
			|| ((CTimer::GetTimeInMilliseconds() - StaticCamStartTime) > 60000) )
		{
			TheCamera.RestoreWithJumpCut();
			bPickUpcamActivated = false;
		}
	}
#endif
	if (CPad::GetPad(0)->CollectPickupJustDown())
		CollectPickupBuffer = 6;
	else
		CollectPickupBuffer = Max(0, CollectPickupBuffer - 1);

	if (PlayerOnWeaponPickup)
		PlayerOnWeaponPickup = Max(0, PlayerOnWeaponPickup - 1);

#define PICKUPS_FRAME_SPAN (6)
#ifdef FIX_BUGS
	for (uint32 i = NUMGENERALPICKUPS * (CTimer::GetFrameCounter() % PICKUPS_FRAME_SPAN) / PICKUPS_FRAME_SPAN; i < NUMGENERALPICKUPS * (CTimer::GetFrameCounter() % PICKUPS_FRAME_SPAN + 1) / PICKUPS_FRAME_SPAN; i++) {
#else // BUG: this code can only reach 318 out of 320 pickups
	for (uint32 i = NUMGENERALPICKUPS / PICKUPS_FRAME_SPAN * (CTimer::GetFrameCounter() % PICKUPS_FRAME_SPAN); i < NUMGENERALPICKUPS / PICKUPS_FRAME_SPAN * (CTimer::GetFrameCounter() % PICKUPS_FRAME_SPAN + 1); i++) {
#endif
		if (aPickUps[i].m_eType != PICKUP_NONE && aPickUps[i].Update(FindPlayerPed(), FindPlayerVehicle(), CWorld::PlayerInFocus))
			AddToCollectedPickupsArray(i);
	}
#undef PICKUPS_FRAME_SPAN
	for (uint32 i = NUMGENERALPICKUPS; i < NUMPICKUPS; i++) {
		if (aPickUps[i].m_eType != PICKUP_NONE && aPickUps[i].Update(FindPlayerPed(), FindPlayerVehicle(), CWorld::PlayerInFocus))
			AddToCollectedPickupsArray(i);
	}
#ifdef AIRPORT_SAFEHOUSE
	if (s_bWaitAirportSaveStepOut && !FrontEndMenuManager.m_bMenuActive && !FrontEndMenuManager.m_bActivateSaveMenu) {
		CPlayerPed *pPed = FindPlayerPed();
		if (pPed) {
			float dx = pPed->GetPosition().x - AIRPORT_SAFEHOUSE_POS.x;
			float dy = pPed->GetPosition().y - AIRPORT_SAFEHOUSE_POS.y;
			if (dx * dx + dy * dy > 2.2f * 2.2f)
				s_bWaitAirportSaveStepOut = false;
		}
	}

	// Hangar aircraft selector circle + menu state machine (unlocked after buying safehouse)
	if (IsAirportSafehouseOwned()) {
		CPlayerPed *pPed = FindPlayerPed();
		CPad *pad = CPad::GetPad(0);
		const bool bFrontendBusy = FrontEndMenuManager.m_bMenuActive || FrontEndMenuManager.m_bActivateSaveMenu;
		const bool bSuppressFrontendEdge = s_bWasFrontendBusyForHangar;
		s_bWasFrontendBusyForHangar = bFrontendBusy;
		const bool cutscene = CCutsceneMgr::IsCutsceneProcessing() || CCutsceneMgr::IsRunning() ||
			CWorld::bProcessCutsceneOnly || TheCamera.m_WideScreenOn;

		if (IsAirportHangarMenuActive() &&
		    (!OwnsHangarCamera() || pad->DisablePlayerControls != PLAYERCONTROL_HANGAR || cutscene ||
		     !pPed || pPed->bInVehicle || pPed->DyingOrDead() || pPed->GetPedState() == PED_ARRESTED || CTheScripts::IsPlayerOnAMission() ||
		     CWorld::Players[CWorld::PlayerInFocus].IsPlayerInRemoteMode())) {
			CloseAirportHangarMenu();
		} else if (s_bHangarShowcaseHold && !bFrontendBusy) {
			// Post-confirm 0.9s showcase hold on newly spawned aircraft (any key skips early)
			bool bSkip = !bSuppressFrontendEdge && (
			             pad->GetEnterJustDown() || pad->GetBackspaceJustDown() ||
			             pad->GetCharJustDown('F') || pad->GetCharJustDown('f') ||
			             pad->GetCharJustDown('W') || pad->GetCharJustDown('w') ||
			             pad->GetCharJustDown('S') || pad->GetCharJustDown('s') ||
			             pad->GetRightMouseJustDown() || pad->GetCrossJustDown() || pad->GetTriangleJustDown());
			if (bSkip || (int32)(CTimer::GetTimeInMilliseconds() - s_hangarShowcaseEndMs) >= 0)
				CloseAirportHangarMenu();
		} else if (s_bHangarMenuActive && !bFrontendBusy) {
			if (pPed) {
				pPed->SetMoveSpeed(0.0f, 0.0f, 0.0f);
				pPed->SetTurnSpeed(0.0f, 0.0f, 0.0f);
			}

			if (!bSuppressFrontendEdge) {
				const bool bUp = pad->GetCharJustDown('W') || pad->GetCharJustDown('w') ||
				                 pad->GetUpJustDown() || pad->GetDPadUpJustDown() || pad->GetMouseWheelUpJustDown();
				const bool bDown = pad->GetCharJustDown('S') || pad->GetCharJustDown('s') ||
				                   pad->GetDownJustDown() || pad->GetDPadDownJustDown() || pad->GetMouseWheelDownJustDown();
				const bool bConfirm = pad->GetEnterJustDown() || pad->GetCrossJustDown();
				const bool bCancel = pad->GetBackspaceJustDown() || pad->GetCharJustDown('F') || pad->GetCharJustDown('f') ||
				                     pad->GetRightMouseJustDown() || pad->GetTriangleJustDown();

				if (bUp && NUM_HANGAR_AIRCRAFT > 1) {
					s_hangarMenuCursor = (s_hangarMenuCursor - 1 + NUM_HANGAR_AIRCRAFT) % NUM_HANGAR_AIRCRAFT;
					DMAudio.PlayFrontEndSound(SOUND_FRONTEND_HIGHLIGHT_OPTION, 0);
				} else if (bDown && NUM_HANGAR_AIRCRAFT > 1) {
					s_hangarMenuCursor = (s_hangarMenuCursor + 1) % NUM_HANGAR_AIRCRAFT;
					DMAudio.PlayFrontEndSound(SOUND_FRONTEND_HIGHLIGHT_OPTION, 0);
				} else if (bConfirm) {
					if (IsHangarEntryUnlocked(s_hangarMenuCursor) &&
					    SetSelectedHangarAircraft(s_aHangarAircraft[s_hangarMenuCursor].modelId, true)) {
						DMAudio.PlayFrontEndSound(SOUND_FRONTEND_ENTER_OR_ADJUST, 0);

						// Close UI immediately, hold camera 900ms on the freshly spawned aircraft inside the bay
						s_bHangarMenuActive = false;
						s_bHangarShowcaseHold = true;
						s_hangarShowcaseEndMs = CTimer::GetTimeInMilliseconds() + 900;
					} else {
						DMAudio.PlayFrontEndSound(SOUND_FRONTEND_FAIL, 0);
					}
				} else if (bCancel) {
					DMAudio.PlayFrontEndSound(SOUND_FRONTEND_BACK, 0);
					CloseAirportHangarMenu();
				}
			}
		} else if (!bFrontendBusy && !cutscene && !CTheScripts::IsPlayerOnAMission()) {
			// Render vanilla Vice City pulsing pink mission cylinder when menu is closed
			CVector markerPos = GetHangarMarkerPos();
			C3dMarkers::PlaceMarkerSet(
				AIRPORT_HANGAR_MARKER_ID, MARKERTYPE_CYLINDER, markerPos, 1.5f,
				SPHERE_MARKER_R, SPHERE_MARKER_G, SPHERE_MARKER_B, SPHERE_MARKER_A,
				SPHERE_MARKER_PULSE_PERIOD, SPHERE_MARKER_PULSE_FRACTION, 0);

			if (pPed && !pPed->bInVehicle && !pPed->DyingOrDead() && pPed->GetPedState() != PED_ARRESTED &&
			    !CWorld::Players[CWorld::PlayerInFocus].IsPlayerInRemoteMode()) {
				float dx = pPed->GetPosition().x - markerPos.x;
				float dy = pPed->GetPosition().y - markerPos.y;
				float dz = Abs(pPed->GetPosition().z - markerPos.z);
				float distSq = dx * dx + dy * dy;

				if (s_bWaitHangarMenuStepOut) {
					if (distSq > 2.35f * 2.35f)
						s_bWaitHangarMenuStepOut = false;
				} else if (distSq < 1.65f * 1.65f && dz < 3.0f && !pad->ArePlayerControlsDisabled() &&
				           TheCamera.WhoIsInControlOfTheCamera == CAMCONTROL_GAME && TheCamera.m_bLookingAtPlayer) {
					s_bWaitHangarMenuStepOut = true;
					s_bHangarMenuActive = true;
					s_bHangarShowcaseHold = false;

					int32 curIdx = FindHangarAircraftIndex(GetValidSelectedHangarModel());
					s_hangarMenuCursor = (curIdx >= 0) ? curIdx : 0;

					pPed->SetMoveSpeed(0.0f, 0.0f, 0.0f);
					pPed->SetTurnSpeed(0.0f, 0.0f, 0.0f);
					pad->SetDisablePlayerControls(PLAYERCONTROL_HANGAR);
					CHud::SetHelpMessage(nil, true);
					ActivateHangarShowcaseCamera();
					DMAudio.PlayFrontEndSound(SOUND_FRONTEND_MENU_STARTING, 0);
				}
			}
		}
	} else if (IsAirportHangarMenuActive())
		CloseAirportHangarMenu();
#endif
}

CPickup*
CPickups::FindPickUpForThisObject(CEntity *object)
{
	for (uint32 i = 0; i < NUMPICKUPS; i++) {
		if (aPickUps[i].m_eType != PICKUP_NONE && (aPickUps[i].m_pObject == object || aPickUps[i].m_pExtraObject == object)) {
			return &aPickUps[i];
		}
	}
	return &aPickUps[0];
}

void
CPickups::DoPickUpEffects(CEntity *entity)
{
	CPickup *pickup = FindPickUpForThisObject(entity);

	if (entity->GetModelIndex() == MI_PICKUP_KILLFRENZY)
		entity->bDoNotRender = CTheScripts::IsPlayerOnAMission() || CDarkel::FrenzyOnGoing() || !CGame::nastyGame;

	if (!entity->bDoNotRender) {
		float modifiedSin = 0.3f * (Sin((float)((CTimer::GetTimeInMilliseconds() + (uintptr)entity) & 0x7FF) * DEGTORAD(360.0f / 0x800)) + 1.0f);

#ifdef FIX_BUGS
		int16 colorId = 0;
#else
		int16 colorId;
#endif
		bool doInnerGlow = false;
		bool doOuterGlow = true;

		if (entity->GetModelIndex() == MI_PICKUP_ADRENALINE || entity->GetModelIndex() == MI_PICKUP_CAMERA) {
			colorId = WEAPONTYPE_TOTALWEAPONS;
			doInnerGlow = true;
			doOuterGlow = false;
		} else if (entity->GetModelIndex() == MI_PICKUP_BODYARMOUR) {
			colorId = WEAPONTYPE_ARMOUR;
		} else if (entity->GetModelIndex() == MI_PICKUP_BRIBE) {
			doInnerGlow = true;
			doOuterGlow = false;
		} else if (entity->GetModelIndex() == MI_PICKUP_INFO || entity->GetModelIndex() == MI_PICKUP_KILLFRENZY) {
			doInnerGlow = true;
			doOuterGlow = false;
		} else if (entity->GetModelIndex() == MI_PICKUP_HEALTH || entity->GetModelIndex() == MI_PICKUP_BONUS) {
			colorId = WEAPONTYPE_HEALTH;
			doInnerGlow = true;
			doOuterGlow = false;
		} else if (entity->GetModelIndex() == MI_PICKUP_PROPERTY) {
			doInnerGlow = true;
			doOuterGlow = false;
		} else if (entity->GetModelIndex() == MI_PICKUP_PROPERTY_FORSALE) {
			doInnerGlow = true;
			doOuterGlow = false;
		} else if (entity->GetModelIndex() == MI_PICKUP_REVENUE) {
			doInnerGlow = true;
			doOuterGlow = false;
		} else if (entity->GetModelIndex() == MI_PICKUP_SAVEGAME) {
			doInnerGlow = true;
			doOuterGlow = false;
		} else if (entity->GetModelIndex() == MI_PICKUP_CLOTHES) {
			colorId = WEAPONTYPE_TOTALWEAPONS;
			doOuterGlow = false;
			doInnerGlow = true;
		} else
			colorId = WeaponForModel(entity->GetModelIndex());

		const PickupColor &color = GetPickupColor(colorId);
		const CVector& pos = pickup->m_vecPos;
		if (doOuterGlow) {
			bool corona1 = false;
			bool corona2 = false;
			int timerVal = (CTimer::GetTimeInMilliseconds() >> 9) & 7;

			if (timerVal < 3)
				corona1 = false;
			else if (timerVal == 3)
				corona1 = (CGeneral::GetRandomNumber() & 3) != 0;
			else
				corona1 = true;

			timerVal = (timerVal - 1) & 7;
			if (timerVal < 3)
				corona2 = false;
			else if (timerVal == 3)
				corona2 = (CGeneral::GetRandomNumber() & 3) != 0;
			else
				corona2 = true;

			if (((CObject*)entity)->bAmmoCollected) {
				corona2 = false;
				corona1 = false;
			}

			if (corona1) {
				CCoronas::RegisterCorona((uintptr)entity,
					color.r * 0.45f, color.g * 0.45f, color.b * 0.45f,
					255, pos, 0.76f, 65.0f,
					CCoronas::TYPE_RING, CCoronas::FLARE_NONE, CCoronas::REFLECTION_OFF, CCoronas::LOSCHECK_OFF, CCoronas::STREAK_OFF,
					0.0f, false, -0.4f);
				CShadows::StoreStaticShadow((uintptr)entity,
					SHADOWTYPE_ADDITIVE, gpShadowExplosionTex, &pos, 2.0f, 0.0f, 0.0f, -2.0f, 0,
					color.r * 0.3f, color.g * 0.3f, color.b * 0.3f,
					4.0f, 1.0f, 40.0f, false, 0.0f);
				float radius = (CGeneral::GetRandomNumber() & 0xF) * 0.1f + 3.0f;
				CPointLights::AddLight(CPointLights::LIGHT_POINT, pos, CVector(0.0f, 0.0f, 0.0f), radius, color.r / 256.0f, color.g / 256.0f, color.b / 256.0f, CPointLights::FOG_NONE, true);
			} else
				CCoronas::RegisterCorona((uintptr)entity, 0, 0, 0, 255, pos, 0.57f, 65.0f, CCoronas::TYPE_RING, CCoronas::FLARE_NONE, CCoronas::REFLECTION_OFF, CCoronas::LOSCHECK_OFF, CCoronas::STREAK_OFF, 0.0f);

			if (corona2) {
				CCoronas::RegisterCorona(
					(uintptr)entity + 1,
					color.r * 0.55f, color.g * 0.55f, color.b * 0.55f,
					255,
					pos,
					0.6f,
					65.0f,
					CCoronas::TYPE_RING, CCoronas::FLARE_NONE, CCoronas::REFLECTION_OFF, CCoronas::LOSCHECK_OFF, CCoronas::STREAK_OFF,
					0.0f, false, -0.4f);
				if (!corona1)
					CShadows::StoreStaticShadow((uintptr)entity, SHADOWTYPE_ADDITIVE, gpShadowExplosionTex, &pos, 2.0f, 0.0f, 0.0f, -2.0f, 0,
						color.r * 0.25f, color.g * 0.25f, color.b * 0.25f,
						4.0f, 1.0f, 40.0f, false, 0.0f);
			} else
				CCoronas::RegisterCorona((uintptr)entity + 1, 0, 0, 0, 255, pos, 0.45f, 65.0f, CCoronas::TYPE_RING, CCoronas::FLARE_NONE, CCoronas::REFLECTION_OFF, CCoronas::LOSCHECK_OFF, CCoronas::STREAK_OFF, 0.0f);
		}

		CObject *object = (CObject*)entity;
		if (object->bPickupObjWithMessage || object->bOutOfStock || object->m_nBonusValue || object->m_nCostValue) {
			
			float dist = Distance2D(pos, TheCamera.GetPosition());
			const float MAXDIST = 14.0f;

			if (dist < MAXDIST && NumMessages < NUMPICKUPMESSAGES) {
				RwV3d vecOut;
				float fDistX, fDistY;
				if (CSprite::CalcScreenCoors(entity->GetPosition() + CVector(0.0f, 0.0f, 0.7f), &vecOut, &fDistX, &fDistY, true)) {
					aMessages[NumMessages].m_pos.x = vecOut.x;
					aMessages[NumMessages].m_pos.y = vecOut.y;
					aMessages[NumMessages].m_dist.x = fDistX;
					aMessages[NumMessages].m_dist.y = fDistY;
					aMessages[NumMessages].m_weaponType = WeaponForModel(entity->GetModelIndex());
					aMessages[NumMessages].m_color.red = color.r;
					aMessages[NumMessages].m_color.green = color.g;
					aMessages[NumMessages].m_color.blue = color.b;
					aMessages[NumMessages].m_color.alpha = (1.0f - dist / MAXDIST) * 128.0f;
					aMessages[NumMessages].m_bOutOfStock = object->bOutOfStock;
					aMessages[NumMessages].m_quantity = object->m_nBonusValue;
					aMessages[NumMessages].money = object->m_nCostValue;
					NumMessages++;
				}
			}
		}

		uint32 model = entity->GetModelIndex();
		CColModel *colModel = entity->GetColModel();
		CVector colLength = colModel->boundingBox.max - colModel->boundingBox.min;
		float maxDimension = Max(colLength.x, Max(colLength.y, colLength.z));

		float scale = (Max(1.f, 1.2f / maxDimension) - 1.0f) * 0.6f + 1.0f;
		if (model == MI_MINIGUN || model == MI_MINIGUN2)
			scale = 1.2f;

		float angle = (float)(CTimer::GetTimeInMilliseconds() & 0x7FF) * DEGTORAD(360.0f / 0x800);
		float c = Cos(angle) * scale;
		float s = Sin(angle) * scale;

		// we know from SA they were setting each field manually like this
		entity->GetMatrix().rx = c;
		entity->GetMatrix().ry = s;
		entity->GetMatrix().rz = 0.0f;
		entity->GetMatrix().fx = -s;
		entity->GetMatrix().fy = c;
		entity->GetMatrix().fz = 0.0f;
		entity->GetMatrix().ux = 0.0f;
		entity->GetMatrix().uy = 0.0f;
		entity->GetMatrix().uz = scale;

		if (entity->GetModelIndex() == MI_MINIGUN2) {
			CMatrix matrix1;
			CMatrix matrix2; // unused
			entity->SetPosition(pickup->m_vecPos);
			matrix1.SetRotateX(0.0f);
			matrix1.Rotate(DEGTORAD(4.477f), DEGTORAD(-29.731f), DEGTORAD(-1.064f));
			matrix1.Translate(CVector(0.829f, -0.001f, 0.226f));
			entity->GetMatrix() *= matrix1;
		}

		if (doOuterGlow) {
			CVector scale(0.0f, 0.0f, 0.0f);
			if (colLength.x == maxDimension)
				scale.x = colLength.x;
			else if (colLength.y == maxDimension)
				scale.y = colLength.y;
			else
				scale.z = colLength.z;

			for (int i = 0; i < 4; i++) {
				CVector pos = entity->GetMatrix() * (scale * ((float)i / 3.0f));
				CCoronas::RegisterCorona(
					(uintptr)entity + 8 + i,
					color.r * 0.15f,
					color.g * 0.15f,
					color.b * 0.15f,
					255,
					pos,
					1.0f,
					65.0f,
					CCoronas::TYPE_STAR, CCoronas::FLARE_NONE,
					CCoronas::REFLECTION_OFF,
					CCoronas::LOSCHECK_OFF,
					CCoronas::STREAK_OFF,
					0.0f,
					false,
					-0.5f);
			}
		}

		if (doInnerGlow)
			CCoronas::RegisterCorona(
#ifdef FIX_BUGS
				(uintptr)entity + 8 + 4,
#else
				(uintptr)entity + 9,
#endif
				126, 69, 121, 255, entity->GetPosition(), 1.2f, 50.0f,
				CCoronas::TYPE_STAR, CCoronas::FLARE_NONE, CCoronas::REFLECTION_ON, CCoronas::LOSCHECK_OFF, CCoronas::STREAK_ON, 0.0f);
	}
}

void
CPickups::DoMineEffects(CEntity *entity)
{
	const CVector &pos = entity->GetPosition();
	float dist = Distance(pos, TheCamera.GetPosition());
	const float MAXDIST = 20.0f;

	if (dist < MAXDIST) {
		float s = Sin((float)((CTimer::GetTimeInMilliseconds() + (uintptr)entity) & 0x1FF) * DEGTORAD(360.0f / 0x200));

		int32 red = (MAXDIST - dist) * (0.5f * s + 0.5f) / MAXDIST * 64.0f;
		CShadows::StoreStaticShadow((uintptr)entity, SHADOWTYPE_ADDITIVE, gpShadowExplosionTex, &pos, 2.0f, 0.0f, 0.0f, -2.0f, 0, red, 0, 0, 4.0f, 1.0f, 40.0f,
		                            false, 0.0f);
		CCoronas::RegisterCorona((uintptr)entity, red, 0, 0, 255, pos, 0.6f, 60.0f, CCoronas::TYPE_RING, CCoronas::FLARE_NONE, CCoronas::REFLECTION_OFF, CCoronas::LOSCHECK_OFF, CCoronas::STREAK_OFF, 0.0f);
	}

	entity->GetMatrix().SetRotateZOnly((float)(CTimer::GetTimeInMilliseconds() & 0x3FF) * DEGTORAD(360.0f / 0x400));
}

void
CPickups::DoMoneyEffects(CEntity *entity)
{
	const CVector &pos = entity->GetPosition();
	float dist = Distance(pos, TheCamera.GetPosition());
	const float MAXDIST = 20.0f;

	if (dist < MAXDIST) {
		float s = Sin((float)((CTimer::GetTimeInMilliseconds() + (uintptr)entity) & 0x3FF) * DEGTORAD(360.0f / 0x400));

		int32 green = (MAXDIST - dist) * (0.2f * s + 0.3f) / MAXDIST * 64.0f;
		CShadows::StoreStaticShadow((uintptr)entity, SHADOWTYPE_ADDITIVE, gpShadowExplosionTex, &pos, 2.0f, 0.0f, 0.0f, -2.0f, 0, 0, green, 0, 4.0f, 1.0f,
		                            40.0f, false, 0.0f);
		CCoronas::RegisterCorona((uintptr)entity, 0, green, 0, 255, pos, 0.4f, 40.0f, CCoronas::TYPE_RING, CCoronas::FLARE_NONE, CCoronas::REFLECTION_OFF, CCoronas::LOSCHECK_OFF, CCoronas::STREAK_OFF, 0.0f);
	}

	entity->GetMatrix().SetRotateZOnly((float)(CTimer::GetTimeInMilliseconds() & 0x7FF) * DEGTORAD(360.0f / 0x800));
}

void
CPickups::DoCollectableEffects(CEntity *entity)
{
	const CVector &pos = entity->GetPosition();
	float dist = Distance(pos, TheCamera.GetPosition());
	const float MAXDIST = 14.0f;

	if (dist < MAXDIST) {
		float s = Sin((float)((CTimer::GetTimeInMilliseconds() + (uintptr)entity) & 0x7FF) * DEGTORAD(360.0f / 0x800));

		int32 color = (MAXDIST - dist) * (0.5f * s + 0.5f) / MAXDIST * 255.0f;
		CShadows::StoreStaticShadow((uintptr)entity, SHADOWTYPE_ADDITIVE, gpShadowExplosionTex, &pos, 2.0f, 0.0f, 0.0f, -2.0f, 0, color, color, color, 4.0f,
		                            1.0f, 40.0f, false, 0.0f);
		CCoronas::RegisterCorona((uintptr)entity, color, color, color, 255, pos, 0.6f, 40.0f, CCoronas::TYPE_HEX, CCoronas::FLARE_NONE, CCoronas::REFLECTION_OFF, CCoronas::LOSCHECK_OFF, CCoronas::STREAK_OFF, 0.0f);
	}

	entity->GetMatrix().SetRotateZOnly((float)(CTimer::GetTimeInMilliseconds() & 0xFFF) * DEGTORAD(360.0f / 0x1000));
}

void
CPickups::RenderPickUpText()
{
	wchar *strToPrint;
	for (int32 i = 0; i < NumMessages; i++) {

		if (aMessages[i].money != 0) {
			sprintf(gString, "$%d", aMessages[i].money);
			AsciiToUnicode(gString, gUString);
			strToPrint = gUString;
		} else {
			switch (aMessages[i].m_quantity) // could use some enum maybe
			{
			case 0:
				if (aMessages[i].m_weaponType == WEAPONTYPE_HEALTH || aMessages[i].m_weaponType == WEAPONTYPE_ARMOUR) {
					strToPrint = nil;
				} else {
					if (aMessages[i].m_bOutOfStock)
						strToPrint = TheText.Get("STOCK");
					else {
						sprintf(gString, "$%d", GetWeaponShopCost(aMessages[i].m_weaponType));
						AsciiToUnicode(gString, gUString);
						strToPrint = gUString;
					}
				}
				break;
			case 1:
				strToPrint = TheText.Get("OUTFT1");
				break;
			case 2:
				strToPrint = TheText.Get("OUTFT2");
				break;
			case 3:
				strToPrint = TheText.Get("OUTFT3");
				break;
			case 4:
				strToPrint = TheText.Get("OUTFT4");
				break;
			case 5:
				strToPrint = TheText.Get("OUTFT5");
				break;
			case 6:
				strToPrint = TheText.Get("OUTFT6");
				break;
			case 7:
				strToPrint = TheText.Get("OUTFT7");
				break;
			case 8:
				strToPrint = TheText.Get("OUTFT8");
				break;
			case 9:
				strToPrint = TheText.Get("OUTFT9");
				break;
			case 10:
				strToPrint = TheText.Get("OUTFT10");
				break;
			case 11:
				strToPrint = TheText.Get("OUTFT11");
				break;
			case 12:
				strToPrint = TheText.Get("OUTFT12");
				break;
			case 13:
				strToPrint = TheText.Get("OUTFT13");
				break;
			default:
				break;
			}
		}
		if (strToPrint == nil)
			continue;
		CFont::SetPropOn();
		CFont::SetBackgroundOff();

#ifdef FIX_BUGS
		const float MAX_SCALE = SCREEN_WIDTH / DEFAULT_SCREEN_WIDTH;
#else
		float MAX_SCALE = RsGlobal.width / DEFAULT_SCREEN_WIDTH;
#endif

		float fScaleY = aMessages[i].m_dist.y / 30.0f;
		if (fScaleY > MAX_SCALE) fScaleY = MAX_SCALE;

		float fScaleX = aMessages[i].m_dist.x / 30.0f;
		if (fScaleX > MAX_SCALE) fScaleX = MAX_SCALE;

		CFont::SetScale(fScaleX, fScaleY); // this shouldn't be scaled
		CFont::SetCentreOn();
		CFont::SetCentreSize(SCREEN_WIDTH);
		CFont::SetJustifyOff();

		CFont::SetColor(CRGBA(aMessages[i].m_color.red, aMessages[i].m_color.green, aMessages[i].m_color.blue, aMessages[i].m_color.alpha));
		CFont::SetBackGroundOnlyTextOff();
		CFont::SetFontStyle(FONT_STANDARD);
		CFont::PrintString(aMessages[i].m_pos.x, aMessages[i].m_pos.y, strToPrint);
	}
	NumMessages = 0;
}

void
CPickups::CreateSomeMoney(CVector pos, int money)
{
	bool found;

	int pickupCount = Min(money / 20 + 1, 7);
	int moneyPerPickup = money / pickupCount;

	for (int i = 0; i < pickupCount; i++) {
		// (CGeneral::GetRandomNumber() % 256) * PI / 128 gives a float up to something TWOPI-ish.
		pos.x += 1.5f * Sin((CGeneral::GetRandomNumber() % 256) * PI / 128);
		pos.y += 1.5f * Cos((CGeneral::GetRandomNumber() % 256) * PI / 128);
		pos.z = CWorld::FindGroundZFor3DCoord(pos.x, pos.y, pos.z, &found) + 0.5f;
		if (found) {
			CPickups::GenerateNewOne(CVector(pos.x, pos.y, pos.z), MI_MONEY, PICKUP_MONEY, moneyPerPickup + (CGeneral::GetRandomNumber() & 3));
		}
	}
}

void
CPickups::RemoveAllPickupsOfACertainWeaponGroupWithNoAmmo(eWeaponType weaponType)
{
	uint32 weaponSlot = CWeaponInfo::GetWeaponInfo(weaponType)->m_nWeaponSlot;
	if (CWeaponInfo::IsWeaponSlotAmmoMergeable(weaponSlot)) {
		for (int slot = 0; slot < NUMPICKUPS; slot++) {
			if (aPickUps[slot].m_eType == PICKUP_ONCE || aPickUps[slot].m_eType == PICKUP_ONCE_TIMEOUT || aPickUps[slot].m_eType == PICKUP_ONCE_TIMEOUT_SLOW) {
				if (aPickUps[slot].m_pObject) {
					if (CWeaponInfo::GetWeaponInfo(WeaponForModel(aPickUps[slot].m_pObject->GetModelIndex()))->m_nWeaponSlot == weaponSlot &&
						aPickUps[slot].m_nQuantity == 0) {
						CWorld::Remove(aPickUps[slot].m_pObject);
						delete aPickUps[slot].m_pObject;
						aPickUps[slot].m_bRemoved = true;
						aPickUps[slot].m_pObject = nil;
						aPickUps[slot].m_eType = PICKUP_NONE;
					}
				}
			}
		}
	}
}

void
CPickups::DetonateMinesHitByGunShot(CVector *vec1, CVector *vec2)
{
	for (int i = 0; i < NUMGENERALPICKUPS; i++) {
		if (aPickUps[i].m_eType == PICKUP_NAUTICAL_MINE_ARMED)
			aPickUps[i].ProcessGunShot(vec1, vec2);
	}
}

void
CPickups::RemoveUnnecessaryPickups(const CVector& center, float radius)
{
	for (int i = 0; i < NUMPICKUPS; i++) {
		if (aPickUps[i].m_eType == PICKUP_ONCE_TIMEOUT || aPickUps[i].m_eType == PICKUP_MONEY) {
			if (Distance(center, aPickUps[i].m_vecPos) < radius) {
				aPickUps[i].GetRidOfObjects();
				aPickUps[i].m_bRemoved = true;
				aPickUps[i].m_eType = PICKUP_NONE;
			}
		}
	}
}

void
CPickups::Load(uint8 *buf, uint32 size)
{
INITSAVEBUF

	for (int32 i = 0; i < NUMPICKUPS; i++) {
#ifdef COMPATIBLE_SAVES
		ReadSaveBuf(&aPickUps[i].m_vecPos, buf);
		ReadSaveBuf(&aPickUps[i].m_fRevenue, buf);
		int32 tmp_pObject;
		ReadSaveBuf(&tmp_pObject, buf);
		int32 tmp_pExtraObject;
		ReadSaveBuf(&tmp_pExtraObject, buf);
		ReadSaveBuf(&aPickUps[i].m_nQuantity, buf);
		ReadSaveBuf(&aPickUps[i].m_nTimer, buf);
		ReadSaveBuf(&aPickUps[i].m_nMoneySpeed, buf);
		ReadSaveBuf(&aPickUps[i].m_eModelIndex, buf);
		ReadSaveBuf(&aPickUps[i].m_nIndex, buf);
		memcpy(aPickUps[i].m_sTextKey, buf, sizeof(aPickUps[i].m_sTextKey));
		SkipSaveBuf(buf, sizeof(aPickUps[i].m_sTextKey));
		ReadSaveBuf(&aPickUps[i].m_eType, buf);
		ReadSaveBuf(&aPickUps[i].m_bRemoved, buf);
		uint8 flags;
		ReadSaveBuf(&flags, buf);
		aPickUps[i].m_bWasAmmoCollected = !!(flags & BIT(0));
		aPickUps[i].m_bWasControlMessageShown = !!(flags & BIT(1));
#ifndef FORK_VERSIONED_SAVES
		SkipSaveBuf(buf, 3);
#endif

		if (IsExtendedWeaponModel(aPickUps[i].m_eModelIndex) && !CWeaponInfo::IsExtendedModelAvailable(aPickUps[i].m_eModelIndex))
			aPickUps[i].m_eType = PICKUP_NONE;
		aPickUps[i].m_pObject = aPickUps[i].m_eType != PICKUP_NONE ? SavePoolSlot(CPools::GetObjectPool(), tmp_pObject) : nil;
		aPickUps[i].m_pExtraObject = aPickUps[i].m_eType != PICKUP_NONE ? SavePoolSlot(CPools::GetObjectPool(), tmp_pExtraObject) : nil;
#else
		ReadSaveBuf(&aPickUps[i], buf);
		if (IsExtendedWeaponModel(aPickUps[i].m_eModelIndex) && !CWeaponInfo::IsExtendedModelAvailable(aPickUps[i].m_eModelIndex)) {
			aPickUps[i].m_eType = PICKUP_NONE;
			aPickUps[i].m_pObject = aPickUps[i].m_pExtraObject = nil;
		}

		if (aPickUps[i].m_eType != PICKUP_NONE) {
			if (aPickUps[i].m_pObject != nil)
				aPickUps[i].m_pObject = CPools::GetObjectPool()->GetSlot((uintptr)aPickUps[i].m_pObject - 1);
			if (aPickUps[i].m_pExtraObject != nil)
				aPickUps[i].m_pExtraObject = CPools::GetObjectPool()->GetSlot((uintptr)aPickUps[i].m_pExtraObject - 1);
		}
#endif
	}

	ReadSaveBuf(&CollectedPickUpIndex, buf);
	SkipSaveBuf(buf, 2);
	NumMessages = 0;

	for (uint16 i = 0; i < NUMCOLLECTEDPICKUPS; i++)
		ReadSaveBuf(&aPickUpsCollected[i], buf);

#ifdef AIRPORT_SAFEHOUSE
	ResetAirportRuntime();
#endif

VALIDATESAVEBUF(size)
}

void
CPickups::Save(uint8 *buf, uint32 *size)
{
	uint8 *bufStart = buf;
#ifndef FORK_VERSIONED_SAVES
	*size = PICKUPS_SAVE_SIZE;
	*size += sizeof(uint16) + sizeof(uint16) + sizeof(aPickUpsCollected);
#endif

INITSAVEBUF

	for (int32 i = 0; i < NUMPICKUPS; i++) {
#ifdef COMPATIBLE_SAVES
		WriteSaveBuf(buf, aPickUps[i].m_vecPos);
		WriteSaveBuf(buf, aPickUps[i].m_fRevenue);
		int32 tmp = aPickUps[i].m_eType != PICKUP_NONE && aPickUps[i].m_pObject != nil ? CPools::GetObjectPool()->GetJustIndex_NoFreeAssert(aPickUps[i].m_pObject) + 1 : 0;
		WriteSaveBuf(buf, tmp);
		tmp = aPickUps[i].m_eType != PICKUP_NONE && aPickUps[i].m_pExtraObject != nil ? CPools::GetObjectPool()->GetJustIndex_NoFreeAssert(aPickUps[i].m_pExtraObject) + 1 : 0;
		WriteSaveBuf(buf, tmp);
		WriteSaveBuf(buf, aPickUps[i].m_nQuantity);
		WriteSaveBuf(buf, aPickUps[i].m_nTimer);
		WriteSaveBuf(buf, aPickUps[i].m_nMoneySpeed);
		WriteSaveBuf(buf, aPickUps[i].m_eModelIndex);
		WriteSaveBuf(buf, aPickUps[i].m_nIndex);
		memcpy(buf, aPickUps[i].m_sTextKey, sizeof(aPickUps[i].m_sTextKey));
		SkipSaveBuf(buf, sizeof(aPickUps[i].m_sTextKey));
		WriteSaveBuf(buf, aPickUps[i].m_eType);
		WriteSaveBuf(buf, aPickUps[i].m_bRemoved);
		uint8 flags = 0;
		if (aPickUps[i].m_bWasAmmoCollected) flags |= BIT(0);
		if (aPickUps[i].m_bWasControlMessageShown) flags |= BIT(1);
		WriteSaveBuf(buf, flags);
#ifndef FORK_VERSIONED_SAVES
		ZeroSaveBuf(buf, 3);
#endif
#else
		CPickup *buf_pickup = WriteSaveBuf(buf, aPickUps[i]);
		if (buf_pickup->m_eType != PICKUP_NONE) {
			if (buf_pickup->m_pObject != nil)
				buf_pickup->m_pObject = (CObject*)(CPools::GetObjectPool()->GetJustIndex_NoFreeAssert(buf_pickup->m_pObject) + 1);
			if (buf_pickup->m_pExtraObject != nil)
				buf_pickup->m_pExtraObject = (CObject*)(CPools::GetObjectPool()->GetJustIndex_NoFreeAssert(buf_pickup->m_pExtraObject) + 1);
		}
#endif
	}

	WriteSaveBuf(buf, CollectedPickUpIndex);
	WriteSaveBuf(buf, (uint16)0); // possibly was NumMessages

	for (uint16 i = 0; i < NUMCOLLECTEDPICKUPS; i++)
		WriteSaveBuf(buf, aPickUpsCollected[i]);

#ifdef FORK_VERSIONED_SAVES
	*size = (uint32)(buf - bufStart);
#endif
VALIDATESAVEBUF(*size)
}

void
CPacManPickup::Update()
{
}

int32 CollectGameState;
int16 ThingsToCollect;

CPacManPickup CPacManPickups::aPMPickUps[NUMPACMANPICKUPS];
CVector CPacManPickups::LastPickUpCoors;
int32 CPacManPickups::PillsEatenInRace;
bool CPacManPickups::bPMActive;

void
CPacManPickups::Init()
{
}

void
CPacManPickups::Update()
{
}

void
CPacManPickups::GeneratePMPickUps(CVector pos, float scrambleMult, int16 count, uint8 type)
{
}

// diablo porn mission pickups
static const CVector aRacePoints1[] = {
	CVector(913.62219f, -155.13692f, 4.9699469f),
	CVector(913.92401f, -124.12943f, 4.9692569f),
	CVector(913.27899f, -93.524231f, 7.4325991f),
	CVector(912.60852f, -63.15905f, 7.4533591f),
	CVector(934.22144f, -42.049122f, 7.4511471f),
	CVector(0.0f, 0.0f, 0.0f),
};

void
CPacManPickups::GeneratePMPickUpsForRace(int32 race)
{
}

void
CPacManPickups::GenerateOnePMPickUp(CVector pos)
{
}

void
CPacManPickups::Render()
{
}

void
CPacManPickups::ClearPMPickUps()
{
}

void
CPacManPickups::StartPacManRace(int32 race)
{
}

void
CPacManPickups::StartPacManRecord()
{
}

uint32
CPacManPickups::QueryPowerPillsEatenInRace()
{
	return 0;
}

void
CPacManPickups::ResetPowerPillsEatenInRace()
{
}

void
CPacManPickups::CleanUpPacManStuff()
{
}

void
CPacManPickups::StartPacManScramble(CVector pos, float scrambleMult, int16 count)
{
}

uint32
CPacManPickups::QueryPowerPillsCarriedByPlayer()
{
	return 0;
}

void
CPacManPickups::ResetPowerPillsCarriedByPlayer()
{
}

void
CPed::CreateDeadPedMoney(void)
{
	if (!CGame::nastyGame)
		return;

	int mi = GetModelIndex();

	if ((mi >= MI_COP && mi <= MI_FIREMAN) || (CharCreatedBy == MISSION_CHAR && !bMoneyHasBeenGivenByScript) || bInVehicle)
		return;

	int money = m_nPedMoney;
	if (money < 10)
		return;

	CVector pickupPos = GetPosition();
	CPickups::CreateSomeMoney(pickupPos, money);
	m_nPedMoney = 0;
}

void
CPed::CreateDeadPedWeaponPickups(void)
{
	CVector pickupPos;

	if (bInVehicle)
		return;

	for(int i = 0; i < TOTAL_WEAPON_SLOTS; i++) {

		eWeaponType weapon = GetWeapon(i).m_eWeaponType;
		int weaponAmmo = GetWeapon(i).m_nAmmoTotal;
		if (weapon == WEAPONTYPE_UNARMED || weapon == WEAPONTYPE_DETONATOR || (weaponAmmo == 0 && !GetWeapon(i).IsTypeMelee()))
			continue;

		int dropCap = GetWeaponStreetAmmo(weapon);
		if (!IsExtendedWeaponType(weapon))
			dropCap /= 2;
		int quantity = Min(weaponAmmo, dropCap);
		CreateDeadPedPickupCoors(&pickupPos.x, &pickupPos.y, &pickupPos.z);
		pickupPos.z += 0.3f;
		if (!CPickups::TryToMerge_WeaponType(pickupPos, weapon, PICKUP_ONCE_TIMEOUT, quantity, false)) {
			CPickups::GenerateNewOne_WeaponType(pickupPos, weapon, PICKUP_ONCE_TIMEOUT, Min(weaponAmmo, quantity));
		}
	}
	ClearWeapons();
}

void
CPed::CreateDeadPedPickupCoors(float *x, float *y, float *z)
{
	bool found = false;
	CVector pickupPos;

#define NUMBER_OF_ATTEMPTS 32
	for (int i = 0; i < NUMBER_OF_ATTEMPTS; i++) {

		pickupPos = GetPosition();
		pickupPos.x = 1.5f * Sin((CGeneral::GetRandomNumber() % 256)/256.0f * TWOPI) + GetPosition().x;
		pickupPos.y = 1.5f * Cos((CGeneral::GetRandomNumber() % 256)/256.0f * TWOPI) + GetPosition().y;
		pickupPos.z = CWorld::FindGroundZFor3DCoord(pickupPos.x, pickupPos.y, pickupPos.z, &found) + 0.5f;

		if (!found)
			continue;

		CVector pedPos = GetPosition();
		pedPos.z += 0.3f;

		CVector pedToPickup = pickupPos - pedPos;
		float distance = pedToPickup.Magnitude();

		// outer edge of pickup
		distance = (distance + 0.4f) / distance;
		CVector pickupPos2 = pedPos;
		pickupPos2 += distance * pedToPickup;

		if ((pickupPos - FindPlayerCoors()).Magnitude2D() > 2.0f || i > NUMBER_OF_ATTEMPTS / 2) {

			if (i > NUMBER_OF_ATTEMPTS / 2 || !CPickups::TestForPickupsInBubble(pickupPos, 1.3f)) {

				if (CWorld::GetIsLineOfSightClear(pickupPos2, pedPos,
					true, i < NUMBER_OF_ATTEMPTS / 2, false, i < NUMBER_OF_ATTEMPTS / 2, false, false, false)) {

					if (i > NUMBER_OF_ATTEMPTS / 2 || !CWorld::TestSphereAgainstWorld(pickupPos, 1.2f, nil, false, true, false, false, false, false)) {
						*x = pickupPos.x;
						*y = pickupPos.y;
						*z = pickupPos.z;
						return;
					}
				}
			}
		}
	}
	*x = GetPosition().x;
	*y = GetPosition().y;
	*z = GetPosition().z + 0.4f;
#undef NUMBER_OF_ATTEMPTS
}

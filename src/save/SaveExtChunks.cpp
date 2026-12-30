#include "common.h"

#include "Vehicle.h"
#include "Pickups.h"
#include "SpecialFX.h"
#include "AirVigilanteMgr.h"
#include "BrickPhone.h"
#include "OwnedCars.h"
#include "PropertyMgr.h"
#include "SaveExtRegistry.h"
#include "SellerTruck.h"

// The table at the end of this file is the only place that decides what this fork adds to a save.
// A module either brings its own save/load/reset functions (the phone does) or gets a small
// adapter here that goes through the module's public state accessors.

// ---------------------------------------------------------------------------
// 'FGUN' v1: fighter cannon of the aircraft the player last used.
// vehicle handle (i32) rounds left (i32) reloading (u8) reload elapsed ms (u32) = 13 bytes
// ---------------------------------------------------------------------------
static void
SaveFighterGun(CSaveWriter &w)
{
	int32 vehRef = -1;
	int32 ammo = 0;
	bool reloading = false;
	uint32 elapsedReloadMs = 0;
	CFighterVulcanTracers::GetGunSaveState(&vehRef, &ammo, &reloading, &elapsedReloadMs);
	w.PutI32(vehRef);
	w.PutI32(ammo);
	w.PutU8(reloading ? 1 : 0);
	w.PutU32(elapsedReloadMs);
}

static bool
LoadFighterGun(uint16 version, CSaveReader &r)
{
	int32 vehRef = -1;
	int32 ammo = 0;
	uint8 reloading = 0;
	uint32 elapsedReloadMs = 0;
	if (!r.GetI32(vehRef) || !r.GetI32(ammo) || !r.GetU8(reloading) || !r.GetU32(elapsedReloadMs))
		return false;
	CFighterVulcanTracers::RestoreGunSaveState(vehRef, ammo, reloading != 0, elapsedReloadMs);
	return true;
}

static void
ResetFighterGun(void)
{
	// A negative handle only clears the gun slots.
	CFighterVulcanTracers::RestoreGunSaveState(-1, 0, false, 0);
}

#ifdef AIRPORT_SAFEHOUSE
// ---------------------------------------------------------------------------
// 'HNGR' v1: airport hangar.
// selected aircraft model (i32) unlocked aircraft mask (u32) = 8 bytes
// ---------------------------------------------------------------------------
static void
SaveHangar(CSaveWriter &w)
{
	int32 selectedModel = -1;
	uint32 unlockMask = 0;
	CPickups::GetHangarSaveState(&selectedModel, &unlockMask);
	w.PutI32(selectedModel);
	w.PutU32(unlockMask);
}

static bool
LoadHangar(uint16 version, CSaveReader &r)
{
	int32 selectedModel = -1;
	uint32 unlockMask = 0;
	if (!r.GetI32(selectedModel) || !r.GetU32(unlockMask))
		return false;
	CPickups::RestoreHangarSaveState(selectedModel, unlockMask);
	return true;
}
#endif

// ---------------------------------------------------------------------------
// 'AVIG' v1: air vigilante career.
// flags (u32) highest level cleared (i32) total kills (i32) = 12 bytes, see AirVig::WriteProgress
// ---------------------------------------------------------------------------
static void
SaveAirVigilante(CSaveWriter &w)
{
	uint8 raw[AirVig::ProgressBytes];
	AirVig::WriteProgress(raw, CAirVigilanteMgr::GetProgress());
	w.PutBytes(raw, sizeof(raw));
}

static bool
LoadAirVigilante(uint16 version, CSaveReader &r)
{
	uint8 raw[AirVig::ProgressBytes];
	AirVig::Progress progress;
	if (!r.GetBytes(raw, sizeof(raw)) || !AirVig::ReadProgress(raw, sizeof(raw), progress))
		return false;
	CAirVigilanteMgr::RestoreProgress(progress);
	return true;
}

static void
ResetAirVigilante(void)
{
	CAirVigilanteMgr::RestoreProgress(AirVig::Progress());
}

// tag, version, payload limit, name, save, load, reset, missing, afterLoad
static const SaveChunkDesc s_aSaveChunks[] = {
	{ SAVE_CHUNK_TAG('F', 'G', 'U', 'N'), 1, 16, "FighterGun",
	  SaveFighterGun, LoadFighterGun, ResetFighterGun, nil, nil },
#ifdef AIRPORT_SAFEHOUSE
	{ SAVE_CHUNK_TAG('H', 'N', 'G', 'R'), 1, 16, "Hangar",
	  SaveHangar, LoadHangar, CPickups::ResetHangarSaveState, nil, nil },
#endif
	{ SAVE_CHUNK_TAG('A', 'V', 'I', 'G'), 1, 16, "AirVigilante",
	  SaveAirVigilante, LoadAirVigilante, ResetAirVigilante, nil, nil },
#ifdef BRICK_PHONE
	{ CBrickPhoneUI::SAVE_TAG, CBrickPhoneUI::SAVE_VERSION, 16, "BrickPhone",
	  CBrickPhoneUI::SaveChunk, CBrickPhoneUI::LoadChunk, CBrickPhoneUI::ResetSaveState, CBrickPhoneUI::OnChunkMissing, nil },
#endif
#ifdef PROPERTY_MGR
	{ CPropertyMgr::SAVE_TAG, CPropertyMgr::SAVE_VERSION, CPropertyMgr::SAVE_MAX_BYTES, "Property",
	  CPropertyMgr::SaveChunk, CPropertyMgr::LoadChunk, CPropertyMgr::ResetSaveState, nil, nil },
#endif
	// A save without it has no tier opened by a mission; tier 1 comes with the phone.
	{ CSellerTruck::SAVE_TAG, CSellerTruck::SAVE_VERSION, 16, "Seller",
	  CSellerTruck::SaveChunk, CSellerTruck::LoadChunk, CSellerTruck::ResetSaveState, nil, nil },
	// A save without it owns no car.
	{ COwnedCars::SAVE_TAG, COwnedCars::SAVE_VERSION, COwnedCars::SAVE_MAX_BYTES, "OwnedCars",
	  COwnedCars::SaveChunk, COwnedCars::LoadChunk, COwnedCars::ResetSaveState, nil, nil },
};

static_assert(ARRAY_SIZE(s_aSaveChunks) <= SAVE_EXT_MAX_BLOCKS, "too many save chunks");

const SaveChunkDesc *
GetSaveChunkTable(uint32 *count)
{
	*count = ARRAY_SIZE(s_aSaveChunks);
	return s_aSaveChunks;
}

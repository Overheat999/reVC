#include "common.h"

#include "GameHooks.h"
#include "MapMode.h"
#include "StreamTrace.h"
#include "ActivitySlot.h"
#include "AirUnitMgr.h"
#include "AirVigilanteMgr.h"
#include "BrickPhone.h"
#include "CarAI.h"
#include "CarShowroom.h"
#include "CarValues.h"
#include "CommsQueue.h"
#include "ForkText.h"
#include "GroundUnitMgr.h"
#include "GroundVehicleMgr.h"
#include "Heli.h"
#include "HotCar.h"
#include "InteractPoints.h"
#include "NimitzMgr.h"
#include "NpcCombatAI.h"
#include "OwnedCars.h"
#include "PedConfig.h"
#include "PropertyMgr.h"
#include "RandomEventMgr.h"
#include "SellerTruck.h"
#include "SkyFx.h"
#include "SpecialFX.h"
#include "TaskDemo.h"
#include "TaskHud.h"
#include "TaskMgr.h"
#include "TpsCombat.h"
#include "TruckShop.h"
#include "UiFocus.h"
#include "Vehicle.h"
#include "VehicleWeaponMgr.h"
#include "debugmenu.h"

// Which module runs at which moment. GameHooks.h says what each stage and signal means.
//
// To wire a module in, add its rows here. Within a stage the rows run from top to bottom,
// and that order is part of the behaviour: put a new row last unless it has to come earlier.

#ifdef AIR_UNIT_MANAGER
static void
AirUnitsInit(void)
{
	if (MapMode::HasFeature(MAPFEAT_AIR_UNITS))
		CAirUnitMgr::Init();
}

static void
AirUnitsUpdate(void)
{
	if (MapMode::HasFeature(MAPFEAT_AIR_UNITS))
		CAirUnitMgr::Update();
}

static void
AirUnitsShutdown(void)
{
	if (MapMode::HasFeature(MAPFEAT_AIR_UNITS))
		CAirUnitMgr::Shutdown();
}

static void
AirUnitsSaveForReplay(void)
{
	if (MapMode::HasFeature(MAPFEAT_AIR_UNITS))
		CAirUnitMgr::SaveForReplay();
}

static void
AirUnitsRestoreAfterReplay(void)
{
	if (MapMode::HasFeature(MAPFEAT_AIR_UNITS))
		CAirUnitMgr::RestoreAfterReplay();
}

static bool
AirUnitsIsManagedVehicle(const CVehicle *vehicle)
{
	return MapMode::HasFeature(MAPFEAT_AIR_UNITS) && CAirUnitMgr::IsManagedVehicle(vehicle);
}

static void
AirUnitsVehicleDestroyed(CVehicle *vehicle, CEntity *)
{
	if (MapMode::HasFeature(MAPFEAT_AIR_UNITS))
		CAirUnitMgr::OnVehicleWrecked(vehicle);
}
#endif

#ifdef AIR_VIGILANTE_MISSION
static void
AirVigilanteUpdate(void)
{
	if (MapMode::HasFeature(MAPFEAT_AIR_VIGILANTE))
		CAirVigilanteMgr::Update();
}

static void
AirVigilanteRestoreAfterReplay(void)
{
	if (MapMode::HasFeature(MAPFEAT_AIR_VIGILANTE))
		CAirVigilanteMgr::RestoreAfterReplay();
}

static bool
AirVigilanteOwnsRadarBlip(int32 arrayIndex)
{
	return MapMode::HasFeature(MAPFEAT_AIR_VIGILANTE) && CAirVigilanteMgr::OwnsRadarBlip(arrayIndex);
}
#endif

#ifdef USS_NIMITZ_CARRIER
static void
NimitzInit(void)
{
	if (MapMode::HasFeature(MAPFEAT_NIMITZ))
		CNimitzMgr::Init();
}

static void
NimitzUpdate(void)
{
	if (MapMode::HasFeature(MAPFEAT_NIMITZ))
		CNimitzMgr::Update();
}

static void
NimitzShutdown(void)
{
	if (MapMode::HasFeature(MAPFEAT_NIMITZ))
		CNimitzMgr::Shutdown();
}

static void
NimitzSaveForReplay(void)
{
	if (MapMode::HasFeature(MAPFEAT_NIMITZ))
		CNimitzMgr::SaveForReplay();
}

static void
NimitzRestoreAfterReplay(void)
{
	if (MapMode::HasFeature(MAPFEAT_NIMITZ))
		CNimitzMgr::RestoreAfterReplay();
}

static bool
NimitzIsManagedVehicle(const CVehicle *vehicle)
{
	return MapMode::HasFeature(MAPFEAT_NIMITZ) && CNimitzMgr::IsManagedVehicle(vehicle);
}

static bool
NimitzOwnsRadarBlip(int32 arrayIndex)
{
	return MapMode::HasFeature(MAPFEAT_NIMITZ) && CNimitzMgr::OwnsRadarBlip(arrayIndex);
}
#endif

#ifdef PROPERTY_MGR
static void
PropertyInit(void)
{
	if (MapMode::HasFeature(MAPFEAT_VC_SHOPS))
		CPropertyMgr::Init();
}

static void
PropertyEnsureAll(void)
{
	if (MapMode::HasFeature(MAPFEAT_VC_SHOPS))
		CPropertyMgr::EnsureAll();
}

static void
PropertyUpdate(void)
{
	if (MapMode::HasFeature(MAPFEAT_VC_SHOPS))
		CPropertyMgr::Update();
}

static void
PropertyOnMissionPassed(const char *missionKey)
{
	if (MapMode::HasFeature(MAPFEAT_VC_SHOPS))
		CPropertyMgr::OnMissionPassed(missionKey);
}

static bool
PropertyOwnsObject(const CObject *object)
{
	return MapMode::HasFeature(MAPFEAT_VC_SHOPS) && CPropertyMgr::OwnsObject(object);
}

static bool
PropertyOwnsPickup(const CPickup &pickup)
{
	return MapMode::HasFeature(MAPFEAT_VC_SHOPS) && CPropertyMgr::OwnsPickup(pickup);
}

static bool
PropertyOwnsRadarBlip(int32 arrayIndex)
{
	return MapMode::HasFeature(MAPFEAT_VC_SHOPS) && CPropertyMgr::OwnsRadarBlip(arrayIndex);
}

#ifdef DEBUGMENU
static void
PropertyRegisterDebugMenu(void)
{
	if (MapMode::HasFeature(MAPFEAT_VC_SHOPS))
		CPropertyMgr::RegisterDebugMenu();
}
#endif
#endif

const GameStageHook g_aGameStageHooks[] = {
	// ---- read data files
	{ GAMESTAGE_LOAD_DATA, CForkText::Load },
#ifdef PROPERTY_MGR
	{ GAMESTAGE_LOAD_DATA, PropertyInit },
#endif
	{ GAMESTAGE_LOAD_DATA, CSellerTruck::LoadData },
	{ GAMESTAGE_LOAD_DATA, CCarValues::Load },
	{ GAMESTAGE_LOAD_DATA, CCarShowroom::LoadData },

	// ---- forget the previous session: own variables only
#ifdef TACTICAL_NPC_COMBAT
	{ GAMESTAGE_RESET, CNpcCombatAI::Reset },
	{ GAMESTAGE_RESET, CCarAI::ResetPatrols },
#endif
#ifdef DEBUGMENU
	{ GAMESTAGE_RESET, DebugMenuResetSession },
#endif
#ifdef MODERN_TPS_COMBAT
	{ GAMESTAGE_RESET, ResetTpsCombat },
#endif
	{ GAMESTAGE_RESET, PedConfig::ResetEventPeds },
	{ GAMESTAGE_RESET, CUiFocus::Reset },
	{ GAMESTAGE_RESET, CInteractPoints::Reset },
	{ GAMESTAGE_RESET, Comms::Reset },
#ifdef ACE_SKY_WEATHER
	{ GAMESTAGE_RESET, CSkyFx::ResetRain },
#endif
	{ GAMESTAGE_RESET, CActivitySlot::Reset },
	{ GAMESTAGE_RESET, CTaskMgr::Reset },
	{ GAMESTAGE_RESET, CGroundUnitMgr::Reset },
	{ GAMESTAGE_RESET, CSellerTruck::Reset },
	{ GAMESTAGE_RESET, CCarShowroom::Reset },
	{ GAMESTAGE_RESET, CRandomEventMgr::Reset },
	{ GAMESTAGE_RESET, CHotCar::Reset },
	{ GAMESTAGE_RESET, CTaskHud::Reset },

	// ---- the session's world is set up
#ifdef AIR_UNIT_MANAGER
	{ GAMESTAGE_SESSION_START, AirUnitsInit },
#endif
#ifdef USS_NIMITZ_CARRIER
	{ GAMESTAGE_SESSION_START, NimitzInit },
#endif
	{ GAMESTAGE_SESSION_START, CVehicleWeaponMgr::Init },
#ifdef BRICK_PHONE
	{ GAMESTAGE_SESSION_START, CBrickPhoneUI::Init },
#endif

	// ---- the player exists
#ifdef PROPERTY_MGR
	{ GAMESTAGE_WORLD_READY, PropertyEnsureAll },
#endif

	// ---- a save has been read
#ifdef MODERN_TPS_COMBAT
	{ GAMESTAGE_AFTER_LOAD, ResetTpsCombat },
#endif

	// ---- every unpaused frame
#ifdef AIR_UNIT_MANAGER
	{ GAMESTAGE_UPDATE, AirUnitsUpdate },
#endif
#ifdef USS_NIMITZ_CARRIER
	{ GAMESTAGE_UPDATE, NimitzUpdate },
#endif
	{ GAMESTAGE_UPDATE, CVehicleWeaponMgr::Update },
#ifdef BRICK_PHONE
	{ GAMESTAGE_UPDATE, CBrickPhoneUI::Update },
#endif
#ifdef AIR_VIGILANTE_MISSION
	{ GAMESTAGE_UPDATE, AirVigilanteUpdate },
#endif
#ifdef PROPERTY_MGR
	{ GAMESTAGE_UPDATE, PropertyUpdate },
#endif
	{ GAMESTAGE_UPDATE, CGroundUnitMgr::Update },
	// After the units: the dealer looks at his truck as the manager has left it this frame.
	{ GAMESTAGE_UPDATE, CSellerTruck::Update },
	{ GAMESTAGE_UPDATE, CCarShowroom::Update },
	// After the units: an event looks at its vehicle as the manager has left it this frame.
	// Before the tasks: the task an offer turns into has its first update in the same frame.
	{ GAMESTAGE_UPDATE, CRandomEventMgr::Update },
	{ GAMESTAGE_UPDATE, CTaskMgr::Update },
	// After the tasks: what a task that has just passed leaves to be done.
	{ GAMESTAGE_UPDATE, CHotCar::Update },
	{ GAMESTAGE_UPDATE, Comms::EndUpdate },

	// ---- the session's world is about to go
#ifdef DEBUGMENU
	{ GAMESTAGE_SESSION_END, DebugMenuResetSession },
#endif
	// A task ends before the modules below shut down: it may hold something of theirs.
	{ GAMESTAGE_SESSION_END, CTaskMgr::EndSession },
	{ GAMESTAGE_SESSION_END, CGroundUnitMgr::EndSession },
#ifdef AIR_UNIT_MANAGER
	{ GAMESTAGE_SESSION_END, AirUnitsShutdown },
#endif
#ifdef USS_NIMITZ_CARRIER
	{ GAMESTAGE_SESSION_END, NimitzShutdown },
#endif
	{ GAMESTAGE_SESSION_END, CVehicleWeaponMgr::Shutdown },
	{ GAMESTAGE_SESSION_END, CHeli::ShutdownGunship },
	{ GAMESTAGE_SESSION_END, CVehicle::ResetAceCombatState },
	{ GAMESTAGE_SESSION_END, Comms::Reset },

	// ---- CGame::ShutDown: release what was loaded
#ifdef BRICK_PHONE
	{ GAMESTAGE_SHUTDOWN, CBrickPhoneUI::Shutdown },
#endif
	{ GAMESTAGE_SHUTDOWN, CCarShowroom::ShutdownRender },

#ifdef GTA_REPLAY
	// ---- a replay starts, before the engine copies its pools
	// Transient targets go first: nothing below may still point at them when the pools are copied.
	{ GAMESTAGE_REPLAY_STORE, CVehicle::SaveAceRuntimeForReplay },
#ifdef AIR_UNIT_MANAGER
	{ GAMESTAGE_REPLAY_STORE, AirUnitsSaveForReplay },
#endif
#ifdef USS_NIMITZ_CARRIER
	{ GAMESTAGE_REPLAY_STORE, NimitzSaveForReplay },
#endif
	{ GAMESTAGE_REPLAY_STORE, CCarShowroom::SaveForReplay },
	{ GAMESTAGE_REPLAY_STORE, CVehicleWeaponMgr::SaveForReplay },
#ifdef TACTICAL_NPC_COMBAT
	{ GAMESTAGE_REPLAY_STORE, CNpcCombatAI::SaveForReplay },
#endif
	{ GAMESTAGE_REPLAY_STORE, CHeli::SaveGunshipsForReplay },

	// ---- a replay starts, after the engine has copied its state
#ifdef FIGHTER_MISSILES
	{ GAMESTAGE_REPLAY_STORED, CFighterMissiles::SaveForReplay },
	{ GAMESTAGE_REPLAY_STORED, CFighterFlares::SaveForReplay },
#endif
	{ GAMESTAGE_REPLAY_STORED, CFighterVulcanTracers::SaveForReplay },

	// ---- the replay is over
#ifdef TACTICAL_NPC_COMBAT
	{ GAMESTAGE_REPLAY_RESTORE, CNpcCombatAI::RestoreAfterReplay },
	{ GAMESTAGE_REPLAY_RESTORE, CCarAI::ResetPatrols },
#endif
	{ GAMESTAGE_REPLAY_RESTORE, CHeli::RestoreGunshipsAfterReplay },
#ifdef AIR_UNIT_MANAGER
	{ GAMESTAGE_REPLAY_RESTORE, AirUnitsRestoreAfterReplay },
#endif
#ifdef USS_NIMITZ_CARRIER
	{ GAMESTAGE_REPLAY_RESTORE, NimitzRestoreAfterReplay },
#endif
	{ GAMESTAGE_REPLAY_RESTORE, CCarShowroom::RestoreAfterReplay },
	{ GAMESTAGE_REPLAY_RESTORE, CVehicleWeaponMgr::RestoreAfterReplay },
#ifdef AIR_VIGILANTE_MISSION
	{ GAMESTAGE_REPLAY_RESTORE, AirVigilanteRestoreAfterReplay },
#endif
#ifdef FIGHTER_MISSILES
	{ GAMESTAGE_REPLAY_RESTORE, CFighterMissiles::RestoreAfterReplay },
	{ GAMESTAGE_REPLAY_RESTORE, CFighterFlares::RestoreAfterReplay },
#endif
	{ GAMESTAGE_REPLAY_RESTORE, CFighterVulcanTracers::RestoreAfterReplay },
	{ GAMESTAGE_REPLAY_RESTORE, CVehicle::RestoreAceRuntimeAfterReplay },
	{ GAMESTAGE_REPLAY_RESTORE, CInteractPoints::Reset },
#endif // GTA_REPLAY

#ifdef DEBUGMENU
	// ---- debug menu entries, in the order they appear in the menu
	{ GAMESTAGE_DEBUG_MENU, CHeli::RegisterGunshipDebugMenu },
	{ GAMESTAGE_DEBUG_MENU, CVehicleWeaponMgr::RegisterDebugMenu },
	{ GAMESTAGE_DEBUG_MENU, CGroundVehicleMgr::RegisterDebugMenu },
	{ GAMESTAGE_DEBUG_MENU, PedConfig::RegisterDebugMenu },
#ifdef BRICK_PHONE
	{ GAMESTAGE_DEBUG_MENU, CBrickPhoneUI::RegisterDebugMenu },
#endif
#ifdef PROPERTY_MGR
	{ GAMESTAGE_DEBUG_MENU, PropertyRegisterDebugMenu },
#endif
	{ GAMESTAGE_DEBUG_MENU, TaskDemo::RegisterDebugMenu },
	{ GAMESTAGE_DEBUG_MENU, CGroundUnitMgr::RegisterDebugMenu },
	{ GAMESTAGE_DEBUG_MENU, CSellerTruck::RegisterDebugMenu },
	{ GAMESTAGE_DEBUG_MENU, COwnedCars::RegisterDebugMenu },
	{ GAMESTAGE_DEBUG_MENU, CRandomEventMgr::RegisterDebugMenu },
	{ GAMESTAGE_DEBUG_MENU, CHotCar::RegisterDebugMenu },
	{ GAMESTAGE_DEBUG_MENU, MapMode::RegisterDebugMenu },
#ifdef STREAM_TRACE_ENABLED
	{ GAMESTAGE_DEBUG_MENU, StreamTrace::RegisterDebugMenu },
#endif
#endif // DEBUGMENU

	{ GAMESTAGE_NONE, nil }
};

// ---------------------------------------------------------------------------
// Signals
// ---------------------------------------------------------------------------

const GameMissionPassedFn g_aMissionPassedHooks[] = {
#ifdef BRICK_PHONE
	CBrickPhoneUI::OnMissionPassed,
#endif
#ifdef PROPERTY_MGR
	PropertyOnMissionPassed,
#endif
	CSellerTruck::OnMissionPassed,
	nil
};

const GamePedKilledFn g_aPedKilledHooks[] = {
	CHotCar::OnPedKilled,
	nil
};

const GameVehicleDestroyedFn g_aVehicleDestroyedHooks[] = {
#ifdef AIR_UNIT_MANAGER
	AirUnitsVehicleDestroyed,
#endif
	nil
};

const GamePlayerDownFn g_aPlayerDownHooks[] = {
	CTaskMgr::OnPlayerDown,
	CGroundUnitMgr::OnPlayerDown,
	nil
};

const GameAreaChangedFn g_aAreaChangedHooks[] = {
	nil
};

const GameTaskEndedFn g_aTaskEndedHooks[] = {
	CRandomEventMgr::OnTaskEnded,
	nil
};

// ---------------------------------------------------------------------------
// Tasks (TaskMgr.h): name, canStart, start, update, end. Started by name.
// ---------------------------------------------------------------------------

const GameTask g_aGameTasks[] = {
#ifdef DEBUGMENU
	{ "demo", nil, TaskDemo::Start, TaskDemo::Update, TaskDemo::End },
#endif
	{ "hotcar", nil, CHotCar::TaskStart, CHotCar::TaskUpdate, CHotCar::TaskEnd },
	{ nil, nil, nil, nil, nil }
};

// ---------------------------------------------------------------------------
// Random events (RandomEventMgr.h): name, weight, wants, offer, ask, withdraw, the name of
// its task above. Offered by weight among those that want to be.
// ---------------------------------------------------------------------------

const RandomEvent g_aRandomEvents[] = {
	{ "hotcar", 100, CHotCar::Wants, CHotCar::Offer, CHotCar::Ask, CHotCar::Withdraw, "hotcar" },
	{ nil, 0, nil, nil, nil, nil, nil }
};

// ---------------------------------------------------------------------------
// Things that are built again after a load and therefore never saved
// ---------------------------------------------------------------------------

const GameOwnsVehicleFn g_aRuntimeVehicleOwners[] = {
#ifdef AIR_UNIT_MANAGER
	AirUnitsIsManagedVehicle,
#endif
#ifdef USS_NIMITZ_CARRIER
	NimitzIsManagedVehicle,
#endif
	CGroundUnitMgr::IsManagedVehicle,
	CCarShowroom::IsManagedVehicle,
	nil
};

const GameOwnsObjectFn g_aRuntimeObjectOwners[] = {
#ifdef PROPERTY_MGR
	PropertyOwnsObject,
#endif
	CTruckShop::OwnsObject,
	nil
};

const GameOwnsPickupFn g_aRuntimePickupOwners[] = {
#ifdef PROPERTY_MGR
	PropertyOwnsPickup,
#endif
	nil
};

const GameOwnsRadarBlipFn g_aRuntimeRadarBlipOwners[] = {
#ifdef AIR_VIGILANTE_MISSION
	AirVigilanteOwnsRadarBlip,
#endif
#ifdef PROPERTY_MGR
	PropertyOwnsRadarBlip,
#endif
#ifdef USS_NIMITZ_CARRIER
	NimitzOwnsRadarBlip,
#endif
	CGroundUnitMgr::OwnsRadarBlip,
	CHotCar::OwnsRadarBlip,
	CCarShowroom::OwnsRadarBlip,
	nil
};

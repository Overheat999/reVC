#include "common.h"

#include "GameHooks.h"
#include "Game.h"
#include "Replay.h"
#ifdef FORK_VERSIONED_SAVES
#include "SaveExtRegistry.h"
#endif

// The area the player was in when Update last looked.
static int32 s_lastArea = AREA_MAIN_MAP;

static void
RunStage(eGameStage stage)
{
	for (const GameStageHook *hook = g_aGameStageHooks; hook->fn != nil; hook++)
		if (hook->stage == stage)
			hook->fn();
}

// ---------------------------------------------------------------------------
// Stages
// ---------------------------------------------------------------------------

void
CGameHooks::LoadData(void)
{
	RunStage(GAMESTAGE_LOAD_DATA);
}

void
CGameHooks::Reset(void)
{
	RunStage(GAMESTAGE_RESET);
#ifdef FORK_VERSIONED_SAVES
	// Whatever a save chunk does not bring back starts from new-game state.
	CSaveExtRegistry::ResetAll();
#endif
}

void
CGameHooks::SessionStart(void)
{
	RunStage(GAMESTAGE_SESSION_START);
}

void
CGameHooks::WorldReady(void)
{
	// Where the session starts is not a change of area.
	s_lastArea = CGame::currArea;
	RunStage(GAMESTAGE_WORLD_READY);
}

void
CGameHooks::AfterLoad(void)
{
	RunStage(GAMESTAGE_AFTER_LOAD);
}

void
CGameHooks::Update(void)
{
	// The script, the game logic and a restart all move the player between areas;
	// one comparison a frame catches every one of them. During replay playback the area
	// follows the recording, which is not the player going anywhere.
	if (!CReplay::IsPlayingBack() && CGame::currArea != s_lastArea) {
		const int32 oldArea = s_lastArea;
		s_lastArea = CGame::currArea;
		for (const GameAreaChangedFn *fn = g_aAreaChangedHooks; *fn != nil; fn++)
			(*fn)(oldArea, s_lastArea);
	}
	RunStage(GAMESTAGE_UPDATE);
}

void
CGameHooks::SessionEnd(void)
{
	RunStage(GAMESTAGE_SESSION_END);
}

void
CGameHooks::Shutdown(void)
{
	RunStage(GAMESTAGE_SHUTDOWN);
}

void
CGameHooks::ReplayStore(void)
{
	RunStage(GAMESTAGE_REPLAY_STORE);
}

void
CGameHooks::ReplayStored(void)
{
	RunStage(GAMESTAGE_REPLAY_STORED);
}

void
CGameHooks::ReplayRestore(void)
{
	RunStage(GAMESTAGE_REPLAY_RESTORE);
}

void
CGameHooks::RegisterDebugMenus(void)
{
	RunStage(GAMESTAGE_DEBUG_MENU);
}

// ---------------------------------------------------------------------------
// Signals
// ---------------------------------------------------------------------------

void
CGameHooks::MissionPassed(const char *missionKey)
{
	for (const GameMissionPassedFn *fn = g_aMissionPassedHooks; *fn != nil; fn++)
		(*fn)(missionKey);
}

void
CGameHooks::PedKilled(CPed *victim, CEntity *killer, eWeaponType weapon, bool headshot)
{
	for (const GamePedKilledFn *fn = g_aPedKilledHooks; *fn != nil; fn++)
		(*fn)(victim, killer, weapon, headshot);
}

void
CGameHooks::VehicleDestroyed(CVehicle *vehicle, CEntity *culprit)
{
	for (const GameVehicleDestroyedFn *fn = g_aVehicleDestroyedHooks; *fn != nil; fn++)
		(*fn)(vehicle, culprit);
}

void
CGameHooks::PlayerDown(ePlayerDownReason reason)
{
	for (const GamePlayerDownFn *fn = g_aPlayerDownHooks; *fn != nil; fn++)
		(*fn)(reason);
}

// ---------------------------------------------------------------------------
// Things that are built again after a load
// ---------------------------------------------------------------------------

bool
CGameHooks::IsRuntimeVehicle(const CVehicle *vehicle)
{
	for (const GameOwnsVehicleFn *fn = g_aRuntimeVehicleOwners; *fn != nil; fn++)
		if ((*fn)(vehicle))
			return true;
	return false;
}

bool
CGameHooks::IsRuntimeObject(const CObject *object)
{
	for (const GameOwnsObjectFn *fn = g_aRuntimeObjectOwners; *fn != nil; fn++)
		if ((*fn)(object))
			return true;
	return false;
}

bool
CGameHooks::IsRuntimePickup(const CPickup &pickup)
{
	for (const GameOwnsPickupFn *fn = g_aRuntimePickupOwners; *fn != nil; fn++)
		if ((*fn)(pickup))
			return true;
	return false;
}

bool
CGameHooks::IsRuntimeRadarBlip(int32 arrayIndex)
{
	for (const GameOwnsRadarBlipFn *fn = g_aRuntimeRadarBlipOwners; *fn != nil; fn++)
		if ((*fn)(arrayIndex))
			return true;
	return false;
}

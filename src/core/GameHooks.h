#ifndef __GTA_GAMEHOOKS_H__
#define __GTA_GAMEHOOKS_H__

#include "WeaponType.h"

class CEntity;
class CObject;
class CPed;
class CPickup;
class CVehicle;

// How the fork's modules are wired into the engine.
//
// The engine calls CGameHooks at a fixed set of moments. Which module runs at which moment, and
// in which order, is written in the tables of GameModules.cpp. Wiring a module in means adding
// rows there; Game.cpp, Replay.cpp and the save code stay as they are.
//
// Not in the tables: what an engine function does for its own parts (CSpecialFX::Init, Update
// and Shutdown run the fighter effects, CCarCtrl::Init resets the patrols), and calls tied to
// one spot of the engine (PedConfig and CGroundVehicleMgr reading their files while the level
// loads, CBrickPhoneUI::FilterPadInput, drawing).

// Stages of a session. A row of g_aGameStageHooks runs every time its stage is reached;
// rows of one stage run in table order. The enumerators are not in order of time:
// a slot load goes RESET, RESET, AFTER_LOAD, SESSION_START, WORLD_READY.
// A VC return rebuild also runs LOAD_DATA between the two resets.
enum eGameStage
{
	GAMESTAGE_NONE,   // ends the table

	// CGame::Initialise, once the map and the models are known: read data files.
	// CGame::Initialise runs when the program starts a game and, on PC, again for every new game
	// started from the menu or when switching maps. Only a full VC return rebuild loads
	// definitions before restoring a save; ordinary slot loads reuse the current game's data.
	GAMESTAGE_LOAD_DATA,

	// Forget what the previous session left behind. A row only assigns its module's own
	// variables: the world is half built or half torn down, so entities, pools, the radar and
	// the pickups are out of bounds. Runs in CGame::Initialise (after CStats::Init; the map, the
	// pools and the script are loaded by then), at the start of CGame::ReInitGameObjectVariables
	// and at the start of CGameStorage::Load, so a load runs it twice.
	// The resets of the save chunk table (SaveExtChunks.cpp) run right after these rows.
	GAMESTAGE_RESET,

	// The session's world is set up: CGame::Initialise, CGame::ReInitGameObjectVariables when
	// no save is being loaded, and after a successful load.
	// A fresh game has no player yet. A VC return has restored the player and script threads.
	GAMESTAGE_SESSION_START,

	// The player exists: the script has run its first tick of a new game, or a save is in.
	// Follows GAMESTAGE_SESSION_START, directly except in CGame::Initialise.
	GAMESTAGE_WORLD_READY,

	// End of CGameStorage::Load: every block is in, the script has not run yet.
	// Comes before the GAMESTAGE_SESSION_START of the loaded session.
	GAMESTAGE_AFTER_LOAD,

	// Every frame the game is neither paused nor held by the debug menu's pose preview, after
	// the script, trains and planes and before the world is processed.
	// Replay playback does not stop this stage; a module checks for itself.
	GAMESTAGE_UPDATE,

	// The session's world is about to be torn down (CGame::ShutDown, CGame::ShutDownForRestart);
	// a replay that was playing has been finished. Vehicles, peds and objects still exist.
	// In CGame::ShutDownForRestart the player info is already cleared: FindPlayerPed() is nil.
	GAMESTAGE_SESSION_END,

	// CGame::ShutDown only, after GAMESTAGE_SESSION_END: release what the module loaded.
	// On PC that includes leaving the game, starting a new game and switching maps.
	GAMESTAGE_SHUTDOWN,

	// A replay is about to play. Before the engine copies its pools: let go of entities,
	// or note how to find them again.
	GAMESTAGE_REPLAY_STORE,

	// Same moment, after the engine has copied its own state.
	GAMESTAGE_REPLAY_STORED,

	// The replay is over and the pools are back: take up the entities again.
	// A replay cut short by CGame::ShutDown or CGame::ShutDownForRestart ends through here too.
	GAMESTAGE_REPLAY_RESTORE,

	// The debug menu is being filled: once, when the program starts, before any other stage.
	GAMESTAGE_DEBUG_MENU,
};

// Why the player stopped playing.
enum ePlayerDownReason
{
	PLAYERDOWN_WASTED,
	PLAYERDOWN_BUSTED,
	PLAYERDOWN_FAILED_MISSION,   // a critical mission was failed; the player is not hurt
};

struct GameStageHook
{
	eGameStage stage;
	void (*fn)(void);
};

// Signals. Each table ends with nil.
typedef void (*GameMissionPassedFn)(const char *missionKey);
typedef void (*GamePedKilledFn)(CPed *victim, CEntity *killer, eWeaponType weapon, bool headshot);
typedef void (*GameVehicleDestroyedFn)(CVehicle *vehicle, CEntity *culprit);
typedef void (*GamePlayerDownFn)(ePlayerDownReason reason);
typedef void (*GameAreaChangedFn)(int32 oldArea, int32 newArea);

// "Is this thing mine?" for things a module builds again after a load.
// What any of these claims is left out of the save. Each table ends with nil.
typedef bool (*GameOwnsVehicleFn)(const CVehicle *vehicle);
typedef bool (*GameOwnsObjectFn)(const CObject *object);
typedef bool (*GameOwnsPickupFn)(const CPickup &pickup);
typedef bool (*GameOwnsRadarBlipFn)(int32 arrayIndex);

// GameModules.cpp
extern const GameStageHook g_aGameStageHooks[];
extern const GameMissionPassedFn g_aMissionPassedHooks[];
extern const GamePedKilledFn g_aPedKilledHooks[];
extern const GameVehicleDestroyedFn g_aVehicleDestroyedHooks[];
extern const GamePlayerDownFn g_aPlayerDownHooks[];
extern const GameAreaChangedFn g_aAreaChangedHooks[];
extern const GameOwnsVehicleFn g_aRuntimeVehicleOwners[];
extern const GameOwnsObjectFn g_aRuntimeObjectOwners[];
extern const GameOwnsPickupFn g_aRuntimePickupOwners[];
extern const GameOwnsRadarBlipFn g_aRuntimeRadarBlipOwners[];
// Also in GameModules.cpp, declared in TaskMgr.h: the tasks (g_aGameTasks) and who hears
// that one has ended (g_aTaskEndedHooks).

class CGameHooks
{
public:
	// Stages, called by the engine at the moments described with eGameStage.
	static void LoadData(void);
	static void Reset(void);
	static void SessionStart(void);
	static void WorldReady(void);
	static void AfterLoad(void);
	static void Update(void);
	static void SessionEnd(void);
	static void Shutdown(void);
	static void ReplayStore(void);
	static void ReplayStored(void);
	static void ReplayRestore(void);
	static void RegisterDebugMenus(void);

	// Signals, raised by the engine where the thing happens.

	// The script has registered a mission as passed (COMMAND_REGISTER_MISSION_PASSED).
	// missionKey is the script's text key and not always 0-terminated: compare at most
	// KEY_LENGTH_IN_SCRIPT characters.
	static void MissionPassed(const char *missionKey);
	// A kill the game counts in its statistics (CDarkel::RegisterKillByPlayer / NotByPlayer).
	// killer is the player ped for the player's kills; otherwise what dealt the damage, or nil.
	// This is the game's count and not one call for each death: a ped shot inside a car can be
	// counted and live on, and the victim can be the player. Not raised during replay playback.
	static void PedKilled(CPed *victim, CEntity *killer, eWeaponType weapon, bool headshot);
	// A car, bike or boat has blown up (BlowUpCar), or a helicopter of CHeli::pHelis has been
	// shot down. culprit may be nil. Blowing up a wreck raises it again, and the helicopter is
	// deleted right after: a listener keeps no pointer and tells for itself what it already knows.
	// Raised during replay playback as well.
	static void VehicleDestroyed(CVehicle *vehicle, CEntity *culprit);
	// The player has been wasted or busted, or has failed a critical mission.
	static void PlayerDown(ePlayerDownReason reason);
	// The area the player is in has changed (CGame::currArea): g_aAreaChangedHooks.
	// Update finds it by comparing once a frame, so there is nothing for the engine to call.
	// Listeners hear of it before their own update, at the latest one frame after the change.
	// Where a session starts and what a replay shows are not changes.

	// Things a module builds again after a load; they are never written to a save.
	// Vehicles and objects are skipped, pickups and radar blips go out as free slots.
	static bool IsRuntimeVehicle(const CVehicle *vehicle);
	static bool IsRuntimeObject(const CObject *object);
	static bool IsRuntimePickup(const CPickup &pickup);
	static bool IsRuntimeRadarBlip(int32 arrayIndex);
};

#endif // __GTA_GAMEHOOKS_H__

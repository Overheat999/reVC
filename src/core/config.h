#ifndef __GTA_CONFIG_H__
#define __GTA_CONFIG_H__

// disables (most) stuff that wasn't in original gta-vc.exe
#ifdef __MWERKS__
#define VANILLA_DEFINES
#endif

#ifndef VANILLA_DEFINES
#define EXTENDED_RENDER_DISTANCE
#endif

#define COMPATIBLE_SAVES // keep field-by-field serialization instead of raw pointer memcpy
#define FORK_VERSIONED_SAVES // drop legacy GTA VC save compatibility for versioned extensible chunks
#ifndef FORK_VERSIONED_SAVES
#define FIX_INCOMPATIBLE_SAVES // try to fix incompatible saves, requires COMPATIBLE_SAVES
#endif
#define AIRPORT_SAFEHOUSE // Purchasable $100,000 safehouse + save pickup at (-1776, -890, 15)
#define PROPERTY_MGR // properties from data/properties.ini: purchase, save points, rent, 'PROP' save chunk


enum Config {
	NUMPLAYERS = 1,

	NUMCDIMAGES = 6, // gta3.img duplicates (not used on PC)
	MAX_CDIMAGES = 8, // additional cdimages
	MAX_CDCHANNELS = 5,

	MODELINFOSIZE = 6500,	// 4900 on PS2
	TXDSTORESIZE = 2048,
	COLSTORESIZE = 31,
	EXTRADIRSIZE = 1024,
	CUTSCENEDIRSIZE = 512,

	PALM_DETAIL_FIRST = 6020,
	PALM_DETAIL_LAST = 6083,
	SIMPLEMODELSIZE = 3885 + (PALM_DETAIL_LAST - PALM_DETAIL_FIRST + 1),
	TIMEMODELSIZE = 385,
	CLUMPMODELSIZE = 5,
	WEAPONMODELSIZE = 48,
	PEDMODELSIZE = 384,
	VEHICLEMODELSIZE = 320,
	TWODFXSIZE = 1600,
#if defined ANDROID
	MAXVEHICLESLOADED = 70,
#elif defined EXTENDED_RENDER_DISTANCE
	MAXVEHICLESLOADED = 75,
#else
    MAXVEHICLESLOADED = 50, // 70 on mobile
#endif
	NUMOBJECTINFO = 210,

	// Pool sizes
#ifdef EXTENDED_RENDER_DISTANCE
	NUMPTRNODES = 150000,
	NUMENTRYINFOS = 12000,
	// Bounded for Replay compatibility: tPedUpdatePacket::vehicle_index is int8 (slot+1 <= 126), index is uint8 (< 255)
	NUMPEDS = 240,
	NUMVEHICLES = 126,
#else
	NUMPTRNODES = 50000,
	NUMENTRYINFOS = 3200,
	NUMPEDS = 140,
	NUMVEHICLES = 110,
#endif
	NUMBUILDINGS = 7000 + 24, // sector companions for distant palm clusters
	NUMTREADABLES = 1,
	NUMOBJECTS = 460,
	NUMDUMMIES = 2340,
	NUMAUDIOSCRIPTOBJECTS = 192,
	NUMCOLMODELS = 5000,
	NUMCUTSCENEOBJECTS = 50,	// not a pool in VC

	NUMANIMBLOCKS = 35,
	NUMANIMATIONS = 450,

	NUMTEMPOBJECTS = 40,

	// Path data
	NUM_PATHNODES = 9650,
	NUM_CARPATHLINKS = 3500,
	NUM_MAPOBJECTS = 1250,
	NUM_PATHCONNECTIONS = 20400,

	// Link list lengths
	NUMALPHALIST = 20,
	NUMBOATALPHALIST = 20,
#ifdef EXTENDED_RENDER_DISTANCE
	NUMALPHAENTITYLIST = 2048,
	NUMCOLCACHELINKS = 50,
	NUMREFERENCES = 2048,
#else
	NUMALPHAENTITYLIST = 200,
	NUMCOLCACHELINKS = 50,
	NUMREFERENCES = 800,
#endif
	NUMALPHAUNTERWATERENTITYLIST = 30,

	// Zones
	NUMAUDIOZONES = 14,
	NUMINFOZONES = 169,
	NUMMAPZONES = 39,
	NUMNAVIGZONES = 20,

	// Cull zones
	NUMATTRIBZONES = 704,

	NUMOCCLUSIONVOLUMES = 350,
	NUMACTIVEOCCLUDERS = 48,

	PATHNODESIZE = 4500,

	NUMWEATHERS = 7,
	NUMHOURS = 24,

	NUMEXTRADIRECTIONALS = 4,
	NUMANTENNAS = 8,
#ifdef EXTENDED_RENDER_DISTANCE
	NUMCORONAS = 512,
#else
	NUMCORONAS = 56,
#endif
	NUMPOINTLIGHTS = 32,
	NUM3DMARKERS = 32,
	NUMBRIGHTLIGHTS = 32,
	NUMSHINYTEXTS = 32,
	NUMMONEYMESSAGES = 16,
	NUMPICKUPMESSAGES = 16,
	NUMBULLETTRACES = 16,
	NUMMBLURSTREAKS = 4,
	NUMSKIDMARKS = 32,

	NUMONSCREENCLOCKS = 1,
	NUMONSCREENCOUNTERS = 3,
	NUMRADARBLIPS = 75,
	NUMGENERALPICKUPS = 320,
	NUMSCRIPTEDPICKUPS = 16,
	NUMPICKUPS = NUMGENERALPICKUPS + NUMSCRIPTEDPICKUPS,
	NUMCOLLECTEDPICKUPS = 20,
	NUMPACMANPICKUPS = 256,
	NUMEVENTS = 64,

#if defined(FORK_VERSIONED_SAVES)
	NUM_CARGENS = 512,
#else
	NUM_CARGENS = 185,
#endif

	NUM_PATH_NODES_IN_AUTOPILOT = 8,

	NUM_ACCIDENTS = 20,
	NUM_FIRES = 40,
	NUM_GARAGES = 32,
	NUM_PROJECTILES = 32,

	NUM_GLASSPANES = 45,
	NUM_GLASSENTITIES = 32,
	NUM_WATERCANNONS = 3,

	NUMPEDROUTES = 200,
	NUMPHONES = 50,
	NUMPEDGROUPS = 67,
	NUMMODELSPERPEDGROUP = 32,
	MAXZONEPEDSLOADED = 16,
	NUMSHOTINFOS = 100,

	NUMROADBLOCKS = 300,
	NUM_SCRIPT_ROADBLOCKS = 16,

#ifdef EXTENDED_RENDER_DISTANCE
	NUMVISIBLEENTITIES = 12288,
	NUMINVISIBLEENTITIES = 512,
	NUM_AUDIOENTITIES = 450,
#else
	NUMVISIBLEENTITIES = 2000,
	NUMINVISIBLEENTITIES = 150,
	NUM_AUDIOENTITIES = 250,
#endif

	NUM_AUDIOENTITY_EVENTS = 4,
	NUM_PED_COMMENTS_SLOTS = 20,

	NUM_SOUND_QUEUES = 2,

	NUM_SCRIPT_MAX_ENTITIES = 40,

	NUM_GARAGE_STORED_CARS = 4,

	NUM_CRANES = 8,
	NUM_ESCALATORS = 22,
	NUM_WATER_CREATURES = 8,

	NUM_EXPLOSIONS = 48,

	NUM_SETPIECES = 96,
	NUM_SHORTCUT_START_POINTS = 16
};

// We don't expect to compile for PS2 or Xbox
// but it might be interesting for documentation purposes
#define GTA_PC
//#define GTA_PS2
//#define GTA_XBOX
#define GTA_MOBILE

// Version defines
#define GTAVC_PS2	400
#define GTAVC_PC_10	410
#define GTAVC_PC_11	411
#define GTAVC_PC_JAP	412
#define GTAVC_ANDROID 413 // ANDROID 413?
// TODO? maybe something for xbox or android?

#define GTA_VERSION	GTAVC_PC_11

// Enable configuration for handheld console ports
#if defined(__SWITCH__) || defined(PSP2)
	#define GTA_HANDHELD
#endif

// TODO(MIAMI): someone ought to find and check out uses of these defines:
//#define GTA3_STEAM_PATCH
//#define GTAVC_JP_PATCH

#if defined GTA_PS2
#	define GTA_PS2_STUFF
#	define RANDOMSPLASH
//#	define USE_CUSTOM_ALLOCATOR
#	define VU_COLLISION
#	define PS2_MENU
#elif defined GTA_PC
#	define EXTERNAL_3D_SOUND
#	define AUDIO_REVERB
#	ifndef GTA_HANDHELD
#		define PC_PLAYER_CONTROLS	// mouse player/cam mode
#	endif
#	define GTA_REPLAY
// Legacy Scene Edit has unchecked movie, actor and weapon indices. Keep all hooks disabled.
#	undef GTA_SCENE_EDIT
#	define PC_MENU
#	define PC_WATER
#	define GTA_PC_CONTROLS	// enables keyboard and mouse. currently GTA_PC and a few other defines will not work without this
#elif defined GTA_XBOX
#elif defined GTA_MOBILE
#	define MISSION_REPLAY
#	define SIMPLER_MISSIONS
#endif

// This is enabled for all released games.
// any debug stuff that isn't left in any game is not in FINAL
//#define FINAL

// This is enabled for all released games except mobile
// any debug stuff that is only left in mobile, is not in MASTER
//#define MASTER

// once and for all:
// pc: FINAL & MASTER
// mobile: FINAL

// MASTER builds must be FINAL
#ifdef MASTER
#define FINAL
#endif

// these are placed here to work with VANILLA_DEFINES for compatibility
#define NO_CDCHECK // skip audio CD check
#define DEFAULT_NATIVE_RESOLUTION // Set default video mode to your native resolution (fixes Windows 10 launch)

#ifdef VANILLA_DEFINES
#if !defined(_WIN32) || defined(__LP64__) || defined(_WIN64)
#error Vanilla can only be built for win-x86
#endif

#define FINAL
#define MASTER
//#define USE_MY_DOCUMENTS
#define THIS_IS_STUPID
#define DONT_FIX_REPLAY_BUGS
#define USE_TXD_CDIMAGE // generate and load textures from txd.img
//#define USE_TEXTURE_POOL // not possible because R* used custom RW33
#define AUDIO_REFLECTIONS
#else
// This enables things from the PS2 version on PC
#define GTA_PS2_STUFF

// quality of life fixes that should also be in FINAL
#define NASTY_GAME	// nasty game for all languages

// those infamous texts
#define DRAW_GAME_VERSION_TEXT
#ifdef DRAW_GAME_VERSION_TEXT
	// unlike R* development builds, ours has runtime switch on debug menu & .ini, and disabled as default.
	// If you disable this then game will fetch version from peds.col, as R* did while in development.
	//#define USE_OUR_VERSIONING // enabled from buildfiles by default
#endif

// Memory allocation and compression
// #define USE_CUSTOM_ALLOCATOR		// use CMemoryHeap for allocation. use with care, not finished yet
//#define COMPRESSED_COL_VECTORS	// use compressed vectors for collision vertices
//#define ANIM_COMPRESSION	// only keep most recently used anims uncompressed

#if defined GTA_PC && defined GTA_PS2_STUFF
#	define USE_PS2_RAND
#	define RANDOMSPLASH	// use random splash as on PS2
#	define PS2_MATFX
#endif

#ifdef VU_COLLISION
#define COMPRESSED_COL_VECTORS	// currently need compressed vectors in this code
#endif

#ifdef MASTER
	// only in master builds
	#undef DRAW_GAME_VERSION_TEXT
#else
	// not in master builds
	#define VALIDATE_SAVE_SIZE

	#define DEBUGMENU
	// Top-right raw player ped world coordinates (comment out or define MASTER to disable for release)
	#define DEV_COORDS_HUD
#endif

#ifdef FINAL
	// in all games
#	define USE_MY_DOCUMENTS	// use my documents directory for user files
#else
	// not in any game
#	define CHATTYSPLASH	// print what the game is loading
#	define TIMEBARS		// print debug timers
#endif

#define FIX_BUGS		// fixes bugs that we've came across during reversing. You can undefine this only on release builds.
#define MORE_LANGUAGES		// Add more translations to the game
#define LOAD_INI_SETTINGS // as the name suggests. fundamental for CUSTOM_FRONTEND_OPTIONS

#define NO_MOVIES	// add option to disable intro videos

#define EXTENDED_OFFSCREEN_DESPAWN_RANGE // Use onscreen despawn range for offscreen peds and vehicles to avoid them despawning in the distance when you look
                                         // away

#if defined(__LP64__) || defined(_WIN64) || defined(__aarch64__)
#define FIX_BUGS_64 // Must have fixes to be able to run 64 bit build
#endif

#define ASCII_STRCMP // use faster ascii str comparisons

#if !defined _WIN32 || defined __MINGW32__
#undef ASCII_STRCMP
#endif

// Just debug menu entries
#ifdef DEBUGMENU
#define RELOADABLES			// some debug menu options to reload TXD files
#define MISSION_SWITCHER // from debug menu
#endif

#ifdef ANDROID
#define USE_FILE_LOG
#endif

// Rendering/display
#define ASPECT_RATIO_SCALE	// Not just makes everything scale with aspect ratio, also adds support for all aspect ratios
#define PROPER_SCALING		// use original DEFAULT_SCREEN_WIDTH/DEFAULT_SCREEN_HEIGHT from PS2 instead of PC(R* changed HEIGHT here to make radar look better, but broke other hud elements aspect ratio).
#define DEFAULT_NATIVE_RESOLUTION	// Set default video mode to your native resolution (fixes Windows 10 launch)
#define USE_TXD_CDIMAGE		// generate and load textures from txd.img
#define PS2_ALPHA_TEST		// emulate ps2 alpha test 
#define IMPROVED_VIDEOMODE	// save and load videomode parameters instead of a magic number
#define DISABLE_LOADING_SCREEN // disable the loading screen which vastly improves the loading time
#define DISABLE_VSYNC_ON_TEXTURE_CONVERSION // make texture conversion work faster by disabling vsync
#define ANISOTROPIC_FILTERING	// set all textures to max anisotropic filtering
//#define USE_TEXTURE_POOL
#ifdef LIBRW
#define EXTENDED_COLOURFILTER		// more options for colour filter (replaces mblur)
#define EXTENDED_PIPELINES		// custom render pipelines (includes Neo)
#define SCREEN_DROPLETS			// neo water droplets
#define NEW_RENDERER		// leeds-like world rendering, needs librw
#endif

#define FIX_SPRITES	// fix sprites aspect ratio(moon, coronas, particle etc)

#ifndef EXTENDED_COLOURFILTER
#undef SCREEN_DROPLETS		// we need the backbuffer for this effect
#endif

// Water & Particle
#undef PC_WATER
#define WATER_CHEATS

//#define USE_CUTSCENE_SHADOW_FOR_PED // requires COMPATIBLE_SAVES
//#define DISABLE_CUTSCENE_SHADOWS

// Pad
#if !defined(RW_GL3) && defined(_WIN32)
#define XINPUT
#endif
#if defined XINPUT || (defined RW_GL3 && !defined LIBRW_SDL2 && !defined GTA_HANDHELD)
#define DETECT_JOYSTICK_MENU // Then we'll expect user to enter Controller->Detect joysticks if his joystick isn't detected at the start.
#endif
#define DETECT_PAD_INPUT_SWITCH // Adds automatic switch of pad related stuff between controller and kb/m
#define KANGAROO_CHEAT
#define RESTORE_ALLCARSHELI_CHEAT
#define BETTER_ALLCARSAREDODO_CHEAT
#define WALLCLIMB_CHEAT
#define REGISTER_START_BUTTON
#define BIND_VEHICLE_FIREWEAPON // Adds ability to rebind fire key for 'in vehicle' controls
#define BUTTON_ICONS // use textures to show controller buttons

// Hud, frontend and radar
#define PC_MENU
#define FIX_RADAR			// use radar size from early version before R* broke it
#define RADIO_OFF_TEXT		// Won't work without FIX_BUGS

#ifndef PC_MENU
#	define PS2_MENU
//#	define PS2_MENU_USEALLPAGEICONS
#else
#	define MAP_ENHANCEMENTS			// Adding waypoint and better mouse support
#	if defined(XINPUT) || defined(GTA_HANDHELD)
#		define GAMEPAD_MENU		// Add gamepad menu
#	endif
#	define TRIANGLE_BACK_BUTTON
//#	define CIRCLE_BACK_BUTTON
#define LEGACY_MENU_OPTIONS			// i.e. frame sync(vsync)
#define MUCH_SHORTER_OUTRO_SCREEN
// #define XBOX_MESSAGE_SCREEN			// Blue background, no "saved successfully press OK" screen etc.
#define CUSTOM_FRONTEND_OPTIONS

#	ifdef CUSTOM_FRONTEND_OPTIONS
#		define GRAPHICS_MENU_OPTIONS // otherwise Display settings will be scrollable
#		define NO_ISLAND_LOADING  // disable loadscreen between islands via loading all island data at once, consumes more memory and CPU
#		define CUTSCENE_BORDERS_SWITCH
#		define MULTISAMPLING		// adds MSAA option
#		define INVERT_LOOK_FOR_PAD // enable the hidden option
#		define PED_CAR_DENSITY_SLIDERS
#	endif
#endif

// Script
#define USE_DEBUG_SCRIPT_LOADER	// main.scm by default; R: freeroam_miami.scm, D: main_d.scm
#define USE_MEASUREMENTS_IN_METERS // makes game use meters instead of feet in script
#define USE_PRECISE_MEASUREMENT_CONVERTION // makes game convert feet to meeters more precisely
#define SUPPORT_JAPANESE_SCRIPT
//#define SUPPORT_XBOX_SCRIPT
#define SUPPORT_MOBILE_SCRIPT
#define SUPPORT_GINPUT_SCRIPT
#if (defined SUPPORT_XBOX_SCRIPT && defined SUPPORT_MOBILE_SCRIPT)
static_assert(false, "SUPPORT_XBOX_SCRIPT and SUPPORT_MOBILE_SCRIPT are mutually exclusive");
#endif
#ifdef PC_MENU
#define MISSION_REPLAY // mobile feature
//#define SIMPLER_MISSIONS // apply simplifications from mobile
#define USE_MISSION_REPLAY_OVERRIDE_FOR_NON_MOBILE_SCRIPT
#endif
#define USE_ADVANCED_SCRIPT_DEBUG_OUTPUT
#define SCRIPT_LOG_FILE_LEVEL 0 // 0 == no log, 1 == overwrite every frame, 2 == full log

#if SCRIPT_LOG_FILE_LEVEL == 0
#undef USE_ADVANCED_SCRIPT_DEBUG_OUTPUT
#endif

#ifndef USE_ADVANCED_SCRIPT_DEBUG_OUTPUT
#define USE_BASIC_SCRIPT_DEBUG_OUTPUT
#endif

#ifdef MASTER
#undef USE_ADVANCED_SCRIPT_DEBUG_OUTPUT
#undef USE_BASIC_SCRIPT_DEBUG_OUTPUT
#endif

#ifndef MISSION_REPLAY
#undef USE_MISSION_REPLAY_OVERRIDE_FOR_NON_MOBILE_SCRIPT
#endif

// Replay
//#define DONT_FIX_REPLAY_BUGS // keeps various bugs in CReplay, some of which are fairly cool!
//#define USE_BETA_REPLAY_MODE // adds another replay mode, a few seconds slomo (caution: buggy!)

// Vehicles
#define EXPLODING_AIRTRAIN	// can blow up jumbo jet with rocket launcher
#define CPLANE_ROTORS		// make the rotors of the NPC police heli rotate
#define EXTENDED_AIRSPACE
#ifdef EXTENDED_AIRSPACE
#define EXTENDED_AIRSPACE_LIMIT 20000.0f
#define EXTENDED_AIRSPACE_WATER_LIMIT 25000.0f
#define EXTENDED_AIRSPACE_MAX_ALTITUDE 5000.0f
#endif
#define ACE_OCEAN_SHADER
#define ACE_SKY_WEATHER	// per-pixel sky shader (librw D3D9); the rain and cloud phases build on it
#define ACE_LENS_FLARE	// sun lens flare with measured occlusion (query needs librw D3D9)
#define ACE_GRASS	// 3D grass tufts on the vanilla grass surfaces (librw D3D9)
#define BRICK_PHONE	// 1986 brick phone: T opens it, contact registry, 'PHON' save block
#define INVERT_FLIGHT_PITCH
// Global cross-aircraft flight & camera rule constants (per-aircraft physics/specs live in CAircraftSpec & DATA\AIRCRAFT.INI)
#define ACE_STALL_PITCH_TORQUE  0.0085f
#define ACE_CAM_POS_DAMPING     0.82f
#define ACE_CAM_UP_DAMPING      0.86f
#define ACE_CAM_FOV_DAMPING     0.90f
#define ACE_COMBAT_FLIGHT_HUD
#ifdef ACE_COMBAT_FLIGHT_HUD
#define ACE_HUD_BORESIGHT_DIST  800.0f
#endif
#define JET_EXHAUST_FX
#define FIGHTER_MISSILES
#ifdef FIGHTER_MISSILES
#define FIGHTER_MISSILE_DROP_TIME   250
#define FIGHTER_MISSILE_GUIDANCE_DELAY_MS 120
#define FIGHTER_MISSILE_LIFETIME_MS 12500
#define FIGHTER_MISSILE_PROX_RADIUS 5.5f
#define ACE_COMBAT_MISSILE_FCS
#ifdef ACE_COMBAT_MISSILE_FCS
#define ACE_FCS_LOCK_MIN_RANGE       80.0f
#define ACE_FCS_HOLD_MIN_RANGE       50.0f
#define ACE_FCS_HOLD_CONE_DEG        25.0f
#define ACE_FCS_LOCK_TIME_MS         1700
#define ACE_FCS_HOLD_GRACE_MS        250
#define ACE_FCS_HIGH_G_THRESH        6.0f
#define ACE_MISSILE_LEAD_FACTOR      0.85f
#define ACE_MISSILE_MAX_LOS_RATE_DEG 58.0f
#define ACE_MISSILE_LOS_MIN_RANGE    80.0f
#define ACE_MISSILE_HIGH_G_THRESH    5.0f
#define ACE_MISSILE_HIGH_G_RANGE     400.0f
#define ACE_MISSILE_BREAK_GRACE_MS   220
#define ACE_MISSILE_OVERSHOOT_ARM    120.0f
#define ACE_MISSILE_OVERSHOOT_DELTA  18.0f
#endif
#endif
#define AERIAL_TARGETS_EXPANDED
#ifdef AERIAL_TARGETS_EXPANDED
#define AIRTRAIN_DETAIL_DIST        2500.0f
#define AIRTRAIN_RESPAWN_MS         60000
#define AIR_UNIT_MANAGER
#ifdef AIR_UNIT_MANAGER
#define AIR_VIGILANTE_MISSION
#define MAX_AIR_UNITS               24
#define AIR_EVENT_SLOT_BEGIN        12
#define AIR_UNIT_VIS_DIST           2500.0f
#define AIR_UNIT_HI_DETAIL_DIST     350.0f
#define AIR_UNIT_SMOKE_DIST         1200.0f
#define AIR_UNIT_SKIMMER_ALT_OFFSET 40.0f
#define AIR_UNIT_SKIMMER_SPEED_KMH  170.0f
#define AIR_UNIT_SKIMMER_HEALTH     1000.0f
#define AIR_UNIT_SKIMMER_EXP_SCALE  0.78f
#define AIR_UNIT_SKIMMER_BURN_MS    3800.0f
#define AIR_UNIT_SKIMMER_RESPAWN_MS 120000
#define AIR_UNIT_WRECK_KEEP_MS      18000
#define AIR_UNIT_RESPAWN_SAFE_DIST  800.0f
#endif
#endif

// Pickups
//#define MONEY_MESSAGES
#define CAMERA_PICKUP

// Peds
#define CANCELLABLE_CAR_ENTER
#define TACTICAL_NPC_COMBAT
#define USS_NIMITZ_CARRIER

// Camera
#define IMPROVED_CAMERA		// Better Debug cam, and maybe more in the future
#define FREE_CAM		// Rotating cam
#if defined(PC_PLAYER_CONTROLS) && defined(GTA_PC_CONTROLS)
#define MODERN_TPS_COMBAT // Mouse-driven combat and hit feedback
#endif

// Audio
#define JET_ENGINE_SFX // Dual-layer cruise + afterburner jet engine audio for MI_FIGHTER
#define EXTERNAL_3D_SOUND // use external engine to simulate 3d audio spatialization. OpenAL would not work without it (because it works in a 3d space
                          // originally and making it work in 2d only requires more resource). Will not work on PS2
#define AUDIO_REFLECTIONS // Enable audio reflections. This is enabled in all vanilla versions
#define AUDIO_REVERB // Enable audio reverb. It was disabled in PS2 and mobile versions
#define RADIO_SCROLL_TO_PREV_STATION // Won't work without FIX_BUGS
#define AUDIO_CACHE // cache sound lengths to speed up the cold boot
#define PS2_AUDIO_CHANNELS // increases the maximum number of audio channels to PS2 value of 43 (PC has 28 originally)
#define PS2_AUDIO_PATHS // changes audio paths for cutscenes and radio to PS2 paths (needs vbdec on MSS builds)
//#define AUDIO_OAL_USE_SNDFILE // use libsndfile to decode WAVs instead of our internal decoder
#define AUDIO_OAL_USE_MPG123 // use mpg123 to support mp3 files
#define PAUSE_RADIO_IN_FRONTEND // pause radio when game is paused
#define ATTACH_RELEASING_SOUNDS_TO_ENTITIES // sounds would follow ped and vehicles coordinates if not being queued otherwise
#define USE_TIME_SCALE_FOR_AUDIO // slow down/speed up sounds according to the speed of the game
#define MULTITHREADED_AUDIO // for streams. requires C++11 or later

#ifdef AUDIO_OPUS
#define AUDIO_OAL_USE_OPUS // enable support of opus files
//#define OPUS_AUDIO_PATHS // (not supported on VC yet) changes audio paths to opus paths (doesn't work if AUDIO_OAL_USE_OPUS isn't enabled)
//#define OPUS_SFX  // enable if your sfx.raw is encoded with opus (doesn't work if AUDIO_OAL_USE_OPUS isn't enabled)

#ifndef AUDIO_OAL_USE_OPUS
#undef OPUS_AUDIO_PATHS
#undef OPUS_SFX
#endif

#endif

// Streaming
#if !defined(_WIN32) && !defined(__SWITCH__)
	//#define ONE_THREAD_PER_CHANNEL // Don't use if you're not on SSD/Flash - also not utilized too much right now(see commented LoadAllRequestedModels in Streaming.cpp)
	#define FLUSHABLE_STREAMING // Make it possible to interrupt reading when processing file isn't needed anymore.
#endif
#define BIG_IMG // Not complete - allows to read larger img files

//#define SQUEEZE_PERFORMANCE
#ifdef SQUEEZE_PERFORMANCE
	#undef PS2_ALPHA_TEST
	#undef NO_ISLAND_LOADING
	#undef PS2_AUDIO_CHANNELS
	#undef EXTENDED_OFFSCREEN_DESPAWN_RANGE
#endif

// if these defines are enabled saves are not vanilla compatible without COMPATIBLE_SAVES
#ifndef COMPATIBLE_SAVES
#undef USE_CUTSCENE_SHADOW_FOR_PED
#endif

#ifdef GTA_HANDHELD
	#define IGNORE_MOUSE_KEYBOARD // ignore mouse & keyboard input
#endif

#ifdef __SWITCH__
	#define USE_UNNAMED_SEM // named semaphores are unsupported on the switch
#endif

#endif // VANILLA_DEFINES

#if defined(AUDIO_OAL) && !defined(EXTERNAL_3D_SOUND)
#error AUDIO_OAL cannot work without EXTERNAL_3D_SOUND
#endif
#if defined(GTA_PS2) && defined(EXTERNAL_3D_SOUND)
#error EXTERNAL_3D_SOUND cannot work on PS2
#endif
#if defined(FORK_VERSIONED_SAVES) && (!defined(COMPATIBLE_SAVES) || !defined(PC_MENU))
#error "FORK_VERSIONED_SAVES requires COMPATIBLE_SAVES and PC_MENU"
#endif
#if defined(BRICK_PHONE) && !defined(FORK_VERSIONED_SAVES)
#error "BRICK_PHONE saves through the extension chunk table and requires FORK_VERSIONED_SAVES"
#endif
#if defined(PROPERTY_MGR) && !defined(FORK_VERSIONED_SAVES)
#error "PROPERTY_MGR saves through the extension chunk table and requires FORK_VERSIONED_SAVES"
#endif
#if defined(AIRPORT_SAFEHOUSE) != defined(PROPERTY_MGR)
#error "AIRPORT_SAFEHOUSE and PROPERTY_MGR are built together: the hangar is a facility of a property and shares its pickup hooks"
#endif

#endif // __GTA_CONFIG_H__

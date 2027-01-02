#include <csignal>
#define WITHWINDOWS
#include "common.h"
#include "GameHooks.h"
#if defined DETECT_JOYSTICK_MENU && defined XINPUT
#include <xinput.h>
#if !defined(PSAPI_VERSION) || (PSAPI_VERSION > 1)
#pragma comment( lib, "Xinput9_1_0.lib" )
#else
#pragma comment( lib, "Xinput.lib" )
#endif
#endif
#include "Renderer.h"
#include "RwHelper.h"
#include "DistantCars.h"
#include "Occlusion.h"
#include "Credits.h"
#include "Camera.h"
#include "Weather.h"
#include "Timecycle.h"
#include "Clock.h"
#include "World.h"
#include "Vehicle.h"
#include "ModelIndices.h"
#include "Streaming.h"
#include "Performance.h"
#include "Boat.h"
#include "Heli.h"
#include "Automobile.h"
#include "Bike.h"
#include "Console.h"
#include "Debug.h"
#include "Hud.h"
#include "SceneEdit.h"
#include "Pad.h"
#include "PlayerPed.h"
#include "PedConfig.h"
#include "Radar.h"
#include "debugmenu.h"
#include "Frontend.h"
#include "WaterLevel.h"
#include "main.h"
#include "platform.h"
#include "Script.h"
#include "MBlur.h"
#include "postfx.h"
#include "custompipes.h"
#ifdef ACE_SKY_WEATHER
#include "SkyFx.h"
#endif
#ifdef ACE_LENS_FLARE
#include "LensFlare.h"
#endif
#ifdef ACE_GRASS
#include "Grass.h"
#endif
#include "MemoryHeap.h"
#include "FileMgr.h"
#include "Camera.h"
#include "MBlur.h"
#include "ControllerConfig.h"
#include "CarCtrl.h"
#include "CarShowroom.h"
#include "Population.h"
#include "IniFile.h"
#include "Zones.h"
#include "Remote.h"
#include "Replay.h"
#include "CutsceneMgr.h"
#include "Pickups.h"
#include "Pools.h"
#ifdef MODERN_TPS_COMBAT
#include "TpsCombat.h"
#endif
#include "VehicleWeaponMgr.h"

#include <cerrno>
#include <cmath>
#include "crossplatform.h"

#ifndef _WIN32
#include "assert.h"
#include <stdarg.h>
#endif

#include <list>

namespace Performance
{
int32 ReclaimMode = RECLAIM_RANKED;
bool IslandPrefetch = true;
bool StreamTime = true;
bool FramePacing = false;
bool DisplayTime = true;
bool ScaleDebugMenu = true;
bool CameraFixes = true;
bool LightCubes = false;
}

#ifdef RWLIBS
extern "C" int vsprintf(char* const _Buffer, char const* const _Format, va_list  _ArgList);
#endif


#ifdef USE_PS2_RAND
unsigned long long myrand_seed = 1;
#else
unsigned long int myrand_seed = 1;
#endif

int
myrand(void)
{
#ifdef USE_PS2_RAND
	// Use our own implementation of rand, stolen from PS2
	myrand_seed = 0x5851F42D4C957F2D * myrand_seed + 1;
	return ((myrand_seed >> 32) & 0x7FFFFFFF);
#else
	// or original codewarrior rand
	myrand_seed = myrand_seed * 1103515245 + 12345;
	return((myrand_seed >> 16) & 0x7FFF);
#endif
}

void
mysrand(unsigned int seed)
{
	myrand_seed = seed;
}

#ifdef CUSTOM_FRONTEND_OPTIONS
#include "frontendoption.h"



#ifdef MORE_LANGUAGES
void LangPolSelect(int8 action)
{
	if (action == FEOPTION_ACTION_SELECT) {
		FrontEndMenuManager.m_PrefsLanguage = CMenuManager::LANGUAGE_POLISH;
		FrontEndMenuManager.m_bFrontEnd_ReloadObrTxtGxt = true;
		FrontEndMenuManager.InitialiseChangedLanguageSettings();
		FrontEndMenuManager.SaveSettings();
	}
}

void LangRusSelect(int8 action)
{
	if (action == FEOPTION_ACTION_SELECT) {
		FrontEndMenuManager.m_PrefsLanguage = CMenuManager::LANGUAGE_RUSSIAN;
		FrontEndMenuManager.m_bFrontEnd_ReloadObrTxtGxt = true;
		FrontEndMenuManager.InitialiseChangedLanguageSettings();
		FrontEndMenuManager.SaveSettings();
	}
}

void LangJapSelect(int8 action)
{
	if (action == FEOPTION_ACTION_SELECT) {
		FrontEndMenuManager.m_PrefsLanguage = CMenuManager::LANGUAGE_JAPANESE;
		FrontEndMenuManager.m_bFrontEnd_ReloadObrTxtGxt = true;
		FrontEndMenuManager.InitialiseChangedLanguageSettings();
		FrontEndMenuManager.SaveSettings();
	}
}
#endif

void
CustomFrontendOptionsPopulate(void)
{
	// Most of custom options are done statically in MenuScreensCustom.cpp, we add them here only if they're dependent to extra files

	int fd;
	// These work only if we have neo folder, so they're dynamically added
#ifdef EXTENDED_PIPELINES
	const char *vehPipelineNames[] = { "FED_MFX", "FED_NEO" };
	const char *off_on[] = { "FEM_OFF", "FEM_ON" };
#if defined ANDROID
	CFileMgr::ChangeDir("\\");
#endif
	fd = CFileMgr::OpenFile("neo/neo.txd","r");
	if (fd) {
#ifdef GRAPHICS_MENU_OPTIONS
		FrontendOptionSetCursor(MENUPAGE_GRAPHICS_SETTINGS, -3, false);
		FrontendOptionAddSelect("FED_VPL", 0, 0, MENUALIGN_LEFT, vehPipelineNames, ARRAY_SIZE(vehPipelineNames), (int8*)&CustomPipes::VehiclePipeSwitch, false, nil, "Graphics", "VehiclePipeline");
		FrontendOptionAddSelect("FED_PRM", 0, 0, MENUALIGN_LEFT, off_on, 2, (int8*)&CustomPipes::RimlightEnable, false, nil, "Graphics", "NeoRimLight");
		FrontendOptionAddSelect("FED_WLM", 0, 0, MENUALIGN_LEFT, off_on, 2, (int8*)&CustomPipes::LightmapEnable, false, nil, "Graphics", "NeoLightMaps");
		FrontendOptionAddSelect("FED_RGL", 0, 0, MENUALIGN_LEFT, off_on, 2, (int8*)&CustomPipes::GlossEnable, false, nil, "Graphics", "NeoRoadGloss");
#else
		FrontendOptionSetCursor(MENUPAGE_DISPLAY_SETTINGS, -3, false);
		FrontendOptionAddSelect("FED_VPL", 0, 0, MENUALIGN_LEFT, vehPipelineNames, ARRAY_SIZE(vehPipelineNames), (int8*)&CustomPipes::VehiclePipeSwitch, false, nil, "Graphics", "VehiclePipeline");
		FrontendOptionAddSelect("FED_PRM", 0, 0, MENUALIGN_LEFT, off_on, 2, (int8*)&CustomPipes::RimlightEnable, false, nil, "Graphics", "NeoRimLight");
		FrontendOptionAddSelect("FED_WLM", 0, 0, MENUALIGN_LEFT, off_on, 2, (int8*)&CustomPipes::LightmapEnable, false, nil, "Graphics", "NeoLightMaps");
		FrontendOptionAddSelect("FED_RGL", 0, 0, MENUALIGN_LEFT, off_on, 2, (int8*)&CustomPipes::GlossEnable, false, nil, "Graphics", "NeoRoadGloss");
#endif
		CFileMgr::CloseFile(fd);
	}
#endif
	// Add outsourced language translations, if files are found
#ifdef MORE_LANGUAGES
	int fd2;
	FrontendOptionSetCursor(MENUPAGE_LANGUAGE_SETTINGS, 5, false);
#if 0
	if (fd = CFileMgr::OpenFile("text/polish.gxt")) {
		if (fd2 = CFileMgr::OpenFile("models/fonts_p.txd")) {
			FrontendOptionAddDynamic("FEL_POL", 0, 0, MENUALIGN_CENTER, nil, nil, LangPolSelect, nil, nil);
			CFileMgr::CloseFile(fd2);
		}
		CFileMgr::CloseFile(fd);
	}
#endif

	if (fd = CFileMgr::OpenFile("text/russian.gxt")) {
		if (fd2 = CFileMgr::OpenFile("models/fonts_r.txd")) {
			FrontendOptionAddDynamic("FEL_RUS", 0, 0, MENUALIGN_CENTER, nil, nil, LangRusSelect, nil, nil);
			CFileMgr::CloseFile(fd2);
		}
		CFileMgr::CloseFile(fd);
	}

#if 0
	if (fd = CFileMgr::OpenFile("text/japanese.gxt")) {
		if (fd2 = CFileMgr::OpenFile("models/fonts_j.txd")) {
			FrontendOptionAddDynamic("FEL_JAP", 0, 0, MENUALIGN_CENTER, nil, nil, LangJapSelect, nil, nil);
			CFileMgr::CloseFile(fd2);
		}
		CFileMgr::CloseFile(fd);
	}
#endif
#endif

}
#endif

#ifdef LOAD_INI_SETTINGS
#define MINI_CASE_SENSITIVE
#include "ini.h"

#ifdef __APPLE__
static const char *
GetINIFilePath()
{
	static char path[PATH_MAX];
	int length = snprintf(path, sizeof(path), "%s/reVC.ini", GetMacOSUserFilesFolder());
	return length >= 0 && length < (int)sizeof(path) ? path : "reVC.ini";
}

mINI::INIFile ini(GetINIFilePath());
#else
mINI::INIFile ini("reVC.ini");
#endif
mINI::INIStructure cfg;

#ifdef __APPLE__
bool
ReadGamePathFromINI(char *path, size_t pathSize)
{
	mINI::INIStructure settings;
	if(!ini.read(settings))
		return false;

	mINI::INIMap<std::string> general = settings.get("General");
	if(!general.has("GamePath"))
		return false;

	int length = snprintf(path, pathSize, "%s", general.get("GamePath").c_str());
	return length >= 0 && length < (int)pathSize;
}

void
WriteGamePathToINI(const char *path)
{
	mINI::INIStructure settings;
	ini.read(settings);
	settings["General"]["GamePath"] = path;
	ini.write(settings);
}
#endif

bool ReadIniIfExists(const char *cat, const char *key, uint32 *out)
{
	mINI::INIMap<std::string> section = cfg.get(cat);
	if (section.has(key)) {
		char *endPtr;
		*out = strtoul(section.get(key).c_str(), &endPtr, 0);
		return true;
	}
	return false;
}

bool ReadIniIfExists(const char *cat, const char *key, uint8 *out)
{
	mINI::INIMap<std::string> section = cfg.get(cat);
	if (section.has(key)) {
		char *endPtr;
		*out = strtoul(section.get(key).c_str(), &endPtr, 0);
		return true;
	}
	return false;
}

bool ReadIniIfExists(const char *cat, const char *key, bool *out)
{
	mINI::INIMap<std::string> section = cfg.get(cat);
	if (section.has(key)) {
		char *endPtr;
		*out = strtoul(section.get(key).c_str(), &endPtr, 0);
		return true;
	}
	return false;
}

bool ReadIniIfExists(const char *cat, const char *key, int32 *out)
{
	mINI::INIMap<std::string> section = cfg.get(cat);
	if (section.has(key)) {
		char *endPtr;
		*out = strtol(section.get(key).c_str(), &endPtr, 0);
		return true;
	}
	return false;
}

bool ReadIniIfExists(const char *cat, const char *key, int8 *out)
{
	mINI::INIMap<std::string> section = cfg.get(cat);
	if (section.has(key)) {
		char *endPtr;
		long value = strtol(section.get(key).c_str(), &endPtr, 0);
#ifdef MULTISAMPLING
		// Both legacy and current INIs store the exponent. Clamp before narrowing to int8.
		if (out == &FrontEndMenuManager.m_nPrefsMSAALevel)
			value = Clamp(value, 0L, 30L);
#endif
		*out = (int8)value;
		return true;
	}
	return false;
}

bool ReadIniIfExists(const char *cat, const char *key, float *out)
{
	mINI::INIMap<std::string> section = cfg.get(cat);
	if (section.has(key)) {
		char *endPtr;
		*out = strtof(section.get(key).c_str(), &endPtr);
		return true;
	}
	return false;
}

bool ReadIniIfExists(const char *cat, const char *key, char *out, int size)
{
	mINI::INIMap<std::string> section = cfg.get(cat);
	if (section.has(key)) {
		strncpy(out, section.get(key).c_str(), size - 1);
		out[size - 1] = '\0';
		return true;
	}
	return false;
}

void StoreIni(const char *cat, const char *key, uint32 val)
{
	char temp[11];
	sprintf(temp, "%u", val);
	cfg[cat][key] = temp;
}

void StoreIni(const char *cat, const char *key, uint8 val)
{
	char temp[11];
	sprintf(temp, "%u", val);
	cfg[cat][key] = temp;
}

void StoreIni(const char *cat, const char *key, int32 val)
{
	char temp[11];
	sprintf(temp, "%d", val);
	cfg[cat][key] = temp;
}

void StoreIni(const char *cat, const char *key, int8 val)
{
	char temp[11];
	sprintf(temp, "%d", val);
	cfg[cat][key] = temp;
}

void StoreIni(const char *cat, const char *key, float val)
{
	char temp[50];
	sprintf(temp, "%f", val);
	cfg[cat][key] = temp;
}

void StoreIni(const char *cat, const char *key, char *val, int size)
{
	cfg[cat][key] = val;
}

const char *iniControllerActions[] = { "PED_FIREWEAPON", "PED_CYCLE_WEAPON_RIGHT", "PED_CYCLE_WEAPON_LEFT", "GO_FORWARD", "GO_BACK", "GO_LEFT", "GO_RIGHT", "PED_SNIPER_ZOOM_IN",
	"PED_SNIPER_ZOOM_OUT", "VEHICLE_ENTER_EXIT", "CAMERA_CHANGE_VIEW_ALL_SITUATIONS", "PED_JUMPING", "PED_SPRINT", "PED_LOOKBEHIND", "PED_DUCK", "PED_ANSWER_PHONE", 
#ifdef BIND_VEHICLE_FIREWEAPON
	"VEHICLE_FIREWEAPON",
#endif
	"VEHICLE_ACCELERATE", "VEHICLE_BRAKE", "VEHICLE_CHANGE_RADIO_STATION", "VEHICLE_HORN", "TOGGLE_SUBMISSIONS", "VEHICLE_HANDBRAKE", "PED_1RST_PERSON_LOOK_LEFT",
	"PED_1RST_PERSON_LOOK_RIGHT", "VEHICLE_LOOKLEFT", "VEHICLE_LOOKRIGHT", "VEHICLE_LOOKBEHIND", "VEHICLE_TURRETLEFT", "VEHICLE_TURRETRIGHT", "VEHICLE_TURRETUP", "VEHICLE_TURRETDOWN",
	"PED_CYCLE_TARGET_LEFT", "PED_CYCLE_TARGET_RIGHT", "PED_CENTER_CAMERA_BEHIND_PLAYER", "PED_LOCK_TARGET", "NETWORK_TALK", "PED_1RST_PERSON_LOOK_UP", "PED_1RST_PERSON_LOOK_DOWN",
	"_CONTROLLERACTION_36", "TOGGLE_DPAD", "SWITCH_DEBUG_CAM_ON", "TAKE_SCREEN_SHOT", "SHOW_MOUSE_POINTER_TOGGLE", "UNKNOWN_ACTION" };

const char *iniControllerTypes[] = { "kbd:", "2ndKbd:", "mouse:", "joy:" };

const char *iniMouseButtons[] = {"LEFT","MIDDLE","RIGHT","WHLUP","WHLDOWN","X1","X2"};

const char *iniKeyboardButtons[] = {"ESC","F1","F2","F3","F4","F5","F6","F7","F8","F9","F10","F11","F12",
	"INS","DEL","HOME","END","PGUP","PGDN","UP","DOWN","LEFT","RIGHT","DIVIDE","TIMES","PLUS","MINUS","PADDEL",
	"PADEND","PADDOWN","PADPGDN","PADLEFT","PAD5","NUMLOCK","PADRIGHT","PADHOME","PADUP","PADPGUP","PADINS",
	"PADENTER", "SCROLL","PAUSE","BACKSP","TAB","CAPSLK","ENTER","LSHIFT","RSHIFT","SHIFT","LCTRL","RCTRL","LALT",
	"RALT", "LWIN", "RWIN", "APPS", "NULL"};

void LoadINIControllerSettings()
{
#ifdef DETECT_JOYSTICK_MENU
#ifdef XINPUT
	int storedJoy1 = -1;
	if (ReadIniIfExists("Controller", "JoystickName", &storedJoy1)) {
		CPad::XInputJoy1 = -1;
		CPad::XInputJoy2 = -1;
		XINPUT_STATE xstate;
		memset(&xstate, 0, sizeof(XINPUT_STATE));

		// Firstly confirm & set joy 1
		if (XInputGetState(storedJoy1, &xstate) == ERROR_SUCCESS) {
			CPad::XInputJoy1 = storedJoy1;
		}

		for (int i = 0; i <= 3; i++) {
			if (XInputGetState(i, &xstate) == ERROR_SUCCESS) {
				if (CPad::XInputJoy1 == -1)
					CPad::XInputJoy1 = i;
				else if (CPad::XInputJoy2 == -1 && i != CPad::XInputJoy1)
					CPad::XInputJoy2 = i;
			}
		}

		// There is no plug event on XInput, so let's leave XInputJoy1/2 as 0/1 respectively, and hotplug will be possible.
		if (CPad::XInputJoy1 == -1) {
			CPad::XInputJoy1 = 0;
			CPad::XInputJoy2 = 1;
		} else if (CPad::XInputJoy2 == -1) {
			CPad::XInputJoy2 = (CPad::XInputJoy1 + 1) % 4;
		}
	}
#else
	ReadIniIfExists("Controller", "JoystickName", gSelectedJoystickName, 128);
#endif
#endif
	// force to default GTA behaviour (never overwrite bindings on joy change/initialization) if user init'ed/set bindings before we introduced that
	if (!ReadIniIfExists("Controller", "PadButtonsInited", &ControlsManager.ms_padButtonsInited)) {
		ControlsManager.ms_padButtonsInited = cfg.get("Bindings").size() != 0 ? 16 : 0;
	}

	for (int32 i = 0; i < MAX_CONTROLLERACTIONS; i++) {
		char value[128];
		if (ReadIniIfExists("Bindings", iniControllerActions[i], value, 128)) {
			for (int32 j = 0; j < MAX_CONTROLLERTYPES; j++){
				ControlsManager.ClearSettingsAssociatedWithAction((e_ControllerAction)i, (eControllerType)j);
			}

			for (char *binding = strtok(value,", "); binding != nil; binding = strtok(nil, ", ")) {
				int contType = -1;
				for (int32 k = 0; k < ARRAY_SIZE(iniControllerTypes); k++) {
					size_t len = strlen(iniControllerTypes[k]);
					if (strncmp(binding, iniControllerTypes[k], len) == 0) {
						contType = k;
						binding += len;
						break;
					}
				}
				if (contType == -1)
					continue;

				int contKey;
				if (contType == JOYSTICK) {
					char *temp;
					contKey = strtol(binding, &temp, 0);

				} else if (contType == KEYBOARD || contType == OPTIONAL_EXTRA) {
					if (strlen(binding) == 1) {
						contKey = binding[0];
					} else if(strcmp(binding, "SPC") == 0) {
						contKey = ' ';
					} else {
						for (int32 k = 0; k < ARRAY_SIZE(iniKeyboardButtons); k++) {
							if(strcmp(binding, iniKeyboardButtons[k]) == 0) {
								contKey = 1000 + k;
								break;
							}
						}
					}
				} else if (contType == MOUSE) {
					for (int32 k = 0; k < ARRAY_SIZE(iniMouseButtons); k++) {
						if(strcmp(binding, iniMouseButtons[k]) == 0) {
							contKey = 1 + k;
							break;
						}
					}
				}

				ControlsManager.SetControllerKeyAssociatedWithAction((e_ControllerAction)i, contKey, (eControllerType)contType);
			}
		}
	}
}

void SaveINIControllerSettings()
{
	for (int32 i = 0; i < MAX_CONTROLLERACTIONS; i++) {
		char value[128] = { '\0' };

		// upper limit should've been GetNumOfSettingsForAction(i), but sadly even R* doesn't use it's own system correctly, and there are gaps between orders.
		for (int32 j = SETORDER_1; j < MAX_SETORDERS; j++){

			// We respect the m_ContSetOrder, and join/implode/order the bindings according to that; using comma as seperator.
			for (int32 k = 0; k < MAX_CONTROLLERTYPES; k++){
				if (ControlsManager.m_aSettings[i][k].m_ContSetOrder == j) {
					char next[32];
					if (k == JOYSTICK) {
						snprintf(next, 32, "%s%d,", iniControllerTypes[k], ControlsManager.m_aSettings[i][k].m_Key);

					} else if (k == KEYBOARD || k == OPTIONAL_EXTRA) {
						if (ControlsManager.m_aSettings[i][k].m_Key == ' ')
							snprintf(next, 32, "%sSPC,", iniControllerTypes[k]);
						else if (ControlsManager.m_aSettings[i][k].m_Key < 256)
							snprintf(next, 32, "%s%c,", iniControllerTypes[k], ControlsManager.m_aSettings[i][k].m_Key);
						else
							snprintf(next, 32, "%s%s,", iniControllerTypes[k], iniKeyboardButtons[ControlsManager.m_aSettings[i][k].m_Key - 1000]);

					} else if (k == MOUSE) {
						snprintf(next, 32, "%s%s,", iniControllerTypes[k], iniMouseButtons[ControlsManager.m_aSettings[i][k].m_Key - 1]);
					}
					strcat(value, next);
					break;
				}
			}
		}
		size_t len = strlen(value);
		if (len > 0)
			value[len - 1] = '\0'; // to remove comma

		StoreIni("Bindings", iniControllerActions[i], value, 128);
	}

#ifdef DETECT_JOYSTICK_MENU
#ifdef XINPUT
	StoreIni("Controller", "JoystickName", CPad::XInputJoy1);
#else
	StoreIni("Controller", "JoystickName", gSelectedJoystickName, 128);
#endif
#endif
	StoreIni("Controller", "PadButtonsInited", ControlsManager.ms_padButtonsInited);

	ini.write(cfg);
}

template<typename T>
static void
ReadPerformanceSetting(const char *category, const char *key, T &out, int32 low = 0, int32 high = 1, int32 fallback = 0)
{
	auto section = cfg.get(category);
	if(!section.has(key))
		return;
	const std::string raw = section.get(key);
	const char *start = raw.c_str();
	char *end;
	errno = 0;
	long value = strtol(start, &end, 10);
	if(end == start || end[strspn(end, " \t\r\n")] != '\0' || errno == ERANGE || value < low || value > high){
		Error("reVC.ini [%s] %s='%s' is invalid; using %d\n", category, key, start, fallback);
		value = fallback;
	}
	out = static_cast<T>(value);
}

bool LoadINISettings()
{
	if (!ini.read(cfg))
		return false;

#ifdef IMPROVED_VIDEOMODE
	ReadIniIfExists("VideoMode", "Width", &FrontEndMenuManager.m_nPrefsWidth);
	ReadIniIfExists("VideoMode", "Height", &FrontEndMenuManager.m_nPrefsHeight);
	ReadIniIfExists("VideoMode", "Depth", &FrontEndMenuManager.m_nPrefsDepth);
	ReadIniIfExists("VideoMode", "Subsystem", &FrontEndMenuManager.m_nPrefsSubsystem);
	// Windowed mode is loaded below in CUSTOM_FRONTEND_OPTIONS section
#else
	ReadIniIfExists("Graphics", "VideoMode", &FrontEndMenuManager.m_nDisplayVideoMode);
#endif
	ReadIniIfExists("Controller", "HeadBob1stPerson", &TheCamera.m_bHeadBob);
	ReadIniIfExists("Controller", "HorizantalMouseSens", &TheCamera.m_fMouseAccelHorzntl);
	ReadIniIfExists("Controller", "InvertMouseVertically", &MousePointerStateHelper.bInvertVertically);
	ReadIniIfExists("Controller", "DisableMouseSteering", &CVehicle::m_bDisableMouseSteering);
	ReadIniIfExists("Controller", "Vibration", &FrontEndMenuManager.m_PrefsUseVibration);
	ReadIniIfExists("Audio", "SfxVolume", &FrontEndMenuManager.m_PrefsSfxVolume);
	ReadIniIfExists("Audio", "MusicVolume", &FrontEndMenuManager.m_PrefsMusicVolume);
	ReadIniIfExists("Audio", "MP3BoostVolume", &FrontEndMenuManager.m_PrefsMP3BoostVolume);
	ReadIniIfExists("Audio", "Radio", &FrontEndMenuManager.m_PrefsRadioStation);
#ifdef EXTERNAL_3D_SOUND
	ReadIniIfExists("Audio", "SpeakerType", &FrontEndMenuManager.m_PrefsSpeakers);
	ReadIniIfExists("Audio", "Provider", &FrontEndMenuManager.m_nPrefsAudio3DProviderIndex);
#endif
	ReadIniIfExists("Audio", "DynamicAcoustics", &FrontEndMenuManager.m_PrefsDMA);
	ReadIniIfExists("Display", "Brightness", &FrontEndMenuManager.m_PrefsBrightness);
	ReadIniIfExists("Display", "DrawDistance", &FrontEndMenuManager.m_PrefsLOD);
	ReadIniIfExists("Display", "Subtitles", &FrontEndMenuManager.m_PrefsShowSubtitles);
	ReadIniIfExists("Graphics", "AspectRatio", &FrontEndMenuManager.m_PrefsUseWideScreen);
	ReadIniIfExists("Graphics", "FrameLimiter", &FrontEndMenuManager.m_PrefsFrameLimiter);
	ReadPerformanceSetting("Graphics", "MaxFPS", RsGlobal.maxFPS, 1, 1000, RsGlobal.maxFPS);
#ifdef ANISOTROPIC_FILTERING
	gMaxAnisotropy = 0;
	ReadIniIfExists("Graphics", "MaxAnisotropy", &gMaxAnisotropy);
	if(gMaxAnisotropy < 0)
		gMaxAnisotropy = 0;
#endif
#ifdef LEGACY_MENU_OPTIONS
	ReadIniIfExists("Graphics", "VSync", &FrontEndMenuManager.m_PrefsVsyncDisp);
	ReadIniIfExists("Graphics", "Trails", &CMBlur::BlurOn);
#endif
	ReadIniIfExists("General", "SkinFile", FrontEndMenuManager.m_PrefsSkinFile, 256);
	ReadIniIfExists("Controller", "Method", &FrontEndMenuManager.m_ControlMethod);
	ReadIniIfExists("General", "Language", &FrontEndMenuManager.m_PrefsLanguage);
	ReadIniIfExists("Display", "ShowHud", &FrontEndMenuManager.m_PrefsShowHud);
	ReadIniIfExists("Display", "RadarMode", &FrontEndMenuManager.m_PrefsRadarMode);
	ReadIniIfExists("Display", "ShowLegends", &FrontEndMenuManager.m_PrefsShowLegends);

#ifdef EXTENDED_COLOURFILTER
	ReadIniIfExists("CustomPipesValues", "PostFXIntensity", &CPostFX::Intensity);
#endif
#ifdef EXTENDED_PIPELINES
	ReadIniIfExists("CustomPipesValues", "NeoVehicleShininess", &CustomPipes::VehicleShininess);
	ReadIniIfExists("CustomPipesValues", "NeoVehicleSpecularity", &CustomPipes::VehicleSpecularity);
	ReadIniIfExists("CustomPipesValues", "RimlightMult", &CustomPipes::RimlightMult);
	ReadIniIfExists("CustomPipesValues", "LightmapMult", &CustomPipes::LightmapMult);
	ReadIniIfExists("CustomPipesValues", "GlossMult", &CustomPipes::GlossMult);
#endif
	ReadIniIfExists("Rendering", "BackfaceCulling", &gBackfaceCulling);
	ReadPerformanceSetting("Performance", "IslandPrefetch", Performance::IslandPrefetch);
	ReadPerformanceSetting("Performance", "ReclaimMode", Performance::ReclaimMode,
	                       Performance::RECLAIM_STOCK, Performance::RECLAIM_RANKED);
	ReadPerformanceSetting("Performance", "StreamTime", Performance::StreamTime);
	ReadPerformanceSetting("Performance", "FramePacing", Performance::FramePacing);
	ReadPerformanceSetting("Performance", "DisplayTime", Performance::DisplayTime);
	ReadPerformanceSetting("Performance", "ScaleDebugMenu", Performance::ScaleDebugMenu);
	ReadPerformanceSetting("Performance", "CameraFixes", Performance::CameraFixes);
	ReadPerformanceSetting("Rendering", "LightCubes", Performance::LightCubes);
#if defined(FIX_BUGS) && defined(LIBRW) && defined(RW_D3D9)
	ReadIniIfExists("Rendering", "D3D9LowLatency", &gbD3D9LowLatency);
#endif
#ifdef EXTENDED_RENDER_DISTANCE
	ReadIniIfExists("Rendering", "AceDistantTraffic", &CDistantCars::gbEnabled);
#endif
#ifdef NEW_RENDERER
	ReadIniIfExists("Rendering", "NewRenderer", &gbNewRenderer);
#endif
#ifdef ACE_SKY_WEATHER
	ReadIniIfExists("Rendering", "AceSkyQuality", &CSkyFx::Quality);
	if(CSkyFx::Quality < CSkyFx::QUALITY_AUTO || CSkyFx::Quality > CSkyFx::QUALITY_HIGH)
		CSkyFx::Quality = CSkyFx::QUALITY_AUTO;
#endif
#ifdef ACE_LENS_FLARE
	ReadIniIfExists("Rendering", "AceLensFlare", &CLensFlare::Mode);
	if(CLensFlare::Mode < CLensFlare::MODE_OFF || CLensFlare::Mode > CLensFlare::MODE_FULL)
		CLensFlare::Mode = CLensFlare::MODE_FULL;
	ReadIniIfExists("Rendering", "AceLensFlareIntensity", &CLensFlare::Intensity);
	CLensFlare::Intensity = Clamp(CLensFlare::Intensity, 0.0f, 2.0f);
#endif
#ifdef ACE_GRASS
	ReadIniIfExists("Rendering", "AceGrass", &CGrass::Enable);
	ReadIniIfExists("Rendering", "AceGrassQuality", &CGrass::Quality);
	if(CGrass::Quality < CGrass::QUALITY_AUTO || CGrass::Quality > CGrass::QUALITY_HIGH)
		CGrass::Quality = CGrass::QUALITY_AUTO;
#endif

#ifdef PROPER_SCALING
	ReadIniIfExists("Draw", "ProperScaling", &CDraw::ms_bProperScaling);	
#endif
#ifdef FIX_RADAR
	ReadIniIfExists("Draw", "FixRadar", &CDraw::ms_bFixRadar);	
#endif
#ifdef FIX_SPRITES
	ReadIniIfExists("Draw", "FixSprites", &CDraw::ms_bFixSprites);	
#endif
#ifdef DRAW_GAME_VERSION_TEXT
	ReadIniIfExists("General", "DrawVersionText", &gbDrawVersionText);
#endif
#ifdef DEV_COORDS_HUD
	ReadIniIfExists("General", "DrawDevCoords", &gbDrawDevCoords);
#endif
#ifdef NO_MOVIES
	ReadIniIfExists("General", "NoMovies", &gbNoMovies);
#endif
#ifdef MODERN_TPS_COMBAT
	auto readTpsFloat = [](const char *key, float &dst, float fallback, float lo, float hi) {
		dst = fallback;
		mINI::INIMap<std::string> section = cfg.get("TpsCombat");
		if (!section.has(key))
			return;
		const std::string raw = section.get(key);
		const char *p = raw.c_str();
		while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')
			++p;
		if (*p == '\0') {
			debug("reVC.ini [TpsCombat] %s is empty; keeping default %.2f\n", key, fallback);
			return;
		}
		char *endPtr = nil;
		errno = 0;
		const float parsed = strtof(p, &endPtr);
		while (endPtr && (*endPtr == ' ' || *endPtr == '\t' || *endPtr == '\r' || *endPtr == '\n'))
			++endPtr;
		if (endPtr == p || (endPtr && *endPtr != '\0') || errno == ERANGE || !std::isfinite(parsed)) {
			debug("reVC.ini [TpsCombat] %s='%s' is invalid; keeping default %.2f\n", key, raw.c_str(), fallback);
			return;
		}
		dst = Clamp(parsed, lo, hi);
	};
	readTpsFloat("AdsSensMult", gTpsPrefs.adsSensMult, 0.80f, 0.25f, 1.50f);
	readTpsFloat("VerticalSensRatio", gTpsPrefs.verticalSensRatio, 1.00f, 0.40f, 1.50f);
	readTpsFloat("AimSmoothTimeMs", gTpsPrefs.aimSmoothTimeMs, 0.0f, 0.0f, 40.0f);
#endif
	{
		auto readRegenFloat = [](const char *key, float &dst, float fallback, float lo, float hi) {
			dst = fallback;
			mINI::INIMap<std::string> section = cfg.get("HealthRegen");
			if (!section.has(key))
				return;
			const std::string raw = section.get(key);
			const char *p = raw.c_str();
			while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')
				++p;
			if (*p == '\0')
				return;
			char *endPtr = nil;
			errno = 0;
			const float parsed = strtof(p, &endPtr);
			while (endPtr && (*endPtr == ' ' || *endPtr == '\t' || *endPtr == '\r' || *endPtr == '\n'))
				++endPtr;
			if (endPtr == p || (endPtr && *endPtr != '\0') || errno == ERANGE || !std::isfinite(parsed)) {
				debug("reVC.ini [HealthRegen] %s='%s' is invalid; keeping default %.2f\n", key, raw.c_str(), fallback);
				return;
			}
			dst = Clamp(parsed, lo, hi);
		};
		ReadIniIfExists("HealthRegen", "Enabled", &gHealthRegenPrefs.enabled);
		readRegenFloat("CapPercent", gHealthRegenPrefs.capPercent, 75.0f, 25.0f, 100.0f);
		readRegenFloat("DelaySec",   gHealthRegenPrefs.delaySec,    6.0f,  1.0f,  20.0f);
		readRegenFloat("RatePerSec", gHealthRegenPrefs.ratePerSec,  9.0f,  1.0f,  30.0f);
	}
	{
		auto readSlowMoFloat = [](const char *key, float &dst, float fallback, float lo, float hi) {
			dst = fallback;
			mINI::INIMap<std::string> section = cfg.get("SlowMo");
			if (!section.has(key))
				return;
			const std::string raw = section.get(key);
			const char *p = raw.c_str();
			while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')
				++p;
			if (*p == '\0')
				return;
			char *endPtr = nil;
			errno = 0;
			const float parsed = strtof(p, &endPtr);
			while (endPtr && (*endPtr == ' ' || *endPtr == '\t' || *endPtr == '\r' || *endPtr == '\n'))
				++endPtr;
			if (endPtr == p || (endPtr && *endPtr != '\0') || errno == ERANGE || !std::isfinite(parsed)) {
				debug("reVC.ini [SlowMo] %s='%s' is invalid; keeping default %.2f\n", key, raw.c_str(), fallback);
				return;
			}
			dst = Clamp(parsed, lo, hi);
		};
		ReadIniIfExists("SlowMo", "Enabled", &gSlowMoPrefs.enabled);
		readSlowMoFloat("TimeScale",      gSlowMoPrefs.timeScale,      0.35f, 0.20f,   0.75f);
		readSlowMoFloat("DurationSec",    gSlowMoPrefs.durationSec,   10.0f,  3.0f,   30.0f);
		readSlowMoFloat("RegenSec",       gSlowMoPrefs.regenSec,      30.0f,  5.0f,  120.0f);
		readSlowMoFloat("MinTriggerFrac", gSlowMoPrefs.minTriggerFrac, 0.15f, 0.05f,   0.50f);
		ReadIniIfExists("SlowMo", "FilterEnabled", &gSlowMoPrefs.filterEnabled);
		readSlowMoFloat("FilterStrength", gSlowMoPrefs.filterStrength, 1.0f,  0.0f,    2.0f);

		char keyBuf[32];
		if (ReadIniIfExists("SlowMo", "TriggerKey", keyBuf, sizeof(keyBuf))) {
			char *s = keyBuf;
			while (*s == ' ' || *s == '\t' || *s == '\r' || *s == '\n') ++s;
			size_t len = strlen(s);
			while (len > 0 && (s[len - 1] == ' ' || s[len - 1] == '\t' || s[len - 1] == '\r' || s[len - 1] == '\n'))
				s[--len] = '\0';
			gSlowMoPrefs.customKeyCode = 0;
			if (strcasecmp(s, "LALT") == 0) {
				gSlowMoPrefs.triggerKeyPreset = SLOWMO_KEY_LALT;
			} else if (strcasecmp(s, "G") == 0) {
				gSlowMoPrefs.triggerKeyPreset = SLOWMO_KEY_G;
			} else if (strcasecmp(s, "MMB") == 0 || strcasecmp(s, "MIDDLE") == 0) {
				gSlowMoPrefs.triggerKeyPreset = SLOWMO_KEY_MMB;
			} else if (strcasecmp(s, "B") == 0) {
				gSlowMoPrefs.triggerKeyPreset = SLOWMO_KEY_B;
			} else if (strcasecmp(s, "T") == 0) {
				gSlowMoPrefs.triggerKeyPreset = SLOWMO_KEY_T;
			} else if (strcasecmp(s, "RALT") == 0) {
				gSlowMoPrefs.triggerKeyPreset = SLOWMO_KEY_LALT;
				gSlowMoPrefs.customKeyCode = rsRALT;
			} else if (len == 1 && ((s[0] >= 'A' && s[0] <= 'Z') || (s[0] >= 'a' && s[0] <= 'z'))) {
				gSlowMoPrefs.triggerKeyPreset = SLOWMO_KEY_LALT;
				gSlowMoPrefs.customKeyCode = (s[0] >= 'a' && s[0] <= 'z') ? (s[0] - 'a' + 'A') : s[0];
			} else {
				debug("reVC.ini [SlowMo] TriggerKey='%s' is invalid; keeping default LALT\n", s);
				gSlowMoPrefs.triggerKeyPreset = SLOWMO_KEY_LALT;
			}
		}
	}

#ifdef CUSTOM_FRONTEND_OPTIONS
	bool migrate = cfg.get("FrontendOptions").size() != 0;
	for (int i = 0; i < MENUPAGES; i++) {
		for (int j = 0; j < NUM_MENUROWS; j++) {
			CMenuScreenCustom::CMenuEntry &option = aScreens[i].m_aEntries[j];
			if (option.m_Action == MENUACTION_NOTHING)
				break;
				
			// CFO check
			if (option.m_Action < MENUACTION_NOTHING && option.m_CFO->save) {
				// Migrate from old .ini to new .ini
				// Old values can only be int8, new ones can contain float if it is slider
				if (migrate && ReadIniIfExists("FrontendOptions", option.m_CFO->save, (int8*)option.m_CFO->value))
					cfg["FrontendOptions"].remove(option.m_CFO->save);
				else if (option.m_Action == MENUACTION_CFO_SLIDER)
					ReadIniIfExists(option.m_CFO->saveCat, option.m_CFO->save, (float*)option.m_CFO->value);
				else
					ReadIniIfExists(option.m_CFO->saveCat, option.m_CFO->save, (int8*)option.m_CFO->value);

				if (option.m_Action == MENUACTION_CFO_SELECT) {
#ifdef FIX_BUGS
					// an older or hand-edited ini can hold a value past the end of the list
					int8 *value = (int8*)option.m_CFO->value;
					if (option.m_CFOSelect->numRightTexts > 0) {
						const int32 clamped = Clamp((int32)*value, 0, (int32)option.m_CFOSelect->numRightTexts - 1);
						*value = (int8)clamped;
					}
					option.m_CFOSelect->lastSavedValue = option.m_CFOSelect->displayedValue = *value;
#else
					option.m_CFOSelect->lastSavedValue = option.m_CFOSelect->displayedValue = *(int8*)option.m_CFO->value;
#endif
				}
			}
		}
	}
#endif

	// Fetched in above block, but needs evaluation
#ifdef PED_CAR_DENSITY_SLIDERS
	const int32 maxSafePeds = Max((int32)DEFAULT_MAX_NUMBER_OF_PEDS, (int32)(NUMPEDS - NUMVEHICLES - 24));
	CPopulation::MaxNumberOfPedsInUse = Min((int32)(DEFAULT_MAX_NUMBER_OF_PEDS * CIniFile::PedNumberMultiplier), maxSafePeds);
	CPopulation::MaxNumberOfPedsInUseInterior = Min((int32)(DEFAULT_MAX_NUMBER_OF_PEDS_INTERIOR * CIniFile::PedNumberMultiplier), maxSafePeds);
	CCarCtrl::MaxNumberOfCarsInUse = Min((int32)(DEFAULT_MAX_NUMBER_OF_CARS * CIniFile::CarNumberMultiplier), (int32)(NUMVEHICLES - 24));
#endif

	return true;
}

void SaveINISettings()
{
#ifdef IMPROVED_VIDEOMODE
	StoreIni("VideoMode", "Width", FrontEndMenuManager.m_nPrefsWidth);
	StoreIni("VideoMode", "Height", FrontEndMenuManager.m_nPrefsHeight);
	StoreIni("VideoMode", "Depth", FrontEndMenuManager.m_nPrefsDepth);
	StoreIni("VideoMode", "Subsystem", FrontEndMenuManager.m_nPrefsSubsystem);
	// Windowed mode is loaded below in CUSTOM_FRONTEND_OPTIONS section
#else
	StoreIni("Graphics", "VideoMode", FrontEndMenuManager.m_nDisplayVideoMode);
#endif
	StoreIni("Controller", "HeadBob1stPerson", TheCamera.m_bHeadBob);
	StoreIni("Controller", "HorizantalMouseSens", TheCamera.m_fMouseAccelHorzntl);
	StoreIni("Controller", "InvertMouseVertically", MousePointerStateHelper.bInvertVertically);
	StoreIni("Controller", "DisableMouseSteering", CVehicle::m_bDisableMouseSteering);
	StoreIni("Controller", "Vibration", FrontEndMenuManager.m_PrefsUseVibration);
	StoreIni("Audio", "SfxVolume", FrontEndMenuManager.m_PrefsSfxVolume);
	StoreIni("Audio", "MusicVolume", FrontEndMenuManager.m_PrefsMusicVolume);
	StoreIni("Audio", "MP3BoostVolume", FrontEndMenuManager.m_PrefsMP3BoostVolume);
	StoreIni("Audio", "Radio", FrontEndMenuManager.m_PrefsRadioStation);
#ifdef EXTERNAL_3D_SOUND
	StoreIni("Audio", "SpeakerType", FrontEndMenuManager.m_PrefsSpeakers);
	StoreIni("Audio", "Provider", FrontEndMenuManager.m_nPrefsAudio3DProviderIndex);
#endif
	StoreIni("Audio", "DynamicAcoustics", FrontEndMenuManager.m_PrefsDMA);
	StoreIni("Display", "Brightness", FrontEndMenuManager.m_PrefsBrightness);
	StoreIni("Display", "DrawDistance", FrontEndMenuManager.m_PrefsLOD);
	StoreIni("Display", "Subtitles", FrontEndMenuManager.m_PrefsShowSubtitles);
	StoreIni("Graphics", "AspectRatio", FrontEndMenuManager.m_PrefsUseWideScreen);
#ifdef LEGACY_MENU_OPTIONS
	StoreIni("Graphics", "VSync", FrontEndMenuManager.m_PrefsVsyncDisp);
	StoreIni("Graphics", "Trails", CMBlur::BlurOn);
#endif
	StoreIni("Graphics", "FrameLimiter", FrontEndMenuManager.m_PrefsFrameLimiter);
	StoreIni("Graphics", "MaxFPS", int32(RsGlobal.maxFPS));
#ifdef ANISOTROPIC_FILTERING
	StoreIni("Graphics", "MaxAnisotropy", gMaxAnisotropy);
#endif
	StoreIni("General", "SkinFile", FrontEndMenuManager.m_PrefsSkinFile, 256);
	StoreIni("Controller", "Method", FrontEndMenuManager.m_ControlMethod);
	StoreIni("General", "Language", FrontEndMenuManager.m_PrefsLanguage);
	StoreIni("Display", "ShowHud", FrontEndMenuManager.m_PrefsShowHud);
	StoreIni("Display", "RadarMode", FrontEndMenuManager.m_PrefsRadarMode);
	StoreIni("Display", "ShowLegends", FrontEndMenuManager.m_PrefsShowLegends);

#ifdef EXTENDED_COLOURFILTER
	StoreIni("CustomPipesValues", "PostFXIntensity", CPostFX::Intensity);
#endif
#ifdef EXTENDED_PIPELINES
	StoreIni("CustomPipesValues", "NeoVehicleShininess", CustomPipes::VehicleShininess);
	StoreIni("CustomPipesValues", "NeoVehicleSpecularity", CustomPipes::VehicleSpecularity);
	StoreIni("CustomPipesValues", "RimlightMult", CustomPipes::RimlightMult);
	StoreIni("CustomPipesValues", "LightmapMult", CustomPipes::LightmapMult);
	StoreIni("CustomPipesValues", "GlossMult", CustomPipes::GlossMult);
#endif
	StoreIni("Rendering", "BackfaceCulling", gBackfaceCulling);
	StoreIni("Performance", "IslandPrefetch", Performance::IslandPrefetch);
	StoreIni("Performance", "ReclaimMode", Performance::ReclaimMode);
	StoreIni("Performance", "StreamTime", Performance::StreamTime);
	StoreIni("Performance", "FramePacing", Performance::FramePacing);
	StoreIni("Performance", "DisplayTime", Performance::DisplayTime);
	StoreIni("Performance", "ScaleDebugMenu", Performance::ScaleDebugMenu);
	StoreIni("Performance", "CameraFixes", Performance::CameraFixes);
	StoreIni("Rendering", "LightCubes", Performance::LightCubes);
#if defined(FIX_BUGS) && defined(LIBRW) && defined(RW_D3D9)
	StoreIni("Rendering", "D3D9LowLatency", gbD3D9LowLatency);
#endif
#ifdef EXTENDED_RENDER_DISTANCE
	StoreIni("Rendering", "AceDistantTraffic", CDistantCars::gbEnabled);
#endif
#ifdef NEW_RENDERER
	StoreIni("Rendering", "NewRenderer", gbNewRenderer);
#endif
#ifdef ACE_SKY_WEATHER
	StoreIni("Rendering", "AceSkyQuality", CSkyFx::Quality);
#endif
#ifdef ACE_LENS_FLARE
	StoreIni("Rendering", "AceLensFlare", CLensFlare::Mode);
	StoreIni("Rendering", "AceLensFlareIntensity", CLensFlare::Intensity);
#endif
#ifdef ACE_GRASS
	StoreIni("Rendering", "AceGrass", (int32)CGrass::Enable);
	StoreIni("Rendering", "AceGrassQuality", CGrass::Quality);
#endif

#ifdef PROPER_SCALING	
	StoreIni("Draw", "ProperScaling", CDraw::ms_bProperScaling);	
#endif
#ifdef FIX_RADAR
	StoreIni("Draw", "FixRadar", CDraw::ms_bFixRadar);
#endif
#ifdef FIX_SPRITES
	StoreIni("Draw", "FixSprites", CDraw::ms_bFixSprites);	
#endif
#ifdef DRAW_GAME_VERSION_TEXT
	StoreIni("General", "DrawVersionText", gbDrawVersionText);
#endif
#ifdef DEV_COORDS_HUD
	StoreIni("General", "DrawDevCoords", gbDrawDevCoords);
#endif
#ifdef NO_MOVIES
	StoreIni("General", "NoMovies", gbNoMovies);
#endif
#ifdef MODERN_TPS_COMBAT
	StoreIni("TpsCombat", "AdsSensMult", gTpsPrefs.adsSensMult);
	StoreIni("TpsCombat", "VerticalSensRatio", gTpsPrefs.verticalSensRatio);
	StoreIni("TpsCombat", "AimSmoothTimeMs", gTpsPrefs.aimSmoothTimeMs);
#endif
	StoreIni("HealthRegen", "Enabled", (uint8)(gHealthRegenPrefs.enabled ? 1 : 0));
	StoreIni("HealthRegen", "CapPercent", gHealthRegenPrefs.capPercent);
	StoreIni("HealthRegen", "DelaySec", gHealthRegenPrefs.delaySec);
	StoreIni("HealthRegen", "RatePerSec", gHealthRegenPrefs.ratePerSec);
	StoreIni("SlowMo", "Enabled", (uint8)(gSlowMoPrefs.enabled ? 1 : 0));
	StoreIni("SlowMo", "TimeScale", gSlowMoPrefs.timeScale);
	StoreIni("SlowMo", "DurationSec", gSlowMoPrefs.durationSec);
	StoreIni("SlowMo", "RegenSec", gSlowMoPrefs.regenSec);
	StoreIni("SlowMo", "MinTriggerFrac", gSlowMoPrefs.minTriggerFrac);
	StoreIni("SlowMo", "FilterEnabled", (uint8)(gSlowMoPrefs.filterEnabled ? 1 : 0));
	StoreIni("SlowMo", "FilterStrength", gSlowMoPrefs.filterStrength);
	{
		char keyOut[16];
		if (gSlowMoPrefs.customKeyCode == rsRALT) {
			strcpy(keyOut, "RALT");
		} else if (gSlowMoPrefs.customKeyCode >= 'A' && gSlowMoPrefs.customKeyCode <= 'Z') {
			keyOut[0] = (char)gSlowMoPrefs.customKeyCode;
			keyOut[1] = '\0';
		} else {
			static const char *kSlowMoIniKeys[] = { "LALT", "G", "MMB", "B", "T" };
			const int32 idx = Clamp(gSlowMoPrefs.triggerKeyPreset, 0, (int32)SLOWMO_KEY_COUNT - 1);
			strcpy(keyOut, kSlowMoIniKeys[idx]);
		}
		StoreIni("SlowMo", "TriggerKey", keyOut, sizeof(keyOut));
	}
#ifdef CUSTOM_FRONTEND_OPTIONS
	for (int i = 0; i < MENUPAGES; i++) {
		for (int j = 0; j < NUM_MENUROWS; j++) {
			CMenuScreenCustom::CMenuEntry &option = aScreens[i].m_aEntries[j];
			if (option.m_Action == MENUACTION_NOTHING)
				break;
				
			if (option.m_Action < MENUACTION_NOTHING && option.m_CFO->save) {
				if (option.m_Action == MENUACTION_CFO_SLIDER)
					StoreIni(option.m_CFO->saveCat, option.m_CFO->save, *(float*)option.m_CFO->value);
				else
					StoreIni(option.m_CFO->saveCat, option.m_CFO->save, *(int8*)option.m_CFO->value);
			}
		}
	}
#endif

	ini.write(cfg);
}

#endif

#ifdef DEBUGMENU
void WeaponCheat1();
void WeaponCheat2();
void WeaponCheat3();
void HealthCheat();
void VehicleCheat(int model);
void BlowUpCarsCheat();
void MayhemCheat();
void EverybodyAttacksPlayerCheat();
void WeaponsForAllCheat();
void FastTimeCheat();
void SlowTimeCheat();
void MoneyCheat();
void ArmourCheat();
void WantedLevelUpCheat();
void WantedLevelDownCheat();
void SunnyWeatherCheat();
void CloudyWeatherCheat();
void RainyWeatherCheat();
void FoggyWeatherCheat();
void FastWeatherCheat();
void OnlyRenderWheelsCheat();
void ChittyChittyBangBangCheat();
void StrongGripCheat();
void SpecialCarCheats();
void PickUpChicksCheat();

static int32 colourVehicleRef = -1;
static uint8 carCol1, carCol2;
static float menuTimeScale;
static char slowMoAltName[16] = "Left Alt";
static int16 menuCamera;

void
DebugMenuResetVehicleColours(int32 removedRef)
{
	if (removedRef == -1 || removedRef == colourVehicleRef) {
		colourVehicleRef = -1;
		carCol1 = carCol2 = 0;
	}
}

static CVehicle *
ColourVehicle()
{
	return colourVehicleRef >= 0 && CPools::GetVehiclePool() && !CReplay::IsPlayingBack()
		? CPools::GetVehicle(colourVehicleRef) : nil;
}

static void
ApplyVehicleColour(bool first)
{
	CVehicle *vehicle = ColourVehicle();
	if (!vehicle) {
		DebugMenuResetVehicleColours();
		DebugMenuNotice("Spawn a vehicle before editing its colours");
		return;
	}
	if (first)
		vehicle->m_currentColour1 = carCol1;
	else
		vehicle->m_currentColour2 = carCol2;
}

void
DebugMenuSyncValues()
{
	if (colourVehicleRef >= 0) {
		if (CVehicle *vehicle = ColourVehicle()) {
			carCol1 = vehicle->m_currentColour1;
			carCol2 = vehicle->m_currentColour2;
		} else
			DebugMenuResetVehicleColours();
	}
	menuTimeScale = CTimer::GetTimeScale();
	menuCamera = DebugCamMode == CCam::MODE_DEBUG ? 1 : 0;
	const int32 key = gSlowMoPrefs.customKeyCode;
	if (key >= 'A' && key <= 'Z') {
		slowMoAltName[0] = char(key);
		slowMoAltName[1] = '\0';
	} else
		strcpy(slowMoAltName, key == rsRALT ? "Right Alt" : "Left Alt");
}

static void
GiveExtendedWeapon(eWeaponType weapon, uint32 ammo)
{
	CPlayerPed *player = FindPlayerPed();
	if (!player || CReplay::IsPlayingBack())
		return;
	int32 slot = player->GiveWeapon(weapon, ammo);
	if (slot >= 0 && !player->bInVehicle)
		player->m_nSelectedWepSlot = slot;
}

void
SpawnCar(int id)
{
	CBaseModelInfo *pMi = id >= 0 && id < MODELINFOSIZE ? CModelInfo::GetModelInfo(id) : nil;
	if (!pMi || pMi->GetModelType() != MITYPE_VEHICLE || !FindPlayerPed() ||
	    CTimer::GetIsPaused() || CReplay::IsPlayingBack()) {
		DebugMenuNotice("Vehicle spawn unavailable");
		return;
	}
	if (!CPools::GetVehiclePool() || CPools::GetVehiclePool()->GetNoOfFreeSpaces() == 0) {
		DebugMenuNotice("Vehicle pool full");
		return;
	}

	CVector playerpos;
	CStreaming::RequestModel(id, 0);
	CStreaming::LoadAllRequestedModels(false);
	if(CStreaming::HasModelLoaded(id)){
		playerpos = FindPlayerCoors();
		int node;
		if(!CModelInfo::IsBoatModel(id)){
			node = ThePaths.FindNodeClosestToCoors(playerpos, 0, 100.0f, false, false);
			if(node < 0) {
				DebugMenuNotice("No road node nearby");
				return;
			}
		}

		CVehicle *v;
		if(CModelInfo::IsBoatModel(id))
			v = new CBoat(id, RANDOM_VEHICLE);
		else if(CModelInfo::IsBikeModel(id))
			v = new CBike(id, RANDOM_VEHICLE);
		else
			v = new CAutomobile(id, RANDOM_VEHICLE);

		if (!v) {
			DebugMenuNotice("Vehicle allocation failed");
			return;
		}
		v->bHasBeenOwnedByPlayer = true;

		if(CModelInfo::IsBoatModel(id))
			v->SetPosition(TheCamera.GetPosition() + TheCamera.GetForward()*15.0f);
		else
			v->SetPosition(ThePaths.m_pathNodes[node].GetPosition());

		v->GetMatrix().GetPosition().z += 4.0f;
		v->SetOrientation(0.0f, 0.0f, 3.49f);
		v->SetStatus(STATUS_ABANDONED);
		v->m_nDoorLock = CARLOCK_UNLOCKED;
		CWorld::Add(v);
		colourVehicleRef = CPools::GetVehicleRef(v);
	} else
		DebugMenuNotice("Vehicle model failed to load");
}

static void
SpawnNamedCar(const char *name)
{
	int id = -1;
	CModelInfo::GetModelInfo(name, &id);
	SpawnCar(id);
}

static void
SpawnRemoteVehicle(int id)
{
	if (id < 0 || id >= MODELINFOSIZE)
		return;
	CBaseModelInfo *pMi = CModelInfo::GetModelInfo(id);
	if (!pMi || pMi->GetModelType() != MITYPE_VEHICLE)
		return;

	CPlayerInfo &pi = CWorld::Players[CWorld::PlayerInFocus];
	if (pi.IsPlayerInRemoteMode() || pi.m_WBState != WBSTATE_PLAYING)
		return;
	if (CReplay::IsPlayingBack() || CCutsceneMgr::IsRunning() || CTheScripts::IsPlayerOnAMission())
		return;
	if (TheCamera.WhoIsInControlOfTheCamera != CAMCONTROL_GAME)
		return;
	if ((CPad::GetPad(0)->DisablePlayerControls & ~PLAYERCONTROL_DEBUGMENU) != PLAYERCONTROL_ENABLED)
		return;
#ifdef AIRPORT_SAFEHOUSE
	if (CPickups::IsAirportHangarMenuActive())
		return;
#endif
	if (CCarShowroom::IsMenuActive())
		return;
	CPlayerPed *ped = FindPlayerPed();
	if (!ped || ped->DyingOrDead() || ped->GetPedState() == PED_ARRESTED)
		return;
	if (ped->m_nPedState == PED_ANSWER_MOBILE || ped->m_nPedState == PED_SNIPER_MODE || ped->m_nPedState == PED_ROCKET_MODE)
		return;
	if (ped->bInVehicle) {
		CVehicle *curVeh = FindPlayerVehicle();
		if (!curVeh || curVeh->IsRealPlane() || curVeh->IsRealHeli() || curVeh->bIsInWater ||
		    curVeh->m_vecMoveSpeed.MagnitudeSqr() > SQR(0.08f))
			return;
	}
	if (!CPools::GetVehiclePool() || CPools::GetVehiclePool()->GetNoOfFreeSpaces() == 0)
		return;

	CStreaming::RequestModel(id, STREAMFLAGS_DEPENDENCY);
	CStreaming::LoadAllRequestedModels(false);
	if (CStreaming::HasModelLoaded(id)) {
		CVector basePos = ped->GetPosition();
		CVector targetPos = basePos + ped->GetForward() * 3.0f;
		CColPoint colPt;
		CEntity *hitEnt = nil;
		if (CWorld::ProcessLineOfSight(basePos + CVector(0.0f, 0.0f, 0.5f), targetPos + CVector(0.0f, 0.0f, 0.5f),
		    colPt, hitEnt, true, true, false, true, false, false, false)) {
			targetPos = basePos + (colPt.point - basePos) * 0.6f;
			targetPos.z = basePos.z;
		}
		float rot = ped->GetForward().Heading();
		if (CRemote::GivePlayerRemoteControlledCar(targetPos.x, targetPos.y, targetPos.z, rot, (uint16)id)) {
			CRemote::bFreeRoamMode = true;
			DebugMenuClose();
		}
	}
}

static void
StopRemoteVehicle(void)
{
	CPlayerInfo &pi = CWorld::Players[CWorld::PlayerInFocus];
	if (CRemote::bFreeRoamMode && pi.m_pRemoteVehicle && !pi.m_bInRemoteMode)
		CRemote::TakeRemoteControlledCarFromPlayer(false);
	DebugMenuClose();
}

static void
FixCar(void)
{
	CVehicle *veh = FindPlayerVehicle();
	if(veh == nil)
		return;
	veh->m_fHealth = 1000.0f;
	if(veh->IsCar()){
		((CAutomobile*)veh)->Damage.SetEngineStatus(0);
		((CAutomobile*)veh)->Fix();
	}else if(veh->IsBike()){
		((CBike*)veh)->Fix();
	}
}

#ifdef MAP_ENHANCEMENTS
static void
TeleportToWaypoint(void)
{
	const int index = CRadar::GetActualBlipArrayIndex(CRadar::TargetMarkerId);
	const CVector &marker = CRadar::TargetMarkerPos;
	if (index < 0 || !CRadar::ms_RadarTrace[index].m_bInUse ||
	    CRadar::ms_RadarTrace[index].m_eRadarSprite != RADAR_SPRITE_WAYPOINT ||
	    !(marker.x >= WORLD_MIN_X && marker.x < WORLD_MAX_X && marker.y >= WORLD_MIN_Y && marker.y < WORLD_MAX_Y)) {
		DebugMenuNotice("Set a valid map waypoint first");
		return;
	}
	if (!FindPlayerPed() || CWorld::Players[CWorld::PlayerInFocus].IsPlayerInRemoteMode() ||
	    !FindPlayerEntity() || CReplay::IsPlayingBack() || CTimer::GetIsPaused()) {
		DebugMenuNotice("Teleport unavailable");
		return;
	}
	const CVector origin = FindPlayerEntity()->GetPosition();
	CVector pos(marker.x, marker.y, 0.0f);
	CStreaming::LoadScene(pos);
	CStreaming::LoadSceneCollision(pos);
	bool found = false;
	const float ground = CWorld::FindGroundZFor3DCoord(pos.x, pos.y, 1000.0f, &found);
	CEntity *entity = FindPlayerPed() ? FindPlayerEntity() : nil;
	if (!found || !std::isfinite(ground) || !entity) {
		CStreaming::LoadScene(origin);
		CStreaming::LoadSceneCollision(origin);
		DebugMenuNotice("No valid ground - teleport cancelled");
		return;
	}
	pos.z = ground + entity->GetDistanceFromCentreOfMassToBaseOfModel();
	entity->Teleport(pos);
}
#endif

static void
SwitchCarCollision(void)
{
	if (FindPlayerVehicle() && FindPlayerVehicle()->IsCar())
		FindPlayerVehicle()->bUsesCollision = !FindPlayerVehicle()->bUsesCollision;
}

static void
ToggleComedy(void)
{
	CVehicle *veh = FindPlayerVehicle();
	if(veh == nil)
		return;
	veh->bComedyControls = !veh->bComedyControls;
}

static void
PlaceOnRoad(void)
{
	CVehicle *veh = FindPlayerVehicle();
	if(veh == nil)
		return;

	if(veh->IsCar())
		((CAutomobile*)veh)->PlaceOnRoadProperly();
}

static void
ResetCamStatics(void)
{
	TheCamera.Cams[TheCamera.ActiveCam].ResetStatics = true;
}

#ifdef MISSION_SWITCHER
int8 nextMissionToSwitch = 0;
static void
SwitchToMission(void)
{
	CTheScripts::SwitchToMission(nextMissionToSwitch);
}
#endif

static const char *carnames[] = {
	"landstal", "idaho", "stinger", "linerun", "peren", "sentinel", "rio", "firetruk", "trash", "stretch", "manana",
	"infernus", "voodoo", "pony", "mule", "cheetah", "ambulan", "fbicar", "moonbeam", "esperant", "taxi", "washing",
	"bobcat", "mrwhoop", "bfinject", "hunter", "police", "enforcer", "securica", "banshee", "predator", "bus",
	"rhino", "barracks", "cuban", "chopper", "angel", "coach", "cabbie", "stallion", "rumpo", "rcbandit", "romero",
	"packer", "sentxs", "admiral", "squalo", "seaspar", "pizzaboy", "gangbur", "airtrain", "deaddodo", "speeder",
	"reefer", "tropic", "flatbed", "yankee", "caddy", "zebra", "topfun", "skimmer", "pcj600", "faggio", "freeway",
	"rcbaron", "rcraider", "glendale", "oceanic", "sanchez", "sparrow", "patriot", "lovefist", "coastg", "dinghy",
	"hermes", "sabre", "sabretur", "pheonix", "walton", "regina", "comet", "deluxo", "burrito", "spand", "marquis",
	"baggage", "kaufman", "maverick", "vcnmav", "rancher", "fbiranch", "virgo", "greenwoo", "jetmax", "hotring",
	"sandking", "blistac", "polmav", "boxville", "benson", "mesa", "rcgoblin", "hotrina", "hotrinb",
	"bloodra", "bloodrb", "vicechee"
};

static CTweakVar** TweakVarsList;
static int TweakVarsListSize = -1;
static bool bAddTweakVarsNow = false;
static const char *pTweakVarsDefaultPath = NULL;

void CTweakVars::Add(CTweakVar *var)
{
	if(TweakVarsListSize == -1) {
		TweakVarsList = (CTweakVar**)malloc(64 * sizeof(CTweakVar*));
		TweakVarsListSize = 0;
	}
	if(TweakVarsListSize > 63)
		TweakVarsList = (CTweakVar**) realloc(TweakVarsList, (TweakVarsListSize + 1) * sizeof(CTweakVar*));

	TweakVarsList[TweakVarsListSize++] = var;
//	TweakVarsList.push_back(var);
	
	if ( bAddTweakVarsNow )
		var->AddDBG(pTweakVarsDefaultPath);
}

void CTweakVars::AddDBG(const char *path)
{
	pTweakVarsDefaultPath = path;

	for(int i = 0; i < TweakVarsListSize; ++i)
		TweakVarsList[i]->AddDBG(pTweakVarsDefaultPath);
	
	bAddTweakVarsNow = true;
}

void CTweakSwitch::AddDBG(const char *path)
{		
	DebugMenuEntry *e = DebugMenuAddVar(m_pPath == NULL ? path : m_pPath, m_pVarName, (int32_t *)m_pIntVar, m_pFunc, 1, m_nMin, m_nMax, m_aStr);
	DebugMenuEntrySetWrap(e, true);
}
	
void CTweakFunc::AddDBG  (const char *path) { DebugMenuAddCmd     (m_pPath == NULL ? path : m_pPath, m_pVarName, m_pFunc); }
void CTweakBool::AddDBG  (const char *path) { DebugMenuAddVarBool8(m_pPath == NULL ? path : m_pPath, m_pVarName, (int8_t *)m_pBoolVar,  NULL); }
void CTweakInt8::AddDBG  (const char *path) { DebugMenuAddVar     (m_pPath == NULL ? path : m_pPath, m_pVarName, (int8_t *)m_pIntVar,   NULL, m_nStep, m_nLoawerBound, m_nUpperBound, NULL); }
void CTweakUInt8::AddDBG (const char *path) { DebugMenuAddVar     (m_pPath == NULL ? path : m_pPath, m_pVarName, (uint8_t *)m_pIntVar,  NULL, m_nStep, m_nLoawerBound, m_nUpperBound, NULL); }
void CTweakInt16::AddDBG (const char *path) { DebugMenuAddVar     (m_pPath == NULL ? path : m_pPath, m_pVarName, (int16_t *)m_pIntVar,  NULL, m_nStep, m_nLoawerBound, m_nUpperBound, NULL); }
void CTweakUInt16::AddDBG(const char *path) { DebugMenuAddVar     (m_pPath == NULL ? path : m_pPath, m_pVarName, (uint16_t *)m_pIntVar, NULL, m_nStep, m_nLoawerBound, m_nUpperBound, NULL); }
void CTweakInt32::AddDBG (const char *path) { DebugMenuAddVar     (m_pPath == NULL ? path : m_pPath, m_pVarName, (int32_t *)m_pIntVar,  NULL, m_nStep, m_nLoawerBound, m_nUpperBound, NULL); }
void CTweakUInt32::AddDBG(const char *path) { DebugMenuAddVar     (m_pPath == NULL ? path : m_pPath, m_pVarName, (uint32_t *)m_pIntVar, NULL, m_nStep, m_nLoawerBound, m_nUpperBound, NULL); }
void CTweakFloat::AddDBG (const char *path) { DebugMenuAddVar     (m_pPath == NULL ? path : m_pPath, m_pVarName, (float *)m_pIntVar,    NULL, m_nStep, m_nLoawerBound, m_nUpperBound); }

/*
static const char *wt[] = {
			"Sunny", "Cloudy", "Rainy", "Foggy"
		};

SETTWEAKPATH("TEST");		
TWEAKSWITCH(CWeather::NewWeatherType, 0, 3, wt, NULL);
*/

void
switchWeather(void)
{
	CWeather::StreamAfterRainTimer = 0;
	if (CWeather::NewWeatherType != WEATHER_RAINY && CWeather::NewWeatherType != WEATHER_HURRICANE)
		CWeather::Rain = 0.0f;
	else if (CWeather::Rain < 0.5f)
		CWeather::Rain = 0.5f;
#ifdef ACE_SKY_WEATHER
	CSkyFx::SnapRain();
#endif
}


void
DebugMenuPopulate(void)
{
#if defined(MODERN_TPS_COMBAT) && defined(DEBUGMENU)
	CPedIK::RegisterWeaponSupportDebugMenu();
	DebugMenuAddVar("TPS Combat", "ADS Sensitivity Mult", &gTpsPrefs.adsSensMult, nil, 0.05f, 0.25f, 1.50f);
	DebugMenuAddVar("TPS Combat", "Vertical / Horizontal Ratio", &gTpsPrefs.verticalSensRatio, nil, 0.05f, 0.40f, 1.50f);
	DebugMenuAddVar("TPS Combat", "ADS Smooth Time (ms)", &gTpsPrefs.aimSmoothTimeMs, nil, 1.0f, 0.0f, 40.0f);
	DebugMenuAddCmd("TPS Combat", "Reset Aim Defaults", []() {
		gTpsPrefs.adsSensMult = 0.80f;
		gTpsPrefs.verticalSensRatio = 1.00f;
		gTpsPrefs.aimSmoothTimeMs = 0.0f;
	});
#ifdef LOAD_INI_SETTINGS
	DebugMenuAddCmd("TPS Combat", "Save Settings to reVC.ini", SaveINISettings);
#endif
#endif
#ifdef DEBUGMENU
	DebugMenuAddVarBool8("Gameplay", "Auto Health Regen", &gHealthRegenPrefs.enabled, nil);
	DebugMenuAddVar("Gameplay", "Health Regen Cap (%)", &gHealthRegenPrefs.capPercent, nil, 5.0f, 25.0f, 100.0f);
	DebugMenuAddVar("Gameplay", "Health Regen Delay (s)", &gHealthRegenPrefs.delaySec, nil, 0.5f, 1.0f, 20.0f);
	DebugMenuAddVar("Gameplay", "Health Regen Rate (HP/s)", &gHealthRegenPrefs.ratePerSec, nil, 1.0f, 1.0f, 30.0f);
	DebugMenuAddCmd("Gameplay", "Reset Health Regen Defaults", []() {
		gHealthRegenPrefs = CHealthRegenPrefs{};
	});
#ifdef LOAD_INI_SETTINGS
	DebugMenuAddCmd("Gameplay", "Save Health Regen to reVC.ini", SaveINISettings);
#endif
	{
		static const char *kSlowMoKeyNames[] = { slowMoAltName, "G", "Middle Mouse", "B", "T" };
		DebugMenuAddVarBool8("Gameplay", "Slow-Mo Enabled", &gSlowMoPrefs.enabled, nil);
		DebugMenuEntry *eKey = DebugMenuAddVar("Gameplay", "Slow-Mo Trigger Key", &gSlowMoPrefs.triggerKeyPreset,
			[]() { gSlowMoPrefs.customKeyCode = 0; }, 1, 0, (int32)SLOWMO_KEY_COUNT - 1, kSlowMoKeyNames);
		DebugMenuEntrySetWrap(eKey, true);
		DebugMenuAddVar("Gameplay", "Slow-Mo Scale", &gSlowMoPrefs.timeScale, nil, 0.05f, 0.20f, 0.75f);
		DebugMenuAddVar("Gameplay", "Slow-Mo Duration (s)", &gSlowMoPrefs.durationSec, nil, 1.0f, 3.0f, 30.0f);
		DebugMenuAddVar("Gameplay", "Slow-Mo Regen (s)", &gSlowMoPrefs.regenSec, nil, 5.0f, 5.0f, 120.0f);
		DebugMenuAddVarBool8("Gameplay", "Slow-Mo Screen Filter", &gSlowMoPrefs.filterEnabled, nil);
		DebugMenuAddVar("Gameplay", "Slow-Mo Filter Strength", &gSlowMoPrefs.filterStrength, nil, 0.1f, 0.0f, 2.0f);
		DebugMenuAddCmd("Gameplay", "Refill Slow-Mo Energy", []() {
			CPlayerInfo::RefillSlowMoFromPickup();
		});
		DebugMenuAddCmd("Gameplay", "Reset Slow-Mo Defaults", []() {
			gSlowMoPrefs = CSlowMoPrefs{};
		});
#ifdef LOAD_INI_SETTINGS
		DebugMenuAddCmd("Gameplay", "Save Slow-Mo to reVC.ini", SaveINISettings);
#endif
	}
#endif
#ifdef DEBUGMENU
	CGameHooks::RegisterDebugMenus();
#endif
	if(1){
		static const char *weathers[] = {
			"Sunny", "Cloudy", "Rainy", "Foggy", "Extrasunny", "Stormy"
		};
		static const char *extracols[] = {
			"1 - Malibu club",
			"2 - Strib club",
			"3 - Hotel",
			"4 - Bank",
			"5 - Police HQ",
			"6 - Mall",
			"7 - Rifle Range",
			"8 - Mansion",
			"9 - Dirt ring",
			"10 - Blood ring",
			"11 - Hot ring",
			"12 - Concert hall",
			"13 - Auntie Poulets",
			"14 - Intro at docks",
			"15 - Biker bar",
			"16 - Intro cafe",
			"17 - Studio",
			"18", "19", "20", "21", "22", "23", "24"
		};
		DebugMenuEntry *e;
		e = DebugMenuAddVar("Time & Weather", "Current Hour", &CClock::GetHoursRef(), nil, 1, 0, 23, nil);
		DebugMenuEntrySetWrap(e, true);
		e = DebugMenuAddVar("Time & Weather", "Current Minute", &CClock::GetMinutesRef(),
			[](){ CWeather::InterpolationValue = CClock::GetMinutes()/60.0f; }, 1, 0, 59, nil);
			DebugMenuEntrySetWrap(e, true);
		e = DebugMenuAddVar("Time & Weather", "Old Weather", (int16*)&CWeather::OldWeatherType, switchWeather, 1, 0, 5, weathers);
		DebugMenuEntrySetWrap(e, true);
		e = DebugMenuAddVar("Time & Weather", "New Weather", (int16*)&CWeather::NewWeatherType, switchWeather, 1, 0, 5, weathers);
		DebugMenuEntrySetWrap(e, true);
		DebugMenuAddVarBool32("Time & Weather", "Extracolours On", &CTimeCycle::m_bExtraColourOn, nil);
		DebugMenuAddVar("Time & Weather", "Extracolour", &CTimeCycle::m_ExtraColour, nil, 1, 0, 23, extracols);
		DebugMenuAddVar("Time & Weather", "Time scale", &menuTimeScale, []() {
			CTimer::SetTimeScale(Abs(menuTimeScale - 1.0f) <= 0.00001f ? 1.0f : menuTimeScale);
		}, 0.1f, 0.0f, 10.0f);
		DebugMenuAddCmd("Time & Weather", "Normal speed", []() { CTimer::SetTimeScale(1.0f); });

		DebugMenuAddCmd("Cheats", "Weapon set 1", WeaponCheat1);
		DebugMenuAddCmd("Cheats", "Weapon set 2", WeaponCheat2);
		DebugMenuAddCmd("Cheats", "Weapon set 3", WeaponCheat3);
		DebugMenuAddCmd("Cheats", "Give M249 SAW", []() { GiveExtendedWeapon(WEAPONTYPE_M249, 300); });
		DebugMenuAddCmd("Cheats", "Give M16A1", []() { GiveExtendedWeapon(WEAPONTYPE_M16A1, 120); });
		DebugMenuAddCmd("Cheats", "Money", MoneyCheat);
		DebugMenuAddCmd("Cheats", "Health", HealthCheat);
		DebugMenuAddCmd("Cheats", "Wanted level up", WantedLevelUpCheat);
		DebugMenuAddCmd("Cheats", "Wanted level down", WantedLevelDownCheat);
		DebugMenuAddCmd("Cheats", "Tank", []() { VehicleCheat(MI_RHINO); });
		DebugMenuAddCmd("Cheats", "Blow up cars", BlowUpCarsCheat);
		DebugMenuAddCmd("Cheats", "Mayhem", MayhemCheat);
		DebugMenuAddCmd("Cheats", "Everybody attacks player", EverybodyAttacksPlayerCheat);
		DebugMenuAddCmd("Cheats", "Weapons for all", WeaponsForAllCheat);
		DebugMenuAddCmd("Cheats", "Fast time", FastTimeCheat);
		DebugMenuAddCmd("Cheats", "Slow time", SlowTimeCheat);
		DebugMenuAddCmd("Cheats", "Armour", ArmourCheat);
		DebugMenuAddCmd("Cheats", "Sunny weather", SunnyWeatherCheat);
		DebugMenuAddCmd("Cheats", "Cloudy weather", CloudyWeatherCheat);
		DebugMenuAddCmd("Cheats", "Rainy weather", RainyWeatherCheat);
		DebugMenuAddCmd("Cheats", "Foggy weather", FoggyWeatherCheat);
		DebugMenuAddCmd("Cheats", "Fast weather", FastWeatherCheat);
		DebugMenuAddCmd("Cheats", "Only render wheels", OnlyRenderWheelsCheat);
		DebugMenuAddCmd("Cheats", "Chitty chitty bang bang", ChittyChittyBangBangCheat);
		DebugMenuAddCmd("Cheats", "Strong grip", StrongGripCheat);
		DebugMenuAddCmd("Cheats", "Special car", SpecialCarCheats);
		DebugMenuAddCmd("Cheats", "Pickup chicks", PickUpChicksCheat);

		static int spawnCarId = MI_LANDSTAL;
		e = DebugMenuAddVar("Spawn", "Spawn Car ID", &spawnCarId, nil, 1, MI_LANDSTAL, MI_VICECHEE, carnames);
		DebugMenuEntrySetWrap(e, true);
		DebugMenuAddCmd("Spawn", "Spawn Car", [](){
			if(spawnCarId == MI_CHOPPER ||
			   spawnCarId == MI_AIRTRAIN ||
			   spawnCarId == MI_DEADDODO)
				return;
			SpawnCar(spawnCarId);
		});
		DebugMenuAddVar("Spawn", "First colour", &carCol1, []() { ApplyVehicleColour(true); }, 1, 0, 255, nil);
		DebugMenuAddVar("Spawn", "Second colour", &carCol2, []() { ApplyVehicleColour(false); }, 1, 0, 255, nil);
		DebugMenuAddCmd("Spawn", "Spawn Stinger", [](){ SpawnCar(MI_STINGER); });
		DebugMenuAddCmd("Spawn", "Spawn Infernus", [](){ SpawnCar(MI_INFERNUS); });
		DebugMenuAddCmd("Spawn", "Spawn Countach", [](){ SpawnNamedCar("cntach"); });
		DebugMenuAddCmd("Collection", "Lamborghini Countach", [](){ SpawnNamedCar("cntach"); });
		DebugMenuAddCmd("Collection", "Ferrari Testarossa", [](){ SpawnNamedCar("tstar86"); });
		DebugMenuAddCmd("Collection", "Mitsubishi Starion", [](){ SpawnNamedCar("starion"); });
		DebugMenuAddCmd("Collection", "BMW 535i", [](){ SpawnNamedCar("bmw535"); });
		DebugMenuAddCmd("Collection", "Jeep Cherokee", [](){ SpawnNamedCar("cherok"); });
		DebugMenuAddCmd("Collection", "Dodge Charger Stock", [](){ SpawnNamedCar("chgstock"); });
		DebugMenuAddCmd("Collection", "Fiat 131 Abarth", [](){ SpawnNamedCar("fiat131"); });
		DebugMenuAddCmd("Collection", "Lamborghini Jalpa", [](){ SpawnNamedCar("jalpa"); });
		DebugMenuAddCmd("Collection", "Ford GT40", [](){ SpawnNamedCar("gt40"); });
		DebugMenuAddCmd("Collection", "Scarface Roller", [](){ SpawnNamedCar("roller"); });
		DebugMenuAddCmd("Collection", "Dodge Challenger 1970", [](){ SpawnNamedCar("chall70"); });
		DebugMenuAddCmd("Collection", "Porsche 550 Spyder", [](){ SpawnNamedCar("spy550"); });
		DebugMenuAddCmd("Collection", "BMW M1 E26 (1979)", [](){ SpawnNamedCar("bmwm1"); });
		DebugMenuAddCmd("Collection", "Porsche 911 Turbo 930", [](){ SpawnNamedCar("p911t"); });
		DebugMenuAddCmd("Collection", "Chevrolet Corvette C3 (1969)", [](){ SpawnNamedCar("corvc3"); });
		DebugMenuAddCmd("Collection", "Ford E-150 Econoline Van", [](){ SpawnNamedCar("forde150"); });
		DebugMenuAddCmd("Collection", "Chevrolet El Camino (1973)", [](){ SpawnNamedCar("elcamino"); });
		DebugMenuAddCmd("Collection", "Plymouth Station Wagon (1965)", [](){ SpawnNamedCar("plym65"); });
		DebugMenuAddCmd("Collection", "Shelby GT500KR (1968)", [](){ SpawnNamedCar("gt500kr"); });
		DebugMenuAddCmd("Collection", "Dodge Dart Demon 340 (1971)", [](){ SpawnNamedCar("dart71"); });
		DebugMenuAddCmd("Collection", "Toyota Sprinter Trueno AE86", [](){ SpawnNamedCar("ae86"); });
		DebugMenuAddCmd("Collection", "Mercedes-Benz 560 SEL (W126)", [](){ SpawnNamedCar("mb560sel"); });
		DebugMenuAddCmd("Collection", "Chevrolet Blazer K5 (1986)", [](){ SpawnNamedCar("blazerk5"); });
		DebugMenuAddCmd("Collection", "Ferrari 288 GTO (1984)", [](){ SpawnNamedCar("f288gto"); });
		DebugMenuAddCmd("Collection", "Oldsmobile 442 (1970)", [](){ SpawnNamedCar("olds442"); });
		DebugMenuAddCmd("Collection", "Renault 11 GTL (1983)", [](){ SpawnNamedCar("ren11"); });
		DebugMenuAddCmd("Collection", "Pontiac Firebird Trans Am (1977)", [](){ SpawnNamedCar("transam"); });
		DebugMenuAddCmd("Collection", "Lotus Esprit S3 (1981)", [](){ SpawnNamedCar("esprits3"); });
		DebugMenuAddCmd("Collection", "Mazda RX-7 (FD3S)", [](){ SpawnNamedCar("rx7fd"); });
		DebugMenuAddCmd("Collection", "Nissan Fairlady Z 300ZX (Z31)", [](){ SpawnNamedCar("z31zx"); });
		DebugMenuAddCmd("Collection", "Shelby AC Cobra 427 (1965)", [](){ SpawnNamedCar("cobra427"); });
		DebugMenuAddCmd("Collection", "Porsche 959 (1986)", [](){ SpawnNamedCar("p959"); });
		DebugMenuAddCmd("Collection", "Chevrolet Silverado K-10 (1986)", [](){ SpawnNamedCar("silvk10"); });
		DebugMenuAddCmd("Collection", "Ford Bronco (1980)", [](){ SpawnNamedCar("bronco80"); });
		DebugMenuAddCmd("Collection", "Lamborghini Miura P400 SV", [](){ SpawnNamedCar("miura"); });
		DebugMenuAddCmd("Collection", "Chevrolet Camaro SS 350 (1969)", [](){ SpawnNamedCar("camaro69"); });
		DebugMenuAddCmd("Collection", "M1025 HMMWV", [](){ SpawnNamedCar("m1025"); });
		DebugMenuAddCmd("Collection", "M939A2 Truck", [](){ SpawnNamedCar("m939"); });
		DebugMenuAddCmd("Collection", "M1A1HA Abrams", [](){ SpawnNamedCar("m1a1"); });
		DebugMenuAddCmd("Collection", "M2 Bradley IFV", [](){ SpawnNamedCar("m2a2"); });
		DebugMenuAddCmd("Collection", "HVY LAV-150 Commando", [](){ SpawnNamedCar("lav150"); });
		DebugMenuAddCmd("Collection", "Nagasaki Dinghy (RHIB)", [](){ SpawnNamedCar("dinghy4"); });
		DebugMenuAddCmd("Collection", "Jeep Wrangler '88", [](){ SpawnNamedCar("wrang88"); });
		DebugMenuAddCmd("Collection", "Cadillac Fleetwood '84", [](){ SpawnNamedCar("fleet84"); });
		DebugMenuAddCmd("Collection", "Merryweather LAV-150", [](){ SpawnNamedCar("mwapc"); });
		DebugMenuAddCmd("Collection", "Merryweather Wrangler", [](){ SpawnNamedCar("mwjeep"); });
		DebugMenuAddCmd("Collection", "BRDM-2 Strela-1M (SAM)", [](){ SpawnNamedCar("brdm2sam"); });
		DebugMenuAddCmd("Spawn", "Spawn Cheetah", [](){ SpawnCar(MI_CHEETAH); });
		DebugMenuAddCmd("Spawn", "Spawn Phoenix", [](){ SpawnCar(MI_PHEONIX); });
		DebugMenuAddCmd("Spawn", "Spawn Banshee", [](){ SpawnCar(MI_BANSHEE); });
		DebugMenuAddCmd("Spawn", "Spawn Esperanto", [](){ SpawnCar(MI_ESPERANT); });
		DebugMenuAddCmd("Spawn", "Spawn Stallion", [](){ SpawnCar(MI_STALLION); });
		DebugMenuAddCmd("Spawn", "Spawn Admiral", [](){ SpawnCar(MI_ADMIRAL); });
		DebugMenuAddCmd("Spawn", "Spawn Washington", [](){ SpawnCar(MI_WASHING); });
		DebugMenuAddCmd("Spawn", "Spawn Taxi", [](){ SpawnCar(MI_TAXI); });
		DebugMenuAddCmd("Spawn", "Spawn Police", [](){ SpawnCar(MI_POLICE); });
		DebugMenuAddCmd("Spawn", "Spawn Enforcer", [](){ SpawnCar(MI_ENFORCER); });
		DebugMenuAddCmd("Spawn", "Spawn Cuban", [](){ SpawnCar(MI_CUBAN); });
		DebugMenuAddCmd("Spawn", "Spawn Voodoo", [](){ SpawnCar(MI_VOODOO); });
		DebugMenuAddCmd("Spawn", "Spawn BF injection", [](){ SpawnCar(MI_BFINJECT); });
		DebugMenuAddCmd("Spawn", "Spawn Maverick", [](){ SpawnCar(MI_MAVERICK); });
		DebugMenuAddCmd("Spawn", "Spawn Police Maverick", [](){ SpawnCar(MI_POLMAV); });
		DebugMenuAddCmd("Spawn", "Spawn VCN Maverick", [](){ SpawnCar(MI_VCNMAV); });
		DebugMenuAddCmd("Spawn", "Spawn Sparrow", [](){ SpawnCar(MI_SPARROW); });
		DebugMenuAddCmd("Spawn", "Spawn Sea Sparrow", [](){ SpawnCar(MI_SEASPAR); });
		DebugMenuAddCmd("Spawn", "Spawn Hunter", [](){ SpawnCar(MI_HUNTER); });
		DebugMenuAddCmd("Spawn", "Spawn UH-60 Black Hawk", [](){ SpawnCar(MI_UH60); });
		DebugMenuAddCmd("Spawn", "Spawn AH-6 Little Bird", [](){ SpawnCar(MI_AH6); });
		DebugMenuAddCmd("Spawn", "Spawn RC Goblin (Remote)", [](){ SpawnRemoteVehicle(MI_RCGOBLIN); });
		DebugMenuAddCmd("Spawn", "Spawn RC Raider (Remote)", [](){ SpawnRemoteVehicle(MI_RCRAIDER); });
		DebugMenuAddCmd("Spawn", "Stop RC Remote", StopRemoteVehicle);
		DebugMenuAddCmd("Spawn", "Spawn Rhino", [](){ SpawnCar(MI_RHINO); });
		DebugMenuAddCmd("Spawn", "Spawn Firetruck", [](){ SpawnCar(MI_FIRETRUCK); });
		DebugMenuAddCmd("Spawn", "Spawn Predator", [](){ SpawnCar(MI_PREDATOR); });
		DebugMenuAddCmd("Spawn", "Spawn PCJ 600", [](){ SpawnCar(MI_PCJ600); });
		DebugMenuAddCmd("Spawn", "Spawn Faggio", [](){ SpawnCar(MI_FAGGIO); });
		DebugMenuAddCmd("Spawn", "Spawn Freeway", [](){ SpawnCar(MI_FREEWAY); });
		DebugMenuAddCmd("Spawn", "Spawn Squalo", [](){ SpawnCar(MI_SQUALO); });
		DebugMenuAddCmd("Spawn", "Spawn Skimmer", [](){ SpawnCar(MI_SKIMMER); });
		DebugMenuAddCmd("Spawn", "Spawn F-16 Fighter", [](){ SpawnCar(MI_FIGHTER); });
		DebugMenuAddCmd("Spawn", "Spawn Cessna 152 (Dodo)", [](){ SpawnCar(MI_DODO); });
		DebugMenuAddCmd("Spawn", "Spawn F-18 Hornet", [](){ SpawnCar(MI_F18); });
		DebugMenuAddCmd("Spawn", "Spawn Su-27 Flanker", [](){ SpawnCar(MI_SU27); });
		DebugMenuAddCmd("Spawn", "Spawn MiG-29 Fulcrum", [](){ SpawnCar(MI_MIG29); });
		DebugMenuAddCmd("Spawn", "Spawn Shamal Business Jet", [](){ SpawnCar(MI_SHAMAL); });
		DebugMenuAddCmd("Spawn", "Spawn Su-25 Frogfoot", [](){ SpawnCar(MI_SU25); });
		DebugMenuAddCmd("Spawn", "Spawn F-5F Tiger II", [](){ SpawnCar(MI_F5F); });
		DebugMenuAddCmd("Spawn", "Spawn F-15E Strike Eagle", [](){ SpawnCar(MI_F15E); });
		DebugMenuAddCmd("Spawn", "Spawn A-6E Intruder", [](){ SpawnCar(MI_A6E); });

		DebugMenuAddVarBool8("Render", "Draw hud", &CHud::m_Wants_To_Draw_Hud, nil);
#ifdef PROPER_SCALING	
		DebugMenuAddVarBool8("Render", "Proper Scaling", &CDraw::ms_bProperScaling, nil);
#endif
#ifdef FIX_RADAR
		DebugMenuAddVarBool8("Render", "Fix Radar", &CDraw::ms_bFixRadar, nil);
#endif
#ifdef FIX_SPRITES
		DebugMenuAddVarBool8("Render", "Fix Sprites", &CDraw::ms_bFixSprites, nil);
#endif
		DebugMenuAddVarBool8("Render", "Backface Culling", &gBackfaceCulling, nil);
#if defined(FIX_BUGS) && defined(LIBRW) && defined(RW_D3D9)
		DebugMenuAddVarBool8("Render", "D3D9 Low Latency", &gbD3D9LowLatency, []() {
			if (!gbD3D9LowLatency)
				psReleaseFrameQuery();
		});
#endif
		DebugMenuAddVarBool8("Render", "PS2 Alpha test Emu", &gPS2alphaTest, nil);
		DebugMenuAddVarBool8("Render", "Frame limiter", &FrontEndMenuManager.m_PrefsFrameLimiter, nil);
		DebugMenuAddVarBool8("Render", "VSynch", &FrontEndMenuManager.m_PrefsVsync, []() {
			FrontEndMenuManager.m_PrefsVsyncDisp = FrontEndMenuManager.m_PrefsVsync;
		});
		DebugMenuAddVar("Render", "Max FPS", &RsGlobal.maxFPS, nil, 1, 1, 1000, nil);
#ifdef NEW_RENDERER
		DebugMenuAddVarBool8("Render", "New Renderer", &gbNewRenderer, nil);
extern bool gbRenderRoads;
extern bool gbRenderEverythingBarRoads;
extern bool gbRenderFadingInUnderwaterEntities;
extern bool gbRenderFadingInEntities;
extern bool gbRenderWater;
extern bool gbRenderBoats;
extern bool gbRenderVehicles;
extern bool gbRenderWorld0;
extern bool gbRenderWorld1;
extern bool gbRenderWorld2;
		DebugMenuAddVarBool8("Debug Render", "gbRenderRoads", &gbRenderRoads, nil);
		DebugMenuAddVarBool8("Debug Render", "gbRenderEverythingBarRoads", &gbRenderEverythingBarRoads, nil);
		DebugMenuAddVarBool8("Debug Render", "gbRenderFadingInUnderwaterEntities", &gbRenderFadingInUnderwaterEntities, nil);
		DebugMenuAddVarBool8("Debug Render", "gbRenderFadingInEntities", &gbRenderFadingInEntities, nil);
		DebugMenuAddVarBool8("Debug Render", "gbRenderWater", &gbRenderWater, nil);
		DebugMenuAddVarBool8("Debug Render", "gbRenderBoats", &gbRenderBoats, nil);
		DebugMenuAddVarBool8("Debug Render", "gbRenderVehicles", &gbRenderVehicles, nil);
		DebugMenuAddVarBool8("Debug Render", "gbRenderWorld0", &gbRenderWorld0, nil);
		DebugMenuAddVarBool8("Debug Render", "gbRenderWorld1", &gbRenderWorld1, nil);
		DebugMenuAddVarBool8("Debug Render", "gbRenderWorld2", &gbRenderWorld2, nil);
#endif

#ifdef EXTENDED_COLOURFILTER
		static const char *filternames[] = { "None", "Simple", "Normal", "Mobile" };
		e = DebugMenuAddVar("Render", "Colourfilter", &CPostFX::EffectSwitch, nil, 1, CPostFX::POSTFX_OFF, CPostFX::POSTFX_MOBILE, filternames);
		DebugMenuEntrySetWrap(e, true);
		DebugMenuAddVar("Render", "Intensity", &CPostFX::Intensity, nil, 0.05f, 0, 10.0f);
		DebugMenuAddVarBool8("Render", "Blur", &CPostFX::BlurOn, nil);
		DebugMenuAddVarBool8("Render", "Motion Blur", &CPostFX::MotionBlurOn, nil);
#endif
		DebugMenuAddVar("Render", "Drunkness", &CMBlur::Drunkness, nil, 0.05f, 0, 1.0f);
#ifndef MASTER
		DebugMenuAddVarBool8("Render", "Occlusion debug", &bDispayOccDebugStuff, nil);
#endif
#ifdef LIBRW
		DebugMenuAddVarBool32("Render", "MatFX env map apply light", &rw::MatFX::envMapApplyLight, nil);
		DebugMenuAddVarBool32("Render", "MatFX env map flip U", &rw::MatFX::envMapFlipU, nil);
		DebugMenuAddVarBool32("Render", "MatFX env map use matcolor", &rw::MatFX::envMapUseMatColor, nil);
#endif
#ifdef EXTENDED_PIPELINES
		static const char *vehpipenames[] = { "MatFX", "Neo" };
		e = DebugMenuAddVar("Render", "Vehicle Pipeline", &CustomPipes::VehiclePipeSwitch, nil,
			1, CustomPipes::VEHICLEPIPE_MATFX, CustomPipes::VEHICLEPIPE_NEO, vehpipenames);
		DebugMenuEntrySetWrap(e, true);
		DebugMenuAddVar("Render", "Neo Vehicle Shininess", &CustomPipes::VehicleShininess, nil, 0.1f, 0, 1.0f);
		DebugMenuAddVar("Render", "Neo Vehicle Specularity", &CustomPipes::VehicleSpecularity, nil, 0.1f, 0, 1.0f);
		DebugMenuAddVarBool8("Render", "Neo Ped Rim light enable", &CustomPipes::RimlightEnable, nil);
		DebugMenuAddVar("Render", "Mult", &CustomPipes::RimlightMult, nil, 0.1f, 0, 1.0f);
		DebugMenuAddVarBool8("Render", "Neo World Lightmaps enable", &CustomPipes::LightmapEnable, nil);
		DebugMenuAddVar("Render", "Mult", &CustomPipes::LightmapMult, nil, 0.1f, 0, 1.0f);
#ifdef RW_D3D9
		DebugMenuAddVarBool8("Render", "Terrain Shader", &CustomPipes::TerrainShaderEnable, nil);
		DebugMenuAddVar("Render", "Terrain variation", &CustomPipes::TerrainMacro, nil, 0.01f, 0, 0.2f);
		DebugMenuAddVar("Render", "Terrain grain", &CustomPipes::TerrainDetail, nil, 0.005f, 0, 0.08f);
		DebugMenuAddVar("Render", "Terrain tile blend", &CustomPipes::TerrainBlend, nil, 0.05f, 0, 0.65f);
		DebugMenuAddVar("Render", "Sand warmth", &CustomPipes::SandWarmth, nil, 0.1f, 0, 2.0f);
		DebugMenuAddVar("Render", "Wet sand height", &CustomPipes::WetSandHeight, nil, 0.05f, 0.1f, 2.0f);
		DebugMenuAddVar("Render", "Wet sand absorption", &CustomPipes::WetSandAbsorption, nil, 0.02f, 0, 0.6f);
#endif
		DebugMenuAddVarBool8("Render", "Neo Road Gloss enable", &CustomPipes::GlossEnable, nil);
		DebugMenuAddVar("Render", "Mult", &CustomPipes::GlossMult, nil, 0.1f, 0, 1.0f);
#endif
#if defined(ACE_OCEAN_SHADER) && defined(LIBRW) && defined(RW_D3D9)
		DebugMenuAddVarBool8("Render", "Ace Ocean Shader", (int8*)&CustomPipes::OceanShaderEnable, nil);
#endif
#if defined(ACE_SKY_WEATHER) && defined(LIBRW) && defined(RW_D3D9)
		DebugMenuAddVarBool8("Render", "Ace Sky", (int8*)&CSkyFx::Enable, nil);
		static const char *skyqualitynames[] = { "Auto", "Low", "High" };
		DebugMenuEntry *skyquality = DebugMenuAddVar("Render", "Ace Sky quality", &CSkyFx::Quality, nil,
			1, CSkyFx::QUALITY_AUTO, CSkyFx::QUALITY_HIGH, skyqualitynames);
		DebugMenuEntrySetWrap(skyquality, true);
		DebugMenuAddVar("Render", "Sun halo", &CSkyFx::SunHaloStrength, nil, 0.05f, 0, 1.0f);
		DebugMenuAddVarBool8("Render", "Ace Rain", (int8*)&CSkyFx::RainEnable, nil);
		DebugMenuAddVar("Render", "Rain strength", &CSkyFx::RainStrength, nil, 0.1f, 0, 2.0f);
		DebugMenuAddVarBool8("Render", "Ace Clouds", (int8*)&CSkyFx::CloudEnable, nil);
		DebugMenuAddVar("Render", "Cloud amount", &CSkyFx::CloudAmount, nil, 0.1f, 0, 2.0f);
#endif
#ifdef ACE_LENS_FLARE
		static const char *lensflarenames[] = { "Off", "Lite", "Full" };
		DebugMenuEntry *lensflare = DebugMenuAddVar("Render", "Ace Lens Flare", &CLensFlare::Mode, nil,
			1, CLensFlare::MODE_OFF, CLensFlare::MODE_FULL, lensflarenames);
		DebugMenuEntrySetWrap(lensflare, true);
		DebugMenuAddVar("Render", "Lens flare intensity", &CLensFlare::Intensity, nil, 0.1f, 0, 2.0f);
#endif
#if defined(ACE_GRASS) && defined(LIBRW) && defined(RW_D3D9)
		DebugMenuAddVarBool8("Render", "Ace Grass", (int8*)&CGrass::Enable, nil);
		static const char *grassqualitynames[] = { "Auto", "Low", "High" };
		DebugMenuEntry *grassquality = DebugMenuAddVar("Render", "Ace Grass quality", &CGrass::Quality, nil,
			1, CGrass::QUALITY_AUTO, CGrass::QUALITY_HIGH, grassqualitynames);
		DebugMenuEntrySetWrap(grassquality, true);
		DebugMenuAddVar("Render", "Grass brightness", &CGrass::Brightness, nil, 0.02f, 0.6f, 1.8f);
#endif
		DebugMenuAddVarBool8("Debug Render", "Show Ped Paths", &gbShowPedPaths, nil);
		DebugMenuAddVarBool8("Debug Render", "Show Car Paths", &gbShowCarPaths, nil);
		DebugMenuAddVarBool8("Debug Render", "Show Car Path Links", &gbShowCarPathsLinks, nil);
		DebugMenuAddVarBool8("Debug Render", "Show Collision Lines", &gbShowCollisionLines, nil);
		DebugMenuAddVarBool8("Debug Render", "Show Collision Polys", &gbShowCollisionPolys, nil);
		DebugMenuAddVarBool8("Debug Render", "Don't render Buildings", &gbDontRenderBuildings, nil);
		DebugMenuAddVarBool8("Debug Render", "Don't render Big Buildings", &gbDontRenderBigBuildings, nil);
		DebugMenuAddVarBool8("Debug Render", "Don't render Peds", &gbDontRenderPeds, nil);
		DebugMenuAddVarBool8("Debug Render", "Don't render Vehicles", &gbDontRenderVehicles, nil);
		DebugMenuAddVarBool8("Debug Render", "Don't render Objects", &gbDontRenderObjects, nil);
		DebugMenuAddVarBool8("Debug Render", "Don't Render Water", &gbDontRenderWater, nil);
		
		
#ifdef DRAW_GAME_VERSION_TEXT
		DebugMenuAddVarBool8("Debug", "Version Text", &gbDrawVersionText, nil);
#endif
#ifdef DEV_COORDS_HUD
		DebugMenuAddVarBool8("Debug", "Dev Coords HUD", &gbDrawDevCoords, nil);
#endif
		DebugMenuAddVarBool8("Debug", "Show DebugStuffInRelease", &gbDebugStuffInRelease, nil);
#ifdef TIMEBARS
		DebugMenuAddVarBool8("Debug", "Show Timebars", &gbShowTimebars, nil);
#endif
#ifndef FINAL
		DebugMenuAddVarBool8("Debug", "Use debug render groups", &bDebugRenderGroups, nil);
		DebugMenuAddVarBool8("Debug", "Print Memory Usage", &gbPrintMemoryUsage, nil);
#ifdef USE_CUSTOM_ALLOCATOR
		DebugMenuAddCmd("Debug", "Parse Heap", ParseHeap);
#endif
#endif

		DebugMenuAddVarBool8("Debug", "pad 1 -> pad 2", &CPad::m_bMapPadOneToPadTwo, nil);
#ifdef GTA_SCENE_EDIT
		DebugMenuAddVarBool8("Debug", "Edit on", &CSceneEdit::m_bEditOn, nil);
#endif
		//DebugMenuAddCmd("Debug", "Start Credits", CCredits::Start);
		//DebugMenuAddCmd("Debug", "Stop Credits", CCredits::Stop);

#ifdef RELOADABLES
// maybe put it back if we have more to reload 
//		DebugMenuAddCmd("Reload", "HUD.TXD", CHud::ReloadTXD);
#endif
#ifdef EXTENDED_RENDER_DISTANCE
		DebugMenuAddVarBool8("Debug", "Distant Traffic", &CDistantCars::gbEnabled, nil);
#endif

#ifdef MAP_ENHANCEMENTS
		DebugMenuAddCmd("Game", "Teleport to map waypoint", TeleportToWaypoint);
#endif
		DebugMenuAddCmd("Game", "Fix Car", FixCar);
		DebugMenuAddCmd("Game", "Place Car on Road", PlaceOnRoad);
		DebugMenuAddCmd("Game", "Switch car collision", SwitchCarCollision);
		DebugMenuAddCmd("Game", "Toggle Comedy Controls", ToggleComedy);


#ifdef MISSION_SWITCHER
		DebugMenuEntry *missionEntry;
		static const char* missions[] = {
			"Initial", "Intro", "An Old Friend", "The Party", "Back Alley Brawl", "Jury Fury", "Riot",
			"Treacherous Swine", "Mall Shootout", "Guardian Angels", "Sir, Yes Sir!", "All Hands On Deck!",
			"The Chase", "Phnom Penh '86", "The Fastest Boat", "Supply & Demand", "Rub Out", "Death Row",
			"Four Iron", "Demolition Man", "Two Bit Hit", "No Escape?", "The Shootist", "The Driver",
			"The Job", "Gun Runner", "Boomshine Saigon", "Recruitment Drive", "Dildo Dodo", "Martha's Mug Shot",
			"G-spotlight", "Shakedown", "Bar Brawl", "Cop Land", "Spilling the Beans", "Hit the Courier",
			"Printworks Buy", "Sunshine Autos", "Interglobal Films Buy", "Cherry Popper Icecreams Buy",
			"Kaufman Cabs Buy", "Malibu Club Buy", "The Boatyard Buy", "Pole Position Club Buy", "El Swanko Casa Buy",
			"Links View Apartment Buy", "Hyman Condo Buy", "Ocean Heighs Aprt. Buy", "1102 Washington Street Buy",
			"Vice Point Buy", "Skumole Shack Buy", "Cap the Collector", "Keep your Friends Close...",
			"Alloy Wheels of Steel", "Messing with the Man", "Hog Tied", "Stunt Boat Challenge", "Cannon Fodder",
			"Naval Engagement", "Trojan Voodoo", "Juju Scramble", "Bombs Away!", "Dirty Lickin's", "Love Juice",
			"Psycho Killer", "Publicity Tour", "Weapon Range", "Road Kill", "Waste the Wife", "Autocide",
			"Check Out at the Check In", "Loose Ends", "V.I.P.", "Friendly Rivalry", "Cabmaggedon", "TAXI DRIVER",
			"PARAMEDIC", "FIREFIGHTER", "VIGILANTE", "HOTRING", "BLOODRING", "DIRTRING", "Sunshine Autos Races",
			"Distribution", "Downtown Chopper Checkpoint", "Ocean Beach Chopper Checkpoint", "Vice Point Chopper Checkpoint",
			"Little Haiti Chopper Checkpoint", "Trial by Dirt", "Test Track", "PCJ Playground", "Cone Crazy",
			"PIZZA BOY", "RC Raider Pickup", "RC Bandit Race", "RC Baron Race", "Checkpoint Charlie"
		};

		missionEntry = DebugMenuAddVar("Game", "Select mission", &nextMissionToSwitch, nil, 1, 0, ARRAY_SIZE(missions) - 1, missions);
		DebugMenuEntrySetWrap(missionEntry, true);
		DebugMenuEntry *startMission = DebugMenuAddCmd("Game", "Start selected mission", SwitchToMission);
		if (missionEntry)
			missionEntry->disabledReason = CTheScripts::DebugMissionListError;
		if (startMission)
			startMission->disabledReason = CTheScripts::DebugMissionListError;
#endif
		extern bool PrintDebugCode;
		DebugMenuAddVarBool8("Cam", "Use mouse Cam", &CCamera::m_bUseMouse3rdPerson, nil);
#ifdef FREE_CAM
		DebugMenuAddVarBool8("Cam", "Free Cam", &CCamera::bFreeCam, nil);
#endif
		DebugMenuAddVarBool8("Cam", "Print Debug Code", &PrintDebugCode, nil);
		static const char *cameraModes[] = { "Normal", "Debug" };
		DebugMenuAddVar("Cam", "Cam Mode", &menuCamera, []() {
			DebugCamMode = menuCamera ? CCam::MODE_DEBUG : CCam::MODE_NONE;
		}, 1, 0, 1, cameraModes);
		DebugMenuAddCmd("Cam", "Normal", []() { DebugCamMode = CCam::MODE_NONE; });
		DebugMenuAddCmd("Cam", "Reset Statics", ResetCamStatics);

		CTweakVars::AddDBG("Debug");
	}
}
#endif

#ifndef __MWERKS__
#ifndef MASTER
const int   re3_buffsize = 1024;
static char re3_buff[re3_buffsize];
#endif

#ifndef MASTER
void re3_assert(const char *expr, const char *filename, unsigned int lineno, const char *func)
{
#ifdef _WIN32
	int nCode;

	strcpy_s(re3_buff, re3_buffsize, "Assertion failed!" );
	strcat_s(re3_buff, re3_buffsize, "\n" );	
	
	strcat_s(re3_buff, re3_buffsize, "File: ");
	strcat_s(re3_buff, re3_buffsize, filename );
	strcat_s(re3_buff, re3_buffsize, "\n" );	

	strcat_s(re3_buff, re3_buffsize, "Line: " );
	_itoa_s( lineno, re3_buff + strlen(re3_buff), re3_buffsize - strlen(re3_buff), 10 );
	strcat_s(re3_buff, re3_buffsize, "\n");
	
	strcat_s(re3_buff, re3_buffsize, "Function: ");
	strcat_s(re3_buff, re3_buffsize, func );
	strcat_s(re3_buff, re3_buffsize, "\n" );	
	
	strcat_s(re3_buff, re3_buffsize, "Expression: ");
	strcat_s(re3_buff, re3_buffsize, expr);
	strcat_s(re3_buff, re3_buffsize, "\n");

	strcat_s(re3_buff, re3_buffsize, "\n" );
	strcat_s(re3_buff, re3_buffsize, "(Press Retry to debug the application)");

	{
		char szExePath[MAX_PATH];
		char szLogPath[MAX_PATH];
		GetModuleFileNameA(NULL, szExePath, MAX_PATH);
		char *pSlash = strrchr(szExePath, '\\');
		if(!pSlash) pSlash = strrchr(szExePath, '/');
		if(pSlash) *(pSlash + 1) = '\0';
		_snprintf(szLogPath, sizeof(szLogPath), "%sreVC_assert.log", szExePath);
		szLogPath[sizeof(szLogPath) - 1] = '\0';
		FILE *fp = fopen(szLogPath, "a");
		if(fp){
			fprintf(fp, "%s\n---\n", re3_buff);
			fclose(fp);
		}
	}

	nCode = ::MessageBoxA(nil, re3_buff, "reVC Assertion Failed!",
		MB_ABORTRETRYIGNORE|MB_ICONHAND|MB_SETFOREGROUND|MB_TASKMODAL);

	if (nCode == IDABORT)
	{
		raise(SIGABRT);
		_exit(3);
	}

	if (nCode == IDRETRY)
	{
		__debugbreak();
		return;
	}

	if (nCode == IDIGNORE)
		return;

	abort();
#else
	// TODO
	printf("\nreVC ASSERT FAILED\n\tFile: %s\n\tLine: %d\n\tFunction: %s\n\tExpression: %s\n",filename,lineno,func,expr);
	assert(false);
#endif
}
#endif

void re3_debug(const char *format, ...)
{
#ifndef MASTER
	va_list va;
	va_start(va, format);
#ifdef _WIN32
	vsprintf_s(re3_buff, re3_buffsize, format, va);
#else
	vsprintf(re3_buff, format, va);
#endif
	va_end(va);
#if defined ANDROID
    __android_log_print(ANDROID_LOG_DEBUG, "reVC-DEBUG", re3_buff);
#endif
	printf("%s", re3_buff);
#if defined(_WIN32) && !defined(MASTER)
	if (strncmp(re3_buff, "[DBG]: Drive", 12) == 0 || strncmp(re3_buff, "[DBG]: Dispatch", 15) == 0 ||
	    strncmp(re3_buff, "[DBG]: Seller", 13) == 0) {
		static FILE *s_driveLog = nil;
		static bool s_driveLogTried = false;
		if (!s_driveLogTried) {
			s_driveLogTried = true;
			char szExePath[MAX_PATH];
			char szLogPath[MAX_PATH];
			GetModuleFileNameA(NULL, szExePath, MAX_PATH);
			char *pSlash = strrchr(szExePath, '\\');
			if (!pSlash) pSlash = strrchr(szExePath, '/');
			if (pSlash) *(pSlash + 1) = '\0';
			_snprintf(szLogPath, sizeof(szLogPath), "%sreVC_drive.log", szExePath);
			szLogPath[sizeof(szLogPath) - 1] = '\0';
			s_driveLog = fopen(szLogPath, "a");
			if (s_driveLog) {
				SYSTEMTIME st;
				GetLocalTime(&st);
				fprintf(s_driveLog, "\n=== session %04u-%02u-%02u %02u:%02u:%02u ===\n",
					st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
				fflush(s_driveLog);
			}
		}
		if (s_driveLog) {
			SYSTEMTIME st;
			GetLocalTime(&st);
			fprintf(s_driveLog, "[%02u:%02u:%02u.%03u] %s",
				st.wHour, st.wMinute, st.wSecond, st.wMilliseconds, re3_buff + 7);
			fflush(s_driveLog);
		}
	}
#endif
	CDebug::DebugAddText(re3_buff);
#endif
}

#ifndef MASTER
void re3_trace(const char *filename, unsigned int lineno, const char *func, const char *format, ...)
{
	char buff[re3_buffsize *2];
	va_list va;
	va_start(va, format);
#ifdef _WIN32
	vsprintf_s(re3_buff, re3_buffsize, format, va);
	va_end(va);
	
	sprintf_s(buff, re3_buffsize * 2, "[%s.%s:%d]: %s", filename, func, lineno, re3_buff);
#else
	vsprintf(re3_buff, format, va);
	va_end(va);
	
	sprintf(buff, "[%s.%s:%d]: %s", filename, func, lineno, re3_buff);
#endif
#if defined ANDROID
    __android_log_print(ANDROID_LOG_DEBUG, "reVC-TRACE", buff);
#endif
	OutputDebugString(buff);
}
#endif

#ifndef MASTER
void re3_usererror(const char *format, ...)
{
	va_list va;
	va_start(va, format);
#ifdef _WIN32
	vsprintf_s(re3_buff, re3_buffsize, format, va);
	va_end(va);
	
	::MessageBoxA(nil, re3_buff, "reVC Error!",
		MB_OK|MB_ICONHAND|MB_SETFOREGROUND|MB_TASKMODAL);

	raise(SIGABRT);
	_exit(3);
#else
	vsprintf(re3_buff, format, va);
#if defined ANDROID
    __android_log_print(ANDROID_LOG_ERROR, "reVC-ERROR", re3_buff);
#endif
	printf("\nreVC Error!\n\t%s\n",re3_buff);
	assert(false);
#endif
}
#endif
#endif

#ifdef VALIDATE_SAVE_SIZE
int32 _saveBufCount;
#endif

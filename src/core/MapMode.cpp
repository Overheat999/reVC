#include "common.h"

#include "MapMode.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <sys/stat.h>
#endif

#include "crossplatform.h"
#include "Directory.h"
#include "FileMgr.h"
#include "Script.h"
#include "WaterLevel.h"
#include "DMAudio.h"
#include "Font.h"
#include "General.h"
#include "RwHelper.h"
#include "Sprite2d.h"
#include "Text.h"
#include "main.h"
#include "skeleton.h"
#include <cmath>
#include "ActivitySlot.h"
#include "Camera.h"
#include "ColStore.h"
#include "CutsceneMgr.h"
#include "FileMgr.h"
#include "Frontend.h"
#include "Game.h"
#include "GenericGameStorage.h"
#include "Pad.h"
#include "PlayerPed.h"
#include "Replay.h"
#include "SpecialFX.h"
#include "Streaming.h"
#include "Timer.h"
#include "Wanted.h"
#include "World.h"
#include "platform.h"
#ifdef DEBUGMENU
#include "debugmenu.h"
#endif

static const uint32 kImgSectorSize = 2048u;
static const uint32 kDirRecordSize = 32u;

static const WorldDescriptor kWorlds[MAP_COUNT] = {
	{
		MAP_VC,
		"vc",
		"Vice City",
		"DATA\\GTA_VC.DAT",
		"DATA\\waterpro.dat",
		"DATA\\main.scm",
		nil,
		MAPFEAT_NIMITZ |
		MAPFEAT_AIR_UNITS |
		MAPFEAT_AIR_VIGILANTE |
		MAPFEAT_AIRPORT_SAFEHOUSE |
		MAPFEAT_VC_SHOPS |
		MAPFEAT_ALLOW_SAVE |
		MAPFEAT_ALLOW_VC_SCRIPTS,
		false
	},
	{
		MAP_MYRIAD,
		"myriad",
		"Myriad Islands",
		"DATA\\MYRIAD.DAT",
		"DATA\\MAPS_MYRIAD\\waterpro.dat",
		"DATA\\MAPS_MYRIAD\\main.scm",
		"MODELS\\MYRIAD.IMG",
		0u,
		true
	}
};

static eActiveMap s_activeMap = MAP_VC;
static bool s_skipMenu = false;
enum class SwitchPhase { Idle, Requested, FadeOut, Black, Reloading, Spawning, Waiting, FadeIn };
static SwitchPhase s_phase = SwitchPhase::Idle;
static eActiveMap s_target;
static uint32 s_lastFrame, s_phaseMs;
static uint8 s_opacity;

static uint32
EffectiveFeatures(const WorldDescriptor &desc)
{
	uint32 flags = desc.rawFeatures;
	// Enforce dependency: Air Vigilante cannot run without Air Units.
	if (!(flags & MAPFEAT_AIR_UNITS))
		flags &= ~MAPFEAT_AIR_VIGILANTE;
	return flags;
}

static bool
GetRegularFileSizeBytes(const char *path, uint64 &outSize)
{
	outSize = 0;
	if (!path || !*path)
		return false;
#ifdef _WIN32
	DWORD attrs = GetFileAttributesA(path);
	if (attrs == INVALID_FILE_ATTRIBUTES || (attrs & FILE_ATTRIBUTE_DIRECTORY) != 0)
		return false;
	HANDLE h = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, nil, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nil);
	if (h == INVALID_HANDLE_VALUE)
		return false;
	LARGE_INTEGER li;
	const BOOL ok = GetFileSizeEx(h, &li);
	CloseHandle(h);
	if (!ok || li.QuadPart < 0)
		return false;
	outSize = (uint64)li.QuadPart;
	return true;
#else
	FILE *fp = fcaseopen(path, "rb");
	if (!fp)
		return false;
	struct stat info;
	const bool ok = fstat(fileno(fp), &info) == 0 && S_ISREG(info.st_mode) && info.st_size >= 0;
	fclose(fp);
	if (!ok)
		return false;
	outSize = (uint64)info.st_size;
	return true;
#endif
}

static bool
DeriveDirPath(const char *imgPath, char *dirPath, size_t dirCap)
{
	if (!imgPath || !dirPath || dirCap == 0)
		return false;
	const size_t len = strlen(imgPath);
	if (len + 1 > dirCap)
		return false;
	memcpy(dirPath, imgPath, len + 1);
	char *dot = strrchr(dirPath, '.');
	char *slash1 = strrchr(dirPath, '\\');
	char *slash2 = strrchr(dirPath, '/');
	char *lastSlash = slash1 > slash2 ? slash1 : slash2;
	if (!dot || (lastSlash && dot < lastSlash) || (size_t)(dot - dirPath) + 4 >= dirCap)
		return false;
	dot[1] = 'D';
	dot[2] = 'I';
	dot[3] = 'R';
	dot[4] = '\0';
	return true;
}

static void
ShowMapError(const char *title, const char *message)
{
	fprintf(stderr, "[MapMode] %s: %s\n", title, message);
	Error("[MapMode] %s: %s\n", title, message);
#ifdef _WIN32
	MessageBoxA(nil, message, title, MB_OK | MB_ICONERROR);
#endif
}

[[noreturn]] void
MapMode::FatalAssetError(const char *reason, const char *path)
{
	char message[640];
	snprintf(message, sizeof(message), "%s:\n%s", reason, path);
	ShowMapError("reVC - Required map data failed", message);
	exit(EXIT_FAILURE);
}

static bool
ParseMapValue(const char *value, eActiveMap &outMap)
{
	if (!value || !*value)
		return false;
	if (CGeneral::faststricmp(value, "vc") == 0 || CGeneral::faststricmp(value, "vice_city") == 0) {
		outMap = MAP_VC;
		return true;
	}
	if (CGeneral::faststricmp(value, "myriad") == 0) {
		outMap = MAP_MYRIAD;
		return true;
	}
	return false;
}

static bool
CheckRequiredFile(const char *path, const char *label, char *errBuf, size_t errCap, uint64 *outSize = nil)
{
	uint64 size = 0;
	if (!GetRegularFileSizeBytes(path, size)) {
		snprintf(errBuf, errCap, "Missing or unreadable %s:\n%s", label, path);
		return false;
	}
	if (size == 0) {
		snprintf(errBuf, errCap, "Empty %s (0 bytes):\n%s", label, path);
		return false;
	}
	if (outSize)
		*outSize = size;
	return true;
}

static bool
JoinPathIfNeeded(const char *baseDir, const char *relPath, char *out, size_t outCap)
{
	if (!relPath || !*relPath || !out || outCap == 0)
		return false;
#ifdef __APPLE__
	if ((!baseDir || !*baseDir) && CFileMgr::ResolveBundledGameFile(relPath, out, outCap))
		return true;
#endif
	const int n = baseDir && *baseDir ? snprintf(out, outCap, "%s\\%s", baseDir, relPath) :
	                                   snprintf(out, outCap, "%s", relPath);
	if (n <= 0 || n >= (int)outCap)
		return false;
#ifndef _WIN32
	for (char *p = out; *p; ++p)
		if (*p == '\\')
			*p = '/';
#endif
	return true;
}

static bool
CheckRequiredFileAtDir(const char *baseDir, const char *relPath, const char *label, char *errBuf, size_t errCap, uint64 *outSize = nil)
{
	char path[FILEMGR_PATH_SIZE];
	if (!JoinPathIfNeeded(baseDir, relPath, path, sizeof(path))) {
		snprintf(errBuf, errCap, "Path too long for %s:\n%s", label, relPath ? relPath : "");
		return false;
	}
	return CheckRequiredFile(path, label, errBuf, errCap, outSize);
}

char *
MapMode::SplitLevelLine(char *line, char *&path)
{
	const char *separators = " \t\r\n,";
	line += strspn(line, separators);
	if (!*line || *line == '#' || *line == ';')
		return nil;
	size_t len = strlen(line);
	while (len && strchr(separators, line[len - 1]))
		line[--len] = '\0';
	path = line + strcspn(line, separators);
	if (*path)
		*path++ = '\0';
	path += strspn(path, separators);
	if (!strcmp(line, "COLFILE")) {
		path += strcspn(path, separators);
		path += strspn(path, separators);
	} else if (!strcmp(line, "CDIMAGE")) {
		for (char *p = path; *p; ++p)
			if (*p == '/')
				*p = '\\';
	}
	return line;
}

static bool
ValidateArchive(const char *baseDir, const char *img, char *errBuf, size_t errCap, bool requireRadar = false)
{
	static_assert(sizeof(CDirectory::DirectoryInfo) == kDirRecordSize, "IMG directory layout");
	char dir[260], path[FILEMGR_PATH_SIZE];
	uint64 imgBytes, dirBytes;
	if (strlen(img) >= 64 || !DeriveDirPath(img, dir, sizeof(dir)) ||
	    !JoinPathIfNeeded(baseDir, dir, path, sizeof(path))) {
		snprintf(errBuf, errCap, "Invalid image path: %s", img);
		return false;
	}
	if (!CheckRequiredFileAtDir(baseDir, img, "IMG", errBuf, errCap, &imgBytes) ||
	    !CheckRequiredFile(path, "DIR", errBuf, errCap, &dirBytes))
		return false;
	if (imgBytes % kImgSectorSize || dirBytes % kDirRecordSize || dirBytes > INT32_MAX) {
		snprintf(errBuf, errCap, "Invalid IMG/DIR length: %s", img);
		return false;
	}
	const int fd = CFileMgr::OpenFile(path, "rb");
	if (fd <= 0) {
		snprintf(errBuf, errCap, "Cannot open %s", path);
		return false;
	}
	CDirectory::DirectoryInfo entry;
	uint64 radarTiles = 0;
	for (uint64 i = 0; i < dirBytes / kDirRecordSize; ++i) {
		if (CFileMgr::Read(fd, (char*)&entry, sizeof(entry)) != sizeof(entry) ||
		    !entry.IsValid(imgBytes / kImgSectorSize)) {
			CFileMgr::CloseFile(fd);
			snprintf(errBuf, errCap, "Invalid or out-of-range record %u in %s", (unsigned)i, path);
			return false;
		}
		const char *name = entry.name;
		if (requireRadar && !strncasecmp(name, "radar", 5) &&
		    name[5] >= '0' && name[5] <= '9' && name[6] >= '0' && name[6] <= '9' &&
		    !strcasecmp(name + 7, ".txd")) {
			const int tile = (name[5] - '0') * 10 + name[6] - '0';
			if (tile < 64)
				radarTiles |= uint64(1) << tile;
		}
	}
	if (CFileMgr::CloseFile(fd) != 0) {
		snprintf(errBuf, errCap, "Cannot close %s", path);
		return false;
	}
	if (requireRadar && radarTiles != UINT64_MAX) {
		snprintf(errBuf, errCap, "Incomplete radar00..63.txd in %s; refusing base-map tiles", path);
		return false;
	}
	return true;
}

static bool
ValidateDat(const char *baseDir, const char *dat, const char *expectedImg, bool level, char *errBuf, size_t errCap)
{
	char datPath[FILEMGR_PATH_SIZE];
	if (!JoinPathIfNeeded(baseDir, dat, datPath, sizeof(datPath))) {
		snprintf(errBuf, errCap, "DAT path too long: %s", dat);
		return false;
	}
	FILE *fp = fcaseopen(datPath, "rb");
	if (!fp) {
		snprintf(errBuf, errCap, "Cannot open DAT:\n%s", datPath);
		return false;
	}

	char line[256];
	bool mounted = expectedImg == nil, sawIpl = false, sawDependency = false;
	bool ok = true;
	while (fgets(line, sizeof(line), fp)) {
		size_t len = strlen(line);
		if (len == sizeof(line)-1 && line[len-1] != '\n') {
			snprintf(errBuf, errCap, "Line too long in %s", datPath);
			ok = false;
			break;
		}
		char *p;
		const char *kind = MapMode::SplitLevelLine(line, p);
		if (!kind)
			continue;
		if (!strcmp(kind, "EXIT"))
			break;
		if (!strcmp(kind, "CDIMAGE")) {
			if (!*p || sawIpl) {
				snprintf(errBuf, errCap, "Invalid or late CDIMAGE in %s", datPath);
				ok = false;
			} else {
				const bool isWorldImage = expectedImg && !CGeneral::faststricmp(p, expectedImg);
				ok = ValidateArchive(baseDir, p, errBuf, errCap, isWorldImage);
				if (isWorldImage)
					mounted = true;
			}
		} else if (!strcmp(kind, "IDE") || !strcmp(kind, "IPL") || !strcmp(kind, "COLFILE") ||
		           !strcmp(kind, "MODELFILE") || !strcmp(kind, "HIERFILE") || !strcmp(kind, "TEXDICTION")) {
			if (!strcmp(kind, "IPL")) {
				sawIpl = true;
				if (!mounted) {
					snprintf(errBuf, errCap, "Missing CDIMAGE %s before first IPL in %s", expectedImg, datPath);
					ok = false;
					break;
				}
			}
			if (!*p) {
				snprintf(errBuf, errCap, "Missing %s path in %s", kind, datPath);
				ok = false;
				break;
			}
			ok = CheckRequiredFileAtDir(baseDir, p, kind, errBuf, errCap);
			sawDependency = true;
		}
		if (!ok)
			break;
	}
	const bool readError = ferror(fp) != 0;
	if (fclose(fp) != 0 || readError || !sawDependency || (level && !sawIpl)) {
		if (ok)
			snprintf(errBuf, errCap, "Incomplete or unreadable DAT: %s", datPath);
		return false;
	}
	return ok;
}

static bool
ValidateMapAssetsAtDir(const char *baseDir, eActiveMap map, char *errBuf, size_t errCap)
{
	if (!errBuf || errCap == 0)
		return false;
	errBuf[0] = '\0';

	if (map < 0 || map >= MAP_COUNT) {
		snprintf(errBuf, errCap, "Invalid map ID: %d", (int)map);
		return false;
	}

	const WorldDescriptor &desc = kWorlds[map];

	if (!CheckRequiredFileAtDir(baseDir, "MODELS\\PARTICLE.TXD", "particle dictionary", errBuf, errCap) ||
	    !ValidateArchive(baseDir, "MODELS\\GTA3.IMG", errBuf, errCap) ||
	    !ValidateDat(baseDir, "DATA\\DEFAULT.DAT", nil, false, errBuf, errCap) ||
	    !ValidateDat(baseDir, desc.datFile, desc.extraImg, true, errBuf, errCap))
		return false;

	char path[FILEMGR_PATH_SIZE];
	uint32 scriptId;
	if (!JoinPathIfNeeded(baseDir, desc.mainScm, path, sizeof(path)) || !CTheScripts::ValidateMainScript(path, &scriptId)) {
		snprintf(errBuf, errCap, "Missing or invalid script or mission table: %s", desc.mainScm);
		return false;
	}
	if (map == MAP_VC && VCReturn::HasSnapshot() && !VCReturn::Validate(scriptId)) {
		snprintf(errBuf, errCap, "VC return data is invalid or main.scm has changed. Not starting a new game.");
		return false;
	}
	if (!JoinPathIfNeeded(baseDir, desc.waterProDat, path, sizeof(path))) {
		snprintf(errBuf, errCap, "Water path too long: %s", desc.waterProDat);
		return false;
	}
	const int water = CFileMgr::OpenFile(path, "rb");
#ifndef MASTER
	if (water <= 0 && map == MAP_VC && !desc.requireWaterProDat) {
		if (JoinPathIfNeeded(baseDir, "DATA\\WATER.DAT", path, sizeof(path)) &&
		    CWaterLevel::ReadSource(CFileMgr::OpenFile(path, "r"), false))
			return true;
		snprintf(errBuf, errCap, "Missing or invalid VC water source: DATA\\WATER.DAT");
		return false;
	}
#endif
	if (!CWaterLevel::ReadCache(water, false)) {
		snprintf(errBuf, errCap, "Missing or invalid water cache: %s", desc.waterProDat);
		return false;
	}

	return true;
}

namespace MapMode
{

bool
InitFromCommandLine(int argc, char **argv)
{
	s_activeMap = MAP_VC;
	s_skipMenu = false;

	for (int i = 1; i < argc; i++) {
		const char *arg = argv[i];
		if (!arg)
			continue;
		if (strncmp(arg, "--map=", 6) == 0) {
			const char *val = arg + 6;
			eActiveMap parsed = MAP_VC;
			if (!ParseMapValue(val, parsed)) {
				char msg[256];
				snprintf(msg, sizeof(msg),
					"Unknown --map value '%s'.\nExpected --map=vc or --map=myriad.\nRefusing to fall back silently.",
					val);
				ShowMapError("reVC - Invalid Map Argument", msg);
				return false;
			}
			s_activeMap = parsed;
		} else if (strcmp(arg, "--map") == 0) {
			if (i + 1 >= argc) {
				ShowMapError("reVC - Invalid Map Argument",
					"Missing value after --map.\nExpected --map vc or --map myriad.");
				return false;
			}
			const char *val = argv[++i];
			eActiveMap parsed = MAP_VC;
			if (!ParseMapValue(val, parsed)) {
				char msg[256];
				snprintf(msg, sizeof(msg),
					"Unknown --map value '%s'.\nExpected --map vc or --map myriad.\nRefusing to fall back silently.",
					val);
				ShowMapError("reVC - Invalid Map Argument", msg);
				return false;
			}
			s_activeMap = parsed;
		} else if (CGeneral::faststricmp(arg, "--skip-menu") == 0) {
			s_skipMenu = true;
		}
	}

	if (!ValidateActiveAssets(true))
		return false;

	return true;
}

eActiveMap
Active(void)
{
	return s_activeMap;
}

bool
IsMyriad(void)
{
	return s_activeMap == MAP_MYRIAD;
}

bool
ShouldSkipMenu(void)
{
	return s_skipMenu;
}

const WorldDescriptor &
Descriptor(eActiveMap map)
{
	if (map < 0 || map >= MAP_COUNT)
		return kWorlds[MAP_VC];
	return kWorlds[map];
}

const WorldDescriptor &
ActiveDescriptor(void)
{
	return Descriptor(s_activeMap);
}

bool
HasFeature(eMapFeature feature)
{
	return (EffectiveFeatures(ActiveDescriptor()) & (uint32)feature) != 0;
}

const char *
DatFile(void)
{
	return ActiveDescriptor().datFile;
}

const char *
WaterFile(void)
{
	return ActiveDescriptor().waterProDat;
}

const char *
MainScmFile(void)
{
	return ActiveDescriptor().mainScm;
}

bool
ValidateMapAssets(eActiveMap map, char *errBuf, size_t errCap)
{
	return ValidateMapAssetsAtDir(nil, map, errBuf, errCap);
}

bool
ValidateActiveAssets(bool showError)
{
	char err[512];
	if (ValidateMapAssetsAtDir(nil, s_activeMap, err, sizeof(err)))
		return true;

	if (showError) {
		char title[128];
		snprintf(title, sizeof(title), "reVC - %s Assets Invalid", ActiveDescriptor().displayName);
		char fullMsg[640];
		snprintf(fullMsg, sizeof(fullMsg), "%s\n\nRefusing to fall back to another map.", err);
		ShowMapError(title, fullMsg);
	}
	return false;
}

void
SwitchTo(eActiveMap target)
{
#ifdef _WIN32
	if (IsSwitching() || target == Active() || RsGlobal.quit)
		return;
	if (target < 0 || target >= MAP_COUNT) {
		Error("MapMode: invalid switch target %d\n", (int)target);
		return;
	}
	s_target = target;
	s_phase = SwitchPhase::Requested;
#else
	(void)target;
	ShowMapError("reVC - Map Switch Failed", "Runtime map switching is only supported on Windows.");
#endif
}

bool IsSwitching(void) { return s_phase != SwitchPhase::Idle; }
bool IsReloading(void) { return s_phase == SwitchPhase::Reloading; }
bool FreezeOldWorld(void) { return s_phase == SwitchPhase::FadeOut; }

static void
EnterPhase(SwitchPhase next)
{
	s_phase = next;
	s_phaseMs = 0;
	s_lastFrame = (uint32)RsTimer();
}

[[noreturn]] static void
SwitchFailed(const char *reason)
{
	ShowMapError("reVC - Map Switch Failed", reason);
	exit(EXIT_FAILURE);
}

static bool
PlayerReady(bool leavingVC = false)
{
	CPlayerPed *player = FindPlayerPed();
	if (!player || !player->m_rwObject)
		return false;
	const CVector &pos = player->GetPosition();
	if (!std::isfinite(pos.x) || !std::isfinite(pos.y) || !std::isfinite(pos.z) ||
	    !CColStore::HasCollisionLoaded(pos))
		return false;
	bool found = false;
	const float z = CWorld::FindGroundZFor3DCoord(pos.x, pos.y, pos.z + 1.0f, &found);
	if (!found || !std::isfinite(z))
		return false;
	return leavingVC ? Abs(pos.z - z - FEET_OFFSET) <= 0.35f : Abs(pos.z - z) <= 5.0f;
}

static const char *
WantedBlock(void)
{
	CPlayerPed *player = FindPlayerPed();
	if (!player || !player->m_pWanted)
		return "Cannot switch outside active gameplay";
	// A respray suspends pursuit but leaves flashing stars on the HUD.
	if (player->m_pWanted->GetWantedLevel() > 0 || player->m_pWanted->m_nMinWantedLevel > 0)
		return "Lose your wanted level and wait for all stars to clear";
	return nil;
}

static const char *
VCDepartureBlock(void)
{
#ifdef USE_DEBUG_SCRIPT_LOADER
	if (CTheScripts::ScriptToLoad != 0)
		return "VC return requires the standard main.scm";
#endif
#ifdef MISSION_REPLAY
	if (IsQuickSave || AllowMissionReplay != MISSION_RETRY_STAGE_NORMAL || WaitForMissionActivate ||
	    doingMissionRetry || FrontEndMenuManager.m_bAttemptingMissionRetry)
		return "Finish the mission retry first";
#endif
	if (CActivitySlot::WhyBusy() != ACTIVITYBUSY_NO)
		return "Finish the mission, activity or rampage first";

	CPlayerInfo &info = CWorld::Players[CWorld::PlayerInFocus];
	CPlayerPed *ped = info.m_pPed;
	if (!ped || info.IsPlayerInRemoteMode() || ped->bInVehicle || ped->EnteringCar() ||
	    ped->bOnBoat || ped->m_attachedTo || ped->m_pCurrentPhysSurface ||
	    (ped->m_pCurSurface && !ped->m_pCurSurface->IsBuilding()))
		return "Land, leave the vehicle and stand on solid ground";
	if (info.m_WBState != WBSTATE_PLAYING || ped->m_pArrestingCop || ped->m_pFire ||
	    !ped->IsPedInControl() || (ped->GetPedState() != PED_IDLE && ped->GetPedState() != PED_NONE) ||
	    !ped->bUsesCollision || !ped->bIsStanding || ped->bIsInWater || ped->bIsDrowning ||
	    ped->bTryingToReachDryLand || !PlayerReady(true))
		return "Stand safely on dry, solid ground before leaving VC";
	if (CGame::bDemoMode || TheCamera.WhoIsInControlOfTheCamera != CAMCONTROL_GAME ||
	    TheCamera.GetFading() || TheCamera.GetScreenFadeStatus() != FADE_0 || CSpecialFX::bSnapShotActive ||
	    (CPad::GetPad(0)->DisablePlayerControls & ~PLAYERCONTROL_DEBUGMENU) != PLAYERCONTROL_ENABLED)
		return "Wait until you have control of the player and camera";
	return nil;
}

static bool
RejectSwitch(const char *reason)
{
	Error("MapMode: %s\n", reason);
#ifdef DEBUGMENU
	DebugMenuNotice(reason);
#endif
	EnterPhase(SwitchPhase::Idle);
	return true;
}

bool
BeginSwitchFrame(void)
{
	if (!IsSwitching())
		return true;
	if (IsReloading() || RsGlobal.quit)
		return false;
	if (!CGame::IsWindowFocused()) {
		s_lastFrame = (uint32)RsTimer();
#ifdef _WIN32
		Sleep(20);
#endif
		return false;
	}
	if (s_phase == SwitchPhase::Spawning) {
		// Do not advance physics above a missing floor. The original intro may move
		// the player after this gate, so test the spawn before running its next tick.
		if (PlayerReady()) {
			CTimer::Resume();
			EnterPhase(SwitchPhase::Waiting);
			return true;
		}
		const uint32 now = (uint32)RsTimer();
		const uint32 previous = s_phaseMs;
		s_phaseMs += Min(now - s_lastFrame, 250u);
		s_lastFrame = now;
		if (s_phaseMs >= 15000)
			SwitchFailed("Timed out waiting for the player, collision or ground at the spawn point.");
		if (previous / 250 != s_phaseMs / 250 && FindPlayerPed())
			CStreaming::LoadSceneCollision(FindPlayerPed()->GetPosition());
#ifdef _WIN32
		Sleep(10);
#endif
		return false;
	}
	if (s_phase == SwitchPhase::Requested) {
		if (FrontEndMenuManager.m_bMenuActive || FrontEndMenuManager.m_bGameNotLoaded ||
		    FrontEndMenuManager.m_bWantToLoad || FrontEndMenuManager.m_bWantToRestart ||
		    b_FoundRecentSavedGameWantToLoad || CGame::playingIntro || CTimer::GetIsPaused() || CReplay::IsPlayingBack() ||
		    CCutsceneMgr::IsCutsceneProcessing() || CCutsceneMgr::IsRunning() ||
		    CWorld::bProcessCutsceneOnly)
			return RejectSwitch("Cannot switch outside active gameplay");
		if (const char *reason = WantedBlock())
			return RejectSwitch(reason);
		if (Active() == MAP_VC) {
			if (const char *reason = VCDepartureBlock())
				return RejectSwitch(reason);
		}
		CFileMgr::SetDir("");
		char err[512];
		if (!ValidateMapAssets(s_target, err, sizeof(err)) ||
		    !CheckRequiredFileAtDir(nil, "MODELS\\PARTICLE.TXD", "particle dictionary", err, sizeof(err))) {
			ShowMapError("reVC - Cannot switch maps", err);
			EnterPhase(SwitchPhase::Idle);
			return true;
		}
		if (Active() == MAP_VC) {
			uint32 scriptId;
			if (!CTheScripts::ValidateMainScript(MainScmFile(), &scriptId) || scriptId != CTheScripts::LoadedScriptId)
				return RejectSwitch("VC main.scm is missing or has changed");
		}
#ifdef DEBUGMENU
		DebugMenuClose();
#endif
		CPad::StopPadsShaking();
		EnterPhase(SwitchPhase::FadeOut);
	}
	if (s_phase != SwitchPhase::Black)
		return true;

	// The last frame was presented opaque. All old-world hooks must still see the old map.
	EnterPhase(SwitchPhase::Reloading);
	HandleExit();
	if (RsGlobal.quit)
		return false;
	if (!CGame::IsWindowFocused()) {
		EnterPhase(SwitchPhase::Black);
		return false;
	}
	const char *failure = WantedBlock();
	if (!failure && Active() == MAP_VC && !VCReturn::Capture())
		failure = "Could not capture a valid VC return. Staying in VC.";
	if (failure) {
		ShowMapError("reVC - Cannot switch maps", failure);
		s_opacity = 0;
		EnterPhase(SwitchPhase::Idle);
		return false;
	}
	CPad::ResetCheats();
	CPlayerInfo::StopSlowMo(true);
	if (FrontEndMenuManager.m_bSpritesLoaded)
		FrontEndMenuManager.UnloadTextures();
	DMAudio.ChangeMusicMode(MUSICMODE_DISABLE);
	CStreaming::FlushChannels();
	CTimer::Stop();
	if (!CGame::ShutDown())
		SwitchFailed("Could not unload the old world.");

	s_activeMap = s_target;
	CFileMgr::SetDir("");
	JustLoadedDontFadeInYet = StillToFadeOut = false;
	CGame::playingIntro = CGame::bDemoMode = false;
	FrontEndMenuManager.m_bStartUpFrontEndRequested = false;
	CWorld::PlayerInFocus = 0;
	for (int i = 0; i < MAX_PADS; ++i)
		CPad::GetPad(i)->Clear(true);
	CTimer::Initialise();
	CTimer::Suspend();
	const bool returningToVC = Active() == MAP_VC && VCReturn::HasSnapshot();
	if (!CGame::Initialise(DatFile()))
		SwitchFailed(returningToVC ? "Could not restore VC. No new game was started." : "Could not initialise the target world.");
	if (RsGlobal.quit) {
		CTimer::Resume();
		EnterPhase(SwitchPhase::Idle);
		return false;
	}
	CPlayerPed *player = FindPlayerPed();
	if (!player)
		SwitchFailed("Missing player after target world initialisation.");
	const CVector spawn = player->GetPosition();
	if (!std::isfinite(spawn.x) || !std::isfinite(spawn.y) || !std::isfinite(spawn.z))
		SwitchFailed("The target script produced an invalid spawn position.");
	CStreaming::LoadSceneCollision(spawn);
	CStreaming::LoadScene(spawn);
	EnterPhase(SwitchPhase::Spawning);
	return false;
}

void
DrawSwitchOverlay(void)
{
	if (!s_opacity)
		return;
	RwRenderStateSet(rwRENDERSTATESRCBLEND, (void*)rwBLENDSRCALPHA);
	RwRenderStateSet(rwRENDERSTATEDESTBLEND, (void*)rwBLENDINVSRCALPHA);
	CSprite2d::DrawRect(CRect(0.0f, 0.0f, SCREEN_WIDTH, SCREEN_HEIGHT), CRGBA(0, 0, 0, s_opacity));
}

void
EndSwitchFrame(bool renderedWorld)
{
	if (!IsSwitching() || !CGame::IsWindowFocused())
		return;
	// Advance only after presentation. A focus loss or a lost device must not skip the fade.
	const uint32 now = (uint32)RsTimer();
	s_phaseMs += Min(now - s_lastFrame, 50u);
	s_lastFrame = now;
	switch (s_phase) {
	case SwitchPhase::FadeOut:
		if (s_opacity == 255)
			EnterPhase(SwitchPhase::Black);
		else
			s_opacity = (uint8)(Min(s_phaseMs, 300u) * 255 / 300);
		break;
	case SwitchPhase::Waiting:
		if (renderedWorld)
			EnterPhase(SwitchPhase::FadeIn);
		else if (s_phaseMs >= 60000)
			SwitchFailed("Timed out waiting for a playable world frame.");
		break;
	case SwitchPhase::FadeIn:
		if (!s_opacity) {
			for (int i = 0; i < MAX_PADS; ++i)
				CPad::GetPad(i)->Clear(false);
			EnterPhase(SwitchPhase::Idle);
		} else
			s_opacity = (uint8)(255 - Min(s_phaseMs, 450u) * 255 / 450);
		break;
	default:
		break;
	}
}

#ifdef DEBUGMENU
void
RegisterDebugMenu(void)
{
	DebugMenuAddCmd("Debug", "Map: Switch VC / Myriad (resume VC)", []() {
		SwitchTo(IsMyriad() ? MAP_VC : MAP_MYRIAD);
	});
}
#endif

} // namespace MapMode

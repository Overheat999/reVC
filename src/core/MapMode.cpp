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
#endif

#include "DMAudio.h"
#include "Font.h"
#include "General.h"
#include "RwHelper.h"
#include "Sprite2d.h"
#include "Text.h"
#include "main.h"
#include "skeleton.h"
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
static bool s_switching = false;
#ifdef _WIN32
static char s_startupCwd[MAX_PATH] = "";
#endif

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
	FILE *fp = fopen(path, "rb");
	if (!fp)
		return false;
	if (fseek(fp, 0, SEEK_END) != 0) {
		fclose(fp);
		return false;
	}
	long pos = ftell(fp);
	fclose(fp);
	if (pos < 0)
		return false;
	outSize = (uint64)pos;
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
	if (!baseDir || !*baseDir) {
		const int n = snprintf(out, outCap, "%s", relPath);
		return n > 0 && n < (int)outCap;
	}
	const int n = snprintf(out, outCap, "%s\\%s", baseDir, relPath);
	return n > 0 && n < (int)outCap;
}

static bool
CheckRequiredFileAtDir(const char *baseDir, const char *relPath, const char *label, char *errBuf, size_t errCap, uint64 *outSize = nil)
{
	char path[320];
	if (!JoinPathIfNeeded(baseDir, relPath, path, sizeof(path))) {
		snprintf(errBuf, errCap, "Path too long for %s:\n%s", label, relPath ? relPath : "");
		return false;
	}
	return CheckRequiredFile(path, label, errBuf, errCap, outSize);
}

static bool
TrimLeadingWhitespace(const char *&p)
{
	while (*p == ' ' || *p == '\t')
		++p;
	return *p != '\0' && *p != '#' && *p != ';';
}

static bool
ValidateDatMountsExtraImgBeforeIpl(const char *datPath, const char *expectedImg, char *errBuf, size_t errCap)
{
	FILE *fp = fopen(datPath, "r");
	if (!fp) {
		snprintf(errBuf, errCap, "Cannot open level DAT to verify CDIMAGE order:\n%s", datPath);
		return false;
	}

	char line[512];
	bool foundExpectedCdImage = false;
	bool sawIplBeforeExpected = false;
	while (fgets(line, sizeof(line), fp)) {
		size_t len = strlen(line);
		while (len > 0 && (line[len - 1] == '\r' || line[len - 1] == '\n' || line[len - 1] == ' ' || line[len - 1] == '\t'))
			line[--len] = '\0';

		const char *p = line;
		if (!TrimLeadingWhitespace(p))
			continue;

		if (strncmp(p, "CDIMAGE", 7) == 0 && (p[7] == ' ' || p[7] == '\t')) {
			const char *img = p + 7;
			while (*img == ' ' || *img == '\t')
				++img;
			if (CGeneral::faststricmp(img, expectedImg) == 0)
				foundExpectedCdImage = true;
		} else if (strncmp(p, "IPL", 3) == 0 && (p[3] == ' ' || p[3] == '\t')) {
			if (!foundExpectedCdImage) {
				sawIplBeforeExpected = true;
				break;
			}
		}
	}
	fclose(fp);

	if (sawIplBeforeExpected || !foundExpectedCdImage) {
		snprintf(errBuf, errCap,
			"Level DAT must declare 'CDIMAGE %s' before the first IPL line:\n%s",
			expectedImg, datPath);
		return false;
	}
	return true;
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

	if (!CheckRequiredFileAtDir(baseDir, "MODELS\\GTA3.IMG", "base game archive (GTA3.IMG)", errBuf, errCap))
		return false;

	if (!CheckRequiredFileAtDir(baseDir, desc.datFile, "level DAT", errBuf, errCap))
		return false;

	if (!CheckRequiredFileAtDir(baseDir, desc.mainScm, "main script (main.scm)", errBuf, errCap))
		return false;

	if (desc.requireWaterProDat) {
		if (!CheckRequiredFileAtDir(baseDir, desc.waterProDat, "water cache (waterpro.dat)", errBuf, errCap))
			return false;
	}

	if (desc.extraImg) {
		uint64 imgSize = 0;
		if (!CheckRequiredFileAtDir(baseDir, desc.extraImg, "world IMG archive", errBuf, errCap, &imgSize))
			return false;
		if ((imgSize % kImgSectorSize) != 0) {
			snprintf(errBuf, errCap,
				"World IMG size (%llu bytes) is not a multiple of %u:\n%s",
				(unsigned long long)imgSize, kImgSectorSize, desc.extraImg);
			return false;
		}

		char dirRelPath[260];
		if (!DeriveDirPath(desc.extraImg, dirRelPath, sizeof(dirRelPath))) {
			snprintf(errBuf, errCap, "Failed to derive .DIR path from:\n%s", desc.extraImg);
			return false;
		}

		uint64 dirSize = 0;
		if (!CheckRequiredFileAtDir(baseDir, dirRelPath, "paired world DIR directory", errBuf, errCap, &dirSize))
			return false;
		if ((dirSize % kDirRecordSize) != 0) {
			snprintf(errBuf, errCap,
				"Paired world DIR size (%llu bytes) is not a multiple of %u:\n%s",
				(unsigned long long)dirSize, kDirRecordSize, dirRelPath);
			return false;
		}

		char datFullPath[320];
		if (!JoinPathIfNeeded(baseDir, desc.datFile, datFullPath, sizeof(datFullPath)) ||
		    !ValidateDatMountsExtraImgBeforeIpl(datFullPath, desc.extraImg, errBuf, errCap))
			return false;
	}

	return true;
}

#ifdef _WIN32
static bool
FileExistsAtDir(const char *dir, const char *relPath)
{
	char full[MAX_PATH];
	if (!JoinPathIfNeeded(dir, relPath, full, sizeof(full)))
		return false;
	uint64 size = 0;
	return GetRegularFileSizeBytes(full, size) && size > 0;
}
#endif

static void
RenderSwitchScreen(const char *line1, const char *line2)
{
	if (!Scene.camera)
		return;
	if (!DoRWStuffStartOfFrame(0, 0, 0, 0, 0, 0, 255))
		return;

	CFont::InitPerFrame();
	DefinedState();
	CFont::SetBackgroundOff();
	CFont::SetFontStyle(FONT_BANK);
	CFont::SetPropOn();
	CFont::SetJustifyOff();
	CFont::SetCentreOn();
	CFont::SetCentreSize(SCREEN_SCALE_X(560.0f));
	CFont::SetScale(SCREEN_SCALE_X(0.95f), SCREEN_SCALE_Y(1.25f));
	CFont::SetColor(CRGBA(255, 255, 255, 255));
	CFont::SetDropColor(CRGBA(0, 0, 0, 255));
	CFont::SetDropShadowPosition(2);

	wchar ubuf[128];
	if (line1 && *line1) {
		AsciiToUnicode(line1, ubuf);
		CFont::PrintString(SCREEN_WIDTH * 0.5f, SCREEN_HEIGHT * 0.44f, ubuf);
	}
	if (line2 && *line2) {
		CFont::SetScale(SCREEN_SCALE_X(0.65f), SCREEN_SCALE_Y(0.85f));
		CFont::SetColor(CRGBA(200, 200, 200, 255));
		AsciiToUnicode(line2, ubuf);
		CFont::PrintString(SCREEN_WIDTH * 0.5f, SCREEN_HEIGHT * 0.52f, ubuf);
	}
	CFont::DrawFonts();
	DoRWStuffEndOfFrame();
}

namespace MapMode
{

bool
InitFromCommandLine(int argc, char **argv)
{
	s_activeMap = MAP_VC;
	s_skipMenu = false;
#ifdef _WIN32
	const DWORD cwdLen = GetCurrentDirectoryA(sizeof(s_startupCwd), s_startupCwd);
	if (cwdLen == 0 || cwdLen >= sizeof(s_startupCwd))
		s_startupCwd[0] = '\0';
#endif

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
	if (s_switching)
		return;
	if (target < 0 || target >= MAP_COUNT)
		return;

#ifdef _WIN32
	char exePath[MAX_PATH];
	const DWORD pathLen = GetModuleFileNameA(nil, exePath, sizeof(exePath));
	if (pathLen == 0 || pathLen >= sizeof(exePath)) {
		ShowMapError("reVC - Map Switch Failed", "GetModuleFileNameA failed.");
		return;
	}

	char exeDir[MAX_PATH];
	memcpy(exeDir, exePath, pathLen + 1);
	char *lastSlash = strrchr(exeDir, '\\');
	if (!lastSlash)
		lastSlash = strrchr(exeDir, '/');
	if (lastSlash)
		*lastSlash = '\0';

	const char *launchDir = exeDir;
	if (s_startupCwd[0] != '\0' && FileExistsAtDir(s_startupCwd, kWorlds[target].datFile))
		launchDir = s_startupCwd;

	char err[512];
	if (!ValidateMapAssetsAtDir(launchDir, target, err, sizeof(err))) {
		char title[128];
		snprintf(title, sizeof(title), "reVC - Cannot Switch to %s", kWorlds[target].displayName);
		char fullMsg[640];
		snprintf(fullMsg, sizeof(fullMsg), "%s\n(Launch dir: %s)", err, launchDir);
		ShowMapError(title, fullMsg);
		return;
	}

	s_switching = true;

	char statusLine[128];
	snprintf(statusLine, sizeof(statusLine), "Loading %s...", kWorlds[target].displayName);
	RenderSwitchScreen(statusLine, "Restarting process");

	char cmdLine[MAX_PATH + 64];
	const int cmdLen = snprintf(cmdLine, sizeof(cmdLine), "\"%s\" --map=%s --skip-menu",
		exePath, kWorlds[target].cliName);
	if (cmdLen <= 0 || cmdLen >= (int)sizeof(cmdLine)) {
		s_switching = false;
		ShowMapError("reVC - Map Switch Failed", "Command line buffer overflow.");
		return;
	}

	STARTUPINFOA si;
	PROCESS_INFORMATION pi;
	ZeroMemory(&si, sizeof(si));
	si.cb = sizeof(si);
	ZeroMemory(&pi, sizeof(pi));

	if (!CreateProcessA(exePath, cmdLine, nil, nil, FALSE, 0, nil, launchDir, &si, &pi)) {
		const DWORD errCode = GetLastError();
		s_switching = false;
		char msg[256];
		snprintf(msg, sizeof(msg), "CreateProcessA failed (Win32 error %lu).\nCommand: %s",
			(unsigned long)errCode, cmdLine);
		ShowMapError("reVC - Map Switch Failed", msg);
		return;
	}

	DMAudio.ChangeMusicMode(MUSICMODE_DISABLE);
	CloseHandle(pi.hProcess);
	CloseHandle(pi.hThread);
	RsGlobal.quit = TRUE;
#else
	(void)target;
	ShowMapError("reVC - Map Switch Failed", "Process reload map switching is only implemented on Windows.");
#endif
}

#ifdef DEBUGMENU
void
RegisterDebugMenu(void)
{
	if (IsMyriad()) {
		DebugMenuAddCmd("Debug", "Map: Return to Vice City", []() { SwitchTo(MAP_VC); });
	} else {
		DebugMenuAddCmd("Debug", "Map: Switch to Myriad Islands", []() { SwitchTo(MAP_MYRIAD); });
	}
}
#endif

} // namespace MapMode

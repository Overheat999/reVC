#ifndef __GTA_MAPMODE_H__
#define __GTA_MAPMODE_H__

#include <stddef.h>

enum eActiveMap
{
	MAP_VC = 0,
	MAP_MYRIAD = 1,
	MAP_COUNT
};

// Static per-world feature gates (v60-style descriptor bitmask).
enum eMapFeature : uint32
{
	MAPFEAT_NIMITZ            = 1u << 0,
	MAPFEAT_AIR_UNITS         = 1u << 1,
	MAPFEAT_AIR_VIGILANTE     = 1u << 2, // requires MAPFEAT_AIR_UNITS
	MAPFEAT_AIRPORT_SAFEHOUSE = 1u << 3,
	MAPFEAT_VC_SHOPS          = 1u << 4,
	MAPFEAT_ALLOW_SAVE        = 1u << 5,
	MAPFEAT_ALLOW_VC_SCRIPTS  = 1u << 6,
};

struct WorldDescriptor
{
	eActiveMap id;
	const char *cliName;
	const char *displayName;
	const char *datFile;
	const char *waterProDat;
	const char *mainScm;
	const char *extraImg;
	uint32 rawFeatures;
	bool requireWaterProDat;
};

namespace MapMode
{
	[[noreturn]] void FatalAssetError(const char *reason, const char *path);
	char *SplitLevelLine(char *line, char *&path);
	bool InitFromCommandLine(int argc, char **argv);
	eActiveMap Active(void);
	bool IsMyriad(void);
	bool ShouldSkipMenu(void);
	const WorldDescriptor &Descriptor(eActiveMap map);
	const WorldDescriptor &ActiveDescriptor(void);
	bool HasFeature(eMapFeature feature);

	const char *DatFile(void);
	const char *WaterFile(void);
	const char *MainScmFile(void);

	bool ValidateMapAssets(eActiveMap map, char *errBuf, size_t errCap);
	bool ValidateActiveAssets(bool showError);

	void SwitchTo(eActiveMap target);
	bool IsSwitching(void);
	bool IsReloading(void);
	bool BeginSwitchFrame(void);
	bool FreezeOldWorld(void);
	void DrawSwitchOverlay(void);
	void EndSwitchFrame(bool renderedWorld);

#ifdef DEBUGMENU
	void RegisterDebugMenu(void);
#endif
}

#endif // __GTA_MAPMODE_H__

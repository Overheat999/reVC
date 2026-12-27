#ifndef __GTA_RADARICONS_H__
#define __GTA_RADARICONS_H__

#include "RadarRules.h"

class CSprite2d;

// The radar icons this fork adds. The game's own are an enum and a row of sprites in Radar.cpp;
// these are a table in RadarIcons.cpp, and CRadar draws them and lists them on the pause map's
// legend like its own. None of them shows on the air scope of the fighters.
//
// To add an icon:
//   - a row in the table of RadarIcons.cpp: name, texture, key of the legend text;
//   - the picture as res/radaricons/<texture>.png, then `python tools/build_radar_icons.py`,
//     which packs every picture there into gamefiles/models/radaricons.txd;
//   - the legend text in gamefiles/data/text.ini.
// A module then gives a blip the icon: CRadar::SetBlipSprite(blip, CRadarIcons::Find("name")).
//
// A blip takes one of the engine's NUMRADARBLIPS slots, like any other. The module that sets it
// builds it again after a load and claims it in g_aRuntimeRadarBlipOwners, so that no save holds
// a number of this table.
class CRadarIcons
{
public:
	static void LoadTextures(void);   // from CRadar::LoadTextures
	static void Shutdown(void);       // from CRadar::Shutdown

	// The sprite number of the icon. -1 when there is no icon of that name or its picture is not
	// installed: the module then leaves the blip out.
	static int32 Find(const char *name);
	// A number of the fork's range, whether or not there is an icon for it.
	static bool IsIcon(int32 sprite) { return sprite >= RADAR_ICON_FIRST; }
	// What CRadar draws; nil when sprite is none of the icons or has no picture.
	static CSprite2d *GetSprite(int32 sprite);
	// The legend text; nil when sprite is none of the icons.
	static wchar *GetLegendText(int32 sprite);
};

#endif // __GTA_RADARICONS_H__

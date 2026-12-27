#pragma once

// Rules of the radar that need no engine: the numbers of the fork's icons (RadarIcons.h) and the
// legend of the pause map. checks/ForkChecks.cpp runs the same code.

// A blip's sprite number is one of eRadarSprite, or from here on one of the fork's icons.
enum { RADAR_ICON_FIRST = 256 };

namespace RadarRules {

// Which of the fork's count icons a sprite number is; -1 when it is none of them.
inline int32
IconIndex(int32 sprite, int32 count)
{
	return sprite >= RADAR_ICON_FIRST && sprite - RADAR_ICON_FIRST < count ? sprite - RADAR_ICON_FIRST : -1;
}

// Puts sprite on the legend, which holds count entries and has room for capacity.
// False, and nothing is written, when it is there already or the legend is full.
inline bool
AddLegend(int16 *list, int16 &count, int32 capacity, int32 sprite)
{
	for (int32 i = 0; i < count; i++)
		if (list[i] == sprite)
			return false;
	if (count >= capacity)
		return false;
	list[count++] = (int16)sprite;
	return true;
}

} // namespace RadarRules

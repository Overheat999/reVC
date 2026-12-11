#pragma once

#include "AirVigRules.h"

class CVector;
class CVehicle;

class CAirVigilanteMgr
{
public:
	static AirVig::Progress GetProgress();
	static void RestoreProgress(const AirVig::Progress &progress);
#ifdef AIR_VIGILANTE_MISSION
	static void Update();
	static void Shutdown();
	static bool IsActive();
	static bool CanSpawn(AirVig::Key key);
	static void Report(AirVig::Key key, AirVig::Signal signal);
	static bool RefreshEntry(AirVig::Key key, AirVig::Entry &entry);
	static bool GetHudTimer(int &seconds, int &remaining, int &level);
	static wchar *GetHudBanner(uint8 &alpha);
	static wchar *TargetsLabel();
	static bool BlockSave();
	static uint32 MissionFlagOffsetForSave();
	static bool OwnsRadarBlip(int index);
	static void RestoreAfterReplay();
	static bool IsMissionTargetVehicle(const CVehicle *vehicle);
	static int GetMissionTargets(CVehicle *(&targets)[AirVig::MaxTargets]);
#endif
};

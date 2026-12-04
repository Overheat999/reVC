#include "common.h"

#include "IniFile.h"

#include "CarCtrl.h"
#include "FileMgr.h"
#include "main.h"
#include "Population.h"

float CIniFile::PedNumberMultiplier = 0.6f;
float CIniFile::CarNumberMultiplier = 0.6f;

void CIniFile::LoadIniFile()
{
	CFileMgr::SetDir("");
	int f = CFileMgr::OpenFile("gta3.ini", "r");
	if (f){
		CFileMgr::ReadLine(f, gString, 200);
		sscanf(gString, "%f", &PedNumberMultiplier);
#ifdef EXTENDED_RENDER_DISTANCE
		PedNumberMultiplier = Min(2.5f, Max(0.2f, PedNumberMultiplier));
#else
		PedNumberMultiplier = Min(3.0f, Max(0.5f, PedNumberMultiplier));
#endif
		CFileMgr::ReadLine(f, gString, 200);
		sscanf(gString, "%f", &CarNumberMultiplier);
#ifdef EXTENDED_RENDER_DISTANCE
		CarNumberMultiplier = Min(2.5f, Max(0.2f, CarNumberMultiplier));
#else
		CarNumberMultiplier = Min(3.0f, Max(0.5f, CarNumberMultiplier));
#endif
		CFileMgr::CloseFile(f);
	}
	const int32 maxSafePeds = Max((int32)DEFAULT_MAX_NUMBER_OF_PEDS, (int32)(NUMPEDS - NUMVEHICLES - 24));
	CPopulation::MaxNumberOfPedsInUse = Min((int32)(DEFAULT_MAX_NUMBER_OF_PEDS * PedNumberMultiplier), maxSafePeds);
	CPopulation::MaxNumberOfPedsInUseInterior = Min((int32)(DEFAULT_MAX_NUMBER_OF_PEDS_INTERIOR * PedNumberMultiplier), maxSafePeds);
	CCarCtrl::MaxNumberOfCarsInUse = Min((int32)(DEFAULT_MAX_NUMBER_OF_CARS * CarNumberMultiplier), (int32)(NUMVEHICLES - 24));
}

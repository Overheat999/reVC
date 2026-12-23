#ifndef __GTA_CARGEN_H__
#define __GTA_CARGEN_H__
#include "common.h"
#include "config.h"

class CVehicle;

#ifdef AIRPORT_SAFEHOUSE
// Why a hangar aircraft could not be placed; shown to the player by the hangar menu.
enum eHangarSpawnFailure
{
	HANGAR_SPAWN_OK,
	HANGAR_SPAWN_NOT_READY,		// model, textures or collision of the aircraft are not usable
	HANGAR_SPAWN_BAY_BLOCKED,	// a vehicle, ped or object stands in the bay
	HANGAR_SPAWN_UNAVAILABLE,	// world collision not streamed in, no ground, pools full
};
#endif

enum {
	CARGEN_MAXACTUALLIMIT = 100
};

class CCarGenerator
{
	friend class CTheCarGenerators;
	int32 m_nModelIndex;
	CVector m_vecPos;
	float m_fAngle;
	int16 m_nColor1;
	int16 m_nColor2;
	uint8 m_bForceSpawn;
	uint8 m_nAlarm;
	uint8 m_nDoorlock;
	int16 m_nMinDelay;
	int16 m_nMaxDelay;
	uint32 m_nTimer;
	int32 m_nVehicleHandle;
	uint16 m_nUsesRemaining;
	bool m_bIsBlocking;
#ifdef AIRPORT_SAFEHOUSE
	bool IsAirportHangar() const;
	CVehicle *SpawnHangarAircraft(int32 mi, bool automatic, int32 *outFailure);
#endif
public:
	void SwitchOff();
	void SwitchOn();
	uint32 CalcNextGen();
	void DoInternalProcessing();
	void Process();
	void Setup(float x, float y, float z, float angle, int32 mi, int16 color1, int16 color2, uint8 force, uint8 alarm, uint8 lock, uint16 min_delay, uint16 max_delay);
	bool CheckForBlockage(int32 mi);
	bool CheckIfWithinRangeOfAnyPlayers();
	void SetUsesRemaining(uint16 uses) { m_nUsesRemaining = uses; }
};

class CTheCarGenerators
{
public:
	static uint8 ProcessCounter;
	static uint32 NumOfCarGenerators;
	static CCarGenerator CarGeneratorArray[NUM_CARGENS];
	static uint8 GenerateEvenIfPlayerIsCloseCounter;
	static uint32 CurrentActiveCount;

	static void Process();
	static int32 CreateCarGenerator(float x, float y, float z, float angle, int32 mi, int16 color1, int16 color2, uint8 force, uint8 alarm, uint8 lock, uint16 min_delay, uint16 max_delay);
#ifdef AIRPORT_SAFEHOUSE
	static int32 FindAirportHangar();
	static int32 EnsureCarGenerator(float x, float y, float z, float angle, int32 mi, bool switchOn);
	static CVehicle *SpawnOrReplaceAtCarGenerator(int32 genIdx, int32 mi, int32 *outFailure = nil);
#endif
	static void Init();
	static void SaveAllCarGenerators(uint8 *, uint32 *);
	static void LoadAllCarGenerators(uint8 *, uint32);
};

#endif // __GTA_CARGEN_H__

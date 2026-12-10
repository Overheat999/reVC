#include "common.h"

#include "CarGen.h"

#include "Automobile.h"
#include "Bike.h"
#include "Boat.h"
#include "Camera.h"
#include "CarCtrl.h"
#include "CutsceneMgr.h"
#include "General.h"
#include "Pools.h"
#include "Streaming.h"
#include "Timer.h"
#include "Vehicle.h"
#include "VisibilityPlugins.h"
#include "World.h"
#include "Zones.h"
#include "Occlusion.h"
#include "SaveBuf.h"

uint8 CTheCarGenerators::ProcessCounter;
uint32 CTheCarGenerators::NumOfCarGenerators;
CCarGenerator CTheCarGenerators::CarGeneratorArray[NUM_CARGENS];
uint8 CTheCarGenerators::GenerateEvenIfPlayerIsCloseCounter;
uint32 CTheCarGenerators::CurrentActiveCount;

void CCarGenerator::SwitchOff()
{
#ifdef FIX_BUGS
	if (m_nUsesRemaining != 0)
#endif
	{
		m_nUsesRemaining = 0;
		--CTheCarGenerators::CurrentActiveCount;
	}
}

void CCarGenerator::SwitchOn()
{
	m_nUsesRemaining = UINT16_MAX;
	m_nTimer = CalcNextGen();
	++CTheCarGenerators::CurrentActiveCount;
}

uint32 CCarGenerator::CalcNextGen()
{
	return CTimer::GetTimeInMilliseconds() + 4;
}

void CCarGenerator::DoInternalProcessing()
{
	int mi;
	if (CCarCtrl::NumParkedCars >= 10)
		return;
	if (m_nModelIndex >= 0) {
		if (CheckForBlockage(m_nModelIndex)) {
			m_nTimer += 4;
			return;
		}
		CStreaming::RequestModel(m_nModelIndex, STREAMFLAGS_DEPENDENCY);
		mi = m_nModelIndex;
	}
	else {
		mi = -m_nModelIndex;
		if (m_nModelIndex == -1 || !CStreaming::HasModelLoaded(mi)) {
			CZoneInfo pZone;
			CVector pos = FindPlayerCoors();
			CTheZones::GetZoneInfoForTimeOfDay(&pos, &pZone);
			mi = CCarCtrl::ChooseCarModel(CCarCtrl::ChooseCarRating(&pZone));
			if (mi < 0)
				return;
			m_nModelIndex = -mi;
			m_nColor1 = -1;
			m_nColor2 = -1;
		}
		if (CheckForBlockage(mi)) {
			m_nTimer += 4;
			return;
		}
	}
	if (!CStreaming::HasModelLoaded(mi))
		return;
	CVehicle* pVehicle;

	CVector pos;
	if (CModelInfo::IsBoatModel(mi)){
		CBoat* pBoat = new CBoat(mi, PARKED_VEHICLE);
		if (!pBoat)
			return;
		pos = m_vecPos;
		pVehicle = pBoat;
		if (pos.z <= -100.0f)
			pos.z = CWorld::FindGroundZForCoord(pos.x, pos.y);
		pBoat->bExtendedRange = true;
	}else{
		bool groundFound;
		pos = m_vecPos;
		if (pos.z > -100.0f){
			pos.z = CWorld::FindGroundZFor3DCoord(pos.x, pos.y, pos.z, &groundFound);
		}else{
			groundFound = false;
			CColPoint cp;
			CEntity* pEntity;
			groundFound = CWorld::ProcessVerticalLine(CVector(pos.x, pos.y, 1000.0f), -1000.0f,
				cp, pEntity, true, false, false, false, false, false, nil);
			if (groundFound)
				pos.z = cp.point.z;
		}
		if (!groundFound) {
			debug("CCarGenerator::DoInternalProcessing - can't find ground z for new car x = %f y = %f \n", m_vecPos.x, m_vecPos.y);
			return;
		}
		if (((CVehicleModelInfo*)CModelInfo::GetModelInfo(mi))->m_vehicleType == VEHICLE_TYPE_BIKE) {
			CBike* pBike = new CBike(mi, PARKED_VEHICLE);
			if (!pBike)
				return;
			pBike->bIsStanding = true;
			pVehicle = pBike;
		}
		else {
			CAutomobile* pCar = new CAutomobile(mi, PARKED_VEHICLE);
			if (!pCar)
				return;
			pVehicle = pCar;
		}
		// pVehicle->GetDistanceFromCentreOfMassToBaseOfModel();
		pVehicle->bLightsOn = false;
	}
	pVehicle->bIsStatic = false;
	pVehicle->bEngineOn = false;
	pos.z += pVehicle->GetDistanceFromCentreOfMassToBaseOfModel();
	pVehicle->SetPosition(pos);
	pVehicle->SetOrientation(0.0f, 0.0f, DEGTORAD(m_fAngle));
	pVehicle->SetStatus(STATUS_ABANDONED);
	pVehicle->m_nDoorLock = CARLOCK_UNLOCKED;
	CWorld::Add(pVehicle);
	if (CGeneral::GetRandomNumberInRange(0, 100) < m_nAlarm)
		pVehicle->m_nAlarmState = -1;
	if (CGeneral::GetRandomNumberInRange(0, 100) < m_nDoorlock)
		pVehicle->m_nDoorLock = CARLOCK_LOCKED;
	if (m_nColor1 != -1 && m_nColor2 != -1) {
		pVehicle->m_currentColour1 = m_nColor1;
		pVehicle->m_currentColour2 = m_nColor2;
	}
	else if (m_nModelIndex < -1) {
		m_nColor1 = pVehicle->m_currentColour1;
		m_nColor2 = pVehicle->m_currentColour2;
	}
	CVisibilityPlugins::SetClumpAlpha(pVehicle->GetClump(), 0);
	m_nVehicleHandle = CPools::GetVehiclePool()->GetIndex(pVehicle);
	/* I don't think this is a correct comparasion */
#ifdef FIX_BUGS
	if (m_nUsesRemaining < UINT16_MAX)
		--m_nUsesRemaining;
#else
	if (m_nUsesRemaining < ~0)
		--m_nUsesRemaining;
#endif
	m_nTimer = CalcNextGen();
	if (m_nUsesRemaining == 0)
		--CTheCarGenerators::CurrentActiveCount;
}

void CCarGenerator::Process()
{
	if (m_nVehicleHandle == -1 && 
		(CTheCarGenerators::GenerateEvenIfPlayerIsCloseCounter || CTimer::GetTimeInMilliseconds() >= m_nTimer) &&
		m_nUsesRemaining != 0 && CheckIfWithinRangeOfAnyPlayers())
		DoInternalProcessing();
	if (m_nVehicleHandle == -1)
		return;
	CVehicle* pVehicle = CPools::GetVehiclePool()->GetAt(m_nVehicleHandle);
	if (!pVehicle){
		m_nVehicleHandle = -1;
		return;
	}
	if (pVehicle->GetStatus() != STATUS_PLAYER)
		return;
	m_nTimer += 60000;
	m_nVehicleHandle = -1;
	m_bIsBlocking = true;
	pVehicle->bExtendedRange = false;
	if (m_nModelIndex < 0)
		m_nModelIndex = -1;
}

void CCarGenerator::Setup(float x, float y, float z, float angle, int32 mi, int16 color1, int16 color2, uint8 force, uint8 alarm, uint8 lock, uint16 min_delay, uint16 max_delay)
{
	CMatrix m1, m2, m3; /* Unused but present on stack, so I'll leave them. */
	m_vecPos = CVector(x, y, z);
	m_fAngle = angle;
	m_nModelIndex = mi;
	m_nColor1 = color1;
	m_nColor2 = color2;
	m_bForceSpawn = force;
	m_nAlarm = alarm;
	m_nDoorlock = lock;
	m_nMinDelay = min_delay;
	m_nMaxDelay = max_delay;
	m_nVehicleHandle = -1;
	m_nTimer = CTimer::GetTimeInMilliseconds() + 1;
	m_nUsesRemaining = 0;
	m_bIsBlocking = false;
}

bool CCarGenerator::CheckForBlockage(int32 mi)
{
	int16 entities;
	CEntity* pEntities[8];
	CColModel* pColModel = CModelInfo::GetColModel(mi);
	CWorld::FindObjectsKindaColliding(CVector(m_vecPos), pColModel->boundingSphere.radius, 1, &entities, 8, pEntities, false, true, true, false, false);
	for (int i = 0; i < entities; i++) {
		if (m_vecPos.z + pColModel->boundingBox.min.z < pEntities[i]->GetPosition().z + pEntities[i]->GetColModel()->boundingBox.max.z + 1.0f &&
			m_vecPos.z + pColModel->boundingBox.max.z > pEntities[i]->GetPosition().z + pEntities[i]->GetColModel()->boundingBox.min.z - 1.0f) {
			m_bIsBlocking = true;
			return true;
		}
	}
	return false;
}

bool CCarGenerator::CheckIfWithinRangeOfAnyPlayers()
{
	CVector2D direction = FindPlayerCentreOfWorld(CWorld::PlayerInFocus) - m_vecPos;
	float distance = direction.Magnitude();
	float farclip = 110.0f * TheCamera.GenerationDistMultiplier;
	float nearclip = farclip - 20.0f;
	bool canBeRemoved = (m_nModelIndex > 0 && CModelInfo::IsBoatModel(m_nModelIndex) && 165.0f * TheCamera.GenerationDistMultiplier > distance &&
		TheCamera.IsSphereVisible(m_vecPos, 0.0f) && !COcclusion::IsPositionOccluded(m_vecPos, 0.0f)); 
	if (distance >= farclip && !canBeRemoved){
		if (m_bIsBlocking)
			m_bIsBlocking = false;
		return false;
	}
	if (CTheCarGenerators::GenerateEvenIfPlayerIsCloseCounter)
		return true;
	if (m_bIsBlocking)
		return false;
	if (distance < nearclip && !m_bForceSpawn)
		return false;
	return DotProduct2D(direction, FindPlayerSpeed()) <= 0;
}

void CTheCarGenerators::Process()
{
	if (FindPlayerTrain() || CCutsceneMgr::IsCutsceneProcessing())
		return;
	if (++CTheCarGenerators::ProcessCounter == 4)
		CTheCarGenerators::ProcessCounter = 0;
	for (uint32 i = ProcessCounter; i < NumOfCarGenerators; i += 4)
		CTheCarGenerators::CarGeneratorArray[i].Process();
	if (GenerateEvenIfPlayerIsCloseCounter)
		GenerateEvenIfPlayerIsCloseCounter--;
}

int32 CTheCarGenerators::CreateCarGenerator(float x, float y, float z, float angle, int32 mi, int16 color1, int16 color2, uint8 force, uint8 alarm, uint8 lock, uint16 min_delay, uint16 max_delay)
{
	if (NumOfCarGenerators < NUM_CARGENS)
		CarGeneratorArray[NumOfCarGenerators++].Setup(x, y, z, angle, mi, color1, color2, force, alarm, lock, min_delay, max_delay);
	return NumOfCarGenerators - 1;
}

#ifdef AIRPORT_SAFEHOUSE
static bool
CanRemoveHangarVehicle(CVehicle *vehicle)
{
	return vehicle && vehicle != FindPlayerVehicle() && !vehicle->pDriver &&
		vehicle->m_nNumGettingIn == 0 && vehicle->m_nNumPassengers == 0;
}

int32 CTheCarGenerators::EnsureCarGenerator(float x, float y, float z, float angle, int32 mi, bool switchOn)
{
	if (mi < 0 || mi >= MODELINFOSIZE)
		return -1;
	CBaseModelInfo *pReqInfo = CModelInfo::GetModelInfo(mi);
	if (!pReqInfo || pReqInfo->GetModelType() != MITYPE_VEHICLE)
		return -1;

	int32 foundIdx = -1;
	for (uint32 i = 0; i < NumOfCarGenerators; i++) {
		CCarGenerator &gen = CarGeneratorArray[i];
		float dx = gen.m_vecPos.x - x;
		float dy = gen.m_vecPos.y - y;
		if (dx * dx + dy * dy < 4.0f) {
			foundIdx = (int32)i;
			break;
		}
	}
	if (foundIdx == -1) {
		if (NumOfCarGenerators >= NUM_CARGENS)
			return -1;
		foundIdx = CreateCarGenerator(x, y, z, angle, mi, -1, -1, 1, 0, 0, 0, 10000);
	}
	if (foundIdx >= 0) {
		CCarGenerator &gen = CarGeneratorArray[foundIdx];
		gen.m_fAngle = angle;
		if (gen.m_nModelIndex != mi) {
			if (gen.m_nVehicleHandle != -1) {
				CVehicle *pOldVeh = CPools::GetVehiclePool()->GetAt(gen.m_nVehicleHandle);
				if (CanRemoveHangarVehicle(pOldVeh)) {
					CWorld::Remove(pOldVeh);
					delete pOldVeh;
					gen.m_nVehicleHandle = -1;
				}
			}
			gen.m_nModelIndex = mi;
			gen.m_nTimer = 0;
			gen.m_bIsBlocking = false;
			if (switchOn)
				GenerateEvenIfPlayerIsCloseCounter = 4;
		}
		if (switchOn) {
			if (gen.m_nUsesRemaining == 0) {
				gen.SwitchOn();
				GenerateEvenIfPlayerIsCloseCounter = 4;
			}
		} else if (gen.m_nUsesRemaining != 0) {
			gen.SwitchOff();
		}
	}
	return foundIdx;
}

CVehicle *CTheCarGenerators::SpawnOrReplaceAtCarGenerator(int32 genIdx, int32 mi)
{
	if (genIdx < 0 || (uint32)genIdx >= NumOfCarGenerators)
		return nil;

	CCarGenerator &gen = CarGeneratorArray[genIdx];
	if (mi < 0 || mi >= MODELINFOSIZE)
		return nil;
	CBaseModelInfo *pInfo = CModelInfo::GetModelInfo(mi);
	if (!pInfo || pInfo->GetModelType() != MITYPE_VEHICLE)
		return nil;

	// 1. Ensure target aircraft model is loaded synchronously BEFORE removing existing bay vehicle
	if (!CStreaming::HasModelLoaded(mi)) {
		CStreaming::RequestModel(mi, STREAMFLAGS_DEPENDENCY);
		CStreaming::LoadAllRequestedModels(false);
	}
	if (!CStreaming::HasModelLoaded(mi))
		return nil;

	// Check whether pool has a free slot OR an existing removable vehicle in/tracked by the bay
	CVehicle *pTracked = (gen.m_nVehicleHandle != -1) ? CPools::GetVehiclePool()->GetAt(gen.m_nVehicleHandle) : nil;
	if (pTracked && !CanRemoveHangarVehicle(pTracked))
		return nil;

	// An extra aircraft must leave a free slot unless it replaces a vehicle in the bay.
	if (!pTracked && CPools::GetVehiclePool()->GetNoOfFreeSpaces() <= 1) {
		bool bHasStrayRemovable = false;
		int32 poolSz = CPools::GetVehiclePool()->GetSize();
		for (int32 i = 0; i < poolSz; i++) {
			CVehicle *pVeh = CPools::GetVehiclePool()->GetSlot(i);
			if (!CanRemoveHangarVehicle(pVeh) || pVeh->VehicleCreatedBy == MISSION_VEHICLE)
				continue;
			float dx = pVeh->GetPosition().x - gen.m_vecPos.x;
			float dy = pVeh->GetPosition().y - gen.m_vecPos.y;
			float dz = Abs(pVeh->GetPosition().z - gen.m_vecPos.z);
			if (dx * dx + dy * dy < 8.5f * 8.5f && dz < 6.0f) {
				bHasStrayRemovable = true;
				break;
			}
		}
		if (!bHasStrayRemovable)
			return nil;
	}

	// 2. Remove tracked old vehicle if unoccupied
	if (pTracked) {
		CWorld::Remove(pTracked);
		delete pTracked;
	}
	gen.m_nVehicleHandle = -1;

	// 3. Sweep any stray driverless non-mission vehicle left inside the hangar bay (8.5m radius)
	int32 poolSz = CPools::GetVehiclePool()->GetSize();
	for (int32 i = 0; i < poolSz; i++) {
		CVehicle *pVeh = CPools::GetVehiclePool()->GetSlot(i);
		if (!CanRemoveHangarVehicle(pVeh) || pVeh->VehicleCreatedBy == MISSION_VEHICLE)
			continue;
		float dx = pVeh->GetPosition().x - gen.m_vecPos.x;
		float dy = pVeh->GetPosition().y - gen.m_vecPos.y;
		float dz = Abs(pVeh->GetPosition().z - gen.m_vecPos.z);
		if (dx * dx + dy * dy < 8.5f * 8.5f && dz < 6.0f) {
			CWorld::Remove(pVeh);
			delete pVeh;
		}
	}

	if (CPools::GetVehiclePool()->GetNoOfFreeSpaces() == 0)
		return nil;

	// 4. Spawn directly into bay (bypasses NumParkedCars >= 10 cap and keeps full 255 alpha for camera showcase)
	CVehicle *pVehicle = nil;
	CVector pos = gen.m_vecPos;
	if (CModelInfo::IsBoatModel(mi)) {
		CBoat *pBoat = new CBoat(mi, PARKED_VEHICLE);
		if (!pBoat)
			return nil;
		if (pos.z <= -100.0f)
			pos.z = CWorld::FindGroundZForCoord(pos.x, pos.y);
		pBoat->bExtendedRange = true;
		pVehicle = pBoat;
	} else {
		bool groundFound = false;
		float gz = CWorld::FindGroundZFor3DCoord(pos.x, pos.y, pos.z + 2.0f, &groundFound);
		if (groundFound)
			pos.z = gz;
		if (((CVehicleModelInfo *)CModelInfo::GetModelInfo(mi))->m_vehicleType == VEHICLE_TYPE_BIKE) {
			CBike *pBike = new CBike(mi, PARKED_VEHICLE);
			if (!pBike)
				return nil;
			pBike->bIsStanding = true;
			pVehicle = pBike;
		} else {
			pVehicle = new CAutomobile(mi, PARKED_VEHICLE);
			if (!pVehicle)
				return nil;
		}
		pVehicle->bLightsOn = false;
	}

	pVehicle->bIsStatic = false;
	pVehicle->bEngineOn = false;
	pos.z += pVehicle->GetDistanceFromCentreOfMassToBaseOfModel();
	pVehicle->SetPosition(pos);
	pVehicle->SetOrientation(0.0f, 0.0f, DEGTORAD(gen.m_fAngle));
	pVehicle->SetStatus(STATUS_ABANDONED);
	pVehicle->m_nDoorLock = CARLOCK_UNLOCKED;
	CWorld::Add(pVehicle);

	gen.m_nModelIndex = mi;
	gen.m_nVehicleHandle = CPools::GetVehiclePool()->GetIndex(pVehicle);
	gen.m_nTimer = gen.CalcNextGen();
	gen.m_bIsBlocking = false;
	if (gen.m_nUsesRemaining == 0)
		gen.SwitchOn();

	return pVehicle;
}
#endif

void CTheCarGenerators::Init()
{
	GenerateEvenIfPlayerIsCloseCounter = 0;
	NumOfCarGenerators = 0;
	ProcessCounter = 0;
	CurrentActiveCount = 0;
}

void CTheCarGenerators::SaveAllCarGenerators(uint8 *buffer, uint32 *size)
{
#ifdef FORK_VERSIONED_SAVES
	uint8 *bufStart = buffer;
	const uint32 nGeneralDataSize = sizeof(NumOfCarGenerators) + sizeof(CurrentActiveCount) + sizeof(ProcessCounter) + sizeof(GenerateEvenIfPlayerIsCloseCounter);
INITSAVEBUF
	WriteSaveBuf(buffer, nGeneralDataSize);
	WriteSaveBuf(buffer, NumOfCarGenerators);
	WriteSaveBuf(buffer, CurrentActiveCount);
	WriteSaveBuf(buffer, ProcessCounter);
	WriteSaveBuf(buffer, GenerateEvenIfPlayerIsCloseCounter);
	WriteSaveBuf(buffer, NumOfCarGenerators);
	for (uint32 i = 0; i < NumOfCarGenerators; i++)
		WriteSaveBuf(buffer, CarGeneratorArray[i]);
	*size = (uint32)(buffer - bufStart);
VALIDATESAVEBUF(*size)
#else
	const uint32 nGeneralDataSize = sizeof(NumOfCarGenerators) + sizeof(CurrentActiveCount) + sizeof(ProcessCounter) + sizeof(GenerateEvenIfPlayerIsCloseCounter) + sizeof(int16);
	*size = sizeof(int) + nGeneralDataSize + sizeof(uint32) + sizeof(CarGeneratorArray) + SAVE_HEADER_SIZE;
INITSAVEBUF
	WriteSaveHeader(buffer, 'C','G','N','\0', *size - SAVE_HEADER_SIZE);

	WriteSaveBuf(buffer, nGeneralDataSize);
	WriteSaveBuf(buffer, NumOfCarGenerators);
	WriteSaveBuf(buffer, CurrentActiveCount);
	WriteSaveBuf(buffer, ProcessCounter);
	WriteSaveBuf(buffer, GenerateEvenIfPlayerIsCloseCounter);
	WriteSaveBuf(buffer, (int16)0); // alignment
	WriteSaveBuf(buffer, (uint32)sizeof(CarGeneratorArray));
	for (int i = 0; i < NUM_CARGENS; i++)
		WriteSaveBuf(buffer, CarGeneratorArray[i]);
VALIDATESAVEBUF(*size)
#endif
}

void CTheCarGenerators::LoadAllCarGenerators(uint8* buffer, uint32 size)
{
	NumOfCarGenerators = 0;
	GenerateEvenIfPlayerIsCloseCounter = 0;
	CurrentActiveCount = 0;
	ProcessCounter = 0;

#ifdef FORK_VERSIONED_SAVES
	const uint32 nGeneralDataSize = sizeof(NumOfCarGenerators) + sizeof(CurrentActiveCount) + sizeof(ProcessCounter) + sizeof(GenerateEvenIfPlayerIsCloseCounter);
	Init();
INITSAVEBUF
	uint32 tmp = 0;
	ReadSaveBuf(&tmp, buffer);
	assert(tmp == nGeneralDataSize);
	ReadSaveBuf(&NumOfCarGenerators, buffer);
	ReadSaveBuf(&CurrentActiveCount, buffer);
	ReadSaveBuf(&ProcessCounter, buffer);
	ReadSaveBuf(&GenerateEvenIfPlayerIsCloseCounter, buffer);
	uint32 count = 0;
	ReadSaveBuf(&count, buffer);
	uint32 toLoad = Min(count, (uint32)NUM_CARGENS);
	for (uint32 i = 0; i < toLoad; i++)
		ReadSaveBuf(&CarGeneratorArray[i], buffer);
	if (count > toLoad)
		SkipSaveBuf(buffer, (int32)((count - toLoad) * sizeof(CCarGenerator)));
	NumOfCarGenerators = toLoad;
VALIDATESAVEBUF(size)
#else
	const int32 nGeneralDataSize = sizeof(NumOfCarGenerators) + sizeof(CurrentActiveCount) + sizeof(ProcessCounter) + sizeof(GenerateEvenIfPlayerIsCloseCounter) + sizeof(int16);
	Init();
INITSAVEBUF
	CheckSaveHeader(buffer, 'C','G','N','\0', size - SAVE_HEADER_SIZE);
	uint32 tmp;
	ReadSaveBuf(&tmp, buffer);
	assert(tmp == nGeneralDataSize);
	ReadSaveBuf(&NumOfCarGenerators, buffer);
	ReadSaveBuf(&CurrentActiveCount, buffer);
	ReadSaveBuf(&ProcessCounter, buffer);
	ReadSaveBuf(&GenerateEvenIfPlayerIsCloseCounter, buffer);
	SkipSaveBuf(buffer, 2);
	ReadSaveBuf(&tmp, buffer);
	assert(tmp == sizeof(CarGeneratorArray));
	for (int i = 0; i < NUM_CARGENS; i++) 
		ReadSaveBuf(&CarGeneratorArray[i], buffer);
VALIDATESAVEBUF(size)
#endif
}

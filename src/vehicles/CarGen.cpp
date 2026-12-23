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
#ifdef AIRPORT_SAFEHOUSE
#include "ColStore.h"
#include "Pickups.h"
#include "Replay.h"
#include <cmath>

// The selected model may change before the next spawn. Only trust a placement from this session.
static int32 s_hangarParkedModel = -1;
#endif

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
#ifdef AIRPORT_SAFEHOUSE
	if (IsAirportHangar()) {
		if (!SpawnHangarAircraft(m_nModelIndex, true, nil))
			m_nTimer = CTimer::GetTimeInMilliseconds() + 1000;
		return;
	}
#endif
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
#ifdef AIRPORT_SAFEHOUSE
	// CheckIfWithinRangeOfAnyPlayers calls IsBoatModel, which assumes an IDE entry.
	if (IsAirportHangar() && (CReplay::IsPlayingBack() || !CModelInfo::GetModelInfo(m_nModelIndex)))
		return;
#endif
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
bool CCarGenerator::IsAirportHangar() const
{
	return m_bForceSpawn == 1 && m_nColor1 == -1 && m_nColor2 == -1 &&
		m_nAlarm == 0 && m_nDoorlock == 0 && m_nMinDelay == 0 && m_nMaxDelay == 10000 &&
		CPickups::IsAirportHangarSlot(m_vecPos, m_fAngle, m_nModelIndex);
}

int32 CTheCarGenerators::FindAirportHangar()
{
	for (uint32 i = 0; i < NumOfCarGenerators; i++)
		if (CarGeneratorArray[i].IsAirportHangar())
			return (int32)i;
	return -1;
}

int32 CTheCarGenerators::EnsureCarGenerator(float x, float y, float z, float angle, int32 mi, bool switchOn)
{
	if (!CPickups::IsAirportHangarSlot(CVector(x, y, z), angle, mi))
		return -1;
	CBaseModelInfo *pReqInfo = CModelInfo::GetModelInfo(mi);
	if (!pReqInfo || pReqInfo->GetModelType() != MITYPE_VEHICLE)
		return -1;

	int32 foundIdx = FindAirportHangar();
	if (foundIdx == -1) {
		if (NumOfCarGenerators >= NUM_CARGENS)
			return -1;
		foundIdx = CreateCarGenerator(x, y, z, angle, mi, -1, -1, 1, 0, 0, 0, 10000);
	}
	if (foundIdx >= 0) {
		CCarGenerator &gen = CarGeneratorArray[foundIdx];
		if (gen.m_nModelIndex != mi) {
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

static bool
CanRemoveHangarVehicle(CVehicle *vehicle, const CVector &bay)
{
	if (!vehicle || vehicle->GetModelIndex() != s_hangarParkedModel ||
	    vehicle->VehicleCreatedBy != PARKED_VEHICLE || vehicle->GetStatus() != STATUS_ABANDONED ||
	    vehicle == FindPlayerVehicle() || vehicle->bHasBeenOwnedByPlayer || vehicle->bIsLocked ||
	    vehicle->bIsBeingCarJacked || vehicle->m_nDoorLock != CARLOCK_UNLOCKED ||
	    !vehicle->m_entryInfoList.first || vehicle->bRemoveFromWorld || vehicle->pDriver ||
	    vehicle->m_nNumPassengers || vehicle->m_nNumGettingIn ||
	    vehicle->m_nGettingInFlags || vehicle->m_nGettingOutFlags)
		return false;
	for (int32 i = 0; i < ARRAY_SIZE(vehicle->pPassengers); i++)
		if (vehicle->pPassengers[i])
			return false;
	const CVector d = vehicle->GetPosition() - bay;
	return CVector2D(d).MagnitudeSqr() <= SQR(2.0f) && Abs(d.z) < 4.0f &&
		vehicle->GetMoveSpeed().MagnitudeSqr() <= SQR(0.01f) &&
		vehicle->GetTurnSpeed().MagnitudeSqr() <= SQR(0.01f) && vehicle->CanBeDeleted();
}

static CBox
HangarWorldBounds(const CMatrix &matrix, const CBox &box)
{
	// Project the offset local COL box onto world axes, including roll and pitch.
	const CVector centre = matrix * ((box.min + box.max) * 0.5f);
	const CVector half = (box.max - box.min) * 0.5f;
	const CVector r = matrix.GetRight() * half.x;
	const CVector f = matrix.GetForward() * half.y;
	const CVector u = matrix.GetUp() * half.z;
	const CVector extent(Abs(r.x) + Abs(f.x) + Abs(u.x), Abs(r.y) + Abs(f.y) + Abs(u.y),
		Abs(r.z) + Abs(f.z) + Abs(u.z));
	CBox bounds;
	bounds.Set(centre - extent, centre + extent);
	return bounds;
}

static bool
HangarBoundsOverlap(const CBox &a, const CBox &b)
{
	const float gap = 0.20f;
	return a.min.x <= b.max.x + gap && b.min.x <= a.max.x + gap &&
		a.min.y <= b.max.y + gap && b.min.y <= a.max.y + gap &&
		a.min.z <= b.max.z + gap && b.min.z <= a.max.z + gap;
}

// Tested before the aircraft is created, so a blocked bay costs no vehicle construction.
static bool
HangarBayBlocked(const CMatrix &matrix, const CColModel &col, CVehicle *replacing)
{
	const CBox bay = HangarWorldBounds(matrix, col.boundingBox);
	CVehiclePool *vehicles = CPools::GetVehiclePool();
	for (int32 i = 0; i < vehicles->GetSize(); i++) {
		CVehicle *other = vehicles->GetSlot(i);
		if (!other || other == replacing || !other->m_entryInfoList.first)
			continue;
		if (HangarBoundsOverlap(bay, HangarWorldBounds(other->GetMatrix(), other->GetColModel()->boundingBox)))
			return true;
	}
	CPedPool *peds = CPools::GetPedPool();
	for (int32 i = 0; i < peds->GetSize(); i++) {
		CPed *ped = peds->GetSlot(i);
		if (ped && ped->m_entryInfoList.first &&
		    HangarBoundsOverlap(bay, HangarWorldBounds(ped->GetMatrix(), ped->GetColModel()->boundingBox)))
			return true;
	}
	for (int32 i = 0; i < col.numSpheres; i++) {
		const CColSphere &sphere = col.spheres[i];
		if (CWorld::TestSphereAgainstWorld(matrix * sphere.center, sphere.radius, nil,
		    false, false, false, true, false, false))
			return true;
	}
	return false;
}

static CVehicle *
HangarSpawnFailed(int32 *outFailure, int32 reason)
{
	if (outFailure)
		*outFailure = reason;
	return nil;
}

CVehicle *CCarGenerator::SpawnHangarAircraft(int32 mi, bool automatic, int32 *outFailure)
{
	if (!CPickups::PrepareHangarAircraft(mi, !automatic))
		return HangarSpawnFailed(outFailure, HANGAR_SPAWN_NOT_READY);
	if (!CColStore::HasCollisionLoaded(CVector2D(m_vecPos)))
		return HangarSpawnFailed(outFailure, HANGAR_SPAWN_UNAVAILABLE);
	bool groundFound = false;
	const float ground = CWorld::FindGroundZFor3DCoord(m_vecPos.x, m_vecPos.y, m_vecPos.z + 2.0f, &groundFound);
	if (!groundFound || !std::isfinite(ground) || Abs(ground - m_vecPos.z) > 6.0f)
		return HangarSpawnFailed(outFailure, HANGAR_SPAWN_UNAVAILABLE);

	CVehiclePool *pool = CPools::GetVehiclePool();
	if (!pool || !CPools::GetPedPool())
		return HangarSpawnFailed(outFailure, HANGAR_SPAWN_UNAVAILABLE);
	CVehicle *old = pool->GetAt(m_nVehicleHandle);
	if (!CanRemoveHangarVehicle(old, m_vecPos))
		old = nil; // Still an obstacle if it intersects the bay.

	// Same placement the aircraft gets below: base of the COL box on the ground, nose to m_fAngle.
	// PrepareHangarAircraft has checked that the model's collision is complete.
	const CColModel &col = *CModelInfo::GetModelInfo(mi)->GetColModel();
	const float baseBefore = -col.boundingBox.min.z;
	CMatrix bayMatrix;
	bayMatrix.SetRotate(0.0f, 0.0f, DEGTORAD(m_fAngle));
	bayMatrix.Translate(CVector(m_vecPos.x, m_vecPos.y, ground + baseBefore));
	if (!std::isfinite(bayMatrix.GetPosition().z))
		return HangarSpawnFailed(outFailure, HANGAR_SPAWN_UNAVAILABLE);
	if (HangarBayBlocked(bayMatrix, col, old))
		return HangarSpawnFailed(outFailure, HANGAR_SPAWN_BAY_BLOCKED);
	if (pool->GetNoOfFreeSpaces() < (old ? 1 : 2))
		return HangarSpawnFailed(outFailure, HANGAR_SPAWN_UNAVAILABLE);

	CVehicle *candidate = new CAutomobile(mi, PARKED_VEHICLE);
	if (!candidate)
		return HangarSpawnFailed(outFailure, HANGAR_SPAWN_UNAVAILABLE);
	candidate->bLightsOn = false;
	candidate->bIsStatic = false;
	candidate->bEngineOn = false;
	// The first CAutomobile of a model sets up its suspension lines and gear in the shared COL,
	// which can lower the box. Place and test again with the box the vehicle will really use.
	const float baseAfter = candidate->GetDistanceFromCentreOfMassToBaseOfModel();
	if (baseAfter != baseBefore) {
		bayMatrix.SetRotate(0.0f, 0.0f, DEGTORAD(m_fAngle));
		bayMatrix.Translate(CVector(m_vecPos.x, m_vecPos.y, ground + baseAfter));
		if (!std::isfinite(bayMatrix.GetPosition().z)) {
			delete candidate; // Not yet in CWorld.
			return HangarSpawnFailed(outFailure, HANGAR_SPAWN_UNAVAILABLE);
		}
		if (HangarBayBlocked(bayMatrix, *candidate->GetColModel(), old)) {
			delete candidate; // Not yet in CWorld.
			return HangarSpawnFailed(outFailure, HANGAR_SPAWN_BAY_BLOCKED);
		}
	}
	candidate->SetMatrix(bayMatrix);
	candidate->SetStatus(STATUS_ABANDONED);
	candidate->m_nDoorLock = CARLOCK_UNLOCKED;
	if (!CPickups::CanPlaceAirportEntity(*candidate)) {
		delete candidate; // Not yet in CWorld.
		return HangarSpawnFailed(outFailure, HANGAR_SPAWN_UNAVAILABLE);
	}

	if (old) {
		CWorld::Remove(old);
		delete old;
	}
	CWorld::Add(candidate);
	if (automatic)
		CVisibilityPlugins::SetClumpAlpha(candidate->GetClump(), 0);
	m_nModelIndex = s_hangarParkedModel = mi;
	m_nVehicleHandle = pool->GetIndex(candidate);
	m_nTimer = CalcNextGen();
	m_bIsBlocking = false;
	if (automatic && m_nUsesRemaining < UINT16_MAX) {
		if (--m_nUsesRemaining == 0)
			--CTheCarGenerators::CurrentActiveCount;
	} else if (m_nUsesRemaining == 0)
		SwitchOn();
	if (outFailure)
		*outFailure = HANGAR_SPAWN_OK;
	return candidate;
}

CVehicle *CTheCarGenerators::SpawnOrReplaceAtCarGenerator(int32 genIdx, int32 mi, int32 *outFailure)
{
	if (genIdx < 0 || (uint32)genIdx >= NumOfCarGenerators || !CarGeneratorArray[genIdx].IsAirportHangar())
		return HangarSpawnFailed(outFailure, HANGAR_SPAWN_UNAVAILABLE);
	return CarGeneratorArray[genIdx].SpawnHangarAircraft(mi, false, outFailure);
}
#endif

void CTheCarGenerators::Init()
{
#ifdef AIRPORT_SAFEHOUSE
	s_hangarParkedModel = -1;
#endif
	GenerateEvenIfPlayerIsCloseCounter = 0;
	NumOfCarGenerators = 0;
	ProcessCounter = 0;
	CurrentActiveCount = 0;
}

#ifdef FORK_VERSIONED_SAVES
// One generator in a save: every member in declaration order, no padding (42 bytes).
static const uint32 kSavedCarGenBytes = sizeof(int32) + 3 * sizeof(float) + sizeof(float) + 2 * sizeof(int16) +
	3 * sizeof(uint8) + 2 * sizeof(int16) + sizeof(uint32) + sizeof(int32) + sizeof(uint16) + sizeof(bool);
#endif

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
	for (uint32 i = 0; i < NumOfCarGenerators; i++) {
		const CCarGenerator &gen = CarGeneratorArray[i];
		WriteSaveBuf(buffer, gen.m_nModelIndex);
		WriteSaveBuf(buffer, gen.m_vecPos.x);
		WriteSaveBuf(buffer, gen.m_vecPos.y);
		WriteSaveBuf(buffer, gen.m_vecPos.z);
		WriteSaveBuf(buffer, gen.m_fAngle);
		WriteSaveBuf(buffer, gen.m_nColor1);
		WriteSaveBuf(buffer, gen.m_nColor2);
		WriteSaveBuf(buffer, gen.m_bForceSpawn);
		WriteSaveBuf(buffer, gen.m_nAlarm);
		WriteSaveBuf(buffer, gen.m_nDoorlock);
		WriteSaveBuf(buffer, gen.m_nMinDelay);
		WriteSaveBuf(buffer, gen.m_nMaxDelay);
		WriteSaveBuf(buffer, gen.m_nTimer);
		WriteSaveBuf(buffer, gen.m_nVehicleHandle);
		WriteSaveBuf(buffer, gen.m_nUsesRemaining);
		WriteSaveBuf(buffer, gen.m_bIsBlocking);
	}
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
	const uint32 kHeadBytes = sizeof(uint32) + nGeneralDataSize + sizeof(uint32);
	if (size < kHeadBytes) {
		SaveLoadFail("car generators: block too short");
		return;
	}
	uint32 tmp = 0;
	ReadSaveBuf(&tmp, buffer);
	ReadSaveBuf(&NumOfCarGenerators, buffer);
	ReadSaveBuf(&CurrentActiveCount, buffer);
	ReadSaveBuf(&ProcessCounter, buffer);
	ReadSaveBuf(&GenerateEvenIfPlayerIsCloseCounter, buffer);
	uint32 count = 0;
	ReadSaveBuf(&count, buffer);
	if (tmp != nGeneralDataSize || count > (size - kHeadBytes) / kSavedCarGenBytes) {
		Init();
		SaveLoadFail("car generators: bad header or count");
		return;
	}
	uint32 toLoad = Min(count, (uint32)NUM_CARGENS);
	for (uint32 i = 0; i < count; i++) {
		// Generators beyond what this build holds are read and dropped.
		CCarGenerator dropped;
		CCarGenerator &gen = i < toLoad ? CarGeneratorArray[i] : dropped;
		ReadSaveBuf(&gen.m_nModelIndex, buffer);
		ReadSaveBuf(&gen.m_vecPos.x, buffer);
		ReadSaveBuf(&gen.m_vecPos.y, buffer);
		ReadSaveBuf(&gen.m_vecPos.z, buffer);
		ReadSaveBuf(&gen.m_fAngle, buffer);
		ReadSaveBuf(&gen.m_nColor1, buffer);
		ReadSaveBuf(&gen.m_nColor2, buffer);
		ReadSaveBuf(&gen.m_bForceSpawn, buffer);
		ReadSaveBuf(&gen.m_nAlarm, buffer);
		ReadSaveBuf(&gen.m_nDoorlock, buffer);
		ReadSaveBuf(&gen.m_nMinDelay, buffer);
		ReadSaveBuf(&gen.m_nMaxDelay, buffer);
		ReadSaveBuf(&gen.m_nTimer, buffer);
		ReadSaveBuf(&gen.m_nVehicleHandle, buffer);
		ReadSaveBuf(&gen.m_nUsesRemaining, buffer);
		ReadSaveBuf(&gen.m_bIsBlocking, buffer);
	}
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
#ifdef AIRPORT_SAFEHOUSE
	// Parked cars are not restored with the generator block. Never adopt a saved pool reference.
	for (uint32 i = 0; i < NumOfCarGenerators; i++)
		if (CarGeneratorArray[i].IsAirportHangar())
			CarGeneratorArray[i].m_nVehicleHandle = -1;
#endif
}

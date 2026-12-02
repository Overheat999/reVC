#include "common.h"

#ifdef AIR_UNIT_MANAGER

#include "AirUnitMgr.h"
#include "Boat.h"
#include "Camera.h"
#include "CarCtrl.h"
#include "General.h"
#include "ModelIndices.h"
#include "Ped.h"
#include "Particle.h"
#include "PedType.h"
#include "Plane.h"
#include "Pools.h"
#include "Population.h"
#include "Replay.h"
#include "Streaming.h"
#include "Timer.h"
#include "Vehicle.h"
#include "WeaponInfo.h"
#include "World.h"

CAirUnitSlot CAirUnitMgr::s_aSlots[MAX_AIR_UNITS];
bool CAirUnitMgr::s_bInitialised = false;

static CPlaneNode *s_pLoopPathNodes = nil;
static int32 s_nLoopPathNodes = 0;
static float s_fLoopPathTotalLen = 0.0f;

static void
ConfigureDefaultSlots(CAirUnitSlot *aSlots)
{
	for(int32 i = 0; i < MAX_AIR_UNITS; i++){
		aSlots[i].m_bConfigured = false;
		aSlots[i].m_profile.m_eRole = AIRUNIT_ROLE_NONE;
		aSlots[i].m_profile.m_nVehModelId = -1;
		aSlots[i].m_profile.m_nPilotModelId = -1;
		aSlots[i].m_profile.m_nPilotPedType = PEDTYPE_CIVMALE;
		aSlots[i].m_profile.m_fMaxHealth = 1000.0f;
		aSlots[i].m_profile.m_fExplosionDamageScale = 1.0f;
		aSlots[i].m_profile.m_fCruiseSpeedKmh = 170.0f;
		aSlots[i].m_profile.m_fAltOffset = 40.0f;
		aSlots[i].m_profile.m_nRespawnMs = 120000;
		aSlots[i].m_profile.m_szHudTag = "TGT";
	}

	// Slot 0: Permanent ambient two-island patrol MI_SKIMMER
	aSlots[0].m_bConfigured = true;
	aSlots[0].m_profile.m_eRole = AIRUNIT_ROLE_AMBIENT_PATROL;
	aSlots[0].m_profile.m_nVehModelId = MI_SKIMMER;
	aSlots[0].m_profile.m_nPilotModelId = MI_MALE01;
	aSlots[0].m_profile.m_nPilotPedType = PEDTYPE_CIVMALE;
	aSlots[0].m_profile.m_fMaxHealth = AIR_UNIT_SKIMMER_HEALTH;
	aSlots[0].m_profile.m_fExplosionDamageScale = AIR_UNIT_SKIMMER_EXP_SCALE;
	aSlots[0].m_profile.m_fCruiseSpeedKmh = AIR_UNIT_SKIMMER_SPEED_KMH;
	aSlots[0].m_profile.m_fAltOffset = AIR_UNIT_SKIMMER_ALT_OFFSET;
	aSlots[0].m_profile.m_nRespawnMs = AIR_UNIT_SKIMMER_RESPAWN_MS;
	aSlots[0].m_profile.m_szHudTag = "SKM";
}

template<typename T>
static inline void
SetAirUnitEntityRef(T *&slotPtr, T *newPtr)
{
	if(slotPtr == newPtr)
		return;
	if(slotPtr)
		slotPtr->CleanUpOldReference((CEntity**)&slotPtr);
	slotPtr = newPtr;
	if(slotPtr)
		slotPtr->RegisterReference((CEntity**)&slotPtr);
}

void
CAirUnitMgr::ResetSlotRuntime(CAirUnitSlot &slot)
{
	slot.m_eState = slot.m_bConfigured ? AIRSLOT_REQUESTING : AIRSLOT_EMPTY;
	SetAirUnitEntityRef(slot.m_pVehicle, (CVehicle*)nil);
	SetAirUnitEntityRef(slot.m_pPilot, (CPed*)nil);
	slot.m_fPathDist = 0.0f;
	slot.m_nCurPathNode = 0;
	slot.m_fCurrentBank = 0.0f;
	slot.m_fBurnPitchOffset = 0.0f;
	slot.m_nWreckTimeMs = 0;
	slot.m_nRespawnReadyMs = 0;
	slot.m_bPilotLost = false;
}

void
CAirUnitMgr::CleanupSlotEntities(CAirUnitSlot &slot)
{
	CVehicle *pVeh = slot.m_pVehicle;
	CPed *pPilot = slot.m_pPilot;
	bool bVehValid = (pVeh != nil && IsVehiclePointerValid(pVeh));
	bool bPilotValid = (pPilot != nil && pPilot->IsPointerValid());
	SetAirUnitEntityRef(slot.m_pVehicle, (CVehicle*)nil);
	SetAirUnitEntityRef(slot.m_pPilot, (CPed*)nil);

	if(bPilotValid){
		if(bVehValid && pVeh->pDriver == pPilot)
			pVeh->RemoveDriver();
		if(pPilot->m_pMyVehicle && IsVehiclePointerValid(pPilot->m_pMyVehicle))
			pPilot->m_pMyVehicle->CleanUpOldReference((CEntity**)&pPilot->m_pMyVehicle);
		pPilot->bInVehicle = false;
		pPilot->m_pMyVehicle = nil;
		CPopulation::RemovePed(pPilot);
	}

	if(bVehValid){
		// If player somehow hijacked the unit, do not delete player's vehicle
		if(pVeh != FindPlayerVehicle()){
			CWorld::Remove(pVeh);
			delete pVeh;
		}
	}
}

void
CAirUnitMgr::EnsurePatrolPathLoaded(void)
{
	if(s_pLoopPathNodes == nil){
		s_pLoopPathNodes = CPlane::LoadPath("data\\paths\\flight2.dat", s_nLoopPathNodes, s_fLoopPathTotalLen, true);
	}
}

void
CAirUnitMgr::FreePatrolPath(void)
{
	if(s_pLoopPathNodes){
		delete[] s_pLoopPathNodes;
		s_pLoopPathNodes = nil;
	}
	s_nLoopPathNodes = 0;
	s_fLoopPathTotalLen = 0.0f;
}

CVector
CAirUnitMgr::SamplePatrolPoint(float pathDist, float altOffset, int32 &inOutNodeHint)
{
	if(!s_pLoopPathNodes || s_nLoopPathNodes < 2 || s_fLoopPathTotalLen <= 1.0f)
		return CVector(0.0f, 0.0f, 120.0f);

	while(pathDist < 0.0f)
		pathDist += s_fLoopPathTotalLen;
	while(pathDist >= s_fLoopPathTotalLen)
		pathDist -= s_fLoopPathTotalLen;

	int32 cur = inOutNodeHint;
	if(cur < 0 || cur >= s_nLoopPathNodes)
		cur = 0;

	int32 guard = 0;
	while(guard < s_nLoopPathNodes){
		int32 next = (cur + 1) % s_nLoopPathNodes;
		float t0 = s_pLoopPathNodes[cur].t;
		float t1 = (next > 0) ? s_pLoopPathNodes[next].t : s_fLoopPathTotalLen;
		if(pathDist >= t0 && pathDist <= t1){
			inOutNodeHint = cur;
			float segLen = t1 - t0;
			float f = (segLen > 0.001f) ? Clamp((pathDist - t0) / segLen, 0.0f, 1.0f) : 0.0f;
			CVector p = (1.0f - f) * s_pLoopPathNodes[cur].p + f * s_pLoopPathNodes[next].p;
			p.z += altOffset;
			return p;
		}
		cur = next;
		guard++;
	}

	CVector fallback = s_pLoopPathNodes[0].p;
	fallback.z += altOffset;
	return fallback;
}

float
CAirUnitMgr::PickSafeRespawnPathDist(float altOffset)
{
	if(!s_pLoopPathNodes || s_nLoopPathNodes < 2 || s_fLoopPathTotalLen <= 1.0f)
		return 0.0f;

	CVector camPos = TheCamera.GetPosition();
	int32 startIdx = CGeneral::GetRandomNumber() % s_nLoopPathNodes;
	float bestDistSq = -1.0f;
	float bestPathT = s_pLoopPathNodes[startIdx].t;

	for(int32 k = 0; k < s_nLoopPathNodes; k++){
		int32 idx = (startIdx + k * 7) % s_nLoopPathNodes;
		CVector pt = s_pLoopPathNodes[idx].p;
		pt.z += altOffset;
		float dSq = (pt - camPos).MagnitudeSqr2D();
		if(dSq > SQR(AIR_UNIT_RESPAWN_SAFE_DIST))
			return s_pLoopPathNodes[idx].t;
		if(dSq > bestDistSq){
			bestDistSq = dSq;
			bestPathT = s_pLoopPathNodes[idx].t;
		}
	}
	return bestPathT;
}

bool
CAirUnitMgr::SpawnSlotUnit(CAirUnitSlot &slot)
{
	EnsurePatrolPathLoaded();
	if(!s_pLoopPathNodes || s_nLoopPathNodes < 2)
		return false;

	int32 vehModel = slot.m_profile.m_nVehModelId;
	int32 pilotModel = slot.m_profile.m_nPilotModelId;
	if(vehModel < 0 || pilotModel < 0)
		return false;

	bool bVehLoaded = CStreaming::HasModelLoaded(vehModel);
	bool bPilotLoaded = CStreaming::HasModelLoaded(pilotModel);
	if(!bVehLoaded)
		CStreaming::RequestModel(vehModel, 0);
	if(!bPilotLoaded)
		CStreaming::RequestModel(pilotModel, 0);
	if(!bVehLoaded || !bPilotLoaded)
		return false;

	float startPathDist = PickSafeRespawnPathDist(slot.m_profile.m_fAltOffset);
	int32 nodeHint = 0;
	CVector spawnPos = SamplePatrolPoint(startPathDist, slot.m_profile.m_fAltOffset, nodeHint);
	int32 frontHint = nodeHint;
	CVector aheadPos = SamplePatrolPoint(startPathDist + 30.0f, slot.m_profile.m_fAltOffset, frontHint);
	CVector fwd = aheadPos - spawnPos;
	if(fwd.MagnitudeSqr() > 0.001f)
		fwd.Normalise();
	else
		fwd = CVector(0.0f, 1.0f, 0.0f);

	CVector right = CrossProduct(fwd, CVector(0.0f, 0.0f, 1.0f));
	if(right.MagnitudeSqr() > 0.001f)
		right.Normalise();
	else
		right = CVector(1.0f, 0.0f, 0.0f);
	CVector up = CrossProduct(right, fwd);
	up.Normalise();

	CVehicle *pVeh = nil;
	if(vehModel == MI_SKIMMER){
		CBoat *pBoat = new CBoat(vehModel, MISSION_VEHICLE);
		if(!pBoat)
			return false;
		pBoat->m_fMovingSpeed = 0.25f;
		pBoat->bBoatInWater = false;
		pBoat->bPropellerInWater = false;
		pBoat->bTouchingWater = false;
		pBoat->m_bIsAnchored = false;
		pVeh = pBoat;
	}else{
		return false;
	}

	pVeh->GetMatrix().GetRight() = right;
	pVeh->GetMatrix().GetForward() = fwd;
	pVeh->GetMatrix().GetUp() = up;
	pVeh->GetMatrix().GetPosition() = spawnPos;
	pVeh->SetStatus(STATUS_PHYSICS);
	pVeh->bIsLocked = true;
	pVeh->bEngineOn = true;
	pVeh->bUsesCollision = true;
	pVeh->bCanBeDamaged = true;
	pVeh->bIsInSafePosition = true;
	pVeh->m_fHealth = slot.m_profile.m_fMaxHealth;
	float speedUnits = slot.m_profile.m_fCruiseSpeedKmh / 180.0f;
	pVeh->m_vecMoveSpeed = fwd * speedUnits;
	pVeh->m_vecTurnSpeed = CVector(0.0f, 0.0f, 0.0f);
	pVeh->SetIsStatic(false);
	pVeh->GetMatrix().UpdateRW();
	pVeh->UpdateRwFrame();
	CWorld::Add(pVeh);
	// Register with CCarCtrl vehicle accounting: ~CVehicle calls
	// UpdateCarCount(this, true) and would decrement NumMissionCars on every
	// cleanup/hijack, so we must increment once here to keep the ledger balanced.
	CCarCtrl::UpdateCarCount(pVeh, false);

	CPed *pPilot = CPopulation::AddPed((ePedType)slot.m_profile.m_nPilotPedType, pilotModel, spawnPos, 0);
	if(!pPilot){
		CWorld::Remove(pVeh);
		delete pVeh;
		return false;
	}
	{
		pPilot->CharCreatedBy = MISSION_CHAR;
		pPilot->bUsesCollision = false;
		if(pPilot->GetWeapon()->m_eWeaponType != WEAPONTYPE_UNARMED){
			pPilot->RemoveWeaponModel(CWeaponInfo::GetWeaponInfo(pPilot->GetWeapon()->m_eWeaponType)->m_nModelId);
		}
		pPilot->AddInCarAnims(pVeh, true);
		pVeh->SetDriver(pPilot);
		pPilot->m_pMyVehicle = pVeh;
		pPilot->m_pMyVehicle->RegisterReference((CEntity**)&pPilot->m_pMyVehicle);
		pPilot->bInVehicle = true;
		pPilot->SetPedState(PED_DRIVING);
		pPilot->SetPedPositionInCar();
		pPilot->GetMatrix().UpdateRW();
		pPilot->UpdateRwFrame();
		pPilot->RemoveAndAdd();
		pPilot->bIsInSafePosition = true;
	}

	SetAirUnitEntityRef(slot.m_pVehicle, pVeh);
	SetAirUnitEntityRef(slot.m_pPilot, pPilot);
	slot.m_fPathDist = startPathDist;
	slot.m_nCurPathNode = nodeHint;
	slot.m_fCurrentBank = 0.0f;
	slot.m_fBurnPitchOffset = 0.0f;
	slot.m_nWreckTimeMs = 0;
	slot.m_nRespawnReadyMs = 0;
	slot.m_bPilotLost = false;
	slot.m_eState = AIRSLOT_ACTIVE;
	return true;
}

CAirUnitSlot *
CAirUnitMgr::FindSlotByVehicle(const CVehicle *pVeh)
{
	if(!pVeh)
		return nil;
	for(int32 i = 0; i < MAX_AIR_UNITS; i++){
		if(s_aSlots[i].m_bConfigured && s_aSlots[i].m_pVehicle == pVeh)
			return &s_aSlots[i];
	}
	return nil;
}

void
CAirUnitMgr::Init(void)
{
	if(s_bInitialised)
		Shutdown();

	ConfigureDefaultSlots(s_aSlots);
	for(int32 i = 0; i < MAX_AIR_UNITS; i++)
		ResetSlotRuntime(s_aSlots[i]);
	EnsurePatrolPathLoaded();
	s_bInitialised = true;
}

void
CAirUnitMgr::Shutdown(void)
{
	for(int32 i = 0; i < MAX_AIR_UNITS; i++){
		CleanupSlotEntities(s_aSlots[i]);
		s_aSlots[i].m_bConfigured = false;
		s_aSlots[i].m_eState = AIRSLOT_EMPTY;
	}
	FreePatrolPath();
	s_bInitialised = false;
}

void
CAirUnitMgr::Update(void)
{
	if(!s_bInitialised || CReplay::IsPlayingBack())
		return;

	uint32 now = CTimer::GetTimeInMilliseconds();
	for(int32 i = 0; i < MAX_AIR_UNITS; i++){
		CAirUnitSlot &slot = s_aSlots[i];
		if(!slot.m_bConfigured)
			continue;

		switch(slot.m_eState){
		case AIRSLOT_REQUESTING:
			SpawnSlotUnit(slot);
			break;

		case AIRSLOT_ACTIVE: {
			if(!slot.m_pVehicle || !IsVehiclePointerValid(slot.m_pVehicle)){
				SetAirUnitEntityRef(slot.m_pVehicle, (CVehicle*)nil);
				CleanupSlotEntities(slot);
				slot.m_eState = AIRSLOT_COOLDOWN;
				slot.m_nRespawnReadyMs = now + slot.m_profile.m_nRespawnMs;
				break;
			}

			CVehicle *pVeh = slot.m_pVehicle;
			// If player hijacked this unit, detach from slot and schedule respawn
			if(pVeh->GetStatus() == STATUS_PLAYER || pVeh == FindPlayerVehicle()){
				if(pVeh->VehicleCreatedBy == MISSION_VEHICLE){
					// Move the vehicle between CCarCtrl buckets: it leaves the
					// mission count now, and its future destructor will decrement
					// the random count instead (spawn incremented the mission
					// count once, so the ledger stays balanced).
					CCarCtrl::UpdateCarCount(pVeh, true);
					pVeh->VehicleCreatedBy = RANDOM_VEHICLE;
					CCarCtrl::UpdateCarCount(pVeh, false);
					pVeh->bIsLocked = false;
				}
				if(slot.m_pPilot && slot.m_pPilot->IsPointerValid() && slot.m_pPilot->CharCreatedBy == MISSION_CHAR)
					slot.m_pPilot->CharCreatedBy = RANDOM_CHAR;
				SetAirUnitEntityRef(slot.m_pVehicle, (CVehicle*)nil);
				SetAirUnitEntityRef(slot.m_pPilot, (CPed*)nil);
				slot.m_eState = AIRSLOT_COOLDOWN;
				slot.m_nRespawnReadyMs = now + slot.m_profile.m_nRespawnMs;
				break;
			}

			// Keep unit in moving list so ProcessControl runs continuously even off-screen
			if(pVeh->GetIsStatic()){
				pVeh->SetIsStatic(false);
				pVeh->AddToMovingList();
			}

			// Detect pilot killed independently (e.g. sniper headshot)
			if(!slot.m_bPilotLost){
				if(!pVeh->pDriver || !pVeh->pDriver->IsPointerValid() || pVeh->pDriver->GetPedState() == PED_DEAD){
					slot.m_bPilotLost = true;
					pVeh->bEngineOn = false;
				}
			}

			// Detect vehicle blown up / wrecked, or pilot killed (unit ditched).
			// Both must leave ACTIVE: the unit is released to native falling/crashing
			// physics (ProcessManagedBoatFlight returns false on m_bPilotLost) and the
			// WRECKED flow below keeps it briefly, cleans it up and schedules a respawn.
			// Without this, a ditched unit stays ACTIVE forever and never respawns.
			if(pVeh->GetStatus() == STATUS_WRECKED || slot.m_bPilotLost){
				slot.m_eState = AIRSLOT_WRECKED;
				slot.m_nWreckTimeMs = now;
				slot.m_nRespawnReadyMs = now + slot.m_profile.m_nRespawnMs;
			}
			break;
		}

		case AIRSLOT_WRECKED: {
			bool bVehValid = (slot.m_pVehicle != nil && IsVehiclePointerValid(slot.m_pVehicle));
			if(!bVehValid){
				CleanupSlotEntities(slot);
				slot.m_eState = AIRSLOT_COOLDOWN;
				break;
			}
			uint32 wreckElapsed = (now >= slot.m_nWreckTimeMs) ? (now - slot.m_nWreckTimeMs) : AIR_UNIT_WRECK_KEEP_MS;
			if(wreckElapsed >= AIR_UNIT_WRECK_KEEP_MS){
				float dSq = (slot.m_pVehicle->GetPosition() - TheCamera.GetPosition()).MagnitudeSqr();
				if(dSq > SQR(90.0f) || wreckElapsed >= AIR_UNIT_WRECK_KEEP_MS + 15000){
					CleanupSlotEntities(slot);
					slot.m_eState = AIRSLOT_COOLDOWN;
				}
			}
			break;
		}

		case AIRSLOT_COOLDOWN:
			if(now >= slot.m_nRespawnReadyMs ||
			   (slot.m_nRespawnReadyMs > slot.m_profile.m_nRespawnMs &&
			    now < slot.m_nRespawnReadyMs - slot.m_profile.m_nRespawnMs)){
				slot.m_eState = AIRSLOT_REQUESTING;
			}
			break;

		default:
			break;
		}
	}
}

bool
CAirUnitMgr::ProcessManagedBoatFlight(CBoat *pBoat)
{
	if(!s_bInitialised || !pBoat)
		return false;

	CAirUnitSlot *pSlot = FindSlotByVehicle(pBoat);
	if(!pSlot || pSlot->m_eState != AIRSLOT_ACTIVE)
		return false;

	// If wrecked or pilot killed, release to native falling/crashing physics
	if(pBoat->GetStatus() == STATUS_WRECKED || pSlot->m_bPilotLost)
		return false;

	if(!s_pLoopPathNodes || s_nLoopPathNodes < 2 || s_fLoopPathTotalLen <= 1.0f)
		return false;

	float dtSec = CTimer::GetTimeStepInSeconds();
	if(dtSec <= 0.0f)
		return true;

	float cruiseMps = pSlot->m_profile.m_fCruiseSpeedKmh / 3.6f;
	bool bBurning = (pBoat->m_fHealth < 250.0f);
	if(bBurning){
		cruiseMps *= 0.85f;
		pSlot->m_fBurnPitchOffset = Min(pSlot->m_fBurnPitchOffset + dtSec * 14.0f, 35.0f);
	}else{
		pSlot->m_fBurnPitchOffset = 0.0f;
	}

	pSlot->m_fPathDist += cruiseMps * dtSec;
	while(pSlot->m_fPathDist >= s_fLoopPathTotalLen)
		pSlot->m_fPathDist -= s_fLoopPathTotalLen;

	float altOff = pSlot->m_profile.m_fAltOffset - pSlot->m_fBurnPitchOffset;
	CVector curPos = SamplePatrolPoint(pSlot->m_fPathDist, altOff, pSlot->m_nCurPathNode);
	int32 h1 = pSlot->m_nCurPathNode;
	CVector frontPos = SamplePatrolPoint(pSlot->m_fPathDist + 28.0f, altOff, h1);
	int32 h2 = h1;
	CVector aheadPos = SamplePatrolPoint(pSlot->m_fPathDist + 68.0f, altOff, h2);

	CVector fwd = frontPos - curPos;
	if(fwd.MagnitudeSqr() > 0.001f)
		fwd.Normalise();
	else
		fwd = pBoat->GetForward();

	if(bBurning){
		fwd.z -= 0.14f;
		fwd.Normalise();
	}

	CVector fwd2 = aheadPos - curPos;
	if(fwd2.MagnitudeSqr() > 0.001f)
		fwd2.Normalise();
	else
		fwd2 = fwd;

	CVector turnCross = CrossProduct(fwd, fwd2);
	float targetBank = Clamp(turnCross.z * 3.8f, -0.55f, 0.55f);
	if(bBurning){
		float wobble = Sin((float)(CTimer::GetTimeInMilliseconds() % 6283) * 0.005f) * 0.25f;
		targetBank += wobble;
	}
	float bankLerp = Min(1.0f, dtSec * 3.2f);
	pSlot->m_fCurrentBank += (targetBank - pSlot->m_fCurrentBank) * bankLerp;

	CVector baseRight = CrossProduct(fwd, CVector(0.0f, 0.0f, 1.0f));
	if(baseRight.MagnitudeSqr() > 0.001f)
		baseRight.Normalise();
	else
		baseRight = CVector(1.0f, 0.0f, 0.0f);
	CVector baseUp = CrossProduct(baseRight, fwd);
	baseUp.Normalise();
	float sinBank = Sin(pSlot->m_fCurrentBank);
	float cosBank = Cos(pSlot->m_fCurrentBank);
	CVector right = baseRight * cosBank + baseUp * sinBank;
	right.Normalise();
	CVector up = CrossProduct(right, fwd);
	up.Normalise();

	pBoat->GetMatrix().GetRight() = right;
	pBoat->GetMatrix().GetForward() = fwd;
	pBoat->GetMatrix().GetUp() = up;
	pBoat->GetMatrix().GetPosition() = curPos;

	float speedGameUnits = cruiseMps / 50.0f;
	pBoat->m_vecMoveSpeed = fwd * speedGameUnits;
	pBoat->m_vecTurnSpeed = CVector(0.0f, 0.0f, 0.0f);
	pBoat->m_fMovingSpeed = 0.25f;
	pBoat->m_fGasPedal = 1.0f;
	pBoat->m_fSteerAngle = Clamp(-pSlot->m_fCurrentBank * 0.7f, -0.5f, 0.5f);
	pBoat->bBoatInWater = false;
	pBoat->bPropellerInWater = false;
	pBoat->bIsInWater = false;
	pBoat->bEngineOn = true;

	// Update sector placement without mutating ms_listMovingEntityPtrs mid-traversal
	pBoat->bHasContacted = false;
	pBoat->bIsInSafePosition = true;
	pBoat->bWasPostponed = false;
	pBoat->bHasHitWall = false;
	pBoat->m_nCollisionRecords = 0;
	pBoat->bHasCollided = false;
	pBoat->m_nDamagePieceType = 0;
	pBoat->m_fDamageImpulse = 0.0f;
	pBoat->m_pDamageEntity = nil;

	pBoat->GetMatrix().UpdateRW();
	pBoat->UpdateRwFrame();
	pBoat->RemoveAndAdd();

	if(pBoat->pDriver && pBoat->pDriver->IsPointerValid()){
		pBoat->pDriver->SetPedPositionInCar();
		pBoat->pDriver->GetMatrix().UpdateRW();
		pBoat->pDriver->UpdateRwFrame();
		pBoat->pDriver->RemoveAndAdd();
		pBoat->pDriver->bIsInSafePosition = true;
	}

	return true;
}

CVehicle *
CAirUnitMgr::GetRenderableAirUnit(int32 slotIdx)
{
	if(!s_bInitialised || slotIdx < 0 || slotIdx >= MAX_AIR_UNITS)
		return nil;

	CAirUnitSlot &slot = s_aSlots[slotIdx];
	if(!slot.m_bConfigured || (slot.m_eState != AIRSLOT_ACTIVE && slot.m_eState != AIRSLOT_WRECKED))
		return nil;

	CVehicle *pVeh = slot.m_pVehicle;
	if(!pVeh || !IsVehiclePointerValid(pVeh) || !pVeh->bIsVisible || !pVeh->m_rwObject)
		return nil;

	return pVeh;
}

bool
CAirUnitMgr::IsManagedVehicle(const CVehicle *pVeh)
{
	return FindSlotByVehicle(pVeh) != nil;
}

bool
CAirUnitMgr::IsLongRangeAirClump(const RpClump *pClump)
{
	if(!s_bInitialised || !pClump)
		return false;
	for(int32 i = 0; i < MAX_AIR_UNITS; i++){
		CAirUnitSlot &slot = s_aSlots[i];
		if(slot.m_bConfigured &&
		   (slot.m_eState == AIRSLOT_ACTIVE || slot.m_eState == AIRSLOT_WRECKED) &&
		   slot.m_pVehicle && IsVehiclePointerValid(slot.m_pVehicle) &&
		   (RpClump*)slot.m_pVehicle->m_rwObject == pClump){
			return true;
		}
	}
	return false;
}

static bool
IsSlotTargetableDirect(const CAirUnitSlot &slot)
{
	if(!slot.m_bConfigured || slot.m_eState != AIRSLOT_ACTIVE)
		return false;
	CVehicle *pVeh = slot.m_pVehicle;
	if(!pVeh || !IsVehiclePointerValid(pVeh))
		return false;
	if(!pVeh->bIsVisible || pVeh->GetStatus() == STATUS_WRECKED)
		return false;
	if(pVeh->m_fHealth <= 0.0f || pVeh->m_nBombTimer != 0)
		return false;
	return true;
}

bool
CAirUnitMgr::IsTargetableVehicle(CVehicle *pVeh)
{
	CAirUnitSlot *pSlot = FindSlotByVehicle(pVeh);
	return pSlot && IsSlotTargetableDirect(*pSlot);
}

static CVehicle *
FindClosestAirUnitAlongSegment(const CVector &p0, const CVector &p1, float radius, const CEntity *pIgnore,
                               CAirUnitSlot *slots, CVector *pOutHit)
{
	CVector seg = p1 - p0;
	float segSqr = seg.MagnitudeSqr();
	float radiusSq = SQR(radius);
	CVehicle *bestVeh = nil;
	float bestProj = 2.0f;
	CVector bestHit = p1;

	for(int32 i = 0; i < MAX_AIR_UNITS; i++){
		CAirUnitSlot &slot = slots[i];
		if(!IsSlotTargetableDirect(slot))
			continue;
		CVehicle *pVeh = slot.m_pVehicle;
		if(pVeh == pIgnore || pVeh->IsPlane())
			continue;

		CVector tPos = pVeh->GetPosition();
		float proj = (segSqr > 0.0001f) ? Clamp(DotProduct(tPos - p0, seg) / segSqr, 0.0f, 1.0f) : 1.0f;
		CVector closest = p0 + seg * proj;
		if((tPos - closest).MagnitudeSqr() <= radiusSq && proj < bestProj){
			bestProj = proj;
			bestVeh = pVeh;
			bestHit = closest;
		}
	}
	if(bestVeh && pOutHit)
		*pOutHit = bestHit;
	return bestVeh;
}

bool
CAirUnitMgr::TestRocketSegmentCollision(const CVector &p0, const CVector &p1, float proxRadius, CVector *pOutHit)
{
	if(!s_bInitialised)
		return false;
	return FindClosestAirUnitAlongSegment(p0, p1, proxRadius, nil, s_aSlots, pOutHit) != nil;
}

CVehicle *
CAirUnitMgr::FindClosestGunSegmentHit(const CVector &p0, const CVector &p1, float grazeRadius, const CEntity *pShooter, CVector *pOutHit)
{
	if(!s_bInitialised)
		return nil;
	return FindClosestAirUnitAlongSegment(p0, p1, grazeRadius, pShooter, s_aSlots, pOutHit);
}

void
CAirUnitMgr::ApplyGunSegmentHit(CVehicle *pVeh, CEntity *pShooter, float damage, const CVector &hitPos)
{
	if(!pVeh)
		return;
	pVeh->InflictDamage(pShooter, WEAPONTYPE_HELICANNON, damage, hitPos);
	for(int32 sp = 0; sp < 8; sp++)
		CParticle::AddParticle(PARTICLE_SPARK, hitPos, CVector(0.0f, 0.0f, 0.05f));
	CParticle::AddParticle(PARTICLE_BULLETHIT_SMOKE, hitPos, CVector(0.0f, 0.0f, 0.0f));
}

bool
CAirUnitMgr::TestGunSegmentCollision(const CVector &p0, const CVector &p1, float grazeRadius, CEntity *pShooter, float damage, CVector *pOutHit)
{
	CVector hitPos;
	CVehicle *pVeh = FindClosestGunSegmentHit(p0, p1, grazeRadius, pShooter, &hitPos);
	if(!pVeh)
		return false;
	if(pOutHit)
		*pOutHit = hitPos;
	ApplyGunSegmentHit(pVeh, pShooter, damage, hitPos);
	return true;
}

const char *
CAirUnitMgr::GetHudTagForVehicle(const CVehicle *pVeh)
{
	CAirUnitSlot *pSlot = FindSlotByVehicle(pVeh);
	if(pSlot && pSlot->m_profile.m_szHudTag)
		return pSlot->m_profile.m_szHudTag;
	return "AIR";
}

float
CAirUnitMgr::AdjustIncomingDamage(CVehicle *pVeh, eWeaponType weaponType, float damage)
{
	CAirUnitSlot *pSlot = FindSlotByVehicle(pVeh);
	if(!pSlot)
		return damage;
	if(weaponType == WEAPONTYPE_EXPLOSION || weaponType == WEAPONTYPE_ROCKET)
		return damage * pSlot->m_profile.m_fExplosionDamageScale;
	return damage;
}

void
CAirUnitMgr::OnVehicleWrecked(CVehicle *pVeh)
{
	CAirUnitSlot *pSlot = FindSlotByVehicle(pVeh);
	if(!pSlot)
		return;
	if(pSlot->m_eState == AIRSLOT_ACTIVE){
		uint32 now = CTimer::GetTimeInMilliseconds();
		pSlot->m_eState = AIRSLOT_WRECKED;
		pSlot->m_nWreckTimeMs = now;
		pSlot->m_nRespawnReadyMs = now + pSlot->m_profile.m_nRespawnMs;
	}
}

#endif // AIR_UNIT_MANAGER

#include "common.h"

#include "CarAI.h"

#include "Accident.h"
#include "AutoPilot.h"
#include "CarCtrl.h"
#include "CopPed.h"
#include "General.h"
#include "HandlingMgr.h"
#include "ModelIndices.h"
#include "PlayerPed.h"
#include "Wanted.h"
#include "DMAudio.h"
#include "Fire.h"
#include "Pools.h"
#include "Population.h"
#include "Timer.h"
#include "TrafficLights.h"
#include "Vehicle.h"
#include "World.h"
#include "ZoneCull.h"
#ifdef EXTENDED_RENDER_DISTANCE
#include "ColStore.h"
#endif

#define DISTANCE_TO_SWITCH_DISTANCE_GOTO 20.0f

static bool IsGroundPursuit(uint8 mission)
{
	switch (mission) {
	case MISSION_RAMPLAYER_FARAWAY: case MISSION_BLOCKPLAYER_FARAWAY:
	case MISSION_RAMPLAYER_CLOSE: case MISSION_BLOCKPLAYER_CLOSE:
	case MISSION_BLOCKPLAYER_HANDBRAKESTOP: case MISSION_BLOCKPLAYER_FORWARDANDBACK:
		return true;
	default:
		return false;
	}
}

#ifdef TACTICAL_NPC_COMBAT
#include "CutsceneMgr.h"
#include "Replay.h"
#include "WaterLevel.h"

bool CCarAI::PatrolRoadSafe(CVehicle *v, CVector pos)
{
	CColPoint col;
	CEntity *ent = nil;
	const float topZ = v->GetPosition().z + 0.8f;
	if (!CWorld::ProcessVerticalLine(CVector(pos.x, pos.y, topZ), topZ - 5.0f,
	        col, ent, true, false, false, true, false, false, nil))
		return false;
	const float z = col.point.z;
	if (Abs(z - (v->GetPosition().z - v->GetHeightAboveRoad())) > 0.95f)
		return false;
	float water;
	return !CWaterLevel::GetWaterLevel(pos.x, pos.y, z + 0.5f, &water, false) || water < z;
}

bool CCarAI::PatrolDoorClear(CVehicle *v, uint32 door)
{
	return !((v->m_nGettingInFlags | v->m_nGettingOutFlags) & GetCarDoorFlag(door)) &&
		v->IsRoomForPedToLeaveCar(door, nil) && PatrolRoadSafe(v, CPed::GetPositionToOpenCarDoor(v, door));
}

namespace {
// Sidecar indexed by pool slot, validated by generation. Never part of vehicle saves.
struct PatrolApproach {
	int32 ref;
	uint32 lastUpdate, slowSince, stationarySince, nextProbe, retryAt, reverseUntil;
	uint32 blockedDeploySince, handBackUntil, pedWaitSince, exitWaitSince;
	bool slowing, stopped, deploying, bayClear, reversing, braking, waitingForPed, orderedExit;
};

PatrolApproach patrols[NUMVEHICLES];

bool IsTrafficPatrol(CVehicle *v)
{
	if (!v->bIsLawEnforcer || !v->bCreatedAsPoliceVehicle || v->VehicleCreatedBy != RANDOM_VEHICLE ||
	    v->GetStatus() != STATUS_PHYSICS || !v->IsCar() || v->GetModelIndex() == MI_RHINO ||
	    v->bExtendedRange || v->bCreateRoadBlockPeds || v->bIsBeingCarJacked || v->bIsInWater ||
	    v->m_pCarFire || !v->pDriver || v->pDriver->m_nPedType != PEDTYPE_COP ||
	    v->pDriver->CharCreatedBy != RANDOM_CHAR || v->pDriver->DyingOrDead())
		return false;
	for (CPed *passenger : v->pPassengers)
		if (passenger && (passenger->CharCreatedBy != RANDOM_CHAR || passenger->m_nPedType != PEDTYPE_COP))
			return false;
	return true;
}

bool HasExitSpace(CVehicle *v)
{
	if (v->GetUp().z < 0.75f || v->m_nGettingInFlags)
		return false;
	const uint32 doors[] = { CAR_DOOR_LF, CAR_DOOR_RF, CAR_DOOR_LR, CAR_DOOR_RR };
	for (int i = 0; i < 4; ++i) {
		if (i && !v->pPassengers[i-1])
			continue;
		if (!CCarAI::PatrolDoorClear(v, doors[i]))
			return false;
	}
	return true;
}

// Each occupied row needs at least one clear door; blocked seats wait and exit via the clear side.
bool AnyExitDoorClear(CVehicle *v)
{
	if (v->m_nGettingInFlags)
		return false;
	const bool frontOk = CCarAI::PatrolDoorClear(v, CAR_DOOR_LF) || CCarAI::PatrolDoorClear(v, CAR_DOOR_RF);
	if (!frontOk)
		return false;
	if (v->pPassengers[1] || v->pPassengers[2]) {
		const bool rearOk = CCarAI::PatrolDoorClear(v, CAR_DOOR_LR) || CCarAI::PatrolDoorClear(v, CAR_DOOR_RR);
		if (!rearOk)
			return false;
	}
	return true;
}

// Brake for dismounted police even if the ordinary traffic weaver wants to swerve.
bool PatrolPedAhead(CVehicle *v, float reach)
{
	CEntity *nearby[24];
	int16 count = 0;
	CWorld::FindObjectsInRange(v->GetPosition(), reach + 2.f, false, &count, ARRAY_SIZE(nearby),
		nearby, false, false, true, false, false);
	const float width = v->GetColModel()->boundingBox.max.x + 0.85f;
	for (int i = 0; i < count; ++i) {
		CPed *p = (CPed*)nearby[i];
		if (p->m_nPedType != PEDTYPE_COP || p->bInVehicle || p->DyingOrDead())
			continue;
		CVector delta = p->GetPosition() - v->GetPosition();
		const float along = DotProduct(delta, v->GetForward());
		if (along > 0.f && along < reach && Abs(delta.z) < 2.5f &&
		    Abs(DotProduct(delta, v->GetRight())) < width)
			return true;
	}
	return false;
}

bool PatrolCanBackUp(CVehicle *v)
{
	const CVector rear = v->GetPosition() + v->GetForward() * (v->GetColModel()->boundingBox.min.y - 1.6f);
	return CCarAI::PatrolRoadSafe(v, rear) &&
		!CWorld::TestSphereAgainstWorld(rear, 1.5f, v, false, true, true, true, false, false) &&
		CWorld::GetIsLineOfSightClear(v->GetPosition(), rear, true, false, false, true, true, false);
}

void ParkPatrol(CVehicle *v)
{
	v->m_fSteerAngle = v->m_fGasPedal = 0.f;
	v->m_fBrakePedal = 1.f;
	v->bIsHandbrakeOn = v->GetMoveSpeed().MagnitudeSqr2D() < sq(0.05f);
	v->AutoPilot.m_nTempAction = TEMPACT_NONE;
	v->AutoPilot.m_nAntiReverseTimer = CTimer::GetTimeInMilliseconds();
}
} // namespace

void CCarAI::ResetPatrols()
{
	CCopPed::ResetPatrolPlanning();
	for (PatrolApproach &s : patrols)
		s = PatrolApproach{};
}

bool CCarAI::ControlsPatrol(CVehicle *v)
{
	if (!IsTrafficPatrol(v) || v->GetUp().z < 0.75f || CReplay::IsPlayingBack() || CCutsceneMgr::IsRunning())
		return false;
	CWanted *wanted = FindPlayerPed()->m_pWanted;
	if (!wanted->CanDispatchPolice() || CCullZones::PoliceAbandonCars() || v->AutoPilot.m_bIgnorePathfinding ||
	    !IsGroundPursuit(v->AutoPilot.m_nCarMission))
		return false;
	CVehicle *target = FindPlayerVehicle();
	return !target || target->GetVehicleAppearance() == VEHICLE_APPEARANCE_CAR ||
		target->GetVehicleAppearance() == VEHICLE_APPEARANCE_BIKE;
}

bool CCarAI::ProcessPatrolApproach(CVehicle *v)
{
	if (!v->bIsLawEnforcer || CReplay::IsPlayingBack() || CCutsceneMgr::IsRunning())
		return false;
	const uint32 now = CTimer::GetTimeInMilliseconds();
	const int32 ref = CPools::GetVehicleRef(v);
	PatrolApproach &s = patrols[ref >> 8];

	// MISSION_NONE normally reissues a chase outside 10 m. Hold through the exit animation,
	// but release back to chase if the crew fails to start exiting for 3.5 s.
	if (v->AutoPilot.m_nCarMission == MISSION_NONE && IsTrafficPatrol(v) &&
	    (v->pDriver->m_objective == OBJECTIVE_LEAVE_CAR || v->m_nGettingOutFlags)) {
		if (s.ref != ref) {
			s = PatrolApproach{};
			s.ref = ref;
		}
		s.lastUpdate = now;
		if (v->m_nGettingOutFlags || !s.exitWaitSince)
			s.exitWaitSince = now;
		const bool pursue = FindPlayerPed()->m_pWanted->CanDispatchPolice();
		const bool cancelOrder = !pursue && s.orderedExit;
		if (!v->m_nGettingOutFlags && (cancelOrder || (pursue && now - s.exitWaitSince >= 3500))) {
			if (v->pDriver->m_objective == OBJECTIVE_LEAVE_CAR && v->pDriver->m_carInObjective == v)
				v->pDriver->RestorePreviousObjective();
			for (int i = 0; i < v->m_nNumMaxPassengers; ++i)
				if (v->pPassengers[i] && v->pPassengers[i]->m_objective == OBJECTIVE_LEAVE_CAR &&
				    v->pPassengers[i]->m_carInObjective == v)
					v->pPassengers[i]->RestorePreviousObjective();
			v->m_nTimeBlocked = 0;
			v->AutoPilot.m_nTempAction = TEMPACT_NONE;
			if (cancelOrder) {
				s = PatrolApproach{};
				v->AutoPilot.m_nCruiseSpeed = 17;
				BackToCruisingIfNoWantedLevel(v);
				return false;
			}
			v->AutoPilot.m_nCruiseSpeed = FindPoliceCarSpeedForWantedLevel(v);
			v->AutoPilot.m_nDrivingStyle = DRIVINGSTYLE_AVOID_CARS;
			s.exitWaitSince = 0;
			s.orderedExit = false;
			const float distToPlayer = (FindPlayerCoors() - v->GetPosition()).Magnitude2D();
			if (distToPlayer < 12.f && v->GetUp().z > 0.75f && PatrolCanBackUp(v)) {
				v->AutoPilot.m_nCarMission = MISSION_BLOCKPLAYER_FARAWAY;
				s.reversing = true;
				s.reverseUntil = now + 700;
				s.retryAt = now + 3500;
				v->m_fSteerAngle = 0.f;
				v->bIsHandbrakeOn = false;
				v->m_fGasPedal = -0.25f;
				v->m_fBrakePedal = 0.f;
				return true;
			}
			v->AutoPilot.m_nCarMission = CCarCtrl::JoinCarWithRoadSystemGotoCoors(v, FindPlayerCoors(), true) ?
				MISSION_BLOCKPLAYER_CLOSE : FindPoliceCarMissionForWantedLevel();
			s.handBackUntil = now + 4000;
			return false;
		}
		ParkPatrol(v);
		return true;
	}
	if (!ControlsPatrol(v)) {
		s = PatrolApproach{};
		return false;
	}

	if (s.ref != ref || now - s.lastUpdate > 500) {
		s = PatrolApproach{};
		s.ref = ref;
	}
	s.lastUpdate = now;
	s.exitWaitSince = 0;
	s.orderedExit = false;

	CVehicle *target = FindPlayerVehicle();
	const CVector playerPos = FindPlayerCoors();
	const float distance = (playerPos - v->GetPosition()).Magnitude2D();
	const float speed = v->GetMoveSpeed().Magnitude2D();
	const float targetSpeed = target ? target->GetMoveSpeed().Magnitude2D() : 0.f;
	if (!target || target->IsUpsideDown()) {
		s.deploying = true;
		s.slowing = false;
	} else if (targetSpeed > 0.08f) {
		// Target motion cancels deployment, not a continuous obstruction in front of this car.
		const bool waiting = s.waitingForPed;
		const uint32 waitingSince = s.pedWaitSince;
		s = PatrolApproach{};
		s.ref = ref;
		s.lastUpdate = now;
		s.waitingForPed = waiting;
		s.pedWaitSince = waitingSince;
	} else if (targetSpeed < 0.04f) {
		if (!s.slowing) {
			s.slowing = true;
			s.slowSince = now;
		}
		if (now - s.slowSince >= 1000)
			s.deploying = true;
	} else if (!s.deploying) {
		s.slowing = false;
	}

	const float reach = Clamp(3.5f + speed * 22.f, 4.f, 16.f);
	const bool pedestrian = distance < 75.f && PatrolPedAhead(v, reach);
	if (pedestrian) {
		if (!s.waitingForPed)
			s.pedWaitSince = now;
	} else {
		s.pedWaitSince = 0;
	}
	s.waitingForPed = pedestrian;
	const bool pedBlockedLong = pedestrian && now - s.pedWaitSince >= 1500;

	if (distance > 60.f || (!s.deploying && !s.slowing)) {
		s.stopped = s.reversing = s.braking = false;
		// Brake for dismounted cops only while moving or briefly paused; never park forever past 60 m.
		if (!pedestrian || (speed <= 0.02f && pedBlockedLong))
			return false;
		ParkPatrol(v);
		return true;
	}

	// Hand-back window: never let a standing pedestrian hijack a stopped car back onto the handbrake.
	if (now < s.handBackUntil) {
		if (pedestrian && speed > 0.03f) {
			ParkPatrol(v);
			return true;
		}
		return false;
	}

	CAutoPilot &ap = v->AutoPilot;
	v->m_nTimeBlocked = 0;
	ap.m_nTempAction = TEMPACT_NONE;
	ap.m_nAntiReverseTimer = now;
	if (speed > 0.018f) {
		ap.m_nTimeToStartMission = now;
		s.stopped = false;
	} else if (!s.stopped) {
		s.stopped = true;
		s.stationarySince = now;
	}
	const bool stuck = s.stopped && now - s.stationarySince >= 1400;
	const float stopDistance = 18.f + float(v->m_randomSeed & 7);
	// If queued behind dismounted officers at 40-52 m, dismount in depth instead of idling in traffic.
	const bool near = distance <= 40.f || (s.deploying && distance <= 52.f && pedBlockedLong);
	if (near && now >= s.nextProbe) {
		s.bayClear = HasExitSpace(v);
		s.nextProbe = now + 200;
	}
	// Commit to braking at the planned stop OR when the road passes abeam of the player within 38 m.
	// Once committed inside the deploy zone, keep braking even if a pole briefly flickers bayClear.
	const bool passing = DotProduct2D(v->GetForward(), playerPos - v->GetPosition()) <= 0.1f;
	if (!near || distance > 52.f)
		s.braking = false;
	else if ((s.bayClear && distance <= stopDistance + Min(9.f, speed * 20.f)) ||
	         (s.deploying && distance <= 38.f && passing) ||
	         (s.deploying && distance <= 52.f && pedBlockedLong))
		s.braking = true;

	const CVector front = v->GetPosition() + v->GetForward() *
		(v->GetColModel()->boundingBox.max.y + Clamp(1.f + speed * 16.f, 1.f, 8.f));
	const bool wall = near && !CWorld::GetIsLineOfSightClear(v->GetPosition(), front,
		true, false, false, true, true, false);
	const bool stop = pedestrian || wall || distance <= 18.f || (near && stuck) || s.braking;
	if (s.reversing && now < s.reverseUntil && PatrolCanBackUp(v)) {
		v->m_fSteerAngle = 0.f;
		v->bIsHandbrakeOn = false;
		v->m_fGasPedal = -0.25f;
		v->m_fBrakePedal = 0.f;
		return true;
	}
	s.reversing = false;
	const bool waitingForDepth = pedestrian && distance <= 52.f && s.deploying && !pedBlockedLong;
	if (!near && stuck && !waitingForDepth) {
		s.stopped = s.braking = false;
		if (!pedestrian && now >= s.retryAt && v->GetUp().z > 0.75f && PatrolCanBackUp(v)) {
			s.retryAt = now + 3500;
			s.reversing = true;
			s.reverseUntil = now + 550;
			return true;
		}
		s.stationarySince = 0;
		s.handBackUntil = now + 4000;
		return false;
	}
	if (stop) {
		ParkPatrol(v);
		const bool ready = s.deploying && near && speed < 0.025f && v->CanPedExitCar(false);
		bool deploy = false;
		if (ready && s.bayClear && HasExitSpace(v)) {
			deploy = true;
		} else if (ready) {
			if (!s.blockedDeploySince)
				s.blockedDeploySince = now;
			if (now - s.blockedDeploySince >= 800 && AnyExitDoorClear(v)) {
				deploy = true;
			} else if (now - s.blockedDeploySince >= 2200) {
				s.blockedDeploySince = 0;
				s.stopped = s.braking = false;
				s.stationarySince = 0;
				s.handBackUntil = now + 4000;
				return false;
			}
		} else {
			s.blockedDeploySince = 0;
		}
		if (deploy) {
			ap.m_nCruiseSpeed = 0;
			ap.m_nCarMission = MISSION_NONE;
			v->m_nTimeBlocked = 0;
			v->m_bSirenOrAlarm = false;
			TellOccupantsToLeaveCar(v);
			s = PatrolApproach{};
			s.ref = ref;
			s.lastUpdate = now;
			s.exitWaitSince = now;
			s.orderedExit = true;
		} else if (stuck && now - s.stationarySince >= 5000) {
			s.stopped = s.braking = false;
			s.stationarySince = 0;
			s.handBackUntil = now + 4000;
			return false;
		} else if (stuck && !pedestrian && now >= s.retryAt && v->GetUp().z > 0.75f && PatrolCanBackUp(v)) {
			s.retryAt = now + 3500;
			s.reversing = true;
			s.stopped = s.braking = false;
			s.nextProbe = 0;
			s.reverseUntil = now + 550;
		}
		return true;
	}
	s.blockedDeploySince = 0;

	// Stay on road nodes instead of switching to direct pursuit of a pedestrian.
	if (ap.m_nCarMission != MISSION_RAMPLAYER_FARAWAY && ap.m_nCarMission != MISSION_BLOCKPLAYER_FARAWAY) {
		if (CCarCtrl::JoinCarWithRoadSystemGotoCoors(v, FindPlayerCoors(), true)) {
			if (near && s.deploying) {
				s.braking = true;                // already in the deploy zone: stop here and dismount
				ParkPatrol(v);
				return true;
			}
			s.stopped = s.braking = false;
			s.stationarySince = 0;
			s.handBackUntil = now + 1500;        // no road route to the player: vanilla drives, retry later
			return false;
		}
		ap.m_nCarMission = MISSION_BLOCKPLAYER_FARAWAY;
	}
	const uint8 savedSpeed = ap.m_nCruiseSpeed;
	const int limit = near ? int(6.f + (distance - 18.f) * 0.48f) : int(17.f + (distance - 40.f) * 0.7f);
	ap.m_nCruiseSpeed = Min((int)savedSpeed, limit);
	CCarCtrl::SteerAICarWithPhysics(v);
	ap.m_nCruiseSpeed = savedSpeed;
	if (speed * GAME_SPEED_TO_CARAI_SPEED > limit + 2.f) {
		v->m_fGasPedal = 0.f;
		v->m_fBrakePedal = Max(v->m_fBrakePedal, 0.65f);
	}
	return true;
}
#endif

float CCarAI::FindSwitchDistanceClose(CVehicle* pVehicle)
{
	return pVehicle->AutoPilot.m_nSwitchDistance;
}

float CCarAI::FindSwitchDistanceFarNormalVehicle(CVehicle* pVehicle)
{
	return FindSwitchDistanceClose(pVehicle) + 5.0f;
}

float CCarAI::FindSwitchDistanceFar(CVehicle* pVehicle)
{
	if (pVehicle->bIsLawEnforcer)
		return 50.0f;
	return FindSwitchDistanceFarNormalVehicle(pVehicle);
}

void CCarAI::BackToCruisingIfNoWantedLevel(CVehicle* pVehicle)
{
	CWanted *wanted = FindPlayerPed()->m_pWanted;
	if (wanted->m_bIgnoredByEveryone || (pVehicle->bIsLawEnforcer && !wanted->CanDispatchPolice())) {
		CCarCtrl::JoinCarWithRoadSystem(pVehicle);
		pVehicle->AutoPilot.m_nCarMission = MISSION_CRUISE;
		pVehicle->AutoPilot.m_nDrivingStyle = DRIVINGSTYLE_STOP_FOR_CARS;
		pVehicle->m_bSirenOrAlarm = false;
		if (CCullZones::NoPolice())
			pVehicle->AutoPilot.m_nCarMission = MISSION_NONE;
	}
}

void CCarAI::UpdateCarAI(CVehicle* pVehicle)
{
	const bool pursue = pVehicle->bIsLawEnforcer && FindPlayerPed()->m_pWanted->CanDispatchPolice();
	if (pursue) {
		if (pVehicle->AutoPilot.m_nCarMission == MISSION_BLOCKCAR_FARAWAY ||
			pVehicle->AutoPilot.m_nCarMission == MISSION_RAMPLAYER_FARAWAY ||
			pVehicle->AutoPilot.m_nCarMission == MISSION_BLOCKPLAYER_CLOSE ||
			pVehicle->AutoPilot.m_nCarMission == MISSION_RAMPLAYER_CLOSE)
			pVehicle->AutoPilot.m_nCruiseSpeed = FindPoliceCarSpeedForWantedLevel(pVehicle);
	}
	switch (pVehicle->GetStatus()){
	case STATUS_PLAYER:
	case STATUS_PLAYER_PLAYBACKFROMBUFFER:
	case STATUS_TRAIN_MOVING:
	case STATUS_TRAIN_NOT_MOVING:
	case STATUS_HELI:
	case STATUS_PLANE:
	case STATUS_PLAYER_REMOTE:
	case STATUS_PLAYER_DISABLED:
		break;
	case STATUS_SIMPLE:
	case STATUS_PHYSICS:
		// Withdraw before close-range tasks can order a dismount or another ram.
		if (pVehicle->bIsLawEnforcer && !pursue) {
			const uint8 mission = pVehicle->AutoPilot.m_nCarMission;
			if (IsGroundPursuit(mission) || mission == MISSION_ATTACKPLAYER ||
			    mission == MISSION_SLOWLY_DRIVE_TOWARDS_PLAYER_1 || mission == MISSION_SLOWLY_DRIVE_TOWARDS_PLAYER_2) {
				pVehicle->m_nTimeBlocked = 0;
				pVehicle->AutoPilot.m_nTempAction = TEMPACT_NONE;
				pVehicle->AutoPilot.m_nCruiseSpeed = 17;
				BackToCruisingIfNoWantedLevel(pVehicle);
			}
		}
#ifdef EXTENDED_RENDER_DISTANCE
		if (pVehicle->GetStatus() == STATUS_SIMPLE && pVehicle->bIsLawEnforcer &&
		    (pVehicle->AutoPilot.m_nCarMission == MISSION_RAMPLAYER_FARAWAY ||
		     pVehicle->AutoPilot.m_nCarMission == MISSION_RAMPLAYER_CLOSE ||
		     pVehicle->AutoPilot.m_nCarMission == MISSION_BLOCKPLAYER_FARAWAY ||
		     pVehicle->AutoPilot.m_nCarMission == MISSION_BLOCKPLAYER_CLOSE) &&
		    (FindPlayerCoors() - pVehicle->GetPosition()).MagnitudeSqr2D() < SQR(115.0f) &&
		    CColStore::HasCollisionLoaded(CVector2D(pVehicle->GetPosition()))) {
			pVehicle->SetStatus(STATUS_PHYSICS);
			pVehicle->AutoPilot.m_nTempAction = TEMPACT_NONE;
			pVehicle->AutoPilot.m_nAntiReverseTimer = CTimer::GetTimeInMilliseconds();
			pVehicle->AutoPilot.m_nTimeTempAction = CTimer::GetTimeInMilliseconds();
		}
#endif
		switch (pVehicle->AutoPilot.m_nCarMission) {
		case MISSION_RAMPLAYER_FARAWAY:
			if (FindSwitchDistanceClose(pVehicle) > (FindPlayerCoors() - pVehicle->GetPosition()).Magnitude2D() ||
				pVehicle->AutoPilot.m_bIgnorePathfinding) {
				pVehicle->AutoPilot.m_nCarMission = MISSION_RAMPLAYER_CLOSE;
				if (pVehicle->UsesSiren())
					pVehicle->m_bSirenOrAlarm = true;
			}
			BackToCruisingIfNoWantedLevel(pVehicle);
			break;
		case MISSION_RAMPLAYER_CLOSE:
			if (FindSwitchDistanceFar(pVehicle) >= (FindPlayerCoors() - pVehicle->GetPosition()).Magnitude2D() ||
				pVehicle->AutoPilot.m_bIgnorePathfinding) {
				if (FindPlayerVehicle()) {
					if (pVehicle->GetHasCollidedWith(FindPlayerVehicle())) {
						if (pVehicle->AutoPilot.m_nTempAction != TEMPACT_TURNLEFT && pVehicle->AutoPilot.m_nTempAction != TEMPACT_TURNRIGHT) {
							if (FindPlayerVehicle()->GetMoveSpeed().Magnitude() < 0.05f) {
								pVehicle->AutoPilot.m_nTempAction = TEMPACT_REVERSE;
								pVehicle->AutoPilot.m_nTimeTempAction = CTimer::GetTimeInMilliseconds() + 800;
							}
							else {
								pVehicle->AutoPilot.m_nTempAction = TEMPACT_REVERSE;
								pVehicle->AutoPilot.m_nTimeTempAction = CTimer::GetTimeInMilliseconds() + 50;
							}
						}
					}
				}
				if (FindPlayerVehicle() && FindPlayerVehicle()->GetMoveSpeed().Magnitude() < 0.05f)
#ifdef FIX_BUGS
					pVehicle->m_nTimeBlocked += CTimer::GetTimeStepInMilliseconds();
#else
					pVehicle->m_nTimeBlocked += 1000.0f / 60.0f * CTimer::GetTimeStep();
#endif
				else
					pVehicle->m_nTimeBlocked = 0;
				if (!FindPlayerVehicle() || FindPlayerVehicle()->IsUpsideDown() ||
					FindPlayerVehicle()->GetMoveSpeed().Magnitude() < 0.05f && pVehicle->m_nTimeBlocked > TIME_COPS_WAIT_TO_EXIT_AFTER_STOPPING) {
					if (pVehicle->bIsLawEnforcer &&
						(pVehicle->GetModelIndex() != MI_RHINO || pVehicle->m_randomSeed > 10000) &&
						(FindPlayerCoors() - pVehicle->GetPosition()).Magnitude2D() < 10.0f) {
						TellOccupantsToLeaveCar(pVehicle);
						pVehicle->AutoPilot.m_nCruiseSpeed = 0;
						pVehicle->AutoPilot.m_nCarMission = MISSION_NONE;
						if (FindPlayerPed()->m_pWanted->GetWantedLevel() <= 1)
							pVehicle->m_bSirenOrAlarm = false;
					}
				}
			}
			else if (!CCarCtrl::JoinCarWithRoadSystemGotoCoors(pVehicle, FindPlayerCoors(), true)){
				pVehicle->AutoPilot.m_nCarMission = MISSION_RAMPLAYER_FARAWAY;
				pVehicle->m_bSirenOrAlarm = false;
				pVehicle->m_nCarHornTimer = 0;
			}
			if (pVehicle->bIsLawEnforcer)
				MellowOutChaseSpeed(pVehicle);
			BackToCruisingIfNoWantedLevel(pVehicle);
			break;
		case MISSION_BLOCKPLAYER_FARAWAY:
			if (FindSwitchDistanceClose(pVehicle) > (FindPlayerCoors() - pVehicle->GetPosition()).Magnitude2D() ||
				pVehicle->AutoPilot.m_bIgnorePathfinding) {
				pVehicle->AutoPilot.m_nCarMission = MISSION_BLOCKPLAYER_CLOSE;
				if (pVehicle->UsesSiren())
					pVehicle->m_bSirenOrAlarm = true;
			}
			BackToCruisingIfNoWantedLevel(pVehicle);
			break;
		case MISSION_BLOCKPLAYER_CLOSE:
			if (FindSwitchDistanceFar(pVehicle) >= (FindPlayerCoors() - pVehicle->GetPosition()).Magnitude2D() ||
				pVehicle->AutoPilot.m_bIgnorePathfinding) {
				if (FindPlayerVehicle() && FindPlayerVehicle()->GetMoveSpeed().Magnitude() < 0.04f)
#ifdef FIX_BUGS
					pVehicle->m_nTimeBlocked += CTimer::GetTimeStepInMilliseconds();
#else
					pVehicle->m_nTimeBlocked += 1000.0f / 60.0f * CTimer::GetTimeStep();
#endif
				else
					pVehicle->m_nTimeBlocked = 0;
				if (!FindPlayerVehicle() || FindPlayerVehicle()->IsUpsideDown() ||
					FindPlayerVehicle()->GetMoveSpeed().Magnitude() < 0.04f && pVehicle->m_nTimeBlocked > TIME_COPS_WAIT_TO_EXIT_AFTER_STOPPING) {
					if (pVehicle->bIsLawEnforcer &&
						(pVehicle->GetModelIndex() != MI_RHINO || pVehicle->m_randomSeed > 10000) &&
						(FindPlayerCoors() - pVehicle->GetPosition()).Magnitude2D() < 10.0f) {
						TellOccupantsToLeaveCar(pVehicle);
						pVehicle->AutoPilot.m_nCruiseSpeed = 0;
						pVehicle->AutoPilot.m_nCarMission = MISSION_NONE;
						if (FindPlayerPed()->m_pWanted->GetWantedLevel() <= 1)
							pVehicle->m_bSirenOrAlarm = false;
					}
				}
			}else if (!CCarCtrl::JoinCarWithRoadSystemGotoCoors(pVehicle, FindPlayerCoors(), true)) {
				pVehicle->AutoPilot.m_nCarMission = MISSION_BLOCKPLAYER_FARAWAY;
				pVehicle->m_bSirenOrAlarm = false;
				pVehicle->m_nCarHornTimer = 0;
			}
			if (pVehicle->bIsLawEnforcer)
				MellowOutChaseSpeed(pVehicle);
			BackToCruisingIfNoWantedLevel(pVehicle);
			break;
		case MISSION_GOTOCOORDS:
			if ((pVehicle->AutoPilot.m_vecDestinationCoors - pVehicle->GetPosition()).Magnitude2D() < FindSwitchDistanceClose(pVehicle) ||
			  pVehicle->AutoPilot.m_bIgnorePathfinding)
				pVehicle->AutoPilot.m_nCarMission = MISSION_GOTOCOORDS_STRAIGHT;
			break;
		case MISSION_GOTOCOORDS_STRAIGHT:
		{
			float distance = (pVehicle->AutoPilot.m_vecDestinationCoors - pVehicle->GetPosition()).Magnitude2D();
			if ((pVehicle->bIsAmbulanceOnDuty || pVehicle->bIsFireTruckOnDuty) && distance < 20.0f)
				pVehicle->AutoPilot.m_nCarMission = MISSION_EMERGENCYVEHICLE_STOP;
			if (distance < 3.0f){
				pVehicle->AutoPilot.m_nCarMission = MISSION_NONE;
				pVehicle->AutoPilot.m_nTempAction = TEMPACT_NONE;
				if (pVehicle->bParking) {
					TellOccupantsToLeaveCar(pVehicle);
					pVehicle->bParking = false;
				}
			}
			else if (distance > FindSwitchDistanceFarNormalVehicle(pVehicle) && !pVehicle->AutoPilot.m_bIgnorePathfinding && (CTimer::GetFrameCounter() & 7) == 0){
				pVehicle->AutoPilot.m_nTempAction = TEMPACT_NONE;
				pVehicle->AutoPilot.m_nCarMission = (CCarCtrl::JoinCarWithRoadSystemGotoCoors(pVehicle, pVehicle->AutoPilot.m_vecDestinationCoors, true)) ?
					MISSION_GOTOCOORDS_STRAIGHT : MISSION_GOTOCOORDS;
			}
			break;
		}
		case MISSION_EMERGENCYVEHICLE_STOP:
			if (pVehicle->GetMoveSpeed().Magnitude2D() < 0.01f){
				if (pVehicle->bIsAmbulanceOnDuty){
					float distance = 30.0f;
					if (gAccidentManager.FindNearestAccident(pVehicle->AutoPilot.m_vecDestinationCoors, &distance)){
						TellOccupantsToLeaveCar(pVehicle);
						pVehicle->AutoPilot.m_nCarMission = MISSION_STOP_FOREVER;
					}else{
						CCarCtrl::JoinCarWithRoadSystem(pVehicle);
						pVehicle->AutoPilot.m_nCarMission = MISSION_CRUISE;
						pVehicle->m_bSirenOrAlarm = false;
						pVehicle->AutoPilot.m_nCruiseSpeed = 17;
						if (pVehicle->bIsAmbulanceOnDuty){
							pVehicle->bIsAmbulanceOnDuty = false;
							--CCarCtrl::NumAmbulancesOnDuty;
						}
					}
				}
				if (pVehicle->bIsFireTruckOnDuty) {
					float distance = 30.0f;
					if (gFireManager.FindNearestFire(pVehicle->AutoPilot.m_vecDestinationCoors, &distance)) {
						TellOccupantsToLeaveCar(pVehicle);
						pVehicle->AutoPilot.m_nCarMission = MISSION_STOP_FOREVER;
					}
					else {
						CCarCtrl::JoinCarWithRoadSystem(pVehicle);
						pVehicle->AutoPilot.m_nCarMission = MISSION_CRUISE;
						pVehicle->m_bSirenOrAlarm = false;
						pVehicle->AutoPilot.m_nCruiseSpeed = 17;
						if (pVehicle->bIsFireTruckOnDuty) {
							pVehicle->bIsFireTruckOnDuty = false;
							--CCarCtrl::NumFiretrucksOnDuty;
						}
					}
				}
			}
			break;
		case MISSION_GOTOCOORDS_ACCURATE:
			if ((pVehicle->AutoPilot.m_vecDestinationCoors - pVehicle->GetPosition()).Magnitude2D() < FindSwitchDistanceClose(pVehicle) ||
				pVehicle->AutoPilot.m_bIgnorePathfinding)
				pVehicle->AutoPilot.m_nCarMission = MISSION_GOTO_COORDS_STRAIGHT_ACCURATE;
			break;
		case MISSION_GOTO_COORDS_STRAIGHT_ACCURATE:
		{
			float distance = (pVehicle->AutoPilot.m_vecDestinationCoors - pVehicle->GetPosition()).Magnitude2D();
			if (distance < 1.0f) {
				pVehicle->AutoPilot.m_nCarMission = MISSION_NONE;
				pVehicle->AutoPilot.m_nTempAction = TEMPACT_NONE;
				if (pVehicle->bParking) {
					TellOccupantsToLeaveCar(pVehicle);
					pVehicle->bParking = false;
				}
			}
			else if (distance > FindSwitchDistanceFarNormalVehicle(pVehicle) && !pVehicle->AutoPilot.m_bIgnorePathfinding && (CTimer::GetFrameCounter() & 7) == 0) {
				pVehicle->AutoPilot.m_nTempAction = TEMPACT_NONE;
				pVehicle->AutoPilot.m_nCarMission = (CCarCtrl::JoinCarWithRoadSystemGotoCoors(pVehicle, pVehicle->AutoPilot.m_vecDestinationCoors, true)) ?
					MISSION_GOTO_COORDS_STRAIGHT_ACCURATE : MISSION_GOTOCOORDS_ACCURATE;
			}
			break;
		}
		case MISSION_RAMCAR_FARAWAY:
			if (pVehicle->AutoPilot.m_pTargetCar){
				if ((pVehicle->GetPosition() - pVehicle->AutoPilot.m_pTargetCar->GetPosition()).Magnitude2D() < FindSwitchDistanceClose(pVehicle) ||
				  pVehicle->AutoPilot.m_bIgnorePathfinding)
					pVehicle->AutoPilot.m_nCarMission = MISSION_RAMCAR_CLOSE;
			}else{
				pVehicle->AutoPilot.m_nCarMission = MISSION_NONE;
			}
			break;
		case MISSION_RAMCAR_CLOSE:
			if (pVehicle->AutoPilot.m_pTargetCar){
#ifdef FIX_BUGS // btw fixed in SA
				if (FindPlayerVehicle() == pVehicle->AutoPilot.m_pTargetCar)
#endif
					BackToCruisingIfNoWantedLevel(pVehicle);
				if ((pVehicle->AutoPilot.m_pTargetCar->GetPosition() - pVehicle->GetPosition()).Magnitude2D() <= FindSwitchDistanceFar(pVehicle) ||
				  pVehicle->AutoPilot.m_bIgnorePathfinding){
					if (pVehicle->GetHasCollidedWith(pVehicle->AutoPilot.m_pTargetCar)){
						if (pVehicle->GetMoveSpeed().Magnitude() < 0.04f){
							pVehicle->AutoPilot.m_nTempAction = TEMPACT_REVERSE;
							pVehicle->AutoPilot.m_nTimeTempAction = CTimer::GetTimeInMilliseconds() + 800;
						}
					}
				}else{
					pVehicle->AutoPilot.m_nCarMission = MISSION_RAMCAR_FARAWAY;
					CCarCtrl::JoinCarWithRoadSystem(pVehicle);
				}
			}else{
				pVehicle->AutoPilot.m_nCarMission = MISSION_NONE;
			}
			break;
		case MISSION_BLOCKCAR_FARAWAY:
			if (pVehicle->AutoPilot.m_pTargetCar){
				if ((pVehicle->AutoPilot.m_pTargetCar->GetPosition() - pVehicle->GetPosition()).Magnitude2D() < FindSwitchDistanceClose(pVehicle) ||
				  pVehicle->AutoPilot.m_bIgnorePathfinding){
					pVehicle->AutoPilot.m_nCarMission = MISSION_BLOCKCAR_CLOSE;
					if (pVehicle->UsesSiren())
						pVehicle->m_bSirenOrAlarm = true;
				}
			}else{
				pVehicle->AutoPilot.m_nCarMission = MISSION_NONE;
			}
			break;
		case MISSION_BLOCKCAR_CLOSE:
			if (pVehicle->AutoPilot.m_pTargetCar){
				if ((pVehicle->AutoPilot.m_pTargetCar->GetPosition() - pVehicle->GetPosition()).Magnitude2D() > FindSwitchDistanceFar(pVehicle) &&
				  !pVehicle->AutoPilot.m_bIgnorePathfinding){
					pVehicle->AutoPilot.m_nCarMission = MISSION_BLOCKCAR_FARAWAY;
					pVehicle->m_bSirenOrAlarm = false;
					pVehicle->m_nCarHornTimer = 0;
					CCarCtrl::JoinCarWithRoadSystem(pVehicle);
				}
			}else{
				pVehicle->AutoPilot.m_nCarMission = MISSION_NONE;
			}
			break;
		case MISSION_ATTACKPLAYER:
			if (pVehicle->bIsLawEnforcer)
				MellowOutChaseSpeedBoat(pVehicle);
			BackToCruisingIfNoWantedLevel(pVehicle);
			break;
		case MISSION_SLOWLY_DRIVE_TOWARDS_PLAYER_1:
			if (((CVector2D)(pVehicle->AutoPilot.m_vecDestinationCoors) - pVehicle->GetPosition()).Magnitude() < 1.5f)
				pVehicle->AutoPilot.m_nCarMission = MISSION_SLOWLY_DRIVE_TOWARDS_PLAYER_2;
			BackToCruisingIfNoWantedLevel(pVehicle);
			break;
		case MISSION_SLOWLY_DRIVE_TOWARDS_PLAYER_2:
		{
			float distance = ((CVector2D)FindPlayerCoors() - pVehicle->GetPosition()).Magnitude();
			if (distance < 13.0f) {
				TellOccupantsToLeaveCar(pVehicle);
				pVehicle->AutoPilot.m_nCruiseSpeed = 0;
				pVehicle->AutoPilot.m_nCarMission = MISSION_STOP_FOREVER;
			}
			if (distance > 70.0f || FindPlayerPed()->m_pWanted->m_bIgnoredByEveryone ||
				(FindPlayerPed()->m_pWanted->GetWantedLevel() == 0 || FindPlayerPed()->m_pWanted->m_bIgnoredByCops || CCullZones::NoPolice())) {
				TellOccupantsToLeaveCar(pVehicle);
				pVehicle->AutoPilot.m_nCruiseSpeed = 0;
				pVehicle->AutoPilot.m_nCarMission = MISSION_STOP_FOREVER;
			}
			break;
		}
		case MISSION_BLOCKPLAYER_FORWARDANDBACK:
		{
			CVector2D diff = (CVector2D)FindPlayerCoors() - pVehicle->GetPosition();
			float distance = Max(0.001f, diff.Magnitude());
			if (!FindPlayerVehicle() || DotProduct2D(CVector2D(diff.x / distance, diff.y / distance), FindPlayerSpeed()) > 0.05f)
				pVehicle->AutoPilot.m_nCarMission = MISSION_BLOCKPLAYER_CLOSE;
			BackToCruisingIfNoWantedLevel(pVehicle);
			break;
		}
		default:
			if (pursue) {
				if (ABS(FindPlayerCoors().x - pVehicle->GetPosition().x) > 10.0f ||
				  ABS(FindPlayerCoors().y - pVehicle->GetPosition().y) > 10.0f){
					pVehicle->AutoPilot.m_nCruiseSpeed = FindPoliceCarSpeedForWantedLevel(pVehicle);
					pVehicle->SetStatus(STATUS_PHYSICS);
					pVehicle->AutoPilot.m_nCarMission = 
						pVehicle->GetVehicleAppearance() == VEHICLE_APPEARANCE_BOAT ? FindPoliceBoatMissionForWantedLevel() : FindPoliceCarMissionForWantedLevel();
					pVehicle->AutoPilot.m_nTempAction = TEMPACT_NONE;
					pVehicle->AutoPilot.m_nDrivingStyle = DRIVINGSTYLE_AVOID_CARS;
				}else if (pVehicle->AutoPilot.m_nCarMission == MISSION_CRUISE){
					pVehicle->SetStatus(STATUS_PHYSICS);
					TellOccupantsToLeaveCar(pVehicle);
					pVehicle->AutoPilot.m_nCruiseSpeed = 0;
					pVehicle->AutoPilot.m_nCarMission = MISSION_NONE;
					if (FindPlayerPed()->m_pWanted->GetWantedLevel() <= 1)
						pVehicle->m_bSirenOrAlarm = false;
				}
			}
			break;
		}
		break;
	case STATUS_ABANDONED:
	case STATUS_WRECKED:
		pVehicle->AutoPilot.m_nCarMission = MISSION_NONE;
		pVehicle->AutoPilot.m_nCruiseSpeed = 0;
		break;
	}
	if (pursue && CCullZones::PoliceAbandonCars()) {
		TellOccupantsToLeaveCar(pVehicle);
		pVehicle->AutoPilot.m_nCruiseSpeed = 0;
		pVehicle->AutoPilot.m_nCarMission = MISSION_NONE;
	}
	float flatSpeed = pVehicle->GetMoveSpeed().MagnitudeSqr2D();
	if (flatSpeed > SQR(0.018f)){
		pVehicle->AutoPilot.m_nTimeToStartMission = CTimer::GetTimeInMilliseconds();
		pVehicle->AutoPilot.m_nAntiReverseTimer = CTimer::GetTimeInMilliseconds();
	}
	if (pVehicle->GetStatus() == STATUS_PHYSICS && pVehicle->AutoPilot.m_nTempAction == TEMPACT_NONE){
		if (pVehicle->AutoPilot.m_nCarMission != MISSION_NONE){
			if (pVehicle->AutoPilot.m_nCarMission != MISSION_STOP_FOREVER &&
				pVehicle->AutoPilot.m_nCarMission != MISSION_BLOCKPLAYER_HANDBRAKESTOP &&
			  pVehicle->AutoPilot.m_nCruiseSpeed != 0 &&
			  (pVehicle->VehicleCreatedBy != RANDOM_VEHICLE || pVehicle->AutoPilot.m_nCarMission != MISSION_CRUISE)){
				if (pVehicle->AutoPilot.m_nDrivingStyle != DRIVINGSTYLE_STOP_FOR_CARS
					&& pVehicle->AutoPilot.m_nDrivingStyle != DRIVINGSTYLE_STOP_FOR_CARS_IGNORE_LIGHTS ||
					pVehicle->VehicleCreatedBy == MISSION_VEHICLE
					) {
					if (CTimer::GetTimeInMilliseconds() - pVehicle->m_nLastTimeCollided > 500)
						pVehicle->AutoPilot.m_nAntiReverseTimer = CTimer::GetTimeInMilliseconds();
					if (flatSpeed < SQR(0.018f) && CTimer::GetTimeInMilliseconds() - pVehicle->AutoPilot.m_nAntiReverseTimer > 2000){
						pVehicle->AutoPilot.m_nTempAction = TEMPACT_REVERSE;
						if (pVehicle->AutoPilot.m_nCarMission != MISSION_NONE &&
						  pVehicle->AutoPilot.m_nCarMission != MISSION_CRUISE || pVehicle->VehicleCreatedBy == MISSION_VEHICLE)
							pVehicle->AutoPilot.m_nTimeTempAction = CTimer::GetTimeInMilliseconds() + 1500;
						else
							pVehicle->AutoPilot.m_nTimeTempAction = CTimer::GetTimeInMilliseconds() + 750;
						pVehicle->AutoPilot.m_nAntiReverseTimer = CTimer::GetTimeInMilliseconds();
						if (pVehicle->VehicleCreatedBy == RANDOM_VEHICLE)
							pVehicle->AutoPilot.m_nDrivingStyle = Max(DRIVINGSTYLE_AVOID_CARS, pVehicle->AutoPilot.m_nDrivingStyle);
						pVehicle->PlayCarHorn();
					}
				}
			}
		}
	}
	if ((pVehicle->m_randomSeed & 7) == 0){
		if (CTimer::GetTimeInMilliseconds() - pVehicle->AutoPilot.m_nTimeToStartMission > 30000 &&
		  CTimer::GetPreviousTimeInMilliseconds() - pVehicle->AutoPilot.m_nTimeToStartMission <= 30000 &&
		  pVehicle->AutoPilot.m_nCarMission == MISSION_CRUISE &&
		  !CTrafficLights::ShouldCarStopForBridge(pVehicle)){
			pVehicle->SetStatus(STATUS_PHYSICS);
			CCarCtrl::SwitchVehicleToRealPhysics(pVehicle);
			pVehicle->AutoPilot.m_nDrivingStyle = DRIVINGSTYLE_AVOID_CARS;
			pVehicle->AutoPilot.m_nTempAction = TEMPACT_REVERSE;
			pVehicle->AutoPilot.m_nTimeTempAction = CTimer::GetTimeInMilliseconds() + 400;
		}
	}
	if (pVehicle->bIsLawEnforcer) {
		if (pVehicle->AutoPilot.m_nCarMission == MISSION_RAMPLAYER_FARAWAY ||
			pVehicle->AutoPilot.m_nCarMission == MISSION_RAMPLAYER_CLOSE) {
			if (FindPlayerVehicle() && FindPlayerVehicle()->GetVehicleAppearance() == VEHICLE_APPEARANCE_BIKE)
				pVehicle->AutoPilot.m_nCarMission = MISSION_BLOCKPLAYER_FARAWAY;
		}
	}
	if (pVehicle->GetUp().z < -0.7f){
		pVehicle->AutoPilot.m_nTempAction = TEMPACT_WAIT;
		pVehicle->AutoPilot.m_nTimeTempAction = CTimer::GetTimeInMilliseconds() + 1000;
	}
	if (pVehicle->AutoPilot.m_nTempAction == TEMPACT_NONE){
		switch (pVehicle->AutoPilot.m_nCarMission){
		case MISSION_RAMPLAYER_FARAWAY:
		case MISSION_RAMPLAYER_CLOSE:
		case MISSION_BLOCKPLAYER_FARAWAY:
		case MISSION_BLOCKPLAYER_CLOSE:
			if (FindPlayerVehicle() && FindPlayerSpeed().Magnitude() > pVehicle->GetMoveSpeed().Magnitude()){
				if (FindPlayerSpeed().Magnitude() > 0.1f){
					if (DotProduct2D(FindPlayerVehicle()->GetForward(), pVehicle->GetForward()) > 0.0f){
						CVector2D dist = pVehicle->GetPosition() - FindPlayerCoors();
						CVector2D speed = FindPlayerSpeed();
						if (0.5f * dist.Magnitude() * speed.Magnitude() < DotProduct2D(dist, speed)){
							if ((FindPlayerCoors() - pVehicle->GetPosition()).Magnitude() > 12.0f){
								pVehicle->AutoPilot.m_nTempAction = TEMPACT_WAIT;
								pVehicle->AutoPilot.m_nTimeTempAction = CTimer::GetTimeInMilliseconds() + 500;
							}
						}
					}
				}
			}
			break;
		default: break;
		}
	}
	if (pVehicle->pDriver && pVehicle->pDriver->m_objective == OBJECTIVE_KILL_CHAR_ANY_MEANS){
		if ((pVehicle->GetPosition() - FindPlayerCoors()).Magnitude() < 15.0f){
			if (!FindPlayerVehicle() || pVehicle->GetHasCollidedWith(FindPlayerVehicle())){
				pVehicle->AutoPilot.m_nTempAction = TEMPACT_WAIT;
				pVehicle->AutoPilot.m_nTimeTempAction = CTimer::GetTimeInMilliseconds() + 3000;
			}
		}
	}
	if (pVehicle->m_bSirenOrAlarm){
		if ((uint8)(pVehicle->m_randomSeed ^ CGeneral::GetRandomNumber()) == 0xAD)
			pVehicle->m_nCarHornTimer = 45;
	}
	float target = 1.0f;
	if (pVehicle->AutoPilot.m_nCarMission == MISSION_CRUISE)
		target = CCarCtrl::FindSpeedMultiplierWithSpeedFromNodes(pVehicle->AutoPilot.m_nCruiseSpeedMultiplierType);
	float change = CTimer::GetTimeStep() * 0.01f;
	if (Abs(pVehicle->AutoPilot.m_fCruiseSpeedMultiplier - target) < change)
		pVehicle->AutoPilot.m_fCruiseSpeedMultiplier = target;
	else if (pVehicle->AutoPilot.m_fCruiseSpeedMultiplier > target)
		pVehicle->AutoPilot.m_fCruiseSpeedMultiplier -= change;
	else
		pVehicle->AutoPilot.m_fCruiseSpeedMultiplier += change;

	if (pursue) {
		if (!FindPlayerVehicle() ||
			FindPlayerVehicle()->GetVehicleAppearance() == VEHICLE_APPEARANCE_CAR ||
			FindPlayerVehicle()->GetVehicleAppearance() == VEHICLE_APPEARANCE_BIKE) {
			if (pVehicle->GetVehicleAppearance() == VEHICLE_APPEARANCE_BOAT) {
				pVehicle->AutoPilot.m_nTempAction = TEMPACT_WAIT;
				pVehicle->AutoPilot.m_nTimeTempAction = CTimer::GetTimeInMilliseconds() + 1000;
			}
		}
		else if (FindPlayerVehicle()->GetVehicleAppearance() == VEHICLE_APPEARANCE_BOAT) {
			if (pVehicle->GetVehicleAppearance() == VEHICLE_APPEARANCE_CAR ||
				pVehicle->GetVehicleAppearance() == VEHICLE_APPEARANCE_BIKE) {
				pVehicle->AutoPilot.m_nTempAction = TEMPACT_WAIT;
				pVehicle->AutoPilot.m_nTimeTempAction = CTimer::GetTimeInMilliseconds() + 1000;
			}
		}
	}
}

void CCarAI::CarHasReasonToStop(CVehicle* pVehicle)
{
	pVehicle->AutoPilot.m_nAntiReverseTimer = CTimer::GetTimeInMilliseconds();
}

float CCarAI::GetCarToGoToCoors(CVehicle* pVehicle, CVector* pTarget)
{
	if (pVehicle->AutoPilot.m_nCarMission != MISSION_GOTOCOORDS && pVehicle->AutoPilot.m_nCarMission != MISSION_GOTOCOORDS_STRAIGHT){
		pVehicle->AutoPilot.m_nDrivingStyle = DRIVINGSTYLE_AVOID_CARS;
		pVehicle->AutoPilot.m_nTempAction = TEMPACT_NONE;
		pVehicle->AutoPilot.m_nCruiseSpeed = 20;
		pVehicle->AutoPilot.m_nAntiReverseTimer = CTimer::GetTimeInMilliseconds();
		pVehicle->SetStatus(STATUS_PHYSICS);
		pVehicle->AutoPilot.m_nCarMission = (CCarCtrl::JoinCarWithRoadSystemGotoCoors(pVehicle, *pTarget, false)) ?
			MISSION_GOTOCOORDS_STRAIGHT : MISSION_GOTOCOORDS;
	}else if (Abs(pTarget->x - pVehicle->AutoPilot.m_vecDestinationCoors.x) > 2.0f ||
	  Abs(pTarget->y - pVehicle->AutoPilot.m_vecDestinationCoors.y) > 2.0f){
		pVehicle->AutoPilot.m_vecDestinationCoors = *pTarget;
	}
	return (pVehicle->GetPosition() - *pTarget).Magnitude2D();
}

float CCarAI::GetCarToParkAtCoors(CVehicle* pVehicle, CVector* pTarget)
{
	GetCarToGoToCoors(pVehicle, pTarget);
	pVehicle->bParking = true;
	pVehicle->AutoPilot.m_nCruiseSpeed = 10;
	return (pVehicle->GetPosition() - *pTarget).Magnitude2D();
}

// seats limits only the multi-seat SWAT/FBI vans. Police, Barracks and Patriot carry
// driver + optional passenger; GenerateOneRandomCar only dispatches when seats >= 2.
void CCarAI::AddPoliceCarOccupants(CVehicle* pVehicle, int seats)
{
	if (pVehicle->bOccupantsHaveBeenGenerated)
		return;
	pVehicle->bOccupantsHaveBeenGenerated = true;
	switch (pVehicle->GetModelIndex()){
	case MI_FBIRANCH:
	case MI_ENFORCER:
		pVehicle->SetUpDriver();
		for (int i = 0; i < 3 && i + 1 < seats; i++)
			pVehicle->SetupPassenger(i);
		return;
	case MI_PATRIOT:
		if (!pVehicle->bIsLawEnforcer || !pVehicle->IsLawEnforcementVehicle())
			return;
		// fall through
	case MI_POLICE:
	case MI_RHINO:
	case MI_BARRACKS:
	{
		CWanted *wanted = FindPlayerPed()->m_pWanted;
		CPed *driver = pVehicle->SetUpDriver();
		CPed *passenger = wanted->GetWantedLevel() > 1 ? pVehicle->SetupPassenger(0) : nil;
		// Set pieces use this routine too, but only traffic pursuits carry both flags.
		if (!pVehicle->bCreatedAsPoliceVehicle || !pVehicle->bIsLawEnforcer || pVehicle->VehicleCreatedBy != RANDOM_VEHICLE)
			return;
		if (pVehicle->GetModelIndex() == MI_POLICE) {
			if (passenger && passenger->m_nPedType == PEDTYPE_COP && wanted->GetWantedLevel() >= 3 &&
			    CGeneral::GetRandomNumberInRange(0, 100) < 35)
				((CCopPed*)passenger)->EquipPatrolWeapon();
		} else if (wanted->UseSixStarPatrols() && pVehicle->GetModelIndex() != MI_RHINO) {
			if (driver && driver->m_nPedType == PEDTYPE_COP)
				((CCopPed*)driver)->EquipPatrolWeapon();
			if (passenger && passenger->m_nPedType == PEDTYPE_COP)
				((CCopPed*)passenger)->EquipPatrolWeapon();
		}
		return;
	}
	case MI_PREDATOR:
		pVehicle->SetUpDriver();
		return;
	case MI_VICECHEE:
	{
		if (CPed *pDriver = pVehicle->SetUpDriver()) {
			pDriver->bMiamiViceCop = true;
			CPopulation::NumMiamiViceCops++;
		}
		if (CPed *pPassenger = pVehicle->SetupPassenger(0)) {
			pPassenger->bMiamiViceCop = true;
			CPopulation::NumMiamiViceCops++;
		}
		CCarCtrl::MiamiViceCycle = (CCarCtrl::MiamiViceCycle + 1) % 4;
		CCarCtrl::LastTimeMiamiViceGenerated = CTimer::GetTimeInMilliseconds();
		return;
	}
	default:
		return;
	}
}

void CCarAI::AddAmbulanceOccupants(CVehicle* pVehicle)
{
	pVehicle->SetUpDriver();
	pVehicle->SetupPassenger(1);
}

void CCarAI::AddFiretruckOccupants(CVehicle* pVehicle)
{
	pVehicle->SetUpDriver();
	pVehicle->SetupPassenger(0);
}

void CCarAI::TellOccupantsToLeaveCar(CVehicle* pVehicle)
{
	const uint32 now = CTimer::GetTimeInMilliseconds();
#ifdef TACTICAL_NPC_COMBAT
	const bool trafficPatrol = IsTrafficPatrol(pVehicle);
#else
	const bool trafficPatrol = false;
#endif
	const bool randomPolice = pVehicle->IsLawEnforcementVehicle() && pVehicle->VehicleCreatedBy == RANDOM_VEHICLE;
	const uint32 immediateStamp = now > 1 ? now - 1 : 1;
	if (pVehicle->pDriver){
		const bool driverLeaving = pVehicle->pDriver->m_objective == OBJECTIVE_LEAVE_CAR &&
			pVehicle->pDriver->m_carInObjective == pVehicle;
		if (!driverLeaving) {
			if (trafficPatrol || randomPolice)
				pVehicle->pDriver->m_leaveCarTimer = immediateStamp;
			pVehicle->pDriver->SetObjective(OBJECTIVE_LEAVE_CAR, pVehicle);
		}
		switch (pVehicle->GetModelIndex()) {
		case MI_FIRETRUCK:
		case MI_FBICAR:
		case MI_ENFORCER:
		case MI_BARRACKS:
		case MI_RHINO:
		case MI_POLICE:
			break;
		case MI_AMBULAN:
			pVehicle->pDriver->Say(SOUND_PED_LEAVE_VEHICLE);
			break;
		}
	}
	uint32 timer = 100;
	if (trafficPatrol)
		timer = now + 50;
	for (int i = 0; i < pVehicle->m_nNumMaxPassengers; i++){
		if (pVehicle->pPassengers[i]) {
			const bool passengerLeaving = pVehicle->pPassengers[i]->m_objective == OBJECTIVE_LEAVE_CAR &&
				pVehicle->pPassengers[i]->m_carInObjective == pVehicle;
			if (!passengerLeaving) {
				pVehicle->pPassengers[i]->m_leaveCarTimer = (!trafficPatrol && randomPolice) ? immediateStamp : timer;
				pVehicle->pPassengers[i]->SetObjective(OBJECTIVE_LEAVE_CAR, pVehicle);
			}
			timer += trafficPatrol ? CGeneral::GetRandomNumberInRange(120, 220) : CGeneral::GetRandomNumberInRange(200, 400);
		}
	}
}

void CCarAI::TellOccupantsToFleeCar(CVehicle* pVehicle)
{
	if (pVehicle->pDriver && !pVehicle->pDriver->IsPlayer()) {
		pVehicle->pDriver->SetObjective(OBJECTIVE_FLEE_ON_FOOT_TILL_SAFE);
		switch (pVehicle->GetModelIndex()) {
		case MI_FIRETRUCK:
		case MI_FBIRANCH:
		case MI_ENFORCER:
		case MI_BARRACKS:
		case MI_RHINO:
		case MI_POLICE:
			break;
		case MI_AMBULAN:
			pVehicle->pDriver->Say(SOUND_PED_LEAVE_VEHICLE);
			break;
		}
	}
	int timer = 100;
	for (int i = 0; i < pVehicle->m_nNumMaxPassengers; i++) {
		if (pVehicle->pPassengers[i]) {
			pVehicle->pPassengers[i]->m_leaveCarTimer = timer;
			pVehicle->pPassengers[i]->SetObjective(OBJECTIVE_FLEE_ON_FOOT_TILL_SAFE);
			timer += CGeneral::GetRandomNumberInRange(200, 400);
		}
	}
}

void CCarAI::TellCarToRamOtherCar(CVehicle* pVehicle, CVehicle* pTarget)
{
	pVehicle->AutoPilot.m_pTargetCar = pTarget;
	pTarget->RegisterReference((CEntity**)&pVehicle->AutoPilot.m_pTargetCar);
	pVehicle->AutoPilot.m_nCarMission = MISSION_RAMCAR_FARAWAY;
	pVehicle->bEngineOn = true;
	pVehicle->AutoPilot.m_nCruiseSpeed = Max(6, pVehicle->AutoPilot.m_nCruiseSpeed);
}

void CCarAI::TellCarToBlockOtherCar(CVehicle* pVehicle, CVehicle* pTarget)
{
	pVehicle->AutoPilot.m_pTargetCar = pTarget;
	pTarget->RegisterReference((CEntity**)&pVehicle->AutoPilot.m_pTargetCar);
	pVehicle->AutoPilot.m_nCarMission = MISSION_BLOCKCAR_FARAWAY;
	pVehicle->bEngineOn = true;
	pVehicle->AutoPilot.m_nCruiseSpeed = Max(6, pVehicle->AutoPilot.m_nCruiseSpeed);
}

uint8 CCarAI::FindPoliceCarMissionForWantedLevel()
{
	switch (CWorld::Players[CWorld::PlayerInFocus].m_pPed->m_pWanted->GetWantedLevel()){
	case 0:
	case 1: return MISSION_BLOCKPLAYER_FARAWAY;
	case 2: return (CGeneral::GetRandomNumber() & 3) >= 3 ? MISSION_RAMPLAYER_FARAWAY : MISSION_BLOCKPLAYER_FARAWAY;
	case 3: return (CGeneral::GetRandomNumber() & 3) >= 2 ? MISSION_RAMPLAYER_FARAWAY : MISSION_BLOCKPLAYER_FARAWAY;
	case 4: 
	case 5:
	case 6: return (CGeneral::GetRandomNumber() & 3) >= 1 ? MISSION_RAMPLAYER_FARAWAY : MISSION_BLOCKPLAYER_FARAWAY;
	default: return MISSION_BLOCKPLAYER_FARAWAY;
	}
}

uint8 CCarAI::FindPoliceBoatMissionForWantedLevel()
{
	switch (CWorld::Players[CWorld::PlayerInFocus].m_pPed->m_pWanted->GetWantedLevel()) {
	case 0:
	case 1: return MISSION_BLOCKPLAYER_FARAWAY;
	case 2:
	case 3:
	case 4:
	case 5:
	case 6: return MISSION_ATTACKPLAYER;
	default: return MISSION_BLOCKPLAYER_FARAWAY;
	}
}

int32 CCarAI::FindPoliceCarSpeedForWantedLevel(CVehicle* pVehicle)
{
	switch (CWorld::Players[CWorld::PlayerInFocus].m_pPed->m_pWanted->GetWantedLevel()) {
	case 0: return CGeneral::GetRandomNumberInRange(12, 16);
	case 1: return 25;
	case 2: return 34;
	case 3: return GAME_SPEED_TO_CARAI_SPEED * pVehicle->pHandling->Transmission.fMaxVelocity * 0.9f;
	case 4: return GAME_SPEED_TO_CARAI_SPEED * pVehicle->pHandling->Transmission.fMaxVelocity * 1.2f;
	case 5: return GAME_SPEED_TO_CARAI_SPEED * pVehicle->pHandling->Transmission.fMaxVelocity * 1.25f;
	case 6: return GAME_SPEED_TO_CARAI_SPEED * pVehicle->pHandling->Transmission.fMaxVelocity * 1.3f;
	default: return 0;
	}
}

void CCarAI::MellowOutChaseSpeed(CVehicle* pVehicle)
{
	if (CWorld::Players[CWorld::PlayerInFocus].m_pPed->m_pWanted->GetWantedLevel() == 1){
		float distanceToPlayer = (pVehicle->GetPosition() - FindPlayerCoors()).Magnitude();
		if (FindPlayerVehicle()){
			if (distanceToPlayer < 10.0f)
				pVehicle->AutoPilot.m_nCruiseSpeed = 15;
			else if (distanceToPlayer < 20.0f)
				pVehicle->AutoPilot.m_nCruiseSpeed = 22;
			else
				pVehicle->AutoPilot.m_nCruiseSpeed = 25;
		}else{
			if (distanceToPlayer < 20.0f)
				pVehicle->AutoPilot.m_nCruiseSpeed = 5;
			else if (distanceToPlayer < 40.0f)
				pVehicle->AutoPilot.m_nCruiseSpeed = 13;
			else
				pVehicle->AutoPilot.m_nCruiseSpeed = 25;
		}
	}else if (CWorld::Players[CWorld::PlayerInFocus].m_pPed->m_pWanted->GetWantedLevel() == 2){
		float distanceToPlayer = (pVehicle->GetPosition() - FindPlayerCoors()).Magnitude();
		if (FindPlayerVehicle()) {
			if (distanceToPlayer < 10.0f)
				pVehicle->AutoPilot.m_nCruiseSpeed = 27;
			else if (distanceToPlayer < 20.0f)
				pVehicle->AutoPilot.m_nCruiseSpeed = 30;
			else
				pVehicle->AutoPilot.m_nCruiseSpeed = 34;
		}
		else {
			if (distanceToPlayer < 20.0f)
				pVehicle->AutoPilot.m_nCruiseSpeed = 5;
			else if (distanceToPlayer < 40.0f)
				pVehicle->AutoPilot.m_nCruiseSpeed = 18;
			else
				pVehicle->AutoPilot.m_nCruiseSpeed = 34;
		}
	}
	if (!FindPlayerVehicle() && FindPlayerPed()->GetMoveSpeed().Magnitude() < 0.07f) {
		if ((FindPlayerCoors() - pVehicle->GetPosition()).Magnitude() < 30.0f)
			pVehicle->AutoPilot.m_nCruiseSpeed = Min(10, pVehicle->AutoPilot.m_nCruiseSpeed);
	}
}

void CCarAI::MellowOutChaseSpeedBoat(CVehicle* pVehicle)
{
	switch (CWorld::Players[CWorld::PlayerInFocus].m_pPed->m_pWanted->GetWantedLevel()) {
	case 0: pVehicle->AutoPilot.m_nCruiseSpeed = 8; break;
	case 1: pVehicle->AutoPilot.m_nCruiseSpeed = 10; break;
	case 2: pVehicle->AutoPilot.m_nCruiseSpeed = 15; break;
	case 3: pVehicle->AutoPilot.m_nCruiseSpeed = 20; break;
	case 4: pVehicle->AutoPilot.m_nCruiseSpeed = 25; break;
	case 5: pVehicle->AutoPilot.m_nCruiseSpeed = 30; break;
	case 6: pVehicle->AutoPilot.m_nCruiseSpeed = 40; break;
	}
}

void CCarAI::MakeWayForCarWithSiren(CVehicle *pVehicle)
{
	float flatSpeed = pVehicle->GetMoveSpeed().Magnitude2D();
	if (flatSpeed < 0.1f)
		return;
	CVector2D forward = pVehicle->GetMoveSpeed() / flatSpeed;
	float projection = flatSpeed * 45 + 20;
	int i = CPools::GetVehiclePool()->GetSize();
	while (--i >= 0) {
		CVehicle* vehicle = CPools::GetVehiclePool()->GetSlot(i);
		if (!vehicle)
			continue;
		if (!vehicle->IsCar() && !vehicle->IsBike())
			continue;
		if (vehicle->GetStatus() != STATUS_SIMPLE && vehicle->GetStatus() != STATUS_PHYSICS)
			continue;
		if (vehicle->VehicleCreatedBy != RANDOM_VEHICLE)
			continue;
		if (vehicle->bIsLawEnforcer || vehicle->bIsAmbulanceOnDuty || vehicle->bIsFireTruckOnDuty)
			continue;
		if (vehicle == pVehicle)
			continue;
		if (vehicle->AutoPilot.m_nDrivingStyle == DRIVINGSTYLE_AVOID_CARS)
			return;
		if (Abs(pVehicle->GetPosition().z - vehicle->GetPosition().z) >= 5.0f)
			continue;
		CVector2D distance = vehicle->GetPosition() - pVehicle->GetPosition();
		if (distance.Magnitude() >= projection)
			continue;
		if (vehicle->GetMoveSpeed().Magnitude2D() <= 0.05f)
			continue;
		float correlation = DotProduct2D(forward, distance) / distance.Magnitude();
		if (correlation <= 0.0f)
			continue;
		if (correlation > 0.8f && DotProduct2D(forward, vehicle->GetForward()) > 0.7f){
			if (vehicle->AutoPilot.m_nTempAction != TEMPACT_SWERVELEFT && vehicle->AutoPilot.m_nTempAction != TEMPACT_SWERVERIGHT){
				vehicle->AutoPilot.m_nTempAction = (distance.x * forward.y - distance.y * forward.x > 0.0f) ?
					TEMPACT_SWERVELEFT : TEMPACT_SWERVERIGHT;
				vehicle->AutoPilot.m_nTimeTempAction = CTimer::GetTimeInMilliseconds() + 2000;
			}
			vehicle->SetStatus(STATUS_PHYSICS);
		}else{
			if (DotProduct2D(vehicle->GetMoveSpeed(), distance) < 0.0f && vehicle->AutoPilot.m_nTempAction != TEMPACT_WAIT){
				vehicle->AutoPilot.m_nTempAction = TEMPACT_WAIT;
				vehicle->AutoPilot.m_nTimeTempAction = CTimer::GetTimeInMilliseconds() + 2000;
			}
		}
	}
}

#include "common.h"

#include "Automobile.h"
#include "CarCtrl.h"
#include "Camera.h"
#include "Remote.h"
#include "Timer.h"
#include "World.h"
#include "PlayerInfo.h"
#include "Vehicle.h"
#include "ModelInfo.h"

bool CRemote::bFreeRoamMode = false;

bool
CRemote::GivePlayerRemoteControlledCar(float x, float y, float z, float rot, uint16 model)
{
	CBaseModelInfo *modelInfo = model < MODELINFOSIZE ? CModelInfo::GetModelInfo(model) : nil;
	if (!modelInfo || modelInfo->GetModelType() != MITYPE_VEHICLE ||
	    static_cast<CVehicleModelInfo*>(modelInfo)->m_vehicleType != VEHICLE_TYPE_CAR)
		return false;

	CAutomobile *car = new CAutomobile(model, MISSION_VEHICLE);
	if (!car)
		return false;
	bool found = false;
	float groundZ = CWorld::FindGroundZFor3DCoord(x, y, z + 2.0f, &found);
	if (!found)
		groundZ = z;

	z = car->GetDistanceFromCentreOfMassToBaseOfModel() + groundZ;
	bFreeRoamMode = false;

	car->GetMatrix().SetRotateZOnly(rot);
	car->SetPosition(x, y, z);
	car->SetStatus(STATUS_PLAYER_REMOTE);
	car->bIsLocked = true;

	CCarCtrl::JoinCarWithRoadSystem(car);
	car->AutoPilot.m_nCarMission = MISSION_NONE;
	car->AutoPilot.m_nTempAction = TEMPACT_NONE;
	car->AutoPilot.m_nDrivingStyle = DRIVINGSTYLE_STOP_FOR_CARS;
	car->AutoPilot.m_nCruiseSpeed = car->AutoPilot.m_fMaxTrafficSpeed = 9.0f;
	car->AutoPilot.m_nNextLane = car->AutoPilot.m_nCurrentLane = 0;
	car->bEngineOn = true;
	CWorld::Add(car);
	if (FindPlayerVehicle() != nil) 
		FindPlayerVehicle()->SetStatus(STATUS_PLAYER_DISABLED);

	CWorld::Players[CWorld::PlayerInFocus].m_pRemoteVehicle = car;
	CWorld::Players[CWorld::PlayerInFocus].m_pRemoteVehicle->RegisterReference((CEntity**)&CWorld::Players[CWorld::PlayerInFocus].m_pRemoteVehicle);
	if (car->GetVehicleAppearance() == VEHICLE_APPEARANCE_PLANE || car->GetVehicleAppearance() == VEHICLE_APPEARANCE_HELI) {
		TheCamera.TakeControl(car, CCam::MODE_CAM_ON_A_STRING, INTERPOLATION, CAMCONTROL_SCRIPT);
		TheCamera.SetZoomValueCamStringScript(0);
	} else
		TheCamera.TakeControl(car, CCam::MODE_BEHINDCAR, INTERPOLATION, CAMCONTROL_SCRIPT);
	return true;
}

void
CRemote::TakeRemoteControlledCarFromPlayer(bool blowUp)
{
	if (!CWorld::Players[CWorld::PlayerInFocus].m_pRemoteVehicle)
		return;
	if (CWorld::Players[CWorld::PlayerInFocus].m_pRemoteVehicle->VehicleCreatedBy == MISSION_VEHICLE) {
		CWorld::Players[CWorld::PlayerInFocus].m_pRemoteVehicle->VehicleCreatedBy = RANDOM_VEHICLE;
		CCarCtrl::NumMissionCars--;
		CCarCtrl::NumRandomCars++;
	}
	CWorld::Players[CWorld::PlayerInFocus].m_pRemoteVehicle->bIsLocked = false;
	CWorld::Players[CWorld::PlayerInFocus].m_nTimeLostRemoteCar = CTimer::GetTimeInMilliseconds();
	CWorld::Players[CWorld::PlayerInFocus].m_bInRemoteMode = true;
	CWorld::Players[CWorld::PlayerInFocus].field_D5 = blowUp;
	CWorld::Players[CWorld::PlayerInFocus].field_D6 = true;
}

void
CRemote::CleanupRemoteOnResurrection(void)
{
	CPlayerInfo &pi = CWorld::Players[CWorld::PlayerInFocus];
	if (pi.m_pRemoteVehicle) {
		CVehicle *pRc = pi.m_pRemoteVehicle;
		if (pRc->VehicleCreatedBy == MISSION_VEHICLE) {
			pRc->VehicleCreatedBy = RANDOM_VEHICLE;
			CCarCtrl::NumMissionCars--;
			CCarCtrl::NumRandomCars++;
		}
		pRc->bIsLocked = false;
		pRc->bRemoveFromWorld = true;
		pRc->CleanUpOldReference((CEntity**)&pi.m_pRemoteVehicle);
		pi.m_pRemoteVehicle = nil;
	}
	CVehicle *originalVehicle = FindPlayerVehicle();
	if (originalVehicle && originalVehicle->GetStatus() == STATUS_PLAYER_DISABLED)
		originalVehicle->SetStatus(STATUS_PLAYER);
	pi.m_bInRemoteMode = false;
	bFreeRoamMode = false;
}

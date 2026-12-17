#include "common.h"
#ifdef VEHICLE_EXT
#include "VehicleConfig.h"
#endif
#include "main.h"

#include "General.h"
#include "Darkel.h"
#include "Stats.h"
#include "SurfaceTable.h"
#include "ModelIndices.h"
#include "Streaming.h"
#include "Camera.h"
#include "VisibilityPlugins.h"
#include "ZoneCull.h"
#include "Particle.h"
#include "Shadows.h"
#include "Coronas.h"
#include "Explosion.h"
#include "WindModifiers.h"
#include "Timecycle.h"
#include "TempColModels.h"
#include "World.h"
#include "WaterLevel.h"
#include "Pools.h"
#include "Population.h"
#include "PlayerPed.h"
#include "CopPed.h"
#include "Wanted.h"
#include "DMAudio.h"
#include "Object.h"
#include "HandlingMgr.h"
#include "Ropes.h"
#include "AnimManager.h"
#include "Automobile.h"
#include "CarCtrl.h"
#include "CutsceneMgr.h"
#include "Fire.h"
#include "Game.h"
#include "WeaponInfo.h"
#include "Zones.h"
#include "Heli.h"
#include "Replay.h"
#ifdef DEBUGMENU
#include "debugmenu.h"
#endif

enum
{
	HELI_STATUS_HOVER,
	HELI_STATUS_CHASE_PLAYER,
	HELI_STATUS_FLY_AWAY,
	HELI_STATUS_SHOT_DOWN,
	HELI_STATUS_HOVER2,
};

CHeli *CHeli::pHelis[NUM_HELIS];
int16 CHeli::NumRandomHelis;
uint32 CHeli::TestForNewRandomHelisTimer;
bool CHeli::CatalinaHeliOn;
bool CHeli::CatalinaHasBeenShotDown;
bool CHeli::ScriptHeliOn;

CHeli::CHeli(int32 id, uint8 CreatedBy)
 : CVehicle(CreatedBy)
{
	int i;

	CVehicleModelInfo *mi = (CVehicleModelInfo*)CModelInfo::GetModelInfo(id);
	m_vehType = VEHICLE_TYPE_HELI;
	pHandling = mod_HandlingManager.GetHandlingData((tVehicleType)mi->m_handlingId);
	SetModelIndex(id);
	m_heliStatus = HELI_STATUS_HOVER;
	m_pathState = 0;

	m_fMass = 100000000.0f;
	m_fTurnMass = 100000000.0f;
	m_fAirResistance = 0.9994f;
	m_fElasticity = 0.05f;

	m_nHeliId = 0;
	m_nExplosionTimer = 0;
	m_nShotDownTimeMs = 0;
	m_fRotorRotation = 0.0f;
	m_nBulletDamage = 0;
	m_fAngularSpeed = 0.0f;
	m_fRotation = 0.0f;

	m_numSwat = 4;

	m_nSearchLightTimer = CTimer::GetTimeInMilliseconds();
	for(i = 0; i < 6; i++){
		m_aSearchLightHistoryX[i] = 0.0f;
		m_aSearchLightHistoryY[i] = 0.0f;
	}

	for(i = 0; i < 8; i++)
		m_fHeliDustZ[i] = -50.0f;

	m_nPoliceShoutTimer = CTimer::GetTimeInMilliseconds();
	SetStatus(STATUS_HELI);
	m_bTestRight = true;
	m_fTargetOffset = 0.0f;
	m_fSearchLightX = m_fSearchLightY = 0.0f;

	m_aSwatState[0] = m_aSwatState[1] = m_aSwatState[2] = m_aSwatState[3] = 0;

	// BUG: not in game but gets initialized to CDCDCDCD in debug
	m_nLastShotTime = 0;
}

void
CHeli::SetModelIndex(uint32 id)
{
	int i;

	CVehicle::SetModelIndex(id);
	for(i = 0; i < NUM_HELI_NODES; i++)
		m_aHeliNodes[i] = nil;
	CClumpModelInfo::FillFrameArray(GetClump(), m_aHeliNodes);
}

static float CatalinaTargetX[7] = { -478.0, -677.0, -907.0, -1095.0, -1152.0, -1161.0, -1161.0 };
static float CatalinaTargetY[7] = { 227.0, 206.0, 210.0, 242.0, 278.0, 341.0, 341.0 };
static float CatalinaTargetZ[7] = { 77.0, 66.0, 60.0, 53.0, 51.0, 46.0, 30.0 };
static float DamPathX[6] = { -1191.0, -1176.0, -1128.0, -1072.0, -1007.0, -971.0 };
static float DamPathY[6] = { 350.0, 388.0, 429.0, 447.0, 449.0, 416.0 };
static float DamPathZ[6] = { 42.0, 37.0, 28.0, 28.0, 31.0, 33.0 };
static float ShortPathX[4] = { -974.0, -1036.0, -1112.0, -1173.0 };
static float ShortPathY[4] = { 340.0, 312.0, 317.0, 294.0 };
static float ShortPathZ[4] = { 41.0, 38.0, 32.0, 39.0 };
static float LongPathX[7] = { -934.0, -905.0, -906.0, -1063.0, -1204.0, -1233.0, -1207.0 };
static float LongPathY[7] = { 371.0, 362.0, 488.0, 548.0, 451.0, 346.0, 308.0 };
static float LongPathZ[7] = { 57.0, 90.0, 105.0, 100.0, 81.0, 79.0, 70.0 };

static int PathPoint;

static float
GetHeliCrashFloorZ(const CVector &pos)
{
	float floorZ = Max(0.0f, CWorld::FindGroundZFor3DCoord(pos.x, pos.y, 1000.0f, nil));
	float waterZ = 0.0f;
	if(CWaterLevel::GetOpenSeaLevelNoWaves(pos.x, pos.y, pos.z, &waterZ))
		floorZ = Max(floorZ, waterZ);
	return floorZ;
}

void
CHeli::ProcessControl(void)
{
	int i;

	if(gbModelViewer)
		return;

	CWindModifiers::RegisterOne(GetPosition(), 1);

	// Find target
	CVector target(0.0f, 0.0f, 0.0f);
	CVector2D vTargetDist;
	if(m_heliType == HELI_TYPE_CATALINA && m_heliStatus != HELI_STATUS_SHOT_DOWN){
		switch(m_pathState){
		case 0:
		case 1:
		case 2:
		case 3:
		case 4:
		case 5:
			target.x = CatalinaTargetX[m_pathState];
			target.y = CatalinaTargetY[m_pathState];
			target.z = CatalinaTargetZ[m_pathState];
			if((target - GetPosition()).Magnitude() < 9.0f)
				m_pathState++;
			break;
		case 6:
			target.x = CatalinaTargetX[m_pathState];
			target.y = CatalinaTargetY[m_pathState];
			target.z = CatalinaTargetZ[m_pathState];
			if(GetPosition().z > 31.55f)
				break;
			m_pathState = 7;
			GetMatrix().GetPosition().z = 31.55f;
			m_vecMoveSpeed = CVector(0.0f, 0.0f, 0.0f);
			break;
		case 7:
			GetMatrix().GetPosition().z = 31.55f;
			target = GetPosition();
			break;


		// Take off
		case 8:
			target.x = GetPosition().x;
			target.y = GetPosition().y;
			target.z = 74.0f;
			if(GetPosition().z < 40.0f)
				break;
			PathPoint = 2;
			m_pathState = 9;
			break;
		// Circle around dam
		case 9:
			target.x = DamPathX[PathPoint];
			target.y = DamPathY[PathPoint];
			target.z = DamPathZ[PathPoint];
			if((target - GetPosition()).Magnitude() < 9.0f){
				PathPoint++;
				if(PathPoint >= 6){
					m_pathState = 10;
					PathPoint = 0;
				}
			}
			break;
		case 10:
			target.x = ShortPathX[PathPoint];
			target.y = ShortPathY[PathPoint];
			target.z = ShortPathZ[PathPoint];
			if((target - GetPosition()).Magnitude() < 9.0f){
				PathPoint++;
				if(PathPoint >= 3){
					m_pathState = 9;
					PathPoint = 1;
				}
			}
			break;
		// how do we get here?
		case 11:
			target.x = LongPathX[PathPoint];
			target.y = LongPathY[PathPoint];
			target.z = LongPathZ[PathPoint];
			if((target - GetPosition()).Magnitude() < 9.0f){
				PathPoint++;
				if(PathPoint >= 7){
					m_pathState = 9;
					PathPoint = 0;
				}
			}
			break;


		// Fly away
		case 12:
			target.x = GetPosition().x;
			target.y = GetPosition().y;
			target.z = 200.0f;
			break;
		}

		vTargetDist = target - GetPosition();
		m_fTargetZ = target.z;
		if(m_pathState == 6){
			GetMatrix().GetPosition().x = GetMatrix().GetPosition().x*0.99f + target.x*0.01f;
			GetMatrix().GetPosition().y = GetMatrix().GetPosition().y*0.99f + target.y*0.01f;
		}
	}else{
		vTargetDist = FindPlayerCoors() - GetPosition();
		m_fTargetZ = FindPlayerCoors().z;

		// Heli flies away to (0, 0)
		if(m_heliStatus == HELI_STATUS_FLY_AWAY && GetPosition().z > 20.0f){
			vTargetDist.x = 0.0f - GetPosition().x;
			vTargetDist.y = 0.0f - GetPosition().y;
		}

		float groundZ;
		switch(m_heliStatus){
		case HELI_STATUS_HOVER:
			groundZ = CWorld::FindGroundZFor3DCoord(GetPosition().x, GetPosition().y, 1000.0f, nil);
			m_fTargetZ = Max(groundZ, m_fTargetZ) + 8.0f;
			break;
		case HELI_STATUS_SHOT_DOWN:
			groundZ = CWorld::FindGroundZFor3DCoord(GetPosition().x, GetPosition().y, 1000.0f, nil);
			m_fTargetZ = GetHeliCrashFloorZ(GetPosition()) + m_fTargetOffset;
			break;
		case HELI_STATUS_HOVER2:
			groundZ = CWorld::FindGroundZFor3DCoord(GetPosition().x, GetPosition().y, 1000.0f, nil);
			m_fTargetZ = Max(groundZ, m_fTargetZ) + 8.0f + m_fTargetOffset;
			break;
		default:
			groundZ = CWorld::FindGroundZFor3DCoord(GetPosition().x, GetPosition().y, 1000.0f, nil);
			m_fTargetZ = Max(groundZ, m_fTargetZ) + 12.0f;
			break;
		}

		// Move up if too low
		if(GetPosition().z - 2.0f < groundZ && m_heliStatus != HELI_STATUS_SHOT_DOWN)
			m_vecMoveSpeed.z += CTimer::GetTimeStep()*0.01f;
		if(m_heliStatus == HELI_STATUS_SHOT_DOWN)
			m_vecMoveSpeed.z = Clamp(m_vecMoveSpeed.z, -0.65f, 0.25f);
		else
			m_vecMoveSpeed.z = Clamp(m_vecMoveSpeed.z, -0.3f, 0.3f);
	}

	float fTargetDist = vTargetDist.Magnitude();

	switch(m_heliStatus){
	case HELI_STATUS_HOVER:
	case HELI_STATUS_HOVER2:{
		float targetHeight;
		if(m_heliType == HELI_TYPE_CATALINA)
			targetHeight = 8.0f;
		else
			targetHeight = 40.0f - m_nHeliId*10.0f;
		if(fTargetDist > targetHeight)
			m_heliStatus = HELI_STATUS_CHASE_PLAYER;
		}
		if(m_numSwat)
			SendDownSwat();
		break;
	case HELI_STATUS_CHASE_PLAYER:{
		float targetHeight;
		if(m_heliType == HELI_TYPE_CATALINA)
			targetHeight = 4.0f;
		else
			targetHeight = 30.0f - m_nHeliId*7.5f;
		if(fTargetDist < 1.0f ||
		   fTargetDist < targetHeight && CWorld::GetIsLineOfSightClear(GetPosition(), FindPlayerCoors(), true, false, false, false, false, false))
			m_heliStatus = HELI_STATUS_HOVER;
		}
		break;
	}

	// Find xy speed
	float speed;
	if(fTargetDist > 100.0f)
		speed = 1.0f;
	else if(fTargetDist > 75.0f)
		speed = 0.7f;
	else
		speed = 0.4f;
	if(m_heliStatus == HELI_STATUS_HOVER || m_heliStatus == HELI_STATUS_HOVER2 || m_heliStatus == HELI_STATUS_SHOT_DOWN)
		speed = 0.0f;

	if(fTargetDist != 0.0f)
		vTargetDist /= fTargetDist;
	else
		vTargetDist.x = 1.0f;
	CVector2D targetSpeed = vTargetDist * speed;

	if(m_heliStatus == HELI_STATUS_HOVER2 || m_heliStatus == HELI_STATUS_SHOT_DOWN){
		bool force = !!((CTimer::GetFrameCounter() + m_randomSeed) & 8);
		if(m_bTestRight){
			if(force || CWorld::TestSphereAgainstWorld(GetPosition() + 4.0f*GetRight(), 2.0f, this, true, false, false, false, false, false) == nil){
				if(m_heliStatus == HELI_STATUS_SHOT_DOWN){
					m_fTargetOffset -= CTimer::GetTimeStep()*0.20f;
					targetSpeed.x -= -vTargetDist.x*0.15f;
					targetSpeed.y -= vTargetDist.y*0.15f;
				}else{
					targetSpeed.x -= -vTargetDist.x*0.05f;
					targetSpeed.y -= vTargetDist.y*0.05f;
				}
			}else{
				m_bTestRight = false;
				if(m_heliStatus == HELI_STATUS_HOVER2)
					m_fTargetOffset += 5.0f;
				else
					m_fTargetOffset -= 5.0f;
			}
		}else{
			if(force || CWorld::TestSphereAgainstWorld(GetPosition() - 4.0f*GetRight(), 2.0f, this, true, false, false, false, false, false) == nil){
				if(m_heliStatus == HELI_STATUS_SHOT_DOWN){
					m_fTargetOffset -= CTimer::GetTimeStep()*0.20f;
					targetSpeed.x += -vTargetDist.x*0.15f;
					targetSpeed.y += vTargetDist.y*0.15f;
				}else{
					targetSpeed.x += -vTargetDist.x*0.05f;
					targetSpeed.y += vTargetDist.y*0.05f;
				}
			}else{
				m_bTestRight = true;
				if(m_heliStatus == HELI_STATUS_HOVER2)
					m_fTargetOffset += 5.0f;
				else
					m_fTargetOffset -= 5.0f;
			}
		}

		if(m_fTargetOffset > 30.0f)
			m_fTargetOffset = 30.0f;

		if(m_heliStatus == HELI_STATUS_SHOT_DOWN && force){
			float crashFloorZ = GetHeliCrashFloorZ(GetPosition());
			if(GetPosition().z <= crashFloorZ + 2.5f ||
			   CWorld::TestSphereAgainstWorld(GetPosition() + 1.5f*GetForward(), 2.0f, this, true, false, false, false, false, false) ||
			   CWorld::TestSphereAgainstWorld(GetPosition() - 1.5f*GetForward(), 2.0f, this, true, false, false, false, false, false))
				m_nExplosionTimer = CTimer::GetPreviousTimeInMilliseconds();
		}
	}else
		if(m_fTargetOffset >= 2.0f)
			m_fTargetOffset -= 2.0f;

	CVector2D speedDir = targetSpeed - m_vecMoveSpeed;
	float speedDiff = speedDir.Magnitude();
	if(speedDiff != 0.0f)
		speedDir /= speedDiff;
	else
		speedDir.x = 1.0f;
	float speedInc = CTimer::GetTimeStep()*0.002f;
	if(speedDiff < speedInc){
		m_vecMoveSpeed.x = targetSpeed.x;
		m_vecMoveSpeed.y = targetSpeed.y;
	}else{
		m_vecMoveSpeed.x += speedDir.x*speedInc;
		m_vecMoveSpeed.y += speedDir.y*speedInc;
	}
	GetMatrix().GetPosition().x += m_vecMoveSpeed.x*CTimer::GetTimeStep();
	GetMatrix().GetPosition().y += m_vecMoveSpeed.y*CTimer::GetTimeStep();

	// Find z target
	if(m_heliStatus == HELI_STATUS_FLY_AWAY)
		m_fTargetZ = 1000.0f;
	if((CTimer::GetTimeInMilliseconds() + 800*m_nHeliId) & 0x800)
		m_fTargetZ += 2.0f;
	m_fTargetZ += m_nHeliId*5.0f;

	// Find z speed
	float targetSpeedZ = (m_fTargetZ - GetPosition().z)*0.01f;
	float speedDiffZ = targetSpeedZ - m_vecMoveSpeed.z;
	float speedIncZ = CTimer::GetTimeStep()*0.001f;
	if(m_heliStatus == HELI_STATUS_FLY_AWAY)
		speedIncZ *= 1.5f;
	if(Abs(speedDiffZ) < speedIncZ)
		m_vecMoveSpeed.z = targetSpeedZ;
	else if(speedDiffZ < 0.0f)
		m_vecMoveSpeed.z -= speedIncZ;
	else
		m_vecMoveSpeed.z += speedIncZ*1.5f;
	GetMatrix().GetPosition().z += m_vecMoveSpeed.z*CTimer::GetTimeStep();

	// Find angular speed
	float targetAngularSpeed;
	m_fAngularSpeed *= Pow(0.995f, CTimer::GetTimeStep());
	if(fTargetDist < 8.0f)
		targetAngularSpeed = 0.0f;
	else{
		float rotationDiff = remainderf(CGeneral::GetATanOfXY(vTargetDist.x, vTargetDist.y) - m_fRotation, 2.0f * PI);
		if(Abs(rotationDiff) > 0.4f){
			if(rotationDiff < 0.0f)
				targetAngularSpeed = -0.2f;
			else
				targetAngularSpeed = 0.2f;
		}else
			targetAngularSpeed = 0.0f;
	}
	float angularSpeedDiff = targetAngularSpeed - m_fAngularSpeed;
	float angularSpeedInc = CTimer::GetTimeStep()*0.0001f;
	if(Abs(angularSpeedDiff) < angularSpeedInc)
		m_fAngularSpeed = targetAngularSpeed;
	else if(angularSpeedDiff < 0.0f)
		m_fAngularSpeed -= angularSpeedInc;
	else
		m_fAngularSpeed += angularSpeedInc;
	m_fRotation = remainderf(m_fRotation + m_fAngularSpeed * CTimer::GetTimeStep(), 2.0f * PI);

	// Set matrix
	CVector up(3.0f*m_vecMoveSpeed.x, 3.0f*m_vecMoveSpeed.y, 1.0f);
	up.Normalise();
	CVector fwd(-Cos(m_fRotation), -Sin(m_fRotation), 0.0f);	// not really forward
	CVector right = CrossProduct(up, fwd);
	fwd = CrossProduct(up, right);
	GetRight() = right;
	GetForward() = fwd;
	GetUp() = up;

	// Search light and shooting
	if(m_heliStatus == HELI_STATUS_FLY_AWAY || m_heliStatus == HELI_STATUS_SHOT_DOWN || m_heliType == HELI_TYPE_CATALINA || CCullZones::PlayerNoRain())
		m_fSearchLightIntensity = 0.0f;
	else {
		// Update search light history once every 1000ms
		int timeDiff = CTimer::GetTimeInMilliseconds() - m_nSearchLightTimer;
		while (timeDiff > 1000) {
			for (i = 5; i > 0; i--) {
				m_aSearchLightHistoryX[i] = m_aSearchLightHistoryX[i - 1];
				m_aSearchLightHistoryY[i] = m_aSearchLightHistoryY[i - 1];
			}
			m_aSearchLightHistoryX[0] = FindPlayerCoors().x + FindPlayerSpeed().x * 50.0f * (m_nHeliId + 2);
			m_aSearchLightHistoryY[0] = FindPlayerCoors().y + FindPlayerSpeed().y * 50.0f * (m_nHeliId + 2);

			timeDiff -= 1000;
			m_nSearchLightTimer += 1000;
		}
		assert(timeDiff <= 1000);
		float f1 = timeDiff / 1000.0f;
		float f2 = 1.0f - f1;
		m_fSearchLightX = m_aSearchLightHistoryX[m_nHeliId + 2] * f2 + m_aSearchLightHistoryX[m_nHeliId + 2 - 1] * f1;
		m_fSearchLightY = m_aSearchLightHistoryY[m_nHeliId + 2] * f2 + m_aSearchLightHistoryY[m_nHeliId + 2 - 1] * f1;

		float searchLightDist = (CVector2D(m_fSearchLightX, m_fSearchLightY) - GetPosition()).Magnitude();
		if (searchLightDist > 60.0f)
			m_fSearchLightIntensity = 0.0f;
		else if (searchLightDist < 40.0f)
			m_fSearchLightIntensity = 1.0f;
		else
			m_fSearchLightIntensity = 1.0f - (40.0f - searchLightDist) / (60.0f-40.0f);

		if (m_fSearchLightIntensity < 0.9f || sq(FindPlayerCoors().x - m_fSearchLightX) + sq(FindPlayerCoors().y - m_fSearchLightY) > sq(7.0f))
			m_nShootTimer = CTimer::GetTimeInMilliseconds();
		else if (CTimer::GetTimeInMilliseconds() > m_nPoliceShoutTimer) {
			DMAudio.PlayOneShot(m_audioEntityId, SOUND_PED_HELI_PLAYER_FOUND, 0.0f);
			m_nPoliceShoutTimer = CTimer::GetTimeInMilliseconds() + 4500 + (CGeneral::GetRandomNumber() & 0xFFF);
		}
#ifdef FIX_BUGS
		if (!CReplay::IsPlayingBack())
#endif
		{
			// Shoot
			int shootTimeout;
			if (m_heliType == HELI_TYPE_RANDOM) {
				switch (FindPlayerPed()->m_pWanted->GetWantedLevel()) {
				case 0:
				case 1:
				case 2: shootTimeout = 999999; break;
				case 3: shootTimeout = 10000; break;
				case 4: shootTimeout = 5000; break;
				case 5: shootTimeout = 3500; break;
				case 6: shootTimeout = 2000; break;
				}
				if (CCullZones::NoPolice())
					shootTimeout /= 2;
			}
			else
				shootTimeout = 1500;

			if (FindPlayerPed()->m_pWanted->IsIgnored())
				m_nShootTimer = CTimer::GetTimeInMilliseconds();
			else {
				// Check if line of sight is clear
				if (CTimer::GetTimeInMilliseconds() > m_nShootTimer + shootTimeout &&
					CTimer::GetPreviousTimeInMilliseconds() <= m_nShootTimer + shootTimeout) {
					if (CWorld::GetIsLineOfSightClear(GetPosition(), FindPlayerCoors(), true, false, false, false, false, false)) {
						if (m_heliStatus == HELI_STATUS_HOVER2)
							m_heliStatus = HELI_STATUS_HOVER;
					}
					else {
						m_nShootTimer = CTimer::GetTimeInMilliseconds();
						if (m_heliStatus == HELI_STATUS_HOVER)
							m_heliStatus = HELI_STATUS_HOVER2;
					}
				}

				// Shoot!
				if (CTimer::GetTimeInMilliseconds() > m_nShootTimer + shootTimeout &&
					CTimer::GetTimeInMilliseconds() > m_nLastShotTime + 200) {
					CVector shotTarget = FindPlayerCoors();
					// some inaccuracy
					shotTarget.x += ((CGeneral::GetRandomNumber() & 0xFF) - 128) / 50.0f;
					shotTarget.y += ((CGeneral::GetRandomNumber() & 0xFF) - 128) / 50.0f;
					CVector direction = FindPlayerCoors() - GetPosition();
					direction.Normalise();
					shotTarget += 3.0f * direction;
					CVector shotSource = GetPosition();
					shotSource += 3.0f * direction;
					FireOneInstantHitRound(&shotSource, &shotTarget, 20);
					DMAudio.PlayOneShot(m_audioEntityId, SOUND_WEAPON_SHOT_FIRED, 0.0f);
					m_nLastShotTime = CTimer::GetTimeInMilliseconds();
				}
			}
		}
	}

	// Process ropes
	for(i = 0; i < 4; i++){
		if(m_aSwatState[i] == 0)
			continue;

		m_aSwatState[i]--;
		CRopes::RegisterRope((uintptr)this + i, GetMatrix()*FindSwatPositionRelativeToHeli(i), false);
		if(m_aSwatState[i] == 0){
			CVector speed = Multiply3x3(GetMatrix(), 0.05f*FindSwatPositionRelativeToHeli(i));
			speed.z = 0.0f;
			CRopes::SetSpeedOfTopNode((uintptr)this + i, speed);
		}
	}

	RemoveAndAdd();
	bIsInSafePosition = true;
	GetMatrix().UpdateRW();
	UpdateRwFrame();
}

void
CHeli::PreRender(void)
{
	float radius = (GetPosition().z - FindPlayerCoors().z - 10.0f - 1.0f) * 0.3f + 10.0f;
	HeliDustGenerate(this, radius, FindPlayerCoors().z, Max(16.0f - 4.0f*CTimer::GetTimeStep(), 2.0f));
	CShadows::StoreShadowForVehicle(this, VEH_SHD_TYPE_HELI);
}

void
CHeli::Render(void)
{
	CMatrix mat;
	CVector pos;

	mat.Attach(RwFrameGetMatrix(m_aHeliNodes[HELI_TOPROTOR]));
	pos = mat.GetPosition();
	mat.SetRotateZ(m_fRotorRotation);
	mat.Translate(pos);
	mat.UpdateRW();

	m_fRotorRotation += 3.14f/6.5f;
	if(m_fRotorRotation > 6.28f)
		m_fRotorRotation -= 6.28f;

	mat.Attach(RwFrameGetMatrix(m_aHeliNodes[HELI_BACKROTOR]));
	pos = mat.GetPosition();
	mat.SetRotateX(m_fRotorRotation);
	mat.Translate(pos);
	mat.UpdateRW();

	CEntity::Render();
}

void
CHeli::PreRenderAlways(void)
{
	CVector shadowPos(m_fSearchLightX, m_fSearchLightY, GetPosition().z);
	if(m_fSearchLightIntensity > 0.0f){
		CShadows::StoreShadowToBeRendered(SHADOWTYPE_ADDITIVE, gpShadowExplosionTex, &shadowPos,
			6.0f, 0.0f, 0.0f, -6.0f,
			80*m_fSearchLightIntensity, 80*m_fSearchLightIntensity, 80*m_fSearchLightIntensity, 80*m_fSearchLightIntensity,
			50.0f, true, 1.0f, nil, false);

		CVector front = GetMatrix() * CVector(0.0f, 7.0f, 0.0f);
		CVector toPlayer = FindPlayerCoors() - front;
		toPlayer.Normalise();
		float intensity = m_fSearchLightIntensity*sq(CTimeCycle::GetSpriteBrightness());
		if(DotProduct(toPlayer, TheCamera.GetForward()) < -0.8f)
			CCoronas::RegisterCorona((uintptr)this, 255*intensity, 255*intensity, 255*intensity, 255,
				front, 10.0f, 60.0f, CCoronas::TYPE_STAR,
				CCoronas::FLARE_HEADLIGHTS, CCoronas::REFLECTION_OFF, CCoronas::LOSCHECK_OFF, CCoronas::STREAK_OFF, 0.0f);
		else
			CCoronas::RegisterCorona((uintptr)this, 200*intensity, 200*intensity, 200*intensity, 255,
				front, 8.0f, 60.0f, CCoronas::TYPE_STAR,
				CCoronas::FLARE_HEADLIGHTS, CCoronas::REFLECTION_OFF, CCoronas::LOSCHECK_OFF, CCoronas::STREAK_OFF, 0.0f);
	}

	CVector back = GetMatrix() * CVector(0.0f, -9.0f, 0.0f);
	if(CTimer::GetTimeInMilliseconds() & 0x100)
		CCoronas::RegisterCorona((uintptr)this + 2, 255, 0, 0, 255,
			back, 1.0f, 60.0f, CCoronas::TYPE_STAR,
			CCoronas::FLARE_NONE, CCoronas::REFLECTION_OFF, CCoronas::LOSCHECK_OFF, CCoronas::STREAK_OFF, 0.0f);
	else
		CCoronas::RegisterCorona((uintptr)this + 2, 0, 0, 0, 255,
			back, 1.0f, 60.0f, CCoronas::TYPE_STAR,
			CCoronas::FLARE_NONE, CCoronas::REFLECTION_OFF, CCoronas::LOSCHECK_OFF, CCoronas::STREAK_OFF, 0.0f);
}

RwObject*
GetHeliAtomicObjectCB(RwObject *object, void *data)
{
	RpAtomic *atomic = (RpAtomic*)object;
	assert(RwObjectGetType(object) == rpATOMIC);
	if(RpAtomicGetFlags(atomic) & rpATOMICRENDER)
		*(RpAtomic**)data = atomic;
	return object;
}

CObject*
CHeli::SpawnFlyingComponent(int32 component)
{
	RpAtomic *atomic;
	RwFrame *frame;
	RwMatrix *matrix;
	CObject *obj;

	if(m_aHeliNodes[component] == nil)
		return nil;

	atomic = nil;
	RwFrameForAllObjects(m_aHeliNodes[component], GetHeliAtomicObjectCB, &atomic);
	if(atomic == nil)
		return nil;

	obj = new CObject;
	if(obj == nil)
		return nil;

	obj->SetModelIndexNoCreate(MI_CAR_WHEEL);
	// object needs base model
	obj->RefModelInfo(GetModelIndex());

	// create new atomic
	matrix = RwFrameGetLTM(m_aHeliNodes[component]);
	frame = RwFrameCreate();
	atomic = RpAtomicClone(atomic);
	*RwFrameGetMatrix(frame) = *matrix;
	RpAtomicSetFrame(atomic, frame);
	CVisibilityPlugins::SetAtomicRenderCallback(atomic, nil);
	obj->AttachToRwObject((RwObject*)atomic);
	obj->bDontStream = true;

	// init object
	obj->m_fMass = 10.0f;
	obj->m_fTurnMass = 25.0f;
	obj->m_fAirResistance = 0.99f;
	obj->m_fElasticity = 0.1f;
	obj->m_fBuoyancy = obj->m_fMass*GRAVITY/0.75f;
	obj->ObjectCreatedBy = TEMP_OBJECT;
	obj->SetIsStatic(false);
	obj->bIsPickup = false;

	// life time
	CObject::nNoTempObjects++;
	if(component == HELI_TOPROTOR)
		obj->m_nEndOfLifeTime = CTimer::GetTimeInMilliseconds() + 1000;
	else
		obj->m_nEndOfLifeTime = CTimer::GetTimeInMilliseconds() + 3000;

	obj->m_vecMoveSpeed = m_vecMoveSpeed;
	if(obj->m_vecMoveSpeed.z > 0.0f)
		obj->m_vecMoveSpeed.z = 0.3f;
	else
		obj->m_vecMoveSpeed.z = 0.0f;

	obj->m_vecTurnSpeed = m_vecTurnSpeed*2.0f;

	if(component == HELI_BACKROTOR)
		obj->m_vecTurnSpeed.x = 0.5f;
	else if(component == HELI_TOPROTOR || component == HELI_TOPKNOT)
		obj->m_vecTurnSpeed.z = 0.5f;
	else
		obj->m_vecTurnSpeed.y = 0.5f;

	obj->bRenderScorched = true;

	CWorld::Add(obj);

	atomic = nil;
	RwFrameForAllObjects(m_aHeliNodes[component], GetHeliAtomicObjectCB, &atomic);
	if(atomic)
		RpAtomicSetFlags(atomic, 0);

	return obj;
}

CVector
CHeli::FindSwatPositionRelativeToHeli(int n)
{
	switch(n){
	case 0: return CVector(-1.2f, -1.0f, -0.5f);
	case 1: return CVector( 1.2f, -1.0f, -0.5f);
	case 2: return CVector(-1.2f,  1.0f, -0.5f);
	case 3: return CVector( 1.2f,  1.0f, -0.5f);
	default: return CVector(0.0f, 0.0f, 0.0f);
	}
}

bool
CHeli::SendDownSwat(void)
{
	if(m_numSwat == 0 || !CStreaming::HasModelLoaded(MI_SWAT) ||
	   CGeneral::GetRandomNumber() & 0x7F || (GetPosition() - FindPlayerCoors()).Magnitude() > 50.0f)
		return false;

	CMatrix mat(GetMatrix());
	CVector pos = Multiply3x3(mat, FindSwatPositionRelativeToHeli(m_numSwat-1)) + GetPosition();

	float groundZ = CWorld::FindGroundZFor3DCoord(pos.x, pos.y, pos.z, nil);
	if(Abs(FindPlayerCoors().z - groundZ) < 2.5f && CPools::GetPedPool()->GetNoOfFreeSpaces() > 0 && CRopes::RegisterRope((uintptr)this + m_numSwat-1, pos, false)){
		CCopPed *swat = (CCopPed*)CPopulation::AddPed(PEDTYPE_COP, COP_HELI_SWAT, pos);
		if(!swat)
			return false;
		swat->bUsesCollision = false;
		swat->m_pRopeEntity = this;
		RegisterReference(&swat->m_pRopeEntity);
		m_numSwat--;
		swat->m_nRopeID = (uintptr)this + m_numSwat;
		m_aSwatState[m_numSwat] = 255;
		CAnimManager::BlendAnimation(swat->GetClump(), ASSOCGRP_STD, ANIM_STD_ABSEIL, 4.0f);
		return true;
	}
	return false;
}


namespace {
// Gunship attachment & flight tuning (adjust top 4 values for custom SA helis or via DebugMenu)
CVector       g_gunnerCabinTrim(0.200f, 0.360f, 0.650f); // Offset relative to CAR_POS_BACKSEAT (X out toward firing side, Z for kneeling height)
bool          g_gunnerKneelInCabin = true;             // Kneel inside rear cabin to fit ceiling clearance without clipping
const uint16  kGunnerSide = 3;                         // 3=starboard (+right), 1=port (-right)
const float   kGunnerArcRad = DEGTORAD(75.0f);         // Door gunner firing arc +/-75 deg
const float   kGunnerHealth = 100.0f;
const float   kGunnerArmour = 150.0f;                  // 250 effective HP (resists rifle spray, still snipeable)
const float   kOrbitRadius = 40.0f;                    // High-altitude broadside orbit radius
const float   kOrbitHeight = 21.0f;                    // Orbit altitude delta (~27.7 deg depression)
const uint32  kGunshipInteriorLeaveMs = 3000u;         // Leave only after 3 s inside a true standalone interior
const uint32  kGunshipFlankSearchMs = 8000u;           // Speed up orbit flanking for 8 s on LOS loss, then loiter overhead
const uint32  kGunshipBlindHoldFireMs = 3500u;         // Hold fire after 3.5 s continuous blind occlusion; resume immediately on peek
const uint32  kGunshipFlyAwayMaxMs = 20000u;           // Force despawn after 20 s if blocked under bridge/overhang during retreat

enum eGunshipState {
	GUNSHIP_INACTIVE = 0,
	GUNSHIP_CHASE,
	GUNSHIP_ORBIT,
	GUNSHIP_ESCORT_CAR,
	GUNSHIP_FLY_AWAY,
	GUNSHIP_CRASHING,
	GUNSHIP_WRECK_CLEANUP,
};

struct PolMavTurn {
	int8 side = 0;                 // -1 left, +1 right, 0 none
	CVector2D wallNormal = CVector2D(0.0f, 0.0f);
	uint32 lastBlockedMs = 0;
};

struct PolMavGunship {
	eGunshipState state = GUNSHIP_INACTIVE;
	int32 heliRef = -1;
	int32 pilotRef = -1;
	int32 copilotRef = -1;
	int32 gunnerRef = -1;
	float orbitAngle = 0.0f;
	float orbitDir = -1.0f;        // -1 CW when kGunnerSide==3 so nose flies forward while right door faces target
	float flankDir = -1.0f;        // Chosen flanking orbit direction during LOS search
	uint32 orbitFlipCooldownUntil = 0; // Cooldown before reversing a building-blocked orbit arc
	PolMavTurn turn;               // Remember current building detour side across frames
	uint32 farSince = 0;
	uint32 interiorSince = 0;      // Timestamp when player entered a standalone interior
	uint32 lastLosCheckTime = 0;   // Last building/object LOS check timestamp
	uint32 losBlockedSince = 0;    // Start of continuous LOS loss (0 when clear)
	bool hasShotWindow = true;     // True while gunner has clear firing line
	CVector lastSeenPos = CVector(0.0f, 0.0f, 0.0f);
	uint32 stateTimer = 0;
	uint32 shoutTimer = 0;
	bool crewDeathClaimed[2] = {}; // Synced with pilotRef / copilotRef across spawn, replay, and reset
	bool gunnerLost = false;       // Set when door gunner dies/detaches; triggers 22 s climb-out respawn
	bool crashByPlayer = false;
	bool wreckSettled = false;
	bool releaseToPlayer = false;
	float searchLightX = 0.0f;
	float searchLightY = 0.0f;
	float searchLightIntensity = 0.0f;
};

PolMavGunship g_gunship;
PolMavGunship g_gunshipReplay;

CVector ResolveGunnerAttachOffset(const CAutomobile *heli)
{
	CVector base(0.41f, 0.08f, 0.09f); // Measured fallback center for polmav right rear cabin
	if (heli) {
		CVehicleModelInfo *mi = (CVehicleModelInfo *)CModelInfo::GetModelInfo(heli->GetModelIndex());
		if (mi && mi->m_positions[CAR_POS_BACKSEAT].MagnitudeSqr() > 0.01f)
			base = mi->m_positions[CAR_POS_BACKSEAT];
	}
	const float sideSign = (kGunnerSide == 1) ? -1.0f : 1.0f;
	base.x = sideSign * Abs(base.x);
	return CVector(
		base.x + sideSign * g_gunnerCabinTrim.x,
		base.y + g_gunnerCabinTrim.y,
		base.z + g_gunnerCabinTrim.z);
}

void ConfigureGunshipDoors(CAutomobile *heli)
{
	if (!heli)
		return;
	// Keep cockpit front doors shut; remove both rear cabin doors cleanly without flying debris.
	// CanDoorsBeDamaged() returns false under CARLOCK_LOCKOUT_PLAYER_ONLY, so SetDoorDamage() cannot be used.
	// Set DOOR_STATUS_MISSING and hide door nodes directly instead.
	if (heli->m_aCarNodes[CAR_DOOR_LR]) {
		heli->Damage.SetDoorStatus(DOOR_REAR_LEFT, DOOR_STATUS_MISSING);
		heli->SetComponentVisibility(heli->m_aCarNodes[CAR_DOOR_LR], ATOMIC_FLAG_NONE);
	}
	if (heli->m_aCarNodes[CAR_DOOR_RR]) {
		heli->Damage.SetDoorStatus(DOOR_REAR_RIGHT, DOOR_STATUS_MISSING);
		heli->SetComponentVisibility(heli->m_aCarNodes[CAR_DOOR_RR], ATOMIC_FLAG_NONE);
	}
	// Fallback: if custom 2-door model lacks the firing-side rear door node, open firing-side front door.
	const int32 gunnerRearDoor = (kGunnerSide == 3) ? CAR_DOOR_RR : CAR_DOOR_LR;
	if (!heli->m_aCarNodes[gunnerRearDoor]) {
		if (kGunnerSide == 3)
			heli->OpenDoor(CAR_DOOR_RF, DOOR_FRONT_RIGHT, 1.0f);
		else
			heli->OpenDoor(CAR_DOOR_LF, DOOR_FRONT_LEFT, 1.0f);
	}
}

bool IsPlayerAttacker(CEntity *ent)
{
	if (!ent)
		return false;
	CEntity *playerEnt = FindPlayerPed();
	CEntity *playerVehEnt = FindPlayerVehicle();
	return ent == playerEnt || (playerVehEnt && ent == playerVehEnt);
}

bool IsPlayerInAircraft()
{
	CVehicle *veh = FindPlayerVehicle();
	if (!veh)
		return false;
	return veh->IsHeli() || veh->IsPlane() || veh->IsRealHeli() || veh->IsRealPlane() ||
#ifdef VEHICLE_EXT
	       veh->IsJetAircraft() || VehicleConfig::IsWaterPlane(veh->GetModelIndex()) ||
#else
	       veh->IsJetAircraft() || veh->GetModelIndex() == MI_SKIMMER ||
#endif
	       veh->GetModelIndex() == MI_DODO ||
#ifdef VEHICLE_EXT
	       (veh->pHandling && mod_HandlingManager.Kind(veh->pHandling->nIdentifier) == VehicleKind::WaterPlane);
#else
	       (veh->pHandling && veh->pHandling->nIdentifier == HANDLING_SEAPLANE);
#endif
}

bool IsPlayerInVehicle(CVehicle *veh)
{
	if (!veh)
		return false;
	if (veh == FindPlayerVehicle() || veh->GetStatus() == STATUS_PLAYER)
		return true;
	if (veh->pDriver && veh->pDriver->IsPlayer())
		return true;
	for (int i = 0; i < veh->m_nNumMaxPassengers; ++i)
		if (veh->pPassengers[i] && veh->pPassengers[i]->IsPlayer())
			return true;
	return false;
}

bool IsCrewPedDown(CPed *ped)
{
	return !ped || ped->DyingOrDead() || ped->m_objective == OBJECTIVE_LEAVE_CAR_AND_DIE;
}

CAutomobile *ManagedGunship()
{
	CVehicle *v = g_gunship.heliRef >= 0 ? CPools::GetVehicle(g_gunship.heliRef) : nil;
	return v && v->IsCar() && v->GetModelIndex() == MI_POLMAV ? static_cast<CAutomobile *>(v) : nil;
}

CPed *SeatedCrew(CAutomobile *heli, int index)
{
	const int32 ref = index == 0 ? g_gunship.pilotRef : g_gunship.copilotRef;
	CPed *p = ref >= 0 ? CPools::GetPed(ref) : nil;
	return heli && p && !p->IsPlayer() && p->bInVehicle && p->m_pMyVehicle == heli &&
	       (index == 0 ? heli->pDriver : heli->pPassengers[0]) == p ? p : nil;
}

void BeginGunshipCrash(bool byPlayer)
{
	if (g_gunship.state == GUNSHIP_INACTIVE || g_gunship.state == GUNSHIP_CRASHING ||
	    g_gunship.state == GUNSHIP_WRECK_CLEANUP)
		return;
	g_gunship.state = GUNSHIP_CRASHING;
	g_gunship.stateTimer = CTimer::GetTimeInMilliseconds() + 4500u;
	g_gunship.crashByPlayer = byPlayer;
	g_gunship.searchLightIntensity = 0.0f;
}

eWeaponType GetGunshipWeapon(int32 &outModelId)
{
	if (CWeaponInfo::IsExtendedModelAvailable(MI_M16A1)) {
		outModelId = MI_M16A1;
		return WEAPONTYPE_M16A1;
	}
	outModelId = MI_RUGER;
	return WEAPONTYPE_RUGER;
}

uint8 ComputeCompensatedHeliSpeed(float wantSpeed, float distToGoal)
{
	// Reverse-compensate CCarCtrl::SteerAIHeliTowardsTargetCoors distance speed throttling
	float factor = 1.0f;
	if (distToGoal <= 10.0f)      factor = 0.2f;
	else if (distToGoal <= 75.0f) factor = 0.4f;
	else if (distToGoal <= 100.0f) factor = 0.7f;
	const int raw = (int)(wantSpeed * 100.0f / factor);
	return (uint8)Clamp(raw, 28, 210);
}

float SampleRoofZ(float x, float y)
{
	bool found = false;
	const float z = CWorld::FindGroundZFor3DCoord(x, y, 500.0f, &found);
	return found ? z : -1000.0f;
}

float SampleGroundBelowZ(float x, float y, float startZ)
{
	CColPoint cp;
	CEntity *ent = nil;
	if (CWorld::ProcessVerticalLine(CVector(x, y, startZ), -1000.0f, cp, ent,
	        true, false, false, false, false, false, nil))
		return cp.point.z;
	return -1000.0f;
}

float SampleCeilingAboveZ(float x, float y, float startZ, float maxDist)
{
	CColPoint cp;
	CEntity *ent = nil;
	if (CWorld::ProcessVerticalLine(CVector(x, y, startZ), startZ + maxDist, cp, ent,
	        true, false, false, false, false, false, nil))
		return cp.point.z;
	return 1e9f;
}

bool IsAnyTreeEntity(CEntity *e)
{
	if (!e)
		return false;
	const int16 mi = e->GetModelIndex();
	if (IsTreeModel(mi))
		return true;
	CBaseModelInfo *info = CModelInfo::GetModelInfo(mi);
	if (!info)
		return false;
	const char *name = info->GetModelName();
	return name && (strncasecmp(name, "veg_palm", 8) == 0 || strncasecmp(name, "veg_tree", 8) == 0);
}

void SteerAroundBuildings(CAutomobile *heli, const CVector &playerPos, CVector &goal)
{
	const CVector heliPos = heli->GetPosition();
	CVector2D vel2D(heli->m_vecMoveSpeed.x, heli->m_vecMoveSpeed.y);
	const CVector2D toGoal2D(goal.x - heliPos.x, goal.y - heliPos.y);
	const float goalDist2D = toGoal2D.Magnitude();

	// 1) Pure velocity air-cushion against close building walls/roofs (no matrix Translate, no tree/lamp jitter)
	if (CWorld::TestSphereAgainstWorld(heliPos, 3.2f, heli, true, false, false, false, false, false)) {
		const CColPoint &cp = gaTempSphereColPoints[0];
		CVector pushDir = cp.normal;
		if (pushDir.MagnitudeSqr() < 0.01f)
			pushDir = heliPos - cp.point;
		if (pushDir.MagnitudeSqr() > 0.001f) {
			pushDir.Normalise();
			if (DotProduct(pushDir, heliPos - cp.point) < 0.0f)
				pushDir = -pushDir;
			if (pushDir.z > 0.6f && heli->m_vecMoveSpeed.z < 0.16f)
				heli->m_vecMoveSpeed.z += 0.01f * CTimer::GetTimeStep();
			CVector2D s2D(pushDir.x, pushDir.y);
			if (s2D.MagnitudeSqr() > 0.04f) {
				s2D.Normalise();
				const float vn = DotProduct2D(vel2D, s2D);
				if (vn < 0.0f) {
					heli->m_vecMoveSpeed.x -= s2D.x * vn;
					heli->m_vecMoveSpeed.y -= s2D.y * vn;
				}
				heli->m_vecMoveSpeed.x += s2D.x * 0.02f * CTimer::GetTimeStep();
				heli->m_vecMoveSpeed.y += s2D.y * 0.02f * CTimer::GetTimeStep();
			}
			vel2D = CVector2D(heli->m_vecMoveSpeed.x, heli->m_vecMoveSpeed.y);
		}
	}

	// 2) Single forward building ray along flight vector (24-38 m): climb low roofs or glide tangentially past towers
	const float speed2D = vel2D.Magnitude();
	CVector2D probeDir = (speed2D > 0.05f) ? (vel2D * (1.0f / speed2D))
	                                       : (goalDist2D > 1.0f ? (toGoal2D * (1.0f / goalDist2D)) : CVector2D(0.0f, 0.0f));
	if (probeDir.MagnitudeSqr() < 0.01f)
		return;
	probeDir.Normalise();

	const float probeDist = Clamp(24.0f + speed2D * 30.0f, 24.0f, 38.0f);
	CColPoint cp;
	CEntity *hitEnt = nil;
	CEntity *prevIgnore = CWorld::pIgnoreEntity;
	CWorld::pIgnoreEntity = heli;
	const bool hit = CWorld::ProcessLineOfSight(heliPos, heliPos + CVector(probeDir.x * probeDist, probeDir.y * probeDist, 0.0f),
		cp, hitEnt, true, false, false, false, false, false);
	CWorld::pIgnoreEntity = prevIgnore;
	if (!hit)
		return;

	CVector2D n2D(cp.normal.x, cp.normal.y);
	if (n2D.MagnitudeSqr() < 0.04f)
		n2D = CVector2D(heliPos.x - cp.point.x, heliPos.y - cp.point.y);
	if (n2D.MagnitudeSqr() < 0.001f)
		n2D = -probeDir;
	n2D.Normalise();
	if (DotProduct2D(n2D, CVector2D(heliPos.x - cp.point.x, heliPos.y - cp.point.y)) < 0.0f)
		n2D = -n2D;

	float roofZ = SampleRoofZ(cp.point.x - n2D.x * 1.5f, cp.point.y - n2D.y * 1.5f);
	if (IsAnyTreeEntity(hitEnt)) {
		if (CColModel *col = hitEnt->GetColModel())
			roofZ = Max(roofZ, hitEnt->GetPosition().z + col->boundingBox.max.z);
	}
	roofZ = Max(roofZ, cp.point.z);
	if (roofZ <= playerPos.z + 28.0f) {
		goal.z = Max(goal.z, roofZ + 10.0f); // Smoothly climb over mid/low buildings/trees without abrupt Z velocity spikes
		return;
	}

	// Tall building: deflect goal smoothly to the open tangent side while keeping full cruise speed
	const CVector2D tanL(-n2D.y, n2D.x);
	const CVector2D tanR(n2D.y, -n2D.x);
	const CVector candL(heliPos.x + tanL.x * 22.0f + n2D.x * 6.0f, heliPos.y + tanL.y * 22.0f + n2D.y * 6.0f, heliPos.z);
	const CVector candR(heliPos.x + tanR.x * 22.0f + n2D.x * 6.0f, heliPos.y + tanR.y * 22.0f + n2D.y * 6.0f, heliPos.z);
	const bool clearL = CWorld::GetIsLineOfSightClear(heliPos, candL, true, false, false, false, false, false);
	const bool clearR = CWorld::GetIsLineOfSightClear(heliPos, candR, true, false, false, false, false, false);
	if (clearL || clearR) {
		const uint32 nowMs = CTimer::GetTimeInMilliseconds();
		const CVector2D preferDir = (goalDist2D > 1.0f) ? (toGoal2D * (1.0f / goalDist2D)) : probeDir;
		const bool keep = g_gunship.turn.side != 0 &&
		                  (uint32)(nowMs - g_gunship.turn.lastBlockedMs) <= 250u &&
		                  DotProduct2D(g_gunship.turn.wallNormal, n2D) >= 0.85f &&
		                  (g_gunship.turn.side < 0 ? clearL : clearR);
		const bool pickL = keep ? (g_gunship.turn.side < 0)
		                        : (clearL && (!clearR || DotProduct2D(tanL, preferDir) >= DotProduct2D(tanR, preferDir)));
		g_gunship.turn.side = pickL ? -1 : 1;
		g_gunship.turn.wallNormal = n2D;
		g_gunship.turn.lastBlockedMs = nowMs;
		const CVector &chosen = pickL ? candL : candR;
		goal.x = chosen.x;
		goal.y = chosen.y;
	} else {
		g_gunship.turn = PolMavTurn{};
		const CVector backCand(heliPos.x + n2D.x * 14.0f, heliPos.y + n2D.y * 14.0f, heliPos.z);
		if (CWorld::GetIsLineOfSightClear(heliPos, backCand, true, false, false, false, false, false)) {
			goal.x = backCand.x;
			goal.y = backCand.y;
		} else {
			goal.x = heliPos.x;
			goal.y = heliPos.y;
		}
		goal.z = Max(goal.z, heliPos.z + 8.0f);
	}
}

void AvoidNearbyTrees(CAutomobile *heli, const CVector &playerPos, CVector &goal)
{
	const CVector heliPos = heli->GetPosition();
	const CVector2D vel2D(heli->m_vecMoveSpeed.x, heli->m_vecMoveSpeed.y);
	const CVector2D toGoal2D(goal.x - heliPos.x, goal.y - heliPos.y);
	const float speed2D = vel2D.Magnitude();
	CVector2D fwd = (speed2D > 0.05f) ? (vel2D * (1.0f / speed2D))
	                                  : (toGoal2D.MagnitudeSqr() > 1.0f ? (toGoal2D * (1.0f / toGoal2D.Magnitude())) : CVector2D(1.0f, 0.0f));
	fwd.Normalise();

	const CVector scanCenter(heliPos.x + fwd.x * 10.0f, heliPos.y + fwd.y * 10.0f, heliPos.z);
	CEntity *ents[128];
	int16 numEnts = 0;
	CWorld::FindObjectsInRange(scanCenter, 16.0f, true, &numEnts, 128, ents,
		true, false, false, true, true);

	CVector2D repelSum(0.0f, 0.0f);
	bool nearTree = false;
	for (int16 i = 0; i < numEnts; ++i) {
		CEntity *e = ents[i];
		if (!IsAnyTreeEntity(e))
			continue;
		CColModel *col = e->GetColModel();
		if (!col)
			continue;

		const CVector treePos = e->GetPosition();
		const float treeMinZ = treePos.z + col->boundingBox.min.z;
		const float treeTopZ = treePos.z + col->boundingBox.max.z + 3.5f; // Pad visual palm canopy above trunk col
		if (heliPos.z < treeMinZ - 2.0f)
			continue;

		const CVector2D rel(treePos.x - heliPos.x, treePos.y - heliPos.y);
		const float along = DotProduct2D(rel, fwd);
		const float lateral = Abs(CrossProduct2D(rel, fwd));
		if (along >= -2.0f && along <= 24.0f && lateral <= 5.5f && heliPos.z < treeTopZ + 4.0f)
			goal.z = Max(goal.z, Min(treeTopZ + 2.5f, Max(playerPos.z + 28.0f, heliPos.z + 8.0f)));

		if (rel.MagnitudeSqr() < (5.5f * 5.5f) && heliPos.z < treeTopZ + 1.5f && heliPos.z > treeMinZ - 1.0f) {
			CVector2D outDir(-rel.x, -rel.y);
			if (outDir.MagnitudeSqr() < 0.01f)
				outDir = CVector2D(-fwd.y, fwd.x);
			outDir.Normalise();
			repelSum.x += outDir.x;
			repelSum.y += outDir.y;
			nearTree = true;
		}
	}

	if (nearTree) {
		CVector2D outDir = (repelSum.MagnitudeSqr() > 0.01f) ? repelSum : CVector2D(-fwd.y, fwd.x);
		outDir.Normalise();
		const float vn = DotProduct2D(CVector2D(heli->m_vecMoveSpeed.x, heli->m_vecMoveSpeed.y), outDir);
		if (vn < 0.0f) {
			heli->m_vecMoveSpeed.x -= outDir.x * vn;
			heli->m_vecMoveSpeed.y -= outDir.y * vn;
		}
		heli->m_vecMoveSpeed.x += outDir.x * 0.015f * CTimer::GetTimeStep();
		heli->m_vecMoveSpeed.y += outDir.y * 0.015f * CTimer::GetTimeStep();
		if (heli->m_vecMoveSpeed.z < 0.16f)
			heli->m_vecMoveSpeed.z += 0.01f * CTimer::GetTimeStep();
	}
}

void FinishWreckGunner(CAutomobile *heli)
{
	CPed *g = g_gunship.gunnerRef >= 0 ? CPools::GetPed(g_gunship.gunnerRef) : nil;
	if (g && !g->IsPlayer() && heli && g->m_attachedTo == heli) {
		if (!g->DyingOrDead())
			g->SetDie();
		if (g->m_attachedTo == heli)
			g->DettachPedFromEntity();
		g->CharCreatedBy = RANDOM_CHAR;
	}
	g_gunship.gunnerRef = -1;
}

bool IsOwnedGunshipCrewPed(const CPed *p)
{
	return p && !p->IsPlayer() && p->m_nPedType == PEDTYPE_COP &&
	       p->GetModelIndex() == MI_SWAT && p->CharCreatedBy == MISSION_CHAR;
}

void ReleaseUnseatedCrewPed(CPed *p, bool immediateRemove)
{
	if (!IsOwnedGunshipCrewPed(p))
		return;
	if (!p->bInVehicle && !p->m_attachedTo && !p->DyingOrDead()) {
		p->ClearDuck(true);
		p->bCrouchWhenShooting = false;
		p->bStopAndShoot = false;
		p->bKindaStayInSamePlace = false;
	}
	p->CharCreatedBy = RANDOM_CHAR;
	if (immediateRemove) {
		if (p->m_attachedTo)
			p->DettachPedFromEntity();
		if (p->bInVehicle && p->m_pMyVehicle) {
			CVehicle *otherVeh = p->m_pMyVehicle;
			if (otherVeh->pDriver == p)
				otherVeh->RemoveDriver();
			else
				otherVeh->RemovePassenger(p);
			otherVeh->CleanUpOldReference(reinterpret_cast<CEntity **>(&p->m_pMyVehicle));
			p->m_pMyVehicle = nil;
			p->bInVehicle = false;
		}
		CPopulation::RemovePed(p);
	} else if (!p->DyingOrDead() && !p->bInVehicle && !p->m_attachedTo) {
		p->FlagToDestroyWhenNextProcessed();
	}
}

void ReleaseGunshipToPlayer(CAutomobile *heli)
{
	// Player boarded/entered this gunship (driver, passenger, or script): release all control cleanly
	if (g_gunship.gunnerRef >= 0) {
		if (CPed *g = CPools::GetPed(g_gunship.gunnerRef)) {
			if (!g->IsPlayer() && g->m_attachedTo == heli) {
				g->DettachPedFromEntity();
				g->ClearDuck(true);
				g->bCrouchWhenShooting = false;
				g->ClearObjective();
				g->bStopAndShoot = false;
				g->bKindaStayInSamePlace = false;
				if (!g->DyingOrDead()) {
					g->SetIdle();
					g->bIsStanding = false;
				}
				g->CharCreatedBy = RANDOM_CHAR;
			} else if (IsOwnedGunshipCrewPed(g)) {
				g->ClearDuck(true);
				g->bCrouchWhenShooting = false;
				g->bStopAndShoot = false;
				g->bKindaStayInSamePlace = false;
				g->CharCreatedBy = RANDOM_CHAR;
			}
		}
	}
	for (int i = 0; i < 2; ++i) {
		if (CPed *p = SeatedCrew(heli, i)) {
			p->CharCreatedBy = RANDOM_CHAR;
		} else {
			const int32 ref = i == 0 ? g_gunship.pilotRef : g_gunship.copilotRef;
			if (CPed *unseated = ref >= 0 ? CPools::GetPed(ref) : nil)
				if (IsOwnedGunshipCrewPed(unseated))
					unseated->CharCreatedBy = RANDOM_CHAR;
		}
	}
	if (heli) {
		heli->ClearHeliOrientation();
		heli->bHeliMinimumTilt = false;
		if (heli->AutoPilot.m_nCarMission == MISSION_HELI_FLYTOCOORS ||
		    heli->AutoPilot.m_nCarMission == MISSION_HELI_LAND) {
			heli->AutoPilot.m_nCarMission = MISSION_NONE;
			heli->AutoPilot.m_nCruiseSpeed = 0;
		}
		if (heli->VehicleCreatedBy == PERMANENT_VEHICLE) {
			CCarCtrl::UpdateCarCount(heli, true);
			heli->VehicleCreatedBy = RANDOM_VEHICLE;
			CCarCtrl::UpdateCarCount(heli, false);
		}
		heli->bIsLocked = false;
		heli->m_nDoorLock = CARLOCK_UNLOCKED;
	}
	g_gunship = PolMavGunship{};
}

void DestroyGunship(bool deleteVehicle, bool immediateRemovePeds = false)
{
	CAutomobile *heli = ManagedGunship();
	if (heli && (g_gunship.releaseToPlayer || IsPlayerInVehicle(heli))) {
		ReleaseGunshipToPlayer(heli);
		return;
	}
	CPed *g = g_gunship.gunnerRef >= 0 ? CPools::GetPed(g_gunship.gunnerRef) : nil;
	if (heli && g && !g->IsPlayer() && !g->bInVehicle && g->m_attachedTo == heli) {
		g->DettachPedFromEntity();
		g->CharCreatedBy = RANDOM_CHAR;
		if (immediateRemovePeds)
			CPopulation::RemovePed(g);
		else if (!g->DyingOrDead())
			g->FlagToDestroyWhenNextProcessed();
	} else if (g && IsOwnedGunshipCrewPed(g) && (!g->m_attachedTo || g->m_attachedTo == heli)) {
		if (g->m_attachedTo)
			g->DettachPedFromEntity();
		ReleaseUnseatedCrewPed(g, immediateRemovePeds);
	}
	for (int i = 0; i < 2; ++i) {
		const int32 ref = i == 0 ? g_gunship.pilotRef : g_gunship.copilotRef;
		CPed *p = ref >= 0 ? CPools::GetPed(ref) : nil;
		if (!p || p->IsPlayer())
			continue;
		const bool seated = heli && (SeatedCrew(heli, i) == p);
		if (heli) {
			CPed **seat = i == 0 ? &heli->pDriver : &heli->pPassengers[0];
			if (*seat == p)
				p->CleanUpOldReference(reinterpret_cast<CEntity **>(seat));
		}
		if (seated) {
			p->CharCreatedBy = RANDOM_CHAR;
			if (immediateRemovePeds) {
				if (i == 0)
					heli->RemoveDriver();
				else
					heli->RemovePassenger(p);
				heli->CleanUpOldReference(reinterpret_cast<CEntity **>(&p->m_pMyVehicle));
				p->m_pMyVehicle = nil;
				p->bInVehicle = false;
				CPopulation::RemovePed(p);
			} else {
				p->FlagToDestroyWhenNextProcessed();
			}
		} else {
			// Crew exited via OBJECTIVE_LEAVE_CAR_AND_DIE or helicopter vanished first: reclaim MISSION_CHAR slot.
			ReleaseUnseatedCrewPed(p, immediateRemovePeds);
		}
	}
	if (deleteVehicle && heli && !IsPlayerInVehicle(heli)) {
		CWorld::Remove(heli);
		delete heli;
	}
	g_gunship = PolMavGunship{};
}

void RollbackGunshipSpawn(CAutomobile *heli, CCopPed *pilot, CCopPed *copilot, CCopPed *gunner)
{
	if (gunner) {
		if (gunner->m_attachedTo == heli)
			gunner->DettachPedFromEntity();
		CPopulation::RemovePed(gunner);
	}
	if (copilot) {
		if (heli && heli->pPassengers[0] == copilot) {
			copilot->CleanUpOldReference(reinterpret_cast<CEntity **>(&heli->pPassengers[0]));
			heli->RemovePassenger(copilot);
		}
		if (heli && copilot->m_pMyVehicle == heli)
			heli->CleanUpOldReference(reinterpret_cast<CEntity **>(&copilot->m_pMyVehicle));
		copilot->m_pMyVehicle = nil;
		copilot->bInVehicle = false;
		CPopulation::RemovePed(copilot);
	}
	if (pilot) {
		if (heli && heli->pDriver == pilot) {
			pilot->CleanUpOldReference(reinterpret_cast<CEntity **>(&heli->pDriver));
			heli->RemoveDriver();
		}
		if (heli && pilot->m_pMyVehicle == heli)
			heli->CleanUpOldReference(reinterpret_cast<CEntity **>(&pilot->m_pMyVehicle));
		pilot->m_pMyVehicle = nil;
		pilot->bInVehicle = false;
		CPopulation::RemovePed(pilot);
	}
	if (heli) {
		CWorld::Remove(heli);
		delete heli;
	}
}

CCopPed *SpawnSwatCrewPed(CAutomobile *heli, int seat, eWeaponType gunnerWep)
{
	// seat: -1 pilot, 0 copilot, -2 door gunner (no ms_nTotalMissionPeds increment to preserve ped cap)
	CCopPed *ped = new CCopPed(COP_SWAT);
	if (!ped)
		return nil;
	ped->CharCreatedBy = MISSION_CHAR;
	ped->bRespondsToThreats = false;
	ped->bAllowMedicsToReviveMe = false;
	ped->bIsPlayerFriend = false;
	ped->m_delayedWeapon = WEAPONTYPE_UNIDENTIFIED;
	ped->SetPosition(heli->GetPosition());
	ped->SetOrientation(0.0f, 0.0f, 0.0f);
	ped->m_nZoneLevel = CTheZones::GetLevelFromPosition(&ped->GetPosition());
	CWorld::Add(ped);

	if (seat == -1) {
		heli->SetDriver(ped);
		ped->m_pMyVehicle = heli;
		ped->m_pMyVehicle->RegisterReference((CEntity **)&ped->m_pMyVehicle);
		ped->bInVehicle = true;
		ped->SetPedState(PED_DRIVING);
		ped->bUsesCollision = false;
		ped->AddInCarAnims(heli, true);
	} else if (seat >= 0) {
		if (!heli->AddPassenger(ped, (uint8)seat) || heli->pPassengers[seat] != ped) {
			CPopulation::RemovePed(ped);
			return nil;
		}
		ped->RegisterReference((CEntity **)&heli->pPassengers[seat]);
		ped->m_pMyVehicle = heli;
		ped->m_pMyVehicle->RegisterReference((CEntity **)&ped->m_pMyVehicle);
		ped->bInVehicle = true;
		ped->SetPedState(PED_DRIVING);
		ped->bUsesCollision = false;
		ped->AddInCarAnims(heli, false);
	} else {
		ped->m_fHealth = kGunnerHealth;
		ped->m_fArmour = kGunnerArmour;
		ped->bStopAndShoot = true;
		ped->bKindaStayInSamePlace = true;
		ped->m_wepAccuracy = 72;
		ped->AttachPedToEntity(heli, ResolveGunnerAttachOffset(heli), kGunnerSide, kGunnerArcRad, gunnerWep);
		if (ped->m_attachedTo != heli) {
			CPopulation::RemovePed(ped);
			return nil;
		}
		if (g_gunnerKneelInCabin) {
			ped->bCrouchWhenShooting = true;
			ped->SetDuck(60000, true);
		}
		ped->SetObjective(OBJECTIVE_KILL_CHAR_ON_FOOT, FindPlayerPed());
	}
	return ped;
}

bool SpawnPolMavGunship()
{
	int32 wepModel = MI_RUGER;
	const eWeaponType gunnerWep = GetGunshipWeapon(wepModel);
	if (!CStreaming::HasModelLoaded(MI_POLMAV) || !CStreaming::HasModelLoaded(MI_SWAT) || !CStreaming::HasModelLoaded(wepModel))
		return false;
	if (CPools::GetVehiclePool()->GetNoOfFreeSpaces() < 2 || CPools::GetPedPool()->GetNoOfFreeSpaces() < 5)
		return false;

	// Pre-request rifle anim block so first burst does not stall on streaming
	const int32 rifleAnim = CAnimManager::GetAnimationBlockIndex("rifle");
	if (rifleAnim >= 0)
		CStreaming::RequestAnim(rifleAnim, STREAMFLAGS_DONT_REMOVE);

	const CVector playerPos = FindPlayerCoors();
	CVector spawnPos = playerPos;
	const CVector2D playerVel(FindPlayerSpeed().x, FindPlayerSpeed().y);
	if (FindPlayerVehicle() && playerVel.MagnitudeSqr() > sq(0.12f)) {
		// Player driving at speed: spawn ahead on an offset intercept course
		CVector2D fwd = playerVel;
		fwd.Normalise();
		const CVector2D side(-fwd.y, fwd.x);
		const float sideSign = (CGeneral::GetRandomNumber() & 1) ? 1.0f : -1.0f;
		spawnPos.x += fwd.x * 145.0f + side.x * 55.0f * sideSign;
		spawnPos.y += fwd.y * 145.0f + side.y * 55.0f * sideSign;
	} else {
		const float angle = (float)(CGeneral::GetRandomNumber() & 0xFF) / 256.0f * TWOPI;
		spawnPos.x += 175.0f * Sin(angle);
		spawnPos.y += 175.0f * Cos(angle);
	}
	if (spawnPos.x < -2400.0f || spawnPos.x > 1600.0f || spawnPos.y < -2000.0f || spawnPos.y > 2000.0f) {
		spawnPos = playerPos;
		spawnPos.x += (playerPos.x > 0.0f ? -140.0f : 140.0f);
		spawnPos.y += (playerPos.y > 0.0f ? -140.0f : 140.0f);
	}
	const float groundZ = SampleRoofZ(spawnPos.x, spawnPos.y);
	spawnPos.z = Max(spawnPos.z, groundZ) + 42.0f;

	CAutomobile *heli = new CAutomobile(MI_POLMAV, PERMANENT_VEHICLE);
	if (!heli)
		return false;
	heli->SetPosition(spawnPos);
	heli->SetStatus(STATUS_PHYSICS);
	heli->bEngineOn = true;
	heli->bIsLocked = true;
	heli->m_nDoorLock = CARLOCK_LOCKOUT_PLAYER_ONLY; // Lock doors against player hijacking
	heli->bHeliMinimumTilt = true;
	heli->m_aWheelSpeed[1] = 0.22f; // Spawn at full rotor RPM for immediate lift & rotor blur
	heli->m_fHealth = 1200.0f;
	heli->m_nZoneLevel = CTheZones::GetLevelFromPosition(&spawnPos);
	CWorld::Add(heli);

	// Keep front doors closed; remove both rear doors for open gunner bay
	ConfigureGunshipDoors(heli);

	CCopPed *pilot = SpawnSwatCrewPed(heli, -1, gunnerWep);
	CCopPed *copilot = pilot ? SpawnSwatCrewPed(heli, 0, gunnerWep) : nil;
	CCopPed *gunner = copilot ? SpawnSwatCrewPed(heli, -2, gunnerWep) : nil;
	if (!pilot || !copilot || !gunner) {
		RollbackGunshipSpawn(heli, pilot, copilot, gunner);
		return false;
	}

	g_gunship = PolMavGunship{};
	g_gunship.state = GUNSHIP_CHASE;
	g_gunship.heliRef = CPools::GetVehicleRef(heli);
	g_gunship.pilotRef = CPools::GetPedRef(pilot);
	g_gunship.copilotRef = CPools::GetPedRef(copilot);
	g_gunship.gunnerRef = CPools::GetPedRef(gunner);
	g_gunship.orbitAngle = CGeneral::GetATanOfXY(spawnPos.x - playerPos.x, spawnPos.y - playerPos.y);
	g_gunship.orbitDir = (kGunnerSide == 3) ? -1.0f : 1.0f;
	g_gunship.flankDir = g_gunship.orbitDir;
	g_gunship.hasShotWindow = true;
	g_gunship.lastSeenPos = playerPos;
	g_gunship.searchLightX = playerPos.x;
	g_gunship.searchLightY = playerPos.y;

	heli->TellHeliToGoToCoors(playerPos.x, playerPos.y, spawnPos.z, 65);
	return true;
}

void PickClearOrbitGoal(CAutomobile *heli, const CVector &playerPos, float &angle, float &dir, bool preferDefaultDir, uint32 now, CVector &outGoal)
{
	const CVector heliPos = heli->GetPosition();
	const float curAng = CGeneral::GetATanOfXY(heliPos.x - playerPos.x, heliPos.y - playerPos.y);
	const float preferredRoofMax = playerPos.z + 24.0f;
	static const float kRadii[] = { 40.0f, 30.0f, 50.0f, 24.0f };

	auto normalizeAng = [](float a) -> float {
		while (a >= TWOPI) a -= TWOPI;
		while (a < 0.0f)   a += TWOPI;
		return a;
	};

	auto tryOrbitArc = [&](float candAng, float radius, CVector &outCand) -> bool {
		const float cx = playerPos.x + Cos(candAng) * radius;
		const float cy = playerPos.y + Sin(candAng) * radius;
		const float roof = SampleRoofZ(cx, cy);
		if (roof > preferredRoofMax)
			return false;
		const float baseCandZ = playerPos.z + kOrbitHeight;
		const float candZ = (roof > -500.0f) ? Max(baseCandZ, roof + 10.0f) : baseCandZ;
		const CVector cand(cx, cy, candZ);
		CEntity *prevIgnore = CWorld::pIgnoreEntity;
		CWorld::pIgnoreEntity = heli;
		const bool clear = CWorld::GetIsLineOfSightClear(heliPos, CVector(cx, cy, heliPos.z),
			                   true, false, false, false, false, false) &&
			               CWorld::GetIsLineOfSightClear(heliPos, cand,
			                   true, false, false, false, false, false);
		CWorld::pIgnoreEntity = prevIgnore;
		if (!clear)
			return false;
		outCand = cand;
		return true;
	};

	const float defaultDir = (kGunnerSide == 3) ? -1.0f : 1.0f;
	const bool flipReady = (g_gunship.orbitFlipCooldownUntil == 0) ||
	                       ((int32)(now - g_gunship.orbitFlipCooldownUntil) >= 0);

	// 0) After a temporary pendulum reversal, smoothly return to natural nose-forward orbit once clear
	if (preferDefaultDir && dir != defaultDir && flipReady) {
		const float natAng = normalizeAng(curAng + defaultDir * 0.42f);
		for (float r : kRadii) {
			CVector cand;
			if (tryOrbitArc(natAng, r, cand)) {
				dir = defaultDir;
				g_gunship.orbitFlipCooldownUntil = now + 3000u;
				angle = natAng;
				outGoal.x = cand.x;
				outGoal.y = cand.y;
				return;
			}
		}
	}

	// 1) Pure-pursuit lead anchored to heli's true polar angle: breathe radius around nearby buildings
	const float fwdAng = normalizeAng(curAng + dir * 0.42f);
	for (float r : kRadii) {
		CVector cand;
		if (tryOrbitArc(fwdAng, r, cand)) {
			angle = fwdAng;
			outGoal.x = cand.x;
			outGoal.y = cand.y;
			return;
		}
	}

	// 2) Entire forward arc blocked by skyscraper: smoothly sweep back across open sky (pendulum pass)
	if (flipReady) {
		const float revAng = normalizeAng(curAng - dir * 0.42f);
		for (float r : kRadii) {
			CVector cand;
			if (tryOrbitArc(revAng, r, cand)) {
				dir = -dir;
				g_gunship.orbitFlipCooldownUntil = now + 3000u;
				angle = revAng;
				outGoal.x = cand.x;
				outGoal.y = cand.y;
				return;
			}
		}
	}

	// 3) Tight canyon fallback: pick lowest-roof nearby arc point (never stall at zero speed)
	static const float kFallbackOffsets[] = { 0.24f, 0.42f, -0.24f, -0.42f };
	float bestAng = fwdAng;
	float bestRoof = 1e9f;
	CVector bestGoal(playerPos.x + Cos(fwdAng) * 30.0f, playerPos.y + Sin(fwdAng) * 30.0f, playerPos.z);
	for (float off : kFallbackOffsets) {
		const float candAng = normalizeAng(curAng + off * dir);
		const float cx = playerPos.x + Cos(candAng) * 30.0f;
		const float cy = playerPos.y + Sin(candAng) * 30.0f;
		const float roof = SampleRoofZ(cx, cy);
		if (roof < bestRoof) {
			bestRoof = roof;
			bestAng = candAng;
			bestGoal.x = cx;
			bestGoal.y = cy;
		}
	}
	angle = bestAng;
	outGoal.x = bestGoal.x;
	outGoal.y = bestGoal.y;
}

float FindOrbitLosDirection(const CVector &playerPos, float radius, float height, float curAngle, float defaultDir)
{
	const CVector targetPos = playerPos + CVector(0.0f, 0.0f, 0.55f);
	const float preferredRoofMax = playerPos.z + 24.0f;
	static const float kSteps[] = { 0.60f, 1.20f, 1.80f, 2.40f }; // ~34, 69, 103, 138 deg
	for (float step : kSteps) {
		const float dirs[2] = { defaultDir, -defaultDir };
		for (float d : dirs) {
			float cand = curAngle + step * d;
			while (cand >= TWOPI) cand -= TWOPI;
			while (cand < 0.0f)   cand += TWOPI;
			const float cx = playerPos.x + Cos(cand) * radius;
			const float cy = playerPos.y + Sin(cand) * radius;
			const float roof = SampleRoofZ(cx, cy);
			if (roof > preferredRoofMax)
				continue;
			const float cz = Max(playerPos.z + height, (roof > -500.0f) ? (roof + 10.0f) : (playerPos.z + height));
			if (CWorld::GetIsLineOfSightClear(CVector(cx, cy, cz), targetPos,
			        true, false, false, true, false, true))
				return d;
		}
	}
	return defaultDir;
}

void UpdatePolMavGunship(int numHelisRequired)
{
	const uint32 now = CTimer::GetTimeInMilliseconds();
	if (CReplay::IsPlayingBack())
		return;

	CAutomobile *heli = ManagedGunship();

	// Highest priority (before cutscene check): release immediately whenever player enters the aircraft
	if (heli && (g_gunship.releaseToPlayer || IsPlayerInVehicle(heli))) {
		ReleaseGunshipToPlayer(heli);
		return;
	}

	const bool playerInAir = IsPlayerInAircraft();
	if (playerInAir)
		numHelisRequired = 0;

	if (g_gunship.state == GUNSHIP_INACTIVE) {
		// Block spawn only inside standalone interiors or underground; allow spawn over PlayerNoRain overhangs/bridges
		if (!CCutsceneMgr::IsRunning() && !CGame::IsInInterior() && FindPlayerCoors().z >= -2.0f &&
		    numHelisRequired > 0 && now > CHeli::TestForNewRandomHelisTimer) {
			if (SpawnPolMavGunship())
				CHeli::TestForNewRandomHelisTimer = now + 15000u;
		}
		return;
	}

	if (!heli) {
		DestroyGunship(false);
		CHeli::TestForNewRandomHelisTimer = now + 25000u;
		return;
	}

	CPed *pilot = SeatedCrew(heli, 0);
	CPed *copilot = SeatedCrew(heli, 1);
	CPed *gunner = g_gunship.gunnerRef >= 0 ? CPools::GetPed(g_gunship.gunnerRef) : nil;

	if (g_gunship.gunnerRef >= 0 && (!gunner || gunner->DyingOrDead() || gunner->m_attachedTo != heli)) {
		if (gunner && !gunner->IsPlayer() && !gunner->bInVehicle &&
		    (!gunner->m_attachedTo || gunner->m_attachedTo == heli)) {
			if (gunner->m_attachedTo == heli)
				gunner->DettachPedFromEntity();
			if (!gunner->DyingOrDead()) {
				gunner->ClearDuck(true);
				gunner->bCrouchWhenShooting = false;
				gunner->bStopAndShoot = false;
				gunner->bKindaStayInSamePlace = false;
			}
			if (IsOwnedGunshipCrewPed(gunner))
				gunner->CharCreatedBy = RANDOM_CHAR;
		}
		g_gunship.gunnerRef = -1;
		g_gunship.gunnerLost = true; // Gunner lost: pull up and fly away, respawn full crew after 22 s
		gunner = nil;
	}

	const CVector playerPos = FindPlayerCoors();
	const CVector heliPos = heli->GetPosition();
	const float dist2D = (playerPos - heliPos).Magnitude2D();
	const CVector2D playerVel2D(FindPlayerSpeed().x, FindPlayerSpeed().y);
	const float playerSpeed2D = playerVel2D.Magnitude();
	const bool playerDriving = (FindPlayerVehicle() != nil) && !playerInAir && (playerSpeed2D > 0.08f);

	if (g_gunship.state == GUNSHIP_WRECK_CLEANUP) {
		FinishWreckGunner(heli);
		if (now >= g_gunship.stateTimer || dist2D > 130.0f)
			DestroyGunship(true);
		return;
	}

	const bool crewDown = IsCrewPedDown(pilot) && IsCrewPedDown(copilot);
	const bool damagedOut = heli->m_fHealth <= 250.0f || heli->GetStatus() == STATUS_WRECKED ||
	                        heli->bRenderScorched || heli->m_pCarFire != nil || heli->bHeliDestroyed ||
	                        heli->m_nBombTimer != 0;

	if (g_gunship.state != GUNSHIP_CRASHING && (damagedOut || crewDown)) {
		bool byPlayer = false;
		if (heli->m_nBombTimer != 0)
			byPlayer = IsPlayerAttacker(heli->m_pBlowUpEntity);
		else if (heli->m_pCarFire && heli->m_pCarFire->m_bIsOngoing &&
		         !heli->m_pCarFire->m_bIsScriptFire && heli->m_pCarFire->m_pEntity == heli)
			byPlayer = IsPlayerAttacker(heli->m_pCarFire->m_pSource);
		BeginGunshipCrash(byPlayer); // Unattributed damage defaults to non-player without reading stale hit history
	}

	if (g_gunship.state == GUNSHIP_CRASHING) {
		FinishWreckGunner(heli);
		heli->AutoPilot.m_nCarMission = MISSION_HELI_LAND;
		heli->bHeliDestroyed = true;
		heli->m_fHealth = Min(heli->m_fHealth, 240.0f);
		if (heli->bRenderScorched || heli->GetStatus() == STATUS_WRECKED || now >= g_gunship.stateTimer) {
			if (heli->GetStatus() != STATUS_WRECKED) {
				// Only manager-initiated crash uses latched crashByPlayer; vanilla nil culprit never claims credit
				heli->BlowUpCar(g_gunship.crashByPlayer ? (CEntity *)FindPlayerPed() : nil);
			} else {
				// Wrecked externally without explosion event: clean up without spurious credit
				g_gunship.state = GUNSHIP_WRECK_CLEANUP;
				g_gunship.stateTimer = now + 10000u;
				CHeli::TestForNewRandomHelisTimer = now + 50000u;
			}
		}
		return;
	}

	if (CCutsceneMgr::IsRunning()) {
		if (gunner && gunner->m_objective != OBJECTIVE_NONE) {
			gunner->ClearObjective();
			gunner->SetIdle();
		}
		return;
	}

	// Keep cabin attachment trim & kneeling stance synced (supports live DebugMenu tuning)
	if (gunner && !gunner->DyingOrDead()) {
		gunner->m_vecAttachOffset = ResolveGunnerAttachOffset(heli);
		if (g_gunnerKneelInCabin) {
			gunner->bCrouchWhenShooting = true;
			if (!gunner->bIsDucking || gunner->m_duckTimer < now + 10000u)
				gunner->SetDuck(60000, true);
		} else if (gunner->bIsDucking) {
			gunner->ClearDuck(true);
			gunner->bCrouchWhenShooting = false;
		}
	}

	// Only fly away on wanted drop, player in aircraft, 3 s in true interior, or gunner loss; never leave for overhangs/bridges (PlayerNoRain)
	if (CGame::IsInInterior()) {
		if (!g_gunship.interiorSince)
			g_gunship.interiorSince = now;
	} else {
		g_gunship.interiorSince = 0;
	}
	const bool inInteriorTooLong = g_gunship.interiorSince != 0 && (now - g_gunship.interiorSince >= kGunshipInteriorLeaveMs);
	const bool hardLeave = (numHelisRequired <= 0) || playerInAir || inInteriorTooLong || g_gunship.gunnerLost;
	if (hardLeave) {
		if (g_gunship.state != GUNSHIP_FLY_AWAY) {
			g_gunship.stateTimer = now + kGunshipFlyAwayMaxMs;
			g_gunship.turn = PolMavTurn{};
		}
		g_gunship.state = GUNSHIP_FLY_AWAY;
	} else if (g_gunship.state == GUNSHIP_FLY_AWAY) {
		// Cancel non-gunner-loss fly-away and re-engage if player steps back out or regains wanted level
		g_gunship.state = (dist2D < 52.0f) ? GUNSHIP_ORBIT : GUNSHIP_CHASE;
		g_gunship.stateTimer = 0;
		g_gunship.turn = PolMavTurn{};
		g_gunship.orbitAngle = CGeneral::GetATanOfXY(heliPos.x - playerPos.x, heliPos.y - playerPos.y);
		g_gunship.losBlockedSince = 0;
		g_gunship.hasShotWindow = true;
	}

	if (g_gunship.state == GUNSHIP_FLY_AWAY) {
		g_gunship.searchLightIntensity = 0.0f;
		if (g_gunship.stateTimer == 0)
			g_gunship.stateTimer = now + kGunshipFlyAwayMaxMs;
		if (gunner && gunner->m_objective != OBJECTIVE_NONE) {
			gunner->ClearObjective();
			gunner->SetIdle();
		}
		heli->ClearHeliOrientation();
		CVector2D awayDir(heliPos.x - playerPos.x, heliPos.y - playerPos.y);
		if (awayDir.MagnitudeSqr() > 1.0f) {
			awayDir.Normalise();
		} else {
			awayDir = CVector2D(heli->GetForward().x, heli->GetForward().y);
			if (awayDir.MagnitudeSqr() > 0.01f)
				awayDir.Normalise();
			else
				awayDir = CVector2D(0.0f, 0.0f);
		}
		CVector flyGoal(heliPos.x + awayDir.x * 40.0f, heliPos.y + awayDir.y * 40.0f, 175.0f);
		SteerAroundBuildings(heli, playerPos, flyGoal);
		const float flyCeilZ = SampleCeilingAboveZ(heliPos.x, heliPos.y, heliPos.z, 35.0f);
		if (flyCeilZ < 1e8f) {
			const float flyCapZ = flyCeilZ - 3.5f;
			flyGoal.z = Min(heliPos.z, flyCapZ);
			if (heliPos.z >= flyCapZ && heli->m_vecMoveSpeed.z > 0.0f)
				heli->m_vecMoveSpeed.z = 0.0f;
		}
		heli->TellHeliToGoToCoors(flyGoal.x, flyGoal.y, flyGoal.z, 55);
		if (heliPos.z > 145.0f || dist2D > 240.0f || (int32)(now - g_gunship.stateTimer) >= 0) {
			const bool wasGunnerLost = g_gunship.gunnerLost;
			DestroyGunship(true);
			CHeli::TestForNewRandomHelisTimer = now + (wasGunnerLost ? 22000u : 15000u);
		}
		return;
	}

	// High-speed car evasion > 220 m for 4 s -> despawn and fast-respawn ahead (after hardLeave so 22 s / 15 s cooldowns win)
	if (playerDriving && dist2D > 220.0f) {
		if (!g_gunship.farSince)
			g_gunship.farSince = now;
		else if (now - g_gunship.farSince > 4000u) {
			DestroyGunship(true);
			CHeli::TestForNewRandomHelisTimer = now + 8000u;
			return;
		}
	} else {
		g_gunship.farSince = 0;
	}

	// Sample building/object LOS every 350 ms to drive flank-search -> overhead-loiter cover tactics
	if (g_gunship.lastLosCheckTime == 0 || now - g_gunship.lastLosCheckTime >= 350u) {
		g_gunship.lastLosCheckTime = now;
		const CVector fromPos = gunner ? (gunner->GetPosition() + CVector(0.0f, 0.0f, 0.25f)) : heliPos;
		const CVector toPos = playerPos + CVector(0.0f, 0.0f, 0.55f);
		g_gunship.hasShotWindow = CWorld::GetIsLineOfSightClear(fromPos, toPos,
			true, false, false, true, false, true);
		if (g_gunship.hasShotWindow) {
			g_gunship.losBlockedSince = 0;
			g_gunship.lastSeenPos = playerPos;
			g_gunship.flankDir = g_gunship.orbitDir;
		} else {
			if (!g_gunship.losBlockedSince)
				g_gunship.losBlockedSince = now;
			const bool flipReady = (g_gunship.orbitFlipCooldownUntil == 0) ||
			                       ((int32)(now - g_gunship.orbitFlipCooldownUntil) >= 0);
			if (now - g_gunship.losBlockedSince < kGunshipFlankSearchMs && flipReady)
				g_gunship.flankDir = FindOrbitLosDirection(playerPos, kOrbitRadius, kOrbitHeight,
					g_gunship.orbitAngle, g_gunship.orbitDir);
		}
	}
	const uint32 blockedMs = (!g_gunship.hasShotWindow && g_gunship.losBlockedSince) ? (now - g_gunship.losBlockedSince) : 0u;

	if (gunner) {
		const bool holdFire = FindPlayerPed()->DyingOrDead() || FindPlayerPed()->m_nPedState == PED_ARRESTED ||
		                      FindPlayerPed()->m_pWanted->IsIgnored() || blockedMs >= kGunshipBlindHoldFireMs;
		if (holdFire) {
			if (gunner->m_objective != OBJECTIVE_NONE) {
				gunner->ClearObjective();
				gunner->SetIdle();
			}
		} else if (gunner->m_objective != OBJECTIVE_KILL_CHAR_ON_FOOT || gunner->m_pedInObjective != FindPlayerPed()) {
			gunner->SetObjective(OBJECTIVE_KILL_CHAR_ON_FOOT, FindPlayerPed());
		}
	}

	// Behavior mode selection: chase / broadside car escort / high-altitude orbit
	if (playerDriving) {
		g_gunship.state = GUNSHIP_ESCORT_CAR;
	} else if (g_gunship.state == GUNSHIP_ESCORT_CAR) {
		g_gunship.state = (dist2D < 58.0f) ? GUNSHIP_ORBIT : GUNSHIP_CHASE;
		g_gunship.orbitAngle = CGeneral::GetATanOfXY(heliPos.x - playerPos.x, heliPos.y - playerPos.y);
		g_gunship.orbitDir = (kGunnerSide == 3) ? -1.0f : 1.0f;
		g_gunship.orbitFlipCooldownUntil = 0;
	}

	if (g_gunship.state == GUNSHIP_CHASE && dist2D < 52.0f) {
		g_gunship.state = GUNSHIP_ORBIT;
		g_gunship.orbitAngle = CGeneral::GetATanOfXY(heliPos.x - playerPos.x, heliPos.y - playerPos.y);
		g_gunship.orbitDir = (kGunnerSide == 3) ? -1.0f : 1.0f;
		g_gunship.orbitFlipCooldownUntil = 0;
	} else if (g_gunship.state == GUNSHIP_ORBIT && dist2D > 75.0f) {
		g_gunship.state = GUNSHIP_CHASE;
	}

	// Goal selection, building avoidance, altitude clearance & speed compensation
	CVector goal = playerPos;
	float desiredZ = playerPos.z + kOrbitHeight;
	float wantSpeed = 0.42f;
	bool faceBroadside = (dist2D < 68.0f);

	if (g_gunship.state == GUNSHIP_ESCORT_CAR) {
		CVector2D fwd = playerVel2D;
		fwd.Normalise();
		const CVector2D side = (kGunnerSide == 3) ? CVector2D(-fwd.y, fwd.x) : CVector2D(fwd.y, -fwd.x);
		const float leadDist = Clamp(playerSpeed2D * 70.0f, 22.0f, 58.0f);
		static const float kSideDists[] = { 30.0f, 18.0f, 0.0f };
		goal.x = playerPos.x + fwd.x * leadDist;
		goal.y = playerPos.y + fwd.y * leadDist;
		for (float sd : kSideDists) {
			const float cx = playerPos.x + fwd.x * leadDist + side.x * sd;
			const float cy = playerPos.y + fwd.y * leadDist + side.y * sd;
			if (SampleRoofZ(cx, cy) <= playerPos.z + 24.0f) {
				goal.x = cx;
				goal.y = cy;
				break;
			}
		}
		desiredZ = playerPos.z + 19.0f;
		wantSpeed = playerSpeed2D + Clamp((goal - heliPos).Magnitude2D() * 0.005f, 0.10f, 0.38f);
		faceBroadside = (dist2D < 78.0f);
	} else if (g_gunship.state == GUNSHIP_ORBIT) {
		const bool searchingAngle = !g_gunship.hasShotWindow && blockedMs < kGunshipFlankSearchMs;
		const bool loiteringOverhead = !g_gunship.hasShotWindow && blockedMs >= kGunshipFlankSearchMs;
		const float defaultDir = (kGunnerSide == 3) ? -1.0f : 1.0f;
		float &activeDir = searchingAngle ? g_gunship.flankDir : g_gunship.orbitDir;
		PickClearOrbitGoal(heli, playerPos, g_gunship.orbitAngle, activeDir, !searchingAngle, now, goal);
		desiredZ = playerPos.z + kOrbitHeight;
		wantSpeed = searchingAngle ? 0.44f : (loiteringOverhead ? 0.30f : 0.34f);
		if (activeDir != defaultDir)
			faceBroadside = false;
	} else { // GUNSHIP_CHASE
		desiredZ = playerPos.z + 24.0f;
		wantSpeed = 0.65f;
		faceBroadside = false;
	}

	// Probe below heli/ahead (never catch overhead bridges) and goal roof using locals to avoid Max() double-eval
	const CVector aheadPos = heliPos + heli->GetMoveSpeed() * 32.0f;
	const float underHeliZ = SampleGroundBelowZ(heliPos.x, heliPos.y, heliPos.z);
	const float underAheadZ = SampleGroundBelowZ(aheadPos.x, aheadPos.y, heliPos.z + 4.0f);
	const float initGoalZ = SampleRoofZ(goal.x, goal.y);
	float floorZ = Max(underHeliZ, underAheadZ);
	floorZ = Max(floorZ, initGoalZ);
	const float baseZ = Clamp(desiredZ, playerPos.z + 12.0f, playerPos.z + 34.0f);
	goal.z = (floorZ > -500.0f) ? Max(baseZ, floorZ + 10.0f) : baseZ;

	const float origGoalX = goal.x;
	const float origGoalY = goal.y;
	SteerAroundBuildings(heli, playerPos, goal);
	AvoidNearbyTrees(heli, playerPos, goal);
	const bool deflectedByWall = Abs(goal.x - origGoalX) > 0.5f || Abs(goal.y - origGoalY) > 0.5f;

	// A06: If detour/backoff changed target XY, re-sample final endpoint roof so low platforms are never clipped
	if (deflectedByWall) {
		const float finalGoalRoofZ = SampleRoofZ(goal.x, goal.y);
		if (finalGoalRoofZ > -500.0f) {
			const float minGoalZ = finalGoalRoofZ + 10.0f;
			goal.z = Max(goal.z, minGoalZ);
		}
	}

	// A05: Respect overhead bridges/overhangs so goal & vertical velocity never slam upward into a ceiling
	const float overheadCeilZ = SampleCeilingAboveZ(heliPos.x, heliPos.y, heliPos.z, 12.0f);
	if (overheadCeilZ < 1e8f) {
		const float ceilCapZ = overheadCeilZ - 3.5f;
		goal.z = Min(goal.z, ceilCapZ);
		if (heliPos.z >= ceilCapZ && heli->m_vecMoveSpeed.z > 0.0f)
			heli->m_vecMoveSpeed.z = 0.0f;
	}

	// Release broadside lock whenever detouring or nose points within 15 m of a building so nose turns cleanly away
	bool noseNearWall = deflectedByWall;
	if (!noseNearWall && faceBroadside) {
		CVector noseFwd = heli->GetForward();
		noseFwd.z = 0.0f;
		if (noseFwd.MagnitudeSqr() > 0.01f) {
			noseFwd.Normalise();
			CEntity *prevIgnore = CWorld::pIgnoreEntity;
			CWorld::pIgnoreEntity = heli;
			noseNearWall = !CWorld::GetIsLineOfSightClear(heliPos, heliPos + noseFwd * 15.0f,
				true, false, false, false, false, false);
			CWorld::pIgnoreEntity = prevIgnore;
		}
	}

	if (faceBroadside && !noseNearWall && dist2D > 1.0f) {
		const float theta = CGeneral::GetATanOfXY(playerPos.x - heliPos.x, playerPos.y - heliPos.y);
		float orient = theta + ((kGunnerSide == 3) ? (1.5f * PI) : (0.5f * PI));
		while (orient >= TWOPI) orient -= TWOPI;
		heli->SetHeliOrientation(orient);
	} else {
		heli->ClearHeliOrientation();
	}

	const float distToGoal = (goal - heliPos).Magnitude2D();
	const uint8 cruiseSpeed = ComputeCompensatedHeliSpeed(wantSpeed, distToGoal);
	heli->TellHeliToGoToCoors(goal.x, goal.y, goal.z, cruiseSpeed);

	// Searchlight & police radio callouts (lock light onto lastSeenPos while occluded; snap back on peek)
	const CVector lightTarget = g_gunship.hasShotWindow ? playerPos : g_gunship.lastSeenPos;
	const float lerp = Min(1.0f, (g_gunship.hasShotWindow ? 3.0f : 1.5f) * CTimer::GetTimeStepInSeconds());
	g_gunship.searchLightX += (lightTarget.x - g_gunship.searchLightX) * lerp;
	g_gunship.searchLightY += (lightTarget.y - g_gunship.searchLightY) * lerp;
	g_gunship.searchLightIntensity = (dist2D < 65.0f) ? 1.0f : Max(0.0f, 1.0f - (dist2D - 65.0f) / 25.0f);

	if (g_gunship.hasShotWindow && g_gunship.searchLightIntensity > 0.85f && now > g_gunship.shoutTimer) {
		DMAudio.PlayOneShot(heli->m_audioEntityId, SOUND_PED_HELI_PLAYER_FOUND, 0.0f);
		g_gunship.shoutTimer = now + 5000u + (CGeneral::GetRandomNumber() & 0xFFF);
	}
}

void PreRenderPolMavGunshipLights()
{
	if (g_gunship.state != GUNSHIP_CHASE && g_gunship.state != GUNSHIP_ORBIT &&
	    g_gunship.state != GUNSHIP_ESCORT_CAR)
		return;
	CAutomobile *heli = ManagedGunship();
	if (!heli)
		return;

	if (g_gunship.searchLightIntensity > 0.0f) {
		CVector shadowPos(g_gunship.searchLightX, g_gunship.searchLightY, heli->GetPosition().z);
		const uint8 c = (uint8)(80.0f * g_gunship.searchLightIntensity);
		CShadows::StoreShadowToBeRendered(SHADOWTYPE_ADDITIVE, gpShadowExplosionTex, &shadowPos,
			6.0f, 0.0f, 0.0f, -6.0f, c, c, c, c, 65.0f, true, 1.0f, nil, false);

		const CVector front = heli->GetMatrix() * CVector(0.0f, 3.6f, -0.6f);
		CVector toCam = TheCamera.GetPosition() - front;
		toCam.Normalise();
		const float intensity = g_gunship.searchLightIntensity * sq(CTimeCycle::GetSpriteBrightness());
		const bool facingCam = DotProduct(toCam, TheCamera.GetForward()) < -0.8f;
		const uint8 b = (uint8)Min(255.0f, (facingCam ? 255.0f : 200.0f) * intensity);
		CCoronas::RegisterCorona((uintptr)heli + 0x400, b, b, b, 255,
			front, facingCam ? 9.0f : 7.0f, 80.0f, CCoronas::TYPE_STAR,
			CCoronas::FLARE_HEADLIGHTS, CCoronas::REFLECTION_OFF, CCoronas::LOSCHECK_OFF, CCoronas::STREAK_OFF, 0.0f);
	}

	const CVector back = heli->GetMatrix() * CVector(0.0f, -7.2f, 1.2f);
	const uint8 red = (CTimer::GetTimeInMilliseconds() & 0x100) ? 255 : 0;
	CCoronas::RegisterCorona((uintptr)heli + 0x402, red, 0, 0, 255,
		back, 1.0f, 80.0f, CCoronas::TYPE_STAR,
		CCoronas::FLARE_NONE, CCoronas::REFLECTION_OFF, CCoronas::LOSCHECK_OFF, CCoronas::STREAK_OFF, 0.0f);
}
} // namespace

void
CHeli::InitHelis(void)
{
	int i;

	NumRandomHelis = 0;
	TestForNewRandomHelisTimer = 0;
	CatalinaHeliOn = false;
	ScriptHeliOn = false;
	for(i = 0; i < NUM_HELIS; i++)
		pHelis[i] = nil;

	((CVehicleModelInfo*)CModelInfo::GetModelInfo(MI_CHOPPER))->SetColModel(&CTempColModels::ms_colModelPed1);
	g_gunship = PolMavGunship{};
	g_gunshipReplay = PolMavGunship{};
}

CHeli*
CHeli::GenerateHeli(bool catalina)
{
	CHeli *heli;
	CVector heliPos;
	int i;

	if(catalina)
		assert(0 && "can't create catalina's heli");
	else
		heli = new CHeli(MI_CHOPPER, PERMANENT_VEHICLE);

	if(catalina)
		heliPos = CVector(-224.0f, 201.0f, 83.0f);
	else{
		heliPos = FindPlayerCoors();
		float angle = (float)(CGeneral::GetRandomNumber() & 0xFF)/0x100 * 6.28f;
		heliPos.x += 250.0f*Sin(angle);
		heliPos.y += 250.0f*Cos(angle);
		if(heliPos.x < -2000.0f-400.0f || heliPos.x > 2000.0f-400.0f || heliPos.y < -2000.0f || heliPos.y > 2000.0f){
			heliPos = FindPlayerCoors();
			heliPos.x -= 250.0f*Sin(angle);
			heliPos.y -= 250.0f*Cos(angle);
		}
		heliPos.z += 50.0f;
	}
	heli->GetMatrix().SetTranslate(heliPos);
	if(catalina)
		heli->GetMatrix().SetRotateZOnly(DEGTORAD(270.0f));	// game actually uses 3.14 here

	heli->SetStatus(STATUS_ABANDONED);
	heli->bIsLocked = true;

	int id = -1;
	bool found = false;
	while(!found){
		id++;
		found = true;
		for(i = 0; i < 4; i++)
			if(pHelis[i] && pHelis[i]->m_nHeliId == id)
				found = false;
	}
	heli->m_nHeliId = id;

	CWorld::Add(heli);

	return heli;
}

void
CHeli::UpdateHelis(void)
{
	int i, j;

	// Spawn new police helis
	const int wantedHelis =
#ifdef FIX_BUGS
		CReplay::IsPlayingBack() ? 0 :
#endif
		FindPlayerPed()->m_pWanted->NumOfHelisRequired();
	// Gunship distinguishes standalone interiors from overhangs; do not disperse on PlayerNoRain()
	UpdatePolMavGunship(wantedHelis);
	int numHelisRequired = (CCullZones::PlayerNoRain() || CGame::IsInInterior()) ? 0 : wantedHelis;

	// Handle script heli
	if(ScriptHeliOn){
		if(CStreaming::HasModelLoaded(MI_CHOPPER) && pHelis[HELI_SCRIPT] == nil){
			pHelis[HELI_SCRIPT] = GenerateHeli(false);
			pHelis[HELI_SCRIPT]->m_heliType = HELI_TYPE_SCRIPT;
		}else
			CStreaming::RequestModel(MI_CHOPPER, 0);
	}else{
		if(pHelis[HELI_SCRIPT])
			pHelis[HELI_SCRIPT]->m_heliStatus = HELI_STATUS_FLY_AWAY;
	}

	// Delete helis that we no longer need
	for(i = 0; i < NUM_HELIS; i++)
		if(pHelis[i] && pHelis[i]->m_heliStatus == HELI_STATUS_FLY_AWAY && pHelis[i]->GetPosition().z > 150.0f){
			CWorld::Remove(pHelis[i]);
			delete pHelis[i];
			pHelis[i] = nil;
			if(i != HELI_SCRIPT && i != HELI_CATALINA)
				NumRandomHelis--;
		}

	// Handle explosions
	for(i = 0; i < NUM_HELIS; i++){
		if(pHelis[i] && pHelis[i]->m_heliStatus == HELI_STATUS_SHOT_DOWN && CTimer::GetTimeInMilliseconds() > pHelis[i]->m_nExplosionTimer){
			// Second part of explosion
			static int nFrameGen;
			CRGBA colors[8];

			TheCamera.CamShake(0.7f, pHelis[i]->GetPosition().x, pHelis[i]->GetPosition().y, pHelis[i]->GetPosition().z);

			colors[0] = CRGBA(0, 0, 0, 255);
			colors[1] = CRGBA(224, 224, 224, 255);
			colors[2] = CRGBA(0, 0, 0, 255);
			colors[3] = CRGBA(0, 0, 0, 255);
			colors[4] = CRGBA(66, 162, 252, 255);
			colors[5] = CRGBA(0, 0, 0, 255);
			colors[6] = CRGBA(0, 0, 0, 255);
			colors[7] = CRGBA(0, 0, 0, 255);

			CVector pos = pHelis[i]->GetPosition();
			CVector dir;
			for(j = 0; j < 40; j++){
				dir.x = CGeneral::GetRandomNumberInRange(-2.0f, 2.0f);
				dir.y = CGeneral::GetRandomNumberInRange(-2.0f, 2.0f);
				dir.z = CGeneral::GetRandomNumberInRange(0.0f, 2.0f);
				int rotSpeed = CGeneral::GetRandomNumberInRange(10, 30);
				if(CGeneral::GetRandomNumber() & 1)
					rotSpeed = -rotSpeed;
				int f = ++nFrameGen & 3;
				CParticle::AddParticle(PARTICLE_HELI_DEBRIS, pos, dir,
					nil, CGeneral::GetRandomNumberInRange(0.1f, 1.0f),
					colors[nFrameGen&7], rotSpeed, 0, f, 0);
			}

			CExplosion::AddExplosion(pHelis[i], nil, EXPLOSION_HELI, pos, 0);

			pHelis[i]->SpawnFlyingComponent(HELI_SKID_LEFT);
			pHelis[i]->SpawnFlyingComponent(HELI_SKID_RIGHT);
			pHelis[i]->SpawnFlyingComponent(HELI_TOPROTOR);

			CDarkel::RegisterCarBlownUpByPlayer(pHelis[i]);
			CWorld::Remove(pHelis[i]);
			delete pHelis[i];
			pHelis[i] = nil;
			if(i != HELI_SCRIPT && i != HELI_CATALINA)
				NumRandomHelis--;
			if(i == HELI_CATALINA)
				CatalinaHasBeenShotDown = true;

			CStats::PeopleKilledByPlayer += 2;
			CStats::PedsKilledOfThisType[PEDTYPE_COP] += 2;
			CWorld::Players[CWorld::PlayerInFocus].m_nMoney += 250;
			pos = CWorld::Players[CWorld::PlayerInFocus].m_pPed->GetPosition();
			CWorld::Players[CWorld::PlayerInFocus].m_pPed->m_pWanted->RegisterCrime_Immediately(CRIME_SHOOT_HELI,
				pos, i + 19843, false);

			TestForNewRandomHelisTimer = CTimer::GetTimeInMilliseconds() + 50000;
		}else if(pHelis[i] && pHelis[i]->m_heliStatus == HELI_STATUS_SHOT_DOWN && CTimer::GetTimeInMilliseconds()+7000 > pHelis[i]->m_nExplosionTimer){
			// First part of explosion
			if(!pHelis[i]->bRenderScorched){
				pHelis[i]->SpawnFlyingComponent(HELI_BACKROTOR);
				pHelis[i]->SpawnFlyingComponent(HELI_TAIL);
				pHelis[i]->m_fAngularSpeed *= -2.5f;
				pHelis[i]->bRenderScorched = true;

				TheCamera.CamShake(0.4f, pHelis[i]->GetPosition().x, pHelis[i]->GetPosition().y, pHelis[i]->GetPosition().z);

				CVector pos = pHelis[i]->GetPosition() - 2.5f*pHelis[i]->GetForward();
				CExplosion::AddExplosion(pHelis[i], nil, EXPLOSION_HELI2, pos, 0);
			}else{
				float growth = Pow(1.03f, Min(CTimer::GetTimeStep(), 3.0f));
				pHelis[i]->m_fAngularSpeed = Clamp(pHelis[i]->m_fAngularSpeed * growth, -0.8f, 0.8f);
			}
		}
	}

	// Find police helis to remove
	for(i = 0; i < 2; i++)
		if(pHelis[i] && pHelis[i]->m_heliStatus != HELI_STATUS_FLY_AWAY && pHelis[i]->m_heliStatus != HELI_STATUS_SHOT_DOWN){
			if(numHelisRequired > 0)
				numHelisRequired--;
			else
				pHelis[i]->m_heliStatus = HELI_STATUS_FLY_AWAY;
		}

	// Remove all helis if in a tunnel or under water
	if(FindPlayerCoors().z < - 2.0f)
		for(i = 0; i < NUM_HELIS; i++)
			if(pHelis[i] && pHelis[i]->m_heliStatus != HELI_STATUS_SHOT_DOWN)
				pHelis[i]->m_heliStatus = HELI_STATUS_FLY_AWAY;
}

void
CHeli::SpecialHeliPreRender(void)
{
	int i;
	for(i = 0; i < NUM_HELIS; i++)
		if(pHelis[i])
			pHelis[i]->PreRenderAlways();
	PreRenderPolMavGunshipLights();
}

static void
TriggerHeliShotDown(CHeli *heli, uint32 delayMs, bool bCanFinishAlreadyDown)
{
	if(!heli || !heli->bCanBeDamaged)
		return;

	uint32 now = CTimer::GetTimeInMilliseconds();
	if(heli->m_heliStatus != HELI_STATUS_SHOT_DOWN){
		heli->m_fAngularSpeed = CGeneral::GetRandomTrueFalse() ? 0.05f : -0.05f;
		heli->m_heliStatus = HELI_STATUS_SHOT_DOWN;
		heli->m_nShotDownTimeMs = now;
		heli->m_nExplosionTimer = now + delayMs;
		heli->m_fHealth = Min(heli->m_fHealth, 240.0f);
	}else if(bCanFinishAlreadyDown && now >= heli->m_nShotDownTimeMs + 250u){
		if(heli->m_nExplosionTimer > now)
			heli->m_nExplosionTimer = now;
	}
}

void
CHeli::BlowUpCar(CEntity *ent)
{
	if(!bCanBeDamaged)
		return;
	(void)ent;
	m_nBombTimer = 0;
	m_fHealth = 0.0f;
	TriggerHeliShotDown(this, 1800u, true);
}

bool
CHeli::TestRocketCollision(CVector *rocketPos, bool *newlyDowned)
{
	int i;
	bool hit = false;
	if(newlyDowned)
		*newlyDowned = false;

	for(i = 0; i < NUM_HELIS; i++){
		if(pHelis[i] && pHelis[i]->bCanBeDamaged && !pHelis[i]->bExplosionProof &&
		   (*rocketPos - pHelis[i]->GetPosition()).MagnitudeSqr() < sq(8.0f)){
			const bool wasDown = pHelis[i]->m_heliStatus == HELI_STATUS_SHOT_DOWN;
			TriggerHeliShotDown(pHelis[i], 1800u, true);
			if(newlyDowned && !wasDown && pHelis[i]->m_heliStatus == HELI_STATUS_SHOT_DOWN)
				*newlyDowned = true;
			hit = true;
		}
	}
	return hit;
}

CHeli *
CHeli::FindClosestBulletCollision(CVector *line0, CVector *line1, CVector *bulletPos)
{
	CHeli *bestHeli = nil;
	float bestDistToLine0 = 1e9f;
	CVector bestHit = *line1;

	for(int i = 0; i < NUM_HELIS; i++){
		if(pHelis[i] && !pHelis[i]->bBulletProof && CCollision::DistToLine(line0, line1, &pHelis[i]->GetPosition()) < 5.0f){
			float distToHeli = (pHelis[i]->GetPosition() - *line0).Magnitude();
			if(distToHeli < bestDistToLine0){
				bestDistToLine0 = distToHeli;
				bestHeli = pHelis[i];
				CVector line = (*line1 - *line0);
				float lineLength = Max(line.Magnitude(), 0.001f);
				bestHit = *line0 + line * Clamp(Max(1.0f, distToHeli - 5.0f) / lineLength, 0.0f, 1.0f);
			}
		}
	}
	if(bestHeli && bulletPos)
		*bulletPos = bestHit;
	return bestHeli;
}

void
CHeli::ApplyBulletDamage(CHeli *heli, int32 damage)
{
	if(!heli || !heli->bCanBeDamaged || heli->bBulletProof)
		return;

	heli->m_nBulletDamage += damage;

	uint32 shotDownThresh = (heli->m_heliType == HELI_TYPE_CATALINA) ? 400u : 700u;
	uint32 destroyThresh = shotDownThresh + 500u;
	if(heli->m_nBulletDamage > shotDownThresh){
		if(heli->m_heliStatus != HELI_STATUS_SHOT_DOWN){
			TriggerHeliShotDown(heli, 3500u, false);
		}else if(heli->m_nBulletDamage > destroyThresh){
			uint32 earlyExplode = CTimer::GetTimeInMilliseconds() + 200u;
			if(heli->m_nExplosionTimer > earlyExplode)
				heli->m_nExplosionTimer = earlyExplode;
		}
	}
}

bool
CHeli::TestBulletCollision(CVector *line0, CVector *line1, CVector *bulletPos, int32 damage)
{
	int i;
	bool hit = false;

	for(i = 0; i < NUM_HELIS; i++)
		if(pHelis[i] && !pHelis[i]->bBulletProof && CCollision::DistToLine(line0, line1, &pHelis[i]->GetPosition()) < 5.0f){
			// Find bullet position
			float distToHeli = (pHelis[i]->GetPosition() - *line0).Magnitude();
			CVector line = (*line1 - *line0);
			float lineLength = Max(line.Magnitude(), 0.001f);
			*bulletPos = *line0 + line * Clamp(Max(1.0f, distToHeli - 5.0f) / lineLength, 0.0f, 1.0f);

			ApplyBulletDamage(pHelis[i], damage);
			hit = true;
		}
	return hit;
}

bool
CHeli::TestSniperCollision(CVector *line0, CVector *line1)
{
	int i;
	bool hit = false;

	for(i = 0; i < NUM_HELIS; i++){
		if(pHelis[i] && !pHelis[i]->bBulletProof) {
			CVector pilotPos = pHelis[i]->GetMatrix() * CVector(-0.43f, 1.49f, 1.5f);
			if(CCollision::DistToLine(line0, line1, &pilotPos) < 0.8f){
				pHelis[i]->m_fAngularSpeed = CGeneral::GetRandomTrueFalse() ? 0.05f : -0.05f;
				pHelis[i]->m_heliStatus = HELI_STATUS_SHOT_DOWN;
				pHelis[i]->m_nExplosionTimer = CTimer::GetTimeInMilliseconds() + 9999999;
				pHelis[i]->m_numSwat = 0;

				hit = true;
			}
		}
	}
	return hit;
}

void CHeli::StartCatalinaFlyBy(void)
{
	CatalinaHeliOn = true;
	CatalinaHasBeenShotDown = false;
}

void
CHeli::RemoveCatalinaHeli(void)
{
	CatalinaHeliOn = false;
	if(pHelis[HELI_CATALINA]){
		CWorld::Remove(pHelis[HELI_CATALINA]);
		delete pHelis[HELI_CATALINA];
		pHelis[HELI_CATALINA] = nil;
	}
}

CHeli *CHeli::FindPointerToCatalinasHeli(void) { return pHelis[HELI_CATALINA]; }
void CHeli::CatalinaTakeOff(void) { pHelis[HELI_CATALINA]->m_pathState = 8; }
void CHeli::MakeCatalinaHeliFlyAway(void) { pHelis[HELI_CATALINA]->m_pathState = 12; }
bool CHeli::HasCatalinaBeenShotDown(void) { return CatalinaHasBeenShotDown; }

void CHeli::ActivateHeli(bool activate) { ScriptHeliOn = activate; }

void
CHeli::ShutdownGunship(void)
{
	DestroyGunship(true, true);
	g_gunshipReplay = PolMavGunship{};
}

CVehicle *
CHeli::GetGunshipVehicle(void)
{
	if (g_gunship.state == GUNSHIP_INACTIVE)
		return nil;
	CAutomobile *heli = ManagedGunship();
	return (heli && heli->bIsVisible && heli->m_rwObject) ? heli : nil;
}

bool
CHeli::IsManagedGunship(const CVehicle *veh)
{
	if (!veh || g_gunship.state == GUNSHIP_INACTIVE || g_gunship.releaseToPlayer)
		return false;
	CAutomobile *heli = ManagedGunship();
	return heli && veh == heli && !IsPlayerInVehicle(heli);
}

bool
CHeli::UsesPolMavStep(const CAutomobile *heli)
{
	if (!heli || CReplay::IsPlayingBack() || g_gunship.releaseToPlayer ||
	    heli != ManagedGunship() || heli->GetStatus() != STATUS_PHYSICS ||
	    heli->AutoPilot.m_nCarMission != MISSION_HELI_FLYTOCOORS ||
	    IsPlayerInVehicle(const_cast<CAutomobile *>(heli)))
		return false;
	return g_gunship.state == GUNSHIP_CHASE || g_gunship.state == GUNSHIP_ORBIT ||
	       g_gunship.state == GUNSHIP_ESCORT_CAR || g_gunship.state == GUNSHIP_FLY_AWAY;
}

CPed *
CHeli::GetGunshipGunner(const CVehicle *veh)
{
	if (!veh || g_gunship.releaseToPlayer || g_gunship.gunnerRef < 0)
		return nil;
	CAutomobile *heli = ManagedGunship();
	if (!heli || veh != heli)
		return nil;
	CPed *gunner = CPools::GetPed(g_gunship.gunnerRef);
	return (gunner && !gunner->DyingOrDead() && gunner->m_attachedTo == heli) ? gunner : nil;
}

bool
CHeli::IsGunshipGunner(const CPed *ped)
{
	return ped && ped->m_attachedTo && !g_gunship.releaseToPlayer && g_gunship.gunnerRef >= 0 &&
	       CPools::GetPed(g_gunship.gunnerRef) == ped && ped->m_attachedTo == ManagedGunship();
}

bool
CHeli::ClaimGunshipCrewDeath(const CPed *ped, CEntity *killer)
{
	CAutomobile *heli = ManagedGunship();
	if (!ped || !heli || g_gunship.releaseToPlayer || IsPlayerInVehicle(heli))
		return true;
	for (int i = 0; i < 2; ++i) {
		if (SeatedCrew(heli, i) != ped)
			continue;
		if (g_gunship.crewDeathClaimed[i])
			return false;
		g_gunship.crewDeathClaimed[i] = true;
		if (g_gunship.crewDeathClaimed[1 - i] || IsCrewPedDown(SeatedCrew(heli, 1 - i)))
			BeginGunshipCrash(IsPlayerAttacker(killer));
		break;
	}
	return true;
}

void
CHeli::NoteGunshipHullDamage(CVehicle *vehicle, float before, CEntity *source)
{
	if (!vehicle || before <= 250.f || vehicle->m_fHealth > 250.f ||
	    vehicle != ManagedGunship() || g_gunship.releaseToPlayer || IsPlayerInVehicle(vehicle))
		return;
	BeginGunshipCrash(IsPlayerAttacker(source));
}

CHeli::GunshipWreck
CHeli::OnGunshipBlowUp(CAutomobile *heli, CEntity *culprit)
{
	if (!heli || heli != ManagedGunship())
		return WRECK_UNMANAGED;
	if (g_gunship.releaseToPlayer || IsPlayerInVehicle(heli)) {
		g_gunship.releaseToPlayer = true;
		return WRECK_UNMANAGED;
	}
	if (g_gunship.wreckSettled)
		return WRECK_REPEAT;
	g_gunship.wreckSettled = true;
	g_gunship.crashByPlayer = IsPlayerAttacker(culprit); // Vanilla nil stays non-player; never guess last hit
	g_gunship.searchLightIntensity = 0.0f;
	g_gunship.state = GUNSHIP_WRECK_CLEANUP;
	const uint32 now = CTimer::GetTimeInMilliseconds();
	g_gunship.stateTimer = now + 10000u;
	TestForNewRandomHelisTimer = now + 50000u;
	if (!g_gunship.crashByPlayer)
		return WRECK_OTHER;
	CWorld::Players[CWorld::PlayerInFocus].m_nMoney += 250;
	FindPlayerPed()->m_pWanted->RegisterCrime_Immediately(CRIME_SHOOT_HELI, FindPlayerCoors(), 19843, false);
	return WRECK_PLAYER;
}

bool
CHeli::AccountGunshipWreckPed(CVehicle *vehicle, CPed *ped)
{
	if (!vehicle || vehicle != ManagedGunship() || !g_gunship.wreckSettled || g_gunship.releaseToPlayer)
		return false; // Caller performs normal ped kill registration
	if (IsCrewPedDown(ped) || !ClaimGunshipCrewDeath(ped, g_gunship.crashByPlayer ? FindPlayerPed() : nil))
		return true; // Already claimed or dying; caller still runs vanilla death cleanup
	if (g_gunship.crashByPlayer)
		CDarkel::RegisterKillByPlayer(ped, WEAPONTYPE_EXPLOSION);
	else
		CDarkel::RegisterKillNotByPlayer(ped, WEAPONTYPE_EXPLOSION);
	return true;
}

void
CHeli::SaveGunshipsForReplay(void)
{
	g_gunshipReplay = g_gunship;
	g_gunship = PolMavGunship{};
}

void
CHeli::RestoreGunshipsAfterReplay(void)
{
	g_gunship = g_gunshipReplay;
	g_gunship.turn = PolMavTurn{};
	g_gunshipReplay = PolMavGunship{};
	if (g_gunship.state == GUNSHIP_INACTIVE)
		return;

	CAutomobile *heli = ManagedGunship();
	if (!heli) {
		DestroyGunship(false);
		TestForNewRandomHelisTimer = CTimer::GetTimeInMilliseconds() + 25000u;
		return;
	}
	if (g_gunship.releaseToPlayer || IsPlayerInVehicle(heli)) {
		ReleaseGunshipToPlayer(heli);
		return;
	}
	if (g_gunship.pilotRef >= 0 && !CPools::GetPed(g_gunship.pilotRef))
		g_gunship.pilotRef = -1;
	if (g_gunship.copilotRef >= 0 && !CPools::GetPed(g_gunship.copilotRef))
		g_gunship.copilotRef = -1;
	if (g_gunship.gunnerRef >= 0 && !CPools::GetPed(g_gunship.gunnerRef)) {
		g_gunship.gunnerRef = -1;
		g_gunship.gunnerLost = true;
	}

	if (heli->GetStatus() != STATUS_WRECKED && !heli->bRenderScorched && !heli->bHeliDestroyed)
		ConfigureGunshipDoors(heli);
}

#ifdef DEBUGMENU
void
CHeli::RegisterGunshipDebugMenu(void)
{
	auto syncActiveGunner = []() {
		if (CAutomobile *heli = ManagedGunship())
			if (CPed *gunner = CHeli::GetGunshipGunner(heli))
				gunner->m_vecAttachOffset = ResolveGunnerAttachOffset(heli);
	};
	DebugMenuAddVar("Police Gunship", "Cabin Trim X (Out)", &g_gunnerCabinTrim.x, syncActiveGunner, 0.02f, -0.60f, 0.80f);
	DebugMenuAddVar("Police Gunship", "Cabin Trim Y (Fwd)", &g_gunnerCabinTrim.y, syncActiveGunner, 0.02f, -1.00f, 1.00f);
	DebugMenuAddVar("Police Gunship", "Cabin Trim Z (Up)", &g_gunnerCabinTrim.z, syncActiveGunner, 0.02f, -0.80f, 0.80f);
	DebugMenuAddVarBool8("Police Gunship", "Kneel In Cabin", &g_gunnerKneelInCabin, nil);
	DebugMenuAddCmd("Police Gunship", "Reset Cabin Trim", []() {
		g_gunnerCabinTrim = CVector(0.200f, 0.360f, 0.650f);
		g_gunnerKneelInCabin = true;
		if (CAutomobile *heli = ManagedGunship())
			if (CPed *gunner = CHeli::GetGunshipGunner(heli))
				gunner->m_vecAttachOffset = ResolveGunnerAttachOffset(heli);
	});
}
#endif

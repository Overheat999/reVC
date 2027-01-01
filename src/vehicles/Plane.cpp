#include "common.h"
#include "main.h"

#include "General.h"
#include "CutsceneMgr.h"
#include "ModelIndices.h"
#include "FileMgr.h"
#include "MapMode.h"
#include "Streaming.h"
#include "Replay.h"
#include "Camera.h"
#include "DMAudio.h"
#include "Wanted.h"
#include "Coronas.h"
#include "Particle.h"
#include "Explosion.h"
#include "Fluff.h"
#include "World.h"
#include "HandlingMgr.h"
#include "Heli.h"
#include "Plane.h"
#include "MemoryHeap.h"

CPlaneNode *pPathNodes;
CPlaneNode *pPath2Nodes;
CPlaneNode *pPath3Nodes;
CPlaneNode *pPath4Nodes;
int32 NumPathNodes;
int32 NumPath2Nodes;
int32 NumPath3Nodes;
int32 NumPath4Nodes;
float TotalLengthOfFlightPath;
float TotalLengthOfFlightPath2;
float TotalLengthOfFlightPath3;
float TotalLengthOfFlightPath4;
float TotalDurationOfFlightPath;
float TotalDurationOfFlightPath2;
float TotalDurationOfFlightPath3;
float TotalDurationOfFlightPath4;
float LandingPoint;
float TakeOffPoint;
CPlaneInterpolationLine aPlaneLineBits[6];

float PlanePathPosition[3];
float OldPlanePathPosition[3];
float PlanePathSpeed[3];
float PlanePath2Position[5];
float PlanePath3Position[4];
float PlanePath2Speed[5];
float PlanePath3Speed[4];
static float s_airtrainFireControlMps[3];

CVector
CPlane::GetFireControlVelocityMps(void)
{
	if(GetModelIndex() == MI_AIRTRAIN && m_nPlaneId >= 0 && m_nPlaneId < 3)
		return GetForward() * s_airtrainFireControlMps[m_nPlaneId];
	if(GetModelIndex() == MI_DEADDODO && m_nPlaneId >= 0 && m_nPlaneId < 5)
		return GetForward() * (PlanePath2Speed[m_nPlaneId] * 1000.0f);
	return m_vecMoveSpeed * 50.0f;
}


enum
{
	CESNA_STATUS_NONE,	// doesn't even exist
	CESNA_STATUS_FLYING,
	CESNA_STATUS_DESTROYED,
	CESNA_STATUS_LANDED,
};

int32 CesnaMissionStatus;
int32 CesnaMissionStartTime;
CPlane *pDrugRunCesna;
int32 DropOffCesnaMissionStatus;
int32 DropOffCesnaMissionStartTime;
CPlane *pDropOffCesna;

#ifdef AERIAL_TARGETS_EXPANDED
static uint32 s_aAirtrainRespawnMs[3] = { 0, 0, 0 };
static uint32 s_aAirtrainHitTimeMs[3] = { 0, 0, 0 };
static int32 s_aAirtrainExplodeStage[3] = { 0, 0, 0 };
static uint32 s_nAirCrimeCounter = 1983;

static void
ResetAirtrainRuntimeState(void)
{
	for(int32 i = 0; i < 3; i++){
		s_aAirtrainRespawnMs[i] = 0;
		s_aAirtrainHitTimeMs[i] = 0;
		s_aAirtrainExplodeStage[i] = 0;
	}
}

static void
SpawnAirtrainExplosionDebris(const CVector &pos, int32 count)
{
	static int32 s_nDebrisFrame = 0;
	CRGBA colors[8];
	colors[0] = CRGBA(255, 160, 40, 255);
	colors[1] = CRGBA(224, 230, 238, 255);
	colors[2] = CRGBA(40, 40, 40, 255);
	colors[3] = CRGBA(255, 90, 20, 255);
	colors[4] = CRGBA(200, 205, 215, 255);
	colors[5] = CRGBA(25, 25, 25, 255);
	colors[6] = CRGBA(224, 230, 238, 255);
	colors[7] = CRGBA(255, 120, 30, 255);

	CVector dir;
	for(int32 i = 0; i < count; i++){
		dir.x = CGeneral::GetRandomNumberInRange(-2.6f, 2.6f);
		dir.y = CGeneral::GetRandomNumberInRange(-2.6f, 2.6f);
		dir.z = CGeneral::GetRandomNumberInRange(-0.8f, 2.6f);
		int32 rotSpeed = CGeneral::GetRandomNumberInRange(12, 35);
		if(CGeneral::GetRandomNumber() & 1)
			rotSpeed = -rotSpeed;
		int32 f = ++s_nDebrisFrame & 3;
		tParticleType pType = (i & 1) ? PARTICLE_HELI_DEBRIS : PARTICLE_CAR_DEBRIS;
		CParticle::AddParticle(pType, pos, dir,
			nil, CGeneral::GetRandomNumberInRange(0.25f, 1.35f),
			colors[s_nDebrisFrame & 7], rotSpeed, 0, f, 0);
	}
	for(int32 s = 0; s < 6; s++){
		dir.x = CGeneral::GetRandomNumberInRange(-0.8f, 0.8f);
		dir.y = CGeneral::GetRandomNumberInRange(-0.8f, 0.8f);
		dir.z = CGeneral::GetRandomNumberInRange(0.1f, 0.8f);
		CParticle::AddParticle(PARTICLE_CARFLAME_SMOKE, pos + dir * 2.0f, dir, nil, 4.5f);
	}
}
#endif

CPlane::CPlane(int32 id, uint8 CreatedBy)
 : CVehicle(CreatedBy)
{
	CVehicleModelInfo *mi = (CVehicleModelInfo*)CModelInfo::GetModelInfo(id);
	m_vehType = VEHICLE_TYPE_PLANE;
	pHandling = mod_HandlingManager.GetHandlingData((tVehicleType)mi->m_handlingId);
	SetModelIndex(id);

	m_fMass = 100000000.0f;
	m_fTurnMass = 100000000.0f;
	m_fAirResistance = 0.9994f;
	m_fElasticity = 0.05f;

	bUsesCollision =
#ifdef AERIAL_TARGETS_EXPANDED
		(id == MI_AIRTRAIN);
#else
		false;
#endif
	bIsVisible = true;
	m_bHasBeenHit = false;
	m_fHealth = (id == MI_AIRTRAIN) ? 5000.0f : 150.0f;
	m_bIsDrugRunCesna = false;
	m_bIsDropOffCesna = false;
	m_bTempPlane = false;

	SetStatus(STATUS_PLANE);
	bIsBIGBuilding = true;
	m_level = LEVEL_GENERIC;

	m_isFarAway = false;
#ifdef CPLANE_ROTORS
	m_fRotorRotation = 0.0f;
#endif
}

CPlane::~CPlane()
{
	DeleteRwObject();
}

void
CPlane::SetModelIndex(uint32 id)
{
	CVehicle::SetModelIndex(id);
#ifdef CPLANE_ROTORS
	int i;
	for(i = 0; i < NUM_PLANE_NODES; i++)
		m_aPlaneNodes[i] = nil;
	if(GetModelIndex() == MI_CHOPPER){
		// This is surprisingly annoying...
		RwFrame *heliNodes[NUM_HELI_NODES];
		for(i = 0; i < NUM_HELI_NODES; i++)
			heliNodes[i] = nil;
		CClumpModelInfo::FillFrameArray(GetClump(), heliNodes);
		m_aPlaneNodes[PLANE_TOPROTOR] = heliNodes[HELI_TOPROTOR];
		m_aPlaneNodes[PLANE_BACKROTOR] = heliNodes[HELI_BACKROTOR];
	}else
		CClumpModelInfo::FillFrameArray(GetClump(), m_aPlaneNodes);
#endif
}

void
CPlane::DeleteRwObject(void)
{
	if(m_rwObject && RwObjectGetType(m_rwObject) == rpATOMIC){
		GetMatrix().Detach();
		if(RwObjectGetType(m_rwObject) == rpATOMIC){	// useless check
			RwFrame *f = RpAtomicGetFrame((RpAtomic*)m_rwObject);
			RpAtomicDestroy((RpAtomic*)m_rwObject);
			RwFrameDestroy(f);
		}
		m_rwObject = nil;
	}
	CEntity::DeleteRwObject();
}

// There's a LOT of copy and paste in here. Maybe this could be refactored somehow
void
CPlane::ProcessControl(void)
{
	int i;
	CVector pos;

	if(CReplay::IsPlayingBack())
		return;

	if(GetModelIndex() == MI_AIRTRAIN){
		if(!pPathNodes || m_nPlaneId < 0 || m_nPlaneId >= 3)
			return;
#ifdef AERIAL_TARGETS_EXPANDED
		if(!bIsVisible){
			uint32 now = CTimer::GetTimeInMilliseconds();
			bool bCooldownDone = (m_nPlaneId >= 0 && m_nPlaneId < 3) &&
				(now >= s_aAirtrainRespawnMs[m_nPlaneId] ||
				 (s_aAirtrainRespawnMs[m_nPlaneId] > AIRTRAIN_RESPAWN_MS && now < s_aAirtrainRespawnMs[m_nPlaneId] - AIRTRAIN_RESPAWN_MS));
			if(bCooldownDone &&
			   (GetPosition() - TheCamera.GetPosition()).MagnitudeSqr2D() > SQR(1200.0f)){
				m_bHasBeenHit = false;
				m_fHealth = 5000.0f;
				bRenderScorched = false;
				bIsVisible = true;
				bUsesCollision = true;
				s_aAirtrainExplodeStage[m_nPlaneId] = 0;
			}
		}
		if(bIsVisible && GetPosition().z > 100.0f)
			CPlaneTrails::RegisterPoint(GetPosition(), m_nPlaneId);
#else
		if(GetPosition().z > 100.0f)
			CPlaneTrails::RegisterPoint(GetPosition(), m_nPlaneId);
#endif
	}else if(GetModelIndex() == MI_DEADDODO)
		CPlaneBanners::RegisterPoint(GetPosition(), m_nPlaneId);

	// Explosion
	if(m_bHasBeenHit){
		// BUG: since this is all based on frames, you can skip the explosion processing when you go into the menu
		if(GetModelIndex() == MI_AIRTRAIN){
#ifdef AERIAL_TARGETS_EXPANDED
			if(bIsVisible && m_nPlaneId >= 0 && m_nPlaneId < 3){
				uint32 now = CTimer::GetTimeInMilliseconds();
				uint32 elapsed = (now >= s_aAirtrainHitTimeMs[m_nPlaneId]) ? (now - s_aAirtrainHitTimeMs[m_nPlaneId]) : 2500;
				static const uint32 stageTimes[5] = { 50, 480, 920, 1360, 1800 };
				static const float stageOffsetY[5] = { 0.0f, 12.0f, -8.0f, 18.0f, -18.0f };
				while(s_aAirtrainExplodeStage[m_nPlaneId] < 5 && elapsed >= stageTimes[s_aAirtrainExplodeStage[m_nPlaneId]]){
					int32 st = s_aAirtrainExplodeStage[m_nPlaneId];
					if(st == 0){
						CVector centerPos = GetMatrix() * CVector(0.0f, 0.0f, 0.0f);
						CExplosion::AddExplosion(this, FindPlayerPed(), EXPLOSION_HELI, centerPos, 0);
						SpawnAirtrainExplosionDebris(centerPos, 55);
					}else{
						pos.x = ((CGeneral::GetRandomNumber() & 0x3F) - 32) * 0.25f;
						pos.z = ((CGeneral::GetRandomNumber() & 0x3F) - 32) * 0.15f;
						pos.y = stageOffsetY[st];
						pos = GetMatrix() * pos;
						CExplosion::AddExplosion(this, FindPlayerPed(), EXPLOSION_HELI, pos, 0);
						SpawnAirtrainExplosionDebris(pos, 25);
						if(st == 1)
							bRenderScorched = true;
					}
					s_aAirtrainExplodeStage[m_nPlaneId]++;
				}
				if(elapsed >= 2400){
					bIsVisible = false;
					bUsesCollision = false;
					s_aAirtrainRespawnMs[m_nPlaneId] = now + AIRTRAIN_RESPAWN_MS;
				}
			}
#else
			int frm = CTimer::GetFrameCounter() - m_nFrameWhenHit;
			if(frm == 20){
				static int nFrameGen;
				CRGBA colors[8];

				CExplosion::AddExplosion(this, FindPlayerPed(), EXPLOSION_HELI, GetMatrix() * CVector(0.0f, 0.0f, 0.0f), 0);

				colors[0] = CRGBA(0, 0, 0, 255);
				colors[1] = CRGBA(224, 230, 238, 255);
				colors[2] = CRGBA(224, 230, 238, 255);
				colors[3] = CRGBA(0, 0, 0, 255);
				colors[4] = CRGBA(224, 230, 238, 255);
				colors[5] = CRGBA(0, 0, 0, 255);
				colors[6] = CRGBA(0, 0, 0, 255);
				colors[7] = CRGBA(224, 230, 238, 255);

				CVector dir;
				for(i = 0; i < 40; i++){
					dir.x = CGeneral::GetRandomNumberInRange(-2.0f, 2.0f);
					dir.y = CGeneral::GetRandomNumberInRange(-2.0f, 2.0f);
					dir.z = CGeneral::GetRandomNumberInRange(0.0f, 2.0f);
					int rotSpeed = CGeneral::GetRandomNumberInRange(10, 30);
					if(CGeneral::GetRandomNumber() & 1)
						rotSpeed = -rotSpeed;
					int f = ++nFrameGen & 3;
					CParticle::AddParticle(PARTICLE_HELI_DEBRIS, GetMatrix() * CVector(0.0f, 0.0f, 0.0f), dir,
						nil, CGeneral::GetRandomNumberInRange(0.1f, 1.0f),
						colors[nFrameGen&7], rotSpeed, 0, f, 0);
				}
			}
			if(frm >= 40 && frm <= 80 && frm & 1){
				if(frm & 1){
					pos.x = ((CGeneral::GetRandomNumber() & 0x3F) - 32) * 0.2f;
					pos.z = ((CGeneral::GetRandomNumber() & 0x3F) - 32) * 0.2f;
					pos.y = frm - 40;
					pos = GetMatrix() * pos;
				}else{
					pos.x = ((CGeneral::GetRandomNumber() & 0x3F) - 32) * 0.2f;
					pos.z = ((CGeneral::GetRandomNumber() & 0x3F) - 32) * 0.2f;
					pos.y = 40 - frm;
					pos = GetMatrix() * pos;
				}
				CExplosion::AddExplosion(this, FindPlayerPed(), EXPLOSION_HELI, pos, 0);
			}
			if(frm == 60)
				bRenderScorched = true;
			if(frm == 82){
				TheCamera.SetFadeColour(255, 255, 255);
				TheCamera.Fade(0.0f, FADE_OUT);
				TheCamera.ProcessFade();
				TheCamera.Fade(1.0f, FADE_IN);
				FlagToDestroyWhenNextProcessed();
			}
#endif
		}else{
			int frm = CTimer::GetFrameCounter() - m_nFrameWhenHit;
			if(frm == 20){
				static int nFrameGen;
				CRGBA colors[8];

				CExplosion::AddExplosion(this, FindPlayerPed(), EXPLOSION_HELI, GetMatrix() * CVector(0.0f, 0.0f, 0.0f), 0);

				colors[0] = CRGBA(0, 0, 0, 255);
				colors[1] = CRGBA(224, 230, 238, 255);
				colors[2] = CRGBA(224, 230, 238, 255);
				colors[3] = CRGBA(0, 0, 0, 255);
				colors[4] = CRGBA(252, 66, 66, 255);
				colors[5] = CRGBA(0, 0, 0, 255);
				colors[6] = CRGBA(0, 0, 0, 255);
				colors[7] = CRGBA(252, 66, 66, 255);

				CVector dir;
				for(i = 0; i < 40; i++){
					dir.x = CGeneral::GetRandomNumberInRange(-2.0f, 2.0f);
					dir.y = CGeneral::GetRandomNumberInRange(-2.0f, 2.0f);
					dir.z = CGeneral::GetRandomNumberInRange(0.0f, 2.0f);
					int rotSpeed = CGeneral::GetRandomNumberInRange(30.0f, 20.0f);
					if(CGeneral::GetRandomNumber() & 1)
						rotSpeed = -rotSpeed;
					int f = ++nFrameGen & 3;
					CParticle::AddParticle(PARTICLE_HELI_DEBRIS, GetMatrix() * CVector(0.0f, 0.0f, 0.0f), dir,
						nil, CGeneral::GetRandomNumberInRange(0.1f, 1.0f),
						colors[nFrameGen&7], rotSpeed, 0, f, 0);
				}
			}
			if(frm >= 40 && frm <= 60 && frm & 1){
				if(frm & 1){
					pos.x = ((CGeneral::GetRandomNumber() & 0x3F) - 32) * 0.1f;
					pos.z = ((CGeneral::GetRandomNumber() & 0x3F) - 32) * 0.1f;
					pos.y = (frm - 40)*0.3f;
					pos = GetMatrix() * pos;
				}else{
					pos.x = ((CGeneral::GetRandomNumber() & 0x3F) - 32) * 0.1f;
					pos.z = ((CGeneral::GetRandomNumber() & 0x3F) - 32) * 0.1f;
					pos.y = (40 - frm)*0.3f;
					pos = GetMatrix() * pos;
				}
				CExplosion::AddExplosion(this, FindPlayerPed(), EXPLOSION_HELI, pos, 0);
			}
			if(frm == 30)
				bRenderScorched = true;
			if(frm == 62){
				TheCamera.SetFadeColour(200, 200, 200);
				TheCamera.Fade(0.0f, FADE_OUT);
				TheCamera.ProcessFade();
				TheCamera.Fade(1.0f, FADE_IN);
				if(m_bIsDrugRunCesna){
					CesnaMissionStatus = CESNA_STATUS_DESTROYED;
					pDrugRunCesna = nil;
				}
				if(m_bIsDropOffCesna){
					DropOffCesnaMissionStatus = CESNA_STATUS_DESTROYED;
					pDropOffCesna = nil;
				}
				FlagToDestroyWhenNextProcessed();
			}
		}
	}

	// Update plane position and speed
	if(GetModelIndex() == MI_AIRTRAIN || !m_isFarAway || ((CTimer::GetFrameCounter() + m_randomSeed) & 7) == 0){
		if(GetModelIndex() == MI_AIRTRAIN){
			float pathPositionRear = PlanePathPosition[m_nPlaneId] - 30.0f;
			if(pathPositionRear < 0.0f)
				pathPositionRear += TotalLengthOfFlightPath;
			float pathPosition = pathPositionRear + 30.0f;

			float pitch = 0.0f;
			float distSinceTakeOff = pathPosition - TakeOffPoint;
			if(distSinceTakeOff <= 0.0f && distSinceTakeOff > -70.0f){
				// shortly before take off
				pitch = 1.0f - distSinceTakeOff/-70.0f;
			}else if(distSinceTakeOff >= 0.0f && distSinceTakeOff < 100.0f){
				// shortly after take off
				pitch = 1.0f - distSinceTakeOff/100.0f;
			}

			float distSinceLanding = pathPosition - LandingPoint;
			if(distSinceLanding <= 0.0f && distSinceLanding > -200.0f){
				// shortly before landing
				pitch = 1.0f - distSinceLanding/-200.0f;
			}else if(distSinceLanding >= 0.0f && distSinceLanding < 70.0f){
				// shortly after landing
				pitch = 1.0f - distSinceLanding/70.0f;
			}


			// Advance current node to appropriate position
			float pos1, pos2;
			int nextTrackNode = m_nCurPathNode + 1;
			pos1 = pPathNodes[m_nCurPathNode].t;
			if(nextTrackNode < NumPathNodes)
				pos2 = pPathNodes[nextTrackNode].t;
			else{
				nextTrackNode = 0;
				pos2 = TotalLengthOfFlightPath;
			}
			while(pathPositionRear < pos1 || pathPositionRear > pos2){
				m_nCurPathNode = (m_nCurPathNode+1) % NumPathNodes;
				nextTrackNode = m_nCurPathNode + 1;
				pos1 = pPathNodes[m_nCurPathNode].t;
				if(nextTrackNode < NumPathNodes)
					pos2 = pPathNodes[nextTrackNode].t;
				else{
					nextTrackNode = 0;
					pos2 = TotalLengthOfFlightPath;
				}
			}
			bool bothOnGround = pPathNodes[m_nCurPathNode].bOnGround && pPathNodes[nextTrackNode].bOnGround;
			if(PlanePathPosition[m_nPlaneId] >= LandingPoint && OldPlanePathPosition[m_nPlaneId] < LandingPoint)
				DMAudio.PlayOneShot(m_audioEntityId, SOUND_PLANE_ON_GROUND, 0.0f);
			float dist = pPathNodes[nextTrackNode].t - pPathNodes[m_nCurPathNode].t;
			if(dist < 0.0f)
				dist += TotalLengthOfFlightPath;
			float f = (pathPositionRear - pPathNodes[m_nCurPathNode].t)/dist;
			CVector posRear = (1.0f - f)*pPathNodes[m_nCurPathNode].p + f*pPathNodes[nextTrackNode].p;

			// Same for the front
			float pathPositionFront = pathPositionRear + 60.0f;
			if(pathPositionFront > TotalLengthOfFlightPath)
				pathPositionFront -= TotalLengthOfFlightPath;
			int curPathNodeFront = m_nCurPathNode;
			int nextPathNodeFront = curPathNodeFront + 1;
			pos1 = pPathNodes[curPathNodeFront].t;
			if(nextPathNodeFront < NumPathNodes)
				pos2 = pPathNodes[nextPathNodeFront].t;
			else{
				nextPathNodeFront = 0;
				pos2 = TotalLengthOfFlightPath;
			}
			while(pathPositionFront < pos1 || pathPositionFront > pos2){
				curPathNodeFront = (curPathNodeFront+1) % NumPathNodes;
				nextPathNodeFront = curPathNodeFront + 1;
				pos1 = pPathNodes[curPathNodeFront].t;
				if(nextPathNodeFront < NumPathNodes)
					pos2 = pPathNodes[nextPathNodeFront].t;
				else{
					nextPathNodeFront = 0;
					pos2 = TotalLengthOfFlightPath;
				}
			}
			dist = pPathNodes[nextPathNodeFront].t - pPathNodes[curPathNodeFront].t;
			if(dist < 0.0f)
				dist += TotalLengthOfFlightPath;
			f = (pathPositionFront - pPathNodes[curPathNodeFront].t)/dist;
			CVector posFront = (1.0f - f)*pPathNodes[curPathNodeFront].p + f*pPathNodes[nextPathNodeFront].p;

			// And for another point 60 units in front of the plane, used to calculate roll
			float pathPositionFront2 = pathPositionFront + 60.0f;
			if(pathPositionFront2 > TotalLengthOfFlightPath)
				pathPositionFront2 -= TotalLengthOfFlightPath;
			int curPathNodeFront2 = m_nCurPathNode;
			int nextPathNodeFront2 = curPathNodeFront2 + 1;
			pos1 = pPathNodes[curPathNodeFront2].t;
			if(nextPathNodeFront2 < NumPathNodes)
				pos2 = pPathNodes[nextPathNodeFront2].t;
			else{
				nextPathNodeFront2 = 0;
				pos2 = TotalLengthOfFlightPath;
			}
			while(pathPositionFront2 < pos1 || pathPositionFront2 > pos2){
				curPathNodeFront2 = (curPathNodeFront2+1) % NumPathNodes;
				nextPathNodeFront2 = curPathNodeFront2 + 1;
				pos1 = pPathNodes[curPathNodeFront2].t;
				if(nextPathNodeFront2 < NumPathNodes)
					pos2 = pPathNodes[nextPathNodeFront2].t;
				else{
					nextPathNodeFront2 = 0;
					pos2 = TotalLengthOfFlightPath;
				}
			}
			dist = pPathNodes[nextPathNodeFront2].t - pPathNodes[curPathNodeFront2].t;
			if(dist < 0.0f)
				dist += TotalLengthOfFlightPath;
			f = (pathPositionFront2 - pPathNodes[curPathNodeFront2].t)/dist;
			CVector posFront2 = (1.0f - f)*pPathNodes[curPathNodeFront2].p + f*pPathNodes[nextPathNodeFront2].p;

			// Now set matrix
			GetMatrix().SetTranslateOnly((posRear + posFront) / 2.0f);
			GetMatrix().GetPosition().z += 4.3f;
			CVector fwd = posFront - posRear;
			fwd.Normalise();
			if(pitch != 0.0f){
				fwd.z += 0.4f*pitch;
				fwd.Normalise();
			}
			CVector fwd2 = posFront2 - posRear;
			fwd2.Normalise();
			CVector roll = CrossProduct(fwd, fwd2);
			CVector right = CrossProduct(fwd, CVector(0.0f, 0.0f, 1.0f));
			if(!bothOnGround)
				right.z += 3.0f*roll.z;
			right.Normalise();
			CVector up = CrossProduct(right, fwd);
			GetMatrix().GetRight() = right;
			GetMatrix().GetUp() = up;
			GetMatrix().GetForward() = fwd;
			// Set speed
			m_vecMoveSpeed = fwd*PlanePathSpeed[m_nPlaneId]/60.0f;
			m_fSpeed = PlanePathSpeed[m_nPlaneId]/60.0f;
			m_vecTurnSpeed = CVector(0.0f, 0.0f, 0.0f);

#ifdef AERIAL_TARGETS_EXPANDED
			m_isFarAway = !((posFront - TheCamera.GetPosition()).MagnitudeSqr2D() < sq(AIRTRAIN_DETAIL_DIST));
#else
			m_isFarAway = !((posFront - TheCamera.GetPosition()).MagnitudeSqr2D() < sq(300.0f));
#endif
		}else{
			float planePathPosition;
			float totalLengthOfFlightPath;
			CPlaneNode *pathNodes;
			float planePathSpeed;
			int numPathNodes;

			if(GetModelIndex() == MI_CHOPPER){
				planePathPosition = PlanePath3Position[m_nPlaneId];
				totalLengthOfFlightPath = TotalLengthOfFlightPath3;
				pathNodes = pPath3Nodes;
				planePathSpeed = PlanePath3Speed[m_nPlaneId];
				numPathNodes = NumPath3Nodes;
			}else{
				planePathPosition = PlanePath2Position[m_nPlaneId];
				totalLengthOfFlightPath = TotalLengthOfFlightPath2;
				pathNodes = pPath2Nodes;
				planePathSpeed = PlanePath2Speed[m_nPlaneId];
				numPathNodes = NumPath2Nodes;
			}

			// Advance current node to appropriate position
			float pathPositionRear = planePathPosition - 10.0f;
			if(pathPositionRear < 0.0f)
				pathPositionRear += totalLengthOfFlightPath;
			float pos1, pos2;
			int nextTrackNode = m_nCurPathNode + 1;
			pos1 = pathNodes[m_nCurPathNode].t;
			if(nextTrackNode < numPathNodes)
				pos2 = pathNodes[nextTrackNode].t;
			else{
				nextTrackNode = 0;
				pos2 = totalLengthOfFlightPath;
			}
			while(pathPositionRear < pos1 || pathPositionRear > pos2){
				m_nCurPathNode = (m_nCurPathNode+1) % numPathNodes;
				nextTrackNode = m_nCurPathNode + 1;
				pos1 = pathNodes[m_nCurPathNode].t;
				if(nextTrackNode < numPathNodes)
					pos2 = pathNodes[nextTrackNode].t;
				else{
					nextTrackNode = 0;
					pos2 = totalLengthOfFlightPath;
				}
			}
			float dist = pathNodes[nextTrackNode].t - pathNodes[m_nCurPathNode].t;
			if(dist < 0.0f)
				dist += totalLengthOfFlightPath;
			float f = (pathPositionRear - pathNodes[m_nCurPathNode].t)/dist;
			CVector posRear = (1.0f - f)*pathNodes[m_nCurPathNode].p + f*pathNodes[nextTrackNode].p;

			// Same for the front
			float pathPositionFront = pathPositionRear + 20.0f;
			if(pathPositionFront > totalLengthOfFlightPath)
				pathPositionFront -= totalLengthOfFlightPath;
			int curPathNodeFront = m_nCurPathNode;
			int nextPathNodeFront = curPathNodeFront + 1;
			pos1 = pathNodes[curPathNodeFront].t;
			if(nextPathNodeFront < numPathNodes)
				pos2 = pathNodes[nextPathNodeFront].t;
			else{
				nextPathNodeFront = 0;
				pos2 = totalLengthOfFlightPath;
			}
			while(pathPositionFront < pos1 || pathPositionFront > pos2){
				curPathNodeFront = (curPathNodeFront+1) % numPathNodes;
				nextPathNodeFront = curPathNodeFront + 1;
				pos1 = pathNodes[curPathNodeFront].t;
				if(nextPathNodeFront < numPathNodes)
					pos2 = pathNodes[nextPathNodeFront].t;
				else{
					nextPathNodeFront = 0;
					pos2 = totalLengthOfFlightPath;
				}
			}
			dist = pathNodes[nextPathNodeFront].t - pathNodes[curPathNodeFront].t;
			if(dist < 0.0f)
				dist += totalLengthOfFlightPath;
			f = (pathPositionFront - pathNodes[curPathNodeFront].t)/dist;
			CVector posFront = (1.0f - f)*pathNodes[curPathNodeFront].p + f*pathNodes[nextPathNodeFront].p;

			// And for another point 30 units in front of the plane, used to calculate roll
			float pathPositionFront2 = pathPositionFront + 30.0f;
			if(pathPositionFront2 > totalLengthOfFlightPath)
				pathPositionFront2 -= totalLengthOfFlightPath;
			int curPathNodeFront2 = m_nCurPathNode;
			int nextPathNodeFront2 = curPathNodeFront2 + 1;
			pos1 = pathNodes[curPathNodeFront2].t;
			if(nextPathNodeFront2 < numPathNodes)
				pos2 = pathNodes[nextPathNodeFront2].t;
			else{
				nextPathNodeFront2 = 0;
				pos2 = totalLengthOfFlightPath;
			}
			while(pathPositionFront2 < pos1 || pathPositionFront2 > pos2){
				curPathNodeFront2 = (curPathNodeFront2+1) % numPathNodes;
				nextPathNodeFront2 = curPathNodeFront2 + 1;
				pos1 = pathNodes[curPathNodeFront2].t;
				if(nextPathNodeFront2 < numPathNodes)
					pos2 = pathNodes[nextPathNodeFront2].t;
				else{
					nextPathNodeFront2 = 0;
					pos2 = totalLengthOfFlightPath;
				}
			}
			dist = pathNodes[nextPathNodeFront2].t - pathNodes[curPathNodeFront2].t;
			if(dist < 0.0f)
				dist += totalLengthOfFlightPath;
			f = (pathPositionFront2 - pathNodes[curPathNodeFront2].t)/dist;
			CVector posFront2 = (1.0f - f)*pathNodes[curPathNodeFront2].p + f*pathNodes[nextPathNodeFront2].p;

			// Now set matrix
			GetMatrix().SetTranslateOnly((posRear + posFront) / 2.0f);
			GetMatrix().GetPosition().z += 1.0f;
			CVector fwd = posFront - posRear;
			fwd.Normalise();
			CVector fwd2 = posFront2 - posRear;
			fwd2.Normalise();
			CVector roll = CrossProduct(fwd, fwd2);
			CVector right = CrossProduct(fwd, CVector(0.0f, 0.0f, 1.0f));
			right.z += 3.0f*roll.z;
			right.Normalise();
			CVector up = CrossProduct(right, fwd);
			GetMatrix().GetRight() = right;
			GetMatrix().GetUp() = up;
			GetMatrix().GetForward() = fwd;

			// Set speed
			m_vecMoveSpeed = fwd*planePathSpeed/60.0f;
			m_fSpeed = planePathSpeed/60.0f;
			m_vecTurnSpeed = CVector(0.0f, 0.0f, 0.0f);

#ifdef AERIAL_TARGETS_EXPANDED
			m_isFarAway = !((posFront - TheCamera.GetPosition()).MagnitudeSqr2D() < sq(AIRTRAIN_DETAIL_DIST));
#else
			m_isFarAway = !((posFront - TheCamera.GetPosition()).MagnitudeSqr2D() < sq(300.0f));
#endif
		}
	}

	bIsInSafePosition = true;
	GetMatrix().UpdateRW();
	UpdateRwFrame();

	// Handle streaming and such
	CVehicleModelInfo *mi = (CVehicleModelInfo*)CModelInfo::GetModelInfo(GetModelIndex());
	if(m_isFarAway){
		// Switch to LOD model
		if(m_rwObject && RwObjectGetType(m_rwObject) == rpCLUMP){
			DeleteRwObject();
			if(mi->m_planeLodId != -1){
				PUSH_MEMID(MEMID_WORLD);
				m_rwObject = CModelInfo::GetModelInfo(mi->m_planeLodId)->CreateInstance();
				POP_MEMID();
				if(m_rwObject)
					GetMatrix().AttachRW(RwFrameGetMatrix(RpAtomicGetFrame((RpAtomic*)m_rwObject)));
			}
		}
	}else if(CStreaming::HasModelLoaded(GetModelIndex())){
		if(m_rwObject && RwObjectGetType(m_rwObject) == rpATOMIC){
			// Get rid of LOD model
			GetMatrix().Detach();
			if(m_rwObject){	// useless check
				if(RwObjectGetType(m_rwObject) == rpATOMIC){	// useless check
					RwFrame *f = RpAtomicGetFrame((RpAtomic*)m_rwObject);
					RpAtomicDestroy((RpAtomic*)m_rwObject);
					RwFrameDestroy(f);
				}
				m_rwObject = nil;
			}
		}
		// Set high detail model
		if(m_rwObject == nil){
			int id = GetModelIndex();
			m_modelIndex = -1;
			SetModelIndex(id);
		}
	}else{
		CStreaming::RequestModel(GetModelIndex(), STREAMFLAGS_DEPENDENCY);
	}
}

void
CPlane::PreRender(void)
{
#ifdef AERIAL_TARGETS_EXPANDED
	if(!bIsVisible)
		return;
	float fCoronaDist = (GetModelIndex() == MI_AIRTRAIN) ? AIRTRAIN_DETAIL_DIST : 240.0f;
#else
	float fCoronaDist = 240.0f;
#endif
	CVehicleModelInfo *mi = (CVehicleModelInfo*)CModelInfo::GetModelInfo(GetModelIndex());

	CVector lookVector = GetPosition() - TheCamera.GetPosition();
	float camDist = lookVector.Magnitude();
	if(camDist != 0.0f)
		lookVector *= 1.0f/camDist;
	else
		lookVector = CVector(1.0f, 0.0f, 0.0f);
	float behindness = DotProduct(lookVector, GetForward());

	// Wing lights
	if(behindness < 0.0f){
		// in front of plane
		CVector lightPos = mi->m_positions[PLANE_POS_LIGHT_RIGHT];
		CVector lightR = GetMatrix() * lightPos;
		CVector lightL = lightR;
		lightL -= GetRight()*2.0f*lightPos.x;

		float intensity = -0.6f*behindness + 0.4f;
		float size = 1.0f - behindness;

		if(behindness < -0.9f && camDist < 50.0f){
			// directly in front
			CCoronas::RegisterCorona((uintptr)this + 10, 255*intensity, 255*intensity, 255*intensity, 255,
				lightL, size, fCoronaDist,
				CCoronas::TYPE_NORMAL, CCoronas::FLARE_HEADLIGHTS, CCoronas::REFLECTION_ON,
				CCoronas::LOSCHECK_OFF, CCoronas::STREAK_ON, 0.0f);
			CCoronas::RegisterCorona((uintptr)this + 11, 255*intensity, 255*intensity, 255*intensity, 255,
				lightR, size, fCoronaDist,
				CCoronas::TYPE_NORMAL, CCoronas::FLARE_HEADLIGHTS, CCoronas::REFLECTION_ON,
				CCoronas::LOSCHECK_OFF, CCoronas::STREAK_ON, 0.0f);
		}else{
			CCoronas::RegisterCorona((uintptr)this + 10, 255*intensity, 255*intensity, 255*intensity, 255,
				lightL, size, fCoronaDist,
				CCoronas::TYPE_NORMAL, CCoronas::FLARE_NONE, CCoronas::REFLECTION_ON,
				CCoronas::LOSCHECK_OFF, CCoronas::STREAK_ON, 0.0f);
			CCoronas::RegisterCorona((uintptr)this + 11, 255*intensity, 255*intensity, 255*intensity, 255,
				lightR, size, fCoronaDist,
				CCoronas::TYPE_NORMAL, CCoronas::FLARE_NONE, CCoronas::REFLECTION_ON,
				CCoronas::LOSCHECK_OFF, CCoronas::STREAK_ON, 0.0f);
		}
	}

	// Tail light
	if(CTimer::GetTimeInMilliseconds() & 0x200){
		CVector pos = GetMatrix() * mi->m_positions[PLANE_POS_LIGHT_TAIL];

		CCoronas::RegisterCorona((uintptr)this + 12, 255, 0, 0, 255,
			pos, 1.0f, fCoronaDist,
			CCoronas::TYPE_NORMAL, CCoronas::FLARE_NONE, CCoronas::REFLECTION_ON,
			CCoronas::LOSCHECK_OFF, CCoronas::STREAK_ON, 0.0f);
	}

#ifdef CPLANE_ROTORS
	CMatrix mat;
	CVector pos;
	m_fRotorRotation += 3.14f/6.5f;
	if(m_fRotorRotation > 6.28f)
		m_fRotorRotation -= 6.28f;

	if(m_aPlaneNodes[PLANE_TOPROTOR]){
		mat.Attach(RwFrameGetMatrix(m_aPlaneNodes[PLANE_TOPROTOR]));
		pos = mat.GetPosition();
		mat.SetRotateZ(m_fRotorRotation);
		mat.Translate(pos);
		mat.UpdateRW();
	}
	if(m_aPlaneNodes[PLANE_BACKROTOR]){
		mat.Attach(RwFrameGetMatrix(m_aPlaneNodes[PLANE_BACKROTOR]));
		pos = mat.GetPosition();
		mat.SetRotateX(m_fRotorRotation);
		mat.Translate(pos);
		mat.UpdateRW();
	}
#endif
}

void
CPlane::Render(void)
{
	if(!CCutsceneMgr::IsRunning() && bIsVisible)
		CEntity::Render();
}

#define CRUISE_SPEED (50.0f)
#define TAXI_SPEED (5.0f)

void
CPlane::InitPlanes(void)
{
	int i;
	memset(s_airtrainFireControlMps, 0, sizeof(s_airtrainFireControlMps));

	CesnaMissionStatus = CESNA_STATUS_NONE;
#ifdef AERIAL_TARGETS_EXPANDED
	ResetAirtrainRuntimeState();
#endif

	// Only VC has a runway on this hard-coded route.
	memset(PlanePathPosition, 0, sizeof(PlanePathPosition));
	memset(OldPlanePathPosition, 0, sizeof(OldPlanePathPosition));
	memset(PlanePathSpeed, 0, sizeof(PlanePathSpeed));
	if(MapMode::Active() == MAP_VC && pPathNodes == nil){
		pPathNodes = LoadPath("data\\paths\\flight.dat", NumPathNodes, TotalLengthOfFlightPath, true);

		// Figure out which nodes are on ground
		for(i = 0; i < NumPathNodes; i++){
			if(pPathNodes[i].p.z < 14.0f){
				pPathNodes[i].p.z = 14.0f;
				pPathNodes[i].bOnGround = true;
			}else
				pPathNodes[i].bOnGround = false;
		}

		// Find lading and takeoff points
		LandingPoint = -1.0f;
		TakeOffPoint = -1.0f;
		bool lastOnGround = pPathNodes[NumPathNodes-1].bOnGround;
		for(i = 0; i < NumPathNodes; i++){
			if(pPathNodes[i].bOnGround && !lastOnGround)
				LandingPoint = pPathNodes[i].t;
			else if(!pPathNodes[i].bOnGround && lastOnGround)
				TakeOffPoint = pPathNodes[i].t;
			lastOnGround = pPathNodes[i].bOnGround;
		}

		// Animation
		float time = 0.0f;
		float position = 0.0f;
		// Start on ground with slow speed
		aPlaneLineBits[0].type = 1;
		aPlaneLineBits[0].time = time;
		aPlaneLineBits[0].position = position;
		aPlaneLineBits[0].speed = TAXI_SPEED;
		aPlaneLineBits[0].acceleration = 0.0f;
		float dist = (TakeOffPoint-500.0f) - position;
		time += dist/TAXI_SPEED;
		position += dist;

		// Accelerate to take off
		aPlaneLineBits[1].type = 2;
		aPlaneLineBits[1].time = time;
		aPlaneLineBits[1].position = position;
		aPlaneLineBits[1].speed = TAXI_SPEED;
		aPlaneLineBits[1].acceleration = 618.75f/500.0f;
		time += 500.0f/((CRUISE_SPEED+TAXI_SPEED)/2.0f);
		position += 500.0f;

		// Fly at cruise speed
		aPlaneLineBits[2].type = 1;
		aPlaneLineBits[2].time = time;
		aPlaneLineBits[2].position = position;
		aPlaneLineBits[2].speed = CRUISE_SPEED;
		aPlaneLineBits[2].acceleration = 0.0f;
		dist = LandingPoint - TakeOffPoint;
		time += dist/CRUISE_SPEED;
		position += dist;

		// Brake after landing
		aPlaneLineBits[3].type = 2;
		aPlaneLineBits[3].time = time;
		aPlaneLineBits[3].position = position;
		aPlaneLineBits[3].speed = CRUISE_SPEED;
		aPlaneLineBits[3].acceleration = -618.75f/500.0f;
		time += 500.0f/((CRUISE_SPEED+TAXI_SPEED)/2.0f);
		position += 500.0f;

		// Taxi
		aPlaneLineBits[4].type = 1;
		aPlaneLineBits[4].time = time;
		aPlaneLineBits[4].position = position;
		aPlaneLineBits[4].speed = TAXI_SPEED;
		aPlaneLineBits[4].acceleration = 0.0f;
		time += (TotalLengthOfFlightPath - position)/TAXI_SPEED;

		// end
		aPlaneLineBits[5].time = time;
		TotalDurationOfFlightPath = time;
	}

	// Dodo
	if(pPath2Nodes == nil){
		pPath2Nodes = LoadPath("data\\paths\\flight2.dat", NumPath2Nodes, TotalLengthOfFlightPath2, true);
		TotalDurationOfFlightPath2 = TotalLengthOfFlightPath2/CRUISE_SPEED;
	}

	// Heli
	if(pPath3Nodes == nil){
		pPath3Nodes = LoadPath("data\\paths\\flight3.dat", NumPath3Nodes, TotalLengthOfFlightPath3, false);
		TotalDurationOfFlightPath3 = TotalLengthOfFlightPath3/CRUISE_SPEED;
	}

	if(MapMode::Active() != MAP_VC)
		return;
	CStreaming::LoadAllRequestedModels(false);
	CStreaming::RequestModel(MI_AIRTRAIN, 0);
	CStreaming::LoadAllRequestedModels(false);

	// NB: 3 hardcoded also in CPlaneTrails
	for(i = 0; i < 3; i++){
		CPlane *plane = new CPlane(MI_AIRTRAIN, PERMANENT_VEHICLE);
		plane->GetMatrix().SetTranslate(0.0f, 0.0f, 0.0f);
		plane->SetStatus(STATUS_ABANDONED);
		plane->bIsLocked = true;
		plane->m_nPlaneId = i;
		plane->m_nCurPathNode = 0;
		CWorld::Add(plane);
	}
}

int32 LastTimeInPlane, LastTimeNotInPlane;
bool bCesnasActivated;
bool bHelisActivated;

void
CPlane::Shutdown(void)
{
	bCesnasActivated = bHelisActivated = false;
	LastTimeInPlane = LastTimeNotInPlane = 0;
	CesnaMissionStatus = DropOffCesnaMissionStatus = CESNA_STATUS_NONE;
	CesnaMissionStartTime = DropOffCesnaMissionStartTime = 0;
	pDrugRunCesna = pDropOffCesna = nil;
	delete[] pPathNodes;
	delete[] pPath2Nodes;
	delete[] pPath3Nodes;
	delete[] pPath4Nodes;
	pPathNodes = nil;
	pPath2Nodes = nil;
	pPath3Nodes = nil;
	pPath4Nodes = nil;
}

CPlaneNode*
CPlane::LoadPath(char const *filename, int32 &numNodes, float &totalLength, bool loop)
{
	int bp, lp;
	int i;

	CFileMgr::LoadFile(filename, work_buff, sizeof(work_buff), "r");
	*gString = '\0';
	for(bp = 0, lp = 0; work_buff[bp] != '\n'; bp++, lp++)
		gString[lp] = work_buff[bp];
	bp++;
	gString[lp] = '\0';
	sscanf(gString, "%d", &numNodes);
	CPlaneNode *nodes = new CPlaneNode[numNodes];

	for(i = 0; i < numNodes; i++){
		for(lp = 0; work_buff[bp] != '\n' && work_buff[bp] != '\0'; bp++, lp++)
			gString[lp] = work_buff[bp];
		bp++;
		// BUG: game doesn't terminate string
		gString[lp] = '\0';
		sscanf(gString, "%f %f %f", &nodes[i].p.x, &nodes[i].p.y, &nodes[i].p.z);
	}

	// Calculate length of segments and path
	totalLength = 0.0f;
	for(i = 0; i < numNodes; i++){
		nodes[i].t = totalLength;
		float l = (nodes[(i+1) % numNodes].p - nodes[i].p).Magnitude2D();
		if(!loop && i == numNodes-1)
			l = 0.0f;
		totalLength += l;
	}

	return nodes;
}

void
CPlane::UpdatePlanes(void)
{
	int i, j;
	uint32 time;
	float t, deltaT;

	if(CReplay::IsPlayingBack())
		return;

	// Jumbo jets
	time = CTimer::GetTimeInMilliseconds();
	for(i = 0; pPathNodes && i < 3; i++){
		t = TotalDurationOfFlightPath * (float)(time & 0x7FFFF)/0x80000;
		// find current frame
		for(j = 0; t > aPlaneLineBits[j+1].time; j++);

		OldPlanePathPosition[i] = PlanePathPosition[i];
		deltaT = t - aPlaneLineBits[j].time;
		switch(aPlaneLineBits[j].type){
		case 0:	// standing still
			PlanePathPosition[i] = aPlaneLineBits[j].position;
			PlanePathSpeed[i] = 0.0f;
			break;
		case 1:	// moving with constant speed
			PlanePathPosition[i] = aPlaneLineBits[j].position + aPlaneLineBits[j].speed*deltaT;
			PlanePathSpeed[i] = (TotalDurationOfFlightPath*1000.0f/0x80000) * aPlaneLineBits[j].speed;
			break;
		case 2:	// accelerating/braking
			PlanePathPosition[i] = aPlaneLineBits[j].position + (aPlaneLineBits[j].speed + aPlaneLineBits[j].acceleration*deltaT)*deltaT;
			PlanePathSpeed[i] = (TotalDurationOfFlightPath*1000.0f/0x80000)*aPlaneLineBits[j].speed + 2.0f*aPlaneLineBits[j].acceleration*deltaT;
			break;
		}

		const CPlaneInterpolationLine &line = aPlaneLineBits[j];
		const float k = TotalDurationOfFlightPath * 1000.0f / 0x80000;
		s_airtrainFireControlMps[i] = line.type == 0 ? 0.0f :
			k * (line.speed + (line.type == 2 ? 2.0f * line.acceleration * deltaT : 0.0f));

		// time offset for each plane
		time += 0x80000/3;
	}

	time = CTimer::GetTimeInMilliseconds();

	t = TotalDurationOfFlightPath2/0x80000;
	PlanePath2Position[0] = CRUISE_SPEED * (time & 0x7FFFF)*t;
	PlanePath2Position[1] = CRUISE_SPEED * ((time + 0x80000/5) & 0x7FFFF)*t;
	PlanePath2Position[2] = CRUISE_SPEED * ((time + 0x80000/5*2) & 0x7FFFF)*t;
	PlanePath2Position[3] = CRUISE_SPEED * ((time + 0x80000/5*3) & 0x7FFFF)*t;
	PlanePath2Position[4] = CRUISE_SPEED * ((time + 0x80000/5*4) & 0x7FFFF)*t;
	PlanePath2Speed[0] = CRUISE_SPEED*t;
	PlanePath2Speed[1] = CRUISE_SPEED*t;
	PlanePath2Speed[2] = CRUISE_SPEED*t;
	PlanePath2Speed[3] = CRUISE_SPEED*t;
	PlanePath2Speed[4] = CRUISE_SPEED*t;

	t = TotalDurationOfFlightPath3/0x80000;
	PlanePath3Position[0] = CRUISE_SPEED * (time & 0x7FFFF)*t;
	PlanePath3Position[1] = CRUISE_SPEED * ((time + 0x80000/4) & 0x7FFFF)*t;
	PlanePath3Position[2] = CRUISE_SPEED * ((time + 0x80000/4*2) & 0x7FFFF)*t;
	PlanePath3Position[3] = CRUISE_SPEED * ((time + 0x80000/4*3) & 0x7FFFF)*t;
	PlanePath3Speed[0] = CRUISE_SPEED*t;
	PlanePath3Speed[1] = CRUISE_SPEED*t;
	PlanePath3Speed[2] = CRUISE_SPEED*t;
	PlanePath3Speed[3] = CRUISE_SPEED*t;

	if(FindPlayerVehicle() && (FindPlayerVehicle()->GetVehicleAppearance() == VEHICLE_APPEARANCE_HELI ||
	                           FindPlayerVehicle()->GetVehicleAppearance() == VEHICLE_APPEARANCE_PLANE))
		LastTimeInPlane = CTimer::GetTimeInMilliseconds();
	else
		LastTimeNotInPlane = CTimer::GetTimeInMilliseconds();

	if(CTimer::GetTimeInMilliseconds() - LastTimeNotInPlane > 10000){
		if(!bCesnasActivated){
			if(CStreaming::HasModelLoaded(MI_DEADDODO)){
				for(i = 0; i < 5; i++){
					CPlane *plane = new CPlane(MI_DEADDODO, PERMANENT_VEHICLE);
					plane->GetMatrix().SetTranslate(0.0f, 0.0f, 0.0f);
					plane->SetStatus(STATUS_ABANDONED);
					plane->bIsLocked = true;
					plane->m_nPlaneId = i;
					plane->m_nCurPathNode = 0;
					plane->m_bTempPlane = true;
					CWorld::Add(plane);
				}
				bCesnasActivated = true;
			}else
				CStreaming::RequestModel(MI_DEADDODO, 0);
		}

		if(!bHelisActivated){
			if(CStreaming::HasModelLoaded(MI_CHOPPER)){
				for(i = 0; i < 4; i++){
					CPlane *plane = new CPlane(MI_CHOPPER, PERMANENT_VEHICLE);
					plane->GetMatrix().SetTranslate(0.0f, 0.0f, 0.0f);
					plane->SetStatus(STATUS_ABANDONED);
					plane->bIsLocked = true;
					plane->m_nPlaneId = i;
					plane->m_nCurPathNode = 0;
					plane->m_bTempPlane = true;
					CWorld::Add(plane);
				}
				bHelisActivated = true;
			}else
				CStreaming::RequestModel(MI_CHOPPER, 0);
		}
	}else if(CTimer::GetTimeInMilliseconds() - LastTimeInPlane > 10000)
		RemoveTemporaryPlanes();
}

void
CPlane::RemoveTemporaryPlanes(void)
{
	int i;
	if(!bHelisActivated && !bCesnasActivated)
		return;

	i = CPools::GetVehiclePool()->GetSize();
	while(--i >= 0){
		CPlane *plane = (CPlane*)CPools::GetVehiclePool()->GetSlot(i);
		if(plane && plane->IsPlane() && plane->m_bTempPlane){
			CWorld::Remove(plane);
			delete plane;
		}
	}
	bCesnasActivated = false;
	bHelisActivated = false;
}

static void
TriggerPlaneHitDestruction(CPlane *plane, int32 poolIdx, const CVector &hitPos)
{
	plane->m_nFrameWhenHit = CTimer::GetFrameCounter();
	plane->m_bHasBeenHit = true;
#ifdef AERIAL_TARGETS_EXPANDED
	if(plane->GetModelIndex() == MI_AIRTRAIN){
		if(plane->m_nPlaneId >= 0 && plane->m_nPlaneId < 3){
			s_aAirtrainHitTimeMs[plane->m_nPlaneId] = CTimer::GetTimeInMilliseconds();
			s_aAirtrainExplodeStage[plane->m_nPlaneId] = 0;
		}
		CExplosion::AddExplosion(plane, FindPlayerPed(), EXPLOSION_HELI, hitPos, 0);
		SpawnAirtrainExplosionDebris(hitPos, 35);
	}
	if(FindPlayerPed() && FindPlayerPed()->m_pWanted){
		FindPlayerPed()->m_pWanted->RegisterCrime_Immediately(CRIME_DESTROYED_CESSNA,
			hitPos, s_nAirCrimeCounter++, false);
	}
#else
	CWorld::Players[CWorld::PlayerInFocus].m_pPed->m_pWanted->RegisterCrime_Immediately(CRIME_DESTROYED_CESSNA,
		plane->GetPosition(), poolIdx+1983, false);
#endif
}

bool
CPlane::TestRocketSegmentCollision(const CVector &p0, const CVector &p1, CVector *pOutHit)
{
	int i = CPools::GetVehiclePool()->GetSize();
	while(--i >= 0){
		CPlane *plane = (CPlane*)CPools::GetVehiclePool()->GetSlot(i);
		if(!plane || !plane->IsPlane() || !plane->bIsVisible || plane->m_bHasBeenHit)
			continue;

		bool canHit = false;
#ifdef EXPLODING_AIRTRAIN
		canHit = (plane->GetModelIndex() == MI_AIRTRAIN || plane->GetModelIndex() == MI_DEADDODO);
#else
		canHit = (plane->GetModelIndex() == MI_DEADDODO);
#endif
		if(!canHit)
			continue;

		bool bHit = false;
		CVector hitPos = p1;
		CColModel *colModel = plane->GetColModel();
		if(plane->GetModelIndex() == MI_AIRTRAIN && colModel && (colModel->numSpheres > 0 || colModel->numTriangles > 0 || colModel->numBoxes > 0)){
			CColPoint colPoint;
			float minDist = 1.0f;
			if(CCollision::ProcessLineOfSight(CColLine(p0, p1), plane->GetMatrix(), *colModel, colPoint, minDist, false, false)){
				hitPos = colPoint.point;
				bHit = true;
			}
		}
		if(!bHit){
			CVector closest;
			float d = CCollision::DistToLine(&p0, &p1, &plane->GetPosition(), closest);
			float thresh = (plane->GetModelIndex() == MI_AIRTRAIN) ? 16.0f : 25.0f;
			if(d < thresh){
				hitPos = closest;
				bHit = true;
			}
		}

		if(bHit){
			if(pOutHit)
				*pOutHit = hitPos;
			TriggerPlaneHitDestruction(plane, i, hitPos);
			return true;
		}
	}
	return false;
}

bool
CPlane::FindClosestGunSegmentHit(const CVector &p0, const CVector &p1, CVector *pOutHit, int32 *pOutPlaneIdx,
                                 bool airtrainHullOnly)
{
	int32 bestPlaneIdx = -1;
	float bestFrac = 2.0f;
	CVector bestHitPos = p1;
	CVector seg = p1 - p0;
	float segLen = Max(seg.Magnitude(), 0.001f);

	int32 i = CPools::GetVehiclePool()->GetSize();
	while(--i >= 0){
		CPlane *plane = (CPlane*)CPools::GetVehiclePool()->GetSlot(i);
		if(!plane || !plane->IsPlane() || !plane->bIsVisible || plane->m_bHasBeenHit)
			continue;
		int16 mi = plane->GetModelIndex();
		if(mi != MI_AIRTRAIN && mi != MI_DEADDODO)
			continue;
		if(airtrainHullOnly && (mi != MI_AIRTRAIN || !plane->bUsesCollision))
			continue;

		bool bHit = false;
		CVector hitPos = p1;
		float hitFrac = 1.0f;
		CColModel *colModel = plane->GetColModel();
		if(mi == MI_AIRTRAIN && colModel && (colModel->numSpheres > 0 || colModel->numTriangles > 0 || colModel->numBoxes > 0)){
			CColPoint colPoint;
			float minDist = 1.0f;
			if(CCollision::ProcessLineOfSight(CColLine(p0, p1), plane->GetMatrix(), *colModel, colPoint, minDist, false, false)){
				hitPos = colPoint.point;
				hitFrac = minDist;
				bHit = true;
			}
		}
		if(!bHit && !airtrainHullOnly){
			CVector closest;
			float d = CCollision::DistToLine(&p0, &p1, &plane->GetPosition(), closest);
			float thresh = (mi == MI_AIRTRAIN) ? 10.5f : 5.5f;
			if(d < thresh){
				hitPos = closest;
				hitFrac = Clamp((closest - p0).Magnitude() / segLen, 0.0f, 1.0f);
				bHit = true;
			}
		}
		if(bHit && hitFrac < bestFrac){
			bestFrac = hitFrac;
			bestPlaneIdx = i;
			bestHitPos = hitPos;
		}
	}

	if(bestPlaneIdx < 0)
		return false;

	if(pOutHit)
		*pOutHit = bestHitPos;
	if(pOutPlaneIdx)
		*pOutPlaneIdx = bestPlaneIdx;
	return true;
}

void
CPlane::ApplyGunSegmentHit(int32 planeIdx, const CVector &hitPos, float damage)
{
	if(planeIdx < 0 || planeIdx >= CPools::GetVehiclePool()->GetSize())
		return;
	CPlane *hitPlane = (CPlane*)CPools::GetVehiclePool()->GetSlot(planeIdx);
	if(!hitPlane || !hitPlane->IsPlane() || hitPlane->m_bHasBeenHit)
		return;

	for(int32 s = 0; s < 10; s++){
		CParticle::AddParticle(PARTICLE_SPARK, hitPos,
			CVector(CGeneral::GetRandomNumberInRange(-0.25f, 0.25f),
			        CGeneral::GetRandomNumberInRange(-0.25f, 0.25f),
			        CGeneral::GetRandomNumberInRange(-0.15f, 0.30f)));
	}
	CParticle::AddParticle(PARTICLE_BULLETHIT_SMOKE, hitPos, CVector(0.0f, 0.0f, 0.05f));

	hitPlane->m_fHealth -= damage;
	if(hitPlane->m_fHealth <= 0.0f){
		hitPlane->m_fHealth = 0.0f;
		TriggerPlaneHitDestruction(hitPlane, planeIdx, hitPos);
	}
}

bool
CPlane::TestGunSegmentCollision(const CVector &p0, const CVector &p1, float damage, CVector *pOutHit)
{
	int32 bestPlaneIdx = -1;
	CVector bestHitPos = p1;
	if(!FindClosestGunSegmentHit(p0, p1, &bestHitPos, &bestPlaneIdx))
		return false;
	if(pOutHit)
		*pOutHit = bestHitPos;
	ApplyGunSegmentHit(bestPlaneIdx, bestHitPos, damage);
	return true;
}

bool
CPlane::TestRocketCollision(CVector *rocketPos)
{
	return TestRocketSegmentCollision(*rocketPos, *rocketPos, nil);
}

void
CPlane::TestFighterCollision(CVehicle *pFighter)
{
#ifdef AERIAL_TARGETS_EXPANDED
	if(!pFighter || !pFighter->GetColModel())
		return;

	int32 i = CPools::GetVehiclePool()->GetSize();
	while(--i >= 0){
		CPlane *plane = (CPlane*)CPools::GetVehiclePool()->GetSlot(i);
		if(!plane || !plane->IsPlane() || plane->GetModelIndex() != MI_AIRTRAIN || !plane->bIsVisible || plane->m_bHasBeenHit)
			continue;
		if((plane->GetPosition() - pFighter->GetPosition()).MagnitudeSqr() > SQR(70.0f))
			continue;

		CColModel *planeCol = plane->GetColModel();
		if(!planeCol)
			continue;

		CColPoint aColPts[MAX_COLLISION_POINTS];
		CColPoint aLinePts[16];
		float aLineDists[16];
		for(int32 l = 0; l < 16; l++)
			aLineDists[l] = 1.0f;

		int32 numPts = CCollision::ProcessColModels(
			pFighter->GetMatrix(), *pFighter->GetColModel(),
			plane->GetMatrix(), *planeCol,
			aColPts, aLinePts, aLineDists);

		CVector avgNormal(0.0f, 0.0f, 0.0f);
		CVector avgPoint(0.0f, 0.0f, 0.0f);
		float maxDepth = 0.0f;
		int32 hitCount = 0;
		for(int32 p = 0; p < numPts; p++){
			avgNormal += aColPts[p].normal;
			avgPoint += aColPts[p].point;
			if(aColPts[p].depth > maxDepth)
				maxDepth = aColPts[p].depth;
			hitCount++;
		}
		int32 numLines = Min((int32)pFighter->GetColModel()->numLines, 16);
		for(int32 l = 0; l < numLines; l++){
			if(aLineDists[l] < 1.0f){
				avgNormal += aLinePts[l].normal;
				avgPoint += aLinePts[l].point;
				float lineDepth = (1.0f - aLineDists[l]) * 0.5f;
				if(lineDepth > maxDepth)
					maxDepth = lineDepth;
				hitCount++;
			}
		}

		if(hitCount > 0){
			if(avgNormal.MagnitudeSqr() > 0.0001f)
				avgNormal.Normalise();
			else
				avgNormal = CVector(0.0f, 0.0f, 1.0f);
			avgPoint *= (1.0f / (float)hitCount);

			pFighter->GetMatrix().GetPosition() += avgNormal * Min(maxDepth + 0.35f, 3.0f);
			CVector relVel = pFighter->m_vecMoveSpeed - plane->m_vecMoveSpeed;
			float impactVn = DotProduct(relVel, avgNormal);
			if(impactVn < 0.0f)
				pFighter->m_vecMoveSpeed -= avgNormal * (impactVn * 1.45f);

			static CVehicle *s_pLastFighterHitVeh = nil;
			static uint32 s_nLastFighterHitMs = 0;
			uint32 nowMs = CTimer::GetTimeInMilliseconds();
			if(s_pLastFighterHitVeh != pFighter || (uint32)(nowMs - s_nLastFighterHitMs) >= 300){
				pFighter->InflictDamage(plane, WEAPONTYPE_RAMMEDBYCAR, 140.0f, avgPoint);
				s_pLastFighterHitVeh = pFighter;
				s_nLastFighterHitMs = nowMs;
			}

			for(int32 sp = 0; sp < 10; sp++){
				CParticle::AddParticle(PARTICLE_SPARK, avgPoint,
					avgNormal * 0.4f + CVector(CGeneral::GetRandomNumberInRange(-0.3f, 0.3f), CGeneral::GetRandomNumberInRange(-0.3f, 0.3f), CGeneral::GetRandomNumberInRange(-0.2f, 0.4f)));
			}

			if((-impactVn > 0.25f) || (maxDepth > 0.6f)){
				plane->m_nFrameWhenHit = CTimer::GetFrameCounter();
				plane->m_bHasBeenHit = true;
				if(plane->m_nPlaneId >= 0 && plane->m_nPlaneId < 3){
					s_aAirtrainHitTimeMs[plane->m_nPlaneId] = CTimer::GetTimeInMilliseconds();
					s_aAirtrainExplodeStage[plane->m_nPlaneId] = 0;
				}
				CExplosion::AddExplosion(plane, FindPlayerPed(), EXPLOSION_HELI, avgPoint, 0);
				SpawnAirtrainExplosionDebris(avgPoint, 45);
				if(FindPlayerPed() && FindPlayerPed()->m_pWanted){
					FindPlayerPed()->m_pWanted->RegisterCrime_Immediately(CRIME_DESTROYED_CESSNA,
						avgPoint, s_nAirCrimeCounter++, false);
				}
			}
		}
	}
#endif
}

// unused
// BUG: not in CPlane in the game
void
CPlane::CreateIncomingCesna(void)
{
	if(CesnaMissionStatus == CESNA_STATUS_FLYING){
		CWorld::Remove(pDrugRunCesna);
		delete pDrugRunCesna;
		pDrugRunCesna = nil;
	}
	pDrugRunCesna = new CPlane(MI_DEADDODO, PERMANENT_VEHICLE);
	pDrugRunCesna->GetMatrix().SetTranslate(0.0f, 0.0f, 0.0f);
	pDrugRunCesna->SetStatus(STATUS_ABANDONED);
	pDrugRunCesna->bIsLocked = true;
	pDrugRunCesna->m_nPlaneId = 0;
	pDrugRunCesna->m_nCurPathNode = 0;
	pDrugRunCesna->m_bIsDrugRunCesna = true;
	CWorld::Add(pDrugRunCesna);

        CesnaMissionStatus = CESNA_STATUS_FLYING;
        CesnaMissionStartTime = CTimer::GetTimeInMilliseconds();
        printf("CPlane::CreateIncomingCesna(void)\n");
}

// unused
void
CPlane::CreateDropOffCesna(void)
{
	if(DropOffCesnaMissionStatus == CESNA_STATUS_FLYING){
		CWorld::Remove(pDropOffCesna);
		delete pDropOffCesna;
		pDropOffCesna = nil;
	}
	pDropOffCesna = new CPlane(MI_DEADDODO, PERMANENT_VEHICLE);
	pDropOffCesna->GetMatrix().SetTranslate(0.0f, 0.0f, 0.0f);
	pDropOffCesna->SetStatus(STATUS_ABANDONED);
	pDropOffCesna->bIsLocked = true;
	pDropOffCesna->m_nPlaneId = 0;
	pDropOffCesna->m_nCurPathNode = 0;
	pDropOffCesna->m_bIsDropOffCesna = true;
	CWorld::Add(pDropOffCesna);

        DropOffCesnaMissionStatus = CESNA_STATUS_FLYING;
        DropOffCesnaMissionStartTime = CTimer::GetTimeInMilliseconds();
        printf("CPlane::CreateDropOffCesna(void)\n");
}

// all unused
const CVector CPlane::FindDrugPlaneCoordinates(void) { return pDrugRunCesna->GetPosition(); }
const CVector CPlane::FindDropOffCesnaCoordinates(void) { return pDropOffCesna->GetPosition(); }
bool CPlane::HasCesnaLanded(void) { return CesnaMissionStatus == CESNA_STATUS_LANDED; }
bool CPlane::HasCesnaBeenDestroyed(void) { return CesnaMissionStatus == CESNA_STATUS_DESTROYED; }
bool CPlane::HasDropOffCesnaBeenShotDown(void) { return DropOffCesnaMissionStatus == CESNA_STATUS_DESTROYED; }

void
CPlane::Load(void)
{
	RemoveTemporaryPlanes();
#ifdef AERIAL_TARGETS_EXPANDED
	ResetAirtrainRuntimeState();
#endif
}

void
CPlane::Save(void)
{
	RemoveTemporaryPlanes();
}

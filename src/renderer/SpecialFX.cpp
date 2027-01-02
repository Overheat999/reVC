#include "common.h"
#include <algorithm>
#ifdef AIR_VIGILANTE_MISSION
#include "AirVigilanteMgr.h"
#endif

#include "SpecialFX.h"
#include "Performance.h"
#include "DistantCars.h"
#include "RenderBuffer.h"
#include "Timer.h"
#include "Pad.h"
#include "Sprite.h"
#include "Font.h"
#include "Text.h"
#include "TxdStore.h"
#include "FileMgr.h"
#include "FileLoader.h"
#include "Timecycle.h"
#include "Lights.h"
#include "PointLights.h"
#include "ModelIndices.h"
#include "NodeName.h"
#include "VisibilityPlugins.h"
#include "World.h"
#include "PlayerPed.h"
#include "Particle.h"
#include "Shadows.h"
#include "General.h"
#include "Camera.h"
#include "Shadows.h"
#include "main.h"
#include "ColStore.h"
#include "Coronas.h"
#include "Script.h"
#include "DMAudio.h"
#include "ModelInfo.h"
#include "Vehicle.h"
#include "Heli.h"
#include "Plane.h"
#include "Explosion.h"
#include "WaterLevel.h"
#include "Automobile.h"
#include "Replay.h"
#include "Pools.h"
#include "CutsceneMgr.h"
#ifdef AIR_UNIT_MANAGER
#include "AirUnitMgr.h"
#endif
#ifdef USS_NIMITZ_CARRIER
#include "NimitzMgr.h"
#endif
#include "VehicleWeaponMgr.h"
#ifdef JET_ENGINE_SFX
#include "sampman.h"
#endif

extern RwTexture *gpCloudTex[5];

RwIm3DVertex StreakVertices[4];
RwImVertexIndex StreakIndexList[12];

RwIm3DVertex TraceVertices[10];
static RwImVertexIndex TraceIndexList[48] = {0, 5, 7, 0, 7, 2, 0, 7, 5, 0, 2, 7, 0, 4, 9, 0,
										9, 5, 0, 9, 4, 0, 5, 9, 0, 1, 6, 0, 6, 5, 0, 6,
										1, 0, 5, 6, 0, 3, 8, 0, 8, 5, 0, 8, 3, 0, 5, 8 };

bool CSpecialFX::bVideoCam;
bool CSpecialFX::bLiftCam;
bool CSpecialFX::bSnapShotActive;
int32 CSpecialFX::SnapShotFrames;
static RwTexture* gpSmokeTrailTexture;


void
CSpecialFX::Init(void)
{
	CBulletTraces::Init();

	RwIm3DVertexSetU(&TraceVertices[0], 0.0);
	RwIm3DVertexSetV(&TraceVertices[0], 0.0);
	RwIm3DVertexSetU(&TraceVertices[1], 1.0);
	RwIm3DVertexSetV(&TraceVertices[1], 0.0);
	RwIm3DVertexSetU(&TraceVertices[2], 1.0);
	RwIm3DVertexSetV(&TraceVertices[2], 0.0);
	RwIm3DVertexSetU(&TraceVertices[3], 1.0);
	RwIm3DVertexSetV(&TraceVertices[3], 0.0);
	RwIm3DVertexSetU(&TraceVertices[4], 1.0);
	RwIm3DVertexSetV(&TraceVertices[4], 0.0);
	RwIm3DVertexSetU(&TraceVertices[5], 0.0);
	RwIm3DVertexSetU(&TraceVertices[6], 1.0);
	RwIm3DVertexSetU(&TraceVertices[7], 1.0);
	RwIm3DVertexSetU(&TraceVertices[8], 1.0);
	RwIm3DVertexSetU(&TraceVertices[9], 1.0);

	RwIm3DVertexSetU(&StreakVertices[0], 0.0f);
	RwIm3DVertexSetV(&StreakVertices[0], 0.0f);
	RwIm3DVertexSetU(&StreakVertices[1], 1.0f);
	RwIm3DVertexSetV(&StreakVertices[1], 0.0f);
	RwIm3DVertexSetU(&StreakVertices[2], 0.0f);
	RwIm3DVertexSetV(&StreakVertices[2], 0.0f);
	RwIm3DVertexSetU(&StreakVertices[3], 1.0f);
	RwIm3DVertexSetV(&StreakVertices[3], 0.0f);
	StreakIndexList[0] = 0;
	StreakIndexList[1] = 1;
	StreakIndexList[2] = 2;
	StreakIndexList[3] = 1;
	StreakIndexList[4] = 3;
	StreakIndexList[5] = 2;
	StreakIndexList[6] = 0;
	StreakIndexList[7] = 2;
	StreakIndexList[8] = 1;
	StreakIndexList[9] = 1;
	StreakIndexList[10] = 2;
	StreakIndexList[11] = 3;

	CMotionBlurStreaks::Init();
	CBrightLights::Init();
	CShinyTexts::Init();
	CMoneyMessages::Init();
	C3dMarkers::Init();
	CVehicle::ResetAceCombatState();
#ifdef JET_EXHAUST_FX
	CJetExhausts::Init();
#endif
#ifdef FIGHTER_MISSILES
	CFighterMissiles::Init();
	CFighterFlares::Init();
	CFighterRWR::Init();
#endif
	CFighterVulcanTracers::Init();
	CWingtipVortices::Init();
	CAirExplosions::Init();
#ifdef EXTENDED_RENDER_DISTANCE
	CDistantCars::Init();
#endif
	CSpecialFX::bSnapShotActive = false;
	CSpecialFX::bVideoCam = false;
	CSpecialFX::SnapShotFrames = 0;
	CSpecialFX::bLiftCam = false;
	CTxdStore::PushCurrentTxd();
	CTxdStore::SetCurrentTxd(CTxdStore::FindTxdSlot("particle"));
	if(gpSmokeTrailTexture == nil)
		gpSmokeTrailTexture = RwTextureRead("smoketrail", 0);
	CTxdStore::PopCurrentTxd();
}

void
CSpecialFX::AddWeaponStreak(int type)
{
	static CMatrix matrix;
	CVector start;
	CVector end;

	if (FindPlayerPed() != nil && FindPlayerPed()->m_pWeaponModel != nil) {
		switch (type) {
		case WEAPONTYPE_BASEBALLBAT:
			matrix = RwFrameGetLTM(RpAtomicGetFrame(FindPlayerPed()->m_pWeaponModel));
			start = matrix * CVector(0.02f, 0.05f, 0.07f);
			end = matrix * CVector(0.246f, 0.0325f, 0.796f);
			break;
		case WEAPONTYPE_GOLFCLUB:
			matrix = RwFrameGetLTM(RpAtomicGetFrame(FindPlayerPed()->m_pWeaponModel));
			start = matrix * CVector(0.02f, 0.05f, 0.07f);
			end = matrix * CVector(-0.054f, 0.0325f, 0.796f);
			break;
		case WEAPONTYPE_KATANA:
			matrix = RwFrameGetLTM(RpAtomicGetFrame(FindPlayerPed()->m_pWeaponModel));
			start = matrix * CVector(0.02f, 0.05f, 0.07f);
			end = matrix * CVector(0.096f, -0.0175f, 1.096f);
			break;
		default:
			return;
		}
		CMotionBlurStreaks::RegisterStreak((uintptr)FindPlayerPed()->m_pWeaponModel, 100, 100, 100, start, end);
	}
}

RwObject*
LookForBatCB(RwObject *object, void *data)
{
	static CMatrix MatLTM;

	if(CVisibilityPlugins::GetAtomicModelInfo((RpAtomic*)object) == (CSimpleModelInfo*)data){
		MatLTM = CMatrix(RwFrameGetLTM(RpAtomicGetFrame((RpAtomic*)object)));
		CVector p1 = MatLTM * CVector(0.02f, 0.05f, 0.07f);
		CVector p2 = MatLTM * CVector(0.246f, 0.0325f, 0.796f);
		CMotionBlurStreaks::RegisterStreak((uintptr)object, 100, 100, 100, p1, p2);
	}
	return nil;
}

void
CSpecialFX::Update(void)
{
	CMotionBlurStreaks::Update();
	CBulletTraces::Update();
	if (!CReplay::IsPlayingBack()) {
#ifdef FIGHTER_MISSILES
		CFighterFlares::Update();
		CFighterMissiles::Update();
		CFighterRWR::Update();
#endif
		CFighterVulcanTracers::Update();
		CWingtipVortices::Update();
		CAirExplosions::Update();
	}
}

void
CSpecialFX::Shutdown(void)
{
	C3dMarkers::Shutdown();
#ifdef FIGHTER_MISSILES
	CFighterMissiles::Shutdown();
	CFighterFlares::Shutdown();
	CFighterRWR::Reset();
#endif
	CFighterVulcanTracers::Shutdown();
	CWingtipVortices::Shutdown();
	CVehicleWeaponMgr::Shutdown();
	CAirExplosions::Shutdown();
#ifdef EXTENDED_RENDER_DISTANCE
	CDistantCars::Shutdown();
#endif
	if (gpSmokeTrailTexture) {
		RwTextureDestroy(gpSmokeTrailTexture);
		gpSmokeTrailTexture = nil;
	}
}

void
CSpecialFX::Render(void)
{
	PUSH_RENDERGROUP("CSpecialFX::Render");
	CMotionBlurStreaks::Render();
	CBulletTraces::Render();
	CBrightLights::Render();
	CShinyTexts::Render();
	CMoneyMessages::Render();
#ifdef NEW_RENDERER
	if(!(gbNewRenderer && FredIsInFirstPersonCam()))
#endif
	C3dMarkers::Render();
	if (!CReplay::IsPlayingBack()) {
#ifdef FIGHTER_MISSILES
		CFighterMissiles::Render();
		CFighterFlares::Render();
#endif
		CFighterVulcanTracers::Render();
		CVehicleWeaponMgr::Render();
	}
#ifdef JET_EXHAUST_FX
	CJetExhausts::Render();
#endif
	if (!CReplay::IsPlayingBack()) {
		CWingtipVortices::Render();
		CAirExplosions::Render();
	}
	POP_RENDERGROUP();
}

void
CSpecialFX::Render2DFXs(void)
{
	if (CSpecialFX::bVideoCam) {
		CFont::SetScale(SCREEN_SCALE_X(1.5f), SCREEN_SCALE_Y(1.5f));
		CFont::SetJustifyOff();
		CFont::SetBackgroundOff();
		CFont::SetCentreSize(SCREEN_SCALE_X(620.0f)); // unused
		CFont::SetCentreOff();
		CFont::SetPropOn();
		CFont::SetColor(CRGBA(0, 255, 0, 200));
		CFont::SetFontStyle(FONT_LOCALE(FONT_STANDARD));
		sprintf(gString, "%d", CTimer::GetFrameCounter() & 0x3F); // mb % 63
		AsciiToUnicode(gString, gUString);
		CFont::PrintString(SCREEN_WIDTH * 8 / 10, SCREEN_HEIGHT * 8 / 10, gUString);
		for (int32 i = 0; i < SCREEN_HEIGHT; i += 4) {
			RwRenderStateSet(rwRENDERSTATESRCBLEND, (void *)rwBLENDONE);
			RwRenderStateSet(rwRENDERSTATEDESTBLEND, (void *)rwBLENDONE);
			CSprite2d::Draw2DPolygon(0.0f, i, SCREEN_WIDTH, i, 0.0f, i+1, SCREEN_WIDTH, i+1, CRGBA(0, 100, 0, 100));
			RwRenderStateSet(rwRENDERSTATESRCBLEND, (void*)rwBLENDSRCALPHA);
			RwRenderStateSet(rwRENDERSTATEDESTBLEND, (void*)rwBLENDINVSRCALPHA);
			CSprite2d::Draw2DPolygon(0.0f, i+2, SCREEN_WIDTH, i+2, 0.0f, i+3, SCREEN_WIDTH, i+3, CRGBA(0, 0, 0, 150));
		}
		int32 tmp = (CTimer::GetTimeInMilliseconds() & 0x7ff) * (SCREEN_HEIGHT + 70.0f) / 2048 - 70.0f; //mb % 2048
		RwRenderStateSet(rwRENDERSTATESRCBLEND, (void*)rwBLENDSRCALPHA);
		RwRenderStateSet(rwRENDERSTATEDESTBLEND, (void*)rwBLENDINVSRCALPHA);
		CSprite2d::Draw2DPolygon(0.0, tmp, SCREEN_WIDTH, tmp, 0.0, tmp + 70.0f, SCREEN_WIDTH, tmp + 70.0f , CRGBA(0, 100, 0, 60));
	}
	if (CSpecialFX::bLiftCam) {
		CFont::SetScale(SCREEN_SCALE_X(1.5f), SCREEN_SCALE_Y(1.5f));
		CFont::SetJustifyOff();
		CFont::SetBackgroundOff();
		CFont::SetCentreSize(SCREEN_SCALE_X(620.0f)); // unused
		CFont::SetCentreOff();
		CFont::SetPropOn();
		CFont::SetColor(CRGBA(100, 100, 100, 200));
		CFont::SetFontStyle(FONT_LOCALE(FONT_STANDARD));
		for (int32 i = 0; i < SCREEN_HEIGHT; i += 4) {
			RwRenderStateSet(rwRENDERSTATESRCBLEND, (void*)rwBLENDONE);
			RwRenderStateSet(rwRENDERSTATEDESTBLEND, (void*)rwBLENDONE);
			CSprite2d::Draw2DPolygon(0.0f, i, SCREEN_WIDTH, i, 0.0f, i + 1, SCREEN_WIDTH, i + 1, CRGBA(100, 100, 100, 100));
			RwRenderStateSet(rwRENDERSTATESRCBLEND, (void*)rwBLENDSRCALPHA);
			RwRenderStateSet(rwRENDERSTATEDESTBLEND, (void*)rwBLENDINVSRCALPHA);
			CSprite2d::Draw2DPolygon(0.0f, i + 2, SCREEN_WIDTH, i + 2, 0.0f, i + 3, SCREEN_WIDTH, i + 3, CRGBA(0, 0, 0, 150));
		}
		int32 tmp = (CTimer::GetTimeInMilliseconds() & 0x7ff) * (SCREEN_HEIGHT + 70.0f) / 2048 - 70.0f; //mb % 2048
		RwRenderStateSet(rwRENDERSTATESRCBLEND, (void*)rwBLENDSRCALPHA);
		RwRenderStateSet(rwRENDERSTATEDESTBLEND, (void*)rwBLENDINVSRCALPHA);
		CSprite2d::Draw2DPolygon(0.0, tmp, SCREEN_WIDTH, tmp, 0.0, tmp + 70.0f, SCREEN_WIDTH, tmp + 70.0f, CRGBA(100, 100, 100, 60));
		for (int32 i = 0; i < 200; i++) {
			int32 posX = CGeneral::GetRandomNumber() % (int32)SCREEN_WIDTH;
			int32 posY = CGeneral::GetRandomNumber() % (int32)SCREEN_HEIGHT;
			CSprite2d::DrawRect(CRect(posX, posY + 2, posX+20, posY), CRGBA(255, 255, 255, 64));
		}
	}
	if (CSpecialFX::bSnapShotActive) {
		if (++CSpecialFX::SnapShotFrames > 20) {
			CSpecialFX::bSnapShotActive = false;
			CTimer::SetTimeScale(1.0f);
		} else {
			CTimer::SetTimeScale(0.0f); //in andro it's 0.00001
			if (CSpecialFX::SnapShotFrames < 10) {
				int32 tmp = (255 - 255 * CSpecialFX::SnapShotFrames / 10) * 0.65f;
				RwRenderStateSet(rwRENDERSTATESRCBLEND, (void*)rwBLENDONE);
				RwRenderStateSet(rwRENDERSTATEDESTBLEND, (void*)rwBLENDONE);
				CSprite2d::Draw2DPolygon(0.0f, 0.0f, SCREEN_WIDTH, 0.0f, 0.0f, SCREEN_HEIGHT, SCREEN_WIDTH, SCREEN_HEIGHT, CRGBA(tmp, tmp, tmp, tmp));
				RwRenderStateSet(rwRENDERSTATESRCBLEND, (void*)rwBLENDSRCALPHA);
				RwRenderStateSet(rwRENDERSTATEDESTBLEND, (void*)rwBLENDINVSRCALPHA);
			}
		}
	}
}

CRegisteredMotionBlurStreak CMotionBlurStreaks::aStreaks[NUMMBLURSTREAKS];

void
CRegisteredMotionBlurStreak::Update(void)
{
	int i;
	bool wasUpdated;
	bool lastWasUpdated = false;
	for(i = 2; i > 0; i--){
		m_pos1[i] = m_pos1[i-1];
		m_pos2[i] = m_pos2[i-1];
		m_isValid[i] = m_isValid[i-1];
		wasUpdated = true;
		if(!lastWasUpdated && !m_isValid[i])
			wasUpdated = false;
		lastWasUpdated = wasUpdated;
	}
	m_isValid[0] = false;
	if(!wasUpdated)
		m_id = 0;
}

void
CRegisteredMotionBlurStreak::Render(void)
{
	int i;
	int a1, a2;
	for(i = 0; i < 2; i++)
		if(m_isValid[i] && m_isValid[i+1]){
			a1 = (255/3)*(3-i)/3;
			RwIm3DVertexSetRGBA(&StreakVertices[0], m_red, m_green, m_blue, a1);
			RwIm3DVertexSetRGBA(&StreakVertices[1], m_red, m_green, m_blue, a1);
			a2 = (255/3)*(3-(i+1))/3;
			RwIm3DVertexSetRGBA(&StreakVertices[2], m_red, m_green, m_blue, a2);
			RwIm3DVertexSetRGBA(&StreakVertices[3], m_red, m_green, m_blue, a2);
			RwIm3DVertexSetPos(&StreakVertices[0], m_pos1[i].x, m_pos1[i].y, m_pos1[i].z);
			RwIm3DVertexSetPos(&StreakVertices[1], m_pos2[i].x, m_pos2[i].y, m_pos2[i].z);
			RwIm3DVertexSetPos(&StreakVertices[2], m_pos1[i+1].x, m_pos1[i+1].y, m_pos1[i+1].z);
			RwIm3DVertexSetPos(&StreakVertices[3], m_pos2[i+1].x, m_pos2[i+1].y, m_pos2[i+1].z);
			LittleTest();
			if(RwIm3DTransform(StreakVertices, 4, nil, rwIM3D_VERTEXUV)){
				RwIm3DRenderIndexedPrimitive(rwPRIMTYPETRILIST, StreakIndexList, 12);
				RwIm3DEnd();
			}
		}
}

void
CMotionBlurStreaks::Init(void)
{
	int i;
	for(i = 0; i < NUMMBLURSTREAKS; i++)
		aStreaks[i].m_id = 0;
}

void
CMotionBlurStreaks::Update(void)
{
	int i;
	for(i = 0; i < NUMMBLURSTREAKS; i++)
		if(aStreaks[i].m_id != 0)
			aStreaks[i].Update();
}

void
CMotionBlurStreaks::RegisterStreak(uintptr id, uint8 r, uint8 g, uint8 b, CVector p1, CVector p2)
{
	int i;

	for(i = 0; i < NUMMBLURSTREAKS; i++){
		if(aStreaks[i].m_id == id){
			// Found a streak from last frame, update
			aStreaks[i].m_red = r;
			aStreaks[i].m_green = g;
			aStreaks[i].m_blue = b;
			aStreaks[i].m_pos1[0] = p1;
			aStreaks[i].m_pos2[0] = p2;
			aStreaks[i].m_isValid[0] = true;
			return;
		}
	}

	// Find free slot
	for(i = 0; aStreaks[i].m_id != 0 ; i++)
		if(i == NUMMBLURSTREAKS-1)
			return;

	// Create a new streak
	aStreaks[i].m_id = id;
	aStreaks[i].m_red = r;
	aStreaks[i].m_green = g;
	aStreaks[i].m_blue = b;
	aStreaks[i].m_pos1[0] = p1;
	aStreaks[i].m_pos2[0] = p2;
	aStreaks[i].m_isValid[0] = true;
	aStreaks[i].m_isValid[1] = false;
	aStreaks[i].m_isValid[2] = false;
}

void
CMotionBlurStreaks::Render(void)
{
	bool setRenderStates = false;
	int i;
	for(i = 0; i < NUMMBLURSTREAKS; i++)
		if(aStreaks[i].m_id != 0){
			if(!setRenderStates){
				RwRenderStateSet(rwRENDERSTATEZWRITEENABLE, (void*)FALSE);
				RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, (void*)TRUE);
				RwRenderStateSet(rwRENDERSTATEFOGENABLE, (void *)TRUE);
				RwRenderStateSet(rwRENDERSTATEFOGCOLOR,
					(void*)(uintptr)RWRGBALONG(CTimeCycle::GetFogRed(), CTimeCycle::GetFogGreen(), CTimeCycle::GetFogBlue(), 255));
				RwRenderStateSet(rwRENDERSTATESRCBLEND, (void*)rwBLENDSRCALPHA);
				RwRenderStateSet(rwRENDERSTATEDESTBLEND, (void*)rwBLENDINVSRCALPHA);
				RwRenderStateSet(rwRENDERSTATETEXTURERASTER, (void*)FALSE);
 				setRenderStates = true;
			}
			aStreaks[i].Render();
		}
	if(setRenderStates){
		RwRenderStateSet(rwRENDERSTATEZWRITEENABLE, (void*)TRUE);
		RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, (void*)FALSE);
		RwRenderStateSet(rwRENDERSTATEFOGENABLE, (void *)FALSE);
	}
}


CBulletTrace CBulletTraces::aTraces[NUMBULLETTRACES];

void CBulletTraces::Init(void)
{
	for (int i = 0; i < NUMBULLETTRACES; i++)
		aTraces[i].m_bInUse = false;
}

void CBulletTraces::AddTrace(CVector* start, CVector* end, float thickness, uint32 lifeTime, uint8 visibility)
{
	int32 enabledCount;
	uint32 modifiedLifeTime;
	int32 nextSlot;

	enabledCount = 0;
	for (int i = 0; i < NUMBULLETTRACES; i++)
		if (aTraces[i].m_bInUse)
			enabledCount++;
	if (enabledCount >= 10)
		modifiedLifeTime = lifeTime / 4;
	else if (enabledCount >= 5)
		modifiedLifeTime = lifeTime / 2;
	else
		modifiedLifeTime = lifeTime;

	nextSlot = 0;
	for (int i = 0; nextSlot < NUMBULLETTRACES && aTraces[i].m_bInUse; i++)
		nextSlot++;
	if (nextSlot < 16) {
		aTraces[nextSlot].m_vecStartPos = *start;
		aTraces[nextSlot].m_vecEndPos = *end;
		aTraces[nextSlot].m_bInUse = true;
		aTraces[nextSlot].m_nCreationTime = CTimer::GetTimeInMilliseconds();
		aTraces[nextSlot].m_fVisibility = visibility;
		aTraces[nextSlot].m_fThickness = thickness;
		aTraces[nextSlot].m_nLifeTime = modifiedLifeTime;
	}

	float startProjFwd = DotProduct(TheCamera.GetForward(), *start - TheCamera.GetPosition());
	float endProjFwd = DotProduct(TheCamera.GetForward(), *end - TheCamera.GetPosition());
	if (startProjFwd * endProjFwd < 0.0f) { //if one of point behind us and second before us
		float fStartDistFwd = Abs(startProjFwd) / (Abs(startProjFwd) + Abs(endProjFwd));

		float startProjUp = DotProduct(TheCamera.GetUp(), *start - TheCamera.GetPosition());
		float endProjUp = DotProduct(TheCamera.GetUp(), *end - TheCamera.GetPosition());
		float distUp = (endProjUp - startProjUp) * fStartDistFwd + startProjUp;

		float startProjRight = DotProduct(TheCamera.GetRight(), *start - TheCamera.GetPosition());
		float endProjRight = DotProduct(TheCamera.GetRight(), *end - TheCamera.GetPosition());
		float distRight = (endProjRight - startProjRight) * fStartDistFwd + startProjRight;

		float dist = Sqrt(SQR(distUp) + SQR(distRight));
		if (dist < 2.0f) {
			if(distRight < 0.0f)
				DMAudio.PlayFrontEndSound(SOUND_BULLETTRACE_2, 127 * (1.0f - dist * 0.5f));
			else
				DMAudio.PlayFrontEndSound(SOUND_BULLETTRACE_1, 127 * (1.0f - dist * 0.5f));
		}
	}
}

void CBulletTraces::AddTrace(CVector* start, CVector* end, int32 weaponType, class CEntity* shooter)
{
	CPhysical* player;
	float speed;
	int16 camMode;
	
	if (shooter == (CEntity*)FindPlayerPed() || (FindPlayerVehicle() != nil && FindPlayerVehicle() == (CVehicle*)shooter)) {
		camMode = TheCamera.Cams[TheCamera.ActiveCam].Mode;
		if (camMode == CCam::MODE_M16_1STPERSON
			|| camMode == CCam::MODE_CAMERA
			|| camMode == CCam::MODE_SNIPER
			|| camMode == CCam::MODE_M16_1STPERSON_RUNABOUT
			|| camMode == CCam::MODE_ROCKETLAUNCHER
			|| camMode == CCam::MODE_ROCKETLAUNCHER_RUNABOUT
			|| camMode == CCam::MODE_SNIPER_RUNABOUT
			|| camMode == CCam::MODE_HELICANNON_1STPERSON) {

			player = FindPlayerVehicle() ? (CPhysical*)FindPlayerVehicle() : (CPhysical*)FindPlayerPed();
			speed = player->m_vecMoveSpeed.Magnitude();
			if (speed < 0.05f)
				return;
		}
	}

	switch (weaponType) {
	case WEAPONTYPE_PYTHON:
	case WEAPONTYPE_SHOTGUN:
	case WEAPONTYPE_SPAS12_SHOTGUN:
	case WEAPONTYPE_STUBBY_SHOTGUN:
		CBulletTraces::AddTrace(start, end, 0.7f, 1000, 200);
		break;
	case WEAPONTYPE_M4:
	case WEAPONTYPE_RUGER:
	case WEAPONTYPE_M249:
	case WEAPONTYPE_M16A1:
	case WEAPONTYPE_SNIPERRIFLE:
	case WEAPONTYPE_LASERSCOPE:
	case WEAPONTYPE_M60:
	case WEAPONTYPE_MINIGUN:
	case WEAPONTYPE_HELICANNON:
		CBulletTraces::AddTrace(start, end, 1.0f, 2000, 220);
		break;
	default:
		CBulletTraces::AddTrace(start, end, 0.4f, 750, 150);
		break;
	}
}

void CBulletTraces::Render(void)
{
	for (int i = 0; i < NUMBULLETTRACES; i++) {
		if (!aTraces[i].m_bInUse)
			continue;
		RwRenderStateSet(rwRENDERSTATEZWRITEENABLE, (void*)FALSE);
		RwRenderStateSet(rwRENDERSTATESRCBLEND, (void*)rwBLENDSRCALPHA);
		RwRenderStateSet(rwRENDERSTATEDESTBLEND, (void*)rwBLENDINVSRCALPHA);
		RwRenderStateSet(rwRENDERSTATETEXTURERASTER, RwTextureGetRaster(gpSmokeTrailTexture));

#ifdef FIX_BUGS
		const uint32 elapsed = CTimer::GetTimeInMilliseconds() - aTraces[i].m_nCreationTime;
		float timeAlive = (float)(elapsed < aTraces[i].m_nLifeTime ? elapsed : aTraces[i].m_nLifeTime);
#else
		float timeAlive = CTimer::GetTimeInMilliseconds() - aTraces[i].m_nCreationTime;
#endif

		float traceThickness = aTraces[i].m_fThickness * timeAlive / aTraces[i].m_nLifeTime;
		CVector horizontalOffset = aTraces[i].m_vecEndPos - aTraces[i].m_vecStartPos;
		horizontalOffset.Normalise();
		horizontalOffset *= traceThickness;

		//then closer trace to die then it more transparent
		uint8 nAlphaValue = aTraces[i].m_fVisibility * (aTraces[i].m_nLifeTime - timeAlive) / aTraces[i].m_nLifeTime;

		CVector start = aTraces[i].m_vecStartPos;
		CVector end = aTraces[i].m_vecEndPos;
		float startProj = DotProduct(start - TheCamera.GetPosition(), TheCamera.GetForward()) - 0.7f;
		float endProj = DotProduct(end - TheCamera.GetPosition(), TheCamera.GetForward()) - 0.7f;
		if (startProj < 0.0f && endProj < 0.0f) //we dont need render trace behind us
			continue;

		if (startProj < 0.0f) { //if strat behind us move it closer
			float absStartProj = Abs(startProj);
			float absEndProj = Abs(endProj);
			start = (absEndProj * start + absStartProj * end) / (absStartProj + absEndProj);
		} else if (endProj < 0.0f) {
			float absStartProj = Abs(startProj);
			float absEndProj = Abs(endProj);
			end = (absEndProj * start + absStartProj * end) / (absStartProj + absEndProj);
		}

		//we divide trace at three parts
		CVector start2 = (7.0f * start + end) / 8;
		CVector end2 = (7.0f * end + start) / 8;

		RwIm3DVertexSetV(&TraceVertices[5], 10.0f);
		RwIm3DVertexSetV(&TraceVertices[6], 10.0f);
		RwIm3DVertexSetV(&TraceVertices[7], 10.0f);
		RwIm3DVertexSetV(&TraceVertices[8], 10.0f);
		RwIm3DVertexSetV(&TraceVertices[9], 10.0f);

		RwIm3DVertexSetRGBA(&TraceVertices[0], 255, 255, 255, nAlphaValue);
		RwIm3DVertexSetRGBA(&TraceVertices[1], 255, 255, 255, nAlphaValue);
		RwIm3DVertexSetRGBA(&TraceVertices[2], 255, 255, 255, nAlphaValue);
		RwIm3DVertexSetRGBA(&TraceVertices[3], 255, 255, 255, nAlphaValue);
		RwIm3DVertexSetRGBA(&TraceVertices[4], 255, 255, 255, nAlphaValue);
		RwIm3DVertexSetRGBA(&TraceVertices[5], 255, 255, 255, nAlphaValue);
		RwIm3DVertexSetRGBA(&TraceVertices[6], 255, 255, 255, nAlphaValue);
		RwIm3DVertexSetRGBA(&TraceVertices[7], 255, 255, 255, nAlphaValue);
		RwIm3DVertexSetRGBA(&TraceVertices[8], 255, 255, 255, nAlphaValue);
		RwIm3DVertexSetRGBA(&TraceVertices[9], 255, 255, 255, nAlphaValue);
		//two points in center
		RwIm3DVertexSetPos(&TraceVertices[0], start2.x, start2.y, start2.z);
		RwIm3DVertexSetPos(&TraceVertices[5], end2.x, end2.y, end2.z);
		//vertical planes
		RwIm3DVertexSetPos(&TraceVertices[1], start2.x, start2.y, start2.z + traceThickness);
		RwIm3DVertexSetPos(&TraceVertices[3], start2.x, start2.y, start2.z - traceThickness);
		RwIm3DVertexSetPos(&TraceVertices[6], end2.x, end2.y, end2.z + traceThickness);
		RwIm3DVertexSetPos(&TraceVertices[8], end2.x, end2.y, end2.z - traceThickness);
		//horizontal planes
		RwIm3DVertexSetPos(&TraceVertices[2], start2.x + horizontalOffset.y, start2.y - horizontalOffset.x, start2.z);
		RwIm3DVertexSetPos(&TraceVertices[7], end2.x + horizontalOffset.y, end2.y - horizontalOffset.x, end2.z);
#ifdef FIX_BUGS //this point calculated wrong for some reason
		RwIm3DVertexSetPos(&TraceVertices[4], start2.x - horizontalOffset.y, start2.y + horizontalOffset.x, start2.z);
		RwIm3DVertexSetPos(&TraceVertices[9], end2.x - horizontalOffset.y, end2.y + horizontalOffset.x, end2.z);
#else
		RwIm3DVertexSetPos(&TraceVertices[4], start2.x - horizontalOffset.y, start2.y - horizontalOffset.y, start2.z);
		RwIm3DVertexSetPos(&TraceVertices[9], end2.x - horizontalOffset.y, end2.y - horizontalOffset.y, end2.z);
#endif

		if (RwIm3DTransform(TraceVertices, ARRAY_SIZE(TraceVertices), nil, 1)) {
			RwIm3DRenderIndexedPrimitive(rwPRIMTYPETRILIST, TraceIndexList, ARRAY_SIZE(TraceIndexList));
			RwIm3DEnd();
		}

		RwIm3DVertexSetV(&TraceVertices[5], 2.0f);
		RwIm3DVertexSetV(&TraceVertices[6], 2.0f);
		RwIm3DVertexSetV(&TraceVertices[7], 2.0f);
		RwIm3DVertexSetV(&TraceVertices[8], 2.0f);
		RwIm3DVertexSetV(&TraceVertices[9], 2.0f);
		RwIm3DVertexSetRGBA(&TraceVertices[0], 255, 255, 255, 0);
		RwIm3DVertexSetRGBA(&TraceVertices[1], 255, 255, 255, 0);
		RwIm3DVertexSetRGBA(&TraceVertices[2], 255, 255, 255, 0);
		RwIm3DVertexSetRGBA(&TraceVertices[3], 255, 255, 255, 0);
		RwIm3DVertexSetRGBA(&TraceVertices[4], 255, 255, 255, 0);

		RwIm3DVertexSetPos(&TraceVertices[0], start.x, start.y, start.z);
		RwIm3DVertexSetPos(&TraceVertices[1], start.x, start.y, start.z + traceThickness);
		RwIm3DVertexSetPos(&TraceVertices[3], start.x, start.y, start.z - traceThickness);
		RwIm3DVertexSetPos(&TraceVertices[2], start.x + horizontalOffset.y, start.y - horizontalOffset.x, start.z);

		RwIm3DVertexSetPos(&TraceVertices[5], start2.x, start2.y, start2.z);
		RwIm3DVertexSetPos(&TraceVertices[6], start2.x, start2.y, start2.z + traceThickness);
		RwIm3DVertexSetPos(&TraceVertices[8], start2.x, start2.y, start2.z - traceThickness);
		RwIm3DVertexSetPos(&TraceVertices[7], start2.x + horizontalOffset.y, start2.y - horizontalOffset.x, start2.z);
#ifdef FIX_BUGS
		RwIm3DVertexSetPos(&TraceVertices[4], start.x - horizontalOffset.y, start.y + horizontalOffset.x, start.z);
		RwIm3DVertexSetPos(&TraceVertices[9], start2.x - horizontalOffset.y, start2.y + horizontalOffset.x, start2.z);
#else
		RwIm3DVertexSetPos(&TraceVertices[4], start.x - horizontalOffset.y, start.y - horizontalOffset.y, start.z);
		RwIm3DVertexSetPos(&TraceVertices[9], start2.x - horizontalOffset.y, start2.y - horizontalOffset.y, start2.z);
#endif

		if (RwIm3DTransform(TraceVertices, ARRAY_SIZE(TraceVertices), nil, rwIM3D_VERTEXUV)) {
			RwIm3DRenderIndexedPrimitive(rwPRIMTYPETRILIST, TraceIndexList, ARRAY_SIZE(TraceIndexList));
			RwIm3DEnd();
		}

		RwIm3DVertexSetPos(&TraceVertices[1], end.x, end.y, end.z);
		RwIm3DVertexSetPos(&TraceVertices[2], end.x, end.y, end.z + traceThickness);
		RwIm3DVertexSetPos(&TraceVertices[4], end.x, end.y, end.z - traceThickness);
		RwIm3DVertexSetPos(&TraceVertices[3], end.x + horizontalOffset.y, end.y - horizontalOffset.x, end.z);

		RwIm3DVertexSetPos(&TraceVertices[5], end2.x, end2.y, end2.z);
		RwIm3DVertexSetPos(&TraceVertices[6], end2.x, end2.y, end2.z + traceThickness);
		RwIm3DVertexSetPos(&TraceVertices[8], end2.x, end2.y, end2.z - traceThickness);
		RwIm3DVertexSetPos(&TraceVertices[7], end2.x + horizontalOffset.y, end2.y - horizontalOffset.x, end2.z);
#ifdef FIX_BUGS
		RwIm3DVertexSetPos(&TraceVertices[5], end.x - horizontalOffset.y, end.y + horizontalOffset.x, end.z);
		RwIm3DVertexSetPos(&TraceVertices[9], end2.x - horizontalOffset.y, end2.y + horizontalOffset.x, end2.z);
#else
		RwIm3DVertexSetPos(&TraceVertices[5], end.x - horizontalOffset.y, end.y - horizontalOffset.y, end.z);
		RwIm3DVertexSetPos(&TraceVertices[9], end2.x - horizontalOffset.y, end2.y - horizontalOffset.y, end2.z);
#endif

		if (RwIm3DTransform(TraceVertices, ARRAY_SIZE(TraceVertices), nil, rwIM3D_VERTEXUV)) {
			RwIm3DRenderIndexedPrimitive(rwPRIMTYPETRILIST, TraceIndexList, ARRAY_SIZE(TraceIndexList));
			RwIm3DEnd();
		}
	}
	RwRenderStateSet(rwRENDERSTATEZWRITEENABLE, (void*)TRUE);
	RwRenderStateSet(rwRENDERSTATESRCBLEND, (void*)rwBLENDSRCALPHA);
	RwRenderStateSet(rwRENDERSTATEDESTBLEND, (void*)rwBLENDINVSRCALPHA);
}

void CBulletTraces::Update(void)
{
	for (int i = 0; i < NUMBULLETTRACES; i++) {
		if (aTraces[i].m_bInUse)
			aTraces[i].Update();
	}
}

void CBulletTrace::Update(void)
{
	if (CTimer::GetTimeInMilliseconds() - m_nCreationTime >= m_nLifeTime)
		m_bInUse = false;
}

RpAtomic *
MarkerAtomicCB(RpAtomic *atomic, void *data)
{
	*(RpAtomic**)data = atomic;
	return atomic;
}

bool
C3dMarker::AddMarker(uint32 identifier, uint16 type, float fSize, uint8 r, uint8 g, uint8 b, uint8 a, uint16 pulsePeriod, float pulseFraction, int16 rotateRate)
{
	m_nIdentifier = identifier;

	m_Matrix.SetUnity();

	RpAtomic *origAtomic;
	origAtomic = nil;
	RpClumpForAllAtomics(C3dMarkers::m_pRpClumpArray[type], MarkerAtomicCB, &origAtomic);

	RpAtomic *atomic = RpAtomicClone(origAtomic);
	RwFrame *frame = RwFrameCreate();
	RpAtomicSetFrame(atomic, frame);
	CVisibilityPlugins::SetAtomicRenderCallback(atomic, nil);
	
	RpGeometry *geometry = RpAtomicGetGeometry(atomic);
	RpGeometrySetFlags(geometry, RpGeometryGetFlags(geometry) | rpGEOMETRYMODULATEMATERIALCOLOR);

	m_pAtomic = atomic;
	m_Matrix.Attach(RwFrameGetMatrix(RpAtomicGetFrame(m_pAtomic)));
	m_pMaterial = RpGeometryGetMaterial(geometry, 0);
	m_fSize = fSize;
	m_fStdSize = m_fSize;
	m_Color.red = r;
	m_Color.green = g;
	m_Color.blue = b;
	m_Color.alpha = a;
	m_nPulsePeriod = pulsePeriod;
	m_fPulseFraction = pulseFraction;
	m_nRotateRate = rotateRate;
	m_nStartTime = CTimer::GetTimeInMilliseconds();
	m_nType = type;
	return m_pAtomic != nil;
}

void
C3dMarker::DeleteMarkerObject()
{
	RwFrame *frame;

	m_nIdentifier = 0;
	m_nStartTime = 0;
	m_bIsUsed = false;
	m_bFindZOnNextPlacement = false;
	m_nType = MARKERTYPE_INVALID;

	frame = RpAtomicGetFrame(m_pAtomic);
	RpAtomicDestroy(m_pAtomic);
	RwFrameDestroy(frame);
	m_pAtomic = nil;
}

void
C3dMarker::Render()
{
	if (m_pAtomic == nil) return;

	RpMaterialSetColor(m_pMaterial, &m_Color);

	m_Matrix.UpdateRW();

	CMatrix matrix;
	matrix.Attach(m_Matrix.m_attachment);
	matrix.Scale(m_fSize);
	matrix.UpdateRW();

	RwFrameUpdateObjects(RpAtomicGetFrame(m_pAtomic));
	SetBrightMarkerColours(m_fBrightness);
	if (m_nType != MARKERTYPE_ARROW)
		RwRenderStateSet(rwRENDERSTATEZWRITEENABLE, (void*)FALSE);
	RpAtomicRender(m_pAtomic);
	if (m_nType != MARKERTYPE_ARROW)
		RwRenderStateSet(rwRENDERSTATEZWRITEENABLE, (void*)TRUE);
	ReSetAmbientAndDirectionalColours();
}

C3dMarker C3dMarkers::m_aMarkerArray[NUM3DMARKERS];
int32 C3dMarkers::NumActiveMarkers;
RpClump* C3dMarkers::m_pRpClumpArray[NUMMARKERTYPES];

void
C3dMarkers::Init()
{
	for (int i = 0; i < NUM3DMARKERS; i++) {
		m_aMarkerArray[i].m_pAtomic = nil;
		m_aMarkerArray[i].m_nType = MARKERTYPE_INVALID;
		m_aMarkerArray[i].m_bIsUsed = false;
		m_aMarkerArray[i].m_bFindZOnNextPlacement = false;
		m_aMarkerArray[i].m_nIdentifier = 0;
		m_aMarkerArray[i].m_Color.red = 255;
		m_aMarkerArray[i].m_Color.green = 255;
		m_aMarkerArray[i].m_Color.blue = 255;
		m_aMarkerArray[i].m_Color.alpha = 255;
		m_aMarkerArray[i].m_nPulsePeriod = 1024;
		m_aMarkerArray[i].m_nRotateRate = 5;
		m_aMarkerArray[i].m_nStartTime = 0;
		m_aMarkerArray[i].m_fPulseFraction = 0.25f;
		m_aMarkerArray[i].m_fStdSize = 1.0f;
		m_aMarkerArray[i].m_fSize = 1.0f;
		m_aMarkerArray[i].m_fBrightness = 1.0f;
		m_aMarkerArray[i].m_fCameraRange = 0.0f;
	}
	NumActiveMarkers = 0;
	int txdSlot = CTxdStore::FindTxdSlot("particle");
	CTxdStore::PushCurrentTxd();
	CTxdStore::SetCurrentTxd(txdSlot);
	CFileMgr::ChangeDir("\\");
	m_pRpClumpArray[MARKERTYPE_ARROW] = CFileLoader::LoadAtomicFile2Return("models/generic/arrow.dff");
	m_pRpClumpArray[MARKERTYPE_CYLINDER] = CFileLoader::LoadAtomicFile2Return("models/generic/zonecylb.dff");
	CTxdStore::PopCurrentTxd();
}

void
C3dMarkers::Shutdown()
{
	for (int i = 0; i < NUM3DMARKERS; i++) {
		if (m_aMarkerArray[i].m_pAtomic != nil)
			m_aMarkerArray[i].DeleteMarkerObject();
	}

	for (int i = 0; i < NUMMARKERTYPES; i++) {
		if (m_pRpClumpArray[i] != nil)
			RpClumpDestroy(m_pRpClumpArray[i]);
	}
}

void
C3dMarkers::Render()
{
	NumActiveMarkers = 0;
	ActivateDirectional();
	for (int i = 0; i < NUM3DMARKERS; i++) {
		if (m_aMarkerArray[i].m_bIsUsed) {
			if (m_aMarkerArray[i].m_fCameraRange < 150.0f) {
				m_aMarkerArray[i].Render();
				if (m_aMarkerArray[i].m_nType == MARKERTYPE_ARROW) {
					CCoronas::RegisterCorona((uintptr)&m_aMarkerArray[i],
						SPHERE_MARKER_R, SPHERE_MARKER_G, SPHERE_MARKER_B, 192,
						m_aMarkerArray[i].m_Matrix.GetPosition(), 1.2f * m_aMarkerArray[i].m_fSize, 50.0f * TheCamera.LODDistMultiplier,
						CCoronas::TYPE_STAR, CCoronas::FLARE_NONE, CCoronas::REFLECTION_OFF, CCoronas::LOSCHECK_OFF, CCoronas::STREAK_ON, 0.0f, false);
				}
			}
			NumActiveMarkers++;
			m_aMarkerArray[i].m_bIsUsed = false;
		} else if (m_aMarkerArray[i].m_pAtomic != nil) {
			m_aMarkerArray[i].DeleteMarkerObject();
		}
	}
}

C3dMarker *
C3dMarkers::PlaceMarker(uint32 identifier, uint16 type, CVector &pos, float size, uint8 r, uint8 g, uint8 b, uint8 a, uint16 pulsePeriod, float pulseFraction, int16 rotateRate)
{
	C3dMarker *pMarker;
	CVector2D playerPos = FindPlayerCentreOfWorld(0);
	pMarker = nil;
	float dist = ((CVector2D)pos - playerPos).Magnitude();

	if (type != MARKERTYPE_ARROW && type != MARKERTYPE_CYLINDER) return nil;

	for (int i = 0; i < NUM3DMARKERS; i++) {
		if (!m_aMarkerArray[i].m_bIsUsed && m_aMarkerArray[i].m_nIdentifier == identifier) {
			pMarker = &m_aMarkerArray[i];
			break;
		}
	}

	if (pMarker == nil) {
		for (int i = 0; i < NUM3DMARKERS; i++) {
			if (m_aMarkerArray[i].m_nType == MARKERTYPE_INVALID) {
				pMarker = &m_aMarkerArray[i];
				break;
			}
		}
	}

	if (pMarker == nil && type == MARKERTYPE_ARROW) {
		for (int i = 0; i < NUM3DMARKERS; i++) {
			if (dist < m_aMarkerArray[i].m_fCameraRange && m_aMarkerArray[i].m_nType == MARKERTYPE_ARROW && (pMarker == nil || m_aMarkerArray[i].m_fCameraRange > pMarker->m_fCameraRange)) {
				pMarker = &m_aMarkerArray[i];
				break;
			}
		}

		if (pMarker != nil)
			pMarker->m_nType = MARKERTYPE_INVALID;
	}

	if (pMarker == nil) return pMarker;

	pMarker->m_fCameraRange = dist;
	if (pMarker->m_nIdentifier == identifier && pMarker->m_nType == type) {
		if (type == MARKERTYPE_ARROW) {
			if (dist < 25.0f) {
				if (dist > 5.0f)
					pMarker->m_fStdSize = size - (25.0f - dist) * (0.3f * size) / 20.0f;
				else
					pMarker->m_fStdSize = size - 0.3f * size;
			} else {
				pMarker->m_fStdSize = size;
			}
		} else if (type == MARKERTYPE_CYLINDER) {
			if (dist < size + 12.0f) {
				if (dist > size + 1.0f)
					pMarker->m_Color.alpha = (1.0f - (size + 12.0f - dist) * 0.7f / 11.0f) * (float)a;
				else
					pMarker->m_Color.alpha = (float)a * 0.3f;
			} else {
				pMarker->m_Color.alpha = a;
			}
		}
		float someSin = Sin(TWOPI * (float)((pMarker->m_nPulsePeriod - 1) & (CTimer::GetTimeInMilliseconds() - pMarker->m_nStartTime)) / (float)pMarker->m_nPulsePeriod);
		pMarker->m_fSize = pMarker->m_fStdSize - pulseFraction * pMarker->m_fStdSize * someSin;

		if (type == MARKERTYPE_ARROW) {
			pos.z += 0.25f * pMarker->m_fStdSize * someSin;
		} else if (type == MARKERTYPE_0) {
			if (someSin > 0.0f)
				pMarker->m_Color.alpha = (float)a * 0.7f * someSin + a;
			else
				pMarker->m_Color.alpha = (float)a * 0.4f * someSin + a;
		}
		if (pMarker->m_nRotateRate != 0) {
			CVector pos = pMarker->m_Matrix.GetPosition();
			pMarker->m_Matrix.RotateZ(DEGTORAD(pMarker->m_nRotateRate * CTimer::GetTimeStep()));
			pMarker->m_Matrix.GetPosition() = pos;
		}
		if (type == MARKERTYPE_ARROW)
			pMarker->m_Matrix.GetPosition() = pos;

		if (pMarker->m_bFindZOnNextPlacement) {
			if ((playerPos - pos).MagnitudeSqr() < sq(100.f) && CColStore::HasCollisionLoaded(CVector2D(pos))) {
				float z = CWorld::FindGroundZFor3DCoord(pos.x, pos.y, pos.z + 1.0f, nil);
				if (z != 0.0f)
					pMarker->m_Matrix.GetPosition().z = z - 0.05f * size;
				pMarker->m_bFindZOnNextPlacement = false;
			}
		}
		pMarker->m_bIsUsed = true;
		return pMarker;
	}

	if (pMarker->m_nIdentifier != 0)
		pMarker->DeleteMarkerObject();

	pMarker->AddMarker(identifier, type, size, r, g, b, a, pulsePeriod, pulseFraction, rotateRate);
	if (type == MARKERTYPE_CYLINDER || type == MARKERTYPE_0 || type == MARKERTYPE_2) {
		if ((playerPos - pos).MagnitudeSqr() < sq(100.f) && CColStore::HasCollisionLoaded(CVector2D(pos))) {
			float z = CWorld::FindGroundZFor3DCoord(pos.x, pos.y, pos.z + 1.0f, nil);
			if (z != 0.0f)
				pos.z = z - 0.05f * size;
			pMarker->m_bFindZOnNextPlacement = false;
		} else {
			pMarker->m_bFindZOnNextPlacement = true;
		}
	}
	pMarker->m_Matrix.SetTranslate(pos.x, pos.y, pos.z);
	if (type == MARKERTYPE_2) {
		pMarker->m_Matrix.RotateX(PI);
		pMarker->m_Matrix.GetPosition() = pos;
	}
	pMarker->m_Matrix.UpdateRW();
	if (type == MARKERTYPE_ARROW) {
		if (dist < 25.0f) {
			if (dist > 5.0f)
				pMarker->m_fStdSize = size - (25.0f - dist) * (0.3f * size) / 20.0f;
			else
				pMarker->m_fStdSize = size - 0.3f * size;
		} else {
			pMarker->m_fStdSize = size;
		}
	} else if (type == MARKERTYPE_CYLINDER) {
		if (dist < size + 12.0f) {
			if (dist > size + 1.0f)
				pMarker->m_Color.alpha = (1.0f - (size + 12.0f - dist) * 0.7f / 11.0f) * (float)a;
			else
				pMarker->m_Color.alpha = (float)a * 0.3f;
		} else {
			pMarker->m_Color.alpha = a;
		}
	}
	pMarker->m_bIsUsed = true;
	return pMarker;
}

void
C3dMarkers::PlaceMarkerSet(uint32 id, uint16 type, CVector &pos, float size, uint8 r, uint8 g, uint8 b, uint8 a, uint16 pulsePeriod, float pulseFraction, int16 rotateRate)
{
	PlaceMarker(id, type, pos, size, r, g, b, a, pulsePeriod, pulseFraction, 1);
	PlaceMarker(id, type, pos, size * 0.93f, r, g, b, a, pulsePeriod, pulseFraction, 2);
	PlaceMarker(id, type, pos, size * 0.86f, r, g, b, a, pulsePeriod, pulseFraction, -1);
}


void
C3dMarkers::Update()
{
}


#define BRIGHTLIGHTS_MAX_DIST (60.0f)	// invisible beyond this
#define BRIGHTLIGHTS_FADE_DIST (45.0f)	// strongest between these two
#define CARLIGHTS_MAX_DIST (30.0f)
#define CARLIGHTS_FADE_DIST (15.0f)	// 31 for close lights

int CBrightLights::NumBrightLights;
CBrightLight CBrightLights::aBrightLights[NUMBRIGHTLIGHTS];

void
CBrightLights::Init(void)
{
	NumBrightLights = 0;
}

void
CBrightLights::RegisterOne(CVector pos, CVector up, CVector side, CVector front,
	uint8 type, uint8 red, uint8 green, uint8 blue)
{
	if(NumBrightLights >= NUMBRIGHTLIGHTS)
		return;

	aBrightLights[NumBrightLights].m_camDist = (pos - TheCamera.GetPosition()).Magnitude();
	if(aBrightLights[NumBrightLights].m_camDist > BRIGHTLIGHTS_MAX_DIST)
		return;

	aBrightLights[NumBrightLights].m_pos = pos;
	aBrightLights[NumBrightLights].m_up = up;
	aBrightLights[NumBrightLights].m_side = side;
	aBrightLights[NumBrightLights].m_front = front;
	aBrightLights[NumBrightLights].m_type = type;
	aBrightLights[NumBrightLights].m_red = red;
	aBrightLights[NumBrightLights].m_green = green;
	aBrightLights[NumBrightLights].m_blue = blue;

	NumBrightLights++;
}

static float TrafficLightsSide[6] = { -0.09f, 0.09f, 0.162f, 0.09f, -0.09f, -0.162f };
static float TrafficLightsUp[6] = { 0.162f, 0.162f, 0.0f, -0.162f, -0.162f, 0.0f };
static float LongCarHeadLightsSide[8] = { -0.2f, 0.2f, -0.2f, 0.2f, -0.2f, 0.2f, -0.2f, 0.2f };
static float LongCarHeadLightsFront[8] = { 0.1f, 0.1f, -0.1f, -0.1f, 0.1f, 0.1f, -0.1f, -0.1f };
static float LongCarHeadLightsUp[8] = { 0.1f, 0.1f, 0.1f, 0.1f, -0.1f, -0.1f, -0.1f, -0.1f };
static float SmallCarHeadLightsSide[8] = { -0.08f, 0.08f, -0.08f, 0.08f, -0.08f, 0.08f, -0.08f, 0.08f };
static float SmallCarHeadLightsFront[8] = { 0.08f, 0.08f, -0.08f, -0.08f, 0.08f, 0.08f, -0.08f, -0.08f };
static float SmallCarHeadLightsUp[8] = { 0.08f, 0.08f, 0.08f, 0.08f, -0.08f, -0.08f, -0.08f, -0.08f };
static float BigCarHeadLightsSide[8] = { -0.15f, 0.15f, -0.15f, 0.15f, -0.15f, 0.15f, -0.15f, 0.15f };
static float BigCarHeadLightsFront[8] = { 0.15f, 0.15f, -0.15f, -0.15f, 0.15f, 0.15f, -0.15f, -0.15f };
static float BigCarHeadLightsUp[8] = { 0.15f, 0.15f, 0.15f, 0.15f, -0.15f, -0.15f, -0.15f, -0.15f };
static float TallCarHeadLightsSide[8] = { -0.08f, 0.08f, -0.08f, 0.08f, -0.08f, 0.08f, -0.08f, 0.08f };
static float TallCarHeadLightsFront[8] = { 0.08f, 0.08f, -0.08f, -0.08f, 0.08f, 0.08f, -0.08f, -0.08f };
static float TallCarHeadLightsUp[8] = { 0.2f, 0.2f, 0.2f, 0.2f, -0.2f, -0.2f, -0.2f, -0.2f };
static float SirenLightsSide[6] = { -0.04f, 0.04f, 0.06f, 0.04f, -0.04f, -0.06f };
static float SirenLightsUp[6] = { 0.06f, 0.06f, 0.0f, -0.06f, -0.06f, 0.0f };
static RwImVertexIndex TrafficLightIndices[4*3] = { 0, 1, 5,  1, 2, 3,  1, 3, 4,  1, 4, 5 };
static RwImVertexIndex CubeIndices[12*3] = {
	0, 2, 1,  1, 2, 3,  3, 5, 1,  3, 7, 5,
	2, 7, 3,  2, 6, 7,  4, 0, 1,  4, 1, 5,
	6, 0, 4,  6, 2, 0,  6, 5, 7,  6, 4, 5
};

void
CBrightLights::Render(void)
{
	int i, j;
	CVector pos;

	if(NumBrightLights == 0)
		return;

	RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, (void*)TRUE);
	RwRenderStateSet(rwRENDERSTATEZWRITEENABLE, (void*)TRUE);
	RwRenderStateSet(rwRENDERSTATESRCBLEND, (void*)rwBLENDSRCALPHA);
	RwRenderStateSet(rwRENDERSTATEDESTBLEND, (void*)rwBLENDINVSRCALPHA);
	RwRenderStateSet(rwRENDERSTATETEXTURERASTER, nil);

	TempBufferVerticesStored = 0;
	TempBufferIndicesStored = 0;

	for(i = 0; i < NumBrightLights; i++){
		if(TempBufferIndicesStored > TEMPBUFFERINDEXSIZE-40 || TempBufferVerticesStored > TEMPBUFFERVERTSIZE-40)
			RenderOutGeometryBuffer();

		int r, g, b, a;
		float flicker = (CGeneral::GetRandomNumber()&0xFF) * 0.2f;
		switch(aBrightLights[i].m_type){
		case BRIGHTLIGHT_TRAFFIC_GREEN:
			r = flicker; g = 255; b = flicker;
			break;
		case BRIGHTLIGHT_TRAFFIC_YELLOW:
			r = 255; g = 128; b = flicker;
			break;
		case BRIGHTLIGHT_TRAFFIC_RED:
			r = 255; g = flicker; b = flicker;
			break;

		case BRIGHTLIGHT_FRONT_LONG:
		case BRIGHTLIGHT_FRONT_SMALL:
		case BRIGHTLIGHT_FRONT_BIG:
		case BRIGHTLIGHT_FRONT_TALL:
			r = 255; g = 255; b = 255;
			break;

		case BRIGHTLIGHT_REAR_LONG:
		case BRIGHTLIGHT_REAR_SMALL:
		case BRIGHTLIGHT_REAR_BIG:
		case BRIGHTLIGHT_REAR_TALL:
			r = 255; g = flicker; b = flicker;
			break;

		case BRIGHTLIGHT_SIREN:
			r = aBrightLights[i].m_red;
			g = aBrightLights[i].m_green;
			b = aBrightLights[i].m_blue;
			break;
#ifdef FIX_BUGS  //just to make sure that color never will be undefined
		default:
			return;
#endif
		}

		if(aBrightLights[i].m_camDist < BRIGHTLIGHTS_FADE_DIST)
			a = 255;
		else
			a = 255*(1.0f - (aBrightLights[i].m_camDist-BRIGHTLIGHTS_FADE_DIST)/(BRIGHTLIGHTS_MAX_DIST-BRIGHTLIGHTS_FADE_DIST));
		// Skip invisible cubes entirely: the geometry also writes depth.
		if(aBrightLights[i].m_type >= BRIGHTLIGHT_FRONT_LONG && aBrightLights[i].m_type <= BRIGHTLIGHT_REAR_TALL){
			const int nearAlpha = Performance::LightCubes ? 31 : 0;
			if(aBrightLights[i].m_camDist < CARLIGHTS_FADE_DIST)
				a = nearAlpha;
			else if(aBrightLights[i].m_camDist < CARLIGHTS_MAX_DIST)
				a = nearAlpha + (255-nearAlpha)*((aBrightLights[i].m_camDist-CARLIGHTS_FADE_DIST)/(CARLIGHTS_MAX_DIST-CARLIGHTS_FADE_DIST));
			if(!a && !Performance::LightCubes && aBrightLights[i].m_camDist < CARLIGHTS_MAX_DIST)
				continue;
		}

		switch(aBrightLights[i].m_type){
		case BRIGHTLIGHT_TRAFFIC_GREEN:
		case BRIGHTLIGHT_TRAFFIC_YELLOW:
		case BRIGHTLIGHT_TRAFFIC_RED:
			for(j = 0; j < 6; j++){
				pos = TrafficLightsSide[j]*aBrightLights[i].m_side +
					TrafficLightsUp[j]*aBrightLights[i].m_up +
					aBrightLights[i].m_pos;
				RwIm3DVertexSetRGBA(&TempBufferRenderVertices[TempBufferVerticesStored+j], r, g, b, a);
				RwIm3DVertexSetPos(&TempBufferRenderVertices[TempBufferVerticesStored+j], pos.x, pos.y, pos.z);
			}
			for(j = 0; j < 4*3; j++)
				TempBufferRenderIndexList[TempBufferIndicesStored+j] = TrafficLightIndices[j] + TempBufferVerticesStored;
			TempBufferVerticesStored += 6;
			TempBufferIndicesStored += 4*3;
			break;

		case BRIGHTLIGHT_FRONT_LONG:
		case BRIGHTLIGHT_REAR_LONG:
			for(j = 0; j < 8; j++){
				pos = LongCarHeadLightsSide[j]*aBrightLights[i].m_side +
					LongCarHeadLightsUp[j]*aBrightLights[i].m_up +
					LongCarHeadLightsFront[j]*aBrightLights[i].m_front +
					aBrightLights[i].m_pos;
				RwIm3DVertexSetRGBA(&TempBufferRenderVertices[TempBufferVerticesStored+j], r, g, b, a);
				RwIm3DVertexSetPos(&TempBufferRenderVertices[TempBufferVerticesStored+j], pos.x, pos.y, pos.z);
			}
			for(j = 0; j < 12*3; j++)
				TempBufferRenderIndexList[TempBufferIndicesStored+j] = CubeIndices[j] + TempBufferVerticesStored;
			TempBufferVerticesStored += 8;
			TempBufferIndicesStored += 12*3;
			break;

		case BRIGHTLIGHT_FRONT_SMALL:
		case BRIGHTLIGHT_REAR_SMALL:
			for(j = 0; j < 8; j++){
				pos = SmallCarHeadLightsSide[j]*aBrightLights[i].m_side +
					SmallCarHeadLightsUp[j]*aBrightLights[i].m_up +
					SmallCarHeadLightsFront[j]*aBrightLights[i].m_front +
					aBrightLights[i].m_pos;
				RwIm3DVertexSetRGBA(&TempBufferRenderVertices[TempBufferVerticesStored+j], r, g, b, a);
				RwIm3DVertexSetPos(&TempBufferRenderVertices[TempBufferVerticesStored+j], pos.x, pos.y, pos.z);
			}
			for(j = 0; j < 12*3; j++)
				TempBufferRenderIndexList[TempBufferIndicesStored+j] = CubeIndices[j] + TempBufferVerticesStored;
			TempBufferVerticesStored += 8;
			TempBufferIndicesStored += 12*3;
			break;

		case BRIGHTLIGHT_FRONT_BIG:
		case BRIGHTLIGHT_REAR_BIG:
			for (j = 0; j < 8; j++) {
				pos = BigCarHeadLightsSide[j] * aBrightLights[i].m_side +
					BigCarHeadLightsUp[j] * aBrightLights[i].m_up +
					BigCarHeadLightsFront[j] * aBrightLights[i].m_front +
					aBrightLights[i].m_pos;
				RwIm3DVertexSetRGBA(&TempBufferRenderVertices[TempBufferVerticesStored + j], r, g, b, a);
				RwIm3DVertexSetPos(&TempBufferRenderVertices[TempBufferVerticesStored + j], pos.x, pos.y, pos.z);
			}
			for (j = 0; j < 12 * 3; j++)
				TempBufferRenderIndexList[TempBufferIndicesStored + j] = CubeIndices[j] + TempBufferVerticesStored;
			TempBufferVerticesStored += 8;
			TempBufferIndicesStored += 12 * 3;
			break;

		case BRIGHTLIGHT_FRONT_TALL:
		case BRIGHTLIGHT_REAR_TALL:
			for(j = 0; j < 8; j++){
				pos = TallCarHeadLightsSide[j]*aBrightLights[i].m_side +
					TallCarHeadLightsUp[j]*aBrightLights[i].m_up +
					TallCarHeadLightsFront[j]*aBrightLights[i].m_front +
					aBrightLights[i].m_pos;
				RwIm3DVertexSetRGBA(&TempBufferRenderVertices[TempBufferVerticesStored+j], r, g, b, a);
				RwIm3DVertexSetPos(&TempBufferRenderVertices[TempBufferVerticesStored+j], pos.x, pos.y, pos.z);
			}
			for(j = 0; j < 12*3; j++)
				TempBufferRenderIndexList[TempBufferIndicesStored+j] = CubeIndices[j] + TempBufferVerticesStored;
			TempBufferVerticesStored += 8;
			TempBufferIndicesStored += 12*3;
			break;

		case BRIGHTLIGHT_SIREN:
			for(j = 0; j < 6; j++){
				pos = SirenLightsSide[j] * TheCamera.GetRight() +
					SirenLightsUp[j] * TheCamera.GetUp() +
					aBrightLights[i].m_pos;
				RwIm3DVertexSetRGBA(&TempBufferRenderVertices[TempBufferVerticesStored+j], r, g, b, a);
				RwIm3DVertexSetPos(&TempBufferRenderVertices[TempBufferVerticesStored+j], pos.x, pos.y, pos.z);
			}
			for(j = 0; j < 4*3; j++)
				TempBufferRenderIndexList[TempBufferIndicesStored+j] = TrafficLightIndices[j] + TempBufferVerticesStored;
			TempBufferVerticesStored += 6;
			TempBufferIndicesStored += 4*3;
			break;

		}
	}

	RenderOutGeometryBuffer();
	RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, (void*)FALSE);
	NumBrightLights = 0;
}

void
CBrightLights::RenderOutGeometryBuffer(void)
{
	if(TempBufferIndicesStored != 0){
		LittleTest();
		if(RwIm3DTransform(TempBufferRenderVertices, TempBufferVerticesStored, nil, rwIM3D_VERTEXUV)){
			RwIm3DRenderIndexedPrimitive(rwPRIMTYPETRILIST, TempBufferRenderIndexList, TempBufferIndicesStored);
			RwIm3DEnd();
		}
		TempBufferVerticesStored = 0;
		TempBufferIndicesStored = 0;
	}
}

int CShinyTexts::NumShinyTexts;
CShinyText CShinyTexts::aShinyTexts[NUMSHINYTEXTS];

void
CShinyTexts::Init(void)
{
	NumShinyTexts = 0;
}

void
CShinyTexts::RegisterOne(CVector p0, CVector p1, CVector p2, CVector p3,
	float u0, float v0, float u1, float v1, float u2, float v2, float u3, float v3,
	uint8 type, uint8 red, uint8 green, uint8 blue, float maxDist)
{
	if(NumShinyTexts >= NUMSHINYTEXTS)
		return;

	aShinyTexts[NumShinyTexts].m_camDist = (p0 - TheCamera.GetPosition()).Magnitude();
	if(aShinyTexts[NumShinyTexts].m_camDist > maxDist)
		return;
	aShinyTexts[NumShinyTexts].m_verts[0] = p0;
	aShinyTexts[NumShinyTexts].m_verts[1] = p1;
	aShinyTexts[NumShinyTexts].m_verts[2] = p2;
	aShinyTexts[NumShinyTexts].m_verts[3] = p3;
	aShinyTexts[NumShinyTexts].m_texCoords[0].x = u0;
	aShinyTexts[NumShinyTexts].m_texCoords[0].y = v0;
	aShinyTexts[NumShinyTexts].m_texCoords[1].x = u1;
	aShinyTexts[NumShinyTexts].m_texCoords[1].y = v1;
	aShinyTexts[NumShinyTexts].m_texCoords[2].x = u2;
	aShinyTexts[NumShinyTexts].m_texCoords[2].y = v2;
	aShinyTexts[NumShinyTexts].m_texCoords[3].x = u3;
	aShinyTexts[NumShinyTexts].m_texCoords[3].y = v3;
	aShinyTexts[NumShinyTexts].m_type = type;
	aShinyTexts[NumShinyTexts].m_red = red;
	aShinyTexts[NumShinyTexts].m_green = green;
	aShinyTexts[NumShinyTexts].m_blue = blue;
	// Fade out at half the max dist
	float halfDist = maxDist*0.5f;
	if(aShinyTexts[NumShinyTexts].m_camDist > halfDist){
		float f = 1.0f - (aShinyTexts[NumShinyTexts].m_camDist - halfDist)/halfDist;
		aShinyTexts[NumShinyTexts].m_red *= f;
		aShinyTexts[NumShinyTexts].m_green *= f;
		aShinyTexts[NumShinyTexts].m_blue *= f;
	}

	NumShinyTexts++;
}

void
CShinyTexts::Render(void)
{
	int i, ix, v;
	RwTexture *lastTex = nil;

	if(NumShinyTexts == 0)
		return;

	RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, (void*)TRUE);
	RwRenderStateSet(rwRENDERSTATEZWRITEENABLE, (void*)FALSE);
	RwRenderStateSet(rwRENDERSTATESRCBLEND, (void*)rwBLENDONE);
	RwRenderStateSet(rwRENDERSTATEDESTBLEND, (void*)rwBLENDONE);

	TempBufferVerticesStored = 0;
	TempBufferIndicesStored = 0;

	for(i = 0; i < NumShinyTexts; i++){
		if(TempBufferIndicesStored > TEMPBUFFERINDEXSIZE-64 || TempBufferVerticesStored > TEMPBUFFERVERTSIZE-62)
			RenderOutGeometryBuffer();

		uint8 r = aShinyTexts[i].m_red;
		uint8 g = aShinyTexts[i].m_green;
		uint8 b = aShinyTexts[i].m_blue;

		switch(aShinyTexts[i].m_type){
		case SHINYTEXT_WALK:
			if(lastTex != gpWalkDontTex){
				RenderOutGeometryBuffer();
				RwRenderStateSet(rwRENDERSTATETEXTURERASTER, RwTextureGetRaster(gpWalkDontTex));
				lastTex = gpWalkDontTex;
			}
	quad:
			v = TempBufferVerticesStored;
			RwIm3DVertexSetRGBA(&TempBufferRenderVertices[v+0], r, g, b, 255);
			RwIm3DVertexSetPos(&TempBufferRenderVertices[v+0], aShinyTexts[i].m_verts[0].x, aShinyTexts[i].m_verts[0].y, aShinyTexts[i].m_verts[0].z);
			RwIm3DVertexSetU(&TempBufferRenderVertices[v+0], aShinyTexts[i].m_texCoords[0].x);
			RwIm3DVertexSetV(&TempBufferRenderVertices[v+0], aShinyTexts[i].m_texCoords[0].y);
			RwIm3DVertexSetRGBA(&TempBufferRenderVertices[v+1], r, g, b, 255);
			RwIm3DVertexSetPos(&TempBufferRenderVertices[v+1], aShinyTexts[i].m_verts[1].x, aShinyTexts[i].m_verts[1].y, aShinyTexts[i].m_verts[1].z);
			RwIm3DVertexSetU(&TempBufferRenderVertices[v+1], aShinyTexts[i].m_texCoords[1].x);
			RwIm3DVertexSetV(&TempBufferRenderVertices[v+1], aShinyTexts[i].m_texCoords[1].y);
			RwIm3DVertexSetRGBA(&TempBufferRenderVertices[v+2], r, g, b, 255);
			RwIm3DVertexSetPos(&TempBufferRenderVertices[v+2], aShinyTexts[i].m_verts[2].x, aShinyTexts[i].m_verts[2].y, aShinyTexts[i].m_verts[2].z);
			RwIm3DVertexSetU(&TempBufferRenderVertices[v+2], aShinyTexts[i].m_texCoords[2].x);
			RwIm3DVertexSetV(&TempBufferRenderVertices[v+2], aShinyTexts[i].m_texCoords[2].y);
			RwIm3DVertexSetRGBA(&TempBufferRenderVertices[v+3], r, g, b, 255);
			RwIm3DVertexSetPos(&TempBufferRenderVertices[v+3], aShinyTexts[i].m_verts[3].x, aShinyTexts[i].m_verts[3].y, aShinyTexts[i].m_verts[3].z);
			RwIm3DVertexSetU(&TempBufferRenderVertices[v+3], aShinyTexts[i].m_texCoords[3].x);
			RwIm3DVertexSetV(&TempBufferRenderVertices[v+3], aShinyTexts[i].m_texCoords[3].y);
			ix = TempBufferIndicesStored;
			TempBufferRenderIndexList[ix+0] = 0 + TempBufferVerticesStored;
			TempBufferRenderIndexList[ix+1] = 1 + TempBufferVerticesStored;
			TempBufferRenderIndexList[ix+2] = 2 + TempBufferVerticesStored;
			TempBufferRenderIndexList[ix+3] = 2 + TempBufferVerticesStored;
			TempBufferRenderIndexList[ix+4] = 1 + TempBufferVerticesStored;
			TempBufferRenderIndexList[ix+5] = 3 + TempBufferVerticesStored;
			TempBufferVerticesStored += 4;
			TempBufferIndicesStored += 6;
			break;

		case SHINYTEXT_FLAT:
			if(lastTex != nil){
				RenderOutGeometryBuffer();
				RwRenderStateSet(rwRENDERSTATETEXTURERASTER, nil);
				lastTex = nil;
			}
			goto quad;
		}
	}

	RenderOutGeometryBuffer();
	NumShinyTexts = 0;

	RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, (void*)FALSE);
	RwRenderStateSet(rwRENDERSTATEZWRITEENABLE, (void*)TRUE);
	RwRenderStateSet(rwRENDERSTATESRCBLEND, (void*)rwBLENDSRCALPHA);
	RwRenderStateSet(rwRENDERSTATEDESTBLEND, (void*)rwBLENDINVSRCALPHA);
}

void
CShinyTexts::RenderOutGeometryBuffer(void)
{
	if(TempBufferIndicesStored != 0){
		LittleTest();
		if(RwIm3DTransform(TempBufferRenderVertices, TempBufferVerticesStored, nil, rwIM3D_VERTEXUV)){
			RwIm3DRenderIndexedPrimitive(rwPRIMTYPETRILIST, TempBufferRenderIndexList, TempBufferIndicesStored);
			RwIm3DEnd();
		}
		TempBufferVerticesStored = 0;
		TempBufferIndicesStored = 0;
	}
}



#define MONEY_MESSAGE_LIFETIME_MS 2000

CMoneyMessage CMoneyMessages::aMoneyMessages[NUMMONEYMESSAGES];

void
CMoneyMessage::Render()
{
	const float MAX_SCALE = 4.0f;
	uint32 nLifeTime = CTimer::GetTimeInMilliseconds() - m_nTimeRegistered;
	if (nLifeTime >= MONEY_MESSAGE_LIFETIME_MS) {
		m_nTimeRegistered = 0;
	} else {
		float fLifeTime = (float)nLifeTime / MONEY_MESSAGE_LIFETIME_MS;
		RwV3d vecOut;
		float fDistX, fDistY;
		if (CSprite::CalcScreenCoors(m_vecPosition + CVector(0.0f, 0.0f, fLifeTime), &vecOut, &fDistX, &fDistY, true)) {
			fDistX *= (0.7f * fLifeTime + 2.0f) * m_fSize;
			fDistY *= (0.7f * fLifeTime + 2.0f) * m_fSize;
			CFont::SetPropOn();
			CFont::SetBackgroundOff();
			float fScaleY = Min(fDistY / 100.0f, MAX_SCALE);
			float fScaleX = Min(fDistX / 100.0f, MAX_SCALE);

#ifdef FIX_BUGS
			CFont::SetScale(SCREEN_SCALE_X(fScaleX), SCREEN_SCALE_Y(fScaleY));
#else
			CFont::SetScale(fScaleX, fScaleY);
#endif
			CFont::SetCentreOn();
			CFont::SetCentreSize(SCREEN_WIDTH);
			CFont::SetJustifyOff();
			CFont::SetColor(CRGBA(m_Colour.r, m_Colour.g, m_Colour.b, (255.0f - 255.0f * fLifeTime) * m_fOpacity));
			CFont::SetBackGroundOnlyTextOff();
			FONT_LOCALE(FONT_STANDARD);
			CFont::PrintString(vecOut.x, vecOut.y, m_aText);
		}
	}
}

void
CMoneyMessages::Init()
{
	for (int32 i = 0; i < NUMMONEYMESSAGES; i++)
		aMoneyMessages[i].m_nTimeRegistered = 0;
}

void
CMoneyMessages::Render()
{
	for (int32 i = 0; i < NUMMONEYMESSAGES; i++) {
		if (aMoneyMessages[i].m_nTimeRegistered != 0)
			aMoneyMessages[i].Render();
	}
}

void
CMoneyMessages::RegisterOne(CVector vecPos, const char *pText, uint8 bRed, uint8 bGreen, uint8 bBlue, float fSize, float fOpacity)
{
	uint32 i;
#ifdef FIX_BUGS
	for(i = 0; i < NUMMONEYMESSAGES && aMoneyMessages[i].m_nTimeRegistered != 0; i++);
#else
	for(i = 0; aMoneyMessages[i].m_nTimeRegistered != 0 && i < NUMMONEYMESSAGES; i++);
#endif

	if(i < NUMMONEYMESSAGES) {
		// Add data of this money message to the array
		AsciiToUnicode(pText, aMoneyMessages[i].m_aText);

		aMoneyMessages[i].m_nTimeRegistered = CTimer::GetTimeInMilliseconds();
		aMoneyMessages[i].m_vecPosition = vecPos;
		aMoneyMessages[i].m_Colour.red = bRed;
		aMoneyMessages[i].m_Colour.green = bGreen;
		aMoneyMessages[i].m_Colour.blue = bBlue;
		aMoneyMessages[i].m_fSize = fSize;
		aMoneyMessages[i].m_fOpacity = fOpacity;
	}
}

CRGBA FoamColour(255, 255, 255, 255);
uint32 CSpecialParticleStuff::BoatFromStart;

void
CSpecialParticleStuff::CreateFoamAroundObject(CMatrix* pMatrix, float innerFw, float innerRg, float innerUp, int32 particles)
{
	float outerFw = innerFw + 5.0f;
	float outerRg = innerRg + 5.0f;
	float outerUp = innerUp + 5.0f;
	for (int attempts = 0; particles > 0 && attempts < 1000; attempts++) {
		CVector pos;
		int rnd = CGeneral::GetRandomNumber();
		pos.x = (int8)(rnd - 128) * innerFw / 110.0f;
		pos.y = (int8)((rnd >> 8) - 128) * innerFw / 110.0f;
		pos.z = 0.0f;
		if (DotProduct2D(pos, TheCamera.GetForward()) >= 0)
			continue;
		// was there any point in adding it here?
		pos += pMatrix->GetPosition();
		pos.z = 2.0f;
		float fw = Abs(DotProduct(pMatrix->GetForward(), pos - pMatrix->GetPosition()));
		if (fw >= outerFw)
			continue;
		float rg = Abs(DotProduct(pMatrix->GetRight(), pos - pMatrix->GetPosition()));
		if (rg >= outerRg)
			continue;
		float up = Abs(DotProduct(pMatrix->GetUp(), pos - pMatrix->GetPosition()));
		if (up >= outerUp)
			continue;
		if (fw > innerFw || rg > innerRg || up > innerUp) {
			CParticle::AddParticle(PARTICLE_STEAM2, pos, CVector(0.0f, 0.0f, 0.0f), nil, 4.0f, FoamColour, 1, 0, 0, 0);
			particles--;
		}
	}
}

void
CSpecialParticleStuff::StartBoatFoamAnimation()
{
	BoatFromStart = CTimer::GetTimeInMilliseconds();
}

void
CSpecialParticleStuff::UpdateBoatFoamAnimation(CMatrix* pMatrix)
{
	static int32 FrameInAnimation = 0;
	static float X, Y, Z, dX, dY, dZ;
	CreateFoamAroundObject(pMatrix, 107.0f, 24.1f, 30.5f, 2);
	uint32 prev = CTimer::GetPreviousTimeInMilliseconds();
	uint32 cur = CTimer::GetTimeInMilliseconds();
	if (FrameInAnimation != 0) {
		X += dX;
		Y += dY;
		Z += dZ;
		CVector pos = *pMatrix * CVector(X, Y, Z);
		CParticle::AddParticle(PARTICLE_STEAM_NY, pos, CVector(0.0f, 0.0f, 0.0f),
			nil, FrameInAnimation * 0.5f + 2.0f, FoamColour, 1, 0, 0, 0);
		if (++FrameInAnimation > 15)
			FrameInAnimation = 0;
	}
	if ((cur & 0x3FF) < (prev & 0x3FF)) {
		FrameInAnimation = 1;
		int rnd = CGeneral::GetRandomNumber();
		X = (int8)(rnd - 128) * 0.2f;
		Y = (int8)((rnd >> 8) - 128) * 0.2f;
		Z = 10.0f;
		rnd = CGeneral::GetRandomNumber();
		dX = (int8)(rnd - 128) * 0.02f;
		dY = (int8)((rnd >> 8) - 128) * 0.02f;
		dZ = 2.0f;
	}
}

static void
SetExhaustVertex(RwIm3DVertex *pVert, const CVector &pos, uint8 r, uint8 g, uint8 b, uint8 a)
{
	RwIm3DVertexSetPos(pVert, pos.x, pos.y, pos.z);
	RwIm3DVertexSetRGBA(pVert, r, g, b, a);
	RwIm3DVertexSetU(pVert, 0.0f);
	RwIm3DVertexSetV(pVert, 0.0f);
}

#ifdef JET_EXHAUST_FX
int CJetExhausts::NumExhausts;
CJetExhaustEntry CJetExhausts::aExhausts[MAX_JET_EXHAUSTS];

void
CJetExhausts::Init(void)
{
	NumExhausts = 0;
}

void
CJetExhausts::Register(const CVector &pos, const CVector &right, const CVector &fwd, const CVector &up,
	float radius, float throttle, uint32 seed,
	float cruiseFlameLen, float abFlameLen, float abThreshold)
{
	if(throttle <= 0.02f)
		return;
	int32 slot = -1;
	for(int32 i = 0; i < NumExhausts; i++){
		if(aExhausts[i].m_seed == seed){
			slot = i;
			break;
		}
	}
	if(slot == -1){
		if(NumExhausts >= MAX_JET_EXHAUSTS)
			return;
		slot = NumExhausts++;
	}

	CJetExhaustEntry &entry = aExhausts[slot];
	entry.m_pos = pos;
	entry.m_right = right;
	entry.m_fwd = fwd;
	entry.m_up = up;
	entry.m_radius = radius;
	entry.m_throttle = Clamp(throttle, 0.0f, 1.0f);
	entry.m_cruiseFlameLen = Max(cruiseFlameLen, 0.35f);
	entry.m_abFlameLen = Max(abFlameLen, entry.m_cruiseFlameLen);
	entry.m_abThreshold = Clamp(abThreshold, 0.10f, 0.98f);
	entry.m_seed = seed;
}

void
CJetExhausts::Render(void)
{
	if(NumExhausts == 0)
		return;

	static const int32 kConeSides = 8;
	static const int32 kDiamondSides = 6;
	float cos8[8];
	float sin8[8];
	float cos6[6];
	float sin6[6];
	int32 s;
	for(s = 0; s < kConeSides; s++){
		float ang = (TWOPI * (float)s) / (float)kConeSides;
		cos8[s] = Cos(ang);
		sin8[s] = Sin(ang);
	}
	for(s = 0; s < kDiamondSides; s++){
		float ang = (TWOPI * (float)s) / (float)kDiamondSides;
		cos6[s] = Cos(ang);
		sin6[s] = Sin(ang);
	}

	void *prevZWrite = nil;
	void *prevZTest = nil;
	void *prevVtxAlpha = nil;
	void *prevFogEnable = nil;
	void *prevFogColor = nil;
	void *prevSrcBlend = nil;
	void *prevDestBlend = nil;
	void *prevTexRaster = nil;
	void *prevCullMode = nil;
	RwRenderStateGet(rwRENDERSTATEZWRITEENABLE, &prevZWrite);
	RwRenderStateGet(rwRENDERSTATEZTESTENABLE, &prevZTest);
	RwRenderStateGet(rwRENDERSTATEVERTEXALPHAENABLE, &prevVtxAlpha);
	RwRenderStateGet(rwRENDERSTATEFOGENABLE, &prevFogEnable);
	RwRenderStateGet(rwRENDERSTATEFOGCOLOR, &prevFogColor);
	RwRenderStateGet(rwRENDERSTATESRCBLEND, &prevSrcBlend);
	RwRenderStateGet(rwRENDERSTATEDESTBLEND, &prevDestBlend);
	RwRenderStateGet(rwRENDERSTATETEXTURERASTER, &prevTexRaster);
	RwRenderStateGet(rwRENDERSTATECULLMODE, &prevCullMode);

	RwRenderStateSet(rwRENDERSTATEZWRITEENABLE, (void*)FALSE);
	RwRenderStateSet(rwRENDERSTATEZTESTENABLE, (void*)TRUE);
	RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, (void*)TRUE);
	RwRenderStateSet(rwRENDERSTATEFOGENABLE, (void*)TRUE);
	// Additive blending requires black fog color so distant plumes attenuate naturally without a grey halo
	RwRenderStateSet(rwRENDERSTATEFOGCOLOR, (void*)(uintptr)RWRGBALONG(0, 0, 0, 255));
	RwRenderStateSet(rwRENDERSTATESRCBLEND, (void*)rwBLENDSRCALPHA);
	RwRenderStateSet(rwRENDERSTATEDESTBLEND, (void*)rwBLENDONE);
	RwRenderStateSet(rwRENDERSTATETEXTURERASTER, nil);
	RwRenderStateSet(rwRENDERSTATECULLMODE, (void*)rwCULLMODECULLNONE);

	RenderBuffer::ClearRenderBuffer();

	uint32 timeMs = CTimer::GetTimeInMilliseconds();
	int32 e;
	for(e = 0; e < NumExhausts; e++){
		const CJetExhaustEntry &ex = aExhausts[e];
		CVector thrustDir = -ex.m_fwd;

		float abThresh = Clamp(ex.m_abThreshold, 0.10f, 0.98f);
		float cruiseRatio = Clamp(ex.m_throttle / abThresh, 0.0f, 1.0f);
		float abRatio = Clamp((ex.m_throttle - abThresh) / (1.0f - abThresh), 0.0f, 1.0f);

		float phase = (float)((timeMs + (ex.m_seed & 0xFF)) & 0x3FF) * 0.032f;
		float flicker = 1.0f + (0.045f * Sin(phase) + 0.030f * Cos(phase * 2.37f)) * (0.25f + 0.75f * abRatio);

		float flameLen = (0.28f + (ex.m_cruiseFlameLen - 0.28f) * cruiseRatio
			+ (ex.m_abFlameLen - ex.m_cruiseFlameLen) * abRatio) * flicker;
		float baseR = ex.m_radius * (0.72f + 0.28f * cruiseRatio + 0.16f * abRatio) * (0.97f + 0.03f * flicker);

		RwImVertexIndex *pIdx = NULL;
		RwIm3DVertex *pVert = NULL;

		// 1. Incandescent nozzle interior glow disc (9 verts, 24 indices)
		RenderBuffer::StartStoring(kConeSides * 3, kConeSides + 1, &pIdx, &pVert);
		uint8 glowCenterA = (uint8)Clamp((int32)(110.0f * cruiseRatio + 135.0f * abRatio), 0, 255);
		uint8 glowRimA = (uint8)Clamp((int32)(45.0f * cruiseRatio + 85.0f * abRatio), 0, 255);
		CVector glowCenter = ex.m_pos + thrustDir * 0.04f;
		SetExhaustVertex(&pVert[0], glowCenter, 255, (uint8)(220 + 30 * abRatio), (uint8)(165 + 55 * abRatio), glowCenterA);
		for(s = 0; s < kConeSides; s++){
			CVector p = glowCenter + (ex.m_right * cos8[s] + ex.m_up * sin8[s]) * (baseR * 0.96f);
			SetExhaustVertex(&pVert[1 + s], p, 255, 125, 35, glowRimA);
			int32 nextS = (s + 1) % kConeSides;
			pIdx[s * 3 + 0] = 0;
			pIdx[s * 3 + 1] = (RwImVertexIndex)(1 + s);
			pIdx[s * 3 + 2] = (RwImVertexIndex)(1 + nextS);
		}
		RenderBuffer::StopStoring();

		// 2. Outer warm gold/orange plume cone (17 verts, 72 indices)
		float midDist = flameLen * 0.36f;
		float midR = baseR * (0.64f + 0.14f * abRatio);
		uint8 outerBaseA = (uint8)Clamp((int32)(85.0f * cruiseRatio + 130.0f * abRatio), 0, 255);
		uint8 outerMidA = (uint8)Clamp((int32)(28.0f * cruiseRatio + 110.0f * abRatio), 0, 255);
		uint8 outerBaseG = (uint8)(185 - 25 * abRatio);
		uint8 outerBaseB = (uint8)(100 - 35 * abRatio);

		RenderBuffer::StartStoring(kConeSides * 9, kConeSides * 2 + 1, &pIdx, &pVert);
		for(s = 0; s < kConeSides; s++){
			CVector dirRad = ex.m_right * cos8[s] + ex.m_up * sin8[s];
			SetExhaustVertex(&pVert[s], ex.m_pos + dirRad * baseR, 255, outerBaseG, outerBaseB, outerBaseA);
			SetExhaustVertex(&pVert[kConeSides + s], ex.m_pos + thrustDir * midDist + dirRad * midR, 255, 110, 22, outerMidA);
		}
		SetExhaustVertex(&pVert[kConeSides * 2], ex.m_pos + thrustDir * flameLen, 255, 45, 5, 0);

		int32 idxOut = 0;
		for(s = 0; s < kConeSides; s++){
			int32 nextS = (s + 1) % kConeSides;
			pIdx[idxOut++] = (RwImVertexIndex)s;
			pIdx[idxOut++] = (RwImVertexIndex)(kConeSides + s);
			pIdx[idxOut++] = (RwImVertexIndex)(kConeSides + nextS);

			pIdx[idxOut++] = (RwImVertexIndex)s;
			pIdx[idxOut++] = (RwImVertexIndex)(kConeSides + nextS);
			pIdx[idxOut++] = (RwImVertexIndex)nextS;

			pIdx[idxOut++] = (RwImVertexIndex)(kConeSides + s);
			pIdx[idxOut++] = (RwImVertexIndex)(kConeSides * 2);
			pIdx[idxOut++] = (RwImVertexIndex)(kConeSides + nextS);
		}
		RenderBuffer::StopStoring();

		// 3. Inner bright core (pale blue-white in cruise, hot white-gold in afterburner) (9 verts, 24 indices)
		float coreLen = flameLen * (0.44f + 0.14f * abRatio);
		float coreR = baseR * (0.55f + 0.08f * abRatio);
		uint8 coreA = (uint8)Clamp((int32)(95.0f * cruiseRatio + 145.0f * abRatio), 0, 255);
		uint8 coreRCol = (uint8)(185 + 70 * abRatio);
		uint8 coreGCol = (uint8)(220 + 25 * abRatio);
		uint8 coreBCol = (uint8)(255 - 40 * abRatio);

		RenderBuffer::StartStoring(kConeSides * 3, kConeSides + 1, &pIdx, &pVert);
		SetExhaustVertex(&pVert[kConeSides], ex.m_pos + thrustDir * coreLen, 255, 195, 105, 0);
		for(s = 0; s < kConeSides; s++){
			CVector p = ex.m_pos + (ex.m_right * cos8[s] + ex.m_up * sin8[s]) * coreR;
			SetExhaustVertex(&pVert[s], p, coreRCol, coreGCol, coreBCol, coreA);
			int32 nextS = (s + 1) % kConeSides;
			pIdx[s * 3 + 0] = (RwImVertexIndex)s;
			pIdx[s * 3 + 1] = (RwImVertexIndex)kConeSides;
			pIdx[s * 3 + 2] = (RwImVertexIndex)nextS;
		}
		RenderBuffer::StopStoring();

		// 4. Mach shock diamonds during afterburner (3 x 6-sided bicones)
		if(abRatio > 0.08f){
			static const float diamondDistFrac[3] = { 0.21f, 0.43f, 0.65f };
			for(int32 d = 0; d < 3; d++){
				float dFade = (1.0f - 0.24f * (float)d) * abRatio;
				float dCenterDist = flameLen * diamondDistFrac[d];
				float dHalfLen = flameLen * (0.095f - 0.015f * (float)d);
				float dRad = baseR * (0.46f - 0.08f * (float)d) * (0.92f + 0.08f * Sin(phase * 1.3f + (float)d));
				uint8 dAlpha = (uint8)Clamp((int32)(175.0f * dFade), 0, 255);

				CVector dCenter = ex.m_pos + thrustDir * dCenterDist;
				CVector dFront = dCenter - thrustDir * dHalfLen;
				CVector dRear = dCenter + thrustDir * (dHalfLen * 1.25f);

				RenderBuffer::StartStoring(kDiamondSides * 6, kDiamondSides + 2, &pIdx, &pVert);
				SetExhaustVertex(&pVert[0], dFront, 255, 225, 165, 0);
				SetExhaustVertex(&pVert[1], dRear, 255, 175, 95, 0);
				for(s = 0; s < kDiamondSides; s++){
					CVector p = dCenter + (ex.m_right * cos6[s] + ex.m_up * sin6[s]) * dRad;
					SetExhaustVertex(&pVert[2 + s], p, 255, 240, 200, dAlpha);
				}
				int32 idxD = 0;
				for(s = 0; s < kDiamondSides; s++){
					int32 nextS = (s + 1) % kDiamondSides;
					pIdx[idxD++] = 0;
					pIdx[idxD++] = (RwImVertexIndex)(2 + s);
					pIdx[idxD++] = (RwImVertexIndex)(2 + nextS);

					pIdx[idxD++] = 1;
					pIdx[idxD++] = (RwImVertexIndex)(2 + nextS);
					pIdx[idxD++] = (RwImVertexIndex)(2 + s);
				}
				RenderBuffer::StopStoring();
			}
		}
	}

	RenderBuffer::RenderStuffInBuffer();
	RwRenderStateSet(rwRENDERSTATECULLMODE, prevCullMode);
	RwRenderStateSet(rwRENDERSTATETEXTURERASTER, prevTexRaster);
	RwRenderStateSet(rwRENDERSTATEDESTBLEND, prevDestBlend);
	RwRenderStateSet(rwRENDERSTATESRCBLEND, prevSrcBlend);
	RwRenderStateSet(rwRENDERSTATEFOGCOLOR, prevFogColor);
	RwRenderStateSet(rwRENDERSTATEFOGENABLE, prevFogEnable);
	RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, prevVtxAlpha);
	RwRenderStateSet(rwRENDERSTATEZTESTENABLE, prevZTest);
	RwRenderStateSet(rwRENDERSTATEZWRITEENABLE, prevZWrite);

	NumExhausts = 0;
}
#endif

#ifdef GTA_REPLAY
static int32
GetSafeReplayVehRef(CVehicle *pVeh)
{
	CVehiclePool *pPool = CPools::GetVehiclePool();
	if(pVeh && pPool && pPool->GetJustIndex_NoFreeAssert(pVeh) >= 0)
		return CPools::GetVehicleRef(pVeh);
	return -1;
}

static void
RebindReplayVehRef(CVehicle *&slotPtr, int32 ref)
{
	CVehicle *pVeh = (ref >= 0 && CPools::GetVehiclePool()) ? CPools::GetVehicle(ref) : nil;
	if(pVeh && IsVehiclePointerValid(pVeh)){
		pVeh->CleanUpOldReference((CEntity**)&slotPtr);
		slotPtr = pVeh;
		pVeh->RegisterReference((CEntity**)&slotPtr);
	}else{
		slotPtr = nil;
	}
}
#endif

#ifdef FIGHTER_MISSILES
CFighterMissile CFighterMissiles::aMissiles[MAX_FIGHTER_MISSILES];
struct CAirFuseSample
{
	int32 ref;
	CVector pos;
};
static CAirFuseSample s_airFuseHistory[NUMVEHICLES];
static uint32 s_airFuseFrame;
static bool s_airFuseValid;

static void
SaveAirFuseHistory(bool active)
{
	CVehiclePool *pool = CPools::GetVehiclePool();
	s_airFuseValid = false;
	if(!active || !pool)
		return;
	for(int32 i = 0; i < NUMVEHICLES; ++i){
		CVehicle *v = i < pool->GetSize() ? pool->GetSlot(i) : nil;
		s_airFuseHistory[i].ref = v ? CPools::GetVehicleRef(v) : -1;
		if(v)
			s_airFuseHistory[i].pos = v->GetPosition();
	}
	s_airFuseFrame = CTimer::GetFrameCounter();
	s_airFuseValid = true;
}

static CVector
AirStepStart(CVehicle *v)
{
	const CVector end = v->GetPosition();
	CVehiclePool *pool = CPools::GetVehiclePool();
	if(!pool || !s_airFuseValid || CTimer::GetFrameCounter() - s_airFuseFrame != 1u)
		return end;
	const int32 i = pool->GetJustIndex_NoFreeAssert(v);
	if(i < 0 || i >= NUMVEHICLES || i >= pool->GetSize() || pool->GetSlot(i) != v)
		return end;
	const CAirFuseSample &old = s_airFuseHistory[i];
	const float limit = 1.0f + 400.0f * CTimer::GetTimeStepInSeconds();
	if(old.ref != CPools::GetVehicleRef(v) || (old.pos - end).MagnitudeSqr() > SQR(limit))
		return end;
	return old.pos;
}

static bool
SweptAirFuse(const CVector &p0, const CVector &p1, const CVector &q0, const CVector &q1,
	float radius, float &fraction)
{
	const CVector r0 = p0 - q0;
	const CVector dr = (p1 - p0) - (q1 - q0);
	const float d2 = dr.MagnitudeSqr();
	fraction = d2 > 1.0e-8f ? Clamp(-DotProduct(r0, dr) / d2, 0.0f, 1.0f) : 0.0f;
	return (r0 + dr * fraction).MagnitudeSqr() <= SQR(radius);
}

bool
CFighterMissiles::TestVehicleFuse(CVehicle *v, const CVector &p0, const CVector &p1,
	float radius, float &fraction)
{
	if(!v || !IsVehiclePointerValid(v))
		return false;
	return SweptAirFuse(p0, p1, AirStepStart(v), v->GetPosition(), radius, fraction);
}
static struct FighterHitState {
	int32 vehicleRef = -1;
	eFighterHitFeedback type = FIGHTER_HIT_NONE;
	uint32 at = 0;
} s_fighterHit;

static void SetFighterHit(CVehicle *fighter, eFighterHitFeedback type, uint32 now)
{
	if(type == FIGHTER_HIT_NONE)
		return;
	const int32 ref = CPools::GetVehicleRef(fighter);
	if(s_fighterHit.vehicleRef == ref && s_fighterHit.type == FIGHTER_HIT_DESTROYED &&
		type == FIGHTER_HIT_DAMAGE && now - s_fighterHit.at < 450u)
		return;
	s_fighterHit = {ref, type, now};
}

#ifdef MODERN_TPS_COMBAT
void
CFighterMissiles::ReportHitFeedback(CVehicle *fighter, eFighterHitFeedback type)
{
	if(fighter && fighter == FindPlayerVehicle() && fighter->pDriver == FindPlayerPed() && !CReplay::IsPlayingBack())
		SetFighterHit(fighter, type, CTimer::GetTimeInMilliseconds());
}
#endif

bool
CFighterMissiles::GetHitFeedback(CVehicle *fighter, eFighterHitFeedback &type, float &alpha, float &ageMs)
{
	if(!fighter || CReplay::IsPlayingBack() || s_fighterHit.type == FIGHTER_HIT_NONE ||
		fighter != FindPlayerVehicle() || fighter->pDriver != FindPlayerPed() ||
		s_fighterHit.vehicleRef != CPools::GetVehicleRef(fighter))
		return false;
	const bool destroyed = s_fighterHit.type == FIGHTER_HIT_DESTROYED;
	const float duration = destroyed ? 1450.0f : 950.0f;
	ageMs = static_cast<float>(CTimer::GetTimeInMilliseconds() - s_fighterHit.at);
	if(ageMs >= duration)
		return false;
	type = s_fighterHit.type;
	alpha = Min(1.0f, (duration - ageMs) / (destroyed ? 350.0f : 250.0f));
	return true;
}

struct FighterBlastSnapshot {
	int32 reference;
	float health;
};

static int SnapshotBlastVehicles(const CVector &position, const CVehicle *shooter,
	FighterBlastSnapshot (&before)[NUMVEHICLES])
{
	int count = 0;
	for(int i = 0; i < CPools::GetVehiclePool()->GetSize() && count < NUMVEHICLES; ++i){
		CVehicle *vehicle = CPools::GetVehiclePool()->GetSlot(i);
		if(vehicle && vehicle != shooter && vehicle->GetStatus() != STATUS_WRECKED &&
			vehicle->m_fHealth > 0.0f && (vehicle->GetPosition() - position).MagnitudeSqr() <= SQR(12.0f))
			before[count++] = {CPools::GetVehicleRef(vehicle), vehicle->m_fHealth};
	}
	return count;
}

static eFighterHitFeedback ReadBlastOutcome(const FighterBlastSnapshot *before, int count, eFighterHitFeedback outcome)
{
	for(int i = 0; i < count; ++i){
		CVehicle *vehicle = CPools::GetVehicle(before[i].reference);
		if(!vehicle)
			continue;
		const bool ignitedByHit = before[i].health >= 250.0f && vehicle->m_fHealth < 250.0f;
		if(vehicle->GetStatus() == STATUS_WRECKED || vehicle->m_fHealth <= 0.0f || ignitedByHit)
			return FIGHTER_HIT_DESTROYED;
		if(vehicle->m_fHealth < before[i].health - 1.0f && outcome == FIGHTER_HIT_NONE)
			outcome = FIGHTER_HIT_DAMAGE;
	}
	return outcome;
}
CFighterLauncherSlot CFighterMissiles::aLaunchers[MAX_FIGHTER_LAUNCHERS];
#ifdef ACE_COMBAT_MISSILE_FCS
CFighterFCSState CFighterMissiles::s_fcs;
#endif

template<typename T>
static inline void
SetFighterEntityRef(T *&slotPtr, T *newPtr)
{
	if(slotPtr == newPtr)
		return;
	if(slotPtr)
		slotPtr->CleanUpOldReference((CEntity**)&slotPtr);
	slotPtr = newPtr;
	if(slotPtr)
		slotPtr->RegisterReference((CEntity**)&slotPtr);
}

static void
ResetLauncherSlot(CFighterLauncherSlot &slot, CVehicle *pVeh, uint32 curFrame)
{
	SetFighterEntityRef(slot.m_pVeh, pVeh);
	for(int32 w = 0; w < MAX_FIGHTER_PYLONS; w++){
		slot.m_bPylonLoaded[w] = true;
		slot.m_nLastFireTimeMs[w] = 0;
	}
	slot.m_nNextPylon = 0;
	slot.m_nLastAccessFrame = curFrame;
}

CFighterLauncherSlot *
CFighterMissiles::GetOrAllocLauncherSlot(CVehicle *pVeh)
{
	if(!pVeh)
		return nil;

	uint32 curFrame = CTimer::GetFrameCounter();
	int32 emptyIdx = -1;
	int32 oldestIdx = 0;
	uint32 oldestFrame = 0xFFFFFFFF;

	for(int32 i = 0; i < MAX_FIGHTER_LAUNCHERS; i++){
		CFighterLauncherSlot &slot = aLaunchers[i];
		if(slot.m_pVeh && slot.m_pVeh != pVeh){
			if(!IsVehiclePointerValid(slot.m_pVeh) || slot.m_pVeh->GetStatus() == STATUS_WRECKED){
				ResetLauncherSlot(slot, nil, 0);
			}
		}
		if(slot.m_pVeh == pVeh){
			slot.m_nLastAccessFrame = curFrame;
			return &slot;
		}
		if(slot.m_pVeh == nil){
			if(emptyIdx < 0)
				emptyIdx = i;
		}else if(slot.m_nLastAccessFrame < oldestFrame){
			oldestFrame = slot.m_nLastAccessFrame;
			oldestIdx = i;
		}
	}

	int32 idx = (emptyIdx >= 0) ? emptyIdx : oldestIdx;
	CFighterLauncherSlot &out = aLaunchers[idx];
	ResetLauncherSlot(out, pVeh, curFrame);
	return &out;
}

static void
DestroyFighterMissileSlot(CFighterMissile &m)
{
	if(m.m_pAtomic){
		RwFrame *frame = RpAtomicGetFrame(m.m_pAtomic);
		RpAtomicDestroy(m.m_pAtomic);
		if(frame)
			RwFrameDestroy(frame);
		m.m_pAtomic = nil;
	}
	if(m.m_nOwnerModelId >= 0){
		CBaseModelInfo *mi = CModelInfo::GetModelInfo(m.m_nOwnerModelId);
		if(mi)
			mi->RemoveRef();
		m.m_nOwnerModelId = -1;
	}
	m.m_bActive = false;
	m.m_bNoDrop = false;
	SetFighterEntityRef(m.m_pOwnerVeh, (CVehicle*)nil);
	SetFighterEntityRef(m.m_pOwnerPed, (CPed*)nil);
#ifdef ACE_COMBAT_MISSILE_FCS
	SetFighterEntityRef(m.m_pTarget, (CVehicle*)nil);
	SetFighterEntityRef(m.m_pDecoyOwnerVeh, (CVehicle*)nil);
	m.m_bHoming = false;
	m.m_bHasPrevSeeker = false;
	m.m_fSmoothLatG = 0.0f;
	m.m_fMinDistToTarget = 100000.0f;
	m.m_fHighGMs = m.m_fLosOverMs = m.m_fPrevSeekerRange = 0.0f;
	m.m_bDecoyed = false;
	m.m_nDecoySlot = -1;
	m.m_nDecoyGeneration = 0u;
	m.m_vecDecoyPos = CVector(0.0f, 0.0f, 0.0f);
	m.m_nNextFlareCheckMs = 0;
	m.m_bAllowPlayerTarget = false;
	m.m_bAiFlareResponseUsed = false;
	m.m_bAiFlareFollowup = false;
#endif
}

void
CFighterMissiles::Init(void)
{
	s_airFuseValid = false;
	s_fighterHit = {};
	memset(aLaunchers, 0, sizeof(aLaunchers));
	for(int32 i = 0; i < MAX_FIGHTER_LAUNCHERS; i++)
		ResetLauncherSlot(aLaunchers[i], nil, 0);
#ifdef ACE_COMBAT_MISSILE_FCS
	memset(&s_fcs, 0, sizeof(s_fcs));
	ResetFCS();
#endif
	for(int32 i = 0; i < MAX_FIGHTER_MISSILES; i++){
		aMissiles[i].m_bActive = false;
		aMissiles[i].m_bNoDrop = false;
		aMissiles[i].m_pAtomic = nil;
		aMissiles[i].m_nOwnerModelId = -1;
		aMissiles[i].m_pOwnerVeh = nil;
		aMissiles[i].m_pOwnerPed = nil;
#ifdef ACE_COMBAT_MISSILE_FCS
		aMissiles[i].m_pTarget = nil;
		aMissiles[i].m_pDecoyOwnerVeh = nil;
		aMissiles[i].m_bHoming = false;
		aMissiles[i].m_bHasPrevSeeker = false;
		aMissiles[i].m_fSmoothLatG = 0.0f;
		aMissiles[i].m_fMinDistToTarget = 100000.0f;
		aMissiles[i].m_fSeekerFovDeg = 52.0f;
		aMissiles[i].m_fMaxTurnRateDegS = 58.0f;
		aMissiles[i].m_fHighGMs = aMissiles[i].m_fLosOverMs = aMissiles[i].m_fPrevSeekerRange = 0.0f;
		aMissiles[i].m_bDecoyed = false;
		aMissiles[i].m_nDecoySlot = -1;
		aMissiles[i].m_nDecoyGeneration = 0u;
		aMissiles[i].m_vecDecoyPos = CVector(0.0f, 0.0f, 0.0f);
		aMissiles[i].m_nNextFlareCheckMs = 0;
		aMissiles[i].m_bAllowPlayerTarget = false;
		aMissiles[i].m_bAiFlareResponseUsed = false;
		aMissiles[i].m_bAiFlareFollowup = false;
#endif
	}
}

void
CFighterMissiles::Shutdown(void)
{
	s_airFuseValid = false;
	s_fighterHit = {};
	for(int32 i = 0; i < MAX_FIGHTER_LAUNCHERS; i++)
		ResetLauncherSlot(aLaunchers[i], nil, 0);
#ifdef ACE_COMBAT_MISSILE_FCS
	ResetFCS();
#endif
	for(int32 i = 0; i < MAX_FIGHTER_MISSILES; i++){
		if(aMissiles[i].m_bActive || aMissiles[i].m_pAtomic)
			DestroyFighterMissileSlot(aMissiles[i]);
	}
}

static uint32
GetAircraftReloadMs(CVehicle *pVeh)
{
	uint32 reloadMs = 4000;
	const CAircraftSpec *spec = pVeh ? CVehicle::GetAircraftSpec(pVeh) : nil;
	if(spec && spec->nMissileReloadMs > 0)
		reloadMs = spec->nMissileReloadMs;
	return reloadMs;
}

void
CFighterMissiles::ClearLauncher(CVehicle *pVeh)
{
	if(!pVeh)
		return;
	for(int32 i = 0; i < MAX_FIGHTER_LAUNCHERS; i++){
		if(aLaunchers[i].m_pVeh == pVeh)
			ResetLauncherSlot(aLaunchers[i], nil, 0);
	}
#ifdef ACE_COMBAT_MISSILE_FCS
	if(s_fcs.m_pOwnerVeh == pVeh)
		ResetFCS();
#endif
}

bool
CFighterMissiles::SyncLauncher(CVehicle *pVeh, uint32 nowMs, int32 nPylons, uint32 *pOutNeedShowMask, uint32 *pOutReadyMask)
{
	if(pOutNeedShowMask)
		*pOutNeedShowMask = 0;
	if(pOutReadyMask)
		*pOutReadyMask = 0;
	if(!pVeh || nPylons <= 0)
		return false;

	nPylons = Clamp(nPylons, 1, MAX_FIGHTER_PYLONS);
	uint32 reloadMs = GetAircraftReloadMs(pVeh);

	bool bNewSlot = true;
	for(int32 i = 0; i < MAX_FIGHTER_LAUNCHERS; i++){
		if(aLaunchers[i].m_pVeh == pVeh){
			bNewSlot = false;
			break;
		}
	}
	CFighterLauncherSlot *pSlot = GetOrAllocLauncherSlot(pVeh);
	if(!pSlot)
		return false;

	uint32 needShowMask = 0;
	uint32 readyMask = 0;
	for(int32 w = 0; w < nPylons; w++){
		if(bNewSlot){
			pSlot->m_bPylonLoaded[w] = true;
			needShowMask |= (1u << w);
		}else if(!pSlot->m_bPylonLoaded[w]){
			if(nowMs < pSlot->m_nLastFireTimeMs[w] || (nowMs - pSlot->m_nLastFireTimeMs[w]) >= reloadMs){
				pSlot->m_bPylonLoaded[w] = true;
				needShowMask |= (1u << w);
			}
		}
		if(pSlot->m_bPylonLoaded[w])
			readyMask |= (1u << w);
	}

	if(pOutNeedShowMask)
		*pOutNeedShowMask = needShowMask;
	if(pOutReadyMask)
		*pOutReadyMask = readyMask;
	return (readyMask != 0);
}

int32
CFighterMissiles::GetNextReadyPylon(CVehicle *pVeh, int32 nPylons)
{
	if(!pVeh || nPylons <= 0)
		return -1;
	nPylons = Clamp(nPylons, 1, MAX_FIGHTER_PYLONS);
	CFighterLauncherSlot *pSlot = GetOrAllocLauncherSlot(pVeh);
	if(!pSlot)
		return -1;

	int32 start = (int32)pSlot->m_nNextPylon % nPylons;
	for(int32 step = 0; step < nPylons; step++){
		int32 w = (start + step) % nPylons;
		if(pSlot->m_bPylonLoaded[w])
			return w;
	}
	return -1;
}

void
CFighterMissiles::MarkPylonFired(CVehicle *pVeh, int32 pylonIdx, uint32 nowMs, int32 nPylons)
{
	nPylons = Clamp(nPylons, 1, MAX_FIGHTER_PYLONS);
	CFighterLauncherSlot *pSlot = GetOrAllocLauncherSlot(pVeh);
	bool bAnyRemaining = false;
	if(pSlot && pylonIdx >= 0 && pylonIdx < nPylons){
		pSlot->m_bPylonLoaded[pylonIdx] = false;
		pSlot->m_nLastFireTimeMs[pylonIdx] = nowMs;
		pSlot->m_nNextPylon = (uint8)((pylonIdx + 1) % nPylons);
		for(int32 w = 0; w < nPylons; w++){
			if(pSlot->m_bPylonLoaded[w]){
				bAnyRemaining = true;
				break;
			}
		}
	}
#ifdef ACE_COMBAT_MISSILE_FCS
	// Preserve active lock when another ready missile remains for immediate follow-up shot;
	// only clear lock back to tracking once all pylons are empty.
	if(!bAnyRemaining && s_fcs.m_pOwnerVeh == pVeh && s_fcs.m_eState > FIGHTER_LOCK_TRACKING){
		s_fcs.m_eState = FIGHTER_LOCK_TRACKING;
		s_fcs.m_fLockProgress = 0.0f;
		s_fcs.m_nHoldGraceStartMs = 0;
	}
#endif
}

void
CFighterMissiles::GetLauncherHudStatus(CVehicle *pVeh, int32 nPylons, bool *pOutReady, float *pOutProgress)
{
	nPylons = Clamp(nPylons, 0, MAX_FIGHTER_PYLONS);
	uint32 nowMs = CTimer::GetTimeInMilliseconds();
	uint32 reloadMs = GetAircraftReloadMs(pVeh);

	CFighterLauncherSlot *pSlot = nil;
	for(int32 i = 0; i < MAX_FIGHTER_LAUNCHERS; i++){
		if(aLaunchers[i].m_pVeh == pVeh){
			pSlot = &aLaunchers[i];
			break;
		}
	}

	for(int32 w = 0; w < MAX_FIGHTER_PYLONS; w++){
		bool ready = (w < nPylons);
		float prog = ready ? 1.0f : 0.0f;
		if(w < nPylons && pSlot){
			ready = pSlot->m_bPylonLoaded[w];
			if(ready){
				prog = 1.0f;
			}else if(nowMs >= pSlot->m_nLastFireTimeMs[w]){
				prog = Clamp((float)(nowMs - pSlot->m_nLastFireTimeMs[w]) / (float)reloadMs, 0.0f, 1.0f);
			}else{
				prog = 0.0f;
			}
		}
		if(pOutReady)
			pOutReady[w] = ready;
		if(pOutProgress)
			pOutProgress[w] = prog;
	}
}

#ifdef ACE_COMBAT_MISSILE_FCS
// Matches anonymous enum in src/vehicles/Heli.cpp without modifying Heli headers
enum
{
	VANILLA_HELI_STATUS_FLY_AWAY  = 2,
	VANILLA_HELI_STATUS_SHOT_DOWN = 3
};

bool
CFighterMissiles::IsValidAirTarget(CVehicle *pTarget, bool bAllowPlayer)
{
	if(!pTarget || !IsVehiclePointerValid(pTarget))
		return false;
	if(pTarget->GetStatus() == STATUS_PLAYER || pTarget == FindPlayerVehicle()){
		if(!bAllowPlayer)
			return false;
		return CVehicle::IsFixedWingAircraft(pTarget) && pTarget->m_fHealth > 0.0f && pTarget->m_nBombTimer == 0;
	}

	// 1. Scheduled planes: airliner (MI_AIRTRAIN) and banner biplane (MI_DEADDODO);
	//    strictly exclude MI_CHOPPER CPlane scenery dummies.
	if(pTarget->IsPlane()){
		int16 mi = pTarget->GetModelIndex();
		if(mi == MI_AIRTRAIN || mi == MI_DEADDODO){
			CPlane *pPlane = (CPlane*)pTarget;
			return (pPlane->bIsVisible && !pPlane->m_bHasBeenHit);
		}
		return false;
	}

	// 2. Managed ambient/patrol air units (Skimmer, etc.)
#ifdef AIR_UNIT_MANAGER
	if(CAirUnitMgr::IsTargetableVehicle(pTarget))
		return true;
#ifdef AIR_VIGILANTE_MISSION
	if(CAirUnitMgr::IsVigilanteVehicle(pTarget))
		return false;
#endif
#endif

	// 3. Vanilla wanted/script police CHeli units
	if(pTarget->IsHeli()){
		CHeli *pHeli = (CHeli*)pTarget;
		if(!pHeli->bIsVisible || !pHeli->m_rwObject || pHeli->bExplosionProof)
			return false;
		if(pHeli->m_heliStatus == VANILLA_HELI_STATUS_SHOT_DOWN ||
		   pHeli->m_heliStatus == VANILLA_HELI_STATUS_FLY_AWAY)
			return false;
		return true;
	}

#ifdef USS_NIMITZ_CARRIER
	if(CNimitzMgr::IsManagedVehicle(pTarget))
		return false;
#endif

	// 4. Airborne physical helicopters (MI_HUNTER, MI_POLMAV, MI_MAVERICK, etc.)
	//    Do not filter on bOffscreen so out-of-frustum HUD arrows & in-flight missile lock hold.
	if(pTarget->IsCar() && pTarget->IsRealHeli()){
		int16 mi = pTarget->GetModelIndex();
		if(mi == MI_RCRAIDER || mi == MI_RCGOBLIN)
			return false;
		if(!pTarget->bIsVisible || !pTarget->m_rwObject)
			return false;
		if(pTarget->GetStatus() == STATUS_WRECKED || pTarget->m_fHealth <= 0.0f || pTarget->m_nBombTimer != 0)
			return false;
		CAutomobile *pAuto = (CAutomobile*)pTarget;
		return (pAuto->m_nWheelsOnGround == 0) && !pAuto->bIsInWater && !pAuto->bTouchingWater &&
			(pAuto->pDriver != nil || pAuto->bEngineOn || pAuto->m_vecMoveSpeed.MagnitudeSqr() > SQR(0.02f));
	}

	return false;
}

static bool
IsFighterFcsCapable(CVehicle *pFighter)
{
	const CAircraftSpec *spec = pFighter ? CVehicle::GetAircraftSpec(pFighter) : nil;
	if(spec)
		return spec->bHasMissiles;
	return CVehicle::IsJetAircraft(pFighter);
}

static float GetFcsDetectRange(CVehicle *fighter)
{
	const CAircraftSpec *spec = CVehicle::GetAircraftSpec(fighter);
	if(spec && spec->fDetectRange > 10.0f)
		return spec->fDetectRange;
	return 2500.0f;
}

static void
GetFighterFcsEnvelope(CVehicle *pFighter, float &outDetectRange, float &outLockMaxRange, float &outLockConeDeg, float &outHoldConeDeg)
{
	outDetectRange = GetFcsDetectRange(pFighter);
	const CAircraftSpec *spec = pFighter ? CVehicle::GetAircraftSpec(pFighter) : nil;
	outLockMaxRange = (spec && spec->fLockRange > 10.0f)   ? spec->fLockRange   : 1650.0f;
	outLockConeDeg  = (spec && spec->fLockConeDeg > 1.0f)  ? spec->fLockConeDeg : 19.0f;
	outHoldConeDeg  = Max(outLockConeDeg + 8.0f, ACE_FCS_HOLD_CONE_DEG);
}

static void
ClearFcsTargetState(CFighterFCSState &fcs)
{
	SetFighterEntityRef(fcs.m_pTarget, (CVehicle*)nil);
	fcs.m_eState = FIGHTER_LOCK_NONE;
	fcs.m_fLockProgress = 0.0f;
	fcs.m_bHasPrevTargetVel = false;
	fcs.m_fSmoothLatG = 0.0f;
	fcs.m_nHighGMs = 0;
	fcs.m_fOutOfDetectMs = 0.0f;
	fcs.m_nHoldGraceStartMs = 0;
}

static void
SwitchFcsTarget(CFighterFCSState &fcs, CVehicle *pNewTarget)
{
	SetFighterEntityRef(fcs.m_pTarget, pNewTarget);
	fcs.m_eState = FIGHTER_LOCK_TRACKING;
	fcs.m_fLockProgress = 0.0f;
	fcs.m_bHasPrevTargetVel = false;
	fcs.m_fSmoothLatG = 0.0f;
	fcs.m_nHighGMs = 0;
	fcs.m_fOutOfDetectMs = 0.0f;
	fcs.m_nHoldGraceStartMs = 0;
}

static bool IsFcsMissionTarget(const CVehicle *target)
{
#ifdef AIR_VIGILANTE_MISSION
	return target && CAirVigilanteMgr::IsMissionTargetVehicle(target);
#else
	return false;
#endif
}

static bool IsFcsHostile(CVehicle *target)
{
#ifdef AIR_UNIT_MANAGER
	if(CAirUnitMgr::IsHostileFighter(target))
		return true;
#endif
	return target->IsHeli() || target->GetModelIndex() == MI_POLMAV;
}

static bool IsWithinFcsDetection(float distanceSquared, float detectRange)
{
	return distanceSquared >= 1.0f && distanceSquared <= SQR(detectRange);
}

static bool IsFcsAirborne(const CVehicle *fighter)
{
	return CVehicle::IsAirborneAceCombatVehicle(fighter);
}

static bool CanSelectFcsContact(bool hostile, bool vigilanteActive)
{
	return !vigilanteActive || hostile;
}

static CVector
FireControlVelocityMps(CVehicle *v)
{
	return v->IsPlane() ? static_cast<CPlane *>(v)->GetFireControlVelocityMps() : v->m_vecMoveSpeed * 50.0f;
}

static float
UpdateTargetLateralG(const CVector &targetVelMps, const CVector &refDir, float dtSec,
	bool bHasPrevVel, CVector &prevVel, float &smoothLatG, bool seeker = false)
{
	if(!bHasPrevVel || dtSec <= 0.0f){
		prevVel = targetVelMps;
		smoothLatG = 0.0f;
		return 0.0f;
	}
	CVector accel = (targetVelMps - prevVel) * (1.0f / dtSec);
	CVector aPerp = accel - refDir * DotProduct(accel, refDir);
	float rawLatG = aPerp.Magnitude() / 9.81f;
	// Smooth single-frame velocity/polyline spikes over ~100ms before evaluating break-lock G load
	// Match the original 30 Hz response across seeker frame lengths. Leave pre-launch FCS alone.
	float alpha = seeker ? 1.0f - powf(2.0f / 3.0f, dtSec * 30.0f) : Clamp(dtSec / 0.10f, 0.0f, 1.0f);
	smoothLatG += (rawLatG - smoothLatG) * alpha;
	prevVel = targetVelMps;
	return smoothLatG;
}

// NEXT is published by UpdateFCS and consumed by the next input update, not recomputed on a keypress.
static int32 s_nextFcsRef = -1;
static int32 s_visitedFcsRefs[NUMVEHICLES];
static int32 s_visitedFcsCount;
static uint32 s_lastFcsCycleMs;
static CVector s_fcsCycleForward;

void
CFighterMissiles::ResetFCS(void)
{
	SetFighterEntityRef(s_fcs.m_pOwnerVeh, (CVehicle*)nil);
	ClearFcsTargetState(s_fcs);
	s_fcs.m_vecTargetPos = CVector(0.0f, 0.0f, 0.0f);
	s_fcs.m_vecPrevTargetVel = CVector(0.0f, 0.0f, 0.0f);
	s_fcs.m_nLastToneMs = 0;
	s_fcs.m_nLastUpdateFrame = 0;
	s_nextFcsRef = -1;
	s_visitedFcsCount = 0;
}

void
CFighterMissiles::UpdateFCS(CVehicle *pFighter, bool bWeaponsLoaded, bool switchTarget)
{
	if(!pFighter || !IsVehiclePointerValid(pFighter) ||
	   !IsFighterFcsCapable(pFighter) || pFighter->GetStatus() != STATUS_PLAYER || !IsFcsAirborne(pFighter)){
		ResetFCS();
		return;
	}

	if(s_fcs.m_pOwnerVeh != pFighter){
		ResetFCS();
		SetFighterEntityRef(s_fcs.m_pOwnerVeh, pFighter);
	}

	constexpr uint32 cycleWindowMs = 750;
	constexpr float focusDetectGraceMs = 350.0f;
	constexpr float angleBandDeg = 2.0f;
	const uint32 selectionTime = CTimer::GetTimeInMilliseconds();
	const CVector fighterPos = pFighter->GetPosition();
	CVector fighterFwd = pFighter->GetForward();
	fighterFwd.Normalise();
	if(s_visitedFcsCount != 0 && (selectionTime - s_lastFcsCycleMs >= cycleWindowMs ||
	   DotProduct(fighterFwd, s_fcsCycleForward) < Cos(DEGTORAD(12.0f))))
		s_visitedFcsCount = 0;

	float fDetectRange, fLockMaxRange, fLockConeDeg, fHoldConeDeg;
	GetFighterFcsEnvelope(pFighter, fDetectRange, fLockMaxRange, fLockConeDeg, fHoldConeDeg);

	bool vigilanteActive = false;
#ifdef AIR_VIGILANTE_MISSION
	vigilanteActive = CAirVigilanteMgr::IsActive();
#endif
	struct Candidate {
		CVehicle *vehicle;
		int32 ref;
		float distanceSquared;
		int32 angleBand;
		bool autoEligible;
	};
	Candidate candidates[NUMVEHICLES];
	int32 count = 0;
	CVehicle *pCurrent = s_fcs.m_pTarget;
	for(int32 i = 0; i < CPools::GetVehiclePool()->GetSize() && count < NUMVEHICLES; ++i){
		CVehicle *vehicle = CPools::GetVehiclePool()->GetSlot(i);
		if(!vehicle || vehicle == pFighter || !IsValidAirTarget(vehicle))
			continue;
		const CVector offset = vehicle->GetPosition() - fighterPos;
		const float distanceSquared = offset.MagnitudeSqr();
		const bool hostile = IsFcsMissionTarget(vehicle) || IsFcsHostile(vehicle);
		const bool selectable = CanSelectFcsContact(hostile, vigilanteActive);
		if(vehicle == pCurrent && !selectable){
			ClearFcsTargetState(s_fcs);
			pCurrent = nil;
		}
		if(!selectable || !IsWithinFcsDetection(distanceSquared, fDetectRange))
			continue;
		const float dot = Clamp(DotProduct(fighterFwd, offset) / Sqrt(distanceSquared), -1.0f, 1.0f);
		const int32 band = static_cast<int32>(RADTODEG(Acos(dot)) / angleBandDeg);
		candidates[count++] = {vehicle, CPools::GetVehicleRef(vehicle), distanceSquared, band, hostile && dot > 0.0f};
	}
	std::sort(candidates, candidates + count, [](const Candidate &a, const Candidate &b) {
		if(a.angleBand != b.angleBand)
			return a.angleBand < b.angleBand;
		if(a.distanceSquared != b.distanceSquared)
			return a.distanceSquared < b.distanceSquared;
		return a.ref < b.ref;
	});

	if(pCurrent && !IsValidAirTarget(pCurrent))
		ClearFcsTargetState(s_fcs);
	if(s_fcs.m_pTarget){
		const float distanceSquared = (s_fcs.m_pTarget->GetPosition() - fighterPos).MagnitudeSqr();
		if(distanceSquared > SQR(fDetectRange)){
			s_fcs.m_fOutOfDetectMs += CTimer::GetGameFrameMs();
			if(s_fcs.m_fOutOfDetectMs >= focusDetectGraceMs)
				ClearFcsTargetState(s_fcs);
		}else{
			s_fcs.m_fOutOfDetectMs = 0.0f;
		}
	}

	if(switchTarget && s_nextFcsRef >= 0){
		const Candidate *chosen = std::find_if(candidates, candidates + count, [](const Candidate &candidate) {
			return candidate.ref == s_nextFcsRef;
		});
		if(chosen != candidates + count && chosen->vehicle != s_fcs.m_pTarget){
			const auto remember = [](int32 ref) {
				if(ref >= 0 && s_visitedFcsCount < NUMVEHICLES &&
				   std::find(s_visitedFcsRefs, s_visitedFcsRefs + s_visitedFcsCount, ref) == s_visitedFcsRefs + s_visitedFcsCount)
					s_visitedFcsRefs[s_visitedFcsCount++] = ref;
			};
			if(s_visitedFcsCount == 0)
				s_fcsCycleForward = fighterFwd;
			if(s_fcs.m_pTarget)
				remember(CPools::GetVehicleRef(s_fcs.m_pTarget));
			remember(chosen->ref);
			s_lastFcsCycleMs = selectionTime;
			SwitchFcsTarget(s_fcs, chosen->vehicle);
			if(!CCutsceneMgr::IsRunning() && !CTimer::GetIsUserPaused())
				DMAudio.PlayFrontEndSound(SOUND_FRONTEND_HIGHLIGHT_OPTION, 0);
		}
	}else if(!switchTarget && !s_fcs.m_pTarget){
		const Candidate *firstHostile = std::find_if(candidates, candidates + count, [](const Candidate &candidate) {
			return candidate.autoEligible;
		});
		if(firstHostile != candidates + count)
			SwitchFcsTarget(s_fcs, firstHostile->vehicle);
	}

	int32 firstAlternative = -1;
	s_nextFcsRef = -1;
	for(int32 i = 0; i < count; ++i){
		const Candidate &candidate = candidates[i];
		if(candidate.vehicle == s_fcs.m_pTarget)
			continue;
		if(firstAlternative < 0)
			firstAlternative = candidate.ref;
		if(std::find(s_visitedFcsRefs, s_visitedFcsRefs + s_visitedFcsCount, candidate.ref) ==
		   s_visitedFcsRefs + s_visitedFcsCount){
			s_nextFcsRef = candidate.ref;
			break;
		}
	}
	if(s_nextFcsRef < 0){
		s_visitedFcsCount = 0;
		s_nextFcsRef = firstAlternative;
	}
	s_fcs.m_nLastUpdateFrame = CTimer::GetFrameCounter();

	CVehicle *pBest = s_fcs.m_pTarget;
	if(!pBest)
		return;
	s_fcs.m_vecTargetPos = pBest->GetPosition();
	const CVector offset = s_fcs.m_vecTargetPos - fighterPos;
	const float bestDist = offset.Magnitude();
	if(!IsWithinFcsDetection(offset.MagnitudeSqr(), fDetectRange)){
		// Remember focus briefly at the scope boundary, but never display or fire a lock beyond it.
		s_fcs.m_eState = FIGHTER_LOCK_TRACKING;
		s_fcs.m_fLockProgress = 0.0f;
		s_fcs.m_bHasPrevTargetVel = false;
		s_fcs.m_nHighGMs = 0;
		s_fcs.m_nHoldGraceStartMs = 0;
		return;
	}
	const CVector bestDir = offset * (1.0f / bestDist);
	uint32 now = CTimer::GetTimeInMilliseconds();
	float dtSec = CTimer::GetTimeStepInSeconds();

	// Estimate smoothed target lateral G with debounce so brief path-node bends do not break lock
	const CVector targetVelMps = FireControlVelocityMps(pBest);
	float targetLatG = UpdateTargetLateralG(targetVelMps, bestDir, dtSec,
		s_fcs.m_bHasPrevTargetVel, s_fcs.m_vecPrevTargetVel, s_fcs.m_fSmoothLatG);
	s_fcs.m_bHasPrevTargetVel = true;

	if(bestDist < ACE_FCS_HIGH_G_RANGE && targetLatG > ACE_FCS_HIGH_G_THRESH)
		s_fcs.m_nHighGMs += CTimer::GetGameFrameMs();
	else
		s_fcs.m_nHighGMs = 0;
	bool bTargetHighG = (s_fcs.m_nHighGMs >= ACE_FCS_HIGH_G_GRACE_MS);

	float dot = DotProduct(fighterFwd, bestDir);
	float cosLock = Cos(DEGTORAD(fLockConeDeg));
	float cosHold = Cos(DEGTORAD(fHoldConeDeg));
	bool bInAcquireRange = (bestDist >= ACE_FCS_LOCK_MIN_RANGE && bestDist <= fLockMaxRange);
	bool bInHoldRange = (bestDist >= ACE_FCS_HOLD_MIN_RANGE && bestDist <= fLockMaxRange);
	bool bInLockCone = (dot >= cosLock);
	bool bInHoldCone = (dot >= cosHold);

	bool bLosClear = true;
	if(bWeaponsLoaded &&
	   ((s_fcs.m_eState == FIGHTER_LOCK_LOCKED && bInHoldRange && bInHoldCone) ||
	    (s_fcs.m_eState != FIGHTER_LOCK_LOCKED && bInAcquireRange && bInLockCone))){
		CWorld::pIgnoreEntity = pFighter;
		bLosClear = CWorld::GetIsLineOfSightClear(fighterPos + fighterFwd * 8.0f, s_fcs.m_vecTargetPos,
			true, false, false, false, false, true, false);
		CWorld::pIgnoreEntity = nil;
	}

	bool bCanAudio = (!CCutsceneMgr::IsRunning() && !CTimer::GetIsUserPaused());
	eFighterLockState prevState = s_fcs.m_eState;

	if(!bWeaponsLoaded){
		s_fcs.m_eState = FIGHTER_LOCK_TRACKING;
		s_fcs.m_fLockProgress = 0.0f;
		s_fcs.m_nHoldGraceStartMs = 0;
	}else if(s_fcs.m_eState == FIGHTER_LOCK_LOCKED){
		if(bInHoldRange && bInHoldCone && bLosClear && !bTargetHighG){
			s_fcs.m_nHoldGraceStartMs = 0;
			s_fcs.m_fLockProgress = 1.0f;
		}else{
			if(s_fcs.m_nHoldGraceStartMs == 0)
				s_fcs.m_nHoldGraceStartMs = now;
			if(!bInHoldRange || bTargetHighG || now < s_fcs.m_nHoldGraceStartMs ||
			   (now - s_fcs.m_nHoldGraceStartMs) >= ACE_FCS_HOLD_GRACE_MS){
				s_fcs.m_eState = FIGHTER_LOCK_TRACKING;
				s_fcs.m_fLockProgress = 0.0f;
				s_fcs.m_nHoldGraceStartMs = 0;
			}
		}
	}else{
		if(bInAcquireRange && bInLockCone && bLosClear && !bTargetHighG){
			s_fcs.m_eState = FIGHTER_LOCK_ACQUIRING;
			s_fcs.m_fLockProgress += (dtSec * 1000.0f) / (float)ACE_FCS_LOCK_TIME_MS;
			if(s_fcs.m_fLockProgress >= 1.0f){
				s_fcs.m_fLockProgress = 1.0f;
				s_fcs.m_eState = FIGHTER_LOCK_LOCKED;
				s_fcs.m_nHoldGraceStartMs = 0;
				if(bCanAudio && !DMAudio.HasFcsSeekerAudio()){
					DMAudio.PlayFrontEndSound(SOUND_FRONTEND_ENTER_OR_ADJUST, 0);
					s_fcs.m_nLastToneMs = now;
				}
			}
		}else{
			s_fcs.m_fLockProgress = Max(0.0f, s_fcs.m_fLockProgress - dtSec * 1.2f);
			if(s_fcs.m_fLockProgress <= 0.001f){
				s_fcs.m_fLockProgress = 0.0f;
				s_fcs.m_eState = FIGHTER_LOCK_TRACKING;
			}
		}
	}

	// Fallback lock-on audio tones using vanilla frontend SFX only when AIM-9 seeker WAVs are unavailable
	if(bCanAudio && !DMAudio.HasFcsSeekerAudio()){
		if(s_fcs.m_eState == FIGHTER_LOCK_ACQUIRING){
			uint32 toneInterval = (uint32)(280.0f - 140.0f * Clamp(s_fcs.m_fLockProgress, 0.0f, 1.0f));
			if(prevState != FIGHTER_LOCK_ACQUIRING || now < s_fcs.m_nLastToneMs || (now - s_fcs.m_nLastToneMs) >= toneInterval){
				DMAudio.PlayFrontEndSound(SOUND_CLOCK_TICK, 0);
				s_fcs.m_nLastToneMs = now;
			}
		}else if(s_fcs.m_eState == FIGHTER_LOCK_LOCKED && prevState == FIGHTER_LOCK_LOCKED){
			if(now < s_fcs.m_nLastToneMs || (now - s_fcs.m_nLastToneMs) >= 700){
				DMAudio.PlayFrontEndSound(SOUND_CLOCK_TICK, 0);
				s_fcs.m_nLastToneMs = now;
			}
		}
	}
}

CVehicle *
CFighterMissiles::GetLockedTarget(CVehicle *pFighter)
{
	if(s_fcs.m_eState != FIGHTER_LOCK_LOCKED || !GetFCSHudInfo(pFighter, nil, nil, nil, nil))
		return nil;
	return s_fcs.m_pTarget;
}

bool
CFighterMissiles::GetFCSHudInfo(CVehicle *pFighter, eFighterLockState *pOutState,
	CVector *pOutTargetPos, float *pOutDist, float *pOutProgress, const char **pOutTag, bool *missionTarget)
{
	if(missionTarget)
		*missionTarget = false;
	if(!pFighter || s_fcs.m_pOwnerVeh != pFighter || s_fcs.m_eState == FIGHTER_LOCK_NONE || !IsFcsAirborne(pFighter))
		return false;
	if(CTimer::GetFrameCounter() - s_fcs.m_nLastUpdateFrame > 2 || !IsValidAirTarget(s_fcs.m_pTarget))
		return false;
	CVector livePos = s_fcs.m_pTarget->GetPosition();
	const float distanceSquared = (livePos - pFighter->GetPosition()).MagnitudeSqr();
	if(!IsWithinFcsDetection(distanceSquared, GetFcsDetectRange(pFighter)))
		return false;
	if(pOutState)
		*pOutState = s_fcs.m_eState;
	if(pOutTargetPos)
		*pOutTargetPos = livePos;
	if(pOutDist)
		*pOutDist = Sqrt(distanceSquared);
	if(pOutProgress)
		*pOutProgress = s_fcs.m_fLockProgress;
	if(missionTarget)
		*missionTarget = IsFcsMissionTarget(s_fcs.m_pTarget);
	if(pOutTag){
		int16 targetMi = s_fcs.m_pTarget->GetModelIndex();
		if(targetMi == MI_AIRTRAIN)
			*pOutTag = "AIR";
		else if(targetMi == MI_DEADDODO)
			*pOutTag = "DOD";
#ifdef AIR_UNIT_MANAGER
		else if(CAirUnitMgr::IsManagedVehicle(s_fcs.m_pTarget))
			*pOutTag = CAirUnitMgr::GetHudTagForVehicle(s_fcs.m_pTarget);
#endif
		else if(s_fcs.m_pTarget->IsHeli() || s_fcs.m_pTarget->IsRealHeli())
			*pOutTag = "HEL";
		else
			*pOutTag = "AIR";
	}
	return true;
}

CRGBA
CFighterMissiles::GetFcsLockColour(eFighterLockState state)
{
	switch(state){
	case FIGHTER_LOCK_LOCKED: return CRGBA(255, 55, 45, 240);
	case FIGHTER_LOCK_ACQUIRING: return CRGBA(255, 220, 70, 235);
	default: return CRGBA(75, 255, 130, 225);
	}
}

int32
CFighterMissiles::GetSecondaryRadarTargets(CVehicle *pFighter, CFcsHudContact *out, int32 maxOut)
{
	if(!pFighter || !out || maxOut <= 0 || s_fcs.m_pOwnerVeh != pFighter ||
	   CTimer::GetFrameCounter() - s_fcs.m_nLastUpdateFrame > 2 || !IsFcsAirborne(pFighter))
		return 0;

	const float detectRange = GetFcsDetectRange(pFighter);
	const CVector fighterPos = pFighter->GetPosition();
	bool vigilanteActive = false;
#ifdef AIR_VIGILANTE_MISSION
	vigilanteActive = CAirVigilanteMgr::IsActive();
#endif
	int32 count = 0;
	const auto addContact = [&](CVehicle *vehicle, bool next) {
		if(count >= maxOut || vehicle == pFighter || vehicle == s_fcs.m_pTarget ||
		   !IsValidAirTarget(vehicle))
			return;
		const bool mission = IsFcsMissionTarget(vehicle);
		if((vigilanteActive && !mission && !IsFcsHostile(vehicle)) ||
		   !IsWithinFcsDetection((vehicle->GetPosition() - fighterPos).MagnitudeSqr(), detectRange))
			return;
		out[count++] = {vehicle->GetPosition(), mission, next};
	};

	// Reserve space for NEXT and mission contacts ahead of background traffic.
	CVehicle *next = s_nextFcsRef >= 0 ? CPools::GetVehicle(s_nextFcsRef) : nil;
	addContact(next, true);
#ifdef AIR_VIGILANTE_MISSION
	CVehicle *mission[AirVig::MaxTargets];
	const int missions = CAirVigilanteMgr::GetMissionTargets(mission);
	for(int i = 0; i < missions && count < maxOut; ++i){
		if(mission[i] != next)
			addContact(mission[i], false);
	}
#endif
	for(int32 i = 0; i < CPools::GetVehiclePool()->GetSize() && count < maxOut; ++i){
		CVehicle *vehicle = CPools::GetVehiclePool()->GetSlot(i);
		if(vehicle && vehicle != next && !IsFcsMissionTarget(vehicle))
			addContact(vehicle, false);
	}
	return count;
}

int32
CFighterMissiles::GetAirRadarContacts(CVehicle *pFighter, CAirRadarContact *pOutContacts, int32 maxOut, float maxRange)
{
	if(!pFighter || !pOutContacts || maxOut <= 0 || !IsFcsAirborne(pFighter))
		return 0;

	int32 count = 0;
	const CVector fighterPos = pFighter->GetPosition();
	const float maxRangeSq = SQR(maxRange);
	const float detectRange = GetFcsDetectRange(pFighter);
	eFighterLockState lockState = FIGHTER_LOCK_NONE;
	CVehicle *primary = GetFCSHudInfo(pFighter, &lockState, nil, nil, nil) ? s_fcs.m_pTarget : nil;
	CVehicle *next = nil;
	if(s_fcs.m_pOwnerVeh == pFighter && CTimer::GetFrameCounter() - s_fcs.m_nLastUpdateFrame <= 2 && s_nextFcsRef >= 0)
		next = CPools::GetVehicle(s_nextFcsRef);

	const auto addContact = [&](CVehicle *vehicle, bool mission) {
		if(count >= maxOut || vehicle == pFighter || !IsValidAirTarget(vehicle))
			return;
		const CVector offset = vehicle->GetPosition() - fighterPos;
		const bool detected = IsWithinFcsDetection(offset.MagnitudeSqr(), detectRange);
		const bool isPrimary = detected && vehicle == primary;
		const bool isNext = detected && vehicle == next && !isPrimary;
		if(!mission && !isPrimary && !isNext && offset.MagnitudeSqr2D() > maxRangeSq)
			return;
		CAirRadarContact &contact = pOutContacts[count++];
		contact.pos = vehicle->GetPosition();
		contact.bHostile = mission || IsFcsHostile(vehicle);
		contact.bPrimaryTarget = isPrimary;
		contact.bMissionCorridor = false;
#ifdef AIR_VIGILANTE_MISSION
		contact.bMissionCorridor = mission && CAirUnitMgr::IsVigilanteCorridorVehicle(vehicle);
#endif
		contact.bNextTarget = isNext;
		contact.bRadarOnlyMissionTarget = mission && !detected;
		contact.lockState = isPrimary ? lockState : FIGHTER_LOCK_NONE;
	};

	addContact(primary, IsFcsMissionTarget(primary));
	if(next != primary)
		addContact(next, IsFcsMissionTarget(next));
#ifdef AIR_VIGILANTE_MISSION
	CVehicle *mission[AirVig::MaxTargets];
	const int missions = CAirVigilanteMgr::GetMissionTargets(mission);
	for(int i = 0; i < missions && count < maxOut; ++i){
		if(mission[i] != primary && mission[i] != next)
			addContact(mission[i], true);
	}
#endif
	for(int32 i = 0; i < CPools::GetVehiclePool()->GetSize() && count < maxOut; ++i){
		CVehicle *vehicle = CPools::GetVehiclePool()->GetSlot(i);
		if(vehicle && vehicle != primary && vehicle != next && !IsFcsMissionTarget(vehicle))
			addContact(vehicle, false);
	}
	return count;
}

int32
CFighterMissiles::GetIncomingRadarMissiles(const CVehicle *pPlayerVeh, CVector *pOutPositions, int32 maxOut)
{
	if(!pPlayerVeh || !pOutPositions || maxOut <= 0)
		return 0;
	int32 count = 0;
	for(int32 i = 0; i < MAX_FIGHTER_MISSILES && count < maxOut; i++){
		const CFighterMissile &m = aMissiles[i];
		if(m.m_bActive && m.m_bHoming && !m.m_bDecoyed && m.m_pTarget == pPlayerVeh)
			pOutPositions[count++] = m.m_pos;
	}
	return count;
}

bool
CFighterMissiles::IsTargetThreatenedByPlayer(const CVehicle *pTargetVeh)
{
	if(!pTargetVeh)
		return false;
	CVehicle *pPlayerVeh = FindPlayerVehicle();
	CPed *pPlayerPed = FindPlayerPed();
	if(pPlayerVeh && s_fcs.m_pOwnerVeh == pPlayerVeh && IsFcsAirborne(pPlayerVeh) &&
	   CTimer::GetFrameCounter() <= s_fcs.m_nLastUpdateFrame + 2 &&
	   s_fcs.m_pTarget == pTargetVeh && s_fcs.m_eState >= FIGHTER_LOCK_ACQUIRING)
		return true;
	for(int32 i = 0; i < MAX_FIGHTER_MISSILES; i++){
		const CFighterMissile &m = aMissiles[i];
		if(m.m_bActive && m.m_bHoming && !m.m_bDecoyed && m.m_pTarget == pTargetVeh &&
		   ((pPlayerPed && m.m_pOwnerPed == pPlayerPed) || (pPlayerVeh && m.m_pOwnerVeh == pPlayerVeh)))
			return true;
	}
	return false;
}

void
CFighterMissiles::UpdateAiFlareDefense(CVehicle *target, uint32 now, uint32 cooldownMs,
	bool allowFollowup, uint32 &lastFlareMs)
{
	if(CReplay::IsPlayingBack())
		return;

	constexpr float reactionRange = 450.0f;
	constexpr uint32 followupDelayMs = 280;
	constexpr uint32 followupWindowMs = 500;
	const CVehicle *playerVehicle = FindPlayerVehicle();
	const CPed *playerPed = FindPlayerPed();
	const CVector targetPos = target->GetPosition();
	const CVector targetVelocity = target->m_vecMoveSpeed;
	const uint32 sinceLastFlare = now - lastFlareMs;
	const bool ready = lastFlareMs == 0 || sinceLastFlare >= cooldownMs;
	CFighterMissile *closest = nil;
	float closestDistanceSq = SQR(reactionRange);
	for(CFighterMissile &missile : aMissiles){
		if(!missile.m_bActive || !missile.m_bHoming || missile.m_bDecoyed || missile.m_pTarget != target ||
		   now >= missile.m_nExpireTimeMs || now - missile.m_nLaunchTimeMs < FIGHTER_MISSILE_GUIDANCE_DELAY_MS)
			continue;
		if(!((playerPed && missile.m_pOwnerPed == playerPed) || (playerVehicle && missile.m_pOwnerVeh == playerVehicle)))
			continue;
		if(!missile.m_bAiFlareFollowup && (!ready || missile.m_bAiFlareResponseUsed))
			continue;

		const CVector offset = targetPos - missile.m_pos;
		const float distanceSq = offset.MagnitudeSqr();
		const CVector relativeVelocity = missile.m_fwd * missile.m_fSpeed - targetVelocity;
		const bool closing = distanceSq <= SQR(reactionRange) && DotProduct(offset, missile.m_fwd) > 0.0f &&
			DotProduct(offset, relativeVelocity) > 0.0f;
		if(missile.m_bAiFlareFollowup){
			if(sinceLastFlare >= followupDelayMs){
				missile.m_bAiFlareFollowup = false;
				if(closing && sinceLastFlare <= followupWindowMs)
					CFighterFlares::SpawnAiBurst(target);
			}
			continue;
		}
		if(closing && (!closest || distanceSq < closestDistanceSq)){
			closest = &missile;
			closestDistanceSq = distanceSq;
		}
	}
	if(closest){
		closest->m_bAiFlareResponseUsed = true;
		closest->m_bAiFlareFollowup = allowFollowup;
		lastFlareMs = now;
		CFighterFlares::SpawnAiBurst(target);
	}
}
#endif

// The speed a missile leaves its launcher with, in units a frame.
static float
MissileLaunchSpeed(float initFwdSpeed)
{
	return Max(initFwdSpeed, 0.0f) + 0.35f;
}

void
CFighterMissiles::Spawn(RpAtomic *pSrcAtomic, const CMatrix &worldMat, const CVector &initFwd,
#ifdef ACE_COMBAT_MISSILE_FCS
	float initFwdSpeed, CVehicle *pOwnerVeh, CPed *pOwnerPed, CVehicle *pTarget,
	float overrideMissileSpeed, float overrideTurnRateDegS, float overrideSeekerFovDeg,
	float overrideAccel, int32 atomicOwnerModelId, bool bUnguidedRocket, uint32 overrideLifetimeMs)
#else
	float initFwdSpeed, CVehicle *pOwnerVeh, CPed *pOwnerPed,
	float overrideMissileSpeed, float overrideTurnRateDegS, float overrideSeekerFovDeg,
	float overrideAccel, int32 atomicOwnerModelId, bool bUnguidedRocket, uint32 overrideLifetimeMs)
#endif
{
	if(!pOwnerVeh)
		return;

	int32 slot = -1;
	uint32 oldestUnguidedLaunch = 0xFFFFFFFF;
	int32 oldestUnguidedSlot = -1;
	uint32 oldestAnyLaunch = 0xFFFFFFFF;
	int32 oldestAnySlot = 0;
	for(int32 i = 0; i < MAX_FIGHTER_MISSILES; i++){
		if(!aMissiles[i].m_bActive){
			slot = i;
			break;
		}
		if(aMissiles[i].m_bNoDrop && aMissiles[i].m_nLaunchTimeMs < oldestUnguidedLaunch){
			oldestUnguidedLaunch = aMissiles[i].m_nLaunchTimeMs;
			oldestUnguidedSlot = i;
		}
		if(aMissiles[i].m_nLaunchTimeMs < oldestAnyLaunch){
			oldestAnyLaunch = aMissiles[i].m_nLaunchTimeMs;
			oldestAnySlot = i;
		}
	}
	if(slot == -1){
		if(oldestUnguidedSlot != -1){
			slot = oldestUnguidedSlot;
		}else{
			if(bUnguidedRocket)
				return; // Never let unguided rockets evict live guided missiles
			slot = oldestAnySlot;
		}
		DestroyFighterMissileSlot(aMissiles[slot]);
	}

	RpAtomic *cloned = nil;
	if(pSrcAtomic){
		RwFrame *frame = RwFrameCreate();
		if(frame){
			cloned = RpAtomicClone(pSrcAtomic);
			if(!cloned){
				RwFrameDestroy(frame);
			}else{
				CMatrix frameAttach;
				frameAttach.Attach(RwFrameGetMatrix(frame));
				frameAttach = worldMat;
				frameAttach.UpdateRW();
				frameAttach.Detach();
				RwFrameUpdateObjects(frame);

				RpAtomicSetFrame(cloned, frame);
				CVisibilityPlugins::SetAtomicRenderCallback(cloned, nil);
				RpAtomicSetFlags(cloned, rpATOMICRENDER);
			}
		}
	}

	CFighterMissile &m = aMissiles[slot];
	m.m_mat = worldMat;
	m.m_pos = m.m_mat.GetPosition();
	m.m_prevPos = m.m_pos;
	m.m_fwd = initFwd;
	float fFwdLen = m.m_fwd.Magnitude();
	if(fFwdLen > 0.001f)
		m.m_fwd *= (1.0f / fFwdLen);
	else
		m.m_fwd = m.m_mat.GetForward();

	m.m_pAtomic = cloned;
	m.m_fSpeed = MissileLaunchSpeed(initFwdSpeed);
	m.m_fTargetSpeed = 5.50f;
	m.m_fAccel = 0.32f;
#ifdef ACE_COMBAT_MISSILE_FCS
	m.m_fSeekerFovDeg = 52.0f;
	m.m_fMaxTurnRateDegS = 58.0f;
#endif
	const CAircraftSpec *spec = CVehicle::GetAircraftSpec(pOwnerVeh);
	if(spec){
		if(spec->fMissileSpeed > 0.5f)
			m.m_fTargetSpeed = spec->fMissileSpeed;
		if(spec->fMissileAccel > 0.001f)
			m.m_fAccel = spec->fMissileAccel;
#ifdef ACE_COMBAT_MISSILE_FCS
		if(spec->fSeekerFovDeg > 1.0f)
			m.m_fSeekerFovDeg = spec->fSeekerFovDeg;
		if(spec->fMissileMaxTurnRate > 1.0f)
			m.m_fMaxTurnRateDegS = spec->fMissileMaxTurnRate;
#endif
	}
	if(overrideMissileSpeed > 0.5f)
		m.m_fTargetSpeed = overrideMissileSpeed;
	if(overrideAccel > 0.001f)
		m.m_fAccel = overrideAccel;
#ifdef ACE_COMBAT_MISSILE_FCS
	if(overrideTurnRateDegS > 1.0f)
		m.m_fMaxTurnRateDegS = overrideTurnRateDegS;
	if(overrideSeekerFovDeg > 1.0f)
		m.m_fSeekerFovDeg = overrideSeekerFovDeg;
#endif
	uint32 now = CTimer::GetTimeInMilliseconds();
	m.m_nLaunchTimeMs = now;
	m.m_nExpireTimeMs = now + (overrideLifetimeMs > 0u ? overrideLifetimeMs : FIGHTER_MISSILE_LIFETIME_MS);
	m.m_bNoDrop = bUnguidedRocket;
	SetFighterEntityRef(m.m_pOwnerVeh, pOwnerVeh);
	SetFighterEntityRef(m.m_pOwnerPed, pOwnerPed);
	m.m_nOwnerModelId = (atomicOwnerModelId >= 0 && atomicOwnerModelId < MODELINFOSIZE)
		? atomicOwnerModelId : pOwnerVeh->GetModelIndex();
	CBaseModelInfo *mi = CModelInfo::GetModelInfo(m.m_nOwnerModelId);
	if(mi)
		mi->AddRef();
#ifdef ACE_COMBAT_MISSILE_FCS
	bool bAllowPlayer = (pOwnerVeh != nil && pOwnerVeh != FindPlayerVehicle());
	m.m_bAllowPlayerTarget = bAllowPlayer;
	if(pTarget && IsValidAirTarget(pTarget, bAllowPlayer)){
		SetFighterEntityRef(m.m_pTarget, pTarget);
		m.m_bHoming = true;
		m.m_fMinDistToTarget = (pTarget->GetPosition() - m.m_pos).Magnitude();
	}else{
		SetFighterEntityRef(m.m_pTarget, (CVehicle*)nil);
		m.m_bHoming = false;
		m.m_fMinDistToTarget = 100000.0f;
	}
	m.m_bHasPrevSeeker = false;
	SetFighterEntityRef(m.m_pDecoyOwnerVeh, (CVehicle*)nil);
	m.m_vecPrevLosDir = m.m_fwd;
	m.m_vecPrevTargetVel = CVector(0.0f, 0.0f, 0.0f);
	m.m_fSmoothLatG = 0.0f;
	m.m_fHighGMs = m.m_fLosOverMs = m.m_fPrevSeekerRange = 0.0f;
	m.m_bDecoyed = false;
	m.m_nDecoySlot = -1;
	m.m_nDecoyGeneration = 0u;
	m.m_vecDecoyPos = CVector(0.0f, 0.0f, 0.0f);
	m.m_nNextFlareCheckMs = 0;
	m.m_bAiFlareResponseUsed = false;
	m.m_bAiFlareFollowup = false;
#endif
	m.m_bActive = true;
}

#ifdef ACE_COMBAT_MISSILE_FCS
static void
SteerMissileTowardPoint(CFighterMissile &m, const CVector &aimPos, float dtSec)
{
	CVector desiredDir = aimPos - m.m_pos;
	float desiredLen = desiredDir.Magnitude();
	if(desiredLen <= 0.001f)
		return;
	desiredDir *= (1.0f / desiredLen);

	float alignDot = Clamp(DotProduct(m.m_fwd, desiredDir), -1.0f, 1.0f);
	float angle = Acos(alignDot);
	if(angle > 0.0005f && dtSec > 0.0f){
		CVector perp = desiredDir - m.m_fwd * alignDot;
		float perpLen = perp.Magnitude();
		if(perpLen > 0.0001f){
			perp *= (1.0f / perpLen);
			float maxStep = DEGTORAD(m.m_fMaxTurnRateDegS) * dtSec;
			float step = Min(angle, maxStep);
			m.m_fwd = m.m_fwd * Cos(step) + perp * Sin(step);
			m.m_fwd.Normalise();

			CVector refUp = m.m_mat.GetUp();
			if(Abs(DotProduct(m.m_fwd, refUp)) > 0.98f)
				refUp = (Abs(m.m_fwd.z) < 0.9f) ? CVector(0.0f, 0.0f, 1.0f) : CVector(1.0f, 0.0f, 0.0f);
			CVector right = CrossProduct(m.m_fwd, refUp);
			right.Normalise();
			CVector up = CrossProduct(right, m.m_fwd);
			up.Normalise();
			m.m_mat.GetRight() = right;
			m.m_mat.GetForward() = m.m_fwd;
			m.m_mat.GetUp() = up;
		}
	}
}
#endif

static bool
AirWaterLevel(const CVector &p, float &z)
{
	if(CWaterLevel::GetWaterLevelNoWaves(p.x, p.y, p.z, &z))
		return true;
#ifdef EXTENDED_AIRSPACE
	return CWaterLevel::GetOpenSeaLevelNoWaves(p.x, p.y, p.z, &z);
#else
	return false;
#endif
}

static bool
TraceAirStep(const CVector &from, const CVector &to, CVehicle *owner,
	bool flare, bool skipManagedAir, CVector &hit, CEntity *&entity, bool &water)
{
	entity = nil;
	water = false;
	hit = to;
	bool solid = false;
	bool queryWorld = true;
#ifndef EXTENDED_AIRSPACE
	const auto inMap = [](const CVector &p) {
		return p.x >= WORLD_MIN_X && p.x < WORLD_MAX_X && p.y >= WORLD_MIN_Y && p.y < WORLD_MAX_Y;
	};
	queryWorld = inMap(from) && inMap(to);
#endif
	if(queryWorld){
		CColPoint point;
		CEntity *saved = CWorld::pIgnoreEntity;
		CWorld::pIgnoreEntity = owner;
		solid = CWorld::ProcessLineOfSight(from, to, point, entity,
			true, !flare, !flare, true, flare, false, false, false, skipManagedAir);
		CWorld::pIgnoreEntity = saved;
		if(solid)
			hit = point.point;
	}
	float z;
	if(!AirWaterLevel(to, z) || to.z > z)
		return solid;
	CVector wet = to;
	if(from.z > z){
		const CVector cross = from + (to - from) * ((from.z - z) / (from.z - to.z));
		float level;
		if(AirWaterLevel(cross, level) && Abs(level - z) < 0.01f)
			wet = cross;
	}
	wet.z = z;
	if(solid && (hit - from).MagnitudeSqr() <= (wet - from).MagnitudeSqr())
		return true;
	entity = nil;
	hit = wet;
	water = true;
	return true;
}

static bool
AirStepArmed(const CFighterMissile &m, uint32 elapsed, bool solidOrWater, const CVector &hit)
{
	if(elapsed < FIGHTER_MISSILE_ARM_TIME_MS)
		return false;
	if(!m.m_pOwnerVeh)
		return true;
	const float radius = m.m_bNoDrop ? 4.5f : FIGHTER_MISSILE_ARM_RADIUS;
	const CVector owner = m.m_pOwnerVeh->GetPosition();
	CVector test = hit;
	if(!solidOrWater){
		const CVector step = m.m_pos - m.m_prevPos;
		const float d2 = step.MagnitudeSqr();
		const float t = d2 > 1.0e-8f ? Clamp(DotProduct(owner - m.m_prevPos, step) / d2, 0.0f, 1.0f) : 0.0f;
		test = m.m_prevPos + step * t;
	}
	return (test - owner).MagnitudeSqr() >= SQR(radius);
}

// Would a guided missile of owner, launched from pos along dir, be lost before it arms? For a
// launcher that can wait. The line looked at is the one AirStepArmed leaves unarmed: as far as
// the missile flies in the steps that begin within the arming time, and on to where it leaves
// the sphere around the owner. The owner keeps its speed, and a step is measured from where the
// owner is at the end of it, as AirStepArmed does; the steps are taken as long as this frame's.
bool
CFighterMissiles::IsLaunchBlocked(CVehicle *owner, const CVector &pos, const CVector &dir,
	float initFwdSpeed, float cruiseSpeed, float accel)
{
	// The step of the launch frame itself begins at 0 ms: Update runs after the vehicles.
	const float dt = Max(CTimer::GetTimeStep(), 0.1f);
	const CVector ownerStep = owner->m_vecMoveSpeed;
	CVector fromOwner = pos - owner->GetPosition();   // the missile, as its owner sees it
	float speed = MissileLaunchSpeed(initFwdSpeed);
	float flown = 0.0f;   // at the start of the step
	float reach = 0.0f;   // the farthest point at which the missile is unarmed
	float ms = 0.0f;
	for(int step = 0; step < 64; step++){
		const bool timed = ms < (float)FIGHTER_MISSILE_ARM_TIME_MS;
		speed = Min(Max(cruiseSpeed, speed), speed + accel * dt);
		const CVector flight = dir * (speed * dt);
		const CVector start = fromOwner - ownerStep * dt;   // of this step, from the owner at its end
		float part = 1.0f;
		if(!timed){
			// Past the arming time only what is inside the sphere is unarmed: up to where this step leaves it.
			const float c = start.MagnitudeSqr() - SQR(FIGHTER_MISSILE_ARM_RADIUS);
			if(c >= 0.0f)
				break;
			const float a = flight.MagnitudeSqr();
			const float b = DotProduct(start, flight);
			if(a > 1.0e-8f)
				part = Min(1.0f, (-b + Sqrt(b * b - a * c)) / a);
		}
		// A step that leaves the sphere is not the last one: a fast owner can catch up with the next.
		reach = flown + speed * dt * part;
		flown += speed * dt;
		fromOwner = start + flight;
		ms += dt * 20.0f;
	}

	CVector hit;
	CEntity *entity;
	bool water;
	return TraceAirStep(pos, pos + dir * reach, owner, false, false, hit, entity, water);
}

#ifdef ACE_COMBAT_MISSILE_FCS
// Count only the continuous part of this sample inside both the range and G gates.
// A falling edge can still complete the hold before the counter is cleared.
static bool
UpdateMissileHighG(CFighterMissile &m, float prevG, float latG, float dist, float frameMs)
{
	const float prevDist = m.m_fPrevSeekerRange;
	float begin = 0.0f, end = 1.0f;
	if(prevDist >= ACE_MISSILE_HIGH_G_RANGE && dist >= ACE_MISSILE_HIGH_G_RANGE){
		m.m_fHighGMs = 0.0f;
		return false;
	}
	if(prevDist >= ACE_MISSILE_HIGH_G_RANGE)
		begin = (prevDist - ACE_MISSILE_HIGH_G_RANGE) / (prevDist - dist);
	else if(dist >= ACE_MISSILE_HIGH_G_RANGE)
		end = (ACE_MISSILE_HIGH_G_RANGE - prevDist) / (dist - prevDist);

	if(prevG < ACE_MISSILE_HIGH_G_THRESH && latG < ACE_MISSILE_HIGH_G_THRESH){
		m.m_fHighGMs = 0.0f;
		return false;
	}
	if(prevG < ACE_MISSILE_HIGH_G_THRESH)
		begin = Max(begin, (ACE_MISSILE_HIGH_G_THRESH - prevG) / (latG - prevG));
	else if(latG < ACE_MISSILE_HIGH_G_THRESH)
		end = Min(end, (prevG - ACE_MISSILE_HIGH_G_THRESH) / (prevG - latG));

	if(begin > 0.0f)
		m.m_fHighGMs = 0.0f;
	m.m_fHighGMs += Max(0.0f, end - begin) * frameMs;
	const bool broken = m.m_fHighGMs >= ACE_MISSILE_HIGH_G_GRACE_MS;
	if(dist >= ACE_MISSILE_HIGH_G_RANGE || latG < ACE_MISSILE_HIGH_G_THRESH)
		m.m_fHighGMs = 0.0f;
	return broken;
}
#endif

void
CFighterMissiles::Update(void)
{
	CVehicle *playerVehicle = FindPlayerVehicle();
	if(s_fighterHit.type != FIGHTER_HIT_NONE && (!playerVehicle || playerVehicle->pDriver != FindPlayerPed() ||
		s_fighterHit.vehicleRef != CPools::GetVehicleRef(playerVehicle)))
		s_fighterHit = {};
	float dt = CTimer::GetTimeStep();
	if(dt <= 0.0f){
		s_airFuseValid = false;
		return;
	}
#ifdef ACE_COMBAT_MISSILE_FCS
	float dtSec = CTimer::GetTimeStepInSeconds();
#endif

	uint32 now = CTimer::GetTimeInMilliseconds();
	bool active = false;
	for(int32 i = 0; i < MAX_FIGHTER_MISSILES; i++){
		CFighterMissile &m = aMissiles[i];
		if(!m.m_bActive)
			continue;
		active = true;

		if(now >= m.m_nExpireTimeMs){
			DestroyFighterMissileSlot(m);
			continue;
		}

		if(m.m_pOwnerVeh && !IsVehiclePointerValid(m.m_pOwnerVeh))
			SetFighterEntityRef(m.m_pOwnerVeh, (CVehicle*)nil);
		if(m.m_pOwnerPed && !m.m_pOwnerPed->IsPointerValid())
			SetFighterEntityRef(m.m_pOwnerPed, (CPed*)nil);
#ifdef ACE_COMBAT_MISSILE_FCS
		if(m.m_pDecoyOwnerVeh && !IsVehiclePointerValid(m.m_pDecoyOwnerVeh))
			SetFighterEntityRef(m.m_pDecoyOwnerVeh, (CVehicle*)nil);
#endif

		uint32 elapsed = now - m.m_nLaunchTimeMs;
		float targetSpeed = Max(m.m_fTargetSpeed, m.m_fSpeed);
		m.m_fSpeed = Min(targetSpeed, m.m_fSpeed + m.m_fAccel * dt);

#ifdef ACE_COMBAT_MISSILE_FCS
		// Autonomous post-launch homing, flare decoy seduction & high-maneuver break-lock
		if(m.m_bHoming && m.m_bDecoyed){
			if(!CFighterFlares::UpdateTrackedDecoy(m)){
				m.m_bHoming = false;
				m.m_nDecoySlot = -1;
				m.m_nDecoyGeneration = 0u;
				m.m_vecDecoyPos = CVector(0.0f, 0.0f, 0.0f);
				SetFighterEntityRef(m.m_pDecoyOwnerVeh, (CVehicle *)nil);
			}else if(elapsed >= FIGHTER_MISSILE_GUIDANCE_DELAY_MS){
				SteerMissileTowardPoint(m, m.m_vecDecoyPos, dtSec);
			}
		}else if(m.m_bHoming){
			if(!IsValidAirTarget(m.m_pTarget, m.m_bAllowPlayerTarget)){
				m.m_bHoming = false;
				SetFighterEntityRef(m.m_pTarget, (CVehicle*)nil);
			}else if(elapsed >= FIGHTER_MISSILE_GUIDANCE_DELAY_MS){
				if(now >= m.m_nNextFlareCheckMs){
					m.m_nNextFlareCheckMs = now + 90;
					float ab01 = Clamp((CVehicle::GetAceCombatThrottle(m.m_pTarget) - 0.55f) / 0.45f, 0.0f, 1.0f);
					if(CFighterFlares::TrySeduceMissile(m, ab01))
						SteerMissileTowardPoint(m, m.m_vecDecoyPos, dtSec);
				}
				if(m.m_bHoming && !m.m_bDecoyed){
					CVector targetPos = m.m_pTarget->GetPosition();
					CVector toTarget = targetPos - m.m_pos;
					float dist = toTarget.Magnitude();
					if(dist > 0.5f){
						CVector losDir = toTarget * (1.0f / dist);
						float fwdDot = DotProduct(m.m_fwd, losDir);

						// 1. Overshoot / pass-by cutoff (prevents unrealistic 180-deg loop-back)
						if(dist < m.m_fMinDistToTarget)
							m.m_fMinDistToTarget = dist;
						if(m.m_fMinDistToTarget < ACE_MISSILE_OVERSHOOT_ARM &&
						   (fwdDot < 0.0f || dist > m.m_fMinDistToTarget + ACE_MISSILE_OVERSHOOT_DELTA)){
							m.m_bHoming = false;
							SetFighterEntityRef(m.m_pTarget, (CVehicle*)nil);
						}

						// 2. Seeker gimbal FOV limit
						if(m.m_bHoming && fwdDot < Cos(DEGTORAD(m.m_fSeekerFovDeg))){
							m.m_bHoming = false;
							SetFighterEntityRef(m.m_pTarget, (CVehicle*)nil);
						}

						// 3. High LOS angular rate (mid-course only) & smoothed high-G lateral maneuver break-lock
						const CVector targetVelMps = m.m_bHoming
							? FireControlVelocityMps(m.m_pTarget) : CVector(0.0f, 0.0f, 0.0f);
						if(m.m_bHoming && dtSec > 0.0f){
							const float prevG = m.m_fSmoothLatG;
							float latG = UpdateTargetLateralG(targetVelMps, losDir, dtSec,
								m.m_bHasPrevSeeker, m.m_vecPrevTargetVel, m.m_fSmoothLatG, true);
							if(m.m_bHasPrevSeeker){
								float losDot = Clamp(DotProduct(m.m_vecPrevLosDir, losDir), -1.0f, 1.0f);
								const float losSin = CrossProduct(m.m_vecPrevLosDir, losDir).Magnitude();
								const float losRateDeg = RADTODEG(Atan2(losSin, losDot)) / dtSec;

								// Exempt terminal endgame from 1/R LOS-rate singularity near impact
								const bool losOver = dist > ACE_MISSILE_LOS_MIN_RANGE && losRateDeg > ACE_MISSILE_MAX_LOS_RATE_DEG;
								m.m_fLosOverMs = losOver ? m.m_fLosOverMs + dtSec * 1000.0f : 0.0f;
								const bool highGBreak = UpdateMissileHighG(m, prevG, latG, dist, dtSec * 1000.0f);
								if(highGBreak || m.m_fLosOverMs >= ACE_MISSILE_LOS_GRACE_MS){
									m.m_bHoming = false;
									SetFighterEntityRef(m.m_pTarget, (CVehicle*)nil);
								}
							}
							if(m.m_bHoming){
								m.m_fPrevSeekerRange = dist;
								m.m_vecPrevLosDir = losDir;
								m.m_bHasPrevSeeker = true;
							}
						}

						if(m.m_bHoming){
							float missileSpeedMps = m.m_fSpeed * 50.0f;
							CVector missileVelMps = m.m_fwd * missileSpeedMps;
							float closingSpeed = DotProduct(missileVelMps - targetVelMps, losDir);
							float effSpeed = Max(closingSpeed, missileSpeedMps * 0.6f);
							float tGo = (effSpeed > 1.0f) ? Clamp(dist / effSpeed, 0.0f, 3.0f) : 0.0f;
							CVector aimPos = targetPos + targetVelMps * (tGo * ACE_MISSILE_LEAD_FACTOR);
							SteerMissileTowardPoint(m, aimPos, dtSec);
						}
					}
				}
			}
		}
#endif

		m.m_prevPos = m.m_pos;
		m.m_pos += m.m_fwd * (m.m_fSpeed * dt);
		const bool bAirCarrier = m.m_pOwnerVeh &&
			(m.m_pOwnerVeh->IsRealPlane() || CVehicle::GetAircraftSpec(m.m_pOwnerVeh) != nil);
		if(!m.m_bNoDrop && bAirCarrier && elapsed < FIGHTER_MISSILE_DROP_TIME){
			float dropFrac = 1.0f - ((float)elapsed / (float)FIGHTER_MISSILE_DROP_TIME);
			m.m_pos.z -= 0.025f * dropFrac * dt;
		}

#ifdef EXTENDED_AIRSPACE
		const float fBound = EXTENDED_AIRSPACE_WATER_LIMIT;
#else
		const float fBound = 2000.0f;
#endif
		if(Abs(m.m_pos.x) > fBound || Abs(m.m_pos.y) > fBound || m.m_pos.z < -200.0f || m.m_pos.z > 10000.0f){
			DestroyFighterMissileSlot(m);
			continue;
		}

		m.m_mat.GetPosition() = m.m_pos;
		if(m.m_pAtomic){
			RwFrame *frame = RpAtomicGetFrame(m.m_pAtomic);
			if(frame){
				CMatrix frameAttach;
				frameAttach.Attach(RwFrameGetMatrix(frame));
				frameAttach = m.m_mat;
				frameAttach.UpdateRW();
				frameAttach.Detach();
				RwFrameUpdateObjects(frame);
			}
		}

		// Rocket exhaust trail, glow & smoke
		CVector prevTail = m.m_prevPos - m.m_fwd * 1.58f;
		CVector curTail = m.m_pos - m.m_fwd * 1.58f;
		CParticle::AddParticlesAlongLine(PARTICLE_ROCKET_SMOKE, prevTail, curTail, CVector(0.0f, 0.0f, 0.0f), 0.7f, 0, 0, 0, 2600);
#ifdef JET_EXHAUST_FX
		CJetExhausts::Register(curTail, m.m_mat.GetRight(), m.m_fwd, m.m_mat.GetUp(),
			0.16f, 0.92f, (uint32)(uintptr)&aMissiles[i] + 101);
#endif
		CCoronas::RegisterCorona((uint32)(uintptr)&aMissiles[i] + 201, 255, 195, 105, 255,
			curTail, 0.85f, 800.0f, CCoronas::TYPE_NORMAL, CCoronas::FLARE_NONE,
			CCoronas::REFLECTION_ON, CCoronas::LOSCHECK_OFF, CCoronas::STREAK_OFF, 0.0f);

		{
#ifdef ACE_COMBAT_MISSILE_FCS
			const bool bIsAiMissile = m.m_bAllowPlayerTarget;
#else
			const bool bIsAiMissile = false;
#endif
			bool hitFlare = false;
			eFighterHitFeedback outcome = FIGHTER_HIT_NONE;
			CVector hitPos;
			CEntity *pHitEntity = nil;
			bool water = false;
			bool bHit = TraceAirStep(m.m_prevPos, m.m_pos, m.m_pOwnerVeh,
				false, bIsAiMissile, hitPos, pHitEntity, water);
			if(!AirStepArmed(m, elapsed, bHit, hitPos)){
				if(bHit){
					CParticle::AddParticle(water ? PARTICLE_BOAT_SPLASH : PARTICLE_SPARK,
						hitPos, CVector(0.0f, 0.0f, 0.12f));
					DestroyFighterMissileSlot(m);
				}
				continue;
			}

			if(bHit && !bIsAiMissile && pHitEntity && pHitEntity->IsVehicle()){
				CVehicle *vehicle = static_cast<CVehicle *>(pHitEntity);
				if(vehicle->IsHeli()){
					bool downed = false;
					if(CHeli::TestRocketCollision(&hitPos, &downed))
						outcome = downed ? FIGHTER_HIT_DESTROYED : FIGHTER_HIT_DAMAGE;
				}else if(vehicle->IsPlane()){
					if(CPlane::TestRocketSegmentCollision(m.m_prevPos, hitPos, &hitPos))
						outcome = FIGHTER_HIT_DESTROYED;
				}
			}

			if(!bHit && !bIsAiMissile){
#ifdef AERIAL_TARGETS_EXPANDED
				CVector aerialHit = m.m_pos;
				if(CPlane::TestRocketSegmentCollision(m.m_prevPos, m.m_pos, &aerialHit)){
					hitPos = aerialHit;
					bHit = true;
					outcome = FIGHTER_HIT_DESTROYED;
				}else{
					CVector seg = m.m_pos - m.m_prevPos;
					float segLen = seg.Magnitude();
					int32 steps = Clamp((int32)(segLen / 4.0f) + 1, 1, 8);
					for(int32 s = 1; s <= steps; s++){
						CVector sample = m.m_prevPos + seg * ((float)s / (float)steps);
						bool downed = false;
						if(CHeli::TestRocketCollision(&sample, &downed)){
							hitPos = sample;
							bHit = true;
							outcome = downed ? FIGHTER_HIT_DESTROYED : FIGHTER_HIT_DAMAGE;
							break;
						}
					}
				}
#else
				CVector seg = m.m_pos - m.m_prevPos;
				float segLen = seg.Magnitude();
				int32 steps = Clamp((int32)(segLen / 4.0f) + 1, 1, 8);
				for(int32 s = 1; s <= steps; s++){
					CVector sample = m.m_prevPos + seg * ((float)s / (float)steps);
					bool downed = false;
					const bool hitHeli = CHeli::TestRocketCollision(&sample, &downed);
					if(hitHeli || CPlane::TestRocketCollision(&sample)){
						hitPos = sample;
						bHit = true;
						outcome = !hitHeli || downed ? FIGHTER_HIT_DESTROYED : FIGHTER_HIT_DAMAGE;
						break;
					}
				}
#endif
			}

			if(!bHit){
				CVector candidate = m.m_pos;
				bool found = false;
#ifdef AIR_UNIT_MANAGER
				if(!bIsAiMissile
#ifdef ACE_COMBAT_MISSILE_FCS
				   && !m.m_bDecoyed
#endif
				)
					found = CAirUnitMgr::TestRocketSegmentCollision(m.m_prevPos, m.m_pos,
						FIGHTER_MISSILE_PROX_RADIUS, &candidate, m.m_pOwnerVeh);
#endif
#ifdef ACE_COMBAT_MISSILE_FCS
				if(m.m_bHoming && m.m_bDecoyed){
					hitFlare = CFighterFlares::TestMissileSegmentNearFlare(m, candidate);
					found = hitFlare;
				}else if(m.m_bHoming && !m.m_bDecoyed && IsValidAirTarget(m.m_pTarget, m.m_bAllowPlayerTarget) &&
				         !m.m_pTarget->IsPlane() && !m.m_pTarget->IsHeli()){
					float t;
					if(TestVehicleFuse(m.m_pTarget, m.m_prevPos, m.m_pos, FIGHTER_MISSILE_PROX_RADIUS, t)){
						const CVector p = m.m_prevPos + (m.m_pos - m.m_prevPos) * t;
						if(!found || (p - m.m_prevPos).MagnitudeSqr() < (candidate - m.m_prevPos).MagnitudeSqr())
							candidate = p;
						found = true;
					}
				}
#endif
				if(found){
					hitPos = candidate;
					bHit = true;
				}
			}

			if(bHit){
				const bool playerMissile = !bIsAiMissile && !m.m_bNoDrop && !hitFlare && playerVehicle &&
					m.m_pOwnerVeh == playerVehicle && playerVehicle->pDriver == FindPlayerPed();
				FighterBlastSnapshot before[NUMVEHICLES];
				const int snapshots = playerMissile ? SnapshotBlastVehicles(hitPos, playerVehicle, before) : 0;
				CPed *pShooter = bIsAiMissile ? m.m_pOwnerPed : (m.m_pOwnerPed ? m.m_pOwnerPed : FindPlayerPed());
				CEntity *creator = pShooter;
#ifdef AIR_VIGILANTE_MISSION
				// Preserve the wave affiliation even if the pilot was killed in flight.
				if(bIsAiMissile && CAirUnitMgr::IsVigilanteVehicle(m.m_pOwnerVeh))
					creator = m.m_pOwnerVeh;
#endif
				CExplosion::AddExplosion(nil, creator, EXPLOSION_ROCKET, hitPos, 0);
				if(playerMissile && m.m_pOwnerVeh == playerVehicle && FindPlayerVehicle() == playerVehicle)
					SetFighterHit(playerVehicle, ReadBlastOutcome(before, snapshots, outcome), now);
				DestroyFighterMissileSlot(m);
			}
		}
	}
	SaveAirFuseHistory(active);
}

void
CFighterMissiles::Render(void)
{
	bool bAny = false;
	void *prevFogEnable = nil;
	void *prevFogColor = nil;
	for(int32 i = 0; i < MAX_FIGHTER_MISSILES; i++){
		if(aMissiles[i].m_bActive && aMissiles[i].m_pAtomic){
			if(!bAny){
				RwRenderStateGet(rwRENDERSTATEFOGENABLE, &prevFogEnable);
				RwRenderStateGet(rwRENDERSTATEFOGCOLOR, &prevFogColor);
				RwRenderStateSet(rwRENDERSTATEFOGENABLE, (void*)TRUE);
				RwRenderStateSet(rwRENDERSTATEFOGCOLOR,
					(void*)(uintptr)RWRGBALONG(CTimeCycle::GetFogRed(), CTimeCycle::GetFogGreen(), CTimeCycle::GetFogBlue(), 255));
				ActivateDirectional();
				SetAmbientColours();
				bAny = true;
			}
			RpAtomicRender(aMissiles[i].m_pAtomic);
		}
	}
	if(bAny){
		ReSetAmbientAndDirectionalColours();
		RwRenderStateSet(rwRENDERSTATEFOGCOLOR, prevFogColor);
		RwRenderStateSet(rwRENDERSTATEFOGENABLE, prevFogEnable);
	}
}

#ifdef GTA_REPLAY
struct CFighterMissilesReplayBackup
{
	bool  bValid;
	int32 aLauncherVehRefs[MAX_FIGHTER_LAUNCHERS];
	int32 aMissileOwnerVehRefs[MAX_FIGHTER_MISSILES];
	int32 aMissileOwnerPedRefs[MAX_FIGHTER_MISSILES];
#ifdef ACE_COMBAT_MISSILE_FCS
	int32 aMissileTargetVehRefs[MAX_FIGHTER_MISSILES];
	int32 aMissileDecoyVehRefs[MAX_FIGHTER_MISSILES];
	int32 fcsOwnerVehRef;
	int32 fcsTargetVehRef;
#endif
};

static CFighterMissilesReplayBackup s_missilesReplayBackup;

void
CFighterMissiles::SaveForReplay(void)
{
	s_fighterHit = {};
	CPedPool *pPedPool = CPools::GetPedPool();
	for(int32 i = 0; i < MAX_FIGHTER_LAUNCHERS; i++)
		s_missilesReplayBackup.aLauncherVehRefs[i] = GetSafeReplayVehRef(aLaunchers[i].m_pVeh);

	for(int32 i = 0; i < MAX_FIGHTER_MISSILES; i++){
		s_missilesReplayBackup.aMissileOwnerVehRefs[i] = GetSafeReplayVehRef(aMissiles[i].m_pOwnerVeh);
		int32 pedRef = -1;
		if(aMissiles[i].m_pOwnerPed && pPedPool && pPedPool->GetJustIndex_NoFreeAssert(aMissiles[i].m_pOwnerPed) >= 0)
			pedRef = CPools::GetPedRef(aMissiles[i].m_pOwnerPed);
		s_missilesReplayBackup.aMissileOwnerPedRefs[i] = pedRef;
#ifdef ACE_COMBAT_MISSILE_FCS
		s_missilesReplayBackup.aMissileTargetVehRefs[i] = GetSafeReplayVehRef(aMissiles[i].m_pTarget);
		s_missilesReplayBackup.aMissileDecoyVehRefs[i]  = GetSafeReplayVehRef(aMissiles[i].m_pDecoyOwnerVeh);
#endif
	}
#ifdef ACE_COMBAT_MISSILE_FCS
	s_missilesReplayBackup.fcsOwnerVehRef  = GetSafeReplayVehRef(s_fcs.m_pOwnerVeh);
	s_missilesReplayBackup.fcsTargetVehRef = GetSafeReplayVehRef(s_fcs.m_pTarget);
#endif
	s_missilesReplayBackup.bValid = true;
}

void
CFighterMissiles::RestoreAfterReplay(void)
{
	s_airFuseValid = false;
	if(!s_missilesReplayBackup.bValid)
		return;
	s_missilesReplayBackup.bValid = false;

	for(int32 i = 0; i < MAX_FIGHTER_LAUNCHERS; i++)
		RebindReplayVehRef(aLaunchers[i].m_pVeh, s_missilesReplayBackup.aLauncherVehRefs[i]);

	for(int32 i = 0; i < MAX_FIGHTER_MISSILES; i++){
		RebindReplayVehRef(aMissiles[i].m_pOwnerVeh, s_missilesReplayBackup.aMissileOwnerVehRefs[i]);
		int32 pedRef = s_missilesReplayBackup.aMissileOwnerPedRefs[i];
		CPed *pPed = (pedRef >= 0 && CPools::GetPedPool()) ? CPools::GetPed(pedRef) : nil;
		if(pPed && pPed->IsPointerValid()){
			pPed->CleanUpOldReference((CEntity**)&aMissiles[i].m_pOwnerPed);
			aMissiles[i].m_pOwnerPed = pPed;
			pPed->RegisterReference((CEntity**)&aMissiles[i].m_pOwnerPed);
		}else{
			aMissiles[i].m_pOwnerPed = nil;
		}
#ifdef ACE_COMBAT_MISSILE_FCS
		RebindReplayVehRef(aMissiles[i].m_pTarget, s_missilesReplayBackup.aMissileTargetVehRefs[i]);
		RebindReplayVehRef(aMissiles[i].m_pDecoyOwnerVeh, s_missilesReplayBackup.aMissileDecoyVehRefs[i]);
#endif
	}
#ifdef ACE_COMBAT_MISSILE_FCS
	RebindReplayVehRef(s_fcs.m_pOwnerVeh, s_missilesReplayBackup.fcsOwnerVehRef);
	RebindReplayVehRef(s_fcs.m_pTarget, s_missilesReplayBackup.fcsTargetVehRef);
	s_nextFcsRef = -1;
	s_visitedFcsCount = 0;
#endif
}
#endif

CFighterFlarePellet    CFighterFlares::aPellets[MAX_ACTIVE_FLARES];
CFighterFlareDispenser CFighterFlares::aDispensers[MAX_FLARE_DISPENSERS];

static void
ResetFlareDispenserSlot(CFighterFlareDispenser &d, CVehicle *pVeh, int32 maxSalvos, uint32 reloadMs, uint32 curFrame)
{
	SetFighterEntityRef(d.m_pVeh, pVeh);
	d.m_nMaxSalvos           = Max(1, maxSalvos);
	d.m_nSalvosLeft          = d.m_nMaxSalvos;
	d.m_nReloadMs            = Max(1000u, reloadMs);
	d.m_bReloading           = false;
	d.m_nReloadStartMs       = 0;
	d.m_nLastTriggerMs       = 0;
	d.m_nBurstPairsRemaining = 0;
	d.m_nNextPairMs          = 0;
	d.m_nLastAccessFrame     = curFrame;
}

CFighterFlareDispenser *
CFighterFlares::FindDispenser(CVehicle *pVeh)
{
	if (!pVeh)
		return nil;
	for (int32 i = 0; i < MAX_FLARE_DISPENSERS; i++) {
		if (aDispensers[i].m_pVeh == pVeh)
			return &aDispensers[i];
	}
	return nil;
}

CFighterFlareDispenser *
CFighterFlares::GetOrAllocDispenser(CVehicle *pVeh, int32 maxSalvos, uint32 reloadMs)
{
	if (!pVeh)
		return nil;
	uint32 curFrame = CTimer::GetFrameCounter();
	CVehicle *pPlayerVeh = FindPlayerVehicle();
	int32 emptyIdx = -1;
	int32 oldestIdx = -1;
	uint32 oldestFrame = 0xFFFFFFFF;

	for (int32 i = 0; i < MAX_FLARE_DISPENSERS; i++) {
		CFighterFlareDispenser &d = aDispensers[i];
		if (d.m_pVeh && d.m_pVeh != pVeh) {
			if (!IsVehiclePointerValid(d.m_pVeh) || d.m_pVeh->GetStatus() == STATUS_WRECKED)
				ResetFlareDispenserSlot(d, nil, 4, 30000, 0);
		}
		if (d.m_pVeh == pVeh) {
			d.m_nMaxSalvos = Max(1, maxSalvos);
			d.m_nReloadMs  = Max(1000u, reloadMs);
			d.m_nLastAccessFrame = curFrame;
			return &d;
		}
		if (d.m_pVeh == nil) {
			if (emptyIdx < 0)
				emptyIdx = i;
		} else if (d.m_pVeh != pPlayerVeh && d.m_nLastAccessFrame < oldestFrame) {
			oldestFrame = d.m_nLastAccessFrame;
			oldestIdx = i;
		}
	}

	int32 fallbackIdx = (aDispensers[0].m_pVeh == pPlayerVeh) ? 1 : 0;
	int32 idx = (emptyIdx >= 0) ? emptyIdx : ((oldestIdx >= 0) ? oldestIdx : fallbackIdx);
	ResetFlareDispenserSlot(aDispensers[idx], pVeh, maxSalvos, reloadMs, curFrame);
	return &aDispensers[idx];
}

// Blackbody color-temperature curve (2200K flash -> incandescent white-gold -> molten amber -> dark ember)
static void
EvalFlareBlackbodyColor(float u, float flicker, uint8 &coreR, uint8 &coreG, uint8 &coreB,
                        uint8 &haloR, uint8 &haloG, uint8 &haloB, float &outIntensity)
{
	if (u < 0.06f) {
		coreR = 255; coreG = 255; coreB = 255;
		haloR = 225; haloG = 240; haloB = 255;
		outIntensity = (1.35f + 0.85f * (1.0f - u / 0.06f)) * flicker;
	} else if (u < 0.44f) {
		float k = (u - 0.06f) / 0.38f;
		coreR = 255; coreG = (uint8)(254.0f - 18.0f * k); coreB = (uint8)(235.0f - 95.0f * k);
		haloR = 255; haloG = (uint8)(205.0f - 45.0f * k); haloB = (uint8)(95.0f  - 55.0f * k);
		outIntensity = (1.28f - 0.18f * k) * flicker;
	} else if (u < 0.78f) {
		float k = (u - 0.44f) / 0.34f;
		coreR = 255; coreG = (uint8)(236.0f - 118.0f * k); coreB = (uint8)(140.0f - 115.0f * k);
		haloR = 255; haloG = (uint8)(160.0f - 95.0f * k);  haloB = (uint8)(40.0f  - 30.0f * k);
		outIntensity = (1.10f - 0.55f * k) * flicker;
	} else {
		float k = Clamp((u - 0.78f) / 0.22f, 0.0f, 1.0f);
		coreR = (uint8)(255.0f * (1.0f - 0.35f * k));
		coreG = (uint8)(118.0f * (1.0f - 0.75f * k));
		coreB = (uint8)(25.0f  * (1.0f - k));
		haloR = coreR; haloG = (uint8)(65.0f * (1.0f - k)); haloB = 0;
		outIntensity = 0.55f * (1.0f - k) * flicker;
	}
}

void
CFighterFlares::Init(void)
{
	for (int32 i = 0; i < MAX_ACTIVE_FLARES; i++) {
		SetFighterEntityRef(aPellets[i].m_pOwnerVeh, (CVehicle*)nil);
		aPellets[i].m_bActive = false;
	}
	for (int32 i = 0; i < MAX_FLARE_DISPENSERS; i++)
		ResetFlareDispenserSlot(aDispensers[i], nil, 4, 30000, 0);
}

void
CFighterFlares::Shutdown(void)
{
	Init();
}

void
CFighterFlares::EmitFlarePair(CVehicle *pVeh, bool bPlayAudio)
{
	if (!pVeh || !IsVehiclePointerValid(pVeh))
		return;

	uint32 nowMs = CTimer::GetTimeInMilliseconds();
	CVector vehVelMps = pVeh->m_vecMoveSpeed * 50.0f;
	CVector right = pVeh->GetRight();
	CVector fwd   = pVeh->GetForward();
	CVector up    = pVeh->GetUp();

	for (int32 side = -1; side <= 1; side += 2) {
		int32 slot = -1;
		uint32 oldestMs = 0xFFFFFFFF;
		int32 oldestSlot = 0;
		for (int32 i = 0; i < MAX_ACTIVE_FLARES; i++) {
			if (!aPellets[i].m_bActive) { slot = i; break; }
			if (aPellets[i].m_nSpawnMs < oldestMs) { oldestMs = aPellets[i].m_nSpawnMs; oldestSlot = i; }
		}
		if (slot < 0) {
			slot = oldestSlot;
			SetFighterEntityRef(aPellets[slot].m_pOwnerVeh, (CVehicle*)nil);
		}

		CVector localPort(side * 0.95f, -4.60f, -0.55f);
		CVector worldStart = pVeh->GetMatrix() * localPort;
		float ejectLat  = CGeneral::GetRandomNumberInRange(22.0f, 29.0f) * (float)side;
		float ejectDown = CGeneral::GetRandomNumberInRange(7.5f, 13.5f);
		float ejectAft  = CGeneral::GetRandomNumberInRange(6.0f, 12.0f);
		CVector ejectVelMps = vehVelMps + right * ejectLat - up * ejectDown - fwd * ejectAft;

		CFighterFlarePellet &fp = aPellets[slot];
		if(++fp.m_nGeneration == 0u)
			++fp.m_nGeneration;
		fp.m_bActive      = true;
		SetFighterEntityRef(fp.m_pOwnerVeh, pVeh);
		fp.m_pos          = worldStart;
		fp.m_prevPos      = worldStart;
		fp.m_vel          = ejectVelMps;
		fp.m_trail[0]     = worldStart;
		fp.m_trail[1]     = worldStart;
		fp.m_nTrailCount  = 2;
		fp.m_nSpawnMs     = nowMs;
		fp.m_nLifeMs      = (uint32)CGeneral::GetRandomNumberInRange(2550, 3050);
		fp.m_nLastTrailMs = nowMs;
		fp.m_fPhaseSeed   = CGeneral::GetRandomNumberInRange(0.0f, 6.283f);

		CParticle::AddParticle(PARTICLE_GUNFLASH_NOANIM, worldStart, CVector(0.0f, 0.0f, 0.0f), nil, 0.35f);
	}

	if (bPlayAudio) {
#ifdef JET_ENGINE_SFX
		SampleManager.PlayJetFlareDispenseAudio();
#else
		DMAudio.PlayFrontEndSound(SOUND_FRONTEND_HIGHLIGHT_OPTION, 0);
#endif
	}
}

static bool
PlayerFlareControlsReady(CVehicle *v, const CAircraftSpec *spec)
{
	return v && spec && spec->bHasFlares && !CReplay::IsPlayingBack() &&
		!CPad::GetPad(0)->ArePlayerControlsDisabled() && CVehicle::IsAirborneAceCombatVehicle(v);
}

static uint32
PlayerFlareReloadMs(const CAircraftSpec &spec)
{
	const uint32 ms = spec.nFlareReloadMs > 0 ? spec.nFlareReloadMs : 30000u;
	return Max(1000u, ms);
}

static bool
PlayerFlareReady(const CFighterFlareDispenser *d, const CAircraftSpec &spec, uint32 now)
{
	if(!d)
		return true;
	const uint32 cooldown = spec.nFlareCooldownMs > 0 ? spec.nFlareCooldownMs : 2200u;
	if(d->m_nBurstPairsRemaining > 0 ||
	   (d->m_nLastTriggerMs != 0 && now >= d->m_nLastTriggerMs &&
	    now - d->m_nLastTriggerMs < Max(400u, cooldown)))
		return false;
	if(d->m_bReloading)
		return now >= d->m_nReloadStartMs && now - d->m_nReloadStartMs >= PlayerFlareReloadMs(spec);
	return d->m_nSalvosLeft > 0;
}

bool
CFighterFlares::CanTriggerPlayerSalvo(CVehicle *v, const CAircraftSpec *spec)
{
	return PlayerFlareControlsReady(v, spec) &&
		PlayerFlareReady(FindDispenser(v), *spec, CTimer::GetTimeInMilliseconds());
}

bool
CFighterFlares::TryTriggerPlayerSalvo(CVehicle *pVeh, const CAircraftSpec *spec)
{
	if(!PlayerFlareControlsReady(pVeh, spec))
		return false;
	const int32 maxSalvos = spec->nFlareSalvos > 0 ? spec->nFlareSalvos : 4;
	CFighterFlareDispenser *pDisp = GetOrAllocDispenser(pVeh, maxSalvos, PlayerFlareReloadMs(*spec));
	if(!pDisp)
		return false;
	const uint32 nowMs = CTimer::GetTimeInMilliseconds();
	if(!PlayerFlareReady(pDisp, *spec, nowMs)){
		if(!pDisp->m_bReloading && pDisp->m_nSalvosLeft <= 0){
			pDisp->m_bReloading = true;
			pDisp->m_nReloadStartMs = nowMs;
		}
		return false;
	}
	if(pDisp->m_bReloading){
		pDisp->m_bReloading = false;
		pDisp->m_nSalvosLeft = maxSalvos;
	}
	pDisp->m_nSalvosLeft = Min(pDisp->m_nSalvosLeft, maxSalvos);

	pDisp->m_nSalvosLeft--;
	pDisp->m_nLastTriggerMs = nowMs;
	EmitFlarePair(pVeh, true);
	pDisp->m_nBurstPairsRemaining = 3;
	pDisp->m_nNextPairMs = nowMs + 110;

	if (pDisp->m_nSalvosLeft <= 0) {
		pDisp->m_nSalvosLeft = 0;
		pDisp->m_bReloading = true;
		pDisp->m_nReloadStartMs = nowMs;
	}
	return true;
}

void
CFighterFlares::SpawnAiBurst(CVehicle *pAiVeh)
{
	EmitFlarePair(pAiVeh, false);
}

void
CFighterFlares::GetHudStatus(CVehicle *pVeh, int32 maxSalvos, uint32 reloadMs,
	int32 *pOutSalvos, bool *pOutReloading, float *pOutReloadProg)
{
	maxSalvos = Max(1, maxSalvos);
	reloadMs  = Max(1000u, reloadMs);
	int32 salvos = maxSalvos;
	bool reloading = false;
	float prog = 1.0f;

	CFighterFlareDispenser *pDisp = FindDispenser(pVeh);
	if (pDisp) {
		uint32 nowMs = CTimer::GetTimeInMilliseconds();
		if (pDisp->m_bReloading) {
			if (nowMs >= pDisp->m_nReloadStartMs && (nowMs - pDisp->m_nReloadStartMs) < reloadMs) {
				reloading = true;
				prog = Clamp((float)(nowMs - pDisp->m_nReloadStartMs) / (float)reloadMs, 0.0f, 1.0f);
				salvos = 0;
			} else if (nowMs >= pDisp->m_nReloadStartMs) {
				reloading = false;
				salvos = maxSalvos;
			}
		} else {
			salvos = Clamp(pDisp->m_nSalvosLeft, 0, maxSalvos);
		}
	}
	if (pOutSalvos)     *pOutSalvos     = salvos;
	if (pOutReloading)  *pOutReloading  = reloading;
	if (pOutReloadProg) *pOutReloadProg = prog;
}

void
CFighterFlares::Update(void)
{
	float dtSec = CTimer::GetTimeStepInSeconds();
	if (dtSec <= 0.0f)
		return;

	uint32 nowMs = CTimer::GetTimeInMilliseconds();
	CVehicle *pPlayerVeh = FindPlayerVehicle();

	for (int32 d = 0; d < MAX_FLARE_DISPENSERS; d++) {
		CFighterFlareDispenser &disp = aDispensers[d];
		if (!disp.m_pVeh)
			continue;
		if (!IsVehiclePointerValid(disp.m_pVeh) || disp.m_pVeh->GetStatus() == STATUS_WRECKED) {
			ResetFlareDispenserSlot(disp, nil, 4, 30000, 0);
			continue;
		}
		if (disp.m_bReloading && nowMs >= disp.m_nReloadStartMs &&
		    (nowMs - disp.m_nReloadStartMs) >= disp.m_nReloadMs) {
			disp.m_bReloading = false;
			disp.m_nSalvosLeft = disp.m_nMaxSalvos;
		}
		if (disp.m_nBurstPairsRemaining > 0) {
			if (disp.m_pVeh != pPlayerVeh) {
				disp.m_nBurstPairsRemaining = 0;
			} else if (nowMs >= disp.m_nNextPairMs) {
				EmitFlarePair(disp.m_pVeh, (disp.m_nBurstPairsRemaining == 2));
				disp.m_nBurstPairsRemaining--;
				disp.m_nNextPairMs = nowMs + 110;
			}
		}
	}

	for (int32 i = 0; i < MAX_ACTIVE_FLARES; i++) {
		CFighterFlarePellet &fp = aPellets[i];
		if (!fp.m_bActive)
			continue;

		uint32 ageMs = (nowMs >= fp.m_nSpawnMs) ? (nowMs - fp.m_nSpawnMs) : fp.m_nLifeMs;
		if (ageMs >= fp.m_nLifeMs) {
			SetFighterEntityRef(fp.m_pOwnerVeh, (CVehicle*)nil);
			fp.m_bActive = false;
			continue;
		}

		float u = (float)ageMs / (float)Max(1u, fp.m_nLifeMs);
		fp.m_prevPos = fp.m_pos;

		float dragDecay = expf(-dtSec * 2.15f);
		fp.m_vel.x *= dragDecay;
		fp.m_vel.y *= dragDecay;
		fp.m_vel.z = fp.m_vel.z * expf(-dtSec * 0.85f) - 11.2f * dtSec;

		float turb = Sin(fp.m_fPhaseSeed + (float)ageMs * 0.019f) * 3.2f * dtSec;
		fp.m_vel.x += turb;
		fp.m_vel.y -= turb * 0.7f;
		fp.m_pos += fp.m_vel * dtSec;

		CVector impact;
		CEntity *surface = nil;
		bool water = false;
		if(TraceAirStep(fp.m_prevPos, fp.m_pos, nil, true, false, impact, surface, water)){
			fp.m_pos = impact;
			if(water)
				CParticle::AddParticle(PARTICLE_BOAT_SPLASH, impact, CVector(0.0f, 0.0f, 0.14f), nil, 0.45f);
			else
				CParticle::AddParticle(PARTICLE_SPARK, impact, CVector(0.0f, 0.0f, 0.12f));
			SetFighterEntityRef(fp.m_pOwnerVeh, (CVehicle *)nil);
			fp.m_bActive = false;
			continue;
		}
		const bool bStepTrail = nowMs < fp.m_nLastTrailMs || nowMs - fp.m_nLastTrailMs >= 24u;
		if (bStepTrail) {
			CVector prevAnchor = (fp.m_nTrailCount >= 2) ? fp.m_trail[1] : fp.m_trail[0];
			int32 newCnt = Min(fp.m_nTrailCount + 1, FLARE_TRAIL_PTS);
			for (int32 t = newCnt - 1; t >= 2; t--)
				fp.m_trail[t] = fp.m_trail[t - 1];
			fp.m_trail[1] = fp.m_pos;
			fp.m_trail[0] = fp.m_pos;
			fp.m_nTrailCount = newCnt;
			fp.m_nLastTrailMs = nowMs;

			if (u < 0.55f) {
				RwRGBA mgoCol = { 238, 234, 226, (uint8)Clamp(185.0f * (1.0f - u * 0.9f), 40.0f, 200.0f) };
				CVector drift(CGeneral::GetRandomNumberInRange(-0.02f, 0.02f),
				              CGeneral::GetRandomNumberInRange(-0.02f, 0.02f),
				              CGeneral::GetRandomNumberInRange(0.01f, 0.04f));
				CParticle::AddParticlesAlongLine(PARTICLE_ROCKET_SMOKE, prevAnchor, fp.m_pos,
					drift, 0.90f + 0.55f * u, nil, 0.0f, mgoCol, 0, 0, 0, 1600);
			}
			if (u > 0.18f && u < 0.85f && ((CGeneral::GetRandomNumber() & 1) == 0)) {
				CParticle::AddParticle(PARTICLE_SPARK, fp.m_pos,
					CVector(CGeneral::GetRandomNumberInRange(-0.12f, 0.12f),
					        CGeneral::GetRandomNumberInRange(-0.12f, 0.12f),
					        CGeneral::GetRandomNumberInRange(-0.18f, 0.04f)));
			}
		} else {
			fp.m_trail[0] = fp.m_pos;
		}

		float flicker = 0.86f + 0.24f * (0.5f + 0.5f * Sin(fp.m_fPhaseSeed * 3.1f + (float)nowMs * 0.055f));
		uint8 cR, cG, cB, hR, hG, hB;
		float intensity = 1.0f;
		EvalFlareBlackbodyColor(u, flicker, cR, cG, cB, hR, hG, hB, intensity);

		uint32 corBase = (uint32)(uintptr)&aPellets[i] + 510;
		float coronaInt = Min(intensity, 1.28f);
		CCoronas::RegisterCorona(corBase, hR, hG, hB, (uint8)Clamp(205.0f * coronaInt, 0.0f, 255.0f),
			fp.m_pos, 1.15f * coronaInt, 1600.0f, CCoronas::TYPE_NORMAL, CCoronas::FLARE_NONE,
			CCoronas::REFLECTION_ON, CCoronas::LOSCHECK_OFF, CCoronas::STREAK_OFF, 0.0f);
		CCoronas::RegisterCorona(corBase + 1, cR, cG, cB, (uint8)Clamp(250.0f * coronaInt, 0.0f, 255.0f),
			fp.m_pos, 0.48f * coronaInt, 1600.0f, CCoronas::TYPE_NORMAL, CCoronas::FLARE_NONE,
			CCoronas::REFLECTION_OFF, CCoronas::LOSCHECK_OFF, CCoronas::STREAK_OFF, 0.0f);

		if (u < 0.20f) {
			float pwr = (1.0f - u / 0.20f);
			CPointLights::AddLight(CPointLights::LIGHT_POINT, fp.m_pos, CVector(0.0f, 0.0f, 0.0f),
				16.0f * pwr, 1.0f * pwr, 0.82f * pwr, 0.42f * pwr, CPointLights::FOG_NONE, false);
		}
	}
}

static void
EmitFlareStarSpike(const CVector &center, const CVector &longAxis, const CVector &shortAxis,
                   float halfLen, float halfThick, uint8 r, uint8 g, uint8 b, uint8 a)
{
	if (a < 4)
		return;
	RwImVertexIndex *pIdx = nil;
	RwIm3DVertex *pVert = nil;
	RenderBuffer::StartStoring(6, 4, &pIdx, &pVert);
	SetExhaustVertex(&pVert[0], center + longAxis * halfLen,   r, g, b, 0);
	SetExhaustVertex(&pVert[1], center + shortAxis * halfThick, r, g, b, a);
	SetExhaustVertex(&pVert[2], center - longAxis * halfLen,   r, g, b, 0);
	SetExhaustVertex(&pVert[3], center - shortAxis * halfThick, r, g, b, a);
	pIdx[0] = 0; pIdx[1] = 1; pIdx[2] = 3;
	pIdx[3] = 3; pIdx[4] = 1; pIdx[5] = 2;
	RenderBuffer::StopStoring();
}

void
CFighterFlares::Render(void)
{
	bool bAny = false;
	for (int32 i = 0; i < MAX_ACTIVE_FLARES; i++) {
		if (aPellets[i].m_bActive) { bAny = true; break; }
	}
	if (!bAny)
		return;

	void *prevZWrite = nil, *prevZTest = nil, *prevVtxAlpha = nil;
	void *prevFogEnable = nil, *prevFogColor = nil, *prevSrcBlend = nil;
	void *prevDestBlend = nil, *prevTexRaster = nil, *prevCullMode = nil;
	RwRenderStateGet(rwRENDERSTATEZWRITEENABLE, &prevZWrite);
	RwRenderStateGet(rwRENDERSTATEZTESTENABLE, &prevZTest);
	RwRenderStateGet(rwRENDERSTATEVERTEXALPHAENABLE, &prevVtxAlpha);
	RwRenderStateGet(rwRENDERSTATEFOGENABLE, &prevFogEnable);
	RwRenderStateGet(rwRENDERSTATEFOGCOLOR, &prevFogColor);
	RwRenderStateGet(rwRENDERSTATESRCBLEND, &prevSrcBlend);
	RwRenderStateGet(rwRENDERSTATEDESTBLEND, &prevDestBlend);
	RwRenderStateGet(rwRENDERSTATETEXTURERASTER, &prevTexRaster);
	RwRenderStateGet(rwRENDERSTATECULLMODE, &prevCullMode);

	RwRenderStateSet(rwRENDERSTATEZWRITEENABLE, (void*)FALSE);
	RwRenderStateSet(rwRENDERSTATEZTESTENABLE, (void*)TRUE);
	RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, (void*)TRUE);
	RwRenderStateSet(rwRENDERSTATEFOGENABLE, (void*)TRUE);
	RwRenderStateSet(rwRENDERSTATEFOGCOLOR, (void*)(uintptr)RWRGBALONG(0, 0, 0, 255));
	RwRenderStateSet(rwRENDERSTATESRCBLEND, (void*)rwBLENDSRCALPHA);
	RwRenderStateSet(rwRENDERSTATEDESTBLEND, (void*)rwBLENDONE);
	RwRenderStateSet(rwRENDERSTATETEXTURERASTER, nil);
	RwRenderStateSet(rwRENDERSTATECULLMODE, (void*)rwCULLMODECULLNONE);

	RenderBuffer::ClearRenderBuffer();

	uint32 nowMs = CTimer::GetTimeInMilliseconds();
	CVector camPos   = TheCamera.GetPosition();
	CVector camRight = TheCamera.GetRight();
	CVector camUp    = TheCamera.GetUp();

	for (int32 i = 0; i < MAX_ACTIVE_FLARES; i++) {
		const CFighterFlarePellet &fp = aPellets[i];
		if (!fp.m_bActive)
			continue;

		float u = Clamp((float)(nowMs - fp.m_nSpawnMs) / (float)Max(1u, fp.m_nLifeMs), 0.0f, 1.0f);
		float flicker = 0.88f + 0.22f * (0.5f + 0.5f * Sin(fp.m_fPhaseSeed + (float)nowMs * 0.06f));
		uint8 cR, cG, cB, hR, hG, hB;
		float intensity = 1.0f;
		EvalFlareBlackbodyColor(u, flicker, cR, cG, cB, hR, hG, hB, intensity);

		float camDist = (fp.m_pos - camPos).Magnitude();
		float distScale = Clamp(1.0f + camDist * 0.0014f, 1.0f, 1.85f);
		float visInt = Min(intensity, 1.25f);

		float rotAng = fp.m_fPhaseSeed * 0.5f + (float)nowMs * 0.0012f;
		float cs = Cos(rotAng), sn = Sin(rotAng);
		CVector axA = camRight * cs + camUp * sn;
		CVector axB = -camRight * sn + camUp * cs;
		float spikeLen = (0.26f * visInt) * distScale;
		float spikeW   = (0.022f * visInt) * distScale;
		uint8 spikeAlpha = (uint8)Clamp(140.0f * visInt, 0.0f, 195.0f);
		EmitFlareStarSpike(fp.m_pos, axA, axB, spikeLen, spikeW, cR, cG, cB, spikeAlpha);
		EmitFlareStarSpike(fp.m_pos, axB, axA, spikeLen * 0.80f, spikeW * 0.85f, hR, hG, hB, (uint8)(spikeAlpha * 0.80f));

		if (fp.m_nTrailCount >= 2) {
			int32 nPts = fp.m_nTrailCount;
			RwImVertexIndex *pIdx = nil;
			RwIm3DVertex *pVert = nil;
			RenderBuffer::StartStoring((nPts - 1) * 6, nPts * 2, &pIdx, &pVert);
			for (int32 k = 0; k < nPts; k++) {
				float frac = 1.0f - (float)k / (float)(nPts - 1);
				CVector segDir = (k + 1 < nPts) ? (fp.m_trail[k] - fp.m_trail[k + 1]) : (fp.m_trail[k - 1] - fp.m_trail[k]);
				CVector toCam = camPos - fp.m_trail[k];
				CVector side = CrossProduct(segDir, toCam);
				if (side.MagnitudeSqr() > 0.0001f)
					side.Normalise();
				else
					side = camRight;

				float halfW = (0.14f * frac * visInt + 0.018f) * distScale;
				uint8 r = (uint8)(hR * frac + cR * (1.0f - frac) * 0.5f);
				uint8 g = (uint8)(hG * frac * frac);
				uint8 b = (uint8)(cB * frac * frac * 0.6f);
				uint8 a = (uint8)Clamp(215.0f * frac * frac * Min(intensity, 1.2f), 0.0f, 255.0f);
				SetExhaustVertex(&pVert[k * 2 + 0], fp.m_trail[k] - side * halfW, r, g, b, a);
				SetExhaustVertex(&pVert[k * 2 + 1], fp.m_trail[k] + side * halfW, r, g, b, a);
			}
			for (int32 k = 0; k < nPts - 1; k++) {
				int32 v0 = k * 2;
				pIdx[k * 6 + 0] = v0;     pIdx[k * 6 + 1] = v0 + 1; pIdx[k * 6 + 2] = v0 + 2;
				pIdx[k * 6 + 3] = v0 + 1; pIdx[k * 6 + 4] = v0 + 3; pIdx[k * 6 + 5] = v0 + 2;
			}
			RenderBuffer::StopStoring();
		}
	}

	RenderBuffer::RenderStuffInBuffer();

	RwRenderStateSet(rwRENDERSTATECULLMODE, prevCullMode);
	RwRenderStateSet(rwRENDERSTATETEXTURERASTER, prevTexRaster);
	RwRenderStateSet(rwRENDERSTATEDESTBLEND, prevDestBlend);
	RwRenderStateSet(rwRENDERSTATESRCBLEND, prevSrcBlend);
	RwRenderStateSet(rwRENDERSTATEFOGCOLOR, prevFogColor);
	RwRenderStateSet(rwRENDERSTATEFOGENABLE, prevFogEnable);
	RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, prevVtxAlpha);
	RwRenderStateSet(rwRENDERSTATEZTESTENABLE, prevZTest);
	RwRenderStateSet(rwRENDERSTATEZWRITEENABLE, prevZWrite);
}

#ifdef GTA_REPLAY
static int32 s_aFlareDispenserReplayVehRefs[MAX_FLARE_DISPENSERS];
static int32 s_aFlarePelletReplayVehRefs[MAX_ACTIVE_FLARES];
static bool  s_bFlaresReplayBackupValid = false;

void
CFighterFlares::SaveForReplay(void)
{
	for(int32 i = 0; i < MAX_FLARE_DISPENSERS; i++)
		s_aFlareDispenserReplayVehRefs[i] = GetSafeReplayVehRef(aDispensers[i].m_pVeh);
	for(int32 i = 0; i < MAX_ACTIVE_FLARES; i++)
		s_aFlarePelletReplayVehRefs[i] = GetSafeReplayVehRef(aPellets[i].m_pOwnerVeh);
	s_bFlaresReplayBackupValid = true;
}

void
CFighterFlares::RestoreAfterReplay(void)
{
	if(!s_bFlaresReplayBackupValid)
		return;
	s_bFlaresReplayBackupValid = false;
	for(int32 i = 0; i < MAX_FLARE_DISPENSERS; i++)
		RebindReplayVehRef(aDispensers[i].m_pVeh, s_aFlareDispenserReplayVehRefs[i]);
	for(int32 i = 0; i < MAX_ACTIVE_FLARES; i++)
		RebindReplayVehRef(aPellets[i].m_pOwnerVeh, s_aFlarePelletReplayVehRefs[i]);
}
#endif

#ifdef ACE_COMBAT_MISSILE_FCS
static bool
LiveFlareIR(const CFighterFlarePellet &fp, CVehicle *owner, uint32 now)
{
	const uint32 age = now - fp.m_nSpawnMs;
	return fp.m_bActive && fp.m_pOwnerVeh == owner && owner &&
		age >= 60u && age < 1650u && age < fp.m_nLifeMs;
}

const CFighterFlarePellet *
CFighterFlares::TrackedPellet(const CFighterMissile &m)
{
	if(!m.m_bHoming || !m.m_bDecoyed || m.m_nDecoySlot < 0 || m.m_nDecoySlot >= MAX_ACTIVE_FLARES ||
	   !m.m_pDecoyOwnerVeh || !IsVehiclePointerValid(m.m_pDecoyOwnerVeh) ||
	   m.m_pDecoyOwnerVeh->GetStatus() == STATUS_WRECKED)
		return nil;
	const CFighterFlarePellet &fp = aPellets[m.m_nDecoySlot];
	if(m.m_nDecoyGeneration == 0u || fp.m_nGeneration != m.m_nDecoyGeneration ||
	   !LiveFlareIR(fp, m.m_pDecoyOwnerVeh, CTimer::GetTimeInMilliseconds()))
		return nil;
	return &fp;
}

bool
CFighterFlares::TrySeduceMissile(CFighterMissile &m, float targetAfterburner01)
{
	CVehicle *target = m.m_pTarget;
	if(!m.m_bHoming || m.m_bDecoyed || !target || !IsVehiclePointerValid(target) ||
	   target->GetStatus() == STATUS_WRECKED)
		return false;
	const uint32 now = CTimer::GetTimeInMilliseconds();
	const float cosFov = Cos(DEGTORAD(Max(m.m_fSeekerFovDeg, 25.0f)));
	float bestScore = 0.0f;
	int32 best = -1;
	for(int32 i = 0; i < MAX_ACTIVE_FLARES; ++i){
		const CFighterFlarePellet &fp = aPellets[i];
		if(!LiveFlareIR(fp, target, now))
			continue;
		const CVector offset = fp.m_pos - m.m_pos;
		const float d2 = offset.MagnitudeSqr();
		if(d2 < 1.0f || d2 > SQR(950.0f))
			continue;
		const float align = DotProduct(m.m_fwd, offset) / Sqrt(d2);
		if(align < cosFov)
			continue;
		const uint32 age = now - fp.m_nSpawnMs;
		const float ir = age < 950u ? 1.0f : 1.0f - (float)(age - 950u) / 700.0f;
		const float score = ir * (0.45f + 0.55f * align);
		if(score > bestScore){
			bestScore = score;
			best = i;
		}
	}
	if(best < 0 || bestScore <= 0.15f)
		return false;
	const float penalty = 1.0f - 0.38f * Clamp(targetAfterburner01, 0.0f, 1.0f);
	const float bonus = 1.0f + 0.35f * Clamp(m.m_fSmoothLatG / 4.5f, 0.0f, 1.0f);
	const float chance = Clamp(bestScore * 0.52f * penalty * bonus, 0.08f, 0.92f);
	if(CGeneral::GetRandomNumberInRange(0.0f, 1.0f) >= chance)
		return false;
	const CFighterFlarePellet &fp = aPellets[best];
	SetFighterEntityRef(m.m_pDecoyOwnerVeh, target);
	SetFighterEntityRef(m.m_pTarget, (CVehicle *)nil);
	m.m_nDecoySlot = best;
	m.m_nDecoyGeneration = fp.m_nGeneration;
	m.m_vecDecoyPos = fp.m_pos;
	m.m_fMinDistToTarget = (fp.m_pos - m.m_pos).Magnitude();
	m.m_bDecoyed = true;
	m.m_bAiFlareFollowup = false;
	return true;
}

bool
CFighterFlares::UpdateTrackedDecoy(CFighterMissile &m)
{
	const CFighterFlarePellet *fp = TrackedPellet(m);
	if(!fp)
		return false;
	const CVector offset = fp->m_pos - m.m_pos;
	const float d = offset.Magnitude();
	if(d > 950.0f)
		return false;
	if(d > 0.001f){
		const float forward = DotProduct(m.m_fwd, offset) / d;
		if(forward < Cos(DEGTORAD(Max(m.m_fSeekerFovDeg, 25.0f))))
			return false;
		if(m.m_fMinDistToTarget < ACE_MISSILE_OVERSHOOT_ARM &&
		   (forward < 0.0f || d > m.m_fMinDistToTarget + ACE_MISSILE_OVERSHOOT_DELTA))
			return false;
	}
	m.m_fMinDistToTarget = Min(m.m_fMinDistToTarget, d);
	m.m_vecDecoyPos = fp->m_pos;
	return true;
}

bool
CFighterFlares::TestMissileSegmentNearFlare(const CFighterMissile &m, CVector &outHit)
{
	const CFighterFlarePellet *fp = TrackedPellet(m);
	float t;
	if(!fp || !SweptAirFuse(m.m_prevPos, m.m_pos, fp->m_prevPos, fp->m_pos, 6.5f, t))
		return false;
	const CVector p = fp->m_prevPos + (fp->m_pos - fp->m_prevPos) * t;
	const CVector start = AirStepStart(m.m_pDecoyOwnerVeh);
	const CVector end = m.m_pDecoyOwnerVeh->GetPosition();
	if((p - (start + (end - start) * t)).MagnitudeSqr() <= SQR(14.0f) ||
	   (p - end).MagnitudeSqr() <= SQR(14.0f))
		return false;
	outHit = p;
	return true;
}
#endif

struct CFighterRwrState
{
	CVehicle *m_pLockAttackerPending;
	float     m_fPendingLockProg;
	uint32    m_nPendingLockFrame;
	eFighterRwrLevel m_eLevel;
	CVector   m_vecThreatPos;
	float     m_fDist;
	float     m_fUrgency01;
	int32     m_nIncomingCount;
	bool      m_bPendingLockVoice;
	bool      m_bPendingMissileVoice;
	uint32    m_nLastLockVoiceMs;
	uint32    m_nLastMissileVoiceMs;
	uint32    m_nLastKnownLaunchMs;
	float     m_fBlinkElapsedMs;
	float     m_fBlinkHalfMs;
	int32     m_nBlinkOwnerRef;
	uint32    m_nBlinkFrame;
};

static CFighterRwrState s_rwrState;

void
CFighterRWR::Init(void)
{
	s_rwrState.m_pLockAttackerPending = nil;
	Reset();
}

void
CFighterRWR::Reset(void)
{
	SetFighterEntityRef(s_rwrState.m_pLockAttackerPending, (CVehicle*)nil);
	s_rwrState.m_fPendingLockProg     = 0.0f;
	s_rwrState.m_nPendingLockFrame    = 0;
	s_rwrState.m_eLevel               = FIGHTER_RWR_NONE;
	s_rwrState.m_vecThreatPos         = CVector(0.0f, 0.0f, 0.0f);
	s_rwrState.m_fDist                = 0.0f;
	s_rwrState.m_fUrgency01           = 0.0f;
	s_rwrState.m_nIncomingCount       = 0;
	s_rwrState.m_bPendingLockVoice    = false;
	s_rwrState.m_bPendingMissileVoice = false;
	s_rwrState.m_nLastLockVoiceMs     = 0;
	s_rwrState.m_nLastMissileVoiceMs  = 0;
	s_rwrState.m_nLastKnownLaunchMs   = 0;
	s_rwrState.m_fBlinkElapsedMs      = 0.0f;
	s_rwrState.m_fBlinkHalfMs         = 280.0f;
	s_rwrState.m_nBlinkOwnerRef       = -1;
	s_rwrState.m_nBlinkFrame          = 0;
}

void
CFighterRWR::NotifyEnemyRadarLock(CVehicle *pAttacker, float lockProgress01)
{
	CVehicle *pPlayerVeh = FindPlayerVehicle();
	if (!pPlayerVeh || !pAttacker || !IsVehiclePointerValid(pAttacker))
		return;
	const CAircraftSpec *pSpec = CVehicle::GetAircraftSpec(pPlayerVeh);
	if (!pSpec || !pSpec->bHasRwr)
		return;
	uint32 curFrame = CTimer::GetFrameCounter();
	CVector plyPos = pPlayerVeh->GetPosition();
	float newDistSq = (pAttacker->GetPosition() - plyPos).MagnitudeSqr();
	if (s_rwrState.m_nPendingLockFrame == curFrame && s_rwrState.m_pLockAttackerPending &&
	    IsVehiclePointerValid(s_rwrState.m_pLockAttackerPending)) {
		float curDistSq = (s_rwrState.m_pLockAttackerPending->GetPosition() - plyPos).MagnitudeSqr();
		if (newDistSq >= curDistSq)
			return;
	}
	SetFighterEntityRef(s_rwrState.m_pLockAttackerPending, pAttacker);
	s_rwrState.m_fPendingLockProg  = Clamp(lockProgress01, 0.0f, 1.0f);
	s_rwrState.m_nPendingLockFrame = curFrame;
}

static void
AdvanceRwrBlink(CFighterRwrState &s, eFighterRwrLevel previous, int32 owner, uint32 frame)
{
	const float halfMs = s.m_eLevel == FIGHTER_RWR_MISSILE ?
		150.0f - 75.0f * Clamp(s.m_fUrgency01, 0.0f, 1.0f) : 280.0f;
	if(s.m_eLevel == FIGHTER_RWR_NONE || s.m_eLevel != previous || s.m_nBlinkOwnerRef != owner){
		s.m_fBlinkElapsedMs = 0.0f;
	}else{
		if(s.m_fBlinkHalfMs > 0.0f && halfMs != s.m_fBlinkHalfMs)
			s.m_fBlinkElapsedMs *= halfMs / s.m_fBlinkHalfMs;
		if(s.m_nBlinkFrame != frame)
			s.m_fBlinkElapsedMs += CTimer::GetGameFrameMs();
		if(s.m_fBlinkElapsedMs >= 2.0f * halfMs)
			s.m_fBlinkElapsedMs -= 2.0f * halfMs;
	}
	s.m_fBlinkHalfMs = halfMs;
	s.m_nBlinkOwnerRef = owner;
	s.m_nBlinkFrame = frame;
}

bool
CFighterRWR::IsHudBlinkOn(void)
{
	return s_rwrState.m_fBlinkElapsedMs < s_rwrState.m_fBlinkHalfMs;
}

void
CFighterRWR::Update(void)
{
	CVehicle *pPlayerVeh = FindPlayerVehicle();
	bool bRwrEnabled = false;
	if (pPlayerVeh && IsVehiclePointerValid(pPlayerVeh)) {
		const CAircraftSpec *pSpec = CVehicle::GetAircraftSpec(pPlayerVeh);
		bRwrEnabled = (pSpec && pSpec->bHasRwr && CVehicle::IsFixedWingAircraft(pPlayerVeh));
	}

	if (!bRwrEnabled) {
		Reset();
		return;
	}

	uint32 nowMs = CTimer::GetTimeInMilliseconds();
	uint32 curFrame = CTimer::GetFrameCounter();
	CVector plyPos = pPlayerVeh->GetPosition();
	eFighterRwrLevel prevLevel = s_rwrState.m_eLevel;

	int32 incomingCount = 0;
	float minDistSq = 1e14f;
	CVector bestMissilePos(0.0f, 0.0f, 0.0f);
	uint32 newestLaunchMs = 0;

#ifdef ACE_COMBAT_MISSILE_FCS
	for (int32 i = 0; i < MAX_FIGHTER_MISSILES; i++) {
		const CFighterMissile &m = CFighterMissiles::aMissiles[i];
		if (!m.m_bActive || !m.m_bHoming || m.m_bDecoyed || m.m_pTarget != pPlayerVeh)
			continue;
		incomingCount++;
		float dSq = (m.m_pos - plyPos).MagnitudeSqr();
		if (dSq < minDistSq) {
			minDistSq = dSq;
			bestMissilePos = m.m_pos;
		}
		if (m.m_nLaunchTimeMs > newestLaunchMs)
			newestLaunchMs = m.m_nLaunchTimeMs;
	}
#endif

	if (incomingCount > 0) {
		float dist = Sqrt(minDistSq);
		s_rwrState.m_eLevel = FIGHTER_RWR_MISSILE;
		s_rwrState.m_vecThreatPos = bestMissilePos;
		s_rwrState.m_fDist = dist;
		s_rwrState.m_fUrgency01 = 1.0f - Clamp((dist - 120.0f) / 620.0f, 0.0f, 1.0f);
		s_rwrState.m_nIncomingCount = incomingCount;

		bool bNewThreat = (prevLevel != FIGHTER_RWR_MISSILE) || (newestLaunchMs > s_rwrState.m_nLastKnownLaunchMs);
		if (bNewThreat && (s_rwrState.m_nLastMissileVoiceMs == 0 || nowMs - s_rwrState.m_nLastMissileVoiceMs > 3800)) {
			s_rwrState.m_bPendingMissileVoice = true;
			s_rwrState.m_nLastMissileVoiceMs = nowMs;
		}
		if (newestLaunchMs > s_rwrState.m_nLastKnownLaunchMs)
			s_rwrState.m_nLastKnownLaunchMs = newestLaunchMs;
	} else if (s_rwrState.m_pLockAttackerPending &&
	           IsVehiclePointerValid(s_rwrState.m_pLockAttackerPending) &&
	           s_rwrState.m_nPendingLockFrame + 1 >= curFrame) {
		CVector atkPos = s_rwrState.m_pLockAttackerPending->GetPosition();
		s_rwrState.m_eLevel = FIGHTER_RWR_LOCKED;
		s_rwrState.m_vecThreatPos = atkPos;
		s_rwrState.m_fDist = (atkPos - plyPos).Magnitude();
		s_rwrState.m_fUrgency01 = s_rwrState.m_fPendingLockProg;
		s_rwrState.m_nIncomingCount = 0;

		if (prevLevel == FIGHTER_RWR_NONE &&
		    (s_rwrState.m_nLastLockVoiceMs == 0 || nowMs - s_rwrState.m_nLastLockVoiceMs > 5500)) {
			s_rwrState.m_bPendingLockVoice = true;
			s_rwrState.m_nLastLockVoiceMs = nowMs;
		}
	} else {
		s_rwrState.m_eLevel = FIGHTER_RWR_NONE;
		s_rwrState.m_fDist = 0.0f;
		s_rwrState.m_fUrgency01 = 0.0f;
		s_rwrState.m_nIncomingCount = 0;
	}

	AdvanceRwrBlink(s_rwrState, prevLevel, CPools::GetVehicleRef(pPlayerVeh), curFrame);

	SetFighterEntityRef(s_rwrState.m_pLockAttackerPending, (CVehicle*)nil);
	s_rwrState.m_fPendingLockProg = 0.0f;
}

eFighterRwrLevel
CFighterRWR::GetHudThreat(CVehicle *pPlayerVeh, CVector *pOutThreatPos,
                          float *pOutDist, float *pOutUrgency01, int32 *pOutIncomingCount)
{
	if (!pPlayerVeh || pPlayerVeh != FindPlayerVehicle() || s_rwrState.m_eLevel == FIGHTER_RWR_NONE)
		return FIGHTER_RWR_NONE;
	const CAircraftSpec *pSpec = CVehicle::GetAircraftSpec(pPlayerVeh);
	if (!pSpec || !pSpec->bHasRwr)
		return FIGHTER_RWR_NONE;
	if (pOutThreatPos)     *pOutThreatPos     = s_rwrState.m_vecThreatPos;
	if (pOutDist)          *pOutDist          = s_rwrState.m_fDist;
	if (pOutUrgency01)     *pOutUrgency01     = s_rwrState.m_fUrgency01;
	if (pOutIncomingCount) *pOutIncomingCount = s_rwrState.m_nIncomingCount;
	return s_rwrState.m_eLevel;
}

void
CFighterRWR::ConsumeAudioTriggers(int32 *pOutLevel, float *pOutUrgency01,
                                  bool *pOutVoiceLock, bool *pOutVoiceMissile)
{
	CVehicle *pPlayerVeh = FindPlayerVehicle();
	bool bRwrEnabled = false;
	if (pPlayerVeh && IsVehiclePointerValid(pPlayerVeh)) {
		const CAircraftSpec *pSpec = CVehicle::GetAircraftSpec(pPlayerVeh);
		bRwrEnabled = (pSpec && pSpec->bHasRwr && CVehicle::IsFixedWingAircraft(pPlayerVeh));
	}
	if (!bRwrEnabled) {
		if (pOutLevel)        *pOutLevel = 0;
		if (pOutUrgency01)    *pOutUrgency01 = 0.0f;
		if (pOutVoiceLock)    *pOutVoiceLock = false;
		if (pOutVoiceMissile) *pOutVoiceMissile = false;
		s_rwrState.m_bPendingLockVoice = false;
		s_rwrState.m_bPendingMissileVoice = false;
		return;
	}
	if (pOutLevel)        *pOutLevel = (int32)s_rwrState.m_eLevel;
	if (pOutUrgency01)    *pOutUrgency01 = s_rwrState.m_fUrgency01;
	if (pOutVoiceLock)    *pOutVoiceLock = s_rwrState.m_bPendingLockVoice;
	if (pOutVoiceMissile) *pOutVoiceMissile = s_rwrState.m_bPendingMissileVoice;
	s_rwrState.m_bPendingLockVoice = false;
	s_rwrState.m_bPendingMissileVoice = false;
}
#endif

CFighterVulcanTracer CFighterVulcanTracers::aTracers[MAX_VULCAN_TRACERS];
CFighterGunState     CFighterVulcanTracers::aGunStates[MAX_FIGHTER_GUN_SLOTS];

static void
ResetGunSlot(CFighterGunState &slot, CVehicle *pVeh, int32 maxAmmo, uint32 reloadMs, uint32 curFrame)
{
	if(slot.m_pVeh != pVeh){
		if(slot.m_pVeh)
			slot.m_pVeh->CleanUpOldReference((CEntity**)&slot.m_pVeh);
		slot.m_pVeh = pVeh;
		if(slot.m_pVeh)
			slot.m_pVeh->RegisterReference((CEntity**)&slot.m_pVeh);
	}
	slot.m_nMaxAmmo = Max(1, maxAmmo);
	slot.m_nReloadMs = Max(500u, reloadMs);
	slot.m_nAmmo = slot.m_nMaxAmmo;
	slot.m_bReloading = false;
	slot.m_nReloadStartMs = 0;
	slot.m_bFiringNow = false;
	slot.m_nLastAccessFrame = curFrame;
}

CFighterGunState *
CFighterVulcanTracers::FindGunSlot(const CVehicle *pVeh)
{
	if(!pVeh)
		return nil;
	for(int32 i = 0; i < MAX_FIGHTER_GUN_SLOTS; i++){
		if(aGunStates[i].m_pVeh == pVeh)
			return &aGunStates[i];
	}
	return nil;
}

CFighterGunState *
CFighterVulcanTracers::GetOrAllocGunSlot(CVehicle *pVeh, int32 maxAmmo, uint32 reloadMs)
{
	if(!pVeh)
		return nil;
	uint32 curFrame = CTimer::GetFrameCounter();
	CVehicle *pPlayerVeh = FindPlayerVehicle();
	int32 emptyIdx = -1;
	int32 oldestIdx = -1;
	uint32 oldestFrame = 0xFFFFFFFF;

	for(int32 i = 0; i < MAX_FIGHTER_GUN_SLOTS; i++){
		CFighterGunState &s = aGunStates[i];
		if(s.m_pVeh && s.m_pVeh != pVeh){
			if(!IsVehiclePointerValid(s.m_pVeh) || s.m_pVeh->GetStatus() == STATUS_WRECKED)
				ResetGunSlot(s, nil, 500, 6000, 0);
		}
		if(s.m_pVeh == pVeh){
			if(maxAmmo > 0)  s.m_nMaxAmmo  = maxAmmo;
			if(reloadMs > 0) s.m_nReloadMs = Max(500u, reloadMs);
			s.m_nLastAccessFrame = curFrame;
			return &s;
		}
		if(s.m_pVeh == nil){
			if(emptyIdx < 0)
				emptyIdx = i;
		}else if(s.m_pVeh != pPlayerVeh && s.m_nLastAccessFrame < oldestFrame){
			oldestFrame = s.m_nLastAccessFrame;
			oldestIdx = i;
		}
	}

	int32 fallbackIdx = (aGunStates[0].m_pVeh == pPlayerVeh && MAX_FIGHTER_GUN_SLOTS > 1) ? 1 : 0;
	int32 idx = (emptyIdx >= 0) ? emptyIdx : ((oldestIdx >= 0) ? oldestIdx : fallbackIdx);
	ResetGunSlot(aGunStates[idx], pVeh, maxAmmo, reloadMs, curFrame);
	return &aGunStates[idx];
}

void
CFighterVulcanTracers::Init(void)
{
	memset(aTracers, 0, sizeof(aTracers));
	for(int32 i = 0; i < MAX_FIGHTER_GUN_SLOTS; i++)
		ResetGunSlot(aGunStates[i], nil, 500, 6000, 0);
}

void
CFighterVulcanTracers::Shutdown(void)
{
	Init();
}

bool
CFighterVulcanTracers::SyncAndConsumeRound(CVehicle *pVeh, int32 maxAmmo, uint32 reloadMs, bool wantConsume)
{
	if(!pVeh)
		return false;
	maxAmmo  = Max(1, maxAmmo);
	reloadMs = Max(500u, reloadMs);

	CFighterGunState *pSlot = GetOrAllocGunSlot(pVeh, maxAmmo, reloadMs);
	if(!pSlot)
		return false;

	uint32 nowMs = CTimer::GetTimeInMilliseconds();
	if(pSlot->m_bReloading){
		if(nowMs < pSlot->m_nReloadStartMs || (nowMs - pSlot->m_nReloadStartMs) >= reloadMs){
			pSlot->m_bReloading = false;
			pSlot->m_nAmmo = maxAmmo;
		}else{
			return false;
		}
	}
	pSlot->m_nAmmo = Min(pSlot->m_nAmmo, maxAmmo);

	if(!wantConsume)
		return (pSlot->m_nAmmo > 0);
	if(pSlot->m_nAmmo <= 0){
		pSlot->m_bReloading = true;
		pSlot->m_nReloadStartMs = nowMs;
		return false;
	}

	pSlot->m_nAmmo--;
	if(pSlot->m_nAmmo <= 0){
		pSlot->m_nAmmo = 0;
		pSlot->m_bReloading = true;
		pSlot->m_nReloadStartMs = nowMs;
	}
	return true;
}

bool
CFighterVulcanTracers::TriggerManualReload(CVehicle *pVeh, int32 maxAmmo, uint32 reloadMs)
{
	if(!pVeh)
		return false;
	maxAmmo  = Max(1, maxAmmo);
	reloadMs = Max(500u, reloadMs);

	CFighterGunState *pSlot = GetOrAllocGunSlot(pVeh, maxAmmo, reloadMs);
	if(!pSlot)
		return false;

	uint32 nowMs = CTimer::GetTimeInMilliseconds();
	if(pSlot->m_bReloading){
		if((uint32)(nowMs - pSlot->m_nReloadStartMs) >= reloadMs){
			pSlot->m_bReloading = false;
			pSlot->m_nAmmo = maxAmmo;
		}else{
			return false;
		}
	}
	pSlot->m_nAmmo = Min(pSlot->m_nAmmo, maxAmmo);
	if(pSlot->m_nAmmo >= maxAmmo)
		return false;

	pSlot->m_bReloading = true;
	pSlot->m_nReloadStartMs = nowMs;
	pSlot->m_nAmmo = 0;
	pSlot->m_bFiringNow = false;
	return true;
}

void
CFighterVulcanTracers::SetFiringActive(CVehicle *pVeh, bool active)
{
	CFighterGunState *pSlot = FindGunSlot(pVeh);
	if(!pSlot && active)
		pSlot = GetOrAllocGunSlot(pVeh, 500, 15000);
	if(pSlot){
		pSlot->m_bFiringNow = active;
		pSlot->m_nLastAccessFrame = CTimer::GetFrameCounter();
	}
}

bool
CFighterVulcanTracers::IsFiringActive(const CVehicle *pVeh)
{
	const CFighterGunState *pSlot = FindGunSlot(pVeh);
	return (pSlot != nil && pSlot->m_bFiringNow);
}

void
CFighterVulcanTracers::GetGunHudStatus(CVehicle *pVeh, int32 maxAmmo, uint32 reloadMs,
	int32 *pOutAmmo, bool *pOutReloading, float *pOutReloadProg)
{
	maxAmmo  = Max(1, maxAmmo);
	reloadMs = Max(500u, reloadMs);

	int32 ammo = maxAmmo;
	bool reloading = false;
	float prog = 1.0f;

	CFighterGunState *pSlot = FindGunSlot(pVeh);
	if(pSlot){
		uint32 nowMs = CTimer::GetTimeInMilliseconds();
		if(pSlot->m_bReloading){
			if(nowMs >= pSlot->m_nReloadStartMs && (nowMs - pSlot->m_nReloadStartMs) < reloadMs){
				reloading = true;
				prog = Clamp((float)(nowMs - pSlot->m_nReloadStartMs) / (float)reloadMs, 0.0f, 1.0f);
				ammo = 0;
			}else{
				reloading = false;
				prog = 1.0f;
				ammo = maxAmmo;
			}
		}else{
			ammo = Clamp(pSlot->m_nAmmo, 0, maxAmmo);
		}
	}
	if(pOutAmmo)       *pOutAmmo      = ammo;
	if(pOutReloading)  *pOutReloading = reloading;
	if(pOutReloadProg) *pOutReloadProg = prog;
}

void
CFighterVulcanTracers::GetGunSaveState(int32 *pOutVehRef, int32 *pOutAmmo, bool *pOutReloading, uint32 *pOutElapsedReloadMs)
{
	CFighterGunState *pSaveSlot = FindGunSlot(FindPlayerVehicle());
	if(!pSaveSlot){
		uint32 bestFrame = 0;
		for(int32 i = 0; i < MAX_FIGHTER_GUN_SLOTS; i++){
			if(aGunStates[i].m_pVeh && aGunStates[i].m_nLastAccessFrame >= bestFrame){
				bestFrame = aGunStates[i].m_nLastAccessFrame;
				pSaveSlot = &aGunStates[i];
			}
		}
	}

	int32 vehRef = -1;
	int32 ammo = 500;
	bool reloading = false;
	uint32 elapsedMs = 0;
	if(pSaveSlot){
		if(pSaveSlot->m_pVeh && CPools::GetVehiclePool()){
			int32 idx = CPools::GetVehiclePool()->GetJustIndex_NoFreeAssert(pSaveSlot->m_pVeh);
			if(idx >= 0)
				vehRef = CPools::GetVehicleRef(pSaveSlot->m_pVeh);
		}
		uint32 nowMs = CTimer::GetTimeInMilliseconds();
		ammo = pSaveSlot->m_nAmmo;
		reloading = pSaveSlot->m_bReloading;
		elapsedMs = (reloading && nowMs >= pSaveSlot->m_nReloadStartMs) ? (nowMs - pSaveSlot->m_nReloadStartMs) : 0;
	}
	if(pOutVehRef)          *pOutVehRef          = vehRef;
	if(pOutAmmo)            *pOutAmmo            = ammo;
	if(pOutReloading)       *pOutReloading       = reloading;
	if(pOutElapsedReloadMs) *pOutElapsedReloadMs = elapsedMs;
}

void
CFighterVulcanTracers::RestoreGunSaveState(int32 vehRef, int32 ammo, bool reloading, uint32 elapsedReloadMs)
{
	Init();
	if(vehRef < 0 || !CPools::GetVehiclePool())
		return;
	CVehicle *pVeh = CPools::GetVehicle(vehRef);
	if(!pVeh || !IsVehiclePointerValid(pVeh))
		return;
	uint32 nowMs = CTimer::GetTimeInMilliseconds();
	ResetGunSlot(aGunStates[0], pVeh, Max(1, ammo), 15000, CTimer::GetFrameCounter());
	aGunStates[0].m_nAmmo = Max(0, ammo);
	aGunStates[0].m_bReloading = reloading;
	aGunStates[0].m_nReloadStartMs = (reloading && nowMs >= elapsedReloadMs) ? (nowMs - elapsedReloadMs) : 0;
	aGunStates[0].m_bFiringNow = false;
}

#ifdef GTA_REPLAY
static int32 s_aGunReplayVehRefs[MAX_FIGHTER_GUN_SLOTS];
static bool  s_bGunReplayBackupValid = false;

void
CFighterVulcanTracers::SaveForReplay(void)
{
	for(int32 i = 0; i < MAX_FIGHTER_GUN_SLOTS; i++)
		s_aGunReplayVehRefs[i] = GetSafeReplayVehRef(aGunStates[i].m_pVeh);
	s_bGunReplayBackupValid = true;
}

void
CFighterVulcanTracers::RestoreAfterReplay(void)
{
	if(!s_bGunReplayBackupValid)
		return;
	s_bGunReplayBackupValid = false;
	for(int32 i = 0; i < MAX_FIGHTER_GUN_SLOTS; i++)
		RebindReplayVehRef(aGunStates[i].m_pVeh, s_aGunReplayVehRefs[i]);
}
#endif

void
CFighterVulcanTracers::Spawn(const CVector &startPos, const CVector &endPos, const CVector &inheritVel)
{
	CVector delta = endPos - startPos;
	float maxDist = delta.Magnitude();
	if(maxDist < 1.5f)
		return;

	static int32 s_nNextTracerSlot = 0;
	int32 slot = -1;
	for(int32 i = 0; i < MAX_VULCAN_TRACERS; i++){
		if(!aTracers[i].m_bActive){
			slot = i;
			break;
		}
	}
	if(slot < 0){
		slot = s_nNextTracerSlot;
		s_nNextTracerSlot = (s_nNextTracerSlot + 1) % MAX_VULCAN_TRACERS;
	}

	CVector dir = delta * (1.0f / maxDist);
	float fwdVel = Max(0.0f, DotProduct(inheritVel, dir));
	CVector latVel = inheritVel - dir * DotProduct(inheritVel, dir);

	CFighterVulcanTracer &tr = aTracers[slot];
	tr.m_bActive      = true;
	tr.m_bJustSpawned = true;
	tr.m_origin       = startPos;
	tr.m_dir          = dir;
	tr.m_driftVel     = latVel * 0.35f;
	tr.m_dist         = Min(maxDist, 1.8f);
	tr.m_maxDist      = maxDist;
	tr.m_speed        = 16.5f + fwdVel;
	tr.m_warmTint     = (uint8)(CGeneral::GetRandomNumber() & 31);
}

void
CFighterVulcanTracers::Update(void)
{
	CVehicle *pPlayerVeh = FindPlayerVehicle();
	uint32 curFrame = CTimer::GetFrameCounter();
	for(int32 i = 0; i < MAX_FIGHTER_GUN_SLOTS; i++){
		CFighterGunState &s = aGunStates[i];
		if(!s.m_bFiringNow)
			continue;
		if(!s.m_pVeh || !IsVehiclePointerValid(s.m_pVeh) || s.m_pVeh->GetStatus() == STATUS_WRECKED)
			s.m_bFiringNow = false;
		else if(s.m_pVeh != pPlayerVeh &&
		        (!s.m_pVeh->pDriver || s.m_pVeh->pDriver->IsPlayer() || curFrame > s.m_nLastAccessFrame + 2))
			s.m_bFiringNow = false;
	}

	float dt = CTimer::GetTimeStep();
	if(dt <= 0.0f)
		return;

	for(int32 i = 0; i < MAX_VULCAN_TRACERS; i++){
		CFighterVulcanTracer &tr = aTracers[i];
		if(!tr.m_bActive)
			continue;
		if(tr.m_bJustSpawned){
			// Keep the newly fired round anchored to the muzzle for its spawn frame
			tr.m_bJustSpawned = false;
			continue;
		}
		tr.m_origin += tr.m_driftVel * dt;
		tr.m_dist   += tr.m_speed * dt;
		if(tr.m_dist >= tr.m_maxDist)
			tr.m_bActive = false;
	}
}

static void
EmitTracerRibbonBolt(const CVector &headPos, const CVector &tailPos, const CVector &sideAxis,
	float halfWidth, uint8 hr, uint8 hg, uint8 hb, uint8 ha,
	uint8 mr, uint8 mg, uint8 mb, uint8 ma)
{
	CVector span = headPos - tailPos;
	CVector neck = tailPos + span * 0.86f;
	CVector mid  = tailPos + span * 0.42f;

	RwImVertexIndex *pIdx = NULL;
	RwIm3DVertex *pVert = NULL;
	RenderBuffer::StartStoring(12, 6, &pIdx, &pVert);

	SetExhaustVertex(&pVert[0], headPos, hr, hg, hb, ha);
	SetExhaustVertex(&pVert[1], neck - sideAxis * halfWidth, hr, hg, hb, ha);
	SetExhaustVertex(&pVert[2], neck + sideAxis * halfWidth, hr, hg, hb, ha);
	SetExhaustVertex(&pVert[3], mid  - sideAxis * (halfWidth * 0.68f), mr, mg, mb, ma);
	SetExhaustVertex(&pVert[4], mid  + sideAxis * (halfWidth * 0.68f), mr, mg, mb, ma);
	SetExhaustVertex(&pVert[5], tailPos, mr, mg, mb, 0);

	pIdx[0]  = 0; pIdx[1]  = 1; pIdx[2]  = 2;
	pIdx[3]  = 1; pIdx[4]  = 3; pIdx[5]  = 2;
	pIdx[6]  = 2; pIdx[7]  = 3; pIdx[8]  = 4;
	pIdx[9]  = 3; pIdx[10] = 5; pIdx[11] = 4;

	RenderBuffer::StopStoring();
}

void
CFighterVulcanTracers::Render(void)
{
	bool bAny = false;
	for(int32 i = 0; i < MAX_VULCAN_TRACERS; i++){
		if(aTracers[i].m_bActive){
			bAny = true;
			break;
		}
	}
	if(!bAny)
		return;

	void *prevZWrite = nil;
	void *prevZTest = nil;
	void *prevVtxAlpha = nil;
	void *prevFogEnable = nil;
	void *prevFogColor  = nil;
	void *prevSrcBlend = nil;
	void *prevDestBlend = nil;
	void *prevTexRaster = nil;
	void *prevCullMode = nil;
	RwRenderStateGet(rwRENDERSTATEZWRITEENABLE, &prevZWrite);
	RwRenderStateGet(rwRENDERSTATEZTESTENABLE, &prevZTest);
	RwRenderStateGet(rwRENDERSTATEVERTEXALPHAENABLE, &prevVtxAlpha);
	RwRenderStateGet(rwRENDERSTATEFOGENABLE, &prevFogEnable);
	RwRenderStateGet(rwRENDERSTATEFOGCOLOR, &prevFogColor);
	RwRenderStateGet(rwRENDERSTATESRCBLEND, &prevSrcBlend);
	RwRenderStateGet(rwRENDERSTATEDESTBLEND, &prevDestBlend);
	RwRenderStateGet(rwRENDERSTATETEXTURERASTER, &prevTexRaster);
	RwRenderStateGet(rwRENDERSTATECULLMODE, &prevCullMode);

	RwRenderStateSet(rwRENDERSTATEZWRITEENABLE, (void*)FALSE);
	RwRenderStateSet(rwRENDERSTATEZTESTENABLE, (void*)TRUE);
	RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, (void*)TRUE);
	RwRenderStateSet(rwRENDERSTATEFOGENABLE, (void*)TRUE);
	RwRenderStateSet(rwRENDERSTATEFOGCOLOR, (void*)(uintptr)RWRGBALONG(0, 0, 0, 255));
	RwRenderStateSet(rwRENDERSTATESRCBLEND, (void*)rwBLENDSRCALPHA);
	RwRenderStateSet(rwRENDERSTATEDESTBLEND, (void*)rwBLENDONE);
	RwRenderStateSet(rwRENDERSTATETEXTURERASTER, nil);
	RwRenderStateSet(rwRENDERSTATECULLMODE, (void*)rwCULLMODECULLNONE);

	RenderBuffer::ClearRenderBuffer();

	CVector camPos = TheCamera.GetPosition();
	for(int32 i = 0; i < MAX_VULCAN_TRACERS; i++){
		const CFighterVulcanTracer &tr = aTracers[i];
		if(!tr.m_bActive)
			continue;

		float headDist  = Min(tr.m_dist, tr.m_maxDist);
		float sheathLen = Min(12.5f, headDist);
		float coreLen   = Min(7.8f,  headDist);
		if(sheathLen < 0.6f)
			continue;

		CVector headPos   = tr.m_origin + tr.m_dir * headDist;
		CVector sheathEnd = tr.m_origin + tr.m_dir * (headDist - sheathLen);
		CVector coreEnd   = tr.m_origin + tr.m_dir * (headDist - coreLen);

		CVector toCam = camPos - headPos;
		float camDist = toCam.Magnitude();
		float distScale = Clamp(1.0f + camDist * 0.0042f, 1.0f, 2.4f);
		float fadeFrac  = 1.0f - Clamp((headDist - (tr.m_maxDist - 12.0f)) / 12.0f, 0.0f, 0.55f);

		CVector axis1 = CrossProduct(tr.m_dir, toCam);
		float a1Len = axis1.Magnitude();
		if(a1Len > 0.001f)
			axis1 *= (1.0f / a1Len);
		else
			axis1 = (Abs(tr.m_dir.z) < 0.9f) ? CrossProduct(tr.m_dir, CVector(0.0f, 0.0f, 1.0f)) : CVector(1.0f, 0.0f, 0.0f);
		axis1.Normalise();
		CVector axis2 = CrossProduct(axis1, tr.m_dir);
		axis2.Normalise();

		uint8 sheathA = (uint8)(165.0f * fadeFrac);
		uint8 midA    = (uint8)(88.0f  * fadeFrac);
		uint8 coreA   = (uint8)(245.0f * fadeFrac);
		uint8 warmG   = (uint8)(140 + (tr.m_warmTint >> 1));

		float outerW = 0.135f * distScale;
		float coreW  = 0.044f * distScale;

		EmitTracerRibbonBolt(headPos + tr.m_dir * 0.35f, sheathEnd, axis1, outerW, 255, warmG, 32, sheathA, 255, 72, 12, midA);
		EmitTracerRibbonBolt(headPos + tr.m_dir * 0.35f, sheathEnd, axis2, outerW, 255, warmG, 32, sheathA, 255, 72, 12, midA);
		EmitTracerRibbonBolt(headPos, coreEnd, axis1, coreW, 255, 250, 215, coreA, 255, 195, 85, (uint8)(170.0f * fadeFrac));
	}

	RenderBuffer::RenderStuffInBuffer();

	RwRenderStateSet(rwRENDERSTATECULLMODE, prevCullMode);
	RwRenderStateSet(rwRENDERSTATETEXTURERASTER, prevTexRaster);
	RwRenderStateSet(rwRENDERSTATEDESTBLEND, prevDestBlend);
	RwRenderStateSet(rwRENDERSTATESRCBLEND, prevSrcBlend);
	RwRenderStateSet(rwRENDERSTATEFOGCOLOR, prevFogColor);
	RwRenderStateSet(rwRENDERSTATEFOGENABLE, prevFogEnable);
	RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, prevVtxAlpha);
	RwRenderStateSet(rwRENDERSTATEZTESTENABLE, prevZTest);
	RwRenderStateSet(rwRENDERSTATEZWRITEENABLE, prevZWrite);
}

enum {
	VORTEX_RIBBON_PTS = 28,
	VORTEX_LIFE_MS    = 680
};

struct CVortexNode
{
	CVector pos;
	CVector driftVel;
	uint32  spawnMs;
	float   intensity01;
	bool    bBreakBefore;
};

static CVortexNode s_aWingVortex[2][VORTEX_RIBBON_PTS];
static int32       s_nWingVortexCount[2] = { 0, 0 };
static CVehicle   *s_pVortexTrackVeh     = nil;
static CVector     s_vecPrevJetVelMps(0.0f, 0.0f, 0.0f);
static float       s_fSmoothWingG        = 1.0f;
static bool        s_bWasEmittingVortex  = false;
static uint32      s_nLastVortexSampleMs = 0;
static uint32      s_nLastSeaSprayMs     = 0;

enum { MAX_WINGTIP_CACHE = 32 };
struct CWingtipModelCache
{
	int32   modelId;
	CVector leftTip;
	CVector rightTip;
};
static CWingtipModelCache s_aWingtipCache[MAX_WINGTIP_CACHE];
static int32              s_nWingtipCacheCount    = 0;
static int32              s_nWingtipCacheWriteIdx = 0;

void
CWingtipVortices::Init(void)
{
	s_nWingVortexCount[0]   = 0;
	s_nWingVortexCount[1]   = 0;
	s_pVortexTrackVeh       = nil;
	s_vecPrevJetVelMps      = CVector(0.0f, 0.0f, 0.0f);
	s_fSmoothWingG          = 1.0f;
	s_bWasEmittingVortex    = false;
	s_nLastVortexSampleMs   = 0;
	s_nLastSeaSprayMs       = 0;
	s_nWingtipCacheCount    = 0;
	s_nWingtipCacheWriteIdx = 0;
}

void
CWingtipVortices::Shutdown(void)
{
	Init();
}

static bool
ContainsSubstrCI(const char *hay, const char *needle)
{
	if (!hay || !needle || !*needle)
		return false;
	for (const char *p = hay; *p; p++) {
		const char *a = p, *b = needle;
		while (*a && *b) {
			char ca = (*a >= 'A' && *a <= 'Z') ? (*a + ('a' - 'A')) : *a;
			char cb = (*b >= 'A' && *b <= 'Z') ? (*b + ('a' - 'A')) : *b;
			if (ca != cb)
				break;
			a++; b++;
		}
		if (!*b)
			return true;
	}
	return false;
}

struct CWingtipScanCtx
{
	CMatrix rootMat;
	int32   pass;
	float   minX;
	float   maxX;
	float   leftMinY;
	float   rightMinY;
	CVector leftSum;
	CVector rightSum;
	int32   leftCnt;
	int32   rightCnt;
};

static RpAtomic *
ScanWingtipVerticesCB(RpAtomic *atomic, void *data)
{
	CWingtipScanCtx *ctx = (CWingtipScanCtx*)data;
	RwFrame *pFrame = RpAtomicGetFrame(atomic);
	RpGeometry *pGeom = RpAtomicGetGeometry(atomic);
	if (!pFrame || !pGeom || RpGeometryGetNumVertices(pGeom) <= 0)
		return atomic;

	const char *nm = GetFrameNodeName(pFrame);
	if (nm && (ContainsSubstrCI(nm, "vlo") || ContainsSubstrCI(nm, "_dam")))
		return atomic;

	RpMorphTarget *pMorph = RpGeometryGetMorphTarget(pGeom, 0);
	RwV3d *verts = pMorph ? RpMorphTargetGetVertices(pMorph) : nil;
	int32 numVerts = RpGeometryGetNumVertices(pGeom);
	if (!verts || numVerts <= 0)
		return atomic;

	CMatrix atomMat(RwFrameGetLTM(pFrame));
	const CVector &rootPos   = ctx->rootMat.GetPosition();
	const CVector &rootRight = ctx->rootMat.GetRight();
	const CVector &rootFwd   = ctx->rootMat.GetForward();
	const CVector &rootUp    = ctx->rootMat.GetUp();

	for (int32 i = 0; i < numVerts; i++) {
		CVector wp = atomMat * CVector(verts[i].x, verts[i].y, verts[i].z);
		CVector d  = wp - rootPos;
		float lx = DotProduct(d, rootRight);
		float ly = DotProduct(d, rootFwd);
		float lz = DotProduct(d, rootUp);

		if (ctx->pass == 0) {
			if (lx < ctx->minX) ctx->minX = lx;
			if (lx > ctx->maxX) ctx->maxX = lx;
		} else if (ctx->pass == 1) {
			if (lx <= ctx->minX + 0.25f && ly < ctx->leftMinY)  ctx->leftMinY  = ly;
			if (lx >= ctx->maxX - 0.25f && ly < ctx->rightMinY) ctx->rightMinY = ly;
		} else {
			if (lx <= ctx->minX + 0.25f && ly <= ctx->leftMinY + 0.25f) {
				ctx->leftSum += CVector(lx, ly, lz);
				ctx->leftCnt++;
			}
			if (lx >= ctx->maxX - 0.25f && ly <= ctx->rightMinY + 0.25f) {
				ctx->rightSum += CVector(lx, ly, lz);
				ctx->rightCnt++;
			}
		}
	}
	return atomic;
}

static void
ComputeJetWingtipLocalOffsets(CVehicle *pVeh, const CAircraftSpec *pSpec, CVector &outLeft, CVector &outRight)
{
	int32 modelId = pVeh->GetModelIndex();
	for (int32 i = 0; i < s_nWingtipCacheCount; i++) {
		if (s_aWingtipCache[i].modelId == modelId) {
			outLeft  = s_aWingtipCache[i].leftTip;
			outRight = s_aWingtipCache[i].rightTip;
			return;
		}
	}

	if (pVeh->m_rwObject && RwObjectGetType(pVeh->m_rwObject) == rpCLUMP) {
		RpClump *pClump = (RpClump*)pVeh->m_rwObject;
		RwFrame *pRootFrame = RpClumpGetFrame(pClump);
		if (pRootFrame) {
			CWingtipScanCtx ctx;
			ctx.rootMat   = CMatrix(RwFrameGetLTM(pRootFrame));
			ctx.minX      =  9999.0f;
			ctx.maxX      = -9999.0f;
			ctx.leftMinY  =  9999.0f;
			ctx.rightMinY =  9999.0f;
			ctx.leftSum   = CVector(0.0f, 0.0f, 0.0f);
			ctx.rightSum  = CVector(0.0f, 0.0f, 0.0f);
			ctx.leftCnt   = 0;
			ctx.rightCnt  = 0;

			ctx.pass = 0; RpClumpForAllAtomics(pClump, ScanWingtipVerticesCB, &ctx);
			if (ctx.minX < -1.8f && ctx.maxX > 1.8f) {
				ctx.pass = 1; RpClumpForAllAtomics(pClump, ScanWingtipVerticesCB, &ctx);
				ctx.pass = 2; RpClumpForAllAtomics(pClump, ScanWingtipVerticesCB, &ctx);
				if (ctx.leftCnt > 0 && ctx.rightCnt > 0) {
					outLeft  = ctx.leftSum * (1.0f / (float)ctx.leftCnt);
					outRight = ctx.rightSum * (1.0f / (float)ctx.rightCnt);
					int32 dstSlot = s_nWingtipCacheWriteIdx;
					s_aWingtipCache[dstSlot].modelId  = modelId;
					s_aWingtipCache[dstSlot].leftTip  = outLeft;
					s_aWingtipCache[dstSlot].rightTip = outRight;
					s_nWingtipCacheWriteIdx = (s_nWingtipCacheWriteIdx + 1) % MAX_WINGTIP_CACHE;
					if (s_nWingtipCacheCount < MAX_WINGTIP_CACHE)
						s_nWingtipCacheCount++;
					return;
				}
			}
		}
	}

	float spanX = 4.90f;
	float tipY  = -1.80f;
	float tipZ  = -0.05f;
	if (CColModel *col = pVeh->GetColModel()) {
		float boxSpan = Max(Abs(col->boundingBox.max.x), Abs(col->boundingBox.min.x));
		if (boxSpan > 1.8f)
			spanX = boxSpan * 0.96f;
		tipY = col->boundingBox.min.y * 0.45f;
	}
	if (pSpec && pSpec->nPylonCount >= 2) {
		float outerPylonX = Max(Abs(pSpec->aPylonOffsets[0].x), Abs(pSpec->aPylonOffsets[1].x));
		spanX = Max(spanX, outerPylonX + 1.45f);
	}
	outLeft  = CVector(-spanX, tipY, tipZ);
	outRight = CVector( spanX, tipY, tipZ);
}

void
CWingtipVortices::Update(void)
{
	float dtSec = CTimer::GetTimeStepInSeconds();
	if (dtSec <= 0.0001f)
		return;

	uint32 nowMs = CTimer::GetTimeInMilliseconds();

	// Advance & expire existing vortex nodes so released ribbons dissipate smoothly
	for (int32 side = 0; side < 2; side++) {
		int32 validCnt = 0;
		for (int32 i = 0; i < s_nWingVortexCount[side]; i++) {
			CVortexNode &nd = s_aWingVortex[side][i];
			if (nowMs < nd.spawnMs || (nowMs - nd.spawnMs) >= VORTEX_LIFE_MS)
				break;
			nd.pos += nd.driftVel * dtSec;
			validCnt++;
		}
		s_nWingVortexCount[side] = validCnt;
	}

	CVehicle *pVeh = FindPlayerVehicle();
	const CAircraftSpec *pSpec = pVeh ? CVehicle::GetAircraftSpec(pVeh) : nil;
	bool bAirborneJet = (pVeh && pSpec && pSpec->bIsJet &&
	                     CVehicle::IsAirborneAceCombatVehicle(pVeh) &&
	                     pVeh->GetStatus() != STATUS_WRECKED);

	if (!bAirborneJet) {
		s_pVortexTrackVeh    = nil;
		s_fSmoothWingG       = 1.0f;
		s_bWasEmittingVortex = false;
		return;
	}

	CVector velMps = pVeh->m_vecMoveSpeed * 50.0f;
	float speedMps = velMps.Magnitude();

	if (s_pVortexTrackVeh != pVeh) {
		s_pVortexTrackVeh    = pVeh;
		s_vecPrevJetVelMps   = velMps;
		s_fSmoothWingG       = 1.0f;
		s_bWasEmittingVortex = false;
	} else {
		const float gameGravMps2 = GRAVITY * 2500.0f; // 20.0 m/s^2 in GTA VC physics
		CVector properAccel = (velMps - s_vecPrevJetVelMps) * (1.0f / dtSec) + CVector(0.0f, 0.0f, gameGravMps2);
		float rawWingG = Abs(DotProduct(properAccel, pVeh->GetUp())) / 9.81f;
		// Normalize 1G level-flight baseline (20.0 / 9.81 -> 1.0G) while keeping real centripetal G scale
		float gravBias = (gameGravMps2 / 9.81f - 1.0f) * Abs(pVeh->GetUp().z);
		rawWingG = Clamp(rawWingG - gravBias, 0.0f, 12.0f);
		float gLerp = 1.0f - expf(-dtSec * 14.0f);
		s_fSmoothWingG += (rawWingG - s_fSmoothWingG) * gLerp;
		s_vecPrevJetVelMps = velMps;
	}

	// 1. High-G Wingtip Condensation Vortices (> 4.0G onset -> 6.5G full)
	if (s_fSmoothWingG > 4.0f && speedMps > 38.0f) {
		float gStrength = Clamp((s_fSmoothWingG - 4.0f) / 2.5f, 0.0f, 1.0f);
		CVector localTip[2];
		ComputeJetWingtipLocalOffsets(pVeh, pSpec, localTip[0], localTip[1]);

		bool bPushNewSample = (s_nLastVortexSampleMs == 0 || nowMs < s_nLastVortexSampleMs || (nowMs - s_nLastVortexSampleMs) >= 18);
		for (int32 side = 0; side < 2; side++) {
			CVector worldTip = pVeh->GetMatrix() * localTip[side];
			CVector outDrift = pVeh->GetRight() * ((side == 0 ? -1.0f : 1.0f) * 0.9f) - pVeh->GetUp() * 1.1f;
			if (bPushNewSample || s_nWingVortexCount[side] == 0) {
				int32 newCnt = Min(s_nWingVortexCount[side] + 1, (int32)VORTEX_RIBBON_PTS);
				for (int32 k = newCnt - 1; k > 0; k--)
					s_aWingVortex[side][k] = s_aWingVortex[side][k - 1];
				s_aWingVortex[side][0].pos          = worldTip;
				s_aWingVortex[side][0].driftVel     = outDrift;
				s_aWingVortex[side][0].spawnMs      = nowMs;
				s_aWingVortex[side][0].intensity01  = gStrength;
				s_aWingVortex[side][0].bBreakBefore = !s_bWasEmittingVortex;
				s_nWingVortexCount[side] = newCnt;
			} else {
				// Pin head vertex directly to live wingtip between samples so zero gap appears at 144+ FPS
				s_aWingVortex[side][0].pos         = worldTip;
				s_aWingVortex[side][0].intensity01 = gStrength;
			}
		}
		if (bPushNewSample)
			s_nLastVortexSampleMs = nowMs;
		s_bWasEmittingVortex = true;
	} else {
		s_bWasEmittingVortex = false;
	}

	// 2. Low-Altitude Supersonic Sea-Skimming Spray Wake (< 15m ASL, > 220 km/h = 61 m/s)
	CVector jetPos = pVeh->GetPosition();
	if (jetPos.z > CWaterLevel::GetOpenSeaBaseZ() - 2.0f && jetPos.z < CWaterLevel::GetOpenSeaBaseZ() + 18.0f && speedMps > 61.0f &&
	    (s_nLastSeaSprayMs == 0 || nowMs < s_nLastSeaSprayMs || (nowMs - s_nLastSeaSprayMs) >= 28)) {
		float waterZ = 0.0f;
		bool bOverWater = CWaterLevel::GetWaterLevelNoWaves(jetPos.x, jetPos.y, jetPos.z, &waterZ);
#ifdef EXTENDED_AIRSPACE
		if (!bOverWater)
			bOverWater = CWaterLevel::GetOpenSeaLevelNoWaves(jetPos.x, jetPos.y, jetPos.z, &waterZ);
#endif
		float altAboveSea = jetPos.z - waterZ;
		if (bOverWater && altAboveSea > 0.3f && altAboveSea < 15.0f) {
			s_nLastSeaSprayMs = nowMs;
			float altFactor = 1.0f - (altAboveSea / 15.0f);
			float spdFactor = Clamp((speedMps - 61.0f) / 55.0f, 0.25f, 1.0f);
			float wakePwr   = altFactor * spdFactor;

			CVector fwd2D(pVeh->GetForward().x, pVeh->GetForward().y, 0.0f);
			if (fwd2D.MagnitudeSqr() > 0.001f) fwd2D.Normalise(); else fwd2D = CVector(0.0f, 1.0f, 0.0f);
			CVector right2D(fwd2D.y, -fwd2D.x, 0.0f);

			CVector wakeCenter(jetPos.x - fwd2D.x * 5.5f, jetPos.y - fwd2D.y * 5.5f, waterZ + 0.12f);
			CParticle::AddParticle(PARTICLE_BOAT_SPLASH, wakeCenter,
				CVector(0.0f, 0.0f, 0.09f + 0.14f * wakePwr), nil, 0.55f + 0.85f * wakePwr);

			RwRGBA mistCol = { 236, 244, 252, (uint8)(95.0f + 115.0f * wakePwr) };
			for (int32 s = -1; s <= 1; s += 2) {
				CVector roosterVel = right2D * ((float)s * (0.16f + 0.22f * wakePwr))
				                   - fwd2D * 0.12f + CVector(0.0f, 0.0f, 0.06f + 0.10f * wakePwr);
				CParticle::AddParticle(PARTICLE_STEAM_NY, wakeCenter + right2D * ((float)s * 1.4f),
					roosterVel, nil, 1.35f + 1.65f * wakePwr, mistCol);
			}
		}
	}
}

void
CWingtipVortices::Render(void)
{
	if (s_nWingVortexCount[0] < 2 && s_nWingVortexCount[1] < 2)
		return;

	void *prevZWrite = nil, *prevZTest = nil, *prevVtxAlpha = nil;
	void *prevFogEnable = nil, *prevFogColor = nil, *prevSrcBlend = nil;
	void *prevDestBlend = nil, *prevTexRaster = nil, *prevCullMode = nil;
	RwRenderStateGet(rwRENDERSTATEZWRITEENABLE, &prevZWrite);
	RwRenderStateGet(rwRENDERSTATEZTESTENABLE, &prevZTest);
	RwRenderStateGet(rwRENDERSTATEVERTEXALPHAENABLE, &prevVtxAlpha);
	RwRenderStateGet(rwRENDERSTATEFOGENABLE, &prevFogEnable);
	RwRenderStateGet(rwRENDERSTATEFOGCOLOR, &prevFogColor);
	RwRenderStateGet(rwRENDERSTATESRCBLEND, &prevSrcBlend);
	RwRenderStateGet(rwRENDERSTATEDESTBLEND, &prevDestBlend);
	RwRenderStateGet(rwRENDERSTATETEXTURERASTER, &prevTexRaster);
	RwRenderStateGet(rwRENDERSTATECULLMODE, &prevCullMode);

	RwRenderStateSet(rwRENDERSTATEZWRITEENABLE, (void*)FALSE);
	RwRenderStateSet(rwRENDERSTATEZTESTENABLE, (void*)TRUE);
	RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, (void*)TRUE);
	RwRenderStateSet(rwRENDERSTATEFOGENABLE, (void*)TRUE);
	RwRenderStateSet(rwRENDERSTATEFOGCOLOR,
		(void*)(uintptr)RWRGBALONG(CTimeCycle::GetFogRed(), CTimeCycle::GetFogGreen(), CTimeCycle::GetFogBlue(), 255));
	RwRenderStateSet(rwRENDERSTATESRCBLEND, (void*)rwBLENDSRCALPHA);
	RwRenderStateSet(rwRENDERSTATEDESTBLEND, (void*)rwBLENDINVSRCALPHA);
	RwRenderStateSet(rwRENDERSTATETEXTURERASTER, nil);
	RwRenderStateSet(rwRENDERSTATECULLMODE, (void*)rwCULLMODECULLNONE);

	RenderBuffer::ClearRenderBuffer();

	uint32 nowMs = CTimer::GetTimeInMilliseconds();
	CVector camPos = TheCamera.GetPosition();
	CVector camRight = TheCamera.GetRight();

	for (int32 side = 0; side < 2; side++) {
		int32 nPts = s_nWingVortexCount[side];
		for (int32 k = 0; k + 1 < nPts; k++) {
			const CVortexNode &n0 = s_aWingVortex[side][k];
			const CVortexNode &n1 = s_aWingVortex[side][k + 1];
			if (n0.bBreakBefore)
				continue;

			float age0 = Clamp((float)(nowMs - n0.spawnMs) / (float)VORTEX_LIFE_MS, 0.0f, 1.0f);
			float age1 = Clamp((float)(nowMs - n1.spawnMs) / (float)VORTEX_LIFE_MS, 0.0f, 1.0f);
			float a0 = (1.0f - age0) * (1.0f - age0) * n0.intensity01;
			float a1 = (1.0f - age1) * (1.0f - age1) * n1.intensity01;
			if (a0 <= 0.01f && a1 <= 0.01f)
				continue;

			CVector seg = n0.pos - n1.pos;
			if (seg.MagnitudeSqr() > SQR(16.0f))
				continue;

			CVector side0 = CrossProduct(seg, camPos - n0.pos);
			if (side0.MagnitudeSqr() > 0.0001f) side0.Normalise(); else side0 = camRight;

			float w0 = 0.045f + 0.19f * age0;
			float w1 = 0.045f + 0.19f * age1;
			uint8 al0 = (uint8)Clamp(148.0f * a0, 0.0f, 165.0f);
			uint8 al1 = (uint8)Clamp(148.0f * a1, 0.0f, 165.0f);

			RwImVertexIndex *pIdx = nil;
			RwIm3DVertex *pVert = nil;
			RenderBuffer::StartStoring(6, 4, &pIdx, &pVert);
			SetExhaustVertex(&pVert[0], n0.pos - side0 * w0, 238, 245, 255, al0);
			SetExhaustVertex(&pVert[1], n0.pos + side0 * w0, 238, 245, 255, al0);
			SetExhaustVertex(&pVert[2], n1.pos - side0 * w1, 228, 238, 250, al1);
			SetExhaustVertex(&pVert[3], n1.pos + side0 * w1, 228, 238, 250, al1);
			pIdx[0] = 0; pIdx[1] = 1; pIdx[2] = 2;
			pIdx[3] = 1; pIdx[4] = 3; pIdx[5] = 2;
			RenderBuffer::StopStoring();
		}
	}

	RenderBuffer::RenderStuffInBuffer();

	RwRenderStateSet(rwRENDERSTATECULLMODE, prevCullMode);
	RwRenderStateSet(rwRENDERSTATETEXTURERASTER, prevTexRaster);
	RwRenderStateSet(rwRENDERSTATEDESTBLEND, prevDestBlend);
	RwRenderStateSet(rwRENDERSTATESRCBLEND, prevSrcBlend);
	RwRenderStateSet(rwRENDERSTATEFOGCOLOR, prevFogColor);
	RwRenderStateSet(rwRENDERSTATEFOGENABLE, prevFogEnable);
	RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, prevVtxAlpha);
	RwRenderStateSet(rwRENDERSTATEZTESTENABLE, prevZTest);
	RwRenderStateSet(rwRENDERSTATEZWRITEENABLE, prevZWrite);
}

// =============================================================================
// CAirExplosions - Long-Range Two-Pass Aerial Detonation & Wreckage Choreography
// =============================================================================
enum {
	MAX_AIR_EXPLOSIONS    = 16,
	AIR_EXP_PUFF_COUNT    = 7,
	AIR_EXP_DEBRIS_COUNT  = 8,
	AIR_EXP_DEBRIS_TRAIL  = 9
};

struct CAirExpPuff
{
	CVector offset;
	CVector driftVel;
	float   baseRadius;
	float   rotRad;
	float   rotSpeed;
	float   fireDelay01;
};

struct CAirExpDebris
{
	bool    bActive;
	CVector pos;
	CVector vel;
	CVector trail[AIR_EXP_DEBRIS_TRAIL];
	int32   trailCount;
	uint32  spawnMs;
	uint32  lifeMs;
	float   phase;
};

struct CAirExplosionSlot
{
	bool          bActive;
	const void   *ownerKey;
	CVector       origin;
	CVector       cloudCenter;
	CVector       driftVel;
	CVector       shockRight;
	CVector       shockFwd;
	float         scale;
	uint32        spawnMs;
	uint32        totalLifeMs;
	uint32        fireLifeMs;
	uint32        lastTrailStepMs;
	uint32        reFlashMs;
	int32         subBurstsLeft;
	uint32        nextSubBurstMs;
	int32         numPuffs;
	int32         numDebris;
	int32         nextDebrisIdx;
	CAirExpPuff   puffs[AIR_EXP_PUFF_COUNT];
	CAirExpDebris debris[AIR_EXP_DEBRIS_COUNT];
};

static CAirExplosionSlot s_aAirExplosions[MAX_AIR_EXPLOSIONS];

static inline void
SetTexturedFxVertex(RwIm3DVertex *pVert, const CVector &pos, uint8 r, uint8 g, uint8 b, uint8 a, float u, float v)
{
	RwIm3DVertexSetPos(pVert, pos.x, pos.y, pos.z);
	RwIm3DVertexSetRGBA(pVert, r, g, b, a);
	RwIm3DVertexSetU(pVert, u);
	RwIm3DVertexSetV(pVert, v);
}

// 5-stage aviation-fuel detonation blackbody curve (3800K flash -> 2500K gold -> 1700K boiling orange -> 1050K crimson -> soot)
static void
EvalDetonationFireColor(float u, uint8 &outR, uint8 &outG, uint8 &outB, uint8 &outA)
{
	u = Clamp(u, 0.0f, 1.0f);
	if (u < 0.08f) {
		float k = u / 0.08f;
		outR = 255;
		outG = (uint8)(255.0f - 10.0f * k);
		outB = (uint8)(250.0f - 75.0f * k);
		outA = 250;
	} else if (u < 0.36f) {
		float k = (u - 0.08f) / 0.28f;
		outR = 255;
		outG = (uint8)(245.0f - 72.0f * k);
		outB = (uint8)(175.0f - 140.0f * k);
		outA = (uint8)(250.0f - 25.0f * k);
	} else if (u < 0.72f) {
		float k = (u - 0.36f) / 0.36f;
		outR = (uint8)(255.0f - 45.0f * k);
		outG = (uint8)(173.0f - 118.0f * k);
		outB = (uint8)(35.0f  - 28.0f * k);
		outA = (uint8)(225.0f - 105.0f * k);
	} else {
		float k = (u - 0.72f) / 0.28f;
		outR = (uint8)(210.0f * (1.0f - 0.70f * k));
		outG = (uint8)(55.0f  * (1.0f - k));
		outB = (uint8)(7.0f   * (1.0f - k));
		outA = (uint8)(120.0f * (1.0f - k) * (1.0f - k));
	}
}

static void
EmitDebrisArcPair(CAirExplosionSlot &ex, const CVector &burstPos, float scale, int32 startIdx, int32 count)
{
	uint32 nowMs = CTimer::GetTimeInMilliseconds();
	for (int32 i = 0; i < count && i < AIR_EXP_DEBRIS_COUNT; i++) {
		CAirExpDebris &db = ex.debris[(startIdx + i) % AIR_EXP_DEBRIS_COUNT];
		float az = CGeneral::GetRandomNumberInRange(0.0f, TWOPI);
		float el = CGeneral::GetRandomNumberInRange(-0.28f, 0.68f);
		float spd = CGeneral::GetRandomNumberInRange(22.0f, 52.0f) * (0.65f + 0.35f * scale);
		CVector radial(Cos(az) * Cos(el), Sin(az) * Cos(el), Sin(el));

		db.bActive    = true;
		db.pos        = burstPos + radial * (1.2f * scale);
		db.vel        = ex.driftVel * 0.75f + radial * spd;
		db.trail[0]   = db.pos;
		db.trail[1]   = db.pos;
		db.trailCount = 2;
		db.spawnMs    = nowMs;
		db.lifeMs     = (uint32)(CGeneral::GetRandomNumberInRange(850, 1450) * Clamp(scale, 0.85f, 2.5f));
		db.phase      = CGeneral::GetRandomNumberInRange(0.0f, 6.28f);
	}
}

void
CAirExplosions::Init(void)
{
	for (int32 i = 0; i < MAX_AIR_EXPLOSIONS; i++)
		s_aAirExplosions[i].bActive = false;
}

void
CAirExplosions::Shutdown(void)
{
	Init();
}

void
CAirExplosions::Spawn(const CVector &pos, const CVector &inheritVelMps, float scale, int32 subBursts, const void *ownerKey)
{
	uint32 nowMs = CTimer::GetTimeInMilliseconds();
	scale = Clamp(scale, 0.75f, 3.60f);

	// Coalesce multi-stage explosions for the same entity (60m), or anonymous nil-owner chain hits (16m), never across distinct aircraft
	if (scale >= 1.8f) {
		for (int32 i = 0; i < MAX_AIR_EXPLOSIONS; i++) {
			CAirExplosionSlot &cur = s_aAirExplosions[i];
			if (!cur.bActive || nowMs < cur.spawnMs || (nowMs - cur.spawnMs) >= 1950u)
				continue;
			bool bSameEntity    = (ownerKey != nil && cur.ownerKey == ownerKey);
			bool bBothAnonymous = (ownerKey == nil && cur.ownerKey == nil);
			if (!bSameEntity && !bBothAnonymous)
				continue;
			float mergeRad = bSameEntity ? 60.0f : 16.0f;
			if ((cur.cloudCenter - pos).MagnitudeSqr() < SQR(mergeRad)) {
				cur.reFlashMs = nowMs;
				cur.cloudCenter = cur.cloudCenter * 0.65f + pos * 0.35f;
				cur.scale = Max(cur.scale, scale);
				EmitDebrisArcPair(cur, pos, cur.scale, cur.nextDebrisIdx, 2);
				cur.nextDebrisIdx = (cur.nextDebrisIdx + 2) % AIR_EXP_DEBRIS_COUNT;
				return;
			}
		}
	}

	int32 slot = -1;
	uint32 oldestMs = 0xFFFFFFFF;
	int32 oldestSlot = 0;
	for (int32 i = 0; i < MAX_AIR_EXPLOSIONS; i++) {
		if (!s_aAirExplosions[i].bActive) { slot = i; break; }
		if (s_aAirExplosions[i].spawnMs < oldestMs) { oldestMs = s_aAirExplosions[i].spawnMs; oldestSlot = i; }
	}
	if (slot < 0)
		slot = oldestSlot;

	CAirExplosionSlot &ex = s_aAirExplosions[slot];
	ex.bActive         = true;
	ex.ownerKey        = ownerKey;
	ex.origin          = pos;
	ex.cloudCenter     = pos;
	ex.driftVel        = inheritVelMps * ((scale >= 1.8f) ? 0.55f : 0.35f);
	ex.scale           = scale;
	ex.spawnMs         = nowMs;
	ex.reFlashMs       = nowMs;
	ex.lastTrailStepMs = nowMs;
	ex.fireLifeMs      = (uint32)(820.0f + 460.0f * scale);
	ex.totalLifeMs     = (uint32)(2100.0f + 1580.0f * scale);
	ex.subBurstsLeft   = Clamp(subBursts, 0, 3);
	ex.nextSubBurstMs  = nowMs + 190;

	// Build shockwave ring plane slightly tilted toward motion/random axis for dynamic 3D perspective
	CVector ringNormal = inheritVelMps;
	if (ringNormal.MagnitudeSqr() < 4.0f) {
		ringNormal = CVector(CGeneral::GetRandomNumberInRange(-0.35f, 0.35f),
		                     CGeneral::GetRandomNumberInRange(-0.35f, 0.35f), 1.0f);
	} else {
		ringNormal.Normalise();
		ringNormal = ringNormal * 0.42f + CVector(0.0f, 0.0f, 0.90f);
	}
	ringNormal.Normalise();
	ex.shockRight = CrossProduct(ringNormal, (Abs(ringNormal.z) < 0.9f) ? CVector(0.0f, 0.0f, 1.0f) : CVector(1.0f, 0.0f, 0.0f));
	ex.shockRight.Normalise();
	ex.shockFwd = CrossProduct(ex.shockRight, ringNormal);
	ex.shockFwd.Normalise();

	ex.numPuffs = (scale >= 1.8f) ? AIR_EXP_PUFF_COUNT : 5;
	for (int32 p = 0; p < ex.numPuffs; p++) {
		CAirExpPuff &pf = ex.puffs[p];
		if (p == 0) {
			pf.offset = CVector(0.0f, 0.0f, 0.0f);
			pf.driftVel = CVector(0.0f, 0.0f, 2.4f);
			pf.baseRadius = 4.2f * scale;
			pf.fireDelay01 = 0.0f;
		} else {
			float ang = (TWOPI * (float)(p - 1)) / (float)(ex.numPuffs - 1) + CGeneral::GetRandomNumberInRange(-0.35f, 0.35f);
			float elev = CGeneral::GetRandomNumberInRange(-0.45f, 0.65f);
			CVector dir(Cos(ang), Sin(ang), elev);
			dir.Normalise();
			pf.offset      = dir * (CGeneral::GetRandomNumberInRange(1.2f, 2.8f) * scale);
			pf.driftVel    = dir * (CGeneral::GetRandomNumberInRange(3.2f, 7.5f) * (0.5f + 0.5f * scale)) + CVector(0.0f, 0.0f, 3.6f);
			pf.baseRadius  = CGeneral::GetRandomNumberInRange(2.9f, 4.6f) * scale;
			pf.fireDelay01 = CGeneral::GetRandomNumberInRange(0.0f, 0.14f);
		}
		pf.rotRad   = CGeneral::GetRandomNumberInRange(0.0f, TWOPI);
		pf.rotSpeed = CGeneral::GetRandomNumberInRange(0.55f, 1.35f) * ((p & 1) ? 1.0f : -1.0f);
	}

	for (int32 d = 0; d < AIR_EXP_DEBRIS_COUNT; d++)
		ex.debris[d].bActive = false;
	ex.numDebris = (scale >= 1.8f) ? AIR_EXP_DEBRIS_COUNT : 6;
	EmitDebrisArcPair(ex, pos, scale, 0, ex.numDebris);
	ex.nextDebrisIdx = ex.numDebris % AIR_EXP_DEBRIS_COUNT;
}

void
CAirExplosions::Update(void)
{
	float dtSec = CTimer::GetTimeStepInSeconds();
	if (dtSec <= 0.0f)
		return;

	uint32 nowMs = CTimer::GetTimeInMilliseconds();

	for (int32 i = 0; i < MAX_AIR_EXPLOSIONS; i++) {
		CAirExplosionSlot &ex = s_aAirExplosions[i];
		if (!ex.bActive)
			continue;

		uint32 ageMs = (nowMs >= ex.spawnMs) ? (nowMs - ex.spawnMs) : ex.totalLifeMs;
		if (ageMs >= ex.totalLifeMs) {
			ex.bActive = false;
			continue;
		}

		// Momentum decay of main fireball/smoke cluster
		float cloudDrag = expf(-dtSec * 1.35f);
		ex.driftVel *= cloudDrag;
		ex.cloudCenter += ex.driftVel * dtSec;

		for (int32 p = 0; p < ex.numPuffs; p++) {
			CAirExpPuff &pf = ex.puffs[p];
			pf.driftVel.x *= expf(-dtSec * 1.6f);
			pf.driftVel.y *= expf(-dtSec * 1.6f);
			pf.offset += pf.driftVel * dtSec;
			pf.rotRad += pf.rotSpeed * dtSec;
		}

		// Secondary fuel/ammo boilover sub-detonations for fighter & airliner kills
		if (ex.subBurstsLeft > 0 && nowMs >= ex.nextSubBurstMs) {
			ex.subBurstsLeft--;
			ex.reFlashMs = nowMs;
			ex.nextSubBurstMs = nowMs + 260;
			CVector subPos = ex.cloudCenter + CVector(
				CGeneral::GetRandomNumberInRange(-3.5f, 3.5f) * ex.scale,
				CGeneral::GetRandomNumberInRange(-3.5f, 3.5f) * ex.scale,
				CGeneral::GetRandomNumberInRange(-1.5f, 2.5f) * ex.scale);
			EmitDebrisArcPair(ex, subPos, ex.scale * 0.85f, ex.nextDebrisIdx, 2);
			ex.nextDebrisIdx = (ex.nextDebrisIdx + 2) % AIR_EXP_DEBRIS_COUNT;
		}

		bool bStepTrail = (nowMs < ex.lastTrailStepMs || (nowMs - ex.lastTrailStepMs) >= 28);
		if (bStepTrail)
			ex.lastTrailStepMs = nowMs;

		float dragDebris = expf(-dtSec * 0.92f);
		float gravStep   = ((ex.scale >= 1.8f) ? 12.8f : 7.5f) * dtSec;
		for (int32 d = 0; d < AIR_EXP_DEBRIS_COUNT; d++) {
			CAirExpDebris &db = ex.debris[d];
			if (!db.bActive)
				continue;
			uint32 debAgeMs = (nowMs >= db.spawnMs) ? (nowMs - db.spawnMs) : db.lifeMs;
			if (debAgeMs >= db.lifeMs) {
				db.bActive = false;
				continue;
			}
			db.vel.x *= dragDebris;
			db.vel.y *= dragDebris;
			db.vel.z = db.vel.z * expf(-dtSec * 0.45f) - gravStep;
			db.pos += db.vel * dtSec;

			if (bStepTrail) {
				int32 newCnt = Min(db.trailCount + 1, (int32)AIR_EXP_DEBRIS_TRAIL);
				for (int32 t = newCnt - 1; t >= 2; t--)
					db.trail[t] = db.trail[t - 1];
				db.trail[1] = db.pos;
				db.trail[0] = db.pos;
				db.trailCount = newCnt;
			} else {
				db.trail[0] = db.pos;
			}
		}

		// Long-range 2200m detonation flash coronas + close-range dynamic cockpit illumination
		uint32 flashAgeMs = (nowMs >= ex.reFlashMs) ? (nowMs - ex.reFlashMs) : 9999;
		if (flashAgeMs < 220) {
			float f01 = 1.0f - (float)flashAgeMs / 220.0f;
			float flashCurve = f01 * f01;
			uint32 corId = (uint32)(uintptr)&s_aAirExplosions[i] + 710;
			CCoronas::RegisterCorona(corId, 255, 248, 225, (uint8)(255.0f * flashCurve),
				ex.cloudCenter, (5.5f + 4.5f * f01) * ex.scale, 2200.0f,
				CCoronas::TYPE_NORMAL, CCoronas::FLARE_NONE,
				CCoronas::REFLECTION_ON, CCoronas::LOSCHECK_OFF, CCoronas::STREAK_OFF, 0.0f);
			CCoronas::RegisterCorona(corId + 1, 255, 155, 52, (uint8)(195.0f * f01),
				ex.cloudCenter, (13.0f + 8.0f * (1.0f - f01)) * ex.scale, 2200.0f,
				CCoronas::TYPE_NORMAL, CCoronas::FLARE_NONE,
				CCoronas::REFLECTION_OFF, CCoronas::LOSCHECK_OFF, CCoronas::STREAK_OFF, 0.0f);

			CPointLights::AddLight(CPointLights::LIGHT_POINT, ex.cloudCenter, CVector(0.0f, 0.0f, 0.0f),
				28.0f * ex.scale * f01, 1.0f * f01, 0.76f * f01, 0.34f * f01, CPointLights::FOG_NONE, false);
		}
	}
}

static void
EmitCameraBillboardQuad(const CVector &center, const CVector &camRight, const CVector &camUp,
                        float radius, float rotRad, uint8 r, uint8 g, uint8 b, uint8 a)
{
	if (a < 3 || radius <= 0.05f)
		return;
	float cs = Cos(rotRad), sn = Sin(rotRad);
	CVector axX = (camRight * cs + camUp * sn) * radius;
	CVector axY = (-camRight * sn + camUp * cs) * radius;

	RwImVertexIndex *pIdx = nil;
	RwIm3DVertex *pVert = nil;
	RenderBuffer::StartStoring(6, 4, &pIdx, &pVert);
	SetTexturedFxVertex(&pVert[0], center - axX + axY, r, g, b, a, 0.0f, 0.0f);
	SetTexturedFxVertex(&pVert[1], center + axX + axY, r, g, b, a, 1.0f, 0.0f);
	SetTexturedFxVertex(&pVert[2], center - axX - axY, r, g, b, a, 0.0f, 1.0f);
	SetTexturedFxVertex(&pVert[3], center + axX - axY, r, g, b, a, 1.0f, 1.0f);
	pIdx[0] = 0; pIdx[1] = 1; pIdx[2] = 2;
	pIdx[3] = 1; pIdx[4] = 3; pIdx[5] = 2;
	RenderBuffer::StopStoring();
}

void
CAirExplosions::Render(void)
{
	bool bAny = false;
	for (int32 i = 0; i < MAX_AIR_EXPLOSIONS; i++) {
		if (s_aAirExplosions[i].bActive) { bAny = true; break; }
	}
	if (!bAny)
		return;

	void *prevZWrite = nil, *prevZTest = nil, *prevVtxAlpha = nil;
	void *prevFogEnable = nil, *prevFogColor = nil, *prevSrcBlend = nil;
	void *prevDestBlend = nil, *prevTexRaster = nil, *prevCullMode = nil;
	RwRenderStateGet(rwRENDERSTATEZWRITEENABLE, &prevZWrite);
	RwRenderStateGet(rwRENDERSTATEZTESTENABLE, &prevZTest);
	RwRenderStateGet(rwRENDERSTATEVERTEXALPHAENABLE, &prevVtxAlpha);
	RwRenderStateGet(rwRENDERSTATEFOGENABLE, &prevFogEnable);
	RwRenderStateGet(rwRENDERSTATEFOGCOLOR, &prevFogColor);
	RwRenderStateGet(rwRENDERSTATESRCBLEND, &prevSrcBlend);
	RwRenderStateGet(rwRENDERSTATEDESTBLEND, &prevDestBlend);
	RwRenderStateGet(rwRENDERSTATETEXTURERASTER, &prevTexRaster);
	RwRenderStateGet(rwRENDERSTATECULLMODE, &prevCullMode);

	RwRenderStateSet(rwRENDERSTATEZWRITEENABLE, (void*)FALSE);
	RwRenderStateSet(rwRENDERSTATEZTESTENABLE, (void*)TRUE);
	RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, (void*)TRUE);
	RwRenderStateSet(rwRENDERSTATEFOGENABLE, (void*)TRUE);
	RwRenderStateSet(rwRENDERSTATECULLMODE, (void*)rwCULLMODECULLNONE);

	uint32 nowMs     = CTimer::GetTimeInMilliseconds();
	CVector camPos   = TheCamera.GetPosition();
	CVector camRight = TheCamera.GetRight();
	CVector camUp    = TheCamera.GetUp();

	// =========================================================================
	// PASS 1: Volumetric Dark Smoke Clouds & Parabolic Wreckage Smoke Trails
	//         (SRCALPHA + INVSRCALPHA, Timecycle sky-fog color)
	// =========================================================================
	RwRenderStateSet(rwRENDERSTATESRCBLEND, (void*)rwBLENDSRCALPHA);
	RwRenderStateSet(rwRENDERSTATEDESTBLEND, (void*)rwBLENDINVSRCALPHA);
	RwRenderStateSet(rwRENDERSTATEFOGCOLOR,
		(void*)(uintptr)RWRGBALONG(CTimeCycle::GetFogRed(), CTimeCycle::GetFogGreen(), CTimeCycle::GetFogBlue(), 255));

	// Pass 1A: Untextured smooth-alpha tapered smoke ribbons behind arcing wreckage
	RwRenderStateSet(rwRENDERSTATETEXTURERASTER, nil);
	RenderBuffer::ClearRenderBuffer();
	for (int32 i = 0; i < MAX_AIR_EXPLOSIONS; i++) {
		const CAirExplosionSlot &ex = s_aAirExplosions[i];
		if (!ex.bActive)
			continue;
		uint32 ageMs = (nowMs >= ex.spawnMs) ? (nowMs - ex.spawnMs) : ex.totalLifeMs;
		float camDist = (ex.cloudCenter - camPos).Magnitude();
		float farBoost = 1.0f + Clamp((camDist - 250.0f) / 1600.0f, 0.0f, 0.85f);

		for (int32 d = 0; d < AIR_EXP_DEBRIS_COUNT; d++) {
			const CAirExpDebris &db = ex.debris[d];
			if (!db.bActive || db.trailCount < 2)
				continue;
			uint32 debAgeMs = (nowMs >= db.spawnMs) ? (nowMs - db.spawnMs) : db.lifeMs;
			float lifeLeft = 1.0f - Clamp((float)debAgeMs / (float)Max(1u, db.lifeMs), 0.0f, 1.0f);
			int32 nPts = db.trailCount;
			RwImVertexIndex *pIdx = nil;
			RwIm3DVertex *pVert = nil;
			RenderBuffer::StartStoring((nPts - 1) * 6, nPts * 2, &pIdx, &pVert);
			for (int32 k = 0; k < nPts; k++) {
				float frac = 1.0f - (float)k / (float)(nPts - 1);
				CVector segDir = (k + 1 < nPts) ? (db.trail[k] - db.trail[k + 1]) : (db.trail[k - 1] - db.trail[k]);
				CVector side = CrossProduct(segDir, camPos - db.trail[k]);
				if (side.MagnitudeSqr() > 0.0001f) side.Normalise(); else side = camRight;

				float halfW = (0.18f + 0.55f * (1.0f - frac)) * (0.55f + 0.45f * ex.scale) * farBoost;
				uint8 smkR = (uint8)(38.0f + 55.0f * frac * lifeLeft);
				uint8 smkG = (uint8)(36.0f + 26.0f * frac * lifeLeft);
				uint8 smkB = 38;
				uint8 smkA = (uint8)Clamp(175.0f * frac * lifeLeft, 0.0f, 185.0f);
				SetExhaustVertex(&pVert[k * 2 + 0], db.trail[k] - side * halfW, smkR, smkG, smkB, smkA);
				SetExhaustVertex(&pVert[k * 2 + 1], db.trail[k] + side * halfW, smkR, smkG, smkB, smkA);
			}
			for (int32 k = 0; k < nPts - 1; k++) {
				int32 v0 = k * 2;
				pIdx[k * 6 + 0] = v0;     pIdx[k * 6 + 1] = v0 + 1; pIdx[k * 6 + 2] = v0 + 2;
				pIdx[k * 6 + 3] = v0 + 1; pIdx[k * 6 + 4] = v0 + 3; pIdx[k * 6 + 5] = v0 + 2;
			}
			RenderBuffer::StopStoring();
		}
	}
	RenderBuffer::RenderStuffInBuffer();

	// Pass 1B: Alpha-masked gpCloudTex[4] ("cloudmasked") rolling dark smoke puffs with internal fire glow
	if (gpCloudTex[4]) {
		RwRenderStateSet(rwRENDERSTATETEXTURERASTER, RwTextureGetRaster(gpCloudTex[4]));
		RenderBuffer::ClearRenderBuffer();
		for (int32 i = 0; i < MAX_AIR_EXPLOSIONS; i++) {
			const CAirExplosionSlot &ex = s_aAirExplosions[i];
			if (!ex.bActive)
				continue;
			uint32 ageMs = (nowMs >= ex.spawnMs) ? (nowMs - ex.spawnMs) : ex.totalLifeMs;
			float uTotal = Clamp((float)ageMs / (float)Max(1u, ex.totalLifeMs), 0.0f, 1.0f);
			float camDist = (ex.cloudCenter - camPos).Magnitude();
			float nearFade = Clamp((camDist - 4.0f) / 14.0f, 0.0f, 1.0f);
			if (nearFade <= 0.02f)
				continue;
			float farBoost = 1.0f + Clamp((camDist - 250.0f) / 1600.0f, 0.0f, 0.85f);

			uint32 flashAgeMs = (nowMs >= ex.reFlashMs) ? (nowMs - ex.reFlashMs) : 9999;
			float innerGlow = Clamp(1.0f - (float)flashAgeMs / 750.0f, 0.0f, 1.0f);

			float smokeIn  = Clamp((float)ageMs / 160.0f, 0.0f, 1.0f);
			float smokeOut = 1.0f - Clamp((uTotal - 0.42f) / 0.58f, 0.0f, 1.0f);
			uint8 smkA = (uint8)Clamp(215.0f * smokeIn * smokeOut * nearFade, 0.0f, 220.0f);
			uint8 smkR = (uint8)(32.0f + 78.0f * innerGlow);
			uint8 smkG = (uint8)(33.0f + 34.0f * innerGlow);
			uint8 smkB = (uint8)(36.0f - 10.0f * innerGlow);

			for (int32 p = 0; p < ex.numPuffs; p++) {
				const CAirExpPuff &pf = ex.puffs[p];
				float expand = 0.72f + 1.45f * Sqrt(uTotal);
				EmitCameraBillboardQuad(ex.cloudCenter + pf.offset, camRight, camUp,
					pf.baseRadius * expand * farBoost, pf.rotRad, smkR, smkG, smkB, smkA);
			}
		}
		RenderBuffer::RenderStuffInBuffer();
	}

	// =========================================================================
	// PASS 2: Additive 3D Shockwave Ring, Boiling Blackbody Fireballs & Sparks
	//         (SRCALPHA + ONE, black fog)
	// =========================================================================
	RwRenderStateSet(rwRENDERSTATESRCBLEND, (void*)rwBLENDSRCALPHA);
	RwRenderStateSet(rwRENDERSTATEDESTBLEND, (void*)rwBLENDONE);
	RwRenderStateSet(rwRENDERSTATEFOGCOLOR, (void*)(uintptr)RWRGBALONG(0, 0, 0, 255));

	// Pass 2A: 3D Condensation Shockwave Ring + Molten Debris Sparks (untextured)
	RwRenderStateSet(rwRENDERSTATETEXTURERASTER, nil);
	RenderBuffer::ClearRenderBuffer();
	static const int32 kRingSegs = 24;
	for (int32 i = 0; i < MAX_AIR_EXPLOSIONS; i++) {
		const CAirExplosionSlot &ex = s_aAirExplosions[i];
		if (!ex.bActive)
			continue;
		uint32 ageMs = (nowMs >= ex.spawnMs) ? (nowMs - ex.spawnMs) : ex.totalLifeMs;
		float camDist = (ex.cloudCenter - camPos).Magnitude();
		float nearFade = Clamp((camDist - 4.0f) / 14.0f, 0.0f, 1.0f);
		float farBoost = 1.0f + Clamp((camDist - 250.0f) / 1600.0f, 0.0f, 0.85f);

		// 3D radial-feathered Prandtl-Glauert shockwave ring (0..420ms)
		if (ageMs < 420 && nearFade > 0.02f) {
			float uRing = (float)ageMs / 420.0f;
			float inv   = 1.0f - uRing;
			float ease  = 1.0f - inv * inv * inv;
			float midR  = (2.5f + 22.0f * ease) * ex.scale * farBoost;
			float bandW = (1.1f + 2.6f * uRing) * ex.scale * farBoost;
			uint8 peakA = (uint8)Clamp(195.0f * inv * inv * nearFade, 0.0f, 210.0f);

			if (peakA >= 4) {
				RwImVertexIndex *pIdx = nil;
				RwIm3DVertex *pVert = nil;
				RenderBuffer::StartStoring(kRingSegs * 12, kRingSegs * 3, &pIdx, &pVert);
				for (int32 s = 0; s < kRingSegs; s++) {
					float a = (TWOPI * (float)s) / (float)kRingSegs;
					CVector radial = ex.shockRight * Cos(a) + ex.shockFwd * Sin(a);
					SetExhaustVertex(&pVert[s * 3 + 0], ex.origin + radial * Max(0.1f, midR - bandW), 200, 225, 255, 0);
					SetExhaustVertex(&pVert[s * 3 + 1], ex.origin + radial * midR,                    245, 250, 255, peakA);
					SetExhaustVertex(&pVert[s * 3 + 2], ex.origin + radial * (midR + bandW),          255, 215, 165, 0);
				}
				int32 w = 0;
				for (int32 s = 0; s < kRingSegs; s++) {
					int32 nx = (s + 1) % kRingSegs;
					int32 c0 = s * 3, n0 = nx * 3;
					pIdx[w++] = c0;     pIdx[w++] = c0 + 1; pIdx[w++] = n0 + 1;
					pIdx[w++] = c0;     pIdx[w++] = n0 + 1; pIdx[w++] = n0;
					pIdx[w++] = c0 + 1; pIdx[w++] = c0 + 2; pIdx[w++] = n0 + 2;
					pIdx[w++] = c0 + 1; pIdx[w++] = n0 + 2; pIdx[w++] = n0 + 1;
				}
				RenderBuffer::StopStoring();
			}
		}

		// Incandescent molten heads on flying wreckage / shrapnel
		for (int32 d = 0; d < AIR_EXP_DEBRIS_COUNT; d++) {
			const CAirExpDebris &db = ex.debris[d];
			if (!db.bActive)
				continue;
			uint32 debAgeMs = (nowMs >= db.spawnMs) ? (nowMs - db.spawnMs) : db.lifeMs;
			float uDeb = Clamp((float)debAgeMs / (float)Max(1u, db.lifeMs), 0.0f, 1.0f);
			float flk  = 0.75f + 0.25f * Sin(db.phase + (float)nowMs * 0.045f);
			uint8 eR, eG, eB, eA;
			EvalDetonationFireColor(uDeb * 0.85f, eR, eG, eB, eA);
			eA = (uint8)(eA * flk);
			if (eA < 8)
				continue;

			CVector tailEnd = (db.trailCount >= 2 && (db.pos - db.trail[1]).MagnitudeSqr() > 0.04f)
				? db.trail[1] : ((db.trailCount >= 3) ? db.trail[2] : (db.pos - db.vel * 0.035f));
			CVector seg = db.pos - tailEnd;
			CVector side = CrossProduct(seg, camPos - db.pos);
			if (side.MagnitudeSqr() > 0.0001f) side.Normalise(); else side = camRight;
			float sparkW = (0.16f + 0.14f * ex.scale) * farBoost;

			RwImVertexIndex *pIdx = nil;
			RwIm3DVertex *pVert = nil;
			RenderBuffer::StartStoring(6, 4, &pIdx, &pVert);
			SetExhaustVertex(&pVert[0], db.pos  - side * sparkW,        255, 250, 225, eA);
			SetExhaustVertex(&pVert[1], db.pos  + side * sparkW,        255, 250, 225, eA);
			SetExhaustVertex(&pVert[2], tailEnd - side * sparkW * 0.3f, eR,  eG,  eB,  0);
			SetExhaustVertex(&pVert[3], tailEnd + side * sparkW * 0.3f, eR,  eG,  eB,  0);
			pIdx[0] = 0; pIdx[1] = 1; pIdx[2] = 2;
			pIdx[3] = 1; pIdx[4] = 3; pIdx[5] = 2;
			RenderBuffer::StopStoring();
		}
	}
	RenderBuffer::RenderStuffInBuffer();

	// Pass 2B: Boiling Blackbody Fireball Cluster using gpCloudTex[3] ("cloudhilit")
	RwTexture *pFireTex = gpCloudTex[3] ? gpCloudTex[3] : gpCoronaTexture[0];
	if (pFireTex) {
		RwRenderStateSet(rwRENDERSTATETEXTURERASTER, RwTextureGetRaster(pFireTex));
		RenderBuffer::ClearRenderBuffer();
		for (int32 i = 0; i < MAX_AIR_EXPLOSIONS; i++) {
			const CAirExplosionSlot &ex = s_aAirExplosions[i];
			if (!ex.bActive)
				continue;
			uint32 ageMs = (nowMs >= ex.spawnMs) ? (nowMs - ex.spawnMs) : ex.totalLifeMs;
			uint32 subAgeMs = (nowMs >= ex.reFlashMs) ? (nowMs - ex.reFlashMs) : ageMs;
			if (ageMs >= ex.fireLifeMs && subAgeMs >= 520)
				continue;

			float camDist = (ex.cloudCenter - camPos).Magnitude();
			float nearFade = Clamp((camDist - 4.0f) / 14.0f, 0.0f, 1.0f);
			if (nearFade <= 0.02f)
				continue;
			float farBoost = 1.0f + Clamp((camDist - 250.0f) / 1600.0f, 0.0f, 0.85f);

			float uFire = (float)ageMs / (float)Max(1u, ex.fireLifeMs);
			if (subAgeMs < ageMs && subAgeMs < 520)
				uFire = Min(uFire, (float)subAgeMs / 520.0f * 0.78f + 0.10f);

			for (int32 p = 0; p < ex.numPuffs; p++) {
				const CAirExpPuff &pf = ex.puffs[p];
				float uLobe = Clamp((uFire - pf.fireDelay01) / (1.0f - pf.fireDelay01), 0.0f, 1.0f);
				if (uLobe <= 0.0f || uLobe >= 1.0f)
					continue;
				uint8 fR, fG, fB, fA;
				EvalDetonationFireColor(uLobe, fR, fG, fB, fA);
				fA = (uint8)(fA * nearFade);

				float fireExpand = 0.45f + 0.92f * Sin(Min(1.0f, uLobe * 1.35f) * HALFPI);
				EmitCameraBillboardQuad(ex.cloudCenter + pf.offset * 0.78f, camRight, camUp,
					pf.baseRadius * fireExpand * farBoost, -pf.rotRad * 1.25f, fR, fG, fB, fA);
			}
		}
		RenderBuffer::RenderStuffInBuffer();
	}

	RwRenderStateSet(rwRENDERSTATECULLMODE, prevCullMode);
	RwRenderStateSet(rwRENDERSTATETEXTURERASTER, prevTexRaster);
	RwRenderStateSet(rwRENDERSTATEDESTBLEND, prevDestBlend);
	RwRenderStateSet(rwRENDERSTATESRCBLEND, prevSrcBlend);
	RwRenderStateSet(rwRENDERSTATEFOGCOLOR, prevFogColor);
	RwRenderStateSet(rwRENDERSTATEFOGENABLE, prevFogEnable);
	RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, prevVtxAlpha);
	RwRenderStateSet(rwRENDERSTATEZTESTENABLE, prevZTest);
	RwRenderStateSet(rwRENDERSTATEZWRITEENABLE, prevZWrite);
}

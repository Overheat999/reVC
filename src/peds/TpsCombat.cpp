#include "common.h"
#include "TpsCombat.h"

#ifdef MODERN_TPS_COMBAT
#include "AirUnitMgr.h"
#include "Camera.h"
#include "CutsceneMgr.h"
#include "DMAudio.h"
#include "Frontend.h"
#include "General.h"
#include "ModelIndices.h"
#include "Pad.h"
#include "PlayerInfo.h"
#include "PlayerPed.h"
#include "Replay.h"
#include "SpecialFX.h"
#include "Timer.h"
#include "Vehicle.h"
#include "World.h"
#include "main.h"
#include "soundlist.h"

CTpsCombatState gTpsCombat;
CTpsCombatPrefs gTpsPrefs;

const CTpsWeaponTuning *
GetTpsWeaponTuning(eWeaponType weapon)
{
	static const CTpsWeaponTuning colt = {TPS_CAM_LIGHT, false, false, 1.65f, .55f, 1.10f, .42f, 3.80f, .45f, .38f, .12f};
	static const CTpsWeaponTuning python = {TPS_CAM_LIGHT, false, false, 1.55f, .35f, 1.35f, 1.40f, 4.50f, .35f, 1.35f, .25f};
	static const CTpsWeaponTuning tec9 = {TPS_CAM_LIGHT, false, false, 1.65f, 1.05f, 1.65f, .2f, 3.5f, .56f, .32f, .24f};
	static const CTpsWeaponTuning uzi = {TPS_CAM_LIGHT, false, false, 1.65f, .86f, 1.4f, .115f, 3.2f, .54f, .27f, .2f};
	static const CTpsWeaponTuning ingram = {TPS_CAM_LIGHT, false, false, 1.65f, .78f, 1.35f, .13f, 3.0f, .54f, .25f, .21f};
	static const CTpsWeaponTuning mp5 = {TPS_CAM_LIGHT, false, false, 1.55f, .6f, 1.2f, .12f, 2.65f, .48f, .24f, .14f};
	static const CTpsWeaponTuning shotgun = {TPS_CAM_LIGHT, true, false, 1.38f, 3.60f, .85f, .90f, 6.00f, .72f, 1.45f, .30f};
	static const CTpsWeaponTuning spas = {TPS_CAM_LIGHT, true, false, 1.38f, 4.10f, .90f, .90f, 6.20f, .72f, 1.45f, .30f};
	static const CTpsWeaponTuning stubby = {TPS_CAM_LIGHT, true, false, 1.38f, 4.80f, .95f, .90f, 6.80f, .76f, 1.45f, .30f};
	static const CTpsWeaponTuning ruger = {TPS_CAM_RIFLE, false, false, 1.35f, .44f, 1.5f, .2f, 3.0f, .4f, .52f, .21f};
	static const CTpsWeaponTuning m4 = {TPS_CAM_RIFLE, false, false, 1.35f, .36f, 1.45f, .14f, 2.9f, .38f, .36f, .14f};
	static const CTpsWeaponTuning m60 = {TPS_CAM_HEAVY, false, true, .90f, .8f, 1.8f, .23f, 3.9f, .52f, .48f, .25f};
	static const CTpsWeaponTuning minigun = {TPS_CAM_HEAVY, false, true, .90f, .9f, 1.8f, .06f, 4.2f, .52f, .14f, .16f};
	static const CTpsWeaponTuning flamethrower = {TPS_CAM_HEAVY, false, true, .90f, 0, 0, 0, 0, 0, 0, 0};
	static const CTpsWeaponTuning m249 = {TPS_CAM_HEAVY, false, false, 1.08f, .62f, 1.55f, .13f, 3.7f, .44f, .25f, .19f};
	static const CTpsWeaponTuning m16a1 = {TPS_CAM_RIFLE, false, false, 1.32f, .48f, 1.55f, .23f, 3.6f, .4f, .34f, .18f};
	switch(weapon) {
	case WEAPONTYPE_COLT45: return &colt;
	case WEAPONTYPE_PYTHON: return &python;
	case WEAPONTYPE_TEC9: return &tec9;
	case WEAPONTYPE_UZI: return &uzi;
	case WEAPONTYPE_SILENCED_INGRAM: return &ingram;
	case WEAPONTYPE_MP5: return &mp5;
	case WEAPONTYPE_SHOTGUN: return &shotgun;
	case WEAPONTYPE_SPAS12_SHOTGUN: return &spas;
	case WEAPONTYPE_STUBBY_SHOTGUN: return &stubby;
	case WEAPONTYPE_RUGER: return &ruger;
	case WEAPONTYPE_M4: return &m4;
	case WEAPONTYPE_M249: return &m249;
	case WEAPONTYPE_M16A1: return &m16a1;
	case WEAPONTYPE_M60: return &m60;
	case WEAPONTYPE_MINIGUN: return &minigun;
	case WEAPONTYPE_FLAMETHROWER: return &flamethrower;
	default: return nil;
	}
}

bool
IsTpsGameplay()
{
	return !CTimer::GetIsPaused() && !CReplay::IsPlayingBack() && !CCutsceneMgr::IsRunning()
		&& !CCutsceneMgr::IsCutsceneProcessing()
		&& !FrontEndMenuManager.GetIsMenuActive() && !TheCamera.WorldViewerBeingUsed
		&& TheCamera.WhoIsInControlOfTheCamera == CAMCONTROL_GAME && !TheCamera.m_WideScreenOn;
}

bool
IsModernTpsActive(CPlayerPed *player)
{
	if(!player || player != FindPlayerPed() || !IsTpsGameplay() || player->InVehicle() || player->EnteringCar()
		|| player->m_attachedTo || !player->IsPedInControl()
		|| CWorld::Players[CWorld::PlayerInFocus].IsPlayerInRemoteMode()
		|| player->m_nSelectedWepSlot != player->m_currentWeapon || player->m_pPointGunAt || player->m_bHasLockOnTarget
		|| !GetTpsWeaponTuning(player->GetWeapon()->m_eWeaponType) || TheCamera.Using1stPersonWeaponMode())
		return false;

	const CCam &cam = TheCamera.Cams[TheCamera.ActiveCam];
	CPad *pad = CPad::GetPad(0);
	if(cam.Mode != CCam::MODE_FOLLOWPED || cam.CamTargetEntity != player || !CCamera::m_bUseMouse3rdPerson
		|| !pad || pad->ArePlayerControlsDisabled() || pad->GetLookBehindForPed())
		return false;

	switch(player->m_nPedState) {
	case PED_NONE: case PED_IDLE: case PED_FLEE_POS: case PED_FLEE_ENTITY: case PED_ATTACK: case PED_AIM_GUN:
		return true;
	default:
		return false;
	}
}

bool
IsInTpsCombatStrafe(CPlayerPed *player)
{
	return IsModernTpsActive(player) && (CPad::GetPad(0)->GetTarget() || CPad::GetPad(0)->GetWeapon() || gTpsCombat.hold > 0.0f);
}

bool
IsTpsHeavyFireStance(CPlayerPed *player)
{
	const CTpsWeaponTuning *tuning = GetTpsWeaponTuning(player->GetWeapon()->m_eWeaponType);
	CPad *pad = CPad::GetPad(0);
	return tuning && tuning->stationaryFire
		&& (pad->GetTarget() || pad->GetWeapon() || player->m_nPedState == PED_ATTACK);
}

void
ResetTpsCamera()
{
	gTpsCombat.aimBlend = gTpsCombat.recoilPitch = gTpsCombat.recoilYaw = gTpsCombat.killFov = gTpsCombat.shoulder = 0.0f;
	gTpsCombat.smoothRemainBeta = gTpsCombat.smoothRemainAlpha = 0.0f;
	TheCamera.m_f3rdPersonCHairMultX = .53f;
	TheCamera.m_f3rdPersonCHairMultY = .40f;
}

void
ReleaseTpsAim(CPlayerPed *player)
{
	if(!gTpsCombat.ownsAimFlags && !gTpsCombat.ownsAimPose)
		return;

	if(player && player != FindPlayerPed())
		return;
	if(player && !player->m_pPointGunAt && !player->m_bHasLockOnTarget
		&& !player->m_pLookTarget && !player->m_pSeekTarget) {
		if(player->m_nPedState == PED_ATTACK)
			return;
		const bool ownLook = gTpsCombat.ownsAimFlags
			&& player->m_fLookDirection == gTpsCombat.aimFlagsHeading;
		if(gTpsCombat.ownsAimPose && player->m_nPedState == PED_AIM_GUN) {
			player->ClearPointGunPose(!ownLook);
		} else if(ownLook) {
			player->ClearLookFlag();
			player->ClearAimFlag();
		}
	}

	gTpsCombat.ownsAimPose = false;
	gTpsCombat.ownsAimFlags = false;
}

void
UpdateTpsPlayer(CPlayerPed *player, bool advanceTimers)
{
	if(!IsModernTpsActive(player)) {
		ReleaseTpsAim(player);
		gTpsCombat.hold = gTpsCombat.bloom = gTpsCombat.bloomHold = 0.0f;
		ResetTpsCamera();
		return;
	}
	if(!advanceTimers)
		return;
	const float dt = CTimer::GetTimeStepInSeconds();
	CPad *pad = CPad::GetPad(0);
	gTpsCombat.hold = (pad->GetTarget() || pad->GetWeapon()) ? .35f : Max(0.0f, gTpsCombat.hold - dt);
	const float recovery = Max(0.0f, dt - gTpsCombat.bloomHold);
	gTpsCombat.bloomHold = Max(0.0f, gTpsCombat.bloomHold - dt);
	gTpsCombat.bloom = Max(0.0f, gTpsCombat.bloom - 5.5f * recovery);
}

float
TpsSpread(CPlayerPed *player)
{
	const CTpsWeaponTuning *tuning = GetTpsWeaponTuning(player->GetWeapon()->m_eWeaponType);
	if(!tuning || tuning->maxSpread == 0.0f)
		return 0.0f;
	const float move = Clamp(player->m_vecMoveSpeed.Magnitude2D() / .16f, 0.0f, 1.25f);
	const float ads = 1.0f + (tuning->adsMult - 1.0f) * gTpsCombat.aimBlend;
	return Clamp((tuning->baseSpread + tuning->moveSpread * move + gTpsCombat.bloom) * ads
		* (player->bIsDucking ? .65f : 1.0f), .12f, tuning->maxSpread);
}

void
TpsFireKick(CPlayerPed *player)
{
	const CTpsWeaponTuning *tuning = player ? GetTpsWeaponTuning(player->GetWeapon()->m_eWeaponType) : nil;
	if(!tuning || tuning->maxSpread == 0.0f)
		return;
	const float brace = 1.0f - .30f * gTpsCombat.aimBlend;
	gTpsCombat.lastKickFrame = CTimer::GetFrameCounter();
	gTpsCombat.bloom = Min(tuning->maxSpread, gTpsCombat.bloom + tuning->bloom);
	const int slot = player->GetWeapon()->GetInfo()->m_nWeaponSlot;
	if(slot == WEAPONSLOT_SUBMACHINEGUN || slot == WEAPONSLOT_RIFLE || slot == WEAPONSLOT_HEAVY) {
		// UpdateTpsPlayer advances the timer later in the firing frame.
		gTpsCombat.bloomHold = .18f + CTimer::GetTimeStepInSeconds();
	}
	gTpsCombat.recoilPitch = Min(DEGTORAD(7.0f), gTpsCombat.recoilPitch + DEGTORAD(tuning->pitchKick * brace));
	gTpsCombat.recoilYaw = Clamp(gTpsCombat.recoilYaw
		+ DEGTORAD(CGeneral::GetRandomNumberInRange(-tuning->yawKick, tuning->yawKick) * brace), -DEGTORAD(3.0f), DEGTORAD(3.0f));
}

bool
TpsViewWindow(float &x, float &y)
{
	const RwV2d *view = Scene.camera ? RwCameraGetViewWindow(Scene.camera) : nil;
	if(!view || !(view->x > 0.0f && view->y > 0.0f))
		return false;
	x = view->x;
	y = view->y;
	return true;
}

static RwMatrix *
TpsRenderedCameraMatrix()
{
	RwFrame *frame = Scene.camera ? RwCameraGetFrame(Scene.camera) : nil;
	return frame ? RwFrameGetLTM(frame) : nil;
}

static bool
TpsAimDirection(RwMatrix *camera, CVector &direction)
{
	float x, y;
	if(!camera || !TpsViewWindow(x, y))
		return false;
	const CVector front = *RwMatrixGetAt(camera);
	const CVector up = *RwMatrixGetUp(camera);
	CVector right = CrossProduct(front, up);
	if(right.MagnitudeSqr() < .001f)
		return false;
	right.Normalise();
	direction = front + right * ((TheCamera.m_f3rdPersonCHairMultX - .5f) * 2.0f * x)
		+ up * ((.5f - TheCamera.m_f3rdPersonCHairMultY) * 2.0f * y);
	direction.Normalise();
	return true;
}

bool
TpsAimRay(const CVector &muzzle, CVector &bridge, CVector &direction)
{
	RwMatrix *matrix = TpsRenderedCameraMatrix();
	if(!TpsAimDirection(matrix, direction))
		return false;
	const CVector camera = *RwMatrixGetPos(matrix);
	bridge = camera + direction * DotProduct(muzzle - camera, direction);
	return true;
}

void
GetTpsAimAngles(float &heading, float &pitch)
{
	CVector direction;
	if(TpsAimDirection(TpsRenderedCameraMatrix(), direction)) {
		heading = direction.Heading();
		pitch = -Asin(Clamp(direction.z, -1.0f, 1.0f));
	} else {
		heading = TheCamera.Cams[TheCamera.ActiveCam].Front.Heading();
		pitch = TheCamera.Find3rdPersonQuickAimPitch();
	}
}

CVector
TpsConeDirection(const CVector &direction, float spread)
{
	const float radius = Tan(DEGTORAD(spread)) * Sqrt(CGeneral::GetRandomNumberInRange(0.0f, 1.0f));
	const float angle = CGeneral::GetRandomNumberInRange(0.0f, TWOPI);
	CVector right = CrossProduct(direction, Abs(direction.z) < .99f ? CVector(0.0f, 0.0f, 1.0f) : CVector(0.0f, 1.0f, 0.0f));
	right.Normalise();
	CVector ray = direction + right * (radius * Cos(angle)) + CrossProduct(right, direction) * (radius * Sin(angle));
	ray.Normalise();
	return ray;
}

bool
IsFixedWingFlightHudVehicle(CVehicle *vehicle)
{
	if(!vehicle || vehicle->GetModelIndex() == MI_RCBARON)
		return false;
	if(CVehicle::GetAircraftSpec(vehicle))
		return true;
	return vehicle->IsRealPlane();
}

bool
IsTpsAirVehicle(CVehicle *vehicle)
{
	return IsFixedWingFlightHudVehicle(vehicle) || vehicle->IsHeli() || vehicle->IsPlane() || vehicle->IsRealHeli()
		|| CVehicle::GetHeliSpec(vehicle)
#ifdef AIR_UNIT_MANAGER
		|| CAirUnitMgr::IsManagedVehicle(vehicle)
#endif
		;
}

bool
IsPlayerFixedWingShooter(CEntity *shooter)
{
	CVehicle *vehicle = FindPlayerVehicle();
	return vehicle && shooter == vehicle && vehicle->pDriver == FindPlayerPed() && IsFixedWingFlightHudVehicle(vehicle);
}

bool
CanShowTpsFeedback()
{
	CPlayerPed *player = FindPlayerPed();
	if(!player || !IsTpsGameplay() || CWorld::Players[CWorld::PlayerInFocus].IsPlayerInRemoteMode()
		|| TheCamera.Cams[TheCamera.ActiveCam].Mode == CCam::MODE_CAMERA || TheCamera.PlayerWeaponMode.Mode == CCam::MODE_CAMERA)
		return false;
	CVehicle *vehicle = FindPlayerVehicle();
	return !player->InVehicle() || (vehicle && vehicle->pDriver == player && !IsFixedWingFlightHudVehicle(vehicle));
}

static struct {
	eTpsHitMarker type;
	float time;
	float soundCooldown;
	bool pendingSound;
	bool worldSpace;
	CVector position;
} hitMarker;

static const CVector *tpsGunImpact;

ScopedTpsGunImpact::ScopedTpsGunImpact(const CVector *impact)
	: previousImpact(tpsGunImpact)
{
	tpsGunImpact = impact;
}

ScopedTpsGunImpact::~ScopedTpsGunImpact()
{
	tpsGunImpact = previousImpact;
}

static float
HitMarkerDuration(eTpsHitMarker type)
{
	return type == TPS_HEADSHOT ? .30f : type == TPS_KILL ? .24f : .12f;
}

static bool
UseTpsWorldHitMarker()
{
	CVehicle *vehicle = FindPlayerVehicle();
	return vehicle && vehicle->pDriver == FindPlayerPed() && !IsFixedWingFlightHudVehicle(vehicle);
}

void
QueueTpsHitMarker(eTpsHitMarker type, const CVector *impact)
{
	if(!CanShowTpsFeedback())
		return;

	const bool worldSpace = UseTpsWorldHitMarker();
	if(worldSpace != IsTpsVehicleGunSource())
		return;
	if(hitMarker.type != TPS_HIT_NONE && hitMarker.worldSpace != worldSpace)
		ClearTpsHitMarkers();
	if(hitMarker.worldSpace == worldSpace && hitMarker.time > 0.0f && type < hitMarker.type)
		return;
	if(worldSpace) {
		if(!impact)
			impact = tpsGunImpact;
		if(!impact)
			return;
		hitMarker.position = *impact;
	}
	hitMarker.worldSpace = worldSpace;
	hitMarker.type = type;
	hitMarker.time = HitMarkerDuration(type);
	hitMarker.pendingSound = true;
	if(type >= TPS_KILL && IsModernTpsActive(FindPlayerPed())) {
		if(gTpsPrefs.fovPulse)
			gTpsCombat.killFov = type == TPS_HEADSHOT ? -1.40f : -.55f;
		if(gTpsPrefs.killShake)
			CPad::GetPad(0)->StartShake(70, type == TPS_HEADSHOT ? 42 : 24);
	}
}

void
ClearTpsHitMarkers()
{
	hitMarker = {};
	gTpsCombat.killFov = 0.0f;
}

void
UpdateTpsHitMarkers(float dt)
{
	if(!CanShowTpsFeedback() || (hitMarker.type != TPS_HIT_NONE
		&& hitMarker.worldSpace != UseTpsWorldHitMarker())) {
		ClearTpsHitMarkers();
		return;
	}
	hitMarker.soundCooldown = Max(0.0f, hitMarker.soundCooldown - dt);
	if(hitMarker.time > 0.0f && hitMarker.pendingSound && hitMarker.soundCooldown == 0.0f) {
		if(gTpsPrefs.hitSound) {
			const uint16 sound = hitMarker.type == TPS_HEADSHOT ? SOUND_FRONTEND_RADIO_TURN_ON
				: hitMarker.type == TPS_KILL ? SOUND_CLOCK_TICK : SOUND_FRONTEND_RADIO_TURN_OFF;
			DMAudio.PlayFrontEndSound(sound, 0);
		}
		hitMarker.pendingSound = false;
		hitMarker.soundCooldown = .045f;
	}
	hitMarker.time = Max(0.0f, hitMarker.time - dt);
}

eTpsHitMarker
ReadTpsHitMarker(float &alpha, bool &worldSpace, CVector &position)
{
	if(hitMarker.time <= 0.0f || !CanShowTpsFeedback() || hitMarker.worldSpace != UseTpsWorldHitMarker())
		return TPS_HIT_NONE;
	alpha = Min(1.0f, hitMarker.time / .07f);
	worldSpace = hitMarker.worldSpace;
	if(worldSpace)
		position = hitMarker.position;
	return hitMarker.type;
}

void
ResetTpsCombat()
{
	gTpsCombat = {};
	ResetTpsCamera();
	ClearTpsHitMarkers();
}

static CEntity *tpsGunSource;
static CEntity *tpsGunVehicle;

ScopedTpsGunSource::ScopedTpsGunSource(CEntity *shooter, bool driverAlias)
	: previousSource(tpsGunSource), previousVehicle(tpsGunVehicle)
{
	tpsGunSource = tpsGunVehicle = nil;
	CPlayerPed *player = FindPlayerPed();
	if(!shooter || !player)
		return;

	if(!driverAlias && shooter == player && !player->InVehicle()) {
		tpsGunSource = player;
	} else if(shooter == FindPlayerVehicle() && shooter->IsVehicle()
		&& static_cast<CVehicle *>(shooter)->pDriver == player) {
		tpsGunVehicle = shooter;
		if(!IsPlayerFixedWingShooter(shooter))
			tpsGunSource = driverAlias ? static_cast<CEntity *>(player) : shooter;
	}
}

ScopedTpsGunSource::~ScopedTpsGunSource()
{
	tpsGunSource = previousSource;
	tpsGunVehicle = previousVehicle;
}

bool
IsTpsAttributedGunSource(const CEntity *source)
{
	return source && source == tpsGunSource;
}

bool
IsTpsVehicleGunSource()
{
	return tpsGunVehicle != nil;
}

bool
CanReportTpsVehicleDamage(CVehicle *vehicle)
{
	const int16 model = vehicle->GetModelIndex();
	const bool fixedWing = IsFixedWingFlightHudVehicle(vehicle) || model == MI_SKIMMER
		|| (vehicle->IsPlane() && model != MI_CHOPPER);
	// Legacy CHeli traffic/mission actors have an implicit crew, not vehicle seat peds.
	const bool seatBasedHeli = !vehicle->IsHeli() && (vehicle->IsRealHeli()
		|| CVehicle::GetHeliSpec(vehicle)
	);
	if(IsTpsVehicleGunSource() || (!fixedWing && !seatBasedHeli) || vehicle->pDriver)
		return true;
	for(const CPed *passenger : vehicle->pPassengers)
		if(passenger)
			return true;
	return false;
}

bool
IsTpsGunDamageMethod(eWeaponType method)
{
	return (method != WEAPONTYPE_FLAMETHROWER && GetTpsWeaponTuning(method))
		|| method == WEAPONTYPE_HELICANNON || method == WEAPONTYPE_UZI_DRIVEBY;
}

void
ReportTpsPedDamage(CPed *ped, CEntity *source, eWeaponType method, float before, bool headshot)
{
	if(ped == FindPlayerPed() || !IsTpsAttributedGunSource(source) || !IsTpsGunDamageMethod(method))
		return;
	if(ped->DyingOrDead() || ped->m_bKillRegistered)
		QueueTpsHitMarker(headshot ? TPS_HEADSHOT : TPS_KILL);
	else if(ped->m_fHealth + ped->m_fArmour < before - .01f)
		QueueTpsHitMarker(TPS_HIT);
}

void
ReportTpsVehicleWreck(CVehicle *vehicle, CEntity *source, bool firstWreck)
{
	if(firstWreck && vehicle != FindPlayerVehicle() && IsTpsAttributedGunSource(source)
		&& CanReportTpsVehicleDamage(vehicle))
		QueueTpsHitMarker(TPS_KILL);
}

void
ReportTpsFighterVehicleDamage(CEntity *shooter, CVehicle *vehicle, eWeaponType method, float before)
{
#ifdef FIGHTER_MISSILES
	if(shooter != tpsGunVehicle || !IsTpsGunDamageMethod(method) || !IsPlayerFixedWingShooter(shooter)
		|| vehicle == shooter || before <= 0.0f || vehicle->m_fHealth >= before - .01f)
		return;
	const bool destroyed = vehicle->GetStatus() == STATUS_WRECKED || vehicle->m_fHealth <= 0.0f
		|| (IsTpsAirVehicle(vehicle) && before >= 250.0f && vehicle->m_fHealth < 250.0f);
	CFighterMissiles::ReportHitFeedback(static_cast<CVehicle *>(shooter), destroyed ? FIGHTER_HIT_DESTROYED : FIGHTER_HIT_DAMAGE);
#else
	(void)shooter;
	(void)vehicle;
	(void)method;
	(void)before;
#endif
}
#endif

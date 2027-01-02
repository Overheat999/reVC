#include "common.h"
#include "NpcCombatAI.h"
#include "TpsCombat.h"

#include "Weapon.h"
#include "AnimBlendAssociation.h"
#include "AudioManager.h"
#include "BulletInfo.h"
#include "Camera.h"
#include "Coronas.h"
#include "DMAudio.h"
#include "Explosion.h"
#include "General.h"
#include "Glass.h"
#include "GroundVehicleMgr.h"
#include "Heli.h"
#include "ModelIndices.h"
#include "Object.h"
#include "Pad.h"
#include "Particle.h"
#include "Plane.h"
#include "Ped.h"
#include "PointLights.h"
#include "Pools.h"
#include "ProjectileInfo.h"
#include "Replay.h"
#include "RpAnimBlend.h"
#include "SellerTruck.h"
#include "ShotInfo.h"
#include "SpecialFX.h"
#include "Stats.h"
#include "TempColModels.h"
#include "Timer.h"
#include "CombatClock.h"
#include "Automobile.h"
#include "AirUnitMgr.h"
#include "Boat.h"
#include "VehicleWeaponMgr.h"
#include "WaterLevel.h"
#include "WeaponInfo.h"
#include "World.h"
#include "SurfaceTable.h"
#include "Bike.h"
#include "Glass.h"
#include "Sprite.h"
#include "Pickups.h"
#include "SaveBuf.h"

float fReloadAnimSampleFraction[5] = {  0.5f,  0.7f,  0.75f,  0.75f,  0.7f };
float fSeaSparrowAimingAngle = 10.0f;
float fHunterAimingAngle = 30.0f;
float fPlayerAimScaleDist = 5.0f; 
float fPlayerAimScale = 2.5f;

bool CWeapon::bPhotographHasBeenTaken;

#ifdef SECUROM
int32 sniperPirateCheck = 0x00797743; // 'Cwy\0' ???
#endif

#ifdef FREE_CAM
static bool
Find3rdPersonCamTargetVectorFromCachedVectors(float dist, CVector pos, CVector& source, CVector& target, CVector camSource, CVector camFront, CVector camUp)
{
	if (CPad::GetPad(0)->GetLookBehindForPed()) {
		source = pos;
		target = dist * FindPlayerPed()->GetForward() + source;
		return false;
	} else {
		float angleX = DEGTORAD((CCamera::m_f3rdPersonCHairMultX - 0.5f) * 1.8f * 0.5f * TheCamera.Cams[TheCamera.ActiveCam].FOV * CDraw::GetAspectRatio());
		float angleY = DEGTORAD((0.5f - CCamera::m_f3rdPersonCHairMultY) * 1.8f * 0.5f * TheCamera.Cams[TheCamera.ActiveCam].FOV);
		source = camSource;
		target = camFront;
		target += camUp * Tan(angleY);
		target += CrossProduct(camFront, camUp) * Tan(angleX);
		target.Normalise();
		source += DotProduct(pos - source, target) * target;
		target = dist * target + source;
		return true;
	}
}
#endif

CWeaponInfo *
CWeapon::GetInfo()
{
	CWeaponInfo *info = CWeaponInfo::GetWeaponInfo(m_eWeaponType);
	ASSERT(info!=nil);
	return info;
}

CWeapon::CWeapon(eWeaponType type, int32 ammo)
{
	m_eWeaponType = type;
	m_eWeaponState = WEAPONSTATE_READY;
	m_nAmmoTotal = Min(ammo, 99999);
	m_nAmmoInClip = 0;
	Reload();
	m_nTimer = 0;
	m_bAddRotOffset = false;
}

void
CWeapon::InitialiseWeapons(void)
{
	CWeaponInfo::Initialise();
	CShotInfo::Initialise();
	CExplosion::Initialise();
	CProjectileInfo::Initialise();
	CBulletInfo::Initialise();
	bPhotographHasBeenTaken = false;
}

void
CWeapon::ShutdownWeapons(void)
{
	CWeaponInfo::Shutdown();
	CShotInfo::Shutdown();
	CExplosion::Shutdown();
	CProjectileInfo::Shutdown();
	CBulletInfo::Shutdown();
}

void
CWeapon::UpdateWeapons(void)
{
	if (CReplay::IsPlayingBack())
		return;
	CShotInfo::Update();
	CExplosion::Update();
	CProjectileInfo::Update();
	CBulletInfo::Update();
}


void
CWeapon::Initialise(eWeaponType type, int32 ammo)
{
	m_driveByPhase = 0;
	m_driveByTopOff = false;
	m_reloadPose = 0;
	m_eWeaponType = type;
	m_eWeaponState = WEAPONSTATE_READY;
	m_nAmmoTotal = Min(ammo, 99999);
	m_nAmmoInClip = 0;
	Reload();
	m_nTimer = 0;
	AddModelRefs();
}

void
CWeapon::AddModelRefs(void) const
{
	int32 modelId = CWeaponInfo::GetWeaponInfo(m_eWeaponType)->m_nModelId;
	int32 model2Id = CWeaponInfo::GetWeaponInfo(m_eWeaponType)->m_nModel2Id;
	
	if ( modelId != -1 )
		CModelInfo::GetModelInfo(modelId)->AddRef();
	if ( model2Id != -1 )
		CModelInfo::GetModelInfo(model2Id)->AddRef();
}

void
CWeapon::Shutdown()
{
	int32 modelId = CWeaponInfo::GetWeaponInfo(m_eWeaponType)->m_nModelId;
	if (modelId != -1)
		CModelInfo::GetModelInfo(modelId)->RemoveRef();

	int32 model2Id = CWeaponInfo::GetWeaponInfo(m_eWeaponType)->m_nModel2Id;
	if (model2Id != -1)
		CModelInfo::GetModelInfo(model2Id)->RemoveRef();

	m_eWeaponType = WEAPONTYPE_UNARMED;
	m_eWeaponState = WEAPONSTATE_READY;
	m_nAmmoInClip = 0;
	m_nAmmoTotal = 0;
	m_nTimer = 0;
}

bool
CWeapon::Fire(CEntity *shooter, CVector *fireSource)
{
	ASSERT(shooter!=nil);

	CVector fireOffset(0.0f, 0.0f, 0.6f);
	CVector *source = fireSource;
#ifdef FIX_BUGS
	static CVector shooterSource;
#else
	CVector shooterSource;
#endif

	if ( !fireSource )
	{
		shooterSource = shooter->GetMatrix() * fireOffset;
		source = &shooterSource;
	}
		
	if ( m_bAddRotOffset )
	{
		float heading = RADTODEG(shooter->GetForward().Heading());
		float angle   = DEGTORAD(heading);
		(*source).x += -Sin(angle) * 0.15f;
		(*source).y +=  Cos(angle) * 0.15f;
	}

	if ( m_eWeaponState != WEAPONSTATE_READY && m_eWeaponState != WEAPONSTATE_FIRING )
		return false;

	bool fired = false;
	bool addFireRateAsDelay = true;

	if ( GetInfo()->m_eWeaponFire != WEAPON_FIRE_MELEE )
	{
		if (m_nAmmoInClip <= 0) {
			if (m_nAmmoTotal <= 0 || m_eWeaponState == WEAPONSTATE_RELOADING)
				return false;

			Reload();
		}

		switch ( m_eWeaponType )
		{
			case WEAPONTYPE_SHOTGUN:
			case WEAPONTYPE_SPAS12_SHOTGUN:
			case WEAPONTYPE_STUBBY_SHOTGUN:
			{
				addFireRateAsDelay = true;
				fired = FireShotgun(shooter, source);

				break;
			}

			case WEAPONTYPE_SNIPERRIFLE:
			case WEAPONTYPE_LASERSCOPE:
			{
				if (shooter == FindPlayerPed())
					fired = FireSniper(shooter);
				else
					fired = FireInstantHit(shooter, source);
				
				break;
			}
			
			case WEAPONTYPE_COLT45:
			case WEAPONTYPE_PYTHON:
			case WEAPONTYPE_UZI:
			case WEAPONTYPE_TEC9:
			case WEAPONTYPE_SILENCED_INGRAM:
			case WEAPONTYPE_MP5:
			case WEAPONTYPE_M4:
			case WEAPONTYPE_RUGER:
			case WEAPONTYPE_M249:
			case WEAPONTYPE_M16A1:
			case WEAPONTYPE_M60:
			case WEAPONTYPE_MINIGUN:
			case WEAPONTYPE_HELICANNON:
			{
				if ((TheCamera.PlayerWeaponMode.Mode == CCam::MODE_HELICANNON_1STPERSON || TheCamera.PlayerWeaponMode.Mode == CCam::MODE_M16_1STPERSON)
					&& shooter == FindPlayerPed()) {
					addFireRateAsDelay = true;
					fired = FireM16_1stPerson(shooter);
				} else {
					addFireRateAsDelay = false;
					fired = FireInstantHit(shooter, source);
				}
				break;
			}

			case WEAPONTYPE_ROCKETLAUNCHER:
			{
				if ( shooter->IsPed() && ((CPed*)shooter)->m_pSeekTarget != nil )
				{
					float distToTarget = (shooter->GetPosition() - ((CPed*)shooter)->m_pSeekTarget->GetPosition()).Magnitude();

					if ( distToTarget > 8.0f || ((CPed*)shooter)->IsPlayer() )
						fired = FireProjectile(shooter, source, 0.0f);
					else
						fired = false;
				}
				else
					fired = FireProjectile(shooter, source, 0.0f);

				break;
			}

			case WEAPONTYPE_MOLOTOV:
			case WEAPONTYPE_GRENADE:
			case WEAPONTYPE_DETONATOR_GRENADE:
			case WEAPONTYPE_TEARGAS:
			{
				if ( shooter == FindPlayerPed() )
				{
					fired = FireProjectile(shooter, source, ((CPlayerPed*)shooter)->m_fAttackButtonCounter*0.0375f);
				}
				else if ( shooter->IsPed() && ((CPed*)shooter)->m_pSeekTarget != nil )
				{
					float distToTarget = (shooter->GetPosition() - ((CPed*)shooter)->m_pSeekTarget->GetPosition()).Magnitude();
					float power = Clamp((distToTarget-10.0f)*0.02f, 0.2f, 1.0f);

					fired = FireProjectile(shooter, source, power);
				}
				else
					fired = FireProjectile(shooter, source, 0.3f);

				if (fired && m_eWeaponType == WEAPONTYPE_DETONATOR_GRENADE) {
					((CPed*)shooter)->GiveWeapon(WEAPONTYPE_DETONATOR, 1, true);
					((CPed*)shooter)->GetWeapon(((CPed*)shooter)->GetWeaponSlot(WEAPONTYPE_DETONATOR)).m_eWeaponState = WEAPONSTATE_READY;
					((CPed*)shooter)->SetCurrentWeapon(WEAPONTYPE_DETONATOR);
				}
				break;
			}

			case WEAPONTYPE_FLAMETHROWER:
			{
				fired = FireAreaEffect(shooter, source);

				break;
			}

			case WEAPONTYPE_DETONATOR:
			{
				CWorld::UseDetonator(shooter);
				m_nAmmoTotal  = 1;
				m_nAmmoInClip = m_nAmmoTotal;
				fired = true;

				break;
			}
			
			case WEAPONTYPE_CAMERA:
			{
				fired = TakePhotograph(shooter);

				break;
			}

			default:
			{
				debug("Unknown weapon type, Weapon.cpp");
				break;
			}
		}

		if (fired)
		{
			bool isPlayer = false;

			if (shooter->IsPed())
			{
				CPed* shooterPed = (CPed*)shooter;
				
				if ( m_eWeaponType != WEAPONTYPE_CAMERA )
				{
					shooterPed->bIsShooting = true;
	
					if (shooterPed->IsPlayer())
						isPlayer = true;
				}
				
				DMAudio.PlayOneShot(shooterPed->m_audioEntityId, SOUND_WEAPON_SHOT_FIRED,
					IsExtendedWeaponType(m_eWeaponType) ? float(m_eWeaponType) : 0.0f);
				
				if ( isPlayer )
				{
					CPed *aimPed = (CPed *)shooterPed->m_pSeekTarget;
					if ( aimPed )
					{
						if ( aimPed->IsPed() )
							shooterPed->Say(SOUND_PED_ON_FIRE);
					}
				}
			}
			
			switch ( m_eWeaponType )
			{
				case WEAPONTYPE_COLT45:
				case WEAPONTYPE_PYTHON:
				case WEAPONTYPE_SHOTGUN:
				case WEAPONTYPE_SPAS12_SHOTGUN:
				case WEAPONTYPE_STUBBY_SHOTGUN:
				case WEAPONTYPE_TEC9:
				case WEAPONTYPE_UZI:
				case WEAPONTYPE_SILENCED_INGRAM:
				case WEAPONTYPE_MP5:
				case WEAPONTYPE_M4:
				case WEAPONTYPE_RUGER:
				case WEAPONTYPE_M249:
				case WEAPONTYPE_M16A1:
				case WEAPONTYPE_SNIPERRIFLE:
				case WEAPONTYPE_LASERSCOPE:
				case WEAPONTYPE_M60:
				case WEAPONTYPE_MINIGUN:
					if (isPlayer)
						CStats::RoundsFiredByPlayer++;
					break;
					
				case WEAPONTYPE_GRENADE:
				case WEAPONTYPE_DETONATOR_GRENADE:
				case WEAPONTYPE_MOLOTOV:
				case WEAPONTYPE_ROCKET:
				case WEAPONTYPE_ROCKETLAUNCHER:
				case WEAPONTYPE_DETONATOR:
				case WEAPONTYPE_HELICANNON:
					if (isPlayer)
						CStats::KgsOfExplosivesUsed++;
					break;
			}
	  

			if (m_nAmmoInClip > 0)
				m_nAmmoInClip--;

			if (m_nAmmoTotal > 0 && (m_nAmmoTotal < 25000 || isPlayer) && (!isPlayer || CStats::GetPercentageProgress() < 100.0f || m_eWeaponType == WEAPONTYPE_DETONATOR))
				m_nAmmoTotal--;

			if (m_eWeaponState == WEAPONSTATE_READY && m_eWeaponType == WEAPONTYPE_FLAMETHROWER)
				DMAudio.PlayOneShot(((CPhysical*)shooter)->m_audioEntityId, SOUND_WEAPON_FLAMETHROWER_FIRE, 0.0f);

			m_eWeaponState = WEAPONSTATE_FIRING;

			if (m_nAmmoInClip == 0)
			{
				if (m_nAmmoTotal == 0) {
					if (TheCamera.Cams[TheCamera.ActiveCam].Mode == CCam::MODE_CAMERA)
						CPad::GetPad(0)->Clear(false);

					return true;
				}

				m_eWeaponState = WEAPONSTATE_RELOADING;
				m_reloadPose = 0;
				m_nTimer = CTimer::GetTimeInMilliseconds() + GetInfo()->m_nReload;

				if (shooter == FindPlayerPed())
				{
					if (CWorld::Players[CWorld::PlayerInFocus].m_bFastReload)
						m_nTimer = CTimer::GetTimeInMilliseconds() + GetInfo()->m_nReload / 4;
				}

				return true;
			}

			if ( addFireRateAsDelay )
				m_nTimer = CTimer::GetTimeInMilliseconds() + GetInfo()->m_nFiringRate;
			else
				m_nTimer = CTimer::GetTimeInMilliseconds();
		}
	}
	else
	{
		if ( m_eWeaponState != WEAPONSTATE_FIRING )
		{
			m_nTimer = CTimer::GetTimeInMilliseconds() + GetInfo()->m_nReload;
			m_eWeaponState = WEAPONSTATE_FIRING;

			if (shooter->IsPed() && m_eWeaponType != WEAPONTYPE_CHAINSAW)
			{
				DMAudio.PlayOneShot(((CPed*)shooter)->m_audioEntityId, SOUND_MELEE_ATTACK_START, m_eWeaponType << 8);
			}
		}

		const int ticks = m_eWeaponType == WEAPONTYPE_CHAINSAW
			? CombatClock::Ticks(CTimer::GetTimeInMilliseconds(), CTimer::GetGameFrameMs()) : 1;
		for (int i = 0; i < ticks; ++i)
			fired = FireMelee(shooter, *source) || fired;
	}

	if ( m_eWeaponType == WEAPONTYPE_UNARMED || m_eWeaponType == WEAPONTYPE_BASEBALLBAT )
		return true;
	else
		return fired;
}

struct DriveByProfile
{
	uint16 rpm, reloadMs;
	uint8 pedDamage, vehicleDamage;
};

static const DriveByProfile &
GetDriveByProfile(eWeaponType type)
{
	static const DriveByProfile tec9   = { 450, 1200, 24, 18 };
	static const DriveByProfile uzi    = { 750, 1100, 20, 16 };
	static const DriveByProfile ingram = { 900, 1250, 19, 15 };
	static const DriveByProfile mp5    = { 600, 1200, 34, 24 };
	switch (type) {
	case WEAPONTYPE_TEC9: return tec9;
	case WEAPONTYPE_SILENCED_INGRAM: return ingram;
	case WEAPONTYPE_MP5: return mp5;
	default: return uzi;
	}
}

void
CWeapon::UpdateDriveBy(CVehicle *shooter, bool left, bool right, bool firing, bool stowed)
{
	const DriveByProfile &profile = GetDriveByProfile(m_eWeaponType);
	const uint32 now = CTimer::GetTimeInMilliseconds();
	const uint32 reloadMs = CWorld::Players[CWorld::PlayerInFocus].m_bFastReload ?
		profile.reloadMs / 4 : profile.reloadMs;

	if (!firing)
		m_driveByPhase = 0;

	// Only a voluntary top-off can be interrupted, never an empty magazine.
	if (m_eWeaponState == WEAPONSTATE_RELOADING) {
		if (!firing || !m_driveByTopOff || m_nAmmoInClip <= 0)
			return;
		m_eWeaponState = WEAPONSTATE_READY;
		m_nTimer = 0;
		m_driveByTopOff = false;
	}
	if (m_eWeaponState != WEAPONSTATE_READY && m_eWeaponState != WEAPONSTATE_FIRING)
		return;
	if (m_nAmmoTotal <= 0 || now <= m_nTimer)
		return;

	const bool topOff = stowed && m_nAmmoInClip < Min(m_nAmmoTotal, (int32)GetInfo()->m_nAmountofAmmunition);
	if (!topOff && m_nAmmoInClip > 0) {
		if (!firing || !FireInstantHitFromCar(shooter, left, right))
			return;

		DMAudio.PlayOneShot(shooter->m_audioEntityId, SOUND_WEAPON_SHOT_FIRED, 0.0f);
		--m_nAmmoInClip;
		if (m_nAmmoTotal < 25000 && (shooter->GetStatus() != STATUS_PLAYER || CStats::GetPercentageProgress() < 100.f))
			--m_nAmmoTotal;

		// Update() tests strictly greater than m_nTimer. Carry only the current
		// frame's overshoot, never bank shots across a pause or trigger release.
		const uint32 due = m_nTimer + 1;
		const bool continuous = m_driveByPhase && due > CTimer::GetPreviousTimeInMilliseconds()
			&& now - due < 60000u / profile.rpm;
		const uint32 thirds = 180000u / profile.rpm + (continuous ? m_driveByPhase - 1 : 0);
		m_nTimer = (continuous ? due : now) + thirds / 3 - 1;
		m_driveByPhase = 1 + thirds % 3;
		m_eWeaponState = WEAPONSTATE_FIRING;
		if (m_nAmmoInClip || !m_nAmmoTotal)
			return;
	}

	m_eWeaponState = WEAPONSTATE_RELOADING;
	m_driveByPhase = 0;
	m_driveByTopOff = m_nAmmoInClip > 0;
	m_reloadPose = 0;
	m_nTimer = now + reloadMs - 1;
}

bool
CWeapon::FireMelee(CEntity *shooter, CVector &fireSource)
{
	ASSERT(shooter!=nil);

	CWeaponInfo *info = GetInfo();

	bool anim2Playing = false;
	
	if ( CPed::GetFireAnimGround(info, false) != (AnimationId)0 )
	{
		if ( RpAnimBlendClumpGetAssociation(shooter->GetClump(), CPed::GetFireAnimGround(info, false)) )
			anim2Playing = true;
	}
	
	ASSERT(shooter->IsPed());

	CPed *shooterPed = (CPed*)shooter;

	if (shooterPed == FindPlayerPed())
	{
		if (m_eWeaponType == WEAPONTYPE_GOLFCLUB || m_eWeaponType == WEAPONTYPE_NIGHTSTICK ||
			(m_eWeaponType >= WEAPONTYPE_BASEBALLBAT && m_eWeaponType <= WEAPONTYPE_CHAINSAW))
		{	
			CGlass::BreakGlassPhysically(fireSource, info->m_fRadius);
			
			if (m_eWeaponType == WEAPONTYPE_CHAINSAW)
				CEventList::RegisterEvent(EVENT_GUNSHOT, EVENT_ENTITY_PED, FindPlayerPed(), FindPlayerPed(), 1000);
		}
	}

	int damageEntityRegistered = 0;

	for ( int32 i = 0; i < shooterPed->m_numNearPeds; i++ )
	{
		CPed *victimPed = shooterPed->m_nearPeds[i];
		ASSERT(victimPed!=nil);

		if ( (victimPed->m_nPedType != shooterPed->m_nPedType || victimPed == shooterPed->m_pSeekTarget)
				&& victimPed != shooterPed->m_leader || !(CGeneral::GetRandomNumber() & 31)
				&& (!shooterPed->IsGangMember() || victimPed->CanBeDamagedByThisGangMember(shooterPed)) )
		{
			bool collided = false;

			if (victimPed->m_nPedState == PED_DRIVING && (m_eWeaponType == WEAPONTYPE_UNARMED || m_eWeaponType == WEAPONTYPE_BRASSKNUCKLE
				|| info->IsFlagSet(WEAPONFLAG_FIGHTMODE)))
				continue;

			float victimPedRadius = victimPed->GetBoundRadius() + info->m_fRadius;
			if ( victimPed->bUsesCollision || victimPed->Dead() || victimPed->Driving() )
			{
				CVector victimPedPos = victimPed->GetPosition();
				if ( SQR(victimPedRadius) > (victimPedPos-fireSource).MagnitudeSqr() )
				{
					CVector collisionDist;
					CColModel* victimPedCol = &CTempColModels::ms_colModelPed1;
					bool useLocalPos = false;
					if (victimPed->m_nPedState == PED_FALL
						|| victimPed->m_nPedState == PED_DIE && victimPed->bIsPedDieAnimPlaying
						|| victimPed->m_nWaitState == WAITSTATE_SIT_IDLE
						|| victimPed->m_nWaitState == WAITSTATE_SUN_BATHE_IDLE)
					{
						useLocalPos = true;
						victimPedCol = ((CPedModelInfo*)CModelInfo::GetModelInfo(victimPed->GetModelIndex()))->AnimatePedColModelSkinnedWorld(victimPed->GetClump());
					} else if (victimPed->DyingOrDead()) {
						victimPedCol = &CTempColModels::ms_colModelPedGroundHit;
					}

					int32 s = 0;
					while ( s < victimPedCol->numSpheres )
					{
						CColSphere *sphere = &victimPedCol->spheres[s];

						if (useLocalPos)
							collisionDist = sphere->center - fireSource;
						else
							collisionDist = victimPedPos + sphere->center - fireSource;

						if ( SQR(sphere->radius + info->m_fRadius) > collisionDist.MagnitudeSqr() )
						{
							collided = true;
							break;
						}
						s++;
					}

					if ( !(victimPed->IsPlayer() && victimPed->GetPedState() == PED_GETUP) )
					{
						if ( collided )
						{
							float victimPedHealth = victimPed->m_fHealth;
							CVector bloodPos = fireSource + (collisionDist*0.7f);

							CVector2D posOffset(shooterPed->GetPosition().x-victimPedPos.x, shooterPed->GetPosition().y-victimPedPos.y);

							int32 localDir = victimPed->GetLocalDirection(posOffset);

							bool isHeavy = m_eWeaponType >= WEAPONTYPE_GOLFCLUB && m_eWeaponType <= WEAPONTYPE_KATANA && m_eWeaponType != WEAPONTYPE_HAMMER;

							if (shooterPed->m_fDamageImpulse == 0.0f)
							{
								shooterPed->m_pDamageEntity = victimPed;
								victimPed->RegisterReference(&shooterPed->m_pDamageEntity);
							}

							damageEntityRegistered = 3;
							if (victimPed->bInVehicle)
							{
								CVehicle *victimVeh = victimPed->m_pMyVehicle;
								if (victimVeh)
								{
									if (victimVeh->IsBike())
									{
										CBike *victimBike = (CBike*)victimVeh;
										victimBike->KnockOffRider(m_eWeaponType, localDir, victimPed, false);
										if (victimBike->pDriver)
											victimBike->pDriver->ReactToAttack(shooterPed);
										else
										{
											if (victimVeh->pPassengers[0])
												victimVeh->pPassengers[0]->ReactToAttack(shooterPed);
										}
										continue;
									}
								}
							}

							if ( !victimPed->DyingOrDead() )
								victimPed->ReactToAttack(shooterPed);

							uint8 hitLevel = HITLEVEL_HIGH;
							if ( isHeavy && (victimPed->OnGround() || victimPed->m_nWaitState == WAITSTATE_SUN_BATHE_IDLE))
								hitLevel = HITLEVEL_GROUND;

							victimPed->StartFightDefend(localDir, hitLevel, 10);

							if ( !victimPed->DyingOrDead() )
							{
								if ( shooterPed->IsPlayer() && isHeavy && anim2Playing )
									victimPed->InflictDamage(shooterPed, m_eWeaponType, 100.0f, PEDPIECE_TORSO, localDir);
								else
								{
									if ( victimPed->IsPlayer() && isHeavy ) // wtf, it's not fair
										victimPed->InflictDamage(shooterPed, m_eWeaponType, 2.0f*info->m_nDamage, PEDPIECE_TORSO, localDir);
									else
										victimPed->InflictDamage(shooterPed, m_eWeaponType,      info->m_nDamage, PEDPIECE_TORSO, localDir);
								}
							}

							if ( CGame::nastyGame && victimPed->GetIsOnScreen() )
							{
								CVector dir = collisionDist * RecipSqrt(1.0f, 10.0f*collisionDist.MagnitudeSqr());

								CParticle::AddParticle(PARTICLE_BLOOD, bloodPos, dir);
								CParticle::AddParticle(PARTICLE_BLOOD, bloodPos, dir);
								CParticle::AddParticle(PARTICLE_BLOOD, bloodPos, dir);

								if ( isHeavy )
								{
									dir.x += CGeneral::GetRandomNumberInRange(-0.05f, 0.05f);
									dir.y += CGeneral::GetRandomNumberInRange(-0.05f, 0.05f);
									CParticle::AddParticle(PARTICLE_BLOOD, bloodPos, dir);

									dir.x += CGeneral::GetRandomNumberInRange(-0.05f, 0.05f);
									dir.y += CGeneral::GetRandomNumberInRange(-0.05f, 0.05f);
									CParticle::AddParticle(PARTICLE_BLOOD, bloodPos, dir);
								}

								if (m_eWeaponType == WEAPONTYPE_CHAINSAW)
								{
									if (victimPed->m_nPedState != PED_DEAD && !((CTimer::GetFrameCounter() + 17) & 1)
										|| victimPed->m_nPedState == PED_DEAD && !((CTimer::GetFrameCounter() + 17) & 3))
									{
										CParticle::AddParticle(PARTICLE_TEST, bloodPos, CVector(0.0f, 0.0f, 0.0f), nil, 0.2f);
									}
									CVector newDir(dir);
									newDir.z += 0.2f;
									CParticle::AddParticle(PARTICLE_BLOOD_SMALL, bloodPos, newDir);
									CParticle::AddParticle(PARTICLE_BLOOD, bloodPos, newDir);
									newDir.z = dir.z + 0.1f;
									CParticle::AddParticle(PARTICLE_BLOOD, bloodPos, newDir);
									newDir.x = 0.0f;
									newDir.y = 0.0f;
									newDir.z = 0.01f;
									CParticle::AddParticle(PARTICLE_DEBRIS2, bloodPos, newDir);

									CVector dropDir(CGeneral::GetRandomNumberInRange(-0.15f, 0.15f), CGeneral::GetRandomNumberInRange(0.1f, 0.35f), 0.f);
									CVector dropPos(CGeneral::GetRandomNumberInRange(SCREEN_STRETCH_X(50.0f), SCREEN_STRETCH_FROM_RIGHT(50.0f)),
										CGeneral::GetRandomNumberInRange(SCREEN_STRETCH_Y(50.0f), SCREEN_STRETCH_FROM_BOTTOM(50.0f)), 1.f);
									CParticle::AddParticle(PARTICLE_BLOODDROP, dropPos, dropDir, nil, CGeneral::GetRandomNumberInRange(0.1f, 0.15f),
										CRGBA(0, 0, 0, 0), 0, 0, CGeneral::GetRandomNumber() & 1, 0);

								}
								if (info->m_AnimToPlay == ASSOCGRP_KNIFE)
								{
									dir += 0.1f * shooterPed->GetUp() + 0.05f * shooterPed->GetRight();
									CParticle::AddParticle(PARTICLE_BLOOD_SPURT, bloodPos, dir);
									CParticle::AddParticle(PARTICLE_BLOOD_SPURT, bloodPos, dir);
									CParticle::AddParticle(PARTICLE_BLOOD_SPURT, bloodPos, dir);
								}
							}

							if ( !victimPed->OnGround() )
							{
								if ( victimPed->m_fHealth > 0.0f
									&& (victimPed->m_fHealth < 30.0f && victimPedHealth > 30.0f ||
										(isHeavy || m_eWeaponType == WEAPONTYPE_BRASSKNUCKLE) && !victimPed->IsPlayer()) )
								{
									posOffset.Normalise();
									victimPed->bIsStanding = false;
									if(m_eWeaponType == WEAPONTYPE_CHAINSAW)
										victimPed->ApplyMoveForce(posOffset.x*-2.0f, posOffset.y*-2.0f, 2.0f);
									else
										victimPed->ApplyMoveForce(posOffset.x*-5.0f, posOffset.y*-5.0f, 3.0f);

									if ( isHeavy && victimPed->IsPlayer() )
										victimPed->SetFall(3000, AnimationId(ANIM_STD_HIGHIMPACT_FRONT + localDir), false);
									else
										victimPed->SetFall(1500, AnimationId(ANIM_STD_HIGHIMPACT_FRONT + localDir), false);

									shooterPed->m_pSeekTarget = victimPed;
									shooterPed->m_pSeekTarget->RegisterReference(&shooterPed->m_pSeekTarget);
								}
							}
							else if (victimPed->Dying() && !anim2Playing)
							{
								posOffset.Normalise();
								victimPed->bIsStanding = false;
								if(m_eWeaponType == WEAPONTYPE_CHAINSAW)
									victimPed->ApplyMoveForce(posOffset.x*-1.0f, posOffset.y*-1.0f, 1.0f);
								else
									victimPed->ApplyMoveForce(posOffset.x*-5.0f, posOffset.y*-5.0f, 3.0f);
							}

							m_eWeaponState = WEAPONSTATE_MELEE_MADECONTACT;

							if (m_eWeaponType != WEAPONTYPE_KNIFE && m_eWeaponType != WEAPONTYPE_MACHETE
								&& m_eWeaponType != WEAPONTYPE_KATANA && m_eWeaponType != WEAPONTYPE_CHAINSAW) {

								if (victimPed->m_nPedType == PEDTYPE_COP)
									CEventList::RegisterEvent(EVENT_ASSAULT_POLICE, EVENT_ENTITY_PED, victimPed, shooterPed, 2000);
								else
									CEventList::RegisterEvent(EVENT_ASSAULT, EVENT_ENTITY_PED, victimPed, shooterPed, 2000);
							} else {
								if (victimPed->m_nPedType == PEDTYPE_COP)
									CEventList::RegisterEvent(EVENT_ASSAULT_NASTYWEAPON_POLICE, EVENT_ENTITY_PED, victimPed, shooterPed, 2000);
								else
									CEventList::RegisterEvent(EVENT_ASSAULT_NASTYWEAPON, EVENT_ENTITY_PED, victimPed, shooterPed, 2000);
							}
						}
					}
				}
			}
		}
	}
	CVehicle *nearVeh = (CVehicle*)CWorld::TestSphereAgainstWorld(fireSource, info->m_fRadius, nil, false, true, false, false, false, false);
	if (nearVeh && nearVeh->IsCar())
	{
		CAutomobile *nearCar = (CAutomobile*)nearVeh;
		m_eWeaponState = WEAPONSTATE_MELEE_MADECONTACT;
		if (shooterPed == FindPlayerPed())
		{
			if (nearCar->IsLawEnforcementVehicle())
			{
				FindPlayerPed()->SetWantedLevelNoDrop(1);
			}
			CEventList::RegisterEvent(EVENT_ASSAULT, EVENT_ENTITY_VEHICLE, nearCar, shooterPed, 2000);
		}
		float oldHealth = nearCar->m_fHealth;
		if (m_eWeaponType == WEAPONTYPE_CHAINSAW)
		{
			for( int32 i=0; i<4; i++ )
			{
				CParticle::AddParticle(PARTICLE_SPARK_SMALL, gaTempSphereColPoints[0].point, CVector(0.0f, 0.0f, 0.3f));
				CParticle::AddParticle(PARTICLE_SPARK, gaTempSphereColPoints[0].point, gaTempSphereColPoints[0].normal * 0.1f);
			}
		}
		if (m_eWeaponType == WEAPONTYPE_CHAINSAW)
		{
			nearCar->VehicleDamage(info->m_nDamage * (0.00075f * nearCar->pHandling->fMass), gaTempSphereColPoints[0].pieceB);

			CParticle::AddParticle(PARTICLE_HEATHAZE, gaTempSphereColPoints[0].point, CVector(0.0f, 0.0f, 0.0f), 0, 0.0f, 0, 0, 0, 0);
		}
		else
		{
			nearCar->VehicleDamage(info->m_nDamage* (0.01f * nearCar->pHandling->fMass), gaTempSphereColPoints[0].pieceB);
		}
		if (nearCar->m_fHealth < oldHealth)
		{
			nearCar->m_nLastWeaponDamage = m_eWeaponType;
			CEntity::SetDamageReference(nearCar->m_pLastDamageEntity, shooterPed);
		}
		if (shooterPed->m_fDamageImpulse == 0.0f)
		{
			shooterPed->m_pDamageEntity = nearCar;
			nearCar->RegisterReference(&shooterPed->m_pDamageEntity);
		}
		damageEntityRegistered = 2;
		if (FindPlayerPed()->GetWeapon() == this && nearCar->VehicleCreatedBy != MISSION_VEHICLE)
		{
			if (nearCar->AutoPilot.m_nDrivingStyle != DRIVINGSTYLE_PLOUGH_THROUGH
				&& (CGeneral::GetRandomTrueFalse() || nearCar->AutoPilot.m_nCarMission != MISSION_CRUISE))
			{
				int leaveCarDelay = 200;
				CPed *driver = nearCar->pDriver;
				if (driver && driver->CharCreatedBy != MISSION_CHAR)
				{
					if (driver->m_pedStats->m_temper <= driver->m_pedStats->m_fear)
					{
						driver->SetObjective(OBJECTIVE_FLEE_ON_FOOT_TILL_SAFE);
					}
					else
					{
						driver->SetObjective(OBJECTIVE_KILL_CHAR_ON_FOOT, FindPlayerPed());
						driver->m_objectiveTimer = CTimer::GetTimeInMilliseconds() + 10000;
						driver->m_prevObjective = OBJECTIVE_KILL_CHAR_ON_FOOT;
					}
					driver->m_leaveCarTimer = CTimer::GetTimeInMilliseconds() + 200;
					leaveCarDelay = 400;
				}
				for (int j = 0; j < nearCar->m_nNumPassengers; ++j)
				{
					CPed *passenger = nearCar->pPassengers[j];
					if (passenger && passenger->CharCreatedBy != MISSION_CHAR)
					{
						nearCar->pPassengers[j]->SetObjective(OBJECTIVE_FLEE_ON_FOOT_TILL_SAFE);
						passenger->m_leaveCarTimer = CTimer::GetTimeInMilliseconds() + leaveCarDelay;
						leaveCarDelay += 200;
					}
				}
			}
			else
			{
				CPed *driver = nearCar->pDriver;
				if (driver)
				{
					if (driver->m_objective != OBJECTIVE_LEAVE_CAR && driver->m_objective != OBJECTIVE_KILL_CHAR_ON_FOOT &&
						driver->m_objective != OBJECTIVE_FLEE_ON_FOOT_TILL_SAFE)
					{
						if (nearCar->AutoPilot.m_nDrivingStyle != DRIVINGSTYLE_PLOUGH_THROUGH)
							nearCar->AutoPilot.m_nCruiseSpeed = nearCar->AutoPilot.m_nCruiseSpeed * 1.5f;

						nearCar->AutoPilot.m_nDrivingStyle = DRIVINGSTYLE_PLOUGH_THROUGH;
					}
				}
			}
		}
	}
	if (m_eWeaponType == WEAPONTYPE_CHAINSAW)
	{
		CEntity *nearStatic = (CObject*)CWorld::TestSphereAgainstWorld(fireSource, info->m_fRadius, nil, true, false, false, true, false, false);
		if (nearStatic)
		{
			for(int i=0; i < 4; i++) {
				CParticle::AddParticle(PARTICLE_SPARK_SMALL, gaTempSphereColPoints[0].point, CVector(0.0f, 0.0f, 0.3f), 0, 0.0f, 0, 0, 0, 0);
				CParticle::AddParticle(PARTICLE_SPARK, gaTempSphereColPoints[0].point, 0.1f * gaTempSphereColPoints[0].normal, 0, 0.0f, 0, 0, 0, 0);
			}

			CParticle::AddParticle(PARTICLE_HEATHAZE, gaTempSphereColPoints[0].point, CVector(0.0f, 0.0f, 0.0f), 0, 0.0f, 0, 0, 0, 0);
			
			if (!damageEntityRegistered)
			{
				m_eWeaponState = WEAPONSTATE_MELEE_MADECONTACT;
				if (shooterPed->m_fDamageImpulse == 0.0f)
				{
					shooterPed->m_pDamageEntity = nearStatic;
					nearStatic->RegisterReference(&shooterPed->m_pDamageEntity);
				}
			}
			if (nearStatic->IsObject() && ((CObject*)nearStatic)->m_nCollisionDamageEffect >= DAMAGE_EFFECT_SMASH_COMPLETELY)
				((CObject*)nearStatic)->ObjectDamage(200.0f);
		}
	}

	return true;
}

static bool
GunBarrelBlocked(CPed *ped, const CVector &muzzle, bool ignoreShootThrough)
{
	if (!ped->HasPedNode(PED_UPPERARMR))
		return true;
	CVector shoulder;
	ped->m_pedIK.GetComponentPosition(shoulder, PED_UPPERARMR);
	if ((muzzle - shoulder).MagnitudeSqr() < .000001f)
		return false;
	CColPoint point;
	CEntity *hit = nil;
	return CWorld::ProcessLineOfSight(shoulder, muzzle, point, hit,
		true, true, false, true, true, false, false, ignoreShootThrough);
}

#ifdef MODERN_TPS_COMBAT
static void
GetTpsMoveCompensation(const CPlayerPed *player, CVector &outStep, CVector &outVel)
{
	outStep = CVector(0.0f, 0.0f, 0.0f);
	outVel = CVector(0.0f, 0.0f, 0.0f);
	if (!player || player->bInVehicle || player->bIsFrozen || player->m_attachedTo ||
	    player->bIsStuck || player->bHitSomethingLastFrame)
		return;
	const CVector &vel = player->m_vecMoveSpeed;
	if (vel.MagnitudeSqr() <= 0.000001f)
		return;
	outVel = vel;
	outStep = vel * CTimer::GetTimeStep();
	const float stepSq = outStep.MagnitudeSqr();
	if (stepSq > 0.35f * 0.35f)
		outStep *= 0.35f / Sqrt(stepSq);
}

static void
EmitTpsMuzzleFlash(const CVector &muzzle, const CVector &barrelDirection, float radius, const CVector &flashVel)
{
	const RwRGBA flashColor = {255, 226, 174, 255};
	CParticle::AddParticle(PARTICLE_GUNFLASH_NOANIM, muzzle, flashVel, nil, radius, flashColor, 0, 0, 0, 45);
	CParticle::AddParticle(PARTICLE_GUNFLASH_NOANIM, muzzle + barrelDirection * radius, flashVel,
		nil, radius * .65f, flashColor, 0, 0, 0, 38);
}

static CVector
GetTpsHandBarrelDirection(CPlayerPed *player)
{
	RwMatrix model;
	if (player->m_pedIK.GetSupportMatrix(model))
		return CVector(model.right);
	CVector hand(0.0f, 0.0f, 0.0f);
	CVector forward(1.0f, 0.0f, 0.0f);
	player->TransformToNode(hand, PED_HANDR);
	player->TransformToNode(forward, PED_HANDR);
	CVector direction = forward - hand;
	direction.Normalise();
	return direction;
}

static bool
TraceTpsShot(CEntity *shooter, const CVector &source, const CVector &target, CColPoint &contact, CEntity *&hit)
{
	if((target - source).MagnitudeSqr() < .000001f)
		return false;
	CEntity *previousIgnore = CWorld::pIgnoreEntity;
	const bool includeBikers = CWorld::bIncludeBikers;
	const bool includeDead = CWorld::bIncludeDeadPeds;
	const bool includeTyres = CWorld::bIncludeCarTyres;
	CWorld::pIgnoreEntity = shooter;
	CWorld::bIncludeBikers = CWorld::bIncludeDeadPeds = CWorld::bIncludeCarTyres = true;
	const bool blocked = CWorld::ProcessLineOfSight(source, target, contact, hit,
		true, true, true, true, true, false, false, true);
	CWorld::bIncludeBikers = includeBikers;
	CWorld::bIncludeDeadPeds = includeDead;
	CWorld::bIncludeCarTyres = includeTyres;
	CWorld::pIgnoreEntity = previousIgnore;
	return blocked;
}

static bool
TpsGunBridgeBlocked(CEntity *shooter, const CVector &muzzle, const CVector &bridge)
{
	CColPoint contact;
	CEntity *hit = nil;
	return TraceTpsShot(shooter, muzzle, bridge, contact, hit);
}

static bool
TpsTaskHeliDown(const CHeli *heli)
{
	// Mission helicopters start with no explosion timer; shooting one down schedules its destruction.
	return heli->m_nExplosionTimer != 0;
}

static void
ApplyTpsTaskHeliDamage(CHeli *heli, int32 damage, CEntity *shooter, const CVector &impact)
{
	const uint32 before = heli->m_nBulletDamage;
	const bool wasDown = TpsTaskHeliDown(heli);
	CHeli::ApplyBulletDamage(heli, damage);
	if(wasDown || heli->m_nBulletDamage == before)
		return;

	const bool down = TpsTaskHeliDown(heli);
#ifdef FIGHTER_MISSILES
	if(IsPlayerFixedWingShooter(shooter)) {
		CFighterMissiles::ReportHitFeedback(static_cast<CVehicle *>(shooter), down ? FIGHTER_HIT_DESTROYED : FIGHTER_HIT_DAMAGE);
		return;
	}
#endif
	if(IsTpsAttributedGunSource(shooter))
		QueueTpsHitMarker(down ? TPS_KILL : TPS_HIT, &impact);
}

// Legacy gun paths keep their original collision and effects. Only observe the damage they apply.
static bool
TestTpsTaskHeliDamage(CVector *source, CVector *target, CVector *point, int32 damage, CEntity *shooter)
{
	const bool footOrVehicleFeedback = IsTpsAttributedGunSource(shooter);
#ifdef FIGHTER_MISSILES
	const bool fighterFeedback = IsPlayerFixedWingShooter(shooter);
#else
	const bool fighterFeedback = false;
#endif
	if(!footOrVehicleFeedback && !fighterFeedback)
		return CHeli::TestBulletCollision(source, target, point, damage);

	uint32 before[NUM_HELIS] = {};
	bool wasDown[NUM_HELIS] = {};
	for(int i = 0; i < NUM_HELIS; ++i) {
		CHeli *heli = CHeli::pHelis[i];
		if(heli) {
			before[i] = heli->m_nBulletDamage;
			wasDown[i] = TpsTaskHeliDown(heli);
		}
	}
	const bool hit = CHeli::TestBulletCollision(source, target, point, damage);
	for(int i = 0; i < NUM_HELIS; ++i) {
		CHeli *heli = CHeli::pHelis[i];
		if(!heli || wasDown[i] || heli->m_nBulletDamage == before[i])
			continue;
		const bool down = TpsTaskHeliDown(heli);
#ifdef FIGHTER_MISSILES
		if(fighterFeedback)
			CFighterMissiles::ReportHitFeedback(static_cast<CVehicle *>(shooter), down ? FIGHTER_HIT_DESTROYED : FIGHTER_HIT_DAMAGE);
		else
#endif
			QueueTpsHitMarker(down ? TPS_KILL : TPS_HIT, &heli->GetPosition());
	}
	return hit;
}
#endif

static CHeli *
ResolveGunVehicleHit(eWeaponType weapon, CVector &source, CVector &target, bool allowProximity,
                     CColPoint &point, CEntity *&victim)
{
	CHeli *heli = nil;
	if (victim && victim->IsVehicle() && static_cast<CVehicle *>(victim)->IsHeli()) {
		heli = static_cast<CHeli *>(victim);
		target = point.point;
	} else if (allowProximity) {
		// Clip the mission helicopter test at the first physical contact.
		CVector end = victim ? point.point : target;
		CVector impact;
		if ((end - source).MagnitudeSqr() > .000001f)
			heli = CHeli::FindClosestBulletCollision(&source, &end, &impact, true);
		if (heli)
			target = impact;
	}
	if (heli)
		victim = nil;
	else if (victim && victim->IsVehicle())
		CWeapon::CheckForShootingVehicleOccupant(&victim, &point, weapon, source, target);
	return heli;
}

static int32
GetTaskHeliBulletDamage(eWeaponType weapon, bool firstPerson = false)
{
	if (weapon == WEAPONTYPE_M249)
		return 10;
	if (weapon == WEAPONTYPE_M16A1)
		return 6;
	if (weapon == WEAPONTYPE_M60 || weapon == WEAPONTYPE_HELICANNON ||
	    (!firstPerson && weapon == WEAPONTYPE_MINIGUN))
		return 20;
	return firstPerson ? 4 : 6;
}

static bool
GunTargetReady(CEntity *shooter)
{
	CEntity *target = shooter->IsPed() ? ((CPed*)shooter)->m_pPointGunAt : nil;
	return !target || !target->IsPed() || ((CPed*)target)->HasPedNode(PED_MID);
}

static bool
AllowsPedShot(CPed *shooter, CPed *victim)
{
	return victim != shooter->m_leader &&
		(!shooter->IsGangMember() || victim->CanBeDamagedByThisGangMember(shooter));
}

static bool
SameGunTeam(CPed *shooter, CPed *victim)
{
	return shooter->m_nPedType == victim->m_nPedType &&
		(shooter->m_nPedType == PEDTYPE_COP || shooter->IsGangMember());
}

static bool
CountPlayerHit(CEntity *shooter, CEntity *victim)
{
	if (shooter && shooter->IsVehicle())
		shooter = ((CVehicle*)shooter)->pDriver;
	if (!shooter || !shooter->IsPed() || !((CPed*)shooter)->IsPlayer())
		return false;
	if (!victim->IsPed() && !victim->IsVehicle() && !victim->IsObject())
		return false;
	++CStats::BulletsThatHit;
	return true;
}

static bool
TraceWeaponShotLine(CPed *shooterPed, const CVector &start, const CVector &end, CColPoint &point,
	CEntity *&victim, eWeaponType wepType, CEntity *shooter)
{
	bool hit = CWeapon::ProcessLineOfSight(start, end, point, victim, wepType, shooter,
		true, true, true, true, true, false, false);
	if (hit && shooterPed && shooterPed->m_attachedTo && victim == shooterPed->m_attachedTo &&
	    CHeli::IsGunshipGunner(shooterPed)) {
		CEntity *prevIgnore = CWorld::pIgnoreEntity;
		CWorld::pIgnoreEntity = shooterPed->m_attachedTo;
		victim = nil;
		hit = CWeapon::ProcessLineOfSight(start, end, point, victim, wepType, shooter,
			true, true, true, true, true, false, false);
		if (hit && victim == shooterPed) {
			CVector dir = end - start;
			const float lenSq = dir.MagnitudeSqr();
			if (lenSq > 0.0001f) {
				dir *= 1.0f / Sqrt(lenSq);
				for (int step = 0; step < 3 && hit && victim == shooterPed; ++step) {
					const float rem = (end - point.point).Magnitude();
					if (rem <= 0.05f) {
						hit = false;
						victim = nil;
						break;
					}
					const CVector resume = point.point + dir * Min(0.40f, rem * 0.5f);
					victim = nil;
					hit = CWeapon::ProcessLineOfSight(resume, end, point, victim, wepType, shooter,
						true, true, true, true, true, false, false);
				}
				if (hit && victim == shooterPed) {
					hit = false;
					victim = nil;
				}
			}
		}
		CWorld::pIgnoreEntity = prevIgnore;
	}
	return hit;
}

bool
CWeapon::FireInstantHit(CEntity *shooter, CVector *fireSource)
{
	ASSERT(shooter!=nil);
	ASSERT(fireSource!=nil);
	if (!GunTargetReady(shooter))
		return false;
#ifdef MODERN_TPS_COMBAT
	ScopedTpsGunSource shot(shooter);
	CPlayerPed *player = FindPlayerPed();
	const bool tps = player && shooter == player && IsModernTpsActive(player);
	CVector meshOrigin, flashDirection, shellOrigin;
	const bool calibrated = tps && player->GetWeapon() == this &&
		player->m_pedIK.GetTpsEffectPoints(meshOrigin, flashDirection, shellOrigin);
	CVector tpsStep(0.0f, 0.0f, 0.0f);
	CVector tpsFlashVel(0.0f, 0.0f, 0.0f);
	CVector tpsFireSource = *fireSource;
	if (tps) {
		GetTpsMoveCompensation(player, tpsStep, tpsFlashVel);
		if (calibrated) {
			meshOrigin += tpsStep;
			shellOrigin += tpsStep;
			tpsFireSource = meshOrigin;
		} else {
			tpsFireSource += tpsStep;
		}
		fireSource = &tpsFireSource;
		if (GunBarrelBlocked(player, *fireSource, true))
			return false;
	}
	CVector tpsDirection, bridge;
	const bool tpsRay = tps && TpsAimRay(*fireSource, bridge, tpsDirection);
#endif

	CWeaponInfo *info = GetInfo();

	// NPC rays start at the muzzle; camera and TPS paths override the ray origin.
	CVector source = *fireSource, target;
	CColPoint point;
	float fAceCustomDmg = -1.0f;
	CEntity *victim = nil;

	float heading = RADTODEG(shooter->GetForward().Heading());
	float angle   = DEGTORAD(heading);

	CVector2D ahead(-Sin(angle), Cos(angle));
	ahead.Normalise();

	CVector vel = ((CPed *)shooter)->m_vecMoveSpeed;
	int32 shooterMoving = false;
	if ( Abs(vel.x) > 0.0f && Abs(vel.y) > 0.0f )
		shooterMoving = true;

	if ( shooter == FindPlayerPed() )
	{
		static float prev_heading = 0.0f;
		prev_heading = ((CPed*)shooter)->m_fRotationCur;
	}

	if (shooter->IsPed()) {
		CPed *p = static_cast<CPed *>(shooter);
		if (CHeli::IsGunshipGunner(p) && (!p->m_pPointGunAt ||
		    !CHeli::GunshipShotAllowed(p, *fireSource, p->m_pPointGunAt->GetPosition())))
			return false;
	}

	if ( shooter->IsPed() && ((CPed *)shooter)->m_pPointGunAt )
	{
		CPed *shooterPed = (CPed *)shooter;
		if ( shooterPed->m_pedIK.m_flags & CPedIK::GUN_POINTED_SUCCESSFULLY )
		{
			int32 accuracy   = shooterPed->m_wepAccuracy;
			int32 inaccuracy = 100-accuracy;

			CPed *threatAttack = (CPed*)shooterPed->m_pPointGunAt;
			if ( threatAttack->IsPed() )
			{
				threatAttack->m_pedIK.GetComponentPosition(target, PED_MID);
				threatAttack->ReactToPointGun(shooter);
			}
			else
				target = threatAttack->GetPosition();

			target -= *fireSource;
			float distToTarget = Max(target.Magnitude(), 0.01f);
			target *= info->m_fRange / distToTarget;
			target += *fireSource;

			if (shooter == FindPlayerPed() && inaccuracy != 0.f)
			{
				float newInaccuracy = fPlayerAimScale * FindPlayerPed()->m_fAttackButtonCounter * (inaccuracy * Min(1.f, fPlayerAimScaleDist / distToTarget));
				if (FindPlayerPed()->bIsDucking)
					newInaccuracy *= 0.4f;

				target.x += CGeneral::GetRandomNumberInRange(-0.15f, 0.15f) * newInaccuracy;
				target.y += CGeneral::GetRandomNumberInRange(-0.15f, 0.15f) * newInaccuracy;
				target.z += CGeneral::GetRandomNumberInRange(-0.2f, 0.2f) * newInaccuracy;
				FindPlayerPed()->m_fAttackButtonCounter += info->m_nDamage * 0.04f;
			}
#ifdef TACTICAL_NPC_COMBAT
			else if (CNpcCombatAI::ApplySpread(shooterPed, *fireSource, target, inaccuracy))
			{
			}
#endif
			else if (inaccuracy > 0.f)
			{
				if (threatAttack == FindPlayerPed())
				{
					float speed = Min(0.33f, FindPlayerPed()->m_vecMoveSpeed.Magnitude());
					inaccuracy *= (0.3f * speed * 100.f / 33.f + 0.8f);
				}
				target.x += CGeneral::GetRandomNumberInRange(-0.2f, 0.2f) * inaccuracy;
				target.y += CGeneral::GetRandomNumberInRange(-0.2f, 0.2f) * inaccuracy;
				target.z += CGeneral::GetRandomNumberInRange(-0.1f, 0.1f) * inaccuracy;
			}

			if (!CHeli::GunshipShotAllowed(shooterPed, *fireSource, target))
				return false;

			if (shooter == FindPlayerPed())
				CWorld::bIncludeDeadPeds = true;

			CWorld::bIncludeBikers = true;
			TraceWeaponShotLine(shooterPed, *fireSource, target, point, victim, m_eWeaponType, shooter);
			CWorld::bIncludeDeadPeds = false;
			CWorld::bIncludeBikers = false;
		}
		else
		{
			target.x = info->m_fRange;
			target.y = 0.0f;
			target.z = 0.0f;

			shooterPed->TransformToNode(target, PED_HANDR);

			if (!CHeli::GunshipShotAllowed(shooterPed, *fireSource, target))
				return false;

			CWorld::bIncludeBikers = true;
			TraceWeaponShotLine(shooterPed, *fireSource, target, point, victim, m_eWeaponType, shooter);
			CWorld::bIncludeBikers = false;
		}
#ifdef FIX_BUGS
		// fix muzzleflash rotation
		heading = CGeneral::GetAngleBetweenPoints(fireSource->x, fireSource->y, target.x, target.y);
		angle = DEGTORAD(heading);

		ahead = CVector2D(-Sin(angle), Cos(angle));
		ahead.Normalise();
#endif
	}
#ifdef MODERN_TPS_COMBAT
	else if (tpsRay)
	{
		const bool shortBlocked = TpsGunBridgeBlocked(shooter, *fireSource, bridge);
		source = shortBlocked ? *fireSource : bridge;
		target = shortBlocked ? bridge : source + TpsConeDirection(tpsDirection, TpsSpread(player)) * info->m_fRange;
		TraceTpsShot(shooter, source, target, point, victim);
		if (CHeli *heli = ResolveGunVehicleHit(m_eWeaponType, source, target, !shortBlocked, point, victim)) {
			const int32 damage = GetTaskHeliBulletDamage(m_eWeaponType);
			ApplyTpsTaskHeliDamage(heli, damage, shooter, target);
			for(int i = 0; i < 16; ++i)
				CParticle::AddParticle(PARTICLE_SPARK, target, CVector(0.0f, 0.0f, 0.0f));
		}
		angle = CGeneral::GetRadianAngleBetweenPoints(source.x, source.y, target.x, target.y);
		ahead = CVector2D(-Sin(angle), Cos(angle));
	}
#endif
	else if ( shooter == FindPlayerPed() && (
#ifdef MODERN_TPS_COMBAT
		tps ||
#endif
		TheCamera.Cams[0].Using3rdPersonMouseCam()) )
	{
#ifdef FREE_CAM
		if (CCamera::bFreeCam) {
			CPlayerPed* shooterPed = (CPlayerPed*)shooter;
			Find3rdPersonCamTargetVectorFromCachedVectors(info->m_fRange, *fireSource, source, target, shooterPed->m_cachedCamSource, shooterPed->m_cachedCamFront, shooterPed->m_cachedCamUp);

			if ((shooterPed->m_pedIK.m_flags & CPedIK::GUN_POINTED_SUCCESSFULLY) == 0) {
				target.x = info->m_fRange;
				target.y = 0.0f;
				target.z = 0.0f;

				shooterPed->TransformToNode(target, PED_HANDR);
			}
		} else
#endif
		{
			TheCamera.Find3rdPersonCamTargetVector(info->m_fRange, *fireSource, source, target);
		}

#ifdef FIX_BUGS
		// fix muzzleflash rotation
		heading = CGeneral::GetAngleBetweenPoints(source.x, source.y, target.x, target.y);
		angle = DEGTORAD(heading);

		ahead = CVector2D(-Sin(angle), Cos(angle));
		ahead.Normalise();
#endif
		CWorld::bIncludeBikers = true;
		CWorld::bIncludeDeadPeds = true;
		CWorld::bIncludeCarTyres = true;
		ProcessLineOfSight(source, target, point, victim, m_eWeaponType, shooter, true, true, true, true, true, false, false);
		CWorld::bIncludeBikers = false;
		CWorld::bIncludeDeadPeds = false;
		CWorld::bIncludeCarTyres = false;

		if (victim)
			CheckForShootingVehicleOccupant(&victim, &point, m_eWeaponType, source, target);

		int32 rotSpeed = 1;
		if ( m_eWeaponType == WEAPONTYPE_M4 )
			rotSpeed = 4;

		CVector bulletPos;
		if (
#ifdef MODERN_TPS_COMBAT
			TestTpsTaskHeliDamage(&source, &target, &bulletPos, GetTaskHeliBulletDamage(m_eWeaponType), shooter)
#else
			CHeli::TestBulletCollision(&source, &target, &bulletPos, GetTaskHeliBulletDamage(m_eWeaponType))
#endif
		 )
		{
			for ( int32 i = 0; i < 16; i++ )
				CParticle::AddParticle(PARTICLE_SPARK, bulletPos, CVector(0.0f, 0.0f, 0.0f), nil, 0.0f, rotSpeed);
		}
	}
	else
	{
		uint32 model = shooter->GetModelIndex();
		const CAircraftSpec *pAceGunSpec = shooter->IsVehicle() ? CVehicle::GetAircraftSpec((CVehicle*)shooter) : nil;
		const CHeliSpec *pHeliGunSpec = nil;
		if (shooter->IsVehicle() && ((CVehicle*)shooter)->GetStatus() == STATUS_PLAYER
		    && !pAceGunSpec
		   )
			pHeliGunSpec = CVehicle::GetHeliSpec((CVehicle*)shooter);
		CVehicle *pJet = (CVehicle*)shooter;
		float fEffRange = 240.0f;
		float fRoundDmg = 48.0f;
		CVector shotDir = pJet->GetForward();
		bool bHasCustomGunSpec = false;

		if (pAceGunSpec && pAceGunSpec->bHasGun)
		{
			bHasCustomGunSpec = true;
			fEffRange = (pAceGunSpec->fGunRange > 1.0f) ? pAceGunSpec->fGunRange : 300.0f;
			fRoundDmg = (pAceGunSpec->fGunDamage > 0.5f) ? pAceGunSpec->fGunDamage : 25.0f;
			// Pure 3D nose-axis boresight ray + tight ~0.32 deg rotary dispersion (no auto-aim)
			float spreadR = (CGeneral::GetRandomNumberInRange(-0.0055f, 0.0055f) + CGeneral::GetRandomNumberInRange(-0.0055f, 0.0055f)) * 0.5f;
			float spreadU = (CGeneral::GetRandomNumberInRange(-0.0055f, 0.0055f) + CGeneral::GetRandomNumberInRange(-0.0055f, 0.0055f)) * 0.5f;
			shotDir = pJet->GetForward() + pJet->GetRight() * spreadR + pJet->GetUp() * spreadU;
			shotDir.Normalise();
		}
		if (!bHasCustomGunSpec && pHeliGunSpec && pHeliGunSpec->bHasGun)
		{
			bHasCustomGunSpec = true;
			fEffRange = (pHeliGunSpec->fGunRange > 1.0f) ? pHeliGunSpec->fGunRange : 170.0f;
			fRoundDmg = (pHeliGunSpec->fGunDamage > 0.5f) ? pHeliGunSpec->fGunDamage : 48.0f;
			shotDir = pJet->GetForward();
			if (pHeliGunSpec->bGunAutoAim) {
				CVector autoTarget;
				if (CVehicle::ComputeCombatHeliGunAutoTarget(pJet, pHeliGunSpec, *fireSource, autoTarget)) {
					shotDir = autoTarget - *fireSource;
					if (shotDir.MagnitudeSqr() > 0.001f)
						shotDir.Normalise();
					else
						shotDir = pJet->GetForward();
				}
			}
			float spreadHalf = Max(0.0f, pHeliGunSpec->fGunSpread);
			float spreadR = (CGeneral::GetRandomNumberInRange(-spreadHalf, spreadHalf) + CGeneral::GetRandomNumberInRange(-spreadHalf, spreadHalf)) * 0.5f;
			float spreadU = (CGeneral::GetRandomNumberInRange(-spreadHalf, spreadHalf) + CGeneral::GetRandomNumberInRange(-spreadHalf, spreadHalf)) * 0.5f;
			CVector gunRight = CrossProduct(shotDir, CVector(0.0f, 0.0f, 1.0f));
			if (gunRight.MagnitudeSqr() < 0.001f)
				gunRight = pJet->GetRight();
			else
				gunRight.Normalise();
			CVector gunUp = CrossProduct(gunRight, shotDir);
			gunUp.Normalise();
			shotDir = shotDir + gunRight * spreadR + gunUp * spreadU;
			shotDir.Normalise();
		}
		if (bHasCustomGunSpec)
		{
			fAceCustomDmg = fRoundDmg;

			target = *fireSource + shotDir * fEffRange;
			float segLen = Max(fEffRange, 0.001f);

			enum AceHitKind { ACE_HIT_NONE, ACE_HIT_WORLD, ACE_HIT_WATER, ACE_HIT_PLANE, ACE_HIT_HELI, ACE_HIT_AIRUNIT };
			AceHitKind bestKind = ACE_HIT_NONE;
			float bestT = 1.0f;
			CVector bestPos = target;

			const bool bWorldHit = CWorld::TraceAircraftGun(shooter, *fireSource, target, point, victim, true);

			if (bWorldHit && victim) {
				bestKind = ACE_HIT_WORLD;
				bestT = Clamp((point.point - *fireSource).Magnitude() / segLen, 0.0f, 1.0f);
				bestPos = point.point;
			} else {
				victim = nil;
			}

			// Probe open sea without blocking on prior !victim so shallow-angle water impacts before terrain/max range win
			float baseSeaZ = CWaterLevel::GetOpenSeaBaseZ();
			if (fireSource->z > baseSeaZ + 0.2f && target.z < fireSource->z) {
				float waterZ = baseSeaZ;
				float estT = Clamp((fireSource->z - baseSeaZ) / Max(fireSource->z - target.z, 0.01f), 0.0f, 1.0f);
				CVector probePt = *fireSource + (target - *fireSource) * estT;
				if (CWaterLevel::GetOpenSeaLevelNoWaves(probePt.x, probePt.y, probePt.z, &waterZ) &&
				    fireSource->z > waterZ && target.z <= waterZ) {
					float tWater = (fireSource->z - waterZ) / Max(fireSource->z - target.z, 0.01f);
					if (tWater < bestT && tWater < 1.0f) {
						CVector waterHitPos = *fireSource + (target - *fireSource) * tWater;
						float exactWaterZ = waterZ;
						if (CWaterLevel::GetOpenSeaLevelNoWaves(waterHitPos.x, waterHitPos.y, waterHitPos.z, &exactWaterZ)) {
							bestKind = ACE_HIT_WATER;
							bestT = tWater;
							bestPos = waterHitPos;
						}
					}
				}
			}

			const auto beatsHit = [&](float t) {
				return bestKind == ACE_HIT_NONE ? t <= bestT : t + 0.001f / segLen < bestT;
			};

			int32 planeSlot = -1;
			CVector planeHitPos;
			if (CPlane::FindClosestGunSegmentHit(*fireSource, bestPos, &planeHitPos, &planeSlot)) {
				float tPlane = Clamp((planeHitPos - *fireSource).Magnitude() / segLen, 0.0f, 1.0f);
				if (beatsHit(tPlane)) {
					bestKind = ACE_HIT_PLANE;
					bestT = tPlane;
					bestPos = planeHitPos;
				}
			}

			CVector heliHitPos;
			CHeli *pHitHeli = CHeli::FindClosestBulletCollision(fireSource, &bestPos, &heliHitPos, bestKind != ACE_HIT_NONE);
			if (pHitHeli) {
				float tHeli = Clamp((heliHitPos - *fireSource).Magnitude() / segLen, 0.0f, 1.0f);
				if (beatsHit(tHeli)) {
					bestKind = ACE_HIT_HELI;
					bestT = tHeli;
					bestPos = heliHitPos;
				}
			}

#ifdef AIR_UNIT_MANAGER
			CVector airHitPos;
			CVehicle *pHitAir = CAirUnitMgr::FindClosestGunSegmentHit(*fireSource, bestPos, 2.2f, shooter, &airHitPos);
			if (pHitAir) {
				float tAir = Clamp((airHitPos - *fireSource).Magnitude() / segLen, 0.0f, 1.0f);
				if (beatsHit(tAir)) {
					bestKind = ACE_HIT_AIRUNIT;
					bestT = tAir;
					bestPos = airHitPos;
				}
			}
#endif

			// Route direct world-LOS hits on aircraft to their damage handlers, including hidden AI wheels.
			if (bestKind == ACE_HIT_WORLD && victim && victim->IsVehicle()) {
				CVehicle *pVicVeh = (CVehicle*)victim;
				int16 vicModel = pVicVeh->GetModelIndex();
				if (pVicVeh->IsPlane() && (vicModel == MI_AIRTRAIN || vicModel == MI_DEADDODO)) {
					planeSlot = CPools::GetVehiclePool()->GetJustIndex_NoFreeAssert(pVicVeh);
					bestKind = ACE_HIT_PLANE;
				} else if (pVicVeh->IsHeli()) {
					pHitHeli = (CHeli*)pVicVeh;
					bestKind = ACE_HIT_HELI;
#ifdef AIR_UNIT_MANAGER
				} else if (CAirUnitMgr::IsTargetableVehicle(pVicVeh)) {
					pHitAir = pVicVeh;
					bestKind = ACE_HIT_AIRUNIT;
#endif
				}
			}

			switch (bestKind) {
			case ACE_HIT_WORLD:
				if (pHeliGunSpec && pHeliGunSpec->bGunExplosiveVfx) {
					CWorld::TriggerExplosion(bestPos, 2.8f, 40.0f, shooter, true, EXPLOSION_GRENADE, shooter, 0.08f);
					CVehicleWeaponMgr::SpawnAutocannonImpact(bestPos, point.normal, victim, false,
						shooter == FindPlayerVehicle(), 1.18f, 0.86f, 1.06f, 48.0f);
				}
				break;
			case ACE_HIT_WATER: {
				victim = nil;
				const RwRGBA splashCol = { 215, 232, 245, 220 };
				CParticle::AddParticle(PARTICLE_BOAT_SPLASH, bestPos + CVector(0.0f, 0.0f, 0.08f),
					CVector(0.0f, 0.0f, 0.20f), nil, 0.70f, splashCol, 0, 0, 0, 750);
				for (int32 w = 0; w < 2; w++) {
					const float ang = CGeneral::GetRandomNumberInRange(0.0f, TWOPI);
					const float r = CGeneral::GetRandomNumberInRange(0.03f, 0.09f);
					const float vz = CGeneral::GetRandomNumberInRange(0.16f, 0.28f);
					CParticle::AddParticle(PARTICLE_BOAT_SPLASH,
						bestPos + CVector(Cos(ang) * 0.25f, Sin(ang) * 0.25f, 0.10f),
						CVector(Cos(ang) * r, Sin(ang) * r, vz), nil,
						CGeneral::GetRandomNumberInRange(0.50f, 0.85f),
						splashCol, 0, 0, 0, CGeneral::GetRandomNumberInRange(500, 850));
				}
				if (pHeliGunSpec && pHeliGunSpec->bGunExplosiveVfx) {
					CVehicleWeaponMgr::SpawnAutocannonImpact(bestPos, CVector(0.0f, 0.0f, 1.0f), nil, true,
						shooter == FindPlayerVehicle(), 1.15f, 0.86f, 1.06f, 48.0f);
				}
				break;
			}
			case ACE_HIT_PLANE: {
				victim = nil;
#ifdef MODERN_TPS_COMBAT
				CPlane *plane = nil;
				if(planeSlot >= 0 && planeSlot < CPools::GetVehiclePool()->GetSize()) {
					CVehicle *targetPlane = CPools::GetVehiclePool()->GetSlot(planeSlot);
					if(targetPlane && targetPlane->IsPlane())
						plane = static_cast<CPlane *>(targetPlane);
				}
				const float before = plane ? plane->m_fHealth : 0.0f;
				const bool wasDown = plane && plane->m_bHasBeenHit;
#endif
				CPlane::ApplyGunSegmentHit(planeSlot, bestPos, fRoundDmg);
#ifdef MODERN_TPS_COMBAT
				if(plane && !wasDown && (plane->m_bHasBeenHit || plane->m_fHealth < before)) {
#ifdef FIGHTER_MISSILES
					if(IsPlayerFixedWingShooter(shooter))
						CFighterMissiles::ReportHitFeedback(static_cast<CVehicle *>(shooter),
							plane->m_bHasBeenHit ? FIGHTER_HIT_DESTROYED : FIGHTER_HIT_DAMAGE);
					else
#endif
					if(IsTpsAttributedGunSource(shooter))
						QueueTpsHitMarker(plane->m_bHasBeenHit ? TPS_KILL : TPS_HIT, &bestPos);
				}
#endif
				break;
			}
			case ACE_HIT_HELI:
				victim = nil;
				if (pHeliGunSpec && pHeliGunSpec->bGunExplosiveVfx) {
					CVehicleWeaponMgr::SpawnAutocannonImpact(bestPos, CVector(0.0f, 0.0f, 1.0f), pHitHeli, false,
						shooter == FindPlayerVehicle(), 1.12f, 0.86f, 1.06f, 48.0f);
				} else {
					for (int32 s = 0; s < 12; s++)
						CParticle::AddParticle(PARTICLE_SPARK, bestPos, CVector(0.0f, 0.0f, 0.0f));
				}
#ifdef MODERN_TPS_COMBAT
				ApplyTpsTaskHeliDamage(pHitHeli, (int32)fRoundDmg, shooter, bestPos);
#else
				CHeli::ApplyBulletDamage(pHitHeli, (int32)fRoundDmg);
#endif
				break;
#ifdef AIR_UNIT_MANAGER
			case ACE_HIT_AIRUNIT: {
#ifdef AIR_VIGILANTE_MISSION
				// An actual cockpit hit can reach the pilot. Keep proximity grazes on the hull.
				if (victim == pHitAir && CAirUnitMgr::IsVigilanteVehicle(pHitAir)) {
					CEntity *occupant = victim;
					CColPoint cockpitPoint = point;
					CheckForShootingVehicleOccupant(&occupant, &cockpitPoint, WEAPONTYPE_HELICANNON, *fireSource, target);
					if (occupant && occupant == pHitAir->pDriver && occupant->IsPed()) {
						CPed *pilot = static_cast<CPed *>(occupant);
#ifdef MODERN_TPS_COMBAT
						ScopedTpsGunImpact impact(&cockpitPoint.point);
#endif
#if defined(MODERN_TPS_COMBAT) && defined(FIGHTER_MISSILES)
						const auto pilotDown = [pilot]() {
							return pilot->DyingOrDead() || pilot->m_objective == OBJECTIVE_LEAVE_CAR_AND_DIE;
						};
						const float before = pilot->m_fHealth + pilot->m_fArmour;
						const bool wasDown = pilotDown();
#endif
						pilot->InflictDamage(shooter, WEAPONTYPE_HELICANNON, fRoundDmg, PEDPIECE_HEAD, 0);
#if defined(MODERN_TPS_COMBAT) && defined(FIGHTER_MISSILES)
						const bool down = pilotDown();
						if(IsPlayerFixedWingShooter(shooter) && !wasDown &&
						   (down || pilot->m_fHealth + pilot->m_fArmour < before - .01f))
							CFighterMissiles::ReportHitFeedback(static_cast<CVehicle *>(shooter),
								down ? FIGHTER_HIT_DESTROYED : FIGHTER_HIT_DAMAGE);
#endif
						bestPos = cockpitPoint.point;
						victim = nil;
						break;
					}
				}
#endif
				victim = nil;
#ifdef MODERN_TPS_COMBAT
				ScopedTpsGunImpact impact(&bestPos);
#endif
				CAirUnitMgr::ApplyGunSegmentHit(pHitAir, shooter, fRoundDmg, bestPos);
				break;
			}
#endif
			case ACE_HIT_NONE:
			default:
				victim = nil;
				break;
			}

			target = bestPos;

			CCoronas::RegisterCorona((uint32)(uintptr)shooter + 95, 255, 205, 110, 235,
				*fireSource + shotDir * 0.22f, 0.52f, 250.0f, CCoronas::TYPE_NORMAL, CCoronas::FLARE_NONE,
				CCoronas::REFLECTION_ON, CCoronas::LOSCHECK_OFF, CCoronas::STREAK_OFF, 0.0f);
			if (pHeliGunSpec && pHeliGunSpec->bGunExplosiveVfx) {
				CCoronas::RegisterCorona((uint32)(uintptr)shooter + 96, 255, 244, 210, 255,
					*fireSource + shotDir * 0.30f, 0.36f, 250.0f, CCoronas::TYPE_STAR, CCoronas::FLARE_NONE,
					CCoronas::REFLECTION_ON, CCoronas::LOSCHECK_OFF, CCoronas::STREAK_OFF, 0.0f);
			}
			CFighterVulcanTracers::Spawn(*fireSource, bestPos, pJet->m_vecMoveSpeed);
		}
		else
		if (model == MI_HUNTER || model == MI_SEASPAR || model == MI_SPARROW)
		{
			float inaccuracyMult = 0.6f;
			target = shooter->GetForward();
			if (shooter->GetStatus() == STATUS_PLAYER)
			{
				target *= info->m_fRange;
				target += *fireSource;
				CWeapon::DoDriveByAutoAiming(FindPlayerPed(), (CVehicle*)shooter, fireSource, &target);
				target -= *fireSource;
				target.Normalise();
				if (model == MI_SEASPAR || model == MI_SPARROW)
					inaccuracyMult = 0.1f;
				else
					inaccuracyMult = 0.3f;
			}
			target.x += CGeneral::GetRandomNumberInRange(-0.2f, 0.2f) * inaccuracyMult;
			target.y += CGeneral::GetRandomNumberInRange(-0.2f, 0.2f) * inaccuracyMult;
			target.z += CGeneral::GetRandomNumberInRange(-0.1f, 0.1f) * inaccuracyMult;

			target.Normalise();
			target *= info->m_fRange;
			target += *fireSource;
			CWorld::pIgnoreEntity = shooter;
			ProcessLineOfSight(*fireSource, target, point, victim, m_eWeaponType, shooter, true, true, true, true, true, true, false);
			CWorld::pIgnoreEntity = nil;

			int32 rotSpeed = 1;
			if (m_eWeaponType == WEAPONTYPE_M4)
				rotSpeed = 4;

			CVector bulletPos;
			if (
#ifdef MODERN_TPS_COMBAT
				TestTpsTaskHeliDamage(fireSource, &target, &bulletPos, GetTaskHeliBulletDamage(m_eWeaponType), shooter)
#else
				CHeli::TestBulletCollision(fireSource, &target, &bulletPos, GetTaskHeliBulletDamage(m_eWeaponType))
#endif
			)
			{
				for (int32 i = 0; i < 16; i++)
					CParticle::AddParticle(PARTICLE_SPARK, bulletPos, CVector(0.0f, 0.0f, 0.0f), nil, 0.0f, rotSpeed);
			}
		}
		else
		{
			float shooterHeading = RADTODEG(shooter->GetForward().Heading());
			float shooterAngle = DEGTORAD(shooterHeading);

			CVector2D rotOffset(-Sin(shooterAngle), Cos(shooterAngle));
			rotOffset.Normalise();

			target = *fireSource;
			target.x += rotOffset.x * info->m_fRange;
			target.y += rotOffset.y * info->m_fRange;

			CParticle::HandleShootableBirdsStuff(shooter, *fireSource);
			if (shooter->IsPed() && ((CPed*)shooter)->bDoomAim && (shooter != FindPlayerPed() || !info->IsFlagSet(WEAPONFLAG_CANAIM)))
			{
				CWeapon::DoDoomAiming(shooter, fireSource, &target);
			}

			CWorld::bIncludeBikers = true;
			ProcessLineOfSight(*fireSource, target, point, victim, m_eWeaponType, shooter, true, true, true, true, true, false, false);
			CWorld::bIncludeBikers = false;

			int32 rotSpeed = 1;
			if (m_eWeaponType == WEAPONTYPE_M4)
				rotSpeed = 4;

			CVector bulletPos;
			if (
#ifdef MODERN_TPS_COMBAT
				TestTpsTaskHeliDamage(fireSource, &target, &bulletPos, GetTaskHeliBulletDamage(m_eWeaponType), shooter)
#else
				CHeli::TestBulletCollision(fireSource, &target, &bulletPos, GetTaskHeliBulletDamage(m_eWeaponType))
#endif
			)
			{
				for (int32 i = 0; i < 16; i++)
					CParticle::AddParticle(PARTICLE_SPARK, bulletPos, CVector(0.0f, 0.0f, 0.0f), nil, 0.0f, rotSpeed);
			}
		}
	}

	if ( shooter->IsPed() && victim)
	{
		CPed *ped = (CPed*)shooter;
#ifdef TACTICAL_NPC_COMBAT
		if (CNpcCombatAI::IsProtectedHit(ped, victim))
			return false;
#endif
		if (victim->IsPed() && !AllowsPedShot(ped, (CPed*)victim))
			return false;
	}

	if (shooter->IsPed())
		CEventList::RegisterEvent(EVENT_GUNSHOT, EVENT_ENTITY_PED, shooter, (CPed*)shooter, 1000);
	else if (shooter->IsVehicle() && ((CVehicle*)shooter)->pDriver)
		CEventList::RegisterEvent(EVENT_GUNSHOT, EVENT_ENTITY_VEHICLE, shooter, ((CVehicle*)shooter)->pDriver, 1000);

	if ( shooter == FindPlayerPed() )
	{
		if ( !(CTimer::GetFrameCounter() & 3) )
			MakePedsJumpAtShot((CPhysical*)shooter, fireSource, &target);
	}

#ifdef MODERN_TPS_COMBAT
	CVector flashMuzzle = *fireSource;
	if(tps && !calibrated) {
		if(m_eWeaponType == WEAPONTYPE_MINIGUN && player->m_pMinigunTopAtomic) {
			player->GetMinigunMuzzle(flashMuzzle, flashDirection);
			flashMuzzle += tpsStep;
		} else
			flashDirection = GetTpsHandBarrelDirection(player);
	}
#endif
	switch ( m_eWeaponType )
	{
		case WEAPONTYPE_M4:
		case WEAPONTYPE_RUGER:
		case WEAPONTYPE_M249:
		case WEAPONTYPE_M16A1:
		case WEAPONTYPE_M60:
		case WEAPONTYPE_MINIGUN:
		case WEAPONTYPE_HELICANNON:
		{
			static uint8 counter = 0;
			bool bIsAceGun = (fAceCustomDmg > 0.0f);

#ifdef MODERN_TPS_COMBAT
			if(tps)
				EmitTpsMuzzleFlash(flashMuzzle, flashDirection, m_eWeaponType == WEAPONTYPE_MINIGUN ? .12f : .10f, tpsFlashVel);
#endif

			if ( !bIsAceGun && (info->m_nFiringRate >= 50 || !(++counter & 1)) )
			{
#ifdef MODERN_TPS_COMBAT
				if(tps) {
					CPointLights::AddLight(CPointLights::LIGHT_POINT, flashMuzzle, CVector(0.0f, 0.0f, 0.0f),
						5.0f, 1.0f, 0.8f, 0.0f, CPointLights::FOG_NONE, false);
					CParticle::AddParticle(PARTICLE_GUNSMOKE2, flashMuzzle,
						flashDirection * CGeneral::GetRandomNumberInRange(0.05f, 0.25f) + tpsFlashVel * 0.35f);
				} else
#endif
				{
#ifdef FIX_BUGS
					AddGunFlashBigGuns(*fireSource, target);
#else
					AddGunFlashBigGuns(*fireSource, *fireSource + target);
#endif
				}

				CVector gunshellPos = *fireSource;
#ifdef MODERN_TPS_COMBAT
				if (calibrated)
					gunshellPos = shellOrigin;
				else
#endif
					gunshellPos -= CVector(0.65f*ahead.x, 0.65f*ahead.y, 0.0f);
				CVector dir = CrossProduct(CVector(ahead.x, ahead.y, 0.0f), CVector(0.0f, 0.0f, 5.0f));
				dir.Normalise2D();
				AddGunshell(shooter, gunshellPos, CVector2D(dir.x, dir.y), 0.02f);
			}

			break;
		}

		case WEAPONTYPE_UZI:
		case WEAPONTYPE_TEC9:
		case WEAPONTYPE_SILENCED_INGRAM:
		case WEAPONTYPE_MP5:
		{
			CPointLights::AddLight(CPointLights::LIGHT_POINT,
					*fireSource, CVector(0.0f, 0.0f, 0.0f), 5.0f,
					1.0f, 0.8f, 0.0f, CPointLights::FOG_NONE, false);

#ifdef MODERN_TPS_COMBAT
			if(tps)
				EmitTpsMuzzleFlash(flashMuzzle, flashDirection, .082f, tpsFlashVel);
			else
#endif
			{
				CVector gunflashPos = *fireSource;

				if ( shooterMoving )
					gunflashPos += CVector(1.5f*vel.x, 1.5f*vel.y, 0.0f);

				CParticle::AddParticle(PARTICLE_GUNFLASH_NOANIM, gunflashPos, CVector(0.0f, 0.0f, 0.0f), nil, 0.07f);
				gunflashPos += CVector(0.06f*ahead.x, 0.06f*ahead.y, 0.0f);
				CParticle::AddParticle(PARTICLE_GUNFLASH_NOANIM, gunflashPos, CVector(0.0f, 0.0f, 0.0f), nil, 0.05f);
				gunflashPos += CVector(0.04f*ahead.x, 0.04f*ahead.y, 0.0f);
				CParticle::AddParticle(PARTICLE_GUNFLASH_NOANIM, gunflashPos, CVector(0.0f, 0.0f, 0.0f), nil, 0.04f);
				gunflashPos += CVector(0.04f*ahead.x, 0.04f*ahead.y, 0.0f);
				CParticle::AddParticle(PARTICLE_GUNFLASH_NOANIM, gunflashPos, CVector(0.0f, 0.0f, 0.0f), nil, 0.03f);
				gunflashPos += CVector(0.03f*ahead.x, 0.03f*ahead.y, 0.0f);
				CParticle::AddParticle(PARTICLE_GUNFLASH_NOANIM, gunflashPos, CVector(0.0f, 0.0f, 0.0f), nil, 0.03f);
				gunflashPos += CVector(0.03f*ahead.x, 0.03f*ahead.y, 0.0f);
				CParticle::AddParticle(PARTICLE_GUNFLASH_NOANIM, gunflashPos, CVector(0.0f, 0.0f, 0.0f), nil, 0.02f);
				gunflashPos += CVector(0.02f*ahead.x, 0.02f*ahead.y, 0.0f);
				CParticle::AddParticle(PARTICLE_GUNFLASH_NOANIM, gunflashPos, CVector(0.0f, 0.0f, 0.0f), nil, 0.01f);
			}

			CVector gunsmokePos = *fireSource;
			CVector smokeDir(ahead.x, ahead.y, 0.0f);
#ifdef MODERN_TPS_COMBAT
			if (calibrated)
				smokeDir = flashDirection;
#endif
			float rnd = CGeneral::GetRandomNumberInRange(0.05f, 0.25f);
#ifdef MODERN_TPS_COMBAT
			const CVector smgSmokeVel = tps ? (smokeDir * rnd + tpsFlashVel * 0.35f) : (smokeDir * rnd);
#else
			const CVector smgSmokeVel = smokeDir * rnd;
#endif
			CParticle::AddParticle(PARTICLE_GUNSMOKE2, gunsmokePos, smgSmokeVel);

			CVector gunshellPos = *fireSource;
#ifdef MODERN_TPS_COMBAT
			if (calibrated)
				gunshellPos = shellOrigin;
			else
#endif
				gunshellPos -= CVector(0.2f*ahead.x, 0.2f*ahead.y, 0.0f);
			CVector dir = CrossProduct(CVector(ahead.x, ahead.y, 0.0f), CVector(0.0f, 0.0f, 5.0f));
			dir.Normalise2D();
			AddGunshell(shooter, gunshellPos, CVector2D(dir.x, dir.y), 0.015f);

			break;
		}

		case WEAPONTYPE_COLT45:
		case WEAPONTYPE_PYTHON:
		case WEAPONTYPE_SNIPERRIFLE:
		case WEAPONTYPE_LASERSCOPE:
		{
			CPointLights::AddLight(CPointLights::LIGHT_POINT,
					*fireSource, CVector(0.0f, 0.0f, 0.0f), 5.0f,
					1.0f, 0.8f, 0.0f, CPointLights::FOG_NONE, false);

#ifdef MODERN_TPS_COMBAT
			if(tps)
				EmitTpsMuzzleFlash(flashMuzzle, flashDirection, .077f, tpsFlashVel);
			else
#endif
			{
				CVector gunflashPos = *fireSource;

				if ( shooterMoving )
					gunflashPos += CVector(1.5f*vel.x, 1.5f*vel.y, 0.0f);

				CParticle::AddParticle(PARTICLE_GUNFLASH_NOANIM, gunflashPos, CVector(0.0f, 0.0f, 0.0f), nil, 0.06f);
				gunflashPos += CVector(0.06f*ahead.x, 0.06f*ahead.y, 0.0f);
				CParticle::AddParticle(PARTICLE_GUNFLASH_NOANIM, gunflashPos, CVector(0.0f, 0.0f, 0.0f), nil, 0.04f);
				gunflashPos += CVector(0.04f*ahead.x, 0.04f*ahead.y, 0.0f);
				CParticle::AddParticle(PARTICLE_GUNFLASH_NOANIM, gunflashPos, CVector(0.0f, 0.0f, 0.0f), nil, 0.02f);
			}

			CVector gunsmokePos = *fireSource;
			CVector smokeDir(ahead.x, ahead.y, 0.0f);
#ifdef MODERN_TPS_COMBAT
			if (calibrated)
				smokeDir = flashDirection;
			const CVector smokeCarry = tps ? (tpsFlashVel * 0.35f) : CVector(0.0f, 0.0f, 0.0f);
#else
			const CVector smokeCarry(0.0f, 0.0f, 0.0f);
#endif
			CParticle::AddParticle(PARTICLE_GUNSMOKE2, gunsmokePos, smokeDir * 0.10f + smokeCarry, nil, 0.005f);
			CParticle::AddParticle(PARTICLE_GUNSMOKE2, gunsmokePos, smokeDir * 0.15f + smokeCarry, nil, 0.015f);
			CParticle::AddParticle(PARTICLE_GUNSMOKE2, gunsmokePos, smokeDir * 0.20f + smokeCarry, nil, 0.025f);

			CVector gunshellPos = *fireSource;
#ifdef MODERN_TPS_COMBAT
			if (calibrated)
				gunshellPos = shellOrigin;
			else
#endif
				gunshellPos -= CVector(0.2f*ahead.x, 0.2f*ahead.y, 0.0f);
			CVector dir = CrossProduct(CVector(ahead.x, ahead.y, 0.0f), CVector(0.0f, 0.0f, 5.0f));
			dir.Normalise2D();
#ifdef FIX_BUGS
			if (m_eWeaponType != WEAPONTYPE_PYTHON
			 && m_eWeaponType != WEAPONTYPE_SNIPERRIFLE
			 && m_eWeaponType != WEAPONTYPE_LASERSCOPE)
#endif
				AddGunshell(shooter, gunshellPos, CVector2D(dir.x, dir.y), 0.015f);

			break;
		}
		default: break;
	}

	DoBulletImpact(shooter, victim, fireSource, &target, &point, ahead, source, fAceCustomDmg);
#ifdef MODERN_TPS_COMBAT
	if(tps)
		TpsFireKick(player);
#endif

	return true;
}

void
CWeapon::AddGunFlashBigGuns(CVector start, CVector end)
{
	CPointLights::AddLight(CPointLights::LIGHT_POINT,
		start, CVector(0.0f, 0.0f, 0.0f), 5.0f,
		1.0f, 0.8f, 0.0f, CPointLights::FOG_NONE, false);
	CVector gunflashPos = start;

	CVector shootVec = end - start;

	// Wtf did you do there R*?
	shootVec.Normalise();
	CVector2D ahead = shootVec;
	ahead.Normalise();

	CParticle::AddParticle(PARTICLE_GUNFLASH_NOANIM, gunflashPos, CVector(0.0f, 0.0f, 0.0f), nil, 0.08f);
	gunflashPos += CVector(0.06f * ahead.x, 0.06f * ahead.y, 0.0f);
	CParticle::AddParticle(PARTICLE_GUNFLASH_NOANIM, gunflashPos, CVector(0.0f, 0.0f, 0.0f), nil, 0.06f);
	gunflashPos += CVector(0.06f * ahead.x, 0.06f * ahead.y, 0.0f);
	CParticle::AddParticle(PARTICLE_GUNFLASH_NOANIM, gunflashPos, CVector(0.0f, 0.0f, 0.0f), nil, 0.06f);

	gunflashPos = start;
	gunflashPos += CVector(-0.1f * ahead.x, -0.1f * ahead.y, 0.0f);
	gunflashPos.z += 0.04f;
	CParticle::AddParticle(PARTICLE_GUNFLASH_NOANIM, gunflashPos, CVector(0.0f, 0.0f, 0.0f), nil, 0.04f);
	gunflashPos.z += 0.04f;
	CParticle::AddParticle(PARTICLE_GUNFLASH_NOANIM, gunflashPos, CVector(0.0f, 0.0f, 0.0f), nil, 0.02f);
	gunflashPos.z += 0.03f;
	CParticle::AddParticle(PARTICLE_GUNFLASH_NOANIM, gunflashPos, CVector(0.0f, 0.0f, 0.0f), nil, 0.02f);

	gunflashPos = start;
	gunflashPos += CVector(-0.1f * ahead.x, -0.1f * ahead.y, 0.0f);
	gunflashPos.z -= 0.04f;
	CParticle::AddParticle(PARTICLE_GUNFLASH_NOANIM, gunflashPos, CVector(0.0f, 0.0f, 0.0f), nil, 0.04f);
	gunflashPos.z -= 0.04f;
	CParticle::AddParticle(PARTICLE_GUNFLASH_NOANIM, gunflashPos, CVector(0.0f, 0.0f, 0.0f), nil, 0.02f);
	gunflashPos.z -= 0.03f;
	CParticle::AddParticle(PARTICLE_GUNFLASH_NOANIM, gunflashPos, CVector(0.0f, 0.0f, 0.0f), nil, 0.02f);

	CVector offset = CrossProduct(CVector(ahead.x, ahead.y, 0.0f), CVector(0.0f, 0.0f, 5.0f));
	offset.Normalise2D();

	gunflashPos = start;
	gunflashPos += CVector(-0.1f * ahead.x, -0.1f * ahead.y, 0.0f);
	gunflashPos += CVector(0.06f * offset.x, 0.06f * offset.y, 0.0f);
	CParticle::AddParticle(PARTICLE_GUNFLASH_NOANIM, gunflashPos, CVector(0.0f, 0.0f, 0.0f), nil, 0.04f);
	gunflashPos += CVector(0.04f * offset.x, 0.04f * offset.y, 0.0f);
	CParticle::AddParticle(PARTICLE_GUNFLASH_NOANIM, gunflashPos, CVector(0.0f, 0.0f, 0.0f), nil, 0.03f);
	gunflashPos += CVector(0.03f * offset.x, 0.03f * offset.y, 0.0f);
	CParticle::AddParticle(PARTICLE_GUNFLASH_NOANIM, gunflashPos, CVector(0.0f, 0.0f, 0.0f), nil, 0.02f);

	gunflashPos = start;
	gunflashPos += CVector(-0.1f * ahead.x, -0.1f * ahead.y, 0.0f);
	gunflashPos -= CVector(0.06f * offset.x, 0.06f * offset.y, 0.0f);
	CParticle::AddParticle(PARTICLE_GUNFLASH_NOANIM, gunflashPos, CVector(0.0f, 0.0f, 0.0f), nil, 0.04f);
	gunflashPos -= CVector(0.04f * offset.x, 0.04f * offset.y, 0.0f);
	CParticle::AddParticle(PARTICLE_GUNFLASH_NOANIM, gunflashPos, CVector(0.0f, 0.0f, 0.0f), nil, 0.03f);
	gunflashPos -= CVector(0.03f * offset.x, 0.03f * offset.y, 0.0f);
	CParticle::AddParticle(PARTICLE_GUNFLASH_NOANIM, gunflashPos, CVector(0.0f, 0.0f, 0.0f), nil, 0.02f);

	CVector gunsmokePos = start;
	float rnd = CGeneral::GetRandomNumberInRange(0.05f, 0.25f);
	CParticle::AddParticle(PARTICLE_GUNSMOKE2, gunsmokePos, CVector(ahead.x * rnd, ahead.y * rnd, 0.0f));
}

void
CWeapon::AddGunshell(CEntity *shooter, CVector const &source, CVector2D const &direction, float size)
{
	ASSERT(shooter!=nil);

	if ( shooter == nil)
		return;

	CVector dir(direction.x*0.05f, direction.y*0.05f, CGeneral::GetRandomNumberInRange(0.02f, 0.08f));

	static CVector prevEntityPosition(0.0f, 0.0f, 0.0f);
	CVector entityPosition = shooter->GetPosition();

	CVector diff = entityPosition - prevEntityPosition;

	if ( Abs(diff.x)+Abs(diff.y)+Abs(diff.z) > 1.5f )
	{
		prevEntityPosition = entityPosition;

		CParticle::AddParticle(PARTICLE_GUNSHELL_FIRST,
			source, dir, nil, size, CGeneral::GetRandomNumberInRange(-20.0f, 20.0f));
	}
	else
	{
		CParticle::AddParticle(PARTICLE_GUNSHELL,
			source, dir, nil, size, CGeneral::GetRandomNumberInRange(-20.0f, 20.0f));
	}
}


void
CWeapon::ShootTyre(CVehicle *vehicle, uint8 wheel, const CEntity *shooter)
{
	vehicle->BurstTyre(wheel, true);
	CSellerTruck::OnTyreShot(vehicle, shooter);
}

void
CWeapon::DoBulletImpact(CEntity *shooter, CEntity *victim,
		CVector *source, CVector *target, CColPoint *point, CVector2D ahead, const CVector &rayOrigin, float customDamage)
{
	ASSERT(shooter!=nil);
	ASSERT(source!=nil);
	ASSERT(target!=nil);
	ASSERT(point!=nil);
#ifdef MODERN_TPS_COMBAT
	ScopedTpsGunImpact tpsImpact(victim ? &point->point : nil);
#endif

	CWeaponInfo *info = GetInfo();
	float impactDamage = (customDamage > 0.0f) ? customDamage : (float)info->m_nDamage;

	if ( victim )
	{
		if (shooter)
		{
			if (shooter && shooter->IsPed() && ((CPed*)shooter)->m_attachedTo == victim)
				return;

			if (shooter->IsPed() && !((CPed*)shooter)->IsPlayer())
			{
				CPed* shooterPed = (CPed*)shooter;
				CEntity* guyWePointGun = shooterPed->m_pPointGunAt;
				if (guyWePointGun)
				{
					if (victim != guyWePointGun)
					{
						float distWithAim = (guyWePointGun->GetPosition() - shooter->GetPosition()).Magnitude();
						float distWithBullet = (point->point - shooter->GetPosition()).Magnitude();
						if (distWithAim > 0.1f && distWithBullet > 0.1f)
						{
							// Normalize
							CVector aimDir = (guyWePointGun->GetPosition() - shooter->GetPosition()) * (1.0f / distWithAim);
							CVector bulletDir = (point->point - shooter->GetPosition()) * (1.0f / distWithBullet);

							float dotProd = DotProduct(aimDir, bulletDir);
							float aimAndBulletAngle;
							if (dotProd <= 0.35f)
								aimAndBulletAngle = PI;
							else
								aimAndBulletAngle = Acos(dotProd);

							if (aimAndBulletAngle <= DEGTORAD(45.0f) && (aimAndBulletAngle <= DEGTORAD(15.0f) || distWithBullet / distWithAim >= 0.75f) && distWithBullet / distWithAim >= 0.99f)
							{
								shooterPed->bObstacleShowedUpDuringKillObjective = false;
								shooterPed->m_shotTime = 0;
							}
							else if (
#ifdef TACTICAL_NPC_COMBAT
								!CNpcCombatAI::IgnoreCoverObstacleHit(shooterPed, victim, *source, point->point)
#else
								true
#endif
							)
							{
								shooterPed->bObstacleShowedUpDuringKillObjective = true;
								shooterPed->m_shootTimer = 0;
								shooterPed->m_shotTime = CTimer::GetTimeInMilliseconds();
								if (distWithAim < 10.0f)
									shooterPed->SetAttackTimer(1500);
								else
									shooterPed->SetAttackTimer(3000);
							}
						}
					}
				}
			}
		}
		CGlass::WasGlassHitByBullet(victim, point->point);

		CVector traceTarget = point->point;
		if (customDamage <= 0.0f)
			CBulletTraces::AddTrace(source, &traceTarget, m_eWeaponType, shooter);

		CountPlayerHit(shooter, victim);
#ifdef MODERN_TPS_COMBAT
		CEntity *originalShooter = shooter;
#endif
		if (victim->IsPed() && shooter->IsVehicle() && ((CVehicle*)shooter)->pDriver)
			shooter = ((CVehicle*)shooter)->pDriver;

		if (victim->IsPed() && shooter->IsPed() && !SameGunTeam((CPed*)shooter, (CPed*)victim))
		{
#ifdef MODERN_TPS_COMBAT
			ScopedTpsGunSource driverAlias(originalShooter, originalShooter != shooter);
#endif
			CPed *victimPed = (CPed *)victim;
			if ( !victimPed->DyingOrDead() && victim != shooter )
			{
				// Shared handheld damage only. Keep muzzle effects and special rounds independent.
				if (customDamage <= 0.0f && (m_eWeaponType == WEAPONTYPE_PYTHON || m_eWeaponType == WEAPONTYPE_MP5)) {
					const bool python = m_eWeaponType == WEAPONTYPE_PYTHON;
					const float distance = (point->point - rayOrigin).Magnitude();
					const float t = Clamp((distance - (python ? 15.0f : 20.0f)) / (python ? 15.0f : 25.0f), 0.0f, 1.0f);
					impactDamage *= 1.0f - (python ? 0.35f : 0.20f) * t * t * (3.0f - 2.0f * t);
				}
				CVector pos = victimPed->GetPosition();

				CVector2D posOffset(source->x-pos.x, source->y-pos.y);
				int32 localDir = victimPed->GetLocalDirection(posOffset);

				victimPed->ReactToAttack(shooter);

				if ( !victimPed->IsPedInControl() || victimPed->bIsDucking )
				{
					victimPed->InflictDamage(shooter, m_eWeaponType, impactDamage, (ePedPieceTypes)point->pieceB, localDir);
				}
				else
				{
					if ( victimPed->bCanBeShotInVehicle && (IsShotgun(m_eWeaponType) ||
						(!victimPed->IsPlayer() && (m_eWeaponType == WEAPONTYPE_HELICANNON || m_eWeaponType == WEAPONTYPE_M60 || m_eWeaponType == WEAPONTYPE_PYTHON))))
					{
						posOffset.Normalise();
						victimPed->bIsStanding = false;

						victimPed->ApplyMoveForce(posOffset.x*-5.0f, posOffset.y*-5.0f, 5.0f);
						victimPed->SetFall(1500, AnimationId(ANIM_STD_HIGHIMPACT_FRONT + localDir), false);

						victimPed->InflictDamage(shooter, m_eWeaponType, impactDamage, (ePedPieceTypes)point->pieceB, localDir);
					}
					else
					{
						if ( victimPed->IsPlayer() )
						{
							CPlayerPed *victimPlayer = (CPlayerPed *)victimPed;
							if ( victimPlayer->m_nHitAnimDelayTimer < CTimer::GetTimeInMilliseconds() && victimPed->m_nPedState != PED_DRIVING )
							{
								victimPed->ClearAttackByRemovingAnim();

								CAnimBlendAssociation *asoc = CAnimManager::AddAnimation(victimPed->GetClump(), ASSOCGRP_STD, AnimationId(ANIM_STD_HITBYGUN_FRONT + localDir));
								ASSERT(asoc!=nil);

								asoc->blendAmount = 0.0f;
								asoc->blendDelta  = 8.0f;

								if ( m_eWeaponType == WEAPONTYPE_M4 )
									victimPlayer->m_nHitAnimDelayTimer = CTimer::GetTimeInMilliseconds() + 2500;
								else
									victimPlayer->m_nHitAnimDelayTimer = CTimer::GetTimeInMilliseconds() + 1000;
							}
						}
						else
						{
							victimPed->ClearAttackByRemovingAnim();

							CAnimBlendAssociation *asoc = CAnimManager::AddAnimation(victimPed->GetClump(), ASSOCGRP_STD, AnimationId(ANIM_STD_HITBYGUN_FRONT + localDir));
							ASSERT(asoc!=nil);

							asoc->blendAmount = 0.0f;
							asoc->blendDelta  = 8.0f;
						}

						victimPed->InflictDamage(shooter, m_eWeaponType, impactDamage, (ePedPieceTypes)point->pieceB, localDir);
					}
				}

				if ( victimPed->m_nPedType == PEDTYPE_COP )
					CEventList::RegisterEvent(EVENT_SHOOT_COP, EVENT_ENTITY_PED, victim, (CPed*)shooter, 10000);
				else
					CEventList::RegisterEvent(EVENT_SHOOT_PED, EVENT_ENTITY_PED, victim, (CPed*)shooter, 10000);

				if ( CGame::nastyGame )
				{
					uint8 bloodAmount = 8;
					if ( IsShotgun(m_eWeaponType) || m_eWeaponType == WEAPONTYPE_HELICANNON )
						bloodAmount = 32;

					CVector dir = (point->point - victim->GetPosition()) * 0.01f;
					dir.z = 0.01f;

					if ( victimPed->GetIsOnScreen() )
					{
						for ( uint8 i = 0; i < bloodAmount; i++ )
							CParticle::AddParticle(PARTICLE_BLOOD_SMALL, point->point, dir);
					}

					if (m_eWeaponType == WEAPONTYPE_MINIGUN)
					{
						CParticle::AddParticle(PARTICLE_TEST, point->point, CVector(0.f, 0.f, 0.f), nil, 0.f, 0, 0, 0, 0);
						CParticle::AddParticle(PARTICLE_TEST, point->point + CVector(0.2f, -0.2f, 0.f), CVector(0.f, 0.f, 0.f), nil, 0.f, 0, 0, 0, 0);
						CParticle::AddParticle(PARTICLE_TEST, point->point + CVector(-0.2f, 0.2f, 0.f), CVector(0.f, 0.f, 0.f), nil, 0.f, 0, 0, 0, 0);
					}
				}
			}
			else
			{
				if ( CGame::nastyGame )
				{
					CVector dir = (point->point - victim->GetPosition()) * 0.01f;
					dir.z = 0.01f;

					if ( victim->GetIsOnScreen() )
					{
						for ( int32 i = 0; i < 8; i++ )
							CParticle::AddParticle(PARTICLE_BLOOD_SMALL, point->point + CVector(0.0f, 0.0f, 0.15f), dir);
					}

					if ( victimPed->Dead() )
					{
						CAnimBlendAssociation *asoc;
						if ( RpAnimBlendClumpGetFirstAssociation(victimPed->GetClump(), ASSOC_FRONTAL) )
							asoc = CAnimManager::BlendAnimation(victimPed->GetClump(), ASSOCGRP_STD, ANIM_STD_HIT_FLOOR_FRONT, 8.0f);
						else
							asoc = CAnimManager::BlendAnimation(victimPed->GetClump(), ASSOCGRP_STD, ANIM_STD_HIT_FLOOR,   8.0f);

						if ( asoc )
						{
							asoc->SetCurrentTime(0.0f);
							asoc->flags |= ASSOC_RUNNING;
							asoc->flags &= ~ASSOC_FADEOUTWHENDONE;
						}
					}
				}
			}
		}
		else
		{
			switch ( victim->GetType() )
			{
				case ENTITY_TYPE_BUILDING:
				{
					for ( int32 i = 0; i < 16; i++ )
						CParticle::AddParticle(PARTICLE_SPARK, point->point, point->normal*0.05f);

#ifndef FIX_BUGS
					CVector dist = point->point - (*source);
					float distMagnitude = dist.Magnitude();
					CVector smokePos = point->point - Max(distMagnitude / 10.0f, 0.2f) * dist / distMagnitude;
#else
				    CVector smokePos = point->point;
#endif // !FIX_BUGS

					smokePos.x += CGeneral::GetRandomNumberInRange(-0.2f, 0.2f);
					smokePos.y += CGeneral::GetRandomNumberInRange(-0.2f, 0.2f);
					smokePos.z += CGeneral::GetRandomNumberInRange(-0.2f, 0.2f);

					CParticle::AddParticle(PARTICLE_BULLETHIT_SMOKE, smokePos, CVector(0.0f, 0.0f, 0.0f));

					break;
				}
				case ENTITY_TYPE_VEHICLE:
				{
					if (point->pieceB >= CAR_PIECE_WHEEL_LF && point->pieceB <= CAR_PIECE_WHEEL_RR) {
						ShootTyre((CVehicle*)victim, point->pieceB, shooter);

						for (int32 i = 0; i < 4; i++)
							CParticle::AddParticle(PARTICLE_BULLETHIT_SMOKE, point->point, point->normal * 0.05f);
					}
					else
					{
						CVehicle *vehicle = static_cast<CVehicle *>(victim);
						if (m_eWeaponType == WEAPONTYPE_MP5 && customDamage <= 0.0f &&
						    shooter->IsPed() && !static_cast<CPed *>(shooter)->bInVehicle &&
						    CGroundVehicleMgr::GetArmorClass(vehicle) == GROUND_ARMOR_NONE)
							impactDamage *= 0.80f;
						vehicle->InflictDamage(shooter, m_eWeaponType, impactDamage, point->point);

						for (int32 i = 0; i < 16; i++)
							CParticle::AddParticle(PARTICLE_SPARK, point->point, point->normal * 0.05f);

#ifndef FIX_BUGS
						CVector dist = point->point - (*source);
						CVector offset = dist - Max(0.2f * dist.Magnitude(), 0.5f) * CVector(ahead.x, ahead.y, 0.0f);
						CVector smokePos = *source + offset;
#else
						CVector smokePos = point->point;
#endif

						CParticle::AddParticle(PARTICLE_BULLETHIT_SMOKE, smokePos, CVector(0.0f, 0.0f, 0.0f));
					}


					if ( shooter->IsPed() )
					{
						CPed *shooterPed = (CPed *)shooter;

						if (shooterPed->CharCreatedBy != MISSION_CHAR && !shooterPed->bStopAndShoot &&
						    !shooterPed->m_attachedTo && shooterPed->bDuckAndCover && shooterPed->bKindaStayInSamePlace &&
						    victim != shooterPed->m_pPointGunAt &&
						    (point->point - *source).MagnitudeSqr() < SQR(4.0f))
							shooterPed->LeaveTemporaryCover(15000);
					}

					break;
				}
				case ENTITY_TYPE_OBJECT:
				{
					for ( int32 i = 0; i < 8; i++ )
						CParticle::AddParticle(PARTICLE_SPARK, point->point, point->normal*0.05f);

					CObject *victimObject = (CObject *)victim;

					if ( !victimObject->bInfiniteMass && victimObject->m_fCollisionDamageMultiplier < 99.9f)
					{
						victimObject->ApplyBulletImpulse(point->normal * -4.0f);
					} else if (victimObject->m_nCollisionDamageEffect >= DAMAGE_EFFECT_SMASH_COMPLETELY) {
						victimObject->ObjectDamage(50.f);
					}

					break;
				}
				default: break;
			}
		}

		switch ( victim->GetType() )
		{
			case ENTITY_TYPE_BUILDING:
			{
				PlayOneShotScriptObject(SCRIPT_SOUND_BULLET_HIT_GROUND_1, point->point);
				break;
			}
			case ENTITY_TYPE_VEHICLE:
			{
				DMAudio.PlayOneShot(((CPhysical*)victim)->m_audioEntityId, SOUND_WEAPON_HIT_VEHICLE, 1.0f);
				break;
			}
			case ENTITY_TYPE_PED:
			{
				DMAudio.PlayOneShot(((CPhysical*)victim)->m_audioEntityId, SOUND_WEAPON_HIT_PED, 1.0f);
				((CPed*)victim)->Say(SOUND_PED_BULLET_HIT);
				break;
			}
			case ENTITY_TYPE_OBJECT:
			{
				PlayOneShotScriptObject(SCRIPT_SOUND_BULLET_HIT_GROUND_2, point->point);
				break;
			}
			case ENTITY_TYPE_DUMMY:
			{
				PlayOneShotScriptObject(SCRIPT_SOUND_BULLET_HIT_GROUND_3, point->point);
				break;
			}
			default: break;
		}
	}
	else
	if (customDamage <= 0.0f)
		CBulletTraces::AddTrace(source, target, m_eWeaponType, shooter);

	if ( shooter == FindPlayerPed() )
		CPad::GetPad(0)->StartShake_Distance(240, 128, FindPlayerPed()->GetPosition().x, FindPlayerPed()->GetPosition().y, FindPlayerPed()->GetPosition().z);

	BlowUpExplosiveThings(victim, shooter);
}


struct ShotgunPattern {
	int count, center;
	float fadeStart, fadeEnd, pedFloor, vehicleFloor;
	float angles[6]; // Horizontal degrees, mirrored as one fan per shot.

	float Damage(float base, float distance, bool vehicle) const
	{
		const float t = Clamp((distance - fadeStart) / (fadeEnd - fadeStart), 0.0f, 1.0f);
		return base * (1.0f - (1.0f - (vehicle ? vehicleFloor : pedFloor)) * t*t*(3.0f - 2.0f*t));
	}
};

bool
CWeapon::FireShotgun(CEntity *shooter, CVector *fireSource)
{
	if (!GunTargetReady(shooter))
		return false;
#ifdef MODERN_TPS_COMBAT
	ScopedTpsGunSource shot(shooter);
	CPlayerPed *player = FindPlayerPed();
	const CTpsWeaponTuning *tuning = GetTpsWeaponTuning(m_eWeaponType);
	const bool tps = player && shooter == player && tuning && tuning->isShotgun && IsModernTpsActive(player);
#endif
	ASSERT(shooter!=nil);
	ASSERT(fireSource!=nil);

	CWeaponInfo *info = GetInfo();

	float heading = RADTODEG(shooter->GetForward().Heading());
	float angle   = DEGTORAD(heading);

	CVector2D rotOffset(-Sin(angle), Cos(angle));
	rotOffset.Normalise();

	CVector smokeDir(rotOffset.x, rotOffset.y, 0.0f);
#ifdef MODERN_TPS_COMBAT
	CVector meshOrigin, flashDirection, shellOrigin;
	CVector tpsStep(0.0f, 0.0f, 0.0f);
	CVector tpsFlashVel(0.0f, 0.0f, 0.0f);
	CVector tpsFireSource = *fireSource;
	if(tps) {
		GetTpsMoveCompensation(player, tpsStep, tpsFlashVel);
		if (player->GetWeapon() == this && player->m_pedIK.GetTpsEffectPoints(meshOrigin, flashDirection, shellOrigin)) {
			meshOrigin += tpsStep;
			shellOrigin += tpsStep;
			tpsFireSource = meshOrigin;
			smokeDir = flashDirection;
		} else {
			tpsFireSource += tpsStep;
			flashDirection = GetTpsHandBarrelDirection(player);
		}
		fireSource = &tpsFireSource;
		if (GunBarrelBlocked(player, *fireSource, true))
			return false;
		EmitTpsMuzzleFlash(*fireSource, flashDirection, .11f, tpsFlashVel);
	} else
#endif
	{
		CVector gunflashPos = *fireSource;
		gunflashPos += CVector(rotOffset.x*0.1f, rotOffset.y*0.1f, 0.0f);
		CParticle::AddParticle(PARTICLE_GUNFLASH, gunflashPos, CVector(0.0f, 0.0f, 0.0f), nil, 0.0f);
		gunflashPos += CVector(rotOffset.x*0.1f, rotOffset.y*0.1f, 0.0f);
		CParticle::AddParticle(PARTICLE_GUNFLASH, gunflashPos, CVector(0.0f, 0.0f, 0.0f), nil, 0.15f);
		gunflashPos += CVector(rotOffset.x*0.1f, rotOffset.y*0.1f, 0.0f);
		CParticle::AddParticle(PARTICLE_GUNFLASH, gunflashPos, CVector(0.0f, 0.0f, 0.0f), nil, 0.2f);
		CParticle::AddParticle(PARTICLE_GUNFLASH, *fireSource, CVector(0.0f, 0.0f, 0.0f), nil, 0.0f);
	}

	CVector gunsmokePos = *fireSource;
#ifdef MODERN_TPS_COMBAT
	const CVector smokeCarry = tpsFlashVel * 0.35f;
#else
	const CVector smokeCarry(0.0f, 0.0f, 0.0f);
#endif
	CParticle::AddParticle(PARTICLE_GUNSMOKE2, gunsmokePos, smokeDir * 0.10f + smokeCarry, nil, 0.1f);
	CParticle::AddParticle(PARTICLE_GUNSMOKE2, gunsmokePos, smokeDir * 0.15f + smokeCarry, nil, 0.1f);
	CParticle::AddParticle(PARTICLE_GUNSMOKE2, gunsmokePos, smokeDir * 0.20f + smokeCarry, nil, 0.1f);
	CParticle::AddParticle(PARTICLE_GUNSMOKE2, gunsmokePos, smokeDir * 0.25f + smokeCarry, nil, 0.1f);

	CEventList::RegisterEvent(EVENT_GUNSHOT, EVENT_ENTITY_PED, shooter, (CPed*)shooter, 1000);

	CPointLights::AddLight(CPointLights::LIGHT_POINT, *fireSource, CVector(0.0, 0.0, 0.0), 5.0f,
							1.0f, 0.8f, 0.0f, CPointLights::FOG_NONE, false);

	float shooterAngle;

	if ( shooter->IsPed() && ((CPed*)shooter)->m_pPointGunAt != nil )
	{
		CEntity *threatAttack = ((CPed*)shooter)->m_pPointGunAt;
		shooterAngle = CGeneral::GetAngleBetweenPoints(threatAttack->GetPosition().x, threatAttack->GetPosition().y,
														(*fireSource).x, (*fireSource).y);
	}
	else
		shooterAngle = RADTODEG(shooter->GetForward().Heading());

	static const ShotgunPattern pump = {5, 2, 8, 30, 0.50f, 0.75f, {4.5f, 2.25f, 0, -2.25f, -4.5f}};
	static const ShotgunPattern spas = {4, 1, 6, 24, 0.45f, 0.70f, {3, 0, -1.5f, -3}};
	static const ShotgunPattern stubby = {6, 2, 4, 15, 0.35f, 0.65f, {9, 4.5f, 0, -2.25f, -4.5f, -9}};
	const ShotgunPattern &pattern = m_eWeaponType == WEAPONTYPE_SHOTGUN ? pump :
		m_eWeaponType == WEAPONTYPE_SPAS12_SHOTGUN ? spas : stubby;
	const int shootsAtOnce = pattern.count;
	const int checkObstacleOnShootNo = pattern.center;
	const float mirror = (CGeneral::GetRandomNumber() & 1) ? 1.0f : -1.0f;
	CPed *reacted[ARRAY_SIZE(pattern.angles)];
	int numReacted = 0;
	// Keep impact particles within the old 3/3/5 pellet budgets.
	const int sparks = 16 * (m_eWeaponType == WEAPONTYPE_STUBBY_SHOTGUN ? 5 : 3) / shootsAtOnce;
#ifdef MODERN_TPS_COMBAT
	CVector bridge, direction;
	const bool tpsRay = tps && TpsAimRay(*fireSource, bridge, direction);
	const bool shortBlocked = tpsRay && TpsGunBridgeBlocked(shooter, *fireSource, bridge);
	const float spread = tpsRay ? TpsSpread(player) : 0.0f;
#else
	const bool shortBlocked = false;
#endif
	const bool allowProximity = shooter == FindPlayerPed() && !shortBlocked;
	int32 heliHits = 0;
	bool statUpdated = false;

	for ( int32 i = 0; i < shootsAtOnce; i++ )
	{
		const float offset = mirror * pattern.angles[i];
		const float shootAngle = DEGTORAD(shooterAngle + offset);
		CVector2D shootRot(-Sin(shootAngle), Cos(shootAngle));
		shootRot.Normalise();

		CVector source = *fireSource, target;
		CColPoint point;
		CEntity *victim = nil;

#ifdef MODERN_TPS_COMBAT
		if(tpsRay) {
			source = shortBlocked ? *fireSource : bridge;
			target = shortBlocked ? bridge : source + TpsConeDirection(direction, i == pattern.center ? spread * 0.5f : spread) * info->m_fRange;
			TraceTpsShot(shooter, source, target, point, victim);
		} else
#endif
		if ( shooter == FindPlayerPed() && (
#ifdef MODERN_TPS_COMBAT
			tps ||
#endif
			TheCamera.Cams[0].Using3rdPersonMouseCam()) )
		{
			CVector Left;
#ifdef FREE_CAM
			if (CCamera::bFreeCam) {
				CPlayerPed* shooterPed = (CPlayerPed*)shooter;
				Find3rdPersonCamTargetVectorFromCachedVectors(1.0f, *fireSource, source, target, shooterPed->m_cachedCamSource, shooterPed->m_cachedCamFront, shooterPed->m_cachedCamUp);
				Left = CrossProduct(shooterPed->m_cachedCamFront, shooterPed->m_cachedCamUp);
			}
			else
#endif
			{
				TheCamera.Find3rdPersonCamTargetVector(1.0f, *fireSource, source, target);
				Left = CrossProduct(TheCamera.Cams[TheCamera.ActiveCam].Front, TheCamera.Cams[TheCamera.ActiveCam].Up);
			}

			float f = -DEGTORAD(offset);
			target  = f * Left + target - source;
			target *= info->m_fRange;
			target += source;
			CWorld::bIncludeCarTyres = true;
			CWorld::bIncludeBikers = true;
			CWorld::bIncludeDeadPeds = true;
			ProcessLineOfSight(source, target, point, victim, m_eWeaponType, shooter, true, true, true, true, true, false, false);
			CWorld::bIncludeDeadPeds = false;
			CWorld::bIncludeCarTyres = false;
			CWorld::bIncludeBikers = false;
		}
		else
		{
			target = source;
			target.x += shootRot.x * info->m_fRange;
			target.y += shootRot.y * info->m_fRange;

			if ( shooter->IsPed() )
			{
				CPed *shooterPed = (CPed *)shooter;

				if ( shooterPed->m_pPointGunAt == nil )
					DoDoomAiming(shooter, fireSource, &target);
				else
				{
					CVector pos;
					if (shooterPed->m_pPointGunAt->IsPed()) {
						((CPed*)shooterPed->m_pPointGunAt)->m_pedIK.GetComponentPosition(pos, PED_MID);
#ifdef TACTICAL_NPC_COMBAT
						CNpcCombatAI::AdjustShotgunTarget(shooterPed, pos);
#endif
					} else {
						pos = ((CPed*)shooterPed->m_pPointGunAt)->GetPosition();
					}

					float distToTarget = Max((pos - (*fireSource)).Magnitude2D(), 0.01f);
					target.z += info->m_fRange / distToTarget * (pos.z - target.z);
				}
			}
			if (shooter == FindPlayerPed())
				CWorld::bIncludeDeadPeds = true;

			CWorld::bIncludeBikers = true;
			ProcessLineOfSight(source, target, point, victim, m_eWeaponType, shooter, true, true, true, true, true, false, false);
			CWorld::bIncludeDeadPeds = false;
			CWorld::bIncludeBikers = false;
		}
#ifdef TACTICAL_NPC_COMBAT
		// Check the cover vehicle before a window hit can replace it with an occupant.
		if (victim && victim->IsVehicle() && shooter->IsPed() && CNpcCombatAI::IsProtectedHit(static_cast<CPed *>(shooter), victim)) {
			CBulletTraces::AddTrace(fireSource, &point.point, m_eWeaponType, shooter);
			continue;
		}
#endif
		if (CHeli *heli = ResolveGunVehicleHit(m_eWeaponType, source, target, allowProximity, point, victim)) {
			// Divide one trigger's mission-heli damage across the pellet count.
			const int32 total = GetTaskHeliBulletDamage(m_eWeaponType);
			const int32 damage = total / shootsAtOnce + (heliHits < total % shootsAtOnce ? 1 : 0);
			++heliHits;
			const uint32 before = heli->m_nBulletDamage;
#ifdef MODERN_TPS_COMBAT
			ApplyTpsTaskHeliDamage(heli, damage, shooter, target);
#else
			CHeli::ApplyBulletDamage(heli, damage);
#endif
			if (!statUpdated && heli->m_nBulletDamage != before)
				statUpdated = CountPlayerHit(shooter, heli);
			CBulletTraces::AddTrace(fireSource, &target, m_eWeaponType, shooter);
			continue;
		}

		if ( victim )
		{
			// A blocked pellet ends at the first contact. Do not retrace through a teammate.
			if (shooter->IsPed() && victim->IsPed()) {
				CPed *ped = (CPed*)shooter;
				bool blocked = victim == shooter || !AllowsPedShot(ped, (CPed*)victim) || SameGunTeam(ped, (CPed*)victim);
#ifdef TACTICAL_NPC_COMBAT
				blocked = blocked || CNpcCombatAI::IsProtectedHit(ped, victim);
#endif
				if (blocked) {
					CBulletTraces::AddTrace(fireSource, &point.point, m_eWeaponType, shooter);
					continue;
				}
			}
#ifdef MODERN_TPS_COMBAT
			ScopedTpsGunImpact impact(&point.point);
#endif
			if (!statUpdated)
				statUpdated = CountPlayerHit(shooter, victim);
			CGlass::WasGlassHitByBullet(victim, point.point);
			CWeapon::BlowUpExplosiveThings(victim, shooter);
			if (i == checkObstacleOnShootNo)
			{
				if (shooter)
				{
					if (shooter->IsPed() && !((CPed*)shooter)->IsPlayer())
					{
						CPed *shooterPed = (CPed*)shooter;
						CEntity *guyWePointGun = shooterPed->m_pPointGunAt;
						if (guyWePointGun)
						{
							if (victim != guyWePointGun)
							{
								float distWithAim = (guyWePointGun->GetPosition() - shooter->GetPosition()).Magnitude();
								float distWithBullet = (point.point - shooter->GetPosition()).Magnitude();
								if (distWithAim > 0.1f && distWithBullet > 0.1f)
								{
									// Normalize
									CVector aimDir = (guyWePointGun->GetPosition() - shooter->GetPosition()) * (1.0f / distWithAim);
									CVector bulletDir = (point.point - shooter->GetPosition()) * (1.0f / distWithBullet);

									float dotProd = DotProduct(aimDir, bulletDir);
									float aimAndBulletAngle;
									if (dotProd <= 0.35f)
										aimAndBulletAngle = PI;
									else
										aimAndBulletAngle = Acos(dotProd);

									if (aimAndBulletAngle <= DEGTORAD(45.0f) && (aimAndBulletAngle <= DEGTORAD(15.0f) || distWithBullet / distWithAim >= 0.75f) && distWithBullet / distWithAim >= 0.99f)
									{
										shooterPed->bObstacleShowedUpDuringKillObjective = false;
										shooterPed->m_shotTime = 0;
									}
									else if (
#ifdef TACTICAL_NPC_COMBAT
										!CNpcCombatAI::IgnoreCoverObstacleHit(shooterPed, victim, *fireSource, point.point)
#else
										true
#endif
									)
									{
										shooterPed->bObstacleShowedUpDuringKillObjective = true;
										shooterPed->m_shootTimer = 0;
										shooterPed->m_shotTime = CTimer::GetTimeInMilliseconds();
										if (distWithAim < 10.0f)
											shooterPed->SetAttackTimer(1500);
										else
											shooterPed->SetAttackTimer(3000);
									}
								}
							}
						}
					}
				}
			}
			CBulletTraces::AddTrace(fireSource, &point.point, m_eWeaponType, shooter);

			if ( victim->IsPed() )
			{
				CPed *victimPed = (CPed *)victim;
				if ( !victimPed->DyingOrDead() && victim != shooter )
				{
					CVector pos = victimPed->GetPosition();

					CVector2D posOffset((*fireSource).x-pos.x, (*fireSource).y-pos.y);
					int32 localDir = victimPed->GetLocalDirection(posOffset);

					// Damage stacks per pellet, but a shell only knocks each victim down once.
					int hit = 0;
					while (hit < numReacted && reacted[hit] != victimPed)
						++hit;
					if (hit == numReacted) {
						reacted[numReacted++] = victimPed;
						victimPed->ReactToAttack(shooter);   // damage below already uses shooter

						if (!victimPed->bInVehicle && !victimPed->m_attachedTo) {
							posOffset.Normalise();
							const bool knockDown = victimPed->bCanBeShotInVehicle &&
								victimPed->m_getUpTimer <= CTimer::GetTimeInMilliseconds() - 3000;
							if (victimPed->bIsStanding && knockDown) {
								victimPed->bIsStanding = false;
								victimPed->ApplyMoveForce(posOffset.x*-6.0f, posOffset.y*-6.0f, 5.0f);
							} else
								victimPed->ApplyMoveForce(posOffset.x*-2.0f, posOffset.y*-2.0f, 0.0f);
							if (knockDown)
								victimPed->SetFall(1500, AnimationId(ANIM_STD_HIGHIMPACT_FRONT + localDir), false);
						}
					}

					victimPed->InflictDamage(shooter, m_eWeaponType,
						pattern.Damage(info->m_nDamage, (point.point - source).Magnitude(), false), (ePedPieceTypes)point.pieceB, localDir);

					if ( victimPed->m_nPedType == PEDTYPE_COP )
						CEventList::RegisterEvent(EVENT_SHOOT_COP, EVENT_ENTITY_PED, victim, (CPed*)shooter, 10000);
					else
						CEventList::RegisterEvent(EVENT_SHOOT_PED, EVENT_ENTITY_PED, victim, (CPed*)shooter, 10000);

					if ( CGame::nastyGame )
					{
						uint8 bloodAmount = 8;
						if ( IsShotgun(m_eWeaponType) )
							bloodAmount = 2 * sparks;

						CVector dir = (point.point - victim->GetPosition()) * 0.01f;
						dir.z = 0.01f;

						if ( victimPed->GetIsOnScreen() )
						{
							for ( uint8 i = 0; i < bloodAmount; i++ )
								CParticle::AddParticle(PARTICLE_BLOOD_SMALL, point.point, dir);
						}
					}
				} else {
					if (CGame::nastyGame)
					{
						CVector dir = (point.point - victim->GetPosition()) * 0.01f;
						dir.z = 0.01f;

						if (victimPed->GetIsOnScreen())
						{
							for (uint8 i = 0; i < 8; i++)
								CParticle::AddParticle(PARTICLE_BLOOD_SMALL, point.point + CVector(0.0f, 0.0f, 0.15f), dir);
						}
						if (victimPed->Dead())
						{
							CAnimBlendAssociation *hitAssoc;
							if (RpAnimBlendClumpGetFirstAssociation(victimPed->GetClump(), ASSOC_FRONTAL))
							{
								hitAssoc = CAnimManager::BlendAnimation(victimPed->GetClump(), ASSOCGRP_STD, ANIM_STD_HIT_FLOOR_FRONT, 8.0f);
							}
							else
							{
								hitAssoc = CAnimManager::BlendAnimation(victimPed->GetClump(), ASSOCGRP_STD, ANIM_STD_HIT_FLOOR, 8.0f);
							}
							if (hitAssoc)
							{
								hitAssoc->SetCurrentTime(0.0f);
								hitAssoc->SetRun();
								hitAssoc->flags &= ~ASSOC_DELETEFADEDOUT;
							}
						}
					}
				}
			}
			else
			{
				switch ( victim->GetType() )
				{
					case ENTITY_TYPE_VEHICLE:
					{
						if (point.pieceB >= CAR_PIECE_WHEEL_LF && point.pieceB <= CAR_PIECE_WHEEL_RR) {
							ShootTyre((CVehicle*)victim, point.pieceB, shooter);

							for (int32 i = 0; i < 4; i++)
								CParticle::AddParticle(PARTICLE_BULLETHIT_SMOKE, point.point, point.normal * 0.05f);
						}
						else
						{
							((CVehicle*)victim)->InflictDamage(shooter, m_eWeaponType,
								pattern.Damage(info->m_nDamage, (point.point - source).Magnitude(), true), point.point);

							for (int32 i = 0; i < sparks; i++)
								CParticle::AddParticle(PARTICLE_SPARK, point.point, point.normal * 0.05f);

#ifndef FIX_BUGS
							CVector dist = point.point - (*fireSource);
							CVector offset = dist - Max(0.2f * dist.Magnitude(), 2.0f) * CVector(shootRot.x, shootRot.y, 0.0f);
							CVector smokePos = *fireSource + offset;
#else
							CVector smokePos = point.point;
#endif

							CParticle::AddParticle(PARTICLE_BULLETHIT_SMOKE, smokePos, CVector(0.0f, 0.0f, 0.0f));
						}
						break;
					}

					case ENTITY_TYPE_BUILDING:
					case ENTITY_TYPE_OBJECT:
					{
						for ( int32 i = 0; i < sparks; i++ )
							CParticle::AddParticle(PARTICLE_SPARK, point.point, point.normal*0.05f);

#ifndef FIX_BUGS
						CVector dist = point.point - (*fireSource);
						CVector offset = dist - Max(0.2f*dist.Magnitude(), 2.0f) * CVector(shootRot.x, shootRot.y, 0.0f);
					    CVector smokePos = *fireSource + offset;
#else
					    CVector smokePos = point.point;
#endif

						smokePos.x += CGeneral::GetRandomNumberInRange(-0.2f, 0.2f);
						smokePos.y += CGeneral::GetRandomNumberInRange(-0.2f, 0.2f);
						smokePos.z += CGeneral::GetRandomNumberInRange(-0.2f, 0.2f);

						CParticle::AddParticle(PARTICLE_BULLETHIT_SMOKE, smokePos, CVector(0.0f, 0.0f, 0.0f));

						if (victim->IsObject())
							static_cast<CObject *>(victim)->ApplyBulletImpulse(point.normal * -5.0f);

						break;
					}
					default: break;
				}
			}

			switch ( victim->GetType() )
			{
				case ENTITY_TYPE_BUILDING:
				{
					PlayOneShotScriptObject(SCRIPT_SOUND_BULLET_HIT_GROUND_1, point.point);
					break;
				}
				case ENTITY_TYPE_VEHICLE:
				{
					DMAudio.PlayOneShot(((CPhysical*)victim)->m_audioEntityId, SOUND_WEAPON_HIT_VEHICLE, 1.0f);
					break;
				}
				case ENTITY_TYPE_PED:
				{
					DMAudio.PlayOneShot(((CPhysical*)victim)->m_audioEntityId, SOUND_WEAPON_HIT_PED, 1.0f);
					((CPed*)victim)->Say(SOUND_PED_BULLET_HIT);
					break;
				}
				case ENTITY_TYPE_OBJECT:
				{
					PlayOneShotScriptObject(SCRIPT_SOUND_BULLET_HIT_GROUND_2, point.point);
					break;
				}
				case ENTITY_TYPE_DUMMY:
				{
					PlayOneShotScriptObject(SCRIPT_SOUND_BULLET_HIT_GROUND_3, point.point);
					break;
				}
				default: break;
			}
		}
		else
		{
			CVector traceTarget = *fireSource;
			traceTarget += (target - (*fireSource)) * Min(info->m_fRange, 30.0f) / info->m_fRange;
			CBulletTraces::AddTrace(fireSource, &traceTarget, m_eWeaponType, shooter);
		}
	}

#ifdef MODERN_TPS_COMBAT
	if(tps)
		TpsFireKick(player);
#endif
	if ( shooter == FindPlayerPed() )
		CPad::GetPad(0)->StartShake_Distance(240, 128, FindPlayerPed()->GetPosition().x, FindPlayerPed()->GetPosition().y, FindPlayerPed()->GetPosition().z);

	return true;
}

bool
CWeapon::FireProjectile(CEntity *shooter, CVector *fireSource, float power)
{
	ASSERT(shooter!=nil);
	ASSERT(fireSource!=nil);

	CVector source, target;
	eWeaponType projectileType = m_eWeaponType;

	if ( m_eWeaponType == WEAPONTYPE_ROCKETLAUNCHER )
	{
		source = *fireSource;
		projectileType = WEAPONTYPE_ROCKET;

		if ( shooter->IsPed() && ((CPed*)shooter)->IsPlayer() )
		{
			int16 mode = TheCamera.Cams[TheCamera.ActiveCam].Mode;
			if (!( mode == CCam::MODE_M16_1STPERSON
				|| mode == CCam::MODE_SNIPER
				|| mode == CCam::MODE_ROCKETLAUNCHER
				|| mode == CCam::MODE_M16_1STPERSON_RUNABOUT
				|| mode == CCam::MODE_SNIPER_RUNABOUT
				|| mode == CCam::MODE_ROCKETLAUNCHER_RUNABOUT) )
			{
				return false;
			}

			*fireSource += TheCamera.Cams[TheCamera.ActiveCam].Front;
		}
		else
			*fireSource += shooter->GetForward();

		target = *fireSource;
	}
	else
	{
		float dot = DotProduct(*fireSource-shooter->GetPosition(), shooter->GetForward());

		if ( dot < 0.3f )
			*fireSource += (0.3f-dot) * shooter->GetForward();

		target = *fireSource;

		if ( target.z - shooter->GetPosition().z > 0.0f )
			target += 0.6f*shooter->GetForward();

		source = *fireSource - shooter->GetPosition();

		source = *fireSource - DotProduct(source, shooter->GetForward()) * shooter->GetForward();
	}

	CEntity *previousIgnore = CWorld::pIgnoreEntity;
	bool launched;
	if (CWorld::GetIsLineOfSightClear(source, target, true, true, false, true, false, false, false)) {
		launched = CProjectileInfo::AddProjectile(shooter, projectileType, *fireSource, power);
	} else if (projectileType == WEAPONTYPE_GRENADE && shooter->IsPed()) {
		source = shooter->GetPosition() - shooter->GetForward();
		source.z -= 0.4f;
		if (!CWorld::TestSphereAgainstWorld(source, 0.5f, nil, false, false, true, false, false, false))
			launched = CProjectileInfo::AddProjectile(shooter, projectileType, source, 0.0f);
		else
			launched = CProjectileInfo::RemoveNotAdd(shooter, projectileType, *fireSource);
	} else {
		launched = CProjectileInfo::RemoveNotAdd(shooter, projectileType, *fireSource);
	}
	CWorld::pIgnoreEntity = previousIgnore;
	if (!launched)
		return false;
		
	if ( shooter->IsPed() )
		CEventList::RegisterEvent(EVENT_GUNSHOT, EVENT_ENTITY_PED,     shooter, (CPed *)shooter,                1000);
	else if ( shooter->IsVehicle() && ((CVehicle*)shooter)->pDriver )
		CEventList::RegisterEvent(EVENT_GUNSHOT, EVENT_ENTITY_VEHICLE, shooter, ((CVehicle*)shooter)->pDriver,  1000);

	return true;
}

void
CWeapon::GenerateFlameThrowerParticles(CVector pos, CVector dir)
{
	dir *= 0.7f;
	CParticle::AddParticle(PARTICLE_FIREBALL, pos, dir);

	dir *= 0.7f;
	CParticle::AddParticle(PARTICLE_FIREBALL, pos, dir);

	dir *= 0.7f;
	CParticle::AddParticle(PARTICLE_FIREBALL, pos, dir);

	dir *= 0.7f;
	CParticle::AddParticle(PARTICLE_FIREBALL, pos, dir);

	dir *= 0.7f;
	CParticle::AddParticle(PARTICLE_FIREBALL, pos, dir);
}

bool
CWeapon::FireAreaEffect(CEntity *shooter, CVector *fireSource)
{
	ASSERT(shooter!=nil);
	ASSERT(fireSource!=nil);
#ifdef MODERN_TPS_COMBAT
	CPlayerPed *player = FindPlayerPed();
	CVector meshOrigin, meshDirection, shellOrigin;
	if (player && shooter == player && player->GetWeapon() == this && IsModernTpsActive(player) &&
		player->m_pedIK.GetTpsEffectPoints(meshOrigin, meshDirection, shellOrigin)) {
		CVector tpsStep, tpsFlashVel;
		GetTpsMoveCompensation(player, tpsStep, tpsFlashVel);
		meshOrigin += tpsStep;
		fireSource = &meshOrigin;
	}
#endif

	CWeaponInfo *info = GetInfo();

	float heading = RADTODEG(shooter->GetForward().Heading());

	CVector source;
	CVector target;
	CVector dir;

	if ( shooter == FindPlayerPed() && TheCamera.Cams[0].Using3rdPersonMouseCam() )
	{
#ifdef FREE_CAM
		if (CCamera::bFreeCam) {
			CPlayerPed* shooterPed = (CPlayerPed*)shooter;
			Find3rdPersonCamTargetVectorFromCachedVectors(info->m_fRange, *fireSource, source, target, shooterPed->m_cachedCamSource, shooterPed->m_cachedCamFront, shooterPed->m_cachedCamUp);
		}
		else
#endif
		{
			TheCamera.Find3rdPersonCamTargetVector(info->m_fRange, *fireSource, source, target);
		}
		float norm = (1.0f / info->m_fRange);
		dir = (target - source) * norm;
	}
	else
	{
		float angle = DEGTORAD(heading);
		dir         = CVector(-Sin(angle)*0.5f, Cos(angle)*0.5f, 0.0f);
		target      = *fireSource + dir;
	}

	if (shooter->IsPed() && GunBarrelBlocked(static_cast<CPed *>(shooter), *fireSource, false))
		return false;
	if (!CShotInfo::AddShot(shooter, m_eWeaponType, *fireSource, target))
		return false;
	CWeapon::GenerateFlameThrowerParticles(*fireSource, dir);
		
	if ( shooter == (CEntity *)FindPlayerPed() )
	{
		for ( int32 i = 0; i < FindPlayerPed()->m_numNearPeds; i++ )
		{
			if ( FindPlayerPed()->m_nearPeds[i]->CharCreatedBy == RANDOM_CHAR )
			{
				if ( FindPlayerPed()->m_nearPeds[i]->IsPedInControl() && FindPlayerPed()->m_nearPeds[i]->m_nPedState != PED_FLEE_ENTITY )
					FindPlayerPed()->m_nearPeds[i]->SetFlee(shooter, 10000);
			}
		}
	}

	return true;
}

bool
CWeapon::LaserScopeDot(CVector *pOutPos, float *pOutSize)
{
	CWeaponInfo *info = GetInfo();
	
	float range = info->m_fRange;
	
	CVector source, target;
	CEntity *foundEnt = nil;
	CColPoint foundCol;
	
	source = 0.5f * TheCamera.Cams[TheCamera.ActiveCam].Front + TheCamera.Cams[TheCamera.ActiveCam].Source;
	target = TheCamera.Cams[TheCamera.ActiveCam].Front;
	target.Normalise();
	target *= range;
	target += source;
	
	if ( CWorld::ProcessLineOfSight(source, target, foundCol, foundEnt, true, true, true, true, false, false, false) )
	{
		CVector pos = foundCol.point;
		float w, h;
		
		if ( CSprite::CalcScreenCoors(foundCol.point, &pos, &w, &h, true) )
		{
			*pOutPos = pos;
			*pOutSize = w * 0.05f;
			
			CCoronas::RegisterCorona((uintptr)this + 7, 128, 0, 0, 255, pos, 1.2f, 50.0f, CCoronas::TYPE_STAR, CCoronas::FLARE_NONE, CCoronas::REFLECTION_ON, CCoronas::LOSCHECK_OFF, CCoronas::STREAK_ON, 0.0f);
			
			return true;
		}
	}
		
	return false;
}

bool
CWeapon::FireSniper(CEntity *shooter)
{
	ASSERT(shooter!=nil);
	
	if ( (CEntity *)FindPlayerPed() == shooter )
	{
		int16 mode = TheCamera.Cams[TheCamera.ActiveCam].Mode;
		if (!( mode == CCam::MODE_M16_1STPERSON
			|| mode == CCam::MODE_SNIPER
			|| mode == CCam::MODE_CAMERA
			|| mode == CCam::MODE_ROCKETLAUNCHER
			|| mode == CCam::MODE_M16_1STPERSON_RUNABOUT
			|| mode == CCam::MODE_SNIPER_RUNABOUT
			|| mode == CCam::MODE_ROCKETLAUNCHER_RUNABOUT) )
		{
			return false;
		}
	}

#ifdef SECUROM
	if (sniperPirateCheck){
		// if not pirated game
		// sniperPirateCheck = 0;
	}
#endif

#ifndef FIX_BUGS
	CWeaponInfo *info = GetInfo(); //unused
#endif

	CCam *cam = &TheCamera.Cams[TheCamera.ActiveCam];
	ASSERT(cam!=nil);

	CVector source = cam->Source;
	CVector dir    = cam->Front;

	const bool aimedAtMoon = DotProduct(dir, CVector(0.0f, -0.9894f, 0.145f)) > 0.997f;

	dir.Normalise();
	dir *= 16.0f;

#ifdef SECUROM
	if (sniperPirateCheck) return true;
#endif

	if (!CBulletInfo::AddBullet(shooter, m_eWeaponType, source, dir))
		return false;
	if (aimedAtMoon)
		CCoronas::MoonSize = (CCoronas::MoonSize+1) & 7;

	if ( shooter == FindPlayerPed() )
	{
		CPad::GetPad(0)->StartShake_Distance(240, 128,
			FindPlayerPed()->GetPosition().x,
			FindPlayerPed()->GetPosition().y,
			FindPlayerPed()->GetPosition().z);
			
		CParticle::HandleShootableBirdsStuff(shooter, source);

		CamShakeNoPos(&TheCamera, 0.2f);
	}

	if ( shooter->IsPed() )
		CEventList::RegisterEvent(EVENT_GUNSHOT, EVENT_ENTITY_PED,     shooter, (CPed*)shooter,                1000);
	else if ( shooter->IsVehicle() && ((CVehicle*)shooter)->pDriver )
		CEventList::RegisterEvent(EVENT_GUNSHOT, EVENT_ENTITY_VEHICLE, shooter, ((CVehicle*)shooter)->pDriver, 1000);

	return true;
}

bool
CWeapon::TakePhotograph(CEntity *shooter)
{
	if ( TheCamera.Cams[TheCamera.ActiveCam].Mode == CCam::MODE_CAMERA )
	{
		CSpecialFX::bSnapShotActive = true;
		CSpecialFX::SnapShotFrames = 0;
		CStats::PhotosTaken++;
		bPhotographHasBeenTaken = true;
		
		for ( int32 i = CPools::GetPedPool()->GetSize() - 1; i >= 0; i--)
		{
			CPed *ped = CPools::GetPedPool()->GetSlot(i);
			if ( ped )
			{
				if ( (ped->GetPosition() - TheCamera.GetPosition()).Magnitude() < 125.0f )
				{
					CVector pedPos = ped->GetPosition();
					pedPos.z += 0.8f;
					
					CVector pos;
					float w, h;
					
					if ( CSprite::CalcScreenCoors(pedPos, &pos, &w, &h, false) )
					{
						if (   SCREEN_WIDTH  * 0.1f < pos.x && SCREEN_WIDTH  * 0.9f > pos.x
							&& SCREEN_HEIGHT * 0.1f < pos.y && SCREEN_HEIGHT * 0.9f > pos.y )
						{
							CVector source, target;
							CEntity *foundEnt = nil;
							CColPoint foundCol;
	
							target = pedPos;
							source = TheCamera.GetForward() * 2.0f + TheCamera.GetPosition();
							
							if ( CWorld::ProcessLineOfSight(source, target, foundCol, foundEnt, true, true, true, true, true, true, false) )
							{
								if ( foundEnt != (CEntity*)ped )
									continue;
							}
							
							ped->bHasBeenPhotographed = true;
						}
					}
				}
			}
		}
		
		return true;
	}
	
	return false;
}

bool
CWeapon::FireM16_1stPerson(CEntity *shooter)
{
#ifdef MODERN_TPS_COMBAT
	ScopedTpsGunSource shot(shooter);
#endif
	ASSERT(shooter!=nil);

	int16 mode = TheCamera.Cams[TheCamera.ActiveCam].Mode;

	if (!( mode == CCam::MODE_M16_1STPERSON
		|| mode == CCam::MODE_SNIPER
		|| mode == CCam::MODE_CAMERA
		|| mode == CCam::MODE_ROCKETLAUNCHER
		|| mode == CCam::MODE_M16_1STPERSON_RUNABOUT
		|| mode == CCam::MODE_SNIPER_RUNABOUT
		|| mode == CCam::MODE_ROCKETLAUNCHER_RUNABOUT
		|| mode == CCam::MODE_HELICANNON_1STPERSON) )
	{
		return false;
	}

	CWeaponInfo *info = GetInfo();

	CWorld::bIncludeCarTyres = true;
	CWorld::bIncludeBikers   = true;

	CColPoint point;
	CEntity *victim;

	CWorld::pIgnoreEntity = shooter;
	CWorld::bIncludeDeadPeds = true;

	CCam *cam = &TheCamera.Cams[TheCamera.ActiveCam];
	ASSERT(cam!=nil);

	CVector source = cam->Source;
	CVector target = cam->Front*info->m_fRange + source;

	if (ProcessLineOfSight(source, target, point, victim, m_eWeaponType, shooter, true, true, true, true, true, true, false)) {
		CheckForShootingVehicleOccupant(&victim, &point, m_eWeaponType, source, target);
	}
	CWorld::pIgnoreEntity = nil;
	CWorld::bIncludeDeadPeds = false;
	CWorld::bIncludeBikers = false;
	CWorld::bIncludeCarTyres = false;

	CVector2D front(cam->Front.x, cam->Front.y);
	front.Normalise();

	DoBulletImpact(shooter, victim, &source, &target, &point, front, source);

	CVector bulletPos;

	if (
#ifdef MODERN_TPS_COMBAT
			TestTpsTaskHeliDamage(&source, &target, &bulletPos, GetTaskHeliBulletDamage(m_eWeaponType, true), shooter)
#else
			CHeli::TestBulletCollision(&source, &target, &bulletPos, GetTaskHeliBulletDamage(m_eWeaponType, true))
#endif
		 )
	{
		for ( int32 i = 0; i < 16; i++ )
			CParticle::AddParticle(PARTICLE_SPARK, bulletPos, CVector(0.0f, 0.0f, 0.0f));
	}

	if ( shooter == FindPlayerPed() )
	{
		float mult;
		switch (m_eWeaponType) {
			case WEAPONTYPE_M4:
				mult = 0.0003f;
				break;
			case WEAPONTYPE_RUGER:
				mult = 0.00015f;
				break;
			case WEAPONTYPE_M249:
				mult = 0.00025f;
				break;
			case WEAPONTYPE_M16A1:
				mult = 0.00018f;
				break;
			case WEAPONTYPE_HELICANNON:
			case WEAPONTYPE_M60:
				mult = 0.0003f;
				break;
			default:
				mult = 0.0002f;
				break;
		}

		if (FindPlayerPed()->bIsDucking || FindPlayerPed()->m_attachedTo)
			mult *= 0.3f;

		TheCamera.Cams[TheCamera.ActiveCam].Beta  += float((CGeneral::GetRandomNumber() & 127) - 64) * mult;
		TheCamera.Cams[TheCamera.ActiveCam].Alpha += float((CGeneral::GetRandomNumber() & 127) - 64) * mult;

		// yes, double
		double notFiringRate = (20.0 - info->m_nFiringRate) / 80.0;
		double raisedNotFiringRate = Max(1.0, Max(0.0, notFiringRate));

		uint8 shakeFreq = 80.0 * raisedNotFiringRate + 130.0;
		CPad::GetPad(0)->StartShake(20000.0f * CTimer::GetTimeStep() / shakeFreq, shakeFreq);
	}

	return true;
}

bool
CWeapon::FireInstantHitFromCar(CVehicle *shooter, bool left, bool right)
{
#ifdef MODERN_TPS_COMBAT
	ScopedTpsGunSource shot(shooter);
#endif
	CWeaponInfo *info = GetInfo();

	CVehicleModelInfo *modelInfo = shooter->GetModelInfo();
	
	CVector source, target;
	
	if ( shooter->IsBike() )
	{
		if ( shooter->pDriver )
		{
			source = info->m_vecFireOffset;
			
			shooter->pDriver->TransformToNode(source, PED_HANDR);

			if ( left )
				target = source - info->m_fRange * shooter->GetRight();
			else if ( right )
				target = source + info->m_fRange * shooter->GetRight();
			else {
				// Keep forward lead, but aim slightly below the raised hand.
				source += CTimer::GetTimeStep() * shooter->m_vecMoveSpeed;
				target = source + info->m_fRange * shooter->GetForward();
				target.z -= 0.02f * info->m_fRange;
			}
				
		}
		else if ( left )
		{
			source = shooter->GetMatrix() * CVector(-shooter->GetColModel()->boundingBox.max.x + -0.25f,
													float(CGeneral::GetRandomNumber() & 255) * 0.001f + modelInfo->GetFrontSeatPosn().y - 0.05f,
													modelInfo->GetFrontSeatPosn().z + 0.63f);
			source += CTimer::GetTimeStep() * shooter->m_vecMoveSpeed;
	
	
			target = shooter->GetMatrix() * CVector(-info->m_fRange,
														modelInfo->GetFrontSeatPosn().y,
														modelInfo->GetFrontSeatPosn().z + 0.6f);
		}
		else if ( right )
		{
			source = shooter->GetMatrix() * CVector(shooter->GetColModel()->boundingBox.max.x + 0.25f,
													float(CGeneral::GetRandomNumber() & 255) * 0.001f + modelInfo->GetFrontSeatPosn().y - 0.18f,
													modelInfo->GetFrontSeatPosn().z + 0.52f);
			source += CTimer::GetTimeStep() * shooter->m_vecMoveSpeed;
	
			target = shooter->GetMatrix() * CVector(info->m_fRange,
														modelInfo->GetFrontSeatPosn().y,
														modelInfo->GetFrontSeatPosn().z + 0.5f);
		}
		else
		{
			source = shooter->GetMatrix() * CVector(float(CGeneral::GetRandomNumber() & 255) * 0.001f + -0.4f,
													modelInfo->GetFrontSeatPosn().y + shooter->GetColModel()->boundingBox.max.y + 0.2f,
													modelInfo->GetFrontSeatPosn().z + 0.55f);
			source += CTimer::GetTimeStep() * shooter->m_vecMoveSpeed;
	
			target = shooter->GetMatrix() * CVector(0.0f,
													info->m_fRange,
													modelInfo->GetFrontSeatPosn().z + 0.5f);
		}
	}
	else
	{
		if ( left )
			source = info->m_vecFireOffset;
		else
		{
			source    = 1.8f * info->m_vecFireOffset;
			source.z -= 0.1f;
		}
		
		// Side shots use the current hand position, not next frame's vehicle position.
		shooter->pDriver->TransformToNode(source, PED_HANDR);

		if ( left )
			target = source - info->m_fRange * shooter->GetRight();
		else
			target = source + info->m_fRange * shooter->GetRight();
	}

	target += CVector(float(CGeneral::GetRandomNumber()&255)*0.01f-1.28f,
						float(CGeneral::GetRandomNumber()&255)*0.01f-1.28f,
						float(CGeneral::GetRandomNumber()&255)*0.01f-1.28f);

	DoDriveByAutoAiming(FindPlayerPed(), shooter, &source, &target);

	CEventList::RegisterEvent(EVENT_GUNSHOT, EVENT_ENTITY_PED, FindPlayerPed(), FindPlayerPed(), 1000);

	if ( !TheCamera.GetLookingLRBFirstPerson() )
	{
		if ( !shooter->IsBike() )
			CParticle::AddParticle(PARTICLE_GUNFLASH, source, CVector(0.0f, 0.0f, 0.0f));
		else
			CParticle::AddParticle(PARTICLE_GUNFLASH_NOANIM, source, 1.4f*shooter->m_vecMoveSpeed);
	}
	else
		CParticle::AddParticle(PARTICLE_GUNFLASH_NOANIM, source, 1.6f*shooter->m_vecMoveSpeed, nil, 0.18f);

	CEventList::RegisterEvent(EVENT_GUNSHOT, EVENT_ENTITY_VEHICLE, shooter, FindPlayerPed(), 1000);

	CPointLights::AddLight(CPointLights::LIGHT_POINT, source, CVector(0.0f, 0.0f, 0.0f), 5.0f,
		1.0f, 0.8f, 0.0f, CPointLights::FOG_NONE, false);

	CColPoint point;
	CEntity *victim;
	
	CWorld::bIncludeBikers = true;
	CWorld::pIgnoreEntity = shooter;  
	ProcessLineOfSight(source, target, point, victim, m_eWeaponType, shooter, true, true, true, true, true, true, false);
	CWorld::pIgnoreEntity = NULL;
	CWorld::bIncludeBikers = false;

	if ( !(CTimer::GetFrameCounter() & 3) )
		MakePedsJumpAtShot(shooter, &source, &target);

	if ( victim )
	{
#ifdef MODERN_TPS_COMBAT
		ScopedTpsGunImpact impact(&point.point);
#endif
		CVector traceTarget = point.point;
		CBulletTraces::AddTrace(&source, &traceTarget, m_eWeaponType, shooter);

		if ( victim->IsPed() )
		{
			CPed *victimPed = (CPed*)victim;

			if ( !victimPed->DyingOrDead() && victim != (CEntity *)shooter )
			{
				CVector pos = victimPed->GetPosition();

				CVector2D posOffset(source.x-pos.x, source.y-pos.y);
				int32 localDir = victimPed->GetLocalDirection(posOffset);

				victimPed->ReactToAttack(FindPlayerPed());
				victimPed->ClearAttackByRemovingAnim();

				CAnimBlendAssociation *asoc = CAnimManager::AddAnimation(victimPed->GetClump(), ASSOCGRP_STD, AnimationId(ANIM_STD_HITBYGUN_FRONT + localDir));
				ASSERT(asoc!=nil);
				asoc->blendAmount = 0.0f;
				asoc->blendDelta  = 8.0f;

				victimPed->InflictDamage(shooter, WEAPONTYPE_UZI_DRIVEBY, GetDriveByProfile(m_eWeaponType).pedDamage, (ePedPieceTypes)point.pieceB, localDir);

				pos.z += 0.8f;

				if ( victimPed->GetIsOnScreen() )
				{
					if ( CGame::nastyGame )
					{
						for ( int32 i = 0; i < 4; i++ )
						{
							CVector dir;
							dir.x = CGeneral::GetRandomNumberInRange(-0.1f, 0.1f);
							dir.y = CGeneral::GetRandomNumberInRange(-0.1f, 0.1f);
							dir.z = CGeneral::GetRandomNumberInRange(-0.1f, 0.1f);

							CParticle::AddParticle(PARTICLE_BLOOD, pos, dir);
						}
					}
				}

				if ( victimPed->m_nPedType == PEDTYPE_COP )
					CEventList::RegisterEvent(EVENT_SHOOT_COP, EVENT_ENTITY_PED, victimPed, FindPlayerPed(), 10000);
				else
					CEventList::RegisterEvent(EVENT_SHOOT_PED, EVENT_ENTITY_PED, victimPed, FindPlayerPed(), 10000);
			}
		}
		else if ( victim->IsVehicle() ) {
#ifdef MODERN_TPS_COMBAT
			ScopedTpsGunSource driverAlias(shooter, true);
#endif
			((CVehicle *)victim)->InflictDamage(FindPlayerPed(), WEAPONTYPE_UZI_DRIVEBY, GetDriveByProfile(m_eWeaponType).vehicleDamage);
		}
		else
			CGlass::WasGlassHitByBullet(victim, point.point);

		switch ( victim->GetType() )
		{
			case ENTITY_TYPE_BUILDING:
			{
				PlayOneShotScriptObject(SCRIPT_SOUND_BULLET_HIT_GROUND_1, point.point);
				break;
			}
			case ENTITY_TYPE_VEHICLE:
			{
				DMAudio.PlayOneShot(((CPhysical*)victim)->m_audioEntityId, SOUND_WEAPON_HIT_VEHICLE, 1.0f);
				break;
			}
			case ENTITY_TYPE_PED:
			{
				DMAudio.PlayOneShot(((CPhysical*)victim)->m_audioEntityId, SOUND_WEAPON_HIT_PED, 1.0f);
				((CPed*)victim)->Say(SOUND_PED_BULLET_HIT);
				break;
			}
			case ENTITY_TYPE_OBJECT:
			{
				PlayOneShotScriptObject(SCRIPT_SOUND_BULLET_HIT_GROUND_2, point.point);
				break;
			}
			case ENTITY_TYPE_DUMMY:
			{
				PlayOneShotScriptObject(SCRIPT_SOUND_BULLET_HIT_GROUND_3, point.point);
				break;
			}
			default: break;
		}
	}
	else
	{
		float norm = 30.0f/info->m_fRange;
		CVector traceTarget = (target-source)*norm + source;
		CBulletTraces::AddTrace(&source, &traceTarget, m_eWeaponType, shooter);
	}

	if ( shooter == FindPlayerVehicle() )
		CPad::GetPad(0)->StartShake_Distance(240, 128, FindPlayerVehicle()->GetPosition().x, FindPlayerVehicle()->GetPosition().y, FindPlayerVehicle()->GetPosition().z);

	return true;
}

void
CWeapon::DoDoomAiming(CEntity *shooter, CVector *source, CVector *target)
{
	ASSERT(shooter!=nil);
	ASSERT(source!=nil);
	ASSERT(target !=nil);

#ifndef FIX_BUGS
	CEntity entity; // unused
#endif

	CPed *shooterPed = (CPed*)shooter;

	int16 lastEntity;
	CEntity *entities[16];
	CWorld::FindObjectsInRange(*source, (*target-*source).Magnitude(), true, &lastEntity, 15, entities, false, true, true, false, false);

	float closestEntityDist = 10000.0f;
	int16 closestEntity;

	for ( int32 i = 0; i < lastEntity; i++ )
	{
		CEntity *victim = entities[i];
		ASSERT(victim!=nil);

		if ( (CEntity*)shooterPed != victim && shooterPed->CanSeeEntity(victim, DEGTORAD(22.5f)) )
		{
			if ( !(victim->GetStatus() == STATUS_TRAIN_MOVING
				|| victim->GetStatus() == STATUS_TRAIN_NOT_MOVING
				|| victim->GetStatus() == STATUS_HELI
				|| victim->GetStatus() == STATUS_PLANE
				|| victim->GetStatus() == STATUS_WRECKED) )
			{
				float distToVictim   = (shooterPed->GetPosition()-victim->GetPosition()).Magnitude2D();
				float distToVictimZ  = Abs(shooterPed->GetPosition().z-victim->GetPosition().z);

				if ( 1.5f*distToVictimZ < distToVictim )
				{
					float entityDist = Sqrt(SQR(distToVictim) + SQR(distToVictimZ));

					if ( entityDist < closestEntityDist )
					{
						closestEntityDist = entityDist;
						closestEntity = i;
					}
				}
			}
		}
	}

	CColPoint foundCol;
	CEntity *foundEnt;
	if (closestEntityDist < DOOMAUTOAIMING_MAXDIST
		&& !CWorld::ProcessLineOfSight(*source, entities[closestEntity]->GetPosition(), foundCol, foundEnt, true, false, false, false, false, false, false, true))
	{
		CEntity *victim = entities[closestEntity];
		ASSERT(victim !=nil);

		float distToTarget = (*target - *source).Magnitude2D();
		float distToSource = (victim->GetPosition() - *source).Magnitude2D();

		float victimZ = victim->GetPosition().z + 0.3f;
		if ( victim->IsPed() )
		{
			if ( ((CPed*)victim)->bIsDucking )
				victimZ -= 0.8f;
		}

		(*target).z = (distToTarget / distToSource) * (victimZ - (*source).z) + (*source).z;
	}
}

void
CWeapon::DoTankDoomAiming(CEntity *shooter, CEntity *driver, CVector *source, CVector *target)
{
	ASSERT(shooter!=nil);
	ASSERT(driver!=nil);
	ASSERT(source!=nil);
	ASSERT(target!=nil);

#ifndef FIX_BUGS
	CEntity entity; // unused
#endif

	const CVector src2D(source->x, source->y, 0.0f), dst2D(target->x, target->y, 0.0f);
	const CVector aim = dst2D - src2D;
	const float range = aim.Magnitude();
	if(range <= 0.001f)
		return;
	const float slope = (target->z - source->z) / range;
	int16 lastEntity;
	CEntity *entities[16];
	CWorld::FindObjectsInRange(*source, (*target-*source).Magnitude(), true, &lastEntity, 15, entities, false, true, false, false, false);

	float closestEntityDist = 10000.0f;
	int16 closestEntity = -1;

	for ( int32 i = 0; i < lastEntity; i++ )
	{
		CEntity *victim = entities[i];

		ASSERT(victim!=nil);

		if ( shooter != victim && driver != victim )
		{
			if ( !(victim->GetStatus() == STATUS_TRAIN_MOVING
				|| victim->GetStatus() == STATUS_TRAIN_NOT_MOVING
				|| victim->GetStatus() == STATUS_HELI
				|| victim->GetStatus() == STATUS_PLANE) )
			{
				if ( !(victim->IsVehicle() && victim->bRenderScorched) )
				{
					const CVector &pos = victim->GetPosition();
					const CVector tmp(pos.x, pos.y, 0.0f);
					const float distToVictim = (tmp - src2D).Magnitude();
					if(distToVictim <= 0.001f || DotProduct(tmp - src2D, aim) <= 0.0f)
						continue;
					const float distToVictimZ = Abs(source->z + distToVictim * slope - (pos.z + 0.3f));

					if ( 3.0f*distToVictimZ < distToVictim )
					{
						if ( CCollision::DistToLine(&src2D, &dst2D, &tmp) < victim->GetBoundRadius()*3.0f )
						{
							float vehicleDist = Sqrt(SQR(distToVictim) + SQR(distToVictimZ));
							if ( vehicleDist < closestEntityDist )
							{
								closestEntityDist = vehicleDist;
								closestEntity = i;
							}
						}
					}
				}
			}
		}
	}

	if ( closestEntity >= 0 && closestEntityDist < DOOMAUTOAIMING_MAXDIST )
	{
		CEntity *victim = entities[closestEntity];
		ASSERT(victim!=nil);

		float distToSource = (victim->GetPosition() - *source).Magnitude2D();

		target->z = (range / distToSource) * (0.3f + victim->GetPosition().z - source->z) + source->z;
	}
}


static float
DriveByFade(float value, float start, float end)
{
	float t = Clamp((value - start) / (end - start), 0.0f, 1.0f);
	return 1.0f - t * t * (3.0f - 2.0f * t);
}

void
CWeapon::DoDriveByAutoAiming(CEntity *driver, CVehicle *vehicle, CVector *source, CVector *target)
{
	ASSERT(driver!=nil);
	ASSERT(source!=nil);
	ASSERT(target!=nil);

#ifndef FIX_BUGS
	CEntity entity; // unused
#endif

	const uint32 model = vehicle->GetModelIndex();
	const bool heli = model == MI_HUNTER || model == MI_SEASPAR || model == MI_SPARROW;
	const bool gradual = !heli && driver && driver == FindPlayerPed() && vehicle->pDriver == driver &&
		vehicle->pDriver->GetWeapon()->GetInfo()->m_nWeaponSlot == WEAPONSLOT_SUBMACHINEGUN;
	const float scoreLimit = 3.35f;
	const float distanceFactor = 0.15f;
	float bestWeight = 1.0f;
	const bool forwardShot = gradual && vehicle->IsBike() &&
		DotProduct(*target - *source, vehicle->GetForward()) > 0.5f * (*target - *source).Magnitude();
	const CVector &crossAxis = forwardShot ? vehicle->GetRight() : vehicle->GetForward();

	// Sector traversal is unordered. Keep every ped inside the possible assist
	// radius instead of letting the first 15 bystanders hide the intended target.
	int16 lastEntity;
	CEntity *peds[NUMPEDS];
	CWorld::FindObjectsInRange(gradual ? driver->GetPosition() : *source,
		gradual ? scoreLimit / distanceFactor : (*target - *source).Magnitude(),
		!gradual, &lastEntity, gradual ? NUMPEDS : 15, peds, false, false, true, false, false);

	float closestEntityDist = 10000.0f;
	int16 closestEntity = -1;

	for ( int32 i = 0; i < lastEntity; i++ )
	{
		CPed *victim = (CPed*)peds[i];
		ASSERT(victim!=nil);

		if (driver != victim && !victim->DyingOrDead() && victim->m_attachedTo != vehicle)
		{
			float lineDist = CCollision::DistToLine(source, target, &victim->GetPosition());

			float weight = 1.0f;
			float pedDist;
			if (heli)
			{
				float distToVictim = (victim->GetPosition() - vehicle->GetPosition()).Magnitude();
				pedDist = lineDist / Max(5.f, distToVictim);
			}
			else
			{
				float distToVictim = (victim->GetPosition() - driver->GetPosition()).Magnitude();
				pedDist = distanceFactor * distToVictim + lineDist;
				if (gradual) {
					weight = DriveByFade(pedDist, 1.55f, scoreLimit) * DriveByFade(lineDist, 0.80f, 1.50f);
					if (weight <= 0.0f)
						continue;
					// Rank fringe candidates behind centered ones; the D weight stays unchanged.
					float lateral = Abs(DotProduct(victim->GetPosition() - *source, crossAxis));
					if (lateral > 0.80f)
						pedDist += scoreLimit;
				}
			}

			if ( DotProduct((*target-*source), victim->GetPosition()-*source) > 0.0f && pedDist < closestEntityDist)
			{
				bestWeight = weight;
				closestEntity = i;
				closestEntityDist = pedDist;
			}
		}
	}
	if (closestEntity < 0)
		return;

	if (gradual) {
		// Blend directions, not endpoints: a nearby ped must not shorten the shot.
		CVector ray = *target - *source;
		CVector toPed = peds[closestEntity]->GetPosition() - *source;
		float length = ray.Magnitude();
		float distance = toPed.Magnitude();
		if (distance < 0.001f || length < 0.001f)
			return;
		CVector aim = (1.0f - bestWeight) * ray + (bestWeight * length / distance) * toPed;
		aim.Normalise();
		*target = *source + length * aim;
		return;
	}

	float maxAimDistance = CAR_DRIVEBYAUTOAIMING_MAXDIST;
	if (model == MI_HUNTER)
	{
		maxAimDistance = Tan(DEGTORAD(fHunterAimingAngle));
	}
	else if (model == MI_SEASPAR || model == MI_SPARROW)
	{
		maxAimDistance = Tan(DEGTORAD(fSeaSparrowAimingAngle));
	}

	if ( closestEntityDist < maxAimDistance )
	{
		CEntity *victim = peds[closestEntity];
		ASSERT(victim!=nil);

		float distToTarget = (*source - *target).Magnitude();
		float distToSource = (*source - victim->GetPosition()).Magnitude();
		*target = (distToTarget / distToSource) * (victim->GetPosition() - *source) + *source;
	}
}

void
CWeapon::Reload(void)
{
	m_driveByPhase = 0;
	m_driveByTopOff = false;
	if (m_nAmmoTotal == 0)
		return;

	CWeaponInfo *info = GetInfo();

	if (m_nAmmoTotal >= info->m_nAmountofAmmunition)
		m_nAmmoInClip = info->m_nAmountofAmmunition;
	else
		m_nAmmoInClip = m_nAmmoTotal;
}

void
CWeapon::Update(int32 audioEntity, CPed *pedToAdjustSound)
{
	CWeaponInfo *info = GetInfo();

	switch ( m_eWeaponState )
	{
		case WEAPONSTATE_MELEE_MADECONTACT:
		{
			m_eWeaponState = WEAPONSTATE_READY;
			break;
		}

		case WEAPONSTATE_FIRING:
		{
			if ( IsShotgun(m_eWeaponType) && AEHANDLE_IS_OK(audioEntity) )
			{
				uint32 timePassed = m_nTimer - CWeaponInfo::GetReloadSampleTime(m_eWeaponType);
				if ( CTimer::GetPreviousTimeInMilliseconds() < timePassed && CTimer::GetTimeInMilliseconds() >= timePassed )
					DMAudio.PlayOneShot(audioEntity, SOUND_WEAPON_RELOAD, 0.0f);
			}

			if ( CTimer::GetTimeInMilliseconds() > m_nTimer )
			{
				if ( GetInfo()->m_eWeaponFire != WEAPON_FIRE_MELEE && m_nAmmoTotal == 0 ) {
					m_eWeaponState = WEAPONSTATE_OUT_OF_AMMO;
					CPickups::RemoveAllPickupsOfACertainWeaponGroupWithNoAmmo(m_eWeaponType);
				} else
					m_eWeaponState = WEAPONSTATE_READY;
			}

			break;
		}

		case WEAPONSTATE_RELOADING:
		{
			if (m_eWeaponType == WEAPONTYPE_M249 && pedToAdjustSound && pedToAdjustSound->GetWeapon() == this)
				pedToAdjustSound->UpdateReloadPose();
			if  ( AEHANDLE_IS_OK(audioEntity) && IsValidWeaponType(m_eWeaponType))
			{
				CAnimBlendAssociation *reloadAssoc = nil;
				if (pedToAdjustSound) {
					if (CPed::GetReloadAnim(info) && (!CWorld::Players[CWorld::PlayerInFocus].m_bFastReload || !pedToAdjustSound->IsPlayer())) {
						reloadAssoc = RpAnimBlendClumpGetAssociation(pedToAdjustSound->GetClump(), m_reloadPose == 2 ? CPed::GetCrouchReloadAnim(info) : CPed::GetReloadAnim(info));
						if (!reloadAssoc) {
							reloadAssoc = RpAnimBlendClumpGetAssociation(pedToAdjustSound->GetClump(), CPed::GetCrouchReloadAnim(info));
						}
					}
				}
				if (reloadAssoc && reloadAssoc->IsRunning() && reloadAssoc->blendAmount > 0.2f) {
					float soundStart = 0.75f;
					switch (info->m_AnimToPlay) {
						case ASSOCGRP_PYTHON:
							soundStart = fReloadAnimSampleFraction[0];
							break;
						case ASSOCGRP_COLT:
						case ASSOCGRP_TEC:
							soundStart = fReloadAnimSampleFraction[1];
							break;
						case ASSOCGRP_UZI:
							soundStart = fReloadAnimSampleFraction[2];
							break;
						case ASSOCGRP_RIFLE:
							soundStart = fReloadAnimSampleFraction[3];
							break;
						case ASSOCGRP_M60:
							soundStart = fReloadAnimSampleFraction[4];
							break;
						default:
							break;
					}
					if (reloadAssoc->GetProgress() >= soundStart && (reloadAssoc->currentTime - reloadAssoc->timeStep) / reloadAssoc->hierarchy->totalLength < soundStart)
						DMAudio.PlayOneShot(audioEntity, SOUND_WEAPON_RELOAD, m_eWeaponType);
					if (CTimer::GetTimeInMilliseconds() > m_nTimer && reloadAssoc->GetProgress() < 0.9f) {
						m_nTimer = CTimer::GetTimeInMilliseconds();
					}
				} else {
					uint32 timePassed = m_nTimer - CWeaponInfo::GetReloadSampleTime(m_eWeaponType);
					if (CTimer::GetPreviousTimeInMilliseconds() < timePassed && CTimer::GetTimeInMilliseconds() >= timePassed)
						DMAudio.PlayOneShot(audioEntity, SOUND_WEAPON_RELOAD, m_eWeaponType);
				}
			}

			if ( CTimer::GetTimeInMilliseconds() > m_nTimer )
			{
				Reload();
				m_eWeaponState = WEAPONSTATE_READY;
			}

			break;
		}
		default: break;
	}
}

void
FireOneInstantHitRound(CVector *source, CVector *target, int32 damage, CEntity *shooter)
{
	ASSERT(source!=nil);
	ASSERT(target!=nil);

	CEntity *attacker = shooter;
	if (shooter && shooter->IsVehicle() && ((CVehicle*)shooter)->pDriver)
		attacker = ((CVehicle*)shooter)->pDriver;
	if (attacker && attacker->IsPed() && ((CPed*)attacker)->IsPlayer())
		++CStats::RoundsFiredByPlayer;

	CParticle::AddParticle(PARTICLE_GUNFLASH, *source, CVector(0.0f, 0.0f, 0.0f));

	CPointLights::AddLight(CPointLights::LIGHT_POINT,
		*source, CVector(0.0f, 0.0f, 0.0f), 5.0f,
		1.0f, 0.8f, 0.0f, CPointLights::FOG_NONE, false);

	CColPoint point;
	CEntity *victim;
	CWorld::ProcessLineOfSight(*source, *target, point, victim, true, true, true, true, true, true, false);

	CParticle::AddParticle(PARTICLE_HELI_ATTACK, *source, ((*target) - (*source)) * 0.15f);

	if ( victim )
	{
		CountPlayerHit(attacker, victim);
		if ( victim->IsPed() )
		{
			CPed *victimPed = (CPed *)victim;
			if ( !victimPed->DyingOrDead() )
			{
				CVector pos = victimPed->GetPosition();

				CVector2D posOffset((*source).x-pos.x, (*source).y-pos.y);
				int32 localDir = victimPed->GetLocalDirection(posOffset);

				victimPed->ClearAttackByRemovingAnim();

				CAnimBlendAssociation *asoc = CAnimManager::AddAnimation(victimPed->GetClump(), ASSOCGRP_STD, AnimationId(ANIM_STD_HITBYGUN_FRONT + localDir));
				ASSERT(asoc!=nil);
				asoc->blendAmount = 0.0f;
				asoc->blendDelta  = 8.0f;

				victimPed->InflictDamage(attacker, WEAPONTYPE_UZI, damage, (ePedPieceTypes)point.pieceB, localDir);

				pos.z += 0.8f;

				if ( victimPed->GetIsOnScreen() )
				{
					if ( CGame::nastyGame )
					{
						for ( int32 i = 0; i < 4; i++ )
						{
							CVector dir;
							dir.x = CGeneral::GetRandomNumberInRange(-0.1f, 0.1f);
							dir.y = CGeneral::GetRandomNumberInRange(-0.1f, 0.1f);
							dir.z = CGeneral::GetRandomNumberInRange(-0.1f, 0.1f);

							CParticle::AddParticle(PARTICLE_BLOOD, pos, dir);
						}
					}
				}
			}
		}
		else if ( victim->IsVehicle() )
			((CVehicle *)victim)->InflictDamage(attacker, WEAPONTYPE_UZI,
			    shooter && shooter->IsVehicle() && shooter->GetModelIndex() == MI_PREDATOR ? 24 : damage);
		//BUG ? no CGlass::WasGlassHitByBullet

		switch ( victim->GetType() )
		{
			case ENTITY_TYPE_BUILDING:
			{
				PlayOneShotScriptObject(SCRIPT_SOUND_BULLET_HIT_GROUND_1, point.point);
				CParticle::AddParticle(PARTICLE_SMOKE, point.point, CVector(0.0f, 0.0f, 0.01f));
				break;
			}
			case ENTITY_TYPE_VEHICLE:
			{
				DMAudio.PlayOneShot(((CPhysical*)victim)->m_audioEntityId, SOUND_WEAPON_HIT_VEHICLE, 1.0f);
				break;
			}
			case ENTITY_TYPE_PED:
			{
				DMAudio.PlayOneShot(((CPhysical*)victim)->m_audioEntityId, SOUND_WEAPON_HIT_PED, 1.0f);
				((CPed*)victim)->Say(SOUND_PED_BULLET_HIT);
				break;
			}
			case ENTITY_TYPE_OBJECT:
			{
				PlayOneShotScriptObject(SCRIPT_SOUND_BULLET_HIT_GROUND_2, point.point);
				break;
			}
			case ENTITY_TYPE_DUMMY:
			{
				PlayOneShotScriptObject(SCRIPT_SOUND_BULLET_HIT_GROUND_3, point.point);
				break;
			}
			default: break;
		}
	}
	else
	{
		float waterLevel;
		if ( CWaterLevel::GetWaterLevel((*target).x, (*target).y, (*target).z + 10.0f, &waterLevel, false) )
		{
			CParticle::AddParticle(PARTICLE_BOAT_SPLASH, CVector((*target).x, (*target).y, waterLevel), CVector(0.0f, 0.0f, 0.01f));
			PlayOneShotScriptObject(SCRIPT_SOUND_BULLET_HIT_WATER, point.point); // no sound(empty)
		}
	}
}

bool
CWeapon::IsTypeMelee(void)
{
	return CWeaponInfo::GetWeaponInfo(m_eWeaponType)->m_eWeaponFire == WEAPON_FIRE_MELEE;
}

bool
CWeapon::IsType2Handed(void)
{
	return m_eWeaponType == WEAPONTYPE_FLAMETHROWER || m_eWeaponType == WEAPONTYPE_HELICANNON || m_eWeaponType == WEAPONTYPE_M60 ||
		m_eWeaponType == WEAPONTYPE_M4 || IsShotgun(m_eWeaponType) ||
		m_eWeaponType == WEAPONTYPE_RUGER || IsExtendedWeaponType(m_eWeaponType) ||
		m_eWeaponType == WEAPONTYPE_SNIPERRIFLE || m_eWeaponType == WEAPONTYPE_LASERSCOPE;
}

void
CWeapon::MakePedsJumpAtShot(CPhysical *shooter, CVector *source, CVector *target)
{
	ASSERT(shooter!=nil);
	ASSERT(source!=nil);
	ASSERT(target!=nil);

	float minx = Min(source->x, target->x) - 2.0f;
	float maxx = Max(source->x, target->x) + 2.0f;
	float miny = Min(source->y, target->y) - 2.0f;
	float maxy = Max(source->y, target->y) + 2.0f;
	float minz = Min(source->z, target->z) - 2.0f;
	float maxz = Max(source->z, target->z) + 2.0f;

	for ( int32 i = CPools::GetPedPool()->GetSize() - 1; i >= 0; i--)
	{
		CPed *ped = CPools::GetPedPool()->GetSlot(i);

		if ( ped )
		{
			if (   ped->GetPosition().x > minx && ped->GetPosition().x < maxx
				&& ped->GetPosition().y > miny && ped->GetPosition().y < maxy
				&& ped->GetPosition().z > minz && ped->GetPosition().z < maxz )
			{
				if ( ped != FindPlayerPed() && !((uint8)(ped->m_randomSeed ^ CGeneral::GetRandomNumber()) & 31) )
					ped->SetEvasiveDive(shooter, 1);
			}
		}
	}
}

bool
CWeapon::HitsGround(CEntity *holder, CVector *fireSource, CEntity *aimingTo)
{
	ASSERT(holder!=nil);
	ASSERT(aimingTo!=nil);

	if (!holder->IsPed() || !((CPed*)holder)->m_pSeekTarget)
		return false;

	CWeaponInfo *info = GetInfo();

	CVector adjustedOffset = info->m_vecFireOffset;
	adjustedOffset.z += 0.6f;

	CVector source, target;
	CEntity *foundEnt = nil;
	CColPoint foundCol;

	if (fireSource)
		source = *fireSource;
	else
		source = holder->GetMatrix() * adjustedOffset;

	CEntity *aimEntity = aimingTo ? aimingTo : ((CPed*)holder)->m_pSeekTarget;
	ASSERT(aimEntity!=nil);

	target = aimEntity->GetPosition();
	target.z += 0.6f;

	CWorld::ProcessLineOfSight(source, target, foundCol, foundEnt, true, false, false, false, false, false, false);
	if (foundEnt && foundEnt->IsBuilding()) {
		// That was supposed to be Magnitude, according to leftover code in assembly
		float diff = (foundCol.point.z - source.z);
		if (diff < 0.0f && diff > -3.0f)
			return true;
	}

	return false;
}

void
CWeapon::BlowUpExplosiveThings(CEntity *thing, CEntity *source)
{
#ifdef FIX_BUGS
	if ( thing && thing->IsObject() )
#else
	if ( thing )
#endif
	{
		CObject *object = (CObject*)thing;
		int32 mi = object->GetModelIndex();
		if ( IsExplosiveThingModel(mi) && !object->bHasBeenDamaged && object->IsObject() )
		{
			object->bHasBeenDamaged = true;

			CExplosion::AddExplosion(object, source, EXPLOSION_BARREL, object->GetPosition()+CVector(0.0f,0.0f,0.5f), 100);

			if ( MI_EXPLODINGBARREL == mi )
				object->m_vecMoveSpeed.z += 0.55f;
			else
				object->m_vecMoveSpeed.z += 0.45f;

			object->m_vecMoveSpeed.x += float((CGeneral::GetRandomNumber()&255) - 128) * 0.0002f;
			object->m_vecMoveSpeed.y += float((CGeneral::GetRandomNumber()&255) - 128) * 0.0002f;

			if ( object->GetIsStatic())
			{
				object->SetIsStatic(false);
				object->AddToMovingList();
			}
		}
	}
}

bool
CWeapon::HasWeaponAmmoToBeUsed(void)
{
	// FIX: This is better (not bug tho)
//#if 0
	if (m_eWeaponType <= WEAPONTYPE_CHAINSAW)
//#else
//	if (CWeaponInfo::GetWeaponInfo(m_eWeaponType)->m_eWeaponFire == WEAPON_FIRE_MELEE)
//#endif
		return true;
	else
		return m_nAmmoTotal != 0;
}

bool
CPed::IsPedDoingDriveByShooting(void)
{
#ifdef FIX_BUGS
	if (FindPlayerPed() == this && CWeaponInfo::GetWeaponInfo(GetWeapon()->m_eWeaponType)->m_nWeaponSlot == WEAPONSLOT_SUBMACHINEGUN) {
#else
	if (FindPlayerPed() == this && GetWeapon()->m_eWeaponType == WEAPONTYPE_UZI) {
#endif
		if (TheCamera.Cams[TheCamera.ActiveCam].LookingLeft || TheCamera.Cams[TheCamera.ActiveCam].LookingRight)
			return true;
	}
	return false;
}

bool
CWeapon::ProcessLineOfSight(CVector const &point1, CVector const &point2, CColPoint &point, CEntity *&entity, eWeaponType type, CEntity *shooter, bool checkBuildings, bool checkVehicles, bool checkPeds, bool checkObjects, bool checkDummies, bool ignoreSeeThrough, bool ignoreSomeObjects)
{
	return CWorld::ProcessLineOfSight(point1, point2, point, entity, checkBuildings, checkVehicles, checkPeds, checkObjects, checkDummies, false, ignoreSomeObjects, true);
}


void
CWeapon::CheckForShootingVehicleOccupant(CEntity **victim, CColPoint *point, eWeaponType weapon, CVector const& source, CVector const& target)
{
	if (!(*victim)->IsVehicle())
		return;

	CColSphere headSphere;

	CVehicle *veh = (CVehicle*)*victim;
	CColPoint origPoint(*point);
	float radius = 1.0f;
	bool found = false;
	CColLine shootLine(source, target);
	if ((target - source).MagnitudeSqr() < .000001f)
		return;
	// The whole shot line counts, as in the original game. A car's collision model cannot tell a
	// window from a door: spheres wrap the cabin and the side windows have no collision at all, so
	// stopping at the first surface that is not glass left nobody in a car who could be hit.
	// Keep sealed-cabin and armored ground vehicles protected from occupant headshots through armor.
	if (veh->IsCar() &&
	    (CGroundVehicleMgr::HasSealedCabin(veh) || CGroundVehicleMgr::GetArmorClass(veh) != GROUND_ARMOR_NONE))
		return;

	if (veh->pDriver && veh->pDriver->bCanBeShotInVehicle && veh->pDriver->HasPedNode(PED_HEAD)) {
		CVector pos(0.f, 0.f, 0.f);
		veh->pDriver->TransformToNode(pos, PED_HEAD);
		headSphere.Set(0.2f, pos + CVector(0.f, 0.f, 0.1f), 0, PEDPIECE_HEAD);
		if (CCollision::ProcessLineSphere(shootLine, headSphere, *point, radius)) {
			*victim = veh->pDriver;
			found = true;
		}
	}
	
	for(int i = 0; i < ARRAY_SIZE(veh->pPassengers); i++) {
		CPed *passenger = veh->pPassengers[i];
		if (passenger && passenger->bCanBeShotInVehicle && passenger->HasPedNode(PED_HEAD)) {
			CVector pos(0.f, 0.f, 0.f);
			passenger->TransformToNode(pos, PED_HEAD);
			headSphere.Set(0.2f, pos + CVector(0.f, 0.f, 0.1f), 0, PEDPIECE_HEAD);
			if (CCollision::ProcessLineSphere(shootLine, headSphere, *point, radius)) {
				*victim = passenger;
				found = true;
			}
		}
	}
	if (CPed *gunner = CHeli::GetGunshipGunner(veh)) {
		CMatrix invVehMat;
		Invert(veh->GetMatrix(), invVehMat);
		const CVector localHit = invVehMat * origPoint.point;
		// Restrict cabin gunner hits to shots entering through the doorless rear bay (exclude belly & metal roof).
		if (gunner->HasPedNode(PED_HEAD) && gunner->HasPedNode(PED_MID) &&
		    localHit.y >= -0.95f && localHit.y <= 0.90f &&
		    localHit.z > -0.20f && localHit.z <= 1.05f &&
		    Abs(DotProduct(origPoint.normal, veh->GetUp())) < 0.65f) {
			CVector shotDir = target - source;
			const float segLen = shotDir.Magnitude();
			if (segLen > 0.001f) {
				shotDir *= 1.0f / segLen;
				const float hitDist = (origPoint.point - source).Magnitude();
				// Extend 1.8 m past the fuselage hit so per-frame sniper steps reach the gunner.
				const CVector gunnerEnd = source + shotDir * Max(segLen, hitDist + 1.8f);
				CColLine gunnerLine(source, gunnerEnd);
				CColPoint gunnerPoint;
				float gunnerT = 1.0f;
				bool gunnerHit = false;

				CVector headPos(0.f, 0.f, 0.f);
				gunner->TransformToNode(headPos, PED_HEAD);
				headSphere.Set(0.22f, headPos + CVector(0.f, 0.f, 0.08f), 0, PEDPIECE_HEAD);
				if (CCollision::ProcessLineSphere(gunnerLine, headSphere, gunnerPoint, gunnerT))
					gunnerHit = true;

				CVector midPos(0.f, 0.f, 0.f);
				gunner->TransformToNode(midPos, PED_MID);
				headSphere.Set(0.34f, midPos, 0, PEDPIECE_TORSO);
				if (CCollision::ProcessLineSphere(gunnerLine, headSphere, gunnerPoint, gunnerT))
					gunnerHit = true;

				if (gunnerHit) {
					const float gunnerDistSq = (gunnerPoint.point - source).MagnitudeSqr();
					const float prevDistSq = found ? (point->point - source).MagnitudeSqr() : 1e30f;
					if (gunnerDistSq < prevDistSq) {
						*victim = gunner;
						*point = gunnerPoint;
						found = true;
					}
				}
			}
		}
	}
	if (veh->IsCar()) {
		CVector distVec = target - source;
		if (DotProduct(distVec, veh->GetForward()) < 0.0f && DotProduct(distVec, veh->GetUp()) <= 0.0f) {
			CColModel *colModel = veh->GetColModel();
			if (colModel->numTriangles > 0) {
				bool passesGlass = false;
				CMatrix invVehMat;
				Invert(veh->GetMatrix(), invVehMat);
				shootLine.p0 = invVehMat * shootLine.p0;
				shootLine.p1 = invVehMat * shootLine.p1;
				CCollision::CalculateTrianglePlanes(colModel);
				for (int i = 0; i < colModel->numTriangles; i++) {
					if (colModel->triangles[i].surface == SURFACE_GLASS &&
						CCollision::TestLineTriangle(shootLine, colModel->vertices, colModel->triangles[i], colModel->trianglePlanes[i])) {
						passesGlass = true;
						break;
					}
				}
				CAutomobile *car = (CAutomobile*)veh;

				// No need to damage windscreen if there isn't one.
				if (passesGlass && car->Damage.ProgressPanelDamage(VEHPANEL_WINDSCREEN)) {
					if (car->Damage.GetPanelStatus(VEHPANEL_WINDSCREEN) == PANEL_STATUS_SMASHED2)
						car->Damage.ProgressPanelDamage(VEHPANEL_WINDSCREEN);

					car->SetPanelDamage(CAR_WINDSCREEN, VEHPANEL_WINDSCREEN, true);
					DMAudio.PlayOneShot(veh->m_audioEntityId, SOUND_CAR_WINDSHIELD_CRACK, 0.f);
				}
			}
		}
	}

	if (!found) {
		*victim = veh;
		*point = origPoint;
	}
}

#define CopyFromBuf(buf, data) memcpy(&data, buf, sizeof(data)); SkipSaveBuf(buf, sizeof(data));
#define CopyToBuf(buf, data) memcpy(buf, &data, sizeof(data)); SkipSaveBuf(buf, sizeof(data));
void
CWeapon::Save(uint8*& buf)
{
	CopyToBuf(buf, m_eWeaponType);
	CopyToBuf(buf, m_eWeaponState);
	CopyToBuf(buf, m_nAmmoInClip);
	CopyToBuf(buf, m_nAmmoTotal);
	CopyToBuf(buf, m_nTimer);
	CopyToBuf(buf, m_bAddRotOffset);
}

void
CWeapon::Load(uint8*& buf)
{
	m_driveByPhase = 0;
	m_driveByTopOff = false;
	m_reloadPose = 0;
	CopyFromBuf(buf, m_eWeaponType);
	CopyFromBuf(buf, m_eWeaponState);
	CopyFromBuf(buf, m_nAmmoInClip);
	CopyFromBuf(buf, m_nAmmoTotal);
	CopyFromBuf(buf, m_nTimer);
	CopyFromBuf(buf, m_bAddRotOffset);
}

#undef CopyFromBuf
#undef CopyToBuf

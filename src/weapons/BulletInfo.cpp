#include "common.h"

#include "BulletInfo.h"

#include "AnimBlendAssociation.h"
#include "DMAudio.h"
#include "AudioScriptObject.h"
#include "Collision.h"
#include "RpAnimBlend.h"
#include "Entity.h"
#include "EventList.h"
#include "Fire.h"
#include "Glass.h"
#include "Particle.h"
#include "Ped.h"
#include "Object.h"
#include "Stats.h"
#include "Timer.h"
#include "Vehicle.h"
#include "Weapon.h"
#include "WeaponInfo.h"
#include "World.h"
#include "SurfaceTable.h"
#include "Heli.h"

#ifdef SQUEEZE_PERFORMANCE
uint32 bulletInfoInUse;
#endif

#define BULLET_LIFETIME (1000)
#define NUM_PED_BLOOD_PARTICLES (8)
#define BLOOD_PARTICLE_OFFSET (CVector(0.0f, 0.0f, 0.0f))
#define NUM_VEHICLE_SPARKS (16)
#define NUM_TYRE_POP_SMOKES (4)
#define NUM_OTHER_SPARKS (8)
#define BULLET_HIT_FORCE (7.5f)

CBulletInfo gaBulletInfo[CBulletInfo::NUM_BULLETS];
CBulletInfo::SniperFrame CBulletInfo::ms_sniperFrame;

static bool
ClipBulletSegment(const CVector &start, CVector &end)
{
#ifdef EXTENDED_AIRSPACE
	const float minX = -EXTENDED_AIRSPACE_LIMIT, maxX = EXTENDED_AIRSPACE_LIMIT;
	const float minY = -EXTENDED_AIRSPACE_LIMIT, maxY = EXTENDED_AIRSPACE_LIMIT;
#else
	// In the original map the sector at the upper limit is already out of bounds.
	const float minX = WORLD_MIN_X, maxX = WORLD_MAX_X - 0.001f;
	const float minY = WORLD_MIN_Y, maxY = WORLD_MAX_Y - 0.001f;
#endif
	if (start.x < minX || start.x > maxX || start.y < minY || start.y > maxY) {
		end = start;
		return true;
	}
	const CVector delta = end - start;
	float t = 1.0f;
	if (end.x < minX || end.x > maxX)
		t = ((delta.x < 0.0f ? minX : maxX) - start.x) / delta.x;
	if (end.y < minY || end.y > maxY)
		t = Min(t, ((delta.y < 0.0f ? minY : maxY) - start.y) / delta.y);
	if (t >= 1.0f)
		return false;
	end = start + delta * t;
	end.x = Clamp(end.x, minX, maxX);
	end.y = Clamp(end.y, minY, maxY);
	return true;
}

static CVector
CabinTraceEnd(CEntity *hit, const CVector &contact, const CVector &start, const CVector &end, float futureDistance)
{
	if (!hit->IsVehicle() || ((CVehicle*)hit)->GetVehicleAppearance() != VEHICLE_APPEARANCE_CAR)
		return end;
	CVector direction = end - start;
	if (direction.MagnitudeSqr() < 0.000001f)
		return end;
	direction.Normalise();
	const float reach = (end - contact).Magnitude() + futureDistance;
	CVector limit = contact + direction * Min(2.0f * hit->GetBoundRadius(), reach);
	ClipBulletSegment(contact, limit);
	if ((limit - contact).MagnitudeSqr() < 0.000001f)
		return contact;
	CEntity *saved = CWorld::pIgnoreEntity;
	CWorld::pIgnoreEntity = hit;
	CColPoint point;
	CEntity *blocker = nil;
	if (CWorld::ProcessLineOfSight(contact, limit, point, blocker, true, true, true, true, true, false, false, true))
		limit = point.point;
	CWorld::pIgnoreEntity = saved;
	return limit;
}

void
CBulletInfo::Retire()
{
	CEntity::SetDamageReference(m_pSource, nil);
#ifdef SQUEEZE_PERFORMANCE
	if (m_bInUse)
		--bulletInfoInUse;
#endif
	m_bInUse = false;
}

void CBulletInfo::Initialise(void)
{
	debug("Initialising CBulletInfo...\n");
	ms_sniperFrame.count = 0;
	for (int i = 0; i < NUM_BULLETS; i++) {
		gaBulletInfo[i].Retire();
		gaBulletInfo[i].m_eWeaponType = WEAPONTYPE_COLT45;
		gaBulletInfo[i].m_fTimer = 0.0f;
	}
	debug("CBulletInfo ready\n");
#ifdef SQUEEZE_PERFORMANCE
	bulletInfoInUse = 0;
#endif
}

void CBulletInfo::Shutdown(void)
{
	debug("Shutting down CBulletInfo...\n");
	for (int i = 0; i < NUM_BULLETS; ++i)
		gaBulletInfo[i].Retire();
	ms_sniperFrame.count = 0;
	debug("CBulletInfo shut down\n");
}

bool CBulletInfo::AddBullet(CEntity* pSource, eWeaponType type, CVector vecPosition, CVector vecSpeed)
{
	int i;
	for (i = 0; i < NUM_BULLETS; i++) {
		if (!gaBulletInfo[i].m_bInUse)
			break;
	}
	if (i == NUM_BULLETS)
		return false;
	CEntity::SetDamageReference(gaBulletInfo[i].m_pSource, pSource);
	gaBulletInfo[i].m_eWeaponType = type;
	gaBulletInfo[i].m_nDamage = CWeaponInfo::GetWeaponInfo(type)->m_nDamage;
	gaBulletInfo[i].m_vecPosition = vecPosition;
	gaBulletInfo[i].m_vecSpeed = vecSpeed;
	gaBulletInfo[i].m_fTimer = CTimer::GetTimeInMilliseconds() + BULLET_LIFETIME;
	gaBulletInfo[i].m_bInUse = true;

#ifdef SQUEEZE_PERFORMANCE
	bulletInfoInUse++;
#endif
	return true;
}

void CBulletInfo::Update(void)
{
	ms_sniperFrame.count = 0;
#ifdef SQUEEZE_PERFORMANCE
	if (bulletInfoInUse == 0)
		return;
#endif
	for (int i = 0; i < NUM_BULLETS; i++) {
		CBulletInfo* pBullet = &gaBulletInfo[i];
		if (!pBullet->m_bInUse)
			continue;
		if (CTimer::GetTimeInMilliseconds() > pBullet->m_fTimer) {
			pBullet->Retire();
			continue;
		}
		CVector vecOldPos = pBullet->m_vecPosition;
		CVector vecNewPos = pBullet->m_vecPosition + pBullet->m_vecSpeed * CTimer::GetTimeStep() * 0.5f;

		bool stop = ClipBulletSegment(vecOldPos, vecNewPos);
		if ((vecNewPos - vecOldPos).MagnitudeSqr() == 0.0f) {
			if (stop)
				pBullet->Retire();
			continue;
		}
		CEntity *savedIgnore = CWorld::pIgnoreEntity;
		const bool savedDead = CWorld::bIncludeDeadPeds, savedBikers = CWorld::bIncludeBikers, savedTyres = CWorld::bIncludeCarTyres;
		CWorld::bIncludeDeadPeds = true;
		CWorld::bIncludeBikers = true;
		CWorld::bIncludeCarTyres = true;
		CWorld::pIgnoreEntity = pBullet->m_pSource;
		CColPoint point;
		CEntity* pHitEntity;
		if (CWorld::ProcessLineOfSight(vecOldPos, vecNewPos, point, pHitEntity, true, true, true, true, true, false, false, true)) {

			const float remainingMs = pBullet->m_fTimer - CTimer::GetTimeInMilliseconds();
			const float futureDistance = pBullet->m_vecSpeed.Magnitude() * (0.5f * 50.0f / 1000.0f) * remainingMs;
			const CVector cabinEnd = CabinTraceEnd(pHitEntity, point.point, vecOldPos, vecNewPos, futureDistance);
			CWeapon::CheckForShootingVehicleOccupant(&pHitEntity, &point, pBullet->m_eWeaponType, vecOldPos, cabinEnd);
			if (pHitEntity->IsPed()) {
				CPed* pPed = (CPed*)pHitEntity;
				const bool hitLivePed = !pPed->DyingOrDead() && pPed != pBullet->m_pSource;
				if (hitLivePed) {
					if (pPed->IsPedInControl() && !pPed->bIsDucking) {
						pPed->ClearAttackByRemovingAnim();
						CAnimBlendAssociation* pAnim = CAnimManager::AddAnimation(pPed->GetClump(), ASSOCGRP_STD, ANIM_STD_HITBYGUN_FRONT);
						pAnim->SetBlend(0.0f, 8.0f);
					}
					pPed->InflictDamage(pBullet->m_pSource, pBullet->m_eWeaponType, pBullet->m_nDamage, (ePedPieceTypes)point.pieceB, pPed->GetLocalDirection(pPed->GetPosition() - point.point));
					CEventList::RegisterEvent(pPed->m_nPedType == PEDTYPE_COP ? EVENT_SHOOT_COP : EVENT_SHOOT_PED, EVENT_ENTITY_PED, pPed, (CPed*)pBullet->m_pSource, 1000);
				}
				if (CGame::nastyGame) {
					CVector vecParticleDirection = (point.point - pPed->GetPosition()) * 0.01f;
					vecParticleDirection.z = 0.01f;
					if (pPed->GetIsOnScreen()) {
						for (int j = 0; j < NUM_PED_BLOOD_PARTICLES; j++)
							CParticle::AddParticle(PARTICLE_BLOOD_SMALL, point.point + BLOOD_PARTICLE_OFFSET, vecParticleDirection);
					}
					if (pPed->GetPedState() == PED_DEAD) {
						CAnimBlendAssociation* pAnim;
						if (RpAnimBlendClumpGetFirstAssociation(pPed->GetClump(), ASSOC_FRONTAL))
							pAnim = CAnimManager::BlendAnimation(pPed->GetClump(), ASSOCGRP_STD, ANIM_STD_HIT_FLOOR_FRONT, 8.0f);
						else
							pAnim = CAnimManager::BlendAnimation(pPed->GetClump(), ASSOCGRP_STD, ANIM_STD_HIT_FLOOR, 8.0f);
						if (pAnim) {
							pAnim->SetCurrentTime(0.0f);
							pAnim->flags |= ASSOC_RUNNING;
							pAnim->flags &= ~ASSOC_FADEOUTWHENDONE;
						}
					}
				}
				if (hitLivePed || CGame::nastyGame) {
					stop = true;
					vecNewPos = point.point;
				}
			}
			else if (pHitEntity->IsVehicle()) {
				CEntity *source = pBullet->m_pSource;
				if ( !source || !source->IsPed() || ((CPed*)source)->m_attachedTo != pHitEntity) {
					if ( point.pieceB >= CAR_PIECE_WHEEL_LF && point.pieceB <= CAR_PIECE_WHEEL_RR ) {
						CWeapon::ShootTyre((CVehicle*)pHitEntity, point.pieceB, source);
						for (int j=0; j<NUM_TYRE_POP_SMOKES; j++) {
							CParticle::AddParticle(PARTICLE_BULLETHIT_SMOKE, point.point, point.normal / 20);
						}
					} else {
						// CVector sth(0.0f, 0.0f, 0.0f); // unused
						((CVehicle*)pHitEntity)->InflictDamage(source, pBullet->m_eWeaponType, pBullet->m_nDamage);
						if ( pBullet->m_eWeaponType == WEAPONTYPE_FLAMETHROWER ) {
							gFireManager.StartFire(pHitEntity, pBullet->m_pSource, 0.8f, 1);
						} else {
							for (int j=0; j<NUM_VEHICLE_SPARKS; j++) {
								CParticle::AddParticle(PARTICLE_SPARK, point.point, point.normal / 20);
							}
						}
					}
				}
#ifdef FIX_BUGS
				stop = true;
				vecNewPos = point.point;
#endif
			} else {
				for (int j = 0; j < NUM_OTHER_SPARKS; j++)
					CParticle::AddParticle(PARTICLE_SPARK, point.point, point.normal / 20);
				CEntity *source = pBullet->m_pSource;
				if ( !source || !source->IsPed() || ((CPed*)source)->m_attachedTo != pHitEntity) {
					if (pHitEntity->IsObject()) {
						CObject *pHitObject = (CObject*)pHitEntity;
						if ( !pHitObject->bInfiniteMass && pHitObject->m_fCollisionDamageMultiplier < 99.9f) {
							pHitObject->ApplyBulletImpulse(point.normal * -BULLET_HIT_FORCE);
						} else if (pHitObject->m_nCollisionDamageEffect >= DAMAGE_EFFECT_SMASH_COMPLETELY) {
							pHitObject->ObjectDamage(50.f);
						}
					}
				}
#ifdef FIX_BUGS
				stop = true;
				vecNewPos = point.point;
#endif
			}
			if (pBullet->m_eWeaponType == WEAPONTYPE_SNIPERRIFLE || pBullet->m_eWeaponType == WEAPONTYPE_LASERSCOPE) {
				switch (pHitEntity->GetType()) {
					case ENTITY_TYPE_BUILDING:
						PlayOneShotScriptObject(SCRIPT_SOUND_BULLET_HIT_GROUND_1, pHitEntity->GetPosition());
						break;
					case ENTITY_TYPE_OBJECT:
						PlayOneShotScriptObject(SCRIPT_SOUND_BULLET_HIT_GROUND_2, pHitEntity->GetPosition());
						break;
					case ENTITY_TYPE_DUMMY:
						PlayOneShotScriptObject(SCRIPT_SOUND_BULLET_HIT_GROUND_3, pHitEntity->GetPosition());
						break;
					case ENTITY_TYPE_PED:
						++CStats::BulletsThatHit;
						DMAudio.PlayOneShot(((CPed*)pHitEntity)->m_audioEntityId, SOUND_WEAPON_HIT_PED, 1.0f);
						((CPed*)pHitEntity)->Say(SOUND_PED_BULLET_HIT);
						break;
					case ENTITY_TYPE_VEHICLE:
						++CStats::BulletsThatHit;
						DMAudio.PlayOneShot(((CVehicle*)pHitEntity)->m_audioEntityId, SOUND_WEAPON_HIT_VEHICLE, 1.0f);
						break;
						default: break;
				}
			}
			CGlass::WasGlassHitByBullet(pHitEntity, point.point);
			CWeapon::BlowUpExplosiveThings(pHitEntity, pBullet->m_pSource);
		}
		CWorld::pIgnoreEntity = savedIgnore;
		CWorld::bIncludeDeadPeds = savedDead;
		CWorld::bIncludeCarTyres = savedTyres;
		CWorld::bIncludeBikers = savedBikers;
		if (pBullet->m_eWeaponType == WEAPONTYPE_SNIPERRIFLE || pBullet->m_eWeaponType == WEAPONTYPE_LASERSCOPE) {
			const int slot = ms_sniperFrame.count++;
			ms_sniperFrame.start[slot] = vecOldPos;
			ms_sniperFrame.end[slot] = vecNewPos;
			CHeli::TestSniperCollision(&ms_sniperFrame.start[slot], &ms_sniperFrame.end[slot]);
		}
		pBullet->m_vecPosition = vecNewPos;
		if (stop)
			pBullet->Retire();
	}
}

bool CBulletInfo::TestForSniperBullet(float x1, float x2, float y1, float y2, float z1, float z2)
{
	CColBox box;
	box.Set(CVector(x1, y1, z1), CVector(x2, y2, z2), SURFACE_DEFAULT, 0);
	for (int i = 0; i < ms_sniperFrame.count; ++i)
		if (CCollision::TestLineBox(CColLine(ms_sniperFrame.start[i], ms_sniperFrame.end[i]), box))
			return true;
	return false;
}

#include "common.h"
#include "NpcCombatAI.h"
#include "PedConfig.h"

#ifdef TACTICAL_NPC_COMBAT
#include "CopPed.h"
#include "CutsceneMgr.h"
#include "General.h"
#include "Pools.h"
#include "Replay.h"
#include "Vehicle.h"
#include "World.h"
#include "Heli.h"

namespace {
struct Profile {
	int crouch;
	float focusMs, discipline;
};
const Profile profiles[] = {
	{10, 1400.f, 0.85f}, {28, 1050.f, 1.0f},
	{35, 1000.f, 1.0f},  {50,  750.f, 1.15f}
};

int Tier(CPed *p)
{
	if (PedConfig::IsEventMercenary(p) || PedConfig::GetBodyguard(p))
		return 1;
	if (p->m_nPedType == PEDTYPE_COP)
		return ((CCopPed*)p)->m_nCopType == COP_STREET ? 2 : 3;
	// Gangs.h: GANG_STREET is GANG3; GANG_DIAZ is GANG4.
	if (p->m_nPedType == PEDTYPE_GANG3 || p->m_nPedType == PEDTYPE_GANG6)
		return 0;
	return p->IsGangMember() || p->m_nPedType == PEDTYPE_SPECIAL ? 1 : 0;
}

struct Timing {
	int minFire, maxFire, minPause, maxPause, minClose, maxClose;
};
const Timing *Window(eWeaponType type)
{
	static const Timing times[] = {
		{320, 720,  650, 1250, 250, 550},
		{300, 650,  750, 1400, 350, 700},
		{380, 820,  700, 1350, 250, 550},
		{420, 900,  850, 1600, 320, 650},
		{850, 1700, 1100, 1900, 500, 950}
	};
	switch (type) {
	case WEAPONTYPE_COLT45: case WEAPONTYPE_PYTHON: return &times[0];
	case WEAPONTYPE_SHOTGUN: case WEAPONTYPE_SPAS12_SHOTGUN: case WEAPONTYPE_STUBBY_SHOTGUN: return &times[1];
	case WEAPONTYPE_TEC9: case WEAPONTYPE_UZI: case WEAPONTYPE_SILENCED_INGRAM: case WEAPONTYPE_MP5: return &times[2];
	case WEAPONTYPE_RUGER: case WEAPONTYPE_M4: case WEAPONTYPE_M16A1: return &times[3];
	case WEAPONTYPE_M60: case WEAPONTYPE_M249: case WEAPONTYPE_MINIGUN: return &times[4];
	default: return nil;
	}
}

enum Sight { CLEAR_LINE, RIM_LINE, SOLID, ALLY, COVER_CAR, PROTECTED_CAR };

struct State {
	bool used, ownsCrouch, cached, cachedDucking, cachedTargetDucking, focused, reloading, coverPeeked, seen;
	int32 owner, target, vehicle;
	int32 coverVehicle = -1;
	uint32 blockedByCarSince = 0;
	eWeaponType weapon;
	uint32 touched, checked, firstShot, lastShot, lastSeen, suppressUntil, nextDuck, pauseEnd, pendingShotEnd, coverPeekUntil;
	Sight sight;
	float rimOffset;
	float hitDistSq;
};
State slots[32];
State replaySlots[ARRAY_SIZE(slots)];

uint32 Now() { return CTimer::GetTimeInMilliseconds(); }

State *Find(CPed *p)
{
	const int32 ref = CPools::GetPedRef(p);
	for (State &s : slots)
		if (s.used && s.owner == ref)
			return &s;
	return nil;
}

bool Fixed(CPed *p)
{
	return p->bKindaStayInSamePlace || p->bStopAndShoot || p->m_attachedTo;
}

bool TacticalShooter(CPed *p)
{
	return !p->IsPlayer() && !p->bInVehicle && !p->DyingOrDead() &&
		Window(p->GetWeapon()->m_eWeaponType) && !CReplay::IsPlayingBack() && !CCutsceneMgr::IsRunning();
}

bool HasCombatTarget(CPed *p)
{
	return p->m_pedInObjective &&
		(p->m_objective == OBJECTIVE_KILL_CHAR_ON_FOOT || p->m_objective == OBJECTIVE_KILL_CHAR_ANY_MEANS);
}

bool Eligible(CPed *p)
{
	return HasCombatTarget(p) && p->m_pedInObjective->HasPedNode(PED_MID) && TacticalShooter(p);
}

void Stand(CPed *p, State &s)
{
	if (!s.ownsCrouch)
		return;
	s.ownsCrouch = false;
	s.reloading = false;
	if (!p->bDuckAndCover && p->bCrouchWhenShooting) {
		if (p->bIsDucking)
			p->ClearDuck(true);
		p->bCrouchWhenShooting = false;
	}
	s.cached = false;
	s.nextDuck = Now() + 2800;
}

int32 VehicleRef(CPed *t)
{
	return t->bInVehicle && t->m_pMyVehicle ? CPools::GetVehicleRef(t->m_pMyVehicle) : -1;
}

bool Matches(CPed *p, State &s)
{
	return p->m_pedInObjective && s.target == CPools::GetPedRef(p->m_pedInObjective) &&
		s.vehicle == VehicleRef(p->m_pedInObjective) && s.weapon == p->GetWeapon()->m_eWeaponType;
}

State *Acquire(CPed *p)
{
	State *slot = Find(p);
	if (slot && Matches(p, *slot)) {
		slot->touched = Now();
		return slot;
	}
	if (slot) {
		p->LeaveTemporaryCover(0);
		Stand(p, *slot);
	} else {
		for (State &s : slots) {
			if (!s.used || (!s.ownsCrouch && s.coverVehicle < 0 && Now() - s.touched > 5000)) {
				slot = &s;
				break;
			}
		}
	}
	if (!slot)
		return nil;
	*slot = State{};
	slot->used = true;
	slot->owner = CPools::GetPedRef(p);
	slot->target = CPools::GetPedRef(p->m_pedInObjective);
	slot->vehicle = VehicleRef(p->m_pedInObjective);
	slot->weapon = p->GetWeapon()->m_eWeaponType;
	slot->touched = Now();
	return slot;
}

bool Friendly(CPed *p, CPed *other)
{
	if (other == p || other->DyingOrDead() ||
	    (other->m_pedInObjective == p && (other->m_objective == OBJECTIVE_KILL_CHAR_ON_FOOT ||
	     other->m_objective == OBJECTIVE_KILL_CHAR_ANY_MEANS)))
		return false;
	if (p->m_leader == other || other->m_leader == p || (p->m_leader && p->m_leader == other->m_leader))
		return true;
	if (p->m_nPedType != other->m_nPedType)
		return false;
	return p->m_nPedType == PEDTYPE_COP ||
		(p->IsGangMember() && p->m_threatEntity != other && other->m_threatEntity != p);
}

Sight RayTrace(CPed *p, CEntity *target, CVehicle *vehicle, const CVector &start, const CVector &end,
	CEntity *cover, float &hitDistSq)
{
	hitDistSq = 0.f;
	CColPoint point;
	CEntity *hit = nil;
	CEntity *previous = CWorld::pIgnoreEntity;
	const bool bikers = CWorld::bIncludeBikers;
	CWorld::pIgnoreEntity = p;
	CWorld::bIncludeBikers = true;
	bool blocked = CWorld::ProcessLineOfSight(start, end, point, hit, true, true, true, true, true, false, false, true);
	if (blocked && cover && hit == cover) {
		// Only gunship gunners have the same attachment exception on the real shot.
		CVector dir = end - start;
		const float lenSq = dir.MagnitudeSqr();
		if (lenSq > 0.0001f) {
			dir *= 1.f / Sqrt(lenSq);
			CWorld::pIgnoreEntity = cover;
			for (int step = 0; step < 3; ++step) {
				const float rem = (end - point.point).Magnitude();
				if (rem <= 0.05f) {
					blocked = false;
					hit = nil;
					break;
				}
				const float advance = (step == 0) ? Min(0.1f, rem * 0.5f) : Min(0.40f, rem * 0.5f);
				const CVector resume = point.point + dir * advance;
				hit = nil;
				blocked = CWorld::ProcessLineOfSight(resume, end, point, hit, true, true, true, true, true, false, false, true);
				if (!blocked || hit != p)
					break;
			}
			if (blocked && hit == p) {
				blocked = false;
				hit = nil;
			}
		}
	}
	CWorld::pIgnoreEntity = previous;
	CWorld::bIncludeBikers = bikers;
	if (!blocked || !hit || hit == target || hit == vehicle)
		return CLEAR_LINE;
	if (!hit->IsPed()) {
		hitDistSq = (point.point - start).MagnitudeSqr();
		if (!CNpcCombatAI::IsProtectedHit(p, hit))
			return SOLID;
		// A guard's leader can be in a different protected vehicle.
		State *state = Find(p);
		return state && state->coverVehicle >= 0 && CPools::GetVehicle(state->coverVehicle) == hit
			? COVER_CAR : PROTECTED_CAR;
	}
	return Friendly(p, (CPed*)hit) ? ALLY : CLEAR_LINE;
}

Sight Trace(CPed *p, CVector start, float &rimOffset, float &hitDistSq, CEntity *cover = nil)
{
	rimOffset = 0.f;
	hitDistSq = 0.f;
	CPed *target = p->m_pedInObjective;
	CVehicle *vehicle = target->bInVehicle ? target->m_pMyVehicle : nil;
	CVector end;
	if (vehicle)
		end = vehicle->GetPosition();
	else
		target->m_pedIK.GetComponentPosition(end, PED_MID);
	Sight s = RayTrace(p, target, vehicle, start, end, cover, hitDistSq);
	// If low cover hides PED_MID (and is not right against the shooter's muzzle),
	// probe +0.35 m and +0.55 m so shots skim right over the cover lip and catch peeks instantly.
	if ((s == SOLID || s == COVER_CAR || s == PROTECTED_CAR) && !vehicle && hitDistSq > sq(1.2f)) {
		static const float probeHeights[] = { 0.35f, 0.55f };
		for (float dz : probeHeights) {
			float rimHitSq = 0.f;
			const Sight rim = RayTrace(p, target, vehicle, start, end + CVector(0.f, 0.f, dz), cover, rimHitSq);
			if (rim == ALLY)
				return ALLY;
			if (rim == CLEAR_LINE) {
				rimOffset = dz;
				return RIM_LINE;
			}
		}
	}
	return s;
}

Sight Evaluate(CPed *p, State &s)
{
	const bool ducking = !!p->bIsDucking;
	const bool targetDucking = !!p->m_pedInObjective->bIsDucking;
	if (!s.cached || s.cachedDucking != ducking || s.cachedTargetDucking != targetDucking || Now() - s.checked >= 200) {
		s.cached = true;
		s.cachedDucking = ducking;
		s.cachedTargetDucking = targetDucking;
		s.checked = Now();
		CEntity *cover = (p->m_attachedTo && CHeli::IsGunshipGunner(p)) ? p->m_attachedTo : nil;
		s.sight = Trace(p, p->GetPosition() + p->GetForward() * 0.35f +
			p->GetUp() * (ducking ? 0.15f : 0.45f), s.rimOffset, s.hitDistSq, cover);
		if (s.sight == CLEAR_LINE || s.sight == RIM_LINE) {
			s.seen = true;
			s.lastSeen = s.checked;
		}
	}
	return s.sight;
}

bool OpenFireLine(CPed *p, State &s)
{
	const Sight sight = Evaluate(p, s);
	return sight == CLEAR_LINE || sight == RIM_LINE ||
		(sight == SOLID && s.seen && s.hitDistSq > sq(2.2f) && Now() < s.suppressUntil);
}

bool CanSuppress(const State &s, CWeaponInfo *info, float distance, Sight sight)
{
	const uint32 now = Now();
	return sight == SOLID && s.seen && s.hitDistSq > sq(2.2f) &&
		now >= s.lastSeen && now - s.lastSeen <= 3000u &&
		distance >= 3.5f && distance <= info->m_fRange;
}

void RecordShotFocus(State &s)
{
	const uint32 now = Now();
	if (!s.focused || now - s.lastShot > 2200) {
		s.focused = true;
		s.firstShot = now;
	}
	s.lastShot = s.touched = now;
}
} // namespace

void CNpcCombatAI::Reset()
{
	for (State &s : slots)
		s = State{};
}

// EmptyPedsAndVehiclePools destroys the live actors during F1 playback.
// Preserve transient ownership of crouch across the pool round-trip.
void CNpcCombatAI::SaveForReplay()
{
	for (int i = 0; i < ARRAY_SIZE(slots); ++i)
		replaySlots[i] = slots[i];
	Reset();
}

void CNpcCombatAI::RestoreAfterReplay()
{
	for (int i = 0; i < ARRAY_SIZE(slots); ++i) {
		slots[i] = replaySlots[i];
		slots[i].cached = false;
		replaySlots[i] = State{};
	}
}

void CNpcCombatAI::Forget(CPed *p)
{
	if (State *s = Find(p))
		s->used = false;
}

void CNpcCombatAI::YieldToScript(CPed *p)
{
	if (p->bDuckAndCover)
		p->LeaveTemporaryCover(0);
	if (State *s = Find(p)) {
		Stand(p, *s);
		s->used = false;
	}
}

void CNpcCombatAI::Update(CPed *p)
{
	if (p->IsPlayer() || CReplay::IsPlayingBack())
		return;
	State *s = Find(p);
	if (!s) {
		if (p->bDuckAndCover)
			p->LeaveTemporaryCover(0);
		return;
	}
	if (p->bDuckAndCover)
		s->touched = Now();
	else {
		s->coverVehicle = -1;
		s->coverPeeked = false;
		s->coverPeekUntil = 0;
	}
	if (!Eligible(p) || !Matches(p, *s) || p->m_pedInObjective->DyingOrDead() ||
	    !p->IsPedInControl() || Now() - s->touched > 5000) {
		p->LeaveTemporaryCover(0);
		Stand(p, *s);
		s->used = false;
		return;
	}
	// Check independently of the attack timer: an obstructed peek may never reach Fire.
	if (p->bDuckAndCover && p->bKindaStayInSamePlace && s->coverVehicle >= 0 &&
	    !p->bIsDucking && !s->coverPeeked && p->GetWeapon()->m_eWeaponState != WEAPONSTATE_RELOADING &&
	    Evaluate(p, *s) == COVER_CAR) {
		if (!s->blockedByCarSince)
			s->blockedByCarSince = Now();
		// Allow the stand-up transition, but don't spend a second peek on the same obstruction.
		if (Now() - s->blockedByCarSince >= 750u) {
			p->LeaveTemporaryCover(6500);
			s->coverVehicle = -1;
			s->blockedByCarSince = s->coverPeekUntil = 0;
			s->cached = false;
			p->bObstacleShowedUpDuringKillObjective = true;
			p->m_attackTimer = s->pauseEnd = Now() + 450;
			return;
		}
	} else {
		s->blockedByCarSince = 0;
	}
	if (s->ownsCrouch) {
		const float distance = (p->m_pedInObjective->GetPosition() - p->GetPosition()).Magnitude();
		const bool reload = p->GetWeapon()->m_eWeaponState == WEAPONSTATE_RELOADING;
		const bool finishedReload = s->reloading && !reload;
		s->reloading = reload;
		const Sight cur = Evaluate(p, *s);
		if (!p->bIsDucking || Fixed(p) || p->bDuckAndCover || !p->bIsStanding || Now() >= p->m_duckTimer ||
		    distance < 5.0f || distance > CWeaponInfo::GetWeaponInfo(s->weapon)->m_fRange ||
		    finishedReload || (cur != CLEAR_LINE && cur != RIM_LINE))
			Stand(p, *s);
	}
}

bool CNpcCombatAI::CanGuardEngage(CPed *p)
{
	return TacticalShooter(p) && !p->bDontFight && p->GetWeapon()->m_nAmmoTotal > 0;
}

bool CNpcCombatAI::UsesCover(CPed *p)
{
	if (!Eligible(p) || !Tier(p) || p->bIsDucking || p->bCrouchWhenShooting ||
	    p->m_nPedState == PED_ATTACK || p->m_nPedState == PED_FIGHT)
		return false;
	if (PedConfig::GetBodyguard(p) && (p->GetPosition() - p->m_leader->GetPosition()).MagnitudeSqr2D() > sq(15.f))
		return false;
	State *s = Find(p);
	// Establish fire first instead of scattering for cover on the very first frame after dismounting.
	return s && Matches(p, *s) && s->focused;
}

// Bridge the 250 ms attack retry without refreshing sight or authorizing a shot.
bool CNpcCombatAI::IsSolidBlocked(CPed *p)
{
	if (!Eligible(p) || p->GetWeapon()->m_eWeaponState == WEAPONSTATE_RELOADING)
		return false;
	State *s = Find(p);
	if (!s || !Matches(p, *s) || !s->cached)
		return false;
	const uint32 now = Now();
	// Do not keep running into a nearby wall between retries.
	return s->sight == SOLID && s->hitDistSq > sq(2.2f) &&
	    now - s->checked <= 500u && now >= s->suppressUntil &&
	    s->cachedDucking == !!p->bIsDucking && s->cachedTargetDucking == !!p->m_pedInObjective->bIsDucking;
}

bool CNpcCombatAI::HasFireLine(CPed *p)
{
	if (!Eligible(p))
		return false;
	State *s = Find(p);
	return s && Matches(p, *s) && OpenFireLine(p, *s);
}

bool CNpcCombatAI::IgnoreCoverObstacleHit(CPed *ped, CEntity *victim, const CVector &source, const CVector &hitPos)
{
	if (!ped || !victim || victim->IsPed() || !Eligible(ped) || (hitPos - source).MagnitudeSqr() < sq(2.2f))
		return false;
	State *s = Find(ped);
	if (!s || !Matches(ped, *s))
		return false;
	if (s->sight != RIM_LINE && Now() >= s->suppressUntil)
		return false;
	const CVector targetPos = (s->vehicle >= 0 && ped->m_pedInObjective->m_pMyVehicle)
		? ped->m_pedInObjective->m_pMyVehicle->GetPosition()
		: ped->m_pedInObjective->GetPosition();
	return (hitPos - targetPos).MagnitudeSqr() <= sq(4.5f);
}

bool CNpcCombatAI::CanFire(CPed *p, const CVector &muzzle)
{
	if (!p->bInVehicle && PedConfig::GetBodyguard(p) && (!CanGuardEngage(p) || !HasCombatTarget(p) ||
	    p->m_pedInObjective->IsPlayer() || p->m_pedInObjective->m_leader == p->m_leader ||
	    p->m_pedInObjective->CharCreatedBy == MISSION_CHAR || p->m_pedInObjective->bInVehicle))
		return false;
	if (!TacticalShooter(p))
		return true;
	CEntity *aim = p->m_pPointGunAt;
	State *s = nil;
	if (HasCombatTarget(p)) {
		CPed *t = p->m_pedInObjective;
		CEntity *expected = t->InVehicle() ? (CEntity*)t->m_pMyVehicle : (CEntity*)t;
		if (aim != expected || t->DyingOrDead() || !t->HasPedNode(PED_MID))
			return false;
		s = Find(p);
		if (s && !Matches(p, *s))
			s = nil;
	} else if (!aim) {
		aim = p->m_pSeekTarget;
		if (!aim)
			return !p->bStopAndShoot && !p->bKindaStayInSamePlace && !p->m_leader;
	}
	if (p->bDuckAndCover && (!s || !IsCoverVehicleStillValid(p)))
		return false;
	if (s) {
		if (Now() - s->checked >= 100)
			s->cached = false;
		if (!OpenFireLine(p, *s))
			return false;
		if (s->coverVehicle < 0)
			return true;
	}

	// Direct attacks and slot exhaustion still need safety, not a new movement objective.
	CVector end = aim->GetPosition();
	if (aim->IsPed()) {
		CPed *ped = (CPed*)aim;
		if (!ped->HasPedNode(PED_MID))
			return false;
		ped->m_pedIK.GetComponentPosition(end, PED_MID);
		if (s && s->sight == RIM_LINE)
			end.z += s->rimOffset;
	}
	float distanceSq;
	CEntity *attachment = p->m_attachedTo && CHeli::IsGunshipGunner(p) ? p->m_attachedTo : nil;
	const Sight sight = RayTrace(p, aim, nil, muzzle, end, attachment, distanceSq);
	// A direct attack has no sight history. Only an already approved suppression may hit a wall.
	return sight == CLEAR_LINE || (s && s->sight == SOLID && sight == SOLID && distanceSq > sq(2.2f));
}

bool CNpcCombatAI::PrepareAttack(CPed *p, CWeaponInfo *info, float distance, bool restricted)
{
	if (!Eligible(p))
		return true;
	if (p->GetWeapon()->m_eWeaponState == WEAPONSTATE_RELOADING) {
		const uint32 now = Now();
		const uint32 readyAt = p->GetWeapon()->m_nTimer;
		p->m_attackTimer = readyAt > now ? readyAt : now;
		if (State *s = Find(p)) {
			s->pendingShotEnd = 0;
			s->pauseEnd = p->m_attackTimer;
		}
		return false;
	}
	State *s = Acquire(p);
	if (!s)
		return true;
	s->pendingShotEnd = 0;
	const Sight sight = Evaluate(p, *s);
	if (sight != CLEAR_LINE && sight != RIM_LINE) {
		Stand(p, *s);
		const bool suppress = CanSuppress(*s, info, distance, sight) && !(p->bDuckAndCover && p->bIsDucking);
		if (p->bDuckAndCover && p->bKindaStayInSamePlace && !p->bIsDucking && sight == SOLID) {
			if (suppress) {
				s->suppressUntil = Now() + 1000u;
				return true;
			}
			// Leave immediately if blocked by a close wall; hold up to 4.5 s on distant cover loss.
			if (s->hitDistSq <= sq(2.2f) || !s->seen || Now() < s->lastSeen || Now() - s->lastSeen > 4500u) {
				p->LeaveTemporaryCover(6500);
				s->coverPeeked = false;
				s->coverPeekUntil = 0;
				s->coverVehicle = -1;
				p->bObstacleShowedUpDuringKillObjective = true;
				p->m_attackTimer = Now() + 450;
				s->pauseEnd = p->m_attackTimer;
				return false;
			}
		}
		if (suppress) {
			s->suppressUntil = Now() + 1000u;
			return true;
		}
		const bool immobile = restricted || Fixed(p) || p->bDuckAndCover;
		uint32 nextTry = Now() + (immobile ? 250 : CGeneral::GetRandomNumberInRange(300, sight == ALLY ? 450 : 600));
		// Be ready the moment the cover duck ends.
		if (p->bDuckAndCover && p->bKindaStayInSamePlace && p->bIsDucking && p->m_duckTimer > Now())
			nextTry = Min(nextTry, p->m_duckTimer);
		p->m_attackTimer = nextTry;
		s->pauseEnd = p->m_attackTimer;
		if (immobile) {
			p->SetLookFlag(p->m_pedInObjective, false);
			if (!p->m_attachedTo)
				p->TurnBody();
			p->bIsPointingGunAt = true;
		} else if (sight == SOLID) {
			p->bObstacleShowedUpDuringKillObjective = true;
		}
		return false;
	}

	if (!restricted && !Fixed(p) && !p->bDuckAndCover && !p->bIsDucking && !p->bCrouchWhenShooting &&
	    p->bIsStanding && p->IsPedInControl() && !p->m_pCurrentPhysSurface && Now() > p->m_duckTimer &&
	    distance >= 6.5f && distance <= info->m_fRange * 0.85f && Now() >= s->nextDuck &&
	    p->GetWeapon()->m_eWeaponState != WEAPONSTATE_RELOADING &&
	    CGeneral::GetRandomNumberInRange(0, 100) < profiles[Tier(p)].crouch && CrouchAnimReady(info)) {
		float lowRim = 0.f, lowDistSq = 0.f;
		const Sight low = Trace(p, p->GetPosition() + p->GetForward() * 0.35f + p->GetUp() * 0.15f, lowRim, lowDistSq);
		if (low == CLEAR_LINE || low == RIM_LINE) {
			p->bCrouchWhenShooting = true;
			p->SetDuck(CGeneral::GetRandomNumberInRange(2500, 4500), false);
			s->ownsCrouch = p->bIsDucking;
			if (s->ownsCrouch) {
				s->cached = true;
				s->cachedDucking = true;
				s->cachedTargetDucking = !!p->m_pedInObjective->bIsDucking;
				s->checked = Now();
				s->sight = low;
				s->rimOffset = lowRim;
				s->hitDistSq = lowDistSq;
			} else {
				p->bCrouchWhenShooting = false;
			}
		}
	}
	return true;
}

bool CNpcCombatAI::ScheduleBurst(CPed *p, bool close)
{
	State *s = Find(p);
	if (!s || !Matches(p, *s) || p->m_nPedState != PED_ATTACK || !Eligible(p))
		return false;
	if (p->GetWeapon()->m_eWeaponState == WEAPONSTATE_RELOADING) {
		const uint32 now = Now();
		const uint32 readyAt = p->GetWeapon()->m_nTimer;
		p->m_shootTimer = now;
		p->m_attackTimer = readyAt > now ? readyAt : now;
		s->pendingShotEnd = 0;
		s->pauseEnd = p->m_attackTimer;
		return true;
	}
	const Timing &t = *Window(s->weapon);
	const bool solidSuppress = s->sight == SOLID;
	const int duration = solidSuppress
		? CGeneral::GetRandomNumberInRange(t.minFire, Min(t.maxFire, t.minFire + 250))
		: CGeneral::GetRandomNumberInRange(t.minFire, t.maxFire);
	const int pause = solidSuppress
		? CGeneral::GetRandomNumberInRange(t.minPause + 250, t.maxPause + 400)
		: (close ? CGeneral::GetRandomNumberInRange(t.minClose, t.maxClose) :
			CGeneral::GetRandomNumberInRange(t.minPause, t.maxPause));
	const int shootMs = Clamp(int(duration / profiles[Tier(p)].discipline), t.minFire, t.maxFire);
	const uint32 oldShoot = p->m_shootTimer, oldAttack = p->m_attackTimer;
	p->SetShootTimer(shootMs);
	p->SetAttackTimer(pause);
	s->pendingShotEnd = p->m_shootTimer != oldShoot && p->m_attackTimer != oldAttack ? p->m_shootTimer : 0;
	s->pauseEnd = p->m_attackTimer;
	if (s->sight == RIM_LINE || solidSuppress)
		s->suppressUntil = Now() + shootMs + 150u;
	return true;
}

void CNpcCombatAI::ShotResult(CPed *p, bool fired)
{
	if (!Eligible(p))
		return;
	State *s = Find(p);
	if (!s || !Matches(p, *s))
		return;
	const bool firstAttempt = s->pendingShotEnd && s->pendingShotEnd == p->m_shootTimer;
	s->pendingShotEnd = 0;
	if (!fired) {
		// Never shorten a real burst, a reload or an unrelated script timer.
		if (firstAttempt && s->pauseEnd == p->m_attackTimer && s->pauseEnd > Now() &&
		    p->GetWeapon()->m_eWeaponState != WEAPONSTATE_RELOADING) {
			p->m_shootTimer = Now();
			p->m_attackTimer = s->pauseEnd = Now() + 100;
		}
		return;
	}
	RecordShotFocus(*s);
	if (p->bDuckAndCover && p->bKindaStayInSamePlace && !p->bIsDucking) {
		s->coverPeeked = true;
		s->coverPeekUntil = 0;
	}
}

bool CNpcCombatAI::ShouldReDuckInCover(CPed *p)
{
	if (!Eligible(p))
		return true;
	State *s = Acquire(p);
	if (!s)
		return true;
	if (s->coverPeeked) {            // fired one burst while standing: duck again
		s->coverPeeked = false;
		s->coverPeekUntil = 0;
		return true;
	}
	if (s->coverPeekUntil == 0) {    // just stood up: open a 0.9 s peek window
		s->coverPeekUntil = Now() + 900;
		s->cached = false;
		p->m_attackTimer = Now();
		return false;
	}
	if (Now() < s->coverPeekUntil)
		return false;
	s->coverPeekUntil = 0;
	return true;
}

void CNpcCombatAI::RegisterCoverVehicle(CPed *p, CVehicle *veh)
{
	if (!Eligible(p))
		return;
	if (State *s = Acquire(p)) {
		s->coverVehicle = veh ? CPools::GetVehicleRef(veh) : -1;
		s->blockedByCarSince = 0;
		s->cached = false;
		s->coverPeeked = false;
		s->coverPeekUntil = 0;
	}
}

bool CNpcCombatAI::IsCoverVehicleStillValid(CPed *p)
{
	State *s = Find(p);
	if (!s || !Matches(p, *s))
		return false;
	if (s->coverVehicle < 0)
		return true;
	CVehicle *veh = CPools::GetVehicle(s->coverVehicle);
	return veh && veh->IsCar() && veh->m_vecMoveSpeed.MagnitudeSqr() <= sq(0.02f) &&
		veh->m_fHealth > 350.0f && !veh->m_pCarFire && veh->GetStatus() != STATUS_WRECKED &&
		(!p->bKindaStayInSamePlace || (veh->GetPosition() - p->GetPosition()).MagnitudeSqr2D() <= sq(4.0f));
}

bool CNpcCombatAI::IsProtectedHit(CPed *p, CEntity *hit)
{
	if (!hit)
		return false;
	if (hit != p && PedConfig::GetBodyguard(p) && (hit == p->m_leader ||
	    (hit->IsPed() && static_cast<CPed *>(hit)->m_leader == p->m_leader) ||
	    (p->m_leader->InVehicle() && hit == p->m_leader->m_pMyVehicle)))
		return true;
	if (hit->IsPed())
		return hit != p->m_pPointGunAt && TacticalShooter(p) && Friendly(p, (CPed*)hit);
	if (!p->bDuckAndCover || !hit->IsVehicle())
		return false;
	State *s = Find(p);
	return s && s->coverVehicle >= 0 && CPools::GetVehicle(s->coverVehicle) == hit;
}

bool CNpcCombatAI::HoldPause(CPed *p, float distance, bool restricted)
{
	if (!Eligible(p))
		return false;
	State *s = Find(p);
	if (!s || !Matches(p, *s) || s->vehicle >= 0)
		return false;
	if (Now() >= s->pauseEnd || p->bDuckAndCover)
		return false;
	const float stopDist = (p->m_nPedType == PEDTYPE_COP && p->GetWeapon()->m_eWeaponType > WEAPONTYPE_COLT45) ? 6.0f : 2.0f;
	if (!Fixed(p) && !restricted && p->bObstacleShowedUpDuringKillObjective && distance > stopDist)
		return false;
	p->SetMoveState(PEDMOVE_STILL);
	p->bIsPointingGunAt = true;
	return true;
}

bool CNpcCombatAI::ApplySpread(CPed *p, const CVector &source, CVector &end, int accuracyLoss)
{
	if (!Eligible(p))
		return false;
	State *s = Find(p);
	if (!s || !Matches(p, *s))
		return false;
	CPed *t = p->m_pedInObjective;
	CEntity *actual = s->vehicle >= 0 ? (CEntity*)t->m_pMyVehicle : (CEntity*)t;
	if (p->m_pPointGunAt != actual)
		return false;
	CVector axis = end - source;
	const float range = axis.Magnitude();
	if (range < 0.01f)
		return false;
	if (s->sight == RIM_LINE && s->vehicle < 0 && s->rimOffset > 0.f &&
	    s->cachedTargetDucking == !!t->bIsDucking) {
		// Aim right across the verified clear cover rim so bursts skim the edge and punish peeks.
		CVector rim;
		t->m_pedIK.GetComponentPosition(rim, PED_MID);
		rim.z += s->rimOffset;
		const CVector rimDir = rim - source;
		if (rimDir.MagnitudeSqr() > 0.0001f)
			axis = rimDir;
	}
	axis.Normalise();
	if (accuracyLoss <= 0) {
		end = source + axis * range;
		return true;
	}
	const uint32 elapsed = s->focused && Now() - s->lastShot <= 2200 ? Now() - s->firstShot : 0;
	float scale = 1.65f - 0.65f * Min(1.f, float(elapsed) / profiles[Tier(p)].focusMs);
	if (s->sight == SOLID)
		scale *= 1.15f;
	if (t->IsPlayer()) {
		scale *= 1.f + 0.55f * Min(1.f, actual == t ? t->m_vecMoveSpeed.Magnitude() / 0.28f :
			t->m_pMyVehicle->m_vecMoveSpeed.Magnitude() / 0.28f);
		if (t->bIsDucking && s->sight != RIM_LINE)
			scale *= 1.15f;
	}
	if (p->bIsDucking && p->bCrouchWhenShooting)
		scale *= 0.8f;
	const float angle = DEGTORAD(Min(40.f, 0.14f * accuracyLoss * scale));
	CVector right = CrossProduct(axis, Abs(axis.z) < 0.99f ? CVector(0.f, 0.f, 1.f) : CVector(0.f, 1.f, 0.f));
	right.Normalise();
	const float phase = CGeneral::GetRandomNumberInRange(0.f, TWOPI);
	const float radius = Tan(angle) * Sqrt(CGeneral::GetRandomNumberInRange(0.f, 1.f));
	const float vertFlatten = s->sight == RIM_LINE ? 0.50f : 0.65f;
	axis += (right * Cos(phase) + CrossProduct(right, axis) * (Sin(phase) * vertFlatten)) * radius;
	axis.Normalise();
	end = source + axis * range;
	return true;
}

void CNpcCombatAI::AdjustShotgunTarget(CPed *p, CVector &targetPos)
{
	if (!Eligible(p))
		return;
	State *s = Find(p);
	if (!s || !Matches(p, *s) || p->m_pPointGunAt != p->m_pedInObjective)
		return;
	if (s->sight == RIM_LINE && s->vehicle < 0 && s->rimOffset > 0.f &&
	    s->cachedTargetDucking == !!p->m_pedInObjective->bIsDucking)
		targetPos.z += s->rimOffset;
}
#endif

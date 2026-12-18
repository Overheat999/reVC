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
	if (PedConfig::IsEventMercenary(p))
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

enum Sight { CLEAR_LINE, RIM_LINE, SOLID, ALLY };

struct State {
	bool used, ownsCrouch, cached, cachedDucking, cachedTargetDucking, focused, reloading, coverPeeked, seen;
	int32 owner, target, vehicle;
	int32 coverVehicle = -1;
	eWeaponType weapon;
	uint32 touched, checked, firstShot, lastShot, lastSeen, suppressUntil, nextDuck, pauseEnd, coverPeekUntil;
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

bool Eligible(CPed *p)
{
	return !p->IsPlayer() && !p->bInVehicle && !p->DyingOrDead() && p->m_pedInObjective &&
		(p->m_objective == OBJECTIVE_KILL_CHAR_ON_FOOT || p->m_objective == OBJECTIVE_KILL_CHAR_ANY_MEANS) &&
		Window(p->GetWeapon()->m_eWeaponType) && !CReplay::IsPlayingBack() && !CCutsceneMgr::IsRunning();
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
	int32 keepCover = -1;
	if (slot) {
		Stand(p, *slot);
		if (p->bDuckAndCover && p->m_pedInObjective && slot->target == CPools::GetPedRef(p->m_pedInObjective))
			keepCover = slot->coverVehicle;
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
	slot->coverVehicle = keepCover;
	slot->touched = Now();
	return slot;
}

bool Friendly(CPed *p, CPed *other)
{
	if (other == p || other == p->m_pedInObjective || other->DyingOrDead() ||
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

Sight RayTrace(CPed *p, CPed *target, CVehicle *vehicle, const CVector &start, const CVector &end,
	CEntity *cover, float &hitDistSq)
{
	hitDistSq = 0.f;
	CColPoint point;
	CEntity *hit = nil;
	CEntity *previous = CWorld::pIgnoreEntity;
	CWorld::pIgnoreEntity = p;
	bool blocked = CWorld::ProcessLineOfSight(start, end, point, hit, true, true, true, true, true, true, false, true);
	if (blocked && cover && hit == cover) {
		// A cover holder peeks over its own car: continue the ray behind it.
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
				blocked = CWorld::ProcessLineOfSight(resume, end, point, hit, true, true, true, true, true, true, false, true);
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
	if (!blocked || !hit || hit == target || hit == vehicle)
		return CLEAR_LINE;
	if (!hit->IsPed()) {
		hitDistSq = (point.point - start).MagnitudeSqr();
		return SOLID;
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
	if (s == SOLID && !vehicle && hitDistSq > sq(1.2f)) {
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
		if (!cover && !ducking && p->bDuckAndCover && p->bKindaStayInSamePlace && s.coverVehicle >= 0)
			cover = CPools::GetVehicle(s.coverVehicle);
		s.sight = Trace(p, p->GetPosition() + p->GetForward() * 0.35f +
			p->GetUp() * (ducking ? 0.15f : 0.45f), s.rimOffset, s.hitDistSq, cover);
		if (s.sight == CLEAR_LINE || s.sight == RIM_LINE) {
			s.seen = true;
			s.lastSeen = s.checked;
		}
	}
	return s.sight;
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
	if (!s)
		return;
	if (p->bDuckAndCover)
		s->touched = Now();
	else if (s->coverVehicle >= 0) {
		s->coverVehicle = -1;
		s->coverPeeked = false;
		s->coverPeekUntil = 0;
	}
	if (!Eligible(p) || !Matches(p, *s) || p->m_pedInObjective->DyingOrDead() ||
	    !p->IsPedInControl() || Now() - s->touched > 5000) {
		Stand(p, *s);
		s->used = false;
		return;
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

bool CNpcCombatAI::UsesCover(CPed *p)
{
	if (!Eligible(p) || !Tier(p) || p->bIsDucking || p->bCrouchWhenShooting ||
	    p->m_nPedState == PED_ATTACK || p->m_nPedState == PED_FIGHT)
		return false;
	State *s = Find(p);
	// Establish fire first instead of scattering for cover on the very first frame after dismounting.
	return s && s->focused;
}

bool CNpcCombatAI::HasFireLine(CPed *p)
{
	if (!Eligible(p))
		return false;
	State *s = Find(p);
	if (!s || !Matches(p, *s))
		return false;
	const Sight sight = Evaluate(p, *s);
	return sight == CLEAR_LINE || sight == RIM_LINE ||
		(s->seen && s->hitDistSq > sq(2.2f) && Now() < s->suppressUntil);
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

bool CNpcCombatAI::CanFire(CPed *p)
{
	if (!Eligible(p))
		return true;
	CPed *t = p->m_pedInObjective;
	CEntity *target = t->bInVehicle && t->m_pMyVehicle ? (CEntity*)t->m_pMyVehicle : (CEntity*)t;
	if (p->m_pPointGunAt && p->m_pPointGunAt != target)
		return true;
	State *s = Find(p);
	if (!s || !Matches(p, *s)) {
		// No slot (pool full or just switched): vanilla walls are allowed, friendly fire is not.
		float unusedRim, unusedDistSq;
		CEntity *attachCover = (p->m_attachedTo && CHeli::IsGunshipGunner(p)) ? p->m_attachedTo : nil;
		return Trace(p, p->GetPosition() + p->GetForward() * 0.35f +
			p->GetUp() * (p->bIsDucking ? 0.15f : 0.45f), unusedRim, unusedDistSq, attachCover) != ALLY;
	}
	if (Now() - s->checked >= 100)   // firing uses a fresher result than movement decisions
		s->cached = false;
	const Sight sight = Evaluate(p, *s);
	if (sight == CLEAR_LINE || sight == RIM_LINE)
		return true;
	if (sight == ALLY)
		return false;
	return s->seen && s->hitDistSq > sq(2.2f) && Now() < s->suppressUntil;
}

bool CNpcCombatAI::PrepareAttack(CPed *p, CWeaponInfo *info, float distance, bool restricted)
{
	if (!Eligible(p))
		return true;
	if (p->GetWeapon()->m_eWeaponState == WEAPONSTATE_RELOADING) {
		const uint32 now = Now();
		const uint32 readyAt = p->GetWeapon()->m_nTimer;
		p->m_attackTimer = readyAt > now ? readyAt : now;
		if (State *s = Find(p))
			s->pauseEnd = p->m_attackTimer;
		return false;
	}
	State *s = Acquire(p);
	if (!s)
		return true;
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
	p->SetShootTimer(shootMs);
	p->SetAttackTimer(pause);
	s->pauseEnd = p->m_attackTimer;
	if (s->sight == RIM_LINE || solidSuppress)
		s->suppressUntil = Now() + shootMs + 150u;
	if (p->bDuckAndCover && p->bKindaStayInSamePlace && !p->bIsDucking) {
		s->coverPeeked = true;
		s->coverPeekUntil = 0;
	}
	return true;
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
		s->coverPeeked = false;
		s->coverPeekUntil = 0;
	}
}

bool CNpcCombatAI::IsCoverVehicleStillValid(CPed *p)
{
	State *s = Find(p);
	if (!s || s->coverVehicle < 0)
		return true;
	CVehicle *veh = CPools::GetVehicle(s->coverVehicle);
	if (!veh || !veh->IsCar() || veh->m_vecMoveSpeed.MagnitudeSqr() > sq(0.02f) ||
	    veh->m_fHealth <= 350.0f || veh->m_pCarFire || veh->GetStatus() == STATUS_WRECKED ||
	    (veh->GetPosition() - p->GetPosition()).MagnitudeSqr2D() > sq(4.0f)) {
		s->coverVehicle = -1;
		return false;
	}
	return true;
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
	RecordShotFocus(*s);
	if (accuracyLoss <= 0) {
		end = source + axis * range;
		return true;
	}
	float scale = 1.65f - 0.65f * Min(1.f, float(Now() - s->firstShot) / profiles[Tier(p)].focusMs);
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
	RecordShotFocus(*s);
	if (s->sight == RIM_LINE && s->vehicle < 0 && s->rimOffset > 0.f &&
	    s->cachedTargetDucking == !!p->m_pedInObjective->bIsDucking)
		targetPos.z += s->rimOffset;
}
#endif

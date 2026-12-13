#include "common.h"
#include "NpcCombatAI.h"

#ifdef TACTICAL_NPC_COMBAT
#include "CopPed.h"
#include "CutsceneMgr.h"
#include "General.h"
#include "PedPlacement.h"
#include "Pools.h"
#include "Replay.h"
#include "Vehicle.h"
#include "WaterLevel.h"
#include "World.h"

namespace {
struct Profile {
	int crouch, step;
	float focusMs, discipline;
};
const Profile profiles[] = {
	{10, 20, 1400.f, 0.85f}, {28, 42, 1050.f, 1.f},
	{35, 45, 1000.f, 1.f}, {50, 60, 750.f, 1.15f}
};

int Tier(CPed *p)
{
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
		{320,720,650,1250,250,550}, {300,650,750,1400,350,700},
		{380,820,700,1350,250,550}, {420,900,850,1600,320,650},
		{850,1700,1100,1900,500,950}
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

enum Sight { CLEAR_LINE, SOLID, ALLY };
struct State {
	bool used, ownsCrouch, cached, focused, canStep, stepping, wasRunning, reloading;
	int32 owner, target, vehicle;
	eWeaponType weapon;
	uint32 touched, checked, firstShot, lastShot, nextDuck, nextStep, stepEnd, pauseEnd;
	Sight sight;
	float preferredSide;
	CVector destination = CVector(0.f, 0.f, 0.f);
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

bool OurSeek(CPed *p, State &s)
{
	return p->m_nPedState == PED_SEEK_POS && !p->bDuckAndCover &&
		(p->m_vecSeekPos - s.destination).MagnitudeSqr() < 0.001f;
}

void EndStep(CPed *p, State &s)
{
	if (!s.stepping)
		return;
	s.stepping = false;
	if (OurSeek(p, s) && p->IsPedInControl()) {
		p->bIsRunning = s.wasRunning;
		p->ClearSeek();
	}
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
		Stand(p, *slot);
		EndStep(p, *slot);
	} else {
		for (State &s : slots) {
			if (!s.used || (!s.ownsCrouch && !s.stepping && Now() - s.touched > 5000)) {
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
	if (other == p->m_pedInObjective || other->DyingOrDead() ||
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

Sight Trace(CPed *p, CVector start, float &side)
{
	CPed *target = p->m_pedInObjective;
	CVehicle *vehicle = target->bInVehicle ? target->m_pMyVehicle : nil;
	CVector end;
	if (vehicle)
		end = vehicle->GetPosition();
	else
		target->m_pedIK.GetComponentPosition(end, PED_MID);
	CColPoint point;
	CEntity *hit = nil;
	CEntity *previous = CWorld::pIgnoreEntity;
	CWorld::pIgnoreEntity = p;
	bool blocked = CWorld::ProcessLineOfSight(start, end, point, hit, true, true, true, true, true, true, false, true);
	CWorld::pIgnoreEntity = previous;
	if (!blocked || !hit || hit == target || hit == vehicle)
		return CLEAR_LINE;
	if (!hit->IsPed())
		return SOLID;
	if (!Friendly(p, (CPed*)hit))
		return CLEAR_LINE;
	side = CrossProduct(end - start, hit->GetPosition() - start).z > 0.f ? -1.f : 1.f;
	return ALLY;
}

Sight Evaluate(CPed *p, State &s)
{
	if (!s.cached || Now() - s.checked >= 200) {
		s.cached = true;
		s.checked = Now();
		s.sight = Trace(p, p->GetPosition() + p->GetForward() * 0.35f +
			p->GetUp() * (p->bIsDucking ? 0.15f : 0.45f), s.preferredSide);
	}
	return s.sight;
}

bool Ground(CVector &point, float z)
{
	float water;
	if (!CPedPlacement::FindZCoorForPed(&point) || Abs(point.z - z) > 0.55f)
		return false;
	return !CWaterLevel::GetWaterLevel(point, &water, false) || point.z - FEET_OFFSET >= water + 0.05f;
}

bool Step(CPed *p, State &s, float distance, Sight reason)
{
	const float range = CWeaponInfo::GetWeaponInfo(s.weapon)->m_fRange;
	if (Fixed(p) || !p->IsPedInControl() || !p->bIsStanding || p->bDuckAndCover || p->bIsDucking ||
	    p->bCrouchWhenShooting || p->m_nPedState == PED_ATTACK || p->m_nPedState == PED_FIGHT ||
	    p->m_nPedState == PED_FOLLOW_PATH || p->m_pCurrentPhysSurface || s.vehicle >= 0 ||
	    distance < 5.5f || distance > Min(26.f, range * 0.8f) || Now() < s.nextStep)
		return false;
	s.nextStep = Now() + 2800;
	if (reason == CLEAR_LINE && CGeneral::GetRandomNumberInRange(0, 100) >= profiles[Tier(p)].step)
		return false;
	CVector origin = p->GetPosition();
	CVector fwd = p->m_pedInObjective->GetPosition() - origin;
	fwd.z = 0.f;
	if (fwd.MagnitudeSqr() < 0.01f)
		return false;
	fwd.Normalise();
	float sign = reason == ALLY ? s.preferredSide : (CGeneral::GetRandomTrueFalse() ? 1.f : -1.f);
	float length = reason == ALLY ? CGeneral::GetRandomNumberInRange(1.4f, 2.f) :
		CGeneral::GetRandomNumberInRange(1.8f, reason == SOLID ? 2.8f : 2.6f);
	const CVector up(0.f, 0.f, 0.45f);
	for (int i = 0; i < 2; ++i, sign = -sign) {
		CVector dest = origin + CVector(-fwd.y, fwd.x, 0.f) * (sign * length);
		dest += fwd * (distance < 7.f ? -0.4f : distance > 18.f ? 0.4f : 0.f);
		CVector mid = (origin + dest) * 0.5f;
		float unused;
		if (!Ground(dest, origin.z) || !Ground(mid, origin.z) || Abs(dest.z - mid.z) > 0.55f ||
		    !CPedPlacement::IsPositionClearForPed(dest) ||
		    !CWorld::GetIsLineOfSightClear(origin + up, dest + up, true, true, false, true, true, false) ||
		    !CWorld::GetIsLineOfSightClear(origin - up, dest - up, true, true, false, true, true, false) ||
		    Trace(p, dest + up, unused) != CLEAR_LINE)
			continue;
		p->SetSeek(dest, 0.75f);
		s.destination = dest;
		if (!OurSeek(p, s))
			return false;
		s.wasRunning = p->bIsRunning;
		p->bIsRunning = Tier(p) >= 2 || reason != CLEAR_LINE;
		s.stepping = true;
		s.stepEnd = Now() + 1400;
		s.cached = false;
		return true;
	}
	return false;
}
} // namespace

void CNpcCombatAI::Reset()
{
	for (State &s : slots)
		s = State{};
}

// EmptyPedsAndVehiclePools destroys the live actors during F1 playback.
// Preserve transient ownership of crouch and seek across the pool round-trip.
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
		EndStep(p, *s);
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
	if (!Eligible(p) || !Matches(p, *s) || p->m_pedInObjective->DyingOrDead() ||
	    !p->IsPedInControl() || Now() - s->touched > 5000) {
		Stand(p, *s);
		EndStep(p, *s);
		s->used = false;
		return;
	}
	if (s->stepping && (!OurSeek(p, *s) || Fixed(p) || !p->bIsStanding || p->m_pCurrentPhysSurface ||
	    Now() >= s->stepEnd ||
	    (p->GetPosition() - s->destination).MagnitudeSqr2D() <= sq(0.75f)))
		EndStep(p, *s);
	if (s->ownsCrouch) {
		float distance = (p->m_pedInObjective->GetPosition() - p->GetPosition()).Magnitude();
		const bool reload = p->GetWeapon()->m_eWeaponState == WEAPONSTATE_RELOADING;
		const bool finishedReload = s->reloading && !reload;
		s->reloading = reload;
		if (!p->bIsDucking || Fixed(p) || p->bDuckAndCover || !p->bIsStanding || Now() >= p->m_duckTimer ||
		    distance < 5.5f || distance > CWeaponInfo::GetWeaponInfo(s->weapon)->m_fRange ||
		    finishedReload || Evaluate(p, *s) != CLEAR_LINE)
			Stand(p, *s);
	}
}

bool CNpcCombatAI::UsesCover(CPed *p)
{
	if (!Eligible(p) || !Tier(p) || p->bIsDucking || p->bCrouchWhenShooting ||
	    p->m_nPedState == PED_ATTACK || p->m_nPedState == PED_FIGHT)
		return false;
	State *s = Find(p);
	return !s || !s->stepping;
}

bool CNpcCombatAI::CanFire(CPed *p)
{
	if (!Eligible(p))
		return true;
	State *s = Find(p);
	if (!s || !Matches(p, *s))
		return true;
	CEntity *target = s->vehicle >= 0 ? (CEntity*)p->m_pedInObjective->m_pMyVehicle : (CEntity*)p->m_pedInObjective;
	return (p->m_pPointGunAt && p->m_pPointGunAt != target) || Evaluate(p, *s) == CLEAR_LINE;
}

bool CNpcCombatAI::PrepareAttack(CPed *p, CWeaponInfo *info, float distance, bool restricted)
{
	if (!Eligible(p))
		return true;
	State *s = Acquire(p);
	if (!s)
		return true;
	if (s->stepping && !restricted && !Fixed(p) && distance >= 5.5f && Now() < s->stepEnd)
		return false;
	EndStep(p, *s);
	Sight sight = Evaluate(p, *s);
	s->canStep = false;
	if (sight != CLEAR_LINE) {
		Stand(p, *s);
		const bool immobile = restricted || Fixed(p) || p->bDuckAndCover;
		p->m_attackTimer = Now() + (immobile ? 250 : CGeneral::GetRandomNumberInRange(250, sight == ALLY ? 400 : 450));
		s->pauseEnd = p->m_attackTimer;
		if (immobile) {
			p->SetLookFlag(p->m_pedInObjective, false);
			if (!p->m_attachedTo)
				p->TurnBody();
			p->bIsPointingGunAt = true;
		} else if (!Step(p, *s, distance, sight) && sight == SOLID) {
			p->bObstacleShowedUpDuringKillObjective = true;
		}
		return false;
	}

	if (!restricted && !Fixed(p) && !p->bDuckAndCover && !p->bIsDucking && !p->bCrouchWhenShooting &&
	    p->bIsStanding && p->IsPedInControl() && !p->m_pCurrentPhysSurface && Now() > p->m_duckTimer &&
	    distance >= 7.f && distance <= info->m_fRange * 0.85f && Now() >= s->nextDuck &&
	    p->GetWeapon()->m_eWeaponState != WEAPONSTATE_RELOADING &&
	    CGeneral::GetRandomNumberInRange(0, 100) < profiles[Tier(p)].crouch && CrouchAnimReady(info)) {
		float unused;
		if (Trace(p, p->GetPosition() + p->GetForward() * 0.35f + p->GetUp() * 0.15f, unused) == CLEAR_LINE) {
			p->bCrouchWhenShooting = true;
			p->SetDuck(CGeneral::GetRandomNumberInRange(2200, 4200), false);
			s->ownsCrouch = p->bIsDucking;
			if (!s->ownsCrouch)
				p->bCrouchWhenShooting = false;
		}
	}
	return true;
}

bool CNpcCombatAI::ScheduleBurst(CPed *p, bool close)
{
	State *s = Find(p);
	if (!s || !Matches(p, *s) || p->m_nPedState != PED_ATTACK || !Eligible(p))
		return false;
	const Timing &t = *Window(s->weapon);
	const int duration = CGeneral::GetRandomNumberInRange(t.minFire, t.maxFire);
	const int pause = close ? CGeneral::GetRandomNumberInRange(t.minClose, t.maxClose) :
		CGeneral::GetRandomNumberInRange(t.minPause, t.maxPause);
	p->SetShootTimer(Clamp(int(duration / profiles[Tier(p)].discipline), t.minFire, t.maxFire));
	p->SetAttackTimer(pause);
	s->pauseEnd = p->m_attackTimer;
	s->canStep = true;
	return true;
}

bool CNpcCombatAI::HoldPause(CPed *p, float distance, bool restricted)
{
	if (!Eligible(p))
		return false;
	State *s = Find(p);
	if (!s || !Matches(p, *s) || s->vehicle >= 0)
		return false;
	if (s->stepping && !restricted && !Fixed(p))
		return true;
	if (Now() >= s->pauseEnd || p->bDuckAndCover)
		return false;
	if (s->canStep && Now() >= p->m_shootTimer && !restricted && !Fixed(p) &&
	    p->GetWeapon()->m_eWeaponState != WEAPONSTATE_RELOADING) {
		s->canStep = false;
		if (Step(p, *s, distance, CLEAR_LINE))
			return true;
	}
	// The vanilla close-range idle branch otherwise resets m_attackTimer each frame.
	if (!Fixed(p) && !restricted && p->bObstacleShowedUpDuringKillObjective)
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
	float range = axis.Magnitude();
	if (range < 0.01f)
		return false;
	axis *= 1.f / range;
	if (!s->focused || Now() - s->lastShot > 2200) {
		s->focused = true;
		s->firstShot = Now();
	}
	s->lastShot = s->touched = Now();
	float scale = 1.65f - 0.65f * Min(1.f, float(Now() - s->firstShot) / profiles[Tier(p)].focusMs);
	if (t->IsPlayer()) {
		scale *= 1.f + 0.55f * Min(1.f, actual == t ? t->m_vecMoveSpeed.Magnitude() / 0.28f :
			t->m_pMyVehicle->m_vecMoveSpeed.Magnitude() / 0.28f);
		if (t->bIsDucking)
			scale *= 1.15f;
	}
	if (p->bIsDucking && p->bCrouchWhenShooting)
		scale *= 0.8f;
	const float angle = DEGTORAD(Min(40.f, 0.14f * accuracyLoss * scale));
	CVector right = CrossProduct(axis, Abs(axis.z) < 0.99f ? CVector(0.f,0.f,1.f) : CVector(0.f,1.f,0.f));
	right.Normalise();
	const float phase = CGeneral::GetRandomNumberInRange(0.f, TWOPI);
	const float radius = Tan(angle) * Sqrt(CGeneral::GetRandomNumberInRange(0.f, 1.f));
	axis += (right * Cos(phase) + CrossProduct(right, axis) * (Sin(phase) * 0.65f)) * radius;
	axis.Normalise();
	end = source + axis * range;
	return true;
}
#endif

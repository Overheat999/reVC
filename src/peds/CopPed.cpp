#include "common.h"

#include "World.h"
#include "PlayerPed.h"
#include "CopPed.h"
#include "PedConfig.h"
#include "Wanted.h"
#include "DMAudio.h"
#include "ModelIndices.h"
#include "Vehicle.h"
#include "GroundVehicleMgr.h"
#include "RpAnimBlend.h"
#include "AnimBlendAssociation.h"
#include "General.h"
#include "ZoneCull.h"
#include "PathFind.h"
#include "RoadBlocks.h"
#include "CarCtrl.h"
#include "Renderer.h"
#include "Camera.h"
#include "PedPlacement.h"
#include "Ropes.h"
#include "Stinger.h"
#include "Heli.h"
#ifdef TACTICAL_NPC_COMBAT
#include "NpcCombatAI.h"
#include "Replay.h"
#include "CutsceneMgr.h"
#include "ModelInfo.h"
#include "Pools.h"
#include "Game.h"
#include "WaterLevel.h"

static void
UpdatePatrolGait(CCopPed *cop)
{
	if (cop->CharCreatedBy != RANDOM_CHAR || cop->bInVehicle || !cop->IsPedInControl() ||
	    cop->m_attachedTo || CReplay::IsPlayingBack() || CCutsceneMgr::IsRunning())
		return;
	const bool longGun = cop->m_currentWeapon == WEAPONSLOT_SHOTGUN || cop->m_currentWeapon == WEAPONSLOT_RIFLE;
	if (longGun == (cop->m_animGroup == ASSOCGRP_PLAYER2ARMED))
		return;
	CPedModelInfo *model = (CPedModelInfo*)CModelInfo::GetModelInfo(cop->GetModelIndex());
	const AssocGroupId group = longGun ? ASSOCGRP_PLAYER2ARMED : (AssocGroupId)model->m_animGroup;
	if (group == cop->m_animGroup)
		return;
	cop->m_animGroup = group;
	// BlendAnimation matches by ID alone, so replace already playing clips on a slot change.
	const AnimationId moves[] = { ANIM_STD_WALK, ANIM_STD_RUN, ANIM_STD_RUNFAST, ANIM_STD_IDLE, ANIM_STD_STARTWALK };
	for (AnimationId id : moves) {
		CAnimBlendAssociation *old = RpAnimBlendClumpGetAssociation(cop->GetClump(), id);
		CAnimBlendAssociation *clip = CAnimManager::GetAnimAssociation(group, id);
		if (!old || !clip || !clip->hierarchy || old->hierarchy == clip->hierarchy)
			continue;
		CAnimBlendAssociation *next = CAnimManager::AddAnimationAndSync(cop->GetClump(), old, group, id);
		next->speed = old->speed;
		next->blendAmount = old->blendAmount;
		next->blendDelta = old->blendDelta;
		next->flags |= old->flags & ASSOC_DELETEFADEDOUT;
		old->blendDelta = -1000.f;
		old->flags |= ASSOC_DELETEFADEDOUT;
	}
}

static bool
CanJoinFootPatrol(CCopPed *cop)
{
	return cop->CharCreatedBy == RANDOM_CHAR && !cop->bInVehicle && !cop->m_attachedTo &&
		!cop->m_bIsDisabledCop && !cop->m_bThrowsSpikeTrap && !cop->m_nRoadblockVeh &&
		!cop->bKindaStayInSamePlace && !cop->bStopAndShoot && !CCullZones::NoPolice() &&
		!CReplay::IsPlayingBack() && !CCutsceneMgr::IsRunning() &&
		!FindPlayerPed()->DyingOrDead() && FindPlayerPed()->m_nPedState != PED_ARRESTED &&
		(!FindPlayerVehicle() || FindPlayerSpeed().Magnitude2D() < 0.08f);
}

// Snapshot once per frame, invalidated after a successful spawn. A driver leaving
// the car releases a vehicle slot, not the seats occupied by the rest of the crew.
namespace {
struct PatrolCount {
	uint32 frame;
	int assigned, level, seats;
	bool valid;
};
PatrolCount patrolCount;

bool OrdinaryPatrol(CCopPed *cop)
{
	return cop->CharCreatedBy == RANDOM_CHAR && !cop->m_bIsDisabledCop && !cop->m_nRoadblockVeh &&
		!cop->m_bThrowsSpikeTrap && !cop->m_attachedTo && cop->m_nCopType != COP_HELI_SWAT;
}

// Compact 12-slot sidecar for active pursuers (m_pCops holds at most 10).
struct ElevatedView {
	int32 ref = -1;
	uint32 nextCheck = 0, expires = 0, avoidUntil = 0;
	CVector goal = CVector(0.f, 0.f, 0.f);
	CVector player = CVector(0.f, 0.f, 0.f);
	bool moving = false, blocked = false;
};
ElevatedView elevatedViews[12];
uint32 lastElevatedSearchFrame;

ElevatedView *FindElevatedView(const CCopPed *cop)
{
	const int32 ref = CPools::GetPedRef(const_cast<CCopPed*>(cop));
	for (ElevatedView &v : elevatedViews)
		if (v.ref == ref)
			return &v;
	return nil;
}

void ForgetElevatedView(const CCopPed *cop)
{
	if (ElevatedView *v = FindElevatedView(cop))
		*v = ElevatedView{};
}

ElevatedView *AcquireElevatedView(CCopPed *cop, uint32 now)
{
	if (ElevatedView *v = FindElevatedView(cop))
		return v;
	for (ElevatedView &v : elevatedViews) {
		CPed *owner = v.ref >= 0 ? CPools::GetPed(v.ref) : nil;
		if (!owner || owner->m_nPedType != PEDTYPE_COP || !((CCopPed*)owner)->m_bIsInPursuit ||
		    (!v.moving && now >= v.nextCheck && now - v.nextCheck >= 5000u)) {
			v = ElevatedView{};
			v.ref = CPools::GetPedRef(cop);
			return &v;
		}
	}
	return nil;
}

bool PatrolVisible(const CVector &from, const CVector &player)
{
	return CWorld::GetIsLineOfSightClear(from + CVector(0.f, 0.f, 0.45f), player + CVector(0.f, 0.f, 0.35f),
		true, true, false, true, true, false);
}

bool PatrolWalkable(const CVector &from, CVector &to)
{
	// Step along the segment to rule out ledges, canals, or unwalkable drops.
	const CVector delta = to - from;
	const int steps = 1 + int(delta.Magnitude2D() / 1.5f);
	CVector prev = from;
	for (int i = 1; i <= steps; ++i) {
		CVector point = from + delta * (float(i) / steps);
		point.z = prev.z;
		float water;
		if (!CPedPlacement::FindZCoorForPed(&point) || Abs(point.z - prev.z) > 0.55f ||
		    (CWaterLevel::GetWaterLevel(point, &water, false) && point.z - FEET_OFFSET < water + 0.05f))
			return false;
		prev = point;
	}
	to = prev;
	const CVector up(0.f, 0.f, 0.45f);
	return CPedPlacement::IsPositionClearForPed(to) &&
		CWorld::GetIsLineOfSightClear(from + up, to + up, true, true, false, true, true, false) &&
		CWorld::GetIsLineOfSightClear(from - up, to - up, true, true, false, true, true, false);
}

bool ElevatedPointFree(CCopPed *self, const CVector &point, uint32 now)
{
	for (CCopPed *other : FindPlayerPed()->m_pWanted->m_pCops) {
		if (!other || other == self)
			continue;
		if ((point - other->GetPosition()).MagnitudeSqr() < sq(2.f))
			return false;
		const ElevatedView *v = FindElevatedView(other);
		if (v && v->moving && now < v->expires && (point - v->goal).MagnitudeSqr() < sq(2.5f))
			return false;
	}
	return true;
}

bool FindElevatedViewPoint(CCopPed *cop, const CVector &player, ElevatedView &view, uint32 now)
{
	const CVector from = cop->GetPosition();
	const float maxRange = Max(8.f, CWeaponInfo::GetWeaponInfo(cop->GetWeapon()->m_eWeaponType)->m_fRange - 1.5f);
	const int root = ThePaths.FindNodeClosestToCoors(from, PATH_PED, 22.f, true, true);
	CVector away = from - player;
	away.z = 0.f;
	if (away.MagnitudeSqr() < 0.01f)
		away = CVector(1.f, 0.f, 0.f);
	away.Normalise();
	const int links = root >= 0 ? Min(4, int(ThePaths.m_pathNodes[root].numLinks)) : -1;
	// Prefer nearby pedestrian nodes; fall back to pullback fan samples on open ground.
	for (int i = 0; i <= links + 10; ++i) {
		CVector point;
		if (i <= links) {
			const int id = i == 0 ? root : ThePaths.ConnectedNode(ThePaths.m_pathNodes[root].firstLink + i - 1);
			if (id < ThePaths.m_numCarPathNodes || id >= ThePaths.m_numPathNodes)
				continue;
			CPathNode &node = ThePaths.m_pathNodes[id];
			if (node.bDisabled || node.bBetweenLevels || node.bWaterPath || Abs(node.GetZ() - from.z) > 2.f)
				continue;
			point = node.GetPosition();
		} else {
			const int k = i - links - 1;
			const int side = (cop->m_randomSeed & 1) ? 1 : -1;
			const float angle = DEGTORAD(43.f) * (((k + cop->m_randomSeed) % 5) - 2) * side;
			const CVector dir = away * Cos(angle) + CVector(-away.y, away.x, 0.f) * Sin(angle);
			point = from + dir * (k < 5 ? 6.f : 13.f);
		}
		const float travelSq = (point - from).MagnitudeSqr2D();
		if (travelSq < sq(2.f) || travelSq > sq(17.f) || (point - player).MagnitudeSqr2D() < sq(5.f))
			continue;
		point.z = from.z;
		if ((now < view.avoidUntil && (point - view.goal).MagnitudeSqr2D() < sq(2.f)) ||
		    !ElevatedPointFree(cop, point, now) || !PatrolVisible(point, player) ||
		    !PatrolWalkable(from, point) || (point - player).MagnitudeSqr() >= sq(maxRange) ||
		    !PatrolVisible(point, player))
			continue;
		view.goal = point;
		view.avoidUntil = 0;
		return true;
	}
	return false;
}
} // namespace

void CCopPed::InvalidatePatrolCount()
{
	patrolCount.valid = false;
}

void CCopPed::ResetPatrolPlanning()
{
	InvalidatePatrolCount();
	for (ElevatedView &view : elevatedViews)
		view = ElevatedView{};
	lastElevatedSearchFrame = 0;
}

int CCopPed::PatrolSeatsAvailable()
{
	CWanted *wanted = FindPlayerPed()->m_pWanted;
	if (!wanted->CanDispatchPolice())
		return 0;
	const uint32 frame = CTimer::GetFrameCounter();
	PatrolCount &s = patrolCount;
	if (s.valid && s.frame == frame && s.assigned == wanted->m_CurrentCops && s.level == wanted->GetWantedLevel())
		return s.seats;
	s = PatrolCount{};
	s.valid = true;
	s.frame = frame;
	s.level = wanted->GetWantedLevel();
	s.assigned = wanted->m_CurrentCops;
	const CVector player = FindPlayerCoors();
	const uint32 now = CTimer::GetTimeInMilliseconds();
	int present = s.assigned;
	CPedPool *pool = CPools::GetPedPool();
	for (int i = 0; i < pool->GetSize(); ++i) {
		CPed *p = pool->GetSlot(i);
		if (!p || p->m_nPedType != PEDTYPE_COP || p->DyingOrDead() || p->m_fHealth <= 0.f)
			continue;
		CCopPed *cop = (CCopPed*)p;
		if (cop->m_bIsInPursuit || !OrdinaryPatrol(cop))
			continue;
		if (cop->bInVehicle) {
			CVehicle *v = cop->m_pMyVehicle;
			// Count a car only while it is unloading, or still driving within 150 m in the last 8 s.
			if (v && v->IsCar() && v->bCreatedAsPoliceVehicle && v->VehicleCreatedBy == RANDOM_VEHICLE &&
			    !v->bExtendedRange && (v->bIsLawEnforcer || cop->m_objective == OBJECTIVE_LEAVE_CAR) &&
			    (cop->m_objective == OBJECTIVE_LEAVE_CAR ||
			     ((v->GetPosition() - player).MagnitudeSqr() < sq(150.f) &&
			      now >= v->AutoPilot.m_nTimeToStartMission &&
			      now - v->AutoPilot.m_nTimeToStartMission < 8000)))
				++present;
			continue;
		}
		if ((cop->GetPosition() - player).MagnitudeSqr() <= sq(95.f))
			++present;
	}
	if (present < wanted->m_MaxCops)
		s.seats = Clamp(wanted->m_MaxCops - present, 2, 4);
	return s.seats;
}

bool CCopPed::IsSeekingElevatedView() const
{
	const ElevatedView *v = FindElevatedView(this);
	return v && v->moving && m_nPedState == PED_SEEK_POS && !bDuckAndCover &&
		((m_vecSeekPos - v->goal).MagnitudeSqr() < 0.01f ||
		 (m_vecSeekPos.x == 0.f && m_vecSeekPos.y == 0.f));
}

bool CCopPed::SeekElevatedPlayer()
{
	const uint32 now = CTimer::GetTimeInMilliseconds();
	const CVector target = FindPlayerCoors();
	const CVector delta = target - GetPosition();
	ElevatedView *existing = FindElevatedView(this);
	const bool exactOwn = existing && existing->moving && m_nPedState == PED_SEEK_POS && !bDuckAndCover &&
		(m_vecSeekPos - existing->goal).MagnitudeSqr() < 0.01f;
	const bool staleOwn = existing && existing->moving && m_nPedState == PED_SEEK_POS && !bDuckAndCover &&
		m_vecSeekPos.x == 0.f && m_vecSeekPos.y == 0.f;
	const bool own = exactOwn || staleOwn;
	if (delta.z < 3.f || delta.MagnitudeSqr2D() > sq(32.f) || !m_bIsInPursuit ||
	    !OrdinaryPatrol(this) || !CanJoinFootPatrol(this) || GetWeapon()->IsTypeMelee() ||
	    CGame::IsInInterior() || FindPlayerVehicle() || FindPlayerPed()->bIsInWater ||
	    FindPlayerPed()->m_pWanted->IsIgnored() || !IsPedInControl() || !bIsStanding ||
	    bDuckAndCover || bIsDucking || m_pCurrentPhysSurface || m_nPedState == PED_FOLLOW_PATH ||
	    m_nPedState == PED_ATTACK || m_nPedState == PED_FIGHT) {
		if (IsPedInControl() && !bDuckAndCover) {
			if (own) {
				ClearSeek();
			} else if (existing && existing->moving &&
			           m_nPedState == PED_FOLLOW_PATH && m_nLastPedState == PED_SEEK_POS) {
				m_pathNodeTimer = 0;
				ClearSeek();
			}
		}
		if (existing)
			*existing = ElevatedView{};
		return false;
	}
	ElevatedView *slot = AcquireElevatedView(this, now);
	if (!slot)
		return false;
	ElevatedView &v = *slot;
	if ((target - v.player).MagnitudeSqr() > sq(4.f)) {
		if (own)
			ClearSeek();
		const int32 ref = v.ref;
		v = ElevatedView{};
		v.ref = ref;
		v.player = target;
	}
	if (v.moving) {
		if (exactOwn && (GetPosition() - v.goal).MagnitudeSqr2D() > sq(1.f)) {
			if (now < v.expires)
				return true;
			v.avoidUntil = now + 4000;
		}
		if (own)
			ClearSeek();
		v.moving = false;
		v.nextCheck = 0;
	}
	if (now >= v.nextCheck) {
		v.blocked = !PatrolVisible(GetPosition(), target);
		v.nextCheck = now + 300;
		if (v.blocked) {
			if (lastElevatedSearchFrame == CTimer::GetFrameCounter()) {
				v.nextCheck = now;
			} else {
				lastElevatedSearchFrame = CTimer::GetFrameCounter();
				v.nextCheck = now + 1000 + (m_randomSeed & 511);
				if (FindElevatedViewPoint(this, target, v, now)) {
					SetSeek(v.goal, 0.8f);
					if (m_nPedState == PED_SEEK_POS && (m_vecSeekPos - v.goal).MagnitudeSqr() < 0.01f) {
						v.moving = true;
						v.expires = now + 5000;
						return true;
					}
				}
			}
		}
	}
	// Only hold ground inside the steep vertical dead zone (< 6 m horizontal, >= 4 m vertical);
	// outside 6 m, let vanilla pathing climb stairs or ramps normally.
	if (!v.blocked || delta.z < 4.f || delta.MagnitudeSqr2D() > sq(6.f))
		return false;
	if (m_nPedState == PED_SEEK_ENTITY || m_nPedState == PED_SEEK_POS || m_nPedState == PED_WANDER_PATH)
		SetIdle();
	SetMoveState(PEDMOVE_STILL);
	SetLookFlag(FindPlayerPed(), false);
	TurnBody();
	bIsPointingGunAt = true;
	return true;
}
#endif

CCopPed::CCopPed(eCopType copType, int32 modifier, int32 variant) : CPed(PEDTYPE_COP)
{
	m_nCopType = copType;
	const bool custom = variant >= 0 && PedConfig::IsCopVariant(variant, copType);
	switch (copType) {
	case COP_STREET:
		SetModelIndex(custom ? variant : MI_COP);
		GiveWeapon(WEAPONTYPE_NIGHTSTICK, 1000, true);
		GiveDelayedWeapon(WEAPONTYPE_COLT45, 1000);
		m_currentWeapon = WEAPONTYPE_UNARMED;
		m_fArmour = 0.0f;
		m_wepSkills = 208; /* TODO: what is this? seems unused */
		m_wepAccuracy = 60;
		break;
	case COP_FBI:
		SetModelIndex(custom ? variant : MI_FBI);
		GiveDelayedWeapon(WEAPONTYPE_MP5, 1000);
		SetCurrentWeapon(WEAPONTYPE_MP5);
		m_fArmour = 100.0f;
		m_wepSkills = 176; /* TODO: what is this? seems unused */
		m_wepAccuracy = 76;
		break;
	case COP_SWAT:
	case COP_HELI_SWAT:
		SetModelIndex(custom ? variant : MI_SWAT);
		GiveDelayedWeapon(WEAPONTYPE_UZI, 1000);
		SetCurrentWeapon(WEAPONTYPE_UZI);
		m_fArmour = 50.0f;
		m_wepSkills = 32; /* TODO: what is this? seems unused */
		m_wepAccuracy = 68;
		break;
	case COP_ARMY:
		SetModelIndex(custom ? variant : MI_ARMY);
		GiveDelayedWeapon(WEAPONTYPE_MP5, 1000);
		SetCurrentWeapon(WEAPONTYPE_MP5);
		m_fArmour = 100.0f;
		m_wepSkills = 32; /* TODO: what is this? seems unused */
		m_wepAccuracy = 84;
		break;
	case COP_MIAMIVICE:
		switch (modifier) {
		case 0: SetModelIndex(MI_VICE1); break;
		case 1: SetModelIndex(MI_VICE2); break;
		case 2: SetModelIndex(MI_VICE3); break;
		case 3: SetModelIndex(MI_VICE4); break;
		case 4: SetModelIndex(MI_VICE5); break;
		case 5: SetModelIndex(MI_VICE6); break;
		case 6: SetModelIndex(MI_VICE7); break;
		case 7: SetModelIndex(MI_VICE8); break;
		default: assert(0); break;
		}
		GiveDelayedWeapon(WEAPONTYPE_UZI, 1000);
		SetCurrentWeapon(WEAPONTYPE_UZI);
		m_fArmour = 100.0f;
		m_wepSkills = 176;
		m_wepAccuracy = 76;
		break;
	}
	m_bIsInPursuit = false;
	field_5FE = 1;
	m_bIsDisabledCop = false;
	m_attackTimer = 0;
	m_bBeatingSuspect = false;
	m_bStopAndShootDisabledZone = false;
	m_bDragsPlayerFromCar = false;
	m_bZoneDisabled = false;
	field_628 = -1;
	m_nRoadblockVeh = nil;
	m_fDistanceToTarget = 0.f;
	m_bThrowsSpikeTrap = false;
	m_pRopeEntity = nil;
	m_fAbseilPos = 0.0f;
	m_nHassleTimer = 0;
	field_61C = 0;
	field_624 = 0;
	m_pStinger = new CStinger();
	SetWeaponLockOnTarget(nil);
}

static void
CancelPendingArrest(CCopPed *cop, CPlayerPed *player)
{
	if (!player || player->m_pArrestingCop != cop || player->m_nPedState == PED_ARRESTED)
		return;
	player->bGonnaKillTheCarJacker = false;
	cop->CleanUpOldReference((CEntity**)&player->m_pArrestingCop);
	player->m_pArrestingCop = nil;
}

void
CCopPed::ReleasePursuitSlot()
{
#ifdef TACTICAL_NPC_COMBAT
	ForgetElevatedView(this);
#endif
	CPlayerPed *player = FindPlayerPed();
	CancelPendingArrest(this, player);
	if (m_bIsInPursuit && player && player->m_pWanted)
		player->m_pWanted->RemovePursuer(this);
}

CCopPed::~CCopPed()
{
	ReleasePursuitSlot();
	m_pStinger->Remove();
	delete m_pStinger;
}

// Only called for newly spawned random pursuit occupants and ambient roadblocks.
// Script-created cops use the same constructor before MISSION_CHAR is assigned.
void
CCopPed::EquipPatrolWeapon(void)
{
	if (CharCreatedBy != RANDOM_CHAR || (m_nCopType != COP_ARMY && m_nCopType != COP_STREET) ||
	    PedConfig::HoldPatrolWeapon(this))
		return;

	const bool army = m_nCopType == COP_ARMY;
	if (army && !CWeaponInfo::IsExtendedModelAvailable(MI_M16A1))
		return; // Keep the constructor's MP5, including any pending load.

	const eWeaponType primary = army ? WEAPONTYPE_M16A1 : WEAPONTYPE_SHOTGUN;
	const PedConfig::PedProfile *profile = PedConfig::FindProfile(GetModelIndex());
	if (army && (!profile || profile->accuracy < 0))
		m_wepAccuracy = 80;
	GiveDelayedWeapon(primary, army ? 1000 : 40);
}

void
CCopPed::SelectPatrolWeapon(void)
{
	if (CharCreatedBy == MISSION_CHAR) {
		SetCurrentWeapon(WEAPONTYPE_COLT45);
		return;
	}
	if (!GetWeapon()->IsTypeMelee())
		return;
	// A delayed slot is still empty. Don't redirect it to slot zero before streaming finishes.
	if (m_delayedWeapon != WEAPONTYPE_UNIDENTIFIED) {
		if (m_currentWeapon != GetWeaponSlot(m_delayedWeapon))
			SetCurrentWeapon(m_delayedWeapon);
		return;
	}
	SelectGunIfArmed();
}

bool
CCopPed::CanArrestPlayer(CPed *target)
{
	CPlayerPed *player = FindPlayerPed();
	return player && target == player && player->m_pWanted && player->m_pWanted->CanDispatchPolice() &&
	       !player->DyingOrDead() && player->m_fHealth > 0.f && player->m_nPedState != PED_ARRESTED;
}

bool
CCopPed::ValidatePendingArrest(CPlayerPed *player)
{
	if (!player || player->m_pArrestingCop != this)
		return false;
	if (m_nPedState == PED_ARREST_PLAYER && m_pSeekTarget == player && m_fHealth > 0.f &&
	    !bRemoveFromWorld && (player->m_nPedState == PED_ARRESTED ||
	    (player->bGonnaKillTheCarJacker && CanArrestPlayer(player))))
		return true;
	CancelPendingArrest(this, player);
	return false;
}

void
CCopPed::SetArrestPlayer(CPed *player)
{
	if (!IsPedInControl() || !CanArrestPlayer(player))
		return;
	CPlayerPed *suspect = FindPlayerPed();
	if (suspect->m_pArrestingCop && suspect->m_pArrestingCop != this &&
	    suspect->m_pArrestingCop->ValidatePendingArrest(suspect))
		return;

	player->Say(SOUND_PED_PLAYER_REACTTOCOP);
	Say(SOUND_PED_ARREST_COP);

	if (player->EnteringCar()) {
		if (CTimer::GetTimeInMilliseconds() > m_nPedStateTimer)
			return;

		// The entry animation has not committed the arrest. Do not take the damage lock yet.
		player->bGonnaKillTheCarJacker = true;
	} else {
		player->m_nLastPedState = player->m_nPedState;
		player->SetPedState(PED_ARRESTED);
		suspect->m_bCanBeDamaged = false;
	}
	suspect->m_pArrestingCop = this;
	RegisterReference((CEntity**)&suspect->m_pArrestingCop);

	SetPedState(PED_ARREST_PLAYER);
	SetObjective(OBJECTIVE_NONE);
	m_prevObjective = OBJECTIVE_NONE;
	bIsPointingGunAt = false;
	m_pSeekTarget = player;
	m_pSeekTarget->RegisterReference((CEntity**) &m_pSeekTarget);
	SelectPatrolWeapon();
	if (player->m_nPedState == PED_ARRESTED && player->InVehicle()) {
		player->m_pMyVehicle->m_nNumGettingIn = 0;
		player->m_pMyVehicle->m_nGettingInFlags = 0;
		player->m_pMyVehicle->bIsHandbrakeOn = true;
		player->m_pMyVehicle->SetStatus(STATUS_PLAYER_DISABLED);
	}
}

void
CCopPed::ClearPursuit(bool resumeAI)
{
	CPlayerPed *player = FindPlayerPed();
	if (!player)
		return;

	CWanted *wanted = player->m_pWanted;
	if (!wanted || !m_bIsInPursuit)
		return;
#ifdef TACTICAL_NPC_COMBAT
	ForgetElevatedView(this);
#endif
	wanted->RemovePursuer(this);
	m_objective = OBJECTIVE_NONE;
	m_prevObjective = OBJECTIVE_NONE;
	m_nLastPedState = PED_NONE;
	bIsRunning = false;
	bNotAllowedToDuck = false;
	LeaveTemporaryCover(0);
	bKindaStayInSamePlace = false;
	m_bStopAndShootDisabledZone = false;
	m_bDragsPlayerFromCar = false;
	m_bZoneDisabled = false;
	ClearObjective();
	if (resumeAI && IsPedInControl()) {
#ifdef TACTICAL_NPC_COMBAT
		if (wanted->GetWantedLevel() && !wanted->IsIgnored() && CanJoinFootPatrol(this)) {
			SetIdle();
			SetWanderPath(CGeneral::GetRandomNumberInRange(0, 8));
			return;
		}
#endif
		if (!m_pMyVehicle || wanted->GetWantedLevel() != 0)  {
			if (m_pMyVehicle && (m_pMyVehicle->GetPosition() - GetPosition()).MagnitudeSqr() < sq(5.0f)) {
				m_nLastPedState = PED_IDLE;
				SetSeek((CEntity*)m_pMyVehicle, 2.5f);
			} else {
				m_nLastPedState = PED_WANDER_PATH;
				SetFindPathAndFlee(FindPlayerPed()->GetPosition(), 10000, true);
			}
		} else {
			SetObjective(OBJECTIVE_ENTER_CAR_AS_DRIVER, m_pMyVehicle);
		}
	}
}

void
CCopPed::SetPursuit()
{
	if (CTimer::GetTimeInMilliseconds() < field_61C || m_bIsInPursuit || !IsPedInControl())
		return;
	if (FindPlayerPed()->m_pWanted->AddPursuer(this)) {
		ClearObjective();
		m_prevObjective = OBJECTIVE_NONE;
		SetObjective(OBJECTIVE_KILL_CHAR_ON_FOOT, FindPlayerPed());
		SetObjectiveTimer(0);
		if (CharCreatedBy != MISSION_CHAR && !bKindaStayInSamePlace && !bStopAndShoot && !m_attachedTo)
			bNotAllowedToDuck = true;
		bIsRunning = true;
		m_bStopAndShootDisabledZone = false;
	}
}

void
CCopPed::ArrestPlayer(void)
{
	m_pVehicleAnim = nil;
	CPlayerPed *suspect = FindPlayerPed();
	if (ValidatePendingArrest(suspect)) {
		if (suspect->CanSetPedState()) {
			suspect->m_bCanBeDamaged = false;
			suspect->bGonnaKillTheCarJacker = false;
			suspect->SetPedState(PED_ARRESTED);
		}

		if (suspect->bInVehicle && m_pMyVehicle && suspect->m_pMyVehicle == m_pMyVehicle) {

			// BUG? I will never understand why they used LINE_UP_TO_CAR_2...
			LineUpPedWithCar(LINE_UP_TO_CAR_2);
		}

		if (suspect->m_nPedState == PED_ARRESTED || suspect->DyingOrDead() || suspect->EnteringCar()) {

			CAnimBlendAssociation *arrestAssoc = RpAnimBlendClumpGetAssociation(GetClump(), ANIM_STD_ARREST);
			if (!arrestAssoc || arrestAssoc->blendDelta < 0.0f)
				CAnimManager::BlendAnimation(GetClump(), ASSOCGRP_STD, ANIM_STD_ARREST, 4.0f);

			CVector suspMidPos = suspect->GetPosition();
			if (suspect->HasPedNode(PED_MID))
				suspect->m_pedIK.GetComponentPosition(suspMidPos, PED_MID);
			m_fRotationDest = CGeneral::GetRadianAngleBetweenPoints(suspMidPos.x, suspMidPos.y,
				GetPosition().x, GetPosition().y);

			m_fRotationCur = m_fRotationDest;
			SetOrientation(0.0f, 0.0f, m_fRotationCur);
		} else {
			ClearPursuit();
		}
	} else {
		if (m_pSeekTarget)
			m_pSeekTarget->CleanUpOldReference(&m_pSeekTarget);
		m_pSeekTarget = nil;
		SetIdle();
		ClearPursuit(false);
	}
}

void
CCopPed::ScanForCrimes(void)
{
	CVehicle *playerVeh = FindPlayerVehicle();

	// Look for car alarms
	if (playerVeh && playerVeh->IsCar()) {
		if (playerVeh->IsAlarmOn()) {
			if ((playerVeh->GetPosition() - GetPosition()).MagnitudeSqr() < sq(20.0f))
				FindPlayerPed()->SetWantedLevelNoDrop(1);
		}
	}

	// Look for stolen cop cars
	if (!m_bIsInPursuit) {
		CPlayerPed *player = FindPlayerPed();
		if ((m_objective == OBJECTIVE_ENTER_CAR_AS_DRIVER || m_objective == OBJECTIVE_ENTER_CAR_AS_PASSENGER)
			&& player->m_pWanted->GetWantedLevel() == 0) {

			if (player->m_pMyVehicle
#ifdef FIX_BUGS
				&& m_pMyVehicle == player->m_pMyVehicle
#endif
				&& player->m_pMyVehicle->bIsLawEnforcer)
				player->SetWantedLevelNoDrop(1);
		}
	}
}

void
CCopPed::CopAI(void)
{
	if (m_attachedTo && CHeli::IsGunshipGunner(this))
		return;

	CWanted *wanted = FindPlayerPed()->m_pWanted;
	int wantedLevel = wanted->GetWantedLevel();
	CPhysical *playerOrHisVeh = FindPlayerVehicle() ? (CPhysical*)FindPlayerVehicle() : (CPhysical*)FindPlayerPed();

	if (m_bZoneDisabled && (!CCullZones::NoPolice() || !wantedLevel || wanted->IsIgnored())) {
		m_bZoneDisabled = false;
		m_bIsDisabledCop = false;
		m_bStopAndShootDisabledZone = false;
		bKindaStayInSamePlace = false;
		bStopAndShoot = false;
		bCrouchWhenShooting = false;
		bDuckAndCover = false;
		if (bIsDucking)
			ClearDuck();
		ClearPointGunAt();
		SetWeaponLockOnTarget(nil);
		SetIdle();
	}
	if (wanted->IsIgnored()) {
		if (m_nPedState != PED_ARREST_PLAYER)
			ClearPursuit();

		return;
	}
	if (CCullZones::NoPolice() && m_bIsInPursuit && !m_bIsDisabledCop) {
		if (bHitSomethingLastFrame) {
			ClearPursuit(false);
			m_bZoneDisabled = true;
			m_bIsDisabledCop = true;
			bKindaStayInSamePlace = true;
			bCrouchWhenShooting = false;
			SetAttackTimer(0);
			m_bStopAndShootDisabledZone = m_fDistanceToTarget > 15.0f;
		}
	}
	if (wantedLevel > 0) {
		if (!m_bIsDisabledCop) {
			if (!m_bIsInPursuit && CCullZones::NoPolice())
				return;
			// Turn and shoot the player's vehicle, if possible
			if (!m_bIsInPursuit && !GetWeapon()->IsTypeMelee() && FindPlayerVehicle() && m_fDistanceToTarget < CWeaponInfo::GetWeaponInfo(GetWeapon()->m_eWeaponType)->m_fRange) {
				if (FindPlayerVehicle()->m_vecMoveSpeed.Magnitude2D() > 0.1f) {
					CVector2D distToVeh = GetPosition() - FindPlayerVehicle()->GetPosition();
					distToVeh.Normalise();
					CVector2D vehSpeed = FindPlayerVehicle()->m_vecMoveSpeed;
					vehSpeed.Normalise();

					if (DotProduct2D(distToVeh, vehSpeed) > 0.8f) {
						SetLookFlag(playerOrHisVeh, true);
						SetMoveState(PEDMOVE_STILL);
						if (TurnBody() && SetAttack(playerOrHisVeh)) {
							SetWeaponLockOnTarget(playerOrHisVeh);
							SetShootTimer(CGeneral::GetRandomNumberInRange(500.0f, 1000.0f));
							SetAttackTimer(CGeneral::GetRandomNumberInRange(200.0f, 300.0f));
						}
					} else if (m_nPedState == PED_ATTACK)
						RestorePreviousState();
				}
			}

			if (!m_bIsInPursuit) {
				// Cooldown must be checked before displacing another cop.
				if (CTimer::GetTimeInMilliseconds() < field_61C || !wanted->m_MaxCops)
					return;
				if (wanted->m_CurrentCops >= wanted->m_MaxCops) {
					float threshold = Max(10.f, m_fDistanceToTarget);
#ifdef TACTICAL_NPC_COMBAT
					if (m_fDistanceToTarget > 10.f && CanJoinFootPatrol(this))
						threshold += 8.f;
#endif
					CCopPed *farthest = nil;
					for (CCopPed *cop : wanted->m_pCops)
						if (cop && cop->m_fDistanceToTarget > threshold
#ifdef TACTICAL_NPC_COMBAT
						    && cop->m_nPedState != PED_ATTACK && !cop->bDuckAndCover
#endif
						) {
							threshold = cop->m_fDistanceToTarget;
							farthest = cop;
						}
					if (farthest)
						farthest->ClearPursuit();
				}
				SetPursuit();
			}

			if (!m_bIsInPursuit)
				return;
#ifdef TACTICAL_NPC_COMBAT
			if (m_objective == OBJECTIVE_NONE && CanJoinFootPatrol(this)) {
				SetObjective(OBJECTIVE_KILL_CHAR_ON_FOOT, FindPlayerPed());
				bIsRunning = true;
			}
#endif

			if (wantedLevel > 1 && (GetWeapon()->m_eWeaponType == WEAPONTYPE_UNARMED ||
			    (m_nCopType == COP_STREET && CharCreatedBy == RANDOM_CHAR && GetWeapon()->m_eWeaponType == WEAPONTYPE_NIGHTSTICK)))
				SelectPatrolWeapon();
			else if (wantedLevel == 1 && GetWeapon()->m_eWeaponType == WEAPONTYPE_UNARMED && !FindPlayerPed()->m_pCurrentPhysSurface) {
				// i.e. if player is on top of car, cop will still use colt45.
				SetCurrentWeapon(GetWeaponSlot(WEAPONTYPE_NIGHTSTICK) >= 0 ? WEAPONTYPE_NIGHTSTICK : WEAPONTYPE_UNARMED);
			}

			if (m_bBeatingSuspect && GetWeapon()->m_eWeaponType == WEAPONTYPE_NIGHTSTICK)
				Say(SOUND_PED_PULLOUTWEAPON);

			if (FindPlayerVehicle()) {
				if (m_bBeatingSuspect) {
					--wanted->m_CopsBeatingSuspect;
					m_bBeatingSuspect = false;
				}
				if (m_fDistanceToTarget * FindPlayerSpeed().Magnitude() > 4.0f)
					ClearPursuit();
			}
			return;
		}
		// Disabled and roadblock cops may not have anything in the pistol slot.
		if (CharCreatedBy != MISSION_CHAR)
			SelectPatrolWeapon();
		CWeaponInfo *weaponInfo = CWeaponInfo::GetWeaponInfo(GetWeapon()->m_eWeaponType);
		float weaponRange = weaponInfo->m_fRange;
		SetLookFlag(playerOrHisVeh, true);
		TurnBody();
		if (!bIsDucking || bCrouchWhenShooting && GetCrouchFireAnim(weaponInfo)) {
			if (m_attackTimer >= CTimer::GetTimeInMilliseconds()) {
				if (m_nPedState != PED_ATTACK && m_nPedState != PED_FIGHT && !m_bZoneDisabled) {
					CVector targetDist = playerOrHisVeh->GetPosition() - GetPosition();
					if (m_fDistanceToTarget > 30.0f) {
						if (bIsDucking)
							ClearDuck();

						// A roadblock post can become mobile only after acquiring a pursuit slot.
						if (DotProduct(playerOrHisVeh->m_vecMoveSpeed, targetDist) > 0.0f) {
							SetPursuit();
							if (!m_bIsInPursuit)
								return;
							m_bIsDisabledCop = false;
							bKindaStayInSamePlace = false;
							bNotAllowedToDuck = false;
							bDuckAndCover = false;
							SetObjective(OBJECTIVE_KILL_CHAR_ANY_MEANS, FindPlayerPed());
						}
					} else if (m_fDistanceToTarget < 5.0f
							&& (!FindPlayerVehicle() || FindPlayerVehicle()->m_vecMoveSpeed.MagnitudeSqr() < sq(1.f/200.f))) {
						m_bIsDisabledCop = false;
						bKindaStayInSamePlace = false;
						bNotAllowedToDuck = false;
						bDuckAndCover = false;
					} else {
						float dotProd;
						if (m_nRoadblockVeh) {
							dotProd = DotProduct2D(playerOrHisVeh->GetPosition() - m_nRoadblockVeh->GetPosition(), GetPosition() - m_nRoadblockVeh->GetPosition());
						} else
							dotProd = -1.0f;

						if(dotProd < 0.0f) {
							SetPursuit();
							if (!m_bIsInPursuit)
								return;
							if (bIsDucking)
								ClearDuck();
							m_bIsDisabledCop = false;
							bKindaStayInSamePlace = false;
							bNotAllowedToDuck = false;
							bCrouchWhenShooting = false;
							bDuckAndCover = false;
						} else {
							bIsPointingGunAt = true;
						}
					}
				}
			} else {
				if (m_fDistanceToTarget < weaponRange) {
					CVector gunPos = weaponInfo->m_vecFireOffset;
					TransformToNode(gunPos, PED_HANDR);

					CColPoint foundCol;
					CEntity *foundEnt;
					if (!CWorld::ProcessLineOfSight(gunPos, playerOrHisVeh->GetPosition(), foundCol, foundEnt,
						false, true, false, false, true, false, false)
						|| foundEnt && foundEnt == playerOrHisVeh) {

						if (SetAttack(playerOrHisVeh)) {
							SetWeaponLockOnTarget(playerOrHisVeh);
							SetShootTimer(CGeneral::GetRandomNumberInRange(500, 1000));
						}
					}
					SetAttackTimer(CGeneral::GetRandomNumberInRange(200, 300));
				}
				SetMoveState(PEDMOVE_STILL);
			}
		}
	} else {
		if (!m_bIsDisabledCop || m_bZoneDisabled) {
			if (m_nPedState != PED_AIM_GUN) {
				if (m_bIsInPursuit)
					ClearPursuit();

				if (IsPedInControl()) {
					// Entering the vehicle
					if (m_pMyVehicle && !bInVehicle) {
						if (m_pMyVehicle->IsLawEnforcementVehicle()) {
							if (m_pMyVehicle->pDriver) {
								if (m_pMyVehicle->pDriver->m_nPedType == PEDTYPE_COP) {
									if (m_objective != OBJECTIVE_ENTER_CAR_AS_PASSENGER)
										SetObjective(OBJECTIVE_ENTER_CAR_AS_PASSENGER, m_pMyVehicle);
								} else if (m_pMyVehicle->pDriver->IsPlayer()) {
									FindPlayerPed()->SetWantedLevelNoDrop(1);
								}
							} else if (m_objective != OBJECTIVE_ENTER_CAR_AS_DRIVER) {
								SetObjective(OBJECTIVE_ENTER_CAR_AS_DRIVER, m_pMyVehicle);
							}
						} else {
							m_pMyVehicle = nil;
							ClearObjective();
							SetWanderPath(CGeneral::GetRandomNumber() & 7);
						}
					} else {
						if (m_objective != OBJECTIVE_KILL_CHAR_ON_FOOT && m_objective != OBJECTIVE_HASSLE_CHAR && CharCreatedBy == RANDOM_CHAR) {
							for (int i = 0; i < m_numNearPeds; i++) {
								CPed *nearPed = m_nearPeds[i];
								if (nearPed->CharCreatedBy == RANDOM_CHAR) {
									if ((nearPed->m_nPedType == PEDTYPE_CRIMINAL || nearPed->IsGangMember())
										&& nearPed->IsPedInControl()) {

										bool anotherCopChasesHim = false;
										if (nearPed->m_nPedState == PED_FLEE_ENTITY) {
											if (nearPed->m_fleeFrom && nearPed->m_fleeFrom->IsPed() &&
												((CPed*)nearPed->m_fleeFrom)->m_nPedType == PEDTYPE_COP) {
												anotherCopChasesHim = true;
											}
										}
										if (!anotherCopChasesHim) {
											SetObjective(OBJECTIVE_KILL_CHAR_ON_FOOT, nearPed);
											nearPed->SetObjective(OBJECTIVE_FLEE_CHAR_ON_FOOT_TILL_SAFE, this);
											nearPed->bBeingChasedByPolice = true;
											return;
										}
									} else {
										if (nearPed->m_nPedType != PEDTYPE_COP && !nearPed->IsPlayer()
											&& nearPed->IsPedInControl() && m_nHassleTimer < CTimer::GetTimeInMilliseconds()) {

											if (nearPed->m_objective == OBJECTIVE_NONE && nearPed->m_nPedState == PED_WANDER_PATH
												&& !nearPed->m_pLookTarget && nearPed->m_lookTimer < CTimer::GetTimeInMilliseconds()) {

												if ((GetPosition() - nearPed->GetPosition()).MagnitudeSqr() < sq(5.0f)) {

													if (CWorld::GetIsLineOfSightClear(GetPosition(), nearPed->GetPosition(),
														true, false, false, false, false, false, false)) {
														Say(SOUND_PED_COP_ASK_FOR_ID);
														SetObjective(OBJECTIVE_HASSLE_CHAR, nearPed);
														nearPed->SetObjective(OBJECTIVE_WAIT_ON_FOOT_FOR_COP, this);
														m_nHassleTimer = CTimer::GetTimeInMilliseconds() + 100000;
													}
												}
											}
										}
									}
								}
							}
						}
					}
				}
			}
		} else {
			if (m_bIsInPursuit && m_nPedState != PED_AIM_GUN)
				ClearPursuit();

			m_bIsDisabledCop = false;
			bKindaStayInSamePlace = false;
			bNotAllowedToDuck = false;
			bCrouchWhenShooting = false;
			bDuckAndCover = false;
			if (bIsDucking)
				ClearDuck();
			if (m_pMyVehicle)
				SetObjective(OBJECTIVE_ENTER_CAR_AS_DRIVER, m_pMyVehicle);
		}
	}
}

void
CCopPed::ProcessControl(void)
{
	if (m_nCopType == COP_HELI_SWAT) {
		if (DyingOrDead() || m_fHealth <= 0.0f) {
			// Detach dying abseilers before ProcessHeliSwat can overwrite PED_DIE/PED_DEAD back to alive states.
			m_nCopType = COP_SWAT;
			m_pRopeEntity = nil;
			if (!DyingOrDead()) {
				bUsesCollision = true;
				SetDie();
			} else if (m_nPedState == PED_DIE) {
				bUsesCollision = true;
			}
		} else {
			ProcessHeliSwat();
		}
	}

#ifdef TACTICAL_NPC_COMBAT
	UpdatePatrolGait(this);
#endif
	CPed::ProcessControl();
	CPlayerPed *player = FindPlayerPed();
	if (m_nPedState != PED_ARREST_PLAYER && player && player->m_pArrestingCop == this)
		CancelPendingArrest(this, player);

	// Only the wait and wind-up can be cancelled. DEPLOYING segments are already in the world.
	if (m_bThrowsSpikeTrap && (!m_pStinger->bIsDeployed || m_pStinger->m_nSpikeState == STINGERSTATE_NONE)) {
		CWanted *wanted = player ? player->m_pWanted : nil;
		if (DyingOrDead() || m_fHealth <= 0.f || !wanted || wanted->GetWantedLevel() < 3 || !wanted->CanDispatchPolice()) {
			m_bThrowsSpikeTrap = false;
			m_pStinger->Remove();
			if (m_nPedState == PED_DEPLOY_STINGER) {
				CAnimBlendAssociation *anim = RpAnimBlendClumpGetAssociation(GetClump(), ANIM_STD_THROW_UNDER);
				if (anim)
					anim->blendDelta = -8.f;
				SetIdle();
			}
		}
	}

	// A strip already on the road keeps working after its owner falls; a dead owner never deploys a new one.
	if (m_pStinger && m_pStinger->bIsDeployed && CGame::currArea != AREA_MALL &&
	    (m_pStinger->m_nSpikeState == STINGERSTATE_DEPLOYED ||
	     (DyingOrDead() && m_pStinger->m_nSpikeState != STINGERSTATE_NONE)))
		m_pStinger->Process();

	if (DyingOrDead()) {
		ReleasePursuitSlot();
		LeaveTemporaryCover(0);
		if (m_nPedState == PED_DEAD)
			m_objective = OBJECTIVE_NONE;   // as v41: a revived cop must not keep the old kill objective
		return;
	}
	if (m_bThrowsSpikeTrap) {
		if (CGame::currArea != AREA_MALL)
			ProcessStingerCop();
		return;
	}

	if (bWasPostponed)
		return;

	if (m_nPedState == PED_ARREST_PLAYER) {
		ArrestPlayer();
		return;
	}
	GetWeapon()->Update(m_audioEntityId, nil);
	if (m_moved.Magnitude() > 0.0f)
		Avoid();

	CPhysical *playerOrHisVeh = FindPlayerVehicle() ? (CPhysical*)FindPlayerVehicle() : (CPhysical*)FindPlayerPed();

	m_fDistanceToTarget = (playerOrHisVeh->GetPosition() - GetPosition()).Magnitude();
	if (player->m_nPedState == PED_ARRESTED || player->DyingOrDead()) {
		if (m_fDistanceToTarget < 5.0f) {
			SetArrestPlayer(player);
			return;
		}
		if (IsPedInControl())
			SetIdle();
	}

	if (m_bIsInPursuit) {
		if (player->m_nPedState != PED_ARRESTED && !player->DyingOrDead()) {
			if (player->m_pWanted->m_CurrentCops == 1) {
				Say(SOUND_PED_COP_ALONE);
			} else {
				int numCopsNear = 0;
				for (int i = 0; i < player->m_numNearPeds; ++i) {
					CPed *nearPed = player->m_nearPeds[i];
					if (nearPed->m_nPedType == PEDTYPE_COP && nearPed->m_nPedState != PED_DEAD)
						++numCopsNear;
				}
				if (numCopsNear <= 3) {
					Say(SOUND_PED_COP_LITTLECOPSAROUND);
					if (!player->bInVehicle) {
						CVector distToPlayer = player->GetPosition() - GetPosition();
						if (distToPlayer.MagnitudeSqr() < sq(20.0f)) {
							player->Say(SOUND_PED_PLAYER_FARFROMCOPS);
							if (player->m_nPedState != PED_ATTACK && player->m_nPedState != PED_AIM_GUN) {
								player->SetLookFlag(this, false);
								player->SetLookTimer(1000);
							}
						}
					}
				} else if ((CGeneral::GetRandomNumber() % 16) == 1) {
					Say(SOUND_PED_COP_MANYCOPSAROUND);
				}
			}
		}
	}

	if (IsPedInControl()) {
		CopAI();
		/* switch (m_nCopType)
		{
			case COP_FBI:
				CopAI();
				break;
			case COP_SWAT:
				CopAI();
				break;
			case COP_ARMY:
				CopAI();
				break;
			default:
				CopAI();
				break;
		} */
	} else if (InVehicle()) {
		if (m_pMyVehicle->pDriver == this && m_pMyVehicle->AutoPilot.m_nCarMission == MISSION_NONE &&
#ifdef TACTICAL_NPC_COMBAT
			m_objective != OBJECTIVE_LEAVE_CAR && !m_pMyVehicle->m_nGettingOutFlags &&
#endif
			CanPedDriveOff() && m_pMyVehicle->VehicleCreatedBy != MISSION_VEHICLE) {

			CCarCtrl::JoinCarWithRoadSystem(m_pMyVehicle);
			m_pMyVehicle->AutoPilot.m_nCarMission = MISSION_CRUISE;
			m_pMyVehicle->AutoPilot.m_nDrivingStyle = DRIVINGSTYLE_STOP_FOR_CARS;
			m_pMyVehicle->AutoPilot.m_nCruiseSpeed = 17;
		}
	}
	if (IsPedInControl() || m_nPedState == PED_DRIVING)
		ScanForCrimes();

	// They may have used goto to jump here in case of PED_ATTACK.
	if (m_nPedState == PED_IDLE || m_nPedState == PED_ATTACK) {
		if (m_objective == OBJECTIVE_KILL_CHAR_ON_FOOT &&
			player && player->EnteringCar() && m_fDistanceToTarget < 1.3f) {
			SetArrestPlayer(player);
		}
	} else {
		if (m_nPedState == PED_SEEK_POS) {
			if (player->m_nPedState == PED_ARRESTED) {
				SetIdle();
				SetLookFlag(player, false);
				SetLookTimer(1000);
				RestorePreviousObjective();
			} else {
#ifdef TACTICAL_NPC_COMBAT
				// Elevated-view repositions end away from the player; never treat arrival as reaching him.
				const bool tacticalSeek = IsSeekingElevatedView();
#else
				const bool tacticalSeek = false;
#endif
				if (!tacticalSeek && player->m_pMyVehicle && player->m_pMyVehicle->m_nNumGettingIn != 0)
					m_distanceToCountSeekDone = 1.3f;

				if (!bDuckAndCover && Seek() && !tacticalSeek) {
					CVehicle *playerVeh = FindPlayerVehicle();
					// Only a cop that actually reached the player (or his car) may arrest or drag him out.
					if (!playerVeh && player && player->EnteringCar() && m_fDistanceToTarget < 3.0f) {
						SetArrestPlayer(player);
					} else if (1.5f + GetPosition().z <= m_vecSeekPos.z || GetPosition().z - 0.3f >= m_vecSeekPos.z) {
						SetMoveState(PEDMOVE_STILL);
					} else if (playerVeh && m_fDistanceToTarget < playerVeh->GetColModel()->boundingSphere.radius + 1.0f &&
					           playerVeh->CanPedEnterCar() && playerVeh->m_nNumGettingIn == 0 &&
					           !CGroundVehicleMgr::HasSealedCabin(playerVeh)) {
						SetCarJack(playerVeh);
					} else {
						SetIdle();
					}
				}
			}
		} else if (m_nPedState == PED_SEEK_ENTITY) {
			if (!m_pSeekTarget) {
				RestorePreviousState();
			} else {
				m_vecSeekPos = m_pSeekTarget->GetPosition();
				if (Seek()) {
					if (m_objective == OBJECTIVE_KILL_CHAR_ON_FOOT && m_fDistanceToTarget < 2.5f && player) {
						if (player->m_nPedState == PED_ARRESTED || player->m_nPedState == PED_ENTER_CAR ||
							(player->m_nPedState == PED_CARJACK && m_fDistanceToTarget < 1.3f)) {
							SetArrestPlayer(player);
						} else
							RestorePreviousState();
					} else {
						RestorePreviousState();
					}

				}
			}
		}
	}

	if (m_pPointGunAt)
		Say(SOUND_PED_COP_TARGETING);

	if (m_bStopAndShootDisabledZone && player->m_pWanted->GetWantedLevel() &&
	    !player->m_pWanted->IsIgnored() && (!m_bZoneDisabled || CCullZones::NoPolice())) {
		bool dontShoot = false;
		if (GetIsOnScreen()) {
			if (((CTimer::GetFrameCounter() + m_randomSeed) & 0x1F) == 17) {
				CEntity* foundBuilding = nil;
				CColPoint foundCol;
				CVector lookPos = GetPosition() + CVector(0.0f, 0.0f, 0.7f);
				CVector camPos = TheCamera.GetGameCamPosition();
				CWorld::ProcessLineOfSight(camPos, lookPos, foundCol, foundBuilding,
					true, false, false, false, false, false, false);

				// He's at least 15.0 far, in disabled zone, collided into somewhere (that's why m_bStopAndShootDisabledZone set),
				// and now has building on front of him. He's stupid, we don't need him.
				if (foundBuilding) {
					FlagToDestroyWhenNextProcessed();
					dontShoot = true;
				}
			}
		} else {
			FlagToDestroyWhenNextProcessed();
			dontShoot = true;
		}

		if (!dontShoot) {
			CEntity *aim = m_bZoneDisabled || m_pedInObjective == player ? playerOrHisVeh : m_pedInObjective;
			if (m_pPointGunAt != aim)
				SetWeaponLockOnTarget(aim);
			bStopAndShoot = true;
			bKindaStayInSamePlace = true;
			bIsPointingGunAt = true;
			SetAttack(m_bZoneDisabled ? playerOrHisVeh : m_pedInObjective);
		}
	}

	if (field_624 >= 2 && m_objective == OBJECTIVE_KILL_CHAR_ON_FOOT) {
#ifdef TACTICAL_NPC_COMBAT
		if (bDuckAndCover) {
			// Cover walks have their own timeout in DuckAndCover; never drop pursuit or clear seek here.
			field_624 = 0;
		} else
#endif
		{
			CVector centre = GetPosition() + CVector(0.f, 0.f, 0.65f);
			if (CWorld::TestSphereAgainstWorld(centre, 0.35f, this, true, false, false, false, false, false)) {
				field_624 = 0;
#ifdef TACTICAL_NPC_COMBAT
				CWeaponInfo *wep = CWeaponInfo::GetWeaponInfo(GetWeapon()->m_eWeaponType);
				if (!GetWeapon()->IsTypeMelee() && m_fDistanceToTarget < wep->m_fRange &&
				    (PatrolVisible(GetPosition(), FindPlayerCoors()) ||
				     CNpcCombatAI::HasFireLine(this))) {
					// Still has a clear/rim shot or active suppression: hold ground instead of turning away.
					SetIdle();
					SetMoveState(PEDMOVE_STILL);
					SetLookFlag(player, false);
					TurnBody();
					bIsPointingGunAt = true;
				} else
#endif
				{
					m_bStopAndShootDisabledZone = true;
					ClearPursuit();
					SetObjective(OBJECTIVE_NONE);
#ifdef TACTICAL_NPC_COMBAT
					if (player->m_pWanted->GetWantedLevel() && !player->m_pWanted->m_bIgnoredByEveryone &&
					    !player->m_pWanted->m_bIgnoredByCops && CanJoinFootPatrol(this)) {
						m_bStopAndShootDisabledZone = false;
						SetIdle();
						SetWanderPath(CGeneral::GetRandomNumberInRange(0,8));
						field_61C = CTimer::GetTimeInMilliseconds() + 5000;
					} else
#endif
					{
						SetWanderPath(CGeneral::GetRandomNumberInRange(0,8));
						field_61C = CTimer::GetTimeInMilliseconds() + 30000;
					}
				}
			} else {
				field_624 = 0;
				if (GetWeapon()->IsTypeMelee()) {
					// TODO(Miami): enum
					for (int i = 3; i < 7; i++) {
						if (HasWeaponSlot(i)) {
							SetCurrentWeapon(i);
							break;
						}
					}
					SetMoveState(PEDMOVE_STILL);
					bStopAndShoot = true;
				}
			}
		}
	} else if (CTimer::GetTimeStep() / 100.f <= m_fDistanceTravelled)
		field_624 = 0;
}

void
CCopPed::ProcessHeliSwat(void)
{
	CVector bestPos = GetPosition();
	SetPedState(PED_ABSEIL);
	CPedPlacement::FindZCoorForPed(&bestPos);
	if (GetPosition().z - 2.0f >= bestPos.z && m_pRopeEntity) {
		m_fAbseilPos += 0.003f * CTimer::GetTimeStep();
		m_vecMoveSpeed.z = -0.03f;
		m_vecTurnSpeed = CVector(0.f, 0.f, (m_randomSeed % 32) * 0.003f - 0.05f);
		CPhysical::ApplyTurnSpeed();
		GetMatrix().Reorthogonalise();
		CVector posOnRope;

		if (CRopes::FindCoorsAlongRope(m_nRopeID, m_fAbseilPos, &posOnRope)) {
			SetPosition(posOnRope);
		} else {
			bUsesCollision = true;
			m_vecMoveSpeed = CVector(0.f, 0.f, 0.f);
			SetPedState(PED_IDLE);
			m_nCopType = COP_SWAT;
			SetInTheAir();
			bKnockedUpIntoAir = true;
		}
		Say(SOUND_PED_COP_HELIPILOTPHRASE);
	} else {
		bUsesCollision = true;
		m_vecMoveSpeed = CVector(0.f, 0.f, 0.f);
		SetPedState(PED_IDLE);
		m_nCopType = COP_SWAT;
		SetInTheAir();
		bKnockedUpIntoAir = true;
	}
}

void
CCopPed::ProcessStingerCop(void)
{
	if (m_pStinger->bIsDeployed || FindPlayerVehicle() && (FindPlayerVehicle()->IsCar() || FindPlayerVehicle()->IsBike())) {
		if (m_pStinger->bIsDeployed) {
			m_pStinger->Process();
		} else {
			CVector2D vehDist = GetPosition() - FindPlayerVehicle()->GetPosition();
			CVector2D dirVehGoing = FindPlayerVehicle()->m_vecMoveSpeed;
			if (vehDist.MagnitudeSqr() < sq(30.0f)) {
				if (dirVehGoing.MagnitudeSqr() > 0.0f) {
					vehDist.Normalise();
					dirVehGoing.Normalise();
					if (DotProduct2D(vehDist, dirVehGoing) > 0.8f) {
						float angle = (CrossProduct2D(vehDist, dirVehGoing - vehDist) < 0.0f ?
							FindPlayerVehicle()->GetForward().Heading() - HALFPI :
							HALFPI + FindPlayerVehicle()->GetForward().Heading());

						SetHeading(angle);
						m_fRotationCur = angle;
						m_fRotationDest = angle;
						m_pStinger->Deploy(this);
					}
				}
			}
		}
	} else {
		ClearPursuit();
	}
}

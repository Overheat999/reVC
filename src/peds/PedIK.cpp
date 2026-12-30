#define WITHWINDOWS
#include "common.h"
#include "FileMgr.h"
#include "Pools.h"

#include "Bones.h"
#include "Camera.h"
#include "PedIK.h"
#include "Ped.h"
#include "General.h"
#include "RwHelper.h"
#include "Timer.h"
#include "AnimBlendAssociation.h"
#include "RpAnimBlend.h"

#ifdef MODERN_TPS_COMBAT
#include <array>
#include <cerrno>

#include "CutsceneMgr.h"
#include "ModelInfo.h"
#include "Pad.h"
#include "PlayerPed.h"
#include "Streaming.h"
#include "ModelIndices.h"
#include "Replay.h"
#include "TpsCombat.h"
#include "World.h"
#include "debugmenu.h"
#endif

LimbMovementInfo CPedIK::ms_torsoInfo = { DEGTORAD(50.0f), DEGTORAD(-50.0f), DEGTORAD(8.0f), DEGTORAD(45.0f), DEGTORAD(-45.0f), DEGTORAD(5.0f) };
LimbMovementInfo CPedIK::ms_headInfo = { DEGTORAD(90.0f), DEGTORAD(-90.0f), DEGTORAD(15.0f), DEGTORAD(45.0f), DEGTORAD(-45.0f), DEGTORAD(8.0f) };
LimbMovementInfo CPedIK::ms_headRestoreInfo = { DEGTORAD(90.0f), DEGTORAD(-90.0f), DEGTORAD(10.0f), DEGTORAD(45.0f), DEGTORAD(-45.0f), DEGTORAD(5.0f) };
LimbMovementInfo CPedIK::ms_upperArmInfo = { DEGTORAD(5.0f), DEGTORAD(-120.0f), DEGTORAD(20.0f), DEGTORAD(70.0f), DEGTORAD(-70.0f), DEGTORAD(20.0f) };
LimbMovementInfo CPedIK::ms_lowerArmInfo = { DEGTORAD(60.0f), DEGTORAD(0.0f), DEGTORAD(15.0f), DEGTORAD(90.0f), DEGTORAD(-90.0f), DEGTORAD(10.0f) };

const RwV3d XaxisIK = { 1.0f, 0.0f, 0.0f};
const RwV3d YaxisIK = { 0.0f, 1.0f, 0.0f};
const RwV3d ZaxisIK = { 0.0f, 0.0f, 1.0f};

CPedIK::CPedIK(CPed *ped) : m_ped(ped)
{
	assert(ped != nil);
	m_flags = 0;
	m_headOrient.yaw = 0.0f;
	m_headOrient.pitch = 0.0f;
	m_torsoOrient.yaw = 0.0f;
	m_torsoOrient.pitch = 0.0f;
	m_upperArmOrient.yaw = 0.0f;
	m_upperArmOrient.pitch = 0.0f;
	m_lowerArmOrient.yaw = 0.0f;
	m_lowerArmOrient.pitch = 0.0f;
}

inline RwMatrix*
GetBoneMatrix(CPed *ped, int32 bone)
{
	RpHAnimHierarchy *hier = GetAnimHierarchyFromSkinClump(ped->GetClump());
	int idx = RpHAnimIDGetIndex(hier, bone);
	RwMatrix *mats = RpHAnimHierarchyGetMatrixArray(hier);
	return &mats[idx];
}
inline RwMatrix*
GetComponentMatrix(CPed *ped, int32 node)
{
	return GetBoneMatrix(ped, ped->m_pFrames[node]->nodeID);
}

void
CPedIK::RotateTorso(AnimBlendFrameData *node, LimbOrientation *limb, bool changeRoll)
{
	RtQuat *q = &node->hanimFrame->q;
	RtQuatRotate(q, &XaxisIK, RADTODEG(limb->yaw), rwCOMBINEREPLACE);
	RtQuatRotate(q, &ZaxisIK, RADTODEG(limb->pitch), rwCOMBINEPRECONCAT);
	m_ped->bDontAcceptIKLookAts = true;
}

void
CPedIK::GetComponentPosition(RwV3d &pos, uint32 node)
{
	pos = GetComponentMatrix(m_ped, node)->pos;
}

LimbMoveStatus
CPedIK::MoveLimb(LimbOrientation &limb, float targetYaw, float targetPitch, LimbMovementInfo &moveInfo)
{
	// Preserve the original angular steps at 30 Hz.
	const float ticks = Max(0.0f, CTimer::GetTimeStepInSeconds()) * 30.0f;
	const float yawStep = moveInfo.yawD * ticks;
	const float pitchStep = moveInfo.pitchD * ticks;
	const float yaw = Clamp(targetYaw, moveInfo.minYaw, moveInfo.maxYaw);
	const float pitch = Clamp(targetPitch, moveInfo.minPitch, moveInfo.maxPitch);
	limb.yaw = Clamp(Clamp(yaw, limb.yaw - yawStep, limb.yaw + yawStep), moveInfo.minYaw, moveInfo.maxYaw);
	limb.pitch = Clamp(Clamp(pitch, limb.pitch - pitchStep, limb.pitch + pitchStep), moveInfo.minPitch, moveInfo.maxPitch);
	// Don't spend an extra frame closing a rounding error at the end of a step.
	if (yawStep > 0.0f && Abs(yaw - limb.yaw) < .000001f)
		limb.yaw = yaw;
	if (pitchStep > 0.0f && Abs(pitch - limb.pitch) < .000001f)
		limb.pitch = pitch;

	if ((targetYaw != yaw && limb.yaw == yaw) || (targetPitch != pitch && limb.pitch == pitch))
		return ANGLES_SET_TO_MAX;
	return limb.yaw == targetYaw && limb.pitch == targetPitch ? ANGLES_SET_EXACTLY : ONE_ANGLE_COULDNT_BE_SET_EXACTLY;
}

bool
CPedIK::RestoreGunPosn(void)
{
	LimbMoveStatus limbStatus = MoveLimb(m_torsoOrient, 0.0f, 0.0f, ms_torsoInfo);
	RotateTorso(m_ped->m_pFrames[PED_MID], &m_torsoOrient, false);
	return limbStatus == ANGLES_SET_EXACTLY;
}

bool
CPedIK::LookInDirection(float targetYaw, float targetPitch)
{
	bool success = true;
	float yaw, pitch;
	if (!(m_ped->m_pFrames[PED_HEAD]->flag & AnimBlendFrameData::IGNORE_ROTATION)) {
		m_ped->m_pFrames[PED_HEAD]->flag |= AnimBlendFrameData::IGNORE_ROTATION;
		RwMatrix *m = GetComponentMatrix(m_ped, PED_NECK);
		m_headOrient.yaw = Atan2(-m->at.y, -m->at.x);
		m_headOrient.yaw -= m_ped->m_fRotationCur;
		m_headOrient.yaw = CGeneral::LimitRadianAngle(m_headOrient.yaw);
		float up = Clamp(m->up.z, -1.0f, 1.0f);
		m_headOrient.pitch = Atan2(-up, Sqrt(1.0f - SQR(-up)));
	}

	// parent of head is neck
	RwMatrix *m = GetComponentMatrix(m_ped, PED_NECK);
	yaw = CGeneral::LimitRadianAngle(Atan2(-m->at.y, -m->at.x));
	float up = Clamp(m->up.z, -1.0f, 1.0f);
	pitch = Atan2(-up, Sqrt(1.0f - SQR(-up)));
	float headYaw = CGeneral::LimitRadianAngle(targetYaw - (yaw + m_torsoOrient.yaw));
	float headPitch = CGeneral::LimitRadianAngle(targetPitch - pitch) * Cos(Min(Abs(headYaw), HALFPI));

	LimbMoveStatus headStatus = MoveLimb(m_headOrient, headYaw, headPitch, ms_headInfo);
	if (headStatus == ANGLES_SET_TO_MAX)
		success = false;

	if (headStatus != ANGLES_SET_EXACTLY && !(m_flags & LOOKAROUND_HEAD_ONLY))
		if (MoveLimb(m_torsoOrient, CGeneral::LimitRadianAngle(targetYaw-m_ped->m_fRotationCur), targetPitch, ms_torsoInfo))
			success = true;

	// This was RotateHead
	RtQuat *q = &m_ped->m_pFrames[PED_HEAD]->hanimFrame->q;
	RtQuatRotate(q, &ZaxisIK, RADTODEG(m_headOrient.pitch), rwCOMBINEREPLACE);
	RtQuatRotate(q, &XaxisIK, RADTODEG(m_headOrient.yaw), rwCOMBINEPRECONCAT);
	m_ped->bDontAcceptIKLookAts = true;

	if (!(m_flags & LOOKAROUND_HEAD_ONLY))
		RotateTorso(m_ped->m_pFrames[PED_MID], &m_torsoOrient, false);
	return success;
}

bool
CPedIK::LookAtPosition(CVector const &pos)
{
	RwV3d *pedpos = &GetComponentMatrix(m_ped, PED_MID)->pos;
	float yawToFace = CGeneral::GetRadianAngleBetweenPoints(
		pos.x, pos.y,
		pedpos->x, pedpos->y);

	float pitchToFace = CGeneral::GetRadianAngleBetweenPoints(
		// BUG? not using pedpos here
		pos.z, (m_ped->GetPosition() - pos).Magnitude2D(),
		pedpos->z, 0.0f);

	return LookInDirection(yawToFace, pitchToFace);
}

bool
CPedIK::PointGunInDirection(float targetYaw, float targetPitch)
{
	bool result = true;
	bool armPointedToGun = false;
	targetYaw = CGeneral::LimitRadianAngle(targetYaw - m_ped->GetForward().Heading());
	m_flags &= ~GUN_POINTED_SUCCESSFULLY;
	m_flags |= LOOKAROUND_HEAD_ONLY;
	// The cop's two-handed clip already positions both wrists. Aim with the torso
	// without clearing AIMS_WITH_ARM: Attack also uses it to detect a lowered gun.
	bool useArm = (m_flags & AIMS_WITH_ARM) != 0;
	if (useArm && m_ped->m_nPedType == PEDTYPE_COP && !m_ped->bIsDucking) {
		const CWeaponInfo *weapon = m_ped->GetWeapon()->GetInfo();
		CAnimBlendAssociation *fire = RpAnimBlendClumpGetAssociation(m_ped->GetClump(), ANIM_WEAPON_FIRE_3RD);
		if (fire && fire->groupId == weapon->m_AnimToPlay && fire->blendDelta >= 0.0f && weapon->IsFlagSet(WEAPONFLAG_COP3_RD))
			useArm = false;
	}
	if (useArm) {
		armPointedToGun = PointGunInDirectionUsingArm(targetYaw, targetPitch);
		targetYaw = CGeneral::LimitRadianAngle(targetYaw - (m_upperArmOrient.yaw + m_lowerArmOrient.yaw));
	}
	if (armPointedToGun) {
		if (m_torsoOrient.yaw * m_upperArmOrient.yaw < 0.0f)
			MoveLimb(m_torsoOrient, 0.0f, m_torsoOrient.pitch, ms_torsoInfo);
	} else {
		// Unused code
		RwMatrix *matrix;
		float yaw, pitch;
		matrix = RwMatrixCreate();
		*matrix = *GetComponentMatrix(m_ped, PED_CLAVICLER);
		ExtractYawAndPitchWorld(matrix, &yaw, &pitch);
		RwMatrixDestroy(matrix);

		if (useArm) {
			if(targetPitch > 0.0f)
				targetPitch = Max(targetPitch - Abs(targetYaw), 0.0f);
			else
				targetPitch = Min(targetPitch + Abs(targetYaw), 0.0f);
		}
		LimbMoveStatus status = MoveLimb(m_torsoOrient, targetYaw, targetPitch, ms_torsoInfo);
		if (status == ANGLES_SET_TO_MAX)
			result = false;
		else if (status == ANGLES_SET_EXACTLY)
			m_flags |= GUN_POINTED_SUCCESSFULLY;
	}

	// Game uses index 2 directly, which happens to be identical to BONE_spine
#ifdef FIX_BUGS
	RwMatrix *m = GetBoneMatrix(m_ped, BONE_spine);
#else
	RpHAnimHierarchy* hier = GetAnimHierarchyFromSkinClump(m_ped->GetClump());
	RwMatrix *mats = RpHAnimHierarchyGetMatrixArray(hier);
	RwMatrix *m = &mats[2];
#endif
	RwV3d axis = { 0.0f, 0.0f, 0.0f };
	float axisangle = -CGeneral::LimitRadianAngle(Atan2(-m->at.y, -m->at.x) - m_ped->m_fRotationCur);
	axis.y = -Sin(axisangle);
	axis.z = Cos(axisangle);

	// this was RotateTorso
	RtQuat *q = &m_ped->m_pFrames[PED_MID]->hanimFrame->q;
	RtQuatRotate(q, &axis, RADTODEG(m_torsoOrient.pitch), rwCOMBINEPOSTCONCAT);
	RtQuatRotate(q, &XaxisIK, RADTODEG(m_torsoOrient.yaw), rwCOMBINEPOSTCONCAT);
	m_ped->bDontAcceptIKLookAts = true;

	return result;
}

bool
CPedIK::PointGunInDirectionUsingArm(float targetYaw, float targetPitch)
{
	bool result = false;
	RwMatrix *matrix;
	float yaw, pitch;

	float uaRoll = 45.0f;
	float handRoll = 30.0f;

	matrix = GetComponentMatrix(m_ped, PED_CLAVICLER);
	yaw = CGeneral::LimitRadianAngle(Atan2(matrix->right.y, matrix->right.x) - m_ped->m_fRotationCur);
	pitch = Atan2(matrix->up.z, Sqrt(1.0f - SQR(matrix->up.z)));

	float uaYaw, uaPitch;
	uaYaw = CGeneral::LimitRadianAngle(targetYaw - yaw - DEGTORAD(15.0f));
	uaPitch = CGeneral::LimitRadianAngle(targetPitch - pitch + DEGTORAD(10.0f));
	LimbMoveStatus uaStatus = MoveLimb(m_upperArmOrient, uaYaw, uaPitch, ms_upperArmInfo);
	float posePitch = m_upperArmOrient.pitch;
	if (uaStatus == ANGLES_SET_EXACTLY) {
		m_flags |= GUN_POINTED_SUCCESSFULLY;
		result = true;
	}

	if (uaStatus == ANGLES_SET_TO_MAX) {
		float laYaw = uaYaw - m_upperArmOrient.yaw;

		LimbMoveStatus laStatus;
		if (laYaw > 0.0f){
			float rollReduce = laYaw/DEGTORAD(30.0f);
			uaRoll *= 1.0f - Min(rollReduce, 1.0f);
			handRoll *= 1.0f - Min(rollReduce, 1.0f);

			laYaw *= 1.9f;
			laStatus = MoveLimb(m_lowerArmOrient, laYaw, 0.0f, ms_lowerArmInfo);

			// some unused statics here
			float uaPitchAmount = 1.0f - (m_lowerArmOrient.yaw + m_upperArmOrient.yaw) * 0.34f;
			float f1 = ms_upperArmInfo.maxPitch * Max(uaPitchAmount, 0.0f);
			float f2 = 0.2f*m_lowerArmOrient.yaw + m_upperArmOrient.pitch;
			posePitch = Min(f1, f2);
		}else
			laStatus = MoveLimb(m_lowerArmOrient, laYaw, 0.0f, ms_lowerArmInfo);

		if (laStatus == ANGLES_SET_EXACTLY && m_upperArmOrient.pitch == uaPitch) {
			m_flags |= GUN_POINTED_SUCCESSFULLY;
			result = true;
		}

		// game does this stupidly by going through the clump extension...
		RtQuat *q = &m_ped->m_pFrames[PED_FOREARMR]->hanimFrame->q;
		RtQuatRotate(q, &ZaxisIK, -RADTODEG(m_lowerArmOrient.yaw), rwCOMBINEREPLACE);
		RtQuatRotate(q, &XaxisIK, -RADTODEG(m_lowerArmOrient.pitch), rwCOMBINEPOSTCONCAT);
		m_ped->bDontAcceptIKLookAts = true;
	}

	RtQuat *q = &m_ped->m_pFrames[PED_UPPERARMR]->hanimFrame->q;
	RtQuatRotate(q, &XaxisIK, uaRoll, rwCOMBINEREPLACE);
	RtQuatRotate(q, &YaxisIK, -RADTODEG(posePitch), rwCOMBINEPOSTCONCAT);
	RtQuatRotate(q, &ZaxisIK, -RADTODEG(m_upperArmOrient.yaw+HALFPI), rwCOMBINEPOSTCONCAT);
	m_ped->bDontAcceptIKLookAts = true;

	q = &m_ped->m_pFrames[PED_HANDR]->hanimFrame->q;
	RtQuatRotate(q, &XaxisIK, handRoll, rwCOMBINEPRECONCAT);

	return result;
}

bool
CPedIK::PointGunAtPosition(CVector const& position)
{
	CVector startPoint;
	if (m_ped->GetWeapon()->m_eWeaponType == WEAPONTYPE_SPAS12_SHOTGUN || m_ped->GetWeapon()->m_eWeaponType == WEAPONTYPE_STUBBY_SHOTGUN)
		startPoint = m_ped->GetPosition();
	else {
		RwV3d armPos;
		GetComponentPosition(armPos, PED_UPPERARMR);
		startPoint.x = m_ped->GetPosition().x;
		startPoint.y = m_ped->GetPosition().y;
		startPoint.z = armPos.z;
	}

	return PointGunInDirection(
		CGeneral::GetRadianAngleBetweenPoints(position.x, position.y, startPoint.x, startPoint.y),
		CGeneral::GetRadianAngleBetweenPoints(position.z, Distance2D(m_ped->GetPosition(), position.x, position.y), startPoint.z, 0.0f));
}

bool
CPedIK::RestoreLookAt(void)
{
	bool result = false;
	float yaw, pitch;

	if (m_ped->m_pFrames[PED_HEAD]->flag & AnimBlendFrameData::IGNORE_ROTATION) {
		m_ped->m_pFrames[PED_HEAD]->flag &= (~AnimBlendFrameData::IGNORE_ROTATION);
	} else {
		ExtractYawAndPitchLocalSkinned(m_ped->m_pFrames[PED_HEAD], &yaw, &pitch);
		if (MoveLimb(m_headOrient, yaw, pitch, ms_headRestoreInfo) == ANGLES_SET_EXACTLY)
			result = true;
	}

	// This was RotateHead
	RtQuat *q = &m_ped->m_pFrames[PED_HEAD]->hanimFrame->q;
	RtQuatRotate(q, &XaxisIK, RADTODEG(m_headOrient.yaw), rwCOMBINEREPLACE);
	RtQuatRotate(q, &ZaxisIK, RADTODEG(m_headOrient.pitch), rwCOMBINEPRECONCAT);
	m_ped->bDontAcceptIKLookAts = true;

	if (!(m_flags & LOOKAROUND_HEAD_ONLY))
		MoveLimb(m_torsoOrient, 0.0f, 0.0f, ms_torsoInfo);
	if (!(m_flags & LOOKAROUND_HEAD_ONLY))
		RotateTorso(m_ped->m_pFrames[PED_MID], &m_torsoOrient, false);
	return result;
}

void
CPedIK::ExtractYawAndPitchWorld(RwMatrix *mat, float *yaw, float *pitch)
{
	float f = Clamp(DotProduct(mat->up, CVector(0.0f, 1.0f, 0.0f)), -1.0f, 1.0f);
	*yaw = Acos(f);
	if (mat->up.x > 0.0f) *yaw = -*yaw;

	f = Clamp(DotProduct(mat->right, CVector(0.0f, 0.0f, 1.0f)), -1.0f, 1.0f);
	*pitch = Acos(f);
	if (mat->up.z > 0.0f) *pitch = -*pitch;
}

void
CPedIK::ExtractYawAndPitchLocal(RwMatrix *mat, float *yaw, float *pitch)
{
	float f = Clamp(DotProduct(mat->at, CVector(0.0f, 0.0f, 1.0f)), -1.0f, 1.0f);
	*yaw = Acos(f);
	if (mat->at.y > 0.0f) *yaw = -*yaw;

	f = Clamp(DotProduct(mat->right, CVector(1.0f, 0.0f, 0.0f)), -1.0f, 1.0f);
	*pitch = Acos(f);
	if (mat->up.x > 0.0f) *pitch = -*pitch;
}

void
CPedIK::ExtractYawAndPitchLocalSkinned(AnimBlendFrameData *node, float *yaw, float *pitch)
{
	RwMatrix *mat = RwMatrixCreate();
	RtQuatConvertToMatrix(&node->hanimFrame->q, mat);
	ExtractYawAndPitchLocal(mat, yaw, pitch);
	RwMatrixDestroy(mat);
}

#ifdef MODERN_TPS_COMBAT
namespace {
struct PoseOffset
{
	CVector position = {0, 0, 0};
	CVector angles = {0, 0, 0};
};

struct SupportPose
{
	PoseOffset right, model;
	CVector palm;     // Contact point in the installed weapon model's local space.
	CVector wrist;    // Degrees relative to the animated left wrist.
};

enum SupportMode
{
	SUPPORT_CARRY_AND_AIM,
	SUPPORT_HYBRID,
	SUPPORT_SINGLE,
	SUPPORT_SINGLE_AIM,
	SUPPORT_MELEE_READY
};

struct SupportProfile
{
	eWeaponType weapon;
	const char *name;
	SupportMode mode;
	SupportPose carry;
	SupportPose aim;
};

// The replacement DFFs in gta3.img do not share the original models' origins.
SupportProfile SupportAt(eWeaponType weapon, const char *name, const CVector &carry, const CVector &aim)
{
	return {weapon, name, SUPPORT_CARRY_AND_AIM, {{}, {}, carry, {0, 0, 0}}, {{}, {}, aim, {0, 0, 0}}};
}

SupportProfile SupportAt(eWeaponType weapon, const char *name, SupportMode mode, const CVector &point)
{
	SupportProfile profile = SupportAt(weapon, name, point, point);
	profile.mode = mode;
	return profile;
}

bool HasAimPose(SupportMode mode)
{
	return mode != SUPPORT_MELEE_READY && mode != SUPPORT_SINGLE;
}

bool UsesLeftHand(SupportMode mode, bool aiming)
{
	return mode == SUPPORT_CARRY_AND_AIM || mode == SUPPORT_MELEE_READY ||
		(mode == SUPPORT_HYBRID && aiming);
}

// Neutral single-hand offsets leave the stock animation untouched.
const SupportProfile defaultSupportProfiles[] = {
	SupportAt(WEAPONTYPE_M249, "M249", {0.378f, 0.011f, 0.069f}, {0.420f, 0.011f, 0.078f}),
	SupportAt(WEAPONTYPE_M16A1, "M16A1", {0.431f, 0.012f, 0.104f}, {0.474f, 0.012f, 0.106f}),
	SupportAt(WEAPONTYPE_M4, "M4", {0.355f, 0.005f, 0.095f}, {0.397f, 0.003f, 0.099f}),
	SupportAt(WEAPONTYPE_RUGER, "Ruger", {0.348f, 0.003f, 0.075f}, {0.391f, 0.000f, 0.079f}),
	SupportAt(WEAPONTYPE_SHOTGUN, "Shotgun", {0.377f, -0.003f, 0.084f}, {0.419f, -0.010f, 0.089f}),
	SupportAt(WEAPONTYPE_SPAS12_SHOTGUN, "SPAS-12", {0.422f, 0.002f, 0.110f}, {0.468f, -0.007f, 0.111f}),
	SupportAt(WEAPONTYPE_STUBBY_SHOTGUN, "Stubby", {0.414f, -0.003f, 0.067f}, {0.444f, -0.006f, 0.074f}),
	SupportAt(WEAPONTYPE_SNIPERRIFLE, "Sniper", {0.380f, -0.006f, 0.088f}, {0.391f, -0.005f, 0.090f}),
	SupportAt(WEAPONTYPE_LASERSCOPE, "Laser Scope", {0.363f, -0.008f, 0.094f}, {0.394f, -0.023f, 0.095f}),
	SupportAt(WEAPONTYPE_M60, "M60", {0.403f, 0.006f, 0.080f}, {0.450f, 0.016f, 0.075f}),
	SupportAt(WEAPONTYPE_MINIGUN, "Minigun", SUPPORT_CARRY_AND_AIM, {0.252f, 0.050f, 0.189f}),
	SupportAt(WEAPONTYPE_FLAMETHROWER, "Flamethrower", SUPPORT_CARRY_AND_AIM, {0.438f, 0.105f, 0.200f}),
	SupportAt(WEAPONTYPE_ROCKETLAUNCHER, "Rocket Launcher", {0.327f, 0.038f, 0.077f}, {0.403f, 0.041f, 0.056f}),
	SupportAt(WEAPONTYPE_CHAINSAW, "Chainsaw", SUPPORT_CARRY_AND_AIM, {0.233f, 0.087f, 0.165f}),
	SupportAt(WEAPONTYPE_CAMERA, "Camera", SUPPORT_CARRY_AND_AIM, {0.050f, 0.150f, -0.018f}),
	SupportAt(WEAPONTYPE_COLT45, "Colt45", SUPPORT_HYBRID, {0.030f, 0.039f, -0.032f}),
	SupportAt(WEAPONTYPE_PYTHON, "Python", SUPPORT_HYBRID, {0.045f, 0.046f, -0.031f}),
	SupportAt(WEAPONTYPE_MP5, "MP5", SUPPORT_HYBRID, {0.362f, 0.002f, 0.143f}),
	SupportAt(WEAPONTYPE_TEC9, "Tec9", SUPPORT_HYBRID, {0.174f, 0.041f, -0.025f}),
	SupportAt(WEAPONTYPE_SILENCED_INGRAM, "Silenced Ingram", SUPPORT_HYBRID, {0.157f, 0.040f, 0.075f}),
	SupportAt(WEAPONTYPE_BASEBALLBAT, "Baseball Bat", SUPPORT_MELEE_READY, {0.075f, 0.027f, -0.112f}),
	SupportAt(WEAPONTYPE_KATANA, "Katana", SUPPORT_MELEE_READY, {0.074f, 0.012f, -0.122f}),
	SupportAt(WEAPONTYPE_GOLFCLUB, "Golf Club", SUPPORT_MELEE_READY, {0.052f, 0.030f, -0.086f}),
	SupportAt(WEAPONTYPE_UZI, "Uzi", SUPPORT_SINGLE_AIM, {0, 0, 0}),
	SupportAt(WEAPONTYPE_BRASSKNUCKLE, "Brass Knuckles", SUPPORT_SINGLE, {0, 0, 0}),
	SupportAt(WEAPONTYPE_SCREWDRIVER, "Screwdriver", SUPPORT_SINGLE, {0, 0, 0}),
	SupportAt(WEAPONTYPE_NIGHTSTICK, "Nightstick", SUPPORT_SINGLE, {0, 0, 0}),
	SupportAt(WEAPONTYPE_KNIFE, "Knife", SUPPORT_SINGLE, {0, 0, 0}),
	SupportAt(WEAPONTYPE_HAMMER, "Hammer", SUPPORT_SINGLE, {0, 0, 0}),
	SupportAt(WEAPONTYPE_CLEAVER, "Cleaver", SUPPORT_SINGLE, {0, 0, 0}),
	SupportAt(WEAPONTYPE_MACHETE, "Machete", SUPPORT_SINGLE, {0, 0, 0}),
	SupportAt(WEAPONTYPE_GRENADE, "Grenade", SUPPORT_SINGLE, {0, 0, 0}),
	SupportAt(WEAPONTYPE_DETONATOR_GRENADE, "Remote Grenade", SUPPORT_SINGLE, {0, 0, 0}),
	SupportAt(WEAPONTYPE_TEARGAS, "Tear Gas", SUPPORT_SINGLE, {0, 0, 0}),
	SupportAt(WEAPONTYPE_MOLOTOV, "Molotov", SUPPORT_SINGLE, {0, 0, 0}),
	SupportAt(WEAPONTYPE_DETONATOR, "Detonator", SUPPORT_SINGLE, {0, 0, 0})
};

static_assert(ARRAY_SIZE(defaultSupportProfiles) == WEAPONTYPE_NUM_VALID - 3, "Missing handheld profile");

using PoseTable = std::array<SupportProfile, ARRAY_SIZE(defaultSupportProfiles)>;

PoseTable MakeDefaultPoseTable()
{
	PoseTable profiles;
	for (size_t i = 0; i < profiles.size(); ++i)
		profiles[i] = defaultSupportProfiles[i];
	return profiles;
}

PoseTable supportProfiles = MakeDefaultPoseTable();

const SupportProfile *FindSupportProfile(eWeaponType type)
{
	for (const SupportProfile &profile : supportProfiles)
		if (profile.weapon == type)
			return &profile;
	return nil;
}

struct PoseSettings {
	int8 npcSupport = 1;
	float npcRange = 25.0f;
	float bodyLimit = 0.0f;
	float pumpTravel = 0.065f;
};
PoseSettings settings, publishedSettings;
int8 supportPoseEnabled = 1;
int8 carryClearanceEnabled = 1;
int8 rightGripPilotEnabled = 1;
bool supportPreviewAimHeld = false;
bool supportPreviewFireHeld = false;
bool supportPreviewTps = false;
bool supportPreviewAimPose = false;

struct GripPilotProfile
{
	CVector grip;
	CVector muzzle;
	float maxShift;
};

// Vertex/triangle pairs from the calibrated replacement pack, indexed by
// default.ide model ID. An unknown mesh retains the original game transform.
bool MatchesPoseMesh(CPed &ped)
{
	if (IsExtendedWeaponType(ped.GetWeapon()->m_eWeaponType))
		return true;
	static const struct { int vertices, triangles; } meshes[] = {
		{2026,2592}, {1393,410}, {760,1036}, {1282,1610}, {3156,2162}, {3456,1152}, // 259..264
		{1542,1495}, {5274,1758}, {3873,2446}, {7126,7564}, {40198,12220},
		{1670,2353}, {3275,3477}, {2185,1833}, {0,0}, {6154,7916}, // 270..274
		{6775,5802}, {10110,11188}, {18982,12630}, {9295,8841}, {43215,27320},
		{16639,21013}, {8642,11246}, {22129,24646}, {5602,3642}, {10747,13523}, // 280..284
		{12461,18026}, {35526,18260}, {7286,8234}, {12621,10555}, {29977,28395},
		{15208,12514}, {2059,1216}, {12597,16396}
	};
	const int index = ped.m_wepModelID - 259;
	if (index < 0 || index >= int(ARRAY_SIZE(meshes)) || !ped.m_pWeaponModel)
		return false;
	const RpGeometry *geo = RpAtomicGetGeometry(ped.m_pWeaponModel);
	return geo && RpGeometryGetNumVertices(geo) == meshes[index].vertices &&
		RpGeometryGetNumTriangles(geo) == meshes[index].triangles;
}

const GripPilotProfile *FindGripPilot(eWeaponType weapon)
{
	// Measured from the running game's XM177 and M37 model meshes.
	static const GripPilotProfile m4 = {{0.024f, 0.030f, -0.043f}, {0.627f, -0.019f, 0.138f}, 0.025f};
	static const GripPilotProfile stubby = {{0.056f, 0.036f, -0.041f}, {0.573f, -0.020f, 0.195f}, 0.030f};
	if (weapon == WEAPONTYPE_M4)
		return &m4;
	if (weapon == WEAPONTYPE_STUBBY_SHOTGUN)
		return &stubby;
	return nil;
}

struct CarryContact
{
	CVector local;
	float radius;
};

// Probes measured from the installed DFFs: stock, receiver and the lower box/magazine.
// Use several box probes because the M249's lower mesh reaches across the centerline.
const CarryContact carryContacts[][5] = {
	{
		{{-0.230f, 0.044f, 0.051f}, 0.045f}, {{0.114f, 0.016f, 0.111f}, 0.049f},
		{{0.116f, -0.044f, -0.030f}, 0.040f}, {{0.129f, 0.059f, -0.027f}, 0.039f},
		{{0.198f, 0.014f, -0.035f}, 0.041f}
	},
	{
		{{-0.236f, 0.064f, 0.049f}, 0.049f}, {{-0.136f, 0.053f, 0.094f}, 0.026f},
		{{0.066f, 0.041f, 0.122f}, 0.039f}, {{0.178f, 0.027f, 0.122f}, 0.038f},
		{{0.191f, 0.037f, -0.055f}, 0.041f}
	}
};

// Unit shortest-arc quaternion. Rotate vectors directly to avoid converting bone matrices back to quaternions.
struct SupportArc
{
	CVector axis;
	float real;

	bool Set(const CVector &from, const CVector &to)
	{
		const float product = Sqrt(from.MagnitudeSqr() * to.MagnitudeSqr());
		real = product + DotProduct(from, to);
		if (product < 0.00001f || real < product * 0.01f)
			return false;
		axis = CrossProduct(from, to);
		const float invLength = 1.0f / Sqrt(axis.MagnitudeSqr() + real * real);
		axis *= invLength;
		real *= invLength;
		return true;
	}

	CVector Rotate(const CVector &v) const
	{
		const CVector twiceCross = 2.0f * CrossProduct(axis, v);
		return v + real * twiceCross + CrossProduct(axis, twiceCross);
	}
};

void RotateSupportBone(RwMatrix &bone, const SupportArc &arc, const CVector &position)
{
	bone.right = arc.Rotate(bone.right);
	bone.up = arc.Rotate(bone.up);
	bone.at = arc.Rotate(bone.at);
	bone.pos = position;
	RwMatrixUpdate(&bone);
}

CVector SupportTransformVector(const RwMatrix &matrix, const CVector &local)
{
	return CVector(matrix.right) * local.x + CVector(matrix.up) * local.y + CVector(matrix.at) * local.z;
}

bool FitArmToWrist(RwMatrix (&arm)[4], const CVector &target, const RwMatrix &wrist, bool requireReach = false,
	RwMatrix *transported = nil)
{
	const RwMatrix animatedHand = arm[2];
	const CVector shoulder = arm[0].pos;
	const CVector upper = CVector(arm[1].pos) - shoulder;
	const CVector lower = CVector(animatedHand.pos) - CVector(arm[1].pos);
	const CVector fingers = CVector(arm[3].pos) - CVector(animatedHand.pos);
	const CVector reach = target - shoulder;
	const float distance = reach.Magnitude();
	const float upperLength = upper.Magnitude();
	const float lowerLength = lower.Magnitude();
	if (distance < 0.001f || upperLength < 0.01f || lowerLength < 0.01f)
		return false;

	const CVector direction = reach * (1.0f / distance);
	// Transport the animated bend plane instead of projecting an unrotated elbow
	// onto the new reach (which can flip sides as the hand crosses the chest).
	SupportArc plane;
	if (!plane.Set(upper + lower, reach))
		return false;
	const CVector reference = plane.Rotate(upper);
	CVector pole = reference - direction * DotProduct(reference, direction);
	const float poleLength = pole.Magnitude();
	if (poleLength < 0.01f)
		return false;
	pole *= 1.0f / poleLength;
	const float length = Clamp(distance, Abs(upperLength - lowerLength) + 0.003f,
		upperLength + lowerLength - 0.003f);
	const float along = (sq(upperLength) - sq(lowerLength) + sq(length)) / (2.0f * length);
	const CVector wristPosition = shoulder + direction * length;
	if (requireReach && (wristPosition - target).MagnitudeSqr() > sq(0.001f))
		return false;
	const CVector newUpper = direction * along + pole * Sqrt(Max(0.0f, sq(upperLength) - sq(along)));
	const CVector newLower = direction * length - newUpper;
	SupportArc upperArc, lowerArc;
	if (!upperArc.Set(upper, newUpper) || !lowerArc.Set(upperArc.Rotate(lower), newLower))
		return false;

	if (transported) {
		*transported = animatedHand;
		RotateSupportBone(*transported, upperArc, wristPosition);
		RotateSupportBone(*transported, lowerArc, wristPosition);
		return true;
	}

	RotateSupportBone(arm[0], upperArc, shoulder);
	RotateSupportBone(arm[1], upperArc, shoulder + newUpper);
	RotateSupportBone(arm[1], lowerArc, shoulder + newUpper);
	const auto rotateWithWrist = [&](const CVector &v) {
		return SupportTransformVector(wrist, CVector(DotProduct(animatedHand.right, v),
			DotProduct(animatedHand.up, v), DotProduct(animatedHand.at, v)));
	};
	RwMatrix &finger = arm[3];
	finger.right = rotateWithWrist(finger.right);
	finger.up = rotateWithWrist(finger.up);
	finger.at = rotateWithWrist(finger.at);
	finger.pos = wristPosition + rotateWithWrist(fingers);
	RwMatrixUpdate(&finger);
	arm[2].right = wrist.right;
	arm[2].up = wrist.up;
	arm[2].at = wrist.at;
	arm[2].pos = wristPosition;
	RwMatrixUpdate(&arm[2]);
	return true;
}

CVector SupportPalm(const RwMatrix (&arm)[4])
{
	return CVector(arm[2].pos) + 0.60f * (CVector(arm[3].pos) - CVector(arm[2].pos));
}

bool FitSupportArm(RwMatrix (&arm)[4], const RwMatrix &weapon, const SupportPose &pose, float weight,
	float correctionLimit = 0.32f)
{
	const RwMatrix &animatedHand = arm[2];
	const CVector fingers = CVector(arm[3].pos) - CVector(animatedHand.pos);
	const CVector fingersLocal(DotProduct(animatedHand.right, fingers), DotProduct(animatedHand.up, fingers),
		DotProduct(animatedHand.at, fingers));
	const CVector targetPalm = CVector(weapon.pos) + SupportTransformVector(weapon, pose.palm);
	const float correction = (targetPalm - SupportPalm(arm)).Magnitude();
	// Bad calibration or an incompatible pose should fade out rather than drag the arm across the body.
	weight *= Clamp((correctionLimit - correction) / 0.10f, 0.0f, 1.0f);
	if (weight <= 0.0f)
		return false;
	CMatrix wristOffset;
	wristOffset.SetRotate(DEGTORAD(pose.wrist.x * weight), DEGTORAD(pose.wrist.y * weight),
		DEGTORAD(pose.wrist.z * weight));
	// The palm anchor is not the wrist pivot. Refine the pivot using the transported
	// hand frame, always starting from the same unmodified animation.
	RwMatrix basis = animatedHand, wrist = animatedHand;
	CVector target = animatedHand.pos;
	for (int pass = 0; pass < 3; ++pass) {
		wrist.right = SupportTransformVector(basis, wristOffset.GetRight());
		wrist.up = SupportTransformVector(basis, wristOffset.GetForward());
		wrist.at = SupportTransformVector(basis, wristOffset.GetUp());
		const CVector desired = targetPalm - SupportTransformVector(wrist, fingersLocal * 0.60f);
		target = CVector(animatedHand.pos) + weight * (desired - CVector(animatedHand.pos));
		if (pass == 2 || (target - CVector(basis.pos)).MagnitudeSqr() < sq(0.001f))
			break;
		if (!FitArmToWrist(arm, target, wrist, false, &basis))
			return false;
	}
	return FitArmToWrist(arm, target, wrist);
}

struct RenderArm
{
	int32 indices[4];
	RwMatrix original[4];
	RwMatrix solved[4];

	bool Read(RpHAnimHierarchy *hier, const RwMatrix *matrices, const int32 (&tags)[4])
	{
		for (size_t i = 0; i < ARRAY_SIZE(indices); ++i) {
			indices[i] = RpHAnimIDGetIndex(hier, tags[i]);
			if (indices[i] < 0 || indices[i] >= hier->numNodes)
				return false;
			original[i] = solved[i] = matrices[indices[i]];
		}
		return true;
	}

	void Write(RwMatrix *matrices, bool restore) const
	{
		for (size_t i = 0; i < ARRAY_SIZE(indices); ++i)
			matrices[indices[i]] = restore ? original[i] : solved[i];
	}
};

SupportArc SupportRotation(const CVector &axis, float angle)
{
	return {axis * Sin(angle * 0.5f), Cos(angle * 0.5f)};
}

// Swing/twist decomposition of child * parent^T. The vector part of the
// quaternion projected onto the bone axis excludes ordinary elbow flexion.
struct SkinFrame {
	CVector v[3];
	bool Read(const RwMatrix &bone, const RwMatrix &bind)
	{
		v[0] = SupportTransformVector(bone, bind.right);
		v[1] = SupportTransformVector(bone, bind.up);
		v[2] = SupportTransformVector(bone, bind.at);
		for (const CVector &axis : v)
			if (!(Abs(axis.MagnitudeSqr() - 1.0f) < 0.02f))
				return false;
		return true;
	}
	SkinFrame Rotated(const SupportArc &arc) const
	{
		return {{arc.Rotate(v[0]), arc.Rotate(v[1]), arc.Rotate(v[2])}};
	}
};

float SkinTwist(const SkinFrame &parent, const SkinFrame &child, const CVector &axis)
{
	float trace = 1.0f;
	CVector skew(0, 0, 0);
	for (int i = 0; i < 3; ++i) {
		trace += DotProduct(parent.v[i], child.v[i]);
		skew += CrossProduct(parent.v[i], child.v[i]);
	}
	const float projected = DotProduct(skew, axis);
	if (trace < 0.00001f && Abs(projected) < 0.00001f) {
		// At pi the skew vanishes for both pure bend and pure twist.
		float axial = 0.0f;
		for (int i = 0; i < 3; ++i)
			axial += DotProduct(axis, parent.v[i]) * DotProduct(axis, child.v[i]);
		return axial > -0.999f ? DEGTORAD(180.0f) : 0.0f;
	}
	return 2.0f * Atan2(projected, Max(0.0f, trace));
}

void BalanceSkinRoll(RenderArm &arm, const RwMatrix *inverseBind, int count,
	const RwMatrix *matrices, int clavicle)
{
	if (!inverseBind || !matrices || clavicle < 0 || clavicle >= count)
		return;
	SkinFrame shoulder, skin[3];
	if (!shoulder.Read(matrices[clavicle], inverseBind[clavicle]))
		return;
	for (int i = 0; i < 3; ++i) {
		const int index = arm.indices[i];
		if (index < 0 || index >= count || !skin[i].Read(arm.solved[i], inverseBind[index]))
			return;
	}
	CVector upper = CVector(arm.solved[1].pos) - CVector(arm.solved[0].pos);
	CVector lower = CVector(arm.solved[2].pos) - CVector(arm.solved[1].pos);
	if (upper.MagnitudeSqr() < sq(0.01f) || lower.MagnitudeSqr() < sq(0.01f))
		return;
	upper.Normalise();
	lower.Normalise();
	const float a = SkinTwist(shoulder, skin[0], upper);
	const float b = SkinTwist(skin[0], skin[1], lower);
	const float c = SkinTwist(skin[1], skin[2], lower);
	const float worst = Max(Abs(a), Max(Abs(b), Abs(c)));
	const float fade = Clamp((worst - DEGTORAD(45.0f)) / DEGTORAD(20.0f), 0.0f, 1.0f);
	if (fade <= 0.0f)
		return;

	// Aim for 28/42/30, but verify on the actual bind pose: the two bone
	// axes are not parallel and a nominal improvement can worsen the elbow.
	const auto cost = [](float x, float y, float z) {
		return sq(x) + sq(y) + sq(z) + 3.0f * sq(Max(0.0f, Abs(x) - DEGTORAD(55.0f)))
			+ 2.0f * sq(Max(Abs(x), Max(Abs(y), Abs(z))));
	};
	float best = cost(a, b, c), bestUpper = 0.0f, bestLower = 0.0f;
	const float total = a + b + c;
	const float du = Clamp(0.28f * total - a, -DEGTORAD(55.0f), DEGTORAD(55.0f)) * fade;
	const float dl = Clamp(c - 0.30f * total, -DEGTORAD(95.0f), DEGTORAD(95.0f)) * fade;
	for (float u : {du, du * 0.5f, 0.0f}) {
		const SkinFrame up = skin[0].Rotated(SupportRotation(upper, u));
		const float x = SkinTwist(shoulder, up, upper);
		for (float l : {dl, dl * 0.5f, 0.0f}) {
			const SkinFrame fore = skin[1].Rotated(SupportRotation(lower, l));
			const float y = SkinTwist(up, fore, lower);
			const float z = SkinTwist(fore, skin[2], lower);
			const float score = cost(x, y, z);
			if (score < best && Max(Abs(x), Max(Abs(y), Abs(z))) <= worst) {
				best = score;
				bestUpper = u;
				bestLower = l;
			}
		}
	}
	// Axial rotations only: never rewrite the solved hand or fingers.
	if (bestUpper != 0.0f)
		RotateSupportBone(arm.solved[0], SupportRotation(upper, bestUpper), arm.solved[0].pos);
	if (bestLower != 0.0f)
		RotateSupportBone(arm.solved[1], SupportRotation(lower, bestLower), arm.solved[1].pos);
}

struct WeaponSupportFit
{
	RwMatrix weapon;
	RwMatrix *matrices;
	RenderArm left;
	RenderArm right;
	bool leftArmMoved = false;
	bool rightArmMoved = false;
	bool gripAdjusted = false;
	bool pilotCommitted = false;
	CVector palmTarget = CVector(0,0,0);
};

CVector GetPilotPalmOffset(CPed &ped, const RwMatrix &hand, const CVector &wristToFinger)
{
	// Player outfits share the same hand skeleton. Changing only the mesh
	// (including its vertex count) must not shift the calibrated palm.
	if (ped.IsPlayer())
		return SupportTransformVector(hand, CVector(0.035f, 0.051f, 0.035f));
	return 0.42f * wristToFinger;
}

bool FitCoupledGrip(const GripPilotProfile &profile, const CVector &palmOffset, const SupportPose &pose,
	WeaponSupportFit &fit)
{
	const RwMatrix &hand = fit.weapon;
	const CVector shift = palmOffset - SupportTransformVector(hand, profile.grip);
	const float shiftLength = shift.Magnitude();
	if (shiftLength < 0.002f || shiftLength > 0.15f)
		return false;

	const CVector oldTarget = CVector(hand.pos) + SupportTransformVector(hand, pose.palm);
	const float oldGap = (SupportPalm(fit.left.solved) - oldTarget).Magnitude();
	if (oldGap > 0.020f)
		return false;
	const float maximumGap = Min(oldGap + 0.003f, 0.020f);
	const float boundedShift = Min(profile.maxShift, shiftLength);
	const float fractions[] = {1.0f, 0.5f, 0.25f};
	for (float fraction : fractions) {
		const float step = boundedShift * fraction;
		if (step < 0.002f)
			break;
		RwMatrix candidate = hand;
		candidate.pos = CVector(hand.pos) + shift * (step / shiftLength);
		RwMatrix left[4] = {fit.left.original[0], fit.left.original[1], fit.left.original[2], fit.left.original[3]};
		if (!FitSupportArm(left, candidate, pose, 1.0f))
			continue;

		const CVector newTarget = CVector(candidate.pos) + SupportTransformVector(candidate, pose.palm);
		if ((SupportPalm(left) - newTarget).MagnitudeSqr() > sq(maximumGap)
			|| (CVector(left[1].pos) - CVector(fit.left.solved[1].pos)).MagnitudeSqr() > sq(0.035f)
			|| (CVector(left[2].pos) - CVector(fit.left.solved[2].pos)).MagnitudeSqr() > sq(0.035f))
			continue;

		// Commit the weapon and the supported left arm together. Rejection leaves both untouched.
		fit.weapon = candidate;
		for (size_t i = 0; i < ARRAY_SIZE(left); ++i)
			fit.left.solved[i] = left[i];
		return true;
	}
	return false;
}

float CarryOverlap(const CarryContact (&contacts)[5], const RwMatrix &weapon, const CVector &pelvis,
	const CVector &spine, CVector *separation = nil)
{
	const CVector trunk = spine - pelvis;
	const float trunkLengthSq = trunk.MagnitudeSqr();
	if (trunkLengthSq < sq(0.10f))
		return 0.0f;
	float score = 0.0f;
	for (const CarryContact &contact : contacts) {
		const CVector fromPelvis = CVector(weapon.pos) + SupportTransformVector(weapon, contact.local) - pelvis;
		const float along = Clamp(DotProduct(fromPelvis, trunk) / trunkLengthSq, 0.0f, 1.0f);
		const CVector radial = fromPelvis - trunk * along;
		const float distance = radial.Magnitude();
		const float bodyRadius = 0.120f + 0.025f * along;
		const float depth = Max(0.0f, bodyRadius + contact.radius - distance);
		score += sq(depth);
		if (separation && distance > 0.001f)
			*separation += radial * (depth / distance);
	}
	return Sqrt(score);
}

bool FitCarryClearance(CPed &ped, RpHAnimHierarchy *hier, const RwMatrix *matrices, int profileIndex,
	const SupportPose &pose, RenderArm &left, RenderArm &right, RwMatrix &weapon)
{
	const int32 hips = RpHAnimIDGetIndex(hier, BONE_pelvis);
	const int32 chest = RpHAnimIDGetIndex(hier, BONE_spine1);
	if (hips < 0 || hips >= hier->numNodes || chest < 0 || chest >= hier->numNodes)
		return false;
	const CVector pelvis = CVector(matrices[hips].pos) + CVector(0.0f, 0.0f, 0.055f);
	const CVector spine = CVector(matrices[chest].pos) + CVector(0.0f, 0.0f, 0.045f);
	const CarryContact (&contacts)[5] = carryContacts[profileIndex];
	CVector separation(0.0f, 0.0f, 0.0f);
	const float overlap = CarryOverlap(contacts, weapon, pelvis, spine, &separation);
	const float pushLimit = profileIndex == 0 ? 0.070f : 0.060f;
	const float push = Clamp(overlap - 0.004f, 0.0f, pushLimit);
	if (push < 0.001f)
		return false;

	const int32 rightTags[] = {BONE_r_upperarm, BONE_r_forearm, BONE_r_hand, BONE_r_finger};
	if (!right.Read(hier, matrices, rightTags))
		return false;
	CVector forward(ped.GetForward().x, ped.GetForward().y, 0.0f);
	if (forward.MagnitudeSqr() < 0.01f)
		return false;
	forward.Normalise();

	const CVector rightward(forward.y, -forward.x, 0.0f);
	// Prefer the measured separation, but never pull the weapon backward through the torso.
	const float sideways = DotProduct(separation, rightward);
	const float forwardDepth = Max(0.0f, DotProduct(separation, forward));
	CVector preferred = forward * (forwardDepth + 0.005f) + rightward * sideways;
	preferred.Normalise();
	const CVector directions[] = {preferred, forward, rightward, -1.0f * rightward};
	const float steps[] = {push, push * 0.5f};
	float bestScore = overlap;
	bool fitted = false;
	for (const CVector &direction : directions) {
		for (float step : steps) {
			RwMatrix movedWeapon = weapon;
			const CVector target = CVector(weapon.pos) + direction * step;
			movedWeapon.pos = target;
			// Prefer a smaller movement if it clears about as much as a larger one.
			const float score = CarryOverlap(contacts, movedWeapon, pelvis, spine) + step * 0.15f;
			if (score >= bestScore)
				continue;

			RwMatrix fittedRight[4] = {right.original[0], right.original[1], right.original[2], right.original[3]};
			if (!FitArmToWrist(fittedRight, target, right.original[2], true))
				continue;
			movedWeapon = fittedRight[2];

			RwMatrix fittedLeft[4] = {left.original[0], left.original[1], left.original[2], left.original[3]};
			const CVector palmTarget = CVector(movedWeapon.pos) + SupportTransformVector(movedWeapon, pose.palm);
			if (!FitSupportArm(fittedLeft, movedWeapon, pose, 1.0f)
				|| (SupportPalm(fittedLeft) - palmTarget).MagnitudeSqr() > sq(0.035f))
				continue;

			for (size_t i = 0; i < ARRAY_SIZE(left.solved); ++i) {
				left.solved[i] = fittedLeft[i];
				right.solved[i] = fittedRight[i];
			}
			bestScore = score;
			fitted = true;
		}
	}
	if (fitted)
		weapon = right.solved[2];
	return fitted;
}

void OffsetFrame(RwMatrix &frame, const PoseOffset &offset, float weight)
{
	const RwMatrix base = frame;
	CMatrix rotation;
	rotation.SetRotate(DEGTORAD(offset.angles.x * weight), DEGTORAD(offset.angles.y * weight),
		DEGTORAD(offset.angles.z * weight));
	frame.pos = CVector(base.pos) + SupportTransformVector(base, offset.position * weight);
	frame.right = SupportTransformVector(base, rotation.GetRight());
	frame.up = SupportTransformVector(base, rotation.GetForward());
	frame.at = SupportTransformVector(base, rotation.GetUp());
	RwMatrixUpdate(&frame);
}

// Cache only mesh-local data. Animated body segments are sampled afresh for each draw.
struct PoseBounds {
	const RpGeometry *geometry;
	const RwV3d *vertices;
	int32 count;
	CarryContact probes[4];
};
PoseBounds poseBounds[WEAPONTYPE_NUM_VALID];

const CarryContact *MeshProbes(CPed &ped)
{
	RpGeometry *geo = RpAtomicGetGeometry(ped.m_pWeaponModel);
	if (!geo || !RpGeometryGetNumMorphTargets(geo))
		return nil;
	const int32 count = RpGeometryGetNumVertices(geo);
	const RwV3d *vertices = RpMorphTargetGetVertices(RpGeometryGetMorphTarget(geo, 0));
	if (!vertices || count < 2)
		return nil;
	PoseBounds &entry = poseBounds[WeaponTypeToIndex(ped.GetWeapon()->m_eWeaponType)];
	if (entry.geometry == geo && entry.vertices == vertices && entry.count == count)
		return entry.probes;
	CVector lo = vertices[0], hi = lo;
	for (int32 i = 1; i < count; ++i) {
		const RwV3d &v = vertices[i];
		lo.x = Min(lo.x, v.x); hi.x = Max(hi.x, v.x);
		lo.y = Min(lo.y, v.y); hi.y = Max(hi.y, v.y);
		lo.z = Min(lo.z, v.z); hi.z = Max(hi.z, v.z);
	}
	const CVector size = hi - lo;
	if (!(size.MagnitudeSqr() > 0.001f && size.MagnitudeSqr() < 16.0f))
		return nil;
	const int axis = size.x >= Max(size.y, size.z) ? 0 : size.y >= size.z ? 1 : 2;
	const float length = axis == 0 ? size.x : axis == 1 ? size.y : size.z;
	const CVector unit = axis == 0 ? CVector(1,0,0) : axis == 1 ? CVector(0,1,0) : CVector(0,0,1);
	const float radius = Clamp((size.x + size.y + size.z - length) * 0.20f, 0.015f, 0.080f);
	for (int i = 0; i < 4; ++i)
		entry.probes[i] = {(lo + hi) * 0.5f + unit * (length * (i - 1.5f) * 0.25f), radius};
	entry.geometry = geo;
	entry.count = count;
	entry.vertices = vertices;
	return entry.probes;
}

struct BodySegment {
	CVector start, axis;
	float invLengthSq, radius;
};

float BodyOverlap(const BodySegment (&body)[4], const CarryContact *probes, const RwMatrix &model,
	CVector *push)
{
	float score = 0.0f;
	for (int i = 0; i < 4; ++i) {
		const CVector center = CVector(model.pos) + SupportTransformVector(model, probes[i].local);
		for (const BodySegment &part : body) {
			CVector d = center - part.start;
			d -= part.axis * Clamp(DotProduct(d, part.axis) * part.invLengthSq, 0.0f, 1.0f);
			const float radius = probes[i].radius + part.radius;
			if (d.MagnitudeSqr() >= sq(radius))
				continue;
			const float distance = d.Magnitude();
			score += sq(radius - distance);
			if (push && distance > 0.001f)
				*push += d * ((radius - distance) / distance);
		}
	}
	return score;
}

// Reserve slot zero for the player. Reuse only a complete, identical skeleton
// within one simulation frame; do not cache interactive edits while frozen.
struct PoseFrame {
	const RpAtomic *model;
	int32 ref, count, modelId;
	uint32 frame, pushFrame;
	float aim, weight, pump, manual;
	int flags;
	CVector push;
	RwMatrix input[64];
	WeaponSupportFit fit{};
};
PoseFrame poseFrames[16];
#ifdef DEBUGMENU
int8 showContactError;
#endif

void AvoidBody(CPed &ped, RpHAnimHierarchy *hier, WeaponSupportFit &fit, const SupportPose &pose,
	float weight, float limit, PoseFrame &history)
{
	const CarryContact *probes = MeshProbes(ped);
	if (!probes)
		return;
	const int tags[][2] = {{BONE_pelvis, BONE_spine1}, {BONE_neck, BONE_head},
		{BONE_l_thigh, BONE_l_calf}, {BONE_r_thigh, BONE_r_calf}};
	const float radii[] = {0.135f, 0.105f, 0.075f, 0.075f};
	BodySegment parts[4];
	for (int i = 0; i < 4; ++i) {
		const int a = RpHAnimIDGetIndex(hier, tags[i][0]), b = RpHAnimIDGetIndex(hier, tags[i][1]);
		if (a < 0 || b < 0 || a >= hier->numNodes || b >= hier->numNodes)
			return;
		const CVector start = fit.matrices[a].pos;
		const CVector axis = CVector(fit.matrices[b].pos) - start;
		parts[i] = {start, axis, 1.0f / Max(axis.MagnitudeSqr(), 0.00001f), radii[i]};
	}
	CVector push(0,0,0);
	const float score = BodyOverlap(parts, probes, fit.weapon, &push);
	if (score < sq(0.003f) || push.MagnitudeSqr() < 0.000001f)
		push = CVector(0,0,0);
	else {
		push.Normalise();
		push *= Min(settings.bodyLimit, Sqrt(score) - 0.003f) * weight;
	}
	const uint32 frame = CTimer::GetFrameCounter();
	if (!CTimer::GetIsWeaponPosePreviewPaused()) {
		if (frame - history.pushFrame <= 1) {
			const float rate = push.MagnitudeSqr() > history.push.MagnitudeSqr() ? 22.0f : 8.0f;
			const float step = frame == history.pushFrame ? 0.0f : Clamp(CTimer::GetTimeStepInSeconds() * rate, 0.0f, 1.0f);
			push = history.push + (push - history.push) * step;
		}
		history.push = push;
		history.pushFrame = frame;
	}
	if (push.MagnitudeSqr() < sq(0.0005f))
		return;
	const int32 rightTags[] = {BONE_r_upperarm, BONE_r_forearm, BONE_r_hand, BONE_r_finger};
	if (!fit.rightArmMoved && !fit.right.Read(hier, fit.matrices, rightTags))
		return;
	for (int trial = 0; trial < 2; ++trial, push *= 0.5f) {
		RwMatrix model = fit.weapon;
		model.pos = CVector(model.pos) + push;
		if (BodyOverlap(parts, probes, model, nil) > score)
			continue;
		RenderArm right = fit.right, left = fit.left;
		const RwMatrix wrist = right.solved[2];
		if (!FitArmToWrist(right.solved, CVector(wrist.pos) + push, wrist, true))
			continue;
		for (int i = 0; i < 4; ++i)
			left.solved[i] = left.original[i];
		if (!FitSupportArm(left.solved, model, pose, weight, limit))
			continue;
		if ((SupportPalm(left.solved) - SupportPalm(fit.left.solved) - push).MagnitudeSqr() > sq(0.012f))
			continue;
		fit.right = right;
		fit.left = left;
		fit.weapon = model;
		fit.rightArmMoved = fit.gripAdjusted = true;
		if (!CTimer::GetIsWeaponPosePreviewPaused())
			history.push = push; // Store the accepted correction, not a rejected full trial.
		return;
	}
}

bool BuildWeaponSupportPose(CPed &ped, WeaponSupportFit &fit, const GripPilotProfile *grip)
{
	const bool player = ped.IsPlayer();
	const float distanceSq = player ? 0.0f : (ped.GetPosition() - TheCamera.GetPosition()).MagnitudeSqr();
	if ((!player && (!settings.npcSupport || distanceSq >= sq(settings.npcRange)))
		|| ped.m_pWeaponModel == nil || ped.InVehicle()
		|| ped.EnteringCar() || ped.m_attachedTo || !ped.IsPedInControl() || !ped.bIsStanding
		|| CReplay::IsPlayingBack() || CCutsceneMgr::IsRunning() || CCutsceneMgr::IsCutsceneProcessing()
		|| (player && (TheCamera.Using1stPersonWeaponMode() || TheCamera.Cams[TheCamera.ActiveCam].Mode == CCam::MODE_1STPERSON)))
		return false;

	const CWeapon &weapon = *ped.GetWeapon();
	const SupportProfile *profile = FindSupportProfile(weapon.m_eWeaponType);
	if (!profile)
		return false;

	CPad *pad = CPad::GetPad(0);
	const bool preview = player && CTimer::GetIsWeaponPosePreviewPaused();
	const bool targetHeld = player ? (preview ? supportPreviewAimHeld : pad && pad->GetTarget()) : ped.bIsAimingGun || ped.bIsPointingGunAt;
	const PedState state = ped.GetPedState();
	const bool idle = state == PED_NONE || state == PED_IDLE ||
		(!player && (state == PED_WANDER_PATH || state == PED_SEEK_POS || state == PED_FOLLOW_PATH));
	const bool aimingOrAttacking = state == PED_AIM_GUN || state == PED_ATTACK;
	if (profile->mode == SUPPORT_MELEE_READY) {
		const bool fightIdle = state == PED_FIGHT && ped.m_curFightMove == FIGHTMOVE_IDLE;
		const bool firing = player && (!pad || (preview ? supportPreviewFireHeld : pad->GetWeapon() != 0));
		if (!(fightIdle || (idle && ped.m_nMoveState <= PEDMOVE_STILL)) || ped.bIsAttacking || firing)
			return false;
	} else if (!idle && !aimingOrAttacking) {
		return false;
	} else if (profile->mode == SUPPORT_SINGLE && (!idle || ped.bIsAttacking)) {
		return false;
	}
	const bool hybrid = profile->mode == SUPPORT_HYBRID;
	const bool oneHanded = hybrid || profile->mode == SUPPORT_SINGLE || profile->mode == SUPPORT_SINGLE_AIM;
	const bool aimed = preview ? supportPreviewAimPose : aimingOrAttacking && targetHeld;
	CWeaponInfo *info = CWeaponInfo::GetWeaponInfo(weapon.m_eWeaponType);
	if (ped.m_wepModelID != info->m_nModelId || !MatchesPoseMesh(ped) || !ped.GetClump() || !IsClumpSkinned(ped.GetClump()))
		return false;

	float aim = 0.0f;
	float release = 0.0f;
	float pump = 0.0f;
	bool hasReload = false;
	for (CAnimBlendAssociation *assoc = RpAnimBlendClumpGetFirstAssociation(ped.GetClump()); assoc;
			assoc = RpAnimBlendGetNextAssociation(assoc)) {
		if (!assoc->IsPartial() || assoc->groupId != info->m_AnimToPlay)
			continue;
		switch (assoc->animId) {
		case ANIM_WEAPON_RELOAD: case ANIM_WEAPON_CROUCHRELOAD:
			hasReload = true;
			release = Max(release, assoc->blendAmount);
			break;
		case ANIM_WEAPON_FIRE: case ANIM_WEAPON_CROUCHFIRE: case ANIM_WEAPON_FIRE_3RD:
			aim = Max(aim, assoc->blendAmount);
			if (weapon.m_eWeaponType == WEAPONTYPE_SHOTGUN && state == PED_ATTACK && assoc->IsRunning()) {
				// Match the stock shell event at t=1; no timer or animation state is mutated.
				const float phase = Clamp(1.0f - Abs(assoc->currentTime - 1.0f) / 0.24f, 0.0f, 1.0f);
				pump = Max(pump, phase * phase * (3.0f - 2.0f * phase) * assoc->blendAmount);
			}
			break;
		}
	}
	if ((!hasReload && weapon.m_eWeaponState == WEAPONSTATE_RELOADING) || release >= 0.85f)
		return false;

	RpHAnimHierarchy *hier = GetAnimHierarchyFromSkinClump(ped.GetClump());
	fit.matrices = hier ? RpHAnimHierarchyGetMatrixArray(hier) : nil;
	if (!fit.matrices)
		return false;
	const int32 rightHand = RpHAnimIDGetIndex(hier, BONE_r_hand);
	const int32 leftTags[] = {BONE_l_upperarm, BONE_l_forearm, BONE_l_hand, BONE_l_finger};
	if (rightHand < 0 || rightHand >= hier->numNodes)
		return false;

	const bool useLeft = supportPoseEnabled && UsesLeftHand(profile->mode, aimed)
		&& fit.left.Read(hier, fit.matrices, leftTags);
	fit.weapon = fit.matrices[rightHand];
	// A frozen pose can still reference the previous item's animation group.
	if (preview && HasAimPose(profile->mode))
		aim = supportPreviewAimPose ? 1.0f : 0.0f;
	aim = Clamp(aim, 0.0f, 1.0f);
	SupportPose pose = profile->carry;
	if (HasAimPose(profile->mode)) {
		if (oneHanded) {
			// Some stock one-arm poses have no partial fire association.
			aim = aimed ? (aim > 0.0f ? aim : 1.0f) : 0.0f;
			if (hybrid) {
				pose.palm = profile->aim.palm;
				pose.wrist = profile->aim.wrist;
			}
		}
		for (auto member : {&SupportPose::right, &SupportPose::model}) {
			PoseOffset &offset = pose.*member;
			const PoseOffset &target = profile->aim.*member;
			offset.position += aim * (target.position - offset.position);
			offset.angles += aim * (target.angles - offset.angles);
		}
		// Hybrid poses already have their full Aim anchor; only the IK weight fades.
		if (!hybrid) {
			pose.palm += aim * (profile->aim.palm - profile->carry.palm);
			pose.wrist += aim * (profile->aim.wrist - profile->carry.wrist);
		}
	}

	pose.palm.x -= pump * settings.pumpTravel;
	float supportWeight = Clamp(1.0f - release / 0.85f, 0.0f, 1.0f);
	supportWeight *= supportWeight * (3.0f - 2.0f * supportWeight);
	if (!player)
		supportWeight *= Clamp((settings.npcRange - Sqrt(distanceSq)) / 5.0f, 0.0f, 1.0f);
	const float manualWeight = supportWeight;
	if (hybrid)
		supportWeight *= aim;
	else if (useLeft && profile->mode == SUPPORT_MELEE_READY) {
		// Only refine a hand that the native ready pose already brings near the handle.
		const CVector handle = CVector(fit.weapon.pos) + SupportTransformVector(fit.weapon, pose.palm);
		const float gap = (handle - SupportPalm(fit.left.original)).Magnitude();
		supportWeight *= 0.55f * Clamp((0.16f - gap) / 0.06f, 0.0f, 1.0f);
	}

	// Even the frame before an aim/fire association starts must use the stock weapon transform.
	const bool isM249 = weapon.m_eWeaponType == WEAPONTYPE_M249;
	const bool hasCarryClearance = isM249 || weapon.m_eWeaponType == WEAPONTYPE_M16A1;
	const bool carrying = carryClearanceEnabled && hasCarryClearance
		&& idle && !ped.bIsAimingGun && !ped.bIsDucking && !ped.m_pPointGunAt && aim < 0.01f
		&& !hasReload && weapon.m_eWeaponState != WEAPONSTATE_RELOADING && weapon.m_eWeaponState != WEAPONSTATE_FIRING
		&& !targetHeld && (!player || (pad && !pad->GetWeapon()));
	const bool nearBody = player || distanceSq < sq(settings.npcRange * 0.5f);
	const bool pilot = grip && !hasReload && (preview ? supportPreviewTps : IsModernTpsActive(static_cast<CPlayerPed *>(&ped)));
	const int flags = int(useLeft) | (carrying << 1) | (nearBody << 2) | (pilot << 3) | (hasReload << 4)
		| (carryClearanceEnabled << 5) | (rightGripPilotEnabled << 6) | ((grip != nil) << 7);
	const int32 ref = player ? -1 : CPools::GetPedRef(&ped);
	PoseFrame &cache = poseFrames[player ? 0 : 1 + (uint32(ref) >> 8) % 15];
	const uint32 frame = CTimer::GetFrameCounter();
	if (cache.ref != ref || cache.model != ped.m_pWeaponModel || cache.modelId != ped.m_wepModelID ||
		cache.fit.matrices != fit.matrices || frame - cache.frame > 1) {
		cache.modelId = ped.m_wepModelID;
		cache.model = ped.m_pWeaponModel;
		cache.ref = ref;
		cache.count = 0;
		cache.pushFrame = frame - 2;
	}
	const bool cacheable = !preview && !CTimer::GetIsPaused() && hier->numNodes <= int(ARRAY_SIZE(cache.input));
	const size_t bytes = sizeof(RwMatrix) * hier->numNodes;
	if (cacheable && cache.frame == frame && cache.count == hier->numNodes && cache.flags == flags
		&& cache.aim == aim && cache.weight == supportWeight && cache.pump == pump && cache.manual == manualWeight
		&& !memcmp(cache.input, fit.matrices, bytes)) {
		fit = cache.fit;
		return true;
	}
	fit.rightArmMoved = useLeft && carrying && nearBody && FitCarryClearance(ped, hier, fit.matrices, isM249 ? 0 : 1,
		pose, fit.left, fit.right, fit.weapon);
	// The single-handed source animation starts farther from the support point.
	const float correctionLimit = profile->mode == SUPPORT_HYBRID ? 0.50f : 0.32f;
	fit.leftArmMoved = fit.rightArmMoved || (useLeft &&
		FitSupportArm(fit.left.solved, fit.weapon, pose, supportWeight, correctionLimit));

	// Reloading, or a reload pose that is blending out, keeps the original gun and hand relationship.
	if (fit.leftArmMoved && pilot && weapon.m_eWeaponState != WEAPONSTATE_RELOADING) {
		const int32 finger = RpHAnimIDGetIndex(hier, BONE_r_finger);
		if (finger >= 0 && finger < hier->numNodes) {
			const CVector wristToFinger = CVector(fit.matrices[finger].pos) - CVector(fit.weapon.pos);
			const float fingerDistance = wristToFinger.MagnitudeSqr();
			if (fingerDistance >= sq(0.01f) && fingerDistance <= sq(0.16f)) {
				const CVector palmOffset = GetPilotPalmOffset(ped, fit.weapon, wristToFinger);
				fit.pilotCommitted = fit.gripAdjusted = FitCoupledGrip(*grip, palmOffset, pose, fit);
			}
		}
	}
	// Transfer the calibrated palm anchor to other skeletons without moving the model
	// or invalidating existing player offsets. Keep the two measured pilot fits intact.
	CVector handDelta(0, 0, 0);
	if (rightGripPilotEnabled && !grip && !oneHanded && !hasReload) {
		const int finger = RpHAnimIDGetIndex(hier, BONE_r_finger);
		if (finger >= 0 && finger < hier->numNodes) {
			const RwMatrix &hand = fit.matrices[rightHand];
			const CVector span = CVector(fit.matrices[finger].pos) - CVector(hand.pos);
			if (span.MagnitudeSqr() >= sq(0.01f) && span.MagnitudeSqr() <= sq(0.16f)) {
				const CVector anchor = SupportTransformVector(hand, CVector(0.035f, 0.051f, 0.035f));
				handDelta = anchor - GetPilotPalmOffset(ped, hand, span);
				const float length = handDelta.Magnitude();
				if (length > 0.02f)
					handDelta *= 0.02f / length;
			}
		}
	}
	const auto applyManual = [&](float amount) {
		// Apply manual offsets after automatic fitting, once per draw from the unmodified skeleton.
		const bool moveModel = pose.model.position.MagnitudeSqr() + pose.model.angles.MagnitudeSqr() > 0;
		const bool moveHand = pose.right.position.MagnitudeSqr() + pose.right.angles.MagnitudeSqr() > 0 || handDelta.MagnitudeSqr() > 0.000001f;
		if ((moveModel || moveHand) && amount > 0.0f) {
			const int32 tags[] = {BONE_r_upperarm, BONE_r_forearm, BONE_r_hand, BONE_r_finger};
			if (!fit.rightArmMoved && !fit.right.Read(hier, fit.matrices, tags))
				return false;
			RwMatrix wrist = fit.right.solved[2];
			RwMatrix model = fit.weapon;
			if (moveModel) {
				OffsetFrame(model, pose.model, amount);
				OffsetFrame(wrist, pose.model, amount);
			}
			if (moveHand)
				OffsetFrame(wrist, pose.right, amount);
			wrist.pos = CVector(wrist.pos) + handDelta * amount;
			RenderArm right = fit.right;
			if (!FitArmToWrist(right.solved, wrist.pos, wrist, true))
				return false;
			if (moveModel) {
				if (useLeft) {
					RenderArm left = fit.left;
					for (size_t i = 0; i < ARRAY_SIZE(left.solved); ++i)
						left.solved[i] = left.original[i];
					const bool fitted = FitSupportArm(left.solved, model, pose, supportWeight, correctionLimit);
					if (!fitted && fit.leftArmMoved && !hybrid)
						return false;
					fit.leftArmMoved = fitted;
					if (fitted)
						fit.left = left;
				}
				fit.weapon = model;
				fit.gripAdjusted = true;
			}
			fit.right = right;
			fit.rightArmMoved = true;
		}
		return true;
	};
	if (!applyManual(manualWeight) && !applyManual(manualWeight * 0.5f))
		applyManual(manualWeight * 0.25f);
	if (fit.leftArmMoved && carryClearanceEnabled && settings.bodyLimit > 0 && !hasReload && nearBody)
		AvoidBody(ped, hier, fit, pose, supportWeight, correctionLimit, cache);
	fit.palmTarget = CVector(fit.weapon.pos) + SupportTransformVector(fit.weapon, pose.palm);
	cache.count = 0;
	if (cacheable) {
		cache.frame = frame;
		cache.count = hier->numNodes;
		cache.flags = flags;
		cache.aim = aim;
		cache.weight = supportWeight;
		cache.manual = manualWeight;
		cache.pump = pump;
		memcpy(cache.input, fit.matrices, bytes);
		cache.fit = fit;
	}
	return true;
}

const char *poseFile = "weapon_pose_user.dat";
auto publishedProfiles = supportProfiles;

bool TransferTuning(FILE *file, bool save, const PoseTable &base = publishedProfiles)
{
	auto profiles = save ? supportProfiles : base;
	bool legacy = false;
	for (SupportProfile &profile : profiles) {
		if (legacy && (profile.mode == SUPPORT_SINGLE || profile.mode == SUPPORT_SINGLE_AIM))
			continue;
		for (int i = 0; i < 2; ++i) {
			if ((legacy && !i && profile.mode == SUPPORT_HYBRID) || (i && !HasAimPose(profile.mode)))
				continue;

			char label[80];
			snprintf(label, sizeof(label), "%s %s", profile.name,
				profile.mode == SUPPORT_MELEE_READY ? "Ready" : i ? "Aim" : "Carry");
			if (save)
				fprintf(file, "%s:", label);
			else {
				char key[80];
				if (fscanf(file, " %79[^:]:", key) != 1)
					return false;
				// The 38-row schema starts its hybrid block with Colt45 Aim.
				if (!i && profile.weapon == WEAPONTYPE_COLT45 && !strcmp(key, "Colt45 Aim")) {
					legacy = true;
					i = 1;
				} else if (strcmp(label, key))
					return false;
			}
			SupportPose &pose = i ? profile.aim : profile.carry;
			CVector *fields[] = {&pose.palm, &pose.wrist, &pose.right.position, &pose.right.angles,
				&pose.model.position, &pose.model.angles};
			for (int j = 0; j < 6; ++j) {
				CVector &v = *fields[j];
				if (save)
					fprintf(file, " %.6f %.6f %.6f", v.x, v.y, v.z);
				else {
					if (fscanf(file, "%f %f %f", &v.x, &v.y, &v.z) != 3)
						return false;
					const float limit = j % 2 ? 30.0f : j == 2 ? 0.06f : 0.12f;
					if (j == 0) {
						if (!(v.x >= -0.12f && v.x <= 0.65f && Abs(v.y) <= 0.20f && v.z >= -0.23f && v.z <= 0.30f))
							return false;
					} else if (!(Abs(v.x) <= limit && Abs(v.y) <= limit && Abs(v.z) <= limit))
						return false;
				}
			}
			if (save)
				fputc('\n', file);
		}
	}
	if (save) {
		fprintf(file, "Settings: %d %.6f %.6f %.6f\n", settings.npcSupport, settings.npcRange,
			settings.bodyLimit, settings.pumpTravel);
	} else {
		PoseSettings next;
		float enabled;
		if (fscanf(file, " Settings: %f %f %f %f", &enabled, &next.npcRange, &next.bodyLimit, &next.pumpTravel) != 4
			|| !(enabled == 0 || enabled == 1) || !(next.npcRange >= 5 && next.npcRange <= 50)
			|| !(next.bodyLimit >= 0 && next.bodyLimit <= 0.08f)
			|| !(next.pumpTravel >= 0 && next.pumpTravel <= 0.12f))
			return false;
		next.npcSupport = int8(enabled);
		char extra;
		if (fscanf(file, " %c", &extra) != EOF || ferror(file))
			return false;
		settings = next;
		supportProfiles = profiles;
	}
	return !ferror(file);
}

bool PosePath(const char *relative, char (&path)[FILEMGR_PATH_SIZE])
{
	const char *root = CFileMgr::GetRootDirName();
	if (!root || !*root)
		return false;
	const int n = snprintf(path, sizeof(path), "%s%s", root, relative);
	return n > 0 && n < int(sizeof(path)) - 6;
}

bool ReadTuning(const char *relative, bool *invalid = nil, const PoseTable &base = publishedProfiles)
{
	char path[FILEMGR_PATH_SIZE];
	if (!PosePath(relative, path)) {
		if (invalid)
			*invalid = true;
		return false;
	}
	FILE *file = fopen(path, "r");
	if (invalid)
		*invalid = !file && errno != ENOENT;
	if (!file)
		return false;
	const bool valid = TransferTuning(file, false, base);
	fclose(file);
	if (invalid)
		*invalid = !valid;
	if (!valid)
		debug("Invalid pose data: %s\n", path);
	return valid;
}

bool LoadTuning(bool startup = false)
{
	const PoseTable previous = supportProfiles;
	const PoseSettings previousSettings = settings;
	bool invalid = false;
	if (!ReadTuning("data/weapon_pose.dat", &invalid, MakeDefaultPoseTable())) {
		if (invalid && !startup)
			return false;
		supportProfiles = publishedProfiles;
		settings = publishedSettings;
	}

	const PoseTable nextPublished = supportProfiles;
	const PoseSettings nextSettings = settings;
	ReadTuning(poseFile, &invalid, nextPublished);
	if (invalid && !startup) {
		supportProfiles = previous;
		settings = previousSettings;
		return false;
	}
	publishedProfiles = nextPublished;
	publishedSettings = nextSettings;
	return true;
}

#ifdef DEBUGMENU
const char *draftFile = "weapon_pose_draft.dat";
bool tuningDirty;
int8 allowDiscard;

bool WriteSnapshot(const char *relative)
{
	char path[FILEMGR_PATH_SIZE], tmp[FILEMGR_PATH_SIZE], backup[FILEMGR_PATH_SIZE];
	if (!PosePath(relative, path))
		return false;
	snprintf(tmp, sizeof(tmp), "%s.tmp", path);
	snprintf(backup, sizeof(backup), "%s.prev", path);
	FILE *file = fopen(tmp, "w");
	if (!file)
		return false;
	bool saved = TransferTuning(file, true) && !ferror(file);
	if (fclose(file) || !saved) {
		remove(tmp);
		return false;
	}
	// Never move the live snapshot out of the way. A missing user file after
	// publication is intentional; .prev is a manual recovery copy only.
#ifdef _WIN32
	if ((!CopyFileA(path, backup, FALSE) && GetLastError() != ERROR_FILE_NOT_FOUND) ||
		!MoveFileExA(tmp, path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
#else
	FILE *old = fopen(path, "rb");
	if (old) {
		FILE *copy = fopen(backup, "wb");
		char bytes[4096];
		size_t n;
		saved = copy != nil;
		while (saved && (n = fread(bytes, 1, sizeof(bytes), old)) != 0)
			saved = fwrite(bytes, 1, n, copy) == n;
		saved = saved && !ferror(old);
		fclose(old);
		if (copy && fclose(copy))
			saved = false;
	} else
		saved = errno == ENOENT;
	if (!saved || rename(tmp, path)) {
#endif
		remove(tmp);
		return false;
	}
	return true;
}

void PoseEdited()
{
	tuningDirty = true;
	allowDiscard = 0;
	DebugMenuNotice(WriteSnapshot(draftFile) ? "Draft saved - use Save tuning to apply on startup" : "Draft FAILED - check game folder");
}

void SaveTuning()
{
	allowDiscard = 0;
	if (!WriteSnapshot(poseFile)) {
		DebugMenuNotice("Save FAILED - current edits retained");
		return;
	}
	tuningDirty = false;
	DebugMenuNotice("Saved weapon_pose_user.dat");
}

bool AllowPoseReplace()
{
	if (!allowDiscard) {
		DebugMenuNotice("Enable Allow replace first (reload / reset / restore)");
		return false;
	}
	allowDiscard = 0;
	if (tuningDirty && !WriteSnapshot("weapon_pose_before_replace.dat")) {
		DebugMenuNotice("Backup FAILED - current edits retained");
		return false;
	}
	return true;
}

void RestoreDraft()
{
	if (!AllowPoseReplace())
		return;
	if (!ReadTuning(draftFile) && !ReadTuning("weapon_pose_draft.dat.prev")) {
		DebugMenuNotice("No valid draft - current edits retained");
		return;
	}
	tuningDirty = true;
	DebugMenuNotice("Draft restored - use Save tuning to keep");
}

void EquipPreviewItem(int value)
{
	CPlayerPed *player = FindPlayerPed();
	const eWeaponType type = static_cast<eWeaponType>(value);
	if (!player || !FindSupportProfile(type) || !player->IsPedInControl() || player->InVehicle()
		|| player->EnteringCar() || player->m_attachedTo || player->m_wepModelID == MI_MOBILE
		|| CTimer::GetIsUserPaused() || CTimer::GetIsCodePaused() || CReplay::IsPlayingBack()
		|| CCutsceneMgr::IsRunning() || CCutsceneMgr::IsCutsceneProcessing())
		return;

	const CWeaponInfo *info = CWeaponInfo::GetWeaponInfo(type);
	if (info->m_nWeaponSlot >= TOTAL_WEAPON_SLOTS || info->m_nModelId < 0
		|| (IsExtendedWeaponType(type) && !CWeaponInfo::IsExtendedModelAvailable(info->m_nModelId)))
		return;
	const uint8 slot = uint8(info->m_nWeaponSlot);
	const CWeapon &owned = player->GetWeapon(slot);
	const bool refill = owned.m_eWeaponType != type || owned.m_nAmmoTotal == 0;
	if (!refill && player->GetWeapon()->m_eWeaponType == type && player->m_pWeaponModel)
		return;

	const int models[] = {info->m_nModelId, info->m_nModel2Id, type == WEAPONTYPE_MINIGUN ? MI_MINIGUN2 : -1};
	bool load = false;
	for (int id : models) {
		if (id < 0)
			continue;
		if (id >= MODELINFOSIZE || !CModelInfo::GetModelInfo(id))
			return;
		if (!CStreaming::HasModelLoaded(id)) {
			CStreaming::RequestModel(id, STREAMFLAGS_DEPENDENCY);
			load = true;
		}
	}
	if (load)
		CStreaming::LoadAllRequestedModels(false);
	for (int id : models)
		if (id >= 0 && !CStreaming::HasModelLoaded(id))
			return;

	const uint32 ammo = Max(1, info->m_nAmountofAmmunition);
	if (refill && player->GiveWeapon(type, ammo) < 0)
		return;
	player->MakeChangesForNewWeapon(type);
}

void AddOffsetMenu(const char *menu, PoseOffset &offset, float limit)
{
	DebugMenuAddVar(menu, "X", &offset.position.x, PoseEdited, 0.002f, -limit, limit);
	DebugMenuAddVar(menu, "Y", &offset.position.y, PoseEdited, 0.002f, -limit, limit);
	DebugMenuAddVar(menu, "Z", &offset.position.z, PoseEdited, 0.002f, -limit, limit);
	DebugMenuAddVar(menu, "Roll", &offset.angles.x, PoseEdited, 1.0f, -30.0f, 30.0f);
	DebugMenuAddVar(menu, "Pitch", &offset.angles.y, PoseEdited, 1.0f, -30.0f, 30.0f);
	DebugMenuAddVar(menu, "Yaw", &offset.angles.z, PoseEdited, 1.0f, -30.0f, 30.0f);
}
#endif
} // namespace

bool
CPedIK::RenderWithWeaponSupportPose(RwMatrix &weaponRenderMatrix)
{
	CPed &ped = *m_ped;
	const GripPilotProfile *grip = rightGripPilotEnabled && ped.IsPlayer() ? FindGripPilot(ped.GetWeapon()->m_eWeaponType) : nil;
	WeaponSupportFit fit{};
	if (!BuildWeaponSupportPose(ped, fit, grip) || (!fit.leftArmMoved && !fit.rightArmMoved))
		return false;

	weaponRenderMatrix = fit.weapon;
	// Only this draw sees the fitted bone matrices, never the simulation.
	RpAtomic *atomic = GetFirstAtomic(ped.GetClump());
	RpSkin *skin = atomic ? RpSkinGeometryGetSkin(RpAtomicGetGeometry(atomic)) : nil;
	const auto relax = [&](RenderArm &arm, int tag) {
		RpHAnimHierarchy *hier = GetAnimHierarchyFromSkinClump(ped.GetClump());
		const int index = RpHAnimIDGetIndex(hier, tag);
		if (skin && index >= 0 && index < hier->numNodes)
			BalanceSkinRoll(arm, RpSkinGetSkinToBoneMatrices(skin), int(RpSkinGetNumBones(skin)), fit.matrices, index);
	};
	if (fit.leftArmMoved)
		relax(fit.left, BONE_l_clavicle);
	if (fit.rightArmMoved) {
		relax(fit.right, BONE_r_clavicle);
		fit.right.Write(fit.matrices, false);
	}
	if (fit.leftArmMoved)
		fit.left.Write(fit.matrices, false);
#ifdef DEBUGMENU
	if (showContactError && ped.IsPlayer() && CTimer::GetIsWeaponPosePreviewPaused()) {
		static uint32 lastPrint;
		const uint32 now = CTimer::GetTimeInMillisecondsPauseMode();
		if (now - lastPrint >= 500) {
			lastPrint = now;
			const float left = fit.leftArmMoved ? (SupportPalm(fit.left.solved) - fit.palmTarget).Magnitude() * 1000.0f : -1.0f;
			float right = -1.0f;
			if (fit.pilotCommitted && grip) {
				const RwMatrix &hand = fit.matrices[RpHAnimIDGetIndex(GetAnimHierarchyFromSkinClump(ped.GetClump()), BONE_r_hand)];
				const RwMatrix &finger = fit.matrices[RpHAnimIDGetIndex(GetAnimHierarchyFromSkinClump(ped.GetClump()), BONE_r_finger)];
				const CVector palm = CVector(hand.pos) + GetPilotPalmOffset(ped, hand, CVector(finger.pos) - CVector(hand.pos));
				right = (palm - CVector(fit.weapon.pos) - SupportTransformVector(fit.weapon, grip->grip)).Magnitude() * 1000.0f;
			}
			debug("Pose contact gap (mm, -1 unavailable): L %.1f R %.1f\n", left, right);
		}
	}
#endif
	ped.CEntity::Render();
	if (fit.leftArmMoved)
		fit.left.Write(fit.matrices, true);
	if (fit.rightArmMoved)
		fit.right.Write(fit.matrices, true);
	return true;
}

bool
CPedIK::GetSupportMatrix(RwMatrix &model) const
{
	const GripPilotProfile *grip = rightGripPilotEnabled && m_ped->IsPlayer()
		? FindGripPilot(m_ped->GetWeapon()->m_eWeaponType) : nil;
	WeaponSupportFit fit{};
	if (!BuildWeaponSupportPose(*m_ped, fit, grip) || !(fit.gripAdjusted || fit.rightArmMoved))
		return false;
	model = fit.weapon;
	return true;
}

// Anchors are in DFF-local metres, not hand or camera space. The face normal
// controls the flash and smoke only; aiming remains camera-driven.
// Shell particles start 2 mm outside the sampled side surface.
bool
CPedIK::GetTpsEffectPoints(CVector &origin, CVector &direction, CVector &shell) const
{
	struct Anchor {
		eWeaponType type;
		CVector face, normal, shell;
	};
	static const Anchor anchors[] = {
		{ WEAPONTYPE_COLT45,          {.2363f, .0403f, .1141f}, {.99f, .07f, .15f}, {.112f, 0.0164f, .096f} },
		{ WEAPONTYPE_PYTHON,          {.3436f, .0258f, .0960f}, {1.f, -.03f, 0.f},  {.145f, 0.0106f, .096f} },
		{ WEAPONTYPE_TEC9,            {.3434f, .0357f, .1202f}, {1.f, .04f, .09f},  {.138f, 0.0029f, .102f} },
		{ WEAPONTYPE_UZI,             {.4036f,-.0021f, .1261f}, {1.f,-.07f, .06f},  {.124f,-0.0101f, .106f} },
		{ WEAPONTYPE_SILENCED_INGRAM, {.2646f, .0220f, .1065f}, {1.f,-.03f, .07f},  {.100f, 0.0044f, .094f} },
		{ WEAPONTYPE_MP5,             {.4903f,-.0110f, .1388f}, {.99f,-.10f, .06f}, {.160f,-0.0057f, .115f} },
		{ WEAPONTYPE_SHOTGUN,         {.7104f,-.0406f, .1950f}, {.98f,-.11f, .16f}, {.175f, 0.0019f, .106f} },
		{ WEAPONTYPE_SPAS12_SHOTGUN,  {.7849f,-.0366f, .2333f}, {.98f,-.10f, .17f}, {.170f, 0.0038f, .130f} },
		{ WEAPONTYPE_STUBBY_SHOTGUN,  {.5696f,-.0195f, .1946f}, {.98f,-.10f, .19f}, {.160f, 0.0035f, .106f} },
		{ WEAPONTYPE_RUGER,           {.7574f,-.0365f, .1497f}, {.99f,-.10f, .07f}, {.155f, 0.0021f, .110f} },
		{ WEAPONTYPE_M4,              {.6258f,-.0189f, .1376f}, {1.f,-.08f, .05f},  {.145f,-0.0002f, .111f} },
		{ WEAPONTYPE_M249,            {.7409f,-.0201f, .1676f}, {.99f,-.06f, .08f}, {.160f,-0.0068f, .125f} },
		{ WEAPONTYPE_M16A1,           {.8508f,-.0279f, .1537f}, {1.f,-.09f, .05f},  {.147f, 0.0123f, .118f} },
		{ WEAPONTYPE_M60,             {.8098f,-.0237f, .1637f}, {1.f,-.06f, .06f},  {.180f,-0.0105f, .112f} },
		{ WEAPONTYPE_FLAMETHROWER,    {1.106f,-.0198f, .4699f}, {.89f,-.04f, .46f}, {0,0,0} }
	};

	if (!m_ped || !m_ped->IsPlayer() || !m_ped->m_pWeaponModel ||
		m_ped->m_wepModelID != m_ped->GetWeapon()->GetInfo()->m_nModelId || !MatchesPoseMesh(*m_ped))
		return false;
	const eWeaponType type = m_ped->GetWeapon()->m_eWeaponType;
	const auto matches = [](RpAtomic *atomic, int vertices, int triangles) {
		const RpGeometry *geo = atomic ? RpAtomicGetGeometry(atomic) : nil;
		return geo && RpGeometryGetNumVertices(geo) == vertices && RpGeometryGetNumTriangles(geo) == triangles;
	};
	if ((type == WEAPONTYPE_M249 && !matches(m_ped->m_pWeaponModel, 49461, 47710)) ||
		(type == WEAPONTYPE_M16A1 && !matches(m_ped->m_pWeaponModel, 13677, 12691)))
		return false;

	RwMatrix model;
	if (!GetSupportMatrix(model)) {
		if (!m_ped->GetClump() || !IsClumpSkinned(m_ped->GetClump()))
			return false;
		RpHAnimHierarchy *hier = GetAnimHierarchyFromSkinClump(m_ped->GetClump());
		const int hand = hier ? RpHAnimIDGetIndex(hier, BONE_r_hand) : -1;
		if (hand < 0 || hand >= hier->numNodes || !RpHAnimHierarchyGetMatrixArray(hier))
			return false;
		model = RpHAnimHierarchyGetMatrixArray(hier)[hand];
	}
	if (type == WEAPONTYPE_MINIGUN) {
		CPlayerPed *player = static_cast<CPlayerPed *>(m_ped);
		if (!matches(player->m_pMinigunTopAtomic, 2895, 2691))
			return false;
		player->GetMinigunMuzzle(origin, direction);
		shell = CVector(model.pos) + SupportTransformVector(model, CVector(.350f, -.0245f, -.050f));
		return true;
	}
	for (const Anchor &anchor : anchors) {
		if (anchor.type != type)
			continue;
		origin = CVector(model.pos) + SupportTransformVector(model, anchor.face);
		direction = SupportTransformVector(model, anchor.normal);
		direction.Normalise();
		shell = CVector(model.pos) + SupportTransformVector(model, anchor.shell);
		return true;
	}
	return false;
}

bool
CPedIK::GetCoupledGripMuzzle(CVector &muzzle) const
{
	const GripPilotProfile *grip = rightGripPilotEnabled && m_ped->IsPlayer()
		? FindGripPilot(m_ped->GetWeapon()->m_eWeaponType) : nil;
	WeaponSupportFit fit{};
	if (!BuildWeaponSupportPose(*m_ped, fit, grip) || !(fit.gripAdjusted || fit.rightArmMoved))
		return false;
	muzzle = CVector(fit.weapon.pos) + SupportTransformVector(fit.weapon, fit.pilotCommitted && grip ? grip->muzzle : muzzle);
	return true;
}

#ifdef DEBUGMENU
void
CPedIK::BeginWeaponSupportPreview()
{
	CPlayerPed *player = FindPlayerPed();
	CPad *pad = CPad::GetPad(0);
	if (!player || CTimer::GetIsPaused() || !player->m_pWeaponModel || !pad ||
	    pad->ArePlayerControlsDisabled() || player->m_currentWeapon >= TOTAL_WEAPON_SLOTS)
		return;
	const eWeaponType type = player->GetWeapon()->m_eWeaponType;
	const bool melee = type >= WEAPONTYPE_BRASSKNUCKLE && type <= WEAPONTYPE_CHAINSAW;
	supportPreviewTps = !melee && IsModernTpsActive(player);
	if (melee) {
		// Freeze the actual animation. Mesh and pose eligibility still gate IK at draw time.
		const CCam &cam = TheCamera.Cams[TheCamera.ActiveCam];
		const CWeaponInfo *info = CWeaponInfo::GetWeaponInfo(type);
		if (!IsTpsGameplay() || cam.CamTargetEntity != player || cam.Mode == CCam::MODE_1STPERSON ||
		    TheCamera.Using1stPersonWeaponMode() || CWorld::Players[CWorld::PlayerInFocus].IsPlayerInRemoteMode() ||
		    !player->IsPedInControl() || player->InVehicle() || player->EnteringCar() || player->m_attachedTo ||
		    player->m_nSelectedWepSlot != player->m_currentWeapon || !FindSupportProfile(type) ||
		    info->m_nModelId < 0 || info->m_nModelId >= MODELINFOSIZE || info->m_nModelId != player->m_wepModelID)
			return;
	} else if (!supportPreviewTps) {
		WeaponSupportFit fit{};
		if (TheCamera.Cams[TheCamera.ActiveCam].CamTargetEntity != player
			|| !BuildWeaponSupportPose(*player, fit, nil))
			return;
	}

	// Capture the gameplay input before the debug menu disables it.
	supportPreviewAimHeld = pad->GetTarget();
	supportPreviewFireHeld = pad->GetWeapon() != 0;
	supportPreviewAimPose = supportPreviewAimHeld && (supportPreviewTps ||
		player->GetPedState() == PED_AIM_GUN || player->GetPedState() == PED_ATTACK);
	CTimer::SetWeaponPosePreviewPaused(true);
}

#endif
void
CPedIK::LoadWeaponSupport()
{
	for (auto &entry : poseBounds)
		entry.geometry = nil;
	for (auto &entry : poseFrames)
		entry.model = nil;
	LoadTuning(true);
#ifdef DEBUGMENU
	tuningDirty = false;
	allowDiscard = 0;
#endif
}

#ifdef DEBUGMENU
void
CPedIK::RegisterWeaponSupportDebugMenu()
{
	DebugMenuAddVarBool8("Weapon Support", "Log contact gaps", &showContactError, nil);
	DebugMenuAddVarBool8("Weapon Support", "Enable left-hand IK", &supportPoseEnabled, nil);
	DebugMenuAddVarBool8("Weapon Support", "Enable carry clearance", &carryClearanceEnabled, nil);
	DebugMenuAddVarBool8("Weapon Support", "Enable coupled right grip", &rightGripPilotEnabled, nil);
	DebugMenuAddCmd("Weapon Support", "Save tuning", SaveTuning);
	DebugMenuAddCmd("Weapon Support", "Export tuning to TXT", []() {
		DebugMenuNotice(WriteSnapshot("weapon_support_pose_dump.txt") ? "Exported TXT - user save unchanged" : "Export FAILED");
	});
	DebugMenuAddVarBool8("Weapon Support", "Nearby NPC IK", &settings.npcSupport, PoseEdited);
	DebugMenuAddVar("Weapon Support", "NPC range", &settings.npcRange, PoseEdited, 1.0f, 5.0f, 50.0f);
	DebugMenuAddVar("Weapon Support", "Body clearance", &settings.bodyLimit, PoseEdited, 0.002f, 0.0f, 0.08f);
	DebugMenuAddVar("Weapon Support", "Pump travel", &settings.pumpTravel, PoseEdited, 0.002f, 0.0f, 0.12f);
	DebugMenuAddVarBool8("Weapon Support", "Allow replace", &allowDiscard, nil);
	DebugMenuAddCmd("Weapon Support", "Restore draft", RestoreDraft);
	DebugMenuAddCmd("Weapon Support", "Restore previous user save", []() {
		if (!AllowPoseReplace())
			return;
		if (!ReadTuning("weapon_pose_user.dat.prev")) {
			DebugMenuNotice("No valid previous save - current edits retained");
			return;
		}
		tuningDirty = true;
		DebugMenuNotice("Previous save restored in memory - Save tuning to keep");
	});
	DebugMenuAddCmd("Weapon Support", "Reload tuning", []() {
		if (!AllowPoseReplace())
			return;
		if (!LoadTuning()) {
			DebugMenuNotice("Reload FAILED - current edits retained");
			return;
		}
		tuningDirty = false;
		DebugMenuNotice("Reloaded tuning");
	});
	const char *poseNames[] = {"Carry", "Aim"};
	for (SupportProfile &profile : supportProfiles) {
		char path[64];
		snprintf(path, sizeof(path), "Weapon Support|%s", profile.name);
		DebugMenuSetEnterAction(path, EquipPreviewItem, profile.weapon);
		SupportPose *poses[] = {&profile.carry, &profile.aim};
		const size_t end = HasAimPose(profile.mode) ? ARRAY_SIZE(poses) : 1;
		for (size_t j = 0; j < end; ++j) {
			char menu[64];
			const char *poseName = profile.mode == SUPPORT_MELEE_READY ? "Ready" : poseNames[j];
			SupportPose &pose = *poses[j];
			if (UsesLeftHand(profile.mode, j != 0)) {
				snprintf(menu, sizeof(menu), "Weapon Support|%s|%s|Left Hand", profile.name, poseName);
				DebugMenuAddVar(menu, "Palm X", &pose.palm.x, PoseEdited, 0.002f, -0.12f, 0.65f);
				DebugMenuAddVar(menu, "Palm Y", &pose.palm.y, PoseEdited, 0.002f, -0.20f, 0.20f);
				DebugMenuAddVar(menu, "Palm Z", &pose.palm.z, PoseEdited, 0.002f, -0.23f, 0.30f);
				DebugMenuAddVar(menu, "Wrist Roll", &pose.wrist.x, PoseEdited, 1.0f, -30.0f, 30.0f);
				DebugMenuAddVar(menu, "Wrist Pitch", &pose.wrist.y, PoseEdited, 1.0f, -30.0f, 30.0f);
				DebugMenuAddVar(menu, "Wrist Yaw", &pose.wrist.z, PoseEdited, 1.0f, -30.0f, 30.0f);
			}
			snprintf(menu, sizeof(menu), "Weapon Support|%s|%s|Right Hand", profile.name, poseName);
			AddOffsetMenu(menu, pose.right, 0.06f);
			snprintf(menu, sizeof(menu), "Weapon Support|%s|%s|Model", profile.name, poseName);
			AddOffsetMenu(menu, pose.model, 0.12f);
		}
	}
	DebugMenuAddCmd("Weapon Support", "Reset tuning", []() {
		if (!AllowPoseReplace())
			return;
		settings = publishedSettings;
		supportProfiles = publishedProfiles;
		tuningDirty = true;
		DebugMenuNotice("Reset in memory - draft retained");
	});
}
#endif
#endif

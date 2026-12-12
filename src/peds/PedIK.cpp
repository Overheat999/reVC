#include "common.h"

#include "Bones.h"
#include "Camera.h"
#include "PedIK.h"
#include "Ped.h"
#include "General.h"
#include "RwHelper.h"

#ifdef MODERN_TPS_COMBAT
#include <array>
#include <cerrno>

#include "AnimBlendAssociation.h"
#include "CutsceneMgr.h"
#include "ModelInfo.h"
#include "Pad.h"
#include "PlayerPed.h"
#include "Streaming.h"
#include "ModelIndices.h"
#include "Replay.h"
#include "RpAnimBlend.h"
#include "TpsCombat.h"
#include "Timer.h"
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
	LimbMoveStatus result = ONE_ANGLE_COULDNT_BE_SET_EXACTLY;

	// yaw

	if(Abs(limb.yaw-targetYaw) < moveInfo.yawD){
		limb.yaw = targetYaw;
		result = ANGLES_SET_EXACTLY;
	}else{
		if (limb.yaw > targetYaw) {
			limb.yaw -= moveInfo.yawD;
		} else if (limb.yaw < targetYaw) {
			limb.yaw += moveInfo.yawD;
		}
	}

	if (limb.yaw > moveInfo.maxYaw || limb.yaw < moveInfo.minYaw) {
		limb.yaw = Clamp(limb.yaw, moveInfo.minYaw, moveInfo.maxYaw);
		result = ANGLES_SET_TO_MAX;
	}

	// pitch

	if (Abs(limb.pitch - targetPitch) < moveInfo.pitchD){
		limb.pitch = targetPitch;
	}else{
		if (limb.pitch > targetPitch) {
			limb.pitch -= moveInfo.pitchD;
		} else if (limb.pitch < targetPitch) {
			limb.pitch += moveInfo.pitchD;
		}
		result = ONE_ANGLE_COULDNT_BE_SET_EXACTLY;
	}

	if (limb.pitch > moveInfo.maxPitch || limb.pitch < moveInfo.minPitch) {
		limb.pitch = Clamp(limb.pitch, moveInfo.minPitch, moveInfo.maxPitch);
		result = ANGLES_SET_TO_MAX;
	}
	return result;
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
	if (m_flags & AIMS_WITH_ARM) {
		armPointedToGun = PointGunInDirectionUsingArm(targetYaw, targetPitch);
		targetYaw = CGeneral::LimitRadianAngle(targetYaw - (m_upperArmOrient.yaw + m_lowerArmOrient.yaw));
	}
	if (armPointedToGun) {
		if (m_flags & AIMS_WITH_ARM && m_torsoOrient.yaw * m_upperArmOrient.yaw < 0.0f)
			MoveLimb(m_torsoOrient, 0.0f, m_torsoOrient.pitch, ms_torsoInfo);
	} else {
		// Unused code
		RwMatrix *matrix;
		float yaw, pitch;
		matrix = RwMatrixCreate();
		*matrix = *GetComponentMatrix(m_ped, PED_CLAVICLER);
		ExtractYawAndPitchWorld(matrix, &yaw, &pitch);
		RwMatrixDestroy(matrix);

		if(m_flags & AIMS_WITH_ARM){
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
			m_upperArmOrient.pitch = Min(f1, f2);
		}else
			laStatus = MoveLimb(m_lowerArmOrient, laYaw, 0.0f, ms_lowerArmInfo);

		if (laStatus == ANGLES_SET_EXACTLY) {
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
	RtQuatRotate(q, &YaxisIK, -RADTODEG(m_upperArmOrient.pitch), rwCOMBINEPOSTCONCAT);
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

auto supportProfiles = [] {
	std::array<SupportProfile, ARRAY_SIZE(defaultSupportProfiles)> profiles;
	for (size_t i = 0; i < profiles.size(); ++i)
		profiles[i] = defaultSupportProfiles[i];
	return profiles;
}();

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
	float bodyLimit = 0.040f;
	float pumpTravel = 0.065f;
};
PoseSettings settings, publishedSettings;
int8 supportPoseEnabled = 1;
int8 carryClearanceEnabled = 1;
int8 rightGripPilotEnabled = 1;
bool supportPreviewAimHeld = false;
bool supportPreviewTps = false;

struct GripPilotProfile
{
	CVector grip;
	CVector muzzle;
	float maxShift;
};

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

bool FitArmToWrist(RwMatrix (&arm)[4], const CVector &target, const RwMatrix &wrist, bool requireReach = false)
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
	// Keep the elbow on the animated side of the arm, and release when that plane is degenerate.
	CVector pole = upper - direction * DotProduct(upper, direction);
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
	RwMatrix wrist = animatedHand;
	wrist.right = SupportTransformVector(animatedHand, wristOffset.GetRight());
	wrist.up = SupportTransformVector(animatedHand, wristOffset.GetForward());
	wrist.at = SupportTransformVector(animatedHand, wristOffset.GetUp());
	const CVector desiredWrist = targetPalm - SupportTransformVector(wrist, fingersLocal * 0.60f);
	const CVector target = CVector(animatedHand.pos) + weight * (desiredWrist - CVector(animatedHand.pos));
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

// Work only on the final render copy: the model transform and contact solver stay independent.
void RelaxSupportWrist(RenderArm &arm)
{
	const RwMatrix *base = arm.original;
	RwMatrix *bones = arm.solved;
	const CVector shoulder = base[0].pos;
	const CVector wrist = bones[2].pos;
	const CVector reach = wrist - shoulder;
	const float length = reach.Magnitude();
	if (length < 0.01f)
		return;
	const CVector direction = reach * (1.0f / length);
	// Transport the original elbow plane when the projected pole would flip sides.
	SupportArc transport;
	if (transport.Set(CVector(base[2].pos) - shoulder, reach)) {
		const CVector reference = transport.Rotate(CVector(base[1].pos) - shoulder);
		const CVector pole = reference - direction * DotProduct(direction, reference);
		const CVector upper = CVector(bones[1].pos) - shoulder;
		const CVector bend = upper - direction * DotProduct(direction, upper);
		const float radius = bend.Magnitude();
		if (radius > 0.01f && pole.MagnitudeSqr() > sq(0.01f)) {
			const CVector normal = pole * (1.0f / pole.Magnitude());
			const float angle = Atan2(DotProduct(direction, CrossProduct(normal, bend)), DotProduct(normal, bend));
			const float limit = DEGTORAD(50.0f);
			if (Abs(angle) > limit) {
				const float bounded = Clamp(angle, -limit, limit) * Clamp((PI - Abs(angle)) / DEGTORAD(40.0f), 0.0f, 1.0f);
				const CVector elbow = shoulder + upper - bend + SupportRotation(direction, bounded).Rotate(normal) * radius;
				SupportArc u, l;
				if (u.Set(upper, elbow - shoulder) && l.Set(wrist - CVector(bones[1].pos), wrist - elbow)) {
					RotateSupportBone(bones[0], u, shoulder);
					RotateSupportBone(bones[1], l, elbow);
				}
			}
		}
	}

	CVector axis = wrist - CVector(bones[1].pos);
	if (axis.MagnitudeSqr() < sq(0.01f))
		return;
	axis.Normalise();
	// Transport the animated wrist with its parent, then decompose the extra hand
	// rotation into swing and axial roll. Never split the absolute animation pose.
	const auto follow = [&](const CVector &v) {
		return SupportTransformVector(bones[1], CVector(DotProduct(base[1].right, v),
			DotProduct(base[1].up, v), DotProduct(base[1].at, v)));
	};
	const CVector from[] = {follow(base[2].right), follow(base[2].up), follow(base[2].at)};
	const CVector to[] = {bones[2].right, bones[2].up, bones[2].at};
	CVector skew(0, 0, 0), swung(0, 0, 0);
	float trace = 0;
	for (int i = 0; i < 3; ++i) {
		skew += CrossProduct(from[i], to[i]);
		trace += DotProduct(from[i], to[i]);
		swung += to[i] * DotProduct(from[i], axis);
	}
	const float cosine = Clamp(DotProduct(axis, swung), -1.0f, 1.0f);
	const float twist = 2.0f * Atan2(DotProduct(skew, axis), Max(0.0f, 1.0f + trace));
	const float fade = Clamp((1.0f + trace) / 0.12f, 0.0f, 1.0f);
	const float roll = Clamp(twist, -DEGTORAD(75.0f), DEGTORAD(75.0f)) * fade;
	RotateSupportBone(bones[1], SupportRotation(axis, roll * 0.60f), bones[1].pos);

	const float angle = Acos(cosine);
	if (angle <= DEGTORAD(50.0f) && Abs(twist - roll) < 0.0001f)
		return;
	CVector swingAxis = CrossProduct(axis, swung);
	const float sine = swingAxis.Magnitude();
	if (sine > 0.00001f)
		swingAxis *= 1.0f / sine;
	const float swing = Min(angle, DEGTORAD(50.0f)) * Clamp((1.0f + cosine) / 0.12f, 0.0f, 1.0f);
	const SupportArc tilt = SupportRotation(swingAxis, swing);
	const SupportArc turn = SupportRotation(axis, roll);
	const auto relax = [&](const CVector &v) {
		const CVector relative = from[0] * DotProduct(to[0], v) + from[1] * DotProduct(to[1], v)
			+ from[2] * DotProduct(to[2], v);
		return tilt.Rotate(turn.Rotate(relative));
	};
	const CVector fingers = CVector(bones[3].pos) - wrist;
	for (int i = 2; i <= 3; ++i) {
		bones[i].right = relax(bones[i].right);
		bones[i].up = relax(bones[i].up);
		bones[i].at = relax(bones[i].at);
		if (i == 3)
			bones[i].pos = wrist + relax(fingers);
		RwMatrixUpdate(&bones[i]);
	}
}

// Linear skinning shrinks a 50/50 joint by cos(relative angle / 2).
// Compare the actual skin transforms (pose * inverse bind), not bone-local axes.
// Rotation about the elbow-wrist line leaves both endpoints and the palm fixed.
void BalanceSkinRoll(RenderArm &arm, const RwMatrix *inverseBind, int count)
{
	if (!inverseBind)
		return;
	CVector axis = CVector(arm.solved[2].pos) - CVector(arm.solved[1].pos);
	if (axis.MagnitudeSqr() < sq(0.01f))
		return;
	axis.Normalise();
	CVector basis[3][3];
	for (int i = 0; i < 3; ++i) {
		const int index = arm.indices[i];
		if (index < 0 || index >= count)
			return;
		const RwMatrix &bind = inverseBind[index];
		basis[i][0] = SupportTransformVector(arm.solved[i], bind.right);
		basis[i][1] = SupportTransformVector(arm.solved[i], bind.up);
		basis[i][2] = SupportTransformVector(arm.solved[i], bind.at);
		for (const CVector &v : basis[i])
			if (!(Abs(v.MagnitudeSqr() - 1.0f) < 0.02f))
				return;
	}

	// Trace of the relative rotation after rolling by t: fixed + c*cos(t) + s*sin(t).
	struct Joint {
		float fixed, c, s;
		float Trace(float cosine, float sine) const { return fixed + c*cosine + s*sine; }
	};
	Joint joints[2] = {};
	for (int j = 0; j < 2; ++j) {
		for (int i = 0; i < 3; ++i) {
			const CVector &v = basis[1][i], &other = basis[j*2][i];
			const float parallel = DotProduct(v, axis) * DotProduct(other, axis);
			joints[j].fixed += parallel;
			joints[j].c += DotProduct(v, other) - parallel;
			joints[j].s += DotProduct(CrossProduct(axis, v), other);
		}
	}
	const auto quality = [&](float cosine, float sine) {
		const float elbow = joints[0].Trace(cosine, sine);
		const float wrist = joints[1].Trace(cosine, sine);
		return Min(elbow, wrist) + 0.20f * wrist;
	};
	const float before = quality(1, 0);
	const float worst = Min(joints[0].Trace(1, 0), joints[1].Trace(1, 0));
	if (worst >= 1.0f)
		return;
	// Search both directions even near 180 degrees where the signed axis is ambiguous.
	float best = before, angle = 0.0f;
	const float step = DEGTORAD(5.0f);
	const float c = Cos(step), s = Sin(step);
	float x = 1.0f, y = 0.0f;
	for (int i = 1; i <= 16; ++i) {
		const float next = x*c - y*s;
		y = y*c + x*s;
		x = next;
		for (float sign : {-1.0f, 1.0f}) {
			const float score = quality(x, sign*y) - 0.12f * (1.0f - x);
			if (score > best) {
				best = score;
				angle = sign * step * i;
			}
		}
	}
	if (best <= before)
		return;
	angle *= Clamp((1.0f - worst) / 0.55f, 0.0f, 1.0f);
	const float cx = Cos(angle), sy = Sin(angle);
	if (Min(joints[0].Trace(cx, sy), joints[1].Trace(cx, sy)) <= worst || quality(cx, sy) <= before)
		return;
	RotateSupportBone(arm.solved[1], SupportRotation(axis, angle), arm.solved[1].pos);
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
};

CVector GetPilotPalmOffset(CPed &ped, const RwMatrix &hand, const CVector &wristToFinger)
{
	const int32 modelIndex = ped.GetModelIndex();
	CBaseModelInfo *model = modelIndex >= 0 ? CModelInfo::GetModelInfo(modelIndex) : nil;
	if (model && !CGeneral::faststricmp(model->GetModelName(), "player")) {
		RpAtomic *atomic = GetFirstAtomic(ped.GetClump());
		const RpGeometry *geometry = atomic ? RpAtomicGetGeometry(atomic) : nil;
		if (geometry && RpGeometryGetNumVertices(geometry) == 1893) {
			// Installed player.dff: median of palm vertices weighted to the right hand,
			// transformed by the skin's inverse bind matrix into that bone's local frame.
			const CVector palmLocal(0.035f, 0.051f, 0.035f);
			return SupportTransformVector(hand, palmLocal);
		}
	}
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

void AvoidBody(CPed &ped, RpHAnimHierarchy *hier, WeaponSupportFit &fit, const SupportPose &pose,
	float weight, float limit)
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
		return;
	const int32 rightTags[] = {BONE_r_upperarm, BONE_r_forearm, BONE_r_hand, BONE_r_finger};
	if (!fit.rightArmMoved && !fit.right.Read(hier, fit.matrices, rightTags))
		return;
	push.Normalise();
	push *= Min(settings.bodyLimit, Sqrt(score) - 0.003f) * weight;
	for (int trial = 0; trial < 2; ++trial, push *= 0.5f) {
		RwMatrix model = fit.weapon;
		model.pos = CVector(model.pos) + push;
		if (BodyOverlap(parts, probes, model, nil) >= score)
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
		if (!(fightIdle || (idle && ped.m_nMoveState <= PEDMOVE_STILL)) || ped.bIsAttacking || (player && (!pad || pad->GetWeapon())))
			return false;
	} else if (!idle && !aimingOrAttacking) {
		return false;
	} else if (profile->mode == SUPPORT_SINGLE && (!idle || ped.bIsAttacking)) {
		return false;
	}
	const bool hybrid = profile->mode == SUPPORT_HYBRID;
	const bool oneHanded = hybrid || profile->mode == SUPPORT_SINGLE || profile->mode == SUPPORT_SINGLE_AIM;
	const bool aimed = aimingOrAttacking && targetHeld;
	CWeaponInfo *info = CWeaponInfo::GetWeaponInfo(weapon.m_eWeaponType);
	if (ped.m_wepModelID != info->m_nModelId || !ped.GetClump() || !IsClumpSkinned(ped.GetClump()))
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
	if (preview && targetHeld && aimingOrAttacking && aim == 0.0f)
		aim = 1.0f;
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
		pose.palm += aim * (profile->aim.palm - profile->carry.palm);
		pose.wrist += aim * (profile->aim.wrist - profile->carry.wrist);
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
	fit.rightArmMoved = useLeft && carrying && (player || distanceSq < sq(settings.npcRange * 0.5f)) && FitCarryClearance(ped, hier, fit.matrices, isM249 ? 0 : 1,
		pose, fit.left, fit.right, fit.weapon);
	// The single-handed source animation starts farther from the support point.
	const float correctionLimit = profile->mode == SUPPORT_HYBRID ? 0.50f : 0.32f;
	fit.leftArmMoved = fit.rightArmMoved || (useLeft &&
		FitSupportArm(fit.left.solved, fit.weapon, pose, supportWeight, correctionLimit));

	// Reloading, or a reload pose that is blending out, keeps the original gun and hand relationship.
	if (fit.leftArmMoved && grip && !hasReload && weapon.m_eWeaponState != WEAPONSTATE_RELOADING
		&& (preview ? supportPreviewTps : IsModernTpsActive(static_cast<CPlayerPed *>(&ped)))) {
		const int32 finger = RpHAnimIDGetIndex(hier, BONE_r_finger);
		if (finger >= 0 && finger < hier->numNodes) {
			const CVector wristToFinger = CVector(fit.matrices[finger].pos) - CVector(fit.weapon.pos);
			const float fingerDistance = wristToFinger.MagnitudeSqr();
			if (fingerDistance >= sq(0.01f) && fingerDistance <= sq(0.16f)) {
				const CVector palmOffset = GetPilotPalmOffset(ped, fit.weapon, wristToFinger);
				fit.gripAdjusted = FitCoupledGrip(*grip, palmOffset, pose, fit);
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
	if (fit.leftArmMoved && carryClearanceEnabled && settings.bodyLimit > 0 && !hasReload && !oneHanded
		&& (player || distanceSq < sq(settings.npcRange * 0.5f)))
		AvoidBody(ped, hier, fit, pose, supportWeight, correctionLimit);
	return true;
}

const char *poseFile = "weapon_pose_user.dat";
auto publishedProfiles = supportProfiles;

bool TransferTuning(FILE *file, bool save)
{
	auto profiles = supportProfiles;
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

bool ReadTuning(const char *path, bool *invalid = nil)
{
	FILE *file = fopen(path, "r");
	if (invalid)
		*invalid = !file && errno != ENOENT;
	if (!file)
		return false;
	const bool valid = TransferTuning(file, false);
	fclose(file);
	if (invalid)
		*invalid = !valid;
	if (!valid)
		debug("Invalid pose data: %s\n", path);
	return valid;
}

bool LoadTuning(bool startup = false)
{
	const auto previous = supportProfiles;
	const PoseSettings previousSettings = settings;
	bool invalid = false;
	if (ReadTuning("data/weapon_pose.dat", &invalid)) {
		publishedProfiles = supportProfiles;
		publishedSettings = settings;
	}
	if (invalid && !startup)
		return false;
	settings = publishedSettings;
	supportProfiles = publishedProfiles;
	ReadTuning(poseFile, &invalid);
	if (invalid && !startup) {
		settings = previousSettings;
		supportProfiles = previous;
		return false;
	}
	return true;
}

const char *draftFile = "weapon_pose_draft.dat";
bool tuningDirty;
int8 allowDiscard;

bool WriteSnapshot(const char *path)
{
	char tmp[96], backup[96];
	snprintf(tmp, sizeof(tmp), "%s.tmp", path);
	snprintf(backup, sizeof(backup), "%s.prev", path);
	FILE *file = fopen(tmp, "w");
	if (!file)
		return false;
	const bool saved = TransferTuning(file, true);
	if (fclose(file) || !saved)
		return false;
	FILE *old = fopen(path, "r");
	const bool hadOld = old != nil;
	if (hadOld) {
		fclose(old);
		remove(backup);
		if (rename(path, backup))
			return false;
	}
	if (rename(tmp, path)) {
		if (hadOld)
			rename(backup, path);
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
} // namespace

bool
CPedIK::RenderWithWeaponSupportPose(RwMatrix &weaponRenderMatrix)
{
	CPed &ped = *m_ped;
	const GripPilotProfile *grip = rightGripPilotEnabled && ped.IsPlayer() ? FindGripPilot(ped.GetWeapon()->m_eWeaponType) : nil;
	WeaponSupportFit fit;
	if (!BuildWeaponSupportPose(ped, fit, grip) || (!fit.leftArmMoved && !fit.rightArmMoved))
		return false;

	weaponRenderMatrix = fit.weapon;
	// Only this draw sees the fitted bone matrices, never the simulation.
	RpAtomic *atomic = GetFirstAtomic(ped.GetClump());
	RpSkin *skin = atomic ? RpSkinGeometryGetSkin(RpAtomicGetGeometry(atomic)) : nil;
	const auto relax = [&](RenderArm &arm) {
		RelaxSupportWrist(arm);
		if (skin)
			BalanceSkinRoll(arm, RpSkinGetSkinToBoneMatrices(skin), int(RpSkinGetNumBones(skin)));
	};
	if (fit.leftArmMoved)
		relax(fit.left);
	if (fit.rightArmMoved) {
		relax(fit.right);
		fit.right.Write(fit.matrices, false);
	}
	if (fit.leftArmMoved)
		fit.left.Write(fit.matrices, false);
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
	WeaponSupportFit fit;
	if (!BuildWeaponSupportPose(*m_ped, fit, grip) || !(fit.gripAdjusted || fit.rightArmMoved))
		return false;
	model = fit.weapon;
	return true;
}

bool
CPedIK::GetCoupledGripMuzzle(CVector &muzzle) const
{
	RwMatrix model;
	if (!GetSupportMatrix(model))
		return false;
	const GripPilotProfile *grip = rightGripPilotEnabled && m_ped->IsPlayer()
		? FindGripPilot(m_ped->GetWeapon()->m_eWeaponType) : nil;
	muzzle = CVector(model.pos) + SupportTransformVector(model, grip ? grip->muzzle : muzzle);
	return true;
}

void
CPedIK::BeginWeaponSupportPreview()
{
	CPlayerPed *player = FindPlayerPed();
	if (!player || CTimer::GetIsPaused() || !player->m_pWeaponModel
		|| !CPad::GetPad(0)
		|| CPad::GetPad(0)->ArePlayerControlsDisabled())
		return;
	// A TPS pose can be frozen even without a support-hand profile (Uzi).
	supportPreviewTps = IsModernTpsActive(player);
	if (!supportPreviewTps) {
		WeaponSupportFit fit;
		if (TheCamera.Cams[TheCamera.ActiveCam].CamTargetEntity != player
			|| !BuildWeaponSupportPose(*player, fit, nil))
			return;
	}

	// Capture the gameplay input before the debug menu disables it.
	supportPreviewAimHeld = CPad::GetPad(0)->GetTarget();
	CTimer::SetWeaponPosePreviewPaused(true);
}

void
CPedIK::LoadWeaponSupport()
{
	for (auto &entry : poseBounds)
		entry.geometry = nil;
	LoadTuning(true);
	tuningDirty = false;
	allowDiscard = 0;
}

void
CPedIK::RegisterWeaponSupportDebugMenu()
{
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

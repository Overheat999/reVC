#include "common.h"

#include "RwHelper.h"
#include "General.h"
#include "NodeName.h"
#include "VisibilityPlugins.h"
#include "Bones.h"
#include "AnimBlendClumpData.h"
#include "AnimBlendHierarchy.h"
#include "AnimBlendAssociation.h"
#include "AnimManager.h"
#include "RpAnimBlend.h"
#include "PedModelInfo.h"
#include "TpsCombat.h"
#ifdef MODERN_TPS_COMBAT
#include "Pad.h"
#include "PlayerInfo.h"
#include "PlayerPed.h"
#include "WeaponInfo.h"
#endif

RwInt32 ClumpOffset;

enum
{
	ID_RPANIMBLEND = MAKECHUNKID(rwVENDORID_ROCKSTAR, 0xFD),
};

void*
AnimBlendClumpCreate(void *object, RwInt32 offsetInObject, RwInt32 sizeInObject)
{
	*RWPLUGINOFFSET(CAnimBlendClumpData*, object, offsetInObject) = nil;
	return object;
}

void*
AnimBlendClumpDestroy(void *object, RwInt32 offsetInObject, RwInt32 sizeInObject)
{
	CAnimBlendClumpData *data;
	data = *RPANIMBLENDCLUMPDATA(object);
	if(data){
		RpAnimBlendClumpRemoveAllAssociations((RpClump*)object);
		delete data;
		*RPANIMBLENDCLUMPDATA(object) = nil;
	}
	return object;
}

void *AnimBlendClumpCopy(void *dstObject, const void *srcObject, RwInt32 offsetInObject, RwInt32 sizeInObject) { return nil; }

bool
RpAnimBlendPluginAttach(void)
{
	ClumpOffset = RpClumpRegisterPlugin(sizeof(CAnimBlendClumpData*), ID_RPANIMBLEND,
		AnimBlendClumpCreate, AnimBlendClumpDestroy, AnimBlendClumpCopy);
	return ClumpOffset >= 0;
}

CAnimBlendAssociation*
RpAnimBlendGetNextAssociation(CAnimBlendAssociation *assoc)
{
	if(assoc->link.next)
		return CAnimBlendAssociation::FromLink(assoc->link.next);
	return nil;
}

CAnimBlendAssociation*
RpAnimBlendGetNextAssociation(CAnimBlendAssociation *assoc, uint32 mask)
{
	CAnimBlendLink *link;
	for(link = assoc->link.next; link; link = link->next){
		assoc = CAnimBlendAssociation::FromLink(link);
		if(assoc->flags & mask)
			return assoc;
	}
	return nil;
}

void
RpAnimBlendAllocateData(RpClump *clump)
{
	*RPANIMBLENDCLUMPDATA(clump) = new CAnimBlendClumpData;
}


void
RpAnimBlendClumpSetBlendDeltas(RpClump *clump, uint32 mask, float delta)
{
	CAnimBlendClumpData *clumpData = *RPANIMBLENDCLUMPDATA(clump);
	for(CAnimBlendLink *link = clumpData->link.next; link; link = link->next){
		CAnimBlendAssociation *assoc = CAnimBlendAssociation::FromLink(link);
		if(mask == 0 || (assoc->flags & mask))
			assoc->blendDelta = delta;
	}
}

void
RpAnimBlendClumpRemoveAllAssociations(RpClump *clump)
{
	RpAnimBlendClumpRemoveAssociations(clump, 0);
}

void
RpAnimBlendClumpRemoveAssociations(RpClump *clump, uint32 mask)
{
	CAnimBlendClumpData *clumpData = *RPANIMBLENDCLUMPDATA(clump);
	CAnimBlendLink *next;
	for(CAnimBlendLink *link = clumpData->link.next; link; link = next){
		next = link->next;
		CAnimBlendAssociation *assoc = CAnimBlendAssociation::FromLink(link);
		if(mask == 0 || (assoc->flags & mask))
			if(assoc)
				delete assoc;
	}
}

RwFrame*
FrameForAllChildrenCountCallBack(RwFrame *frame, void *data)
{
	int *numFrames = (int*)data;
	(*numFrames)++;
	RwFrameForAllChildren(frame, FrameForAllChildrenCountCallBack, data);
	return frame;
}

RwFrame*
FrameForAllChildrenFillFrameArrayCallBack(RwFrame *frame, void *data)
{
	AnimBlendFrameData **frames = (AnimBlendFrameData**)data;
	(*frames)->frame = frame;
	(*frames)++;
	RwFrameForAllChildren(frame, FrameForAllChildrenFillFrameArrayCallBack, frames);
	return frame;
}

// FrameInitCallBack on PS2
void
FrameInitCBnonskin(AnimBlendFrameData *frameData, void*)
{
	frameData->flag = 0;
	frameData->resetPos = *RwMatrixGetPos(RwFrameGetMatrix(frameData->frame));
}

void
FrameInitCBskin(AnimBlendFrameData *frameData, void*)
{
	frameData->flag = 0;
}

void
RpAnimBlendClumpInitSkinned(RpClump *clump)
{
	int i;
	RwV3d boneTab[64];
	CAnimBlendClumpData *clumpData;
	RpAtomic *atomic;
	RpSkin *skin;
	RpHAnimHierarchy *hier;
	int numBones;

	RpAnimBlendAllocateData(clump);
	clumpData = *RPANIMBLENDCLUMPDATA(clump);
	atomic = GetFirstAtomic(clump);
	assert(atomic);
	skin = RpSkinGeometryGetSkin(RpAtomicGetGeometry(atomic));
	assert(skin);
	numBones = RpSkinGetNumBones(skin);
	clumpData->SetNumberOfBones(numBones);
	hier = GetAnimHierarchyFromSkinClump(clump);
	assert(hier);
	memset(boneTab, 0, sizeof(boneTab));
	SkinGetBonePositionsToTable(clump, boneTab);

	AnimBlendFrameData *frames = clumpData->frames;
	for(i = 0; i < numBones; i++){
		frames[i].nodeID = HIERNODEID(hier, i);
		frames[i].resetPos = boneTab[i];
#ifdef LIBRW
		frames[i].hanimFrame = (RpHAnimStdInterpFrame*)rpHANIMHIERARCHYGETINTERPFRAME(hier, i);
#else
		frames[i].hanimFrame = (RpHAnimStdInterpFrame*)rtANIMGETINTERPFRAME(hier->currentAnim, i);
#endif
	}
	clumpData->ForAllFrames(FrameInitCBskin, nil);
	clumpData->frames[0].flag |= AnimBlendFrameData::VELOCITY_EXTRACTION;
}

void
RpAnimBlendClumpInitNotSkinned(RpClump *clump)
{
	int numFrames = 0;
	CAnimBlendClumpData *clumpData;
	RwFrame *root;
	AnimBlendFrameData *frames;

	RpAnimBlendAllocateData(clump);
	clumpData = *RPANIMBLENDCLUMPDATA(clump);
	root = RpClumpGetFrame(clump);
	RwFrameForAllChildren(root, FrameForAllChildrenCountCallBack, &numFrames);
	clumpData->SetNumberOfFrames(numFrames);
	frames = clumpData->frames;
	RwFrameForAllChildren(root, FrameForAllChildrenFillFrameArrayCallBack, &frames);
	clumpData->ForAllFrames(FrameInitCBnonskin, nil);
	clumpData->frames[0].flag |= AnimBlendFrameData::VELOCITY_EXTRACTION;
}

void
RpAnimBlendClumpInit(RpClump *clump)
{
	if(IsClumpSkinned(clump))
		RpAnimBlendClumpInitSkinned(clump);
	else
		RpAnimBlendClumpInitNotSkinned(clump);
}

bool
RpAnimBlendClumpIsInitialized(RpClump *clump)
{
	CAnimBlendClumpData *clumpData = *RPANIMBLENDCLUMPDATA(clump);
	return clumpData && clumpData->numFrames != 0;
}

CAnimBlendAssociation*
RpAnimBlendClumpGetAssociation(RpClump *clump, uint32 id)
{
	CAnimBlendClumpData *clumpData = *RPANIMBLENDCLUMPDATA(clump);

	if(clumpData == nil) return nil;

	for(CAnimBlendLink *link = clumpData->link.next; link; link = link->next){
		CAnimBlendAssociation *assoc = CAnimBlendAssociation::FromLink(link);
		if(assoc->animId == id)
			return assoc;
	}
	return nil;
}

CAnimBlendAssociation*
RpAnimBlendClumpGetMainAssociation(RpClump *clump, CAnimBlendAssociation **assocRet, float *blendRet)
{
	CAnimBlendClumpData *clumpData = *RPANIMBLENDCLUMPDATA(clump);

	if(clumpData == nil) return nil;

	CAnimBlendAssociation *mainAssoc = nil;
	CAnimBlendAssociation *secondAssoc = nil;
	float mainBlend = 0.0f;
	float secondBlend = 0.0f;
	for(CAnimBlendLink *link = clumpData->link.next; link; link = link->next){
		CAnimBlendAssociation *assoc = CAnimBlendAssociation::FromLink(link);

		if(assoc->IsPartial())
			continue;

		if(assoc->blendAmount > mainBlend){
			secondBlend = mainBlend;
			mainBlend = assoc->blendAmount;

			secondAssoc = mainAssoc;
			mainAssoc = assoc;
		}else if(assoc->blendAmount > secondBlend){
			secondBlend = assoc->blendAmount;
			secondAssoc = assoc;
		}
	}
	if(assocRet) *assocRet = secondAssoc;
	if(blendRet) *blendRet = secondBlend;
	return mainAssoc;
}

CAnimBlendAssociation*
RpAnimBlendClumpGetMainPartialAssociation(RpClump *clump)
{
	CAnimBlendClumpData *clumpData = *RPANIMBLENDCLUMPDATA(clump);

	if(clumpData == nil) return nil;

	CAnimBlendAssociation *mainAssoc = nil;
	float mainBlend = 0.0f;
	for(CAnimBlendLink *link = clumpData->link.next; link; link = link->next){
		CAnimBlendAssociation *assoc = CAnimBlendAssociation::FromLink(link);

		if(!assoc->IsPartial())
			continue;

		if(assoc->blendAmount > mainBlend){
			mainBlend = assoc->blendAmount;
			mainAssoc = assoc;
		}
	}
	return mainAssoc;
}

CAnimBlendAssociation*
RpAnimBlendClumpGetMainAssociation_N(RpClump *clump, int n)
{
	int i;
	CAnimBlendClumpData *clumpData = *RPANIMBLENDCLUMPDATA(clump);

	if(clumpData == nil) return nil;

	i = 0;
	for(CAnimBlendLink *link = clumpData->link.next; link; link = link->next){
		CAnimBlendAssociation *assoc = CAnimBlendAssociation::FromLink(link);

		if(assoc->IsPartial())
			continue;

		if(i == n)
			return assoc;
		i++;
	}
	return nil;
}

CAnimBlendAssociation*
RpAnimBlendClumpGetMainPartialAssociation_N(RpClump *clump, int n)
{
	int i;
	CAnimBlendClumpData *clumpData = *RPANIMBLENDCLUMPDATA(clump);

	if(clumpData == nil) return nil;

	i = 0;
	for(CAnimBlendLink *link = clumpData->link.next; link; link = link->next){
		CAnimBlendAssociation *assoc = CAnimBlendAssociation::FromLink(link);

		if(!assoc->IsPartial())
			continue;

		if(i == n)
			return assoc;
		i++;
	}
	return nil;
}

CAnimBlendAssociation*
RpAnimBlendClumpGetFirstAssociation(RpClump *clump, uint32 mask)
{
	CAnimBlendClumpData *clumpData = *RPANIMBLENDCLUMPDATA(clump);

	if(clumpData == nil) return nil;

	for(CAnimBlendLink *link = clumpData->link.next; link; link = link->next){
		CAnimBlendAssociation *assoc = CAnimBlendAssociation::FromLink(link);
		if(assoc->flags & mask)
			return assoc;
	}
	return nil;
}

CAnimBlendAssociation*
RpAnimBlendClumpGetFirstAssociation(RpClump *clump)
{
	CAnimBlendClumpData *clumpData = *RPANIMBLENDCLUMPDATA(clump);
	if(!RpAnimBlendClumpIsInitialized(clump))
		return nil;
	if(clumpData->link.next)
		return CAnimBlendAssociation::FromLink(clumpData->link.next);
	return nil;
}

// FillFrameArrayCallBack on PS2
void
FillFrameArrayCBnonskin(AnimBlendFrameData *frame, void *arg)
{
	AnimBlendFrameData **frames = (AnimBlendFrameData**)arg;
	frames[CVisibilityPlugins::GetFrameHierarchyId(frame->frame)] = frame;
}

void
RpAnimBlendClumpFillFrameArraySkin(RpClump *clump, AnimBlendFrameData **frames)
{
	int i;
	CAnimBlendClumpData *clumpData = *RPANIMBLENDCLUMPDATA(clump);
	RpHAnimHierarchy *hier = GetAnimHierarchyFromSkinClump(clump);
	for(i = PED_MID; i < PED_NODE_MAX; i++)
		frames[i] = &clumpData->frames[RpHAnimIDGetIndex(hier, ConvertPedNode2BoneTag(i))];
}

void
RpAnimBlendClumpFillFrameArray(RpClump *clump, AnimBlendFrameData **frames)
{
	if(IsClumpSkinned(clump))
		RpAnimBlendClumpFillFrameArraySkin(clump, frames);
	else
		(*RPANIMBLENDCLUMPDATA(clump))->ForAllFrames(FillFrameArrayCBnonskin, frames);
}

AnimBlendFrameData *pFrameDataFound;

void
FrameFindByNameCBnonskin(AnimBlendFrameData *frame, void *arg)
{
	char *nodename = GetFrameNodeName(frame->frame);
	if(!CGeneral::faststricmp(nodename, (char*)arg))
		pFrameDataFound = frame;
}

void
FrameFindByNameCBskin(AnimBlendFrameData *frame, void *arg)
{
	const char *name = ConvertBoneTag2BoneName(frame->nodeID);
	if(name && CGeneral::faststricmp(name, (char*)arg) == 0)
		pFrameDataFound = frame;
}

void
FrameFindByBoneCB(AnimBlendFrameData *frame, void *arg)
{
	if(frame->nodeID == (int32)(uintptr)arg)
		pFrameDataFound = frame;
}

AnimBlendFrameData*
RpAnimBlendClumpFindFrame(RpClump *clump, const char *name)
{
	pFrameDataFound = nil;
	if(IsClumpSkinned(clump))
		(*RPANIMBLENDCLUMPDATA(clump))->ForAllFrames(FrameFindByNameCBskin, (void*)name);
	else
		(*RPANIMBLENDCLUMPDATA(clump))->ForAllFrames(FrameFindByNameCBnonskin, (void*)name);
	return pFrameDataFound;
}

AnimBlendFrameData*
RpAnimBlendClumpFindBone(RpClump *clump, uint32 boneTag)
{
	pFrameDataFound = nil;
	(*RPANIMBLENDCLUMPDATA(clump))->ForAllFrames(FrameFindByBoneCB, (void*)(uintptr)boneTag);
	return pFrameDataFound;
}

void
RpAnimBlendNodeUpdateKeyframes(AnimBlendFrameData *frames, AnimBlendFrameUpdateData *updateData, int32 numNodes)
{
	CAnimBlendNode **node;
	int i;

	for(node = updateData->nodes; *node; node++){
		CAnimBlendAssociation *a = (*node)->association;
		for(i = 0; i < numNodes; i++)
			if((frames[i].flag & AnimBlendFrameData::VELOCITY_EXTRACTION) == 0 ||
			   gpAnimBlendClump->velocity2d == nil){
				if((*node)[i].sequence)
					(*node)[i].FindKeyFrame(a->currentTime - a->timeStep);
			}
	}
}

// TODO:
// CAnimBlendClumpData::LoadFramesIntoSPR
// CAnimBlendClumpData::ForAllFramesInSPR
#ifdef MODERN_TPS_COMBAT
struct TpsAnimFrameUpdate {
	AnimBlendFrameUpdateData &animation;
	void (*update)(AnimBlendFrameData *, void *);
	int weaponAnimGroup;
	float locomotionBlend;
	bool compressed;
	bool hasRoot;
	bool hasPelvis;
	bool hasMaskedWeapon;
	CQuaternion qRootMove;
	CQuaternion qRootUnmasked;
	CQuaternion qPelvisMove;
	CQuaternion qPelvisUnmasked;
	AnimBlendFrameData *spineFrame;
};

static float
GetGaitCycleDistance(CAnimBlendAssociation *assoc)
{
	CAnimBlendSequence *root = assoc->GetNode(0)->sequence;
	if (!assoc->HasTranslation() || !root || !root->HasTranslation() || root->numFrames < 2)
		return 0.0f;

	CVector start, end;
	const int32 last = root->numFrames - 1;
	if (assoc->hierarchy->keepCompressed) {
		static_cast<KeyFrameTransCompressed *>(root->GetKeyFrameCompressed(0))->GetTranslation(&start);
		static_cast<KeyFrameTransCompressed *>(root->GetKeyFrameCompressed(last))->GetTranslation(&end);
	} else {
		start = static_cast<KeyFrameTrans *>(root->GetKeyFrame(0))->translation;
		end = static_cast<KeyFrameTrans *>(root->GetKeyFrame(last))->translation;
	}
	return (end - start).Magnitude2D();
}

static CQuaternion
RtQuatToCQuat(const RtQuat &q)
{
	return CQuaternion(q.imag.x, q.imag.y, q.imag.z, q.real);
}

static RtQuat
CQuatToRtQuat(const CQuaternion &q)
{
	RtQuat rq;
	rq.imag.x = q.x;
	rq.imag.y = q.y;
	rq.imag.z = q.z;
	rq.real = q.w;
	return rq;
}

static bool
SampleNodeRotation(const CAnimBlendNode *n, float weight, bool compressed, CQuaternion &out)
{
	if (!n->sequence || !(n->sequence->type & CAnimBlendSequence::KF_ROT) || n->sequence->numFrames <= 0
		|| n->frameA < 0 || n->frameB < 0 || n->frameA >= n->sequence->numFrames || n->frameB >= n->sequence->numFrames)
		return false;

	float blend = n->association->GetBlendAmount(weight);
	if (blend <= 0.0f)
		return false;

	CQuaternion rotA, rotB;
	float deltaTime = 0.0f;
	if (compressed && n->sequence->keyFramesCompressed) {
		KeyFrameCompressed *kfA = n->sequence->GetKeyFrameCompressed(n->frameA);
		KeyFrameCompressed *kfB = n->sequence->GetKeyFrameCompressed(n->frameB);
		kfA->GetRotation(&rotA);
		kfB->GetRotation(&rotB);
		deltaTime = kfA->GetDeltaTime();
	} else if (n->sequence->keyFrames) {
		KeyFrame *kfA = n->sequence->GetKeyFrame(n->frameA);
		KeyFrame *kfB = n->sequence->GetKeyFrame(n->frameB);
		rotA = kfA->rotation;
		rotB = kfB->rotation;
		deltaTime = kfA->deltaTime;
	} else {
		return false;
	}

	float t = deltaTime <= 0.0f ? 0.0f : Clamp((deltaTime - n->remainingTime) / deltaTime, 0.0f, 1.0f);
	out.Slerp(rotB, rotA, n->theta, n->invSin, t);
	out.Scale(blend);
	return true;
}

static CQuaternion
SampleUnmaskedFrameRotation(const AnimBlendFrameUpdateData &anim, bool compressed)
{
	float totalBlendAmount = 0.0f;
	if (anim.foobar) {
		for (CAnimBlendNode * const *it = anim.nodes; *it; ++it) {
			const CAnimBlendNode *n = *it - 1;
			if (n->sequence && n->association->IsPartial())
				totalBlendAmount += n->association->blendAmount;
		}
	}

	CQuaternion rot(0.0f, 0.0f, 0.0f, 0.0f);
	for (CAnimBlendNode * const *it = anim.nodes; *it; ++it) {
		const CAnimBlendNode *n = *it - 1;
		CQuaternion q;
		if (SampleNodeRotation(n, 1.0f - totalBlendAmount, compressed, q)) {
			if (DotProduct(rot, q) < 0.0f)
				rot -= q;
			else
				rot += q;
		}
	}
	rot.Normalise();
	return rot;
}

static bool
IsTpsLocomotionBone(int32 bone)
{
	switch(bone) {
	case BONE_root:
	case BONE_pelvis:
	case BONE_l_thigh:
	case BONE_l_calf:
	case BONE_l_foot:
	case BONE_r_thigh:
	case BONE_r_calf:
	case BONE_r_foot:
		return true;
	default:
		return false;
	}
}

static void
UpdateTpsAnimFrame(AnimBlendFrameData *frame, void *arg)
{
	TpsAnimFrameUpdate &data = *static_cast<TpsAnimFrameUpdate *>(arg);
	CAnimBlendAssociation *masked[ARRAY_SIZE(data.animation.nodes)];
	float blend[ARRAY_SIZE(data.animation.nodes)];
	size_t count = 0;

	if (IsTpsLocomotionBone(frame->nodeID)) {
		for(CAnimBlendNode **node = data.animation.nodes; *node; ++node) {
			CAnimBlendAssociation *assoc = (*node)->association;
			if(!(*node)->sequence || !assoc->IsPartial() || assoc->groupId != data.weaponAnimGroup
				|| assoc->animId < ANIM_WEAPON_FIRE || assoc->animId > ANIM_WEAPON_FIRE_3RD)
				continue;

			masked[count] = assoc;
			blend[count++] = assoc->blendAmount;
			assoc->blendAmount *= 1.0f - data.locomotionBlend;
		}
		if (count > 0)
			data.hasMaskedWeapon = true;
	}

	// Keep locomotion driving root/pelvis/legs while upper torso (spine+) absorbs the stance yaw.
	data.update(frame, &data.animation);
	for (size_t i = 0; i < count; ++i)
		masked[i]->blendAmount = blend[i];

	if (!(frame->flag & AnimBlendFrameData::IGNORE_ROTATION)) {
		if (frame->nodeID == BONE_root) {
			data.qRootMove = RtQuatToCQuat(frame->hanimFrame->q);
			data.qRootUnmasked = count > 0
				? SampleUnmaskedFrameRotation(data.animation, data.compressed)
				: data.qRootMove;
			data.hasRoot = true;
		} else if (frame->nodeID == BONE_pelvis) {
			data.qPelvisMove = RtQuatToCQuat(frame->hanimFrame->q);
			data.qPelvisUnmasked = count > 0
				? SampleUnmaskedFrameRotation(data.animation, data.compressed)
				: data.qPelvisMove;
			data.hasPelvis = true;
		} else if (frame->nodeID == BONE_spine) {
			data.spineFrame = frame;
		}
	}
}

static void
ApplyTpsSpineStanceCompensation(const TpsAnimFrameUpdate &tpsUpdate)
{
	if (!tpsUpdate.hasMaskedWeapon || !tpsUpdate.spineFrame || !tpsUpdate.hasRoot || !tpsUpdate.hasPelvis)
		return;

	CQuaternion qLowerMove, qLowerUnmasked;
	qLowerMove.Multiply(tpsUpdate.qRootMove, tpsUpdate.qPelvisMove);
	qLowerUnmasked.Multiply(tpsUpdate.qRootUnmasked, tpsUpdate.qPelvisUnmasked);
	qLowerMove.Normalise();
	qLowerUnmasked.Normalise();

	CQuaternion qLowerMoveInv = qLowerMove;
	qLowerMoveInv.Invert();

	CQuaternion qDelta;
	qDelta.Multiply(qLowerMoveInv, qLowerUnmasked);

	CQuaternion qSpine = RtQuatToCQuat(tpsUpdate.spineFrame->hanimFrame->q);
	CQuaternion qSpineFinal;
	qSpineFinal.Multiply(qDelta, qSpine);
	qSpineFinal.Normalise();
	tpsUpdate.spineFrame->hanimFrame->q = CQuatToRtQuat(qSpineFinal);
}
#endif

void
RpAnimBlendClumpUpdateAnimations(RpClump *clump, float timeDelta, bool doRender)
{
	int i;
	CAnimBlendAssociation *assoc;
	AnimBlendFrameUpdateData updateData;
	float totalLength = 0.0f;
	float totalBlend = 0.0f;
	CAnimBlendLink *link, *next;
	CAnimBlendClumpData *clumpData = *RPANIMBLENDCLUMPDATA(clump);
	gpAnimBlendClump = clumpData;

	if(clumpData->link.next == nil)
		return;

#ifdef MODERN_TPS_COMBAT
	CPlayerPed *player = FindPlayerPed();
	CPad *pad = CPad::GetPad(0);
	const bool playerClump = player && player->m_rwObject && player->GetClump() == clump;
	const bool tpsStrafe = playerClump && IsClumpSkinned(clump) && !player->bIsDucking &&
		IsInTpsCombatStrafe(player) && !IsTpsHeavyFireStance(player);
	const bool tpsMoving = tpsStrafe && (pad->GetPedWalkLeftRight() || pad->GetPedWalkUpDown());
	if (playerClump) {
		// Ease the lower-body mask in both directions without delaying gait input.
		float &blend = gTpsCombat.locomotionBlend;
		const float step = timeDelta / 0.12f;
		blend = tpsStrafe ? Clamp(blend + (tpsMoving ? step : -step), 0.0f, 1.0f) : 0.0f;
	}
	float gaitDistance = 0.0f;
#endif
	// Update blend and get node array
	i = 0;
	updateData.foobar = 0;
	for(link = clumpData->link.next; link; link = next){
		next = link->next;
		assoc = CAnimBlendAssociation::FromLink(link);
		if(assoc->UpdateBlend(timeDelta)){
			if(assoc->hierarchy->sequences){
				if(!assoc->nodes || assoc->numNodes < clumpData->numFrames){
					// Said once for an animation, not every frame it stays on a clump.
					static const void *reported[8];
					static int nextReported;
					bool known = false;
					for(int k = 0; k < 8; k++)
						known = known || reported[k] == assoc->hierarchy;
					if(!known){
						reported[nextReported] = assoc->hierarchy;
						nextReported = (nextReported + 1) % 8;
						debug("Skipping anim %s: %d nodes for %d frames\n", assoc->hierarchy->name, assoc->numNodes, clumpData->numFrames);
					}
					continue;
				}
				CAnimManager::UncompressAnimation(assoc->hierarchy);
				if(i < 11)
					updateData.nodes[i++] = assoc->GetNode(0);
				if(assoc->flags & ASSOC_MOVEMENT){
					totalLength += assoc->hierarchy->totalLength/assoc->speed * assoc->blendAmount;
					totalBlend += assoc->blendAmount;
#ifdef MODERN_TPS_COMBAT
					if (tpsMoving && assoc->blendAmount > 0.0f)
						gaitDistance += GetGaitCycleDistance(assoc) * assoc->blendAmount;
#endif
				}else
					updateData.foobar = 1;
			}else
				debug("anim %s is not loaded\n", assoc->hierarchy->name);
		}
	}

	float movementRate = totalLength == 0.0f ? 1.0f : totalBlend / totalLength;
#ifdef MODERN_TPS_COMBAT
	if (tpsMoving && player->m_fMoveSpeed > 0.0f) {
		if (gaitDistance > 0.01f && totalBlend > 0.0f) {
			// Slow the clip itself to limit pace; its root step and feet stay in sync.
			const float maxSpeed = player->m_fMoveSpeed * 1.6f; // metres per second
			const float naturalSpeed = gaitDistance * movementRate / totalBlend;
			movementRate *= Min(1.0f, maxSpeed / naturalSpeed);
		}
	}
#endif
	for(link = clumpData->link.next; link; link = link->next){
		assoc = CAnimBlendAssociation::FromLink(link);
		float clipDelta = timeDelta;
#ifdef MODERN_TPS_COMBAT
		// STARTWALK does not consume the movement association rate.
		if (tpsMoving && assoc->animId == ANIM_STD_STARTWALK)
			clipDelta *= Clamp(player->m_fMoveSpeed / 1.5f, 0.55f, 1.0f);
#endif
		assoc->UpdateTimeStep(clipDelta, movementRate);
	}

	updateData.nodes[i] = nil;

	const auto updateFrames = [&](void (*update)(AnimBlendFrameData *, void *), bool compressed) {
#ifdef MODERN_TPS_COMBAT
		if (tpsStrafe && gTpsCombat.locomotionBlend > 0.0f) {
			const CWeaponInfo *weapon = CWeaponInfo::GetWeaponInfo(player->GetWeapon()->m_eWeaponType);
			// Spine compensation already measures the difference from the unmasked pose.
			const float t = gTpsCombat.locomotionBlend;
			TpsAnimFrameUpdate tpsUpdate = {
				updateData, update, weapon->m_AnimToPlay, t * t * (3.0f - 2.0f * t), compressed,
				false, false, false,
				CQuaternion(0.0f, 0.0f, 0.0f, 1.0f), CQuaternion(0.0f, 0.0f, 0.0f, 1.0f),
				CQuaternion(0.0f, 0.0f, 0.0f, 1.0f), CQuaternion(0.0f, 0.0f, 0.0f, 1.0f),
				nil
			};
			clumpData->ForAllFrames(UpdateTpsAnimFrame, &tpsUpdate);
			ApplyTpsSpineStanceCompensation(tpsUpdate);
			return;
		}
#endif
		clumpData->ForAllFrames(update, &updateData);
	};

#ifdef ANIM_COMPRESSION
	if(clumpData->frames[0].flag & AnimBlendFrameData::COMPRESSED){
		if(IsClumpSkinned(clump))
			updateFrames(FrameUpdateCallBackSkinnedCompressed, true);
		else
			updateFrames(FrameUpdateCallBackNonSkinnedCompressed, true);
	}else
#endif
	if(doRender){
		if(clumpData->frames[0].flag & AnimBlendFrameData::UPDATE_KEYFRAMES)
			RpAnimBlendNodeUpdateKeyframes(clumpData->frames, &updateData, clumpData->numFrames);
		if(IsClumpSkinned(clump))
			updateFrames(FrameUpdateCallBackSkinned, false);
		else
			updateFrames(FrameUpdateCallBackNonSkinned, false);
		clumpData->frames[0].flag &= ~AnimBlendFrameData::UPDATE_KEYFRAMES;
	}else{
		clumpData->ForAllFrames(FrameUpdateCallBackOffscreen, &updateData);
		clumpData->frames[0].flag |= AnimBlendFrameData::UPDATE_KEYFRAMES;
	}

	for(link = clumpData->link.next; link; link = link->next){
		assoc = CAnimBlendAssociation::FromLink(link);
		assoc->UpdateTime(timeDelta, movementRate);
	}
	RwFrameUpdateObjects(RpClumpGetFrame(clump));
}

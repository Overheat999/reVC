#include "common.h"

#include "General.h"
#include "Camera.h"
#include "Renderer.h"
#include "ModelInfo.h"
#include "Performance.h"
#include "StreamTrace.h"
#include "Timer.h"
#include "AnimManager.h"
#include "custompipes.h"

void
CSimpleModelInfo::DeleteRwObject(void)
{
	int i;
	RwFrame *f;
	for(i = 0; i < m_numAtomics; i++)
		if(m_atomics[i]){
			f = RpAtomicGetFrame(m_atomics[i]);
			RpAtomicDestroy(m_atomics[i]);
			RwFrameDestroy(f);
			m_atomics[i] = nil;
			RemoveTexDictionaryRef();
			if(GetAnimFileIndex() != -1)
				CAnimManager::RemoveAnimBlockRef(GetAnimFileIndex());
		}
	m_foliageCutout = 0;
}

RwObject*
CSimpleModelInfo::CreateInstance(void)
{
	RpAtomic *atomic;
	if(m_atomics[0] == nil)
		return nil;
	atomic = RpAtomicClone(m_atomics[0]);
	RpAtomicSetFrame(atomic, RwFrameCreate());
	return (RwObject*)atomic;
}

RwObject*
CSimpleModelInfo::CreateInstance(RwMatrix *matrix)
{
	RpAtomic *atomic;
	RwFrame *frame;

	if(m_atomics[0] == nil)
		return nil;
	atomic = RpAtomicClone(m_atomics[0]);
	frame = RwFrameCreate();
	*RwFrameGetMatrix(frame) = *matrix;
	RpAtomicSetFrame(atomic, frame);
	return (RwObject*)atomic;
}

void
CSimpleModelInfo::Init(void)
{
	m_atomics[0] = nil;
	m_atomics[1] = nil;
	m_atomics[2] = nil;
	m_numAtomics = 0;
	m_firstDamaged  = 0;
	m_wetRoadReflection    = 0;
	m_isDamaged     = 0;
	m_isBigBuilding = 0;
	m_noFade        = 0;
	m_drawLast      = 0;
	m_additive      = 0;
	m_isSubway      = 0;
	m_ignoreLight   = 0;
	m_noZwrite      = 0;
	m_noShadows     = 0;
	m_ignoreDrawDist  = 0;
	m_isCodeGlass     = 0;
	m_isArtistGlass   = 0;
	m_foliageCutout   = 0;
}

// Check once on streaming, not per draw. Mixed scenery (glass, water,
// fences, etc.) must retain its original blending even if it contains leaves.
static bool
IsFoliageGeometry(RpGeometry *geo, bool timed)
{
	if(!geo)
		return false;
	static const char *const textures[] = {
		"foliage256", "fuzzyplant256", "ijb_palmleaf02", "kbplanter_plants1",
		"newtreeleaves128", "newtreeleavesb128", "planta256", "plantb256", "plantc256",
		"yuka256", "vegaspalm01_128", "fc2_palm_bark1", "fc2_palm_leaf1", "fc2_palm_leaf2",
		"palmbark128", "palm_tree_large_trunk", "kbtree3_test", "kbtree4_test",
		"nxg_im_plam_02", "nxg_im_plam_03", "nxg_im_plam_04", "nxg_im_plam_05",
		"nxg_im_plam_05_dead", "nxg_im_plam_06", "nxg_im_plam_07", "nxg_im_plam_08",
		"nxg_prop_tree_palm2_dm_l", "nxg_prop_tree_palm_dm_l",
		"de_london_d", "de_maple_trunk_d", "sjmgrss", "starflower2", "kbgrass_test2"
	};
	bool foliage = false;
	for(int i = 0; i < RpGeometryGetNumMaterials(geo); ++i){
		RpMaterial *mat = RpGeometryGetMaterial(geo, i);
		if(!mat)
			return false;
		RwTexture *tex = RpMaterialGetTexture(mat);
		if(!tex)
			return false;
		const char *name = RwTextureGetName(tex);
		if(!name)
			return false;
		// The hotel's timed plants share geometry with opaque pots and soil.
		// Accessories alone must not opt a model into alpha cutout.
		if(timed && (!CGeneral::faststricmp(name, "kb_teracota_pot64") ||
		             !CGeneral::faststricmp(name, "kb_teracota_pot2_64") ||
		             !CGeneral::faststricmp(name, "dirtgaz64b")))
			continue;
		// Short accessory names are not sufficient to identify a tree.
		if(!CGeneral::faststricmp(name, "a") || !CGeneral::faststricmp(name, "1c") ||
		   !CGeneral::faststricmp(name, "yz1") || !CGeneral::faststricmp(name, "zt1"))
			continue;
		bool known = false;
		for(const char *texture : textures)
			if(!CGeneral::faststricmp(name, texture)){
				known = true;
				break;
			}
		if(!known)
			return false;
		foliage = true;
	}
	return foliage;
}

void
CSimpleModelInfo::SetAtomic(int n, RpAtomic *atomic)
{
	AddTexDictionaryRef();
	if(m_drawLast && !m_additive && !m_noZwrite){
		bool first = true;
		for(int i = 0; i < m_numAtomics; ++i)
			if(i != n && m_atomics[i])
				first = false;
		m_foliageCutout = atomic && (first || m_foliageCutout) &&
		                   IsFoliageGeometry(RpAtomicGetGeometry(atomic), GetModelType() == MITYPE_TIME);
	}
	m_atomics[n] = atomic;
	if(GetAnimFileIndex() != -1)
		CAnimManager::AddAnimBlockRef(GetAnimFileIndex());
	RpGeometry *geo = RpAtomicGetGeometry(atomic);
	if(m_ignoreLight)
		RpGeometrySetFlags(geo, RpGeometryGetFlags(geo) & ~rpGEOMETRYLIGHT);
	if(RpGeometryGetFlags(geo) & rpGEOMETRYNORMALS &&
	   RpGeometryGetNumTriangles(geo) > 200)
		debug("%s has %d polys\n", m_name, RpGeometryGetNumTriangles(geo));

#ifdef EXTENDED_PIPELINES
	if(m_wetRoadReflection)
		CustomPipes::AttachGlossPipe(atomic);
	else
		CustomPipes::AttachWorldPipe(atomic);
#endif
}

void
CSimpleModelInfo::SetLodDistances(float *dist)
{
	m_lodDistances[0] = dist[0];
	m_lodDistances[1] = dist[1];
	m_lodDistances[2] = dist[2];
}

// Alpha belongs to the model, not to each entity or render pass.
static struct ModelFade {
	uint32 frame, elapsed;
} fades[MODELINFOSIZE];

void
CSimpleModelInfo::StartFade(int32 id)
{
	m_alpha = 0;
	fades[id] = {CTimer::GetFrameCounter() - 1, 0};
}

void
CSimpleModelInfo::IncreaseAlpha(int32 id)
{
	if(m_alpha == 255)
		return;
	if(Performance::StreamTime){
		ModelFade &fade = fades[id];
		if(fade.frame != CTimer::GetFrameCounter()){
			fade.frame = CTimer::GetFrameCounter();
			STREAM_TRACE(if(!fade.elapsed && CTimer::GetGameFrameMs()) StreamTrace::Mark("fade_start", id));
			fade.elapsed += CTimer::GetGameFrameMs();
			m_alpha = uint8(Min(255u, (fade.elapsed * 16u * 30u + 500u) / 1000u));
			STREAM_TRACE(if(m_alpha == 255) StreamTrace::Mark("fade_full", id, fade.elapsed));
		}
		return;
	}
	STREAM_TRACE(if(!m_alpha) StreamTrace::Mark("fade_start", id));
	if(m_alpha >= 0xEF)
		m_alpha = 0xFF;
	else
		m_alpha += 0x10;
	STREAM_TRACE(if(m_alpha == 255) StreamTrace::Mark("fade_full", id, -1));
}

float
CSimpleModelInfo::GetLodDistance(int i)
{
	return m_lodDistances[i] * TheCamera.LODDistMultiplier;
}

float
CSimpleModelInfo::GetNearDistance(void)
{
	return m_lodDistances[2] * TheCamera.LODDistMultiplier;
}

float
CSimpleModelInfo::GetLargestLodDistance(void)
{
	float d;
	if(m_firstDamaged == 0 || m_isDamaged)
		d = m_lodDistances[m_numAtomics-1];
	else
		d = m_lodDistances[m_firstDamaged-1];
	return d * TheCamera.LODDistMultiplier;
}

RpAtomic*
CSimpleModelInfo::GetAtomicFromDistance(float dist)
{
	int i;
	i = 0;
	if(m_isDamaged)
		i = m_firstDamaged;
	for(; i < m_numAtomics; i++)
		if(dist < m_lodDistances[i] * TheCamera.LODDistMultiplier)
			return m_atomics[i];
	return nil;
}

RpAtomic*
CSimpleModelInfo::GetFirstAtomicFromDistance(float dist)
{
	if(dist < m_lodDistances[0] * TheCamera.LODDistMultiplier)
		return m_atomics[0];
	return nil;
}

void
CSimpleModelInfo::FindRelatedModel(int32 minID, int32 maxID)
{
	int i;
	CBaseModelInfo *mi;
	for(i = minID; i <= maxID; i++){
		mi = CModelInfo::GetModelInfo(i);
		if(mi && mi != this &&
		   !CGeneral::faststrcmp(GetModelName()+3, mi->GetModelName()+3)){
			assert(mi->IsSimple());
			this->SetRelatedModel((CSimpleModelInfo*)mi);
			return;
		}
	}
}

#define NEAR_DRAW_DIST 0.0f	// 100.0f in liberty city

void
CSimpleModelInfo::SetupBigBuilding(int32 minID, int32 maxID)
{
	CSimpleModelInfo *related;
	if(m_lodDistances[0] > LOD_DISTANCE && GetRelatedModel() == nil){
		m_isBigBuilding = 1;
		FindRelatedModel(minID, maxID);
		related = GetRelatedModel();
		if(related){
			m_lodDistances[2] = related->GetLargestLodDistance()/TheCamera.LODDistMultiplier;
			if(m_drawLast){
				m_drawLast = false;
				debug("%s was draw last\n", GetModelName());
			}
		}else
			m_lodDistances[2] = NEAR_DRAW_DIST;
	}
}

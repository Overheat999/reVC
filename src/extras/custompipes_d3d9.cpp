#define WITHD3D
#include "common.h"

#ifdef RW_D3D9
#include "main.h"
#include "RwHelper.h"
#include "Lights.h"
#include "Timecycle.h"
#include "FileMgr.h"
#include "Clock.h"
#include "Camera.h"
#include "WaterLevel.h"
#include "Weather.h"
#include "TxdStore.h"
#include "Renderer.h"
#include "World.h"
#include "custompipes.h"
#ifdef ACE_SKY_WEATHER
#include "Atmosphere.h"
#endif

#ifdef EXTENDED_PIPELINES

#ifndef LIBRW
#error "Need librw for EXTENDED_PIPELINES"
#endif

extern RwTexture *gpWhiteTexture;	// from vehicle model info

namespace CustomPipes {

enum {
	// rim pipe
	VSLOC_boneMatrices = rw::d3d::VSLOC_afterLights,
	VSLOC_viewVec =	VSLOC_boneMatrices + 64*3,
	VSLOC_rampStart,
	VSLOC_rampEnd,
	VSLOC_rimData,

	// gloss pipe
	VSLOC_eye = rw::d3d::VSLOC_afterLights,

	VSLOC_reflProps,
	VSLOC_specLights
};

/*
 * Neo Vehicle pipe
 */

static void *neoVehicle_VS;
static void *neoVehicle_PS;

void
uploadSpecLights(void)
{
	struct VsLight {
		rw::RGBAf color;
		float pos[4];	// unused
		rw::V3d dir;
		float power;
	} specLights[1 + NUMEXTRADIRECTIONALS];
	memset(specLights, 0, sizeof(specLights));
	for(int i = 0; i < 1+NUMEXTRADIRECTIONALS; i++)
		specLights[i].power = 1.0f;
	float power = Power.Get();
	Color speccol = SpecColor.Get();
	specLights[0].color.red = speccol.r;
	specLights[0].color.green = speccol.g;
	specLights[0].color.blue = speccol.b;
	specLights[0].dir = pDirect->getFrame()->getLTM()->at;
	specLights[0].power = power;
	for(int i = 0; i < NUMEXTRADIRECTIONALS; i++){
		if(pExtraDirectionals[i]->getFlags() & rw::Light::LIGHTATOMICS){
			specLights[1+i].color = pExtraDirectionals[i]->color;
			specLights[1+i].dir = pExtraDirectionals[i]->getFrame()->getLTM()->at;
			specLights[1+i].power = power*2.0f;
		}
	}
	rw::d3d::d3ddevice->SetVertexShaderConstantF(VSLOC_specLights, (float*)&specLights, 3*(1 + NUMEXTRADIRECTIONALS));
}

void
vehicleRenderCB(rw::Atomic *atomic, rw::d3d9::InstanceDataHeader *header)
{
	using namespace rw;
	using namespace rw::d3d;
	using namespace rw::d3d9;

	// TODO: make this less of a kludge
	if(VehiclePipeSwitch == VEHICLEPIPE_MATFX){
		matFXGlobals.pipelines[rw::platform]->render(atomic);
		return;
	}

	int vsBits;
	rw::uint32 flags = atomic->geometry->flags;
	setStreamSource(0, header->vertexStream[0].vertexBuffer, 0, header->vertexStream[0].stride);
	setIndices(header->indexBuffer);
	setVertexDeclaration(header->vertexDeclaration);

	vsBits = lightingCB_Shader(atomic);
	uploadSpecLights();
	uploadMatrices(atomic->getFrame()->getLTM());

	setVertexShader(neoVehicle_VS);

	V3d eyePos = rw::engine->currentCamera->getFrame()->getLTM()->pos;
	d3ddevice->SetVertexShaderConstantF(VSLOC_eye, (float*)&eyePos, 1);

	float reflProps[4];
	reflProps[0] = Fresnel.Get();
	reflProps[1] = SpecColor.Get().a;

	d3d::setTexture(1, EnvMapTex);

	SetRenderState(SRCBLEND, BLENDONE);

	InstanceData *inst = header->inst;
	for(rw::uint32 i = 0; i < header->numMeshes; i++){
		Material *m = inst->material;

		SetRenderState(VERTEXALPHA, inst->vertexAlpha || m->color.alpha != 255);

		reflProps[2] = m->surfaceProps.specular * VehicleShininess;
		reflProps[3] = m->surfaceProps.specular == 0.0f ? 0.0f : VehicleSpecularity;
		d3ddevice->SetVertexShaderConstantF(VSLOC_reflProps, reflProps, 1);

		setMaterial(flags, m->color, m->surfaceProps);

		if(m->texture)
			d3d::setTexture(0, m->texture);
		else
			d3d::setTexture(0, gpWhiteTexture);
		setPixelShader(neoVehicle_PS);

		drawInst(header, inst);
		inst++;
	}

	d3d::setTexture(1, nil);

	SetRenderState(SRCBLEND, BLENDSRCALPHA);
}

void
CreateVehiclePipe(void)
{
	if(CFileMgr::LoadFile("neo/carTweakingTable.dat", work_buff, sizeof(work_buff), "r") <= 0)
		printf("Error: couldn't open 'neo/carTweakingTable.dat'\n");
	else{
		char *fp = (char*)work_buff;
		fp = ReadTweakValueTable(fp, Fresnel);
		fp = ReadTweakValueTable(fp, Power);
		fp = ReadTweakValueTable(fp, DiffColor);
		fp = ReadTweakValueTable(fp, SpecColor);
	}

#include "shaders/obj/neoVehicle_VS.inc"
	neoVehicle_VS = rw::d3d::createVertexShader(neoVehicle_VS_cso);
	assert(neoVehicle_VS);

#include "shaders/obj/neoVehicle_PS.inc"
	neoVehicle_PS = rw::d3d::createPixelShader(neoVehicle_PS_cso);
	assert(neoVehicle_PS);


	rw::d3d9::ObjPipeline *pipe = rw::d3d9::ObjPipeline::create();
	pipe->instanceCB = rw::d3d9::defaultInstanceCB;
	pipe->uninstanceCB = rw::d3d9::defaultUninstanceCB;
	pipe->renderCB = vehicleRenderCB;
	vehiclePipe = pipe;
}

void
DestroyVehiclePipe(void)
{
	rw::d3d::destroyVertexShader(neoVehicle_VS);
	neoVehicle_VS = nil;

	rw::d3d::destroyPixelShader(neoVehicle_PS);
	neoVehicle_PS = nil;

	((rw::d3d9::ObjPipeline*)vehiclePipe)->destroy();
	vehiclePipe = nil;
}



/*
 * Neo World pipe
 */

static void *neoWorld_VS;
static void *neoWorldVC_PS;

bool TerrainShaderEnable = true;
float TerrainMacro = 0.085f, TerrainDetail = 0.03f, TerrainBlend = 0.40f, SandWarmth = 1.0f;
float WetSandHeight = 0.80f, WetSandAbsorption = 0.28f;
static void *terrainVS, *terrainDualVS, *terrainPS;

static int
TerrainKind(rw::Material *m)
{
	if(!m->texture)
		return 0;
	CustomMatExt *ext = GetCustomMatExt(m);
	const char *name = m->texture->name;
	static_assert(sizeof(ext->terrainName) == sizeof(m->texture->name), "texture name size");
	if(ext->terrainKind >= 0 && !memcmp(ext->terrainName, name, sizeof(ext->terrainName)))
		return ext->terrainKind;
	memcpy(ext->terrainName, name, sizeof(ext->terrainName));
	// 1/2: tileable sand/grass; 3: mixed LOD; 4/5: preserve painted UV borders.
	static const struct { const char *name; int8 kind; } kinds[] = {
		{"sand256",1}, {"whitesand_256",1}, {"dt_sandyshore1",4}, {"dt_sandyshore2",4},
		{"whitesand_32",1}, {"lod2_whitesand_32",1},
		{"Grass_128HV",2}, {"Bow_church_grass_gen",5}, {"golf_greengrass",2},
		{"golf_heavygrass",2}, {"grassgrn256",2}, {"dt_bmx_grass",5}, {"dt_dirttrack_grass",5},
		{"dt_dirttrack_grassend",5}, {"dt_grass_sand",5}, {"Grass_64HV",2}, {"lod2_Grass_64HV",2},
		{"golf_fairway1",5}, {"golf_fairway3",5}, {"gf_isleLOD1",3},
		{"LODgolfisland3",3}, {"LODgolfisland4",3}, {"LODgolfisland5",3}
	};
	ext->terrainKind = 0;
	for(const auto &entry : kinds)
		if(!_strnicmp(name, entry.name, sizeof(ext->terrainName))){
			ext->terrainKind = entry.kind;
			break;
		}
	return ext->terrainKind;
}

static void
BindTerrain(int kind, bool dual)
{
	const CVector &eye = TheCamera.GetPosition();
	const CVector &sun = CTimeCycle::GetSunDirection();
#ifdef ACE_SKY_WEATHER
	const float clouds = CAtmosphere::GetOvercast();
	const float sunLit = CAtmosphere::GetSunLitScale();
#else
	const float clouds = Max(CWeather::CloudCoverage, Max(CWeather::Rain, CWeather::Foggyness));
	const float sunLit = 1.0f;
#endif
	const float daylight = Clamp(sun.z * 4.0f, 0.0f, 1.0f) * Clamp(1.0f - clouds, 0.0f, 1.0f) * sunLit;
	const float params[] = {
		eye.x, eye.y, eye.z, CWaterLevel::GetOpenSeaBaseZ(),
		sun.x, sun.y, sun.z, WetSandHeight,
		TerrainMacro, TerrainDetail, float(kind), daylight,
		SandWarmth, WetSandAbsorption, kind <= 2 ? TerrainBlend : 0.0f, 0
	};
	rw::d3d::setVertexShader(dual ? terrainDualVS : terrainVS);
	rw::d3d::setPixelShader(terrainPS);
	rw::d3d::d3ddevice->SetPixelShaderConstantF(2, params, 4);
}

static void
worldRenderCB(rw::Atomic *atomic, rw::d3d9::InstanceDataHeader *header)
{
	using namespace rw;
	using namespace rw::d3d;
	using namespace rw::d3d9;

	const bool terrain = TerrainShaderEnable && terrainVS && terrainDualVS && terrainPS &&
	                     atomic->geometry->numTexCoordSets > 0 && !(atomic->geometry->flags & Geometry::NORMALS);
	if(!LightmapEnable){
		bool found = false;
		if(terrain)
			for(rw::uint32 i = 0; i < header->numMeshes && !found; ++i)
				found = TerrainKind(header->inst[i].material) != 0;
		if(!found){
			defaultRenderCB_Shader(atomic, header);
			return;
		}
	}

	int vsBits;
	setStreamSource(0, header->vertexStream[0].vertexBuffer, 0, header->vertexStream[0].stride);
	setIndices(header->indexBuffer);
	setVertexDeclaration(header->vertexDeclaration);

	vsBits = lightingCB_Shader(atomic);
	uploadMatrices(atomic->getFrame()->getLTM());


	float lightfactor[4];

	InstanceData *inst = header->inst;
	for(rw::uint32 i = 0; i < header->numMeshes; i++){
		Material *m = inst->material;

		const int kind = terrain ? TerrainKind(m) : 0;
		Texture *dual = LightmapEnable && MatFX::getEffects(m) == MatFX::DUAL ?
		                 MatFX::get(m)->getDualTexture() : nil;
		const float blend = dual ? WorldLightmapBlend.Get()*LightmapMult : 0.0f;
		lightfactor[0] = lightfactor[1] = lightfactor[2] = blend;
		lightfactor[3] = LightmapEnable ? m->color.alpha/255.0f : 1.0f;
		d3d::setTexture(1, dual);
		d3d::setTexture(0, m->texture ? m->texture : gpWhiteTexture);
		d3ddevice->SetPixelShaderConstantF(1, lightfactor, 1);
		SetRenderState(VERTEXALPHA, inst->vertexAlpha || m->color.alpha != 255);
		if(LightmapEnable){
			RGBA color = { 255, 255, 255, m->color.alpha };
			setMaterial(color, m->surfaceProps);
		}else
			setMaterial(atomic->geometry->flags, m->color, m->surfaceProps);

		if(kind && (!dual || atomic->geometry->numTexCoordSets >= 2))
			BindTerrain(kind, dual != nil);
		else if(LightmapEnable){
			setVertexShader(dual ? neoWorld_VS : default_amb_VS);
			setPixelShader(neoWorldVC_PS);
		}else{
			// Other meshes in a mixed atomic retain librw's default lighting.
			setVertexShader(!(vsBits & VSLIGHT_MASK) ? default_amb_VS :
			                (vsBits & VSLIGHT_MASK) == VSLIGHT_DIRECT ? default_amb_dir_VS : default_all_VS);
			setPixelShader(m->texture ? default_tex_PS : default_PS);
		}
		drawInst(header, inst);
		inst++;
	}
	d3d::setTexture(1, nil);
}

void
CreateWorldPipe(void)
{
	if(CFileMgr::LoadFile("neo/worldTweakingTable.dat", work_buff, sizeof(work_buff), "r") <= 0)
		printf("Error: couldn't open 'neo/worldTweakingTable.dat'\n");
	else
		ReadTweakValueTable((char*)work_buff, WorldLightmapBlend);

#include "shaders/obj/default_UV2_VS.inc"
	neoWorld_VS = rw::d3d::createVertexShader(default_UV2_VS_cso);
	assert(neoWorld_VS);

#include "shaders/obj/neoWorldVC_PS.inc"
	neoWorldVC_PS = rw::d3d::createPixelShader(neoWorldVC_PS_cso);
	assert(neoWorldVC_PS);
#include "shaders/obj/terrain_VS.inc"
#include "shaders/obj/terrain_dual_VS.inc"
#include "shaders/obj/terrain_PS.inc"
	terrainVS = rw::d3d::createVertexShader((void*)terrain_VS_cso);
	terrainDualVS = rw::d3d::createVertexShader((void*)terrain_dual_VS_cso);
	terrainPS = rw::d3d::createPixelShader((void*)terrain_PS_cso);
	if(!terrainVS || !terrainDualVS || !terrainPS)
		printf("Terrain shaders unavailable, using original world shading.\n");


	rw::d3d9::ObjPipeline *pipe = rw::d3d9::ObjPipeline::create();
	pipe->instanceCB = rw::d3d9::defaultInstanceCB;
	pipe->uninstanceCB = rw::d3d9::defaultUninstanceCB;
	pipe->renderCB = worldRenderCB;
	worldPipe = pipe;
}

void
DestroyWorldPipe(void)
{
	rw::d3d::destroyVertexShader(neoWorld_VS);
	neoWorld_VS = nil;
	rw::d3d::destroyPixelShader(neoWorldVC_PS);
	neoWorldVC_PS = nil;
	if(terrainVS) rw::d3d::destroyVertexShader(terrainVS);
	if(terrainDualVS) rw::d3d::destroyVertexShader(terrainDualVS);
	if(terrainPS) rw::d3d::destroyPixelShader(terrainPS);
	terrainVS = terrainDualVS = terrainPS = nil;


	((rw::d3d9::ObjPipeline*)worldPipe)->destroy();
	worldPipe = nil;
}




/*
 * Neo Gloss pipe
 */

static void *neoGloss_VS;
static void *neoGloss_PS;

static void
glossRenderCB(rw::Atomic *atomic, rw::d3d9::InstanceDataHeader *header)
{
	worldRenderCB(atomic, header);

	using namespace rw;
	using namespace rw::d3d;
	using namespace rw::d3d9;

	if(!GlossEnable)
		return;

	setVertexShader(neoGloss_VS);
	setPixelShader(neoGloss_PS);

	V3d eyePos = rw::engine->currentCamera->getFrame()->getLTM()->pos;
	d3ddevice->SetVertexShaderConstantF(VSLOC_eye, (float*)&eyePos, 1);
	d3ddevice->SetPixelShaderConstantF(1, (float*)&GlossMult, 1);

	SetRenderState(VERTEXALPHA, TRUE);
	SetRenderState(SRCBLEND, BLENDONE);
	SetRenderState(DESTBLEND, BLENDONE);
	SetRenderState(ZWRITEENABLE, FALSE);
	SetRenderState(ALPHATESTFUNC, ALPHAALWAYS);

	InstanceData *inst = header->inst;
	for(rw::uint32 i = 0; i < header->numMeshes; i++){
		Material *m = inst->material;

		if(m->texture){
			Texture *tex = GetGlossTex(m);
			if(tex){
				d3d::setTexture(0, tex);
				drawInst(header, inst);
			}
		}
		inst++;
	}

	SetRenderState(ZWRITEENABLE, TRUE);
	SetRenderState(ALPHATESTFUNC, ALPHAGREATEREQUAL);
	SetRenderState(SRCBLEND, BLENDSRCALPHA);
	SetRenderState(DESTBLEND, BLENDINVSRCALPHA);
}

void
CreateGlossPipe(void)
{
#include "shaders/obj/neoGloss_VS.inc"
	neoGloss_VS = rw::d3d::createVertexShader(neoGloss_VS_cso);
	assert(neoGloss_VS);

#include "shaders/obj/neoGloss_PS.inc"
	neoGloss_PS = rw::d3d::createPixelShader(neoGloss_PS_cso);
	assert(neoGloss_PS);


	rw::d3d9::ObjPipeline *pipe = rw::d3d9::ObjPipeline::create();
	pipe->instanceCB = rw::d3d9::defaultInstanceCB;
	pipe->uninstanceCB = rw::d3d9::defaultUninstanceCB;
	pipe->renderCB = glossRenderCB;
	glossPipe = pipe;
}

void
DestroyGlossPipe(void)
{
	rw::d3d::destroyVertexShader(neoGloss_VS);
	neoGloss_VS = nil;

	rw::d3d::destroyPixelShader(neoGloss_PS);
	neoGloss_PS = nil;

	((rw::d3d9::ObjPipeline*)glossPipe)->destroy();
	glossPipe = nil;
}



/*
 * Neo Rim pipes
 */

static void *neoRim_VS;
static void *neoRimSkin_VS;

static void
uploadRimData(bool enable)
{
	using namespace rw;
	using namespace rw::d3d;

	V3d viewVec = rw::engine->currentCamera->getFrame()->getLTM()->at;
	d3ddevice->SetVertexShaderConstantF(VSLOC_viewVec, (float*)&viewVec, 1);
	float rimData[4];
	rimData[0] = Offset.Get();
	rimData[1] = Scale.Get();
	if(enable)
		rimData[2] = Scaling.Get()*RimlightMult;
	else
		rimData[2] = 0.0f;
	rimData[3] = 0.0f;
	d3ddevice->SetVertexShaderConstantF(VSLOC_rimData, rimData, 1);
	Color col = RampStart.Get();
	d3ddevice->SetVertexShaderConstantF(VSLOC_rampStart, (float*)&col, 1);
	col = RampEnd.Get();
	d3ddevice->SetVertexShaderConstantF(VSLOC_rampEnd, (float*)&col, 1);
}

static void
rimRenderCB(rw::Atomic *atomic, rw::d3d9::InstanceDataHeader *header)
{
	using namespace rw;
	using namespace rw::d3d;
	using namespace rw::d3d9;

	if(!RimlightEnable){
		defaultRenderCB_Shader(atomic, header);
		return;
	}

	int vsBits;
	rw::uint32 flags = atomic->geometry->flags;
	setStreamSource(0, header->vertexStream[0].vertexBuffer, 0, header->vertexStream[0].stride);
	setIndices(header->indexBuffer);
	setVertexDeclaration(header->vertexDeclaration);

	vsBits = lightingCB_Shader(atomic);
	uploadMatrices(atomic->getFrame()->getLTM());

	setVertexShader(neoRim_VS);

	uploadRimData(atomic->geometry->flags & Geometry::LIGHT);

	InstanceData *inst = header->inst;
	for(rw::uint32 i = 0; i < header->numMeshes; i++){
		Material *m = inst->material;

		SetRenderState(VERTEXALPHA, inst->vertexAlpha || m->color.alpha != 255);

		setMaterial(flags, m->color, m->surfaceProps);

		if(m->texture){
			d3d::setTexture(0, m->texture);
			setPixelShader(default_tex_PS);
		}else
			setPixelShader(default_PS);

		drawInst(header, inst);
		inst++;
	}
}

static void
rimSkinRenderCB(rw::Atomic *atomic, rw::d3d9::InstanceDataHeader *header)
{
	using namespace rw;
	using namespace rw::d3d;
	using namespace rw::d3d9;

	if(!RimlightEnable){
		skinRenderCB(atomic, header);
		return;
	}

	int vsBits;
	rw::uint32 flags = atomic->geometry->flags;
	setStreamSource(0, (IDirect3DVertexBuffer9*)header->vertexStream[0].vertexBuffer,
	                           0, header->vertexStream[0].stride);
	setIndices((IDirect3DIndexBuffer9*)header->indexBuffer);
	setVertexDeclaration((IDirect3DVertexDeclaration9*)header->vertexDeclaration);

	vsBits = lightingCB_Shader(atomic);
	uploadMatrices(atomic->getFrame()->getLTM());

	uploadSkinMatrices(atomic);

	setVertexShader(neoRimSkin_VS);

	uploadRimData(atomic->geometry->flags & Geometry::LIGHT);

	InstanceData *inst = header->inst;
	for(rw::uint32 i = 0; i < header->numMeshes; i++){
		Material *m = inst->material;

		SetRenderState(VERTEXALPHA, inst->vertexAlpha || m->color.alpha != 255);

		setMaterial(flags, m->color, m->surfaceProps);

		if(inst->material->texture){
			d3d::setTexture(0, m->texture);
			setPixelShader(default_tex_PS);
		}else
			setPixelShader(default_PS);

		drawInst(header, inst);
		inst++;
	}
}

void
CreateRimLightPipes(void)
{
	if(CFileMgr::LoadFile("neo/rimTweakingTable.dat", work_buff, sizeof(work_buff), "r") <= 0)
		printf("Error: couldn't open 'neo/rimTweakingTable.dat'\n");
	else{
		char *fp = (char*)work_buff;
		fp = ReadTweakValueTable(fp, RampStart);
		fp = ReadTweakValueTable(fp, RampEnd);
		fp = ReadTweakValueTable(fp, Offset);
		fp = ReadTweakValueTable(fp, Scale);
		fp = ReadTweakValueTable(fp, Scaling);
	}


#include "shaders/obj/neoRim_VS.inc"
	neoRim_VS = rw::d3d::createVertexShader(neoRim_VS_cso);
	assert(neoRim_VS);

#include "shaders/obj/neoRimSkin_VS.inc"
	neoRimSkin_VS = rw::d3d::createVertexShader(neoRimSkin_VS_cso);
	assert(neoRimSkin_VS);


	rw::d3d9::ObjPipeline *pipe = rw::d3d9::ObjPipeline::create();
	pipe->instanceCB = rw::d3d9::defaultInstanceCB;
	pipe->uninstanceCB = rw::d3d9::defaultUninstanceCB;
	pipe->renderCB = rimRenderCB;
	rimPipe = pipe;

	pipe = rw::d3d9::ObjPipeline::create();
	pipe->instanceCB = rw::d3d9::skinInstanceCB;
	pipe->uninstanceCB = nil;
	pipe->renderCB = rimSkinRenderCB;
	rimSkinPipe = pipe;
}

void
DestroyRimLightPipes(void)
{
	rw::d3d::destroyVertexShader(neoRim_VS);
	neoRim_VS = nil;

	rw::d3d::destroyVertexShader(neoRimSkin_VS);
	neoRimSkin_VS = nil;

	((rw::d3d9::ObjPipeline*)rimPipe)->destroy();
	rimPipe = nil;

	((rw::d3d9::ObjPipeline*)rimSkinPipe)->destroy();
	rimSkinPipe = nil;
}

}

#endif

#ifdef NEW_RENDERER
#include <vector>

#ifndef LIBRW
#error "Need librw for NEW_PIPELINES"
#endif

namespace WorldRender
{

struct BuildingInst
{
	rw::RawMatrix combinedMat;
	rw::d3d9::InstanceDataHeader *instHeader;
	uint8 fadeAlpha;
	bool lighting;
};
static std::vector<BuildingInst> blendInsts[3];

void
ClearForFrame(void)
{
	for(auto &pass : blendInsts)
		pass.clear();
}

static RwRGBAReal black;

static void
SetMatrix(BuildingInst *building, rw::Matrix *worldMat)
{
	using namespace rw;
	RawMatrix world, worldview;
	Camera *cam = engine->currentCamera;
	convMatrix(&world, worldMat);
	RawMatrix::mult(&worldview, &world, &cam->devView);
	RawMatrix::mult(&building->combinedMat, &worldview, &cam->devProj);
}

static bool
IsTextureTransparent(RwTexture *tex)
{
	if(tex == nil || tex->raster == nil)
		return false;
	return PLUGINOFFSET(rw::d3d::D3dRaster, tex->raster, rw::d3d::nativeRasterOffset)->hasAlpha;
}

// Render all opaque meshes and put atomics that needs blending
// into the deferred list.
void
AtomicFirstPass(RpAtomic *atomic, int pass)
{
	using namespace rw;
	using namespace rw::d3d;
	using namespace rw::d3d9;

	BuildingInst building;

	atomic->getPipeline()->instance(atomic);
	building.instHeader = (d3d9::InstanceDataHeader*)atomic->geometry->instData;
	assert(building.instHeader != nil);
	assert(building.instHeader->platform == PLATFORM_D3D9);
	building.fadeAlpha = 255;
	building.lighting = !!(atomic->geometry->flags & rw::Geometry::LIGHT);
	rw::uint32 flags = atomic->geometry->flags;

	bool setupDone = false;
	bool defer = false;
	SetMatrix(&building, atomic->getFrame()->getLTM());

	InstanceData *inst = building.instHeader->inst;
	for(rw::uint32 i = 0; i < building.instHeader->numMeshes; i++, inst++){
		Material *m = inst->material;

		if(inst->vertexAlpha || m->color.alpha != 255 ||
		   IsTextureTransparent(m->texture)){
			defer = true;
			continue;
		}

		// alright we're rendering this atomic
		if(!setupDone){
			setStreamSource(0, building.instHeader->vertexStream[0].vertexBuffer, 0, building.instHeader->vertexStream[0].stride);
			setIndices(building.instHeader->indexBuffer);
			setVertexDeclaration(building.instHeader->vertexDeclaration);
			setVertexShader(default_amb_VS);
			d3ddevice->SetVertexShaderConstantF(VSLOC_combined, (float*)&building.combinedMat, 4);
			if(building.lighting)
				setAmbient(pAmbient->color);
			else
				setAmbient(black);
			setupDone = true;
		}

		setMaterial(flags, m->color, m->surfaceProps);

		if(m->texture){
			d3d::setTexture(0, m->texture);
			setPixelShader(default_tex_PS);
		}else
			setPixelShader(default_PS);

		drawInst(building.instHeader, inst);
	}
	if(defer)
		blendInsts[pass].push_back(building);
}

void
AtomicFullyTransparent(RpAtomic *atomic, int pass, int fadeAlpha)
{
	using namespace rw;
	using namespace rw::d3d;
	using namespace rw::d3d9;

	BuildingInst building;

	atomic->getPipeline()->instance(atomic);
	building.instHeader = (d3d9::InstanceDataHeader*)atomic->geometry->instData;
	assert(building.instHeader != nil);
	assert(building.instHeader->platform == PLATFORM_D3D9);
	building.fadeAlpha = fadeAlpha;
	building.lighting = !!(atomic->geometry->flags & rw::Geometry::LIGHT);
	SetMatrix(&building, atomic->getFrame()->getLTM());
	blendInsts[pass].push_back(building);
}

void
RenderBlendPass(int pass)
{
	using namespace rw;
	using namespace rw::d3d;
	using namespace rw::d3d9;

	setVertexShader(default_amb_VS);

	for(BuildingInst &building : blendInsts[pass]){

		setStreamSource(0, building.instHeader->vertexStream[0].vertexBuffer, 0, building.instHeader->vertexStream[0].stride);
		setIndices(building.instHeader->indexBuffer);
		setVertexDeclaration(building.instHeader->vertexDeclaration);
		d3ddevice->SetVertexShaderConstantF(VSLOC_combined, (float*)&building.combinedMat, 4);
		if(building.lighting)
			setAmbient(pAmbient->color);
		else
			setAmbient(black);

		InstanceData *inst = building.instHeader->inst;
		for(rw::uint32 j = 0; j < building.instHeader->numMeshes; j++, inst++){
			Material *m = inst->material;
			if(!inst->vertexAlpha && m->color.alpha == 255 && !IsTextureTransparent(m->texture) && building.fadeAlpha == 255)
				continue;	// already done this one

			rw::RGBA color = m->color;
			color.alpha = (color.alpha * building.fadeAlpha)/255;
			setMaterial(color, m->surfaceProps);	// always modulate here

			if(m->texture){
				d3d::setTexture(0, m->texture);
				setPixelShader(default_tex_PS);
			}else
				setPixelShader(default_PS);

			drawInst(building.instHeader, inst);
		}
	}
}
}
#endif

#if defined(ACE_OCEAN_SHADER) && defined(LIBRW)
#include "Camera.h"
#include "Timer.h"

#if defined(__has_include)
#if __has_include("src/d3d/rwd3dimpl.h")
#define ACE_HAS_LIBRW_D3D_IMPL_H 1
#include "src/d3d/rwd3dimpl.h"
#endif
#else
#define ACE_HAS_LIBRW_D3D_IMPL_H 1
#include "src/d3d/rwd3dimpl.h"
#endif

#ifndef ACE_HAS_LIBRW_D3D_IMPL_H
namespace rw {
namespace d3d {
void addDynamicVB(uint32 length, uint32 fvf, IDirect3DVertexBuffer9 **buf);
void removeDynamicVB(IDirect3DVertexBuffer9 **buf);
void addDynamicIB(uint32 length, IDirect3DIndexBuffer9 **buf);
void removeDynamicIB(IDirect3DIndexBuffer9 **buf);
}
}
#endif

namespace CustomPipes {

enum {
	OCEAN_MAX_VERTS = 512,
	OCEAN_MAX_INDICES = 1024
};

bool OceanShaderEnable = true;
static void *ocean_VS = nil;
static void *ocean_PS = nil;
static void *oceanDecl = nil;
static IDirect3DVertexBuffer9 *oceanVB = nil;
static IDirect3DIndexBuffer9 *oceanIB = nil;
static bool s_bOceanVBRegistered = false;
static bool s_bOceanIBRegistered = false;
static rw::Texture *oceanNormalTex = nil;
static rw::Texture *oceanShoreTex = nil;
static float s_fOceanPhase = 0.0f;
static uint32 s_uLastOceanFrame = 0xFFFFFFFFU;
static bool s_bOceanRetryPending;
static uint32 s_uOceanCreateFailureTime;
static bool s_bOceanFrameActive;
static bool s_bOceanFrameFailed;
static bool s_bOceanSubmitted;
static bool s_bOceanFailureLogged;
static float s_fOceanWaveAngle = 0.0f;
static float s_fOceanWindAmp = 0.0f;
static float s_fOceanFadeEndDist = 0.0f;
static float s_fOceanInvFadeSpan = 0.0f;

static bool
FailOceanFrame(const char *operation, HRESULT hr)
{
	if(!s_bOceanFailureLogged){
		debug("OceanShader: %s failed (0x%08lX); falling back to Im3D.\n", operation, (unsigned long)hr);
		s_bOceanFailureLogged = true;
	}
	s_bOceanFrameFailed = true;
	return false;
}

static bool
EnsureOceanResources(void)
{
	using namespace rw::d3d;
	if(s_bOceanRetryPending && CTimer::GetTimeInMillisecondsPauseMode() - s_uOceanCreateFailureTime < 2000U)
		return false;
	s_bOceanRetryPending = false;
	if(!d3ddevice)
		return FailOceanFrame("device unavailable", D3DERR_DEVICELOST);
	const HRESULT status = d3ddevice->TestCooperativeLevel();
	if(FAILED(status))
		return FailOceanFrame("TestCooperativeLevel", status);
	if(ocean_VS && ocean_PS && oceanDecl && oceanVB && oceanIB)
		return true;

	if(ocean_VS == nil){
#include "shaders/obj/ocean_VS.inc"
		ocean_VS = rw::d3d::createVertexShader(ocean_VS_cso);
	}
	if(ocean_PS == nil){
#include "shaders/obj/ocean_PS.inc"
		ocean_PS = rw::d3d::createPixelShader(ocean_PS_cso);
	}
	if(oceanDecl == nil){
		static rw::d3d9::VertexElement elements[5] = {
			{ 0, 0, D3DDECLTYPE_FLOAT3, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_POSITION, 0 },
			{ 0, (uint16)offsetof(rw::d3d::Im3DVertex, normal), D3DDECLTYPE_FLOAT3, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_NORMAL, 0 },
			{ 0, (uint16)offsetof(rw::d3d::Im3DVertex, color), D3DDECLTYPE_D3DCOLOR, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_COLOR, 0 },
			{ 0, (uint16)offsetof(rw::d3d::Im3DVertex, u), D3DDECLTYPE_FLOAT2, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_TEXCOORD, 0 },
			D3DDECL_END()
		};
		oceanDecl = rw::d3d9::createVertexDeclaration(elements);
	}
	if(ocean_VS == nil || ocean_PS == nil || oceanDecl == nil){
		const HRESULT state = d3ddevice->TestCooperativeLevel();
		if(FAILED(state))
			return FailOceanFrame("TestCooperativeLevel", state);
		// Keep valid objects and rate-limit retries on unsupported devices.
		s_uOceanCreateFailureTime = CTimer::GetTimeInMillisecondsPauseMode();
		s_bOceanRetryPending = true;
		return FailOceanFrame("shader or vertex declaration creation", E_FAIL);
	}

	const UINT vertexBytes = OCEAN_MAX_VERTS * sizeof(Im3DVertex);
	const UINT indexBytes = OCEAN_MAX_INDICES * sizeof(uint16);
#ifdef ACE_HAS_LIBRW_D3D_IMPL_H
	const DWORD usage = D3DUSAGE_WRITEONLY | D3DUSAGE_DYNAMIC;
#endif
	if(!oceanVB){
#ifdef ACE_HAS_LIBRW_D3D_IMPL_H
		HRESULT hr = d3ddevice->CreateVertexBuffer(vertexBytes, usage, 0, D3DPOOL_DEFAULT, &oceanVB, nil);
		if(FAILED(hr))
			return FailOceanFrame("CreateVertexBuffer", hr);
		++d3d9Globals.numVertexBuffers;
#else
		oceanVB = static_cast<IDirect3DVertexBuffer9*>(createVertexBuffer(vertexBytes, 0, true));
		if(!oceanVB)
			return FailOceanFrame("createVertexBuffer", E_FAIL);
#endif
		if(!s_bOceanVBRegistered){
			addDynamicVB(vertexBytes, 0, &oceanVB);
			s_bOceanVBRegistered = true;
		}
	}
	if(!oceanIB){
#ifdef ACE_HAS_LIBRW_D3D_IMPL_H
		HRESULT hr = d3ddevice->CreateIndexBuffer(indexBytes, usage, D3DFMT_INDEX16, D3DPOOL_DEFAULT, &oceanIB, nil);
		if(FAILED(hr))
			return FailOceanFrame("CreateIndexBuffer", hr);
		++d3d9Globals.numIndexBuffers;
#else
		oceanIB = static_cast<IDirect3DIndexBuffer9*>(createIndexBuffer(indexBytes, true));
		if(!oceanIB)
			return FailOceanFrame("createIndexBuffer", E_FAIL);
#endif
		if(!s_bOceanIBRegistered){
			addDynamicIB(indexBytes, &oceanIB);
			s_bOceanIBRegistered = true;
		}
	}
	return true;
}

void
DestroyOceanShaders(void)
{
	if(rw::d3d::d3ddevice && (oceanVB || oceanIB || oceanDecl || ocean_VS || ocean_PS)){
		rw::d3d::setStreamSource(0, nil, 0, 0);
		rw::d3d::setIndices(nil);
		rw::d3d::setVertexDeclaration(nil);
		rw::d3d::setVertexShader(nil);
		rw::d3d::setPixelShader(nil);
		rw::d3d::setTexture(1, nil);
		rw::d3d::setTexture(2, nil);
	}

	if(s_bOceanVBRegistered){
		rw::d3d::removeDynamicVB(&oceanVB);
		s_bOceanVBRegistered = false;
	}
	if(s_bOceanIBRegistered){
		rw::d3d::removeDynamicIB(&oceanIB);
		s_bOceanIBRegistered = false;
	}
	if(oceanVB)
		rw::d3d::destroyVertexBuffer(oceanVB);
	if(oceanIB)
		rw::d3d::destroyIndexBuffer(oceanIB);
	oceanVB = nil;
	oceanIB = nil;
	if(ocean_VS){
		rw::d3d::destroyVertexShader(ocean_VS);
		ocean_VS = nil;
	}
	if(ocean_PS){
		rw::d3d::destroyPixelShader(ocean_PS);
		ocean_PS = nil;
	}
	if(oceanDecl){
		rw::d3d9::destroyVertexDeclaration(oceanDecl);
		oceanDecl = nil;
	}
	s_fOceanPhase = 0.0f;
	s_uLastOceanFrame = 0xFFFFFFFFU;
	s_bOceanRetryPending = false;
	s_bOceanFrameActive = s_bOceanFrameFailed = s_bOceanSubmitted = false;
	s_bOceanFailureLogged = false;
	SetOceanNearWaveParams(0.0f, 0.0f, 0.0f, 0.0f);
}

void
SetOceanNormalTexture(rw::Texture *tex)
{
	oceanNormalTex = tex;
}

void
SetOceanShoreTexture(rw::Texture *tex)
{
	oceanShoreTex = tex;
}

bool
IsOceanShaderActive(void)
{
	return s_bOceanFrameActive;
}

bool
ShouldRenderLegacySunReflection(void)
{
	return s_uLastOceanFrame == CTimer::GetFrameCounter() &&
	       !s_bOceanSubmitted && (!s_bOceanFrameActive || s_bOceanFrameFailed);
}

void
SetOceanNearWaveParams(float waveAngle, float windAmp, float fadeEndDist, float invFadeSpan)
{
	s_fOceanWaveAngle = waveAngle;
	s_fOceanWindAmp = windAmp;
	s_fOceanFadeEndDist = fadeEndDist;
	s_fOceanInvFadeSpan = invFadeSpan;
}

float
OceanVertexOffset(float x, float y)
{
	// Match ocean_VS at mesh vertices, including the distance and altitude fades.
	if(s_fOceanWindAmp <= 0.0001f)
		return 0.0f;
	const CVector &cam = TheCamera.GetPosition();
	float dist = Sqrt(SQR(x - cam.x) + SQR(y - cam.y));
	float weight = Clamp((s_fOceanFadeEndDist - dist) * s_fOceanInvFadeSpan, 0.0f, 1.0f);
	float phase = (x + y + 16.0f) * (TWOPI / 32.0f) + s_fOceanWaveAngle;
	return Sin(phase) * s_fOceanWindAmp * weight;
}

void
BeginOceanFrame(void)
{
	uint32 curFrame = CTimer::GetFrameCounter();
	if(s_uLastOceanFrame == curFrame)
		return;
	// Keep both passes on one mesh even if a later submission needs Im3D.
	if(s_bOceanSubmitted && !s_bOceanFrameFailed)
		s_bOceanFailureLogged = false;
	s_bOceanFrameFailed = s_bOceanSubmitted = false;
	if(!OceanShaderEnable)
		s_bOceanRetryPending = false;
	s_bOceanFrameActive = OceanShaderEnable && oceanNormalTex && oceanShoreTex && EnsureOceanResources();
	s_uLastOceanFrame = curFrame;
	if(!CTimer::GetIsPaused()){
		float windClamp = Clamp(CWeather::Wind, 0.0f, 1.5f);
		float dt = Clamp(CTimer::GetTimeStepInSeconds(), 0.0f, 0.1f);
		float windScale = 0.85f + 0.55f * windClamp;
		s_fOceanPhase += dt * windScale;
		if(s_fOceanPhase >= 1000.0f)
			s_fOceanPhase -= 1000.0f;
	}
}

bool
RenderOceanBuffer(const void *verts, int32 numVerts, const uint16 *indices, int32 numIndices)
{
	if(!s_bOceanFrameActive || s_bOceanFrameFailed)
		return false;
	if(!verts || !indices || numVerts <= 0 || numIndices < 3 || numIndices % 3 ||
	   numVerts > OCEAN_MAX_VERTS || numIndices > OCEAN_MAX_INDICES)
		return FailOceanFrame("invalid batch", D3DERR_INVALIDCALL);
	if(!oceanVB || !oceanIB || !rw::d3d::d3ddevice)
		return FailOceanFrame("device unavailable", D3DERR_DEVICELOST);

	const UINT vertexBytes = numVerts * sizeof(rw::d3d::Im3DVertex);
	const UINT indexBytes = numIndices * sizeof(uint16);
	void *locked = nil;
	HRESULT hr = oceanVB->Lock(0, vertexBytes, &locked, D3DLOCK_DISCARD);
	if(FAILED(hr))
		return FailOceanFrame("vertex buffer lock", hr);
	memcpy(locked, verts, vertexBytes);
	hr = oceanVB->Unlock();
	if(FAILED(hr))
		return FailOceanFrame("vertex buffer unlock", hr);

	hr = oceanIB->Lock(0, indexBytes, &locked, D3DLOCK_DISCARD);
	if(FAILED(hr))
		return FailOceanFrame("index buffer lock", hr);
	memcpy(locked, indices, indexBytes);
	hr = oceanIB->Unlock();
	if(FAILED(hr))
		return FailOceanFrame("index buffer unlock", hr);

	const CVector &camPos = TheCamera.GetPosition();
	float windClamp = Clamp(CWeather::Wind, 0.0f, 1.5f);
	float timeSec = s_fOceanPhase;

	CVector sunDir = CTimeCycle::GetSunDirection();
	float sunHorizonVis = Clamp((sunDir.z + 0.05f) / 0.20f, 0.0f, 1.0f);
	if(sunDir.MagnitudeSqr() > 0.001f)
		sunDir.Normalise();
	else
		sunDir = CVector(0.0f, 1.0f, 0.0f);
#ifdef ACE_SKY_WEATHER
	float overcast = CAtmosphere::GetOvercast();
	const float sunLit = CAtmosphere::GetSunLitScale();
#else
	float overcast = Clamp(Max(CWeather::Rain, Max(CWeather::CloudCoverage, CWeather::Foggyness * 0.85f)), 0.0f, 1.0f);
	const float sunLit = 1.0f;
#endif
	float weatherCalm = 1.0f - 0.78f * overcast;

	float skyBotR = CTimeCycle::GetSkyBottomRed() / 255.0f;
	float skyBotG = CTimeCycle::GetSkyBottomGreen() / 255.0f;
	float skyBotB = CTimeCycle::GetSkyBottomBlue() / 255.0f;
	float skyTopR = CTimeCycle::GetSkyTopRed() / 255.0f;
	float skyTopG = CTimeCycle::GetSkyTopGreen() / 255.0f;
	float skyTopB = CTimeCycle::GetSkyTopBlue() / 255.0f;
	float altBlend = Clamp((camPos.z - 60.0f) / 340.0f, 0.0f, 1.0f);

	// Keep the sunset tint near the horizon and fade to warm-white daylight as the sun rises.
	const float highSun = Clamp((sunDir.z - 0.28f) / 0.35f, 0.0f, 1.0f);
	const float coreR = CTimeCycle::GetSunCoreRed() / 255.0f;
	const float coreG = CTimeCycle::GetSunCoreGreen() / 255.0f;
	const float coreB = CTimeCycle::GetSunCoreBlue() / 255.0f;
	const float sunsetR = (CTimeCycle::GetSunCoreRed() + CTimeCycle::GetSunCoronaRed()) * (0.5f / 255.0f) * 1.25f;
	const float sunsetG = (CTimeCycle::GetSunCoreGreen() + CTimeCycle::GetSunCoronaGreen()) * (0.5f / 255.0f) * 1.25f;
	const float sunsetB = (CTimeCycle::GetSunCoreBlue() + CTimeCycle::GetSunCoronaBlue()) * (0.5f / 255.0f) * 1.25f;
	const float coreLum = Clamp(0.299f * coreR + 0.587f * coreG + 0.114f * coreB, 0.35f, 1.0f);
	const float sunR = sunsetR + (coreLum * 1.02f - sunsetR) * highSun;
	const float sunG = sunsetG + (coreLum * 0.99f - sunsetG) * highSun;
	const float sunB = sunsetB + (coreLum * 0.93f - sunsetB) * highSun;
	const float wideGain = 0.48f + (0.14f - 0.48f) * highSun;
	const float sparkGain = 1.30f + (0.95f - 1.30f) * highSun;

	float skyLum = 0.299f * skyBotR + 0.587f * skyBotG + 0.114f * skyBotB;
	float dayScale = Clamp(skyLum * 1.45f, 0.16f, 1.05f);

	float moonFactor = 0.0f;
	if(sunHorizonVis < 0.05f && overcast < 0.55f)
		moonFactor = (1.0f - sunHorizonVis / 0.05f) * (1.0f - overcast);
	float windFoamGain = Clamp((windClamp - 0.45f) * 0.85f, 0.0f, 0.65f);

	float c[9 * 4] = {
		// c1: camPosTime
		camPos.x, camPos.y, camPos.z, timeSec,
		// c2: sunDirWeather
		sunDir.x, sunDir.y, sunDir.z, weatherCalm,
		// c3: skyHorizon
		skyBotR, skyBotG, skyBotB, altBlend,
		// c4: skyZenith (w = dayScale for shallow tint)
		skyTopR, skyTopG, skyTopB, dayScale,
		// c5: sunCol
		sunR, sunG, sunB, sunHorizonVis * sunLit,
		// c6: deepOceanCol + F0
		0.010f * dayScale, 0.048f * dayScale, 0.125f * dayScale, 0.022f,
		// c7: waveScales + fresnelPow
		1.0f / 36.0f, 1.0f / 128.0f, 1.0f / 440.0f, 5.2f,
		// c8: waveSpeeds (phase already wind-integrated on CPU -> x=1.0, wideGain, sparkGain, bumpStrength)
		1.0f, wideGain, sparkGain, 0.96f + 0.25f * Min(windClamp, 1.2f),
		// c9: oceanExtra (x = overcast, y = windFoamGain, z = moonFactor, w = unused)
		overcast, windFoamGain, moonFactor, 0.0f
	};

	float vsC[2 * 4] = {
		// c41: oceanWaveVS (waveAngle, windAmp, fadeEndDist, invFadeSpan)
		s_fOceanWaveAngle, s_fOceanWindAmp, s_fOceanFadeEndDist, s_fOceanInvFadeSpan,
		// c42: oceanCamXY
		camPos.x, camPos.y, 0.0f, 0.0f
	};

	rw::d3d::uploadMatrices();
	rw::d3d::setStreamSource(0, oceanVB, 0, sizeof(rw::d3d::Im3DVertex));
	rw::d3d::setVertexDeclaration(oceanDecl);
	rw::d3d::setIndices(oceanIB);
	rw::d3d::setVertexShader(ocean_VS);
	rw::d3d::setPixelShader(ocean_PS);
	rw::d3d::setTexture(1, oceanNormalTex);
	rw::d3d::setTexture(2, oceanShoreTex);
	rw::d3d::flushCache();
	IDirect3DDevice9 *device = rw::d3d::d3ddevice;
	hr = device->SetVertexShaderConstantF(41, vsC, 2);
	if(SUCCEEDED(hr))
		hr = device->SetPixelShaderConstantF(1, c, 9);
	if(SUCCEEDED(hr))
		hr = device->DrawIndexedPrimitive(D3DPT_TRIANGLELIST, 0, 0, numVerts, 0, numIndices / 3);

	rw::d3d::setTexture(1, nil);
	rw::d3d::setTexture(2, nil);
	rw::d3d::setVertexShader(nil);
	rw::d3d::setPixelShader(nil);
	if(FAILED(hr))
		return FailOceanFrame("shader constants or draw", hr);
	s_bOceanSubmitted = true;
	return true;
}

}
#endif

#endif

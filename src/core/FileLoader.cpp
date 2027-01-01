#include "common.h"
#include "VehicleConfig.h"
#include "PedConfig.h"
#include <ctype.h>
#include <cmath>
#include "main.h"

#include "General.h"
#include "Quaternion.h"
#include "ModelInfo.h"
#include "ModelIndices.h"
#include "TempColModels.h"
#include "VisibilityPlugins.h"
#include "FileMgr.h"
#include "MapMode.h"
#include "HandlingMgr.h"
#include "CarCtrl.h"
#include "PedType.h"
#include "AnimManager.h"
#include "Game.h"
#include "RwHelper.h"
#include "NodeName.h"
#include "TxdStore.h"
#include "PathFind.h"
#include "ObjectData.h"
#include "DummyObject.h"
#include "World.h"
#include "Zones.h"
#include "ZoneCull.h"
#include "CdStream.h"
#include "FileLoader.h"
#include "MemoryHeap.h"
#include "Streaming.h"
#include "ColStore.h"
#include "Occlusion.h"
#include "Pools.h"

char CFileLoader::ms_line[256];

const char*
GetFilename(const char *filename)
{
	char *s = strrchr((char*)filename, '\\');
	return s ? s+1 : filename;
}

void
LoadingScreenLoadingFile(const char *filename)
{
	sprintf(gString, "Loading %s", GetFilename(filename));
	LoadingScreen("Loading the Game", gString, nil);
}

// Optional paired palm clusters. Keep the original distant buildings in the
// big-building list; only ordinary sector buildings participate in collision.
static int16 palmDetail[MODELINFOSIZE];

static void
LoadPalmClusters(void)
{
	memset(palmDetail, 0, sizeof(palmDetail));
	int fd = CFileMgr::OpenFile("DATA\\MAPS\\PALMS\\PALMS.DAT", "r");
	if(fd <= 0)
		return;
	int col = CFileMgr::OpenFile("DATA\\MAPS\\PALMS\\PALMS.COL", "rb");
	if(col <= 0){
		CFileMgr::CloseFile(fd);
		return;
	}
	CFileMgr::CloseFile(col);
	int lineNo = 0;
	for(char *row = CFileLoader::LoadLine(fd); row; row = CFileLoader::LoadLine(fd)){
		++lineNo;
		int base, id, range;
		char name[24];
		if(sscanf(row, "%d %23s %d %d", &base, name, &id, &range) != 4 ||
		   base <= 0 || base >= MODELINFOSIZE || id < PALM_DETAIL_FIRST || id > PALM_DETAIL_LAST ||
		   range < 1 || range >= 299 || CModelInfo::GetModelInfo(id) || palmDetail[base]){
			debug("LoadPalmClusters: skipping line %d ('%s') - invalid entry or ID conflict\n", lineNo, row);
			continue;
		}
		CBaseModelInfo *model = CModelInfo::GetModelInfo(base);
		if(!model || model->GetModelType() != MITYPE_SIMPLE || CGeneral::faststrcmp(model->GetModelName(), name)){
			debug("LoadPalmClusters: skipping line %d - base %d ('%s') missing, non-simple, or case mismatch\n", lineNo, base, name);
			continue;
		}
		CSimpleModelInfo *src = (CSimpleModelInfo*)model;
		if(src->m_numAtomics != 1 || src->GetRelatedModel()){
			debug("LoadPalmClusters: skipping line %d - base %d ('%s') numAtomics=%d or already paired\n", lineNo, base, name, src->m_numAtomics);
			continue;
		}
		char definition[80];
		if(src->m_isBigBuilding)
			sprintf(definition, "%d vcp%d generic 1 %d 134", id, base, range);
		else
			sprintf(definition, "%d vcp%d generic 2 %d 299 132", id, base, range);
		CFileLoader::LoadObject(definition);
		palmDetail[base] = id;
	}
	CFileMgr::CloseFile(fd);
	CFileLoader::LoadCollisionFile("DATA\\MAPS\\PALMS\\PALMS.COL", 0);
}

// Palm bounds include low billboard corners. Only the trunk boxes indicate
// whether the cluster needs to be drawn before transparent water.
static bool
IsBuildingUnderwater(float z, const CColModel &col, bool palmCluster)
{
	if(palmCluster && col.numBoxes > 0 && col.boxes){
		for(int i = 0; i < col.numBoxes; ++i)
			if(z + col.boxes[i].min.z < 6.0f)
				return true;
		return false;
	}
	return z + col.boundingBox.min.z < 6.0f;
}

// These outdoor alpha models have buried roots or low corners on foliage
// cards. Keep the crown behind the transparent water pass only if the
// midpoint is submerged too. Do not apply this to reflections or scenery.
static bool
IsAboveWaterFoliage(CSimpleModelInfo *model, const CColModel &col, float z, int area)
{
	if((area != AREA_MAIN_MAP && area != AREA_EVERYWHERE) || !model->m_drawLast ||
	   z + (col.boundingBox.min.z + col.boundingBox.max.z) * 0.5f < 6.0f)
		return false;
	static const char *const names[] = {
		"veg_palm04", "veg_palm02", "veg_palwee01", "veg_palwee02", "veg_palmbig14",
		"veg_treea1", "new_bushtest", "xpolytrees3_dt", "odrv_bushes", "nhaitiplnt14",
		"washbuild231"
	};
	for(const char *name : names)
		if(!strcasecmp(model->GetModelName(), name))
			return true;
	return false;
}

// Append after the authored IPLs so existing building indices remain stable.
static void
AddPalmBuildings(void)
{
	CBuildingPool *pool = CPools::GetBuildingPool();
	int freeSlots = pool->GetNoOfFreeSpaces();
	int needed = 0;
	for(int i = 0; i < pool->GetSize(); ++i){
		CBuilding *src = pool->GetSlot(i);
		if(src && src->bIsBIGBuilding && palmDetail[src->GetModelIndex()])
			++needed;
	}
	if(needed > freeSlots){
		debug("AddPalmBuildings: need %d building slots but only %d free; skipping palm pairing\n", needed, freeSlots);
		return;
	}
	for(int i = 0; i < pool->GetSize() && freeSlots > 0; ++i){
		CBuilding *src = pool->GetSlot(i);
		if(!src || !src->bIsBIGBuilding)
			continue;
		int id = palmDetail[src->GetModelIndex()];
		if(!id)
			continue;
		CSimpleModelInfo *lod = (CSimpleModelInfo*)CModelInfo::GetModelInfo(src->GetModelIndex());
		CSimpleModelInfo *detail = (CSimpleModelInfo*)CModelInfo::GetModelInfo(id);
		CBuilding *tree = new CBuilding;
		--freeSlots;
		tree->SetModelIndexNoCreate(id);
		tree->GetMatrix() = src->GetMatrix();
		tree->m_area = src->m_area;
		tree->m_level = CTheZones::GetLevelFromPosition(&tree->GetPosition());
		tree->bUnderwater = IsBuildingUnderwater(tree->GetPosition().z, *detail->GetColModel(), true);
		CWorld::Add(tree);
		// The distant cards are a separate entity. Keep both sides of the
		// handoff in the same alpha pass, even while detail is streaming.
		src->bUnderwater = tree->bUnderwater;
		lod->m_drawLast = detail->m_drawLast;
		lod->SetRelatedModel(detail);
		lod->m_lodDistances[2] = detail->m_lodDistances[0];
	}
}

static void
CloseLevelFile(int fd, const char *filename)
{
	const bool failed = CFileMgr::ReadFailed(fd);
	if(CFileMgr::CloseFile(fd) != 0 || failed)
		MapMode::FatalAssetError("Level file read failed", filename);
}

void
CFileLoader::LoadLevel(const char *filename)
{
	int fd;
	RwTexDictionary *savedTxd;
	bool objectsLoaded;
	char levelLine[sizeof(ms_line)];

	savedTxd = RwTexDictionaryGetCurrent();
	objectsLoaded = false;
	if(savedTxd == nil){
		savedTxd = RwTexDictionaryCreate();
		RwTexDictionarySetCurrent(savedTxd);
	}
	fd = CFileMgr::OpenFile(filename, "r");
	if(fd <= 0)
		MapMode::FatalAssetError("Cannot open level DAT", filename);

	// Nested IDE, palm and collision loaders reuse ms_line.
	while(CFileMgr::ReadLine(fd, levelLine, sizeof(levelLine))){
		char *path;
		const char *kind = MapMode::SplitLevelLine(levelLine, path);
		if(!kind)
			continue;

		if(!strcmp(kind, "EXIT"))
			break;

		if(!strcmp(kind, "IMAGEPATH")){
			RwImageSetPath(path);
		}else if(!strcmp(kind, "TEXDICTION")){
			PUSH_MEMID(MEMID_TEXTURES);
			LoadingScreenLoadingFile(path);
			RwTexDictionary *txd = LoadTexDictionary(path);
			AddTexDictionaries(savedTxd, txd);
			RwTexDictionaryDestroy(txd);
			POP_MEMID();
		}else if(!strcmp(kind, "COLFILE")){
			LoadingScreenLoadingFile(path);
			LoadCollisionFile(path, 0);
		}else if(!strcmp(kind, "MODELFILE")){
			LoadingScreenLoadingFile(path);
			LoadModelFile(path);
		}else if(!strcmp(kind, "HIERFILE")){
			LoadingScreenLoadingFile(path);
			LoadClumpFile(path);
		}else if(!strcmp(kind, "IDE")){
			LoadingScreenLoadingFile(path);
			LoadObjectTypes(path);
		}else if(!strcmp(kind, "IPL")){
			if(!objectsLoaded){
				PedConfig::RegisterIniModels();
				LoadPalmClusters();
				LoadingScreenLoadingFile("Collision");
				PUSH_MEMID(MEMID_WORLD);
				CObjectData::Initialise("DATA\\OBJECT.DAT");
				CStreaming::Init();
				for(int base = 0; base < MODELINFOSIZE; ++base){
					int id = palmDetail[base];
					if(id){
						CColModel *col = CModelInfo::GetModelInfo(id)->GetColModel();
						if(!CStreaming::IsObjectInCdImage(id) || !col || !col->numBoxes)
							palmDetail[base] = 0;
					}
				}
				POP_MEMID();
				PUSH_MEMID(MEMID_COLLISION);
				CColStore::LoadAllCollision();
				POP_MEMID();
				for(int i = 0; i < MODELINFOSIZE; i++)
					if(CModelInfo::GetModelInfo(i))
						CModelInfo::GetModelInfo(i)->ConvertAnimFileIndex();
				objectsLoaded = true;
			}
			PUSH_MEMID(MEMID_WORLD);
			LoadingScreenLoadingFile(path);
			LoadScene(path);
			POP_MEMID();
		}else if(!strcmp(kind, "SPLASH")){
#ifndef DISABLE_LOADING_SCREEN
			LoadSplash(GetRandomSplashScreen());
#endif
#ifndef GTA_PS2
		}else if(!strcmp(kind, "CDIMAGE")){
			if(objectsLoaded || !CdStreamAddImage(path))
				MapMode::FatalAssetError("Late or unavailable CDIMAGE", path);
#endif
		}
	}

	CloseLevelFile(fd, filename);
	if(objectsLoaded)
		AddPalmBuildings();
	RwTexDictionarySetCurrent(savedTxd);

	int i;
	for(i = 1; i < COLSTORESIZE; i++)
		if(CColStore::GetSlot(i))
			CColStore::GetBoundingBox(i).Grow(120.0f);
	CWorld::RepositionCertainDynamicObjects();
	CColStore::RemoveAllCollision();
}

char*
CFileLoader::LoadLine(int fd)
{
	int i;
	char *line;

	if(CFileMgr::ReadLine(fd, ms_line, 256) == false)
		return nil;
	for(i = 0; ms_line[i] != '\0'; i++)
		if(ms_line[i] < ' ' || ms_line[i] == ',')
			ms_line[i] = ' ';
	for(line = ms_line; *line <= ' ' && *line != '\0'; line++);
	return line;
}

RwTexDictionary*
CFileLoader::LoadTexDictionary(const char *filename)
{
	RwTexDictionary *txd;
	RwStream *stream;

	txd = nil;
	stream = RwStreamOpen(rwSTREAMFILENAME, rwSTREAMREAD, filename);
	debug("Loading texture dictionary file %s\n", filename);
	if(stream){
		if(RwStreamFindChunk(stream, rwID_TEXDICTIONARY, nil, nil))
			txd = RwTexDictionaryGtaStreamRead(stream);
		RwStreamClose(stream, nil);
	}
	if(txd == nil)
		MapMode::FatalAssetError("Invalid level texture dictionary", filename);
	return txd;
}

struct ColHeader
{
	uint32 ident;
	uint32 size;
};

static uint8*
GetCollisionScratchBuffer(uint32 dataSize, uint8 **dynBuf)
{
	if(dataSize > sizeof(work_buff)){
		*dynBuf = new uint8[dataSize];
		return *dynBuf;
	}
	*dynBuf = nil;
	return work_buff;
}

static void
InstallCollisionModel(CBaseModelInfo *mi, uint8 *data, uint8 slot, char *name)
{
	CColModel *model = mi->GetColModel();
	if(model && mi->DoesOwnColModel()){
		model->RemoveCollisionVolumes();
	}else{
		model = new CColModel;
		mi->SetColModel(model, true);
	}
	model->level = slot;
	model->ownsCollisionVolumes = true;
	CFileLoader::LoadCollisionModel(data, *model, name);
}

static bool
ValidCollisionData(const uint8 *data, uint32 bytes)
{
	// Bounding volumes, then five count-prefixed arrays in the VC COLL layout.
	const uint32 strides[] = {20, 24, 28, 12, 16};
	uint32 pos = 40;
	for(uint32 stride : strides){
		if(pos > bytes || bytes - pos < 4)
			return false;
		int16 count;
		memcpy(&count, data + pos, sizeof(count));
		pos += 4;
		if(count < 0 || (uint32)count > (bytes - pos) / stride)
			return false;
		pos += (uint32)count * stride;
	}
	return true;
}

void
CFileLoader::LoadCollisionFile(const char *filename, uint8 colSlot)
{
	int fd;
	char modelname[24];
	CBaseModelInfo *mi;
	ColHeader header;

	PUSH_MEMID(MEMID_COLLISION);

	debug("Loading collision file %s\n", filename);
	fd = CFileMgr::OpenFile(filename, "rb");
	int32 remaining = CFileMgr::GetFileSize(fd);
	if(remaining <= 0)
		MapMode::FatalAssetError("Missing or empty collision file", filename);
	while(remaining > 0){
		if(CFileMgr::Read(fd, (char*)&header, sizeof(header)) != sizeof(header) ||
		   header.ident != 'LLOC' || header.size < 84 || remaining < (int32)sizeof(header) ||
		   header.size > remaining - sizeof(header))
			MapMode::FatalAssetError("Invalid COL record", filename);
		remaining -= sizeof(header) + header.size;
		uint8 *dynBuf = nil;
		uint8 *colData = GetCollisionScratchBuffer(header.size, &dynBuf);
		if(CFileMgr::Read(fd, (char*)colData, header.size) != header.size ||
		   !ValidCollisionData(colData + 24, header.size - 24)){
			delete[] dynBuf;
			MapMode::FatalAssetError("Truncated collision data", filename);
		}
		memcpy(modelname, colData, 23);
		modelname[23] = '\0';

		mi = CModelInfo::GetModelInfo(modelname, nil);
		if(mi){
			InstallCollisionModel(mi, colData+24, colSlot, modelname);
		}else{
			debug("colmodel %s can't find a modelinfo\n", modelname);
		}
		delete[] dynBuf;
	}

	CloseLevelFile(fd, filename);

	POP_MEMID();
}


bool
CFileLoader::LoadCollisionFileFirstTime(uint8 *buffer, uint32 size, uint8 colSlot)
{
	const uint32 archiveBytes = size;
	uint32 modelsize;
	char modelname[24];
	CBaseModelInfo *mi;
	ColHeader *header;
	int modelIndex;

	while(size > 8){
		header = (ColHeader*)buffer;
		modelsize = header->size;
		if(header->ident != 'LLOC')
			return size < archiveBytes && size < CDSTREAM_SECTOR_SIZE;
		if(modelsize < 84 || modelsize > size - 8 || !ValidCollisionData(buffer + 32, modelsize - 24))
			return false;
		uint32 payloadSize = modelsize - 24;
		uint8 *dynBuf = nil;
		uint8 *colData = ((uintptr)(buffer + 32) & 3) == 0 ? (buffer + 32) : GetCollisionScratchBuffer(payloadSize, &dynBuf);
		if(colData != buffer + 32)
			memcpy(colData, buffer+32, payloadSize);
		memcpy(modelname, buffer+8, 23);
		modelname[23] = '\0';
		size -= 32 + payloadSize;
		buffer += 32 + payloadSize;
		if(modelsize > 15*1024)
			debug("colmodel %s is huge, size %d\n", modelname, modelsize);

		mi = CModelInfo::GetModelInfo(modelname, &modelIndex);
		if(mi){
			CColStore::IncludeModelIndex(colSlot, modelIndex);
			InstallCollisionModel(mi, colData, colSlot, modelname);
		}else{
			debug("colmodel %s can't find a modelinfo\n", modelname);
		}
		delete[] dynBuf;
	}
	return size < archiveBytes;
}

bool
CFileLoader::LoadCollisionFile(uint8 *buffer, uint32 size, uint8 colSlot)
{
	const uint32 archiveBytes = size;
	uint32 modelsize;
	char modelname[24];
	CBaseModelInfo *mi;
	ColHeader *header;

	while(size > 8){
		header = (ColHeader*)buffer;
		modelsize = header->size;
		if(header->ident != 'LLOC')
			return size < archiveBytes && size < CDSTREAM_SECTOR_SIZE;
		if(modelsize < 84 || modelsize > size - 8 || !ValidCollisionData(buffer + 32, modelsize - 24))
			return false;
		uint32 payloadSize = modelsize - 24;
		uint8 *dynBuf = nil;
		uint8 *colData = ((uintptr)(buffer + 32) & 3) == 0 ? (buffer + 32) : GetCollisionScratchBuffer(payloadSize, &dynBuf);
		if(colData != buffer + 32)
			memcpy(colData, buffer+32, payloadSize);
		memcpy(modelname, buffer+8, 23);
		modelname[23] = '\0';
		size -= 32 + payloadSize;
		buffer += 32 + payloadSize;
		if(modelsize > 15*1024)
			debug("colmodel %s is huge, size %d\n", modelname, modelsize);

		mi = CModelInfo::GetModelInfo(modelname, CColStore::GetSlot(colSlot)->minIndex, CColStore::GetSlot(colSlot)->maxIndex);
		if(mi){
			InstallCollisionModel(mi, colData, colSlot, modelname);
		}else{
			debug("colmodel %s can't find a modelinfo\n", modelname);
		}
		delete[] dynBuf;
	}
	return size < archiveBytes;
}

void
CFileLoader::LoadCollisionModel(uint8 *buf, CColModel &model, char *modelname)
{
	int i;

	model.boundingSphere.radius = *(float*)(buf);
	model.boundingSphere.center.x = *(float*)(buf+4);
	model.boundingSphere.center.y = *(float*)(buf+8);
	model.boundingSphere.center.z = *(float*)(buf+12);
	model.boundingBox.min.x = *(float*)(buf+16);
	model.boundingBox.min.y = *(float*)(buf+20);
	model.boundingBox.min.z = *(float*)(buf+24);
	model.boundingBox.max.x = *(float*)(buf+28);
	model.boundingBox.max.y = *(float*)(buf+32);
	model.boundingBox.max.z = *(float*)(buf+36);
	model.numSpheres = *(int16*)(buf+40);
	buf += 44;
	if(model.numSpheres > 0){
		model.spheres = (CColSphere*)RwMalloc(model.numSpheres*sizeof(CColSphere));
		REGISTER_MEMPTR(&model.spheres);
		for(i = 0; i < model.numSpheres; i++){
			model.spheres[i].Set(*(float*)buf, *(CVector*)(buf+4), buf[16], buf[17]);
			buf += 20;
		}
	}else
		model.spheres = nil;

	model.numLines = *(int16*)buf;
	buf += 4;
	if(model.numLines > 0){
		//model.lines = (CColLine*)RwMalloc(model.numLines*sizeof(CColLine));
		REGISTER_MEMPTR(&model.lines);
		for(i = 0; i < model.numLines; i++){
			//model.lines[i].Set(*(CVector*)buf, *(CVector*)(buf+12));
			buf += 24;
		}
	}else
		model.lines = nil;
	model.numLines = 0;
	model.lines = nil;

	model.numBoxes = *(int16*)buf;
	buf += 4;
	if(model.numBoxes > 0){
		model.boxes = (CColBox*)RwMalloc(model.numBoxes*sizeof(CColBox));
		REGISTER_MEMPTR(&model.boxes);
		for(i = 0; i < model.numBoxes; i++){
			model.boxes[i].Set(*(CVector*)buf, *(CVector*)(buf+12), buf[24], buf[25]);
			buf += 28;
		}
	}else
		model.boxes = nil;

	int32 numVertices = *(int16*)buf;
	buf += 4;
	if(numVertices > 0){
		model.vertices = (CompressedVector*)RwMalloc(numVertices*sizeof(CompressedVector));
		REGISTER_MEMPTR(&model.vertices);
		for(i = 0; i < numVertices; i++){
			model.vertices[i].Set(*(float*)buf, *(float*)(buf+4), *(float*)(buf+8));
#if 0
			if(Abs(*(float*)buf) >= 256.0f ||
			   Abs(*(float*)(buf+4)) >= 256.0f ||
			   Abs(*(float*)(buf+8)) >= 256.0f)
				printf("%s:Collision volume too big\n", modelname);
#endif
			buf += 12;
		}
	}else
		model.vertices = nil;

	model.numTriangles = *(int16*)buf;
	buf += 4;
	if(model.numTriangles > 0){
		model.triangles = (CColTriangle*)RwMalloc(model.numTriangles*sizeof(CColTriangle));
		REGISTER_MEMPTR(&model.triangles);
		for(i = 0; i < model.numTriangles; i++){
			model.triangles[i].Set(*(int32*)buf, *(int32*)(buf+4), *(int32*)(buf+8), buf[12]);
			buf += 16;
		}
	}else
		model.triangles = nil;
}

static void
GetNameAndLOD(char *nodename, char *name, int *n)
{
	char *underscore = nil;
	for(char *s = nodename; *s != '\0'; s++){
		if(s[0] == '_' && (s[1] == 'l' || s[1] == 'L') && isdigit(s[2]))
			underscore = s;
	}
	if(underscore){
		strncpy(name, nodename, underscore - nodename);
		name[underscore - nodename] = '\0';
		*n = atoi(underscore + 2);
	}else{
		strncpy(name, nodename, 24);
		*n = 0;
	}
}

RpAtomic*
CFileLoader::FindRelatedModelInfoCB(RpAtomic *atomic, void *data)
{
	CSimpleModelInfo *mi;
	char *nodename, name[24];
	int n;
	RpClump *clump = (RpClump*)data;

	nodename = GetFrameNodeName(RpAtomicGetFrame(atomic));
	GetNameAndLOD(nodename, name, &n);
	mi = (CSimpleModelInfo*)CModelInfo::GetModelInfo(name, nil);
	if(mi){
		assert(mi->IsSimple());
		CVisibilityPlugins::SetAtomicRenderCallback(atomic, nil);
		mi->SetAtomic(n, atomic);
		RpClumpRemoveAtomic(clump, atomic);
		RpAtomicSetFrame(atomic, RwFrameCreate());
		CVisibilityPlugins::SetAtomicModelInfo(atomic, mi);
	}else{
		debug("Can't find Atomic %s\n", name);
	}

	return atomic;
}

#ifdef LIBRW
void
InitClump(RpClump *clump)
{
	RpClumpForAllAtomics(clump, ConvertPlatformAtomic, nil);
}
#else
#define InitClump(clump)
#endif

void
CFileLoader::LoadModelFile(const char *filename)
{
	RwStream *stream;
	RpClump *clump;

	debug("Loading model file %s\n", filename);
	stream = RwStreamOpen(rwSTREAMFILENAME, rwSTREAMREAD, filename);
	if(!stream || !RwStreamFindChunk(stream, rwID_CLUMP, nil, nil) || !(clump = RpClumpStreamRead(stream)))
		MapMode::FatalAssetError("Invalid MODELFILE", filename);
	InitClump(clump);
	RpClumpForAllAtomics(clump, FindRelatedModelInfoCB, clump);
	RpClumpDestroy(clump);
	RwStreamClose(stream, nil);
}

void
CFileLoader::LoadClumpFile(const char *filename)
{
	RwStream *stream;
	RpClump *clump;
	char *nodename, name[24];
	int n;
	CClumpModelInfo *mi;

	debug("Loading model file %s\n", filename);
	stream = RwStreamOpen(rwSTREAMFILENAME, rwSTREAMREAD, filename);
	if(!stream)
		MapMode::FatalAssetError("Cannot open HIERFILE", filename);
	bool found = false;
	while(RwStreamFindChunk(stream, rwID_CLUMP, nil, nil)){
		clump = RpClumpStreamRead(stream);
		if(!clump)
			MapMode::FatalAssetError("Invalid HIERFILE clump", filename);
		found = true;
		nodename = GetFrameNodeName(RpClumpGetFrame(clump));
		GetNameAndLOD(nodename, name, &n);
		mi = (CClumpModelInfo*)CModelInfo::GetModelInfo(name, nil);
		if(mi){
			InitClump(clump);
			assert(mi->IsClump());
			mi->SetClump(clump);
		}else
			RpClumpDestroy(clump);
	}
	RwStreamClose(stream, nil);
	if(!found)
		MapMode::FatalAssetError("Empty HIERFILE", filename);
}

bool
CFileLoader::LoadClumpFile(RwStream *stream, uint32 id, CClumpModelInfo *destination)
{
	RpClump *clump;
	CClumpModelInfo *mi;

	if(!RwStreamFindChunk(stream, rwID_CLUMP, nil, nil))
		return false;
	clump = RpClumpStreamRead(stream);
	if(clump == nil)
		return false;
	mi = destination ? destination : (CClumpModelInfo*)CModelInfo::GetModelInfo(id);
	const bool checkPed = id == MI_PLAYER || (PedConfig::IsCandidateId(id) && mi->GetModelType() == MITYPE_PED);
	if(checkPed){
		bool geometryOK = true;
		RpClumpForAllAtomics(clump, [](RpAtomic *atomic, void *data) -> RpAtomic* {
			if(RpAtomicGetGeometry(atomic)) return atomic;
			*(bool*)data = false;
			return nil;
		}, &geometryOK);
		if(!geometryOK){
			Error("FileLoader: missing geometry: %s (%u)\n", mi->GetModelName(), id);
			RpClumpDestroy(clump);
			return false;
		}
	}
	InitClump(clump);
	if(checkPed && !PedConfig::ValidateSkin(clump)){
		Error("FileLoader: invalid ped skin or skeleton: %s (%u)\n", mi->GetModelName(), id);
		RpClumpDestroy(clump);
		return false;
	}
	mi->SetClump(clump);
	return true;
}

bool
CFileLoader::StartLoadClumpFile(RwStream *stream, uint32 id)
{
	if(RwStreamFindChunk(stream, rwID_CLUMP, nil, nil)){
		printf("Start loading %s\n", CModelInfo::GetModelInfo(id)->GetModelName());
		return RpClumpGtaStreamRead1(stream);
	}else{
		printf("FAILED\n");
		return false;
	}
}

bool
CFileLoader::FinishLoadClumpFile(RwStream *stream, uint32 id)
{
	RpClump *clump;
	CClumpModelInfo *mi;

	printf("Finish loading %s\n", CModelInfo::GetModelInfo(id)->GetModelName());
	clump = RpClumpGtaStreamRead2(stream);

	if(clump){
		InitClump(clump);
		mi = (CClumpModelInfo*)CModelInfo::GetModelInfo(id);
		mi->SetClump(clump);
		return true;
	}else{
		printf("FAILED\n");
		return false;
	}
}

CSimpleModelInfo *gpRelatedModelInfo;

bool
CFileLoader::LoadAtomicFile(RwStream *stream, uint32 id)
{
	RpClump *clump;

	if(RwStreamFindChunk(stream, rwID_CLUMP, nil, nil)){
		clump = RpClumpStreamRead(stream);
		if(clump == nil)
			return false;
		InitClump(clump);
		gpRelatedModelInfo = (CSimpleModelInfo*)CModelInfo::GetModelInfo(id);
		RpClumpForAllAtomics(clump, SetRelatedModelInfoCB, clump);
		RpClumpDestroy(clump);
	}
	return true;
}

RpAtomic*
CFileLoader::SetRelatedModelInfoCB(RpAtomic *atomic, void *data)
{
	char *nodename, name[24];
	int n;
	RpClump *clump = (RpClump*)data;

	nodename = GetFrameNodeName(RpAtomicGetFrame(atomic));
	GetNameAndLOD(nodename, name, &n);
	CVisibilityPlugins::SetAtomicRenderCallback(atomic, nil);
	gpRelatedModelInfo->SetAtomic(n, atomic);
	RpClumpRemoveAtomic(clump, atomic);
	RpAtomicSetFrame(atomic, RwFrameCreate());
	CVisibilityPlugins::SetAtomicModelInfo(atomic, gpRelatedModelInfo);
	return atomic;
}

RpClump*
CFileLoader::LoadAtomicFile2Return(const char *filename)
{
	RwStream *stream;
	RpClump *clump;

	clump = nil;
	debug("Loading model file %s\n", filename);
	stream = RwStreamOpen(rwSTREAMFILENAME, rwSTREAMREAD, filename);
	if(RwStreamFindChunk(stream, rwID_CLUMP, nil, nil))
		clump = RpClumpStreamRead(stream);
	if(clump)
		InitClump(clump);
	RwStreamClose(stream, nil);
	return clump;
}

static RwTexture*
MoveTexturesCB(RwTexture *texture, void *pData)
{
	RwTexDictionaryAddTexture((RwTexDictionary*)pData, texture);
	return texture;
}

void
CFileLoader::AddTexDictionaries(RwTexDictionary *dst, RwTexDictionary *src)
{
	RwTexDictionaryForAllTextures(src, MoveTexturesCB, dst);
}

#define isLine3(l, a, b, c) ((l[0] == a) && (l[1] == b) && (l[2] == c))
#define isLine4(l, a, b, c, d) ((l[0] == a) && (l[1] == b) && (l[2] == c) && (l[3] == d))

void
CFileLoader::LoadObjectTypes(const char *filename)
{
	enum {
		NONE,
		OBJS,
		MLO,	// unused but enum still has it
		TOBJ,
		WEAP,
		HIER,
		CARS,
		PEDS,
		PATH,
		TWODFX
	};
	char *line;
	int fd;
	int section;
	int pathIndex;
	int id, pathType;
	int minID, maxID;

	section = NONE;
	minID = INT32_MAX;
	maxID = -1;
	pathIndex = -1;
	debug("Loading object types from %s...\n", filename);

	fd = CFileMgr::OpenFile(filename, "rb");
	if(fd <= 0)
		MapMode::FatalAssetError("Cannot open IDE", filename);
	int lineNo = 0;
	for(line = CFileLoader::LoadLine(fd); line; line = CFileLoader::LoadLine(fd)){
		++lineNo;
		if(*line == '\0' || *line == '#')
			continue;

		if (section == OBJS || section == TOBJ || section == HIER || section == WEAP || section == PEDS || section == CARS) {
			char *endp = nil;
			const long candidate = strtol(line, &endp, 10);
			if (endp != line && (*endp == '\0' || *endp == ' ' || *endp == '\t') &&
			    candidate >= 0 && candidate < MODELINFOSIZE &&
			    CModelInfo::GetModelInfo((int)candidate)) {
				const uint8 existingType = CModelInfo::GetModelInfo((int)candidate)->GetModelType();
				if (section != CARS && existingType == MITYPE_VEHICLE) {
					Error("IDE: %s conflicts with vehicle %ld\n", filename, candidate);
					VehicleConfig::Reject();
					continue;
				}
				if (section != PEDS && existingType == MITYPE_PED && PedConfig::IsCandidateId((int)candidate)) {
					Error("IDE: %s conflicts with extended ped %ld\n", filename, candidate);
					PedConfig::Reject();
					continue;
				}
			}
		}
		if(section == NONE){
			if(isLine4(line, 'o','b','j','s')) section = OBJS;
			else if(isLine4(line, 't','o','b','j')) section = TOBJ;
			else if(isLine4(line, 'w','e','a','p')) section = WEAP;
			else if(isLine4(line, 'h','i','e','r')) section = HIER;
			else if(isLine4(line, 'c','a','r','s')) section = CARS;
			else if(isLine4(line, 'p','e','d','s')) section = PEDS;
			else if(isLine4(line, 'p','a','t','h')) section = PATH;
			else if(isLine4(line, '2','d','f','x')) section = TWODFX;
		}else if(isLine3(line, 'e','n','d')){
			section = NONE;
		}else switch(section){
		case OBJS:
			id = LoadObject(line);
			if(id > maxID) maxID = id;
			if(id < minID) minID = id;
			break;
		case TOBJ:
			id = LoadTimeObject(line);
			if(id > maxID) maxID = id;
			if(id < minID) minID = id;
			break;
		case WEAP:
			LoadWeaponObject(line);
			break;
		case HIER:
			LoadClumpObject(line);
			break;
		case CARS:
			LoadVehicleObject(line);
			break;
		case PEDS:
			LoadPedObject(line);
			break;
		case PATH:
			if(pathIndex == -1){
				id = LoadPathHeader(line, pathType);
				pathIndex = 0;
			}else{
				if(pathType == 0)
					LoadPedPathNode(line, id, pathIndex);
				else if (pathType == 1)
					LoadCarPathNode(line, id, pathIndex, false);
				else if (pathType == 2)
					LoadCarPathNode(line, id, pathIndex, true);
				pathIndex++;
				if(pathIndex == 12)
					pathIndex = -1;
			}
			break;
		case TWODFX:
			Load2dEffect(line, filename, lineNo);
			break;
		}
	}
	CloseLevelFile(fd, filename);

	for(id = minID; id <= maxID; id++){
		CSimpleModelInfo *mi = (CSimpleModelInfo*)CModelInfo::GetModelInfo(id);
		if(mi && mi->IsBuilding())
			mi->SetupBigBuilding(minID, maxID);
	}
}

void
SetModelInfoFlags(CSimpleModelInfo *mi, uint32 flags)
{
	mi->m_wetRoadReflection =	!!(flags & 1);
	mi->m_noFade =	!!(flags & 2);
	mi->m_drawLast =	!!(flags & (4|8));
	mi->m_additive =	!!(flags & 8);
	mi->m_isSubway =	!!(flags & 0x10);
	mi->m_ignoreLight =	!!(flags & 0x20);
	mi->m_noZwrite =	!!(flags & 0x40);
	// Overlapping ivy cards: keep depth testing against walls, but don't
	// let a translucent fringe block the leaves behind it.
	if(mi->m_drawLast && !strcasecmp(mi->GetModelName(), "washbuild231"))
		mi->m_noZwrite = true;
	mi->m_noShadows =	!!(flags & 0x80);
	mi->m_ignoreDrawDist =	!!(flags & 0x100);
	mi->m_isCodeGlass =	!!(flags & 0x200);
	mi->m_isArtistGlass =	!!(flags & 0x400);
}

static bool
ReadObjectDefinition(const char *line, int &id, char *model, char *txd, int &numObjs,
                     float *dist, uint32 &flags, int *timeOn = nil, int *timeOff = nil)
{
	int offset;
	if(sscanf(line, "%d %23s %23s %d%n", &id, model, txd, &numObjs, &offset) != 4 ||
	   id < 0 || id >= MODELINFOSIZE || numObjs < 1 || numObjs > 3 ||
	   strlen(model) >= MAX_MODEL_NAME || strlen(txd) >= sizeof(TxdDef::name) ||
	   !isspace((unsigned char)line[offset]))
		return false;
	line += offset;
	for(int i = 0; i < numObjs; i++){
		if(sscanf(line, "%f%n", &dist[i], &offset) != 1 || !std::isfinite(dist[i]) ||
		   !isspace((unsigned char)line[offset]))
			return false;
		line += offset;
	}
	unsigned int mask;
	if(timeOn){
		if(sscanf(line, "%u %d %d%n", &mask, timeOn, timeOff, &offset) != 3)
			return false;
	}else if(sscanf(line, "%u%n", &mask, &offset) != 1)
		return false;
	if(line[offset] && !isspace((unsigned char)line[offset]))
		return false;
	flags = mask;
	return true;
}

static int
FirstDamagedAtomic(int count, const float *dist)
{
	if(count < 2)
		return 0;
	if(dist[0] >= dist[1])
		return 1;
	return count == 3 && dist[1] >= dist[2] ? 2 : 0;
}

int
CFileLoader::LoadObject(const char *line)
{
	int id, numObjs;
	char model[24], txd[24];
	float dist[3] = {};
	uint32 flags;
	CSimpleModelInfo *mi;

	if(!ReadObjectDefinition(line, id, model, txd, numObjs, dist, flags)){
		Error("Invalid IDE object: %s\n", line);
		return 0;
	}

	mi = CModelInfo::AddSimpleModel(id);
	mi->SetModelName(model);
	mi->SetNumAtomics(numObjs);
	mi->SetLodDistances(dist);
	SetModelInfoFlags(mi, flags);
	mi->m_firstDamaged = FirstDamagedAtomic(numObjs, dist);
	mi->SetTexDictionary(txd);
	MatchModelString(model, id);

	return id;
}

int
CFileLoader::LoadTimeObject(const char *line)
{
	int id, numObjs;
	char model[24], txd[24];
	float dist[3] = {};
	uint32 flags;
	int timeOn, timeOff;
	CTimeModelInfo *mi, *other;

	if(!ReadObjectDefinition(line, id, model, txd, numObjs, dist, flags, &timeOn, &timeOff)){
		Error("Invalid timed IDE object: %s\n", line);
		return 0;
	}

	mi = CModelInfo::AddTimeModel(id);
	mi->SetModelName(model);
	mi->SetNumAtomics(numObjs);
	mi->SetLodDistances(dist);
	SetModelInfoFlags(mi, flags);
	mi->m_firstDamaged = FirstDamagedAtomic(numObjs, dist);
	mi->SetTimes(timeOn, timeOff);
	mi->SetTexDictionary(txd);
	other = mi->FindOtherTimeModel();
	if(other)
		other->SetOtherTimeModel(id);
	MatchModelString(model, id);

	return id;
}

int
CFileLoader::LoadWeaponObject(const char *line)
{
	int id, numObjs;
	char model[24], txd[24], animFile[16];
	float dist;
	CWeaponModelInfo *mi;

	sscanf(line, "%d %s %s %s %d %f", &id, model, txd, animFile, &numObjs, &dist);

	mi = CModelInfo::AddWeaponModel(id);
	mi->SetModelName(model);
	mi->SetNumAtomics(1);
	mi->m_lodDistances[0] = dist;
	mi->SetTexDictionary(txd);
	if(strcasecmp(animFile, "null") == 0 && (strcasecmp(model, "sniper") == 0 || strcasecmp(model, "laser") == 0))
		mi->SetAnimFile("rifle");
	else
		mi->SetAnimFile(animFile);
	mi->SetColModel(&CTempColModels::ms_colModelWeapon);
	MatchModelString(model, id);
	return id;
}

void
CFileLoader::LoadClumpObject(const char *line)
{
	int id;
	char model[24], txd[24];
	CClumpModelInfo *mi;

	if(sscanf(line, "%d %s %s", &id, model, txd) == 3){
		mi = CModelInfo::AddClumpModel(id);
		mi->SetModelName(model);
		mi->SetTexDictionary(txd);
		mi->SetColModel(&CTempColModels::ms_colModelBBox);
	}
}

void
CFileLoader::LoadVehicleObject(const char *line)
{
	using namespace VehicleConfig;
	char copy[256], *w[13];
	if (strlen(line) >= sizeof(copy)) {
		Error("IDE: vehicle line too long\n");
		Reject();
		return;
	}
	strcpy(copy, line);
	int n = 0;
	for (char *s = strtok(copy, " \t"); s && *s != '#'; s = strtok(nil, " \t")) {
		if (n == (int)ARRAY_SIZE(w)) {
			Error("IDE: too many vehicle fields\n");
			Reject();
			return;
		}
		w[n++] = s;
	}
	int32 id, level, frequency, misc = 0;
	uint32 comprules;
	float wheelScale = 1.0f;
	if (n < 11 || !Integer(w[0], 0, MODELINFOSIZE - 1, id) ||
	    !Identifier(w[1], MAX_MODEL_NAME) || !Identifier(w[2], 20) ||
	    !Identifier(w[4], HANDLING_NAME_LEN) || !Identifier(w[5], 10) ||
	    !Identifier(w[6], 16) || !Identifier(w[7], 12) ||
	    !Integer(w[8], 1, 32767, frequency) || !Integer(w[9], -128, 127, level) ||
	    !Hex(w[10], comprules) || (n > 11 && !Integer(w[11], -1, 32767, misc)) ||
	    (n > 12 && !Number(w[12], wheelScale, 0.001, 100.0))) {
		Error("IDE: invalid vehicle row: %.120s\n", line);
		Reject();
		return;
	}
	char *model = w[1], *txd = w[2], *type = w[3], *handlingId = w[4];
	char *gamename = w[5], *animFile = w[6], *vehclass = w[7], *p;
	const bool car = !strcmp(type, "car");
	const int expected = car || !strcmp(type, "bike") ? 13 : !strcmp(type, "plane") ? 12 :
		(!strcmp(type, "boat") || !strcmp(type, "heli") || !strcmp(type, "train")) ? 11 : -1;
	if (n != expected || (!Stock(id) && (!Candidate(id) || strlen(model) > 19 ||
	    strlen(gamename) > 7 || strchr(gamename, '_') || CModelInfo::GetModelInfo(model, nil)))) {
		Error("IDE: invalid vehicle identity or layout %d (%s)\n", id, model);
		Reject();
		return;
	}
	const int h = VehicleConfig::Resolve(id, model, type, handlingId, vehclass, misc);
	if (h < 0) {
		Error("IDE: incompatible vehicle %d (%s), type %s, handling %s, class %s\n",
		      id, model, type, handlingId, vehclass);
		Reject();
		return;
	}
	CVehicleModelInfo *mi = CModelInfo::AddVehicleModel(id);
	if (!mi) {
		Reject();
		return;
	}
	mi->SetModelName(model);
	mi->SetTexDictionary(txd);
	mi->SetAnimFile(animFile);
	for(p = gamename; *p; p++)
		if(*p == '_') *p = ' ';
	strcpy(mi->m_gameName, gamename);
	mi->m_level = level;
	mi->m_compRules = comprules;

	if(strcmp(type, "car") == 0){
		mi->m_wheelId = misc;
		mi->m_wheelScale = wheelScale;
		mi->m_vehicleType = VEHICLE_TYPE_CAR;
	}else if(strcmp(type, "boat") == 0){
		mi->m_vehicleType = VEHICLE_TYPE_BOAT;
	}else if(strcmp(type, "train") == 0){
		mi->m_vehicleType = VEHICLE_TYPE_TRAIN;
	}else if(strcmp(type, "heli") == 0){
		mi->m_vehicleType = VEHICLE_TYPE_HELI;
	}else if(strcmp(type, "plane") == 0){
		mi->m_planeLodId = misc;
		mi->m_wheelScale = 1.0f;
		mi->m_vehicleType = VEHICLE_TYPE_PLANE;
	}else if(strcmp(type, "bike") == 0){
		mi->m_bikeSteerAngle = misc;
		mi->m_wheelScale = wheelScale;
		mi->m_vehicleType = VEHICLE_TYPE_BIKE;
	}else
		assert(0);

	mi->m_handlingId = (int16)h;

	if(strcmp(vehclass, "normal") == 0)
		mi->m_vehicleClass = CCarCtrl::NORMAL;
	else if(strcmp(vehclass, "poorfamily") == 0)
		mi->m_vehicleClass = CCarCtrl::POOR;
	else if(strcmp(vehclass, "richfamily") == 0)
		mi->m_vehicleClass = CCarCtrl::RICH;
	else if(strcmp(vehclass, "executive") == 0)
		mi->m_vehicleClass = CCarCtrl::EXEC;
	else if(strcmp(vehclass, "worker") == 0)
		mi->m_vehicleClass = CCarCtrl::WORKER;
	else if(strcmp(vehclass, "big") == 0)
		mi->m_vehicleClass = CCarCtrl::BIG;
	else if(strcmp(vehclass, "taxi") == 0)
		mi->m_vehicleClass = CCarCtrl::TAXI;
	else if(strcmp(vehclass, "moped") == 0)
		mi->m_vehicleClass = CCarCtrl::MOPED;
	else if(strcmp(vehclass, "motorbike") == 0)
		mi->m_vehicleClass = CCarCtrl::MOTORBIKE;
	else if(strcmp(vehclass, "leisureboat") == 0)
		mi->m_vehicleClass = CCarCtrl::LEISUREBOAT;
	else if(strcmp(vehclass, "workerboat") == 0)
		mi->m_vehicleClass = CCarCtrl::WORKERBOAT;
	else if(strcmp(vehclass, "ignore") == 0) {
		mi->m_vehicleClass = -1;
		return;
	}
	CCarCtrl::AddToCarArray(id, mi->m_vehicleClass);
	mi->m_frequency = frequency;
}

void
CFileLoader::LoadPedObject(const char *line)
{
	int id;
	char model[24], txd[24];
	char pedType[24], pedStats[24], animGroup[24], animFile[16];
	unsigned int carsCanDrive;
	CPedModelInfo *mi;
	int animGroupId;
	int radio1, radio2;

	if(sscanf(line, "%d %23s %23s %23s %23s %23s %x %15s %d %d",
	          &id, model, txd,
	          pedType, pedStats, animGroup, &carsCanDrive,
		  animFile, &radio1, &radio2) != 10 ||
	   !VehicleConfig::Identifier(model, 20) || !VehicleConfig::Identifier(txd, 20) ||
	   id < 0 || id >= MODELINFOSIZE || (id > MI_LAST_PED && !PedConfig::IsCandidateId(id))){
		Error("LoadPedObject: invalid ped ID or resource name: %.128s\n", line);
		PedConfig::Reject();
		return;
	}
	const ePedType type = CPedType::FindPedType(pedType);
	if(type >= NUM_PEDTYPES || (PedConfig::IsCandidateId(id) &&
	   (type < PEDTYPE_CIVMALE || !CGeneral::faststricmp(model, "player") ||
	    CModelInfo::GetModelInfo(model, nil)))){
		Error("LoadPedObject: invalid type or duplicate model for ped %d (%s)\n", id, model);
		PedConfig::Reject();
		return;
	}

	mi = CModelInfo::AddPedModel(id);
	if(!mi){
		PedConfig::Reject();
		return;
	}
	mi->SetModelName(model);
	mi->SetTexDictionary(txd);
	mi->SetAnimFile(animFile);
	mi->SetColModel(&CTempColModels::ms_colModelPed1);
	mi->m_pedType = type;
	ePedStats statType = CPedStats::GetPedStatType(pedStats);
	if(statType >= CPedStats::GetCount())
		Error("LoadPedObject: unknown stats '%s' for %d; using sensible guy\n", pedStats, id);
	mi->m_pedStatType = (statType < CPedStats::GetCount()) ? statType : PEDSTAT_SENSIBLE_GUY;
	for(animGroupId = 0; animGroupId < NUM_ANIM_ASSOC_GROUPS; animGroupId++)
		if(strcmp(animGroup, CAnimManager::GetAnimGroupName((AssocGroupId)animGroupId)) == 0)
			break;
	if(animGroupId >= NUM_ANIM_ASSOC_GROUPS || (PedConfig::IsCandidateId(id) && !PedConfig::IsLocomotion((AssocGroupId)animGroupId))){
		Error("LoadPedObject: unknown animGroup '%s' for ped %d (%s), falling back to man\n", animGroup, id, model);
		animGroupId = ASSOCGRP_STD;
	}
	mi->m_animGroup = animGroupId;
	mi->m_carsCanDrive = carsCanDrive;
	mi->radio1 = radio1;
	mi->radio2 = radio2;
	PedConfig::OnIdePedRegistered(id, model, txd, mi->m_pedType, mi->m_pedStatType, (AssocGroupId)animGroupId, (uint32)carsCanDrive, (int8)radio1, (int8)radio2);
}

int
CFileLoader::LoadPathHeader(const char *line, int &type)
{
	int id;
	char modelname[32];

	sscanf(line, "%d %d %s", &type, &id, modelname);
	return id;
}

void
CFileLoader::LoadPedPathNode(const char *line, int id, int node)
{
	int type, next, cross, numLeft, numRight, speed, flags;
	float x, y, z, width, spawnRate;

	if(sscanf(line, "%d %d %d %f %f %f %f %d %d %d %d %f",
			&type, &next, &cross, &x, &y, &z, &width, &numLeft, &numRight,
			&speed, &flags, &spawnRate) != 12)
		spawnRate = 1.0f;

	if(id == -1)
		ThePaths.StoreDetachedNodeInfoPed(node, type, next, x, y, z,
			width, !!cross, !!(flags&1), !!(flags&4), spawnRate*15.0f);
	else
		ThePaths.StoreNodeInfoPed(id, node, type, next, x, y, z,
			width, !!cross, spawnRate*15.0f);
}

void
CFileLoader::LoadCarPathNode(const char *line, int id, int node, bool waterPath)
{
	int type, next, cross, numLeft, numRight, speed, flags;
	float x, y, z, width, spawnRate;

	if(sscanf(line, "%d %d %d %f %f %f %f %d %d %d %d %f",
			&type, &next, &cross, &x, &y, &z, &width, &numLeft, &numRight,
			&speed, &flags, &spawnRate) != 12)
		spawnRate = 1.0f;

	if(id == -1)
		ThePaths.StoreDetachedNodeInfoCar(node, type, next, x, y, z, width, numLeft, numRight,
			!!(flags&1), !!(flags&4), speed, !!(flags&2), waterPath, spawnRate * 15, false);
	else
		ThePaths.StoreNodeInfoCar(id, node, type, next, x, y, z, 0, numLeft, numRight,
			!!(flags&1), !!(flags&4), speed, !!(flags&2), waterPath, spawnRate * 15);
}


static bool
ReadEffectTexture(const char *&line, char (&name)[32])
{
	line += strspn(line, " \t");
	if(*line != '"')
		return false;
	const char *end = strchr(++line, '"');
	if(!end || end == line || end - line >= (int)sizeof(name))
		return false;
	memcpy(name, line, end - line);
	name[end - line] = '\0';
	line = end + 1;
	return true;
}

static bool
ReadEffect(const char *line, int &id, C2dEffect *effect, char (&corona)[32], char (&shadow)[32])
{
	int r, g, b, a, type, ptype, offset;
	float x, y, z;
	int shadowIntens, lightType, roadReflection, flare, flags, probability;

	if(sscanf(line, "%d %f %f %f %d %d %d %d %d%n", &id, &x, &y, &z, &r, &g, &b, &a, &type, &offset) != 9 ||
	   id < 0 || id >= MODELINFOSIZE || !std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z))
		return false;
	line += offset;
	effect->pos = CVector(x, y, z);
	effect->col = CRGBA(r, g, b, a);
	effect->type = type;

	switch(type){
	case EFFECT_LIGHT:
		if(!ReadEffectTexture(line, corona) || !ReadEffectTexture(line, shadow) ||
		   sscanf(line, "%f %f %f %f %d %d %d %d %d",
		          &effect->light.dist, &effect->light.range, &effect->light.size, &effect->light.shadowSize,
		          &shadowIntens, &lightType, &roadReflection, &flare, &flags) != 9 ||
		   !std::isfinite(effect->light.dist) || !std::isfinite(effect->light.range) ||
		   !std::isfinite(effect->light.size) || !std::isfinite(effect->light.shadowSize))
			return false;
		effect->light.corona = effect->light.shadow = nil;
		effect->light.shadowIntensity = shadowIntens;
		effect->light.lightType = lightType;
		effect->light.roadReflection = roadReflection;
		effect->light.flareType = flare;

		if(flags & LIGHTFLAG_FOG_ALWAYS)
			flags &= ~LIGHTFLAG_FOG_NORMAL;
		effect->light.flags = flags;
		break;

	case EFFECT_PARTICLE:
		return sscanf(line, "%d %f %f %f %f", &effect->particle.particleType, &effect->particle.dir.x,
		              &effect->particle.dir.y, &effect->particle.dir.z, &effect->particle.scale) == 5;

	case EFFECT_ATTRACTOR:
		if(sscanf(line, "%d %f %f %f %d", &flags, &effect->attractor.dir.x,
		          &effect->attractor.dir.y, &effect->attractor.dir.z, &probability) != 5)
			return false;
		effect->attractor.type = flags;
#ifdef FIX_BUGS
		effect->attractor.probability = Clamp(probability, 0, 255);
#else
		effect->attractor.probability = probability;
#endif
		break;
	case EFFECT_PED_ATTRACTOR:
		if(sscanf(line, "%d %f %f %f %f %f %f", &ptype,
		          &effect->pedattr.queueDir.x, &effect->pedattr.queueDir.y, &effect->pedattr.queueDir.z,
		          &effect->pedattr.useDir.x, &effect->pedattr.useDir.y, &effect->pedattr.useDir.z) != 7)
			return false;
		effect->pedattr.type = ptype;
		break;
	case EFFECT_SUNGLARE:
		break;
	default:
		return false;
	}
	return true;
}

void
CFileLoader::Load2dEffect(const char *line, const char *filename, int lineNo)
{
	C2dEffect parsed{};
	int id;
	char corona[32], shadow[32];
	auto &store = CModelInfo::Get2dEffectStore();
	if(!ReadEffect(line, id, &parsed, corona, shadow) || !CModelInfo::GetModelInfo(id) ||
	   store.allocPtr >= TWODFXSIZE || CModelInfo::GetModelInfo(id)->GetNum2dEffects() == 255){
		Error("%s:%d invalid or unallocatable 2DFX: %s\n", filename, lineNo, line);
		return;
	}
	C2dEffect *effect = store.Alloc();
	*effect = parsed;
	CModelInfo::GetModelInfo(id)->Add2dEffect(effect);
	if(effect->type == EFFECT_LIGHT){
		CTxdStore::PushCurrentTxd();
		CTxdStore::SetCurrentTxd(CTxdStore::FindTxdSlot("particle"));
		effect->light.corona = RwTextureRead(corona, nil);
		effect->light.shadow = RwTextureRead(shadow, nil);
		CTxdStore::PopCurrentTxd();
	}
}

void
CFileLoader::LoadScene(const char *filename)
{
	enum {
		NONE,
		INST,
		ZONE,
		CULL,
		OCCL,
		PICK,
		PATH,
	};
	char *line;
	int fd;
	int section;
	int pathType, pathIndex;

	section = NONE;
	pathIndex = -1;
	debug("Creating objects from %s...\n", filename);

	fd = CFileMgr::OpenFile(filename, "rb");
	if(fd <= 0)
		MapMode::FatalAssetError("Cannot open IPL", filename);
	int lineNo = 0;
	for(line = CFileLoader::LoadLine(fd); line; line = CFileLoader::LoadLine(fd)){
		++lineNo;
		if(*line == '\0' || *line == '#')
			continue;

		if(section == NONE){
			if(isLine4(line, 'i','n','s','t')) section = INST;
			else if(isLine4(line, 'z','o','n','e')) section = ZONE;
			else if(isLine4(line, 'c','u','l','l')) section = CULL;
			else if(isLine4(line, 'p','i','c','k')) section = PICK;
			else if(isLine4(line, 'p','a','t','h')) section = PATH;
			else if(isLine4(line, 'o','c','c','l')) section = OCCL;
		}else if(isLine3(line, 'e','n','d')){
			section = NONE;
		}else switch(section){
		case INST:
			LoadObjectInstance(line, filename, lineNo);
			break;
		case ZONE:
			LoadZone(line);
			break;
		case CULL:
			LoadCullZone(line);
			break;
		case OCCL:
			LoadOcclusionVolume(line);
			break;
		case PICK:
			// unused
			LoadPickup(line);
			break;
		case PATH:
			if(pathIndex == -1){
				LoadPathHeader(line, pathType);
				pathIndex = 0;
			}else{
				if(pathType == 0)
					LoadPedPathNode(line, -1, pathIndex);
				else if (pathType == 1)
					LoadCarPathNode(line, -1, pathIndex, false);
				else if (pathType == 2)
					LoadCarPathNode(line, -1, pathIndex, true);
				pathIndex++;
				if(pathIndex == 12)
					pathIndex = -1;
			}
			break;
		}
	}
	CloseLevelFile(fd, filename);

	debug("Finished loading IPL\n");
}

void
CFileLoader::LoadObjectInstance(const char *line, const char *filename, int lineNo)
{
	int id;
	char name[24];
	RwV3d trans, scale, axis;
	float angle;
	CSimpleModelInfo *mi;
	RwMatrix *xform;
	CEntity *entity;
	float area;

	if(sscanf(line, "%d %23s %f %f %f %f %f %f %f %f %f %f %f",
	          &id, name, &area,
	          &trans.x, &trans.y, &trans.z,
	          &scale.x, &scale.y, &scale.z,
	          &axis.x, &axis.y, &axis.z, &angle) != 13){
		if(sscanf(line, "%d %23s %f %f %f %f %f %f %f %f %f %f",
		          &id, name,
		          &trans.x, &trans.y, &trans.z,
		          &scale.x, &scale.y, &scale.z,
		          &axis.x, &axis.y, &axis.z, &angle) != 12){
			Error("%s:%d invalid IPL instance: %s\n", filename, lineNo, line);
			return;
		}
		area = 0;
	}

	if(id < 0 || id >= MODELINFOSIZE || !std::isfinite(area) ||
	   !std::isfinite(trans.x) || !std::isfinite(trans.y) || !std::isfinite(trans.z)){
		Error("%s:%d invalid IPL position or ID: %s\n", filename, lineNo, line);
		return;
	}
	mi = (CSimpleModelInfo*)CModelInfo::GetModelInfo(id);
	if(mi == nil)
		return;
	assert(mi->IsSimple());
	const bool palmCluster = palmDetail[id] && !mi->m_isBigBuilding;
	if(palmCluster){
		id = palmDetail[id];
		mi = (CSimpleModelInfo*)CModelInfo::GetModelInfo(id);
	}

	if(!CStreaming::IsObjectInCdImage(id))
		debug("Not in cdimage %s\n", mi->GetModelName());

	const float axisLengthSq = axis.x*axis.x + axis.y*axis.y + axis.z*axis.z;
	if(!std::isfinite(angle) || Abs(angle) > 1.00001f || !std::isfinite(axisLengthSq) ||
	   (axisLengthSq == 0.0f && Abs(angle) < 1.0f)){
		Error("%s:%d invalid IPL rotation, using identity: %s\n", filename, lineNo, line);
		angle = 1.0f;
	}
	xform = RwMatrixCreate();
	if(Abs(angle) >= 1.0f){
		RwMatrixTranslate(xform, &trans, rwCOMBINEREPLACE);
	}else{
		// Some exports retain a usable axis direction at almost zero magnitude.
		if(axisLengthSq <= 1.0e-16f){
			const float inv = 1.0f / Sqrt(axisLengthSq);
			axis.x *= inv;
			axis.y *= inv;
			axis.z *= inv;
		}
		angle = -RADTODEG(2.0f * Acos(angle));
		RwMatrixRotate(xform, &axis, angle, rwCOMBINEREPLACE);
		RwMatrixTranslate(xform, &trans, rwCOMBINEPOSTCONCAT);
	}

	if(mi->GetObjectID() == -1){
		if(ThePaths.IsPathObject(id)){
			entity = new CTreadable;
			ThePaths.RegisterMapObject((CTreadable*)entity);
		}else
			entity = new CBuilding;
		entity->SetModelIndexNoCreate(id);
		entity->GetMatrix() = CMatrix(xform);
		entity->m_level = CTheZones::GetLevelFromPosition(&entity->GetPosition());
		entity->m_area = area;
		if(mi->IsBuilding()){
			if(mi->m_isBigBuilding)
				entity->SetupBigBuilding();
			if(mi->m_isSubway)
				entity->bIsSubway = true;
		}
		if(mi->GetLargestLodDistance() < 2.0f)
			entity->bIsVisible = false;
		CWorld::Add(entity);

		CColModel *col = entity->GetColModel();
		if(col->numSpheres || col->numBoxes || col->numTriangles){
			if(col->level != 0)
				CColStore::GetBoundingBox(col->level).ContainRect(entity->GetBoundRect());
		}else
			entity->bUsesCollision = false;

		if(IsBuildingUnderwater(entity->GetPosition().z, *col, palmCluster) &&
		   !IsAboveWaterFoliage(mi, *col, entity->GetPosition().z, entity->m_area))
			entity->bUnderwater = true;
	}else{
		entity = new CDummyObject;
		entity->SetModelIndexNoCreate(id);
		entity->GetMatrix() = CMatrix(xform);
		CWorld::Add(entity);
		if(IsGlass(entity->GetModelIndex()) && !mi->m_isArtistGlass)
			entity->bIsVisible = false;
		entity->m_level = CTheZones::GetLevelFromPosition(&entity->GetPosition());
		entity->m_area = area;
	}

	RwMatrixDestroy(xform);
}

void
CFileLoader::LoadZone(const char *line)
{
	char name[24];
	int type, level;
	float minx, miny, minz;
	float maxx, maxy, maxz;

	if(sscanf(line, "%s %d %f %f %f %f %f %f %d", name, &type, &minx, &miny, &minz, &maxx, &maxy, &maxz, &level) == 9)
		CTheZones::CreateZone(name, (eZoneType)type, minx, miny, minz, maxx, maxy, maxz, (eLevelName)level);
}

void
CFileLoader::LoadCullZone(const char *line)
{
	CVector pos;
	float minx, miny, minz;
	float maxx, maxy, maxz;
	int flags;
	int wantedLevelDrop = 0;

	sscanf(line, "%f %f %f %f %f %f %f %f %f %d %d",
		&pos.x, &pos.y, &pos.z,
		&minx, &miny, &minz,
		&maxx, &maxy, &maxz,
		&flags, &wantedLevelDrop);
	CCullZones::AddCullZone(pos, minx, maxx, miny, maxy, minz, maxz, flags, wantedLevelDrop);
}

// unused
void
CFileLoader::LoadPickup(const char *line)
{
	int id;
	float x, y, z;

	sscanf(line, "%d %f %f %f", &id, &x, &y, &z);
}

void
CFileLoader::LoadOcclusionVolume(const char *line)
{
	float x, y, z;
	float width, length, height;
	float angle;

	sscanf(line, "%f %f %f %f %f %f %f",
		&x, &y, &z,
		&width, &length, &height,
		&angle);
	COcclusion::AddOne(x, y, z + height/2.0f, width, length, height, angle);
}


// unused
void
CFileLoader::ReloadPaths(const char *filename)
{
	enum {
		NONE,
		PATH,
	};
	char *line;
	int section = NONE;
	int id, pathType, pathIndex = -1;
	debug("Reloading paths from %s...\n", filename);

	int fd = CFileMgr::OpenFile(filename, "r");
	assert(fd > 0);
	for (line = CFileLoader::LoadLine(fd); line; line = CFileLoader::LoadLine(fd)) {
		if (*line == '\0' || *line == '#')
			continue;

		if (section == NONE) {
			if (isLine4(line, 'p','a','t','h')) {
				section = PATH;
				ThePaths.AllocatePathFindInfoMem(4500);
			}
		} else if (isLine3(line, 'e','n','d')) {
			section = NONE;
		} else {
			switch (section) {
				case PATH:
					if (pathIndex == -1) {
						id = LoadPathHeader(line, pathType);
						pathIndex = 0;
					} else {
						if(pathType == 0)
							LoadPedPathNode(line, id, pathIndex);
						else if (pathType == 1)
							LoadCarPathNode(line, id, pathIndex, false);
						else if (pathType == 2)
							LoadCarPathNode(line, id, pathIndex, true);
						pathIndex++;
						if (pathIndex == 12)
							pathIndex = -1;
					}
					break;
				default:
					break;
			}
		}
	}
	CFileMgr::CloseFile(fd);
}

void
CFileLoader::ReloadObjectTypes(const char *filename)
{
	enum {
		NONE,
		OBJS,
		TOBJ,
		TWODFX
	};
	char *line;
	int section = NONE;
	CModelInfo::ReInit2dEffects();
	debug("Reloading object types from %s...\n", filename);

	CFileMgr::ChangeDir("\\DATA\\MAPS\\");
	int fd = CFileMgr::OpenFile(filename, "r");
	assert(fd > 0);
	CFileMgr::ChangeDir("\\");
	int lineNo = 0;
	for (line = CFileLoader::LoadLine(fd); line; line = CFileLoader::LoadLine(fd)) {
		++lineNo;
		if (*line == '\0' || *line == '#')
			continue;

		if (section == NONE) {
			if (isLine4(line, 'o','b','j','s')) section = OBJS;
			else if (isLine4(line, 't','o','b','j')) section = TOBJ;
			else if (isLine4(line, '2','d','f','x')) section = TWODFX;
		} else if (isLine3(line, 'e','n','d')) {
			section = NONE;
		} else {
			switch (section) {
				case OBJS:
				case TOBJ:
					ReloadObject(line);
					break;
				case TWODFX:
					Load2dEffect(line, filename, lineNo);
					break;
				default:
					break;
			}
		}
	}
	CFileMgr::CloseFile(fd);
}

void
CFileLoader::ReloadObject(const char *line)
{
	int id, numObjs;
	char model[24], txd[24];
	float dist[3];
	uint32 flags;
	CSimpleModelInfo *mi;

	if(sscanf(line, "%d %s %s %d", &id, model, txd, &numObjs) != 4)
		return;

	switch(numObjs){
	case 1:
		sscanf(line, "%d %s %s %d %f %d",
			&id, model, txd, &numObjs, &dist[0], &flags);
		break;
	case 2:
		sscanf(line, "%d %s %s %d %f %f %d",
			&id, model, txd, &numObjs, &dist[0], &dist[1], &flags);
		break;
	case 3:
		sscanf(line, "%d %s %s %d %f %f %f %d",
			&id, model, txd, &numObjs, &dist[0], &dist[1], &dist[2], &flags);
		break;
	}

	mi = (CSimpleModelInfo*) CModelInfo::GetModelInfo(id);
	if (
#ifdef FIX_BUGS
		mi &&
#endif
	    mi->GetModelType() == MITYPE_SIMPLE && !strcmp(mi->GetModelName(), model) && mi->m_numAtomics == numObjs) {
		mi->SetLodDistances(dist);
		SetModelInfoFlags(mi, flags);
	} else {
		printf("Can't reload %s\n", model);
	}
}

// unused mobile function - crashes
void
CFileLoader::ReLoadScene(const char *filename)
{
	char *line;
	CFileMgr::ChangeDir("\\DATA\\");
	int fd = CFileMgr::OpenFile(filename, "r");
	assert(fd > 0);
	CFileMgr::ChangeDir("\\");

	for (line = CFileLoader::LoadLine(fd); line; line = CFileLoader::LoadLine(fd)) {
		if (*line == '#')
			continue;

		if (strncmp(line, "EXIT", 4) == 0)
			break;

		if (strncmp(line, "IDE", 3) == 0) {
			LoadObjectTypes(line + 4);
		}
	}
	CFileMgr::CloseFile(fd);
}

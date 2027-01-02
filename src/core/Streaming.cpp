#include "common.h"
#include "VehicleConfig.h"
#include "PedConfig.h"
#include "VisibilityPlugins.h"

#include "General.h"
#include "Pad.h"
#include "Hud.h"
#include "Text.h"
#include "Clock.h"
#include "Renderer.h"
#include "ModelInfo.h"
#include "TxdStore.h"
#include "ModelIndices.h"
#include "Pools.h"
#include "Wanted.h"
#include "Directory.h"
#include "RwHelper.h"
#include "World.h"
#include "Entity.h"
#include "FileMgr.h"
#include "MapMode.h"
#include "FileLoader.h"
#include "Zones.h"
#include "Radar.h"
#include "Camera.h"
#include "Record.h"
#include "CarCtrl.h"
#include "Population.h"
#include "Gangs.h"
#include "CutsceneMgr.h"
#include "CdStream.h"
#include "Streaming.h"
#include "StreamTrace.h"
#include "Performance.h"
#include "Replay.h"
#include "main.h"
#include "ColStore.h"
#include "DMAudio.h"
#include "Script.h"
#include "MemoryMgr.h"
#include "MemoryHeap.h"
#include "Font.h"
#include "Frontend.h"
#include "VarConsole.h"
#include "HandlingMgr.h"
#include "Heli.h"
#include "WeaponInfo.h"

bool CStreaming::ms_disableStreaming;
bool CStreaming::ms_bLoadingBigModel;
int32 CStreaming::ms_numModelsRequested;
CStreamingInfo CStreaming::ms_aInfoForModel[NUMSTREAMINFO];
CStreamingInfo CStreaming::ms_startLoadedList;
CStreamingInfo CStreaming::ms_endLoadedList;
CStreamingInfo CStreaming::ms_startRequestedList;
CStreamingInfo CStreaming::ms_endRequestedList;
int32 CStreaming::ms_oldSectorX;
int32 CStreaming::ms_oldSectorY;
int32 CStreaming::ms_streamingBufferSize;
#ifndef ONE_THREAD_PER_CHANNEL
int8 *CStreaming::ms_pStreamingBuffer[2];
#else
int8 *CStreaming::ms_pStreamingBuffer[4];
#endif
size_t CStreaming::ms_memoryUsed;
CStreamingChannel CStreaming::ms_channel[2];
int32 CStreaming::ms_channelError;
static int currentChannel;
int32 CStreaming::ms_numVehiclesLoaded;
int32 CStreaming::ms_numPedsLoaded;
int32 CStreaming::ms_vehiclesLoaded[MAXVEHICLESLOADED];
int32 CStreaming::ms_lastVehicleDeleted;
bool CStreaming::ms_bIsPedFromPedGroupLoaded[NUMMODELSPERPEDGROUP];
CDirectory *CStreaming::ms_pExtraObjectsDir;
int32 CStreaming::ms_numPriorityRequests;
int32 CStreaming::ms_currentPedGrp;
int32 CStreaming::ms_currentPedLoading;
int32 CStreaming::ms_lastCullZone;
uint16 CStreaming::ms_loadedGangs;
uint16 CStreaming::ms_loadedGangCars;
int32 CStreaming::ms_imageOffsets[NUMCDIMAGES];
int32 CStreaming::ms_lastImageRead;
int32 CStreaming::ms_imageSize;
size_t CStreaming::ms_memoryAvailable;

namespace
{
struct ModelView {
	uint32 frame, seen;
	float x, y, z, distance, lead;
	bool valid;
};
ModelView views[MODELINFOSIZE];
uint32 lastTxdRelease[TXDSTORESIZE];
enum RequestKind : uint8 { Ordinary, ViewOnly, IslandTail, PromotedTail };
RequestKind requestKind[NUMSTREAMINFO];
constexpr uint32 IslandTailMs = 200;
uint32 tailStart, cameraFrame;
CVector previousCamera;
float cameraStep;
bool inWorldPump;

bool IsIslandTail(int32 id)
{
	return requestKind[id] == IslandTail || requestKind[id] == PromotedTail;
}

bool HighFreeRoam()
{
#ifdef NO_ISLAND_LOADING
	return FrontEndMenuManager.m_PrefsIslandLoading == CMenuManager::ISLAND_LOADING_HIGH &&
	       CGame::currArea == AREA_MAIN_MAP && !CStreaming::ms_disableStreaming &&
	       !MapMode::IsMyriad() && !MapMode::IsSwitching() && !MapMode::IsReloading() &&
	       !CTheScripts::IsPlayerOnAMission() && !CCutsceneMgr::IsCutsceneProcessing() &&
	       !CWorld::bProcessCutsceneOnly && !CWorld::Players[0].m_pRemoteVehicle &&
	       !CReplay::IsPlayingBack() && !CRecordDataForGame::IsRecording() && !CRecordDataForGame::IsPlayingBack();
#else
	return false;
#endif
}

struct RotationDelay {
	int32 remaining;
	uint32 frame;

	void Start(int ticks)
	{
		remaining = ticks * 1000;
		frame = CTimer::GetFrameCounter();
	}
	bool Due(bool vehicle)
	{
		const int32 dt = CTimer::GetGameFrameMs();
		if(Performance::StreamTime && (frame == CTimer::GetFrameCounter() || !dt))
			return false;
		frame = CTimer::GetFrameCounter();
		STREAM_TRACE(StreamTrace::Mark("rotation_tick", -1, vehicle, dt, remaining));
		if(remaining < 0)
			return true;
		if(!Performance::StreamTime || remaining == 0){
			remaining -= 1000;
			return false;
		}
		remaining -= dt * 30;
		if(remaining <= 0)
			remaining = -1;
		return remaining < 0;
	}
};
RotationDelay vehicleDelay, pedDelay;

void ResetStreamHistory()
{
	memset(views, 0, sizeof(views));
	memset(lastTxdRelease, 0, sizeof(lastTxdRelease));
	memset(requestKind, 0, sizeof(requestKind));
	cameraFrame = UINT32_MAX;
	cameraStep = STREAM_DISTANCE;
	if(Performance::StreamTime)
		vehicleDelay = pedDelay = RotationDelay{};
}

void FinishRequest(int32 id)
{
	STREAM_TRACE(if(IsIslandTail(id))
		StreamTrace::Mark("tail_ready", id, CTimer::GetTimeInMilliseconds() - tailStart));
	requestKind[id] = Ordinary;
	STREAM_TRACE(StreamTrace::Ready(id));
}
}

void
CStreaming::RecordView(int32 id, const CVector &pos, float distance, float lead)
{
	ModelView &v = views[id];
	const uint32 frame = CTimer::GetFrameCounter();
	if(v.valid && v.frame == frame){
		v.lead = Min(v.lead, lead);
		if(distance >= v.distance)
			return;
	}else
		v.lead = lead;
	v.valid = true;
	v.frame = frame;
	v.seen = CTimer::GetTimeInMilliseconds();
	v.distance = distance;
	v.x = pos.x;
	v.y = pos.y;
	v.z = pos.z;
}

#ifdef FIX_BUGS
static void
CalcStreamingMemoryAvailable(void)
{
#define MB (1024*1024)
	extern size_t _dwMemAvailPhys;
	CStreaming::ms_memoryAvailable = (_dwMemAvailPhys > 10*MB) ? (_dwMemAvailPhys - 10*MB)/2 : 0;
#ifdef EXTENDED_RENDER_DISTANCE
	size_t maxPhysBudget = (_dwMemAvailPhys / 4) * 3;
	if(CStreaming::ms_memoryAvailable < 512*MB)
		CStreaming::ms_memoryAvailable = 512*MB;
	if(CStreaming::ms_memoryAvailable > 1536*MB)
		CStreaming::ms_memoryAvailable = 1536*MB;
	if(maxPhysBudget > 0 && CStreaming::ms_memoryAvailable > maxPhysBudget)
		CStreaming::ms_memoryAvailable = maxPhysBudget;
#else
	if(CStreaming::ms_memoryAvailable < 65*MB)
		CStreaming::ms_memoryAvailable = 65*MB;
#endif
#undef MB
}
#endif

int32 desiredNumVehiclesLoaded = 12;

CEntity *pIslandLODmainlandEntity;
CEntity *pIslandLODbeachEntity;
int32 islandLODmainland;
int32 islandLODbeach;

bool
CStreamingInfo::GetCdPosnAndSize(uint32 &posn, uint32 &size)
{
	if(m_size == 0)
		return false;
	posn = m_position;
	size = m_size;
	return true;
}

void
CStreamingInfo::SetCdPosnAndSize(uint32 posn, uint32 size)
{
	m_position = posn;
	m_size = size;
}

void
CStreamingInfo::AddToList(CStreamingInfo *link)
{
	// Insert this after link
	m_next = link->m_next;
	m_prev = link;
	link->m_next = this;
	m_next->m_prev = this;
}

void
CStreamingInfo::RemoveFromList(void)
{
	m_next->m_prev = m_prev;
	m_prev->m_next = m_next;
	m_next = nil;
	m_prev = nil;
}

void
CStreaming::Init2(void)
{
	ResetStreamHistory();
	STREAM_TRACE(StreamTrace::ResetTable());
	int i;

	for(i = 0; i < NUMSTREAMINFO; i++){
		ms_aInfoForModel[i].m_loadState = STREAMSTATE_NOTLOADED;
		ms_aInfoForModel[i].m_flags = 0;
		ms_aInfoForModel[i].m_next = nil;
		ms_aInfoForModel[i].m_prev = nil;
		ms_aInfoForModel[i].m_nextID = -1;
		ms_aInfoForModel[i].m_size = 0;
		ms_aInfoForModel[i].m_position = 0;
	}

	ms_numModelsRequested = 0;
	ms_loadedGangCars = 0;
	ms_lastVehicleDeleted = 0;
	currentChannel = 0;
	ms_channel[0] = ms_channel[1] = CStreamingChannel{};
	ms_channelError = -1;

	// init lists

	ms_startLoadedList.m_next = &ms_endLoadedList;
	ms_startLoadedList.m_prev = nil;
	ms_endLoadedList.m_prev = &ms_startLoadedList;
	ms_endLoadedList.m_next = nil;

	ms_startRequestedList.m_next = &ms_endRequestedList;
	ms_startRequestedList.m_prev = nil;
	ms_endRequestedList.m_prev = &ms_startRequestedList;
	ms_endRequestedList.m_next = nil;

	// init misc

	ms_oldSectorX = 0;
	ms_oldSectorY = 0;
	ms_streamingBufferSize = 0;
	ms_disableStreaming = false;
	ms_memoryUsed = 0;
	ms_bLoadingBigModel = false;

	// init channels

	ms_channel[0].state = CHANNELSTATE_IDLE;
	ms_channel[1].state = CHANNELSTATE_IDLE;
	for(i = 0; i < 4; i++){
		ms_channel[0].streamIds[i] = -1;
		ms_channel[0].offsets[i] = -1;
		ms_channel[1].streamIds[i] = -1;
		ms_channel[1].offsets[i] = -1;
	}

	// init stream info, mark things that are already loaded

	for(i = 0; i < MODELINFOSIZE; i++){
		CBaseModelInfo *mi = CModelInfo::GetModelInfo(i);
		if(mi && mi->GetRwObject()){
			ms_aInfoForModel[i].m_loadState = STREAMSTATE_LOADED;
			ms_aInfoForModel[i].m_flags = STREAMFLAGS_DONT_REMOVE;
			if(mi->IsSimple())
				((CSimpleModelInfo*)mi)->m_alpha = 255;
		}
	}

	for(i = 0; i < TXDSTORESIZE; i++)
		if(CTxdStore::GetSlot(i) && CTxdStore::GetSlot(i)->texDict)
			ms_aInfoForModel[i + STREAM_OFFSET_TXD].m_loadState = STREAMSTATE_LOADED;


	for(i = 0; i < MAXVEHICLESLOADED; i++)
		ms_vehiclesLoaded[i] = -1;
	ms_numVehiclesLoaded = 0;
	ms_numPedsLoaded = 8;

	for(i = 0; i < ARRAY_SIZE(ms_bIsPedFromPedGroupLoaded); i++)
		ms_bIsPedFromPedGroupLoaded[i] = false;

	ms_pExtraObjectsDir = new CDirectory(EXTRADIRSIZE);
	ms_numPriorityRequests = 0;
	ms_currentPedGrp = -1;
	ms_lastCullZone = -1;		// unused because RemoveModelsNotVisibleFromCullzone is gone
	ms_loadedGangs = 0;
	ms_currentPedLoading = NUMMODELSPERPEDGROUP;	// unused, whatever it is

	LoadCdDirectory();

	// allocate streaming buffers
	if(ms_streamingBufferSize & 1) ms_streamingBufferSize++;
#ifndef ONE_THREAD_PER_CHANNEL
	ms_pStreamingBuffer[0] = (int8*)RwMallocAlign(ms_streamingBufferSize*CDSTREAM_SECTOR_SIZE, CDSTREAM_SECTOR_SIZE);
	if(!ms_pStreamingBuffer[0])
		MapMode::FatalAssetError("Cannot allocate streaming buffer", MapMode::DatFile());
	ms_streamingBufferSize /= 2;
	ms_pStreamingBuffer[1] = ms_pStreamingBuffer[0] + ms_streamingBufferSize*CDSTREAM_SECTOR_SIZE;
#else
	ms_pStreamingBuffer[0] = (int8*)RwMallocAlign(size_t(ms_streamingBufferSize)*2*CDSTREAM_SECTOR_SIZE, CDSTREAM_SECTOR_SIZE);
	if(!ms_pStreamingBuffer[0])
		MapMode::FatalAssetError("Cannot allocate streaming buffers", MapMode::DatFile());
	ms_streamingBufferSize /= 2;
	ms_pStreamingBuffer[1] = ms_pStreamingBuffer[0] + ms_streamingBufferSize*CDSTREAM_SECTOR_SIZE;
	ms_pStreamingBuffer[2] = ms_pStreamingBuffer[1] + ms_streamingBufferSize*CDSTREAM_SECTOR_SIZE;
	ms_pStreamingBuffer[3] = ms_pStreamingBuffer[2] + ms_streamingBufferSize*CDSTREAM_SECTOR_SIZE;
#endif
	debug("Streaming buffer size is %d sectors", ms_streamingBufferSize);

	// PC only, figure out how much memory we got
#ifdef GTA_PC
#define MB (1024*1024)
#ifdef FIX_BUGS
	// do what gta3 does
	CalcStreamingMemoryAvailable();
	desiredNumVehiclesLoaded = (int32)((ms_memoryAvailable / MB - 65) / 3 + 12);
	if(desiredNumVehiclesLoaded > MAXVEHICLESLOADED)
		desiredNumVehiclesLoaded = MAXVEHICLESLOADED;
#else
	ms_memoryAvailable = 65 * MB;
	desiredNumVehiclesLoaded = 25;
	debug("Memory allocated to Streaming is %zuMB", ms_memoryAvailable/MB); // original modifier was %d
#endif
#undef MB
#endif

	// find island LODs

	pIslandLODmainlandEntity = nil;
	pIslandLODbeachEntity = nil;
	islandLODmainland = -1;
	islandLODbeach = -1;
	CModelInfo::GetModelInfo("IslandLODmainland", &islandLODmainland);
	CModelInfo::GetModelInfo("IslandLODbeach", &islandLODbeach);
}

void
CStreaming::Init(void)
{
#ifdef USE_TXD_CDIMAGE
	if(!CanVideoCardDoDXT()){
		int txdHandle = CFileMgr::OpenFile("MODELS\\TXD.IMG", "r");
		if (txdHandle)
			CFileMgr::CloseFile(txdHandle);
		if (!CheckVideoCardCaps() && txdHandle) {
			if(!CdStreamAddImage("MODELS\\TXD.IMG"))
				MapMode::FatalAssetError("Cannot mount texture archive", "MODELS\\TXD.IMG");
			CStreaming::Init2();
		} else {
			CStreaming::Init2();
			if (CreateTxdImageForVideoCard()) {
				CStreaming::Shutdown();
				if(!CdStreamAddImage("MODELS\\TXD.IMG"))
					MapMode::FatalAssetError("Cannot mount texture archive", "MODELS\\TXD.IMG");
				CStreaming::Init2();
			}
		}
	} else
		CStreaming::Init2();
#else
	CStreaming::Init2();
#endif
}

void
CStreaming::ReInit(void)
{
	STREAM_TRACE(StreamTrace::Source source(StreamTrace::Reset));
	STREAM_TRACE(StreamTrace::Mark("reinit"));
	int i;
	CStreaming::FlushRequestList();
	ResetStreamHistory();
	CStreaming::DeleteAllRwObjects();
	CStreaming::RemoveAllUnusedModels();
	for(i = 0; i < MODELINFOSIZE; i++)
		if(CModelInfo::GetModelInfo(i) && ms_aInfoForModel[i].m_flags & STREAMFLAGS_SCRIPTOWNED)
			SetMissionDoesntRequireModel(i);
	CStreaming::ms_disableStreaming = false;
}

void
CStreaming::Shutdown(void)
{
#ifndef GTA_PS2
	// Both halves of the shared allocation may still be a CdStream write target.
	for (int32 ch = 0; ch < MAX_CDCHANNELS; ch++)
		CdStreamSync(ch);
#endif
	RwFreeAlign(ms_pStreamingBuffer[0]);
	for(auto &buffer : ms_pStreamingBuffer)
		buffer = nil;
	ms_streamingBufferSize = 0;
	if(ms_pExtraObjectsDir) {
		delete ms_pExtraObjectsDir;
#ifdef FIX_BUGS
		ms_pExtraObjectsDir = nil;
#endif
	}
}

#ifndef MASTER
uint64 timeProcessingTXD;
uint64 timeProcessingDFF;
#endif

void
CStreaming::Update(void)
{
	STREAM_TRACE(StreamTrace::Span stream("stream", -1, ms_numModelsRequested, ms_numPriorityRequests,
	                                     ms_channel[0].state, ms_channel[1].state));
	CStreamingInfo *si, *prev;
	bool requestedSubway = false;

#ifndef MASTER
	timeProcessingTXD = 0;
	timeProcessingDFF = 0;
#endif

	UpdateMemoryUsed();

	if(ms_channelError != -1){
		RetryLoadFile(ms_channelError);
		return;
	}

	if(CTimer::GetIsPaused())
		return;

	STREAM_TRACE(StreamTrace::Mark("camera", -1, int(TheCamera.GetPosition().x * 10),
	                               int(TheCamera.GetPosition().y * 10), int(TheCamera.GetPosition().z * 10), ms_disableStreaming));
	if(Performance::IslandPrefetch){
		cameraStep = CTimer::GetFrameCounter() - cameraFrame == 1 ?
		             (TheCamera.GetPosition() - previousCamera).Magnitude() : STREAM_DISTANCE;
		previousCamera = TheCamera.GetPosition();
		cameraFrame = CTimer::GetFrameCounter();
	}
	LoadBigBuildingsWhenNeeded();
#ifdef EXTENDED_AIRSPACE
	constexpr float detailRequestHeight = 280.0f;
#else
	constexpr float detailRequestHeight = 55.0f;
#endif
	if(!ms_disableStreaming && TheCamera.GetPosition().z < detailRequestHeight)
		AddModelsToRequestList(TheCamera.GetPosition(), 0);

	DeleteFarAwayRwObjects(TheCamera.GetPosition());

	if(!ms_disableStreaming &&
	   !CCutsceneMgr::IsCutsceneProcessing() &&
	   ms_numModelsRequested < 5 &&
	   !CRenderer::m_loadingPriority &&
	   CGame::currArea == AREA_MAIN_MAP &&
	   !CReplay::IsPlayingBack()){
		STREAM_TRACE(StreamTrace::Source traffic(StreamTrace::Traffic));
		StreamVehiclesAndPeds();
		StreamZoneModels(FindPlayerCoors());
	}

	inWorldPump = true;
	STREAM_TIME("pump", LoadRequestedModels());
	inWorldPump = false;

	if(CWorld::Players[0].m_pRemoteVehicle){
		CColStore::AddCollisionNeededAtPosn(FindPlayerCoors());
		CColStore::LoadCollision(CWorld::Players[0].m_pRemoteVehicle->GetPosition());
		CColStore::EnsureCollisionIsInMemory(CWorld::Players[0].m_pRemoteVehicle->GetPosition());
	}else{
		CColStore::LoadCollision(FindPlayerCoors());
		CColStore::EnsureCollisionIsInMemory(FindPlayerCoors());
	}

	// TODO: PrintRequestList
	//if (CPad::GetPad(1)->GetLeftShoulder2JustDown() && CPad::GetPad(1)->GetRightShoulder1() && CPad::GetPad(1)->GetRightShoulder2())
	//	PrintRequestList();

	STREAM_TRACE(StreamTrace::Source purge(StreamTrace::Purge));
	for(si = ms_endRequestedList.m_prev; si != &ms_startRequestedList; si = prev){
		prev = si->m_prev;
		// Let the ordinary two-channel pump consume the crossing tail before dropping stale prefetches.
		if(IsIslandTail(si - ms_aInfoForModel) && CTimer::GetTimeInMilliseconds() - tailStart < IslandTailMs)
			continue;
		if((si->m_flags & (STREAMFLAGS_KEEP_IN_MEMORY|STREAMFLAGS_PRIORITY)) == 0)
			RemoveModel(si - ms_aInfoForModel);
	}
}

static CPlayerModelSource s_basePlayer;

void
CStreaming::LoadCdDirectory(void)
{
	s_basePlayer = CPlayerModelSource{};
	char dirname[132];
	int i;

#ifdef GTA_PC
	ms_imageOffsets[0] = 0;
	ms_imageOffsets[1] = -1;
	ms_imageOffsets[2] = -1;
	ms_imageOffsets[3] = -1;
	ms_imageOffsets[4] = -1;
	ms_imageOffsets[5] = -1;
	ms_imageSize = (int32)(GetGTA3ImgSize() / CDSTREAM_SECTOR_SIZE);
	// PS2 uses CFileMgr::GetCdFile on all IMG files to fill the array
#endif

	i = CdStreamGetNumImages();
	while(i-- >= 1){
		strcpy(dirname, CdStreamGetImageName(i));
		char *dot = strrchr(dirname, '.');
		if(!dot)
			MapMode::FatalAssetError("Missing archive extension", dirname);
		strcpy(dot + 1, "DIR");
		LoadCdDirectory(dirname, i);
	}
	if(ms_streamingBufferSize <= 0)
		MapMode::FatalAssetError("No streaming directory entries", MapMode::DatFile());

	if(!s_basePlayer.size && ms_pExtraObjectsDir->FindItem("player", s_basePlayer.pos, s_basePlayer.size)){
		strcpy(s_basePlayer.name, "player");
		s_basePlayer.txd = CTxdStore::FindTxdSlot("player");
	}

	ms_lastImageRead = 0;
}

void
CStreaming::LoadCdDirectory(const char *dirname, int n)
{
	int fd, lastID, imgSelector;
	int modelId;
	CDirectory::DirectoryInfo direntry;
	char *dot;

	lastID = -1;
	fd = CFileMgr::OpenFile(dirname, "rb");
	if(fd <= 0)
		MapMode::FatalAssetError("Cannot open streaming directory", dirname);
	const int32 dirSize = CFileMgr::GetFileSize(fd);
	const uint64 imageBytes = CdStreamGetImageSize(n);
	if(dirSize <= 0 || dirSize % sizeof(direntry) || !imageBytes || imageBytes % CDSTREAM_SECTOR_SIZE){
		CFileMgr::CloseFile(fd);
		MapMode::FatalAssetError("Invalid IMG/DIR length", dirname);
	}

	imgSelector = n<<24;
	assert(sizeof(direntry) == 32);
	for(size_t i = 0; i < dirSize / sizeof(direntry); ++i){
		if(CFileMgr::Read(fd, (char*)&direntry, sizeof(direntry)) != sizeof(direntry) ||
		   !direntry.IsValid(imageBytes / CDSTREAM_SECTOR_SIZE)){
			CFileMgr::CloseFile(fd);
			Error("Streaming: invalid record %u in %s\n", (unsigned)i, dirname);
			MapMode::FatalAssetError("Truncated or out-of-range streaming directory", dirname);
		}
		bool bAddToStreaming = false;
		dot = strchr(direntry.name, '.');

		if(direntry.size > (uint32)ms_streamingBufferSize)
			ms_streamingBufferSize = direntry.size;
		*dot = '\0';

		if(strncasecmp(dot+1, "DFF", 3) == 0){
			if(CModelInfo::GetModelInfo(direntry.name, &modelId)){
				bAddToStreaming = true;
			}else{
#ifdef FIX_BUGS
				// remember which cdimage this came from
				ms_pExtraObjectsDir->AddItem(direntry, n);
#else
				ms_pExtraObjectsDir->AddItem(direntry);
#endif
				lastID = -1;
			}
		}else if(strncasecmp(dot+1, "TXD", 3) == 0){
			modelId = CTxdStore::FindTxdSlot(direntry.name);
			if(modelId == -1)
				modelId = CTxdStore::AddTxdSlot(direntry.name);
			modelId += STREAM_OFFSET_TXD;
			bAddToStreaming = true;
		}else if(strncasecmp(dot+1, "COL", 3) == 0){
			modelId = CColStore::FindColSlot(direntry.name);
			if(modelId == -1)
				modelId = CColStore::AddColSlot(direntry.name);
			modelId += STREAM_OFFSET_COL;
			bAddToStreaming = true;
		}else if(strncasecmp(dot+1, "IFP", 3) == 0){
			modelId = CAnimManager::RegisterAnimBlock(direntry.name);
			modelId += STREAM_OFFSET_ANIM;
			bAddToStreaming = true;
		}else{
			*dot = '.';
			lastID = -1;
		}

		if(bAddToStreaming){
			if(ms_aInfoForModel[modelId].GetCdSize()){
				debug("%s.%s appears more than once in %s\n", direntry.name, dot+1, dirname);
				lastID = -1;
			}else{
				direntry.offset |= imgSelector;
				ms_aInfoForModel[modelId].SetCdPosnAndSize(direntry.offset, direntry.size);
				if(modelId == MI_PLAYER && !CGeneral::faststricmp(direntry.name, "player")){
					strcpy(s_basePlayer.name, "player");
					s_basePlayer.pos = direntry.offset;
					s_basePlayer.size = direntry.size;
					s_basePlayer.txd = CModelInfo::GetModelInfo(MI_PLAYER)->GetTxdSlot();
				}
				if(lastID != -1 && lastID != MI_PLAYER && modelId != MI_PLAYER)
					ms_aInfoForModel[lastID].m_nextID = modelId;
				lastID = modelId;
			}
		}
	}

	CFileMgr::CloseFile(fd);
}

static char*
GetObjectName(int streamId)
{
	static char objname[32];
	if(streamId < STREAM_OFFSET_TXD)
		sprintf(objname, "%s.dff", CModelInfo::GetModelInfo(streamId)->GetModelName());
	else if(streamId >= STREAM_OFFSET_TXD && streamId < STREAM_OFFSET_COL)
		sprintf(objname, "%s.txd", CTxdStore::GetTxdName(streamId-STREAM_OFFSET_TXD));
	else if(streamId >= STREAM_OFFSET_COL && streamId < STREAM_OFFSET_ANIM)
		sprintf(objname, "%s.col", CColStore::GetColName(streamId-STREAM_OFFSET_COL));
	else{
		assert(streamId < NUMSTREAMINFO);
		sprintf(objname, "%s.ifp", CAnimManager::GetAnimationBlock(streamId-STREAM_OFFSET_ANIM)->name);
	}
	return objname;
}

#ifdef USE_CUSTOM_ALLOCATOR
RpAtomic*
RegisterAtomicMemPtrsCB(RpAtomic *atomic, void *data)
{
	// empty because we expect models to be pre-instanced
	return atomic;
}
#endif

bool
CStreaming::ConvertBufferToObject(int8 *buf, int32 streamId)
{
	STREAM_TRACE(StreamTrace::Source from(StreamTrace::Decode));
	STREAM_TRACE(StreamTrace::Span conversion("convert", streamId, 0, ms_aInfoForModel[streamId].m_size));
	RwMemory mem;
	RwStream *stream;
	int cdsize;
	uint32 startTime, endTime, timeDiff;
	CBaseModelInfo *mi;
	bool success;

	startTime = CTimer::GetCurrentTimeInCycles() / CTimer::GetCyclesPerMillisecond();

	cdsize = ms_aInfoForModel[streamId].GetCdSize();
	mem.start = (uint8*)buf;
	mem.length = cdsize * CDSTREAM_SECTOR_SIZE;
	stream = RwStreamOpen(rwSTREAMMEMORY, rwSTREAMREAD, &mem);

	if(streamId < STREAM_OFFSET_TXD){
		// Model
		mi = CModelInfo::GetModelInfo(streamId);

		// Txd and anim have to be loaded
		int animId = mi->GetAnimFileIndex();
#ifdef FIX_BUGS
		if(!HasTxdLoaded(mi->GetTxdSlot()) ||
#else
		// texDict will exist even if only first part has loaded
		if(CTxdStore::GetSlot(mi->GetTxdSlot())->texDict == nil ||
#endif
		   animId != -1 && !CAnimManager::GetAnimationBlock(animId)->isLoaded){
			RemoveModel(streamId);
			ReRequestModel(streamId);
			RwStreamClose(stream, &mem);
			return false;
		}

		// Set Txd and anims to use
		CTxdStore::AddRef(mi->GetTxdSlot());
#if GTA_VERSION > GTAVC_PS2
		if(animId != -1)
			CAnimManager::AddAnimBlockRef(animId);
#endif

		PUSH_MEMID(MEMID_STREAM_MODELS);
		CTxdStore::SetCurrentTxd(mi->GetTxdSlot());
		if(mi->IsSimple()){
			STREAM_ASSET("dff_atomic", streamId, success = CFileLoader::LoadAtomicFile(stream, streamId));
			// TODO(MIAMI)? complain if file is not pre-instanced. we hardly are interested in that
		} else if (mi->GetModelType() == MITYPE_VEHICLE) {
			// load vehicles in two parts
			CModelInfo::GetModelInfo(streamId)->AddRef();
			STREAM_ASSET("dff_start", streamId, success = CFileLoader::StartLoadClumpFile(stream, streamId));
			if(success)
				ms_aInfoForModel[streamId].m_loadState = STREAMSTATE_STARTED;
		}else{
			STREAM_ASSET("dff_clump", streamId, success = CFileLoader::LoadClumpFile(stream, streamId));
#ifdef USE_CUSTOM_ALLOCATOR
			if(success)
				RpClumpForAllAtomics((RpClump*)mi->GetRwObject(), RegisterAtomicMemPtrsCB, nil);
#endif
		}
		POP_MEMID();
		UpdateMemoryUsed();

		// Txd and anims no longer needed unless we only read part of the file
		if(ms_aInfoForModel[streamId].m_loadState != STREAMSTATE_STARTED){
			CTxdStore::RemoveRefWithoutDelete(mi->GetTxdSlot());
#if GTA_VERSION > GTAVC_PS2
			if(animId != -1)
				CAnimManager::RemoveAnimBlockRefWithoutDelete(animId);
#endif
		}

		if(!success){
			debug("Failed to load %s\n", CModelInfo::GetModelInfo(streamId)->GetModelName());
			RemoveModel(streamId);
			if(streamId != MI_PLAYER && !(PedConfig::IsCandidateId(streamId) && mi->GetModelType() == MITYPE_PED))
				ReRequestModel(streamId);
			else
				Error("Streaming: failed to decode ped %d (%s)\n", streamId, mi->GetModelName());
			RwStreamClose(stream, &mem);
			return false;
		}
	}else if(streamId >= STREAM_OFFSET_TXD && streamId < STREAM_OFFSET_COL){
		// Txd
		if((ms_aInfoForModel[streamId].m_flags & STREAMFLAGS_KEEP_IN_MEMORY) == 0 &&
		   !IsTxdUsedByRequestedModels(streamId - STREAM_OFFSET_TXD)){
			RemoveModel(streamId);
			RwStreamClose(stream, &mem);
			return false;
		}

		PUSH_MEMID(MEMID_STREAM_TEXUTRES);
		if(ms_bLoadingBigModel || cdsize > 200){
			STREAM_ASSET("txd_start", streamId, success = CTxdStore::StartLoadTxd(streamId - STREAM_OFFSET_TXD, stream));
			if(success)
				ms_aInfoForModel[streamId].m_loadState = STREAMSTATE_STARTED;
		}else
			STREAM_ASSET("txd_load", streamId, success = CTxdStore::LoadTxd(streamId - STREAM_OFFSET_TXD, stream));
		POP_MEMID();
		UpdateMemoryUsed();

		if(!success){
			debug("Failed to load %s.txd\n", CTxdStore::GetTxdName(streamId - STREAM_OFFSET_TXD));
			RemoveModel(streamId);
			ReRequestModel(streamId);
			RwStreamClose(stream, &mem);
			return false;
		}
	}else if(streamId >= STREAM_OFFSET_COL && streamId < STREAM_OFFSET_ANIM){
		PUSH_MEMID(MEMID_STREAM_COLLISION);
		bool success = CColStore::LoadCol(streamId-STREAM_OFFSET_COL, mem.start, mem.length);
		POP_MEMID();
		if(!success){
			RemoveModel(streamId);
			RwStreamClose(stream, &mem);
			MapMode::FatalAssetError("Invalid streamed collision", CColStore::GetColName(streamId - STREAM_OFFSET_COL));
		}
	}else if(streamId >= STREAM_OFFSET_ANIM){
		assert(streamId < NUMSTREAMINFO);
		if((ms_aInfoForModel[streamId].m_flags & STREAMFLAGS_KEEP_IN_MEMORY) == 0 &&
		   !AreAnimsUsedByRequestedModels(streamId - STREAM_OFFSET_ANIM)){
			RemoveModel(streamId);
			RwStreamClose(stream, &mem);
			return false;
		}
		PUSH_MEMID(MEMID_STREAM_ANIMATION);
		CAnimManager::LoadAnimFile(stream, true, nil);
		CAnimManager::CreateAnimAssocGroups();
		POP_MEMID();
	}

	RwStreamClose(stream, &mem);

	if(streamId < STREAM_OFFSET_TXD){
		// Model
		// Vehicles and Peds not in loaded list
		if (mi->GetModelType() != MITYPE_VEHICLE && mi->GetModelType() != MITYPE_PED) {
			CSimpleModelInfo *smi = (CSimpleModelInfo*)mi;

			// Set fading for some objects
			if(mi->IsSimple() && !smi->m_isBigBuilding){
				if((ms_aInfoForModel[streamId].m_flags & STREAMFLAGS_NOFADE) || IsIslandTail(streamId))
					smi->m_alpha = 255;
				else
					smi->StartFade(streamId);
			}

			if(CanRemoveModel(streamId))
				ms_aInfoForModel[streamId].AddToList(&ms_startLoadedList);
		}
	}else if(streamId >= STREAM_OFFSET_TXD && streamId < STREAM_OFFSET_COL ||
	         streamId >= STREAM_OFFSET_ANIM){
		assert(streamId < NUMSTREAMINFO);
		// Txd and anims
		if(CanRemoveModel(streamId))
			ms_aInfoForModel[streamId].AddToList(&ms_startLoadedList);
	}

	// Mark objects as loaded
	if(ms_aInfoForModel[streamId].m_loadState != STREAMSTATE_STARTED){
		ms_aInfoForModel[streamId].m_loadState = STREAMSTATE_LOADED;
		FinishRequest(streamId);
#ifndef USE_CUSTOM_ALLOCATOR
		ms_memoryUsed += ms_aInfoForModel[streamId].GetCdSize() * CDSTREAM_SECTOR_SIZE;
#endif
	}

	STREAM_TRACE(conversion.x = ms_aInfoForModel[streamId].m_loadState);
	endTime = CTimer::GetCurrentTimeInCycles() / CTimer::GetCyclesPerMillisecond();
	timeDiff = endTime - startTime;
	if(timeDiff > 5)
		debug("%s took %d ms\n", GetObjectName(streamId), timeDiff);

	return true;
}

bool
CStreaming::FinishLoadingLargeFile(int8 *buf, int32 streamId)
{
	STREAM_TRACE(StreamTrace::Source from(StreamTrace::Decode));
	STREAM_TRACE(StreamTrace::Span finish("finish", streamId, 0, ms_aInfoForModel[streamId].m_size));
	RwMemory mem;
	RwStream *stream;
	uint32 startTime, endTime, timeDiff;
	CBaseModelInfo *mi;
	bool success;

	startTime = CTimer::GetCurrentTimeInCycles() / CTimer::GetCyclesPerMillisecond();

	if(ms_aInfoForModel[streamId].m_loadState != STREAMSTATE_STARTED){
		if(streamId < STREAM_OFFSET_TXD)
			CModelInfo::GetModelInfo(streamId)->RemoveRef();
		return false;
	}

	mem.start = (uint8*)buf;
	mem.length = ms_aInfoForModel[streamId].GetCdSize() * CDSTREAM_SECTOR_SIZE;
	stream = RwStreamOpen(rwSTREAMMEMORY, rwSTREAMREAD, &mem);

	if(streamId < STREAM_OFFSET_TXD){
		// Model
		mi = CModelInfo::GetModelInfo(streamId);
		PUSH_MEMID(MEMID_STREAM_MODELS);
		CTxdStore::SetCurrentTxd(mi->GetTxdSlot());
		STREAM_ASSET("dff_finish", streamId, success = CFileLoader::FinishLoadClumpFile(stream, streamId));
		if(success){
#ifdef USE_CUSTOM_ALLOCATOR
			RpClumpForAllAtomics((RpClump*)mi->GetRwObject(), RegisterAtomicMemPtrsCB, nil);
#endif
			success = AddToLoadedVehiclesList(streamId);
		}
		POP_MEMID();
		mi->RemoveRef();
		CTxdStore::RemoveRefWithoutDelete(mi->GetTxdSlot());
#if GTA_VERSION > GTAVC_PS2
		if(mi->GetAnimFileIndex() != -1)
			CAnimManager::RemoveAnimBlockRefWithoutDelete(mi->GetAnimFileIndex());
#endif
	}else if(streamId >= STREAM_OFFSET_TXD && streamId < STREAM_OFFSET_COL){
		// Txd
		CTxdStore::AddRef(streamId - STREAM_OFFSET_TXD);
		PUSH_MEMID(MEMID_STREAM_TEXUTRES);
		STREAM_ASSET("txd_finish", streamId, success = CTxdStore::FinishLoadTxd(streamId - STREAM_OFFSET_TXD, stream));
		POP_MEMID();
		CTxdStore::RemoveRefWithoutDelete(streamId - STREAM_OFFSET_TXD);
	}else{
		assert(0 && "invalid streamId");
	}

	RwStreamClose(stream, &mem);

	ms_aInfoForModel[streamId].m_loadState = STREAMSTATE_LOADED;
#ifndef USE_CUSTOM_ALLOCATOR
	ms_memoryUsed += ms_aInfoForModel[streamId].GetCdSize() * CDSTREAM_SECTOR_SIZE;
#endif

	if(!success){
		RemoveModel(streamId);
		ReRequestModel(streamId);
		UpdateMemoryUsed();
		return false;
	}

	STREAM_TRACE(finish.x = STREAMSTATE_LOADED);
	FinishRequest(streamId);
	UpdateMemoryUsed();

	endTime = CTimer::GetCurrentTimeInCycles() / CTimer::GetCyclesPerMillisecond();
	timeDiff = endTime - startTime;
	if(timeDiff > 5)
		debug("%s took %d ms\n", GetObjectName(streamId), timeDiff);

	return true;
}

void
CStreaming::RequestModel(int32 id, int32 flags, bool fromView)
{
	STREAM_TRACE(StreamTrace::Request(id, flags));
	STREAM_TRACE(StreamTrace::Span enqueue(StreamTrace::Recording() && ms_aInfoForModel[id].m_loadState == STREAMSTATE_NOTLOADED
	                                       ? "enqueue" : nil, id));
	CSimpleModelInfo *mi;

	if(ms_aInfoForModel[id].m_loadState == STREAMSTATE_INQUEUE){
		if(!fromView || flags){
			if(requestKind[id] == ViewOnly)
				requestKind[id] = Ordinary;
			else if(IsIslandTail(id)){
				// A new consumer can require the parent during the crossing itself.
				// Priority-only drains must include its dictionary in their budget.
				requestKind[id] = PromotedTail;
				if(id < STREAM_OFFSET_TXD){
					const int slot = CModelInfo::GetModelInfo(id)->GetTxdSlot();
					if(!HasTxdLoaded(slot))
						RequestTxd(slot, flags & STREAMFLAGS_PRIORITY);
				}
			}
		}
		// updgrade to priority
		if(flags & STREAMFLAGS_PRIORITY && !ms_aInfoForModel[id].IsPriority()){
			ms_numPriorityRequests++;
			ms_aInfoForModel[id].m_flags |= STREAMFLAGS_PRIORITY;
		}
	}else if(ms_aInfoForModel[id].m_loadState != STREAMSTATE_NOTLOADED){
		flags &= ~STREAMFLAGS_PRIORITY;
	}
	ms_aInfoForModel[id].m_flags |= flags;

	if(ms_aInfoForModel[id].m_loadState == STREAMSTATE_LOADED){
		// Already loaded, only check changed flags

		if(ms_aInfoForModel[id].m_flags & STREAMFLAGS_NOFADE && id < STREAM_OFFSET_TXD){
			mi = (CSimpleModelInfo*)CModelInfo::GetModelInfo(id);
			if(mi->IsSimple())
				mi->m_alpha = 255;
		}

		// reinsert into list
		if(ms_aInfoForModel[id].m_next){
			ms_aInfoForModel[id].RemoveFromList();
			if(CanRemoveModel(id))
				ms_aInfoForModel[id].AddToList(&ms_startLoadedList);
		}
	}else if(ms_aInfoForModel[id].m_loadState == STREAMSTATE_NOTLOADED ||
	         ms_aInfoForModel[id].m_loadState == STREAMSTATE_LOADED){	// how can this be true again?

		if(ms_aInfoForModel[id].m_loadState == STREAMSTATE_NOTLOADED){
			requestKind[id] = fromView && !flags ? ViewOnly : Ordinary;
			if(id < STREAM_OFFSET_TXD){
				mi = (CSimpleModelInfo*)CModelInfo::GetModelInfo(id);
				STREAM_TRACE(StreamTrace::Source dependency(StreamTrace::Dependency, id));
				RequestModel(STREAM_OFFSET_TXD + mi->GetTxdSlot(), flags, fromView);
				int anim = mi->GetAnimFileIndex();
				if(anim != -1)
					RequestAnim(anim, STREAMFLAGS_DEPENDENCY);
			}
			ms_aInfoForModel[id].AddToList(&ms_startRequestedList);
			ms_numModelsRequested++;
			if(flags & STREAMFLAGS_PRIORITY)
				ms_numPriorityRequests++;
		}

		ms_aInfoForModel[id].m_loadState = STREAMSTATE_INQUEUE;
		ms_aInfoForModel[id].m_flags = flags;
	}
}

#define BIGBUILDINGFLAGS STREAMFLAGS_DONT_REMOVE

void
CStreaming::RequestBigBuildings(eLevelName level)
{
	int i, n;
	CBuilding *b;

	n = CPools::GetBuildingPool()->GetSize()-1;
	for(i = n; i >= 0; i--){
		b = CPools::GetBuildingPool()->GetSlot(i);
		if(b && b->bIsBIGBuilding
#ifdef NO_ISLAND_LOADING
		   && (((FrontEndMenuManager.m_PrefsIslandLoading != CMenuManager::ISLAND_LOADING_LOW) && (b != pIslandLODmainlandEntity) &&
		        (b != pIslandLODbeachEntity)) ||
		       (b->m_level == level))
#else
		   && b->m_level == level
#endif
			)
			if(!b->bStreamBIGBuilding)
				RequestModel(b->GetModelIndex(), BIGBUILDINGFLAGS);
	}
	RequestIslands(level);
}

void
CStreaming::RequestBigBuildings(eLevelName level, const CVector &pos)
{
	int i, n;
	CBuilding *b;

	n = CPools::GetBuildingPool()->GetSize()-1;
	for(i = n; i >= 0; i--){
		b = CPools::GetBuildingPool()->GetSlot(i);
		if(b && b->bIsBIGBuilding
#ifdef NO_ISLAND_LOADING
		    && (((FrontEndMenuManager.m_PrefsIslandLoading != CMenuManager::ISLAND_LOADING_LOW) && (b != pIslandLODmainlandEntity) && (b != pIslandLODbeachEntity)
				) || (b->m_level == level))
#else
		   && b->m_level == level
#endif
		)
			if(b->bStreamBIGBuilding){
				if(CRenderer::ShouldModelBeStreamed(b, pos))
					RequestModel(b->GetModelIndex(), 0);
			}else
				RequestModel(b->GetModelIndex(), BIGBUILDINGFLAGS);
	}
	RequestIslands(level);
}

void
CStreaming::InstanceBigBuildings(eLevelName level, const CVector &pos)
{
	int i, n;
	CBuilding *b;

	n = CPools::GetBuildingPool()->GetSize()-1;
	for(i = n; i >= 0; i--){
		b = CPools::GetBuildingPool()->GetSlot(i);
		if(b && b->bIsBIGBuilding && b->m_level == level &&
		   b->bStreamBIGBuilding && b->m_rwObject == nil)
			if(CRenderer::ShouldModelBeStreamed(b, pos))
				b->CreateRwObject();
	}
}

void
CStreaming::InstanceLoadedModelsInSectorList(CPtrList &list)
{
	CPtrNode *node;
	CEntity *e;
	for(node = list.first; node; node = node->next) {
		e = (CEntity *)node->item;
		if(IsAreaVisible(e->m_area) && e->m_rwObject == nil)
			e->CreateRwObject();
	}
}

void
CStreaming::InstanceLoadedModels(const CVector &pos)
{
	int minX = CWorld::GetSectorIndexX(pos.x - 80.0f);
	if(minX <= 0) minX = 0;

	int minY = CWorld::GetSectorIndexY(pos.y - 80.0f);
	if(minY <= 0) minY = 0;

	int maxX = CWorld::GetSectorIndexX(pos.x + 80.0f);
	if(maxX >= NUMSECTORS_X) maxX = NUMSECTORS_X - 1;

	int maxY = CWorld::GetSectorIndexY(pos.y + 80.0f);
	if(maxY >= NUMSECTORS_Y) maxY = NUMSECTORS_Y - 1;

	int x, y;
	for(y = minY; y <= maxY; y++){
		for(x = minX; x <= maxX; x++){
			CSector *sector = CWorld::GetSector(x, y);
			InstanceLoadedModelsInSectorList(sector->m_lists[ENTITYLIST_BUILDINGS]);
			InstanceLoadedModelsInSectorList(sector->m_lists[ENTITYLIST_BUILDINGS_OVERLAP]);
			InstanceLoadedModelsInSectorList(sector->m_lists[ENTITYLIST_OBJECTS]);
			InstanceLoadedModelsInSectorList(sector->m_lists[ENTITYLIST_DUMMIES]);
		}
	}
}

void
CStreaming::RequestIslands(eLevelName level)
{
	ISLAND_LOADING_ISNT(HIGH)
#ifdef EXTENDED_AIRSPACE
	if(TheCamera.GetPosition().z > 150.0f || level == LEVEL_GENERIC){
		if(islandLODbeach != -1)
			RequestModel(islandLODbeach, BIGBUILDINGFLAGS);
		if(islandLODmainland != -1)
			RequestModel(islandLODmainland, BIGBUILDINGFLAGS);
	}else
#endif
	switch(level){
	case LEVEL_MAINLAND:
		if(islandLODbeach != -1)
			RequestModel(islandLODbeach, BIGBUILDINGFLAGS);
		break;
	case LEVEL_BEACH:
		if(islandLODmainland != -1)
			RequestModel(islandLODmainland, BIGBUILDINGFLAGS);
		break;
	default: break;
	}
}

static char *IGnames[] = {
	"player",
	"player2",
	"player3",
	"player4",
	"player5",
	"player6",
	"player7",
	"player8",
	"player9",
	"play10",
	"play11",
	"igken",
	"igcandy",
	"igsonny",
	"igbuddy",
	"igjezz",
	"ighlary",
	"igphil",
	"igmerc",
	"igdick",
	"igdiaz",
	""
};

static char *CSnames[] = {
	"csplay",
	"csplay2",
	"csplay3",
	"csplay4",
	"csplay5",
	"csplay6",
	"csplay7",
	"csplay8",
	"csplay9",
	"csplay10",
	"csplay11",
	"csken",
	"cscandy",
	"cssonny",
	"csbuddy",
	"csjezz",
	"cshlary",
	"csphil",
	"csmerc",
	"csdick",
	"csdiaz",
	""
};

bool
CStreaming::HasTxdSource(int32 slot)
{
	if(slot < 0 || slot >= TXDSTORESIZE)
		return false;
	TxdDef *def = CTxdStore::GetSlot(slot);
	return def && (ms_aInfoForModel[STREAM_OFFSET_TXD + slot].GetCdSize() > 0 ||
	               (HasTxdLoaded(slot) && def->texDict));
}

bool
CStreaming::HasPedResources(int32 id)
{
	if(id < 0 || id >= MODELINFOSIZE)
		return false;
	CBaseModelInfo *mi = CModelInfo::GetModelInfo(id);
	return mi && mi->GetModelType() == MITYPE_PED && ms_aInfoForModel[id].GetCdSize() > 0 &&
	       HasTxdSource(mi->GetTxdSlot());
}

bool
CStreaming::IsPedReady(int32 id)
{
	if(!HasPedResources(id) || !HasModelLoaded(id))
		return false;
	CBaseModelInfo *mi = CModelInfo::GetModelInfo(id);
	const int slot = mi->GetTxdSlot();
	RwObject *obj = mi->GetRwObject();
	if(!obj || RwObjectGetType(obj) != rpCLUMP || !HasTxdLoaded(slot) || !CTxdStore::GetSlot(slot)->texDict)
		return false;
	RpClump *clump = (RpClump*)obj;
	return GetFirstAtomic(clump) && IsClumpSkinned(clump) && GetAnimHierarchyFromSkinClump(clump);
}

bool
CStreaming::ResolvePlayerModel(const char *name, const char *txd, CPlayerModelSource &source)
{
	if(!VehicleConfig::Identifier(name, sizeof(source.name)) ||
	   (txd && *txd && !VehicleConfig::Identifier(txd, 20)))
		return false;
	CPlayerModelSource next = {};
	strcpy(next.name, name);
	next.txd = -1;
	if(!CGeneral::faststricmp(name, "player")){
		if(!s_basePlayer.size)
			return false;
		next = s_basePlayer;
	}else{
		// Never use a mutable player/special alias as a registered source.
		for(int id = MI_PLAYER + 1; id < MODELINFOSIZE; ++id){
			if(id >= MI_SPECIAL01 && id <= MI_SPECIAL21)
				continue;
			CBaseModelInfo *mi = CModelInfo::GetModelInfo(id);
			if(!mi || CGeneral::faststricmp(mi->GetModelName(), name))
				continue;
			if(mi->GetModelType() != MITYPE_PED ||
			   !ms_aInfoForModel[id].GetCdPosnAndSize(next.pos, next.size))
				return false;
			next.txd = mi->GetTxdSlot();
			break;
		}
		if(!next.size){
			if(!ms_pExtraObjectsDir || !ms_pExtraObjectsDir->FindItem(name, next.pos, next.size) || !next.size)
				return false;
			next.txd = CTxdStore::FindTxdSlot(name);
		}
	}
	if(txd && *txd)
		next.txd = CTxdStore::FindTxdSlot(txd);
	if(!HasTxdSource(next.txd))
		return false;
	source = next;
	return true;
}

bool
CStreaming::StagePlayerModel(const CPlayerModelSource &source, CPedModelInfo &staged)
{
	CBaseModelInfo *player = CModelInfo::GetModelInfo(MI_PLAYER);
	if(!IsPedReady(MI_PLAYER) || player->GetNumRefs() != 1 || ms_disableStreaming ||
	   !HasTxdSource(source.txd) || !source.size || ms_streamingBufferSize <= 0 ||
	   source.size > 2u * (uint32)ms_streamingBufferSize ||
	   source.size > (uint32)(INT32_MAX / CDSTREAM_SECTOR_SIZE) || !ms_pStreamingBuffer[0])
		return false;
	const int anim = player->GetAnimFileIndex();
	if(anim != -1 && !HasAnimLoaded(anim))
		return false;
	FlushChannels();
	const int slot = source.txd;
	if(!HasTxdLoaded(slot)){
		const bool cold = ms_aInfoForModel[STREAM_OFFSET_TXD + slot].m_loadState == STREAMSTATE_NOTLOADED;
		RequestTxd(slot, STREAMFLAGS_DEPENDENCY);
		if(!TryLoadAllRequestedModels(false) || !HasTxdLoaded(slot) || !CTxdStore::GetSlot(slot)->texDict){
			if(cold && !CTxdStore::GetNumRefs(slot) && CanRemoveTxd(slot) && !IsTxdUsedByRequestedModels(slot))
				RemoveTxd(slot);
			return false;
		}
	}
	if(!CTxdStore::GetSlot(slot)->texDict || ms_channelError != -1 || ms_bLoadingBigModel ||
	   ms_channel[0].state != CHANNELSTATE_IDLE || ms_channel[1].state != CHANNELSTATE_IDLE)
		return false;

	// Reuse the contiguous channel buffers only after both channels are idle.
	CTxdStore::AddRef(slot);
	const int bytes = source.size * CDSTREAM_SECTOR_SIZE;
	MakeSpaceFor(bytes);
	const uint32 pos = GetCdImageOffset(CdStreamGetLastPosn()) + source.pos;
	bool ok = false;
	if(CdStreamRead(0, ms_pStreamingBuffer[0], pos, source.size) == STREAM_SUCCESS && CdStreamSync(0) == STREAM_NONE){
		RwMemory mem;
		mem.start = (uint8*)ms_pStreamingBuffer[0];
		mem.length = bytes;
		RwStream *stream = RwStreamOpen(rwSTREAMMEMORY, rwSTREAMREAD, &mem);
		if(stream){
			staged.m_clump = nil;
			staged.m_animFileIndex = anim;
			staged.SetModelName(source.name);
			staged.SetTexDictionary(CTxdStore::GetTxdName(slot));
			CTxdStore::PushCurrentTxd();
			CTxdStore::SetCurrentTxd(slot);
			PUSH_MEMID(MEMID_STREAM_MODELS);
			ok = CFileLoader::LoadClumpFile(stream, MI_PLAYER, &staged);
#ifdef USE_CUSTOM_ALLOCATOR
			if(ok)
				RpClumpForAllAtomics(staged.m_clump, RegisterAtomicMemPtrsCB, nil);
#endif
			POP_MEMID();
			CTxdStore::PopCurrentTxd();
			RwStreamClose(stream, &mem);
		}
	}
	CTxdStore::RemoveRefWithoutDelete(slot);
	return ok;
}

void
CStreaming::InstallPlayerModel(const CPlayerModelSource &source, CPedModelInfo &staged, RwObject *instance)
{
	STREAM_TRACE(StreamTrace::Source from(StreamTrace::Special));
	CPedModelInfo *mi = (CPedModelInfo*)CModelInfo::GetModelInfo(MI_PLAYER);
	assert(mi->GetNumRefs() == 0 && staged.m_clump && instance);
	CStreamingInfo &info = ms_aInfoForModel[MI_PLAYER];
	const uint8 flags = info.m_flags;
	RemoveModel(MI_PLAYER);
	mi->SetModelName(source.name);
	mi->SetTexDictionary(CTxdStore::GetTxdName(source.txd));
	// Transfer SetClump's TXD / animation refs and collision ownership exactly once.
	mi->m_clump = staged.m_clump;
	mi->m_hitColModel = staged.m_hitColModel;
	staged.m_clump = nil;
	staged.m_hitColModel = nil;
	CVisibilityPlugins::SetClumpModelInfo(mi->m_clump, mi);
	CVisibilityPlugins::SetClumpModelInfo((RpClump*)instance, mi);
	info.SetCdPosnAndSize(source.pos, source.size);
	info.m_nextID = -1;
	info.m_flags = (flags & STREAMFLAGS_CANT_REMOVE) | STREAMFLAGS_DEPENDENCY;
	info.m_loadState = STREAMSTATE_LOADED;
	STREAM_TRACE(StreamTrace::Mark("install", MI_PLAYER, source.pos, source.size, source.txd));
#ifdef USE_CUSTOM_ALLOCATOR
	UpdateMemoryUsed();
#else
	ms_memoryUsed += source.size * CDSTREAM_SECTOR_SIZE;
#endif
}

void
CStreaming::RequestSpecialModel(int32 modelId, const char *modelName, int32 flags)
{
	STREAM_TRACE(StreamTrace::Source from(StreamTrace::Special));
	CBaseModelInfo *mi;
	int txdId;
	char oldName[48];
	uint32 pos, size;
	int i, n;

	if(!modelName || !*modelName || strlen(modelName) > 19 || modelId < 0 || modelId >= MODELINFOSIZE ||
	   !(mi = CModelInfo::GetModelInfo(modelId))){
		Error("RequestSpecialModel: invalid request (slot %d)\n", modelId);
		return;
	}
	if(modelId != MI_PLAYER && strncasecmp("CSPlay", modelName, 6) == 0){
		char *curname = CModelInfo::GetModelInfo(MI_PLAYER)->GetModelName();
		for(int i = 0; CSnames[i][0]; i++){
			if(strcasecmp(curname, IGnames[i]) == 0){
				modelName = CSnames[i];
				break;
			}
		}
	}
	CPlayerModelSource source = {};
	if(modelId == MI_PLAYER){
		if(!ResolvePlayerModel(modelName, PedConfig::GetOutfitTxdOverride(modelName), source)){
			Error("RequestSpecialModel: missing player source or TXD: %s\n", modelName);
			return;
		}
		modelName = source.name;
		pos = source.pos;
		size = source.size;
		CStreamingInfo &info = ms_aInfoForModel[modelId];
		if(!CGeneral::faststricmp(mi->GetModelName(), modelName) &&
		   info.m_position == pos && info.m_size == size && mi->GetTxdSlot() == source.txd){
			RequestModel(modelId, flags);
			return;
		}
		if(mi->GetNumRefs()){
			Error("RequestSpecialModel: player still in use; change refused\n");
			return;
		}
	}else{
		if(!CGeneral::faststrcmp(mi->GetModelName(), modelName) &&
		   ms_aInfoForModel[modelId].GetCdSize()){
			RequestModel(modelId, flags);
			return;
		}
		if(!ms_pExtraObjectsDir || !ms_pExtraObjectsDir->FindItem(modelName, pos, size) || !size){
			Error("RequestSpecialModel: missing special DFF %s, slot %d unchanged\n", modelName, modelId);
			return;
		}
	}

	if(mi->GetNumRefs() > 0){
		n = CPools::GetPedPool()->GetSize()-1;
		for(i = n; i >= 0 && mi->GetNumRefs() > 0; i--){
			CPed *ped = CPools::GetPedPool()->GetSlot(i);
			if(ped && ped->GetModelIndex() == modelId &&
			   !ped->IsPlayer() && ped->CanBeDeletedEvenInVehicle())
				CTheScripts::RemoveThisPed(ped);
		}
		n = CPools::GetObjectPool()->GetSize()-1;
		for(i = n; i >= 0 && mi->GetNumRefs() > 0; i--){
			CObject *obj = CPools::GetObjectPool()->GetSlot(i);
			if(obj && obj->GetModelIndex() == modelId && obj->CanBeDeleted()){
				CWorld::Remove(obj);
				CWorld::RemoveReferencesToDeletedObject(obj);
				delete obj;
			}
		}
	}

	strcpy(oldName, mi->GetModelName());
	mi->SetModelName(modelName);

	// What exactly is going on here?
	if(CModelInfo::GetModelInfo(oldName, nil)){
		txdId = CTxdStore::FindTxdSlot(oldName);
		if(txdId != -1 && CTxdStore::GetSlot(txdId)->texDict){
			CTxdStore::AddRef(txdId);
			RemoveModel(modelId);
			CTxdStore::RemoveRefWithoutDelete(txdId);
		}else
			RemoveModel(modelId);
	}else
		RemoveModel(modelId);

	mi->ClearTexDictionary();
	if(modelId == MI_PLAYER)
		mi->SetTexDictionary(CTxdStore::GetTxdName(source.txd));
	else
		mi->SetTexDictionary(CTxdStore::FindTxdSlot(modelName) == -1 ? "generic" : modelName);
	ms_aInfoForModel[modelId].SetCdPosnAndSize(pos, size);
	ms_aInfoForModel[modelId].m_nextID = -1;
	RequestModel(modelId, flags);
}

void
CStreaming::RequestSpecialChar(int32 charId, const char *modelName, int32 flags)
{
	RequestSpecialModel(charId + MI_SPECIAL01, modelName, flags);
}

bool
CStreaming::HasSpecialCharLoaded(int32 id)
{
	return HasModelLoaded(id + MI_SPECIAL01);
}

void
CStreaming::SetMissionDoesntRequireSpecialChar(int32 id)
{
	return SetMissionDoesntRequireModel(id + MI_SPECIAL01);
}

void
CStreaming::DecrementRef(int32 id)
{
	ms_numModelsRequested--;
	if(ms_aInfoForModel[id].IsPriority()){
		ms_aInfoForModel[id].m_flags &= ~STREAMFLAGS_PRIORITY;
		ms_numPriorityRequests--;
	}
}

void
CStreaming::RemoveModel(int32 id)
{
	int i;

	if(ms_aInfoForModel[id].m_loadState == STREAMSTATE_NOTLOADED)
		return;

	STREAM_TRACE(StreamTrace::Span release("release", id));
	STREAM_TRACE(if(IsIslandTail(id))
		StreamTrace::Mark("tail_drop", id, CTimer::GetTimeInMilliseconds() - tailStart));
	STREAM_TRACE(StreamTrace::Remove(id));
	requestKind[id] = Ordinary;
	if(ms_aInfoForModel[id].m_loadState == STREAMSTATE_LOADED){
		if(id < STREAM_OFFSET_TXD)
			CModelInfo::GetModelInfo(id)->DeleteRwObject();
		else if(id >= STREAM_OFFSET_TXD && id < STREAM_OFFSET_COL){
			if(inWorldPump && Performance::ReclaimMode != Performance::RECLAIM_STOCK)
				lastTxdRelease[id - STREAM_OFFSET_TXD] = CTimer::GetTimeInMilliseconds();
			CTxdStore::RemoveTxd(id - STREAM_OFFSET_TXD);
		}else if(id >= STREAM_OFFSET_COL && id < STREAM_OFFSET_ANIM)
			CColStore::RemoveCol(id - STREAM_OFFSET_COL);
		else if(id >= STREAM_OFFSET_ANIM){
			assert(id < NUMSTREAMINFO);
			CAnimManager::RemoveAnimBlock(id - STREAM_OFFSET_ANIM);
		}
		ms_memoryUsed -= ms_aInfoForModel[id].GetCdSize()*CDSTREAM_SECTOR_SIZE;
	}

	if(ms_aInfoForModel[id].m_next){
		// Remove from list, model is neither loaded nor requested
		if(ms_aInfoForModel[id].m_loadState == STREAMSTATE_INQUEUE)
			DecrementRef(id);
		ms_aInfoForModel[id].RemoveFromList();
	}else if(ms_aInfoForModel[id].m_loadState == STREAMSTATE_READING){
		for(i = 0; i < 4; i++){
			if(ms_channel[0].streamIds[i] == id)
				ms_channel[0].streamIds[i] = -1;
			if(ms_channel[1].streamIds[i] == id)
				ms_channel[1].streamIds[i] = -1;
		}
	}

	if(ms_aInfoForModel[id].m_loadState == STREAMSTATE_STARTED){
		if(id < STREAM_OFFSET_TXD)
			RpClumpGtaCancelStream();
		else if(id >= STREAM_OFFSET_TXD && id < STREAM_OFFSET_COL)
			CTxdStore::RemoveTxd(id - STREAM_OFFSET_TXD);
		else if(id >= STREAM_OFFSET_COL && id < STREAM_OFFSET_ANIM)
			CColStore::RemoveCol(id - STREAM_OFFSET_COL);
		else if(id >= STREAM_OFFSET_ANIM){
			assert(id < NUMSTREAMINFO);
			CAnimManager::RemoveAnimBlock(id - STREAM_OFFSET_ANIM);
		}
	}

	ms_aInfoForModel[id].m_loadState = STREAMSTATE_NOTLOADED;
}

void
CStreaming::RemoveUnusedBuildings(eLevelName level)
{
	if(level != LEVEL_BEACH)
		RemoveBuildings(LEVEL_BEACH);
	if(level != LEVEL_MAINLAND)
		RemoveBuildings(LEVEL_MAINLAND);
}

void
CStreaming::RemoveBuildings(eLevelName level)
{
	int i, n;
	CEntity *e;
	CBaseModelInfo *mi;

	n = CPools::GetBuildingPool()->GetSize()-1;
	for(i = n; i >= 0; i--){
		e = CPools::GetBuildingPool()->GetSlot(i);
		if(e && e->m_level == level){
			mi = CModelInfo::GetModelInfo(e->GetModelIndex());
			if(!e->bImBeingRendered){
				e->DeleteRwObject();
				if (mi->GetNumRefs() == 0)
					RemoveModel(e->GetModelIndex());
			}
		}
	}

	n = CPools::GetTreadablePool()->GetSize()-1;
	for(i = n; i >= 0; i--){
		e = CPools::GetTreadablePool()->GetSlot(i);
		if(e && e->m_level == level){
			mi = CModelInfo::GetModelInfo(e->GetModelIndex());
			if(!e->bImBeingRendered){
				e->DeleteRwObject();
				if (mi->GetNumRefs() == 0)
					RemoveModel(e->GetModelIndex());
			}
		}
	}

	n = CPools::GetObjectPool()->GetSize()-1;
	for(i = n; i >= 0; i--){
		e = CPools::GetObjectPool()->GetSlot(i);
		if(e && e->m_level == level){
			mi = CModelInfo::GetModelInfo(e->GetModelIndex());
			if(!e->bImBeingRendered && ((CObject*)e)->ObjectCreatedBy == GAME_OBJECT){
				e->DeleteRwObject();
				if (mi->GetNumRefs() == 0)
					RemoveModel(e->GetModelIndex());
			}
		}
	}

	n = CPools::GetDummyPool()->GetSize()-1;
	for(i = n; i >= 0; i--){
		e = CPools::GetDummyPool()->GetSlot(i);
		if(e && e->m_level == level){
			mi = CModelInfo::GetModelInfo(e->GetModelIndex());
			if(!e->bImBeingRendered){
				e->DeleteRwObject();
				if (mi->GetNumRefs() == 0)
					RemoveModel(e->GetModelIndex());
			}
		}
	}
}

void
CStreaming::RemoveBuildingsNotInArea(int32 area)
{
	int i, n;
	CEntity *e;

	n = CPools::GetBuildingPool()->GetSize()-1;
	for(i = n; i >= 0; i--){
		e = CPools::GetBuildingPool()->GetSlot(i);
		if(e && e->m_rwObject && !IsAreaVisible(area) &&
		   (!e->bIsBIGBuilding || e->bStreamBIGBuilding)){
			if(e->bIsBIGBuilding)
				RequestModel(e->GetModelIndex(), 0);
			if(!e->bImBeingRendered)
				e->DeleteRwObject();
		}
	}

	n = CPools::GetTreadablePool()->GetSize()-1;
	for(i = n; i >= 0; i--){
		e = CPools::GetTreadablePool()->GetSlot(i);
		if(e && e->m_rwObject && !IsAreaVisible(area) &&
		   (!e->bIsBIGBuilding || e->bStreamBIGBuilding)){
			if(e->bIsBIGBuilding)
				RequestModel(e->GetModelIndex(), 0);
			if(!e->bImBeingRendered)
				e->DeleteRwObject();
		}
	}

	n = CPools::GetObjectPool()->GetSize()-1;
	for(i = n; i >= 0; i--){
		e = CPools::GetObjectPool()->GetSlot(i);
		if(e && e->m_rwObject && !IsAreaVisible(area) &&
		   (!e->bIsBIGBuilding || e->bStreamBIGBuilding)){
			if(e->bIsBIGBuilding)
				RequestModel(e->GetModelIndex(), 0);
			if(!e->bImBeingRendered)
				e->DeleteRwObject();
		}
	}

	n = CPools::GetDummyPool()->GetSize()-1;
	for(i = n; i >= 0; i--){
		e = CPools::GetDummyPool()->GetSlot(i);
		if(e && e->m_rwObject && !IsAreaVisible(area) &&
		   (!e->bIsBIGBuilding || e->bStreamBIGBuilding)){
			if(e->bIsBIGBuilding)
				RequestModel(e->GetModelIndex(), 0);
			if(!e->bImBeingRendered)
				e->DeleteRwObject();
		}
	}
}

void
CStreaming::RemoveUnusedBigBuildings(eLevelName level)
{
	ISLAND_LOADING_IS(LOW)
	{
	if(level != LEVEL_BEACH)
		RemoveBigBuildings(LEVEL_BEACH);
	if(level != LEVEL_MAINLAND)
		RemoveBigBuildings(LEVEL_MAINLAND);
	}
	RemoveIslandsNotUsed(level);
}

void
DeleteIsland(CEntity *island)
{
	if(island == nil)
		return;
	if(island->bImBeingRendered)
		debug("Didn't delete island because it was being rendered\n");
	else{
		island->DeleteRwObject();
		CStreaming::RemoveModel(island->GetModelIndex());
	}
}

void
CStreaming::RemoveIslandsNotUsed(eLevelName level)
{
	int i;
	if(pIslandLODmainlandEntity == nil)
	for(i = CPools::GetBuildingPool()->GetSize()-1; i >= 0; i--){
		CBuilding *building = CPools::GetBuildingPool()->GetSlot(i);
		if(building == nil)
			continue;
		if(building->GetModelIndex() == islandLODmainland)
			pIslandLODmainlandEntity = building;
		if(building->GetModelIndex() == islandLODbeach)
			pIslandLODbeachEntity = building;
	}
#ifdef NO_ISLAND_LOADING
	if(FrontEndMenuManager.m_PrefsIslandLoading == CMenuManager::ISLAND_LOADING_HIGH) {
		DeleteIsland(pIslandLODmainlandEntity);
		DeleteIsland(pIslandLODbeachEntity);
	} else
#endif
#ifdef EXTENDED_AIRSPACE
	if(TheCamera.GetPosition().z > 150.0f){
		DeleteIsland(pIslandLODmainlandEntity);
		DeleteIsland(pIslandLODbeachEntity);
	}else if(level != LEVEL_GENERIC)
#endif
	switch(level){
	case LEVEL_MAINLAND:
		DeleteIsland(pIslandLODmainlandEntity);
		break;
	case LEVEL_BEACH:
		DeleteIsland(pIslandLODbeachEntity);

		break;
	}
}

void
CStreaming::RemoveBigBuildings(eLevelName level)
{
	int i, n;
	CEntity *e;
	CBaseModelInfo *mi;

	n = CPools::GetBuildingPool()->GetSize()-1;
	for(i = n; i >= 0; i--){
		e = CPools::GetBuildingPool()->GetSlot(i);
		if(e && e->bIsBIGBuilding && e->m_level == level){
			mi = CModelInfo::GetModelInfo(e->GetModelIndex());
			if(!e->bImBeingRendered){
				e->DeleteRwObject();
				if (mi->GetNumRefs() == 0)
					RemoveModel(e->GetModelIndex());
			}
		}
	}
}

bool
CStreaming::RemoveLoadedVehicle(void)
{
	STREAM_TRACE(StreamTrace::Source from(StreamTrace::VehicleSlot));
	int i, id;

	for(i = 0; i < MAXVEHICLESLOADED; i++){
		ms_lastVehicleDeleted++;
		if(ms_lastVehicleDeleted == MAXVEHICLESLOADED)
			ms_lastVehicleDeleted = 0;
		id = ms_vehiclesLoaded[ms_lastVehicleDeleted];
		if(id != -1 && CanRemoveModel(id) && CModelInfo::GetModelInfo(id)->GetNumRefs() == 0 &&
		   ms_aInfoForModel[id].m_loadState == STREAMSTATE_LOADED)
			goto found;
	}
	return false;
found:
	RemoveModel(ms_vehiclesLoaded[ms_lastVehicleDeleted]);
	ms_numVehiclesLoaded--;
	ms_vehiclesLoaded[ms_lastVehicleDeleted] = -1;
	CVehicleModelInfo* pVehicleInfo = (CVehicleModelInfo*)CModelInfo::GetModelInfo(id);
	if (pVehicleInfo->m_vehicleClass != -1)
		CCarCtrl::RemoveFromLoadedVehicleArray(id, pVehicleInfo->m_vehicleClass);
	return true;
}

// A detail eviction can destroy its entire dictionary on the last atomic.
// Look only at a bounded part of the LRU tail; never pin a whole island.
static int32
RankDetailVictim(CStreamingInfo *first, uint32 excludeMask)
{
	const int32 stock = int32(first - CStreaming::ms_aInfoForModel);
	int32 pick = -1;
	int bestTier = -1;
	float farthest = 0.0f;
	const uint32 now = CTimer::GetTimeInMilliseconds();
	int scanned = 0, eligible = 0;
	const uint32 protectedFlags = excludeMask | STREAMFLAGS_CANT_REMOVE | STREAMFLAGS_PRIORITY;
	for(auto *si = first; si != &CStreaming::ms_startLoadedList && scanned < 32 && eligible < 8; si = si->m_prev){
		// If the LRU entry itself was unsafe, let the outer loop advance once.
		if(scanned && !eligible)
			break;
		++scanned;
		const int32 id = int32(si - CStreaming::ms_aInfoForModel);
		if(id >= STREAM_OFFSET_TXD || si->m_loadState != STREAMSTATE_LOADED ||
		   (si->m_flags & protectedFlags))
			continue;
		auto *base = CModelInfo::GetModelInfo(id);
		if(!base || base->GetModelType() != MITYPE_SIMPLE || base->GetNumRefs() || base->GetAnimFileIndex() != -1)
			continue;
		auto *mi = (CSimpleModelInfo*)base;
		const int slot = mi->GetTxdSlot();
		if(slot < 0 || slot >= TXDSTORESIZE || !CTxdStore::GetSlot(slot))
			continue;
		const bool last = CTxdStore::GetNumRefs(slot) <= mi->m_numAtomics;
		const uint32 txdFlags = last ? CStreaming::ms_aInfoForModel[STREAM_OFFSET_TXD + slot].m_flags : 0;
		if(last && ((txdFlags & protectedFlags) || CStreaming::IsTxdUsedByRequestedModels(slot)))
			continue;
		// DEPENDENCY can persist after loading. Never promote it, or pin it forever.
		const bool dependency = (si->m_flags | txdFlags) & STREAMFLAGS_DEPENDENCY;
		if(dependency && id != stock)
			continue;

		++eligible;
		const ModelView &v = views[id];
		const float d2 = v.valid ? (TheCamera.GetPosition() - CVector(v.x, v.y, v.z)).MagnitudeSqr() : 0.0f;
		const bool recent = v.valid && now - v.seen <= 2000;
		// Avoid a second last-reference eviction on a hot turn when cold detail is available.
		const bool reused = last && lastTxdRelease[slot] && now - lastTxdRelease[slot] <= 20000;
		int tier = 3;
		if(dependency)
			tier = 0;
		else if(mi->m_isBigBuilding)
			tier = recent ? 0 : 2;
		else if(recent && d2 <= sq(300.0f))
			tier = 1;
		else if(reused)
			tier = 2;
		if(tier > bestTier || (tier == bestTier && d2 > farthest)){
			pick = id;
			bestTier = tier;
			farthest = d2;
		}
	}
	STREAM_TRACE(StreamTrace::Mark("evict_choice", stock, pick, scanned, eligible, bestTier));
	return Performance::ReclaimMode == Performance::RECLAIM_OBSERVE ? stock : pick;
}

bool
CStreaming::RemoveLeastUsedModel(uint32 excludeMask)
{
	STREAM_TRACE(StreamTrace::Source from(StreamTrace::Reclaim));
	CStreamingInfo *si;
	int streamId;

	const bool rank = inWorldPump && Performance::ReclaimMode != Performance::RECLAIM_STOCK && HighFreeRoam();
	for(si = ms_endLoadedList.m_prev; si != &ms_startLoadedList; si = si->m_prev){
		if(si->m_flags & excludeMask)
			continue;
		streamId = si - ms_aInfoForModel;
		if(streamId < STREAM_OFFSET_TXD){
			if (CModelInfo::GetModelInfo(streamId)->GetNumRefs() == 0) {
				if(rank && CModelInfo::GetModelInfo(streamId)->GetModelType() == MITYPE_SIMPLE){
					streamId = RankDetailVictim(si, excludeMask);
					if(streamId == -1)
						continue;
				}
				RemoveModel(streamId);
				return true;
			}
		}else if(streamId >= STREAM_OFFSET_TXD && streamId < STREAM_OFFSET_COL){
			if(CTxdStore::GetNumRefs(streamId - STREAM_OFFSET_TXD) == 0 &&
			   !IsTxdUsedByRequestedModels(streamId - STREAM_OFFSET_TXD)){
				RemoveModel(streamId);
				return true;
			}
		}else if(streamId >= STREAM_OFFSET_ANIM){
			assert(streamId < NUMSTREAMINFO);
			if(CAnimManager::GetNumRefsToAnimBlock(streamId - STREAM_OFFSET_ANIM) == 0 &&
			   !AreAnimsUsedByRequestedModels(streamId - STREAM_OFFSET_ANIM)){
				RemoveModel(streamId);
				return true;
			}
		}
	}
	return (ms_numVehiclesLoaded > 7 || CGame::currArea != AREA_MAIN_MAP && ms_numVehiclesLoaded > 4) && RemoveLoadedVehicle();
}

void
CStreaming::RemoveAllUnusedModels(void)
{
	int i;

	for(i = 0; i < MAXVEHICLESLOADED; i++)
		RemoveLoadedVehicle();

	for(i = NUM_DEFAULT_MODELS; i < MODELINFOSIZE; i++){
		if(ms_aInfoForModel[i].m_loadState == STREAMSTATE_LOADED &&
		    CModelInfo::GetModelInfo(i)->GetNumRefs() == 0) {
			RemoveModel(i);
			ms_aInfoForModel[i].m_loadState = STREAMSTATE_NOTLOADED;
		}
	}
}

void
CStreaming::RemoveUnusedModelsInLoadedList(void)
{
	// empty
}

bool
CStreaming::RemoveLoadedZoneModel(void)
{
	int i;

	if(ms_currentPedGrp == -1)
		return false;

	for(i = 0; i < NUMMODELSPERPEDGROUP; i++){
		int mi = CPopulation::ms_pPedGroups[ms_currentPedGrp].models[i];
		if(mi != -1 && ms_bIsPedFromPedGroupLoaded[i] &&
		   HasModelLoaded(mi) &&  CanRemoveModel(mi) &&
		   CModelInfo::GetModelInfo(mi)->GetNumRefs() == 0){
			RemoveModel(mi);
			for(int k = 0; k < NUMMODELSPERPEDGROUP; ++k){
				if(ms_bIsPedFromPedGroupLoaded[k] && CPopulation::ms_pPedGroups[ms_currentPedGrp].models[k] == mi){
					ms_bIsPedFromPedGroupLoaded[k] = false;
					--ms_numPedsLoaded;
				}
			}
			return true;
		}
	}

	return false;
}

bool
CStreaming::IsTxdUsedByRequestedModels(int32 txdId)
{
	STREAM_TRACE(StreamTrace::Span scan("txd_scan", txdId + STREAM_OFFSET_TXD, 0, 0, 1));
	CStreamingInfo *si;
	int streamId;
	int i;

	for(si = ms_startRequestedList.m_next; si != &ms_endRequestedList; si = si->m_next){
		STREAM_TRACE(++scan.x);
		streamId = si - ms_aInfoForModel;
		if(streamId < STREAM_OFFSET_TXD &&
		   CModelInfo::GetModelInfo(streamId)->GetTxdSlot() == txdId)
			return true;
	}

	for(i = 0; i < 4; i++){
		STREAM_TRACE(++scan.y);
		streamId = ms_channel[0].streamIds[i];
		if(streamId != -1 && streamId < STREAM_OFFSET_TXD &&
		   CModelInfo::GetModelInfo(streamId)->GetTxdSlot() == txdId)
			return true;
		STREAM_TRACE(++scan.y);
		streamId = ms_channel[1].streamIds[i];
		if(streamId != -1 && streamId < STREAM_OFFSET_TXD &&
		   CModelInfo::GetModelInfo(streamId)->GetTxdSlot() == txdId)
			return true;
	}

	STREAM_TRACE(scan.z = 0);
	return false;
}

bool
CStreaming::AreAnimsUsedByRequestedModels(int32 animId)
{
	STREAM_TRACE(StreamTrace::Span scan("anim_scan", animId + STREAM_OFFSET_ANIM, 0, 0, 1));
	CStreamingInfo *si;
	int streamId;
	int i;

	for(si = ms_startRequestedList.m_next; si != &ms_endRequestedList; si = si->m_next){
		STREAM_TRACE(++scan.x);
		streamId = si - ms_aInfoForModel;
		if(streamId < STREAM_OFFSET_TXD &&
		   CModelInfo::GetModelInfo(streamId)->GetAnimFileIndex() == animId)
			return true;
	}

	for(i = 0; i < 4; i++){
		STREAM_TRACE(++scan.y);
		streamId = ms_channel[0].streamIds[i];
		if(streamId != -1 && streamId < STREAM_OFFSET_TXD &&
		   CModelInfo::GetModelInfo(streamId)->GetAnimFileIndex() == animId)
			return true;
		STREAM_TRACE(++scan.y);
		streamId = ms_channel[1].streamIds[i];
		if(streamId != -1 && streamId < STREAM_OFFSET_TXD &&
		   CModelInfo::GetModelInfo(streamId)->GetAnimFileIndex() == animId)
			return true;
	}

	STREAM_TRACE(scan.z = 0);
	return false;
}

int32
CStreaming::GetAvailableVehicleSlot(void)
{
	int i;
	for(i = 0; i < MAXVEHICLESLOADED; i++)
		if(ms_vehiclesLoaded[i] == -1)
			return i;
	return -1;
}

bool
CStreaming::AddToLoadedVehiclesList(int32 modelId)
{
	int i;
	int id;

	if(ms_numVehiclesLoaded < desiredNumVehiclesLoaded){
		// still room for vehicles
		for(i = 0; i < MAXVEHICLESLOADED; i++){
			if(ms_vehiclesLoaded[ms_lastVehicleDeleted] == -1)
				break;
			ms_lastVehicleDeleted++;
			if(ms_lastVehicleDeleted == MAXVEHICLESLOADED)
				ms_lastVehicleDeleted = 0;
		}
		assert(ms_vehiclesLoaded[ms_lastVehicleDeleted] == -1);
		ms_numVehiclesLoaded++;
	}else{
		// find vehicle we can remove
		for(i = 0; i < MAXVEHICLESLOADED; i++){
			id = ms_vehiclesLoaded[ms_lastVehicleDeleted];
			if(id != -1 && CanRemoveModel(id) &&
			   CModelInfo::GetModelInfo(id)->GetNumRefs() == 0)
				goto found;
			ms_lastVehicleDeleted++;
			if(ms_lastVehicleDeleted == MAXVEHICLESLOADED)
				ms_lastVehicleDeleted = 0;
		}
		id = -1;
found:
		if(id == -1){
			// didn't find anything, try a free slot
			id = GetAvailableVehicleSlot();
			if(id == -1)
				return false;	// still no luck
			ms_lastVehicleDeleted = id;
			// this is more than we wanted actually
			ms_numVehiclesLoaded++;
		}
		else{
			RemoveModel(id);
			CVehicleModelInfo* pVehicleInfo = (CVehicleModelInfo*)CModelInfo::GetModelInfo(id);
			if (pVehicleInfo->m_vehicleClass != -1)
				CCarCtrl::RemoveFromLoadedVehicleArray(id, pVehicleInfo->m_vehicleClass);
		}
	}

	ms_vehiclesLoaded[ms_lastVehicleDeleted++] = modelId;
	if(ms_lastVehicleDeleted == MAXVEHICLESLOADED)
		ms_lastVehicleDeleted = 0;
	CVehicleModelInfo* pVehicleInfo = (CVehicleModelInfo*)CModelInfo::GetModelInfo(modelId);
	if (pVehicleInfo->m_vehicleClass != -1)
		CCarCtrl::AddToLoadedVehicleArray(modelId, pVehicleInfo->m_vehicleClass, pVehicleInfo->m_frequency);
	return true;
}

bool
CStreaming::IsObjectInCdImage(int32 id)
{
	uint32 posn, size;
	return ms_aInfoForModel[id].GetCdPosnAndSize(posn, size);
}

void
CStreaming::SetModelIsDeletable(int32 id)
{
	if(id < 0 || id >= NUMSTREAMINFO){
		Error("Streaming: invalid release id %d\n", id);
		return;
	}
	ms_aInfoForModel[id].m_flags &= ~STREAMFLAGS_DONT_REMOVE;
	if ((id >= STREAM_OFFSET_TXD || CModelInfo::GetModelInfo(id)->GetModelType() != MITYPE_VEHICLE) &&
	   (ms_aInfoForModel[id].m_flags & STREAMFLAGS_SCRIPTOWNED) == 0){
		if(ms_aInfoForModel[id].m_loadState != STREAMSTATE_LOADED)
			RemoveModel(id);
		else if(ms_aInfoForModel[id].m_next == nil)
			ms_aInfoForModel[id].AddToList(&ms_startLoadedList);
	}
}

void
CStreaming::SetModelTxdIsDeletable(int32 id)
{
	SetModelIsDeletable(CModelInfo::GetModelInfo(id)->GetTxdSlot() + STREAM_OFFSET_TXD);
}

void
CStreaming::SetMissionDoesntRequireModel(int32 id)
{
	ms_aInfoForModel[id].m_flags &= ~STREAMFLAGS_SCRIPTOWNED;
	if ((id >= STREAM_OFFSET_TXD || CModelInfo::GetModelInfo(id)->GetModelType() != MITYPE_VEHICLE) &&
	   (ms_aInfoForModel[id].m_flags & STREAMFLAGS_DONT_REMOVE) == 0){
		if(ms_aInfoForModel[id].m_loadState != STREAMSTATE_LOADED)
			RemoveModel(id);
		else if(ms_aInfoForModel[id].m_next == nil)
			ms_aInfoForModel[id].AddToList(&ms_startLoadedList);
	}
}

void
CStreaming::LoadInitialPeds(void)
{
	RequestModel(MI_COP, STREAMFLAGS_DONT_REMOVE);
	RequestModel(MI_MALE01, STREAMFLAGS_DONT_REMOVE);
	RequestModel(MI_TAXI_D, STREAMFLAGS_DONT_REMOVE);
}

void
CStreaming::LoadInitialWeapons(void)
{
	CStreaming::RequestModel(MI_NIGHTSTICK, STREAMFLAGS_DONT_REMOVE);
	CStreaming::RequestModel(MI_MISSILE, STREAMFLAGS_DONT_REMOVE);
}

void
CStreaming::LoadInitialVehicles(void)
{
	ms_numVehiclesLoaded = 0;
	ms_lastVehicleDeleted = 0;

	RequestModel(MI_POLICE, STREAMFLAGS_DONT_REMOVE);
}

void
CStreaming::StreamVehiclesAndPeds(void)
{
	int i, model;
	static int modelQualityClass = 0;

	if(CRecordDataForGame::IsRecording() ||
	   CRecordDataForGame::IsPlayingBack()
#ifdef FIX_BUGS
	   || CReplay::IsPlayingBack()
#endif
		)
		return;

	CWanted *wanted = FindPlayerPed()->m_pWanted;
	CVehicle *playerVeh = FindPlayerVehicle();
	const bool playerInAir = playerVeh &&
		(playerVeh->IsHeli() || playerVeh->IsPlane() ||
		 playerVeh->IsRealHeli() || playerVeh->IsRealPlane() ||
		 playerVeh->IsJetAircraft() ||
		 VehicleConfig::IsWaterPlane(playerVeh->GetModelIndex()) ||
		 playerVeh->GetModelIndex() == MI_DODO ||
		 (playerVeh->pHandling && mod_HandlingManager.Kind(playerVeh->pHandling->nIdentifier) == VehicleKind::WaterPlane));
	const bool helisRequired = !playerInAir && wanted->NumOfHelisRequired() > 0;
	const int32 gunshipWeaponModel = CWeaponInfo::IsExtendedModelAvailable(MI_M16A1) ? MI_M16A1 : MI_RUGER;

	PedConfig::StreamCopModels(COP_STREET, wanted->GetWantedLevel() >= 1);
	PedConfig::StreamCopModels(COP_SWAT, wanted->AreSwatRequired());
	PedConfig::StreamCopModels(COP_FBI, wanted->AreFbiRequired());
	PedConfig::StreamCopModels(COP_ARMY, wanted->AreArmyRequired());

	if(wanted->AreSwatRequired()){
		RequestModel(MI_ENFORCER, STREAMFLAGS_DONT_REMOVE);
		RequestModel(MI_SWAT, STREAMFLAGS_DONT_REMOVE);
	}else{
		SetModelIsDeletable(MI_ENFORCER);
		if(!HasModelLoaded(MI_ENFORCER) && !helisRequired)
			SetModelIsDeletable(MI_SWAT);
	}

	if(wanted->AreFbiRequired()){
		RequestModel(MI_FBIRANCH, STREAMFLAGS_DONT_REMOVE);
		RequestModel(MI_FBI, STREAMFLAGS_DONT_REMOVE);
	}else{
		SetModelIsDeletable(MI_FBIRANCH);
		if(!HasModelLoaded(MI_FBIRANCH))
			SetModelIsDeletable(MI_FBI);
	}

	if(wanted->AreArmyRequired()){
		const bool patrol = wanted->UseSixStarPatrols();
		RequestModel(patrol ? MI_PATRIOT : MI_RHINO, STREAMFLAGS_DONT_REMOVE);
		SetModelIsDeletable(patrol ? MI_RHINO : MI_PATRIOT);
		RequestModel(MI_BARRACKS, STREAMFLAGS_DONT_REMOVE);
		RequestModel(MI_ARMY, STREAMFLAGS_DONT_REMOVE);
	}else{
		SetModelIsDeletable(MI_RHINO);
		SetModelIsDeletable(MI_PATRIOT);
		SetModelIsDeletable(MI_BARRACKS);
		// Ordinary civilian Patriots must not keep the army model pinned.
		if(!HasModelLoaded(MI_RHINO) && !HasModelLoaded(MI_BARRACKS))
			SetModelIsDeletable(MI_ARMY);
	}

	if(helisRequired){
		RequestModel(MI_POLMAV, STREAMFLAGS_DONT_REMOVE);
		RequestModel(MI_SWAT, STREAMFLAGS_DONT_REMOVE);
		// Keep shared gunship rifle warm with flags=0 LRU request (do not lock DONT_REMOVE or cancel via SetModelIsDeletable).
		RequestModel(gunshipWeaponModel, 0);
	}else{
		SetModelIsDeletable(MI_POLMAV);
		if(!wanted->AreSwatRequired() && !HasModelLoaded(MI_ENFORCER))
			SetModelIsDeletable(MI_SWAT);
	}
	if(!CHeli::ScriptHeliOn)
		SetModelIsDeletable(MI_CHOPPER);

	if (FindPlayerPed()->m_pWanted->AreMiamiViceRequired()) {
		SetModelIsDeletable(MI_VICE1);
		SetModelIsDeletable(MI_VICE2);
		SetModelIsDeletable(MI_VICE3);
		SetModelIsDeletable(MI_VICE4);
		SetModelIsDeletable(MI_VICE5);
		SetModelIsDeletable(MI_VICE6);
		SetModelIsDeletable(MI_VICE7);
		SetModelIsDeletable(MI_VICE8);
		RequestModel(MI_VICECHEE, STREAMFLAGS_DONT_REMOVE);
		if(CPopulation::NumMiamiViceCops == 0)
			switch (CCarCtrl::MiamiViceCycle) {
			case 0:
				RequestModel(MI_VICE1, STREAMFLAGS_DONT_REMOVE);
				RequestModel(MI_VICE2, STREAMFLAGS_DONT_REMOVE);
				break;
			case 1:
				RequestModel(MI_VICE3, STREAMFLAGS_DONT_REMOVE);
				RequestModel(MI_VICE4, STREAMFLAGS_DONT_REMOVE);
				break;
			case 2:
				RequestModel(MI_VICE5, STREAMFLAGS_DONT_REMOVE);
				RequestModel(MI_VICE6, STREAMFLAGS_DONT_REMOVE);
				break;
			case 3:
				RequestModel(MI_VICE7, STREAMFLAGS_DONT_REMOVE);
				RequestModel(MI_VICE8, STREAMFLAGS_DONT_REMOVE);
				break;
			}
	}
	else {
		SetModelIsDeletable(MI_VICECHEE);
		SetModelIsDeletable(MI_VICE1);
		SetModelIsDeletable(MI_VICE2);
		SetModelIsDeletable(MI_VICE3);
		SetModelIsDeletable(MI_VICE4);
		SetModelIsDeletable(MI_VICE5);
		SetModelIsDeletable(MI_VICE6);
		SetModelIsDeletable(MI_VICE7);
		SetModelIsDeletable(MI_VICE8);
	}

	if(vehicleDelay.Due(true) && ms_numVehiclesLoaded <= desiredNumVehiclesLoaded){
		CZoneInfo zone;
		CVector coors = FindPlayerCoors();
		CTheZones::GetZoneInfoForTimeOfDay(&coors, &zone);
		int32 maxReq = -1;
		int32 mostRequestedRating = 0;
		for(i = 0; i < CCarCtrl::TOTAL_CUSTOM_CLASSES; i++){
			if(CCarCtrl::NumRequestsOfCarRating[i] > maxReq &&
				((i == 0 && zone.carThreshold[0] != 0) ||
#ifdef FIX_BUGS
				(i > 0 && i < CCarCtrl::NUM_CAR_CLASSES && zone.carThreshold[i] != zone.carThreshold[i-1]) ||
				(i == CCarCtrl::NUM_CAR_CLASSES && zone.boatThreshold[i - CCarCtrl::NUM_CAR_CLASSES] != 0) ||
				(i > CCarCtrl::NUM_CAR_CLASSES && i < CCarCtrl::TOTAL_CUSTOM_CLASSES && zone.boatThreshold[i - CCarCtrl::NUM_CAR_CLASSES] != zone.boatThreshold[i - CCarCtrl::NUM_CAR_CLASSES - 1]))) {
#else
				(i != 0 && zone.carThreshold[i] != zone.carThreshold[i-1]))) {
#endif
				maxReq = CCarCtrl::NumRequestsOfCarRating[i];
				mostRequestedRating = i;
			}
		}
		model = CCarCtrl::ChooseCarModelToLoad(mostRequestedRating);
		if(!HasModelLoaded(model)){
			RequestModel(model, STREAMFLAGS_DEPENDENCY);
			vehicleDelay.Start(350);
			STREAM_TRACE(StreamTrace::Mark("rotation", model, 1, 350));
		}
		CCarCtrl::NumRequestsOfCarRating[mostRequestedRating] = 0;
	}
}

void
CStreaming::StreamZoneModels(const CVector &pos)
{
	int i, j;
	uint16 gangsToLoad, gangCarsToLoad, bit;
	CZoneInfo info;

	CTheZones::GetZoneInfoForTimeOfDay(&pos, &info);

	if((uint32)info.pedGroup >= NUMPEDGROUPS){
		Error("Streaming: bad ped group %d\n", (int)info.pedGroup);
		return;
	}
	const int32 grpCount = Clamp(CPopulation::ms_pPedGroups[info.pedGroup].numModels, 0, (int32)NUMMODELSPERPEDGROUP);
	const int32 targetLoaded = Min(grpCount, grpCount > 16 ? (int32)MAXZONEPEDSLOADED : 8);
	auto pickUnloaded = [&]() -> int {
		if(!grpCount) return -1;
		for(int attempt = 0; attempt < grpCount; ++attempt){
			const int k = CGeneral::GetRandomNumberInRange(0, grpCount);
			if(!ms_bIsPedFromPedGroupLoaded[k]) return k;
		}
		for(int k = 0; k < grpCount; ++k)
			if(!ms_bIsPedFromPedGroupLoaded[k]) return k;
		return -1;
	};
	if(info.pedGroup != ms_currentPedGrp){

		// unload previous group
		if(ms_currentPedGrp != -1)
			for(i = 0; i < NUMMODELSPERPEDGROUP; i++){
				ms_bIsPedFromPedGroupLoaded[i] = false;
				if(CPopulation::ms_pPedGroups[ms_currentPedGrp].models[i] != -1){
					SetModelIsDeletable(CPopulation::ms_pPedGroups[ms_currentPedGrp].models[i]);
					SetModelTxdIsDeletable(CPopulation::ms_pPedGroups[ms_currentPedGrp].models[i]);
				}
			}

		ms_currentPedGrp = info.pedGroup;

		for(i = 0; i < targetLoaded; i++){
			j = pickUnloaded();
			if(j < 0) break;
			ms_bIsPedFromPedGroupLoaded[j] = true;
			if(CPopulation::ms_pPedGroups[ms_currentPedGrp].models[j] != -1)
				RequestModel(CPopulation::ms_pPedGroups[ms_currentPedGrp].models[j], STREAMFLAGS_DEPENDENCY);
		}
		ms_numPedsLoaded = i;
		pedDelay.Start(300);
		STREAM_TRACE(StreamTrace::Mark("zone_group", -1, ms_currentPedGrp, 300));
	}

	if(pedDelay.Due(false) && ms_currentPedGrp != -1){
		if(grpCount > targetLoaded || ms_numPedsLoaded < targetLoaded){
			// Switch a ped
			int oldMI = -1;
			// Find a ped to unload
			for(i = 0; i < grpCount; i++)
				if(ms_bIsPedFromPedGroupLoaded[i]){
					oldMI = CPopulation::ms_pPedGroups[ms_currentPedGrp].models[i];
					if(oldMI != -1 && CModelInfo::GetModelInfo(oldMI) && CModelInfo::GetModelInfo(oldMI)->GetNumRefs() == 0)
						break;
				}
			// And load a new one (only if an unloaded slot exists)
			int unloadedCount = 0;
			for(int k = 0; k < grpCount; k++)
				if(!ms_bIsPedFromPedGroupLoaded[k])
					unloadedCount++;
			if(unloadedCount > 0 && (i != grpCount || ms_numPedsLoaded < targetLoaded)){
				j = pickUnloaded();
				if(j < 0) return;
				const bool replacing = (ms_numPedsLoaded >= targetLoaded && i != grpCount);
				if(replacing)
					ms_bIsPedFromPedGroupLoaded[i] = false;
				ms_bIsPedFromPedGroupLoaded[j] = true;
				int newMI = CPopulation::ms_pPedGroups[ms_currentPedGrp].models[j];
				if(newMI != -1 && (!replacing || newMI != oldMI)){
					RequestModel(newMI, STREAMFLAGS_DEPENDENCY);
					debug("Request Ped %s\n", CModelInfo::GetModelInfo(newMI)->GetModelName());
					bool stillUsed = false;
					for(int k = 0; replacing && k < grpCount; ++k)
						if(ms_bIsPedFromPedGroupLoaded[k] && CPopulation::ms_pPedGroups[ms_currentPedGrp].models[k] == oldMI)
							stillUsed = true;
					if(replacing && oldMI != -1 && !stillUsed){
						SetModelIsDeletable(oldMI);
						SetModelTxdIsDeletable(oldMI);
						debug("Remove Ped %s\n", CModelInfo::GetModelInfo(oldMI)->GetModelName());
					}else if(!replacing)
						ms_numPedsLoaded++;
				}
				pedDelay.Start(300);
				STREAM_TRACE(StreamTrace::Mark("rotation", newMI, 0, 300));
			}
		}
	}

	RequestModel(MI_MALE01, STREAMFLAGS_DONT_REMOVE);
	RequestModel(MI_TAXI_D, STREAMFLAGS_DONT_REMOVE);

	gangsToLoad = 0;
	gangCarsToLoad = 0;
	if(info.gangPedThreshold[0] != info.copPedThreshold)
		gangsToLoad = 1;
	for(i = 1; i < NUM_GANGS; i++)
		if(info.gangPedThreshold[i] != info.gangPedThreshold[i-1])
			gangsToLoad |= 1<<i;
	if(info.gangThreshold[0] != info.copThreshold)
		gangCarsToLoad = 1;
	for(i = 1; i < NUM_GANGS; i++)
		if(info.gangThreshold[i] != info.gangThreshold[i-1])
			gangCarsToLoad |= 1<<i;

	if(gangsToLoad == ms_loadedGangs && gangCarsToLoad == ms_loadedGangCars)
		return;

	int gangModelsToload = gangsToLoad | gangCarsToLoad;

	if(gangsToLoad != ms_loadedGangs || gangCarsToLoad != ms_loadedGangCars){
		for(i = 0; i < NUM_GANGS; i++){
			bit = 1<<i;

			if(gangModelsToload & bit && (ms_loadedGangs & bit) == 0){
				RequestModel(CGangs::GetGangPedModel1(i), STREAMFLAGS_DEPENDENCY);
				RequestModel(CGangs::GetGangPedModel2(i), STREAMFLAGS_DEPENDENCY);
				PedConfig::StreamGangExtraModels(i, true);
				ms_loadedGangs |= bit;
			}else if((gangModelsToload & bit) == 0 && ms_loadedGangs & bit){
				SetModelIsDeletable(CGangs::GetGangPedModel1(i));
				SetModelIsDeletable(CGangs::GetGangPedModel2(i));
				SetModelTxdIsDeletable(CGangs::GetGangPedModel1(i));
				SetModelTxdIsDeletable(CGangs::GetGangPedModel2(i));
				PedConfig::StreamGangExtraModels(i, false);
				ms_loadedGangs &= ~bit;
			}

			if(CGangs::GetGangVehicleModel(i) != -1){
				if((gangCarsToLoad & bit) && (ms_loadedGangCars & bit) == 0){
					RequestModel(CGangs::GetGangVehicleModel(i), STREAMFLAGS_DEPENDENCY);
				}else if((gangCarsToLoad & bit) == 0 && ms_loadedGangCars & bit){
					SetModelIsDeletable(CGangs::GetGangVehicleModel(i));
					SetModelTxdIsDeletable(CGangs::GetGangVehicleModel(i));
				}
			}
		}
		ms_loadedGangCars = gangCarsToLoad;
	}
}

void
CStreaming::RemoveCurrentZonesModels(void)
{
	int i;

	if (ms_currentPedGrp != -1)
		for (i = 0; i < NUMMODELSPERPEDGROUP; i++) {
			ms_bIsPedFromPedGroupLoaded[i] = false;
			if (CPopulation::ms_pPedGroups[ms_currentPedGrp].models[i] != -1) {
				SetModelIsDeletable(CPopulation::ms_pPedGroups[ms_currentPedGrp].models[i]);
				SetModelTxdIsDeletable(CPopulation::ms_pPedGroups[ms_currentPedGrp].models[i]);
			}
		}

	CStreaming::RequestModel(MI_MALE01, STREAMFLAGS_DONT_REMOVE);
	CStreaming::RequestModel(MI_TAXI_D, STREAMFLAGS_DONT_REMOVE);

	for (i = 0; i < NUM_GANGS; i++) {
		if (CGangs::GetGangPedModel1(i) != -1) {
			SetModelIsDeletable(CGangs::GetGangPedModel1(i));
			SetModelTxdIsDeletable(CGangs::GetGangPedModel1(i));
		}
		if (CGangs::GetGangPedModel2(i) != -1) {
			SetModelIsDeletable(CGangs::GetGangPedModel2(i));
			SetModelTxdIsDeletable(CGangs::GetGangPedModel2(i));
		}
		PedConfig::StreamGangExtraModels(i, false);
		if (CGangs::GetGangVehicleModel(i) != -1) {
			SetModelIsDeletable(CGangs::GetGangVehicleModel(i));
			SetModelTxdIsDeletable(CGangs::GetGangVehicleModel(i));
		}
	}

	ms_currentPedGrp = -1;
	ms_loadedGangs = 0;
	ms_loadedGangCars = 0;
}

#ifdef STREAM_TRACE_ENABLED
static void
TraceIslandResource(const char *label, int id)
{
	int kind = 0, txd = -1, anim = -1;
	if(id < STREAM_OFFSET_TXD){
		auto *mi = CModelInfo::GetModelInfo(id);
		if(mi){
			kind = mi->GetModelType() == MITYPE_PED ? 1 : mi->GetModelType() == MITYPE_VEHICLE ? 2 : 0;
			int slot = mi->GetTxdSlot();
			int block = mi->GetAnimFileIndex();
			if(slot >= 0 && slot < TXDSTORESIZE)
				txd = STREAM_OFFSET_TXD + slot;
			if(block >= 0 && block < NUMANIMBLOCKS)
				anim = STREAM_OFFSET_ANIM + block;
		}else
			kind = -1;
	}
	StreamTrace::Mark(label, id, CStreaming::ms_aInfoForModel[id].m_flags, kind, txd, anim);
}

static void
TraceIslandQueue()
{
	if(!StreamTrace::Recording())
		return;
	StreamTrace::Span snapshot("snapshot");
	for(auto *si = CStreaming::ms_startRequestedList.m_next; si != &CStreaming::ms_endRequestedList; si = si->m_next){
		TraceIslandResource("queued", int(si - CStreaming::ms_aInfoForModel));
		++snapshot.x;
	}
	for(int ch = 0; ch < 2; ++ch)
		for(int id : CStreaming::ms_channel[ch].streamIds)
			if(id >= 0 && id < NUMSTREAMINFO){
				TraceIslandResource(ch ? "slot_1" : "slot_0", id);
				++snapshot.y;
			}
}
#endif

// Only renderer prefetches outside the fade band can wait. A single shared
// dictionary user without positive distance evidence keeps the group synchronous.
static bool
DeferIslandTail()
{
	using S = CStreaming;
	if(S::ms_numPriorityRequests || S::ms_numModelsRequested > 64 ||
	   S::ms_channelError != -1 || S::ms_bLoadingBigModel ||
	   S::ms_channel[0].state != CHANNELSTATE_IDLE || S::ms_channel[1].state != CHANNELSTATE_IDLE)
		return false;
	for(auto *si = S::ms_startRequestedList.m_next; si != &S::ms_endRequestedList; si = si->m_next)
		if(IsIslandTail(si - S::ms_aInfoForModel))
			return false;

	// A two-stage TXD and two non-adjacent parents take five pump calls
	// to submit, even without I/O stalls. Never extend queue retention to fit.
	const uint32 frameMs = CTimer::GetGameFrameMs();
	float margin = Max(12.0f, 8.0f * cameraStep);
	if(!frameMs || 5 * frameMs > IslandTailMs || !(cameraStep >= 0.0f && margin < STREAM_DISTANCE))
		return false;
	struct Group { int txd, parents[2], count; uint32 sectors; float lead; };
	Group best[2] = {};
	for(auto *tx = S::ms_endRequestedList.m_prev; tx != &S::ms_startRequestedList; tx = tx->m_prev){
		const int txd = int(tx - S::ms_aInfoForModel);
		if(txd < STREAM_OFFSET_TXD || txd >= STREAM_OFFSET_COL || requestKind[txd] != ViewOnly ||
		   tx->m_flags || !tx->m_size || tx->m_size > uint32(S::ms_streamingBufferSize))
			continue;
		Group group = {txd, {-1, -1}, 0, tx->m_size, STREAM_DISTANCE};
		for(auto *si = S::ms_startRequestedList.m_next; si != &S::ms_endRequestedList; si = si->m_next){
			const int id = int(si - S::ms_aInfoForModel);
			if(id >= STREAM_OFFSET_TXD)
				continue;
			auto *mi = CModelInfo::GetModelInfo(id);
			if(!mi)
				return false;
			if(mi->GetTxdSlot() != txd - STREAM_OFFSET_TXD)
				continue;
			const ModelView &v = views[id];
			if(group.count == 2 || requestKind[id] != ViewOnly || si->m_flags || !si->m_size ||
			   si->m_size > uint32(S::ms_streamingBufferSize) || mi->GetModelType() != MITYPE_SIMPLE ||
			   ((CSimpleModelInfo*)mi)->m_isBigBuilding || mi->GetAnimFileIndex() != -1 ||
			   !v.valid || CTimer::GetFrameCounter() - v.frame != 1 || !(v.distance > 150.0f && v.lead > margin)){
				group.count = 0;
				break;
			}
			group.lead = Min(group.lead, v.lead);
			group.parents[group.count++] = id;
		}
		if(!group.count)
			continue;
		if(group.sectors > best[0].sectors){
			best[1] = best[0];
			best[0] = group;
		}else if(group.sectors > best[1].sectors)
			best[1] = group;
	}
	if(!best[0].count)
		return false;
	if(best[1].count){
		// With both dictionaries, the last parent can be submitted on
		// pump eight and converted on pump ten. Fall back to one group.
		const float bothMargin = Max(12.0f, 10.0f * cameraStep);
		if(8 * frameMs <= IslandTailMs && Min(best[0].lead, best[1].lead) > bothMargin)
			margin = bothMargin;
		else
			best[1].count = 0;
	}
	tailStart = CTimer::GetTimeInMilliseconds();
	for(const Group &group : best){
		if(!group.count)
			break;
		requestKind[group.txd] = IslandTail;
		STREAM_TRACE(StreamTrace::Mark("island_tail", group.txd, group.count, group.parents[0], group.parents[1],
		                               int(margin * 10)));
		for(int i = 0; i < group.count; ++i){
			const int id = group.parents[i];
			requestKind[id] = IslandTail;
			STREAM_TRACE(StreamTrace::Mark("tail_parent", id, group.txd, int(views[id].distance * 10),
			                               int(views[id].lead * 10), int(margin * 10)));
		}
	}
	return true;
}

void
CStreaming::LoadBigBuildingsWhenNeeded(void)
{
	// Very much like CCollision::Update and CCollision::LoadCollisionWhenINeedIt
	if(CCutsceneMgr::IsCutsceneProcessing())
		return;

	if(CTheZones::m_CurrLevel == LEVEL_GENERIC || 
	   CTheZones::m_CurrLevel == CGame::currLevel)
		return;

	STREAM_TRACE(StreamTrace::Source from(StreamTrace::Island));
	STREAM_TRACE(StreamTrace::Span island("island", -1, CGame::currLevel, CTheZones::m_CurrLevel,
	                                     ms_numModelsRequested, ms_numPriorityRequests));
#ifdef NO_ISLAND_LOADING
	STREAM_TRACE(StreamTrace::Mark("tier", -1, FrontEndMenuManager.m_PrefsIslandLoading));
#else
	STREAM_TRACE(StreamTrace::Mark("tier", -1, 0));
#endif
	STREAM_TRACE(TraceIslandQueue());
	const bool highCrossing = Performance::IslandPrefetch && HighFreeRoam() &&
	                         ((CGame::currLevel == LEVEL_BEACH && CTheZones::m_CurrLevel == LEVEL_MAINLAND) ||
	                          (CGame::currLevel == LEVEL_MAINLAND && CTheZones::m_CurrLevel == LEVEL_BEACH));
	CTimer::Suspend();
	CGame::currLevel = CTheZones::m_CurrLevel;
	ISLAND_LOADING_IS(LOW)
	{
		DMAudio.SetEffectsFadeVol(0);
		CPad::StopPadsShaking();
		CCollision::LoadCollisionScreen(CGame::currLevel);
		DMAudio.Service();

		RemoveUnusedBigBuildings(CGame::currLevel);
		RemoveUnusedBuildings(CGame::currLevel);
		RemoveUnusedModelsInLoadedList();
		STREAM_TIME("tidy", CGame::TidyUpMemory(true, true));
	}
	STREAM_TIME("replay_clear", CReplay::EmptyReplayBuffer());
	if(CGame::currLevel != LEVEL_GENERIC)
		STREAM_TIME("splash", LoadSplash(GetLevelSplashScreen(CGame::currLevel)));

	ISLAND_LOADING_IS(LOW)
		CStreaming::RequestBigBuildings(CGame::currLevel, TheCamera.GetPosition());
#ifdef NO_ISLAND_LOADING
	else if(FrontEndMenuManager.m_PrefsIslandLoading == CMenuManager::ISLAND_LOADING_MEDIUM) {
		RemoveIslandsNotUsed(CGame::currLevel);
		CStreaming::RequestIslands(CGame::currLevel);
	}
#endif

	CStreaming::LoadAllRequestedModels(false, highCrossing);

	STREAM_TIME("tidy", CGame::TidyUpMemory(true, true));
	CTimer::Resume();

	ISLAND_LOADING_IS(LOW)
		DMAudio.SetEffectsFadeVol(127);
}


// Find starting offset of the cdimage we next want to read
// Not useful at all on PC...
int32
CStreaming::GetCdImageOffset(int32 lastPosn)
{
	int offset, off;
	int i, img;
	int dist, mindist;

	img = -1;
	mindist = INT32_MAX;
	offset = ms_imageOffsets[ms_lastImageRead];
	if(lastPosn <= offset || lastPosn > offset + ms_imageSize){
		// last read position is not in last image
		for(i = 0; i < NUMCDIMAGES; i++){
			off = ms_imageOffsets[i];
			if(off == -1) continue;
			if((uint32)lastPosn > (uint32)off)
				// after start of image, get distance from end
				// negative if before end!
				dist = lastPosn - (off + ms_imageSize);
			else
				// before image, get offset to start
				// this will never be negative
				dist = off - lastPosn;
			if(dist < mindist){
				img = i;
				mindist = dist;
			}
		}
		assert(img >= 0);
		offset = ms_imageOffsets[img];
		ms_lastImageRead = img;
	}
	return offset;
}

inline bool
ModelNotLoaded(int32 modelId)
{
	CStreamingInfo *si = &CStreaming::ms_aInfoForModel[modelId];
	return si->m_loadState != STREAMSTATE_LOADED && si->m_loadState != STREAMSTATE_READING;
}

inline bool TxdNotLoaded(int32 txdId) { return ModelNotLoaded(txdId + STREAM_OFFSET_TXD); }
inline bool AnimNotLoaded(int32 animId) { return animId != -1 && ModelNotLoaded(animId + STREAM_OFFSET_ANIM); }

// A synchronous flush may finish channel 0 before a dictionary on channel 1.
// Do not submit a deferred parent until its dictionary is fully converted.
static bool
IslandTxdInFlight(int32 id, int32 slot)
{
	if(!IsIslandTail(id))
		return false;
	const auto state = CStreaming::ms_aInfoForModel[STREAM_OFFSET_TXD + slot].m_loadState;
	return state == STREAMSTATE_READING || state == STREAMSTATE_STARTED;
}

// Find stream id of next requested file in cdimage
int32
CStreaming::GetNextFileOnCd(int32 lastPosn, bool priority, bool islandPass)
{
	STREAM_TRACE(StreamTrace::Source from(StreamTrace::QueueScan));
	STREAM_TRACE(StreamTrace::Span scan("select", -1, 0, -1, priority, ms_numModelsRequested));
	CStreamingInfo *si, *next;
	int streamId;
	uint32 posn, size;
	int streamIdFirst, streamIdNext;
	uint32 posnFirst, posnNext;
	bool waitingPriority = false;

	streamIdFirst = -1;
	streamIdNext = -1;
	posnFirst = UINT32_MAX;
	posnNext = UINT32_MAX;

	for(si = ms_startRequestedList.m_next; si != &ms_endRequestedList; si = next){
		STREAM_TRACE(++scan.x);
		next = si->m_next;
		streamId = si - ms_aInfoForModel;
		if(islandPass && requestKind[streamId] == IslandTail && !si->m_flags)
			continue;

		// only priority requests if there are any
		if(priority && ms_numPriorityRequests != 0 && !si->IsPriority())
			continue;

		// request Txds or anims if necessary
		if(streamId < STREAM_OFFSET_TXD){
			int txdId = CModelInfo::GetModelInfo(streamId)->GetTxdSlot();
			if(IslandTxdInFlight(streamId, txdId)){
				waitingPriority |= si->IsPriority();
				continue;
			}
			if(TxdNotLoaded(txdId)){
				ReRequestTxd(txdId);
				continue;
			}
			int animId = CModelInfo::GetModelInfo(streamId)->GetAnimFileIndex();
			if(AnimNotLoaded(animId)){
				ReRequestAnim(animId);
				continue;
			}
		}else if(streamId >= STREAM_OFFSET_ANIM && CCutsceneMgr::IsCutsceneProcessing())
			continue;

		if(ms_aInfoForModel[streamId].GetCdPosnAndSize(posn, size)){
			if(posn < posnFirst){
				// find first requested file in image
				streamIdFirst = streamId;
				posnFirst = posn;
			}
			if(posn < posnNext && posn >= (uint32)lastPosn){
				// find first requested file after last read position
				streamIdNext = streamId;
				posnNext = posn;
			}
		}else{
			// empty file
			DecrementRef(streamId);
			si->RemoveFromList();
			si->m_loadState = STREAMSTATE_LOADED;
			STREAM_TRACE(StreamTrace::Mark("empty", streamId));
		}
	}

	// wrap around
	if(streamIdNext == -1)
		streamIdNext = streamIdFirst;

	if(streamIdNext == -1 && ms_numPriorityRequests != 0 && !waitingPriority){
		// try non-priority files
		ms_numPriorityRequests = 0;
		streamIdNext = GetNextFileOnCd(lastPosn, false, islandPass);
	}

	STREAM_TRACE(scan.Bind(streamIdNext));
	STREAM_TRACE(scan.y = streamIdNext);
	return streamIdNext;
}

/*
 * Streaming buffer size is half of the largest file.
 * Files larger than the buffer size can only be loaded by channel 0,
 * which then uses both buffers, while channel 1 is idle.
 * ms_bLoadingBigModel is set to true to indicate this state.
 */

// Make channel read from disc
void
CStreaming::RequestModelStream(int32 ch)
{
	int lastPosn, imgOffset, streamId;
	int totalSize;
	uint32 posn, size, nextPosn;
	int i;
	int haveBigFile, havePed;

	lastPosn = CdStreamGetLastPosn();
	imgOffset = GetCdImageOffset(lastPosn);
	streamId = GetNextFileOnCd(lastPosn - imgOffset, true);

	// remove Txds and Anims that aren't requested anymore
	while(streamId != -1){
		if(ms_aInfoForModel[streamId].m_flags & STREAMFLAGS_KEEP_IN_MEMORY)
			break;
		if(streamId >= STREAM_OFFSET_TXD && streamId < STREAM_OFFSET_COL){
			if(IsTxdUsedByRequestedModels(streamId - STREAM_OFFSET_TXD))
				break;
		}else if(streamId >= STREAM_OFFSET_ANIM){
			assert(streamId < NUMSTREAMINFO);
			if(AreAnimsUsedByRequestedModels(streamId - STREAM_OFFSET_ANIM))
				break;
		}else
			break;
		STREAM_TRACE(StreamTrace::Source unused(StreamTrace::Unused));
		RemoveModel(streamId);
		// so try next file
		ms_aInfoForModel[streamId].GetCdPosnAndSize(posn, size);
		streamId = GetNextFileOnCd(posn + size, true);
	}

	if(streamId == -1)
		return;

	if(!ms_aInfoForModel[streamId].GetCdPosnAndSize(posn, size))
		return;
	if(size > (uint32)ms_streamingBufferSize){
		// Can only load big models on channel 0, and 1 has to be idle
		if(ch == 1 || ms_channel[1].state != CHANNELSTATE_IDLE)
			return;
		ms_bLoadingBigModel = true;
	}

	// Load up to 4 adjacent files
	haveBigFile = 0;
	havePed = 0;
	totalSize = 0;
	for(i = 0; i < 4; i++){
		// no more files we can read
		if(streamId == -1 || ms_aInfoForModel[streamId].m_loadState != STREAMSTATE_INQUEUE)
			break;

		// DIR neighbours may have been relocated. A single read cannot skip
		// sectors or cross images (the upper byte selects the image).
		if(!ms_aInfoForModel[streamId].GetCdPosnAndSize(nextPosn, size) ||
		   nextPosn != posn + totalSize || (nextPosn >> 24) != (posn >> 24))
			break;

		// also stop at non-priority files
		if(ms_numPriorityRequests != 0 && !ms_aInfoForModel[streamId].IsPriority())
			break;

		// Can't load certain combinations of files together
		if(streamId < STREAM_OFFSET_TXD){
			const int slot = CModelInfo::GetModelInfo(streamId)->GetTxdSlot();
			if (havePed && CModelInfo::GetModelInfo(streamId)->GetModelType() == MITYPE_PED ||
			    haveBigFile && CModelInfo::GetModelInfo(streamId)->GetModelType() == MITYPE_VEHICLE ||
			    TxdNotLoaded(slot) || IslandTxdInFlight(streamId, slot) ||
			    AnimNotLoaded(CModelInfo::GetModelInfo(streamId)->GetAnimFileIndex()))
				break;
		}else{
			if(haveBigFile && size > 200)
				break;
		}

		// Now add the file
		ms_channel[ch].streamIds[i] = streamId;
		ms_channel[ch].offsets[i] = totalSize;
		totalSize += size;

		// To big for buffer, remove again
		if(totalSize > ms_streamingBufferSize && i > 0){
			totalSize -= size;
			break;
		}
		if(streamId < STREAM_OFFSET_TXD){
			if (CModelInfo::GetModelInfo(streamId)->GetModelType() == MITYPE_PED)
				havePed = 1;
			if (CModelInfo::GetModelInfo(streamId)->GetModelType() == MITYPE_VEHICLE)
				haveBigFile = 1;
		}else{
			if(size > 200)
				haveBigFile = 1;
		}
		ms_aInfoForModel[streamId].m_loadState = STREAMSTATE_READING;
		ms_aInfoForModel[streamId].RemoveFromList();
		DecrementRef(streamId);

		streamId = ms_aInfoForModel[streamId].m_nextID;
	}

	// clear remaining slots
	for(; i < 4; i++)
		ms_channel[ch].streamIds[i] = -1;
	if(!totalSize){
		ms_bLoadingBigModel = false;
		return;
	}
	// Now read the data
	assert(!(ms_bLoadingBigModel && ch == 1));	// this would clobber the buffer
	STREAM_TRACE(StreamTrace::Source from(StreamTrace::AsyncRead));
	const bool submitted = CdStreamRead(ch, ms_pStreamingBuffer[ch], imgOffset+posn, totalSize) == STREAM_SUCCESS;
	STREAM_TRACE(if(!submitted) StreamTrace::Mark("reject", -1, ch, totalSize, StreamTrace::AsyncRead));
	ms_channel[ch].state = submitted ? CHANNELSTATE_READING : CHANNELSTATE_ERROR;
	if(!submitted)
		ms_channelError = ch;
	ms_channel[ch].field24 = 0;
	ms_channel[ch].size = totalSize;
	ms_channel[ch].position = imgOffset+posn;
	ms_channel[ch].numTries = 0;
}

// Load data previously read from disc
bool
CStreaming::ProcessLoadingChannel(int32 ch)
{
	STREAM_TRACE(StreamTrace::Span process("channel", -1, ch, ms_channel[ch].state));
	int status;
	int i, id, cdsize;

	status = CdStreamGetStatus(ch);
	STREAM_TRACE(process.z = status);
	if(status != STREAM_NONE){
		// busy
		if(status != STREAM_READING && status != STREAM_WAITING){
			ms_channelError = ch;
			ms_channel[ch].state = CHANNELSTATE_ERROR;
			ms_channel[ch].status = status;
		}
		return false;
	}

	if(ms_channel[ch].state == CHANNELSTATE_STARTED){
		ms_channel[ch].state = CHANNELSTATE_IDLE;
		FinishLoadingLargeFile(&ms_pStreamingBuffer[ch][ms_channel[ch].offsets[0]*CDSTREAM_SECTOR_SIZE],
			ms_channel[ch].streamIds[0]);
		ms_channel[ch].streamIds[0] = -1;
	}else{
		ms_channel[ch].state = CHANNELSTATE_IDLE;
		for(i = 0; i < 4; i++){
			id = ms_channel[ch].streamIds[i];
			if(id == -1)
				continue;

			cdsize = ms_aInfoForModel[id].GetCdSize();
			if(id < STREAM_OFFSET_TXD && CModelInfo::GetModelInfo(id)->GetModelType() == MITYPE_VEHICLE &&
			   ms_numVehiclesLoaded >= desiredNumVehiclesLoaded &&
			   !RemoveLoadedVehicle() &&
			   (CanRemoveModel(id) || GetAvailableVehicleSlot() == -1)){
				// can't load vehicle
				RemoveModel(id);
				if(!CanRemoveModel(id))
					ReRequestModel(id);
				else if(CTxdStore::GetNumRefs(CModelInfo::GetModelInfo(id)->GetTxdSlot()) == 0)
					RemoveTxd(CModelInfo::GetModelInfo(id)->GetTxdSlot());
			}else{
				MakeSpaceFor(cdsize * CDSTREAM_SECTOR_SIZE);
				ConvertBufferToObject(&ms_pStreamingBuffer[ch][ms_channel[ch].offsets[i]*CDSTREAM_SECTOR_SIZE],
					id);
				if(ms_aInfoForModel[id].m_loadState == STREAMSTATE_STARTED){
					// queue for second part
					ms_channel[ch].state = CHANNELSTATE_STARTED;
					ms_channel[ch].offsets[0] = ms_channel[ch].offsets[i];
					ms_channel[ch].streamIds[0] = id;
					if(i != 0)
						ms_channel[ch].streamIds[i] = -1;
				}else
					ms_channel[ch].streamIds[i] = -1;
			}
		}
	}

	if(ms_bLoadingBigModel && ms_channel[ch].state != CHANNELSTATE_STARTED){
		ms_bLoadingBigModel = false;
		// reset channel 1 after loading a big model
		for(i = 0; i < 4; i++)
			ms_channel[1].streamIds[i] = -1;
		ms_channel[1].state = CHANNELSTATE_IDLE;
	}

	return true;
}

static char streamReadError[256];

static bool
ReadStreamSectors(int ch, uint32 pos, uint32 size, int attempts)
{
	CStreamingChannel &channel = CStreaming::ms_channel[ch];
	const uint32 capacity = (ch == 0 ? 2u : 1u) * CStreaming::ms_streamingBufferSize;
	const bool inRange = size <= capacity && CdStreamInRange(pos, size);
	int tries = 0;
	while(inRange && tries < attempts){
		++tries;
		STREAM_TRACE(StreamTrace::Source from(attempts == 2 ? StreamTrace::RetryRead :
		                                     tries == 1 ? StreamTrace::SyncRead : StreamTrace::RetrySync));
		const int submitted = CdStreamRead(ch, CStreaming::ms_pStreamingBuffer[ch], pos, size);
		STREAM_TRACE(if(submitted != STREAM_SUCCESS) StreamTrace::Mark("reject", -1, ch, size, tries));
		const int result = CdStreamSync(ch);
		if(submitted == STREAM_SUCCESS && result == STREAM_NONE)
			return true;
	}

	STREAM_TRACE(StreamTrace::Source failure(StreamTrace::ReadFailure));
	STREAM_TRACE(StreamTrace::Mark("read_failure", -1, ch, size, tries, inRange));
	const int image = _GET_INDEX(pos);
	const int id = channel.streamIds[0];
	snprintf(streamReadError, sizeof(streamReadError), "%s: %s, id %d (%s), sector %u + %u, attempts %d",
	         inRange ? "Short read or I/O error" : "Out of range",
	         image < CdStreamGetNumImages() ? CdStreamGetImageName(image) : "invalid IMG", id,
	         id >= 0 ? GetObjectName(id) : "cancelled request", _GET_OFFSET(pos), size, tries);
	Error("Streaming: %s\n", streamReadError);
	CdStreamGetStatus(ch);
	for(int i = 0; i < 4; ++i){
		int streamId = channel.streamIds[i];
		if(streamId >= 0 && CStreaming::ms_aInfoForModel[streamId].m_loadState == STREAMSTATE_READING)
			CStreaming::RemoveModel(streamId);
		channel.streamIds[i] = channel.offsets[i] = -1;
	}
	channel.state = CHANNELSTATE_IDLE;
	CStreaming::ms_channelError = -1;
	CStreaming::ms_bLoadingBigModel = false;
	return false;
}

void
CStreaming::RetryLoadFile(int32 ch)
{
	// The asynchronous attempt already failed. Do not let a flush recycle its buffer.
	CdStreamSync(ch);
	if(!ReadStreamSectors(ch, ms_channel[ch].position, ms_channel[ch].size, 2))
		MapMode::FatalAssetError("Streaming failed", streamReadError);
	ms_channelError = -1;
	ms_channel[ch].state = CHANNELSTATE_READING;
	ProcessLoadingChannel(ch);
}

void
CStreaming::LoadRequestedModels(void)
{
	// We can't read with channel 1 while channel 0 is using its buffer
	if(ms_bLoadingBigModel)
		currentChannel = 0;

	// We have data, load
	if(ms_channel[currentChannel].state == CHANNELSTATE_READING ||
	   ms_channel[currentChannel].state == CHANNELSTATE_STARTED)
		ProcessLoadingChannel(currentChannel);

	if(ms_channelError == -1){
		// Channel is idle, read more data
		if(ms_channel[currentChannel].state == CHANNELSTATE_IDLE)
			RequestModelStream(currentChannel);
		// Switch channel
		if(ms_channel[currentChannel].state != CHANNELSTATE_STARTED)
			currentChannel = 1 - currentChannel;
	}
}


// Let's load models in 4 threads; when one of them becomes idle, process the file, and fill thread with another file. Unfortunately processing models are still single-threaded.
// Currently only supported on POSIX streamer.
// WIP - some files are loaded swapped (CdStreamPosix problem?)
#if 0 //def ONE_THREAD_PER_CHANNEL
void
CStreaming::LoadAllRequestedModels(bool priority)
{
	static bool bInsideLoadAll = false;
	int imgOffset, streamId, status;
	int i;
	uint32 posn, size;

	if(bInsideLoadAll)
		return;
	bInsideLoadAll = true;

	FlushChannels();
	imgOffset = GetCdImageOffset(CdStreamGetLastPosn());

	int streamIds[ARRAY_SIZE(ms_pStreamingBuffer)];
	int streamSizes[ARRAY_SIZE(ms_pStreamingBuffer)];
	int streamPoses[ARRAY_SIZE(ms_pStreamingBuffer)];
	int readOrder[4] = {-1}; // Channel IDs ordered by read time
	int readI = 0;
	int processI = 0;
	bool first = true;

	// All those "first" checks are because of variables aren't initialized in first pass.

	while (true) {
		for (int i=0; i<ARRAY_SIZE(ms_pStreamingBuffer); i++) {

			// Channel has file to load
			if (!first && streamIds[i] != -1) {
				continue;
			}

			if(ms_endRequestedList.m_prev != &ms_startRequestedList){
				streamId = GetNextFileOnCd(0, priority);
				if(streamId == -1){
					streamIds[i] = -1;
					break;
				}

				if (ms_aInfoForModel[streamId].GetCdPosnAndSize(posn, size)) {
					streamIds[i] = -1;

					// Big file, needs 2 buffer
					if (size > (uint32)ms_streamingBufferSize) {
						if (i + 1 == ARRAY_SIZE(ms_pStreamingBuffer))
							break;
						else if (!first && streamIds[i+1] != -1)
							continue;

					} else {
						// Buffer of current channel is part of a "big file", pass
						if (i != 0 && streamIds[i-1] != -1 && streamSizes[i-1] > (uint32)ms_streamingBufferSize)
							continue;
					}
					ms_aInfoForModel[streamId].RemoveFromList();
					DecrementRef(streamId);

					streamIds[i] = streamId;
					streamSizes[i] = size;
					streamPoses[i] = posn;

					if (!first)
						assert(readOrder[readI] == -1);

					//printf("read: order %d, ch %d, id %d, size %d\n", readI, i, streamId, size);

					CdStreamRead(i, ms_pStreamingBuffer[i], imgOffset+posn, size);
					readOrder[readI] = i;
					if (first && readI+1 != ARRAY_SIZE(readOrder))
						readOrder[readI+1] = -1;

					readI = (readI + 1) % ARRAY_SIZE(readOrder);
				} else {
					ms_aInfoForModel[streamId].RemoveFromList();
					DecrementRef(streamId);

					ms_aInfoForModel[streamId].m_loadState = STREAMSTATE_LOADED;
					streamIds[i] = -1;
				}
			} else {
				streamIds[i] = -1;
				break;
			}
		}

		first = false;
		int nextChannel = readOrder[processI];

		// Now start processing
		if (nextChannel == -1 || streamIds[nextChannel] == -1)
			break;

		//printf("process: order %d, ch %d, id %d\n", processI, nextChannel, streamIds[nextChannel]);

		// Try again on error
		while (CdStreamSync(nextChannel) != STREAM_NONE) {
			CdStreamRead(nextChannel, ms_pStreamingBuffer[nextChannel], imgOffset+streamPoses[nextChannel], streamSizes[nextChannel]);
		}
		ms_aInfoForModel[streamIds[nextChannel]].m_loadState = STREAMSTATE_READING;

		MakeSpaceFor(streamSizes[nextChannel] * CDSTREAM_SECTOR_SIZE);
		ConvertBufferToObject(ms_pStreamingBuffer[nextChannel], streamIds[nextChannel]);
		if(ms_aInfoForModel[streamIds[nextChannel]].m_loadState == STREAMSTATE_STARTED)
			FinishLoadingLargeFile(ms_pStreamingBuffer[nextChannel], streamIds[nextChannel]);

		if(streamIds[nextChannel] < STREAM_OFFSET_TXD){
			CSimpleModelInfo *mi = (CSimpleModelInfo*)CModelInfo::GetModelInfo(streamIds[nextChannel]);
			if(mi->IsSimple())
				mi->m_alpha = 255;
		}
		streamIds[nextChannel] = -1;
		readOrder[processI] = -1;
		processI = (processI + 1) % ARRAY_SIZE(readOrder);
	}

	ms_bLoadingBigModel = false;
	for(i = 0; i < 4; i++){
		ms_channel[1].streamIds[i] = -1;
		ms_channel[1].offsets[i] = -1;
	}
	ms_channel[1].state = CHANNELSTATE_IDLE;
	bInsideLoadAll = false;
}
#else
static bool bInsideLoadAll;

void
CStreaming::LoadAllRequestedModels(bool priority, bool highCrossing)
{
	// Legacy callers immediately dereference required assets.
	if(!bInsideLoadAll && !TryLoadAllRequestedModels(priority, highCrossing))
		MapMode::FatalAssetError("Streaming failed", streamReadError);
}

bool
CStreaming::TryLoadAllRequestedModels(bool priority, bool highCrossing)
{
	STREAM_TRACE(StreamTrace::Span sync("load_all", -1, priority, ms_numModelsRequested, ms_numPriorityRequests));
	int imgOffset, streamId;
	int i;
	uint32 posn, size;

	int numRequests = 4*ms_numModelsRequested;

	if(bInsideLoadAll){
		Error("Streaming: cannot start another synchronous load during conversion\n");
		return false;
	}
	bInsideLoadAll = true;

	if(priority)
		numRequests = ms_numPriorityRequests;

	FlushChannels();
	const bool islandPass = highCrossing && !priority && DeferIslandTail();
	imgOffset = GetCdImageOffset(CdStreamGetLastPosn());

	while(ms_endRequestedList.m_prev != &ms_startRequestedList && numRequests > 0){
		numRequests--;
		streamId = GetNextFileOnCd(0, priority, islandPass);
		if(streamId == -1)
			break;

		ms_aInfoForModel[streamId].RemoveFromList();
		ms_channel[0].streamIds[0] = streamId;
		DecrementRef(streamId);

		if(ms_aInfoForModel[streamId].GetCdPosnAndSize(posn, size)){
			ms_aInfoForModel[streamId].m_loadState = STREAMSTATE_READING;
			if(!ReadStreamSectors(0, imgOffset+posn, size, 3)){
				bInsideLoadAll = false;
				return false;
			}

			MakeSpaceFor(size * CDSTREAM_SECTOR_SIZE);
			ConvertBufferToObject(ms_pStreamingBuffer[0], streamId);
			if(ms_aInfoForModel[streamId].m_loadState == STREAMSTATE_STARTED)
				FinishLoadingLargeFile(ms_pStreamingBuffer[0], streamId);

			if(streamId < STREAM_OFFSET_TXD){
				CSimpleModelInfo *mi = (CSimpleModelInfo*)CModelInfo::GetModelInfo(streamId);
				if(mi->IsSimple())
					mi->m_alpha = 255;
			}
		}else{
			// empty
			ms_aInfoForModel[streamId].m_loadState = STREAMSTATE_LOADED;
			STREAM_TRACE(StreamTrace::Mark("empty", streamId));
		}
		ms_channel[0].streamIds[0] = -1;
	}

	ms_bLoadingBigModel = false;
	for(i = 0; i < 4; i++){
		ms_channel[1].streamIds[i] = -1;
		ms_channel[1].offsets[i] = -1;
	}
	ms_channel[1].state = CHANNELSTATE_IDLE;
	bInsideLoadAll = false;
	STREAM_TRACE(sync.w = 1);
	return true;
}
#endif

void
CStreaming::FlushChannels(void)
{
	STREAM_TRACE(StreamTrace::Span flush("flush", -1, ms_channel[0].state, ms_channel[1].state));
	if(ms_channel[1].state == CHANNELSTATE_STARTED)
		ProcessLoadingChannel(1);

	if(ms_channel[0].state == CHANNELSTATE_READING){
		CdStreamSync(0);
		ProcessLoadingChannel(0);
	}
	if(ms_channel[0].state == CHANNELSTATE_ERROR)
		RetryLoadFile(0);
	if(ms_channel[0].state == CHANNELSTATE_STARTED)
		ProcessLoadingChannel(0);

	if(ms_channel[1].state == CHANNELSTATE_READING){
		CdStreamSync(1);
		ProcessLoadingChannel(1);
	}
	if(ms_channel[1].state == CHANNELSTATE_ERROR)
		RetryLoadFile(1);
	if(ms_channel[1].state == CHANNELSTATE_STARTED)
		ProcessLoadingChannel(1);
}

void
CStreaming::FlushRequestList(void)
{
	STREAM_TRACE(StreamTrace::Source from(StreamTrace::Purge));
	CStreamingInfo *si, *next;

	for(si = ms_startRequestedList.m_next; si != &ms_endRequestedList; si = next){
		next = si->m_next;
		RemoveModel(si - ms_aInfoForModel);
	}
	// FlushChannels converts outstanding reads, so their data must not be cancelled mid-read.
	FlushChannels();
}


void
CStreaming::ImGonnaUseStreamingMemory(void)
{
	PUSH_MEMID(MEMID_STREAM);
}

void
CStreaming::IHaveUsedStreamingMemory(void)
{
	POP_MEMID();
	UpdateMemoryUsed();
}

void
CStreaming::UpdateMemoryUsed(void)
{
#ifdef USE_CUSTOM_ALLOCATOR
	ms_memoryUsed =
		gMainHeap.GetMemoryUsed(MEMID_STREAM) +
		gMainHeap.GetMemoryUsed(MEMID_STREAM_MODELS) +
		gMainHeap.GetMemoryUsed(MEMID_STREAM_TEXUTRES) +
		gMainHeap.GetMemoryUsed(MEMID_STREAM_COLLISION) +
		gMainHeap.GetMemoryUsed(MEMID_STREAM_ANIMATION);
#endif
}

#ifdef EXTENDED_RENDER_DISTANCE
#define STREAM_DIST 240.0f
#else
#define STREAM_DIST 80.0f
#endif

void
CStreaming::AddModelsToRequestList(const CVector &pos, int32 flags)
{
	STREAM_TRACE(StreamTrace::Source from(StreamTrace::Sector));
	STREAM_TRACE(StreamTrace::Span sectors("sectors"));
	float xmin, xmax, ymin, ymax;
	int ixmin, ixmax, iymin, iymax;
	int ix, iy;
	int dx, dy, d;
	CSector *sect;

	xmin = pos.x - STREAM_DIST;
	ymin = pos.y - STREAM_DIST;
	xmax = pos.x + STREAM_DIST;
	ymax = pos.y + STREAM_DIST;

	ixmin = CWorld::GetSectorIndexX(xmin);
	if(ixmin < 0) ixmin = 0;
	ixmax = CWorld::GetSectorIndexX(xmax);
	if(ixmax >= NUMSECTORS_X) ixmax = NUMSECTORS_X-1;
	iymin = CWorld::GetSectorIndexY(ymin);
	if(iymin < 0) iymin = 0;
	iymax = CWorld::GetSectorIndexY(ymax);
	if(iymax >= NUMSECTORS_Y) iymax = NUMSECTORS_Y-1;

	CWorld::AdvanceCurrentScanCode();

	for(iy = iymin; iy <= iymax; iy++){
		dy = iy - CWorld::GetSectorIndexY(pos.y);
		for(ix = ixmin; ix <= ixmax; ix++){

			if(CRenderer::m_loadingPriority && ms_numModelsRequested > 5)
				return;

			dx = ix - CWorld::GetSectorIndexX(pos.x);
			d = dx*dx + dy*dy;
			sect = CWorld::GetSector(ix, iy);
			if(d <= 0){
				ProcessEntitiesInSectorList(sect->m_lists[ENTITYLIST_BUILDINGS], flags);
				ProcessEntitiesInSectorList(sect->m_lists[ENTITYLIST_BUILDINGS_OVERLAP], flags);
				ProcessEntitiesInSectorList(sect->m_lists[ENTITYLIST_OBJECTS], flags);
				ProcessEntitiesInSectorList(sect->m_lists[ENTITYLIST_DUMMIES], flags);
			}else{
				ProcessEntitiesInSectorList(sect->m_lists[ENTITYLIST_BUILDINGS], pos.x, pos.y, xmin, ymin, xmax, ymax, flags);
				ProcessEntitiesInSectorList(sect->m_lists[ENTITYLIST_BUILDINGS_OVERLAP], pos.x, pos.y, xmin, ymin, xmax, ymax, flags);
				ProcessEntitiesInSectorList(sect->m_lists[ENTITYLIST_OBJECTS], pos.x, pos.y, xmin, ymin, xmax, ymax, flags);
				ProcessEntitiesInSectorList(sect->m_lists[ENTITYLIST_DUMMIES], pos.x, pos.y, xmin, ymin, xmax, ymax, flags);
			}
		}
	}
}

void
CStreaming::ProcessEntitiesInSectorList(CPtrList &list, float x, float y, float xmin, float ymin, float xmax, float ymax, int32 flags)
{
	CPtrNode *node;
	CEntity *e;
	float lodDistSq;
	CVector2D pos;

	for(node = list.first; node; node = node->next){
		e = (CEntity*)node->item;

		if(e->m_scanCode == CWorld::GetCurrentScanCode())
			continue;

		e->m_scanCode = CWorld::GetCurrentScanCode();
		if(!e->bStreamingDontDelete && IsAreaVisible(e->m_area) && !e->bDontStream && e->bIsVisible){
			CTimeModelInfo *mi = (CTimeModelInfo*)CModelInfo::GetModelInfo(e->GetModelIndex());
			if (mi->GetModelType() != MITYPE_TIME || CClock::GetIsTimeInRange(mi->GetTimeOn(), mi->GetTimeOff())) {
				lodDistSq = sq(mi->GetLargestLodDistance());
				lodDistSq = Min(lodDistSq, sq(STREAM_DIST));
				pos = CVector2D(e->GetPosition());
				if(xmin < pos.x && pos.x < xmax &&
				   ymin < pos.y && pos.y < ymax &&
				   (CVector2D(x, y) - pos).MagnitudeSqr() < lodDistSq)
					RequestModel(e->GetModelIndex(), flags);
			}
		}
	}
}

void
CStreaming::ProcessEntitiesInSectorList(CPtrList &list, int32 flags)
{
	CPtrNode *node;
	CEntity *e;

	for(node = list.first; node; node = node->next){
		e = (CEntity*)node->item;

		if(e->m_scanCode == CWorld::GetCurrentScanCode())
			continue;

		e->m_scanCode = CWorld::GetCurrentScanCode();
		if(!e->bStreamingDontDelete && IsAreaVisible(e->m_area) && !e->bDontStream && e->bIsVisible){
			CTimeModelInfo *mi = (CTimeModelInfo*)CModelInfo::GetModelInfo(e->GetModelIndex());
			if (mi->GetModelType() != MITYPE_TIME || CClock::GetIsTimeInRange(mi->GetTimeOn(), mi->GetTimeOff()))
				RequestModel(e->GetModelIndex(), flags);
		}
	}
}

void
CStreaming::DeleteFarAwayRwObjects(const CVector &pos)
{
	int posx, posy;
	int x, y;
	int r, i;
	CSector *sect;

	posx = CWorld::GetSectorIndexX(pos.x);
	posy = CWorld::GetSectorIndexY(pos.y);
#ifdef EXTENDED_AIRSPACE
	posx = Clamp(posx, 0, NUMSECTORS_X - 1);
	posy = Clamp(posy, 0, NUMSECTORS_Y - 1);
#endif

	// Move oldSectorX/Y to new sector and delete RW objects in its "wake" for every step:
	// O is the old sector, <- is the direction in which we move it,
	// X are the sectors we delete RW objects from (except we go up to maxWakeRadius)
	//            X
	//          X X
	//        X X X
	//        X X X
	// <- O   X X X
	//        X X X
	//        X X X
	//          X X
	//            X
#ifdef EXTENDED_RENDER_DISTANCE
	const int minWakeRadius = 6;
#else
	const int minWakeRadius = 2;
#endif
	const int maxWakeRadius = minWakeRadius + 8;

	while(posx != ms_oldSectorX){
		if(posx < ms_oldSectorX){
			for(r = minWakeRadius; r <= maxWakeRadius; r++){
				x = ms_oldSectorX + r;
				if(x < 0)
					continue;
				if(x >= NUMSECTORS_X)
					break;

				for(i = -r; i <= r; i++){
					y = ms_oldSectorY + i;
					if(y < 0)
						continue;
					if(y >= NUMSECTORS_Y)
						break;

					sect = CWorld::GetSector(x, y);
					DeleteRwObjectsInSectorList(sect->m_lists[ENTITYLIST_BUILDINGS]);
					DeleteRwObjectsInOverlapSectorList(sect->m_lists[ENTITYLIST_BUILDINGS_OVERLAP], ms_oldSectorX, ms_oldSectorY);
					DeleteRwObjectsInSectorList(sect->m_lists[ENTITYLIST_OBJECTS]);
					DeleteRwObjectsInSectorList(sect->m_lists[ENTITYLIST_DUMMIES]);
				}
			}
			ms_oldSectorX--;
		}else{
			for(r = minWakeRadius; r <= maxWakeRadius; r++){
				x = ms_oldSectorX - r;
				if(x < 0)
					break;
				if(x >= NUMSECTORS_X)
					continue;

				for(i = -r; i <= r; i++){
					y = ms_oldSectorY + i;
					if(y < 0)
						continue;
					if(y >= NUMSECTORS_Y)
						break;

					sect = CWorld::GetSector(x, y);
					DeleteRwObjectsInSectorList(sect->m_lists[ENTITYLIST_BUILDINGS]);
					DeleteRwObjectsInOverlapSectorList(sect->m_lists[ENTITYLIST_BUILDINGS_OVERLAP], ms_oldSectorX, ms_oldSectorY);
					DeleteRwObjectsInSectorList(sect->m_lists[ENTITYLIST_OBJECTS]);
					DeleteRwObjectsInSectorList(sect->m_lists[ENTITYLIST_DUMMIES]);
				}
			}
			ms_oldSectorX++;
		}
	}

	while(posy != ms_oldSectorY){
		if(posy < ms_oldSectorY){
			for(r = minWakeRadius; r <= maxWakeRadius; r++){
				y = ms_oldSectorY + r;
				if(y < 0)
					continue;
				if(y >= NUMSECTORS_Y)
					break;

				for(i = -r; i <= r; i++){
					x = ms_oldSectorX + i;
					if(x < 0)
						continue;
					if(x >= NUMSECTORS_X)
						break;

					sect = CWorld::GetSector(x, y);
					DeleteRwObjectsInSectorList(sect->m_lists[ENTITYLIST_BUILDINGS]);
					DeleteRwObjectsInOverlapSectorList(sect->m_lists[ENTITYLIST_BUILDINGS_OVERLAP], ms_oldSectorX, ms_oldSectorY);
					DeleteRwObjectsInSectorList(sect->m_lists[ENTITYLIST_OBJECTS]);
					DeleteRwObjectsInSectorList(sect->m_lists[ENTITYLIST_DUMMIES]);
				}
			}
			ms_oldSectorY--;
		}else{
			for(r = minWakeRadius; r <= maxWakeRadius; r++){
				y = ms_oldSectorY - r;
				if(y < 0)
					break;
				if(y >= NUMSECTORS_Y)
					continue;

				for(i = -r; i <= r; i++){
					x = ms_oldSectorX + i;
					if(x < 0)
						continue;
					if(x >= NUMSECTORS_X)
						break;

					sect = CWorld::GetSector(x, y);
					DeleteRwObjectsInSectorList(sect->m_lists[ENTITYLIST_BUILDINGS]);
					DeleteRwObjectsInOverlapSectorList(sect->m_lists[ENTITYLIST_BUILDINGS_OVERLAP], ms_oldSectorX, ms_oldSectorY);
					DeleteRwObjectsInSectorList(sect->m_lists[ENTITYLIST_OBJECTS]);
					DeleteRwObjectsInSectorList(sect->m_lists[ENTITYLIST_DUMMIES]);
				}
			}
			ms_oldSectorY++;
		}
	}
}

void
CStreaming::DeleteAllRwObjects(void)
{
	int x, y;
	CSector *sect;

	for(x = 0; x < NUMSECTORS_X; x++)
		for(y = 0; y < NUMSECTORS_Y; y++){
			sect = CWorld::GetSector(x, y);
			DeleteRwObjectsInSectorList(sect->m_lists[ENTITYLIST_BUILDINGS]);
			DeleteRwObjectsInSectorList(sect->m_lists[ENTITYLIST_BUILDINGS_OVERLAP]);
			DeleteRwObjectsInSectorList(sect->m_lists[ENTITYLIST_OBJECTS]);
			DeleteRwObjectsInSectorList(sect->m_lists[ENTITYLIST_OBJECTS_OVERLAP]);
			DeleteRwObjectsInSectorList(sect->m_lists[ENTITYLIST_DUMMIES]);
			DeleteRwObjectsInSectorList(sect->m_lists[ENTITYLIST_DUMMIES_OVERLAP]);
		}
}

void
CStreaming::DeleteRwObjectsAfterDeath(const CVector &pos)
{
	int ix, iy;
	int x, y;
	CSector *sect;

	ix = CWorld::GetSectorIndexX(pos.x);
	iy = CWorld::GetSectorIndexY(pos.y);

	for(x = 0; x < NUMSECTORS_X; x++)
		for(y = 0; y < NUMSECTORS_Y; y++)
			if(Abs(ix - x) > 3.0f &&
			   Abs(iy - y) > 3.0f){
				sect = CWorld::GetSector(x, y);
				DeleteRwObjectsInSectorList(sect->m_lists[ENTITYLIST_BUILDINGS]);
				DeleteRwObjectsInSectorList(sect->m_lists[ENTITYLIST_BUILDINGS_OVERLAP]);
				DeleteRwObjectsInSectorList(sect->m_lists[ENTITYLIST_OBJECTS]);
				DeleteRwObjectsInSectorList(sect->m_lists[ENTITYLIST_OBJECTS_OVERLAP]);
				DeleteRwObjectsInSectorList(sect->m_lists[ENTITYLIST_DUMMIES]);
				DeleteRwObjectsInSectorList(sect->m_lists[ENTITYLIST_DUMMIES_OVERLAP]);
			}
}

void
CStreaming::DeleteRwObjectsBehindCamera(size_t mem)
{
	STREAM_TRACE(StreamTrace::Source from(StreamTrace::Reclaim));
	int ix, iy;
	int x, y;
	int xmin, xmax, ymin, ymax;
	int inc;
	CSector *sect;

	if(ms_memoryUsed < mem)
		return;

	ix = CWorld::GetSectorIndexX(TheCamera.GetPosition().x);
	iy = CWorld::GetSectorIndexY(TheCamera.GetPosition().y);
#ifdef EXTENDED_AIRSPACE
	if(ix < 0 || ix >= NUMSECTORS_X || iy < 0 || iy >= NUMSECTORS_Y){
		while(RemoveLoadedZoneModel())
			if(ms_memoryUsed < mem)
				return;
		while(ms_memoryUsed >= mem && RemoveLeastUsedModel(0));
		return;
	}
#endif

	if(Abs(TheCamera.GetForward().x) > Abs(TheCamera.GetForward().y)){
		// looking west/east

		ymin = Max(iy - 10, 0);
		ymax = Min(iy + 10, NUMSECTORS_Y - 1);
		assert(ymin <= ymax);

		// Delete a block of sectors that we know is behind the camera
		if(TheCamera.GetForward().x > 0.0f){
			// looking east
			xmax = Max(ix - 2, 0);
			xmin = Max(ix - 10, 0);
			inc = 1;
		}else{
			// looking west
			xmax = Min(ix + 2, NUMSECTORS_X - 1);
			xmin = Min(ix + 10, NUMSECTORS_X - 1);
			inc = -1;
		}
		for(y = ymin; y <= ymax; y++){
			for(x = xmin; x != xmax; x += inc){
				sect = CWorld::GetSector(x, y);
				if(DeleteRwObjectsBehindCameraInSectorList(sect->m_lists[ENTITYLIST_BUILDINGS], mem) ||
				   DeleteRwObjectsBehindCameraInSectorList(sect->m_lists[ENTITYLIST_DUMMIES], mem) ||
				   DeleteRwObjectsBehindCameraInSectorList(sect->m_lists[ENTITYLIST_OBJECTS], mem))
					return;
			}
		}

		
		while(RemoveLoadedZoneModel())
			if(ms_memoryUsed < mem)
				return;

		// Now a block that intersects with the camera's frustum
		if(TheCamera.GetForward().x > 0.0f){
			// looking east
			xmax = Max(ix + 10, 0);
			xmin = Max(ix - 2, 0);
			inc = 1;
		}else{
			// looking west
			xmax = Min(ix - 10, NUMSECTORS_X - 1);
			xmin = Min(ix + 2, NUMSECTORS_X - 1);
			inc = -1;
		}
		for(y = ymin; y <= ymax; y++){
			for(x = xmin; x != xmax; x += inc){
				sect = CWorld::GetSector(x, y);
				if(DeleteRwObjectsNotInFrustumInSectorList(sect->m_lists[ENTITYLIST_BUILDINGS], mem) ||
				   DeleteRwObjectsNotInFrustumInSectorList(sect->m_lists[ENTITYLIST_DUMMIES], mem) ||
				   DeleteRwObjectsNotInFrustumInSectorList(sect->m_lists[ENTITYLIST_OBJECTS], mem))
					return;
			}
		}

		// As last resort, delete objects from the last step more aggressively
		for(y = ymin; y <= ymax; y++){
			for(x = xmax; x != xmin; x -= inc){
				sect = CWorld::GetSector(x, y);
				if(DeleteRwObjectsBehindCameraInSectorList(sect->m_lists[ENTITYLIST_BUILDINGS], mem) ||
				   DeleteRwObjectsBehindCameraInSectorList(sect->m_lists[ENTITYLIST_DUMMIES], mem) ||
				   DeleteRwObjectsBehindCameraInSectorList(sect->m_lists[ENTITYLIST_OBJECTS], mem))
					return;
			}
		}
	}else{
		// looking north/south

		xmin = Max(ix - 10, 0);
		xmax = Min(ix + 10, NUMSECTORS_X - 1);
		assert(xmin <= xmax);

		// Delete a block of sectors that we know is behind the camera
		if(TheCamera.GetForward().y > 0.0f){
			// looking north
			ymax = Max(iy - 2, 0);
			ymin = Max(iy - 10, 0);
			inc = 1;
		}else{
			// looking south
			ymax = Min(iy + 2, NUMSECTORS_Y - 1);
			ymin = Min(iy + 10, NUMSECTORS_Y - 1);
			inc = -1;
		}
		for(x = xmin; x <= xmax; x++){
			for(y = ymin; y != ymax; y += inc){
				sect = CWorld::GetSector(x, y);
				if(DeleteRwObjectsBehindCameraInSectorList(sect->m_lists[ENTITYLIST_BUILDINGS], mem) ||
				   DeleteRwObjectsBehindCameraInSectorList(sect->m_lists[ENTITYLIST_DUMMIES], mem) ||
				   DeleteRwObjectsBehindCameraInSectorList(sect->m_lists[ENTITYLIST_OBJECTS], mem))
					return;
			}
		}

		while(RemoveLoadedZoneModel())
			if(ms_memoryUsed < mem)
				return;

		// Now a block that intersects with the camera's frustum
		if(TheCamera.GetForward().y > 0.0f){
			// looking north
			ymax = Max(iy + 10, 0);
			ymin = Max(iy - 2, 0);
			inc = 1;
		}else{
			// looking south
			ymax = Min(iy - 10, NUMSECTORS_Y - 1);
			ymin = Min(iy + 2, NUMSECTORS_Y - 1);
			inc = -1;
		}
		for(x = xmin; x <= xmax; x++){
			for(y = ymin; y != ymax; y += inc){
				sect = CWorld::GetSector(x, y);
				if(DeleteRwObjectsNotInFrustumInSectorList(sect->m_lists[ENTITYLIST_BUILDINGS], mem) ||
				   DeleteRwObjectsNotInFrustumInSectorList(sect->m_lists[ENTITYLIST_DUMMIES], mem) ||
				   DeleteRwObjectsNotInFrustumInSectorList(sect->m_lists[ENTITYLIST_OBJECTS], mem))
					return;
			}
		}

// this is gone in mobile together with RemoveReferencedTxds
//		if(RemoveReferencedTxds(mem))
//			return;

		// As last resort, delete objects from the last step more aggressively
		for(x = xmin; x <= xmax; x++){
			for(y = ymax; y != ymin; y -= inc){
				sect = CWorld::GetSector(x, y);
				if(DeleteRwObjectsBehindCameraInSectorList(sect->m_lists[ENTITYLIST_BUILDINGS], mem) ||
				   DeleteRwObjectsBehindCameraInSectorList(sect->m_lists[ENTITYLIST_DUMMIES], mem) ||
				   DeleteRwObjectsBehindCameraInSectorList(sect->m_lists[ENTITYLIST_OBJECTS], mem))
					return;
			}
		}
	}

	while(ms_memoryUsed >= mem && RemoveLeastUsedModel(0));
}

void
CStreaming::DeleteRwObjectsInSectorList(CPtrList &list)
{
	CPtrNode *node;
	CEntity *e;

	for(node = list.first; node; node = node->next){
		e = (CEntity*)node->item;
		if(!e->bStreamingDontDelete && !e->bImBeingRendered)
			e->DeleteRwObject();
	}
}

void
CStreaming::DeleteRwObjectsInOverlapSectorList(CPtrList &list, int32 x, int32 y)
{
	CPtrNode *node;
	CEntity *e;

	for(node = list.first; node; node = node->next){
		e = (CEntity*)node->item;
		if(e->m_rwObject && !e->bStreamingDontDelete && !e->bImBeingRendered){
			// Now this is pretty weird...
			if(Abs(CWorld::GetSectorIndexX(e->GetPosition().x) - x) >= 1.6f)
//			{
				e->DeleteRwObject();
//				return;		// BUG?
//			}
			else	// FIX?
			if(Abs(CWorld::GetSectorIndexY(e->GetPosition().y) - y) >= 1.6f)
				e->DeleteRwObject();
		}
	}
}

bool
CStreaming::DeleteRwObjectsBehindCameraInSectorList(CPtrList &list, size_t mem)
{
	CPtrNode *node;
	CEntity *e;

	for(node = list.first; node; node = node->next){
		e = (CEntity*)node->item;
		if(!e->bStreamingDontDelete && !e->bImBeingRendered &&
		   e->m_rwObject && ms_aInfoForModel[e->GetModelIndex()].m_next &&
		   FindPlayerPed()->m_pCurSurface != e){
			e->DeleteRwObject();
			if (CModelInfo::GetModelInfo(e->GetModelIndex())->GetNumRefs() == 0) {
				RemoveModel(e->GetModelIndex());
				if(ms_memoryUsed < mem)
					return true;
			}
		}
	}
	return false;
}

bool
CStreaming::DeleteRwObjectsNotInFrustumInSectorList(CPtrList &list, size_t mem)
{
	CPtrNode *node;
	CEntity *e;

	for(node = list.first; node; node = node->next){
		e = (CEntity*)node->item;
		if(!e->bStreamingDontDelete && !e->bImBeingRendered &&
		   e->m_rwObject && (!e->IsVisible() || e->bOffscreen) && ms_aInfoForModel[e->GetModelIndex()].m_next){
			e->DeleteRwObject();
			if (CModelInfo::GetModelInfo(e->GetModelIndex())->GetNumRefs() == 0) {
				RemoveModel(e->GetModelIndex());
				if(ms_memoryUsed < mem)
					return true;
			}
		}
	}
	return false;
}

void
CStreaming::MakeSpaceFor(int32 size)
{
	STREAM_TRACE(StreamTrace::Source from(StreamTrace::Reclaim));
	STREAM_TRACE(StreamTrace::Span space("space", -1, size, int(ms_memoryUsed / 1024)));
#ifdef FIX_BUGS
	if(ms_memoryAvailable == 0)
		CalcStreamingMemoryAvailable();
#endif
	while(ms_memoryUsed >= ms_memoryAvailable - size)
		if(!RemoveLeastUsedModel(STREAMFLAGS_20)){
			DeleteRwObjectsBehindCamera(ms_memoryAvailable - size);
			return;
		}
}

void
CStreaming::LoadScene(const CVector &pos)
{
	STREAM_TRACE(StreamTrace::Source from(StreamTrace::SceneLoad));
	STREAM_TRACE(StreamTrace::Span load("load_scene"));
	CStreamingInfo *si, *prev;
	eLevelName level;

	level = CTheZones::GetLevelFromPosition(&pos);
	debug("Start load scene\n");
	for(si = ms_endRequestedList.m_prev; si != &ms_startRequestedList; si = prev){
		prev = si->m_prev;
		if((si->m_flags & (STREAMFLAGS_KEEP_IN_MEMORY|STREAMFLAGS_PRIORITY)) == 0)
			RemoveModel(si - ms_aInfoForModel);
	}
	CRenderer::m_loadingPriority = false;
	DeleteAllRwObjects();
	if(level == LEVEL_GENERIC)
		level = CGame::currLevel;
	CGame::currLevel = level;
	RemoveUnusedBigBuildings(level);
	RequestBigBuildings(level, pos);
	RequestBigBuildings(LEVEL_GENERIC, pos);
	RemoveIslandsNotUsed(level);
	LoadAllRequestedModels(false);
	InstanceBigBuildings(level, pos);
	InstanceBigBuildings(LEVEL_GENERIC, pos);
	AddModelsToRequestList(pos, STREAMFLAGS_20);
	CRadar::StreamRadarSections(pos);

	if (!CGame::IsInInterior()) {
		for (int i = 0; i < 5; i++) {
			CZoneInfo zone;
			CTheZones::GetZoneInfoForTimeOfDay(&pos, &zone);
			int32 model = CCarCtrl::ChooseCarModelToLoad(CCarCtrl::ChooseCarRating(&zone));
			CStreaming::RequestModel(model, STREAMFLAGS_DEPENDENCY);
		}
	}
	LoadAllRequestedModels(false);
	InstanceLoadedModels(pos);

	for(int i = 0; i < NUMSTREAMINFO; i++)
		ms_aInfoForModel[i].m_flags &= ~STREAMFLAGS_20;
	debug("End load scene\n");
}

void
CStreaming::LoadSceneCollision(const CVector &pos)
{
	CColStore::LoadCollision(pos);
	CStreaming::LoadAllRequestedModels(false);
}

void
CStreaming::MemoryCardSave(uint8 *buf, uint32 *size)
{
	int i;

	*size = NUM_DEFAULT_MODELS;
	for(i = 0; i < NUM_DEFAULT_MODELS; i++)
		if(ms_aInfoForModel[i].m_loadState == STREAMSTATE_LOADED)
			buf[i] = ms_aInfoForModel[i].m_flags;
		else
			buf[i] = 0xFF;
}

void 
CStreaming::MemoryCardLoad(uint8 *buf, uint32 size)
{
	uint32 i;

	if (size > NUM_DEFAULT_MODELS)
		size = NUM_DEFAULT_MODELS;
	for(i = 0; i < size; i++)
		if(ms_aInfoForModel[i].m_loadState == STREAMSTATE_LOADED)
			if(buf[i] != 0xFF)
				ms_aInfoForModel[i].m_flags = buf[i];
}

void
CStreaming::UpdateForAnimViewer(void)
{
	if (CStreaming::ms_channelError == -1) {
		CStreaming::AddModelsToRequestList(CVector(0.0f, 0.0f, 0.0f), 0);
		CStreaming::LoadRequestedModels();
		// original modifier was %d
		sprintf(gString, "Requested %d, memory size %zuK\n", CStreaming::ms_numModelsRequested, 2 * CStreaming::ms_memoryUsed);
	}
	else {
		CStreaming::RetryLoadFile(CStreaming::ms_channelError);
	}
}


void
CStreaming::PrintStreamingBufferState()
{
	char str[128];
	wchar wstr[128];
	uint32 offset, size;

	CTimer::Stop();
	int i = 0;
	while (i < NUMSTREAMINFO) {
		while (true) {
			int j = 0;
			DoRWStuffStartOfFrame(50, 50, 50, 0, 0, 0, 255);
			CPad::UpdatePads();
			CSprite2d::InitPerFrame();
			CFont::InitPerFrame();
			DefinedState();

			CRect unusedRect(0, 0, SCREEN_WIDTH, SCREEN_HEIGHT);
			CRGBA unusedColor(255, 255, 255, 255);
			CFont::SetFontStyle(FONT_BANK);
			CFont::SetBackgroundOff();
			CFont::SetWrapx(DEFAULT_SCREEN_WIDTH);
			CFont::SetScale(0.5f, 0.75f);
			CFont::SetCentreOff();
			CFont::SetCentreSize(DEFAULT_SCREEN_WIDTH);
			CFont::SetJustifyOff();
			CFont::SetColor(CRGBA(200, 200, 200, 200));
			CFont::SetBackGroundOnlyTextOff();
			int modelIndex = i;
			if (modelIndex < NUMSTREAMINFO) {
				int y = 24;
				for ( ; j < 34 && modelIndex < NUMSTREAMINFO; modelIndex++) {
					CStreamingInfo *streamingInfo = &ms_aInfoForModel[modelIndex];
					CBaseModelInfo *modelInfo = CModelInfo::GetModelInfo(modelIndex);
					if (streamingInfo->m_loadState != STREAMSTATE_LOADED || !streamingInfo->GetCdPosnAndSize(offset, size))
						continue;

					if (modelIndex >= STREAM_OFFSET_TXD)
						sprintf(str, "txd %s, refs %d, size %dK, flags 0x%x", CTxdStore::GetTxdName(modelIndex - STREAM_OFFSET_TXD),
						        CTxdStore::GetNumRefs(modelIndex - STREAM_OFFSET_TXD), 2 * size, streamingInfo->m_flags);
					else
						sprintf(str, "model %d,%s, refs%d, size%dK, flags%x", modelIndex, modelInfo->GetModelName(), modelInfo->GetNumRefs(), 2 * size,
						        streamingInfo->m_flags);
					AsciiToUnicode(str, wstr);
					CFont::PrintString(24.0f, y, wstr);
					y += 12;
					j++;
				}
			}

			if (CPad::GetPad(1)->GetCrossJustDown())
				i = modelIndex;

			if (!CPad::GetPad(1)->GetTriangleJustDown())
				break;

			i = 0;
			CFont::DrawFonts();
			DoRWStuffEndOfFrame();
		}
		CFont::DrawFonts();
		DoRWStuffEndOfFrame();
	}
	CTimer::Update();
}

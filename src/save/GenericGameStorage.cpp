#define WITHWINDOWS
#include "common.h"
#include "GameHooks.h"
#include "MapMode.h"
#include "crossplatform.h"
#include "main.h"

#include "DMAudio.h"
#include "AudioScriptObject.h"
#include "Camera.h"
#include "CarGen.h"
#include "Cranes.h"
#include "Clock.h"
#include "Date.h"
#include "FileMgr.h"
#include "Font.h"
#include "Frontend.h"
#include "GameLogic.h"
#include "Gangs.h"
#include "Garages.h"
#include "GenericGameStorage.h"
#include "ActivitySlot.h"
#include "ModelInfo.h"
#include "Pad.h"
#include "Particle.h"
#include "ParticleObject.h"
#include "PathFind.h"
#include "PCSave.h"
#include "Phones.h"
#include "Pickups.h"
#include "PlayerPed.h"
#include "ProjectileInfo.h"
#include "Pools.h"
#include "Radar.h"
#include "Restart.h"
#include "SaveBuf.h"
#include "Script.h"
#include "SetPieces.h"
#include "Stats.h"
#include "Streaming.h"
#include "Timer.h"
#include "TimeStep.h"
#include "Weather.h"
#include "World.h"
#include "Zones.h"
#include "Timecycle.h"
#include "Fluff.h"
#include "SaveExtRegistry.h"
#include <cmath>
#include <memory>
#include <new>
#include <vector>

#ifdef MISSION_REPLAY
int8 IsQuickSave;
const int PAUSE_SAVE_SLOT = SLOT_COUNT;
#endif

char DefaultPCSaveFileName[260];
char ValidSaveName[260];
char LoadFileName[256];
wchar SlotFileName[SLOT_COUNT][260];
wchar SlotSaveDate[SLOT_COUNT][70];
int CheckSum;
eLevelName m_LevelToLoad;
char SaveFileNameJustSaved[260];
int Slots[SLOT_COUNT];

bool b_FoundRecentSavedGameWantToLoad;
bool JustLoadedDontFadeInYet;
bool StillToFadeOut;
uint32 TimeStartedCountingForFade;
uint32 TimeToStayFadedBeforeFadeOut = 1750;

int32 RadioStationPosition[NUM_RADIOS];

void
InitRadioStationPositionList()
{
	for (int i = 0; i < NUM_RADIOS; i++)
		RadioStationPosition[i] = -1;
}

int32
GetSavedRadioStationPosition(int32 station)
{
	return RadioStationPosition[station];
}

void
PopulateRadioStationPositionList()
{
	for (int i = 0; i < NUM_RADIOS; i++)
		RadioStationPosition[i] = DMAudio.GetRadioPosition(i);
}

static bool s_bSaveLoadFailed;

void
SaveLoadFail(const char *what)
{
	if (!s_bSaveLoadFailed)
		debug("Loading the save failed: %s\n", what);
	s_bSaveLoadFailed = true;
}

bool
SaveLoadHasFailed(void)
{
	return s_bSaveLoadFailed;
}

void
SaveLoadClearFailure(void)
{
	s_bSaveLoadFailed = false;
}

bool
SaveIsVehicleModel(int32 id)
{
	if (id < 0 || id >= MODELINFOSIZE)
		return false;
	CBaseModelInfo *mi = CModelInfo::GetModelInfo(id);
	return mi != nil && mi->GetModelType() == MITYPE_VEHICLE;
}

#define ReadDataFromBufferPointer(buf, to) memcpy(&to, buf, sizeof(to)); buf += align4bytes(sizeof(to));
#define WriteDataToBufferPointer(buf, from) memcpy(buf, &from, sizeof(from)); buf += align4bytes(sizeof(from));

static std::vector<uint8> s_saveIoBuf;

static uint8 *
EnsureSaveIoBuffer(size_t minBytes)
{
	if (s_saveIoBuf.size() < minBytes)
		s_saveIoBuf.resize(minBytes);
	return s_saveIoBuf.data();
}

static const uint32 kSaveBlockBytes = 1024 * 1024;
#define SAVE_IO_BASE EnsureSaveIoBuffer(kSaveBlockBytes)

// The transport belongs to this call, never to a slot or to the current map.
class CGameStorage
{
public:
	static bool Save(int file, CSaveWriter *memory);
	static bool Load(CSaveReader *memory);
};

bool
GenericSave(int file)
{
	return CGameStorage::Save(file, nil);
}

bool
GenericLoad()
{
	return CGameStorage::Load(nil);
}

#define LoadSaveDataBlock()\
do {\
	if (!readBytes(&size, sizeof(size)))\
		return false;\
	size = align4bytes(size);\
	if (size < 4 || size > 16 * 1024 * 1024) {\
		closeInput();\
		return false;\
	}\
	outerBlockSize = size;\
	buf = EnsureSaveIoBuffer(size);\
	if (!readBytes(buf, size))\
		return false;\
} while (0)

#define ReadDataFromBlock(msg,load_func)\
do {\
	debug(msg);\
	ReadDataFromBufferPointer(buf, size);\
	if (outerBlockSize < 4 || size > outerBlockSize - 4 || (uint32)align4bytes(size) > outerBlockSize - 4) {\
		closeInput();\
		return false;\
	}\
	load_func(buf, size);\
	if (SaveLoadHasFailed()) {\
		if (!memory) PcSaveHelper.nErrorCode = SAVESTATUS_ERR_LOAD_READ;\
		closeInput();\
		return false;\
	}\
	size = align4bytes(size);\
	buf += size;\
} while (0)

#define WriteSaveDataBlock(save_func, msg)\
do {\
	uint8 *blockBase = SAVE_IO_BASE;\
	size = 0;\
	buf = blockBase;\
	reserved = 0;\
	MakeSpaceForSizeInBufferPointer(presize, buf, postsize);\
	save_func(buf, &size);\
	debug(msg"== %i \n", size);\
	if (align4bytes(size) > (int32)size)\
		memset(postsize + size, 0, (size_t)(align4bytes(size) - size));\
	CopySizeAndPreparePointer(presize, buf, postsize, reserved, size);\
	if (!writeBlock(blockBase, buf - blockBase))\
		return false;\
} while (0)

bool
CGameStorage::Save(int file, CSaveWriter *memory)
{
	if (!MapMode::HasFeature(MAPFEAT_ALLOW_SAVE))
		return false;

	auto writeBlock = [file, memory](uint8 *data, uint32 length) {
		if (!memory)
			return PcSaveHelper.PcClassSaveRoutine(file, data, length);
		if (length > kSaveBlockBytes)
			return false;
		memory->PutU32(length);
		memory->PutBytes(data, align4bytes(length));
		return memory->Ok();
	};

	uint8 *buf, *presize, *postsize;
	uint32 size;
	uint32 reserved;

	wchar *lastMissionPassed;
	wchar suffix[6];
	wchar saveName[24];
	SYSTEMTIME saveTime;
	CPad *currPad;

	if (!memory)
		CheckSum = 0;
	uint8 *block0Base = SAVE_IO_BASE;
	buf = block0Base;
	reserved = 0;

	// Save simple vars
	lastMissionPassed = TheText.Get(CStats::LastMissionPassedName[0] ? CStats::LastMissionPassedName : "ITBEG");
	AsciiToUnicode("...'", suffix);
	suffix[3] = L'\0';
#ifdef FIX_BUGS
	// fix buffer overflow
	int len = UnicodeStrlen(lastMissionPassed);
	if (len > ARRAY_SIZE(saveName)-1)
		len = ARRAY_SIZE(saveName)-1;
	memcpy(saveName, lastMissionPassed, sizeof(wchar) * len);
#else
	TextCopy(saveName, lastMissionPassed);
	int len = UnicodeStrlen(saveName);
#endif
	saveName[len] = '\0';
	if (len > ARRAY_SIZE(saveName)-2)
		TextCopy(&saveName[ARRAY_SIZE(saveName)-ARRAY_SIZE(suffix)], suffix);
	saveName[ARRAY_SIZE(saveName)-1] = '\0';
	WriteDataToBufferPointer(buf, saveName);
	GetLocalTime(&saveTime);
	WriteDataToBufferPointer(buf, saveTime);
	uint32 saveMagic = ACE_SAVE_MAGIC;
	WriteDataToBufferPointer(buf, saveMagic);
	WriteDataToBufferPointer(buf, CGame::currLevel);
	WriteDataToBufferPointer(buf, TheCamera.GetPosition().x);
	WriteDataToBufferPointer(buf, TheCamera.GetPosition().y);
	WriteDataToBufferPointer(buf, TheCamera.GetPosition().z);
	{
		uint8 qsFlag = 0;
#ifdef MISSION_REPLAY
		qsFlag = (uint8)IsQuickSave;
#endif
		uint32 verMeta = ((uint32)ACE_SAVE_VERSION & 0xFFFFu) | ((uint32)qsFlag << 24);
		WriteDataToBufferPointer(buf, verMeta);
	}
	WriteDataToBufferPointer(buf, CClock::ms_nMillisecondsPerGameMinute);
	WriteDataToBufferPointer(buf, CClock::ms_nLastClockTick);
	WriteDataToBufferPointer(buf, CClock::ms_nGameClockHours);
	WriteDataToBufferPointer(buf, CClock::ms_nGameClockMinutes);
	currPad = CPad::GetPad(0);
	WriteDataToBufferPointer(buf, currPad->Mode);
	CPlayerInfo::StopSlowMo(true);
	WriteDataToBufferPointer(buf, CTimer::m_snTimeInMilliseconds);
	WriteDataToBufferPointer(buf, CTimer::ms_fTimeScale);
	WriteDataToBufferPointer(buf, CTimer::ms_fTimeStep);
	WriteDataToBufferPointer(buf, CTimer::ms_fTimeStepNonClipped);
	WriteDataToBufferPointer(buf, CTimer::m_FrameCounter);
	WriteDataToBufferPointer(buf, CTimeStep::ms_fTimeStep);
	WriteDataToBufferPointer(buf, CTimeStep::ms_fFramesPerUpdate);
	WriteDataToBufferPointer(buf, CTimeStep::ms_fTimeScale);
	WriteDataToBufferPointer(buf, CWeather::OldWeatherType);
	WriteDataToBufferPointer(buf, CWeather::NewWeatherType);
	WriteDataToBufferPointer(buf, CWeather::ForcedWeatherType);
	WriteDataToBufferPointer(buf, CWeather::InterpolationValue);
	WriteDataToBufferPointer(buf, CWeather::WeatherTypeInList);
	WriteDataToBufferPointer(buf, TheCamera.CarZoomIndicator);
	WriteDataToBufferPointer(buf, TheCamera.PedZoomIndicator);
	WriteDataToBufferPointer(buf, CGame::currArea);
	WriteDataToBufferPointer(buf, CVehicle::bAllTaxisHaveNitro);
	WriteDataToBufferPointer(buf, CPad::bInvertLook4Pad);
	WriteDataToBufferPointer(buf, CTimeCycle::m_ExtraColour);
	WriteDataToBufferPointer(buf, CTimeCycle::m_bExtraColourOn);
	WriteDataToBufferPointer(buf, CTimeCycle::m_ExtraColourInter);
	PopulateRadioStationPositionList();
	WriteDataToBufferPointer(buf, RadioStationPosition);

	// Save scripts, block is nested within the same block as simple vars for some reason
	presize = buf;
	buf += 4;
	postsize = buf;
	CTheScripts::SaveAllScripts(buf, &size);
	debug("ScriptSize== %i \n", size);
	if (align4bytes(size) > (int32)size)
		memset(postsize + size, 0, (size_t)(align4bytes(size) - size));
	CopySizeAndPreparePointer(presize, buf, postsize, reserved, size);
	if (!writeBlock(block0Base, buf - block0Base))
		return false;

	// Save the rest
	WriteSaveDataBlock(CPools::SavePedPool, "PedPoolSize");
	WriteSaveDataBlock(CGarages::Save, "GaragesSize");
	WriteSaveDataBlock(CGameLogic::Save, "GameLogicSize");
	WriteSaveDataBlock(CPools::SaveVehiclePool, "VehPoolSize");
	WriteSaveDataBlock(CPools::SaveObjectPool, "ObjectPoolSize");
	WriteSaveDataBlock(ThePaths.Save, "ThePathsSize");
	WriteSaveDataBlock(CCranes::Save, "CranesSize");
	WriteSaveDataBlock(CPickups::Save, "PickUpsSize");
	WriteSaveDataBlock(gPhoneInfo.Save, "PhoneInfoSize");
	WriteSaveDataBlock(CRestart::SaveAllRestartPoints, "RestartPointsBufferSize");
	WriteSaveDataBlock(CRadar::SaveAllRadarBlips, "RadarBlipsBufferSize");
	WriteSaveDataBlock(CTheZones::SaveAllZones, "AllZonesBufferSize");
	WriteSaveDataBlock(CGangs::SaveAllGangData, "AllGangDataSize");
	WriteSaveDataBlock(CTheCarGenerators::SaveAllCarGenerators, "AllCarGeneratorsSize");
	WriteSaveDataBlock(CParticleObject::SaveParticle, "ParticlesSize");
	WriteSaveDataBlock(cAudioScriptObject::SaveAllAudioScriptObjects, "AllAudioScriptObjectsSize");
	WriteSaveDataBlock(CScriptPaths::Save, "ScriptPathsSize");
	WriteSaveDataBlock(CWorld::Players[CWorld::PlayerInFocus].SavePlayerInfo, "PlayerInfoSize");
	WriteSaveDataBlock(CStats::SaveStats, "StatsSize");
	WriteSaveDataBlock(CSetPieces::Save, "SetPiecesSize");
	WriteSaveDataBlock(CStreaming::MemoryCardSave, "StreamingSize");
	WriteSaveDataBlock(CPedType::Save, "PedTypeSize");

	// One block per entry of the chunk table in SaveExtChunks.cpp.
	for (uint32 chunkIdx = 0; chunkIdx < CSaveExtRegistry::GetCount(); chunkIdx++) {
		uint8 *blockBase = SAVE_IO_BASE;
		size = 0;
		buf = blockBase;
		reserved = 0;
		MakeSpaceForSizeInBufferPointer(presize, buf, postsize);
		if (!CSaveExtRegistry::WriteChunk(chunkIdx, buf, SAVE_EXT_BLOCK_CAPACITY, &size)) {
			if (!memory)
				PcSaveHelper.nErrorCode = SAVESTATUS_ERR_SAVE_WRITE;
			return false;
		}
		if (align4bytes(size) > (int32)size)
			memset(postsize + size, 0, (size_t)(align4bytes(size) - size));
		CopySizeAndPreparePointer(presize, buf, postsize, reserved, size);
		if (!writeBlock(blockBase, buf - blockBase))
			return false;
	}
	// Write zero-length end-of-blocks sentinel instead of fixed-size padding
	if (!writeBlock(SAVE_IO_BASE, 0))
		return false;
	if (memory)
		return memory->Ok(); // VCReturn includes its extra fields in the checksum.
	
	if (CFileMgr::Write(file, (const char *)&CheckSum, sizeof(CheckSum)) != sizeof(CheckSum)) {
		PcSaveHelper.nErrorCode = SAVESTATUS_ERR_SAVE_WRITE;
		return false;
	}

	CPad::FixPadsAfterSave();	
	return true;
}

bool
CGameStorage::Load(CSaveReader *memory)
{
	if (!MapMode::HasFeature(MAPFEAT_ALLOW_SAVE))
		return false;

	SaveLoadClearFailure();
	// Nothing of the session that is being replaced may carry over into the loaded one.
	CGameHooks::Reset();
	uint8 *buf;
	int32 file = 0;
	auto readBytes = [&](void *dst, uint32 bytes) {
		return memory ? memory->GetBytes(dst, bytes) : ReadDataFromFile(file, (uint8 *)dst, bytes);
	};
	auto closeInput = [&]() {
		return memory ? memory->Ok() && memory->Remaining() == 0 : CloseFile(file);
	};
	uint32 size;
	uint32 outerBlockSize = 0;
#ifdef MISSION_REPLAY
	int8 qs;
#endif

	CPad *currPad;

	// Load SimpleVars and Scripts
	if (!memory)
		CheckSum = 0;
	CDate dummy; // unused
	CPad::ResetCheats();
	if (!(memory ? memory->GetU32(size) : ReadInSizeofSaveFileBuffer(file, size)))
		return false;
	size = align4bytes(size);
	if (size < 0xEC || size > 16 * 1024 * 1024) {
		closeInput();
		return false;
	}
	uint8 *block0Start = EnsureSaveIoBuffer(size);
	uint8 *block0End = block0Start + size;
	buf = block0Start;
	if (!readBytes(buf, size))
		return false;
	buf += 0x40;
	{
		uint32 saveMagic = 0;
		ReadDataFromBufferPointer(buf, saveMagic);
		if (saveMagic != ACE_SAVE_MAGIC) {
			closeInput();
			return false;
		}
	}
	ReadDataFromBufferPointer(buf, CGame::currLevel);
	ReadDataFromBufferPointer(buf, TheCamera.GetMatrix().GetPosition().x);
	ReadDataFromBufferPointer(buf, TheCamera.GetMatrix().GetPosition().y);
	ReadDataFromBufferPointer(buf, TheCamera.GetMatrix().GetPosition().z);
	{
		uint32 verMeta = 0;
		ReadDataFromBufferPointer(buf, verMeta);
		uint16 saveVer = (uint16)(verMeta & 0xFFFFu);
		if (saveVer != ACE_SAVE_VERSION) {
			closeInput();
			return false;
		}
#ifdef MISSION_REPLAY
		qs = (int8)((verMeta >> 24) & 0xFFu);
#endif
	}
	ReadDataFromBufferPointer(buf, CClock::ms_nMillisecondsPerGameMinute);
	ReadDataFromBufferPointer(buf, CClock::ms_nLastClockTick);
	ReadDataFromBufferPointer(buf, CClock::ms_nGameClockHours);
	ReadDataFromBufferPointer(buf, CClock::ms_nGameClockMinutes);
	currPad = CPad::GetPad(0);
	ReadDataFromBufferPointer(buf, currPad->Mode);
	ReadDataFromBufferPointer(buf, CTimer::m_snTimeInMilliseconds);
	if (memory) {
		CTimer::SetPreviousTimeInMilliseconds(CTimer::GetTimeInMilliseconds());
		CTimer::SetTimeInMillisecondsNonClipped(CTimer::GetTimeInMilliseconds());
	}
	CPlayerInfo::ResetSlowMoState();
	ReadDataFromBufferPointer(buf, CTimer::ms_fTimeScale);
	ReadDataFromBufferPointer(buf, CTimer::ms_fTimeStep);
	ReadDataFromBufferPointer(buf, CTimer::ms_fTimeStepNonClipped);
	ReadDataFromBufferPointer(buf, CTimer::m_FrameCounter);
	ReadDataFromBufferPointer(buf, CTimeStep::ms_fTimeStep);
	ReadDataFromBufferPointer(buf, CTimeStep::ms_fFramesPerUpdate);
	ReadDataFromBufferPointer(buf, CTimeStep::ms_fTimeScale);
	ReadDataFromBufferPointer(buf, CWeather::OldWeatherType);
	ReadDataFromBufferPointer(buf, CWeather::NewWeatherType);
	ReadDataFromBufferPointer(buf, CWeather::ForcedWeatherType);
#ifdef SECUROM
	if (CTimer::m_FrameCounter > 72000){
		buf += align4bytes(4);
	}
#endif
	ReadDataFromBufferPointer(buf, CWeather::InterpolationValue);
	ReadDataFromBufferPointer(buf, CWeather::WeatherTypeInList);
	ReadDataFromBufferPointer(buf, TheCamera.CarZoomIndicator);
	ReadDataFromBufferPointer(buf, TheCamera.PedZoomIndicator);
	ReadDataFromBufferPointer(buf, CGame::currArea);
	ReadDataFromBufferPointer(buf, CVehicle::bAllTaxisHaveNitro);
#ifdef LOAD_INI_SETTINGS
	buf += align4bytes(sizeof(CPad::bInvertLook4Pad));
#else
	ReadDataFromBufferPointer(buf, CPad::bInvertLook4Pad);
#endif
	ReadDataFromBufferPointer(buf, CTimeCycle::m_ExtraColour);
	ReadDataFromBufferPointer(buf, CTimeCycle::m_bExtraColourOn);
	ReadDataFromBufferPointer(buf, CTimeCycle::m_ExtraColourInter);
	ReadDataFromBufferPointer(buf, RadioStationPosition);
#ifdef MISSION_REPLAY
	WaitForSave = 0;
	if (!memory && FrontEndMenuManager.m_nCurrSaveSlot == PAUSE_SAVE_SLOT && qs == 3)
		WaitForMissionActivate = CTimer::GetTimeInMilliseconds() + 2000;
#endif
	if (buf + sizeof(uint32) > block0End) {
		closeInput();
		return false;
	}
	{
		uint32 peekScriptSize = 0;
		memcpy(&peekScriptSize, buf, sizeof(peekScriptSize));
		uint32 alignedScriptSize = align4bytes(peekScriptSize);
		if (alignedScriptSize > (uint32)(block0End - (buf + sizeof(uint32)))) {
			closeInput();
			return false;
		}
	}
	outerBlockSize = (buf < block0End) ? (uint32)(block0End - buf) : 0;
	auto readScripts = [memory](uint8 *data, uint32 length) {
		// The fresh VC world already has the exact, checked SCM image. Do not reopen it.
		CTheScripts::LoadAllScripts(data, length, memory == nil);
	};
	ReadDataFromBlock("Loading Scripts \n", readScripts);

	// Load the rest
	LoadSaveDataBlock();
	bool pedPoolLoaded = false;
	auto readPedPool = [&](uint8 *data, uint32 length) {
		pedPoolLoaded = CPools::LoadPedPool(data, length);
	};
	ReadDataFromBlock("Loading PedPool \n", readPedPool);
	if (!pedPoolLoaded) {
		closeInput();
		return false;
	}
	LoadSaveDataBlock();
	ReadDataFromBlock("Loading Garages \n", CGarages::Load);
	LoadSaveDataBlock();
	ReadDataFromBlock("Loading GameLogic \n", CGameLogic::Load);
	LoadSaveDataBlock();
	ReadDataFromBlock("Loading Vehicles \n", CPools::LoadVehiclePool);
	LoadSaveDataBlock();
	CProjectileInfo::RemoveAllProjectiles();
	CObject::DeleteAllTempObjects();
	ReadDataFromBlock("Loading Objects \n", CPools::LoadObjectPool);
	LoadSaveDataBlock();
	ReadDataFromBlock("Loading Paths \n", ThePaths.Load);
	LoadSaveDataBlock();
	ReadDataFromBlock("Loading Cranes \n", CCranes::Load);
	LoadSaveDataBlock();
	ReadDataFromBlock("Loading Pickups \n", CPickups::Load);
	LoadSaveDataBlock();
	ReadDataFromBlock("Loading Phoneinfo \n", gPhoneInfo.Load);
	LoadSaveDataBlock();
	ReadDataFromBlock("Loading Restart \n", CRestart::LoadAllRestartPoints);
	LoadSaveDataBlock();
	ReadDataFromBlock("Loading Radar Blips \n", CRadar::LoadAllRadarBlips);
	LoadSaveDataBlock();
	ReadDataFromBlock("Loading Zones \n", CTheZones::LoadAllZones);
	LoadSaveDataBlock();
	ReadDataFromBlock("Loading Gang Data \n", CGangs::LoadAllGangData);
	LoadSaveDataBlock();
	ReadDataFromBlock("Loading Car Generators \n", CTheCarGenerators::LoadAllCarGenerators);
	CParticle::ReloadConfig();
	LoadSaveDataBlock();
	debug("Loading Particles \n");
	ReadDataFromBufferPointer(buf, size);
	if (outerBlockSize < 4 || size > outerBlockSize - 4 || (uint32)align4bytes(size) > outerBlockSize - 4 ||
	    !CParticleObject::LoadParticle(buf, size)) {
		closeInput();
		return false;
	}
	size = align4bytes(size);
	buf += size;
	LoadSaveDataBlock();
	ReadDataFromBlock("Loading AudioScript Objects \n", cAudioScriptObject::LoadAllAudioScriptObjects);
	LoadSaveDataBlock();
	ReadDataFromBlock("Loading ScriptPaths \n", CScriptPaths::Load);
	LoadSaveDataBlock();
	ReadDataFromBlock("Loading Player Info \n", CWorld::Players[CWorld::PlayerInFocus].LoadPlayerInfo);
	LoadSaveDataBlock();
	ReadDataFromBlock("Loading Stats \n", CStats::LoadStats);
	LoadSaveDataBlock();
	ReadDataFromBlock("Loading Set Pieces \n", CSetPieces::Load);
	LoadSaveDataBlock();
	ReadDataFromBlock("Loading Streaming Stuff \n", CStreaming::MemoryCardLoad);
	LoadSaveDataBlock();
	ReadDataFromBlock("Loading PedType Stuff \n", CPedType::Load);
	bool bLoadedTerminator = false;
	CSaveExtRegistry::BeginLoad();
	for (int32 extIdx = 0; extIdx <= SAVE_EXT_MAX_BLOCKS; extIdx++) {
		uint32 extSize = 0;
		if (!readBytes(&extSize, sizeof(extSize)))
			return false;
		if (extSize == 0) {
			bLoadedTerminator = true;
			break;
		}
		if (extSize < sizeof(uint32) || extSize > 16 * 1024 * 1024) {
			if (!memory)
				PcSaveHelper.nErrorCode = SAVESTATUS_ERR_LOAD_READ;
			closeInput();
			return false;
		}
		uint32 alignedExt = align4bytes(extSize);
		uint8 *extBuf = EnsureSaveIoBuffer(alignedExt);
		if (!readBytes(extBuf, alignedExt))
			return false;
		uint32 payloadLen = 0;
		memcpy(&payloadLen, extBuf, sizeof(payloadLen));
		if (payloadLen > extSize - sizeof(uint32) ||
			!CSaveExtRegistry::ReadChunk(extBuf + sizeof(uint32), payloadLen)) {
			if (!memory)
				PcSaveHelper.nErrorCode = SAVESTATUS_ERR_LOAD_READ;
			closeInput();
			return false;
		}
	}
	if (!bLoadedTerminator) {
		if (!memory)
			PcSaveHelper.nErrorCode = SAVESTATUS_ERR_LOAD_READ;
		closeInput();
		return false;
	}

	DMAudio.SetMusicMasterVolume(FrontEndMenuManager.m_PrefsMusicVolume);
	DMAudio.SetEffectsMasterVolume(FrontEndMenuManager.m_PrefsSfxVolume);
	if (!closeInput()) {
		if (!memory)
			PcSaveHelper.nErrorCode = SAVESTATUS_ERR_LOAD_CLOSE;
		return false;
	}

	if (!CSaveExtRegistry::EndLoad(memory != nil))
		return false;
	CGameHooks::AfterLoad();
	if (!memory)
		DoGameSpecificStuffAfterSucessLoad();
	debug("Game successfully loaded \n");
	return true;
}

bool
ReadInSizeofSaveFileBuffer(int32 &file, uint32 &size)
{
	file = CFileMgr::OpenFile(LoadFileName, "rb");
	if (file == 0) {
		PcSaveHelper.nErrorCode = SAVESTATUS_ERR_LOAD_OPEN;
		return false;
	}
	CFileMgr::Read(file, (char*)&size, sizeof(size));
	if (CFileMgr::GetErrorReadWrite(file)) {
		PcSaveHelper.nErrorCode = SAVESTATUS_ERR_LOAD_READ;
		if (!CloseFile(file))
			PcSaveHelper.nErrorCode = SAVESTATUS_ERR_LOAD_CLOSE;
		return false;
	}
	return true;
}

bool
ReadDataFromFile(int32 file, uint8 *buf, uint32 size)
{
	if (file == 0) {
		PcSaveHelper.nErrorCode = SAVESTATUS_ERR_LOAD_OPEN;
		return false;
	}
	size_t read_size = CFileMgr::Read(file, (char*)buf, size);
	if (CFileMgr::GetErrorReadWrite(file) || read_size != size) {
		PcSaveHelper.nErrorCode = SAVESTATUS_ERR_LOAD_READ;
		if (!CloseFile(file))
			PcSaveHelper.nErrorCode = SAVESTATUS_ERR_LOAD_CLOSE;
		return false;
	}
	return true;
}

bool
CloseFile(int32 file)
{
	return CFileMgr::CloseFile(file) == 0;
}

void
DoGameSpecificStuffAfterSucessLoad()
{
	CCollision::SortOutCollisionAfterLoad();
	CStreaming::LoadSceneCollision(TheCamera.GetPosition());
	CStreaming::LoadScene(TheCamera.GetPosition());
	CGame::TidyUpMemory(true, false);
	StillToFadeOut = true;
	JustLoadedDontFadeInYet = true;
	TheCamera.Fade(0.0f, FADE_OUT);
	CTheScripts::Process();
}

bool
CheckSlotDataValid(int32 slot)
{
	if (!MapMode::HasFeature(MAPFEAT_ALLOW_SAVE)) {
		PcSaveHelper.nErrorCode = SAVESTATUS_ERR_DATA_INVALID;
		return false;
	}

	PcSaveHelper.nErrorCode = SAVESTATUS_SUCCESSFUL;
	if (CheckDataNotCorrupt(slot, LoadFileName)) {
		CStreaming::DeleteAllRwObjects();
		return true;
	}

	PcSaveHelper.nErrorCode = SAVESTATUS_ERR_DATA_INVALID;
	return false;
}

void
MakeSpaceForSizeInBufferPointer(uint8 *&presize, uint8 *&buf, uint8 *&postsize)
{
	presize = buf;
	buf += sizeof(uint32);
	postsize = buf;
}

void
CopySizeAndPreparePointer(uint8 *&buf, uint8 *&postbuf, uint8 *&postbuf2, uint32 &unused, uint32 &size)
{
	memcpy(buf, &size, sizeof(size));
	size = align4bytes(size);
	postbuf2 += size;
	postbuf = postbuf2;
}

void
DoGameSpecificStuffBeforeSave()
{
	CGameLogic::PassTime(360);
	CPlayerPed *ped = FindPlayerPed();
	ped->m_fCurrentStamina = ped->m_fMaxStamina;
	CGame::TidyUpMemory(true, false);
}

namespace VCReturn
{
// Process lifetime, independent of both worlds' Reset/Shutdown hooks.
struct ReturnInfo
{
	uint32 scriptId;
	float heading;
};

struct Snapshot
{
	uint32 size;
	uint8 bytes[8 * 1024 * 1024];
};

static std::unique_ptr<Snapshot> s_saved;

static uint32
Word(const uint8 *data)
{
	uint32 value;
	memcpy(&value, data, sizeof(value));
	return value;
}

static uint32
Checksum(const uint8 *bytes, uint32 length)
{
	uint32 sum = 0;
	for (uint32 i = 0; i < length; ++i)
		sum += bytes[i];
	return sum;
}

static bool
Check(const Snapshot &save, uint32 scriptId)
{
	if (save.size < sizeof(ReturnInfo) + 8 || save.size > sizeof(save.bytes))
		return false;
	ReturnInfo info;
	memcpy(&info, save.bytes, sizeof(info));
	if (info.scriptId != scriptId || !std::isfinite(info.heading))
		return false;
	const uint8 *p = save.bytes + sizeof(info);
	const uint8 *end = save.bytes + save.size - 8;
	if (Word(end) != 0 || Word(end + 4) != Checksum(save.bytes, save.size - 4))
		return false;

	// A same-build return must contain the full ACE1 v4 stream in writer order.
	const uint32 baseBlocks = 1 + 22;
	uint32 count;
	const SaveChunkDesc *chunks = GetSaveChunkTable(&count);
	if (count != CSaveExtRegistry::GetCount())
		return false;
	for (uint32 i = 0; i < baseBlocks + count; ++i) {
		if (end - p < 4)
			return false;
		const uint32 outer = Word(p);
		p += 4;
		if (outer < 4 || outer > kSaveBlockBytes || outer > (uint32)(end - p) || (outer & 3))
			return false;
		const uint8 *next = p + outer;
		if (i == 0) {
			const uint32 simpleVars = 0xC0 + sizeof(RadioStationPosition);
			if (outer < simpleVars + 4 || Word(p + 0x40) != ACE_SAVE_MAGIC ||
			    Word(p + 0x44) >= NUM_LEVELS || Word(p + 0x54) != ACE_SAVE_VERSION ||
			    !Word(p + 0x58) || p[0x60] >= 24 || p[0x64] >= 60)
				return false;
			p += simpleVars;
		}
		const uint32 inner = Word(p);
		p += 4;
		if (inner > (uint32)(next - p) || align4bytes(inner) != next - p)
			return false;
		if (i == 0) {
			if (inner < 12 || memcmp(p, "SCR", 4) || Word(p + 4) != inner - 8 ||
			    Word(p + 8) < 8 || Word(p + 8) > SIZE_MAIN_SCRIPT || Word(p + 8) > inner - 12)
				return false;
		} else if (i == 1) {
			if (!CPools::ValidatePedPool(p, inner))
				return false;
		} else if (i >= baseBlocks) {
			const SaveChunkDesc &chunk = chunks[i - baseBlocks];
			if (inner < SAVE_CHUNK_HEADER_BYTES || inner - SAVE_CHUNK_HEADER_BYTES > chunk.maxBytes ||
			    Word(p) != chunk.tag || Word(p + 4) != chunk.version)
				return false;
		}
		p = next;
	}
	return p == end;
}

bool
HasSnapshot(void)
{
	return s_saved != nullptr;
}

void
Discard(void)
{
	s_saved.reset();
}

bool
Validate(uint32 scriptId)
{
	return s_saved && Check(*s_saved, scriptId);
}

bool
Capture(void)
{
	if (!MapMode::IsReloading() || MapMode::Active() != MAP_VC || HasSnapshot())
		return false;
#ifdef MISSION_REPLAY
	if (IsQuickSave)
		return false;
#endif
	CPlayerPed *player = FindPlayerPed();
	if (!player || player->bInVehicle || !std::isfinite(player->m_fRotationCur))
		return false;
	const ReturnInfo info = { CTheScripts::LoadedScriptId, player->m_fRotationCur };

	std::unique_ptr<Snapshot> candidate(new (std::nothrow) Snapshot);
	if (!candidate)
		return false;
	CSaveWriter out(candidate->bytes, sizeof(candidate->bytes));
	out.PutBytes(&info, sizeof(info));
	if (!CGameStorage::Save(0, &out))
		return false;
	out.PutU32(Checksum(candidate->bytes, out.Size()));
	candidate->size = out.Size();
	if (!out.Ok() || !Check(*candidate, info.scriptId))
		return false;
	s_saved.swap(candidate);
	return true;
}

bool
Restore(void)
{
	if (!MapMode::IsReloading() || MapMode::Active() != MAP_VC || !Validate(CTheScripts::LoadedScriptId))
		return false;
	CSaveReader in(s_saved->bytes, s_saved->size - sizeof(uint32));
	ReturnInfo info;
	if (!in.GetBytes(&info, sizeof(info)) || !CGameStorage::Load(&in))
		return false;
	CPlayerPed *player = FindPlayerPed();
	if (!player)
		return false;
	player->m_fRotationCur = player->m_fRotationDest = info.heading;
	player->SetHeading(info.heading);

	// Charge the ordinary six-hour rest only after restoring the clock, pickups and max stamina.
	DoGameSpecificStuffBeforeSave();
	Discard();
	return true;
}
} // namespace VCReturn


void
MakeValidSaveName(int32 slot)
{
	ValidSaveName[0] = '\0';
	sprintf(ValidSaveName, "%s%i", DefaultPCSaveFileName, slot + 1);
	strncat(ValidSaveName, ".b", 5);
}

wchar *
GetSavedGameDateAndTime(int32 slot)
{
	return SlotSaveDate[slot];
}

wchar *
GetNameOfSavedGame(int32 slot)
{
	return SlotFileName[slot];
}

bool
CheckDataNotCorrupt(int32 slot, char *name)
{
#ifdef FIX_BUGS
	char filename[MAX_PATH];
#else
	char filename[100];
#endif

	int32 blocknum = 0;
	eLevelName level = LEVEL_GENERIC;
	CheckSum = 0;
	sprintf(filename, "%s%i%s", DefaultPCSaveFileName, slot + 1, ".b");
	int file = CFileMgr::OpenFile(filename, "rb");
	if (file == 0)
		return false;
	strcpy(name, filename);
	bool bSawTerminator = false;
	while (blocknum < 128) {
		uint32 blocksize = 0;
		if (!ReadDataFromFile(file, (uint8*)&blocksize, sizeof(blocksize))) {
			CloseFile(file);
			return false;
		}
		CheckSum += ((uint8*)&blocksize)[0];
		CheckSum += ((uint8*)&blocksize)[1];
		CheckSum += ((uint8*)&blocksize)[2];
		CheckSum += ((uint8*)&blocksize)[3];
		if (blocksize == 0) {
			bSawTerminator = true;
			break;
		}
		uint32 alignedSize = align4bytes(blocksize);
		if (alignedSize > 16 * 1024 * 1024) {
			CloseFile(file);
			return false;
		}
		uint8 *blockBuf = EnsureSaveIoBuffer(alignedSize);
		if (!ReadDataFromFile(file, blockBuf, alignedSize)) {
			CloseFile(file);
			return false;
		}
		uint8 *p = blockBuf;
		for (uint32 i = 0; i < alignedSize; i++)
			CheckSum += *p++;
		if (blocknum == 0) {
			if (alignedSize < 0x40 + sizeof(uint32) + sizeof(level) + 3 * sizeof(float) + sizeof(uint32)) {
				CloseFile(file);
				return false;
			}
			uint32 magic = 0;
			memcpy(&magic, blockBuf + 0x40, sizeof(magic));
			if (magic != ACE_SAVE_MAGIC) {
				CloseFile(file);
				return false;
			}
			memcpy(&level, blockBuf + 0x44, sizeof(level));
			uint32 verMeta = 0;
			memcpy(&verMeta, blockBuf + 0x48 + 3 * sizeof(float), sizeof(verMeta));
			uint16 ver = (uint16)(verMeta & 0xFFFFu);
			if (ver != ACE_SAVE_VERSION) {
				CloseFile(file);
				return false;
			}
		}
		blocknum++;
	}
	if (!bSawTerminator) {
		CloseFile(file);
		return false;
	}
	int32 _checkSum;
	if (ReadDataFromFile(file, (uint8*)&_checkSum, sizeof(_checkSum))) {
		if (CloseFile(file)) {
			if (CheckSum == _checkSum) {
				m_LevelToLoad = level;
				return true;
			}
			return false;
		}
		return false;
	}

	CloseFile(file);
	return false;
}

bool
RestoreForStartLoad()
{
	uint8 buf[999];

	int file = CFileMgr::OpenFile(LoadFileName, "rb");
	if (file == 0) {
		PcSaveHelper.nErrorCode = SAVESTATUS_ERR_LOAD_OPEN;
		return false;
	}
	ReadDataFromFile(file, buf, sizeof(buf));
	if (CFileMgr::GetErrorReadWrite(file)) {
		PcSaveHelper.nErrorCode = SAVESTATUS_ERR_LOAD_READ;
		if (!CloseFile(file))
			PcSaveHelper.nErrorCode = SAVESTATUS_ERR_LOAD_CLOSE;
		return false;
	} else {
		uint8 *_buf = buf + sizeof(int32) + sizeof(wchar[24]) + sizeof(SYSTEMTIME) + sizeof(uint32);
		ReadDataFromBufferPointer(_buf, CGame::currLevel);
		ReadDataFromBufferPointer(_buf, TheCamera.GetMatrix().GetPosition().x);
		ReadDataFromBufferPointer(_buf, TheCamera.GetMatrix().GetPosition().y);
		ReadDataFromBufferPointer(_buf, TheCamera.GetMatrix().GetPosition().z);
		CStreaming::RemoveUnusedBigBuildings(CGame::currLevel);
		CStreaming::RemoveUnusedBuildings(CGame::currLevel);

		if (CloseFile(file)) {
			return true;
		} else {
			PcSaveHelper.nErrorCode = SAVESTATUS_ERR_LOAD_CLOSE;
			return false;
		}
	}
}

int
align4bytes(int32 size)
{
	return (size + 3) & 0xFFFFFFFC;
}

#ifdef MISSION_REPLAY

void DisplaySaveResult(int unk, char* name)
{}

bool SaveGameForPause(int type)
{
	if (CActivitySlot::BlockSave())
		return false;
	if (AllowMissionReplay != MISSION_RETRY_STAGE_NORMAL && AllowMissionReplay != MISSION_RETRY_STAGE_WAIT_FOR_TIMER_AFTER_RESTART) {
		debug("SaveGameForPause failed during AllowMissionReplay %d", AllowMissionReplay);
		return false;
	}
	if (type != SAVE_TYPE_QUICKSAVE_FOR_MISSION_REPLAY && WaitForSave > CTimer::GetTimeInMilliseconds()) {
		debug("SaveGameForPause failed WaitForSave");
		return false;
	}
	WaitForSave = 0;
	if (gGameState != GS_PLAYING_GAME || (CTheScripts::bAlreadyRunningAMissionScript && type != SAVE_TYPE_QUICKSAVE_FOR_SCRIPT_ON_A_MISSION)) {
		DisplaySaveResult(3, CStats::LastMissionPassedName);
		return false;
	}
	debug("SaveGameForPause ******************************** %s doSave %d", CStats::LastMissionPassedName, !CTheScripts::bAlreadyRunningAMissionScript);
	IsQuickSave = type;
	MissionStartTime = 0;
	int res = PcSaveHelper.SaveSlot(PAUSE_SAVE_SLOT);
	PcSaveHelper.PopulateSlotInfo();
	IsQuickSave = 0;
	DisplaySaveResult(res, CStats::LastMissionPassedName);
	return res == 0;
}
#endif

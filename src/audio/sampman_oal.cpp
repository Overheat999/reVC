//#define JUICY_OAL

#ifdef AUDIO_OAL
#include <time.h>

#include "eax.h"
#include "eax-util.h"

#ifdef _WIN32
#include <io.h>
#include <AL/al.h>
#include <AL/alc.h>
#include <AL/alext.h>
#include <AL/efx.h>
#include <AL/efx-presets.h>

// for user MP3s
#include <direct.h>
#include <shlobj.h>
#include <shlguid.h>
#else
#define _getcwd getcwd
#endif

#if defined _MSC_VER && !defined CMAKE_NO_AUTOLINK
#pragma comment( lib, "OpenAL32.lib" )
#endif

#include "common.h"
#include "crossplatform.h"

#include "sampman.h"

#include "oal/oal_utils.h"
#include "oal/aldlist.h"
#include "oal/channel.h"

#include <cmath>
#include <utility>
#include <vector>
#ifdef MULTITHREADED_AUDIO
#include <mutex>
#include <queue>
#include <condition_variable>
#endif
#include "oal/stream.h"

#include "AudioManager.h"
#include "MusicManager.h"
#include "Frontend.h"
#include "General.h"
#include "Timer.h"
#include "WeaponType.h"
#ifdef AUDIO_OAL_USE_OPUS
#include <opusfile.h>
#endif

//TODO: fix eax3 reverb

cSampleManager SampleManager;
bool8 _bSampmanInitialised = FALSE;

uint32 BankStartOffset[MAX_SFX_BANKS];

int           prevprovider=-1;
int           curprovider=-1;
int           usingEAX=0;
int           usingEAX3=0;
//int         speaker_type=0;
ALCdevice    *ALDevice = NULL;
ALCcontext   *ALContext = NULL;
static bool s_bDigitalHandleReleased = false;
static ALfloat s_fFocusedListenerGain = 1.0f;
static LPALCDEVICERESUMESOFT s_resumeAudioDevice = nil;

static struct CustomWeaponShot {
	int32 weaponType;
	const char *path;
	float gain;
	float pitchJitter;
	ALuint buffer;
	bool triedLoad;
} s_customWeaponShots[] = {
	// Leave headroom for overlapping single-shot tails at each weapon's cyclic rate.
	{ WEAPONTYPE_M249, "audio/wpn_m249_shot.wav", 0.74f, 0.04f, AL_NONE, false },
	{ WEAPONTYPE_M16A1, "audio/wpn_m16a1_shot.wav", 0.67f, 0.03f, AL_NONE, false }
};

static ALuint s_weaponShotSources[8];
static float s_weaponShotBaseGains[ARRAY_SIZE(s_weaponShotSources)];
static uint64 s_weaponShotStarted[ARRAY_SIZE(s_weaponShotSources)];
static uint64 s_weaponShotSerial;
static bool s_weaponShotSourcesTried;
static uint32 s_weaponShotPitch = 0x295216A1u;

static const float CUSTOM_WEAPON_SHOT_MAX_DISTANCE = 110.0f;
unsigned int _maxSamples;
float        _fPrevEaxRatioDestination; 
bool         _effectsSupported = false;
bool         _usingEFX;
float        _fEffectsLevel;
ALuint       ALEffect = AL_EFFECT_NULL;
ALuint       ALEffectSlot = AL_EFFECTSLOT_NULL;
struct
{ 
	const char *id;
	char name[256];
	int sources;
	bool bSupportsFx;
}providers[MAXPROVIDERS];

int defaultProvider;


char SampleBankDescFilename[] = "audio/sfx.SDT";
char SampleBankDataFilename[] = "audio/sfx.RAW";

FILE *fpSampleDescHandle;
#ifdef OPUS_SFX
OggOpusFile *fpSampleDataHandle;
#else
FILE *fpSampleDataHandle;
#endif
int8  gBankLoaded                  [MAX_SFX_BANKS];
int32 nSampleBankDiscStartOffset   [MAX_SFX_BANKS];
int32 nSampleBankSize              [MAX_SFX_BANKS];
uintptr nSampleBankMemoryStartAddress[MAX_SFX_BANKS];
int32 _nSampleDataEndOffset;

int32 nPedSlotSfx    [MAX_PEDSFX];
int32 nPedSlotSfxAddr[MAX_PEDSFX];
uint8 nCurrentPedSlot;

#ifdef FIX_BUGS
uint32 gPlayerTalkSfx = UINT32_MAX;
void *gPlayerTalkData = 0;
size_t gPlayerTalkDataSize = 0;
#endif

CChannel aChannel[NUM_CHANNELS];
uint8 nChannelVolume[NUM_CHANNELS];

uint32 nStreamLength[TOTAL_STREAMED_SOUNDS];
ALuint ALStreamSources[MAX_STREAMS][2];
ALuint ALStreamBuffers[MAX_STREAMS][NUM_STREAMBUFFERS];

struct tMP3Entry
{
	char aFilename[MAX_PATH];

	uint32 nTrackLength;
	uint32 nTrackStreamPos;

	tMP3Entry* pNext;
	char* pLinkPath;
};

uint32 nNumMP3s;
tMP3Entry* _pMP3List;
char _mp3DirectoryPath[MAX_PATH]; 
CStream    *aStream[MAX_STREAMS];
uint8      nStreamPan   [MAX_STREAMS];
uint8      nStreamVolume[MAX_STREAMS];
bool8      nStreamLoopedFlag[MAX_STREAMS];
uint32 _CurMP3Index;
int32 _CurMP3Pos;
bool8 _bIsMp3Active;
///////////////////////////////////////////////////////////////
//	Env		Size	Diffus	Room	RoomHF	RoomLF	DecTm	DcHF	DcLF	Refl	RefDel	Ref Pan				Revb	RevDel		Rev Pan				EchTm	EchDp	ModTm	ModDp	AirAbs	HFRef		LFRef	RRlOff	FLAGS
EAXLISTENERPROPERTIES StartEAX3 =
	{26,	1.7f,	0.8f,	-1000,	-1000,	-100,	4.42f,	0.14f,	1.00f,	429,	0.014f,	0.00f,0.00f,0.00f,	1023,	0.021f,		0.00f,0.00f,0.00f,	0.250f,	0.000f,	0.250f,	0.000f,	-5.0f,	2727.1f,	250.0f,	0.00f,	0x3f };

EAXLISTENERPROPERTIES FinishEAX3 =
	{26,	100.0f,	1.0f,	0,		-1000,	-2200,	20.0f,	1.39f,	1.00f,	1000,	0.069f,	0.00f,0.00f,0.00f,	400,	0.100f,		0.00f,0.00f,0.00f,	0.250f,	1.000f,	3.982f,	0.000f,	-18.0f,	3530.8f,	417.9f,	6.70f,	0x3f };

EAXLISTENERPROPERTIES EAX3Params;


bool IsFXSupported()
{
	return _effectsSupported; // usingEAX || usingEAX3 || _usingEFX;
}

void EAX_SetAll(const EAXLISTENERPROPERTIES *allparameters)
{
	if ( usingEAX || usingEAX3 )
		EAX3_Set(ALEffect, allparameters);
	else
		EFX_Set(ALEffect, allparameters);
}

static void
add_providers()
{
	SampleManager.SetNum3DProvidersAvailable(0);

	static ALDeviceList DeviceList;
	ALDeviceList *pDeviceList = &DeviceList;

	if ((pDeviceList) && (pDeviceList->GetNumDevices()))
	{
		const int devNumber = Min(pDeviceList->GetNumDevices(), MAXPROVIDERS);
		int n = 0;
		
		//for (int i = 0; i < devNumber; i++) 
		int i = pDeviceList->GetDefaultDevice();
		{
			if ( n < MAXPROVIDERS )
			{ 
				providers[n].id = pDeviceList->GetDeviceName(i);
				strcpy(providers[n].name, "OPENAL SOFT");
				providers[n].sources = pDeviceList->GetMaxNumSources(i);
				SampleManager.Set3DProviderName(n, providers[n].name);
				n++;
			}

			if ( alGetEnumValue("AL_EFFECT_EAXREVERB") != 0
				|| pDeviceList->IsExtensionSupported(i, ADEXT_EAX2)
				|| pDeviceList->IsExtensionSupported(i, ADEXT_EAX3) 
				|| pDeviceList->IsExtensionSupported(i, ADEXT_EAX4)
				|| pDeviceList->IsExtensionSupported(i, ADEXT_EAX5) )
			{ 
				providers[n - 1].bSupportsFx = true;
				if ( n < MAXPROVIDERS )
				{ 
					providers[n].id = pDeviceList->GetDeviceName(i);
					strcpy(providers[n].name, "OPENAL SOFT EAX");
					providers[n].sources = pDeviceList->GetMaxNumSources(i);
					providers[n].bSupportsFx = true;
					SampleManager.Set3DProviderName(n, providers[n].name);
					n++;
				}
				
				if ( n < MAXPROVIDERS )
				{ 
					providers[n].id = pDeviceList->GetDeviceName(i);
					strcpy(providers[n].name, "OPENAL SOFT EAX3");
					providers[n].sources = pDeviceList->GetMaxNumSources(i);
					providers[n].bSupportsFx = true;
					SampleManager.Set3DProviderName(n, providers[n].name);
					n++;
				}
			}
		}
		SampleManager.SetNum3DProvidersAvailable(n);
	
		for(int j=n;j<MAXPROVIDERS;j++)
			SampleManager.Set3DProviderName(j, NULL);

		// devices are gone now
		//defaultProvider = pDeviceList->GetDefaultDevice();
		//if ( defaultProvider > MAXPROVIDERS )
		defaultProvider = 0;
	}
}

static void
release_existing()
{
	if ( IsFXSupported() )
	{
		if ( alIsEffect(ALEffect) )
		{
			alEffecti(ALEffect, AL_EFFECT_TYPE, AL_EFFECT_NULL);
		}
		
		if (alIsAuxiliaryEffectSlot(ALEffectSlot))
		{
			alAuxiliaryEffectSloti(ALEffectSlot, AL_EFFECTSLOT_EFFECT, AL_EFFECT_NULL);
		}
	}

	DEV("release_existing()\n");
}

static bool8
set_new_provider(int index)
{
	if ( curprovider == index )
		return TRUE;
	
	curprovider = index;
	
	release_existing();
	
	if ( curprovider != -1 )
	{
		DEV("set_new_provider()\n");
		
		usingEAX = 0;
		usingEAX3 = 0;
		_usingEFX = false;
		
		if ( !strcmp(&providers[index].name[strlen(providers[index].name) - strlen(" EAX3")], " EAX3") 
				&& alcIsExtensionPresent(ALDevice, (ALCchar*)ALC_EXT_EFX_NAME) )
		{
			
			usingEAX = 1;
			usingEAX3 = 1;
			alAuxiliaryEffectSloti(ALEffectSlot, AL_EFFECTSLOT_EFFECT, ALEffect);
			EAX_SetAll(&FinishEAX3);

			DEV("EAX3\n");
		}
		else if ( alcIsExtensionPresent(ALDevice, (ALCchar*)ALC_EXT_EFX_NAME) )
		{
			
			if ( !strcmp(&providers[index].name[strlen(providers[index].name) - strlen(" EAX")], " EAX"))
			{
				usingEAX = 1;
				DEV("EAX1\n");
			}
			else
			{
				_usingEFX = true;
				DEV("EFX\n");
			}
			alAuxiliaryEffectSloti(ALEffectSlot, AL_EFFECTSLOT_EFFECT, ALEffect);
			EAX_SetAll(&EAX30_ORIGINAL_PRESETS[EAX_ENVIRONMENT_CAVE]);
		}
		
		//SampleManager.SetSpeakerConfig(speaker_type);
		
		if ( IsFXSupported() )
		{
			for ( int32 i = 0; i < MAXCHANNELS; i++ )
				aChannel[i].SetReverbMix(ALEffectSlot, 0.0f);
		}
		
		return TRUE;
	}
	
	return FALSE;
}

static bool8
IsThisTrackAt16KHz(uint32 track)
{
	return track == STREAMED_SOUND_RADIO_KCHAT || track == STREAMED_SOUND_RADIO_VCPR || track == STREAMED_SOUND_RADIO_POLICE;
}

cSampleManager::cSampleManager(void)
{
	;
}

cSampleManager::~cSampleManager(void)
{
	
}

void cSampleManager::SetSpeakerConfig(int32 nConfig)
{

}

uint32 cSampleManager::GetMaximumSupportedChannels(void)
{
	if ( _maxSamples > MAXCHANNELS )
		return MAXCHANNELS;
	
	return _maxSamples;
}

uint32 cSampleManager::GetNum3DProvidersAvailable()
{
	return m_nNumberOfProviders;
}

void cSampleManager::SetNum3DProvidersAvailable(uint32 num)
{
	m_nNumberOfProviders = num;
}

char *cSampleManager::Get3DProviderName(uint8 id)
{
	return m_aAudioProviders[id];
}

void cSampleManager::Set3DProviderName(uint8 id, char *name)
{
	m_aAudioProviders[id] = name;
}

int8 cSampleManager::GetCurrent3DProviderIndex(void)
{
	return curprovider;
}

int8 cSampleManager::SetCurrent3DProvider(uint8 nProvider)
{
	int savedprovider = curprovider;

	nProvider = Clamp(nProvider, 0, m_nNumberOfProviders - 1);

	if ( set_new_provider(nProvider) )
		return curprovider;
	else if ( savedprovider != -1 && savedprovider < m_nNumberOfProviders && set_new_provider(savedprovider) )
		return curprovider;
	else
		return curprovider;
}

int8
cSampleManager::AutoDetect3DProviders()
{
	if (!AudioManager.IsAudioInitialised())
		return -1;

	if (defaultProvider >= 0 && defaultProvider < m_nNumberOfProviders) {
		if (set_new_provider(defaultProvider))
			return defaultProvider;
	}

	for (uint32 i = 0; i < GetNum3DProvidersAvailable(); i++)
	{
		char* providername = Get3DProviderName(i);

		if (!strcasecmp(providername, "OPENAL SOFT")) {
			SetCurrent3DProvider(i);
			if (GetCurrent3DProviderIndex() == i)
				return i;
		}
	}

	return -1;
}

static bool8
_ResolveLink(char const *path, char *out)
{
#ifdef _WIN32
	size_t len = strlen(path);
	if (len < 4 || strcmp(&path[len - 4], ".lnk") != 0)
		return FALSE;
		
	IShellLink* psl;
	WIN32_FIND_DATA fd;
	char filepath[MAX_PATH];
	
	CoInitialize(NULL);
									   
	if (SUCCEEDED( CoCreateInstance(CLSID_ShellLink, NULL, CLSCTX_INPROC_SERVER, IID_IShellLink, (LPVOID*)&psl ) ))
	{
		IPersistFile *ppf;

		if (SUCCEEDED(psl->QueryInterface(IID_IPersistFile, (LPVOID*)&ppf)))
		{
			WCHAR wpath[MAX_PATH];
			
			MultiByteToWideChar(CP_ACP, 0, path, -1, wpath, MAX_PATH);
			
			if (SUCCEEDED(ppf->Load(wpath, STGM_READ)))
			{
				/* Resolve the link */
				if (SUCCEEDED(psl->Resolve(NULL, SLR_ANY_MATCH|SLR_NO_UI|SLR_NOSEARCH)))
				{
					strcpy(filepath, path);
					
					if (SUCCEEDED(psl->GetPath(filepath, MAX_PATH, &fd, SLGP_UNCPRIORITY)))
					{
						OutputDebugString(fd.cFileName);
						
						strcpy(out, filepath);
						// FIX: Release the objects. Taken from SA.
#ifdef FIX_BUGS
						ppf->Release();
						psl->Release();
#endif
						return TRUE;
					}
				}
			}
			
			ppf->Release();
		}
		psl->Release();
	}
	
	return FALSE;
#else
	struct stat sb;

	if (lstat(path, &sb) == -1) {
		perror("lstat: ");
		return FALSE;
	}

	if (S_ISLNK(sb.st_mode)) {
		char* linkname = (char*)alloca(sb.st_size + 1);
		if (linkname == NULL) {
			fprintf(stderr, "insufficient memory\n");
			return FALSE;
		}

		if (readlink(path, linkname, sb.st_size + 1) < 0) {
			perror("readlink: ");
			return FALSE;
		}
		linkname[sb.st_size] = '\0';
		strcpy(out, linkname);
		return TRUE;
	} else {
		return FALSE;
	}
#endif
}

static void
_FindMP3s(void)
{
	tMP3Entry *pList;
	bool8 bShortcut;	
	bool8 bInitFirstEntry;	
	HANDLE hFind;
	char path[MAX_PATH];
	int total_ms;
	WIN32_FIND_DATA fd;
	char filepath[MAX_PATH + sizeof(fd.cFileName)];
	
	if (getcwd(_mp3DirectoryPath, MAX_PATH) == NULL) {
		perror("getcwd: ");
		return;
	}

	if (strlen(_mp3DirectoryPath) + 1 > MAX_PATH - 10) {
		// This is not gonna end well
		printf("MP3 folder path is too long, no place left for file names. MP3 finding aborted.\n");
		return;
	}
#if defined ANDROID
	OutputDebugString("Finding MP3s...");
	strcpy(path, _mp3DirectoryPath);
	strcat(path, "/MP3/");
#else
    OutputDebugString("Finding MP3s...");
	strcpy(path, _mp3DirectoryPath);
	strcat(path, "\\MP3\\");
#endif
#if !defined(_WIN32)
	char *actualPath = casepath(path);
	if (actualPath) {
		strcpy(path, actualPath);
		free(actualPath);
	}
#endif
	
	strcpy(_mp3DirectoryPath, path);
	OutputDebugString(_mp3DirectoryPath);
	
	strcat(path, "*");
	
	hFind = FindFirstFile(path, &fd);
	
	if ( hFind == INVALID_HANDLE_VALUE ) 
	{
		return;
	}

	bShortcut = FALSE;
	bInitFirstEntry = TRUE;

	do
	{	
		strcpy(filepath, _mp3DirectoryPath);
		strcat(filepath, fd.cFileName);
			
		if (!strcmp(fd.cFileName, ".") || !strcmp(fd.cFileName, ".."))
			continue;

		size_t filepathlen = strlen(filepath);

		if ( bInitFirstEntry )
		{
			if (filepathlen > 0)
			{
				if (_ResolveLink(filepath, filepath))
				{
					OutputDebugString("Resolving Link");
					OutputDebugString(filepath);
					bShortcut = TRUE;
				}
				else
				{
					bShortcut = FALSE;
					if (filepathlen > MAX_PATH) {
						continue;
					}
				}
				if (aStream[0] && aStream[0]->Open(filepath))
				{
					total_ms = aStream[0]->GetLengthMS();
					aStream[0]->Close();
					
					OutputDebugString(fd.cFileName);

					_pMP3List = new tMP3Entry;

					if (_pMP3List == NULL)
						break;

					nNumMP3s = 1;

					strcpy(_pMP3List->aFilename, fd.cFileName);

					_pMP3List->nTrackLength = total_ms;
					_pMP3List->pNext = NULL;

					if (bShortcut)
					{
						_pMP3List->pLinkPath = new char[MAX_PATH + sizeof(fd.cFileName)];
						strcpy(_pMP3List->pLinkPath, filepath);
					}
					else
					{
						_pMP3List->pLinkPath = NULL;
					}

					pList = _pMP3List;

					bInitFirstEntry = FALSE;
				}
				else
				{
					strcat(filepath, " - NOT A VALID MP3");
					OutputDebugString(filepath);
				}
			}
			else
				break;
		}
		else
		{
			if ( filepathlen > 0 )
			{
				if ( _ResolveLink(filepath, filepath) )
				{
					OutputDebugString("Resolving Link");
					OutputDebugString(filepath);
					bShortcut = TRUE;
				}
				else
					bShortcut = FALSE;
				
				if (aStream[0] && aStream[0]->Open(filepath))
				{
					total_ms = aStream[0]->GetLengthMS();
					aStream[0]->Close();

					OutputDebugString(fd.cFileName);
					
					pList->pNext = new tMP3Entry;
					
					tMP3Entry *e = pList->pNext;
					
					if ( e == NULL )
						break;
					
					pList = pList->pNext;
					
					strcpy(e->aFilename, fd.cFileName);
					e->nTrackLength = total_ms;
					e->pNext = NULL;
					
					if ( bShortcut )
					{
						e->pLinkPath = new char [MAX_PATH + sizeof(fd.cFileName)];
						strcpy(e->pLinkPath, filepath);
					}
					else
					{
						e->pLinkPath = NULL;
					}
					
					nNumMP3s++;
					
					OutputDebugString(fd.cFileName);
				}
				else
				{
					strcat(filepath, " - NOT A VALID MP3");
					OutputDebugString(filepath);
				}
			}
		}
	} while (FindNextFile(hFind, &fd));

	FindClose(hFind);
}

static void
_DeleteMP3Entries(void)
{
	tMP3Entry *e = _pMP3List;

	while ( e != NULL )
	{
		tMP3Entry *next = e->pNext;
		
		if ( next == NULL )
			next = NULL;
		
		if ( e->pLinkPath != NULL )
		{
#ifndef FIX_BUGS
			delete   e->pLinkPath; // BUG: should be delete []
#else
			delete[] e->pLinkPath;
#endif
			e->pLinkPath = NULL;
		}
		
		delete e;
		
		if ( next )
			e = next;
		else
			e = NULL;
		
		nNumMP3s--;
	}
	
	
	if ( nNumMP3s != 0 )
	{
		OutputDebugString("Not all MP3 entries were deleted");
		nNumMP3s = 0;
	}
	
	_pMP3List = NULL;
}

static tMP3Entry *
_GetMP3EntryByIndex(uint32 idx)
{
	uint32 n = ( idx < nNumMP3s ) ? idx : 0;
	
	if ( _pMP3List != NULL )
	{
		tMP3Entry *e = _pMP3List;
		
		for ( uint32 i = 0; i < n; i++ )
			e = e->pNext;
		
		return e;
			
	}
	
	return NULL;
}

static inline bool8
_GetMP3PosFromStreamPos(uint32 *pPosition, tMP3Entry **pEntry)
{
	_CurMP3Index = 0;
	
	for ( *pEntry = _pMP3List; *pEntry != NULL; *pEntry = (*pEntry)->pNext )
	{
		if (   *pPosition >= (*pEntry)->nTrackStreamPos
			&& *pPosition <  (*pEntry)->nTrackLength + (*pEntry)->nTrackStreamPos )
		{
			*pPosition -= (*pEntry)->nTrackStreamPos;
			_CurMP3Pos = *pPosition;
			
			return TRUE;
		}
		
		_CurMP3Index++;
	}
				
	*pPosition = 0;
	*pEntry = _pMP3List;
	_CurMP3Pos = 0;
	_CurMP3Index = 0;
	
	return FALSE;
}

bool8
cSampleManager::IsMP3RadioChannelAvailable(void)
{
	return nNumMP3s != 0;
}


#ifdef JET_ENGINE_SFX
void
cSampleManager::StopAircraftAudio(void)
{
	StopJetEngineAudio();
	StopJetCannonAudio(false);
	StopJetRwrAudio();
	StopFcsSeekerAudio();
	StopGuardCommsAudio();
}
#endif

void cSampleManager::ReleaseDigitalHandle(void)
{
	if (!ALContext || s_bDigitalHandleReleased)
		return;

#ifdef JET_ENGINE_SFX
	StopAircraftAudio();
#endif
	StopSlowMoAudio();
	StopCustomWeaponAudio();
	StopGroundVehicleAudio(FALSE);
	// Suspending a context does not guarantee playback stops on every implementation.
	alGetListenerf(AL_GAIN, &s_fFocusedListenerGain);
	alListenerf(AL_GAIN, 0.0f);
	if (ALDevice && alcIsExtensionPresent(ALDevice, "ALC_SOFT_pause_device")) {
		LPALCDEVICEPAUSESOFT pauseDevice = (LPALCDEVICEPAUSESOFT)alcGetProcAddress(ALDevice, "alcDevicePauseSOFT");
		LPALCDEVICERESUMESOFT resumeDevice = (LPALCDEVICERESUMESOFT)alcGetProcAddress(ALDevice, "alcDeviceResumeSOFT");
		if (pauseDevice && resumeDevice) {
			pauseDevice(ALDevice);
			s_resumeAudioDevice = resumeDevice;
		}
	}
	alcSuspendContext(ALContext);
	s_bDigitalHandleReleased = true;
}

void cSampleManager::ReacquireDigitalHandle(void)
{
	if (!ALContext || !s_bDigitalHandleReleased)
		return;

	alcProcessContext(ALContext);
	alListenerf(AL_GAIN, s_fFocusedListenerGain);
	if (s_resumeAudioDevice && ALDevice)
		s_resumeAudioDevice(ALDevice);
	s_resumeAudioDevice = nil;
	s_bDigitalHandleReleased = false;
}

bool8
cSampleManager::Initialise(void)
{
	if ( _bSampmanInitialised )
		return TRUE;

	EFXInit();

	for(int i = 0; i < MAX_STREAMS; i++)
		aStream[i] = new CStream(ALStreamSources[i], ALStreamBuffers[i]);

	CStream::Initialise();

	{
		for ( int32 i = 0; i < TOTAL_AUDIO_SAMPLES; i++ )
		{
			m_aSamples[i].nOffset    = 0;
			m_aSamples[i].nSize      = 0;
			m_aSamples[i].nFrequency = 22050;
			m_aSamples[i].nLoopStart = 0;
			m_aSamples[i].nLoopEnd   = -1;
		}
		
		m_nEffectsVolume     = MAX_VOLUME;
		m_nMusicVolume       = MAX_VOLUME;
		m_nEffectsFadeVolume = MAX_VOLUME;
		m_nMusicFadeVolume   = MAX_VOLUME;
	
		m_nMonoMode = 0;
	}
	
	{
		curprovider = -1;
		prevprovider = -1;
			
		_usingEFX = false;
		usingEAX =0;
		usingEAX3=0;
			
		_fEffectsLevel = 0.0f;
			
		_maxSamples = 0;
		
		ALDevice = NULL;
		ALContext = NULL;
	}
	
	{
		fpSampleDescHandle = NULL;
		fpSampleDataHandle = NULL;
		
		for ( int32 i = 0; i < MAX_SFX_BANKS; i++ )
		{
			gBankLoaded[i]                   = LOADING_STATUS_NOT_LOADED;
			nSampleBankDiscStartOffset[i]    = 0;
			nSampleBankSize[i]               = 0;
			nSampleBankMemoryStartAddress[i] = 0;
		}
	}
	
	{
		for ( int32 i = 0; i < MAX_PEDSFX; i++ )
		{
			nPedSlotSfx[i]     = NO_SAMPLE;
			nPedSlotSfxAddr[i] = 0;
		}
		
		nCurrentPedSlot = 0;
	}
	
	{
		for ( int32 i = 0; i < NUM_CHANNELS; i++ )
			nChannelVolume[i] = 0;
	}

	add_providers();

	{
		int index = 0;
		_maxSamples = Min(MAXCHANNELS, providers[index].sources);
		
		ALCint attr[] = {ALC_FREQUENCY,MAX_FREQ,
						ALC_MONO_SOURCES, MAX_DIGITAL_MIXER_CHANNELS - MAX2DCHANNELS,
						ALC_STEREO_SOURCES, MAX2DCHANNELS,
						0,
						};
		
		ALDevice  = alcOpenDevice(providers[index].id);
		ASSERT(ALDevice != NULL);
		
		ALContext = alcCreateContext(ALDevice, attr);
		ASSERT(ALContext != NULL);
		
		alcMakeContextCurrent(ALContext);
	
		const char* ext=(const char*)alGetString(AL_EXTENSIONS);
		if ( strstr(ext,"AL_SOFT_loop_points")==NULL )
		{
			ASSERT(strstr(ext, "AL_SOFT_loop_points") != NULL);
			Terminate();
			return FALSE;
		}
		
		alListenerf (AL_GAIN,     1.0f);
		alListener3f(AL_POSITION, 0.0f, 0.0f, 0.0f);
		alListener3f(AL_VELOCITY, 0.0f, 0.0f, 0.0f);
		ALfloat orientation[6] = { 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f };
		alListenerfv(AL_ORIENTATION, orientation);
		
		alDistanceModel(AL_INVERSE_DISTANCE_CLAMPED);
		
		if ( alcIsExtensionPresent(ALDevice, (ALCchar*)ALC_EXT_EFX_NAME) )
		{ 
			_effectsSupported = providers[index].bSupportsFx;
			alGenAuxiliaryEffectSlots(1, &ALEffectSlot);
			alGenEffects(1, &ALEffect);
		}

		alGenSources(MAX_STREAMS*2, ALStreamSources[0]);
		for ( int32 i = 0; i < MAX_STREAMS; i++ )
		{
			alGenBuffers(NUM_STREAMBUFFERS, ALStreamBuffers[i]);
			alSourcei(ALStreamSources[i][0], AL_SOURCE_RELATIVE, AL_TRUE);
			alSource3f(ALStreamSources[i][0], AL_POSITION, 0.0f, 0.0f, 0.0f);
			alSourcef(ALStreamSources[i][0], AL_GAIN, 1.0f);
			alSourcei(ALStreamSources[i][1], AL_SOURCE_RELATIVE, AL_TRUE);
			alSource3f(ALStreamSources[i][1], AL_POSITION, 0.0f, 0.0f, 0.0f);
			alSourcef(ALStreamSources[i][1], AL_GAIN, 1.0f);
		} 
		
		CChannel::InitChannels();

		for ( int32 i = 0; i < MAXCHANNELS; i++ )
			aChannel[i].Init(i);
		for ( int32 i = 0; i < MAX2DCHANNELS; i++ )
			aChannel[MAXCHANNELS+i].Init(MAXCHANNELS+i, true);
		
		if ( IsFXSupported() )
		{
			/**/
			alAuxiliaryEffectSloti(ALEffectSlot, AL_EFFECTSLOT_EFFECT, ALEffect);
			/**/
			
			for ( int32 i = 0; i < MAXCHANNELS; i++ )
				aChannel[i].SetReverbMix(ALEffectSlot, 0.0f);
		}
	}

	{	
		for ( int32 i = 0; i < TOTAL_STREAMED_SOUNDS; i++ )
			nStreamLength[i] = 0;
	}

#ifdef AUDIO_CACHE
	FILE *cacheFile = fcaseopen("audio\\sound.cache", "rb");
	bool validCache = false;
	if (cacheFile) {
		validCache = fread(nStreamLength, 1, sizeof(nStreamLength), cacheFile) == sizeof(nStreamLength) &&
		             fgetc(cacheFile) == EOF && !ferror(cacheFile);
		fclose(cacheFile);
		for (int32 i = 0; validCache && i < TOTAL_STREAMED_SOUNDS; ++i)
			validCache = nStreamLength[i] != 0 && nStreamLength[i] <= INT32_MAX;
	}
	if (!validCache) {
		debug("Missing or invalid audio cache; rescanning streams\n");
		memset(nStreamLength, 0, sizeof(nStreamLength));
		bool complete = true;
#endif

		for ( int32 i = 0; i < TOTAL_STREAMED_SOUNDS; i++ )
		{	
			if ( aStream[0] && (
#ifdef PS2_AUDIO_PATHS
				aStream[0]->Open(PS2StreamedNameTable[i], IsThisTrackAt16KHz(i) ? 16000 : 32000) || 
#endif
				aStream[0]->Open(StreamedNameTable[i], IsThisTrackAt16KHz(i) ? 16000 : 32000)) )
			{
				uint32 tatalms = aStream[0]->GetLengthMS();
				aStream[0]->Close();
				
				if (tatalms <= INT32_MAX)
					nStreamLength[i] = tatalms;
			} else
				USERERROR("Can't open '%s'\n", StreamedNameTable[i]);
#ifdef AUDIO_CACHE
			if (!nStreamLength[i])
				complete = false;
#endif
		}
#ifdef AUDIO_CACHE
		if (complete && (cacheFile = fcaseopen("audio\\sound.cache", "wb")) != NULL) {
			const size_t written = fwrite(nStreamLength, 1, sizeof(nStreamLength), cacheFile);
			if (fclose(cacheFile) != 0 || written != sizeof(nStreamLength))
				debug("Failed to write complete audio cache\n");
		} else if (!complete) {
			debug("Skipping audio\\sound.cache write: one or more streamed tracks are missing or have zero length\n");
		}
	}
#endif

	{
		if ( !InitialiseSampleBanks() )
		{
			Terminate();
			return FALSE;
		}
		
		nSampleBankMemoryStartAddress[SFX_BANK_0] = (uintptr)malloc(nSampleBankSize[SFX_BANK_0]);
		ASSERT(nSampleBankMemoryStartAddress[SFX_BANK_0] != 0);
		
		if ( nSampleBankMemoryStartAddress[SFX_BANK_0] == 0 )
		{
			Terminate();
			return FALSE;
		}
		
		nSampleBankMemoryStartAddress[SFX_BANK_PED_COMMENTS] = (uintptr)malloc(PED_BLOCKSIZE*MAX_PEDSFX);
		ASSERT(nSampleBankMemoryStartAddress[SFX_BANK_PED_COMMENTS] != 0);

#ifdef FIX_BUGS
		// Find biggest player comment
		uint32 nMaxPedSize = 0;
		for (uint32 i = PLAYER_COMMENTS_START; i <= PLAYER_COMMENTS_END; i++)
			nMaxPedSize = Max(nMaxPedSize, m_aSamples[i].nSize);

		gPlayerTalkData = malloc(nMaxPedSize);
		ASSERT(gPlayerTalkData != 0);

		gPlayerTalkDataSize = nMaxPedSize;
#endif

		LoadSampleBank(SFX_BANK_0);
	}
	
	{
		for ( int32 i = 0; i < MAX_STREAMS; i++ )
		{
			aStream[i]->Close();

			nStreamVolume[i] = 100;
			nStreamPan[i]    = 63;
		}
	}

	{
		_bSampmanInitialised = TRUE;
		
		if ( defaultProvider >= 0 && defaultProvider < m_nNumberOfProviders )
		{
			set_new_provider(defaultProvider);
		}
		else
		{
			Terminate();
			return FALSE;
		}
	}

	{
		nNumMP3s = 0;
		
		_pMP3List = NULL;
		
		_FindMP3s();
		
		if ( nNumMP3s != 0 )
		{
			nStreamLength[STREAMED_SOUND_RADIO_MP3_PLAYER] = 0;
			
			for ( tMP3Entry *e = _pMP3List; e != NULL; e = e->pNext )
			{
				e->nTrackStreamPos = nStreamLength[STREAMED_SOUND_RADIO_MP3_PLAYER];
				nStreamLength[STREAMED_SOUND_RADIO_MP3_PLAYER] += e->nTrackLength;
			}
			
			time_t t = time(NULL);
			tm *localtm;
			bool8 bUseRandomTable;
			
			if ( t == -1 )
				bUseRandomTable = TRUE;
			else
			{
				bUseRandomTable = FALSE;
				localtm = localtime(&t);
			}
			
			int32 randval;
			if ( bUseRandomTable )
				randval = AudioManager.m_anRandomTable[1];
			else
				randval = localtm->tm_sec * localtm->tm_min;
			
			_CurMP3Index = randval % nNumMP3s;
			
			tMP3Entry *randmp3 = _pMP3List;
			for ( int32 i = randval % nNumMP3s; i > 0; --i)
				randmp3 = randmp3->pNext;
			
			if ( bUseRandomTable )
				_CurMP3Pos = AudioManager.m_anRandomTable[0]     % randmp3->nTrackLength;
			else
			{
				if ( localtm->tm_sec > 0 )
				{
					int32 s = localtm->tm_sec;
					_CurMP3Pos = s*s*s*s*s*s*s*s                 % randmp3->nTrackLength;
				}
				else
					_CurMP3Pos = AudioManager.m_anRandomTable[0] % randmp3->nTrackLength;
			}
		}
		else
			_CurMP3Pos = 0;
		
		_bIsMp3Active = FALSE;
	}
	
	return TRUE;
}

#ifdef JET_ENGINE_SFX
static void DestroyJetEngineAudio(bool resetTriedInit);
static void DestroyJetCannonAudio(bool resetTriedInit);
static void DestroyJetRwrAudio(bool resetTriedInit);
static void DestroyFcsSeekerAudio(bool releaseBuffers);
static void DestroyGuardCommsAudio(bool resetTriedInit);
#endif
static void DestroySlowMoAudio(bool resetTriedInit);
static void DestroyPhoneUiAudio(void);

void
cSampleManager::Terminate(void)
{
	StopCustomWeaponAudio(TRUE);
	StopGroundVehicleAudio(TRUE);

	for (int32 i = 0; i < MAX_STREAMS; i++)
		aStream[i]->Close();

	for ( int32 i = 0; i < NUM_CHANNELS; i++ )
		aChannel[i].Term();

	if ( IsFXSupported() )
	{
		if ( alIsEffect(ALEffect) )
		{
			alEffecti(ALEffect, AL_EFFECT_TYPE, AL_EFFECT_NULL);
			alDeleteEffects(1, &ALEffect);
			ALEffect = AL_EFFECT_NULL;
		}
		
		if (alIsAuxiliaryEffectSlot(ALEffectSlot))
		{
			alAuxiliaryEffectSloti(ALEffectSlot, AL_EFFECTSLOT_EFFECT, AL_EFFECT_NULL);
			
			alDeleteAuxiliaryEffectSlots(1, &ALEffectSlot);
			ALEffectSlot = AL_EFFECTSLOT_NULL;
		}
	}

	for ( int32 i = 0; i < MAX_STREAMS; i++ )
	{
		alDeleteBuffers(NUM_STREAMBUFFERS, ALStreamBuffers[i]);
	}
	alDeleteSources(MAX_STREAMS*2, ALStreamSources[0]);
	
#ifdef JET_ENGINE_SFX
	StopJetEngineAudio();
	DestroyJetEngineAudio(true);
	StopJetCannonAudio(false);
	DestroyJetCannonAudio(true);
	StopJetRwrAudio();
	DestroyJetRwrAudio(true);
	StopFcsSeekerAudio();
	DestroyFcsSeekerAudio(true);
	StopGuardCommsAudio();
	DestroyGuardCommsAudio(true);
#endif
	DestroySlowMoAudio(true);
	DestroyPhoneUiAudio();
	CChannel::DestroyChannels();
	
	if ( ALContext )
	{
		alcMakeContextCurrent(NULL);
		alcSuspendContext(ALContext);
		alcDestroyContext(ALContext);
	}
	if ( ALDevice )
		alcCloseDevice(ALDevice);
	
	ALDevice = NULL;
	ALContext = NULL;
	s_resumeAudioDevice = nil;
	s_bDigitalHandleReleased = false;
	
	_fPrevEaxRatioDestination = 0.0f;
	_usingEFX                 = false;
	_fEffectsLevel            = 0.0f;
	
	_DeleteMP3Entries();

	CStream::Terminate();

	for(int32 i = 0; i < MAX_STREAMS; i++)
		delete aStream[i];

	if ( nSampleBankMemoryStartAddress[SFX_BANK_0] != 0 )
	{
		free((void *)nSampleBankMemoryStartAddress[SFX_BANK_0]);
		nSampleBankMemoryStartAddress[SFX_BANK_0] = 0;
	}

	if ( nSampleBankMemoryStartAddress[SFX_BANK_PED_COMMENTS] != 0 )
	{
		free((void *)nSampleBankMemoryStartAddress[SFX_BANK_PED_COMMENTS]);
		nSampleBankMemoryStartAddress[SFX_BANK_PED_COMMENTS] = 0;
	}

#ifdef FIX_BUGS
	if ( gPlayerTalkData != 0 )
	{
		free(gPlayerTalkData);
		gPlayerTalkData = 0;
		gPlayerTalkDataSize = 0;
		gPlayerTalkSfx = UINT32_MAX;
	}
#endif
	
	_bSampmanInitialised = FALSE;
}

bool8 cSampleManager::CheckForAnAudioFileOnCD(void)
{
	return TRUE;
}

char cSampleManager::GetCDAudioDriveLetter(void)
{
	return '\0';
}

static void UpdateGroundAudioEffectsVolume(float masterGain);

void
cSampleManager::UpdateEffectsVolume(void)
{
	if ( _bSampmanInitialised )
	{
		for ( int32 i = 0; i < NUM_CHANNELS; i++ )
		{
			if ( GetChannelUsedFlag(i) )
			{
				if ( nChannelVolume[i] != 0 )
					aChannel[i].SetVolume(m_nEffectsFadeVolume*nChannelVolume[i]*m_nEffectsVolume >> 14);
			}
		}
		if (alcGetCurrentContext() == ALContext && ALContext) {
			const float masterGain = float(m_nEffectsVolume) * float(m_nEffectsFadeVolume) / SQR(float(MAX_VOLUME));
			for (uint32 i = 0; i < ARRAY_SIZE(s_weaponShotSources); ++i) {
				if (s_weaponShotSources[i] != AL_NONE)
					alSourcef(s_weaponShotSources[i], AL_GAIN, s_weaponShotBaseGains[i] * masterGain);
			}
			UpdateGroundAudioEffectsVolume(masterGain);
		}
	}
}

void
cSampleManager::SetEffectsMasterVolume(uint8 nVolume)
{
	m_nEffectsVolume = nVolume;
	UpdateEffectsVolume();
}

void
cSampleManager::SetMusicMasterVolume(uint8 nVolume)
{
	m_nMusicVolume = nVolume;
}

void
cSampleManager::SetMP3BoostVolume(uint8 nVolume)
{
	m_nMP3BoostVolume = nVolume;
}

void
cSampleManager::SetEffectsFadeVolume(uint8 nVolume)
{
	m_nEffectsFadeVolume = nVolume;
	UpdateEffectsVolume();
}

void
cSampleManager::SetMusicFadeVolume(uint8 nVolume)
{
	m_nMusicFadeVolume = nVolume;
}

void
cSampleManager::SetMonoMode(bool8 nMode)
{
	m_nMonoMode = nMode;
}

bool8
cSampleManager::LoadSampleBank(uint8 nBank)
{
	ASSERT( nBank < MAX_SFX_BANKS);
	
	if ( CTimer::GetIsCodePaused() )
		return FALSE;
	
	if ( MusicManager.IsInitialised()
		&& MusicManager.GetMusicMode() == MUSICMODE_CUTSCENE
		&& nBank != SFX_BANK_0 )
	{
		return FALSE;
	}
	
#ifdef OPUS_SFX
	int samplesRead = 0;
	int samplesSize = nSampleBankSize[nBank] / 2;
	op_pcm_seek(fpSampleDataHandle, 0);
	while (samplesSize > 0) {
		int size = op_read(fpSampleDataHandle, (opus_int16 *)(nSampleBankMemoryStartAddress[nBank] + samplesRead), samplesSize, NULL);
		if (size <= 0) {
			// huh?
			//assert(0);
			break;
		}
		samplesRead += size*2;
		samplesSize -= size;
	}
#else
	if ( fseek(fpSampleDataHandle, nSampleBankDiscStartOffset[nBank], SEEK_SET) != 0 )
		return FALSE;
	
	if ( fread((void *)nSampleBankMemoryStartAddress[nBank], 1, nSampleBankSize[nBank], fpSampleDataHandle) != nSampleBankSize[nBank] )
		return FALSE;
#endif
	gBankLoaded[nBank] = LOADING_STATUS_LOADED;
	
	return TRUE;
}

void
cSampleManager::UnloadSampleBank(uint8 nBank)
{
	ASSERT( nBank < MAX_SFX_BANKS);
	
	gBankLoaded[nBank] = LOADING_STATUS_NOT_LOADED;
}

int8
cSampleManager::IsSampleBankLoaded(uint8 nBank)
{
	ASSERT( nBank < MAX_SFX_BANKS);
	
	return gBankLoaded[nBank];
}

#ifdef FIX_BUGS
uint8
cSampleManager::IsMissionAudioLoaded(uint8 nSlot, uint32 nSample)
{
	ASSERT(nSlot == MISSION_AUDIO_PLAYER_COMMENT); // only MISSION_AUDIO_PLAYER_COMMENT is supported on PC
	
	return nSample == gPlayerTalkSfx ? LOADING_STATUS_LOADED : LOADING_STATUS_NOT_LOADED;
}

bool8
cSampleManager::LoadMissionAudio(uint8 nSlot, uint32 nSample)
{
	ASSERT(nSlot == MISSION_AUDIO_PLAYER_COMMENT); // only MISSION_AUDIO_PLAYER_COMMENT is supported on PC
	ASSERT(nSample < TOTAL_AUDIO_SAMPLES);
	
	if (fseek(fpSampleDataHandle, m_aSamples[nSample].nOffset, SEEK_SET) != 0)
		return FALSE;

	if (fread(gPlayerTalkData, 1, m_aSamples[nSample].nSize, fpSampleDataHandle) != m_aSamples[nSample].nSize)
		return FALSE;

	gPlayerTalkSfx = nSample;

	return TRUE;
}
#endif

uint8
cSampleManager::IsPedCommentLoaded(uint32 nComment)
{
	ASSERT( nComment < TOTAL_AUDIO_SAMPLES );
	
	for ( int32 i = 0; i < _TODOCONST(3); i++ )
	{
#ifdef FIX_BUGS
		int8 slot = (int8)nCurrentPedSlot - i - 1;
		if (slot < 0)
			slot += ARRAY_SIZE(nPedSlotSfx);
#else
		uint8 slot = nCurrentPedSlot - i - 1;
#endif
		if ( nComment == nPedSlotSfx[slot] )
			return LOADING_STATUS_LOADED;
	}
	
	return LOADING_STATUS_NOT_LOADED;
}


int32
cSampleManager::_GetPedCommentSlot(uint32 nComment)
{
	for (int32 i = 0; i < _TODOCONST(3); i++)
	{
#ifdef FIX_BUGS
		int8 slot = (int8)nCurrentPedSlot - i - 1;
		if (slot < 0)
			slot += ARRAY_SIZE(nPedSlotSfx);
#else
		uint8 slot = nCurrentPedSlot - i - 1;
#endif
		if (nComment == nPedSlotSfx[slot])
			return slot;
	}

	return -1;
}

bool8
cSampleManager::LoadPedComment(uint32 nComment)
{
	ASSERT( nComment < TOTAL_AUDIO_SAMPLES );
	
	if ( CTimer::GetIsCodePaused() )
		return FALSE;
	
	// no talking peds during cutsenes or the game end
	if ( MusicManager.IsInitialised() )
	{
		switch ( MusicManager.GetMusicMode() )
		{
			case MUSICMODE_CUTSCENE:
			{
				return FALSE;

				break;
			}
		}
	}

#ifdef OPUS_SFX
	int samplesRead = 0;
	int samplesSize = m_aSamples[nComment].nSize / 2;
	op_pcm_seek(fpSampleDataHandle, m_aSamples[nComment].nOffset / 2);
	while (samplesSize > 0) {
		int size = op_read(fpSampleDataHandle, (opus_int16 *)(nSampleBankMemoryStartAddress[SAMPLEBANK_PED] + PED_BLOCKSIZE * nCurrentPedSlot + samplesRead),
		                   samplesSize, NULL);
		if (size <= 0) {
			return FALSE;
		}
		samplesRead += size * 2;
		samplesSize -= size;
	}
#else
	if ( fseek(fpSampleDataHandle, m_aSamples[nComment].nOffset, SEEK_SET) != 0 )
		return FALSE;
	
	if ( fread((void *)(nSampleBankMemoryStartAddress[SFX_BANK_PED_COMMENTS] + PED_BLOCKSIZE*nCurrentPedSlot), 1, m_aSamples[nComment].nSize, fpSampleDataHandle) != m_aSamples[nComment].nSize )
		return FALSE;

#endif
	nPedSlotSfx[nCurrentPedSlot] = nComment;
		
	if ( ++nCurrentPedSlot >= MAX_PEDSFX )
		nCurrentPedSlot = 0;
	
	return TRUE;
}

int32
cSampleManager::GetBankContainingSound(uint32 offset)
{
	if ( offset >= BankStartOffset[SFX_BANK_PED_COMMENTS] )
		return SFX_BANK_PED_COMMENTS;
	
	if ( offset >= BankStartOffset[SFX_BANK_0] )
		return SFX_BANK_0;
	
	return INVALID_SFX_BANK;
}

uint32
cSampleManager::GetSampleBaseFrequency(uint32 nSample)
{
	ASSERT( nSample < TOTAL_AUDIO_SAMPLES );
	return m_aSamples[nSample].nFrequency;
}

uint32
cSampleManager::GetSampleLoopStartOffset(uint32 nSample)
{
	ASSERT( nSample < TOTAL_AUDIO_SAMPLES );
	return m_aSamples[nSample].nLoopStart;
}

int32
cSampleManager::GetSampleLoopEndOffset(uint32 nSample)
{
	ASSERT( nSample < TOTAL_AUDIO_SAMPLES );
	return m_aSamples[nSample].nLoopEnd;
}

uint32
cSampleManager::GetSampleLength(uint32 nSample)
{
	ASSERT( nSample < TOTAL_AUDIO_SAMPLES );
	return m_aSamples[nSample].nSize / sizeof(uint16);
}

bool8 cSampleManager::UpdateReverb(void)
{
	if ( !usingEAX && !_usingEFX )
		return FALSE;

	if ( AudioManager.m_FrameCounter & 15 )
		return FALSE;

	float fRatio = 0.0f;

#ifdef AUDIO_REFLECTIONS
#define MIN_DIST 0.5f
#define CALCULATE_RATIO(value, maxDist, maxRatio) (value > MIN_DIST && value < maxDist ? value / maxDist * maxRatio : 0)

	fRatio += CALCULATE_RATIO(AudioManager.m_afReflectionsDistances[REFLECTION_CEIL_NORTH], 10.0f, 1/2.f);
	fRatio += CALCULATE_RATIO(AudioManager.m_afReflectionsDistances[REFLECTION_CEIL_SOUTH], 10.0f, 1/2.f);
	fRatio += CALCULATE_RATIO(AudioManager.m_afReflectionsDistances[REFLECTION_CEIL_WEST], 10.0f, 1/2.f);
	fRatio += CALCULATE_RATIO(AudioManager.m_afReflectionsDistances[REFLECTION_CEIL_EAST], 10.0f, 1/2.f);

	fRatio += CALCULATE_RATIO((AudioManager.m_afReflectionsDistances[REFLECTION_NORTH] + AudioManager.m_afReflectionsDistances[REFLECTION_SOUTH]) / 2.f, 4.0f, 1/3.f);
	fRatio += CALCULATE_RATIO((AudioManager.m_afReflectionsDistances[REFLECTION_WEST] + AudioManager.m_afReflectionsDistances[REFLECTION_EAST]) / 2.f, 4.0f, 1/3.f);

#undef CALCULATE_RATIO
#undef MIN_DIST
#endif
	
	fRatio = Clamp(fRatio, 0.0f, 0.6f);
	
	if ( fRatio == _fPrevEaxRatioDestination )
		return FALSE;
	
#ifdef JUICY_OAL
	if ( usingEAX3 || _usingEFX )
#else
	if ( usingEAX3 )
#endif
	{
		fRatio = Min(fRatio * 1.67f, 1.0f);
		if ( EAX3ListenerInterpolate(&StartEAX3, &FinishEAX3, fRatio, &EAX3Params, false) )
		{
			EAX_SetAll(&EAX3Params);
			
			/*
			if ( IsFXSupported() )
			{
				alAuxiliaryEffectSloti(ALEffectSlot, AL_EFFECTSLOT_EFFECT, ALEffect);
			
				for ( int32 i = 0; i < MAXCHANNELS; i++ )
					aChannel[i].UpdateReverb(ALEffectSlot);
			}
			*/
			
			_fEffectsLevel = fRatio * 0.75f;
		}
	}
	else
	{
		if ( _usingEFX )
			_fEffectsLevel = fRatio * 0.8f;
		else
			_fEffectsLevel = fRatio * 0.22f;
	}
	_fEffectsLevel = Min(_fEffectsLevel, 1.0f);

	_fPrevEaxRatioDestination = fRatio;
	
	return TRUE;
}

void
cSampleManager::SetChannelReverbFlag(uint32 nChannel, bool8 nReverbFlag)
{
	ASSERT( nChannel < NUM_CHANNELS );
	
	if ( usingEAX || _usingEFX )
	{
		if ( IsFXSupported() )
		{
			alAuxiliaryEffectSloti(ALEffectSlot, AL_EFFECTSLOT_EFFECT, ALEffect);
			
			if ( nReverbFlag != FALSE )
				aChannel[nChannel].SetReverbMix(ALEffectSlot, _fEffectsLevel);
			else
				aChannel[nChannel].SetReverbMix(ALEffectSlot, 0.0f);
		}
	}
}

bool8
cSampleManager::InitialiseChannel(uint32 nChannel, uint32 nSfx, uint8 nBank)
{
	ASSERT( nChannel < NUM_CHANNELS );
	
	uintptr addr;
	
	if ( nSfx < SAMPLEBANK_MAX )
	{
		if ( !IsSampleBankLoaded(nBank) )
			return FALSE;
		
		addr = nSampleBankMemoryStartAddress[nBank] + m_aSamples[nSfx].nOffset - m_aSamples[BankStartOffset[nBank]].nOffset;
	}
#ifdef FIX_BUGS
	else if ( nSfx >= PLAYER_COMMENTS_START && nSfx <= PLAYER_COMMENTS_END )
	{
		if ( !IsMissionAudioLoaded(MISSION_AUDIO_PLAYER_COMMENT, nSfx) )
			return FALSE;

		addr = (uintptr)gPlayerTalkData;
	}
#endif
	else
	{
		int32 i;
		for ( i = 0; i < _TODOCONST(3); i++ )
		{
			int32 slot = nCurrentPedSlot - i - 1;
#ifdef FIX_BUGS
			if (slot < 0)
				slot += ARRAY_SIZE(nPedSlotSfx);
#endif
			if ( nSfx == nPedSlotSfx[slot] )
			{
				addr = (nSampleBankMemoryStartAddress[SFX_BANK_PED_COMMENTS] + PED_BLOCKSIZE * slot);
				break;
			}
		}

		if (i == _TODOCONST(3))
			return FALSE;
	}
	
	if ( GetChannelUsedFlag(nChannel) )
	{
		TRACE("Stopping channel %d - really!!!", nChannel);
		StopChannel(nChannel);
	}
	
	aChannel[nChannel].Reset();
	if ( aChannel[nChannel].HasSource() )
	{	
		aChannel[nChannel].SetSampleData   ((void*)addr, m_aSamples[nSfx].nSize, m_aSamples[nSfx].nFrequency);
		aChannel[nChannel].SetLoopPoints   (0, -1);
		aChannel[nChannel].SetPitch        (1.0f);
		return TRUE;
	}
	
	return FALSE;
}

void
cSampleManager::SetChannelEmittingVolume(uint32 nChannel, uint32 nVolume)
{
	ASSERT( nChannel < MAXCHANNELS );
	
	uint32 vol = nVolume;
	if ( vol > MAX_VOLUME ) vol = MAX_VOLUME;
	
	nChannelVolume[nChannel] = vol;
	
	if (MusicManager.GetMusicMode() == MUSICMODE_CUTSCENE ) {
		if (MusicManager.GetCurrentTrack() == STREAMED_SOUND_CUTSCENE_FINALE)
			nChannelVolume[nChannel] = 0;
		else
			nChannelVolume[nChannel] >>= 2;
	}

	// no idea, does this one looks like a bug or it's SetChannelVolume ?
	aChannel[nChannel].SetVolume(m_nEffectsFadeVolume*nChannelVolume[nChannel]*m_nEffectsVolume >> 14);
}

void
cSampleManager::SetChannel3DPosition(uint32 nChannel, float fX, float fY, float fZ)
{
	ASSERT( nChannel < MAXCHANNELS );
	
	aChannel[nChannel].SetPosition(-fX, fY, fZ);
}

void
cSampleManager::SetChannel3DDistances(uint32 nChannel, float fMax, float fMin)
{
	ASSERT( nChannel < MAXCHANNELS );
	aChannel[nChannel].SetDistances(fMax, fMin);
}

void
cSampleManager::SetChannelVolume(uint32 nChannel, uint32 nVolume)
{
	ASSERT( nChannel >= MAXCHANNELS );
	ASSERT( nChannel < NUM_CHANNELS );
	
	if ( nChannel == CHANNEL_POLICE_RADIO )
	{
		uint32 vol = nVolume;
		if ( vol > MAX_VOLUME ) vol = MAX_VOLUME;
		
		nChannelVolume[nChannel] = vol;
		
		// increase the volume for JB.MP3 and S4_BDBD.MP3
		if (MusicManager.GetMusicMode() == MUSICMODE_CUTSCENE ) {
			if (MusicManager.GetCurrentTrack() == STREAMED_SOUND_CUTSCENE_FINALE)
				nChannelVolume[nChannel] = 0;
			else
				nChannelVolume[nChannel] >>= 2;
		}

		aChannel[nChannel].SetVolume(m_nEffectsFadeVolume*vol*m_nEffectsVolume >> 14);
	}
}

void
cSampleManager::SetChannelPan(uint32 nChannel, uint32 nPan)
{
	ASSERT( nChannel >= MAXCHANNELS );
	ASSERT( nChannel < NUM_CHANNELS );
	
	if ( nChannel == CHANNEL_POLICE_RADIO )
	{
		aChannel[nChannel].SetPan(nPan);
	}
}

void
cSampleManager::SetChannelFrequency(uint32 nChannel, uint32 nFreq)
{
	ASSERT( nChannel < NUM_CHANNELS );
	
	aChannel[nChannel].SetCurrentFreq(nFreq);
}

void
cSampleManager::SetChannelLoopPoints(uint32 nChannel, uint32 nLoopStart, int32 nLoopEnd)
{
	ASSERT( nChannel < NUM_CHANNELS );
	
	aChannel[nChannel].SetLoopPoints(nLoopStart / (DIGITALBITS / 8), nLoopEnd / (DIGITALBITS / 8));
}

void
cSampleManager::SetChannelLoopCount(uint32 nChannel, uint32 nLoopCount)
{
	ASSERT( nChannel < NUM_CHANNELS );
	
	aChannel[nChannel].SetLoopCount(nLoopCount);
}

bool8
cSampleManager::GetChannelUsedFlag(uint32 nChannel)
{
	ASSERT( nChannel < NUM_CHANNELS );
	
	return aChannel[nChannel].IsUsed();
}

void
cSampleManager::StartChannel(uint32 nChannel)
{
	ASSERT( nChannel < NUM_CHANNELS );
	
	aChannel[nChannel].Start();
}

void
cSampleManager::StopChannel(uint32 nChannel)
{
	ASSERT( nChannel < NUM_CHANNELS );
	
	aChannel[nChannel].Stop();
}

void
cSampleManager::PreloadStreamedFile(tTrack nFile, uint8 nStream)
{	
	ASSERT( nStream < MAX_STREAMS );

	if ( nFile < TOTAL_STREAMED_SOUNDS )
	{
		CStream *stream = aStream[nStream];

		stream->Close();
#ifdef PS2_AUDIO_PATHS
		if(!stream->Open(PS2StreamedNameTable[nFile], IsThisTrackAt16KHz(nFile) ? 16000 : 32000))
#endif
			stream->Open(StreamedNameTable[nFile], IsThisTrackAt16KHz(nFile) ? 16000 : 32000);
		if ( !stream->Setup() )
		{
			stream->Close();
		}
	}
}

void
cSampleManager::PauseStream(bool8 nPauseFlag, uint8 nStream)
{
	ASSERT( nStream < MAX_STREAMS );
	
	CStream *stream = aStream[nStream];
	
	if ( stream->IsOpened() )
	{
		stream->SetPause(nPauseFlag != FALSE);
	}
}

void
cSampleManager::StartPreloadedStreamedFile(uint8 nStream)
{
	ASSERT( nStream < MAX_STREAMS );
	
	CStream *stream = aStream[nStream];
	
	if ( stream->IsOpened() )
	{
		stream->SetPosMS(0);
		stream->Start();
	}
}

bool8
cSampleManager::StartStreamedFile(tTrack nFile, uint32 nPos, uint8 nStream)
{
	uint32 i = 0;
	uint32 position = nPos;
	char filename[MAX_PATH];
	
	if ( nFile >= TOTAL_STREAMED_SOUNDS )
		return FALSE;

	aStream[nStream]->Close();

	if ( nFile == STREAMED_SOUND_RADIO_MP3_PLAYER )
	{
		do
		{
			// Just switched to MP3 player
			if ( !_bIsMp3Active && i == 0 )
			{
				if ( nPos > nStreamLength[STREAMED_SOUND_RADIO_MP3_PLAYER] )
					position = 0;
				tMP3Entry *e = _pMP3List;

				// Try to continue from previous song, if already started
				if(!_GetMP3PosFromStreamPos(&position, &e) && !e) {
					nFile = 0;

					CStream *stream = aStream[nStream];
#ifdef PS2_AUDIO_PATHS
					if(!stream->Open(PS2StreamedNameTable[nFile], IsThisTrackAt16KHz(nFile) ? 16000 : 32000))
#endif
						stream->Open(StreamedNameTable[nFile], IsThisTrackAt16KHz(nFile) ? 16000 : 32000);
					if ( stream->Setup() ) {
						stream->SetLoopCount(nStreamLoopedFlag[nStream] ? 0 : 1);
						nStreamLoopedFlag[nStream] = TRUE;
						if (position != 0)
							stream->SetPosMS(position);

						stream->Start();

						return TRUE;
					} else {
						stream->Close();
					}
					return FALSE;

				} else {

					if (e->pLinkPath != NULL)
						aStream[nStream]->Open(e->pLinkPath, IsThisTrackAt16KHz(nFile) ? 16000 : 32000);
					else {
						strcpy(filename, _mp3DirectoryPath);
						strcat(filename, e->aFilename);

						aStream[nStream]->Open(filename);
					}

					if (aStream[nStream]->Setup()) {
						if (position != 0)
							aStream[nStream]->SetPosMS(position);

						aStream[nStream]->Start();

						_bIsMp3Active = TRUE;
						return TRUE;
					} else {
						aStream[nStream]->Close();
					}
					// fall through, start playing from another song
				}
			} else {
				if(++_CurMP3Index >= nNumMP3s) _CurMP3Index = 0;

				_CurMP3Pos = 0;

				tMP3Entry *mp3 = _GetMP3EntryByIndex(_CurMP3Index);
				if ( !mp3 )
				{
					mp3 = _pMP3List;
					if ( !_pMP3List )
					{
						nFile = 0;
						_bIsMp3Active = FALSE;

						CStream *stream = aStream[nStream];
#ifdef PS2_AUDIO_PATHS
						if(!stream->Open(PS2StreamedNameTable[nFile], IsThisTrackAt16KHz(nFile) ? 16000 : 32000))
#endif
							stream->Open(StreamedNameTable[nFile], IsThisTrackAt16KHz(nFile) ? 16000 : 32000);

						if (stream->Setup()) {
							stream->SetLoopCount(nStreamLoopedFlag[nStream] ? 0 : 1);
							nStreamLoopedFlag[nStream] = TRUE;
							if (position != 0)
								stream->SetPosMS(position);

							stream->Start();

							return TRUE;
						} else {
							stream->Close();
						}
						return FALSE;
					}
				}
				if (mp3->pLinkPath != NULL)
					aStream[nStream]->Open(mp3->pLinkPath, IsThisTrackAt16KHz(nFile) ? 16000 : 32000);
				else {
					strcpy(filename, _mp3DirectoryPath);
					strcat(filename, mp3->aFilename);

					aStream[nStream]->Open(filename, IsThisTrackAt16KHz(nFile) ? 16000 : 32000);
				}

				if (aStream[nStream]->Setup()) {
					aStream[nStream]->Start();
#ifdef FIX_BUGS
					_bIsMp3Active = TRUE;
#endif
					return TRUE;
				} else {
					aStream[nStream]->Close();
				}

			}
			_bIsMp3Active = FALSE;
		}
		while ( ++i < nNumMP3s );
		position = 0;
		nFile = 0;
	}
	strcpy(filename, StreamedNameTable[nFile]);
	
	CStream *stream = aStream[nStream];

#ifdef PS2_AUDIO_PATHS
	if(!stream->Open(PS2StreamedNameTable[nFile], IsThisTrackAt16KHz(nFile) ? 16000 : 32000))
#endif
		stream->Open(StreamedNameTable[nFile], IsThisTrackAt16KHz(nFile) ? 16000 : 32000);
	
	if ( stream->Setup() ) {
		stream->SetLoopCount(nStreamLoopedFlag[nStream] ? 0 : 1);
		nStreamLoopedFlag[nStream] = TRUE;
		if (position != 0)
			stream->SetPosMS(position);	

		stream->Start();
		
		return TRUE;
	} else {
		stream->Close();
	}
	return FALSE;
}

void
cSampleManager::StopStreamedFile(uint8 nStream)
{
	ASSERT( nStream < MAX_STREAMS );

	CStream *stream = aStream[nStream];
	
	stream->Close();

	if ( nStream == 0 )
		_bIsMp3Active = FALSE;
}

int32
cSampleManager::GetStreamedFilePosition(uint8 nStream)
{
	ASSERT( nStream < MAX_STREAMS );
	
	CStream *stream = aStream[nStream];
	
	if ( stream->IsOpened() )
	{
		if ( _bIsMp3Active )
		{
			tMP3Entry *mp3 = _GetMP3EntryByIndex(_CurMP3Index);
			
			if ( mp3 != NULL )
			{
				return stream->GetPosMS() + mp3->nTrackStreamPos;
			}
			else
				return 0;
		}
		else
		{
			return stream->GetPosMS();
		}
	}
	
	return 0;
}

void
cSampleManager::SetStreamedVolumeAndPan(uint8 nVolume, uint8 nPan, bool8 nEffectFlag, uint8 nStream)
{
	ASSERT( nStream < MAX_STREAMS );
	
	float boostMult = 0.0f;

	if ( nVolume > MAX_VOLUME )
		nVolume = MAX_VOLUME;
	
	if ( nPan > MAX_VOLUME )
		nPan = MAX_VOLUME;

	if ( MusicManager.GetRadioInCar() == USERTRACK && !MusicManager.CheckForMusicInterruptions() )
			boostMult = m_nMP3BoostVolume / 64.f;
		
	nStreamVolume[nStream] = nVolume;
	nStreamPan   [nStream] = nPan;
	
	CStream *stream = aStream[nStream];
	
	if ( stream->IsOpened() )
	{
		if ( nEffectFlag ) {
			if ( nStream == 1 || nStream == 2 )
				stream->SetVolume(128*nVolume*m_nEffectsVolume >> 14);
			else
				stream->SetVolume(m_nEffectsFadeVolume*nVolume*m_nEffectsVolume >> 14);
		}
		else
			stream->SetVolume((m_nMusicFadeVolume*nVolume*(uint32)(m_nMusicVolume * boostMult + m_nMusicVolume)) >> 14);
		
		stream->SetPan(nPan);
	}
}

int32
cSampleManager::GetStreamedFileLength(tTrack nStream)
{
	if (nStream >= TOTAL_STREAMED_SOUNDS)
		return 0;
	ASSERT( nStream < TOTAL_STREAMED_SOUNDS );

	return nStreamLength[nStream];
}

bool8
cSampleManager::IsStreamPlaying(uint8 nStream)
{
	ASSERT( nStream < MAX_STREAMS );
	
	CStream *stream = aStream[nStream];
	
	if ( stream->IsOpened() )
	{
		if ( stream->IsPlaying() )
			return TRUE;
	}
	
	return FALSE;
}

void
cSampleManager::Service(void)
{
	for ( int32 i = 0; i < MAX_STREAMS; i++ )
	{
		CStream *stream = aStream[i];
		
		if ( stream->IsOpened() )
			stream->Update();
	}
}

bool8
cSampleManager::InitialiseSampleBanks(void)
{
	int32 nBank = SFX_BANK_0;
	
	fpSampleDescHandle = fcaseopen(SampleBankDescFilename, "rb");
	if ( fpSampleDescHandle == NULL )
		return FALSE;
#ifndef OPUS_SFX
	fpSampleDataHandle = fcaseopen(SampleBankDataFilename, "rb");
	if ( fpSampleDataHandle == NULL )
	{
		fclose(fpSampleDescHandle);
		fpSampleDescHandle = NULL;
		
		return FALSE;
	}
	
	fseek(fpSampleDataHandle, 0, SEEK_END);
	int32 _nSampleDataEndOffset = ftell(fpSampleDataHandle);
	rewind(fpSampleDataHandle);
#else
	int e;
	fpSampleDataHandle = op_open_file(SampleBankDataFilename, &e);
#endif
	fread(m_aSamples, sizeof(tSample), TOTAL_AUDIO_SAMPLES, fpSampleDescHandle);
#ifdef OPUS_SFX
	int32 _nSampleDataEndOffset = m_aSamples[TOTAL_AUDIO_SAMPLES - 1].nOffset + m_aSamples[TOTAL_AUDIO_SAMPLES - 1].nSize;
#endif
	fclose(fpSampleDescHandle);
	fpSampleDescHandle = NULL;
	
	for ( uint32 i = 0; i < TOTAL_AUDIO_SAMPLES; i++ )
	{
#ifdef FIX_BUGS
		if (nBank >= MAX_SFX_BANKS) break;
#endif
		if ( BankStartOffset[nBank] == BankStartOffset[SFX_BANK_0] + i )
		{
			nSampleBankDiscStartOffset[nBank] = m_aSamples[i].nOffset;
			nBank++;
		}
	}

	nSampleBankSize[SFX_BANK_0] = nSampleBankDiscStartOffset[SFX_BANK_PED_COMMENTS] - nSampleBankDiscStartOffset[SFX_BANK_0];
	nSampleBankSize[SFX_BANK_PED_COMMENTS]  = _nSampleDataEndOffset                      - nSampleBankDiscStartOffset[SFX_BANK_PED_COMMENTS];

	return TRUE;
}

void
cSampleManager::SetStreamedFileLoopFlag(bool8 nLoopFlag, uint8 nChannel)
{
	nStreamLoopedFlag[nChannel] = nLoopFlag;
}

static bool8
LoadPcmWavToALBuffer(const char *path, ALuint *outBuf)
{
	if (!outBuf)
		return FALSE;
	*outBuf = AL_NONE;

	FILE *fp = fcaseopen(path, "rb");
	if (!fp)
		return FALSE;

	uint8 riffHdr[12];
	if (fread(riffHdr, 1, 12, fp) != 12 ||
	    memcmp(riffHdr, "RIFF", 4) != 0 ||
	    memcmp(riffHdr + 8, "WAVE", 4) != 0) {
		fclose(fp);
		return FALSE;
	}

	uint16 audioFormat = 0;
	uint16 numChannels = 0;
	uint32 sampleRate = 0;
	uint16 bitsPerSample = 0;
	bool8 hasFmt = FALSE;
	bool8 hasData = FALSE;
	uint8 *pcmData = NULL;
	uint32 dataSize = 0;

	uint8 chunkHdr[8];
	while (fread(chunkHdr, 1, 8, fp) == 8) {
		uint32 chunkSize = (uint32)chunkHdr[4] |
		                   ((uint32)chunkHdr[5] << 8) |
		                   ((uint32)chunkHdr[6] << 16) |
		                   ((uint32)chunkHdr[7] << 24);

		if (memcmp(chunkHdr, "fmt ", 4) == 0 && chunkSize >= 16) {
			uint8 fmtBuf[16];
			if (fread(fmtBuf, 1, 16, fp) != 16)
				break;
			audioFormat = (uint16)fmtBuf[0] | ((uint16)fmtBuf[1] << 8);
			numChannels = (uint16)fmtBuf[2] | ((uint16)fmtBuf[3] << 8);
			sampleRate = (uint32)fmtBuf[4] |
			             ((uint32)fmtBuf[5] << 8) |
			             ((uint32)fmtBuf[6] << 16) |
			             ((uint32)fmtBuf[7] << 24);
			bitsPerSample = (uint16)fmtBuf[14] | ((uint16)fmtBuf[15] << 8);
			hasFmt = TRUE;
			if (chunkSize > 16) {
				if (chunkSize - 16 > 64u * 1024u * 1024u || fseek(fp, (long)(chunkSize - 16), SEEK_CUR) != 0)
					break;
			}
		} else if (memcmp(chunkHdr, "data", 4) == 0 && !hasData && chunkSize > 0 && chunkSize <= 64u * 1024u * 1024u) {
			pcmData = new uint8[chunkSize];
			if (!pcmData || fread(pcmData, 1, chunkSize, fp) != chunkSize) {
				delete[] pcmData;
				pcmData = NULL;
				break;
			}
			dataSize = chunkSize;
			hasData = TRUE;
		} else {
			if (chunkSize > 64u * 1024u * 1024u || fseek(fp, (long)chunkSize, SEEK_CUR) != 0)
				break;
		}

		if (chunkSize & 1u) {
			if (fseek(fp, 1L, SEEK_CUR) != 0)
				break;
		}

		if (hasFmt && hasData)
			break;
	}
	fclose(fp);

	if (!hasFmt || !hasData || !pcmData || audioFormat != 1 || bitsPerSample != 16 || sampleRate == 0) {
		delete[] pcmData;
		return FALSE;
	}

	ALenum format = AL_NONE;
	void *uploadData = pcmData;
	ALsizei uploadSize = (ALsizei)dataSize;
	int16 *monoMix = NULL;

	if (numChannels == 1) {
		format = AL_FORMAT_MONO16;
	} else if (numChannels == 2 && dataSize >= 4) {
		uint32 frames = dataSize / 4;
		monoMix = new int16[frames];
		if (!monoMix) {
			delete[] pcmData;
			return FALSE;
		}
		int16 *stereo = (int16 *)pcmData;
		for (uint32 i = 0; i < frames; i++) {
			int32 sum = (int32)stereo[i * 2] + (int32)stereo[i * 2 + 1];
			monoMix[i] = (int16)(sum >> 1);
		}
		format = AL_FORMAT_MONO16;
		uploadData = monoMix;
		uploadSize = (ALsizei)(frames * sizeof(int16));
	} else {
		delete[] pcmData;
		return FALSE;
	}

	alGetError();
	ALuint buf = AL_NONE;
	alGenBuffers(1, &buf);
	if (alGetError() != AL_NO_ERROR || buf == AL_NONE) {
		delete[] monoMix;
		delete[] pcmData;
		return FALSE;
	}

	alBufferData(buf, format, uploadData, uploadSize, (ALsizei)sampleRate);
	delete[] monoMix;
	delete[] pcmData;

	if (alGetError() != AL_NO_ERROR) {
		alDeleteBuffers(1, &buf);
		return FALSE;
	}

	*outBuf = buf;
	return TRUE;
}

static bool
InitCustomWeaponShotSources()
{
	if (s_weaponShotSourcesTried)
		return s_weaponShotSources[0] != AL_NONE;

	s_weaponShotSourcesTried = true;
	alGetError();
	alGenSources(ARRAY_SIZE(s_weaponShotSources), s_weaponShotSources);
	bool ready = alGetError() == AL_NO_ERROR;
	if (ready) {
		for (ALuint source : s_weaponShotSources) {
			alSourcei(source, AL_SOURCE_RELATIVE, AL_TRUE);
			alSourcei(source, AL_LOOPING, AL_FALSE);
			alSourcef(source, AL_REFERENCE_DISTANCE, 8.0f);
			alSourcef(source, AL_ROLLOFF_FACTOR, 1.0f);
			alSourcef(source, AL_MAX_DISTANCE, CUSTOM_WEAPON_SHOT_MAX_DISTANCE);
		}
		ready = alGetError() == AL_NO_ERROR;
	}
	if (!ready) {
		for (ALuint &source : s_weaponShotSources) {
			if (source != AL_NONE && alIsSource(source))
				alDeleteSources(1, &source);
			source = AL_NONE;
		}
	}
	return ready;
}

bool8
cSampleManager::PlayCustomWeaponShotAudio(int32 weaponType, float x, float y, float z, bool playerShot, float pitchScale, float mixGain)
{
	if (!ALContext || alcGetCurrentContext() != ALContext)
		return FALSE;
	if (s_bDigitalHandleReleased || CTimer::GetIsPaused() ||
		SQR(x) + SQR(y) + SQR(z) > SQR(CUSTOM_WEAPON_SHOT_MAX_DISTANCE))
		return TRUE;

	CustomWeaponShot *shot = nil;
	for (CustomWeaponShot &entry : s_customWeaponShots) {
		if (entry.weaponType == weaponType) {
			shot = &entry;
			break;
		}
	}
	if (!shot)
		return FALSE;

	if (!shot->triedLoad) {
		shot->triedLoad = true;
		LoadPcmWavToALBuffer(shot->path, &shot->buffer);
	}
	if (shot->buffer == AL_NONE || !InitCustomWeaponShotSources())
		return FALSE;

	alGetError();
	uint32 slot = 0;
	for (uint32 i = 0; i < ARRAY_SIZE(s_weaponShotSources); ++i) {
		ALint state = AL_PLAYING;
		alGetSourcei(s_weaponShotSources[i], AL_SOURCE_STATE, &state);
		if (state == AL_STOPPED || state == AL_INITIAL) {
			slot = i;
			break;
		}
		if (s_weaponShotStarted[i] < s_weaponShotStarted[slot])
			slot = i;
	}

	const ALuint source = s_weaponShotSources[slot];
	const float masterGain = float(m_nEffectsVolume) * float(m_nEffectsFadeVolume) / SQR(float(MAX_VOLUME));
	s_weaponShotPitch = 1664525u * s_weaponShotPitch + 1013904223u;
	const float pitchNoise = float(s_weaponShotPitch >> 8) * (2.0f / 16777216.0f) - 1.0f;
	alSourceStop(source);
	alSourcei(source, AL_BUFFER, shot->buffer);
	alSource3f(source, AL_POSITION, -x, y, z);
	const float baseGain = shot->gain * mixGain * (playerShot ? 1.35f : 1.0f);
	alSourcef(source, AL_GAIN, baseGain * masterGain);
	alSourcef(source, AL_PITCH, Max(0.01f, pitchScale) * (1.0f + shot->pitchJitter * pitchNoise));
	if (alGetError() != AL_NO_ERROR)
		return FALSE;

	alSourcePlay(source);
	if (alGetError() != AL_NO_ERROR)
		return FALSE;

	s_weaponShotBaseGains[slot] = baseGain;
	s_weaponShotStarted[slot] = ++s_weaponShotSerial;
	return TRUE;
}

void
cSampleManager::StopCustomWeaponAudio(bool8 releaseResources)
{
	const bool hasContext = ALContext && alcGetCurrentContext() == ALContext;
	for (ALuint &source : s_weaponShotSources) {
		if (hasContext && source != AL_NONE) {
			alSourceStop(source);
			if (releaseResources)
				alDeleteSources(1, &source);
		}
		if (releaseResources)
			source = AL_NONE;
	}
	if (releaseResources) {
		memset(s_weaponShotStarted, 0, sizeof(s_weaponShotStarted));
		s_weaponShotSerial = 0;
		for (CustomWeaponShot &shot : s_customWeaponShots) {
			if (hasContext && shot.buffer != AL_NONE)
				alDeleteBuffers(1, &shot.buffer);
			shot.buffer = AL_NONE;
			shot.triedLoad = false;
		}
		s_weaponShotSourcesTried = false;
	}
}

#ifdef JET_ENGINE_SFX
#define MAX_JET_AUDIO_SLOTS 4

struct JetEngineAudioSlot
{
	ALuint alCruiseBuf;
	ALuint alCruiseSrc;
	ALuint alAbBuf;
	ALuint alAbSrc;
	bool8  bStructInit;
	bool8  bTriedInit;
	bool8  bReady;
	bool8  bActiveSources;
	float  fSmoothCruiseGain;
	float  fSmoothAbGain;
	float  fSmoothCruisePitch;
	float  fSmoothAbPitch;
	char   szCruiseWav[64];
	char   szAbWav[64];
};

static JetEngineAudioSlot s_jetSlots[MAX_JET_AUDIO_SLOTS];

static JetEngineAudioSlot &
GetJetAudioSlot(int32 slotIdx)
{
	int32 idx = Clamp(slotIdx, 0, MAX_JET_AUDIO_SLOTS - 1);
	JetEngineAudioSlot &s = s_jetSlots[idx];
	if (!s.bStructInit) {
		memset(&s, 0, sizeof(s));
		s.alCruiseBuf = AL_NONE;
		s.alCruiseSrc = AL_NONE;
		s.alAbBuf = AL_NONE;
		s.alAbSrc = AL_NONE;
		s.bStructInit = TRUE;
		s.fSmoothCruisePitch = 0.72f;
		s.fSmoothAbPitch = 0.90f;
		strncpy(s.szCruiseWav, "audio/jet_cruise.wav", sizeof(s.szCruiseWav) - 1);
		strncpy(s.szAbWav, "audio/jet_afterburner.wav", sizeof(s.szAbWav) - 1);
	}
	return s;
}

#define JET_ENGINE_BUF_CACHE_CAP 12
struct JetEngineBufCacheEntry
{
	char   path[64];
	ALuint buf;
};
static JetEngineBufCacheEntry s_aJetBufCache[JET_ENGINE_BUF_CACHE_CAP];
static int32 s_nJetBufCacheCount = 0;

static bool
IsSharedJetBuffer(ALuint buf)
{
	if (buf == AL_NONE)
		return false;
	for (int32 i = 0; i < s_nJetBufCacheCount; i++) {
		if (s_aJetBufCache[i].buf == buf)
			return true;
	}
	return false;
}

static ALuint
GetOrLoadSharedJetWavBuffer(const char *path, const char *fallbackPath)
{
	const char *tryPaths[2] = {
		path,
		(fallbackPath && path && strcmp(path, fallbackPath) != 0) ? fallbackPath : nil
	};
	for (int32 p = 0; p < 2; p++) {
		const char *cur = tryPaths[p];
		if (!cur || !cur[0])
			continue;
		for (int32 i = 0; i < s_nJetBufCacheCount; i++) {
			if (strcmp(s_aJetBufCache[i].path, cur) == 0 && s_aJetBufCache[i].buf != AL_NONE)
				return s_aJetBufCache[i].buf;
		}
		ALuint buf = AL_NONE;
		if (LoadPcmWavToALBuffer(cur, &buf) && buf != AL_NONE) {
			if (s_nJetBufCacheCount < JET_ENGINE_BUF_CACHE_CAP) {
				memset(s_aJetBufCache[s_nJetBufCacheCount].path, 0, sizeof(s_aJetBufCache[s_nJetBufCacheCount].path));
				strncpy(s_aJetBufCache[s_nJetBufCacheCount].path, cur, sizeof(s_aJetBufCache[s_nJetBufCacheCount].path) - 1);
				s_aJetBufCache[s_nJetBufCacheCount].buf = buf;
				s_nJetBufCacheCount++;
			}
			return buf;
		}
	}
	return AL_NONE;
}

static void
ReleaseJetSourceKeepSharedBuf(ALuint &src, ALuint &buf)
{
	if (src != AL_NONE) {
		alSourceStop(src);
		alSourcei(src, AL_BUFFER, 0);
		alDeleteSources(1, &src);
		src = AL_NONE;
	}
	if (buf != AL_NONE && !IsSharedJetBuffer(buf))
		alDeleteBuffers(1, &buf);
	buf = AL_NONE;
}

static void
DestroySharedJetBuffers(void)
{
	for (int32 i = 0; i < s_nJetBufCacheCount; i++) {
		if (s_aJetBufCache[i].buf != AL_NONE) {
			alDeleteBuffers(1, &s_aJetBufCache[i].buf);
			s_aJetBufCache[i].buf = AL_NONE;
		}
		s_aJetBufCache[i].path[0] = '\0';
	}
	s_nJetBufCacheCount = 0;
}

static void DestroyJetEngineAudioSlot(int32 slotIdx, bool resetTriedInit);

static bool8
InitJetEngineAudioSlot(int32 slotIdx)
{
	JetEngineAudioSlot &s = GetJetAudioSlot(slotIdx);
	if (s.bTriedInit)
		return s.bReady;
	s.bTriedInit = TRUE;

	if (!_bSampmanInitialised || !ALDevice || !ALContext)
		return FALSE;

	s.alCruiseBuf = GetOrLoadSharedJetWavBuffer(s.szCruiseWav, "audio/jet_cruise.wav");
	if (s.alCruiseBuf == AL_NONE) {
		DestroyJetEngineAudioSlot(slotIdx, false);
		return FALSE;
	}
	s.alAbBuf = GetOrLoadSharedJetWavBuffer(s.szAbWav, "audio/jet_afterburner.wav");
	if (s.alAbBuf == AL_NONE) {
		DestroyJetEngineAudioSlot(slotIdx, false);
		return FALSE;
	}

	alGetError();
	alGenSources(1, &s.alCruiseSrc);
	alGenSources(1, &s.alAbSrc);
	if (alGetError() != AL_NO_ERROR || s.alCruiseSrc == AL_NONE || s.alAbSrc == AL_NONE) {
		DestroyJetEngineAudioSlot(slotIdx, false);
		return FALSE;
	}

	ALuint srcs[2] = { s.alCruiseSrc, s.alAbSrc };
	ALuint bufs[2] = { s.alCruiseBuf, s.alAbBuf };
	for (int32 i = 0; i < 2; i++) {
		alSourcei(srcs[i], AL_BUFFER, (ALint)bufs[i]);
		alSourcei(srcs[i], AL_LOOPING, AL_TRUE);
		alSourcei(srcs[i], AL_SOURCE_RELATIVE, AL_TRUE);
		alSource3f(srcs[i], AL_POSITION, 0.0f, 0.0f, 0.0f);
		alSourcef(srcs[i], AL_REFERENCE_DISTANCE, 22.0f);
		alSourcef(srcs[i], AL_MAX_DISTANCE, 350.0f);
		alSourcef(srcs[i], AL_ROLLOFF_FACTOR, 1.0f);
		alSourcef(srcs[i], AL_MAX_GAIN, 1.0f);
		alSourcef(srcs[i], AL_GAIN, 0.0f);
		alSourcef(srcs[i], AL_PITCH, 1.0f);
	}

	s.bReady = TRUE;
	return TRUE;
}

static void
ReleaseJetAudioPair(ALuint &src, ALuint &buf)
{
	if (src != AL_NONE) {
		alSourceStop(src);
		alSourcei(src, AL_BUFFER, 0);
		alDeleteSources(1, &src);
		src = AL_NONE;
	}
	if (buf != AL_NONE) {
		alDeleteBuffers(1, &buf);
		buf = AL_NONE;
	}
}

static void
ConfigureJetRelativeSource(ALuint src, ALuint buf, bool looping, float refDist)
{
	alSourcei(src, AL_BUFFER, (ALint)buf);
	alSourcei(src, AL_LOOPING, looping ? AL_TRUE : AL_FALSE);
	alSourcei(src, AL_SOURCE_RELATIVE, AL_TRUE);
	alSource3f(src, AL_POSITION, 0.0f, 0.0f, 0.0f);
	alSourcef(src, AL_REFERENCE_DISTANCE, refDist);
	alSourcef(src, AL_MAX_DISTANCE, 350.0f);
	alSourcef(src, AL_ROLLOFF_FACTOR, 1.0f);
	alSourcef(src, AL_MAX_GAIN, 1.0f);
	alSourcef(src, AL_GAIN, 0.0f);
	alSourcef(src, AL_PITCH, 1.0f);
}

static void
DestroyJetEngineAudioSlot(int32 slotIdx, bool resetTriedInit)
{
	JetEngineAudioSlot &s = GetJetAudioSlot(slotIdx);
	ReleaseJetSourceKeepSharedBuf(s.alCruiseSrc, s.alCruiseBuf);
	ReleaseJetSourceKeepSharedBuf(s.alAbSrc, s.alAbBuf);
	s.bReady = FALSE;
	s.bActiveSources = FALSE;
	if (resetTriedInit)
		s.bTriedInit = FALSE;
	s.fSmoothCruiseGain = 0.0f;
	s.fSmoothAbGain = 0.0f;
}

static void
DestroyJetEngineAudio(bool resetTriedInit)
{
	for (int32 i = 0; i < MAX_JET_AUDIO_SLOTS; i++)
		DestroyJetEngineAudioSlot(i, resetTriedInit);
	DestroySharedJetBuffers();
}

static void
ApplyJetSourceParams(ALuint src, float gain, float pitch, float x, float y, float z, bool activePlay)
{
	if (src == AL_NONE)
		return;
	ALint state = AL_INITIAL;
	alGetSourcei(src, AL_SOURCE_STATE, &state);
	if (activePlay && gain > 0.002f) {
		alSource3f(src, AL_POSITION, -x, y, z);
		alSourcef(src, AL_PITCH, pitch);
		alSourcef(src, AL_GAIN, gain);
		if (state != AL_PLAYING)
			alSourcePlay(src);
	} else {
		alSourcef(src, AL_GAIN, 0.0f);
		if (state == AL_PLAYING)
			alSourcePause(src);
	}
}

void
cSampleManager::StopJetEngineAudio(int32 slotIdx)
{
	JetEngineAudioSlot &s = GetJetAudioSlot(slotIdx);
	s.fSmoothCruiseGain = 0.0f;
	s.fSmoothAbGain = 0.0f;
	if (!s.bReady || !s.bActiveSources)
		return;
	ApplyJetSourceParams(s.alCruiseSrc, 0.0f, s.fSmoothCruisePitch, 0.0f, 0.0f, 0.0f, false);
	ApplyJetSourceParams(s.alAbSrc, 0.0f, s.fSmoothAbPitch, 0.0f, 0.0f, 0.0f, false);
	s.bActiveSources = FALSE;
}

void
cSampleManager::StopJetEngineAudio(void)
{
	for (int32 i = 0; i < MAX_JET_AUDIO_SLOTS; i++)
		StopJetEngineAudio(i);
}

void
cSampleManager::SetJetEngineAudioPaths(int32 slotIdx, const char *cruiseWav, const char *abWav)
{
	JetEngineAudioSlot &s = GetJetAudioSlot(slotIdx);
	const char *wantCruise = (cruiseWav && cruiseWav[0]) ? cruiseWav : "audio/jet_cruise.wav";
	const char *wantAb = (abWav && abWav[0]) ? abWav : "audio/jet_afterburner.wav";
	if (strcmp(s.szCruiseWav, wantCruise) != 0 || strcmp(s.szAbWav, wantAb) != 0) {
		DestroyJetEngineAudioSlot(slotIdx, true);
		memset(s.szCruiseWav, 0, sizeof(s.szCruiseWav));
		memset(s.szAbWav, 0, sizeof(s.szAbWav));
		strncpy(s.szCruiseWav, wantCruise, sizeof(s.szCruiseWav) - 1);
		strncpy(s.szAbWav, wantAb, sizeof(s.szAbWav) - 1);
	}
}

void
cSampleManager::UpdateJetEngineAudio(int32 slotIdx, float throttle, float cruiseRatio, float abRatio, float speedNorm, float camRelX, float camRelY, float camRelZ, bool isInteriorView, float waterDamp)
{
	if (!_bSampmanInitialised || !InitJetEngineAudioSlot(slotIdx))
		return;

	JetEngineAudioSlot &s = GetJetAudioSlot(slotIdx);
	float masterScale = (float(m_nEffectsVolume) / float(MAX_VOLUME)) * (float(m_nEffectsFadeVolume) / float(MAX_VOLUME));
	if (MusicManager.GetMusicMode() == MUSICMODE_CUTSCENE) {
		if (MusicManager.GetCurrentTrack() == STREAMED_SOUND_CUTSCENE_FINALE)
			masterScale = 0.0f;
		else
			masterScale *= 0.25f;
	}
	masterScale *= Clamp(waterDamp, 0.0f, 1.0f);

	if (masterScale <= 0.001f) {
		StopJetEngineAudio(slotIdx);
		return;
	}

	float tCruise = Clamp(cruiseRatio, 0.0f, 1.0f);
	float tAbRaw = Clamp(abRatio, 0.0f, 1.0f);
	float tAb = tAbRaw * tAbRaw * (3.0f - 2.0f * tAbRaw);
	float tSpd = Clamp(speedNorm, 0.0f, 1.0f);
	float interiorGain = isInteriorView ? 0.78f : 1.0f;

	float targetCruisePitch = 0.62f + 0.44f * tCruise + 0.14f * tSpd + 0.06f * tAb;
	float targetAbPitch = 0.86f + 0.18f * tAb + 0.10f * tSpd;
	float targetCruiseGain = (0.20f + 0.56f * tCruise + 0.06f * tSpd - 0.14f * tAb) * interiorGain * masterScale;
	if (throttle <= 0.01f && tSpd <= 0.02f)
		targetCruiseGain *= 0.75f;
	float targetAbGain = (0.95f * tAb) * (isInteriorView ? 0.85f : 1.0f) * masterScale;

	float dt = Clamp(CTimer::GetTimeStep(), 0.0f, 3.0f);
	float pitchAlpha = 1.0f - Pow(1.0f - 0.16f, dt);
	float cruiseGainAlpha = 1.0f - Pow(1.0f - 0.18f, dt);
	float abBaseAlpha = (targetAbGain > s.fSmoothAbGain) ? 0.22f : 0.12f;
	float abGainAlpha = 1.0f - Pow(1.0f - abBaseAlpha, dt);

	s.fSmoothCruisePitch += (targetCruisePitch - s.fSmoothCruisePitch) * pitchAlpha;
	s.fSmoothAbPitch += (targetAbPitch - s.fSmoothAbPitch) * pitchAlpha;
	s.fSmoothCruiseGain += (targetCruiseGain - s.fSmoothCruiseGain) * cruiseGainAlpha;
	s.fSmoothAbGain += (targetAbGain - s.fSmoothAbGain) * abGainAlpha;

	ApplyJetSourceParams(s.alCruiseSrc, s.fSmoothCruiseGain, s.fSmoothCruisePitch, camRelX, camRelY, camRelZ, true);
	ApplyJetSourceParams(s.alAbSrc, s.fSmoothAbGain, s.fSmoothAbPitch, camRelX, camRelY, camRelZ, s.fSmoothAbGain > 0.003f);
	s.bActiveSources = TRUE;
}

static ALuint s_alVulcanLoopBuf = AL_NONE;
static ALuint s_alVulcanLoopSrc = AL_NONE;
static ALuint s_alVulcanEndBuf  = AL_NONE;
static ALuint s_alVulcanEndSrc  = AL_NONE;
static bool8  s_bVulcanTriedInit = FALSE;
static bool8  s_bVulcanReady     = FALSE;
static bool8  s_bVulcanWasFiring = FALSE;
static bool8  s_bVulcanTailInterior = FALSE;
static bool8  s_bVulcanEndActive = FALSE;
static float  s_fVulcanTailWaterDamp = 1.0f;
static char   s_szVulcanLoopWav[64] = "audio/jet_vulcan_loop.wav";
static char   s_szVulcanEndWav[64]  = "audio/jet_vulcan_end.wav";

static void
DestroyJetCannonAudio(bool resetTriedInit)
{
	ReleaseJetAudioPair(s_alVulcanLoopSrc, s_alVulcanLoopBuf);
	ReleaseJetAudioPair(s_alVulcanEndSrc, s_alVulcanEndBuf);
	s_bVulcanReady = FALSE;
	s_bVulcanWasFiring = FALSE;
	s_bVulcanEndActive = FALSE;
	if (resetTriedInit)
		s_bVulcanTriedInit = FALSE;
}

static bool8
InitJetCannonAudio(void)
{
	if (s_bVulcanTriedInit)
		return s_bVulcanReady;
	s_bVulcanTriedInit = TRUE;

	if (!_bSampmanInitialised || !ALDevice || !ALContext)
		return FALSE;

	if (!LoadPcmWavToALBuffer(s_szVulcanLoopWav, &s_alVulcanLoopBuf)) {
		if (strcmp(s_szVulcanLoopWav, "audio/jet_vulcan_loop.wav") == 0 ||
		    !LoadPcmWavToALBuffer("audio/jet_vulcan_loop.wav", &s_alVulcanLoopBuf)) {
			DestroyJetCannonAudio(false);
			return FALSE;
		}
	}
	if (!LoadPcmWavToALBuffer(s_szVulcanEndWav, &s_alVulcanEndBuf)) {
		if (strcmp(s_szVulcanEndWav, "audio/jet_vulcan_end.wav") != 0)
			LoadPcmWavToALBuffer("audio/jet_vulcan_end.wav", &s_alVulcanEndBuf);
	}

	alGetError();
	alGenSources(1, &s_alVulcanLoopSrc);
	if (alGetError() != AL_NO_ERROR || s_alVulcanLoopSrc == AL_NONE) {
		DestroyJetCannonAudio(false);
		return FALSE;
	}
	ConfigureJetRelativeSource(s_alVulcanLoopSrc, s_alVulcanLoopBuf, true, 25.0f);

	if (s_alVulcanEndBuf != AL_NONE) {
		alGenSources(1, &s_alVulcanEndSrc);
		if (alGetError() == AL_NO_ERROR && s_alVulcanEndSrc != AL_NONE)
			ConfigureJetRelativeSource(s_alVulcanEndSrc, s_alVulcanEndBuf, false, 25.0f);
	}

	s_bVulcanReady = TRUE;
	return TRUE;
}

void
cSampleManager::SetJetCannonAudioPaths(const char *loopWav, const char *endWav)
{
	const char *wantLoop = (loopWav && loopWav[0]) ? loopWav : "audio/jet_vulcan_loop.wav";
	const char *wantEnd  = (endWav  && endWav[0])  ? endWav  : "audio/jet_vulcan_end.wav";
	if (strcmp(s_szVulcanLoopWav, wantLoop) != 0 || strcmp(s_szVulcanEndWav, wantEnd) != 0) {
		DestroyJetCannonAudio(true);
		memset(s_szVulcanLoopWav, 0, sizeof(s_szVulcanLoopWav));
		memset(s_szVulcanEndWav, 0, sizeof(s_szVulcanEndWav));
		strncpy(s_szVulcanLoopWav, wantLoop, sizeof(s_szVulcanLoopWav) - 1);
		strncpy(s_szVulcanEndWav, wantEnd, sizeof(s_szVulcanEndWav) - 1);
	}
}

void
cSampleManager::StopJetCannonAudio(bool playSpinDown)
{
	if (!s_bVulcanReady || !s_bVulcanWasFiring) {
		if (!playSpinDown && s_bVulcanReady && s_bVulcanEndActive && s_alVulcanEndSrc != AL_NONE) {
			alSourceStop(s_alVulcanEndSrc);
			s_bVulcanEndActive = FALSE;
		}
		s_bVulcanWasFiring = FALSE;
		return;
	}
	if (s_alVulcanLoopSrc != AL_NONE) {
		ALint st = AL_INITIAL;
		alGetSourcei(s_alVulcanLoopSrc, AL_SOURCE_STATE, &st);
		if (st == AL_PLAYING)
			alSourceStop(s_alVulcanLoopSrc);
	}
	if (playSpinDown && s_alVulcanEndSrc != AL_NONE) {
		float masterScale = (float(m_nEffectsVolume) / float(MAX_VOLUME)) * (float(m_nEffectsFadeVolume) / float(MAX_VOLUME)) * s_fVulcanTailWaterDamp;
		float tailScale = (s_bVulcanTailInterior ? 0.82f : 0.96f) * masterScale;
		if (tailScale > 0.01f) {
			alSourcef(s_alVulcanEndSrc, AL_GAIN, 0.88f * tailScale);
			alSourcef(s_alVulcanEndSrc, AL_PITCH, 1.0f);
			alSourceRewind(s_alVulcanEndSrc);
			alSourcePlay(s_alVulcanEndSrc);
			s_bVulcanEndActive = TRUE;
		}
	} else if (!playSpinDown && s_alVulcanEndSrc != AL_NONE && s_bVulcanEndActive) {
		alSourceStop(s_alVulcanEndSrc);
		s_bVulcanEndActive = FALSE;
	}
	s_bVulcanWasFiring = FALSE;
}

void
cSampleManager::UpdateJetCannonAudio(bool isFiring, float speedNorm, float camRelX, float camRelY, float camRelZ, bool isInteriorView, float waterDamp)
{
	if (!_bSampmanInitialised || !InitJetCannonAudio())
		return;

	float clampedWater = Clamp(waterDamp, 0.0f, 1.0f);
	float masterScale = (float(m_nEffectsVolume) / float(MAX_VOLUME)) * (float(m_nEffectsFadeVolume) / float(MAX_VOLUME)) * clampedWater;
	if (!isFiring || masterScale <= 0.002f) {
		if (s_bVulcanWasFiring && s_alVulcanEndSrc != AL_NONE)
			alSource3f(s_alVulcanEndSrc, AL_POSITION, -camRelX, camRelY, camRelZ);
		s_bVulcanTailInterior = isInteriorView ? TRUE : FALSE;
		s_fVulcanTailWaterDamp = clampedWater;
		StopJetCannonAudio(masterScale > 0.002f);
		return;
	}

	if (s_alVulcanEndSrc != AL_NONE && !s_bVulcanWasFiring && s_bVulcanEndActive) {
		alSourceStop(s_alVulcanEndSrc);
		s_bVulcanEndActive = FALSE;
	}

	float gain  = (isInteriorView ? 0.82f : 0.96f) * masterScale;
	float pitch = 0.99f + 0.04f * Clamp(speedNorm, 0.0f, 1.0f);

	alSource3f(s_alVulcanLoopSrc, AL_POSITION, -camRelX, camRelY, camRelZ);
	if (s_alVulcanEndSrc != AL_NONE)
		alSource3f(s_alVulcanEndSrc, AL_POSITION, -camRelX, camRelY, camRelZ);
	alSourcef(s_alVulcanLoopSrc, AL_GAIN, gain);
	alSourcef(s_alVulcanLoopSrc, AL_PITCH, pitch);

	ALint state = AL_INITIAL;
	alGetSourcei(s_alVulcanLoopSrc, AL_SOURCE_STATE, &state);
	if (state != AL_PLAYING)
		alSourcePlay(s_alVulcanLoopSrc);

	s_bVulcanTailInterior = isInteriorView ? TRUE : FALSE;
	s_fVulcanTailWaterDamp = clampedWater;
	s_bVulcanWasFiring = TRUE;
}

static ALuint s_alRwrLockBuf      = AL_NONE;
static ALuint s_alRwrMissileBuf   = AL_NONE;
static ALuint s_alVoiceLockBuf    = AL_NONE;
static ALuint s_alVoiceMissileBuf = AL_NONE;
static ALuint s_alFlareDispBuf    = AL_NONE;

static ALuint s_alRwrToneSrc      = AL_NONE;
static ALuint s_alRwrVoiceSrc     = AL_NONE;
static ALuint s_alFlareDispSrc    = AL_NONE;
static bool8  s_bRwrAudioTried    = FALSE;
static bool8  s_bRwrAudioReady    = FALSE;
static bool8  s_bRwrAnyActive     = FALSE;
static bool8  s_bRwrSourcesPaused = FALSE;
static int32  s_nCurRwrToneMode   = 0; // 0 = off, 1 = lock loop, 2 = missile loop

static char s_szRwrLockWav[64]         = "audio/rwr_lock_loop.wav";
static char s_szRwrMissileWav[64]      = "audio/rwr_missile_loop.wav";
static char s_szRwrVoiceLockWav[64]    = "audio/rwr_voice_lock.wav";
static char s_szRwrVoiceMissileWav[64] = "audio/rwr_voice_missile.wav";
static char s_szFlareAudioWav[64]      = "audio/jet_flare_dispense.wav";

static void
ReleaseJetRwrSource(ALuint &src)
{
	if (src != AL_NONE) {
		alSourceStop(src);
		alSourcei(src, AL_BUFFER, 0);
		alDeleteSources(1, &src);
		src = AL_NONE;
	}
}

static void
DestroyJetRwrAudio(bool resetTriedInit)
{
	ReleaseJetRwrSource(s_alRwrToneSrc);
	ReleaseJetRwrSource(s_alRwrVoiceSrc);
	ReleaseJetRwrSource(s_alFlareDispSrc);
	ALuint *bufs[5] = { &s_alRwrLockBuf, &s_alRwrMissileBuf, &s_alVoiceLockBuf, &s_alVoiceMissileBuf, &s_alFlareDispBuf };
	for (int32 i = 0; i < 5; i++) {
		if (*bufs[i] != AL_NONE) {
			alDeleteBuffers(1, bufs[i]);
			*bufs[i] = AL_NONE;
		}
	}
	s_bRwrAudioReady  = FALSE;
	s_bRwrAnyActive   = FALSE;
	s_bRwrSourcesPaused = FALSE;
	s_nCurRwrToneMode = 0;
	if (resetTriedInit)
		s_bRwrAudioTried = FALSE;
}

static bool8
InitJetRwrAudio(void)
{
	if (s_bRwrAudioTried)
		return s_bRwrAudioReady;
	s_bRwrAudioTried = TRUE;

	if (!_bSampmanInitialised || !ALDevice || !ALContext)
		return FALSE;

	LoadPcmWavToALBuffer(s_szRwrLockWav,         &s_alRwrLockBuf);
	LoadPcmWavToALBuffer(s_szRwrMissileWav,      &s_alRwrMissileBuf);
	LoadPcmWavToALBuffer(s_szRwrVoiceLockWav,    &s_alVoiceLockBuf);
	LoadPcmWavToALBuffer(s_szRwrVoiceMissileWav, &s_alVoiceMissileBuf);
	LoadPcmWavToALBuffer(s_szFlareAudioWav,      &s_alFlareDispBuf);

	alGetError();
	alGenSources(1, &s_alRwrToneSrc);
	alGenSources(1, &s_alRwrVoiceSrc);
	alGenSources(1, &s_alFlareDispSrc);
	if (alGetError() != AL_NO_ERROR || s_alRwrToneSrc == AL_NONE || s_alRwrVoiceSrc == AL_NONE) {
		DestroyJetRwrAudio(false);
		return FALSE;
	}

	// Head-relative 2D cockpit headset sources (zero 3D attenuation)
	ALuint headSrcs[3] = { s_alRwrToneSrc, s_alRwrVoiceSrc, s_alFlareDispSrc };
	for (int32 i = 0; i < 3; i++) {
		if (headSrcs[i] == AL_NONE)
			continue;
		alSourcei(headSrcs[i], AL_SOURCE_RELATIVE, AL_TRUE);
		alSource3f(headSrcs[i], AL_POSITION, 0.0f, 0.0f, 0.0f);
		alSourcef(headSrcs[i], AL_ROLLOFF_FACTOR, 0.0f);
		alSourcef(headSrcs[i], AL_MAX_GAIN, 1.0f);
		alSourcef(headSrcs[i], AL_GAIN, 0.0f);
		alSourcef(headSrcs[i], AL_PITCH, 1.0f);
	}
	if (s_alFlareDispSrc != AL_NONE && s_alFlareDispBuf != AL_NONE) {
		alSourcei(s_alFlareDispSrc, AL_BUFFER, (ALint)s_alFlareDispBuf);
		alSourcei(s_alFlareDispSrc, AL_LOOPING, AL_FALSE);
	}

	s_bRwrAudioReady = TRUE;
	return TRUE;
}

void
cSampleManager::SetJetRwrAudioPaths(const char *lockWav, const char *missileWav,
                                    const char *voiceLockWav, const char *voiceMissileWav, const char *flareWav)
{
	const char *wantLock     = (lockWav && lockWav[0]) ? lockWav : "audio/rwr_lock_loop.wav";
	const char *wantMissile  = (missileWav && missileWav[0]) ? missileWav : "audio/rwr_missile_loop.wav";
	const char *wantVLock    = (voiceLockWav && voiceLockWav[0]) ? voiceLockWav : "audio/rwr_voice_lock.wav";
	const char *wantVMissile = (voiceMissileWav && voiceMissileWav[0]) ? voiceMissileWav : "audio/rwr_voice_missile.wav";
	const char *wantFlare    = (flareWav && flareWav[0]) ? flareWav : "audio/jet_flare_dispense.wav";

	if (strcmp(s_szRwrLockWav, wantLock) != 0 ||
	    strcmp(s_szRwrMissileWav, wantMissile) != 0 ||
	    strcmp(s_szRwrVoiceLockWav, wantVLock) != 0 ||
	    strcmp(s_szRwrVoiceMissileWav, wantVMissile) != 0 ||
	    strcmp(s_szFlareAudioWav, wantFlare) != 0) {
		DestroyJetRwrAudio(true);
		memset(s_szRwrLockWav, 0, sizeof(s_szRwrLockWav));
		memset(s_szRwrMissileWav, 0, sizeof(s_szRwrMissileWav));
		memset(s_szRwrVoiceLockWav, 0, sizeof(s_szRwrVoiceLockWav));
		memset(s_szRwrVoiceMissileWav, 0, sizeof(s_szRwrVoiceMissileWav));
		memset(s_szFlareAudioWav, 0, sizeof(s_szFlareAudioWav));
		strncpy(s_szRwrLockWav, wantLock, sizeof(s_szRwrLockWav) - 1);
		strncpy(s_szRwrMissileWav, wantMissile, sizeof(s_szRwrMissileWav) - 1);
		strncpy(s_szRwrVoiceLockWav, wantVLock, sizeof(s_szRwrVoiceLockWav) - 1);
		strncpy(s_szRwrVoiceMissileWav, wantVMissile, sizeof(s_szRwrVoiceMissileWav) - 1);
		strncpy(s_szFlareAudioWav, wantFlare, sizeof(s_szFlareAudioWav) - 1);
	}
}

static void
StopOrPauseALSource(ALuint src, bool bPauseOnly)
{
	if (src == AL_NONE)
		return;
	if (bPauseOnly) {
		ALint st = AL_STOPPED;
		alGetSourcei(src, AL_SOURCE_STATE, &st);
		if (st == AL_PLAYING)
			alSourcePause(src);
	} else {
		alSourceStop(src);
	}
}

void
cSampleManager::StopJetRwrAudio(bool bPauseOnly)
{
	if (!s_bRwrAudioReady || !s_bRwrAnyActive)
		return;
	if (bPauseOnly && s_bRwrSourcesPaused)
		return;
	StopOrPauseALSource(s_alRwrToneSrc, bPauseOnly);
	StopOrPauseALSource(s_alRwrVoiceSrc, bPauseOnly);
	StopOrPauseALSource(s_alFlareDispSrc, bPauseOnly);
	if (bPauseOnly) {
		s_bRwrSourcesPaused = TRUE;
	} else {
		s_bRwrAnyActive = FALSE;
		s_bRwrSourcesPaused = FALSE;
		s_nCurRwrToneMode = 0;
	}
}

void
cSampleManager::PlayJetFlareDispenseAudio(void)
{
	if (!_bSampmanInitialised || !InitJetRwrAudio())
		return;
	if (s_alFlareDispSrc == AL_NONE || s_alFlareDispBuf == AL_NONE)
		return;
	float masterScale = (float(m_nEffectsVolume) / float(MAX_VOLUME)) * (float(m_nEffectsFadeVolume) / float(MAX_VOLUME));
	if (masterScale <= 0.005f)
		return;
	alSourceStop(s_alFlareDispSrc);
	alSourcef(s_alFlareDispSrc, AL_GAIN, 0.90f * masterScale);
	alSourcef(s_alFlareDispSrc, AL_PITCH, CGeneral::GetRandomNumberInRange(0.96f, 1.04f));
	alSourcePlay(s_alFlareDispSrc);
	s_bRwrAnyActive = TRUE;
	s_bRwrSourcesPaused = FALSE;
}

void
cSampleManager::UpdateJetRwrAudio(int32 threatLevel, float missileUrgency01, bool triggerLockVoice, bool triggerMissileVoice)
{
	float masterScale = (float(m_nEffectsVolume) / float(MAX_VOLUME)) * (float(m_nEffectsFadeVolume) / float(MAX_VOLUME));
	if (s_bRwrAudioReady && s_alFlareDispSrc != AL_NONE && s_bRwrSourcesPaused) {
		ALint flareSt = AL_STOPPED;
		alGetSourcei(s_alFlareDispSrc, AL_SOURCE_STATE, &flareSt);
		if (flareSt == AL_PAUSED) {
			if (masterScale <= 0.002f) {
				alSourceStop(s_alFlareDispSrc);
			} else {
				alSourcef(s_alFlareDispSrc, AL_GAIN, 0.90f * masterScale);
				alSourcePlay(s_alFlareDispSrc);
			}
		}
	}
	s_bRwrSourcesPaused = FALSE;
	ALint initVoiceSt = AL_STOPPED;
	if (s_bRwrAudioReady && s_alRwrVoiceSrc != AL_NONE && s_bRwrAnyActive)
		alGetSourcei(s_alRwrVoiceSrc, AL_SOURCE_STATE, &initVoiceSt);
	if (threatLevel <= 0 && !triggerLockVoice && !triggerMissileVoice && s_nCurRwrToneMode == 0 && initVoiceSt != AL_PAUSED)
		return;
	if (!_bSampmanInitialised || !InitJetRwrAudio())
		return;
	s_bRwrAnyActive = TRUE;

	if (masterScale <= 0.002f || threatLevel <= 0) {
		if (s_alRwrToneSrc != AL_NONE && s_nCurRwrToneMode != 0)
			alSourceStop(s_alRwrToneSrc);
		s_nCurRwrToneMode = 0;
		if (masterScale <= 0.002f) {
			if (s_alRwrVoiceSrc != AL_NONE && initVoiceSt == AL_PAUSED)
				alSourceStop(s_alRwrVoiceSrc);
			return;
		}
	}

	ALint voiceState = AL_STOPPED;
	if (s_alRwrVoiceSrc != AL_NONE)
		alGetSourcei(s_alRwrVoiceSrc, AL_SOURCE_STATE, &voiceState);
	if (!triggerMissileVoice && voiceState == AL_PAUSED) {
		alSourcePlay(s_alRwrVoiceSrc);
		voiceState = AL_PLAYING;
	}

	if (triggerMissileVoice && s_alVoiceMissileBuf != AL_NONE && s_alRwrVoiceSrc != AL_NONE) {
		alSourceStop(s_alRwrVoiceSrc);
		alSourcei(s_alRwrVoiceSrc, AL_BUFFER, (ALint)s_alVoiceMissileBuf);
		alSourcei(s_alRwrVoiceSrc, AL_LOOPING, AL_FALSE);
		alSourcef(s_alRwrVoiceSrc, AL_GAIN, 0.96f * masterScale);
		alSourcef(s_alRwrVoiceSrc, AL_PITCH, 1.0f);
		alSourcePlay(s_alRwrVoiceSrc);
		voiceState = AL_PLAYING;
	} else if (triggerLockVoice && voiceState != AL_PLAYING && s_alVoiceLockBuf != AL_NONE && s_alRwrVoiceSrc != AL_NONE) {
		alSourceStop(s_alRwrVoiceSrc);
		alSourcei(s_alRwrVoiceSrc, AL_BUFFER, (ALint)s_alVoiceLockBuf);
		alSourcei(s_alRwrVoiceSrc, AL_LOOPING, AL_FALSE);
		alSourcef(s_alRwrVoiceSrc, AL_GAIN, 0.92f * masterScale);
		alSourcef(s_alRwrVoiceSrc, AL_PITCH, 1.0f);
		alSourcePlay(s_alRwrVoiceSrc);
		voiceState = AL_PLAYING;
	}

	float toneDuck = (voiceState == AL_PLAYING) ? 0.65f : 1.0f;

	if (threatLevel == 2 && s_alRwrMissileBuf != AL_NONE) {
		if (s_nCurRwrToneMode != 2) {
			alSourceStop(s_alRwrToneSrc);
			alSourcei(s_alRwrToneSrc, AL_BUFFER, (ALint)s_alRwrMissileBuf);
			alSourcei(s_alRwrToneSrc, AL_LOOPING, AL_TRUE);
			s_nCurRwrToneMode = 2;
		}
		float urg = Clamp(missileUrgency01, 0.0f, 1.0f);
		alSourcef(s_alRwrToneSrc, AL_PITCH, 1.00f + 0.28f * urg);
		alSourcef(s_alRwrToneSrc, AL_GAIN, (0.68f + 0.16f * urg) * toneDuck * masterScale);
		ALint st = AL_INITIAL;
		alGetSourcei(s_alRwrToneSrc, AL_SOURCE_STATE, &st);
		if (st != AL_PLAYING)
			alSourcePlay(s_alRwrToneSrc);
	} else if (threatLevel == 1 && s_alRwrLockBuf != AL_NONE) {
		if (s_nCurRwrToneMode != 1) {
			alSourceStop(s_alRwrToneSrc);
			alSourcei(s_alRwrToneSrc, AL_BUFFER, (ALint)s_alRwrLockBuf);
			alSourcei(s_alRwrToneSrc, AL_LOOPING, AL_TRUE);
			s_nCurRwrToneMode = 1;
		}
		alSourcef(s_alRwrToneSrc, AL_PITCH, 1.0f);
		alSourcef(s_alRwrToneSrc, AL_GAIN, 0.56f * toneDuck * masterScale);
		ALint st = AL_INITIAL;
		alGetSourcei(s_alRwrToneSrc, AL_SOURCE_STATE, &st);
		if (st != AL_PLAYING)
			alSourcePlay(s_alRwrToneSrc);
	}
}

// ============================================================================
// AIM-9 Sidewinder FCS Seeker Audio (growl -> solid lock tone)
// ============================================================================
static ALuint s_alFcsSrc       = AL_NONE;
static ALuint s_alFcsAcqBuf    = AL_NONE;
static ALuint s_alFcsLockBuf   = AL_NONE;
static bool8  s_bFcsTried      = FALSE;
static bool8  s_bFcsReady      = FALSE;
static bool8  s_bFcsPaused     = FALSE;
static int32  s_nCurFcsMode    = 0; // 0=off, 2=acquiring growl, 3=solid lock tone

static void DestroyFcsSeekerAudio(bool releaseBuffers)
{
	const bool hasContext = ALContext && alcGetCurrentContext() == ALContext;
	if (s_alFcsSrc != AL_NONE) {
		if (hasContext) {
			alSourceStop(s_alFcsSrc);
			alSourcei(s_alFcsSrc, AL_BUFFER, 0);
			alDeleteSources(1, &s_alFcsSrc);
		}
		s_alFcsSrc = AL_NONE;
	}
	if (releaseBuffers) {
		if (s_alFcsAcqBuf != AL_NONE) {
			if (hasContext) alDeleteBuffers(1, &s_alFcsAcqBuf);
			s_alFcsAcqBuf = AL_NONE;
		}
		if (s_alFcsLockBuf != AL_NONE) {
			if (hasContext) alDeleteBuffers(1, &s_alFcsLockBuf);
			s_alFcsLockBuf = AL_NONE;
		}
		s_bFcsTried = FALSE;
	}
	s_bFcsReady = FALSE;
	s_bFcsPaused = FALSE;
	s_nCurFcsMode = 0;
}

static bool InitFcsSeekerAudio(void)
{
	if (s_bFcsReady)
		return true;
	if (s_bFcsTried || !ALDevice || !ALContext || alcGetCurrentContext() != ALContext)
		return false;
	s_bFcsTried = TRUE;
	LoadPcmWavToALBuffer("audio/fcs_acquiring_loop.wav", &s_alFcsAcqBuf);
	LoadPcmWavToALBuffer("audio/fcs_locked_loop.wav", &s_alFcsLockBuf);
	if (s_alFcsAcqBuf == AL_NONE || s_alFcsLockBuf == AL_NONE) {
		DestroyFcsSeekerAudio(false);
		return false;
	}
	alGetError();
	alGenSources(1, &s_alFcsSrc);
	if (alGetError() != AL_NO_ERROR || s_alFcsSrc == AL_NONE) {
		s_alFcsSrc = AL_NONE;
		return false;
	}
	alSourcei(s_alFcsSrc, AL_LOOPING, AL_TRUE);
	alSourcei(s_alFcsSrc, AL_SOURCE_RELATIVE, AL_TRUE);
	alSource3f(s_alFcsSrc, AL_POSITION, 0.0f, 0.0f, 0.0f);
	alSourcef(s_alFcsSrc, AL_ROLLOFF_FACTOR, 0.0f);
	alSourcef(s_alFcsSrc, AL_GAIN, 0.0f);
	alSourcef(s_alFcsSrc, AL_PITCH, 1.0f);
	s_bFcsReady = TRUE;
	return true;
}

bool8
cSampleManager::HasFcsSeekerAudio(void)
{
	if (!_bSampmanInitialised)
		return FALSE;
	return InitFcsSeekerAudio() ? TRUE : FALSE;
}

void
cSampleManager::StopFcsSeekerAudio(bool bPauseOnly)
{
	if (!s_bFcsReady || s_alFcsSrc == AL_NONE)
		return;
	if (bPauseOnly && s_bFcsPaused)
		return;
	StopOrPauseALSource(s_alFcsSrc, bPauseOnly);
	if (bPauseOnly) {
		s_bFcsPaused = TRUE;
	} else {
		s_bFcsPaused = FALSE;
		s_nCurFcsMode = 0;
	}
}

void
cSampleManager::UpdateFcsSeekerAudio(int32 lockState, float lockProgress)
{
	if (!_bSampmanInitialised || !ALContext || alcGetCurrentContext() != ALContext)
		return;
	const bool wantTone = (lockState == 2 || lockState == 3);
	if (!wantTone) {
		if (s_nCurFcsMode != 0 || s_bFcsPaused)
			StopFcsSeekerAudio(false);
		return;
	}
	if (!InitFcsSeekerAudio())
		return;
	const float masterScale = (float(m_nEffectsVolume) / float(MAX_VOLUME)) * (float(m_nEffectsFadeVolume) / float(MAX_VOLUME));
	if (masterScale <= 0.002f) {
		StopFcsSeekerAudio(false);
		return;
	}
	s_bFcsPaused = FALSE;
	const float prog = Clamp(lockProgress, 0.0f, 1.0f);
	if (lockState == 3) {
		// Solid AIM-9 lock tone
		if (s_nCurFcsMode != 3) {
			alSourceStop(s_alFcsSrc);
			alSourcei(s_alFcsSrc, AL_BUFFER, (ALint)s_alFcsLockBuf);
			alSourcei(s_alFcsSrc, AL_LOOPING, AL_TRUE);
			s_nCurFcsMode = 3;
		}
		alSourcef(s_alFcsSrc, AL_PITCH, 1.00f);
		alSourcef(s_alFcsSrc, AL_GAIN, 0.58f * masterScale);
	} else {
		// Acquiring growl rises subtly in pitch & urgency as lock completes
		if (s_nCurFcsMode != 2) {
			alSourceStop(s_alFcsSrc);
			alSourcei(s_alFcsSrc, AL_BUFFER, (ALint)s_alFcsAcqBuf);
			alSourcei(s_alFcsSrc, AL_LOOPING, AL_TRUE);
			s_nCurFcsMode = 2;
		}
		alSourcef(s_alFcsSrc, AL_PITCH, 0.94f + 0.24f * prog);
		alSourcef(s_alFcsSrc, AL_GAIN, (0.48f + 0.14f * prog) * masterScale);
	}
	ALint st = AL_INITIAL;
	alGetSourcei(s_alFcsSrc, AL_SOURCE_STATE, &st);
	if (st != AL_PLAYING)
		alSourcePlay(s_alFcsSrc);
}

#define GUARD_COMMS_CACHE_CAP 32
struct GuardCommsBufEntry
{
	char   path[96];
	ALuint buf;
	uint32 lastUsedSeq;
};
static GuardCommsBufEntry s_aGuardCommsBufCache[GUARD_COMMS_CACHE_CAP];
static int32  s_nGuardCommsBufCount = 0;
static uint32 s_nGuardCommsLruSeq   = 0;
static ALuint s_alGuardCommsSrc     = AL_NONE;
static bool8  s_bGuardCommsTried    = FALSE;
static bool8  s_bGuardCommsReady    = FALSE;

static void
DestroyGuardCommsAudio(bool resetTriedInit)
{
	ReleaseJetRwrSource(s_alGuardCommsSrc);
	for (int32 i = 0; i < s_nGuardCommsBufCount; i++) {
		if (s_aGuardCommsBufCache[i].buf != AL_NONE) {
			alDeleteBuffers(1, &s_aGuardCommsBufCache[i].buf);
			s_aGuardCommsBufCache[i].buf = AL_NONE;
		}
		s_aGuardCommsBufCache[i].path[0] = '\0';
		s_aGuardCommsBufCache[i].lastUsedSeq = 0;
	}
	s_nGuardCommsBufCount = 0;
	s_nGuardCommsLruSeq = 0;
	s_bGuardCommsReady = FALSE;
	if (resetTriedInit)
		s_bGuardCommsTried = FALSE;
}

static bool8
InitGuardCommsAudio(void)
{
	if (s_bGuardCommsTried)
		return s_bGuardCommsReady;
	s_bGuardCommsTried = TRUE;

	if (!_bSampmanInitialised || !ALDevice || !ALContext)
		return FALSE;

	alGetError();
	alGenSources(1, &s_alGuardCommsSrc);
	if (alGetError() != AL_NO_ERROR || s_alGuardCommsSrc == AL_NONE) {
		DestroyGuardCommsAudio(false);
		return FALSE;
	}

	alSourcei(s_alGuardCommsSrc, AL_SOURCE_RELATIVE, AL_TRUE);
	alSource3f(s_alGuardCommsSrc, AL_POSITION, 0.0f, 0.0f, 0.0f);
	alSourcef(s_alGuardCommsSrc, AL_ROLLOFF_FACTOR, 0.0f);
	alSourcef(s_alGuardCommsSrc, AL_MAX_GAIN, 1.5f);
	alSourcef(s_alGuardCommsSrc, AL_GAIN, 0.0f);
	alSourcef(s_alGuardCommsSrc, AL_PITCH, 1.0f);
	alSourcei(s_alGuardCommsSrc, AL_LOOPING, AL_FALSE);

	s_bGuardCommsReady = TRUE;
	return TRUE;
}

static ALuint
GetOrLoadGuardCommsBuffer(const char *wavPath)
{
	if (!wavPath || !wavPath[0])
		return AL_NONE;
	for (int32 i = 0; i < s_nGuardCommsBufCount; i++) {
		if (strcmp(s_aGuardCommsBufCache[i].path, wavPath) == 0) {
			s_aGuardCommsBufCache[i].lastUsedSeq = ++s_nGuardCommsLruSeq;
			return s_aGuardCommsBufCache[i].buf;
		}
	}
	ALuint buf = AL_NONE;
	if (!LoadPcmWavToALBuffer(wavPath, &buf) || buf == AL_NONE)
		return AL_NONE;

	int32 slotIdx = s_nGuardCommsBufCount;
	if (slotIdx >= GUARD_COMMS_CACHE_CAP) {
		// Evict least-recently-used entry; detach source first if bound
		slotIdx = 0;
		for (int32 i = 1; i < GUARD_COMMS_CACHE_CAP; i++) {
			if (s_aGuardCommsBufCache[i].lastUsedSeq < s_aGuardCommsBufCache[slotIdx].lastUsedSeq)
				slotIdx = i;
		}
		ALint boundBuf = AL_NONE;
		if (s_alGuardCommsSrc != AL_NONE)
			alGetSourcei(s_alGuardCommsSrc, AL_BUFFER, &boundBuf);
		if ((ALuint)boundBuf == s_aGuardCommsBufCache[slotIdx].buf) {
			alSourceStop(s_alGuardCommsSrc);
			alSourcei(s_alGuardCommsSrc, AL_BUFFER, 0);
		}
		if (s_aGuardCommsBufCache[slotIdx].buf != AL_NONE)
			alDeleteBuffers(1, &s_aGuardCommsBufCache[slotIdx].buf);
	} else {
		s_nGuardCommsBufCount++;
	}
	memset(s_aGuardCommsBufCache[slotIdx].path, 0, sizeof(s_aGuardCommsBufCache[slotIdx].path));
	strncpy(s_aGuardCommsBufCache[slotIdx].path, wavPath, sizeof(s_aGuardCommsBufCache[slotIdx].path) - 1);
	s_aGuardCommsBufCache[slotIdx].buf = buf;
	s_aGuardCommsBufCache[slotIdx].lastUsedSeq = ++s_nGuardCommsLruSeq;
	return buf;
}

bool
cSampleManager::IsGuardCommsRwrBusy(void)
{
	if (!s_bRwrAudioReady)
		return false;
	if (s_nCurRwrToneMode >= 2)
		return true;
	if (s_alRwrVoiceSrc != AL_NONE) {
		ALint st = AL_STOPPED;
		alGetSourcei(s_alRwrVoiceSrc, AL_SOURCE_STATE, &st);
		if (st == AL_PLAYING)
			return true;
	}
	return false;
}

bool
cSampleManager::IsGuardCommsPlaying(void)
{
	if (!s_bGuardCommsReady || s_alGuardCommsSrc == AL_NONE)
		return false;
	ALint st = AL_STOPPED;
	alGetSourcei(s_alGuardCommsSrc, AL_SOURCE_STATE, &st);
	return (st == AL_PLAYING);
}

void
cSampleManager::StopGuardCommsAudio(void)
{
	if (!s_bGuardCommsReady || s_alGuardCommsSrc == AL_NONE)
		return;
	alSourceStop(s_alGuardCommsSrc);
}

bool
cSampleManager::PlayGuardCommsAudio(const char *wavPath, bool allowInterrupt)
{
	if (!_bSampmanInitialised || !InitGuardCommsAudio() || !wavPath || !wavPath[0])
		return false;
	if (s_alGuardCommsSrc == AL_NONE)
		return false;
	float masterScale = (float(m_nEffectsVolume) / float(MAX_VOLUME)) * (float(m_nEffectsFadeVolume) / float(MAX_VOLUME));
	if (masterScale <= 0.005f)
		return false;
	if (!allowInterrupt && IsGuardCommsPlaying())
		return false;

	ALuint buf = GetOrLoadGuardCommsBuffer(wavPath);
	if (buf == AL_NONE)
		return false;

	float duckScale = IsGuardCommsRwrBusy() ? 0.25f : 1.0f;
	alSourceStop(s_alGuardCommsSrc);
	alSourcei(s_alGuardCommsSrc, AL_BUFFER, (ALint)buf);
	alSourcei(s_alGuardCommsSrc, AL_LOOPING, AL_FALSE);
	alSourcef(s_alGuardCommsSrc, AL_GAIN, 1.22f * duckScale * masterScale);
	alSourcef(s_alGuardCommsSrc, AL_PITCH, 1.0f);
	alSourcePlay(s_alGuardCommsSrc);
	return true;
}

void
cSampleManager::UpdateGuardCommsAudio(bool isPaused, bool isInvalid, bool rwrPriorityActive)
{
	if (!s_bGuardCommsReady || s_alGuardCommsSrc == AL_NONE)
		return;
	if (isInvalid) {
		StopGuardCommsAudio();
		return;
	}
	ALint st = AL_STOPPED;
	alGetSourcei(s_alGuardCommsSrc, AL_SOURCE_STATE, &st);
	if (isPaused) {
		if (st == AL_PLAYING)
			alSourcePause(s_alGuardCommsSrc);
		return;
	}
	if (st == AL_PAUSED) {
		alSourcePlay(s_alGuardCommsSrc);
		st = AL_PLAYING;
	}
	if (st != AL_PLAYING)
		return;

	float masterScale = (float(m_nEffectsVolume) / float(MAX_VOLUME)) * (float(m_nEffectsFadeVolume) / float(MAX_VOLUME));
	if (masterScale <= 0.002f) {
		alSourceStop(s_alGuardCommsSrc);
		return;
	}
	bool duck = rwrPriorityActive || IsGuardCommsRwrBusy();
	alSourcef(s_alGuardCommsSrc, AL_GAIN, (duck ? 0.25f : 1.0f) * 1.22f * masterScale);
}
#endif

namespace {
enum {
	GROUND_WAV_CACHE_CAP = 32,
	MAX_GROUND_ENGINE_SLOTS = 4,
	MAX_GROUND_SHOT_SOURCES = 8,
};

struct GroundWavCacheEntry {
	char   path[64];
	ALuint buf;
	bool   triedLoad;
};

struct GroundEngineAudioSlot {
	ALuint alIdleSrc;
	ALuint alHighSrc;
	ALuint alTrackSrc;
	char   szIdleWav[64];
	char   szHighWav[64];
	char   szTrackWav[64];
	float  fSmoothLoad;
	float  fSmoothSpeed;
};

GroundWavCacheEntry s_aGroundWavCache[GROUND_WAV_CACHE_CAP];
GroundEngineAudioSlot s_aGroundEngineSlots[MAX_GROUND_ENGINE_SLOTS];
ALuint s_aGroundShotSources[MAX_GROUND_SHOT_SOURCES];
float  s_aGroundShotBaseGains[MAX_GROUND_SHOT_SOURCES];
uint64 s_aGroundShotStarted[MAX_GROUND_SHOT_SOURCES];
uint64 s_nGroundShotSerial = 0;
bool   s_bGroundShotSourcesTried = false;
uint32 s_nGroundShotPitchRng = 0x51A79B3Du;
ALuint s_alGroundServoSrc = AL_NONE;
char   s_szGroundServoWav[64];
float  s_fGroundServoGain = 0.0f;
float  s_fGroundServoPitch = 1.0f;

ALuint GetOrLoadGroundWavBuffer(const char *path)
{
	if (!_bSampmanInitialised || !ALDevice || !ALContext || alcGetCurrentContext() != ALContext || !path || !path[0])
		return AL_NONE;
	int32 freeSlot = -1;
	for (int32 i = 0; i < GROUND_WAV_CACHE_CAP; ++i) {
		if (!s_aGroundWavCache[i].triedLoad) {
			if (freeSlot < 0) freeSlot = i;
			continue;
		}
		if (CGeneral::faststricmp(s_aGroundWavCache[i].path, path) == 0)
			return s_aGroundWavCache[i].buf;
	}
	if (freeSlot < 0)
		return AL_NONE;
	GroundWavCacheEntry &entry = s_aGroundWavCache[freeSlot];
	memset(entry.path, 0, sizeof(entry.path));
	strncpy(entry.path, path, sizeof(entry.path) - 1);
	entry.buf = AL_NONE;
	entry.triedLoad = true;
	ALuint buf = AL_NONE;
	if (LoadPcmWavToALBuffer(entry.path, &buf) && buf != AL_NONE)
		entry.buf = buf;
	return entry.buf;
}

bool InitGroundShotSources(void)
{
	if (s_bGroundShotSourcesTried)
		return s_aGroundShotSources[0] != AL_NONE;
	s_bGroundShotSourcesTried = true;
	alGetError();
	alGenSources(MAX_GROUND_SHOT_SOURCES, s_aGroundShotSources);
	bool ok = alGetError() == AL_NO_ERROR;
	if (ok) {
		for (ALuint src : s_aGroundShotSources) {
			alSourcei(src, AL_SOURCE_RELATIVE, AL_TRUE);
			alSourcei(src, AL_LOOPING, AL_FALSE);
			alSourcef(src, AL_REFERENCE_DISTANCE, 14.0f);
			alSourcef(src, AL_ROLLOFF_FACTOR, 1.0f);
			alSourcef(src, AL_MAX_DISTANCE, 180.0f);
		}
		ok = alGetError() == AL_NO_ERROR;
	}
	if (!ok) {
		for (ALuint &src : s_aGroundShotSources) {
			if (src != AL_NONE && alIsSource(src))
				alDeleteSources(1, &src);
			src = AL_NONE;
		}
	}
	return ok;
}

bool SyncGroundLoopLayer(ALuint &src, char (&boundPath)[64], const char *wantPath, float refDist, float maxDist)
{
	const char *target = (wantPath && wantPath[0]) ? wantPath : "";
	if (!target[0]) {
		if (src != AL_NONE) {
			alSourceStop(src);
			alSourcei(src, AL_BUFFER, 0);
		}
		boundPath[0] = '\0';
		return false;
	}
	if (boundPath[0] && CGeneral::faststricmp(boundPath, target) == 0 && src != AL_NONE) {
		ALint attached = AL_NONE;
		alGetSourcei(src, AL_BUFFER, &attached);
		if (attached != AL_NONE)
			return true;
	}
	const ALuint buf = GetOrLoadGroundWavBuffer(target);
	if (buf == AL_NONE) {
		if (src != AL_NONE) {
			alSourceStop(src);
			alSourcei(src, AL_BUFFER, 0);
		}
		boundPath[0] = '\0';
		return false;
	}
	if (src == AL_NONE) {
		alGetError();
		alGenSources(1, &src);
		if (alGetError() != AL_NO_ERROR || src == AL_NONE) {
			src = AL_NONE;
			boundPath[0] = '\0';
			return false;
		}
		alSourcei(src, AL_LOOPING, AL_TRUE);
		alSourcei(src, AL_SOURCE_RELATIVE, AL_TRUE);
		alSource3f(src, AL_POSITION, 0.0f, 0.0f, 0.0f);
		alSourcef(src, AL_REFERENCE_DISTANCE, refDist);
		alSourcef(src, AL_MAX_DISTANCE, maxDist);
		alSourcef(src, AL_ROLLOFF_FACTOR, 1.0f);
		alSourcef(src, AL_MAX_GAIN, 1.0f);
		alSourcef(src, AL_GAIN, 0.0f);
		alSourcef(src, AL_PITCH, 1.0f);
	} else {
		alSourceStop(src);
	}
	alGetError();
	alSourcei(src, AL_BUFFER, (ALint)buf);
	if (alGetError() != AL_NO_ERROR) {
		boundPath[0] = '\0';
		return false;
	}
	strncpy(boundPath, target, sizeof(boundPath) - 1);
	boundPath[sizeof(boundPath) - 1] = '\0';
	return true;
}

void ApplyGroundLoopParams(ALuint src, float gain, float pitch, float x, float y, float z, bool activePlay)
{
	if (src == AL_NONE)
		return;
	ALint state = AL_INITIAL;
	alGetSourcei(src, AL_SOURCE_STATE, &state);
	if (activePlay && gain > 0.002f) {
		alSource3f(src, AL_POSITION, -x, y, z);
		alSourcef(src, AL_PITCH, Clamp(pitch, 0.25f, 3.0f));
		alSourcef(src, AL_GAIN, Clamp(gain, 0.0f, 1.5f));
		if (state != AL_PLAYING)
			alSourcePlay(src);
	} else {
		alSourcef(src, AL_GAIN, 0.0f);
		if (state == AL_PLAYING)
			alSourcePause(src);
	}
}

void ReleaseGroundSource(ALuint &src, bool releaseResources, bool hasContext)
{
	if (src == AL_NONE)
		return;
	if (hasContext) {
		alSourceStop(src);
		alSourcef(src, AL_GAIN, 0.0f);
		if (releaseResources) {
			alSourcei(src, AL_BUFFER, 0);
			alDeleteSources(1, &src);
		}
	}
	if (releaseResources)
		src = AL_NONE;
}
}

static void
UpdateGroundAudioEffectsVolume(float masterGain)
{
	for (uint32 i = 0; i < MAX_GROUND_SHOT_SOURCES; ++i) {
		if (s_aGroundShotSources[i] != AL_NONE)
			alSourcef(s_aGroundShotSources[i], AL_GAIN, s_aGroundShotBaseGains[i] * masterGain);
	}
}

bool8
cSampleManager::HasGroundWav(const char *wavPath)
{
	return GetOrLoadGroundWavBuffer(wavPath) != AL_NONE ? TRUE : FALSE;
}

bool8
cSampleManager::HasGroundEngineAudio(const char *idleWav, const char *highWav)
{
	return ((idleWav && idleWav[0] && GetOrLoadGroundWavBuffer(idleWav) != AL_NONE) ||
	        (highWav && highWav[0] && GetOrLoadGroundWavBuffer(highWav) != AL_NONE)) ? TRUE : FALSE;
}

bool8
cSampleManager::PlayGroundOneShotWav(const char *wavPath, float x, float y, float z, bool playerShot, float pitchScale, float mixGain, float maxDistance, float refDistance)
{
	if (!ALContext || alcGetCurrentContext() != ALContext)
		return FALSE;
	const ALuint buf = GetOrLoadGroundWavBuffer(wavPath);
	if (buf == AL_NONE)
		return FALSE;
	const float distLimit = Max(maxDistance, 20.0f);
	if (s_bDigitalHandleReleased || CTimer::GetIsPaused() ||
	    SQR(x) + SQR(y) + SQR(z) > SQR(distLimit))
		return TRUE;
	if (!InitGroundShotSources())
		return FALSE;

	alGetError();
	uint32 slot = 0;
	for (uint32 i = 0; i < MAX_GROUND_SHOT_SOURCES; ++i) {
		ALint state = AL_PLAYING;
		alGetSourcei(s_aGroundShotSources[i], AL_SOURCE_STATE, &state);
		if (state == AL_STOPPED || state == AL_INITIAL) {
			slot = i;
			break;
		}
		if (s_aGroundShotStarted[i] < s_aGroundShotStarted[slot])
			slot = i;
	}
	const ALuint src = s_aGroundShotSources[slot];
	const float masterGain = float(m_nEffectsVolume) * float(m_nEffectsFadeVolume) / SQR(float(MAX_VOLUME));
	s_nGroundShotPitchRng = 1664525u * s_nGroundShotPitchRng + 1013904223u;
	const float jitter = float(s_nGroundShotPitchRng >> 8) * (2.0f / 16777216.0f) - 1.0f;
	const float baseGain = Clamp(mixGain, 0.0f, 1.5f) * (playerShot ? 1.15f : 0.95f);
	alSourceStop(src);
	alSourcei(src, AL_BUFFER, (ALint)buf);
	alSourcef(src, AL_REFERENCE_DISTANCE, Clamp(refDistance, 1.0f, distLimit));
	alSourcef(src, AL_MAX_DISTANCE, distLimit);
	alSource3f(src, AL_POSITION, -x, y, z);
	alSourcef(src, AL_GAIN, baseGain * masterGain);
	alSourcef(src, AL_PITCH, Clamp(Max(0.01f, pitchScale) * (1.0f + 0.025f * jitter), 0.25f, 3.0f));
	if (alGetError() != AL_NO_ERROR)
		return FALSE;
	alSourcePlay(src);
	if (alGetError() != AL_NO_ERROR)
		return FALSE;
	s_aGroundShotBaseGains[slot] = baseGain;
	s_aGroundShotStarted[slot] = ++s_nGroundShotSerial;
	return TRUE;
}

bool8
cSampleManager::UpdateGroundEngineAudio(int32 slotIdx, const char *idleWav, const char *highWav, const char *trackWav, float load01, float speed01, bool onGround, float camRelX, float camRelY, float camRelZ, bool isInteriorView, float waterDamp)
{
	if (!_bSampmanInitialised || !ALContext || alcGetCurrentContext() != ALContext ||
	    s_bDigitalHandleReleased || slotIdx < 0 || slotIdx >= MAX_GROUND_ENGINE_SLOTS)
		return FALSE;

	float masterScale = (float(m_nEffectsVolume) / float(MAX_VOLUME)) * (float(m_nEffectsFadeVolume) / float(MAX_VOLUME));
	if (MusicManager.GetMusicMode() == MUSICMODE_CUTSCENE) {
		if (MusicManager.GetCurrentTrack() == STREAMED_SOUND_CUTSCENE_FINALE)
			masterScale = 0.0f;
		else
			masterScale *= 0.25f;
	}
	masterScale *= Clamp(waterDamp, 0.0f, 1.0f);
	if (masterScale <= 0.001f) {
		StopGroundEngineAudio(slotIdx);
		return FALSE;
	}

	GroundEngineAudioSlot &s = s_aGroundEngineSlots[slotIdx];
	const bool hasIdle  = SyncGroundLoopLayer(s.alIdleSrc, s.szIdleWav, idleWav, 10.0f, 160.0f);
	const bool hasHigh  = SyncGroundLoopLayer(s.alHighSrc, s.szHighWav, highWav, 12.0f, 160.0f);
	const bool hasTrack = SyncGroundLoopLayer(s.alTrackSrc, s.szTrackWav, trackWav, 9.0f, 120.0f);
	if (!hasIdle && !hasHigh && !hasTrack)
		return FALSE;

	const float dt = Clamp(CTimer::GetTimeStep(), 0.0f, 3.0f);
	const float alpha = 1.0f - Pow(1.0f - 0.18f, dt);
	s.fSmoothLoad += (Clamp(load01, 0.0f, 1.0f) - s.fSmoothLoad) * alpha;
	s.fSmoothSpeed += (Clamp(speed01, 0.0f, 1.0f) - s.fSmoothSpeed) * alpha;

	const float scale = masterScale * (isInteriorView ? 0.78f : 1.0f);
	const float load = s.fSmoothLoad;
	const float spd = s.fSmoothSpeed;
	if (hasIdle && hasHigh) {
		ApplyGroundLoopParams(s.alIdleSrc, (0.48f - 0.30f * load) * scale, 0.85f + 0.35f * load, camRelX, camRelY, camRelZ, true);
		ApplyGroundLoopParams(s.alHighSrc, (0.06f + 0.86f * load) * scale, 0.76f + 0.54f * load + 0.12f * spd, camRelX, camRelY, camRelZ, true);
	} else if (hasIdle) {
		ApplyGroundLoopParams(s.alIdleSrc, (0.34f + 0.56f * load) * scale, 0.78f + 0.58f * load + 0.14f * spd, camRelX, camRelY, camRelZ, true);
	} else if (hasHigh) {
		ApplyGroundLoopParams(s.alHighSrc, (0.28f + 0.64f * load) * scale, 0.74f + 0.56f * load + 0.12f * spd, camRelX, camRelY, camRelZ, true);
	}
	if (hasTrack) {
		const float trackRatio = onGround ? Clamp((spd - 0.04f) / 0.45f, 0.0f, 1.0f) : 0.0f;
		ApplyGroundLoopParams(s.alTrackSrc, trackRatio * 0.72f * scale, 0.72f + 0.65f * spd, camRelX, camRelY, camRelZ, trackRatio > 0.01f);
	}
	return (hasIdle || hasHigh) ? TRUE : FALSE;
}

void
cSampleManager::StopGroundEngineAudio(int32 slotIdx)
{
	if (slotIdx < 0 || slotIdx >= MAX_GROUND_ENGINE_SLOTS)
		return;
	const bool hasContext = ALContext && alcGetCurrentContext() == ALContext;
	GroundEngineAudioSlot &s = s_aGroundEngineSlots[slotIdx];
	ReleaseGroundSource(s.alIdleSrc, false, hasContext);
	ReleaseGroundSource(s.alHighSrc, false, hasContext);
	ReleaseGroundSource(s.alTrackSrc, false, hasContext);
	s.fSmoothLoad = 0.0f;
	s.fSmoothSpeed = 0.0f;
}

void
cSampleManager::UpdateGroundServoAudio(const char *servoWav, float rate01, float camRelX, float camRelY, float camRelZ, bool isInteriorView, float waterDamp)
{
	if (!_bSampmanInitialised || !ALContext || alcGetCurrentContext() != ALContext || s_bDigitalHandleReleased)
		return;
	float masterScale = (float(m_nEffectsVolume) / float(MAX_VOLUME)) * (float(m_nEffectsFadeVolume) / float(MAX_VOLUME)) * Clamp(waterDamp, 0.0f, 1.0f);
	if (masterScale <= 0.001f || !SyncGroundLoopLayer(s_alGroundServoSrc, s_szGroundServoWav, servoWav, 8.0f, 60.0f)) {
		StopGroundServoAudio();
		return;
	}
	const float rate = Clamp(rate01, 0.0f, 1.0f);
	const float dt = Clamp(CTimer::GetTimeStep(), 0.0f, 3.0f);
	const float alpha = 1.0f - Pow(1.0f - 0.30f, dt);
	const float targetGain = (0.35f + 0.55f * rate) * (isInteriorView ? 0.85f : 1.0f) * masterScale;
	const float targetPitch = 0.82f + 0.36f * rate;
	s_fGroundServoGain += (targetGain - s_fGroundServoGain) * alpha;
	s_fGroundServoPitch += (targetPitch - s_fGroundServoPitch) * alpha;
	ApplyGroundLoopParams(s_alGroundServoSrc, s_fGroundServoGain, s_fGroundServoPitch, camRelX, camRelY, camRelZ, true);
}

void
cSampleManager::StopGroundServoAudio(void)
{
	const bool hasContext = ALContext && alcGetCurrentContext() == ALContext;
	ReleaseGroundSource(s_alGroundServoSrc, false, hasContext);
	s_fGroundServoGain = 0.0f;
}

void
cSampleManager::StopGroundVehicleAudio(bool8 releaseResources)
{
	const bool hasContext = ALContext && alcGetCurrentContext() == ALContext;
	for (uint32 i = 0; i < MAX_GROUND_SHOT_SOURCES; ++i)
		ReleaseGroundSource(s_aGroundShotSources[i], !!releaseResources, hasContext);
	for (int32 k = 0; k < MAX_GROUND_ENGINE_SLOTS; ++k) {
		GroundEngineAudioSlot &s = s_aGroundEngineSlots[k];
		ReleaseGroundSource(s.alIdleSrc, !!releaseResources, hasContext);
		ReleaseGroundSource(s.alHighSrc, !!releaseResources, hasContext);
		ReleaseGroundSource(s.alTrackSrc, !!releaseResources, hasContext);
		s.fSmoothLoad = 0.0f;
		s.fSmoothSpeed = 0.0f;
		if (releaseResources) {
			s.szIdleWav[0] = s.szHighWav[0] = s.szTrackWav[0] = '\0';
		}
	}
	ReleaseGroundSource(s_alGroundServoSrc, !!releaseResources, hasContext);
	s_fGroundServoGain = 0.0f;
	s_fGroundServoPitch = 1.0f;
	if (releaseResources) {
		s_szGroundServoWav[0] = '\0';
		memset(s_aGroundShotStarted, 0, sizeof(s_aGroundShotStarted));
		memset(s_aGroundShotBaseGains, 0, sizeof(s_aGroundShotBaseGains));
		s_nGroundShotSerial = 0;
		s_bGroundShotSourcesTried = false;
		for (int32 i = 0; i < GROUND_WAV_CACHE_CAP; ++i) {
			if (hasContext && s_aGroundWavCache[i].buf != AL_NONE)
				alDeleteBuffers(1, &s_aGroundWavCache[i].buf);
			s_aGroundWavCache[i].buf = AL_NONE;
			s_aGroundWavCache[i].path[0] = '\0';
			s_aGroundWavCache[i].triedLoad = false;
		}
	} else {
		// Clear only negative-cache entries so newly deployed WAVs are picked up after pause/reload.
		for (int32 i = 0; i < GROUND_WAV_CACHE_CAP; ++i) {
			if (s_aGroundWavCache[i].triedLoad && s_aGroundWavCache[i].buf == AL_NONE) {
				s_aGroundWavCache[i].path[0] = '\0';
				s_aGroundWavCache[i].triedLoad = false;
			}
		}
	}
}

namespace {
ALuint s_alSlowMoSrc      = AL_NONE;
ALuint s_alSlowMoEnterBuf = AL_NONE;
ALuint s_alSlowMoExitBuf  = AL_NONE;
bool8  s_bSlowMoTriedInit = FALSE;
bool8  s_bSlowMoReady     = FALSE;

double SlowMoCosineFade(double t, double dur)
{
	if (t <= 0.0)
		return 0.0;
	if (t >= dur)
		return 1.0;
	return 0.5 * (1.0 - std::cos(3.14159265358979323846 * t / dur));
}

bool8 SynthesizeSlowMoPcmBuffer(bool entering, ALuint *outBuf)
{
	if (!outBuf)
		return FALSE;
	*outBuf = AL_NONE;

	const int32 sampleRate = 44100;
	const double kTwoPi = 6.28318530717958647692;
	const double dur = entering ? 0.240 : 0.175;
	const int32 numSamples = (int32)(dur * sampleRate + 0.5);
	std::vector<int16> pcm((size_t)numSamples, 0);

	if (entering) {
		double phiSub = 0.0;
		double phiP1 = 0.0;
		double phiP2 = 0.0;
		double phiP3 = 0.0;
		for (int32 i = 0; i < numSamples; i++) {
			const double t = (double)i / (double)sampleRate;
			const double rem = (double)(numSamples - 1 - i) / (double)sampleRate;

			// Sub-bass downward sweep (165 Hz -> 38 Hz) with mild 2nd harmonic warmth
			const double fSub = 38.0 + (165.0 - 38.0) * std::exp(-t / 0.062);
			phiSub += kTwoPi * fSub / (double)sampleRate;
			const double sub = std::sin(phiSub) + 0.16 * std::sin(2.0 * phiSub);
			const double subEnv = SlowMoCosineFade(t, 0.004) * std::exp(-t / 0.110) * SlowMoCosineFade(rem, 0.024);

			// Subtle cool neon synth fifth pulse (D6 + detuned D6 + A6) with gentle downward pitch drag
			const double drag = 1.0 - 0.035 * (t / dur);
			phiP1 += kTwoPi * (1174.66 * drag) / (double)sampleRate;
			phiP2 += kTwoPi * (1760.00 * drag) / (double)sampleRate;
			phiP3 += kTwoPi * (1179.50 * drag) / (double)sampleRate;
			const double pulseMod = 0.84 + 0.16 * std::cos(kTwoPi * 55.0 * t);
			const double pulse = (0.50 * std::sin(phiP1) + 0.25 * std::sin(phiP3) + 0.25 * std::sin(phiP2)) * pulseMod;
			const double pulseEnv = SlowMoCosineFade(t, 0.003) * std::exp(-t / 0.048) * SlowMoCosineFade(rem, 0.020);

			const double mix = sub * subEnv + 0.15 * pulse * pulseEnv;
			const double shaped = std::tanh(mix * 1.15) * 0.84;
			const int32 q = (int32)std::lround(shaped * 32767.0);
			pcm[(size_t)i] = (int16)Clamp(q, -32767, 32767);
		}
	} else {
		double phiUp = 0.0;
		double phiC1 = 0.0;
		double phiC2 = 0.0;
		for (int32 i = 0; i < numSamples; i++) {
			const double t = (double)i / (double)sampleRate;
			const double u = t / dur;
			const double rem = (double)(numSamples - 1 - i) / (double)sampleRate;

			// Crisp upward bass-to-low-mid rebound (62 Hz -> 245 Hz)
			const double fUp = 62.0 + (245.0 - 62.0) * std::pow(u, 1.35);
			phiUp += kTwoPi * fUp / (double)sampleRate;
			const double up = std::sin(phiUp) + 0.12 * std::sin(2.0 * phiUp);
			const double bodyArc = 0.35 + 0.65 * std::sin(3.14159265358979323846 * Min(1.0, u * 0.95));
			const double upEnv = SlowMoCosineFade(t, 0.004) * bodyArc * std::exp(-t / 0.135) * SlowMoCosineFade(rem, 0.022);

			// Short rising fifth tail chime (A5 -> E6)
			const double fChime = 880.0 + (1318.51 - 880.0) * u;
			phiC1 += kTwoPi * fChime / (double)sampleRate;
			phiC2 += kTwoPi * (fChime * 1.5) / (double)sampleRate;
			const double d = (t - 0.045) / 0.036;
			const double chimeWin = std::exp(-(d * d));
			const double chime = (0.72 * std::sin(phiC1) + 0.28 * std::sin(phiC2)) * chimeWin * SlowMoCosineFade(t, 0.003) * SlowMoCosineFade(rem, 0.018);

			const double mix = up * upEnv + 0.13 * chime;
			const double shaped = std::tanh(mix * 1.08) * 0.72;
			const int32 q = (int32)std::lround(shaped * 32767.0);
			pcm[(size_t)i] = (int16)Clamp(q, -32767, 32767);
		}
	}

	alGetError();
	ALuint buf = AL_NONE;
	alGenBuffers(1, &buf);
	if (alGetError() != AL_NO_ERROR || buf == AL_NONE)
		return FALSE;

	alBufferData(buf, AL_FORMAT_MONO16, pcm.data(), (ALsizei)(pcm.size() * sizeof(int16)), sampleRate);
	if (alGetError() != AL_NO_ERROR) {
		alDeleteBuffers(1, &buf);
		return FALSE;
	}
	*outBuf = buf;
	return TRUE;
}

bool8 InitSlowMoAudio(void)
{
	if (s_bSlowMoTriedInit)
		return s_bSlowMoReady;
	if (!_bSampmanInitialised || !ALDevice || !ALContext ||
	    alcGetCurrentContext() != ALContext || s_bDigitalHandleReleased)
		return FALSE;
	s_bSlowMoTriedInit = TRUE;

	if (!SynthesizeSlowMoPcmBuffer(true, &s_alSlowMoEnterBuf) ||
	    !SynthesizeSlowMoPcmBuffer(false, &s_alSlowMoExitBuf)) {
		DestroySlowMoAudio(false);
		return FALSE;
	}

	alGetError();
	alGenSources(1, &s_alSlowMoSrc);
	if (alGetError() != AL_NO_ERROR || s_alSlowMoSrc == AL_NONE) {
		DestroySlowMoAudio(false);
		return FALSE;
	}

	alSourcei(s_alSlowMoSrc, AL_SOURCE_RELATIVE, AL_TRUE);
	alSource3f(s_alSlowMoSrc, AL_POSITION, 0.0f, 0.0f, 0.0f);
	alSource3f(s_alSlowMoSrc, AL_VELOCITY, 0.0f, 0.0f, 0.0f);
	alSourcef(s_alSlowMoSrc, AL_ROLLOFF_FACTOR, 0.0f);
	alSourcei(s_alSlowMoSrc, AL_LOOPING, AL_FALSE);
	s_bSlowMoReady = TRUE;
	return TRUE;
}
} // namespace

static void
DestroySlowMoAudio(bool resetTriedInit)
{
	const bool hasContext = ALContext && alcGetCurrentContext() == ALContext;
	if (s_alSlowMoSrc != AL_NONE) {
		if (hasContext) {
			alSourceStop(s_alSlowMoSrc);
			alSourcei(s_alSlowMoSrc, AL_BUFFER, 0);
			alDeleteSources(1, &s_alSlowMoSrc);
		}
		s_alSlowMoSrc = AL_NONE;
	}
	if (s_alSlowMoEnterBuf != AL_NONE) {
		if (hasContext)
			alDeleteBuffers(1, &s_alSlowMoEnterBuf);
		s_alSlowMoEnterBuf = AL_NONE;
	}
	if (s_alSlowMoExitBuf != AL_NONE) {
		if (hasContext)
			alDeleteBuffers(1, &s_alSlowMoExitBuf);
		s_alSlowMoExitBuf = AL_NONE;
	}
	s_bSlowMoReady = FALSE;
	if (resetTriedInit)
		s_bSlowMoTriedInit = FALSE;
}

void
cSampleManager::StopSlowMoAudio(void)
{
	if (!s_bSlowMoReady || s_alSlowMoSrc == AL_NONE)
		return;
	if (ALContext && alcGetCurrentContext() == ALContext)
		alSourceStop(s_alSlowMoSrc);
}

void
cSampleManager::PlaySlowMoAudio(bool entering)
{
	if (!_bSampmanInitialised || !ALContext || alcGetCurrentContext() != ALContext || s_bDigitalHandleReleased)
		return;
	if (!InitSlowMoAudio() || s_alSlowMoSrc == AL_NONE)
		return;

	const ALuint buf = entering ? s_alSlowMoEnterBuf : s_alSlowMoExitBuf;
	if (buf == AL_NONE)
		return;

	const float masterScale = (float(m_nEffectsVolume) / float(MAX_VOLUME)) * (float(m_nEffectsFadeVolume) / float(MAX_VOLUME));
	if (masterScale <= 0.005f)
		return;

	alSourceStop(s_alSlowMoSrc);
	alSourcei(s_alSlowMoSrc, AL_BUFFER, (ALint)buf);
	alSourcef(s_alSlowMoSrc, AL_GAIN, 0.85f * masterScale);
	alSourcef(s_alSlowMoSrc, AL_PITCH, 1.0f);
	alSourcePlay(s_alSlowMoSrc);
}

// ============================================================================
// Brick phone UI audio: 2D one-shots on their own two sources and their own
// 16-entry buffer cache, so they never evict entries of the ground WAV cache.
// ============================================================================
namespace {
enum { PHONE_WAV_CACHE_CAP = 16, MAX_PHONE_SFX_SOURCES = 2 };
struct PhoneWavEntry
{
	char   name[32];
	ALuint buf;      // AL_NONE = file missing or unreadable (not retried)
};
PhoneWavEntry s_aPhoneWav[PHONE_WAV_CACHE_CAP];
int32  s_nPhoneWavCount = 0;
ALuint s_aPhoneSrc[MAX_PHONE_SFX_SOURCES] = { AL_NONE, AL_NONE };
int32  s_nPhoneNextSrc = 0;
bool8  s_bPhoneSrcReady = FALSE;
bool8  s_bPhoneSrcTried = FALSE;
} // namespace

static void
DestroyPhoneUiAudio(void)
{
	const bool hasContext = ALContext && alcGetCurrentContext() == ALContext;
	for (int32 i = 0; i < MAX_PHONE_SFX_SOURCES; i++) {
		if (s_aPhoneSrc[i] != AL_NONE && hasContext) {
			alSourceStop(s_aPhoneSrc[i]);
			alSourcei(s_aPhoneSrc[i], AL_BUFFER, 0);
			alDeleteSources(1, &s_aPhoneSrc[i]);
		}
		s_aPhoneSrc[i] = AL_NONE;
	}
	for (int32 i = 0; i < s_nPhoneWavCount; i++) {
		if (s_aPhoneWav[i].buf != AL_NONE && hasContext)
			alDeleteBuffers(1, &s_aPhoneWav[i].buf);
		s_aPhoneWav[i].buf = AL_NONE;
	}
	s_nPhoneWavCount = 0;
	s_nPhoneNextSrc = 0;
	s_bPhoneSrcReady = FALSE;
	s_bPhoneSrcTried = FALSE;
}

bool8
cSampleManager::PlayPhoneUiWav(const char *wavName, float gain)
{
	if (!wavName || !wavName[0])
		return FALSE;
	if (!_bSampmanInitialised || !ALContext || alcGetCurrentContext() != ALContext || s_bDigitalHandleReleased)
		return FALSE;

	if (!s_bPhoneSrcReady) {
		if (s_bPhoneSrcTried)
			return FALSE;
		s_bPhoneSrcTried = TRUE;
		alGetError();
		alGenSources(MAX_PHONE_SFX_SOURCES, s_aPhoneSrc);
		if (alGetError() != AL_NO_ERROR) {
			for (int32 i = 0; i < MAX_PHONE_SFX_SOURCES; i++)
				s_aPhoneSrc[i] = AL_NONE;
			return FALSE;
		}
		for (int32 i = 0; i < MAX_PHONE_SFX_SOURCES; i++) {
			alSourcei(s_aPhoneSrc[i], AL_SOURCE_RELATIVE, AL_TRUE);
			alSource3f(s_aPhoneSrc[i], AL_POSITION, 0.0f, 0.0f, 0.0f);
			alSource3f(s_aPhoneSrc[i], AL_VELOCITY, 0.0f, 0.0f, 0.0f);
			alSourcef(s_aPhoneSrc[i], AL_ROLLOFF_FACTOR, 0.0f);
			alSourcei(s_aPhoneSrc[i], AL_LOOPING, AL_FALSE);
		}
		s_bPhoneSrcReady = TRUE;
	}

	PhoneWavEntry *entry = nil;
	for (int32 i = 0; i < s_nPhoneWavCount; i++) {
		if (strcmp(s_aPhoneWav[i].name, wavName) == 0) {
			entry = &s_aPhoneWav[i];
			break;
		}
	}
	if (!entry) {
		if (s_nPhoneWavCount >= PHONE_WAV_CACHE_CAP || strlen(wavName) >= sizeof(entry->name))
			return FALSE;
		entry = &s_aPhoneWav[s_nPhoneWavCount++];
		strcpy(entry->name, wavName);
		entry->buf = AL_NONE;
		char path[48];
		sprintf(path, "audio/%s", wavName);
		LoadPcmWavToALBuffer(path, &entry->buf);
	}
	if (entry->buf == AL_NONE)
		return FALSE;

	const float masterScale = (float(m_nEffectsVolume) / float(MAX_VOLUME)) * (float(m_nEffectsFadeVolume) / float(MAX_VOLUME));
	if (masterScale <= 0.005f)
		return FALSE;

	const ALuint src = s_aPhoneSrc[s_nPhoneNextSrc];
	s_nPhoneNextSrc = (s_nPhoneNextSrc + 1) % MAX_PHONE_SFX_SOURCES;
	alSourceStop(src);
	alSourcei(src, AL_BUFFER, (ALint)entry->buf);
	alSourcef(src, AL_GAIN, Clamp(gain, 0.0f, 1.0f) * masterScale);
	alSourcef(src, AL_PITCH, 1.0f);
	alSourcePlay(src);
	return TRUE;
}

#endif

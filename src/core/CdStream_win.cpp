#ifdef _WIN32
#define WITHWINDOWS
#include "common.h"

#include "CdStream.h"
#include "MemoryMgr.h"
#include "StreamTrace.h"

#include <condition_variable>
#include <mutex>

struct CdReadInfo
{
	uint32 nSectorOffset;
	uint32 nSectorsToRead;
	void *pBuffer;
	int32 nStatus;
	HANDLE hFile;
};

VALIDATE_SIZE(CdReadInfo, 0x14);

char gCdImageNames[MAX_CDIMAGES+1][64];
int32 gNumImages;
int32 gNumChannels;

HANDLE gImgFiles[MAX_CDIMAGES];
static uint64 gImageBytes[MAX_CDIMAGES];

static HANDLE gStreamThread;
static CdReadInfo gChannels[MAX_CDCHANNELS];
STREAM_TRACE(static StreamTrace::Transfer transfers[MAX_CDCHANNELS]);
static int32 gQueueItems[MAX_CDCHANNELS + 1];
static Queue gChannelRequestQ;

// The game thread owns image handles and stream lifetime. The mutex protects
// the queue and WAITING -> READING -> NONE/ERROR transitions, never disk I/O.
static std::mutex gStreamMutex;
static std::condition_variable gWorkAvailable, gReadDone;
static bool gStopping;
static int32 lastPosnRead;

BOOL _gbCdStreamOverlapped;
DWORD _gdwCdStreamFlags;

static DWORD WINAPI CdStreamThread(LPVOID);

void
CdStreamInitThread(void)
{
	gChannelRequestQ.items = gQueueItems;
	gChannelRequestQ.head = gChannelRequestQ.tail = 0;
	gChannelRequestQ.size = gNumChannels + 1;
	gStreamThread = CreateThread(nil, 64*1024, CdStreamThread, nil, 0, nil);
	if (gStreamThread)
		SetThreadPriority(gStreamThread, GetThreadPriority(GetCurrentThread()) - 1);
	else
		debug("CdStream: worker creation failed, using blocking reads\n");
}

void
CdStreamInit(int32 numChannels)
{
	DWORD SectorsPerCluster;
	DWORD BytesPerSector = CDSTREAM_SECTOR_SIZE;
	DWORD NumberOfFreeClusters;
	DWORD TotalNumberOfClusters;

	GetDiskFreeSpace(nil, &SectorsPerCluster, &BytesPerSector, &NumberOfFreeClusters, &TotalNumberOfClusters);
	
	_gdwCdStreamFlags = 0;

#ifndef FIX_BUGS // this just slows down streaming
	if ( BytesPerSector <= CDSTREAM_SECTOR_SIZE )
	{
		_gdwCdStreamFlags |= FILE_FLAG_NO_BUFFERING;
		debug("Using no buffered loading for streaming\n");
	}
#endif
	
	_gbCdStreamOverlapped = TRUE;

	_gdwCdStreamFlags |= FILE_FLAG_OVERLAPPED;
	
	ASSERT(numChannels > 0 && numChannels <= MAX_CDCHANNELS);
	gNumChannels = Clamp(numChannels, 1, (int32)MAX_CDCHANNELS);
	gNumImages = 0;
	gStopping = false;
	memset(gChannels, 0, sizeof(gChannels));

	// Probe before starting the worker. CdStreamRead completes inline here.
	void *pBuffer = RwMallocAlign(CDSTREAM_SECTOR_SIZE, BytesPerSector);
	bool overlapped = pBuffer && CdStreamAddImage("MODELS\\GTA3.IMG") &&
		CdStreamRead(0, pBuffer, 0, 1) == STREAM_SUCCESS && CdStreamSync(0) == STREAM_NONE;
	CdStreamRemoveImages();
	gChannels[0].nStatus = STREAM_NONE;
	if (!overlapped) {
		_gdwCdStreamFlags &= ~FILE_FLAG_OVERLAPPED;
		_gbCdStreamOverlapped = FALSE;
	}

	CdStreamInitThread();
	
	if (pBuffer)
		RwFreeAlign(pBuffer);
}

uint64
GetGTA3ImgSize(void)
{
	return CdStreamGetImageSize(0);
}

uint64
CdStreamGetImageSize(int cd)
{
	return cd >= 0 && cd < gNumImages ? gImageBytes[cd] : 0;
}

void
CdStreamShutdown(void)
{
	{
		std::lock_guard<std::mutex> lock(gStreamMutex);
		gStopping = true;
	}
	gWorkAvailable.notify_one();
	if (gStreamThread) {
		// The worker drains already accepted reads before exiting.
		if (WaitForSingleObject(gStreamThread, INFINITE) != WAIT_OBJECT_0) {
			debug("CdStream: failed to join worker\n");
			return;
		}
		CloseHandle(gStreamThread);
		gStreamThread = nil;
	}
	CdStreamRemoveImages();
	gNumChannels = 0;
}

static bool
IsBusy(const CdReadInfo &request)
{
	return request.nStatus == STREAM_WAITING || request.nStatus == STREAM_READING;
}

static int32
ReadChannel(const CdReadInfo &request)
{
	const uint64 offset = (uint64)request.nSectorOffset * CDSTREAM_SECTOR_SIZE;
	const DWORD expected = request.nSectorsToRead * CDSTREAM_SECTOR_SIZE;
	DWORD transferred = 0;
	if (_gbCdStreamOverlapped) {
		OVERLAPPED io = {};
		io.Offset = (DWORD)offset;
		io.OffsetHigh = (DWORD)(offset >> 32);
		if (!ReadFile(request.hFile, request.pBuffer, expected, nil, &io) &&
		    GetLastError() != ERROR_IO_PENDING)
			return STREAM_ERROR;
		// Verify the byte count even when ReadFile completed immediately.
		if (!GetOverlappedResult(request.hFile, &io, &transferred, TRUE))
			return STREAM_ERROR;
	} else {
		LARGE_INTEGER pos;
		pos.QuadPart = offset;
		if (!SetFilePointerEx(request.hFile, pos, nil, FILE_BEGIN) ||
		    !ReadFile(request.hFile, request.pBuffer, expected, &transferred, nil))
			return STREAM_ERROR;
	}
	return transferred == expected ? STREAM_NONE : STREAM_ERROR;
}

static void
ProcessRead(CdReadInfo &request, std::unique_lock<std::mutex> &lock)
{
	// A busy channel cannot be resubmitted, so the request stays immutable.
	request.nStatus = STREAM_READING;
	lock.unlock();
	STREAM_TRACE(auto &transfer = transfers[&request - gChannels]);
	STREAM_TRACE(if(transfer.ticket) transfer.begin = StreamTrace::Now());
	const int32 result = ReadChannel(request);
	STREAM_TRACE(if(transfer.ticket) transfer.end = StreamTrace::Now());
	lock.lock();
	request.nStatus = result;
	gReadDone.notify_all();
}

int32
CdStreamRead(int32 channel, void *buffer, uint32 offset, uint32 size)
{
	std::unique_lock<std::mutex> lock(gStreamMutex);
	if (gStopping || channel < 0 || channel >= gNumChannels)
		return STREAM_NONE;
	CdReadInfo &request = gChannels[channel];
	if (IsBusy(request))
		return STREAM_NONE;
	STREAM_TRACE(transfers[channel].Observe(channel, request.nStatus));

	if (!buffer || !CdStreamInRange(offset, size) || size > MAXDWORD / CDSTREAM_SECTOR_SIZE ||
	    (gStreamThread && (gChannelRequestQ.tail + 1) % gChannelRequestQ.size == gChannelRequestQ.head)) {
		request.nStatus = STREAM_ERROR;
		return STREAM_NONE;
	}

	request.hFile = gImgFiles[_GET_INDEX(offset)];
	request.nSectorOffset = _GET_OFFSET(offset);
	request.nSectorsToRead = size;
	request.pBuffer = buffer;
	lastPosnRead = size + offset;
	STREAM_TRACE(transfers[channel].Submit(channel, offset, size, gStreamThread != nil));
	if (!gStreamThread) {
		STREAM_TIME("inline_read", ProcessRead(request, lock));
		return request.nStatus == STREAM_NONE ? STREAM_SUCCESS : STREAM_NONE;
	}

	request.nStatus = STREAM_WAITING;
	AddToQueue(&gChannelRequestQ, channel);
	gWorkAvailable.notify_one();
	return STREAM_SUCCESS;
}

int32
CdStreamGetStatus(int32 channel)
{
	std::lock_guard<std::mutex> lock(gStreamMutex);
	if (channel < 0 || channel >= gNumChannels)
		return STREAM_ERROR;
	CdReadInfo &request = gChannels[channel];
	const int32 status = request.nStatus;
	STREAM_TRACE(if(!IsBusy(request)) transfers[channel].Observe(channel, status));
	// Polling consumes an error once; CdStreamSync does not.
	if (!IsBusy(request))
		request.nStatus = STREAM_NONE;
	return status;
}

int32
CdStreamGetLastPosn(void)
{
	std::lock_guard<std::mutex> lock(gStreamMutex);
	return lastPosnRead;
}

int32
CdStreamSync(int32 channel)
{
	STREAM_TRACE(StreamTrace::Span wait("wait", -1, channel));
	std::unique_lock<std::mutex> lock(gStreamMutex);
	if (channel < 0 || channel >= gNumChannels)
		return STREAM_ERROR;
	CdReadInfo &request = gChannels[channel];
	STREAM_TRACE(wait.y = transfers[channel].CurrentTicket());
	STREAM_TRACE(wait.z = IsBusy(request));
	gReadDone.wait(lock, [&request] { return !IsBusy(request); });
	STREAM_TRACE(wait.w = request.nStatus);
	STREAM_TRACE(transfers[channel].Observe(channel, request.nStatus));
	return request.nStatus;
}

void
AddToQueue(Queue *queue, int32 item)
{
	ASSERT( queue != nil );
	ASSERT( queue->items != nil );
	queue->items[queue->tail] = item;
	
	queue->tail = (queue->tail + 1) % queue->size;
	
	if ( queue->head == queue->tail )
		debug("Queue is full\n");
}

int32 
GetFirstInQueue(Queue *queue)
{
	ASSERT( queue != nil );
	if ( queue->head == queue->tail )
		return -1;

	ASSERT( queue->items != nil );
	return queue->items[queue->head];
}

void
RemoveFirstInQueue(Queue *queue)
{	
	ASSERT( queue != nil );
	if ( queue->head == queue->tail )
	{
		debug("Queue is empty\n");
		return;
	}

	queue->head = (queue->head + 1) % queue->size;
}

static DWORD WINAPI
CdStreamThread(LPVOID)
{
	std::unique_lock<std::mutex> lock(gStreamMutex);
	for (;;) {
		gWorkAvailable.wait(lock, [] {
			return gStopping || gChannelRequestQ.head != gChannelRequestQ.tail;
		});
		const int32 channel = GetFirstInQueue(&gChannelRequestQ);
		if (channel < 0)
			return 0; // stopping and the queue is empty
		RemoveFirstInQueue(&gChannelRequestQ);
		ProcessRead(gChannels[channel], lock);
	}
}

bool
CdStreamAddImage(char const *path)
{
	ASSERT(path != nil);
	if (!path || !*path || gNumImages >= MAX_CDIMAGES || strlen(path) >= sizeof(gCdImageNames[0]))
		return false;

	SetLastError(0);

	HANDLE hFile = CreateFile(path,
	                          GENERIC_READ,
	                          FILE_SHARE_READ,
	                          nil,
	                          OPEN_EXISTING,
	                          _gdwCdStreamFlags | FILE_FLAG_RANDOM_ACCESS | FILE_ATTRIBUTE_READONLY,
	                          nil);

	if ( hFile == INVALID_HANDLE_VALUE || hFile == NULL ) {
		gImgFiles[gNumImages] = NULL;
		return false;
	}

	LARGE_INTEGER fileSize;
	if (!GetFileSizeEx(hFile, &fileSize) || fileSize.QuadPart <= 0 || fileSize.QuadPart % CDSTREAM_SECTOR_SIZE) {
		CloseHandle(hFile);
		return false;
	}
	gImageBytes[gNumImages] = (uint64)fileSize.QuadPart;
	gImgFiles[gNumImages] = hFile;
	strncpy(gCdImageNames[gNumImages], path, sizeof(gCdImageNames[gNumImages]) - 1);
	gCdImageNames[gNumImages][sizeof(gCdImageNames[gNumImages]) - 1] = '\0';

	gNumImages++;

	return true;
}

char *
CdStreamGetImageName(int32 cd)
{
	ASSERT(cd < MAX_CDIMAGES);
	if ( gImgFiles[cd] != nil )
		return gCdImageNames[cd];
	
	return nil;
}

void
CdStreamRemoveImages(void)
{	
	for ( int32 i = 0; i < gNumChannels; i++ )
		CdStreamSync(i);
	
	for ( int32 i = 0; i < gNumImages; i++ )
	{
		SetLastError(0);
		
		CloseHandle(gImgFiles[i]);
		gImgFiles[i] = nil;
	}
	
	gNumImages = 0;
}

int32
CdStreamGetNumImages(void)
{	
	return gNumImages;
}
#endif

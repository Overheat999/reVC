#if defined(STREAMING_DIAGNOSTICS) && defined(_WIN32)
#define WITHWINDOWS
#include <chrono>
#include <new>
#include "common.h"
#include "StreamTrace.h"

#if defined(DEBUGMENU) && !defined(MASTER)
#include <psapi.h>
#ifdef _MSC_VER
#pragma comment(lib, "psapi.lib")
#endif
#include "CdStream.h"
#include "Streaming.h"
#include "Performance.h"
#include "Timer.h"
#include "FileMgr.h"
#include "Debug.h"
#include "debugmenu.h"

namespace StreamTrace
{
struct Event {
	uint64 time, wall, self;
	const char *label;
	int frame, id, generation, x, y, z, w;
};

struct Asset {
	int generation, pending, hits, lastMiss;
	bool ready, instanced, drawn;
};

static const int Capacity = 1 << 20;
static Event *events;
static Asset assets[NUMSTREAMINFO];
static int count, dropped, frame, session, generation, ticket, outstanding, memoryErrors;
static int queued, pending, hits, upgrades, candidates, notReady, nearMiss, nearBuildings;
static uint64 epoch, frameStart, frameChildren, nextMemory, stopped;
static bool armed, recording, stopping, inFrame;
static Span *top;
static Origin origin;
static int parentId = -1;
static const char *notice;
static int noticeFrames;

uint64
Now()
{
	using namespace std::chrono;
	return duration_cast<microseconds>(steady_clock::now().time_since_epoch()).count();
}

bool
Recording()
{
	return recording;
}

static void
Notify(const char *message)
{
	notice = message;
	noticeFrames = 90;
	debug("StreamTrace: %s\n", message);
}

static int
Generation(int id)
{
	return id >= 0 && id < NUMSTREAMINFO ? assets[id].generation : 0;
}

static void
Append(const char *name, uint64 time, uint64 wall, uint64 self, int id, int gen, int x, int y, int z, int w)
{
	if(count == Capacity){
		++dropped;
		return;
	}
	events[count++] = {time - epoch, wall, self, name, inFrame ? frame : 0, id, gen, x, y, z, w};
}

void
Mark(const char *name, int id, int x, int y, int z, int w)
{
	if(recording)
		Append(name, Now(), 0, 0, id, Generation(id), x, y, z, w);
}

Source::Source(Origin value, int id) : previous(origin), previousParent(parentId)
{
	origin = value;
	parentId = id;
}

Source::~Source()
{
	origin = previous;
	parentId = previousParent;
}

Span::Span(const char *name, int asset, int a, int b, int c, int d)
	: x(a), y(b), z(c), w(d), label(recording ? name : nil), id(asset)
{
	if(!label)
		return;
	generation = Generation(id);
	parent = top;
	top = this;
	children = 0;
	start = Now();
}

Span::~Span()
{
	if(!label)
		return;
	const uint64 wall = Now() - start;
	top = parent;
	if(parent)
		parent->children += wall;
	else if(inFrame)
		frameChildren += wall;
	Append(label, start, wall, wall - children, id, generation, x, y, z, w);
}

int
Span::CurrentTxd()
{
	return top && top->id >= STREAM_OFFSET_TXD && top->id < STREAM_OFFSET_COL ? top->id : -1;
}

void
Span::Bind(int asset)
{
	id = asset;
	generation = Generation(id);
}

static void
Repeats(int id)
{
	Asset &a = assets[id];
	if(a.pending || a.hits)
		Mark("repeat", id, a.pending, a.hits);
	a.pending = a.hits = 0;
}

void
ResetTable()
{
	if(!recording)
		return;
	for(int id = 0; id < NUMSTREAMINFO; ++id)
		Repeats(id);
	memset(assets, 0, sizeof(assets));
	Mark("reset");
}

void
Request(int id, int flags)
{
	if(!recording)
		return;
	Asset &a = assets[id];
	const CStreamingInfo &info = CStreaming::ms_aInfoForModel[id];
	if(info.m_loadState == STREAMSTATE_NOTLOADED){
		a = {};
		a.generation = ++generation;
		++queued;
		Mark("request", id, flags, origin, parentId, info.m_size);
		return;
	}
	if(info.m_loadState == STREAMSTATE_LOADED){
		++hits;
		++a.hits;
	}else{
		++pending;
		++a.pending;
	}
	if(info.m_loadState != STREAMSTATE_INQUEUE)
		flags &= ~STREAMFLAGS_PRIORITY;
	if(flags & ~info.m_flags){
		++upgrades;
		Mark("upgrade", id, info.m_flags, info.m_flags | flags, origin, info.m_loadState);
	}
}

void
Ready(int id)
{
	if(!recording)
		return;
	assets[id].ready = true;
	const CStreamingInfo &info = CStreaming::ms_aInfoForModel[id];
	Mark("ready", id, info.m_flags, info.m_size, _GET_INDEX(info.m_position), _GET_OFFSET(info.m_position));
}

void
Remove(int id)
{
	if(!recording)
		return;
	const CStreamingInfo &info = CStreaming::ms_aInfoForModel[id];
	Mark("remove", id, info.m_loadState, info.m_flags, origin, info.m_size);
	Repeats(id);
	assets[id] = {};
}

void
Visibility(int id, float distance, bool building, bool atomic)
{
	if(!recording || !inFrame)
		return;
	++candidates;
	const int state = CStreaming::ms_aInfoForModel[id].m_loadState;
	if(atomic || state == STREAMSTATE_LOADED)
		return;
	++notReady;
	if(distance > 150.0f)
		return;
	++nearMiss;
	if(building)
		++nearBuildings;
	if(assets[id].lastMiss != frame){
		assets[id].lastMiss = frame;
		Mark("near", id, int(distance * 10), building, state);
	}
}

const char *
FirstInstance(int id)
{
	return recording && Generation(id) && assets[id].ready && !assets[id].instanced ? "instance" : nil;
}

void
Instanced(int id)
{
	if(recording && Generation(id))
		assets[id].instanced = true;
}

const char *
FirstDraw(int id)
{
	if(!recording || !Generation(id) || !assets[id].ready || assets[id].drawn)
		return nil;
	assets[id].drawn = true;
	return "draw";
}

void
Transfer::Submit(int ch, uint32 pos, uint32 sectors, bool threaded)
{
	ticket = 0;
	if(!recording)
		return;
	session = StreamTrace::session;
	ticket = ++StreamTrace::ticket;
	++outstanding;
	Mark("submit", -1, ticket, ch, sectors, threaded);
	Mark("source", -1, ticket, _GET_INDEX(pos), _GET_OFFSET(pos), origin);
	const bool single = origin == SyncRead || origin == RetrySync;
	if(ch >= 2 || (!single && origin != AsyncRead && origin != RetryRead))
		return;
	for(int slot = 0; slot < (single ? 1 : 4); ++slot){
		int id = CStreaming::ms_channel[ch].streamIds[slot];
		if(id < 0)
			continue;
		auto &info = CStreaming::ms_aInfoForModel[id];
		Mark("read", id, ticket, slot, info.m_size, single ? 0 : CStreaming::ms_channel[ch].offsets[slot]);
	}
}

int
Transfer::CurrentTicket() const
{
	return recording && session == StreamTrace::session ? ticket : 0;
}

void
Transfer::Observe(int ch, int status)
{
	if(CurrentTicket()){
		// The worker has published the completed request. A sync followed by a poll is one read.
		Append("io", begin, end - begin, 0, -1, 0, ticket, ch, status, 0);
		Mark("observed", -1, ticket);
		--outstanding;
	}
	ticket = 0;
}

static void
Memory()
{
	PROCESS_MEMORY_COUNTERS_EX mem = {};
	mem.cb = sizeof(mem);
	if(GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&mem), sizeof(mem)))
		Mark("process_kib", -1, int(mem.WorkingSetSize / 1024), int(mem.PrivateUsage / 1024),
		     int(mem.PeakWorkingSetSize / 1024));
	else{
		++memoryErrors;
		Mark("memory_error", -1, GetLastError());
	}
}

static bool
Export()
{
	char file[FILEMGR_PATH_SIZE + 64], temp[sizeof(file) + 4];
	const int n = snprintf(file, sizeof(file), "%sStreamTrace-%lu-%llu.csv", CFileMgr::GetRootDirName(),
	                       GetCurrentProcessId(), (unsigned long long)Now());
	if(n < 0 || n >= (int)sizeof(file))
		return false;
	snprintf(temp, sizeof(temp), "%s.tmp", file);
	FILE *out = fopen(temp, "wbx");
	if(!out)
		return false;
	bool ok = fprintf(out, "us,frame,event,id,gen,wall_us,self_us,x,y,z,w\n") > 0;
	for(int i = 0; ok && i < count; ++i){
		const Event &e = events[i];
		ok = fprintf(out, "%llu,%d,%s,%d,%d,%llu,%llu,%d,%d,%d,%d\n", (unsigned long long)e.time,
		             e.frame, e.label, e.id, e.generation, (unsigned long long)e.wall,
		             (unsigned long long)e.self, e.x, e.y, e.z, e.w) > 0;
	}
	if(ok)
		ok = fprintf(out, "%llu,%d,end,-1,0,0,0,%d,%d,%d,%d\n", (unsigned long long)(stopped - epoch),
		             frame, count, dropped, outstanding, memoryErrors) > 0;
	if(fclose(out) != 0 || !ok || rename(temp, file) != 0){
		remove(temp);
		return false;
	}
	debug("StreamTrace: %s (%d rows, %d dropped, %d in flight, %d memory errors)\n",
	      file, count, dropped, outstanding, memoryErrors);
	return true;
}

static void
Save()
{
	if(!Export()){
		Error("StreamTrace: CSV write failed in %s; capture retained\n", CFileMgr::GetRootDirName());
		Notify("Stream: write failed - retry Stop + export");
		return;
	}
	delete[] events;
	events = nil;
	Notify(count == Capacity ? "Stream: INCOMPLETE - buffer full" :
	       memoryErrors ? "Stream: saved with memory errors" : "Stream: CSV saved");
}

void
RegisterDebugMenu()
{
	DebugMenuAddCmd("Debug", "Stream: start", [](){
		if(events){
			Notify(recording || armed ? "Stream: already recording" : "Stream: retry export first");
			return;
		}
		events = new(std::nothrow) Event[Capacity];
		if(!events){
			Notify("Stream: buffer allocation failed");
			return;
		}
		memset(events, 0, sizeof(Event) * Capacity);
		memset(assets, 0, sizeof(assets));
		armed = true;
		Notify("Stream: recording next frame");
	});
	DebugMenuAddCmd("Debug", "Stream: stop + export", [](){
		if(recording)
			stopping = true;
		else if(events && !armed)
			Save();
		else
			Notify("Stream: no active capture");
	});
}

Frame::Frame() : active(false)
{
	if(noticeFrames){
		CDebug::PrintAt(notice, 2, 5);
		--noticeFrames;
	}
	if(inFrame || top)
		return;
	if(armed){
		armed = false;
		recording = true;
		++session;
		count = dropped = frame = generation = ticket = outstanding = memoryErrors = 0;
		epoch = nextMemory = Now();
		Mark("format", -1, 1, CDSTREAM_SECTOR_SIZE, Capacity, sizeof(Event));
		Mark("layout", -1, STREAM_OFFSET_TXD, STREAM_OFFSET_COL, STREAM_OFFSET_ANIM, NUMSTREAMINFO);
		Mark("performance", -1, Performance::IslandPrefetch, Performance::ReclaimMode,
		     Performance::StreamTime, Performance::FramePacing);
		Mark("display_options", -1, Performance::DisplayTime, Performance::LightCubes,
		     Performance::ScaleDebugMenu, Performance::CameraFixes);
	}
	if(!recording)
		return;
	active = inFrame = true;
	++frame;
	queued = pending = hits = upgrades = candidates = notReady = nearMiss = nearBuildings = 0;
	frameChildren = 0;
	frameStart = Now();
	if(frameStart >= nextMemory){
		Memory();
		nextMemory = frameStart + 1000000;
	}
}

Frame::~Frame()
{
	if(!active)
		return;
	Mark("stream_kib", -1, int(CStreaming::ms_memoryUsed / 1024), int(CStreaming::ms_memoryAvailable / 1024),
	     CStreaming::ms_numModelsRequested, CStreaming::ms_numPriorityRequests);
	Mark("requests", -1, queued, pending, hits, upgrades);
	Mark("visibility", -1, candidates, notReady, nearMiss, nearBuildings);
	const uint64 wall = Now() - frameStart;
	Append("idle", frameStart, wall, wall - frameChildren, -1, 0, CTimer::GetTimeInMilliseconds(),
	       int(1000 * CTimer::GetTimeScale()), CTimer::GetIsPaused(), CTimer::GetFrameCounter());
	inFrame = false;
	if(!stopping && count < Capacity)
		return;
	for(int id = 0; id < NUMSTREAMINFO; ++id)
		Repeats(id);
	stopped = Now();
	recording = false;
	if(stopping)
		Save();
	else
		Notify("Stream: buffer full - use Stop + export");
	stopping = false;
}
}
#endif
#endif

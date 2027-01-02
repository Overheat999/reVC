#ifndef __GTA_STREAMTRACE_H__
#define __GTA_STREAMTRACE_H__

#if defined(STREAMING_DIAGNOSTICS) && defined(_WIN32) && defined(DEBUGMENU) && !defined(MASTER)
#define STREAM_TRACE_ENABLED
#define STREAM_TRACE(...) __VA_ARGS__
#define STREAM_ASSET(label, id, call) do { StreamTrace::Span timed(label, id); call; } while(0)
#define STREAM_TIME(label, call) STREAM_ASSET(label, -1, call)
#define STREAM_DRAW(id, path, call) do { StreamTrace::Span draw(StreamTrace::FirstDraw(id), id, path); call; } while(0)

namespace StreamTrace
{
enum Origin {
	Other, Sector, RenderList, Dependency, QueueScan, Traffic, Island, Collision, SceneLoad,
	Reclaim, Purge, Unused, Decode, ReadFailure, VehicleSlot, Special, Reset,
	AsyncRead, SyncRead, RetryRead, RetrySync
};

struct Source {
	Source(Origin origin, int parent = -1);
	~Source();
	Origin previous;
	int previousParent;
};

struct Frame {
	Frame();
	~Frame();
	bool active;
};

struct Span {
	Span(const char *label, int id = -1, int x = 0, int y = 0, int z = 0, int w = 0);
	~Span();
	static int CurrentTxd();
	void Bind(int asset);
	Span(const Span &) = delete;
	Span &operator=(const Span &) = delete;
	int x, y, z, w;
private:
	Span *parent;
	const char *label;
	int id, generation;
	uint64 start, children;
};

// Only the timestamps cross the worker boundary, under CdStream's existing channel protocol.
struct Transfer {
	uint64 begin, end;
	int session, ticket;
	int CurrentTicket() const;
	void Submit(int ch, uint32 pos, uint32 sectors, bool threaded);
	void Observe(int ch, int status);
};

uint64 Now();
bool Recording();
void RegisterDebugMenu();
void Mark(const char *label, int id = -1, int x = 0, int y = 0, int z = 0, int w = 0);
void ResetTable();
void Request(int id, int flags);
void Ready(int id);
void Remove(int id);
void Visibility(int id, float distance, bool building, bool atomic);
const char *FirstInstance(int id);
void Instanced(int id);
const char *FirstDraw(int id);
}
#else
#define STREAM_TRACE(...)
#define STREAM_ASSET(label, id, call) call
#define STREAM_TIME(label, call) call
#define STREAM_DRAW(id, path, call) call
#endif

#endif

#pragma once

#include <cstdint>
#include <deque>

namespace Comms {

enum class Priority { Ambient, Routine, Normal, Urgent, Required };
enum class Policy { Fifo, Latest, IfEmpty };

struct Request {
	int pool;
	Priority priority;
	Policy policy;
	std::uint32_t queuedAt, maxWait; // zero maxWait: no expiry
};

// One optional slot per channel alongside its FIFO. Equal priorities keep arrival order.
class Inbox {
public:
	void Push(int pool, Priority priority, Policy policy, std::uint32_t now, std::uint32_t maxWait)
	{
		Expire(now);
		if (policy != Policy::Fifo) {
			for (auto i = entries.begin(); i != entries.end(); ++i) {
				if (i->policy == Policy::Fifo)
					continue;
				if (policy == Policy::IfEmpty || i->priority > priority)
					return;
				entries.erase(i);
				break;
			}
		}
		auto pos = entries.begin();
		while (pos != entries.end() && pos->priority >= priority)
			++pos;
		entries.insert(pos, Request{pool, priority, policy, now, maxWait});
	}

	const Request *Front(std::uint32_t now)
	{
		Expire(now);
		return entries.empty() ? nullptr : &entries.front();
	}

	void Consume() { entries.pop_front(); }
	void Clear() { entries.clear(); }

private:
	void Expire(std::uint32_t now)
	{
		for (auto i = entries.begin(); i != entries.end();) {
			if (i->maxWait && now - i->queuedAt >= i->maxWait)
				i = entries.erase(i);
			else
				++i;
		}
	}
	std::deque<Request> entries;
};

struct Clip {
	int pool;
	const char *wav;
	const char *textKey;
	std::uint32_t duration;
};

// Channels, their clip tables and keys have static storage. The channel's address is its ID.
struct Channel {
	const char *stationKey;
	std::uint8_t red, green, blue;
	const Clip *clips;
	int count;
	Inbox &pending;
	bool rememberByPool;
	bool (*canStart)(std::uint32_t now);
	void (*started)(int pool, std::uint32_t now);
};

struct Subtitle {
	const Channel *channel;
	const char *textKey;
};

void Schedule(Channel &channel);
void ClearPending(Channel &channel);
void Stop(const Channel &channel);
// Takes the channel's voice off the air and leaves its caption up for the time it has left.
void Mute(const Channel &channel);
void Cancel(Channel &channel);
void ResetChannel(Channel &channel, bool stopCurrent = true);
void Reset();
void EndUpdate();
void Service();
const Subtitle *GetSubtitle();

bool Ready();
bool TryPlay(const Channel &channel, const char *wav, std::uint32_t subtitleMs);

} // namespace Comms

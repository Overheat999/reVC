#pragma once

#include "AirVigRules.h"
#include "CommsQueue.h"

namespace AirVig {
class RadioQueue : public Comms::Inbox {
public:
	void Push(RadioPool pool, bool required, std::uint32_t now)
	{
		Inbox::Push(static_cast<int>(pool), required ? Comms::Priority::Required : Comms::Priority::Normal,
		    required ? Comms::Policy::Fifo : Comms::Policy::Latest, now, required ? 0u : 6000u);
	}

	RadioPool Pop(std::uint32_t now)
	{
		const Comms::Request *front = Front(now);
		if (!front)
			return RadioPool::None;
		const RadioPool pool = static_cast<RadioPool>(front->pool);
		Consume();
		return pool;
	}
};
} // namespace AirVig

namespace AirVigRadio {
enum class Owner { None, Guard, Vigilante };
bool Ready();
bool TryPlay(Owner owner, const char *wav, std::uint32_t subtitleMs);
void Stop(Owner owner);
void Queue(AirVig::RadioPool pool, bool required);
void Update(bool eligiblePilot);
std::uint16_t *GetSubtitle();
void Reset();
} // namespace AirVigRadio

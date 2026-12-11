#pragma once

#include "AirVigRules.h"
#include <deque>

namespace AirVig {
class RadioQueue {
public:
	void Push(RadioPool pool, bool required, std::uint32_t now)
	{
		if (required)
			mandatory.push_back(pool);
		else {
			ordinary = pool;
			queuedAt = now;
		}
	}

	RadioPool Pop(std::uint32_t now)
	{
		if (!mandatory.empty()) {
			const RadioPool pool = mandatory.front();
			mandatory.pop_front();
			return pool;
		}
		const RadioPool pool = now - queuedAt < 6000u ? ordinary : RadioPool::None;
		ordinary = RadioPool::None;
		return pool;
	}

private:
	std::deque<RadioPool> mandatory;
	RadioPool ordinary = RadioPool::None;
	std::uint32_t queuedAt = 0;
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

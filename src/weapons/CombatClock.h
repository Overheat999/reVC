#pragma once

#include <stdint.h>
#include <math.h>

namespace CombatClock {

inline float RocketFactor(float seconds)
{
	return powf(1.07f, 30.0f * seconds);
}

inline int16_t VehicleDelay(int roll)
{
	return 1000 + (roll & 0x7FF);
}

inline int16_t QuickDelay(int16_t delay)
{
	return delay > 0 && delay < 10 ? 1 : delay / 10;
}

// Only the current frame (at most 60 ms) can be debited. A timer armed this frame owes zero.
inline uint32_t Advance(uint16_t &last, uint32_t now, uint32_t frameMs)
{
	const uint16_t elapsed = uint16_t(now - last);
	last = uint16_t(now);
	return elapsed < frameMs ? elapsed : frameMs;
}

inline uint8_t NextIteration(uint8_t iteration)
{
	// Keep alternating particle frames without revisiting the free slot or startup phase.
	return iteration == 255 ? 254 : iteration + 1;
}

// Sample the open-left game-time interval (now - elapsed, now] at 30 Hz.
// Rounding tick times down gives the same 33, 33, 34 ms pattern as the game clock.
inline int
Ticks(uint32_t now, uint32_t elapsed, bool gas = false, uint32_t expiry = 0)
{
	int ticks = 0;
	for (uint32_t age = 0; age < elapsed; ) {
		const uint32_t phase = (now - age) % 100;
		age += phase - (phase >= 66 ? 66 : phase >= 33 ? 33 : 0);
		if (age >= elapsed)
			break;
		const uint32_t at = now - age;
		if (!gas || ((at & 0x200) && expiry - at < 19500))
			++ticks;
		++age;
	}
	return ticks;
}

} // namespace CombatClock

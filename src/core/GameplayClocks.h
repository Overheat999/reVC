#pragma once

#include <stdint.h>

namespace GameplayClocks {

struct RegenWait {
	uint32_t lastMs = 0;
	uint32_t lastHealthLoss = 0;
	uint32_t lastArmourLoss = 0;
	uint32_t elapsedMs = 0;

	void Update(uint32_t now, uint32_t frameMs, uint32_t healthLoss, uint32_t armourLoss, bool reset)
	{
		const bool hit = (healthLoss != lastHealthLoss && healthLoss && healthLoss <= now) ||
		                 (armourLoss != lastArmourLoss && armourLoss && armourLoss <= now);
		if (reset || hit || now < lastMs) {
			elapsedMs = 0;
		} else {
			// Cutscene-only worlds skip player updates. Only the current game step can count.
			const uint32_t delta = now - lastMs;
			elapsedMs += delta < frameMs ? delta : frameMs;
		}
		lastMs = now;
		lastHealthLoss = healthLoss;
		lastArmourLoss = armourLoss;
	}
};

struct JetHaze {
	int32_t vehicleRef = -1;
	uint32_t lastMs = 0;
	uint32_t phase = 0;

	bool Due(int32_t ref, uint32_t now, uint32_t frameMs)
	{
		if (!frameMs || (ref == vehicleRef && now == lastMs))
			return false;

		const uint32_t rate = 15;
		if (ref != vehicleRef || now - lastMs != frameMs)
			phase = rate - 1; // Round tick times down to game ms: 66, 133, 200, ...
		vehicleRef = ref;
		lastMs = now;
		// A game step is at most 60 ms: one request at most, carrying fractional credit only.
		phase += frameMs * rate;
		if (phase < 1000)
			return false;
		phase -= 1000;
		return true;
	}
};

} // namespace GameplayClocks

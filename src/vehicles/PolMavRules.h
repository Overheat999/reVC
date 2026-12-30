#pragma once

#include <math.h>
#include <stdint.h>

namespace PolMavRules {

const float NoCeiling = 1.0e9f;
const float ProbeHeight = 35.0f;
const float Headroom = 3.5f;
const float HalfWidth = 3.2f;
const float TwiceDecel = 0.004f;

struct Lane {
	float side, height;
};

const Lane Lanes[] = {
	{ 0.0f, 0.0f }, { HalfWidth, 0.0f }, { -HalfWidth, 0.0f },
	{ 0.0f, -1.5f }, { 0.0f, 2.2f }
};

struct Ceiling {
	float cap = NoCeiling;
	uint32_t holdMs = 0;

	float Update(float measuredZ, uint32_t frameMs)
	{
		if (measuredZ < NoCeiling) {
			cap = measuredZ - Headroom;
			holdMs = 200;
		} else if (frameMs < holdMs) {
			holdMs -= frameMs;
		} else {
			holdMs = 0;
			cap = NoCeiling;
		}
		return cap;
	}
};

// Only advance once per frame, never while testing candidate orbit points.
struct Clearance {
	float floorZ = -1000.0f;
	uint32_t holdMs = 0;

	void Advance(uint32_t ms)
	{
		const uint32_t held = ms < holdMs ? ms : holdMs;
		holdMs -= held;
		floorZ -= 0.0025f * (ms - held);
	}

	void Require(float z)
	{
		if (z >= floorZ) {
			floorZ = z;
			holdMs = 3000;
		}
	}
};

// CarCtrl accelerates upward at 0.0015 per simulation step. Even at full
// acceleration, do not close the remaining gap before clearing the obstacle.
inline float
ApproachLimit(float gap, float rise, float vz, float dt)
{
	if (gap <= 0.0f)
		return 0.0f;
	const float braking = sqrtf(TwiceDecel * gap);
	if (rise <= 0.0f)
		return braking;
	const float climb = (sqrtf(vz * vz + 0.003f * rise) - vz) / 0.0015f;
	const float limit = gap / (climb + dt);
	return limit < braking ? limit : braking;
}

// The steering step already brakes towards a zero-speed command. Only remove
// the wall-normal excess that cannot be stopped after this step and a 6 m margin.
inline float
ExcessClosing(float normalDistance, float closing, float dt)
{
	if (closing <= 0.0f)
		return 0.0f;
	const float gap = normalDistance - 6.0f - closing * dt;
	const float safe = gap > 0.0f ? sqrtf(TwiceDecel * gap) : 0.0f;
	return closing > safe ? closing - safe : 0.0f;
}

struct Recovery {
	float anchorX = 0.0f, anchorY = 0.0f, anchorZ = 0.0f;
	uint32_t stalledMs = 0, clearMs = 0, hiddenMs = 0;
	bool retrySide = false, tryClimb = false;
	float climbZ = NoCeiling;

	// Advance once per active frame. True requests off-screen recycling.
	bool Update(bool obstructed, bool hidden, float x, float y, float z, uint32_t frameMs)
	{
		if (!obstructed) {
			hiddenMs = 0;
			if (stalledMs != 0)
				clearMs += frameMs;
			if (clearMs >= 500)
				*this = Recovery{};
			return false;
		}
		clearMs = 0;
		// Displacement counts a real orbit as progress, not a short oscillation.
		// Reset timers without dropping the fixed target during an ascent.
		const float dx = x - anchorX, dy = y - anchorY;
		if (stalledMs == 0 || dx * dx + dy * dy >= 8.0f * 8.0f || fabsf(z - anchorZ) >= 3.0f) {
			anchorX = x;
			anchorY = y;
			anchorZ = z;
			stalledMs = hiddenMs = 0;
			retrySide = tryClimb = false;
		}
		const uint32_t before = stalledMs;
		if (stalledMs < 20000)
			stalledMs += frameMs;
		if (before < 5000 && stalledMs >= 5000)
			retrySide = true;
		if (before < 10000 && stalledMs >= 10000)
			tryClimb = true;
		if (!hidden)
			hiddenMs = 0;
		else if (hiddenMs < 1000)
			hiddenMs += frameMs;
		return stalledMs >= 20000 && hiddenMs >= 1000;
	}

	bool BeginClimb(float z, float hitZ, float top)
	{
		tryClimb = false;
		const float target = top + 10.0f;
		if (top < hitZ || target <= z + 1.0f || target + Headroom > z + ProbeHeight)
			return false;
		climbZ = target;
		hiddenMs = 0;
		return true;
	}
};

} // namespace PolMavRules

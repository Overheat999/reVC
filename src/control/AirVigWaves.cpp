#include "AirVigRules.h"

#include <initializer_list>

namespace AirVig {
namespace {
using M = Model;
using G = Grade;
using P = RadioPool;

enum { R1, R2, R3, R4, R5, R6, R7, R8, R9, R10 };

unsigned RoutesFor(std::initializer_list<int> corridors)
{
	unsigned mask = 0;
	for (int corridor : corridors)
		mask |= 1u << corridor;
	return mask;
}

Unit Lead(M model, unsigned routes, float speed, float health, float scale = 0.60f, float dz = 0.0f, bool armed = false)
{
	return {model, Role::Corridor, G::Normal, -1, routes, speed, health, scale, dz, armed};
}

Unit Jet(M model, G grade, int lead = -1)
{
	const float health = grade == G::Ace ? 1600.0f : (grade == G::Hard ? 1400.0f : 1200.0f);
	return {model, lead < 0 ? Role::Fighter : Role::Escort, grade, lead, 0, 40.0f, health, 0.60f, 0.0f, false};
}

Unit Flagship(M model, unsigned routes)
{
	return model == M::Su25 ? Lead(model, routes, 305, 1400, 0.55f)
		: Lead(model, routes, 305, 1800, 0.28f);
}

Wave Make(int seconds, P dispatch, std::initializer_list<Unit> units, char variant = 0)
{
	Wave wave;
	wave.baseMs = seconds * 1000;
	wave.dispatch = dispatch;
	wave.variant = variant;
	for (const Unit &unit : units)
		wave.units[wave.count++] = unit;
	return wave;
}

struct WaveRandom {
	std::uint32_t state;
	unsigned Pick(unsigned count)
	{
		state = state * 1664525u + 1013904223u;
		return (state >> 16) % count;
	}

	M Either(M first, M second) { return Pick(2) ? first : second; }
	Unit LateJet(int lead = -1) { return Jet(Either(M::Su27, M::F15E), Pick(2) ? G::Hard : G::Ace, lead); }
};
} // namespace

int WaveReward(int level)
{
	return level < 1 ? 0 : (level >= 32 ? 250000 : 250 * level * level);
}

Wave MakeWave(int level, std::uint32_t seed, unsigned previousRoutes, unsigned availableRoutes)
{
	WaveRandom random{seed};
	const unsigned low = RoutesFor({R7, R8});
	const unsigned transit = L5Routes;
	const unsigned strike = RoutesFor({R3, R7, R8});
	const unsigned high = RoutesFor({R5, R6});
	switch (level) {
	case 1: return Make(L1TimeMs / 1000, P::Low, {Lead(random.Either(M::Dodo, M::Skimmer), L1Routes, L1Speed, L1Health, 0.78f)});
	case 2: return Make(110, P::Low, {Lead(M::Maverick, low, 140, 900), Lead(M::SeaSparrow, low, 140, 900, 0.60f, 0, true)});
	case 3: return Make(95, P::Transit, {Lead(M::Shamal, RoutesFor({R1, R2}), 310, 1000)});
	case 4: return Make(115, P::Low, {Lead(M::Su25, strike, 285, 1050, 0.60f), Lead(M::Hunter, strike, 150, 1200, 0.60f, 0, true)});
	case 5: return Make(L5TimeMs / 1000, P::Escort, {Lead(M::Shamal, transit, L5LeadSpeed, L5LeadHealth), Jet(M::F16, G::Normal, 0)});
	case 6: return Make(125, P::Escort, {Lead(M::Su25, RoutesFor({R3, R4, R10}), 285, 1150, 0.60f),
		Jet(M::Mig29, G::Normal, 0), Jet(M::Mig29, G::Normal, 0)});
	case 7: return Make(115, P::Dogfight, {Jet(M::F18, G::Normal), Jet(M::F18, G::Hard)});
	case 8: return Make(135, P::Transit, {Lead(M::Shamal, transit, 295, 1200), Lead(M::Su25, strike, 285, 1150, 0.60f),
		Jet(M::Mig29, G::Hard, 0)});
	case 9: return Make(130, P::Escort, {Lead(M::Shamal, high | RoutesFor({R10}), 305, 1250),
		Jet(M::Su27, G::Hard, 0), Jet(M::Su27, G::Hard, 0)});
	case 10: return Make(135, P::Dogfight, {Lead(M::Hunter, RoutesFor({R9}), 150, 1200, 0.60f, -110, true),
		Lead(M::Hunter, RoutesFor({R9}), 150, 1200, 0.60f, -110, true), Jet(M::F16, G::Hard), Jet(M::F16, G::Hard)});
	case 11: return Make(125, P::Dogfight, {Jet(M::Su27, G::Hard), Jet(M::F15E, G::Ace)});
	case 12: return Make(150, P::Boss, {Flagship(random.Either(M::Shamal, M::Su25), high),
		Jet(M::F15E, G::Ace, 0), Jet(M::Su27, G::Ace, 0)});
	}
	if (level < 13)
		return {};

	Wave wave;
	switch (random.Pick(3)) {
	case 0:
		wave = Make(125, P::Escort, {Flagship(random.Either(M::Shamal, M::Su25), RoutesFor({R1, R2, R5, R6, R10})),
			random.LateJet(0), random.LateJet(0)}, 'A');
		if (random.Pick(2))
			wave.units[wave.count++] = random.LateJet(0);
		break;
	case 1:
		wave = Make(125, P::Dogfight, {random.LateJet(), Jet(M::F18, G::Hard), random.LateJet()}, 'B');
		break;
	default:
		wave = Make(125, P::Dogfight, {Lead(M::Hunter, RoutesFor({R3, R7, R8, R9}), 150, 1200, 0.60f, 0, true),
			Lead(M::Su25, RoutesFor({R3, R4, R9}), 285, 1200, 0.60f), random.LateJet(), random.LateJet()}, 'C');
		break;
	}
	for (int i = 0; i < wave.count; ++i) {
		Unit &unit = wave.units[i];
		const unsigned filtered = unit.routeMask & ~previousRoutes;
		if (filtered & availableRoutes)
			unit.routeMask = filtered;
	}
	return wave;
}
} // namespace AirVig

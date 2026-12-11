#include "../src/control/AirVigRules.h"
#include "../src/control/AirVigRadio.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <sstream>

using namespace AirVig;

static void Check(bool passed, const char *expression, int line)
{
	if (!passed) {
		std::cerr << "AirVigChecks:" << line << ": " << expression << '\n';
		std::exit(1);
	}
}

#define CHECK(condition) Check((condition), #condition, __LINE__)

static void CheckMissionThreads()
{
	const char workers[][8] = {"bus", "cargen", "hj", "pickups", "rampage", "usj"};
	for (const auto &worker : workers) {
		CHECK(!BlocksVigilante(worker, false, true, false));
		CHECK(BlocksVigilante(worker, true, true, false));
		CHECK(BlocksVigilante(worker, false, true, true));
	}
	const char unknown[8] = {'r', 'a', 'm', 'p', 'a', 'g', 'e', '2'};
	const char sideMission[8] = "cop";
	CHECK(BlocksVigilante(unknown, false, true, false));
	CHECK(BlocksVigilante(sideMission, true, false, false));
	CHECK(!BlocksVigilante(sideMission, false, false, true));
}

static void CheckSaveProgress()
{
	std::array<std::uint8_t, AceV1Bytes + ProgressBytes + 4> payload{};
	Progress progress;
	progress.RecordKill();
	progress.RecordClear(5);
	CHECK(progress.totalKills == 1 && progress.highestLevel == 5 && progress.flags == 0);
	progress.RecordClear(12);
	CHECK((progress.flags & ReachedL12) != 0 && (progress.flags & GrantedL12) == 0);
	progress.RecordClear(1);
	CHECK(progress.highestLevel == 12);

	progress.flags |= 0x80000000u; // Preserve independent flags written by newer builds.
	progress.totalKills = 0x01020304;
	WriteProgress(payload.data() + AceV1Bytes, progress);
	const std::array<std::uint8_t, ProgressBytes> expected{{1, 0, 0, 0x80, 12, 0, 0, 0, 4, 3, 2, 1}};
	CHECK(std::equal(expected.begin(), expected.end(), payload.begin() + AceV1Bytes));

	Progress loaded{};
	CHECK(ReadAceProgress(2, payload.data(), AceV1Bytes + ProgressBytes, loaded));
	CHECK(loaded.flags == progress.flags && loaded.highestLevel == 12 && loaded.totalKills == 0x01020304);
	CHECK(ReadAceProgress(3, payload.data(), payload.size(), loaded));
	CHECK(!ReadAceProgress(2, payload.data(), AceV1Bytes + ProgressBytes - 1, loaded));
	CHECK(!ReadAceProgress(0, payload.data(), payload.size(), loaded));
	CHECK(!ReadAceProgress(1, payload.data(), AceV1WithoutHangarBytes - 1, loaded));

	payload[AceV1Bytes + 11] = 0x80;
	CHECK(!ReadAceProgress(2, payload.data(), payload.size(), loaded));
	payload[AceV1Bytes + 11] = 0;
	payload[AceV1Bytes + 7] = 0x80;
	CHECK(!ReadAceProgress(2, payload.data(), payload.size(), loaded));
	CHECK(loaded.totalKills == 0x01020304 && loaded.highestLevel == 12);

	CHECK(ReadAceProgress(1, payload.data(), AceV1Bytes, loaded));
	CHECK(loaded.flags == 0 && loaded.highestLevel == 0 && loaded.totalKills == 0);
	loaded = progress;
	CHECK(ReadAceProgress(1, payload.data(), AceV1WithoutHangarBytes, loaded));
	CHECK(loaded.flags == 0 && loaded.highestLevel == 0 && loaded.totalKills == 0);
	loaded.totalKills = std::numeric_limits<std::int32_t>::max();
	loaded.RecordKill();
	CHECK(loaded.totalKills == std::numeric_limits<std::int32_t>::max());
}

static void CheckRun()
{
	SlotBook book;
	FreeSlots free{};
	TargetKeys keys{};
	Run run;
	CHECK(!run.Begin(0, L1TimeMs));
	CHECK(run.Begin(2, L1TimeMs));
	CHECK(!run.Begin(1, L1TimeMs));
	CHECK(!book.Reserve(2, free, keys));
	free[0] = true;
	CHECK(!book.Reserve(2, free, keys));
	free[1] = true;
	CHECK(book.Reserve(2, free, keys));
	CHECK(keys[0].slot == FirstSlot && keys[0].generation == 1);
	CHECK(keys[1].slot == FirstSlot + 1);
	TargetKeys duplicate{keys[0], keys[0]};
	CHECK(!run.Bind(duplicate));
	run.Update(40000.0f, true);
	CHECK(run.Bind(keys));
	CHECK(!run.Report(keys[0], Signal::Destroyed));
	CHECK(run.Report(keys[0], Signal::Spawned));
	CHECK(run.Report(keys[0], Signal::Destroyed));
	CHECK(!run.Report(keys[0], Signal::Destroyed));
	CHECK(run.GetPhase() == Phase::Loading && run.Kills() == 1 && run.TimeLeft() == L1TimeMs);
	run.Update(4999.0f, true);
	CHECK(run.Report(keys[1], Signal::Spawned, 10000));
	CHECK(!run.Report(keys[1], Signal::Spawned, 10000));
	CHECK(run.GetPhase() == Phase::Active && run.TimeLeft() == L1TimeMs + 10000);
	CHECK(run.Report(keys[1], Signal::Destroyed));
	CHECK(run.Result() == End::Clear && run.Kills() == 2 && run.Remaining() == 0);
	run.Finish(End::Cancelled);
	CHECK(run.Result() == End::Clear);

	const Key old = keys[0];
	book.Release(old);
	CHECK(!book.Owns(old) && book.Owns(keys[1]));
	CHECK(book.Reserve(1, free, keys));
	CHECK(keys[0].slot == old.slot && keys[0].generation != old.generation);
	book.Release(old);
	CHECK(book.Owns(keys[0]));

	CHECK(run.Begin(1, L1TimeMs));
	run.Update(40000.0f, true);
	CHECK(run.Bind(keys));
	run.Update(5000.0f, true);
	CHECK(run.Result() == End::SpawnTimeout && run.Kills() == 0);

	CHECK(run.Begin(1, L1TimeMs));
	run.Update(LoadBudgetMs, true);
	CHECK(run.Result() == End::SpawnTimeout);

	CHECK(run.Begin(1, L1TimeMs));
	CHECK(run.Bind(keys) && run.Report(keys[0], Signal::Spawned));
	CHECK(!run.Report(old, Signal::Destroyed));
	run.Update(59000.0f, false);
	CHECK(run.TimeLeft() == L1TimeMs && run.TimeToReenter() == 1000.0f);
	run.Update(2000.0f, true);
	CHECK(run.TimeLeft() == L1TimeMs - 2000 && run.TimeToReenter() == ReentryBudgetMs);
	run.Update(ReentryBudgetMs, false);
	CHECK(run.Result() == End::ReentryTimeout);

	CHECK(run.Begin(1, L1TimeMs));
	CHECK(run.Bind(keys) && run.Report(keys[0], Signal::Spawned));
	run.Update(L1TimeMs, true);
	CHECK(run.Result() == End::FlightTimeout);

	for (const Signal signal : {Signal::Escaped, Signal::Lost, Signal::Destroyed}) {
		CHECK(run.Begin(1, L1TimeMs));
		CHECK(run.Bind(keys) && run.Report(keys[0], Signal::Spawned));
		// In the engine a killed pilot uses the same Destroyed signal as a wreck.
		CHECK(run.Report(keys[0], signal));
		CHECK(!run.Report(keys[0], signal));
		if (signal == Signal::Destroyed)
			CHECK(run.Result() == End::Clear && run.Kills() == 1);
		else
			CHECK(run.Result() == (signal == Signal::Escaped ? End::Escaped : End::UnitLost) && run.Kills() == 0);
	}
}

static void CheckParser()
{
	Route route;
	std::istringstream valid("2\n0 0 100\n5000 0 100");
	CHECK(route.Read(valid, false) && route.Length() == 5000.0f);
	CHECK(route.Sample(100.0f, false).x == 100.0f);
	CHECK(route.Sample(100.0f, true).x == 4900.0f);
	CHECK(route.Sample(6000.0f, false).x == 5000.0f);
	CHECK(route.Sample(6000.0f, true).x == 0.0f);
	for (const char *bad : {"", "1\n0 0 100\n", "513\n", "2garbage\n0 0 0\n1 0 0",
		"2\n0 0 100\n", "2\n0 0 100\n0 0 99", "2\n0 0 0\n1e999 2 0",
		"2\n0 0 100\n2 3 100tail", "2\n0 NaN 0\n1 2 3"}) {
		std::istringstream broken(bad);
		CHECK(!route.Read(broken, false) && route.Length() == 0.0f);
	}
	std::istringstream degenerateLoop("3\n0 0 0\n1 2 3\n0 0 1");
	CHECK(!route.Read(degenerateLoop, true));
}

static void CheckEscortWave()
{
	constexpr float far = 2500.0f * 2500.0f;
	CHECK(EscortStep(EscortMode::Waiting, LeadStatus::Loading, 0.0f, 0.0f, far, false) == EscortMode::Waiting);
	CHECK(EscortStep(EscortMode::Waiting, LeadStatus::Live, 15.0f, 15.0f, far, false) == EscortMode::Forming);
	CHECK(EscortStep(EscortMode::Waiting, LeadStatus::Gone, 0.0f, 0.0f, far, false) == EscortMode::Intercept);
	CHECK(EscortStep(EscortMode::Forming, LeadStatus::Live, 15.1f, 0.0f, far, false) == EscortMode::Intercept);
	CHECK(EscortStep(EscortMode::Forming, LeadStatus::Live, 0.0f, 15.1f, far, false) == EscortMode::Intercept);
	CHECK(EscortStep(EscortMode::Forming, LeadStatus::Live, 0.0f, 0.0f, 4000000.0f, false) == EscortMode::Intercept);
	CHECK(EscortStep(EscortMode::Forming, LeadStatus::Live, 0.0f, 0.0f, far, true) == EscortMode::Intercept);
	CHECK(EscortStep(EscortMode::Intercept, LeadStatus::Live, 0.0f, 0.0f, far, false) == EscortMode::Intercept);

	const Point pitched = EscortPosition({100, 200, 400}, HorizontalForward({0, 0.8f, -0.6f}));
	const Point flat = EscortPosition({100, 200, 400}, HorizontalForward({0, 1, 0}));
	CHECK(pitched.x == flat.x && pitched.y == flat.y && pitched.z == 435.0f);
	const Point vertical = EscortPosition({100, 200, 400}, HorizontalForward({0, 0, 1}));
	CHECK(vertical.x == flat.x && vertical.y == flat.y && vertical.z == flat.z);

	Run run;
	const TargetKeys keys{{{FirstSlot, 1}, {FirstSlot + 1, 1}, {FirstSlot + 2, 1}, {}}};
	for (bool killLeadFirst : {false, true}) {
		CHECK(run.Begin(3, L5TimeMs) && run.Bind(keys));
		for (int i = 0; i < 3; ++i)
			CHECK(run.Report(keys[i], Signal::Spawned));
		CHECK(run.Report(keys[killLeadFirst ? 0 : 1], Signal::Destroyed) && run.Result() == End::None);
		CHECK(run.Report(keys[killLeadFirst ? 1 : 0], Signal::Destroyed) && run.Remaining() == 1);
		CHECK(run.GetPhase() == Phase::Active);
		CHECK(run.Report(keys[2], Signal::Destroyed) && run.Result() == End::Clear);
	}
}

static void CheckFlagship(const Unit &unit)
{
	constexpr float fullBlast = 1100.0f;
	const float damage = fullBlast * unit.explosionScale;
	CHECK(unit.model == Model::Su25 || unit.model == Model::Shamal);
	CHECK(unit.health == (unit.model == Model::Su25 ? 1250.0f : 1180.0f));
	CHECK(unit.speedKmh == 240.0f && unit.explosionScale == 0.60f);
	CHECK(unit.health > damage && unit.health <= 2.0f * damage);
}

static void CheckWaveSequence()
{
	const int counts[] = {1, 2, 1, 2, 2, 3, 2, 3, 3, 4, 2, 3};
	const int times[] = {105, 110, 95, 115, 115, 125, 115, 135, 130, 135, 125, 150};
	FreeSlots free;
	free.fill(true);
	Run run;
	SlotBook book;
	TargetKeys keys{};
	Key stale;
	float carry = 0.0f;
	int reward = 0;
	for (int level = 1; level <= 12; ++level) {
		const Wave wave = MakeWave(level, 42, CorridorMask);
		CHECK(wave.count == counts[level - 1] && wave.baseMs == times[level - 1] * 1000);
		CHECK(wave.dispatch != RadioPool::None);
		CHECK(level == 1 ? run.Begin(wave.count, wave.baseMs) : run.BeginNext(wave.count, wave.baseMs));
		CHECK(book.Reserve(wave.count, free, keys) && run.Bind(keys));
		CHECK(!run.Report(stale, Signal::Destroyed));
		for (int i = 0; i < wave.count; ++i) {
			const Unit &unit = wave.units[i];
			CHECK(unit.health > 0.0f && (unit.routeMask & ~CorridorMask) == 0);
			CHECK((unit.routeMask != 0) == (unit.role == Role::Corridor));
			if (unit.role != Role::Corridor)
				CHECK(unit.health == 1400.0f);
			if (level == 12 && i == 0)
				CheckFlagship(unit);
			else if (unit.model == Model::Su25)
				CHECK(unit.health == (level == 4 ? 1050.0f : 1150.0f) && unit.explosionScale == 0.60f);
			if (unit.role == Role::Escort)
				CHECK(unit.leadIndex >= 0 && unit.leadIndex < i && wave.units[unit.leadIndex].role == Role::Corridor);
			CHECK(run.Report(keys[i], Signal::Spawned));
		}
		CHECK(run.TimeLeft() == carry + wave.baseMs);
		run.Update(10000.0f, true);
		for (int i = 0; i < wave.count; ++i) {
			CHECK(run.Report(keys[i], Signal::Destroyed));
			CHECK(run.Result() == (i + 1 == wave.count ? End::Clear : End::None));
			book.Release(keys[i]);
		}
		stale = keys[0];
		reward += WaveReward(level);
		carry = run.TimeLeft();
		run.BeginIntermission();
		run.Update(2199.0f, true);
		CHECK(!run.ReadyForNext());
		run.Update(1.0f, true);
		CHECK(run.ReadyForNext() && run.TimeLeft() == carry);
	}
	CHECK(reward == 162500 && WaveReward(31) == 240250 && WaveReward(32) == 250000 && WaveReward(10000) == 250000);
	bool seenA = false, seenB = false, seenC = false;
	for (std::uint32_t seed = 0; seed < 512; ++seed) {
		CheckFlagship(MakeWave(12, seed, 0).units[0]);
		const Wave wave = MakeWave(13, seed, CorridorMask);
		CHECK(wave.count >= 3 && wave.count <= 4 && wave.baseMs == 125000);
		for (int i = 0; i < wave.count; ++i) {
			const Unit &unit = wave.units[i];
			CHECK((unit.routeMask != 0) == (unit.role == Role::Corridor));
			if (unit.role != Role::Corridor)
				CHECK(unit.health == 1400.0f);
			if (wave.variant == 'A' && i == 0)
				CheckFlagship(unit);
			else if (unit.model == Model::Su25)
				CHECK(unit.health == 1200.0f && unit.explosionScale == 0.60f);
		}
		seenA |= wave.variant == 'A';
		seenB |= wave.variant == 'B';
		seenC |= wave.variant == 'C';
	}
	CHECK(seenA && seenB && seenC);
}

static void CheckRadioOrder()
{
	RadioQueue queue;
	queue.Push(RadioPool::Clear, true, 1);
	queue.Push(RadioPool::ClearL12, true, 2);
	queue.Push(RadioPool::Dogfight, false, 3);
	CHECK(queue.Pop(10000) == RadioPool::Clear);
	CHECK(queue.Pop(10001) == RadioPool::ClearL12);
	CHECK(queue.Pop(10002) == RadioPool::None);
	queue.Push(RadioPool::Low, false, 0xFFFFFF00u);
	CHECK(queue.Pop(200u) == RadioPool::Low);
}

static void CheckSpacing(const Route &route, const Entry &first, const Entry &second)
{
	CHECK(first.corridor == second.corridor && first.reverse == second.reverse);
	const float delta = std::abs(first.distance - second.distance);
	CHECK(route.IsLoop() ? delta >= 350.0f && route.Length() - delta >= 350.0f : delta >= 280.0f);
}

static void CheckAssets(const std::filesystem::path &assetDir)
{
	Route straight;
	std::istringstream straightData("2\n0 0 100\n10000 0 100\n");
	CHECK(straight.Read(straightData, false));
	const Routes straightRoutes{&straight};
	const int ranges[] = {3499, 3500, 3501, 4800, 9000};
	const int expectedTravel[] = {0, 0, 15, 20000, 45000};
	std::array<Entry, MaxTargets> entries{};
	for (int i = 0; i < 5; ++i) {
		CHECK(PlaceWave(straightRoutes, {1u}, 1, {0.0f, float(ranges[i]), 100.0f}, 0, entries) == Placement::Placed);
		CHECK(entries[0].rangeXY == float(ranges[i]) && entries[0].travelMs == expectedTravel[i]);
	}

	const char *filenames[CorridorCount] = {
		"route_se_airport.dat", "route_n_to_s_eastbay.dat", "route_sw_port_low.dat",
		"route_w_baxter_coast.dat", "route_e_offshore_bvr.dat", "route_nw_se_high.dat",
		"route_central_bay_low.dat", "route_east_beach_low.dat", "route_orbit_airport_west.dat",
		"route_orbit_eastbay_cap.dat",
	};
	CHECK(CorridorMask == (1u << CorridorCount) - 1);
	std::array<Route, CorridorCount> parsed;
	Routes routes{};
	int placements = 0;
	for (int i = 0; i < CorridorCount; ++i) {
		std::ifstream file(assetDir / filenames[i]);
		Route &route = parsed[i];
		CHECK(file && route.Read(file, i >= 8));
		routes[i] = &route;
		CHECK(route.Length() >= 7300.0f && route.IsLoop() == (i >= 8));
		CHECK(std::abs(route.Sample(100.0f, true).x - route.Sample(route.Length() - 100.0f, false).x) < 0.01f);
		if (route.IsLoop())
			CHECK(std::abs(route.Sample(route.Length(), false).y - route.Sample(0.0f, false).y) < 0.01f);

		bool pickedForward = false, pickedReverse = false;
		const unsigned mask = 1u << i;
		for (int x = -7000; x <= 7000; x += 1000) {
			for (int y = -7000; y <= 7000; y += 1000) {
				for (int count : {1, 2}) {
					CHECK(PlaceWave(routes, {mask, mask}, count, {float(x), float(y), 200.0f}, i, entries) == Placement::Placed);
					++placements;
					for (int j = 0; j < count; ++j) {
						const Entry &entry = entries[j];
						CHECK(entry.corridor == i && entry.rangeXY >= 1000.0f);
						if (!route.IsLoop()) {
							CHECK(route.Length() - entry.distance >= std::max(4500.0f, 0.55f * route.Length()) - 0.01f);
							CHECK(entry.travelMs >= 0 && entry.travelMs <= 45000);
							if (entry.rangeXY <= 3500.0f)
								CHECK(entry.travelMs == 0);
						}
					}
					if (count == 2)
						CheckSpacing(route, entries[0], entries[1]);
					pickedForward |= !entries[0].reverse;
					pickedReverse |= entries[0].reverse;
				}
			}
		}
		CHECK(pickedForward);
		if (!route.IsLoop())
			CHECK(pickedReverse);
	}
	std::cout << "Route grid: " << placements << " placements across all 10 corridors\n";

	for (int level = 1; level <= 15; ++level) {
		for (unsigned seed : {0u, 123u, 555u}) {
			const Wave wave = MakeWave(level, seed, 0);
			RouteMasks masks{};
			int corridors = 0;
			for (int i = 0; i < wave.count; ++i) {
				if (wave.units[i].role == Role::Corridor)
					masks[corridors++] = wave.units[i].routeMask;
			}
			if (corridors == 0)
				continue;
			for (Point origin : {Point{-6000, -6000, 200}, Point{0, 0, 400}, Point{6000, 6000, 600}}) {
				const bool distinct = level == 4 || wave.variant == 'C';
				CHECK(PlaceWave(routes, masks, corridors, origin, seed % CorridorCount, entries, distinct) == Placement::Placed);
				if (distinct)
					CHECK(entries[0].corridor != entries[1].corridor);
			}
		}
	}

	for (unsigned previous : {1u << 4, 1u << 9}) {
		const int corridor = previous == (1u << 4) ? 4 : 9;
		for (const auto &node : parsed[corridor].Nodes()) {
			CHECK(PlaceWave(routes, {1u << 8, 1u << 8}, 2, node.point, 8, entries) == Placement::Placed);
			CheckSpacing(parsed[8], entries[0], entries[1]);
			CHECK(entries[0].rangeXY >= 1000.0f);
			if (entries[0].rangeXY > 2500.0f)
				CHECK(entries[0].travelMs >= 10000 && entries[0].travelMs <= 75000);
		}
	}
	auto missing = routes;
	missing[6] = nullptr;
	missing[7] = nullptr;
	CHECK(PlaceWave(missing, {L1Routes}, 1, {0, 0, 0}, 6, entries) == Placement::Placed);
	CHECK(entries[0].corridor == 8);
	missing[8] = nullptr;
	CHECK(PlaceWave(missing, {L1Routes}, 1, {0, 0, 0}, 6, entries) == Placement::NoAsset);
	CHECK(entries[0].corridor == -1);
}

int main(int argc, char **argv)
{
	CheckMissionThreads();
	CheckSaveProgress();
	CheckRun();
	CheckParser();
	CheckEscortWave();
	CheckWaveSequence();
	CheckRadioOrder();
	CheckAssets(argc > 1 ? argv[1] : "gamefiles/data/paths");
	std::cout << "AirVigChecks passed\n";
}

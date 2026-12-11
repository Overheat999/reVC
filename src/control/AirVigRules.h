#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <istream>
#include <vector>

namespace AirVig {

constexpr int FirstSlot = 12;
constexpr int SlotCount = 12;
constexpr int MaxTargets = 4;
constexpr int CorridorCount = 10;
constexpr unsigned CorridorMask = 0x3FFu;
constexpr unsigned L1Routes = (1u << 6) | (1u << 7) | (1u << 8);
constexpr float L1Speed = 170.0f;
constexpr float L1Health = 850.0f;
constexpr int L1TimeMs = 105000;
constexpr unsigned L5Routes = (1u << 0) | (1u << 1) | (1u << 3);
constexpr float L5LeadSpeed = 295.0f;
constexpr float L5LeadHealth = 1100.0f;
constexpr int L5TimeMs = 115000;
constexpr float LoadBudgetMs = 45000.0f;
constexpr float ReentryBudgetMs = 60000.0f;
constexpr float IntermissionMs = 2200.0f;

constexpr std::size_t AceV1WithoutHangarBytes = 22;
constexpr std::size_t AceV1Bytes = 30;
constexpr std::size_t ProgressBytes = 12;
constexpr std::uint32_t ReachedL12 = 1u << 0;
constexpr std::uint32_t GrantedL12 = 1u << 1;

struct Progress {
	std::uint32_t flags = 0;
	std::int32_t highestLevel = 0;
	std::int32_t totalKills = 0;

	void RecordKill();
	void RecordClear(int level);
};

void WriteProgress(std::uint8_t *output, const Progress &progress);
bool ReadAceProgress(std::uint16_t version, const std::uint8_t *payload, std::size_t size, Progress &progress);

struct Key {
	int slot = -1;
	std::uint32_t generation = 0;

	bool operator==(Key other) const { return slot == other.slot && generation == other.generation; }
};

using FreeSlots = std::array<bool, SlotCount>;
using TargetKeys = std::array<Key, MaxTargets>;

bool BlocksVigilante(const char (&scriptName)[8], bool ownsMission, bool missionScript, bool handlesDeathArrest);

class SlotBook {
public:
	bool Reserve(int count, const FreeSlots &free, TargetKeys &keys);
	bool Owns(Key key) const;
	void Release(Key key);

private:
	std::array<std::uint32_t, SlotCount> generations{};
	FreeSlots occupied{};
};

enum class Phase { Idle, Reserving, Loading, Active, Intermission, Finished };
enum class State { Requested, Live, Destroyed, Escaped, Lost };
enum class Signal { Spawned, Destroyed, Escaped, Lost };
enum class End { None, Clear, Cancelled, SpawnTimeout, FlightTimeout, ReentryTimeout, Escaped, UnitLost, NoRoute, NoPlacement, PlayerLost, ExternalMission };

class Run {
public:
	bool Begin(int targetCount, int timeMs);
	void BeginIntermission();
	bool BeginNext(int targetCount, int timeMs);
	bool ReadyForNext() const { return phase == Phase::Intermission && intermissionLeft <= 0.0f; }
	bool Bind(const TargetKeys &keys);
	bool Report(Key key, Signal signal, int travelMs = 0);
	void Update(float elapsedMs, bool eligiblePilot);
	void Finish(End result);

	Phase GetPhase() const { return phase; }
	End Result() const { return result; }
	bool IsRunning() const { return phase == Phase::Reserving || phase == Phase::Loading || phase == Phase::Active || phase == Phase::Intermission; }
	int Kills() const { return kills; }
	int Remaining() const { return count - kills; }
	float TimeLeft() const { return timeLeft; }
	float TimeToReenter() const { return reentryLeft; }

private:
	struct Target {
		Key key;
		State state = State::Requested;
	};
	std::array<Target, MaxTargets> targets{};
	int count = 0;
	int kills = 0;
	Phase phase = Phase::Idle;
	End result = End::None;
	float timeLeft = 0.0f;
	float budget = LoadBudgetMs;
	float reentryLeft = ReentryBudgetMs;
	float intermissionLeft = 0.0f;
};

enum class Model { Dodo, Skimmer, Maverick, SeaSparrow, Shamal, Su25, Hunter, F16, F18, Mig29, Su27, F15E };
enum class Role { Corridor, Escort, Fighter };
enum class Grade { Normal, Hard, Ace };
enum class RadioPool { None, Low, Transit, Escort, Dogfight, Boss, Clear, ClearL12 };

struct Unit {
	Model model;
	Role role;
	Grade grade;
	int leadIndex;
	unsigned routeMask;
	float speedKmh;
	float health;
	float explosionScale;
	float altitudeOffset;
	bool armedHeli;
};

struct Wave {
	std::array<Unit, MaxTargets> units{};
	int count = 0;
	int baseMs = 0;
	RadioPool dispatch = RadioPool::None;
	char variant = 0;
};

Wave MakeWave(int level, std::uint32_t seed, unsigned previousRoutes, unsigned availableRoutes = CorridorMask);
int WaveReward(int level);

struct Point {
	float x;
	float y;
	float z;
};

enum class EscortMode { Waiting, Forming, Intercept };
enum class LeadStatus { Loading, Live, Gone };
EscortMode EscortStep(EscortMode mode, LeadStatus lead, float leadDamage, float escortDamage,
	float distanceSquared, bool lockedLead);
Point HorizontalForward(Point forward);
Point EscortPosition(Point lead, Point horizontalForward, int wing = 0);

struct RouteNode {
	Point point;
	float distance;
};

class Route {
public:
	bool Read(std::istream &input, bool closed);
	Point Sample(float logical, bool reverse) const;
	float Nearest(Point point) const;
	bool IsLoop() const { return loop; }
	float Length() const { return length; }
	const std::vector<RouteNode> &Nodes() const { return nodes; }

private:
	std::vector<RouteNode> nodes;
	float length = 0.0f;
	bool loop = false;
};

using Routes = std::array<const Route *, CorridorCount>;
using RouteMasks = std::array<unsigned, MaxTargets>;

struct Entry {
	int corridor = -1;
	float distance = 0.0f;
	float rangeXY = 0.0f;
	bool reverse = false;
	int travelMs = 0;
};

enum class Placement { Placed, NoAsset, NoPlacement };
Placement PlaceWave(const Routes &routes, const RouteMasks &masks, int count,
	Point player, int firstCorridor, std::array<Entry, MaxTargets> &entries, bool distinctRoutes = false);

} // namespace AirVig

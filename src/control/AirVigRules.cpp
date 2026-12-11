#include "AirVigRules.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <iterator>
#include <limits>
#include <locale>
#include <sstream>
#include <utility>

namespace AirVig {

// Keeps conversion to the HUD's signed millisecond/second range safe in endless mode.
constexpr float MaxTimerMs = 2140000000.0f;

void Progress::RecordKill()
{
	if (totalKills < std::numeric_limits<std::int32_t>::max())
		++totalKills;
}

void Progress::RecordClear(int level)
{
	highestLevel = std::max(highestLevel, level);
	if (level == 12)
		flags |= ReachedL12; // GrantedL12 belongs to a future concrete reward.
}

static void WriteLE32(std::uint8_t *output, std::uint32_t value)
{
	for (unsigned i = 0; i < 4; ++i)
		output[i] = static_cast<std::uint8_t>(value >> (i * 8));
}

static std::uint32_t ReadLE32(const std::uint8_t *input)
{
	std::uint32_t value = 0;
	for (unsigned i = 0; i < 4; ++i)
		value |= static_cast<std::uint32_t>(input[i]) << (i * 8);
	return value;
}

void WriteProgress(std::uint8_t *output, const Progress &progress)
{
	WriteLE32(output, progress.flags);
	WriteLE32(output + 4, static_cast<std::uint32_t>(progress.highestLevel));
	WriteLE32(output + 8, static_cast<std::uint32_t>(progress.totalKills));
}

bool ReadAceProgress(std::uint16_t version, const std::uint8_t *payload, std::size_t size, Progress &progress)
{
	if (version == 1) {
		if (size != AceV1WithoutHangarBytes && size != AceV1Bytes)
			return false;
		progress = {};
		return true;
	}
	if (version < 2 || !payload || size < AceV1Bytes + ProgressBytes)
		return false;
	const std::uint8_t *data = payload + AceV1Bytes;
	const std::uint32_t level = ReadLE32(data + 4);
	const std::uint32_t kills = ReadLE32(data + 8);
	const auto limit = static_cast<std::uint32_t>(std::numeric_limits<std::int32_t>::max());
	if (level > limit || kills > limit)
		return false;
	progress = {ReadLE32(data), static_cast<std::int32_t>(level), static_cast<std::int32_t>(kills)};
	return true;
}

bool BlocksVigilante(const char (&scriptName)[8], bool ownsMission, bool missionScript, bool handlesDeathArrest)
{
	if (ownsMission)
		return true;
	if (!missionScript)
		return false;
	if (handlesDeathArrest)
		return true;

	// These stock SCM workers use LAUNCH_MISSION for cleanup bookkeeping,
	// not to start a player mission. An actual rampage is gated separately.
	for (const char *worker : {"bus", "cargen", "hj", "pickups", "rampage", "usj"}) {
		if (std::strncmp(scriptName, worker, sizeof(scriptName)) == 0)
			return false;
	}
	return true;
}

bool SlotBook::Reserve(int count, const FreeSlots &free, TargetKeys &keys)
{
	if (count < 1 || count > MaxTargets)
		return false;
	std::array<int, MaxTargets> available{};
	int found = 0;
	for (int i = 0; i < SlotCount && found < count; ++i) {
		if (free[i] && !occupied[i])
			available[found++] = i;
	}
	if (found != count)
		return false;

	keys = {};
	for (int i = 0; i < count; ++i) {
		const int index = available[i];
		if (++generations[index] == 0)
			++generations[index];
		occupied[index] = true;
		keys[i] = {FirstSlot + index, generations[index]};
	}
	return true;
}

bool SlotBook::Owns(Key key) const
{
	if (key.slot < FirstSlot || key.slot >= FirstSlot + SlotCount)
		return false;
	const int index = key.slot - FirstSlot;
	return occupied[index] && generations[index] == key.generation;
}

void SlotBook::Release(Key key)
{
	if (Owns(key))
		occupied[key.slot - FirstSlot] = false;
}

bool Run::Begin(int targetCount, int timeMs)
{
	if (IsRunning() || targetCount < 1 || targetCount > MaxTargets || timeMs <= 0)
		return false;
	*this = Run{};
	count = targetCount;
	timeLeft = static_cast<float>(timeMs);
	phase = Phase::Reserving;
	return true;
}

void Run::BeginIntermission()
{
	if (phase == Phase::Finished && result == End::Clear) {
		phase = Phase::Intermission;
		result = End::None;
		intermissionLeft = IntermissionMs;
	}
}

bool Run::BeginNext(int targetCount, int timeMs)
{
	if (!ReadyForNext() || targetCount < 1 || targetCount > MaxTargets || timeMs <= 0)
		return false;
	const float carried = timeLeft;
	phase = Phase::Idle;
	Begin(targetCount, timeMs);
	timeLeft = std::min(MaxTimerMs, timeLeft + carried);
	return true;
}

bool Run::Bind(const TargetKeys &keys)
{
	if (phase != Phase::Reserving)
		return false;
	for (int i = 0; i < count; ++i) {
		if (keys[i].slot < FirstSlot || keys[i].slot >= FirstSlot + SlotCount || keys[i].generation == 0)
			return false;
		for (int j = 0; j < i; ++j) {
			if (keys[i].slot == keys[j].slot)
				return false;
		}
	}
	for (int i = 0; i < count; ++i)
		targets[i].key = keys[i];
	phase = Phase::Loading;
	return true;
}

bool Run::Report(Key key, Signal signal, int travelMs)
{
	if (phase != Phase::Loading && phase != Phase::Active)
		return false;
	for (int i = 0; i < count; ++i) {
		Target &target = targets[i];
		if (!(target.key == key))
			continue;
		switch (signal) {
		case Signal::Spawned:
			if (target.state != State::Requested)
				return false;
			target.state = State::Live;
			if (phase == Phase::Loading && std::none_of(targets.begin(), targets.begin() + count,
				[](const Target &entry) { return entry.state == State::Requested; })) {
				timeLeft = std::min(MaxTimerMs, timeLeft + static_cast<float>(std::max(0, travelMs)));
				phase = Phase::Active;
			}
			return true;
		case Signal::Destroyed:
			if (target.state != State::Live)
				return false;
			target.state = State::Destroyed;
			if (++kills == count)
				Finish(End::Clear);
			return true;
		case Signal::Escaped:
			if (target.state != State::Live)
				return false;
			target.state = State::Escaped;
			Finish(End::Escaped);
			return true;
		case Signal::Lost:
			if (target.state != State::Live)
				return false;
			target.state = State::Lost;
			Finish(End::UnitLost);
			return true;
		}
	}
	return false;
}

void Run::Update(float elapsedMs, bool eligiblePilot)
{
	if (!IsRunning() || elapsedMs <= 0.0f)
		return;
	if (eligiblePilot)
		reentryLeft = ReentryBudgetMs;
	else if ((reentryLeft -= elapsedMs) <= 0.0f) {
		Finish(End::ReentryTimeout);
		return;
	}
	if (phase == Phase::Intermission) {
		intermissionLeft -= elapsedMs;
	} else if (phase == Phase::Active) {
		if (eligiblePilot && (timeLeft -= elapsedMs) <= 0.0f)
			Finish(End::FlightTimeout);
	} else if ((budget -= elapsedMs) <= 0.0f) {
		Finish(End::SpawnTimeout);
	}
}

void Run::Finish(End end)
{
	if (IsRunning() && end != End::None) {
		result = end;
		phase = Phase::Finished;
	}
}

static float Range(Point from, Point to)
{
	return std::hypot(from.x - to.x, from.y - to.y);
}

EscortMode EscortStep(EscortMode mode, LeadStatus lead, float leadDamage, float escortDamage,
	float distanceSquared, bool lockedLead)
{
	if (mode == EscortMode::Intercept || lead == LeadStatus::Gone)
		return EscortMode::Intercept;
	if (lead == LeadStatus::Loading)
		return EscortMode::Waiting;
	return leadDamage > 15.0f || escortDamage > 15.0f || distanceSquared <= 2000.0f * 2000.0f || lockedLead
		? EscortMode::Intercept : EscortMode::Forming;
}

Point HorizontalForward(Point forward)
{
	const float length = std::hypot(forward.x, forward.y);
	return length > 0.001f ? Point{forward.x / length, forward.y / length, 0.0f} : Point{0.0f, 1.0f, 0.0f};
}

Point EscortPosition(Point lead, Point forward, int wing)
{
	const float tier = 1.0f + wing / 2;
	const float lateral = (wing & 1 ? -95.0f : 95.0f) * tier;
	return {lead.x - 85.0f * tier * forward.x + lateral * forward.y,
		lead.y - 85.0f * tier * forward.y - lateral * forward.x, lead.z + 35.0f * tier};
}

bool Route::Read(std::istream &input, bool closed)
{
	*this = Route{};
	std::string line;
	if (!std::getline(input, line))
		return false;
	std::istringstream row;
	row.imbue(std::locale::classic());
	row.str(line);
	int count = 0;
	if (!(row >> count) || count < (closed ? 3 : 2) || count > 512 || !(row >> std::ws).eof())
		return false;

	std::vector<RouteNode> parsed;
	parsed.reserve(count);
	float distance = 0.0f;
	for (int i = 0; i < count; ++i) {
		if (!std::getline(input, line))
			return false;
		row.clear();
		row.str(line);
		Point point{};
		if (!(row >> point.x >> point.y >> point.z) || !(row >> std::ws).eof() ||
			!std::isfinite(point.x) || !std::isfinite(point.y) || !std::isfinite(point.z))
			return false;
		if (!parsed.empty()) {
			const float segment = Range(parsed.back().point, point);
			if (segment <= 0.001f || distance + segment <= distance)
				return false;
			distance += segment;
		}
		parsed.push_back({point, distance});
	}
	if (closed) {
		const float segment = Range(parsed.back().point, parsed.front().point);
		if (segment <= 0.001f || distance + segment <= distance)
			return false;
		distance += segment;
	}
	if (!std::isfinite(distance) || distance <= 1.0f)
		return false;
	nodes = std::move(parsed);
	length = distance;
	loop = closed;
	return true;
}

static float Wrap(float value, float length)
{
	const float wrapped = std::fmod(value, length);
	return wrapped < 0.0f ? wrapped + length : wrapped;
}

static float Clamp(float value, float low, float high)
{
	return std::max(low, std::min(value, high));
}

Point Route::Sample(float logical, bool reverse) const
{
	if (nodes.empty())
		return {};
	const float raw = reverse ? length - logical : logical;
	const float distance = loop ? Wrap(raw, length) : Clamp(raw, 0.0f, length);
	const auto next = std::upper_bound(nodes.begin(), nodes.end(), distance,
		[](float dist, const RouteNode &node) { return dist < node.distance; });
	const RouteNode &from = *std::prev(next);
	if (next == nodes.end() && !loop)
		return from.point;
	const RouteNode &to = next == nodes.end() ? nodes.front() : *next;
	const float end = next == nodes.end() ? length : to.distance;
	const float t = (distance - from.distance) / (end - from.distance);
	return {from.point.x + (to.point.x - from.point.x) * t,
		from.point.y + (to.point.y - from.point.y) * t,
		from.point.z + (to.point.z - from.point.z) * t};
}

float Route::Nearest(Point point) const
{
	if (nodes.empty())
		return 0.0f;
	float near = 0.0f;
	float best = std::numeric_limits<float>::infinity();
	const std::size_t segments = loop ? nodes.size() : nodes.size() - 1;
	for (std::size_t i = 0; i < segments; ++i) {
		const Point from = nodes[i].point;
		const Point to = nodes[(i + 1) % nodes.size()].point;
		const double dx = static_cast<double>(to.x) - from.x;
		const double dy = static_cast<double>(to.y) - from.y;
		const float t = Clamp(static_cast<float>(((static_cast<double>(point.x) - from.x) * dx +
			(static_cast<double>(point.y) - from.y) * dy) / (dx * dx + dy * dy)), 0.0f, 1.0f);
		const Point projected{from.x + (to.x - from.x) * t, from.y + (to.y - from.y) * t, 0.0f};
		const float range = Range(point, projected);
		if (range < best) {
			best = range;
			near = nodes[i].distance + t * Range(from, to);
		}
	}
	return near;
}

struct Candidate {
	Entry entry;
	bool preferred;
	float score;
};

static void FindEntries(const Route &route, int corridor, Point player, std::vector<Candidate> &out)
{
	const float length = route.Length();
	const float near = route.Nearest(player);
	const float nearestRange = Range(player, route.Sample(near, false));
	const float step = std::max(250.0f, length / 512.0f);
	for (bool reverse : {false, true}) {
		const float logicalNear = reverse ? length - near : near;
		const float last = route.IsLoop() ? length : length - std::max(4500.0f, 0.55f * length);
		if (last < 0.0f)
			continue;
		const auto add = [&](float distance) {
			const float range = Range(player, route.Sample(distance, reverse));
			if (range < 1000.0f)
				return;
			bool preferred;
			float score;
			int travel = 0;
			if (route.IsLoop()) {
				preferred = range >= 1500.0f && range <= 2500.0f;
				const float ideal = Wrap(logicalNear + 0.35f * length, length);
				const float difference = std::abs(distance - ideal);
				score = preferred ? std::min(difference, length - difference) :
					(nearestRange > 2500.0f ? range : -range);
				if (nearestRange > 2500.0f)
					travel = static_cast<int>(Clamp(range / 65.0f, 10.0f, 75.0f) * 1000.0f);
			} else {
				preferred = range >= 1200.0f && distance >= logicalNear - 3500.0f && distance <= logicalNear - 2500.0f;
				score = preferred ? std::abs(distance - (logicalNear - 3000.0f)) : std::abs(range - 3000.0f);
				travel = static_cast<int>(Clamp((range - 3500.0f) / 65.0f, 0.0f, 45.0f) * 1000.0f);
			}
			out.push_back({{corridor, distance, range, reverse, travel}, preferred, score});
		};
		for (float distance = 0.0f; distance < last; distance += step)
			add(distance);
		if (route.IsLoop()) {
			add(Wrap(logicalNear, length));
			add(Wrap(logicalNear + 0.35f * length, length));
			for (const RouteNode &node : route.Nodes())
				add(reverse ? Wrap(length - node.distance, length) : node.distance);
		} else {
			add(last);
			add(Clamp(logicalNear - 3000.0f, 0.0f, last));
		}
	}
}

static bool SelectEntries(const Routes &routes, const std::array<std::vector<Candidate>, MaxTargets> &selections,
	int count, int index, std::array<Entry, MaxTargets> &entries, bool distinctRoutes)
{
	if (index == count)
		return true;
	for (const Candidate &candidate : selections[index]) {
		const Entry &entry = candidate.entry;
		const Route &route = *routes[entry.corridor];
		bool fits = true;
		for (int i = 0; i < index; ++i) {
			if (entries[i].corridor != entry.corridor)
				continue;
			const float difference = std::abs(entries[i].distance - entry.distance);
			const float gap = route.IsLoop() ? std::min(difference, route.Length() - difference) : difference;
			if (distinctRoutes || entries[i].reverse != entry.reverse || gap < (route.IsLoop() ? 350.0f : 280.0f)) {
				fits = false;
				break;
			}
		}
		if (fits) {
			entries[index] = entry;
			if (SelectEntries(routes, selections, count, index + 1, entries, distinctRoutes))
				return true;
		}
	}
	return false;
}

Placement PlaceWave(const Routes &routes, const RouteMasks &masks, int count,
	Point player, int firstCorridor, std::array<Entry, MaxTargets> &entries, bool distinctRoutes)
{
	entries = {};
	if (count < 1 || count > MaxTargets || firstCorridor < 0 || firstCorridor >= CorridorCount ||
		!std::isfinite(player.x) || !std::isfinite(player.y))
		return Placement::NoPlacement;

	unsigned available = 0;
	for (int i = 0; i < CorridorCount; ++i) {
		if (routes[i] && routes[i]->Length() > 0.0f)
			available |= 1u << i;
	}
	std::array<std::vector<Candidate>, MaxTargets> selections;
	for (int unit = 0; unit < count; ++unit) {
		if (!(masks[unit] & available))
			return Placement::NoAsset;
		auto &candidates = selections[unit];
		for (int offset = 0; offset < CorridorCount; ++offset) {
			const int corridor = (firstCorridor + offset) % CorridorCount;
			if ((masks[unit] & available & (1u << corridor)) == 0)
				continue;
			FindEntries(*routes[corridor], corridor, player, candidates);
		}
		std::stable_sort(candidates.begin(), candidates.end(), [firstCorridor](const Candidate &a, const Candidate &b) {
			if (a.preferred != b.preferred)
				return a.preferred;
			if (a.entry.corridor != b.entry.corridor)
				return (a.entry.corridor + CorridorCount - firstCorridor) % CorridorCount <
					(b.entry.corridor + CorridorCount - firstCorridor) % CorridorCount;
			return a.score < b.score;
		});
	}
	std::array<Entry, MaxTargets> picked{};
	if (!SelectEntries(routes, selections, count, 0, picked, distinctRoutes))
		return Placement::NoPlacement;
	entries = picked;
	return Placement::Placed;
}

} // namespace AirVig

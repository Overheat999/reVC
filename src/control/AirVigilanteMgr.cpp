#include "common.h"
#include "AirVigilanteMgr.h"

namespace {
AirVig::Progress progress;
}

AirVig::Progress CAirVigilanteMgr::GetProgress()
{
	return progress;
}

void CAirVigilanteMgr::RestoreProgress(const AirVig::Progress &savedProgress)
{
	progress = savedProgress;
}

#ifdef AIR_VIGILANTE_MISSION

#include "AirUnitMgr.h"
#include "AirVigRadio.h"
#include "Automobile.h"
#include "CutsceneMgr.h"
#include "Darkel.h"
#include "DMAudio.h"
#include "Fire.h"
#include "General.h"
#include "Hud.h"
#include "Messages.h"
#include "Pad.h"
#include "PlayerPed.h"
#include "Pools.h"
#include "Radar.h"
#include "Replay.h"
#include "Script.h"
#include "Stats.h"
#include "Streaming.h"
#include "Text.h"
#include "Timer.h"
#include "Vehicle.h"
#include "World.h"

#include <climits>
#include <cmath>

namespace {

struct Message {
	const char *key;
	const char *fallback;
	wchar buffer[128]{};

	wchar *Get()
	{
		if(key){
			bool found = false;
			wchar *text = TheText.Get(key, &found);
			if(found)
				return text;
		}
		AsciiToUnicode(fallback, buffer);
		return buffer;
	}
};

Message title{"AIRV_T", "AIR VIGILANTE"};
Message level{"AIRV_LV", "Air Vigilante Level ~1~"};
Message cleared{"AIRV_PS", "AIRSPACE CLEAR: $~1~"};
Message cancelled{"AIRV_CN", "Air Vigilante cancelled!"};
Message flightTimeout{"AIRV_TM", "Time expired!"};
Message reentry{"AIRV_RT", "Return to a fighter in ~1~ seconds!"};
Message targetLabel{"AIRV_KL", "TARGETS:"};
Message saveBlocked{"AIRV_NS", "Cannot save during Air Vigilante. Press CapsLock or + to cancel."};
Message escaped{"C_ESCP", "TARGET ESCAPED!"};
Message failed{"C_FAIL", "Air Vigilante failed!"};
Message kills{"C_KILLS", "CRIMINALS KILLED: ~1~"};
Message noRoute{nil, "Air Vigilante: no usable route data."};
Message noPlacement{nil, "Air Vigilante: no safe entry point."};
Message spawnTimeout{nil, "Air Vigilante: target did not load."};
Message missionBusy{nil, "Air Vigilante: finish or leave the current mission first."};
Message missionFlagBusy{nil, "Air Vigilante: the SCM mission flag is still set."};
Message cutsceneBusy{nil, "Air Vigilante: wait for the cutscene to end."};
Message rampageBusy{nil, "Air Vigilante: finish the rampage first."};
Message unavailableControls{nil, "Air Vigilante: flight controls are disabled."};
Message pilotSeatRequired{nil, "Air Vigilante: take the pilot seat in a fighter."};
Message wrongAircraft{nil, "Air Vigilante: use an F-16C, F/A-18C, Su-27, MiG-29 or F-15E."};
Message missilesDisabled{nil, "Air Vigilante: guided missiles are disabled for this fighter."};
Message milestone{"AIRV_12", "ALL 12 WAVES CLEARED! ENDLESS PATROL UNLOCKED."};

AirVig::Run run;
AirVig::SlotBook slots;
AirVig::TargetKeys keys;
AirVig::Wave wave;
std::array<AirVig::Entry, AirVig::MaxTargets> spawnEntries;
uint32 ownedMissionOffset;
int32 routeSeed;
int waveLevel = 1;
int sessionKills;
unsigned previousRoutes;
unsigned waveRoutes;
int waveTravelMs;
bool placementLocked;
bool repairPending;
struct HudBanner {
	Message *message;
	uint32 startedAt;
	uint32 duration;
} banner;
struct TargetBlip {
	int32 id = -1;
	int32 vehicleRef = -1;
};
std::array<TargetBlip, AirVig::MaxTargets> blips{};
int32 lastReentrySecond = -1;
bool clockJustOpened;

uint32 DeclaredMissionOffset()
{
	const uint32 offset = CTheScripts::OnAMissionFlag;
	const int32 size = CTheScripts::GetSizeOfVariableSpace();
	return size >= 12 && offset >= 8 && offset <= sizeof(CTheScripts::ScriptSpace) - sizeof(int32) &&
		offset <= static_cast<uint32>(size - sizeof(int32)) ? offset : 0;
}

int32 ReadMissionFlag(uint32 offset)
{
	int32 value = 0;
	memcpy(&value, CTheScripts::ScriptSpace + offset, sizeof(value));
	return value;
}

void WriteMissionFlag(uint32 offset, int32 value)
{
	memcpy(CTheScripts::ScriptSpace + offset, &value, sizeof(value));
}

int32 FindOwnedBlipIndex(const TargetBlip &blip)
{
	if(blip.id == -1 || static_cast<uint16>(blip.id) >= NUMRADARBLIPS)
		return -1;
	const int32 index = CRadar::GetActualBlipArrayIndex(blip.id);
	if(index == -1)
		return -1;
	const sRadarTrace &trace = CRadar::ms_RadarTrace[index];
	return trace.m_bInUse && trace.m_eBlipType == BLIP_CAR && trace.m_nEntityHandle == blip.vehicleRef ? index : -1;
}

void ClearTargetBlip(TargetBlip &blip)
{
	if(FindOwnedBlipIndex(blip) != -1)
		CRadar::ClearBlip(blip.id);
	blip = {};
}

void RefreshTargetBlips()
{
	for(int i = 0; i < wave.count; ++i){
		TargetBlip &blip = blips[i];
		CVehicle *vehicle = CAirUnitMgr::GetVigilanteVehicle(keys[i]);
		if(!vehicle){
			ClearTargetBlip(blip);
			continue;
		}
		const int32 vehicleRef = CPools::GetVehicleRef(vehicle);
		if(blip.vehicleRef == vehicleRef && FindOwnedBlipIndex(blip) != -1)
			continue;
		ClearTargetBlip(blip);
		blip.id = CRadar::SetEntityBlip(BLIP_CAR, vehicleRef, RADAR_TRACE_RED, BLIP_DISPLAY_BLIP_ONLY);
		if(blip.id != -1){
			blip.vehicleRef = vehicleRef;
			CRadar::ChangeBlipColour(blip.id, RADAR_TRACE_RED);
			CRadar::ChangeBlipBrightness(blip.id, 1);
		}
	}
}

bool HasExternalMissionThread()
{
	if(CTheScripts::bAlreadyRunningAMissionScript)
		return true;
	for(CRunningScript *script = CTheScripts::pActiveScripts; script; script = script->next){
		if(script->m_bIsActive && AirVig::BlocksVigilante(script->m_abScriptName,
			script->m_bMissionFlag, script->m_bIsMissionScript, script->m_bDeatharrestEnabled)){
			debug("Air Vigilante blocked by SCM thread %.8s at IP %u\n", script->m_abScriptName, script->m_nIp);
			return true;
		}
	}
	return false;
}

Message *ExternalMissionRejection(uint32 offset)
{
	if(CCutsceneMgr::IsRunning())
		return &cutsceneBusy;
	if(CDarkel::FrenzyOnGoing())
		return &rampageBusy;
	if(HasExternalMissionThread())
		return &missionBusy;
	return offset && ReadMissionFlag(offset) != 0 ? &missionFlagBusy : nil;
}

Message *GetPilotRejection(CPlayerPed *ped, CVehicle *vehicle)
{
	if(!ped || !vehicle || vehicle->GetStatus() == STATUS_WRECKED || vehicle->m_fHealth <= 0.0f)
		return &unavailableControls;
	if(vehicle->pDriver != ped)
		return &pilotSeatRequired;
	if(!vehicle->IsCar())
		return &wrongAircraft;
	switch(vehicle->GetModelIndex()){
	case MI_FIGHTER:
	case MI_F18:
	case MI_SU27:
	case MI_MIG29:
	case MI_F15E: {
		const CAircraftSpec *spec = CVehicle::GetAircraftSpec(vehicle);
		return spec && spec->bHasMissiles ? nil : &missilesDisabled;
	}
	default:
		return &wrongAircraft;
	}
}

void RepairPlayerAirframe()
{
	CPlayerPed *ped = FindPlayerPed();
	CVehicle *vehicle = FindPlayerVehicle();
	if(!ped || ped->DyingOrDead() || GetPilotRejection(ped, vehicle))
		return;
	CAutomobile *fighter = static_cast<CAutomobile *>(vehicle);
	// Fix the combat damage without invoking a garage respray or resetting moving model parts.
	fighter->m_fHealth = Max(fighter->m_fHealth, 1000.0f);
	fighter->Damage.SetEngineStatus(0);
	fighter->m_fFireBlowUpTimer = 0.0f;
	if(fighter->m_pCarFire)
		fighter->m_pCarFire->Extinguish();
	repairPending = false;
}

bool PlaceCorridors()
{
	const CVector player = FindPlayerCoors();
	AirVig::RouteMasks masks{};
	std::array<int, AirVig::MaxTargets> units{};
	int corridors = 0;
	for(int i = 0; i < wave.count; ++i){
		if(wave.units[i].role == AirVig::Role::Corridor){
			units[corridors] = i;
			masks[corridors++] = wave.units[i].routeMask;
		}
	}
	if(corridors == 0)
		return true;

	const auto routes = CAirUnitMgr::GetVigilanteRoutes();
	std::array<AirVig::Entry, AirVig::MaxTargets> entries{};
	const AirVig::Point origin{player.x, player.y, player.z};
	AirVig::Placement result;
	if(waveLevel == 2){
		// The two low flyers must start on the same route, not merely share a candidate pool.
		result = AirVig::Placement::NoAsset;
		for(int step = 0; step < AirVig::CorridorCount; ++step){
			const int corridor = (routeSeed + step) % AirVig::CorridorCount;
			const unsigned mask = 1u << corridor;
			if(!routes[corridor] || !(masks[0] & masks[1] & mask))
				continue;
			result = AirVig::PlaceWave(routes, {mask, mask}, corridors, origin, corridor, entries);
			if(result == AirVig::Placement::Placed)
				break;
		}
	}else if(waveLevel == 4 || wave.variant == 'C'){
		// Separate the slow helicopter from the faster attack aircraft when both have usable alternatives.
		result = AirVig::PlaceWave(routes, masks, corridors, origin, routeSeed, entries, true);
		if(result == AirVig::Placement::NoPlacement)
			result = AirVig::PlaceWave(routes, masks, corridors, origin, routeSeed, entries);
	}else{
		result = AirVig::PlaceWave(routes, masks, corridors, origin, routeSeed, entries);
	}
	if(result == AirVig::Placement::Placed){
		// Faster aircraft start ahead if routes must be shared.
		for(int i = 0; i < corridors; ++i){
			for(int j = i + 1; j < corridors; ++j){
				if(entries[i].corridor != entries[j].corridor)
					continue;
				const float speedDifference = wave.units[units[i]].speedKmh - wave.units[units[j]].speedKmh;
				float leadGap = entries[i].distance - entries[j].distance;
				const AirVig::Route &route = *routes[entries[i].corridor];
				if(route.IsLoop() && std::abs(leadGap) > route.Length() * 0.5f)
					leadGap += leadGap < 0.0f ? route.Length() : -route.Length();
				if(speedDifference * leadGap < 0.0f)
					std::swap(entries[i], entries[j]);
			}
			spawnEntries[units[i]] = entries[i];
			waveRoutes |= 1u << entries[i].corridor;
			waveTravelMs = Max(waveTravelMs, entries[i].travelMs);
		}
		return true;
	}
	if(result == AirVig::Placement::NoAsset)
		debug("Air Vigilante L%d: no usable corridor files\n", waveLevel);
	run.Finish(result == AirVig::Placement::NoAsset ? AirVig::End::NoRoute : AirVig::End::NoPlacement);
	return false;
}

void PrepareWave()
{
	routeSeed = CGeneral::GetRandomNumberInRange(0, AirVig::CorridorCount);
	spawnEntries = {};
	waveRoutes = 0;
	waveTravelMs = 0;
	placementLocked = false;
	if(!PlaceCorridors())
		return;
	CMessages::AddBigMessageWithNumber(level.Get(), 1800, 4, waveLevel, -1, -1, -1, -1, -1);
}

void ReleaseWave()
{
	for(TargetBlip &blip : blips)
		ClearTargetBlip(blip);
	for(const AirVig::Key key : keys){
		if(slots.Owns(key)){
			CAirUnitMgr::ReleaseVigilanteSlot(key);
			slots.Release(key);
		}
	}
	keys = {};
}

void ResolveResult(CPlayerInfo &player)
{
	wchar *reason = nil;
	switch(run.Result()){
	case AirVig::End::Clear: {
		const int reward = AirVig::WaveReward(waveLevel);
		const bool firstL12 = waveLevel == 12 && !(progress.flags & AirVig::ReachedL12);
		progress.RecordClear(waveLevel);
		repairPending = true;
		RepairPlayerAirframe();
		player.m_nMoney = Min(player.m_nMoney, INT_MAX - reward) + reward;
		CStats::HighestLevelVigilanteMission = Max(CStats::HighestLevelVigilanteMission, waveLevel);
		CMessages::AddBigMessageWithNumber(cleared.Get(), 2200, 4, reward, -1, -1, -1, -1, -1);
		if(firstL12)
			banner = {&milestone, CTimer::GetTimeInMilliseconds(), 3900};
		const bool mandatory = waveLevel == 1 || waveLevel == 3 || waveLevel == 6 || waveLevel == 9 || waveLevel == 12;
		if(mandatory || CGeneral::GetRandomTrueFalse())
			AirVigRadio::Queue(waveLevel == 12 ? AirVig::RadioPool::ClearL12 : AirVig::RadioPool::Clear, mandatory);
		previousRoutes = waveRoutes;
		ReleaseWave();
		run.BeginIntermission();
		return;
	}
	case AirVig::End::Cancelled: reason = cancelled.Get(); break;
	case AirVig::End::Escaped: reason = escaped.Get(); break;
	case AirVig::End::FlightTimeout: reason = flightTimeout.Get(); break;
	case AirVig::End::NoRoute: reason = noRoute.Get(); break;
	case AirVig::End::NoPlacement: reason = noPlacement.Get(); break;
	case AirVig::End::SpawnTimeout: reason = spawnTimeout.Get(); break;
	case AirVig::End::ExternalMission: reason = missionBusy.Get(); break;
	default: reason = failed.Get(); break;
	}
	if(reason)
		CMessages::AddBigMessage(reason, 2200, 4);
	CMessages::AddBigMessageWithNumber(kills.Get(), 2200, 5, sessionKills, -1, -1, -1, -1, -1);
	CAirVigilanteMgr::Shutdown();
}

int WholeSeconds(float ms)
{
	const int rounded = static_cast<int>(ms + 999.0f) / 1000;
	return Max(0, rounded);
}

} // namespace

bool CAirVigilanteMgr::IsActive()
{
	// Hold ownership through the frame in which a flight callback ends the run.
	return run.GetPhase() != AirVig::Phase::Idle;
}

uint32 CAirVigilanteMgr::MissionFlagOffsetForSave()
{
	return ownedMissionOffset && ownedMissionOffset == DeclaredMissionOffset() && ReadMissionFlag(ownedMissionOffset) == 1
		? ownedMissionOffset : 0;
}

bool CAirVigilanteMgr::OwnsRadarBlip(int index)
{
	if(index < 0)
		return false;
	for(const TargetBlip &blip : blips){
		if(FindOwnedBlipIndex(blip) == index)
			return true;
	}
	return false;
}

void CAirVigilanteMgr::RestoreAfterReplay()
{
	// The replay restores the radar table and air-unit references before this hook.
	// Do not report a new unit or advance any timers while rebinding its blip.
	if(run.IsRunning())
		RefreshTargetBlips();
}

int CAirVigilanteMgr::GetMissionTargets(CVehicle *(&targets)[AirVig::MaxTargets])
{
	if(!run.IsRunning() || CReplay::IsPlayingBack())
		return 0;
	int count = 0;
	for(int i = 0; i < wave.count; ++i){
		if(CVehicle *vehicle = CAirUnitMgr::GetVigilanteVehicle(keys[i]))
			targets[count++] = vehicle;
	}
	return count;
}

bool CAirVigilanteMgr::IsMissionTargetVehicle(const CVehicle *vehicle)
{
	CVehicle *targets[AirVig::MaxTargets];
	const int count = GetMissionTargets(targets);
	for(int i = 0; i < count; ++i){
		if(targets[i] == vehicle)
			return true;
	}
	return false;
}

bool CAirVigilanteMgr::CanSpawn(AirVig::Key key)
{
	return !CReplay::IsPlayingBack() && slots.Owns(key) && run.GetPhase() == AirVig::Phase::Loading;
}

void CAirVigilanteMgr::Report(AirVig::Key key, AirVig::Signal signal)
{
	if(CReplay::IsPlayingBack() || !slots.Owns(key))
		return;
	if(!run.Report(key, signal, waveTravelMs))
		return;
	if(signal == AirVig::Signal::Destroyed){
		CStats::AnotherCriminalCaught();
		progress.RecordKill();
		if(sessionKills < INT_MAX)
			++sessionKills;
		for(int i = 0; i < wave.count; ++i){
			if(keys[i] == key){
				ClearTargetBlip(blips[i]);
				break;
			}
		}
	}
	if(signal == AirVig::Signal::Spawned && run.GetPhase() == AirVig::Phase::Active){
		clockJustOpened = true;
		AirVigRadio::Queue(wave.dispatch, false);
	}
}

bool CAirVigilanteMgr::RefreshEntry(AirVig::Key key, AirVig::Entry &entry)
{
	if(!CanSpawn(key))
		return false;
	for(int i = 0; i < wave.count; ++i){
		// Requesting slots have already asked streaming for their respective models.
		if(wave.units[i].role == AirVig::Role::Corridor &&
			!CStreaming::HasModelLoaded(CAirUnitMgr::VigilanteModelId(wave.units[i].model)))
			return false;
	}
	if(!placementLocked){
		waveRoutes = 0;
		waveTravelMs = 0;
		if(!PlaceCorridors())
			return false;
		placementLocked = true;
	}
	for(int i = 0; i < wave.count; ++i){
		if(key == keys[i]){
			entry = spawnEntries[i];
			return entry.corridor >= 0;
		}
	}
	return false;
}

void CAirVigilanteMgr::Shutdown()
{
	ReleaseWave();
	AirVigRadio::Reset();
	banner = {};
	if(const uint32 offset = MissionFlagOffsetForSave())
		WriteMissionFlag(offset, 0);
	ownedMissionOffset = 0;
	run = {};
	wave = {};
	sessionKills = 0;
	previousRoutes = 0;
	repairPending = false;
	clockJustOpened = false;
	lastReentrySecond = -1;
}

void CAirVigilanteMgr::Update()
{
	if(CReplay::IsPlayingBack())
		return;
	CPlayerInfo &player = CWorld::Players[CWorld::PlayerInFocus];
	CPlayerPed *ped = FindPlayerPed();
	const bool playerOK = ped && player.m_WBState == WBSTATE_PLAYING &&
		!ped->DyingOrDead() && ped->GetPedState() != PED_ARRESTED;
	CVehicle *vehicle = FindPlayerVehicle();
	Message *pilotRejection = GetPilotRejection(ped, vehicle);
	const bool eligible = playerOK && !pilotRejection;
	AirVigRadio::Update(eligible);
	CPad *pad = CPad::GetPad(0);
	const bool togglePressed = pad->GetCapsLockJustDown() || pad->GetPlusJustDown();
	const bool toggle = togglePressed && eligible && !pad->ArePlayerControlsDisabled();

	if(run.GetPhase() == AirVig::Phase::Idle){
		if(!togglePressed || !playerOK)
			return;
		if(!toggle){
			// Do not interfere with ground sub-missions or the Hunter's Brown Thunder.
			if(vehicle && (vehicle->IsPlane() || (vehicle->IsCar() && vehicle->IsRealPlane()) ||
				vehicle->GetModelIndex() == MI_SKIMMER))
				CHud::SetHelpMessage((pilotRejection ? pilotRejection : &unavailableControls)->Get(), true);
			return;
		}
		const uint32 offset = DeclaredMissionOffset();
		if(Message *rejection = ExternalMissionRejection(offset)){
			CHud::SetHelpMessage(rejection->Get(), true);
			return;
		}
		waveLevel = 1;
		wave = AirVig::MakeWave(waveLevel, CGeneral::GetRandomNumber(), 0);
		if(!run.Begin(wave.count, wave.baseMs))
			return;
		if(offset){
			WriteMissionFlag(offset, 1);
			ownedMissionOffset = offset;
		}
		banner = {&title, CTimer::GetTimeInMilliseconds(), 1500};
		PrepareWave();
	}else if(!playerOK){
		run.Finish(AirVig::End::PlayerLost);
	}else if(run.IsRunning() && HasExternalMissionThread()){
		// If a script forcibly entered another mission, it now owns its flag.
		ownedMissionOffset = 0;
		run.Finish(AirVig::End::ExternalMission);
	}else if(run.IsRunning() && (CCutsceneMgr::IsRunning() || CDarkel::FrenzyOnGoing() ||
		(ownedMissionOffset && (ownedMissionOffset != DeclaredMissionOffset() || ReadMissionFlag(ownedMissionOffset) != 1)))){
		run.Finish(AirVig::End::ExternalMission);
	}else if(toggle){
		run.Finish(AirVig::End::Cancelled);
	}else{
		const int previousSecond = WholeSeconds(run.TimeLeft());
		run.Update(clockJustOpened ? 0.0f : CTimer::GetTimeStepInSeconds() * 1000.0f, eligible);
		const int second = WholeSeconds(run.TimeLeft());
		if(run.GetPhase() == AirVig::Phase::Active && second < 12 && second != previousSecond)
			DMAudio.PlayFrontEndSound(SOUND_CLOCK_TICK, second);
	}
	clockJustOpened = false;

	if(repairPending && eligible && run.IsRunning())
		RepairPlayerAirframe();
	if(eligible && run.ReadyForNext()){
		if(waveLevel < INT_MAX)
			++waveLevel;
		unsigned available = AirVig::CorridorMask;
		if(waveLevel >= 13){
			const auto routes = CAirUnitMgr::GetVigilanteRoutes();
			for(int i = 0; i < AirVig::CorridorCount; ++i){
				if(!routes[i])
					available &= ~(1u << i);
			}
		}
		wave = AirVig::MakeWave(waveLevel, CGeneral::GetRandomNumber(), previousRoutes, available);
		if(run.BeginNext(wave.count, wave.baseMs))
			PrepareWave();
	}
	if(run.GetPhase() == AirVig::Phase::Reserving && eligible &&
		slots.Reserve(wave.count, CAirUnitMgr::GetFreeVigilanteSlots(), keys)){
		bool ready = run.Bind(keys);
		for(int i = 0; ready && i < wave.count; ++i){
			const AirVig::Unit &unit = wave.units[i];
			int wing = 0;
			for(int j = 0; j < i; ++j){
				if(wave.units[j].role == unit.role && wave.units[j].leadIndex == unit.leadIndex)
					++wing;
			}
			const AirVig::Key lead = unit.leadIndex >= 0 ? keys[unit.leadIndex] : AirVig::Key{};
			ready = CAirUnitMgr::RequestVigilanteUnit(keys[i], unit, spawnEntries[i], lead, wing);
		}
		if(!ready){
			debug("Air Vigilante L%d: failed to configure the reserved target slots\n", waveLevel);
			run.Finish(AirVig::End::SpawnTimeout);
		}
	}
	if(run.GetPhase() == AirVig::Phase::Finished){
		ResolveResult(player);
		return;
	}
	RefreshTargetBlips();
	if(eligible){
		lastReentrySecond = -1;
	}else{
		const int seconds = WholeSeconds(run.TimeToReenter());
		if(seconds != lastReentrySecond){
			CMessages::AddMessageJumpQWithNumber(reentry.Get(), 1000, 0, seconds, -1, -1, -1, -1, -1);
			lastReentrySecond = seconds;
		}
	}
}

bool CAirVigilanteMgr::GetHudTimer(int &seconds, int &remaining, int &levelNumber)
{
	if(!run.IsRunning() || CReplay::IsPlayingBack())
		return false;
	seconds = run.GetPhase() == AirVig::Phase::Active || run.GetPhase() == AirVig::Phase::Intermission
		? WholeSeconds(run.TimeLeft()) : -1;
	remaining = run.Remaining();
	levelNumber = waveLevel;
	return true;
}

wchar *CAirVigilanteMgr::GetHudBanner(uint8 &alpha)
{
	if(!banner.message || !run.IsRunning() || CReplay::IsPlayingBack())
		return nil;
	const uint32 elapsed = CTimer::GetTimeInMilliseconds() - banner.startedAt;
	if(elapsed >= banner.duration)
		return nil;
	constexpr uint32 fadeMs = 250;
	alpha = static_cast<uint8>(Min(banner.duration - elapsed, fadeMs) * 255 / fadeMs);
	return banner.message->Get();
}

wchar *CAirVigilanteMgr::TargetsLabel()
{
	return targetLabel.Get();
}

bool CAirVigilanteMgr::BlockSave()
{
	if(!IsActive())
		return false;
	CHud::SetHelpMessage(saveBlocked.Get(), false);
	return true;
}

#endif

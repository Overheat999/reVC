#include "common.h"

#ifdef AIR_VIGILANTE_MISSION
#include "AirVigRadio.h"
#include "AirUnitMgr.h"
#include "ForkText.h"
#include "PlayerInfo.h"
#include "Timer.h"
#include "Vehicle.h"

namespace AirVigRadio {
namespace {
using Pool = AirVig::RadioPool;
constexpr Comms::Clip clips[] = {
	{static_cast<int>(Pool::Low), "audio/airvig_low_1.wav", "radio.radar.low_1", 5800},
	{static_cast<int>(Pool::Low), "audio/airvig_low_2.wav", "radio.radar.low_2", 6200},
	{static_cast<int>(Pool::Low), "audio/airvig_low_3.wav", "radio.radar.low_3", 5400},
	{static_cast<int>(Pool::Transit), "audio/airvig_transit_1.wav", "radio.radar.transit_1", 5900},
	{static_cast<int>(Pool::Transit), "audio/airvig_transit_2.wav", "radio.radar.transit_2", 5100},
	{static_cast<int>(Pool::Transit), "audio/airvig_transit_3.wav", "radio.radar.transit_3", 5400},
	{static_cast<int>(Pool::Escort), "audio/airvig_escort_1.wav", "radio.radar.escort_1", 6400},
	{static_cast<int>(Pool::Escort), "audio/airvig_escort_2.wav", "radio.radar.escort_2", 5300},
	{static_cast<int>(Pool::Escort), "audio/airvig_escort_3.wav", "radio.radar.escort_3", 6100},
	{static_cast<int>(Pool::Dogfight), "audio/airvig_dogfight_1.wav", "radio.radar.dogfight_1", 5400},
	{static_cast<int>(Pool::Dogfight), "audio/airvig_dogfight_2.wav", "radio.radar.dogfight_2", 5600},
	{static_cast<int>(Pool::Boss), "audio/airvig_boss_l12.wav", "radio.radar.boss_l12", 6500},
	{static_cast<int>(Pool::Clear), "audio/airvig_clear_1.wav", "radio.radar.clear_1", 4600},
	{static_cast<int>(Pool::Clear), "audio/airvig_clear_2.wav", "radio.radar.clear_2", 4900},
	{static_cast<int>(Pool::Clear), "audio/airvig_clear_3.wav", "radio.radar.clear_3", 4600},
	{static_cast<int>(Pool::ClearL12), "audio/airvig_clear_l12.wav", "radio.radar.clear_l12", 6900},
};

AirVig::RadioQueue pending;
bool eligible;
Comms::Channel channel = {
	"radio.radar.station", 128, 167, 243, clips, ARRAY_SIZE(clips),
	pending, false, [](uint32) { return eligible; }, nullptr
};

// Only for callers of the old immediate interface. Scheduled traffic has no owner enum.
const Comms::Channel *ChannelFor(Owner owner)
{
	if(owner == Owner::Guard)
		return &CAirUnitMgr::GuardChannel();
	return owner == Owner::Vigilante ? &channel : nullptr;
}
} // namespace

bool Ready()
{
	return Comms::Ready();
}

bool TryPlay(Owner owner, const char *wav, uint32 subtitleMs)
{
	const Comms::Channel *target = ChannelFor(owner);
	return target && Comms::TryPlay(*target, wav, subtitleMs);
}

void Stop(Owner owner)
{
	if(const Comms::Channel *target = ChannelFor(owner))
		Comms::Stop(*target);
}

void Queue(Pool pool, bool required)
{
	pending.Push(pool, required, CTimer::GetTimeInMilliseconds());
	Comms::Schedule(channel);
}

void Update(bool eligiblePilot)
{
	eligible = eligiblePilot;
	// Out of the cockpit the headset is off: the voice stops, the caption runs out by itself.
	CVehicle *vehicle = FindPlayerVehicle();
	if(!vehicle || !CVehicle::IsFixedWingAircraft(vehicle))
		Comms::Mute(channel);
}

wchar *GetSubtitle()
{
	const Comms::Subtitle *subtitle = Comms::GetSubtitle();
	return subtitle && subtitle->channel == &channel ? CForkText::Get(subtitle->textKey) : nil;
}

void Reset()
{
	eligible = false;
	Comms::ResetChannel(channel);
}
} // namespace AirVigRadio
#endif

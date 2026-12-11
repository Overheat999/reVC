#include "common.h"

#ifdef AIR_VIGILANTE_MISSION
#include "AirVigRadio.h"
#include "Font.h"
#include "General.h"
#include "Timer.h"
#include "sampman.h"

namespace AirVigRadio {
namespace {
using Pool = AirVig::RadioPool;
struct Clip {
	Pool pool;
	const char *file;
	const char *caption;
	uint32 duration;
};
constexpr Clip clips[] = {
	{Pool::Low, "audio/airvig_low_1.wav", "Coastal Defense to Viper Lead. Unidentified low-flyer hugging the bay. Intercept and take it down.", 5800},
	{Pool::Low, "audio/airvig_low_2.wav", "Radar contact over the shoreline, low altitude. Smuggler run suspected - you are cleared to engage.", 6200},
	{Pool::Low, "audio/airvig_low_3.wav", "Vice Radar here. Bogeys skimming the coast below deck. Track them down and clear the sector.", 5400},
	{Pool::Transit, "audio/airvig_transit_1.wav", "Fast mover crossing Vice airspace! Push afterburner and intercept before it clears international waters.", 5900},
	{Pool::Transit, "audio/airvig_transit_2.wav", "High-speed target inbound off the coast. Do not let that aircraft slip past the perimeter.", 5100},
	{Pool::Transit, "audio/airvig_transit_3.wav", "Heavy strike craft spotted on the southern corridor. Weapons free - stop them before they break out.", 5400},
	{Pool::Escort, "audio/airvig_escort_1.wav", "Target aircraft confirmed with fighter escort on the wing. Watch your six - expect them to break off and engage.", 6400},
	{Pool::Escort, "audio/airvig_escort_2.wav", "Bandits running a protected corridor offshore. Clear the escorts or punch straight for the lead.", 5300},
	{Pool::Escort, "audio/airvig_escort_3.wav", "Radar shows multiple bogeys in tight formation. Hostile fighters screening a priority target - weapons free.", 6100},
	{Pool::Dogfight, "audio/airvig_dogfight_1.wav", "Alert! Hostile interceptors inbound straight on your vector. No corridor - they are hunting you.", 5400},
	{Pool::Dogfight, "audio/airvig_dogfight_2.wav", "Multiple high-performance bandits entering Vice airspace! Stay sharp, we have veteran pilots up there.", 5600},
	{Pool::Boss, "audio/airvig_boss_l12.wav", "Priority flash! High-altitude flagship crossing Vice Bay with top-tier ace escorts. End this run right now!", 6500},
	{Pool::Clear, "audio/airvig_clear_1.wav", "Splash confirmed! Sector clear. Standby for next intercept vector.", 4600},
	{Pool::Clear, "audio/airvig_clear_2.wav", "Good kills, Viper. Airspace is clean - holding for next radar contact.", 4900},
	{Pool::Clear, "audio/airvig_clear_3.wav", "Threat neutralized! Nice flying out there. Next bogey coming up on scope.", 4600},
	{Pool::ClearL12, "audio/airvig_clear_l12.wav", "Outstanding work, Viper! That flagship is down - Vice City airspace belongs to you. Keep flying if you want more.", 6900},
};

AirVig::RadioQueue pending;
Owner voiceOwner = Owner::None;
Owner subtitleOwner = Owner::None;
uint32 startedAt;
uint32 duration;
int lastClip = -1;
wchar subtitle[192];
} // namespace

bool Ready()
{
	if(CTimer::GetIsPaused())
		return false;
	bool playing = false;
#ifdef JET_ENGINE_SFX
	playing = SampleManager.IsGuardCommsPlaying();
#endif
	if(!playing)
		voiceOwner = Owner::None; // Includes focus/device changes that stopped the shared source.
	if(CTimer::GetTimeInMilliseconds() - startedAt >= duration)
		subtitleOwner = Owner::None;
#ifdef JET_ENGINE_SFX
	if(SampleManager.IsGuardCommsRwrBusy())
		return false;
#endif
	return !playing && subtitleOwner == Owner::None;
}

bool TryPlay(Owner owner, const char *wav, uint32 subtitleMs)
{
	if(!Ready())
		return false;
#ifdef JET_ENGINE_SFX
	if(SampleManager.PlayGuardCommsAudio(wav, false))
		voiceOwner = owner;
#else
	(void)wav;
#endif
	subtitleOwner = owner;
	startedAt = CTimer::GetTimeInMilliseconds();
	duration = subtitleMs;
	return true;
}

void Stop(Owner owner)
{
	if(voiceOwner == owner){
#ifdef JET_ENGINE_SFX
		SampleManager.StopGuardCommsAudio();
#endif
		voiceOwner = Owner::None;
	}
	if(subtitleOwner == owner)
		subtitleOwner = Owner::None;
}

void Queue(Pool pool, bool required)
{
	pending.Push(pool, required, CTimer::GetTimeInMilliseconds());
}

void Update(bool eligiblePilot)
{
	if(!Ready() || !eligiblePilot)
		return;
	const Pool pool = pending.Pop(CTimer::GetTimeInMilliseconds());
	if(pool == Pool::None)
		return;
	int choices[ARRAY_SIZE(clips)];
	int count = 0;
	for(int i = 0; i < ARRAY_SIZE(clips); ++i){
		if(clips[i].pool == pool && i != lastClip)
			choices[count++] = i;
	}
	if(count == 0 && lastClip >= 0 && clips[lastClip].pool == pool)
		choices[count++] = lastClip;
	if(count == 0)
		return;
	const int i = choices[CGeneral::GetRandomNumberInRange(0, count)];
	const Clip &clip = clips[i];
	if(!TryPlay(Owner::Vigilante, clip.file, clip.duration))
		return;
	char text[192];
	snprintf(text, sizeof(text), "~b~[VICE RADAR]~w~ %s", clip.caption);
	AsciiToUnicode(text, subtitle);
	lastClip = i;
}

wchar *GetSubtitle()
{
	if(subtitleOwner != Owner::Vigilante || CTimer::GetTimeInMilliseconds() - startedAt >= duration)
		return nil;
	return subtitle;
}

void Reset()
{
	Stop(Owner::Vigilante);
	subtitle[0] = 0;
	lastClip = -1;
	pending = {};
}
} // namespace AirVigRadio
#endif

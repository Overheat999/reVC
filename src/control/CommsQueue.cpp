#ifndef FORK_CHECKS
#include "common.h"
#include "GameAudio.h"
#include "General.h"
#include "Replay.h"
#include "Timer.h"
#endif
#include "CommsQueue.h"
#include <algorithm>
#include <cstring>
#include <vector>

namespace Comms {
namespace {
struct LastClip {
	const Channel *channel;
	const Clip *clip;
};

std::vector<Channel *> scheduled;
std::vector<LastClip> history;
bool updateComplete;
struct {
	Subtitle subtitle;
	uint32 since, duration;
	unsigned voiceId;
} current;

LastClip *Previous(const Channel &channel, int pool)
{
	for (LastClip &last : history)
		if (last.channel == &channel && (!channel.rememberByPool || last.clip->pool == pool))
			return &last;
	return nullptr;
}

const Clip *Pick(const Channel &channel, int pool, const Clip *skip)
{
	int count = 0;
	for (int i = 0; i < channel.count; ++i)
		if (channel.clips[i].pool == pool && &channel.clips[i] != skip)
			++count;
	if (!count)
		return skip && skip->pool == pool ? skip : nullptr;
	int pick = CGeneral::GetRandomNumberInRange(0, count);
	for (int i = 0; i < channel.count; ++i) {
		const Clip &clip = channel.clips[i];
		if (clip.pool == pool && &clip != skip && pick-- == 0)
			return &clip;
	}
	return nullptr;
}

bool Begin(const Channel &channel, const char *wav, const char *key, uint32 duration, uint32 now)
{
	const GameAudio::Result result = GameAudio::PlayVoice(wav);
	if (result == GameAudio::Result::Busy || result == GameAudio::Result::Suspended)
		return false;
	const bool audible = result == GameAudio::Result::Started;
	if (!audible && !key)
		return false;
	// A missing WAV or a muted backend still delivers the caption, not a phantom voice.
	current.subtitle = { &channel, key };
	current.since = now;
	current.duration = duration;
	current.voiceId = audible ? GameAudio::VoiceId() : 0;
	return true;
}
} // namespace

void Schedule(Channel &channel)
{
	if (std::find(scheduled.begin(), scheduled.end(), &channel) == scheduled.end())
		scheduled.push_back(&channel);
}

void ClearPending(Channel &channel)
{
	channel.pending.Clear();
	scheduled.erase(std::remove(scheduled.begin(), scheduled.end(), &channel), scheduled.end());
}

void Stop(const Channel &channel)
{
	if (current.subtitle.channel != &channel)
		return;
	// A direct one-shot may already have reused the source while this caption was up.
	if (current.voiceId && current.voiceId == GameAudio::VoiceId())
		GameAudio::StopVoice();
	current = {};
}

void Mute(const Channel &channel)
{
	if (current.subtitle.channel != &channel || !current.voiceId)
		return;
	if (current.voiceId == GameAudio::VoiceId())
		GameAudio::StopVoice();
	current.voiceId = 0;
}

void Cancel(Channel &channel)
{
	ClearPending(channel);
	Stop(channel);
}

void ResetChannel(Channel &channel, bool stopCurrent)
{
	ClearPending(channel);
	if (stopCurrent)
		Stop(channel);
	history.erase(std::remove_if(history.begin(), history.end(),
	    [&](const LastClip &last) { return last.channel == &channel; }), history.end());
}

void Reset()
{
	for (Channel *channel : scheduled)
		channel->pending.Clear();
	scheduled.clear();
	history.clear();
	updateComplete = false;
	current = {};
	GameAudio::StopVoice();
}

const Subtitle *GetSubtitle()
{
	if (!current.subtitle.textKey || CReplay::IsPlayingBack() ||
	    CTimer::GetTimeInMilliseconds() - current.since >= current.duration)
		return nullptr;
	return &current.subtitle;
}

bool Ready()
{
	return !CTimer::GetIsPaused() && !CReplay::IsPlayingBack() &&
	    CTimer::GetTimeInMilliseconds() - current.since >= current.duration && !GameAudio::VoiceBlocked();
}

bool TryPlay(const Channel &channel, const char *wav, uint32 subtitleMs)
{
	if (!Ready())
		return false;
	const uint32 now = CTimer::GetTimeInMilliseconds();
	if (channel.canStart && !channel.canStart(now))
		return false;
	for (int i = 0; wav && i < channel.count; ++i)
		if (strcmp(channel.clips[i].wav, wav) == 0)
			return Begin(channel, wav, channel.clips[i].textKey, subtitleMs, now);
	return Begin(channel, wav, nullptr, subtitleMs, now);
}

void EndUpdate()
{
	updateComplete = !CReplay::IsPlayingBack() && !CTimer::GetIsPaused();
}

void Service()
{
	// DMAudio.Service can also run inside streaming or menus. Dispatch once, after this tick's RWR.
	if (!updateComplete)
		return;
	updateComplete = false;
	const uint32 now = CTimer::GetTimeInMilliseconds();
	if (current.duration && !CReplay::IsPlayingBack() && now - current.since >= current.duration) {
		current.subtitle.textKey = nullptr;
		current.duration = 0;
	}
	if (scheduled.empty() || !Ready())
		return;
	Channel *winner = nullptr;
	const Request *best = nullptr;
	for (auto i = scheduled.begin(); i != scheduled.end();) {
		Channel &channel = **i;
		const Request *front = channel.pending.Front(now);
		if (!front) {
			i = scheduled.erase(i);
			continue;
		}
		++i;
		if (channel.canStart && !channel.canStart(now))
			continue;
		if (!best || front->priority > best->priority ||
		    (front->priority == best->priority && now - front->queuedAt > now - best->queuedAt)) {
			best = front;
			winner = &channel;
		}
	}
	if (!winner)
		return;
	LastClip *last = Previous(*winner, best->pool);
	const Clip *clip = Pick(*winner, best->pool, last ? last->clip : nullptr);
	if (!clip || !clip->textKey || !clip->textKey[0] || !clip->duration) {
		Error("Comms: no valid clip for %s pool %d\n", winner->stationKey, best->pool);
		winner->pending.Consume();
		return;
	}
	if (!Begin(*winner, clip->wav, clip->textKey, clip->duration, now))
		return;
	winner->pending.Consume();
	if (last)
		last->clip = clip;
	else
		history.push_back({ winner, clip });
	if (winner->started)
		winner->started(clip->pool, now);
}
} // namespace Comms

#include "common.h"
#include "GameAudio.h"
#include "Replay.h"
#include "Timer.h"
#include "sampman.h"

namespace GameAudio {
namespace {
unsigned voiceId;

bool Paused()
{
	return CTimer::GetIsPaused() || CReplay::IsPlayingBack();
}

bool Suspended()
{
	return Paused() || SampleManager.IsGameAudioSuspended();
}

bool WavPath(const char *name, char (&path)[PathSize])
{
	const char prefix[] = "audio/";
	if (name && strncmp(name, prefix, sizeof(prefix) - 1) == 0)
		name += sizeof(prefix) - 1;
	const size_t len = name ? strlen(name) : 0;
	if (len <= 4 || len > sizeof(path) - sizeof(prefix) || strpbrk(name, "/\\:") ||
	    strcasecmp(name + len - 4, ".wav") != 0) {
		Error("GameAudio: invalid WAV name or path too long: %.96s\n", name ? name : "(null)");
		return false;
	}
	memcpy(path, prefix, sizeof(prefix) - 1);
	memcpy(path + sizeof(prefix) - 1, name, len + 1);
	return true;
}

Result Report(Result result, const char *path)
{
	if (result == Result::LoadFailed)
		Error("GameAudio: could not load PCM WAV %s\n", path);
	else if (result == Result::PlaybackFailed)
		Error("GameAudio: could not start source for %s\n", path);
	else if (result == Result::Unavailable)
		debug("GameAudio: no audio backend for %s\n", path);
	return result;
}
} // namespace

Result PlayUiSound(const char *wavName, float gain)
{
	char path[PathSize];
	if (!WavPath(wavName, path))
		return Result::InvalidName;
	if (Suspended())
		return Result::Suspended;
	return Report(SampleManager.PlayUiWav(path, Clamp(gain, 0.0f, 1.0f)), path);
}

Result PlayVoice(const char *wavName)
{
	char path[PathSize];
	if (!WavPath(wavName, path))
		return Result::InvalidName;
	if (Suspended())
		return Result::Suspended;
	if (VoicePlaying() || SampleManager.IsVoiceBlocked())
		return Result::Busy;
	const Result result = Report(SampleManager.PlayVoiceWav(path), path);
	if (result == Result::Started && ++voiceId == 0)
		++voiceId;
	return result;
}

unsigned VoiceId()
{
	return voiceId;
}

bool VoicePlaying()
{
	return SampleManager.IsVoicePlaying();
}

bool VoiceBlocked()
{
	return Suspended() || VoicePlaying() || SampleManager.IsVoiceBlocked();
}

void StopVoice()
{
	SampleManager.StopVoiceAudio();
}

void Service()
{
	SampleManager.UpdateVoiceAudio(Paused());
}
} // namespace GameAudio

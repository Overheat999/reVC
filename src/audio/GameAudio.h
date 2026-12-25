#pragma once

namespace GameAudio {

enum class Result { Started, Busy, Suspended, Muted, Unavailable, InvalidName, LoadFailed, PlaybackFailed };
enum { PathSize = 96 };

// PCM WAVs under audio/. UI sounds may overlap; the voice source never interrupts a line.
Result PlayUiSound(const char *wavName, float gain = 1.0f);
Result PlayVoice(const char *wavName);
bool VoicePlaying();
bool VoiceBlocked();
unsigned VoiceId();
void StopVoice();
void Service();

} // namespace GameAudio

#pragma once

// Stand-ins for DataFile, ForkText and CommsQueue. The game sources leave their
// engine includes out when FORK_CHECKS is defined.

#include "../src/audio/GameAudio.h"
#include <cctype>
#include <cerrno>
#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <vector>

typedef std::uint8_t uint8;
typedef std::int8_t int8;
typedef std::uint16_t uint16;
typedef std::int16_t int16;
typedef std::uint32_t uint32;
typedef std::int32_t int32;
typedef std::uint16_t wchar;   // the game's text is 16 bits a character
#define nil nullptr

namespace Standins {

// What debug() and Error() were given, one line per call.
inline std::vector<std::string> &
Log()
{
	static std::vector<std::string> log;
	return log;
}

inline void
Print(const char *format, ...)
{
	char line[1024];
	va_list args;
	va_start(args, format);
	vsnprintf(line, sizeof(line), format, args);
	va_end(args);
	Log().push_back(line);
}

// How many log lines hold text.
inline int
Logged(const char *text)
{
	int n = 0;
	for (const std::string &line : Log())
		if (line.find(text) != std::string::npos)
			n++;
	return n;
}

// The files under DATA, by name. A name that is not here does not exist.
struct File
{
	std::string data;
	bool denied = false;      // cannot be opened, and not because it is missing
	bool readError = false;   // the first read stops half way without reaching the end
};

inline std::map<std::string, File> &
Files()
{
	static std::map<std::string, File> files;
	return files;
}

struct OpenFile
{
	const File *file = nullptr;
	std::size_t pos = 0;
	bool eof = false;
};

inline OpenFile &
Handle()
{
	static OpenFile handle;   // one file is open at a time
	return handle;
}

// CText::IsUiChinese
inline bool &
Chinese()
{
	static bool chinese = false;
	return chinese;
}

struct RadioState {
	uint32 now = 0;
	bool paused = false, replay = false, blocked = false, playing = false;
	unsigned attempts = 0, voiceId = 0;
	GameAudio::Result result = GameAudio::Result::Started;
};
static RadioState radio;
static float timeStep = 1.0f;   // CTimer::GetTimeStep: 50 is a second

} // namespace Standins

struct CTimer {
	static uint32 GetTimeInMilliseconds() { return Standins::radio.now; }
	static bool GetIsPaused() { return Standins::radio.paused; }
	static float GetTimeStep() { return Standins::timeStep; }
};
struct CReplay {
	static bool IsPlayingBack() { return Standins::radio.replay; }
};

// GameHooks.h. A copy: when the enum there changes, this one has to follow by hand.
enum ePlayerDownReason { PLAYERDOWN_WASTED, PLAYERDOWN_BUSTED, PLAYERDOWN_FAILED_MISSION };
namespace GameAudio {
inline bool VoiceBlocked() { return Standins::radio.blocked || Standins::radio.playing; }
inline unsigned VoiceId() { return Standins::radio.voiceId; }
inline void StopVoice() { Standins::radio.playing = false; }
inline Result PlayVoice(const char *)
{
	Standins::RadioState &radio = Standins::radio;
	++radio.attempts;
	if (VoiceBlocked())
		return Result::Busy;
	if (radio.result == Result::Started) {
		++radio.voiceId;
		radio.playing = true;
	}
	return radio.result;
}
} // namespace GameAudio

#define debug(f, ...) Standins::Print(f, ##__VA_ARGS__)
#define Error(f, ...) Standins::Print(f, ##__VA_ARGS__)

class CGeneral
{
public:
	static int GetRandomNumberInRange(int low, int) { return low; }

	// General.h: false when the two are the same but for case.
	static bool faststricmp(const char *str1, const char *str2)
	{
		for (; *str1; str1++, str2++) {
			if (toupper((unsigned char)*str1) != toupper((unsigned char)*str2))
				return true;
		}
		return *str2 != '\0';
	}
};

class CFileMgr
{
public:
	static void SetDir(const char *) {}

	// FileMgr.cpp: a handle above 0, or 0 with errno set.
	static int OpenFile(const char *file, const char *)
	{
		auto found = Standins::Files().find(file);
		if (found == Standins::Files().end()) {
			errno = ENOENT;
			return 0;
		}
		if (found->second.denied) {
			errno = EACCES;
			return 0;
		}
		Standins::Handle() = Standins::OpenFile();
		Standins::Handle().file = &found->second;
		return 1;
	}

	static std::size_t Read(int, char *buf, std::size_t len)
	{
		Standins::OpenFile &h = Standins::Handle();
		std::size_t left = h.file->data.size() - h.pos;
		if (h.file->readError)
			left /= 2;
		else if (len > left)
			h.eof = true;   // as fread: the end is noticed by reading past it
		const std::size_t n = len < left ? len : left;
		memcpy(buf, h.file->data.data() + h.pos, n);
		h.pos += n;
		return n;
	}

	// FileMgr.cpp answers with feof.
	static int GetErrorReadWrite(int) { return Standins::Handle().eof; }

	static int CloseFile(int)
	{
		Standins::Handle() = Standins::OpenFile();
		return 0;
	}
};

// ControllerConfig.h: the names of the controls, as "~k~~NAME~" spells them.
enum { MAX_CONTROLLERACTIONS = 64 };

struct CControllerConfigManager
{
	wchar m_aActionNames[MAX_CONTROLLERACTIONS][40];
};

static CControllerConfigManager ControlsManager;   // the check program is one translation unit

class CText
{
public:
	static bool IsUiChinese(void) { return Standins::Chinese(); }
};

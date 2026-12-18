#include "common.h"
#ifndef MASTER
#include "Font.h"
#include "Frontend.h"
#include "Timer.h"
#include "Text.h"

#define MAX_TIMERS (50)
#define MAX_MS_COLLECTED (40)

// enables frame time output
#define FRAMETIME

struct sTimeBar
{
	char name[20];
	uint32 startTime;
	uint32 endTime;
	int32 unk;
};

struct
{
	sTimeBar Timers[MAX_TIMERS];
	uint32 count;
} TimerBar;
float MaxTimes[MAX_TIMERS];
float MaxFrameTime;

uint32 curMS;
uint32 msCollected[MAX_MS_COLLECTED];
static uint32 sampleCount, lastDisplayFrame;
#ifdef FRAMETIME
uint32 FrameInitTime;
#endif

static float Milliseconds(uint32 start, uint32 end)
{
	return float(end - start) / CTimer::GetCyclesPerMillisecond();
}

void tbInit()
{
	TimerBar.count = 0;
	const uint32 frame = CTimer::GetFrameCounter();
	const bool interrupted = sampleCount && frame - lastDisplayFrame != 1;
	if (interrupted)
		curMS = sampleCount = 0;
	if ((frame & 0x7F) == 0 || interrupted) {
		memset(MaxTimes, 0, sizeof(MaxTimes));
#ifdef FRAMETIME
		MaxFrameTime = 0.0f;
#endif
	}
#ifdef FRAMETIME
	FrameInitTime = CTimer::GetCurrentTimeInCycles();
#endif
}

void tbStartTimer(int32 unk, Const char *name)
{
	if (TimerBar.count >= MAX_TIMERS || strlen(name) >= sizeof(TimerBar.Timers[0].name)) {
		Error("Timebars: cannot record %s\n", name);
		return;
	}
	sTimeBar &timer = TimerBar.Timers[TimerBar.count];
	if (strcmp(timer.name, name) != 0) {
		MaxTimes[TimerBar.count] = 0.0f;
		strcpy(timer.name, name);
	}
	timer.unk = unk;
	timer.endTime = timer.startTime = CTimer::GetCurrentTimeInCycles();
	++TimerBar.count;
}

void tbEndTimer(Const char* name)
{
	for (uint32 i = TimerBar.count; i > 0; --i) {
		sTimeBar &timer = TimerBar.Timers[i - 1];
		if (strcmp(name, timer.name) == 0) {
			timer.endTime = CTimer::GetCurrentTimeInCycles();
			return;
		}
	}
	Error("Timebars: no start for %s\n", name);
}

float Diag_GetFPS()
{
	if (sampleCount < 2)
		return 0.0f;
	const uint32 newest = (curMS + MAX_MS_COLLECTED - 1) % MAX_MS_COLLECTED;
	const uint32 oldest = (curMS + MAX_MS_COLLECTED - sampleCount) % MAX_MS_COLLECTED;
	const uint32 span = msCollected[newest] - msCollected[oldest];
	return span ? 1000.0f * (sampleCount - 1) / span : 0.0f;
}

void tbDisplay()
{
	char temp[200];
	wchar wtemp[200];

#ifdef FRAMETIME
	const uint32 FrameEndTime = CTimer::GetCurrentTimeInCycles();
#endif

	lastDisplayFrame = CTimer::GetFrameCounter();
	msCollected[curMS] = RsTimer();
	curMS = (curMS + 1) % MAX_MS_COLLECTED;
	if (sampleCount < MAX_MS_COLLECTED)
		++sampleCount;
	CFont::SetBackgroundOff();
	CFont::SetBackgroundColor(CRGBA(0, 0, 0, 128));
	CFont::SetScale(0.48f, 1.12f);
	CFont::SetCentreOff();
	CFont::SetJustifyOff();
	CFont::SetWrapx(SCREEN_STRETCH_X(DEFAULT_SCREEN_WIDTH));
	CFont::SetRightJustifyOff();
	CFont::SetPropOn();
	CFont::SetFontStyle(FONT_STANDARD);
	const float fps = Diag_GetFPS();
	if (fps > 0.0f)
		sprintf(temp, "FPS: %.2f", fps);
	else
		strcpy(temp, "FPS: --");
	AsciiToUnicode(temp, wtemp);
	CFont::SetColor(CRGBA(255, 255, 255, 255));
	if (!CMenuManager::m_PrefsMarketing || !CMenuManager::m_PrefsDisableTutorials) {
		CFont::PrintString(RsGlobal.maximumWidth * (4.0f / DEFAULT_SCREEN_WIDTH), RsGlobal.maximumHeight * (4.0f / DEFAULT_SCREEN_HEIGHT), wtemp);

#ifndef FINAL
		// Timers output (my own implementation)
		for (uint32 i = 0; i < TimerBar.count; i++) {
			const sTimeBar &timer = TimerBar.Timers[i];
			if (timer.endTime >= timer.startTime) // A nested timer update can reset the cycle origin.
				MaxTimes[i] = Max(MaxTimes[i], Milliseconds(timer.startTime, timer.endTime));
			sprintf(temp, "%s: %.2f ms", timer.name, MaxTimes[i]);
			AsciiToUnicode(temp, wtemp);
			CFont::PrintString(RsGlobal.maximumWidth * (4.0f / DEFAULT_SCREEN_WIDTH), RsGlobal.maximumHeight * ((8.0f * (i + 2)) / DEFAULT_SCREEN_HEIGHT), wtemp);
		}

#ifdef FRAMETIME
		if (FrameEndTime >= FrameInitTime)
			MaxFrameTime = Max(MaxFrameTime, Milliseconds(FrameInitTime, FrameEndTime));
		sprintf(temp, "Frame Time: %.2f ms", MaxFrameTime);
		AsciiToUnicode(temp, wtemp);

		CFont::PrintString(RsGlobal.maximumWidth * (4.0f / DEFAULT_SCREEN_WIDTH), RsGlobal.maximumHeight * ((8.0f * (TimerBar.count + 4)) / DEFAULT_SCREEN_HEIGHT), wtemp);
#endif // FRAMETIME
#endif // !FINAL
	}
}
#endif // !MASTER

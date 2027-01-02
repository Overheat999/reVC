#ifndef REVC_WIN_FRAME_PACER_H
#define REVC_WIN_FRAME_PACER_H

#include <windows.h>
#include <mmsystem.h>
#include <math.h>

class WinFramePacer
{
	HANDLE timer = NULL;
	bool triedTimer = false;
	bool highResolution = false;
	bool finePeriod = false;
	bool triedPeriod = false;
	bool menu = false;
	int target = -1, refresh = 0, cachedHz = -1;
	DWORD checkedAt = 0;
	double deadline = 0.0, shown = 0.0;
	int earlyPresents = 0;

	int DisplayHz(HWND window)
	{
		const DWORD now = GetTickCount();
		if(cachedHz >= 0 && now - checkedAt < 1000)
			return cachedHz;
		checkedAt = now;
		MONITORINFOEXA info = {};
		DEVMODEA mode = {};
		info.cbSize = sizeof(info);
		mode.dmSize = sizeof(mode);
		HMONITOR monitor = MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST);
		if(GetMonitorInfoA(monitor, &info) && EnumDisplaySettingsA(info.szDevice, ENUM_CURRENT_SETTINGS, &mode) &&
		   mode.dmDisplayFrequency > 1)
			cachedHz = int(mode.dmDisplayFrequency);
		else{
			if(cachedHz != 0)
				debug("Frame pacing: unknown display rate, using software limit\n");
			cachedHz = 0;
		}
		return cachedHz;
	}

	void RestorePeriod()
	{
		triedPeriod = false;
		if(finePeriod){
			timeEndPeriod(1);
			finePeriod = false;
		}
	}

	void Wait(double ms)
	{
		if(!triedTimer){
			triedTimer = true;
			typedef HANDLE (WINAPI *CreateTimer)(LPSECURITY_ATTRIBUTES, LPCWSTR, DWORD, DWORD);
			CreateTimer create = (CreateTimer)GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "CreateWaitableTimerExW");
			if(create)
				timer = create(NULL, NULL, 0x2 /* HIGH_RESOLUTION */, SYNCHRONIZE | TIMER_MODIFY_STATE);
			highResolution = timer != NULL;
			if(!highResolution){
				timer = CreateWaitableTimerW(NULL, FALSE, NULL);
				debug("Frame pacing: high resolution timer unavailable, using %s\n",
				      timer ? "standard timer" : "message timeout");
			}
		}
		if(!highResolution && !triedPeriod){
			triedPeriod = true;
			finePeriod = timeBeginPeriod(1) == TIMERR_NOERROR;
			if(!finePeriod)
				debug("Frame pacing: 1 ms timer resolution unavailable\n");
		}
		const DWORD timeout = DWORD(ceil(ms));
		if(timer){
			LARGE_INTEGER due;
			due.QuadPart = -LONGLONG(ceil(ms * 10000.0));
			if(SetWaitableTimer(timer, &due, 0, NULL, NULL, FALSE)){
				DWORD result = MsgWaitForMultipleObjectsEx(1, &timer, timeout + 2, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
				if(result != WAIT_OBJECT_0)
					CancelWaitableTimer(timer);
				if(result != WAIT_FAILED)
					return;
			}
			debug("Frame pacing: timer failed (%lu), using message timeout\n", GetLastError());
			CloseHandle(timer);
			timer = NULL;
			highResolution = false;
		}
		// Round the last-resort timeout once; never busy-poll a sub-millisecond remainder.
		const DWORD coarse = ms >= 1.0 ? DWORD(ms + 0.5) : 1;
		if(MsgWaitForMultipleObjectsEx(0, NULL, coarse, QS_ALLINPUT, MWMO_INPUTAVAILABLE) == WAIT_FAILED)
			Sleep(coarse);
	}

public:
	~WinFramePacer()
	{
		RestorePeriod();
		if(timer)
			CloseHandle(timer);
	}

	static double Now()
	{
		static const double msPerTick = [](){
			LARGE_INTEGER frequency;
			return QueryPerformanceFrequency(&frequency) ? 1000.0 / frequency.QuadPart : 0.0;
		}();
		LARGE_INTEGER ticks;
		return msPerTick && QueryPerformanceCounter(&ticks) ? ticks.QuadPart * msPerTick : double(timeGetTime());
	}

	void Reset()
	{
		RestorePeriod();
		target = cachedHz = -1;
	}

	int PacingHz() const { return target > 0 && earlyPresents < 4 ? refresh : 0; }

	double Remaining(double now, int fps, bool inMenu, int hz)
	{
		if(target != fps || menu != inMenu || refresh != hz || now + 1001.0 < deadline){
			RestorePeriod();
			target = fps;
			menu = inMenu;
			refresh = hz;
			deadline = now;
			shown = 0.0;
			earlyPresents = 0;
		}
		if(!target)
			return 0.0;
		const double period = 1000.0 / target;
		const double tolerance = triedTimer && !timer ? fmin(0.5, period * 0.1) : 0.0;
		if(now + tolerance < deadline)
			return deadline - now;
		// The message timeout rounds to whole milliseconds and may wake one tick late.
		// Correct that drift, but do not catch up after a stall.
		const double slack = fmin(2.25, period / 3.0);
		deadline = (now - deadline < slack ? deadline : now) + period;
		return 0.0;
	}

	void Presented(double now)
	{
		if(target <= 0 || !refresh || earlyPresents >= 4)
			return;
		// Drivers may ignore the requested swap interval. Keep the software
		// deadline if four successive presents beat the cap by more than 2%.
		earlyPresents = shown > 0.0 && now - shown < 980.0 / target ? earlyPresents + 1 : 0;
		shown = now;
		if(earlyPresents == 4){
			debug("Frame pacing: VSync not pacing frames, using software limit\n");
			return;
		}
		// Present supplies the last refresh. Do not wait for it twice.
		const int intervals = int(ceil(double(refresh) / target - 0.02));
		deadline = intervals <= 1 ? now : now + (intervals - 1 + 0.1) * 1000.0 / refresh;
	}

	bool Ready(HWND window, int fps, bool inMenu, bool vsync)
	{
		const int hz = fps && vsync ? DisplayHz(window) : 0;
		const double remaining = Remaining(Now(), fps, inMenu, hz);
		if(remaining <= 0.0)
			return true;
		Wait(remaining);
		return false;
	}
};

#endif

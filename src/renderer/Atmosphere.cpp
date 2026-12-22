#include "common.h"

#ifdef ACE_SKY_WEATHER
#include "Atmosphere.h"
#include "Clock.h"
#include "Timecycle.h"
#include "Weather.h"
#include "ZoneCull.h"

float CAtmosphere::ms_fSunVisibility = 1.0f;

// A fully fogged sky keeps a trace of its gradient.
#define SKY_FOG_BLEND_MAX (0.85f)

float
CAtmosphere::GetOvercast(void)
{
	return Clamp(Max(CWeather::Rain, Max(CWeather::CloudCoverage, CWeather::Foggyness * 0.85f)), 0.0f, 1.0f);
}

float
CAtmosphere::GetSunHorizonVisibility(void)
{
	// Same ramp as the ocean shader's sun glint.
	return Clamp((CTimeCycle::GetSunDirection().z + 0.05f) / 0.20f, 0.0f, 1.0f);
}

float
CAtmosphere::GetStarIntensity(void)
{
	// Vanilla schedule from CClouds::Render: fade in during hour 22, fade out during hour 5.
	const int hours = CClock::GetHours();
	float night;
	if(hours > 22 || hours < 5)
		night = 1.0f;
	else if(hours == 22)
		night = CClock::GetMinutes() / 60.0f;
	else if(hours == 5)
		night = (60 - CClock::GetMinutes()) / 60.0f;
	else
		return 0.0f;
	const float coverage = Max(CWeather::Foggyness, CWeather::CloudCoverage);
	return night * Clamp(1.0f - coverage, 0.0f, 1.0f);
}

float
CAtmosphere::GetSkyFogBlend(void)
{
	return Clamp(CWeather::Foggyness, 0.0f, 1.0f) * SKY_FOG_BLEND_MAX;
}

float
CAtmosphere::GetLightningFlash(void)
{
	// Same condition main.cpp uses to clear the frame to white.
	return CWeather::LightningFlash && !CCullZones::CamNoRain() ? 1.0f : 0.0f;
}

#endif

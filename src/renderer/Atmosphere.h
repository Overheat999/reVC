#pragma once

// Weather-derived values shared by the sky, ocean and terrain shaders, so each effect
// reads one definition instead of recomputing its own. Display only: CWeather, the
// scripts and the save format take nothing from here.
//
// Phase 1 derives everything from CWeather, CClock and CTimeCycle on demand. Later
// phases add smoothed rain and cloud state together with the effects that consume it.
class CAtmosphere
{
	static float ms_fSunVisibility;
public:
	// Rain, cloud cover and fog combined, 0..1. Same formula the ocean shader has used since v60.
	static float GetOvercast(void);
	// Share of sunlight that gets past the clouds, 0..1. Set by CSkyFx::RenderSky() each frame;
	// 1 whenever the cloud layer is not drawn.
	static float GetSunVisibility(void) { return ms_fSunVisibility; }
	static void SetSunVisibility(float visibility) { ms_fSunVisibility = visibility; }
	// Sun visibility for surfaces that already dim themselves by GetOvercast().
	static float GetSunLitScale(void) { return 1.0f - (1.0f - GetSunVisibility()) * (1.0f - GetOvercast()); }
	// Fades the sun in and out across the horizon, 0..1.
	static float GetSunHorizonVisibility(void);
	// Night-time star brightness, 0..1, following the vanilla star schedule and cloud dimming.
	static float GetStarIntensity(void);
	// How far the sky moves towards the fog colour in foggy weather, 0..1.
	static float GetSkyFogBlend(void);
	// 1 while a lightning flash is lighting the sky.
	static float GetLightningFlash(void);
};

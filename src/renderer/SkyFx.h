#pragma once

// Sky and weather rendering front end.
// Phase 1: the full-screen sky shader. Phase 2: layered rain and the lightning bolt.
class CSkyFx
{
	static bool ms_bSkyDrawn;
public:
	enum {
		QUALITY_AUTO,	// low on Intel adapters, high elsewhere
		QUALITY_LOW,
		QUALITY_HIGH
	};

	static bool Enable;		// Debug menu, session only
	static int32 Quality;		// reVC.ini [Rendering] AceSkyQuality
	static float SunHaloStrength;	// Debug menu, session only
	static bool RainEnable;		// Debug menu, session only
	static float RainStrength;	// Debug menu, session only

	static void Shutdown(void);
	// Draws the sky over the vanilla background. Returns false when it is disabled or
	// unavailable, which leaves the vanilla background in place.
	static bool RenderSky(void);
	// Result of the most recent RenderSky() call.
	static bool IsSkyDrawnThisFrame(void) { return ms_bSkyDrawn; }

	// True while the layered rain stands in for the vanilla screen drops and rain streaks.
	static bool IsRainCurtainActive(void) { return RainEnable; }
	// Draws the rain layers and the lightning bolt. Returns false when the layered rain is
	// disabled, in which case the caller draws the vanilla streaks.
	static bool RenderRain(void);
};

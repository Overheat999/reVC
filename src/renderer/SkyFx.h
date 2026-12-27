#pragma once

// Sky and weather rendering front end.
// Phase 1: the full-screen sky shader. Phase 2: layered rain and the lightning bolt.
// Phase 3: the cloud layer inside the sky shader.
class CSkyFx
{
	static bool ms_bSkyDrawn;
	static bool ms_bCloudLayerDrawn;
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
	static bool CloudEnable;	// Debug menu, session only; needs Enable
	static float CloudAmount;	// Debug menu, session only

	static void Shutdown(void);
	// Draws the sky over the vanilla background. Returns false when it is disabled or
	// unavailable, which leaves the vanilla background in place.
	static bool RenderSky(void);
	// Result of the most recent RenderSky() call.
	static bool IsSkyDrawnThisFrame(void) { return ms_bSkyDrawn; }
	// True when the most recent RenderSky() call drew the cloud layer, which stands in for the
	// vanilla low and fluffy cloud sprites. Stays true above the altitude where the layer fades out.
	static bool IsCloudLayerActive(void) { return ms_bCloudLayerDrawn; }

	// True while the layered rain stands in for the vanilla screen drops and rain streaks.
	static bool IsRainCurtainActive(void) { return RainEnable; }
	// Draws the rain layers and the lightning bolt. Returns false when the layered rain is
	// disabled, in which case the caller draws the vanilla streaks.
	static bool RenderRain(void);
	// Snaps the smoothed rain level to CWeather::Rain (used by forced/debug weather switches).
	static void SnapRain(void);
	// GAMESTAGE_RESET: the smoothed rain state of the session before is not carried over.
	static void ResetRain(void);
};

#pragma once

// Sun lens flare: starburst, anamorphic streak, ghosts and veiling glare.
// The share of the sun's disc in view is measured with a hardware occlusion query, so vehicles,
// peds and the player's own aircraft hide the sun as buildings do.
class CLensFlare
{
public:
	enum {
		MODE_OFF,	// vanilla flare sprites and line-of-sight test
		MODE_LITE,	// no full-screen veil, no chromatic ring
		MODE_FULL
	};

	static int32 Mode;		// reVC.ini [Rendering] AceLensFlare
	static float Intensity;		// reVC.ini [Rendering] AceLensFlareIntensity

	static void Shutdown(void);
	// Issues the occlusion query and draws the flare. Call after everything 3D has been drawn.
	static void Render(void);

	// True while this class replaces the vanilla sun flare sprites.
	static bool IsActive(void);
	// True while the occlusion query delivers results; otherwise callers use the vanilla ray.
	static bool HasMeasuredSun(void);
	// Smoothed share of the sun's disc not hidden by geometry, 0..1.
	static float GetSunInView(void);
};

#pragma once

// 3D grass tufts on the vanilla grass surfaces. Everything is generated at run time from the
// game's own ground meshes and a procedural texture; nothing is loaded from disk.
class CGrass
{
public:
	enum {
		QUALITY_AUTO,	// low on Intel adapters, high elsewhere
		QUALITY_LOW,
		QUALITY_HIGH
	};

	static bool Enable;		// reVC.ini [Rendering] AceGrass
	static int32 Quality;		// reVC.ini [Rendering] AceGrassQuality
	static float Brightness;	// Debug menu, session only

	// Draws the tufts. Call after the opaque world and before water and transparent entities.
	static void Render(void);
	static void Shutdown(void);
};

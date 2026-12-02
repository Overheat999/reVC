#ifndef __GTA_DISTANTCARS_H__
#define __GTA_DISTANTCARS_H__

#include "common.h"

#ifdef EXTENDED_RENDER_DISTANCE

class CDistantCars
{
public:
	static bool gbEnabled;

	static void Init(void);
	static void Shutdown(void);
	static void Render(void);
};

#endif // EXTENDED_RENDER_DISTANCE

#endif // __GTA_DISTANTCARS_H__

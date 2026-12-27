#pragma once

#include "common.h"

#ifdef USS_NIMITZ_CARRIER

class CVehicle;

// ============================================================================
// USS Nimitz (CVN-68) Carrier Configuration (Site 2: NW Ocean)
// ============================================================================

// Reserved Flight Deck Helicopter Slot:
//   Set to -1 to keep the helo pad reserved (empty) until your custom SA
//   helicopter model (e.g. Black Hawk / Seahawk) is added.
//   To enable immediately with a vanilla heli, change -1 to MI_POLMAV or MI_MAVERICK,
//   or call CNimitzMgr::SetReservedHeliModel(...) at runtime.
#ifndef NIMITZ_RESERVED_HELI_MODEL
#define NIMITZ_RESERVED_HELI_MODEL 4807
#endif

#ifndef NIMITZ_RESERVED_HELI_COLOR1
#define NIMITZ_RESERVED_HELI_COLOR1 (-1)
#endif

#ifndef NIMITZ_RESERVED_HELI_COLOR2
#define NIMITZ_RESERVED_HELI_COLOR2 (-1)
#endif

// Set to 0 to disable the waterline rescue Sea Sparrow moored beside Elevator 2.
#ifndef NIMITZ_ENABLE_RESCUE_SEASPAR
#define NIMITZ_ENABLE_RESCUE_SEASPAR 1
#endif

class CNimitzMgr
{
public:
	static void Init(void);
	static void Shutdown(void);
	static void Update(void);

	// True once wnimitz1 + dynamic part models are verified present in CModelInfo.
	static bool IsCarrierPresent(void);

	// Ownership query used by CPools::SaveVehiclePool so unowned display aircraft
	// are never written into disk saves.
	static bool IsManagedVehicle(const CVehicle *pVeh);
	// The carrier's blip on the radar. It is built again after a load, so saves leave it out.
	static bool OwnsRadarBlip(int32 arrayIndex);

	// Carrier world anchor (2D/3D) for external modules.
	static CVector GetCarrierOrigin(void);
	static CVector GetReservedHeliSpotWorldPos(void);

	// Runtime pluggable interface for the reserved Flight Deck helicopter slot.
	// Pass modelId < 0 to clear/disable the slot.
	static void SetReservedHeliModel(int32 modelId, int16 color1 = -1, int16 color2 = -1);
	static int32 GetReservedHeliModel(void);

#ifdef GTA_REPLAY
	static void SaveForReplay(void);
	static void RestoreAfterReplay(void);
#endif
};

#endif // USS_NIMITZ_CARRIER

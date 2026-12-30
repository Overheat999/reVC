#include "common.h"

#include "OwnedCars.h"
#include "Font.h"
#include "General.h"
#include "ModelInfo.h"
#include "PlayerInfo.h"
#include "SaveExtRegistry.h"
#include "Vehicle.h"

#include "Messages.h"
#include "debugmenu.h"

static_assert(MAX_MODEL_NAME <= Owned::NAME_BYTES, "a model's name does not fit a car of the save");

static Owned::Fleet s_fleet;   // what the save holds; no car and nothing fitted at the start

static CBaseModelInfo *
VehicleModel(int32 modelId)
{
	if (modelId < 0 || modelId >= MODELINFOSIZE)
		return nil;
	CBaseModelInfo *mi = CModelInfo::GetModelInfo(modelId);
	return mi != nil && mi->GetModelType() == MITYPE_VEHICLE ? mi : nil;
}

int32
COwnedCars::GetCount(void)
{
	return s_fleet.count;
}

const Owned::Car *
COwnedCars::Get(int32 index)
{
	return index >= 0 && index < s_fleet.count ? &s_fleet.cars[index] : nil;
}

int32
COwnedCars::GetModel(int32 index)
{
	const Owned::Car *car = Get(index);
	if (car == nil)
		return -1;
	// Vehicles only: an object of the map may have the name of a car.
	for (int32 id = 0; id < MODELINFOSIZE; id++) {
		CBaseModelInfo *mi = VehicleModel(id);
		if (mi != nil && !CGeneral::faststricmp(mi->GetModelName(), car->model))
			return id;
	}
	return -1;
}

int32
COwnedCars::Find(int32 modelId)
{
	CBaseModelInfo *mi = VehicleModel(modelId);
	return mi != nil ? Owned::Find(s_fleet, mi->GetModelName()) : -1;
}

int32
COwnedCars::Add(int32 modelId, int32 colour)
{
	CBaseModelInfo *mi = VehicleModel(modelId);
	return mi != nil ? Owned::Add(s_fleet, mi->GetModelName(), colour) : -1;
}

bool
COwnedCars::Remove(int32 index)
{
	return Owned::Remove(s_fleet, index);
}

bool
COwnedCars::SetColour(int32 index, int32 colour)
{
	return Owned::SetColour(s_fleet, index, colour);
}

int32
COwnedCars::GetDurability(void)
{
	// A step of a later version counts as the highest this build knows; the save keeps it as it is.
	return s_fleet.durability < Owned::DURABILITY_STEPS ? s_fleet.durability : Owned::DURABILITY_STEPS - 1;
}

int32
COwnedCars::GetDurabilityPercent(void)
{
	return Owned::DurabilityPercent(s_fleet.durability);
}

bool
COwnedCars::SetDurability(int32 step)
{
	return Owned::SetDurability(s_fleet, step);
}

bool
COwnedCars::HasBulletproofTyres(void)
{
	return (s_fleet.fittings & Owned::FIT_TYRES) != 0;
}

void
COwnedCars::SetBulletproofTyres(bool on)
{
	Owned::SetFitting(s_fleet, Owned::FIT_TYRES, on);
}

// ---------------------------------------------------------------------------
// The save
// ---------------------------------------------------------------------------

void
COwnedCars::SaveChunk(CSaveWriter &w)
{
	uint8 raw[Owned::SAVE_BYTES];
	w.PutBytes(raw, Owned::Write(s_fleet, raw, sizeof(raw)));
}

static bool
FetchSave(void *from, uint8 *to, uint32 count)
{
	return static_cast<CSaveReader *>(from)->GetBytes(to, count);
}

bool
COwnedCars::LoadChunk(uint16, CSaveReader &r)
{
	if (!Owned::Read(FetchSave, &r, s_fleet))
		return false;
	debug("OwnedCars: %d in the save, they stand %d%%, fittings %X\n", s_fleet.count,
		Owned::DurabilityPercent(s_fleet.durability), s_fleet.fittings);
	return true;
}

void
COwnedCars::ResetSaveState(void)
{
	Owned::Clear(s_fleet);
}

// ---------------------------------------------------------------------------
// Debug menu
// ---------------------------------------------------------------------------

#ifdef DEBUGMENU
static void
Say(const char *line)
{
	static wchar shown[200];
	AsciiToUnicode(line, shown);
	CMessages::AddMessageJumpQ(shown, 6000, 0);
	debug("OwnedCars: %s\n", line);
}

// The car the player sits in becomes his; one he owns already takes its colour.
static void
DebugOwn(void)
{
	char line[120];
	const CVehicle *car = FindPlayerVehicle();
	if (car == nil) {
		Say("sit in the car that is to be yours");
		return;
	}
	const int32 colour = car->m_currentColour1;
	const int32 owned = COwnedCars::Find(car->GetModelIndex());
	const int32 index = owned >= 0 ? owned : COwnedCars::Add(car->GetModelIndex(), colour);
	if (owned >= 0) {
		COwnedCars::SetColour(owned, colour);
		sprintf(line, "you own a %s already: its colour is %d now", s_fleet.cars[owned].model, colour);
	} else if (index >= 0) {
		sprintf(line, "car %d of %d is yours: %s, colour %d", index + 1, (int)Owned::MAX_CARS, s_fleet.cars[index].model, colour);
	} else {
		sprintf(line, s_fleet.count >= Owned::MAX_CARS ? "you have all the cars you can: %d" : "this one cannot be kept (%d cars)", s_fleet.count);
	}
	Say(line);
}

static void
DebugDisownLast(void)
{
	char line[80];
	if (s_fleet.count == 0) {
		Say("you own no car");
		return;
	}
	sprintf(line, "%s is no longer yours", s_fleet.cars[s_fleet.count - 1].model);
	COwnedCars::Remove(s_fleet.count - 1);
	Say(line);
}

static void
DebugDisownAll(void)
{
	s_fleet.count = 0;
	Say("you own no car now; what is fitted stays");
}

static void
DebugDurability(void)
{
	char line[80];
	COwnedCars::SetDurability((COwnedCars::GetDurability() + 1) % Owned::DURABILITY_STEPS);
	sprintf(line, "your cars stand %d%% now", COwnedCars::GetDurabilityPercent());
	Say(line);
}

static void
DebugTyres(void)
{
	COwnedCars::SetBulletproofTyres(!COwnedCars::HasBulletproofTyres());
	Say(COwnedCars::HasBulletproofTyres() ? "your cars have bulletproof tyres now" : "your cars have ordinary tyres now");
}

static void
DebugList(void)
{
	char line[190];
	int32 length = sprintf(line, "%d%%, %s tyres, %d of %d cars:", COwnedCars::GetDurabilityPercent(),
		COwnedCars::HasBulletproofTyres() ? "bulletproof" : "ordinary", s_fleet.count, (int)Owned::MAX_CARS);
	for (int32 i = 0; i < s_fleet.count; i++) {
		const Owned::Car &car = s_fleet.cars[i];
		const int32 model = COwnedCars::GetModel(i);
		debug("OwnedCars: %2d %-20s model %d%s, colour %d%s\n", i + 1, car.model, model,
			model < 0 ? " (not in this game)" : "", car.colour,
			(car.flags & Owned::CAR_COLOURED) ? "" : " (the model's own)");
		// The screen has room for some of them; the log has them all.
		if (length + 2 + Owned::NAME_BYTES < (int32)sizeof(line))
			length += sprintf(line + length, " %s%s", car.model, model < 0 ? "?" : "");
	}
	Say(line);
}

void
COwnedCars::RegisterDebugMenu(void)
{
	DebugMenuAddCmd("Debug", "Owned cars: own the car I am in", DebugOwn);
	DebugMenuAddCmd("Debug", "Owned cars: disown the last", DebugDisownLast);
	DebugMenuAddCmd("Debug", "Owned cars: disown all", DebugDisownAll);
	DebugMenuAddCmd("Debug", "Owned cars: next durability step", DebugDurability);
	DebugMenuAddCmd("Debug", "Owned cars: tyres on/off", DebugTyres);
	DebugMenuAddCmd("Debug", "Owned cars: list", DebugList);
}
#endif

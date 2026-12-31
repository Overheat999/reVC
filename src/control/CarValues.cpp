#include "common.h"

#include "CarValues.h"
#include "DataFile.h"
#include "General.h"
#include "ModelInfo.h"

static const char kFile[] = "car_values.ini";
static const char *const kTierNames[CCarValues::NUM_TIERS] = { "low", "mid", "high" };

enum { MODEL_NOT_LOOKED_UP = -2 };

static CarValue s_cars[CCarValues::MAX_CARS];
static int32 s_numCars;

void
CCarValues::Load(void)
{
	s_numCars = 0;
	CarValue cur;
	bool present = false;
	// A ';' ends a line wherever it stands: no value of this file holds one.
	const bool ok = DataFile::ReadSections(kFile, true, present,
		[&](const char *name, int row) -> bool {
			if (!DataFile::Identifier(name, sizeof(cur.name))) {
				DataFile::Warn(kFile, row, "a section is named as a car's model is: 1 to 23 letters, digits, _ or -");
				return false;
			}
			for (int32 i = 0; i < s_numCars; i++)
				if (DataFile::Same(s_cars[i].name, name)) {
					DataFile::Warn(kFile, row, "this car is in the file already");
					return false;
				}
			if (s_numCars == MAX_CARS) {
				DataFile::Warn(kFile, row, "the table is full");
				return false;
			}
			strcpy(cur.name, name);
			cur.value = 0;
			cur.tier = -1;
			cur.hot = false;
			cur.model = MODEL_NOT_LOOKED_UP;
			return true;
		},
		[&](const char *key, const char *value, int row) -> bool {
			int32 flag = 0;
			if (DataFile::Same(key, "Value") && DataFile::Integer(value, 1, 10000000, cur.value))
				return true;
			if (DataFile::Same(key, "Hot") && DataFile::Integer(value, 0, 1, flag)) {
				cur.hot = flag != 0;
				return true;
			}
			if (DataFile::Same(key, "Tier"))
				for (int32 t = 0; t < NUM_TIERS; t++)
					if (DataFile::Same(value, kTierNames[t])) {
						cur.tier = t;
						return true;
					}
			DataFile::Warn(kFile, row, "a car has Value = 1 to 10000000, Tier = low, mid or high, and may have Hot = 0 or 1");
			return false;
		},
		[&]() {
			if (cur.value > 0 && cur.tier >= 0)
				s_cars[s_numCars++] = cur;
			else
				debug("CarValues: %s in data/%s has no Value or no Tier and is left out\n", cur.name, kFile);
		});
	if (!ok)
		s_numCars = 0;   // a file that cannot be read to its end counts as no file
	if (!present)
		debug("CarValues: data/%s not found: no car has a value\n", kFile);
	else
		debug("CarValues: %d cars in data/%s\n", s_numCars, kFile);
}

// Vehicles only: an object of the map may have the name of a car.
static int32
ModelOf(const char *name)
{
	for (int32 id = 0; id < MODELINFOSIZE; id++) {
		CBaseModelInfo *mi = CModelInfo::GetModelInfo(id);
		if (mi == nil || mi->GetModelType() != MITYPE_VEHICLE || CGeneral::faststricmp(mi->GetModelName(), name))
			continue;
		return ((CVehicleModelInfo *)mi)->m_vehicleType == VEHICLE_TYPE_CAR ? id : -1;
	}
	return -1;
}

int32
CCarValues::GetCount(void)
{
	return s_numCars;
}

const CarValue *
CCarValues::Get(int32 index)
{
	if (index < 0 || index >= s_numCars)
		return nil;
	CarValue &car = s_cars[index];
	// Looked up once, when first asked for.
	if (car.model == MODEL_NOT_LOOKED_UP) {
		car.model = ModelOf(car.name);
		if (car.model < 0)
			debug("CarValues: the game has no car %s\n", car.name);
	}
	return &car;
}

const CarValue *
CCarValues::Find(int32 model)
{
	if (model < 0)
		return nil;
	for (int32 i = 0; i < s_numCars; i++) {
		const CarValue *car = Get(i);
		if (car->model == model)
			return car;
	}
	return nil;
}

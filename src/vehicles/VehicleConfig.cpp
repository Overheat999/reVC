#include "common.h"
#ifdef VEHICLE_EXT
#include "VehicleConfig.h"
#include "Vehicle.h"
#include "ModelInfo.h"

namespace VehicleConfig {
namespace {
struct Migration {
	int id;
	const char *model, *source;
	VehicleKind kind;
};

const Migration v53[] = {
	{190, "skimmer", "SEAPLANE", VehicleKind::WaterPlane},
	{248, "fighter", "FIGHTER", VehicleKind::FixedWing},
	{249, "f18", "FIGHTER", VehicleKind::FixedWing},
	{4800, "dodo", "DODO", VehicleKind::FixedWing},
	{4801, "su27", "FIGHTER", VehicleKind::FixedWing},
	{4802, "mig29", "FIGHTER", VehicleKind::FixedWing},
	{4803, "shamal", "SHAMAL", VehicleKind::FixedWing},
	{4804, "su25", "FIGHTER", VehicleKind::FixedWing},
	{4805, "f5f", "FIGHTER", VehicleKind::FixedWing},
	{4806, "f15e", "FIGHTER", VehicleKind::FixedWing},
	{155, "hunter", "HUNTER", VehicleKind::Rotor},
	{177, "seaspar", "SEASPAR", VehicleKind::Rotor},
	{195, "rcraider", "RCCOPTER", VehicleKind::Rotor},
	{199, "sparrow", "SPARROW", VehicleKind::Rotor},
	{217, "maverick", "MAVERICK", VehicleKind::Rotor},
	{218, "vcnmav", "COASTMAV", VehicleKind::Rotor},
	{227, "polmav", "POLMAV", VehicleKind::Rotor},
	{231, "rcgoblin", "RCGOBLIN", VehicleKind::Rotor},
	{4807, "uh60", "MAVERICK", VehicleKind::Rotor},
	{4808, "ah6", "SPARROW", VehicleKind::Rotor}
};

const char *const ratings[] = {
	"normal", "poorfamily", "richfamily", "executive", "worker", "big",
	"taxi", "moped", "motorbike", "leisureboat", "workerboat"
};
int traffic[ARRAY_SIZE(ratings)];
int16 slots[MODELINFOSIZE], models[VEHICLEMODELSIZE];
int count;
bool claimed[MAX_HANDLINGS], accepting, rejected, loading, sealed, published;

struct Binding {
	int16 id;
	char name[20], key[10];
};
Binding frozen[MAX_HANDLINGS];

VehicleKind Role(int id)
{
	return id >= 0 && id < MODELINFOSIZE && slots[id] >= 0 ?
		mod_HandlingManager.Kind(slots[id]) : VehicleKind::Invalid;
}

bool Matches(int id, const char *type, int h, int rating, int misc)
{
	const bool ignored = rating < 0;
	if (id == 165) return !strcmp(type, "heli") && h == HANDLING_HELI && ignored;
	if (id == 180 || id == 181)
		return !strcmp(type, "plane") && h == (id == 180 ? HANDLING_AIRTRAIN : HANDLING_DEADDODO) && ignored;
	const bool car = !strcmp(type, "car");
	if (car && Candidate(id) && !(misc == -1 || (misc >= 237 && misc <= 239) || (misc >= 250 && misc <= 256)))
		return false;
	switch (mod_HandlingManager.Kind(h)) {
	case VehicleKind::Road: return car && (ignored || rating <= 6);
	case VehicleKind::Bike: return !strcmp(type, "bike") && (ignored || rating == 7 || rating == 8);
	case VehicleKind::Boat: return !strcmp(type, "boat") && (ignored || rating == 9 || rating == 10);
	case VehicleKind::FixedWing:
	case VehicleKind::Rotor: return car && ignored;
	case VehicleKind::WaterPlane: return !strcmp(type, "boat") && ignored;
	default: return false;
	}
}
}

void Begin(void)
{
	memset(slots, -1, sizeof(slots));
	memset(claimed, 0, sizeof(claimed));
	memset(traffic, 0, sizeof(traffic));
	count = 0;
	rejected = published = loading = false;
	accepting = true;
}

void Reject(void) { rejected = true; }
bool LoadingProfiles(void) { return loading; }
bool Published(void) { return published; }
int ModelCount(void) { return count; }
int ModelAt(int i) { return i >= 0 && i < count ? models[i] : -1; }
bool IsWaterPlane(int id) { return Role(id) == VehicleKind::WaterPlane; }
bool IsRoad(int id) { return Role(id) == VehicleKind::Road; }

int Resolve(int id, const char *model, const char *type, const char *key, const char *rating, int misc)
{
	if (!accepting || (!Stock(id) && !Candidate(id)) || slots[id] >= 0) return -1;
	int h = mod_HandlingManager.GetHandlingId(key);
	if (h < 0 || Stock(id) != (h < NUMHANDLINGS) || ReservedKey(key)) return -1;
	for (const Migration &m : v53) {
		if (m.id != id) continue;
		if (!Same(model, m.model) || !Same(key, m.source)) return -1;
		char alias[HANDLING_NAME_LEN];
		snprintf(alias, sizeof(alias), "V53_%d", id);
		h = mod_HandlingManager.GetHandlingId(alias);
		if (h < NUMHANDLINGS || mod_HandlingManager.Kind(h) != m.kind) return -1;
		break;
	}
	int r = -1;
	if (strcmp(rating, "ignore")) {
		for (size_t i = 0; i < ARRAY_SIZE(ratings); ++i)
			if (!strcmp(rating, ratings[i])) r = (int)i;
		if (r < 0 || traffic[r] >= 64) return -1;
	}
	if (!Matches(id, type, h, r, misc)) return -1;
	if (h >= NUMHANDLINGS) {
		if (claimed[h] || count >= VEHICLEMODELSIZE) return -1;
		claimed[h] = true;
		models[count++] = (int16)id;
	}
	if (r >= 0) ++traffic[r];
	slots[id] = (int16)h;
	return h;
}

bool NeedsProfile(int id, bool rotor)
{
	if (id < 0 || id >= MODELINFOSIZE || slots[id] < NUMHANDLINGS) return false;
	const VehicleKind k = Role(id);
	return rotor ? k == VehicleKind::Rotor : k == VehicleKind::FixedWing || k == VehicleKind::WaterPlane;
}

int ProfileTarget(const char *name, bool rotor)
{
	int id = -1;
	return CModelInfo::GetModelInfo(name, &id) && NeedsProfile(id, rotor) ? id : -1;
}

bool Finish(void)
{
	if (!accepting || rejected) return Fail("default.ide", 0, "vehicle registration failed");
	accepting = false;
	for (int id = 0; id < MODELINFOSIZE; ++id) {
		if (slots[id] < 0 && !Stock(id)) continue;
		CBaseModelInfo *base = CModelInfo::GetModelInfo(id);
		if (!base || base->GetModelType() != MITYPE_VEHICLE || slots[id] < 0 ||
		    ((CVehicleModelInfo *)base)->m_handlingId != slots[id]) {
			Error("Vehicle: missing or replaced model %d\n", id);
			return false;
		}
		if (slots[id] < NUMHANDLINGS) continue;
		const char *name = base->GetModelName(), *key = ((CVehicleModelInfo *)base)->m_gameName;
		if (Candidate(id)) {
			for (int j = 0; j < MODELINFOSIZE; ++j) {
				CBaseModelInfo *other = CModelInfo::GetModelInfo(j);
				if (!other || j == id) continue;
				if (Same(name, other->GetModelName()) ||
				    (other->GetModelType() == MITYPE_VEHICLE && Same(key, ((CVehicleModelInfo *)other)->m_gameName))) {
					Error("Vehicle: duplicate name or display key: %d and %d\n", id, j);
					return false;
				}
			}
		}
		Binding &b = frozen[slots[id]];
		if (sealed && (id != b.id || !Same(name, b.name) || !Same(key, b.key)))
			return Fail("default.ide", 0, "changed binding; restart required");
		b.id = (int16)id;
		strcpy(b.name, name);
		strcpy(b.key, key);
	}
	for (int h = NUMHANDLINGS; h < mod_HandlingManager.Count(); ++h)
		if (!claimed[h]) {
			Error("Vehicle: orphan physics slot %d; check vehicle_handling.ini and IDE\n", h);
			return false;
		}
	if (!sealed) {
		loading = true;
		const bool ok = CVehicle::ReloadAircraftSpecs() && CVehicle::ReloadHeliSpecs();
		loading = false;
		if (!ok) return false;
		sealed = true;
	}
	published = true;
	for (int i = 0; i < count; ++i) {
		const int id = models[i];
		if ((CVehicle::GetAircraftSpecByModel(id) != nil) != NeedsProfile(id, false) ||
		    (CVehicle::GetHeliSpecByModel(id) != nil) != NeedsProfile(id, true)) {
			published = false;
			Error("Vehicle: invalid profile lookup for model %d\n", id);
			return false;
		}
	}
	return true;
}
}
#endif

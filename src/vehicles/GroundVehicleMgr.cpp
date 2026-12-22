#include "common.h"
#include "GroundVehicleMgr.h"
#include "Automobile.h"
#include "VehicleConfig.h"
#include "HandlingMgr.h"
#include "ModelIndices.h"
#include "ModelInfo.h"
#include "Replay.h"
#include "VehicleWeaponMgr.h"
#ifdef DEBUGMENU
#include "Hud.h"
#include "debugmenu.h"
extern void SpawnCar(int id);
#endif

namespace {
using namespace VehicleConfig;
const char fileName[] = "ground_vehicles.ini";
enum { MaxSpecs = 192 };
static_assert(LastId - FirstId + 2 <= MaxSpecs && (int)LastId < MODELINFOSIZE,
              "ground model range exceeds table");
static_assert(MAX_GROUND_DEFAULT_COLOURS == NUM_VEHICLE_COLOURS,
              "ground default colour table capacity mismatch");

struct GroundTable {
	CGroundVehicleSpec slots[MaxSpecs];
	int16 order[MaxSpecs];
	int32 count;
	bool present;
};

struct SavedColours {
	uint8 count;
	uint8 c1[NUM_VEHICLE_COLOURS];
	uint8 c2[NUM_VEHICLE_COLOURS];
	bool  captured;
};

struct SeenKeys {
	bool used[96];
	bool any;
};

struct Section {
	CGroundVehicleSpec car;
	CVehicleWeaponSpec extra;
	bool explicitNodeClass;
	int line;
};

GroundTable active, pending;
SavedColours stockColours[MaxSpecs];
Section sections[MaxSpecs];
CVehicleWeaponSpec batch[MAX_VEHICLE_WEAPON_SPECS];
int numSections, batchCount;
bool seeded, ready;

int SlotOf(int id)
{
	return id == MI_RHINO ? 0 : (Candidate(id) && IsRoad(id) ? 1 + id - FirstId : -1);
}

int ModelIdOfSlot(int slot)
{
	return slot == 0 ? (int)MI_RHINO : (slot > 0 && slot < MaxSpecs ? FirstId + slot - 1 : -1);
}

CGroundVehicleSpec DefaultCar(bool builtin)
{
	CGroundVehicleSpec g = {};
	g.nModelId = -1;
	g.paint.saturation = g.paint.brightness = g.paint.diffuse = g.paint.reflection = 1.0f;
	g.nAudioCloneIdx = -1;
	g.fArmorDamageScale = g.fCollisionDamageScale = 1.0f;
	if (builtin) {
		strcpy(g.szSectionName, "rhino");
		strcpy(g.szGameNameKey, "RHINO");
		strcpy(g.szAudioClone, "rhino");
		g.nModelId = MI_RHINO;
		g.nAudioCloneIdx = MI_RHINO - MI_FIRST_VEHICLE;
		g.eCategory = GROUND_CAT_TANK;
		g.eArmorClass = GROUND_ARMOR_HEAVY_MBT;
		g.fCollisionDamageScale = 0.15f;
		g.bBulletproofTyres = g.bTrackedNoSteer = g.bCrushCars = true;
		g.bImmuneSelfBlast = g.bNoPayNSpray = g.bMilitaryRadio = true;
		g.bNoHeadlights = g.bTurretWindscreen = g.bHostileAirPriority = true;
		g.bLawEnforcement = g.bLockInitially = true;
	}
	return g;
}

void ClearTable(GroundTable &t)
{
	t.count = 0;
	t.present = false;
	for (auto &slot : t.slots)
		slot = DefaultCar(false);
	t.slots[0] = DefaultCar(true);
}

template<size_t N>
bool Display(const char *text, wchar (&out)[N])
{
	const uint8 *p = (const uint8 *)text;
	size_t n = 0;
	while (*p) {
		const uint32 c = *p++;
		uint32 v = c;
		if (c >= 0x80) {
			if (c < 0xC2 || c > 0xEF) return false;
			const int more = c < 0xE0 ? 1 : 2;
			v &= more == 1 ? 31 : 15;
			for (int j = 0; j < more; ++j) {
				if ((*p & 0xC0) != 0x80) return false;
				v = (v << 6) | (*p++ & 63);
			}
			if ((more == 2 && v < 0x800) || (v >= 0xD800 && v <= 0xDFFF))
				return false;
		}
		if (v < 32 || v == 127 || v == '~' || n + 1 >= N) return false;
		out[n++] = (wchar)v;
	}
	out[n] = 0;
	return n != 0;
}

template<size_t N>
bool CopyId(char (&dst)[N], const char *src)
{
	if (!Identifier(src, N)) return false;
	strcpy(dst, src);
	return true;
}

template<size_t N>
bool CopyAudioPath(char (&dst)[N], const char *src)
{
	if (Same(src, "none")) {
		dst[0] = '\0';
		return true;
	}
	if (!AudioPath(src, N)) return false;
	strcpy(dst, src);
	return true;
}

bool ParseDefaultColours(char *value, CGroundVehicleSpec &g)
{
	if (Same(value, "none")) {
		g.nDefaultColourCount = 0;
		return true;
	}
	const bool paletteLoaded = CVehicleModelInfo::ms_vehicleColourTable[0].alpha == 0xFF;
	uint8 c1[MAX_GROUND_DEFAULT_COLOURS], c2[MAX_GROUND_DEFAULT_COLOURS];
	uint8 count = 0;
	char *p = value;
	while (true) {
		char *semi = strchr(p, ';');
		if (semi) *semi = '\0';
		char *pair = Trim(p);
		if (!*pair || count >= MAX_GROUND_DEFAULT_COLOURS) return false;
		char *comma = strchr(pair, ',');
		if (!comma || strchr(comma + 1, ',')) return false;
		*comma = '\0';
		int32 a, b;
		if (!Integer(Trim(pair), 0, 255, a) || !Integer(Trim(comma + 1), 0, 255, b))
			return false;
		if (paletteLoaded && (CVehicleModelInfo::ms_vehicleColourTable[a].alpha != 0xFF ||
		                      CVehicleModelInfo::ms_vehicleColourTable[b].alpha != 0xFF))
			return false;
		c1[count] = (uint8)a;
		c2[count] = (uint8)b;
		++count;
		if (!semi) break;
		p = semi + 1;
	}
	if (count == 0) return false;
	memcpy(g.aDefaultColours1, c1, count);
	memcpy(g.aDefaultColours2, c2, count);
	g.nDefaultColourCount = count;
	return true;
}

bool ReadVector(char *p, CVector &v)
{
	char *b = strchr(p, ',');
	if (!b) return false;
	*b++ = '\0';
	char *c = strchr(b, ',');
	if (!c) return false;
	*c++ = '\0';
	return Number(Trim(p), v.x) && Number(Trim(b), v.y) && Number(Trim(c), v.z);
}

bool Property(Section &s, const char *key, char *value, SeenKeys &seen)
{
	if (!Identifier(key, 40) || !*value) return false;
	CGroundVehicleSpec &g = s.car;
	CVehicleWeaponSpec &w = s.extra;
	const bool first = !seen.any;
	unsigned index = 0;
	// Each key has a fixed position in the dispatch order; inherited keys may be overridden once.
	auto matches = [&](const char *name) -> bool {
		const unsigned bit = index++;
		if (bit >= ARRAY_SIZE(seen.used) || !Same(key, name)) return false;
		if (seen.used[bit]) return false;
		seen.used[bit] = true;
		seen.any = true;
		return true;
	};
	if (matches("Inherit")) {
		if (!first || !Identifier(value, sizeof(g.szSectionName))) return false;
		for (int i = 1; i < numSections; ++i) {
			const Section &base = sections[i];
			if (&base == &s || !base.car.bIsTemplateOnly || !Same(base.car.szSectionName, value))
				continue;
			char name[sizeof(g.szSectionName)];
			strcpy(name, g.szSectionName);
			g = base.car;
			strcpy(g.szSectionName, name);
			g.bIsTemplateOnly = false;
			w = base.extra;
			s.explicitNodeClass = base.explicitNodeClass;
			return true;
		}
		return false;
	}
	if (matches("PaintTexture")) return CopyId(g.paint.texture, value);
	if (matches("PaintLodTexture")) return CopyId(g.paint.lodTexture, value);
	if (matches("PaintSaturation")) return Number(value, g.paint.saturation, 0, 1);
	if (matches("PaintBrightness")) return Number(value, g.paint.brightness, 0.25, 1);
	if (matches("PaintBlackLevel")) return Number(value, g.paint.blackLevel, 0, 0.2);
	if (matches("PaintDiffuse")) return Number(value, g.paint.diffuse, 0, 1.5);
	if (matches("PaintReflection")) return Number(value, g.paint.reflection, 0, 1.5);
	if (matches("NameEn")) return Display(value, g.wszNameEn);
	if (matches("NameZh")) return Display(value, g.wszNameZh);
	if (matches("AudioClone")) return CopyId(g.szAudioClone, value);
	if (matches("EngineIdleWav")) return CopyAudioPath(g.szEngineIdleWav, value);
	if (matches("EngineHighWav")) return CopyAudioPath(g.szEngineHighWav, value);
	if (matches("TrackLoopWav")) return CopyAudioPath(g.szTrackLoopWav, value);
	if (matches("FireShotWav")) return CopyAudioPath(w.fireShotWav, value);
	if (matches("ServoLoopWav")) return CopyAudioPath(w.servoLoopWav, value);
	if (matches("DefaultColours")) return ParseDefaultColours(value, g);
	if (matches("Category")) {
		if (Same(value, "car")) g.eCategory = GROUND_CAT_CAR;
		else if (Same(value, "military")) g.eCategory = GROUND_CAT_MILITARY;
		else if (Same(value, "afv")) g.eCategory = GROUND_CAT_AFV;
		else if (Same(value, "tank")) g.eCategory = GROUND_CAT_TANK;
		else return false;
		return true;
	}
	if (matches("ArmorClass")) {
		if (Same(value, "none")) g.eArmorClass = GROUND_ARMOR_NONE;
		else if (Same(value, "light")) g.eArmorClass = GROUND_ARMOR_LIGHT;
		else if (Same(value, "heavy_mbt")) g.eArmorClass = GROUND_ARMOR_HEAVY_MBT;
		else return false;
		return true;
	}
	if (matches("WeaponKind")) {
		if (Same(value, "none")) w.kind = VEHWEP_NONE;
		else if (Same(value, "tank_cannon")) w.kind = VEHWEP_TANK_CANNON;
		else if (Same(value, "turret_mg")) w.kind = VEHWEP_TURRET_MG;
		else if (Same(value, "autocannon")) w.kind = VEHWEP_AUTOCANNON;
		else return false;
		return true;
	}
	if (matches("TurretNode")) {
		if (Same(value, "windscreen")) w.turretCarNode = CAR_WINDSCREEN;
		else if (Same(value, "none")) w.turretCarNode = -1;
		else return false;
		return true;
	}
	if (matches("BarrelFrame")) {
		if (!Same(value, "none")) return CopyId(w.barrelFrameName, value);
		w.barrelFrameName[0] = '\0';
		return true;
	}
	if (matches("TurretPivot")) return ReadVector(value, w.turretPivotLocal);
	if (matches("MuzzleOffset")) return ReadVector(value, w.muzzleOffsetLocal);
	if (matches("FireIntervalMs")) {
		int32 n;
		if (!Integer(value, 1, 2147483647, n)) return false;
		w.fireIntervalMs = (uint32)n;
		return true;
	}
	struct BoolField { const char *name; bool *field; };
	const BoolField flags[] = {
		{"PaintCorrection", &g.paint.enabled},
		{"bIsTemplateOnly", &g.bIsTemplateOnly}, {"bBulletproofTyres", &g.bBulletproofTyres},
		{"bTrackedNoSteer", &g.bTrackedNoSteer}, {"bCrushCars", &g.bCrushCars},
		{"bImmuneSelfBlast", &g.bImmuneSelfBlast}, {"bNoPayNSpray", &g.bNoPayNSpray},
		{"bMilitaryRadio", &g.bMilitaryRadio}, {"bNoHeadlights", &g.bNoHeadlights},
		{"bDoorless", &g.bDoorless}, {"bTurretWindscreen", &g.bTurretWindscreen},
		{"bHostileAirPriority", &g.bHostileAirPriority}, {"bMuteStockEngine", &g.bMuteStockEngine},
		{"bOverrideCarcols", &g.bOverrideCarcols}, {"bLawEnforcement", &g.bLawEnforcement},
		{"bLockInitially", &g.bLockInitially}, {"bHasSiren", &g.bHasSiren},
		{"bInstantEntry", &g.bInstantEntry}, {"bSealedCabin", &g.bSealedCabin},
		{"Full360Yaw", &w.full360Yaw}, {"InvertYaw", &w.invertTurretNodeYaw},
		{"PlayServoAudio", &w.playTurretServoAudio}, {"AutoFire", &w.automaticFire},
		{"UseMouseFreeCam", &w.useMouseFreeCam}
	};
	for (const auto &f : flags) {
		if (!matches(f.name)) continue;
		if (strcmp(value, "0") && strcmp(value, "1")) return false;
		*f.field = *value == '1';
		if (f.field == &g.bTurretWindscreen) s.explicitNodeClass = true;
		return true;
	}
	struct Scalar { const char *name; float *field; };
	const Scalar scalars[] = {
		{"fArmorDamageScale", &g.fArmorDamageScale}, {"fCollisionDamageScale", &g.fCollisionDamageScale},
		{"YawRate", &w.yawRateDegS}, {"PitchRate", &w.pitchRateDegS},
		{"MinPitch", &w.minPitchDeg}, {"MaxPitch", &w.maxPitchDeg},
		{"MinYaw", &w.minYawDeg}, {"MaxYaw", &w.maxYawDeg},
		{"MuzzleSpeed", &w.muzzleSpeedMps}, {"Gravity", &w.gravityMps2},
		{"MaxRange", &w.maxRange}, {"SpreadDeg", &w.spreadDeg},
		{"DirectDamage", &w.directDamage}, {"SplashRadius", &w.splashRadius},
		{"RecoilTurnScale", &w.recoilTurnScale}, {"RecoilPushScale", &w.recoilPushScale}
	};
	for (const auto &f : scalars)
		if (matches(f.name)) return Number(value, *f.field);
	return false;
}

bool ParseSections(bool reload)
{
	ClearTable(pending);
	numSections = 1;
	sections[0].car = DefaultCar(true);
	sections[0].extra = CVehicleWeaponMgr::BuiltinSpec();
	sections[0].line = 0;
	sections[0].explicitNodeClass = true;
	Section *current = nil;
	SeenKeys seen = {};
	bool clearRequested = false;
	auto line = [&](char *text, int row) -> bool {
		if (Same(text, ";clear")) {
			if (current || clearRequested) return false;
			clearRequested = true;
			return true;
		}
		if (*text == ';') return true;
		if (clearRequested) return false;
		if (*text == '[') {
			char *end = strchr(text + 1, ']');
			if (!end || end[1]) return false;
			*end = '\0';
			const char *name = Trim(text + 1);
			if (!Identifier(name, sizeof(sections[0].car.szSectionName))) return false;
			if (Same(name, "rhino")) {
				if (sections[0].line) return false;
				current = &sections[0];
			} else {
				if (numSections >= MaxSpecs) return false;
				for (int i = 1; i < numSections; ++i)
					if (Same(name, sections[i].car.szSectionName)) return false;
				current = &sections[numSections++];
				current->car = DefaultCar(false);
				strcpy(current->car.szSectionName, name);
				current->extra = CVehicleWeaponMgr::BuiltinSpec();
				current->extra.kind = VEHWEP_NONE;
				current->explicitNodeClass = false;
			}
			current->line = row;
			seen = {};
			return true;
		}
		char *eq = strchr(text, '=');
		if (!eq || !current) return false;
		*eq++ = '\0';
		return Property(*current, Trim(text), Trim(eq), seen);
	};
	if (!Read(fileName, !reload || !active.present, pending.present, line)) return false;
	if (reload && active.present && !current && !clearRequested)
		return Fail(fileName, 0, "empty reload; use ;clear explicitly");
	return true;
}

bool GroundModel(int id)
{
	if (id < 0 || id >= MODELINFOSIZE || !CModelInfo::GetModelInfo(id) || !CModelInfo::IsCarModel(id))
		return false;
	const CVehicleModelInfo *mi = (CVehicleModelInfo *)CModelInfo::GetModelInfo(id);
	return mod_HandlingManager.IsGroundHandling(mi->m_handlingId);
}

bool Bind(bool reload)
{
	batchCount = 0;
	for (int i = 0; i < numSections; ++i) {
		Section &s = sections[i];
		CGroundVehicleSpec &g = s.car;
		CVehicleWeaponSpec &w = s.extra;
		if (g.fArmorDamageScale < 0.0f || g.fCollisionDamageScale < 0.0f)
			return Fail(fileName, s.line, "negative scale");
		if (*g.szAudioClone) {
			int audio = -1;
			CModelInfo::GetModelInfo(g.szAudioClone, &audio);
			if (audio < MI_FIRST_VEHICLE || audio > MI_LAST_VEHICLE || !GroundModel(audio))
				return Fail(fileName, s.line, "invalid AudioClone");
			g.nAudioCloneIdx = (int16)(audio - MI_FIRST_VEHICLE);
		}
		const bool node = w.kind != VEHWEP_NONE && w.turretCarNode == CAR_WINDSCREEN;
		if (!s.explicitNodeClass) g.bTurretWindscreen = node;
		if ((node && !g.bTurretWindscreen) || (i == 0 && (g.bIsTemplateOnly || !node)))
			return Fail(fileName, s.line, "invalid built-in or node classification");
		if (w.kind != VEHWEP_NONE && !CVehicleWeaponMgr::ValidFields(w))
			return Fail(fileName, s.line, "invalid companion fields");
		if (g.bIsTemplateOnly) continue;
		if (g.paint.enabled && (i == 0 || !*g.paint.texture))
			return Fail(fileName, s.line, "paint correction requires a custom model and PaintTexture");
		int id = -1;
		CBaseModelInfo *model = CModelInfo::GetModelInfo(g.szSectionName, &id);
		if (!model || !(i == 0 ? id == MI_RHINO : Candidate(id) && IsRoad(id)) || !GroundModel(id))
			return Fail(fileName, s.line, "unregistered, reserved or non-ground model");
		const int slot = SlotOf(id);
		if (slot != 0 && pending.slots[slot].nModelId >= 0)
			return Fail(fileName, s.line, "duplicate model id");
		const char *key = ((CVehicleModelInfo *)model)->m_gameName;
		if (i && (!Identifier(key, 8) || strchr(key, '_')))
			return Fail(fileName, s.line, "use a unique IDE key of 1..7 ASCII bytes");
		if (i) {
			for (int j = 0; j < MODELINFOSIZE; ++j) {
				CBaseModelInfo *other = CModelInfo::GetModelInfo(j);
				if (j != id && other && other->GetModelType() == MITYPE_VEHICLE &&
				    Same(key, ((CVehicleModelInfo *)other)->m_gameName))
					return Fail(fileName, s.line, "duplicate IDE display key");
			}
			pending.order[pending.count++] = (int16)slot;
		}
		strcpy(g.szGameNameKey, key);
		g.nModelId = id;
		pending.slots[slot] = g;
		if (w.kind != VEHWEP_NONE) {
			if (batchCount >= MAX_VEHICLE_WEAPON_SPECS)
				return Fail(fileName, s.line, "companion capacity exceeded");
			w.modelId = id;
			batch[batchCount++] = w;
		}
	}
	if (reload) {
		for (int i = 0; i < MaxSpecs; ++i) {
			const CGroundVehicleSpec &a = active.slots[i], &b = pending.slots[i];
			if (a.bTurretWindscreen != b.bTurretWindscreen || a.bDoorless != b.bDoorless ||
			    a.bTrackedNoSteer != b.bTrackedNoSteer) {
				Error("Ground: model %d structure changed; restart required\n",
				      a.nModelId >= 0 ? a.nModelId : b.nModelId);
				return false;
			}
		}
	}
	return true;
}

void CaptureStockColours(void)
{
	memset(stockColours, 0, sizeof(stockColours));
	for (int slot = 0; slot < MaxSpecs; ++slot) {
		const int id = ModelIdOfSlot(slot);
		if (id < 0 || !GroundModel(id)) continue;
		const CVehicleModelInfo *mi = (CVehicleModelInfo *)CModelInfo::GetModelInfo(id);
		const uint8 n = (uint8)Min((int)mi->m_numColours, (int)NUM_VEHICLE_COLOURS);
		stockColours[slot].count = n;
		if (n) {
			memcpy(stockColours[slot].c1, mi->m_colours1, n);
			memcpy(stockColours[slot].c2, mi->m_colours2, n);
		}
		stockColours[slot].captured = true;
	}
}

void ApplyDefaultColours(const GroundTable &t)
{
	for (int slot = 0; slot < MaxSpecs; ++slot) {
		if (!stockColours[slot].captured) continue;
		const int id = ModelIdOfSlot(slot);
		if (id < 0 || !GroundModel(id)) continue;
		CVehicleModelInfo *mi = (CVehicleModelInfo *)CModelInfo::GetModelInfo(id);
		const CGroundVehicleSpec &g = t.slots[slot];
		if (g.nModelId == id && g.nDefaultColourCount > 0 &&
		    (stockColours[slot].count == 0 || g.bOverrideCarcols)) {
			const uint8 n = (uint8)Min((int)g.nDefaultColourCount, (int)NUM_VEHICLE_COLOURS);
			mi->m_numColours = n;
			memcpy(mi->m_colours1, g.aDefaultColours1, n);
			memcpy(mi->m_colours2, g.aDefaultColours2, n);
		} else {
			const uint8 n = stockColours[slot].count;
			mi->m_numColours = n;
			if (n) {
				memcpy(mi->m_colours1, stockColours[slot].c1, n);
				memcpy(mi->m_colours2, stockColours[slot].c2, n);
			}
		}
		mi->m_lastColorVariation = 0;
		if (mi->GetRwObject())
			mi->RefreshPaint(false);
	}
}
}

void CGroundVehicleMgr::EnsureLoaded(void)
{
	if (!seeded) {
		ClearTable(active);
		seeded = true;
	}
}

void CGroundVehicleMgr::LoadSpecs(void)
{
	ClearTable(active);
	CaptureStockColours();
	seeded = true;
	ready = false;
	if (ParseSections(false) && Bind(false) && CVehicleWeaponMgr::ReplaceSpecs(batch, batchCount)) {
		active = pending;
		ApplyDefaultColours(active);
		ready = true;
	} else {
		Error("Ground: discarded startup configuration; restoring built-in defaults\n");
		const CVehicleWeaponSpec builtin = CVehicleWeaponMgr::BuiltinSpec();
		ready = CVehicleWeaponMgr::ReplaceSpecs(&builtin, 1);
		ApplyDefaultColours(active);
		if (!ready) {
			CVehicleWeaponMgr::Shutdown();
			Error("Ground: built-in model missing; check the base IDE\n");
		}
	}
}

bool CGroundVehicleMgr::ReloadSpecs(void)
{
	if (!ready || !VehicleConfig::Published() || CReplay::IsPlayingBack())
		return VehicleConfig::Fail(fileName, 0, "not ready or replay active");
	static cHandlingDataMgr next;
	if (!mod_HandlingManager.PrepareGroundHandling(next) || !ParseSections(true) || !Bind(true))
		return false;
	if (!CVehicleWeaponMgr::ReplaceSpecs(batch, batchCount))
		return false;
	mod_HandlingManager.CommitGroundHandling(next);
	active = pending;
	ApplyDefaultColours(active);
	debug("Ground: reloaded %d custom vehicles\n", active.count);
	return true;
}

const CGroundVehicleSpec *CGroundVehicleMgr::GetSpecByModelId(int32 id)
{
	EnsureLoaded();
	const int slot = SlotOf(id);
	return slot >= 0 && active.slots[slot].nModelId == id ? &active.slots[slot] : nil;
}

const CGroundVehicleSpec *CGroundVehicleMgr::GetSpec(const CVehicle *v)
{
	return v && v->m_vehType == VEHICLE_TYPE_CAR ? GetSpecByModelId(v->GetModelIndex()) : nil;
}

int32 CGroundVehicleMgr::GetCustomVehicleCount(void)
{
	EnsureLoaded();
	return active.count;
}

const CGroundVehicleSpec *CGroundVehicleMgr::GetCustomVehicleAt(int32 i)
{
	return i >= 0 && i < GetCustomVehicleCount() ? &active.slots[active.order[i]] : nil;
}

wchar *CGroundVehicleMgr::LookupDisplayName(const char *key, bool chinese)
{
	if (!ready || !key || !*key) return nil;
	for (int i = -1; i < active.count; ++i) {
		CGroundVehicleSpec &g = active.slots[i < 0 ? 0 : active.order[i]];
		if (strcmp(key, g.szGameNameKey)) continue;
		if (chinese && *g.wszNameZh) return g.wszNameZh;
		if (*g.wszNameEn) return g.wszNameEn;
		return *g.wszNameZh ? g.wszNameZh : nil;
	}
	return nil;
}

bool CGroundVehicleMgr::IsTurretWindscreenModelName(const char *name)
{
	if (!name || !*name) return false;
	EnsureLoaded();
	for (int i = -1; i < active.count; ++i) {
		const CGroundVehicleSpec &g = active.slots[i < 0 ? 0 : active.order[i]];
		if (Same(name, g.szSectionName)) return g.bTurretWindscreen;
	}
	return false;
}

int32 CGroundVehicleMgr::GetAudioCloneIndex(const CVehicle *v)
{
	const CGroundVehicleSpec *g = GetSpec(v);
	return g ? g->nAudioCloneIdx : -1;
}

const char *CGroundVehicleMgr::GetEngineIdleWav(const CVehicle *v)
{
	const CGroundVehicleSpec *g = GetSpec(v);
	return g && g->szEngineIdleWav[0] ? g->szEngineIdleWav : nil;
}

const char *CGroundVehicleMgr::GetEngineHighWav(const CVehicle *v)
{
	const CGroundVehicleSpec *g = GetSpec(v);
	return g && g->szEngineHighWav[0] ? g->szEngineHighWav : nil;
}

const char *CGroundVehicleMgr::GetTrackLoopWav(const CVehicle *v)
{
	const CGroundVehicleSpec *g = GetSpec(v);
	return g && g->szTrackLoopWav[0] ? g->szTrackLoopWav : nil;
}

bool CGroundVehicleMgr::MutesStockEngine(const CVehicle *v)
{
	const CGroundVehicleSpec *g = GetSpec(v);
	return g && g->bMuteStockEngine;
}

eGroundArmorClass CGroundVehicleMgr::GetArmorClass(const CVehicle *v)
{
	const CGroundVehicleSpec *g = GetSpec(v);
	return g ? g->eArmorClass : GROUND_ARMOR_NONE;
}

bool CGroundVehicleMgr::IsHeavyArmor(const CVehicle *v)
{
	return GetArmorClass(v) == GROUND_ARMOR_HEAVY_MBT;
}

float CGroundVehicleMgr::GetArmorDamageScale(const CVehicle *v)
{
	const CGroundVehicleSpec *g = GetSpec(v);
	return g ? g->fArmorDamageScale : 1.0f;
}

float CGroundVehicleMgr::GetCollisionDamageScale(const CVehicle *v)
{
	const CGroundVehicleSpec *g = GetSpec(v);
	return g ? g->fCollisionDamageScale : 1.0f;
}

bool CGroundVehicleMgr::IsDoorless(int32 id)
{
	const CGroundVehicleSpec *g = GetSpecByModelId(id);
	return g && g->bDoorless;
}

bool CGroundVehicleMgr::UsesMilitaryRadio(const CVehicle *v)
{
	const CGroundVehicleSpec *g = GetSpec(v);
	return g && g->bMilitaryRadio;
}

bool CGroundVehicleMgr::IsTracked(const CVehicle *v)
{
	const CGroundVehicleSpec *g = GetSpec(v);
	return g && g->bTrackedNoSteer;
}

bool CGroundVehicleMgr::SkipsHeadlights(const CVehicle *v)
{
	const CGroundVehicleSpec *g = GetSpec(v);
	return g && g->bNoHeadlights;
}

bool CGroundVehicleMgr::HasBulletproofTyres(const CVehicle *v)
{
	const CGroundVehicleSpec *g = GetSpec(v);
	return g && g->bBulletproofTyres;
}

bool CGroundVehicleMgr::CrushesCarsInPath(const CVehicle *v)
{
	const CGroundVehicleSpec *g = GetSpec(v);
	return g && g->bCrushCars;
}

bool CGroundVehicleMgr::IsImmuneToSelfAndLightBlast(const CVehicle *v)
{
	const CGroundVehicleSpec *g = GetSpec(v);
	return g && g->bImmuneSelfBlast;
}

bool CGroundVehicleMgr::BlocksPayNSpray(const CVehicle *v)
{
	const CGroundVehicleSpec *g = GetSpec(v);
	return g && g->bNoPayNSpray;
}

bool CGroundVehicleMgr::IsPriorityMilitaryTarget(const CVehicle *v)
{
	const CGroundVehicleSpec *g = GetSpec(v);
	return g && g->bHostileAirPriority;
}

bool CGroundVehicleMgr::IsLawEnforcement(const CVehicle *v)
{
	const CGroundVehicleSpec *g = GetSpec(v);
	return g && g->bLawEnforcement;
}

bool CGroundVehicleMgr::LocksInitially(int32 id)
{
	const CGroundVehicleSpec *g = GetSpecByModelId(id);
	return g && g->bLockInitially;
}

bool CGroundVehicleMgr::HasSiren(const CVehicle *v)
{
	const CGroundVehicleSpec *g = GetSpec(v);
	return g && g->bHasSiren;
}

bool CGroundVehicleMgr::HasInstantEntry(const CVehicle *v)
{
	const CGroundVehicleSpec *g = GetSpec(v);
	return g && g->bInstantEntry;
}

bool CGroundVehicleMgr::HasSealedCabin(const CVehicle *v)
{
	const CGroundVehicleSpec *g = GetSpec(v);
	return g && g->bSealedCabin;
}

#ifdef DEBUGMENU
namespace {
int selection;

void NotifyGround(const char *message)
{
	wchar text[96];
	size_t i = 0;
	for (; message[i] && i + 1 < ARRAY_SIZE(text); ++i)
		text[i] = (uint8)message[i];
	text[i] = 0;
	CHud::SetHelpMessage(text, true);
}

void SelectVehicle(int step)
{
	const int n = VehicleConfig::Published() ? VehicleConfig::ModelCount() : 0;
	if (n == 0) {
		selection = 0;
		NotifyGround("No registered extension vehicles");
		return;
	}
	selection = (selection + n + step) % n;
	const int id = VehicleConfig::ModelAt(selection);
	char message[96];
	snprintf(message, sizeof(message), "[%d/%d] %s (%d)", selection + 1, n,
	         CModelInfo::GetModelInfo(id)->GetModelName(), id);
	NotifyGround(message);
}

void SpawnSelectedVehicle(void)
{
	if (!VehicleConfig::Published() || CReplay::IsPlayingBack()) {
		NotifyGround("Vehicle spawn unavailable");
		return;
	}
	const int id = VehicleConfig::ModelAt(selection);
	if (id >= 0) SpawnCar(id);
	else SelectVehicle(0);
}

void ReloadGround(void)
{
	if (!CGroundVehicleMgr::ReloadSpecs()) {
		NotifyGround("Ground reload failed: unchanged");
		return;
	}
	NotifyGround("Ground vehicle specs reloaded");
}
}

void CGroundVehicleMgr::RegisterDebugMenu(void)
{
	DebugMenuAddCmd("Spawn", "Extended Vehicles: Prev", []() { SelectVehicle(-1); });
	DebugMenuAddCmd("Spawn", "Extended Vehicles: Next", []() { SelectVehicle(1); });
	DebugMenuAddCmd("Spawn", "Extended Vehicles: Spawn Selected", SpawnSelectedVehicle);
	DebugMenuAddCmd("Debug", "Reload Ground Vehicle Specs", ReloadGround);
}
#endif

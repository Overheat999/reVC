#include "common.h"

#include "main.h"
#include "FileMgr.h"
#include "Physical.h"
#include "HandlingMgr.h"
#ifdef GROUND_VEHICLE_EXT
#include "VehicleConfig.h"
#include "Automobile.h"
#include "ColModel.h"
#include "Pools.h"
#endif

cHandlingDataMgr mod_HandlingManager;

const char *HandlingFilename = "HANDLING.INI";

const char VehicleNames[NUMHANDLINGS][14] = {
	"LANDSTAL",
	"IDAHO",
	"STINGER",
	"LINERUN",
	"PEREN",
	"SENTINEL",
	"PATRIOT",
	"FIRETRUK",
	"TRASH",
	"STRETCH",
	"MANANA",
	"INFERNUS",
	"PONY",
	"MULE",
	"CHEETAH",
	"AMBULAN",
	"FBICAR",
	"MOONBEAM",
	"ESPERANT",
	"TAXI",
	"KURUMA",
	"BOBCAT",
	"MRWHOOP",
	"BFINJECT",
	"POLICE",
	"ENFORCER",
	"SECURICA",
	"BANSHEE",
	"BUS",
	"RHINO",
	"BARRACKS",
	"TRAIN",
	"HELI",
	"DODO",
	"COACH",
	"CABBIE",
	"STALLION",
	"RUMPO",
	"RCBANDIT",
	"MAFIA",
	"AIRTRAIN",
	"DEADDODO",
	"FLATBED",
	"YANKEE",
	"GOLFCART",
	"VOODOO",
	"WASHING",
	"CUBAN",
	"ROMERO",
	"PACKER",
	"ADMIRAL",
	"GANGBUR",
	"ZEBRA",
	"TOPFUN",
	"GLENDALE",
	"OCEANIC",
	"HERMES",
	"SABRE1",
	"SABRETUR",
	"PHEONIX",
	"WALTON",
	"REGINA",
	"COMET",
	"DELUXO",
	"BURRITO",
	"SPAND",
	"BAGGAGE",
	"KAUFMAN",
	"RANCHER",
	"FBIRANCH",
	"VIRGO",
	"GREENWOO",
	"HOTRING",
	"SANDKING",
	"BLISTAC",
	"BOXVILLE",
	"BENSON",
	"DESPERAD",
	"LOVEFIST",
	"BLOODRA",
	"BLOODRB",
	"BIKE",
	"MOPED",
	"DIRTBIKE",
	"ANGEL",
	"FREEWAY",
	"PREDATOR",
	"SPEEDER",
	"REEFER",
	"RIO",
	"SQUALO",
	"TROPIC",
	"COASTGRD",
	"DINGHY",
	"MARQUIS",
	"CUPBOAT",
	"SEAPLANE",
	"SPARROW",
	"SEASPAR",
	"MAVERICK",
	"COASTMAV",
	"POLMAV",
	"HUNTER",
	"RCBARON",
	"RCGOBLIN",
	"RCCOPTER",
	"FIGHTER",
	"SHAMAL"
};

cHandlingDataMgr::cHandlingDataMgr(void)
{
	memset(this, 0, sizeof(*this));
}

#ifdef GROUND_VEHICLE_EXT
namespace {
const char vehicleHandlingFile[] = "vehicle_handling.ini";
const char boatFile[] = "boats.ini";
const uint32 kindFlags = HANDLING_IS_BIKE | HANDLING_IS_BOAT | HANDLING_IS_HELI | HANDLING_IS_PLANE;

template<size_t N>
bool ParseValues(char **words, int n, float *const (&dst)[N])
{
	if (n != (int)N) return false;
	for (size_t i = 0; i < N; ++i)
		if (!VehicleConfig::Number(words[i], *dst[i])) return false;
	return true;
}

bool BaseRow(char **w, int id, tHandlingData &d)
{
	using VehicleConfig::Number;
	using VehicleConfig::Integer;
	cTransmission &t = d.Transmission;
	int32 percent, gears, absFlag, front, rear;
	const bool custom = id >= NUMHANDLINGS;
	const char engineType = !custom && w[16][0] == 'p' ? 'P' : w[16][0];
	if (!Number(w[1], d.fMass, 0.01) || !Number(w[2], d.Dimension.x, 0.001) ||
	    !Number(w[3], d.Dimension.y, 0.001) || !Number(w[4], d.Dimension.z, 0.001) ||
	    !Number(w[5], d.CentreOfMass.x) || !Number(w[6], d.CentreOfMass.y) ||
	    !Number(w[7], d.CentreOfMass.z) || !Integer(w[8], 1, 127, percent) ||
	    !Number(w[9], d.fTractionMultiplier) || !Number(w[10], d.fTractionLoss) ||
	    !Number(w[11], d.fTractionBias) || !Integer(w[12], 1, (int32)ARRAY_SIZE(t.Gears) - 1, gears) ||
	    !Number(w[13], t.fMaxVelocity, 0, 10000) || !Number(w[14], t.fEngineAcceleration, 0) ||
	    w[15][1] || !strchr("FR4", w[15][0]) || w[16][1] || !strchr("PDE", engineType) ||
	    !Number(w[17], d.fBrakeDeceleration) || !Number(w[18], d.fBrakeBias) ||
	    !Integer(w[19], 0, 1, absFlag) || !Number(w[20], d.fSteeringLock) ||
	    !Number(w[21], d.fSuspensionForceLevel) || !Number(w[22], d.fSuspensionDampingLevel) ||
	    !Number(w[23], d.fSeatOffsetDistance) || !Number(w[24], d.fCollisionDamageMultiplier) ||
	    !Integer(w[25], 0, 2147483647, d.nMonetaryValue) ||
	    !Number(w[26], d.fSuspensionUpperLimit) || !Number(w[27], d.fSuspensionLowerLimit) ||
	    !Number(w[28], d.fSuspensionBias) || !Number(w[29], d.fSuspensionAntidiveMultiplier) ||
	    !Integer(w[31], 0, 3, front) || !Integer(w[32], 0, 3, rear))
		return false;
	uint32 flags;
	if (!VehicleConfig::Hex(w[30], flags)) return false;
	if (custom && (t.fMaxVelocity <= 0 || t.fEngineAcceleration <= 0 ||
	    d.fCollisionDamageMultiplier < 0)) return false;
	if (custom && !(flags & kindFlags) && (d.fTractionMultiplier <= 0 ||
	    d.fTractionLoss < 0 || d.fTractionBias < 0 || d.fTractionBias > 1 || d.fBrakeDeceleration < 0 ||
	    d.fBrakeBias < 0 || d.fBrakeBias > 1 || d.fSteeringLock <= 0 || d.fSuspensionForceLevel <= 0 ||
	    d.fSuspensionDampingLevel < 0 || d.fSuspensionBias < 0 || d.fSuspensionBias > 1 ||
	    d.fSuspensionUpperLimit <= d.fSuspensionLowerLimit))
		return false;
	d.nIdentifier = (tVehicleType)id;
	d.nPercentSubmerged = (int8)percent;
	d.bABS = (int8)absFlag;
	d.FrontLights = (int8)front;
	d.RearLights = (int8)rear;
	d.Flags = flags;
	t.Flags = (uint8)(flags & 0xff);
	t.nNumberOfGears = (int8)gears;
	t.nDriveType = w[15][0];
	t.nEngineType = engineType;
	t.fEngineAcceleration = (float)(strtod(w[14], nil) * 0.4);
	return true;
}

struct LiveChange {
	CAutomobile *car;
	int id;
	bool mass, centre, suspension;
};
LiveChange changes[NUMVEHICLES];
int changeCount;
}

int32 cHandlingDataMgr::FindName(const char *name) const
{
	if (VehicleConfig::Identifier(name, HANDLING_NAME_LEN))
		for (int i = 0; i < count; ++i)
			if (VehicleConfig::Same(names[i], name)) return i;
	return -1;
}

VehicleKind cHandlingDataMgr::Kind(int32 id) const
{
	if (id < 0 || id >= count || !loaded[id]) return VehicleKind::Invalid;
	const uint8 mask = special[id];
	switch (HandlingData[id].Flags & kindFlags) {
	case 0:
		if (!mask && id != HANDLING_TRAIN && id != HANDLING_AIRTRAIN && id != HANDLING_DEADDODO)
			return VehicleKind::Road;
		break;
	case HANDLING_IS_BIKE:  if (mask == 1) return VehicleKind::Bike; break;
	case HANDLING_IS_HELI:  if (mask == 2) return VehicleKind::Rotor; break;
	case HANDLING_IS_BOAT:  if (mask == 4) return VehicleKind::Boat; break;
	case HANDLING_IS_PLANE:
		if (mask == 2) return VehicleKind::FixedWing;
		if (mask == 6) return VehicleKind::WaterPlane;
		break;
	}
	return VehicleKind::Invalid;
}

bool cHandlingDataMgr::SpecialRow(char **w, int n, int id)
{
	if (*w[0] == '!') {
		tBikeHandlingData &d = BikeHandlingData[id];
		float *fields[] = { &d.fLeanFwdCOM, &d.fLeanFwdForce, &d.fLeanBakCOM, &d.fLeanBackForce,
			&d.fMaxLean, &d.fFullAnimLean, &d.fDesLean, &d.fSpeedSteer, &d.fSlipSteer,
			&d.fNoPlayerCOMz, &d.fWheelieAng, &d.fStoppieAng, &d.fWheelieSteer,
			&d.fWheelieStabMult, &d.fStoppieStabMult };
		if (!ParseValues(w + 2, n - 2, fields)) return false;
		d.nIdentifier = (tVehicleType)id;
		ConvertBikeDataToGameUnits(&d);
		return true;
	}
	if (*w[0] == '$') {
		tFlyingHandlingData &d = FlyingHandlingData[id];
		float *fields[] = { &d.fThrust, &d.fThrustFallOff, &d.fYaw, &d.fYawStab, &d.fSideSlip,
			&d.fRoll, &d.fRollStab, &d.fPitch, &d.fPitchStab, &d.fFormLift, &d.fAttackLift,
			&d.fMoveRes, &d.vecTurnRes.x, &d.vecTurnRes.y, &d.vecTurnRes.z,
			&d.vecSpeedRes.x, &d.vecSpeedRes.y, &d.vecSpeedRes.z };
		d.nIdentifier = (tVehicleType)id;
		return ParseValues(w + 2, n - 2, fields);
	}
	if (*w[0] == '%') {
		tBoatHandlingData &d = BoatHandlingData[id];
		float *fields[] = { &d.fThrustY, &d.fThrustZ, &d.fThrustAppZ, &d.fAqPlaneForce,
			&d.fAqPlaneLimit, &d.fAqPlaneOffset, &d.fWaveAudioMult,
			&d.vecMoveRes.x, &d.vecMoveRes.y, &d.vecMoveRes.z,
			&d.vecTurnRes.x, &d.vecTurnRes.y, &d.vecTurnRes.z, &d.fLook_L_R_BehindCamHeight };
		d.nIdentifier = (tVehicleType)id;
		return ParseValues(w + 2, n - 2, fields);
	}
	return false;
}

bool cHandlingDataMgr::ReadTables(const cHandlingDataMgr *old)
{
	using namespace VehicleConfig;
	count = old ? old->count : (int)NUMHANDLINGS;
	memset(loaded, 0, sizeof(loaded));
	memset(special, 0, sizeof(special));
	for (int i = 0; i < count; ++i)
		strcpy(names[i], old ? old->names[i] : VehicleNames[i]);
	coldStamp = 14695981039346656037ULL;
	auto stamp = [&](char **w, int n) {
		for (int j = 0; j < n; ++j) {
			const char *t = w[j];
			do { coldStamp = (coldStamp ^ (uint8)*t) * 1099511628211ULL; } while (*t++);
		}
	};
	enum Source { StockTable, VehicleTable, BoatTable };
	auto load = [&](const char *file, Source source) -> bool {
		bool present, ended = false, any = false;
		auto row = [&](char *p, int line) -> bool {
			if (Same(p, ";the end")) { ended = true; return true; }
			if (*p == ';') return true;
			if (ended) return Fail(file, line, "record after ;the end");
			char *words[33];
			int n = 0;
			for (char *word = strtok(p, " \t"); word; word = strtok(nil, " \t")) {
				if (*word == ';' || *word == '#') break;
				if (n == (int)ARRAY_SIZE(words)) return false;
				words[n++] = word;
			}
			if (n < 2) return false;
			const char *types = "!$%";
			const char *kind = words[0][1] ? nil : strchr(types, words[0][0]);
			const char *name = words[kind ? 1 : 0];
			if (!Identifier(name, HANDLING_NAME_LEN)) return false;
			int id = FindName(name);
			if ((source == StockTable) != (id >= 0 && id < NUMHANDLINGS))
				return Fail(file, line, "wrong table or reserved key");
			if (source == BoatTable && (!kind || *kind != '%')) return false;
			if (source == VehicleTable && kind && *kind == '%') return false;
			any = true;
			if (kind) {
				const uint8 bit = (uint8)(1u << (kind - types));
				if (id < 0 || !loaded[id] || (special[id] & bit) || !SpecialRow(words, n, id))
					return false;
				special[id] |= bit;
				stamp(words, n);
				return true;
			}
			if (n != 33 || (id >= 0 && loaded[id])) return false;
			if (id < 0) {
				if (old || count >= MAX_HANDLINGS) return Fail(file, line, "new id or no capacity");
				id = count;
			}
			tHandlingData d = {};
			if (!BaseRow(words, id, d)) return false;
			if (id < NUMHANDLINGS || (d.Flags & kindFlags)) stamp(words, n);
			ConvertDataToGameUnits(&d);
			if (id >= NUMHANDLINGS && (!(d.Transmission.fMaxCruiseVelocity > 0) ||
			    !std::isfinite(d.fTurnMass) || !std::isfinite(d.fInvMass) || !std::isfinite(d.fBuoyancy)))
				return false;
			if (old && id >= NUMHANDLINGS && old->HandlingData[id].Flags != d.Flags)
				return Fail(file, line, "flag change requires restart");
			if (id == count) strcpy(names[count++], name);
			HandlingData[id] = d;
			loaded[id] = true;
			return true;
		};
		if (!Read(file, false, present, row)) return false;
		if (!any) return Fail(file, 0, "empty INI; restore or migrate the required data");
		return true;
	};
	if (!load(HandlingFilename, StockTable)) return false;
	for (int i = 0; i < NUMHANDLINGS; ++i) {
		if (!loaded[i] && i != HANDLING_KURUMA && i != HANDLING_TRAIN) {
			Error("Handling: %s missing stock row %s\n", HandlingFilename, names[i]);
			return false;
		}
		const int expected = (i >= HANDLING_BIKE && i <= HANDLING_FREEWAY ? 1 : 0) |
			(i >= HANDLING_SEAPLANE && i <= HANDLING_SHAMAL ? 2 : 0) |
			(i >= HANDLING_PREDATOR && i <= HANDLING_SEAPLANE ? 4 : 0);
		if (special[i] != expected) {
			Error("Handling: %s bad special rows for %s\n", HandlingFilename, names[i]);
			return false;
		}
	}
	if (!load(vehicleHandlingFile, VehicleTable) || !load(boatFile, BoatTable)) return false;
	for (int i = NUMHANDLINGS; i < count; ++i) {
		if (!loaded[i] || Kind(i) == VehicleKind::Invalid) {
			Error("Handling: missing or incompatible rows for %s; check %s and %s\n",
			      names[i], vehicleHandlingFile, boatFile);
			return false;
		}
		const tHandlingData &d = HandlingData[i];
		if (Kind(i) != VehicleKind::Boat && Kind(i) != VehicleKind::WaterPlane &&
		    (d.fSuspensionForceLevel <= 0 || d.fSuspensionDampingLevel < 0 ||
		     d.fSuspensionUpperLimit <= d.fSuspensionLowerLimit))
			return Fail(vehicleHandlingFile, 0, "invalid wheel suspension");
	}
	if (old && coldStamp != old->coldStamp)
		return Fail(vehicleHandlingFile, 0, "stock or non-road physics changed; restart required");
	return true;
}

bool cHandlingDataMgr::Initialise(void)
{
	static bool initialised = false;
	if (initialised) return true;
	static cHandlingDataMgr initial;
	memset(initial.BikeHandlingData, 0, sizeof(initial.BikeHandlingData));
	memset(initial.FlyingHandlingData, 0, sizeof(initial.FlyingHandlingData));
	memset(initial.BoatHandlingData, 0, sizeof(initial.BoatHandlingData));
	if (!initial.ReadTables(nil)) return false;
	*this = initial;
	field_0 = 0.1f;
	fWheelFriction = 0.9f;
	field_8 = 1.0f;
	field_C = 0.8f;
	field_10 = 0.98f;
	initialised = true;
	return true;
}

bool cHandlingDataMgr::PrepareGroundHandling(cHandlingDataMgr &next)
{
	changeCount = 0;
	if (!next.ReadTables(this)) return false;
	CVehiclePool *pool = CPools::GetVehiclePool();
	if (!pool || pool->GetSize() > NUMVEHICLES)
		return VehicleConfig::Fail(vehicleHandlingFile, 0, "vehicle pool unavailable");
	for (int i = 0; i < pool->GetSize(); ++i) {
		CVehicle *v = pool->GetSlot(i);
		if (!v || !v->IsCar()) continue;
		CAutomobile *c = (CAutomobile *)v;
		const int model = c->GetModelIndex();
		if (!VehicleConfig::IsRoad(model)) continue;
		CVehicleModelInfo *mi = c->GetModelInfo();
		if (!mi) return VehicleConfig::Fail(vehicleHandlingFile, 0, "unregistered live model");
		const int id = mi->m_handlingId;
		if (id < NUMHANDLINGS) continue;
		if (!IsGroundHandling(id) || c->pHandling != &HandlingData[id])
			return VehicleConfig::Fail(vehicleHandlingFile, 0, "live handling binding changed");
		const tHandlingData &a = HandlingData[id], &b = next.HandlingData[id];
		const bool mass = a.fMass != b.fMass || a.fTurnMass != b.fTurnMass || a.fBuoyancy != b.fBuoyancy ||
		                  a.Dimension.x != b.Dimension.x || a.Dimension.z != b.Dimension.z;
		const bool centre = a.CentreOfMass.x != b.CentreOfMass.x || a.CentreOfMass.y != b.CentreOfMass.y ||
		                    a.CentreOfMass.z != b.CentreOfMass.z;
		const bool suspension = a.fSuspensionUpperLimit != b.fSuspensionUpperLimit ||
		                        a.fSuspensionLowerLimit != b.fSuspensionLowerLimit ||
		                        a.fSuspensionForceLevel != b.fSuspensionForceLevel;
		if (!mass && !centre && !suspension && a.Transmission.nNumberOfGears == b.Transmission.nNumberOfGears)
			continue;
		CColModel *col = mi->GetColModel();
		if (c->bUsingSpecialColModel || c->m_hydraulicState || c->VehicleCreatedBy == MISSION_VEHICLE ||
		    (mass && (c->m_fMass != a.fMass || c->m_fTurnMass != a.fTurnMass || c->m_fBuoyancy != a.fBuoyancy ||
		              c->m_fAirResistance != a.Dimension.x * a.Dimension.z / a.fMass)) ||
		    (centre && (c->m_vecCentreOfMass.x != a.CentreOfMass.x || c->m_vecCentreOfMass.y != a.CentreOfMass.y ||
		                c->m_vecCentreOfMass.z != a.CentreOfMass.z)) ||
		    (suspension && (!mi->GetRwObject() || !col || !col->lines || col->numLines < 4))) {
			Error("Handling: model %d has a special or incomplete live instance\n", model);
			return false;
		}
		changes[changeCount++] = { c, id, mass, centre, suspension };
	}
	return true;
}

void cHandlingDataMgr::CommitGroundHandling(const cHandlingDataMgr &next)
{
	for (int i = NUMHANDLINGS; i < count; ++i) {
		if (!IsGroundHandling(i)) continue;
		const float speed = HandlingData[i].Transmission.fCurVelocity;
		HandlingData[i] = next.HandlingData[i];
		HandlingData[i].Transmission.fCurVelocity = speed;
	}
	for (int k = 0; k < changeCount; ++k) {
		const LiveChange &x = changes[k];
		CAutomobile *c = x.car;
		const tHandlingData &d = HandlingData[x.id];
		if (x.mass) {
			c->m_fMass = d.fMass;
			c->m_fTurnMass = d.fTurnMass;
			c->m_fAirResistance = d.Dimension.x * d.Dimension.z / d.fMass;
			c->m_fBuoyancy = d.fBuoyancy;
		}
		if (x.centre) c->m_vecCentreOfMass = d.CentreOfMass;
		if (c->m_nCurrentGear > d.Transmission.nNumberOfGears) {
			c->m_nCurrentGear = (uint8)d.Transmission.nNumberOfGears;
			c->m_fChangeGearTime = 0;
		}
		if (x.suspension) {
			c->SetupSuspensionLines();
			for (int w = 0; w < 4; ++w)
				c->m_aSuspensionSpringRatioPrev[w] = c->m_aSuspensionSpringRatio[w] = 1.0f;
		}
	}
	changeCount = 0;
}
#else
void
cHandlingDataMgr::Initialise(void)
{
	LoadHandlingData();
	field_0 = 0.1f;
	fWheelFriction = 0.9f;
	field_8 = 1.0f;
	field_C = 0.8f;
	field_10 = 0.98f;
}

void
cHandlingDataMgr::LoadHandlingData(void)
{
	char *start, *end;
	char line[201];	// weird value
	char delim[4];	// not sure
	char *word;
	int field, handlingId;
	int keepGoing;
	tHandlingData *handling;
	tFlyingHandlingData *flyingHandling;
	tBoatHandlingData *boatHandling;
	tBikeHandlingData *bikeHandling;

	CFileMgr::SetDir("DATA");
	if(CFileMgr::LoadFile(HandlingFilename, work_buff, sizeof(work_buff), "r") <= 0 &&
	   CFileMgr::LoadFile("HANDLING.CFG", work_buff, sizeof(work_buff), "r") <= 0){
		CFileMgr::SetDir("");
		return;
	}
	CFileMgr::SetDir("");

	start = (char*)work_buff;
	end = start+1;
	handling = nil;
	flyingHandling = nil;
	boatHandling = nil;
	bikeHandling = nil;
	keepGoing = 1;

	while(keepGoing){
		// find end of line
		while(*end != '\n') end++;

		// get line
		int32 lineLength = end - start;
#ifdef GTA_PS2
		// CRs are left untouched. we assume every line ends in one
		lineLength--;
#endif
		strncpy(line, start, lineLength);
		line[lineLength] = '\0';
		start = end+1;
		end = start+1;

		// yeah, this is kinda crappy
		if(strcmp(line, ";the end") == 0)
			keepGoing = 0;
		else if(line[0] != ';'){
			if(line[0] == '!'){
				// Bike data
				field = 0;
				strcpy(delim, " \t");
				// FIX: game seems to use a do-while loop here
				for(word = strtok(line, delim); word; word = strtok(nil, delim)){
					switch(field){
					case  0: break;
					case  1:
						handlingId = FindExactWord(word, (const char*)VehicleNames, 14, NUMHANDLINGS);
						assert(handlingId >= 0 && handlingId < NUMHANDLINGS);
						bikeHandling = GetBikePointer(handlingId);
						bikeHandling->nIdentifier = (tVehicleType)handlingId;
						break;
					case  2: bikeHandling->fLeanFwdCOM = atof(word); break;
					case  3: bikeHandling->fLeanFwdForce = atof(word); break;
					case  4: bikeHandling->fLeanBakCOM = atof(word); break;
					case  5: bikeHandling->fLeanBackForce = atof(word); break;
					case  6: bikeHandling->fMaxLean = atof(word); break;
					case  7: bikeHandling->fFullAnimLean = atof(word); break;
					case  8: bikeHandling->fDesLean = atof(word); break;
					case  9: bikeHandling->fSpeedSteer = atof(word); break;
					case 10: bikeHandling->fSlipSteer = atof(word); break;
					case 11: bikeHandling->fNoPlayerCOMz = atof(word); break;
					case 12: bikeHandling->fWheelieAng = atof(word); break;
					case 13: bikeHandling->fStoppieAng = atof(word); break;
					case 14: bikeHandling->fWheelieSteer = atof(word); break;
					case 15: bikeHandling->fWheelieStabMult = atof(word); break;
					case 16: bikeHandling->fStoppieStabMult = atof(word); break;
					}
					field++;
				}
				ConvertBikeDataToGameUnits(bikeHandling);
			}else if(line[0] == '$'){
				// Flying data
				field = 0;
				strcpy(delim, " \t");
				// FIX: game seems to use a do-while loop here
				for(word = strtok(line, delim); word; word = strtok(nil, delim)){
					switch(field){
					case  0: break;
					case  1:
						handlingId = FindExactWord(word, (const char*)VehicleNames, 14, NUMHANDLINGS);
						assert(handlingId >= 0 && handlingId < NUMHANDLINGS);
						flyingHandling = GetFlyingPointer(handlingId);
						flyingHandling->nIdentifier = (tVehicleType)handlingId;
						break;
					case  2: flyingHandling->fThrust = atof(word); break;
					case  3: flyingHandling->fThrustFallOff = atof(word); break;
					case  4: flyingHandling->fYaw = atof(word); break;
					case  5: flyingHandling->fYawStab = atof(word); break;
					case  6: flyingHandling->fSideSlip = atof(word); break;
					case  7: flyingHandling->fRoll = atof(word); break;
					case  8: flyingHandling->fRollStab = atof(word); break;
					case  9: flyingHandling->fPitch = atof(word); break;
					case 10: flyingHandling->fPitchStab = atof(word); break;
					case 11: flyingHandling->fFormLift = atof(word); break;
					case 12: flyingHandling->fAttackLift = atof(word); break;
					case 13: flyingHandling->fMoveRes = atof(word); break;
					case 14: flyingHandling->vecTurnRes.x = atof(word); break;
					case 15: flyingHandling->vecTurnRes.y = atof(word); break;
					case 16: flyingHandling->vecTurnRes.z = atof(word); break;
					case 17: flyingHandling->vecSpeedRes.x = atof(word); break;
					case 18: flyingHandling->vecSpeedRes.y = atof(word); break;
					case 19: flyingHandling->vecSpeedRes.z = atof(word); break;
					}
					field++;
				}
			}else if(line[0] == '%'){
				// Boat data
				field = 0;
				strcpy(delim, " \t");
				// FIX: game seems to use a do-while loop here
				for(word = strtok(line, delim); word; word = strtok(nil, delim)){
					switch(field){
					case  0: break;
					case  1:
						handlingId = FindExactWord(word, (const char*)VehicleNames, 14, NUMHANDLINGS);
						assert(handlingId >= 0 && handlingId < NUMHANDLINGS);
						boatHandling = GetBoatPointer(handlingId);
						boatHandling->nIdentifier = (tVehicleType)handlingId;
						break;
					case  2: boatHandling->fThrustY = atof(word); break;
					case  3: boatHandling->fThrustZ = atof(word); break;
					case  4: boatHandling->fThrustAppZ = atof(word); break;
					case  5: boatHandling->fAqPlaneForce = atof(word); break;
					case  6: boatHandling->fAqPlaneLimit = atof(word); break;
					case  7: boatHandling->fAqPlaneOffset = atof(word); break;
					case  8: boatHandling->fWaveAudioMult = atof(word); break;
					case  9: boatHandling->vecMoveRes.x = atof(word); break;
					case 10: boatHandling->vecMoveRes.y = atof(word); break;
					case 11: boatHandling->vecMoveRes.z = atof(word); break;
					case 12: boatHandling->vecTurnRes.x = atof(word); break;
					case 13: boatHandling->vecTurnRes.y = atof(word); break;
					case 14: boatHandling->vecTurnRes.z = atof(word); break;
					case 15: boatHandling->fLook_L_R_BehindCamHeight = atof(word); break;
					}
					field++;
				}
			}else{
				field = 0;
				strcpy(delim, " \t");
				// FIX: game seems to use a do-while loop here
				for(word = strtok(line, delim); word; word = strtok(nil, delim)){
					switch(field){
					case  0:
						handlingId = FindExactWord(word, (const char*)VehicleNames, 14, NUMHANDLINGS);
						assert(handlingId >= 0 && handlingId < NUMHANDLINGS);
						handling = &HandlingData[handlingId];
						handling->nIdentifier = (tVehicleType)handlingId;
						break;
					case  1: handling->fMass = atof(word); break;
					case  2: handling->Dimension.x = atof(word); break;
					case  3: handling->Dimension.y = atof(word); break;
					case  4: handling->Dimension.z = atof(word); break;
					case  5: handling->CentreOfMass.x = atof(word); break;
					case  6: handling->CentreOfMass.y = atof(word); break;
					case  7: handling->CentreOfMass.z = atof(word); break;
					case  8: handling->nPercentSubmerged = atoi(word); break;
					case  9: handling->fTractionMultiplier = atof(word); break;
					case 10: handling->fTractionLoss = atof(word); break;
					case 11: handling->fTractionBias = atof(word); break;
					case 12: handling->Transmission.nNumberOfGears = atoi(word); break;
					case 13: handling->Transmission.fMaxVelocity = atof(word); break;
					case 14: handling->Transmission.fEngineAcceleration = atof(word) * 0.4; break;
					case 15: handling->Transmission.nDriveType = word[0]; break;
					case 16: handling->Transmission.nEngineType = word[0]; break;
					case 17: handling->fBrakeDeceleration = atof(word); break;
					case 18: handling->fBrakeBias = atof(word); break;
					case 19: handling->bABS = !!atoi(word); break;
					case 20: handling->fSteeringLock = atof(word); break;
					case 21: handling->fSuspensionForceLevel = atof(word); break;
					case 22: handling->fSuspensionDampingLevel = atof(word); break;
					case 23: handling->fSeatOffsetDistance = atof(word); break;
					case 24: handling->fCollisionDamageMultiplier = atof(word); break;
					case 25: handling->nMonetaryValue = atoi(word); break;
					case 26: handling->fSuspensionUpperLimit = atof(word); break;
					case 27: handling->fSuspensionLowerLimit = atof(word); break;
					case 28: handling->fSuspensionBias = atof(word); break;
					case 29: handling->fSuspensionAntidiveMultiplier = atof(word); break;
					case 30:
						sscanf(word, "%x", &handling->Flags);
						handling->Transmission.Flags = handling->Flags;
						break;
					case 31: handling->FrontLights = atoi(word); break;
					case 32: handling->RearLights = atoi(word); break;
					}
					field++;
				}
				ConvertDataToGameUnits(handling);
			}
		}
	}
}
#endif

int
cHandlingDataMgr::FindExactWord(const char *word, const char *words, int wordLen, int numWords)
{
	int i;

	for(i = 0; i < numWords; i++){
		// BUG: the game does something really stupid here, it's fixed here
		if(strncmp(word, words, wordLen) == 0)
			return i;
		words += wordLen;
	}
	return numWords;
}


void
cHandlingDataMgr::ConvertDataToGameUnits(tHandlingData *handling)
{
	// convert distance to m, time to 1/50s
	float velocity, a, b;

	handling->Transmission.fEngineAcceleration *= 1.0f/(50.0f*50.0f);
	handling->Transmission.fMaxVelocity *= 1000.0f/(60.0f*60.0f * 50.0f);
	handling->fBrakeDeceleration *= 1.0f/(50.0f*50.0f);
	handling->fTurnMass = (sq(handling->Dimension.x) + sq(handling->Dimension.y)) * handling->fMass / 12.0f;
	if(handling->fTurnMass < 10.0f)
		handling->fTurnMass *= 5.0f;
	handling->fInvMass = 1.0f/handling->fMass;
	handling->fCollisionDamageMultiplier *= 2000.0f/handling->fMass;
	handling->fBuoyancy = 100.0f/handling->nPercentSubmerged * GRAVITY*handling->fMass;

	// Don't quite understand this. What seems to be going on is that
	// we calculate a drag (air resistance) deceleration for a given velocity and
	// find the intersection between that and the max engine acceleration.
	// at that point the car cannot accelerate any further and we've found the max velocity.
	a = 0.0f;
	b = 100.0f;
	velocity = handling->Transmission.fMaxVelocity;
	while(a < b && velocity > 0.0f){
		velocity -= 0.01f;
		// what's the 1/6?
		a = handling->Transmission.fEngineAcceleration/6.0f;
		// no density or drag coefficient here...
		float a_drag = 0.5f*SQR(velocity) * handling->Dimension.x*handling->Dimension.z / handling->fMass;
		// can't make sense of this... maybe  v - v/(drag + 1)  ? but that doesn't make so much sense either
		b = -velocity * (1.0f/(a_drag + 1.0f) - 1.0f);
	}

	if(handling->nIdentifier == HANDLING_RCBANDIT){
		handling->Transmission.fMaxCruiseVelocity = handling->Transmission.fMaxVelocity;
		handling->Transmission.fMaxReverseVelocity = -handling->Transmission.fMaxVelocity;
#ifdef VEHICLE_EXT
	}else if((handling->nIdentifier >= HANDLING_BIKE && handling->nIdentifier <= HANDLING_FREEWAY) ||
	         (handling->nIdentifier >= NUMHANDLINGS && (handling->Flags & HANDLING_IS_BIKE))){
#else
	}else if(handling->nIdentifier >= HANDLING_BIKE && handling->nIdentifier <= HANDLING_FREEWAY){
#endif
		handling->Transmission.fMaxCruiseVelocity = velocity;
		handling->Transmission.fMaxVelocity = velocity * 1.2f;
		handling->Transmission.fMaxReverseVelocity = -0.05f;
	}else{
		handling->Transmission.fMaxCruiseVelocity = velocity;
		handling->Transmission.fMaxVelocity = velocity * 1.2f;
		handling->Transmission.fMaxReverseVelocity = -0.2f;
	}

	if(handling->Transmission.nDriveType == '4')
		handling->Transmission.fEngineAcceleration /= 4.0f;
	else
		handling->Transmission.fEngineAcceleration /= 2.0f;

	handling->Transmission.InitGearRatios();
}

void
cHandlingDataMgr::ConvertBikeDataToGameUnits(tBikeHandlingData *handling)
{
	handling->fMaxLean = Sin(DEGTORAD(handling->fMaxLean));
	handling->fFullAnimLean = DEGTORAD(handling->fFullAnimLean);
	handling->fWheelieAng = Sin(DEGTORAD(handling->fWheelieAng));
	handling->fStoppieAng = Sin(DEGTORAD(handling->fStoppieAng));
}

#ifdef GROUND_VEHICLE_EXT
int32
cHandlingDataMgr::GetHandlingId(const char *name)
{
	const int id = FindName(name);
	if (id < 0 || !loaded[id]) {
		Error("Handling: unresolved name '%.15s'\n", name ? name : "<null>");
		return -1;
	}
	return id;
}

tFlyingHandlingData*
cHandlingDataMgr::GetFlyingPointer(int32 id)
{
	if (id < 0 || id >= count || !loaded[id]) {
		Error("Handling: invalid flying slot %d\n", id);
		return nil;
	}
	if (special[id] & 2) return &FlyingHandlingData[id];
	if (id >= NUMHANDLINGS && (HandlingData[id].Flags & (HANDLING_IS_PLANE | HANDLING_IS_HELI))) {
		Error("Handling: missing flight row for %s\n", names[id]);
		return nil;
	}
	return &FlyingHandlingData[HANDLING_SEAPLANE];
}

tBoatHandlingData*
cHandlingDataMgr::GetBoatPointer(int32 id)
{
	if (id >= 0 && id < count && loaded[id] && (special[id] & 4))
		return &BoatHandlingData[id];
	Error("Handling: invalid boat slot %d\n", id);
	return nil;
}
#else
int32
cHandlingDataMgr::GetHandlingId(const char *name)
{
	int i;
	for(i = 0; i < NUMHANDLINGS; i++)
		if(strncmp(VehicleNames[i], name, 14) == 0)
			break;
	return i;
}

tFlyingHandlingData*
cHandlingDataMgr::GetFlyingPointer(uint8 id)
{
#ifdef FIGHTER_PLANE
	if(id >= HANDLING_SEAPLANE && id <= HANDLING_SHAMAL)
#else
	if(id >= HANDLING_SEAPLANE && id <= HANDLING_RCCOPTER)
#endif
		return &FlyingHandlingData[id-HANDLING_SEAPLANE];
	return &FlyingHandlingData[0];
}

tBoatHandlingData*
cHandlingDataMgr::GetBoatPointer(uint8 id)
{
	if(id >= HANDLING_PREDATOR && id <= HANDLING_SEAPLANE)
		return &BoatHandlingData[id-HANDLING_PREDATOR];
	return &BoatHandlingData[0];
}
#endif

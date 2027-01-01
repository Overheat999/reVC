#include "common.h"
#include "PedConfig.h"

#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "AnimBlendAssociation.h"
#include "AnimManager.h"
#include "Bones.h"
#include "Camera.h"
#include "CdStream.h"
#include "CivilianPed.h"
#include "CutsceneMgr.h"
#include "EmergencyPed.h"
#include "FileMgr.h"
#include "Gangs.h"
#include "General.h"
#include "Hud.h"
#include "ModelIndices.h"
#include "ModelInfo.h"
#include "Pad.h"
#include "Ped.h"
#include "PedModelInfo.h"
#include "PedPlacement.h"
#include "PlayerInfo.h"
#include "PlayerPed.h"
#include "Pools.h"
#include "Population.h"
#include "Replay.h"
#include "RwHelper.h"
#include "Script.h"
#include "Streaming.h"
#include "TempColModels.h"
#include "Timer.h"
#include "TxdStore.h"
#include "UiFocus.h"
#include "Vehicle.h"
#include "DataFile.h"
#include "WeaponInfo.h"
#include "World.h"
#ifdef MODERN_TPS_COMBAT
#include "TpsCombat.h"
#endif
#ifdef DEBUGMENU
#include "debugmenu.h"
#endif

namespace PedConfig {
namespace {

static const char *kIniFileName       = "ped_models.ini";
static const char *kDefaultExtImgPath = "MODELS\\PEDS_EXT.IMG";

struct Config {
	PedProfile peds[MaxExtendedPeds];
	PlayerOutfitProfile outfits[MaxPlayerOutfits];
	CPedStats stats[MAX_EXT_PEDSTATS];
	char images[MaxExtraImages][64];
	int pedCount, outfitCount, statsCount, imageCount;
	bool outfitKeys;
};

struct PoolEntry {
	int32 modelId, weight;
};

struct EventSlot {
	int32 ref = -1, modelId = -1;
	BodyguardState guard;
};

enum class GrantState : uint8 { Idle, Waiting, Equipped };

struct WeaponGrant {
	int32 ref, modelId;
	eWeaponType weapon;
	uint32 startedAt;
	GrantState state;
	bool patrolDeferred;
};

Config s_config, s_pending;
PedProfile s_peds[MaxExtendedPeds];
int s_pedCount;
int16 s_idToProfile[MaxExtendedPeds];
PoolEntry s_copPools[COP_ARMY + 1][MaxCopExtraModels];
PoolEntry s_gangPools[NUM_GANGS][MaxGangExtraModels];
int s_copPoolCounts[COP_ARMY + 1], s_gangPoolCounts[NUM_GANGS];
EventSlot s_events[16];
WeaponGrant s_grants[NUMPEDS];
bool s_hasPendingWeapons;
bool s_finished, s_rejected, s_registered;
int s_selectedOutfitIdx;
#ifdef DEBUGMENU
int s_selectedPedIdx;
#endif

bool Same(const char *a, const char *b)
{
	return a && b && !CGeneral::faststricmp(a, b);
}

using DataFile::Identifier;
using DataFile::Trim;
using DataFile::Integer;
using DataFile::Number;

bool ParseBool(const char *s, bool &out)
{
	if (Same(s, "1") || Same(s, "true") || Same(s, "yes") || Same(s, "on")) {
		out = true;
		return true;
	}
	if (Same(s, "0") || Same(s, "false") || Same(s, "no") || Same(s, "off")) {
		out = false;
		return true;
	}
	return false;
}

bool FileExistsReadable(const char *path)
{
	if (!path || !*path)
		return false;
	const int fd = CFileMgr::OpenFile(path, "rb");
	if (fd > 0) {
		CFileMgr::CloseFile(fd);
		return true;
	}
	return false;
}

bool ValidImagePath(const char *path)
{
	const size_t n = strlen(path);
	if (n <= 11 || n >= sizeof(s_config.images[0]) || strncasecmp(path, "MODELS\\", 7) ||
	    !Same(path + n - 4, ".img") || strstr(path, "..") || strstr(path, "\\\\"))
		return false;
	for (size_t i = 7; i < n - 4; ++i) {
		const char c = path[i];
		if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
		      (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '\\'))
			return false;
	}
	return path[n - 5] != '\\';
}

void TryMountImgPair(const char *path, bool optional)
{
	char dir[64];
	strcpy(dir, path);
	strcpy(dir + strlen(dir) - 3, "DIR");
	const bool imgFound = FileExistsReadable(path);
	const bool dirFound = FileExistsReadable(dir);
	if (!imgFound || !dirFound) {
		if (!optional || imgFound || dirFound)
			Error("PedConfig: missing IMG/DIR pair: %s / %s\n", path, dir);
		return;
	}
	for (int i = 0; i < CdStreamGetNumImages(); ++i)
		if (Same(CdStreamGetImageName(i), path))
			return;
	if (!CdStreamAddImage(path))
		Error("PedConfig: failed to mount %s (check capacity)\n", path);
}

AssocGroupId FindLocomotion(const char *name)
{
	for (int i = 0; i < NUM_ANIM_ASSOC_GROUPS; ++i) {
		const AssocGroupId group = (AssocGroupId)i;
		if (IsLocomotion(group) && Same(CAnimManager::GetAnimGroupName(group), name))
			return group;
	}
	return NUM_ANIM_ASSOC_GROUPS;
}

int32 ParseGangIndex(const char *s)
{
	if (!s || !*s || Same(s, "none"))
		return -1;
	int32 n = -1;
	if (Integer(s, 0, NUM_GANGS - 1, n))
		return n;
	if (Same(s, "CUBAN")    || Same(s, "GANG1")) return GANG_CUBAN;
	if (Same(s, "HAITIAN")  || Same(s, "GANG2")) return GANG_HAITIAN;
	if (Same(s, "STREET")   || Same(s, "GANG3")) return GANG_STREET;
	if (Same(s, "DIAZ")     || Same(s, "GANG4")) return GANG_DIAZ;
	if (Same(s, "SECURITY") || Same(s, "PIG") || Same(s, "GANG5")) return GANG_SECURITY;
	if (Same(s, "BIKER")    || Same(s, "GANG6")) return GANG_BIKER;
	if (Same(s, "PLAYER")   || Same(s, "VERCETTI") || Same(s, "GANG7")) return GANG_PLAYER;
	if (Same(s, "GOLFER")   || Same(s, "GANG8")) return GANG_GOLFER;
	if (Same(s, "GANG9"))                        return GANG_9;
	return -1;
}

int32 ParseCopRole(const char *s)
{
	if (!s || !*s || Same(s, "none")) return -1;
	if (Same(s, "street") || Same(s, "cop"))  return COP_STREET;
	if (Same(s, "swat"))                      return COP_SWAT;
	if (Same(s, "fbi"))                       return COP_FBI;
	if (Same(s, "army") || Same(s, "military")) return COP_ARMY;
	return -1;
}

int32 ResolveVoiceName(const char *s)
{
	if (!s || !*s || Same(s, "auto") || Same(s, "none"))
		return -1;
	int32 num = -1;
	if (Integer(s, 0, MI_SPECIAL01 - 1, num))
		return num;
	if (Same(s, "player") || Same(s, "tommy")) return MI_PLAYER;
	if (Same(s, "cop"))                        return MI_COP;
	if (Same(s, "swat"))                       return MI_SWAT;
	if (Same(s, "fbi"))                        return MI_FBI;
	if (Same(s, "army"))                       return MI_ARMY;
	if (Same(s, "medic"))                      return MI_MEDIC;
	if (Same(s, "fireman"))                    return MI_FIREMAN;
	if (Same(s, "male") || Same(s, "civmale")) return MI_HMYST;
	if (Same(s, "female") || Same(s, "civfemale")) return MI_WFYST;
	if (Same(s, "security") || Same(s, "pig")) return MI_GDA;
	if (Same(s, "cuban"))                      return MI_CBA;
	if (Same(s, "haitian"))                    return MI_HNA;
	if (Same(s, "diaz"))                       return MI_CLA;
	if (Same(s, "biker"))                      return MI_BKA;
	if (Same(s, "vercetti"))                   return MI_PGA;
	if (Same(s, "vice"))                       return MI_VICE1;
	return -2;
}

bool ParseWeaponName(const char *value, eWeaponType &out)
{
	out = Same(value, "none") ? WEAPONTYPE_UNARMED : CWeaponInfo::FindWeaponTypeNoCase(value);
	return IsValidWeaponType(out);
}

bool ParsePedGroupList(char *value, PedProfile &p)
{
	if (Same(value, "none"))
		return true;
	if (Same(value, "all")) {
		p.injectAllGroups = true;
		return true;
	}
	while (value) {
		char *end = strchr(value, ',');
		if (end)
			*end++ = '\0';
		char *dash = strchr(value, '-');
		if (dash)
			*dash++ = '\0';
		int32 lo, hi;
		if (!Integer(Trim(value), 0, MaxPedGroupTargets - 1, lo))
			return false;
		hi = lo;
		if (dash && !Integer(Trim(dash), lo, MaxPedGroupTargets - 1, hi))
			return false;
		for (int32 g = lo; g <= hi; ++g)
			p.groupMask[g >> 3] |= (uint8)(1u << (g & 7));
		value = end;
	}
	return true;
}

void InitDefaultPedProfile(PedProfile &p, const char *secName)
{
	memset(&p, 0, sizeof(p));
	strcpy(p.sectionName, secName);
	strcpy(p.modelName, secName);
	p.modelId      = -1;
	p.pedType      = NUM_PEDTYPES;
	p.pedStatType  = PEDSTAT_SENSIBLE_GUY;
	p.animGroup    = ASSOCGRP_STD;
	p.carsCanDrive = 0x7Fu;
	p.radio1       = 0;
	p.radio2       = 1;
	p.role         = PED_ROLE_CIVILIAN;
	p.gender       = PED_GENDER_AUTO;
	p.voiceModel   = -1;
	p.health       = 0.0f;
	p.armour       = -1.0f;
	p.accuracy     = -1;
	p.weapon       = WEAPONTYPE_UNARMED;
	p.weaponChance = 100;
	p.gangIndex    = -1;
	p.copType      = -1;
	p.spawnWeight  = 10;
}

void InitDefaultOutfit(PlayerOutfitProfile &o, const char *secName)
{
	memset(&o, 0, sizeof(o));
	strcpy(o.sectionName, secName);
	strcpy(o.displayName, secName);
	strcpy(o.modelName, secName);
	o.animGroup        = NUM_ANIM_ASSOC_GROUPS;
	o.voiceModel       = -1;
	o.suppressBmpSkin  = false;
	o.actsAsCopUniform = false;
	o.fireProof        = false;
}

bool ParseStat(CPedStats &st, const char *key, const char *val, bool first)
{
	if (Same(key, "base")) {
		const ePedStats base = CPedStats::GetPedStatType(val);
		if (!first || base >= NUM_PEDSTATS)
			return false;
		char name[sizeof(st.m_name)];
		strcpy(name, st.m_name);
		st = *CPedStats::GetStats(base);
		strcpy(st.m_name, name);
		return true;
	}
	if (Same(key, "fleeDistance"))      return Number(val, st.m_fleeDistance, 0, 200);
	if (Same(key, "headingChangeRate")) return Number(val, st.m_headingChangeRate, 1, 60);
	if (Same(key, "attackStrength"))    return Number(val, st.m_attackStrength, 0.1, 10);
	if (Same(key, "defendWeakness"))    return Number(val, st.m_defendWeakness, 0.1, 10);
	int32 v;
	if (Same(key, "flags") && Integer(val, 0, 32767, v)) {
		st.m_flags = (int16)v;
		return true;
	}
	if (!Integer(val, 0, 100, v))
		return false;
	if (Same(key, "fear"))             st.m_fear = (int8)v;
	else if (Same(key, "temper"))      st.m_temper = (int8)v;
	else if (Same(key, "sexiness"))    st.m_sexiness = (int8)v;
	else if (Same(key, "lawfulness"))  st.m_lawfulness = (int8)v;
	else return false;
	return true;
}

template<size_t N>
bool ReadIdent(char (&dest)[N], const char *value)
{
	if (!Identifier(value, N))
		return false;
	strcpy(dest, value);
	return true;
}

bool ParsePed(PedProfile &p, const char *key, char *val)
{
	if (Same(key, "id"))           return Integer(val, FirstId, LastId, p.modelId);
	if (Same(key, "model"))        return ReadIdent(p.modelName, val);
	if (Same(key, "txd"))          return ReadIdent(p.txdName, val);
	if (Same(key, "pedStats"))     return ReadIdent(p.pedStatsName, val);
	if (Same(key, "animGroup"))    return ReadIdent(p.animGroupName, val) && FindLocomotion(val) != NUM_ANIM_ASSOC_GROUPS;
	if (Same(key, "carsCanDrive")) {
		p.hasDriveMask = DataFile::Hex(val, p.carsCanDrive);
		return p.hasDriveMask;
	}
	if (Same(key, "health"))       return Number(val, p.health, 0, 1000);
	if (Same(key, "armour"))       return Number(val, p.armour, 0, 500);
	if (Same(key, "accuracy"))     return Integer(val, 0, 100, p.accuracy);
	if (Same(key, "weaponChance")) return Integer(val, 0, 100, p.weaponChance);
	if (Same(key, "spawnWeight"))  return Integer(val, 1, 1000, p.spawnWeight);
	if (Same(key, "weapon"))       return ParseWeaponName(val, p.weapon);
	if (Same(key, "pedGroups"))    return ParsePedGroupList(val, p);
	if (Same(key, "voice")) {
		p.voiceModel = ResolveVoiceName(val);
		return p.voiceModel >= -1;
	}
	if (Same(key, "pedType")) {
		p.pedType = CPedType::FindPedType(val);
		return p.pedType >= PEDTYPE_CIVMALE && p.pedType < NUM_PEDTYPES;
	}
	if (Same(key, "gang")) {
		p.gangIndex = ParseGangIndex(val);
		return p.gangIndex >= 0 || Same(val, "none");
	}
	if (Same(key, "copRole")) {
		p.copType = ParseCopRole(val);
		return p.copType >= 0 || Same(val, "none");
	}
	int32 v;
	if (Same(key, "radio1") && Integer(val, -1, 20, v)) {
		p.radio1 = (int8)v;
		p.hasRadio1 = true;
	} else if (Same(key, "radio2") && Integer(val, -1, 20, v)) {
		p.radio2 = (int8)v;
		p.hasRadio2 = true;
	}
	else if (Same(key, "role")) {
		if (Same(val, "civilian"))       p.role = PED_ROLE_CIVILIAN;
		else if (Same(val, "gang"))      p.role = PED_ROLE_GANG;
		else if (Same(val, "cop"))       p.role = PED_ROLE_COP;
		else if (Same(val, "emergency")) p.role = PED_ROLE_EMERGENCY;
		else if (Same(val, "mercenary")) p.role = PED_ROLE_MERCENARY;
		else if (Same(val, "special"))   p.role = PED_ROLE_SPECIAL;
		else return false;
	} else if (Same(key, "gender")) {
		if (Same(val, "male"))        p.gender = PED_GENDER_MALE;
		else if (Same(val, "female")) p.gender = PED_GENDER_FEMALE;
		else if (Same(val, "auto"))   p.gender = PED_GENDER_AUTO;
		else return false;
	} else return false;
	return true;
}

bool ParseOutfit(PlayerOutfitProfile &o, const char *key, const char *val)
{
	if (Same(key, "model")) return ReadIdent(o.modelName, val);
	if (Same(key, "txd")) return ReadIdent(o.txdOverride, val);
	if (Same(key, "suppressBmpSkin")) return ParseBool(val, o.suppressBmpSkin);
	if (Same(key, "actsAsCopUniform")) return ParseBool(val, o.actsAsCopUniform);
	if (Same(key, "fireProof")) return ParseBool(val, o.fireProof);
	if (Same(key, "display") && strlen(val) < sizeof(o.displayName)) {
		strcpy(o.displayName, val);
		return true;
	}
	if (Same(key, "animGroup")) {
		o.animGroup = FindLocomotion(val);
		return o.animGroup != NUM_ANIM_ASSOC_GROUPS;
	}
	if (Same(key, "voice")) {
		o.voiceModel = ResolveVoiceName(val);
		return o.voiceModel >= -1;
	}
	return false;
}

template<class T>
bool NamesOverlap(const T &a, const T &b)
{
	return Same(a.sectionName, b.sectionName) || Same(a.modelName, b.modelName) ||
	       Same(a.sectionName, b.modelName) || Same(a.modelName, b.sectionName);
}

bool GroupType(ePedType type)
{
	return type == PEDTYPE_CIVMALE || type == PEDTYPE_CIVFEMALE ||
	       type == PEDTYPE_CRIMINAL || type == PEDTYPE_PROSTITUTE;
}

bool Coherent(const PedProfile &p)
{
	if ((p.copType >= 0) != (p.role == PED_ROLE_COP) || (p.gangIndex >= 0) != (p.role == PED_ROLE_GANG))
		return false;
	if (p.role != PED_ROLE_CIVILIAN) {
		if (p.injectAllGroups)
			return false;
		for (uint8 mask : p.groupMask)
			if (mask)
				return false;
	}
	switch (p.role) {
	case PED_ROLE_CIVILIAN:  return GroupType(p.pedType);
	case PED_ROLE_COP:       return p.pedType == PEDTYPE_COP;
	case PED_ROLE_GANG:      return int(p.pedType) == int(PEDTYPE_GANG1) + p.gangIndex;
	case PED_ROLE_EMERGENCY: return p.pedType == PEDTYPE_EMERGENCY || p.pedType == PEDTYPE_FIREMAN;
	case PED_ROLE_MERCENARY: return p.pedType == PEDTYPE_CRIMINAL || p.pedType == PEDTYPE_SPECIAL;
	case PED_ROLE_SPECIAL:   return p.pedType == PEDTYPE_SPECIAL;
	}
	return false;
}

bool ValidateConfig(Config &c)
{
	for (int i = 0; i < c.pedCount; ++i) {
		PedProfile &p = c.peds[i];
		if (!IsCandidateId(p.modelId) || Same(p.modelName, "player") ||
		    (p.pedType != NUM_PEDTYPES && !Coherent(p))) {
			Error("PedConfig: invalid ID, role or group in [ped:%s]\n", p.sectionName);
			return false;
		}
		for (int j = 0; j < i; ++j)
			if (p.modelId == c.peds[j].modelId || NamesOverlap(p, c.peds[j])) {
				Error("PedConfig: duplicate or ambiguous ped %d (%s)\n", p.modelId, p.sectionName);
				return false;
			}
	}
	bool hasDefault = false;
	for (int i = 0; i < c.outfitCount; ++i)
		hasDefault |= Same(c.outfits[i].modelName, "player");
	if (!hasDefault) {
		if (c.outfitCount >= MaxPlayerOutfits) {
			Error("PedConfig: reserve an outfit slot for player\n");
			return false;
		}
		memmove(c.outfits + 1, c.outfits, sizeof(c.outfits[0]) * c.outfitCount++);
		InitDefaultOutfit(c.outfits[0], "player");
		strcpy(c.outfits[0].displayName, "Default Tommy (player)");
	}
	for (int i = 0; i < c.outfitCount; ++i) {
		PlayerOutfitProfile &o = c.outfits[i];
		if (Same(o.modelName, "player")) {
			strcpy(o.modelName, "player");
			if (o.txdOverride[0]) {
				Error("PedConfig: player is the recovery model; use its original TXD binding\n");
				return false;
			}
		}
		for (int j = 0; j < i; ++j)
			if (NamesOverlap(o, c.outfits[j])) {
				Error("PedConfig: duplicate outfit alias or model %s\n", o.sectionName);
				return false;
			}
	}
	return true;
}

bool ReadConfig(Config &c, bool required)
{
	memset(&c, 0, sizeof(c));
	enum Section { NONE, IMAGES, CONTROLS, STATS, PED, OUTFIT };
	Section kind = NONE;
	bool present, imagesSeen = false, controlsSeen = false;
	char keys[32][32];
	int keyCount = 0;
	auto consume = [&](char *raw, int row) -> bool {
		raw[strcspn(raw, "#;")] = '\0';
		char *s = Trim(raw);
		if (!*s) return true;
		if (*s == '[') {
			char *end = strchr(s + 1, ']');
			if (!end || end[1]) return false;
			*end = '\0';
			char *tag = Trim(s + 1);
			keyCount = 0;
			if (Same(tag, "Images") && !imagesSeen) {
				kind = IMAGES;
				imagesSeen = true;
				return true;
			}
			if (Same(tag, "Controls") && !controlsSeen) {
				kind = CONTROLS;
				controlsSeen = true;
				return true;
			}
			char *sep = strchr(tag, ':');
			if (!sep) return false;
			*sep++ = '\0';
			tag = Trim(tag);
			const char *name = Trim(sep);
			if (Same(tag, "stats")) {
				if (c.statsCount >= MAX_EXT_PEDSTATS || !Identifier(name, sizeof(CPedStats::m_name)) ||
				    CPedStats::GetPedStatType(name) < NUM_PEDSTATS)
					return false;
				for (int j = 0; j < c.statsCount; ++j)
					if (Same(c.stats[j].m_name, name)) return false;
				CPedStats &st = c.stats[c.statsCount++];
				st = *CPedStats::GetStats(PEDSTAT_SENSIBLE_GUY);
				strcpy(st.m_name, name);
				kind = STATS;
				return true;
			}
			if (!Identifier(name, 20)) return false;
			if (Same(tag, "ped") && c.pedCount < MaxExtendedPeds) {
				InitDefaultPedProfile(c.peds[c.pedCount++], name);
				kind = PED;
			} else if (Same(tag, "outfit") && c.outfitCount < MaxPlayerOutfits) {
				InitDefaultOutfit(c.outfits[c.outfitCount++], name);
				kind = OUTFIT;
			} else return false;
			return true;
		}
		char *eq = strchr(s, '=');
		if (!eq) return false;
		*eq++ = '\0';
		const char *key = Trim(s);
		char *val = Trim(eq);
		if (!*key || !*val) return false;
		if (kind == IMAGES) {
			if (!Same(key, "img") || c.imageCount >= MaxExtraImages || !ValidImagePath(val))
				return false;
			strcpy(c.images[c.imageCount++], val);
			return true;
		}
		if (keyCount >= int(ARRAY_SIZE(keys)) || !Identifier(key, sizeof(keys[0]))) return false;
		for (int i = 0; i < keyCount; ++i)
			if (Same(keys[i], key)) return false;
		strcpy(keys[keyCount++], key);
		bool ok = false;
		switch (kind) {
		case CONTROLS: ok = Same(key, "outfitKeys") && ParseBool(val, c.outfitKeys); break;
		case STATS:    ok = ParseStat(c.stats[c.statsCount - 1], key, val, keyCount == 1); break;
		case PED:      ok = ParsePed(c.peds[c.pedCount - 1], key, val); break;
		case OUTFIT:   ok = ParseOutfit(c.outfits[c.outfitCount - 1], key, val); break;
		default: break;
		}
		if (!ok)
			Error("PedConfig: DATA\\%s:%d invalid key/value: %s\n", kIniFileName, row, key);
		return ok;
	};
	return DataFile::Read(kIniFileName, !required, present, consume) && ValidateConfig(c);
}

void NotifyHud(const char *msg)
{
	wchar text[128];
	size_t i = 0;
	for (; msg[i] && i < ARRAY_SIZE(text) - 1; ++i)
		text[i] = (wchar)(uint8)msg[i];
	text[i] = 0;
	CHud::SetHelpMessage(text, true);
}

int RegisteredIndex(int id)
{
	for (int i = 0; i < s_pedCount; ++i)
		if (s_peds[i].modelId == id)
			return i;
	return -1;
}

bool Bind(PedProfile p)
{
	const int idx = RegisteredIndex(p.modelId);
	const PedProfile *ide = idx < 0 ? nil : &s_peds[idx];
	CPedModelInfo *mi = nil;
	if (ide) {
		if (!ide->registeredFromIde || ide->registeredFromIni || !Same(ide->modelName, p.modelName) ||
		    (*p.txdName && !Same(ide->txdName, p.txdName)) ||
		    (p.pedType != NUM_PEDTYPES && p.pedType != ide->pedType))
			return false;
		p.registeredFromIde = true;
		strcpy(p.txdName, ide->txdName);
		p.pedType = ide->pedType;
		p.pedStatType = ide->pedStatType;
		p.animGroup = ide->animGroup;
		if (!p.hasDriveMask) p.carsCanDrive = ide->carsCanDrive;
		if (!p.hasRadio1) p.radio1 = ide->radio1;
		if (!p.hasRadio2) p.radio2 = ide->radio2;
		CBaseModelInfo *base = CModelInfo::GetModelInfo(p.modelId);
		if (!base || base->GetModelType() != MITYPE_PED)
			return false;
		mi = (CPedModelInfo*)base;
	} else {
		if (s_pedCount >= MaxExtendedPeds || CModelInfo::GetModelInfo(p.modelId) ||
		    CModelInfo::GetModelInfo(p.modelName, nil))
			return false;
		if (!*p.txdName) strcpy(p.txdName, p.modelName);
		if (p.pedType == NUM_PEDTYPES) p.pedType = PEDTYPE_CIVMALE;
	}
	if (*p.pedStatsName) p.pedStatType = CPedStats::GetPedStatType(p.pedStatsName);
	if (*p.animGroupName) p.animGroup = FindLocomotion(p.animGroupName);
	if (!Coherent(p) || p.pedStatType >= CPedStats::GetCount() || !IsLocomotion(p.animGroup))
		return false;
	if (!mi) {
		mi = CModelInfo::AddPedModel(p.modelId);
		if (!mi) return false;
		mi->SetModelName(p.modelName);
		mi->SetTexDictionary(p.txdName);
		mi->SetColModel(&CTempColModels::ms_colModelPed1);
	}
	mi->m_pedType = p.pedType;
	mi->m_pedStatType = p.pedStatType;
	mi->m_animGroup = p.animGroup;
	mi->m_carsCanDrive = p.carsCanDrive;
	mi->radio1 = p.radio1;
	mi->radio2 = p.radio2;
	p.registeredFromIni = true;
	if (idx < 0) s_peds[s_pedCount++] = p;
	else s_peds[idx] = p;
	return true;
}

bool ResolveOutfits(Config &c, const Config *previous)
{
	bool havePlayer = false;
	for (int i = 0; i < c.outfitCount; ++i) {
		PlayerOutfitProfile &o = c.outfits[i];
		CPlayerModelSource source;
		o.available = CStreaming::ResolvePlayerModel(o.modelName, o.txdOverride, source);
		if (!o.available)
			Error("PedConfig: missing outfit source or TXD: %s (%s)\n", o.modelName, o.txdOverride);
		if (previous && o.available != previous->outfits[i].available)
			return false;
		if (Same(o.modelName, "player"))
			havePlayer = o.available;
	}
	return havePlayer;
}

bool SameStructure(const Config &a, const Config &b)
{
	if (a.imageCount != b.imageCount || a.statsCount != b.statsCount ||
	    a.pedCount != b.pedCount || a.outfitCount != b.outfitCount)
		return false;
	for (int i = 0; i < a.imageCount; ++i)
		if (!Same(a.images[i], b.images[i])) return false;
	for (int i = 0; i < a.statsCount; ++i)
		if (!Same(a.stats[i].m_name, b.stats[i].m_name) ||
		    CPedStats::GetPedStatType(b.stats[i].m_name) != NUM_PEDSTATS + i)
			return false;
	for (int i = 0; i < a.pedCount; ++i) {
		const PedProfile &p = a.peds[i], &q = b.peds[i];
		if (p.modelId != q.modelId || !Same(p.modelName, q.modelName) || !Same(p.txdName, q.txdName) ||
		    !Same(p.sectionName, q.sectionName) || !Same(p.pedStatsName, q.pedStatsName) ||
		    !Same(p.animGroupName, q.animGroupName) || p.pedType != q.pedType || p.role != q.role ||
		    p.copType != q.copType || p.gangIndex != q.gangIndex || p.spawnWeight != q.spawnWeight ||
		    p.carsCanDrive != q.carsCanDrive || p.radio1 != q.radio1 || p.radio2 != q.radio2 ||
		    p.hasDriveMask != q.hasDriveMask || p.hasRadio1 != q.hasRadio1 || p.hasRadio2 != q.hasRadio2 ||
		    p.injectAllGroups != q.injectAllGroups || memcmp(p.groupMask, q.groupMask, sizeof(p.groupMask)))
			return false;
	}
	for (int i = 0; i < a.outfitCount; ++i) {
		const PlayerOutfitProfile &p = a.outfits[i], &q = b.outfits[i];
		if (!Same(p.sectionName, q.sectionName) || !Same(p.modelName, q.modelName) ||
		    !Same(p.txdOverride, q.txdOverride) || p.suppressBmpSkin != q.suppressBmpSkin)
			return false;
	}
	return true;
}

bool ValidWeaponSlot(eWeaponType weapon)
{
	if (!IsValidWeaponType(weapon)) return false;
	const uint32 slot = CWeaponInfo::GetWeaponInfo(weapon)->m_nWeaponSlot;
	return slot > WEAPONSLOT_UNARMED && slot < TOTAL_WEAPON_SLOTS;
}

bool CheckLoadouts(const Config &c)
{
	for (int i = 0; i < c.pedCount; ++i) {
		const PedProfile &p = c.peds[i];
		if (p.weapon != WEAPONTYPE_UNARMED && !ValidWeaponSlot(p.weapon)) {
			Error("PedConfig: invalid weapon or inventory slot for %s (%d)\n", p.modelName, int(p.weapon));
			return false;
		}
	}
	return true;
}

} // namespace

[[noreturn]] void RequiredAssetFailure(const char *message)
{
	Error("PedConfig: %s\n", message);
	fprintf(stderr, "PedConfig: %s\n", message);
	USERERROR("%s", message);
	std::exit(EXIT_FAILURE);
}

bool Begin(void)
{
	s_finished = s_registered = s_rejected = false;
	s_pedCount = s_selectedOutfitIdx = 0;
#ifdef DEBUGMENU
	s_selectedPedIdx = 0;
#endif
	ResetEventPeds();
	for (int16 &idx : s_idToProfile) idx = -1;
	memset(s_copPoolCounts, 0, sizeof(s_copPoolCounts));
	memset(s_gangPoolCounts, 0, sizeof(s_gangPoolCounts));
	CPedStats::ResetExtendedStats();
	if (!ReadConfig(s_config, false)) return false;
	for (int i = 0; i < s_config.statsCount; ++i) {
		const CPedStats &st = s_config.stats[i];
		if (CPedStats::RegisterExtendedStats(st.m_name, st) != NUM_PEDSTATS + i)
			return false;
	}
	return true;
}

void MountExtraImages(void)
{
	TryMountImgPair(kDefaultExtImgPath, true);
	for (int i = 0; i < s_config.imageCount; ++i)
		TryMountImgPair(s_config.images[i], false);
}

void Reject(void)
{
	s_rejected = true;
}

void OnIdePedRegistered(int id, const char *model, const char *txd, ePedType type,
                        ePedStats stat, AssocGroupId group, uint32 drive, int8 radio1, int8 radio2)
{
	if (!IsCandidateId(id)) return;
	if (s_registered || s_pedCount >= MaxExtendedPeds || RegisteredIndex(id) >= 0 ||
	    !Identifier(model, 20) || !Identifier(txd, 20)) {
		Error("PedConfig: invalid, late or duplicate IDE registration: %d\n", id);
		Reject();
		return;
	}
	PedProfile &p = s_peds[s_pedCount++];
	InitDefaultPedProfile(p, model);
	strcpy(p.txdName, txd);
	p.modelId = id;
	p.pedType = type;
	p.pedStatType = stat;
	p.animGroup = group;
	p.carsCanDrive = drive;
	p.radio1 = radio1;
	p.radio2 = radio2;
	p.registeredFromIde = true;
	if (type == PEDTYPE_COP) p.role = PED_ROLE_COP;
	else if (type == PEDTYPE_EMERGENCY || type == PEDTYPE_FIREMAN) p.role = PED_ROLE_EMERGENCY;
	else if (type >= PEDTYPE_GANG1 && type <= PEDTYPE_GANG9) p.role = PED_ROLE_GANG;
	else if (type == PEDTYPE_SPECIAL) p.role = PED_ROLE_SPECIAL;
}

void RegisterIniModels(void)
{
	if (s_registered || s_rejected) return;
	s_registered = true;
	for (int i = 0; i < s_config.pedCount; ++i) {
		const PedProfile &p = s_config.peds[i];
		if (!Bind(p)) {
			Error("PedConfig: model ownership, stats, role or capacity error: %d (%s)\n", p.modelId, p.modelName);
			Reject();
			return;
		}
	}
}

bool Finish(void)
{
	if (s_rejected || !s_registered || s_finished) return false;
	for (int i = 0; i < s_pedCount; ++i) {
		PedProfile &p = s_peds[i];
		CBaseModelInfo *mi = CModelInfo::GetModelInfo(p.modelId);
		if ((!p.registeredFromIde && !p.registeredFromIni) || !mi || mi->GetModelType() != MITYPE_PED ||
		    !Same(mi->GetModelName(), p.modelName) || mi->GetTxdSlot() < 0 ||
		    !Same(CTxdStore::GetTxdName(mi->GetTxdSlot()), p.txdName))
			return false;
		for (int j = 0; j < i; ++j)
			if (NamesOverlap(p, s_peds[j]) || p.modelId == s_peds[j].modelId)
				return false;
		for (int id = 0; id < MODELINFOSIZE; ++id) {
			CBaseModelInfo *other = CModelInfo::GetModelInfo(id);
			if (other && id != p.modelId && Same(other->GetModelName(), p.modelName)) {
				Error("PedConfig: model name %s is also bound to %d\n", p.modelName, id);
				return false;
			}
		}
		if (!CStreaming::HasPedResources(p.modelId)) {
			Error("PedConfig: disabled %d (%s), missing DFF or TXD %s\n", p.modelId, p.modelName, p.txdName);
			continue;
		}
		if (p.copType >= 0) {
			int &count = s_copPoolCounts[p.copType];
			if (count >= MaxCopExtraModels) return false;
			s_copPools[p.copType][count++] = PoolEntry{p.modelId, p.spawnWeight};
		}
		if (p.gangIndex >= 0) {
			int &count = s_gangPoolCounts[p.gangIndex];
			if (count >= MaxGangExtraModels) return false;
			s_gangPools[p.gangIndex][count++] = PoolEntry{p.modelId, p.spawnWeight};
		}
		p.available = true;
		s_idToProfile[p.modelId - FirstId] = (int16)i;
	}
	if (!ResolveOutfits(s_config, nil)) return false;
	s_finished = true;
	return true;
}

bool ValidateLoadouts(void)
{
	return s_finished && CheckLoadouts(s_config);
}

bool ReloadRuntimeProfiles(void)
{
	if (!s_finished || CReplay::IsPlayingBack() || !ReadConfig(s_pending, true) ||
	    !SameStructure(s_config, s_pending) || !CheckLoadouts(s_pending) || !ResolveOutfits(s_pending, &s_config)) {
		Error("PedConfig: reload rejected; invalid input or structural change. Live profiles retained.\n");
		return false;
	}
	for (int i = 0; i < s_pedCount; ++i) {
		const PedProfile &p = s_peds[i];
		if (p.available != CStreaming::HasPedResources(p.modelId)) {
			Error("PedConfig: resource status changed for %s; restart required\n", p.modelName);
			return false;
		}
	}
	int indices[MaxExtendedPeds];
	for (int i = 0; i < s_pending.pedCount; ++i) {
		indices[i] = RegisteredIndex(s_pending.peds[i].modelId);
		if (indices[i] < 0 || !s_peds[indices[i]].registeredFromIni) {
			Error("PedConfig: missing owner for %s\n", s_pending.peds[i].modelName);
			return false;
		}
	}
	// Commit only non-failing assignments. Existing peds may point at these stats.
	for (int i = 0; i < s_pending.statsCount; ++i) {
		CPedStats &st = s_pending.stats[i];
		st.m_type = (ePedStats)(NUM_PEDSTATS + i);
		*CPedStats::ms_apPedStats[NUM_PEDSTATS + i] = st;
	}
	for (int i = 0; i < s_pending.pedCount; ++i) {
		const PedProfile &q = s_pending.peds[i];
		PedProfile &p = s_peds[indices[i]];
		p.health = q.health;
		p.armour = q.armour;
		p.accuracy = q.accuracy;
		p.weapon = q.weapon;
		p.weaponChance = q.weaponChance;
		p.voiceModel = q.voiceModel;
		p.gender = q.gender;
	}
	s_config = s_pending;
	return true;
}

bool IsLocomotion(AssocGroupId group)
{
	return group == ASSOCGRP_STD || group == ASSOCGRP_PLAYER ||
	       (group >= ASSOCGRP_SHUFFLE && group <= ASSOCGRP_PANICCHUNKY);
}

static bool MatchesPedAnimationSkeleton(RpHAnimHierarchy *hier)
{
	// Shared ped associations copy the MI_COP node array by index, not by bone ID.
	CBaseModelInfo *model = CModelInfo::GetModelInfo(MI_COP);
	RwObject *object = model ? model->GetRwObject() : nil;
	if (!object || RwObjectGetType(object) != rpCLUMP)
		return false;
	RpClump *reference = (RpClump*)object;
	RpAtomic *atomic = GetFirstAtomic(reference);
	RpGeometry *geometry = atomic ? RpAtomicGetGeometry(atomic) : nil;
	RpSkin *skin = geometry ? RpSkinGeometryGetSkin(geometry) : nil;
	RpHAnimHierarchy *layout = skin ? GetAnimHierarchyFromSkinClump(reference) : nil;
	if (!layout || !HIERNODEINFO(layout) || layout->numNodes != hier->numNodes ||
	    int(RpSkinGetNumBones(skin)) != hier->numNodes)
		return false;
	for (int i = 0; i < hier->numNodes; ++i)
		if (HIERNODEID(hier, i) != HIERNODEID(layout, i))
			return false;
	return true;
}

bool ValidateSkin(RpClump *clump)
{
	if (!clump || !RpClumpGetFrame(clump)) return false;
	RpAtomic *atomic = GetFirstAtomic(clump);
	RpGeometry *geometry = atomic ? RpAtomicGetGeometry(atomic) : nil;
	RpSkin *skin = geometry ? RpSkinGeometryGetSkin(geometry) : nil;
	RpHAnimHierarchy *hier = GetAnimHierarchyFromClump(clump);
	if (!skin || !hier || !HIERNODEINFO(hier) || !RpHAnimHierarchyGetMatrixArray(hier) ||
	    !RpSkinGetSkinToBoneMatrices(skin) || !RpSkinGetVertexBoneWeights(skin) || !RpSkinGetVertexBoneIndices(skin))
		return false;
#ifdef LIBRW
	if (!hier->interpolator) return false;
#endif
	const uint32 n = RpSkinGetNumBones(skin);
	const int vertices = RpGeometryGetNumVertices(geometry);
	if (n == 0 || n > 64 || int(n) != hier->numNodes || vertices <= 0) return false;
	CBaseModelInfo *cop = CModelInfo::GetModelInfo(MI_COP);
	if (!cop || !cop->GetRwObject()) {
		Error("PedConfig: MI_COP is not loaded yet, a skinned model cannot be checked against its skeleton\n");
		return false;
	}
	if (!MatchesPedAnimationSkeleton(hier)) {
		Error("PedConfig: skeleton differs from the MI_COP animation skeleton (%u bones)\n", n);
		return false;
	}
	for (int node = PED_MID; node < PED_NODE_MAX; ++node) {
		const int tag = ConvertPedNode2BoneTag(node);
		const int index = RpHAnimIDGetIndex(hier, tag);
		if (index < 0 || index >= int(n) || HIERNODEID(hier, index) != tag) return false;
	}
	int depth = 0;
	for (uint32 i = 1; i < n; ++i) {
		const uint32 flags = HIERNODEINFO(hier)[i].flags;
		if ((flags & rpHANIMPUSHPARENTMATRIX) && ++depth >= 32) return false;
		if (flags & rpHANIMPOPPARENTMATRIX) {
			if (depth < 0 || (depth == 0 && i + 1 != n)) return false;
			--depth;
		}
	}
	const RwMatrixWeights *weights = RpSkinGetVertexBoneWeights(skin);
	const uint8 *indices = (const uint8*)RpSkinGetVertexBoneIndices(skin);
	for (int i = 0; i < vertices; ++i) {
		const RwMatrixWeights &w = weights[i];
		const float values[] = {w.w0, w.w1, w.w2, w.w3};
		float sum = 0;
		for (int k = 0; k < 4; ++k) {
			if (values[k] < 0 || (values[k] > 0 && indices[4 * i + k] >= n)) return false;
			sum += values[k];
		}
		if (!(sum > 0) || !std::isfinite(sum)) return false;
	}
	return true;
}

bool CanReplayPed(int32 id, int32 type, int32 index)
{
	if (index < 0 || index >= CPools::GetPedPool()->GetSize() || id < 0 ||
	    type < 0 || type >= NUM_PEDTYPES || (type == PEDTYPE_PLAYER1) != (id == MI_PLAYER) ||
	    (type != PEDTYPE_PLAYER1 && type < PEDTYPE_CIVMALE))
		return false;
	if (id > MI_LAST_PED) {
		const PedProfile *p = FindProfile(id);
		if (!p) return false;
		if (int(p->pedType) != type &&
		    !(type == PEDTYPE_CIVMALE && p->pedType == PEDTYPE_SPECIAL && p == FindProfileByName("jet_pilot")))
			return false;
	}
	return CStreaming::HasPedResources(id);
}

bool IsExtendedPed(int modelId)
{
	return FindProfile(modelId) != nil;
}

const PedProfile *FindProfile(int modelId)
{
	if (!s_finished || !IsCandidateId(modelId))
		return nil;
	const int16 idx = s_idToProfile[modelId - FirstId];
	if (idx < 0 || idx >= s_pedCount || !s_peds[idx].available)
		return nil;
	return &s_peds[idx];
}

const PedProfile *FindProfileByName(const char *sectionOrModel)
{
	if (!sectionOrModel || !*sectionOrModel)
		return nil;
	for (int i = 0; i < s_pedCount; ++i)
		if (s_peds[i].available &&
		    (Same(s_peds[i].sectionName, sectionOrModel) || Same(s_peds[i].modelName, sectionOrModel)))
			return &s_peds[i];
	return nil;
}

int GetAvailablePedCount(void)
{
	int n = 0;
	for (int i = 0; i < s_pedCount; ++i)
		if (s_peds[i].available)
			n++;
	return n;
}

const PedProfile *GetAvailablePedAt(int index)
{
	int n = 0;
	for (int i = 0; i < s_pedCount; ++i) {
		if (!s_peds[i].available)
			continue;
		if (n == index)
			return &s_peds[i];
		n++;
	}
	return nil;
}

bool CanJoinPedGroup(int32 id)
{
	const PedProfile *p = FindProfile(id);
	return p && p->role == PED_ROLE_CIVILIAN && GroupType(p->pedType);
}

void InjectPedGroups(void)
{
	for (int i = 0; i < s_pedCount; ++i) {
		const PedProfile &p = s_peds[i];
		if (!CanJoinPedGroup(p.modelId))
			continue;
		for (int g = 0; g < MaxPedGroupTargets; ++g) {
			const bool wants = p.injectAllGroups || ((p.groupMask[g >> 3] & (1u << (g & 7))) != 0);
			if (!wants)
				continue;
			PedGroup &grp = CPopulation::ms_pPedGroups[g];
			if (grp.numModels <= 0)
				continue;
			bool exists = false;
			for (int k = 0; k < grp.numModels; ++k)
				if (grp.models[k] == p.modelId) { exists = true; break; }
			if (exists) continue;
			if (grp.numModels >= NUMMODELSPERPEDGROUP) {
				Error("PedConfig: group %d full, skipped %s\n", g, p.modelName);
				continue;
			}
			grp.models[grp.numModels++] = p.modelId;
		}
	}
}

bool IsMaleModel(int32 modelId)
{
	const PedProfile *p = FindProfile(modelId);
	if (p) {
		if (p->gender == PED_GENDER_MALE)   return true;
		if (p->gender == PED_GENDER_FEMALE) return false;
	}
	if (modelId >= 0 && modelId < MODELINFOSIZE) {
		CBaseModelInfo *mi = CModelInfo::GetModelInfo(modelId);
		if (mi && mi->GetModelType() == MITYPE_PED) {
			const ePedType pt = ((CPedModelInfo *)mi)->m_pedType;
			return pt == PEDTYPE_CIVMALE || pt == PEDTYPE_CRIMINAL || pt == PEDTYPE_COP ||
			       (pt >= PEDTYPE_GANG1 && pt <= PEDTYPE_GANG9);
		}
	}
	return false;
}

bool IsFemaleModel(int32 modelId)
{
	const PedProfile *p = FindProfile(modelId);
	if (p) {
		if (p->gender == PED_GENDER_FEMALE) return true;
		if (p->gender == PED_GENDER_MALE)   return false;
	}
	if (modelId >= 0 && modelId < MODELINFOSIZE) {
		CBaseModelInfo *mi = CModelInfo::GetModelInfo(modelId);
		if (mi && mi->GetModelType() == MITYPE_PED) {
			const ePedType pt = ((CPedModelInfo *)mi)->m_pedType;
			return pt == PEDTYPE_CIVFEMALE || pt == PEDTYPE_PROSTITUTE;
		}
	}
	return false;
}

int32 GetVoiceTemplateModel(int32 modelId)
{
	const PedProfile *p = FindProfile(modelId);
	if (!p)
		return -1;
	if (p->voiceModel >= 0)
		return p->voiceModel;
	if (IsFemaleModel(modelId))
		return MI_WFYST;
	if (p->copType == COP_SWAT) return MI_SWAT;
	if (p->copType == COP_FBI)  return MI_FBI;
	if (p->copType == COP_ARMY) return MI_ARMY;
	if (p->pedType == PEDTYPE_COP) return MI_COP;
	if (p->pedType == PEDTYPE_FIREMAN) return MI_FIREMAN;
	if (p->pedType == PEDTYPE_EMERGENCY) return MI_MEDIC;
	return MI_HMYST;
}

namespace {

bool ReadyMesh(int id)
{
	if (id < 0 || id >= MODELINFOSIZE || !CStreaming::HasModelLoaded(id)) return false;
	CBaseModelInfo *mi = CModelInfo::GetModelInfo(id);
	return mi && mi->GetRwObject() && CStreaming::HasTxdSource(mi->GetTxdSlot()) &&
	       CStreaming::HasTxdLoaded(mi->GetTxdSlot()) && CTxdStore::GetSlot(mi->GetTxdSlot())->texDict;
}

bool CanStreamWeaponMesh(int id)
{
	if (id < 0 || id >= MODELINFOSIZE) return false;
	CBaseModelInfo *mi = CModelInfo::GetModelInfo(id);
	if (!mi || !mi->IsSimple()) return false;
	if (CStreaming::HasModelLoaded(id)) return ReadyMesh(id);
	return CStreaming::ms_aInfoForModel[id].GetCdSize() > 0 && CStreaming::HasTxdSource(mi->GetTxdSlot());
}

void AdvanceWeapon(WeaponGrant &grant, bool initial)
{
	CPed *ped = CPools::GetPed(grant.ref);
	if (!ped || ped->GetModelIndex() != grant.modelId || ped->IsPlayer() || ped->CharCreatedBy != RANDOM_CHAR ||
	    ped->bRemoveFromWorld || ped->DyingOrDead() || ped->m_fHealth <= 0.0f) {
		grant = {};
		return;
	}
	auto fail = [&](const char *reason) {
		Error("PedConfig: weapon %d for ped %d (ref %d): %s; keeping native equipment\n",
		      int(grant.weapon), grant.modelId, grant.ref, reason);
		const bool resumePatrol = grant.patrolDeferred;
		grant = {};
		if (resumePatrol && ped->m_nPedType == PEDTYPE_COP)
			static_cast<CCopPed *>(ped)->EquipPatrolWeapon();
	};
	constexpr uint32 maxWaitMs = 5000;
	if (uint32(CTimer::GetTimeInMilliseconds() - grant.startedAt) >= maxWaitMs) {
		fail("streaming timeout");
		return;
	}
	if (!ValidWeaponSlot(grant.weapon)) {
		fail("invalid weapon slot");
		return;
	}
	const CWeaponInfo *wi = CWeaponInfo::GetWeaponInfo(grant.weapon);
	// Both models belong to the same weapon. Validate both before queuing either.
	const int ids[] = {wi->m_nModelId, wi->m_nModel2Id};
	if (!CanStreamWeaponMesh(ids[0]) || (ids[1] != -1 && !CanStreamWeaponMesh(ids[1])) ||
	    (IsExtendedWeaponType(grant.weapon) && !CWeaponInfo::IsExtendedModelAvailable(ids[0]))) {
		fail("invalid or missing weapon mesh/TXD");
		return;
	}
	bool waiting = false;
	for (int id : ids) {
		if (id == -1 || CStreaming::HasModelLoaded(id)) continue;
		if (CStreaming::ms_aInfoForModel[id].m_loadState == STREAMSTATE_NOTLOADED) {
			if (!initial || CStreaming::ms_disableStreaming) {
				fail("streaming unavailable or request dropped");
				return;
			}
			CStreaming::RequestModel(id, STREAMFLAGS_DEPENDENCY);
		}
		waiting = true;
	}
	// A phone call or attachment will restore the saved slot when it finishes.
	if (waiting || ped->m_storedWeapon != WEAPONTYPE_UNIDENTIFIED) {
		s_hasPendingWeapons = true;
		return;
	}

	// GiveWeapon synchronously loads cold extended models. Only enter with all meshes resident.
	const int slot = ped->GiveWeapon(grant.weapon, 25001, true);
	if (slot <= WEAPONSLOT_UNARMED || slot >= TOTAL_WEAPON_SLOTS ||
	    ped->GetWeapon(slot).m_eWeaponType != grant.weapon || ped->GetWeapon(slot).m_nAmmoTotal <= 0) {
		fail("weapon not delivered");
		return;
	}
	ped->m_delayedWeapon = WEAPONTYPE_UNIDENTIFIED;
	ped->m_delayedWeaponAmmo = 0;
	ped->SetCurrentWeapon(slot);
	if (ped->bInVehicle) ped->RemoveWeaponWhenEnteringVehicle();
	for (int i = 0; i < TOTAL_WEAPON_SLOTS; ++i)
		if (i != slot && ped->HasWeaponSlot(i))
			ped->GetWeapon(i).Shutdown();
	grant.state = GrantState::Equipped;
	grant.patrolDeferred = false;
}

// Arms ped with weapon as soon as the weapon's meshes are in memory. modelId is the ped's
// model, by which the grant knows its ped again; label names him in the log.
void StartWeaponGrant(CPed *ped, int32 modelId, eWeaponType weapon, const char *label)
{
	const int32 ref = CPools::GetPedRef(ped);
	if (ref < 0 || (ref >> 8) >= NUMPEDS || CPools::GetPed(ref) != ped) {
		Error("PedConfig: invalid ped handle for %s; keeping native equipment\n", label);
		return;
	}
	WeaponGrant &grant = s_grants[ref >> 8];
	if (grant.state != GrantState::Idle && grant.ref == ref && grant.modelId == modelId) return;
	grant = {ref, modelId, weapon, CTimer::GetTimeInMilliseconds(), GrantState::Waiting, false};
	AdvanceWeapon(grant, true);
}

} // namespace

void ApplyRuntimeProfile(CPed *ped)
{
	if (!ped || ped->IsPlayer() || CReplay::IsPlayingBack()) return;
	const PedProfile *p = FindProfile(ped->GetModelIndex());
	if (!p) return;
	if (p->health > 0) ped->m_fHealth = p->health;
	if (p->armour >= 0) ped->m_fArmour = p->armour;
	if (p->accuracy >= 0) ped->m_wepAccuracy = (uint8)p->accuracy;
	if (ped->CharCreatedBy != RANDOM_CHAR || p->weapon == WEAPONTYPE_UNARMED ||
	    ped->m_randomSeed % 100 >= p->weaponChance)
		return;
	StartWeaponGrant(ped, p->modelId, p->weapon, p->modelName);
}

bool HoldPatrolWeapon(CCopPed *cop)
{
	if (!cop || CReplay::IsPlayingBack() || !IsExtendedPed(cop->GetModelIndex())) return false;
	const int32 ref = CPools::GetPedRef(cop);
	if (ref < 0 || (ref >> 8) >= NUMPEDS) return false;
	WeaponGrant &grant = s_grants[ref >> 8];
	if (grant.state == GrantState::Idle || grant.ref != ref || grant.modelId != cop->GetModelIndex())
		return false;
	if (grant.state == GrantState::Waiting) grant.patrolDeferred = true;
	return true;
}

bool IsExtendedPolice(int modelId)
{
	const PedProfile *p = FindProfile(modelId);
	return p && p->pedType == PEDTYPE_COP;
}

bool IsCopVariant(int32 modelId, eCopType copType)
{
	const PedProfile *p = FindProfile(modelId);
	return p && p->pedType == PEDTYPE_COP && p->copType >= 0 && p->copType == int(copType) &&
	       copType != COP_HELI_SWAT && copType != COP_MIAMIVICE && CStreaming::IsPedReady(modelId);
}

int32 PickCopModel(eCopType copType, int32 stockModel)
{
	const int idx = (int)copType;
	if (idx < 0 || idx > COP_ARMY || copType == COP_HELI_SWAT || s_copPoolCounts[idx] <= 0)
		return stockModel;

	// Stock model gets default baseline weight 10 so vanilla cops still mix naturally
	int totalWeight = 10;
	for (int i = 0; i < s_copPoolCounts[idx]; ++i) {
		const PoolEntry &e = s_copPools[idx][i];
		if (CStreaming::IsPedReady(e.modelId))
			totalWeight += e.weight;
	}
	if (totalWeight <= 10)
		return stockModel;

	int roll = CGeneral::GetRandomNumberInRange(0, totalWeight);
	if (roll < 10)
		return stockModel;
	roll -= 10;
	for (int i = 0; i < s_copPoolCounts[idx]; ++i) {
		const PoolEntry &e = s_copPools[idx][i];
		if (!CStreaming::IsPedReady(e.modelId))
			continue;
		if (roll < e.weight)
			return e.modelId;
		roll -= e.weight;
	}
	return stockModel;
}

void StreamCopModels(eCopType copType, bool request)
{
	const int idx = (int)copType;
	if (idx < 0 || idx > COP_ARMY || copType == COP_HELI_SWAT)
		return;
	for (int i = 0; i < s_copPoolCounts[idx]; ++i) {
		const int32 id = s_copPools[idx][i].modelId;
		if (request)
			CStreaming::RequestModel(id, STREAMFLAGS_DEPENDENCY);
		else if (CStreaming::HasModelLoaded(id) && CStreaming::CanRemoveModel(id)) {
			CStreaming::SetModelIsDeletable(id);
		}
	}
}

int32 PickGangModel(int16 gang, int32 stockModel1, int32 stockModel2, int8 overrideFlag)
{
	if (overrideFlag != -1)
		return stockModel1;
	if (gang < 0 || gang >= NUM_GANGS || s_gangPoolCounts[gang] <= 0)
		return CGeneral::GetRandomTrueFalse() ? stockModel1 : stockModel2;

	int totalWeight = 20; // 10 for stockModel1 + 10 for stockModel2
	for (int i = 0; i < s_gangPoolCounts[gang]; ++i)
		if (CStreaming::IsPedReady(s_gangPools[gang][i].modelId))
			totalWeight += s_gangPools[gang][i].weight;

	int roll = CGeneral::GetRandomNumberInRange(0, totalWeight);
	if (roll < 10) return stockModel1;
	roll -= 10;
	if (roll < 10) return stockModel2;
	roll -= 10;
	for (int i = 0; i < s_gangPoolCounts[gang]; ++i) {
		const PoolEntry &e = s_gangPools[gang][i];
		if (!CStreaming::IsPedReady(e.modelId))
			continue;
		if (roll < e.weight)
			return e.modelId;
		roll -= e.weight;
	}
	return stockModel1;
}

void StreamGangExtraModels(int16 gang, bool request)
{
	if (gang < 0 || gang >= NUM_GANGS)
		return;
	for (int i = 0; i < s_gangPoolCounts[gang]; ++i) {
		const int32 id = s_gangPools[gang][i].modelId;
		if (request)
			CStreaming::RequestModel(id, STREAMFLAGS_DEPENDENCY);
		else if (CStreaming::CanRemoveModel(id)) {
			CStreaming::SetModelIsDeletable(id);
		}
	}
}

int GetAvailableOutfitCount(void)
{
	int n = 0;
	for (int i = 0; i < s_config.outfitCount; ++i)
		if (s_config.outfits[i].available)
			n++;
	return n;
}

const PlayerOutfitProfile *GetAvailableOutfitAt(int index)
{
	int n = 0;
	for (int i = 0; i < s_config.outfitCount; ++i) {
		if (!s_config.outfits[i].available)
			continue;
		if (n == index)
			return &s_config.outfits[i];
		n++;
	}
	return nil;
}

namespace {

const PlayerOutfitProfile *Outfit(const char *name, bool aliases)
{
	if (!name || !*name) return nil;
	for (int i = 0; i < s_config.outfitCount; ++i) {
		const PlayerOutfitProfile &o = s_config.outfits[i];
		if (Same(name, o.modelName) || (aliases && Same(name, o.sectionName))) return &o;
	}
	return nil;
}

const PlayerOutfitProfile *LiveOutfit(void)
{
	if (!s_finished) return nil;
	CBaseModelInfo *mi = CModelInfo::GetModelInfo(MI_PLAYER);
	const PlayerOutfitProfile *o = mi ? Outfit(mi->GetModelName(), false) : nil;
	return o && o->available ? o : nil;
}

} // namespace

bool DoesActiveOutfitActAsCop(void)
{
	const PlayerOutfitProfile *o = LiveOutfit();
	return o && o->actsAsCopUniform;
}

bool IsOutfitFireProof(const CPed *ped)
{
	if (!ped || !ped->IsPlayer())
		return false;
	const PlayerOutfitProfile *o = LiveOutfit();
	return o && o->fireProof;
}

namespace {

bool MatchesPlayer(const CPlayerModelSource &source)
{
	if (!CStreaming::IsPedReady(MI_PLAYER)) return false;
	const CStreamingInfo &info = CStreaming::ms_aInfoForModel[MI_PLAYER];
	CBaseModelInfo *mi = CModelInfo::GetModelInfo(MI_PLAYER);
	return Same(mi->GetModelName(), source.name) && info.m_position == source.pos &&
	       info.m_size == source.size && mi->GetTxdSlot() == source.txd;
}

bool TryLoadPlayer(const char *name)
{
	CPlayerModelSource source;
	if (!CStreaming::ResolvePlayerModel(name, GetOutfitTxdOverride(name), source)) return false;
	CStreaming::RequestSpecialModel(MI_PLAYER, source.name, STREAMFLAGS_DONT_REMOVE | STREAMFLAGS_DEPENDENCY);
	CStreaming::LoadAllRequestedModels(false);
	return MatchesPlayer(source);
}

bool SafeOnFoot(CPlayerPed *player)
{
	if (!s_finished || !player || CTimer::GetIsPaused() || CReplay::IsPlayingBack() ||
	    CWorld::bProcessCutsceneOnly || CCutsceneMgr::IsRunning() || CCutsceneMgr::IsCutsceneProcessing() ||
	    CTheScripts::IsPlayerOnAMission() || TheCamera.WhoIsInControlOfTheCamera != CAMCONTROL_GAME ||
	    (CPad::GetPad(0)->DisablePlayerControls & ~PLAYERCONTROL_DEBUGMENU) != PLAYERCONTROL_ENABLED)
		return false;
	CPlayerInfo &info = CWorld::Players[CWorld::PlayerInFocus];
	return info.m_WBState == WBSTATE_PLAYING && !info.IsPlayerInRemoteMode() &&
	       player->GetModelIndex() == MI_PLAYER && player->m_rwObject && RwObjectGetType(player->m_rwObject) == rpCLUMP &&
	       player->IsPedInControl() && player->GetPedState() == PED_IDLE && player->bIsStanding &&
	       !player->bInVehicle && !player->m_pVehicleAnim && !player->m_attachedTo && !player->bIsDucking &&
	       !player->bIsShooting && !player->bIsAimingGun && !player->m_pFire && !player->bIsDrowning &&
	       player->m_objective == OBJECTIVE_NONE && player->m_nWaitState == WAITSTATE_FALSE;
}

} // namespace

const char *GetOutfitTxdOverride(const char *modelName)
{
	const PlayerOutfitProfile *o = Outfit(modelName, false);
	return (o && *o->txdOverride) ? o->txdOverride : nil;
}

bool ShouldSuppressBmpSkin(const char *modelName)
{
	const PlayerOutfitProfile *o = Outfit(modelName, false);
	return o && o->available && o->suppressBmpSkin;
}

int32 GetActivePlayerVoiceOverride(void)
{
	const PlayerOutfitProfile *o = LiveOutfit();
	return o ? o->voiceModel : -1;
}

AssocGroupId GetPlayerMoveGroup(AssocGroupId group, AnimationId move)
{
	// The stock NPC gait sets contain WALK through IDLE, but no STARTWALK.
	if (move == ANIM_STD_STARTWALK && group >= ASSOCGRP_SHUFFLE && group <= ASSOCGRP_PANICCHUNKY)
		return ASSOCGRP_PLAYER;
	return group;
}

AssocGroupId GetPlayerLocomotion(AssocGroupId fallback)
{
	const PlayerOutfitProfile *o = LiveOutfit();
	if (!o || !IsLocomotion(o->animGroup) || o->animGroup == fallback) return fallback;
	const AnimationId moves[] = {ANIM_STD_WALK, ANIM_STD_RUN, ANIM_STD_RUNFAST, ANIM_STD_IDLE, ANIM_STD_STARTWALK};
	for (AnimationId id : moves) {
		CAnimBlendAssociation *assoc = CAnimManager::GetAnimAssociation(GetPlayerMoveGroup(o->animGroup, id), id);
		if (!assoc || !assoc->hierarchy) return fallback;
	}
	return o->animGroup;
}

bool LoadSavedPlayerModel(const char *name)
{
	if (Identifier(name, 20) && !Same(name, "player")) {
		if (TryLoadPlayer(name)) return true;
		Error("PedConfig: cannot load saved model %.19s, trying player\n", name);
	} else if (!Identifier(name, 20)) {
		Error("PedConfig: invalid saved model name, trying player\n");
	}
	if (TryLoadPlayer("player")) return true;
	Error("PedConfig: default player DFF, skin or TXD failed to load\n");
	return false;
}

bool ApplyPlayerOutfit(const char *sectionOrModel)
{
	CPlayerPed *player = FindPlayerPed();
	if (!SafeOnFoot(player)) {
		NotifyHud("Change outfit while standing safely in free roam");
		return false;
	}
	const PlayerOutfitProfile *o = Outfit(sectionOrModel, true);
	const char *name = o ? o->modelName : sectionOrModel;
	CPlayerModelSource source;
	if ((o && !o->available) || !CStreaming::ResolvePlayerModel(name, GetOutfitTxdOverride(name), source)) {
		Error("PedConfig: missing or invalid outfit %.19s\n", name ? name : "(null)");
		NotifyHud("Outfit DFF or TXD unavailable");
		return false;
	}
	if (!MatchesPlayer(source)) {
		CPedModelInfo staged;
		staged.m_clump = nil;
		RwObject *instance = CStreaming::StagePlayerModel(source, staged) ? staged.CreateInstance() : nil;
		if (!instance || !ValidateSkin((RpClump*)instance) || !GetAnimHierarchyFromSkinClump((RpClump*)instance) ||
		    !SafeOnFoot(player) || CModelInfo::GetModelInfo(MI_PLAYER)->GetNumRefs() != 1) {
			if (instance) {
				RpClumpForAllAtomics((RpClump*)instance, AtomicRemoveAnimFromSkinCB, nil);
				RpClumpDestroy((RpClump*)instance);
			}
			staged.DeleteRwObject();
			Error("PedConfig: failed to prepare %s; retained live player\n", source.name);
			NotifyHud("Change refused or invalid skin; previous outfit kept");
			return false;
		}
#ifdef MODERN_TPS_COMBAT
		ReleaseTpsAim(player);
#endif
		CWorld::Remove(player);
		player->DeleteRwObject();
		CStreaming::InstallPlayerModel(source, staged, instance);
		player->Dress(instance);
		// Replay stores MI_PLAYER, not the model source that was bound to it.
		CReplay::EmptyReplayBuffer();
		const eWeaponType held = player->GetWeapon()->m_eWeaponType;
		if (!player->m_pWeaponModel && held != WEAPONTYPE_UNARMED && IsValidWeaponType(held)) {
			const CWeaponInfo *wi = CWeaponInfo::GetWeaponInfo(held);
			if (ReadyMesh(wi->m_nModelId) && (wi->m_nModel2Id == -1 || ReadyMesh(wi->m_nModel2Id)))
				player->AddWeaponModel(wi->m_nModelId);
		}
	}
	char msg[96];
	snprintf(msg, sizeof(msg), "Outfit: %s", o ? o->displayName : source.name);
	NotifyHud(msg);
	return true;
}

bool ApplyPlayerOutfitByIndex(int availableIndex)
{
	const PlayerOutfitProfile *o = GetAvailableOutfitAt(availableIndex);
	if (!o) {
		NotifyHud("No such outfit");
		return false;
	}
	return ApplyPlayerOutfit(o->sectionName);
}

bool CyclePlayerOutfit(int delta)
{
	const int n = GetAvailableOutfitCount();
	if (n <= 0) {
		NotifyHud("No available outfits");
		return false;
	}
	s_selectedOutfitIdx = (s_selectedOutfitIdx + n + delta % n) % n;
	const PlayerOutfitProfile *o = GetAvailableOutfitAt(s_selectedOutfitIdx);
	if (!o)
		return false;
	char msg[96];
	snprintf(msg, sizeof(msg), "Outfit [%d/%d]: %s", s_selectedOutfitIdx + 1, n, o->displayName);
	NotifyHud(msg);
	return true;
}

bool ResetPlayerToDefaultOutfit(void)
{
	return ApplyPlayerOutfit("player");
}

namespace {

CPed *EventOwner(EventSlot &slot)
{
	if (slot.ref < 0) return nil;
	CPed *ped = CPools::GetPed(slot.ref);
	if (!ped || ped->GetModelIndex() != slot.modelId || ped->CharCreatedBy != RANDOM_CHAR) {
		slot = EventSlot{};
		return nil;
	}
	return ped;
}

bool LiveFollower(CPed *ped)
{
	return ped && ped->m_leader && ped->CharCreatedBy == RANDOM_CHAR &&
		ped->m_nPedType != PEDTYPE_PROSTITUTE && !ped->bRemoveFromWorld &&
		!ped->DyingOrDead() && ped->m_fHealth > 0.f && ped->m_leader == FindPlayerPed();
}

void InitGuard(BodyguardState &g, CPed *ped)
{
	uint32 used = 0;
	static_assert(ARRAY_SIZE(s_events) <= 32, "guard rank mask");
	for (EventSlot &slot : s_events)
		if (slot.guard.rank >= 0 && LiveFollower(EventOwner(slot)))
			used |= 1u << slot.guard.rank;
	g.rank = 0;
	while (used & (1u << g.rank)) ++g.rank;
	g.healthCap = g.lastHealth = ped->m_fHealth;
	g.lastArmour = ped->m_fArmour;
	g.sampledAt = CTimer::GetTimeInMilliseconds();
	g.scannedAt = g.sampledAt - 250u;
}

void TickGuardHealth(BodyguardState &g, CPed *ped)
{
	const uint32 now = CTimer::GetTimeInMilliseconds(), dt = CTimer::GetGameFrameMs();
	if (!dt || g.sampledAt == now) return;
	g.sampledAt = now;
	const bool fighting = ped->m_nPedState == PED_ATTACK || ped->m_nPedState == PED_FIGHT ||
		ped->bIsShooting || ped->bDuckAndCover || ped->m_nPedState == PED_ON_FIRE ||
		((ped->m_objective == OBJECTIVE_KILL_CHAR_ON_FOOT || ped->m_objective == OBJECTIVE_KILL_CHAR_ANY_MEANS) &&
		 ped->m_pedInObjective && !ped->m_pedInObjective->DyingOrDead());
	if (fighting || g.wasFighting || ped->m_fHealth < g.lastHealth || ped->m_fArmour < g.lastArmour) {
		g.quietMs = 0;
	} else {
		const uint32 elapsed = g.quietMs + dt;
		g.quietMs = Min(elapsed, 9000u);
		if (elapsed > 9000u && ped->m_fHealth < g.healthCap)
			ped->m_fHealth = Min(g.healthCap, ped->m_fHealth + 0.006f * (elapsed - 9000u));
	}
	g.wasFighting = fighting;
	g.lastHealth = ped->m_fHealth;
	g.lastArmour = ped->m_fArmour;
}

} // namespace

BodyguardState *GetBodyguard(CPed *ped)
{
	if (!s_finished || CReplay::IsPlayingBack() || !LiveFollower(ped)) return nil;
	const int32 ref = CPools::GetPedRef(ped);
	for (EventSlot &slot : s_events)
		if (slot.ref == ref && slot.guard.rank >= 0 && EventOwner(slot) == ped)
			return &slot.guard;
	return nil;
}

void AlertBodyguards(CPed *victim, CPed *attacker)
{
	if (!s_finished || !victim || !attacker || CReplay::IsPlayingBack() ||
	    (victim != FindPlayerPed() && !GetBodyguard(victim))) return;
	if (attacker->IsPlayer() || attacker->m_leader == FindPlayerPed() ||
	    attacker->CharCreatedBy == MISSION_CHAR || attacker->DyingOrDead()) return;
	for (EventSlot &slot : s_events) {
		if (slot.guard.rank < 0) continue;
		CPed *ped = EventOwner(slot);
		if (!LiveFollower(ped) || (victim->GetPosition() - ped->GetPosition()).MagnitudeSqr() > sq(30.f)) continue;
		slot.guard.attacker = CPools::GetPedRef(attacker);
		slot.guard.attackedAt = CTimer::GetTimeInMilliseconds();
	}
}

bool GuardDoorReserved(CPed *self, CVehicle *vehicle, uint16 door)
{
	const int32 ref = CPools::GetVehicleRef(vehicle);
	for (EventSlot &slot : s_events) {
		const BodyguardState &g = slot.guard;
		if (g.rank < 0 || g.vehicle != ref || g.door != door) continue;
		CPed *other = EventOwner(slot);
		if (other != self && LiveFollower(other) && other->IsPedInControl() && !other->bInVehicle &&
		    other->m_objective == OBJECTIVE_ENTER_CAR_AS_PASSENGER && other->m_carInObjective == vehicle &&
		    CTimer::GetTimeInMilliseconds() - g.seatSince < GuardSeatMs)
			return true;
	}
	return false;
}

void ResetEventPeds(void)
{
	for (EventSlot &slot : s_events) slot = EventSlot{};
	for (WeaponGrant &grant : s_grants) grant = {};
	s_hasPendingWeapons = false;
}

void ForgetEventPed(CPed *ped)
{
	if (!s_finished || !ped || CReplay::IsPlayingBack()) return;
	const int32 ref = CPools::GetPedRef(ped);
	if (ref < 0) return;
	if ((ref >> 8) < NUMPEDS && s_grants[ref >> 8].ref == ref)
		s_grants[ref >> 8] = {};
	for (EventSlot &slot : s_events) {
		if (slot.ref == ref) slot = EventSlot{};
		else if (slot.guard.attacker == ref) slot.guard.attacker = -1;
	}
}

bool IsEventMercenary(CPed *ped)
{
	if (!ped || CReplay::IsPlayingBack() || ped->CharCreatedBy != RANDOM_CHAR) return false;
	const PedProfile *p = FindProfile(ped->GetModelIndex());
	if (!p || p->role != PED_ROLE_MERCENARY) return false;
	for (EventSlot &slot : s_events)
		if (EventOwner(slot) == ped) return true;
	return false;
}

void ClearEventPeds(void)
{
	if (!s_finished || CReplay::IsPlayingBack() || CWorld::bProcessCutsceneOnly) {
		NotifyHud("Event cleanup unavailable");
		return;
	}
	for (EventSlot &slot : s_events) {
		CPed *ped = EventOwner(slot);
		if (ped && !ped->bRemoveFromWorld) ped->FlagToDestroyWhenNextProcessed();
	}
	NotifyHud("Event cleanup requested");
}

void Process(void)
{
	if (!s_finished || CReplay::IsPlayingBack() || CWorld::bProcessCutsceneOnly) return;
	if (s_hasPendingWeapons) {
		s_hasPendingWeapons = false;
		for (WeaponGrant &grant : s_grants)
			if (grant.state == GrantState::Waiting) AdvanceWeapon(grant, false);
	}
	for (EventSlot &slot : s_events) {
		CPed *ped = EventOwner(slot);
		if (!ped || slot.guard.rank < 0) continue;
		if (!LiveFollower(ped)) {
			slot.guard = BodyguardState{};
			continue;
		}
		if (!CCutsceneMgr::IsCutsceneProcessing() && !CCutsceneMgr::IsRunning() && !ped->m_leader->DyingOrDead())
			TickGuardHealth(slot.guard, ped);
	}
#ifdef GTA_PC
	if (!s_config.outfitKeys) return;
	CPad *pad = CPad::GetPad(0);
	if (!(pad->GetLeftCtrl() || pad->GetRightCtrl()) || !CUiFocus::HotkeyJustDown('O')) return;
	const int n = GetAvailableOutfitCount();
	if (n < 2) {
		NotifyHud("No other outfits available");
		return;
	}
	const PlayerOutfitProfile *live = LiveOutfit();
	const int delta = pad->GetShift() ? -1 : 1;
	int current = delta > 0 ? -1 : 0;
	for (int i = 0; i < n; ++i)
		if (GetAvailableOutfitAt(i) == live) { current = i; break; }
	const int next = (current + n + delta) % n;
	if (ApplyPlayerOutfitByIndex(next)) s_selectedOutfitIdx = next;
#endif
}

// The game's own ped models that can come as a bodyguard: civilians, criminals and gang
// members. Cops, medics and firemen are made in ways of their own, and a special character's
// slot holds whatever the script loaded into it last.
static bool IsStockGuardModel(int32 modelId)
{
	if (modelId < 0 || modelId >= MODELINFOSIZE || IsCandidateId(modelId) ||
	    (modelId >= MI_SPECIAL01 && modelId <= MI_SPECIAL21) || !CStreaming::HasPedResources(modelId))
		return false;
	const ePedType type = static_cast<CPedModelInfo *>(CModelInfo::GetModelInfo(modelId))->m_pedType;
	return type == PEDTYPE_CIVMALE || type == PEDTYPE_CIVFEMALE || type == PEDTYPE_CRIMINAL ||
		(type >= PEDTYPE_GANG1 && type <= PEDTYPE_GANG9);
}

CPed *SpawnPedModel(int32 modelId, const CVector &pos, bool hostile, bool bodyguard, eWeaponType stockWeapon)
{
	const PedProfile *p = FindProfile(modelId);
	// A model of the game itself has no profile. It comes as a bodyguard and as nothing else;
	// what a profile would say of it is what holds for a civilian.
	const bool stock = !p && bodyguard && IsStockGuardModel(modelId);
	// He is a PEDTYPE_SPECIAL ped like the bodyguards of data/ped_models.ini, whatever the type
	// of his model. As a criminal or a gang member the cop on the beat would go for him
	// (CCopPed::CopAI), he could not hurt those of his own gang (SameGunTeam in Weapon.cpp), and
	// a member of the Vercetti gang lies down when the player hits him (CPed::ReactToAttack).
	const ePedType pedType = p ? p->pedType : PEDTYPE_SPECIAL;
	const ePedRole role = p ? p->role : PED_ROLE_CIVILIAN;
	const int32 copType = p ? p->copType : -1;
	CPlayerPed *player = FindPlayerPed();
	if ((!p && !stock) || !player || player->DyingOrDead() || CReplay::IsPlayingBack() || CTimer::GetIsPaused() ||
	    CWorld::bProcessCutsceneOnly || CCutsceneMgr::IsCutsceneProcessing() || CCutsceneMgr::IsRunning() ||
	    (hostile && bodyguard) || (bodyguard && pedType == PEDTYPE_PROSTITUTE) ||
	    ((hostile || bodyguard) && (role == PED_ROLE_COP || role == PED_ROLE_EMERGENCY)) ||
	    (role == PED_ROLE_COP && copType < 0) || CPools::GetPedPool()->GetNoOfFreeSpaces() <= 4) {
		Error("PedConfig: unsafe or unsupported event spawn %d\n", modelId);
		return nil;
	}
	EventSlot *freeSlot = nil;
	for (EventSlot &slot : s_events)
		if (!EventOwner(slot)) { freeSlot = &slot; break; }
	if (!freeSlot || !CPedPlacement::IsPositionClearForPed(pos)) {
		Error("PedConfig: event slots full or position blocked for %d\n", modelId);
		return nil;
	}
	const bool cold = CStreaming::ms_aInfoForModel[modelId].m_loadState == STREAMSTATE_NOTLOADED;
	if (!CStreaming::IsPedReady(modelId)) {
		CStreaming::RequestModel(modelId, STREAMFLAGS_DEPENDENCY);
		CStreaming::LoadAllRequestedModels(false);
	}
	if (!CStreaming::IsPedReady(modelId)) {
		Error("PedConfig: event ped %d did not load\n", modelId);
		return nil;
	}
	CPed *ped;
	if (role == PED_ROLE_COP)
		ped = new CCopPed((eCopType)copType, 0, modelId);
	else if (role == PED_ROLE_EMERGENCY)
		ped = new CEmergencyPed(pedType, modelId);
	else
		ped = new CCivilianPed(pedType, modelId);
	if (cold && CStreaming::CanRemoveModel(modelId))
		CStreaming::SetModelIsDeletable(modelId);
	if (!ped) {
		Error("PedConfig: cannot allocate event ped %d\n", modelId);
		return nil;
	}
	ped->CharCreatedBy = RANDOM_CHAR;
	ped->SetPosition(pos);
	ped->SetOrientation(0.0f, 0.0f, 0.0f);
	CWorld::Add(ped);
	*freeSlot = EventSlot{CPools::GetPedRef(ped), modelId, {}};
	ApplyRuntimeProfile(ped);
	// No profile arms a model of the game itself. Without a firearm a bodyguard does not fight.
	if (stock && stockWeapon != WEAPONTYPE_UNARMED)
		StartWeaponGrant(ped, modelId, stockWeapon, "a bodyguard of the game's own models");
	if (hostile) {
		ped->bDontFight = false;
		ped->SetObjective(OBJECTIVE_KILL_CHAR_ON_FOOT, player);
	} else if (bodyguard) {
		ped->bDontFight = false;
		ped->bRespondsToThreats = true;
		ped->SetLeader(player);
		InitGuard(freeSlot->guard, ped);
		ped->SetObjective(OBJECTIVE_FOLLOW_CHAR_IN_FORMATION, player);
	} else {
		ped->SetIdle();
	}
	return ped;
}

CPed *SpawnPedModel(const char *name, const CVector &pos, bool hostile, bool bodyguard)
{
	const PedProfile *p = FindProfileByName(name);
	if (!p) {
		Error("PedConfig: unknown or unavailable event profile %.19s\n", name ? name : "(null)");
		return nil;
	}
	return SpawnPedModel(p->modelId, pos, hostile, bodyguard);
}

#ifdef DEBUGMENU
namespace {

void SelectExtendedPed(int delta)
{
	const int n = GetAvailablePedCount();
	if (n <= 0) {
		s_selectedPedIdx = 0;
		NotifyHud("No extended peds registered in data\\ped_models.ini");
		return;
	}
	s_selectedPedIdx = (s_selectedPedIdx + n + delta) % n;
	const PedProfile *p = GetAvailablePedAt(s_selectedPedIdx);
	if (!p)
		return;
	char msg[96];
	snprintf(msg, sizeof(msg), "Ped [%d/%d]: %s (%d)", s_selectedPedIdx + 1, n, p->modelName, p->modelId);
	NotifyHud(msg);
}

void SpawnSelectedExtendedPed(bool hostile, bool bodyguard)
{
	CPlayerPed *player = FindPlayerPed();
	const PedProfile *p = GetAvailablePedAt(s_selectedPedIdx);
	if (!player || !p || CReplay::IsPlayingBack()) {
		NotifyHud("Extended ped spawn unavailable");
		return;
	}
	CVector pos = player->GetPosition() + player->GetForward() * 3.5f;
	if (!CPedPlacement::FindZCoorForPed(&pos)) {
		NotifyHud("No ground for event ped");
		return;
	}

	if (SpawnPedModel(p->modelId, pos, hostile, bodyguard)) {
		char msg[96];
		snprintf(msg, sizeof(msg), "Spawned %s (%d)%s", p->modelName, p->modelId,
		         hostile ? " [HOSTILE]" : (bodyguard ? " [ALLY]" : ""));
		NotifyHud(msg);
	} else {
		NotifyHud("Failed to spawn extended ped");
	}
}

// A member of the Vercetti gang as a bodyguard: the game's own two models, in turn.
void SpawnVercettiGuard(eWeaponType weapon)
{
	static int turn;
	CPlayerPed *player = FindPlayerPed();
	if (!player || CReplay::IsPlayingBack()) {
		NotifyHud("Bodyguard spawn unavailable");
		return;
	}
	CVector pos = player->GetPosition() + player->GetForward() * 3.5f;
	if (!CPedPlacement::FindZCoorForPed(&pos)) {
		NotifyHud("No ground for event ped");
		return;
	}
	const int32 model = (turn++ & 1) ? MI_PGB : MI_PGA;
	NotifyHud(SpawnPedModel(model, pos, false, true, weapon) ?
		"Spawned Vercetti gang member [ALLY]" : "Failed to spawn Vercetti gang member");
}

void ReloadPedIniCmd(void)
{
	if (ReloadRuntimeProfiles())
		NotifyHud("ped_models.ini runtime profiles & outfits reloaded");
	else
		NotifyHud("Reload rejected; old settings kept. Check log.");
}

} // namespace

void RegisterDebugMenu(void)
{
	DebugMenuAddCmd("Peds & Outfits", "Outfit: Prev", []() { CyclePlayerOutfit(-1); });
	DebugMenuAddCmd("Peds & Outfits", "Outfit: Next", []() { CyclePlayerOutfit(1); });
	DebugMenuAddCmd("Peds & Outfits", "Outfit: Apply Selected", []() { ApplyPlayerOutfitByIndex(s_selectedOutfitIdx); });
	DebugMenuAddCmd("Peds & Outfits", "Outfit: Reset to Default (player)", []() { ResetPlayerToDefaultOutfit(); });

	DebugMenuAddCmd("Peds & Outfits", "Extended Ped: Prev", []() { SelectExtendedPed(-1); });
	DebugMenuAddCmd("Peds & Outfits", "Extended Ped: Next", []() { SelectExtendedPed(1); });
	DebugMenuAddCmd("Peds & Outfits", "Extended Ped: Spawn Neutral", []() { SpawnSelectedExtendedPed(false, false); });
	DebugMenuAddCmd("Peds & Outfits", "Extended Ped: Spawn Hostile", []() { SpawnSelectedExtendedPed(true, false); });
	DebugMenuAddCmd("Peds & Outfits", "Extended Ped: Spawn Bodyguard", []() { SpawnSelectedExtendedPed(false, true); });
	DebugMenuAddCmd("Peds & Outfits", "Vercetti Gang: Spawn Bodyguard (Uzi)", []() { SpawnVercettiGuard(WEAPONTYPE_UZI); });
	DebugMenuAddCmd("Peds & Outfits", "Vercetti Gang: Spawn Bodyguard (Shotgun)", []() { SpawnVercettiGuard(WEAPONTYPE_SHOTGUN); });
	DebugMenuAddCmd("Peds & Outfits", "Extended Ped: Clear Events", ClearEventPeds);
	DebugMenuAddCmd("Peds & Outfits", "Reload ped_models.ini (Runtime)", ReloadPedIniCmd);
}
#endif

} // namespace PedConfig

#include "common.h"

#include "main.h"
#include "FileMgr.h"
#include "WeaponInfo.h"
#include "AnimManager.h"
#include "AnimBlendAssociation.h"
#include "Weapon.h"
#include "ModelInfo.h"
#include "ModelIndices.h"
#include "Streaming.h"

uint16 CWeaponInfo::ms_aReloadSampleTime[WEAPONTYPE_NUM_VALID] =
{
	0,			// UNARMED
	0,
	0,
	0,
	0,
	0,
	0,
	0,
	0,
	0,
	0,
	0,
	0,			// GRENADE
	0,			// DETONATEGRENADE
	0,			// TEARGAS
	0,			// MOLOTOV
	0,			// ROCKET
	250,		// COLT45
	250,		// PYTHON
	150,		// SHOTGUN
	650,		// SPAS12 SHOTGUN
	650,		// STUBBY SHOTGUN
	400,		// TEC9
	400,		// UZIhec
	400,		// SILENCED_INGRAM
	400,		// MP5
	300,		// M16
	300,		// AK47
	423,		// SNIPERRIFLE
	423,		// LASERSCOPE
	400,		// ROCKETLAUNCHER
	0,			// FLAMETHROWER
	0,			// M60
	0,			// MINIGUN
	0,			// DETONATOR
	0,			// HELICANNON
	0,			// CAMERA
	300,		// M249
	300			// M16A1
};

// Yeah...
int32 CWeaponInfo::ms_aMaxAmmoForWeapon[WEAPONTYPE_NUM_VALID] =
{
	-1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
	-1, -1, -1, -1, -1, -1, -1, -1, -1,
	-1, -1
};

CWeaponInfo aWeaponInfo[WEAPONTYPE_NUM_VALID];
char CWeaponInfo::ms_aWeaponNames[WEAPONTYPE_NUM_VALID][32] =
{
	"Unarmed",
	"BrassKnuckle",
	"ScrewDriver",
	"GolfClub",
	"NightStick",
	"Knife",
	"BaseballBat",
	"Hammer",
	"Cleaver",
	"Machete",
	"Katana",
	"Chainsaw",
	"Grenade",
	"DetonateGrenade",
	"TearGas",
	"Molotov",
	"Rocket",
	"Colt45",
	"Python",
	"Shotgun",
	"Spas12Shotgun",
	"StubbyShotgun",
	"Tec9",
	"Uzi",
	"SilencedIngram",
	"Mp5",
	"m4",
	"Ruger",
	"SniperRifle",
	"LaserScope",
	"RocketLauncher",
	"FlameThrower",
	"M60",
	"Minigun",
	"Detonator",
	"HeliCannon",
	"Camera",
	"M249",
	"M16A1",
};

CWeaponInfo*
CWeaponInfo::GetWeaponInfo(eWeaponType weaponType)
{
	// Some legacy callers query pseudo-weapons rather than inventory entries.
	return &aWeaponInfo[IsValidWeaponType(weaponType) ? WeaponTypeToIndex(weaponType) : WEAPONTYPE_UNARMED];
}

uint16
CWeaponInfo::GetReloadSampleTime(eWeaponType weapon)
{
	return IsValidWeaponType(weapon) ? ms_aReloadSampleTime[WeaponTypeToIndex(weapon)] : 0;
}

int32
CWeaponInfo::GetMaxAmmo(eWeaponType weapon)
{
	return IsValidWeaponType(weapon) ? ms_aMaxAmmoForWeapon[WeaponTypeToIndex(weapon)] : -1;
}

bool
CWeaponInfo::IsExtendedModelAvailable(int32 model)
{
	if (!IsExtendedWeaponModel(model))
		return false;

	CBaseModelInfo *info = CModelInfo::GetModelInfo(model);
	if (!info || info->GetModelType() != MITYPE_WEAPON || info->GetTxdSlot() < 0)
		return false;

	int32 txd = info->GetTxdSlot();
	return (CStreaming::HasModelLoaded(model) || CStreaming::ms_aInfoForModel[model].GetCdSize() != 0) &&
		(CStreaming::HasTxdLoaded(txd) || CStreaming::ms_aInfoForModel[STREAM_OFFSET_TXD + txd].GetCdSize() != 0);
}

void
CWeaponInfo::Initialise(void)
{
	debug("Initialising CWeaponInfo...\n");
	for (int i = 0; i < WEAPONTYPE_NUM_VALID; i++) {
		aWeaponInfo[i].m_eWeaponFire = WEAPON_FIRE_INSTANT_HIT;
		aWeaponInfo[i].m_fRange = 0.0f;
		aWeaponInfo[i].m_nFiringRate = 0;
		aWeaponInfo[i].m_nReload = 0;
		aWeaponInfo[i].m_nAmountofAmmunition = 0;
		aWeaponInfo[i].m_nDamage = 0;
		aWeaponInfo[i].m_fSpeed = 0.0f;
		aWeaponInfo[i].m_fRadius = 0.0f;
		aWeaponInfo[i].m_fLifespan = 0.0f;
		aWeaponInfo[i].m_fSpread = 0.0f;
		aWeaponInfo[i].m_vecFireOffset = CVector(0.0f, 0.0f, 0.0f);
		aWeaponInfo[i].m_AnimToPlay = ASSOCGRP_UNARMED;
		aWeaponInfo[i].m_fAnimLoopStart = 0.0f;
		aWeaponInfo[i].m_fAnimLoopEnd = 0.0f;
		aWeaponInfo[i].m_fAnimFrameFire = 0.0f;
		aWeaponInfo[i].m_fAnim2LoopStart = 0.0f;
		aWeaponInfo[i].m_fAnim2LoopEnd = 0.0f;
		aWeaponInfo[i].m_fAnim2FrameFire = 0.0f;
		aWeaponInfo[i].m_fAnimBreakout = 0.0f;
		aWeaponInfo[i].m_Flags = WEAPONFLAG_USE_GRAVITY | WEAPONFLAG_SLOWS_DOWN | WEAPONFLAG_RAND_SPEED | WEAPONFLAG_EXPANDS | WEAPONFLAG_EXPLODES;
		aWeaponInfo[i].m_nWeaponSlot = WEAPONSLOT_UNARMED;
	}
	debug("Loading weapon data...\n");
	LoadWeaponData();
	debug("CWeaponInfo ready\n");
}

void
CWeaponInfo::LoadWeaponData(void)
{
	// Start with usable data even when the installation has a stock weapon.dat.
	const eWeaponType extendedWeapons[] = {WEAPONTYPE_M249, WEAPONTYPE_M16A1};
	for (eWeaponType weapon : extendedWeapons) {
		const bool isM249 = weapon == WEAPONTYPE_M249;
		CWeaponInfo &info = *GetWeaponInfo(weapon);
		info = CWeaponInfo{};
		info.m_eWeaponFire = WEAPON_FIRE_INSTANT_HIT;
		info.m_fRange = isM249 ? 90.0f : 85.0f;
		info.m_nFiringRate = isM249 ? 72 : 120;
		info.m_nReload = isM249 ? 2400 : 1600;
		info.m_nAmountofAmmunition = isM249 ? 150 : 20;
		info.m_nDamage = isM249 ? 48 : 22;
		info.m_fSpeed = info.m_fRadius = info.m_fLifespan = info.m_fSpread = -1.0f;
		// Measured in the supplied models' grip-local coordinates, just ahead of the muzzle.
		info.m_vecFireOffset = isM249 ? CVector(0.76f, -0.02f, 0.168f) : CVector(0.87f, -0.028f, 0.154f);
		info.m_AnimToPlay = ASSOCGRP_RIFLE;
		info.m_fAnimLoopStart = info.m_fAnim2LoopStart = 11.0f / 30.0f;
		info.m_fAnimLoopEnd = info.m_fAnim2LoopEnd = (isM249 ? 13.4f : 15.0f) / 30.0f;
		info.m_fAnimFrameFire = info.m_fAnim2FrameFire = (isM249 ? 12.0f : 12.5f) / 30.0f;
		info.m_fAnimBreakout = 99.0f / 30.0f;
		info.m_nModelId = isM249 ? MI_M249 : MI_M16A1;
		info.m_nModel2Id = -1;
		info.m_Flags = WEAPONFLAG_CANAIM | WEAPONFLAG_RELOAD | WEAPONFLAG_CROUCHFIRE;
		info.m_nWeaponSlot = isM249 ? WEAPONSLOT_HEAVY : WEAPONSLOT_RIFLE;

		CBaseModelInfo *model = CModelInfo::GetModelInfo(info.m_nModelId);
		if (model && model->GetModelType() == MITYPE_WEAPON)
			static_cast<CWeaponModelInfo *>(model)->SetWeaponInfo(weapon);
	}

	float spread, speed, lifeSpan, radius;
	float range, fireOffsetX, fireOffsetY, fireOffsetZ;
	float anim2LoopStart, anim2LoopEnd, delayBetweenAnim2AndFire, animBreakout;
	float delayBetweenAnimAndFire, animLoopStart, animLoopEnd;
	int flags, ammoAmount, damage, reload;
	int firingRate, modelId, modelId2, weaponSlot;
	char line[256], weaponName[32], fireType[32];
	char animToPlay[32];

	ssize_t bp, buflen;
	int lp, linelen;
		
	CFileMgr::SetDir("DATA");
	buflen = CFileMgr::LoadFile("WEAPON.DAT", work_buff, sizeof(work_buff), "r");
	CFileMgr::SetDir("");

	for (bp = 0; bp < buflen; ) {
		// read file line by line
		for (linelen = 0; bp < buflen && work_buff[bp] != '\n'; bp++) {
			if (linelen < int(sizeof(line)) - 1)
				line[linelen++] = work_buff[bp];
		}
		bp++;
		line[linelen] = '\0';

		// skip white space
		for (lp = 0; line[lp] <= ' ' && line[lp] != '\0'; lp++);

		if (line[lp] == '\0' || line[lp] == '#')
			continue;

		spread = 0.0f;
		flags = 0;
		speed = 0.0f;
		ammoAmount = 0;
		lifeSpan = 0.0f;
		radius = 0.0f;
		range = 0.0f;
		damage = 0;
		reload = 0;
		firingRate = 0;
		fireOffsetX = 0.0f;
		weaponName[0] = '\0';
		fireType[0] = '\0';
		fireOffsetY = 0.0f;
		fireOffsetZ = 0.0f;
		int fieldsRead = sscanf(
			&line[lp],
			"%31s %31s %f %d %d %d %d %f %f %f %f %f %f %f %31s %f %f %f %f %f %f %f %d %d %x %d",
			weaponName,
			fireType,
			&range,
			&firingRate,
			&reload,
			&ammoAmount,
			&damage,
			&speed,
			&radius,
			&lifeSpan,
			&spread,
			&fireOffsetX,
			&fireOffsetY,
			&fireOffsetZ,
			animToPlay,
			&animLoopStart,
			&animLoopEnd,
			&delayBetweenAnimAndFire,
			&anim2LoopStart,
			&anim2LoopEnd,
			&delayBetweenAnim2AndFire,
			&animBreakout,
			&modelId,
			&modelId2,
			&flags,
			&weaponSlot);

		if (fieldsRead < 1)
			continue;
		if (strncmp(weaponName, "ENDWEAPONDATA", 13) == 0)
			break;

		eWeaponType weaponType = FindWeaponType(weaponName);
		if (fieldsRead != 26) {
			debug("WeaponInfo: skipped malformed line for %s (%d fields)\n", weaponName, fieldsRead);
			continue;
		}
		if (!IsValidWeaponType(weaponType))
			continue;

		CWeaponInfo &info = *GetWeaponInfo(weaponType);
		// Extended registrations cannot steal vanilla model IDs or change inventory slots.
		if (IsExtendedWeaponType(weaponType) &&
			(modelId != info.m_nModelId || modelId2 != -1 || weaponSlot != int(info.m_nWeaponSlot)))
			continue;

		CVector vecFireOffset(fireOffsetX, fireOffsetY, fireOffsetZ);

		info.m_eWeaponFire = FindWeaponFireType(fireType);
		info.m_fRange = range;
		info.m_nFiringRate = firingRate;
		info.m_nReload = reload;
		info.m_nAmountofAmmunition = ammoAmount;
		info.m_nDamage = damage;
		info.m_fSpeed = speed;
		info.m_fRadius = radius;
		info.m_fLifespan = lifeSpan;
		info.m_fSpread = spread;
		info.m_vecFireOffset = vecFireOffset;
		info.m_fAnimLoopStart = animLoopStart / 30.0f;
		info.m_fAnimLoopEnd = animLoopEnd / 30.0f;
		info.m_fAnim2LoopStart = anim2LoopStart / 30.0f;
		info.m_fAnim2LoopEnd = anim2LoopEnd / 30.0f;
		info.m_fAnimFrameFire = delayBetweenAnimAndFire / 30.0f;
		info.m_fAnim2FrameFire = delayBetweenAnim2AndFire / 30.0f;
		info.m_fAnimBreakout = animBreakout / 30.0f;
		info.m_nModelId = modelId;
		info.m_nModel2Id = modelId2;
		info.m_Flags = flags;
		info.m_nWeaponSlot = weaponSlot;

		if (animLoopEnd < 98.0f && weaponType != WEAPONTYPE_FLAMETHROWER && !CWeapon::IsShotgun(weaponType))
			info.m_nFiringRate = ((info.m_fAnimLoopEnd - info.m_fAnimLoopStart) * 900.0f);

		if (weaponType == WEAPONTYPE_DETONATOR || weaponType == WEAPONTYPE_HELICANNON)
			modelId = -1;
		else if (weaponType == WEAPONTYPE_DETONATOR_GRENADE)
			modelId = MI_BOMB;

		if (modelId >= 0 && modelId < MODELINFOSIZE) {
			CBaseModelInfo *model = CModelInfo::GetModelInfo(modelId);
			if (model && model->GetModelType() == MITYPE_WEAPON)
				static_cast<CWeaponModelInfo *>(model)->SetWeaponInfo(weaponType);
		}

		for (int i = 0; i < NUM_ANIM_ASSOC_GROUPS; i++) {
			if (!strcmp(animToPlay, CAnimManager::GetAnimGroupName((AssocGroupId)i))) {
				info.m_AnimToPlay = (AssocGroupId)i;
				break;
			}
		}
	}

	// Runtime fallback for vanilla data/weapon.dat so NPC sniper & rocket combat parity works out of the box
	const CWeaponInfo *rifleRef = nil;
	if (aWeaponInfo[WEAPONTYPE_RUGER].m_AnimToPlay == ASSOCGRP_RIFLE)
		rifleRef = &aWeaponInfo[WEAPONTYPE_RUGER];
	else if (aWeaponInfo[WEAPONTYPE_M4].m_AnimToPlay == ASSOCGRP_RIFLE)
		rifleRef = &aWeaponInfo[WEAPONTYPE_M4];

	const eWeaponType sniperTypes[2] = { WEAPONTYPE_SNIPERRIFLE, WEAPONTYPE_LASERSCOPE };
	for (int s = 0; s < 2; s++) {
		CWeaponInfo &wi = aWeaponInfo[sniperTypes[s]];
		bool wasUnarmed = (wi.m_AnimToPlay == ASSOCGRP_UNARMED);
		if (wasUnarmed) {
			wi.m_AnimToPlay = ASSOCGRP_RIFLE;
			wi.m_Flags |= (WEAPONFLAG_CANAIM | WEAPONFLAG_RELOAD | WEAPONFLAG_CROUCHFIRE);
		}
		// Covers vanilla weapon.dat (unarmed 12/15/14 & 2/8/3) and partially edited weapon.dat (0/99/0)
		if (wi.m_AnimToPlay == ASSOCGRP_RIFLE && (wasUnarmed || (wi.m_fAnimFrameFire <= 0.0f && wi.m_fAnimLoopEnd >= 98.0f / 30.0f))) {
			if (rifleRef && rifleRef->m_fAnimFrameFire > 0.0f && rifleRef->m_fAnimLoopEnd < 98.0f / 30.0f) {
				wi.m_fAnimLoopStart  = rifleRef->m_fAnimLoopStart;
				wi.m_fAnimLoopEnd    = rifleRef->m_fAnimLoopEnd;
				wi.m_fAnimFrameFire  = rifleRef->m_fAnimFrameFire;
				wi.m_fAnim2LoopStart = rifleRef->m_fAnim2LoopStart;
				wi.m_fAnim2LoopEnd   = rifleRef->m_fAnim2LoopEnd;
				wi.m_fAnim2FrameFire = rifleRef->m_fAnim2FrameFire;
				wi.m_fAnimBreakout   = rifleRef->m_fAnimBreakout;
			} else {
				wi.m_fAnimLoopStart  = 11.0f / 30.0f;
				wi.m_fAnimLoopEnd    = 17.0f / 30.0f;
				wi.m_fAnimFrameFire  = 14.0f / 30.0f;
				wi.m_fAnim2LoopStart = 11.0f / 30.0f;
				wi.m_fAnim2LoopEnd   = 17.0f / 30.0f;
				wi.m_fAnim2FrameFire = 14.0f / 30.0f;
				wi.m_fAnimBreakout   = 99.0f / 30.0f;
			}
		}
	}

	CWeaponInfo &rocketInfo = aWeaponInfo[WEAPONTYPE_ROCKETLAUNCHER];
	if (rocketInfo.m_AnimToPlay == ASSOCGRP_UNARMED)
		rocketInfo.m_AnimToPlay = ASSOCGRP_ROCKET;
	if (rocketInfo.m_AnimToPlay == ASSOCGRP_ROCKET)
		rocketInfo.m_Flags |= WEAPONFLAG_CANAIM;
}

eWeaponType
CWeaponInfo::FindWeaponType(const char *name)
{
	for (int i = 0; i < WEAPONTYPE_NUM_VALID; i++) {
		if (strcmp(ms_aWeaponNames[i], name) == 0) {
			return IndexToWeaponType(i);
		}
	}
	return WEAPONTYPE_UNIDENTIFIED;
}

eWeaponType
CWeaponInfo::FindWeaponTypeNoCase(const char *name)
{
	if (name && *name)
		for (int i = 0; i < WEAPONTYPE_NUM_VALID; ++i)
			if (strcasecmp(ms_aWeaponNames[i], name) == 0)
				return IndexToWeaponType(i);
	return WEAPONTYPE_UNIDENTIFIED;
}

eWeaponFire
CWeaponInfo::FindWeaponFireType(char *name)
{
	if (strcmp(name, "MELEE") == 0) return WEAPON_FIRE_MELEE;
	if (strcmp(name, "INSTANT_HIT") == 0) return WEAPON_FIRE_INSTANT_HIT;
	if (strcmp(name, "PROJECTILE") == 0) return WEAPON_FIRE_PROJECTILE;
	if (strcmp(name, "AREA_EFFECT") == 0) return WEAPON_FIRE_AREA_EFFECT;
	if (strcmp(name, "CAMERA") == 0) return WEAPON_FIRE_CAMERA;
	Error("Unknown weapon fire type, WeaponInfo.cpp");
	return WEAPON_FIRE_INSTANT_HIT;
}

void
CWeaponInfo::Shutdown(void)
{
	debug("Shutting down CWeaponInfo...\n");
	debug("CWeaponInfo shut down\n");
}

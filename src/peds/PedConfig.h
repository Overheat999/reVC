#pragma once

#include "common.h"
#include "AnimManager.h"
#include "CopPed.h"
#include "PedType.h"
#include "WeaponType.h"

class CPed;
class CVehicle;

namespace PedConfig {

enum {
	FirstId             = 4950,
	LastId              = 5199,
	MaxExtendedPeds     = 250,
	MaxPlayerOutfits    = 128,
	MaxExtraImages      = 4,
	MaxGangExtraModels  = 8,
	MaxCopExtraModels   = 8,
	MaxPedGroupTargets  = NUMPEDGROUPS
};

enum ePedGender : uint8 {
	PED_GENDER_AUTO   = 0,
	PED_GENDER_MALE   = 1,
	PED_GENDER_FEMALE = 2
};

enum ePedRole : uint8 {
	PED_ROLE_CIVILIAN  = 0,
	PED_ROLE_GANG      = 1,
	PED_ROLE_COP       = 2,
	PED_ROLE_EMERGENCY = 3,
	PED_ROLE_MERCENARY = 4,
	PED_ROLE_SPECIAL   = 5
};

struct PedProfile {
	char         sectionName[20];
	char         modelName[20];
	char         txdName[20];
	char         pedStatsName[24];
	char         animGroupName[24];
	int32        modelId;
	ePedType     pedType;
	ePedStats    pedStatType;
	AssocGroupId animGroup;
	uint32       carsCanDrive;
	int8         radio1;
	int8         radio2;
	ePedRole     role;
	ePedGender   gender;
	int32        voiceModel;        // -1 = fallback by gender/type
	float        health;            // <= 0 keeps vanilla default (100.0f)
	float        armour;            // < 0 keeps vanilla default
	int32        accuracy;          // < 0 keeps vanilla default
	eWeaponType  weapon;            // WEAPONTYPE_UNARMED keeps native equipment
	int32        weaponChance;      // 0..100
	int32        gangIndex;         // -1 = none, 0..NUM_GANGS-1
	int32        copType;           // -1 = none, COP_STREET/COP_SWAT/COP_FBI/COP_ARMY
	int32        spawnWeight;       // >= 1 relative selection weight in cop/gang pools
	bool         injectAllGroups;
	uint8        groupMask[(MaxPedGroupTargets + 7) / 8];
	bool         hasDriveMask, hasRadio1, hasRadio2;
	bool         registeredFromIde;
	bool         registeredFromIni;
	bool         available;         // true after Finish() verifies DFF + TXD exist in IMG
};

struct PlayerOutfitProfile {
	char         sectionName[20];
	char         displayName[48];
	char         modelName[20];
	char         txdOverride[20];   // optional shared/custom TXD
	AssocGroupId animGroup;         // NUM_ANIM_ASSOC_GROUPS = keep model default
	int32        voiceModel;        // -1 = keep Tommy's voice
	bool         suppressBmpSkin;   // also disable legacy BMP for a single material
	bool         actsAsCopUniform;  // satisfy script IS_PLAYER_WEARING("player6") checks
	bool         fireProof;         // block normal ignition and flame/Molotov damage; scripts can still ignite
	bool         available;
};

inline bool IsCandidateId(int id)
{
	return id >= FirstId && id <= LastId;
}

// Startup & reload lifecycle
[[noreturn]] void RequiredAssetFailure(const char *message);
bool Begin(void);
void MountExtraImages(void);
void Reject(void);
void RegisterIniModels(void);
void OnIdePedRegistered(int id, const char *model, const char *txd, ePedType pedType,
                        ePedStats pedStat, AssocGroupId animGroup, uint32 carsCanDrive,
                        int8 radio1, int8 radio2);
bool Finish(void);
bool ValidateLoadouts(void);
bool ReloadRuntimeProfiles(void);
void Process(void);

// Ped queries & gameplay hooks
bool IsExtendedPed(int modelId);
bool IsExtendedPolice(int modelId);
bool CanReplayPed(int32 id, int32 type, int32 index);
bool ValidateSkin(RpClump *clump);
bool IsLocomotion(AssocGroupId group);
const PedProfile *FindProfile(int modelId);
const PedProfile *FindProfileByName(const char *sectionOrModel);
int  GetAvailablePedCount(void);
const PedProfile *GetAvailablePedAt(int index);

void InjectPedGroups(void);
bool CanJoinPedGroup(int32 id);
bool IsMaleModel(int32 modelId);
bool IsFemaleModel(int32 modelId);
int32 GetVoiceTemplateModel(int32 modelId);
void ApplyRuntimeProfile(CPed *ped);
bool HoldPatrolWeapon(CCopPed *cop);

// Cop & Gang pool integration
int32 PickCopModel(eCopType copType, int32 stockModel);
bool  IsCopVariant(int32 modelId, eCopType copType);
void  StreamCopModels(eCopType copType, bool request);
int32 PickGangModel(int16 gang, int32 stockModel1, int32 stockModel2, int8 overrideFlag);
void  StreamGangExtraModels(int16 gang, bool request);

// Player outfit / HD skin switcher (full .dff + .txd hot-swap)
int  GetAvailableOutfitCount(void);
const PlayerOutfitProfile *GetAvailableOutfitAt(int index);
bool ApplyPlayerOutfit(const char *sectionOrModel);
bool ApplyPlayerOutfitByIndex(int availableIndex);
bool CyclePlayerOutfit(int delta);
bool ResetPlayerToDefaultOutfit(void);
bool LoadSavedPlayerModel(const char *modelName);
AssocGroupId GetPlayerLocomotion(AssocGroupId fallback);
AssocGroupId GetPlayerMoveGroup(AssocGroupId group, AnimationId move);
const char *GetOutfitTxdOverride(const char *modelName);
bool ShouldSuppressBmpSkin(const char *modelName);
bool DoesActiveOutfitActAsCop(void);
bool IsOutfitFireProof(const CPed *ped);
int32 GetActivePlayerVoiceOverride(void);

// Temporary event actors, never mission-owned
struct BodyguardState {
	int32 rank = -1;
	float healthCap = 0, lastHealth = 0, lastArmour = 0;
	uint32 quietMs = 0, sampledAt = 0;
	bool wasFighting = false, regroup = false;
	int32 attacker = -1;
	uint32 attackedAt = 0, scannedAt = 0;
	int32 vehicle = -1;
	uint16 door = 0;
	uint32 seatSince = 0;
	enum Move { Formation, Aside, Detour } move = Formation;
	CVector waypoint{0, 0, 0}, progressPos{0, 0, 0};
	uint32 moveSince = 0, progressAt = 0, warpAt = 0, warpDelay = 0;
	bool moving = false, tryLeft = false;
};

constexpr uint32 GuardSeatMs = 6000u;
BodyguardState *GetBodyguard(CPed *ped);
void AlertBodyguards(CPed *victim, CPed *attacker);
bool GuardDoorReserved(CPed *self, CVehicle *vehicle, uint16 door);
// modelId: a ped of data/ped_models.ini. A bodyguard may also be one of the game's own ped
// models, a civilian, a criminal or a gang member (MI_PGA, MI_PGB: the Vercetti gang). Such a
// model has no profile: stockWeapon is what he carries, WEAPONTYPE_UNARMED for nothing, and
// his health is the game's. He is a PEDTYPE_SPECIAL ped whatever his model's type, so that
// to cops and gangs he is what the bodyguards of data/ped_models.ini are. The special
// characters' models (MI_SPECIAL01 and on) are refused. For a ped of data/ped_models.ini
// stockWeapon says nothing.
CPed *SpawnPedModel(int32 modelId, const CVector &pos, bool hostileToPlayer, bool bodyguard,
                    eWeaponType stockWeapon = WEAPONTYPE_UNARMED);
CPed *SpawnPedModel(const char *sectionOrModel, const CVector &pos, bool hostileToPlayer, bool bodyguard);
bool IsEventMercenary(CPed *ped);
void ForgetEventPed(CPed *ped);
void ClearEventPeds(void);
void ResetEventPeds(void);

#ifdef DEBUGMENU
void RegisterDebugMenu(void);
#endif

} // namespace PedConfig

#include "common.h"

#include "UiFocus.h"
#include "Camera.h"
#include "CutsceneMgr.h"
#include "Frontend.h"
#include "Hud.h"
#include "Pad.h"
#include "Replay.h"
#include "Timer.h"
#include "World.h"

#ifdef AIRPORT_SAFEHOUSE   // Pad.h has PLAYERCONTROL_HANGAR only with the hangar
static_assert((int)UICONTROLS_HANGAR == (int)PLAYERCONTROL_HANGAR, "UiFocusRules.h names the pad's control bits by value");
#endif
static_assert((int)UICONTROLS_SHOP == (int)PLAYERCONTROL_SHOP, "UiFocusRules.h names the pad's control bits by value");
static_assert((int)UICONTROLS_CARSHOP == (int)PLAYERCONTROL_CARSHOP, "UiFocusRules.h names the pad's control bits by value");
static_assert((int)UICONTROLS_DEBUG_MENU == (int)PLAYERCONTROL_DEBUGMENU, "UiFocusRules.h names the pad's control bits by value");

static eUiFocus s_owner = UIFOCUS_NONE;

// UIBUSY_MENU .. UIBUSY_HUD_OFF
static uint32
Measure(void)
{
	uint32 busy = 0;
	if (FrontEndMenuManager.m_bMenuActive || FrontEndMenuManager.m_bActivateSaveMenu)
		busy |= UIBUSY_MENU;
	if (CTimer::GetIsUserPaused() || CTimer::GetIsCodePaused())
		busy |= UIBUSY_PAUSED;
	if (CTimer::GetIsWeaponPosePreviewPaused())
		busy |= UIBUSY_PREVIEW;
	if (CReplay::IsPlayingBack())
		busy |= UIBUSY_REPLAY;
	if (CCutsceneMgr::IsRunning() || CCutsceneMgr::IsCutsceneProcessing() || CWorld::bProcessCutsceneOnly)
		busy |= UIBUSY_CUTSCENE;
	if (TheCamera.m_WideScreenOn)
		busy |= UIBUSY_WIDESCREEN;
	if (TheCamera.m_bFading)
		busy |= UIBUSY_FADING;
	if (!CHud::m_Wants_To_Draw_Hud || !FrontEndMenuManager.m_PrefsShowHud)
		busy |= UIBUSY_HUD_OFF;
	return busy;
}

void
CUiFocus::Reset(void)
{
	s_owner = UIFOCUS_NONE;
}

eUiFocus
CUiFocus::Owner(void)
{
	return s_owner;
}

uint32
CUiFocus::InTheWay(eUiFocus asker)
{
	return UiFocusRules::InTheWay(Measure(), CPad::GetPad(0)->DisablePlayerControls, s_owner, asker);
}

bool
CUiFocus::MayOpen(eUiFocus who)
{
	return UiFocusRules::MayOpen(who, Measure(), CPad::GetPad(0)->DisablePlayerControls, s_owner);
}

bool
CUiFocus::MayStay(eUiFocus who)
{
	return UiFocusRules::MayStay(who, Measure(), CPad::GetPad(0)->DisablePlayerControls, s_owner);
}

bool
CUiFocus::Take(eUiFocus who)
{
	if (UiFocusRules::AfterTake(s_owner, who) != who || who == UIFOCUS_NONE)
		return false;
	s_owner = who;
	const uint32 controls = UiFocusRules::RuleOf(who).controls;
	if (controls != 0)
		CPad::GetPad(0)->SetDisablePlayerControls((uint16)controls);
	return true;
}

void
CUiFocus::Release(eUiFocus who)
{
	const uint32 controls = UiFocusRules::RuleOf(who).controls;
	if (controls != 0)
		CPad::GetPad(0)->SetEnablePlayerControls((uint16)controls);
	s_owner = UiFocusRules::AfterRelease(s_owner, who);
}

bool
CUiFocus::IsPlayerInControl(void)
{
	return UiFocusRules::IsPlayerInControl(Measure(), CPad::GetPad(0)->DisablePlayerControls, s_owner);
}

bool
CUiFocus::HidesPlayer(void)
{
	return UiFocusRules::HidesPlayer(s_owner);
}

bool
CUiFocus::HotkeysAllowed(void)
{
	return MayOpen(UIFOCUS_NONE);
}

bool
CUiFocus::HotkeyJustDown(int32 letter)
{
	CPad *pad = CPad::GetPad(0);
	return (pad->GetCharJustDown(letter) || pad->GetCharJustDown(letter + ('a' - 'A'))) && HotkeysAllowed();
}

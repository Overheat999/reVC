#ifndef __GTA_UIFOCUS_H__
#define __GTA_UIFOCUS_H__

#include "UiFocusRules.h"

// Who holds the input, and whether a UI may open or a hotkey may act right now.
//
// The fork's UIs (brick phone, hangar selector, debug menu) and the hotkeys of its modules
// (carrier G / J, air vigilante CapsLock / +, outfit Ctrl+O) ask here instead of testing the
// frontend, the cutscenes, the pad and each other. What stops whom is the table in
// UiFocusRules.h.
//
// A UI:
//   opening      if (CUiFocus::MayOpen(UIFOCUS_X)) { ...; CUiFocus::Take(UIFOCUS_X); }
//   every frame  if (!CUiFocus::MayStay(UIFOCUS_X)) close it
//   closing      CUiFocus::Release(UIFOCUS_X)
// Take and Release also set and clear the UI's CPad::DisablePlayerControls bit, if its rule
// names one. A UI that another one has opened over finds MayStay false and closes itself.
//
// A hotkey:     if (CUiFocus::HotkeyJustDown('G')) ...
//
// To add a UI: an eUiFocus value (its place in the enum is its rank) and its row in
// UiFocusRules::RuleOf, then the three calls above. checks/ForkChecks.cpp runs the rules.
class CUiFocus
{
public:
	// GAMESTAGE_RESET: nobody holds the input. The pad is left alone; a UI that held the
	// player's controls gives them back through Release when it resets itself.
	static void Reset(void);

	static eUiFocus Owner(void);

	// UIBUSY_* bits: what stands in the way of asker at this moment.
	static uint32 InTheWay(eUiFocus asker);

	static bool MayOpen(eUiFocus who);
	static bool MayStay(eUiFocus who);

	// who holds the input from now on. False, and nothing happens, when a UI that who does
	// not open over holds it. May be called every frame while who is open.
	static bool Take(eUiFocus who);
	// Safe to call when who does not hold the input.
	static void Release(eUiFocus who);

	// The player is playing: no menu, pause, replay or cutscene, and the controls are free.
	// What stands in the world for the player (markers) goes by this.
	static bool IsPlayerInControl(void);
	// The same, and no UI is in front: what acts on a key press goes by this.
	static bool HotkeysAllowed(void);
	// letter in upper case; either case counts.
	static bool HotkeyJustDown(int32 letter);

	// The UI that holds the input has its camera where the player stands: CCamera does not
	// draw him.
	static bool HidesPlayer(void);
};

#endif // __GTA_UIFOCUS_H__

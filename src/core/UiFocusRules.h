#pragma once

// The rules of the UI focus arbiter (UiFocus.h): which UI opens over which, and what stops
// each of them. Free of engine types, so that checks/ForkChecks.cpp runs the same code.

// Who can hold the input. A later one opens over an earlier one, which then closes itself.
enum eUiFocus
{
	UIFOCUS_NONE,         // nobody. As the asker: a hotkey of the game world, which every UI stops
	UIFOCUS_PHONE,        // an overlay: takes its own keys, the player keeps moving
	UIFOCUS_HANGAR,       // modal: takes the player's controls and the camera
	UIFOCUS_SHOP,         // modal: the shop at the back of a truck, as the hangar's selector
	UIFOCUS_CARSHOP,      // modal: the vehicle showroom selector, as the hangar's selector
	UIFOCUS_DEBUG_MENU,   // developer tool: opens over anything
	NUM_UIFOCUS
};

// What can be in the way of a UI or a hotkey.
enum
{
	UIBUSY_MENU       = 1 << 0,   // the frontend menu is up, or the save menu is about to be
	UIBUSY_PAUSED     = 1 << 1,   // paused by the user or by code
	UIBUSY_PREVIEW    = 1 << 2,   // the debug menu's weapon pose preview holds the clock
	UIBUSY_REPLAY     = 1 << 3,   // a replay is playing
	UIBUSY_CUTSCENE   = 1 << 4,   // a cutscene is loaded or running, or the world processes nothing else
	UIBUSY_WIDESCREEN = 1 << 5,   // cinematic bars
	UIBUSY_FADING     = 1 << 6,   // the screen fades
	UIBUSY_HUD_OFF    = 1 << 7,   // the HUD is not drawn
	UIBUSY_CONTROLS   = 1 << 8,   // the player's controls are not as the asker left them:
	                              // the game, a script or another UI has taken them
	UIBUSY_FOCUS      = 1 << 9,   // a UI the asker does not open over holds the input

	UIBUSY_MEASURED   = UIBUSY_CONTROLS - 1,   // the ones CUiFocus reads off the game
	UIBUSY_ALL        = (1 << 10) - 1
};

// The CPad::DisablePlayerControls bits of the UIs that take the player's controls, by value:
// PLAYERCONTROL_HANGAR, PLAYERCONTROL_SHOP and PLAYERCONTROL_DEBUGMENU of Pad.h. UiFocus.cpp
// checks that they agree.
enum
{
	UICONTROLS_HANGAR     = 1024,
	UICONTROLS_SHOP       = 2048,
	UICONTROLS_CARSHOP    = 8192,
	UICONTROLS_DEBUG_MENU = 512
};

namespace UiFocusRules {

struct Rule
{
	unsigned controls;   // the CPad::DisablePlayerControls bit it holds while open, 0: none
	unsigned open;       // does not open while one of these is in the way
	unsigned keep;       // closes when one of these gets in the way
};

// One row per eUiFocus. This table is where a UI's behaviour towards the game and the other
// UIs is decided; nothing else compares UIs with each other.
inline const Rule &
RuleOf(eUiFocus who)
{
	static const Rule rules[NUM_UIFOCUS] = {
		// Hotkeys: the player is playing and no UI is in front. Never an owner, so no keep rule.
		{ 0,
		  UIBUSY_MENU | UIBUSY_PAUSED | UIBUSY_PREVIEW | UIBUSY_REPLAY | UIBUSY_CUTSCENE |
		  UIBUSY_CONTROLS | UIBUSY_FOCUS,
		  0 },
		// Phone: anything at all puts it away.
		{ 0, UIBUSY_ALL, UIBUSY_ALL },
		// Hangar selector: it stays up behind the pause menu.
		{ UICONTROLS_HANGAR,
		  UIBUSY_MENU | UIBUSY_PAUSED | UIBUSY_PREVIEW | UIBUSY_REPLAY | UIBUSY_CUTSCENE |
		  UIBUSY_WIDESCREEN | UIBUSY_CONTROLS | UIBUSY_FOCUS,
		  UIBUSY_CUTSCENE | UIBUSY_WIDESCREEN | UIBUSY_CONTROLS | UIBUSY_FOCUS },
		// Truck shop: the hangar selector's rules.
		{ UICONTROLS_SHOP,
		  UIBUSY_MENU | UIBUSY_PAUSED | UIBUSY_PREVIEW | UIBUSY_REPLAY | UIBUSY_CUTSCENE |
		  UIBUSY_WIDESCREEN | UIBUSY_CONTROLS | UIBUSY_FOCUS,
		  UIBUSY_CUTSCENE | UIBUSY_WIDESCREEN | UIBUSY_CONTROLS | UIBUSY_FOCUS },
		// Car showroom: the hangar selector's rules.
		{ UICONTROLS_CARSHOP,
		  UIBUSY_MENU | UIBUSY_PAUSED | UIBUSY_PREVIEW | UIBUSY_REPLAY | UIBUSY_CUTSCENE |
		  UIBUSY_WIDESCREEN | UIBUSY_CONTROLS | UIBUSY_FOCUS,
		  UIBUSY_CUTSCENE | UIBUSY_WIDESCREEN | UIBUSY_CONTROLS | UIBUSY_FOCUS },
		// Debug menu: its own pose preview does not close it, and it works while a script
		// holds the player's controls.
		{ UICONTROLS_DEBUG_MENU,
		  UIBUSY_MENU | UIBUSY_PAUSED | UIBUSY_REPLAY | UIBUSY_CUTSCENE,
		  UIBUSY_MENU | UIBUSY_PAUSED | UIBUSY_REPLAY | UIBUSY_CUTSCENE },
	};
	return rules[who];
}

// What is in the way of asker.
//   measured   UIBUSY_MENU .. UIBUSY_HUD_OFF as the game stands
//   controls   CPad::DisablePlayerControls
//   owner      who holds the input
inline unsigned
InTheWay(unsigned measured, unsigned controls, eUiFocus owner, eUiFocus asker)
{
	unsigned way = measured & UIBUSY_MEASURED;
	// Closed, the asker expects the controls to be free; open, to be held by itself alone.
	if (controls != (owner == asker ? RuleOf(asker).controls : 0u))
		way |= UIBUSY_CONTROLS;
	if (owner > asker)
		way |= UIBUSY_FOCUS;
	return way;
}

inline bool
MayOpen(eUiFocus who, unsigned measured, unsigned controls, eUiFocus owner)
{
	return (InTheWay(measured, controls, owner, who) & RuleOf(who).open) == 0;
}

inline bool
MayStay(eUiFocus who, unsigned measured, unsigned controls, eUiFocus owner)
{
	return who != UIFOCUS_NONE && owner == who &&
		(InTheWay(measured, controls, owner, who) & RuleOf(who).keep) == 0;
}

// The player is playing: what a hotkey needs, apart from no UI being in front.
inline bool
IsPlayerInControl(unsigned measured, unsigned controls, eUiFocus owner)
{
	return (InTheWay(measured, controls, owner, UIFOCUS_NONE) & RuleOf(UIFOCUS_NONE).open & ~(unsigned)UIBUSY_FOCUS) == 0;
}

// Who holds the input after who has asked for it: who, unless a UI that who does not open
// over holds it.
inline eUiFocus
AfterTake(eUiFocus owner, eUiFocus who)
{
	return who != UIFOCUS_NONE && owner <= who ? who : owner;
}

inline eUiFocus
AfterRelease(eUiFocus owner, eUiFocus who)
{
	return owner == who ? UIFOCUS_NONE : owner;
}

// The player's body is not drawn while owner holds the input: its camera stands where he does.
inline bool
HidesPlayer(eUiFocus owner)
{
	return owner == UIFOCUS_SHOP || owner == UIFOCUS_CARSHOP;
}

} // namespace UiFocusRules

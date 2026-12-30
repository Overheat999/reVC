#ifndef __GTA_OWNEDCARS_H__
#define __GTA_OWNEDCARS_H__

#include "OwnedCarRules.h"

class CSaveWriter;
class CSaveReader;

// The cars the player owns and what is fitted to all of them, and their place in the save
// ('OCAR').
//
// This is the record and nothing more. It sells no car, brings none, fits nothing to a car in
// the world and does not know where one stands: whoever sells puts a car in with Add or sets
// a fitting, whoever brings a car asks Get, GetModel and the fittings. A car in the world is
// not tied to the record, so a wrecked one is still owned.
//
// The player owns one car of a model at most. A car has one colour, which SetColour changes.
// It is kept by the name of its model (OwnedCarRules.h), not by its id, so the record
// outlives a change of ids. A car whose model this game does not have stays in the record
// and in the save; GetModel answers -1 for it.
//
// The fittings are the player's, not a car's: bought once, they hold for every car he owns
// and will own.
class COwnedCars
{
public:
	enum {
		SAVE_TAG = 0x5241434Fu,   // 'OCAR'
		SAVE_VERSION = 1,
		SAVE_MAX_BYTES = Owned::SAVE_BYTES,
	};

	static int32 GetCount(void);
	static const Owned::Car *Get(int32 index);   // nil when index is not among the cars
	// The model id of the car at index; -1 when index is not among the cars or the game has
	// no vehicle of that name. It looks through every model: not something to ask each frame.
	static int32 GetModel(int32 index);
	static int32 Find(int32 modelId);            // the car of that model, -1 for none
	// A car of that model, behind the others. colour is 0 to 255; anything else leaves the
	// colour to the model. The car's index; -1 when modelId is no vehicle, the player has one
	// of that model, or he has Owned::MAX_CARS cars.
	static int32 Add(int32 modelId, int32 colour = -1);
	static bool Remove(int32 index);             // those behind it move up
	static bool SetColour(int32 index, int32 colour);

	// What every car stands: an Owned::DURABILITY_ step, and the same in percent. A step that
	// a later version saved and this build does not know is answered as the highest.
	static int32 GetDurability(void);
	static int32 GetDurabilityPercent(void);
	static bool SetDurability(int32 step);       // false for a step there is none of
	static bool HasBulletproofTyres(void);
	static void SetBulletproofTyres(bool on);

	// 'OCAR' entry of the chunk table in SaveExtChunks.cpp. A save without it owns no car
	// and has nothing fitted.
	static void SaveChunk(CSaveWriter &w);
	static bool LoadChunk(uint16 version, CSaveReader &r);
	static void ResetSaveState(void);

#ifdef DEBUGMENU
	static void RegisterDebugMenu(void);   // GAMESTAGE_DEBUG_MENU
#endif
};

#endif // __GTA_OWNEDCARS_H__

#ifndef __GTA_CARVALUES_H__
#define __GTA_CARVALUES_H__

// What a car is worth: data/car_values.ini, one section per car, named as the car's model is
// in the IDE.
//
//   [infernus]
//   Value = 16000     in dollars
//   Tier = mid        low, mid or high
//   Hot = 1           1: buyers ask for it (HotCar.h); 0 or left out: they do not
//
// The hot car pays by it, and what sells cars will price them by it. A car that is not in
// the file has no value. A section whose model the game does not have, or whose model is not
// a car, stays in the table and is never found.
struct CarValue
{
	char name[24];
	int32 value;
	int32 tier;     // 0 to CCarValues::NUM_TIERS - 1
	bool hot;
	int32 model;    // the car's model; -1 when the game has none of that name
};

class CCarValues
{
public:
	enum
	{
		TIER_LOW,
		TIER_MID,
		TIER_HIGH,
		NUM_TIERS,
		MAX_CARS = 96,
	};

	static void Load(void);   // GAMESTAGE_LOAD_DATA

	static int32 GetCount(void);
	static const CarValue *Get(int32 index);    // nil when there is no such row
	static const CarValue *Find(int32 model);   // nil when the car has no value
};

#endif // __GTA_CARVALUES_H__

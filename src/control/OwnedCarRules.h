#pragma once

// The cars the player owns: the rules of OwnedCars.h. Free of engine types, so that
// checks/ForkChecks.cpp runs the same code.
//
// A car is known by the name of its model, as the IDE files have it, and the player owns one
// of a model at most. A car has one colour, which can be changed, or leaves it to its model.
// The cars keep the order they came in.
//
// What is fitted is fitted to all of them at once: how much they stand (as built, 150% or
// 300%) and whether their tyres stop bullets. It is bought once and is not a car's own.
//
// The save, 'OCAR' version 1:
//   bytes of the head (1), cars (1), bytes per car (1), durability step (1), fittings (1),
//   then for each car the model's name (NAME_BYTES, zeros behind it), its colour, its flags
//   and two spare bytes.
// A later version adds to the end of the head or to the end of a car and says how many bytes
// each has now; a build that knows fewer takes what it knows and steps over the rest. What
// comes behind the last car is not looked at.

namespace Owned {

enum
{
	MAX_CARS = 32,
	NAME_BYTES = 24,     // a model's name and its closing zero; the engine's have 21
	HEAD_BYTES = 5,
	CAR_BYTES = NAME_BYTES + 4,
	SAVE_BYTES = HEAD_BYTES + MAX_CARS * CAR_BYTES,
};

// Flags of a car. A build keeps the bits it does not know and writes them back.
enum
{
	CAR_COLOURED = 1,    // colour is the car's; without it the model picks its own
};

// How much every car stands, in steps. A step this build does not know counts as the highest.
enum
{
	DURABILITY_BUILT,    // 100%
	DURABILITY_150,
	DURABILITY_300,
	DURABILITY_STEPS
};

// What is fitted to every car. A build keeps the bits it does not know and writes them back.
enum
{
	FIT_TYRES = 1,       // tyres that stop bullets
};

struct Car
{
	char model[NAME_BYTES];
	uint8 colour;
	uint8 flags;
};

struct Fleet
{
	uint8 durability;    // a DURABILITY_ step
	uint8 fittings;      // FIT_ bits
	int32 count;
	Car cars[MAX_CARS];
};

// No car, nothing fitted.
inline void
Clear(Fleet &fleet)
{
	fleet.durability = DURABILITY_BUILT;
	fleet.fittings = 0;
	fleet.count = 0;
}

// What a car stands at that step, in percent of what it is built with.
inline int32
DurabilityPercent(int32 step)
{
	return step <= DURABILITY_BUILT ? 100 : step == DURABILITY_150 ? 150 : 300;
}

// False, and nothing changed, for a step there is none of.
inline bool
SetDurability(Fleet &fleet, int32 step)
{
	if (step < DURABILITY_BUILT || step >= DURABILITY_STEPS)
		return false;
	fleet.durability = (uint8)step;
	return true;
}

inline void
SetFitting(Fleet &fleet, uint8 fitting, bool on)
{
	fleet.fittings = on ? (uint8)(fleet.fittings | fitting) : (uint8)(fleet.fittings & ~fitting);
}

// The name as the fleet keeps it: lower case, 1 to NAME_BYTES - 1 of a-z, 0-9, _ and -, zeros
// behind it. These are the characters the IDE files may use in a model's name
// (DataFile::Identifier). False, and out untouched, for anything else.
inline bool
SetName(char *out, const char *name)
{
	char lower[NAME_BYTES];
	int32 length = 0;
	if (name == nil)
		return false;
	for (; name[length] != '\0'; length++) {
		char c = name[length];
		if (length >= NAME_BYTES - 1)
			return false;
		if (c >= 'A' && c <= 'Z')
			c = (char)(c - 'A' + 'a');
		if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-'))
			return false;
		lower[length] = c;
	}
	if (length == 0)
		return false;
	for (int32 i = 0; i < NAME_BYTES; i++)
		out[i] = i < length ? lower[i] : '\0';
	return true;
}

// The car of that model; -1 for none, and for a name no model has.
inline int32
Find(const Fleet &fleet, const char *name)
{
	char wanted[NAME_BYTES];
	if (!SetName(wanted, name))
		return -1;
	for (int32 i = 0; i < fleet.count; i++) {
		bool same = true;
		for (int32 c = 0; same && c < NAME_BYTES; c++)
			same = fleet.cars[i].model[c] == wanted[c];
		if (same)
			return i;
	}
	return -1;
}

// Gives the car at index a colour, 0 to 255; anything else leaves the colour to its model.
inline bool
SetColour(Fleet &fleet, int32 index, int32 colour)
{
	if (index < 0 || index >= fleet.count)
		return false;
	Car &car = fleet.cars[index];
	const bool coloured = colour >= 0 && colour <= 255;
	car.colour = coloured ? (uint8)colour : 0;
	car.flags = coloured ? (uint8)(car.flags | CAR_COLOURED) : (uint8)(car.flags & ~CAR_COLOURED);
	return true;
}

// Puts a car at the end, with the colour SetColour would give it. Its place among the cars;
// -1 when the player has one of that model, has MAX_CARS cars, or the name is none a model
// can have.
inline int32
Add(Fleet &fleet, const char *name, int32 colour = -1)
{
	Car car;
	if (fleet.count >= MAX_CARS || !SetName(car.model, name) || Find(fleet, name) >= 0)
		return -1;
	car.colour = 0;
	car.flags = 0;
	fleet.cars[fleet.count++] = car;
	SetColour(fleet, fleet.count - 1, colour);
	return fleet.count - 1;
}

// Takes the car at index out; those behind it move up.
inline bool
Remove(Fleet &fleet, int32 index)
{
	if (index < 0 || index >= fleet.count)
		return false;
	for (int32 i = index; i + 1 < fleet.count; i++)
		fleet.cars[i] = fleet.cars[i + 1];
	fleet.count--;
	return true;
}

// The save's bytes into out. How many they are: at least HEAD_BYTES, and 0 when room is too
// little for them.
inline uint32
Write(const Fleet &fleet, uint8 *out, uint32 room)
{
	if (fleet.count < 0 || fleet.count > MAX_CARS)
		return 0;
	const uint32 size = HEAD_BYTES + (uint32)fleet.count * CAR_BYTES;
	if (room < size)
		return 0;
	out[0] = HEAD_BYTES;
	out[1] = (uint8)fleet.count;
	out[2] = CAR_BYTES;
	out[3] = fleet.durability;
	out[4] = fleet.fittings;
	uint8 *at = out + HEAD_BYTES;
	for (int32 i = 0; i < fleet.count; i++, at += CAR_BYTES) {
		const Car &car = fleet.cars[i];
		for (int32 c = 0; c < NAME_BYTES; c++)
			at[c] = (uint8)car.model[c];
		at[NAME_BYTES] = car.colour;
		at[NAME_BYTES + 1] = car.flags;
		at[NAME_BYTES + 2] = 0;
		at[NAME_BYTES + 3] = 0;
	}
	return size;
}

// Hands out the next count bytes of a save, or says that it has no more.
typedef bool (*Fetch)(void *from, uint8 *to, uint32 count);

// Reads a save. False, and fleet untouched, when the save ends before its last car, or its
// head or its cars are shorter than this build's: nothing of such a save is taken. A car
// whose name is none a model can have is left out; so is a second car of a model, and so are
// the cars there is no room for.
inline bool
Read(Fetch fetch, void *from, Fleet &fleet)
{
	uint8 raw[255];   // the head's bytes and a car's are each counted in one byte
	if (!fetch(from, raw, 3))
		return false;
	const uint32 headBytes = raw[0], count = raw[1], carBytes = raw[2];
	if (headBytes < HEAD_BYTES || (count > 0 && carBytes < CAR_BYTES) || !fetch(from, raw, headBytes - 3))
		return false;
	Fleet read;
	Clear(read);
	read.durability = raw[0];
	read.fittings = raw[1];
	for (uint32 i = 0; i < count; i++) {
		if (!fetch(from, raw, carBytes))
			return false;
		// SetName reads no further than a name's NAME_BYTES, closing zero or not.
		const int32 index = Add(read, (const char *)raw);
		if (index < 0)
			continue;
		read.cars[index].colour = raw[NAME_BYTES];
		read.cars[index].flags = raw[NAME_BYTES + 1];
	}
	fleet.durability = read.durability;
	fleet.fittings = read.fittings;
	fleet.count = read.count;
	for (int32 i = 0; i < read.count; i++)
		fleet.cars[i] = read.cars[i];
	return true;
}

} // namespace Owned

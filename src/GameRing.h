#pragma once
// Fixes the game's own ring under the ball on maps with raised floors.
//
// The game draws a ring on the floor under the ball, with a band inside it that shrinks as the ball goes up.
// It measures the ball's height from ground level, so on a raised platform the band always looks like the
// ball is at the ceiling. The ring's material has a setting called "Altitude". This file finds that material
// and puts the ball's real height above the floor into it, so the game draws its own ring correctly.
// Same idea as True Ball Height Indicator by CinderBlock.
//
// BakkesMod's toolkit can't do this, so this file reads the game's memory directly and calls two of the
// game's own functions. Game memory can change with any update, so nothing here is trusted: every address is
// checked before it is read, every object is checked by name before it is used, and every step runs inside a
// guard that turns a bad read into a "no" in place of a crash.

namespace gamering
{
	// The game's numbers for the names this needs. The plugin looks them up through BakkesMod.
	struct Names
	{
		int groundDecal = 0;                 // the ring's slot among the ball's effects
		int altitude = 0;                    // the material setting that holds the ball's height
		int decalComponent = 0;              // kind of object the ring is
		int materialInstanceConstant = 0;    // kind of object its material is
		int function = 0;                    // kind of object a game function is
		int setScalarParameterValue = 0;     // the game function that changes a material setting
		int trace = 0;                       // the game function that finds what is under a spot

		// The names needed to change the ring. "trace" is extra: without it the floor has to be guessed.
		bool Complete() const
		{
			return groundDecal > 0 && altitude > 0 && decalComponent > 0 && materialInstanceConstant > 0 &&
			       function > 0 && setScalarParameterValue > 0;
		}
	};

	enum class Find
	{
		Ok,
		NoEffects,     // the ball's list of effects is missing or doesn't look like a list
		NoRing,        // none of the ball's effects is the floor ring
		NotADecal,     // the ring slot holds something unexpected
		NoMaterial,    // the ring has no material, or not the kind expected
	};

	// What the ball's effects looked like, for the log when something doesn't match.
	struct Seen
	{
		int effects = 0;        // how many effects the ball has
		int names[8] = {};      // the first few effect names, as game name numbers
	};

	// Finds the floor ring's material from the ball's effects object. "material" is only set on Find::Ok.
	Find FindRingMaterial(void* ballEffects, const Names& names, void*& material, Seen& seen);

	// Finds a game function by name on an object (looking through its kind and the kinds it is built on).
	// Null if it isn't there.
	void* FindFunction(void* object, int functionName, const Names& names);

	// Puts a height into the ring's material. False if the game's function table doesn't look right or the
	// call went wrong.
	bool SetAltitude(void* material, void* setFunction, const Names& names, float altitude);

	// True if the trace function is the one this file knows how to call.
	bool CanTrace(void* traceFunction);

	enum class Floor { Found, Nothing, Failed };

	// Looks straight down from a spot for the floor. "ball" is the object the look is done from, and it is
	// not counted as floor itself. Only level geometry counts, not cars or other moving things.
	Floor FindFloor(void* ball, void* traceFunction, float x, float y, float z, float& floorZ);

	// How many times a guard has caught a bad read or a bad call since the plugin loaded. Any rise means
	// the game's memory isn't laid out the way this file expects.
	int Faults();

	const char* Describe(Find find);

	// Reads one 8-byte value out of an object, for writing down what the game's memory looked like when
	// something didn't match. False if it can't be read.
	bool Peek(void* object, unsigned int offset, unsigned long long& value);

#ifndef _WIN32
	// For the checks that run outside the game: the address range that counts as "inside the game".
	void SetGameRangeForTest(const void* begin, const void* end);
#endif
}

#include "GameRing.h"

#include <cstddef>
#include <cstdint>
#include <cstring>

#ifdef _WIN32
#include <windows.h>
#endif

namespace gamering
{
	namespace
	{
		// Where things sit inside the game's objects. These come from how the game is built and can move
		// with a game update, which is why everything read through them is checked before it is used.
		const size_t kObjectName = 0x48;        // any object: its name
		const size_t kObjectKind = 0x50;        // any object: what kind of object it is
		const size_t kFieldNext = 0x60;         // a function or setting: the next one in its kind's list
		const size_t kKindParent = 0x80;        // a kind: the kind it is built on
		const size_t kKindFirstField = 0x88;    // a kind: the first function or setting in its list
		const size_t kFunctionNative = 0x138;   // a function: its number in the game's table of built-in functions
		const size_t kEffectsList = 0x278;      // the ball's effects object: its list of effects
		const size_t kEffectSize = 0x110;       // one effect in that list
		const size_t kEffectObject = 0x30;      // an effect: the object it shows
		const size_t kDecalMaterial = 0x260;    // a decal: its material
		const int kCallSlot = 67;               // every object: where "call a game function" sits in its function table
		const int kTraceNative = 277;           // the trace function's number in the built-in table

		int gFaults = 0;

#ifndef _WIN32
		const void* gTestBegin = nullptr;
		const void* gTestEnd = nullptr;
#endif

		// An address worth even trying to read: not near zero, and not in the half of memory programs can't use.
		bool Readable(const void* p)
		{
			const uintptr_t a = (uintptr_t)p;
			return a >= 0x10000 && a < 0x00007FFFFFFF0000ull;
		}

		// An address that could be a game object: readable, and lined up the way every game object is.
		bool Plausible(const void* p)
		{
			return Readable(p) && ((uintptr_t)p & 7) == 0;
		}

		// Copies bytes out of game memory. False if the memory can't be read.
		bool Read(const void* from, void* to, size_t size)
		{
			if (!Readable(from)) return false;
#ifdef _WIN32
			__try
			{
				memcpy(to, from, size);
				return true;
			}
			__except (EXCEPTION_EXECUTE_HANDLER)
			{
				++gFaults;
				return false;
			}
#else
			memcpy(to, from, size);
			return true;
#endif
		}

		void* ReadPointer(const void* object, size_t offset)
		{
			void* value = nullptr;
			if (!Plausible(object) || !Read((const char*)object + offset, &value, sizeof(value))) return nullptr;
			return Plausible(value) ? value : nullptr;
		}

		bool ReadInt(const void* object, size_t offset, int& value)
		{
			return Read((const char*)object + offset, &value, sizeof(value));
		}

		int NameOf(const void* object)
		{
			int name = 0;
			return ReadInt(object, kObjectName, name) ? name : 0;
		}

		// Is the object of this kind, or of a kind built on it?
		bool IsKind(const void* object, int kindName)
		{
			const void* kind = ReadPointer(object, kObjectKind);
			for (int depth = 0; kind && depth < 32; ++depth)
			{
				if (NameOf(kind) == kindName) return true;
				kind = ReadPointer(kind, kKindParent);
			}
			return false;
		}

		// Is the address inside the game's own program file in memory? The game's function tables and
		// functions all live there, so anything outside it is not what it should be.
		bool InsideGame(const void* p)
		{
#ifdef _WIN32
			static uintptr_t begin = 0, end = 0;
			if (!begin)
			{
				const HMODULE game = GetModuleHandleW(nullptr);
				if (!game) return false;
				const IMAGE_DOS_HEADER* dos = (const IMAGE_DOS_HEADER*)game;
				if (dos->e_magic != IMAGE_DOS_SIGNATURE) return false;
				const IMAGE_NT_HEADERS* nt = (const IMAGE_NT_HEADERS*)((const char*)game + dos->e_lfanew);
				if (nt->Signature != IMAGE_NT_SIGNATURE) return false;
				begin = (uintptr_t)game;
				end = begin + nt->OptionalHeader.SizeOfImage;
			}
			return (uintptr_t)p >= begin && (uintptr_t)p < end;
#else
			return p >= gTestBegin && p < gTestEnd;
#endif
		}

		typedef void (*CallFunction)(void* object, void* function, void* arguments, void* result);

		// Calls a game function on an object, the way the game's own scripts do. False if the object's
		// function table doesn't look right, or the call blew up.
		bool Call(void* object, void* function, void* arguments)
		{
			void** table = (void**)ReadPointer(object, 0);
			if (!table || !InsideGame(table)) return false;
			void* target = nullptr;   // a function's address, which needn't be lined up the way an object is
			if (!Read((const char*)table + sizeof(void*) * kCallSlot, &target, sizeof(target))) return false;
			if (!target || !InsideGame(target)) return false;
#ifdef _WIN32
			__try
			{
				((CallFunction)target)(object, function, arguments, nullptr);
				return true;
			}
			__except (EXCEPTION_EXECUTE_HANDLER)
			{
				++gFaults;
				return false;
			}
#else
			((CallFunction)target)(object, function, arguments, nullptr);
			return true;
#endif
		}

		// Writes a small number into game memory. False if it can't be written.
		bool WriteShort(void* object, size_t offset, unsigned short value)
		{
			if (!Plausible(object)) return false;
			void* at = (char*)object + offset;
#ifdef _WIN32
			__try
			{
				memcpy(at, &value, sizeof(value));
				return true;
			}
			__except (EXCEPTION_EXECUTE_HANDLER)
			{
				++gFaults;
				return false;
			}
#else
			memcpy(at, &value, sizeof(value));
			return true;
#endif
		}
	}

	int Faults() { return gFaults; }

	bool Peek(void* object, unsigned int offset, unsigned long long& value)
	{
		return Plausible(object) && Read((const char*)object + offset, &value, sizeof(value));
	}

#ifndef _WIN32
	void SetGameRangeForTest(const void* begin, const void* end) { gTestBegin = begin; gTestEnd = end; }
#endif

	const char* Describe(Find find)
	{
		switch (find)
		{
		case Find::Ok: return "found the ring";
		case Find::NoEffects: return "the ball's effects list isn't where it is expected";
		case Find::NoRing: return "the ball has no floor ring effect";
		case Find::NotADecal: return "the floor ring isn't the kind of object expected";
		case Find::NoMaterial: return "the floor ring's material isn't where it is expected";
		}
		return "unknown";
	}

	Find FindRingMaterial(void* ballEffects, const Names& names, void*& material, Seen& seen)
	{
		material = nullptr;
		seen = Seen();
		// The list is three things in a row: where it starts, how many it holds, how many it has room for.
		const char* list = (const char*)ReadPointer(ballEffects, kEffectsList);
		int count = 0, room = 0;
		if (!list || !ReadInt(ballEffects, kEffectsList + 8, count) || !ReadInt(ballEffects, kEffectsList + 12, room))
			return Find::NoEffects;
		if (count < 1 || count > 64 || room < count || room > 4096) return Find::NoEffects;
		seen.effects = count;

		for (int i = 0; i < count; ++i)
		{
			const char* effect = list + (size_t)i * kEffectSize;
			int name = 0;
			if (!ReadInt(effect, 0, name)) return Find::NoEffects;
			if (i < 8) seen.names[i] = name;
			if (name != names.groundDecal) continue;

			void* decal = ReadPointer(effect, kEffectObject);
			if (!decal || !IsKind(decal, names.decalComponent)) return Find::NotADecal;
			void* found = ReadPointer(decal, kDecalMaterial);
			if (!found || !IsKind(found, names.materialInstanceConstant)) return Find::NoMaterial;
			material = found;
			return Find::Ok;
		}
		return Find::NoRing;
	}

	void* FindFunction(void* object, int functionName, const Names& names)
	{
		if (functionName <= 0 || names.function <= 0) return nullptr;
		void* kind = ReadPointer(object, kObjectKind);
		for (int depth = 0; kind && depth < 32; ++depth)
		{
			void* field = ReadPointer(kind, kKindFirstField);
			for (int step = 0; field && step < 20000; ++step)
			{
				if (NameOf(field) == functionName)
				{
					// Settings can share a name with a function, so make sure this one is a function.
					const void* fieldKind = ReadPointer(field, kObjectKind);
					if (fieldKind && NameOf(fieldKind) == names.function) return field;
				}
				field = ReadPointer(field, kFieldNext);
			}
			kind = ReadPointer(kind, kKindParent);
		}
		return nullptr;
	}

	bool SetAltitude(void* material, void* setFunction, const Names& names, float altitude)
	{
		if (!material || !setFunction) return false;
		// Check again right before the call: the material could have been replaced since it was found.
		if (!IsKind(material, names.materialInstanceConstant)) return false;
		if (NameOf(setFunction) != names.setScalarParameterValue) return false;

		// What the game function takes: the setting's name (a name number and a copy number), then the value.
		struct Arguments { int name; int nameCopy; float value; int unused; } arguments = { names.altitude, 0, altitude, 0 };
		return Call(material, setFunction, &arguments);
	}

	bool CanTrace(void* traceFunction)
	{
		unsigned short native = 0;
		return traceFunction && Read((const char*)traceFunction + kFunctionNative, &native, sizeof(native)) && native == kTraceNative;
	}

	Floor FindFloor(void* ball, void* traceFunction, float x, float y, float z, float& floorZ)
	{
		if (!ball || !CanTrace(traceFunction)) return Floor::Failed;

		// What the game's trace function takes and hands back, in the order and at the spots it expects.
#pragma pack(push, 4)
		struct Arguments
		{
			float hit[3];          // 0x00  out: where the line hit
			float hitNormal[3];    // 0x0C  out: which way the surface faces
			float end[3];          // 0x18  where the line ends
			float start[3];        // 0x24  where the line starts
			unsigned int actors;   // 0x30  1 = also hit cars and other moving things
			float extent[3];       // 0x34  thickness of the line (zero = a thin line)
			char hitInfo[0x28];    // 0x40  out: details about what was hit
			int flags;             // 0x68
			int unused;            // 0x6C
			void* hitObject;       // 0x70  out: what was hit, null for nothing
			char spare[0x88];      // room to spare, in case the game writes more than expected
		};
#pragma pack(pop)
		static_assert(offsetof(Arguments, extent) == 0x34 && offsetof(Arguments, hitInfo) == 0x40 &&
		              offsetof(Arguments, flags) == 0x68 && offsetof(Arguments, hitObject) == 0x70, "trace arguments are laid out wrong");

		Arguments arguments;
		memset(&arguments, 0, sizeof(arguments));
		arguments.hit[0] = x; arguments.hit[1] = y; arguments.hit[2] = z;
		arguments.start[0] = x; arguments.start[1] = y; arguments.start[2] = z;
		arguments.end[0] = x; arguments.end[1] = y; arguments.end[2] = z - 100000.f;

		// The game only lets scripts call this function through its table of built-in functions. Calling it
		// from outside works when its number in that table is set aside for the length of the call.
		if (!WriteShort(traceFunction, kFunctionNative, 0)) return Floor::Failed;
		const bool called = Call(ball, traceFunction, &arguments);
		WriteShort(traceFunction, kFunctionNative, (unsigned short)kTraceNative);
		if (!called) return Floor::Failed;

		if (!arguments.hitObject && arguments.hit[2] == z) return Floor::Nothing;
		if (!(arguments.hit[2] <= z) || arguments.hit[2] < z - 100000.f) return Floor::Nothing;
		floorZ = arguments.hit[2];
		return Floor::Found;
	}
}

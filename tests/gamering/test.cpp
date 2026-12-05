// Checks the game ring fix without the game. It builds stand-ins for the game's objects in plain memory,
// laid out the way the fix expects, and makes sure the fix finds the right things, calls the right function
// with the right numbers, and says no (without crashing) when anything looks off.
#include "../../src/GameRing.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

namespace
{
	int failures = 0;
	void Check(bool ok, const std::string& what)
	{
		if (!ok) { ++failures; std::printf("  FAIL: %s\n", what.c_str()); }
	}

	// A block of zeroed memory lined up like a game object.
	struct Block
	{
		std::vector<uint64_t> words;
		explicit Block(size_t bytes) : words((bytes + 7) / 8, 0) {}
		char* at(size_t offset = 0) { return (char*)words.data() + offset; }
		void* ptr() { return words.data(); }
		void setPtr(size_t offset, void* value) { memcpy(at(offset), &value, sizeof(value)); }
		void setInt(size_t offset, int value) { memcpy(at(offset), &value, sizeof(value)); }
		void setShort(size_t offset, unsigned short value) { memcpy(at(offset), &value, sizeof(value)); }
		unsigned short getShort(size_t offset) { unsigned short v; memcpy(&v, at(offset), sizeof(v)); return v; }
	};

	// Name numbers, standing in for the game's.
	enum { NGroundDecal = 101, NAltitude, NDecalComponent, NMaterial, NFunction, NSetScalar, NTrace,
	       NPrimitive, NMaterialBase, NBallKind, NActorKind, NOther, NGlow, NTrail, NProperty };

	gamering::Names TestNames()
	{
		gamering::Names n;
		n.groundDecal = NGroundDecal; n.altitude = NAltitude; n.decalComponent = NDecalComponent;
		n.materialInstanceConstant = NMaterial; n.function = NFunction; n.setScalarParameterValue = NSetScalar; n.trace = NTrace;
		return n;
	}

	std::vector<std::unique_ptr<Block>> keep;
	Block& Make(size_t bytes) { keep.push_back(std::make_unique<Block>(bytes)); return *keep.back(); }

	// A "kind" of object, optionally built on another kind.
	Block& Kind(int name, Block* parent)
	{
		Block& k = Make(0x140);
		k.setInt(0x48, name);
		if (parent) k.setPtr(0x80, parent->ptr());
		return k;
	}

	// A function or setting in a kind's list. Put it at the front of the list.
	Block& Field(Block& owner, int name, Block& fieldKind)
	{
		Block& f = Make(0x160);
		f.setInt(0x48, name);
		f.setPtr(0x50, fieldKind.ptr());
		void* first; memcpy(&first, owner.at(0x88), sizeof(first));
		f.setPtr(0x60, first);
		owner.setPtr(0x88, f.ptr());
		return f;
	}

	// What the stand-in "call a game function" saw.
	struct CallLog
	{
		int calls = 0;
		void* object = nullptr; void* function = nullptr;
		int name = 0, nameCopy = 0; float value = 0.f;
		float start[3] = {}, end[3] = {};
		unsigned int actors = 99;
		unsigned short nativeDuringCall = 99;
	} callLog;
	float traceHitZ = 0.f;
	bool traceHits = true;

	void FakeCall(void* object, void* function, void* arguments, void*)
	{
		++callLog.calls;
		callLog.object = object;
		callLog.function = function;
		int functionName; memcpy(&functionName, (char*)function + 0x48, sizeof(functionName));
		if (functionName == NSetScalar)
		{
			memcpy(&callLog.name, arguments, 4);
			memcpy(&callLog.nameCopy, (char*)arguments + 4, 4);
			memcpy(&callLog.value, (char*)arguments + 8, 4);
		}
		else if (functionName == NTrace)
		{
			memcpy(&callLog.nativeDuringCall, (char*)function + 0x138, 2);
			memcpy(callLog.end, (char*)arguments + 0x18, 12);
			memcpy(callLog.start, (char*)arguments + 0x24, 12);
			memcpy(&callLog.actors, (char*)arguments + 0x30, 4);
			if (traceHits)
			{
				memcpy((char*)arguments + 8, &traceHitZ, 4);                 // the Z of where it hit
				void* something = arguments; memcpy((char*)arguments + 0x70, &something, sizeof(something));
			}
		}
	}

	std::vector<void*> table(96, nullptr);
}

int main()
{
	const gamering::Names names = TestNames();
	table[67] = (void*)&FakeCall;
	gamering::SetGameRangeForTest((void*)1, (void*)UINTPTR_MAX);

	// The kinds of object involved.
	Block& functionKind = Kind(NFunction, nullptr);
	Block& propertyKind = Kind(NProperty, nullptr);
	Block& materialBase = Kind(NMaterialBase, nullptr);
	Block& materialKind = Kind(NMaterial, &materialBase);
	Block& primitive = Kind(NPrimitive, nullptr);
	Block& decalKind = Kind(NDecalComponent, &primitive);
	Block& actorKind = Kind(NActorKind, nullptr);
	Block& ballKind = Kind(NBallKind, &actorKind);

	// Functions. The set-value function sits on the material's base kind behind a setting of the same name,
	// and the trace function sits on the actor kind.
	Block& setFn = Field(materialBase, NSetScalar, functionKind);
	Field(materialBase, NSetScalar, propertyKind);
	Field(materialKind, NOther, functionKind);
	Block& traceFn = Field(actorKind, NTrace, functionKind);
	traceFn.setShort(0x138, 277);

	// The ring's material, the ring, the ball's effects and the ball.
	Block& material = Make(0x300);
	material.setPtr(0, table.data());
	material.setPtr(0x50, materialKind.ptr());
	Block& decal = Make(0x300);
	decal.setPtr(0x50, decalKind.ptr());
	decal.setPtr(0x260, material.ptr());
	Block& effects = Make(0x110 * 4);
	effects.setInt(0x110 * 0, NGlow);
	effects.setInt(0x110 * 1, NTrail);
	effects.setInt(0x110 * 2, NGroundDecal);
	effects.setPtr(0x110 * 2 + 0x30, decal.ptr());
	Block& fx = Make(0x400);
	fx.setPtr(0x278, effects.ptr());
	fx.setInt(0x280, 3);
	fx.setInt(0x284, 4);
	Block& ball = Make(0x800);
	ball.setPtr(0, table.data());
	ball.setPtr(0x50, ballKind.ptr());

	// --- finding the ring ---
	void* found = nullptr;
	gamering::Seen seen;
	Check(gamering::FindRingMaterial(fx.ptr(), names, found, seen) == gamering::Find::Ok && found == material.ptr(), "finds the ring's material");
	Check(seen.effects == 3 && seen.names[0] == NGlow && seen.names[1] == NTrail, "reports the effects it saw");

	fx.setInt(0x280, 5000);
	Check(gamering::FindRingMaterial(fx.ptr(), names, found, seen) == gamering::Find::NoEffects && !found, "a list of 5000 effects is not believed");
	fx.setInt(0x280, 3);
	fx.setPtr(0x278, nullptr);
	Check(gamering::FindRingMaterial(fx.ptr(), names, found, seen) == gamering::Find::NoEffects, "no list, no ring");
	fx.setPtr(0x278, effects.ptr());

	effects.setInt(0x110 * 2, NOther);
	Check(gamering::FindRingMaterial(fx.ptr(), names, found, seen) == gamering::Find::NoRing, "no ring among the effects");
	effects.setInt(0x110 * 2, NGroundDecal);

	decal.setPtr(0x50, materialKind.ptr());
	Check(gamering::FindRingMaterial(fx.ptr(), names, found, seen) == gamering::Find::NotADecal, "the ring slot holding the wrong kind of object is refused");
	decal.setPtr(0x50, decalKind.ptr());

	material.setPtr(0x50, decalKind.ptr());
	Check(gamering::FindRingMaterial(fx.ptr(), names, found, seen) == gamering::Find::NoMaterial && !found, "a material of the wrong kind is refused");
	material.setPtr(0x50, materialKind.ptr());
	decal.setPtr(0x260, (void*)0x1234567);
	Check(gamering::FindRingMaterial(fx.ptr(), names, found, seen) == gamering::Find::NoMaterial, "a nonsense material address is refused");
	decal.setPtr(0x260, material.ptr());

	Check(gamering::FindRingMaterial(nullptr, names, found, seen) == gamering::Find::NoEffects, "no effects object at all");
	Check(gamering::FindRingMaterial((void*)0x30, names, found, seen) == gamering::Find::NoEffects, "an address near zero is not read");

	// --- finding functions ---
	Check(gamering::FindFunction(material.ptr(), NSetScalar, names) == setFn.ptr(), "finds the set-value function on a parent kind, past a setting with the same name");
	Check(gamering::FindFunction(ball.ptr(), NTrace, names) == traceFn.ptr(), "finds the trace function");
	Check(gamering::FindFunction(ball.ptr(), NSetScalar, names) == nullptr, "a function the object doesn't have isn't found");
	Check(gamering::FindFunction(nullptr, NTrace, names) == nullptr, "no object, no function");

	// --- setting the height ---
	callLog = CallLog();
	Check(gamering::SetAltitude(material.ptr(), setFn.ptr(), names, 412.5f), "sets the height");
	Check(callLog.calls == 1 && callLog.object == material.ptr() && callLog.function == setFn.ptr(), "calls the game function on the material");
	Check(callLog.name == NAltitude && callLog.nameCopy == 0 && callLog.value == 412.5f, "passes the Altitude name and the height");

	callLog = CallLog();
	Check(!gamering::SetAltitude(decal.ptr(), setFn.ptr(), names, 1.f) && callLog.calls == 0, "won't set a height on something that isn't the material");
	Check(!gamering::SetAltitude(material.ptr(), traceFn.ptr(), names, 1.f) && callLog.calls == 0, "won't call a different function to set the height");
	Check(!gamering::SetAltitude(nullptr, setFn.ptr(), names, 1.f) && callLog.calls == 0, "no material, no call");

	gamering::SetGameRangeForTest((void*)1, (void*)2);
	Check(!gamering::SetAltitude(material.ptr(), setFn.ptr(), names, 1.f) && callLog.calls == 0, "a function table outside the game is not called");
	gamering::SetGameRangeForTest((void*)1, (void*)UINTPTR_MAX);
	table[67] = nullptr;
	Check(!gamering::SetAltitude(material.ptr(), setFn.ptr(), names, 1.f) && callLog.calls == 0, "an empty slot in the function table is not called");
	table[67] = (void*)&FakeCall;

	// --- finding the floor ---
	Check(gamering::CanTrace(traceFn.ptr()), "recognises the trace function");
	callLog = CallLog();
	traceHits = true; traceHitZ = 1200.f;
	float floorZ = -1.f;
	Check(gamering::FindFloor(ball.ptr(), traceFn.ptr(), 10.f, 20.f, 1500.f, floorZ) == gamering::Floor::Found && floorZ == 1200.f, "finds the floor under the ball");
	Check(callLog.calls == 1 && callLog.object == ball.ptr() && callLog.function == traceFn.ptr(), "the look down is done from the ball");
	Check(callLog.start[0] == 10.f && callLog.start[1] == 20.f && callLog.start[2] == 1500.f, "starts at the ball");
	Check(callLog.end[0] == 10.f && callLog.end[1] == 20.f && callLog.end[2] == 1500.f - 100000.f, "ends far below the ball");
	Check(callLog.actors == 0, "cars and other moving things don't count as floor");
	Check(callLog.nativeDuringCall == 0 && traceFn.getShort(0x138) == 277, "the built-in number is set aside during the call and put back after");

	traceHits = false;
	Check(gamering::FindFloor(ball.ptr(), traceFn.ptr(), 0.f, 0.f, 300.f, floorZ) == gamering::Floor::Nothing, "nothing under the ball");
	Check(traceFn.getShort(0x138) == 277, "the built-in number is put back after a miss too");

	traceHits = true; traceHitZ = 900.f;
	Check(gamering::FindFloor(ball.ptr(), traceFn.ptr(), 0.f, 0.f, 300.f, floorZ) == gamering::Floor::Nothing, "a floor above the ball is not believed");

	traceFn.setShort(0x138, 300);
	callLog = CallLog();
	Check(!gamering::CanTrace(traceFn.ptr()), "a trace function with a different built-in number is not trusted");
	Check(gamering::FindFloor(ball.ptr(), traceFn.ptr(), 0.f, 0.f, 300.f, floorZ) == gamering::Floor::Failed && callLog.calls == 0 && traceFn.getShort(0x138) == 300,
		"and it is neither called nor changed");
	traceFn.setShort(0x138, 277);

	Check(gamering::Names().Complete() == false && names.Complete(), "knows when it has all the names");
	Check(gamering::Faults() == 0, "no guard went off");

	if (failures) { std::printf("\n%d check(s) failed\n", failures); return 1; }
	std::printf("game ring checks passed\n");
	return 0;
}

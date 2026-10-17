#pragma once

#include "Packages/Core/UObject.h"

class NParticleFX
{
public:
	static void RegisterFunctions();

	static void NumParticles(UObject* Self, int& ReturnValue);
	static void AddParticle(UObject* Self, int Id, const vec3& Loc, BitfieldBool& ReturnValue);
	static void RecomputeDeltas(UObject* Self, int Id, BitfieldBool& ReturnValue);
};

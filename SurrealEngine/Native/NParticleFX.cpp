
#include "Precomp.h"
#include "NParticleFX.h"
#include "Packages/Engine/Actors/UParticleFX.h"
#include "VM/NativeFunc.h"

void NParticleFX::RegisterFunctions()
{
	// GetParticleParams/SetParticleParams (433/434) take a ParticleParams struct. No HP2 script calls them.
	RegisterVMNativeFunc_1("ParticleFX", "NumParticles", &NParticleFX::NumParticles, 431);
	RegisterVMNativeFunc_3("ParticleFX", "AddParticle", &NParticleFX::AddParticle, 432);
	RegisterVMNativeFunc_2("ParticleFX", "RecomputeDeltas", &NParticleFX::RecomputeDeltas, 435);
}

void NParticleFX::NumParticles(UObject* Self, int& ReturnValue)
{
	ReturnValue = (int)UObject::Cast<UParticleFX>(Self)->Particles.size();
}

void NParticleFX::AddParticle(UObject* Self, int Id, const vec3& Loc, BitfieldBool& ReturnValue)
{
	ReturnValue = UObject::Cast<UParticleFX>(Self)->AddParticle(Id, Loc);
}

void NParticleFX::RecomputeDeltas(UObject* Self, int Id, BitfieldBool& ReturnValue)
{
	ReturnValue = UObject::Cast<UParticleFX>(Self)->RecomputeDeltas(Id);
}

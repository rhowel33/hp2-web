#pragma once

#include "UActor.h"

class UTexture;

// HP2's particle system (Engine.ParticleFX, DrawType DT_Particles). The script class only holds parameters: the
// original engine emitted, moved and drew the particles natively. This is a reimplementation from the parameter
// names and the values the game's effects use, so the motion is close to the original rather than exact.
class UParticleFX : public UActor
{
public:
	using UActor::UActor;

	enum EParticlePrimitive : uint8_t
	{
		PPRIM_Line,
		PPRIM_Billboard,
		PPRIM_Liquid,
		PPRIM_Shard,
		PPRIM_TriTube
	};

	struct Particle
	{
		vec3 Position; // World space, or relative to the system with bSystemRelative
		vec3 Velocity;
		float Age = 0.0f;
		float Lifetime = 1.0f;
		vec3 ColorStart, ColorEnd; // 0..1
		float AlphaStart = 1.0f, AlphaEnd = 0.0f;
		float Width = 1.0f, Length = 1.0f, EndScale = 1.0f;
		float SpinRate = 0.0f, Spin = 0.0f;
		float ChaosTimer = 0.0f;
		vec3 ShardAxis = vec3(0.0f, 0.0f, 1.0f);
		UTexture* Texture = nullptr;

		// Current values, updated every tick
		vec3 Color;
		float Alpha = 1.0f;
		float CurWidth = 1.0f, CurLength = 1.0f;
	};

	void Tick(float elapsed) override;

	vec3 GetParticleWorldPosition(const Particle& p);
	uint8_t RenderPrimitive();
	int AddParticleAt(const vec3& location);

	Array<Particle> Particles;

private:
	void UpdateParticles(float elapsed);
	void EmitParticles(float elapsed);
	void InitParticle(Particle& p, const vec3& location, bool atLocation);
	float Random();

	bool Primed = false;
	uint32_t RandomSeed = 0x2545F491;
};

#pragma once

#include "UActor.h"

class UTexture;

// HP2's particle system (Engine.ParticleFX, DrawType DT_Particles). The script class only holds parameters; the
// original Engine.dll emitted, moved and faded the particles natively (AParticleFX::Update, EmitParticles,
// UpdateParticles, UParticle::Update). This follows the behaviour of those functions.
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
		vec3 OldPosition = vec3(0.0f);
		vec3 Position = vec3(0.0f); // World space
		vec3 Velocity = vec3(0.0f);
		float Age = 0.0f;
		float Lifetime = 0.0f; // 0 = lives until removed
		float Alpha = 1.0f, AlphaFull = 1.0f, AlphaDelta = 0.0f;
		vec3 Color = vec3(1.0f), ColorDelta = vec3(0.0f); // 0..1
		float CurWidth = 0.0f, WidthFull = 0.0f, WidthDelta = 0.0f;
		float CurLength = 0.0f, LengthFull = 0.0f, LengthDelta = 0.0f;
		float DripTime = 0.0f; // While > 0 the particle hangs where it is and only grows
		float ChaosTimer = 0.0f;
		float Spin = 0.0f, SpinRate = 0.0f;
		int Id = -1;
		vec3 ShardAxis = vec3(0.0f, 0.0f, 1.0f);
		UTexture* Texture = nullptr;
	};

	void Tick(float elapsed) override;

	vec3 GetParticleWorldPosition(const Particle& p) { return p.Position; }
	uint8_t RenderPrimitive();

	// Script AddParticle(Id, Loc) and RecomputeDeltas(Id)
	bool AddParticle(int id, const vec3& location);
	bool RecomputeDeltas(int id);

	Array<Particle> Particles;

private:
	struct Params
	{
		float SourceWidth, SourceHeight, SourceDepth;
		float AngularSpreadWidth, AngularSpreadHeight;
		float Speed, Lifetime;
		vec3 ColorStart, ColorEnd; // 0..255
		float AlphaStart, AlphaEnd;
		float SizeWidth, SizeLength, SizeEndScale;
		float SpinRate, DripTime;
	};

	void InitExecution();
	bool Update(float elapsed);
	void UpdateParticles(float elapsed);
	void EmitParticles(float elapsed);
	bool UpdateParticle(Particle& p, const vec3& gravity, float dampingFactor, const vec3& wind, float elapsed);
	void GetParams(Params& params);
	void InitParticleAppearance(Particle& p, const Params& params);
	float MaxLifetime();
	vec3 GetGravity();
	UTexture* PickTexture();
	float Random();

	bool Initialized = false;
	uint32_t RandomSeed = 0x2545F491;
};

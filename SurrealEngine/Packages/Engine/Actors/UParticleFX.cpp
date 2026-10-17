
#include "Precomp.h"
#include "UParticleFX.h"
#include "Packages/Engine/Actors/Info/UZoneInfo.h"
#include "Packages/Engine/Resources/Textures/UTexture.h"
#include "Packages/Engine/Resources/UPalette.h"
#include "Math/coords.h"
#include "Engine.h"

namespace
{
	struct FloatParams
	{
		float Base;
		float Rand;
	};

	struct ColorParams
	{
		uint8_t Base[4]; // R, G, B, A
		uint8_t Rand[4];
	};

	// ParticleFX is a script class, so its properties are found by name once
	struct ParticleOffsets
	{
		bool Loaded = false;
		PropertyDataOffset ParticlesPerSec, SourceWidth, SourceHeight, SourceDepth, AngularSpreadWidth, AngularSpreadHeight;
		PropertyDataOffset bPrime, Speed, Lifetime, ColorStart, ColorEnd, AlphaStart, AlphaEnd, SizeWidth, SizeLength, SizeEndScale, SpinRate;
		PropertyDataOffset bUpdate, bVelocityRelative, bSystemRelative, AlphaDelay, ColorDelay, SizeDelay, AlphaGrowPeriod, SizeGrowPeriod;
		PropertyDataOffset Chaos, ChaosDelay, Attraction, Damping, Distribution, GravityModifier, Gravity, ParticlesAlive, ParticlesMax;
		PropertyDataOffset Textures, ColorPalette, EmissionResidue, Age, ParticlesEmitted, bEmit, RenderPrimitive;
	};

	ParticleOffsets& GetOffsets(UObject* obj)
	{
		static ParticleOffsets o;
		if (!o.Loaded)
		{
			auto get = [&](const char* name) { return obj->GetPropertyDataOffset(name); };
			o.ParticlesPerSec = get("ParticlesPerSec"); o.SourceWidth = get("SourceWidth"); o.SourceHeight = get("SourceHeight"); o.SourceDepth = get("SourceDepth");
			o.AngularSpreadWidth = get("AngularSpreadWidth"); o.AngularSpreadHeight = get("AngularSpreadHeight"); o.bPrime = get("bPrime");
			o.Speed = get("Speed"); o.Lifetime = get("Lifetime"); o.ColorStart = get("ColorStart"); o.ColorEnd = get("ColorEnd");
			o.AlphaStart = get("AlphaStart"); o.AlphaEnd = get("AlphaEnd"); o.SizeWidth = get("SizeWidth"); o.SizeLength = get("SizeLength");
			o.SizeEndScale = get("SizeEndScale"); o.SpinRate = get("SpinRate"); o.bUpdate = get("bUpdate"); o.bVelocityRelative = get("bVelocityRelative");
			o.bSystemRelative = get("bSystemRelative"); o.AlphaDelay = get("AlphaDelay"); o.ColorDelay = get("ColorDelay"); o.SizeDelay = get("SizeDelay");
			o.AlphaGrowPeriod = get("AlphaGrowPeriod"); o.SizeGrowPeriod = get("SizeGrowPeriod"); o.Chaos = get("Chaos"); o.ChaosDelay = get("ChaosDelay");
			o.Attraction = get("Attraction"); o.Damping = get("Damping"); o.Distribution = get("Distribution"); o.GravityModifier = get("GravityModifier");
			o.Gravity = get("Gravity"); o.ParticlesAlive = get("ParticlesAlive"); o.ParticlesMax = get("ParticlesMax"); o.Textures = get("Textures");
			o.ColorPalette = get("ColorPalette"); o.EmissionResidue = get("EmissionResidue"); o.Age = get("Age"); o.ParticlesEmitted = get("ParticlesEmitted");
			o.bEmit = get("bEmit");
			o.RenderPrimitive = get("RenderPrimitive");
			o.Loaded = true;
		}
		return o;
	}

}

float UParticleFX::Random()
{
	// xorshift: cheap, and the same sequence on every platform
	RandomSeed ^= RandomSeed << 13;
	RandomSeed ^= RandomSeed >> 17;
	RandomSeed ^= RandomSeed << 5;
	return (RandomSeed & 0xffffff) * (1.0f / 16777216.0f);
}

uint8_t UParticleFX::RenderPrimitive()
{
	ParticleOffsets& o = GetOffsets(this);
	return o.RenderPrimitive.DataOffset != ~(size_t)0 ? Value<uint8_t>(o.RenderPrimitive) : (uint8_t)PPRIM_Billboard;
}

vec3 UParticleFX::GetParticleWorldPosition(const Particle& p)
{
	ParticleOffsets& o = GetOffsets(this);
	if (o.bSystemRelative.DataOffset != ~(size_t)0 && BoolValue(o.bSystemRelative))
		return Location() + p.Position;
	return p.Position;
}

void UParticleFX::InitParticle(Particle& p, const vec3& location, bool atLocation)
{
	ParticleOffsets& o = GetOffsets(this);
	auto range = [&](PropertyDataOffset offset, float fallback) -> float
	{
		if (offset.DataOffset == ~(size_t)0)
			return fallback;
		const FloatParams& f = Value<FloatParams>(offset);
		return f.Base + f.Rand * Random();
	};

	mat4 rot = Coords::Rotation(Rotation()).ToMatrix();
	vec3 forward(rot[0], rot[1], rot[2]), right(rot[4], rot[5], rot[6]), up(rot[8], rot[9], rot[10]);

	// Where in the emission volume (depth along the system's facing, width to the side, height up)
	vec3 pos = location;
	if (!atLocation)
	{
		uint8_t distribution = o.Distribution.DataOffset != ~(size_t)0 ? Value<uint8_t>(o.Distribution) : 0;
		if (distribution == 2 && Owner()) // DIST_OwnerMesh: around the owner
		{
			float radius = Owner()->CollisionRadius();
			float height = Owner()->CollisionHeight();
			pos = Owner()->Location() + vec3((Random() * 2.0f - 1.0f) * radius, (Random() * 2.0f - 1.0f) * radius, (Random() * 2.0f - 1.0f) * height);
		}
		else
		{
			pos += forward * ((Random() - 0.5f) * range(o.SourceDepth, 0.0f));
			pos += right * ((Random() - 0.5f) * range(o.SourceWidth, 0.0f));
			pos += up * ((Random() - 0.5f) * range(o.SourceHeight, 0.0f));
		}
	}

	// Direction: the system's facing, spread by up to half the angular spread to each side
	float yaw = radians((Random() * 2.0f - 1.0f) * 0.5f * range(o.AngularSpreadWidth, 0.0f));
	float pitch = radians((Random() * 2.0f - 1.0f) * 0.5f * range(o.AngularSpreadHeight, 0.0f));
	vec3 dir = forward * (std::cos(pitch) * std::cos(yaw)) + right * (std::cos(pitch) * std::sin(yaw)) + up * std::sin(pitch);

	p.Velocity = dir * range(o.Speed, 0.0f);
	if (o.bVelocityRelative.DataOffset != ~(size_t)0 && BoolValue(o.bVelocityRelative) && Owner())
		p.Velocity += Owner()->Velocity();

	p.Lifetime = range(o.Lifetime, 1.0f);
	p.Age = 0.0f;

	auto color = [&](PropertyDataOffset offset) -> vec3
	{
		if (offset.DataOffset == ~(size_t)0)
			return vec3(1.0f);
		const ColorParams& c = Value<ColorParams>(offset);
		float r = Random(), g = Random(), b = Random();
		return vec3(clamp(c.Base[0] + c.Rand[0] * r, 0.0f, 255.0f), clamp(c.Base[1] + c.Rand[1] * g, 0.0f, 255.0f), clamp(c.Base[2] + c.Rand[2] * b, 0.0f, 255.0f)) * (1.0f / 255.0f);
	};
	p.ColorStart = color(o.ColorStart);
	p.ColorEnd = color(o.ColorEnd);
	p.AlphaStart = range(o.AlphaStart, 1.0f);
	p.AlphaEnd = range(o.AlphaEnd, 0.0f);
	p.Width = range(o.SizeWidth, 8.0f);
	p.Length = range(o.SizeLength, 8.0f);
	p.EndScale = std::max(range(o.SizeEndScale, 1.0f), 0.0f);
	p.SpinRate = range(o.SpinRate, 0.0f);
	p.Spin = Random() * 6.2831853f;
	p.ChaosTimer = Random() * (o.ChaosDelay.DataOffset != ~(size_t)0 ? Value<float>(o.ChaosDelay) : 0.0f);
	p.ShardAxis = normalize(vec3(Random() - 0.5f, Random() - 0.5f, Random() - 0.5f) + vec3(0.0f, 0.0f, 0.001f));

	// One of the textures at random, or the actor's own
	p.Texture = nullptr;
	if (o.Textures.DataOffset != ~(size_t)0)
	{
		UTexture** textures = &Value<UTexture*>(o.Textures);
		int count = 0;
		for (int i = 0; i < 5; i++)
			count += textures[i] ? 1 : 0;
		if (count > 0)
		{
			int pick = std::min((int)(Random() * count), count - 1);
			for (int i = 0; i < 5; i++)
			{
				if (textures[i] && pick-- == 0)
				{
					p.Texture = textures[i];
					break;
				}
			}
		}
	}
	if (!p.Texture)
		p.Texture = Texture();

	bool systemRelative = o.bSystemRelative.DataOffset != ~(size_t)0 && BoolValue(o.bSystemRelative);
	p.Position = systemRelative ? pos - Location() : pos;
	p.Color = p.ColorStart;
	p.Alpha = 0.0f;
	p.CurWidth = 0.0f;
	p.CurLength = 0.0f;
}

int UParticleFX::AddParticleAt(const vec3& location)
{
	Particle p;
	InitParticle(p, location, true);
	Particles.push_back(p);
	return (int)Particles.size() - 1;
}

void UParticleFX::EmitParticles(float elapsed)
{
	ParticleOffsets& o = GetOffsets(this);
	if (o.bEmit.DataOffset != ~(size_t)0 && !BoolValue(o.bEmit))
		return;
	if (o.ParticlesPerSec.DataOffset == ~(size_t)0 || o.EmissionResidue.DataOffset == ~(size_t)0 || o.ParticlesEmitted.DataOffset == ~(size_t)0)
		return;

	int& emitted = Value<int>(o.ParticlesEmitted);
	int max = o.ParticlesMax.DataOffset != ~(size_t)0 ? Value<int>(o.ParticlesMax) : 0;

	const FloatParams& rate = Value<FloatParams>(o.ParticlesPerSec);
	float& residue = Value<float>(o.EmissionResidue);
	residue += std::max(rate.Base + rate.Rand * Random(), 0.0f) * elapsed;
	int count = (int)residue;
	residue -= (float)count;
	count = std::min(count, 256); // a hitch shouldn't spawn a flood

	for (int i = 0; i < count; i++)
	{
		if (max > 0 && emitted >= max)
			break;
		Particle p;
		InitParticle(p, Location(), false);
		Particles.push_back(p);
		emitted++;
	}

	int alive = o.ParticlesAlive.DataOffset != ~(size_t)0 ? Value<int>(o.ParticlesAlive) : 0;
	if (alive > 0 && (int)Particles.size() > alive)
		Particles.erase(Particles.begin(), Particles.begin() + (Particles.size() - alive));
}

void UParticleFX::UpdateParticles(float elapsed)
{
	ParticleOffsets& o = GetOffsets(this);
	auto getFloat = [&](PropertyDataOffset offset) { return offset.DataOffset != ~(size_t)0 ? Value<float>(offset) : 0.0f; };
	auto getVec = [&](PropertyDataOffset offset) { return offset.DataOffset != ~(size_t)0 ? Value<vec3>(offset) : vec3(0.0f); };

	vec3 accel = getVec(o.Gravity);
	float gravityModifier = getFloat(o.GravityModifier);
	if (gravityModifier != 0.0f && Region().Zone)
		accel += Region().Zone->ZoneGravity() * gravityModifier;
	vec3 attraction = getVec(o.Attraction);
	float damping = getFloat(o.Damping);
	float chaos = getFloat(o.Chaos);
	float chaosDelay = getFloat(o.ChaosDelay);
	float alphaDelay = getFloat(o.AlphaDelay), colorDelay = getFloat(o.ColorDelay), sizeDelay = getFloat(o.SizeDelay);
	float alphaGrow = getFloat(o.AlphaGrowPeriod), sizeGrow = getFloat(o.SizeGrowPeriod);
	bool systemRelative = o.bSystemRelative.DataOffset != ~(size_t)0 && BoolValue(o.bSystemRelative);
	UTexture* palette = o.ColorPalette.DataOffset != ~(size_t)0 ? Value<UTexture*>(o.ColorPalette) : nullptr;

	size_t dest = 0;
	for (size_t i = 0; i < Particles.size(); i++)
	{
		Particle p = Particles[i];
		p.Age += elapsed;
		if (p.Age >= p.Lifetime)
			continue;

		vec3 worldPos = systemRelative ? Location() + p.Position : p.Position;
		vec3 a = accel;
		if (attraction.x != 0.0f || attraction.y != 0.0f || attraction.z != 0.0f)
			a += (Location() - worldPos) * attraction; // per axis pull towards the system
		p.Velocity += a * elapsed;
		if (damping > 0.0f)
			p.Velocity *= std::max(1.0f - damping * elapsed, 0.0f);
		if (chaos > 0.0f)
		{
			p.ChaosTimer -= elapsed;
			if (p.ChaosTimer <= 0.0f)
			{
				p.Velocity += normalize(vec3(Random() - 0.5f, Random() - 0.5f, Random() - 0.5f) + vec3(0.0001f)) * chaos;
				p.ChaosTimer += std::max(chaosDelay, 0.05f);
			}
		}
		p.Position += p.Velocity * elapsed;
		p.Spin += p.SpinRate * elapsed;

		float t = p.Lifetime > 0.0f ? p.Age / p.Lifetime : 1.0f;
		auto after = [&](float delay) { return p.Lifetime > delay ? clamp((p.Age - delay) / (p.Lifetime - delay), 0.0f, 1.0f) : 0.0f; };

		float alpha = mix(p.AlphaStart, p.AlphaEnd, after(alphaDelay));
		if (alphaGrow > 0.0f && t < alphaGrow)
			alpha *= t / alphaGrow;
		p.Alpha = clamp(alpha, 0.0f, 1.0f);

		if (palette && palette->Palette() && !palette->Palette()->Colors.empty())
		{
			const auto& colors = palette->Palette()->Colors;
			size_t index = std::min((size_t)(t * colors.size()), colors.size() - 1);
			uint32_t c = colors[index]; // R, G, B, A bytes
			p.Color = vec3((float)(c & 0xff), (float)((c >> 8) & 0xff), (float)((c >> 16) & 0xff)) * (1.0f / 255.0f);
		}
		else
		{
			p.Color = mix(p.ColorStart, p.ColorEnd, after(colorDelay));
		}

		float scale = mix(1.0f, p.EndScale, after(sizeDelay));
		if (sizeGrow > 0.0f && t < sizeGrow)
			scale *= t / sizeGrow;
		p.CurWidth = p.Width * scale;
		p.CurLength = p.Length * scale;

		Particles[dest++] = p;
	}
	Particles.resize(dest);
}

void UParticleFX::Tick(float elapsed)
{
	UActor::Tick(elapsed);
	if (bDeleteMe())
		return;

	ParticleOffsets& o = GetOffsets(this);
	if (o.bUpdate.DataOffset != ~(size_t)0 && !BoolValue(o.bUpdate))
		return; // Script controlled

	if (o.Age.DataOffset != ~(size_t)0)
		Value<float>(o.Age) += elapsed;

	// bPrime: start in the steady state instead of from nothing
	if (!Primed)
	{
		Primed = true;
		RandomSeed ^= (uint32_t)(ptrdiff_t)this;
		if (o.bPrime.DataOffset != ~(size_t)0 && BoolValue(o.bPrime) && o.Lifetime.DataOffset != ~(size_t)0)
		{
			const FloatParams& life = Value<FloatParams>(o.Lifetime);
			float primeTime = std::min(life.Base + life.Rand, 10.0f);
			for (float t = 0.0f; t < primeTime; t += 0.05f)
			{
				EmitParticles(0.05f);
				UpdateParticles(0.05f);
			}
		}
	}

	EmitParticles(elapsed);
	UpdateParticles(elapsed);

	// A system that has emitted everything it may (Shutdown sets ParticlesMax) goes away when its particles are gone
	int max = o.ParticlesMax.DataOffset != ~(size_t)0 ? Value<int>(o.ParticlesMax) : 0;
	int emitted = o.ParticlesEmitted.DataOffset != ~(size_t)0 ? Value<int>(o.ParticlesEmitted) : 0;
	if (max > 0 && emitted >= max && Particles.empty())
		Destroy();
}

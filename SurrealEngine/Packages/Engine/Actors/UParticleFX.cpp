
#include "Precomp.h"
#include "UParticleFX.h"
#include "Packages/Engine/Actors/Info/UZoneInfo.h"
#include "Packages/Engine/Actors/Info/ULevelInfo.h"
#include "Packages/Engine/Resources/Textures/UTexture.h"
#include "Packages/Engine/Resources/UPalette.h"
#include "Packages/Engine/Resources/Level/ULevel.h"
#include "Collision/TopLevel/CollisionHit.h"
#include "Math/coords.h"
#include "Engine.h"

// What follows mirrors the native code in HP2's Engine.dll. Notable behaviour taken from it:
// - Random values are Base + frand() * Rand, with one frand for all channels of a color and for width and length.
// - Particles are born spread over the time since the last emission and along the path the system moved, and are
//   simulated forward by how long ago they were born, so fast or moving emitters leave even streams.
// - Damping eases velocity towards gravity / Damping (plus wind) instead of scaling it down.
// - A particle with Lifetime 0 never dies of age (only particles added by script can have one).
// - bUpdate only switches the fading and resizing off; particles still move.
// - Systems that can emit forever start "primed" (as if they had been running for a lifetime) when placed in the
//   map or when bPrime is set.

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

	struct ParticleOffsets
	{
		bool Loaded = false;
		PropertyDataOffset ParticlesPerSec, SourceWidth, SourceHeight, SourceDepth, AngularSpreadWidth, AngularSpreadHeight, bSteadyState, bPrime;
		PropertyDataOffset Speed, Lifetime, ColorStart, ColorEnd, AlphaStart, AlphaEnd, SizeWidth, SizeLength, SizeEndScale, SpinRate, DripTime;
		PropertyDataOffset bUpdate, bVelocityRelative, bSystemRelative, LOD, AlphaDelay, ColorDelay, SizeDelay, AlphaGrowPeriod, SizeGrowPeriod;
		PropertyDataOffset Chaos, ChaosDelay, Elasticity, Attraction, Damping, Distribution, GravityModifier, Gravity, ParticlesAlive, ParticlesMax;
		PropertyDataOffset Textures, ColorPalette, RenderPrimitive, EmitDelay, LastUpdateLocation, LastEmitLocation, LastUpdateRotation;
		PropertyDataOffset EmissionResidue, Age, ElapsedTime, ParticlesEmitted, bShellOnly, bEmit;
	};

	ParticleOffsets& GetOffsets(UObject* obj)
	{
		static ParticleOffsets o;
		if (!o.Loaded)
		{
			auto get = [&](const char* name) { return obj->GetPropertyDataOffset(name); };
			o.ParticlesPerSec = get("ParticlesPerSec"); o.SourceWidth = get("SourceWidth"); o.SourceHeight = get("SourceHeight"); o.SourceDepth = get("SourceDepth");
			o.AngularSpreadWidth = get("AngularSpreadWidth"); o.AngularSpreadHeight = get("AngularSpreadHeight"); o.bSteadyState = get("bSteadyState"); o.bPrime = get("bPrime");
			o.Speed = get("Speed"); o.Lifetime = get("Lifetime"); o.ColorStart = get("ColorStart"); o.ColorEnd = get("ColorEnd");
			o.AlphaStart = get("AlphaStart"); o.AlphaEnd = get("AlphaEnd"); o.SizeWidth = get("SizeWidth"); o.SizeLength = get("SizeLength");
			o.SizeEndScale = get("SizeEndScale"); o.SpinRate = get("SpinRate"); o.DripTime = get("DripTime");
			o.bUpdate = get("bUpdate"); o.bVelocityRelative = get("bVelocityRelative"); o.bSystemRelative = get("bSystemRelative"); o.LOD = get("LOD");
			o.AlphaDelay = get("AlphaDelay"); o.ColorDelay = get("ColorDelay"); o.SizeDelay = get("SizeDelay");
			o.AlphaGrowPeriod = get("AlphaGrowPeriod"); o.SizeGrowPeriod = get("SizeGrowPeriod"); o.Chaos = get("Chaos"); o.ChaosDelay = get("ChaosDelay");
			o.Elasticity = get("Elasticity"); o.Attraction = get("Attraction"); o.Damping = get("Damping"); o.Distribution = get("Distribution");
			o.GravityModifier = get("GravityModifier"); o.Gravity = get("Gravity"); o.ParticlesAlive = get("ParticlesAlive"); o.ParticlesMax = get("ParticlesMax");
			o.Textures = get("Textures"); o.ColorPalette = get("ColorPalette"); o.RenderPrimitive = get("RenderPrimitive"); o.EmitDelay = get("EmitDelay");
			o.LastUpdateLocation = get("LastUpdateLocation"); o.LastEmitLocation = get("LastEmitLocation"); o.LastUpdateRotation = get("LastUpdateRotation");
			o.EmissionResidue = get("EmissionResidue"); o.Age = get("Age"); o.ElapsedTime = get("ElapsedTime"); o.ParticlesEmitted = get("ParticlesEmitted");
			o.bShellOnly = get("bShellOnly"); o.bEmit = get("bEmit");
			o.Loaded = true;
		}
		return o;
	}

	bool Has(PropertyDataOffset offset) { return offset.DataOffset != ~(size_t)0; }

	const float SubstepTime = 0.06667f; // Attraction and bouncing are simulated in steps of at most 1/15 s

	enum EDistribution : uint8_t
	{
		DIST_Random,
		DIST_Uniform, // Spaced by distance travelled
		DIST_OwnerMesh
	};
}

// Short accessors for the ParticleFX properties
#define PFX_FLOAT(name) (Has(o.name) ? Value<float>(o.name) : zeroFloat)
#define PFX_PARAMS(name) (Has(o.name) ? Value<FloatParams>(o.name) : zeroParams)
#define PFX_BOOL(name) (Has(o.name) && BoolValue(o.name))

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
	return Has(o.RenderPrimitive) ? Value<uint8_t>(o.RenderPrimitive) : (uint8_t)PPRIM_Billboard;
}

float UParticleFX::MaxLifetime()
{
	ParticleOffsets& o = GetOffsets(this);
	if (!Has(o.Lifetime))
		return 0.0f;
	const FloatParams& life = Value<FloatParams>(o.Lifetime);
	return std::max(life.Rand, 0.0f) + life.Base;
}

vec3 UParticleFX::GetGravity()
{
	ParticleOffsets& o = GetOffsets(this);
	vec3 gravity = Has(o.Gravity) ? Value<vec3>(o.Gravity) : vec3(0.0f);
	float modifier = Has(o.GravityModifier) ? Value<float>(o.GravityModifier) : 0.0f;
	UZoneInfo* zone = Region().Zone ? Region().Zone : UObject::TryCast<UZoneInfo>(Level());
	if (zone && modifier != 0.0f)
		gravity += zone->ZoneGravity() * modifier;
	return gravity;
}

UTexture* UParticleFX::PickTexture()
{
	// One of the textures at random, or the actor's own
	ParticleOffsets& o = GetOffsets(this);
	if (Has(o.Textures))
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
					return textures[i];
			}
		}
	}
	return Texture();
}

void UParticleFX::GetParams(Params& p)
{
	// AParticleFX::GetParams
	ParticleOffsets& o = GetOffsets(this);
	FloatParams zeroParams = { 0.0f, 0.0f };
	auto sample = [&](const FloatParams& f) { return f.Rand == 0.0f ? f.Base : Random() * f.Rand + f.Base; };
	auto sampleColor = [&](PropertyDataOffset offset) -> vec3
	{
		if (!Has(offset))
			return vec3(255.0f);
		const ColorParams& c = Value<ColorParams>(offset);
		float r = (c.Rand[0] | c.Rand[1] | c.Rand[2] | c.Rand[3]) ? Random() : 0.0f;
		vec3 result;
		for (int i = 0; i < 3; i++)
			result[i] = std::min((float)c.Base[i] + clamp(std::round(c.Rand[i] * r), 0.0f, 255.0f), 255.0f);
		return result;
	};

	p.AngularSpreadWidth = sample(PFX_PARAMS(AngularSpreadWidth));
	p.AngularSpreadHeight = sample(PFX_PARAMS(AngularSpreadHeight));
	p.SourceWidth = sample(PFX_PARAMS(SourceWidth));
	p.SourceDepth = sample(PFX_PARAMS(SourceDepth));
	p.SourceHeight = sample(PFX_PARAMS(SourceHeight));
	p.Speed = sample(PFX_PARAMS(Speed));
	p.Lifetime = sample(PFX_PARAMS(Lifetime));
	p.AlphaStart = sample(PFX_PARAMS(AlphaStart));
	p.AlphaEnd = sample(PFX_PARAMS(AlphaEnd));
	p.SpinRate = sample(PFX_PARAMS(SpinRate));
	p.DripTime = sample(PFX_PARAMS(DripTime));
	p.ColorStart = sampleColor(o.ColorStart);
	p.ColorEnd = sampleColor(o.ColorEnd);

	// Width and length share one random value
	float r = Random();
	const FloatParams& width = PFX_PARAMS(SizeWidth);
	const FloatParams& length = PFX_PARAMS(SizeLength);
	p.SizeWidth = r * width.Rand + width.Base;
	p.SizeLength = r * length.Rand + length.Base;
	p.SizeEndScale = sample(PFX_PARAMS(SizeEndScale));
}

void UParticleFX::InitParticleAppearance(Particle& p, const Params& params)
{
	// The part of a new particle that AParticleFX::AddParticle and EmitParticles set up the same way
	ParticleOffsets& o = GetOffsets(this);
	float zeroFloat = 0.0f;
	float sizeGrow = PFX_FLOAT(SizeGrowPeriod), alphaGrow = PFX_FLOAT(AlphaGrowPeriod);
	float sizeDelay = PFX_FLOAT(SizeDelay), colorDelay = PFX_FLOAT(ColorDelay), alphaDelay = PFX_FLOAT(AlphaDelay);

	p.Lifetime = params.Lifetime;
	p.Age = 0.0f;

	p.WidthFull = params.SizeWidth;
	p.LengthFull = params.SizeLength;
	p.CurWidth = sizeGrow > 0.0f ? 0.0f : params.SizeWidth;
	p.CurLength = sizeGrow > 0.0f ? 0.0f : params.SizeLength;
	p.DripTime = params.DripTime;
	if (p.DripTime > 0.0f)
	{
		// Drips grow from nothing while hanging
		p.WidthDelta = p.CurWidth / p.DripTime;
		p.LengthDelta = p.CurLength / p.DripTime;
		p.CurWidth = 0.0f;
		p.CurLength = 0.0f;
	}
	else if (p.Lifetime > sizeDelay)
	{
		p.WidthDelta = (params.SizeEndScale * params.SizeWidth - params.SizeWidth) / (p.Lifetime - sizeDelay);
		p.LengthDelta = (params.SizeEndScale * params.SizeLength - params.SizeLength) / (p.Lifetime - sizeDelay);
	}
	else
	{
		p.WidthDelta = 0.0f;
		p.LengthDelta = 0.0f;
	}

	p.AlphaFull = params.AlphaStart;
	p.Alpha = alphaGrow > 0.0f ? 0.0f : params.AlphaStart;
	p.SpinRate = params.SpinRate;
	p.Spin = RenderPrimitive() == PPRIM_Shard ? Random() * 6.2831855f : 0.0f;
	p.ChaosTimer = 0.0f;
	p.ShardAxis = normalize(vec3(Random() - 0.5f, Random() - 0.5f, Random() - 0.5f) + vec3(0.0f, 0.0f, 0.001f));
	p.Texture = PickTexture();

	UTexture* palette = Has(o.ColorPalette) ? Value<UTexture*>(o.ColorPalette) : nullptr;
	if (palette && palette->Palette() && !palette->Palette()->Colors.empty())
	{
		uint32_t c = palette->Palette()->Colors[0];
		p.Color = vec3((float)(c & 0xff), (float)((c >> 8) & 0xff), (float)((c >> 16) & 0xff)) * (1.0f / 255.0f);
		p.ColorDelta = vec3(0.0f);
	}
	else
	{
		p.Color = params.ColorStart * (1.0f / 255.0f);
		p.ColorDelta = p.Lifetime > colorDelay ? (params.ColorEnd - params.ColorStart) * (1.0f / 255.0f) / (p.Lifetime - colorDelay) : vec3(0.0f);
	}
	p.AlphaDelta = p.Lifetime > alphaDelay + 0.001f ? (params.AlphaEnd - params.AlphaStart) / (p.Lifetime - alphaDelay) : 0.0f;
}

bool UParticleFX::AddParticle(int id, const vec3& location)
{
	// AParticleFX::AddParticle: a particle at the location, moving the system's way
	Params params;
	GetParams(params);

	Particle p;
	p.Position = location;
	p.OldPosition = location;
	p.Id = id;
	InitParticleAppearance(p, params);

	vec3 forward, right, up;
	Coords::Rotation(Rotation()).GetAxes(forward, right, up);
	float yaw = radians((Random() * 2.0f - 1.0f) * params.AngularSpreadWidth);
	float pitch = radians((Random() * 2.0f - 1.0f) * params.AngularSpreadHeight);
	vec3 dir = forward * (std::cos(yaw) * std::cos(pitch)) + right * (std::sin(yaw) * std::cos(pitch)) + up * std::sin(pitch);
	p.Velocity = dir * params.Speed;

	Particles.push_back(p);
	return true;
}

bool UParticleFX::RecomputeDeltas(int id)
{
	// Script changed a particle: fade and resize it to the system's end values over the rest of its life
	ParticleOffsets& o = GetOffsets(this);
	UTexture* palette = Has(o.ColorPalette) ? Value<UTexture*>(o.ColorPalette) : nullptr;
	if (palette)
		return false;
	for (Particle& p : Particles)
	{
		if (p.Id != id)
			continue;
		float remaining = p.Lifetime - p.Age;
		if (remaining <= 0.0f)
			return false;
		float rate = 1.0f / remaining;
		if (Has(o.ColorEnd))
		{
			const ColorParams& end = Value<ColorParams>(o.ColorEnd);
			p.ColorDelta = (vec3(end.Base[0], end.Base[1], end.Base[2]) * (1.0f / 255.0f) - p.Color) * rate;
		}
		float alphaEnd = Has(o.AlphaEnd) ? Value<FloatParams>(o.AlphaEnd).Base : 0.0f;
		float endScale = Has(o.SizeEndScale) ? Value<FloatParams>(o.SizeEndScale).Base : 1.0f;
		p.AlphaDelta = (alphaEnd - p.Alpha) * rate;
		p.WidthDelta = (endScale * p.CurWidth - p.CurWidth) * rate;
		p.LengthDelta = (endScale * p.CurLength - p.CurLength) * rate;
		return true;
	}
	return false;
}

bool UParticleFX::UpdateParticle(Particle& p, const vec3& gravity, float dampingFactor, const vec3& wind, float dt)
{
	// UParticle::Update
	ParticleOffsets& o = GetOffsets(this);
	float zeroFloat = 0.0f;

	if (p.Lifetime > 0.0f && p.Lifetime <= dt + p.Age)
		return false;

	if (p.DripTime > 0.0f)
	{
		p.DripTime -= dt;
		if (p.DripTime <= 0.0f)
		{
			dt = -p.DripTime;
			p.DripTime = 0.0f;
			p.WidthDelta = 0.0f;
			p.LengthDelta = 0.0f;
		}
	}

	p.OldPosition = p.Position;
	if (p.DripTime == 0.0f)
	{
		p.Spin += dt * p.SpinRate;

		float damping = PFX_FLOAT(Damping);
		if (dampingFactor >= 1.0f)
		{
			p.Position += (p.Velocity + gravity * (dt * 0.5f)) * dt;
			p.Velocity += gravity * dt;
		}
		else
		{
			// Ease towards the terminal velocity
			vec3 terminal = gravity * (1.0f / damping) + wind;
			float k = (dampingFactor - 1.0f) / damping;
			p.Position += terminal * dt + (terminal - p.Velocity) * k;
			p.Velocity = (p.Velocity - terminal) * dampingFactor + terminal;
		}

		if (PFX_BOOL(bSystemRelative))
		{
			// Carry the particle along with the system's movement and turning since the last update
			vec3 lastLocation = Has(o.LastUpdateLocation) ? Value<vec3>(o.LastUpdateLocation) : Location();
			Rotator lastRotation = Has(o.LastUpdateRotation) ? Value<Rotator>(o.LastUpdateRotation) : Rotation();
			p.Position -= lastLocation - Location();
			vec3 lx, ly, lz, cx, cy, cz;
			Coords::Rotation(lastRotation).GetAxes(lx, ly, lz);
			Coords::Rotation(Rotation()).GetAxes(cx, cy, cz);
			vec3 rel = p.Position - Location();
			vec3 local(dot(rel, lx), dot(rel, ly), dot(rel, lz));
			p.Position = Location() + cx * local.x + cy * local.y + cz * local.z;
		}

		vec3 attraction = Has(o.Attraction) ? Value<vec3>(o.Attraction) : vec3(0.0f);
		if (attraction.x != 0.0f || attraction.y != 0.0f || attraction.z != 0.0f)
			p.Velocity += (Location() - p.Position) * attraction * dt;

		if (p.ChaosTimer != 0.0f)
			p.ChaosTimer = p.ChaosTimer <= dt ? 0.0f : p.ChaosTimer - dt;
		float chaos = PFX_FLOAT(Chaos);
		if (chaos != 0.0f && p.ChaosTimer <= 0.0f)
		{
			vec3 kick(Random() * 2.0f - 1.0f, Random() * 2.0f - 1.0f, Random() * 2.0f - 1.0f);
			float len2 = dot(kick, kick);
			if (len2 >= 1e-8f)
				kick *= 1.0f / std::sqrt(len2);
			p.Velocity += kick * chaos;
			p.ChaosTimer = PFX_FLOAT(ChaosDelay);
		}
	}

	if (PFX_BOOL(bUpdate))
	{
		float alphaGrow = PFX_FLOAT(AlphaGrowPeriod) * p.Lifetime;
		if (alphaGrow > p.Age)
			p.Alpha = std::min(p.Alpha + dt * p.AlphaFull / alphaGrow, p.AlphaFull);
		else if (p.Age > PFX_FLOAT(AlphaDelay))
			p.Alpha += dt * p.AlphaDelta;
		if (p.Alpha < 0.001f)
			p.Alpha = 0.0f;

		float colorDelay = PFX_FLOAT(ColorDelay);
		UTexture* palette = Has(o.ColorPalette) ? Value<UTexture*>(o.ColorPalette) : nullptr;
		if (palette && palette->Palette() && !palette->Palette()->Colors.empty())
		{
			const auto& colors = palette->Palette()->Colors;
			size_t index = 0;
			if (p.Lifetime > 0.0f && p.Age > colorDelay && p.Lifetime > colorDelay)
				index = std::min((size_t)((p.Age - colorDelay) / (p.Lifetime - colorDelay) * colors.size()), colors.size() - 1);
			uint32_t c = colors[index];
			p.Color = vec3((float)(c & 0xff), (float)((c >> 8) & 0xff), (float)((c >> 16) & 0xff)) * (1.0f / 255.0f);
		}
		else if (dot(p.ColorDelta, p.ColorDelta) > 0.0f && p.Age > colorDelay)
		{
			p.Color += p.ColorDelta * dt;
		}

		if (RenderPrimitive() != PPRIM_Liquid || p.DripTime > 0.0f)
		{
			float sizeGrow = PFX_FLOAT(SizeGrowPeriod) * p.Lifetime;
			if (sizeGrow > p.Age)
			{
				float step = dt / sizeGrow;
				p.CurWidth = std::min(p.CurWidth + step * p.WidthFull, p.WidthFull);
				p.CurLength = std::min(p.CurLength + step * p.LengthFull, p.LengthFull);
			}
			else if (p.Age > PFX_FLOAT(SizeDelay))
			{
				p.CurWidth += dt * p.WidthDelta;
				p.CurLength += dt * p.LengthDelta;
			}
		}
	}

	// Bouncing off the world. Anything else stops the particle where it was.
	float elasticity = PFX_FLOAT(Elasticity);
	if (elasticity > 0.0f && p.OldPosition != p.Position)
	{
		CollisionHitList hits = XLevel()->Collision.Trace(p.OldPosition, p.Position, 0.0f, 0.0f, true, true, false);
		for (const CollisionHit& hit : hits)
		{
			if (hit.Actor && !hit.Actor->Brush())
				continue; // Only the level and movers are traced
			if (!hit.Actor)
			{
				vec3 n = hit.Normal;
				p.Velocity = (p.Velocity - n * (2.0f * dot(n, p.Velocity))) * elasticity;
				p.Position = p.OldPosition + (p.Position - p.OldPosition) * hit.Fraction;
			}
			else
			{
				p.Velocity = vec3(0.0f);
				p.Position = p.OldPosition;
			}
			break;
		}
	}

	p.Age += dt;
	return true;
}

void UParticleFX::UpdateParticles(float dt)
{
	// AParticleFX::UpdateParticles
	ParticleOffsets& o = GetOffsets(this);
	float zeroFloat = 0.0f;

	float maxLifetime = MaxLifetime();
	if (maxLifetime > 0.0f && dt > maxLifetime)
	{
		Particles.clear(); // Everything alive now would have died by the end of this step
		return;
	}

	size_t dest = 0;
	for (size_t i = 0; i < Particles.size(); i++)
	{
		const Particle& p = Particles[i];
		if (p.Lifetime > 0.0f && p.Lifetime <= dt + p.Age)
			continue;
		Particles[dest++] = p;
	}
	Particles.resize(dest);
	if (Particles.empty())
		return;

	vec3 gravity = GetGravity();
	vec3 wind(0.0f); // AWind actors only appear in the Quidditch map
	vec3 attraction = Has(o.Attraction) ? Value<vec3>(o.Attraction) : vec3(0.0f);
	bool substeps = attraction.x != 0.0f || attraction.y != 0.0f || attraction.z != 0.0f || PFX_FLOAT(Elasticity) > 0.0001f;
	float damping = PFX_FLOAT(Damping);

	while (dt > 0.0f)
	{
		float step = (dt <= SubstepTime || !substeps) ? dt : SubstepTime;
		float dampingFactor = damping > 0.0f ? std::exp(-step * damping) : 1.0f;
		for (Particle& p : Particles)
			UpdateParticle(p, gravity, dampingFactor, wind, step);
		dt -= step;
	}
}

void UParticleFX::EmitParticles(float dt)
{
	// AParticleFX::EmitParticles
	ParticleOffsets& o = GetOffsets(this);
	float zeroFloat = 0.0f;
	FloatParams zeroParams = { 0.0f, 0.0f };
	if (!Has(o.EmitDelay) || !Has(o.EmissionResidue) || !Has(o.ParticlesEmitted))
		return;

	float& emitDelay = Value<float>(o.EmitDelay);
	float& residue = Value<float>(o.EmissionResidue);
	int& emitted = Value<int>(o.ParticlesEmitted);
	vec3 lastEmitLocation = Has(o.LastEmitLocation) ? Value<vec3>(o.LastEmitLocation) : Location();
	vec3 moved = lastEmitLocation - Location();
	uint8_t distribution = Has(o.Distribution) ? Value<uint8_t>(o.Distribution) : (uint8_t)DIST_Random;

	emitDelay += dt;

	// How many particles are due
	const FloatParams& pps = PFX_PARAMS(ParticlesPerSec);
	float rate = Random() * pps.Rand + pps.Base;
	float count;
	if (distribution == DIST_Uniform)
	{
		count = rate != 0.0f ? length(moved) / rate : 0.0f; // ParticlesPerSec is the spacing here
	}
	else
	{
		float lod = PFX_FLOAT(LOD) * 3.0f;
		lod = lod < 0.1f ? 0.1f : std::min(lod, 1.0f);
		count = lod * rate * emitDelay;
	}
	count += residue;

	float window = emitDelay; // Particles are born spread over the last 'window' seconds
	int max = Has(o.ParticlesMax) ? Value<int>(o.ParticlesMax) : 0;
	if (max > 0)
	{
		float remaining = (float)(max - emitted);
		if (remaining <= count)
		{
			emitDelay = count > 0.0f ? remaining / count * emitDelay : 0.0f;
			count = remaining;
		}
	}
	float maxLifetime = MaxLifetime();
	if (window > maxLifetime)
	{
		// Only the ones that are still alive now are worth making
		float newDelay = maxLifetime - window + emitDelay;
		count = emitDelay > 0.0f ? newDelay / emitDelay * count : 0.0f;
		emitDelay = newDelay;
		window = maxLifetime;
	}

	int n = (int)count;
	residue = count - (float)n;
	if (n <= 0)
		return;

	int alive = Has(o.ParticlesAlive) ? Value<int>(o.ParticlesAlive) : 0;
	if (alive > 0 && (int)Particles.size() + n > alive)
	{
		// Make room by removing the oldest
		n = std::min(n, alive);
		int remove = std::min((int)Particles.size() + n - alive, (int)Particles.size());
		Particles.erase(Particles.begin(), Particles.begin() + remove);
	}

	vec3 forward, right, up;
	Coords::Rotation(Rotation()).GetAxes(forward, right, up);
	vec3 gravity = GetGravity();
	vec3 wind(0.0f);
	vec3 attraction = Has(o.Attraction) ? Value<vec3>(o.Attraction) : vec3(0.0f);
	bool substeps = attraction.x != 0.0f || attraction.y != 0.0f || attraction.z != 0.0f || PFX_FLOAT(Elasticity) > 0.0001f;
	float damping = PFX_FLOAT(Damping);
	bool velocityRelative = PFX_BOOL(bVelocityRelative);

	for (int i = 0; i < n; i++)
	{
		Params params;
		GetParams(params);

		// When in the window this one was born, and so how long it has been alive already
		float t = distribution == DIST_Uniform ? (count > 0.0f ? (float)(i + 1) / count : 0.0f) : Random();
		float preAge = window - t * emitDelay;
		if (!(preAge < params.Lifetime))
			continue;

		Particle p;
		vec3 dir;
		if (distribution == DIST_OwnerMesh && Owner())
		{
			// Approximation: anywhere inside the owner's collision cylinder, moving out from its center
			UActor* owner = Owner();
			vec3 offset((Random() * 2.0f - 1.0f) * owner->CollisionRadius(), (Random() * 2.0f - 1.0f) * owner->CollisionRadius(), (Random() * 2.0f - 1.0f) * owner->CollisionHeight());
			p.Position = owner->Location() + offset;
			dir = dot(offset, offset) > 0.0001f ? normalize(offset) : up;
		}
		else
		{
			float yaw = radians((Random() * 2.0f - 1.0f) * params.AngularSpreadWidth);
			float pitch = radians((Random() * 2.0f - 1.0f) * params.AngularSpreadHeight);
			dir = forward * (std::cos(yaw) * std::cos(pitch)) + right * (std::sin(yaw) * std::cos(pitch)) + up * std::sin(pitch);

			float height = (Random() - 0.5f) * params.SourceHeight;
			float width = (Random() - 0.5f) * params.SourceWidth;
			float depth = (Random() - 0.5f) * params.SourceDepth;
			p.Position = Location() + forward * depth + right * width + up * height;
		}
		p.Position += moved * (1.0f - t); // Along the way the system came since the last emission
		p.OldPosition = p.Position;

		p.Velocity = dir * params.Speed;
		if (velocityRelative && Owner())
			p.Velocity += Owner()->Velocity();

		InitParticleAppearance(p, params);

		// Catch up on the time since it was born
		while (preAge > 0.0f)
		{
			float step = (preAge <= SubstepTime || !substeps) ? preAge : SubstepTime;
			float dampingFactor = damping > 0.0f ? std::exp(-step * damping) : 1.0f;
			UpdateParticle(p, gravity, dampingFactor, wind, step);
			preAge -= step;
		}

		Particles.push_back(p);
	}

	emitDelay = 0.0f;
	if (Has(o.LastEmitLocation))
		Value<vec3>(o.LastEmitLocation) = Location();
	emitted += n;
}

void UParticleFX::InitExecution()
{
	// AParticleFX::InitExecution: a system that can emit forever starts primed, as if it had already been running
	// for a particle lifetime, if it is part of the level (spawned at time 0) or has bPrime
	ParticleOffsets& o = GetOffsets(this);
	int max = Has(o.ParticlesMax) ? Value<int>(o.ParticlesMax) : 0;
	uint8_t distribution = Has(o.Distribution) ? Value<uint8_t>(o.Distribution) : (uint8_t)DIST_Random;
	bool steadyState = max == 0 && distribution != DIST_Uniform;
	if (Has(o.bSteadyState))
		BoolValue(o.bSteadyState).Set(steadyState);

	ULevelInfo* levelInfo = Level();
	bool levelStart = !levelInfo || levelInfo->TimeSeconds() <= 0.1f;
	if (steadyState && (PFX_BOOL(bPrime) || levelStart) && Has(o.Age))
	{
		float maxLifetime = MaxLifetime();
		if (Value<float>(o.Age) < maxLifetime)
			Value<float>(o.Age) = maxLifetime;
	}
	if (Has(o.ElapsedTime))
		Value<float>(o.ElapsedTime) = 0.0f;
}

bool UParticleFX::Update(float dt)
{
	// AParticleFX::Update. The original ran this when the system was about to be drawn, catching up on the time
	// since the last update (Age - ElapsedTime); here it runs every tick.
	ParticleOffsets& o = GetOffsets(this);
	float zeroFloat = 0.0f;
	FloatParams zeroParams = { 0.0f, 0.0f };
	if (!Has(o.ElapsedTime) || !Has(o.Age))
		return false;

	float& elapsedTime = Value<float>(o.ElapsedTime);
	if (elapsedTime == 0.0f)
	{
		if (Has(o.LastUpdateLocation)) Value<vec3>(o.LastUpdateLocation) = Location();
		if (Has(o.LastEmitLocation)) Value<vec3>(o.LastEmitLocation) = Location();
		if (Has(o.LastUpdateRotation)) Value<Rotator>(o.LastUpdateRotation) = Rotation();
	}
	if (dt == 0.0f)
		dt = Value<float>(o.Age) - elapsedTime;
	elapsedTime += dt;

	vec3 lastUpdateLocation = Has(o.LastUpdateLocation) ? Value<vec3>(o.LastUpdateLocation) : Location();
	if (PFX_BOOL(bSteadyState) && Location() == lastUpdateLocation && dt > SubstepTime)
	{
		// A big catch-up on a system that hasn't moved only needs the time it takes to fill up again
		float maxLifetime = MaxLifetime();
		const FloatParams& pps = PFX_PARAMS(ParticlesPerSec);
		float steadyCount = (std::max(pps.Rand, 0.0f) + pps.Base) * maxLifetime;
		int alive = Has(o.ParticlesAlive) ? Value<int>(o.ParticlesAlive) : 0;
		if (alive > 0 && (float)alive < steadyCount)
			steadyCount = (float)alive;
		float minRate = std::min(pps.Rand, 0.0f) + pps.Base;
		float fill = minRate != 0.0f ? (steadyCount - (float)Particles.size()) / minRate : SubstepTime;
		fill = std::max(fill, SubstepTime);
		dt = std::min(std::min(dt, maxLifetime), fill);
	}

	if (PFX_BOOL(bShellOnly))
		dt = 0.1f;
	else if (dt <= 0.0f)
		return true;

	UpdateParticles(dt);

	int max = Has(o.ParticlesMax) ? Value<int>(o.ParticlesMax) : 0;
	int emitted = Has(o.ParticlesEmitted) ? Value<int>(o.ParticlesEmitted) : 0;
	if (max == 0 || emitted < max)
	{
		if (PFX_BOOL(bEmit))
			EmitParticles(dt);
		else if (Has(o.LastEmitLocation))
			Value<vec3>(o.LastEmitLocation) = Location();
	}
	else if (Particles.empty())
	{
		// Emitted everything it may (Shutdown sets ParticlesMax) and it is all gone
		Destroy();
		return false;
	}

	if (Has(o.LastUpdateLocation)) Value<vec3>(o.LastUpdateLocation) = Location();
	if (Has(o.LastUpdateRotation)) Value<Rotator>(o.LastUpdateRotation) = Rotation();
	return true;
}

void UParticleFX::Tick(float elapsed)
{
	// AParticleFX::Tick
	ParticleOffsets& o = GetOffsets(this);
	FloatParams zeroParams = { 0.0f, 0.0f };

	if (!Initialized)
	{
		Initialized = true;
		RandomSeed ^= (uint32_t)(ptrdiff_t)this;
		InitExecution();
	}

	const FloatParams& pps = PFX_PARAMS(ParticlesPerSec);
	if (Has(o.Age) && (!Particles.empty() || std::max(pps.Rand, 0.0f) + pps.Base > 0.0f))
	{
		float& age = Value<float>(o.Age);
		age += elapsed;

		int max = Has(o.ParticlesMax) ? Value<int>(o.ParticlesMax) : 0;
		if (max > 0 && pps.Base > 0.0f && (float)max / pps.Base + MaxLifetime() < age)
		{
			Destroy();
			return;
		}
	}

	UActor::Tick(elapsed);
	if (bDeleteMe())
		return;

	Update(0.0f);
}

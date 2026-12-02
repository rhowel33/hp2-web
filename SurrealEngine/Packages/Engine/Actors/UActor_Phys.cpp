
#include "Precomp.h"
#include "UActor.h"
#include "Collision/TopLevel/CollisionShape.h"
#include "Collision/BottomLevel/TraceAABBModel.h"
#include "VM/ScriptCall.h"
#include "Engine.h"
#include "Packages/Engine/Actors/UProjectile.h"
#include "Packages/Engine/Actors/Pawn/UPlayerPawn.h"
#include "Packages/Engine/Actors/Brush/UBrush.h"
#include "Packages/Engine/Actors/Brush/UMover.h"
#include "Math/coords.h"
#include "Packages/Engine/Actors/Info/ULevelInfo.h"
#include "Packages/Engine/Resources/Level/ULevel.h"
#include "Packages/Engine/Resources/Level/UModel.h"
#include "Packages/Engine/Resources/Level/UPolys.h"
#include "Packages/Engine/Resources/Mesh/USkeletalMesh.h"

void UActor::TickPhysics(float elapsed)
{
	if (engine->LaunchInfo.IsHarryPotter2())
		TickInterpolationManagerHP2(elapsed);

	for (float timeLeft = elapsed; timeLeft > 0.0f && !bDeleteMe(); timeLeft -= 0.02f)
	{
		float physTimeElapsed = std::min(timeLeft, 0.02f);
		int mode = Physics();
		if (mode != PHYS_None)
		{
			PhysicsOldVelocity = Velocity();
			switch (mode)
			{
			case PHYS_Walking: TickWalking(physTimeElapsed); break;
			case PHYS_Falling: TickFalling(physTimeElapsed); break;
			case PHYS_Swimming: TickSwimming(physTimeElapsed); break;
			case PHYS_Flying: TickFlying(physTimeElapsed); break;
			case PHYS_Rotating: break;
			case PHYS_Projectile: TickProjectile(physTimeElapsed); break;
			case PHYS_Rolling: TickRolling(physTimeElapsed); break;
			case PHYS_Interpolating: TickInterpolating(physTimeElapsed); break;
			case PHYS_MovingBrush: TickMovingBrush(physTimeElapsed); break;
			case PHYS_Spider: TickSpider(physTimeElapsed); break;
			case PHYS_Trailer: TickTrailer(physTimeElapsed); break;
			}
			TickRotating(physTimeElapsed); // Rotation logic applies to multiple physics modes and not just PHYS_Rotating
		}

		CheckPendingTouch();
	}
}

void UActor::SetPhysics(uint8_t newPhysics)
{
	Physics() = newPhysics;
	LadderMode = false;
}

void UActor::SetCollision(bool newColActors, bool newBlockActors, bool newBlockPlayers)
{
	XLevel()->Collision.RemoveFromCollision(this);
	bCollideActors() = newColActors;
	bBlockActors() = newBlockActors;
	bBlockPlayers() = newBlockPlayers;
	XLevel()->Collision.AddToCollision(this);
}

bool UActor::SetLocation(const vec3& newLocation)
{
	auto result = CheckLocation(newLocation, CollisionRadius(), CollisionHeight(), bCollideWorld() || bCollideWhenPlacing());
	if (!result.first)
		return false;

	XLevel()->Collision.RemoveFromCollision(this);
	Location() = result.second;
	XLevel()->Collision.AddToCollision(this);

	if (Level()->bBegunPlay())
	{
		// Send touch notifications for anything at the new location
		for (UActor* actor : XLevel()->Collision.CollidingActors(Location(), CollisionHeight(), CollisionRadius()))
		{
			if (actor != this && !actor->IsBasedOn(this) && !IsBasedOn(actor) && bCollideActors() && actor->bCollideActors())
			{
				Touch(actor);
			}
		}

		// Untouch everything we aren't overlapping anymore
		if (engine->LaunchInfo.IsUnrealTournament_469())
		{
			for (const auto actor : Touching_UT469())
			{
				if (actor && !IsOverlapping(actor))
					UnTouch(actor);
			}
		}
		else
		{
			for (const auto actor : Touching())
			{
				if (actor && !IsOverlapping(actor))
					UnTouch(actor);
			}
		}
	}

	return true;
}

bool UActor::SetRotation(const Rotator& newRotation)
{
	// To do: return false if there isn't room

	Rotator delta = newRotation - Rotation();

	// A brush is in the collision hash where its rotated box is, so turning one moves it there. Adv4Greenhouse's bridge
	// turns in place, and the arm it swings out was walked through.
	bool rehash = Brush() && XLevel() && (delta.Yaw != 0 || delta.Pitch != 0 || delta.Roll != 0);
	if (rehash)
		XLevel()->Collision.RemoveFromCollision(this);
	Rotation() = newRotation;
	if (rehash)
		XLevel()->Collision.AddToCollision(this);

	TurnBasedActors(delta);
	return true;
}

// carried items and actors on movers should rotate with the actor their based on
void UActor::TurnBasedActors(const Rotator& deltaRotation)
{
	if ((deltaRotation.Yaw & 0xffff) == 0)
		return;
	Coords yawRot = Coords::YawRotation(deltaRotation.YawRadians());
	vec3 baseLoc = Location();
	for (size_t i = 0; i < BasedActors.size(); )
	{
		UActor* basedActor = BasedActors[i];
		if (!basedActor) { i++; continue; }
		vec3 basedLoc = basedActor->Location();
		vec3 rotatedOffset = yawRot * (basedLoc - baseLoc);
		basedActor->TryMove((baseLoc + rotatedOffset) - basedLoc, false, false);
		basedActor->SetRotation(basedActor->Rotation() + deltaRotation);
		if (UPawn* pawn = UObject::TryCast<UPawn>(basedActor))
			pawn->ViewRotation().Yaw += deltaRotation.Yaw;
		// UnrealScript events triggered in TryMove can call methods such as SetBase or Destroy, so need to guard while iterating.
		if (i < BasedActors.size() && BasedActors[i] == basedActor)
			i++;
	}
}

bool UActor::SetCollisionSize(float newRadius, float newHeight, std::optional<float> newWidth)
{
	// To do: return false if there isn't room

	XLevel()->Collision.RemoveFromCollision(this);
	CollisionRadius() = newRadius;
	CollisionHeight() = newHeight;
	if (newWidth)
	{
		// HP2: Y size of a collision box, or how far up a cylinder sits
		static PropertyDataOffset widthOffset = GetPropertyDataOffset("CollisionWidth");
		if (widthOffset.DataOffset != ~(size_t)0)
			Value<float>(widthOffset) = *newWidth;
	}
	XLevel()->Collision.AddToCollision(this);
	return true;
}

void UActor::PhysLanded(UActor* hitActor, const vec3& hitNormal)
{
	// landed on the floor
	CallEvent(this, EventName::Landed, { ExpressionValue::VectorValue(hitNormal) });

	if (Physics() == PHYS_Falling) // Landed event might have changed the physics mode
	{
		if (UObject::TryCast<UPawn>(this))
		{
			SetPhysics(PHYS_Walking);
			SetBase(hitActor, true);
		}
		else
		{
			SetPhysics(PHYS_None);
			SetBase(hitActor, true);
			Velocity() = vec3(0.0f);
		}
	}
}

bool UActor::HasLeftWorld()
{
	if (Region().ZoneNumber != 0)
		return false;

	if (engine->LaunchInfo.IsHarryPotter2() && Physics() == PHYS_Flying)
	{
		// HP2's APawn::physFlying only checks this for pawns that collide with the world (ghosts fly through walls) and
		// removes them without FellOutOfWorld; a player just doesn't move
		if (!bCollideWorld())
			return false;
		UPawn* pawn = UObject::TryCast<UPawn>(this);
		if (!pawn || !pawn->bIsPlayer())
			Destroy();
		return true;
	}

	CallEvent(this, EventName::FellOutOfWorld);
	return true;
}

void UActor::ApplyMovementAcceleration(float elapsed, float accelRate, float friction, float maxSpeed)
{
	if (dot(Acceleration(), Acceleration()) > 0.0001f)
	{
		// Acceleration must never exceed the acceleration rate
		float accelSpeed = length(Acceleration());
		vec3 accelDir = Acceleration() * (1.0f / accelSpeed);
		if (accelSpeed > accelRate)
			Acceleration() = accelDir * accelRate;

		float speed = length(Velocity());
		Velocity() = Velocity() - (Velocity() - accelDir * speed) * (friction * elapsed);
	}
	else
	{
		float speed = length(Velocity());
		if (speed > 0.0f)
		{
			float newSpeed = std::max(speed - speed * friction * 2.0f * elapsed, 0.0f);
			Velocity() = Velocity() * (newSpeed / speed);
		}
	}

	Velocity() = Velocity() + Acceleration() * elapsed;

	float speed = length(Velocity());
	if (speed > 0.0f && speed > maxSpeed)
		Velocity() = Velocity() * (maxSpeed / speed);
}

bool UActor::ShouldAbortMovementTick(uint8_t expectedPhysics)
{
	return bDeleteMe() || Physics() != expectedPhysics;
}

UPawn* UActor::PreparePawnMovementTick()
{
	UPawn* pawn = UObject::TryCast<UPawn>(this);
	if (!pawn)
		return nullptr;

	if (HasLeftWorld())
		return nullptr;

	OldLocation() = Location();
	bJustTeleported() = false;

	return pawn;
}

void UActor::FireHitWall(const CollisionHit& hit)
{
	CallEvent(this, EventName::HitWall, { ExpressionValue::VectorValue(hit.Normal), ExpressionValue::ObjectValue(hit.Actor ? hit.Actor : Level()) });
}

bool UActor::TryStepToGround(vec3 stepDownDelta)
{
	if (engine->LaunchInfo.IsHarryPotter2() && !bCollideWorld())
	{
		// HP2's APawn::physWalking looks for the floor with a line check against the level whether or not the pawn
		// collides with the world. Pawns that don't (the ghosts) walk through walls but stay on the floor.
		vec3 from = Location() + CollisionShape::GetCylinderOffset(this);
		CollisionHitList hits = XLevel()->Collision.Trace(from, from + stepDownDelta, CollisionHeight(), CollisionRadius(), false, true, false);
		if (hits.empty() || hits.front().Normal.z < 0.7071f)
			return false;
		TryMove(stepDownDelta * hits.front().Fraction);
		return true;
	}

	CollisionHit floorHit = TryMove(stepDownDelta, true);

	//check if floo was reached, or if we would be falling now
	if (floorHit.Fraction == 1.0f || floorHit.Normal.z < 0.7071f)
	{
		//if we would be falling, move back up
		return false;
	}

	// We could reach the ground. Step down there.
	floorHit = TryMove(stepDownDelta);
	if (floorHit.Fraction != 1.0f)
		SetBase(floorHit.Actor, true);
	return true;
}

void UActor::RecomputeVelocityFromDisplacement(float elapsed)
{
	if (!bJustTeleported())
		Velocity() = (Location() - OldLocation()) / elapsed;
}

std::pair<bool, vec3> UActor::CheckLocation(vec3 location, float radius, float height, bool check)
{
	// Search for a valid spot near the location

	if (!check)
		return { true, location };

	// What is a reasonable size for this grid? what did UE1 do?
	int offset[] = { 0, 1, -1 };
	bool found = false;
	float scale = std::max(radius, height);
	for (int z = 0; z < 3 && !found; z++)
	{
		for (int y = 0; y < 3 && !found; y++)
		{
			for (int x = 0; x < 3 && !found; x++)
			{
				vec3 testlocation = location + vec3(offset[x] * scale, offset[y] * scale, offset[z] * scale);
				CollisionHitList hits = XLevel()->Collision.OverlapTest(testlocation, height, radius, false, true, false);
				if (hits.empty())
				{
					location = testlocation;
					found = true;
				}
			}
		}
	}
	return { found, location };
}

bool UActor::IsOverlapping(UActor* other)
{
	return XLevel()->Collision.IsOverlapping(this, other);
}

BoundingBox UActor::GetWorldCollisionBox(bool bVisual)
{
	// HP2's AActor::execGetWorldCollisionBox: with bVisual the world box of the mesh (its stored BoundingBox placed
	// the way the mesh is drawn) or of the brush, otherwise of the collision primitive. HDiffindo spreads its cut
	// effect over this box and LumosSparkles runs sparkles along its edges.
	BoundingBox result = {};
	result.IsValid = 1;
	if (bVisual && Mesh())
	{
		BBox box = Mesh()->MeshBoundingBox.transform(USkeletalMesh::GetMeshToWorld(this, Mesh()));
		result.Min = box.min;
		result.Max = box.max;
		return result;
	}
	if (bVisual && GetBrushWorldBounds(result.Min, result.Max))
		return result;

	vec3 center = Location();
	vec3 extent(CollisionRadius(), CollisionRadius(), CollisionHeight());
	CollisionShape shape;
	if (CollisionShape::Get(this, shape))
	{
		center = vec3(shape.Center);
		for (int i = 0; i < 3; i++)
			extent[i] = (float)(std::abs(shape.Axes[0][i]) * shape.Extents.x + std::abs(shape.Axes[1][i]) * shape.Extents.y + std::abs(shape.Axes[2][i]) * shape.Extents.z);
	}
	result.Min = center - extent;
	result.Max = center + extent;
	return result;
}

UObject* UActor::Trace(vec3& hitLocation, vec3& hitNormal, const vec3& traceEnd, const vec3& traceStart, bool bTraceActors, const vec3& extent)
{
	TraceFlags flags;
	flags.movers = true;
	flags.world = true;
	if (bTraceActors)
	{
		flags.pawns = true;
		flags.others = true;
		flags.onlyProjectiles = true;
	}

	// hack?
	if (IsA("ChallengeHUD"))
	{
		flags.zoneChanges = true;
	}

	CollisionHit hit = XLevel()->Collision.TraceFirstHit(traceStart, traceEnd, this, extent, flags);
	hitNormal = hit.Normal;
	hitLocation = traceStart + (traceEnd - traceStart) * hit.Fraction;
	return hit.Actor;
}

UObject* UActor::Trace(vec3& hitLocation, vec3& hitNormal, const vec3& traceEnd, const vec3& traceStart, bool bTraceActors, const vec3& extent, bool bTraceBSP, uint8_t BSPTraceFlags)
{
	LogUnimplemented("Actor.Trace() [U227 - BSPTraceFlags parameter isn't implemented");
	TraceFlags flags;
	flags.movers = true;
	flags.world = bTraceBSP;
	if (bTraceActors)
	{
		flags.pawns = true;
		flags.others = true;
		flags.onlyProjectiles = true;
	}

	// hack?
	if (IsA("ChallengeHUD"))
	{
		flags.zoneChanges = true;
	}

	CollisionHit hit = XLevel()->Collision.TraceFirstHit(traceStart, traceEnd, this, extent, flags);
	hitNormal = hit.Normal;
	hitLocation = traceStart + (traceEnd - traceStart) * hit.Fraction;
	return hit.Actor;
}

bool UActor::FastTrace(const vec3& traceEnd, const vec3& traceStart)
{
	return !XLevel()->Collision.TraceAnyHit(traceStart, traceEnd, this, false, true, false);
}

bool UActor::TraceSurfHitInfo(vec3& Start, vec3& End, vec3* HitLocation, vec3* HitNormal, UTexture* HitTex, int* HitFlags)
{
	const TraceFlags flags = {
		.movers = true,
		.world = true
	};

	const auto hit = XLevel()->Collision.TraceFirstHit(Start, End, this, vec3(), flags);

	if (!hit.Node)
		return false;

	if (HitLocation)
		*HitLocation = Start + (End - Start) * hit.Fraction;

	if (HitNormal)
		*HitNormal = hit.Normal;

	if (HitTex)
		HitTex = XLevel()->Model->Surfaces[hit.Node->Surf].Material;

	if (HitFlags)
		*HitFlags = hit.Node->NodeFlags;

	return true;
}

bool UActor::TraceThisActor(vec3& TraceEnd, vec3 TraceStart, vec3* HitLocation, vec3* HitNormal, std::optional<vec3> Extent)
{
	TraceFlags flags{
		.pawns = true,
		.movers = true,
		.others = true,
		.world = true
	};

	const auto hit = XLevel()->Collision.TraceFirstHit(TraceStart, TraceEnd, this, Extent ? *Extent : vec3(), flags);

	if (!hit.Node && !hit.Actor)
		return false;

	if (HitLocation)
		*HitLocation = TraceStart + (TraceEnd - TraceStart) * hit.Fraction;

	if (HitNormal)
		*HitNormal = hit.Normal;

	return true;
}

// HP2's AActor::IsBlockedBy: whether this actor and another stop each other instead of touching
bool UActor::IsBlockedByHP2(UActor* other)
{
	auto isPlayer = [](UActor* actor) { UPlayerPawn* player = UObject::TryCast<UPlayerPawn>(actor); return player && player->Player(); };
	auto blockedLikePlayer = [&](UActor* actor) { return isPlayer(actor) || UObject::TryCast<UProjectile>(actor); };

	// Brushes (movers) block whatever collides with the world, as the level does
	if (other->Brush() && UObject::TryCast<UBrush>(other))
		return bCollideWorld() && (isPlayer(this) ? other->bBlockPlayers() : other->bBlockActors());
	if (Brush() && UObject::TryCast<UBrush>(this))
		return other->bCollideWorld() && (isPlayer(other) ? bBlockPlayers() : bBlockActors());

	// The player and projectiles are blocked by bBlockPlayers, everything else by bBlockActors
	return (blockedLikePlayer(this) ? other->bBlockPlayers() : other->bBlockActors()) &&
		(blockedLikePlayer(other) ? bBlockPlayers() : bBlockActors());
}

// Where a brush actor is in the world: UModel::GetCollisionBoundingBox, the box stored with the brush model (built
// from its polygons) placed like the actor, as the collision hash places movers. A box around the model's Points
// instead could be far too big: the short GridMovers in HP2's Ch1Rictusempra have points no polygon uses some 1280
// units away, so every push hit a wall at once. A brush without a stored box is bounded by its polygons.
bool UActor::GetBrushWorldBounds(vec3& bmin, vec3& bmax)
{
	UBrush* brush = UObject::TryCast<UBrush>(this);
	UModel* model = Brush();
	if (!brush || !model)
		return false;

	mat4 objectToWorld = mat4::translate(Location()) * Coords::Rotation(Rotation()).ToMatrix() * mat4::scale(brush->MainScale().Scale) * mat4::translate(-PrePivot());
	if (model->BoundingBox.IsValid)
	{
		BBox box = model->BoundingBox.transform(objectToWorld);
		bmin = box.min;
		bmax = box.max;
		return true;
	}

	bool found = false;
	bmin = vec3(1e9f);
	bmax = vec3(-1e9f);
	if (model->Polys)
	{
		for (const Poly& poly : model->Polys->Polys)
		{
			for (const vec3& p : poly.Vertices)
			{
				vec3 world = (objectToWorld * vec4(p, 1.0f)).xyz();
				bmin = vec3(std::min(bmin.x, world.x), std::min(bmin.y, world.y), std::min(bmin.z, world.z));
				bmax = vec3(std::max(bmax.x, world.x), std::max(bmax.y, world.y), std::max(bmax.z, world.z));
				found = true;
			}
		}
	}
	return found;
}

// HP2's MoveActor also sweeps movers along their moves: the brush's bounding box (shrunk by 0.51) against the actors
// when the mover collides with actors, and against the level when it collides with the world (GridMovers do, so they
// stop at the walls of their puzzle). Movers whose MoverEncroachType is one of HP2's "Really" ones (4 and up) don't
// sweep and only encroach, like in other UE1 games. The move stops at the first thing the mover is blocked by.
CollisionHit UActor::SweepHP2Mover(const vec3& delta)
{
	UMover* mover = UObject::TryCast<UMover>(this);
	vec3 bmin, bmax;
	if (!mover || mover->MoverEncroachType() > 3 || !(bCollideActors() || bCollideWorld()) || !GetBrushWorldBounds(bmin, bmax))
		return {};

	vec3 center = (bmin + bmax) * 0.5f;
	vec3 extent = (bmax - bmin) * 0.5f - 0.51f;
	if (extent.x <= 0.0f || extent.y <= 0.0f || extent.z <= 0.0f)
		return {};

	// The collision system sweeps boxes with a square base. That fits the square GridMover blocks, but a thin door gets
	// a box as deep as it is wide: Ch1Rictusempra's snail-hole doors, 7 units thick, stuck on the candles on the wall
	// above them. So an actor hit counts only where the mover's real box, moved along delta, meets the actor's bounds.
	CollisionHit first;

	// The level is swept with the real box. Ch2Skurge's first GridMover is a 768 by 64 beam whose ends ride in slots in
	// the walls; a square box 768 deep reached into the walls in front and behind and blocked every push.
	if (bCollideWorld())
	{
		const double margin = 1.0; // like Collision.Trace, which stops a unit short of what it hits
		double dist = length(to_dvec3(delta));
		TraceAABBModel levelTrace;
		for (CollisionHit hit : levelTrace.Trace(XLevel()->Model, to_dvec3(center), 0.0, to_dvec3(delta) / dist, dist + margin, to_dvec3(extent), false))
		{
			hit.Fraction = (float)(std::max((double)hit.Fraction - margin, 0.0) / dist);
			if (hit.Fraction < first.Fraction)
				first = hit;
		}
	}

	if (!bCollideActors())
		return first;

	// What rides on this mover moves with it and never blocks it. Note that a->IsBasedOn(b) here means b stands on a
	// (directly or further up): asking it the other way round let Harry stop Ch3Diffindo's lift on every way up.

	// Other movers keep the collision system's sweep. It only traces movers along with the world (the level hits it also
	// returns are skipped here); with actors alone a falling GridMover dropped through Ch2Skurge's see-saw.
	for (const CollisionHit& hit : XLevel()->Collision.Trace(center, center + delta, extent.z, std::max(extent.x, extent.y), true, true, false))
	{
		if (hit.Actor && hit.Actor != this && hit.Actor->Brush() && !IsBasedOn(hit.Actor) && IsBlockedByHP2(hit.Actor) && hit.Fraction < first.Fraction)
			first = hit;
	}

	// Every other actor near the swept box is tested against the real box. A square box sweep also skips every actor it
	// starts out overlapping, even one it pushes further into: the Ectoplasma behind that beam never blocked it.
	vec3 sweptCenter = center + delta * 0.5f;
	vec3 sweptExtent = extent + vec3(std::abs(delta.x), std::abs(delta.y), std::abs(delta.z)) * 0.5f;
	float sweptRadius = std::sqrt(sweptExtent.x * sweptExtent.x + sweptExtent.y * sweptExtent.y);
	for (UActor* actor : XLevel()->Collision.CollidingActors(sweptCenter, sweptExtent.z, sweptRadius))
	{
		if (actor == this || actor->Brush() || IsBasedOn(actor) || !IsBlockedByHP2(actor))
			continue;

		// HP2's boxes are swept in their own frame (UBox::LineCheck). A mover that starts inside one is only stopped by a
		// move that ends deeper in: Entryhall_hub's dungeon bars open out of the Ectoplasma across the doorway.
		CollisionShape shape;
		bool hasShape = CollisionShape::Get(actor, shape);
		if (hasShape && shape.Type == CollisionShape::Box)
		{
			double time;
			vec3 normal;
			if (shape.SweepBox(to_dvec3(center), to_dvec3(delta), to_dvec3(extent), time, normal) && time < first.Fraction)
				first = CollisionHit((float)time, normal, actor, nullptr, nullptr);
			continue;
		}

		// The actor's oval cylinder, or its cylinder
		vec3 actorCenter = actor->Location();
		vec3 actorExtent(actor->CollisionRadius(), actor->CollisionRadius(), actor->CollisionHeight());
		if (hasShape)
			shape.GetBounds(actorCenter, actorExtent);
		vec3 boxMin = actorCenter - actorExtent - extent, boxMax = actorCenter + actorExtent + extent;
		float enter = 0.0f, leave = 1.0f;
		vec3 normal(0.0f);
		bool misses = false;
		for (int axis = 0; axis < 3 && !misses; axis++)
		{
			if (std::abs(delta[axis]) < 1e-6f)
			{
				misses = center[axis] < boxMin[axis] || center[axis] > boxMax[axis];
				continue;
			}
			float t0 = (boxMin[axis] - center[axis]) / delta[axis], t1 = (boxMax[axis] - center[axis]) / delta[axis];
			float sideNormal = -1.0f;
			if (t0 > t1)
			{
				std::swap(t0, t1);
				sideNormal = 1.0f;
			}
			if (t0 > enter)
			{
				enter = t0;
				normal = vec3(0.0f);
				normal[axis] = sideNormal;
			}
			leave = std::min(leave, t1);
			misses = enter > leave;
		}
		if (misses || enter >= first.Fraction)
			continue;

		// Starting inside the actor, UE1's cylinder line check (UPrimitive::LineCheck) only stops a move that heads further
		// in horizontally. Ch2Skurge's pit pads start overlapped by the EctoplasmaBIG above them and still sink.
		if (enter <= 0.0f && delta.x * (center.x - actorCenter.x) + delta.y * (center.y - actorCenter.y) >= -0.1f)
			continue;

		first = CollisionHit(enter, enter > 0.0f ? normal : -normalize(delta), actor, nullptr, nullptr);
	}
	return first;
}

CollisionHit UActor::TryMove(const vec3& delta, bool dryRun, bool isOwnBaseBlocking)
{
	// Static and non-movable objects can't move
	if (bStatic() || !bMovable())
	{
		CollisionHit hit;
		hit.Fraction = 0.0f;
		return hit;
	}

	// Avoid moving if movement is too small as the physics code doesn't like very small numbers
	if (dot(delta, delta) < 0.00000001f)
		return {};

	// A move to an infinite or undefined place doesn't happen. HP2 asks for one when a bean is picked up before the status
	// HUD has been drawn: StatusGroup.GetItemLocation divides by the HUD's canvas size, which is still 0.
	if (!std::isfinite(delta.x) || !std::isfinite(delta.y) || !std::isfinite(delta.z))
	{
		CollisionHit hit;
		hit.Fraction = 0.0f;
		return hit;
	}

	// Analyze what we will hit if we move as requested and stop if it is the level or a blocking actor
	bool useBlockPlayers = UObject::TryCast<UPlayerPawn>(this) || UObject::TryCast<UProjectile>(this);
	auto blocks = [&](UActor* other) -> bool
	{
		if (engine->LaunchInfo.IsHarryPotter2())
			return IsBlockedByHP2(other);
		if (useBlockPlayers || UObject::TryCast<UPlayerPawn>(other) || UObject::TryCast<UProjectile>(other))
			return other->bBlockPlayers() && bBlockPlayers();
		return other->bBlockActors() && bBlockActors();
	};
	CollisionHit blockingHit;
	CollisionHitList hits;
	if (!Brush())
	{
		vec3 from = Location();
		if (engine->LaunchInfo.IsHarryPotter2())
			from += CollisionShape::GetCylinderOffset(this);
		hits = XLevel()->Collision.Trace(from, from + delta, CollisionHeight(), CollisionRadius(), bCollideActors(), bCollideWorld(), false);
		if (bCollideWorld() || bBlockActors() || bBlockPlayers())
		{
			for (auto& hit : hits)
			{
				if (hit.Actor)
				{
					bool isBlocking = blocks(hit.Actor);

					// We never hit ourselves or anything moving along with us
					if (isBlocking && (isOwnBaseBlocking || !hit.Actor->IsBasedOn(this)) && !IsBasedOn(hit.Actor))
					{
						blockingHit = hit;
						break;
					}
				}
				else
				{
					blockingHit = hit;
					break;
				}
			}
		}
	}
	else if (engine->LaunchInfo.IsHarryPotter2())
	{
		blockingHit = SweepHP2Mover(delta);
	}

	if (dryRun)
		return blockingHit;

	vec3 actuallyMoved = delta * blockingHit.Fraction;
	vec3 OldLocation = Location();

	XLevel()->Collision.RemoveFromCollision(this);
	Location() += actuallyMoved;
	XLevel()->Collision.AddToCollision(this);

	for (size_t i = 0; i < BasedActors.size(); )
	{
		UActor* basedActor = BasedActors[i];
		basedActor->TryMove(actuallyMoved, false, false);
		// UnrealScript events triggered in TryMove can call methods such as SetBase or Destroy, so need to guard while iterating.
		if (i < BasedActors.size() && BasedActors[i] == basedActor)
			i++;
	}

	// Notify actor of encroachment
	if (Brush() && (bBlockPlayers() || bBlockActors() || bCollideActors()))
	{
		Array<UActor*> encroachingActors = XLevel()->Collision.EncroachingActors(this);
		for (UActor* actor : encroachingActors)
		{
			if (actor == this || actor->Brush())
				continue;

			bool isBlocking = blocks(actor);

			if (isBlocking)
			{
				bool stopMovement = CallEvent(this, EventName::EncroachingOn, { ExpressionValue::ObjectValue(actor) }).ToBool();
				if (stopMovement)
				{
					XLevel()->Collision.RemoveFromCollision(this);
					Location() = OldLocation;
					XLevel()->Collision.AddToCollision(this);

					CollisionHit hit;
					hit.Fraction = 0.0f;
					return hit;
				}
			}
		}

		for (UActor* actor : encroachingActors)
		{
			if (actor == this)
				continue;

			bool isBlocking = blocks(actor);

			if (isBlocking)
				CallEvent(actor, EventName::EncroachedBy, { ExpressionValue::ObjectValue(this) }).ToBool();
		}

		// HP2 movers touch what they now overlap without being blocked by it. Ch2Skurge's pit pads sink into the Mover
		// proximity triggers that open the way on. HP2's MoveActor really touches what the mover's sweep runs into (it calls
		// CheckEncroachment without touch notify), but touching from the sweep's box, 0.51 smaller, made the see-saw block
		// there land on its arm before setting off the trigger that lowers it more often. Movers with a "Really"
		// MoverEncroachType don't sweep, so they touch nothing: Adv11aCorridor's Stalactite02 wobbled into the trigger of the
		// crush-wall trap down the hallway.
		UMover* mover = UObject::TryCast<UMover>(this);
		if (engine->LaunchInfo.IsHarryPotter2() && bCollideActors() && !(mover && mover->MoverEncroachType() > 3))
		{
			for (UActor* actor : encroachingActors)
			{
				if (actor != this && actor->bCollideActors() && !blocks(actor) && !actor->IsBasedOn(this) && !IsBasedOn(actor))
					Touch(actor);
			}
		}
	}

	if (this == DebugTraceActor && blockingHit.Fraction < 1.0f)
		DebugTrace("blocked by " + (blockingHit.Actor ? blockingHit.Actor->Name.ToString() : std::string("the level")) + " after " + std::to_string(blockingHit.Fraction) +
			" of the move, normal (" + std::to_string(blockingHit.Normal.x) + "," + std::to_string(blockingHit.Normal.y) + "," + std::to_string(blockingHit.Normal.z) + ")");

	// Send bump notification if we hit an actor
	if (blockingHit.Actor)
	{
		if (DebugTraceTarget && blockingHit.Actor == DebugTraceTarget)
			LogMessage("[trace] " + DebugTraceTarget->Name.ToString() + " bumped by " + Name.ToString());
		if (!blockingHit.Actor->IsBasedOn(this))
		{
			CallEvent(blockingHit.Actor, EventName::Bump, { ExpressionValue::ObjectValue(this) });
			CallEvent(this, EventName::Bump, { ExpressionValue::ObjectValue(blockingHit.Actor) });
		}
	}

	// Send touch notifications for anything we crossed while moving
	for (auto& hit : hits)
	{
		if (hit.Fraction >= blockingHit.Fraction)
			break;

		if (hit.Actor && !hit.Actor->IsBasedOn(this) && !IsBasedOn(hit.Actor) && bCollideActors() && hit.Actor->bCollideActors())
		{
			// We can't touch stuff we are blocked by
			if (!blocks(hit.Actor))
				Touch(hit.Actor);
		}
	}

	// Untouch everything we aren't overlapping anymore
	if (engine->LaunchInfo.IsUnrealTournament_469())
	{
		for (const auto actor : Touching_UT469())
			if (actor && !IsOverlapping(actor))
				UnTouch(actor);
	}
	else
	{
		for (const auto actor : Touching())
			if (actor && !IsOverlapping(actor))
				UnTouch(actor);
	}

	UpdateActorZone();

	return blockingHit;
}

CollisionHit UActor::TryMoveSmooth(const vec3& delta)
{
	CollisionHit hit = TryMove(delta);
	if (hit.Fraction != 1.0f)
	{
		// We hit a slope. Try to follow it.
		vec3 alignedDelta = (delta - hit.Normal * dot(delta, hit.Normal)) * (1.0f - hit.Fraction);
		if (dot(delta, alignedDelta) >= 0.0f) // Don't end up going backwards
		{
			CollisionHit hit2 = TryMove(alignedDelta);
			return hit2; // XXX: does this break anything?
		}
	}

	return hit;
}

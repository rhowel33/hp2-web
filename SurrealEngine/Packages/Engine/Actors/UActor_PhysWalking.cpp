
#include "Precomp.h"
#include "UActor.h"
#include "Math/coords.h"
#include "VM/ScriptCall.h"
#include "Packages/Engine/Actors/Decoration/UDecoration.h"
#include "Packages/Engine/Actors/Info/ULevelInfo.h"
#include "Packages/Engine/Actors/Brush/UMover.h"
#include "Packages/Engine/Actors/Pawn/UPlayerPawn.h"
#include "Packages/Engine/Resources/Level/ULevel.h"
#include "Packages/Engine/Resources/Level/UModel.h"
#include "Packages/Engine/Resources/Textures/UTexture.h"
#include "Engine.h"

bool UActor::ShouldAbortJumping(UPawn* pawn, vec3 oldPosition, vec3 stepDownDelta)
{
	//check if we can still walk, if so, nothing changes
	if (TryStepToGround(stepDownDelta))
	{
		return false;
	}

	if (pawn->bCanJump())
	{
		CallEvent(this, EventName::MayFall);

		//the pawn decides to not jump over the ledge,
		//stop imediately and backtrack
		if (!pawn->bCanJump())
		{
			Velocity() = vec3(0.0f);
			Acceleration() = vec3(0.0f);
			TryMove(oldPosition - Location());
			return true;
		}
	}

	SetPhysics(PHYS_Falling);
	SetBase(nullptr, true);
	return false;
}

void UActor::TickLadder(float elapsed)
{
	UPawn* pawn = PreparePawnMovementTick();
	if (!pawn)
		return;

	// Update the actor velocity based on the acceleration and zone

	UZoneInfo* zone = Region().Zone;
	UPlayerPawn* player = UObject::TryCast<UPlayerPawn>(this);

	bool isCrouching = player && player->bIsWalking();
	float accelRate = pawn->AccelRate() * (isCrouching ? 0.3f : 1.0f);
	float maxSpeed = (player ? player->GroundSpeed() : pawn->GroundSpeed() * pawn->DesiredSpeed()) * (isCrouching ? 0.3f : 1.0f);
	ApplyMovementAcceleration(elapsed, accelRate, zone->ZoneGroundFriction(), maxSpeed);

	float timeLeft = elapsed;
	vec3 vel = Velocity() + zone->ZoneVelocity() * elapsed * 25.0f;

	vel.z += dot(vel, LadderDirection);

	if (length(vel))
	{
		for (int iteration = 0; timeLeft > 0.0f && iteration < 5; iteration++)
		{
			if (ShouldAbortMovementTick(PHYS_Walking))
				break;

			vec3 moveDelta = vel * timeLeft;

			CollisionHit hit = TryMove(moveDelta);
			timeLeft -= timeLeft * hit.Fraction;
			moveDelta = vel * timeLeft;

			if (hit.Fraction < 1.0f)
			{
				// We hit a wall
				FireHitWall(hit);

				vec3 alignedDelta = (moveDelta - hit.Normal * dot(moveDelta, hit.Normal)) * (1.0f - hit.Fraction);
				if (dot(moveDelta, alignedDelta) >= 0.0f) // Don't end up going backwards
				{
					hit = TryMove(alignedDelta);
					timeLeft -= timeLeft * hit.Fraction;
					if (hit.Fraction < 1.0f)
					{
						FireHitWall(hit);
					}
				}
				else
				{
					timeLeft = 0.0f;
				}
			}
		}
	}

	RecomputeVelocityFromDisplacement(elapsed);

	// Is the ladder still there?
	bool foundLadder = false;
	TraceFlags flags;
	flags.world = true;
	CollisionHitList hits = XLevel()->Collision.Trace(Location(), Location() + LadderDirection * (CollisionRadius() * 2.0f), CollisionHeight(), CollisionRadius(), bCollideActors(), bCollideWorld(), false);
	for (auto& hit : hits)
	{
		if (!hit.Actor && hit.Node && hit.Node->Surf >= 0)
		{
			const BspSurface& surface = engine->Level->Model->Surfaces[hit.Node->Surf];
			if (surface.Material && surface.Material->Outer() && surface.Material->Outer()->Name == "Ladder")
			{
				foundLadder = true;
				break;
			}
		}
	}
	if (!foundLadder)
		LadderMode = false;
}

// HP2's APawn::Mount, called from the walking (stepUp) and falling physics when a pawn hits a wall. A wall can be
// climbed when its surface has poly flag 0x1000 (UE1's PF_BigWavy, which HP2 uses to mark climbable surfaces), the
// pawn faces it, and there is a ledge at most MaxMountHeight up that it can rise to and then move over.
const uint32_t PF_HP2Mountable = 0x00001000;

// HP2's lookup of the polygon a pawn bumped into (what APawn::Mount reads the poly flags from). The trace only says
// which plane was hit, and every polygon on a plane is chained to it through iPlane, whichever way it faces. The
// polygon that was hit is the first on the chain that faces the way of the hit and contains the location of the hit,
// give or take the tolerance (Mount uses the pawn's largest extent). Movers are searched in their brush's own space.
uint32_t UActor::GetHitSurfaceFlags(const CollisionHit& hit, const vec3& hitLocation, float tolerance)
{
	const BspSurface* surface = GetHitSurface(hit, hitLocation, tolerance);
	return surface ? surface->PolyFlags : 0;
}

const BspSurface* UActor::GetHitSurface(const CollisionHit& hit, const vec3& hitLocation, float tolerance)
{
	UModel* model = hit.Actor ? hit.Actor->Brush() : XLevel()->Model;
	if (!model || !hit.Node || model->Nodes.empty())
		return nullptr;
	if (hit.Node < &model->Nodes.front() || hit.Node > &model->Nodes.back())
		return nullptr;

	vec3 location = hitLocation;
	vec3 normal = hit.Normal;
	if (UMover* mover = UObject::TryCast<UMover>(hit.Actor))
	{
		// The inverse of what TraceTest does to trace a mover's brush
		mat4 rotateWorldToObj = mat4::transpose(Coords::Rotation(mover->Rotation()).ToMatrix());
		vec3 scale = mover->MainScale().Scale;
		location = (rotateWorldToObj * vec4(location - mover->Location(), 1.0f)).xyz() / scale + mover->PrePivot();
		normal = normalize((rotateWorldToObj * vec4(normal * scale, 1.0f)).xyz());
	}

	// The trace reports the leaf whose collision hull it entered. The plane it hit is the hull plane facing the way of
	// the hit that the location is furthest out of (the leaf itself if none faces that way, as when a bevel was hit).
	int planeIndex = (int)(hit.Node - &model->Nodes.front());
	if (hit.Node->CollisionBound >= 0 && hit.Node->CollisionBound < (int)model->LeafHulls.size())
	{
		float furthest = -1e30f;
		const int32_t* hullIndexList = &model->LeafHulls[hit.Node->CollisionBound];
		for (int i = 0; hullIndexList[i] >= 0; i++)
		{
			int32_t hullIndex = hullIndexList[i];
			bool flip = (hullIndex & 0x4000'0000) != 0;
			hullIndex &= ~0x4000'0000;
			if (hullIndex < 0 || hullIndex >= (int)model->Nodes.size())
				continue;
			const BspNode& planeNode = model->Nodes[hullIndex];
			float sign = flip ? -1.0f : 1.0f;
			vec3 planeNormal = vec3(planeNode.PlaneX, planeNode.PlaneY, planeNode.PlaneZ) * sign;
			float distance = dot(planeNormal, location) - planeNode.PlaneW * sign;
			if (dot(planeNormal, normal) > 0.99f && distance > furthest)
			{
				furthest = distance;
				planeIndex = hullIndex;
			}
		}
	}

	auto contains = [&](const BspNode& node, const vec3& planeNormal)
	{
		// Inside every edge, give or take the tolerance. The winding is taken to be the other way round if the point
		// is outside the first edge.
		float side = 1.0f;
		vec3 prev = model->Points[model->Vertices[node.VertPool + node.NumVertices - 1].Vertex];
		for (int i = 0; i < node.NumVertices; i++)
		{
			vec3 cur = model->Points[model->Vertices[node.VertPool + i].Vertex];
			vec3 edgeNormal = cross(planeNormal, cur - prev);
			if (dot(edgeNormal, edgeNormal) >= 1e-8f)
				edgeNormal = normalize(edgeNormal);
			if (dot(location - cur, edgeNormal) * side < -tolerance)
			{
				if (i != 0)
					return false;
				side = -1.0f;
			}
			prev = cur;
		}
		return true;
	};

	for (int index = planeIndex, count = 0; index >= 0 && index < (int)model->Nodes.size() && count < (int)model->Nodes.size(); index = model->Nodes[index].Plane, count++)
	{
		const BspNode& node = model->Nodes[index];
		vec3 planeNormal(node.PlaneX, node.PlaneY, node.PlaneZ);
		if (node.NumVertices > 0 && dot(planeNormal, normal) >= 0.99f && contains(node, planeNormal))
			return node.Surf >= 0 && node.Surf < (int)model->Surfaces.size() ? &model->Surfaces[node.Surf] : nullptr;
	}
	return nullptr;
}

// HP2's AActor::execTraceTexture: a zero extent trace against the level only (TRACE_Level), returning the texture of
// the surface it hit and, in Flags, the surface's PolyFlags with the texture's. harry and HChar trace 128 units down
// for the footstep and landing sounds (Texture.FootstepSound). It returns None, with Flags 0, when no surface was hit.
UTexture* UActor::TraceTexture(const vec3& traceEnd, const vec3& traceStart, int& flags)
{
	flags = 0;
	TraceFlags traceFlags;
	traceFlags.world = true;
	CollisionHit hit = XLevel()->Collision.TraceFirstHit(traceStart, traceEnd, this, vec3(0.0f), traceFlags);
	if (!hit.Node || (hit.Actor && hit.Actor != Level())) // a world hit reports the LevelInfo as its actor
		return nullptr;
	hit.Actor = nullptr;

	const BspSurface* surface = GetHitSurface(hit, traceStart + (traceEnd - traceStart) * hit.Fraction, 1.0f);
	if (!surface)
		return nullptr;
	flags = (int)(surface->PolyFlags | (surface->Material ? surface->Material->PolyFlags() : 0));
	return surface->Material;
}

bool UActor::FindHP2Mount(UPawn* pawn, const vec3& location, const Rotator& rotation, const CollisionHit& wallHit, vec3& delta, bool ignoreSurfaceFlags, std::string* debug)
{
	// The debugger's "ledges probe" asks why a wall can't be climbed
	auto note = [&](const auto& text) { if (debug) *debug += text() + "\n"; };
	auto vecstr = [](const vec3& v) { return "(" + std::to_string((int)v.x) + "," + std::to_string((int)v.y) + "," + std::to_string((int)v.z) + ")"; };
	static PropertyDataOffset mountOffset = pawn->GetPropertyDataOffset("MaxMountHeight");
	if (mountOffset.DataOffset == ~(size_t)0)
		return false;
	float maxMount = pawn->Value<float>(mountOffset);
	if (maxMount <= 0.0f || wallHit.Normal.z <= -0.1f || wallHit.Normal.z >= 0.7f)
	{
		note([&] { return "wall normal z " + std::to_string(wallHit.Normal.z) + " or MaxMountHeight " + std::to_string(maxMount) + " rejected"; });
		return false;
	}

	// Facing the wall
	vec3 forward, right, up;
	Coords::Rotation(rotation).GetAxes(forward, right, up);
	if (dot(forward, wallHit.Normal) >= 0.0f)
	{
		note([] { return std::string("not facing the wall"); });
		return false;
	}

	uint32_t surfaceFlags = GetHitSurfaceFlags(wallHit, location, std::max(CollisionRadius(), CollisionHeight()));
	note([&] { return "wall surface flags " + std::to_string(surfaceFlags); });
	if (!ignoreSurfaceFlags && (surfaceFlags & PF_HP2Mountable) == 0)
		return false;

	vec3 into(-wallHit.Normal.x, -wallHit.Normal.y, 0.0f);
	if (dot(into, into) >= 1e-8f)
		into = normalize(into);

	// The traces only see the level and movers
	float radius = CollisionRadius();
	float height = CollisionHeight();
	auto firstHit = [&](const vec3& from, const vec3& to) -> CollisionHit
	{
		for (const CollisionHit& hit : XLevel()->Collision.Trace(from, to, height, radius, true, true, false))
		{
			if (!hit.Actor || (hit.Actor->Brush() && hit.Actor != pawn))
				return hit;
		}
		return CollisionHit();
	};

	// Down from MaxMountHeight above a spot two radii into the wall, onto the top of the ledge
	vec3 vertical(0.0f, 0.0f, maxMount);
	vec3 from = location + vertical + into * (maxMount * wallHit.Normal.z + radius * 2.0f);
	vec3 to = location + into * (radius * 2.0f);
	CollisionHit top = firstHit(from, to);
	note([&] { return "down sweep " + vecstr(from) + " -> " + vecstr(to) + " fraction " + std::to_string(top.Fraction); });
	if (top.Fraction >= 1.0f)
		return false;
	vec3 ledge = from + (to - from) * top.Fraction;

	float minClimb = Physics() == PHYS_Falling ? 0.0f : pawn->MaxStepHeight();
	note([&] { return "ledge " + vecstr(ledge) + " climb " + std::to_string(ledge.z - location.z); });
	if (ledge.z - location.z < minClimb)
		return false;

	// Room to rise straight up to the ledge, then to move over onto it
	vec3 raised(location.x, location.y, ledge.z + 2.0f);
	vec3 onLedge(ledge.x, ledge.y, ledge.z + 2.0f);
	float riseFraction = firstHit(location, raised).Fraction;
	note([&] { return "rise fraction " + std::to_string(riseFraction); });
	if (riseFraction < 1.0f)
		return false;
	float overFraction = firstHit(raised, onLedge).Fraction;
	note([&] { return "over fraction " + std::to_string(overFraction); });
	if (overFraction < 1.0f)
		return false;

	delta = onLedge - location;
	return true;
}

bool UActor::TryHP2Mount(UPawn* pawn, const CollisionHit& hit)
{
	// Mount only climbs the level and movers: it reads the climbable flag from a BSP surface (Hit.Primitive must be a
	// UModel). A blocking volume whose side is flush with a climbable wall can come out of the move's trace ahead of
	// the wall; in Ch1Rictusempra BlockPlayer6 fills the pit under the crab pillars, its sides flush with theirs, and
	// Harry could never climb the lowered pillars. Then climb the level or mover surface right behind the volume.
	CollisionHit wall = hit;
	if (hit.Actor && !hit.Actor->Brush())
	{
		wall = CollisionHit();
		vec3 start = Location();
		for (const CollisionHit& behind : XLevel()->Collision.Trace(start, start - hit.Normal * 2.0f, CollisionHeight(), CollisionRadius(), true, true, false))
		{
			if (!behind.Actor || (behind.Actor->Brush() && behind.Actor != this))
			{
				wall = behind;
				break;
			}
		}
		if (wall.Fraction >= 1.0f)
			return false;
	}

	vec3 delta;
	if (!FindHP2Mount(pawn, Location(), Rotation(), wall, delta))
		return false;

	// Stand on what we climb (harry's Mount stores Base as MountBase, so he rides movers up)
	SetBase(wall.Actor ? wall.Actor : Level(), true);
	CallEvent(pawn, "Mount", { ExpressionValue::VectorValue(delta) });
	return true;
}

void UActor::TickWalking(float elapsed)
{
	if (LadderMode)
	{
		TickLadder(elapsed);
		return;
	}

	// Only pawns can walk!
	UPawn* pawn = PreparePawnMovementTick();
	if (!pawn)
		return;

	// Update the actor velocity based on the acceleration and zone

	UZoneInfo* zone = Region().Zone;
	UPlayerPawn* player = UObject::TryCast<UPlayerPawn>(this);
	bool isCrouching = player && player->bIsWalking();

	Velocity().z = 0.0f;

	float accelRate = pawn->AccelRate() * (isCrouching ? 0.3f : 1.0f);
	float maxSpeed = (player ? player->GroundSpeed() : pawn->GroundSpeed() * pawn->DesiredSpeed()) * (isCrouching ? 0.3f : 1.0f);
	ApplyMovementAcceleration(elapsed, accelRate, zone->ZoneGroundFriction(), maxSpeed);

	Velocity().z = 0.0f;

	// The classic step up, move and step down algorithm:

	float gravityDirection = zone->ZoneGravity().z > 0.0f ? 1.0f : -1.0f;
	vec3 stepUpDelta(0.0f, 0.0f, -gravityDirection * pawn->MaxStepHeight());
	vec3 stepDownDelta(0.0f, 0.0f, gravityDirection * pawn->MaxStepHeight() * stepDownDeltaFactor);

	// "Step up and move" as long as we have time left and only hitting surfaces with low enough slope that it could be walked
	float timeLeft = elapsed;
	vec3 vel = Velocity() + zone->ZoneVelocity() * elapsed * 25.0f;

	//old position for tracking
	vec3 oldPosition = Location();

	//included Z in check - if its not 0 due to Zone properties, no action would have been taken previously
	//could lead to latend bugs
	if (length(vel) > 0)
	{
		for (int iteration = 0; timeLeft > 0.0f && iteration < 5; iteration++)
		{
			if (ShouldAbortMovementTick(PHYS_Walking))
				break;

			vec3 moveDelta = vel * timeLeft;

			//movement logic was inverted, causing overhaed buttons to be to easy to push
			// -> kevlar suit button in VortexRikers activates by moving under it
			//alternative approach: first move without stepUp -> only step up on collision
			//also yields a simpler code path since it avoids the need for "headbump" checks

			// try move forward
			CollisionHit hit = TryMove(moveDelta);
			timeLeft -= timeLeft * hit.Fraction;
			moveDelta = vel * timeLeft;

			if (engine->LaunchInfo.IsDeusEx() && !hit.Actor && hit.Node && hit.Node->Surf >= 0)
			{
				const BspSurface& surface = engine->Level->Model->Surfaces[hit.Node->Surf];
				if (surface.Material && surface.Material->Outer() && surface.Material->Outer()->Name == "Ladder")
				{
					LadderMode = true;
					LadderDirection = -hit.Normal;
					return;
				}
			}

			//check for fall and backtrack
			if (ShouldAbortJumping(pawn, oldPosition, stepDownDelta))
				return;

			// if hit, step up and try again - maybe there was a ledge to get over
			if (hit.Fraction < 1.0f)
			{
				// HP2's stepUp first tries to climb whatever was hit
				if (engine->LaunchInfo.IsHarryPotter2() && TryHP2Mount(pawn, hit))
					return;

				TryMove(stepUpDelta);
				oldPosition = Location();
				hit = TryMove(moveDelta);
				timeLeft -= timeLeft * hit.Fraction;

				//check for fall and backtrack
				if (ShouldAbortJumping(pawn, oldPosition, stepDownDelta * 2.0f))
				{
					TryMove(-stepUpDelta);
					return;
				}

				// move back down to original vertical position
				TryMove(-stepUpDelta);
			}

			oldPosition = Location();

			if (hit.Fraction < 1.0f)
			{
				if (player && hit.Actor)
				{
					if (UObject::IsType<UDecoration>(hit.Actor) && UObject::Cast<UDecoration>(hit.Actor)->bPushable() && dot(hit.Normal, moveDelta) < -0.9f)
					{
						// We hit a pushable decoration that is facing our movement direction

						//why does hitting a pushable decoration set the teleport flag?
						bJustTeleported() = true;
						vel = Velocity() = Velocity() * Mass() / (Mass() + hit.Actor->Mass());
						FireHitWall(hit);
						timeLeft = 0.0f;
					}
					else if (hit.Actor->bCollideActors() && hit.Actor->CollisionHeight() > 0.0f && hit.Actor->CollisionRadius() > 0.0f)
					{
						// TODO: We hit a non-movable actor

					}
				}
				else if (hit.Normal.z < 0.2f && hit.Normal.z > -0.2f)
				{
					// HP2: walking into a ledge Harry can climb
					if (engine->LaunchInfo.IsHarryPotter2() && TryHP2Mount(pawn, hit))
						return;

					// We hit a wall
					FireHitWall(hit);

					vec3 alignedDelta = (moveDelta - hit.Normal * dot(moveDelta, hit.Normal)) * (1.0f - hit.Fraction);
					if (dot(moveDelta, alignedDelta) >= 0.0f) // Don't end up going backwards
					{
						hit = TryMove(alignedDelta);
						timeLeft -= timeLeft * hit.Fraction;
						if (hit.Fraction < 1.0f)
						{
							FireHitWall(hit);
						}
					}
					else
					{
						timeLeft = 0.0f;
					}
				}
			}

			//check for fall and backtrack
			if (ShouldAbortJumping(pawn, oldPosition, stepDownDelta))
				return;
		}
	}
	else
	{
		// Can we reach the ground from here?
		if (!TryStepToGround(stepDownDelta))
		{
			SetPhysics(PHYS_Falling);
			SetBase(nullptr, true);
		}
	}

	RecomputeVelocityFromDisplacement(elapsed);
	Velocity().z = 0.0f;
}

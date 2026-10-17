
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

uint32_t UActor::GetHitSurfaceFlags(const CollisionHit& hit)
{
	UModel* model = hit.Actor ? hit.Actor->Brush() : XLevel()->Model;
	if (!model || !hit.Node || model->Nodes.empty())
		return 0;
	if (hit.Node < &model->Nodes.front() || hit.Node > &model->Nodes.back())
		return 0;

	auto surfaceFlags = [&](const BspNode* node) -> uint32_t
	{
		return node->Surf >= 0 && node->Surf < (int)model->Surfaces.size() ? model->Surfaces[node->Surf].PolyFlags : 0;
	};

	// The hit names the node whose collision hull was touched; prefer the surface of the hull plane that was hit
	uint32_t flags = surfaceFlags(hit.Node);
	if (hit.Node->CollisionBound >= 0 && hit.Node->CollisionBound < (int)model->LeafHulls.size())
	{
		const int32_t* hullIndexList = &model->LeafHulls[hit.Node->CollisionBound];
		for (int i = 0; hullIndexList[i] >= 0; i++)
		{
			int32_t hullIndex = hullIndexList[i];
			bool flip = (hullIndex & 0x4000'0000) != 0;
			hullIndex &= ~0x4000'0000;
			if (hullIndex < 0 || hullIndex >= (int)model->Nodes.size())
				continue;
			const BspNode& planeNode = model->Nodes[hullIndex];
			vec3 normal(planeNode.PlaneX, planeNode.PlaneY, planeNode.PlaneZ);
			if (flip)
				normal = -normal;
			if (dot(normal, hit.Normal) > 0.99f)
				return surfaceFlags(&planeNode) | (flags & PF_HP2Mountable);
		}
	}
	return flags;
}

bool UActor::FindHP2Mount(UPawn* pawn, const vec3& location, const Rotator& rotation, const CollisionHit& wallHit, vec3& delta, bool ignoreSurfaceFlags)
{
	static PropertyDataOffset mountOffset = pawn->GetPropertyDataOffset("MaxMountHeight");
	if (mountOffset.DataOffset == ~(size_t)0)
		return false;
	float maxMount = pawn->Value<float>(mountOffset);
	if (maxMount <= 0.0f || wallHit.Normal.z <= -0.1f || wallHit.Normal.z >= 0.7f)
		return false;

	// Facing the wall
	vec3 forward, right, up;
	Coords::Rotation(rotation).GetAxes(forward, right, up);
	if (dot(forward, wallHit.Normal) >= 0.0f)
		return false;

	if (!ignoreSurfaceFlags && (GetHitSurfaceFlags(wallHit) & PF_HP2Mountable) == 0)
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
	if (top.Fraction >= 1.0f)
		return false;
	vec3 ledge = from + (to - from) * top.Fraction;

	float minClimb = Physics() == PHYS_Falling ? 0.0f : pawn->MaxStepHeight();
	if (ledge.z - location.z < minClimb)
		return false;

	// Room to rise straight up to the ledge, then to move over onto it
	vec3 raised(location.x, location.y, ledge.z + 2.0f);
	vec3 onLedge(ledge.x, ledge.y, ledge.z + 2.0f);
	if (firstHit(location, raised).Fraction < 1.0f || firstHit(raised, onLedge).Fraction < 1.0f)
		return false;

	delta = onLedge - location;
	return true;
}

bool UActor::TryHP2Mount(UPawn* pawn, const CollisionHit& hit)
{
	vec3 delta;
	if (!FindHP2Mount(pawn, Location(), Rotation(), hit, delta))
		return false;

	// Stand on what we climb (harry's Mount stores Base as MountBase, so he rides movers up)
	SetBase(hit.Actor ? hit.Actor : Level(), true);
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

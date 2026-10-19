
#include "Precomp.h"
#include "UPawn.h"
#include "VM/ScriptCall.h"
#include "VM/Frame.h"
#include "Packages/Core/UClass.h"
#include "Packages/Engine/Actors/Info/ULevelInfo.h"
#include "Packages/Engine/Actors/Inventory/UWeapon.h"
#include "Utils/Logger.h"
#include "Math/coords.h"
#include "Engine.h"

void UPawn::Tick(float elapsed)
{
	MoveTimer() -= elapsed;

	if (StateFrame)
	{
		LatentRunState latentState = StateFrame->GetLatentState();
		if (latentState == LatentRunState::MoveTo)
		{
			TickRotateTo(Focus());
			if (TickMoveTo(Destination()))
				StateFrame->SetLatentState(LatentRunState::Continue);
		}
		else if (latentState == LatentRunState::MoveToward)
		{
			if (MoveTarget())
			{
				Focus() = MoveTarget()->Location();
				TickRotateTo(Focus());
				if (TickMoveTo(MoveTarget()->Location()))
					StateFrame->SetLatentState(LatentRunState::Continue);
			}
			else
			{
				StateFrame->SetLatentState(LatentRunState::Continue);
			}
		}
		else if (latentState == LatentRunState::StrafeTo)
		{
			TickRotateTo(Focus());
			if (TickMoveTo(Destination()))
				StateFrame->SetLatentState(LatentRunState::Continue);
		}
		else if (latentState == LatentRunState::StrafeFacing)
		{
			if (engine->LaunchInfo.ue1Version > 219 && FaceTarget())
			{
				Focus() = FaceTarget()->Location();
				TickRotateTo(Focus());
				vec3 oldDest = Destination();
				if (TickMoveTo(Destination()))
					StateFrame->SetLatentState(LatentRunState::Continue);
				Destination() = oldDest;
			}
			else if (engine->LaunchInfo.ue1Version <= 219)
			{
				// How did StrafeFacing work in this version? We don't have FaceTarget.
				LogUnimplemented("StrafeFacing not implemented for old versions");
				StateFrame->SetLatentState(LatentRunState::Continue);
			}
			else
			{
				StateFrame->SetLatentState(LatentRunState::Continue);
			}
		}
		else if (latentState == LatentRunState::TurnTo)
		{
			if (TickRotateTo(Focus()))
				StateFrame->SetLatentState(LatentRunState::Continue);
		}
		else if (latentState == LatentRunState::TurnToward)
		{
			if (engine->LaunchInfo.ue1Version > 219 && FaceTarget())
			{
				Focus() = FaceTarget()->Location();
				if (TickRotateTo(FaceTarget()->Location()))
					StateFrame->SetLatentState(LatentRunState::Continue);
			}
			else if (engine->LaunchInfo.ue1Version <= 219)
			{
				// How did StrafeFacing work in this version? We don't have FaceTarget.
				LogUnimplemented("TurnToward not implemented for old versions");
				StateFrame->SetLatentState(LatentRunState::Continue);
			}
			else
			{
				StateFrame->SetLatentState(LatentRunState::Continue);
			}
		}
		else if (latentState == LatentRunState::WaitForLanding)
		{
			if (Physics() != PHYS_Falling)
			{
				StateFrame->SetLatentState(LatentRunState::Continue);
			}
			else
			{
				// To do: need to send a LongFall event if the fall state lasts long enough
			}
		}
	}

	UActor::Tick(elapsed);

	if (bIsPlayer() && Role() >= ROLE_AutonomousProxy)
	{
		if (engine->LaunchInfo.ue1Version < 400 || bViewTarget())
			CallEvent(this, EventName::UpdateEyeHeight, { ExpressionValue::FloatValue(elapsed) });
		else
			ViewRotation() = Rotation();
	}

	if (Weapon())
	{
		Weapon()->Location() = Location();
		Weapon()->UpdateActorZone();
	}

	if (Role() == ROLE_Authority)
	{
		if (PainTime() > 0.0f)
		{
			PainTime() = std::max(PainTime() - elapsed, 0.0f);
			if (PainTime() == 0.0f)
				CallEvent(this, EventName::PainTimer);
		}
		if (SpeechTime() > 0.0f)
		{
			SpeechTime() = std::max(SpeechTime() - elapsed, 0.0f);
			if (SpeechTime() == 0.0f)
				CallEvent(this, EventName::SpeechTimer);
		}
		if (engine->LaunchInfo.ue1Version >= 436 && bAdvancedTactics())
			CallEvent(this, EventName::UpdateTactics, { ExpressionValue::FloatValue(elapsed) });


		SightCounter() -= elapsed;
		if (SightCounter() <= 0.0f)
		{
			//apply random offest to pawns sight counter so not all
			//pawns get evaluated at the same frame 
			//numbers are arbitrarily picked -> if it causes perf. problems, 
			//maybe switch to using some limit of how many pawns can be evaluated 
			//every frame
			SightCounter() += 0.4f - 0.2f * (static_cast <float> (rand()) / static_cast <float> (RAND_MAX));

			//search for target, if the pawn has an event to see them
			if (IsEventEnabled(EventName::SeePlayer))
			{
				//search every pawn in the map, if they are visible fire the related event
				for (UPawn* other = Level()->PawnList(); other; other = other->nextPawn())
				{
					//skip self, dead pawns and the currenty chosen enemy (handeld by the if(Enemy()) branch)
					if (other == this || other == Enemy() || other->Health() <= 0)
						continue;
					//if the enemy pawn is visible, notify the Unreal scrip about it
					if (CanSee(other))
						CallEvent(this, EventName::SeePlayer, { ExpressionValue::ObjectValue(other) });
				}
			}

			//if the pawn already has an enemy, update its tracking data
			if (Enemy())
			{
				if (CanSee(Enemy()))
				{
					LastSeenPos() = Enemy()->Location();
					LastSeeingPos() = Location();
					if (engine->LaunchInfo.ue1Version > 219)
						LastSeenTime() = Level()->TimeSeconds();
				}
				else if (IsEventEnabled(EventName::EnemyNotVisible))
				{
					CallEvent(this, EventName::EnemyNotVisible);
				}
			}
		}
	}
}

void UPawn::TickRotating(float elapsed)
{
	if (Physics() == PHYS_Spider)
		return;

	if (engine->LaunchInfo.IsHarryPotter2())
	{
		// HP2's APawn::performPhysics leaves the flags alone: a pawn that isn't the player only turns to DesiredRotation
		// with bRotateToDesired, and bFixedRotationDir without it spins like any actor. The duellists, the basilisk and
		// the tentacula limbs turn it off and face where their scripts put them while MoveTo moves them.
		if (!bRotateToDesired() && bFixedRotationDir())
		{
			UActor::TickRotating(elapsed);
			return;
		}
		// The player runs physicsRotation every tick (it also banks him), everyone else only while turning
		if (!IsA("PlayerPawn") && (!bRotateToDesired() || Rotation() == DesiredRotation()))
			return;
		TickRotatingHP2(elapsed);
		return;
	}

	bRotateToDesired() = true;
	bFixedRotationDir() = false;

	if (Rotation() == DesiredRotation())
		return;

	Rotator rot = Rotation();

	if ((DesiredRotation().Yaw & 0xffff) != (rot.Yaw & 0xffff))
	{
		rot.Yaw = Rotator::TurnToShortest(rot.Yaw, DesiredRotation().Yaw, (int)std::abs(RotationRate().Yaw * elapsed));
	}

	if ((DesiredRotation().Pitch & 0xffff) != (rot.Pitch & 0xffff))
	{
		rot.Pitch = DesiredRotation().Pitch & 0xffff;
		if (rot.Pitch < 0x8000)
		{
			rot.Pitch = std::max(rot.Pitch, RotationRate().Pitch);
		}
		else if (rot.Pitch < 0x10000 - RotationRate().Pitch)
		{
			rot.Pitch = 0x10000 - RotationRate().Pitch;
		}
	}

	// To do: apply RotationRate().Roll

	Rotation() = rot;

	if (Rotation() == DesiredRotation())
	{
		CallEvent(this, EventName::EndedRotation);
	}
}

void UPawn::TickRotatingHP2(float elapsed)
{
	// HP2's APawn::physicsRotation: yaw and pitch turn toward DesiredRotation at RotationRate. A move made while falling
	// gives the pawn a pitch (rotateToward only flattens it for walking pawns), e.g. Harry dropping out of the pipe at
	// the start of Adv11aCorridor, and it turns back to 0 once he walks again.
	// The float to int conversions round to nearest like the original (a truncated roll never levels out)
	auto round = [](float value) { return (int)std::lround(value); };
	bool wasAtDesired = Rotation() == DesiredRotation();
	Rotator rot = Rotation();

	if (DesiredRotation().Yaw != rot.Yaw)
		rot.Yaw = Rotator::TurnToShortest(rot.Yaw, DesiredRotation().Yaw, std::abs(round(RotationRate().Yaw * elapsed)));
	if (DesiredRotation().Pitch != rot.Pitch)
		rot.Pitch = Rotator::TurnToShortest(rot.Pitch, DesiredRotation().Pitch, std::abs(round(RotationRate().Pitch * elapsed)));

	// Roll banks into the sideways acceleration, at most RotationRate.Roll, and levels out when the pawn is slow or
	// stops accelerating
	if (RotationRate().Roll < 1)
	{
		rot.Roll = 0;
	}
	else
	{
		vec3 accel = elapsed > 0.0f ? (Velocity() - PhysicsOldVelocity) * (1.0f / elapsed) : vec3(0.0f);
		bool slowWalk = Physics() == PHYS_Walking && dot(Velocity(), Velocity()) < 40000.0f;
		if (slowWalk || dot(accel, accel) <= 10000.0f)
		{
			float smooth = std::min(8.0f * elapsed, 1.0f);
			if (rot.Roll < 0x8000)
				rot.Roll = round(rot.Roll * (1.0f - smooth));
			else
				rot.Roll = round(rot.Roll + (0x10000 - rot.Roll) * smooth);
		}
		else
		{
			float maxRoll = Physics() == PHYS_Walking ? 4096.0f : 28000.0f;
			vec3 x, y, z;
			Coords::Rotation(Rotator(rot.Pitch, rot.Yaw, 0)).GetAxes(x, y, z);
			float side = dot(accel, y);
			float bank = AccelRate() != 0.0f ? side * maxRoll / AccelRate() : 0.0f;
			int targetRoll;
			if (side > 0.0f)
				targetRoll = std::min(round(bank), RotationRate().Roll);
			else
				targetRoll = std::max(round(bank + 65536.0f), 0x10000 - RotationRate().Roll);

			// Blend from the current roll on the same side of zero as the target
			int curRoll = Rotation().Roll & 0xffff;
			if (targetRoll <= 0x8000)
			{
				if (curRoll > 0x8000)
					curRoll -= 0x10000;
			}
			else if (curRoll < 0x8000)
			{
				curRoll += 0x10000;
			}
			float smooth = std::min(5.0f * elapsed, 1.0f);
			rot.Roll = round(targetRoll * smooth + curRoll * (1.0f - smooth));
		}
	}

	Rotation() = rot;

	if (!wasAtDesired && Rotation() == DesiredRotation())
	{
		CallEvent(this, EventName::EndedRotation);
	}
}

bool UPawn::TickRotateTo(const vec3& target)
{
	if (Physics() == PHYS_Spider)
		return true;

	DesiredRotation() = Rotator::FromVector(target - Location());

	if (Physics() == PHYS_Walking && (!MoveTarget() || !MoveTarget()->IsA("Pawn")))
	{
		DesiredRotation().Pitch = 0;
	}

	int doneAngle = 2000;
	return (std::abs(DesiredRotation().Yaw - (Rotation().Yaw & 0xffff)) < doneAngle) || (std::abs(DesiredRotation().Yaw - (Rotation().Yaw & 0xffff)) > 0xffff - doneAngle);
}

bool UPawn::TickMoveTo(const vec3& target)
{
	if (engine->LaunchInfo.IsHarryPotter2() && Physics() == PHYS_Falling)
	{
		// HP2's APawn::moveToward doesn't finish a move while the pawn falls (MoveTimer isn't checked), so the pitch
		// rotateToward gives it on the way down goes back to 0 once it walks again. Only in a low gravity zone does it
		// steer in the air, giving up when the destination is more than 100 above.
		UZoneInfo* zone = Region().Zone;
		if (!zone || zone->ZoneGravity().z <= zone->Class->GetDefaultObject<UZoneInfo>()->ZoneGravity().z * 0.9f)
			return false;
		vec2 delta = target.xy() - Location().xy();
		Acceleration() = dot(delta, delta) > 0.0f ? vec3(normalize(delta) * AccelRate(), 0.0f) : vec3(0.0f);
		return Velocity().z < 0.0f && Location().z + 100.0f < target.z;
	}

	if (MoveTimer() < 0.0f)
		return true;

	if (Physics() == PHYS_Walking)
	{
		vec2 delta = target.xy() - Location().xy();
		float distSqr = dot(delta, delta);
		float velocitySqr = dot(Velocity(), Velocity());
		if (distSqr < 1.0f || distSqr < velocitySqr * 0.05f)
			return true;

		Acceleration() = vec3(normalize(delta) * AccelRate(), 0.0f);
	}
	else
	{
		vec3 delta = target - Location();
		float distSqr = dot(delta, delta);
		float velocitySqr = dot(Velocity(), Velocity());
		if (distSqr < 1.0f || distSqr < velocitySqr * 0.05f)
			return true;

		Acceleration() = normalize(delta) * AccelRate();
	}

	return false;
}

void UPawn::MoveTo(const vec3& newDestination, float speed)
{
	MoveTarget() = nullptr;
	bReducedSpeed() = false;
	DesiredSpeed() = clamp(speed, 0.0f, MaxDesiredSpeed());
	Destination() = newDestination;
	Focus() = newDestination;
	SetMoveDuration(newDestination - Location());
	if (StateFrame)
		StateFrame->SetLatentState(LatentRunState::MoveTo);
}

void UPawn::MoveToward(UActor* newTarget, float speed)
{
	if (!newTarget)
		return;

	MoveTarget() = newTarget;
	Destination() = newTarget->Location();
	Focus() = newTarget->Location();
	bReducedSpeed() = false;
	DesiredSpeed() = clamp(speed, 0.0f, MaxDesiredSpeed());
	if (UObject::TryCast<UPawn>(newTarget))
		MoveTimer() = 1.0f;
	else
		SetMoveDuration(newTarget->Location() - Location());
	if (StateFrame)
		StateFrame->SetLatentState(LatentRunState::MoveToward);
}

void UPawn::StrafeFacing(const vec3& newDestination, UActor* newTarget)
{
	if (!newTarget)
		return;

	Destination() = newDestination;
	if (engine->LaunchInfo.ue1Version > 219)
		FaceTarget() = newTarget;
	SetMoveDuration(newDestination - Location());
	if (StateFrame)
		StateFrame->SetLatentState(LatentRunState::StrafeFacing);
}

void UPawn::StrafeTo(const vec3& newDestination, const vec3& newFocus)
{
	MoveTarget() = nullptr;
	bReducedSpeed() = false;
	DesiredSpeed() = bIsPlayer() ? MaxDesiredSpeed() : 0.8f * MaxDesiredSpeed();
	Destination() = newDestination;
	Focus() = newFocus;
	SetMoveDuration(newDestination - Location());
	if (StateFrame)
		StateFrame->SetLatentState(LatentRunState::StrafeTo);
}

void UPawn::TurnTo(const vec3& newFocus)
{
	MoveTarget() = nullptr;
	Focus() = newFocus;
	if (StateFrame)
		StateFrame->SetLatentState(LatentRunState::TurnTo);
}

void UPawn::TurnToward(UActor* newTarget)
{
	if (!newTarget)
		return;

	if (engine->LaunchInfo.ue1Version > 219)
		FaceTarget() = newTarget;
	Focus() = newTarget->Location();
	if (StateFrame)
		StateFrame->SetLatentState(LatentRunState::TurnToward);
}

void UPawn::WaitForLanding()
{
	if (StateFrame)
		StateFrame->SetLatentState(LatentRunState::WaitForLanding);
}

void UPawn::SetMoveDuration(const vec3& deltaMove)
{
	float scale = DesiredSpeed() * GetSpeed();
	MoveTimer() = scale > 0.0f ? 1.0f + 1.3f * length(deltaMove) / scale : 0.5f;
}

float UPawn::GetSpeed()
{
	switch (Physics())
	{
	case PHYS_Walking:
	case PHYS_Falling:
	case PHYS_Spider:
		return GroundSpeed();
	case PHYS_Flying:
		return AirSpeed();
	case PHYS_Swimming:
		return WaterSpeed();
	default:
		return 0.0f;
	}
}

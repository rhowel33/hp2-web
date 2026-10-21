
#include "Precomp.h"
#include "UActor.h"
#include "VM/ScriptCall.h"
#include "Packages/Core/UClass.h"
#include "Packages/Engine/Actors/Decoration/UDecoration.h"
#include "Packages/Engine/Actors/Info/ULevelInfo.h"
#include "Packages/Engine/Actors/Brush/UMover.h"
#include "Packages/Engine/Actors/Pawn/UPlayerPawn.h"
#include "Packages/Engine/Actors/Pawn/UPawn.h"
#include "Packages/Engine/Actors/Keypoint/UInterpolationPoint.h"
#include "Packages/Engine/Resources/Level/ULevel.h"
#include "Packages/Engine/Resources/Level/UModel.h"
#include "Engine.h"

void UActor::TickInterpolating(float elapsed)
{
	// HP2's actors are moved by their InterpolationManager (TickInterpolationManagerHP2), not by their own physics
	if (engine->LaunchInfo.IsHarryPotter2())
		return;

	OldLocation() = Location();

	float timeLeft = elapsed;
	while (timeLeft > 0.0f)
	{
		if (PhysRate() == 0.0f || !bInterpolating())
			break;

		UInterpolationPoint* target = UObject::Cast<UInterpolationPoint>(Target());
		UInterpolationPoint* next = target ? target->Next() : nullptr;
		if (!target || !next)
			break;

		float physAlpha = PhysAlpha();

		if (auto pawn = UObject::TryCast<UPlayerPawn>(this))
		{
			if (engine->LaunchInfo.ue1Version > 219)
			{
				pawn->DesiredFlashScale() = mix(target->ScreenFlashScale(), next->ScreenFlashScale(), physAlpha);
				pawn->DesiredFlashFog() = mix(target->ScreenFlashFog(), next->ScreenFlashFog(), physAlpha);
				pawn->FovAngle() = mix(target->FovModifier(), next->FovModifier(), physAlpha) * Class->GetDefaultObject<UPlayerPawn>()->FovAngle();
				pawn->FlashScale() = vec3(pawn->DesiredFlashScale());
				pawn->FlashFog() = pawn->DesiredFlashFog();
			}
		}

		if (engine->LaunchInfo.ue1Version > 219)
			Level()->TimeDilation() = mix(target->GameSpeedModifier(), next->GameSpeedModifier(), physAlpha);

		float rateModifier = mix(target->RateModifier(), next->RateModifier(), physAlpha);
		float physRate = PhysRate() * rateModifier;
		if (physRate == 0.0f)
			break;

		bool interpolateStart = false, interpolateEnd = false;
		physAlpha += physRate * timeLeft;
		if (physRate < 0.0f && physAlpha < 0.0f)
		{
			timeLeft = physAlpha / physRate;
			physAlpha = 0.0f;
			interpolateStart = true;
		}
		else if (physRate > 0.0f && physAlpha > 1.0f)
		{
			timeLeft = (physAlpha - 1.0f) / physRate;
			physAlpha = 1.0f;
			interpolateEnd = true;
		}
		else
		{
			timeLeft = 0.0f;
		}

		UInterpolationPoint* prev = target->Prev();
		UInterpolationPoint* nextnext = next->Next();
		vec3 location;
		Rotator rotation;
		if (prev && nextnext)
		{
			location = spline(prev->Location(), target->Location(), next->Location(), nextnext->Location(), physAlpha);
			rotation = spline(prev->Rotation(), target->Rotation(), next->Rotation(), nextnext->Rotation(), physAlpha);
		}
		else
		{
			location = mix(target->Location(), next->Location(), physAlpha);
			rotation = mix(target->Rotation(), next->Rotation(), physAlpha);
		}

		PhysAlpha() = physAlpha;
		TryMove(location - Location());
		SetRotation(rotation);

		if (auto pawn = UObject::TryCast<UPawn>(this))
		{
			pawn->ViewRotation() = Rotation();
		}

		if (interpolateStart)
		{
			CallEvent(target, EventName::InterpolateEnd, { ExpressionValue::ObjectValue(this) });
			CallEvent(this, EventName::InterpolateEnd, { ExpressionValue::ObjectValue(target) });

			target = target->Prev();
			if (engine->LaunchInfo.ue1Version > 219)
			{
				while (target && target->bSkipNextPath())
					target = target->Prev();
			}

			Target() = target;
			PhysAlpha() = 1.0f;
		}
		else if (interpolateEnd)
		{
			CallEvent(target, EventName::InterpolateEnd, { ExpressionValue::ObjectValue(this) });
			CallEvent(this, EventName::InterpolateEnd, { ExpressionValue::ObjectValue(target) });

			target = target->Next();
			if (engine->LaunchInfo.ue1Version > 219)
			{
				while (target && target->bSkipNextPath())
					target = target->Next();
			}

			Target() = target;
			PhysAlpha() = 0.0f;
		}
	}

	if (elapsed > 0.0f)
		Velocity() = (Location() - OldLocation()) / elapsed;
}

// Property access for HP2 script classes the engine has no C++ class for. Each name is only ever looked up on objects
// of one class hierarchy, so the offset found on the first object holds for all of them.
#define HP2_PROPERTY(type, obj, name) ([](UObject* o) -> type* { static PropertyDataOffset offset = o->GetPropertyDataOffset(name); return offset.DataOffset != ~(size_t)0 ? static_cast<type*>(o->PropertyData.Ptr(offset.DataOffset)) : nullptr; }(obj))

// InterpolationManager declares its own PhysAlpha and PhysRate next to Actor's, and those are the ones its Init and
// the native code use. A class lists its base class's properties first, so the last match is the most derived one.
static PropertyDataOffset FindMostDerivedProperty(UObject* obj, const NameString& name)
{
	const auto& props = obj->PropertyData.Class->Properties;
	for (size_t i = props.size(); i-- > 0;)
	{
		if (props[i]->Name == name)
			return props[i]->DataOffset;
	}
	return PropertyDataOffset();
}
#define HP2_OWN_PROPERTY(type, obj, name) ([](UObject* o) -> type* { static PropertyDataOffset offset = FindMostDerivedProperty(o, name); return offset.DataOffset != ~(size_t)0 ? static_cast<type*>(o->PropertyData.Ptr(offset.DataOffset)) : nullptr; }(obj))

static vec3 Bezier(const vec3& p0, const vec3& p1, const vec3& p2, const vec3& p3, float t)
{
	float u = 1.0f - t;
	return p0 * (u * u * u) + p1 * (3.0f * u * u * t) + p2 * (3.0f * u * t * t) + p3 * (t * t * t);
}

static vec3 BezierTangent(const vec3& p0, const vec3& p1, const vec3& p2, const vec3& p3, float t)
{
	float u = 1.0f - t;
	return (p1 - p0) * (3.0f * u * u) + (p2 - p1) * (6.0f * u * t) + (p3 - p2) * (3.0f * t * t);
}

// HP2's AInterpolationManager::performPhysics: the manager moves its owner while the owner is bInterpolating and the
// manager's PhysRate isn't 0, whatever physics the owner has. FollowSplinePath puts the pawn in PHYS_Interpolating,
// but QuidditchPawn.FlyOnPath (the snitch, quaffle and bludgers) leaves it in PHYS_None.
void UActor::TickInterpolationManagerHP2(float elapsed)
{
	if (elapsed <= 0.0f || !IsA("InterpolationManager"))
		return;

	UActor* owner = Owner();
	float* physRate = HP2_OWN_PROPERTY(float, this, "PhysRate");
	if (!owner || owner->bDeleteMe() || !owner->bInterpolating() || !physRate || *physRate == 0.0f)
		return;
	owner->TickInterpolatingHP2(elapsed, this);
}

// HP2 replaced UT's interpolation physics. The actor being moved owns an InterpolationManager (a SplineManager for
// Pawn.FollowSplinePath) holding the current segment (Last -> Dest) and PhysAlpha. The engine moves the actor along
// the bezier Last, Last + Last.StartControlPoint, Dest + Dest.EndControlPoint, Dest at IPSpeed (or Dest.DesiredSpeed),
// with Dest.PathDist being the segment's length. Arriving calls Dest.InterpolateEnd(manager, true), which picks the
// next segment, starts a pause or ends the path. bInterpolating_IgnoreRot keeps the actor's rotation; otherwise it
// faces along the path.
void UActor::TickInterpolatingHP2(float elapsed, UActor* manager)
{
	vec3 startLocation = Location();
	float totalElapsed = elapsed;
	bool isSplineManager = manager->IsA("SplineManager");

	for (int iteration = 0; elapsed > 0.0f && iteration < 8 && !manager->bDeleteMe(); iteration++)
	{
		UObject** destPtr = HP2_PROPERTY(UObject*, manager, "Dest");
		UActor* dest = destPtr ? UObject::TryCast<UActor>(*destPtr) : nullptr;
		float* pause = HP2_PROPERTY(float, manager, "RemainingPause");
		float* alpha = HP2_OWN_PROPERTY(float, manager, "PhysAlpha");
		float* physRate = HP2_OWN_PROPERTY(float, manager, "PhysRate");
		if (!dest || !pause || !alpha || !physRate)
			break;

		if (*pause > 0.0f)
		{
			if (*pause > elapsed)
			{
				*pause -= elapsed;
				break;
			}
			elapsed -= *pause;
			*pause = 0.0f;
			CallEvent(dest, "InterpolateEnd", { ExpressionValue::ObjectValue(manager), ExpressionValue::BoolValue(true) });
			continue;
		}

		UObject** lastPtr = HP2_PROPERTY(UObject*, manager, "Last");
		UActor* last = lastPtr ? UObject::TryCast<UActor>(*lastPtr) : nullptr;
		vec3* destEndControl = HP2_PROPERTY(vec3, dest, "EndControlPoint");
		vec3* lastStartControl = last ? HP2_PROPERTY(vec3, last, "StartControlPoint") : nullptr;
		float* pathDistPtr = HP2_PROPERTY(float, dest, "PathDist");
		float* desiredSpeed = HP2_PROPERTY(float, dest, "DesiredSpeed");
		float* ipSpeed = HP2_PROPERTY(float, this, "IPSpeed");

		vec3 p0 = last ? last->Location() : startLocation;
		vec3 p3 = dest->Location();
		vec3 p1 = p0 + (lastStartControl ? *lastStartControl : vec3(0.0f));
		vec3 p2 = p3 + (destEndControl ? *destEndControl : vec3(0.0f));
		float pathDist = (last && pathDistPtr && *pathDistPtr > 0.0f) ? *pathDistPtr : length(p3 - p0);

		float speed = ipSpeed ? *ipSpeed : 0.0f;
		if (speed <= 0.0f && desiredSpeed)
			speed = *desiredSpeed;

		float rate = 0.0f;
		if (speed > 0.0f)
			rate = pathDist > 0.0f ? speed / pathDist : 1000.0f;
		else if (!isSplineManager)
			rate = *physRate;
		if (rate <= 0.0f)
			break; // FollowSplinePath ramps IPSpeed up from zero in SplineTick

		float newAlpha = *alpha + rate * elapsed;
		bool reached = newAlpha >= 1.0f;
		if (reached)
		{
			elapsed -= (1.0f - *alpha) / rate;
			newAlpha = 1.0f;
		}
		else
		{
			elapsed = 0.0f;
		}

		SetLocation(Bezier(p0, p1, p2, p3, newAlpha));

		static PropertyDataOffset ignoreRotOffset = GetPropertyDataOffset("bInterpolating_IgnoreRot");
		bool ignoreRot = ignoreRotOffset.DataOffset != ~(size_t)0 && BoolValue(ignoreRotOffset);
		vec3 tangent = BezierTangent(p0, p1, p2, p3, newAlpha);
		if (!ignoreRot && dot(tangent, tangent) > 0.0001f)
		{
			Rotator rot = Rotator::FromVector(tangent);
			if (UObject::TryCast<UPawn>(this) && !UObject::Cast<UPawn>(this)->bCanFly())
				rot.Pitch = 0;
			rot.Roll = Rotation().Roll;
			SetRotation(rot);
		}

		if (reached)
		{
			*alpha = 0.0f;
			CallEvent(dest, "InterpolateEnd", { ExpressionValue::ObjectValue(manager), ExpressionValue::BoolValue(true) });
		}
		else
		{
			*alpha = newAlpha;
		}
	}

	Velocity() = (Location() - startLocation) / totalElapsed;
}

#undef HP2_PROPERTY
#undef HP2_OWN_PROPERTY

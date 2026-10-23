
#include "Precomp.h"
#include "UActor.h"
#include "VM/ScriptCall.h"
#include "Packages/Engine/Actors/Decoration/UDecoration.h"
#include "Packages/Engine/Actors/Info/ULevelInfo.h"
#include "Packages/Engine/Actors/Brush/UMover.h"
#include "Packages/Engine/Actors/Pawn/UPlayerPawn.h"
#include "Packages/Engine/Resources/Level/ULevel.h"
#include "Packages/Engine/Resources/Level/UModel.h"
#include "Engine.h"
#include "Packages/Core/UClass.h"
#include "Packages/Core/Properties/UProperty.h"

// HP2's Mover declares its own PhysAlpha and PhysRate, hiding Actor's. Mover script (InterpolateTo) uses those, so
// the physics has to as well, or every scripted mover sits at PhysRate 0 and never moves (Lumos walls, doors, lifts).
static float& MoverFloat(UMover* mover, const char* name, float& actorValue)
{
	static std::map<std::string, PropertyDataOffset> offsets;
	auto it = offsets.find(name);
	if (it == offsets.end())
	{
		PropertyDataOffset offset;
		for (UProperty* prop : mover->PropertyData.Class->Properties) // Base class properties come first
		{
			if (prop->Name == name)
				offset = prop->DataOffset;
		}
		it = offsets.emplace(name, offset).first;
	}
	if (it->second.DataOffset == ~(size_t)0)
		return actorValue;
	return mover->Value<float>(it->second);
}

void UActor::TickMovingBrush(float elapsed)
{
	OldLocation() = Location();

	UMover* mover = UObject::TryCast<UMover>(this);
	if (mover)
	{
		float timeLeft = elapsed;
		for (int step = 0; timeLeft > 0.0f && step < 8; step++) // a step that makes no progress mustn't spin forever
		{
			if (!bInterpolating())
				break;

			float& moverPhysAlpha = MoverFloat(mover, "PhysAlpha", PhysAlpha());
			float& moverPhysRate = MoverFloat(mover, "PhysRate", PhysRate());
			if (moverPhysRate <= 0.0f)
				break;

			// HP2: a mover that collides with the world falls while it moves (a GridMover pushed off a ledge). Its path
			// moves down with it.
			bool hp2 = engine->LaunchInfo.IsHarryPotter2();
			int keyIndex = clamp((int)mover->KeyNum(), 0, 7);
			bool falling = false;
			if (hp2 && bCollideWorld() && Region().Zone)
			{
				vec3 gravity = Region().Zone->ZoneGravity();
				float gravitySquared = dot(gravity, gravity);
				if (gravitySquared > 0.0f)
				{
					vec3 fall = gravity * (dot(gravity, Velocity()) / gravitySquared * timeLeft) + gravity * (0.5f * timeLeft * timeLeft);
					Velocity() += gravity * timeLeft;
					vec3 start = Location();
					CollisionHit fallHit = TryMove(fall);
					if (fallHit.Fraction > 0.0f)
					{
						vec3 moved = Location() - start;
						mover->KeyPos()[keyIndex] += moved;
						mover->OldPos() += moved;
						falling = true;
					}
					else
					{
						// Landed: it is based on what it rests on, and rides it. Ch2Skurge's see-saw block lands on the arm
						// that its own weight then lowers. On slow frames it could land before the arm set off, and hung.
						FindBase();
					}
				}
			}

			float physAlpha = moverPhysAlpha;
			float physRate = moverPhysRate;

			physAlpha += physRate * timeLeft;
			if (physAlpha > 1.0f)
			{
				timeLeft = (physAlpha - 1.0f) / physRate;
				physAlpha = 1.0f;
			}
			else
			{
				timeLeft = 0.0f;
			}

			float t = physAlpha;
			if (mover->MoverGlideType() == 1/*MV_GlideByTime*/)
				t = smoothstep(0.0f, 1.0f, t);

			vec3 oldpos = mover->OldPos();
			vec3 basepos = mover->BasePos();
			vec3 keypos = mover->KeyPos()[keyIndex];
			Rotator oldrot = mover->OldRot();
			Rotator baserot = mover->BaseRot();
			Rotator keyrot = mover->KeyRot()[keyIndex];

			vec3 deltapos = basepos + keypos - oldpos;
			vec3 targetPos = oldpos + deltapos * t;

			Rotator targetRotation = oldrot + (baserot + keyrot - oldrot) * t;

			// LogMessage("Moving brush: " + std::to_string(t) + " key=" + std::to_string(keyIndex) +" keypos=(" + std::to_string(keypos.x) + "," + std::to_string(keypos.y) + "," + std::to_string(keypos.z) + ")");

			if (hp2)
			{
				// HP2's physMovingBrush: progress as far as the move got. When the mover is blocked it stops and remembers
				// where and against what (GridMover reads HitNormal); when it arrives, KeyFrameReached.
				CollisionHit hit = TryMove(targetPos - Location());
				if (hit.Fraction > 0.0f)
				{
					SetRotation(targetRotation);
					moverPhysAlpha += (physAlpha - moverPhysAlpha) * hit.Fraction;
				}
				if (!falling)
				{
					if (hit.Fraction >= 1.0f)
					{
						if (moverPhysAlpha >= 1.0f)
						{
							bInterpolating() = false;
							CallEvent(this, "KeyFrameReached");
						}
					}
					else
					{
						bInterpolating() = false;
						static PropertyDataOffset hitPositionOffset = GetPropertyDataOffset("HitPosition");
						static PropertyDataOffset hitNormalOffset = GetPropertyDataOffset("HitNormal");
						if (hitPositionOffset.DataOffset != ~(size_t)0)
							Value<vec3>(hitPositionOffset) = Location();
						if (hitNormalOffset.DataOffset != ~(size_t)0)
							Value<vec3>(hitNormalOffset) = hit.Normal;
					}
				}

				// Past its key a falling mover only falls, and that already took the rest of this tick. Going round again
				// left timeLeft unchanged: Ch2Skurge's see-saw block hung the game dropping down its hole.
				if (falling && moverPhysAlpha >= 1.0f)
					break;
			}
			else if (TryMove(targetPos - Location()).Fraction == 1.0f)
			{
				SetRotation(targetRotation);
				moverPhysAlpha = physAlpha;

				if (physAlpha == 1.0f)
				{
					bInterpolating() = false;
					CallEvent(this, EventName::InterpolateEnd, { ExpressionValue::ObjectValue(nullptr) });
				}
			}
		}
	}

	if (elapsed > 0.0f)
		Velocity() = (Location() - OldLocation()) / elapsed;
}

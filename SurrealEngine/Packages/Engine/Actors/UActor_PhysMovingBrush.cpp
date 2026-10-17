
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
		while (timeLeft > 0.0f)
		{
			if (!bInterpolating())
				break;

			float& moverPhysAlpha = MoverFloat(mover, "PhysAlpha", PhysAlpha());
			float& moverPhysRate = MoverFloat(mover, "PhysRate", PhysRate());
			if (moverPhysRate <= 0.0f)
				break;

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

			int keyIndex = clamp((int)mover->KeyNum(), 0, 7);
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

			if (TryMove(targetPos - Location()).Fraction == 1.0f)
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

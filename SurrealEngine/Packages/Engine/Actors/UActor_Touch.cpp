
#include "Precomp.h"
#include "UActor.h"
#include "Pawn/UPawn.h"
#include "VM/ScriptCall.h"
#include "Engine.h"

void UActor::CheckPendingTouch()
{
	if (engine->LaunchInfo.ue1Version >= 400)
	{
		if (PendingTouch())
		{
			CallEvent(PendingTouch(), EventName::PostTouch, { ExpressionValue::ObjectValue(this) });
			if (PendingTouch())
			{
				UActor* cur = PendingTouch();
				UActor* next = cur->PendingTouch();
				PendingTouch() = next;
				cur->PendingTouch() = nullptr;
			}
		}
	}
}

void UActor::Touch(UActor* actor)
{
	// Don't setup touch if any object has been destroyed
	if (bDeleteMe() || actor->bDeleteMe())
		return;

	if (DebugTraceActor && (this == DebugTraceActor || actor == DebugTraceActor))
	{
		DebugTraceLastTouch = (this == DebugTraceActor ? actor : this)->Name.ToString();
		DebugTrace("touches " + DebugTraceLastTouch);
	}

	if (engine->LaunchInfo.IsHarryPotter2())
	{
		// HP2's AActor::BeginTouch: the actor that moved is told first, then the one it touched, unless the first Touch
		// broke its own link. Each side links the other only when it is told, and HP2's DestroyActor clears only the links
		// other actors hold, so a spell that destroys itself on a spellTrigger still lets the trigger be told. That is
		// how spells set off spell triggers.
		if (TouchOneSidedHP2(actor))
			actor->TouchOneSidedHP2(this);

		// The original nulls references to destroyed actors at the end of the tick; don't leave one behind
		if (bDeleteMe())
		{
			auto touching = actor->Touching();
			for (int i = 0; i < TouchingArraySize; i++)
			{
				if (touching[i] == this)
				{
					touching[i] = nullptr;
					actor->TouchEventSent[i] = false;
				}
			}
		}
		return;
	}

	if (engine->LaunchInfo.IsUnrealTournament_469())
	{
		auto TouchingArray = Touching_UT469();
		auto TouchingArray2 = actor->Touching_UT469();

		// Do nothing if actors are already touching
		for (int i = 0; i < TouchingArray.size(); i++)
		{
			if (TouchingArray[i] == actor)
				return;
		}

		// Only setup touch if we have room in both arrays
		int slot1 = -1, slot2 = -1;
		for (int i = 0; i < TouchingArray.size(); i++)
		{
			if (slot1 == -1 && TouchingArray[i] == nullptr)
				slot1 = i;
			if (slot2 == -1 && TouchingArray2[i] == nullptr)
				slot2 = i;
		}
		if (slot1 == -1 || slot2 == -1)
			return;

		// Setup links first so Destroy or recursive Touch calls always finds the touch binding
		TouchingArray[slot1] = actor;
		TouchEventSent[slot1] = true;
		TouchingArray2[slot2] = this;
		actor->TouchEventSent[slot2] = false;

		// Notify unrealscript for first actor
		CallEvent(this, EventName::Touch, { ExpressionValue::ObjectValue(actor) });

		// Notify unrealscript for second actor
		if (!actor->bDeleteMe())
		{
			for (int i = 0; i < TouchingArray.size(); i++)
			{
				if (TouchingArray2[i] == this && !actor->TouchEventSent[i])
				{
					actor->TouchEventSent[i] = true;
					CallEvent(actor, EventName::Touch, { ExpressionValue::ObjectValue(this) });
					break;
				}
			}
		}
	}
	else
	{
		auto TouchingArray = Touching();
		auto TouchingArray2 = actor->Touching();

		// Do nothing if actors are already touching
		for (int i = 0; i < TouchingArraySize; i++)
		{
			if (TouchingArray[i] == actor)
				return;
		}

		// Only setup touch if we have room in both arrays
		int slot1 = -1, slot2 = -1;
		for (int i = 0; i < TouchingArraySize; i++)
		{
			if (slot1 == -1 && TouchingArray[i] == nullptr)
				slot1 = i;
			if (slot2 == -1 && TouchingArray2[i] == nullptr)
				slot2 = i;
		}
		if (slot1 == -1 || slot2 == -1)
			return;

		// Setup links first so Destroy or recursive Touch calls always finds the touch binding
		TouchingArray[slot1] = actor;
		TouchEventSent[slot1] = true;
		TouchingArray2[slot2] = this;
		actor->TouchEventSent[slot2] = false;

		// Notify unrealscript for first actor
		CallEvent(this, EventName::Touch, { ExpressionValue::ObjectValue(actor) });

		// Notify unrealscript for second actor
		if (!actor->bDeleteMe())
		{
			for (int i = 0; i < TouchingArraySize; i++)
			{
				if (TouchingArray2[i] == this && !actor->TouchEventSent[i])
				{
					actor->TouchEventSent[i] = true;
					CallEvent(actor, EventName::Touch, { ExpressionValue::ObjectValue(this) });
					break;
				}
			}
		}
	}
}

bool UActor::TouchOneSidedHP2(UActor* other)
{
	// One half of HP2's BeginTouch: link other into this actor's Touching and send this actor Touch. Returns false if the
	// Touch event removed the link again.
	auto touching = Touching();
	int slot = -1;
	for (int i = 0; i < TouchingArraySize; i++)
	{
		if (touching[i] == other)
			return true;
		if (!touching[i])
			slot = i;
	}

	if (slot == -1)
	{
		// All four in use: make room for it. First anything that isn't moving, then for a pawn something that isn't a
		// pawn, then for a player a pawn that isn't a player.
		for (int i = 0; i < TouchingArraySize; i++)
		{
			if (touching[i] && touching[i]->Physics() == PHYS_None)
			{
				UnTouch(touching[i]);
				slot = i;
			}
		}
		UPawn* otherPawn = UObject::TryCast<UPawn>(other);
		if (slot == -1 && otherPawn)
		{
			for (int i = 0; i < TouchingArraySize && slot == -1; i++)
			{
				if (touching[i] && !touching[i]->IsA("Pawn"))
				{
					UnTouch(touching[i]);
					slot = i;
				}
			}
			if (slot == -1 && !otherPawn->bIsPlayer())
				return true;
			for (int i = 0; i < TouchingArraySize && slot == -1; i++)
			{
				UPawn* pawn = UObject::TryCast<UPawn>(touching[i]);
				if (touching[i] && (!pawn || !pawn->bIsPlayer()))
				{
					UnTouch(touching[i]);
					slot = i;
				}
			}
		}
		if (slot == -1)
			return true;
	}

	touching[slot] = other;
	TouchEventSent[slot] = true;
	CallEvent(this, EventName::Touch, { ExpressionValue::ObjectValue(other) });
	return touching[slot] == other;
}

void UActor::UnTouch(UActor* actor)
{
	auto TouchingArray = Touching();
	auto TouchingArray2 = actor->Touching();

	if (!bDeleteMe())
	{
		for (int i = 0; i < TouchingArraySize; i++)
		{
			if (TouchingArray[i] == actor)
			{
				TouchingArray[i] = nullptr;
				if (TouchEventSent[i])
				{
					TouchEventSent[i] = false;
					CallEvent(this, EventName::UnTouch, { ExpressionValue::ObjectValue(actor) });
				}
			}
		}
	}

	if (!actor->bDeleteMe())
	{
		for (int i = 0; i < TouchingArraySize; i++)
		{
			if (TouchingArray2[i] == this)
			{
				TouchingArray2[i] = nullptr;
				if (actor->TouchEventSent[i])
				{
					actor->TouchEventSent[i] = false;
					CallEvent(actor, EventName::UnTouch, { ExpressionValue::ObjectValue(this) });
				}
			}
		}
	}
}

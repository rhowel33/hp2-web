#include "Precomp.h"
#include "CastCommandlet.h"
#include "DebuggerApp.h"
#include "Engine.h"
#include "Package/PackageManager.h"
#include "Packages/Engine/Actors/UActor.h"
#include "Packages/Engine/Actors/Pawn/UPlayerPawn.h"
#include "Packages/Core/UClass.h"
#include "Packages/Engine/Actors/Inventory/UWeapon.h"
#include "Packages/Engine/Resources/Level/ULevel.h"
#include "Packages/Engine/Actors/Info/ULevelInfo.h"
#include "Packages/Engine/UViewport.h"
#include "VM/ScriptCall.h"
#include "Utils/Logger.h"

CastCommandlet::CastCommandlet()
{
	SetLongFormName("cast");
	SetShortDescription("HP2: cast a spell from the player's wand at an actor");
}

static std::string VecStr(const vec3& v)
{
	return "(" + std::to_string((int)v.x) + "," + std::to_string((int)v.y) + "," + std::to_string((int)v.z) + ")";
}

static bool IsAlive(UActor* actor)
{
	return std::find(engine->Level->Actors.begin(), engine->Level->Actors.end(), actor) != engine->Level->Actors.end() && !actor->bDeleteMe();
}

static std::string Describe(UActor* actor)
{
	return actor->Name.ToString() + " at " + VecStr(actor->Location()) + " state=" + actor->GetStateName().ToString();
}

// A spot on the floor near the target where the player fits and can see it
static bool FindSpotNear(UPawn* pawn, UActor* target, vec3& spot)
{
	float radius = pawn->CollisionRadius();
	float height = pawn->CollisionHeight();
	vec3 center = target->Location();

	// The level is in the way of a line to the target's center. Targets set into a wall or floor (roots, vines) have
	// their center inside it, so a line stopping within the target's own size counts as clear.
	float slack = std::max(target->CollisionRadius(), target->CollisionHeight()) + 24.0f;
	auto clear = [&](const vec3& from)
	{
		CollisionHitList hits = pawn->XLevel()->Collision.Trace(from, center, 0.0f, 0.0f, false, true, true);
		return hits.empty() || (1.0f - hits.front().Fraction) * length(center - from) <= slack;
	};

	for (float distance : { 140.0f, 200.0f, 100.0f, 260.0f, 70.0f, 320.0f, 400.0f })
	{
		for (int i = 0; i < 24; i++)
		{
			float angle = i * 3.14159265f / 12.0f;
			vec3 candidate = center + vec3(std::cos(angle), std::sin(angle), 0.0f) * distance + vec3(0.0f, 0.0f, height + 40.0f);

			// Down onto the floor below (from above the target, as it may sit on the floor itself)
			vec3 drop(0.0f, 0.0f, -1000.0f);
			if (!clear(candidate))
				continue;
			CollisionHitList down = pawn->XLevel()->Collision.Trace(candidate, candidate + drop, height, radius, false, true, false);
			if (down.empty() || down.front().Fraction <= 0.0f || down.front().Normal.z < 0.7f)
				continue;
			candidate = candidate + drop * down.front().Fraction + vec3(0.0f, 0.0f, 2.0f);
			if (!pawn->CheckLocation(candidate, radius, height, true).first)
				continue;
			if (!clear(candidate + vec3(0.0f, 0.0f, height * 0.5f)))
				continue;
			spot = candidate;
			return true;
		}
	}
	return false;
}

void CastCommandlet::OnCommand(DebuggerApp* console, const std::string& args)
{
	UPawn* pawn = engine && engine->viewport ? engine->viewport->Actor() : nullptr;
	UWeapon* wand = pawn ? pawn->Weapon() : nullptr;
	if (!wand)
	{
		console->WriteOutput("The player has no wand" + console->NewLine());
		return;
	}

	std::vector<std::string> words;
	size_t pos = 0;
	while (pos < args.size())
	{
		size_t start = args.find_first_not_of(' ', pos);
		if (start == std::string::npos)
			break;
		size_t end = args.find(' ', start);
		words.push_back(args.substr(start, end == std::string::npos ? std::string::npos : end - start));
		pos = end == std::string::npos ? args.size() : end;
	}

	// "noaim" leaves the spell flying off the way the camera looks, as when the player casts; otherwise it is aimed at
	// the target, so a test doesn't depend on where the camera ended up. "near" first puts the player next to the target.
	auto takeFlag = [&](const char* flag)
	{
		auto it = std::find(words.begin(), words.end(), flag);
		if (it == words.end())
			return false;
		words.erase(it);
		return true;
	};
	bool aim = !takeFlag("noaim");
	bool moveNear = takeFlag("near");
	if (words.empty())
	{
		OnPrintHelp(console);
		return;
	}

	NameString targetName(words[0]);
	UActor* target = nullptr;
	for (UActor* actor : engine->Level->Actors)
	{
		if (actor && actor->Name == targetName)
		{
			target = actor;
			break;
		}
	}
	if (!target)
	{
		console->WriteOutput("No actor named " + words[0] + console->NewLine());
		return;
	}

	// Without a spell class baseWand.CastSpell picks the one the target is vulnerable to (bAutoSelectSpell)
	UClass* spellClass = nullptr;
	if (words.size() > 1)
	{
		std::string className = words[1].find('.') == std::string::npos ? "HGame." + words[1] : words[1];
		spellClass = engine->packages->FindClass(className);
		if (!spellClass)
		{
			console->WriteOutput("No class named " + className + console->NewLine());
			return;
		}
	}

	// Casts wait their turn, so the traces of one don't mix with the next. When it is this one's turn: move next to the
	// target ("near"), give the player a moment to land and the wand position to update, cast, follow the spell until it
	// is gone, then say how the target reacts for a few seconds. Times are game time, as the debugger can run slowly.
	static int nextTicket = 0, serving = 0;
	int ticket = nextTicket++;
	enum class Step { Queued, Waiting, Flying, Watching };
	Step step = Step::Queued;
	float stepTime = 0.0f;
	int frame = 0;
	UActor* spell = nullptr;
	vec3 lastLocation(0.0f);
	std::string lastTarget, spellName = "none", spellEnd = "no spell flew";
	std::vector<std::string> targetStates;
	console->FrameWatchers.push_back([=]() mutable
	{
		float now = engine->LevelInfo ? engine->LevelInfo->TimeSeconds() : 0.0f;
		auto finish = [&](const std::string& result)
		{
			LogMessage("RESULT " + target->Name.ToString() + " (" + target->Class->Name.ToString() + ") <- " + result);
			if (UActor::DebugTraceTarget == target)
				UActor::DebugTraceTarget = nullptr;
			serving++;
			return false;
		};

		if (step == Step::Queued)
		{
			if (serving != ticket)
				return true;
			if (!IsAlive(target))
				return finish("untested | the target is gone");
			if (moveNear)
			{
				vec3 spot;
				if (!FindSpotNear(pawn, target, spot))
					return finish("untested | no free spot near it at " + VecStr(target->Location()));
				pawn->SetLocation(spot);
				console->WriteOutput("Moved the player to " + VecStr(spot) + " for " + target->Name.ToString() + console->NewLine());
			}
			targetStates = { target->GetStateName().ToString() };
			UActor::DebugTraceLastTouch.clear();
			UActor::DebugTraceDestroyedBy.clear();
			UActor::DebugTraceTarget = target;
			step = Step::Waiting;
			stepTime = now;
			return true;
		}

		if (step == Step::Waiting)
		{
			if (now - stepTime < 0.3f)
				return true;

			// The engine log says what the spell runs into, touches and is destroyed by
			UActor::DebugTraceNextSpawn = engine->packages->FindClass("HGame.baseSpell");
			CallEvent(wand, "CastSpell", { ExpressionValue::ObjectValue(target), ExpressionValue::VectorValue(vec3(0.0f)), ExpressionValue::ObjectValue(spellClass) });
			UActor::DebugTraceNextSpawn = nullptr;

			PropertyDataOffset lastCastOffset = wand->GetPropertyDataOffset("LastCastedSpell");
			spell = lastCastOffset.DataOffset != ~(size_t)0 ? UObject::TryCast<UActor>(wand->Value<UObject*>(lastCastOffset)) : nullptr;
			if (!spell || !IsAlive(spell) || spell->Owner() != pawn)
			{
				console->WriteOutput("  no spell flew (none cast, or it hit at once)" + console->NewLine());
				if (!UActor::DebugTraceDestroyedBy.empty())
					spellEnd = "hit at once, last touched " + UActor::DebugTraceLastTouch + ", destroyed by " + UActor::DebugTraceDestroyedBy;
				step = Step::Watching;
				stepTime = now;
				return true;
			}
			if (aim)
				CallEvent(spell, "SetSpellDirection", { ExpressionValue::VectorValue(target->Location() - spell->Location()) });
			spellName = spell->Class->Name.ToString();
			console->WriteOutput("  cast " + spellName + ": " + Describe(spell) + console->NewLine());
			lastLocation = spell->Location();
			step = Step::Flying;
			stepTime = now;
			frame = 0;
			return true;
		}

		if (step == Step::Flying)
		{
			frame++;
			if (IsAlive(spell) && now - stepTime < 10.0f)
			{
				lastLocation = spell->Location();
				if (frame % 6 == 1)
					console->WriteOutput("  frame " + std::to_string(frame) + ": " + Describe(spell) + " velocity " + VecStr(spell->Velocity()) + console->NewLine());
				return true;
			}
			console->WriteOutput("  frame " + std::to_string(frame) + ": the spell is gone, last seen at " + VecStr(lastLocation) + console->NewLine());
			spellEnd = (IsAlive(spell) ? "still flying after 10 seconds" : "gone after " + std::to_string(frame) + " frames") + std::string(", last touched ") +
				(UActor::DebugTraceLastTouch.empty() ? std::string("nothing") : UActor::DebugTraceLastTouch) +
				", destroyed by " + (UActor::DebugTraceDestroyedBy.empty() ? std::string("?") : UActor::DebugTraceDestroyedBy);
			step = Step::Watching;
			stepTime = now;
		}

		std::string where = IsAlive(target) ? Describe(target) : std::string("gone");
		std::string state = IsAlive(target) ? target->GetStateName().ToString() : std::string("(destroyed)");
		if (state != targetStates.back())
			targetStates.push_back(state);
		if (where != lastTarget)
		{
			console->WriteOutput("  target " + where + console->NewLine());
			lastTarget = where;
		}
		if (now - stepTime < 4.0f && where != "gone")
			return true;
		std::string states;
		for (const std::string& s : targetStates)
			states += (states.empty() ? "" : " -> ") + s;
		return finish(spellName + " | spell: " + spellEnd + " | target: " + states);
	});
}

void CastCommandlet::OnPrintHelp(DebuggerApp* console)
{
	console->WriteOutput("cast <actor> [spell class] [near] [noaim]   e.g. cast GridMover0 spellFlipendo near" + console->NewLine());
}

TraceCommandlet::TraceCommandlet()
{
	SetLongFormName("trace");
	SetShortDescription("Log what the next spawned actor of a class runs into, touches and is destroyed by");
}

void TraceCommandlet::OnCommand(DebuggerApp* console, const std::string& args)
{
	std::string className = args.substr(0, args.find(' '));
	std::string targetName = args.find(' ') == std::string::npos ? std::string() : args.substr(args.find(' ') + 1);
	if (className.empty())
	{
		OnPrintHelp(console);
		return;
	}
	UClass* cls = engine->packages->FindClass(className.find('.') == std::string::npos ? "HGame." + className : className);
	if (!cls)
		cls = engine->packages->FindClass("Engine." + className);
	if (!cls)
	{
		console->WriteOutput("No class named " + className + console->NewLine());
		return;
	}
	UActor::DebugTraceNextSpawn = cls;
	UActor::DebugTraceLastTouch.clear();
	UActor::DebugTraceDestroyedBy.clear();
	UActor::DebugTraceTarget = nullptr;
	if (!targetName.empty())
	{
		NameString name(targetName);
		for (UActor* actor : engine->Level->Actors)
		{
			if (actor && actor->Name == name)
				UActor::DebugTraceTarget = actor;
		}
	}
	console->WriteOutput("Tracing the next " + cls->Name.ToString() + (UActor::DebugTraceTarget ? ", and bumps on " + UActor::DebugTraceTarget->Name.ToString() : std::string()) + console->NewLine());
}

void TraceCommandlet::OnPrintHelp(DebuggerApp* console)
{
	console->WriteOutput("trace <class> [target actor]   e.g. trace baseSpell GridMover1" + console->NewLine());
}

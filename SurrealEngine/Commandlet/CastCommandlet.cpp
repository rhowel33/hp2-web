#include "Precomp.h"
#include "CastCommandlet.h"
#include "DebuggerApp.h"
#include "Engine.h"
#include "Package/PackageManager.h"
#include "Packages/Engine/Actors/UActor.h"
#include "Packages/Engine/Actors/UParticleFX.h"
#include "Packages/Engine/Resources/Textures/UTexture.h"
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
static bool FindSpotNear(UPawn* pawn, UActor* target, vec3& spot, bool preferFar = false)
{
	float radius = pawn->CollisionRadius();
	float height = pawn->CollisionHeight();
	vec3 center = target->Location();

	// The level is in the way of a line to the target's center. Targets set into a wall or floor (roots, vines) have
	// their center inside it, so if no spot has a clear line, a line stopping within the target's own size will do.
	float slack = 0.0f;
	auto clear = [&](const vec3& from)
	{
		CollisionHitList hits = pawn->XLevel()->Collision.Trace(from, center, 0.0f, 0.0f, false, true, true);
		return hits.empty() || (1.0f - hits.front().Fraction) * length(center - from) <= slack;
	};

	static const std::vector<float> nearDistances = { 140.0f, 200.0f, 100.0f, 260.0f, 70.0f, 320.0f, 400.0f };
	static const std::vector<float> farDistances = { 400.0f, 320.0f, 500.0f, 260.0f, 200.0f };
	for (int pass = 0; pass < 2; pass++)
	for (float distance : preferFar ? farDistances : nearDistances)
	{
		slack = pass == 0 ? 0.0f : std::max(target->CollisionRadius(), target->CollisionHeight()) + 24.0f;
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
			// From the eyes and from about where the wand is
			if (!clear(candidate + vec3(0.0f, 0.0f, height * 0.5f)) || !clear(candidate - vec3(0.0f, 0.0f, height * 0.3f)))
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
	bool moveFar = takeFlag("far");
	bool moveNear = takeFlag("near") || moveFar;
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

	// For a trigger: the actors its Event goes to, and how each was before the cast
	auto eventReceivers = [](UActor* actor)
	{
		std::vector<UActor*> receivers;
		NameString event = actor->Event();
		if (!event.IsNone())
		{
			for (UActor* other : engine->Level->Actors)
			{
				if (other && other->Tag() == event)
					receivers.push_back(other);
			}
		}
		return receivers;
	};
	std::vector<UActor*> receivers;
	std::vector<std::string> receiversBefore;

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
				if (!FindSpotNear(pawn, target, spot, moveFar))
					return finish("untested | no free spot near it at " + VecStr(target->Location()));
				pawn->SetLocation(spot);
				console->WriteOutput("Moved the player to " + VecStr(spot) + " for " + target->Name.ToString() + console->NewLine());
			}
			targetStates = { target->GetStateName().ToString() };
			receivers = eventReceivers(target);
			receiversBefore.clear();
			for (UActor* receiver : receivers)
				receiversBefore.push_back(Describe(receiver));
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
			UClass* traced = UActor::DebugTraceNextSpawn;
			UActor::DebugTraceNextSpawn = engine->packages->FindClass("HGame.baseSpell");
			CallEvent(wand, "CastSpell", { ExpressionValue::ObjectValue(target), ExpressionValue::VectorValue(vec3(0.0f)), ExpressionValue::ObjectValue(spellClass) });
			UActor::DebugTraceNextSpawn = traced;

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
		std::string events;
		for (size_t i = 0; i < receivers.size(); i++)
		{
			std::string after = IsAlive(receivers[i]) ? Describe(receivers[i]) : receivers[i]->Name.ToString() + " (destroyed)";
			events += " | " + target->Event().ToString() + " -> " + (after == receiversBefore[i] ? "unchanged " + after : receiversBefore[i] + " => " + after);
		}
		return finish(spellName + " | spell: " + spellEnd + " | target: " + states + events);
	});
}

void CastCommandlet::OnPrintHelp(DebuggerApp* console)
{
	console->WriteOutput("cast <actor> [spell class] [near|far] [noaim]   e.g. cast GridMover0 spellFlipendo near" + console->NewLine());
}

TraceCommandlet::TraceCommandlet()
{
	SetLongFormName("trace");
	SetShortDescription("Log what the next spawned actor of a class runs into, touches and is destroyed by");
}

void TraceCommandlet::OnCommand(DebuggerApp* console, const std::string& args)
{
	// "shot <file.bmp> [seconds]" at the end saves a screenshot that long (default 0.4 s) after the traced actor spawns
	std::string rest = args;
	std::string shotFile;
	float shotDelay = 0.4f;
	size_t shotPos = rest.find(" shot ");
	if (shotPos != std::string::npos)
	{
		std::string shot = rest.substr(shotPos + 6);
		rest = rest.substr(0, shotPos);
		size_t space = shot.find(' ');
		shotFile = shot.substr(0, space);
		if (space != std::string::npos)
			shotDelay = (float)std::atof(shot.c_str() + space + 1);
	}
	std::string className = rest.substr(0, rest.find(' '));
	std::string targetName = rest.find(' ') == std::string::npos ? std::string() : rest.substr(rest.find(' ') + 1);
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

	if (!shotFile.empty())
	{
		UActor* traced = nullptr;
		float spawnTime = 0.0f;
		console->FrameWatchers.push_back([=]() mutable
		{
			float now = engine->LevelInfo ? engine->LevelInfo->TimeSeconds() : 0.0f;
			if (!traced)
			{
				if (!UActor::DebugTraceActor || !UActor::DebugTraceActor->IsA(cls->Name))
					return true;
				traced = UActor::DebugTraceActor;
				spawnTime = now;
			}
			if (now - spawnTime < shotDelay)
				return true;
			engine->PendingScreenshot = shotFile;
			LogMessage("[trace " + traced->Name.ToString() + "] screenshot " + shotFile + (IsAlive(traced) ? " at " + VecStr(traced->Location()) : std::string(" (it is gone)")));

			// A spell's particle effect: where it is and whether it emits
			PropertyDataOffset fxOffset = IsAlive(traced) ? traced->GetPropertyDataOffset("fxFlyParticleEffect") : PropertyDataOffset();
			UActor* fx = fxOffset.DataOffset != ~(size_t)0 ? UObject::TryCast<UActor>(traced->Value<UObject*>(fxOffset)) : nullptr;
			if (fx && IsAlive(fx))
			{
				std::string text = fx->Name.ToString() + " at " + VecStr(fx->Location()) + " hidden=" + std::to_string((int)fx->bHidden()) + " draw=" + std::to_string((int)fx->DrawType()) +
					" style=" + std::to_string((int)fx->Style()) +
					(UObject::TryCast<UParticleFX>(fx) ? " particles=" + std::to_string(UObject::Cast<UParticleFX>(fx)->Particles.size()) : std::string());
				for (const char* prop : { "bEmit", "ParticlesPerSec", "Lifetime", "SizeWidth", "ParticlesAlive", "ParticlesMax", "Textures" })
				{
					try
					{
						text += std::string(" ") + prop + "=" + fx->GetPropertyAsString(prop);
					}
					catch (const std::exception&)
					{
					}
				}
				LogMessage("[trace " + traced->Name.ToString() + "] fx " + text);
				if (UParticleFX* pfx = UObject::TryCast<UParticleFX>(fx))
				{
					for (size_t i = 0; i < pfx->Particles.size() && i < 4; i++)
					{
						const UParticleFX::Particle& p = pfx->Particles[i];
						char line[256];
						std::snprintf(line, sizeof(line), "  particle %d at (%.0f,%.0f,%.0f) age %.2f/%.2f alpha %.2f color (%.2f,%.2f,%.2f) size %.1fx%.1f texture %s",
							(int)i, p.Position.x, p.Position.y, p.Position.z, p.Age, p.Lifetime, p.Alpha, p.Color.x, p.Color.y, p.Color.z, p.CurWidth, p.CurLength,
							p.Texture ? p.Texture->Name.ToString().c_str() : "none");
						LogMessage("[trace " + traced->Name.ToString() + "]" + line);
					}
				}
			}
			else if (fxOffset.DataOffset != ~(size_t)0)
			{
				LogMessage("[trace " + traced->Name.ToString() + "] no fxFlyParticleEffect");
			}
			return false;
		});
	}
}

void TraceCommandlet::OnPrintHelp(DebuggerApp* console)
{
	console->WriteOutput("trace <class> [target actor] [shot <file.bmp> [seconds]]   e.g. trace baseSpell GridMover1" + console->NewLine());
}

RealCastCommandlet::RealCastCommandlet()
{
	SetLongFormName("realcast");
	SetShortDescription("HP2: cast at an actor the way a player does: aim the camera at it, hold the cast button, release once locked on");
}

void RealCastCommandlet::OnCommand(DebuggerApp* console, const std::string& args)
{
	// "realcast <actor> [far]": puts harry near the actor (unless "here"), turns the camera onto it and holds the left
	// mouse button until harry's SpellCursor locks on, then lets go. Logs a REALCAST line with whether it locked, what
	// spell flew and how the target reacted. Casts wait their turn like "cast".
	UPawn* pawn = engine && engine->viewport ? engine->viewport->Actor() : nullptr;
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
	if (!pawn || words.empty())
	{
		OnPrintHelp(console);
		return;
	}
	bool moveFar = std::find(words.begin(), words.end(), "far") != words.end();
	bool stay = std::find(words.begin(), words.end(), "here") != words.end();

	// "from <dx> <dy>": stand at that offset from the target, on the floor under it (to push a GridMover from one side)
	auto fromIt = std::find(words.begin(), words.end(), "from");
	bool useOffset = fromIt != words.end() && fromIt + 2 < words.end();
	vec2 offset = useOffset ? vec2((float)std::atof((fromIt + 1)->c_str()), (float)std::atof((fromIt + 2)->c_str())) : vec2(0.0f);

	NameString targetName(words[0]);
	UActor* target = nullptr;
	for (UActor* actor : engine->Level->Actors)
	{
		if (actor && actor->Name == targetName)
			target = actor;
	}
	if (!target)
	{
		console->WriteOutput("No actor named " + words[0] + console->NewLine());
		return;
	}

	auto objectProperty = [](UObject* obj, const char* name) -> UObject*
	{
		PropertyDataOffset offset = obj ? obj->GetPropertyDataOffset(name) : PropertyDataOffset();
		return offset.DataOffset != ~(size_t)0 ? obj->Value<UObject*>(offset) : nullptr;
	};

	static int nextTicket = 0, serving = 0;
	int ticket = nextTicket++;
	enum class Step { Queued, Aiming, Holding, Watching };
	Step step = Step::Queued;
	float stepTime = 0.0f;
	bool locked = false;
	std::string states, cursorInfo, spellName = "none";
	UActor* spellSeen = nullptr;
	vec3 startLocation(0.0f);
	console->FrameWatchers.push_back([=]() mutable
	{
		float now = engine->LevelInfo ? engine->LevelInfo->TimeSeconds() : 0.0f;
		auto finish = [&](const std::string& result)
		{
			engine->InputEvent(IK_LeftMouse, IST_Release);
			vec3 moved = IsAlive(target) ? target->Location() - startLocation : vec3(0.0f);
			LogMessage("REALCAST " + target->Name.ToString() + " (" + target->Class->Name.ToString() + ") <- " + result + (step == Step::Queued ? std::string() : " | moved " + VecStr(moved)));
			serving++;
			return false;
		};
		if (step == Step::Queued)
		{
			if (serving != ticket)
				return true;
			if (!IsAlive(target))
				return finish("untested | the target is gone");
			startLocation = target->Location();
			if (useOffset)
			{
				// Feet on the floor the target stands on: the bottom of a brush, or of the collision cylinder
				vec3 bmin, bmax;
				float floorZ = target->GetBrushWorldBounds(bmin, bmax) ? bmin.z : target->Location().z - target->CollisionHeight();
				pawn->SetLocation(vec3(target->Location().x + offset.x, target->Location().y + offset.y, floorZ + pawn->CollisionHeight() + 2.0f));
			}
			else if (!stay)
			{
				vec3 spot;
				if (!FindSpotNear(pawn, target, spot, moveFar))
					return finish("untested | no free spot near it");
				pawn->SetLocation(spot);
			}
			states = target->GetStateName().ToString();
			step = Step::Aiming;
			stepTime = now;
			return true;
		}

		// Keep the camera on the target's centre: BaseCam turns toward rDestRotation
		UActor* cam = UObject::TryCast<UActor>(objectProperty(pawn, "Cam"));
		if (cam && IsAlive(target))
		{
			Rotator rot = Rotator::FromVector(target->Location() - cam->Location());
			PropertyDataOffset destOffset = cam->GetPropertyDataOffset("rDestRotation");
			if (destOffset.DataOffset != ~(size_t)0)
				cam->Value<Rotator>(destOffset) = Rotator(rot.Pitch, rot.Yaw, 0);
		}
		UObject* cursor = objectProperty(pawn, "SpellCursor");

		if (step == Step::Aiming)
		{
			if (now - stepTime < 1.0f)
				return true;
			engine->InputEvent(IK_LeftMouse, IST_Press);
			step = Step::Holding;
			stepTime = now;
			return true;
		}

		if (step == Step::Holding)
		{
			UObject* current = objectProperty(cursor, "aCurrentTarget");
			if (current == target && !locked)
			{
				locked = true;
				stepTime = now; // hold on a little longer once locked, like a player would
			}
			if ((locked && now - stepTime >= 0.5f) || (!locked && now - stepTime >= 3.0f))
			{
				if (!locked && cursor)
				{
					UObject* possible = objectProperty(cursor, "aPossibleTarget");
					cursorInfo = " | cursor " + static_cast<UActor*>(cursor)->GetStateName().ToString() + " current=" + (current ? current->Name.ToString() : std::string("None")) +
						" possible=" + (possible ? possible->Name.ToString() : std::string("None")) + " hit=" + cursor->GetPropertyAsString("bHitSomething") +
						" end=" + cursor->GetPropertyAsString("vLOS_End") + " | player " + pawn->GetStateName().ToString() + " aiming=" + pawn->GetPropertyAsString("bIsAiming");
				}
				engine->InputEvent(IK_LeftMouse, IST_Release);
				step = Step::Watching;
				stepTime = now;
			}
			return true;
		}

		// Watching: which spell flew, how the target reacts
		UObject* wand = objectProperty(pawn, "Weapon");
		UActor* last = UObject::TryCast<UActor>(objectProperty(wand, "LastCastedSpell"));
		if (last && last != spellSeen)
		{
			spellSeen = last;
			spellName = last->Class->Name.ToString();
		}
		std::string state = IsAlive(target) ? target->GetStateName().ToString() : std::string("(destroyed)");
		if (states.rfind(state) != states.size() - state.size())
			states += " -> " + state;
		if (now - stepTime < 4.0f && IsAlive(target))
			return true;
		return finish(std::string(locked ? "locked" : "NO LOCK") + " | spell " + spellName + " | target: " + states + cursorInfo);
	});
}

void RealCastCommandlet::OnPrintHelp(DebuggerApp* console)
{
	console->WriteOutput("realcast <actor> [far|here|from <dx> <dy>]   e.g. realcast ChestWood1, realcast GridMover1 from 200 0" + console->NewLine());
}

WalkToCommandlet::WalkToCommandlet()
{
	SetLongFormName("walkto");
	SetShortDescription("HP2: walk the player to a point the way a player does: turn the camera toward it and hold the forward key");
}

void WalkToCommandlet::OnCommand(DebuggerApp* console, const std::string& args)
{
	// "walkto <x> <y> [secs] [jumpx jumpy]": HP2 moves harry relative to the camera, so the camera is turned toward the
	// point every frame while Up is held, until harry is there or the time is up. Logs a WALKTO line every quarter second
	// with where harry is, his state, physics and base (climbing a ledge shows as his state and a rising z). With a jump
	// point, the jump key (Ctrl) is tapped on the frame harry gets within 16 units of it, as a player jumps off an edge.
	UPawn* pawn = engine && engine->viewport ? engine->viewport->Actor() : nullptr;
	float x = 0.0f, y = 0.0f, seconds = 6.0f, jumpX = 0.0f, jumpY = 0.0f;
	int count = pawn ? std::sscanf(args.c_str(), "%f %f %f %f %f", &x, &y, &seconds, &jumpX, &jumpY) : 0;
	if (count < 2 || count == 4)
	{
		OnPrintHelp(console);
		return;
	}
	bool jump = count == 5;

	float start = -1.0f, lastLog = -1.0f;
	int jumpFrames = -1;
	console->FrameWatchers.push_back([=]() mutable
	{
		float now = engine->LevelInfo ? engine->LevelInfo->TimeSeconds() : 0.0f;
		if (start < 0.0f)
		{
			start = now;
			engine->InputEvent(IK_Up, IST_Press);
		}
		if (jump && jumpFrames < 0)
		{
			vec3 toJump = vec3(jumpX, jumpY, pawn->Location().z) - pawn->Location();
			if (toJump.x * toJump.x + toJump.y * toJump.y < 16.0f * 16.0f)
			{
				LogMessage("WALKTO jump at " + VecStr(pawn->Location()));
				engine->InputEvent(IK_Ctrl, IST_Press);
				jumpFrames = 0;
			}
		}
		else if (jumpFrames >= 0 && ++jumpFrames == 3)
		{
			engine->InputEvent(IK_Ctrl, IST_Release);
		}
		vec3 to = vec3(x, y, pawn->Location().z) - pawn->Location();
		bool arrived = to.x * to.x + to.y * to.y < 24.0f * 24.0f;
		if (now - lastLog >= 0.25f || arrived || now - start >= seconds)
		{
			lastLog = now;
			UObject* base = pawn->ActorBase();
			LogMessage("WALKTO t=" + std::to_string(now - start).substr(0, 4) + " at " + VecStr(pawn->Location()) + " " + pawn->GetStateName().ToString() +
				" physics=" + std::to_string((int)pawn->Physics()) + " base=" + (base ? base->Name.ToString() : std::string("None")));
		}
		if (arrived || now - start >= seconds)
		{
			engine->InputEvent(IK_Up, IST_Release);
			LogMessage(std::string("WALKTO ") + (arrived ? "arrived" : "stopped short") + " at " + VecStr(pawn->Location()));
			return false;
		}

		PropertyDataOffset camOffset = pawn->GetPropertyDataOffset("Cam");
		UActor* cam = camOffset.DataOffset != ~(size_t)0 ? UObject::TryCast<UActor>(pawn->Value<UObject*>(camOffset)) : nullptr;
		if (cam)
		{
			PropertyDataOffset destOffset = cam->GetPropertyDataOffset("rDestRotation");
			if (destOffset.DataOffset != ~(size_t)0)
				cam->Value<Rotator>(destOffset) = Rotator(0, Rotator::FromVector(to).Yaw, 0);
		}
		return true;
	});
}

void WalkToCommandlet::OnPrintHelp(DebuggerApp* console)
{
	console->WriteOutput("walkto <x> <y> [secs] [jumpx jumpy]   e.g. walkto -336 -900 6, or walkto 1045 -5364 4 1180 -5364 to jump off at that point" + console->NewLine());
}

SkipCutsCommandlet::SkipCutsCommandlet()
{
	SetLongFormName("skipcuts");
	SetShortDescription("HP2: press Enter a while after each cutscene starts, and log whether it and the player come back");
}

void SkipCutsCommandlet::OnCommand(DebuggerApp* console, const std::string& args)
{
	// "skipcuts <delay> [seconds]": for every cutscene that starts playing, press Enter <delay> seconds of game time
	// later (the player's skip key), then log when it finishes and whether harry is free again. A cutscene still
	// playing 20 seconds after the skip, or harry still held by one, is logged as STUCK.
	float delay = args.empty() ? 2.0f : (float)std::atof(args.c_str());
	size_t space = args.find(' ');
	float duration = space != std::string::npos ? (float)std::atof(args.c_str() + space + 1) : 600.0f;

	struct Watched
	{
		UActor* cutscene = nullptr;
		std::string file;
		float started = 0.0f, skipped = -1.0f, finished = -1.0f;
		bool reported = false;
	};
	ULevel* level = nullptr;
	std::vector<Watched> watched;
	float levelTime = 0.0f, endTime = -1.0f;
	bool releaseEnter = false;

	console->FrameWatchers.push_back([=]() mutable
	{
		if (!engine->Level || !engine->LevelInfo)
			return true;
		if (releaseEnter)
		{
			engine->InputEvent(IK_Enter, IST_Release);
			releaseEnter = false;
		}

		// Time keeps going across level changes (TimeSeconds starts over in each level)
		float now = engine->LevelInfo->TimeSeconds();
		if (engine->Level != level)
		{
			level = engine->Level;
			watched.clear();
			levelTime = now;
		}
		if (endTime < 0.0f)
			endTime = duration;
		float dt = std::max(now - levelTime, 0.0f);
		levelTime = now;
		endTime -= dt;

		UPlayerPawn* harry = engine->viewport ? engine->viewport->Actor() : nullptr;
		std::string harryState = harry ? harry->Name.ToString() + " " + harry->GetStateName().ToString() : std::string("no player");

		for (UActor* actor : engine->Level->Actors)
		{
			if (!actor || !actor->IsA("CutScene"))
				continue;
			bool playing = actor->GetStateName() == "Running" || actor->GetStateName() == "FastForwarding";
			auto it = std::find_if(watched.begin(), watched.end(), [&](const Watched& w) { return w.cutscene == actor; });
			if (it == watched.end())
			{
				if (!playing)
					continue;
				Watched w;
				w.cutscene = actor;
				w.file = actor->GetPropertyAsString("FileName");
				w.started = now;
				watched.push_back(w);
				LogMessage("SKIPCUTS start " + actor->Name.ToString() + " " + w.file);
				continue;
			}

			Watched& w = *it;
			if (w.skipped < 0.0f && playing && now - w.started >= delay)
			{
				engine->InputEvent(IK_Enter, IST_Press);
				releaseEnter = true;
				w.skipped = now;
				LogMessage("SKIPCUTS skip " + actor->Name.ToString() + " " + w.file + " after " + std::to_string((int)(now - w.started)) + "s");
			}
			if (w.finished < 0.0f && !playing)
			{
				w.finished = now;
				LogMessage("SKIPCUTS done " + actor->Name.ToString() + " " + w.file + " state=" + actor->GetStateName().ToString() +
					(w.skipped >= 0.0f ? " " + std::to_string(now - w.skipped).substr(0, 4) + "s after the skip" : std::string(" before the skip")) + ", player " + harryState);
			}
			if (!w.reported && w.skipped >= 0.0f && now - w.skipped > 20.0f)
			{
				w.reported = true;
				bool harryHeld = harry && (harry->GetStateName() == "stateCutIdle" || harry->GetStateName().ToString().find("Doing") == 0 ||
					harry->GetStateName() == "stateMovingToLoc" || harry->GetStateName() == "stateTurningTo");
				if (w.finished < 0.0f)
					LogMessage("SKIPCUTS STUCK " + actor->Name.ToString() + " " + w.file + " still " + actor->GetStateName().ToString() + " 20s after the skip, player " + harryState);
				else if (harryHeld)
					LogMessage("SKIPCUTS STUCK player " + harryState + " 20s after skipping " + actor->Name.ToString() + " " + w.file);
				else
					LogMessage("SKIPCUTS ok " + actor->Name.ToString() + " " + w.file + ", player " + harryState);
			}
		}
		return endTime > 0.0f;
	});
	console->WriteOutput("Skipping cutscenes " + std::to_string(delay) + "s after they start" + console->NewLine());
}

void SkipCutsCommandlet::OnPrintHelp(DebuggerApp* console)
{
	console->WriteOutput("skipcuts <seconds after start> [for how many seconds]   e.g. skipcuts 3" + console->NewLine());
}

WatchActorCommandlet::WatchActorCommandlet()
{
	SetLongFormName("watchactor");
	SetShortDescription("Log an actor's state and animation (and its anim channels') to the engine log for a while");
}

void WatchActorCommandlet::OnCommand(DebuggerApp* console, const std::string& args)
{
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
	auto it = std::find(words.begin(), words.end(), "near");
	bool moveNear = it != words.end();
	if (moveNear)
		words.erase(it);
	if (words.empty())
	{
		OnPrintHelp(console);
		return;
	}

	// Spawned actors can reuse a map actor's name: "Name#2" picks the second actor with that name
	size_t hash = words[0].find('#');
	int skip = hash != std::string::npos ? std::max(std::atoi(words[0].c_str() + hash + 1), 1) - 1 : 0;
	NameString targetName(words[0].substr(0, hash));
	UActor* target = nullptr;
	for (UActor* actor : engine->Level->Actors)
	{
		if (actor && actor->Name == targetName && skip-- == 0)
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
	float duration = words.size() > 1 ? (float)std::atof(words[1].c_str()) : 10.0f;
	std::vector<std::string> props(words.begin() + std::min<size_t>(words.size(), 2), words.end());

	UPawn* pawn = engine->viewport ? engine->viewport->Actor() : nullptr;
	if (moveNear && pawn)
	{
		vec3 spot;
		if (FindSpotNear(pawn, target, spot))
			pawn->SetLocation(spot);
		else
			console->WriteOutput("No free spot near " + target->Name.ToString() + console->NewLine());
	}

	// A line every quarter second of game time: state, animation and frame, for the actor and each anim channel it owns
	auto animText = [](UActor* actor)
	{
		char frame[32];
		std::snprintf(frame, sizeof(frame), "%.2f", actor->AnimFrame());
		return actor->GetStateName().ToString() + " anim=" + actor->AnimSequence().ToString() + "@" + frame + " rate=" + std::to_string(actor->AnimRate()).substr(0, 5) +
			" stamp=" + std::to_string(actor->AnimPlayStamp);
	};
	float start = engine->LevelInfo ? engine->LevelInfo->TimeSeconds() : 0.0f;
	float next = start;
	console->FrameWatchers.push_back([=]() mutable
	{
		float now = engine->LevelInfo ? engine->LevelInfo->TimeSeconds() : 0.0f;
		if (!IsAlive(target))
		{
			LogMessage("WATCH " + target->Name.ToString() + " is gone");
			return false;
		}
		if (now < next)
			return true;
		next = now + 0.25f;

		char time[32];
		std::snprintf(time, sizeof(time), "%.2f", now - start);
		std::string line = "WATCH t=" + std::string(time) + " " + target->Name.ToString() + " " + animText(target);
		if (pawn)
			line += " dist=" + std::to_string((int)length(target->Location() - pawn->Location())) + (target->PlayerCanSeeMe() ? " seen" : " unseen");
		for (const std::string& prop : props)
		{
			try
			{
				line += " " + prop + "=" + target->GetPropertyAsString(prop);
			}
			catch (const std::exception&)
			{
				line += " " + prop + "=?";
			}
		}
		for (UActor* child : target->ChildActors)
		{
			if (child && child->IsAnimChannel())
				line += " | " + child->Name.ToString() + " bone=" + std::to_string(child->GetAnimBone() - 1) + " " + animText(child);
		}
		LogMessage(line);
		return now - start < duration;
	});
	console->WriteOutput("Watching " + target->Name.ToString() + " for " + std::to_string((int)duration) + " seconds" + console->NewLine());
}

void WatchActorCommandlet::OnPrintHelp(DebuggerApp* console)
{
	console->WriteOutput("watchactor <actor>[#n] [seconds] [near] [property...]   e.g. watchactor firecrabSmall0 20 near TimeUntilNextFire" + console->NewLine());
	console->WriteOutput("    #n picks the n-th actor with that name (spawned actors can reuse a map actor's name)" + console->NewLine());
}

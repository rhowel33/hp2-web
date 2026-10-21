
#include "Precomp.h"
#include "UActor.h"
#include "Package/PackageManager.h"
#include "Utils/File.h"
#include "Packages/Core/UClass.h"
#include "Packages/Engine/UViewport.h"
#include "Packages/Engine/Actors/USpawnNotify.h"
#include "Packages/Engine/Actors/Info/ULevelInfo.h"
#include "Packages/Engine/Actors/Info/UGameInfo.h"
#include "Packages/Engine/Actors/Pawn/UPlayerPawn.h"
#include "Packages/Engine/Resources/Level/ULevel.h"
#include "Packages/Engine/Resources/Level/UModel.h"
#include "Packages/Engine/Subsystems/USurrealAudioDevice.h"
#include "Utils/Logger.h"
#include "Engine.h"
#include "VM/ScriptCall.h"
#include "VM/Frame.h"

UActor* UActor::DebugTraceActor = nullptr;
UClass* UActor::DebugTraceNextSpawn = nullptr;
UActor* UActor::DebugTraceTarget = nullptr;
std::string UActor::DebugTraceLastTouch, UActor::DebugTraceDestroyedBy;

void UActor::DebugTrace(const std::string& text)
{
	LogMessage("[trace " + DebugTraceActor->Name.ToString() + "] " + text);
}

UActor* UActor::Spawn(UClass* SpawnClass, std::optional<UActor*> SpawnOwner, std::optional<NameString> SpawnTag, std::optional<vec3> SpawnLocation, std::optional<Rotator> SpawnRotation)
{
	if (!SpawnClass || SpawnClass->ClsFlags & ClassFlags::Abstract)
	{
		LogMessage("Could not spawn class: " + (SpawnClass ? SpawnClass->Name.ToString() : std::string("null")));
		return nullptr;
	}

	vec3 location = SpawnLocation ? *SpawnLocation : Location();
	Rotator rotation = SpawnRotation ? *SpawnRotation : Rotation();

	float radius = SpawnClass->GetDefaultObject<UActor>()->CollisionRadius();
	float height = SpawnClass->GetDefaultObject<UActor>()->CollisionHeight();
	bool bCollideWorld = SpawnClass->GetDefaultObject<UActor>()->bCollideWorld();
	bool bCollideWhenPlacing = SpawnClass->GetDefaultObject<UActor>()->bCollideWhenPlacing();
	if (bCollideWorld || bCollideWhenPlacing)
	{
		auto result = CheckLocation(location, radius, height, bCollideWorld || bCollideWhenPlacing);
		if (!result.first)
		{
			LogMessage("Could not find usable location when trying to spawn: " + SpawnClass->Name.ToString());
			return nullptr;
		}
		location = result.second;
	}

	// To do: package needs to be grabbed from outer, or the "transient package" if it is None, a virtual package for runtime objects
	// To do: find unique new name in the package
	static std::map<NameString, int> nextIndex;
	NameString name = SpawnClass->Name.ToString() + std::to_string(nextIndex[SpawnClass->Name]++);
	UActor* actor = UObject::Cast<UActor>(engine->LevelPackage->NewObject(name, UObject::Cast<UClass>(SpawnClass), ObjectFlags::Transient, true));

	actor->Outer() = XLevel()->Outer();
	actor->XLevel() = XLevel();
	actor->Level() = Level();
	actor->Tag() = (SpawnTag && !SpawnTag->IsNone()) ? *SpawnTag : SpawnClass->Name;
	actor->bTicked() = bTicked(); // To do: should it tick in the same world tick it was spawned in or wait until the next one?
	actor->Instigator() = Instigator();
	actor->Brush() = nullptr;
	actor->Location() = location;
	actor->OldLocation() = location;
	actor->Rotation() = rotation;
	actor->Region().Zone = actor->Level();
	actor->Index = (int)XLevel()->Actors.size();
	XLevel()->Actors.push_back(actor);
	XLevel()->Collision.AddToCollision(actor);

	if (DebugTraceNextSpawn && actor->IsA(DebugTraceNextSpawn->Name))
	{
		DebugTraceActor = actor;
		DebugTraceNextSpawn = nullptr;
		DebugTrace("spawned at (" + std::to_string(location.x) + "," + std::to_string(location.y) + "," + std::to_string(location.z) + ")");
	}

	actor->SetOwner(SpawnOwner.has_value() && SpawnOwner.value() ? *SpawnOwner : nullptr);

	if (Level()->bBegunPlay())
	{
		CallEvent(actor, EventName::Spawned);
		CallEvent(actor, EventName::PreBeginPlay);
		CallEvent(actor, EventName::BeginPlay);

		if (actor->bDeleteMe())
		{
			LogMessage("Object deleted itself during Spawn!");
			return nullptr;
		}

		// To do: we need to call EventName::EncroachingOn events here?

		actor->InitActorZone();

		CallEvent(actor, EventName::PostBeginPlay);
		CallEvent(actor, EventName::SetInitialState);
		if (engine->LaunchInfo.IsDeusEx())
			CallEvent(actor, "PostPostBeginPlay");

		actor->InitBase();

		if (engine->LaunchInfo.ue1Version >= 400)
		{
			static bool spawnNotificationLocked = false;
			if (!spawnNotificationLocked)
			{
				struct NotificationLockGuard
				{
					NotificationLockGuard() { spawnNotificationLocked = true; }
					~NotificationLockGuard() { spawnNotificationLocked = false; }
				} lockGuard;

				for (USpawnNotify* notifyObj = Level()->SpawnNotify(); notifyObj != nullptr; notifyObj = notifyObj->Next())
				{
					UClass* cls = notifyObj->ActorClass();
					if (cls && actor->IsA(cls->Name))
						actor = UObject::Cast<UGameInfo>(CallEvent(notifyObj, EventName::SpawnNotification, { ExpressionValue::ObjectValue(actor) }).ToObject());
				}
			}
		}
	}

	return actor;
}

float UActor::WorldLightRadius()
{
	float radius = ((int)LightRadius() + 1) * 25.0f;
	// HP2's AActor::WorldLightRadius also scales by DrawScale (at least 1). Quidditch's sky lights (DrawScale 5) reach the
	// stadium towers only that way.
	if (engine->LaunchInfo.IsHarryPotter2())
		radius *= std::max(DrawScale(), 1.0f);
	return radius;
}

bool UActor::Destroy()
{
	//engine->LogMessage("UActor.Destroy(" + Class->FriendlyName.ToString() + ")");

	if (bStatic() || bNoDelete())
		return false;
	if (bDeleteMe())
		return true;

	// UE1's ULevel::DestroyActor first sends EndState to an actor that is in a state, and is done if that destroyed it.
	// HP2's FinalStar ends its challenge from PickupProp.EndState, and that state's code finishes with Destroy().
	if (StateFrame && StateFrame->GetState())
	{
		CallEvent(this, EventName::EndState);
		if (bDeleteMe())
			return true;
	}

	if (this == DebugTraceActor)
	{
		// The script line that called Destroy: the first frame below Actor.Destroy itself
		DebugTraceDestroyedBy = Frame::Callstack.empty() ? "engine" : Frame::GetCallstack();
		size_t first = DebugTraceDestroyedBy.find('\n');
		if (first != std::string::npos)
			DebugTraceDestroyedBy = DebugTraceDestroyedBy.substr(first + 1, DebugTraceDestroyedBy.find('\n', first + 1) - first - 1);
		DebugTrace("destroyed" + std::string(Frame::Callstack.empty() ? "" : ", from script:\n" + Frame::GetCallstack()));
		DebugTraceActor = nullptr;
	}

	bDeleteMe() = true;

	//GotoState({}, {}); // What should happen to function calls after Destroy() has been called? Razor2 calls SetRoll afterwards!
	SetBase(nullptr, true);

	engine->audiodev->ActorDestroyed(this);

	ULevel* level = XLevel();

	RemoveFromBspNode();
	level->Collision.RemoveFromCollision(this);

	CallEvent(this, EventName::Destroyed);

	if (engine->LaunchInfo.IsUnrealTournament_469())
	{
		for (const auto actor : Touching_UT469())
			if (actor)
				UnTouch(actor);
	}
	else
	{
		for (const auto actor : Touching())
			if (actor)
				UnTouch(actor);
	}


	SetOwner(nullptr);

	while (!ChildActors.empty())
	{
		ChildActors.back()->SetOwner(nullptr);
	}
	while (!BasedActors.empty())
	{
		BasedActors.back()->SetBase(nullptr, true);
	}

	if (Index == -1)
		throw std::runtime_error("Actor index was never set!");
	level->Actors[Index] = nullptr;
	level->DestroyedSinceCleanup++;

	return true;
}

void UActor::Tick(float elapsed)
{
	if (engine->LaunchInfo.IsDeusEx())
	{
		DistanceFromPlayer() = length(engine->viewport->Actor()->Location() - Location());
	}

	TickAnimation(elapsed);
	if (engine->LaunchInfo.IsDeusEx())
		TickBlendAnimation(elapsed);
	if (engine->LaunchInfo.IsHarryPotter2())
	{
		TickRootMotion();
		UpdateWeaponLocation();
	}

	if (Role() >= ROLE_SimulatedProxy && IsEventEnabled(EventName::Tick))
	{
		CallEvent(this, EventName::Tick, { ExpressionValue::FloatValue(elapsed) });
	}

	if (StateFrame)
	{
		LatentRunState latentState = StateFrame->GetLatentState();
		if (latentState == LatentRunState::Sleep)
		{
			SleepTimeLeft = std::max(SleepTimeLeft - elapsed, 0.0f);
			if (SleepTimeLeft == 0.0f)
				StateFrame->SetLatentState(LatentRunState::Continue);
		}
		else if (latentState == LatentRunState::FinishInterpolation)
		{
			if (!bInterpolating())
				StateFrame->SetLatentState(LatentRunState::Continue);
		}

		if (Role() >= ROLE_SimulatedProxy && StateFrame->GetLatentState() == LatentRunState::Continue)
		{
			StateFrame->Tick();
		}
	}

	TickPhysics(elapsed);

	if (TimerRate() > 0.0f) // Role() == ROLE_Authority && RemoteRole() == ROLE_AutonomousProxy
	{
		TimerCounter() += elapsed;
		while (TimerRate() > 0.0f && TimerCounter() > TimerRate())
		{
			TimerCounter() -= TimerRate();
			if (!bTimerLoop())
				TimerRate() = 0.0f;
			CallEvent(this, EventName::Timer);
		}
	}
}

bool UActor::Move(const vec3& delta)
{
	return TryMove(delta).Fraction == 1.0f;
}

bool UActor::MoveSmooth(const vec3& delta)
{
	CollisionHit hit = TryMoveSmooth(delta);
	return hit.Fraction != 1.0f;
}

void UActor::MakeNoise(float loudness)
{
	UPawn* noisePawn = UObject::Cast<UPawn>(Instigator());

	if (!noisePawn || Level()->NetMode() == NM_Client)
		return;

	float currentTime = Level()->TimeSeconds();
	vec3 delta1 = noisePawn->noise1spot() - Location();
	vec3 delta2 = noisePawn->noise2spot() - Location();
	if ((noisePawn->noise1time() > currentTime - 0.2f && dot(delta1, delta1) < 2500.0f && noisePawn->noise1loudness() >= 0.9f * loudness) ||
		(noisePawn->noise2time() > currentTime - 0.2f && dot(delta2, delta2) < 2500.0f && noisePawn->noise2loudness() >= 0.9f * loudness))
	{
		return;
	}

	if (noisePawn->noise1time() < currentTime - 0.18f)
	{
		noisePawn->noise1time() = currentTime;
		noisePawn->noise1spot() = Location();
		noisePawn->noise1loudness() = loudness;
	}
	else if (noisePawn->noise2time() < currentTime - 0.18f)
	{
		noisePawn->noise2time() = currentTime;
		noisePawn->noise2spot() = Location();
		noisePawn->noise2loudness() = loudness;
	}
	else if (dot(delta1, delta1) < 2500.0f)
	{
		noisePawn->noise1time() = currentTime;
		noisePawn->noise1spot() = Location();
		noisePawn->noise1loudness() = loudness;
	}
	else if (noisePawn->noise2loudness() <= loudness)
	{
		noisePawn->noise2time() = currentTime;
		noisePawn->noise2spot() = Location();
		noisePawn->noise2loudness() = loudness;
	}

	for (UPawn* pawn = Level()->PawnList(); pawn != nullptr; pawn = pawn->nextPawn())
	{
		if (pawn != noisePawn && pawn->CanHearNoise(this, loudness))
		{
			CallEvent(pawn, EventName::HearNoise, { ExpressionValue::FloatValue(loudness), ExpressionValue::ObjectValue(this) });
		}
	}
}

// In a single player game only the local player looks (UE1's AActor::TestCanSeeMe). It sees what it is viewing from,
// and anything within a distance that grows with the actor's collision radius that is less than 60 degrees off its
// view axis (either way along it, the test squares the cosine; behind view skips this) and in its line of sight.
bool UActor::PlayerCanSeeMe()
{
	UPlayerPawn* viewer = engine->viewport ? engine->viewport->Actor() : nullptr;
	if (!viewer)
		return false;
	if (viewer->ViewTarget() == this)
		return true;

	vec3 L = Location() - viewer->Location();
	float dist2 = dot(L, L);
	if (dist2 >= (CollisionRadius() + 3.6f) * 100000.0f)
		return false;

	if (!viewer->bBehindView())
	{
		float d = dot(Coords::Rotation(viewer->ViewRotation()).XAxis, L);
		if (d * d < dist2 * 0.25f)
			return false;
	}

	return viewer->LineOfSightTo(this, false);
}

UTexture* UActor::CreateTextureFromScreenShot(UViewport* vport)
{
	LogUnimplemented("Actor.CreateTextureFromScreenShot");
	return nullptr;
}

UTexture* UActor::CreateTextureFromBMP(const std::string& name, const std::string& filename)
{
	LogUnimplemented("Actor.CreateTextureFromBMP");
	return nullptr;
}

bool UActor::SaveObjectAsFile(const std::string& dir, UObject* object)
{
	LogUnimplemented("Actor.SaveObjectAsFile");
	return false;
}

bool UActor::LoadObjectAsFile(const std::string& dir, UObject* object)
{
	LogUnimplemented("Actor.LoadObjectAsFile");
	return false;
}

// HP2 writes a GameSaveInfo (level name and nearest save point) next to each save as "GameSaveInfo0". Only
// LoadGameSaveInfo reads it back, so it is stored as a plain property list in the slot folder.
bool UActor::SaveGameSaveInfo(const std::string& dir, UObject* object)
{
	if (!object || dir.empty())
		return false;

	try
	{
		fs::path folder = engine->packages->GetSaveFolderPath();
		fs::create_directories(folder);
		std::string text;
		for (UProperty* prop : object->GetAllProperties())
			text += prop->Name.ToString() + "=" + object->GetPropertyAsString(prop->Name) + "\r\n";
		File::write_all_text((folder / convert_path_separators(dir + ".txt")).string(), text);
		return true;
	}
	catch (const std::exception& e)
	{
		LogMessage("SaveGameSaveInfo failed: " + std::string(e.what()));
		return false;
	}
}

bool UActor::LoadGameSaveInfo(const std::string& dir, UObject* object)
{
	if (!object || dir.empty())
		return false;

	try
	{
		fs::path filename = engine->packages->GetSaveFolderPath() / convert_path_separators(dir + ".txt");
		if (!fs::exists(filename))
			return false;
		for (std::string line : File::read_all_lines(filename.string()))
		{
			if (!line.empty() && line.back() == '\r')
				line.pop_back();
			size_t pos = line.find('=');
			if (pos != std::string::npos && object->HasProperty(line.substr(0, pos)))
				object->SetPropertyFromString(line.substr(0, pos), line.substr(pos + 1));
		}
		return true;
	}
	catch (const std::exception& e)
	{
		LogMessage("LoadGameSaveInfo failed: " + std::string(e.what()));
		return false;
	}
}

bool UActor::IsOSVer2kOrXP()
{
	return true;
}

void UActor::AIClearEvent(const NameString& eventName)
{
	LogUnimplemented("Actor.AIClearEvent");
}

void UActor::AIClearEventCallback(const NameString& eventName)
{
	LogUnimplemented("Actor.AIClearEventCallback");
}

void UActor::AIEndEvent(const NameString& eventName, uint8_t eventType)
{
	LogUnimplemented("Actor.AIEndEvent");
}

float UActor::AIGetLightLevel(const vec3& Location)
{
	LogUnimplemented("Actor.AIGetLightLevel");
	return 1.0f;
}

void UActor::AISendEvent(const NameString& eventName, uint8_t eventType, std::optional<float> Value, std::optional<float> Radius)
{
	LogUnimplemented("Actor.AISendEvent");
	//LogUnimplemented(Name.ToString() + ": AISendEvent('" + eventName.ToString() + "')");
}

void UActor::AISetEventCallback(const NameString& eventName, const NameString& callback, std::optional<NameString> scoreCallback, std::optional<bool> bCheckVisibility, std::optional<bool> bCheckDir, std::optional<bool> bCheckCylinder, std::optional<bool> bCheckLOS)
{
	LogUnimplemented("Actor.AISetEventCallback");
	//LogMessage(Name.ToString() + ": AISetEventCallback('" + eventName.ToString() + "')");
}

void UActor::AIStartEvent(const NameString& eventName, uint8_t eventType, std::optional<float> Value, std::optional<float> Radius)
{
	LogUnimplemented("Actor.AIStartEvent");
	//LogUnimplemented(Name.ToString() + ": AIStartEvent('" + eventName.ToString() + "')");
}

float UActor::AIVisibility(std::optional<bool> bIncludeVelocity)
{
	LogUnimplemented("Actor.AIVisibility");
	//LogMessage(Name.ToString() + ": AIVisibility");
	return 0.0f;
}

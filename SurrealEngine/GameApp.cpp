
#include "Precomp.h"
#include "Utils/Exception.h"
#include "Utils/Logger.h"
#include "Utils/CommandLine.h"
#include "GameApp.h"
#include "GameFolder.h"
#include "Engine.h"
#include "UI/WidgetResourceData.h"
#include "UI/ErrorWindow/ErrorWindow.h"
#include "UI/Launcher/LauncherWindow.h"
#include "Utils/File.h"
#include <stdexcept>
#include <iostream>
#ifdef __EMSCRIPTEN__
#include "Package/PackageManager.h"
#include "Packages/Engine/UViewport.h"
#include "Packages/Engine/UConsole.h"
#include "Packages/Engine/Actors/Pawn/UPlayerPawn.h"
#include "Packages/Engine/Resources/Level/ULevel.h"
#include "Packages/Engine/Subsystems/USurrealAudioDevice.h"
#include "Packages/Core/Properties/UProperty.h"
#include "Packages/Core/UClass.h"
#include "VM/ScriptCall.h"
#include <emscripten.h>

// The browser must get control back after every frame, so the engine is driven from its main loop
static void RunBrowserFrame(void* data)
{
	Engine* engine = static_cast<Engine*>(data);
	try
	{
		engine->RunFrame();
		if (engine->quit)
		{
			emscripten_cancel_main_loop();
			engine->Shutdown();
			delete engine;
		}
	}
	catch (const std::exception& e)
	{
		emscripten_cancel_main_loop();
		std::cerr << "Execution could not continue: " << e.what() << std::endl;
	}
}

// The browser can close the page without warning, so the engine never gets to save its ini files on shutdown.
// The page calls this when it is hidden, before it stores changed game files.
extern "C" EMSCRIPTEN_KEEPALIVE void SurrealSaveConfig()
{
	try
	{
		if (engine && engine->packages)
			engine->packages->SaveAllIniFiles();
	}
	catch (const std::exception& e)
	{
		std::cerr << "Could not save the ini files: " << e.what() << std::endl;
	}
}

// Runs a console command (such as "savegame") for the player, like a script would. For testing from the browser
extern "C" EMSCRIPTEN_KEEPALIVE void SurrealConsoleCommand(const char* command)
{
	try
	{
		if (!engine || !engine->viewport || !engine->viewport->Actor())
			return;
		uint32_t foundValue = 0;
		BitfieldBool found = { &foundValue, 1 };
		std::string result = engine->ConsoleCommand(engine->viewport->Actor(), command, found);
		if (!result.empty())
			LogMessage(result);
	}
	catch (const std::exception& e)
	{
		std::cerr << "Console command failed: " << e.what() << std::endl;
	}
}

// Moves the player to a spot and turns it to a yaw (in Unreal rotation units). For testing from the browser
extern "C" EMSCRIPTEN_KEEPALIVE void SurrealSetPlayerPosition(float x, float y, float z, int yaw)
{
	if (!engine || !engine->viewport || !engine->viewport->Actor())
		return;
	UPlayerPawn* player = engine->viewport->Actor();
	player->SetLocation(vec3(x, y, z));
	Rotator rotation = player->Rotation();
	rotation.Yaw = yaw;
	player->SetRotation(rotation);
	player->DesiredRotation().Yaw = yaw;
	player->ViewRotation().Yaw = yaw;
}

// Moves any actor in the current level, touching what it lands in like the player teleport does.
// Returns false if there's no such actor or it can't go there (such as outside the level). For testing from the browser
extern "C" EMSCRIPTEN_KEEPALIVE bool SurrealSetActorPosition(const char* name, float x, float y, float z)
{
	if (!engine || !engine->Level)
		return false;
	NameString actorName = name;
	for (UActor* actor : engine->Level->Actors)
	{
		if (actor && actor->Name == actorName)
			return actor->SetLocation(vec3(x, y, z));
	}
	return false;
}

// Triggers every actor tagged with an event, as if the player set off a trigger with that Event (like the debugger's "props event").
// For testing from the browser, since causeevent needs cheats
extern "C" EMSCRIPTEN_KEEPALIVE int SurrealTriggerEvent(const char* event)
{
	if (!engine || !engine->Level)
		return 0;
	try
	{
		UActor* player = engine->viewport ? engine->viewport->Actor() : nullptr;
		NameString tag = event;
		int count = 0;
		Array<UActor*> actors = engine->Level->Actors;
		for (UActor* actor : actors)
		{
			if (!actor || actor->bDeleteMe() || actor->Tag() != tag)
				continue;
			CallEvent(actor, "Trigger", { ExpressionValue::ObjectValue(player), ExpressionValue::ObjectValue(player) });
			count++;
		}
		return count;
	}
	catch (const std::exception& e)
	{
		std::cerr << "Triggering " << event << " failed: " << e.what() << std::endl;
		return 0;
	}
}

// Location and state of an actor in the current level, plus any properties named after it ("SpellCursor0/aCurrentTarget/bHitSomething").
// "@player" is the player, whatever its name in this level. "@console" is the player's console, which has only properties.
// For testing from the browser
extern "C" EMSCRIPTEN_KEEPALIVE const char* SurrealDescribeActor(const char* nameAndProperties)
{
	static std::string result;
	result.clear();
	if (!engine || !engine->Level)
		return result.c_str();
	std::vector<std::string> parts;
	std::string text = nameAndProperties;
	for (size_t start = 0, end; start <= text.size(); start = end + 1)
	{
		end = std::min(text.find('/', start), text.size());
		parts.push_back(text.substr(start, end - start));
	}
	UObject* object = nullptr;
	UActor* actor = nullptr;
	if (parts[0] == "@console")
	{
		object = engine->console;
	}
	else
	{
		NameString actorName = parts[0] == "@player" && engine->viewport && engine->viewport->Actor() ? engine->viewport->Actor()->Name : NameString(parts[0]);
		for (UActor* levelActor : engine->Level->Actors)
		{
			if (levelActor && levelActor->Name == actorName)
			{
				actor = levelActor;
				break;
			}
		}
		object = actor;
	}
	if (object)
	{
		if (actor)
		{
			vec3 location = actor->Location();
			result = std::to_string((int)location.x) + "," + std::to_string((int)location.y) + "," + std::to_string((int)location.z) + " yaw=" + std::to_string(actor->Rotation().Yaw) + " state=" + actor->GetStateName().ToString();
			if (UPawn* pawn = UObject::TryCast<UPawn>(actor))
				result += " view=" + std::to_string(pawn->ViewRotation().Yaw) + "," + std::to_string(pawn->ViewRotation().Pitch);
		}
		for (size_t i = 1; i < parts.size(); i++)
		{
			try
			{
				// "SpellBook[13]" reads one element of a static array
				size_t bracket = parts[i].find('[');
				if (bracket != std::string::npos)
				{
					UProperty* prop = object->GetMemberProperty(parts[i].substr(0, bracket));
					size_t index = std::stoul(parts[i].substr(bracket + 1));
					if (index >= (size_t)prop->ArrayDimension)
						throw std::out_of_range("index");
					result += " " + parts[i] + "=" + prop->PrintValue(prop->GetElement(object->PropertyData.Ptr(prop), index));
				}
				else
				{
					result += " " + parts[i] + "=" + object->GetPropertyAsString(parts[i]);
				}
			}
			catch (const std::exception&)
			{
				result += " " + parts[i] + "=?";
			}
		}
	}
	return result.c_str();
}

// HP2 actors that a spell can be cast at (eVulnerableToSpell set): "name class x,y,z spell; ...". For testing from the browser
extern "C" EMSCRIPTEN_KEEPALIVE const char* SurrealListSpellTargets()
{
	static std::string result;
	result.clear();
	if (!engine || !engine->Level)
		return result.c_str();
	for (UActor* actor : engine->Level->Actors)
	{
		if (!actor || actor->bDeleteMe())
			continue;
		std::string spell;
		try
		{
			spell = actor->GetPropertyAsString("eVulnerableToSpell");
		}
		catch (const std::exception&)
		{
			continue;
		}
		if (spell.empty() || spell == "SPELL_None" || spell == "0")
			continue;
		vec3 location = actor->Location();
		result += actor->Name.ToString() + " " + actor->Class->Name.ToString() + " " + std::to_string((int)location.x) + "," + std::to_string((int)location.y) + "," + std::to_string((int)location.z) + " " + spell + "; ";
	}
	return result.c_str();
}

// Colliding actors within a distance of a spot: "name class x,y,z r=radius h=height [block] [CollisionType]; ...". For testing from the browser
extern "C" EMSCRIPTEN_KEEPALIVE const char* SurrealListActorsNear(float x, float y, float z, float distance)
{
	static std::string result;
	result.clear();
	if (!engine || !engine->Level)
		return result.c_str();
	for (UActor* actor : engine->Level->Actors)
	{
		if (!actor || actor->bDeleteMe() || !actor->bCollideActors())
			continue;
		vec3 location = actor->Location();
		if (length(location - vec3(x, y, z)) > distance)
			continue;
		result += actor->Name.ToString() + " " + actor->Class->Name.ToString() + " " + std::to_string((int)location.x) + "," + std::to_string((int)location.y) + "," + std::to_string((int)location.z);
		result += " r=" + std::to_string((int)actor->CollisionRadius()) + " h=" + std::to_string((int)actor->CollisionHeight());
		if (actor->bBlockActors())
			result += " block";
		try
		{
			result += " " + actor->GetPropertyAsString("CollisionType");
		}
		catch (const std::exception&)
		{
		}
		result += "; ";
	}
	return result.c_str();
}

// The sounds playing right now: "Channel n: Vol: v Name; ...", like the audio stats overlay. For testing from the browser
extern "C" EMSCRIPTEN_KEEPALIVE const char* SurrealPlayingSounds()
{
	static std::string result;
	result.clear();
	if (!engine || !engine->audiodev)
		return result.c_str();
	Array<std::string> lines;
	engine->audiodev->AddStats(lines);
	for (const std::string& line : lines)
	{
		if (line.find(": None") == std::string::npos)
			result += line + "; ";
	}
	return result.c_str();
}
#endif

int GameApp::main(Array<std::string> args)
{
	// In the browser the engine keeps running after main returns, so the command line must outlive it
	static std::unique_ptr<CommandLine> cmd;
	cmd = std::make_unique<CommandLine>(args);
	commandline = cmd.get();

	// Headless mode opens no windows at all, so errors go to stdout
	bool headless = commandline->HasArg("", "--headless");
	if (!headless)
		InitWidgetResources("dark");

	try
	{
		if (!headless && ErrorWindow::CheckCrashReporter())
			return 0;

		if (commandline->HasArg("-h", "--help"))
		{
			std::cout << "SurrealEngine [--url=<mapname>] [--engineversion=X] [--renderdevice=vulkan|d3d11|opengl] [--play] [--headless] [--frames=N] [--logstdout] [Path to game folder]\n";
			return 0;
		}

		if (commandline->HasArg("", "--logstdout"))
		{
			Logger::Get()->SetCallback([](const LogMessageLine& line) {
				if (line.Source.empty())
					std::cout << line.Text << std::endl;
				else
					std::cout << line.Source << ": " << line.Text << std::endl;
			});
		}

		// --play skips the launcher and starts the first game found
		int selectedGameIndex = -1;
		if (commandline->HasArg("-p", "--play") || headless)
		{
			GameFolderSelection::UpdateList();
			if (GameFolderSelection::Games.empty())
				Exception::Throw("No game found");
			selectedGameIndex = 0;
		}
		else
		{
			selectedGameIndex = LauncherWindow::ExecModal();
		}
		if (selectedGameIndex >= 0)
		{
			GameLaunchInfo info = GameFolderSelection::GetLaunchInfo(selectedGameIndex);
#ifdef __EMSCRIPTEN__
			if (!headless)
			{
				Engine* engine = new Engine(info);
				engine->Startup();
				emscripten_set_main_loop_arg(RunBrowserFrame, engine, 0, false);
				return 0;
			}
#endif
			Engine engine(info);
			engine.Run();
		}
	}
	catch (const std::exception& e)
	{
#ifdef __EMSCRIPTEN__
		std::cerr << "Execution could not continue: " << e.what() << std::endl;
		return 1;
#endif
		if (headless)
		{
			std::cout << "Execution could not continue: " << e.what() << std::endl;
			return 1;
		}
		ErrorWindow::ExecModal(e.what(), Logger::Get()->GetLog());
	}

	if (!headless)
		DeinitWidgetResources();
	return 0;
}


#include "Precomp.h"
#include "Engine.h"
#include "Utils/File.h"
#include "Utils/StrTools.h"
#include "Utils/SHA1Sum.h"
#include "Render/RenderSubsystem.h"
#include "Package/PackageManager.h"
#include "Package/ObjectStream.h"
#include "Packages/Core/UClass.h"
#include "Packages/Core/UFunction.h"
#include "Packages/Core/USubsystem.h"
#include "Packages/Core/Properties/UObjectProperty.h"
#include "Packages/Core/Properties/UStringProperty.h"
#include "Packages/Core/Properties/UFloatProperty.h"
#include "Packages/Core/Properties/UIntProperty.h"
#include "Packages/Engine/UClient.h"
#include "Packages/Engine/UConsole.h"
#include "Packages/Engine/UViewport.h"
#include "Packages/Engine/UCanvas.h"
#include "Packages/Engine/Actors/UActor.h"
#include "Packages/Engine/Actors/Pawn/UPlayerPawn.h"
#include "Packages/Engine/Actors/Brush/UMover.h"
#include "Packages/Engine/Actors/Info/ULevelInfo.h"
#include "Packages/Engine/Actors/Info/UGameInfo.h"
#include "Packages/Engine/Actors/Info/UZoneInfo.h"
#include "Packages/Engine/Actors/Info/UPlayerReplicationInfo.h"
#include "Packages/Engine/Resources/Level/ULevel.h"
#include "Packages/Engine/Resources/Level/UModel.h"
#include "Packages/Engine/Resources/UFont.h"
#include "Packages/Engine/Resources/Mesh/USkeletalMesh.h"
#include "Packages/Engine/Resources/Textures/UTexture.h"
#include "Packages/Engine/Resources/UMusic.h"
#include "Packages/Engine/Resources/USound.h"
#include "Packages/Engine/USurrealClient.h"
#include "Packages/Engine/Subsystems/UGameEngine.h"
#include "Packages/Engine/Subsystems/USurrealRenderDevice.h"
#include "Packages/Engine/Subsystems/USurrealAudioDevice.h"
#include "Packages/Engine/Subsystems/USurrealNetworkDevice.h"
#include "Packages/Extension/UPlayerPawnExt.h"
#include "Packages/Extension/Flags/UFlag.h"
#include "Packages/Extension/Flags/UFlagBase.h"
#include "Packages/Extension/Windows/UGC.h"
#include "Packages/Extension/Windows/TabGroup/URootWindow.h"
#include "Packages/ConSys/UConItem.h"
#include "Packages/ConSys/UConversation.h"
#include "Packages/ConSys/UConversationList.h"
#include "Packages/ConSys/UConversationMissionList.h"
#include "Packages/ConSys/Events/UConEvent.h"
#include "Packages/ConSys/Events/UConEventTransferObject.h"
#include "Packages/ConSys/Events/UConEventCheckObject.h"
#include "Packages/DeusEx/UDeusExLevelInfo.h"
#include "Packages/DeusEx/UDeusExSaveInfo.h"
#include "ObjectTravelInfo.h"
#include "Math/quaternion.h"
#include "Math/FrustumPlanes.h"
#include "GameWindow.h"
#include "RenderDevice/RenderDevice.h"
#include "HP2/HP2FrontEnd.h"
#include "HP2/HP2PersistentActors.h"
#include "VM/Frame.h"
#include "VM/ScriptCall.h"
#include "Video/VideoPlayer.h"
#include "Utils/Convert.h"
#include <chrono>
#include <set>

Engine* engine = nullptr;

Engine::Engine(GameLaunchInfo launchinfo) : LaunchInfo(launchinfo)
{
	engine = this;

	packages = std::make_unique<PackageManager>(LaunchInfo);

	std::srand((unsigned int)std::time(nullptr));

	auto transientpkg = packages->GetTransientPackage();
	auto enginepkg = packages->GetPackage("Engine");
	gameengine = UObject::Cast<UGameEngine>(transientpkg->NewObject("gameengine", enginepkg->GetClass("GameEngine"), ObjectFlags::Transient));
	audiodev = UObject::Cast<USurrealAudioDevice>(transientpkg->NewObject("audiodev", enginepkg->GetClass("SurrealAudioDevice"), ObjectFlags::Transient));
	renderdev = UObject::Cast<USurrealRenderDevice>(transientpkg->NewObject("renderdev", enginepkg->GetClass("SurrealRenderDevice"), ObjectFlags::Transient));
	netdev = UObject::Cast<USurrealNetworkDevice>(transientpkg->NewObject("netdev", enginepkg->GetClass("SurrealNetworkDevice"), ObjectFlags::Transient));
	client = UObject::Cast<USurrealClient>(transientpkg->NewObject("client", enginepkg->GetClass("SurrealClient"), ObjectFlags::Transient));
	viewport = UObject::Cast<UViewport>(transientpkg->NewObject("viewport", enginepkg->GetClass("Viewport"), ObjectFlags::Transient));
	canvas = UObject::Cast<UCanvas>(transientpkg->NewObject("canvas", enginepkg->GetClass("Canvas"), ObjectFlags::Transient));
	DefaultTexture = UObject::Cast<UTexture>(packages->GetPackage("Engine")->GetUObject("Texture", "DefaultTexture"));

	floatprop = GC::Alloc<UFloatProperty>(NameString(), nullptr, ObjectFlags::NoFlags);

	if (LaunchInfo.IsDeusEx())
	{
		auto extpkg = packages->GetPackage("Extension");
		deusExPackage = packages->GetPackage("DeusEx");
		dxgc = UObject::Cast<UGC>(transientpkg->NewObject("gc", extpkg->GetClass("GC"), ObjectFlags::Transient));
		dxgc->Canvas() = canvas;
		dxSaveInfo = UObject::Cast<UDXSaveInfo>(transientpkg->NewObject("DeusExSaveInfo", deusExPackage->GetClass("DeusExSaveInfo"), ObjectFlags::Transient));
		dxConMissionList = UObject::Cast<UConversationMissionList>(packages->GetPackage("DeusExConText")->GetUObject("ConversationMissionList", "ConMissionList"));
	}

	std::string consolestr = packages->GetIniValue("system", "Engine.Engine", "Console");
	std::string consolepkg = consolestr.substr(0, consolestr.find('.'));
	std::string consolecls = consolestr.substr(consolestr.find('.') + 1);
	console = UObject::Cast<UConsole>(transientpkg->NewObject("console", packages->GetPackage(consolepkg)->GetClass(consolecls), ObjectFlags::Transient));

	console->Viewport() = viewport;
	canvas->Viewport() = viewport;
	viewport->Console() = console;
}

Engine::~Engine()
{
	if (audiodev)
		audiodev->ShutdownDevice();

	// Exceptions must not escape the destructor. The folder doesn't exist on a fresh install
	try
	{
		Directory::create((Directory::localAppData() / "SurrealEngine").string());
	Logger::Get()->SaveLogAsPlaintext((Directory::localAppData() / "SurrealEngine/SE-Log-LastRun.txt").string());
	}
	catch (const std::exception&)
	{
	}

	engine = nullptr;
}

void Engine::Run()
{
	Startup();
	while (!quit)
		RunFrame();
	Shutdown();
}

void Engine::Startup()
{
	LogMessage("Game: " + LaunchInfo.gameName + " (Version: " + LaunchInfo.gameVersionString + ")");
	LoadEngineSettings();
	LogMessage("Loaded Engine settings");
	LoadKeybindings();
	LogMessage("Loaded key bindings");
	LogGamePackageSHA1Sums();

	if (!LaunchInfo.headless)
	OpenWindow();

	audiodev->InitDevice();
	if (window)
	render = std::make_unique<RenderSubsystem>(window->GetRenderDevice());

	if (engine->LaunchInfo.ue1Version > 219 && !client->StartupFullscreen)
		viewport->bWindowsMouseAvailable() = true;

	if (window)
	window->LockCursor();

	if (packages->IsKlingonHonorGuard())
	{
		PlayAVI({ "playavi", "INTRO.AVI", "N" });
	}

	objprop = GC::Alloc<UObjectProperty>(NameString(), nullptr, ObjectFlags::NoFlags);
	vecprop = GC::Alloc<UStructProperty>(NameString(), nullptr, ObjectFlags::NoFlags);
	rotprop = GC::Alloc<UStructProperty>(NameString(), nullptr, ObjectFlags::NoFlags);

	if (LaunchInfo.IsHarryPotter2() && LaunchInfo.url.empty() && window)
	{
		// Like the original executable, show HP2's front end before loading any map
		hp2FrontEnd = std::make_unique<HP2FrontEnd>(packages->GetRootFolderPath());
		return;
	}

	if (!LaunchInfo.noEntryMap)
		LoadEntryMap();

	if (LaunchInfo.IsHarryPotter2())
		HP2PersistentActors::Clear();

	if (LaunchInfo.url.empty())
		LoadMap(GetDefaultURL(packages->GetIniValue("system", "URL", "LocalMap")));
	else
		LoadMap(UnrealURL(GetDefaultURL(packages->GetIniValue("system", "URL", "LocalMap")), LaunchInfo.url));

	LoginPlayer();
}

void Engine::RunFrame()
{
	if (hp2FrontEnd)
	{
		RunHarryPotter2FrontEnd();
		return;
	}

		// Main game loop should consist of these 4 steps:
		// Tick everything
		// Render the scene
		// Check if there is a request to save the game: save the game if that's the case
		// Check if there is a new map to load (next level, saved game etc.): load it if that's the case

		// Tick everything
		if (LaunchInfo.IsUnreal1_227() && viewport->Actor())
		CurrentZoneTimeDilation = viewport->Actor()->PlayerReplicationInfo()->PlayerZone()->ZoneTimeDilation();

		float realTimeElapsed = CalcTimeElapsed();
	float entryLevelElapsed = EntryLevel ? realTimeElapsed * clamp(EntryLevelInfo->TimeDilation() * CurrentZoneTimeDilation, 0.0025f, 25.0f) : 0.0f;
	float levelElapsed = realTimeElapsed * clamp(LevelInfo->TimeDilation() * CurrentZoneTimeDilation, 0.0025f, 25.0f);

		TotalTime += realTimeElapsed;

		if (EntryLevel && EntryLevel != Level)
			EntryLevelInfo->TimeSeconds() += entryLevelElapsed;
		if (Level)
			LevelInfo->TimeSeconds() += levelElapsed;

		Logger::Get()->SetTimeSeconds(LevelInfo->TimeSeconds());

		// Update the time fields
		std::time_t now = std::time(nullptr);
		std::tm* timedesc = std::localtime(&now);

		LevelInfo->Year() = timedesc->tm_year;
		LevelInfo->Month() = timedesc->tm_mon;
		LevelInfo->Day() = timedesc->tm_mday;
		LevelInfo->DayOfWeek() = timedesc->tm_wday;
		LevelInfo->Hour() = timedesc->tm_hour;
		LevelInfo->Minute() = timedesc->tm_min;
		LevelInfo->Second() = timedesc->tm_sec;
		LevelInfo->Millisecond() = 0; // No timedesc equivalent for LevelInfo->Millisecond()

		// To do: set these to true if the frame rate is too low
		if (LaunchInfo.ue1Version >= 436)
		{
			LevelInfo->bDropDetail() = false;
			LevelInfo->bAggressiveLOD() = false;
		}

		UpdateInput(realTimeElapsed);

		SetPause(!LevelInfo->Pauser().empty());

		// Do NOT pause this Tick event otherwise some messages will stay on screen forever.
		CallEvent(console, EventName::Tick, { ExpressionValue::FloatValue(levelElapsed) });

		if (LaunchInfo.IsHarryPotter2())
			OpenHarryPotter2FrontEnd();

		if (EntryLevel && EntryLevel != Level)
			EntryLevel->Tick(entryLevelElapsed, m_GamePaused);
		Level->Tick(levelElapsed, m_GamePaused);

		if (dxRootWindow)
			dxRootWindow->Tick(levelElapsed); // Should this maybe be realTimeElapsed?

		// To do: improve CallEvent so parameter passing isn't this painful
		UFunction* funcPlayerCalcView = viewport->Actor() ? FindEventFunction(viewport->Actor(), "PlayerCalcView") : nullptr;
		if (funcPlayerCalcView)
		{
			vecprop->Struct = UObject::Cast<UStructProperty>(funcPlayerCalcView->Properties[1])->Struct;
			rotprop->Struct = UObject::Cast<UStructProperty>(funcPlayerCalcView->Properties[2])->Struct;
			CameraActor = viewport->Actor();
			CameraLocation = viewport->Actor()->Location();
			CameraRotation = viewport->Actor()->Rotation();
			CameraFovAngle = viewport->Actor()->FovAngle();
			CallEvent(viewport->Actor(), EventName::PlayerCalcView, {
				ExpressionValue::Variable(&CameraActor, objprop),
				ExpressionValue::Variable(&CameraLocation, vecprop),
				ExpressionValue::Variable(&CameraRotation, rotprop)
				});
		}

		UpdateAudio();

	if (window)
	{
		UpdateViewportRect();
		render->DrawGame(levelElapsed);
	}

		if (!PendingScreenshot.empty())
		{
			SaveScreenshot(PendingScreenshot);
			PendingScreenshot.clear();
		}

		// Save the game if there is a request for it
		if (SaveGameInfo.SaveGameSlot != DONT_SAVE_GAME)
		{
			SaveGameToSlot(SaveGameInfo.SaveGameSlot, SaveGameInfo.SaveGameDescription);

			SaveGameInfo.SaveGameSlot = DONT_SAVE_GAME;
			SaveGameInfo.SaveGameDescription.clear();
		}

		// HP2 scripts queue saves (PlayerPawn.SaveGame sets bQueuedToSaveGame) for the end of the level tick
		if (LaunchInfo.IsHarryPotter2())
			SaveHarryPotter2GameIfQueued();

		// Check if there is a new map to load
		if (!LevelInfo->NextURL().empty())
		{
			LevelInfo->NextSwitchCountdown() -= levelElapsed;
			if (LevelInfo->NextSwitchCountdown() <= 0.0f)
			{
				// LoginPlayer only transfers travel actors when ClientTravelInfo.TravelType is
				// TRAVEL_Relative, and TravelType is otherwise assigned only in ClientTravel. These
				// NextURL routes never go through ClientTravel, so without setting it here they
				// inherit whatever the last ClientTravel left behind (or TRAVEL_Absolute, the
				// default) - which silently discarded the inventory the bNextItems branch exists
				// specifically to carry. State the intent explicitly on each branch instead of
				// depending on leftover state.
				if (UnrealURL(LevelInfo->NextURL()).HasOption("restart"))
				{
					// Passes the level's own TravelInfo back in, so it means to preserve it.
					ClientTravelInfo.TravelType = ETravelType::TRAVEL_Relative;
					LoadMap(LevelInfo->URL, Level->TravelInfo);
					LoginPlayer();
				}
				else if (LevelInfo->bNextItems())
				{
					ClientTravelInfo.TravelType = ETravelType::TRAVEL_Relative;
					LoadMap(UnrealURL(LevelInfo->URL, LevelInfo->NextURL()), CreateTravelInfo(true));
					LoginPlayer();
				}
				else
				{
					// Deliberately carries nothing - it passes no travel info at all.
					ClientTravelInfo.TravelType = ETravelType::TRAVEL_Absolute;
					LoadMap(UnrealURL(LevelInfo->URL, LevelInfo->NextURL()), {});
					LoginPlayer();
				}
			}
		}

		if (ClientTravelInfo.URL.HasOption("restart"))
		{
			LoadMap(LevelInfo->URL, Level->TravelInfo);
			LoginPlayer();
		}

		if (ClientTravelInfo.URL.HasOption("load"))
		{
			UnrealURL url(ClientTravelInfo.URL);
			LoadFromSaveFile(url);
			PossessSavedPlayer();
			if (LaunchInfo.IsHarryPotter2())
			{
				RestoreHarryPotter2Music();
				RepairHarryPotter2SpellBook();
				RepairHarryPotter2AttachBases();
			}
		}

		if (!ClientTravelInfo.URL.Map.empty())
		{
			// To do: need to do something about that travel type and transfering of items

			UnrealURL url(ClientTravelInfo.URL);
			LogMessage("Client travel to " + url.ToString());
			LoadMap(url, CreateTravelInfo(ClientTravelInfo.TransferItems));
			LoginPlayer();
		}

		if (ClientTravelInfo.TravelToEntryLevel)
		{
			ClientTravelInfo.TravelToEntryLevel = false;
			if (EntryLevel && Level != EntryLevel)
			{
				LogMessage("Client travel to entry");
				UnloadMap();
				LevelPackage = EntryLevelPackage;
				Level = EntryLevel;
				LevelInfo = EntryLevelInfo;
				GameInfo = EntryGameInfo;
				LoginPlayer();
			}
		}

	FrameCount++;
	if (LaunchInfo.frameLimit > 0 && FrameCount >= LaunchInfo.frameLimit)
	{
		LogMessage("Frame limit reached after " + std::to_string(FrameCount) + " frames");
		quit = true;
	}
}

void Engine::Shutdown()
{
	LogMessage("Shutting down...");
	if (window)
	window->UnlockCursor();

	// Headless runs are for testing and must not change the game's ini files
	if (LaunchInfo.headless)
		return;

	LogMessage("Saving configurations...");
	if (packages->MissingSESystemIni())
	{
		// Add the missing Subsystem entries
		client->SaveConfig();
		audiodev->SaveConfig();
		renderdev->SaveConfig();
	}
	packages->SetIniValue("System", "Engine.SurrealWindowSystem", "WindowSystem", windowingSystemName);
	packages->SaveAllIniFiles();

	LogMessage("Closing window...");
	CloseWindow();
}

void Engine::PlayAVI(const Array<std::string>& args)
{
	if (args.size() < 3)
		return;

	// What did KHG request?
	std::string buildup, breakdown, video;
	if (args.size() > 4 && args[2] == "C")
	{
		buildup = args[1];
		video = args[3];
		breakdown = "breakdn.avi";
	}
	else if (args.size() > 3 && args[2] == "Y")
	{
		buildup = "buildup.avi";
		video = args[1];
		breakdown = "breakdn.avi";
	}
	else
	{
		video = args[1];
	}

	playingAvi = true;
	skipAvi = false;

	try
	{
		// Load the videos

		std::unique_ptr<VideoPlayer> buildupPlayer, videoPlayer, breakdownPlayer;
		if (!buildup.empty())
			buildupPlayer = VideoPlayer::Create(packages->GetVideoFilename(buildup));
		if (!video.empty())
			videoPlayer = VideoPlayer::Create(packages->GetVideoFilename(video));
		if (!breakdown.empty())
			breakdownPlayer = VideoPlayer::Create(packages->GetVideoFilename(breakdown));

		CalcTimeElapsed(); // Reset so load time doesn't affect playback

		UnrealMipmap* background = nullptr;
		if (buildupPlayer)
		{
			background = PlayVideo(buildupPlayer.get(), nullptr);
			if (!background)
			{
				CalcTimeElapsed();
				return;
			}

			// Cut a hole in the background image
			uint32_t* pixels = (uint32_t*)background->Data.data();
			int w = background->Width;
			int h = background->Height;

			ivec2 v0 = { 232, 125 };
			ivec2 v1 = { 161, 246 };
			ivec2 v2 = { 406, 125 };
			ivec2 v3 = { 475, 246 };
			ivec2 v4 = { 258, 125 };
			ivec2 v5 = { 270, 144 };
			ivec2 v6 = { 380, 125 };
			ivec2 v7 = { 368, 144 };
			ivec2 v8 = { 210, 327 };
			ivec2 v9 = { 427, 327 };

			for (int y = 126; y < 144; y++)
			{
				int x0 = (int)(v0.x + 0.5f + (y - v0.y + 0.5f) * (v1.x - v0.x) / (v1.y - v0.y));
				int x1 = (int)(v4.x + 0.5f + (y - v4.y + 0.5f) * (v5.x - v4.x) / (v5.y - v4.y));
				int x2 = (int)(v6.x + 0.5f + (y - v6.y + 0.5f) * (v7.x - v6.x) / (v7.y - v6.y));
				int x3 = (int)(v2.x + 0.5f + (y - v2.y + 0.5f) * (v3.x - v2.x) / (v3.y - v2.y));

				pixels[x0 + y * w] = 0x80000000;
				pixels[x1 - 1 + y * w] = 0x80000000;
				for (int x = x0 + 1; x < x1 - 1; x++)
					pixels[x + y * w] = 0;

				pixels[x2 + y * w] = 0x80000000;
				pixels[x3 - 1 + y * w] = 0x80000000;
				for (int x = x2 + 1; x < x3 - 1; x++)
					pixels[x + y * w] = 0;
			}

			for (int y = 144; y < 246; y++)
			{
				int x0 = (int)(v0.x + 0.5f + (y - v0.y + 0.5f) * (v1.x - v0.x) / (v1.y - v0.y));
				int x1 = (int)(v2.x + 0.5f + (y - v2.y + 0.5f) * (v3.x - v2.x) / (v3.y - v2.y));
				pixels[x0 + y * w] = 0x80000000;
				pixels[x1 - 1 + y * w] = 0x80000000;
				for (int x = x0 + 1; x < x1 - 1; x++)
					pixels[x + y * w] = 0;
			}

			for (int y = 246; y < 325; y++)
			{
				int x0 = (int)(v1.x + 0.5f + (y - v1.y + 0.5f) * (v8.x - v1.x) / (v8.y - v1.y));
				int x1 = (int)(v3.x + 0.5f + (y - v3.y + 0.5f) * (v9.x - v3.x) / (v9.y - v3.y));
				pixels[x0 + y * w] = 0x80000000;
				pixels[x1 - 1 + y * w] = 0x80000000;
				for (int x = x0 + 1; x < x1 - 1; x++)
					pixels[x + y * w] = 0;
			}
		}

		if (videoPlayer)
		{
			if (!PlayVideo(videoPlayer.get(), background))
			{
				playingAvi = false;
				CalcTimeElapsed();
				return;
			}
		}

		if (breakdownPlayer)
		{
			PlayVideo(breakdownPlayer.get(), nullptr);
		}
	}
	catch (const std::exception& e)
	{
		LogMessage("Error playing " + video + ": " + e.what());
	}

	playingAvi = false;
	CalcTimeElapsed(); // Reset so game isn't affected
}

UnrealMipmap* Engine::PlayVideo(VideoPlayer* video, UnrealMipmap* background)
{
	UnrealMipmap* frame = nullptr;

	TextureInfo texinfo[2];
	texinfo[0].CacheID = 0xffffffff'ffffffffULL;
	texinfo[0].Format = TextureFormat::BGRA8;
	texinfo[0].NumMips = 1;

	if (background)
	{
		texinfo[1].CacheID = 0xffffffff'fffffffeULL;
		texinfo[1].Format = TextureFormat::BGRA8;
		texinfo[1].NumMips = 1;
		texinfo[1].Mips = background;
		texinfo[1].USize = background->Width;
		texinfo[1].VSize = background->Height;
		texinfo[1].bRealtimeChanged = true;
	}

	audiodev->SetViewport(nullptr);
	audiodev->GetDevice()->PlayMusic(video->GetAudio());

	float timestamp = 0.0f;
	int curframe = -1;
	while (!quit && !skipAvi)
	{
		timestamp += CalcTimeElapsed();

		bool done = false;
		while (curframe < video->GetFrameIndexForTime(timestamp))
		{
			while (true)
			{
				UnrealMipmap* nextframe = video->NextVideoFrame();
				if (nextframe)
				{
					frame = nextframe;
					curframe++;
					texinfo[0].bRealtimeChanged = true;
					break;
				}
				if (!video->Decode())
				{
					done = true;
					break;
				}
			}
			if (done)
				break;
		}
		if (done)
			break;

		audiodev->GetDevice()->Update();
		GameWindow::ProcessEvents();

		if (frame)
		{
			texinfo[0].Mips = frame;
			texinfo[0].USize = frame->Width;
			texinfo[0].VSize = frame->Height;

			UpdateViewportRect();
			render->DrawVideoFrame(&texinfo[0], background ? &texinfo[1] : nullptr);
		}
	}

	audiodev->GetDevice()->PlayMusic(nullptr);

	if (quit || skipAvi)
		return nullptr;

	return frame;
}

UConversationList* Engine::GetDeusExMission()
{
	if (!dxConMissionList || !DeusExLevelInfo)
		return nullptr;

	int missionNumber = DeusExLevelInfo->MissionNumber();
	for (UConItem* item = dxConMissionList->missions(); item; item = item->Next())
	{
		auto mission = UObject::Cast<UConversationList>(item->ConObject());
		if (mission->missionNumber() == missionNumber)
		{
			return mission;
		}
	}
	return nullptr;
}

void Engine::UpdateViewportRect()
{
	int width = window->GetPixelWidth();
	int height = window->GetPixelHeight();

	if (LaunchInfo.IsHarryPotter2())
	{
		// HP2 and its UI scripts assume a 4:3 screen (they lay the menus out for 640x480).
		// Show it pillarboxed (or letterboxed) at the largest 4:3 size that fits.
		int width43 = height * 4 / 3;
		if (width43 <= width)
			viewport->SetViewportRect((width - width43) / 2, 0, width43, height);
		else
			viewport->SetViewportRect(0, (height - width * 3 / 4) / 2, width, width * 3 / 4);
		return;
	}

	viewport->SetViewportRect(0, 0, width, height);
}

void Engine::UpdateAudio()
{
	mat4 translate = mat4::translate(vec3(0.0f) - CameraLocation);
	mat4 listener = Coords::ViewToAudioDev().ToMatrix() * Coords::Rotation(CameraRotation).ToMatrix() * translate;

	audiodev->SetViewport(viewport);
	audiodev->Update(listener);
}

void Engine::SaveScreenshot(const std::string& filename)
{
	int width = window->GetNativePixelWidth();
	int height = window->GetNativePixelHeight();
	if (width <= 0 || height <= 0)
		return;

	Array<TextureColor> pixels;
	pixels.resize((size_t)width * height);
	window->GetRenderDevice()->ReadPixels(pixels.data());

	// 32-bit top-down BMP. ReadPixels returns the device's native byte order, which is BGRA for Vulkan and matches BMP.
	uint32_t imageSize = (uint32_t)(pixels.size() * sizeof(TextureColor));
	uint8_t header[54] = { 'B', 'M' };
	auto put32 = [&](int offset, uint32_t value) { memcpy(header + offset, &value, 4); };
	auto put16 = [&](int offset, uint16_t value) { memcpy(header + offset, &value, 2); };
	put32(2, 54 + imageSize);
	put32(10, 54);
	put32(14, 40);
	put32(18, (uint32_t)width);
	put32(22, (uint32_t)-height);
	put16(26, 1);
	put16(28, 32);
	put32(34, imageSize);

	Array<uint8_t> file;
	file.resize(54 + (size_t)imageSize);
	memcpy(file.data(), header, 54);
	memcpy(file.data() + 54, pixels.data(), imageSize);
	File::write_all_bytes(filename, file.data(), file.size());
	LogMessage("Saved screenshot " + filename + " (" + std::to_string(width) + "x" + std::to_string(height) + ")");
}

void Engine::SaveThumbnail(const std::string& filename, int thumbWidth, int thumbHeight)
{
	int width = window->GetNativePixelWidth();
	int height = window->GetNativePixelHeight();
	if (width <= 0 || height <= 0 || thumbWidth <= 0 || thumbHeight <= 0)
		return;

	Array<TextureColor> pixels;
	pixels.resize((size_t)width * height);
	window->GetRenderDevice()->ReadPixels(pixels.data());

	// Only the part of the screen the game is shown in (HP2 is pillarboxed to 4:3)
	int srcX = 0, srcY = 0, srcWidth = width, srcHeight = height;
	if (LaunchInfo.IsHarryPotter2())
	{
		if (height * 4 / 3 <= width)
		{
			srcWidth = height * 4 / 3;
			srcX = (width - srcWidth) / 2;
		}
		else
		{
			srcHeight = width * 3 / 4;
			srcY = (height - srcHeight) / 2;
		}
	}

	// Box filter down to the thumbnail size, written as a 24-bit bottom-up BMP
	int rowSize = (thumbWidth * 3 + 3) & ~3;
	Array<uint8_t> file;
	file.resize(54 + (size_t)rowSize * thumbHeight);
	uint8_t* header = file.data();
	auto put32 = [&](int offset, uint32_t value) { memcpy(header + offset, &value, 4); };
	auto put16 = [&](int offset, uint16_t value) { memcpy(header + offset, &value, 2); };
	header[0] = 'B';
	header[1] = 'M';
	put32(2, (uint32_t)file.size());
	put32(10, 54);
	put32(14, 40);
	put32(18, (uint32_t)thumbWidth);
	put32(22, (uint32_t)thumbHeight);
	put16(26, 1);
	put16(28, 24);
	put32(34, (uint32_t)rowSize * thumbHeight);

	for (int ty = 0; ty < thumbHeight; ty++)
	{
		int y0 = srcY + ty * srcHeight / thumbHeight;
		int y1 = std::max(srcY + (ty + 1) * srcHeight / thumbHeight, y0 + 1);
		uint8_t* row = file.data() + 54 + (size_t)rowSize * (thumbHeight - 1 - ty);
		for (int tx = 0; tx < thumbWidth; tx++)
		{
			int x0 = srcX + tx * srcWidth / thumbWidth;
			int x1 = std::max(srcX + (tx + 1) * srcWidth / thumbWidth, x0 + 1);
			uint32_t sum[3] = {};
			uint32_t count = 0;
			for (int y = y0; y < y1 && y < height; y++)
			{
				for (int x = x0; x < x1 && x < width; x++)
				{
					// BGRA, like the screenshot command
					const uint8_t* p = reinterpret_cast<const uint8_t*>(&pixels[(size_t)y * width + x]);
					sum[0] += p[0];
					sum[1] += p[1];
					sum[2] += p[2];
					count++;
				}
			}
			for (int c = 0; c < 3; c++)
				row[tx * 3 + c] = (uint8_t)(count ? sum[c] / count : 0);
		}
	}
	File::write_all_bytes(filename, file.data(), file.size());
}

std::string Engine::GetSaveMapNameKey(int slotNum) const
{
	// Every HP2 slot folder holds a Save0, so tell them apart by the folder
	std::string key = "MapName" + std::to_string(slotNum);
	if (LaunchInfo.IsHarryPotter2())
		key = packages->GetSaveFolderPath().filename().string() + "." + key;
	return key;
}

std::string Engine::GetLevelMapName() const
{
	// After a save is loaded the level's package is the save slot ("Save0"), while LevelInfo->URL names the map it came from
	std::string map = fs::path(LevelInfo->URL.Map).stem().string();
	return !map.empty() ? map : LevelPackage->GetPackageName().ToString();
}

void Engine::RestoreHarryPotter2Music()
{
	// Start the songs that were playing when the game was saved (see SaveHarryPotter2GameIfQueued)
	audiodev->StopAllMusic(0.0f);
	HP2PlayingMusic.clear();

	fs::path filename = packages->GetSaveFolderPath() / "Save0.music.txt";
	if (!fs::exists(filename))
		return;
	for (std::string song : File::read_all_lines(filename.string()))
	{
		if (!song.empty() && song.back() == '\r')
			song.pop_back();
		if (song.empty())
			continue;
		int handle = audiodev->PlayMusicFile(song, 1.0f);
		if (handle != 0)
			HP2PlayingMusic[handle] = song;
		LogMessage("Restored music " + song);
	}
}

void Engine::RepairHarryPotter2AttachBases()
{
	// Saves written while InitBase attached HP2 actors the UE1 way round have the actors whose Tag matched an
	// AttachTag based on the actor carrying it (the SwingBar mover based on its spellTrigger). HP2 never bases an
	// actor on one whose AttachTag names it, so undo those links and attach the AttachTag actors as a map load does.
	std::vector<NameString> repairedTags;
	for (UActor* actor : Level->Actors)
	{
		UActor* base = actor ? actor->ActorBase() : nullptr;
		if (base && !base->AttachTag().IsNone() && base->AttachTag() == actor->Tag())
		{
			actor->SetBase(nullptr, false);
			if (std::find(repairedTags.begin(), repairedTags.end(), actor->Tag()) == repairedTags.end())
				repairedTags.push_back(actor->Tag());
		}
	}
	if (repairedTags.empty())
		return;

	int count = 0;
	for (UActor* actor : Level->Actors)
	{
		if (actor && !actor->ActorBase() && std::find(repairedTags.begin(), repairedTags.end(), actor->AttachTag()) != repairedTags.end())
		{
			actor->InitBase();
			count++;

			// Unbased, it stayed where the map put it while its mover moved on. A mover's map pose is BasePos and BaseRot,
			// so give it the offset and turn (yaw, as TurnBasedActors carries it) the mover has made since.
			UMover* mover = UObject::TryCast<UMover>(actor->ActorBase());
			if (mover && actor->Physics() == PHYS_None)
			{
				Rotator turn = mover->Rotation() - mover->BaseRot();
				vec3 offset = actor->Location() - mover->BasePos();
				if ((turn.Yaw & 0xffff) != 0)
					offset = Coords::YawRotation(turn.YawRadians()) * offset;
				actor->SetLocation(mover->Location() + offset);
				actor->SetRotation(actor->Rotation() + Rotator(0, turn.Yaw, 0));
			}
		}
	}
	LogMessage("Repaired " + std::to_string(count) + " AttachTag bases saved the wrong way round");
}

void Engine::RepairHarryPotter2SpellBook()
{
	// Saves written while a class reference travelled as a blank transient object (see ObjectTravelInfo) load with an
	// empty harry.SpellBook, so nothing can be cast. A real save always holds the three spells harry.PreBeginPlay
	// adds, and each spell lesson's closing cutscene moves the story to the next game state right after
	// SpellLessonTrigger.EndLesson adds the spell, so the book can be rebuilt from the game state.
	UActor* harry = viewport->Actor();
	UProperty* spellBook = harry ? harry->GetMemberProperty("SpellBook") : nullptr;
	if (!spellBook)
		return;
	void* slots = harry->GetProperty(spellBook);
	for (int i = 0; i < spellBook->ArrayDimension; i++)
	{
		if (*static_cast<UObject**>(spellBook->GetElement(slots, i)))
			return;
	}

	// harry.ConvertGameStateToNumber: the last three characters of e.g. "GSTATE090"
	std::string gameState = GetHarryPotter2GameState();
	int stateNumber = gameState.size() >= 3 ? std::atoi(gameState.substr(gameState.size() - 3).c_str()) : 0;

	struct Lesson { const char* spellClass; int learnedBy; };
	static const Lesson spells[] =
	{
		{ "HGame.spellFlipendo", 0 }, { "HGame.spellLumos", 0 }, { "HGame.spellAlohomora", 0 },
		{ "HGame.spellRictusempra", 30 }, // 02080DADARictaEnd: changegamestate gstate030
		{ "HGame.spellSkurge", 60 },      // 05060CharmSkurgEnd: gstate060
		{ "HGame.spellDiffindo", 90 },    // 08060HerbDiffEnd: gstate090
		{ "HGame.spellSpongify", 140 }    // 13060SpongeEnd: gstate140
	};
	for (const Lesson& lesson : spells)
	{
		if (stateNumber < lesson.learnedBy)
			continue;
		if (UClass* cls = packages->FindClass(lesson.spellClass))
			CallEvent(harry, "AddToSpellBook", { ExpressionValue::ObjectValue(cls) });
	}
	LogMessage("The save had an empty spell book; restored the spells learned by " + gameState);
}

void Engine::SaveHarryPotter2GameIfQueued()
{
	UPlayerPawn* player = viewport ? viewport->Actor() : nullptr;
	if (!player || !Level || !player->HasProperty("bQueuedToSaveGame") || player->GetPropertyAsString("bQueuedToSaveGame") != "True")
		return;

	// Like the original UGameEngine::SaveGame: PreSaveGame on all actors, save the level as Save0.usa in the slot
	// folder plus a Save0.bmp thumbnail for the front end's load page, then PostSaveGame (harry turns the loading
	// screen off in it).
	player->SetPropertyFromString("bQueuedToSaveGame", "False");

	Array<UActor*> actors = Level->Actors;
	for (UActor* actor : actors)
	{
		if (actor && !actor->bDeleteMe())
			CallEvent(actor, "PreSaveGame");
	}

	// A save that fails (say the file is held open by something else) loses that save, not the game: the actors still
	// get PostSaveGame, which takes the loading screen away
	try
	{
		SaveGameToSlot(0, "");
		if (window)
			SaveThumbnail((packages->GetSaveFolderPath() / "Save0.bmp").string(), 160, 120);

		// Music isn't part of the level: the triggers that started it have already fired. Keep a list next to the save.
		std::string music;
		for (const auto& it : HP2PlayingMusic)
			music += it.second + "\n";
		File::write_all_text((packages->GetSaveFolderPath() / "Save0.music.txt").string(), music);
		LogMessage("Saved game to " + (packages->GetSaveFolderPath() / ("Save0." + packages->GetSaveExtension())).string() + " (map " + GetLevelMapName() + ")");
	}
	catch (const std::exception& e)
	{
		LogMessage("Could not save the game: " + std::string(e.what()));
	}

	actors = Level->Actors;
	for (UActor* actor : actors)
	{
		if (actor && !actor->bDeleteMe())
			CallEvent(actor, "PostSaveGame");
	}
}

UObject* Engine::GetHarryPotter2MenuBook()
{
	void* bookProp = console ? console->GetProperty("menuBook") : nullptr;
	return bookProp ? *static_cast<UObject**>(bookProp) : nullptr;
}

void Engine::OpenHarryPotter2FrontEnd()
{
	// FEBook's main page is the developers' level select. The retail game showed its native front end instead
	// (see HP2FrontEnd) and never opened this on boot, so only do it when started with --url=startup.
	// Scripts open it themselves when travelling to the startup map (harry.LoadLevel).
	std::string url = LaunchInfo.url;
	std::transform(url.begin(), url.end(), url.begin(), [](char c) { return (char)std::tolower((unsigned char)c); });
	if (m_HP2FrontEndOpened || (url != "startup" && url != "startup.unr"))
		return;

	UObject* book = GetHarryPotter2MenuBook();
	if (!book)
		return;

	m_HP2FrontEndOpened = true;
	book->SetPropertyFromString("bGamePlaying", "False");
	CallEvent(book, "OpenBook", { ExpressionValue::StringValue("Main") });
	CallEvent(console, "LaunchUWindow");
	// The map finished loading before the book existed
	CallEvent(book, "OnLevelLoadDone");
}

void Engine::RunHarryPotter2FrontEnd()
{
	float elapsed = CalcTimeElapsed();
	window->UnlockCursor();
	GameWindow::ProcessEvents();
	audiodev->GetDevice()->Update();
	if (tickDebugger)
		tickDebugger();
	hp2FrontEnd->Tick(elapsed);

	UpdateViewportRect();
	int width = viewport->ViewportWidth();
	int height = viewport->ViewportHeight();
	render->Draw2DFrame([&]() { hp2FrontEnd->Draw(render.get(), width, height); });

	if (!PendingScreenshot.empty())
	{
		SaveScreenshot(PendingScreenshot);
		PendingScreenshot.clear();
	}

	if (hp2FrontEnd->GetAction() != HP2FrontEnd::Action::None)
		StartHarryPotter2Game();
}

void Engine::StartHarryPotter2Game()
{
	std::unique_ptr<HP2FrontEnd> frontEnd = std::move(hp2FrontEnd);
	if (frontEnd->GetAction() == HP2FrontEnd::Action::Quit)
	{
		quit = true;
		return;
	}

	audiodev->SoundVolume = (uint8_t)(frontEnd->NoSound ? 0 : frontEnd->SoundVolume);
	audiodev->MusicVolume = (uint8_t)(frontEnd->NoSound ? 0 : frontEnd->MusicVolume);
	client->StartupFullscreen = !frontEnd->RunInWindow;

	// Like the original's SAVESLOT=<n>: the slot is the folder Save\Slot<n>, and the save in it is always Save0.usa
	packages->SetSaveFolderPath(packages->GetRootFolderPath() / "Save" / ("Slot" + std::to_string(frontEnd->GetSlot())));
	if (frontEnd->GetAction() == HP2FrontEnd::Action::NewGame)
		HP2PersistentActors::Clear();

	// Show the loading artwork while the first map loads
	int width = viewport->ViewportWidth();
	int height = viewport->ViewportHeight();
	render->Draw2DFrame([&]() { frontEnd->DrawLoadingScreen(render.get(), width, height); });

	window->LockCursor();
	if (!LaunchInfo.noEntryMap)
		LoadEntryMap();
	if (frontEnd->GetAction() == HP2FrontEnd::Action::NewGame)
		LoadMap(GetDefaultURL("PrivetDr.unr"));
	else
		LoadMap(GetDefaultURL(packages->GetIniValue("system", "URL", "LocalMap")));
	LoginPlayer();

	// The original started the engine with -LOADGAME=0 (Save0.usa in the slot folder)
	if (frontEnd->GetAction() == HP2FrontEnd::Action::LoadGame)
		ClientTravel("?load=0", ETravelType::TRAVEL_Absolute, false);
}

std::string Engine::GetHarryPotter2GameState()
{
	// The player's harry once logged in, otherwise the harry placed in the level
	if (viewport->Actor() && viewport->Actor()->HasProperty("CurrentGameState"))
		return *static_cast<std::string*>(viewport->Actor()->GetProperty("CurrentGameState"));
	for (UActor* actor : Level->Actors)
	{
		if (actor && actor->HasProperty("CurrentGameState"))
			return *static_cast<std::string*>(actor->GetProperty("CurrentGameState"));
	}
	return {};
}

bool Engine::ScreenActorsByGameState(const std::string& gameState)
{
	// HP2's native ULevelBase::ScreenActorsByGameState set Actor.bInCurrentGameState: an actor whose Group lists game
	// states (GSTATEnnn tokens, e.g. "None,GSTATE000") only exists in those, and ExcludeGameStates removes it from the
	// states it lists. This is how a level's cutscenes and characters are picked for the current point in the story.
	// With no state (PlayerPawn's CurrentGameState is "None", as on a hub loaded by URL; New Game gets gstate000 from
	// PrivetDr's placed harry) it leaves every actor as the map saved it and doesn't send OnResolveGameState.
	// Returns whether it screened.
	auto upper = [](std::string text) { for (char& c : text) c = (char)std::toupper((unsigned char)c); return text; };
	std::string current = upper(gameState);
	if (current.empty() || current == "NONE")
		return false;

	for (UActor* actor : Level->Actors)
	{
		if (!actor || !actor->HasProperty("bInCurrentGameState"))
			continue;

		std::string group = upper(static_cast<NameString*>(actor->GetProperty("Group"))->ToString());
		bool listsStates = false, listed = false;
		size_t start = 0;
		while (start <= group.size())
		{
			size_t end = std::min(group.find(',', start), group.size());
			std::string token = group.substr(start, end - start);
			if (token.rfind("GSTATE", 0) == 0)
			{
				listsStates = true;
				listed = listed || token == current;
			}
			start = end + 1;
		}

		// An actor that lists no states keeps its saved flag unless ExcludeGameStates names the current one
		if (upper(*static_cast<std::string*>(actor->GetProperty("ExcludeGameStates"))).find(current) != std::string::npos)
			actor->SetPropertyFromString("bInCurrentGameState", "False");
		else if (listsStates)
			actor->SetPropertyFromString("bInCurrentGameState", listed ? "True" : "False");
	}
	return true;
}

void Engine::HarryPotter2LevelLoadDone()
{
	// The original HP2 engine called FEBook.OnLevelLoadDone after loading a map (no script calls it).
	// It re-shows the main menu page when the book is open on it, e.g. after returning to the startup map.
	if (UObject* book = GetHarryPotter2MenuBook())
		CallEvent(book, "OnLevelLoadDone");
}

void Engine::ClientTravel(const std::string& newURL, ETravelType travelType, bool transferItems)
{
	UnrealURL url(newURL);

	if (url.HasOption("entry"))
	{
		// Intro map travels to ?entry when escape is pressed.
		// It wants EntryLevel to be active.
		ClientTravelInfo.TravelToEntryLevel = true;
		return;
	}

	// If the URL doesn't contain the player info, add them here.
	// As they have to persist somehow
	for (std::string optionKey : { "Name", "Class", "team", "skin", "Face", "Voice", "OverrideClass" })
	{
		if (engine->LaunchInfo.ue1Version > 219)
		{
			if (url.HasOption(optionKey))
				engine->packages->SetIniValue("User", "DefaultPlayer", optionKey, url.GetOption(optionKey));
			else
				url.AddOrReplaceOption(optionKey + "=" + packages->GetIniValue("user", "DefaultPlayer", optionKey));
		}
		else
		{
			if (url.HasOption(optionKey))
				engine->packages->SetIniValue("System", "URL", optionKey, url.GetOption(optionKey));
			else
				url.AddOrReplaceOption(optionKey + "=" + packages->GetIniValue("System", "URL", optionKey));
		}
	}

	if (travelType == ETravelType::TRAVEL_Absolute)
		ClientTravelInfo.URL = url;
	else if (travelType == ETravelType::TRAVEL_Partial)
	{
		auto name = ClientTravelInfo.URL.GetOption("name");
		ClientTravelInfo.URL = url;
		ClientTravelInfo.URL.AddOrReplaceOption("name=" + name);
	}
	else if (travelType == ETravelType::TRAVEL_Relative)
	{
		ClientTravelInfo.URL = UnrealURL(ClientTravelInfo.URL, url);
		// Add difficulty if it isn't there
		if (ClientTravelInfo.URL.GetOption("Difficulty").empty())
		{
			ClientTravelInfo.URL.AddOrReplaceOption("Difficulty=" + std::to_string(GameInfo->Difficulty()));
		}
	}

	ClientTravelInfo.TravelType = travelType;
	ClientTravelInfo.TransferItems = transferItems;
}

UnrealURL Engine::GetDefaultURL(const std::string& map)
{
	UnrealURL url;
	std::string teleporterTag = "";
	std::string finalMapName = map;

	size_t tagPos = map.find('#');

	if (tagPos != std::string::npos)
	{
		teleporterTag = map.substr(tagPos + 1);
		finalMapName = map.substr(0, tagPos);
	}
	if (map.find("." + packages->GetMapExtension()) == std::string::npos)
		url.Map = finalMapName + "." + packages->GetMapExtension();
	else
		url.Map = finalMapName;

	if (!teleporterTag.empty())
		url.Portal = teleporterTag;
	for (std::string optionKey : { "Name", "Class", "team", "skin", "Face", "Voice", "OverrideClass" })
	{
		url.Options.push_back(optionKey + "=" + packages->GetIniValue("user", "DefaultPlayer", optionKey));
	}
	return url;
}

void Engine::LoadEntryMap()
{
	// The entry map is the map you see in the game when no other map is playing. For example when disconnected from a server. It is always loaded and running.
	const auto entryMapName = packages->GetIniValue("System", "URL", "EntryMap", "Entry");
	LoadMap(GetDefaultURL(entryMapName));
	EntryLevelPackage = LevelPackage;
	EntryLevel = Level;
	EntryLevelInfo = LevelInfo;
	EntryGameInfo = GameInfo;
	LevelPackage = nullptr;
	Level = nullptr;
	LevelInfo = nullptr;
	GameInfo = nullptr;
	viewport->Actor() = nullptr;
}

void Engine::UnloadMap()
{
	if (LevelPackage && LevelPackage != EntryLevelPackage)
		packages->UnloadPackage(LevelPackage);

	LevelPackage = nullptr;
	Level = nullptr;
	LevelInfo = nullptr;
	GameInfo = nullptr;
	DeusExLevelInfo = nullptr;
	dxRootWindow = nullptr;
	viewport->Actor() = nullptr;

	// GC::Collect();
}

void Engine::LoadMap(const UnrealURL& url, const std::map<std::string, std::string>& travelInfo)
{
	ClientTravelInfo.URL.Clear();

	if (Level)
		CallEvent(console, EventName::NotifyLevelChange);

	audiodev->StopSounds();
	UnloadMap();

	// Load map objects

	LevelPackage = packages->LoadMap(url.Map);

	GetLevelInfoObject();

	// HP2's original engine put the map's name here. harry.PreClientTravel stores it as PreviousLevelName, which
	// picks the SmartStart (entry point and level-entry save) in the next map.
	if (LaunchInfo.IsHarryPotter2())
		LevelInfo->LevelEnterText() = LevelPackage->GetPackageName().ToString();

	LevelInfo->ComputerName() = "MyComputer";
	LevelInfo->HubStackLevel() = 0; // To do: handle level hubs
	LevelInfo->EngineVersion() = LaunchInfo.gameVersionString + " SE";
	if (LaunchInfo.ue1Version > 219)
		LevelInfo->MinNetVersion() = LaunchInfo.gameVersionString + " SE";
	LevelInfo->bHighDetailMode() = true;
	LevelInfo->NetMode() = 0; // NM_StandAlone
	LevelInfo->DefaultTexture() = engine->DefaultTexture;

	LevelInfo->URL = url;

	GetLevelObject();

	Level->TravelInfo = travelInfo; // Initially used travel info for level restart

	// Remove the actors meant for the editor (to do: should we do this at the package manager level?)
	for (UActor*& actor : Level->Actors)
	{
		if (actor && AllFlags(actor->Flags, ObjectFlags::NotForServer))
		{
			actor->bDeleteMe() = true;
			actor = nullptr;
		}
	}

	LinkActorsToLevel();

	// Find the game info class
	UClass* gameInfoClass = packages->FindClass(LevelInfo->URL.GetOption("game"));
	if (!gameInfoClass)
		gameInfoClass = LevelInfo->DefaultGameType();
	if (!gameInfoClass)
		gameInfoClass = packages->FindClass(packages->GetIniValue("system", "Engine.Engine", "DefaultGame"));
	if (!gameInfoClass)
		gameInfoClass = packages->FindClass("Botpack.DeathMatchPlus");
	if (!gameInfoClass)
		Exception::Throw("Could not find any gameinfo class!");

	// Spawn GameInfo actor
	GameInfo = UObject::Cast<UGameInfo>(LevelPackage->NewObject("gameinfo", gameInfoClass, ObjectFlags::NoFlags));
	GameInfo->XLevel() = Level;
	GameInfo->Level() = LevelInfo;
	Level->Collision.AddToCollision(GameInfo);
	GameInfo->Tag() = gameInfoClass->Name;
	GameInfo->bTicked() = false;
	GameInfo->InitActorZone();
	GameInfo->Index = (int)Level->Actors.size();
	Level->Actors.push_back(GameInfo);

	LevelInfo->Game() = GameInfo;

	if (!LevelInfo->bBegunPlay())
	{
		LevelInfo->TimeSeconds() = 0.0f;
		LevelInfo->bBegunPlay() = true;

		std::string options = url.GetOptions();

		auto stringProp = GC::Alloc<UStringProperty>("", nullptr, ObjectFlags::NoFlags);
		std::string error;

		// Only call PreBegin/Begin/PostBegin/SetInitialState for loaded objects. Spawned objects are added at the end of the Actors array.
		size_t loadActorCount = Level->Actors.size();

		LevelInfo->bStartup() = true;
		CallEvent(GameInfo, EventName::InitGame, { ExpressionValue::StringValue(options), ExpressionValue::Variable(&error, stringProp) });
		if (!error.empty())
			Exception::Throw("InitGame failed: " + error);

		// Note: the events may spawn actors. We can't use iterators here.
		if (LaunchInfo.IsHarryPotter2())
		{
			HP2PersistentActors::Load(Level, GetLevelMapName());
			ScreenActorsByGameState(GetHarryPotter2GameState());
		}

		for (size_t i = 0; i < loadActorCount; i++) { if (Level->Actors[i]) CallEvent(Level->Actors[i], EventName::PreBeginPlay); }
		for (size_t i = 0; i < loadActorCount; i++) { if (Level->Actors[i]) CallEvent(Level->Actors[i], EventName::BeginPlay); }
		// UE1 sets every actor's zone here (SetActorZone with bTest and bForceRefresh). The Region saved in the map can be
		// stale: in HP2's Grounds_hub most pawns were saved in zone 0 and fell out of the world on their first move.
		for (size_t i = 0; i < loadActorCount; i++) { if (Level->Actors[i]) Level->Actors[i]->InitActorRegion(); }
		for (size_t i = 0; i < loadActorCount; i++) { if (Level->Actors[i]) CallEvent(Level->Actors[i], EventName::PostBeginPlay); }
		for (size_t i = 0; i < loadActorCount; i++) { if (Level->Actors[i]) CallEvent(Level->Actors[i], EventName::SetInitialState); }

		if (engine->LaunchInfo.IsDeusEx())
		{
			for (size_t i = 0; i < loadActorCount; i++) { if (Level->Actors[i]) CallEvent(Level->Actors[i], "PostPostBeginPlay"); }
		}

		for (size_t i = 0; i < loadActorCount; i++) { if (Level->Actors[i]) Level->Actors[i]->InitBase(); }
		LevelInfo->bStartup() = false;
	}

	if (LevelInfo->Game())
		CallEvent(LevelInfo->Game(), "DetailChange", {});

	if (LaunchInfo.IsHarryPotter2())
		HarryPotter2LevelLoadDone();
}

void Engine::LoadFromSaveFile(const UnrealURL& url)
{
	ClientTravelInfo.URL.Clear();

	if (Level)
		CallEvent(console, EventName::NotifyLevelChange);

	Package* savefilePackage = nullptr;
	uint32_t slotNum = 0;

	if (url.HasOption("load"))
	{
		slotNum = Convert::to_uint32(url.GetOption("load"));
		savefilePackage = packages->LoadSaveSlot(slotNum);
	}

	if (!savefilePackage)
		return;

	audiodev->StopSounds();
	UnloadMap();

	LevelPackage = savefilePackage;

	GetLevelInfoObject();

	// Same as LoadMap: these are session/engine identity, not save data, and must be
	// re-established on every load regardless of what the package/save file contains.
	LevelInfo->ComputerName() = "MyComputer";
	LevelInfo->HubStackLevel() = 0; // To do: handle level hubs
	LevelInfo->EngineVersion() = LaunchInfo.gameVersionString + " SE";
	if (LaunchInfo.ue1Version > 219)
		LevelInfo->MinNetVersion() = LaunchInfo.gameVersionString + " SE";
	LevelInfo->bHighDetailMode() = true;
	LevelInfo->NetMode() = 0; // NM_StandAlone
	LevelInfo->DefaultTexture() = engine->DefaultTexture;

	// LevelInfo->URL is not serialized, so it is
	// never restored by loading the save package and must be rebuilt
	std::string realMapName = packages->GetIniValue("user", "SaveGame", GetSaveMapNameKey(slotNum));
	// Saves made in a level that was itself loaded from a save recorded the slot's package name ("Save0") in the ini.
	// HP2 levels carry their real map name in LevelEnterText (see LoadMap), which the save keeps.
	if (LaunchInfo.IsHarryPotter2() && !LevelInfo->LevelEnterText().empty())
		realMapName = LevelInfo->LevelEnterText();
	if (realMapName.empty())
		realMapName = LevelPackage->GetPackageName().ToString();
	LevelInfo->URL = UnrealURL(realMapName);
	LogMessage("Loading save " + std::to_string(slotNum) + " of map " + realMapName);

	GetLevelObject();

	LinkActorsToLevel();

	// engine->GameInfo is otherwise only assigned in LoadMap, so without this it keeps
	// pointing at the previous, now-unloaded level's GameInfo. LevelInfo->Game() is a normal
	// script property, so it round-trips through the save correctly; just re-point at it.
	GameInfo = UObject::Cast<UGameInfo>(LevelInfo->Game());
	if (!GameInfo)
		Exception::Throw("Save file has no GameInfo actor for " + LevelPackage->GetPackageName().ToString() + "!");
}

void Engine::PossessSavedPlayer()
{
	// Loading a save must not reuse LoginPlayer, because that always calls GameInfo.Login,
	// which always spawns a brand new pawn. The save package already contains the actual saved
	// pawn - deserialized with its real position, health and inventory - sitting in
	// Level->Actors. Find and possess that one directly instead.
	UPlayerPawn* pawn = nullptr;
	for (UActor* actor : Level->Actors)
	{
		UPlayerPawn* p = UObject::TryCast<UPlayerPawn>(actor);
		if (p && p->bIsPlayer())
		{
			pawn = p;
			break;
		}
	}

	if (!pawn)
		Exception::Throw("Save file has no player pawn for " + LevelPackage->GetPackageName().ToString() + "!");

	if (auto pawnExt = UObject::TryCast<UPlayerPawnExt>(pawn))
	{
		// FlagBase is Transient (not saved), so it needs the same reconstruction LoginPlayer
		// does for a fresh spawn.
		if (!pawnExt->FlagBase())
		{
			auto flagBaseCls = packages->FindClass("Extension.FlagBase");
			pawnExt->FlagBase() = UObject::Cast<UFlagBase>(packages->GetTransientPackage()->NewObject("FlagBase", flagBaseCls, ObjectFlags::Transient));
		}
	}

	viewport->Actor() = pawn;
	viewport->Actor()->Player() = viewport;
	CallEvent(viewport->Actor(), EventName::Possess);

	if (render)
	render->OnMapLoaded();
}

void Engine::SaveGameToSlot(int32_t slotNum, const std::string& saveDescription) const
{
	if (slotNum < -1 || (!packages->IsDeusEx() && slotNum < 0))
		Exception::Throw("Invalid save slot: " + std::to_string(slotNum));

	// First and foremost ensure the Save folder exists
	const auto saveFolderPath = packages->GetSaveFolderPath();
	if (!fs::exists(saveFolderPath))
		fs::create_directories(saveFolderPath); // HP2's slot folders are Save\Slot<n>

	if (packages->IsDeusEx())
	{
		// Saving a game on Deus Ex does the following:
		// - Create a folder using the slotNum (e.g. 1 -> "Save0001")
		// - Save the level package using the name [MapName].dxs
		// - Save the associated DeusExSaveInfo class as SaveInfo.dxs within that same folder,
		// in which saveDescription parameter will be used in DeusExSaveInfo.Description
		auto slotNumStr = std::to_string(slotNum);
		slotNumStr.insert(0, 4 - slotNumStr.length(), '0'); // Pad it with 0s
		auto saveFolder = "Save" + slotNumStr;

		auto saveSlotFolder = saveFolderPath / saveFolder;
		if (!fs::exists(saveSlotFolder) || !fs::is_directory(saveSlotFolder))
			fs::create_directory(saveSlotFolder);

		auto levelName = Level->package->GetPackageName().ToString() + "." + packages->GetSaveExtension();
		auto saveInfoName = "SaveInfo." + packages->GetSaveExtension();
		auto saveFileFullPath = (saveSlotFolder / levelName).string();
		auto saveInfoFullPath = (saveSlotFolder / saveInfoName).string();
		LevelPackage->Save(Level, saveFileFullPath);

		dxSaveInfo->DirectoryIndex() = slotNum;
		dxSaveInfo->Description() = saveDescription;
		dxSaveInfo->MissionLocation() = DeusExLevelInfo ? DeusExLevelInfo->MissionLocation() : "";
		dxSaveInfo->MapName() = Level->package->GetPackageName().ToString();
		dxSaveInfo->UpdateTimeStamp();
		deusExPackage->Save(dxSaveInfo, saveInfoFullPath);
	}
	else
	{
		const std::string saveFileName = "Save" + std::to_string(slotNum) + "." + packages->GetSaveExtension();
		const std::string saveFileFullPath = (saveFolderPath / saveFileName).string();
		LevelPackage->Save(Level, saveFileFullPath);

		// The save package is later reloaded by its slot filename ("SaveN"), not by the original
		// map name, so record the real map name here for LoadFromSaveFile() to recover.
		packages->SetIniValue("user", "SaveGame", GetSaveMapNameKey(slotNum), GetLevelMapName());
	}
}

std::map<std::string, std::string> Engine::CreateTravelInfo(bool transferItems)
{
	auto travelInfo = Level->TravelInfo;
	for (UActor* actor : Level->Actors)
	{
		UPlayerPawn* pawn = UObject::TryCast<UPlayerPawn>(actor);
		if (pawn && pawn->Player())
		{
			std::string playerName = engine->LaunchInfo.ue1Version > 219 ? pawn->PlayerReplicationInfo()->PlayerName() : std::string("Player"); // To do: how to get the travel player name?
			travelInfo[playerName] = ActorTravelInfo::Create(pawn, transferItems);
		}
	}
	return travelInfo;
}

void Engine::LoginPlayer()
{
	UnrealURL url = LevelInfo->URL;
	std::map<std::string, std::string> travelInfo = Level->TravelInfo;

	auto stringProp = GC::Alloc<UStringProperty>("", nullptr, ObjectFlags::NoFlags);
	std::string error, failcode;

	std::string portal = url.GetPortal();
	std::string options = url.GetOptions();

	std::string playerPawnClass = url.GetOption("Class");
	if (playerPawnClass.empty())
		playerPawnClass = packages->GetIniValue("system", "URL", "Class");
	UClass* pawnClass = packages->FindClass(playerPawnClass);

	// Perform PreLogin check (used for early rejection in network games)
	CallEvent(LevelInfo->Game(), EventName::PreLogin, {
		ExpressionValue::StringValue(options),
		ExpressionValue::Variable(&error, stringProp),
		ExpressionValue::Variable(&failcode, stringProp),
		});
	if (!error.empty() || !failcode.empty())
		Exception::Throw("GameInfo prelogin failed: " + error + " (" + failcode + ")");

	// Create viewport pawn
	size_t numActors = Level->Actors.size();
	UPlayerPawn* pawn = UObject::Cast<UPlayerPawn>(CallEvent(LevelInfo->Game(), EventName::Login, {
		ExpressionValue::StringValue(portal),
		ExpressionValue::StringValue(options),
		ExpressionValue::Variable(&error, stringProp),
		ExpressionValue::ObjectValue(pawnClass)
		}).ToObject());
	if (!pawn || !error.empty())
		Exception::Throw("GameInfo login failed: " + error);
	bool actorActuallySpawned = Level->Actors.size() != numActors;

	pawn->LoadProperties();

	if (auto pawnExt = UObject::TryCast<UPlayerPawnExt>(pawn))
	{
		// Unclear if this is how DeusEx spawned this object
		if (!pawnExt->FlagBase())
		{
			auto flagBaseCls = packages->FindClass("Extension.FlagBase");
			pawnExt->FlagBase() = UObject::Cast<UFlagBase>(packages->GetTransientPackage()->NewObject("FlagBase", flagBaseCls, ObjectFlags::Transient));
		}
	}

	// Assign the pawn to the viewport
	viewport->Actor() = pawn;
	viewport->Actor()->Player() = viewport;
	CallEvent(viewport->Actor(), EventName::Possess);

	// Transfer travel actors to the new map

	CallEvent(pawn, EventName::TravelPreAccept);

	Array<UObject*> acceptedObjects;
	// HP2's GameInfo.Login hands back the harry placed in the map instead of spawning one, and its travel properties
	// (CurrentGameState, the story progress) must still arrive
	if ((actorActuallySpawned || LaunchInfo.IsHarryPotter2()) && ClientTravelInfo.TravelType == ETravelType::TRAVEL_Relative)
	{
		std::string playerName = url.GetOption("Name");
		if (playerName.empty())
			playerName = packages->GetIniValue("system", "URL", "Name");

		auto it = travelInfo.find(playerName);
		if (!playerName.empty() && it != travelInfo.end())
		{
			acceptedObjects = ActorTravelInfo::Accept(pawn, it->second);
		}
		else
		{
			if (travelInfo.empty())
				LogMessage("Skipping travel transfer. No travel data");
			else if (playerName.empty())
				LogMessage("Skipping travel transfer. Player name is empty");
			else
				LogMessage("Skipping travel transfer. Player '" + playerName + "' not found in travel info");
		}
	}

	// The pawn is the first accepted object, but it gets its own TravelPreAccept/TravelPostAccept calls
	for (UObject* object : acceptedObjects)
	{
		if (object != pawn)
			CallEvent(object, EventName::TravelPreAccept);
	}

	CallEvent(LevelInfo->Game(), EventName::AcceptInventory, { ExpressionValue::ObjectValue(pawn) });

	for (UObject* object : acceptedObjects)
	{
		if (object != pawn)
			CallEvent(object, EventName::TravelPostAccept);
	}

	CallEvent(pawn, EventName::TravelPostAccept);
	CallEvent(LevelInfo->Game(), EventName::PostLogin, { ExpressionValue::ObjectValue(pawn) });

	if (LaunchInfo.IsHarryPotter2())
	{
		// HP2's game state travels with the player (PlayerPawn.CurrentGameState), so screen again now that it has arrived
		if (ScreenActorsByGameState(GetHarryPotter2GameState()))
		{
			for (UActor* actor : Level->Actors)
			{
				if (actor)
					CallEvent(actor, "OnResolveGameState");
			}
		}
	}

	if (render)
	render->OnMapLoaded();
}

UZoneInfo* Engine::GetZoneActor(int zoneIndex)
{
	if (auto zone = UObject::TryCast<UZoneInfo>(Level->Model->Zones[zoneIndex].ZoneActor))
		return zone;
	else
		return LevelInfo;
}

UObject* Engine::FindObject(NameString name, NameString className)
{
	for (auto actor : Level->Actors)
	{
		if (actor && actor->Name == name && UObject::GetUClassFullName(actor) == className)
			return actor;
	}

	return nullptr;
}

float Engine::CalcTimeElapsed()
{
	using namespace std::chrono;

	// Fixed time steps make headless test runs deterministic
	if (LaunchInfo.headless)
		return 1.0f / 60.0f;

	uint64_t currentTime = duration_cast<microseconds>(steady_clock::now().time_since_epoch()).count();
	if (lastTime == 0)
		lastTime = currentTime;

	uint64_t deltaTime = currentTime - lastTime;
	lastTime = currentTime;
	return clamp(deltaTime / 1'000'000.0f, 0.0f, 1.0f);
}

std::string Engine::ParseClassName(std::string className)
{
	// Workaround for broken unrealscript code referencing windrv.windowsclient directly
	if (className == "windrv.windowsclient")
	{
		className = "ini:Engine.ViewportManager";
	}

	if (className.size() < 4 || className.substr(0, 4) != "ini:")
		return className;

	size_t pos = className.find_last_of('.');
	if (pos == std::string::npos)
		Exception::Throw("Parse error");

	NameString sectionName = className.substr(4, pos - 4);
	NameString keyName = className.substr(pos + 1);

	// Override the ini file for things that are internal in Surreal Engine
	if (sectionName == "Engine.Engine")
	{
		if (keyName == "GameRenderDevice" || keyName == "WindowedRenderDevice")
		{
			return renderdev->Class;
		}
		else if (keyName == "AudioDevice")
		{
			return audiodev->Class;
		}
		else if (keyName == "NetworkDevice")
		{
			return netdev->Class;
		}
		else if (keyName == "ViewportManager")
		{
			return client->Class;
		}
	}

	return packages->GetIniValue("system", sectionName, keyName);
}

std::string Engine::ConsoleCommand(UObject* context, const std::string& commandline, BitfieldBool& found)
{
	found = false;

	Array<std::string> args = GetArgs(commandline);
	if (args.empty())
	{
		return {};
	}

	std::string command = args[0];
	for (char& c : command) c = std::tolower(c);

	found = true;
	if (command == "exit" || command == "quit")
	{
		quit = true;
	}
	else if (command == "timedemo" && args.size() == 2)
	{
		render->ShowTimedemoStats = args[1] == "1";
	}
	else if (command == "stat" && args.size() == 2)
	{
		render->ShowRenderStats = 0;

		if (args[1] == "render")
			render->ShowRenderStats = 1;
	}
	else if (command == "collisiondebug" && args.size() == 2)
	{
		render->ShowCollisionDebug = args[1] == "1";
	}
	else if (command == "dxwindowdebug" && LaunchInfo.IsDeusEx())
	{
		m_DrawDebugDXWindowHierarchy = !m_DrawDebugDXWindowHierarchy;
	}
	else if (command == "showlog")
	{
		//Frame::ShowDebuggerWindow();
	}
	/*else if (command == "playsong")
	{
		auto music = LevelInfo->Song();
		if (music)
			audio->PlayMusic(AudioSource::CreateMod(music->Data, true, 0, LevelInfo->SongSection()));
	}
	else if (command == "stopsong")
	{
		audio->PlayMusic(nullptr);
	}*/
	else if (command == "getres")
	{
		if (LaunchInfo.IsHarryPotter1()) // FEOptionsPage.IsSupportedResolution is so sad :)
			return "1024x768";
		if (!window) // Headless
			return "1024x768";
		return window->GetAvailableResolutions();
	}
	else if (command == "getcolordepths")
	{
		return "32 16";
	}
	else if (command == "getcurrentres")
	{
		if (!window) // Headless
			return "1024x768";
		int width = window->GetPixelWidth();
		int height = window->GetPixelHeight();

		return std::to_string(width) + "x" + std::to_string(height);
	}
	else if (command == "getcurrentcolordepth")
	{
		return "32";
	}
	else if (command == "getping")
	{
		return "0";
	}
	else if (command == "getloss")
	{
		return "0";
	}
	else if (command == "keyname" && args.size() == 2)
	{
		uint8_t index = Convert::to_uint8(args[1]);
		return keynames[index];
	}
	else if (command == "keybinding" && args.size() == 2)
	{
		const std::string& name = args[1];
		return keybindings[name];
	}
	else if ((command == "open" || command == "start") && args.size() == 2)
	{
		const std::string& maparg = args[1];

		UnrealURL url(maparg);

		for (auto& map : packages->GetMaps())
		{
			std::string mapname = fs::path(map).stem().string();

			if (StrTools::equals_ignore_case(mapname, url.Map))
			{
				ClientTravel(url.ToString(), ETravelType::TRAVEL_Absolute, false);
				return {};
			}	
		}

		LogMessage("Couldn't find map " + maparg);
	}
	else if (command == "savepactors" && LaunchInfo.IsHarryPotter2())
	{
		if (Level && LevelPackage)
			HP2PersistentActors::Save(Level, GetLevelMapName());
		return {};
	}
	else if (command == "loadgame" && args.size() <= 2)
	{
		// Load a save the same way the front end does: travel to ?load=<n> in the current save folder
		ClientTravel("?load=" + (args.size() == 2 ? args[1] : std::string("0")), ETravelType::TRAVEL_Absolute, false);
		return {};
	}
	else if (command == "switchlevel" && args.size() == 2)
	{
		// This works like open/start, but keeps the difficulty level
		// As well as the game type
		const std::string& maparg = args[1];

		UnrealURL url(maparg);

		// First check if the provided URL has a difficulty option
		std::string difficulty = url.GetOption("difficulty");

		// If there isn't, try to get it from the current level's options
		if (difficulty.empty())
			difficulty = LevelInfo->URL.GetOption("difficulty");

		// If there still isn't, refer to GameInfo for difficulty
		if (difficulty.empty())
			difficulty = std::to_string(GameInfo->Difficulty());

		if (!difficulty.empty())
			url.AddOrReplaceOption("difficulty=" + difficulty);

		for (auto& map : packages->GetMaps())
		{
			std::string mapname = fs::path(map).stem().string();

			if (StrTools::equals_ignore_case(mapname, url.Map))
			{
				LevelInfo->NextURL() = url.ToString();
				return {};
			}
		}

		LogMessage("Couldn't find map " + maparg);
	}
	else if (command == "savegame" && (args.size() == 2 || args.size() == 3))
	{

		int32_t slotNum;
		// slotNum not being parsable shouldn't cause a crash
		try
		{
			slotNum = Convert::to_int32(args[1]);
		}
		catch (...)
		{
			return {};
		}

		if (LaunchInfo.IsHarryPotter2() && viewport->Actor() && viewport->Actor()->HasProperty("bQueuedToSaveGame"))
		{
			// Same as PlayerPawn.SaveGame(). HP2 saves always go to Save0 in the current slot folder.
			viewport->Actor()->SetPropertyFromString("bQueuedToSaveGame", "True");
			return {};
		}

		SaveGameInfo.SaveGameSlot = slotNum;

		if (args.size() == 3)
			SaveGameInfo.SaveGameDescription = args[2];

		// SaveGameToSlot(slotNum, "");

		//LogMessage("SaveGame command not fully implemented yet!");
		return {};
	}
	else if (command == "get" && args.size() == 3)
	{
		NameString className = ParseClassName(args[1]);
		NameString propertyName = args[2];

		UClass* cls = packages->FindClass(className);
		if (!cls)
		{
			LogMessage("Could not find class '" + className.ToString() + "': " + commandline);
			return {};
		}

		if (className == renderdev->Class)
		{
			return renderdev->GetPropertyAsString(propertyName);
		}
		else if (className == audiodev->Class)
		{
			return audiodev->GetPropertyAsString(propertyName);
		}
		else if (className == netdev->Class)
		{
			return netdev->GetPropertyAsString(propertyName);
		}
		else if (className == client->Class)
		{
			return client->GetPropertyAsString(propertyName);
		}
		else
		{
			try
			{
				return cls->GetPropertyAsString(propertyName);
			}
			catch (const std::exception&)
			{
				LogMessage("Could not get property '" + propertyName.ToString() + "': " + commandline);
				return {};
			}
		}
	}
	else if (command == "set" && args.size() == 4)
	{
		NameString className = ParseClassName(args[1]);
		NameString propertyName = args[2];
		std::string value = args[3];

		// Special input setting handling
		if (className == "input")
		{
			keybindings[propertyName.ToString()] = value;
			packages->SetIniValue("user", "Engine.Input", propertyName, value);
			return {};
		}

		if (LaunchInfo.IsDeusEx() && className == "inputext")
		{
			// DeusEx version of input handling. How does this differ from the other one?
			keybindings[propertyName.ToString()] = value;
			packages->SetIniValue("user", "Engine.Input", propertyName, value);
			return {};
		}

		UClass* cls = packages->FindClass(className);
		if (!cls)
		{
			LogMessage("Could not find class '" + className.ToString() + "': " + commandline);
			return {};
		}

		if (className == renderdev->Class)
		{
			renderdev->SetPropertyFromString(propertyName, value);
		}
		else if (className == audiodev->Class)
		{
			audiodev->SetPropertyFromString(propertyName, value);
		}
		else if (className == netdev->Class)
		{
			netdev->SetPropertyFromString(propertyName, value);
		}
		else if (className == client->Class)
		{
			client->SetPropertyFromString(propertyName, value);
		}
		else
		{
			try
			{
				cls->SetPropertyFromString(propertyName, value);
			}
			catch (const std::exception&)
			{
				LogMessage("Could not set property '" + propertyName.ToString() + "': " + commandline);
			}
			return {};
		}
	}
	else if (command == "setres" && args.size() == 2)
	{
		window->SetResolution(args[1]);
	}
	else if (command == "togglefullscreen")
	{
		bool isFullscreen = window->IsFullscreen();

		// Get the resolution to SWITCH TO
		int width = isFullscreen ? client->WindowedViewportX : client->FullscreenViewportX;
		int height = isFullscreen ? client->WindowedViewportY : client->FullscreenViewportY;

		Size resolution;
		resolution.width = width;
		resolution.height = height;

		window->ToggleWindowFullscreen(resolution);
		viewport->SetViewportRect(0, 0, width, height);

		return {};
	}
	else if (command == "isfullscreen")
	{
		// WinDrv's viewport answers this. HP2's FESoundVideoPage uses it to pick the Fullscreen or Windowed ViewportX/Y as the current resolution
		return (window && window->IsFullscreen()) ? "True" : "False";
	}
	else if (command == "mlod" && args.size() == 2)
	{
		// Render.dll's global mesh shape LOD distance, which HP2's object detail slider sets (0.1 to 1.0). Meshes are always drawn at full detail here
		return {};
	}
	else if (command == "prsq")
	{
		// Klingon Honor Guard: CD check
		// "mpgameplay"
		// "mpinstall"
		return "mpgameplay";
	}
	else if (command == "os")
	{
		// 227 Seems to have this command
#ifdef WIN32
		return "Windows";
#elif __APPLE__
		return "macOS";
#else
		return "Linux"; // With apologies to BSD, Haiku and others...
#endif
	}
	else if (command == "getsplash")
	{
		return khgSplashScreen ? "true" : "false";
	}
	else if (command == "setsplash")
	{
		khgSplashScreen = true;
		return {};
	}
	else if (command == "playavi")
	{
		PlayAVI(args);
		return {};
	}
	else if (command == "flush")
	{
		engine->render->Device->Flush(1);
		return {};
	}
	else
	{
		if (!audiodev->Exec(args) && !ExecCommand(args))
		{
			LogMessage("Unknown command: " + commandline);
			found = false;
		}
	}
	return {};
}

Array<std::string> Engine::GetArgs(const std::string& commandline)
{
	Array<std::string> args;
	size_t i = 0;
	while (i < commandline.size())
	{
		size_t j = commandline.find_first_not_of(" \t", i);
		if (j == std::string::npos)
			break;
		i = j;
		j = commandline.find_first_of(" \t", i);
		if (j == std::string::npos)
			j = commandline.size();
		if (j > i)
			args.push_back(commandline.substr(i, j - i));
		i = j;
	}
	return args;
}

Array<std::string> Engine::GetSubcommands(const std::string& command)
{
	Array<std::string> subcommands;
	size_t pos = 0;
	while (pos < command.size())
	{
		size_t endpos = command.find('|', pos);
		if (endpos == std::string::npos)
			endpos = command.size();

		// Bindings are written like "AltFire | Button bBroomAction": take the spaces around each command off,
		// or "AltFire " doesn't match its alias
		size_t start = command.find_first_not_of(" 	", pos);
		size_t end = command.find_last_not_of(" 	", endpos - 1);
		if (start != std::string::npos && start < endpos && end != std::string::npos && end >= start)
			subcommands.push_back(command.substr(start, end - start + 1));
		pos = endpos + 1;
	}
	return subcommands;
}

void Engine::LoadEngineSettings()
{
	if (packages->MissingSESystemIni())
	{
		client->LoadProperties("WinDrv.WindowsClient");
		audiodev->LoadProperties("Galaxy.GalaxyAudioSubsystem");
		renderdev->LoadProperties("D3DDrv.Direct3DRenderDevice");
	}
	else
	{
		client->LoadProperties();
		audiodev->LoadProperties();
		renderdev->LoadProperties();
	}

#ifdef WIN32
	windowingSystemName = packages->GetIniValue("System", "Engine.SurrealWindowSystem", "WindowSystem", "Win32");
#else
	windowingSystemName = packages->GetIniValue("System", "Engine.SurrealWindowSystem", "WindowSystem", "SDL2");
#endif
}

void Engine::LoadKeybindings()
{
	for (int i = 0; i < 256; i++)
	{
		std::string keyname = keynames[i];
		keybindings[keyname] = packages->GetIniValue("user", "Engine.Input", keyname);
	}

	for (int i = 0; i < 40; i++)
	{
		std::string alias = packages->GetIniValue("user", "Engine.Input", "Aliases[" + std::to_string(i) + "]");

		// Total trash parsing, but it will do for the aliases I have! Feel free to improve it!
		std::string commandStart = "(Command=\"";
		std::string commandSplit = "\",Alias=";
		std::string commandEnd = ")";
		if (alias.size() > commandStart.size() + commandSplit.size() + commandEnd.size())
		{
			size_t pos = alias.find(commandSplit, commandStart.size());
			if (pos != std::string::npos)
			{
				size_t pos2 = alias.find(commandEnd, pos);
				if (pos2 != std::string::npos)
				{
					std::string aliasCommand = alias.substr(commandStart.size(), pos - commandStart.size());
					std::string aliasName = alias.substr(pos + commandSplit.size(), pos2 - pos - commandSplit.size());
					if (!aliasName.empty() && aliasName != "None")
						inputAliases[aliasName] = aliasCommand;
				}
			}
		}
	}
}

void Engine::UpdateInput(float timeElapsed)
{
	if (timeElapsed <= 0.0f)
		return;

	TickWindow();
	if (tickDebugger)
		tickDebugger();

	if (!viewport->Actor())
		return;

	for (auto& it : activeInputButtons)
		viewport->Actor()->SetBool(it.first, true);
	for (auto& it : activeInputAxes)
	{
		if (it.first == "aMouseX" || it.first == "aMouseY")
		{
			viewport->Actor()->SetFloat(it.first, it.second.Value / (timeElapsed * 150.0f));
		}
		else
		{
			viewport->Actor()->SetFloat(it.first, it.second.Value);
		}
	}
}

void Engine::OpenWindow()
{
	if (!window)
		window = GameWindow::Create(this);

	int width = client->StartupFullscreen ? client->FullscreenViewportX : client->WindowedViewportX;
	int height = client->StartupFullscreen ? client->FullscreenViewportY : client->WindowedViewportY;
	bool fullscreen = client->StartupFullscreen;

	std::string versionString = !LaunchInfo.gameVersionString.empty() ? " (v" + LaunchInfo.gameVersionString + ")" : "";

	window->SetWindowTitle(LaunchInfo.gameName + versionString + " - Surreal Engine");
	window->SetFrameGeometry(Rect::xywh(0.0, 0.0, width, height));
	viewport->SetViewportRect(0, 0, width, height);

	if (fullscreen)
		window->ShowFullscreen();
	else
		window->ShowNormal();
}

void Engine::CloseWindow()
{
	window.reset();
}

void Engine::TickWindow()
{
	if (window && engine->LaunchInfo.ue1Version > 219)
	{
		if (viewport->bShowWindowsMouse() && viewport->bWindowsMouseAvailable())
			window->UnlockCursor();
		else
			window->LockCursor();
	}

	InputEvent(IK_MouseX, IST_Axis, 0);
	InputEvent(IK_MouseY, IST_Axis, 0);

	if (window)
	GameWindow::ProcessEvents();

	if (MouseMoveX != 0 || MouseMoveY != 0)
	{
		int dx = MouseMoveX;
		int dy = MouseMoveY;
		MouseMoveX = 0;
		MouseMoveY = 0;

		// Send to input subsystem.
		if (dx)
			InputEvent(IK_MouseX, IST_Axis, dx);
		if (dy)
			InputEvent(IK_MouseY, IST_Axis, -dy);
	}
}

void Engine::OnWindowPaint()
{
}

void Engine::OnWindowMouseMove(const Point& pos)
{
	if (playingAvi)
		return;

	if (hp2FrontEnd)
	{
		hp2FrontEnd->MouseMove(pos.x * window->GetDpiScale() - viewport->ViewportX(), pos.y * window->GetDpiScale() - viewport->ViewportY());
		return;
	}

	if (engine->dxRootWindow && engine->dxRootWindow->OnWindowMouseMove(pos))
		return;

	if (engine->LaunchInfo.ue1Version > 219)
	{
		viewport->WindowsMouseX() = (float)(pos.x * window->GetDpiScale() - viewport->ViewportX());
		viewport->WindowsMouseY() = (float)(pos.y * window->GetDpiScale() - viewport->ViewportY());
	}
}

void Engine::OnWindowMouseDown(const Point& pos, EInputKey key)
{
	if (playingAvi)
		return;

	if (hp2FrontEnd)
	{
		if (key == IK_LeftMouse)
			hp2FrontEnd->MouseDown(pos.x * window->GetDpiScale() - viewport->ViewportX(), pos.y * window->GetDpiScale() - viewport->ViewportY());
		return;
	}

	if (engine->dxRootWindow && engine->dxRootWindow->OnWindowMouseDown(pos, key))
		return;

	InputEvent(key, IST_Press);
}

void Engine::OnWindowMouseDoubleclick(const Point& pos, EInputKey key)
{
	if (hp2FrontEnd)
	{
		if (key == IK_LeftMouse)
			hp2FrontEnd->MouseDown(pos.x * window->GetDpiScale() - viewport->ViewportX(), pos.y * window->GetDpiScale() - viewport->ViewportY());
		return;
	}

	if (engine->dxRootWindow && engine->dxRootWindow->OnWindowMouseDoubleclick(pos, key))
		return;

	// Double click event sequence is: mouse down, up, doubleclick, up
	// Since we don't have double click events in the UE1 event system, the second click
	// should be treated as a normal mouse down event.
	InputEvent(key, IST_Press);
}

void Engine::OnWindowMouseUp(const Point& pos, EInputKey key)
{
	if (playingAvi)
		return;

	if (hp2FrontEnd)
	{
		if (key == IK_LeftMouse)
			hp2FrontEnd->MouseUp(pos.x * window->GetDpiScale() - viewport->ViewportX(), pos.y * window->GetDpiScale() - viewport->ViewportY());
		return;
	}

	if (engine->dxRootWindow && engine->dxRootWindow->OnWindowMouseUp(pos, key))
		return;

	InputEvent(key, IST_Release);
}

void Engine::OnWindowMouseWheel(const Point& pos, EInputKey key)
{
	if (playingAvi || hp2FrontEnd)
		return;

	if (engine->dxRootWindow && engine->dxRootWindow->OnWindowMouseWheel(pos, key))
		return;

	InputEvent(key, IST_Press);
	InputEvent(key, IST_Release);
}

void Engine::OnWindowRawMouseMove(int dx, int dy)
{
	if (playingAvi || hp2FrontEnd)
		return;

	if (engine->dxRootWindow && engine->dxRootWindow->OnWindowRawMouseMove(dx, dy))
		return;

	MouseMoveX += dx;
	MouseMoveY += dy;
}

void Engine::OnWindowKeyChar(std::string chars)
{
	if (playingAvi || hp2FrontEnd)
		return;

	if (engine->dxRootWindow && engine->dxRootWindow->OnWindowKeyChar(chars))
		return;

	Key(chars);
}

void Engine::OnWindowKeyDown(EInputKey key)
{
	if (playingAvi)
	{
		if (key == EInputKey::IK_Escape)
			skipAvi = true;
		return;
	}

	if (hp2FrontEnd)
	{
		hp2FrontEnd->KeyDown(key);
		return;
	}

	if (engine->dxRootWindow && engine->dxRootWindow->OnWindowKeyDown(key))
		return;

	InputEvent(key, IST_Press);
}

void Engine::OnWindowKeyUp(EInputKey key)
{
	if (playingAvi || hp2FrontEnd)
		return;

	if (engine->dxRootWindow && engine->dxRootWindow->OnWindowKeyUp(key))
		return;

	InputEvent(key, IST_Release);
}

void Engine::OnWindowGeometryChanged()
{
}

void Engine::OnWindowClose()
{
	quit = true;
}

void Engine::OnWindowActivated()
{
	//SetPause(false);
}

void Engine::OnWindowDeactivated()
{
	//SetPause(true);
}

void Engine::OnWindowDpiScaleChanged()
{
}

void Engine::LockCursor()
{
	if (window)
		window->LockCursor();
}

void Engine::UnlockCursor()
{
	if (window)
		window->UnlockCursor();
}

void Engine::Key(std::string key)
{
	if (Frame::RunState != FrameRunState::Running || playingAvi)
		return;

	if (LaunchInfo.IsDeusEx() && key == "~" && window->GetKeyState(IK_Shift))
	{
		// Did they REALLY hack UE1 to do something as lame as this??
		console->GotoState("Typing", {});
	}

	for (char c : key)
	{
		CallEvent(console, EventName::KeyType, { ExpressionValue::ByteValue(c) });
	}
}

void Engine::InputEvent(EInputKey key, EInputType type, int delta)
{
	if (Frame::RunState != FrameRunState::Running || playingAvi)
		return;

	if (key >= 0 && key < 256 && (type == IST_Press || type == IST_Release))
		KeysDown[key] = (type == IST_Press);

	bool handled = CallEvent(console, EventName::KeyEvent, { ExpressionValue::ByteValue(key), ExpressionValue::ByteValue(type), ExpressionValue::FloatValue((float)delta) }).ToBool();
	
	if (!handled)
	{
		if ((type == EInputType::IST_Press || type == EInputType::IST_Axis) && key >= 0 && key < 256)
		{
			if (type == EInputType::IST_Press)
				delta = 20;
			else
				delta *= 16;

			for (const std::string& command : GetSubcommands(keybindings[keynames[key]]))
			{
				auto it = inputAliases.find(command);
				if (it != inputAliases.end())
				{
					InputCommand(it->second, key, delta);
				}
				else
				{
					InputCommand(command, key, delta);
				}
			}
		}
		else if (type == EInputType::IST_Release)
		{
			for (auto it = activeInputButtons.begin(); it != activeInputButtons.end();)
			{
				if (it->second == key)
				{
					if (viewport->Actor())
						viewport->Actor()->SetBool(it->first, false);
					it = activeInputButtons.erase(it);
				}
				else
				{
					++it;
				}
			}

			for (auto it = activeInputAxes.begin(); it != activeInputAxes.end();)
			{
				if (it->second.Key == key)
				{
					if (viewport->Actor())
						viewport->Actor()->SetFloat(it->first, 0.0f);
					it = activeInputAxes.erase(it);
				}
				else
				{
					++it;
				}
			}
		}
	}
}

bool Engine::ExecCommand(const Array<std::string>& args)
{
	for (UObject* target : { static_cast<UObject*>(viewport->Actor()), static_cast<UObject*>(console) })
	{
		if (!target)
			continue;

		UFunction* func = FindEventFunction(target, args[0]);
		if (func && AllFlags(func->FuncFlags, FunctionFlags::Exec))
		{
			Array<ExpressionValue> vmArgs;
			int argindex = 0;
			for (UField* field = func->Children; field != nullptr; field = field->Next)
			{
				UProperty* prop = UObject::TryCast<UProperty>(field);
				if (!prop)
					continue;

				if (AllFlags(prop->PropFlags, PropertyFlags::ReturnParm))
					continue;

				if (!AllFlags(prop->PropFlags, PropertyFlags::Parm))
					continue;

				if (argindex + 1 < args.size())
				{
					const std::string& arg = args[1 + argindex];
					switch (prop->ValueType)
					{
					case ExpressionValueType::Nothing: vmArgs.push_back(ExpressionValue::NothingValue()); break;
					case ExpressionValueType::ValueByte: vmArgs.push_back(ExpressionValue::ByteValue(std::atoi(arg.c_str()))); break;
					case ExpressionValueType::ValueInt: vmArgs.push_back(ExpressionValue::IntValue(std::atoi(arg.c_str()))); break;
					case ExpressionValueType::ValueBool: vmArgs.push_back(ExpressionValue::BoolValue(arg == "1" || arg == "true")); break;
					case ExpressionValueType::ValueFloat: vmArgs.push_back(ExpressionValue::FloatValue((float)std::atof(arg.c_str()))); break;
					case ExpressionValueType::ValueString: vmArgs.push_back(ExpressionValue::StringValue(arg)); break;
					case ExpressionValueType::ValueName: vmArgs.push_back(ExpressionValue::NameValue(arg)); break;
					default: LogMessage("Unsupported value type found in Engine.ExecCommand"); return false;
					}
				}
				else if (AllFlags(prop->PropFlags, PropertyFlags::OptionalParm))
				{
					vmArgs.push_back(ExpressionValue::NothingValue());
				}
				else
				{
					switch (prop->ValueType)
					{
					case ExpressionValueType::Nothing: vmArgs.push_back(ExpressionValue::NothingValue()); break;
					case ExpressionValueType::ValueByte: vmArgs.push_back(ExpressionValue::ByteValue(0)); break;
					case ExpressionValueType::ValueInt: vmArgs.push_back(ExpressionValue::IntValue(0)); break;
					case ExpressionValueType::ValueBool: vmArgs.push_back(ExpressionValue::BoolValue(false)); break;
					case ExpressionValueType::ValueFloat: vmArgs.push_back(ExpressionValue::FloatValue(0.0f)); break;
					case ExpressionValueType::ValueString: vmArgs.push_back(ExpressionValue::StringValue({})); break;
					case ExpressionValueType::ValueName: vmArgs.push_back(ExpressionValue::NameValue({})); break;
					default: LogMessage("Unsupported value type found in Engine.ExecCommand"); return false;
					}
				}
				argindex++;
			}

			CallEvent(target, func->Name, vmArgs);
			return true;
		}
	}

	return false;
}

void Engine::InputCommand(const std::string& commands, EInputKey key, int delta)
{
	for (const std::string& commandline : GetSubcommands(commands))
	{
		Array<std::string> args = GetArgs(commandline);
		if (!args.empty())
		{
			std::string command = args[0];
			for (char& c : command) c = std::tolower(c);

			if (command == "button" && args.size() == 2)
			{
				activeInputButtons[args[1]] = key;
			}
			else if (command == "axis" && args.size() == 3)
			{
				float speed = 1.0f;
				if (args[2].size() > 6 && args[2].substr(0, 6) == "Speed=")
					speed = (float)std::atof(args[2].substr(6).c_str());
				activeInputAxes[args[1]] = { speed * delta, key };
			}
			else
			{
				ExecCommand(args);
			}
		}
	}
}

void Engine::SetPause(bool value)
{
	m_GamePaused = value;
}

void Engine::LogGamePackageSHA1Sums() const
{
	auto systemPath = packages->GetSystemFolderPath();

	LogMessage("SHA1Sums of some system files:");
	LogMessage("Core.u: " + SHA1Sum::of_file(systemPath / "Core.u"));
	LogMessage("Engine.u: " + SHA1Sum::of_file(systemPath / "Engine.u"));

	if (packages->IsUnrealTournament())
	{
		LogMessage("Botpack.u: " + SHA1Sum::of_file(systemPath / "Botpack.u"));
		LogMessage("UnrealI.u: " + SHA1Sum::of_file(systemPath / "UnrealI.u"));
		LogMessage("UnrealShare.u: " + SHA1Sum::of_file(systemPath / "UnrealShare.u"));
	}
	else if (packages->IsUnreal1())
	{
		LogMessage("UnrealI.u: " + SHA1Sum::of_file(systemPath / "UnrealI.u"));
		LogMessage("UnrealShare.u: " + SHA1Sum::of_file(systemPath / "UnrealShare.u"));
	}
	else if (packages->IsKlingonHonorGuard())
	{
		LogMessage("Klingons.u: " + SHA1Sum::of_file(systemPath / "Klingons.u"));
	}
}

void Engine::GetLevelInfoObject()
{
	LevelInfo = UObject::Cast<ULevelInfo>(LevelPackage->GetUObject("LevelInfo", "LevelInfo0"));
	if (LaunchInfo.ue1Version < 300) // Unknown when this changed
	{
		for (int grr = 1; !LevelInfo && grr < 20; grr++)
			LevelInfo = UObject::Cast<ULevelInfo>(LevelPackage->GetUObject("LevelInfo", "LevelInfo" + std::to_string(grr)));
	}
	if (!LevelInfo)
		Exception::Throw("Could not find the LevelInfo object for " + LevelPackage->GetPackageName().ToString() + "!");
}

void Engine::GetLevelObject()
{
	Level = UObject::Cast<ULevel>(LevelPackage->GetUObject("Level", "MyLevel"));
	if (!Level)
		Exception::Throw("Could not find the Level object for" + LevelPackage->GetPackageName().ToString() + "!");

	if (LaunchInfo.IsDeusEx())
	{
		// Also try to find DeusExLevelInfo
		DeusExLevelInfo = UObject::Cast<UDeusExLevelInfo>(LevelPackage->GetUObject("DeusExLevelInfo", "DeusExLevelInfo0"));

		// Didn't find it. Keep searching.
		for (int grr = 1; !DeusExLevelInfo && grr < 20; grr++)
			DeusExLevelInfo = UObject::Cast<UDeusExLevelInfo>(LevelPackage->GetUObject("DeusExLevelInfo", "DeusExLevelInfo" + std::to_string(grr)));

		// Entry.dx does not have a DeusExLevelInfo
		/*
		if (!DeusExLevelInfo)
			Exception::Throw("Could not find the DeusExLevelInfo object for " + url.Map + "!");
		*/

		// Link giveObject for all events in the mission
		if (UConversationList* conList = GetDeusExMission())
		{
			for (UConItem* item = conList->conversations(); item; item = item->Next())
			{
				auto conversation = UObject::Cast<UConversation>(item->ConObject());
				for (UConEvent* e = conversation->eventList(); e; e = e->nextEvent())
				{
					EEventType eventType = (EEventType)e->eventType();
					if (eventType == EEventType::TransferObject)
					{
						if (auto transfer = UObject::Cast<UConEventTransferObject>(e))
						{
							UClass* cls = engine->packages->FindClass("DeusEx." + transfer->ObjectName());
							if (!cls)
								LogMessage("Could not find class for TransferObject: " + transfer->ObjectName());
							transfer->giveObject() = cls;
						}
					}
					else if (eventType == EEventType::CheckObject)
					{
						if (auto eventCheckObject = UObject::Cast<UConEventCheckObject>(e))
						{
							if (eventCheckObject->ObjectName().starts_with("NK_"))
							{
								eventCheckObject->checkObject() = nullptr;
							}
							else
							{
								UClass* cls = engine->packages->FindClass("DeusEx." + eventCheckObject->ObjectName());
								if (!cls)
									LogMessage("Could not find class for CheckObject: " + eventCheckObject->ObjectName());
								eventCheckObject->checkObject() = cls;
							}
						}
					}
				}

				// Remove comments from event lists:
				while (conversation->eventList() && (EEventType)conversation->eventList()->eventType() == EEventType::Comment)
					conversation->eventList() = conversation->eventList()->nextEvent();
				UConEvent* cur = conversation->eventList();
				while (cur != nullptr)
				{
					auto next = cur->nextEvent();
					if (next && (EEventType)next->eventType() == EEventType::Comment)
					{
						cur->nextEvent() = next->nextEvent();
					}
					else
					{
						cur = next;
					}
				}
			}
		}
	}
}

void Engine::LinkActorsToLevel()
{
	// Link actors to the level
	for (UActor* actor : Level->Actors)
	{
		if (actor)
		{
			actor->XLevel() = Level;
			Level->Collision.AddToCollision(actor);
		}
	}

	// BasedActors (who is standing on me, so I carry them when I move) is native, runtime-only
	// state - never serialized - while ActorBase() (what am I standing on) is a normal property
	// that does round-trip through a package/save. Without this, an actor that starts a level (or
	// a load) already resting on a mover has its own ActorBase() pointer intact, but the mover's
	// own BasedActors list is empty, so the mover has no way to carry it along once it moves.
	for (UActor* actor : Level->Actors)
	{
		if (actor)
			actor->RelinkBasedActor();
	}

	// Same for ChildActors: Owner is saved, the owner's list of children isn't. HP2 finds an actor's anim channels
	// (e.g. harry's upper body channel that raises his arms to aim) through it.
	for (UActor* actor : Level->Actors)
	{
		UActor* owner = actor ? actor->Owner() : nullptr;
		if (owner && std::find(owner->ChildActors.begin(), owner->ChildActors.end(), actor) == owner->ChildActors.end())
			owner->AddChildActor(actor);
	}
}

const char* Engine::keynames[256] =
{
	/*00*/ "None", "LeftMouse", "RightMouse", "Cancel",
	/*04*/ "MiddleMouse", "Unknown05", "Unknown06", "Unknown07",
	/*08*/ "Backspace", "Tab", "Unknown0A", "Unknown0B",
	/*0C*/ "Unknown0C", "Enter", "Unknown0E", "Unknown0F",
	/*10*/ "Shift", "Ctrl", "Alt", "Pause",
	/*14*/ "CapsLock", "Unknown15", "Unknown16", "Unknown17",
	/*18*/ "Unknown18", "Unknown19", "Unknown1A", "Escape",
	/*1C*/ "Unknown1C", "Unknown1D", "Unknown1E", "Unknown1F",
	/*20*/ "Space", "PageUp", "PageDown", "End",
	/*24*/ "Home", "Left", "Up", "Right",
	/*28*/ "Down", "Select", "Print", "Execute",
	/*2C*/ "PrintScrn", "Insert", "Delete", "Help",
	/*30*/ "0", "1", "2", "3",
	/*34*/ "4", "5", "6", "7",
	/*38*/ "8", "9", "Unknown3A", "Unknown3B",
	/*3C*/ "Unknown3C", "Unknown3D", "Unknown3E", "Unknown3F",
	/*40*/ "Unknown40", "A", "B", "C",
	/*44*/ "D", "E", "F", "G",
	/*48*/ "H", "I", "J", "K",
	/*4C*/ "L", "M", "N", "O",
	/*50*/ "P", "Q", "R", "S",
	/*54*/ "T", "U", "V", "W",
	/*58*/ "X", "Y", "Z", "Unknown5B",
	/*5C*/ "Unknown5C", "Unknown5D", "Unknown5E", "Unknown5F",
	/*60*/ "NumPad0", "NumPad1", "NumPad2", "NumPad3",
	/*64*/ "NumPad4", "NumPad5", "NumPad6", "NumPad7",
	/*68*/ "NumPad8", "NumPad9", "GreyStar", "GreyPlus",
	/*6C*/ "Separator", "GreyMinus", "NumPadPeriod", "GreySlash",
	/*70*/ "F1", "F2", "F3", "F4",
	/*74*/ "F5", "F6", "F7", "F8",
	/*78*/ "F9", "F10", "F11", "F12",
	/*7C*/ "F13", "F14", "F15", "F16",
	/*80*/ "F17", "F18", "F19", "F20",
	/*84*/ "F21", "F22", "F23", "F24",
	/*88*/ "Unknown88", "Unknown89", "Unknown8A", "Unknown8B",
	/*8C*/ "Unknown8C", "Unknown8D", "Unknown8E", "Unknown8F",
	/*90*/ "NumLock", "ScrollLock", "Unknown92", "Unknown93",
	/*94*/ "Unknown94", "Unknown95", "Unknown96", "Unknown97",
	/*98*/ "Unknown98", "Unknown99", "Unknown9A", "Unknown9B",
	/*9C*/ "Unknown9C", "Unknown9D", "Unknown9E", "Unknown9F",
	/*A0*/ "LShift", "RShift", "LControl", "RControl",
	/*A4*/ "UnknownA4", "UnknownA5", "UnknownA6", "UnknownA7",
	/*A8*/ "UnknownA8", "UnknownA9", "UnknownAA", "UnknownAB",
	/*AC*/ "UnknownAC", "UnknownAD", "UnknownAE", "UnknownAF",
	/*B0*/ "UnknownB0", "UnknownB1", "UnknownB2", "UnknownB3",
	/*B4*/ "UnknownB4", "UnknownB5", "UnknownB6", "UnknownB7",
	/*B8*/ "UnknownB8", "UnknownB9", "Semicolon", "Equals",
	/*BC*/ "Comma", "Minus", "Period", "Slash",
	/*C0*/ "Tilde", "UnknownC1", "UnknownC2", "UnknownC3",
	/*C4*/ "UnknownC4", "UnknownC5", "UnknownC6", "UnknownC7",
	/*C8*/ "Joy1", "Joy2", "Joy3", "Joy4",
	/*CC*/ "Joy5", "Joy6", "Joy7", "Joy8",
	/*D0*/ "Joy9", "Joy10", "Joy11", "Joy12",
	/*D4*/ "Joy13", "Joy14", "Joy15", "Joy16",
	/*D8*/ "UnknownD8", "UnknownD9", "UnknownDA", "LeftBracket",
	/*DC*/ "Backslash", "RightBracket", "SingleQuote", "UnknownDF",
	/*E0*/ "JoyX", "JoyY", "JoyZ", "JoyR",
	/*E4*/ "MouseX", "MouseY", "MouseZ", "MouseW",
	/*E8*/ "JoyU", "JoyV", "UnknownEA", "UnknownEB",
	/*EC*/ "MouseWheelUp", "MouseWheelDown", "Unknown10E", "Unknown10F",
	/*F0*/ "JoyPovUp", "JoyPovDown", "JoyPovLeft", "JoyPovRight",
	/*F4*/ "UnknownF4", "UnknownF5", "Attn", "CrSel",
	/*F8*/ "ExSel", "ErEof", "Play", "Zoom",
	/*FC*/ "NoName", "PA1", "OEMClear", ""
};

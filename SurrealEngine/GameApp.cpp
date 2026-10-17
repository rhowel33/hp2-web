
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

int GameApp::main(Array<std::string> args)
{
	CommandLine cmd(args);
	commandline = &cmd;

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
			Engine engine(info);
			engine.Run();
		}
	}
	catch (const std::exception& e)
	{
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

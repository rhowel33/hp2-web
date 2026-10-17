
#include "Precomp.h"
#include "NativeCommandlet.h"
#include "DebuggerApp.h"
#include "Engine.h"
#include "NativeCppUpdater.h"
#include "NativeObjExtractor.h"
#include "NativeFuncExtractor.h"
#include "NativeCppGenerator.h"
#include "Utils/File.h"
#include "VM/NativeFunc.h"

NativeCommandlet::NativeCommandlet()
{
	SetLongFormName("native");
	SetShortDescription("Extract native info or assemble code from native info");
}

void NativeCommandlet::OnCommand(DebuggerApp* console, const std::string& args)
{
	if (console->launchinfo.gameRootFolder.empty())
	{
		console->WriteOutput("Root Folder section of LaunchInfo is empty!");
		return;
	}

	if (args == "extractfuncs")
	{
		Engine engine(console->launchinfo);
		std::string path = console->launchinfo.gameExecutableName + "-" + console->launchinfo.gameVersionString + "-Natives.json";
		File::write_all_text(path, NativeFuncExtractor::Run(engine.packages.get()));
	}
	else if (args == "extractprops")
	{
		Engine engine(console->launchinfo);
		std::string path = console->launchinfo.gameExecutableName + "-" + console->launchinfo.gameVersionString + "-Properties.json";
		File::write_all_text(path, NativeObjExtractor::Run(engine.packages.get()));
	}
	else if (args == "registered")
	{
		// Lists the native handlers registered for this game, as "index<TAB>class<TAB>function" (index 0 = looked up by name)
		std::string text;
		for (const auto& it : NativeFunctions::NameByIndex)
			text += std::to_string(it.first) + "\t" + it.second.first.ToString() + "\t" + it.second.second.ToString() + "\n";
		for (const auto& it : NativeFunctions::NativeByName)
		{
			if (it.second)
				text += "0\t" + it.first.second.ToString() + "\t" + it.first.first.ToString() + "\n";
		}
		std::string path = console->launchinfo.gameExecutableName + "-" + console->launchinfo.gameVersionString + "-Registered.txt";
		File::write_all_text(path, text);
		console->WriteOutput("Wrote " + path + NewLine());
	}
	else if (args == "update")
	{
		NativeCppUpdater updater(console);
		updater.Run();
	}
	else if (args == "oldgenerator")
	{
		NativeCppGenerator::Run();
	}
	else
	{
		console->WriteOutput("Unknown command " + args + NewLine());
	}
}

void NativeCommandlet::OnPrintHelp(DebuggerApp* console)
{
	console->WriteOutput("Syntax: native extractfuncs" + NewLine());
	console->WriteOutput("Syntax: native extractprops" + NewLine());
	console->WriteOutput("Syntax: native registered" + NewLine());
	console->WriteOutput("Syntax: native update" + NewLine());
}

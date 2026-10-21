
#include "Precomp.h"
#include "InputCommandlet.h"
#include "DebuggerApp.h"
#include "Engine.h"
#include "Utils/StrTools.h"

InputCommandlet::InputCommandlet()
{
	SetLongFormName("input");
	SetShortDescription("Send a key or mouse button press/release to the game, as if it came from the window");
}

void InputCommandlet::OnCommand(DebuggerApp* console, const std::string& args)
{
	if (!engine)
	{
		console->WriteOutput("No game running" + console->NewLine());
		return;
	}

	size_t space = args.find(' ');
	std::string keyName = args.substr(0, space);
	std::string action = space != std::string::npos ? args.substr(space + 1) : "press";

	// "input move <x> <y>": the mouse moved to that point of the window (the HP2 vendor bar's Yes/No buttons follow it)
	if (StrTools::equals_ignore_case(keyName, "move"))
	{
		int x = 0, y = 0;
		if (std::sscanf(action.c_str(), "%d %d", &x, &y) != 2)
		{
			console->WriteOutput("Syntax: input move <x> <y>" + console->NewLine());
			return;
		}
		engine->OnWindowMouseMove(Point(x, y));
		console->WriteOutput("mouse at " + std::to_string(x) + "," + std::to_string(y) + console->NewLine());
		return;
	}

	// "input rawmove <dx> <dy>": relative mouse motion, what a fullscreen game gets (HP2's vendor bar adds it up)
	if (StrTools::equals_ignore_case(keyName, "rawmove"))
	{
		int dx = 0, dy = 0;
		if (std::sscanf(action.c_str(), "%d %d", &dx, &dy) != 2)
		{
			console->WriteOutput("Syntax: input rawmove <dx> <dy>" + console->NewLine());
			return;
		}
		engine->OnWindowRawMouseMove(dx, dy);
		console->WriteOutput("mouse moved " + std::to_string(dx) + "," + std::to_string(dy) + console->NewLine());
		return;
	}

	for (int i = 0; i < 256; i++)
	{
		if (Engine::keynames[i] && StrTools::equals_ignore_case(keyName, Engine::keynames[i]))
		{
			engine->InputEvent((EInputKey)i, StrTools::equals_ignore_case(action, "release") ? IST_Release : IST_Press);
			console->WriteOutput(keyName + " " + action + console->NewLine());
			return;
		}
	}
	console->WriteOutput("Unknown key " + keyName + console->NewLine());
}

void InputCommandlet::OnPrintHelp(DebuggerApp* console)
{
	console->WriteOutput("Syntax: input <key name, e.g. LeftMouse or W> [press|release]" + console->NewLine());
	console->WriteOutput("        input move <x> <y>" + console->NewLine());
	console->WriteOutput("        input rawmove <dx> <dy>" + console->NewLine());
}

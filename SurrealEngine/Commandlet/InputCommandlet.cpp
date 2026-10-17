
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
}

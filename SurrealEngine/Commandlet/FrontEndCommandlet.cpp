
#include "Precomp.h"
#include "FrontEndCommandlet.h"
#include "DebuggerApp.h"
#include "Engine.h"
#include "HP2/HP2FrontEnd.h"

FrontEndCommandlet::FrontEndCommandlet()
{
	SetLongFormName("fe");
	SetShortDescription("Press a control of the HP2 front end by its dialog control id");
}

void FrontEndCommandlet::OnCommand(DebuggerApp* console, const std::string& args)
{
	if (!engine || !engine->GetHarryPotter2FrontEnd())
	{
		console->WriteOutput("The HP2 front end isn't showing" + console->NewLine());
		return;
	}

	try
	{
		engine->GetHarryPotter2FrontEnd()->Press(std::stoi(args));
		console->WriteOutput("Pressed " + args + console->NewLine());
	}
	catch (...)
	{
		OnPrintHelp(console);
	}
}

void FrontEndCommandlet::OnPrintHelp(DebuggerApp* console)
{
	console->WriteOutput("Syntax: fe <control id>   (e.g. 3020 Load Game, 3021 New Game, 3001-3006 slots, 3007 Back)" + console->NewLine());
}

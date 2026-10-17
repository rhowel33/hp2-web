
#include "Precomp.h"
#include "ConsoleCommandlet.h"
#include "DebuggerApp.h"
#include "Engine.h"
#include "Packages/Engine/UViewport.h"
#include "Packages/Engine/Actors/Pawn/UPlayerPawn.h"

ConsoleCommandlet::ConsoleCommandlet()
{
	SetLongFormName("console");
	SetShortDescription("Run an in-game console command");
}

void ConsoleCommandlet::OnCommand(DebuggerApp* console, const std::string& args)
{
	if (!engine || !engine->viewport)
	{
		console->WriteOutput("No game running" + console->NewLine());
		return;
	}

	uint32_t foundValue = 0;
	BitfieldBool found;
	found.Ptr = &foundValue;
	found.Mask = 1;
	std::string result = engine->ConsoleCommand(engine->viewport->Actor(), args, found);
	console->WriteOutput(args + ": " + result + console->NewLine());
}

void ConsoleCommandlet::OnPrintHelp(DebuggerApp* console)
{
	console->WriteOutput("Syntax: console <command>" + console->NewLine());
}

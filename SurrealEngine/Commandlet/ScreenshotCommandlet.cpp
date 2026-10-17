
#include "Precomp.h"
#include "ScreenshotCommandlet.h"
#include "DebuggerApp.h"
#include "Engine.h"

ScreenshotCommandlet::ScreenshotCommandlet()
{
	SetLongFormName("screenshot");
	SetShortDescription("Save the next rendered frame as a .bmp file");
}

void ScreenshotCommandlet::OnCommand(DebuggerApp* console, const std::string& args)
{
	if (!engine)
	{
		console->WriteOutput("No game running" + console->NewLine());
		return;
	}

	// The engine saves it right after the next frame has been drawn
	engine->PendingScreenshot = args.empty() ? "SE-Screenshot.bmp" : args;
	console->WriteOutput("Saving next frame to " + engine->PendingScreenshot + console->NewLine());
}

void ScreenshotCommandlet::OnPrintHelp(DebuggerApp* console)
{
	console->WriteOutput("Syntax: screenshot [filename.bmp]" + console->NewLine());
}

#pragma once

#include "Commandlet/Commandlet.h"

class ScreenshotCommandlet : public Commandlet
{
public:
	ScreenshotCommandlet();

	void OnCommand(DebuggerApp* console, const std::string& args) override;
	void OnPrintHelp(DebuggerApp* console) override;
};

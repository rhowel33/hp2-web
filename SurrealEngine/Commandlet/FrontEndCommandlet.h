#pragma once

#include "Commandlet/Commandlet.h"

class FrontEndCommandlet : public Commandlet
{
public:
	FrontEndCommandlet();

	void OnCommand(DebuggerApp* console, const std::string& args) override;
	void OnPrintHelp(DebuggerApp* console) override;
};

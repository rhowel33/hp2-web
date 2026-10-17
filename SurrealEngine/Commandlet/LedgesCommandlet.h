#pragma once

#include "Commandlet/Commandlet.h"

class LedgesCommandlet : public Commandlet
{
public:
	LedgesCommandlet();

	void OnCommand(DebuggerApp* console, const std::string& args) override;
	void OnPrintHelp(DebuggerApp* console) override;
};

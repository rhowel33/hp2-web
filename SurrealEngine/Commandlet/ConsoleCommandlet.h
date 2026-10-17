#pragma once

#include "Commandlet/Commandlet.h"

class ConsoleCommandlet : public Commandlet
{
public:
	ConsoleCommandlet();

	void OnCommand(DebuggerApp* console, const std::string& args) override;
	void OnPrintHelp(DebuggerApp* console) override;
};

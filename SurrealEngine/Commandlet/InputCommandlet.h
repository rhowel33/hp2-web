#pragma once

#include "Commandlet/Commandlet.h"

class InputCommandlet : public Commandlet
{
public:
	InputCommandlet();

	void OnCommand(DebuggerApp* console, const std::string& args) override;
	void OnPrintHelp(DebuggerApp* console) override;
};

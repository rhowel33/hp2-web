#pragma once

#include "Commandlet/Commandlet.h"

class SetDefaultCommandlet : public Commandlet
{
public:
	SetDefaultCommandlet();

	void OnCommand(DebuggerApp* console, const std::string& args) override;
	void OnPrintHelp(DebuggerApp* console) override;
};

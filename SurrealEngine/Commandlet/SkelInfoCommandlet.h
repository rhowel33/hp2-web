#pragma once

#include "Commandlet/Commandlet.h"

class SkelInfoCommandlet : public Commandlet
{
public:
	SkelInfoCommandlet();

	void OnCommand(DebuggerApp* console, const std::string& args) override;
	void OnPrintHelp(DebuggerApp* console) override;
};

#pragma once

#include "Commandlet/Commandlet.h"

class PropsCommandlet : public Commandlet
{
public:
	PropsCommandlet();

	void OnCommand(DebuggerApp* console, const std::string& args) override;
	void OnPrintHelp(DebuggerApp* console) override;
};

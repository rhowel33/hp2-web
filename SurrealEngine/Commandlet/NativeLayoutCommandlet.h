#pragma once

#include "Commandlet/Commandlet.h"

class NativeLayoutCommandlet : public Commandlet
{
public:
	NativeLayoutCommandlet();

	void OnCommand(DebuggerApp* console, const std::string& args) override;
	void OnPrintHelp(DebuggerApp* console) override;
};

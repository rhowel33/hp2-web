#pragma once

#include "Commandlet/Commandlet.h"

class CastCommandlet : public Commandlet
{
public:
	CastCommandlet();

	void OnCommand(DebuggerApp* console, const std::string& args) override;
	void OnPrintHelp(DebuggerApp* console) override;
};

class TraceCommandlet : public Commandlet
{
public:
	TraceCommandlet();

	void OnCommand(DebuggerApp* console, const std::string& args) override;
	void OnPrintHelp(DebuggerApp* console) override;
};

class WatchActorCommandlet : public Commandlet
{
public:
	WatchActorCommandlet();

	void OnCommand(DebuggerApp* console, const std::string& args) override;
	void OnPrintHelp(DebuggerApp* console) override;
};

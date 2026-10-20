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

class RealCastCommandlet : public Commandlet
{
public:
	RealCastCommandlet();

	void OnCommand(DebuggerApp* console, const std::string& args) override;
	void OnPrintHelp(DebuggerApp* console) override;
};

class WalkToCommandlet : public Commandlet
{
public:
	WalkToCommandlet();

	void OnCommand(DebuggerApp* console, const std::string& args) override;
	void OnPrintHelp(DebuggerApp* console) override;
};

class SkipCutsCommandlet : public Commandlet
{
public:
	SkipCutsCommandlet();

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

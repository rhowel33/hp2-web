
#include "Precomp.h"
#include "PropsCommandlet.h"
#include "DebuggerApp.h"
#include "Engine.h"
#include "Packages/Core/UClass.h"
#include "Packages/Engine/Actors/UActor.h"
#include "Packages/Engine/Resources/Level/ULevel.h"

PropsCommandlet::PropsCommandlet()
{
	SetLongFormName("props");
	SetShortDescription("Print properties of a live actor (by actor name, or class name for the first actor of that class)");
}

void PropsCommandlet::OnCommand(DebuggerApp* console, const std::string& args)
{
	if (!engine || !engine->Level)
	{
		console->WriteOutput("No level loaded" + console->NewLine());
		return;
	}

	Array<std::string> words;
	size_t pos = 0;
	while (pos < args.size())
	{
		size_t end = args.find(' ', pos);
		if (end == std::string::npos)
			end = args.size();
		if (end > pos)
			words.push_back(args.substr(pos, end - pos));
		pos = end + 1;
	}
	if (words.empty())
	{
		OnPrintHelp(console);
		return;
	}

	NameString target(words[0]);
	UActor* found = nullptr;
	for (UActor* actor : engine->Level->Actors)
	{
		if (actor && (actor->Name == target || actor->IsA(target)))
		{
			found = actor;
			if (actor->Name == target)
				break;
		}
	}
	if (!found)
	{
		console->WriteOutput("No actor named " + words[0] + console->NewLine());
		return;
	}

	console->WriteOutput(found->Name.ToString() + " (" + found->Class->Name.ToString() + ") state=" + found->GetStateName().ToString() + console->NewLine());
	for (size_t i = 1; i < words.size(); i++)
	{
		try
		{
			console->WriteOutput("    " + words[i] + " = " + found->GetPropertyAsString(words[i]) + console->NewLine());
		}
		catch (const std::exception& e)
		{
			console->WriteOutput("    " + words[i] + ": " + e.what() + console->NewLine());
		}
	}
}

void PropsCommandlet::OnPrintHelp(DebuggerApp* console)
{
	console->WriteOutput("Syntax: props <actor or class name> <property> [property...]" + console->NewLine());
}

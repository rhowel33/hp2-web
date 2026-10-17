
#include "Precomp.h"
#include "SetDefaultCommandlet.h"
#include "DebuggerApp.h"
#include "Engine.h"
#include "Package/PackageManager.h"
#include "Packages/Core/UClass.h"

SetDefaultCommandlet::SetDefaultCommandlet()
{
	SetLongFormName("setdefault");
	SetShortDescription("Set a property on a class's default object");
}

void SetDefaultCommandlet::OnCommand(DebuggerApp* console, const std::string& args)
{
	if (!engine)
	{
		console->WriteOutput("No game running" + console->NewLine());
		return;
	}

	size_t space1 = args.find(' ');
	size_t space2 = space1 != std::string::npos ? args.find(' ', space1 + 1) : std::string::npos;
	if (space2 == std::string::npos)
	{
		OnPrintHelp(console);
		return;
	}

	std::string className = args.substr(0, space1);
	std::string propertyName = args.substr(space1 + 1, space2 - space1 - 1);
	std::string value = args.substr(space2 + 1);

	UClass* cls = engine->packages->FindClass(className);
	UObject* defaults = cls ? cls->GetDefaultObject<UObject>() : nullptr;
	if (!defaults || !defaults->HasProperty(propertyName))
	{
		console->WriteOutput("Unknown class or property" + console->NewLine());
		return;
	}

	defaults->SetPropertyFromString(propertyName, value);
	console->WriteOutput(className + "." + propertyName + " = " + defaults->GetPropertyAsString(propertyName) + console->NewLine());
}

void SetDefaultCommandlet::OnPrintHelp(DebuggerApp* console)
{
	console->WriteOutput("Syntax: setdefault <Package.Class> <Property> <Value>" + console->NewLine());
}

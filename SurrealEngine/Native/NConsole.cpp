
#include "Precomp.h"
#include "NConsole.h"
#include "VM/NativeFunc.h"
#include "VM/ScriptCall.h"
#include "Engine.h"
#include "Package/PackageManager.h"
#include "Package/Package.h"

void NConsole::RegisterFunctions()
{
	RegisterVMNativeFunc_2("Console", "ConsoleCommand", &NConsole::ConsoleCommand, 0);
	RegisterVMNativeFunc_1("Console", "SaveTimeDemo", &NConsole::SaveTimeDemo, 0);
	if (engine->LaunchInfo.IsHarryPotter2())
		RegisterVMNativeFunc_3("Console", "CreateNativeFont", &NConsole::CreateNativeFont, 0);
}

void NConsole::ConsoleCommand(UObject* Self, const std::string& S, BitfieldBool& ReturnValue)
{
	std::string result = engine->ConsoleCommand(Self, S, ReturnValue);
	if (!result.empty())
	{
		// XXX: This depends on how Engine.Console.Message is declared
		// might break for other games
		Array<ExpressionValue> exprs = {};
		if (engine->LaunchInfo.ue1Version > 219)
			exprs.push_back(ExpressionValue::ObjectValue(nullptr));
		
		exprs.push_back(ExpressionValue::StringValue(result));
		exprs.push_back(ExpressionValue::NameValue("Console"));

		CallEvent(Self, "Message", exprs);
	}
}

void NConsole::SaveTimeDemo(UObject* Self, const std::string& S)
{
	LogUnimplemented("Console.SaveTimeDemo(" + S + ")");
}

void NConsole::CreateNativeFont(UObject* Self, const std::string& FontName, int Height, UObject*& ReturnValue)
{
	// HP2 creates system fonts by name at runtime. Until we can rasterize those, use HP2's own bitmap font of a similar size.
	LogUnimplemented("Console.CreateNativeFont(" + FontName + ", " + std::to_string(Height) + ")");
	const char* fallback = Height >= 28 ? "HugeInkFont" : Height >= 20 ? "BigInkFont" : Height >= 14 ? "MedInkFont" : Height >= 10 ? "SmallInkFont" : "TinyInkFont";
	ReturnValue = engine->packages->GetPackage("HGame")->GetUObject("Font", fallback);
}

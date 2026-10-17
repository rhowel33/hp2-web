#include "Precomp.h"
#include "NativeLayoutCommandlet.h"
#include "DebuggerApp.h"
#include "Engine.h"
#include "Package/PackageManager.h"
#include "Packages/Core/UClass.h"
#include "Packages/Core/Properties/UProperty.h"
#include "Packages/Core/Properties/UBoolProperty.h"
#include "Packages/Core/Properties/UByteProperty.h"
#include "Packages/Core/Properties/UStructProperty.h"
#include "Packages/Core/Properties/UStrProperty.h"
#include "Packages/Core/Properties/UArrayProperty.h"
#include "Packages/Core/Properties/UFixedArrayProperty.h"
#include "Packages/Core/Properties/UMapProperty.h"
#include "Packages/Core/Properties/UStringProperty.h"

// Lays a class out the way a 32-bit UE1 build (e.g. HP2's Engine.dll) did, so offsets in decompiled native code
// (this + 0x2ac) can be matched to property names. UE1 linking: bytes are packed, bools share 32-bit words, every
// other property is 4-byte aligned, and a class or struct ends 4-byte aligned like its C++ counterpart.

namespace
{
	struct NativeLayoutEntry
	{
		std::string name;
		std::string type;
		size_t offset;
		size_t size;
		uint32_t bitmask;
	};

	struct NativeLayout32
	{
		Array<NativeLayoutEntry> entries;
		size_t size = 0;
	};

	size_t Align(size_t v, size_t a) { return (v + a - 1) / a * a; }

	size_t StructSize32(UStruct* s);

	size_t ElementSize32(UProperty* prop, std::string& type)
	{
		if (UObject::TryCast<UBoolProperty>(prop)) { type = "bool"; return 4; }
		if (UObject::TryCast<UByteProperty>(prop)) { type = "byte"; return 1; }
		if (auto sp = UObject::TryCast<UStructProperty>(prop)) { type = "struct " + sp->Struct->Name.ToString(); return StructSize32(sp->Struct); }
		if (UObject::TryCast<UStrProperty>(prop)) { type = "string"; return 12; }
		if (UObject::TryCast<UArrayProperty>(prop)) { type = "array"; return 12; }
		if (auto fa = UObject::TryCast<UFixedArrayProperty>(prop))
		{
			std::string inner;
			size_t s = ElementSize32(fa->Inner, inner);
			type = inner + "[" + std::to_string(fa->Count) + "]";
			return s * fa->Count;
		}
		if (UObject::TryCast<UMapProperty>(prop)) { type = "map?"; return 12; }
		if (UObject::TryCast<UStringProperty>(prop)) { type = "fixedstring?"; return 4; }
		type = prop->Class ? prop->Class->Name.ToString() : "?";
		return 4; // int, float, name, object, class, pointer
	}

	void LayoutStruct(UStruct* s, NativeLayout32& layout)
	{
		size_t start = 0;
		size_t firstOwn = 0;
		if (s->BaseStruct)
		{
			LayoutStruct(s->BaseStruct, layout);
			start = layout.size;
			firstOwn = s->BaseStruct->Properties.size();
		}

		size_t offset = start;
		bool prevWasBool = false;
		uint32_t boolMask = 0;
		size_t boolOffset = 0;
		for (size_t i = firstOwn; i < s->Properties.size(); i++)
		{
			UProperty* prop = s->Properties[i];
			std::string type;
			size_t elementSize = ElementSize32(prop, type);
			size_t size = elementSize * std::max(prop->ArrayDimension, 1);
			if (prop->ArrayDimension > 1)
				type += "[" + std::to_string(prop->ArrayDimension) + "]";

			if (UObject::TryCast<UBoolProperty>(prop))
			{
				if (prevWasBool && boolMask != 0x80000000)
				{
					boolMask <<= 1;
				}
				else
				{
					boolOffset = Align(offset, 4);
					boolMask = 1;
					offset = boolOffset + 4;
				}
				layout.entries.push_back({ prop->Name.ToString(), type, boolOffset, 4, boolMask });
				prevWasBool = true;
				continue;
			}
			prevWasBool = false;

			size_t align = UObject::TryCast<UByteProperty>(prop) ? 1 : 4;
			offset = Align(offset, align);
			layout.entries.push_back({ prop->Name.ToString(), type, offset, size, 0 });
			offset += size;
		}
		layout.size = Align(offset, 4);
	}

	size_t StructSize32(UStruct* s)
	{
		NativeLayout32 layout;
		LayoutStruct(s, layout);
		return layout.size;
	}

	std::string Hex(size_t v)
	{
		char buf[32];
		snprintf(buf, sizeof(buf), "0x%03zx", v);
		return buf;
	}
}

NativeLayoutCommandlet::NativeLayoutCommandlet()
{
	SetLongFormName("nativelayout");
	SetShortDescription("Show a class's property offsets as a 32-bit UE1 native build laid them out");
}

void NativeLayoutCommandlet::OnCommand(DebuggerApp* console, const std::string& args)
{
	if (!engine)
	{
		console->WriteOutput("No game running" + console->NewLine());
		return;
	}

	size_t space = args.find(' ');
	std::string className = args.substr(0, space);
	std::string filter = space != std::string::npos ? args.substr(space + 1) : std::string();

	UClass* cls = engine->packages->FindClass(className);
	if (!cls)
	{
		console->WriteOutput("Class not found: " + className + console->NewLine());
		return;
	}

	NativeLayout32 layout;
	LayoutStruct(cls, layout);

	// The filter is a hex offset (show the property covering it) or a name substring
	bool byOffset = filter.size() > 2 && filter[0] == '0' && (filter[1] == 'x' || filter[1] == 'X');
	size_t wanted = byOffset ? std::stoul(filter, nullptr, 16) : 0;
	for (const NativeLayoutEntry& e : layout.entries)
	{
		if (byOffset && !(wanted >= e.offset && wanted < e.offset + e.size))
			continue;
		if (!byOffset && !filter.empty() && e.name.find(filter) == std::string::npos)
			continue;
		std::string line = Hex(e.offset) + (e.bitmask ? " bit " + Hex(e.bitmask) : std::string()) + "  " + e.type + " " + e.name;
		if (byOffset && wanted != e.offset)
			line += " (+" + std::to_string(wanted - e.offset) + ")";
		console->WriteOutput(line + console->NewLine());
	}
	console->WriteOutput("size " + Hex(layout.size) + console->NewLine());
}

void NativeLayoutCommandlet::OnPrintHelp(DebuggerApp* console)
{
	console->WriteOutput("Syntax: nativelayout <package.class> [hex offset | name filter]" + console->NewLine());
}

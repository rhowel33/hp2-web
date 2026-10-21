
#include "Precomp.h"
#include "HP2PersistentActors.h"
#include "Engine.h"
#include "Package/PackageManager.h"
#include "Packages/Core/UClass.h"
#include "Packages/Core/Properties/UBoolProperty.h"
#include "Packages/Core/Properties/UByteProperty.h"
#include "Packages/Core/Properties/UClassProperty.h"
#include "Packages/Core/Properties/UFloatProperty.h"
#include "Packages/Core/Properties/UIntProperty.h"
#include "Packages/Core/Properties/UNameProperty.h"
#include "Packages/Core/Properties/UObjectProperty.h"
#include "Packages/Core/Properties/UStrProperty.h"
#include "Packages/Core/Properties/UStructProperty.h"
#include "Packages/Engine/Actors/UActor.h"
#include "Packages/Engine/Resources/Level/ULevel.h"
#include "Utils/File.h"
#include "Utils/Logger.h"
#include <set>

namespace
{
	const char* FilePrefix = "PActors_";

	fs::path GetFileName(const std::string& mapName)
	{
		return engine->packages->GetSaveFolderPath() / (FilePrefix + mapName + ".txt");
	}

	bool IsPersistent(UActor* actor)
	{
		if (!actor || actor->bDeleteMe() || !actor->HasProperty("bPersistent"))
			return false;
		return actor->GetBool("bPersistent");
	}

	// Level and engine bookkeeping that must come from the freshly loaded level, not from the old visit
	bool IsSkipped(UProperty* prop)
	{
		static const std::set<std::string> skipped = {
			"Level", "XLevel", "Region", "Touching", "Base", "bDeleteMe", "Brush", "OldLocation", "ColLocation",
			"LatentFloat", "LatentByte", "LatentInt", "LatentActor", "StandingCount", "MiscNumber", "PendingTouch",
			"Deleted", "LightingTag", "SpecialTag", "NetTag", "bTicked", "bAssimilated", "bLightChanged",
			"TickParent", "TickParent2"
		};
		if (AnyFlags(prop->PropFlags, PropertyFlags::Transient | PropertyFlags::Native))
			return true;
		return skipped.find(prop->Name.ToString()) != skipped.end();
	}

	std::string Escape(const std::string& text)
	{
		std::string result;
		for (char c : text)
		{
			switch (c)
			{
			case '\\': result += "\\\\"; break;
			case '\n': result += "\\n"; break;
			case '\r': result += "\\r"; break;
			case '\t': result += "\\t"; break;
			default: result += c; break;
			}
		}
		return result;
	}

	std::string Unescape(const std::string& text)
	{
		std::string result;
		for (size_t i = 0; i < text.size(); i++)
		{
			if (text[i] == '\\' && i + 1 < text.size())
			{
				char c = text[++i];
				result += c == 'n' ? '\n' : c == 'r' ? '\r' : c == 't' ? '\t' : c;
			}
			else
			{
				result += text[i];
			}
		}
		return result;
	}

	UActor* FindActor(ULevel* level, const NameString& name)
	{
		for (UActor* actor : level->Actors)
		{
			if (actor && !actor->bDeleteMe() && actor->Name == name)
				return actor;
		}
		return nullptr;
	}

	// Leaving a level that had been loaded from a save used to write its state as PActors_Save<n>.txt, after the save
	// slot's package. Hand such a file to the level it came from: its actors must be this level's by name and class, and
	// most must still be within a couple of units of where the map places them.
	void AdoptStrayFile(ULevel* level, const std::string& mapName)
	{
		fs::path folder = engine->packages->GetSaveFolderPath();
		std::error_code ec;
		if (!fs::exists(folder, ec))
			return;

		const std::string strayPrefix = std::string(FilePrefix) + "Save";
		for (const auto& entry : fs::directory_iterator(folder, ec))
		{
			std::string stem = entry.path().stem().string();
			if (!entry.is_regular_file() || entry.path().extension() != ".txt" || stem.rfind(strayPrefix, 0) != 0 || stem.size() == strayPrefix.size())
				continue;
			if (!std::all_of(stem.begin() + strayPrefix.size(), stem.end(), [](char c) { return c >= '0' && c <= '9'; }))
				continue;

			Array<std::string> lines;
			try
			{
				lines = File::read_all_lines(entry.path().string());
			}
			catch (const std::exception&)
			{
				continue;
			}
			if (lines.empty() || lines[0].rfind("SEPA 1", 0) != 0)
				continue;

			int actors = 0, sameClass = 0, samePlace = 0, placeFields = 0;
			UActor* actor = nullptr;
			for (std::string& line : lines)
			{
				if (!line.empty() && line.back() == '\r')
					line.pop_back();
				size_t tab = line.find('\t');
				std::string key = line.substr(0, tab);
				std::string value = tab != std::string::npos ? line.substr(tab + 1) : std::string();
				if (key == "Actor")
				{
					actors++;
					size_t classTab = value.find('\t');
					actor = FindActor(level, NameString(value.substr(0, classTab)));
					if (actor && classTab != std::string::npos && actor->Class->Name == NameString(value.substr(classTab + 1)))
						sameClass++;
					else
						actor = nullptr;
					placeFields = 0;
				}
				else if (key == "End")
				{
					actor = nullptr;
				}
				else if (actor && key.size() == 10 && key.rfind("Location.", 0) == 0)
				{
					const vec3& location = actor->Location();
					float coord = key[9] == 'X' ? location.x : key[9] == 'Y' ? location.y : location.z;
					uint32_t bits = (uint32_t)std::strtoul(value.c_str(), nullptr, 10);
					float saved;
					memcpy(&saved, &bits, 4);
					if (std::abs(saved - coord) <= 2.0f && ++placeFields == 3)
						samePlace++;
				}
			}
			std::string name = entry.path().filename().string();
			if (actors < 3 || sameClass * 4 < actors * 3 || samePlace * 2 < actors)
			{
				LogMessage(name + " is not from " + mapName + ": " + std::to_string(actors) + " actors, " + std::to_string(sameClass) + " here, " +
					std::to_string(samePlace) + " in place");
				continue;
			}

			fs::path target = GetFileName(mapName);
			if (!fs::exists(target, ec) || fs::last_write_time(entry.path(), ec) > fs::last_write_time(target, ec))
			{
				std::string text;
				for (const std::string& line : lines)
					text += (line.rfind("Map\t", 0) == 0 ? "Map\t" + mapName : line) + "\n";
				File::write_all_text(target.string(), text);
				LogMessage("Adopted " + name + " as the persistent actors of " + mapName);
			}
			else
			{
				LogMessage("Removed " + name + ", an older copy of the persistent actors of " + mapName);
			}
			fs::remove(entry.path(), ec);
			return;
		}
	}

	void WriteValue(std::string& out, ULevel* level, const std::string& path, UProperty* prop, const void* data)
	{
		std::string value;
		if (auto boolProp = UObject::TryCast<UBoolProperty>(prop))
		{
			value = boolProp->GetBool(data) ? "1" : "0";
		}
		else if (UObject::TryCast<UByteProperty>(prop))
		{
			value = std::to_string(*static_cast<const uint8_t*>(data));
		}
		else if (UObject::TryCast<UIntProperty>(prop))
		{
			value = std::to_string(*static_cast<const int32_t*>(data));
		}
		else if (UObject::TryCast<UFloatProperty>(prop))
		{
			uint32_t bits;
			memcpy(&bits, data, 4);
			value = std::to_string(bits); // exact round trip
		}
		else if (UObject::TryCast<UNameProperty>(prop))
		{
			value = static_cast<const NameString*>(data)->ToString();
		}
		else if (UObject::TryCast<UStrProperty>(prop))
		{
			value = Escape(*static_cast<const std::string*>(data));
		}
		else if (UObject::TryCast<UClassProperty>(prop))
		{
			UObject* cls = *static_cast<UObject* const*>(data);
			value = cls ? cls->package->GetPackageName().ToString() + "." + cls->Name.ToString() : "None";
		}
		else if (UObject::TryCast<UObjectProperty>(prop))
		{
			// Only references to actors of this level can be put back by name
			UObject* obj = *static_cast<UObject* const*>(data);
			if (!obj)
				value = "None";
			else if (UObject::TryCast<UActor>(obj) && obj->package == level->package)
				value = "A:" + obj->Name.ToString();
			else
				return;
		}
		else if (auto structProp = UObject::TryCast<UStructProperty>(prop))
		{
			if (!structProp->Struct)
				return;
			const uint8_t* structData = static_cast<const uint8_t*>(data);
			for (UField* field = structProp->Struct->Children; field; field = field->Next)
			{
				UProperty* fieldProp = UObject::TryCast<UProperty>(field);
				if (!fieldProp)
					continue;
				for (int i = 0; i < fieldProp->ArrayDimension; i++)
				{
					std::string fieldPath = path + "." + fieldProp->Name.ToString();
					if (fieldProp->ArrayDimension > 1)
						fieldPath += "[" + std::to_string(i) + "]";
					WriteValue(out, level, fieldPath, fieldProp, fieldProp->GetElement(structData + fieldProp->DataOffset.DataOffset, i));
				}
			}
			return;
		}
		else
		{
			return; // Dynamic arrays, maps, pointers and fixed strings aren't needed by the persistent HP2 actors
		}
		out += path + "\t" + value + "\n";
	}

	bool ReadValue(ULevel* level, UProperty* prop, void* data, const std::string& value)
	{
		if (auto boolProp = UObject::TryCast<UBoolProperty>(prop))
			boolProp->SetBool(data, value == "1");
		else if (UObject::TryCast<UByteProperty>(prop))
			*static_cast<uint8_t*>(data) = (uint8_t)std::stoi(value);
		else if (UObject::TryCast<UIntProperty>(prop))
			*static_cast<int32_t*>(data) = (int32_t)std::stol(value);
		else if (UObject::TryCast<UFloatProperty>(prop))
		{
			uint32_t bits = (uint32_t)std::stoul(value);
			memcpy(data, &bits, 4);
		}
		else if (UObject::TryCast<UNameProperty>(prop))
			*static_cast<NameString*>(data) = NameString(value);
		else if (UObject::TryCast<UStrProperty>(prop))
			*static_cast<std::string*>(data) = Unescape(value);
		else if (UObject::TryCast<UClassProperty>(prop))
			*static_cast<UObject**>(data) = value == "None" ? nullptr : engine->packages->FindClass(value);
		else if (UObject::TryCast<UObjectProperty>(prop))
		{
			if (value == "None")
				*static_cast<UObject**>(data) = nullptr;
			else if (value.rfind("A:", 0) == 0)
				*static_cast<UObject**>(data) = FindActor(level, NameString(value.substr(2)));
			else
				return false;
		}
		else
			return false;
		return true;
	}

	// "Prop[1].Field" -> the property and the memory of that element
	bool ResolvePath(UActor* actor, const std::string& path, UProperty*& prop, void*& data)
	{
		size_t pos = 0;
		prop = nullptr;
		data = nullptr;
		UStruct* structType = nullptr;
		uint8_t* structData = nullptr;
		while (pos < path.size())
		{
			size_t end = path.find('.', pos);
			if (end == std::string::npos)
				end = path.size();
			std::string segment = path.substr(pos, end - pos);
			int index = 0;
			size_t bracket = segment.find('[');
			if (bracket != std::string::npos)
			{
				index = std::stoi(segment.substr(bracket + 1));
				segment = segment.substr(0, bracket);
			}

			NameString name(segment);
			UProperty* found = nullptr;
			if (!structType)
			{
				found = actor->GetMemberProperty(name);
			}
			else
			{
				for (UField* field = structType->Children; field && !found; field = field->Next)
				{
					UProperty* fieldProp = UObject::TryCast<UProperty>(field);
					if (fieldProp && fieldProp->Name == name)
						found = fieldProp;
				}
			}
			if (!found || index < 0 || index >= found->ArrayDimension)
				return false;

			void* base = structType ? structData + found->DataOffset.DataOffset : actor->PropertyData.Ptr(found);
			prop = found;
			data = found->GetElement(base, index);

			auto structProp = UObject::TryCast<UStructProperty>(found);
			structType = structProp ? structProp->Struct : nullptr;
			structData = static_cast<uint8_t*>(data);
			pos = end + 1;
		}
		return prop != nullptr;
	}
}

void HP2PersistentActors::Save(ULevel* level, const std::string& mapName)
{
	if (!level || mapName.empty())
		return;

	std::string out = "SEPA 1\nMap\t" + mapName + "\n";
	int count = 0;
	for (UActor* actor : level->Actors)
	{
		if (!IsPersistent(actor))
			continue;

		out += "Actor\t" + actor->Name.ToString() + "\t" + actor->Class->Name.ToString() + "\n";
		for (UProperty* prop : actor->PropertyData.Class->Properties)
		{
			if (IsSkipped(prop))
				continue;
			void* base = actor->PropertyData.Ptr(prop);
			for (int i = 0; i < prop->ArrayDimension; i++)
			{
				std::string path = prop->Name.ToString();
				if (prop->ArrayDimension > 1)
					path += "[" + std::to_string(i) + "]";
				WriteValue(out, level, path, prop, prop->GetElement(base, i));
			}
		}
		out += "End\n";
		count++;
	}

	try
	{
		fs::create_directories(engine->packages->GetSaveFolderPath());
		File::write_all_text(GetFileName(mapName).string(), out);
		LogMessage("Saved " + std::to_string(count) + " persistent actors of " + mapName);
	}
	catch (const std::exception& e)
	{
		LogMessage("Could not save the persistent actors of " + mapName + ": " + e.what());
	}
}

void HP2PersistentActors::Load(ULevel* level, const std::string& mapName)
{
	if (level)
		AdoptStrayFile(level, mapName);

	fs::path filename = GetFileName(mapName);
	if (!level || !fs::exists(filename))
		return;

	Array<std::string> lines;
	try
	{
		lines = File::read_all_lines(filename.string());
	}
	catch (const std::exception& e)
	{
		LogMessage("Could not read the persistent actors of " + mapName + ": " + e.what());
		return;
	}
	if (lines.empty() || lines[0].rfind("SEPA 1", 0) != 0)
		return;

	std::set<UActor*> saved;
	UActor* actor = nullptr;
	int applied = 0, failed = 0;
	for (size_t i = 1; i < lines.size(); i++)
	{
		std::string line = lines[i];
		if (!line.empty() && line.back() == '\r')
			line.pop_back();
		size_t tab = line.find('\t');
		std::string key = line.substr(0, tab);
		std::string value = tab != std::string::npos ? line.substr(tab + 1) : std::string();

		if (key == "Actor")
		{
			// Actors spawned during the old visit (e.g. beans from a chest) aren't in the freshly loaded level
			actor = FindActor(level, NameString(value.substr(0, value.find('\t'))));
			if (actor)
				saved.insert(actor);
		}
		else if (key == "End")
		{
			actor = nullptr;
		}
		else if (actor && tab != std::string::npos)
		{
			UProperty* prop;
			void* data;
			try
			{
				if (ResolvePath(actor, key, prop, data) && ReadValue(level, prop, data, value))
					applied++;
				else
					failed++;
			}
			catch (const std::exception&)
			{
				failed++;
			}
		}
	}

	// Persistent actors that are gone from the saved state were destroyed during the earlier visit
	int destroyed = 0;
	Array<UActor*> actors = level->Actors;
	for (UActor* a : actors)
	{
		if (IsPersistent(a) && saved.find(a) == saved.end())
		{
			a->Destroy();
			destroyed++;
		}
	}

	LogMessage("Restored " + std::to_string(saved.size()) + " persistent actors of " + mapName + " (" + std::to_string(applied) + " values, " +
		std::to_string(failed) + " skipped, " + std::to_string(destroyed) + " destroyed)");
}

void HP2PersistentActors::Clear()
{
	fs::path folder = engine->packages->GetSaveFolderPath();
	std::error_code ec;
	if (!fs::exists(folder, ec))
		return;
	for (const auto& entry : fs::directory_iterator(folder, ec))
	{
		std::string name = entry.path().filename().string();
		if (entry.is_regular_file() && name.rfind(FilePrefix, 0) == 0)
			fs::remove(entry.path(), ec);
	}
}

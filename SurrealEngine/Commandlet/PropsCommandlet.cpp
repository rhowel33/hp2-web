
#include "Precomp.h"
#include "PropsCommandlet.h"
#include "DebuggerApp.h"
#include "Engine.h"
#include "Utils/StrTools.h"
#include "Packages/Core/UClass.h"
#include "Packages/Core/Properties/UProperty.h"
#include "Packages/Engine/Actors/UActor.h"
#include "Packages/Engine/Resources/Level/ULevel.h"
#include "Packages/Engine/Resources/Mesh/UMesh.h"
#include "Packages/Engine/Resources/Level/UModel.h"
#include "Packages/Engine/Resources/Level/UPolys.h"
#include "Packages/Engine/Resources/Textures/UTexture.h"
#include "Packages/Engine/Actors/Brush/UBrush.h"
#include "Math/coords.h"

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

	// "props near <x> <y> <z> <radius> [class]": list actors near a point, optionally only those of a class
	if ((words.size() == 5 || words.size() == 6) && words[0] == "near")
	{
		vec3 center((float)std::atof(words[1].c_str()), (float)std::atof(words[2].c_str()), (float)std::atof(words[3].c_str()));
		float radius = (float)std::atof(words[4].c_str());
		int count = 0;
		for (UActor* actor : engine->Level->Actors)
		{
			if (!actor || (words.size() == 6 && !actor->IsA(NameString(words[5]))))
				continue;
			vec3 d = actor->Location() - center;
			float dist = length(d);
			if (dist > radius)
				continue;
			console->WriteOutput(actor->Name.ToString() + " (" + actor->Class->Name.ToString() + ") dist=" + std::to_string((int)dist) +
				" at (" + std::to_string((int)actor->Location().x) + "," + std::to_string((int)actor->Location().y) + "," + std::to_string((int)actor->Location().z) + ")" +
				" draw=" + std::to_string((int)actor->DrawType()) + (actor->bHidden() ? " hidden" : "") + (actor->Mesh() ? " mesh=" + actor->Mesh()->Name.ToString() : std::string()) +
				(actor->Brush() ? " brush" : "") + " state=" + actor->GetStateName().ToString() + console->NewLine());
			count++;
		}
		console->WriteOutput(std::to_string(count) + " actors" + console->NewLine());
		return;
	}

	// "props find <property> <value>": list every actor whose property has that value
	if (words.size() == 3 && words[0] == "find")
	{
		int count = 0;
		for (UActor* actor : engine->Level->Actors)
		{
			if (!actor)
				continue;
			try
			{
				if (StrTools::equals_ignore_case(actor->GetPropertyAsString(words[1]), words[2]))
				{
					console->WriteOutput(actor->Name.ToString() + " (" + actor->Class->Name.ToString() + ") state=" + actor->GetStateName().ToString() + console->NewLine());
					count++;
				}
			}
			catch (const std::exception&)
			{
			}
		}
		console->WriteOutput(std::to_string(count) + " actors" + console->NewLine());
		return;
	}

	// "props line x0 y0 z0 x1 y1 z1": everything a zero-extent line hits (actors and level), closest first. A second list
	// is the level only as a visibility trace (skipping NF_NotVisBlocking geometry).
	if (words.size() == 7 && words[0] == "line")
	{
		vec3 from((float)std::atof(words[1].c_str()), (float)std::atof(words[2].c_str()), (float)std::atof(words[3].c_str()));
		vec3 to((float)std::atof(words[4].c_str()), (float)std::atof(words[5].c_str()), (float)std::atof(words[6].c_str()));
		for (bool visibilityOnly : { false, true })
		{
			console->WriteOutput(std::string(visibilityOnly ? "  level as a visibility trace:" : "  actors and level:") + console->NewLine());
			for (const CollisionHit& hit : engine->Level->Collision.Trace(from, to, 0.0f, 0.0f, !visibilityOnly, true, visibilityOnly))
			{
				vec3 at = from + (to - from) * hit.Fraction;
				std::string what = hit.Actor ? hit.Actor->Name.ToString() + " (" + hit.Actor->Class->Name.ToString() + ") radius=" + std::to_string((int)hit.Actor->CollisionRadius()) +
					" height=" + std::to_string((int)hit.Actor->CollisionHeight()) + " collidetype=" + hit.Actor->GetPropertyAsString("CollideType") + " width=" + hit.Actor->GetPropertyAsString("CollisionWidth") : std::string("level");
				console->WriteOutput("    t=" + std::to_string(hit.Fraction) + " dist=" + std::to_string((int)length(at - from)) + " at (" + std::to_string((int)at.x) + "," + std::to_string((int)at.y) + "," +
					std::to_string((int)at.z) + ") normal=(" + std::to_string(hit.Normal.x).substr(0, 5) + "," + std::to_string(hit.Normal.y).substr(0, 5) + "," + std::to_string(hit.Normal.z).substr(0, 5) + ") " + what + console->NewLine());
			}
		}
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

	// "props <actor> trace <dx> <dy> <dz>": sweep the actor's collision cylinder by that offset and list what it hits
	if (words.size() == 5 && words[1] == "trace")
	{
		vec3 from = found->Location();
		vec3 to = from + vec3((float)std::atof(words[2].c_str()), (float)std::atof(words[3].c_str()), (float)std::atof(words[4].c_str()));
		CollisionHitList hits = found->XLevel()->Collision.Trace(from, to, found->CollisionHeight(), found->CollisionRadius(), true, true, false);
		for (const CollisionHit& hit : hits)
		{
			console->WriteOutput("    t=" + std::to_string(hit.Fraction) + " normal=(" + std::to_string(hit.Normal.x) + "," + std::to_string(hit.Normal.y) + "," + std::to_string(hit.Normal.z) + ") " +
				(hit.Actor ? hit.Actor->Name.ToString() : std::string("world")) + console->NewLine());
		}
		if (hits.empty())
			console->WriteOutput("    no hits" + console->NewLine());
		return;
	}

	// "props <actor> bounds": where a brush actor (a mover) is in the world, the way the collision code places it
	if (words.size() == 2 && words[1] == "bounds")
	{
		UBrush* brush = UObject::TryCast<UBrush>(found);
		UModel* model = found->Brush();
		if (!brush || !model || model->Points.empty())
		{
			console->WriteOutput("    not a brush" + console->NewLine());
			return;
		}
		mat4 rotate = Coords::Rotation(found->Rotation()).ToMatrix();
		vec3 scale = brush->MainScale().Scale;
		vec3 bmin(1e9f), bmax(-1e9f);
		for (const vec3& p : model->Points)
		{
			vec3 world = found->Location() + (rotate * vec4((p - found->PrePivot()) * scale, 1.0f)).xyz();
			bmin = vec3(std::min(bmin.x, world.x), std::min(bmin.y, world.y), std::min(bmin.z, world.z));
			bmax = vec3(std::max(bmax.x, world.x), std::max(bmax.y, world.y), std::max(bmax.z, world.z));
		}
		console->WriteOutput("    from (" + std::to_string((int)bmin.x) + "," + std::to_string((int)bmin.y) + "," + std::to_string((int)bmin.z) + ") to (" +
			std::to_string((int)bmax.x) + "," + std::to_string((int)bmax.y) + "," + std::to_string((int)bmax.z) + ")" + console->NewLine());
		return;
	}

	// "props <actor> polys": a brush actor's polygons in the world, with their normal, poly flags and texture
	if (words.size() == 2 && words[1] == "polys")
	{
		UBrush* brush = UObject::TryCast<UBrush>(found);
		UModel* model = found->Brush();
		if (!brush || !model || !model->Polys)
		{
			console->WriteOutput("    not a brush" + console->NewLine());
			return;
		}
		mat4 rotate = Coords::Rotation(found->Rotation()).ToMatrix();
		vec3 scale = brush->MainScale().Scale;
		for (const Poly& poly : model->Polys->Polys)
		{
			vec3 bmin(1e9f), bmax(-1e9f);
			for (const vec3& p : poly.Vertices)
			{
				vec3 world = found->Location() + (rotate * vec4((p - found->PrePivot()) * scale, 1.0f)).xyz();
				bmin = vec3(std::min(bmin.x, world.x), std::min(bmin.y, world.y), std::min(bmin.z, world.z));
				bmax = vec3(std::max(bmax.x, world.x), std::max(bmax.y, world.y), std::max(bmax.z, world.z));
			}
			vec3 normal = (rotate * vec4(poly.Normal, 0.0f)).xyz();
			char text[256];
			std::snprintf(text, sizeof(text), "    normal (%.2f,%.2f,%.2f) flags 0x%x from (%d,%d,%d) to (%d,%d,%d) ", normal.x, normal.y, normal.z, poly.PolyFlags,
				(int)bmin.x, (int)bmin.y, (int)bmin.z, (int)bmax.x, (int)bmax.y, (int)bmax.z);
			console->WriteOutput(text + (poly.Texture ? poly.Texture->Name.ToString() : std::string("no texture")) + console->NewLine());
		}
		return;
	}

	// "props <actor> set <property> <value>": change a property (Location also moves the actor in the collision system)
	if (words.size() >= 4 && words[1] == "set")
	{
		std::string value = args.substr(args.find(words[2]) + words[2].size() + 1);
		try
		{
			if (words[2] == "Location")
			{
				vec3 loc = found->Location();
				found->SetPropertyFromString("Location", value);
				vec3 newLoc = found->Location();
				found->Location() = loc;
				found->SetLocation(newLoc);
			}
			else
			{
				found->SetPropertyFromString(words[2], value);
			}
			console->WriteOutput("    " + words[2] + " = " + found->GetPropertyAsString(words[2]) + console->NewLine());
		}
		catch (const std::exception& e)
		{
			console->WriteOutput("    " + words[2] + ": " + e.what() + console->NewLine());
		}
		return;
	}

	for (size_t i = 1; i < words.size(); i++)
	{
		try
		{
			// Name[index] prints one element of a static array
			size_t bracket = words[i].find('[');
			if (bracket != std::string::npos)
			{
				UProperty* prop = found->GetMemberProperty(words[i].substr(0, bracket));
				int index = std::atoi(words[i].c_str() + bracket + 1);
				if (index < 0 || index >= prop->ArrayDimension)
					throw std::runtime_error("index out of range");
				uint8_t* data = static_cast<uint8_t*>(found->GetProperty(prop)) + prop->ElementPitch() * index;
				console->WriteOutput("    " + words[i] + " = " + prop->PrintValue(data) + console->NewLine());
				continue;
			}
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
	console->WriteOutput("        props <actor or class name> set <property> <value>" + console->NewLine());
	console->WriteOutput("        props near <x> <y> <z> <radius> [class]" + console->NewLine());
}


#include "Precomp.h"
#include "PropsCommandlet.h"
#include "DebuggerApp.h"
#include "Engine.h"
#include "Utils/StrTools.h"
#include "Packages/Core/UClass.h"
#include "Packages/Core/Properties/UProperty.h"
#include "Packages/Engine/Actors/UActor.h"
#include "Packages/Engine/Actors/Info/ULevelInfo.h"
#include "Packages/Engine/UConsole.h"
#include "Packages/Engine/Resources/Level/ULevel.h"
#include "Packages/Engine/Resources/Mesh/UMesh.h"
#include "Packages/Engine/Resources/Level/UModel.h"
#include "Packages/Engine/Resources/Level/UPolys.h"
#include "Packages/Engine/Resources/Textures/UTexture.h"
#include "Packages/Engine/Actors/Brush/UBrush.h"
#include "Packages/Engine/Actors/Brush/UMover.h"
#include "Collision/TopLevel/CollisionShape.h"
#include "Math/coords.h"
#include "VM/ScriptCall.h"
#include "Packages/Engine/UViewport.h"
#include "Packages/Engine/Actors/Pawn/UPlayerPawn.h"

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

	// "props movers": movers that may misbehave. "points +N" means a box around the brush's Points reaches N units past
	// its stored box (it has points no polygon uses). "climbable N" counts faces with HP2's climbable flag (0x1000), and
	// the blocking volumes listed touch the mover where it starts or at its first key position.
	if (words.size() == 1 && words[0] == "movers")
	{
		int count = 0;
		for (UActor* actor : engine->Level->Actors)
		{
			UMover* mover = UObject::TryCast<UMover>(actor);
			vec3 bmin, bmax;
			if (!mover || !mover->Brush() || !mover->GetBrushWorldBounds(bmin, bmax))
				continue;
			UModel* model = mover->Brush();

			mat4 objectToWorld = mat4::translate(mover->Location()) * Coords::Rotation(mover->Rotation()).ToMatrix() * mat4::scale(mover->MainScale().Scale) * mat4::translate(-mover->PrePivot());
			float overreach = 0.0f;
			for (const vec3& p : model->Points)
			{
				vec3 world = (objectToWorld * vec4(p, 1.0f)).xyz();
				overreach = std::max({ overreach, bmin.x - world.x, bmin.y - world.y, bmin.z - world.z, world.x - bmax.x, world.y - bmax.y, world.z - bmax.z });
			}
			int climbable = 0;
			if (model->Polys)
			{
				for (const Poly& poly : model->Polys->Polys)
				{
					if (poly.PolyFlags & 0x1000)
						climbable++;
				}
			}

			std::string touching;
			if (climbable > 0)
			{
				for (vec3 offset : { vec3(0.0f), mover->KeyPos()[1] - mover->KeyPos()[mover->KeyNum()] })
				{
					for (UActor* other : engine->Level->Actors)
					{
						CollisionShape shape;
						if (!other || other == actor || other->Brush() || !other->bCollideActors() || !(other->bBlockPlayers() || other->bBlockActors()) || !CollisionShape::Get(other, shape))
							continue;
						vec3 center, extents;
						shape.GetBounds(center, extents);
						vec3 omin = center - extents, omax = center + extents;
						vec3 mmin = bmin + offset - 2.0f, mmax = bmax + offset + 2.0f;
						if (omin.x <= mmax.x && omax.x >= mmin.x && omin.y <= mmax.y && omax.y >= mmin.y && omin.z <= mmax.z && omax.z >= mmin.z &&
							touching.find(other->Name.ToString()) == std::string::npos)
							touching += " " + other->Name.ToString() + "(" + other->Class->Name.ToString() + ")";
					}
				}
			}

			if (overreach > 4.0f || !touching.empty())
			{
				console->WriteOutput(actor->Name.ToString() + " (" + actor->Class->Name.ToString() + ") tag=" + actor->Tag().ToString() + " from (" + std::to_string((int)bmin.x) + "," + std::to_string((int)bmin.y) + "," + std::to_string((int)bmin.z) +
					") to (" + std::to_string((int)bmax.x) + "," + std::to_string((int)bmax.y) + "," + std::to_string((int)bmax.z) + ")" + (overreach > 4.0f ? " points +" + std::to_string((int)overreach) : std::string()) +
					(climbable ? " climbable " + std::to_string(climbable) : std::string()) + (touching.empty() ? std::string() : " touching" + touching) + console->NewLine());
				count++;
			}
		}
		console->WriteOutput(std::to_string(count) + " movers listed" + console->NewLine());
		return;
	}

	// "props event <tag>": trigger every actor with that tag, as if the player set off a trigger with that Event
	if (words.size() == 2 && words[0] == "event")
	{
		UActor* player = engine->viewport ? engine->viewport->Actor() : nullptr;
		NameString tag(words[1]);
		int count = 0;
		Array<UActor*> actors = engine->Level->Actors;
		for (UActor* actor : actors)
		{
			if (!actor || actor->bDeleteMe() || actor->Tag() != tag)
				continue;
			CallEvent(actor, "Trigger", { ExpressionValue::ObjectValue(player), ExpressionValue::ObjectValue(player) });
			count++;
		}
		console->WriteOutput("Triggered " + std::to_string(count) + " actors tagged " + words[1] + console->NewLine());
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

	// "props ray <x> <y> <z> <dx> <dy> <dz>": the first level surface a ray from that point along that offset hits
	if (words.size() == 7 && words[0] == "ray")
	{
		vec3 start((float)std::atof(words[1].c_str()), (float)std::atof(words[2].c_str()), (float)std::atof(words[3].c_str()));
		vec3 end = start + vec3((float)std::atof(words[4].c_str()), (float)std::atof(words[5].c_str()), (float)std::atof(words[6].c_str()));
		TraceFlags traceFlags;
		traceFlags.world = true;
		CollisionHit hit = engine->Level->Collision.TraceFirstHit(start, end, nullptr, vec3(0.0f), traceFlags);
		if (!hit.Node)
		{
			console->WriteOutput("    nothing" + console->NewLine());
			return;
		}
		vec3 at = start + (end - start) * hit.Fraction;
		hit.Actor = nullptr;
		const BspSurface* surf = engine->LevelInfo->GetHitSurface(hit, at, 1.0f);
		console->WriteOutput("    hit at (" + std::to_string((int)at.x) + "," + std::to_string((int)at.y) + "," + std::to_string((int)at.z) + ") normal (" +
			std::to_string(hit.Normal.x).substr(0, 5) + "," + std::to_string(hit.Normal.y).substr(0, 5) + "," + std::to_string(hit.Normal.z).substr(0, 5) + ") " +
			(surf ? (surf->Material ? surf->Material->Name.ToString() : std::string("None")) + " flags " + std::to_string(surf->PolyFlags) : std::string("no surface")) + console->NewLine());
		return;
	}

	// "props console <property>...": the game's console object (HP2's HPConsole keeps the vendor bar's mouse position)
	if (words[0] == "console")
	{
		UObject* consoleObject = engine->console;
		for (size_t i = 1; consoleObject && i < words.size(); i++)
		{
			NameString name(words[i]);
			std::string value = consoleObject->HasProperty(name) ? consoleObject->GetPropertyAsString(name) : "(no such property)";
			console->WriteOutput("    " + words[i] + " = " + value + console->NewLine());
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

	// "props <actor> tracetex [dx dy dz]": what Actor.TraceTexture finds 128 units below the actor (the trace harry's
	// footstep and landing sounds use), or along the given offset
	if ((words.size() == 2 || words.size() == 5) && words[1] == "tracetex")
	{
		vec3 start = found->Location();
		vec3 end = start - vec3(0.0f, 0.0f, 128.0f);
		if (words.size() == 5)
			end = start + vec3((float)std::atof(words[2].c_str()), (float)std::atof(words[3].c_str()), (float)std::atof(words[4].c_str()));
		TraceFlags traceFlags;
		traceFlags.world = true;
		CollisionHit hit = found->XLevel()->Collision.TraceFirstHit(start, end, found, vec3(0.0f), traceFlags);
		UModel* model = found->XLevel()->Model;
		int nodeIndex = hit.Node && (!hit.Actor || hit.Actor == found->Level()) && !model->Nodes.empty() ? (int)(hit.Node - &model->Nodes.front()) : -1;
		console->WriteOutput("    hit fraction " + std::to_string(hit.Fraction) + " node " + std::to_string(nodeIndex) + " actor " +
			(hit.Actor ? hit.Actor->Name.ToString() : std::string("None")) + " normal z " + std::to_string(hit.Normal.z) + console->NewLine());

		int flags = 0;
		UTexture* texture = found->TraceTexture(end, start, flags);
		std::string footstep = texture && texture->HasProperty("FootstepSound") ? texture->GetPropertyAsString("FootstepSound") : "-";
		console->WriteOutput("    texture " + (texture ? texture->Name.ToString() : std::string("None")) + " FootstepSound " + footstep +
			" flags " + std::to_string(flags) + console->NewLine());
		return;
	}

	// "props <actor> bounds": where a brush actor (a mover) is in the world, the way the collision code places it
	if (words.size() == 2 && words[1] == "bounds")
	{
		vec3 bmin, bmax;
		if (!found->GetBrushWorldBounds(bmin, bmax))
		{
			console->WriteOutput("    not a brush" + console->NewLine());
			return;
		}
		console->WriteOutput("    from (" + std::to_string((int)bmin.x) + "," + std::to_string((int)bmin.y) + "," + std::to_string((int)bmin.z) + ") to (" +
			std::to_string((int)bmax.x) + "," + std::to_string((int)bmax.y) + "," + std::to_string((int)bmax.z) + ")" + console->NewLine());
		return;
	}

	// "props <mover> sweep <dx> <dy> <dz>": what HP2's mover sweep along that move runs into (every hit, and the one
	// that stops it)
	if (words.size() == 5 && words[1] == "sweep")
	{
		vec3 delta((float)std::atof(words[2].c_str()), (float)std::atof(words[3].c_str()), (float)std::atof(words[4].c_str()));
		vec3 bmin, bmax;
		if (!found->GetBrushWorldBounds(bmin, bmax))
		{
			console->WriteOutput("    not a brush" + console->NewLine());
			return;
		}
		vec3 center = (bmin + bmax) * 0.5f;
		vec3 extent = (bmax - bmin) * 0.5f - 0.51f;
		auto hitText = [&](const CollisionHit& hit)
		{
			char text[200];
			std::snprintf(text, sizeof(text), "t=%f normal=(%.3f,%.3f,%.3f) ", hit.Fraction, hit.Normal.x, hit.Normal.y, hit.Normal.z);
			std::string bounds;
			CollisionShape shape;
			if (hit.Actor && !hit.Actor->Brush() && CollisionShape::Get(hit.Actor, shape))
			{
				vec3 c, e;
				shape.GetBounds(c, e);
				bounds = " bounds (" + std::to_string((int)(c.x - e.x)) + "," + std::to_string((int)(c.y - e.y)) + "," + std::to_string((int)(c.z - e.z)) + ")-(" +
					std::to_string((int)(c.x + e.x)) + "," + std::to_string((int)(c.y + e.y)) + "," + std::to_string((int)(c.z + e.z)) + ")";
			}
			std::string level = "level";
			UModel* model = found->XLevel()->Model;
			if (!hit.Actor && hit.Node && !model->Nodes.empty() && hit.Node >= &model->Nodes.front() && hit.Node <= &model->Nodes.back())
			{
				// The node the trace reports, its plane and surface
				const BspNode& node = *hit.Node;
				char planeText[160];
				std::snprintf(planeText, sizeof(planeText), " node %d plane (%.2f,%.2f,%.2f,%.1f)", (int)(hit.Node - &model->Nodes.front()), node.PlaneX, node.PlaneY, node.PlaneZ, node.PlaneW);
				level += planeText;
				if (node.Surf >= 0 && node.Surf < (int)model->Surfaces.size())
				{
					const BspSurface& surf = model->Surfaces[node.Surf];
					level += " surf " + std::to_string(node.Surf) + " flags " + std::to_string(surf.PolyFlags);
				}
				if (node.CollisionBound >= 0 && node.CollisionBound < (int)model->LeafHulls.size())
				{
					// The leaf's collision hull: its planes, then its bounding box
					const int32_t* hull = &model->LeafHulls[node.CollisionBound];
					int count = 0;
					while (hull[count] >= 0)
						count++;
					const vec3* hullBox = (const vec3*)&hull[count + 1];
					level += " hull " + std::to_string(count) + " planes box (" + std::to_string((int)hullBox[0].x) + "," + std::to_string((int)hullBox[0].y) + "," + std::to_string((int)hullBox[0].z) + ")-(" +
						std::to_string((int)hullBox[1].x) + "," + std::to_string((int)hullBox[1].y) + "," + std::to_string((int)hullBox[1].z) + ")";
				}
				if (node.NumVertices > 0)
				{
					vec3 pmin(1e9f), pmax(-1e9f);
					for (int i = 0; i < node.NumVertices; i++)
					{
						vec3 p = model->Points[model->Vertices[node.VertPool + i].Vertex];
						pmin = vec3(std::min(pmin.x, p.x), std::min(pmin.y, p.y), std::min(pmin.z, p.z));
						pmax = vec3(std::max(pmax.x, p.x), std::max(pmax.y, p.y), std::max(pmax.z, p.z));
					}
					level += " poly (" + std::to_string((int)pmin.x) + "," + std::to_string((int)pmin.y) + "," + std::to_string((int)pmin.z) + ")-(" +
						std::to_string((int)pmax.x) + "," + std::to_string((int)pmax.y) + "," + std::to_string((int)pmax.z) + ")";
				}
			}
			return text + (hit.Actor ? hit.Actor->Name.ToString() + " (" + hit.Actor->Class->Name.ToString() + ")" + (found->IsBlockedByHP2(hit.Actor) ? " blocks" : " passes") + bounds : level);
		};
		console->WriteOutput("    box centre " + std::to_string((int)center.x) + "," + std::to_string((int)center.y) + "," + std::to_string((int)center.z) + " extent " +
			std::to_string(extent.x) + "," + std::to_string(extent.y) + "," + std::to_string(extent.z) + console->NewLine());
		for (const CollisionHit& hit : found->XLevel()->Collision.Trace(center, center + delta, extent.z, std::max(extent.x, extent.y), found->bCollideActors(), found->bCollideWorld(), false))
			console->WriteOutput("    " + hitText(hit) + console->NewLine());
		CollisionHit stop = found->SweepHP2Mover(delta);
		console->WriteOutput("    stops at " + (stop.Fraction < 1.0f ? hitText(stop) : std::string("nothing")) + console->NewLine());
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

	// "props <mover> encroach [dx dy dz]": the actors the mover's brush overlaps (after an optional offset), and which block it
	if ((words.size() == 2 || words.size() == 5) && words[1] == "encroach")
	{
		vec3 offset(0.0f);
		if (words.size() == 5)
			offset = vec3((float)std::atof(words[2].c_str()), (float)std::atof(words[3].c_str()), (float)std::atof(words[4].c_str()));
		vec3 location = found->Location();
		found->Location() = location + offset;
		Array<UActor*> actors = engine->Level->Collision.EncroachingActors(found);
		found->Location() = location;
		for (UActor* actor : actors)
			console->WriteOutput("    " + actor->Name.ToString() + " (" + actor->Class->Name.ToString() + ")" + (found->IsBlockedByHP2(actor) ? " blocks" : " passes") + console->NewLine());
		console->WriteOutput("    " + std::to_string(actors.size()) + " actors" + console->NewLine());
		return;
	}

	// "props <actor> setbase <other|None>": SetBase, which keeps the bases' lists of based actors in step
	if (words.size() == 3 && words[1] == "setbase")
	{
		UActor* newBase = nullptr;
		if (words[2] != "None")
		{
			for (UActor* actor : engine->Level->Actors)
			{
				if (actor && actor->Name == NameString(words[2]))
					newBase = actor;
			}
			if (!newBase)
			{
				console->WriteOutput("No actor named " + words[2] + console->NewLine());
				return;
			}
		}
		found->SetBase(newBase, false);
		console->WriteOutput("    Base = " + found->GetPropertyAsString("Base") + console->NewLine());
		return;
	}

	// "props <actor> call <function> [actor...]": call a script function or event on the actor. The named actors are passed
	// as the first parameters (e.g. "props GridMover2 call Bump harry0"), every other parameter is zero/None.
	if (words.size() >= 3 && words[1] == "call")
	{
		try
		{
			Array<ExpressionValue> args;
			for (size_t i = 3; i < words.size(); i++)
			{
				UActor* arg = nullptr;
				for (UActor* actor : engine->Level->Actors)
				{
					if (actor && actor->Name == NameString(words[i]))
						arg = actor;
				}
				args.push_back(ExpressionValue::ObjectValue(arg));
			}
			CallEvent(found, NameString(words[2]), args);
			console->WriteOutput("    called " + words[2] + ", state=" + found->GetStateName().ToString() + console->NewLine());
		}
		catch (const std::exception& e)
		{
			console->WriteOutput("    " + words[2] + ": " + e.what() + console->NewLine());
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

#include "Precomp.h"
#include "LedgesCommandlet.h"
#include "DebuggerApp.h"
#include "Engine.h"
#include "Math/coords.h"
#include "Packages/Engine/Actors/UActor.h"
#include "Packages/Engine/Resources/Level/ULevel.h"
#include "Packages/Engine/Resources/Level/UModel.h"
#include "Packages/Engine/Actors/Pawn/UPlayerPawn.h"
#include "Packages/Engine/UViewport.h"

LedgesCommandlet::LedgesCommandlet()
{
	SetLongFormName("ledges");
	SetShortDescription("List spots near the player where HP2's climbing would find a ledge");
}

void LedgesCommandlet::OnCommand(DebuggerApp* console, const std::string& args)
{
	UPawn* pawn = engine ? engine->viewport->Actor() : nullptr;
	if (!pawn)
	{
		console->WriteOutput("No player pawn" + console->NewLine());
		return;
	}

	// "ledges [range] [all]": all also lists ledges on surfaces that aren't flagged climbable, with their flags
	bool all = args.find("all") != std::string::npos;
	float range = args.empty() || args[0] == 'a' ? 1000.0f : (float)std::atof(args.c_str());
	float radius = pawn->CollisionRadius();
	float height = pawn->CollisionHeight();
	vec3 origin = pawn->Location();

	// "ledges polys x0 y0 z0 x1 y1 z1": the level's BSP polygons inside a box
	if (args.rfind("polys", 0) == 0)
	{
		vec3 boxMin, boxMax;
		if (std::sscanf(args.c_str() + 5, "%f %f %f %f %f %f", &boxMin.x, &boxMin.y, &boxMin.z, &boxMax.x, &boxMax.y, &boxMax.z) != 6)
		{
			console->WriteOutput("usage: ledges polys x0 y0 z0 x1 y1 z1" + console->NewLine());
			return;
		}
		UModel* model = pawn->XLevel()->Model;
		auto num = [](float f) { return std::to_string((int)std::round(f)); };
		int count = 0;
		for (size_t i = 0; i < model->Nodes.size() && count < 300; i++)
		{
			const BspNode& node = model->Nodes[i];
			if (node.NumVertices == 0)
				continue;
			vec3 bmin(1e9f), bmax(-1e9f);
			for (int v = 0; v < node.NumVertices; v++)
			{
				vec3 pt = model->Points[model->Vertices[node.VertPool + v].Vertex];
				bmin = vec3(std::min(bmin.x, pt.x), std::min(bmin.y, pt.y), std::min(bmin.z, pt.z));
				bmax = vec3(std::max(bmax.x, pt.x), std::max(bmax.y, pt.y), std::max(bmax.z, pt.z));
			}
			if (bmax.x < boxMin.x || bmin.x > boxMax.x || bmax.y < boxMin.y || bmin.y > boxMax.y || bmax.z < boxMin.z || bmin.z > boxMax.z)
				continue;
			uint32_t flags = node.Surf >= 0 && node.Surf < (int)model->Surfaces.size() ? model->Surfaces[node.Surf].PolyFlags : 0;
			console->WriteOutput("node " + std::to_string(i) + " surf " + std::to_string(node.Surf) + " flags " + std::to_string(flags) + " nodeflags " + std::to_string(node.NodeFlags) +
				" normal (" + std::to_string(node.PlaneX) + "," + std::to_string(node.PlaneY) + "," + std::to_string(node.PlaneZ) + ") from (" + num(bmin.x) + "," + num(bmin.y) + "," + num(bmin.z) +
				") to (" + num(bmax.x) + "," + num(bmax.y) + "," + num(bmax.z) + ")" + console->NewLine());
			count++;
		}
		console->WriteOutput(std::to_string(count) + " polygons" + console->NewLine());
		return;
	}

	// "ledges probe [yaw]": run the mount check on the wall straight ahead of the player (or in the given yaw) and say how far it gets
	if (args.find("probe") != std::string::npos)
	{
		Rotator facing = pawn->Rotation();
		size_t yawPos = args.find_first_of("-0123456789", args.find("probe"));
		if (yawPos != std::string::npos)
			facing = Rotator(0, std::atoi(args.c_str() + yawPos), 0);
		vec3 forward, right, up;
		Coords::Rotation(facing).GetAxes(forward, right, up);
		forward.z = 0.0f;
		forward = normalize(forward);
		CollisionHitList wallHits = pawn->XLevel()->Collision.Trace(origin, origin + forward * 64.0f, height, radius, false, true, false);
		CollisionHit wall = wallHits.empty() ? CollisionHit() : wallHits.front();
		if (wall.Fraction >= 1.0f)
		{
			console->WriteOutput("No wall ahead" + console->NewLine());
			return;
		}
		vec3 at = origin + forward * (64.0f * std::max(wall.Fraction - 0.02f, 0.0f));
		std::string debug;
		UModel* model = wall.Actor ? wall.Actor->Brush() : pawn->XLevel()->Model;
		if (model && wall.Node)
		{
			auto num = [](float f) { return std::to_string(f); };
			auto surfFlags = [&](const BspNode& n) { return n.Surf >= 0 && n.Surf < (int)model->Surfaces.size() ? model->Surfaces[n.Surf].PolyFlags : 0; };
			vec3 contact = origin + forward * (64.0f * wall.Fraction);
			debug += "hit node " + std::to_string(wall.Node - model->Nodes.data()) + " surf " + std::to_string(wall.Node->Surf) + " flags " + std::to_string(surfFlags(*wall.Node)) +
				" normal (" + num(wall.Normal.x) + "," + num(wall.Normal.y) + "," + num(wall.Normal.z) + ")\n";
			if (wall.Node->CollisionBound >= 0)
			{
				const int32_t* hull = &model->LeafHulls[wall.Node->CollisionBound];
				for (int i = 0; hull[i] >= 0; i++)
				{
					int index = hull[i] & ~0x4000'0000;
					bool flip = (hull[i] & 0x4000'0000) != 0;
					const BspNode& p = model->Nodes[index];
					float sign = flip ? -1.0f : 1.0f;
					vec3 n(p.PlaneX * sign, p.PlaneY * sign, p.PlaneZ * sign);
					float w = p.PlaneW * sign;
					float support = std::abs(n.x) * radius + std::abs(n.y) * radius + std::abs(n.z) * height;
					float dist = dot(n, contact) - w - support;
					debug += "  plane node " + std::to_string(index) + (flip ? " flip" : "") + " (" + num(n.x) + "," + num(n.y) + "," + num(n.z) + "," + num(w) + ") dist " + num(dist) +
						" surf " + std::to_string(p.Surf) + " flags " + std::to_string(surfFlags(p)) + "\n";
				}
			}

			// The polygons on the plane that was hit, near the player
			vec3 hitN = wall.Normal;
			float hitW = dot(hitN, contact - hitN * radius);
			for (size_t i = 0; i < model->Nodes.size(); i++)
			{
				const BspNode& node = model->Nodes[i];
				vec3 n(node.PlaneX, node.PlaneY, node.PlaneZ);
				if (node.NumVertices == 0 || std::abs(std::abs(dot(n, hitN)) - 1.0f) > 0.001f || std::abs(std::abs(node.PlaneW) - std::abs(hitW)) > 2.0f)
					continue;
				vec3 bmin(1e9f), bmax(-1e9f);
				for (int v = 0; v < node.NumVertices; v++)
				{
					vec3 pt = model->Points[model->Vertices[node.VertPool + v].Vertex];
					bmin = vec3(std::min(bmin.x, pt.x), std::min(bmin.y, pt.y), std::min(bmin.z, pt.z));
					bmax = vec3(std::max(bmax.x, pt.x), std::max(bmax.y, pt.y), std::max(bmax.z, pt.z));
				}
				if (bmax.x < contact.x - 256.0f || bmin.x > contact.x + 256.0f || bmax.y < contact.y - 256.0f || bmin.y > contact.y + 256.0f || bmax.z < contact.z - 256.0f || bmin.z > contact.z + 256.0f)
					continue;
				debug += "  polygon node " + std::to_string(i) + " surf " + std::to_string(node.Surf) + " flags " + std::to_string(surfFlags(node)) + " normal (" + num(n.x) + "," + num(n.y) + "," + num(n.z) +
					") from (" + num(bmin.x) + "," + num(bmin.y) + "," + num(bmin.z) + ") to (" + num(bmax.x) + "," + num(bmax.y) + "," + num(bmax.z) + ")\n";
			}
			debug += "contact (" + num(contact.x) + "," + num(contact.y) + "," + num(contact.z) + ") radius " + num(radius) + " height " + num(height) + " step " + num(pawn->MaxStepHeight()) + "\n";
		}
		vec3 delta;
		bool ok = pawn->FindHP2Mount(pawn, at, facing, wall, delta, false, &debug);
		console->WriteOutput(debug + (ok ? "climbable, delta z " + std::to_string(delta.z) : std::string("not climbable")) + console->NewLine());
		return;
	}

	// "ledges [range] surfaces": BSP polygons flagged climbable (poly flag 0x1000) near the player
	if (args.find("surfaces") != std::string::npos)
	{
		UModel* model = pawn->XLevel()->Model;
		int count = 0;
		for (size_t i = 0; i < model->Nodes.size() && count < 200; i++)
		{
			const BspNode& node = model->Nodes[i];
			if (node.NumVertices == 0 || node.Surf < 0 || node.Surf >= (int)model->Surfaces.size())
				continue;
			uint32_t flags = model->Surfaces[node.Surf].PolyFlags;
			if ((flags & 0x1000) == 0)
				continue;
			vec3 center(0.0f);
			for (int v = 0; v < node.NumVertices; v++)
				center += model->Points[model->Vertices[node.VertPool + v].Vertex];
			center *= 1.0f / node.NumVertices;
			if (length(center - origin) > range)
				continue;
			console->WriteOutput("node " + std::to_string(i) + " surf " + std::to_string(node.Surf) + " center (" + std::to_string((int)center.x) + "," + std::to_string((int)center.y) + "," + std::to_string((int)center.z) +
				") normal (" + std::to_string(node.PlaneX) + "," + std::to_string(node.PlaneY) + "," + std::to_string(node.PlaneZ) + ") flags " + std::to_string(flags) + console->NewLine());
			count++;
		}
		console->WriteOutput(std::to_string(count) + " climbable polygons" + console->NewLine());
		return;
	}
	auto firstHit = [&](const vec3& from, const vec3& to) -> CollisionHit
	{
		CollisionHitList hits = pawn->XLevel()->Collision.Trace(from, to, height, radius, false, true, false);
		return hits.empty() ? CollisionHit() : hits.front();
	};

	// Stand on the floor at points of a grid, walk a little in 8 directions and see if the wall that stops us is climbable
	int found = 0;
	for (float y = -range; y <= range && found < 200; y += 64.0f)
	{
		for (float x = -range; x <= range && found < 200; x += 64.0f)
		{
			vec3 high = origin + vec3(x, y, 256.0f);
			vec3 low = origin + vec3(x, y, -512.0f);
			CollisionHit floor = firstHit(high, low);
			if (floor.Fraction >= 1.0f || floor.Fraction <= 0.0f || floor.Normal.z < 0.7f)
				continue;
			vec3 start = high + (low - high) * floor.Fraction + vec3(0.0f, 0.0f, 1.0f);

			for (int dir = 0; dir < 8; dir++)
			{
				float angle = dir * 3.14159265f / 4.0f;
				vec3 forward(std::cos(angle), std::sin(angle), 0.0f);
				vec3 end = start + forward * 64.0f;
				CollisionHit wall = firstHit(start, end);
				if (wall.Fraction >= 1.0f || wall.Normal.z >= 0.2f || wall.Normal.z <= -0.2f)
					continue;

				// Something in front of the wall (a statue, a BlockPlayer) would stop the player first
				CollisionHitList blockers = pawn->XLevel()->Collision.Trace(start, end, height, radius, true, false, false);
				bool blocked = false;
				for (const CollisionHit& hit : blockers)
				{
					if (hit.Actor && hit.Actor != pawn && hit.Fraction <= wall.Fraction && (hit.Actor->bBlockPlayers() || hit.Actor->Brush()))
						blocked = true;
				}
				if (blocked)
					continue;
				vec3 at = start + (end - start) * std::max(wall.Fraction - 0.02f, 0.0f);
				vec3 delta;
				Rotator facing(0, (int)(std::atan2(-wall.Normal.y, -wall.Normal.x) * 32768.0f / 3.14159265f), 0);
				if (pawn->FindHP2Mount(pawn, at, facing, wall, delta, all))
				{
					int yaw = (int)(std::atan2(-wall.Normal.y, -wall.Normal.x) * 32768.0f / 3.14159265f) & 0xffff;
					console->WriteOutput("Location=(X=" + std::to_string(at.x) + ",Y=" + std::to_string(at.y) + ",Z=" + std::to_string(at.z) +
						") Yaw=" + std::to_string(yaw) + " climb=" + std::to_string(delta.z) + " flags=" + std::to_string(pawn->GetHitSurfaceFlags(wall, at, std::max(radius, height))) + " node=" + std::to_string(wall.Node ? (int)(wall.Node - &pawn->XLevel()->Model->Nodes.front()) : -1) + " normal=(" + std::to_string(wall.Normal.x) + "," + std::to_string(wall.Normal.y) + "," + std::to_string(wall.Normal.z) + ")" + console->NewLine());
					found++;
					break;
				}
			}
		}
	}
	console->WriteOutput(std::to_string(found) + " ledges" + console->NewLine());
}

void LedgesCommandlet::OnPrintHelp(DebuggerApp* console)
{
	console->WriteOutput("Syntax: ledges [range]" + console->NewLine());
}

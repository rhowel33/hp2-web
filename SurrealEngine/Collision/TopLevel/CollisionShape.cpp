
#include "Precomp.h"
#include "CollisionShape.h"
#include "Packages/Engine/Actors/UActor.h"
#include "Math/coords.h"
#include "Engine.h"

namespace
{
	// Actor.ECollideType in HP2
	enum ECollideType : uint8_t
	{
		CT_AlignedCylinder,       // Vertical cylinder; CollisionWidth moves it up or down
		CT_OrientedCylinder,      // Cylinder turned with the actor
		CT_Box,                   // Box turned with the actor: CollisionRadius X, CollisionWidth (or the radius) Y, CollisionHeight Z
		CT_Shape,                 // From the brush or mesh (brushes collide through their model already)
		CT_AlignedOvalCylinder,   // Vertical elliptic cylinder: CollisionWidth along X, CollisionRadius along Y
		CT_OrientedOvalCylinder   // As above, turned with the actor
	};
}

bool CollisionShape::Get(UActor* actor, CollisionShape& shape)
{
	if (!engine->LaunchInfo.IsHarryPotter2() || actor->Brush())
		return false;

	// Actor properties have the same offset in every actor class
	static PropertyDataOffset typeOffset = actor->GetPropertyDataOffset("CollideType");
	static PropertyDataOffset widthOffset = actor->GetPropertyDataOffset("CollisionWidth");
	if (typeOffset.DataOffset == ~(size_t)0 || widthOffset.DataOffset == ~(size_t)0)
		return false;

	uint8_t type = actor->Value<uint8_t>(typeOffset);
	double width = actor->Value<float>(widthOffset);
	double radius = actor->CollisionRadius();
	double height = actor->CollisionHeight();
	shape.Center = to_dvec3(actor->Location());

	bool oriented = false;
	switch (type)
	{
	default:
	case CT_Shape:
		return false;
	case CT_AlignedCylinder:
		if (width == 0.0)
			return false;
		shape.Type = OvalCylinder;
		shape.Extents = dvec3(radius, radius, height);
		shape.Center.z += width;
		break;
	case CT_OrientedCylinder:
		shape.Type = OvalCylinder;
		shape.Extents = dvec3(radius, radius, height);
		oriented = true;
		break;
	case CT_Box:
		// UBox::GetCollisionExtent: without a CollisionWidth the box is as wide as it is deep (many cutscene volumes)
		shape.Type = Box;
		shape.Extents = dvec3(radius, width != 0.0 ? width : radius, height);
		oriented = true;
		break;
	case CT_AlignedOvalCylinder:
		shape.Type = OvalCylinder;
		shape.Extents = dvec3(width, radius, height);
		break;
	case CT_OrientedOvalCylinder:
		shape.Type = OvalCylinder;
		shape.Extents = dvec3(width, radius, height);
		oriented = true;
		break;
	}

	if (oriented)
	{
		vec3 x, y, z;
		Coords::Rotation(actor->Rotation()).GetAxes(x, y, z);
		shape.Axes[0] = normalize(to_dvec3(x));
		shape.Axes[1] = normalize(to_dvec3(y));
		shape.Axes[2] = normalize(to_dvec3(z));
	}
	else
	{
		shape.Axes[0] = dvec3(1.0, 0.0, 0.0);
		shape.Axes[1] = dvec3(0.0, 1.0, 0.0);
		shape.Axes[2] = dvec3(0.0, 0.0, 1.0);
	}
	return true;
}

vec3 CollisionShape::GetCylinderOffset(UActor* actor)
{
	CollisionShape shape;
	if (Get(actor, shape) && shape.Type == OvalCylinder && shape.Axes[2].z == 1.0 && shape.Extents.x == shape.Extents.y)
		return vec3(shape.Center - to_dvec3(actor->Location()));
	return vec3(0.0f);
}

void CollisionShape::GetBounds(vec3& center, vec3& extents) const
{
	// Actors aren't put back into the collision buckets when only their rotation changes, so the horizontal size
	// is made to fit every yaw
	center = vec3(Center);
	dvec3 e(0.0);
	for (int i = 0; i < 3; i++)
	{
		double horizontal = std::sqrt(Axes[i].x * Axes[i].x + Axes[i].y * Axes[i].y) * Extents[i];
		e.x += horizontal * horizontal;
		e.z += std::abs(Axes[i].z) * Extents[i];
	}
	e.x = std::sqrt(e.x);
	e.y = e.x;
	extents = vec3(e) + 0.1f;
}

dvec3 CollisionShape::CylinderExtentsLocal(double height, double radius) const
{
	dvec3 e;
	for (int i = 0; i < 3; i++)
	{
		const dvec3& a = Axes[i];
		e[i] = radius * std::sqrt(a.x * a.x + a.y * a.y) + height * std::abs(a.z);
	}
	return e;
}

double CollisionShape::Trace(const dvec3& origin, const dvec3& dirNormalized, double tmin, double tmax, double height, double radius, vec3& normal) const
{
	dvec3 o = ToLocal(origin);
	dvec3 d = DirToLocal(dirNormalized);
	dvec3 e = Extents + CylinderExtentsLocal(height, radius);
	const double inf = std::numeric_limits<double>::infinity();

	if (Type == Box)
	{
		// Already inside: only stop movement that goes deeper through the nearest face
		if (std::abs(o.x) < e.x && std::abs(o.y) < e.y && std::abs(o.z) < e.z)
		{
			int axis = 0;
			double best = inf;
			for (int i = 0; i < 3; i++)
			{
				double depth = e[i] - std::abs(o[i]);
				if (depth < best)
				{
					best = depth;
					axis = i;
				}
			}
			dvec3 n(0.0);
			n[axis] = o[axis] >= 0.0 ? 1.0 : -1.0;
			if (dot(d, n) >= -0.0001)
				return tmax;
			normal = vec3(DirToWorld(n));
			return std::max(tmin, 0.0);
		}

		// Slabs
		double tEnter = -inf, tExit = inf;
		int enterAxis = -1;
		for (int i = 0; i < 3; i++)
		{
			if (std::abs(d[i]) < 1e-12)
			{
				if (std::abs(o[i]) >= e[i])
					return tmax;
				continue;
			}
			double t0 = (-e[i] - o[i]) / d[i];
			double t1 = (e[i] - o[i]) / d[i];
			if (t0 > t1)
				std::swap(t0, t1);
			if (t0 > tEnter)
			{
				tEnter = t0;
				enterAxis = i;
			}
			tExit = std::min(tExit, t1);
		}
		if (enterAxis < 0 || tEnter > tExit || tExit <= 0.0)
			return tmax;
		tEnter = std::max(tEnter, 0.0);
		if (tEnter < tmin || tEnter >= tmax)
			return tmax;

		dvec3 n(0.0);
		n[enterAxis] = d[enterAxis] > 0.0 ? -1.0 : 1.0;
		normal = vec3(DirToWorld(n));
		return tEnter;
	}
	else // OvalCylinder
	{
		// Scale X and Y so the (grown) ellipse becomes the unit circle. The ray parameter t stays the same.
		double ox = o.x / e.x, oy = o.y / e.y;
		double dx = d.x / e.x, dy = d.y / e.y;
		double c = ox * ox + oy * oy - 1.0;

		auto sideNormal = [&](double px, double py) -> dvec3
		{
			dvec3 n(px / (e.x * e.x), py / (e.y * e.y), 0.0);
			double len = std::sqrt(n.x * n.x + n.y * n.y);
			return len > 1e-12 ? n / len : dvec3(1.0, 0.0, 0.0);
		};

		if (c < 0.0 && std::abs(o.z) < e.z)
		{
			double radialDepth = (1.0 - std::sqrt(ox * ox + oy * oy)) * std::min(e.x, e.y);
			double verticalDepth = e.z - std::abs(o.z);
			dvec3 n = verticalDepth <= radialDepth ? dvec3(0.0, 0.0, o.z >= 0.0 ? 1.0 : -1.0) : sideNormal(o.x, o.y);
			if (dot(d, n) >= -0.0001)
				return tmax;
			normal = vec3(DirToWorld(n));
			return std::max(tmin, 0.0);
		}

		double tz0, tz1;
		if (std::abs(d.z) < 1e-12)
		{
			if (std::abs(o.z) >= e.z)
				return tmax;
			tz0 = -inf;
			tz1 = inf;
		}
		else
		{
			tz0 = (-e.z - o.z) / d.z;
			tz1 = (e.z - o.z) / d.z;
			if (tz0 > tz1)
				std::swap(tz0, tz1);
		}

		double tr0, tr1;
		double a = dx * dx + dy * dy;
		if (a < 1e-18)
		{
			if (c >= 0.0)
				return tmax;
			tr0 = -inf;
			tr1 = inf;
		}
		else
		{
			double b = 2.0 * (ox * dx + oy * dy);
			double discriminant = b * b - 4.0 * a * c;
			if (discriminant <= 0.0)
				return tmax;
			double s = std::sqrt(discriminant);
			tr0 = (-b - s) / (2.0 * a);
			tr1 = (-b + s) / (2.0 * a);
		}

		double tEnter = std::max(tz0, tr0);
		double tExit = std::min(tz1, tr1);
		if (tEnter > tExit || tExit <= 0.0)
			return tmax;
		tEnter = std::max(tEnter, 0.0);
		if (tEnter < tmin || tEnter >= tmax)
			return tmax;

		dvec3 n;
		if (tz0 >= tr0)
			n = dvec3(0.0, 0.0, d.z > 0.0 ? -1.0 : 1.0);
		else
			n = sideNormal(o.x + d.x * tEnter, o.y + d.y * tEnter);
		normal = vec3(DirToWorld(n));
		return tEnter;
	}
}

bool CollisionShape::SweepBox(const dvec3& start, const dvec3& delta, const dvec3& extent, double& time, vec3& normal) const
{
	// In the shape's frame the swept box is the local box around it
	dvec3 o = ToLocal(start);
	dvec3 d = DirToLocal(delta);
	dvec3 e = Extents;
	for (int i = 0; i < 3; i++)
		e[i] += std::abs(Axes[i].x) * extent.x + std::abs(Axes[i].y) * extent.y + std::abs(Axes[i].z) * extent.z;

	// How far a box at p is inside: the shortest way out, along axis. Less than 0.003 counts as outside.
	const double touching = 0.003;
	auto depth = [&](const dvec3& p, int& axis) -> double
	{
		double best = std::numeric_limits<double>::infinity();
		for (int i = 0; i < 3; i++)
		{
			double inside = e[i] - std::abs(p[i]);
			if (inside < best)
			{
				best = inside;
				axis = i;
			}
		}
		return best;
	};

	int startAxis = 0, endAxis = 0;
	double startDepth = depth(o, startAxis);
	if (startDepth > touching)
	{
		double endDepth = depth(o + d, endAxis);
		if (endDepth <= touching || endDepth <= startDepth)
			return false;
		dvec3 n(0.0);
		n[startAxis] = o[startAxis] >= 0.0 ? 1.0 : -1.0;
		normal = vec3(DirToWorld(n));
		time = 0.0;
		return true;
	}

	// Otherwise the first face it reaches from outside (or from touching it), where the box is within the other faces
	bool hit = false;
	time = 1.0;
	for (int i = 0; i < 3; i++)
	{
		for (double side : { -1.0, 1.0 })
		{
			double outside = side * o[i] - e[i];
			double speed = -side * d[i];
			if (outside <= -touching || speed <= 0.0 || std::max(outside, 0.0) >= speed * time)
				continue;
			double t = std::max(outside / speed, 0.0);
			dvec3 p = o + d * t;
			bool within = true;
			for (int j = 0; j < 3; j++)
			{
				if (j != i && std::abs(p[j]) >= e[j])
					within = false;
			}
			if (!within)
				continue;
			dvec3 n(0.0);
			n[i] = side;
			normal = vec3(DirToWorld(n));
			time = t;
			hit = true;
		}
	}
	return hit;
}

bool CollisionShape::OverlapsCylinder(const dvec3& center, double height, double radius) const
{
	dvec3 o = ToLocal(center);
	dvec3 e = Extents + CylinderExtentsLocal(height, radius);
	if (Type == Box)
		return std::abs(o.x) < e.x && std::abs(o.y) < e.y && std::abs(o.z) < e.z;

	double ox = o.x / e.x, oy = o.y / e.y;
	return std::abs(o.z) < e.z && ox * ox + oy * oy < 1.0;
}

bool CollisionShape::OverlapsSphere(const dvec3& center, double radius) const
{
	dvec3 o = ToLocal(center);
	if (Type == Box)
	{
		dvec3 closest(clamp(o.x, -Extents.x, Extents.x), clamp(o.y, -Extents.y, Extents.y), clamp(o.z, -Extents.z, Extents.z));
		dvec3 delta = o - closest;
		return dot(delta, delta) <= radius * radius;
	}

	double ox = o.x / (Extents.x + radius), oy = o.y / (Extents.y + radius);
	return std::abs(o.z) < Extents.z + radius && ox * ox + oy * oy < 1.0;
}

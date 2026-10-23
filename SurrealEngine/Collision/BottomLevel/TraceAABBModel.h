#pragma once

#include "Packages/Engine/Resources/Level/ULevel.h"

// The box swept or tested against a model: its half edges in the model's space. They lie along the model's axes, unless
// the box is turned in that space: a pawn's box stays along the world axes while it is traced in a turned mover's own space.
struct ModelBox
{
	ModelBox(const dvec3& extents)
	{
		for (int i = 0; i < 3; i++)
		{
			Directions[i] = dvec3(i == 0 ? 1.0 : 0.0, i == 1 ? 1.0 : 0.0, i == 2 ? 1.0 : 0.0);
			HalfEdges[i] = Directions[i] * extents[i];
		}
	}

	// axes: where a unit step along each of the box's own axes goes in the model's space
	ModelBox(const dvec3& extents, const dvec3 axes[3])
	{
		for (int i = 0; i < 3; i++)
		{
			HalfEdges[i] = axes[i] * extents[i];
			Directions[i] = normalize(axes[i]);
			for (int j = 0; j < 3; j++)
			{
				if (j != i && std::abs(axes[i][j]) > 1e-6)
					Turned = true;
			}
		}
	}

	// How far the box reaches from its center along a plane normal
	double Support(const dvec3& normal) const
	{
		return std::abs(dot(normal, HalfEdges[0])) + std::abs(dot(normal, HalfEdges[1])) + std::abs(dot(normal, HalfEdges[2]));
	}

	// Half the size of the axis aligned box around it
	dvec3 Extents() const
	{
		dvec3 e(0.0);
		for (const dvec3& h : HalfEdges)
			e += dvec3(std::abs(h.x), std::abs(h.y), std::abs(h.z));
		return e;
	}

	ModelBox Scaled(double factor) const
	{
		ModelBox box = *this;
		for (dvec3& h : box.HalfEdges)
			h *= factor;
		return box;
	}

	dvec3 HalfEdges[3];
	dvec3 Directions[3];
	bool Turned = false;
};

class TraceAABBModel
{
public:
	CollisionHitList Trace(UModel* model, const dvec3& origin, double tmin, const dvec3& dirNormalized, double tmax, const dvec3& extents, bool visibilityOnly);
	CollisionHitList Trace(UModel* model, const dvec3& origin, double tmin, const dvec3& dirNormalized, double tmax, const ModelBox& box, bool visibilityOnly);

private:
	void Trace(const dvec3& origin, double tmin, const dvec3& dirNormalized, double tmax, const ModelBox& box, bool visibilityOnly, BspNode* node, CollisionHitList& hits);
	double TriangleAABBIntersect(const dvec3& origin, const dvec3& target, const dvec3& extents, const dvec3* points);
	double NodeAABBIntersect(const dvec3& origin, double tmin, const dvec3& dirNormalized, double tmax, const dvec3& extents, BspNode* node);

	int NodeAABBOverlap(const dvec3& center, const ModelBox& box, BspNode* node);

	struct SweepCursor
	{
		SweepCursor(const dvec3& origin, const dvec3& dir, double tmax, const ModelBox& box) : start(origin), end(origin + dir * tmax), tmax(tmax), box(box)
		{
		}

		bool ClipPlane(const dvec4& plane)
		{
			// Push out plane by the extents of the box
			double aabbpushout = box.Support(plane.xyz());

			double dist0 = plane.x * start.x + plane.y * start.y + plane.z * start.z - plane.w;
			double dist1 = plane.x * end.x + plane.y * end.y + plane.z * end.z - plane.w;
			double planeFrontFace = dist0 - dist1;

			// Is the AABB intersecting with the plane?
			double aabbdist = dist0 - aabbpushout;
			if (dist0 > dist1 && aabbdist >= -aabbpushout && aabbdist < 0.0)
				aabbdist = 0.0;

			// Where did we hit the plane?
			double t = aabbdist / (dist0 - dist1);

			if (planeFrontFace > 0.00001) // Plane normal is pointing towards our movement direction. Update the start hit location for the line segment
			{
				if (t > tstart)
				{
					tstart = t;
					hitnormal = plane.xyz();
				}
			}
			else if (planeFrontFace < -0.00001) // Plane normal is pointing away from our movement direction. Update the end hit location for the line segment
			{
				tend = std::min(t, tend);
			}
			else if (dist0 > aabbpushout && dist1 > aabbpushout) // Line segment never hits our plane
			{
				nohit = true;
				return false;
			}

			if (tstart < tend)
			{
				return true;
			}
			else
			{
				nohit = true;
				return false;
			}
		}

		bool ClipBevel(const dvec4& plane0, const dvec4& plane1, const dvec3& bevelDirection)
		{
			dvec3 cross1 = cross(bevelDirection, plane0.xyz());
			dvec3 cross2 = cross(bevelDirection, plane1.xyz());
			if (dot(cross1, cross2) > 0.00001)
			{
				dvec3 linedir = cross(plane0.xyz(), plane1.xyz());
				double length2 = dot(linedir, linedir);
				if (length2 >= 0.000001)
				{
					dvec3 point = (plane0.w * cross(plane1.xyz(), linedir) + plane1.w * cross(linedir, plane0.xyz())) / length2;
					linedir = normalize(linedir);

					dvec3 normal = normalize(cross(bevelDirection, linedir));
					if (dot(plane0.xyz(), normal) < 0.0)
					{
						normal = -normal;
					}

					dvec4 bevelplane(normal, dot(point, normal));
					if (!ClipPlane(bevelplane))
					{
						return false;
					}
				}
			}
			return true;
		}

		bool ClipBoxPlanes(const BBox& bbox)
		{
			// Treat the sides of each AABB as a plane
			dvec4 boxPlanes[] =
			{
				{ 1.0,  0.0,  0.0,  bbox.max.x},
				{-1.0,  0.0,  0.0, -bbox.min.x},
				{ 0.0,  1.0,  0.0,  bbox.max.y},
				{ 0.0, -1.0,  0.0, -bbox.min.y},
				{ 0.0,  0.0,  1.0,  bbox.max.z},
				{ 0.0,  0.0, -1.0, -bbox.min.z}
			};

			for (int i = 0; i < 6; i++)
			{
				if (!ClipPlane(boxPlanes[i]))
					return false;
			}

			// A turned box also needs the sides along its own axes
			if (box.Turned)
			{
				dvec3 center = to_dvec3((bbox.min + bbox.max) * 0.5f);
				dvec3 half = to_dvec3((bbox.max - bbox.min) * 0.5f);
				for (const dvec3& direction : box.Directions)
				{
					for (double side : { 1.0, -1.0 })
					{
						dvec3 normal = direction * side;
						double reach = std::abs(normal.x) * half.x + std::abs(normal.y) * half.y + std::abs(normal.z) * half.z;
						if (!ClipPlane(dvec4(normal, dot(normal, center) + reach)))
							return false;
					}
				}
			}

			return true;
		}

		double HitFraction()
		{
			if (!nohit && tstart > -1.0 && tstart < tend && tend > 0.0)
			{
				return std::max(tstart * tmax - 0.1, 0.0);
			}
			else
			{
				return tmax;
			}
		}

		dvec3 HitNormal()
		{
			return hitnormal;
		}

	private:
		dvec3 start;
		dvec3 end;
		double tstart = -1.0;
		double tend = 2.0;
		double tmax;
		ModelBox box;
		dvec3 hitnormal = { 0.0, 0.0, 0.0 };
		bool nohit = false;
	};

	UModel* Model = nullptr;
};

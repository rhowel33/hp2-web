#pragma once

#include "Math/vec.h"

class UActor;

// HP2 gave Actor a CollideType: besides the usual vertical cylinder an actor can collide as an oriented box,
// an oval cylinder or a cylinder tilted with the actor. The size comes from CollisionRadius (X), CollisionWidth (Y)
// and CollisionHeight (Z). The game uses boxes for triggers, chests and the invisible BlockAll/BlockPlayer/
// BlockMonsters walls, so treating them as cylinders of CollisionRadius turns a thin wall into a huge disc.
//
// Other games (and HP2 actors that use the plain cylinder) never get a CollisionShape and keep using the cylinder code.
class CollisionShape
{
public:
	enum ShapeType
	{
		Box,
		OvalCylinder // Elliptic cylinder along the local Z axis: radius Extents.x along X and Extents.y along Y
	};

	// Returns false when the actor collides as a plain vertical cylinder
	static bool Get(UActor* actor, CollisionShape& shape);

	// Where the actor's collision cylinder sits relative to its Location. HP2's CT_AlignedCylinder is moved up by
	// CollisionWidth (harry shrinks his cylinder to his upper body this way while climbing).
	static vec3 GetCylinderOffset(UActor* actor);

	// World space bounding box
	void GetBounds(vec3& center, vec3& extents) const;

	// Sweep a vertical cylinder (radius and height both 0 for a ray). Returns the distance along dirNormalized where it
	// first touches the shape, or tmax if it doesn't. A sweep starting inside only hits when it moves further in.
	double Trace(const dvec3& origin, const dvec3& dirNormalized, double tmin, double tmax, double height, double radius, vec3& normal) const;

	// HP2's UBox::LineCheck for a box (half size extent along the world axes) moved from start by delta, as a mover's
	// brush is swept. Returns false if it misses, else the fraction of delta where it first touches and the normal of
	// the face it touches. A box that starts inside is only stopped by a move that ends deeper inside.
	bool SweepBox(const dvec3& start, const dvec3& delta, const dvec3& extent, double& time, vec3& normal) const;

	bool OverlapsCylinder(const dvec3& center, double height, double radius) const;
	bool OverlapsSphere(const dvec3& center, double radius) const;

	ShapeType Type = Box;
	dvec3 Center = dvec3(0.0);
	dvec3 Extents = dvec3(0.0); // Half size along the local axes
	dvec3 Axes[3] = { dvec3(1.0, 0.0, 0.0), dvec3(0.0, 1.0, 0.0), dvec3(0.0, 0.0, 1.0) }; // Local axes in world space

private:
	dvec3 ToLocal(const dvec3& p) const { dvec3 d = p - Center; return { dot(d, Axes[0]), dot(d, Axes[1]), dot(d, Axes[2]) }; }
	dvec3 DirToLocal(const dvec3& d) const { return { dot(d, Axes[0]), dot(d, Axes[1]), dot(d, Axes[2]) }; }
	dvec3 DirToWorld(const dvec3& d) const { return Axes[0] * d.x + Axes[1] * d.y + Axes[2] * d.z; }

	// How far a vertical cylinder reaches along each local axis
	dvec3 CylinderExtentsLocal(double height, double radius) const;
};

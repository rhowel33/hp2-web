#pragma once

#include "CollisionSystem.h"
#include "Packages/Engine/Resources/Level/ULevel.h"

class CollisionTester
{
public:
	CollisionTester(CollisionSystem* collision) : Collision(collision) {}

	static int NextCheckCounter() { return CheckCounter++; }

	static ivec3 GetStartExtents(const vec3& location, const vec3& extents) { return CollisionSystem::GetStartExtents(location, extents); }
	static ivec3 GetRayStartExtents(const vec3& from, const vec3& to) { return CollisionSystem::GetRayStartExtents(from, to); }
	static ivec3 GetSweepStartExtents(const vec3& from, const vec3& to, const vec3& extents) { return CollisionSystem::GetSweepStartExtents(from, to, extents); }

	static ivec3 GetEndExtents(const vec3& location, const vec3& extents) { return CollisionSystem::GetEndExtents(location, extents); }
	static ivec3 GetRayEndExtents(const vec3& from, const vec3& to) { return CollisionSystem::GetRayEndExtents(from, to); }
	static ivec3 GetSweepEndExtents(const vec3& from, const vec3& to, const vec3& extents) { return CollisionSystem::GetSweepEndExtents(from, to, extents); }

	// A pawn's collision box (radius, radius, height) lies along the world axes. In a brush's own frame it is the box
	// around that box turned into the frame, scaled like the brush; exact while the brush is turned by multiples of 90
	// degrees. Used as it is, a brush on its side swapped the pawn's height and radius: Harry sank into Adv8Forest's
	// fallen tree and its rolled logs.
	static dvec3 BrushLocalExtents(const mat4& rotateObjToWorld, const vec3& scale, double radius, double height)
	{
		dvec3 extents;
		for (int i = 0; i < 3; i++)
		{
			vec3 axis(i == 0 ? 1.0f : 0.0f, i == 1 ? 1.0f : 0.0f, i == 2 ? 1.0f : 0.0f);
			vec3 worldAxis = (rotateObjToWorld * vec4(axis, 0.0f)).xyz();
			extents[i] = (std::abs(worldAxis.x) * radius + std::abs(worldAxis.y) * radius + std::abs(worldAxis.z) * height) / std::abs(scale[i]);
		}
		return extents;
	}

	const std::list<UActor*>& GetActors(int x, int y, int z) const
	{
		auto it = Collision->CollisionActors.find(CollisionSystem::GetBucketId(x, y, z));
		if (it != Collision->CollisionActors.end())
			return it->second;
		else
			return emptyList;
	}

	ULevel* GetLevel() const { return Collision->Level; }

private:
	CollisionSystem* Collision = nullptr;
	inline static std::list<UActor*> emptyList;
	inline static int CheckCounter = 0;
};

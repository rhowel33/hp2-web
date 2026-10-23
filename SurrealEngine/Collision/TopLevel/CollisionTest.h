#pragma once

#include "CollisionSystem.h"
#include "Collision/BottomLevel/TraceAABBModel.h"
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

	// A pawn's collision box (radius, radius, height) stays along the world axes when it is traced in a turned brush's own
	// space, as native HP2 keeps it. Taken as lying along the brush's axes it swapped Harry's height and radius on
	// Adv8Forest's fallen tree bridge (he sank in to mid-thigh); grown to fit those axes it wedged him in the air beside the
	// steps of the split tree.
	static ModelBox BrushLocalBox(const mat4& rotateWorldToObj, const vec3& scale, double radius, double height)
	{
		dvec3 axes[3];
		for (int i = 0; i < 3; i++)
		{
			vec3 axis(i == 0 ? 1.0f : 0.0f, i == 1 ? 1.0f : 0.0f, i == 2 ? 1.0f : 0.0f);
			axes[i] = to_dvec3((rotateWorldToObj * vec4(axis, 0.0f)).xyz() / scale);
		}
		return ModelBox(dvec3(radius, radius, height), axes);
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

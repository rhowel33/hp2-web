#pragma once

#include "Packages/Engine/Resources/Level/ULevel.h"
#include "TraceAABBModel.h"

class BBox;

class OverlapAABBModel
{
public:
	CollisionHitList TestOverlap(UModel* model, const vec3& center, const vec3& extents, bool visibilityOnly);
	CollisionHitList TestOverlap(UModel* model, const vec3& center, const ModelBox& box, bool visibilityOnly);

private:
	void TestOverlap(const dvec3& center, const ModelBox& box, bool visibilityOnly, BspNode* node, CollisionHitList& hits);
	int NodeAABBOverlap(const dvec3& center, const ModelBox& box, BspNode* node);
	static int PlaneAABBOverlap(const dvec3& center, const ModelBox& box, const dvec4& plane);
	static bool AABBOverlap(const BBox& bboxA, const BBox& bboxB);

	UModel* Model = nullptr;
};

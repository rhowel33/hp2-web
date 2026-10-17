#pragma once

#include "ULodMesh.h"
#include <map>

class UActor;
class UAnimation;

struct ExtMeshWedge
{
	uint16_t Vertex;
	uint16_t Flags;
	float U;
	float V;
};

struct RefSkeletonBone
{
	NameString Name;
	uint32_t Flags;
	quaternion Orientation;
	vec3 Position;
	float Length;
	vec3 Size;
	uint32_t NumChildren;
	uint32_t ParentIndex;
};

struct BoneWeightIndex
{
	uint16_t WeightIndex;
	uint16_t Number;
	uint16_t DetailA;
	uint16_t DetailB;
};

struct BoneWeight
{
	uint16_t PointIndex;
	uint16_t BoneWeight;
};

struct BonePose
{
	quaternion Orientation;
	vec3 Position;
};

class USkeletalMesh : public ULodMesh
{
public:
	using ULodMesh::ULodMesh;

	void Load(ObjectStream* stream) override;
	void Save(PackageStreamWriter* stream) override;

	int FindBone(const NameString& name) const;
	UAnimation* GetAnimation(UActor* actor);

	// Bone to mesh space transforms for the actor's current animation state, including tweening and anim channels
	void GetBoneMatrices(UActor* actor, Array<mat4>& boneToMesh);

	// Reference pose points moved by the bones
	void SkinPoints(const Array<mat4>& boneToMesh, Array<vec3>& points) const;

	static mat4 GetMeshToWorld(UActor* actor, UMesh* mesh);

	// Where a held weapon goes: the weapon bone's transform adjusted by WeaponAdjust
	bool GetWeaponToMesh(const Array<mat4>& boneToMesh, mat4& weaponToMesh) const;

	// Position of the root bone (bone 0) in a sequence at AnimFrame (0..1)
	bool GetRootPosition(UActor* actor, const NameString& sequence, float animFrame, vec3& position);

	Array<ExtMeshWedge> ExtWedges;
	Array<vec3> Points;
	Array<RefSkeletonBone> RefSkeleton;
	Array<BoneWeightIndex> BoneWeightIndices;
	Array<BoneWeight> BoneWeights;
	Array<vec3> LocalPoints;

	uint32_t SkeletalDepth = 0;
	UAnimation* DefaultAnimation = nullptr;
	uint32_t WeaponBoneIndex = 0;

	struct
	{
		vec3 Origin;
		vec3 XAxis;
		vec3 YAxis;
		vec3 ZAxis;
	} WeaponAdjust;

private:
	const Array<int>& GetTrackBones(UAnimation* anim);
	void ApplyAnimation(UActor* source, UAnimation* anim, const Array<bool>& mask, Array<BonePose>& pose);
	void SampleMove(UAnimation* anim, int moveIndex, float time, bool loop, const Array<bool>& mask, Array<BonePose>& pose);
	void GetSubtreeMask(int rootBone, Array<bool>& mask) const;

	std::map<UAnimation*, Array<int>> TrackBoneCache; // Animation RefBones index to RefSkeleton index
};

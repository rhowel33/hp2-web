
#include "Precomp.h"
#include "USkeletalMesh.h"
#include "Packages/Engine/Resources/Mesh/UAnimation.h"
#include "Packages/Engine/Actors/UActor.h"
#include "Math/coords.h"
#include "Engine.h"

void USkeletalMesh::Load(ObjectStream* stream)
{
	ULodMesh::Load(stream);

	int NumExtWedges = stream->ReadIndex();
	for (int i = 0; i < NumExtWedges; i++)
	{
		ExtMeshWedge wedge;
		wedge.Vertex = stream->ReadUInt16();
		wedge.Flags = stream->ReadUInt16();
		wedge.U = stream->ReadFloat();
		wedge.V = stream->ReadFloat();
		ExtWedges.push_back(wedge);
	}

	int NumPoints = stream->ReadIndex();
	for (int i = 0; i < NumPoints; i++)
	{
		vec3 p;
		p.x = stream->ReadFloat();
		p.y = stream->ReadFloat();
		p.z = stream->ReadFloat();
		Points.push_back(p);
	}

	int NumRefSkeletonBones = stream->ReadIndex();
	for (int i = 0; i < NumRefSkeletonBones; i++)
	{
		RefSkeletonBone bone;
		bone.Name = stream->ReadName();
		bone.Flags = stream->ReadUInt32();
		bone.Orientation.x = stream->ReadFloat();
		bone.Orientation.y = stream->ReadFloat();
		bone.Orientation.z = stream->ReadFloat();
		bone.Orientation.w = stream->ReadFloat();
		bone.Position.x = stream->ReadFloat();
		bone.Position.y = stream->ReadFloat();
		bone.Position.z = stream->ReadFloat();
		bone.Length = stream->ReadFloat();
		bone.Size.x = stream->ReadFloat();
		bone.Size.y = stream->ReadFloat();
		bone.Size.z = stream->ReadFloat();
		bone.NumChildren = stream->ReadUInt32();
		bone.ParentIndex = stream->ReadUInt32();
		RefSkeleton.push_back(bone);
	}

	int NumBoneWeightIndices = stream->ReadIndex();
	for (int i = 0; i < NumBoneWeightIndices; i++)
	{
		BoneWeightIndex index;
		index.WeightIndex = stream->ReadUInt16();
		index.Number = stream->ReadUInt16();
		index.DetailA = stream->ReadUInt16();
		index.DetailB = stream->ReadUInt16();
		BoneWeightIndices.push_back(index);
	}

	int NumBoneWeights = stream->ReadIndex();
	for (int i = 0; i < NumBoneWeights; i++)
	{
		BoneWeight weight;
		weight.PointIndex = stream->ReadUInt16();
		weight.BoneWeight = stream->ReadUInt16();
		BoneWeights.push_back(weight);
	}

	int NumLocalPoints = stream->ReadIndex();
	for (int i = 0; i < NumLocalPoints; i++)
	{
		vec3 p;
		p.x = stream->ReadFloat();
		p.y = stream->ReadFloat();
		p.z = stream->ReadFloat();
		LocalPoints.push_back(p);
	}

	SkeletalDepth = stream->ReadUInt32();
	DefaultAnimation = stream->ReadObject<UAnimation>();
	WeaponBoneIndex = stream->ReadUInt32();

	WeaponAdjust.Origin.x = stream->ReadFloat();
	WeaponAdjust.Origin.y = stream->ReadFloat();
	WeaponAdjust.Origin.z = stream->ReadFloat();
	WeaponAdjust.XAxis.x = stream->ReadFloat();
	WeaponAdjust.XAxis.y = stream->ReadFloat();
	WeaponAdjust.XAxis.z = stream->ReadFloat();
	WeaponAdjust.YAxis.x = stream->ReadFloat();
	WeaponAdjust.YAxis.y = stream->ReadFloat();
	WeaponAdjust.YAxis.z = stream->ReadFloat();
	WeaponAdjust.ZAxis.x = stream->ReadFloat();
	WeaponAdjust.ZAxis.y = stream->ReadFloat();
	WeaponAdjust.ZAxis.z = stream->ReadFloat();

	// The sequences live in the animation. Copy them so the actor animation code can find them through the mesh.
	if (DefaultAnimation && AnimSeqs.empty())
	{
		DefaultAnimation->LoadNow();
		AnimSeqs = DefaultAnimation->AnimSeqs;
	}
}

int USkeletalMesh::FindBone(const NameString& name) const
{
	for (size_t i = 0; i < RefSkeleton.size(); i++)
	{
		if (RefSkeleton[i].Name == name)
			return (int)i;
	}
	return -1;
}

UAnimation* USkeletalMesh::GetAnimation(UActor* actor)
{
	UAnimation* anim = actor && actor->HasProperty("SkelAnim") ? actor->SkelAnim() : nullptr;
	if (!anim)
		anim = DefaultAnimation;
	if (anim)
		anim->LoadNow();
	return anim;
}

const Array<int>& USkeletalMesh::GetTrackBones(UAnimation* anim)
{
	auto it = TrackBoneCache.find(anim);
	if (it != TrackBoneCache.end())
		return it->second;

	// Many HP2 skeletons have several bones with the same name (a "bip01 Head" under a "bip01 Head", the fingers and
	// toes), so match the n-th bone of a name in the animation to the n-th bone of that name in the mesh
	Array<int>& bones = TrackBoneCache[anim];
	std::map<std::string, int> seen;
	for (const RefBone& bone : anim->RefBones)
	{
		std::string key = bone.Name.ToString();
		std::transform(key.begin(), key.end(), key.begin(), [](char c) { return (char)std::tolower((unsigned char)c); });
		int occurrence = seen[key]++;

		int first = -1, found = -1, count = 0;
		for (size_t i = 0; i < RefSkeleton.size() && found < 0; i++)
		{
			if (RefSkeleton[i].Name == bone.Name)
			{
				if (first < 0)
					first = (int)i;
				if (count++ == occurrence)
					found = (int)i;
			}
		}
		bones.push_back(found >= 0 ? found : first);
	}
	return bones;
}

void USkeletalMesh::GetSubtreeMask(int rootBone, Array<bool>& mask) const
{
	mask.resize(RefSkeleton.size());
	for (size_t i = 0; i < RefSkeleton.size(); i++)
	{
		int bone = (int)i;
		for (int depth = 0; depth < 256 && bone != rootBone; depth++)
		{
			int parent = (int)RefSkeleton[bone].ParentIndex;
			if (parent == bone || parent < 0 || parent >= (int)RefSkeleton.size())
				break;
			bone = parent;
		}
		mask[i] = (bone == rootBone);
	}
}

void USkeletalMesh::SampleMove(UAnimation* anim, int moveIndex, float time, bool loop, const Array<bool>& mask, Array<BonePose>& pose)
{
	const AnimMove& move = anim->Moves[moveIndex];
	const Array<int>& trackBones = GetTrackBones(anim);

	bool hasBoneIndices = !move.BoneIndices.empty();
	for (size_t i = 0; i < move.AnimTracks.size() && (!hasBoneIndices || i < move.BoneIndices.size()); i++)
	{
		uint32_t animBone = hasBoneIndices ? move.BoneIndices[i] : (uint32_t)i;
		int bone = animBone < trackBones.size() ? trackBones[animBone] : -1;
		if (bone < 0 || !mask[bone])
			continue;

		const AnimTrack& track = move.AnimTracks[i];
		size_t numKeys = track.KeyTime.size();
		if (numKeys == 0 || track.KeyQuat.size() != numKeys)
			continue;

		// Find the keys around the time. Past the last key a looping animation blends back into its first key.
		size_t key0 = std::upper_bound(track.KeyTime.begin(), track.KeyTime.end(), time) - track.KeyTime.begin();
		key0 = key0 > 0 ? key0 - 1 : 0;
		size_t key1 = key0 + 1;
		float t = 0.0f;
		if (key1 < numKeys)
		{
			float span = track.KeyTime[key1] - track.KeyTime[key0];
			t = span > 0.0f ? clamp((time - track.KeyTime[key0]) / span, 0.0f, 1.0f) : 0.0f;
		}
		else
		{
			key1 = loop ? 0 : key0;
			float span = move.TrackTime - track.KeyTime[key0];
			t = (loop && span > 0.0f) ? clamp((time - track.KeyTime[key0]) / span, 0.0f, 1.0f) : 0.0f;
		}

		pose[bone].Orientation = t > 0.0f ? normalize(slerp(track.KeyQuat[key0], track.KeyQuat[key1], t)) : track.KeyQuat[key0];
		if (track.KeyPos.size() == numKeys)
			pose[bone].Position = mix(track.KeyPos[key0], track.KeyPos[key1], t);
		else if (!track.KeyPos.empty())
			pose[bone].Position = track.KeyPos[0];
	}
}

void USkeletalMesh::ApplyAnimation(UActor* source, UAnimation* anim, const Array<bool>& mask, Array<BonePose>& pose)
{
	if (anim->AnimSeqs.empty() || anim->Moves.size() < anim->AnimSeqs.size())
		return;

	int seqIndex = anim->FindSequence(source->AnimSequence());
	if (seqIndex < 0)
		seqIndex = 0; // Same fallback as the vertex mesh path
	const MeshAnimSeq& seq = anim->AnimSeqs[seqIndex];
	const AnimMove& move = anim->Moves[seqIndex];

	float animFrame = source->AnimFrame();
	if (animFrame >= 0.0f)
	{
		SampleMove(anim, seqIndex, animFrame * move.TrackTime, source->bAnimLoop(), mask, pose);
	}
	else // Tween from the old animation into the first frame of this one
	{
		float t = clamp(animFrame * std::max(seq.NumFrames, 1) + 1.0f, 0.0f, 1.0f);
		Array<BonePose> from = pose;
		int fromIndex = anim->FindSequence(source->TweenFromAnimFrame.Sequence);
		if (fromIndex >= 0)
			SampleMove(anim, fromIndex, source->TweenFromAnimFrame.Frame * anim->Moves[fromIndex].TrackTime, false, mask, from);
		SampleMove(anim, seqIndex, 0.0f, false, mask, pose);
		for (size_t i = 0; i < pose.size(); i++)
		{
			if (mask[i])
			{
				pose[i].Orientation = normalize(slerp(from[i].Orientation, pose[i].Orientation, t));
				pose[i].Position = mix(from[i].Position, pose[i].Position, t);
			}
		}
	}
}

void USkeletalMesh::GetBoneMatrices(UActor* actor, Array<mat4>& boneToMesh)
{
	size_t numBones = RefSkeleton.size();
	Array<BonePose> pose(numBones);
	for (size_t i = 0; i < numBones; i++)
	{
		pose[i].Orientation = RefSkeleton[i].Orientation;
		pose[i].Position = RefSkeleton[i].Position;
	}

	UAnimation* anim = GetAnimation(actor);
	if (anim && actor)
	{
		UActor* source = actor;
		if (actor->bAnimByOwner() && actor->Owner())
			source = actor->Owner();

		Array<bool> mask(numBones, true);
		ApplyAnimation(source, anim, mask, pose);

		// The actor itself is being moved by the root bone's motion (HP2 climbing), so keep the root where it started
		if (source->RootMotionActive && numBones > 0)
			pose[0].Position = source->RootMotionStart;

		// HP2 anim channels: AnimChannel actors owned by the actor play on a bone and its children. They override
		// the actor's own animation until the actor plays something new with AT_Replace (unless not replaceable).
		Array<UActor*> channels;
		for (UActor* child : source->ChildActors)
		{
			if (child && child->IsAnimChannel() && child->GetAnimBone() > 0 &&
				(child->AnimPlayStamp > source->AnimPlayStamp || child->IsAnimNotReplaceable()) &&
				!(child->IsAnimTransient() && child->bAnimFinished()) &&
				!child->AnimSequence().IsNone())
			{
				channels.push_back(child);
			}
		}
		std::sort(channels.begin(), channels.end(), [](UActor* a, UActor* b) { return a->AnimPlayStamp < b->AnimPlayStamp; });
		for (UActor* channel : channels)
		{
			int rootBone = channel->GetAnimBone() - 1;
			if (rootBone >= (int)numBones)
				continue;
			GetSubtreeMask(rootBone, mask);
			ApplyAnimation(channel, anim, mask, pose);
		}
	}

	// Bone orientations are stored inverted (conjugated), as in the UT skeletal formats
	boneToMesh.resize(numBones);
	for (size_t i = 0; i < numBones; i++)
	{
		const quaternion& q = pose[i].Orientation;
		mat4 local = mat4::translate(pose[i].Position) * mat4::quaternion(-q.x, -q.y, -q.z, q.w);
		size_t parent = RefSkeleton[i].ParentIndex;
		if (parent < i)
			boneToMesh[i] = boneToMesh[parent] * local;
		else
			boneToMesh[i] = local;
	}
}

void USkeletalMesh::SkinPoints(const Array<mat4>& boneToMesh, Array<vec3>& points) const
{
	points.clear();
	points.resize(Points.size(), vec3(0.0f));
	for (size_t bone = 0; bone < BoneWeightIndices.size() && bone < boneToMesh.size(); bone++)
	{
		const BoneWeightIndex& index = BoneWeightIndices[bone];
		const mat4& m = boneToMesh[bone];
		size_t end = (size_t)index.WeightIndex + index.Number;
		for (size_t i = index.WeightIndex; i < end && i < BoneWeights.size() && i < LocalPoints.size(); i++)
		{
			const BoneWeight& weight = BoneWeights[i];
			if (weight.PointIndex < points.size())
				points[weight.PointIndex] += (m * vec4(LocalPoints[i], 1.0f)).xyz() * (weight.BoneWeight * (1.0f / 65535.0f));
		}
	}
}

bool USkeletalMesh::GetRootPosition(UActor* actor, const NameString& sequence, float animFrame, vec3& position)
{
	UAnimation* anim = GetAnimation(actor);
	if (!anim || RefSkeleton.empty())
		return false;
	int seqIndex = anim->FindSequence(sequence);
	if (seqIndex < 0 || seqIndex >= (int)anim->Moves.size())
		return false;

	Array<BonePose> pose(RefSkeleton.size());
	pose[0].Orientation = RefSkeleton[0].Orientation;
	pose[0].Position = RefSkeleton[0].Position;
	Array<bool> mask(RefSkeleton.size(), false);
	mask[0] = true;
	SampleMove(anim, seqIndex, clamp(animFrame, 0.0f, 1.0f) * anim->Moves[seqIndex].TrackTime, false, mask, pose);
	position = pose[0].Position;
	return true;
}

bool USkeletalMesh::GetWeaponToMesh(const Array<mat4>& boneToMesh, mat4& weaponToMesh) const
{
	if (WeaponBoneIndex >= boneToMesh.size())
		return false;

	mat4 adjust = mat4::identity();
	adjust[0] = WeaponAdjust.XAxis.x; adjust[1] = WeaponAdjust.XAxis.y; adjust[2] = WeaponAdjust.XAxis.z;
	adjust[4] = WeaponAdjust.YAxis.x; adjust[5] = WeaponAdjust.YAxis.y; adjust[6] = WeaponAdjust.YAxis.z;
	adjust[8] = WeaponAdjust.ZAxis.x; adjust[9] = WeaponAdjust.ZAxis.y; adjust[10] = WeaponAdjust.ZAxis.z;
	adjust[12] = WeaponAdjust.Origin.x; adjust[13] = WeaponAdjust.Origin.y; adjust[14] = WeaponAdjust.Origin.z;
	weaponToMesh = boneToMesh[WeaponBoneIndex] * adjust;
	return true;
}

mat4 USkeletalMesh::GetMeshToWorld(UActor* actor, UMesh* mesh)
{
	bool hp2Skeletal = engine->LaunchInfo.IsHarryPotter2() && UObject::TryCast<USkeletalMesh>(mesh);
	if (hp2Skeletal)
	{
		// HP2's USkeletalMesh::GetMeshCoords:
		// - Y is mirrored (harry's "RightHand" bone holds the wand in his right hand, the Whomping Willow's branches
		//   reach the twigs and the car the level puts at their ends)
		// - Wideness / 128 scales X and Y
		// - with bAlignBottom (while colliding with the world and moving) or bAlignBottomAlways the bottom of the mesh
		//   is put 2.5 below the bottom of the collision cylinder; otherwise the mesh origin is at Location
		// - PrePivot and SavedPrePivotZ move the mesh in the actor's own (rotated) space
		static PropertyDataOffset widenessOffset = actor->GetPropertyDataOffset("Wideness");
		static PropertyDataOffset alignBottomOffset = actor->GetPropertyDataOffset("bAlignBottom");
		static PropertyDataOffset alignBottomAlwaysOffset = actor->GetPropertyDataOffset("bAlignBottomAlways");
		static PropertyDataOffset collideTypeOffset = actor->GetPropertyDataOffset("CollideType");
		static PropertyDataOffset savedPrePivotZOffset = actor->GetPropertyDataOffset("SavedPrePivotZ");
		auto has = [](const PropertyDataOffset& o) { return o.DataOffset != ~(size_t)0; };

		float wide = has(widenessOffset) ? actor->Value<uint8_t>(widenessOffset) * (1.0f / 128.0f) : 1.0f;
		bool alignBottomAlways = has(alignBottomAlwaysOffset) && actor->BoolValue(alignBottomAlwaysOffset);
		bool alignBottom = has(alignBottomOffset) && actor->BoolValue(alignBottomOffset);
		uint8_t collideType = has(collideTypeOffset) ? actor->Value<uint8_t>(collideTypeOffset) : 0;

		vec3 offset(0.0f);
		if (alignBottomAlways || (alignBottom && actor->bCollideWorld() && actor->Physics() != PHYS_None && collideType != 3/*CT_Shape*/))
			offset.z = (mesh->Origin.z - mesh->MeshBoundingBox.min.z) * mesh->Scale.z * actor->DrawScale() - (actor->CollisionHeight() + 2.5f);
		offset += actor->PrePivot();
		if (has(savedPrePivotZOffset))
			offset.z += actor->Value<float>(savedPrePivotZOffset);

		float drawScale = actor->DrawScale();
		mat4 objectToWorld = mat4::translate(actor->Location()) * Coords::Rotation(actor->Rotation()).ToMatrix() * mat4::translate(offset) * mat4::scale(vec3(drawScale * wide, drawScale * wide, drawScale));
		return objectToWorld * mesh->meshToObject * mat4::scale(vec3(1.0f, -1.0f, 1.0f));
	}

	vec3 location = actor->Location() + actor->PrePivot();
	mat4 objectToWorld = mat4::translate(location) * Coords::Rotation(actor->Rotation()).ToMatrix() * mat4::scale(actor->DrawScale());
	return objectToWorld * mesh->meshToObject;
}

void USkeletalMesh::Save(PackageStreamWriter* stream)
{
	ULodMesh::Save(stream);

	stream->WriteIndex((int)ExtWedges.size());
	for (const ExtMeshWedge& wedge : ExtWedges)
	{
		stream->WriteUInt16(wedge.Vertex);
		stream->WriteUInt16(wedge.Flags);
		stream->WriteFloat(wedge.U);
		stream->WriteFloat(wedge.V);
	}

	stream->WriteIndex((int)Points.size());
	for (const vec3& p : Points)
	{
		stream->WriteFloat(p.x);
		stream->WriteFloat(p.y);
		stream->WriteFloat(p.z);
	}

	stream->WriteIndex((int)RefSkeleton.size());
	for (const RefSkeletonBone& bone : RefSkeleton)
	{
		stream->WriteName(bone.Name);
		stream->WriteUInt32(bone.Flags);
		stream->WriteFloat(bone.Orientation.x);
		stream->WriteFloat(bone.Orientation.y);
		stream->WriteFloat(bone.Orientation.z);
		stream->WriteFloat(bone.Orientation.w);
		stream->WriteFloat(bone.Position.x);
		stream->WriteFloat(bone.Position.y);
		stream->WriteFloat(bone.Position.z);
		stream->WriteFloat(bone.Length);
		stream->WriteFloat(bone.Size.x);
		stream->WriteFloat(bone.Size.y);
		stream->WriteFloat(bone.Size.z);
		stream->WriteUInt32(bone.NumChildren);
		stream->WriteUInt32(bone.ParentIndex);
	}

	stream->WriteIndex((int)BoneWeightIndices.size());
	for (const BoneWeightIndex& index : BoneWeightIndices)
	{
		stream->WriteUInt16(index.WeightIndex);
		stream->WriteUInt16(index.Number);
		stream->WriteUInt16(index.DetailA);
		stream->WriteUInt16(index.DetailB);
	}

	stream->WriteIndex((int)BoneWeights.size());
	for (const BoneWeight& weight : BoneWeights)
	{
		stream->WriteUInt16(weight.PointIndex);
		stream->WriteUInt16(weight.BoneWeight);
	}

	stream->WriteIndex((int)LocalPoints.size());
	for (const vec3& p : LocalPoints)
	{
		stream->WriteFloat(p.x);
		stream->WriteFloat(p.y);
		stream->WriteFloat(p.z);
	}

	stream->WriteUInt32(SkeletalDepth);
	stream->WriteObject(DefaultAnimation);
	stream->WriteUInt32(WeaponBoneIndex);

	stream->WriteFloat(WeaponAdjust.Origin.x);
	stream->WriteFloat(WeaponAdjust.Origin.y);
	stream->WriteFloat(WeaponAdjust.Origin.z);
	stream->WriteFloat(WeaponAdjust.XAxis.x);
	stream->WriteFloat(WeaponAdjust.XAxis.y);
	stream->WriteFloat(WeaponAdjust.XAxis.z);
	stream->WriteFloat(WeaponAdjust.YAxis.x);
	stream->WriteFloat(WeaponAdjust.YAxis.y);
	stream->WriteFloat(WeaponAdjust.YAxis.z);
	stream->WriteFloat(WeaponAdjust.ZAxis.x);
	stream->WriteFloat(WeaponAdjust.ZAxis.y);
	stream->WriteFloat(WeaponAdjust.ZAxis.z);
}

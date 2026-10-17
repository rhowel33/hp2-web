
#include "Precomp.h"
#include "UAnimation.h"
#include "Engine.h"

void UAnimation::Load(ObjectStream* stream)
{
	UObject::Load(stream);

	if (engine->LaunchInfo.IsHarryPotter2())
	{
		LoadHarryPotter2(stream);
		return;
	}

	if (engine->LaunchInfo.IsHarryPotter1())
		return; // To do: probably the same compressed layout as HP2, but unverified

	int NumRefBones = stream->ReadIndex();
	for (int i = 0; i < NumRefBones; i++)
	{
		RefBone refbone;
		refbone.Name = stream->ReadName();
		refbone.Flags = stream->ReadUInt32();
		refbone.ParentIndex = stream->ReadUInt32();
		RefBones.push_back(refbone);
	}

	int NumMoves = stream->ReadIndex();
	for (int i = 0; i < NumMoves; i++)
	{
		AnimMove move;
		move.RootSpeed3D.x = stream->ReadFloat();
		move.RootSpeed3D.y = stream->ReadFloat();
		move.RootSpeed3D.z = stream->ReadFloat();
		move.TrackTime = stream->ReadFloat();
		move.StartBone = stream->ReadUInt32();
		move.Flags = stream->ReadUInt32();

		int NumBoneIndices = stream->ReadIndex();
		for (int j = 0; j < NumBoneIndices; j++)
			move.BoneIndices.push_back(stream->ReadUInt32());

		int NumAnimTracks = stream->ReadIndex();
		for (int j = 0; j < NumAnimTracks; j++)
		{
			AnimTrack track;
			track.Flags = stream->ReadUInt32();

			int NumKeyQuat = stream->ReadIndex();
			for (int k = 0; k < NumKeyQuat; k++)
			{
				quaternion q;
				q.x = stream->ReadFloat();
				q.y = stream->ReadFloat();
				q.z = stream->ReadFloat();
				q.w = stream->ReadFloat();
				track.KeyQuat.push_back(q);
			}

			int NumKeyPos = stream->ReadIndex();
			for (int k = 0; k < NumKeyPos; k++)
			{
				vec3 pos;
				pos.x = stream->ReadFloat();
				pos.y = stream->ReadFloat();
				pos.z = stream->ReadFloat();
				track.KeyPos.push_back(pos);
			}

			int NumKeyTime = stream->ReadIndex();
			for (int k = 0; k < NumKeyTime; k++)
				track.KeyTime.push_back(stream->ReadFloat());

			move.AnimTracks.push_back(track);
		}

		move.RootTrack.Flags = stream->ReadUInt32();

		int NumKeyQuat = stream->ReadIndex();
		for (int k = 0; k < NumKeyQuat; k++)
		{
			quaternion q;
			q.x = stream->ReadFloat();
			q.y = stream->ReadFloat();
			q.z = stream->ReadFloat();
			q.w = stream->ReadFloat();
			move.RootTrack.KeyQuat.push_back(q);
		}

		int NumKeyPos = stream->ReadIndex();
		for (int k = 0; k < NumKeyPos; k++)
		{
			vec3 pos;
			pos.x = stream->ReadFloat();
			pos.y = stream->ReadFloat();
			pos.z = stream->ReadFloat();
			move.RootTrack.KeyPos.push_back(pos);
		}

		int NumKeyTime = stream->ReadIndex();
		for (int k = 0; k < NumKeyTime; k++)
			move.RootTrack.KeyTime.push_back(stream->ReadFloat());

		Moves.push_back(move);
	}
}

void UAnimation::LoadHarryPotter2(ObjectStream* stream)
{
	// HP2 keeps the UT move layout, but the tracks only hold key counts plus two scales. The keys of all tracks are
	// pooled after the sequences in compressed form: quaternions as int16 asin(xyz) (+-32767 is +-pi/2, w rebuilt as
	// the positive root), positions as int16 * scale, and key times as byte deltas in units of the track's time scale.
	// There is no root track. A move without bone indices (the facial moves) has one track per RefBone, in order.
	struct PackedTrack
	{
		int NumQuat, NumPos, NumTime;
		float PosScale, TimeUnit;
	};
	Array<PackedTrack> packed;

	int NumRefBones = stream->ReadIndex();
	for (int i = 0; i < NumRefBones; i++)
	{
		RefBone refbone;
		refbone.Name = stream->ReadName();
		refbone.Flags = stream->ReadUInt32();
		refbone.ParentIndex = stream->ReadUInt32();
		RefBones.push_back(refbone);
	}

	int NumMoves = stream->ReadIndex();
	for (int i = 0; i < NumMoves; i++)
	{
		AnimMove move;
		move.RootSpeed3D.x = stream->ReadFloat();
		move.RootSpeed3D.y = stream->ReadFloat();
		move.RootSpeed3D.z = stream->ReadFloat();
		move.TrackTime = stream->ReadFloat();
		move.StartBone = stream->ReadUInt32();
		move.Flags = stream->ReadUInt32();

		int NumBoneIndices = stream->ReadIndex();
		for (int j = 0; j < NumBoneIndices; j++)
			move.BoneIndices.push_back(stream->ReadUInt32());

		int NumAnimTracks = stream->ReadIndex();
		for (int j = 0; j < NumAnimTracks; j++)
		{
			AnimTrack track;
			track.Flags = stream->ReadUInt32();
			PackedTrack p;
			p.NumQuat = stream->ReadIndex();
			p.NumPos = stream->ReadIndex();
			p.NumTime = stream->ReadIndex();
			p.PosScale = stream->ReadFloat();
			p.TimeUnit = stream->ReadFloat();
			packed.push_back(p);
			move.AnimTracks.push_back(track);
		}
		Moves.push_back(std::move(move));
	}

	int NumAnimSeqs = stream->ReadIndex();
	for (int i = 0; i < NumAnimSeqs; i++)
	{
		MeshAnimSeq seq;
		seq.Name = stream->ReadName();
		seq.Group = stream->ReadName();
		seq.StartFrame = stream->ReadInt32();
		seq.NumFrames = stream->ReadInt32();
		int NumNotifys = stream->ReadIndex();
		for (int j = 0; j < NumNotifys; j++)
		{
			MeshAnimNotify notify;
			notify.Time = stream->ReadFloat();
			notify.Function = stream->ReadName();
			seq.Notifys.push_back(notify);
		}
		seq.Rate = stream->ReadFloat();
		std::stable_sort(seq.Notifys.begin(), seq.Notifys.end(), [](auto& a, auto& b) { return a.Time < b.Time; });
		AnimSeqs.push_back(seq);
	}

	Array<int16_t> quats(stream->ReadIndex() * 3);
	stream->ReadBytes(quats.data(), quats.size() * sizeof(int16_t));
	Array<int16_t> positions(stream->ReadIndex() * 3);
	stream->ReadBytes(positions.data(), positions.size() * sizeof(int16_t));
	Array<uint8_t> times(stream->ReadIndex());
	stream->ReadBytes(times.data(), times.size());

	size_t q = 0, p = 0, t = 0, trackIndex = 0;
	for (AnimMove& move : Moves)
	{
		for (AnimTrack& track : move.AnimTracks)
		{
			const PackedTrack& info = packed[trackIndex++];
			if ((q + info.NumQuat) * 3 > quats.size() || (p + info.NumPos) * 3 > positions.size() || t + info.NumTime > times.size())
				Exception::Throw("Animation key data out of range in " + Name.ToString());

			for (int k = 0; k < info.NumQuat; k++, q++)
			{
				const float toRadians = 1.57079633f / 32767.0f;
				float x = std::sin(quats[q * 3] * toRadians);
				float y = std::sin(quats[q * 3 + 1] * toRadians);
				float z = std::sin(quats[q * 3 + 2] * toRadians);
				float w = std::sqrt(std::max(0.0f, 1.0f - x * x - y * y - z * z));
				track.KeyQuat.push_back(quaternion(x, y, z, w));
			}

			float posScale = info.PosScale * (1.0f / 32767.0f);
			for (int k = 0; k < info.NumPos; k++, p++)
				track.KeyPos.push_back(vec3(positions[p * 3], positions[p * 3 + 1], positions[p * 3 + 2]) * posScale);

			int frame = 0;
			for (int k = 0; k < info.NumTime; k++, t++)
			{
				frame += times[t];
				track.KeyTime.push_back(frame * info.TimeUnit);
			}
		}
	}
}

int UAnimation::FindSequence(const NameString& name) const
{
	for (size_t i = 0; i < AnimSeqs.size(); i++)
	{
		if (AnimSeqs[i].Name == name)
			return (int)i;
	}
	return -1;
}

void UAnimation::Save(PackageStreamWriter* stream)
{
	UObject::Save(stream);

	stream->WriteIndex((int)RefBones.size());
	for (const RefBone& refbone : RefBones)
	{
		stream->WriteName(refbone.Name);
		stream->WriteUInt32(refbone.Flags);
		stream->WriteUInt32(refbone.ParentIndex);
	}

	stream->WriteIndex((int)Moves.size());
	for (const AnimMove& move : Moves)
	{
		stream->WriteFloat(move.RootSpeed3D.x);
		stream->WriteFloat(move.RootSpeed3D.y);
		stream->WriteFloat(move.RootSpeed3D.z);
		stream->WriteFloat(move.TrackTime);
		stream->WriteUInt32(move.StartBone);
		stream->WriteUInt32(move.Flags);

		stream->WriteIndex((int)move.BoneIndices.size());
		for (uint32_t index : move.BoneIndices)
			stream->WriteUInt32(index);

		stream->WriteIndex((int)move.AnimTracks.size());
		for (const AnimTrack& track : move.AnimTracks)
		{
			stream->WriteUInt32(track.Flags);

			stream->WriteIndex((int)track.KeyQuat.size());
			for (const quaternion& q : track.KeyQuat)
			{
				stream->WriteFloat(q.x);
				stream->WriteFloat(q.y);
				stream->WriteFloat(q.z);
				stream->WriteFloat(q.w);
			}

			stream->WriteIndex((int)track.KeyPos.size());
			for (const vec3& pos : track.KeyPos)
			{
				stream->WriteFloat(pos.x);
				stream->WriteFloat(pos.y);
				stream->WriteFloat(pos.z);
			}

			stream->WriteIndex((int)track.KeyTime.size());
			for (float v : track.KeyTime)
				stream->WriteFloat(v);
		}

		stream->WriteUInt32(move.RootTrack.Flags);

		stream->WriteIndex((int)move.RootTrack.KeyQuat.size());
		for (const quaternion& q : move.RootTrack.KeyQuat)
		{
			stream->WriteFloat(q.x);
			stream->WriteFloat(q.y);
			stream->WriteFloat(q.z);
			stream->WriteFloat(q.w);
		}

		stream->WriteIndex((int)move.RootTrack.KeyPos.size());
		for (const vec3& pos : move.RootTrack.KeyPos)
		{
			stream->WriteFloat(pos.x);
			stream->WriteFloat(pos.y);
			stream->WriteFloat(pos.z);
		}

		stream->WriteIndex((int)move.RootTrack.KeyTime.size());
		for (float v : move.RootTrack.KeyTime)
			stream->WriteFloat(v);

		Moves.push_back(move);
	}
}

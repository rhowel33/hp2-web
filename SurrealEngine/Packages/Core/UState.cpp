
#include "Precomp.h"
#include "UState.h"
#include "Packages/Core/UFunction.h"
#include "Packages/Core/UClass.h"

void UState::Load(ObjectStream* stream)
{
	UStruct::Load(stream);
	ProbeMask = stream->ReadUInt64();
	IgnoreMask = stream->ReadUInt64();
	LabelTableOffset = stream->ReadUInt16();
	StateFlags = (ScriptStateFlags)stream->ReadUInt32();

	for (UField* child = Children; child; child = child->Next)
	{
		if (auto func = UObject::TryCast<UFunction>(child))
		{
			Functions[child->Name] = func;
		}
	}
}

UState* UState::GetSuperState()
{
	// A class is a state too (an object in no state has its class as the state), but its parent class is no super state
	UState* super = UObject::TryCast<UState>(BaseStruct);
	return super && !UObject::IsType<UClass>(this) && !UObject::IsType<UClass>(super) ? super : nullptr;
}

void UState::Save(PackageStreamWriter* stream)
{
	UStruct::Save(stream);
	stream->WriteUInt64(ProbeMask);
	stream->WriteUInt64(IgnoreMask);
	stream->WriteUInt16(LabelTableOffset);
	stream->WriteUInt32((uint32_t)StateFlags);
}

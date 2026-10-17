
#include "Precomp.h"
#include "UActor.h"
#include "Engine.h"

void UActor::TickTrailer(float elapsed)
{
	if (!Owner())
		return;

	if (engine->LaunchInfo.IsHarryPotter2() && GetAnimBone() > 0)
	{
		mat4 boneToWorld;
		if (Owner()->GetBoneToWorld(GetAnimBone() - 1, boneToWorld))
		{
			SetLocation((boneToWorld * vec4(0.0f, 0.0f, 0.0f, 1.0f)).xyz());
			SetRotation(Owner()->BoneRot(Owner()->BoneName(GetAnimBone() - 1)));
			return;
		}
	}

	vec3 newLocation = Owner()->Location();

	if (engine->LaunchInfo.ue1Version >= 400 && bTrailerPrePivot())
	{
		newLocation += PrePivot();
	}

	SetLocation(newLocation);

	if ((engine->LaunchInfo.ue1Version < 400 || bTrailerSameRotation()) && DrawType() != DT_Sprite)
	{
		SetRotation(Owner()->Rotation());
	}
}

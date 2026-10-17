
#include "Precomp.h"
#include "UActor.h"
#include "Utils/Logger.h"
#include "VM/ScriptCall.h"
#include "VM/Frame.h"
#include "Packages/Engine/Resources/Mesh/USkeletalMesh.h"
#include "Engine.h"
#include "Math/coords.h"
#include "Package/PackageManager.h"

// Not every game's Actor has OldAnimRate (HP2 doesn't)
static void SetOldAnimRate(UActor* actor, float rate)
{
	if (PropOffsets_Actor.OldAnimRate.DataOffset != ~(size_t)0)
		actor->OldAnimRate() = rate;
}

bool UActor::HasAnim(const NameString& sequence)
{
	// GetSequence falls back to the first sequence, so check the name (HP2 scripts probe for anims with HasAnim)
	MeshAnimSeq* seq = AnimMesh() ? AnimMesh()->GetSequence(sequence) : nullptr;
	return seq && seq->Name == sequence;
}

bool UActor::IsAnimating()
{
	return AnimRate() != 0.0f;
}

bool UActor::IsAnimating_HP(std::optional<NameString> RootBone)
{
	USkeletalMesh* mesh = UObject::TryCast<USkeletalMesh>(AnimMesh());
	if (RootBone && !RootBone->IsNone() && mesh && mesh->FindBone(*RootBone) >= 0)
	{
		UActor* channel = GetBoneAnimChannel(*RootBone, false);
		return channel && channel->IsAnimating() && !channel->bAnimFinished();
	}
	return IsAnimating();
}

void UActor::FinishAnim()
{
	if (bAnimLoop())
	{
		bAnimLoop() = false;
		bAnimFinished() = false;
	}

	if (StateFrame)
		StateFrame->SetLatentState(LatentRunState::FinishAnim);
}

void UActor::FinishAnim_HP(std::optional<NameString> RootBone)
{
	// Waiting on a bone channel's animation isn't supported; it plays on its own actor
	USkeletalMesh* mesh = UObject::TryCast<USkeletalMesh>(AnimMesh());
	if (RootBone && !RootBone->IsNone() && mesh && mesh->FindBone(*RootBone) >= 0)
		return;
	FinishAnim();
}

NameString UActor::GetAnimGroup(const NameString& sequence)
{
	if (AnimMesh())
	{
		MeshAnimSeq* seq = AnimMesh()->GetSequence(sequence);
		if (seq)
			return seq->Group;
	}
	return {};
}

// UnrealScript variables controlling animation:
// 
// Tweening means animating (using vertex interpolation) from the last animation's frame to the current animation's first frame
//
// Mesh          - the mesh the animation belongs to
// AnimSequence  - current active animation sequence
// AnimFrame     - how far we've gotten in an animation 0.0 to 1.0 for current animation, negative for interpolation from old animation when tweening
// AnimLast      - end point for AnimFrame (when to stop/loop). It is zero when only tweening (don't play the animation). It is the start of the last frame (1-1/numframes) when playing an animation
// AnimRate      - how far AnimFrame moves in 1 second (AnimFrame += AnimRate * timeElapsed). If negative it is a scale factor used to convert Velocity length to animation speed
// AnimMinRate   - the minimum animation speed when AnimRate is negative (negative AnimRate means it should use length(Velocity) * abs(AnimRate) as the anim speed)
// TweenRate     - how fast to move when AnimFrame is negative (AnimFrame += TweenRate * timeElapsed)
// OldAnimRate   - AnimRate from previous call to PlayAnim/LoopAnim/TweenAnim
// bAnimLoop     - true if the animation should loop when AnimLast is reached
// bAnimNotify   - true if animation notify events should be fired when animating
// bAnimFinished - true if AnimLast was reached and there's no looping

void UActor::PlayAnim(const NameString& sequence, float rate, float tweenTime)
{
	if (AnimMesh())
	{
		MeshAnimSeq* seq = AnimMesh()->GetSequence(sequence);
		if (seq)
		{
			SetTweenFromAnimFrame();

			AnimSequence() = sequence;

			if (seq->NumFrames > 1)
			{
				AnimFrame() = tweenTime > 0.0f ? -1.0f / seq->NumFrames : 0.0f;
				AnimLast() = 1.0f - 1.0f / seq->NumFrames;
				AnimRate() = rate * seq->Rate / seq->NumFrames;
				TweenRate() = tweenTime > 0.0f ? 1.0f / (tweenTime * seq->NumFrames) : 0.0f;
				bAnimNotify() = !seq->Notifys.empty();
				SetOldAnimRate(this, AnimRate());
			}
			else
			{
				// Special case for 1 frame animations. Simply keep drawing the animation for 0.1 second (or tween duration, if tweening).

				AnimFrame() = -1.0f;
				AnimLast() = 0.0f;
				AnimRate() = 0.0f;
				TweenRate() = tweenTime > 0.0f ? 1.0f / tweenTime : 10.0f;
				bAnimNotify() = false;
				SetOldAnimRate(this, 0.0f);
				AnimMinRate() = 0.0f;
			}

			bAnimLoop() = false;
			bAnimFinished() = false;
		}
	}
}

void UActor::PlayBlendAnim(const NameString& sequenceName, float rate, float tweenTime, int blendSlot)
{
	LogUnimplemented("Actor.PlayBlendAnim");
	if (blendSlot < 0 || blendSlot > 3)
	{
		LogMessage("Invalid channel for PlayBlendAnim!");
		return;
	}
	if (!Mesh())
	{
		LogMessage("No mesh for PlayBlendAnim");
		return;
	}

	MeshAnimSeq* sequence = Mesh()->GetSequence(sequenceName);
	if (!sequence)
	{
		LogMessage("Sequence not found for PlayBlendAnim");
		return;
	}

	int numFrames = sequence->NumFrames;
	float sequenceRate = sequence->Rate;

	SetTweenFromBlendAnimFrame(blendSlot);

	BlendAnimSequence()[blendSlot] = sequenceName;

	BlendAnimFrame()[blendSlot] = -1.0f / numFrames;

	BlendAnimRate()[blendSlot] = (rate * sequenceRate) / numFrames;

	BlendAnimLast()[blendSlot] = 1.0f - (1.0f / numFrames);

	if (BlendAnimLast()[blendSlot] == 0.0f)
	{
		BlendAnimRate()[blendSlot] = 0.0f;
		BlendAnimFrame()[blendSlot] = 0.0f;

		BlendTweenRate()[blendSlot] = (tweenTime <= 0.0f) ? 10.0f : (1.0f / tweenTime);
	}
	else if (tweenTime <= 0.0f)
	{
		if (tweenTime == -1.0f)
		{
			BlendAnimFrame()[blendSlot] = 0.0f;
			if (BlendAnimMinRate()[blendSlot] <= 0.0f)
			{
				if (BlendAnimMinRate()[blendSlot] == 0.0f)
				{
					BlendTweenRate()[blendSlot] = 1.0f / (numFrames * 0.025f);
				}
				else
				{
					float speed = length(Velocity());
					float computed = speed * (-BlendAnimMinRate()[blendSlot]);
					float minVal = BlendAnimRate()[blendSlot] * 0.5f;

					BlendTweenRate()[blendSlot] = std::max(computed, minVal);
				}
			}
			else
			{
				BlendTweenRate()[blendSlot] = BlendAnimMinRate()[blendSlot];
			}
		}
		else
		{
			BlendTweenRate()[blendSlot] = 0.0f;
			BlendAnimFrame()[blendSlot] = 0.001f;
		}
	}
	else
	{
		BlendTweenRate()[blendSlot] = 1.0f / (numFrames * tweenTime);
	}

	float oldX = SimBlendAnim()[blendSlot].x;
	float oldY = SimBlendAnim()[blendSlot].y;
	float oldZ = SimBlendAnim()[blendSlot].z;
	float oldW = SimBlendAnim()[blendSlot].w;

	SimBlendAnim()[blendSlot].z = BlendAnimFrame()[blendSlot] * 10000.0f;
	SimBlendAnim()[blendSlot].w = BlendAnimRate()[blendSlot] * 10000.0f;
	SimBlendAnim()[blendSlot].x = BlendTweenRate()[blendSlot] * 1000.0f;
	SimBlendAnim()[blendSlot].y = BlendAnimLast()[blendSlot] * 10000.0f;

	if (oldZ == SimBlendAnim()[blendSlot].z && oldW == SimBlendAnim()[blendSlot].w && oldX == SimBlendAnim()[blendSlot].x && oldY == SimBlendAnim()[blendSlot].y)
	{
		SimBlendAnim()[blendSlot].y += 1.0f;
	}

	OldBlendAnimRate()[blendSlot] = BlendAnimRate()[blendSlot];
}

void UActor::TweenBlendAnim(const NameString& sequenceName, float time, int blendSlot)
{
	if (blendSlot < 0 || blendSlot > 3)
	{
		LogMessage("Invalid channel for TweenBlendAnim!");
		return;
	}
	if (!Mesh())
	{
		LogMessage("No mesh for TweenBlendAnim");
		return;
	}

	MeshAnimSeq* sequence = Mesh()->GetSequence(sequenceName);
	if (!sequence || sequence->Name != sequenceName)
	{
		LogMessage("TweenBlendAnim: Sequence '" + sequenceName.ToString() + "' not found in mesh for slot " + std::to_string(blendSlot));
		return;
	}
	int numFrames = sequence->NumFrames;
	//LogMessage("TweenBlendAnim: seq='" + sequenceName.ToString() + "' slot=" + std::to_string(blendSlot) + " time=" + std::to_string(time) + " numFrames=" + std::to_string(numFrames) + " StartFrame=" + std::to_string(sequence->StartFrame));

	BlendAnimSequence()[blendSlot] = sequenceName;
	BlendAnimLast()[blendSlot] = 0.0;
	BlendAnimMinRate()[blendSlot] = 0.0;
	BlendAnimRate()[blendSlot] = 0.0;
	OldBlendAnimRate()[blendSlot] = 0.0;
	if (time <= 0.0)
	{
		BlendTweenRate()[blendSlot] = 0.0;
		BlendAnimFrame()[blendSlot] = 0.0;
	}
	else
	{
		BlendTweenRate()[blendSlot] = 1.0f / (numFrames * time);
		BlendAnimFrame()[blendSlot] = 1.0f / numFrames;
	}
	// Don't worry about simblendanim for now
	return;
}

void UActor::LoopAnim(const NameString& sequence, float rate, float tweenTime, float minRate)
{
	if (AnimMesh())
	{
		MeshAnimSeq* seq = AnimMesh()->GetSequence(sequence);
		if (seq)
		{
			if (AnimSequence() == sequence && IsAnimating() && bAnimLoop())
			{
				if (seq->NumFrames > 1)
				{
					AnimRate() = rate * seq->Rate / seq->NumFrames;
					AnimMinRate() = minRate * seq->Rate / seq->NumFrames;
					TweenRate() = tweenTime > 0.0f ? 1.0f / (tweenTime * seq->NumFrames) : 0.0f;
					SetOldAnimRate(this, AnimRate());
				}
			}
			else
			{
				SetTweenFromAnimFrame();

				AnimSequence() = sequence;
				if (seq->NumFrames > 1)
				{
					AnimFrame() = tweenTime > 0.0f ? -1.0f / seq->NumFrames : 0.0f;
					AnimLast() = 1.0f - 1.0f / seq->NumFrames;
					bAnimNotify() = !seq->Notifys.empty();
					AnimRate() = rate * seq->Rate / seq->NumFrames;
					AnimMinRate() = minRate * seq->Rate / seq->NumFrames;
					TweenRate() = tweenTime > 0.0f ? 1.0f / (tweenTime * seq->NumFrames) : 0.0f;
					SetOldAnimRate(this, AnimRate());
				}
				else
				{
					// Special case for 1 frame animations. Simply keep drawing the animation for 0.1 second (or tween duration, if tweening).

					AnimFrame() = -1.0f;
					AnimLast() = 0.0f;
					AnimRate() = 0.0f;
					TweenRate() = tweenTime > 0.0f ? 1.0f / tweenTime : 10.0f;
					bAnimNotify() = false;
					SetOldAnimRate(this, 0.0f);
					AnimMinRate() = 0.0f;
				}
				bAnimFinished() = false;
				bAnimLoop() = true;
			}
		}
	}
}

void UActor::TweenAnim(const NameString& sequence, float tweenTime)
{
	if (AnimMesh())
	{
		MeshAnimSeq* seq = AnimMesh()->GetSequence(sequence);
		if (seq)
		{
			SetTweenFromAnimFrame();

			AnimSequence() = sequence;
			AnimFrame() = tweenTime > 0.0f ? -1.0f / seq->NumFrames : 0.0f;
			AnimLast() = 0.0f;
			AnimRate() = 0.0f;
			AnimMinRate() = 0.0f;
			TweenRate() = tweenTime > 0.0f ? 1.0f / (tweenTime * seq->NumFrames) : 0.0f;
			SetOldAnimRate(this, AnimRate());
			bAnimNotify() = false;
			bAnimFinished() = false;
			bAnimLoop() = false;
		}
	}
}

// HP2 animation channels:
//
// An anim channel is an AnimChannel actor owned by the animated actor. It plays sequences of its owner's mesh on one
// bone (AnimBone - 1) and that bone's children. A channel's animation shows over the owner's until the owner plays
// with AT_Replace again; AT_Combine leaves the channels alone. Harry's upper body channel sets harry.HarryAnimType to
// AT_Combine while it is busy, so his movement anims don't cancel it. PlayAnim/LoopAnim with a RootBone play on a
// transient channel for that bone (cutscene "bone=" anims).

uint64_t UActor::NextAnimPlayStamp = 0;

void UActor::PlayAnim_HP(const NameString& Sequence, std::optional<float> Rate, std::optional<float> TweenTime, std::optional<EAnimType> Type, std::optional<NameString> RootBone)
{
	float rate = Rate ? *Rate : 1.0f;
	float tweenTime = TweenTime ? *TweenTime : 0.0f;
	UActor* channel = (RootBone && !RootBone->IsNone()) ? GetBoneAnimChannel(*RootBone, true) : nullptr;
	UActor* target = channel ? channel : this;
	if (!target->HasAnim(Sequence))
		return;

	target->PlayAnim(Sequence, rate, tweenTime);
	if (channel || IsAnimChannel() || !Type || *Type == EAnimType::AT_Replace)
		target->AnimPlayStamp = ++NextAnimPlayStamp;

	// RootBone 'Move' isn't a bone: the anim's root bone motion moves the actor (harry's climb anims)
	if (!channel)
	{
		if (RootBone && RootBone->ToString() == "Move")
			StartRootMotion(Sequence);
		else
			RootMotionActive = false;
	}
}

void UActor::LoopAnim_HP(const NameString& Sequence, std::optional<float> Rate, std::optional<float> TweenTime, std::optional<float> MinRate, std::optional<EAnimType> Type, std::optional<NameString> RootBone)
{
	float rate = Rate ? *Rate : 1.0f;
	float tweenTime = TweenTime ? *TweenTime : 0.0f;
	UActor* channel = (RootBone && !RootBone->IsNone()) ? GetBoneAnimChannel(*RootBone, true) : nullptr;
	UActor* target = channel ? channel : this;
	if (!target->HasAnim(Sequence))
		return;

	target->LoopAnim(Sequence, rate, tweenTime, MinRate ? *MinRate : 0.0f);
	if (channel || IsAnimChannel() || !Type || *Type == EAnimType::AT_Replace)
		target->AnimPlayStamp = ++NextAnimPlayStamp;

	if (!channel)
	{
		if (RootBone && RootBone->ToString() == "Move")
			StartRootMotion(Sequence);
		else
			RootMotionActive = false;
	}
}

void UActor::StartRootMotion(const NameString& sequence)
{
	USkeletalMesh* mesh = UObject::TryCast<USkeletalMesh>(Mesh());
	vec3 start;
	if (!mesh || !mesh->GetRootPosition(this, sequence, 0.0f, start))
	{
		RootMotionActive = false;
		return;
	}
	RootMotionActive = true;
	RootMotionSequence = sequence;
	RootMotionStart = start;
	RootMotionLast = start;
}

void UActor::TickRootMotion()
{
	if (!RootMotionActive)
		return;

	USkeletalMesh* mesh = UObject::TryCast<USkeletalMesh>(Mesh());
	vec3 position;
	if (!mesh || AnimSequence() != RootMotionSequence || !mesh->GetRootPosition(this, RootMotionSequence, std::max(AnimFrame(), 0.0f), position))
	{
		RootMotionActive = false;
		return;
	}

	// Move the actor by how far the root bone moved this tick, turned and scaled like the mesh
	vec3 delta = position - RootMotionLast;
	RootMotionLast = position;
	vec3 worldDelta = (USkeletalMesh::GetMeshToWorld(this, mesh) * vec4(delta, 0.0f)).xyz();
	vec3 vertical(0.0f, 0.0f, worldDelta.z);
	vec3 horizontal(worldDelta.x, worldDelta.y, 0.0f);
	if (worldDelta.z > 0.0f)
	{
		TryMove(vertical);
		TryMove(horizontal);
	}
	else
	{
		TryMove(horizontal);
		TryMove(vertical);
	}

	if (bAnimFinished())
		RootMotionActive = false;
}

bool UActor::IsAnimChannel()
{
	return Owner() && IsA("AnimChannel");
}

UMesh* UActor::AnimMesh()
{
	if (!Mesh() && engine->LaunchInfo.IsHarryPotter2() && IsAnimChannel())
		return Owner()->Mesh();
	return Mesh();
}

int UActor::GetAnimBone()
{
	static PropertyDataOffset offset = GetPropertyDataOffset("AnimBone");
	return offset.DataOffset != ~(size_t)0 ? Value<uint8_t>(offset) : 0;
}

void UActor::SetAnimBone(int value)
{
	static PropertyDataOffset offset = GetPropertyDataOffset("AnimBone");
	if (offset.DataOffset != ~(size_t)0)
		Value<uint8_t>(offset) = (uint8_t)clamp(value, 0, 255);
}

bool UActor::IsAnimTransient()
{
	static PropertyDataOffset offset = GetPropertyDataOffset("bAnimTransient");
	return offset.DataOffset != ~(size_t)0 && BoolValue(offset);
}

bool UActor::IsAnimNotReplaceable()
{
	static PropertyDataOffset offset = GetPropertyDataOffset("bAnimNotReplaceable");
	return offset.DataOffset != ~(size_t)0 && BoolValue(offset);
}

UActor* UActor::FindAnimChannel(int bone)
{
	for (UActor* child : ChildActors)
	{
		if (child && child->IsAnimChannel() && child->IsAnimTransient() && child->GetAnimBone() == bone + 1)
			return child;
	}
	return nullptr;
}

UActor* UActor::GetBoneAnimChannel(const NameString& RootBone, bool create)
{
	USkeletalMesh* mesh = UObject::TryCast<USkeletalMesh>(AnimMesh());
	int bone = mesh ? mesh->FindBone(RootBone) : -1;
	if (bone < 0)
		return nullptr; // Not a bone (HP2 also passes 'Move' here for the climb anims)

	UActor* channel = FindAnimChannel(bone);
	if (!channel && create)
	{
		UClass* channelClass = engine->packages->FindClass("Engine.AnimChannel");
		if (channelClass)
			channel = CreateAnimChannel(channelClass, EAnimType::AT_Combine, RootBone, true);
	}
	return channel;
}

void UActor::TickAnimation(float elapsed)
{
	if (StateFrame && StateFrame->GetLatentState() == LatentRunState::FinishAnim)
	{
		if (!IsAnimating() || AnimFrame() >= AnimLast())
			StateFrame->SetLatentState(LatentRunState::Continue);
	}

	for (int i = 0; elapsed > 0.0f && i < 10; i++)
	{
		// If AnimFrame is positive we are doing a normal animation. If it is negative we are doing a tween animation.
		float fromAnimTime = AnimFrame();
		if (fromAnimTime >= 0.0f)
		{
			// If AnimRate is positive we are animating at a fixed rate. If it is negative we animate based on velocity (using AnimRate as a speed scale factor)
			float animRate = (AnimRate() >= 0) ? AnimRate() : std::max(AnimMinRate(), -AnimRate() * length(Velocity()));
			if (animRate == 0.0f)
				break;

			// Find what time will we be at the end of the animation
			float toAnimTime = fromAnimTime + animRate * elapsed;

			// Stop at the next notify event, if any
			if (AnimMesh() && bAnimNotify())
			{
				MeshAnimSeq* seq = AnimMesh()->GetSequence(AnimSequence());
				if (seq)
				{
					bool foundEvent = false;
					for (const MeshAnimNotify& n : seq->Notifys)
					{
						if (n.Time > fromAnimTime && n.Time <= toAnimTime)
						{
							if (FindEventFunction(this, n.Function))
							{
								toAnimTime = n.Time;
								elapsed -= (toAnimTime - fromAnimTime) / animRate;
								AnimFrame() = toAnimTime;
								foundEvent = true;
								CallEvent(this, n.Function);
								break;
							}
						}
					}
					if (foundEvent)
						continue;
				}
			}

			// Looped animations got their AnimEnd notify event at the AnimLast point, NOT when the loop finishes!
			if (bAnimLoop() && AnimLast() > fromAnimTime && AnimLast() <= toAnimTime)
			{
				toAnimTime = AnimLast();
				elapsed -= (toAnimTime - fromAnimTime) / animRate;
				AnimFrame() = toAnimTime;

				if (StateFrame && StateFrame->GetLatentState() == LatentRunState::FinishAnim)
					StateFrame->SetLatentState(LatentRunState::Continue);

				CallEvent(this, EventName::AnimEnd);
				continue;
			}

			// Clamp elapsed time to the animation end. This differs for looping animations as they also have to take the last frame into account before looping.
			float animEndTime = bAnimLoop() ? 1.0f : AnimLast();
			if (toAnimTime < fromAnimTime) // This can happen if FinishAnim is called after a looping animation made it past the AnimLast point
			{
				toAnimTime = fromAnimTime;
				animEndTime = fromAnimTime;
				elapsed = 0.0f;
			}
			else if (toAnimTime >= animEndTime)
			{
				elapsed -= (animEndTime - fromAnimTime) / animRate;
				toAnimTime = animEndTime;
			}
			else
			{
				elapsed = 0.0f;
			}

			AnimFrame() = toAnimTime;

			if (toAnimTime == animEndTime)
			{
				if (bAnimLoop())
				{
					AnimFrame() = 0.0f;
				}
				else
				{
					AnimRate() = 0.0f;
					bAnimFinished() = true;
				}
			}

			if (!bAnimLoop() && fromAnimTime < animEndTime && toAnimTime >= animEndTime)
			{
				if (StateFrame && StateFrame->GetLatentState() == LatentRunState::FinishAnim)
					StateFrame->SetLatentState(LatentRunState::Continue);

				CallEvent(this, EventName::AnimEnd);
			}
		}
		else
		{
			float tweenRate = TweenRate();
			if (tweenRate == 0.0f)
				break;

			float toAnimTime = fromAnimTime + tweenRate * elapsed;

			float animEndTime = 0.0f;
			if (toAnimTime >= animEndTime)
			{
				elapsed -= (animEndTime - fromAnimTime) / tweenRate;
				toAnimTime = animEndTime;
			}
			else
			{
				elapsed = 0.0f;
			}

			AnimFrame() = toAnimTime;

			if (toAnimTime == animEndTime && AnimRate() == 0.0f)
			{
				if (StateFrame && StateFrame->GetLatentState() == LatentRunState::FinishAnim)
					StateFrame->SetLatentState(LatentRunState::Continue);

				bAnimFinished() = true;
				//engine->LogMessage("CallEvent(AnimEnd) for " + Class->FriendlyName.ToString() + "");
				CallEvent(this, EventName::AnimEnd);
			}
		}
	}
}

void UActor::TickBlendAnimation(float elapsed)
{
	for (int i = 0; elapsed > 0.0f && i < 4; i++)
	{
		if (BlendAnimSequence()[i].IsNone())
			continue;

		if (BlendAnimFrame()[i] >= BlendAnimLast()[i])
			continue;

		float oldFrame = BlendAnimFrame()[i];

		if (BlendAnimFrame()[i] < 0.0f)
		{
			BlendAnimFrame()[i] += elapsed * BlendTweenRate()[i];

			if (BlendAnimFrame()[i] < 0.0f)
				continue;

			BlendAnimFrame()[i] = 0.0f;

			elapsed = (BlendAnimFrame()[i] * elapsed) / (BlendAnimFrame()[i] - oldFrame);
			continue;
		}

		if (BlendAnimRate()[i] < 0.0f)
		{
			float speed = length(Velocity());

			float adjustedRate = -speed * BlendAnimRate()[i];

			float minRate = BlendAnimLast()[i];
			if (adjustedRate > minRate)
				adjustedRate = minRate;

			BlendAnimFrame()[i] += adjustedRate * elapsed;
		}
		else
		{
			BlendAnimFrame()[i] += BlendAnimRate()[i] * elapsed;
		}

		if (BlendAnimFrame()[i] >= BlendAnimLast()[i])
		{
			float endFrame = BlendAnimLast()[i];

			BlendAnimFrame()[i] = endFrame;
			BlendAnimRate()[i] = 0.0f;

			elapsed = ((BlendAnimFrame()[i] - endFrame) * elapsed) / (BlendAnimFrame()[i] - oldFrame);

			if (RemoteRole() < ENetRole::ROLE_SimulatedProxy)
			{
				SimBlendAnim()[i].z = BlendAnimFrame()[i] * 10000.0f;

				float rate = BlendAnimRate()[i] * 5000.0f;
				if (rate > 32767.0f)
					rate = 32767.0f;

				SimBlendAnim()[i].w = rate;
			}
		}
	}
}

void UActor::SetTweenFromAnimFrame()
{
	if (AnimMesh())
	{
		MeshAnimSeq* seq = AnimMesh()->GetSequence(AnimSequence());
		if (seq)
		{
			float animFrame = std::max(AnimFrame(), 0.0f) * seq->NumFrames;
			int frame0 = (int)animFrame;
			int frame1 = frame0 + 1;
			frame0 = frame0 % seq->NumFrames;
			frame1 = frame1 % seq->NumFrames;
			TweenFromAnimFrame.V0 = (seq->StartFrame + frame0) * AnimMesh()->FrameVerts;
			TweenFromAnimFrame.V1 = (seq->StartFrame + frame1) * AnimMesh()->FrameVerts;
			TweenFromAnimFrame.T = animFrame - (float)frame0;
			TweenFromAnimFrame.Sequence = seq->Name;
			TweenFromAnimFrame.Frame = std::max(AnimFrame(), 0.0f);
		}
		else // For safety. Should never happen.
		{
			TweenFromAnimFrame.V0 = 0;
			TweenFromAnimFrame.V1 = 0;
			TweenFromAnimFrame.T = -1.0f;
		}
	}
}

void UActor::SetTweenFromBlendAnimFrame(int slot)
{
	if (slot < 0 || slot > 3)
		return;

	if (!Mesh())
		return;

	if (BlendAnimSequence()[slot].IsNone())
	{
		TweenFromBlendAnimFrame[slot].V0 = 0;
		TweenFromBlendAnimFrame[slot].V1 = 0;
		TweenFromBlendAnimFrame[slot].T = -1.0f;
		return;
	}

	MeshAnimSeq* seq = Mesh()->GetSequence(BlendAnimSequence()[slot]);
	if (seq)
	{
		float frame = std::max(BlendAnimFrame()[slot], 0.0f) * seq->NumFrames;
		int frame0 = (int)frame;
		int frame1 = frame0 + 1;
		frame0 = frame0 % seq->NumFrames;
		frame1 = frame1 % seq->NumFrames;
		TweenFromBlendAnimFrame[slot].V0 = (seq->StartFrame + frame0) * Mesh()->FrameVerts;
		TweenFromBlendAnimFrame[slot].V1 = (seq->StartFrame + frame1) * Mesh()->FrameVerts;
		TweenFromBlendAnimFrame[slot].T = frame - (float)frame0;
	}
	else
	{
		TweenFromBlendAnimFrame[slot].V0 = 0;
		TweenFromBlendAnimFrame[slot].V1 = 0;
		TweenFromBlendAnimFrame[slot].T = -1.0f;
	}
}

UActor* UActor::CreateAnimChannel(UClass* NewClass, EAnimType Type, const NameString& RootBone, bool bTransient, bool bNotReplaceable)
{
	// The channel's initial state uses Owner right away (e.g. HP2's cHarryAnimChannel calls Owner.PlayIdle())
	UActor* animChannel = Spawn(NewClass, this, {}, {}, {});
	if (animChannel)
	{
		animChannel->SetAnimBone(BoneNumber(RootBone) + 1);
		animChannel->SetPropertyFromString("bAnimTransient", bTransient ? "True" : "False");
		animChannel->SetPropertyFromString("bAnimNotReplaceable", bNotReplaceable ? "True" : "False");
	}
	return animChannel;
}

int UActor::BoneNumber(const NameString& Bone)
{
	USkeletalMesh* mesh = UObject::TryCast<USkeletalMesh>(AnimMesh());
	return mesh ? mesh->FindBone(Bone) : -1;
}

NameString UActor::BoneName(int Bone)
{
	USkeletalMesh* mesh = UObject::TryCast<USkeletalMesh>(AnimMesh());
	if (mesh && Bone >= 0 && Bone < (int)mesh->RefSkeleton.size())
		return mesh->RefSkeleton[Bone].Name;
	return {};
}

bool UActor::GetBoneToWorld(int bone, mat4& boneToWorld)
{
	USkeletalMesh* mesh = UObject::TryCast<USkeletalMesh>(Mesh());
	if (!mesh || bone < 0 || bone >= (int)mesh->RefSkeleton.size())
		return false;

	Array<mat4> boneToMesh;
	mesh->GetBoneMatrices(this, boneToMesh);
	boneToWorld = USkeletalMesh::GetMeshToWorld(this, mesh) * boneToMesh[bone];
	return true;
}

vec3 UActor::BonePos(const NameString& Bone)
{
	mat4 boneToWorld;
	if (!GetBoneToWorld(BoneNumber(Bone), boneToWorld))
		return Location();
	return (boneToWorld * vec4(0.0f, 0.0f, 0.0f, 1.0f)).xyz();
}

static Rotator ProperRotatorFromAxes(vec3 x, vec3 y, vec3 z);

static Rotator RotatorFromAxes(vec3 x, vec3 y, vec3 z)
{
	// HP2's bones are mirrored (see USkeletalMesh::GetMeshToWorld). The original turns such a frame into a rotator with
	// FCoords::OrthoRotation: yaw and pitch from X, roll from where Y and Z point. For a mirrored frame that comes out
	// as the matching proper rotation turned half way round X. baseWand puts the wand tip and the spells at -Z of
	// WeaponRot, so this decides which end of the wand they come out of.
	if (dot(cross(x, y), z) < 0.0f)
	{
		Rotator r = ProperRotatorFromAxes(x, -y, z);
		r.Roll = 32768 - r.Roll;
		return r;
	}
	return ProperRotatorFromAxes(x, y, z);
}

static Rotator ProperRotatorFromAxes(vec3 x, vec3 y, vec3 z)
{
	// Yaw and pitch come from the X axis, roll from where the Y and Z axes ended up. The signs are picked by
	// round-tripping through Coords::Rotation so this matches the engine's own rotator convention.
	x = normalize(x);
	y = normalize(y);
	z = normalize(z);
	const float toUnreal = 32768.0f / 3.14159265359f;
	int yaw = (int)std::round(std::atan2(x.y, x.x) * toUnreal);
	int pitch = (int)std::round(std::atan2(x.z, std::sqrt(x.x * x.x + x.y * x.y)) * toUnreal);

	Rotator best;
	float bestError = 1e30f;
	for (int pitchSign : { 1, -1 })
	{
		Rotator r(pitch * pitchSign, yaw, 0);
		mat4 m = Coords::Rotation(r).ToMatrix();
		vec3 ry(m[4], m[5], m[6]);
		vec3 rz(m[8], m[9], m[10]);
		float roll = std::atan2(dot(z, ry), dot(y, ry));
		for (int rollSign : { 1, -1 })
		{
			Rotator c(r.Pitch, r.Yaw, (int)std::round(roll * rollSign * toUnreal));
			mat4 cm = Coords::Rotation(c).ToMatrix();
			float error = length(vec3(cm[0], cm[1], cm[2]) - x) + length(vec3(cm[4], cm[5], cm[6]) - y) + length(vec3(cm[8], cm[9], cm[10]) - z);
			if (error < bestError)
			{
				bestError = error;
				best = c;
			}
		}
	}
	return best;
}

void UActor::UpdateWeaponLocation()
{
	// HP2's Pawn.WeaponLoc and WeaponRot are where the held weapon (Harry's wand) is, "updated at every frame".
	// Scripts use them for the wand tip and for things Harry carries.
	USkeletalMesh* mesh = UObject::TryCast<USkeletalMesh>(Mesh());
	if (!mesh || mesh->WeaponBoneIndex >= mesh->RefSkeleton.size() || !IsA("Pawn"))
		return;

	static PropertyDataOffset locOffset = GetPropertyDataOffset("WeaponLoc");
	static PropertyDataOffset rotOffset = GetPropertyDataOffset("WeaponRot");
	if (locOffset.DataOffset == ~(size_t)0 || rotOffset.DataOffset == ~(size_t)0)
		return;

	Array<mat4> boneToMesh;
	mesh->GetBoneMatrices(this, boneToMesh);
	mat4 weaponToMesh;
	if (!mesh->GetWeaponToMesh(boneToMesh, weaponToMesh))
		return;

	mat4 weaponToWorld = USkeletalMesh::GetMeshToWorld(this, mesh) * weaponToMesh;
	Value<vec3>(locOffset) = (weaponToWorld * vec4(0.0f, 0.0f, 0.0f, 1.0f)).xyz();
	Value<Rotator>(rotOffset) = RotatorFromAxes(vec3(weaponToWorld[0], weaponToWorld[1], weaponToWorld[2]), vec3(weaponToWorld[4], weaponToWorld[5], weaponToWorld[6]), vec3(weaponToWorld[8], weaponToWorld[9], weaponToWorld[10]));
}

Rotator UActor::BoneRot(const NameString& Bone)
{
	mat4 boneToWorld;
	if (!GetBoneToWorld(BoneNumber(Bone), boneToWorld))
		return Rotation();
	return RotatorFromAxes(vec3(boneToWorld[0], boneToWorld[1], boneToWorld[2]), vec3(boneToWorld[4], boneToWorld[5], boneToWorld[6]), vec3(boneToWorld[8], boneToWorld[9], boneToWorld[10]));
}

UTexture* UActor::GetMultiskin(int index)
{
	if (engine->LaunchInfo.ue1Version > 219 && index >= 0 && index < 8)
		return MultiSkins()[index];
	else
		return nullptr;
}

vec3 UActor::GetRenderExtent()
{
	LogUnimplemented("Actor.GetRenderExtent");
	return vec3(100.0f);
}

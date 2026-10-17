
#include "Precomp.h"
#include "SkelInfoCommandlet.h"
#include "DebuggerApp.h"
#include "Engine.h"
#include "Packages/Engine/Actors/UActor.h"
#include "Packages/Engine/Resources/Level/ULevel.h"
#include "Packages/Engine/Resources/Mesh/USkeletalMesh.h"
#include "Packages/Engine/Resources/Mesh/UAnimation.h"
#include "Utils/StrTools.h"
#include "Packages/Core/UClass.h"

SkelInfoCommandlet::SkelInfoCommandlet()
{
	SetLongFormName("skelinfo");
	SetShortDescription("List skeletal mesh actors with their animation state and anim channels");
}

static std::string AnimState(UActor* actor)
{
	return "seq=" + actor->AnimSequence().ToString() + " frame=" + std::to_string(actor->AnimFrame()) + " rate=" + std::to_string(actor->AnimRate()) +
		" loop=" + std::to_string((int)actor->bAnimLoop()) + " finished=" + std::to_string((int)actor->bAnimFinished()) + " stamp=" + std::to_string(actor->AnimPlayStamp) +
		" state=" + actor->GetStateName().ToString();
}

void SkelInfoCommandlet::OnCommand(DebuggerApp* console, const std::string& args)
{
	if (!engine || !engine->Level)
	{
		console->WriteOutput("No level loaded" + console->NewLine());
		return;
	}

	for (UActor* actor : engine->Level->Actors)
	{
		USkeletalMesh* mesh = actor ? UObject::TryCast<USkeletalMesh>(actor->Mesh()) : nullptr;
		if (!mesh || actor->bDeleteMe())
			continue;
		if (!args.empty() && actor->Name.ToString().find(args) == std::string::npos && actor->Class->Name.ToString().find(args) == std::string::npos)
			continue;

		UAnimation* anim = mesh->GetAnimation(actor);
		console->WriteOutput(actor->Name.ToString() + " (" + actor->Class->Name.ToString() + ") mesh=" + mesh->Name.ToString() + " anim=" + (anim ? anim->Name.ToString() : "None") +
			" hidden=" + std::to_string((int)actor->bHidden()) + console->NewLine());
		console->WriteOutput("    " + AnimState(actor) + console->NewLine());
		for (UActor* child : actor->ChildActors)
		{
			if (!child || !child->IsAnimChannel())
				continue;
			int bone = child->GetAnimBone() - 1;
			std::string boneName = bone >= 0 && bone < (int)mesh->RefSkeleton.size() ? mesh->RefSkeleton[bone].Name.ToString() : "none";
			console->WriteOutput("    channel " + child->Name.ToString() + " (" + child->Class->Name.ToString() + ") bone=" + boneName +
				" notReplaceable=" + std::to_string((int)child->IsAnimNotReplaceable()) + " transient=" + std::to_string((int)child->IsAnimTransient()) + console->NewLine());
			console->WriteOutput("        " + AnimState(child) + console->NewLine());
		}
	}
}

void SkelInfoCommandlet::OnPrintHelp(DebuggerApp* console)
{
	console->WriteOutput("Syntax: skelinfo [actor or class name filter]" + console->NewLine());
}

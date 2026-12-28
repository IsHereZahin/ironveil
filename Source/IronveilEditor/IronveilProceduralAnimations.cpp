#include "IronveilProceduralAnimations.h"

#include "Animation/AnimMontage.h"
#include "Animation/AnimSequence.h"
#include "Animation/Skeleton.h"
#include "IronveilDropAnimations.h"
#include "IronveilEditorAssets.h"
#include "IronveilPoseCraft.h"

namespace IronveilProceduralAnimationsDetail
{
	using namespace IronveilPoseCraft;

	/**
	 * A grenade throw from Base, the pose the hold style stands in (frame 0). One arm (the left, beside a weapon in the
	 * right hand; the right with the hands free) cocks the grenade beside the head, holds it there while the player
	 * aims, throws it forward and up, follows through and comes back. Offsets are from the throwing shoulder, in
	 * component space.
	 */
	bool BuildThrow(const FString& Name, USkeleton* Skeleton, const UAnimSequence& Base, bool bLeftHand)
	{
		const FReferenceSkeleton& Bones = Skeleton->GetReferenceSkeleton();
		const FName Upper = bLeftHand ? TEXT("upperarm_l") : TEXT("upperarm_r");
		const FName Lower = bLeftHand ? TEXT("lowerarm_l") : TEXT("lowerarm_r");
		const FName Hand = bLeftHand ? TEXT("hand_l") : TEXT("hand_r");

		FPose Rest(Bones);
		Rest.TakeFrom(Base, 0.0);
		const FVector Shoulder = Rest.Position(Upper);

		auto ArmAt = [&](const FVector& HandOffset, const FVector& ElbowOffset)
		{
			FPose Pose(Bones);
			Pose.TakeFrom(Base, 0.0);
			Pose.Reach(Upper, Lower, Hand, Shoulder + Side(HandOffset, bLeftHand), Shoulder + Side(ElbowOffset, bLeftHand));
			return Pose.GetLocal();
		};
		const TArray<FTransform> Cocked = ArmAt(FVector(10.f, -20.f, 24.f), FVector(34.f, -12.f, -14.f));
		const TArray<FKeyPose> Keys = {
			{ 0.f, Rest.GetLocal() },
			{ 0.2f, Cocked },
			{ 0.3f, Cocked },
			{ 0.42f, ArmAt(FVector(2.f, 46.f, 30.f), FVector(22.f, 6.f, -26.f)) },
			{ 0.58f, ArmAt(FVector(-8.f, 38.f, -14.f), FVector(26.f, 12.f, -34.f)) },
			{ 0.85f, Rest.GetLocal() },
		};
		UAnimSequence* Clip = WriteClip(Name + TEXT("_Clip"), Skeleton, Keys);
		const TArray<FMontageSection> Sections = {
			{ TEXT("Cock"), 0.f, TEXT("Hold") },
			{ TEXT("Hold"), 0.2f, TEXT("Hold") },
			{ TEXT("Throw"), 0.3f, NAME_None },
		};
		return MakeSectionedMontage(Name, Clip, Skeleton, Sections) != nullptr;
	}
}

bool IronveilProceduralAnimations::Build(USkeleton* Skeleton)
{
	using namespace IronveilProceduralAnimationsDetail;

	if (!Skeleton)
	{
		return false;
	}
	bool bOk = true;
	struct FThrowSource
	{
		const TCHAR* Montage;
		FString BaseClip;
		bool bLeftHand;
	};
	const FThrowSource Throws[] = {
		{ TEXT("AM_Rifle_Throw"), TEXT("/Game/Characters/Animations/A_Rifle_Aim"), true },
		{ TEXT("AM_Pistol_Throw"), TEXT("/Game/Characters/Animations/A_Pistol_Aim"), true },
		{ TEXT("AM_Unarmed_Throw"), TEXT("/Game/Characters/Animations/A_Unarmed_Idle"), false },
	};
	for (const FThrowSource& Throw : Throws)
	{
		const UAnimSequence* Base = LoadClip(Throw.BaseClip);
		bOk &= Base && BuildThrow(Throw.Montage, Skeleton, *Base, Throw.bLeftHand);
	}
	bOk &= IronveilDropAnimations::Build(Skeleton);
	return bOk;
}

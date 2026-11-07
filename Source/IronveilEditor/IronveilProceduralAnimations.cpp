#include "IronveilProceduralAnimations.h"

#include "Animation/AnimData/IAnimationDataController.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimSequence.h"
#include "Animation/Skeleton.h"
#include "Factories/AnimMontageFactory.h"
#include "IronveilEditorAssets.h"
#include "Misc/PackageName.h"
#include "TwoBoneIK.h"
#include "UObject/Package.h"

namespace
{
	const FString OutputRoot = TEXT("/Game/Characters/Animations");
	const FString MannequinAnims = TEXT("/Game/Characters/Mannequins/Anims");
	constexpr int32 FramesPerSecond = 30;

	/**
	 * A whole-skeleton pose: every bone's transform relative to its parent (what a clip stores) and in component space
	 * (where poses are easy to reason about: X to the body's left, Y forward, Z up on the mannequin's rest pose).
	 */
	class FPose
	{
	public:
		explicit FPose(const FReferenceSkeleton& InBones)
			: Bones(&InBones)
			, Local(InBones.GetRefBonePose())
		{
			UpdateComponent();
		}

		/** The pose a clip holds at Time. */
		void TakeFrom(const UAnimSequence& Clip, double Time)
		{
			const FAnimExtractContext Context(Time);
			for (int32 Index = 0; Index < Local.Num(); ++Index)
			{
				Clip.GetBoneTransform(Local[Index], FSkeletonPoseBoneIndex(Index), Context, /*bUseRawData*/ false);
			}
			UpdateComponent();
		}

		int32 Find(FName Bone) const
		{
			const int32 Index = Bones->FindBoneIndex(Bone);
			ensureMsgf(Index != INDEX_NONE, TEXT("No bone %s"), *Bone.ToString());
			return Index;
		}

		FVector Position(FName Bone) const { return Component[Find(Bone)].GetLocation(); }

		/** Turns Bone, and so everything it carries, by Rotation about the bone's own position, in component space. */
		void Turn(FName Bone, const FQuat& Rotation)
		{
			const int32 Index = Find(Bone);
			FTransform Turned = Component[Index];
			Turned.SetRotation(Rotation * Turned.GetRotation());
			SetComponent(Index, Turned);
		}

		/** Sets Bone's facing in component space, carrying what hangs from it. */
		void Orient(FName Bone, const FQuat& Rotation)
		{
			const int32 Index = Find(Bone);
			FTransform Turned = Component[Index];
			Turned.SetRotation(Rotation);
			SetComponent(Index, Turned);
		}

		/** Takes the parent-relative pose of everything under Bone (not Bone itself) from Other: a hand's grip. */
		void CopyBelow(FName Bone, const FPose& Other)
		{
			const int32 Top = Find(Bone);
			for (int32 Index = Top + 1; Index < Local.Num(); ++Index)
			{
				if (Bones->BoneIsChildOf(Index, Top))
				{
					Local[Index] = Other.Local[Index];
				}
			}
			UpdateComponent();
		}

		const FTransform& Transform(FName Bone) const { return Component[Find(Bone)]; }

		/** Moves Bone, and everything it carries, by Offset in component space. */
		void Shift(FName Bone, const FVector& Offset)
		{
			const int32 Index = Find(Bone);
			FTransform Moved = Component[Index];
			Moved.AddToTranslation(Offset);
			SetComponent(Index, Moved);
		}

		/**
		 * Two-bone IK: the limb Upper-Lower-End reaches for Target with its middle joint toward JointTarget; the end
		 * bone keeps its angle to the limb (a wrist stays a wrist).
		 */
		void Reach(FName Upper, FName Lower, FName End, const FVector& Target, const FVector& JointTarget)
		{
			const int32 UpperIndex = Find(Upper);
			const int32 LowerIndex = Find(Lower);
			const int32 EndIndex = Find(End);
			FTransform UpperTransform = Component[UpperIndex];
			FTransform LowerTransform = Component[LowerIndex];
			FTransform EndTransform = Component[EndIndex];
			AnimationCore::SolveTwoBoneIK(UpperTransform, LowerTransform, EndTransform, JointTarget, Target,
				/*bAllowStretching*/ false, /*StartStretchRatio*/ 1.0, /*MaxStretchScale*/ 1.0);
			SetComponent(UpperIndex, UpperTransform);
			SetComponent(LowerIndex, LowerTransform);
		}

		const TArray<FTransform>& GetLocal() const { return Local; }

	private:
		void SetComponent(int32 Index, const FTransform& Transform)
		{
			const int32 Parent = Bones->GetParentIndex(Index);
			Local[Index] = Parent == INDEX_NONE ? Transform : Transform.GetRelativeTransform(Component[Parent]);
			UpdateComponent();
		}

		void UpdateComponent()
		{
			Component.SetNum(Local.Num());
			for (int32 Index = 0; Index < Local.Num(); ++Index)
			{
				const int32 Parent = Bones->GetParentIndex(Index);
				Component[Index] = Parent == INDEX_NONE ? Local[Index] : Local[Index] * Component[Parent];
			}
		}

		const FReferenceSkeleton* Bones;
		TArray<FTransform> Local;
		TArray<FTransform> Component;
	};

	struct FKeyPose
	{
		float Time = 0.f;
		TArray<FTransform> Local;
	};

	/** Eases in and out, so a move between key poses starts and stops softly. */
	float Ease(float Alpha)
	{
		const float A = FMath::Clamp(Alpha, 0.f, 1.f);
		return A * A * (3.f - 2.f * A);
	}

	/** Samples the key poses at 30 frames a second into a new clip. */
	UAnimSequence* WriteClip(const FString& Name, USkeleton* Skeleton, const TArray<FKeyPose>& Keys)
	{
		UPackage* Package = Keys.Num() >= 2 ? IronveilEditorAssets::MakeFreshPackage(OutputRoot / Name, FPackageName::GetAssetPackageExtension()) : nullptr;
		if (!Package)
		{
			return nullptr;
		}
		UAnimSequence* Clip = NewObject<UAnimSequence>(Package, *Name, RF_Public | RF_Standalone);
		Clip->SetSkeleton(Skeleton);

		const FReferenceSkeleton& Bones = Skeleton->GetReferenceSkeleton();
		const int32 BoneCount = Bones.GetNum();
		const int32 Frames = FMath::Max(1, FMath::RoundToInt(Keys.Last().Time * FramesPerSecond));
		TArray<TArray<FVector>> Positions;
		TArray<TArray<FQuat>> Rotations;
		TArray<TArray<FVector>> Scales;
		Positions.SetNum(BoneCount);
		Rotations.SetNum(BoneCount);
		Scales.SetNum(BoneCount);
		for (int32 Frame = 0; Frame <= Frames; ++Frame)
		{
			const float Time = static_cast<float>(Frame) / FramesPerSecond;
			int32 Next = 1;
			while (Next < Keys.Num() - 1 && Keys[Next].Time < Time)
			{
				++Next;
			}
			const FKeyPose& From = Keys[Next - 1];
			const FKeyPose& To = Keys[Next];
			const float Alpha = Ease((Time - From.Time) / FMath::Max(To.Time - From.Time, UE_KINDA_SMALL_NUMBER));
			for (int32 Bone = 0; Bone < BoneCount; ++Bone)
			{
				const FTransform& A = From.Local[Bone];
				const FTransform& B = To.Local[Bone];
				Positions[Bone].Add(FMath::Lerp(A.GetTranslation(), B.GetTranslation(), Alpha));
				Rotations[Bone].Add(FQuat::Slerp(A.GetRotation(), B.GetRotation(), Alpha).GetNormalized());
				Scales[Bone].Add(FMath::Lerp(A.GetScale3D(), B.GetScale3D(), Alpha));
			}
		}

		IAnimationDataController& Controller = Clip->GetController();
		Controller.InitializeModel();
		Controller.OpenBracket(FText::FromString(Name), /*bShouldTransact*/ false);
		Controller.SetFrameRate(FFrameRate(FramesPerSecond, 1), false);
		Controller.SetNumberOfFrames(FFrameNumber(Frames), false);
		Controller.RemoveAllBoneTracks(false);
		bool bOk = true;
		for (int32 Bone = 0; Bone < BoneCount; ++Bone)
		{
			const FName BoneName = Bones.GetBoneName(Bone);
			bOk &= Controller.AddBoneCurve(BoneName, false);
			bOk &= Controller.SetBoneTrackKeys(BoneName, Positions[Bone], Rotations[Bone], Scales[Bone], false);
		}
		Controller.NotifyPopulated();
		Controller.CloseBracket(false);
		if (!bOk)
		{
			UE_LOG(LogIronveilContent, Error, TEXT("%s: could not write its bone tracks."), *Name);
			return nullptr;
		}
		return IronveilEditorAssets::SaveAsset(Clip) ? Clip : nullptr;
	}

	struct FMontageSection
	{
		FName Name;
		float Start = 0.f;
		/** The section played after this one; itself for a loop, none to end the montage. */
		FName Next;
	};

	UAnimMontage* MakeSectionedMontage(const FString& Name, UAnimSequence* Clip, USkeleton* Skeleton, const TArray<FMontageSection>& Sections)
	{
		UPackage* Package = (Clip && !Sections.IsEmpty()) ? IronveilEditorAssets::MakeFreshPackage(OutputRoot / Name, FPackageName::GetAssetPackageExtension()) : nullptr;
		if (!Package)
		{
			return nullptr;
		}
		UAnimMontageFactory* Factory = NewObject<UAnimMontageFactory>();
		Factory->SourceAnimation = Clip;
		Factory->TargetSkeleton = Skeleton;
		UAnimMontage* Montage = Cast<UAnimMontage>(Factory->FactoryCreateNew(UAnimMontage::StaticClass(), Package, *Name,
			RF_Public | RF_Standalone | RF_Transactional, nullptr, GWarn));
		if (!Montage || Montage->CompositeSections.IsEmpty())
		{
			return nullptr;
		}
		Montage->BlendIn.SetBlendTime(0.12f);
		Montage->BlendOut.SetBlendTime(0.2f);
		// The factory's one section becomes the first; the rest are added after it.
		Montage->CompositeSections[0].SectionName = Sections[0].Name;
		for (int32 Index = 1; Index < Sections.Num(); ++Index)
		{
			Montage->AddAnimCompositeSection(Sections[Index].Name, Sections[Index].Start);
		}
		for (const FMontageSection& Section : Sections)
		{
			const int32 SectionIndex = Montage->GetSectionIndex(Section.Name);
			if (SectionIndex == INDEX_NONE)
			{
				UE_LOG(LogIronveilContent, Error, TEXT("%s: section %s was not added."), *Name, *Section.Name.ToString());
				return nullptr;
			}
			Montage->CompositeSections[SectionIndex].NextSectionName = Section.Next;
		}
		return IronveilEditorAssets::SaveAsset(Montage) ? Montage : nullptr;
	}

	UAnimSequence* LoadClip(const FString& PackageName)
	{
		UAnimSequence* Clip = LoadObject<UAnimSequence>(nullptr, *(PackageName + TEXT(".") + FPackageName::GetShortName(PackageName)));
		if (!Clip)
		{
			UE_LOG(LogIronveilContent, Error, TEXT("Missing source clip %s."), *PackageName);
		}
		return Clip;
	}

	/** Mirrors a component-space offset across the body's middle (X runs to the body's left). */
	FVector Side(const FVector& Offset, bool bLeft)
	{
		return bLeft ? Offset : FVector(-Offset.X, Offset.Y, Offset.Z);
	}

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

	/** Turns forward (+Y) up by Degrees, about the body's side-to-side axis. */
	FQuat Lift(float Degrees)
	{
		const float Radians = FMath::DegreesToRadians(Degrees);
		return FQuat::FindBetweenNormals(FVector(0.f, 1.f, 0.f), FVector(0.f, FMath::Cos(Radians), FMath::Sin(Radians)));
	}

	/** Rolls the body's left side (+X) up by Degrees, about the forward axis. */
	FQuat Roll(float Degrees)
	{
		const float Radians = FMath::DegreesToRadians(Degrees);
		return FQuat::FindBetweenNormals(FVector(1.f, 0.f, 0.f), FVector(FMath::Cos(Radians), 0.f, FMath::Sin(Radians)));
	}

	// The prone body, in component space (the floor at Z = 0). The hips lie a little ahead of the capsule's middle so
	// the body, from the head to the feet, is centred on it.
	constexpr float PronePelvisForward = 8.f;
	constexpr float PronePelvisHeight = 13.f;
	constexpr float ProneAnkleHeight = 12.f;
	/** Free hands: the wrists rest this high, ahead of the shoulders. */
	constexpr float ProneWristHeight = 9.f;
	constexpr float ProneCrawlCycleSeconds = 1.2f;
	constexpr float ProneBreathSeconds = 2.4f;

	/**
	 * The prone body at crawl phase Phase (-1 to 1: 1 draws the left knee up and reaches the left elbow forward, -1
	 * the right; 0 lies still) with the chest Breath (0 to 1) of a breath up.
	 */
	FPose PronePose(const FReferenceSkeleton& Bones, const FPose& Base, bool bArmed, float Phase, float Breath)
	{
		// From the rest pose (straight, square), not Base, whose stance twists the hips and chest; only the grips come
		// from Base.
		FPose Pose(Bones);
		Pose.CopyBelow(TEXT("hand_l"), Base);
		Pose.CopyBelow(TEXT("hand_r"), Base);

		// Face down along the ground, the hips rolling toward the knee being drawn up.
		Pose.Turn(TEXT("pelvis"), FQuat::FindBetweenNormals(FVector::UpVector, FVector(0.f, 1.f, 0.f)));
		Pose.Turn(TEXT("pelvis"), Roll(7.f * Phase));
		Pose.Shift(TEXT("pelvis"), FVector(0.f, PronePelvisForward, PronePelvisHeight) - Pose.Position(TEXT("pelvis")));

		// The chest up on the elbows, the head up to look ahead.
		Pose.Turn(TEXT("spine_03"), Lift(8.f));
		Pose.Turn(TEXT("spine_05"), Lift(10.f + 1.5f * Breath));
		Pose.Turn(TEXT("neck_01"), Lift(30.f));
		Pose.Turn(TEXT("head"), Lift(32.f));

		// The legs: straight back and a little apart, or (crawling) one knee drawn up and out to the side. The feet
		// point back and out, toes down.
		auto PlaceLeg = [&Pose](bool bLeft, float Draw)
		{
			const TCHAR* Suffix = bLeft ? TEXT("_l") : TEXT("_r");
			const FName Thigh(FString(TEXT("thigh")) + Suffix);
			const FName Calf(FString(TEXT("calf")) + Suffix);
			const FName Foot(FString(TEXT("foot")) + Suffix);
			const FName Ball(FString(TEXT("ball")) + Suffix);
			const FVector Hip = Pose.Position(Thigh);
			const FVector Straight(15.f, -84.f, 0.f);
			const FVector Drawn(34.f, -52.f, 0.f);
			FVector Ankle = Hip + Side(FMath::Lerp(Straight, Drawn, Draw), bLeft);
			Ankle.Z = ProneAnkleHeight;
			// Straight, the knee faces the ground; drawn up, it points out to the side.
			const FVector KneeDown = Hip + Side(FVector(8.f, -42.f, 0.f), bLeft) + FVector(0.f, 0.f, -60.f);
			const FVector KneeOut = Hip + Side(FVector(70.f, -25.f, 0.f), bLeft);
			Pose.Reach(Thigh, Calf, Foot, Ankle, FMath::Lerp(KneeDown, KneeOut, Draw));
			const FVector Toes = (Pose.Position(Ball) - Pose.Position(Foot)).GetSafeNormal();
			const FVector Wanted = Side(FVector(0.45f, -0.55f, -0.7f), bLeft).GetSafeNormal();
			Pose.Turn(Foot, FQuat::FindBetweenNormals(Toes, Wanted));
		};
		PlaceLeg(true, FMath::Max(Phase, 0.f));
		PlaceLeg(false, FMath::Max(-Phase, 0.f));

		const FVector LeftShoulder = Pose.Position(TEXT("upperarm_l"));
		const FVector RightShoulder = Pose.Position(TEXT("upperarm_r"));
		if (bArmed)
		{
			// The weapon held as Base holds it, at the same place before the eyes, so it stays level and on the sights;
			// the elbows rest on the ground, reaching a little in turn as the body crawls.
			const FTransform BaseRight = Base.Transform(TEXT("hand_r"));
			const FTransform LeftInRight = Base.Transform(TEXT("hand_l")).GetRelativeTransform(BaseRight);
			const FVector HandFromHead = BaseRight.GetLocation() - Base.Position(TEXT("head"));
			const FVector Sway(0.f, 3.f * Phase, 0.f);
			const FTransform Right(BaseRight.GetRotation(), Pose.Position(TEXT("head")) + HandFromHead + Sway);
			const FTransform Left = LeftInRight * Right;
			Pose.Reach(TEXT("upperarm_r"), TEXT("lowerarm_r"), TEXT("hand_r"), Right.GetLocation(),
				RightShoulder + Side(FVector(22.f, 10.f - 12.f * Phase, -45.f), false));
			Pose.Orient(TEXT("hand_r"), Right.GetRotation());
			Pose.Reach(TEXT("upperarm_l"), TEXT("lowerarm_l"), TEXT("hand_l"), Left.GetLocation(),
				LeftShoulder + Side(FVector(22.f, 10.f + 12.f * Phase, -45.f), true));
			Pose.Orient(TEXT("hand_l"), Left.GetRotation());
		}
		else
		{
			// Forearms on the ground ahead of the shoulders; crawling, each elbow reaches forward in turn.
			auto PlaceArm = [&Pose](bool bLeft, const FVector& Shoulder, float Reach)
			{
				const TCHAR* Suffix = bLeft ? TEXT("_l") : TEXT("_r");
				FVector Wrist = Shoulder + Side(FVector(-6.f, 36.f + 14.f * Reach, 0.f), bLeft);
				Wrist.Z = ProneWristHeight;
				Pose.Reach(FName(FString(TEXT("upperarm")) + Suffix), FName(FString(TEXT("lowerarm")) + Suffix), FName(FString(TEXT("hand")) + Suffix),
					Wrist, Shoulder + Side(FVector(20.f, 5.f + 10.f * Reach, -50.f), bLeft));
			};
			PlaceArm(true, LeftShoulder, Phase);
			PlaceArm(false, RightShoulder, -Phase);
		}
		return Pose;
	}
}

IronveilProceduralAnimations::FProneClips IronveilProceduralAnimations::BuildProne(USkeleton* Skeleton, const FString& StyleName, const UAnimSequence& BaseClip, bool bArmed)
{
	FProneClips Clips;
	if (!Skeleton)
	{
		return Clips;
	}
	const FReferenceSkeleton& Bones = Skeleton->GetReferenceSkeleton();
	FPose Base(Bones);
	Base.TakeFrom(BaseClip, 0.0);

	const FPose Still = PronePose(Bones, Base, bArmed, 0.f, 0.f);
	// Where the body lies, for fitting the prone hitboxes (AIronveilCharacter) and checking the arms reach their targets.
	for (const TCHAR* Bone : { TEXT("pelvis"), TEXT("spine_05"), TEXT("head"), TEXT("hand_r"), TEXT("hand_l"), TEXT("lowerarm_r"), TEXT("foot_l"), TEXT("ball_l") })
	{
		UE_LOG(LogIronveilContent, Display, TEXT("  %s prone: %s at %s"), *StyleName, Bone, *Still.Position(Bone).ToCompactString());
	}
	const TArray<FKeyPose> IdleKeys = {
		{ 0.f, Still.GetLocal() },
		{ ProneBreathSeconds * 0.5f, PronePose(Bones, Base, bArmed, 0.f, 1.f).GetLocal() },
		{ ProneBreathSeconds, Still.GetLocal() },
	};
	Clips.Idle = WriteClip(FString::Printf(TEXT("A_%s_Prone_Idle"), *StyleName), Skeleton, IdleKeys);

	const TArray<FKeyPose> CrawlKeys = {
		{ 0.f, PronePose(Bones, Base, bArmed, 1.f, 0.f).GetLocal() },
		{ ProneCrawlCycleSeconds * 0.5f, PronePose(Bones, Base, bArmed, -1.f, 0.f).GetLocal() },
		{ ProneCrawlCycleSeconds, PronePose(Bones, Base, bArmed, 1.f, 0.f).GetLocal() },
	};
	Clips.Crawl = WriteClip(FString::Printf(TEXT("A_%s_Prone_Crawl"), *StyleName), Skeleton, CrawlKeys);
	return Clips;
}

/**
 * The vault (AM_Vault), for the upper-body slot while the movement carries the body over the top: the chest pitches
 * forward and both hands plant on the sill or wall top in front, the body passes over them as they push down and back,
 * and the arms come back as the feet land. Hand and elbow offsets are from each shoulder, in component space.
 */
static bool BuildVault(USkeleton* Skeleton, const UAnimSequence& Base)
{
	const FReferenceSkeleton& Bones = Skeleton->GetReferenceSkeleton();
	FPose Rest(Bones);
	Rest.TakeFrom(Base, 0.0);
	auto PoseAt = [&](float Lean, const FVector& Hand, const FVector& Elbow)
	{
		FPose Pose(Bones);
		Pose.TakeFrom(Base, 0.0);
		// The chest pitches forward over the top, the bend shared between the lower and upper back.
		Pose.Turn(TEXT("spine_02"), Lift(-Lean * 0.5f));
		Pose.Turn(TEXT("spine_04"), Lift(-Lean * 0.5f));
		for (const bool bLeft : { true, false })
		{
			const FName Upper = bLeft ? TEXT("upperarm_l") : TEXT("upperarm_r");
			const FName Lower = bLeft ? TEXT("lowerarm_l") : TEXT("lowerarm_r");
			const FName HandBone = bLeft ? TEXT("hand_l") : TEXT("hand_r");
			const FVector Shoulder = Pose.Position(Upper);
			Pose.Reach(Upper, Lower, HandBone, Shoulder + Side(Hand, bLeft), Shoulder + Side(Elbow, bLeft));
		}
		return Pose.GetLocal();
	};
	const TArray<FKeyPose> Keys = {
		{ 0.f, Rest.GetLocal() },
		// Reaching for the top, hands out in front at waist height.
		{ 0.12f, PoseAt(22.f, FVector(8.f, 42.f, -34.f), FVector(28.f, 10.f, -20.f)) },
		// Planted: the body comes over the hands.
		{ 0.32f, PoseAt(30.f, FVector(10.f, 16.f, -52.f), FVector(30.f, -6.f, -24.f)) },
		// Pushing off, the hands now behind.
		{ 0.5f, PoseAt(18.f, FVector(14.f, -12.f, -48.f), FVector(28.f, -24.f, -14.f)) },
		{ 0.75f, Rest.GetLocal() },
	};
	UAnimSequence* Clip = WriteClip(TEXT("AM_Vault_Clip"), Skeleton, Keys);
	const TArray<FMontageSection> Sections = { { TEXT("Vault"), 0.f, NAME_None } };
	return MakeSectionedMontage(TEXT("AM_Vault"), Clip, Skeleton, Sections) != nullptr;
}

bool IronveilProceduralAnimations::Build(USkeleton* Skeleton)
{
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
		{ TEXT("AM_Rifle_Throw"), MannequinAnims / TEXT("Rifle/MF_Rifle_Idle_ADS"), true },
		{ TEXT("AM_Pistol_Throw"), MannequinAnims / TEXT("Pistol/MF_Pistol_Idle_ADS"), true },
		{ TEXT("AM_Unarmed_Throw"), MannequinAnims / TEXT("Unarmed/MM_Idle"), false },
	};
	for (const FThrowSource& Throw : Throws)
	{
		const UAnimSequence* Base = LoadClip(Throw.BaseClip);
		bOk &= Base && BuildThrow(Throw.Montage, Skeleton, *Base, Throw.bLeftHand);
	}
	if (const UAnimSequence* Standing = LoadClip(MannequinAnims / TEXT("Unarmed/MM_Idle")))
	{
		bOk &= BuildVault(Skeleton, *Standing);
	}
	else
	{
		bOk = false;
	}
	return bOk;
}

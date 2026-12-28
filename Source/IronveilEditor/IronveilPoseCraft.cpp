#include "IronveilPoseCraft.h"

#include "Animation/AnimData/IAnimationDataController.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimSequence.h"
#include "Engine/SkeletalMesh.h"
#include "Factories/AnimMontageFactory.h"
#include "IronveilEditorAssets.h"
#include "Misc/PackageName.h"
#include "TwoBoneIK.h"
#include "UObject/Package.h"

namespace IronveilPoseCraft
{
	static const FString OutputRoot = TEXT("/Game/Characters/Animations");

	FPose::FPose(const FReferenceSkeleton& InBones)
		: Bones(&InBones)
		, Local(InBones.GetRefBonePose())
	{
		UpdateComponent();
	}

	void FPose::TakeFrom(const UAnimSequence& Clip, double Time)
	{
		const FAnimExtractContext Context(Time);
		for (int32 Index = 0; Index < Local.Num(); ++Index)
		{
			Clip.GetBoneTransform(Local[Index], FSkeletonPoseBoneIndex(Index), Context, /*bUseRawData*/ false);
		}
		UpdateComponent();
	}

	void FPose::TakeFrom(const TArray<FTransform>& InLocal)
	{
		check(InLocal.Num() == Local.Num());
		Local = InLocal;
		UpdateComponent();
	}

	int32 FPose::Find(FName Bone) const
	{
		const int32 Index = Bones->FindBoneIndex(Bone);
		ensureMsgf(Index != INDEX_NONE, TEXT("No bone %s"), *Bone.ToString());
		return Index;
	}

	void FPose::Turn(FName Bone, const FQuat& Rotation)
	{
		const int32 Index = Find(Bone);
		FTransform Turned = Component[Index];
		Turned.SetRotation(Rotation * Turned.GetRotation());
		SetComponent(Index, Turned);
	}

	void FPose::Orient(FName Bone, const FQuat& Rotation)
	{
		const int32 Index = Find(Bone);
		FTransform Turned = Component[Index];
		Turned.SetRotation(Rotation);
		SetComponent(Index, Turned);
	}

	void FPose::CopyBelow(FName Bone, const FPose& Other)
	{
		const int32 Top = Find(Bone);
		for (int32 Index = Top + 1; Index < Local.Num(); ++Index)
		{
			if (Bones->BoneIsChildOf(Index, Top))
			{
				Local[Index].SetRotation(Other.Local[Index].GetRotation());
			}
		}
		UpdateComponent();
	}

	void FPose::Shift(FName Bone, const FVector& Offset)
	{
		const int32 Index = Find(Bone);
		FTransform Moved = Component[Index];
		Moved.AddToTranslation(Offset);
		SetComponent(Index, Moved);
	}

	void FPose::Reach(FName Upper, FName Lower, FName End, const FVector& Target, const FVector& JointTarget)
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

	void FPose::SetComponent(int32 Index, const FTransform& Transform)
	{
		const int32 Parent = Bones->GetParentIndex(Index);
		Local[Index] = Parent == INDEX_NONE ? Transform : Transform.GetRelativeTransform(Component[Parent]);
		UpdateComponent();
	}

	void FPose::UpdateComponent()
	{
		Component.SetNum(Local.Num());
		for (int32 Index = 0; Index < Local.Num(); ++Index)
		{
			const int32 Parent = Bones->GetParentIndex(Index);
			Component[Index] = Parent == INDEX_NONE ? Local[Index] : Local[Index] * Component[Parent];
		}
	}

	static USkeletalMesh* LoadOwnBody() { return LoadObject<USkeletalMesh>(nullptr, TEXT("/Game/Characters/Rigger/SKM_Rigger.SKM_Rigger")); }

	FReferenceSkeleton GetOwnBones(const USkeleton& Skeleton)
	{
		FReferenceSkeleton Bones = Skeleton.GetReferenceSkeleton();
		const USkeletalMesh* const Body = LoadOwnBody();
		if (!Body)
		{
			UE_LOG(LogIronveilContent, Warning, TEXT("No SKM_Rigger yet: its hands and feet will be a little off the ground and what they hold."));
			return Bones;
		}
		const FReferenceSkeleton& Own = Body->GetRefSkeleton();
		{
			FReferenceSkeletonModifier Modifier(Bones, &Skeleton);
			for (int32 Index = 0; Index < Bones.GetRawBoneNum(); ++Index)
			{
				const int32 OwnIndex = Own.FindBoneIndex(Bones.GetBoneName(Index));
				if (OwnIndex != INDEX_NONE)
				{
					Modifier.UpdateRefPoseTransform(Index, Own.GetRefBonePose()[OwnIndex]);
				}
			}
		}
		return Bones;
	}

	float Ease(float Alpha)
	{
		const float A = FMath::Clamp(Alpha, 0.f, 1.f);
		return A * A * (3.f - 2.f * A);
	}

	double SlopeThrough(double Before, double After)
	{
		return Before * After <= 0.0 ? 0.0 : FMath::Sign(After) * FMath::Min((FMath::Abs(Before) + FMath::Abs(After)) * 0.5, 3.0 * FMath::Min(FMath::Abs(Before), FMath::Abs(After)));
	}

	namespace
	{
		/** Get(Key) is one number of a pose. The number at Alpha of the way from Keys[From] to the next. */
		template <typename KeyType, typename GetType>
		double FlowThrough(const TArray<KeyType>& Keys, int32 From, double Alpha, GetType Get)
		{
			auto Slope = [&](int32 Key)
			{
				return (Get(Keys[Key + 1]) - Get(Keys[Key])) / FMath::Max(static_cast<double>(Keys[Key + 1].Time - Keys[Key].Time), UE_KINDA_SMALL_NUMBER);
			};
			const double Here = Slope(From);
			const double Seconds = Keys[From + 1].Time - Keys[From].Time;
			const double Leaving = From > 0 ? SlopeThrough(Slope(From - 1), Here) : Here;
			const double Arriving = From + 2 < Keys.Num() ? SlopeThrough(Here, Slope(From + 1)) : Here;
			return FMath::CubicInterp(Get(Keys[From]), Leaving * Seconds, Get(Keys[From + 1]), Arriving * Seconds, Alpha);
		}

		/** The same for a place: Get(Key) is a vector. */
		template <typename KeyType, typename GetType>
		FVector FlowThroughPlaces(const TArray<KeyType>& Keys, int32 From, double Alpha, GetType Get)
		{
			FVector Position;
			for (int32 Axis = 0; Axis < 3; ++Axis)
			{
				Position[Axis] = FlowThrough(Keys, From, Alpha, [&](const KeyType& Key) { return static_cast<double>(Get(Key)[Axis]); });
			}
			return Position;
		}

		/** The same for a turn: Get(Key) is a quaternion. */
		template <typename KeyType, typename GetType>
		FQuat FlowThroughTurns(const TArray<KeyType>& Keys, int32 From, double Alpha, GetType Get)
		{
			const FQuat Near = Get(Keys[From]);
			double Turned[4];
			for (int32 Part = 0; Part < 4; ++Part)
			{
				Turned[Part] = FlowThrough(Keys, From, Alpha, [&](const KeyType& Key)
				{
					// The same turn has two signs: the one nearer this key's, or the way between them would go round.
					const FQuat Turn = Get(Key);
					const double Same = (Turn | Near) < 0.0 ? -1.0 : 1.0;
					return Same * (Part == 0 ? Turn.X : Part == 1 ? Turn.Y : Part == 2 ? Turn.Z : Turn.W);
				});
			}
			return FQuat(Turned[0], Turned[1], Turned[2], Turned[3]).GetNormalized();
		}

		template <typename KeyType>
		FTransform FlowThroughBone(const TArray<KeyType>& Keys, int32 From, double Alpha, int32 Bone)
		{
			return FTransform(FlowThroughTurns(Keys, From, Alpha, [Bone](const KeyType& Key) { return Key.Local[Bone].GetRotation(); }),
				FlowThroughPlaces(Keys, From, Alpha, [Bone](const KeyType& Key) { return Key.Local[Bone].GetTranslation(); }), Keys[From].Local[Bone].GetScale3D());
		}

		/** The keys either side of Time: the first of them, and how far past it Time is, 0 to 1. */
		template <typename KeyType>
		int32 FindKeys(const TArray<KeyType>& Keys, float Time, float& OutWay)
		{
			int32 Next = 1;
			while (Next < Keys.Num() - 1 && Keys[Next].Time < Time)
			{
				++Next;
			}
			OutWay = FMath::Clamp((Time - Keys[Next - 1].Time) / FMath::Max(Keys[Next].Time - Keys[Next - 1].Time, UE_KINDA_SMALL_NUMBER), 0.f, 1.f);
			return Next - 1;
		}

		/** A key and where its limbs are. */
		struct FLimbKey
		{
			struct FLimb
			{
				FVector Joint;
				FVector End;
				FQuat Turn;
			};
			float Time = 0.f;
			TArray<FTransform> Local;
			FLimb Limbs[4];
		};

		struct FLimbBones
		{
			const TCHAR* Upper;
			const TCHAR* Lower;
			const TCHAR* End;
			bool bLeft;
		};
		constexpr FLimbBones LimbBones[] = {
			{ TEXT("thigh"), TEXT("calf"), TEXT("foot"), true }, { TEXT("thigh"), TEXT("calf"), TEXT("foot"), false },
			{ TEXT("upperarm"), TEXT("lowerarm"), TEXT("hand"), true }, { TEXT("upperarm"), TEXT("lowerarm"), TEXT("hand"), false },
		};

		/**
		 * The player's own body when Local stands on its bones, null when it stands on those of the clips' skeleton. The shin
		 * tells the two apart: ours is three centimetres shorter.
		 */
		USkeletalMesh* FindBodyPosed(const USkeleton& Skeleton, const TArray<FTransform>& Local)
		{
			USkeletalMesh* const Body = LoadOwnBody();
			const FReferenceSkeleton& Bones = Skeleton.GetReferenceSkeleton();
			const int32 Index = Bones.FindBoneIndex(TEXT("foot_l"));
			const int32 OwnIndex = Body ? Body->GetRefSkeleton().FindBoneIndex(TEXT("foot_l")) : INDEX_NONE;
			if (Index == INDEX_NONE || OwnIndex == INDEX_NONE)
			{
				return nullptr;
			}
			const double Shin = Local[Index].GetTranslation().Size();
			const double Own = Body->GetRefSkeleton().GetRefBonePose()[OwnIndex].GetTranslation().Size();
			const double Theirs = Bones.GetRefBonePose()[Index].GetTranslation().Size();
			return FMath::Abs(Shin - Own) < FMath::Abs(Shin - Theirs) ? Body : nullptr;
		}
	}

	UAnimSequence* WriteClip(const FString& Name, USkeleton* Skeleton, const TArray<FKeyPose>& Keys, int32 Rate, EBetweenKeys Between)
	{
		// The engine quietly makes a bone's own space of a turn that is no number: the body is bent and nothing says why.
		if (Keys.ContainsByPredicate([](const FKeyPose& Key) { return Key.Local.ContainsByPredicate([](const FTransform& Bone) { return Bone.ContainsNaN(); }); }))
		{
			UE_LOG(LogIronveilContent, Error, TEXT("%s: a bone's place or turn is no number."), *Name);
			return nullptr;
		}
		UPackage* Package = Keys.Num() >= 2 ? IronveilEditorAssets::MakeFreshPackage(OutputRoot / Name, FPackageName::GetAssetPackageExtension()) : nullptr;
		if (!Package)
		{
			return nullptr;
		}
		UAnimSequence* Clip = NewObject<UAnimSequence>(Package, *Name, RF_Public | RF_Standalone);
		Clip->SetSkeleton(Skeleton);
		// The game stretches a clip's bones from the body it was made on to the one that shows it. Not told, it takes them for
		// those of the clips' skeleton and stretches our own lengths a second time: the legs end four centimetres over the
		// ground and the neck sinks into the collar.
		if (USkeletalMesh* const Posed = FindBodyPosed(*Skeleton, Keys[0].Local))
		{
			Clip->SetRetargetSourceAsset(Posed);
			Clip->UpdateRetargetSourceAssetData();
		}

		const FReferenceSkeleton& Bones = Skeleton->GetReferenceSkeleton();
		const int32 BoneCount = Bones.GetNum();
		const int32 Frames = FMath::Max(1, FMath::RoundToInt(Keys.Last().Time * Rate));
		TArray<TArray<FVector>> Positions;
		TArray<TArray<FQuat>> Rotations;
		TArray<TArray<FVector>> Scales;
		Positions.SetNum(BoneCount);
		Rotations.SetNum(BoneCount);
		Scales.SetNum(BoneCount);
		for (int32 Frame = 0; Frame <= Frames; ++Frame)
		{
			const float Time = static_cast<float>(Frame) / Rate;
			float Way = 0.f;
			const int32 Before = FindKeys(Keys, Time, Way);
			const FKeyPose& From = Keys[Before];
			const FKeyPose& To = Keys[Before + 1];
			const float Alpha = Ease(Way);
			for (int32 Bone = 0; Bone < BoneCount; ++Bone)
			{
				if (Between == EBetweenKeys::Through)
				{
					const FTransform Flowing = FlowThroughBone(Keys, Before, Way, Bone);
					Positions[Bone].Add(Flowing.GetTranslation());
					Rotations[Bone].Add(Flowing.GetRotation());
					Scales[Bone].Add(Flowing.GetScale3D());
					continue;
				}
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
		Controller.SetFrameRate(FFrameRate(Rate, 1), false);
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

	bool MakeAdditive(UAnimSequence& Clip, UAnimSequence& Level)
	{
		Clip.AdditiveAnimType = AAT_RotationOffsetMeshSpace;
		Clip.RefPoseType = ABPT_AnimFrame;
		Clip.RefPoseSeq = &Level;
		Clip.RefFrameIndex = 0;
		// As the details panel does it, so that the clip is compressed anew.
		FPropertyChangedEvent Changed(FindFProperty<FProperty>(UAnimSequence::StaticClass(), GET_MEMBER_NAME_CHECKED(UAnimSequence, AdditiveAnimType)));
		Clip.PostEditChangeProperty(Changed);
		return IronveilEditorAssets::SaveAsset(&Clip);
	}

	UAnimMontage* MakeSectionedMontage(const FString& Name, UAnimSequence* Clip, USkeleton* Skeleton, const TArray<FMontageSection>& Sections, FName Slot, float BlendIn, float BlendOut, const TArray<FMontageTrack>& Beside)
	{
		const bool bWhole = Clip && !Sections.IsEmpty() && !Beside.ContainsByPredicate([](const FMontageTrack& Track) { return !Track.Clip; });
		UPackage* Package = bWhole ? IronveilEditorAssets::MakeFreshPackage(OutputRoot / Name, FPackageName::GetAssetPackageExtension()) : nullptr;
		if (!Package)
		{
			return nullptr;
		}
		UAnimMontageFactory* Factory = NewObject<UAnimMontageFactory>();
		Factory->SourceAnimation = Clip;
		Factory->TargetSkeleton = Skeleton;
		UAnimMontage* Montage = Cast<UAnimMontage>(Factory->FactoryCreateNew(UAnimMontage::StaticClass(), Package, *Name,
			RF_Public | RF_Standalone | RF_Transactional, nullptr, GWarn));
		if (!Montage || Montage->CompositeSections.IsEmpty() || Montage->SlotAnimTracks.IsEmpty())
		{
			return nullptr;
		}
		Montage->BlendIn.SetBlendTime(BlendIn);
		Montage->BlendOut.SetBlendTime(BlendOut);
		Montage->SlotAnimTracks[0].SlotName = Slot;
		for (const FMontageTrack& Track : Beside)
		{
			FAnimSegment Whole;
			Whole.SetAnimReference(Track.Clip, /*bInitialize*/ true);
			Montage->AddSlot(Track.Slot).AnimTrack.AnimSegments.Add(Whole);
		}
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

	FVector Side(const FVector& Offset, bool bLeft)
	{
		return bLeft ? Offset : FVector(-Offset.X, Offset.Y, Offset.Z);
	}

	FQuat Lift(float Degrees)
	{
		const float Radians = FMath::DegreesToRadians(Degrees);
		return FQuat::FindBetweenNormals(FVector(0.f, 1.f, 0.f), FVector(0.f, FMath::Cos(Radians), FMath::Sin(Radians)));
	}

	FQuat Roll(float Degrees)
	{
		const float Radians = FMath::DegreesToRadians(Degrees);
		return FQuat::FindBetweenNormals(FVector(1.f, 0.f, 0.f), FVector(FMath::Cos(Radians), 0.f, FMath::Sin(Radians)));
	}

	FQuat Twist(float Degrees)
	{
		return FQuat(FVector::UpVector, FMath::DegreesToRadians(Degrees));
	}

	FName Sided(const TCHAR* Bone, bool bLeft)
	{
		return FName(FString(Bone) + (bLeft ? TEXT("_l") : TEXT("_r")));
	}

	float Wave(float Phase)
	{
		return FMath::Cos(2.f * UE_PI * Phase);
	}

	void FShortfall::NoteGround(const FPose& Pose)
	{
		for (const bool bLeft : { true, false })
		{
			for (const TCHAR* Bone : { TEXT("calf"), TEXT("foot"), TEXT("lowerarm") })
			{
				LowestJoint = FMath::Min(LowestJoint, static_cast<float>(Pose.Position(Sided(Bone, bLeft)).Z));
			}
			LowestToe = FMath::Min(LowestToe, static_cast<float>(Pose.Position(Sided(TEXT("ball"), bLeft)).Z));
		}
	}

	FString FShortfall::ToString() const
	{
		FString Result = FString::Printf(TEXT("leg short by %.1f, arm by %.1f cm"), FMath::Max(Leg, 0.f), FMath::Max(Arm, 0.f));
		return LowestJoint < 1000.f ? Result + FString::Printf(TEXT(", lowest joint at %.1f, toe at %.1f cm"), LowestJoint, LowestToe) : Result;
	}

	FSole::FSole(const FPose& Rest, bool bLeft, float ToesOut, float Pointing)
		: RestFoot(Rest.Transform(Sided(TEXT("foot"), bLeft)).GetRotation())
		, FromAnkle(Rest.Position(Sided(TEXT("ball"), bLeft)) - Rest.Position(Sided(TEXT("foot"), bLeft)))
		, BallHeight(Rest.Position(Sided(TEXT("ball"), bLeft)).Z)
	{
		Straight = Twist(Pointing + (bLeft ? -ToesOut : ToesOut));
	}

	FQuat FSole::Rotation(float Heel) const
	{
		const FQuat Ahead = FQuat::FindBetweenNormals(FVector(FromAnkle.X, FromAnkle.Y, 0.f).GetSafeNormal(), FVector(0.f, 1.f, 0.f));
		return Straight * Lift(-Heel) * Ahead * RestFoot;
	}

	FVector FSole::AnkleOver(const FVector& Ball, float Heel) const
	{
		return Ball + FVector(0.f, 0.f, BallHeight) - Rotation(Heel) * RestFoot.Inverse() * FromAnkle;
	}

	void ReachLeg(FPose& Pose, bool bLeft, const FVector& Ankle, const FVector& Knee, FShortfall& Short)
	{
		const FName Thigh = Sided(TEXT("thigh"), bLeft);
		const FName Calf = Sided(TEXT("calf"), bLeft);
		const FName Foot = Sided(TEXT("foot"), bLeft);
		const FVector Hip = Pose.Position(Thigh);
		const float Length = FVector::Distance(Hip, Pose.Position(Calf)) + FVector::Distance(Pose.Position(Calf), Pose.Position(Foot));
		Short.Leg = FMath::Max(Short.Leg, static_cast<float>(FVector::Distance(Hip, Ankle)) - Length);
		Pose.Reach(Thigh, Calf, Foot, Ankle, Hip + Knee);
	}

	void PlaceArm(FPose& Pose, bool bLeft, const FVector& Hand, const FVector& Elbow, FShortfall& Short)
	{
		const FName Upper = Sided(TEXT("upperarm"), bLeft);
		const FName Lower = Sided(TEXT("lowerarm"), bLeft);
		const FName End = Sided(TEXT("hand"), bLeft);
		const float Length = FVector::Distance(Pose.Position(Upper), Pose.Position(Lower)) + FVector::Distance(Pose.Position(Lower), Pose.Position(End));
		Short.Arm = FMath::Max(Short.Arm, static_cast<float>(FVector::Distance(Pose.Position(Upper), Hand)) - Length);
		Pose.Reach(Upper, Lower, End, Hand, Pose.Position(Upper) + Elbow);
	}

	void RestJoints(FPose& Pose)
	{
		// Of a knee, its pad between it and the ground.
		constexpr double KneeRests = 9.5;
		constexpr double ElbowRests = 5.0;
		constexpr double ToesRest = 1.0;
		for (const FLimbBones& Limb : LimbBones)
		{
			const FName Upper = Sided(Limb.Upper, Limb.bLeft);
			const FName Lower = Sided(Limb.Lower, Limb.bLeft);
			const FName EndBone = Sided(Limb.End, Limb.bLeft);
			const bool bLeg = FName(Limb.Lower) == TEXT("calf");
			const double Rests = bLeg ? KneeRests : ElbowRests;
			const FTransform End = Pose.Transform(EndBone);
			FVector Target = End.GetLocation();
			if (bLeg)
			{
				Target.Z += FMath::Max(ToesRest - Pose.Position(Sided(TEXT("ball"), Limb.bLeft)).Z, 0.0);
			}
			const FVector Root = Pose.Position(Upper);
			FVector Joint = Pose.Position(Lower);
			if (Joint.Z >= Rests && Target.Equals(End.GetLocation()))
			{
				continue;
			}
			// The joint goes round a circle about the line from the root to the end; High is its highest point's way from the middle.
			const FVector Axis = (Target - Root).GetSafeNormal();
			const FVector Middle = Root + Axis * ((Joint - Root) | Axis);
			const double Radius = FVector::Distance(Joint, Middle);
			const FVector High = (FVector::UpVector - Axis * Axis.Z).GetSafeNormal();
			const double Rise = Radius * High.Z;
			if (Joint.Z < Rests && Rise > UE_KINDA_SMALL_NUMBER)
			{
				const FVector Level = High ^ Axis;
				const FVector Out = Level * FMath::Sign(Level | Side(FVector(1.f, 0.f, 0.f), Limb.bLeft));
				const double Swing = FMath::Acos(FMath::Clamp((Rests - Middle.Z) / Rise, -1.0, 1.0));
				Joint = Middle + (High * FMath::Cos(Swing) + Out * FMath::Sin(Swing)) * Radius;
			}
			Pose.Reach(Upper, Lower, EndBone, Target, Joint);
			Pose.Orient(EndBone, End.GetRotation());
		}
	}

	namespace
	{
		/** The underside of our own boot from the ball of its foot, in the rest pose: the toes' part, which bends with them, and the rest up to the heel. */
		const FVector ToeTip(0.0, 7.2, -3.4);
		const FVector SoleOfToes[] = { ToeTip, FVector(4.5, 7.2, -3.4), FVector(-4.5, 7.2, -3.4), FVector(4.5, 6.5, 2.0), FVector(-4.5, 6.5, 2.0), FVector(0.0, 0.0, -3.4) };
		const FVector SoleOfFoot[] = { FVector(4.0, -20.5, -3.4), FVector(-4.0, -20.5, -3.4), FVector(4.0, -1.0, -3.4), FVector(-4.0, -1.0, -3.4), FVector(4.0, -1.0, 4.0), FVector(-4.0, -1.0, 4.0) };

		/** How Bone has turned from the rest pose. */
		FQuat TurnedFromRest(const FPose& Pose, const FPose& Rest, FName Bone)
		{
			return Pose.Transform(Bone).GetRotation() * Rest.Transform(Bone).GetRotation().Inverse();
		}

		double LowestOfSole(const FPose& Pose, const FPose& Rest, bool bLeft)
		{
			const FName Ball = Sided(TEXT("ball"), bLeft);
			const FQuat Toes = TurnedFromRest(Pose, Rest, Ball);
			const FQuat Foot = TurnedFromRest(Pose, Rest, Sided(TEXT("foot"), bLeft));
			const double BallHeight = Pose.Position(Ball).Z;
			double Lowest = BallHeight;
			for (const FVector& Point : SoleOfToes)
			{
				Lowest = FMath::Min(Lowest, BallHeight + Toes.RotateVector(Point).Z);
			}
			for (const FVector& Point : SoleOfFoot)
			{
				Lowest = FMath::Min(Lowest, BallHeight + Foot.RotateVector(Point).Z);
			}
			return Lowest;
		}
	}

	void BendToes(FPose& Pose, const FPose& Rest)
	{
		constexpr double MostBend = 60.0;
		for (const bool bLeft : { true, false })
		{
			const FName Ball = Sided(TEXT("ball"), bLeft);
			const FQuat Turned = TurnedFromRest(Pose, Rest, Ball);
			const FVector Tip = Turned.RotateVector(ToeTip);
			const double Height = Pose.Position(Ball).Z;
			if (Height + Tip.Z >= 0.0)
			{
				continue;
			}
			const double Length = Tip.Size();
			const double Up = FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(-Height / Length, -1.0, 1.0)) - FMath::Asin(FMath::Clamp(Tip.Z / Length, -1.0, 1.0)));
			const FVector Hinge = FVector::CrossProduct(Turned.RotateVector(FVector(0.0, 1.0, 0.0)), FVector::UpVector).GetSafeNormal(UE_SMALL_NUMBER, FVector(1.0, 0.0, 0.0));
			Pose.Turn(Ball, FQuat(Hinge, FMath::DegreesToRadians(FMath::Clamp(Up, 0.0, MostBend))));
		}
	}

	void RestSoles(FPose& Pose, const FPose& Rest)
	{
		BendToes(Pose, Rest);
		for (const bool bLeft : { true, false })
		{
			const double Lowest = LowestOfSole(Pose, Rest, bLeft);
			if (Lowest >= 0.0)
			{
				continue;
			}
			const FName Calf = Sided(TEXT("calf"), bLeft);
			const FName Foot = Sided(TEXT("foot"), bLeft);
			const FQuat Facing = Pose.Transform(Foot).GetRotation();
			Pose.Reach(Sided(TEXT("thigh"), bLeft), Calf, Foot, Pose.Position(Foot) - FVector(0.0, 0.0, Lowest), Pose.Position(Calf));
			Pose.Orient(Foot, Facing);
		}
	}

	void LayPalm(FPose& Pose, const FPose& Rest, bool bLeft, float FingersOut)
	{
		const FName Hand = Sided(TEXT("hand"), bLeft);
		// The hand's own fingers and thumb side, however the rest pose holds it, turned to ahead and to the body's middle.
		const FVector Fingers = Rest.Position(Sided(TEXT("middle_01"), bLeft)) - Rest.Position(Hand);
		const FVector ThumbSide = Rest.Position(Sided(TEXT("index_01"), bLeft)) - Rest.Position(Sided(TEXT("pinky_01"), bLeft));
		const FQuat Held = FRotationMatrix::MakeFromXY(Fingers, ThumbSide).ToQuat();
		const FQuat Flat = FRotationMatrix::MakeFromXY(FVector(0.f, 1.f, 0.f), Side(FVector(-1.f, 0.f, 0.f), bLeft)).ToQuat();
		Pose.Orient(Hand, Twist(bLeft ? -FingersOut : FingersOut) * Flat * Held.Inverse() * Rest.Transform(Hand).GetRotation());
	}

	FHandAxes::FHandAxes(const FPose& Pose, bool bLeft)
		: Along((Pose.Position(Sided(TEXT("middle_01"), bLeft)) - Pose.Position(Sided(TEXT("hand"), bLeft))).GetSafeNormal())
		, Across((Pose.Position(Sided(TEXT("index_01"), bLeft)) - Pose.Position(Sided(TEXT("pinky_01"), bLeft))).GetSafeNormal())
		, Palm(FVector::CrossProduct(Along, Across).GetSafeNormal() * (bLeft ? -1.0 : 1.0))
	{
	}

	void PointHand(FPose& Pose, bool bLeft, const FVector& Along, const FVector& ThumbSide, float Share)
	{
		const FHandAxes Hand(Pose, bLeft);
		const FQuat Held = FRotationMatrix::MakeFromXY(Hand.Along, Hand.Across).ToQuat();
		const FQuat Wanted = FRotationMatrix::MakeFromXY(Along, ThumbSide).ToQuat();
		Pose.Turn(Sided(TEXT("hand"), bLeft), FQuat::Slerp(FQuat::Identity, Wanted * Held.Inverse(), Share));
	}

	void StraightenWrist(FPose& Pose, bool bLeft, float Share)
	{
		// Square up to the forearm in its own upright plane: the thumb is above an arm that points ahead, and ahead of one that hangs.
		constexpr float PalmDown = 35.f;
		const FVector Forearm = (Pose.Position(Sided(TEXT("hand"), bLeft)) - Pose.Position(Sided(TEXT("lowerarm"), bLeft))).GetSafeNormal();
		const FVector Above = FVector::CrossProduct(FVector::XAxisVector, Forearm);
		PointHand(Pose, bLeft, Forearm, FQuat(Forearm, FMath::DegreesToRadians(bLeft ? -PalmDown : PalmDown)).RotateVector(Above), Share);
	}

	FQuat HandFromPalmUp(const FPose& Rest, bool bLeft, const FQuat& Turned)
	{
		const FHandAxes Open(Rest, bLeft);
		const FQuat Held = FRotationMatrix::MakeFromXZ(Open.Along, Open.Palm).ToQuat();
		const FQuat PalmUp = FRotationMatrix::MakeFromXZ(FVector(0.0, 1.0, 0.0), FVector::UpVector).ToQuat();
		return Turned * PalmUp * Held.Inverse() * Rest.Transform(Sided(TEXT("hand"), bLeft)).GetRotation();
	}

	namespace
	{
		constexpr const TCHAR* FingerNames[] = { TEXT("index"), TEXT("middle"), TEXT("ring"), TEXT("pinky") };

		/** The thumb's two outer joints, over the fingers and across the palm. */
		void BendThumb(FPose& Pose, bool bLeft, const FVector& Across, float SecondJoint, float LastJoint)
		{
			const FVector Thumb = (Pose.Position(Sided(TEXT("thumb_03"), bLeft)) - Pose.Position(Sided(TEXT("thumb_02"), bLeft))).GetSafeNormal();
			const FVector Over = FVector::CrossProduct(Thumb, -Across).GetSafeNormal();
			Pose.Turn(Sided(TEXT("thumb_02"), bLeft), FQuat(Over, FMath::DegreesToRadians(SecondJoint)));
			Pose.Turn(Sided(TEXT("thumb_03"), bLeft), FQuat(Over, FMath::DegreesToRadians(LastJoint)));
		}
	}

	void CloseHand(FPose& Pose, bool bLeft, float Share)
	{
		const FHandAxes Hand(Pose, bLeft);
		const FVector Hinge = FVector::CrossProduct(Hand.Along, Hand.Palm).GetSafeNormal();
		constexpr float Bends[] = { 62.f, 70.f, 40.f };
		for (const TCHAR* Finger : FingerNames)
		{
			for (int32 Joint = 0; Joint < UE_ARRAY_COUNT(Bends); ++Joint)
			{
				Pose.Turn(Sided(*FString::Printf(TEXT("%s_%02d"), Finger, Joint + 1), bLeft), FQuat(Hinge, FMath::DegreesToRadians(Bends[Joint] * Share)));
			}
		}
		if (Share > 0.f)
		{
			BendThumb(Pose, bLeft, Hand.Across, 28.f * Share, 34.f * Share);
		}
	}

	void ShapeHand(FPose& Pose, bool bLeft, const FHandShape& Shape)
	{
		const FHandAxes Hand(Pose, bLeft);
		const FVector Flat = FVector::CrossProduct(Hand.Along, Hand.Palm).GetSafeNormal();
		const FVector TowardThumb = FVector::CrossProduct(Hand.Along, Hand.Across).GetSafeNormal();
		const FVector Hinge = FQuat(Hand.Along, FMath::DegreesToRadians(Shape.Lean)).RotateVector(Flat);
		for (int32 Index = 0; Index < UE_ARRAY_COUNT(FingerNames); ++Index)
		{
			const FHandShape::FFinger& Finger = Shape.Fingers[Index];
			auto Joint = [&](int32 Number) { return Sided(*FString::Printf(TEXT("%s_%02d"), FingerNames[Index], Number), bLeft); };
			Pose.Turn(Joint(1), FQuat(TowardThumb, FMath::DegreesToRadians(Finger.Spread)));
			for (int32 Bend = 0; Bend < UE_ARRAY_COUNT(Finger.Bends); ++Bend)
			{
				Pose.Turn(Joint(Bend + 1), FQuat(Hinge, FMath::DegreesToRadians(Finger.Bends[Bend])));
			}
		}
		Pose.Turn(Sided(TEXT("thumb_01"), bLeft), FQuat(Flat, FMath::DegreesToRadians(Shape.ThumbIn)) * FQuat(TowardThumb, FMath::DegreesToRadians(Shape.ThumbOut)));
		BendThumb(Pose, bLeft, Hand.Across, Shape.ThumbBends[0], Shape.ThumbBends[1]);
	}

	void LoosenHand(FPose& Pose, bool bLeft)
	{
		// Over what the body's own hand is bent by as it was modelled, which is about half of it.
		// The knuckles give the most and the ends the least: bent at their ends the fingers are hooks on a flat board.
		static const FHandShape Loose = { { { -4.f, { 14.f, 1.f, -2.f } }, { -2.f, { 10.f, -4.f, -3.f } }, { 2.f, { 10.f, -4.f, -4.f } }, { 6.f, { 11.f, -1.f, -3.f } } },
			-9.f, -39.f, { -5.f, 2.f }, 0.f };
		ShapeHand(Pose, bLeft, Loose);
	}

	void StrideLeg(FPose& Pose, const FPose& Rest, const FStride& Stride, bool bLeft, float Phase, FShortfall& Short)
	{
		constexpr float ToesHang = 16.f;
		const FName Calf = Sided(TEXT("calf"), bLeft);
		const FName Foot = Sided(TEXT("foot"), bLeft);
		const FSole Sole(Rest, bLeft, Stride.ToesOut, Stride.Pointing);
		const FQuat Line = Twist(Stride.Line);
		const FVector Way = Line.RotateVector(FVector(0.f, Stride.bBackward ? -1.f : 1.f, 0.f));
		const FVector OffLine = Line.RotateVector(Side(FVector(Stride.Track, 0.f, 0.f), bLeft));
		const FVector Knee = Twist(Stride.Pointing).RotateVector(Side(FVector(Stride.KneeOut, 120.f, 10.f), bLeft));
		if (Phase < Stride.Contact)
		{
			const float Share = Phase / Stride.Contact;
			const float Heel = FMath::Lerp(Stride.LandingHeel, Stride.LeavingHeel, FMath::Square(FMath::Clamp((Share - 0.35f) / 0.65f, 0.f, 1.f)));
			ReachLeg(Pose, bLeft, Sole.AnkleOver(OffLine + Way * (Stride.Front - Stride.Pace * Phase), Heel), Knee, Short);
			Pose.Orient(Foot, Sole.Rotation(Heel));
			return;
		}

		// Through the air: from where the toes left to where they come down, picked up behind and thrown forward.
		const float Share = (Phase - Stride.Contact) / (1.f - Stride.Contact);
		const FVector From = Sole.AnkleOver(OffLine + Way * (Stride.Front - Stride.Pace * Stride.Contact), Stride.LeavingHeel);
		const FVector To = Sole.AnkleOver(OffLine + Way * Stride.Front, Stride.LandingHeel);
		// It leaves and lands going back with the ground, a good part as fast.
		const double GroundWay = -Stride.Pace * (1.f - Stride.Contact);
		const double Along = FMath::CubicInterp(From | Way, GroundWay * Stride.Trail, To | Way, GroundWay * 0.42, static_cast<double>(Share));
		FVector Ankle = FMath::Lerp(From, To, Share);
		Ankle += Way * (Along - (Ankle | Way));
		Ankle.Z += Stride.Kick * FMath::Sin(UE_PI * FMath::Pow(Share, 0.82f));
		ReachLeg(Pose, bLeft, Ankle, Knee, Short);
		// The foot hangs from the shin, its toes a little down, between the ground's two angles.
		const FVector Shin = Twist(-Stride.Pointing).RotateVector((Pose.Position(Foot) - Pose.Position(Calf)).GetSafeNormal());
		const float Hanging = FMath::RadiansToDegrees(FMath::Atan2(-Shin.Y, -Shin.Z)) + ToesHang;
		const float Heel = Share < 0.5f ? FMath::Lerp(Stride.LeavingHeel, Hanging, FMath::SmoothStep(0.f, 0.3f, Share)) : FMath::Lerp(Hanging, Stride.LandingHeel, FMath::SmoothStep(0.6f, 1.f, Share));
		Pose.Orient(Foot, Sole.Rotation(Heel));
	}

	void PumpArms(FPose& Pose, float Phase, float Pump, FShortfall& Short, float Hanging)
	{
		for (const bool bLeft : { true, false })
		{
			const float Forward = -Wave(Phase + 0.05f + (bLeft ? 0.f : 0.5f)) * Pump;
			const FVector Middle = FMath::Lerp(FVector(3.f, 7.f, -31.f), FVector(8.f, 9.f, -52.5f), Hanging);
			const FVector Swing = FMath::Lerp(FVector(-6.f, 27.f, Forward > 0.f ? 16.f : 3.f), FVector(-5.f, 32.f, Forward > 0.f ? 9.f : -3.f), Hanging);
			const FVector Elbow = FMath::Lerp(FVector(16.f, -44.f, -26.f), FVector(24.f, -60.f, -20.f), Hanging);
			PlaceArm(Pose, bLeft, Pose.Position(Sided(TEXT("upperarm"), bLeft)) + Side(Middle + Swing * Forward, bLeft), Side(Elbow, bLeft), Short);
			// As the arm takes the hand along it hooked down at the front of each swing.
			StraightenWrist(Pose, bLeft, 1.f - Hanging);
		}
	}

	FQuat WeaponAtRest(bool bLong) { return bLong ? Twist(8.f) * Lift(12.f) * Roll(-16.f) : Twist(3.5f) * Lift(8.f); }

	FCarried Across(const FCarried& Weapon)
	{
		constexpr float Turn = 32.f;
		constexpr float Down = 5.5f;
		const FVector Grip(17.5f, 15.5f, 8.5f);
		return { Weapon.ToLeft + Turn, Weapon.Up - Down, Weapon.Grip + Grip, FVector(-36.f, -10.f, -33.f), FVector(14.f, 6.f, -64.f) };
	}

	void CarryWeapon(FPose& Pose, const FPose& Hold, bool bLong, const FCarried& Carried, FShortfall& Short)
	{
		const FQuat Aim = Twist(-Carried.ToLeft) * Lift(Carried.Up) * Roll(bLong ? -8.f : 0.f) * WeaponAtRest(bLong);
		const FTransform& HoldRight = Hold.Transform(TEXT("hand_r"));
		const FTransform LeftInRight = Hold.Transform(TEXT("hand_l")).GetRelativeTransform(HoldRight);
		const FVector Between = (Pose.Position(TEXT("upperarm_l")) + Pose.Position(TEXT("upperarm_r"))) * 0.5f;
		const FTransform Right(Aim * HoldRight.GetRotation(), Between + Carried.Grip);
		const FTransform Left = LeftInRight * Right;
		PlaceArm(Pose, false, Right.GetLocation(), bLong ? Carried.RightElbow : FVector(-37.f, -31.f, -28.f), Short);
		Pose.Orient(TEXT("hand_r"), Right.GetRotation());
		PlaceArm(Pose, true, Left.GetLocation(), bLong ? Carried.LeftElbow : FVector(44.f, -10.f, -34.f), Short);
		Pose.Orient(TEXT("hand_l"), Left.GetRotation());
	}

	void BendBack(FPose& Pose, float Trunk, float ChestTurn, float HipsTurn, float ChestRoll)
	{
		for (const TCHAR* Bone : { TEXT("spine_01"), TEXT("spine_03"), TEXT("spine_05") })
		{
			Pose.Turn(Bone, Twist((ChestTurn - HipsTurn) / 3.f) * Roll(ChestRoll / 3.f) * Lift(-Trunk * BackShare / 3.f));
		}
	}

	TArray<FKeyPose> SampleByLimbs(const FReferenceSkeleton& Bones, const TArray<FKeyPose>& Keys, int32 Rate)
	{
		TArray<FLimbKey> LimbKeys;
		FPose Pose(Bones);
		for (const FKeyPose& Key : Keys)
		{
			Pose.TakeFrom(Key.Local);
			FLimbKey& Known = LimbKeys.AddDefaulted_GetRef();
			Known.Time = Key.Time;
			Known.Local = Key.Local;
			for (int32 Index = 0; Index < UE_ARRAY_COUNT(LimbBones); ++Index)
			{
				const FTransform& End = Pose.Transform(Sided(LimbBones[Index].End, LimbBones[Index].bLeft));
				Known.Limbs[Index] = { Pose.Position(Sided(LimbBones[Index].Lower, LimbBones[Index].bLeft)), End.GetLocation(), End.GetRotation() };
			}
		}
		TArray<FKeyPose> Result;
		const int32 Frames = FMath::RoundToInt32(Keys.Last().Time * Rate);
		for (int32 Frame = 0; Frame <= Frames; ++Frame)
		{
			const float Time = static_cast<float>(Frame) / Rate;
			float Way = 0.f;
			const int32 From = FindKeys(LimbKeys, Time, Way);
			TArray<FTransform> Local;
			for (int32 Bone = 0; Bone < Bones.GetNum(); ++Bone)
			{
				Local.Add(FlowThroughBone(LimbKeys, From, Way, Bone));
			}
			Pose.TakeFrom(Local);
			for (int32 Index = 0; Index < UE_ARRAY_COUNT(LimbBones); ++Index)
			{
				const FLimbBones& Limb = LimbBones[Index];
				const FVector End = FlowThroughPlaces(LimbKeys, From, Way, [Index](const FLimbKey& Key) { return Key.Limbs[Index].End; });
				const FVector Joint = FlowThroughPlaces(LimbKeys, From, Way, [Index](const FLimbKey& Key) { return Key.Limbs[Index].Joint; });
				Pose.Reach(Sided(Limb.Upper, Limb.bLeft), Sided(Limb.Lower, Limb.bLeft), Sided(Limb.End, Limb.bLeft), End, Joint);
				Pose.Orient(Sided(Limb.End, Limb.bLeft), FlowThroughTurns(LimbKeys, From, Way, [Index](const FLimbKey& Key) { return Key.Limbs[Index].Turn; }));
			}
			Result.Add({ Time, Pose.GetLocal() });
		}
		return Result;
	}
}

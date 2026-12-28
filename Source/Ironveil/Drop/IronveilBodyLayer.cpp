#include "Drop/IronveilBodyLayer.h"

#include "BoneContainer.h"
#include "BonePose.h"
#include "Drop/IronveilBoardingSteps.h"
#include "TwoBoneIK.h"

namespace
{
	/** A sole lies as the floor does over this far to each side of the ball of the foot (cm). */
	constexpr double HalfSole = 12.0;
	/** The knee keeps a little ahead of the line from the hip to the ankle (cm): it never turns over as the leg goes straight. */
	constexpr double KneeAhead = 6.0;
	/** The neck goes this share of the way with the head. */
	constexpr double NeckGoes = 0.4;
	/** An arm or a leg is not pulled quite straight: past this share of its length it comes to what it reaches for more and more slowly. */
	constexpr double KeepsBent = 0.93;
	/** Half way to what it takes hold of, a hand opens by this much of a fist. */
	constexpr float OpensOnTheWay = 0.3f;

	/** The three angles of a turn in FIronveilBodyTouch. */
	FQuat GetTurn(const FVector& Angles)
	{
		return FQuat(FVector::UpVector, FMath::DegreesToRadians(Angles.X)) * FQuat(FVector::RightVector, -FMath::DegreesToRadians(Angles.Z)) * FQuat(FVector::ForwardVector, -FMath::DegreesToRadians(Angles.Y));
	}

	FCompactPoseBoneIndex FindBone(const FCompactPose& Pose, const FString& Name)
	{
		const FBoneContainer& Container = Pose.GetBoneContainer();
		const int32 MeshIndex = Container.GetPoseBoneIndexForBoneName(FName(*Name));
		return MeshIndex == INDEX_NONE ? FCompactPoseBoneIndex(INDEX_NONE) : Container.MakeCompactPoseIndex(FMeshPoseBoneIndex(MeshIndex));
	}

	/** Where a bone is on the body at rest, in the body's space. */
	FTransform GetAtRest(const FCompactPose& Pose, FCompactPoseBoneIndex Bone)
	{
		FTransform Place = Pose.GetRefPose(Bone);
		for (FCompactPoseBoneIndex Parent = Pose.GetParentBoneIndex(Bone); Parent.IsValid(); Parent = Pose.GetParentBoneIndex(Parent))
		{
			Place = Place * Pose.GetRefPose(Parent);
		}
		return Place;
	}
}

void FIronveilBodyLayer::Apply(FCompactPose& Pose, const FIronveilBodyTouch& Touch)
{
	if (Touch.bOff)
	{
		return;
	}
	if (Pose.GetBoneContainer().GetSerialNumber() != CachedBonesSerial)
	{
		CacheBones(Pose);
	}
	if (Bones.IsEmpty())
	{
		return;
	}
	Placed.SetNum(Bones.Num());
	Placed[0] = Pose[Bones[0]];
	for (int32 Index = 1; Index < Bones.Num(); ++Index)
	{
		Placed[Index] = Pose[Bones[Index]] * Placed[Parents[Index]];
	}

	// The clip's steps, before the hips are moved.
	const FFooting Footings[] = { GetFooting(Legs[0], Touch, Touch.RightFoot), GetFooting(Legs[1], Touch, Touch.LeftFoot) };
	const FTransform HandsWere[] = { Placed[Arms[0].End], Placed[Arms[1].End] };
	const FVector ElbowsWere[] = { Placed[Arms[0].Lower].GetLocation() - Placed[Arms[0].Upper].GetLocation(), Placed[Arms[1].Lower].GetLocation() - Placed[Arms[1].Upper].GetLocation() };
	MoveTrunk(Touch);
	const FQuat Trunk = Placed[Pelvis].GetRotation() * HipsAtRest.GetRotation().Inverse();
	Hang(Arms[0], Touch.RightArm, Trunk, /*bLeft*/ false);
	Hang(Arms[1], Touch.LeftArm, Trunk, /*bLeft*/ true);
	for (int32 Side = 0; Side < 2; ++Side)
	{
		const FIronveilBodyTouch::FHand& Hand = Side == 0 ? Touch.RightHand : Touch.LeftHand;
		KeepHand(Arms[Side], HandsWere[Side], ElbowsWere[Side], Hand.Stays);
		TakeHand(Pose, /*bLeft*/ Side == 1, Hand);
	}
	if (Touch.bInAir)
	{
		Hang(Legs[0], Touch.RightLeg, Trunk, /*bLeft*/ false);
		Hang(Legs[1], Touch.LeftLeg, Trunk, /*bLeft*/ true);
	}
	else
	{
		Stand(Legs[0], Footings[0]);
		Stand(Legs[1], Footings[1]);
	}

	for (int32 Index = 1; Index < Bones.Num(); ++Index)
	{
		FTransform& Bone = Pose[Bones[Index]];
		Bone = Placed[Index].GetRelativeTransform(Placed[Parents[Index]]);
		Bone.NormalizeRotation();
	}
}

FIronveilBodyLayer::FFooting FIronveilBodyLayer::GetFooting(const FLimb& Leg, const FIronveilBodyTouch& Touch, const FIronveilBodyTouch::FFoot& Foot) const
{
	if (Touch.bAboard)
	{
		return GetFootingAboard(Leg, Touch);
	}
	const FTransform& Ankle = Placed[Leg.End];
	FFooting Footing{ Ankle.GetLocation(), Ankle.GetRotation(), Placed[Leg.Lower].GetLocation() - Placed[Leg.Upper].GetLocation() + FVector::RightVector * KneeAhead };
	if (Foot.Share > 0.f)
	{
		const int32 Side = &Leg == &Legs[1];
		const FQuat Sole = FQuat::FindBetweenNormals(FVector::UpVector, Touch.Ground) * GetTurn(FVector(0.0, Foot.Heel, 0.0)) * FootAtRest[Side];
		const FVector Ball = Foot.Ball + FVector::UpVector * (BallHeight[Side] + Touch.GetRise(Foot.Ball));
		const FVector FromBall = Ankle.InverseTransformPositionNoScale(Placed[Leg.Other].GetLocation());
		Footing.Ankle = FMath::Lerp(Footing.Ankle, Ball - Sole.RotateVector(FromBall), static_cast<double>(Foot.Share));
		Footing.Foot = FQuat::Slerp(Footing.Foot, Sole, Foot.Share);
	}
	return Footing;
}

FIronveilBodyLayer::FFooting FIronveilBodyLayer::GetFootingAboard(const FLimb& Leg, const FIronveilBodyTouch& Touch) const
{
	const FVector Ahead = (FVector::RightVector - Touch.Up * Touch.Up.Y).GetSafeNormal();
	const FVector Ball = Placed[Leg.Other].GetLocation();
	const FVector Stands = Ball + Ahead * ((Ahead | Ball) * (Touch.Stride - 1.0));
	const double Along = Touch.Along + (Touch.Nose | Stands);
	const double Rise = IronveilBoardingSteps::GetFloor(Along) - IronveilBoardingSteps::GetFloor(Touch.Along);
	const double Slope = (IronveilBoardingSteps::GetFloor(Along + HalfSole) - IronveilBoardingSteps::GetFloor(Along - HalfSole)) / (2.0 * HalfSole);
	const FQuat Laid = FQuat::FindBetweenNormals(Touch.Up, (Touch.Up - Touch.Nose * Slope).GetSafeNormal());
	return { Stands + Touch.Up * Rise + Laid.RotateVector(Placed[Leg.End].GetLocation() - Ball), Laid * Placed[Leg.End].GetRotation(),
		Placed[Leg.Lower].GetLocation() - Placed[Leg.Upper].GetLocation() + Ahead * KneeAhead };
}

void FIronveilBodyLayer::Stand(const FLimb& Leg, const FFooting& Footing)
{
	Reach(Leg, Footing.Ankle, Placed[Leg.Upper].GetLocation() + Footing.Knee);
	Place(Leg.End, FTransform(Footing.Foot, Placed[Leg.End].GetLocation()));
}

void FIronveilBodyLayer::Hang(const FLimb& Limb, const FIronveilBodyTouch::FLimb& Hangs, const FQuat& Trunk, bool bLeft)
{
	if (Hangs.bOff)
	{
		return;
	}
	const FVector Root = Placed[Limb.Upper].GetLocation();
	auto GetPlace = [&](const FVector& FromRoot) { return Trunk.RotateVector(FVector(bLeft ? FromRoot.X : -FromRoot.X, FromRoot.Y, FromRoot.Z)); };
	if (Hangs.Share > 0.f || !Hangs.Shift.IsZero())
	{
		const double Share = Hangs.Share;
		const FVector Goes = FMath::Lerp(Placed[Limb.End].GetLocation(), Root + GetPlace(Hangs.End), Share) + GetPlace(Hangs.Shift);
		Reach(Limb, Root + GetWithinReach(Limb, Goes - Root),
			FMath::Lerp(Placed[Limb.Lower].GetLocation(), Root + GetPlace(Hangs.Joint), Share));
	}
	auto TurnBone = [&](int32 Bone, const FVector& Angles) { Turn(Bone, Trunk * GetTurn(Angles) * Trunk.Inverse()); };
	TurnBone(Limb.Upper, Hangs.Upper);
	TurnBone(Limb.Lower, Hangs.Lower);
	TurnBone(Limb.End, Hangs.Tip);
}

void FIronveilBodyLayer::MoveTrunk(const FIronveilBodyTouch& Touch)
{
	const FQuat Looks = GetTurn(Touch.Head) * FQuat::Slerp(Placed[Head].GetRotation(), GetTurn(Touch.LooksAt) * HeadAtRest.GetRotation(), Touch.Looks);
	const FTransform& Hips = Placed[Pelvis];
	FVector HipsAt = Hips.GetLocation() + Touch.Up * Touch.HipsUp + FVector::RightVector * Touch.HipsAhead;
	HipsAt.Z = FMath::Min(HipsAt.Z, static_cast<double>(Touch.HipsMost));
	Place(Pelvis, FTransform(GetTurn(Touch.Hips) * Hips.GetRotation(), HipsAt));
	const FQuat Third = FQuat::Slerp(FQuat::Identity, GetTurn(Touch.Chest), 1.0 / 3.0);
	for (const int32 Bone : Back)
	{
		Turn(Bone, Third);
	}
	Turn(Neck, FQuat::Slerp(FQuat::Identity, Looks * Placed[Head].GetRotation().Inverse(), NeckGoes));
	Place(Head, FTransform(Looks, Placed[Head].GetLocation()));
	Turn(Arms[0].Other, GetTurn(FVector(0.0, 0.0, -Touch.Shoulders)));
	Turn(Arms[1].Other, GetTurn(FVector(0.0, 0.0, Touch.Shoulders)));
}

void FIronveilBodyLayer::KeepHand(const FLimb& Arm, const FTransform& Was, const FVector& Elbow, float Share)
{
	if (Share > 0.f)
	{
		const FTransform Gone = Placed[Arm.End];
		Reach(Arm, FMath::Lerp(Gone.GetLocation(), Was.GetLocation(), Share), Placed[Arm.Upper].GetLocation() + Elbow);
		Place(Arm.End, FTransform(FQuat::Slerp(Gone.GetRotation(), Was.GetRotation(), Share), Placed[Arm.End].GetLocation()));
	}
}

void FIronveilBodyLayer::TakeHand(FCompactPose& Pose, bool bLeft, const FIronveilBodyTouch::FHand& Hand)
{
	if (Hand.Share <= 0.f)
	{
		return;
	}
	const FLimb& Arm = Arms[bLeft];
	const double Side = bLeft ? 1.0 : -1.0;
	Turn(Arm.Other, GetTurn(FVector(0.0, 0.0, Side * Hand.Shoulder * Hand.Share)));

	const FTransform Chest = Hand.bOnChest ? ChestAtRest.Inverse() * Placed[Back[1]] : FTransform::Identity;
	const FVector Shoulder = Placed[Arm.Upper].GetLocation();
	const FVector From = Placed[Arm.End].GetLocation();
	const FVector Elbow = FMath::Lerp((Placed[Arm.Lower].GetLocation() - Shoulder).GetSafeNormal(), Chest.TransformVectorNoScale(Hand.Elbow).GetSafeNormal(), Hand.Share);
	const FVector Way = FMath::Lerp(From, Chest.TransformPositionNoScale(Hand.Wrist), Hand.Share) + Chest.TransformVectorNoScale(Hand.Arc) * (4.0 * Hand.Share * (1.0 - Hand.Share)) - Shoulder;
	constexpr double ElbowAway = 60.0;
	Reach(Arm, Shoulder + GetWithinReach(Arm, Way), Shoulder + Elbow * ElbowAway);

	const FTransform Held = Placed[Arm.End];
	const FQuat There = FRotationMatrix::MakeFromXY(Chest.TransformVectorNoScale(Hand.Fingers), Chest.TransformVectorNoScale(Hand.Thumb)).ToQuat() * Hands[bLeft].Open.Inverse();
	Place(Arm.End, FTransform(FQuat::Slerp(Held.GetRotation(), There, Hand.Share), Held.GetLocation()));
	const float Closes = Hand.Grip * Hand.Share - OpensOnTheWay * 4.f * Hand.Share * (1.f - Hand.Share);
	for (const FFinger& Finger : Hands[bLeft].Fingers)
	{
		FTransform& Joint = Pose[Finger.Bone];
		Joint.SetRotation(Joint.GetRotation() * FQuat(Finger.Hinge, FMath::DegreesToRadians(Finger.Bends * Closes)));
	}
}

void FIronveilBodyLayer::Place(int32 Index, const FTransform& Transform)
{
	const FTransform Was = Placed[Index];
	Placed[Index] = Transform;
	// All that hangs on it, however far down, comes after it.
	uint64 Moved = 1ull << Index;
	for (int32 Below = Index + 1; Below < Bones.Num(); ++Below)
	{
		if (Moved & (1ull << Parents[Below]))
		{
			Moved |= 1ull << Below;
			Placed[Below] = Placed[Below].GetRelativeTransform(Was) * Transform;
		}
	}
}

void FIronveilBodyLayer::Turn(int32 Index, const FQuat& Rotation)
{
	Place(Index, FTransform(Rotation * Placed[Index].GetRotation(), Placed[Index].GetLocation()));
}

FVector FIronveilBodyLayer::GetWithinReach(const FLimb& Limb, const FVector& Way) const
{
	const FVector Joint = Placed[Limb.Lower].GetLocation();
	const double Length = FVector::Distance(Placed[Limb.Upper].GetLocation(), Joint) + FVector::Distance(Joint, Placed[Limb.End].GetLocation());
	const double Far = Way.Size();
	const double Room = Length * (1.0 - KeepsBent);
	const double Over = Far - Length * KeepsBent;
	return Over > 0.0 ? Way * ((Length * KeepsBent + Room * (1.0 - FMath::Exp(-Over / Room))) / Far) : Way;
}

void FIronveilBodyLayer::Reach(const FLimb& Limb, const FVector& Target, const FVector& Joint)
{
	FTransform Upper = Placed[Limb.Upper];
	FTransform Lower = Placed[Limb.Lower];
	FTransform End = Placed[Limb.End];
	AnimationCore::SolveTwoBoneIK(Upper, Lower, End, Joint, Target, /*bAllowStretching*/ false, /*StartStretchRatio*/ 1.0, /*MaxStretchScale*/ 1.0);
	Place(Limb.Upper, Upper);
	Place(Limb.Lower, Lower);
}

void FIronveilBodyLayer::CacheBones(const FCompactPose& Pose)
{
	CachedBonesSerial = Pose.GetBoneContainer().GetSerialNumber();
	Bones.Reset();
	Parents.Reset();

	const TCHAR* const Moves[] = { TEXT("pelvis"), TEXT("spine_01"), TEXT("spine_03"), TEXT("spine_05"), TEXT("neck_01"), TEXT("head"),
		TEXT("thigh_r"), TEXT("calf_r"), TEXT("foot_r"), TEXT("ball_r"), TEXT("thigh_l"), TEXT("calf_l"), TEXT("foot_l"), TEXT("ball_l"),
		TEXT("upperarm_r"), TEXT("lowerarm_r"), TEXT("hand_r"), TEXT("clavicle_r"), TEXT("upperarm_l"), TEXT("lowerarm_l"), TEXT("hand_l"), TEXT("clavicle_l") };
	int32* const Uses[] = { &Pelvis, &Back[0], &Back[1], &Back[2], &Neck, &Head,
		&Legs[0].Upper, &Legs[0].Lower, &Legs[0].End, &Legs[0].Other, &Legs[1].Upper, &Legs[1].Lower, &Legs[1].End, &Legs[1].Other,
		&Arms[0].Upper, &Arms[0].Lower, &Arms[0].End, &Arms[0].Other, &Arms[1].Upper, &Arms[1].Lower, &Arms[1].End, &Arms[1].Other };
	static_assert(UE_ARRAY_COUNT(Moves) == UE_ARRAY_COUNT(Uses));

	TArray<FCompactPoseBoneIndex, TInlineAllocator<32>> Found;
	for (const TCHAR* const Name : Moves)
	{
		const FCompactPoseBoneIndex Bone = FindBone(Pose, Name);
		if (!Bone.IsValid())
		{
			// Too far off for a whole body: its clips will do.
			Bones.Reset();
			return;
		}
		Found.Add(Bone);
		for (FCompactPoseBoneIndex On = Bone; On.IsValid(); On = Pose.GetParentBoneIndex(On))
		{
			Bones.AddUnique(On);
		}
	}
	// A bone's number is higher than its parent's.
	Bones.Sort([](const FCompactPoseBoneIndex& A, const FCompactPoseBoneIndex& B) { return A.GetInt() < B.GetInt(); });
	check(Bones.Num() <= 64);
	for (const FCompactPoseBoneIndex& Bone : Bones)
	{
		Parents.Add(Bones.IndexOfByKey(Pose.GetParentBoneIndex(Bone)));
	}
	for (int32 Index = 0; Index < Found.Num(); ++Index)
	{
		*Uses[Index] = Bones.IndexOfByKey(Found[Index]);
	}
	HipsAtRest = GetAtRest(Pose, Bones[Pelvis]);
	// The ribs, which the harness lies on: the collar over them turns farther.
	ChestAtRest = GetAtRest(Pose, Bones[Back[1]]);
	HeadAtRest = GetAtRest(Pose, Bones[Head]);
	for (int32 Side = 0; Side < 2; ++Side)
	{
		BallHeight[Side] = GetAtRest(Pose, Bones[Legs[Side].Other]).GetLocation().Z;
		FootAtRest[Side] = GetAtRest(Pose, Bones[Legs[Side].End]).GetRotation();
	}
	CacheHand(Pose, /*bLeft*/ false);
	CacheHand(Pose, /*bLeft*/ true);
}

void FIronveilBodyLayer::CacheHand(const FCompactPose& Pose, bool bLeft)
{
	FHandAtRest& Hand = Hands[bLeft];
	Hand = FHandAtRest();
	const TCHAR* const End = bLeft ? TEXT("l") : TEXT("r");
	const FCompactPoseBoneIndex Knuckles[] = { FindBone(Pose, FString::Printf(TEXT("index_01_%s"), End)), FindBone(Pose, FString::Printf(TEXT("middle_01_%s"), End)), FindBone(Pose, FString::Printf(TEXT("pinky_01_%s"), End)) };
	if (!Knuckles[0].IsValid() || !Knuckles[1].IsValid() || !Knuckles[2].IsValid())
	{
		return;
	}
	const FTransform AtRest = GetAtRest(Pose, Bones[Arms[bLeft].End]);
	const FVector Along = (GetAtRest(Pose, Knuckles[1]).GetLocation() - AtRest.GetLocation()).GetSafeNormal();
	const FVector Across = (GetAtRest(Pose, Knuckles[0]).GetLocation() - GetAtRest(Pose, Knuckles[2]).GetLocation()).GetSafeNormal();
	Hand.Open = AtRest.GetRotation().Inverse() * FRotationMatrix::MakeFromXY(Along, Across).ToQuat();

	const FVector Palm = FVector::CrossProduct(Along, Across).GetSafeNormal() * (bLeft ? -1.0 : 1.0);
	const FVector Hinge = FVector::CrossProduct(Along, Palm).GetSafeNormal();
	/** How far the three joints of a finger bend for a fist (degrees). */
	constexpr float Bends[] = { 62.f, 70.f, 40.f };
	for (const TCHAR* const Finger : { TEXT("index"), TEXT("middle"), TEXT("ring"), TEXT("pinky") })
	{
		for (int32 Joint = 0; Joint < UE_ARRAY_COUNT(Bends); ++Joint)
		{
			const FCompactPoseBoneIndex Bone = FindBone(Pose, FString::Printf(TEXT("%s_%02d_%s"), Finger, Joint + 1, End));
			if (Bone.IsValid())
			{
				Hand.Fingers.Add({ Bone, GetAtRest(Pose, Bone).GetRotation().UnrotateVector(Hinge), Bends[Joint] });
			}
		}
	}

	// The thumb over them.
	const FCompactPoseBoneIndex Thumb[] = { FindBone(Pose, FString::Printf(TEXT("thumb_02_%s"), End)), FindBone(Pose, FString::Printf(TEXT("thumb_03_%s"), End)) };
	if (Thumb[0].IsValid() && Thumb[1].IsValid())
	{
		constexpr float ThumbBends[] = { 28.f, 34.f };
		const FVector Out = (GetAtRest(Pose, Thumb[1]).GetLocation() - GetAtRest(Pose, Thumb[0]).GetLocation()).GetSafeNormal();
		const FVector Over = FVector::CrossProduct(Across, Out).GetSafeNormal();
		for (int32 Joint = 0; Joint < UE_ARRAY_COUNT(ThumbBends); ++Joint)
		{
			Hand.Fingers.Add({ Thumb[Joint], GetAtRest(Pose, Thumb[Joint]).GetRotation().UnrotateVector(Over), ThumbBends[Joint] });
		}
	}
}

#include "IronveilFallAnimations.h"

#include "Animation/AnimSequence.h"
#include "Animation/Skeleton.h"
#include "Characters/IronveilAnimInstance.h"
#include "Characters/IronveilBodyFacing.h"
#include "Characters/IronveilMovementTuning.h"
#include "IronveilEditorAssets.h"
#include "IronveilPoseCraft.h"

namespace IronveilFallAnimationsDetail
{
	using namespace IronveilPoseCraft;
	using IronveilRunAnimations::ECarry;

	/** Stepping down a stair or a kerb is over before this: until then the body only reaches, as at the end of a jump (seconds). */
	constexpr float FallsFrom = 0.12f;
	/** The leg ahead is longest here, about when somebody off a roof of 3 to 6 m meets the ground (seconds). */
	constexpr float ReachesAt = 0.9f;

	/** What a leg does in one round: where the ball of its foot is ahead of the middle and over the ground, and the heel over the toes. */
	struct FTreading
	{
		float Forward;
		float ForwardSwing;
		float Up;
		float UpSwing;
		float Heel;
		float HeelSwing;
		/** Off the middle line. */
		float Track;
	};
	constexpr FTreading LegAhead{ 27.f, 9.f, 6.f, 5.5f, 7.f, 9.f, 14.f };
	constexpr FTreading LegBehind{ -24.f, 13.f, 26.f, 14.f, 54.f, 18.f, 15.f };

	/** The elbows out for balance, each toward Elbow from its shoulder, as far as both hands on the weapon let them. */
	void SpreadElbows(FPose& Pose, const FVector& Elbow, FShortfall& Short)
	{
		for (const bool bLeft : { true, false })
		{
			const FName Hand = Sided(TEXT("hand"), bLeft);
			const FTransform Held = Pose.Transform(Hand);
			PlaceArm(Pose, bLeft, Held.GetLocation(), Side(Elbow, bLeft), Short);
			Pose.Orient(Hand, Held.GetRotation());
		}
	}

	/** A fall under way, Round being its part of one (0 to 1) since the leg ahead was longest. */
	FPose Falling(const FReferenceSkeleton& Bones, const FPose& Hold, ECarry Carry, bool bLeftAhead, float Round, FShortfall& Short)
	{
		const FPose Rest(Bones);
		FPose Pose(Bones);
		Pose.CopyBelow(TEXT("hand_l"), Hold);
		Pose.CopyBelow(TEXT("hand_r"), Hold);

		const float Reach = Wave(Round);
		// A quarter of a round after it, and what hangs on the trunk a little after that.
		const float After = Wave(Round - 0.25f);
		const float Late = Wave(Round - 0.12f);
		const float Ahead = bLeftAhead ? 1.f : -1.f;
		// On knees that will give: the body hangs a little lower between its legs than it runs.
		constexpr float Trunk = 27.f;
		const FVector Hips(0.f, -6.f, -5.f);
		// The side of the reaching leg goes down with it, and the shoulders stay level over that.
		const float HipsTurn = Ahead * (6.f + 5.f * Reach);
		const float HipsRoll = -Ahead * 6.f * Reach;
		const float ChestTurn = Carry == ECarry::Long ? 6.f - Ahead * 8.f * Late : -Ahead * (3.f + 8.f * Late);
		Pose.Shift(TEXT("pelvis"), Hips);
		Pose.Turn(TEXT("pelvis"), Twist(HipsTurn) * Roll(HipsRoll) * Lift(-Trunk * (1.f - BackShare)));
		BendBack(Pose, Trunk + 4.f * After, ChestTurn, HipsTurn, -HipsRoll * 1.8f);
		// He looks where he will come down.
		constexpr float Look = -14.f;
		Pose.Turn(TEXT("neck_01"), Twist(-ChestTurn * 0.5f) * Lift(Trunk * 0.4f));
		Pose.Orient(TEXT("head"), Lift(Look) * Rest.Transform(TEXT("head")).GetRotation());

		if (Carry == ECarry::Free)
		{
			for (const bool bLeft : { true, false })
			{
				// Each arm goes round against the leg of its own side.
				const float Turned = bLeft == bLeftAhead ? 0.f : 0.5f;
				const FVector Hand(35.f + 3.f * Wave(Round + Turned), 14.f - 9.f * Wave(Round + Turned), -30.f + 8.f * Wave(Round + Turned - 0.25f));
				PlaceArm(Pose, bLeft, Pose.Position(Sided(TEXT("upperarm"), bLeft)) + Side(Hand, bLeft), Side(FVector(36.f, -40.f, -44.f), bLeft), Short);
				StraightenWrist(Pose, bLeft);
				constexpr float HalfClosed = 0.3f;
				CloseHand(Pose, bLeft, HalfClosed);
			}
		}
		else if (Carry == ECarry::Long)
		{
			CarryWeapon(Pose, Hold, true, Across({ 47.f + 4.f * Ahead * Late, -21.f + 5.f * After, FVector(-10.f, 18.f, -19.f + 3.f * After) }), Short);
			SpreadElbows(Pose, FVector(58.f, 0.f, -26.f), Short);
		}
		else
		{
			CarryWeapon(Pose, Hold, false, { 16.f + 4.f * Ahead * Late, -34.f + 6.f * After, FVector(-3.f, 27.f, -17.f + 3.f * After) }, Short);
			SpreadElbows(Pose, FVector(62.f, -6.f, -24.f), Short);
		}
		for (const bool bLeft : { true, false })
		{
			const bool bAhead = bLeft == bLeftAhead;
			const FTreading& Leg = bAhead ? LegAhead : LegBehind;
			const float Longest = bAhead ? Reach : -Reach;
			const float Forth = bAhead ? After : -After;
			const float Heel = Leg.Heel - Leg.HeelSwing * Longest;
			const FSole Sole(Rest, bLeft, 9.f);
			ReachLeg(Pose, bLeft, Sole.AnkleOver(Side(FVector(Leg.Track, Leg.Forward - Leg.ForwardSwing * Forth, Leg.Up - Leg.UpSwing * Longest), bLeft), Heel), Side(FVector(20.f, 120.f, 10.f), bLeft), Short);
			Pose.Orient(Sided(TEXT("foot"), bLeft), Sole.Rotation(Heel));
		}
		return Pose;
	}

	/** The last picture of a clip, from its own keys: compressed it is not quite the same, and the fall has to begin with just that one. */
	TArray<FTransform> GetEnd(const UAnimSequence& Clip, const FReferenceSkeleton& Bones)
	{
		TArray<FTransform> Local = Bones.GetRefBonePose();
		for (int32 Index = 0; Index < Local.Num(); ++Index)
		{
			Clip.GetBoneTransform(Local[Index], FSkeletonPoseBoneIndex(Index), FAnimExtractContext(static_cast<double>(Clip.GetPlayLength())), /*bUseRawData*/ true);
		}
		return Local;
	}

	/** Jump: the clip in the air it goes on from, for a body the game leans Leaned forward (degrees). */
	UAnimSequence* BuildFall(const FString& Name, USkeleton* Skeleton, const FReferenceSkeleton& Bones, const FPose& Hold, const UAnimSequence& Jump, ECarry Carry, bool bLeftAhead, float Leaned, FShortfall& Short)
	{
		using FTimes = UIronveilAnimInstance;
		const TArray<FTransform> Before = GetEnd(Jump, Bones);
		const FQuat Upright = Lift(Leaned);
		const int32 Frames = FMath::RoundToInt32((FTimes::FallBegun + FTimes::FallRound) * FramesPerSecond);
		TArray<FKeyPose> Keys;
		for (int32 Frame = 0; Frame <= Frames; ++Frame)
		{
			const float Time = static_cast<float>(Frame) / FramesPerSecond;
			FPose Pose = Falling(Bones, Hold, Carry, bLeftAhead, FMath::Frac((Time - ReachesAt) / FTimes::FallRound + 1.f), Short);
			const FVector Hips = Pose.Position(TEXT("pelvis"));
			Pose.Shift(TEXT("pelvis"), Upright.RotateVector(Hips) - Hips);
			Pose.Turn(TEXT("pelvis"), Upright);
			TArray<FTransform> Local = Pose.GetLocal();
			const float Share = FMath::SmoothStep(FallsFrom, FTimes::FallBegun, Time);
			for (int32 Bone = 0; Bone < Local.Num(); ++Bone)
			{
				Local[Bone].Blend(Before[Bone], Local[Bone], Share);
			}
			Keys.Add({ Time, MoveTemp(Local) });
		}
		return WriteClip(Name, Skeleton, Keys);
	}
}

IronveilFallAnimations::FClips IronveilFallAnimations::Build(USkeleton* Skeleton, const FString& StyleName, const UAnimSequence& HoldClip, const IronveilRunAnimations::FClips& Run, IronveilRunAnimations::ECarry Carry)
{
	using namespace IronveilFallAnimationsDetail;

	FClips Clips;
	if (!Run.IsWhole())
	{
		return Clips;
	}
	const FReferenceSkeleton Bones = GetOwnBones(*Skeleton);
	FPose Hold(Bones);
	Hold.TakeFrom(HoldClip, 0.0);
	const UIronveilMovementTuning& Tuning = *GetDefault<UIronveilMovementTuning>();
	// The leaps are made for the run's own lean, and end in it.
	const float RunLean = FIronveilBodyFacing::LeanAt(Tuning.RunSpeed, Tuning.RunSpeed, Tuning.SprintSpeed);
	FShortfall Short;
	Clips.OnTheSpot = BuildFall(FString::Printf(TEXT("A_%s_Fall"), *StyleName), Skeleton, Bones, Hold, *Run.Air, Carry, true, 0.f, Short);
	Clips.Right = BuildFall(FString::Printf(TEXT("A_%s_Fall_Right"), *StyleName), Skeleton, Bones, Hold, *Run.LeapRight, Carry, false, RunLean, Short);
	Clips.Left = BuildFall(FString::Printf(TEXT("A_%s_Fall_Left"), *StyleName), Skeleton, Bones, Hold, *Run.LeapLeft, Carry, true, RunLean, Short);
	UE_LOG(LogIronveilContent, Display, TEXT("Fall|%s|%s"), *StyleName, *Short.ToString());
	return Clips;
}

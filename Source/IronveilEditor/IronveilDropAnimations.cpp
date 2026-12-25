#include "IronveilDropAnimations.h"

#include "Animation/AnimMontage.h"
#include "Animation/AnimSequence.h"
#include "Characters/IronveilAnimInstance.h"
#include "IronveilPoseCraft.h"

namespace IronveilDropAnimationsDetail
{
	using namespace IronveilPoseCraft;

	/** Where a hand or an ankle goes, and which way its elbow or knee points: from the shoulder or hip, for the left side. */
	struct FLimb
	{
		FVector End;
		FVector Joint;
	};

	/**
	 * A body in the air, written as if it stood upright and then turned about its hips: forward by Tilt degrees (90 lies
	 * belly down, more goes head first), its left side up by Bank.
	 */
	struct FAirPose
	{
		/** The back's bend and the head's, backward (degrees), each shared over its bones. */
		float Arch = 0.f;
		float Look = 0.f;
		FLimb LeftArm;
		FLimb RightArm;
		FLimb LeftLeg;
		FLimb RightLeg;
		/** Toes pointed away from the shin (degrees). */
		float Toes = 30.f;
		float Tilt = 0.f;
		float Bank = 0.f;
		/** The hips' height over where they are standing. */
		float Lift = 0.f;
	};

	FName Sided(const TCHAR* Bone, bool bLeft) { return FName(FString(Bone) + (bLeft ? TEXT("_l") : TEXT("_r"))); }

	TArray<FTransform> MakePose(const FReferenceSkeleton& Bones, const FPose& Hands, const FAirPose& Air)
	{
		FPose Pose(Bones);
		// Loose fingers, from the free-handed stance.
		Pose.CopyBelow(TEXT("hand_l"), Hands);
		Pose.CopyBelow(TEXT("hand_r"), Hands);
		for (const TCHAR* Bone : { TEXT("spine_01"), TEXT("spine_03"), TEXT("spine_05") })
		{
			Pose.Turn(Bone, Lift(Air.Arch / 3.f));
		}
		Pose.Turn(TEXT("neck_01"), Lift(Air.Look * 0.5f));
		Pose.Turn(TEXT("head"), Lift(Air.Look * 0.5f));
		for (const bool bLeft : { true, false })
		{
			const FLimb& Arm = bLeft ? Air.LeftArm : Air.RightArm;
			const FVector Shoulder = Pose.Position(Sided(TEXT("upperarm"), bLeft));
			Pose.Reach(Sided(TEXT("upperarm"), bLeft), Sided(TEXT("lowerarm"), bLeft), Sided(TEXT("hand"), bLeft), Shoulder + Side(Arm.End, bLeft), Shoulder + Side(Arm.Joint, bLeft));
			const FLimb& Leg = bLeft ? Air.LeftLeg : Air.RightLeg;
			const FVector Hip = Pose.Position(Sided(TEXT("thigh"), bLeft));
			Pose.Reach(Sided(TEXT("thigh"), bLeft), Sided(TEXT("calf"), bLeft), Sided(TEXT("foot"), bLeft), Hip + Side(Leg.End, bLeft), Hip + Side(Leg.Joint, bLeft));
			// The foot, square to the shin when standing, drops by Toes about the ankle.
			const FVector Shin = (Pose.Position(Sided(TEXT("foot"), bLeft)) - Pose.Position(Sided(TEXT("calf"), bLeft))).GetSafeNormal();
			const FVector Sole = (Pose.Position(Sided(TEXT("ball"), bLeft)) - Pose.Position(Sided(TEXT("foot"), bLeft))).GetSafeNormal();
			const FVector Hinge = FVector::CrossProduct(Sole, Shin).GetSafeNormal();
			Pose.Turn(Sided(TEXT("foot"), bLeft), FQuat(Hinge, FMath::DegreesToRadians(Air.Toes)));
		}
		Pose.Turn(TEXT("pelvis"), Roll(Air.Bank) * FQuat(FVector(1.f, 0.f, 0.f), FMath::DegreesToRadians(-Air.Tilt)));
		Pose.Shift(TEXT("pelvis"), FVector(0.f, 0.f, Air.Lift));
		return Pose.GetLocal();
	}

	FLimb Mixed(const FLimb& A, const FLimb& B, float Share) { return { FMath::Lerp(A.End, B.End, Share), FMath::Lerp(A.Joint, B.Joint, Share) }; }

	// The limbs, in centimetres from the shoulder or the hip: X out to the side, Y forward, Z up.
	const FLimb ArmOut{ FVector(40.f, 3.f, 27.f), FVector(60.f, -12.f, -14.f) };
	const FLimb ArmBack{ FVector(25.f, -18.f, -40.f), FVector(48.f, -25.f, -16.f) };
	const FLimb ArmUp{ FVector(9.f, 9.f, 45.f), FVector(60.f, 14.f, 4.f) };
	const FLimb ArmBraking{ FVector(17.f, 15.f, -24.f), FVector(45.f, -20.f, -30.f) };
	const FLimb ArmDown{ FVector(16.f, 8.f, -46.f), FVector(40.f, -30.f, -20.f) };
	const FLimb LegOut{ FVector(17.f, -33.f, -62.f), FVector(20.f, 60.f, -50.f) };
	const FLimb LegStraight{ FVector(4.f, -5.f, -84.f), FVector(6.f, 60.f, -42.f) };
	const FLimb LegThrown{ FVector(8.f, 46.f, -58.f), FVector(12.f, 60.f, 10.f) };
	const FLimb LegSwungBack{ FVector(7.f, -20.f, -76.f), FVector(10.f, 60.f, -40.f) };
	const FLimb LegReaching{ FVector(8.f, 22.f, -76.f), FVector(10.f, 70.f, -30.f) };
	const FLimb LegBent{ FVector(6.f, 4.f, -70.f), FVector(10.f, 70.f, -30.f) };
	const FLimb LegTucked{ FVector(9.f, 26.f, -34.f), FVector(16.f, 60.f, 12.f) };
	const FLimb ArmTucked{ FVector(8.f, 32.f, -26.f), FVector(40.f, 0.f, -30.f) };

	/** How far the wind shakes a limb's end (cm; about 3 degrees), and how often in one loop of the fall (4 to 5 times a second). */
	constexpr float Flutter = 2.6f;
	constexpr float FallLoopSeconds = 1.4f;

	/** At Share of the loop: slowly rocking on the air, the arms and legs shaking each in its own time. */
	FAirPose Falling(float Share)
	{
		auto Shake = [Share](float Times, float Late) { return Flutter * FMath::Sin(2.f * UE_PI * (Share * Times + Late)); };
		const float Phase = -FMath::Cos(2.f * UE_PI * Share);
		FAirPose Air;
		Air.Arch = 20.f + 2.f * Phase;
		Air.Look = 42.f;
		Air.LeftArm = { ArmOut.End + FVector(0.f, 3.f, 2.f) * Phase + FVector(0.f, Shake(6.f, 0.f), Shake(7.f, 0.4f) * 0.5f), ArmOut.Joint };
		Air.RightArm = { ArmOut.End + FVector(0.f, -3.f, -2.f) * Phase + FVector(0.f, Shake(7.f, 0.3f), Shake(6.f, 0.8f) * 0.5f), ArmOut.Joint };
		Air.LeftLeg = { LegOut.End + FVector(0.f, -4.f, 2.f) * Phase + FVector(Shake(6.f, 0.6f) * 0.5f, Shake(5.f, 0.1f), 0.f), LegOut.Joint };
		Air.RightLeg = { LegOut.End + FVector(1.f, 4.f, -2.f) * Phase + FVector(Shake(5.f, 0.2f) * 0.5f, Shake(6.f, 0.7f), 0.f), LegOut.Joint };
		Air.Tilt = 86.f;
		Air.Bank = 2.5f * Phase;
		return Air;
	}

	/** Off the ramp: a push, head first, once over with the knees drawn in, and open into the fall's first pose. */
	FAirPose Leaving(float Share)
	{
		const float Turned = FMath::SmoothStep(0.f, 0.92f, Share);
		const float Tuck = 0.85f * FMath::Clamp(FMath::Sin(Turned * UE_PI) * 1.3f, 0.f, 1.f);
		const FAirPose Open = Falling(0.f);
		constexpr float FromTilt = 20.f;
		FAirPose Air;
		Air.Arch = FMath::Lerp(FMath::Lerp(-12.f, Open.Arch, Turned), -50.f, Tuck);
		Air.Look = FMath::Lerp(FMath::Lerp(20.f, Open.Look, Turned), -25.f, Tuck);
		Air.LeftArm = Mixed(Mixed(ArmBack, Open.LeftArm, Turned), ArmTucked, Tuck);
		Air.RightArm = Mixed(Mixed(ArmBack, Open.RightArm, Turned), ArmTucked, Tuck);
		Air.LeftLeg = Mixed(Mixed(LegBent, Open.LeftLeg, Turned), LegTucked, Tuck);
		Air.RightLeg = Mixed(Mixed(LegSwungBack, Open.RightLeg, Turned), LegTucked, Tuck);
		Air.Tilt = FMath::Lerp(FromTilt, Open.Tilt + 360.f, Turned);
		Air.Bank = FMath::Lerp(0.f, Open.Bank, Turned) - 12.f * Tuck;
		return Air;
	}

	FAirPose Diving(float Phase)
	{
		FAirPose Air;
		Air.Arch = 5.f;
		Air.Look = 34.f;
		Air.LeftArm = { ArmBack.End + FVector(1.5f * Phase, 0.f, 0.f), ArmBack.Joint };
		Air.RightArm = { ArmBack.End - FVector(1.5f * Phase, 0.f, 0.f), ArmBack.Joint };
		Air.LeftLeg = { LegStraight.End + FVector(0.f, 2.f, 0.f) * Phase, LegStraight.Joint };
		Air.RightLeg = { LegStraight.End - FVector(0.f, 2.f, 0.f) * Phase, LegStraight.Joint };
		Air.Toes = 45.f;
		// From behind and above its whole length shows; steeper, only the soles would.
		Air.Tilt = 110.f;
		Air.Bank = 1.5f * Phase;
		return Air;
	}

	FAirPose Hanging(float Phase)
	{
		FAirPose Air;
		Air.Arch = -4.f;
		Air.Look = -6.f;
		Air.LeftArm = ArmUp;
		Air.RightArm = ArmUp;
		Air.LeftLeg = { FVector(8.f, 9.f + 4.f * Phase, -80.f), FVector(12.f, 70.f, -30.f) };
		Air.RightLeg = { FVector(8.f, 1.f - 4.f * Phase, -81.f), FVector(12.f, 70.f, -30.f) };
		Air.Toes = 26.f;
		Air.Tilt = 1.5f * Phase;
		return Air;
	}

	FAirPose Braking(float Phase)
	{
		FAirPose Air = Hanging(Phase);
		Air.Arch = -10.f;
		Air.Look = -14.f;
		Air.LeftArm = ArmBraking;
		Air.RightArm = ArmBraking;
		Air.LeftLeg = { LegReaching.End + FVector(0.f, 2.f * Phase, 0.f), LegReaching.Joint };
		Air.RightLeg = { LegReaching.End + FVector(0.f, -5.f - 2.f * Phase, -1.f), LegReaching.Joint };
		Air.Toes = 4.f;
		Air.Tilt = -7.f;
		return Air;
	}

	/** The jerk as the canopy fills: hung from the shoulders, the legs go on, swing back and settle. */
	FAirPose Jerked(const FLimb& Leg, float Arch, float Tilt)
	{
		FAirPose Air = Hanging(0.f);
		Air.Arch = Arch;
		Air.LeftLeg = Leg;
		Air.RightLeg = { Leg.End + FVector(1.f, -7.f, -2.f), Leg.Joint };
		Air.Tilt = Tilt;
		return Air;
	}

	/** A loop between two poses, there and back. */
	bool WriteLoop(const FString& Name, USkeleton* Skeleton, TArray<FKeyPose> Keys, float LoopFrom, float BlendIn)
	{
		UAnimSequence* const Clip = WriteClip(Name + TEXT("_Clip"), Skeleton, Keys);
		TArray<FMontageSection> Sections;
		if (LoopFrom > 0.f)
		{
			Sections.Add({ TEXT("Start"), 0.f, TEXT("Loop") });
		}
		Sections.Add({ TEXT("Loop"), LoopFrom, TEXT("Loop") });
		return MakeSectionedMontage(Name, Clip, Skeleton, Sections, UIronveilAnimInstance::WholeBodySlot, BlendIn, 0.25f) != nullptr;
	}

	/** A landing: the feet stay on the ground the clip stands on, whatever the hips do. */
	struct FLanding
	{
		/** The hips over the ground as a share of standing, and forward of the feet's middle. */
		float Hips = 1.f;
		float Bend = 0.f;
		float Look = 0.f;
		FLimb Arm;
		/** How far apart the feet are, front to back. */
		float Stride = 0.f;
	};

	TArray<FTransform> MakeLanding(const FReferenceSkeleton& Bones, const FPose& Standing, const FLanding& Landing)
	{
		FPose Pose(Bones);
		Pose.CopyBelow(TEXT("hand_l"), Standing);
		Pose.CopyBelow(TEXT("hand_r"), Standing);
		const float HipHeight = Pose.Position(TEXT("pelvis")).Z;
		const FVector LeftFoot = Pose.Position(TEXT("foot_l")) + FVector(3.f, Landing.Stride * 0.5f, 0.f);
		const FVector RightFoot = Pose.Position(TEXT("foot_r")) + FVector(-3.f, -Landing.Stride * 0.5f, 0.f);
		const FQuat LeftSole = Pose.Transform(TEXT("foot_l")).GetRotation();
		const FQuat RightSole = Pose.Transform(TEXT("foot_r")).GetRotation();
		Pose.Shift(TEXT("pelvis"), FVector(0.f, -10.f * (1.f - Landing.Hips), HipHeight * (Landing.Hips - 1.f)));
		Pose.Turn(TEXT("pelvis"), Lift(-Landing.Bend * 0.35f));
		Pose.Turn(TEXT("spine_02"), Lift(-Landing.Bend * 0.35f));
		Pose.Turn(TEXT("spine_04"), Lift(-Landing.Bend * 0.3f));
		Pose.Turn(TEXT("neck_01"), Lift(Landing.Look * 0.5f));
		Pose.Turn(TEXT("head"), Lift(Landing.Look * 0.5f));
		Pose.Reach(TEXT("thigh_l"), TEXT("calf_l"), TEXT("foot_l"), LeftFoot, LeftFoot + FVector(10.f, 90.f, 50.f));
		Pose.Orient(TEXT("foot_l"), LeftSole);
		Pose.Reach(TEXT("thigh_r"), TEXT("calf_r"), TEXT("foot_r"), RightFoot, RightFoot + FVector(-10.f, 90.f, 50.f));
		Pose.Orient(TEXT("foot_r"), RightSole);
		for (const bool bLeft : { true, false })
		{
			const FVector Shoulder = Pose.Position(Sided(TEXT("upperarm"), bLeft));
			Pose.Reach(Sided(TEXT("upperarm"), bLeft), Sided(TEXT("lowerarm"), bLeft), Sided(TEXT("hand"), bLeft), Shoulder + Side(Landing.Arm.End, bLeft), Shoulder + Side(Landing.Arm.Joint, bLeft));
		}
		return Pose.GetLocal();
	}

	bool BuildStep(USkeleton* Skeleton, const FPose& Standing)
	{
		const FReferenceSkeleton& Bones = Skeleton->GetReferenceSkeleton();
		const FLimb Out{ FVector(30.f, 18.f, -34.f), FVector(50.f, -25.f, -20.f) };
		const TArray<FKeyPose> Keys = {
			{ 0.f, MakeLanding(Bones, Standing, { 0.95f, 6.f, 0.f, ArmBraking, 14.f }) },
			// The knees take it, the arms go out for balance.
			{ 0.12f, MakeLanding(Bones, Standing, { 0.62f, 42.f, 26.f, Out, 20.f }) },
			{ 0.2f, MakeLanding(Bones, Standing, { 0.64f, 40.f, 26.f, Out, 20.f }) },
			{ 0.5f, MakeLanding(Bones, Standing, { 0.98f, 6.f, 4.f, ArmDown, 6.f }) },
		};
		UAnimSequence* const Clip = WriteClip(TEXT("AM_Drop_Step_Clip"), Skeleton, Keys);
		return MakeSectionedMontage(TEXT("AM_Drop_Step"), Clip, Skeleton, { { TEXT("Step"), 0.f, NAME_None } }, UIronveilAnimInstance::WholeBodySlot, 0.08f, 0.2f) != nullptr;
	}

	/** Once over forward, tucked in the middle, and up into the run. */
	bool BuildRoll(USkeleton* Skeleton, const FPose& Standing)
	{
		constexpr float Seconds = 0.6f;
		const FReferenceSkeleton& Bones = Skeleton->GetReferenceSkeleton();
		const float HipHeight = FPose(Bones).Position(TEXT("pelvis")).Z;
		TArray<FKeyPose> Keys;
		const int32 Frames = FMath::RoundToInt32(Seconds * FramesPerSecond);
		for (int32 Frame = 0; Frame <= Frames; ++Frame)
		{
			const float Share = static_cast<float>(Frame) / Frames;
			const float Tuck = FMath::Clamp(FMath::Sin(Share * UE_PI) * 1.35f, 0.f, 1.f);
			FAirPose Air;
			Air.Arch = -58.f * Tuck;
			Air.Look = -40.f * Tuck;
			Air.LeftArm = Air.RightArm = Mixed(ArmDown, ArmTucked, Tuck);
			Air.LeftLeg = Air.RightLeg = Mixed(LegBent, LegTucked, Tuck);
			Air.RightLeg.End.Y -= 8.f * (1.f - Tuck);
			Air.Toes = 12.f;
			Air.Tilt = 360.f * Share;
			// Over one shoulder, not over the head.
			Air.Bank = -16.f * Tuck;
			// Rolling, the hips ride at the ball's radius over the ground; standing, knees a little bent.
			Air.Lift = FMath::Lerp(-12.f, 36.f - HipHeight, Tuck);
			Keys.Add({ static_cast<float>(Frame) / FramesPerSecond, MakePose(Bones, Standing, Air) });
		}
		UAnimSequence* const Clip = WriteClip(TEXT("AM_Drop_Roll_Clip"), Skeleton, Keys);
		return MakeSectionedMontage(TEXT("AM_Drop_Roll"), Clip, Skeleton, { { TEXT("Roll"), 0.f, NAME_None } }, UIronveilAnimInstance::WholeBodySlot, 0.06f, 0.18f) != nullptr;
	}
}

bool IronveilDropAnimations::Build(USkeleton* Skeleton)
{
	using namespace IronveilDropAnimationsDetail;

	const UAnimSequence* const FreeHanded = LoadClip(MannequinAnims / TEXT("Unarmed/MM_Idle"));
	if (!Skeleton || !FreeHanded)
	{
		return false;
	}
	const FReferenceSkeleton& Bones = Skeleton->GetReferenceSkeleton();
	FPose Standing(Bones);
	Standing.TakeFrom(*FreeHanded, 0.0);
	auto Key = [&](float Time, const FAirPose& Air) { return FKeyPose{ Time, MakePose(Bones, Standing, Air) }; };

	// A pose for every frame: a shake of five times a second and a turn right over are lost between fewer.
	constexpr float LeaveSeconds = 0.9f;
	auto AddFrames = [&](TArray<FKeyPose>& Keys, float From, float Seconds, FAirPose (*Pose)(float))
	{
		const int32 Frames = FMath::RoundToInt32(Seconds * FramesPerSecond);
		for (int32 Frame = Keys.IsEmpty() ? 0 : 1; Frame <= Frames; ++Frame)
		{
			Keys.Add(Key(From + static_cast<float>(Frame) / FramesPerSecond, Pose(static_cast<float>(Frame) / Frames)));
		}
	};
	TArray<FKeyPose> Leave;
	AddFrames(Leave, 0.f, LeaveSeconds, &Leaving);
	AddFrames(Leave, LeaveSeconds, FallLoopSeconds, &Falling);
	TArray<FKeyPose> Fall;
	AddFrames(Fall, 0.f, FallLoopSeconds, &Falling);
	bool bOk = WriteLoop(TEXT("AM_Drop_Leave"), Skeleton, Leave, LeaveSeconds, 0.f);
	bOk &= WriteLoop(TEXT("AM_Drop_Fall"), Skeleton, Fall, 0.f, 0.3f);
	bOk &= WriteLoop(TEXT("AM_Drop_Dive"), Skeleton, { Key(0.f, Diving(-1.f)), Key(0.35f, Diving(1.f)), Key(0.7f, Diving(-1.f)) }, 0.f, 0.3f);
	bOk &= WriteLoop(TEXT("AM_Drop_Hang"), Skeleton, {
		Key(0.f, Jerked(LegSwungBack, 8.f, 30.f)),
		Key(0.26f, Jerked(LegThrown, -20.f, -24.f)),
		Key(0.62f, Jerked(LegSwungBack, 2.f, 9.f)),
		Key(1.f, Hanging(-1.f)),
		Key(2.1f, Hanging(1.f)),
		Key(3.2f, Hanging(-1.f)) }, 1.f, 0.12f);
	bOk &= WriteLoop(TEXT("AM_Drop_Brake"), Skeleton, { Key(0.f, Braking(-1.f)), Key(0.8f, Braking(1.f)), Key(1.6f, Braking(-1.f)) }, 0.f, 0.3f);
	bOk &= BuildStep(Skeleton, Standing);
	bOk &= BuildRoll(Skeleton, Standing);
	return bOk;
}

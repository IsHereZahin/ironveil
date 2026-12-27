#include "IronveilDropAnimations.h"

#include "Animation/AnimMontage.h"
#include "Animation/AnimSequence.h"
#include "Characters/IronveilAnimInstance.h"
#include "IronveilBoardAnimations.h"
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
		/** Turned about its own length, upright (degrees): at 180 it looks back the way it came. */
		float Spin = 0.f;
		/** Hung by the shoulders, which stay where they are on a body hanging still: the hips and the legs swing under them, and the back gives way to it. */
		bool bHung = false;
		/** The fingers: 0 loose, 1 closed round a handle, below 0 stretched flat. */
		float Grip = 0.f;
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
			CloseHand(Pose, bLeft, Air.Grip);
			const FLimb& Leg = bLeft ? Air.LeftLeg : Air.RightLeg;
			const FVector Hip = Pose.Position(Sided(TEXT("thigh"), bLeft));
			Pose.Reach(Sided(TEXT("thigh"), bLeft), Sided(TEXT("calf"), bLeft), Sided(TEXT("foot"), bLeft), Hip + Side(Leg.End, bLeft), Hip + Side(Leg.Joint, bLeft));
			// The foot, square to the shin when standing, drops by Toes about the ankle.
			const FVector Shin = (Pose.Position(Sided(TEXT("foot"), bLeft)) - Pose.Position(Sided(TEXT("calf"), bLeft))).GetSafeNormal();
			const FVector Sole = (Pose.Position(Sided(TEXT("ball"), bLeft)) - Pose.Position(Sided(TEXT("foot"), bLeft))).GetSafeNormal();
			const FVector Hinge = FVector::CrossProduct(Sole, Shin).GetSafeNormal();
			Pose.Turn(Sided(TEXT("foot"), bLeft), FQuat(Hinge, FMath::DegreesToRadians(Air.Toes)));
		}
		const FVector Hangs = Pose.Position(TEXT("spine_05"));
		Pose.Turn(TEXT("pelvis"), Roll(Air.Bank) * FQuat(FVector(1.f, 0.f, 0.f), FMath::DegreesToRadians(-Air.Tilt)) * FQuat(FVector::UpVector, FMath::DegreesToRadians(Air.Spin)));
		if (Air.bHung)
		{
			/** The share of the swing that the back takes up between the hips and the shoulders. */
			constexpr float GivesWay = 0.62f;
			for (const TCHAR* Bone : { TEXT("spine_01"), TEXT("spine_03"), TEXT("spine_05") })
			{
				Pose.Turn(Bone, Roll(-Air.Bank * GivesWay / 3.f));
			}
			Pose.Shift(TEXT("pelvis"), Hangs - Pose.Position(TEXT("spine_05")));
		}
		Pose.Shift(TEXT("pelvis"), FVector(0.f, 0.f, Air.Lift));
		return Pose.GetLocal();
	}

	FLimb Mixed(const FLimb& A, const FLimb& B, float Share) { return { FMath::Lerp(A.End, B.End, Share), FMath::Lerp(A.Joint, B.Joint, Share) }; }

	// The limbs, in centimetres from the shoulder or the hip: X out to the side, Y forward, Z up.
	const FLimb ArmOut{ FVector(40.f, 3.f, 27.f), FVector(60.f, -12.f, -14.f) };
	/** The right hand wider, lower and farther ahead: nobody lies on the air the same on both sides. */
	const FLimb ArmOutToo{ FVector(44.f, 8.f, 20.f), FVector(62.f, -8.f, -20.f) };
	/** Straight back past the hips, 15 degrees off the body. */
	const FLimb ArmBack{ FVector(16.f, -13.f, -47.f), FVector(34.f, -34.f, -22.f) };
	/** Leaning back against the air: wide, low and a little behind. */
	const FLimb ArmWide{ FVector(47.f, -6.f, -4.f), FVector(58.f, -30.f, -26.f) };
	const FLimb LegSitting{ FVector(15.f, 12.f, -56.f), FVector(20.f, 60.f, -8.f) };
	const FLimb ArmUp{ FVector(9.f, 9.f, 45.f), FVector(60.f, 14.f, 4.f) };
	/** The inner hand in a turn, a good 25 cm lower; and both drawn in when it goes down fast. */
	const FLimb ArmPulling{ FVector(13.f, 14.f, 17.f), FVector(56.f, 6.f, -18.f) };
	const FLimb ArmClose{ FVector(5.f, 15.f, 34.f), FVector(34.f, 34.f, -14.f) };
	const FLimb LegDrawn{ FVector(8.f, 25.f, -58.f), FVector(12.f, 70.f, 0.f) };
	/** Beside the shoulders, wide of the pack: in front of the chest the fists were behind the forearms to who looks from behind. */
	const FLimb ArmBraking{ FVector(27.f, 12.f, -4.f), FVector(32.f, -12.f, -34.f) };
	const FLimb ArmDown{ FVector(16.f, 8.f, -46.f), FVector(40.f, -30.f, -20.f) };
	const FLimb LegOut{ FVector(17.f, -33.f, -62.f), FVector(20.f, 60.f, -50.f) };
	const FLimb LegStraight{ FVector(4.f, -5.f, -84.f), FVector(6.f, 60.f, -42.f) };
	/** As the canopy fills: apart, the hips bent no more than a stride, one knee bent; farther ahead they are lost behind the trunk to who looks from behind. */
	const FLimb LegTrailing{ FVector(12.f, -40.f, -62.f), FVector(16.f, 60.f, -60.f) };
	const FLimb LegFlung{ FVector(16.f, 8.f, -79.f), FVector(20.f, 70.f, -34.f) };
	const FLimb LegFlungBent{ FVector(9.f, -20.f, -57.f), FVector(20.f, 62.f, -34.f) };
	const FLimb ArmFlung{ FVector(25.f, 4.f, 40.f), FVector(60.f, -4.f, 6.f) };
	const FLimb LegSwungBack{ FVector(7.f, -20.f, -76.f), FVector(10.f, 60.f, -40.f) };
	const FLimb LegReaching{ FVector(8.f, 22.f, -76.f), FVector(10.f, 70.f, -30.f) };
	const FLimb LegBent{ FVector(6.f, 4.f, -70.f), FVector(10.f, 70.f, -30.f) };
	const FLimb LegTucked{ FVector(9.f, 26.f, -34.f), FVector(16.f, 60.f, 12.f) };
	const FLimb ArmTucked{ FVector(8.f, 32.f, -26.f), FVector(40.f, 0.f, -30.f) };

	/** Off the ramp in a stride: one knee up and the other shin behind, an arm ahead and an arm back, all of them bent. */
	const FLimb LegStepping{ FVector(9.f, 34.f, -48.f), FVector(14.f, 70.f, 8.f) };
	const FLimb LegPushedOff{ FVector(9.f, -40.f, -46.f), FVector(12.f, 40.f, -60.f) };
	const FLimb ArmSwungAhead{ FVector(16.f, 30.f, -14.f), FVector(40.f, -6.f, -40.f) };
	const FLimb ArmSwungBack{ FVector(25.f, -18.f, -27.f), FVector(40.f, -50.f, -14.f) };
	/** Backward off it: the hands up before the chest, the elbows out. */
	const FLimb ArmCaught{ FVector(28.f, 24.f, 4.f), FVector(56.f, -14.f, -24.f) };
	/** The share of the way out that the limbs stay so, and are in the pose that follows by. */
	const FVector2f StrideWithin(0.1f, 0.4f);

	/** How far the wind shakes a limb's end (cm; about 3 degrees), and how often in one loop of the fall (4 to 5 times a second). */
	constexpr float Flutter = 2.6f;
	constexpr float FallLoopSeconds = 1.4f;
	constexpr float FlatHand = -0.3f;

	/** At Share of the loop: slowly rocking on the air, the arms and legs shaking each in its own time. */
	FAirPose Falling(float Share)
	{
		auto Shake = [Share](float Times, float Late) { return Flutter * FMath::Sin(2.f * UE_PI * (Share * Times + Late)); };
		const float Phase = -FMath::Cos(2.f * UE_PI * Share);
		FAirPose Air;
		Air.Arch = 20.f + 2.f * Phase;
		Air.Look = 42.f;
		Air.LeftArm = { ArmOut.End + FVector(0.f, 3.f, 2.f) * Phase + FVector(0.f, Shake(6.f, 0.f), Shake(7.f, 0.4f) * 0.5f), ArmOut.Joint };
		Air.RightArm = { ArmOutToo.End + FVector(0.f, -3.f, -2.f) * Phase + FVector(0.f, Shake(7.f, 0.3f), Shake(6.f, 0.8f) * 0.5f), ArmOutToo.Joint };
		Air.LeftLeg = { LegOut.End + FVector(0.f, -4.f, 2.f) * Phase + FVector(Shake(6.f, 0.6f) * 0.5f, Shake(5.f, 0.1f), 0.f), LegOut.Joint };
		Air.RightLeg = { LegOut.End + FVector(1.f, 4.f, -2.f) * Phase + FVector(Shake(5.f, 0.2f) * 0.5f, Shake(6.f, 0.7f), 0.f), LegOut.Joint };
		Air.Tilt = 86.f;
		Air.Bank = 2.5f * Phase;
		Air.Grip = FlatHand;
		return Air;
	}

	/** Against its own way: chest up, sitting back on the air with the arms wide. */
	FAirPose Flaring(float Share)
	{
		FAirPose Air = Falling(Share);
		const FVector LeftShake = Air.LeftArm.End - ArmOut.End;
		const FVector RightShake = Air.RightArm.End - ArmOutToo.End;
		Air.Arch = 26.f;
		Air.Look = 12.f;
		Air.LeftArm = { ArmWide.End + LeftShake, ArmWide.Joint };
		Air.RightArm = { ArmWide.End + FVector(-3.f, 5.f, 6.f) + RightShake, ArmWide.Joint };
		Air.LeftLeg = { LegSitting.End + (Air.LeftLeg.End - LegOut.End), LegSitting.Joint };
		Air.RightLeg = { LegSitting.End + FVector(1.f, -7.f, -3.f) + (Air.RightLeg.End - LegOut.End), LegSitting.Joint };
		Air.Toes = 14.f;
		return Air;
	}

	/** Off the ramp looking back at the plane, onto the back, and half round into the fall's first pose. */
	FAirPose LeavingBackward(float Share)
	{
		const float Turned = FMath::SmoothStep(0.30f, 0.94f, Share);
		const float Lain = FMath::SmoothStep(0.f, 0.55f, Share);
		const float Bent = 1.f - FMath::SmoothStep(StrideWithin.X, StrideWithin.Y, Share);
		const FAirPose Open = Falling(0.f);
		FAirPose Air = Open;
		Air.Arch = FMath::Lerp(-16.f, Open.Arch, Turned);
		Air.Look = FMath::Lerp(-24.f, Open.Look, Turned);
		Air.LeftArm = Mixed(Mixed(ArmWide, ArmCaught, Bent), Open.LeftArm, Turned);
		// The arm that leads the turn is drawn in while it lasts.
		Air.RightArm = Mixed(Mixed(Mixed(ArmWide, ArmCaught, 0.7f * Bent), Open.RightArm, Turned), ArmTucked, 0.7f * FMath::Sin(Turned * UE_PI));
		Air.LeftLeg = Mixed(Mixed(LegSitting, LegStepping, Bent), Open.LeftLeg, Turned);
		Air.RightLeg = Mixed(Mixed(LegBent, LegPushedOff, 0.6f * Bent), Open.RightLeg, Turned);
		Air.Tilt = FMath::Lerp(6.f, Open.Tilt, Lain);
		Air.Spin = 180.f * (1.f - Turned);
		return Air;
	}

	/** Off the ramp as if into water: steep on the head, the arms back, and open out of it. */
	FAirPose LeavingHeadFirst(float Share)
	{
		const float Open = FMath::SmoothStep(0.5f, 1.f, Share);
		const float Over = FMath::SmoothStep(0.f, 0.5f, Share);
		const float Bent = 1.f - FMath::SmoothStep(StrideWithin.X, StrideWithin.Y, Share);
		const FAirPose Fall = Falling(0.f);
		FAirPose Air = Fall;
		Air.Arch = FMath::Lerp(FMath::Lerp(-14.f, 6.f, Over), Fall.Arch, Open);
		Air.Look = FMath::Lerp(8.f, Fall.Look, Open);
		Air.LeftArm = Mixed(Mixed(ArmBack, ArmSwungBack, Bent), Fall.LeftArm, Open);
		Air.RightArm = Mixed(Mixed(ArmBack, ArmSwungAhead, Bent), Fall.RightArm, Open);
		Air.LeftLeg = Mixed(Mixed(LegStraight, LegStepping, Bent), Fall.LeftLeg, Open);
		Air.RightLeg = Mixed(Mixed(LegStraight, LegPushedOff, Bent), Fall.RightLeg, Open);
		Air.Tilt = FMath::Lerp(FMath::Lerp(24.f, 142.f, Over), Fall.Tilt, Open);
		return Air;
	}

	/** Off the ramp: a push, head first, once over with the knees drawn in, and open into the fall's first pose. */
	FAirPose Leaving(float Share)
	{
		const float Turned = FMath::SmoothStep(0.f, 0.92f, Share);
		const float Tuck = 0.85f * FMath::Clamp(FMath::Sin(Turned * UE_PI) * 1.3f, 0.f, 1.f);
		const float Bent = 1.f - FMath::SmoothStep(StrideWithin.X, StrideWithin.Y, Share);
		const FAirPose Open = Falling(0.f);
		constexpr float FromTilt = 20.f;
		FAirPose Air;
		Air.Arch = FMath::Lerp(FMath::Lerp(-12.f, Open.Arch, Turned), -50.f, Tuck);
		Air.Look = FMath::Lerp(FMath::Lerp(20.f, Open.Look, Turned), -25.f, Tuck);
		Air.LeftArm = Mixed(Mixed(Mixed(ArmBack, ArmSwungAhead, Bent), Open.LeftArm, Turned), ArmTucked, Tuck);
		Air.RightArm = Mixed(Mixed(Mixed(ArmBack, ArmSwungBack, Bent), Open.RightArm, Turned), ArmTucked, Tuck);
		Air.LeftLeg = Mixed(Mixed(Mixed(LegBent, LegPushedOff, Bent), Open.LeftLeg, Turned), LegTucked, Tuck);
		Air.RightLeg = Mixed(Mixed(Mixed(LegSwungBack, LegStepping, Bent), Open.RightLeg, Turned), LegTucked, Tuck);
		Air.Tilt = FMath::Lerp(FromTilt, Open.Tilt + 360.f, Turned);
		Air.Bank = FMath::Lerp(0.f, Open.Bank, Turned) - 12.f * Tuck;
		return Air;
	}

	FAirPose Diving(float Phase)
	{
		FAirPose Air;
		Air.Arch = 5.f;
		// Chin down: it looks where it is going by its eyes alone.
		Air.Look = 12.f;
		Air.Grip = FlatHand;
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
		Air.Grip = 1.f;
		return Air;
	}

	/** Into a turn: the hand on that side pulls its brake, the knees go over with it. */
	template <bool bToLeft>
	FAirPose Turning(float Phase)
	{
		FAirPose Air = Hanging(Phase);
		(bToLeft ? Air.LeftArm : Air.RightArm) = ArmPulling;
		(bToLeft ? Air.LeftLeg : Air.RightLeg).End += FVector(3.f, 8.f, 3.f);
		Air.Look = -9.f;
		return Air;
	}

	/** Down fast: drawn together, knees up, elbows in. */
	FAirPose Hurrying(float Phase)
	{
		FAirPose Air = Hanging(Phase);
		Air.Arch = -14.f;
		Air.Look = -10.f;
		Air.LeftArm = Air.RightArm = ArmClose;
		Air.LeftLeg = { LegDrawn.End + FVector(0.f, 1.5f * Phase, 0.f), LegDrawn.Joint };
		Air.RightLeg = { LegDrawn.End + FVector(0.f, -6.f - 1.5f * Phase, -3.f), LegDrawn.Joint };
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

	/** The jerk as the canopy fills: caught by the shoulders out of the fall, the hips and the legs swing out to one side under them, back past the middle, and settle. */
	FAirPose Jerked(const FLimb& Arm, const FLimb& LeftLeg, const FLimb& RightLeg, float Arch, float Tilt, float Swing)
	{
		FAirPose Air = Hanging(0.f);
		Air.bHung = true;
		Air.Arch = Arch;
		Air.LeftArm = Air.RightArm = Arm;
		Air.LeftLeg = LeftLeg;
		Air.RightLeg = RightLeg;
		Air.Tilt = Tilt;
		Air.Bank = Swing;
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

	/** How far a body reaches down from its joints as it goes over: the head, the shoulders, the pack on its back, the hips, knees, elbows, hands and feet. */
	float GetLowest(const FReferenceSkeleton& Bones, const TArray<FTransform>& Local)
	{
		struct FBulge
		{
			FName Bone;
			/** From there in the body's space as it stands: back and up (cm); and how thick it is round that. */
			FVector From;
			float Radius;
		};
		static const FBulge Bulges[] = {
			{ TEXT("head"), FVector(0.f, 3.f, 9.f), 10.f },
			{ TEXT("spine_05"), FVector(0.f, -22.f, 2.f), 5.f }, { TEXT("spine_02"), FVector(0.f, -24.f, 4.f), 5.f },
			{ TEXT("upperarm_l"), FVector::ZeroVector, 7.f }, { TEXT("upperarm_r"), FVector::ZeroVector, 7.f },
			{ TEXT("pelvis"), FVector(0.f, -4.f, 0.f), 12.f },
			{ TEXT("calf_l"), FVector::ZeroVector, 6.f }, { TEXT("calf_r"), FVector::ZeroVector, 6.f },
			{ TEXT("lowerarm_l"), FVector::ZeroVector, 5.f }, { TEXT("lowerarm_r"), FVector::ZeroVector, 5.f },
			{ TEXT("hand_l"), FVector::ZeroVector, 5.f }, { TEXT("hand_r"), FVector::ZeroVector, 5.f },
			{ TEXT("foot_l"), FVector::ZeroVector, 7.f }, { TEXT("foot_r"), FVector::ZeroVector, 7.f },
			{ TEXT("ball_l"), FVector::ZeroVector, 3.4f }, { TEXT("ball_r"), FVector::ZeroVector, 3.4f },
		};
		const FPose Rest(Bones);
		FPose Pose(Bones);
		Pose.TakeFrom(Local);
		double Lowest = 1000.0;
		for (const FBulge& Bulge : Bulges)
		{
			const FQuat Turned = Pose.Transform(Bulge.Bone).GetRotation() * Rest.Transform(Bulge.Bone).GetRotation().Inverse();
			Lowest = FMath::Min(Lowest, Pose.Position(Bulge.Bone).Z + Turned.RotateVector(Bulge.From).Z - Bulge.Radius);
		}
		return static_cast<float>(Lowest);
	}

	/** Once over forward, tucked in the middle, and up through one knee into the run. */
	bool BuildRoll(USkeleton* Skeleton, const FPose& Standing)
	{
		constexpr float Seconds = 0.7f;
		/** Over by this share of it; the rest is getting up. */
		constexpr float OverBy = 0.72f;
		const FReferenceSkeleton& Bones = Skeleton->GetReferenceSkeleton();
		TArray<FKeyPose> Keys;
		const int32 Frames = FMath::RoundToInt32(Seconds * FramesPerSecond);
		for (int32 Frame = 0; Frame <= Frames; ++Frame)
		{
			const float Whole = static_cast<float>(Frame) / Frames;
			const float Share = FMath::Min(Whole / OverBy, 1.f);
			const float Tuck = FMath::Clamp(FMath::Sin(FMath::Min(Share, 0.86f) * UE_PI) * 1.35f, 0.f, 1.f) * (1.f - FMath::SmoothStep(OverBy, 1.f, Whole));
			FAirPose Air;
			Air.Arch = -58.f * Tuck;
			Air.Look = -58.f * Tuck;
			Air.LeftArm = Air.RightArm = Mixed(ArmDown, ArmTucked, Tuck);
			Air.LeftLeg = Air.RightLeg = Mixed(LegBent, LegTucked, Tuck);
			// Rising, the right knee is the one still under it.
			Air.RightLeg.End.Y -= 8.f * (1.f - Tuck) + 34.f * FMath::SmoothStep(0.8f, 1.f, Share) * Tuck;
			Air.Toes = 12.f;
			Air.Tilt = 360.f * Share;
			// Over one shoulder, not over the head.
			Air.Bank = -27.f * Tuck;
			Air.Spin = 22.f * Tuck;
			// On the ground all the way, whatever of the body comes round to it.
			Air.Lift = -GetLowest(Bones, MakePose(Bones, Standing, Air));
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
	TArray<FKeyPose> Back;
	AddFrames(Back, 0.f, LeaveSeconds, &LeavingBackward);
	AddFrames(Back, LeaveSeconds, FallLoopSeconds, &Falling);
	bOk &= WriteLoop(TEXT("AM_Drop_LeaveBack"), Skeleton, Back, LeaveSeconds, 0.f);
	TArray<FKeyPose> Head;
	AddFrames(Head, 0.f, LeaveSeconds, &LeavingHeadFirst);
	AddFrames(Head, LeaveSeconds, FallLoopSeconds, &Falling);
	bOk &= WriteLoop(TEXT("AM_Drop_LeaveHead"), Skeleton, Head, LeaveSeconds, 0.f);
	TArray<FKeyPose> Flare;
	AddFrames(Flare, 0.f, FallLoopSeconds, &Flaring);
	bOk &= WriteLoop(TEXT("AM_Drop_Flare"), Skeleton, Flare, 0.f, 0.3f);
	auto WriteSway = [&](const TCHAR* Name, FAirPose (*Pose)(float), float Seconds)
	{
		return WriteLoop(Name, Skeleton, { Key(0.f, Pose(-1.f)), Key(Seconds * 0.5f, Pose(1.f)), Key(Seconds, Pose(-1.f)) }, 0.f, 0.22f);
	};
	bOk &= WriteSway(TEXT("AM_Drop_TurnLeft"), &Turning<true>, 2.2f);
	bOk &= WriteSway(TEXT("AM_Drop_TurnRight"), &Turning<false>, 2.2f);
	bOk &= WriteSway(TEXT("AM_Drop_Fast"), &Hurrying, 1.2f);
	bOk &= WriteLoop(TEXT("AM_Drop_Fall"), Skeleton, Fall, 0.f, 0.3f);
	bOk &= WriteLoop(TEXT("AM_Drop_Dive"), Skeleton, { Key(0.f, Diving(-1.f)), Key(0.35f, Diving(1.f)), Key(0.7f, Diving(-1.f)) }, 0.f, 0.3f);
	bOk &= WriteLoop(TEXT("AM_Drop_Hang"), Skeleton, {
		Key(0.f, Jerked(ArmOut, LegTrailing, LegTrailing, 16.f, 46.f, 0.f)),
		Key(0.14f, Jerked(ArmFlung, LegSwungBack, LegFlungBent, 4.f, 14.f, 15.f)),
		Key(0.32f, Jerked(ArmUp, LegFlung, LegFlungBent, -8.f, -6.f, 25.f)),
		Key(0.62f, Jerked(ArmUp, LegSwungBack, LegFlung, 0.f, 5.f, -11.f)),
		Key(1.f, Hanging(-1.f)),
		Key(2.1f, Hanging(1.f)),
		Key(3.2f, Hanging(-1.f)) }, 1.f, 0.2f);
	bOk &= WriteLoop(TEXT("AM_Drop_Brake"), Skeleton, { Key(0.f, Braking(-1.f)), Key(0.8f, Braking(1.f)), Key(1.6f, Braking(-1.f)) }, 0.f, 0.3f);
	bOk &= BuildRoll(Skeleton, Standing);
	bOk &= IronveilBoardAnimations::Build(Skeleton);
	return bOk;
}

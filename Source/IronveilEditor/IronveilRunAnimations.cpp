#include "IronveilRunAnimations.h"

#include "Animation/AnimSequence.h"
#include "Animation/BlendSpace.h"
#include "Animation/Skeleton.h"
#include "Characters/IronveilAnimInstance.h"
#include "Characters/IronveilBodyFacing.h"
#include "Characters/IronveilMovementTuning.h"
#include "IronveilEditorAssets.h"
#include "IronveilPoseCraft.h"
#include "Misc/PackageName.h"
#include "UObject/Package.h"

namespace IronveilRunAnimationsDetail
{
	using namespace IronveilPoseCraft;
	using IronveilRunAnimations::ECarry;
	using IronveilRunAnimations::RunContact;

	/** Fine enough that a foot between two frames is still where the ground is. */
	constexpr int32 RunRate = 60;

	/** One cycle (two steps) at one speed. Lengths in cm, angles in degrees. */
	struct FGait
	{
		float Speed;
		float Seconds;
		/** Where the ball of the foot comes down, ahead of the hips. */
		float Front;
		/** The hips under their standing height, and how far they rise and fall round that. */
		float Drop;
		float Bob;
		/** How far the ankle is picked up behind on its way forward. */
		float Kick;
		/** The heel over the toes as they leave the ground (FStride::LeavingHeel). */
		float Heel;
		/** The whole trunk forward, of which the hips take their share. */
		float Trunk;
		/** The hips stay near square to the way; the shoulders turn against them, and go down and over to the bearing side. */
		float HipsTurn;
		float ChestTurn;
		float ChestRoll;
		float Sway;
		/** How far the hands swing, 1 at a run. */
		float Pump;
	};

	TArray<FGait> Gaits()
	{
		const UIronveilMovementTuning& Tuning = *GetDefault<UIronveilMovementTuning>();
		const float Run = Tuning.RunSpeed;
		// Seconds a cycle: whole frames, about 3.5 steps a second at the run and 4.1 at the sprint.
		return {
			{ Run / 3.f, 44.f / RunRate, 12.f, 3.5f, 1.4f, 14.f, 46.f, 14.f, 3.f, 5.f, 2.f, 1.5f, 0.45f },
			{ Run * 2.f / 3.f, 38.f / RunRate, 18.5f, 4.8f, 2.2f, 26.f, 60.f, 30.f, 4.5f, 9.f, 3.5f, 2.5f, 0.75f },
			{ Run, 34.f / RunRate, 31.f, 7.7f, 2.8f, 40.f, 64.f, 44.f, 6.f, 13.f, 5.f, 3.5f, 1.f },
			{ Tuning.SprintSpeed, 29.f / RunRate, 36.5f, 9.2f, 3.f, 52.f, 68.f, 48.f, 7.f, 16.f, 6.f, 4.2f, 1.25f },
		};
	}

	/** The run's own, of those. */
	constexpr int32 RunGait = 2;

	/**
	 * Before the belly, clear of the knees, its muzzle rising and falling as it swings with the shoulders, a moment after them.
	 * A long one well ahead of sideways and never near level: seen from beside him it stays between 20 and 45 degrees down.
	 */
	FCarried SwingWeapon(const FGait& Gait, bool bLong, float Phase)
	{
		constexpr float LagSeconds = 0.05f;
		const float Late = Wave(Phase - 0.08f - LagSeconds / Gait.Seconds);
		const float Up = Wave(2.f * Phase + 0.15f);
		return bLong
			? Across({ 44.f + Gait.ChestTurn * 0.3f * Late, -32.f - 4.f * Gait.Pump * Late + 2.f * Up, FVector(-6.f + 4.f * Gait.Pump * Late, 17.f - 2.f * Late, -23.f + 1.6f * Up) })
			: FCarried{ 14.f + Gait.ChestTurn * 1.1f * Late, -36.f - 11.f * Gait.Pump * Late, FVector(-5.f + 4.f * Gait.Pump * Late, 22.5f, -27.f + 1.5f * Up) };
	}

	/** The game leans the whole body forward over its feet: taken out here, so that the ground is level under it there. */
	void TakeOutLean(FPose& Pose, float Speed)
	{
		const UIronveilMovementTuning& Tuning = *GetDefault<UIronveilMovementTuning>();
		const FQuat Upright = Lift(FIronveilBodyFacing::LeanAt(Speed, Tuning.RunSpeed, Tuning.SprintSpeed));
		const FVector Hips = Pose.Position(TEXT("pelvis"));
		Pose.Shift(TEXT("pelvis"), Upright.RotateVector(Hips) - Hips);
		Pose.Turn(TEXT("pelvis"), Upright);
	}

	/** The body at Phase of its cycle: 0 as the left foot comes down, 0.5 as the right does. Dip bends the knees deep (0 to 1). */
	FPose RunPose(const FReferenceSkeleton& Bones, const FPose& Hold, ECarry Carry, const FGait& Gait, float Dip, float Phase, FShortfall& Short)
	{
		const FPose Rest(Bones);
		FPose Pose(Bones);
		Pose.CopyBelow(TEXT("hand_l"), Hold);
		Pose.CopyBelow(TEXT("hand_r"), Hold);

		// The hips: lowest just before the foot under them bears the whole weight, so that they are up again as it pushes off, and over
		// toward it; the leading leg's side forward, the bearing side up.
		const float Bearing = Phase - RunContact * 0.5f;
		constexpr float LowestEarly = 0.05f;
		const float Lead = Wave(Phase + 0.05f);
		const float TowardLeft = Wave(Bearing);
		const float HipsTurn = Gait.HipsTurn * Lead;
		constexpr float HipsRoll = 3.5f;
		// Behind the feet by what the trunk's lean puts ahead of them.
		const float HipsForward = 1.f - 4.f * Dip - Gait.Trunk * 0.07f;
		Pose.Shift(TEXT("pelvis"), FVector(Gait.Sway * 0.45f * TowardLeft, HipsForward, -Gait.Drop - 13.f * Dip - Gait.Bob * Wave(2.f * (Bearing + LowestEarly))));
		Pose.Turn(TEXT("pelvis"), Twist(HipsTurn) * Roll(HipsRoll * TowardLeft) * Lift(-Gait.Trunk * (1.f - BackShare) - 6.f * Dip));

		// The shoulders against the hips; a weapon held on the right sets the left one forward.
		const float ChestTurn = (Carry == ECarry::Long ? 6.f : 0.f) - Gait.ChestTurn * Lead;
		BendBack(Pose, Gait.Trunk + 12.f * Dip, ChestTurn, HipsTurn, -(Gait.ChestRoll + HipsRoll) * TowardLeft);
		// The eyes stay on the way ahead.
		Pose.Turn(TEXT("neck_01"), Twist(-ChestTurn * 0.5f) * Lift(Gait.Trunk * 0.5f + 6.f * Dip));
		Pose.Orient(TEXT("head"), Lift(-6.f) * Roll(1.2f * TowardLeft) * Rest.Transform(TEXT("head")).GetRotation());

		if (Carry == ECarry::Free)
		{
			// The slowest of the cycles is a walk: its arms hang. A runner's elbows are bent and his hands loose fists.
			const float Hanging = FMath::GetMappedRangeValueClamped(FVector2f(0.45f, 0.75f), FVector2f(1.f, 0.f), Gait.Pump);
			PumpArms(Pose, Phase, Gait.Pump, Short, Hanging);
			constexpr float LooseFist = 0.65f;
			CloseHand(Pose, true, LooseFist * (1.f - Hanging));
			CloseHand(Pose, false, LooseFist * (1.f - Hanging));
		}
		else
		{
			CarryWeapon(Pose, Hold, Carry == ECarry::Long, SwingWeapon(Gait, Carry == ECarry::Long, Phase), Short);
		}
		FStride Stride;
		Stride.Pace = Gait.Speed * Gait.Seconds;
		Stride.Contact = RunContact;
		Stride.Front = Gait.Front;
		Stride.Kick = Gait.Kick;
		Stride.LeavingHeel = Gait.Heel;
		Stride.Trail = 0.8f;
		StrideLeg(Pose, Rest, Stride, true, Phase, Short);
		StrideLeg(Pose, Rest, Stride, false, FMath::Frac(Phase + 0.5f), Short);
		TakeOutLean(Pose, Gait.Speed);
		return Pose;
	}

	/** A foot off its own hip: the ball forward of the middle and over the ground, and the heel over the toes. */
	struct FFoot
	{
		float Forward = 0.f;
		float Up = 0.f;
		float Heel = 0.f;
	};

	/** Where the weapon rests while nobody fights: low before the belly, its muzzle at the ground ahead to the left. */
	const FCarried Resting{ 50.f, -34.f, FVector(-12.5f, 13.f, -29.f) };

	/** The body between runs: stopping, standing, in the air, landing. */
	struct FBetween
	{
		/** Back or forward, and up from standing. */
		float HipsForward = 0.f;
		float HipsUp = 0.f;
		float Trunk = 0.f;
		float HipsTurn = 0.f;
		float ChestTurn = 0.f;
		FFoot Left;
		FFoot Right;
		/** Off the middle line. */
		float Track = 8.f;
		float Look = 0.f;
		/** The pistol goes the same way from its own place, a long weapon farther across. */
		FCarried Weapon;
		/** Free arms: hanging at -1, out for balance to about 1; and the left one swung ahead of the right, -1 to 1. */
		float ArmsOut = 0.f;
		float ArmsSwing = 0.f;
		/** Over to the left side. */
		float HipsLeft = 0.f;
	};

	/** The same shape off the other foot. The weapon stays in its hands, and its shoulder ahead. */
	FBetween Mirrored(const FBetween& Shape)
	{
		constexpr float ShoulderAhead = 3.f;
		FBetween Result = Shape;
		Swap(Result.Left, Result.Right);
		Result.HipsTurn = -Shape.HipsTurn;
		Result.ChestTurn = 2.f * ShoulderAhead - Shape.ChestTurn;
		Result.ArmsSwing = -Shape.ArmsSwing;
		Result.HipsLeft = -Shape.HipsLeft;
		return Result;
	}


	FPose BetweenPose(const FReferenceSkeleton& Bones, const FPose& Hold, ECarry Carry, const FBetween& Shape, FShortfall& Short)
	{
		const FPose Rest(Bones);
		FPose Pose(Bones);
		Pose.CopyBelow(TEXT("hand_l"), Hold);
		Pose.CopyBelow(TEXT("hand_r"), Hold);
		Pose.Shift(TEXT("pelvis"), FVector(Shape.HipsLeft, Shape.HipsForward, Shape.HipsUp));
		Pose.Turn(TEXT("pelvis"), Twist(Shape.HipsTurn) * Lift(-Shape.Trunk * 0.5f));
		BendBack(Pose, Shape.Trunk, Shape.ChestTurn, Shape.HipsTurn, 0.f);
		Pose.Turn(TEXT("neck_01"), Twist(-Shape.ChestTurn * 0.5f) * Lift(Shape.Trunk * 0.4f));
		Pose.Orient(TEXT("head"), Lift(Shape.Look) * Rest.Transform(TEXT("head")).GetRotation());
		if (Carry == ECarry::Free)
		{
			for (const bool bLeft : { true, false })
			{
				const float Ahead = bLeft ? Shape.ArmsSwing : -Shape.ArmsSwing;
				const FVector Hand(15.f + 9.f * Shape.ArmsOut, 12.f - 6.f * Shape.ArmsOut + 24.f * Ahead, -36.f + 12.f * Shape.ArmsOut + 9.f * FMath::Max(Ahead, 0.f));
				// At rest the upper arm hangs a hand's breadth off the ribs and five degrees ahead, the elbow bent by twenty: the hand beside the trousers' seam.
				const float Hanging = FMath::Max(-Shape.ArmsOut, 0.f);
				PlaceArm(Pose, bLeft, Pose.Position(Sided(TEXT("upperarm"), bLeft)) + Side(Hand + FVector(2.f, -6.f, -6.5f) * Hanging, bLeft),
					Side(FMath::Lerp(FVector(40.f, -40.f, -26.f), FVector(30.f, -60.f, -20.f), FMath::Min(Hanging, 1.f)), bLeft), Short);
				// Off the seam they are a runner's hands, a little more open.
				constexpr float HalfClosed = 0.5f;
				const float Lifted = 1.f - FMath::Min(Hanging, 1.f);
				StraightenWrist(Pose, bLeft, Lifted);
				CloseHand(Pose, bLeft, HalfClosed * Lifted);
			}
		}
		else
		{
			const bool bLong = Carry == ECarry::Long;
			CarryWeapon(Pose, Hold, bLong, bLong ? Across(Shape.Weapon) : FCarried{ Shape.Weapon.ToLeft * 0.3f, Shape.Weapon.Up - 12.f, Shape.Weapon.Grip + FVector(8.5f, 12.5f, 3.f) }, Short);
		}
		for (const bool bLeft : { true, false })
		{
			const FFoot& Foot = bLeft ? Shape.Left : Shape.Right;
			const FSole Sole(Rest, bLeft, 8.f);
			ReachLeg(Pose, bLeft, Sole.AnkleOver(Side(FVector(Shape.Track, Foot.Forward, Foot.Up), bLeft), Foot.Heel), Side(FVector(7.f, 120.f, 10.f), bLeft), Short);
			Pose.Orient(Sided(TEXT("foot"), bLeft), Sole.Rotation(Foot.Heel));
		}
		return Pose;
	}

	/** Standing with nobody to fight, at Share (0 to 1) of a breath: the weapon low, the weight going a little from foot to foot. */
	FBetween Standing(ECarry Carry, float Share)
	{
		const float Breath = FMath::Sin(2.f * UE_PI * Share);
		FBetween Shape{ 0.f, -1.3f - 0.25f * Breath, 9.f - 0.7f * Breath, 9.f, 13.f, { 21.5f, 0.f, 0.f }, { 6.5f, 0.f, 0.f }, 12.f, -1.f, Resting, -1.f };
		if (Carry == ECarry::Free)
		{
			// With nothing to hold ready: straighter, and nearly square to the way he looks.
			Shape.Trunk -= 4.f;
			Shape.HipsTurn = 5.f;
			Shape.ChestTurn = 6.f;
			Shape.Left.Forward = 16.f;
			Shape.Right.Forward = 5.f;
		}
		Shape.Weapon.Up += 0.9f * Breath;
		Shape.Weapon.Grip.Z += 0.5f * Breath;
		Shape.HipsLeft = 1.f + 0.7f * FMath::Sin(2.f * UE_PI * Share + 1.1f);
		return Shape;
	}

	/** A loop of one breath. */
	UAnimSequence* BuildStanding(const FString& Name, USkeleton* Skeleton, const FReferenceSkeleton& Bones, const FPose& Hold, ECarry Carry, FShortfall& Short)
	{
		constexpr float BreathSeconds = 3.2f;
		constexpr int32 Steps = 16;
		TArray<FKeyPose> Keys;
		for (int32 Step = 0; Step <= Steps; ++Step)
		{
			const float Share = static_cast<float>(Step) / Steps;
			Keys.Add({ Share * BreathSeconds, BetweenPose(Bones, Hold, Carry, Standing(Carry, Share), Short).GetLocal() });
		}
		return WriteClip(Name, Skeleton, Keys, FramesPerSecond, EBetweenKeys::Through);
	}

	/** The stop, one move: the front foot planted, the weight thrown back, and up as the other foot steps in beside it. After it, the landing on the spot. */
	UAnimSequence* BuildSettle(USkeleton* Skeleton, const FReferenceSkeleton& Bones, const FString& StyleName, const FPose& Hold, ECarry Carry, FShortfall& Short)
	{
		auto Key = [&](float Time, const FBetween& Shape) { return FKeyPose{ Time, BetweenPose(Bones, Hold, Carry, Shape, Short).GetLocal() }; };
		constexpr float LandFrom = UIronveilAnimInstance::LandFrom;
		// Hips forward, hips up, trunk, hips' and chest's turn, left foot, right foot, track, look, weapon, arms.
		const TArray<FKeyPose> Keys = {
			Key(0.f, { -8.f, -7.f, 14.f, 7.f, 2.f, { 37.f, 1.f, -10.f }, { -15.f, 0.f, 26.f }, 8.f, -3.f, { 53.f, -29.f, FVector(-7.5f, 15.5f, -27.f) }, 0.4f }),
			Key(0.06f, { -9.f, -10.f, 8.f, 8.f, 6.f, { 33.f, 0.f, 0.f }, { -17.f, 0.f, 20.f }, 10.f, -2.f, { 52.f, -31.f, FVector(-10.f, 14.5f, -29.5f) }, 0.3f }),
			Key(0.13f, { -4.f, -5.f, 8.f, 9.f, 11.f, { 25.f, 0.f, 3.f }, { -4.f, 6.f, 14.f }, 12.f, -1.f, { 50.f, -33.f, FVector(-12.5f, 13.f, -30.f) }, -0.5f }),
			Key(UIronveilAnimInstance::StopSeconds, Standing(Carry, 0.f)),
			Key(LandFrom - 2.f / RunRate, Standing(Carry, 0.f)),
			Key(LandFrom, { 0.f, -4.f, 10.f, 4.f, 0.f, { 26.f, 0.f, 0.f }, { 4.f, 0.f, 12.f }, 11.f, 0.f, Resting, 1.f }),
			Key(LandFrom + 0.07f, { -6.f, -20.f, 26.f, 4.f, 0.f, { 26.f, 0.f, 0.f }, { 2.f, 0.f, 14.f }, 11.f, -4.f, Resting, 1.2f }),
			Key(LandFrom + 0.16f, { -5.f, -16.f, 20.f, 4.f, 0.f, { 26.f, 0.f, 0.f }, { 2.f, 0.f, 12.f }, 11.f, -4.f, Resting, 0.8f }),
			Key(LandFrom + UIronveilAnimInstance::LandSeconds, Standing(Carry, 0.f)),
			// Held, so that it comes to rest there.
			Key(LandFrom + UIronveilAnimInstance::LandSeconds + 0.1f, Standing(Carry, 0.f)),
		};
		return WriteClip(FString::Printf(TEXT("A_%s_Settle"), *StyleName), Skeleton, Keys, RunRate, EBetweenKeys::Through);
	}

	/**
	 * Pushed off both feet: the legs long behind the push with the toes last to leave, the knees up by a third of the way,
	 * and from there on opening again all the way down. No two keys are one shape, and none is where the body rests: a
	 * tuck that was held through the top was a seated statue in the air. The weapon weighs: it hangs back low as the body
	 * is thrown up, and floats up as it falls.
	 */
	UAnimSequence* BuildAir(USkeleton* Skeleton, const FReferenceSkeleton& Bones, const FString& StyleName, const FPose& Hold, ECarry Carry, FShortfall& Short)
	{
		auto Key = [&](float Time, const FBetween& Shape) { return FKeyPose{ Time, BetweenPose(Bones, Hold, Carry, Shape, Short).GetLocal() }; };
		const TArray<FKeyPose> Keys = {
			Key(0.f, { 0.f, 4.f, 9.f, 8.f, -6.f, { 12.f, 0.f, 46.f }, { -6.f, 0.f, 56.f }, 8.f, -3.f, { 50.f, -32.f, FVector(-14.f, 12.f, -32.f) }, -0.2f }),
			// 0.07 s after the key.
			Key(0.114f, { 0.f, 5.2f, 7.f, 7.f, -5.f, { 9.f, -2.3f, 60.f }, { -13.f, -2.3f, 66.f }, 8.f, -4.f, { 50.f, -34.f, FVector(-14.f, 13.5f, -34.f) }, 0.1f }),
			// 0.2 s; the top comes at 0.48 of the clip.
			Key(0.326f, { 0.f, 1.f, 25.f, 5.f, -3.f, { 15.f, 45.f, 38.f }, { -24.f, 35.f, 68.f }, 8.f, -5.f, { 48.f, -29.f, FVector(-13.f, 17.f, -30.f) }, 0.8f }),
			Key(0.6f, { 0.f, 0.f, 17.f, 4.f, 0.f, { 21.f, 33.f, 20.f }, { -14.f, 26.f, 50.f }, 8.f, -6.f, { 46.f, -25.f, FVector(-13.f, 18.f, -23.f) }, 1.1f }),
			Key(0.8f, { 0.f, 1.f, 12.f, 5.f, 1.f, { 25.f, 19.f, 6.f }, { -9.f, 17.f, 36.f }, 8.5f, -6.f, { 43.f, -26.f, FVector(-13.f, 17.f, -22.f) }, 1.25f }),
			Key(1.f, { 0.f, 2.f, 9.f, 5.f, 2.f, { 24.f, 6.f, 0.f }, { -7.f, 8.f, 24.f }, 9.f, -6.f, { 42.f, -30.f, FVector(-13.f, 15.f, -27.f) }, 1.2f }),
		};
		return WriteClip(FString::Printf(TEXT("A_%s_Air"), *StyleName), Skeleton, Keys, RunRate, EBetweenKeys::Through);
	}

	/**
	 * A jump at a run: one long step in the air. Off one foot with the other knee driven up and ahead, the legs changing
	 * over at the top, and down on the foot that pushed off, which is the run itself as that foot comes down.
	 */
	UAnimSequence* BuildLeap(USkeleton* Skeleton, const FReferenceSkeleton& Bones, const FString& StyleName, const FPose& Hold, ECarry Carry, bool bOffLeft, FShortfall& Short)
	{
		const FGait Run = Gaits()[RunGait];
		auto Key = [&](float Time, const FBetween& Shape)
		{
			FPose Pose = BetweenPose(Bones, Hold, Carry, bOffLeft ? Mirrored(Shape) : Shape, Short);
			TakeOutLean(Pose, Run.Speed);
			return FKeyPose{ Time, Pose.GetLocal() };
		};
		// Off the right foot. The knees stay well apart along the way, and pass each other at once at the top. Until then
		// they are never still: the front toes go down and that knee closes, and the back foot is carried up and on.
		const TArray<FKeyPose> Keys = {
			Key(0.f, { 3.f, 0.f, 30.f, -7.f, 14.f, { 24.f, 40.f, 20.f }, { -40.f, 3.f, 64.f }, 7.f, -4.f, { 53.f, -32.f, FVector(-5.f, 16.f, -26.f) }, 0.3f, -0.9f }),
			Key(0.22f, { 0.f, 3.f, 17.f, -9.f, 16.f, { 38.f, 38.f, 2.f }, { -46.f, 33.f, 84.f }, 9.f, -4.f, { 50.f, -22.f, FVector(-7.f, 18.f, -19.f) }, 0.6f, -0.7f }),
			Key(0.42f, { 0.f, 3.f, 11.f, -5.f, 11.f, { 23.f, 37.f, 28.f }, { -33.f, 46.f, 84.f }, 9.f, -5.f, { 50.f, -20.f, FVector(-7.f, 19.f, -14.f) }, 0.7f, -0.35f }),
			Key(0.6f, { 0.f, 1.f, 18.f, 4.f, 2.f, { -14.f, 20.f, 42.f }, { 24.f, 38.f, 20.f }, 8.f, -5.f, { 51.f, -23.f, FVector(-6.f, 17.f, -20.f) }, 0.5f, 0.4f }),
			Key(0.84f, { 0.f, 0.f, 29.f, 7.f, -4.f, { -36.f, 22.f, 66.f }, { 38.f, 17.f, 0.f }, 7.f, -6.f, { 52.f, -27.f, FVector(-4.f, 17.f, -24.f) }, 0.3f, 0.8f }),
			{ 1.f, RunPose(Bones, Hold, Carry, Run, 0.f, bOffLeft ? 0.f : 0.5f, Short).GetLocal() },
		};
		return WriteClip(FString::Printf(TEXT("A_%s_Leap_%s"), *StyleName, bOffLeft ? TEXT("Left") : TEXT("Right")), Skeleton, Keys, RunRate, EBetweenKeys::Through);
	}

	/** One cycle's place in the blend: its ground speed, and how deep its knees are bent. */
	struct FRunSample
	{
		UAnimSequence* Clip = nullptr;
		float Speed = 0.f;
		float Dip = 0.f;
	};

	UBlendSpace* MakeRunBlend(const FString& Name, USkeleton* Skeleton, const TArray<FRunSample>& Samples)
	{
		UPackage* const Package = IronveilEditorAssets::MakeFreshPackage(TEXT("/Game/Characters/Animations") / Name, FPackageName::GetAssetPackageExtension());
		if (!Package)
		{
			return nullptr;
		}
		UBlendSpace* const Blend = NewObject<UBlendSpace>(Package, *Name, RF_Public | RF_Standalone | RF_Transactional);
		Blend->SetSkeleton(Skeleton);
		// The axis settings are protected; the editor's details panel edits them through reflection too.
		FStructProperty* const AxesProperty = FindFProperty<FStructProperty>(UBlendSpace::StaticClass(), TEXT("BlendParameters"));
		FBlendParameter* const Axes = AxesProperty ? AxesProperty->ContainerPtrToValuePtr<FBlendParameter>(Blend) : nullptr;
		if (!Axes)
		{
			UE_LOG(LogIronveilContent, Error, TEXT("UBlendSpace has no BlendParameters property."));
			return nullptr;
		}
		const TArray<FVector2f> Cycles = IronveilRunAnimations::Cycles();
		Axes[0].DisplayName = TEXT("Speed");
		Axes[0].Min = Cycles[0].X;
		Axes[0].Max = Cycles.Last().X;
		Axes[0].GridNum = 6;
		Axes[1].DisplayName = TEXT("Dip");
		Axes[1].Min = 0.f;
		Axes[1].Max = 1.f;
		Axes[1].GridNum = 2;
		Blend->InterpolationParam[0].InterpolationTime = 0.06f;
		bool bOk = true;
		for (const FRunSample& Sample : Samples)
		{
			bOk &= Sample.Clip && Blend->AddSample(Sample.Clip, FVector(Sample.Speed, Sample.Dip, 0.f)) != INDEX_NONE;
		}
		Blend->ResampleData();
		if (!bOk)
		{
			UE_LOG(LogIronveilContent, Error, TEXT("%s: could not add every cycle."), *Name);
		}
		return bOk && IronveilEditorAssets::SaveAsset(Blend) ? Blend : nullptr;
	}
}

TArray<FVector2f> IronveilRunAnimations::Cycles()
{
	TArray<FVector2f> Result;
	for (const IronveilRunAnimationsDetail::FGait& Gait : IronveilRunAnimationsDetail::Gaits())
	{
		Result.Emplace(Gait.Speed, Gait.Seconds);
	}
	return Result;
}

UAnimSequence* IronveilRunAnimations::BuildFreeIdle(USkeleton* Skeleton)
{
	using namespace IronveilRunAnimationsDetail;

	const FReferenceSkeleton Bones = GetOwnBones(*Skeleton);
	FPose Loose(Bones);
	LoosenHand(Loose, true);
	LoosenHand(Loose, false);
	FShortfall Short;
	return BuildStanding(TEXT("A_Unarmed_Idle"), Skeleton, Bones, Loose, ECarry::Free, Short);
}

TArray<FTransform> IronveilRunAnimations::ComingDown(const FReferenceSkeleton& Bones, const IronveilPoseCraft::FPose& Hold, ECarry Carry)
{
	using namespace IronveilRunAnimationsDetail;

	FShortfall Short;
	return RunPose(Bones, Hold, Carry, Gaits()[RunGait], 0.f, 0.5f, Short).GetLocal();
}

IronveilRunAnimations::FClips IronveilRunAnimations::Build(USkeleton* Skeleton, const FString& StyleName, const UAnimSequence& HoldClip, ECarry Carry)
{
	using namespace IronveilRunAnimationsDetail;

	const FReferenceSkeleton Bones = GetOwnBones(*Skeleton);
	const UIronveilMovementTuning& Tuning = *GetDefault<UIronveilMovementTuning>();
	FPose Hold(Bones);
	Hold.TakeFrom(HoldClip, 0.0);

	TArray<FRunSample> Samples;
	for (const float Dip : { 0.f, 1.f })
	{
		for (const FGait& Gait : Gaits())
		{
			const int32 Frames = FMath::RoundToInt32(Gait.Seconds * RunRate);
			const FQuat Leaned = Lift(-FIronveilBodyFacing::LeanAt(Gait.Speed, Tuning.RunSpeed, Tuning.SprintSpeed));
			FShortfall Short;
			TArray<FKeyPose> Keys;
			// A foot on the ground, seen from the ground: how far it strays while it stands.
			FBox Stood(ForceInit);
			// As its toes leave the ground: how far the thigh is behind upright, and how far the knee is from straight.
			float ThighBack = 0.f;
			float KneeBent = 0.f;
			for (int32 Frame = 0; Frame <= Frames; ++Frame)
			{
				const float Phase = static_cast<float>(Frame % Frames) / Frames;
				const FPose Pose = RunPose(Bones, Hold, Carry, Gait, Dip, Phase, Short);
				Keys.Add({ static_cast<float>(Frame) / RunRate, Pose.GetLocal() });
				if (Frame < Frames && Phase < RunContact)
				{
					Stood += Leaned.RotateVector(Pose.Position(TEXT("ball_l"))) + FVector(0.f, Gait.Speed * Phase * Gait.Seconds, 0.f);
					const FVector Thigh = Leaned.RotateVector(Pose.Position(TEXT("calf_l")) - Pose.Position(TEXT("thigh_l"))).GetSafeNormal();
					const FVector Shin = Leaned.RotateVector(Pose.Position(TEXT("foot_l")) - Pose.Position(TEXT("calf_l"))).GetSafeNormal();
					ThighBack = FMath::RadiansToDegrees(FMath::Atan2(-Thigh.Y, -Thigh.Z));
					KneeBent = FMath::RadiansToDegrees(FMath::Acos(Thigh | Shin));
				}
			}
			const FVector Strays = Stood.GetSize();
			UE_LOG(LogIronveilContent, Display, TEXT("Run|%s|%.0f cm/s|dip %.0f|%.1f steps a second of %.0f cm|a standing foot strays %.1f, %.1f, %.1f cm|pushes off with the thigh %.0f back, the knee %.0f bent|%s"), *StyleName, Gait.Speed, Dip,
				2.f / Gait.Seconds, Gait.Speed * Gait.Seconds * 0.5f, Strays.X, Strays.Y, Strays.Z, ThighBack, KneeBent, *Short.ToString());
			const FString Name = FString::Printf(TEXT("A_%s_Run_%.0f%s"), *StyleName, Gait.Speed, Dip > 0.f ? TEXT("_Low") : TEXT(""));
			Samples.Add({ WriteClip(Name, Skeleton, Keys, RunRate), Gait.Speed, Dip });
		}
	}
	FShortfall Short;
	FClips Clips;
	Clips.Run = MakeRunBlend(FString::Printf(TEXT("BS_%s_Run"), *StyleName), Skeleton, Samples);
	Clips.Ready = BuildStanding(FString::Printf(TEXT("A_%s_Ready"), *StyleName), Skeleton, Bones, Hold, Carry, Short);
	Clips.Settle = BuildSettle(Skeleton, Bones, StyleName, Hold, Carry, Short);
	Clips.Air = BuildAir(Skeleton, Bones, StyleName, Hold, Carry, Short);
	Clips.LeapRight = BuildLeap(Skeleton, Bones, StyleName, Hold, Carry, false, Short);
	Clips.LeapLeft = BuildLeap(Skeleton, Bones, StyleName, Hold, Carry, true, Short);
	UE_LOG(LogIronveilContent, Display, TEXT("Run|%s|standing, stop, jumps and landing|%s"), *StyleName, *Short.ToString());
	return Clips;
}

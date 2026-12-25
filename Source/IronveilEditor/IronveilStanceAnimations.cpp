#include "IronveilStanceAnimations.h"

#include "Animation/AnimSequence.h"
#include "Animation/Skeleton.h"
#include "Characters/IronveilAnimInstance.h"
#include "Characters/IronveilMovementTuning.h"
#include "IronveilEditorAssets.h"
#include "IronveilPoseCraft.h"

namespace IronveilStanceAnimationsDetail
{
	using namespace IronveilPoseCraft;
	using IronveilRunAnimations::ECarry;
	using IronveilStanceAnimations::FMoveClip;

	/** Fine enough that a foot between two frames is still where the ground is. */
	constexpr int32 StepRate = 60;

	struct FHeading
	{
		const TCHAR* Name;
		/** To the right of ahead (degrees). */
		float Direction;
	};
	constexpr FHeading Headings[] = {
		{ TEXT("Fwd"), 0.f }, { TEXT("Fwd_Right"), 45.f }, { TEXT("Right"), 90.f }, { TEXT("Bwd_Right"), 135.f },
		{ TEXT("Bwd"), 180.f }, { TEXT("Bwd_Left"), -135.f }, { TEXT("Left"), -90.f }, { TEXT("Fwd_Left"), -45.f },
	};

	/** One cycle (two steps) at one speed, any way. Lengths in cm, angles in degrees. */
	struct FFootwork
	{
		float Speed;
		float Seconds;
		float Contact;
		/** Where the ball of the foot comes down, ahead of the middle the way the body goes; and backing away, behind it. */
		float Front;
		float BackFront;
		float Kick;
		/** The hips under their standing height, and how far they rise and fall round that. */
		float Drop;
		float Bob;
		float Trunk;
		float LeavingHeel;
		float Track;
		float KneeOut;
		float Pump;
	};

	/** The hips toward the line the feet go along: nearly all the way when it is near straight ahead, and as far as a waist turns beside. */
	float HipsToward(float Line) { return Line * (FMath::Abs(Line) > 60.f ? 0.62f : 0.85f); }

	FPose FootworkPose(const FReferenceSkeleton& Bones, const FFootwork& Work, float Direction, float Phase, FShortfall& Short)
	{
		const FPose Rest(Bones);
		FPose Pose(Bones);
		const bool bBackward = FMath::Abs(Direction) > 100.f;
		const float Line = bBackward ? Direction - FMath::Sign(Direction) * 180.f : Direction;
		const float Hips = HipsToward(Line);

		const float Bearing = Phase - Work.Contact * 0.5f;
		constexpr float LowestEarly = 0.035f;
		const float TowardLeft = Wave(Bearing);
		const float Lead = Wave(Phase + 0.05f) * (bBackward ? -1.f : 1.f);
		constexpr float HipsRoll = 3.f;
		const FVector Weight = Twist(Hips).RotateVector(FVector(1.2f * TowardLeft, -Work.Trunk * 0.12f, 0.f));
		Pose.Shift(TEXT("pelvis"), Weight + FVector(0.f, 0.f, -Work.Drop - Work.Bob * Wave(2.f * (Bearing + LowestEarly))));
		Pose.Turn(TEXT("pelvis"), Twist(Hips + 4.f * Lead) * Roll(HipsRoll * TowardLeft) * Lift(-Work.Trunk * (1.f - BackShare)));
		BendBack(Pose, Work.Trunk, -5.f * Lead * Work.Pump, Hips + 4.f * Lead, -HipsRoll * TowardLeft);
		Pose.Turn(TEXT("neck_01"), Lift(Work.Trunk * 0.4f));
		Pose.Orient(TEXT("head"), Rest.Transform(TEXT("head")).GetRotation());
		PumpArms(Pose, Phase, Work.Pump, Short);

		FStride Stride;
		Stride.Pace = Work.Speed * Work.Seconds;
		Stride.Contact = Work.Contact;
		Stride.Front = bBackward ? Work.BackFront : Work.Front;
		Stride.Kick = bBackward ? Work.Kick * 0.6f : Work.Kick;
		Stride.Track = Work.Track;
		Stride.KneeOut = Work.KneeOut;
		// Backing away the toes come down first and the heel after them.
		Stride.LandingHeel = bBackward ? 30.f : 6.f;
		Stride.LeavingHeel = bBackward ? 12.f : Work.LeavingHeel;
		Stride.Line = Line;
		Stride.Pointing = Hips + (Line - Hips) * 0.25f;
		Stride.bBackward = bBackward;
		StrideLeg(Pose, Rest, Stride, true, Phase, Short);
		StrideLeg(Pose, Rest, Stride, false, FMath::Frac(Phase + 0.5f), Short);
		RestJoints(Pose);
		Short.NoteGround(Pose);
		return Pose;
	}

	/** Every way at Work's speed. */
	bool BuildWays(TArray<FMoveClip>& Clips, USkeleton* Skeleton, const FString& Name, const FFootwork& Work)
	{
		const FReferenceSkeleton& Bones = Skeleton->GetReferenceSkeleton();
		const int32 Frames = FMath::RoundToInt32(Work.Seconds * StepRate);
		bool bOk = true;
		for (const FHeading& Heading : Headings)
		{
			FShortfall Short;
			TArray<FKeyPose> Keys;
			double HeadHeight = 0.0;
			for (int32 Frame = 0; Frame <= Frames; ++Frame)
			{
				const FPose Pose = FootworkPose(Bones, Work, Heading.Direction, static_cast<float>(Frame % Frames) / Frames, Short);
				Keys.Add({ static_cast<float>(Frame) / StepRate, Pose.GetLocal() });
				HeadHeight += Pose.Position(TEXT("head")).Z / (Frames + 1);
			}
			UE_LOG(LogIronveilContent, Display, TEXT("Steps|%s_%s|%.0f cm/s|head at %.1f cm|%s"), *Name, Heading.Name, Work.Speed, HeadHeight, *Short.ToString());
			UAnimSequence* Clip = WriteClip(Name + TEXT("_") + Heading.Name, Skeleton, Keys, StepRate);
			bOk &= Clip != nullptr;
			Clips.Add({ Clip, Heading.Direction, Work.Speed });
		}
		return bOk;
	}

	/** A foot, or a knee's shin and foot: the ball's place (to the body's own side of the middle, ahead, over the ground), the heel over it, and which way the knee goes from the hip. */
	struct FPlant
	{
		FVector Ball = FVector::ZeroVector;
		float Heel = 0.f;
		FVector Knee = FVector(10.f, 120.f, 10.f);
	};

	/** The body near the ground or a wall's top. Places are to the body's left, ahead and up from the ground between its feet. */
	struct FLow
	{
		FVector Hips = FVector::ZeroVector;
		/** The hips forward, turned to the right, and their left side up; then the back over them, to the same three. */
		float Trunk = 0.f;
		float Turn = 0.f;
		float Tilt = 0.f;
		float Back = 0.f;
		float BackTilt = 0.f;
		float Look = 0.f;
		FPlant Left;
		FPlant Right;
		/** From between the shoulders. */
		FCarried Weapon;
		/** Off the weapon: where the left wrist is, palm down, and which way its elbow goes from the shoulder. */
		bool bLeftHandFree = false;
		FVector LeftHand = FVector::ZeroVector;
		FVector LeftElbow = FVector(40.f, -20.f, -10.f);
	};

	FPose LowPose(const FReferenceSkeleton& Bones, const FPose& Hold, ECarry Carry, const FLow& Shape, FShortfall& Short)
	{
		const FPose Rest(Bones);
		FPose Pose(Bones);
		Pose.CopyBelow(TEXT("hand_r"), Hold);
		if (!Shape.bLeftHandFree)
		{
			Pose.CopyBelow(TEXT("hand_l"), Hold);
		}
		Pose.Shift(TEXT("pelvis"), Shape.Hips - Pose.Position(TEXT("pelvis")));
		Pose.Turn(TEXT("pelvis"), Twist(Shape.Turn) * Roll(Shape.Tilt) * Lift(-Shape.Trunk));
		for (const TCHAR* Bone : { TEXT("spine_01"), TEXT("spine_03"), TEXT("spine_05") })
		{
			Pose.Turn(Bone, Twist(-Shape.Turn / 3.f) * Roll(Shape.BackTilt / 3.f) * Lift(-Shape.Back / 3.f));
		}
		// The eyes stay on the way ahead.
		Pose.Turn(TEXT("neck_01"), Lift((Shape.Trunk + Shape.Back) * 0.5f) * Roll(-(Shape.Tilt + Shape.BackTilt) * 0.4f));
		Pose.Orient(TEXT("head"), Lift(Shape.Look) * Roll((Shape.Tilt + Shape.BackTilt) * 0.25f) * Rest.Transform(TEXT("head")).GetRotation());

		if (Carry == ECarry::Free)
		{
			for (const bool bLeft : { true, false })
			{
				PlaceArm(Pose, bLeft, Pose.Position(Sided(TEXT("upperarm"), bLeft)) + Side(FVector(14.f, 16.f, -34.f), bLeft), Side(FVector(40.f, -40.f, -26.f), bLeft), Short);
			}
		}
		else
		{
			const bool bLong = Carry == ECarry::Long;
			CarryWeapon(Pose, Hold, bLong, bLong ? Shape.Weapon : FCarried{ Shape.Weapon.ToLeft * 0.3f, Shape.Weapon.Up - 12.f, Shape.Weapon.Grip + FVector(4.f, 8.f, 3.f) }, Short);
		}
		if (Shape.bLeftHandFree)
		{
			PlaceArm(Pose, true, Shape.LeftHand, Shape.LeftElbow, Short);
			LayPalm(Pose, Rest, true, 12.f);
		}
		for (const bool bLeft : { true, false })
		{
			const FPlant& Plant = bLeft ? Shape.Left : Shape.Right;
			const FSole Sole(Rest, bLeft, 8.f);
			ReachLeg(Pose, bLeft, Sole.AnkleOver(Side(Plant.Ball, bLeft), Plant.Heel), Side(Plant.Knee, bLeft), Short);
			Pose.Orient(Sided(TEXT("foot"), bLeft), Sole.Rotation(Plant.Heel));
		}
		return Pose;
	}

	/** The crouched hips' height over the ground, still and moving: the head stays level when a player stops. */
	constexpr float CrouchedHips = 50.f;

	/** On the right knee, breathing. */
	FLow Kneeling(float Breath)
	{
		FLow Shape;
		Shape.Hips = FVector(1.f, -5.f, CrouchedHips - 0.3f * Breath);
		Shape.Trunk = 12.f;
		Shape.Back = 12.f - 0.8f * Breath;
		Shape.Left = { FVector(12.f, 25.f, 0.f), 0.f, FVector(22.f, 120.f, 40.f) };
		Shape.Right = { FVector(13.f, -42.f, 0.f), 66.f, FVector(14.f, 60.f, -90.f) };
		return Shape;
	}

	// Lying down, in component space (the floor at Z = 0). The hips lie a little ahead of the capsule's middle so the body, from
	// the head to the feet, is centred on it.
	constexpr float PronePelvisForward = 8.f;
	constexpr float PronePelvisHeight = 14.f;
	constexpr float ProneAnkleHeight = 14.5f;
	/** Free hands: the wrists rest this high, ahead of the shoulders. */
	constexpr float ProneWristHeight = 9.f;
	constexpr float ProneCrawlCycleSeconds = 1.2f;
	constexpr float ProneBreathSeconds = 2.4f;

	/**
	 * The prone body at crawl phase Phase (-1 to 1: 1 draws the left knee up and reaches the left elbow forward, -1 the
	 * right; 0 lies still) with the chest Breath (0 to 1) of a breath up.
	 */
	FPose PronePose(const FReferenceSkeleton& Bones, const FPose& Base, bool bArmed, float Phase, float Breath)
	{
		// From the rest pose (straight, square), not Base, whose stance twists the hips and chest; only the grips come
		// from Base.
		FPose Pose(Bones);
		Pose.CopyBelow(TEXT("hand_l"), Base);
		Pose.CopyBelow(TEXT("hand_r"), Base);

		// Face down along the ground, the hips rolling toward the knee being drawn up and the shoulders the other way.
		Pose.Turn(TEXT("pelvis"), FQuat::FindBetweenNormals(FVector::UpVector, FVector(0.f, 1.f, 0.f)));
		Pose.Turn(TEXT("pelvis"), Roll(6.f * Phase));
		Pose.Shift(TEXT("pelvis"), FVector(0.f, PronePelvisForward, PronePelvisHeight) - Pose.Position(TEXT("pelvis")));

		// The chest up on the elbows, the head up to look ahead.
		Pose.Turn(TEXT("spine_02"), Lift(5.f));
		Pose.Turn(TEXT("spine_03"), Roll(-6.f * Phase) * Lift(8.f));
		Pose.Turn(TEXT("spine_05"), Roll(-7.f * Phase) * Lift(10.f + 1.5f * Breath));
		Pose.Turn(TEXT("neck_01"), Lift(27.f));
		Pose.Turn(TEXT("head"), Roll(7.f * Phase) * Lift(30.f));

		// The legs: straight back and a little apart, or (crawling) one knee drawn up and out to the side. The feet
		// point back and out, toes down.
		auto PlaceLeg = [&Pose](bool bLeft, float Draw)
		{
			const FName Foot = Sided(TEXT("foot"), bLeft);
			const FVector Hip = Pose.Position(Sided(TEXT("thigh"), bLeft));
			const FVector Straight(15.f, -84.f, 0.f);
			const FVector Drawn(27.f, -65.f, 0.f);
			FVector Ankle = Hip + Side(FMath::Lerp(Straight, Drawn, Draw), bLeft);
			Ankle.Z = ProneAnkleHeight;
			// Straight, the knee faces the ground; drawn up, it points out to the side.
			const FVector KneeDown = Hip + Side(FVector(8.f, -42.f, 0.f), bLeft) + FVector(0.f, 0.f, -60.f);
			const FVector KneeOut = Hip + Side(FVector(70.f, -25.f, 0.f), bLeft);
			Pose.Reach(Sided(TEXT("thigh"), bLeft), Sided(TEXT("calf"), bLeft), Foot, Ankle, FMath::Lerp(KneeDown, KneeOut, Draw));
			const FVector Toes = (Pose.Position(Sided(TEXT("ball"), bLeft)) - Pose.Position(Foot)).GetSafeNormal();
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
			// the elbows rest on the ground out to the sides, and go forward in turn with the hands as the body crawls.
			const FTransform BaseRight = Base.Transform(TEXT("hand_r"));
			const FTransform LeftInRight = Base.Transform(TEXT("hand_l")).GetRelativeTransform(BaseRight);
			const FVector HandFromHead = BaseRight.GetLocation() - Base.Position(TEXT("head"));
			const FVector Sway(1.5f * Phase, -5.f * FMath::Abs(Phase), 0.f);
			const FTransform Right(BaseRight.GetRotation(), Pose.Position(TEXT("head")) + HandFromHead + Sway);
			const FTransform Left = LeftInRight * Right;
			Pose.Reach(TEXT("upperarm_r"), TEXT("lowerarm_r"), TEXT("hand_r"), Right.GetLocation(), RightShoulder + Side(FVector(44.f, 14.f - 30.f * Phase, -30.f), false));
			Pose.Orient(TEXT("hand_r"), Right.GetRotation());
			Pose.Reach(TEXT("upperarm_l"), TEXT("lowerarm_l"), TEXT("hand_l"), Left.GetLocation(), LeftShoulder + Side(FVector(44.f, 14.f + 30.f * Phase, -30.f), true));
			Pose.Orient(TEXT("hand_l"), Left.GetRotation());
		}
		else
		{
			// Forearms on the ground ahead of the shoulders; crawling, each elbow reaches forward in turn.
			auto RestArm = [&Pose](bool bLeft, const FVector& Shoulder, float Reach)
			{
				FVector Wrist = Shoulder + Side(FVector(-6.f, 36.f + 14.f * Reach, 0.f), bLeft);
				Wrist.Z = ProneWristHeight;
				Pose.Reach(Sided(TEXT("upperarm"), bLeft), Sided(TEXT("lowerarm"), bLeft), Sided(TEXT("hand"), bLeft), Wrist, Shoulder + Side(FVector(40.f, 5.f + 10.f * Reach, -32.f), bLeft));
			};
			RestArm(true, LeftShoulder, Phase);
			RestArm(false, RightShoulder, -Phase);
		}
		RestJoints(Pose);
		return Pose;
	}

	/** One hold style's own part of every pose here. */
	class FBody
	{
	public:
		FBody(USkeleton* InSkeleton, const FString& InStyle, const UAnimSequence& HoldClip, ECarry InCarry)
			: Skeleton(InSkeleton)
			, Bones(InSkeleton->GetReferenceSkeleton())
			, Style(InStyle)
			, Hold(Bones)
			, Carry(InCarry)
		{
			Hold.TakeFrom(HoldClip, 0.0);
		}

		UAnimSequence* ProneIdle() const
		{
			const FPose Still = Prone(0.f, 0.f);
			// Where the body lies, for fitting the prone hitboxes (AIronveilCharacter).
			for (const TCHAR* Bone : { TEXT("pelvis"), TEXT("spine_05"), TEXT("head"), TEXT("hand_r"), TEXT("foot_l") })
			{
				UE_LOG(LogIronveilContent, Display, TEXT("  %s prone: %s at %s"), *Style, Bone, *Still.Position(Bone).ToCompactString());
			}
			return WriteClip(Name(TEXT("Prone_Idle")), Skeleton, {
				{ 0.f, Still.GetLocal() }, { ProneBreathSeconds * 0.5f, Prone(0.f, 1.f).GetLocal() }, { ProneBreathSeconds, Still.GetLocal() } });
		}

		UAnimSequence* ProneCrawl() const
		{
			TArray<FKeyPose> Keys;
			FShortfall Short;
			constexpr int32 Steps = 24;
			for (int32 Step = 0; Step <= Steps; ++Step)
			{
				const float Share = static_cast<float>(Step) / Steps;
				const FPose Pose = Prone(Wave(Share), 0.f);
				Short.NoteGround(Pose);
				Keys.Add({ Share * ProneCrawlCycleSeconds, Pose.GetLocal() });
			}
			UE_LOG(LogIronveilContent, Display, TEXT("Low|%s crawls|%s"), *Style, *Short.ToString());
			return WriteClip(Name(TEXT("Prone_Crawl")), Skeleton, Keys, FramesPerSecond, EBetweenKeys::Through);
		}

		/** The knees bend and the left hand goes out, the right knee comes down, the hand takes the weight, and the chest follows. */
		UAnimSequence* LieDown() const
		{
			FShortfall Short;
			FLow Bent;
			Bent.Hips = FVector(0.f, -3.f, 78.f);
			Bent.Trunk = 12.f;
			Bent.Back = 14.f;
			Bent.Left = { FVector(9.f, 20.f, 0.f), 0.f };
			Bent.Right = { FVector(9.f, -20.f, 0.f), 24.f };
			Bent.Weapon = { 48.f, -30.f, FVector(-14.f, 14.f, -30.f) };
			FLow Dropping = Bent;
			Dropping.Hips = FVector(0.f, -6.f, 59.f);
			Dropping.Trunk = 26.f;
			Dropping.Back = 24.f;
			Dropping.Left = { FVector(10.f, 22.f, 0.f), 6.f, FVector(18.f, 120.f, 10.f) };
			Dropping.Right = { FVector(10.f, -38.f, 0.f), 54.f, FVector(8.f, 100.f, -40.f) };
			Dropping.Weapon = { 34.f, -20.f, FVector(-18.f, 16.f, -26.f) };
			Dropping.bLeftHandFree = true;
			Dropping.LeftHand = FVector(18.f, 48.f, 40.f);
			FLow Knelt = Dropping;
			Knelt.Hips = FVector(-1.f, -4.f, 40.f);
			Knelt.Trunk = 56.f;
			Knelt.Back = 24.f;
			Knelt.Left = { FVector(20.f, -24.f, 1.f), 66.f, FVector(70.f, 50.f, -10.f) };
			Knelt.Right = { FVector(13.f, -74.f, 1.f), 92.f, FVector(8.f, 20.f, -90.f) };
			Knelt.Weapon = { 14.f, 0.f, FVector(-20.f, 22.f, -14.f) };
			Knelt.LeftHand = FVector(20.f, 50.f, 7.f);
			FLow Lowered = Knelt;
			Lowered.Hips = FVector(0.f, 3.f, 25.f);
			Lowered.Trunk = 70.f;
			Lowered.Back = 2.f;
			Lowered.Left = { FVector(24.f, -62.f, 1.f), 112.f, FVector(70.f, -10.f, -20.f) };
			Lowered.Right = { FVector(17.f, -80.f, 1.f), 122.f, FVector(10.f, -30.f, -90.f) };
			Lowered.Weapon = { 4.f, 4.f, FVector(-16.f, 30.f, -10.f) };
			return Write(TEXT("LieDown"), { { 0.f, Bent }, { 0.08f, Dropping }, { 0.17f, Knelt }, { 0.25f, Lowered } }, {}, UIronveilAnimInstance::LieDownSeconds, Prone(0.f, 0.f).GetLocal());
		}

		/** The chest pushed up off the left hand, the left foot brought under, and up off the right knee: crouched on the way (UIronveilAnimInstance::GetUpKneeling). */
		UAnimSequence* GetUp() const
		{
			FLow Pushed;
			Pushed.Hips = FVector(0.f, 2.f, 28.f);
			Pushed.Trunk = 62.f;
			Pushed.Back = -4.f;
			Pushed.Left = { FVector(24.f, -40.f, 1.f), 96.f, FVector(70.f, 20.f, 0.f) };
			Pushed.Right = { FVector(15.f, -76.f, 1.f), 112.f, FVector(8.f, -10.f, -90.f) };
			Pushed.Weapon = { 8.f, 0.f, FVector(-17.f, 28.f, -12.f) };
			Pushed.bLeftHandFree = true;
			Pushed.LeftHand = FVector(20.f, 52.f, 7.f);
			FLow Knelt = Pushed;
			Knelt.Hips = FVector(0.f, -5.f, 46.f);
			Knelt.Trunk = 34.f;
			Knelt.Back = 18.f;
			Knelt.Left = { FVector(12.f, 22.f, 0.f), 8.f, FVector(26.f, 120.f, 30.f) };
			Knelt.Right = { FVector(13.f, -44.f, 0.f), 74.f, FVector(8.f, 50.f, -90.f) };
			Knelt.Weapon = { 28.f, -14.f, FVector(-16.f, 20.f, -24.f) };
			Knelt.LeftHand = FVector(16.f, 46.f, 30.f);
			FLow Rising = Knelt;
			Rising.Hips = FVector(0.f, -4.f, 68.f);
			Rising.Trunk = 18.f;
			Rising.Back = 16.f;
			Rising.Left = { FVector(10.f, 18.f, 0.f), 0.f };
			Rising.Right = { FVector(10.f, -26.f, 0.f), 40.f };
			Rising.Weapon = { 44.f, -28.f, FVector(-14.f, 14.f, -29.f) };
			Rising.bLeftHandFree = false;
			FLow Up = Rising;
			Up.Hips = FVector(1.f, -2.f, 90.f);
			Up.Trunk = 4.f;
			Up.Back = 5.f;
			Up.Left = { FVector(14.f, 9.f, 0.f), 0.f };
			Up.Right = { FVector(14.f, -10.f, 0.f), 4.f };
			Up.Weapon = { 50.f, -32.f, FVector(-14.f, 12.f, -31.f) };
			return Write(TEXT("GetUp"), { { 0.07f, Pushed }, { UIronveilAnimInstance::GetUpKneeling, Knelt }, { 0.23f, Rising }, { UIronveilAnimInstance::GetUpSeconds, Up } }, Prone(0.f, 0.f).GetLocal(), 0.f, {});
		}

		/**
		 * One second for the whole way (UIronveilAnimInstance::VaultTime): off the left foot, up beside the wall with the left
		 * hand going to its top, over it leaning on that arm with both legs out to the right, and down on the right foot into
		 * the run. The ground here is the tucked body's own underside, which passes a little over the wall's top; the hand is
		 * put exactly on the wall by the body's graph.
		 */
		UAnimSequence* Vault() const
		{
			FLow Off;
			Off.Hips = FVector(0.f, 0.f, 84.f);
			Off.Trunk = 14.f;
			Off.Back = 16.f;
			Off.Left = { FVector(7.f, -10.f, 0.f), 20.f };
			Off.Right = { FVector(8.f, 8.f, 26.f), 50.f };
			Off.Weapon = { 30.f, 10.f, FVector(-18.f, 20.f, -24.f) };
			Off.bLeftHandFree = true;
			Off.LeftHand = FVector(22.f, 44.f, 104.f);
			FLow Springing = Off;
			Springing.Hips = FVector(-2.f, 3.f, 72.f);
			Springing.Trunk = 22.f;
			Springing.Tilt = -8.f;
			Springing.Back = 22.f;
			Springing.Left = { FVector(5.f, -34.f, -22.f), 62.f };
			Springing.Right = { FVector(20.f, 26.f, 30.f), 26.f, FVector(40.f, 120.f, 30.f) };
			Springing.Weapon = { 20.f, 26.f, FVector(-18.f, 22.f, -18.f) };
			Springing.LeftHand = FVector(23.f, 46.f, 56.f);
			FLow Rolling = Springing;
			Rolling.Hips = FVector(-8.f, 4.f, 30.f);
			Rolling.Trunk = 30.f;
			Rolling.Tilt = -24.f;
			Rolling.Back = 18.f;
			Rolling.BackTilt = -8.f;
			Rolling.Left = { FVector(-22.f, -36.f, 12.f), 62.f, FVector(-40.f, 90.f, 20.f) };
			Rolling.Right = { FVector(54.f, 22.f, 14.f), 24.f, FVector(80.f, 90.f, 40.f) };
			Rolling.LeftHand = FVector(24.f, 34.f, -5.f);
			Rolling.LeftElbow = FVector(40.f, -40.f, 0.f);
			FLow Over = Rolling;
			Over.Hips = FVector(-14.f, 4.f, 14.f);
			Over.Trunk = 26.f;
			Over.Tilt = -34.f;
			Over.Back = 14.f;
			Over.BackTilt = -8.f;
			Over.Left = { FVector(-56.f, -6.f, 10.f), 40.f, FVector(-70.f, 90.f, 40.f) };
			Over.Right = { FVector(70.f, 34.f, 16.f), 30.f, FVector(80.f, 80.f, 40.f) };
			Over.Weapon = { 14.f, 34.f, FVector(-18.f, 22.f, -14.f) };
			Over.LeftHand = FVector(26.f, 0.f, -5.f);
			FLow Leaving = Over;
			Leaving.Hips = FVector(-6.f, 2.f, 44.f);
			Leaving.Trunk = 22.f;
			Leaving.Tilt = -16.f;
			Leaving.Back = 14.f;
			Leaving.BackTilt = 0.f;
			Leaving.Left = { FVector(-20.f, -20.f, 26.f), 56.f, FVector(-20.f, 110.f, 10.f) };
			Leaving.Right = { FVector(24.f, 34.f, 6.f), 14.f, FVector(30.f, 120.f, 20.f) };
			Leaving.LeftHand = FVector(34.f, -34.f, 28.f);
			Leaving.LeftElbow = FVector(20.f, -60.f, 10.f);
			FLow Reaching = Leaving;
			Reaching.Hips = FVector(-1.f, 0.f, 82.f);
			Reaching.Trunk = 18.f;
			Reaching.Tilt = -3.f;
			Reaching.Back = 16.f;
			Reaching.Left = { FVector(4.f, -30.f, 30.f), 64.f };
			Reaching.Right = { FVector(8.f, 30.f, 5.f), 4.f };
			Reaching.Weapon = { 46.f, -8.f, FVector(-8.f, 18.f, -22.f) };
			Reaching.LeftHand = FVector(30.f, -14.f, 92.f);
			const float Top = UIronveilAnimInstance::VaultTop;
			const float Past = UIronveilAnimInstance::VaultPast;
			return Write(TEXT("Vault"), { { 0.f, Off }, { Top * 0.45f, Springing }, { Top, Rolling }, { FMath::Lerp(Top, Past, 0.5f), Over }, { Past, Leaving }, { FMath::Lerp(Past, 1.f, 0.5f), Reaching } },
				{}, 1.f, IronveilRunAnimations::ComingDown(Bones, Hold, Carry), /*bOnGround*/ false);
		}

	private:
		struct FLowKey
		{
			float Time;
			FLow Shape;
		};

		FString Name(const TCHAR* Move) const { return FString::Printf(TEXT("A_%s_%s"), *Style, Move); }

		FPose Prone(float Phase, float Breath) const { return PronePose(Bones, Hold, Carry != ECarry::Free, Phase, Breath); }

		/** A pose of its own before them (at 0) or after them (at EndTime), if any. Over a wall (not bOnGround) a leg may hang below the body's underside. */
		UAnimSequence* Write(const TCHAR* Move, const TArray<FLowKey>& Shapes, const TArray<FTransform>& Start, float EndTime, const TArray<FTransform>& End, bool bOnGround = true) const
		{
			FShortfall Short;
			TArray<FKeyPose> Keys;
			if (!Start.IsEmpty())
			{
				Keys.Add({ 0.f, Start });
			}
			for (const FLowKey& Key : Shapes)
			{
				Keys.Add({ Key.Time, LowPose(Bones, Hold, Carry, Key.Shape, Short).GetLocal() });
			}
			if (!End.IsEmpty())
			{
				Keys.Add({ EndTime, End });
			}
			TArray<FKeyPose> Frames = SampleByLimbs(Bones, Keys, StepRate);
			FPose Pose(Bones);
			FString Heights;
			for (FKeyPose& Frame : Frames)
			{
				FShortfall Here;
				Pose.TakeFrom(Frame.Local);
				if (bOnGround)
				{
					RestJoints(Pose);
					Frame.Local = Pose.GetLocal();
				}
				Here.NoteGround(Pose);
				Short.NoteGround(Pose);
				Heights += FString::Printf(TEXT(" %.0f/%.0f"), Here.LowestJoint, Here.LowestToe);
			}
			UE_LOG(LogIronveilContent, Display, TEXT("Low|%s %s|%s|joint/toe a frame:%s"), *Style, Move, *Short.ToString(), *Heights);
			return WriteClip(Name(Move), Skeleton, Frames, StepRate);
		}

		USkeleton* Skeleton;
		const FReferenceSkeleton& Bones;
		FString Style;
		FPose Hold;
		ECarry Carry;
	};
}

TArray<IronveilStanceAnimations::FMoveClip> IronveilStanceAnimations::BuildFighting(USkeleton* Skeleton)
{
	using namespace IronveilStanceAnimationsDetail;

	// Where the feet come down, for each of the run's own cycles up to the run itself.
	const TArray<FVector2f> Cycles = IronveilRunAnimations::Cycles();
	constexpr float Contact = IronveilRunAnimations::RunContact;
	const FFootwork Paces[] = {
		{ Cycles[0].X, Cycles[0].Y, Contact, 16.f, 20.f, 12.f, 5.f, 1.2f, 8.f, 34.f, 7.5f, 7.f, 0.35f },
		{ Cycles[1].X, Cycles[1].Y, Contact, 25.f, 33.f, 20.f, 6.5f, 2.f, 10.f, 42.f, 7.5f, 6.f, 0.55f },
		{ Cycles[2].X, Cycles[2].Y, Contact, 33.f, 43.f, 30.f, 7.5f, 2.8f, 12.f, 48.f, 7.f, 5.f, 0.8f },
	};
	TArray<FMoveClip> Clips;
	bool bOk = true;
	for (const FFootwork& Work : Paces)
	{
		bOk &= BuildWays(Clips, Skeleton, FString::Printf(TEXT("A_Fight_%.0f"), Work.Speed), Work);
	}
	return bOk ? Clips : TArray<FMoveClip>();
}

TArray<IronveilStanceAnimations::FMoveClip> IronveilStanceAnimations::BuildCrouching(USkeleton* Skeleton)
{
	using namespace IronveilStanceAnimationsDetail;

	const FReferenceSkeleton& Bones = Skeleton->GetReferenceSkeleton();
	const FPose Rest(Bones);
	FShortfall Short;
	TArray<FKeyPose> Still;
	constexpr int32 Steps = 16;
	constexpr float BreathSeconds = 3.2f;
	for (int32 Step = 0; Step <= Steps; ++Step)
	{
		const float Share = static_cast<float>(Step) / Steps;
		FPose Pose = LowPose(Bones, Rest, ECarry::Free, Kneeling(FMath::Sin(2.f * UE_PI * Share)), Short);
		RestJoints(Pose);
		Short.NoteGround(Pose);
		Still.Add({ Share * BreathSeconds, Pose.GetLocal() });
	}
	UE_LOG(LogIronveilContent, Display, TEXT("Steps|A_Crouch_Still|%s"), *Short.ToString());
	TArray<FMoveClip> Clips;
	Clips.Add({ WriteClip(TEXT("A_Crouch_Still"), Skeleton, Still, FramesPerSecond, EBetweenKeys::Through), 0.f, 0.f });

	const float Speed = GetDefault<UIronveilMovementTuning>()->CrouchSpeed;
	const float Drop = static_cast<float>(Rest.Position(TEXT("pelvis")).Z) - CrouchedHips;
	const FFootwork Creep{ Speed, UIronveilAnimInstance::CrouchCycleSeconds, 0.45f, 50.f, 40.f, 9.f, Drop, 1.f, 24.f, 46.f, 10.f, 46.f, 0.4f };
	const bool bOk = BuildWays(Clips, Skeleton, TEXT("A_Crouch"), Creep);
	return bOk && Clips[0].Clip ? Clips : TArray<FMoveClip>();
}

IronveilStanceAnimations::FClips IronveilStanceAnimations::Build(USkeleton* Skeleton, const FString& StyleName, const UAnimSequence& Hold, IronveilRunAnimations::ECarry Carry)
{
	const IronveilStanceAnimationsDetail::FBody Body(Skeleton, StyleName, Hold, Carry);
	FClips Clips;
	Clips.ProneIdle = Body.ProneIdle();
	Clips.ProneCrawl = Body.ProneCrawl();
	Clips.LieDown = Body.LieDown();
	Clips.GetUp = Body.GetUp();
	Clips.Vault = Body.Vault();
	return Clips;
}

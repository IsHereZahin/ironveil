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
		/** The hips behind the middle, so that a trunk leaning far over them keeps the head where an upright one has it. */
		float Behind = 0.f;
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
		Pose.Shift(TEXT("pelvis"), Weight + FVector(0.f, -Work.Behind, -Work.Drop - Work.Bob * Wave(2.f * (Bearing + LowestEarly))));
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
		BendToes(Pose, Rest);
		Short.NoteGround(Pose);
		return Pose;
	}

	/** Every way at Work's speed. */
	bool BuildWays(TArray<FMoveClip>& Clips, USkeleton* Skeleton, const FString& Name, const FFootwork& Work)
	{
		const FReferenceSkeleton Bones = GetOwnBones(*Skeleton);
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

	void PlantFoot(FPose& Pose, const FPose& Rest, bool bLeft, const FPlant& Plant, FShortfall& Short)
	{
		const FSole Sole(Rest, bLeft, 8.f);
		ReachLeg(Pose, bLeft, Sole.AnkleOver(Side(Plant.Ball, bLeft), Plant.Heel), Side(Plant.Knee, bLeft), Short);
		Pose.Orient(Sided(TEXT("foot"), bLeft), Sole.Rotation(Plant.Heel));
	}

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
		/** From between the shoulders. A long one goes farther across while both hands hold it. */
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
			const FCarried Long = Shape.bLeftHandFree ? Shape.Weapon : Across(Shape.Weapon);
			CarryWeapon(Pose, Hold, bLong, bLong ? Long : FCarried{ Shape.Weapon.ToLeft * 0.3f, Shape.Weapon.Up - 12.f, Shape.Weapon.Grip + FVector(4.f, 10.5f, 3.f) }, Short);
		}
		if (Shape.bLeftHandFree)
		{
			PlaceArm(Pose, true, Shape.LeftHand, Shape.LeftElbow, Short);
			LayPalm(Pose, Rest, true, 12.f);
		}
		PlantFoot(Pose, Rest, true, Shape.Left, Short);
		PlantFoot(Pose, Rest, false, Shape.Right, Short);
		return Pose;
	}

	/** The crouched hips' height over the ground, still and moving: the head stays level when a player stops. */
	constexpr float CrouchedHips = 58.5f;

	/** Half down, breathing: the front shin upright, the right knee a hand's breadth over the ground, ready to go on. */
	FLow Kneeling(float Breath)
	{
		FLow Shape;
		Shape.Hips = FVector(1.f, -14.f, CrouchedHips - 0.3f * Breath);
		Shape.Trunk = 14.f;
		Shape.Back = 28.f - 0.8f * Breath;
		Shape.Left = { FVector(13.f, 37.f, 0.f), 0.f, FVector(22.f, 120.f, 60.f) };
		Shape.Right = { FVector(12.f, -34.f, 0.f), 70.f, FVector(16.f, 60.f, -90.f) };
		return Shape;
	}

	// Lying down, in component space (the floor at Z = 0). The hips lie a little ahead of the capsule's middle so the body, from
	// the head to the feet, is centred on it.
	constexpr float PronePelvisForward = 8.f;
	constexpr float PronePelvisHeight = 13.6f;
	/** The feet lie turned out on their inner edges. */
	constexpr float ProneAnkleHeight = 5.2f;
	constexpr float ProneBreathSeconds = 2.4f;

	/** How a body lies behind the weapon it holds up. Lengths in cm, angles in degrees. */
	struct FLying
	{
		/** The hips' way to the left of the weapon's line, and the chest's turn on them: the left shoulder goes ahead, as far as its hand has to reach. */
		float Aside = 0.f;
		float ChestTurn = 0.f;
		float LeftShoulder = 0.f;
		/** The hands, from where they are standing. */
		FVector Hands = FVector::ZeroVector;
		/** Which way the elbows go from the shoulders, each to its own side. */
		FVector LeftElbow = FVector::ZeroVector;
		FVector RightElbow = FVector::ZeroVector;
	};

	FLying LyingWith(bool bLong)
	{
		// A long one so far round, as standing, and the hands so much nearer: with less of either the left arm is too
		// stretched for its elbow to lie on the ground. A pistol nearer than standing: stretched out the arms would not come down to it.
		return bLong
			? FLying{ 9.f, 33.f, 22.f, FVector(0.f, -3.f, 0.f), FVector(4.f, 14.f, -60.f), FVector(34.f, 8.f, -45.f) }
			: FLying{ 5.f, 17.f, 14.f, FVector(0.f, -14.f, 0.f), FVector(14.f, 10.f, -55.f), FVector(20.f, 8.f, -50.f) };
	}

	/** What the trunk does in a crawl, to each side in turn (cm, degrees), and how far each part of the back is bent up. */
	struct FTrunkWork
	{
		float HipsTurn;
		float HipsRoll;
		float HipsSway;
		float ChestTurn;
		float ChestRoll;
		float ShoulderReach;
		float Back[3];
	};
	/** Under a weapon that stays on its target: the chest no higher than the elbows carry it. */
	constexpr FTrunkWork UnderWeapon{ 7.f, 7.f, 8.f, 9.f, 7.f, 24.f, { 5.f, 10.f, 12.f } };
	/** On the forearms: the chest rolls over the one that bears him, so that the other shoulder is free to go ahead. */
	constexpr FTrunkWork OnForearms{ 7.f, 8.f, 3.f, 9.f, 14.f, 20.f, { 7.f, 13.f, 15.f } };

	/** One leg crawling: its knee drawn up beside the hip (0 straight back to 1), and how far the foot is off its own place, to the body's left. */
	struct FCrawlLeg
	{
		float Draw = 0.f;
		float ToLeft = 0.f;
		/** 0: the shin keeps its way, and the foot goes in and out with the knee; 1: the foot is where ToLeft says. */
		float Aside = 0.f;
	};

	/** One forearm crawling: how far over the ground its elbow is from the middle of its reach, and off it (0 lying there to 1). */
	struct FCrawlArm
	{
		FVector Elbow = FVector::ZeroVector;
		float Lift = 0.f;
	};

	/** Where a crawl is. Swing: at 1 the left knee is up and the right elbow ahead, at -1 the other way round; 0 lies still. */
	struct FCrawl
	{
		float Swing = 0.f;
		FCrawlLeg Left;
		FCrawlLeg Right;
		FCrawlArm LeftArm;
		FCrawlArm RightArm;
		/** 0 along the body to 1 straight aside. */
		float Aside = 0.f;
	};

	/** The share of the cycle each knee lies on the ground and pushes. */
	constexpr float CrawlPush = 0.44f;

	/** How far the body goes over a knee that pushes: at the crawling speed it stays where it is on the ground. */
	float CrawlReach() { return GetDefault<UIronveilMovementTuning>()->ProneSpeed * UIronveilAnimInstance::CrawlCycleSeconds * CrawlPush; }

	/**
	 * A forearm at Phase of its own cycle, 0 as it is put down, going Way: it lies where it is while the body goes on over
	 * it, and then reaches for its next place, farther along the body than aside of it.
	 */
	FCrawlArm ReachOver(const FVector& Way, float Phase)
	{
		constexpr float ReachAhead = 37.f;
		constexpr float ReachAside = 22.f;
		const float Pace = GetDefault<UIronveilMovementTuning>()->ProneSpeed * UIronveilAnimInstance::CrawlCycleSeconds;
		const float Reach = 1.f / FMath::Sqrt(FMath::Square(static_cast<float>(Way.Y) / ReachAhead) + FMath::Square(static_cast<float>(Way.X) / ReachAside));
		const float Lies = Reach / Pace;
		const float Share = FMath::Frac(Phase);
		if (Share < Lies)
		{
			return { Way * (Reach * (0.5f - Share / Lies)), 0.f };
		}
		// It leaves and comes down going back with the ground, a part as fast.
		const float Over = (Share - Lies) / (1.f - Lies);
		const float GroundWay = -Pace * (1.f - Lies);
		return { Way * FMath::CubicInterp(-Reach * 0.5f, GroundWay * 0.5f, Reach * 0.5f, GroundWay * 0.3f, Over), FMath::Sin(UE_PI * Over) };
	}

	/** At Phase of the crawl (0 as the left knee takes its place on the ground, 0.5 as the right does) going Direction, to the right of ahead (degrees). */
	FCrawl CrawlAt(float Direction, float Phase)
	{
		float Right = 0.f;
		float Ahead = 1.f;
		FMath::SinCos(&Right, &Ahead, FMath::DegreesToRadians(Direction));
		// From where the knee is put down to where it leaves the ground, evenly; a moment stretched out, or both knees would be
		// out beside him; and back up over the ground.
		constexpr float DrawnUpFrom = CrawlPush + 0.14f;
		auto Placed = [](float LegPhase)
		{
			const float Share = FMath::Frac(LegPhase);
			return Share < CrawlPush ? 1.f - Share / CrawlPush : FMath::SmoothStep(DrawnUpFrom, 1.f, Share);
		};
		// Backing away is the crawl ahead run backwards, from the end of a push.
		auto Along = [Ahead](float LegPhase) { return Ahead >= 0.f ? LegPhase : CrawlPush - LegPhase + 1.f; };
		// A leg that steps aside is a little bent, to reach as far.
		constexpr float BentAside = 0.17f;
		auto LegAt = [&](float LegPhase)
		{
			const float Aside = FMath::Abs(Right);
			return FCrawlLeg{ FMath::Abs(Ahead) * Placed(Along(LegPhase)) + BentAside * Aside, -Right * CrawlReach() * (Placed(LegPhase) - 0.5f), FMath::Min(Aside * 1.5f, 1.f) };
		};
		// Aside the legs step out and in; the trunk works less.
		constexpr float SwingAside = 0.35f;
		// Each forearm goes down with the knee of the other side.
		const FVector Way(-Right, Ahead, 0.0);
		return { Wave(Along(Phase)) * FMath::Max(FMath::Abs(Ahead), SwingAside), LegAt(Phase), LegAt(Phase + 0.5f), ReachOver(Way, Phase + 0.5f), ReachOver(Way, Phase), FMath::Abs(Right) };
	}

	/**
	 * Face down along the ground as Crawl has it: the trunk working as Work says and the legs, the chest Breath (0 to 1) of
	 * a breath up. The arms are up past the chest, still to be put somewhere, and so is the head.
	 */
	FPose LieAlong(const FReferenceSkeleton& Bones, const FPose& Base, const FLying& Lying, const FTrunkWork& Work, const FCrawl& Crawl, float Breath)
	{
		// From the rest pose (straight, square), not Base, whose stance twists the hips and chest; only the grips come
		// from Base.
		FPose Pose(Bones);
		Pose.CopyBelow(TEXT("hand_l"), Base);
		Pose.CopyBelow(TEXT("hand_r"), Base);

		// Face down along the ground.
		Pose.Turn(TEXT("pelvis"), FQuat::FindBetweenNormals(FVector::UpVector, FVector(0.f, 1.f, 0.f)));
		Pose.Shift(TEXT("pelvis"), FVector(Lying.Aside, PronePelvisForward, PronePelvisHeight) - Pose.Position(TEXT("pelvis")));
		const FVector HipsAtRest[] = { Pose.Position(TEXT("thigh_r")), Pose.Position(TEXT("thigh_l")) };

		// Crawling, the hip over the knee that is up goes ahead with it, up off the ground and away from it, and the chest
		// turns and rolls the other way: its far shoulder is up and ahead with the elbow that reaches.
		Pose.Turn(TEXT("pelvis"), Twist(Work.HipsTurn * Crawl.Swing) * Roll(Work.HipsRoll * Crawl.Swing));
		Pose.Shift(TEXT("pelvis"), FVector(-Work.HipsSway * Crawl.Swing, 0.f, 0.f));

		// The chest up on the elbows, the head up to look ahead.
		const TPair<const TCHAR*, float> Back[] = { { TEXT("spine_02"), Work.Back[0] }, { TEXT("spine_03"), Work.Back[1] }, { TEXT("spine_05"), Work.Back[2] + 1.5f * Breath } };
		for (const TPair<const TCHAR*, float>& Bone : Back)
		{
			Pose.Turn(Bone.Key, Twist((Lying.ChestTurn - (Work.ChestTurn + Work.HipsTurn) * Crawl.Swing) / 3.f) * Roll(-(Work.ChestRoll + Work.HipsRoll) * Crawl.Swing / 3.f) * Lift(Bone.Value));
		}
		Pose.Turn(TEXT("clavicle_l"), Twist(Lying.LeftShoulder - Work.ShoulderReach * Crawl.Swing));
		Pose.Turn(TEXT("clavicle_r"), Twist(-Work.ShoulderReach * Crawl.Swing));
		Pose.Turn(TEXT("neck_01"), Twist(-Lying.ChestTurn * 0.6f + Work.ChestTurn * 0.6f * Crawl.Swing) * Lift(14.f));

		// The legs: straight back and a little apart, or (crawling) one knee drawn up and out to the side. On the ground the
		// whole shin stays where it lies while the body goes on past it. The feet point out, flat along the ground.
		auto PlaceLeg = [&](bool bLeft, const FCrawlLeg& Leg)
		{
			constexpr double KneeBehind = 42.5;
			constexpr double KneeHeight = 9.5;
			constexpr double KneeLeastOut = 4.0;
			constexpr double AnkleOut = 16.0;
			constexpr float KneecapOut = 85.f;
			const FName Thigh = Sided(TEXT("thigh"), bLeft);
			const FName Calf = Sided(TEXT("calf"), bLeft);
			const FName Foot = Sided(TEXT("foot"), bLeft);
			// The kneecap faces the ground behind him, and to the side as the leg comes up: it bends along the ground there.
			Pose.Turn(Thigh, Roll((bLeft ? KneecapOut : -KneecapOut) * FMath::Min(Leg.Draw * 1.6f, 1.f)));
			const FVector Hip = Pose.Position(Thigh);
			const double Shin = FVector::Distance(Pose.Position(Calf), Pose.Position(Foot));
			FVector Knee(0.0, HipsAtRest[bLeft].Y - KneeBehind + CrawlReach() * Leg.Draw, KneeHeight);
			const double Out = FMath::Square(FVector::Distance(Hip, Pose.Position(Calf))) - FMath::Square(Knee.Y - Hip.Y) - FMath::Square(Knee.Z - Hip.Z);
			Knee.X = Hip.X + Side(FVector(FMath::Sqrt(FMath::Max(Out, FMath::Square(KneeLeastOut))), 0.0, 0.0), bLeft).X;
			FVector Ankle = Knee + Side(FVector(0.1, -0.985, 0.0), bLeft) * Shin;
			Ankle.X = FMath::Lerp(Ankle.X, HipsAtRest[bLeft].X + Side(FVector(AnkleOut, 0.0, 0.0), bLeft).X + Leg.ToLeft, static_cast<double>(Leg.Aside));
			Ankle.Z = ProneAnkleHeight;
			Pose.Reach(Thigh, Calf, Foot, Ankle, Knee + Side(FVector(Leg.Aside * KneeLeastOut, 0.0, 0.0), bLeft));
			const FVector Toes = (Pose.Position(Sided(TEXT("ball"), bLeft)) - Pose.Position(Foot)).GetSafeNormal();
			const FVector Wanted = Side(FVector(0.97f, -0.25f, 0.1f), bLeft).GetSafeNormal();
			Pose.Turn(Foot, FQuat::FindBetweenNormals(Toes, Wanted));
		};
		PlaceLeg(true, Crawl.Left);
		PlaceLeg(false, Crawl.Right);

		// The arms come up past the chest before they reach: from hanging at the sides, which now is back along the body, a
		// small change of place would turn them over.
		constexpr float ArmsUp = 125.f;
		Pose.Turn(TEXT("upperarm_l"), Lift(ArmsUp));
		Pose.Turn(TEXT("upperarm_r"), Lift(ArmsUp));
		return Pose;
	}

	/** Behind the weapon, held up to the eye: still, or crawling with it on its target. */
	FPose ShoulderedPose(const FReferenceSkeleton& Bones, const FPose& Base, bool bLong, const FCrawl& Crawl, float Breath)
	{
		const FLying Lying = LyingWith(bLong);
		FPose Pose = LieAlong(Bones, Base, Lying, UnderWeapon, Crawl, Breath);
		// The eye behind the sights as standing.
		Pose.Orient(TEXT("head"), Base.Transform(TEXT("head")).GetRotation());
		// The weapon held as Base holds it, at the same place before the eyes, so it stays level and on the sights;
		// the elbows rest on the ground out to the sides, and go forward in turn as the body crawls.
		const FTransform BaseRight = Base.Transform(TEXT("hand_r"));
		const FTransform LeftInRight = Base.Transform(TEXT("hand_l")).GetRelativeTransform(BaseRight);
		const FVector HandFromHead = BaseRight.GetLocation() - Base.Position(TEXT("head"));
		const FVector Sway(0.f, -5.f * Crawl.Swing - 3.f * FMath::Abs(Crawl.Swing), 0.f);
		const FVector ElbowGoes(0.f, 24.f * Crawl.Swing, 0.f);
		const FVector LeftShoulder = Pose.Position(TEXT("upperarm_l"));
		const FVector RightShoulder = Pose.Position(TEXT("upperarm_r"));
		const FTransform Right(BaseRight.GetRotation(), Pose.Position(TEXT("head")) + HandFromHead + Lying.Hands + Sway);
		const FTransform Left = LeftInRight * Right;
		Pose.Reach(TEXT("upperarm_r"), TEXT("lowerarm_r"), TEXT("hand_r"), Right.GetLocation(), RightShoulder + Side(Lying.RightElbow, false) + ElbowGoes);
		Pose.Orient(TEXT("hand_r"), Right.GetRotation());
		Pose.Reach(TEXT("upperarm_l"), TEXT("lowerarm_l"), TEXT("hand_l"), Left.GetLocation(), LeftShoulder + Side(Lying.LeftElbow, true) - ElbowGoes);
		Pose.Orient(TEXT("hand_l"), Left.GetRotation());
		RestJoints(Pose);
		return Pose;
	}

	/**
	 * On the forearms, still or crawling: they reach in turn, turned in a little, and lie on the ground until the body has
	 * gone over them. A weapon lies across in the right hand, off the shoulder and low along that forearm, and goes with
	 * it; two arms that reach by turns cannot both hold it, so the left one works free, a loose fist on its side.
	 */
	FPose ForearmsPose(const FReferenceSkeleton& Bones, const FPose& Base, ECarry Carry, const FCrawl& Crawl, float Breath)
	{
		constexpr float TurnedIn = 35.f;
		constexpr float ElbowHeight = 5.f;
		constexpr float LiftedBy = 5.f;
		/** Over the elbow's: a fist's own thickness on the ground, and a hand under a weapon. */
		constexpr float FistOver = 1.5f;
		constexpr float GripOver = 7.5f;
		constexpr float FistTurnedIn = 27.f;
		constexpr float LooseFist = 0.6f;
		// Ahead along the ground and so far in to the middle, for an arm of either side (Side).
		auto TurnedInBy = [](float Degrees)
		{
			float In = 0.f;
			float Ahead = 1.f;
			FMath::SinCos(&In, &Ahead, FMath::DegreesToRadians(Degrees));
			return FVector(-In, Ahead, 0.f);
		};

		const FPose Rest(Bones);
		FPose Pose = LieAlong(Bones, Base, FLying(), OnForearms, Crawl, Breath);
		Pose.Orient(TEXT("head"), Twist(-2.f * Crawl.Swing) * Roll(3.f * Crawl.Swing) * Lift(-2.f) * Rest.Transform(TEXT("head")).GetRotation());
		for (const bool bLeft : { true, false })
		{
			const FName Upper = Sided(TEXT("upperarm"), bLeft);
			const FName Lower = Sided(TEXT("lowerarm"), bLeft);
			const FName Hand = Sided(TEXT("hand"), bLeft);
			const FCrawlArm& Arm = bLeft ? Crawl.LeftArm : Crawl.RightArm;
			const bool bGrips = !bLeft && Carry != ECarry::Free;
			// The shoulder goes as far with the elbow as it must for that to be exactly there.
			const FVector Middle(32.5f - 4.f * Crawl.Aside + 2.f * Arm.Lift, 56.8f + 5.f * Crawl.Aside, ElbowHeight + LiftedBy * Arm.Lift);
			Pose.Reach(Sided(TEXT("clavicle"), bLeft), Upper, Lower, Side(Middle, bLeft) + Arm.Elbow, Pose.Position(Upper));
			const FVector Elbow = Pose.Position(Lower);
			const double Forearm = FVector::Distance(Elbow, Pose.Position(Hand));
			const double Over = bGrips ? GripOver : FistOver;
			const FVector Wrist = TurnedInBy(TurnedIn) * FMath::Sqrt(FMath::Square(Forearm) - FMath::Square(Over)) + FVector(0.0, 0.0, Over + 2.0 * Arm.Lift);
			Pose.Reach(Upper, Lower, Hand, Elbow + Side(Wrist, bLeft), Elbow);
			if (bGrips)
			{
				const bool bLong = Carry == ECarry::Long;
				const float ToLeft = bLong ? 48.f : 30.f;
				const float Up = (bLong ? -3.f : 4.f) + 8.f * Arm.Lift;
				Pose.Orient(Hand, Twist(-ToLeft) * Lift(Up) * Roll(10.f * Crawl.Swing) * WeaponAtRest(bLong) * Base.Transform(Hand).GetRotation());
				continue;
			}
			Pose.CopyBelow(Hand, Rest);
			LoosenHand(Pose, bLeft);
			// Half on its side, the thumb up: flat on its palm the forearm would be wrung round.
			const FVector Fingers = TurnedInBy(FistTurnedIn);
			PointHand(Pose, bLeft, Side(Fingers, bLeft), Side(FVector(-Fingers.Y, Fingers.X, 1.0), bLeft));
			CloseHand(Pose, bLeft, LooseFist);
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
			, Bones(GetOwnBones(*InSkeleton))
			, Style(InStyle)
			, Hold(Bones)
			, Carry(InCarry)
		{
			Hold.TakeFrom(HoldClip, 0.0);
		}

		/** Still, breathing: behind the weapon, or on the forearms. Move: Prone or Crawl. */
		UAnimSequence* Lying(const TCHAR* Move, bool bOnForearms) const
		{
			const FPose Still = Prone(bOnForearms, FCrawl(), 0.f);
			// Where the body lies, for fitting the prone hitboxes (AIronveilCharacter).
			for (const TCHAR* Bone : { TEXT("pelvis"), TEXT("spine_05"), TEXT("head"), TEXT("hand_r"), TEXT("foot_l") })
			{
				UE_LOG(LogIronveilContent, Display, TEXT("  %s %s: %s at %s"), *Style, Move, Bone, *Still.Position(Bone).ToCompactString());
			}
			return WriteClip(Name(Move) + TEXT("_Idle"), Skeleton, {
				{ 0.f, Still.GetLocal() }, { ProneBreathSeconds * 0.5f, Prone(bOnForearms, FCrawl(), 1.f).GetLocal() }, { ProneBreathSeconds, Still.GetLocal() } });
		}

		/** Every way at the crawling speed. */
		TArray<FMoveClip> Crawling(const TCHAR* Move, bool bOnForearms) const
		{
			const int32 Frames = FMath::RoundToInt32(UIronveilAnimInstance::CrawlCycleSeconds * StepRate);
			TArray<FMoveClip> Ways;
			for (const FHeading& Heading : Headings)
			{
				TArray<FKeyPose> Keys;
				FShortfall Short;
				for (int32 Frame = 0; Frame <= Frames; ++Frame)
				{
					const FPose Pose = Prone(bOnForearms, CrawlAt(Heading.Direction, static_cast<float>(Frame % Frames) / Frames), 0.f);
					Short.NoteGround(Pose);
					Keys.Add({ static_cast<float>(Frame) / StepRate, Pose.GetLocal() });
				}
				UE_LOG(LogIronveilContent, Display, TEXT("Low|%s %s %s|%s"), *Style, Move, Heading.Name, *Short.ToString());
				Ways.Add({ WriteClip(Name(Move) + TEXT("_") + Heading.Name, Skeleton, Keys, StepRate), Heading.Direction, GetDefault<UIronveilMovementTuning>()->ProneSpeed });
			}
			return Ways;
		}

		/** The knees bend and the left hand goes out, the right knee comes down, the hand takes the weight on all fours, and the chest follows. */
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
			Dropping.Hips = FVector(0.f, -5.f, 58.f);
			Dropping.Trunk = 28.f;
			Dropping.Back = 22.f;
			Dropping.Left = { FVector(11.f, 22.f, 0.f), 6.f, FVector(24.f, 120.f, 10.f) };
			Dropping.Right = { FVector(12.f, -40.f, 0.f), 56.f, FVector(10.f, 100.f, -40.f) };
			Dropping.Weapon = { 49.f, -26.f, FVector(-18.f, 23.5f, -24.5f), FVector(-32.f, -38.f, -25.f) };
			Dropping.bLeftHandFree = true;
			Dropping.LeftHand = FVector(18.f, 46.f, 38.f);
			FLow Knelt = Dropping;
			Knelt.Hips = FVector(-1.f, -3.f, 43.f);
			Knelt.Trunk = 50.f;
			Knelt.Left = { FVector(15.f, -22.f, 4.f), 66.f, FVector(40.f, 110.f, -30.f) };
			Knelt.Right = { FVector(14.f, -66.f, 2.f), 84.f, FVector(12.f, 40.f, -90.f) };
			Knelt.Weapon = { 13.f, 1.f, FVector(-19.f, 27.f, -17.f) };
			Knelt.LeftHand = FVector(20.f, 50.f, 8.f);
			// Both knees on the ground, the shins flat behind them: from here on the legs only slide back.
			FLow AllFours = Knelt;
			AllFours.Hips = FVector(0.f, 0.f, 33.f);
			AllFours.Trunk = 66.f;
			AllFours.Back = 10.f;
			AllFours.Left = { FVector(17.f, -72.f, 4.f), 104.f, FVector(24.f, 10.f, -90.f) };
			AllFours.Right = { FVector(17.f, -84.f, 2.f), 116.f, FVector(14.f, 0.f, -90.f) };
			AllFours.Weapon = { 8.f, 4.f, FVector(-18.f, 28.f, -13.f) };
			AllFours.LeftHand = FVector(20.f, 52.f, 7.f);
			FLow Lowered = AllFours;
			Lowered.Hips = FVector(0.f, 4.f, 21.f);
			Lowered.Trunk = 76.f;
			Lowered.Back = -2.f;
			Lowered.Left = { FVector(22.f, -86.f, 2.f), 128.f, FVector(40.f, -20.f, -60.f) };
			Lowered.Right = { FVector(20.f, -88.f, 2.f), 130.f, FVector(20.f, -20.f, -90.f) };
			Lowered.Weapon = { 3.f, 3.f, FVector(-16.f, 32.f, -9.f) };
			Lowered.LeftHand = FVector(21.f, 54.f, 7.f);
			return Write(TEXT("LieDown"), { { 0.f, Bent }, { 0.07f, Dropping }, { 0.14f, Knelt }, { 0.21f, AllFours }, { 0.27f, Lowered } }, {}, UIronveilAnimInstance::LieDownSeconds, Prone().GetLocal());
		}

		/** The chest pushed up off the left hand on to both knees, the left foot brought under, and up off the right knee: crouched on the way (UIronveilAnimInstance::GetUpKneeling). */
		UAnimSequence* GetUp() const
		{
			FLow Pushed;
			Pushed.Hips = FVector(0.f, 1.f, 31.f);
			Pushed.Trunk = 64.f;
			Pushed.Back = 4.f;
			Pushed.Left = { FVector(18.f, -74.f, 4.f), 104.f, FVector(26.f, 10.f, -90.f) };
			Pushed.Right = { FVector(17.f, -84.f, 2.f), 116.f, FVector(14.f, 0.f, -90.f) };
			Pushed.Weapon = { 8.f, 3.f, FVector(-18.5f, 29.f, -13.5f) };
			Pushed.bLeftHandFree = true;
			Pushed.LeftHand = FVector(20.f, 54.f, 7.f);
			FLow Knelt = Pushed;
			Knelt.Hips = FVector(0.f, -4.f, 50.f);
			Knelt.Trunk = 36.f;
			Knelt.Back = 18.f;
			Knelt.Left = { FVector(12.f, 18.f, 0.f), 8.f, FVector(26.f, 120.f, 30.f) };
			Knelt.Right = { FVector(13.f, -52.f, 0.f), 78.f, FVector(10.f, 70.f, -90.f) };
			Knelt.Weapon = { 21.5f, -7.f, FVector(-18.f, 25.f, -25.f), FVector(-41.f, -33.f, -15.f) };
			Knelt.LeftHand = FVector(18.f, 46.f, 24.f);
			FLow Rising = Knelt;
			Rising.Hips = FVector(0.f, -4.f, 71.f);
			Rising.Trunk = 20.f;
			Rising.Back = 16.f;
			Rising.Left = { FVector(11.f, 17.f, 0.f), 0.f };
			Rising.Right = { FVector(11.f, -26.f, 0.f), 40.f };
			Rising.Weapon = { 50.f, -27.f, FVector(-8.f, 14.f, -29.f) };
			Rising.bLeftHandFree = false;
			// Where the player then stands at ease (IronveilRunAnimations).
			FLow Up = Rising;
			Up.Hips = FVector(1.f, 0.f, 91.f);
			Up.Trunk = 5.f;
			Up.Back = 5.f;
			Up.Left = { FVector(12.f, 21.5f, 0.f), 0.f };
			Up.Right = { FVector(12.f, 6.5f, 0.f), 2.f };
			Up.Weapon = { 50.f, -34.f, FVector(-12.5f, 13.f, -29.f) };
			return Write(TEXT("GetUp"), { { 0.07f, Pushed }, { UIronveilAnimInstance::GetUpKneeling, Knelt }, { 0.23f, Rising }, { UIronveilAnimInstance::GetUpSeconds, Up } }, Prone().GetLocal(), 0.f, {});
		}

		/**
		 * One second for the whole way (UIronveilAnimInstance::VaultTime): off the left foot, the hips straight up beside the
		 * wall while the left hand goes to its top, over it leaning on that arm with both legs together out to the right, and
		 * the legs under the body again on the way down, onto the right foot and into the run. The ground here is the tucked
		 * body's own underside, which passes a little over the wall's top and drops behind it: the hips come down through it
		 * just as fast as it rises, so that they climb evenly, and stand up over it only as it drops. The hand is put exactly
		 * on the wall by the body's graph. After that second he reaches for a ground that is lower still (FallingOn).
		 */
		UAnimSequence* Vault() const
		{
			FLow Off;
			Off.Hips = FVector(0.f, 0.f, 0.f);
			Off.Trunk = 16.f;
			Off.Back = 16.f;
			Off.Left = { FVector(7.f, -4.f, 0.f), 20.f };
			Off.Right = { FVector(8.f, 8.f, 26.f), 50.f };
			Off.Weapon = { 70.f, -4.f, FVector(-12.f, 26.f, -15.f), FVector(-26.f, -42.f, -25.f) };
			Off.bLeftHandFree = true;
			Off.LeftHand = FVector(22.f, 44.f, 104.f);
			FLow Springing = Off;
			Springing.Hips = FVector(-2.f, -4.f, 0.f);
			Springing.Trunk = 22.f;
			Springing.Tilt = -10.f;
			Springing.Left = { FVector(4.f, -42.f, -24.f), 60.f };
			Springing.Right = { FVector(24.f, 10.f, 14.f), 40.f, FVector(80.f, 80.f, 10.f) };
			Springing.Weapon = { 48.f, 9.f, FVector(-12.f, 29.f, -12.f), FVector(-22.f, -45.f, -24.f) };
			Springing.LeftHand = FVector(24.f, 48.f, 66.f);
			FLow Swinging = Springing;
			Swinging.Hips = FVector(-7.f, -6.f, 0.f);
			Swinging.Trunk = 24.f;
			Swinging.Tilt = -26.f;
			Swinging.Back = 14.f;
			Swinging.BackTilt = -4.f;
			Swinging.Left = { FVector(-24.f, 6.f, 0.f), 50.f, FVector(-60.f, 90.f, 30.f) };
			Swinging.Right = { FVector(44.f, 16.f, 10.f), 30.f, FVector(90.f, 80.f, 40.f) };
			Swinging.Weapon = { 27.f, 31.f, FVector(-12.5f, 36.5f, -1.5f), FVector(-38.f, -40.f, -22.f) };
			Swinging.LeftHand = FVector(25.f, 43.f, 29.f);
			Swinging.LeftElbow = FVector(40.f, -40.f, 0.f);
			FLow Crossing = Swinging;
			Crossing.Hips = FVector(-10.f, 0.f, 0.f);
			Crossing.Trunk = 20.f;
			Crossing.Tilt = -34.f;
			Crossing.Back = 10.f;
			Crossing.BackTilt = -8.f;
			Crossing.Left = { FVector(-36.f, 44.f, 10.f), 30.f, FVector(-40.f, 90.f, 60.f) };
			Crossing.Right = { FVector(52.f, 48.f, 16.f), 30.f, FVector(60.f, 90.f, 60.f) };
			Crossing.Weapon = { 11.f, 24.f, FVector(-11.f, 39.f, -2.f), FVector(-29.f, -41.f, -25.f) };
			Crossing.LeftHand = FVector(25.f, 4.f, -5.f);
			FLow Over = Crossing;
			Over.Hips = FVector(-10.f, 0.f, 0.f);
			Over.Trunk = 10.f;
			Over.Tilt = -32.f;
			Over.Back = 8.f;
			Over.Left = { FVector(-24.f, 50.f, -12.f), 30.f, FVector(-30.f, 100.f, 50.f) };
			Over.Right = { FVector(38.f, 62.f, -6.f), 16.f, FVector(46.f, 100.f, 50.f) };
			Over.Weapon = { 1.f, 24.f, FVector(-7.f, 42.f, -2.f), FVector(-20.f, -47.f, -25.f) };
			Over.LeftHand = FVector(25.f, -19.f, -5.f);
			FLow Leaving = Over;
			Leaving.Hips = FVector(-6.f, 0.f, 0.f);
			Leaving.Trunk = 14.f;
			Leaving.Tilt = -18.f;
			Leaving.Back = 12.f;
			Leaving.BackTilt = 0.f;
			Leaving.Left = { FVector(-4.f, 14.f, -36.f), 52.f, FVector(-10.f, 120.f, 20.f) };
			Leaving.Right = { FVector(14.f, 48.f, -48.f), 4.f, FVector(24.f, 120.f, 20.f) };
			Leaving.Weapon = { 9.f, 22.f, FVector(-16.f, 35.f, -8.f), FVector(-27.f, -42.f, -25.f) };
			Leaving.LeftHand = FVector(32.f, -26.f, 14.f);
			Leaving.LeftElbow = FVector(20.f, -60.f, 10.f);
			FLow Reaching = Leaving;
			Reaching.Hips = FVector(-3.f, 0.f, 0.f);
			Reaching.Trunk = 15.f;
			Reaching.Tilt = -12.f;
			Reaching.Back = 13.f;
			Reaching.Left = { FVector(0.f, 6.f, -26.f), 54.f, FVector(0.f, 120.f, 16.f) };
			Reaching.Right = { FVector(12.f, 48.f, -38.f), 0.f, FVector(18.f, 120.f, 16.f) };
			Reaching.Weapon = { 17.f, 12.f, FVector(-15.5f, 35.f, -13.5f), FVector(-37.f, -40.f, -22.f) };
			Reaching.LeftHand = FVector(31.f, -16.f, 30.f);
			const FLow Shapes[] = { Off, Springing, Swinging, Crossing, Over, Leaving, Reaching };
			TArray<FLowKey> Keys;
			for (const FLow& Shape : Shapes)
			{
				const UIronveilAnimInstance::FVaultHips& Hips = UIronveilAnimInstance::VaultHips[Keys.Num()];
				Keys.Add({ Hips.Time, Shape });
				Keys.Last().Shape.Hips.Z = Hips.Height;
			}
			return Write(TEXT("Vault"), Keys, {}, 1.f, Landing(), /*bOnGround*/ false, FallingOn());
		}

	private:
		/**
		 * Down from a wall, as the feet meet the ground: the run as its right foot comes down, but the left leg hangs bent
		 * under the body as it has on the way down. Folded up behind as the run has it there, the legs would run on the air.
		 */
		TArray<FTransform> Landing() const
		{
			FShortfall Short;
			FPose Pose(Bones);
			Pose.TakeFrom(IronveilRunAnimations::ComingDown(Bones, Hold, Carry));
			PlantFoot(Pose, FPose(Bones), true, { FVector(9.f, -22.f, 22.f), 62.f }, Short);
			return Pose.GetLocal();
		}

		/**
		 * From there on, for as long as the ground is not there: the front knee opens and the toes go down for it at once,
		 * then the legs tread slowly while the weapon sinks and floats up. The right foot stays the one ahead, which the run
		 * goes on from, and the feet turn round one after the other. Held as it lands, he stood in the air on nothing.
		 */
		TArray<FKeyPose> FallingOn() const
		{
			struct FReach
			{
				float Time;
				FPlant Left;
				FPlant Right;
				/** The back comes up out of the run's lean (degrees), and the hands are so far under where they landed (cm). */
				float Straighter;
				float HandsDown;
			};
			const FReach Reaches[] = {
				{ 0.1f, { FVector(9.f, -16.f, 16.f), 58.f }, { FVector(7.f, 27.f, -6.f), 20.f }, 5.f, 3.5f },
				{ 0.27f, { FVector(9.f, -4.f, 7.f), 46.f }, { FVector(7.f, 18.f, -9.f), 29.f }, 10.f, 0.5f },
				{ 0.45f, { FVector(9.f, 8.f, 0.f), 33.f }, { FVector(7.f, 6.f, -9.f), 37.f }, 13.f, -1.5f },
				{ 0.65f, { FVector(9.f, 15.f, -1.f), 27.f }, { FVector(7.f, 13.f, -9.f), 32.f }, 12.f, -4.f },
				{ 0.85f, { FVector(9.f, 3.f, 2.f), 38.f }, { FVector(7.f, 23.f, -8.f), 24.f }, 9.f, -5.5f },
				{ UIronveilAnimInstance::VaultReachSeconds, { FVector(9.f, -12.f, 10.f), 54.f }, { FVector(7.f, 28.f, -6.f), 20.f }, 6.f, -1.5f },
			};
			const FPose Rest(Bones);
			FShortfall Short;
			TArray<FKeyPose> Keys = { { 0.f, Landing() } };
			for (const FReach& Reach : Reaches)
			{
				FPose Pose(Bones);
				Pose.TakeFrom(Keys[0].Local);
				Pose.Turn(TEXT("spine_01"), Lift(Reach.Straighter));
				Pose.Turn(TEXT("neck_01"), Lift(-Reach.Straighter));
				for (const bool bLeft : { true, false })
				{
					const FName Lower = Sided(TEXT("lowerarm"), bLeft);
					const FName End = Sided(TEXT("hand"), bLeft);
					const FTransform Hand = Pose.Transform(End);
					Pose.Reach(Sided(TEXT("upperarm"), bLeft), Lower, End, Hand.GetLocation() - FVector(0.0, 0.0, Reach.HandsDown), Pose.Position(Lower));
					Pose.Orient(End, Hand.GetRotation());
				}
				PlantFoot(Pose, Rest, true, Reach.Left, Short);
				PlantFoot(Pose, Rest, false, Reach.Right, Short);
				Keys.Add({ Reach.Time, Pose.GetLocal() });
			}
			UE_LOG(LogIronveilContent, Display, TEXT("Low|%s falls on from a wall|%s"), *Style, *Short.ToString());
			return Keys;
		}

		struct FLowKey
		{
			float Time;
			FLow Shape;
		};

		FString Name(const TCHAR* Move) const { return FString::Printf(TEXT("A_%s_%s"), *Style, Move); }

		/** Free hands have nothing to hold up: they lie on the forearms always. */
		FPose Prone(bool bOnForearms, const FCrawl& Crawl, float Breath) const
		{
			return bOnForearms || Carry == ECarry::Free ? ForearmsPose(Bones, Hold, Carry, Crawl, Breath) : ShoulderedPose(Bones, Hold, Carry == ECarry::Long, Crawl, Breath);
		}

		/** Lying still, ready: where lying down ends and getting up begins. */
		FPose Prone() const { return Prone(false, FCrawl(), 0.f); }

		/**
		 * A pose of its own before them (at 0) or after them (at EndTime), if any. Over a wall (not bOnGround) a leg may hang
		 * below the body's underside. Then: what follows End, from it (at 0) on, leaving the way there as it is without.
		 */
		UAnimSequence* Write(const TCHAR* Move, const TArray<FLowKey>& Shapes, const TArray<FTransform>& Start, float EndTime, const TArray<FTransform>& End, bool bOnGround = true, const TArray<FKeyPose>& Then = {}) const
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
			if (!Then.IsEmpty())
			{
				TArray<FKeyPose> Following = SampleByLimbs(Bones, Then, StepRate);
				for (FKeyPose& Frame : MakeArrayView(Following).RightChop(1))
				{
					Frame.Time += EndTime;
					Frames.Add(MoveTemp(Frame));
				}
			}
			const FPose Rest(Bones);
			FPose Pose(Bones);
			FString Heights;
			for (FKeyPose& Frame : Frames)
			{
				FShortfall Here;
				Pose.TakeFrom(Frame.Local);
				if (bOnGround)
				{
					RestJoints(Pose);
					RestSoles(Pose, Rest);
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
		const FReferenceSkeleton Bones;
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
		{ Cycles[2].X, Cycles[2].Y, Contact, 36.f, 43.f, 30.f, 9.5f, 2.6f, 12.f, 60.f, 7.f, 5.f, 0.8f },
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

	const FReferenceSkeleton Bones = GetOwnBones(*Skeleton);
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
		RestSoles(Pose, Rest);
		Short.NoteGround(Pose);
		Still.Add({ Share * BreathSeconds, Pose.GetLocal() });
	}
	UE_LOG(LogIronveilContent, Display, TEXT("Steps|A_Crouch_Still|%s"), *Short.ToString());
	TArray<FMoveClip> Clips;
	Clips.Add({ WriteClip(TEXT("A_Crouch_Still"), Skeleton, Still, FramesPerSecond, EBetweenKeys::Through), 0.f, 0.f });

	const float Speed = GetDefault<UIronveilMovementTuning>()->CrouchSpeed;
	const float Drop = static_cast<float>(Rest.Position(TEXT("pelvis")).Z) - CrouchedHips;
	const FFootwork Creep{ Speed, UIronveilAnimInstance::CrouchCycleSeconds, 0.42f, 46.f, 18.f, 9.f, Drop, 1.f, 42.f, 62.f, 10.f, 10.f, 0.4f, 9.f };
	const bool bOk = BuildWays(Clips, Skeleton, TEXT("A_Crouch"), Creep);
	return bOk && Clips[0].Clip ? Clips : TArray<FMoveClip>();
}

IronveilStanceAnimations::FClips IronveilStanceAnimations::Build(USkeleton* Skeleton, const FString& StyleName, const UAnimSequence& Hold, IronveilRunAnimations::ECarry Carry)
{
	const IronveilStanceAnimationsDetail::FBody Body(Skeleton, StyleName, Hold, Carry);
	FClips Clips;
	Clips.ProneIdle = Body.Lying(TEXT("Prone"), false);
	Clips.ProneCrawl = Body.Crawling(TEXT("Prone"), false);
	if (Carry != IronveilRunAnimations::ECarry::Free)
	{
		Clips.LowIdle = Body.Lying(TEXT("Crawl"), true);
		Clips.LowCrawl = Body.Crawling(TEXT("Crawl"), true);
	}
	Clips.LieDown = Body.LieDown();
	Clips.GetUp = Body.GetUp();
	Clips.Vault = Body.Vault();
	return Clips;
}

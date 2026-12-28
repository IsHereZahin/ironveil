#include "Drop/IronveilTouchdown.h"

#include "Math/RandomStream.h"

namespace
{
	/** The legs begin to reach so long before the ground, and are there by the second (seconds); no faster than this (a second). */
	const FVector2f ReachWithin(0.45f, 0.16f);
	constexpr float ReachRate = 7.f;
	/** Slower than this (cm/s) it does not come down any more: the ground has stopped it. */
	constexpr float ComesDownFrom = 100.f;
	/** Coming down faster than this (cm/s) into a run ends in a roll: only with the button held to the ground. */
	constexpr float RollsFrom = 1100.f;

	/** Down speeds with the brakes pulled and with nothing held (cm/s), and how much lower the hips go for them: at the second they are at the height of the knees (cm). */
	const FVector2f SoftToHard(450.f, 900.f);
	const FVector2f Depths(35.f, 46.f);
	/** The same into a run, whose own hips are already lower than a standing body's. */
	const FVector2f RunDepths(26.f, 36.f);
	/** Between so many seconds: braked evenly out of the fall, the harder the shorter. */
	const FVector2f DownWithin(0.085f, 0.15f);
	/** The crouch is held until then, and left within so long; and into a run (seconds). */
	const FVector2f HeldUntil(0.29f, 0.37f);
	const FVector2f LeftWithin(0.38f, 0.46f);
	constexpr float RunHeldUntil = 0.14f;
	constexpr float RunLeftWithin = 0.3f;
	/** Held, it is never still: it already gives back this much of the way (0 to 1). */
	constexpr float GivesBack = 0.09f;
	/** The back follows the hips so much later (seconds). */
	constexpr float BackLate = 0.04f;

	/** The player does something: hands, feet and back let go this fast, the knees straighten into a run and under the weapon (a second). */
	constexpr float LetGoRate = 12.f;
	constexpr float RiseToRunRate = 5.f;
	constexpr float RiseToFightRate = 9.f;

	/** The hips of a standing body over the ground (cm): the crouch goes down from there. */
	constexpr float HipHeight = 95.f;
	/** They sit back over the foot in front (cm). */
	constexpr float HipsBack = -11.f;
	constexpr float RunHipsBack = -14.f;
	/** Bent forward at the hips and over the back, and down on the side of the hand (degrees). */
	constexpr float HipsBend = 24.f;
	constexpr float BackBends = 36.f;
	constexpr float RunBackBends = 24.f;
	constexpr float HandSideDown = 9.f;
	/** Turned a little to one side or the other (degrees), and the eyes farther. */
	const FVector2f BackTurns(-9.f, 7.f);
	constexpr float EyesTurnToo = 1.4f;
	/** The eyes on the ground as it comes, then ahead: down (degrees), by when (seconds). */
	const FVector2f EyesDown(26.f, 6.f);
	const FVector2f EyesUpWithin(0.08f, 0.3f);

	/** The left hand on the ground: the wrist, over its finger tips (cm). The right one takes the weapon, or goes back for balance. */
	const FVector HandDown(23.0, 34.0, 15.0);
	const FVector2f HandOut(-3.f, 6.f);
	const FVector HandDownElbow(0.85, -0.45, 0.1);
	const FVector HandDownFingers(0.22, 0.42, -0.88);
	const FVector HandDownThumb(-0.75, 0.6, 0.1);
	const FVector2f HandDownWithin(0.015f, 0.12f);
	constexpr float HandUpWithin = 0.2f;
	const FVector HandBack(-46.0, -30.0, 66.0);
	const FVector HandBackElbow(-0.7, -0.7, 0.15);
	const FVector HandBackFingers(-0.35, -0.75, -0.55);
	const FVector HandBackThumb(0.6, 0.0, -0.8);

	/** The feet, on the ball of the foot: one stands where it does in the clips of standing, the left one so far ahead there, the right one so far back; the other is so far behind it on its toes (cm, degrees). */
	const FVector StandingBall(14.0, 9.0, 0.0);
	const FVector BehindIt(-1.0, -42.0, 0.0);
	constexpr float BackHeel = 46.f;
	/** Rising, it steps up from there: from so long after the crouch is left, within so long (seconds), so high (cm). */
	constexpr float StepAfter = 0.12f;
	constexpr float StepWithin = 0.24f;
	constexpr float StepHeight = 8.f;

	/**
	 * Straight into the run: the foot in front stays where it came down and the other one behind, until the run has both
	 * (cm, seconds). Its cycle begins with the front one so long under the body, when the other is behind in it as well.
	 */
	const FVector RunsOffFrom(9.0, 3.0, 0.0);
	const FVector RunsOffBehind(9.0, -34.0, 9.0);
	const FVector2f RunsOffWithin(0.02f, 0.11f);
	constexpr float RunsUnderBody = 0.05f;

	/** Turned farther than this off the way it came down, it runs off with a step round, not in a roll (degrees); no later than so long after the feet (seconds). */
	constexpr float StepsRoundFrom = 70.f;
	constexpr float StepsRoundWithin = 0.12f;
	/** The inner foot is down after this share of the turn, and stays there: later, the body has run farther than the outer leg is long. */
	constexpr float OpensWithin = 0.7f;
	/** So far ahead on the new way, and so far to its own side; on its way there it all but touches the ground (cm). */
	constexpr float OpensAhead = 38.f;
	constexpr float OpensAside = 9.f;
	constexpr float OpensHigh = 4.f;
	/** The outer foot pushes from where it came down, on its ball, until the inner one is down (shares of that time), so that one always stands; its heel comes up by then (degrees). */
	const FVector2f PushesUntil(0.9f, 1.3f);
	constexpr float PushHeel = 55.f;
	/** Then both are the run's again (a second). */
	constexpr float RoundLetGoRate = 12.f;
	/** The eyes and the shoulders go before the hips: this share of what is left of the turn, no farther than so much (degrees). */
	constexpr float ChestLeads = 0.22f;
	constexpr float EyesLead = 0.45f;
	constexpr float LeadsAtMost = 60.f;

	// Reaching for the ground, from the hip and from the shoulder: X out, Y ahead, Z up (cm).
	const FVector FrontAnkle(8.0, -1.0, -80.0);
	const FVector BackAnkle(8.0, -34.0, -68.0);
	const FVector KneesAhead(10.0, 70.0, -26.0);
	constexpr float ToesUp = -20.f;
	/** The hands come down with the brakes to beside the hips, the canopy pulled up short: wide enough for the fists to be seen from behind. */
	const FVector BrakingHand(31.0, 4.0, -41.0);
	const FVector BrakingElbow(38.0, -10.0, -28.0);
	/** On the ground they let go within this long, whatever the clips have them do as they change (seconds). */
	constexpr float LetsGoWithin = 0.12f;

	float GetBetween(const FVector2f& Range, float Share) { return FMath::Lerp(Range.X, Range.Y, Share); }

	/** The body's own way ahead over the ground. */
	FVector2D GetAhead(float Yaw) { return FVector2D(FMath::Cos(FMath::DegreesToRadians(Yaw)), FMath::Sin(FMath::DegreesToRadians(Yaw))); }

	/** A spot on the ground, given in the space of the body as it stood there once, in its space now. */
	FVector MoveOver(const FVector& Spot, const FIronveilTouchdown::FPlace& Once, const FIronveilTouchdown::FPlace& Now)
	{
		const FVector2D Was = GetAhead(Once.Yaw);
		const FVector2D Is = GetAhead(Now.Yaw);
		const FVector2D From = Once.Feet - Now.Feet + Was * Spot.Y + FVector2D(Was.Y, -Was.X) * Spot.X;
		return FVector(From.X * Is.Y - From.Y * Is.X, From.X * Is.X + From.Y * Is.Y, Spot.Z);
	}
}

void FIronveilTouchdown::ComeDown(float Height, float InDownSpeed, uint32 InOwn, float DeltaSeconds)
{
	if (Age >= 0.f || !bComesDown)
	{
		*this = FIronveilTouchdown();
		bComesDown = true;
		FRandomStream Random(static_cast<int32>(InOwn * 6007u + 41u));
		// The first draws of seeds in a row are in a row as well.
		Random.GetUnsignedInt();
		Own = FVector4f(Random.FRand(), Random.FRand(), Random.FRand(), Random.FRand());
	}
	DownSpeed = InDownSpeed > ComesDownFrom ? InDownSpeed : DownSpeed;
	const float SecondsLeft = Height / FMath::Max(DownSpeed, ComesDownFrom);
	Reach = FMath::FInterpConstantTo(Reach, 1.f - FMath::SmoothStep(ReachWithin.Y, ReachWithin.X, SecondsLeft), DeltaSeconds, ReachRate);
}

void FIronveilTouchdown::Land(bool bInRunsOn)
{
	Age = 0.f;
	bRunsOn = bInRunsOn;
	bRolls = bRunsOn && DownSpeed > RollsFrom;
	const float Hard = FMath::GetMappedRangeValueClamped(SoftToHard, FVector2f(0.f, 1.f), DownSpeed);
	Depth = GetBetween(bRunsOn ? RunDepths : Depths, Hard) * FMath::Lerp(0.95f, 1.05f, Own.Y);
	// As far as the hips come from that speed if they are braked evenly.
	DownBy = FMath::Clamp(2.f * Depth / FMath::Max(DownSpeed, 1.f), DownWithin.X, DownWithin.Y);
	UpFrom = bRunsOn ? RunHeldUntil : GetBetween(HeldUntil, Own.Z);
	UpWithin = bRunsOn ? RunLeftWithin : GetBetween(LeftWithin, Own.Z);
	Holds = bRunsOn ? 0.f : 1.f;
	Sinks = 1.f;
	Bows = 1.f;
	bJustDown = true;
	bStepsRound = false;
	Rounds = 0.f;
}

void FIronveilTouchdown::Stand(const FDoing& Doing, const FPlace& InPlace, const FVector& InGround, float DeltaSeconds)
{
	if (Age < 0.f)
	{
		return;
	}
	bJustDown = Age <= 0.f;
	Age += DeltaSeconds;
	Ground = InGround;
	Place = InPlace;
	CameDown = bJustDown ? InPlace : CameDown;
	TurnLeft = Doing.TurnLeft;
	RoundFor += DeltaSeconds;
	if (bRunsOn && !bStepsRound && Age < StepsRoundWithin && Doing.TurnsIn > 0.f && FMath::Abs(TurnLeft) > StepsRoundFrom)
	{
		bStepsRound = true;
		bOpensLeft = TurnLeft < 0.f;
		Rounds = 1.f;
		RoundFor = 0.f;
		RoundSeconds = Doing.TurnsIn;
	}
	if (RoundFor - DeltaSeconds < RoundSeconds * OpensWithin)
	{
		OpenedAt = Place;
		OpenedOff = TurnLeft;
	}
	Rounds = Doing.TurnsIn > 0.f && !Doing.bFights ? Rounds : FMath::FInterpConstantTo(Rounds, 0.f, DeltaSeconds, RoundLetGoRate);
	bRolls = bRolls && !Doing.bFights && !bStepsRound;
	if (Doing.bMoves || Doing.bFights)
	{
		Holds = FMath::FInterpConstantTo(Holds, 0.f, DeltaSeconds, LetGoRate);
		Sinks = bRunsOn && !Doing.bFights ? Sinks : FMath::FInterpConstantTo(Sinks, 0.f, DeltaSeconds, Doing.bFights ? RiseToFightRate : RiseToRunRate);
	}
	Bows = FMath::FInterpConstantTo(Bows, Doing.bFights ? 0.f : 1.f, DeltaSeconds, LetGoRate);
}

float FIronveilTouchdown::GetDown(float Seconds) const
{
	if (Seconds <= 0.f)
	{
		return 0.f;
	}
	const float Falls = FMath::Min(Seconds / DownBy, 1.f);
	return Falls * (2.f - Falls) * (1.f - GivesBack * FMath::SmoothStep(DownBy, UpFrom, Seconds)) * (1.f - FMath::SmoothStep(UpFrom, UpFrom + UpWithin, Seconds));
}

FIronveilBodyTouch FIronveilTouchdown::GetTouch() const
{
	if (Age < 0.f)
	{
		return GetReaching(Reach);
	}
	const float StillReaches = Reach * (1.f - FMath::SmoothStep(0.f, LetsGoWithin, Age));
	if (bRolls)
	{
		return GetReaching(StillReaches);
	}
	FIronveilBodyTouch Touch;
	Touch.bOff = Age > UpFrom + UpWithin || Sinks <= 0.f;
	if (!Touch.bOff)
	{
		Touch.Ground = Ground;
		GiveWay(Touch);
		PullBrakes(Touch, StillReaches);
		PutHandDown(Touch);
		PlaceFeet(Touch);
		RunOff(Touch);
		StepRound(Touch);
	}
	return Touch;
}

TOptional<FIronveilTouchdown::FStep> FIronveilTouchdown::GetStep() const
{
	if (bStepsRound && Rounds >= 1.f)
	{
		return FStep{ bOpensLeft, RoundSeconds * OpensWithin - RoundFor };
	}
	// The foot in front is the first of the run.
	return bRunsOn && bJustDown ? TOptional<FStep>(FStep{ !IsLeftBehind(), -Age - RunsUnderBody }) : TOptional<FStep>();
}

FIronveilBodyTouch FIronveilTouchdown::GetReaching(float Share) const
{
	FIronveilBodyTouch Touch;
	Touch.bOff = Share <= 0.f;
	Touch.bInAir = true;
	const bool bLeftBehind = IsLeftBehind();
	for (const bool bLeft : { true, false })
	{
		FIronveilBodyTouch::FLimb& Leg = bLeft ? Touch.LeftLeg : Touch.RightLeg;
		Leg.bOff = false;
		Leg.Share = Share;
		Leg.End = bLeft == bLeftBehind ? BackAnkle : FrontAnkle;
		Leg.Joint = KneesAhead;
		Leg.Tip = FVector(0.0, ToesUp * Share, 0.0);
	}
	PullBrakes(Touch, Share);
	return Touch;
}

void FIronveilTouchdown::PullBrakes(FIronveilBodyTouch& Touch, float Share) const
{
	for (FIronveilBodyTouch::FLimb* const Arm : { &Touch.LeftArm, &Touch.RightArm })
	{
		Arm->bOff = Share <= 0.f;
		Arm->Share = Share;
		Arm->End = BrakingHand;
		Arm->Joint = BrakingElbow;
	}
}

void FIronveilTouchdown::GiveWay(FIronveilBodyTouch& Touch) const
{
	const float Down = GetDown(Age) * Sinks;
	const float Bent = GetDown(Age - BackLate) * Bows;
	Touch.HipsMost = HipHeight - Depth * Down;
	Touch.HipsAhead = (bRunsOn ? RunHipsBack : HipsBack * Holds) * Down;
	Touch.Hips = FVector(0.0, HipsBend, 0.0) * (Bent * Holds);
	const float Turns = GetBetween(BackTurns, Own.W);
	Touch.Chest = FVector(Turns, BackBends, -HandSideDown) * (Bent * Holds) + FVector(0.0, RunBackBends, 0.0) * (Bent * Sinks * (1.f - Holds));
	Touch.Looks = Bent * Holds;
	Touch.LooksAt = FVector(Turns * EyesTurnToo, GetBetween(EyesDown, FMath::SmoothStep(EyesUpWithin.X, EyesUpWithin.Y, Age)), 0.0);
}

void FIronveilTouchdown::PutHandDown(FIronveilBodyTouch& Touch) const
{
	const float Out = GetBetween(HandOut, Own.W);
	const float Share = FMath::SmoothStep(HandDownWithin.X, HandDownWithin.Y, Age) * (1.f - FMath::SmoothStep(UpFrom, UpFrom + HandUpWithin, Age)) * Holds;
	Touch.LeftHand.Share = Share;
	Touch.LeftHand.Wrist = HandDown + FVector(Out, 0.0, 0.0);
	Touch.LeftHand.Wrist.Z += Touch.GetRise(Touch.LeftHand.Wrist);
	Touch.LeftHand.Elbow = HandDownElbow;
	Touch.LeftHand.Fingers = HandDownFingers;
	Touch.LeftHand.Thumb = HandDownThumb;
	Touch.LeftHand.Shoulder = -6.f;
	Touch.RightHand.Share = Share;
	Touch.RightHand.Wrist = HandBack - FVector(Out, 0.0, 0.0);
	Touch.RightHand.Elbow = HandBackElbow;
	Touch.RightHand.Fingers = HandBackFingers;
	Touch.RightHand.Thumb = HandBackThumb;
}

void FIronveilTouchdown::PlaceFeet(FIronveilBodyTouch& Touch) const
{
	const float Steps = FMath::SmoothStep(UpFrom + StepAfter, UpFrom + StepAfter + StepWithin, Age);
	const bool bLeftBehind = IsLeftBehind();
	for (const bool bLeft : { true, false })
	{
		const bool bBehind = bLeft == bLeftBehind;
		const double Side = bLeft ? 1.0 : -1.0;
		FIronveilBodyTouch::FFoot& Foot = bLeft ? Touch.LeftFoot : Touch.RightFoot;
		Foot.Share = Holds * (1.f - Steps);
		// Lifted by what is left of the share: highest half way.
		Foot.Ball = bBehind ? StandingBall * FVector(Side, -Side, 1.0) + BehindIt * FVector(Side, 1.0, 1.0) + FVector(0.0, 0.0, 4.0 * StepHeight * Steps) : StandingBall * FVector(Side, Side, 1.0);
		Foot.Heel = bBehind ? BackHeel : 0.f;
	}
}

void FIronveilTouchdown::RunOff(FIronveilBodyTouch& Touch) const
{
	if (!bRunsOn || bStepsRound)
	{
		return;
	}
	const float Share = (1.f - FMath::SmoothStep(RunsOffWithin.X, RunsOffWithin.Y, Age)) * Bows;
	for (const bool bLeft : { true, false })
	{
		const FVector Side(bLeft ? 1.0 : -1.0, 1.0, 1.0);
		FIronveilBodyTouch::FFoot& Foot = bLeft ? Touch.LeftFoot : Touch.RightFoot;
		const bool bBehind = bLeft == IsLeftBehind();
		Foot.Share = Share;
		Foot.Ball = bBehind ? RunsOffBehind * Side : MoveOver(RunsOffFrom * Side, CameDown, Place);
		Foot.Heel = bBehind ? BackHeel : 0.f;
	}
}

void FIronveilTouchdown::StepRound(FIronveilBodyTouch& Touch) const
{
	if (Rounds <= 0.f)
	{
		return;
	}
	const float OpenFor = RoundFor / (RoundSeconds * OpensWithin);
	for (const bool bLeft : { true, false })
	{
		const double Side = bLeft ? 1.0 : -1.0;
		const bool bBehind = bLeft == IsLeftBehind();
		const FVector Stood = MoveOver(StandingBall * FVector(Side, bBehind ? -1.0 : 1.0, 1.0), CameDown, Place);
		FIronveilBodyTouch::FFoot& Foot = bLeft ? Touch.LeftFoot : Touch.RightFoot;
		if (bLeft != bOpensLeft)
		{
			Foot.Share = Rounds * (1.f - FMath::SmoothStep(PushesUntil.X, PushesUntil.Y, OpenFor));
			Foot.Ball = Stood;
			Foot.Heel = PushHeel * FMath::SmoothStep(0.f, 1.f, OpenFor);
			continue;
		}
		const float Opens = FMath::SmoothStep(0.f, 1.f, OpenFor);
		const float Way = FMath::DegreesToRadians(OpenedOff);
		const FVector OnNewWay(OpensAside * Side - OpensAhead * FMath::Sin(Way), OpensAhead * FMath::Cos(Way), 0.0);
		Foot.Share = Rounds;
		Foot.Ball = FMath::Lerp(Stood, MoveOver(OnNewWay, OpenedAt, Place), static_cast<double>(Opens));
		Foot.Ball.Z += OpensHigh * 4.f * Opens * (1.f - Opens);
		Foot.Heel = 0.f;
	}
	const float Leads = FMath::Clamp(TurnLeft, -LeadsAtMost, LeadsAtMost) * Rounds;
	Touch.Chest.X += Leads * ChestLeads;
	Touch.Head.X += Leads * EyesLead;
}

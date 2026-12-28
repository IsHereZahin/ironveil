#include "Drop/IronveilSeated.h"

#include "Drop/IronveilDeparture.h"
#include "Drop/IronveilDropPoses.h"
#include "Drop/IronveilWayAboard.h"
#include "Math/RandomStream.h"

namespace
{
	/** Not in this match. */
	constexpr double NotAtAll = 1.0e6;

	// -- Giving way. The clip has the body still over its hips, as in a room.

	/** The seat's movement is taken over this long to each side (seconds): the engines' tremble is too quick to move a body. */
	constexpr double FeltOver = 0.08;
	constexpr double OwnWeight = 981.0;
	/** How quick each is (swings a second) and how soon it comes to rest: the hips are held by the seat, the back is soft, the head rides on it. */
	const FVector2f HipsSpring(3.2f, 0.55f);
	const FVector2f ChestSpring(1.35f, 0.42f);
	const FVector2f HeadSpring(1.25f, 0.38f);
	/** Out of sight for longer than this, a body has long given way as far as it does. */
	constexpr double LostAfter = 0.25;

	/** For each share of the body's weight, so many degrees forward, to the side, and forward when pressed down; the hips sink into the webbing by so much (cm). Everybody keeps the head up. */
	const FVector HipsGive(2.0, 3.0, 0.0);
	const FVector ChestGives(10.0, 19.0, 13.0);
	const FVector HeadGives(5.0, 9.0, 14.0);
	constexpr double WebbingGives = 2.7;
	constexpr double ShouldersSag = 1.2;

	/** The seat takes the weight this long after they begin to sit down, within so long (seconds), and with this much speed left (cm/s). */
	constexpr double LandsAfter = 0.45;
	constexpr double LandsWithin = 0.14;
	constexpr double LandsAt = 105.0;

	// -- What they do.

	/** The lap belt: both hands go down for it as soon as the clip has let go of the seat with them, so long after they begin to sit down by each way of sitting, and some a little later. */
	const double BucklesAfter[] = { 0.80, 1.14, 0.84, 0.82 };
	static_assert(UE_ARRAY_COUNT(BucklesAfter) == IronveilSitting::Ways);
	constexpr double BucklesWithin = 0.18;
	/** They bring it across, stay for the click and go back; the belt comes with them. */
	constexpr double BuckleReach = 0.34;
	constexpr double BuckleLetsGo = 0.62;
	constexpr double BuckleSeconds = BuckleLetsGo + BuckleReach;
	const FVector2D BeltComes(0.08, 0.36);
	/** The wrist over the lap, the fingers at the buckle, and how the hand goes there: over the thigh. For the left hand, in the seat's space. */
	const FVector AtBuckle(11.0, 10.0, 73.2);
	const FVector RoundToBuckle(3.0, 3.0, 6.0);
	const FVector BuckleElbow(20.0, -30.0, -34.0);
	const FVector BuckleFingers(-0.70, -0.46, -0.55);
	const FVector BuckleThumb(-0.40, 0.45, 0.80);
	constexpr double BuckleGrip = 0.5;
	/** The eyes go down to it for as long as the hands are there (degrees), and the back bends a little after them; who sits bent forward comes up instead, or the hands would have no room before the belly. */
	constexpr double FaceToBuckle = 44.0;
	const double ChestToBuckle[] = { 5.0, 5.0, -15.0, 5.0 };
	static_assert(UE_ARRAY_COUNT(ChestToBuckle) == IronveilSitting::Ways);
	constexpr double EyesToBuckle = 0.26;

	/** Neighbours do the same things too, but one this much after the other. */
	const FVector2D FollowsAfter(0.36, 0.62);
	/** Everybody takes a moment before the hands go on to the harness. */
	constexpr double PausesWithin = 0.7;
	/** The chest turns this much after the face (seconds), and the head tilts a little with it (degrees). */
	constexpr double ChestLater = 0.09;
	constexpr double TiltsWith = 3.5;

	/** Two of three neighbours nod to each other: the face goes round, the chin down twice, the second time less, and back. */
	constexpr float GreetShare = 0.66f;
	constexpr double GreetTurns = 0.42;
	constexpr double GreetNods = 0.52;
	constexpr double GreetNodSeconds = 0.40;
	constexpr double GreetBack = 1.75;
	/** Some at once and some after a while (GetSpread). */
	constexpr double GreetWithin = 2.4;
	/** The face toward the neighbour, and how far down each nod takes it (degrees); from the one to the other by whoever nods. */
	const FVector2D FaceToNeighbour(52.0, 62.0);
	const FVector2D FirstNod(15.0, 21.0);
	const FVector2D SecondNod(7.0, 12.0);
	constexpr double ChestToNeighbour = 9.0;
	constexpr double GreetSeconds = GreetBack + ChestLater + GreetTurns;

	/** Every other one looks out of the closing ramp, bent forward to see past the neighbours: from so soon after the seat has them, unless it is all but shut then. */
	constexpr float LookOutShare = 0.55f;
	constexpr double LookOutTurns = 0.5;
	constexpr double LookOutAfter = 0.55;
	constexpr double WorthALook = 0.45;
	/** The face and the chest toward it, and the chest forward (degrees); whoever sits bent forward comes up a little instead. */
	const FVector2D FaceToRamp(60.0, 70.0);
	const FVector2D ChestToRamp(10.0, 15.0);
	const FVector2D BendsToSee(7.0, 12.0);
	constexpr double ComesUpToSee = -4.0;

	/** The harness: the hands go to its straps (IronveilSitting::StrapWrist), pull twice and go back. */
	constexpr float StrapShare = 0.75f;
	constexpr double StrapReach = 0.50;
	constexpr double StrapFirst = 0.62;
	constexpr double StrapSecond = 1.08;
	constexpr double StrapOnce = 0.34;
	constexpr double StrapLetsGo = 1.62;
	constexpr double StrapSeconds = StrapLetsGo + StrapReach;
	/** How the left hand goes there, and how far a pull takes it: the strap itself gives no more. */
	const FVector RoundToStrap(2.0, 6.0, 0.0);
	const FVector StrapComes(0.0, 0.8, -2.4);
	/** Tighter for the pull. */
	constexpr double PullGrip = 0.12;
	/** The chest gives a little against the hand, and the eyes go down to it (degrees), so soon after it sets off and over so long (seconds). */
	const FVector ChestPulls(0.0, -1.5, 2.0);
	constexpr double FaceToHand = 14.0;
	const FVector2D FaceDown(27.0, 35.0);
	constexpr double EyesAfter = 0.12;
	constexpr double EyesWithin = 0.4;

	double FromRange(const FVector2D& Range, float Share) { return FMath::Lerp(Range.X, Range.Y, static_cast<double>(Share)); }

	/** Everybody's own share of a wait, 0 to 1, neither together nor one after the next along a wall: steps of the golden section jump to and fro and never fall on one another. One wall's are between the other's. */
	double GetSpread(int32 Row, int32 Wall)
	{
		constexpr double GoldenSection = 0.618;
		return FMath::Frac((Row + 0.5 * Wall) * GoldenSection);
	}

	/** From 0 to 1 and back again. */
	double GetThereAndBack(double Since, double Comes, double Goes, double Within)
	{
		return FMath::SmoothStep(0.0, Within, Since - Comes) * (1.0 - FMath::SmoothStep(0.0, Within, Since - Goes));
	}

	/** When the hands go down for the belt of a seat, after the one who has it began to sit down. */
	double GetBuckleAt(int32 Seat)
	{
		return BucklesAfter[IronveilSitting::GetWay(Seat)] + BucklesWithin * GetSpread(Seat / 2, Seat % 2);
	}

	/** Once there and back, without a jerk at either end. */
	double GetOnce(double Since, double Takes)
	{
		return Since > 0.0 && Since < Takes ? FMath::Square(FMath::Sin(UE_DOUBLE_PI * Since / Takes)) : 0.0;
	}
}

void FIronveilSeated::FSpring::Follow(const FVector& Target, float DeltaSeconds, float Hertz, float Damping)
{
	FMath::SpringDamper(Value, Rate, Target, FVector::ZeroVector, DeltaSeconds, Hertz, Damping);
}

int32 FIronveilSeated::GetNeighbour(int32 OfSeat)
{
	// Two and two along each wall.
	const int32 Beside = OfSeat / 2 % 2 == 0 ? OfSeat + 2 : OfSeat - 2;
	return Beside < IronveilDeparture::SeatCount ? Beside : INDEX_NONE;
}

float FIronveilSeated::GetBelt(int32 OfSeat, double Since)
{
	return static_cast<float>(FMath::SmoothStep(BeltComes.X, BeltComes.Y, Since - GetBuckleAt(OfSeat)));
}

void FIronveilSeated::Plan(const FIronveilDeparture& Departure, const FIronveilBoarder& Boarder, const FIronveilBoarder* Neighbour)
{
	auto GetSitsAt = [&Departure](const FIronveilBoarder& Who) { return FIronveilWayAboard(Departure, Who).GetSitsAt(); };
	auto GetBeltedAt = [&GetSitsAt](const FIronveilBoarder& Who) { return GetSitsAt(Who) + GetBuckleAt(Who.Seat) + BuckleSeconds; };
	Seat = Boarder.Seat;
	Way = IronveilSitting::GetWay(Seat);
	Tail = Seat % 2 == 0 ? 1.0 : -1.0;
	SitsAt = GetSitsAt(Boarder);
	const double BeltedAt = GetBeltedAt(Boarder);

	// Squared: the draws of seeds in a row are in a row as well.
	FRandomStream Random((Seat + 3) * (Seat + 3) * 4639);
	Random.GetUnsignedInt();
	Weight = Random.FRandRange(0.8f, 1.3f);
	Quick = Random.FRandRange(0.86f, 1.16f);
	Own = Random.FRand();
	const bool bLooksOut = Random.FRand() < LookOutShare;
	const bool bPulls = Random.FRand() < StrapShare;

	GreetsAt = NotAtAll;
	double Follows = 0.0;
	if (Neighbour)
	{
		// The same for both of them. The one who came later begins, the other follows.
		const int32 First = FMath::Min(Seat, GetNeighbour(Seat));
		FRandomStream Both((First + 3) * (First + 3) * 911);
		Both.GetUnsignedInt();
		ToNeighbour = GetNeighbour(Seat) > Seat ? Tail : -Tail;
		const bool bGreets = Both.FRand() < GreetShare;
		const double Behind = FromRange(FollowsAfter, Both.FRand());
		Follows = SitsAt > GetSitsAt(*Neighbour) ? 0.0 : Behind;
		if (bGreets)
		{
			GreetsAt = FMath::Max(BeltedAt, GetBeltedAt(*Neighbour)) + GreetWithin * GetSpread(Seat / 4, Seat % 2) + Follows;
		}
	}

	LooksOutAt = FMath::Max<double>(Departure.RampCloses, SitsAt + LookOutAfter) + 0.4 * Own;
	LooksBackAt = Departure.GetRampShut() + 0.7 * Own;
	const bool bGreetsMeanwhile = GreetsAt < LooksBackAt + LookOutTurns && GreetsAt + GreetSeconds > LooksOutAt;
	if (!bLooksOut || bGreetsMeanwhile || LooksOutAt > Departure.GetRampShut() - WorthALook)
	{
		LooksOutAt = NotAtAll;
		LooksBackAt = NotAtAll;
	}

	// One thing after the other: the hands take the first gap.
	const double Pauses = PausesWithin * GetSpread(Seat / 4, Seat % 2) + Follows;
	double Free = BeltedAt + Pauses;
	auto WaitFor = [&Free, Pauses](double From, double Until) { Free = Free < Until && Free + StrapSeconds > From ? Until + Pauses : Free; };
	const FVector2D Greets(GreetsAt, GreetsAt + GreetSeconds);
	const FVector2D LooksOut(LooksOutAt, LooksBackAt + LookOutTurns);
	WaitFor(FMath::Min(Greets.X, LooksOut.X), Greets.X < LooksOut.X ? Greets.Y : LooksOut.Y);
	WaitFor(FMath::Max(Greets.X, LooksOut.X), Greets.X < LooksOut.X ? LooksOut.Y : Greets.Y);
	PullsAt = bPulls && Way != IronveilSitting::BentForward ? Free : NotAtAll;
}

FVector FIronveilSeated::GetThrow(const FIronveilDeparture& Departure, double Seconds) const
{
	FVector Thrown = FVector::ZeroVector;
	if (Seconds - FeltOver > Departure.GetRampShut())
	{
		const FTransform InAircraft = IronveilDeparture::SeatInAircraft(Seat);
		auto PlaceAt = [&Departure, &InAircraft](double Time) { return InAircraft * IronveilDeparture::AircraftAt(Departure, Time).Place; };
		const FTransform Now = PlaceAt(Seconds);
		const FVector Gains = (PlaceAt(Seconds - FeltOver).GetLocation() + PlaceAt(Seconds + FeltOver).GetLocation() - Now.GetLocation() * 2.0) / FMath::Square(FeltOver);
		// What the seat holds the body up with, and takes it along; the body hangs back.
		const FVector Held = Now.InverseTransformVectorNoScale(Gains / OwnWeight + FVector::UpVector);
		Thrown = FVector(-Held.X, -Held.Y, Held.Z - 1.0);
	}
	return Thrown;
}

void FIronveilSeated::GiveWay(const FIronveilDeparture& Departure, double Seconds)
{
	const FVector Thrown = GetThrow(Departure, Seconds);
	const double Gone = Seconds - LastSeconds;
	if (!bSettled || Gone < 0.0 || Gone > LostAfter)
	{
		Hips = { Thrown };
		Chest = { Thrown };
		Head = { Thrown };
		bSettled = true;
	}
	else if (Gone > 0.0)
	{
		// The whole of the thump, however the frames fall on it.
		auto Taken = [this](double Time) { return FMath::SmoothStep(0.0, LandsWithin, Time - SitsAt - LandsAfter); };
		const double Thump = (Taken(Seconds) - Taken(LastSeconds)) * LandsAt / OwnWeight / Gone;
		const float DeltaSeconds = static_cast<float>(Gone);
		Hips.Follow(Thrown + FVector(0.0, 0.0, Thump), DeltaSeconds, HipsSpring.X * Quick, HipsSpring.Y);
		Chest.Follow(Hips.Value, DeltaSeconds, ChestSpring.X * Quick, ChestSpring.Y);
		Head.Follow(Chest.Value, DeltaSeconds, HeadSpring.X * Quick, HeadSpring.Y);
	}
	LastSeconds = Seconds;
}

FIronveilBodyTouch FIronveilSeated::Update(const FIronveilDeparture& Departure, double Seconds)
{
	GiveWay(Departure, Seconds);
	auto GetTurnOf = [this](const FSpring& Part, const FVector& Gives) { return FVector(0.0, Part.Value.X * Gives.X + Part.Value.Z * Gives.Z, Part.Value.Y * Gives.Y) * Weight; };
	FIronveilBodyTouch Touch;
	Touch.bOff = false;
	Touch.bAboard = true;
	const double Sunk = Hips.Value.Z * WebbingGives * Weight;
	Touch.HipsUp = static_cast<float>(-Sunk);
	Touch.Shoulders = static_cast<float>(-Sunk * ShouldersSag);
	Touch.Hips = GetTurnOf(Hips, HipsGive);
	Touch.Chest = GetTurnOf(Chest, ChestGives) - Touch.Hips;
	Touch.Head = GetTurnOf(Head, HeadGives);

	KeepHands(Touch, Seconds - SitsAt);
	Buckle(Touch, Seconds - SitsAt);
	Greet(Touch, Seconds);
	LookOut(Touch, Seconds);
	PullStraps(Touch, Seconds);
	return Touch;
}

void FIronveilSeated::KeepHands(FIronveilBodyTouch& Touch, double Since) const
{
	Touch.LeftHand.Stays = 1.f;
	Touch.RightHand.Stays = 1.f;
	if (Way == IronveilSitting::AtTheStrap)
	{
		// The one toward the tail goes on to the strap, where it moves with the chest.
		constexpr double LeavesSeat = 0.75;
		constexpr double IsAtStrap = 1.3;
		(Tail > 0.0 ? Touch.RightHand : Touch.LeftHand).Stays = static_cast<float>(1.0 - FMath::SmoothStep(LeavesSeat, IsAtStrap, Since));
	}
}

void FIronveilSeated::Buckle(FIronveilBodyTouch& Touch, double Since) const
{
	const double Reaching = Since - GetBuckleAt(Seat);
	const double Reached = GetThereAndBack(Reaching, 0.0, BuckleLetsGo, BuckleReach);
	if (Reached <= 0.0)
	{
		return;
	}
	for (const bool bLeft : { true, false })
	{
		const FVector Out(bLeft ? 1.0 : -1.0, 1.0, 1.0);
		FIronveilBodyTouch::FHand& Hand = bLeft ? Touch.LeftHand : Touch.RightHand;
		Hand.Share = static_cast<float>(Reached);
		Hand.Wrist = AtBuckle * Out;
		Hand.Arc = RoundToBuckle * Out;
		Hand.Elbow = BuckleElbow * Out;
		Hand.Fingers = BuckleFingers * Out;
		Hand.Thumb = BuckleThumb * Out;
		Hand.Grip = static_cast<float>(BuckleGrip);
	}
	Touch.Chest += FVector(0.0, ChestToBuckle[Way], 0.0) * Reached;
	// Whoever looks out of the ramp meanwhile does it by touch.
	if (LooksOutAt > SitsAt + GetBuckleAt(Seat) + BuckleSeconds)
	{
		Touch.Looks = static_cast<float>(GetThereAndBack(Reaching, 0.0, BuckleLetsGo - EyesToBuckle, EyesToBuckle));
		Touch.LooksAt = FVector(0.0, FaceToBuckle, 0.0);
	}
}

void FIronveilSeated::Greet(FIronveilBodyTouch& Touch, double Seconds) const
{
	const double Since = Seconds - GreetsAt;
	const double Turned = GetThereAndBack(Since, 0.0, GreetBack, GreetTurns);
	const double ChestTurned = GetThereAndBack(Since, ChestLater, GreetBack + ChestLater, GreetTurns);
	if (Turned + ChestTurned > 0.0)
	{
		const double Nods = FromRange(FirstNod, Own) * GetOnce(Since - GreetNods, GreetNodSeconds) + FromRange(SecondNod, Own) * GetOnce(Since - GreetNods - GreetNodSeconds * 1.1, GreetNodSeconds);
		Touch.Looks = static_cast<float>(Turned);
		Touch.LooksAt = FVector(FromRange(FaceToNeighbour, Own) * ToNeighbour, Nods, TiltsWith * ToNeighbour);
		Touch.Chest += FVector(ChestToNeighbour * ToNeighbour, 0.0, 0.0) * ChestTurned;
	}
}

void FIronveilSeated::LookOut(FIronveilBodyTouch& Touch, double Seconds) const
{
	const double Turned = GetThereAndBack(Seconds, LooksOutAt, LooksBackAt, LookOutTurns);
	const double ChestTurned = GetThereAndBack(Seconds, LooksOutAt + ChestLater, LooksBackAt + ChestLater, LookOutTurns);
	if (Turned + ChestTurned > 0.0)
	{
		const double Bends = Way == IronveilSitting::BentForward ? ComesUpToSee : FromRange(BendsToSee, Own);
		Touch.Looks = static_cast<float>(Turned);
		Touch.LooksAt = FVector(FromRange(FaceToRamp, Own) * Tail, 0.0, TiltsWith * Tail);
		Touch.Chest += FVector(FromRange(ChestToRamp, Own) * Tail, Bends, 0.0) * ChestTurned;
	}
}

void FIronveilSeated::PullStraps(FIronveilBodyTouch& Touch, double Seconds) const
{
	const double Since = Seconds - PullsAt;
	const double Reached = GetThereAndBack(Since, 0.0, StrapLetsGo, StrapReach);
	if (Reached <= 0.0)
	{
		return;
	}
	// One hand after the other; the same one twice if it has the strap already, or the other has the seat's frame.
	const bool bHasStrap = Way == IronveilSitting::AtTheStrap;
	const bool bOneHand = bHasStrap || Way == IronveilSitting::HoldingOn;
	const bool bNoseFirst = bOneHand ? !bHasStrap : Own < 0.5f;
	const double First = GetOnce(Since - StrapFirst, StrapOnce);
	const double Second = GetOnce(Since - StrapSecond, StrapOnce);
	auto Pull = [&](bool bLeft, double Pulled)
	{
		const FVector Out(bLeft ? 1.0 : -1.0, 1.0, 1.0);
		FIronveilBodyTouch::FHand& Hand = bLeft ? Touch.LeftHand : Touch.RightHand;
		Hand.Share = static_cast<float>(Reached);
		Hand.bOnChest = true;
		Hand.Wrist = (IronveilSitting::StrapWrist + StrapComes * Pulled) * Out;
		Hand.Arc = bHasStrap ? FVector::ZeroVector : RoundToStrap * Out;
		Hand.Elbow = IronveilSitting::StrapElbow * Out;
		Hand.Fingers = IronveilSitting::StrapFingers * Out;
		Hand.Thumb = IronveilSitting::StrapThumb * Out;
		Hand.Grip = static_cast<float>((bHasStrap ? 0.0 : IronveilSitting::StrapGrip) + PullGrip * Pulled);
		Touch.Chest += ChestPulls * FVector(1.0, 1.0, Out.X) * Pulled;
	};
	const bool bFirstIsLeft = bNoseFirst == (Tail > 0.0);
	Pull(bFirstIsLeft, bOneHand ? First + Second : First);
	if (!bOneHand)
	{
		Pull(!bFirstIsLeft, Second);
	}
	Touch.Looks = static_cast<float>(GetThereAndBack(Since, EyesAfter, StrapSecond, EyesWithin));
	Touch.LooksAt = FVector((bNoseFirst ? -FaceToHand : FaceToHand) * Tail, FromRange(FaceDown, Own), 0.0);
}

#include "Drop/IronveilBoardingSteps.h"

#include "Drop/IronveilBodyLayer.h"
#include "Drop/IronveilDeparture.h"
#include "Drop/IronveilDropPoses.h"
#include "Math/RandomStream.h"

namespace
{
	/** The run gives way to the walk from this far before the ramp's hinge on, over this much of the way (cm): as they come in under the roof and slow down. */
	constexpr double WalkBefore = 30.0;
	constexpr double WalkWithin = 60.0;
	/** The run's foot is under the body this much of a cycle sooner after it came down than the walk's: then both stand on the same one. */
	constexpr float RunAhead = 0.175f;
	/** The steps are never hurried or held back by more than this: that would be seen. */
	constexpr float MostHaste = 1.12f;
	/** The way ahead is looked at in steps of this long (seconds), and no farther than this. */
	constexpr double LookStep = 0.05;
	constexpr double LookAhead = 12.0;

	/** Up the ramp a step is this share of one on level ground. */
	constexpr double ClimbingStride = 0.86;
	/** The hips come round the bends of the floor, at the ramp's foot and its hinge, over this far to each side of them (cm). */
	constexpr double HipsRound = 50.0;
	/** On the ramp they are this much lower (cm): the leg behind stands lower than the body. The body leans into it from the hips and from the back (degrees). */
	constexpr double HipsSink = 4.5;
	constexpr double HipsInto = 3.0;
	constexpr double BackInto = 4.0;

	/** The edge over the opening, where the shut ramp's lip lies: they duck under it, from this far before it to this far behind it (cm), the back and the head this far down (degrees), each as much as they think it takes. */
	constexpr double DuckFrom = 170.0;
	constexpr double DownBy = 55.0;
	constexpr double UpFrom = 5.0;
	constexpr double UpBy = 130.0;
	const FVector2f DucksBack(8.f, 17.f);
	constexpr double DucksHead = 0.55;

	/** Some let a hand run along the cable under the hold's roof (Tools/DropHold.py, CABLE): from this far past the hinge on, up and down again within so far, down before they turn to their seat (cm). */
	constexpr double CableFrom = 30.0;
	constexpr double CableUpWithin = 85.0;
	constexpr double CableUntil = 175.0;
	/** The hand has let go before the bracket half way along (BRACKETS there): from this place of the body on (cm). */
	constexpr double CableAtMost = -71.0;
	/** Out from the way they walk, ahead of them and over the floor: the wrist, a hand's length under the cable. */
	const FVector UnderCable(21.5, 16.0, 188.0);

	/** Whoever has a long way in looks about on it, once, within this far (cm), to one side or the other and up (degrees). */
	constexpr double LooksWithin = 90.0;
	constexpr double LooksFor = 200.0;
	const FVector2f LooksAside(16.f, 34.f);
	const FVector2f LooksUp(-4.f, 14.f);

	double GetRampRise()
	{
		static const double Rise = FMath::Tan(FMath::DegreesToRadians(IronveilDeparture::RampGroundAngle));
		return Rise;
	}

	double GetRampFoot()
	{
		static const double Foot = IronveilDeparture::RampHinge - IronveilDeparture::RampLength * FMath::Cos(FMath::DegreesToRadians(IronveilDeparture::RampGroundAngle));
		return Foot;
	}

	/** Where the walk begins. */
	constexpr double WalkBegins = IronveilDeparture::RampHinge - WalkBefore;

	const FTransform& GetOnStand()
	{
		static const FTransform Place(FRotator(0.0, IronveilDeparture::StandYaw, 0.0), IronveilDeparture::ToWorld(IronveilDeparture::Stand, IronveilDeparture::StandsAt));
		return Place;
	}

	double GetSeatAlong(int32 Seat) { return IronveilDeparture::SeatInAircraft(Seat).GetLocation().X; }

	/** 0, from Comes.X to Comes.Y up to 1, and from Goes.X to Goes.Y down again. */
	double GetSpell(double Along, const FVector2D& Comes, const FVector2D& Goes)
	{
		return FMath::SmoothStep(Comes.X, Comes.Y, Along) * (1.0 - FMath::SmoothStep(Goes.X, Goes.Y, Along));
	}

	/** One bend of the floor, so far behind: how much higher than the floor the hips are for coming round it evenly, as a share of the rise. */
	double GetRound(double Behind)
	{
		return FMath::Square(FMath::Max(HipsRound - FMath::Abs(Behind), 0.0)) / (4.0 * HipsRound);
	}

	/** And how much of the new slope is under them. */
	double GetPast(double Behind)
	{
		return FMath::Clamp((Behind + HipsRound) / (2.0 * HipsRound), 0.0, 1.0);
	}
}

double IronveilBoardingSteps::GetAlong(const FVector& Place)
{
	return GetOnStand().InverseTransformPositionNoScale(Place).X;
}

double IronveilBoardingSteps::GetFloor(double Along)
{
	return -GetRampRise() * (FMath::Clamp(IronveilDeparture::RampHinge - Along, 0.0, IronveilDeparture::RampHinge - GetRampFoot()));
}

float IronveilBoardingSteps::GetWalkShare(double Along)
{
	return static_cast<float>(FMath::SmoothStep(0.0, WalkWithin, Along - WalkBegins));
}

float IronveilBoardingSteps::GetWalkPhase(int32 Seat, double Along)
{
	// The nose is to the left of those who sit along the left wall, on the even seats.
	const double Foot = Seat % 2 == 0 ? 0.0 : 0.5;
	return static_cast<float>(Foot + (Along - (GetSeatAlong(Seat) - IronveilSitting::LastStrideFrom)) / IronveilSitting::WalkStride);
}

float IronveilBoardingSteps::GetStride(double Along)
{
	// Whole again for the walk.
	const FVector2D Shortens(GetRampFoot() - 20.0, GetRampFoot() + 80.0);
	const FVector2D Lengthens(WalkBegins - 100.0, WalkBegins);
	return static_cast<float>(1.0 - (1.0 - ClimbingStride) * GetSpell(Along, Shortens, Lengthens));
}

IronveilBoardingSteps::FRun IronveilBoardingSteps::TimeRun(const FIronveilBoarder& Boarder, double Seconds, float Phase, bool bSetsOff, TFunctionRef<float(float)> GetCadence)
{
	FIronveilBoarderPose Pose = IronveilDeparture::BoarderAt(Boarder, Seconds);
	double Along = GetAlong(Pose.Feet);
	// The cycles from now to where the walk begins.
	double Cycles = 0.0;
	for (double Ahead = LookStep; Along < WalkBegins && Ahead < LookAhead; Ahead += LookStep)
	{
		const FIronveilBoarderPose Next = IronveilDeparture::BoarderAt(Boarder, Seconds + Ahead);
		const double NextAlong = GetAlong(Next.Feet);
		const double Share = NextAlong > WalkBegins ? (WalkBegins - Along) / (NextAlong - Along) : 1.0;
		Cycles += Share * LookStep * GetCadence(static_cast<float>((Pose.Velocity.Size2D() + Next.Velocity.Size2D()) * 0.5)) / GetStride((Along + NextAlong) * 0.5);
		Pose = Next;
		Along = NextAlong;
	}
	FRun Run;
	Run.Phase = Phase;
	if (Cycles > UE_KINDA_SMALL_NUMBER)
	{
		const float Meets = GetWalkPhase(Boarder.Seat, WalkBegins) - RunAhead;
		float Off = FMath::Wrap(Meets - Phase - static_cast<float>(Cycles), -0.5f, 0.5f);
		if (bSetsOff && FMath::Abs(Off) > 0.25f)
		{
			Run.Phase = FMath::Frac(Phase + 0.5f);
			Off -= 0.5f * FMath::Sign(Off);
		}
		Run.Haste = FMath::Clamp(static_cast<float>((Cycles + Off) / Cycles), 1.f / MostHaste, MostHaste);
	}
	return Run;
}

FIronveilBodyTouch IronveilBoardingSteps::GetTouch(int32 Seat, const FTransform& Body)
{
	const double Along = GetAlong(Body.GetLocation());
	const double Hinge = IronveilDeparture::RampHinge;
	const double SeatAlong = GetSeatAlong(Seat);
	FIronveilBodyTouch Touch;
	Touch.bOff = Along < GetRampFoot() - DuckFrom;
	if (Touch.bOff)
	{
		return Touch;
	}
	Touch.bAboard = true;
	Touch.Along = Along;
	Touch.Nose = Body.InverseTransformVectorNoScale(GetOnStand().GetUnitAxis(EAxis::X));
	Touch.Up = Body.InverseTransformVectorNoScale(FVector::UpVector);
	Touch.Stride = GetStride(Along);
	const double Climbs = GetPast(Along - GetRampFoot()) - GetPast(Along - Hinge);
	Touch.HipsUp = static_cast<float>(GetRampRise() * (GetRound(Along - GetRampFoot()) - GetRound(Along - Hinge)) - HipsSink * Climbs);
	Touch.Hips = FVector(0.0, HipsInto * Climbs, 0.0);

	FRandomStream Own(Seat * 6151 + 29);
	// The first draws of seeds in a row are in a row as well.
	Own.GetUnsignedInt();
	const double Edge = Hinge - IronveilDeparture::RampLength * FMath::Cos(FMath::DegreesToRadians(IronveilDeparture::RampShutAngle));
	const double Ducks = Own.FRandRange(DucksBack.X, DucksBack.Y) * GetSpell(Along, { Edge - DuckFrom, Edge - DownBy }, { Edge + UpFrom, Edge + UpBy });
	const double Looks = Own.FRand();
	const double LooksFrom = FMath::Lerp(Hinge, SeatAlong - CableUntil - LooksFor, Looks);
	const double LooksNow = LooksFrom < Hinge ? 0.0 : GetSpell(Along, { LooksFrom, LooksFrom + LooksWithin }, { LooksFrom + LooksFor - LooksWithin, LooksFrom + LooksFor });
	const double Aside = Own.FRandRange(LooksAside.X, LooksAside.Y) * (Own.FRand() < 0.5f ? -1.0 : 1.0);
	Touch.Chest = FVector(0.15 * Aside * LooksNow, BackInto * Climbs + Ducks, 0.0);
	Touch.Head = FVector(Aside * LooksNow, Ducks * DucksHead - Own.FRandRange(LooksUp.X, LooksUp.Y) * LooksNow, 0.0);

	// One in three of those who go far in.
	const FVector2D CableComes(Hinge + CableFrom, Hinge + CableFrom + CableUpWithin);
	const double LetsGo = FMath::Min(SeatAlong - CableUntil - CableUpWithin, CableAtMost);
	const FVector2D CableGoes(LetsGo, LetsGo + CableUpWithin);
	if (Seat % 3 == 1 && CableComes.Y + CableUpWithin < CableGoes.X)
	{
		// Their wall is to the left of those who sit along the left one.
		const bool bLeft = Seat % 2 == 0;
		const FVector ToWall(bLeft ? 1.0 : -1.0, 1.0, 1.0);
		FIronveilBodyTouch::FHand& Hand = bLeft ? Touch.LeftHand : Touch.RightHand;
		Hand.Share = static_cast<float>(GetSpell(Along, CableComes, CableGoes));
		Hand.Wrist = UnderCable * ToWall;
		Hand.Arc = FVector(10.0, 22.0, 0.0) * ToWall;
		Hand.Elbow = FVector(16.0, 34.0, -22.0) * ToWall;
		Hand.Fingers = FVector(-0.30, 0.12, 0.95) * ToWall;
		Hand.Thumb = FVector(0.0, -0.98, 0.16);
		Hand.Shoulder = 17.f;
		Hand.Grip = 0.42f;
		// The other side gives a little.
		Touch.Chest.Z += -3.0 * ToWall.X * Hand.Share;
	}
	return Touch;
}

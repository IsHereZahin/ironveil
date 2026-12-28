#include "Drop/IronveilDropPilot.h"

#include "Characters/IronveilCharacter.h"
#include "Characters/IronveilCharacterMovementComponent.h"
#include "Drop/IronveilDropTuning.h"
#include "Drop/IronveilFlight.h"
#include "EngineUtils.h"

namespace
{
	/** Nearer the spot than this (cm) the body only has to come down. */
	constexpr double OverTheSpot = 800.0;
	/** Diving starts once the spot is this much nearer than the body could still reach. */
	constexpr double DiveReserve = 0.6;
	/** With the spot farther round than this (degrees) the canopy is turned toward it: pulled straight back it only brakes. */
	constexpr double TurnFirst = 90.0;

	/** Out of the plane no sooner than this after whoever went before (seconds): 14 m of its way, and never two in one lump. */
	constexpr double JumpsApart = 0.35;
	/** The last of them begin to leave this long before the door shuts, so that all have had their turn when it does. */
	constexpr double LastTurns = 2.5;

	/**
	 * A way that would pass a player nearer than this (cm) is bent aside, the more the nearer it would be: what is left is
	 * about 15 m. Looked for so far ahead (seconds), and no longer once they have passed by this much up or down (cm).
	 */
	constexpr double KeepClear = 2500.0;
	constexpr double KeepClearAhead = 4.0;
	constexpr double PassedBy = 1000.0;
	/** Passing right at the player, the way aside counts this many times the way to the spot. */
	constexpr double KeepClearPush = 5.0;
	/** Less of it than this is no reason to change anything. */
	constexpr double GivesWay = 0.02;
	/** Out of the plane it only falls for so long (seconds): steering at once it flew off sideways beside the hull, at the height of the ramp. */
	constexpr double ClearOfTail = 0.5;

	bool IsComingDown(EIronveilDropStage Stage)
	{
		return Stage == EIronveilDropStage::FreeFall || Stage == EIronveilDropStage::Canopy;
	}

	/** The way out of the players' way, from none to KeepClearPush for each of them. */
	FVector GetWayAside(const AIronveilCharacter& Character)
	{
		FVector Aside = FVector::ZeroVector;
		for (TActorIterator<AIronveilCharacter> It(Character.GetWorld()); It; ++It)
		{
			if (*It == &Character || !It->IsPlayerControlled() || !It->IsAlive() || !IsComingDown(It->GetDropStage()))
			{
				continue;
			}
			const FVector Apart = Character.GetActorLocation() - It->GetActorLocation();
			const FVector Closing = Character.GetVelocity() - It->GetVelocity();
			double Until = 0.0;
			if (Apart.Z * Closing.Z < 0.0)
			{
				// Until they are at one height.
				Until = FMath::Min(-Apart.Z / Closing.Z, KeepClearAhead);
			}
			else if (FMath::Abs(Apart.Z) > PassedBy)
			{
				continue;
			}
			const FVector2D Level(Apart);
			const FVector2D Speed(Closing);
			const double Nearest = FMath::Clamp(-(Level | Speed) / FMath::Max(Speed.SizeSquared(), 1.0), 0.0, Until);
			const FVector2D Passes = Level + Speed * Nearest;
			const double Distance = Passes.Size();
			if (Distance < KeepClear)
			{
				// Right through the player there is no side to choose: to the right of their way.
				const FVector Out = Distance > 50.0 ? FVector(Passes / Distance, 0.0) : FVector::CrossProduct(FVector::UpVector, It->GetVelocity().GetSafeNormal2D());
				Aside += Out * (KeepClearPush * (1.0 - Distance / KeepClear));
			}
		}
		return Aside;
	}

	double Ratio(const FIronveilDropSpeed& Speed)
	{
		return Speed.Forward / FMath::Max(Speed.Down, 1.f);
	}
}

void FIronveilDropPilot::Plan(const FVector& InSpot, float InSpreadSeconds)
{
	Spot = InSpot;
	SpreadSeconds = InSpreadSeconds;
	bButtonDown = false;
	LastStage = EIronveilDropStage::None;
}

void FIronveilDropPilot::SetButton(AIronveilCharacter& Character, bool bDown)
{
	if (bDown != bButtonDown)
	{
		bButtonDown = bDown;
		bDown ? Character.Jump() : Character.StopJumping();
	}
}

bool FIronveilDropPilot::TakeRamp(AIronveilCharacter& Character, const FIronveilFlight& Flight, double ServerTime) const
{
	double LastOut = TNumericLimits<double>::Max();
	float LastSide = 0.f;
	for (TActorIterator<AIronveilCharacter> It(Character.GetWorld()); It; ++It)
	{
		const UIronveilCharacterMovementComponent* Other = *It == &Character ? nullptr : It->GetIronveilMovement();
		if (!Other)
		{
			continue;
		}
		if (Other->GetDropStage() == EIronveilDropStage::Aboard)
		{
			if (It->bPressedJump && It->IsAlive())
			{
				// Pressed in this very frame, and moved after us.
				return false;
			}
		}
		else if (const double Out = Other->GetSecondsOut(ServerTime); Out < LastOut)
		{
			LastOut = Out;
			LastSide = Other->GetRampSide();
		}
	}
	if (LastOut < JumpsApart)
	{
		return false;
	}
	const bool bSpotOnTheRight = FVector::CrossProduct(Flight.GetDirection(), Spot - Flight.Start).Z > 0.0;
	const float Side = LastSide != 0.f ? -LastSide : bSpotOnTheRight ? 1.f : -1.f;
	Character.GetIronveilMovement()->LeaveBySide(Side);
	return true;
}

void FIronveilDropPilot::Tick(AIronveilCharacter& Character, const FIronveilFlight& Flight, double ServerTime)
{
	const UIronveilCharacterMovementComponent* Movement = Character.GetIronveilMovement();
	if (!Movement)
	{
		return;
	}
	const UIronveilDropTuning& Tuning = *GetDefault<UIronveilDropTuning>();
	const FVector Location = Character.GetActorLocation();
	const FVector2D ToSpot(Spot - Location);
	const double Distance = ToSpot.Size();
	const FVector Way(ToSpot.GetSafeNormal(), 0.0);
	const double Height = FMath::Max(Location.Z - Spot.Z, 0.0);

	const EIronveilDropStage Stage = Movement->GetDropStage();
	if (Stage != LastStage)
	{
		// A press ends with the stage it began in.
		LastStage = Stage;
		bButtonDown = false;
	}
	switch (Stage)
	{
	case EIronveilDropStage::Aboard:
	{
		const double Opens = Flight.StartTime + Flight.DoorOpens;
		const double JumpTime = FMath::Clamp(Flight.GetTimeNear(Spot) + SpreadSeconds, Opens, FMath::Max(Flight.StartTime + Flight.DoorCloses - LastTurns, Opens));
		SetButton(Character, bButtonDown || (ServerTime >= JumpTime && TakeRamp(Character, Flight, ServerTime)));
		break;
	}
	case EIronveilDropStage::FreeFall:
	{
		if (Movement->GetSecondsOut(ServerTime) < ClearOfTail)
		{
			break;
		}
		const double CanopyReach = Tuning.AutoOpenHeight * Ratio(Tuning.CanopyGlide);
		const double Reach = FMath::Max(Height - Tuning.AutoOpenHeight, 0.0) * Ratio(Tuning.Track) + CanopyReach;
		const bool bTooFar = Distance > Reach && Height < Tuning.HandOpenHeight * 0.95;
		const FVector Aside = GetWayAside(Character);
		if (!Aside.IsNearlyZero(GivesWay))
		{
			// Diving it could hardly steer.
			SetButton(Character, false);
		}
		else if (bTooFar)
		{
			// Only gliding from here gets there: a fresh press opens the canopy.
			SetButton(Character, !bButtonDown);
		}
		else
		{
			SetButton(Character, Distance < CanopyReach * DiveReserve);
		}
		Character.AddMovementInput(((Distance > OverTheSpot ? Way : FVector::ZeroVector) + Aside).GetClampedToMaxSize(1.0));
		break;
	}
	case EIronveilDropStage::Canopy:
	{
		SetButton(Character, Distance < Height * Ratio(Tuning.CanopyFast) * DiveReserve);
		if (const FVector Aside = GetWayAside(Character); !Aside.IsNearlyZero(GivesWay))
		{
			Character.AddMovementInput((Way + Aside).GetClampedToMaxSize(1.0));
			break;
		}
		const FVector Flying = Character.GetVelocity().GetSafeNormal2D();
		if (Distance <= OverTheSpot)
		{
			// Over it: against the flight, which brakes the canopy.
			Character.AddMovementInput(-Flying);
			break;
		}
		const double Off = FMath::RadiansToDegrees(FMath::Atan2(Flying.X * Way.Y - Flying.Y * Way.X, Flying | Way));
		Character.AddMovementInput(FMath::Abs(Off) > TurnFirst ? Flying.RotateAngleAxis(FMath::Sign(Off) * TurnFirst, FVector::UpVector) : Way);
		break;
	}
	default:
		SetButton(Character, false);
		break;
	}
}

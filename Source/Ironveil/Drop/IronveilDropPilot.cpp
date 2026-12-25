#include "Drop/IronveilDropPilot.h"

#include "Characters/IronveilCharacter.h"
#include "Characters/IronveilCharacterMovementComponent.h"
#include "Drop/IronveilDropTuning.h"
#include "Drop/IronveilFlight.h"

namespace
{
	/** Nearer the spot than this (cm) the body only has to come down. */
	constexpr double OverTheSpot = 800.0;
	/** Diving starts once the spot is this much nearer than the body could still reach. */
	constexpr double DiveReserve = 0.6;
	/** With the spot farther round than this (degrees) the canopy is turned toward it: pulled straight back it only brakes. */
	constexpr double TurnFirst = 90.0;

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
		const double JumpTime = FMath::Clamp(Flight.GetTimeNear(Spot) + SpreadSeconds, Flight.StartTime + Flight.DoorOpens, Flight.StartTime + Flight.DoorCloses);
		SetButton(Character, ServerTime >= JumpTime);
		break;
	}
	case EIronveilDropStage::FreeFall:
	{
		const double CanopyReach = Tuning.AutoOpenHeight * Ratio(Tuning.CanopyGlide);
		const double Reach = FMath::Max(Height - Tuning.AutoOpenHeight, 0.0) * Ratio(Tuning.Track) + CanopyReach;
		const bool bTooFar = Distance > Reach && Height < Tuning.HandOpenHeight * 0.95;
		if (bTooFar)
		{
			// Only gliding from here gets there: a fresh press opens the canopy.
			SetButton(Character, !bButtonDown);
		}
		else
		{
			SetButton(Character, Distance < CanopyReach * DiveReserve);
		}
		Character.AddMovementInput(Way, Distance > OverTheSpot ? 1.f : 0.f);
		break;
	}
	case EIronveilDropStage::Canopy:
	{
		SetButton(Character, Distance < Height * Ratio(Tuning.CanopyFast) * DiveReserve);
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

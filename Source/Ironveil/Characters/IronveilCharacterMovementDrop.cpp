// The jump from the plane: UIronveilCharacterMovementComponent's Boarding, Aboard, FreeFall and Canopy modes. How fast the body
// comes down is in Drop/IronveilDropPhysics; here it is moved, opened, landed and kept the same on both sides.
#include "Characters/IronveilCharacterMovementComponent.h"

#include "Characters/IronveilCharacter.h"
#include "Components/CapsuleComponent.h"
#include "Core/IronveilLog.h"
#include "Drop/IronveilDropPhysics.h"
#include "Drop/IronveilDropTuning.h"
#include "Drop/IronveilFlight.h"
#include "Drop/IronveilWayAboard.h"
#include "Engine/World.h"
#include "GameModes/IronveilGameState.h"
#include "World/IronveilMapInfo.h"

namespace
{
	/**
	 * How much earlier than its own clock the server lets a player have jumped: the player's clock runs behind by the
	 * connection's delay, and the move takes as long again to arrive. At the plane's speed this is a few metres.
	 */
	constexpr double JumpMaxLate = 0.6;
	constexpr double JumpMaxEarly = 0.1;
	/** A player still aboard this long after the door shut (gone, or not answering) is put out by the server. */
	constexpr double PutOutGrace = 1.0;
	/** No move from a player's machine for so long: the server moves them itself. The engine does for the first second. */
	constexpr double SilentAfter = 1.5;
	/** The door is a ramp at the back: the body starts this far behind the plane's middle and under it, clear of its tail. */
	constexpr float DoorBehindPlane = 1700.f;
	constexpr float DoorBelowPlane = 400.f;
	/**
	 * Leaving by one side of the ramp (LeaveBySide): this far off its middle, a shoulder's breadth inside its edge, and at
	 * this speed (cm/s) farther out, which the air takes up within a second: they stay behind the ramp till they have fallen
	 * clear of it.
	 */
	constexpr double RampSideAt = 70.0;
	constexpr double RampSideStep = 100.0;
	/** Sent aboard, a body that stood somewhere else here than on the server comes on to its way as it runs; farther off, it is put there. */
	constexpr double JoinWayWithin = 400.0;
	/** Up or down it does so at once. */
	constexpr double SettleSeconds = 0.25;

	/**
	 * The capsule comes down along a rock's face with the legs, which hang out of it, in the rock. Under its canopy a body no
	 * higher than this over the ground is therefore put aside from every steep face within so far of its capsule (cm), as fast
	 * as this right at it (cm/s): looked for as high over the feet, so many ways round.
	 */
	constexpr float SteepsUnder = 400.f;
	constexpr float SteepsWithin = 45.f;
	constexpr float SteepsSpeed = 250.f;
	constexpr float SteepsOverFeet = 15.f;
	constexpr int32 SteepsWays = 8;

	const FIronveilFlight* FindFlight(const UWorld* World)
	{
		const AIronveilGameState* State = World ? World->GetGameState<AIronveilGameState>() : nullptr;
		return State && State->GetFlight().IsSet() ? &State->GetFlight() : nullptr;
	}

	IronveilDropPhysics::FBorder MakeBorder(const AIronveilMapInfo* Info)
	{
		IronveilDropPhysics::FBorder Border;
		if (Info)
		{
			Border.Land = Info->GetPlayBox();
		}
		return Border;
	}
}

EIronveilDropStage UIronveilCharacterMovementComponent::GetDropStage() const
{
	if (MovementMode != MOVE_Custom)
	{
		return EIronveilDropStage::None;
	}
	switch (CustomMovementMode)
	{
	case CustomMoveBoarding: return EIronveilDropStage::Boarding;
	case CustomMoveAboard:   return EIronveilDropStage::Aboard;
	case CustomMoveFreeFall: return EIronveilDropStage::FreeFall;
	case CustomMoveCanopy:   return EIronveilDropStage::Canopy;
	default:                 return EIronveilDropStage::None;
	}
}

void UIronveilCharacterMovementComponent::BoardPlane()
{
	Drop = FDropState();
	SetMovementMode(MOVE_Custom, CustomMoveAboard);
}

void UIronveilCharacterMovementComponent::GoAboard()
{
	bWantsToSprint = false;
	bIsAiming = false;
	bWantsToProne = false;
	bWantsToCrouch = false;
	JumpAskLeft = 0.f;
	SetMovementMode(MOVE_Custom, CustomMoveBoarding);
}

void UIronveilCharacterMovementComponent::PhysBoarding()
{
	const AIronveilCharacter* Owner = Cast<AIronveilCharacter>(CharacterOwner);
	const AIronveilGameState* State = GetWorld()->GetGameState<AIronveilGameState>();
	if (!Owner || !State || !State->GetDeparture().IsSet() || !Owner->GetBoarder().IsSet())
	{
		return;
	}
	const double Seconds = State->GetDepartureSeconds();
	if (Seconds >= IronveilDropClock::Ends && Owner->IsLocallyControlled() && FindFlight(GetWorld()))
	{
		// Over the land now, by the same clock as the picture: the server's word would be a moment late.
		BoardPlane();
		PhysAboard(0.f);
		return;
	}
	BoardingPose = FIronveilWayAboard(State->GetDeparture(), Owner->GetBoarder()).At(FMath::Min(Seconds, IronveilDropClock::Ends));
	Velocity = BoardingPose.Velocity;
	// The capsule's own size: with its collision off, as here, the actor's simple collision height is 0.
	const FVector Stands = BoardingPose.Feet + FVector(0.f, 0.f, Owner->GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
	if (!BoardingOffset.IsSet())
	{
		FVector Off = UpdatedComponent->GetComponentLocation() - Stands;
		if (Owner->GetLocalRole() == ROLE_SimulatedProxy)
		{
			// Another machine's player is drawn a little behind the capsule, by the engine's smoothing: from there.
			Off += Owner->GetMesh()->GetComponentLocation() - UpdatedComponent->GetComponentTransform().TransformPositionNoScale(Owner->GetBaseTranslationOffset());
		}
		BoardingOffset = BoardingPose.bAboard || Off.SizeSquared() > FMath::Square(JoinWayWithin) ? FVector::ZeroVector : Off;
	}
	// Along the run, where nobody sees it: whoever stands and waits for their turn does not slide.
	const double Aside = 1.0 - FMath::SmoothStep(0.0, 1.0, static_cast<double>(BoardingPose.RunDone));
	const double Up = 1.0 - FMath::SmoothStep(0.0, SettleSeconds, GetWorld()->GetTimeSeconds() - BoardingSince);
	UpdatedComponent->SetWorldLocation(Stands + BoardingOffset.GetValue() * FVector(Aside, Aside, Up), /*bSweep*/ false, nullptr, ETeleportType::TeleportPhysics);
}

void UIronveilCharacterMovementComponent::CarryRemotePlayer(float DeltaTime)
{
	const EIronveilDropStage Stage = GetDropStage();
	if (Stage == EIronveilDropStage::None || !CharacterOwner || CharacterOwner->GetLocalRole() != ROLE_Authority
		|| CharacterOwner->GetRemoteRole() != ROLE_AutonomousProxy || CharacterOwner->IsLocallyControlled())
	{
		return;
	}
	if (Stage == EIronveilDropStage::Boarding)
	{
		PhysBoarding();
		return;
	}
	// Left alone, whoever sends nothing would stay in the plane or hang in the air for as long as they are connected, alive
	// and out of everybody's reach, and the match with them.
	if (GetWorld()->GetTimeSeconds() - GetPredictionData_Server_Character()->ServerTimeStampLastServerMove > SilentAfter)
	{
		Acceleration = FVector::ZeroVector;
		ForcePositionUpdate(DeltaTime);
	}
}

bool UIronveilCharacterMovementComponent::MayJumpFromPlane() const
{
	const FIronveilFlight* Flight = GetDropStage() == EIronveilDropStage::Aboard ? FindFlight(GetWorld()) : nullptr;
	return Flight && Flight->IsDoorOpen(GetWorld()->GetGameState()->GetServerWorldTimeSeconds());
}

float UIronveilCharacterMovementComponent::GetHeightAboveGround() const
{
	if (!UpdatedComponent || !CharacterOwner)
	{
		return NothingBelow;
	}
	// What the eye sees below, so roofs count and the unseen walls at the map's edge do not.
	const FVector Feet = UpdatedComponent->GetComponentLocation() - FVector(0.f, 0.f, CharacterOwner->GetSimpleCollisionHalfHeight());
	FCollisionQueryParams Params(SCENE_QUERY_STAT(IronveilDropHeight), /*bTraceComplex*/ false, CharacterOwner);
	FHitResult Hit;
	return GetWorld()->LineTraceSingleByChannel(Hit, Feet, Feet - FVector(0.f, 0.f, NothingBelow), ECC_Visibility, Params) ? static_cast<float>(Hit.Distance) : NothingBelow;
}

bool UIronveilCharacterMovementComponent::IsSteeringOverBorder() const
{
	const EIronveilDropStage Stage = GetDropStage();
	return UpdatedComponent && (Stage == EIronveilDropStage::FreeFall || Stage == EIronveilDropStage::Canopy)
		&& IronveilDropPhysics::IsSteeringOut(UpdatedComponent->GetComponentLocation(), GetDropStick(), MakeBorder(GetMapInfo()));
}

FBox2D UIronveilCharacterMovementComponent::GetLand() const
{
	return MakeBorder(GetMapInfo()).Land;
}

FVector2D UIronveilCharacterMovementComponent::GetDropStick() const
{
	return FVector2D(Acceleration) / FMath::Max(GetMaxAcceleration(), 1.f);
}

bool UIronveilCharacterMovementComponent::LeavePlane(bool bReplayingMoves, float DeltaTime)
{
	const FIronveilFlight* Flight = FindFlight(GetWorld());
	if (!Flight || !UpdatedComponent)
	{
		return false;
	}
	if (!bReplayingMoves)
	{
		const double Now = GetWorld()->GetGameState()->GetServerWorldTimeSeconds();
		double JumpTime = Now;
		if (CharacterOwner->GetLocalRole() == ROLE_Authority && !CharacterOwner->IsLocallyControlled())
		{
			// Where the player's own machine had the plane when they jumped, as long as it is a time that could be: the
			// two clocks never quite agree, and the difference would be a pull back of metres.
			if (const FCharacterNetworkMoveData* Move = GetCurrentNetworkMoveData())
			{
				const FVector Door = Move->Location + Flight->GetVelocity().GetSafeNormal2D() * DoorBehindPlane;
				JumpTime = FMath::Clamp(Flight->GetTimeNear(Door) - DeltaTime, Now - JumpMaxLate, Now + JumpMaxEarly);
			}
		}
		if (JumpTime < Flight->StartTime + Flight->DoorOpens - JumpMaxLate)
		{
			return false;
		}
		JumpTime = FMath::Clamp(JumpTime, Flight->StartTime + Flight->DoorOpens, Flight->StartTime + Flight->DoorCloses);
		Drop.LeftAt = Flight->GetLocation(JumpTime) - Flight->GetVelocity().GetSafeNormal2D() * DoorBehindPlane - FVector(0.f, 0.f, DoorBelowPlane);
	}
	// Never a player's own jump: it goes where and when they made it.
	const FVector Aside = CharacterOwner->IsPlayerControlled() ? FVector::ZeroVector : FVector::CrossProduct(FVector::UpVector, Flight->GetDirection()) * RampSide;
	UpdatedComponent->SetWorldLocation(Drop.LeftAt + Aside * RampSideAt, /*bSweep*/ false, nullptr, ETeleportType::TeleportPhysics);
	Velocity = Flight->GetVelocity() + Aside * RampSideStep;
	Drop.bHeld = true;
	Drop.bSpent = true;
	SetMovementMode(MOVE_Custom, CustomMoveFreeFall);
	// The engine drops the press with the change of mode, before the owner's move is saved: the server would never hear
	// of the jump. It has done its work and ends with this move (AIronveilCharacter::ClearJumpInput).
	CharacterOwner->bPressedJump = true;
	return true;
}

double UIronveilCharacterMovementComponent::GetSecondsOut(double ServerTime) const
{
	const FIronveilFlight* Flight = Drop.LeftAt.IsZero() ? nullptr : FindFlight(GetWorld());
	return Flight ? ServerTime - Flight->GetTimeNear(Drop.LeftAt + Flight->GetDirection() * DoorBehindPlane) : TNumericLimits<double>::Max();
}

bool UIronveilCharacterMovementComponent::IsJumpHeldInDrop() const
{
	const EIronveilDropStage Stage = GetDropStage();
	return (Stage == EIronveilDropStage::FreeFall || Stage == EIronveilDropStage::Canopy) && !Drop.bSpent;
}

void UIronveilCharacterMovementComponent::JumpWhenDoorShuts()
{
	if (GetDropStage() != EIronveilDropStage::Aboard || !CharacterOwner || !CharacterOwner->IsLocallyControlled())
	{
		return;
	}
	const FIronveilFlight* Flight = FindFlight(GetWorld());
	if (Flight && Flight->IsOver(GetWorld()->GetGameState()->GetServerWorldTimeSeconds()))
	{
		CharacterOwner->bPressedJump = true;
	}
}

void UIronveilCharacterMovementComponent::PhysAboard(float DeltaTime)
{
	const FIronveilFlight* Flight = FindFlight(GetWorld());
	if (!Flight || !CharacterOwner)
	{
		return;
	}
	const double Now = GetWorld()->GetGameState()->GetServerWorldTimeSeconds();
	const double Shut = Flight->StartTime + Flight->DoorCloses;
	// Whoever is left when the door shuts jumps (JumpWhenDoorShuts). A machine that does not answer is not waited for.
	if (Now >= Shut + PutOutGrace && CharacterOwner->GetLocalRole() == ROLE_Authority && LeavePlane(/*bReplayingMoves*/ false, DeltaTime))
	{
		return;
	}
	Velocity = Flight->GetVelocity();
	UpdatedComponent->SetWorldLocation(Flight->GetLocation(FMath::Min(Now, Shut)), /*bSweep*/ false, nullptr, ETeleportType::TeleportPhysics);
}

FVector UIronveilCharacterMovementComponent::GetSpeedOffSteeps() const
{
	if (CustomMovementMode != CustomMoveCanopy || GetHeightAboveGround() > SteepsUnder)
	{
		return FVector::ZeroVector;
	}
	FCollisionQueryParams Params(SCENE_QUERY_STAT(IronveilDropSteeps), /*bTraceComplex*/ false, CharacterOwner);
	FCollisionResponseParams Response;
	InitCollisionParams(Params, Response);
	const FVector From = UpdatedComponent->GetComponentLocation() - FVector(0.f, 0.f, CharacterOwner->GetSimpleCollisionHalfHeight() - SteepsOverFeet);
	const double Far = CharacterOwner->GetSimpleCollisionRadius() + SteepsWithin;
	FVector2D Aside = FVector2D::ZeroVector;
	for (int32 Way = 0; Way < SteepsWays; ++Way)
	{
		const FVector Out = FRotator(0.0, 360.0 * Way / SteepsWays, 0.0).Vector();
		FHitResult Hit;
		if (GetWorld()->LineTraceSingleByChannel(Hit, From, From + Out * Far, UpdatedComponent->GetCollisionObjectType(), Params, Response) && !Hit.bStartPenetrating && Hit.ImpactNormal.Z < GetWalkableFloorZ())
		{
			Aside += FVector2D(Hit.ImpactNormal).GetSafeNormal() * FMath::Min((Far - Hit.Distance) / SteepsWithin, 1.0);
		}
	}
	return FVector(Aside.GetClampedToMaxSize(1.0) * SteepsSpeed, 0.0);
}

void UIronveilCharacterMovementComponent::PhysDrop(float DeltaTime, int32 Iterations)
{
	if (DeltaTime < MIN_TICK_TIME || !CharacterOwner || !UpdatedComponent)
	{
		return;
	}
	if (CharacterOwner->GetLocalRole() == ROLE_SimulatedProxy)
	{
		// Another machine's player: on at the speed last heard of, until the next word from the server.
		FHitResult ProxyHit;
		SafeMoveUpdatedComponent(Velocity * DeltaTime, UpdatedComponent->GetComponentQuat(), /*bSweep*/ true, ProxyHit);
		return;
	}
	const UIronveilDropTuning& Tuning = *GetDefault<UIronveilDropTuning>();

	// One button: a new press from HandOpenHeight down opens the canopy, a held one takes the body down faster. A press
	// keeps its meaning until it is let go, so nobody opens by diving through that height, or dives by jumping. A press
	// that only dives (SetOnlyDives) never opens; another one that comes while it is still held does.
	const bool bHeld = CharacterOwner->bPressedJump;
	const bool bNewPress = bHeld && !bOnlyDives && (!Drop.bHeld || Drop.bOnlyDives);
	Drop.bHeld = bHeld;
	Drop.bOnlyDives = bHeld && bOnlyDives;
	Drop.bSpent = Drop.bSpent && bHeld;
	if (CustomMovementMode == CustomMoveFreeFall)
	{
		const float Height = GetHeightAboveGround();
		if (Height <= Tuning.AutoOpenHeight || (bNewPress && Height <= Tuning.HandOpenHeight))
		{
			Drop.bSpent = bHeld;
			SetMovementMode(MOVE_Custom, CustomMoveCanopy);
		}
	}

	IronveilDropPhysics::FInput Input;
	Input.Location = UpdatedComponent->GetComponentLocation();
	Input.Velocity = Velocity;
	Input.Stick = GetDropStick();
	Input.bDown = bHeld && !Drop.bSpent;
	const IronveilDropPhysics::FBorder Border = MakeBorder(GetMapInfo());
	Velocity = CustomMovementMode == CustomMoveCanopy
		? IronveilDropPhysics::StepCanopy(Input, Border, DeltaTime)
		: IronveilDropPhysics::StepFreeFall(Input, Border, DeltaTime);

	if (const FVector Aside = GetSpeedOffSteeps(); !Aside.IsZero())
	{
		// Beside the flight, not part of it: the stick and the canopy answer as ever.
		FHitResult Unused;
		SafeMoveUpdatedComponent(Aside * DeltaTime, UpdatedComponent->GetComponentQuat(), /*bSweep*/ true, Unused);
	}

	FHitResult Hit(1.f);
	const FVector Move = Velocity * DeltaTime;
	SafeMoveUpdatedComponent(Move, UpdatedComponent->GetComponentQuat(), /*bSweep*/ true, Hit);
	if (!Hit.IsValidBlockingHit())
	{
		return;
	}
	if (IsValidLandingSpot(UpdatedComponent->GetComponentLocation(), Hit))
	{
		// The engine lands a falling body, and the height of a fall is counted from where it began: here, so nobody is hurt.
		Velocity.Z = 0.f;
		SetMovementMode(MOVE_Falling);
		ProcessLanded(Hit, DeltaTime * (1.f - Hit.Time), Iterations);
		return;
	}
	// A wall, a trunk, a steep roof: along it and on down.
	HandleImpact(Hit, DeltaTime, Move);
	SlideAlongSurface(Move, 1.f - Hit.Time, Hit.Normal, Hit, /*bHandleImpact*/ true);
	Velocity = FVector::VectorPlaneProject(Velocity, Hit.Normal);
}

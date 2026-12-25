// The jump from the plane: UIronveilCharacterMovementComponent's Aboard, FreeFall and Canopy modes. How fast the body
// comes down is in Drop/IronveilDropPhysics; here it is moved, opened, landed and kept the same on both sides.
#include "Characters/IronveilCharacterMovementComponent.h"

#include "Characters/IronveilCharacter.h"
#include "Core/IronveilLog.h"
#include "Drop/IronveilDropPhysics.h"
#include "Drop/IronveilDropTuning.h"
#include "Drop/IronveilFlight.h"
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
	/** The door is a ramp at the back: the body starts this far behind the plane's middle and under it, clear of its tail. */
	constexpr float DoorBehindPlane = 1700.f;
	constexpr float DoorBelowPlane = 400.f;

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
			Border.Land = FBox2D(Info->WorldMin, Info->WorldMin + FVector2D(Info->WorldSize));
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
	UpdatedComponent->SetWorldLocation(Drop.LeftAt, /*bSweep*/ false, nullptr, ETeleportType::TeleportPhysics);
	Velocity = Flight->GetVelocity();
	Drop.bHeld = true;
	Drop.bSpent = true;
	SetMovementMode(MOVE_Custom, CustomMoveFreeFall);
	// The engine drops the press with the change of mode, before the owner's move is saved: the server would never hear
	// of the jump. It has done its work and ends with this move (AIronveilCharacter::ClearJumpInput).
	CharacterOwner->bPressedJump = true;
	return true;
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
	// keeps its meaning until it is let go, so nobody opens by diving through that height, or dives by jumping.
	const bool bHeld = CharacterOwner->bPressedJump;
	const bool bNewPress = bHeld && !Drop.bHeld;
	Drop.bHeld = bHeld;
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

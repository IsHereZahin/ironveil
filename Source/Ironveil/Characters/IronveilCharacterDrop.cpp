// The jump from the plane: what AIronveilCharacter shows of it. How the body moves is in IronveilCharacterMovementDrop.cpp.
#include "Characters/IronveilCharacter.h"

#include "Animation/AnimInstance.h"
#include "Camera/CameraComponent.h"
#include "Characters/IronveilCharacterMovementComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Core/IronveilLog.h"
#include "Drop/IronveilCanopyComponent.h"
#include "Drop/IronveilDropAir.h"
#include "Engine/World.h"
#include "GameFramework/SpringArmComponent.h"
#include "GameModes/IronveilGameState.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundBase.h"
#include "UObject/SoftObjectPath.h"
#include "Weapons/EquipmentComponent.h"

namespace
{
	/** Where the shoulder camera stands, and how much wider than usual it sees. */
	struct FDropCamera
	{
		float Arm;
		FVector Offset;
		float Wider;
		/** How quickly it gets there (per second). */
		float Rate;
	};
	/** Round the plane, the land in view under it. */
	constexpr float AboardArm = 3000.f;
	/** Out of the door the view goes to this far behind the body at once: from round the plane it would pass through it. */
	constexpr float LeavingArm = 900.f;
	/** Level behind the body for this long, the plane going on over it; then down to the land. */
	constexpr float LeavingSeconds = 0.5f;
	constexpr float LeavingLook = -8.f;
	/** From the ramp's edge to where the fall begins (ahead with the plane, and up), and how long the body takes over it. */
	const FVector2D FromRamp(620.0, 250.0);
	constexpr float FromRampSeconds = 0.55f;
	/** Close behind the falling body, a little over it. */
	constexpr float FallArm = 420.f;
	constexpr float FallRise = 60.f;
	constexpr float DiveWider = 6.f;
	/** Back until the whole canopy is in the picture, its wearer in the middle and the ground past them. */
	constexpr float CanopyArm = 900.f;
	constexpr float CanopyRise = 150.f;
	/** Closer over the last metres (from and to these heights): among the trees there is no room behind, and the landing is near by then. */
	constexpr float CanopyArmLow = 480.f;
	constexpr float CanopyRiseLow = 90.f;
	const FVector2f CanopyLowers(400.f, 1600.f);
	/** The canopy's pull as it fills: the view sinks this far with the body and comes back. */
	constexpr float Jolt = 40.f;
	constexpr float JoltFrom = 0.25f;
	constexpr float JoltSeconds = 0.4f;
	/** From the landing until the view is the shoulder's again. The stick and the weapon do not wait for it. */
	constexpr float LandedSeconds = 0.5f;

	/**
	 * Where the view turns of itself as a stage begins (degrees down): the land under the plane, the spot to fall on, the
	 * place to land, the way ahead. The first touch of the view stops it: it is an offer, never a pull.
	 */
	constexpr float AboardLook = -22.f;
	constexpr float FallLook = -42.f;
	/** Steeper than the body dives, or all that is seen of it is its soles. */
	constexpr float DiveLook = -56.f;
	constexpr float CanopyLook = -28.f;
	constexpr float LandedLook = -6.f;
	constexpr float LookRate = 5.f;

	/**
	 * Under the canopy the stick held to a side turns: the canopy flies up to this far off the view, which comes round after
	 * it, so the turn goes on for as long as it is held. Flying where the stick pointed, square to the view, the wing hung
	 * between the eyes and its wearer, and the stick thrown over from one side to the other pulled the brakes (2026-12-25).
	 * How far the stick is from straight ahead against how far off the view it flies, and from where on it brakes (degrees).
	 */
	const FVector2f SteerStick(10.f, 90.f);
	const FVector2f SteerTurns(0.f, 55.f);
	constexpr float SteerBrakes = 125.f;

	/**
	 * A view left alone this long comes round after the flight, the faster the farther off it is; with the stick let go from
	 * the first of these angles until the second (degrees).
	 */
	constexpr float FollowAfter = 0.8f;
	constexpr float FollowTurnRate = 45.f;
	constexpr float FollowShare = 0.9f;
	const FVector2f FollowFree(50.f, 15.f);
	constexpr float FollowHeld = 4.f;

	/** Falling faster than this is a dive. */
	constexpr float DiveSpeed = 4200.f;

	/** The drawn body leans into where it steers: nose down with the way it makes over the ground, a shoulder down in a turn. */
	const FVector2f TrackSpeeds(400.f, 2600.f);
	const FVector2f TrackTilts(0.f, 22.f);
	constexpr float BankPerTurn = 0.16f;
	constexpr float MaxBank = 24.f;
	constexpr float BodyLeanRate = 5.f;
	/** Falling back against its view: chest up, from and until this far round (degrees), once it moves at all. */
	constexpr float FlareTilt = 25.f;
	const FVector2f FlareDegrees(115.f, 95.f);
	constexpr float FlareSpeed = 250.f;
	/** Hanging, it swings out with its canopy, half as far. */
	constexpr float HangShare = 0.45f;

	void PlayDropSound(const AActor& Player, const TCHAR* Name)
	{
		if (USoundBase* const Sound = Cast<USoundBase>(FSoftObjectPath(FString::Printf(TEXT("/Game/Items/Sounds/%s.%s"), Name, Name)).TryLoad()))
		{
			UGameplayStatics::PlaySoundAtLocation(&Player, Sound, Player.GetActorLocation());
		}
	}

	/** A player high up is a speck to look at from the ground, but must be there to look at. */
	constexpr float AirNetCullDistance = 100000.f;
}

EIronveilDropStage AIronveilCharacter::GetDropStage() const
{
	const UIronveilCharacterMovementComponent* Movement = GetIronveilMovement();
	return Movement ? Movement->GetDropStage() : EIronveilDropStage::None;
}

void AIronveilCharacter::BoardPlane()
{
	if (!HasAuthority())
	{
		return;
	}
	bStartsAboard = true;
	Equipment->HolsterActiveWeapon();
	if (UIronveilCharacterMovementComponent* Movement = GetIronveilMovement())
	{
		Movement->BoardPlane();
	}
}

void AIronveilCharacter::OnRep_StartsAboard()
{
	BoardIfStartingAboard();
}

void AIronveilCharacter::Restart()
{
	Super::Restart();
	// The engine puts every body on its feet when its player takes it, on the owner's machine after the server's.
	BoardIfStartingAboard();
}

void AIronveilCharacter::BoardIfStartingAboard()
{
	UIronveilCharacterMovementComponent* Movement = GetIronveilMovement();
	if (bStartsAboard && Movement && !HasAuthority() && Movement->GetDropState().LeftAt.IsZero())
	{
		Movement->BoardPlane();
	}
}

void AIronveilCharacter::ClearJumpInput(float DeltaTime)
{
	const UIronveilCharacterMovementComponent* Movement = GetIronveilMovement();
	if (!Movement || !Movement->IsJumpHeldInDrop())
	{
		Super::ClearJumpInput(DeltaTime);
	}
}

void AIronveilCharacter::HandleDropStageChanged()
{
	const EIronveilDropStage Stage = GetDropStage();
	if (Stage == ShownDropStage)
	{
		return;
	}
	const EIronveilDropStage Before = ShownDropStage;
	ShownDropStage = Stage;
	DropStageFor = 0.f;
	bOffTheRamp = Before == EIronveilDropStage::Aboard && Stage == EIronveilDropStage::FreeFall;

	// Aboard nobody is seen, hit or bumped into; in the air players pass through one another.
	const bool bAboard = Stage == EIronveilDropStage::Aboard;
	const bool bDown = Stage == EIronveilDropStage::None;
	SetActorEnableCollision(!bAboard);
	if (IsAlive())
	{
		GetCapsuleComponent()->SetCollisionResponseToChannel(ECC_Pawn, bDown ? ECR_Block : ECR_Ignore);
	}
	if (HasAuthority())
	{
		SetNetCullDistanceSquared(bDown ? GetDefault<AIronveilCharacter>(GetClass())->GetNetCullDistanceSquared() : FMath::Square(AirNetCullDistance));
	}

	if (GetNetMode() != NM_DedicatedServer)
	{
		GetMesh()->SetHiddenInGame(bAboard, /*bPropagateToChildren*/ true);
		if (!bDown && !Canopy)
		{
			// Made aboard, long before it is needed.
			Canopy = NewObject<UIronveilCanopyComponent>(this, TEXT("Canopy"), RF_Transient);
			Canopy->HangFrom(GetCapsuleComponent());
			Canopy->RegisterComponent();
		}
		if (Canopy && Stage == EIronveilDropStage::Canopy)
		{
			Canopy->Open(BodyFacing.GetYaw());
			PlayDropSound(*this, TEXT("S_Drop_Open"));
		}
		else if (Canopy)
		{
			Canopy->Fold(GetActorRotation().Yaw);
		}
		if (bDown && (Before == EIronveilDropStage::Canopy || Before == EIronveilDropStage::FreeFall) && IsAlive())
		{
			PlayDropSound(*this, TEXT("S_Drop_Land"));
		}
	}

	if (bDown && Before != EIronveilDropStage::Aboard && IsAlive() && IsLocallyControlled())
	{
		// On the ground: the stick already works, and the hands take the weapon.
		StopJumping();
		Equipment->EquipNextWeapon();
	}
}

bool AIronveilCharacter::UpdateFlare()
{
	const FVector Velocity = GetVelocity();
	const float Off = FMath::Abs(FRotator::NormalizeAxis(static_cast<float>(Velocity.ToOrientationRotator().Yaw - GetActorRotation().Yaw)));
	bFlaring = GetDropStage() == EIronveilDropStage::FreeFall && Velocity.SizeSquared2D() > FMath::Square(FlareSpeed) && Off > (bFlaring ? FlareDegrees.Y : FlareDegrees.X);
	return bFlaring;
}

FQuat AIronveilCharacter::UpdateDropPose(float DeltaSeconds)
{
	DropStageFor += DeltaSeconds;
	if (Canopy)
	{
		Canopy->Follow(DeltaSeconds, BodyFacing.GetYaw(), GetVelocity());
	}
	if (ShownDropStage == EIronveilDropStage::Canopy && IsLocallyControlled() && IsPlayerControlled())
	{
		LandingSpot.Update(*this, DeltaSeconds, GetActorLocation() - FVector(0.f, 0.f, GetCapsuleComponent()->GetScaledCapsuleHalfHeight()), GetVelocity(), GetIronveilMovement()->GetLand());
	}
	else if (LandingSpot.IsShown())
	{
		LandingSpot.Clear();
	}
	if (UAnimInstance* Body = GetMesh()->GetAnimInstance(); Body && IsAlive())
	{
		DropPoses.Update(*Body, ShownDropStage, GetVelocity(), GetUniqueID());
	}
	if (ShownDropStage == EIronveilDropStage::None)
	{
		// Upright at once: the landing's own move carries on from here.
		if (!DropLean.IsZero())
		{
			DropLean = FRotator::ZeroRotator;
			if (GetLocalRole() != ROLE_SimulatedProxy)
			{
				GetMesh()->SetRelativeLocation(GetBaseTranslationOffset());
			}
		}
		return FQuat::Identity;
	}
	FRotator Want = FRotator::ZeroRotator;
	const float Yaw = BodyFacing.GetYaw();
	if (ShownDropStage == EIronveilDropStage::FreeFall && DeltaSeconds > 0.f)
	{
		Want.Pitch = bFlaring ? FlareTilt : -FMath::GetMappedRangeValueClamped(TrackSpeeds, TrackTilts, GetVelocity().Size2D());
		Want.Roll = FMath::Clamp(FRotator::NormalizeAxis(Yaw - DropYaw) / DeltaSeconds * BankPerTurn, -MaxBank, MaxBank);
	}
	else if (Canopy && ShownDropStage == EIronveilDropStage::Canopy)
	{
		Want = Canopy->GetLean() * HangShare;
	}
	DropYaw = Yaw;
	DropLean = FMath::RInterpTo(DropLean, Want, DeltaSeconds, BodyLeanRate);
	const FQuat Tilt = DropLean.Quaternion();
	if (GetLocalRole() != ROLE_SimulatedProxy)
	{
		// Lying down about its middle, not about its feet. Another machine's player is placed by the engine's smoothing.
		const FQuat Turn = GetActorQuat().Inverse() * BodyFacing.GetRotation().Quaternion() * Tilt;
		FVector Place = Turn.RotateVector(GetBaseTranslationOffset());
		if (bOffTheRamp && DropStageFor < FromRampSeconds)
		{
			const float Left = 1.f - FMath::SmoothStep(0.f, FromRampSeconds, DropStageFor);
			const FVector Ahead = GetVelocity().GetSafeNormal2D();
			Place += GetActorQuat().UnrotateVector((Ahead * FromRamp.X + FVector::UpVector * FromRamp.Y) * Left);
		}
		GetMesh()->SetRelativeLocation(Place);
	}
	return Tilt;
}

void AIronveilCharacter::UpdateDropLook(float DeltaSeconds)
{
	if (!Controller)
	{
		return;
	}
	const EIronveilDropStage Stage = GetDropStage();
	FRotator View = Controller->GetControlRotation();
	if (Stage != LookStage)
	{
		LookStage = Stage;
		bTurningLook = true;
		bLookFollows = false;
		LookTarget = LandedLook;
		switch (Stage)
		{
		case EIronveilDropStage::Aboard:
			// The first sight of the match: along the flight, at once.
			LookTarget = AboardLook;
			View.Pitch = AboardLook;
			if (const AIronveilGameState* State = GetWorld()->GetGameState<AIronveilGameState>(); State && State->GetFlight().IsSet())
			{
				View.Yaw = State->GetFlight().Heading;
			}
			Controller->SetControlRotation(View);
			break;
		case EIronveilDropStage::FreeFall:
			LookTarget = FallLook;
			CameraBoom->TargetArmLength = LeavingArm;
			break;
		case EIronveilDropStage::Canopy:
			LookTarget = CanopyLook;
			break;
		default:
			break;
		}
		LastLook = View;
	}
	if (Stage == EIronveilDropStage::FreeFall)
	{
		LookTarget = bOffTheRamp && DropStageFor < LeavingSeconds ? LeavingLook : -GetVelocity().Z > DiveSpeed ? DiveLook : FallLook;
	}
	// Whoever looks round for themselves is left alone until the next stage.
	const bool bLeftAlone = View.Equals(LastLook, 0.05f);
	LookLeftFor = bLeftAlone ? LookLeftFor + DeltaSeconds : 0.f;
	bTurningLook = bTurningLook && bLeftAlone;
	if (bTurningLook)
	{
		View.Pitch = FMath::FInterpTo(FRotator::NormalizeAxis(View.Pitch), LookTarget, DeltaSeconds, LookRate);
	}
	const FVector Flying = GetVelocity();
	const float Off = FRotator::NormalizeAxis(static_cast<float>(Flying.ToOrientationRotator().Yaw - View.Yaw));
	const float FollowFrom = !GetLastMovementInputVector().IsNearlyZero(0.05) ? FollowHeld : bLookFollows ? FollowFree.Y : FollowFree.X;
	bLookFollows = Stage == EIronveilDropStage::Canopy && LookLeftFor > FollowAfter && FMath::Abs(Off) > FollowFrom;
	if (bLookFollows)
	{
		View.Yaw += FMath::Clamp(Off * FollowShare, -FollowTurnRate, FollowTurnRate) * DeltaSeconds;
	}
	if (bTurningLook || bLookFollows)
	{
		Controller->SetControlRotation(View);
	}
	LastLook = Controller->GetControlRotation();
}

FVector AIronveilCharacter::GetCanopySteering(const FVector2D& Stick) const
{
	const float Aside = FMath::RadiansToDegrees(static_cast<float>(FMath::Atan2(Stick.X, Stick.Y)));
	// Against the flight itself, not the view: that is what pulls the brakes (IronveilDropPhysics).
	const double Yaw = FMath::Abs(Aside) >= SteerBrakes ? GetVelocity().ToOrientationRotator().Yaw + 180.0
		: Controller->GetControlRotation().Yaw + FMath::Sign(Aside) * FMath::GetMappedRangeValueClamped(SteerStick, SteerTurns, FMath::Abs(Aside));
	return FRotator(0.0, Yaw, 0.0).Vector() * FMath::Min(Stick.Size(), 1.0);
}

void AIronveilCharacter::UpdateDropAir(float DeltaSeconds)
{
	const EIronveilDropStage Stage = GetDropStage();
	const AIronveilGameState* State = GetWorld()->GetGameState<AIronveilGameState>();
	const UIronveilCharacterMovementComponent* Movement = GetIronveilMovement();
	if (Stage == EIronveilDropStage::None || !IsAlive() || !State || !State->GetFlight().IsSet() || !Movement)
	{
		if (DropAir)
		{
			DropAir->End();
		}
		return;
	}
	if (!DropAir)
	{
		DropAir = NewObject<UIronveilDropAir>(this, TEXT("DropAir"), RF_Transient);
		DropAir->RegisterComponent();
	}
	const float Height = Movement->GetHeightAboveGround();
	const float PlaneHeight = Height + State->GetFlight().Start.Z - GetActorLocation().Z;
	const FVector Velocity = Stage == EIronveilDropStage::Aboard ? State->GetFlight().GetVelocity() : GetVelocity();
	DropAir->Update(DeltaSeconds, Stage, Height, PlaneHeight, Velocity, GetControlRotation());
}

void AIronveilCharacter::UpdateDropView(float DeltaSeconds)
{
	const EIronveilDropStage Stage = GetDropStage();
	if (Stage == EIronveilDropStage::None && !bDropView)
	{
		return;
	}
	UpdateDropLook(DeltaSeconds);
	UpdateDropAir(DeltaSeconds);
	const AIronveilCharacter* Defaults = GetDefault<AIronveilCharacter>(GetClass());
	const FDropCamera Shoulder{ Defaults->CameraBoom->TargetArmLength, Defaults->CameraBoom->SocketOffset, 0.f, 0.f };
	FDropCamera Want = Shoulder;
	switch (Stage)
	{
	case EIronveilDropStage::Aboard:
		Want = { AboardArm, FVector::ZeroVector, 0.f, 0.f };
		break;
	case EIronveilDropStage::FreeFall:
		Want = { bOffTheRamp && DropStageFor < LeavingSeconds ? LeavingArm : FallArm, FVector(0.f, 0.f, FallRise), -GetVelocity().Z > DiveSpeed ? DiveWider : 0.f, 4.f };
		break;
	case EIronveilDropStage::Canopy:
	{
		const float High = FMath::GetMappedRangeValueClamped(CanopyLowers, FVector2f(0.f, 1.f), GetIronveilMovement()->GetHeightAboveGround());
		Want = { FMath::Lerp(CanopyArmLow, CanopyArm, High), FVector(0.f, 0.f, FMath::Lerp(CanopyRiseLow, CanopyRise, High)), 0.f, 3.f };
		break;
	}
	default:
		if (LandedFor <= 0.f)
		{
			LandedArm = CameraBoom->TargetArmLength;
			LandedOffset = CameraBoom->SocketOffset;
		}
		break;
	}
	bDropView = true;
	LandedFor = Stage == EIronveilDropStage::None ? LandedFor + DeltaSeconds : 0.f;
	if (LandedFor > 0.f)
	{
		const float Share = FMath::SmoothStep(0.f, LandedSeconds, LandedFor);
		Want.Arm = FMath::Lerp(LandedArm, Shoulder.Arm, Share);
		Want.Offset = FMath::Lerp(LandedOffset, Shoulder.Offset, Share);
	}
	const float Pull = Stage == EIronveilDropStage::Canopy ? FMath::Clamp((DropStageFor - JoltFrom) / JoltSeconds, 0.f, 1.f) : 0.f;
	CameraBoom->TargetOffset.Z = -Jolt * FMath::Sin(UE_PI * FMath::Sqrt(Pull));
	// Nothing to bump into up there but the plane's own passengers.
	CameraBoom->bDoCollisionTest = Stage != EIronveilDropStage::Aboard;
	const float FieldOfView = ThirdPersonCamera->FieldOfView;
	if (Want.Rate <= 0.f)
	{
		CameraBoom->TargetArmLength = Want.Arm;
		CameraBoom->SocketOffset = Want.Offset;
	}
	else
	{
		CameraBoom->TargetArmLength = FMath::FInterpTo(CameraBoom->TargetArmLength, Want.Arm, DeltaSeconds, Want.Rate);
		CameraBoom->SocketOffset = FMath::VInterpTo(CameraBoom->SocketOffset, Want.Offset, DeltaSeconds, Want.Rate);
	}
	ThirdPersonCamera->SetFieldOfView(FMath::FInterpTo(FieldOfView, HipFieldOfView + Want.Wider, DeltaSeconds, 4.f));

	if (LandedFor >= LandedSeconds)
	{
		bDropView = false;
		LandedFor = 0.f;
	}
}

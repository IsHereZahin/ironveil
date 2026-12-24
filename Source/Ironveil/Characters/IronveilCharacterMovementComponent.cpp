#include "Characters/IronveilCharacterMovementComponent.h"

#include "Camera/CameraComponent.h"
#include "Characters/IronveilCharacter.h"
#include "Characters/IronveilMovementTuning.h"
#include "Components/CapsuleComponent.h"
#include "Core/IronveilLog.h"
#include "Engine/World.h"
#include "GameFramework/SpringArmComponent.h"
#include "HAL/IConsoleManager.h"
#include "World/IronveilMapInfo.h"

namespace
{
#if !UE_BUILD_SHIPPING
	TAutoConsoleVariable<int32> CVarMoveLog(
		TEXT("ironveil.MoveLog"),
		0,
		TEXT("Development builds only. 1: log the local player's every move (MoveLog|...) and landing (MoveLog|land|...), to measure the movement's feel."),
		ECVF_Cheat);
#endif

	/** A fall from this high (cm) or more lands medium, and from HardLandingHeight hard. */
	constexpr float MediumLandingHeight = 120.f;
	constexpr float HardLandingHeight = 300.f;

	constexpr uint8 FlagWantsToSprint = FSavedMove_Character::FLAG_Custom_0;
	constexpr uint8 FlagAiming = FSavedMove_Character::FLAG_Custom_1;
	constexpr uint8 FlagWantsToProne = FSavedMove_Character::FLAG_Custom_2;

	/** The custom movement mode a vault runs in. */
	constexpr uint8 CustomMoveVault = 1;
	/** A vault never lasts longer than this, whatever happens (it ends in a fall). */
	constexpr float VaultMaxSeconds = 1.2f;
	/** How deep an obstacle may be (a wall, a sill, a row of sandbags) for the far side to be within one vault. */
	constexpr float VaultObstacleDepth = 45.f;
	/** Leaving the far side, the character keeps this much forward speed as it drops. */
	constexpr float VaultExitSpeed = 260.f;

	/** For finding what to vault: nobody is a low wall, least of all a knocked-down teammate waiting to be revived. */
	FCollisionResponseParams WithoutCharacters(FCollisionResponseParams Response)
	{
		Response.CollisionResponse.SetResponse(ECC_Pawn, ECR_Ignore);
		return Response;
	}

	/** A saved move that also records sprint and aim, so replays and the server use the same speed rules. */
	class FSavedMove_Ironveil : public FSavedMove_Character
	{
		using Super = FSavedMove_Character;

	public:
		virtual void Clear() override
		{
			Super::Clear();
			bSavedWantsToSprint = false;
			bSavedAiming = false;
			bSavedWantsToProne = false;
			SavedVault = UIronveilCharacterMovementComponent::FVaultState();
		}

		virtual void SetMoveFor(ACharacter* Character, float InDeltaTime, FVector const& NewAccel, FNetworkPredictionData_Client_Character& ClientData) override
		{
			Super::SetMoveFor(Character, InDeltaTime, NewAccel, ClientData);
			if (const UIronveilCharacterMovementComponent* Movement = Cast<UIronveilCharacterMovementComponent>(Character->GetCharacterMovement()))
			{
				bSavedWantsToSprint = Movement->WantsToSprint();
				bSavedAiming = Movement->IsAiming();
				bSavedWantsToProne = Movement->WantsToProne();
				SavedVault = Movement->GetVaultState();
			}
		}

		virtual void PrepMoveFor(ACharacter* Character) override
		{
			Super::PrepMoveFor(Character);
			if (UIronveilCharacterMovementComponent* Movement = Cast<UIronveilCharacterMovementComponent>(Character->GetCharacterMovement()))
			{
				Movement->SetWantsToSprint(bSavedWantsToSprint);
				Movement->SetAiming(bSavedAiming);
				Movement->SetWantsToProne(bSavedWantsToProne);
				Movement->SetVaultState(SavedVault);
			}
		}

		virtual bool CanCombineWith(const FSavedMovePtr& NewMove, ACharacter* Character, float MaxDelta) const override
		{
			const FSavedMove_Ironveil* Other = static_cast<const FSavedMove_Ironveil*>(NewMove.Get());
			if (bSavedWantsToSprint != Other->bSavedWantsToSprint || bSavedAiming != Other->bSavedAiming || bSavedWantsToProne != Other->bSavedWantsToProne
				|| SavedVault.bTuck || Other->SavedVault.bTuck)
			{
				return false;
			}
			return Super::CanCombineWith(NewMove, Character, MaxDelta);
		}

		virtual uint8 GetCompressedFlags() const override
		{
			uint8 Flags = Super::GetCompressedFlags();
			if (bSavedWantsToSprint)
			{
				Flags |= FlagWantsToSprint;
			}
			if (bSavedAiming)
			{
				Flags |= FlagAiming;
			}
			if (bSavedWantsToProne)
			{
				Flags |= FlagWantsToProne;
			}
			return Flags;
		}

	private:
		bool bSavedWantsToSprint = false;
		bool bSavedAiming = false;
		bool bSavedWantsToProne = false;
		UIronveilCharacterMovementComponent::FVaultState SavedVault;
	};

	class FNetworkPredictionData_Client_Ironveil : public FNetworkPredictionData_Client_Character
	{
	public:
		explicit FNetworkPredictionData_Client_Ironveil(const UCharacterMovementComponent& ClientMovement)
			: FNetworkPredictionData_Client_Character(ClientMovement)
		{
		}

		virtual FSavedMovePtr AllocateNewMove() override
		{
			return FSavedMovePtr(new FSavedMove_Ironveil());
		}
	};
}

UIronveilCharacterMovementComponent::UIronveilCharacterMovementComponent()
{
	const UIronveilMovementTuning* Tuning = GetDefault<UIronveilMovementTuning>();
	MaxWalkSpeed = Tuning->RunSpeed;
	SprintSpeed = Tuning->SprintSpeed;
	AimWalkSpeed = Tuning->AimWalkSpeed;
	MaxWalkSpeedCrouched = Tuning->CrouchSpeed;
	ProneSpeed = Tuning->ProneSpeed;
	MaxAcceleration = Tuning->RunAcceleration;
	SprintRampAcceleration = Tuning->SprintRampAcceleration;
	ProneAcceleration = Tuning->ProneAcceleration;
	GroundFriction = Tuning->GroundFriction;
	BrakingDecelerationWalking = Tuning->BrakingDecelerationWalking;
	JumpZVelocity = Tuning->JumpZVelocity;
	FallGravityScale = Tuning->FallGravityScale;
	AirControl = Tuning->AirControl;
	bOrientRotationToMovement = false;

	// Crouch is the engine's own: predicted on the owner and carried to the server in every saved move.
	GetNavAgentPropertiesRef().bCanCrouch = true;
	SetCrouchedHalfHeight(60.f);
	bCanWalkOffLedgesWhenCrouching = true;
}

float UIronveilCharacterMovementComponent::GetMaxAcceleration() const
{
	// Never from the speed: the engine reads the stick's push as |Acceleration| / this, and combines a client's saved
	// moves that differ only in |Acceleration|. A combined move replays from the first move's speed, so a speed-based
	// value would turn a full push into a quarter push (and brake the body) as the sprint passes run speed.
	return IsProne() ? ProneAcceleration : Super::GetMaxAcceleration();
}

void UIronveilCharacterMovementComponent::CalcVelocity(float DeltaTime, float Friction, bool bFluid, float BrakingDeceleration)
{
	const float OldSpeed2D = Velocity.Size2D();
	Super::CalcVelocity(DeltaTime, Friction, bFluid, BrakingDeceleration);

	// The sprint builds up from run speed at SprintRampAcceleration: above run speed the speed grows by at most that
	// much a second, whatever the frame rate, from the move's own state alone (so the server's replay matches).
	if (!IsSprinting())
	{
		return;
	}
	const float Speed2D = Velocity.Size2D();
	const float RampedSpeed2D = FMath::Max(OldSpeed2D, MaxWalkSpeed) + SprintRampAcceleration * DeltaTime;
	if (Speed2D > RampedSpeed2D)
	{
		const float Scale = RampedSpeed2D / Speed2D;
		Velocity.X *= Scale;
		Velocity.Y *= Scale;
	}
}

float UIronveilCharacterMovementComponent::GetGravityZ() const
{
	// A quicker way down than up: a short, snappy jump that still rises to the same height.
	const float Gravity = Super::GetGravityZ();
	return IsFalling() && Velocity.Z < 0.f ? Gravity * FallGravityScale : Gravity;
}

UIronveilCharacterMovementComponent::ELandingTier UIronveilCharacterMovementComponent::GetLandingTier(float FallHeight)
{
	if (FallHeight < MediumLandingHeight)
	{
		return ELandingTier::Soft;
	}
	return FallHeight < HardLandingHeight ? ELandingTier::Medium : ELandingTier::Hard;
}

bool UIronveilCharacterMovementComponent::IsMoveLogOn()
{
#if UE_BUILD_SHIPPING
	return false;
#else
	return CVarMoveLog.GetValueOnAnyThread() != 0;
#endif
}

bool UIronveilCharacterMovementComponent::IsSprinting() const
{
	return bWantsToSprint && !bIsAiming && !IsCrouching() && IsMovingOnGround() && !IsWading();
}

bool UIronveilCharacterMovementComponent::IsWading() const
{
	// Looked up once the level is playing (movement asks for its speed while the character is still being set up).
	const UWorld* World = GetWorld();
	if (!bMapInfoLookedUp && World && World->HasBegunPlay())
	{
		bMapInfoLookedUp = true;
		MapInfo = AIronveilMapInfo::Find(World);
		UE_LOG(LogIronveil, Verbose, TEXT("%s: map water %s."), *GetNameSafe(CharacterOwner), MapInfo.IsValid() && MapInfo->bHasWater ? *FString::Printf(TEXT("at %.0f cm"), MapInfo->WaterHeight) : TEXT("none"));
	}
	const AIronveilMapInfo* Info = MapInfo.Get();
	if (!Info || !Info->bHasWater || !UpdatedComponent || !CharacterOwner || !IsMovingOnGround())
	{
		return false;
	}
	const float FeetZ = UpdatedComponent->GetComponentLocation().Z - CharacterOwner->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	return FeetZ < Info->WaterHeight - WadingDepth;
}

void UIronveilCharacterMovementComponent::UpdateCharacterStateBeforeMovement(float DeltaSeconds)
{
	// Knocked down stays down: every move (the owner's and the server's replay) lies the body down again. Lying is a
	// kind of crouch (IsProne), so that has to be wanted as well.
	if (const AIronveilCharacter* Owner = Cast<AIronveilCharacter>(CharacterOwner); Owner && Owner->IsKnockedDown())
	{
		bWantsToCrouch = true;
		bWantsToProne = true;
	}
	// Nobody lies down in waist-deep water: wading in gets the character up onto the knees. Both the owner and the
	// server run this from the same move, so it needs no message of its own.
	if (bWantsToProne && IsWading())
	{
		bWantsToProne = false;
	}
	// A vault tucks the body into the crouched capsule until the feet are down again, whatever the player's crouch.
	const bool bPlayerWantsToCrouch = bWantsToCrouch;
	if (Vault.bTuck)
	{
		bWantsToCrouch = true;
	}
	Super::UpdateCharacterStateBeforeMovement(DeltaSeconds);
	bWantsToCrouch = bPlayerWantsToCrouch;
}

bool UIronveilCharacterMovementComponent::IsVaulting() const
{
	return MovementMode == MOVE_Custom && CustomMovementMode == CustomMoveVault;
}

bool UIronveilCharacterMovementComponent::DoJump(bool bReplayingMoves, float DeltaTime)
{
	return TryStartVault() || Super::DoJump(bReplayingMoves, DeltaTime);
}

bool UIronveilCharacterMovementComponent::TryStartVault()
{
	if (!CharacterOwner || !IsMovingOnGround() || IsProne() || IsWading())
	{
		return false;
	}
	FVector Top;
	FVector End;
	if (!FindVault(Top, End))
	{
		return false;
	}
	Vault.Start = UpdatedComponent->GetComponentLocation();
	Vault.Top = Top;
	Vault.End = End;
	Vault.Elapsed = 0.f;
	Vault.bTuck = true;
	Velocity = FVector::ZeroVector;
	SetMovementMode(MOVE_Custom, CustomMoveVault);
	UE_LOG(LogIronveil, Verbose, TEXT("%s vaults: over the top at %.0f cm, %.0f cm across."), *GetNameSafe(CharacterOwner),
		Top.Z - GetCrouchedHalfHeight() - VaultClearance - (Vault.Start.Z - CharacterOwner->GetCapsuleComponent()->GetScaledCapsuleHalfHeight()), FVector::Dist2D(Top, End));
	return true;
}

bool UIronveilCharacterMovementComponent::FindVault(FVector& OutTop, FVector& OutEnd) const
{
	const FVector Forward = UpdatedComponent->GetForwardVector().GetSafeNormal2D();
	// Facing it is enough: the HUD shows the vault icon whenever this finds something, and Jump then takes it.
	if (Forward.IsNearlyZero())
	{
		return false;
	}
	const FVector Location = UpdatedComponent->GetComponentLocation();
	if (ProbeVault(Location, Forward, OutTop, OutEnd))
	{
		return true;
	}

	// Not square in front of an opening: find the wall ahead (at knee or chest height), and look for an opening along
	// it to either side, nearest first, going straight through the wall.
	const UCapsuleComponent* Capsule = CharacterOwner->GetCapsuleComponent();
	const float Radius = Capsule->GetScaledCapsuleRadius();
	const float HalfHeight = Capsule->GetScaledCapsuleHalfHeight();
	FCollisionQueryParams Params(SCENE_QUERY_STAT(IronveilVaultSide), /*bTraceComplex*/ false, CharacterOwner);
	FCollisionResponseParams Response;
	InitCollisionParams(Params, Response);
	const ECollisionChannel Channel = UpdatedComponent->GetCollisionObjectType();
	const FCollisionResponseParams ObstaclesOnly = WithoutCharacters(Response);
	const UWorld* World = GetWorld();
	const FVector Feet = Location - FVector(0.f, 0.f, HalfHeight);
	FHitResult Wall;
	bool bWall = false;
	for (const float Height : { VaultMinHeight - 5.f, 130.f })
	{
		const FVector Start = Feet + FVector(0.f, 0.f, Height);
		if (World->LineTraceSingleByChannel(Wall, Start, Start + Forward * (Radius + VaultReach + 20.f), Channel, Params, ObstaclesOnly) && !Wall.bStartPenetrating)
		{
			bWall = true;
			break;
		}
	}
	const FVector Normal = Wall.ImpactNormal.GetSafeNormal2D();
	if (!bWall || Normal.IsNearlyZero() || FVector::DotProduct(Forward, -Normal) < FMath::Cos(FMath::DegreesToRadians(VaultMaxAngle)))
	{
		return false;
	}
	const FVector Through = -Normal;
	const FVector Along(-Normal.Y, Normal.X, 0.f);
	const FCollisionShape Standing = FCollisionShape::MakeCapsule(Radius, HalfHeight);
	FHitResult Blocked;
	for (const float Offset : { 0.f, 20.f, -20.f, 40.f, -40.f, 60.f, -60.f, VaultSideReach, -VaultSideReach })
	{
		if (FMath::Abs(Offset) > VaultSideReach)
		{
			continue;
		}
		// From a spot beside this one along the wall, the body slid there without catching on anything.
		const FVector From = Location + Along * Offset;
		if (Offset != 0.f && World->SweepSingleByChannel(Blocked, Location, From, UpdatedComponent->GetComponentQuat(), Channel, Standing, Params, Response))
		{
			continue;
		}
		if (ProbeVault(From, Through, OutTop, OutEnd))
		{
			return true;
		}
	}
	return false;
}

bool UIronveilCharacterMovementComponent::ProbeVault(const FVector& Location, const FVector& Forward, FVector& OutTop, FVector& OutEnd) const
{
	const UCapsuleComponent* Capsule = CharacterOwner->GetCapsuleComponent();
	const float Radius = Capsule->GetScaledCapsuleRadius();
	const float HalfHeight = Capsule->GetScaledCapsuleHalfHeight();
	const float TuckedHalfHeight = GetCrouchedHalfHeight() * Capsule->GetShapeScale();
	const FVector Feet = Location - FVector(0.f, 0.f, HalfHeight);
	FCollisionQueryParams Params(SCENE_QUERY_STAT(IronveilVault), /*bTraceComplex*/ false, CharacterOwner);
	FCollisionResponseParams Response;
	InitCollisionParams(Params, Response);
	const ECollisionChannel Channel = UpdatedComponent->GetCollisionObjectType();
	const FCollisionResponseParams ObstaclesOnly = WithoutCharacters(Response);
	const UWorld* World = GetWorld();

	// Something solid in front at knee height, within reach.
	FHitResult Wall;
	const FVector Knee = Feet + FVector(0.f, 0.f, VaultMinHeight - 5.f);
	if (!World->LineTraceSingleByChannel(Wall, Knee, Knee + Forward * (Radius + VaultReach), Channel, Params, ObstaclesOnly) || Wall.bStartPenetrating)
	{
		return false;
	}
	// Its top: straight down just behind its face, from above the highest vaultable height. Starting inside something
	// means it goes on up (a wall without an opening): nothing to vault.
	FHitResult Sill;
	const FVector Over = Wall.ImpactPoint + Forward * 12.f;
	const FVector Above(Over.X, Over.Y, Feet.Z + VaultMaxHeight + 20.f);
	if (!World->LineTraceSingleByChannel(Sill, Above, FVector(Over.X, Over.Y, Feet.Z + VaultMinHeight - 15.f), Channel, Params, ObstaclesOnly) || Sill.bStartPenetrating)
	{
		return false;
	}
	const float SillHeight = Sill.ImpactPoint.Z - Feet.Z;
	if (SillHeight < VaultMinHeight || SillHeight > VaultMaxHeight)
	{
		return false;
	}

	// Room for the tucked body over the top and through: a crouched capsule swept from beside the obstacle to past its
	// far side, and room to rise there first.
	OutTop = FVector(Location.X, Location.Y, Sill.ImpactPoint.Z + VaultClearance + TuckedHalfHeight);
	const float WallDistance = FVector::DotProduct(Wall.ImpactPoint - Location, Forward);
	OutEnd = OutTop + Forward * (WallDistance + VaultObstacleDepth + Radius + 20.f);
	FHitResult Blocked;
	const FCollisionShape Tucked = FCollisionShape::MakeCapsule(Radius, TuckedHalfHeight);
	if (World->SweepSingleByChannel(Blocked, OutTop, OutEnd, UpdatedComponent->GetComponentQuat(), Channel, Tucked, Params, Response))
	{
		return false;
	}
	const FCollisionShape Standing = FCollisionShape::MakeCapsule(Radius, HalfHeight);
	return !World->SweepSingleByChannel(Blocked, Location, FVector(Location.X, Location.Y, FMath::Max(OutTop.Z, Location.Z)), UpdatedComponent->GetComponentQuat(), Channel, Standing, Params, Response);
}

void UIronveilCharacterMovementComponent::PhysCustom(float DeltaTime, int32 Iterations)
{
	if (CustomMovementMode == CustomMoveVault)
	{
		PhysVault(DeltaTime);
		return;
	}
	Super::PhysCustom(DeltaTime, Iterations);
}

void UIronveilCharacterMovementComponent::PhysVault(float DeltaTime)
{
	if (DeltaTime <= 0.f)
	{
		return;
	}
	Vault.Elapsed += DeltaTime;
	// Up beside the obstacle first (easing out), then over it once tucked, at a steady speed.
	FVector Target;
	bool bFinished = false;
	const float Rise = FMath::Clamp(Vault.Elapsed / VaultRiseTime, 0.f, 1.f);
	if (Rise < 1.f || !IsCrouching())
	{
		Target = FMath::Lerp(Vault.Start, Vault.Top, 1.f - FMath::Square(1.f - Rise));
	}
	else
	{
		const float CrossTime = FMath::Max(FVector::Distance(Vault.Top, Vault.End) / VaultCrossSpeed, 0.05f);
		const float Cross = FMath::Clamp((Vault.Elapsed - VaultRiseTime) / CrossTime, 0.f, 1.f);
		Target = FMath::Lerp(Vault.Top, Vault.End, Cross);
		bFinished = Cross >= 1.f;
	}
	const FVector Delta = Target - UpdatedComponent->GetComponentLocation();
	Velocity = Delta / DeltaTime;
	FHitResult Hit;
	SafeMoveUpdatedComponent(Delta, UpdatedComponent->GetComponentQuat(), /*bSweep*/ true, Hit);
	// Anything in the way (someone stepping into it) or a vault that runs long ends it in a fall from where it is.
	if (bFinished || Hit.IsValidBlockingHit() || Vault.Elapsed > VaultMaxSeconds)
	{
		EndVault();
	}
}

void UIronveilCharacterMovementComponent::EndVault()
{
	const FVector Forward = (Vault.End - Vault.Top).GetSafeNormal2D();
	Velocity = Forward * VaultExitSpeed;
	SetMovementMode(MOVE_Falling);
}

bool UIronveilCharacterMovementComponent::CanCrouchInCurrentState() const
{
	// The tuck happens during the vault, neither walking nor falling.
	return IsVaulting() ? CanEverCrouch() : Super::CanCrouchInCurrentState();
}

void UIronveilCharacterMovementComponent::OnMovementModeChanged(EMovementMode PreviousMovementMode, uint8 PreviousCustomMode)
{
	Super::OnMovementModeChanged(PreviousMovementMode, PreviousCustomMode);
	// Into a vault, on every machine (proxies get the mode replicated): the hands go to the sill.
	const bool bWasVaulting = PreviousMovementMode == MOVE_Custom && PreviousCustomMode == CustomMoveVault;
	if (IsVaulting() && !bWasVaulting)
	{
		if (AIronveilCharacter* Owner = Cast<AIronveilCharacter>(CharacterOwner))
		{
			Owner->PlayVaultAnimation();
		}
	}
	// Feet on the ground (or the vault abandoned): the body comes out of its tuck.
	if (IsMovingOnGround() || MovementMode == MOVE_None || MovementMode == MOVE_Swimming)
	{
		Vault.bTuck = false;
	}
	// Off the ground (a jump, a ledge, the end of a vault): the fall is measured from here, or from wherever the body
	// rises to after it.
	if (IsFalling() && PreviousMovementMode != MOVE_Falling && UpdatedComponent)
	{
		FallTopZ = UpdatedComponent->GetComponentLocation().Z;
	}
}

void UIronveilCharacterMovementComponent::ProcessLanded(const FHitResult& Hit, float RemainingTime, int32 Iterations)
{
#if !UE_BUILD_SHIPPING
	// MoveLog|land|impactSpeed|fallHeight|tier. The height is how far the body came down from the top of its fall, so it
	// is the same at any frame rate. The impact speed is the move's: it includes the gravity of the whole last substep,
	// past the moment of touching down, so it reads up to 1.2 g x dt high (about 20 cm/s at 60 fps, 39 at 30). Super
	// clears it.
	if (ShouldLogMove())
	{
		const float ImpactSpeed = FMath::Max(-Velocity.Z, 0.f);
		const float FallHeight = FMath::Max(FallTopZ - UpdatedComponent->GetComponentLocation().Z, 0.f);
		const ELandingTier Tier = GetLandingTier(FallHeight);
		UE_LOG(LogIronveil, Log, TEXT("MoveLog|land|%.1f|%.1f|%s"), ImpactSpeed, FallHeight,
			Tier == ELandingTier::Soft ? TEXT("soft") : (Tier == ELandingTier::Medium ? TEXT("medium") : TEXT("hard")));
	}
#endif
	Super::ProcessLanded(Hit, RemainingTime, Iterations);
}

void UIronveilCharacterMovementComponent::OnMovementUpdated(float DeltaSeconds, const FVector& OldLocation, const FVector& OldVelocity)
{
	Super::OnMovementUpdated(DeltaSeconds, OldLocation, OldVelocity);
	if (IsFalling())
	{
		FallTopZ = FMath::Max(FallTopZ, UpdatedComponent->GetComponentLocation().Z);
	}
#if !UE_BUILD_SHIPPING
	if (ShouldLogMove())
	{
		LogMove();
	}
#endif
}

#if !UE_BUILD_SHIPPING
bool UIronveilCharacterMovementComponent::ShouldLogMove() const
{
	// Bots count as locally controlled on the server, and a correction replays old moves: neither is the player's feel.
	return IsMoveLogOn() && CharacterOwner && CharacterOwner->IsLocallyControlled() && CharacterOwner->IsPlayerControlled() && !CharacterOwner->bClientUpdating;
}

void UIronveilCharacterMovementComponent::LogMove() const
{
	const UCapsuleComponent* Capsule = CharacterOwner->GetCapsuleComponent();
	const FVector Feet = UpdatedComponent->GetComponentLocation() - FVector(0.f, 0.f, Capsule->GetScaledCapsuleHalfHeight());
	// The floor under the capsule while standing on one; in the air the feet are the only height there is.
	const float FloorZ = IsMovingOnGround() && CurrentFloor.IsWalkableFloor() ? Feet.Z - CurrentFloor.GetDistanceToFloor() : Feet.Z;

	// What the player sees from: the scope's eye camera while scoped, else the shoulder camera at the boom's end. The
	// arm is how far the boom's end (where the shoulder camera sits) is from its pivot, shorter while it collides.
	const AIronveilCharacter* Owner = Cast<AIronveilCharacter>(CharacterOwner);
	const UCameraComponent* Camera = Owner ? Owner->GetActiveCamera() : nullptr;
	const float CameraZ = Camera ? Camera->GetComponentLocation().Z : 0.f;
	const USpringArmComponent* Boom = Owner ? Owner->GetCameraBoom() : nullptr;
	const float ArmLength = Boom ? FVector::Dist(Boom->GetComponentLocation(), Boom->GetSocketLocation(USpringArmComponent::SocketName)) : 0.f;

	const TCHAR* Mode = TEXT("none");
	if (IsVaulting())
	{
		Mode = TEXT("vault");
	}
	else if (IsMovingOnGround())
	{
		Mode = IsWading() ? TEXT("wade") : TEXT("walk");
	}
	else if (IsFalling())
	{
		Mode = TEXT("fall");
	}
	else if (IsSwimming())
	{
		Mode = TEXT("swim");
	}
	const TCHAR* Stance = IsProne() ? TEXT("prone") : (IsCrouching() ? TEXT("crouch") : TEXT("stand"));
	const FVector Input = CharacterOwner->GetLastMovementInputVector();

	// MoveLog|frame|time|speed2D|velZ|mode|stance|wantsSprint|isSprinting|inputSize|actorYaw|controlYaw|floorZ|cameraZ|
	// armLength|feetX|feetY|feetZ|velocityYaw|inputYaw (cm, cm/s, s, degrees).
	UE_LOG(LogIronveil, Log, TEXT("MoveLog|%llu|%.4f|%.1f|%.1f|%s|%s|%d|%d|%.2f|%.1f|%.1f|%.1f|%.1f|%.1f|%.1f|%.1f|%.1f|%.1f|%.1f"),
		static_cast<uint64>(GFrameCounter), GetWorld()->GetTimeSeconds(), Velocity.Size2D(), Velocity.Z, Mode, Stance, bWantsToSprint ? 1 : 0, IsSprinting() ? 1 : 0,
		Input.Size2D(), UpdatedComponent->GetComponentRotation().Yaw, CharacterOwner->GetControlRotation().Yaw, FloorZ, CameraZ, ArmLength,
		Feet.X, Feet.Y, Feet.Z, FMath::RadiansToDegrees(FMath::Atan2(Velocity.Y, Velocity.X)), FMath::RadiansToDegrees(FMath::Atan2(Input.Y, Input.X)));
}
#endif

float UIronveilCharacterMovementComponent::GetMaxSpeed() const
{
	// Lying where a blast threw them, or kneeling over a teammate to revive them: no walking off.
	const AIronveilCharacter* Owner = Cast<AIronveilCharacter>(CharacterOwner);
	if (Owner && (Owner->IsBlownOver() || Owner->IsReviving()) && IsMovingOnGround())
	{
		return 0.f;
	}
	const float Speed = Owner && Owner->IsKnockedDown() && IsMovingOnGround() ? KnockedCrawlSpeed : GetStanceSpeed();
	return IsWading() ? Speed * WadingSpeedScale : Speed;
}

bool UIronveilCharacterMovementComponent::CanVaultNow() const
{
	TRACE_CPUPROFILER_EVENT_SCOPE(IronveilMovement_CanVaultNow);
	FVector Top;
	FVector End;
	return CharacterOwner && IsMovingOnGround() && !IsProne() && !IsWading() && FindVault(Top, End);
}

float UIronveilCharacterMovementComponent::GetStanceSpeed() const
{
	if (MovementMode == MOVE_Walking || MovementMode == MOVE_NavWalking)
	{
		if (IsSprinting())
		{
			return SprintSpeed;
		}
		if (IsProne())
		{
			return ProneSpeed;
		}
		// Crouched (the engine's crouch speed) is the slowest stance, whether aiming or not.
		if (bIsAiming && !IsCrouching())
		{
			return AimWalkSpeed;
		}
	}
	return Super::GetMaxSpeed();
}

FNetworkPredictionData_Client* UIronveilCharacterMovementComponent::GetPredictionData_Client() const
{
	if (!ClientPredictionData)
	{
		UIronveilCharacterMovementComponent* MutableThis = const_cast<UIronveilCharacterMovementComponent*>(this);
		MutableThis->ClientPredictionData = new FNetworkPredictionData_Client_Ironveil(*this);
	}
	return ClientPredictionData;
}

void UIronveilCharacterMovementComponent::UpdateFromCompressedFlags(uint8 Flags)
{
	Super::UpdateFromCompressedFlags(Flags);

	bWantsToSprint = (Flags & FlagWantsToSprint) != 0;
	bIsAiming = (Flags & FlagAiming) != 0;
	bWantsToProne = (Flags & FlagWantsToProne) != 0;

	// The server learns a remote player's aim only from their moves; mirror it so spread and other clients agree.
	if (CharacterOwner && CharacterOwner->GetLocalRole() == ROLE_Authority)
	{
		if (AIronveilCharacter* IronveilCharacter = Cast<AIronveilCharacter>(CharacterOwner))
		{
			IronveilCharacter->SetAimingFromMovement(bIsAiming);
		}
	}
}

bool UIronveilCharacterMovementComponent::ClientUpdatePositionAfterServerUpdate()
{
	// Replaying saved moves rewrites these flags; keep the player's current input, as the engine does for crouch.
	const bool bRealWantsToSprint = bWantsToSprint;
	const bool bRealAiming = bIsAiming;
	const bool bRealWantsToProne = bWantsToProne;

	const bool bResult = Super::ClientUpdatePositionAfterServerUpdate();

	bWantsToSprint = bRealWantsToSprint;
	bIsAiming = bRealAiming;
	bWantsToProne = bRealWantsToProne;
	return bResult;
}

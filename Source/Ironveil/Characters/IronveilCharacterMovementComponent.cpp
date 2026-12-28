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
	constexpr uint8 FlagOnlyDives = FSavedMove_Character::FLAG_Custom_3;
	// The four custom bits are taken. The engine (5.8) sets and reads this one nowhere; look again when the engine changes.
	constexpr uint8 FlagFiring = FSavedMove_Character::FLAG_Reserved_2;

	/** This many shots without one move that owns up to firing, and the server slows the shooter by itself (NoteShotSeen). */
	constexpr int32 MostSilentShots = 3;

	/** A vault never lasts longer than this, whatever happens (it ends in a fall). */
	constexpr float VaultMaxSeconds = 1.2f;
	/** How deep an obstacle is looked at from behind (a wall, a sill, a row of sandbags), and how deep it may be (a trunk, crossed at a slant) for the far side to be within one vault. */
	constexpr float VaultObstacleDepth = 45.f;
	constexpr float VaultDeepest = 105.f;
	/** Over something deep the body goes faster, to be at its far edge this long into the vault; but no more than so much faster. */
	constexpr float VaultOverMostSeconds = 0.36f;
	constexpr float VaultOverFastest = 1.3f;
	/** Leaving the far side with the stick let go, the character keeps this much forward speed as it comes down. */
	constexpr float VaultExitSpeed = 380.f;
	/** Over something thin the body does not start down before this long into the vault: it has an arm and two legs to bring over. */
	constexpr float VaultOverSeconds = 0.3f;
	/** The way down begins at this share of its mean speed, and gathers more. */
	constexpr float VaultDownStart = 0.6f;
	/** Pushed down on the far side at no more than this speed, from no higher than this. */
	constexpr float VaultDownSpeed = 900.f;
	constexpr float VaultPutDownFrom = 180.f;
	/** From higher it is let go at this speed, or it would hang over the far side for a moment. */
	constexpr float VaultLetGoSpeed = 250.f;
	/** The way down ends this far under the ground (cm), so that the ground is met and not hovered over; and so near above it what it meets is the ground. */
	constexpr float VaultIntoGround = 3.f;
	constexpr float VaultNearGround = 12.f;
	/** Getting on by less than this share of its step over the top, someone has stepped into its way. */
	constexpr float VaultLeastOn = 0.25f;
	/** What a vault is taken for whose wall another machine cannot find: a waist-high one. */
	constexpr float VaultUnseenRise = 105.f;
	constexpr float VaultUnseenPast = 130.f;
	/** The left palm on the top: beside the way, and no further in from the near edge. */
	constexpr float VaultPalmLeft = 25.f;
	constexpr float VaultPalmIn = 12.f;

	/** For finding what to vault: nobody is a low wall, least of all a knocked-down teammate waiting to be revived. */
	FCollisionResponseParams WithoutCharacters(FCollisionResponseParams Response)
	{
		Response.CollisionResponse.SetResponse(ECC_Pawn, ECR_Ignore);
		return Response;
	}

	/** A saved move that also records sprint, aim and firing, so replays and the server use the same speed rules. */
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
			bSavedOnlyDives = false;
			bSavedFiring = false;
			SavedVault = UIronveilCharacterMovementComponent::FVaultState();
			SavedDrop = UIronveilCharacterMovementComponent::FDropState();
		}

		virtual void SetMoveFor(ACharacter* Character, float InDeltaTime, FVector const& NewAccel, FNetworkPredictionData_Client_Character& ClientData) override
		{
			Super::SetMoveFor(Character, InDeltaTime, NewAccel, ClientData);
			if (const UIronveilCharacterMovementComponent* Movement = Cast<UIronveilCharacterMovementComponent>(Character->GetCharacterMovement()))
			{
				bSavedWantsToSprint = Movement->WantsToSprint();
				bSavedAiming = Movement->IsAiming();
				bSavedWantsToProne = Movement->WantsToProne();
				bSavedOnlyDives = Movement->IsOnlyDiving();
				bSavedFiring = Movement->IsFiring();
				SavedVault = Movement->GetVaultState();
				SavedDrop = Movement->GetDropState();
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
				Movement->SetOnlyDives(bSavedOnlyDives);
				Movement->SetFiring(bSavedFiring);
				Movement->SetVaultState(SavedVault);
				Movement->SetDropState(SavedDrop);
			}
		}

		virtual bool CanCombineWith(const FSavedMovePtr& NewMove, ACharacter* Character, float MaxDelta) const override
		{
			const FSavedMove_Ironveil* Other = static_cast<const FSavedMove_Ironveil*>(NewMove.Get());
			if (bSavedWantsToSprint != Other->bSavedWantsToSprint || bSavedAiming != Other->bSavedAiming || bSavedWantsToProne != Other->bSavedWantsToProne
				|| bSavedOnlyDives != Other->bSavedOnlyDives || bSavedFiring != Other->bSavedFiring || SavedVault.bTuck || Other->SavedVault.bTuck
				|| SavedDrop.bHeld != Other->SavedDrop.bHeld || SavedDrop.bSpent != Other->SavedDrop.bSpent || SavedDrop.bOnlyDives != Other->SavedDrop.bOnlyDives)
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
			if (bSavedOnlyDives)
			{
				Flags |= FlagOnlyDives;
			}
			if (bSavedFiring)
			{
				Flags |= FlagFiring;
			}
			return Flags;
		}

	private:
		bool bSavedWantsToSprint = false;
		bool bSavedAiming = false;
		bool bSavedWantsToProne = false;
		bool bSavedOnlyDives = false;
		bool bSavedFiring = false;
		UIronveilCharacterMovementComponent::FVaultState SavedVault;
		UIronveilCharacterMovementComponent::FDropState SavedDrop;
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
	FireWalkSpeed = Tuning->FireWalkSpeed;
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

void UIronveilCharacterMovementComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	JumpWhenDoorShuts();
	TakeAskedJump(DeltaTime);
	const AIronveilCharacter* Shooter = Cast<AIronveilCharacter>(CharacterOwner);
	if (Shooter && Shooter->IsLocallyControlled())
	{
		// A shot is fired before the move of its frame, so the body slows in the same picture.
		bIsFiring = Shooter->IsSlowedByFire();
	}
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	CarryRemotePlayer(DeltaTime);
	if (AIronveilCharacter* Owner = Cast<AIronveilCharacter>(CharacterOwner))
	{
		Owner->UpdateBodyFacing(DeltaTime);
	}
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

const AIronveilMapInfo* UIronveilCharacterMovementComponent::GetMapInfo() const
{
	// Looked up once the level is playing (movement asks for its speed while the character is still being set up).
	const UWorld* World = GetWorld();
	if (!bMapInfoLookedUp && World && World->HasBegunPlay())
	{
		bMapInfoLookedUp = true;
		MapInfo = AIronveilMapInfo::Find(World);
		UE_LOG(LogIronveil, Verbose, TEXT("%s: map water %s."), *GetNameSafe(CharacterOwner), MapInfo.IsValid() && MapInfo->bHasWater ? *FString::Printf(TEXT("at %.0f cm"), MapInfo->WaterHeight) : TEXT("none"));
	}
	return MapInfo.Get();
}

bool UIronveilCharacterMovementComponent::IsWading() const
{
	const AIronveilMapInfo* Info = GetMapInfo();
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
	bLacksRoomToStand = CharacterOwner && CharacterOwner->bIsCrouched && !bWantsToCrouch;
	bWantsToCrouch = bPlayerWantsToCrouch;
}

bool UIronveilCharacterMovementComponent::IsVaulting() const
{
	return MovementMode == MOVE_Custom && CustomMovementMode == CustomMoveVault;
}

bool UIronveilCharacterMovementComponent::DoJump(bool bReplayingMoves, float DeltaTime)
{
	if (GetDropStage() != EIronveilDropStage::None)
	{
		return GetDropStage() == EIronveilDropStage::Aboard && LeavePlane(bReplayingMoves, DeltaTime);
	}
	if (CharacterOwner && CharacterOwner->bIsCrouched && !bWantsToCrouch && !IsProne())
	{
		// A jump out of a crouch: the engine stands the body up only after this, and a crouched body does not jump. The wish
		// to stand comes with the same move, so the server and a replay do the same. No room above leaves it crouched.
		UnCrouch(/*bClientSimulation*/ false);
	}
	return TryStartVault() || Super::DoJump(bReplayingMoves, DeltaTime);
}

void UIronveilCharacterMovementComponent::TakeAskedJump(float DeltaTime)
{
	const AIronveilCharacter* Owner = Cast<AIronveilCharacter>(CharacterOwner);
	if (JumpAskLeft <= 0.f || !Owner)
	{
		return;
	}
	if (!Owner->CanAct())
	{
		JumpAskLeft = 0.f;
	}
	else if (IsMovingOnGround())
	{
		JumpAskLeft = 0.f;
		// The engine's own press, past AIronveilCharacter::Jump, which only asks.
		CharacterOwner->ACharacter::Jump();
	}
	else
	{
		JumpAskLeft -= DeltaTime;
	}
}

bool UIronveilCharacterMovementComponent::TryStartVault()
{
	if (!CharacterOwner || !IsMovingOnGround() || IsProne() || IsWading())
	{
		return false;
	}
	FVaultState Found;
	if (!FindVault(Found))
	{
		return false;
	}
	Vault = Found;
	Vault.bTuck = true;
	SetMovementMode(MOVE_Custom, CustomMoveVault);
	// The engine drops the press with any change of mode but a fall, before the owner's move is saved: the server would
	// never hear of the jump and would leave the body in front of the wall. The press still ends with this move.
	CharacterOwner->bPressedJump = true;
	UE_LOG(LogIronveil, Verbose, TEXT("%s vaults: over the top at %.0f cm, from %.0f cm before it to %.0f cm."), *GetNameSafe(CharacterOwner),
		Vault.Rise - VaultClearance, Vault.Face, Vault.Past);
	return true;
}

bool UIronveilCharacterMovementComponent::FindVault(FVaultState& Out) const
{
	const FVector Forward = UpdatedComponent->GetForwardVector().GetSafeNormal2D();
	// Facing it is enough: the HUD shows the vault icon whenever this finds something, and Jump then takes it.
	if (Forward.IsNearlyZero())
	{
		return false;
	}
	const FVector Location = UpdatedComponent->GetComponentLocation();
	if (ProbeVault(Location, Forward, Out))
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
	const float Reach = Radius + GetVaultReach(Forward) + 20.f;
	FHitResult Wall;
	bool bWall = FindVaultWall(Feet, Forward, Reach, Wall);
	if (!bWall)
	{
		const FVector Chest = Feet + FVector(0.f, 0.f, 130.f);
		bWall = World->LineTraceSingleByChannel(Wall, Chest, Chest + Forward * Reach, Channel, Params, ObstaclesOnly) && !Wall.bStartPenetrating;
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
		if (ProbeVault(From, Through, Out))
		{
			Out.From -= Along * Offset;
			Out.Aside = Along * Offset;
			return true;
		}
	}
	return false;
}

float UIronveilCharacterMovementComponent::GetVaultReach(const FVector& Forward) const
{
	return VaultReach + VaultReachPerSpeed * FMath::Max(static_cast<float>(Velocity | Forward), 0.f);
}

bool UIronveilCharacterMovementComponent::FindVaultWall(const FVector& Feet, const FVector& Forward, float Reach, FHitResult& Out) const
{
	FCollisionQueryParams Params(SCENE_QUERY_STAT(IronveilVaultWall), /*bTraceComplex*/ false, CharacterOwner);
	FCollisionResponseParams Response;
	InitCollisionParams(Params, Response);
	const FCollisionResponseParams ObstaclesOnly = WithoutCharacters(Response);
	const ECollisionChannel Channel = UpdatedComponent->GetCollisionObjectType();
	const FVector Knee = Feet + FVector(0.f, 0.f, VaultMinHeight - 5.f);
	if (GetWorld()->LineTraceSingleByChannel(Out, Knee, Knee + Forward * Reach, Channel, Params, ObstaclesOnly))
	{
		return !Out.bStartPenetrating;
	}
	// The line may have gone through between two rails, and which it met changed with every step: an upright lath from the
	// knee to the chest meets one or the other.
	constexpr float LathHalfHeight = 30.f;
	const FVector Lath = Knee + FVector(0.f, 0.f, LathHalfHeight);
	return GetWorld()->SweepSingleByChannel(Out, Lath, Lath + Forward * Reach, Forward.ToOrientationQuat(), Channel,
		FCollisionShape::MakeBox(FVector(1.f, 1.f, LathHalfHeight)), Params, ObstaclesOnly) && !Out.bStartPenetrating;
}

bool UIronveilCharacterMovementComponent::ProbeVault(const FVector& Location, const FVector& Forward, FVaultState& Out) const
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

	// Something solid in front, within reach.
	FHitResult Wall;
	if (!FindVaultWall(Feet, Forward, Radius + GetVaultReach(Forward), Wall))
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
	const float SillHeight = static_cast<float>(Sill.ImpactPoint.Z - Feet.Z);
	if (SillHeight < VaultMinHeight || SillHeight > VaultMaxHeight)
	{
		return false;
	}

	// Its near face where it stands out most (a coping, a rail), and how deep it is, from behind.
	const float KneeFace = static_cast<float>(FVector::DotProduct(Wall.ImpactPoint - Feet, Forward));
	float Face = KneeFace;
	float Back = KneeFace;
	for (const float Height : { VaultMinHeight - 5.f, SillHeight * 0.6f, SillHeight - 4.f })
	{
		const FVector Front = Feet + FVector(0.f, 0.f, Height);
		FHitResult Side;
		if (World->LineTraceSingleByChannel(Side, Front, Front + Forward * (KneeFace + VaultObstacleDepth), Channel, Params, ObstaclesOnly))
		{
			Face = FMath::Min(Face, static_cast<float>(FVector::DotProduct(Side.ImpactPoint - Feet, Forward)));
			// Deeper than a trunk: it is come down on instead.
			float Far = KneeFace + VaultObstacleDepth;
			for (const float Depth : { VaultObstacleDepth, VaultDeepest })
			{
				if (World->LineTraceSingleByChannel(Side, Front + Forward * (KneeFace + Depth), Front, Channel, Params, ObstaclesOnly) && !Side.bStartPenetrating)
				{
					Far = static_cast<float>(FVector::DotProduct(Side.ImpactPoint - Feet, Forward));
					break;
				}
			}
			Back = FMath::Max(Back, Far);
		}
	}

	Out = FVaultState();
	Out.From = Feet;
	Out.Way = Forward;
	Out.Slant = 1.f / FMath::Max(static_cast<float>(FMath::Abs(Forward | Wall.ImpactNormal.GetSafeNormal2D())), 0.6f);
	Out.Face = Face;
	Out.Back = Back;
	Out.Past = Back + Radius * Out.Slant + 2.f;
	Out.Rise = SillHeight + VaultClearance;
	const FVector Left(Forward.Y, -Forward.X, 0.f);
	Out.Palm = Feet + Forward * (Face + FMath::Min(0.5f * (Back - Face), VaultPalmIn)) + Left * VaultPalmLeft + FVector(0.f, 0.f, SillHeight);

	// Room for the tucked body over the top and through: a crouched capsule swept from beside the obstacle to past its
	// far side, and room to rise there first. A little slimmer than the body: one that leans against the obstacle already
	// touches it, and the way up along it counted as blocked.
	const FVector Top = Feet + FVector(0.f, 0.f, Out.Rise + TuckedHalfHeight);
	FHitResult Blocked;
	const FCollisionShape Tucked = FCollisionShape::MakeCapsule(Radius - 3.f, TuckedHalfHeight);
	if (World->SweepSingleByChannel(Blocked, Top, Top + Forward * Out.Past, UpdatedComponent->GetComponentQuat(), Channel, Tucked, Params, Response))
	{
		UE_LOG(LogIronveil, VeryVerbose, TEXT("No vault: over the top stands %s."), *GetNameSafe(Blocked.GetActor()));
		return false;
	}
	const bool bUnder = World->SweepSingleByChannel(Blocked, Feet + FVector(0.f, 0.f, TuckedHalfHeight + 3.f), Top, UpdatedComponent->GetComponentQuat(), Channel, Tucked, Params, Response);
	UE_CLOG(bUnder, LogIronveil, VeryVerbose, TEXT("No vault: on the way up stands %s (%.0f cm up)."), *GetNameSafe(Blocked.GetActor()), Blocked.ImpactPoint.Z - Feet.Z);
	return !bUnder;
}

void UIronveilCharacterMovementComponent::PhysCustom(float DeltaTime, int32 Iterations)
{
	if (CustomMovementMode == CustomMoveVault)
	{
		PhysVault(DeltaTime, Iterations);
		return;
	}
	switch (GetDropStage())
	{
	case EIronveilDropStage::Boarding:
		PhysBoarding();
		break;
	case EIronveilDropStage::Aboard:
		PhysAboard(DeltaTime);
		break;
	case EIronveilDropStage::FreeFall:
	case EIronveilDropStage::Canopy:
		PhysDrop(DeltaTime, Iterations);
		break;
	default:
		Super::PhysCustom(DeltaTime, Iterations);
		break;
	}
}

float UIronveilCharacterMovementComponent::GetVaultProgress() const
{
	const float Risen = Vault.Elapsed / GetVaultRiseSeconds();
	if (Risen < 1.f || !UpdatedComponent)
	{
		return FMath::Max(Risen, 0.f);
	}
	if (Vault.DownAt >= 0.f)
	{
		return 2.f + FMath::Min((Vault.Elapsed - Vault.DownAt) / VaultDownSeconds, 1.f);
	}
	const float Along = static_cast<float>((UpdatedComponent->GetComponentLocation() - Vault.From) | Vault.Way);
	return 1.f + FMath::Clamp((Along - Vault.RisenAt) / FMath::Max(GetVaultTurn() - Vault.RisenAt, 1.f), 0.f, 1.f);
}

float UIronveilCharacterMovementComponent::GetVaultTurn() const
{
	return FMath::Clamp(Vault.RisenAt + VaultSpeed * FMath::Max(VaultOverSeconds - GetVaultRiseSeconds(), 0.f), Vault.Back, Vault.Past);
}

float UIronveilCharacterMovementComponent::GetVaultDrop(float Along) const
{
	const float Share = Vault.DownAt < 0.f ? 0.f : FMath::Clamp((Vault.Elapsed - Vault.DownAt) / VaultDownSeconds, 0.f, 1.f);
	const float Down = Vault.Fall * Share * FMath::Lerp(VaultDownStart, 1.f, Share);
	// As the round underside lets it down past the far edge, and no faster.
	const float Radius = CharacterOwner->GetCapsuleComponent()->GetScaledCapsuleRadius();
	const float Clear = FMath::Max((Along - Vault.Back) / Vault.Slant, 0.f);
	return Clear >= Radius ? Down : FMath::Min(Down, VaultClearance - 1.f + Radius - FMath::Sqrt(FMath::Square(Radius) - FMath::Square(Clear)));
}

float UIronveilCharacterMovementComponent::GetVaultOnSpeed(float Along) const
{
	if (Along >= Vault.Past)
	{
		return (Acceleration | Vault.Way) > 0.0 ? VaultSpeed : VaultExitSpeed;
	}
	const float RiseSeconds = GetVaultRiseSeconds();
	return Vault.Elapsed < RiseSeconds || Vault.DownAt >= 0.f ? VaultSpeed
		: FMath::Clamp((Vault.Back - Vault.RisenAt) / FMath::Max(VaultOverMostSeconds - RiseSeconds, 0.05f), VaultSpeed, VaultSpeed * VaultOverFastest);
}

float UIronveilCharacterMovementComponent::FindVaultFall() const
{
	const UCapsuleComponent* Capsule = CharacterOwner->GetCapsuleComponent();
	FCollisionQueryParams Params(SCENE_QUERY_STAT(IronveilVaultDown), /*bTraceComplex*/ false, CharacterOwner);
	FCollisionResponseParams Response;
	InitCollisionParams(Params, Response);
	const ECollisionChannel Channel = UpdatedComponent->GetCollisionObjectType();
	const FCollisionShape Body = FCollisionShape::MakeCapsule(Capsule->GetScaledCapsuleRadius(), Capsule->GetScaledCapsuleHalfHeight());
	// Where the body comes down, clear of what it went over. Looked for straight below it, a trunk's round side or a
	// foot that stands out was the ground: the body was let go there, and sank past it with nothing but its weight.
	const FVector Here = UpdatedComponent->GetComponentLocation();
	const float Along = static_cast<float>((Here - Vault.From) | Vault.Way);
	FVector There = Here + Vault.Way * FMath::Max(Vault.Past - Along, VaultSpeed * VaultDownSeconds);
	FHitResult Hit;
	if (GetWorld()->SweepSingleByChannel(Hit, Here, There, UpdatedComponent->GetComponentQuat(), Channel, Body, Params, Response))
	{
		There = Hit.Location;
	}
	if (!GetWorld()->SweepSingleByChannel(Hit, There, There - FVector(0.f, 0.f, VaultPutDownFrom), UpdatedComponent->GetComponentQuat(), Channel, Body, Params, Response))
	{
		return 0.f;
	}
	const float Top = static_cast<float>(Vault.From.Z) + Vault.Rise + Capsule->GetScaledCapsuleHalfHeight();
	return FMath::Max(Top - static_cast<float>(Hit.Location.Z), 0.f) + VaultIntoGround;
}

bool UIronveilCharacterMovementComponent::IsTucked() const
{
	return bGoingOver || (IsCrouching() && !bWantsToCrouch && !bLacksRoomToStand);
}

void UIronveilCharacterMovementComponent::PhysVault(float DeltaTime, int32 Iterations)
{
	if (DeltaTime <= 0.f)
	{
		return;
	}
	const float RiseSeconds = GetVaultRiseSeconds();
	const bool bWasRisen = Vault.Elapsed >= RiseSeconds;
	Vault.Elapsed += DeltaTime;
	const bool bRisen = Vault.Elapsed >= RiseSeconds;
	const UCapsuleComponent* Capsule = CharacterOwner->GetCapsuleComponent();
	const FVector Location = UpdatedComponent->GetComponentLocation();
	const FVector Feet = Location - FVector(0.f, 0.f, Capsule->GetScaledCapsuleHalfHeight());
	const float Along = static_cast<float>((Feet - Vault.From) | Vault.Way);
	if (!bWasRisen)
	{
		Vault.RisenAt = Along;
	}
	const bool bProxy = CharacterOwner->GetLocalRole() == ROLE_SimulatedProxy;
	const float OnSpeed = GetVaultOnSpeed(Along);
	const float Beyond = Along + OnSpeed * DeltaTime - GetVaultTurn();
	if (bRisen && Vault.DownAt < 0.f && Beyond > 0.f && (bProxy || IsCrouching()))
	{
		// From the moment inside this step on at which it came to the far edge: the same way down at every frame rate.
		Vault.DownAt = Vault.Elapsed - FMath::Min(Beyond / OnSpeed, DeltaTime);
		Vault.Fall = bProxy ? 0.f : FindVaultFall();
	}
	FHitResult Hit;
	if (bProxy)
	{
		// Where the server says, and on at the speed it had until it says more: it also says when this ends.
		SafeMoveUpdatedComponent(Velocity * DeltaTime, UpdatedComponent->GetComponentQuat(), /*bSweep*/ true, Hit);
		return;
	}

	// Up, and on at once: only as close as the round underside may come to the top's edge until it is over it. Then down
	// again round the far edge in the same way: carried on level until it was clear of it, the body hung in the air.
	const float Share = FMath::SmoothStep(0.f, 1.f, FMath::Min(Vault.Elapsed / RiseSeconds, 1.f));
	float Height = Vault.Rise * Share;
	const float Radius = Capsule->GetScaledCapsuleRadius();
	const float Under = Vault.Rise - VaultClearance - Height;
	const float Step = OnSpeed * DeltaTime;
	float Limit = Along + Step;
	if (Under > 0.f)
	{
		const float Depth = FMath::Min(Under, Radius);
		Limit = Vault.Face - FMath::Sqrt(Depth * (2.f * Radius - Depth)) * Vault.Slant - 2.f;
	}
	else if (!bRisen || !IsCrouching())
	{
		// Clear of the edge, but not off the far side before the rise and the tuck are done.
		Limit = FMath::Max(Vault.Past - 2.f, 0.f);
	}
	const float NewAlong = FMath::Max(Along, FMath::Min(Along + Step, Limit));
	const bool bDown = Vault.DownAt >= 0.f;
	if (bDown)
	{
		Height = FMath::Max(Height - GetVaultDrop(NewAlong), static_cast<float>(Feet.Z - Vault.From.Z) - VaultDownSpeed * DeltaTime);
	}
	const FVector Target = Vault.From + Vault.Aside * Share + Vault.Way * NewAlong + FVector(0.f, 0.f, Height);
	const FVector Delta = Target - Feet;
	SafeMoveUpdatedComponent(Delta, UpdatedComponent->GetComponentQuat(), /*bSweep*/ true, Hit);
	const auto GetFeetUp = [this, &Location, &Feet]() { return static_cast<float>(UpdatedComponent->GetComponentLocation().Z - Location.Z + Feet.Z - Vault.From.Z); };
	const float Ground = Vault.Rise - Vault.Fall;
	bool bLands = false;
	float Left = 0.f;
	if (Hit.IsValidBlockingHit())
	{
		bLands = bDown && IsWalkable(Hit) && ((Vault.Fall > 0.f && GetFeetUp() < Ground + VaultNearGround) || Vault.Elapsed - Vault.DownAt >= VaultDownSeconds);
		Left = 1.f - Hit.Time;
		if (!bLands)
		{
			// Going up, against something that stands out of the face or on rising ground; going down, against what it has
			// just crossed where that reaches further than it did in the middle: along it, and on. Let go there, the body
			// hung over the far side with no speed downward.
			SlideAlongSurface(Delta, Left, Hit.Normal, Hit, /*bHandleImpact*/ false);
		}
	}
	const FVector Moved = UpdatedComponent->GetComponentLocation() - Location;
	Velocity = Moved / DeltaTime;
	const float DownSpeed = FMath::Clamp(static_cast<float>(-Delta.Z) / DeltaTime, 0.f, VaultDownSpeed);
	if (bLands)
	{
		EndVault(DownSpeed);
		StartNewPhysics(DeltaTime * Left, Iterations);
	}
	else if (Vault.Elapsed > VaultMaxSeconds || (bRisen && Moved.Size() < VaultLeastOn * Delta.Size()))
	{
		// Someone has stepped into its way over the top, or it runs long.
		EndVault(0.f);
	}
	else if (bDown && Vault.Fall <= 0.f && NewAlong >= Vault.Past - 0.1f)
	{
		EndVault(VaultLetGoSpeed);
	}
	else if (bDown && Vault.Fall > 0.f && GetFeetUp() <= Ground + 0.1f)
	{
		// The ground is further down than it was where the body was to come down: on to there, unless it is as good as reached.
		const float Fall = FindVaultFall();
		if (Fall > Vault.Fall + VaultNearGround)
		{
			Vault.Fall = Fall;
		}
		else
		{
			EndVault(DownSpeed);
		}
	}
}

void UIronveilCharacterMovementComponent::EndVault(float DownSpeed)
{
	Velocity = Vault.Way * GetVaultOnSpeed(Vault.Past) - FVector(0.f, 0.f, DownSpeed);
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
	// On the way aboard and in the plane everyone goes by their own clock: the server has nothing to put right.
	const EIronveilDropStage DropStage = GetDropStage();
	bIgnoreClientMovementErrorChecksAndCorrection = DropStage == EIronveilDropStage::Aboard || DropStage == EIronveilDropStage::Boarding;
	// Another machine's player goes aboard by this machine's clock too, in the pictures with word from the server as in the others.
	bNetworkSkipProxyPredictionOnNetUpdate = DropStage != EIronveilDropStage::Boarding && GetDefault<UIronveilCharacterMovementComponent>(GetClass())->bNetworkSkipProxyPredictionOnNetUpdate;
	if (DropStage == EIronveilDropStage::Boarding)
	{
		BoardingSince = GetWorld()->GetTimeSeconds();
		BoardingOffset.Reset();
		BoardingPose = FIronveilBoarderPose();
		BoardingPose.bInAir = PreviousMovementMode == MOVE_Falling;
	}
	if (AIronveilCharacter* Owner = Cast<AIronveilCharacter>(CharacterOwner))
	{
		Owner->HandleDropStageChanged();
	}
	bGoingOver = IsVaulting() || (bGoingOver && IsFalling());
	if (IsVaulting())
	{
		// Tucking keeps the feet where they are, as on the ground: the vault goes by their height.
		bCrouchMaintainsBaseLocation = true;
	}
	if (IsVaulting() && CharacterOwner && CharacterOwner->GetLocalRole() == ROLE_SimulatedProxy)
	{
		// Another machine's player: the same wall, found from where the vault is first seen, for the pose over it.
		if (FVaultState Seen; FindVault(Seen))
		{
			Vault = Seen;
		}
		else
		{
			Vault = FVaultState();
			Vault.From = UpdatedComponent->GetComponentLocation() - FVector(0.f, 0.f, CharacterOwner->GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
			Vault.Way = UpdatedComponent->GetForwardVector().GetSafeNormal2D();
			Vault.Rise = VaultUnseenRise;
			Vault.Back = VaultUnseenPast - CharacterOwner->GetCapsuleComponent()->GetScaledCapsuleRadius();
			Vault.Past = VaultUnseenPast;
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
	else if (GetDropStage() != EIronveilDropStage::None)
	{
		Mode = GetDropStage() == EIronveilDropStage::Boarding ? TEXT("boarding") : GetDropStage() == EIronveilDropStage::Aboard ? TEXT("aboard") : (GetDropStage() == EIronveilDropStage::FreeFall ? TEXT("dive") : TEXT("canopy"));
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
	FVaultState Found;
	return CharacterOwner && IsMovingOnGround() && !IsProne() && !IsWading() && FindVault(Found);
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
		// Down from a vault, a move ends still in its tuck: braked to a crouched walk there, the run began anew.
		const bool bTucked = IsTucked();
		// Crouched (the engine's crouch speed) is the slowest stance, whether aiming or not.
		if ((bIsAiming || bIsFiring) && (!IsCrouching() || bTucked))
		{
			return bIsAiming ? AimWalkSpeed : FireWalkSpeed;
		}
		if (bTucked)
		{
			return MaxWalkSpeed;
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
	bOnlyDives = (Flags & FlagOnlyDives) != 0;
	bIsFiring = (Flags & FlagFiring) != 0;

	// The server learns a remote player's aim only from their moves; mirror it so spread and other clients agree.
	if (CharacterOwner && CharacterOwner->GetLocalRole() == ROLE_Authority)
	{
		if (AIronveilCharacter* IronveilCharacter = Cast<AIronveilCharacter>(CharacterOwner))
		{
			IronveilCharacter->SetAimingFromMovement(bIsAiming);
			if (bIsFiring)
			{
				SilentShots = 0;
			}
			else if (SilentShots >= MostSilentShots)
			{
				bIsFiring = IronveilCharacter->IsSlowedByFire();
			}
		}
	}
}

bool UIronveilCharacterMovementComponent::ClientUpdatePositionAfterServerUpdate()
{
	// Replaying saved moves rewrites these flags; keep the player's current input, as the engine does for crouch.
	const bool bRealWantsToSprint = bWantsToSprint;
	const bool bRealAiming = bIsAiming;
	const bool bRealWantsToProne = bWantsToProne;
	const bool bRealOnlyDives = bOnlyDives;
	const bool bRealFiring = bIsFiring;
	const bool bRealPressedJump = CharacterOwner && CharacterOwner->bPressedJump;

	const bool bResult = Super::ClientUpdatePositionAfterServerUpdate();

	bWantsToSprint = bRealWantsToSprint;
	bIsAiming = bRealAiming;
	bWantsToProne = bRealWantsToProne;
	bOnlyDives = bRealOnlyDives;
	bIsFiring = bRealFiring;
	// The engine keeps a press that a replay ended with, for a single move. Held in the air it would never be let go.
	if (GetDropStage() != EIronveilDropStage::None)
	{
		CharacterOwner->bPressedJump = bRealPressedJump;
	}
	return bResult;
}

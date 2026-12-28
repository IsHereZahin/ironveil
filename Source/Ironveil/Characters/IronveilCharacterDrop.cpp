// The jump from the plane: what AIronveilCharacter shows of it. How the body moves is in IronveilCharacterMovementDrop.cpp.
#include "Characters/IronveilCharacter.h"

#include "Animation/AnimInstance.h"
#include "Camera/CameraComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Characters/IronveilCameraArm.h"
#include "Characters/IronveilCharacterMovementComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Core/IronveilLog.h"
#include "Drop/IronveilBoardingSteps.h"
#include "Drop/IronveilCanopyComponent.h"
#include "Drop/IronveilDropAir.h"
#include "Drop/IronveilDust.h"
#include "Drop/IronveilPackComponent.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "GameFramework/SpringArmComponent.h"
#include "GameModes/IronveilGameState.h"
#include "Kismet/GameplayStatics.h"
#include "PhysicsEngine/BodyInstance.h"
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
	/** Out of the door the view goes to this far behind the body, over the plane's tail (FIronveilDropView::Leave). */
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
	/**
	 * Over the wearer by the first height while the player looks this far down (degrees) or less, by the second from there on.
	 * The wing is a thin arc: from level with it nothing shows but its edge. So its underside is seen from well below, its top
	 * from well above, and the eye is quickly past what lies between.
	 */
	const FVector2f CanopyRise(75.f, 195.f);
	const FVector2f CanopyRiseLook(12.f, 24.f);
	/** Leaning over this far (degrees) it takes more room: so much farther back, and that far toward the side it leans to. */
	const FVector2f CanopyLeans(12.f, 30.f);
	constexpr float LeaningArm = 100.f;
	constexpr float LeaningAside = 60.f;
	/** The canopy's pull as it fills: the view sinks this far with the body and comes back. */
	constexpr float Jolt = 40.f;
	constexpr float JoltFrom = 0.25f;
	constexpr float JoltSeconds = 0.4f;
	/** The leaves between the eye and the player begin to thin at the first height over the ground and are out of the way at the second (cm). */
	const FVector2f LeavesClearFrom(3000.f, 2000.f);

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
	/** It sets off slowly: out of the door the view would else be thrown at the ground. */
	constexpr float LookEasesIn = 0.6f;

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

	/** Hanging, the body is in line with its canopy, and follows it closely; on the ground what is left of that is gone as soon (per second). */
	constexpr float HangRate = 16.f;
	/** Over the land it faces the way it goes, once it goes any way at all (cm/s). */
	constexpr float FacesWayFrom = 100.f;

	/**
	 * Another machine's player is drawn a moment behind where they are: their knees give way when the drawn feet are down to
	 * this over the ground (cm), and no later than so long after the server's word (seconds).
	 */
	constexpr float DownWhenUnder = 18.f;
	constexpr float LandingHeldAtMost = 0.25f;
	/** Going faster than this then (cm/s) they run on; of the player here and the bots the stick tells it. */
	constexpr float RunsOnFrom = 450.f;
	constexpr float MovesFrom = 150.f;

	void PlayDropSound(const AActor& Player, const TCHAR* Name)
	{
		if (USoundBase* const Sound = Cast<USoundBase>(FSoftObjectPath(FString::Printf(TEXT("/Game/Items/Sounds/%s.%s"), Name, Name)).TryLoad()))
		{
			UGameplayStatics::PlaySoundAtLocation(&Player, Sound, Player.GetActorLocation());
		}
	}

	/**
	 * Pale brown, the dry earth's under the grass, off roofs and floors a light grey, half of its hue the roof's own, and off
	 * tarmac and concrete far lighter than those are, or it would not show there. Redder than they are to look: the picture as
	 * a whole takes red out of what gives its own light.
	 */
	const FLinearColor LandingDust(0.43f, 0.313f, 0.192f);
	const FLinearColor LandingDustHard(0.429f, 0.382f, 0.319f);
	const FLinearColor LandingDustPaved(0.62f, 0.58f, 0.52f);
	constexpr float LandingDustHue = 0.5f;
	/**
	 * The puffs beside the boots, set down gently and as fast as it goes: how wide both together, how thick and how long.
	 * Brief, and between them the ground lies free: whoever lands must see what they stand on, and whoever is there already.
	 */
	const FVector2f LandingDustSizes(180.f, 210.f);
	const FVector2f LandingDustThickness(0.5f, 0.56f);
	constexpr float LandingDustPavedThickness = 0.65f;
	const FVector2f LandingDustSeconds(0.45f, 0.5f);
	/** Coming down at full speed it is carried on with the body, this fast (cm/s). */
	constexpr float LandingDustDrift = 120.f;
	/** From this haste on the body rolls. */
	constexpr float LandingRolls = 0.5f;

	/** What a body coming down throws up, going toward Ahead; Haste from 0, a step on to the ground, to 1. */
	void ThrowLandingDust(UWorld& World, const FVector& Feet, const FVector& Ahead, float Haste)
	{
		IronveilDust::FPuff Puff;
		Puff.Where = Feet;
		Puff.Facing = Ahead;
		Puff.Color = LandingDust;
		Puff.HardColor = LandingDustHard;
		Puff.PavedColor = LandingDustPaved;
		Puff.GroundHue = LandingDustHue;
		Puff.Size = FMath::Lerp(LandingDustSizes.X, LandingDustSizes.Y, Haste);
		Puff.Thickness = FMath::Lerp(LandingDustThickness.X, LandingDustThickness.Y, Haste);
		Puff.PavedThickness = LandingDustPavedThickness;
		Puff.Seconds = FMath::Lerp(LandingDustSeconds.X, LandingDustSeconds.Y, Haste);
		Puff.Drift = Ahead * (LandingDustDrift * Haste);
		IronveilDust::Throw(World, Puff);
	}

	/** Under the canopy and no higher than this (cm), the player's own machine may have them down already. */
	constexpr float AsGoodAsDown = 300.f;

	/** Down again, the pack slips off as the last of the canopy goes, or as the body comes up out of its roll. */
	constexpr float PackOffAfter = 0.3f;
	constexpr float PackOffAfterRoll = 0.6f;

	/**
	 * Shot in the air, a body has nothing under it to topple over, and joints with no weight on them keep the pose they are
	 * in. So each part is let go with a way of its own (out to its side, ahead, up; cm/s), one leg ahead and the other back
	 * by Apart, and trails after the trunk, held back by the air by so much more at the speed the fall begins with (cm/s^2).
	 * The air holds the arms back as hard as the legs, each about the body's middle: with the legs held harder it swung round
	 * in a second, head down and stretched like somebody diving. So it falls trunk first, limbs trailing.
	 */
	struct FLimpPart
	{
		const TCHAR* Bone;
		FVector LetGo;
		float Apart;
		float Trails;
	};
	const FLimpPart LimpParts[] = {
		{ TEXT("head"), FVector(0.0, 120.0, -80.0), 0.f, 250.f },
		{ TEXT("upperarm"), FVector::ZeroVector, 0.f, 300.f }, { TEXT("lowerarm"), FVector(90.0, 40.0, -120.0), 0.f, 600.f }, { TEXT("hand"), FVector(200.0, 80.0, -260.0), 0.f, 900.f },
		{ TEXT("thigh"), FVector::ZeroVector, 60.f, 20.f }, { TEXT("calf"), FVector(0.0, 0.0, 30.0), -70.f, 120.f }, { TEXT("foot"), FVector::ZeroVector, -120.f, 220.f } };
	/** The shot throws the whole of it over backward and to one side (radians a second); no slower than this counts for the air (cm/s). */
	const FVector2D LimpTumble(-1.7, 1.3);
	constexpr double LimpSlowest = 1200.0;
	/** In the air a part keeps its turning, or the tumble would die away in a second; enough that it lies still on the ground. */
	constexpr float LimpTurnDamping = 0.2f;
	/** The fingers come off the brakes within this long. */
	constexpr float LimpLetsGo = 0.15f;

	/** A landing goes on over a fall from no higher than this (cm), off what stands in a yard, not off a roof; and is over within so long (seconds). */
	constexpr float StepsOffUnder = 110.f;
	constexpr float StepsOffWithin = 1.f;

	/**
	 * Falling or under a canopy, another body this near the eye is not drawn, nor one this near the line from it to the viewer's
	 * own player: a body to the body, a wing to the other's body and a wing to the wing (two half spans); a wing's middle hangs
	 * so far over the body's. Once gone, not again until it is that much farther off (cm). Players pass through one another up
	 * there, and one going through one's own wing hides the way down. Lower than the last of them everybody shows: down there
	 * they can fight.
	 */
	constexpr double InWayOfEye = 900.0;
	constexpr double InWayOfPlayer = 250.0;
	constexpr double InWayWithCanopy = 550.0;
	constexpr double InWayBothCanopies = 650.0;
	constexpr double CanopyMiddle = 450.0;
	constexpr double OutOfWayAgain = 200.0;
	constexpr float EverybodyShowsUnder = 2500.f;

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

bool AIronveilCharacter::IsOffDuty() const
{
	const AIronveilGameState* State = GetWorld() ? GetWorld()->GetGameState<AIronveilGameState>() : nullptr;
	return State && State->IsBeforeFlight();
}

bool AIronveilCharacter::MayDraw() const
{
	const EIronveilDropStage Stage = GetDropStage();
	return IsAlive() && !IsOffDuty() && Stage != EIronveilDropStage::Boarding && Stage != EIronveilDropStage::Aboard;
}

bool AIronveilCharacter::MayUseHands() const
{
	const EIronveilDropStage Stage = GetDropStage();
	return MayDraw() && (Stage == EIronveilDropStage::None || (Stage == EIronveilDropStage::Canopy && GetIronveilMovement()->GetHeightAboveGround() < AsGoodAsDown));
}

void AIronveilCharacter::GoAboard(const FIronveilBoarder& Way)
{
	if (HasAuthority())
	{
		Boarder = Way;
		if (UIronveilCharacterMovementComponent* Movement = GetIronveilMovement())
		{
			Movement->GoAboard();
		}
	}
}

void AIronveilCharacter::GoAboardWhenSent()
{
	UIronveilCharacterMovementComponent* Movement = GetIronveilMovement();
	if (Movement && Boarder.IsSet() && GetDropStage() == EIronveilDropStage::None && IsAlive() && IsOffDuty())
	{
		Movement->GoAboard();
	}
}

void AIronveilCharacter::PostNetReceiveLocationAndRotation()
{
	// On the way aboard this machine places them by its own clock; the server's word is as old as the connection is slow.
	if (GetDropStage() == EIronveilDropStage::Boarding)
	{
		GetCharacterMovement()->bNetworkUpdateReceived = true;
		return;
	}
	Super::PostNetReceiveLocationAndRotation();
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
	if (Stage == ShownDropStage || IsStillComingDown())
	{
		return;
	}
	const EIronveilDropStage Before = ShownDropStage;
	ShownDropStage = Stage;
	DropStageFor = 0.f;
	LandingHeldFor = 0.f;
	if (Before == EIronveilDropStage::Canopy && Stage == EIronveilDropStage::None)
	{
		Touchdown.Land(GetLocalRole() == ROLE_SimulatedProxy ? GetVelocity().SizeSquared2D() > FMath::Square(RunsOnFrom) : !GetIronveilMovement()->GetCurrentAcceleration().IsNearlyZero());
	}
	bOffTheRamp = Before == EIronveilDropStage::Aboard && Stage == EIronveilDropStage::FreeFall;

	// Aboard nobody is seen, hit or bumped into; in the air players pass through one another.
	const bool bAboard = Stage == EIronveilDropStage::Aboard;
	const bool bDown = !IsOverTheLand(Stage);
	SetActorEnableCollision(!bAboard && Stage != EIronveilDropStage::Boarding);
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
		if (!bDown)
		{
			GetReadyToDrop();
			WearPack(Stage == EIronveilDropStage::Canopy);
		}
		GetMesh()->SetHiddenInGame(bAboard, /*bPropagateToChildren*/ true);
		if (Canopy)
		{
			// Whatever kept it out of somebody's view on the way down (KeepOutOfViewersWay).
			Canopy->SetHiddenInGame(false);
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
			if (!GetIronveilMovement()->IsWading())
			{
				ThrowLandingDust(*GetWorld(), GetActorLocation() - FVector(0.f, 0.f, GetCapsuleComponent()->GetScaledCapsuleHalfHeight()),
					GetActorForwardVector(), Before == EIronveilDropStage::Canopy && Canopy ? Canopy->GetHaste() : 1.f);
			}
		}
	}

	if (bDown && (Before == EIronveilDropStage::FreeFall || Before == EIronveilDropStage::Canopy) && IsAlive() && IsLocallyControlled())
	{
		// On the ground: the stick already works, and the hands take the weapon.
		StopJumping();
		Equipment->EquipNextWeapon();
	}
}

void AIronveilCharacter::GetReadyToDrop()
{
	if (!Canopy)
	{
		Canopy = NewObject<UIronveilCanopyComponent>(this, TEXT("Canopy"), RF_Transient);
		Canopy->HangFrom(GetCapsuleComponent(), GetMesh());
		Canopy->RegisterComponent();
	}
	DropPoses.Load();
}

void AIronveilCharacter::WearPack(bool bOpen)
{
	if (!Pack)
	{
		Pack = NewObject<UIronveilPackComponent>(this, TEXT("Pack"), RF_Transient);
		Pack->SetupAttachment(GetMesh());
		Pack->RegisterComponent();
	}
	Pack->Wear(*GetMesh(), bOpen);
}

uint32 AIronveilCharacter::GetDropSeed() const
{
	return static_cast<uint32>(GetPlayerState() ? GetPlayerState()->GetPlayerId() : GetUniqueID());
}

TOptional<float> AIronveilCharacter::UpdateDropFacing(float DeltaSeconds)
{
	const UIronveilCharacterMovementComponent& Movement = *GetIronveilMovement();
	const EIronveilDropStage Stage = Movement.GetDropStage();
	if (!IsOverTheLand(Stage))
	{
		bFallBegun = false;
		return TOptional<float>();
	}
	const FVector Going = GetVelocity();
	const float Way = Going.SizeSquared2D() > FMath::Square(FacesWayFrom) ? static_cast<float>(Going.ToOrientationRotator().Yaw) : BodyFacing.GetYaw();
	if (Stage == EIronveilDropStage::Aboard)
	{
		// Unseen: as it is to face when it leaves the ramp.
		return Way;
	}
	if (!bFallBegun)
	{
		bFallBegun = true;
		DropFall.Begin(Way, GetDropSeed());
	}
	if (Stage == EIronveilDropStage::Canopy)
	{
		DropFall.Fly(Way, DeltaSeconds);
		return DropFall.GetYaw();
	}
	FIronveilFalling::FInput Input;
	Input.Velocity = Going;
	Input.ViewYaw = static_cast<float>(GetActorRotation().Yaw);
	if (GetLocalRole() != ROLE_SimulatedProxy)
	{
		Input.Stick = Movement.GetDropStick();
		Input.bDives = Movement.GetDropState().bHeld && !Movement.GetDropState().bSpent;
	}
	DropFall.Fall(Input, DeltaSeconds);
	return DropFall.GetYaw();
}

float AIronveilCharacter::GetDrawnOver() const
{
	return GetLocalRole() == ROLE_SimulatedProxy ? static_cast<float>(GetMesh()->GetRelativeLocation().Z - GetBaseTranslationOffset().Z) : 0.f;
}

bool AIronveilCharacter::IsStillComingDown() const
{
	// How far off the drawn body is is known only after this frame's move, not yet as the mode changes.
	return GetLocalRole() == ROLE_SimulatedProxy && ShownDropStage == EIronveilDropStage::Canopy && GetDropStage() == EIronveilDropStage::None && IsAlive()
		&& LandingHeldFor < LandingHeldAtMost && (LandingHeldFor <= 0.f || GetDrawnOver() > DownWhenUnder);
}

void AIronveilCharacter::UpdateDropMoves(float DeltaSeconds)
{
	if (IsStillComingDown())
	{
		LandingHeldFor += DeltaSeconds;
		HandleDropStageChanged();
	}
	UpdateTouchdown(DeltaSeconds);
	if (UAnimInstance* Body = GetMesh()->GetAnimInstance(); Body && IsAlive())
	{
		const FIronveilBoarderPose& Way = GetIronveilMovement()->GetBoardingPose();
		// Sent aboard, but not yet put on their way: no seat to go down on.
		const int32 Seat = Way.Feet.IsZero() ? INDEX_NONE : static_cast<int32>(Boarder.Seat);
		DropPoses.Update(*Body, ShownDropStage, { GetVelocity(), static_cast<float>(DropLean.Roll), DropFall.IsFlaring(), DropFall.IsDiving(), Touchdown.IsRolling(), GetDropSeed(), Seat, Way.Along, Way.SitsIn, DeltaSeconds });
#if !UE_BUILD_SHIPPING
		// MoveLog|down|frame|time|age|mode|velZ|speed2D|reachedAt|runsOn|rolls|facesView|crouched|floor|montage|position: the
		// first second on the ground out of the canopy, for what the body shows of it and what puts an end to that.
		constexpr float LoggedFor = 1.f;
		if (Touchdown.IsDown() && Touchdown.GetAge() < LoggedFor && IsLocallyControlled() && IsPlayerControlled() && UIronveilCharacterMovementComponent::IsMoveLogOn())
		{
			const UIronveilCharacterMovementComponent& Movement = *GetIronveilMovement();
			const UAnimMontage* const Shown = Body->GetCurrentActiveMontage();
			UE_LOG(LogIronveil, Log, TEXT("MoveLog|down|%llu|%.4f|%.3f|%s|%.1f|%.1f|%.0f|%d|%d|%d|%d|%s|%s|%.3f"), static_cast<uint64>(GFrameCounter), GetWorld()->GetTimeSeconds(), Touchdown.GetAge(),
				*Movement.GetMovementName(), GetVelocity().Z, GetVelocity().Size2D(), Touchdown.GetDownSpeed(), Touchdown.RunsOn() ? 1 : 0, Touchdown.IsRolling() ? 1 : 0, BodyFacing.IsFacingView() ? 1 : 0, bIsCrouched ? 1 : 0,
				*GetNameSafe(Movement.CurrentFloor.HitResult.GetComponent()), *GetNameSafe(Shown), Shown ? Body->Montage_GetPosition(Shown) : 0.f);
		}
#endif
	}
}

void AIronveilCharacter::UpdateTouchdown(float DeltaSeconds)
{
	const UIronveilCharacterMovementComponent& Movement = *GetIronveilMovement();
	if (ShownDropStage == EIronveilDropStage::Canopy)
	{
		const bool bDown = Movement.GetDropStage() == EIronveilDropStage::None;
		Touchdown.ComeDown(GetDrawnOver() + (bDown ? 0.f : Movement.GetHeightAboveGround()), static_cast<float>(-GetVelocity().Z), GetDropSeed(), DeltaSeconds);
	}
	else if (ShownDropStage == EIronveilDropStage::None)
	{
		const bool bMoves = GetLocalRole() == ROLE_SimulatedProxy ? GetVelocity().SizeSquared2D() > FMath::Square(DropStageFor > LandingHeldAtMost ? MovesFrom : RunsOnFrom)
			: !Movement.GetCurrentAcceleration().IsNearlyZero();
		// Down on a crate or a gas bottle and off it with the next step: still the same landing, and no end to a roll.
		const bool bStepsOff = Touchdown.IsDown() && Touchdown.GetAge() < StepsOffWithin && Movement.IsFalling() && GetVelocity().Z <= 0.0 && Movement.GetHeightAboveGround() < StepsOffUnder;
		const bool bFights = BodyFacing.IsFacingView() || bIsCrouched || !(Movement.IsMovingOnGround() || bStepsOff);
		const FHitResult& Floor = Movement.CurrentFloor.HitResult;
		const FVector Up = Movement.CurrentFloor.IsWalkableFloor() ? FVector(Floor.ImpactNormal) : FVector::UpVector;
		Touchdown.Stand({ bMoves, bFights, BodyFacing.GetTurnLeft(), BodyFacing.GetTurnsIn() }, { FVector2D(GetMesh()->GetComponentLocation()), BodyFacing.GetYaw() },
			(BodyFacing.GetRotation().Quaternion() * GetBaseRotationOffset()).UnrotateVector(Up), DeltaSeconds);
	}
}

FIronveilBodyTouch AIronveilCharacter::GetDropTouch() const
{
	if (!IsAlive())
	{
		return FIronveilBodyTouch();
	}
	return IsOverTheLand(ShownDropStage) && DropFall.IsBlown() ? DropFall.GetTouch() : Touchdown.GetTouch();
}

void AIronveilCharacter::FallFromAir(const FVector& Going)
{
	if (!GoLimp())
	{
		return;
	}
	USkeletalMeshComponent* const Body = GetMesh();
	Body->SetHiddenInGame(false, /*bPropagateToChildren*/ true);
	if (UAnimInstance* const Pose = Body->GetAnimInstance())
	{
		Pose->StopAllMontages(LimpLetsGo);
	}
	// It comes down on the land at up to 40 m/s: through it, from one picture to the next.
	Body->SetAllUseCCD(true);
	const FQuat Facing = FRotator(0.f, BodyFacing.GetYaw(), 0.f).Quaternion();
	const double Over = GetDropSeed() % 2 == 0 ? 1.0 : -1.0;
	const FVector Tumble = Facing.RotateVector(FVector(LimpTumble.Y * Over, LimpTumble.X, 0.0));
	const FVector Middle = Body->GetBoneLocation(TEXT("pelvis"));
	for (FBodyInstance* const Part : Body->Bodies)
	{
		if (Part)
		{
			Part->SetLinearVelocity(Going + FVector::CrossProduct(Tumble, Part->GetCOMPosition() - Middle), /*bAddToCurrent*/ false);
			Part->SetAngularVelocityInRadians(Tumble, /*bAddToCurrent*/ false);
			Part->AngularDamping = LimpTurnDamping;
			Part->UpdateDampingProperties();
		}
	}
	const double Speed = FMath::Max(Going.Size(), LimpSlowest);
	for (const FLimpPart& Limp : LimpParts)
	{
		for (const double Side : { -1.0, 0.0, 1.0 })
		{
			const TCHAR* const Suffix = Side < 0.0 ? TEXT("_l") : Side > 0.0 ? TEXT("_r") : TEXT("");
			if (FBodyInstance* const Part = Body->GetBodyInstance(FName(FString(Limp.Bone) + Suffix)))
			{
				Part->AddImpulse(Facing.RotateVector(FVector(Limp.LetGo.Y + Limp.Apart * Side * Over, Limp.LetGo.X * Side, Limp.LetGo.Z)), /*bVelChange*/ true);
				Part->LinearDamping += static_cast<float>(Limp.Trails / Speed);
				Part->UpdateDampingProperties();
			}
		}
	}
}

bool AIronveilCharacter::IsInViewersWay() const
{
	const APlayerController* const Viewer = GetWorld()->GetFirstPlayerController();
	const AIronveilCharacter* const Seen = Viewer && Viewer->PlayerCameraManager ? Viewer->GetPawn<AIronveilCharacter>() : nullptr;
	const EIronveilDropStage SeenStage = Seen && Seen != this && Seen->IsAlive() ? Seen->GetDropStage() : EIronveilDropStage::None;
	if (SeenStage != EIronveilDropStage::FreeFall && SeenStage != EIronveilDropStage::Canopy)
	{
		return false;
	}
	const FVector Eye = Viewer->PlayerCameraManager->GetCameraLocation();
	const double More = GetMesh()->bHiddenInGame ? OutOfWayAgain : 0.0;
	const auto StandsBefore = [&Eye, More](const FVector& Place, const FVector& Own, double Clear)
	{
		return FMath::PointDistToSegmentSquared(Place, Eye, Own) < FMath::Square(Clear + More);
	};
	const FVector Body = GetActorLocation();
	const FVector OwnBody = Seen->GetActorLocation();
	const TOptional<FVector> Wing = GetWingMiddle();
	const TOptional<FVector> OwnWing = Seen->GetWingMiddle();
	const bool bInWay = FVector::DistSquared(Wing.Get(Body), Eye) < FMath::Square(InWayOfEye + More)
		|| StandsBefore(Body, OwnBody, InWayOfPlayer)
		|| (Wing.IsSet() && StandsBefore(Wing.GetValue(), OwnBody, InWayWithCanopy))
		|| (OwnWing.IsSet() && StandsBefore(Body, OwnWing.GetValue(), InWayWithCanopy))
		|| (Wing.IsSet() && OwnWing.IsSet() && StandsBefore(Wing.GetValue(), OwnWing.GetValue(), InWayBothCanopies));
	return bInWay && GetIronveilMovement()->GetHeightAboveGround() > EverybodyShowsUnder;
}

TOptional<FVector> AIronveilCharacter::GetWingMiddle() const
{
	if (ShownDropStage != EIronveilDropStage::Canopy)
	{
		return TOptional<FVector>();
	}
	// Leaning over in a turn it hangs far beside them.
	return GetActorLocation() + (Canopy ? Canopy->GetUpVector() : FVector::UpVector) * CanopyMiddle;
}

void AIronveilCharacter::KeepOutOfViewersWay()
{
	if (ShownDropStage != EIronveilDropStage::FreeFall && ShownDropStage != EIronveilDropStage::Canopy)
	{
		return;
	}
	if (const bool bInWay = IsInViewersWay(); bInWay != static_cast<bool>(GetMesh()->bHiddenInGame))
	{
		GetMesh()->SetHiddenInGame(bInWay, /*bPropagateToChildren*/ true);
		if (Canopy)
		{
			Canopy->SetHiddenInGame(bInWay);
		}
	}
}

FQuat AIronveilCharacter::UpdateDropPose(float DeltaSeconds)
{
	DropStageFor += DeltaSeconds;
	KeepOutOfViewersWay();
	if (Canopy)
	{
		Canopy->Follow(DeltaSeconds, BodyFacing.GetYaw(), GetVelocity());
	}
	if (IsOffDuty())
	{
		if (!Pack || !Pack->IsWorn())
		{
			GetReadyToDrop();
			WearPack(/*bOpen*/ false);
		}
	}
	else if (Pack && Pack->IsAway() && (!Canopy || Canopy->IsAway()))
	{
		// Out of sight: nothing has to follow the body, or be kept for it, for the rest of the match.
		Pack->DestroyComponent();
		Pack = nullptr;
		if (Canopy)
		{
			Canopy->DestroyComponent();
			Canopy = nullptr;
		}
	}
	else if (Pack && Pack->IsWorn() && ShownDropStage == EIronveilDropStage::None && DropStageFor > (Canopy && Canopy->GetHaste() > LandingRolls ? PackOffAfterRoll : PackOffAfter))
	{
		Pack->SlipOff(*GetMesh(), GetVelocity());
	}
	if (ShownDropStage == EIronveilDropStage::Canopy && IsLocallyControlled() && IsPlayerControlled())
	{
		LandingSpot.Update(*this, DeltaSeconds, GetActorLocation() - FVector(0.f, 0.f, GetCapsuleComponent()->GetScaledCapsuleHalfHeight()), GetVelocity(), GetIronveilMovement()->GetLand());
	}
	else
	{
		LandingSpot.Clear();
	}
	if (ShownDropStage == EIronveilDropStage::Boarding)
	{
		return UpdateBoardingPose();
	}
	const bool bDown = ShownDropStage == EIronveilDropStage::None;
	if (bDown && DropLean.IsZero())
	{
		return FQuat::Identity;
	}
	DropLean = ShownDropStage == EIronveilDropStage::FreeFall ? DropFall.GetLean()
		: FMath::RInterpTo(DropLean, Canopy && !bDown ? Canopy->GetWearerLean() : FRotator::ZeroRotator, DeltaSeconds, HangRate);
	// Straightened up to land, however the canopy still swings.
	const FQuat Tilt = (DropLean * (1.f - Touchdown.GetReach())).Quaternion();
	if (GetLocalRole() == ROLE_SimulatedProxy)
	{
		// Placed by the engine's smoothing.
		return Tilt;
	}
	if (bDown)
	{
		// On its feet again: about them, not about its middle.
		GetMesh()->SetRelativeLocation(GetBaseTranslationOffset());
	}
	else
	{
		// Lying down about its middle, not about its feet.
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

FQuat AIronveilCharacter::UpdateBoardingPose()
{
	// The soles are the capsule's bottom, which is put on the floor itself; a walking one floats a little over the ground, and
	// the body hangs that much lower in it. Another machine's player is placed by this machine's clock too: nothing to smooth.
	GetMesh()->SetRelativeLocation(FVector(0.f, 0.f, -GetCapsuleComponent()->GetUnscaledCapsuleHalfHeight()));
	const FIronveilBoarderPose& Pose = GetIronveilMovement()->GetBoardingPose();
	if (Pose.bUnseen != static_cast<bool>(GetMesh()->bHiddenInGame))
	{
		GetMesh()->SetHiddenInGame(Pose.bUnseen, /*bPropagateToChildren*/ true);
	}
	// In the seat it is the back that gives way to the aircraft, not the whole body (FIronveilSeated).
	DropLean = FRotator::ZeroRotator;
	if (Pose.Feet.IsZero())
	{
		return FQuat::Identity;
	}
	// The clips of walking to the seat and taking it hold the body about its place as the clock has it: for them the run's lean is let go.
	const float Led = Pose.bAboard ? 1.f : IronveilBoardingSteps::GetWalkShare(GetBoarder().Seat, Pose.Along);
	return FQuat::Slerp(FQuat::Identity, BodyFacing.GetRotation().Quaternion().Inverse() * Pose.Facing, Led);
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
			if (const AIronveilGameState* State = GetWorld()->GetGameState<AIronveilGameState>(); State && State->GetFlight().IsSet())
			{
				DropEye.Leave(State->GetFlight().GetLocation(State->GetServerWorldTimeSeconds()) - GetActorLocation(), View, State->GetFlight().GetDirection());
			}
			break;
		case EIronveilDropStage::Canopy:
			LookTarget = CanopyLook;
			DropEye.Open(CameraBoom->TargetArmLength, CameraBoom->SocketOffset);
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
	if (LookTarget != LastLookTarget)
	{
		LastLookTarget = LookTarget;
		LookTurnedFor = 0.f;
	}
	LookTurnedFor += DeltaSeconds;
	// Whoever looks round for themselves is left alone until the next stage.
	const bool bLeftAlone = View.Equals(LastLook, 0.05f);
	LookLeftFor = bLeftAlone ? LookLeftFor + DeltaSeconds : 0.f;
	bTurningLook = bTurningLook && bLeftAlone;
	if (bTurningLook)
	{
		View.Pitch = FMath::FInterpTo(FRotator::NormalizeAxis(View.Pitch), LookTarget, DeltaSeconds, LookRate * FMath::SmoothStep(0.f, LookEasesIn, LookTurnedFor));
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
	if (Stage == EIronveilDropStage::Boarding)
	{
		DropAir->Climb(State->GetDepartureSeconds());
		return;
	}
	const FIronveilFlight& Flight = State->GetFlight();
	const FVector Velocity = Stage == EIronveilDropStage::Aboard ? Flight.GetVelocity() : GetVelocity();
	DropAir->Update(DeltaSeconds, Stage, Movement->GetHeightAboveGround(), Flight.Start.Z, Flight.Height, Velocity, GetControlRotation());
}

void AIronveilCharacter::UpdateDropView(float DeltaSeconds)
{
	const EIronveilDropStage Stage = GetDropStage();
	// The way aboard has a view of its own (AIronveilPlayerCameraManager); only the air of its climb is the drop's.
	if (Stage == EIronveilDropStage::Boarding || (Stage == EIronveilDropStage::None && !bDropView))
	{
		UpdateDropAir(DeltaSeconds);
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
		const float Leaning = FMath::GetMappedRangeValueClamped(CanopyLeans, FVector2f(0.f, 1.f), FMath::Abs(static_cast<float>(DropLean.Roll)));
		const float LooksDown = -FRotator::NormalizeAxis(static_cast<float>(GetControlRotation().Pitch));
		const float Rise = FMath::Lerp(CanopyRise.X, CanopyRise.Y, FMath::SmoothStep(CanopyRiseLook.X, CanopyRiseLook.Y, LooksDown));
		Want = { CanopyArm + LeaningArm * Leaning, FVector(0.0, LeaningAside * Leaning * FMath::Sign(DropLean.Roll), Rise), 0.f, 3.f };
		if (DropEye.DrawBack(DropStageFor, Want.Arm, Want.Offset))
		{
			Want.Rate = 0.f;
		}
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
	// From the landing until the view is the shoulder's again. The stick and the weapon do not wait for it.
	float AtShoulder = 0.f;
	if (LandedFor > 0.f)
	{
		const bool bHurried = BodyFacing.IsFacingView() || IsViewedInFirstPerson() || CastChecked<UIronveilCameraArm>(CameraBoom)->GetRoom() < Shoulder.Arm;
		const FVector WayIn = Shoulder.Offset - LandedOffset + FVector(LandedArm - Shoulder.Arm, 0.0, 0.0);
		AtShoulder = DropEye.ComeIn(GetActorLocation(), WayIn, GetControlRotation(), bHurried, DeltaSeconds);
		Want.Arm = FMath::Lerp(LandedArm, Shoulder.Arm, AtShoulder);
		Want.Offset = FMath::Lerp(LandedOffset, Shoulder.Offset, AtShoulder);
	}
	else
	{
		DropEye.NoteFlight(GetActorLocation(), DeltaSeconds);
	}
	const float Pull = Stage == EIronveilDropStage::Canopy ? FMath::Clamp((DropStageFor - JoltFrom) / JoltSeconds, 0.f, 1.f) : 0.f;
	CameraBoom->TargetOffset = FVector(0.0, 0.0, -Jolt * FMath::Sin(UE_PI * FMath::Sqrt(Pull)));
	if (Stage == EIronveilDropStage::FreeFall)
	{
		if (bOffTheRamp)
		{
			CameraBoom->TargetOffset += DropEye.GetStillBehind(DropStageFor, GetControlRotation(), AboardArm - LeavingArm);
		}
		ViewTilt = FIronveilDropView::GetShake(GetWorld()->GetTimeSeconds(), static_cast<float>(GetVelocity().Size()));
	}
	// Nothing to bump into up there but the plane's own passengers.
	CameraBoom->bDoCollisionTest = Stage != EIronveilDropStage::Aboard;
	const float FieldOfView = ThirdPersonCamera->FieldOfView;
	const bool bUnderWing = Stage == EIronveilDropStage::Canopy && Canopy;
	if (bUnderWing)
	{
		CameraBoom->SocketOffset -= DropEye.GetWingAside();
	}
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
	if (bUnderWing)
	{
		const FRotator View = GetControlRotation();
		const FVector Eye = CameraBoom->GetComponentLocation() + View.RotateVector(CameraBoom->SocketOffset - FVector(CameraBoom->TargetArmLength, 0.0, 0.0));
		CameraBoom->SocketOffset += DropEye.KeepWingAside(Canopy->GetComponentTransform(), Eye, View, LookLeftFor, DeltaSeconds);
	}
	const float LeavesClear = LandedFor > 0.f ? 1.f - FMath::SmoothStep(0.5f, 1.f, AtShoulder)
		: bUnderWing ? FMath::GetMappedRangeValueClamped(LeavesClearFrom, FVector2f(0.f, 1.f), GetIronveilMovement()->GetHeightAboveGround()) : 0.f;
	DropEye.ClearLeaves(LeavesClear);
	ThirdPersonCamera->SetFieldOfView(FMath::FInterpTo(FieldOfView, HipFieldOfView + Want.Wider, DeltaSeconds, 4.f));

	if (AtShoulder >= 1.f)
	{
		bDropView = false;
		LandedFor = 0.f;
	}
}

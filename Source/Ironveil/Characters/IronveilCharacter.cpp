#include "Characters/IronveilCharacter.h"

#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimSequenceBase.h"
#include "Camera/CameraComponent.h"
#include "Characters/ContactShade.h"
#include "Characters/IronveilCameraArm.h"
#include "Characters/IronveilCharacterMovementComponent.h"
#include "Characters/OwnLook.h"
#include "Characters/UniformPaint.h"
#include "Combat/ArmorComponent.h"
#include "Combat/DamagePipeline.h"
#include "Combat/HealthComponent.h"
#include "Combat/LagCompensation.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/SphereComponent.h"
#include "Core/IronveilCollision.h"
#include "Core/IronveilGameplayTags.h"
#include "Core/IronveilLog.h"
#include "DrawDebugHelpers.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/GameStateBase.h"
#include "Items/LootBox.h"
#include "Player/IronveilPlayerState.h"
#include "TimerManager.h"
#include "Weapons/WeaponEffects.h"
#include "World/IronveilMapInfo.h"
#include "World/WaterRipple.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/SpringArmComponent.h"
#include "GameModes/IronveilGameState.h"
#include "HAL/IConsoleManager.h"
#include "Inventory/InventoryComponent.h"
#include "Items/HealingDefinition.h"
#include "Items/ItemPickup.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Net/UnrealNetwork.h"
#include "PhysicsEngine/BodyInstance.h"
#include "Player/IronveilPlayerState.h"
#include "TimerManager.h"
#include "Weapons/EquipmentComponent.h"
#include "Weapons/IronveilWeapon.h"
#include "Weapons/ThrowComponent.h"
#include "Weapons/WeaponCarryComponent.h"
#include "Weapons/WeaponDefinition.h"

namespace
{
	// The Rigger (IronveilCharacter commandlet) and the generated body animation blueprint.
	const TCHAR* BodyMeshPath = TEXT("/Game/Characters/Rigger/SKM_Rigger.SKM_Rigger");
	const TCHAR* BodyAnimClassPath = TEXT("/Game/Characters/Animations/ABP_IronveilBody.ABP_IronveilBody_C");
	const TCHAR* DeathForwardPath = TEXT("/Game/Characters/Mannequins/Anims/Death/MM_Death_Front_01.MM_Death_Front_01");
	const TCHAR* DeathBackwardPath = TEXT("/Game/Characters/Mannequins/Anims/Death/MM_Death_Back_01.MM_Death_Back_01");

	constexpr float CapsuleRadius = 34.f;
	constexpr float StandingHalfHeight = 88.f;
	/** The movement keeps the capsule this far over the ground (between its MIN_FLOOR_DIST and MAX_FLOOR_DIST): the feet stand on it. */
	constexpr float CapsuleOverGround = 2.15f;

	// The third-person camera: behind and over the right shoulder, the battle-royale framing. Far enough back to show
	// the whole body down to the running feet: closer, the legs are out of the picture and a run looks like a glide.
	constexpr float CameraArmLength = 350.f;
	const FVector CameraShoulderOffset(0.f, 55.f, 30.f);
	/** Nearer than the first (a wall behind) the body would fill the view, so it is not drawn until past the second. */
	constexpr float CameraInBodyOn = 80.f;
	constexpr float CameraInBodyOff = 100.f;
	/** Turned this far from the view (degrees) the body runs at the camera, which then looks down on it from over its head once the player has left the view alone this long. */
	constexpr float LookOverFacing = 120.f;
	constexpr float LookOverAfter = 0.25f;
	/** The arm pivots a little below the eyes, so the view clears the head without looking down on it. */
	constexpr float CameraPivotBelowEyes = 5.f;
	/** The view follows the feet up and down this quickly (per second), and is never further from them than this. */
	constexpr float ViewRiseInterpSpeed = 11.f;
	constexpr float ViewRiseMostBehind = 30.f;

	// After the player's death the camera draws back over the body, steeply enough to see it among standing grain.
	constexpr float DeathViewSeconds = 0.9f;
	constexpr float DeathViewArmLength = 400.f;
	constexpr float DeathViewPitch = -48.f;
	/** The arm then pivots this far over the hips. */
	constexpr float DeathViewPivotRise = 20.f;

	// Hitboxes are fixed shapes fitted to the mannequin, placed by height above the floor for each stance. Fixed shapes
	// keep the server's hit test independent of animation, which it never runs, and identical to the clients'.
	constexpr float HeadHitboxRadius = 15.f;
	constexpr float BodyHitboxRadius = 30.f;
	constexpr float BodyHitboxHalfHeight = 75.f;
	/** The torso along the body hitbox's axis, as shares of its half height from the centre: the hips to the top of the chest. */
	constexpr float TorsoLowShare = 0.1f;
	constexpr float TorsoHighShare = 0.75f;

	/**
	 * Where the two sit in one stance, before the lean of the whole body: fitted to the averages of the drawn head, chest and
	 * hips (ironveil.DrawHitboxes 2).
	 */
	struct FHitboxStance
	{
		float HeadHeight;
		float HeadForward;
		float HeadRight;
		float BodyCentreHeight;
		/** How far ahead of the feet the torso is. */
		float BodyForward;
	};
	/** The weapon held up, standing and at a run: the head leans to the right shoulder, over the stock. */
	constexpr FHitboxStance StandingHitboxes{ 162.f, 10.f, 5.f, 75.f, 0.f };
	constexpr FHitboxStance FightingRunHitboxes{ 158.f, 17.f, 4.5f, 72.f, 4.f };
	/** The weapon carried low, standing, at a run, at a sprint and in the leap of a running jump. */
	constexpr FHitboxStance RestingHitboxes{ 164.f, 8.f, 0.f, 75.f, 1.f };
	constexpr FHitboxStance RunningHitboxes{ 157.f, 12.f, 2.5f, 70.f, -7.f };
	constexpr FHitboxStance SprintingHitboxes{ 156.f, 2.f, 1.5f, 67.f, -15.f };
	constexpr FHitboxStance LeapingHitboxes{ 169.f, -5.f, 0.f, 80.f, -12.f };
	/** The crouched body keeps its shape and sinks into the floor, which stops any shot before it reaches that part. */
	constexpr FHitboxStance CrouchedHitboxes{ 120.f, 15.f, 4.f, 33.f, 3.f };

	FHitboxStance Between(const FHitboxStance& From, const FHitboxStance& To, float Share)
	{
		return { FMath::Lerp(From.HeadHeight, To.HeadHeight, Share), FMath::Lerp(From.HeadForward, To.HeadForward, Share), FMath::Lerp(From.HeadRight, To.HeadRight, Share),
			FMath::Lerp(From.BodyCentreHeight, To.BodyCentreHeight, Share), FMath::Lerp(From.BodyForward, To.BodyForward, Share) };
	}

	/** How the drawn body holds itself now, by what the server knows of it too. */
	FHitboxStance GetHitboxStance(const AIronveilCharacter& Character)
	{
		const FIronveilBodyFacing& Facing = Character.GetBodyFacing();
		const float Speed = Character.GetVelocity().Size2D();
		if (Character.bIsCrouched)
		{
			return CrouchedHitboxes;
		}
		const UIronveilCharacterMovementComponent* Movement = Character.GetIronveilMovement();
		const float RunSpeed = Movement ? Movement->MaxWalkSpeed : 1.f;
		if (!Facing.IsRunningFree())
		{
			return Facing.IsFacingView() ? Between(StandingHitboxes, FightingRunHitboxes, FMath::Clamp(Speed / RunSpeed, 0.f, 1.f)) : RestingHitboxes;
		}
		if (!Movement || Movement->IsFalling())
		{
			return LeapingHitboxes;
		}
		return Speed <= RunSpeed ? Between(RestingHitboxes, RunningHitboxes, FMath::Clamp(Speed / RunSpeed, 0.f, 1.f))
			: Between(RunningHitboxes, SprintingHitboxes, FMath::Clamp((Speed - RunSpeed) / FMath::Max(Movement->SprintSpeed - RunSpeed, 1.f), 0.f, 1.f));
	}

	/**
	 * Lying down (fitted to the prone clips: the head bone at 71 cm ahead of the capsule's middle and 30 cm up, the
	 * shoulders at 55 cm ahead, the feet 90 cm behind): the body hitbox lies along the ground from the shoulders to the
	 * feet, slimmer than standing, and the head sphere sits over the head.
	 */
	constexpr float ProneHeadHeight = 36.f;
	constexpr float ProneHeadForward = 76.f;
	constexpr float ProneBodyHeight = 16.f;
	constexpr float ProneBodyForward = -16.f;
	constexpr float ProneBodyRadius = 22.f;
	constexpr float ProneBodyHalfHeight = 82.f;

	/** Rapid fire adds up to at most this many full shot kicks. */
	constexpr float MaxFireKick = 1.5f;

	// Aiming over the weapon's own sight.
	/** Hidden with everything above it: the eye looks out from inside it. */
	const FName SightViewHiddenBone(TEXT("neck_01"));
	const FName HipsBone(TEXT("pelvis"));

	// The death clips only begin a fall (they end bent over, still on the feet): the body's own weight finishes it.
	constexpr float FallClipSeconds = 0.25f;
	/** The way the clip was going, in cm a second at head height, less the lower down: a body topples over its feet. */
	constexpr float FallPush = 330.f;
	constexpr float FallHeadHeight = 170.f;
	constexpr float FallDamping = 0.1f;
	constexpr float FallTurnDamping = 0.6f;
	constexpr float SightViewNearPlane = 3.f;
	constexpr float SightRaiseSeconds = 0.1f;
	/** Where the weapon comes up from, relative to the eye's axis (right, up). */
	constexpr float SightRaiseRight = 4.f;
	constexpr float SightRaiseUp = -7.f;
	/** A full shot kick pushes the weapon this far back and tips its muzzle up this much. */
	constexpr float SightKickBack = 2.2f;
	constexpr float SightKickPitch = 0.5f;

	/** After a shot the body keeps facing the view this long, moving and standing, so a burst or a duel never swings it back and forth nor drops the weapon. */
	constexpr double FaceViewAfterShotSeconds = 0.8;
	constexpr double StandAfterShotSeconds = 1.2;
	constexpr double StandingSpeed = 20.0;

	/** Moving backwards faster than this when killed plays the backward fall. */
	constexpr float BackwardDeathSpeed = 50.f;

	/**
	 * How long a heal asked for on this machine counts as starting: a poor phone connection's round trip plus the
	 * replication after it.
	 */
	constexpr double HealStartWindow = 1.5;
	/** Seconds in which the arms go back to the hold from a reload that was called off. */
	constexpr float CalledOffMontageBlend = 0.15f;

#if !UE_BUILD_SHIPPING
	TAutoConsoleVariable<int32> CVarDrawHitboxes(
		TEXT("ironveil.DrawHitboxes"),
		0,
		TEXT("1: draw every character's hitboxes (for fitting them to the body). 2: also log where the player's drawn head, chest and hips are."),
		ECVF_Cheat);

	TAutoConsoleVariable<float> CVarCameraOrbit(
		TEXT("ironveil.CameraOrbit"),
		0.f,
		TEXT("Test only: swings the local player's third-person camera this many degrees around the character (180 looks at its front) without turning the character."),
		ECVF_Cheat);
#endif

	/** What the player on this machine sees a participant wear. */
	FLinearColor GetUniformColor(const AIronveilPlayerState& Wearer, const UWorld& World)
	{
		const APlayerController* Player = World.GetFirstPlayerController();
		const AIronveilPlayerState* Viewer = Player && Player->IsLocalController() ? Player->GetPlayerState<AIronveilPlayerState>() : nullptr;
		if (Viewer == &Wearer)
		{
			return UniformPaint::Own;
		}
		if (!Viewer || Wearer.GetTeamId() == INDEX_NONE)
		{
			return UniformPaint::Neutral;
		}
		// With every player for themselves each has a team of their own, so everyone else is an enemy.
		const AIronveilGameState* Match = World.GetGameState<AIronveilGameState>();
		const bool bFreeForAll = Match && Match->GetTeamMode() == EIronveilTeamMode::FreeForAll;
		return !bFreeForAll && Viewer->GetTeamId() == Wearer.GetTeamId() ? UniformPaint::Friendly : UniformPaint::Hostile;
	}

	void ConfigureHitbox(UPrimitiveComponent* Hitbox, const FGameplayTag& Zone)
	{
		Hitbox->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
		Hitbox->SetCollisionObjectType(ECC_Pawn);
		Hitbox->SetCollisionResponseToAllChannels(ECR_Ignore);
		Hitbox->SetCollisionResponseToChannel(IronveilCollision::Weapon, ECR_Block);
		Hitbox->SetGenerateOverlapEvents(false);
		Hitbox->SetCanEverAffectNavigation(false);
		Hitbox->ComponentTags.Add(Zone.GetTagName());
	}

	/** Field of view that magnifies Zoom times relative to BaseFieldOfView. */
	float GetZoomedFieldOfView(float BaseFieldOfView, float Zoom)
	{
		const float HalfAngle = FMath::DegreesToRadians(BaseFieldOfView * 0.5f);
		return FMath::RadiansToDegrees(2.f * FMath::Atan(FMath::Tan(HalfAngle) / FMath::Max(Zoom, 1.f)));
	}
}

AIronveilCharacter::AIronveilCharacter(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer.SetDefaultSubobjectClass<UIronveilCharacterMovementComponent>(ACharacter::CharacterMovementComponentName))
{
	PrimaryActorTick.bCanEverTick = true;

	GetCapsuleComponent()->InitCapsuleSize(CapsuleRadius, StandingHalfHeight);
	// Weapon traces resolve against hitboxes, never the movement capsule.
	GetCapsuleComponent()->SetCollisionResponseToChannel(IronveilCollision::Weapon, ECR_Ignore);

	// The mannequin is only drawn. It stands on the capsule's floor facing forward (the mesh's front is +Y), and only
	// animates while it is on someone's screen, so a dedicated server never animates it at all.
	USkeletalMeshComponent* Body = GetMesh();
	Body->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Body->SetGenerateOverlapEvents(false);
	Body->SetCanEverAffectNavigation(false);
	Body->SetRelativeLocationAndRotation(FVector(0.f, 0.f, -StandingHalfHeight - CapsuleOverGround), FRotator(0.f, -90.f, 0.f));
	Body->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::OnlyTickPoseWhenRendered;

	bUseControllerRotationYaw = true;
	bUseControllerRotationPitch = false;
	bUseControllerRotationRoll = false;
	// The mannequin's eyes, standing and crouched.
	BaseEyeHeight = 72.f;
	CrouchedEyeHeight = 50.f;

	CameraBoom = CreateDefaultSubobject<UIronveilCameraArm>(TEXT("CameraBoom"));
	CameraBoom->SetupAttachment(GetCapsuleComponent());
	CameraBoom->SetRelativeLocation(FVector(0.f, 0.f, BaseEyeHeight - CameraPivotBelowEyes));
	CameraBoom->TargetArmLength = CameraArmLength;
	CameraBoom->SocketOffset = CameraShoulderOffset;
	CameraBoom->bUsePawnControlRotation = true;
	CameraBoom->bDoCollisionTest = true;
	CameraBoom->ProbeSize = 12.f;
	CameraBoom->ProbeChannel = ECC_Camera;

	ThirdPersonCamera = CreateDefaultSubobject<UCameraComponent>(TEXT("ThirdPersonCamera"));
	ThirdPersonCamera->SetupAttachment(CameraBoom, USpringArmComponent::SocketName);
	ThirdPersonCamera->bUsePawnControlRotation = false;
	ThirdPersonCamera->SetFieldOfView(HipFieldOfView);

	// The view uses the first active camera, so the scope camera stays off until the player scopes.
	FirstPersonCamera = CreateDefaultSubobject<UCameraComponent>(TEXT("FirstPersonCamera"));
	FirstPersonCamera->SetupAttachment(GetCapsuleComponent());
	FirstPersonCamera->SetRelativeLocation(FVector(0.f, 0.f, BaseEyeHeight));
	FirstPersonCamera->bUsePawnControlRotation = true;
	FirstPersonCamera->SetFieldOfView(HipFieldOfView);
	FirstPersonCamera->SetAutoActivate(false);

	BodyHitbox = CreateDefaultSubobject<UCapsuleComponent>(TEXT("BodyHitbox"));
	BodyHitbox->SetupAttachment(GetCapsuleComponent());
	BodyHitbox->InitCapsuleSize(BodyHitboxRadius, BodyHitboxHalfHeight);
	BodyHitbox->SetRelativeLocation(FVector(0.f, 0.f, StandingHitboxes.BodyCentreHeight - StandingHalfHeight));
	ConfigureHitbox(BodyHitbox, IronveilTags::HitZone_Body);

	HeadHitbox = CreateDefaultSubobject<USphereComponent>(TEXT("HeadHitbox"));
	HeadHitbox->SetupAttachment(GetCapsuleComponent());
	HeadHitbox->InitSphereRadius(HeadHitboxRadius);
	HeadHitbox->SetRelativeLocation(FVector(StandingHitboxes.HeadForward, StandingHitboxes.HeadRight, StandingHitboxes.HeadHeight - StandingHalfHeight));
	ConfigureHitbox(HeadHitbox, IronveilTags::HitZone_Head);

	Health = CreateDefaultSubobject<UHealthComponent>(TEXT("Health"));
	Armor = CreateDefaultSubobject<UArmorComponent>(TEXT("Armor"));
	Equipment = CreateDefaultSubobject<UEquipmentComponent>(TEXT("Equipment"));
	WeaponCarry = CreateDefaultSubobject<UWeaponCarryComponent>(TEXT("WeaponCarry"));
	Throw = CreateDefaultSubobject<UThrowComponent>(TEXT("Throw"));
	LagCompensation = CreateDefaultSubobject<ULagCompensationComponent>(TEXT("LagCompensation"));

	BodyMesh = TSoftObjectPtr<USkeletalMesh>(FSoftObjectPath(BodyMeshPath));
	BodyAnimClass = TSoftClassPtr<UAnimInstance>(FSoftObjectPath(BodyAnimClassPath));
	DeathForwardAnimation = TSoftObjectPtr<UAnimSequenceBase>(FSoftObjectPath(DeathForwardPath));
	DeathBackwardAnimation = TSoftObjectPtr<UAnimSequenceBase>(FSoftObjectPath(DeathBackwardPath));
}

void AIronveilCharacter::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME_CONDITION(AIronveilCharacter, bIsAiming, COND_SkipOwner);
	DOREPLIFETIME_CONDITION(AIronveilCharacter, bIsProneReplicated, COND_SkipOwner);
	DOREPLIFETIME(AIronveilCharacter, HealEndTime);
	DOREPLIFETIME_CONDITION(AIronveilCharacter, HealAskedAt, COND_OwnerOnly);
	DOREPLIFETIME(AIronveilCharacter, HealDuration);
	DOREPLIFETIME(AIronveilCharacter, ReviveTarget);
	DOREPLIFETIME(AIronveilCharacter, ReviveStartTime);
	DOREPLIFETIME(AIronveilCharacter, bBlownOver);
	DOREPLIFETIME_CONDITION(AIronveilCharacter, bStartsAboard, COND_OwnerOnly);
	DOREPLIFETIME(AIronveilCharacter, Boarder);
}

void AIronveilCharacter::BeginPlay()
{
	Super::BeginPlay();

	ApplyHitboxStance();
	LagCompensation->SetHitboxes({ BodyHitbox, HeadHitbox });
	Health->OnDeath.AddUObject(this, &ThisClass::HandleDeath);
	Health->OnKnockedDownChanged.AddUObject(this, &ThisClass::HandleKnockedDownChanged);
	Health->OnDeathStateChanged.AddUObject(this, &ThisClass::HandleDeathStateChanged);
	ApplyAppearance();
	ApplyViewpoint();

	// A late joiner can receive a body that died before the binding above existed.
	if (!Health->IsAlive())
	{
		PlayDeath();
	}
}

void AIronveilCharacter::PossessedBy(AController* NewController)
{
	Super::PossessedBy(NewController);

	ApplyAppearance();
	Equipment->InitializeForController(NewController);
}

void AIronveilCharacter::UnPossessed()
{
	Equipment->StopFire();
	Super::UnPossessed();
}

void AIronveilCharacter::NotifyControllerChanged()
{
	Super::NotifyControllerChanged();
	ApplyViewpoint();
}

void AIronveilCharacter::ApplyViewpoint()
{
	// Owner visibility follows whatever the view is attached to, and a spectator's view is attached to the character it
	// follows. Choosing per machine keeps a spectator's view of this body (and of its weapon) intact.
	const bool bHide = IsBodyHiddenFromPlayer();
	GetMesh()->SetOwnerNoSee(bHide);
	for (int32 Slot = 0; Slot < static_cast<int32>(EWeaponSlot::Count); ++Slot)
	{
		if (AIronveilWeapon* Weapon = Equipment->GetWeaponInSlot(static_cast<EWeaponSlot>(Slot)))
		{
			Weapon->ApplyViewpoint(bHide);
		}
	}
}

void AIronveilCharacter::OnRep_PlayerState()
{
	Super::OnRep_PlayerState();
	ApplyAppearance();
}

void AIronveilCharacter::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	if (IsLocallyControlled() && IsPlayerControlled())
	{
		GoAboardWhenSent();
		UpdateLocalView(DeltaSeconds);
	}
	if (HasAuthority())
	{
		UpdateRevive();
	}
	if (GetNetMode() != NM_DedicatedServer)
	{
		UpdateWaterRipples(DeltaSeconds);
		// Teams reach a client in any order, the viewer's own among them.
		ApplyUniformColor();
	}

	// The server learns a remote player's sprint from their saved moves, so it checks here rather than trusting a
	// client to report that sprinting stopped its heal.
	if (HasAuthority() && IsHealing() && IsSprinting())
	{
		InterruptHealing();
	}

	// Prone comes and goes inside a crouch, so the crouch callbacks miss it: keep the hitboxes and eyes in step here.
	if (HasAuthority())
	{
		const UIronveilCharacterMovementComponent* Movement = GetIronveilMovement();
		bIsProneReplicated = Movement && Movement->WantsToProne() && bIsCrouched;
	}
	if (IsProne() != bProneApplied)
	{
		ApplyHitboxStance();
	}

#if !UE_BUILD_SHIPPING
	if (CVarDrawHitboxes.GetValueOnGameThread() != 0)
	{
		const FColor Color = IsAlive() ? FColor::Yellow : FColor(80, 80, 80);
		DrawDebugCapsule(GetWorld(), BodyHitbox->GetComponentLocation(), BodyHitbox->GetScaledCapsuleHalfHeight(), BodyHitbox->GetScaledCapsuleRadius(),
			BodyHitbox->GetComponentQuat(), Color, false, -1.f, 0, 1.f);
		DrawDebugSphere(GetWorld(), HeadHitbox->GetComponentLocation(), HeadHitbox->GetScaledSphereRadius(), 12, FColor::Red, false, -1.f, 0, 1.f);
		if (CVarDrawHitboxes.GetValueOnGameThread() == 2 && IsPlayerControlled())
		{
			// Where the drawn head, chest and hips are over the feet, with the body's turn and lean taken out: what the
			// stances' numbers above are fitted to.
			const FVector Feet = GetActorLocation() - FVector(0.f, 0.f, GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
			const FRotator Standing = BodyFacing.GetRotation();
			const FVector Head = Standing.UnrotateVector(GetMesh()->GetBoneLocation(TEXT("head")) - Feet);
			const FVector Chest = Standing.UnrotateVector(GetMesh()->GetBoneLocation(TEXT("spine_05")) - Feet);
			const FVector Hips = Standing.UnrotateVector(GetMesh()->GetBoneLocation(HipsBone) - Feet);
			UE_LOG(LogIronveil, Log, TEXT("BodyFit|%.2f|%.0f|%s|%s|%s|%s|%s"), GetWorld()->GetTimeSeconds(), GetVelocity().Size2D(), bIsCrouched ? TEXT("crouch") : TEXT("stand"),
				BodyFacing.IsFacingView() ? TEXT("view") : TEXT("free"), *Head.ToCompactString(), *Chest.ToCompactString(), *Hips.ToCompactString());
		}
	}
#endif
}

void AIronveilCharacter::NoteShotFired()
{
	LastShotFiredTime = GetWorld()->GetTimeSeconds();
}

bool AIronveilCharacter::ShouldBodyFaceView() const
{
	const UIronveilCharacterMovementComponent* Movement = GetIronveilMovement();
	const double AfterShotSeconds = GetVelocity().SizeSquared2D() > FMath::Square(StandingSpeed) ? FaceViewAfterShotSeconds : StandAfterShotSeconds;
	return !Movement || bIsAiming || IsProne() || bBlownOver || IsKnockedDown() || IsReviving()
		|| Throw->IsThrowPoseActive() || GetWorld()->GetTimeSeconds() - LastShotFiredTime < AfterShotSeconds;
}

void AIronveilCharacter::UpdateBodyFacing(float DeltaSeconds)
{
	const UIronveilCharacterMovementComponent* Movement = GetIronveilMovement();
	if (!Movement || bDeathPlayed)
	{
		return;
	}
	FIronveilBodyFacing::FInput Input;
	Input.ViewYaw = GetActorRotation().Yaw;
	Input.Velocity = GetVelocity();
	const bool bBoarding = Movement->GetDropStage() == EIronveilDropStage::Boarding;
	Input.bDropping = IsOverTheLand(Movement->GetDropStage());
	Input.bInAir = Movement->IsFalling() || Input.bDropping;
	// In the air the stick turns the flight only slowly, and the body stays with the flight.
	Input.Steering = Input.bInAir ? FVector::ZeroVector : Movement->GetCurrentAcceleration();
	Input.RunSpeed = Movement->MaxWalkSpeed;
	Input.SprintSpeed = Movement->SprintSpeed;
	Input.LedYaw = UpdateDropFacing(DeltaSeconds);
	Input.bFaceView = !bBoarding && !Input.bDropping && ShouldBodyFaceView();
	if (bBoarding && !Movement->GetBoardingPose().Feet.IsZero())
	{
		Input.LedYaw = static_cast<float>(Movement->GetBoardingPose().Facing.Rotator().Yaw);
	}
	Input.bGoingOver = Movement->IsGoingOver();
	Input.OverYaw = static_cast<float>(Movement->GetVaultState().Way.ToOrientationRotator().Yaw);
	BodyFacing.Update(Input, DeltaSeconds);

	PlaceHitboxes();
	if (GetNetMode() != NM_DedicatedServer)
	{
		UpdateDropMoves(DeltaSeconds);
	}
	// Behind the sight the body is placed by the eye (PlaceBodyBehindSight).
	if (GetNetMode() != NM_DedicatedServer && !bSightViewApplied)
	{
		// Written whole each frame, over the engine's own smoothing of another machine's player: that one eases the
		// capsule's turns, which the body no longer follows.
		const FQuat Facing = BodyFacing.GetRotation().Quaternion() * UpdateDropPose(DeltaSeconds) * GetBaseRotationOffset();
		GetMesh()->SetRelativeRotation(GetActorQuat().Inverse() * Facing);
	}
#if !UE_BUILD_SHIPPING
	// MoveLog|proxy|frame|time|name|speed2D|velocityYaw|bodyYaw|viewYaw|meshX|meshY|meshZ: another machine's player as drawn here.
	if (GetLocalRole() == ROLE_SimulatedProxy && UIronveilCharacterMovementComponent::IsMoveLogOn())
	{
		const FVector Drawn = GetMesh()->GetComponentLocation();
		UE_LOG(LogIronveil, Log, TEXT("MoveLog|proxy|%llu|%.4f|%s|%.1f|%.1f|%.1f|%.1f|%.1f|%.1f|%.1f"), static_cast<uint64>(GFrameCounter), GetWorld()->GetTimeSeconds(),
			*GetName(), Input.Velocity.Size2D(), Input.Velocity.ToOrientationRotator().Yaw, BodyFacing.GetYaw(), Input.ViewYaw, Drawn.X, Drawn.Y, Drawn.Z);
	}
#endif
}

void AIronveilCharacter::PlaceHitboxes()
{
	if (bProneApplied)
	{
		return;
	}
	const FHitboxStance Stance = GetHitboxStance(*this);
	const FVector Floor(0.f, 0.f, -GetCapsuleComponent()->GetUnscaledCapsuleHalfHeight());
	// As the drawn body holds itself: turned with it, and leaning over its feet.
	const FQuat Turn = GetActorQuat().Inverse() * BodyFacing.GetRotation().Quaternion();
	HeadHitbox->SetRelativeLocation(Floor + Turn.RotateVector(FVector(Stance.HeadForward, Stance.HeadRight, Stance.HeadHeight)));
	BodyHitbox->SetRelativeLocationAndRotation(Floor + Turn.RotateVector(FVector(Stance.BodyForward, 0.f, Stance.BodyCentreHeight)), Turn);
}

void AIronveilCharacter::UpdateLocalView(float DeltaSeconds)
{
	// The capsule shrinks at once when crouching; the cameras ease down to the new eye height instead of jumping.
	const float HalfHeight = GetCapsuleComponent()->GetUnscaledCapsuleHalfHeight();
	const float TargetViewHeight = HalfHeight + BaseEyeHeight;
	ViewHeight = ViewHeight < 0.f ? TargetViewHeight : FMath::FInterpTo(ViewHeight, TargetViewHeight, DeltaSeconds, ViewHeightInterpSpeed);
	const float EyeOffset = ViewHeight - HalfHeight;
	FirstPersonCamera->SetRelativeLocation(FVector(0.f, 0.f, EyeOffset));
	CameraBoom->SetRelativeLocation(FVector(0.f, 0.f, EyeOffset - CameraPivotBelowEyes + UpdateViewRise(DeltaSeconds)));

#if !UE_BUILD_SHIPPING
	// Test only: look at the character from the side or front while it keeps facing the view direction.
	const float Orbit = CVarCameraOrbit.GetValueOnGameThread();
	CameraBoom->bUsePawnControlRotation = Orbit == 0.f;
	if (Orbit != 0.f && Controller)
	{
		CameraBoom->SetWorldRotation(Controller->GetControlRotation() + FRotator(0.f, Orbit, 0.f));
	}
#endif
	ViewTilt = FRotator::ZeroRotator;
	if (!IsAlive())
	{
		UpdateDeathView(DeltaSeconds);
		// Shot on the way down: the air goes with the drop's view, and what that did to the camera and the leaves.
		UpdateDropAir(DeltaSeconds);
		CameraBoom->TargetOffset = FVector::ZeroVector;
		DropEye.ClearLeaves(0.f);
	}
	else
	{
		UpdateDropView(DeltaSeconds);
	}
	UpdateLookOver(DeltaSeconds);

	const bool bScoped = IsViewedInFirstPerson();
	if (bScoped != bScopeViewApplied)
	{
		bScopeViewApplied = bScoped;
		ThirdPersonCamera->SetActive(!bScoped);
		FirstPersonCamera->SetActive(bScoped);
		// The scope opens at the normal field of view and zooms in from there.
		ScopeFieldOfView = HipFieldOfView;
		ApplyViewpoint();
	}
	// A weapon with more than one magnification can change between the two views while it aims.
	const bool bSightView = bScoped && IsAlive() && GetScopeZoom() < ScopeLensMinZoom && Equipment->GetActiveWeapon();
	if (bSightView != bSightViewApplied)
	{
		SetSightView(bSightView);
	}
	SightRaise = bSightView ? FMath::Min(SightRaise + DeltaSeconds / SightRaiseSeconds, 1.f) : 0.f;

	const float CameraDistance = FVector::Dist(CameraBoom->GetComponentLocation(), CameraBoom->GetSocketLocation(USpringArmComponent::SocketName));
	// On the way aboard the view is the opening's own (IronveilDepartureView), wherever this camera was pushed to.
	const bool bNowInBody = !bScoped && IsAlive() && !IsViewedFromOver() && GetDropStage() != EIronveilDropStage::Boarding && CameraDistance < (bCameraInBody ? CameraInBodyOff : CameraInBodyOn);
	if (bNowInBody != bCameraInBody)
	{
		bCameraInBody = bNowInBody;
		ApplyViewpoint();
	}

	DropEye.TellLeaves(*GetWorld(), GetActorLocation(), ThirdPersonCamera->GetComponentLocation(), GetControlRotation(),
		IsAlive() && !bScoped && GetDropStage() != EIronveilDropStage::Boarding);

	// A shot's kick settles quickly; the scope feels it at half strength.
	FireKick = FMath::FInterpTo(FireKick, 0.f, DeltaSeconds, FireKickRecovery);
	ThirdPersonCamera->SetRelativeLocationAndRotation(FVector(-FireKick * FireKickPullback, 0.f, 0.f), ViewTilt);
	if (!bDropView)
	{
		ThirdPersonCamera->SetFieldOfView(HipFieldOfView + FireKick * FireKickFieldOfView);
	}
	if (bScoped)
	{
		const float TargetFieldOfView = GetZoomedFieldOfView(HipFieldOfView, GetScopeZoom());
		ScopeFieldOfView = FMath::FInterpTo(ScopeFieldOfView, TargetFieldOfView, DeltaSeconds, FieldOfViewInterpSpeed);
		FirstPersonCamera->SetFieldOfView(ScopeFieldOfView + FireKick * FireKickFieldOfView * 0.5f);
	}
}

void AIronveilCharacter::UpdateLookOver(float DeltaSeconds)
{
	UIronveilCameraArm& Arm = *CastChecked<UIronveilCameraArm>(CameraBoom);
	// On the way down the drop has its own view; in a fight and dead the picture stays where the player looks.
	if (bDropView || !IsAlive() || IsOffDuty() || IsViewedInFirstPerson() || BodyFacing.IsFacingView())
	{
		Arm.LookStraight();
		return;
	}
	const FRotator View = GetControlRotation();
	LookLeftFor = View.Equals(LastLook, 0.05f) ? LookLeftFor + DeltaSeconds : 0.f;
	LastLook = View;
	const bool bRunsAtEye = FMath::Abs(FRotator::NormalizeAxis(BodyFacing.GetYaw() - static_cast<float>(View.Yaw))) > LookOverFacing;
	Arm.LookOver(bRunsAtEye && LookLeftFor > LookOverAfter, LookLeftFor <= 0.f, DeltaSeconds);
	ViewTilt.Pitch += Arm.GetTiltDown(FRotator::NormalizeAxis(static_cast<float>(View.Pitch)));
}

bool AIronveilCharacter::IsViewedFromOver() const
{
	return CastChecked<UIronveilCameraArm>(CameraBoom)->IsLookingOver();
}

float AIronveilCharacter::UpdateViewRise(float DeltaSeconds)
{
	const float Feet = static_cast<float>(GetActorLocation().Z) - GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	const UIronveilCharacterMovementComponent* Movement = GetIronveilMovement();
	const float Behind = ViewFeet.IsSet() ? ViewFeet.GetValue() - Feet : 0.f;
	// On the way down from the plane the drop's own view follows the body; put somewhere else, the view goes along.
	const bool bFollows = Movement && Movement->GetDropStage() == EIronveilDropStage::None && FMath::Abs(Behind) < ViewRiseMostBehind * 4.f;
	const float Rise = bFollows ? FMath::Clamp(FMath::FInterpTo(Behind, 0.f, DeltaSeconds, ViewRiseInterpSpeed), -ViewRiseMostBehind, ViewRiseMostBehind) : 0.f;
	ViewFeet = Feet + Rise;
	return Rise;
}

void AIronveilCharacter::UpdateDeathView(float DeltaSeconds)
{
	if (!Controller)
	{
		return;
	}
	DeathView = FMath::Min(DeathView + DeltaSeconds / DeathViewSeconds, 1.f);
	const float Share = FMath::InterpEaseInOut(0.f, 1.f, DeathView, 2.f);
	const FVector OverHips = GetMesh()->GetBoneLocation(HipsBone) + FVector(0.f, 0.f, DeathViewPivotRise);
	const FRotator Aim = Controller->GetControlRotation().GetNormalized();
	// The player may still look round the body, only not up from it.
	const float Pitch = FMath::Lerp(Aim.Pitch, FMath::Min(Aim.Pitch, DeathViewPitch), Share);
	CameraBoom->bUsePawnControlRotation = false;
	CameraBoom->SetWorldLocationAndRotation(FMath::Lerp(CameraBoom->GetComponentLocation(), OverHips, Share), FRotator(Pitch, Aim.Yaw, 0.f));
	CameraBoom->TargetArmLength = FMath::Lerp(CameraArmLength, DeathViewArmLength, Share);
	CameraBoom->SocketOffset = FMath::Lerp(CameraShoulderOffset, FVector::ZeroVector, Share);
}

void AIronveilCharacter::SetSightView(bool bShown)
{
	bSightViewApplied = bShown;
	USkeletalMeshComponent* Body = GetMesh();
	if (bShown)
	{
		Body->HideBoneByName(SightViewHiddenBone, PBO_None);
		BonesFinalizedHandle = Body->RegisterOnBoneTransformsFinalizedDelegate(
			FOnBoneTransformsFinalizedMultiCast::FDelegate::CreateUObject(this, &ThisClass::PlaceBodyBehindSight));
	}
	else
	{
		Body->UnHideBoneByName(SightViewHiddenBone);
		Body->UnregisterOnBoneTransformsFinalizedDelegate(BonesFinalizedHandle);
		BonesFinalizedHandle.Reset();
		// Back to where the character's own stance has it.
		Body->SetRelativeLocationAndRotation(GetBaseTranslationOffset(), GetBaseRotationOffset());
	}
	ApplyViewpoint();
}

void AIronveilCharacter::PlaceBodyBehindSight()
{
	const AIronveilWeapon* Weapon = Equipment->GetActiveWeapon();
	const UWeaponDefinition* Definition = Weapon ? Weapon->GetDefinition() : nullptr;
	FTransform SightOnBody;
	if (!bSightViewApplied || !Controller || !Definition || !Weapon->GetSightOnBody(*GetMesh(), SightOnBody))
	{
		return;
	}
	const float Raised = 1.f - FMath::Square(1.f - SightRaise);
	const FVector FromEye(Definition->Presentation.SightDistance - FireKick * SightKickBack, SightRaiseRight * (1.f - Raised), SightRaiseUp * (1.f - Raised));
	const FQuat View = Controller->GetControlRotation().Quaternion();
	const FTransform WantedSight(View * FRotator(FireKick * SightKickPitch, 0.f, 0.f).Quaternion(), FirstPersonCamera->GetComponentLocation() + View.RotateVector(FromEye));
	const FTransform WantedBody = SightOnBody.Inverse() * WantedSight;
	GetMesh()->SetWorldLocationAndRotation(WantedBody.GetLocation(), WantedBody.GetRotation());
}

void AIronveilCharacter::CalcCamera(float DeltaTime, FMinimalViewInfo& OutResult)
{
	Super::CalcCamera(DeltaTime, OutResult);
	if (bSightViewApplied)
	{
		OutResult.PerspectiveNearClipPlane = SightViewNearPlane;
	}
}

void AIronveilCharacter::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (BonesFinalizedHandle.IsValid())
	{
		GetMesh()->UnregisterOnBoneTransformsFinalizedDelegate(BonesFinalizedHandle);
		BonesFinalizedHandle.Reset();
	}
	Super::EndPlay(EndPlayReason);
}

void AIronveilCharacter::AddFireKick(float Strength)
{
	FireKick = FMath::Min(FireKick + FMath::Max(Strength, 0.f), MaxFireKick);
}

float AIronveilCharacter::GetScopeZoom() const
{
	const AIronveilWeapon* Weapon = IsViewedInFirstPerson() ? Equipment->GetActiveWeapon() : nullptr;
	const TArray<float>* Levels = Weapon ? &Weapon->GetZoomLevels() : nullptr;
	if (!Levels || Levels->IsEmpty())
	{
		return 1.f;
	}
	return FMath::Max((*Levels)[ScopeZoomIndex % Levels->Num()], 1.f);
}

const UCameraComponent* AIronveilCharacter::GetActiveCamera() const
{
	return FirstPersonCamera->IsActive() ? FirstPersonCamera : ThirdPersonCamera;
}

const USpringArmComponent* AIronveilCharacter::GetCameraBoom() const
{
	return CameraBoom;
}

void AIronveilCharacter::CycleScopeZoom()
{
	const AIronveilWeapon* Weapon = IsViewedInFirstPerson() ? Equipment->GetActiveWeapon() : nullptr;
	if (Weapon && Weapon->GetZoomLevels().Num() > 1)
	{
		ScopeZoomIndex = (ScopeZoomIndex + 1) % Weapon->GetZoomLevels().Num();
	}
}

void AIronveilCharacter::ApplyHitboxStance()
{
	const float FloorOffset = -GetCapsuleComponent()->GetUnscaledCapsuleHalfHeight();
	bProneApplied = IsProne();
	if (bProneApplied)
	{
		HeadHitbox->SetRelativeLocation(FVector(ProneHeadForward, 0.f, FloorOffset + ProneHeadHeight));
		// Pitched so the capsule's axis points forward: its top end is at the shoulders (see GetTorsoLine).
		BodyHitbox->SetCapsuleSize(ProneBodyRadius, ProneBodyHalfHeight);
		BodyHitbox->SetRelativeLocationAndRotation(FVector(ProneBodyForward, 0.f, FloorOffset + ProneBodyHeight), FRotator(-90.f, 0.f, 0.f));
		// The eyes come down with the head, for the view and for the server's check of where shots start.
		BaseEyeHeight = FloorOffset + ProneEyeHeightAboveFloor;
		return;
	}
	BodyHitbox->SetCapsuleSize(BodyHitboxRadius, BodyHitboxHalfHeight);
	PlaceHitboxes();
	RecalculateBaseEyeHeight();
}

bool AIronveilCharacter::IsProne() const
{
	const UIronveilCharacterMovementComponent* Movement = GetIronveilMovement();
	if (!bIsCrouched || !Movement)
	{
		return false;
	}
	return (IsLocallyControlled() || HasAuthority()) ? Movement->WantsToProne() : bIsProneReplicated;
}

void AIronveilCharacter::ToggleProne()
{
	UIronveilCharacterMovementComponent* Movement = GetIronveilMovement();
	if (!CanAct() || !Movement)
	{
		return;
	}
	// Prone travels in the saved moves like crouch, so the owner predicts it and the server replays it.
	if (Movement->WantsToProne())
	{
		// Back to how the player was: the same button never leaves someone who stood on their knees.
		Movement->SetWantsToProne(false);
		if (!bLayDownCrouched)
		{
			UnCrouch();
		}
		return;
	}
	if (Movement->IsWading())
	{
		// The water would only let the body go down on its knees.
		return;
	}
	StopSprint();
	bLayDownCrouched = bIsCrouched;
	if (!bIsCrouched)
	{
		Crouch();
	}
	Movement->SetWantsToProne(true);
}

void AIronveilCharacter::OnStartCrouch(float HalfHeightAdjust, float ScaledHalfHeightAdjust)
{
	// Runs everywhere: the owner predicts it, the server replays the saved move, other machines get bIsCrouched.
	Super::OnStartCrouch(HalfHeightAdjust, ScaledHalfHeightAdjust);
	ApplyHitboxStance();
}

void AIronveilCharacter::OnEndCrouch(float HalfHeightAdjust, float ScaledHalfHeightAdjust)
{
	Super::OnEndCrouch(HalfHeightAdjust, ScaledHalfHeightAdjust);
	// Standing up from prone ends it too.
	if (UIronveilCharacterMovementComponent* Movement = GetIronveilMovement())
	{
		Movement->SetWantsToProne(false);
	}
	ApplyHitboxStance();
}

UIronveilCharacterMovementComponent* AIronveilCharacter::GetIronveilMovement() const
{
	return Cast<UIronveilCharacterMovementComponent>(GetCharacterMovement());
}

bool AIronveilCharacter::IsAlive() const
{
	return Health && Health->IsAlive();
}

void AIronveilCharacter::GetTorsoLine(FVector& OutLow, FVector& OutHigh) const
{
	const FVector Centre = BodyHitbox->GetComponentLocation();
	const FVector Up = BodyHitbox->GetUpVector() * BodyHitbox->GetScaledCapsuleHalfHeight();
	OutLow = Centre - Up * TorsoLowShare;
	OutHigh = Centre + Up * TorsoHighShare;
}

FVector AIronveilCharacter::GetHeadCentre() const
{
	return HeadHitbox->GetComponentLocation();
}

bool AIronveilCharacter::IsSprinting() const
{
	const UIronveilCharacterMovementComponent* Movement = GetIronveilMovement();
	return Movement && Movement->IsSprinting();
}

void AIronveilCharacter::MoveInput(const FVector2D& Input)
{
	// Knocked down still crawls; lying where a blast threw them, or kneeling over a teammate, does not move. On the way
	// aboard the body goes by itself.
	if (!IsAlive() || !Controller || bBlownOver || IsReviving() || GetDropStage() == EIronveilDropStage::Boarding)
	{
		return;
	}

	if (GetDropStage() == EIronveilDropStage::Canopy)
	{
		AddMovementInput(GetCanopySteering(Input));
		return;
	}
	const FRotator YawRotation(0.f, Controller->GetControlRotation().Yaw, 0.f);
	const FRotationMatrix YawMatrix(YawRotation);
	AddMovementInput(YawMatrix.GetUnitAxis(EAxis::X), Input.Y);
	AddMovementInput(YawMatrix.GetUnitAxis(EAxis::Y), Input.X);
}

void AIronveilCharacter::StartSprint()
{
	if (!CanAct())
	{
		return;
	}
	// Sprinting lowers the weapon: it cancels aiming, firing and healing, and stands the character up.
	StopAim();
	Equipment->StopFire();
	InterruptHealing();
	UnCrouch();
	if (UIronveilCharacterMovementComponent* Movement = GetIronveilMovement())
	{
		Movement->SetWantsToSprint(true);
	}
}

void AIronveilCharacter::StopSprint()
{
	if (UIronveilCharacterMovementComponent* Movement = GetIronveilMovement())
	{
		Movement->SetWantsToSprint(false);
	}
}

void AIronveilCharacter::ToggleCrouch()
{
	if (!CanAct())
	{
		return;
	}
	// Crouch state travels in the saved moves, so the owner predicts it and the server replays it.
	UIronveilCharacterMovementComponent* Movement = GetIronveilMovement();
	if (Movement && Movement->WantsToProne())
	{
		// From prone, crouch gets up onto the knees.
		Movement->SetWantsToProne(false);
		return;
	}
	if (bIsCrouched)
	{
		UnCrouch();
	}
	else
	{
		StopSprint();
		Crouch();
	}
}

void AIronveilCharacter::Jump()
{
	if (IsOverTheLand(GetDropStage()))
	{
		// Out of the plane, down, open: the movement knows which.
		Super::Jump();
		return;
	}
	if (!CanAct())
	{
		return;
	}
	UIronveilCharacterMovementComponent* Movement = GetIronveilMovement();
	if (Movement && Movement->WantsToProne())
	{
		// Up onto the feet, as the button says; the crouch button is the one that gets up onto the knees.
		Movement->SetWantsToProne(false);
		UnCrouch();
		return;
	}
	// Out of a crouch it stands up and jumps in one go.
	UnCrouch();
	if (Movement)
	{
		Movement->AskToJump();
	}
}

void AIronveilCharacter::StartAim()
{
	// No scope with the hands free.
	if (!CanFight() || !Equipment->GetActiveWeapon())
	{
		return;
	}
	StopSprint();
	SetAiming(true);
}

void AIronveilCharacter::StopAim()
{
	SetAiming(false);
}

void AIronveilCharacter::StartFire()
{
	if (!CanFight())
	{
		return;
	}
	// A click costs neither the run nor a heal.
	if (!IsWeaponOutOfRounds())
	{
		StopSprint();
		InterruptHealing();
	}
	Equipment->StartFire();
}

bool AIronveilCharacter::IsWeaponOutOfRounds() const
{
	const AIronveilWeapon* Weapon = Equipment->GetActiveWeapon();
	return Weapon && Weapon->IsOutOfRounds();
}

void AIronveilCharacter::StopFire()
{
	Equipment->StopFire();
}

void AIronveilCharacter::Reload()
{
	if (CanFight())
	{
		Equipment->Reload();
	}
}

void AIronveilCharacter::EquipWeaponSlot(EWeaponSlot Slot)
{
	if (CanFight())
	{
		Equipment->ToggleSlot(Slot);
		if (!Equipment->GetActiveWeapon())
		{
			// Nothing left to aim with.
			StopAim();
		}
	}
}

void AIronveilCharacter::StartThrowAim()
{
	if (CanFight())
	{
		Throw->StartAim();
	}
}

void AIronveilCharacter::ReleaseThrow()
{
	Throw->Release();
}

void AIronveilCharacter::CancelThrowAim()
{
	Throw->Cancel();
}

void AIronveilCharacter::EquipNextWeapon()
{
	if (CanFight())
	{
		Equipment->EquipNextWeapon();
	}
}

void AIronveilCharacter::Interact()
{
	// On the server (bots, the host) the RPC simply runs here.
	if (IsAlive() && !IsKnockedDown() && !bBlownOver && GetDropStage() == EIronveilDropStage::None)
	{
		ServerInteract();
	}
}

void AIronveilCharacter::ServerInteract_Implementation()
{
	if (!IsAlive() || IsKnockedDown())
	{
		return;
	}
	// Interact again stops a revive; next to a knocked-down teammate it starts one; otherwise it takes a pickup.
	if (ReviveTarget)
	{
		StopRevive();
		return;
	}
	if (AIronveilCharacter* Mate = FindRevivable())
	{
		StartRevive(*Mate);
		return;
	}
	AIronveilItemPickup* Pickup = IsAlive() ? AIronveilItemPickup::FindNearestAvailable(GetWorld(), GetActorLocation(), InteractRange) : nullptr;
	if (!Pickup || !Pickup->TryGiveTo(this, /*bAllowSwap*/ true))
	{
		UE_LOG(LogIronveil, Verbose, TEXT("Interact from %s refused: %s."), *GetNameSafe(Controller),
			Pickup ? TEXT("the pickup cannot be used now") : TEXT("nothing in reach"));
	}
}

void AIronveilCharacter::TakePickup(AIronveilItemPickup* Pickup)
{
	if (Pickup && IsAlive() && !IsKnockedDown() && !bBlownOver)
	{
		ServerTakePickup(Pickup);
	}
}

void AIronveilCharacter::ServerTakePickup_Implementation(AIronveilItemPickup* Pickup)
{
	// Within the reach the player's screen went by (and a little more, for the two places the body has on a slow link), alive and on their feet.
	constexpr float ServerReachSlack = 20.f;
	if (!Pickup || !IsAlive() || IsKnockedDown() || FVector::Dist(Pickup->GetActorLocation(), GetActorLocation()) > GetPickupReach() + ServerReachSlack)
	{
		UE_LOG(LogIronveil, Verbose, TEXT("Take from %s refused: out of reach."), *GetNameSafe(Controller));
		return;
	}
	if (!Pickup->TryGiveTo(this, /*bAllowSwap*/ true))
	{
		UE_LOG(LogIronveil, Verbose, TEXT("Take from %s refused: the pickup cannot be used now."), *GetNameSafe(Controller));
	}
}

void AIronveilCharacter::StartHealing(TSubclassOf<UHealingDefinition> Preferred)
{
	if (!CanAct() || IsHealingOrStarting())
	{
		return;
	}
	// Using a medkit lowers the weapon.
	StopSprint();
	Equipment->StopFire();
	const TSubclassOf<UHealingDefinition> Item = HasAuthority() ? TSubclassOf<UHealingDefinition>() : FindHealingItem(Preferred);
	if (Item)
	{
		// Shown at once, and with it the end of a reload; the server decides both again (BeginHealing).
		LocalHealRequestTime = GetWorld()->GetTimeSeconds();
		LocalHealDuration = GetDefault<UHealingDefinition>(Item)->UseDuration;
		// The client's idea of the server's time is corrected now and then; each request must still be later than the one before.
		LocalHealAskedAt = FMath::Max(GetServerTime(), LocalHealAskedAt + UE_KINDA_SMALL_NUMBER);
		Equipment->CancelReload();
		ServerStartHealing(Preferred, LocalHealAskedAt);
		return;
	}
	ServerStartHealing(Preferred, GetServerTime());
}

bool AIronveilCharacter::IsHealingOrStarting() const
{
	const bool bUnanswered = LocalHealAskedAt > FMath::Max(HealAskedAt, HealCalledOffAt);
	return IsHealing() || (bUnanswered && GetWorld()->GetTimeSeconds() - LocalHealRequestTime < HealStartWindow);
}

bool AIronveilCharacter::ServerStartHealing_Validate(TSubclassOf<UHealingDefinition> Preferred, double AskedAt)
{
	return FMath::IsFinite(AskedAt);
}

void AIronveilCharacter::ServerStartHealing_Implementation(TSubclassOf<UHealingDefinition> Preferred, double AskedAt)
{
	// Never below what counts as called off, or a forged time would give a heal that nothing can interrupt (IsHealing).
	HealAskedAt = FMath::Max(AskedAt, 0.0);
	PreferredHealingItem = Preferred;
	BeginHealing();
	PreferredHealingItem = nullptr;
}

void AIronveilCharacter::BeginHealing()
{
	const TCHAR* Refusal = nullptr;
	const TSubclassOf<UHealingDefinition> Item = FindHealingItem(PreferredHealingItem);
	if (!MayUseHands())
	{
		Refusal = TEXT("not alive, or not down yet");
	}
	else if (IsHealing())
	{
		Refusal = TEXT("already healing");
	}
	else if (!Item)
	{
		Refusal = TEXT("no healing item that would help");
	}
	else if (Equipment->GetReloadAskedAt() > HealAskedAt)
	{
		// The two requests travel by themselves and can overtake each other.
		Refusal = TEXT("a reload was asked for after it");
	}
	if (Refusal)
	{
		UE_LOG(LogIronveil, Verbose, TEXT("Healing for %s refused: %s."), *GetNameSafe(Controller), Refusal);
		return;
	}

	Equipment->CancelReload();
	HealingItem = Item;
	HealDuration = GetDefault<UHealingDefinition>(Item)->UseDuration;
	HealEndTime = GetServerTime() + HealDuration;
	GetWorldTimerManager().SetTimer(HealTimer, this, &ThisClass::FinishHealing, HealDuration, false);
	UE_LOG(LogIronveil, Verbose, TEXT("Healing: %s started a %s (%.1f s)."), *GetNameSafe(Controller), *GetNameSafe(Item.Get()), HealDuration);
}

void AIronveilCharacter::FinishHealing()
{
	HealEndTime = 0.0;
	const AController* OwningController = GetController();
	UInventoryComponent* Inventory = OwningController ? OwningController->FindComponentByClass<UInventoryComponent>() : nullptr;
	if (!IsAlive() || !Inventory || !HealingItem || Inventory->RemoveItem(HealingItem, 1) == 0)
	{
		return;
	}
	const UHealingDefinition* Used = GetDefault<UHealingDefinition>(HealingItem);
	if (Used->OverTimeSeconds > 0.f)
	{
		// A drink: its health comes in over the next seconds, a step every half second.
		HealOverTimeLeft = Used->HealAmount;
		HealOverTimeRate = Used->HealAmount / Used->OverTimeSeconds;
		HealOverTimeCap = Used->HealCap;
		GetWorldTimerManager().SetTimer(HealOverTimeTimer, this, &ThisClass::TickHealOverTime, 0.5f, true);
		UE_LOG(LogIronveil, Verbose, TEXT("Healing: %s drank %s, %.0f over %.0f s."), *GetNameSafe(Controller), *GetNameSafe(HealingItem.Get()), Used->HealAmount, Used->OverTimeSeconds);
		return;
	}
	const float Healed = Health->Heal(GetHealingGain(*Used));
	UE_LOG(LogIronveil, Verbose, TEXT("Healing: %s healed %.1f, now %.1f."), *GetNameSafe(Controller), Healed, Health->GetHealth());
}

void AIronveilCharacter::TickHealOverTime()
{
	const float Step = FMath::Min(HealOverTimeRate * 0.5f, HealOverTimeLeft);
	const float Room = FMath::Max(HealOverTimeCap - Health->GetHealth(), 0.f);
	if (!IsAlive() || Step <= 0.f)
	{
		GetWorldTimerManager().ClearTimer(HealOverTimeTimer);
		HealOverTimeLeft = 0.f;
		return;
	}
	Health->Heal(FMath::Min(Step, Room));
	HealOverTimeLeft -= Step;
}

void AIronveilCharacter::ApplyFlash(float Seconds)
{
	if (!HasAuthority() || Seconds <= 0.f)
	{
		return;
	}
	FlashedUntil = FMath::Max(FlashedUntil, GetWorld()->GetTimeSeconds() + Seconds);
	ClientFlashed(Seconds);
}

bool AIronveilCharacter::IsFlashed() const
{
	return GetWorld() && GetWorld()->GetTimeSeconds() < FlashedUntil;
}

void AIronveilCharacter::ClientFlashed_Implementation(float Seconds)
{
	LocalFlashStart = GetWorld()->GetTimeSeconds();
	LocalFlashSeconds = Seconds;
}

float AIronveilCharacter::GetFlashAmount() const
{
	if (LocalFlashSeconds <= 0.f || !GetWorld())
	{
		return 0.f;
	}
	// Fully white for the first half, then fading.
	const float Elapsed = static_cast<float>(GetWorld()->GetTimeSeconds() - LocalFlashStart);
	const float Fraction = Elapsed / LocalFlashSeconds;
	return Fraction < 0.5f ? 1.f : FMath::Clamp(1.f - (Fraction - 0.5f) * 2.f, 0.f, 1.f);
}

float AIronveilCharacter::GetHealingGain(const UHealingDefinition& Item) const
{
	const float Cap = FMath::Min(Item.HealCap, Health->GetMaxHealth());
	return FMath::Clamp(Cap - Health->GetHealth(), 0.f, Item.HealAmount);
}

void AIronveilCharacter::InterruptHealing()
{
	if (!IsHealingOrStarting())
	{
		return;
	}
	if (HasAuthority())
	{
		GetWorldTimerManager().ClearTimer(HealTimer);
		HealEndTime = 0.0;
		UE_LOG(LogIronveil, Verbose, TEXT("Healing: %s was interrupted; the item is kept."), *GetNameSafe(Controller));
	}
	else if (IsLocallyControlled())
	{
		// Predicted at once; the server confirms (and would also notice the shot, sprint or switch itself).
		HealCalledOffAt = LocalHealAskedAt;
		ServerInterruptHealing();
	}
}

void AIronveilCharacter::ServerInterruptHealing_Implementation()
{
	InterruptHealing();
}

float AIronveilCharacter::GetHealingProgress() const
{
	if (IsHealing())
	{
		return HealDuration > 0.f ? FMath::Clamp(1.f - static_cast<float>((HealEndTime - GetServerTime()) / HealDuration), 0.f, 1.f) : 0.f;
	}
	if (IsHealingOrStarting() && LocalHealDuration > 0.f)
	{
		return FMath::Clamp(static_cast<float>(GetWorld()->GetTimeSeconds() - LocalHealRequestTime) / LocalHealDuration, 0.f, 1.f);
	}
	return 0.f;
}

TSubclassOf<UHealingDefinition> AIronveilCharacter::FindHealingItem(TSubclassOf<UHealingDefinition> Preferred) const
{
	const AController* OwningController = GetController();
	const UInventoryComponent* Inventory = OwningController ? OwningController->FindComponentByClass<UInventoryComponent>() : nullptr;
	if (!Inventory)
	{
		return nullptr;
	}
	if (Preferred && Inventory->GetItemCount(Preferred) > 0 && GetHealingGain(*GetDefault<UHealingDefinition>(Preferred)) > 0.f)
	{
		return Preferred;
	}
	// The one that heals the most now; between two that heal the same, the quicker.
	TSubclassOf<UHealingDefinition> Best;
	float BestGain = 0.f;
	float BestDuration = 0.f;
	for (const FInventoryEntry& Entry : Inventory->GetEntries())
	{
		if (Entry.Count <= 0 || !Entry.Item || !Entry.Item->IsChildOf(UHealingDefinition::StaticClass()))
		{
			continue;
		}
		const UHealingDefinition* Item = GetDefault<UHealingDefinition>(Entry.Item);
		const float Gain = GetHealingGain(*Item);
		if (Gain > BestGain + 0.5f || (Gain > 0.f && FMath::IsNearlyEqual(Gain, BestGain, 0.5f) && Item->UseDuration < BestDuration))
		{
			Best = TSubclassOf<UHealingDefinition>(Entry.Item.Get());
			BestGain = Gain;
			BestDuration = Item->UseDuration;
		}
	}
	return Best;
}

double AIronveilCharacter::GetServerTime() const
{
	const UWorld* World = GetWorld();
	const AGameStateBase* GameState = World ? World->GetGameState() : nullptr;
	return GameState ? GameState->GetServerWorldTimeSeconds() : (World ? World->GetTimeSeconds() : 0.0);
}

void AIronveilCharacter::SetAiming(bool bNewAiming)
{
	bIsAiming = bNewAiming;
	if (UIronveilCharacterMovementComponent* Movement = GetIronveilMovement())
	{
		Movement->SetAiming(bNewAiming);
	}
}

void AIronveilCharacter::HandleWeaponEquipped(const AIronveilWeapon& /*Weapon*/)
{
	// Each weapon's scope opens at its own first magnification. How the body holds the weapon follows the hand
	// (UWeaponCarryComponent, UIronveilAnimInstance).
	ScopeZoomIndex = 0;
}

void AIronveilCharacter::PlayWeaponMontage(const TSoftObjectPtr<UAnimMontage>& Montage, float Duration)
{
	if (GetNetMode() == NM_DedicatedServer || bDeathPlayed || Montage.IsNull())
	{
		return;
	}
	UAnimInstance* AnimInstance = GetMesh()->GetAnimInstance();
	UAnimMontage* Loaded = Montage.LoadSynchronous();
	if (!AnimInstance || !Loaded)
	{
		return;
	}
	const float Length = Loaded->GetPlayLength();
	const float PlayRate = (Duration > 0.f && Length > 0.f) ? Length / Duration : 1.f;
	AnimInstance->Montage_Play(Loaded, PlayRate);
}

void AIronveilCharacter::StopWeaponMontage(const TSoftObjectPtr<UAnimMontage>& Montage)
{
	// One that is not loaded has never been played.
	UAnimInstance* AnimInstance = GetMesh()->GetAnimInstance();
	const UAnimMontage* Playing = Montage.Get();
	if (AnimInstance && Playing && AnimInstance->Montage_IsPlaying(Playing))
	{
		AnimInstance->Montage_Stop(CalledOffMontageBlend, Playing);
	}
}

void AIronveilCharacter::FellOutOfWorld(const UDamageType& DamageType)
{
	// Route through the damage pipeline so falling out counts as an elimination instead of silently destroying the pawn.
	if (HasAuthority() && IsAlive())
	{
		FDamageSpec Spec;
		Spec.Amount = Health->GetMaxHealth() * 10.f;
		Spec.DamageType = IronveilTags::Damage_Type_World;
		Spec.HitZone = IronveilTags::HitZone_Body;
		UDamagePipeline::ApplyDamage(this, Spec);
	}
	Super::FellOutOfWorld(DamageType);
}

void AIronveilCharacter::HandleDeath(const FDamageResult& KillingBlow)
{
	// Server only. What every machine shows is driven by the replicated dead state (PlayDeath).
	InterruptHealing();
	if (!Cast<APlayerController>(Controller))
	{
		SetLifeSpan(BotCorpseLifeSpan);
	}
}

void AIronveilCharacter::HandleDeathStateChanged(UHealthComponent* HealthComponent, bool bIsDead)
{
	// A character never comes back to life; the next life is a new pawn.
	if (bIsDead)
	{
		Throw->Cancel();
		PlayDeath();
	}
}

void AIronveilCharacter::PlayDeath()
{
	if (bDeathPlayed)
	{
		return;
	}
	const FVector BodyForward = FRotator(0.f, BodyFacing.GetYaw(), 0.f).Vector();
	const bool bMovingBackward = FVector::DotProduct(GetVelocity(), BodyForward) < -BackwardDeathSpeed;
	// As it was seen until now: another machine hears of the death and of the stop at once.
	const bool bInTheAir = IsOverTheLand(ShownDropStage);

	StopSprint();
	SetAiming(false);
	Equipment->HandleOwnerDeath();
	// Set after the calls above, which still need the living presentation (the weapon's last montage, for one).
	bDeathPlayed = true;

	UCharacterMovementComponent* Movement = GetCharacterMovement();
	Movement->StopMovementImmediately();
	Movement->DisableMovement();

	GetCapsuleComponent()->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);
	BodyHitbox->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	HeadHitbox->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	if (bInTheAir && GetNetMode() != NM_DedicatedServer)
	{
		// The death clips begin a fall from the feet.
		FallFromAir(Movement->GetLastUpdateVelocity());
	}
	else if (GetNetMode() != NM_DedicatedServer)
	{
		const TSoftObjectPtr<UAnimSequenceBase>& Fall = bMovingBackward ? DeathBackwardAnimation : DeathForwardAnimation;
		if (UAnimSequenceBase* FallAnimation = Fall.LoadSynchronous())
		{
			GetMesh()->PlayAnimation(FallAnimation, /*bLooping*/ false);
		}
		FTimerHandle FallTimer;
		GetWorldTimerManager().SetTimer(FallTimer, FTimerDelegate::CreateUObject(this, &ThisClass::FallLimp, bMovingBackward ? -FallPush : FallPush), FallClipSeconds, false);
	}
}

bool AIronveilCharacter::GoLimp()
{
	// Each machine's own, and only to look at: nothing in play touches a dead body.
	USkeletalMeshComponent* Body = GetMesh();
	if (!Body->GetPhysicsAsset())
	{
		return false;
	}
	Body->SetCollisionObjectType(ECC_PhysicsBody);
	Body->SetCollisionResponseToAllChannels(ECR_Ignore);
	Body->SetCollisionResponseToChannel(ECC_WorldStatic, ECR_Block);
	Body->SetCollisionEnabled(ECollisionEnabled::PhysicsOnly);
	Body->SetSimulatePhysics(true);
	Body->SetLinearDamping(FallDamping);
	Body->SetAngularDamping(FallTurnDamping);
	return true;
}

void AIronveilCharacter::FallLimp(float Push)
{
	if (!GoLimp())
	{
		return;
	}
	const USkeletalMeshComponent* Body = GetMesh();
	// Pushed at the chest alone it folded at the waist and sank down in a heap.
	const FVector Way = FRotator(0.f, BodyFacing.GetYaw(), 0.f).Vector() * Push;
	const double Feet = Body->GetComponentLocation().Z;
	for (FBodyInstance* Part : Body->Bodies)
	{
		if (Part)
		{
			const double Height = FMath::Clamp((Part->GetCOMPosition().Z - Feet) / FallHeadHeight, 0.0, 1.0);
			Part->AddImpulse(Way * Height, /*bVelChange*/ true);
		}
	}
}

void AIronveilCharacter::ApplyAppearance()
{
	if (GetNetMode() == NM_DedicatedServer)
	{
		return;
	}

	USkeletalMeshComponent* Body = GetMesh();
	USkeletalMesh* BodyAsset = BodyMesh.LoadSynchronous();
	if (BodyAsset && Body->GetSkeletalMeshAsset() != BodyAsset)
	{
		Body->SetSkeletalMeshAsset(BodyAsset);
		BodyMaterials.Reset();
		HeadMaterial = nullptr;
		UniformColor = FLinearColor::Transparent;
		// Carried weapons sit on the new body's bones, and its own parts show or hide anew.
		WeaponCarry->Refresh();
	}
	if (!ContactShade)
	{
		ContactShade = NewObject<UContactShadeComponent>(this, TEXT("ContactShade"), RF_Transient);
		ContactShade->SetupAttachment(GetCapsuleComponent());
		ContactShade->RegisterComponent();
		ContactShade->LieUnder(Body);
	}
	if (!Body->GetAnimClass() && !bDeathPlayed)
	{
		if (UClass* AnimClass = BodyAnimClass.LoadSynchronous())
		{
			Body->SetAnimInstanceClass(AnimClass);
		}
	}
	if (BodyMaterials.IsEmpty())
	{
		const int32 HeadIndex = Body->GetMaterialIndex(FOwnLook::HeadSlot);
		for (int32 Index = 0; Index < Body->GetNumMaterials(); ++Index)
		{
			// Only materials with the team colour get their own instance; any others stay shared.
			const UMaterialInterface* Source = Body->GetMaterial(Index);
			FLinearColor CurrentTint;
			if (!Source || !Source->GetVectorParameterValue(FMaterialParameterInfo(UniformPaint::Tint), CurrentTint))
			{
				continue;
			}
			if (UMaterialInstanceDynamic* Material = Body->CreateDynamicMaterialInstance(Index))
			{
				BodyMaterials.Add(Material);
				if (Index == HeadIndex)
				{
					HeadMaterial = Material;
				}
			}
		}
	}
	ApplyUniformColor();
}

void AIronveilCharacter::ApplyUniformColor()
{
	// The dead lose their player; they keep the colour they fell in.
	const AIronveilPlayerState* Wearer = GetPlayerState<AIronveilPlayerState>();
	const FLinearColor Color = Wearer ? GetUniformColor(*Wearer, *GetWorld()) : (UniformColor == FLinearColor::Transparent ? UniformPaint::Neutral : UniformColor);
	// On their own screen a player is the character the lobby shows them.
	const int32 LookNumber = !Wearer ? OwnLookNumber : (Color == UniformPaint::Own ? INDEX_NONE : Wearer->GetPlayerId());
	if (Color == UniformColor && LookNumber == OwnLookNumber)
	{
		return;
	}
	UniformColor = Color;
	OwnLookNumber = LookNumber;
	const FOwnLook Look = LookNumber == INDEX_NONE ? FOwnLook() : FOwnLook::Of(LookNumber);
	for (UMaterialInstanceDynamic* Material : BodyMaterials)
	{
		const bool bHead = Material == HeadMaterial;
		Material->SetVectorParameterValue(UniformPaint::Tint, bHead ? Look.Hair / FOwnLook::DyeStrength : Color);
		Material->SetVectorParameterValue(FOwnLook::Tint, bHead ? Look.Skin : Look.Trousers);
	}
}

bool AIronveilCharacter::CanAct() const
{
	return IsAlive() && !IsKnockedDown() && !bBlownOver && !ReviveTarget && GetDropStage() == EIronveilDropStage::None;
}

bool AIronveilCharacter::IsKnockedDown() const
{
	return Health && Health->IsKnockedDown();
}

void AIronveilCharacter::HandleKnockedDownChanged(UHealthComponent* HealthComponent, bool bKnockedDown)
{
	if (!IsAlive())
	{
		return;
	}
	UIronveilCharacterMovementComponent* Movement = GetIronveilMovement();
	// The one moving this body (its owner, or the server for a bot) changes its stance; the moves carry it.
	const bool bMovesThisBody = IsLocallyControlled();
	if (bKnockedDown)
	{
		StopSprint();
		SetAiming(false);
		Equipment->StopFire();
		InterruptHealing();
		Throw->Cancel();
		if (HasAuthority())
		{
			StopRevive();
		}
		if (bMovesThisBody)
		{
			Equipment->HolsterActiveWeapon();
			if (Movement)
			{
				Movement->SetWantsToProne(true);
			}
		}
		UE_LOG(LogIronveil, Verbose, TEXT("%s is knocked down."), *GetName());
	}
	else
	{
		if (bMovesThisBody && Movement)
		{
			Movement->SetWantsToProne(false);
			UnCrouch();
		}
		UE_LOG(LogIronveil, Verbose, TEXT("%s is back up."), *GetName());
	}
}

AIronveilCharacter* AIronveilCharacter::FindRevivable() const
{
	const int32 Team = AIronveilPlayerState::GetTeamIdOf(this);
	if (Team == INDEX_NONE || !CanAct())
	{
		return nullptr;
	}
	AIronveilCharacter* Nearest = nullptr;
	float NearestDistanceSquared = FMath::Square(ReviveRange);
	for (TActorIterator<AIronveilCharacter> It(GetWorld()); It; ++It)
	{
		AIronveilCharacter* Mate = *It;
		if (Mate == this || !Mate->IsAlive() || !Mate->IsKnockedDown() || AIronveilPlayerState::GetTeamIdOf(Mate) != Team)
		{
			continue;
		}
		const AIronveilCharacter* Reviver = Mate->FindReviver();
		const float DistanceSquared = FVector::DistSquared(Mate->GetActorLocation(), GetActorLocation());
		if ((!Reviver || Reviver == this) && DistanceSquared < NearestDistanceSquared)
		{
			Nearest = Mate;
			NearestDistanceSquared = DistanceSquared;
		}
	}
	return Nearest;
}

AIronveilCharacter* AIronveilCharacter::FindReviver() const
{
	for (TActorIterator<AIronveilCharacter> It(GetWorld()); It; ++It)
	{
		if (It->ReviveTarget == this)
		{
			return *It;
		}
	}
	return nullptr;
}

float AIronveilCharacter::GetReviveProgress() const
{
	const AIronveilCharacter* Reviver = ReviveTarget ? this : (IsKnockedDown() ? FindReviver() : nullptr);
	const AGameStateBase* GameState = GetWorld()->GetGameState();
	if (!Reviver || !GameState || Reviver->ReviveSeconds <= 0.f)
	{
		return 0.f;
	}
	return FMath::Clamp(static_cast<float>((GameState->GetServerWorldTimeSeconds() - Reviver->ReviveStartTime) / Reviver->ReviveSeconds), 0.f, 1.f);
}

void AIronveilCharacter::StartRevive(AIronveilCharacter& Target)
{
	const AGameStateBase* GameState = GetWorld()->GetGameState();
	ReviveTarget = &Target;
	ReviveStartTime = GameState ? GameState->GetServerWorldTimeSeconds() : GetWorld()->GetTimeSeconds();
	StopSprint();
	SetAiming(false);
	Equipment->StopFire();
	InterruptHealing();
	Target.GetHealth()->SetBleedPaused(true);
	UE_LOG(LogIronveil, Log, TEXT("%s is reviving %s."), *GetName(), *Target.GetName());
}

void AIronveilCharacter::StopRevive()
{
	if (AIronveilCharacter* Target = ReviveTarget)
	{
		Target->GetHealth()->SetBleedPaused(false);
		ReviveTarget = nullptr;
	}
}

void AIronveilCharacter::UpdateRevive()
{
	AIronveilCharacter* Target = ReviveTarget;
	if (!Target)
	{
		return;
	}
	const bool bStillValid = IsAlive() && !IsKnockedDown() && Target->IsAlive() && Target->IsKnockedDown()
		&& FVector::DistSquared(Target->GetActorLocation(), GetActorLocation()) <= FMath::Square(ReviveRange * 1.3f);
	if (!bStillValid)
	{
		StopRevive();
		return;
	}
	if (GetReviveProgress() >= 1.f)
	{
		ReviveTarget = nullptr;
		Target->GetHealth()->Revive(ReviveHealth);
		UE_LOG(LogIronveil, Log, TEXT("%s revived %s with %.0f health."), *GetName(), *Target->GetName(), ReviveHealth);
	}
}

void AIronveilCharacter::ApplyBlastLaunch(const FVector& Velocity, bool bKnockOver)
{
	if (!HasAuthority() || !IsAlive())
	{
		return;
	}
	const bool bThrowOver = bKnockOver && !IsKnockedDown();
	if (bThrowOver)
	{
		bBlownOver = true;
		bBlownOverLanded = false;
		StopSprint();
		SetAiming(false);
		Equipment->StopFire();
		InterruptHealing();
		Throw->Cancel();
		StopRevive();
		GetWorldTimerManager().ClearTimer(GetUpTimer);
	}
	LaunchCharacter(Velocity, /*bXYOverride*/ true, /*bZOverride*/ true);
	// The owner flies the same arc in its own simulation, so the blast reads as movement, not a correction.
	if (!IsLocallyControlled())
	{
		ClientBlastLaunch(Velocity, bThrowOver);
	}
	UE_LOG(LogIronveil, Verbose, TEXT("%s thrown by a blast at %.0f cm/s%s."), *GetName(), Velocity.Size(), bThrowOver ? TEXT(", over") : TEXT(""));
}

void AIronveilCharacter::ClientBlastLaunch_Implementation(FVector_NetQuantize10 Velocity, bool bKnockOver)
{
	if (bKnockOver)
	{
		bBlownOver = true;
		bBlownOverLanded = false;
		StopSprint();
		SetAiming(false);
	}
	LaunchCharacter(Velocity, true, true);
}

void AIronveilCharacter::Landed(const FHitResult& Hit)
{
	Super::Landed(Hit);
	if (!bBlownOver || bBlownOverLanded)
	{
		return;
	}
	// Down where the blast dropped them: lying flat, then up again.
	bBlownOverLanded = true;
	if (IsLocallyControlled())
	{
		if (UIronveilCharacterMovementComponent* Movement = GetIronveilMovement())
		{
			Crouch();
			Movement->SetWantsToProne(true);
		}
	}
	if (HasAuthority())
	{
		GetWorldTimerManager().SetTimer(GetUpTimer, this, &ThisClass::GetUpAfterBlast, BlastGetUpSeconds, false);
	}
}

void AIronveilCharacter::GetUpAfterBlast()
{
	bBlownOver = false;
	OnRep_BlownOver();
}

void AIronveilCharacter::OnRep_BlownOver()
{
	if (!bBlownOver && IsLocallyControlled() && IsAlive() && !IsKnockedDown())
	{
		if (UIronveilCharacterMovementComponent* Movement = GetIronveilMovement())
		{
			Movement->SetWantsToProne(false);
			UnCrouch();
		}
	}
}

void AIronveilCharacter::TakeLoot(AIronveilLootBox* Box, int32 Index)
{
	if (Box && CanAct())
	{
		ServerTakeLoot(Box, Index);
	}
}

void AIronveilCharacter::ServerTakeLoot_Implementation(AIronveilLootBox* Box, int32 Index)
{
	// The box must be in reach of this character; the box applies the pickups' rules.
	constexpr float LootReachScale = 2.f;
	if (!Box || !CanAct() || FVector::DistSquared(Box->GetActorLocation(), GetActorLocation()) > FMath::Square(InteractRange * LootReachScale))
	{
		UE_LOG(LogIronveil, Verbose, TEXT("Loot from %s refused: out of reach."), *GetNameSafe(Controller));
		return;
	}
	Box->GiveEntry(*this, Index);
}

void AIronveilCharacter::UpdateWaterRipples(float DeltaSeconds)
{
	constexpr float MinRippleDepth = 15.f;
	constexpr float RippleViewDistance = 6000.f;
	RippleClock -= DeltaSeconds;
	if (RippleClock > 0.f || !IsAlive())
	{
		return;
	}
	const AIronveilMapInfo* Info = AIronveilMapInfo::Find(GetWorld());
	if (!Info || !Info->bHasWater)
	{
		RippleClock = 1.f;
		return;
	}
	const UCapsuleComponent* Capsule = GetCapsuleComponent();
	const float FeetZ = GetActorLocation().Z - Capsule->GetScaledCapsuleHalfHeight();
	const float Depth = Info->WaterHeight - FeetZ;
	if (Depth < MinRippleDepth || Depth > Capsule->GetScaledCapsuleHalfHeight() * 2.f || !IronveilWeaponEffects::IsNearLocalView(GetWorld(), GetActorLocation(), RippleViewDistance))
	{
		RippleClock = 0.25f;
		return;
	}
	// More rings, wider and stronger, the faster the body pushes through the water; a slow wade barely stirs it.
	const FVector Velocity = GetVelocity();
	const float Pace = FMath::Clamp(Velocity.Size2D() / 600.f, 0.f, 1.f);
	RippleClock = FMath::Lerp(0.6f, 0.1f, Pace);
	const FVector Surface(GetActorLocation().X, GetActorLocation().Y, Info->WaterHeight + 1.f);
	AWaterRipple::Spawn(GetWorld(), Surface, Velocity, Pace);
}

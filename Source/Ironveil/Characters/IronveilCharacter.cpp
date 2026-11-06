#include "Characters/IronveilCharacter.h"

#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimSequenceBase.h"
#include "Camera/CameraComponent.h"
#include "Characters/IronveilCharacterMovementComponent.h"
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
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/SpringArmComponent.h"
#include "GameModes/IronveilGameState.h"
#include "HAL/IConsoleManager.h"
#include "Inventory/InventoryComponent.h"
#include "Items/HealingDefinition.h"
#include "Items/ItemPickup.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Net/UnrealNetwork.h"
#include "Player/IronveilPlayerState.h"
#include "TimerManager.h"
#include "Weapons/EquipmentComponent.h"
#include "Weapons/IronveilWeapon.h"
#include "Weapons/ThrowComponent.h"
#include "Weapons/WeaponCarryComponent.h"
#include "Weapons/WeaponDefinition.h"

namespace
{
	// Epic's sample mannequins (Content/Characters/Mannequins) and the generated body animation blueprint.
	const TCHAR* MannyMeshPath = TEXT("/Game/Characters/Mannequins/Meshes/SKM_Manny_Simple.SKM_Manny_Simple");
	const TCHAR* QuinnMeshPath = TEXT("/Game/Characters/Mannequins/Meshes/SKM_Quinn_Simple.SKM_Quinn_Simple");
	const TCHAR* BodyAnimClassPath = TEXT("/Game/Characters/Animations/ABP_IronveilBody.ABP_IronveilBody_C");
	const TCHAR* DeathForwardPath = TEXT("/Game/Characters/Mannequins/Anims/Death/MM_Death_Front_01.MM_Death_Front_01");
	const TCHAR* DeathBackwardPath = TEXT("/Game/Characters/Mannequins/Anims/Death/MM_Death_Back_01.MM_Death_Back_01");

	/** The mannequin materials' colour for their painted panels. */
	const FName TeamTintParameter = TEXT("Paint Tint");
	/** The panels cover most of the body, so the team colour is darkened to read as a uniform, not a glow. */
	constexpr float TeamPaintBrightness = 0.45f;

	constexpr float CapsuleRadius = 34.f;
	constexpr float StandingHalfHeight = 88.f;

	// The third-person camera: behind and over the right shoulder, the battle-royale framing.
	constexpr float CameraArmLength = 260.f;
	const FVector CameraShoulderOffset(0.f, 50.f, 35.f);
	/** The arm pivots a little below the eyes, so the view clears the head without looking down on it. */
	constexpr float CameraPivotBelowEyes = 5.f;

	// Hitboxes are fixed shapes fitted to the mannequin, placed by height above the floor for each stance. Fixed shapes
	// keep the server's hit test independent of animation, which it never runs, and identical to the clients'.
	constexpr float HeadHitboxRadius = 15.f;
	constexpr float BodyHitboxRadius = 30.f;
	constexpr float BodyHitboxHalfHeight = 75.f;
	/** The torso along the body hitbox's axis, as shares of its half height from the centre: the hips to the top of the chest. */
	constexpr float TorsoLowShare = 0.1f;
	constexpr float TorsoHighShare = 0.75f;

	struct FHitboxStance
	{
		float HeadHeight;
		/** The head sits ahead of the hips, and leans toward the right shoulder, while the weapon is held up. */
		float HeadForward;
		float HeadRight;
		float BodyCentreHeight;
	};
	constexpr FHitboxStance StandingHitboxes{ 163.f, 4.f, 6.f, 75.f };
	/** The crouched body keeps its shape and sinks into the floor, which stops any shot before it reaches that part. */
	constexpr FHitboxStance CrouchedHitboxes{ 118.f, 12.f, 6.f, 35.f };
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

	/** Moving backwards faster than this when killed plays the backward fall. */
	constexpr float BackwardDeathSpeed = 50.f;

#if !UE_BUILD_SHIPPING
	TAutoConsoleVariable<int32> CVarDrawHitboxes(
		TEXT("ironveil.DrawHitboxes"),
		0,
		TEXT("1: draw every character's hitboxes (for fitting them to the body)."),
		ECVF_Cheat);

	TAutoConsoleVariable<float> CVarCameraOrbit(
		TEXT("ironveil.CameraOrbit"),
		0.f,
		TEXT("Test only: swings the local player's third-person camera this many degrees around the character (180 looks at its front) without turning the character."),
		ECVF_Cheat);
#endif

	FLinearColor GetTeamColor(int32 TeamId, bool bFreeForAll)
	{
		const FLinearColor Friendly(0.10f, 0.35f, 0.90f);
		const FLinearColor Hostile(0.85f, 0.15f, 0.10f);
		if (TeamId == INDEX_NONE)
		{
			return FLinearColor(0.50f, 0.50f, 0.50f);
		}
		// In free-for-all everyone is an opponent, so every participant wears the hostile colour.
		if (bFreeForAll)
		{
			return Hostile;
		}
		return TeamId == 0 ? Friendly : (TeamId == 1 ? Hostile : FLinearColor(0.50f, 0.50f, 0.50f));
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
	Body->SetRelativeLocationAndRotation(FVector(0.f, 0.f, -StandingHalfHeight), FRotator(0.f, -90.f, 0.f));
	Body->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::OnlyTickPoseWhenRendered;

	bUseControllerRotationYaw = true;
	bUseControllerRotationPitch = false;
	bUseControllerRotationRoll = false;
	// The mannequin's eyes, standing and crouched.
	BaseEyeHeight = 72.f;
	CrouchedEyeHeight = 50.f;

	CameraBoom = CreateDefaultSubobject<USpringArmComponent>(TEXT("CameraBoom"));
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

	BodyMeshes.Add(TSoftObjectPtr<USkeletalMesh>(FSoftObjectPath(MannyMeshPath)));
	BodyMeshes.Add(TSoftObjectPtr<USkeletalMesh>(FSoftObjectPath(QuinnMeshPath)));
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
	DOREPLIFETIME(AIronveilCharacter, HealDuration);
}

void AIronveilCharacter::BeginPlay()
{
	Super::BeginPlay();

	ApplyHitboxStance();
	LagCompensation->SetHitboxes({ BodyHitbox, HeadHitbox });
	Health->OnDeath.AddUObject(this, &ThisClass::HandleDeath);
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
	const bool bFirstPerson = IsViewedInFirstPerson();
	GetMesh()->SetOwnerNoSee(bFirstPerson);
	for (int32 Slot = 0; Slot < static_cast<int32>(EWeaponSlot::Count); ++Slot)
	{
		if (AIronveilWeapon* Weapon = Equipment->GetWeaponInSlot(static_cast<EWeaponSlot>(Slot)))
		{
			Weapon->ApplyViewpoint(bFirstPerson);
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
		UpdateLocalView(DeltaSeconds);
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
	}
#endif
}

void AIronveilCharacter::UpdateLocalView(float DeltaSeconds)
{
	// The capsule shrinks at once when crouching; the cameras ease down to the new eye height instead of jumping.
	const float HalfHeight = GetCapsuleComponent()->GetUnscaledCapsuleHalfHeight();
	const float TargetViewHeight = HalfHeight + BaseEyeHeight;
	ViewHeight = ViewHeight < 0.f ? TargetViewHeight : FMath::FInterpTo(ViewHeight, TargetViewHeight, DeltaSeconds, ViewHeightInterpSpeed);
	const float EyeOffset = ViewHeight - HalfHeight;
	FirstPersonCamera->SetRelativeLocation(FVector(0.f, 0.f, EyeOffset));
	CameraBoom->SetRelativeLocation(FVector(0.f, 0.f, EyeOffset - CameraPivotBelowEyes));

#if !UE_BUILD_SHIPPING
	// Test only: look at the character from the side or front while it keeps facing the view direction.
	const float Orbit = CVarCameraOrbit.GetValueOnGameThread();
	CameraBoom->bUsePawnControlRotation = Orbit == 0.f;
	if (Orbit != 0.f && Controller)
	{
		CameraBoom->SetWorldRotation(Controller->GetControlRotation() + FRotator(0.f, Orbit, 0.f));
	}
#endif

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

	// A shot's kick settles quickly; the scope feels it at half strength.
	FireKick = FMath::FInterpTo(FireKick, 0.f, DeltaSeconds, FireKickRecovery);
	ThirdPersonCamera->SetRelativeLocation(FVector(-FireKick * FireKickPullback, 0.f, 0.f));
	ThirdPersonCamera->SetFieldOfView(HipFieldOfView + FireKick * FireKickFieldOfView);
	if (bScoped)
	{
		const float TargetFieldOfView = GetZoomedFieldOfView(HipFieldOfView, GetScopeZoom());
		ScopeFieldOfView = FMath::FInterpTo(ScopeFieldOfView, TargetFieldOfView, DeltaSeconds, FieldOfViewInterpSpeed);
		FirstPersonCamera->SetFieldOfView(ScopeFieldOfView + FireKick * FireKickFieldOfView * 0.5f);
	}
}

void AIronveilCharacter::AddFireKick(float Strength)
{
	FireKick = FMath::Min(FireKick + FMath::Max(Strength, 0.f), MaxFireKick);
}

float AIronveilCharacter::GetScopeZoom() const
{
	const AIronveilWeapon* Weapon = IsViewedInFirstPerson() ? Equipment->GetActiveWeapon() : nullptr;
	const UWeaponDefinition* Definition = Weapon ? Weapon->GetDefinition() : nullptr;
	if (!Definition || Definition->Presentation.ScopeZoomLevels.IsEmpty())
	{
		return 1.f;
	}
	const TArray<float>& Levels = Definition->Presentation.ScopeZoomLevels;
	return FMath::Max(Levels[ScopeZoomIndex % Levels.Num()], 1.f);
}

void AIronveilCharacter::CycleScopeZoom()
{
	const AIronveilWeapon* Weapon = IsViewedInFirstPerson() ? Equipment->GetActiveWeapon() : nullptr;
	const UWeaponDefinition* Definition = Weapon ? Weapon->GetDefinition() : nullptr;
	if (Definition && Definition->Presentation.ScopeZoomLevels.Num() > 1)
	{
		ScopeZoomIndex = (ScopeZoomIndex + 1) % Definition->Presentation.ScopeZoomLevels.Num();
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
	const FHitboxStance& Stance = bIsCrouched ? CrouchedHitboxes : StandingHitboxes;
	HeadHitbox->SetRelativeLocation(FVector(Stance.HeadForward, Stance.HeadRight, FloorOffset + Stance.HeadHeight));
	BodyHitbox->SetCapsuleSize(BodyHitboxRadius, BodyHitboxHalfHeight);
	BodyHitbox->SetRelativeLocationAndRotation(FVector(0.f, 0.f, FloorOffset + Stance.BodyCentreHeight), FRotator::ZeroRotator);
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
	if (!IsAlive() || !Movement)
	{
		return;
	}
	// Prone travels in the saved moves like crouch, so the owner predicts it and the server replays it.
	if (Movement->WantsToProne())
	{
		Movement->SetWantsToProne(false);
		return;
	}
	StopSprint();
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

bool AIronveilCharacter::IsSprinting() const
{
	const UIronveilCharacterMovementComponent* Movement = GetIronveilMovement();
	return Movement && Movement->IsSprinting();
}

void AIronveilCharacter::MoveInput(const FVector2D& Input)
{
	if (!IsAlive() || !Controller)
	{
		return;
	}

	const FRotator YawRotation(0.f, Controller->GetControlRotation().Yaw, 0.f);
	const FRotationMatrix YawMatrix(YawRotation);
	AddMovementInput(YawMatrix.GetUnitAxis(EAxis::X), Input.Y);
	AddMovementInput(YawMatrix.GetUnitAxis(EAxis::Y), Input.X);
}

void AIronveilCharacter::StartSprint()
{
	if (!IsAlive())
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
	if (!IsAlive())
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
	UIronveilCharacterMovementComponent* Movement = GetIronveilMovement();
	if (Movement && Movement->WantsToProne())
	{
		Movement->SetWantsToProne(false);
		return;
	}
	if (bIsCrouched)
	{
		UnCrouch();
		return;
	}
	Super::Jump();
}

void AIronveilCharacter::StartAim()
{
	// No scope with the hands free.
	if (!IsAlive() || !Equipment->GetActiveWeapon())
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
	if (!IsAlive())
	{
		return;
	}
	StopSprint();
	InterruptHealing();
	Equipment->StartFire();
}

void AIronveilCharacter::StopFire()
{
	Equipment->StopFire();
}

void AIronveilCharacter::Reload()
{
	if (IsAlive())
	{
		Equipment->Reload();
	}
}

void AIronveilCharacter::EquipWeaponSlot(EWeaponSlot Slot)
{
	if (IsAlive())
	{
		Equipment->ToggleSlot(Slot);
	}
}

void AIronveilCharacter::StartThrowAim()
{
	if (IsAlive())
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
	if (IsAlive())
	{
		Equipment->EquipNextWeapon();
	}
}

void AIronveilCharacter::Interact()
{
	// On the server (bots, the host) the RPC simply runs here.
	if (IsAlive())
	{
		ServerInteract();
	}
}

void AIronveilCharacter::ServerInteract_Implementation()
{
	AIronveilItemPickup* Pickup = IsAlive() ? AIronveilItemPickup::FindNearestAvailable(GetWorld(), GetActorLocation(), InteractRange) : nullptr;
	if (!Pickup || !Pickup->TryGiveTo(this, /*bAllowSwap*/ true))
	{
		UE_LOG(LogIronveil, Verbose, TEXT("Interact from %s refused: %s."), *GetNameSafe(Controller),
			Pickup ? TEXT("the pickup cannot be used now") : TEXT("nothing in reach"));
	}
}

void AIronveilCharacter::StartHealing()
{
	if (!IsAlive() || IsHealing())
	{
		return;
	}
	// Using a medkit lowers the weapon.
	StopSprint();
	Equipment->StopFire();
	ServerStartHealing();
}

void AIronveilCharacter::ServerStartHealing_Implementation()
{
	BeginHealing();
}

void AIronveilCharacter::BeginHealing()
{
	const TCHAR* Refusal = nullptr;
	const TSubclassOf<UHealingDefinition> Item = FindHealingItem();
	if (!IsAlive())
	{
		Refusal = TEXT("not alive");
	}
	else if (IsHealing())
	{
		Refusal = TEXT("already healing");
	}
	else if (!Item)
	{
		Refusal = TEXT("no healing item");
	}
	else if (Health->GetHealth() >= Health->GetMaxHealth())
	{
		Refusal = TEXT("health is full");
	}
	if (Refusal)
	{
		UE_LOG(LogIronveil, Verbose, TEXT("Healing for %s refused: %s."), *GetNameSafe(Controller), Refusal);
		return;
	}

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
	const float Healed = Health->Heal(GetDefault<UHealingDefinition>(HealingItem)->HealAmount);
	UE_LOG(LogIronveil, Verbose, TEXT("Healing: %s healed %.1f, now %.1f."), *GetNameSafe(Controller), Healed, Health->GetHealth());
}

void AIronveilCharacter::InterruptHealing()
{
	if (!IsHealing())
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
		HealEndTime = 0.0;
		ServerInterruptHealing();
	}
}

void AIronveilCharacter::ServerInterruptHealing_Implementation()
{
	InterruptHealing();
}

float AIronveilCharacter::GetHealingProgress() const
{
	if (!IsHealing() || HealDuration <= 0.f)
	{
		return 0.f;
	}
	return FMath::Clamp(1.f - static_cast<float>((HealEndTime - GetServerTime()) / HealDuration), 0.f, 1.f);
}

TSubclassOf<UHealingDefinition> AIronveilCharacter::FindHealingItem() const
{
	const AController* OwningController = GetController();
	const UInventoryComponent* Inventory = OwningController ? OwningController->FindComponentByClass<UInventoryComponent>() : nullptr;
	return Inventory ? Inventory->FindFirstItemOfClass<UHealingDefinition>() : nullptr;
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
	const bool bMovingBackward = FVector::DotProduct(GetVelocity(), GetActorForwardVector()) < -BackwardDeathSpeed;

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

	if (GetNetMode() != NM_DedicatedServer)
	{
		const TSoftObjectPtr<UAnimSequenceBase>& Fall = bMovingBackward ? DeathBackwardAnimation : DeathForwardAnimation;
		if (UAnimSequenceBase* FallAnimation = Fall.LoadSynchronous())
		{
			// Plays once and holds the last frame, so the body stays where it fell.
			GetMesh()->PlayAnimation(FallAnimation, /*bLooping*/ false);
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
	const AIronveilPlayerState* IronveilPlayerState = GetPlayerState<AIronveilPlayerState>();

	// The mannequin is picked by player number, so every machine shows the same body for the same player.
	if (!BodyMeshes.IsEmpty())
	{
		const int32 Index = IronveilPlayerState ? FMath::Abs(IronveilPlayerState->GetPlayerId()) % BodyMeshes.Num() : 0;
		USkeletalMesh* BodyMesh = BodyMeshes[Index].LoadSynchronous();
		if (BodyMesh && Body->GetSkeletalMeshAsset() != BodyMesh)
		{
			Body->SetSkeletalMeshAsset(BodyMesh);
			BodyMaterials.Reset();
			// Carried weapons sit on the new body's bones, and its own parts show or hide anew.
			WeaponCarry->Refresh();
		}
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
		for (int32 Index = 0; Index < Body->GetNumMaterials(); ++Index)
		{
			// Only materials with the team colour get their own instance; any others stay shared.
			const UMaterialInterface* Source = Body->GetMaterial(Index);
			FLinearColor CurrentTint;
			if (!Source || !Source->GetVectorParameterValue(FMaterialParameterInfo(TeamTintParameter), CurrentTint))
			{
				continue;
			}
			if (UMaterialInstanceDynamic* Material = Body->CreateDynamicMaterialInstance(Index))
			{
				BodyMaterials.Add(Material);
			}
		}
	}

	const AIronveilGameState* IronveilGameState = GetWorld() ? GetWorld()->GetGameState<AIronveilGameState>() : nullptr;
	const bool bFreeForAll = IronveilGameState && IronveilGameState->GetTeamMode() == EIronveilTeamMode::FreeForAll;
	const FLinearColor TeamColor = GetTeamColor(IronveilPlayerState ? IronveilPlayerState->GetTeamId() : INDEX_NONE, bFreeForAll);
	for (UMaterialInstanceDynamic* Material : BodyMaterials)
	{
		Material->SetVectorParameterValue(TeamTintParameter, TeamColor * TeamPaintBrightness);
	}
}

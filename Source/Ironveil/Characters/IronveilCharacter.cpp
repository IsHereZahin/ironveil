#include "Characters/IronveilCharacter.h"

#include "Camera/CameraComponent.h"
#include "Characters/IronveilCharacterMovementComponent.h"
#include "Combat/ArmorComponent.h"
#include "Combat/DamagePipeline.h"
#include "Combat/HealthComponent.h"
#include "Combat/LagCompensation.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/SphereComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Core/IronveilCollision.h"
#include "Core/IronveilGameplayTags.h"
#include "Core/IronveilLog.h"
#include "Core/IronveilPlaceholderArt.h"
#include "Engine/World.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerController.h"
#include "GameModes/IronveilGameState.h"
#include "Inventory/InventoryComponent.h"
#include "Items/HealingDefinition.h"
#include "Items/ItemPickup.h"
#include "Net/UnrealNetwork.h"
#include "Player/IronveilPlayerState.h"
#include "TimerManager.h"
#include "Weapons/EquipmentComponent.h"
#include "Weapons/IronveilWeapon.h"

namespace
{
	constexpr float DeathFallDuration = 0.4f;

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

	UStaticMeshComponent* CreateVisualPart(AActor* Owner, FName Name, USceneComponent* Parent, UStaticMesh* Mesh, const FVector& Location, const FVector& Scale)
	{
		UStaticMeshComponent* Part = Owner->CreateDefaultSubobject<UStaticMeshComponent>(Name);
		Part->SetupAttachment(Parent);
		Part->SetStaticMesh(Mesh);
		Part->SetRelativeLocation(Location);
		Part->SetRelativeScale3D(Scale);
		// The local player views the world from inside the head; ApplyViewpoint decides per machine who that is.
		Part->SetOwnerNoSee(true);
		IronveilPlaceholderArt::MakeCosmetic(Part);
		return Part;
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
}

AIronveilCharacter::AIronveilCharacter(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer.SetDefaultSubobjectClass<UIronveilCharacterMovementComponent>(ACharacter::CharacterMovementComponentName))
{
	PrimaryActorTick.bCanEverTick = true;

	GetCapsuleComponent()->InitCapsuleSize(34.f, 88.f);
	// Weapon traces resolve against hitboxes, never the movement capsule.
	GetCapsuleComponent()->SetCollisionResponseToChannel(IronveilCollision::Weapon, ECR_Ignore);

	// Unused until real character art exists.
	GetMesh()->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	bUseControllerRotationYaw = true;
	bUseControllerRotationPitch = false;
	bUseControllerRotationRoll = false;
	BaseEyeHeight = 64.f;

	FirstPersonCamera = CreateDefaultSubobject<UCameraComponent>(TEXT("FirstPersonCamera"));
	FirstPersonCamera->SetupAttachment(GetCapsuleComponent());
	FirstPersonCamera->SetRelativeLocation(FVector(0.f, 0.f, BaseEyeHeight));
	FirstPersonCamera->bUsePawnControlRotation = true;
	FirstPersonCamera->SetFieldOfView(HipFieldOfView);

	VisualRoot = CreateDefaultSubobject<USceneComponent>(TEXT("VisualRoot"));
	VisualRoot->SetupAttachment(GetCapsuleComponent());

	BodyMesh = CreateVisualPart(this, TEXT("BodyMesh"), VisualRoot, IronveilPlaceholderArt::Cylinder(), FVector(0.f, 0.f, -18.f), FVector(0.64f, 0.64f, 1.4f));
	HeadMesh = CreateVisualPart(this, TEXT("HeadMesh"), VisualRoot, IronveilPlaceholderArt::Sphere(), FVector(0.f, 0.f, 68.f), FVector(0.34f));
	VisorMesh = CreateVisualPart(this, TEXT("VisorMesh"), VisualRoot, IronveilPlaceholderArt::Cube(), FVector(14.f, 0.f, 71.f), FVector(0.08f, 0.26f, 0.08f));

	BodyHitbox = CreateDefaultSubobject<UCapsuleComponent>(TEXT("BodyHitbox"));
	BodyHitbox->SetupAttachment(GetCapsuleComponent());
	BodyHitbox->InitCapsuleSize(32.f, 70.f);
	BodyHitbox->SetRelativeLocation(FVector(0.f, 0.f, -18.f));
	ConfigureHitbox(BodyHitbox, IronveilTags::HitZone_Body);

	HeadHitbox = CreateDefaultSubobject<USphereComponent>(TEXT("HeadHitbox"));
	HeadHitbox->SetupAttachment(GetCapsuleComponent());
	HeadHitbox->InitSphereRadius(17.f);
	HeadHitbox->SetRelativeLocation(FVector(0.f, 0.f, 68.f));
	ConfigureHitbox(HeadHitbox, IronveilTags::HitZone_Head);

	Health = CreateDefaultSubobject<UHealthComponent>(TEXT("Health"));
	Armor = CreateDefaultSubobject<UArmorComponent>(TEXT("Armor"));
	Equipment = CreateDefaultSubobject<UEquipmentComponent>(TEXT("Equipment"));
	LagCompensation = CreateDefaultSubobject<ULagCompensationComponent>(TEXT("LagCompensation"));
}

void AIronveilCharacter::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME_CONDITION(AIronveilCharacter, bIsAiming, COND_SkipOwner);
	DOREPLIFETIME(AIronveilCharacter, HealEndTime);
	DOREPLIFETIME(AIronveilCharacter, HealDuration);
}

void AIronveilCharacter::BeginPlay()
{
	Super::BeginPlay();

	DefaultCameraHeight = FirstPersonCamera->GetRelativeLocation().Z;
	LagCompensation->SetHitboxes({ BodyHitbox, HeadHitbox });
	Health->OnDeath.AddUObject(this, &ThisClass::HandleDeath);
	Health->OnDeathStateChanged.AddUObject(this, &ThisClass::HandleDeathStateChanged);
	ApplyTeamColor();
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

	ApplyTeamColor();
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
	// follows. Choosing per machine keeps a spectator's third-person view of this body (and of its weapon) intact.
	const bool bFirstPerson = IsViewedInFirstPerson();
	for (UStaticMeshComponent* Part : { BodyMesh.Get(), HeadMesh.Get(), VisorMesh.Get() })
	{
		Part->SetOwnerNoSee(bFirstPerson);
	}
	if (AIronveilWeapon* Weapon = Equipment->GetActiveWeapon())
	{
		Weapon->ApplyViewpoint(bFirstPerson);
	}
}

void AIronveilCharacter::OnRep_PlayerState()
{
	Super::OnRep_PlayerState();
	ApplyTeamColor();
}

void AIronveilCharacter::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	if (IsLocallyControlled())
	{
		const float TargetFieldOfView = bIsAiming ? AimFieldOfView : HipFieldOfView;
		FirstPersonCamera->SetFieldOfView(FMath::FInterpTo(FirstPersonCamera->FieldOfView, TargetFieldOfView, DeltaSeconds, FieldOfViewInterpSpeed));
	}

	if (bPlayingDeath)
	{
		UpdateDeathPresentation();
	}

	// The server learns a remote player's sprint from their saved moves, so it checks here rather than trusting a
	// client to report that sprinting stopped its heal.
	if (HasAuthority() && IsHealing() && IsSprinting())
	{
		InterruptHealing();
	}
}

UIronveilCharacterMovementComponent* AIronveilCharacter::GetIronveilMovement() const
{
	return Cast<UIronveilCharacterMovementComponent>(GetCharacterMovement());
}

bool AIronveilCharacter::IsAlive() const
{
	return Health && Health->IsAlive();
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
	// Sprinting lowers the weapon: it cancels aiming, firing and healing.
	StopAim();
	Equipment->StopFire();
	InterruptHealing();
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

void AIronveilCharacter::StartAim()
{
	if (!IsAlive())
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
		Equipment->EquipSlot(Slot);
	}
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
		PlayDeath();
	}
}

void AIronveilCharacter::PlayDeath()
{
	if (bDeathPlayed)
	{
		return;
	}
	bDeathPlayed = true;

	StopSprint();
	SetAiming(false);
	Equipment->HandleOwnerDeath();

	UCharacterMovementComponent* Movement = GetCharacterMovement();
	Movement->StopMovementImmediately();
	Movement->DisableMovement();

	GetCapsuleComponent()->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);
	BodyHitbox->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	HeadHitbox->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	bPlayingDeath = true;
	DeathStartTime = GetWorld()->GetTimeSeconds();
}

void AIronveilCharacter::UpdateDeathPresentation()
{
	const float Alpha = FMath::Clamp(static_cast<float>((GetWorld()->GetTimeSeconds() - DeathStartTime) / DeathFallDuration), 0.f, 1.f);
	const float Eased = FMath::InterpEaseIn(0.f, 1.f, Alpha, 2.f);

	VisualRoot->SetRelativeLocationAndRotation(FVector(0.f, 0.f, -60.f * Eased), FRotator(80.f * Eased, 0.f, 0.f));
	FirstPersonCamera->SetRelativeLocation(FVector(0.f, 0.f, FMath::Lerp(DefaultCameraHeight, 10.f, Eased)));

	if (Alpha >= 1.f)
	{
		bPlayingDeath = false;
	}
}

void AIronveilCharacter::ApplyTeamColor()
{
	if (GetNetMode() == NM_DedicatedServer)
	{
		return;
	}

	const AIronveilPlayerState* IronveilPlayerState = GetPlayerState<AIronveilPlayerState>();
	const AIronveilGameState* IronveilGameState = GetWorld() ? GetWorld()->GetGameState<AIronveilGameState>() : nullptr;
	const bool bFreeForAll = IronveilGameState && IronveilGameState->GetTeamMode() == EIronveilTeamMode::FreeForAll;
	const FLinearColor TeamColor = GetTeamColor(IronveilPlayerState ? IronveilPlayerState->GetTeamId() : INDEX_NONE, bFreeForAll);

	IronveilPlaceholderArt::Tint(BodyMesh, TeamColor);
	IronveilPlaceholderArt::Tint(HeadMesh, TeamColor * 0.8f);
	IronveilPlaceholderArt::Tint(VisorMesh, FLinearColor(0.02f, 0.02f, 0.02f));
}

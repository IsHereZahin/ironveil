#include "Weapons/IronveilWeapon.h"

#include "Camera/CameraComponent.h"
#include "Characters/IronveilCharacter.h"
#include "Components/StaticMeshComponent.h"
#include "Core/IronveilPlaceholderArt.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Net/UnrealNetwork.h"
#include "Sound/SoundBase.h"
#include "TimerManager.h"
#include "Weapons/EquipmentComponent.h"
#include "Weapons/WeaponDefinition.h"
#include "Weapons/WeaponTracer.h"

namespace
{
	/** Speed above which the moving spread multiplier applies. */
	constexpr float MovingSpreadSpeedThreshold = 50.f;

	/** Placeholder meshes are 50 cm long cubes centred on their component, so the muzzle is half a length ahead. */
	constexpr float PlaceholderMuzzleOffset = 25.f;

	void ConfigureWeaponMesh(UStaticMeshComponent* Mesh)
	{
		Mesh->SetStaticMesh(IronveilPlaceholderArt::Cube());
		Mesh->SetRelativeScale3D(FVector(0.5f, 0.06f, 0.1f));
		IronveilPlaceholderArt::MakeCosmetic(Mesh);
	}
}

AIronveilWeapon::AIronveilWeapon()
{
	PrimaryActorTick.bCanEverTick = true;
	bReplicates = true;
	// Attached to its owner, so its own movement never needs replicating.
	SetReplicatingMovement(false);

	WeaponRoot = CreateDefaultSubobject<USceneComponent>(TEXT("WeaponRoot"));
	SetRootComponent(WeaponRoot);

	FirstPersonMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("FirstPersonMesh"));
	FirstPersonMesh->SetupAttachment(WeaponRoot);
	ConfigureWeaponMesh(FirstPersonMesh);
	FirstPersonMesh->SetOnlyOwnerSee(true);
	FirstPersonMesh->SetCastShadow(false);

	ThirdPersonMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("ThirdPersonMesh"));
	ThirdPersonMesh->SetupAttachment(WeaponRoot);
	ConfigureWeaponMesh(ThirdPersonMesh);
	ThirdPersonMesh->SetOwnerNoSee(true);
	ThirdPersonMesh->SetRelativeLocation(FVector(30.f, 22.f, 18.f));
}

void AIronveilWeapon::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(AIronveilWeapon, DefinitionClass);
	DOREPLIFETIME(AIronveilWeapon, WeaponState);
	DOREPLIFETIME_CONDITION(AIronveilWeapon, MagazineAmmo, COND_OwnerOnly);
}

void AIronveilWeapon::InitializeFromDefinition(TSubclassOf<UWeaponDefinition> InDefinition)
{
	DefinitionClass = InDefinition;
	if (const UWeaponDefinition* Definition = GetDefinition())
	{
		MagazineAmmo = Definition->Firing.MagazineSize;
	}
}

const UWeaponDefinition* AIronveilWeapon::GetDefinition() const
{
	return DefinitionClass ? GetDefault<UWeaponDefinition>(DefinitionClass) : nullptr;
}

void AIronveilWeapon::BeginPlay()
{
	Super::BeginPlay();

	if (ShouldPlayCosmetics())
	{
		const UWeaponDefinition* Definition = GetDefinition();
		const FLinearColor Color = Definition ? Definition->Presentation.PlaceholderColor : FLinearColor::Black;
		IronveilPlaceholderArt::Tint(FirstPersonMesh, Color);
		IronveilPlaceholderArt::Tint(ThirdPersonMesh, Color);
	}
}

void AIronveilWeapon::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	ClearTimers();
	Super::EndPlay(EndPlayReason);
}

void AIronveilWeapon::OnEquipped(AIronveilCharacter* InOwner)
{
	if (!InOwner)
	{
		return;
	}

	OwningCharacter = InOwner;
	AttachToActor(InOwner, FAttachmentTransformRules::SnapToTargetNotIncludingScale);
	if (UCameraComponent* Camera = InOwner->GetFirstPersonCamera())
	{
		FirstPersonMesh->AttachToComponent(Camera, FAttachmentTransformRules::KeepRelativeTransform);
		FirstPersonMesh->SetRelativeLocationAndRotation(FirstPersonHipOffset, FRotator::ZeroRotator);
	}
	SetActorHiddenInGame(false);

	if (HasAuthority())
	{
		WeaponState = EWeaponState::Equipping;
		const UWeaponDefinition* Definition = GetDefinition();
		const float EquipDuration = Definition ? Definition->Firing.EquipDuration : 0.f;
		if (EquipDuration > 0.f)
		{
			GetWorldTimerManager().SetTimer(EquipTimer, this, &ThisClass::FinishEquip, EquipDuration, false);
		}
		else
		{
			FinishEquip();
		}
	}
}

void AIronveilWeapon::OnUnequipped()
{
	ClearTimers();
	bTriggerHeld = false;
	// An interrupted reload never took ammo from the inventory, so nothing needs refunding.
	WeaponState = EWeaponState::Equipping;
	SetActorHiddenInGame(true);
}

void AIronveilWeapon::FinishEquip()
{
	if (WeaponState != EWeaponState::Equipping)
	{
		return;
	}

	WeaponState = EWeaponState::Idle;
	if (bTriggerHeld)
	{
		StartFire();
	}
}

void AIronveilWeapon::StartFire()
{
	bTriggerHeld = true;

	const UWeaponDefinition* Definition = GetDefinition();
	if (!Definition || WeaponState != EWeaponState::Idle || GetWorldTimerManager().IsTimerActive(RefireTimer))
	{
		// Equip/reload completion resumes firing while the trigger is still held.
		return;
	}

	if (MagazineAmmo < Definition->Firing.AmmoPerShot)
	{
		StartReload();
		return;
	}

	BurstShotsRemaining = Definition->Firing.FireMode == EWeaponFireMode::Burst ? Definition->Firing.BurstCount : 1;

	// Respect fire rate even when the trigger is tapped faster than the weapon cycles.
	const double Wait = LastShotTime + Definition->Firing.GetShotInterval() - GetWorld()->GetTimeSeconds();
	if (Wait > 0.0)
	{
		GetWorldTimerManager().SetTimer(RefireTimer, this, &ThisClass::HandleRefireTimer, static_cast<float>(Wait), false);
	}
	else
	{
		HandleRefireTimer();
	}
}

void AIronveilWeapon::StopFire()
{
	// Bursts finish on their own; full-auto stops at the next cycle.
	bTriggerHeld = false;
}

void AIronveilWeapon::HandleRefireTimer()
{
	const UWeaponDefinition* Definition = GetDefinition();
	if (!Definition || WeaponState != EWeaponState::Idle)
	{
		return;
	}

	const FWeaponFiringStats& Firing = Definition->Firing;
	if (Firing.FireMode == EWeaponFireMode::FullAuto && !bTriggerHeld)
	{
		return;
	}
	if (MagazineAmmo < Firing.AmmoPerShot)
	{
		StartReload();
		return;
	}

	FireShot();

	bool bKeepFiring = false;
	switch (Firing.FireMode)
	{
	case EWeaponFireMode::SemiAuto:
		break;
	case EWeaponFireMode::Burst:
		bKeepFiring = --BurstShotsRemaining > 0;
		break;
	case EWeaponFireMode::FullAuto:
		bKeepFiring = bTriggerHeld;
		break;
	}

	if (MagazineAmmo < Firing.AmmoPerShot)
	{
		StartReload();
		return;
	}
	if (bKeepFiring)
	{
		GetWorldTimerManager().SetTimer(RefireTimer, this, &ThisClass::HandleRefireTimer, Firing.GetShotInterval(), false);
	}
}

void AIronveilWeapon::FireShot()
{
	const UWeaponDefinition* Definition = GetDefinition();
	++ShotCounter;

	FWeaponFireContext Context;
	if (!Definition || !BuildFireContext(Context))
	{
		return;
	}

	MagazineAmmo = FMath::Max(MagazineAmmo - Definition->Firing.AmmoPerShot, 0);
	LastShotTime = GetWorld()->GetTimeSeconds();

	ExecuteShot(Context);

	// Bloom is added after the shot so the first round of a burst always uses the base spread.
	CurrentBloom = FMath::Min(CurrentBloom + Definition->Accuracy.BloomPerShot, Definition->Accuracy.MaxBloom);
	ApplyRecoil();
	PlaySound(Definition->Presentation.FireSound);
}

bool AIronveilWeapon::BuildFireContext(FWeaponFireContext& OutContext) const
{
	const AIronveilCharacter* Character = OwningCharacter.Get();
	const AController* Controller = Character ? Character->GetController() : nullptr;
	if (!Controller)
	{
		return false;
	}

	// Camera for players, eyes for bots: both aim from where the shooter actually looks.
	FVector ViewLocation;
	FRotator ViewRotation;
	Controller->GetPlayerViewPoint(ViewLocation, ViewRotation);

	OutContext.ViewOrigin = ViewLocation;
	OutContext.AimDirection = ViewRotation.Vector();
	OutContext.MuzzleLocation = GetMuzzleLocation();
	OutContext.SpreadDegrees = GetCurrentSpread();
	// Knuth multiplicative hash: well-spread seeds from a simple counter both sides can track.
	OutContext.Seed = static_cast<int32>(static_cast<uint32>(ShotCounter) * 2654435761u);
	return true;
}

float AIronveilWeapon::GetCurrentSpread() const
{
	const UWeaponDefinition* Definition = GetDefinition();
	if (!Definition)
	{
		return 0.f;
	}

	const FWeaponAccuracyStats& Accuracy = Definition->Accuracy;
	const AIronveilCharacter* Character = OwningCharacter.Get();
	float Spread = (Character && Character->IsAiming()) ? Accuracy.AimSpread : Accuracy.HipSpread;

	if (Character)
	{
		const UCharacterMovementComponent* Movement = Character->GetCharacterMovement();
		if (Movement && Movement->IsFalling())
		{
			Spread *= Accuracy.AirborneMultiplier;
		}
		else if (Character->GetVelocity().Size2D() > MovingSpreadSpeedThreshold)
		{
			Spread *= Accuracy.MovingMultiplier;
		}
	}
	return Spread + CurrentBloom;
}

void AIronveilWeapon::ApplyRecoil()
{
	const UWeaponDefinition* Definition = GetDefinition();
	AIronveilCharacter* Character = OwningCharacter.Get();
	APlayerController* PlayerController = Character ? Cast<APlayerController>(Character->GetController()) : nullptr;
	if (!Definition || !PlayerController || !PlayerController->IsLocalController())
	{
		// Bots have no view to kick; their spread already models inaccuracy.
		return;
	}

	const FWeaponRecoilStats& Recoil = Definition->Recoil;
	const float Scale = Character->IsAiming() ? Recoil.AimMultiplier : 1.f;

	// Set directly so legacy input scaling can never flip or multiply the kick; the camera manager clamps pitch.
	FRotator ControlRotation = PlayerController->GetControlRotation();
	ControlRotation.Pitch += Recoil.PitchPerShot * Scale;
	ControlRotation.Yaw += FMath::FRandRange(-Recoil.YawRange, Recoil.YawRange) * Scale;
	PlayerController->SetControlRotation(ControlRotation);
}

bool AIronveilWeapon::CanReload() const
{
	const UWeaponDefinition* Definition = GetDefinition();
	return Definition
		&& WeaponState == EWeaponState::Idle
		&& MagazineAmmo < Definition->Firing.MagazineSize
		&& GetReserveAmmo() > 0;
}

void AIronveilWeapon::StartReload()
{
	if (!CanReload())
	{
		return;
	}

	const UWeaponDefinition* Definition = GetDefinition();
	GetWorldTimerManager().ClearTimer(RefireTimer);

	WeaponState = EWeaponState::Reloading;
	ReloadStartTime = GetWorld()->GetTimeSeconds();
	GetWorldTimerManager().SetTimer(ReloadTimer, this, &ThisClass::FinishReload, FMath::Max(Definition->Firing.ReloadDuration, 0.01f), false);
	PlaySound(Definition->Presentation.ReloadSound);
}

void AIronveilWeapon::FinishReload()
{
	const UWeaponDefinition* Definition = GetDefinition();
	if (!Definition || WeaponState != EWeaponState::Reloading)
	{
		return;
	}

	WeaponState = EWeaponState::Idle;

	// Ammo moves out of the inventory only when the reload completes, so interrupted reloads cost nothing.
	if (UEquipmentComponent* Equipment = GetEquipment())
	{
		const int32 Needed = Definition->Firing.MagazineSize - MagazineAmmo;
		MagazineAmmo += Equipment->ConsumeReserveAmmo(Definition->AmmoType, Needed);
	}

	if (bTriggerHeld && Definition->Firing.FireMode == EWeaponFireMode::FullAuto)
	{
		StartFire();
	}
}

float AIronveilWeapon::GetReloadProgress() const
{
	const UWeaponDefinition* Definition = GetDefinition();
	if (!Definition || WeaponState != EWeaponState::Reloading)
	{
		return 0.f;
	}

	const double Elapsed = GetWorld()->GetTimeSeconds() - ReloadStartTime;
	return FMath::Clamp(static_cast<float>(Elapsed / FMath::Max(Definition->Firing.ReloadDuration, 0.01f)), 0.f, 1.f);
}

int32 AIronveilWeapon::GetReserveAmmo() const
{
	const UWeaponDefinition* Definition = GetDefinition();
	const UEquipmentComponent* Equipment = GetEquipment();
	return (Definition && Equipment) ? Equipment->GetReserveAmmo(Definition->AmmoType) : 0;
}

void AIronveilWeapon::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	const UWeaponDefinition* Definition = GetDefinition();
	if (!Definition)
	{
		return;
	}

	// Bloom only recovers once the weapon stops cycling; otherwise sustained fire could never build it up.
	const double SinceLastShot = GetWorld()->GetTimeSeconds() - LastShotTime;
	if (SinceLastShot > Definition->Firing.GetShotInterval() * 1.5f)
	{
		CurrentBloom = FMath::Max(CurrentBloom - Definition->Accuracy.BloomRecoveryPerSecond * DeltaSeconds, 0.f);
	}

	const AIronveilCharacter* Character = OwningCharacter.Get();
	if (Character && Character->IsLocallyControlled())
	{
		const FVector TargetOffset = Character->IsAiming() ? FirstPersonAimOffset : FirstPersonHipOffset;
		const FVector CurrentOffset = FirstPersonMesh->GetRelativeLocation();
		FirstPersonMesh->SetRelativeLocation(FMath::VInterpTo(CurrentOffset, TargetOffset, DeltaSeconds, AimOffsetInterpSpeed));
	}
}

void AIronveilWeapon::PlayShotCosmetics(const FVector& Start, const FVector& End, bool bHitSomething) const
{
	if (!ShouldPlayCosmetics())
	{
		return;
	}

	if (AWeaponTracer* Tracer = GetWorld()->SpawnActor<AWeaponTracer>(AWeaponTracer::StaticClass(), FTransform(Start)))
	{
		Tracer->Initialize(Start, End, bHitSomething);
	}
}

void AIronveilWeapon::PlaySound(const TSoftObjectPtr<USoundBase>& Sound) const
{
	if (!ShouldPlayCosmetics() || Sound.IsNull())
	{
		return;
	}

	// Phase 1 ships without audio assets; async-load these once real sounds are assigned.
	if (USoundBase* LoadedSound = Sound.LoadSynchronous())
	{
		UGameplayStatics::PlaySoundAtLocation(this, LoadedSound, GetActorLocation());
	}
}

bool AIronveilWeapon::ShouldPlayCosmetics() const
{
	return GetNetMode() != NM_DedicatedServer;
}

FVector AIronveilWeapon::GetMuzzleLocation() const
{
	const AIronveilCharacter* Character = OwningCharacter.Get();
	const bool bFirstPerson = Character && Character->IsLocallyControlled() && Cast<APlayerController>(Character->GetController());
	const UStaticMeshComponent* Mesh = bFirstPerson ? FirstPersonMesh.Get() : ThirdPersonMesh.Get();
	return Mesh->GetComponentLocation() + Mesh->GetForwardVector() * PlaceholderMuzzleOffset;
}

UEquipmentComponent* AIronveilWeapon::GetEquipment() const
{
	const AIronveilCharacter* Character = OwningCharacter.Get();
	return Character ? Character->GetEquipment() : nullptr;
}

void AIronveilWeapon::ClearTimers()
{
	if (const UWorld* World = GetWorld())
	{
		FTimerManager& TimerManager = World->GetTimerManager();
		TimerManager.ClearTimer(RefireTimer);
		TimerManager.ClearTimer(ReloadTimer);
		TimerManager.ClearTimer(EquipTimer);
	}
}

#include "Weapons/ThrowComponent.h"

#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Characters/IronveilCharacter.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Core/IronveilLog.h"
#include "Core/IronveilPlaceholderArt.h"
#include "Definitions/IronveilStarterDefinitions.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Controller.h"
#include "Inventory/InventoryComponent.h"
#include "Items/ThrowableDefinition.h"
#include "Net/UnrealNetwork.h"
#include "Weapons/EquipmentComponent.h"
#include "Weapons/IronveilGrenade.h"
#include "Weapons/IronveilWeapon.h"
#include "Weapons/WeaponDefinition.h"
#include "Weapons/WeaponEffects.h"

namespace
{
	const TCHAR* UnarmedThrowMontagePath = TEXT("/Game/Characters/Animations/AM_Unarmed_Throw.AM_Unarmed_Throw");
	const FName ThrowSection = TEXT("Throw");

	/** Where a throw leaves from, beside the throwing shoulder: forward, to the side and up from the eyes. */
	constexpr float LaunchForward = 35.f;
	constexpr float LaunchSide = 18.f;
	constexpr float LaunchUp = 6.f;
	/** The share of the thrower's own speed the grenade keeps. */
	constexpr float InheritedVelocity = 0.5f;
	/** The server's allowance between the client's launch point and the thrower's eyes. */
	constexpr float MaxLaunchError = 150.f;
	/** ...and between its clock and the thrower's: two throws a second apart can reach it a little closer together. */
	constexpr double ThrowCooldownSlack = 0.1;

	/** The middle of the grenade held in the left palm while aiming, relative to the hand bone: along the fingers, off the palm. */
	const FVector HeldGrenadeOffset(9.f, -4.f, 0.f);

	/** Every kind there is to throw, in the game's item order. The touch screen asks for the next one each frame, so they are picked out once. */
	const TArray<TSubclassOf<UThrowableDefinition>>& GetThrowableKinds()
	{
		static const TArray<TSubclassOf<UThrowableDefinition>> Kinds = []()
		{
			TArray<TSubclassOf<UThrowableDefinition>> Found;
			for (const TSubclassOf<UItemDefinition>& Item : IronveilItems::AllItems())
			{
				if (Item->IsChildOf(UThrowableDefinition::StaticClass()))
				{
					Found.Add(TSubclassOf<UThrowableDefinition>(Item.Get()));
				}
			}
			return Found;
		}();
		return Kinds;
	}
}

UThrowComponent::UThrowComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(true);
}

void UThrowComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME_CONDITION(UThrowComponent, bAimingReplicated, COND_SkipOwner);
	DOREPLIFETIME_CONDITION(UThrowComponent, AimedThrowable, COND_SkipOwner);
}

void UThrowComponent::BeginPlay()
{
	Super::BeginPlay();

	AIronveilCharacter* Character = GetCharacter();
	if (!Character || GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	HeldGrenade = NewObject<UStaticMeshComponent>(Character, TEXT("HeldGrenade"));
	IronveilPlaceholderArt::MakeCosmetic(HeldGrenade);
	HeldGrenade->SetupAttachment(Character->GetMesh());
	HeldGrenade->RegisterComponent();
	HeldGrenade->SetHiddenInGame(true);
}

AIronveilCharacter* UThrowComponent::GetCharacter() const
{
	return Cast<AIronveilCharacter>(GetOwner());
}

UInventoryComponent* UThrowComponent::GetInventory() const
{
	const AIronveilCharacter* Character = GetCharacter();
	const AController* Controller = Character ? Character->GetController() : nullptr;
	return Controller ? Controller->FindComponentByClass<UInventoryComponent>() : nullptr;
}

TSubclassOf<UThrowableDefinition> UThrowComponent::GetCarriedThrowable() const
{
	const UInventoryComponent* Inventory = GetInventory();
	if (!Inventory)
	{
		return nullptr;
	}
	if (SelectedThrowable && Inventory->GetItemCount(SelectedThrowable) > 0)
	{
		return SelectedThrowable;
	}
	return Inventory->FindFirstItemOfClass<UThrowableDefinition>();
}

void UThrowComponent::SelectThrowable(TSubclassOf<UThrowableDefinition> Throwable)
{
	if (bAiming || !Throwable)
	{
		return;
	}
	SelectedThrowable = Throwable;
	if (!GetOwner()->HasAuthority())
	{
		ServerSelectThrowable(Throwable);
	}
}

void UThrowComponent::ServerSelectThrowable_Implementation(TSubclassOf<UThrowableDefinition> Throwable)
{
	SelectedThrowable = Throwable;
}

TSubclassOf<UThrowableDefinition> UThrowComponent::GetNextThrowable() const
{
	const UInventoryComponent* Inventory = GetInventory();
	const TArray<TSubclassOf<UThrowableDefinition>>& Kinds = GetThrowableKinds();
	const int32 Current = Kinds.IndexOfByKey(GetCarriedThrowable());
	if (!Inventory || Current == INDEX_NONE)
	{
		return nullptr;
	}
	for (int32 Step = 1; Step < Kinds.Num(); ++Step)
	{
		const TSubclassOf<UThrowableDefinition>& Kind = Kinds[(Current + Step) % Kinds.Num()];
		if (Inventory->GetItemCount(Kind) > 0)
		{
			return Kind;
		}
	}
	return nullptr;
}

void UThrowComponent::SelectNextThrowable()
{
	SelectThrowable(GetNextThrowable());
}

int32 UThrowComponent::GetCarriedCount() const
{
	const UInventoryComponent* Inventory = GetInventory();
	const TSubclassOf<UThrowableDefinition> Throwable = GetCarriedThrowable();
	return (Inventory && Throwable) ? Inventory->GetItemCount(Throwable) : 0;
}

bool UThrowComponent::IsLeftHandThrow() const
{
	// A weapon in the right hand stays there; with the hands free the right hand throws.
	const AIronveilCharacter* Character = GetCharacter();
	const UEquipmentComponent* Equipment = Character ? Character->GetEquipment() : nullptr;
	return Equipment && Equipment->GetActiveWeapon();
}

bool UThrowComponent::GetLaunch(FVector& OutStart, FVector& OutVelocity) const
{
	const AIronveilCharacter* Character = GetCharacter();
	const TSubclassOf<UThrowableDefinition> ThrowableClass = GetCarriedThrowable();
	if (!Character || !ThrowableClass)
	{
		return false;
	}
	const UThrowableDefinition* Throwable = GetDefault<UThrowableDefinition>(ThrowableClass);
	const FRotator View = Character->GetControlRotation();
	const FRotationMatrix Axes(FRotator(0.f, View.Yaw, 0.f));
	const float Side = IsLeftHandThrow() ? -LaunchSide : LaunchSide;
	OutStart = Character->GetPawnViewLocation() + Axes.GetUnitAxis(EAxis::X) * LaunchForward + Axes.GetUnitAxis(EAxis::Y) * Side
		+ FVector(0.f, 0.f, LaunchUp);
	// A player's control pitch runs from 0 to 360: looking down is 350, which unturned would clamp to straight up.
	const float LookPitch = FRotator::NormalizeAxis(View.Pitch);
	const FRotator Launch(FMath::Clamp(LookPitch + Throwable->LaunchPitch, -89.f, 89.f), View.Yaw, 0.f);
	OutVelocity = Launch.Vector() * Throwable->ThrowSpeed + Character->GetVelocity() * InheritedVelocity;
	return true;
}

float UThrowComponent::GetBlastRadius() const
{
	const TSubclassOf<UThrowableDefinition> Throwable = GetCarriedThrowable();
	const UThrowableDefinition* Definition = Throwable ? GetDefault<UThrowableDefinition>(Throwable) : nullptr;
	if (!Definition)
	{
		return 0.f;
	}
	// The ring shows what it covers: a frag's blast, a cloud's or the flames' spread, a flash's burst point.
	switch (Definition->Effect)
	{
	case EThrowableEffect::Smoke:
	case EThrowableEffect::Fire: return Definition->AreaRadius;
	case EThrowableEffect::Flash: return 250.f;
	default: return Definition->Radius;
	}
}

bool UThrowComponent::BurstsOnImpact() const
{
	const TSubclassOf<UThrowableDefinition> Throwable = GetCarriedThrowable();
	return Throwable && GetDefault<UThrowableDefinition>(Throwable)->bBurstsOnImpact;
}

float UThrowComponent::GetFuseSeconds() const
{
	const TSubclassOf<UThrowableDefinition> Throwable = GetCarriedThrowable();
	return Throwable ? GetDefault<UThrowableDefinition>(Throwable)->FuseSeconds : 3.f;
}

bool UThrowComponent::IsThrowPoseActive() const
{
	return bAiming || bAimingReplicated || GetWorld()->GetTimeSeconds() < ThrowPoseUntil;
}

void UThrowComponent::StartAim()
{
	AIronveilCharacter* Character = GetCharacter();
	if (bAiming || !Character || !Character->IsAlive() || !Character->IsLocallyControlled() || !GetCarriedThrowable())
	{
		return;
	}
	// No scope while a grenade is in hand.
	Character->StopAim();
	SetAiming(true);
	ShowAim(true);
	IronveilWeaponEffects::PlaySound(this, IronveilWeaponEffects::GrenadePinSound(), Character->GetActorLocation(), 0.8f);
}

void UThrowComponent::Release()
{
	AIronveilCharacter* Character = GetCharacter();
	if (!bAiming || !Character)
	{
		return;
	}
	const double Now = GetWorld()->GetTimeSeconds();
	if (Now < NextReleaseTime)
	{
		// The server refuses another one so soon: better put away than an arm that throws nothing.
		Cancel();
		return;
	}
	FVector Start;
	FVector Velocity;
	const bool bHasLaunch = GetLaunch(Start, Velocity);
	bAiming = false;
	if (!bHasLaunch || !Character->IsAlive())
	{
		ShowAim(false);
		return;
	}
	NextReleaseTime = Now + ThrowCooldown;
	ShowThrow();
	// The direction without the thrower's own speed, which the server adds from what it knows.
	const FVector Direction = (Velocity - Character->GetVelocity() * InheritedVelocity).GetSafeNormal();
	if (Character->HasAuthority())
	{
		ServerThrow_Implementation(Start, Direction);
	}
	else
	{
		ServerThrow(Start, Direction);
	}
}

void UThrowComponent::Cancel()
{
	if (!bAiming && !bAimingReplicated)
	{
		return;
	}
	const bool bWasAimingHere = bAiming;
	bAiming = false;
	ShowAim(false);
	const AIronveilCharacter* Character = GetCharacter();
	if (bWasAimingHere && Character && Character->IsLocallyControlled())
	{
		SetAiming(false);
	}
}

void UThrowComponent::SetAiming(bool bNewAiming)
{
	bAiming = bNewAiming;
	const AIronveilCharacter* Character = GetCharacter();
	if (Character && Character->HasAuthority())
	{
		ReplicateAiming(bNewAiming);
	}
	else
	{
		ServerSetAiming(bNewAiming);
	}
}

void UThrowComponent::ServerSetAiming_Implementation(bool bNewAiming)
{
	const AIronveilCharacter* Character = GetCharacter();
	ReplicateAiming(bNewAiming && Character && Character->MayUseHands());
}

void UThrowComponent::ReplicateAiming(bool bNewAiming)
{
	bAimingReplicated = bNewAiming;
	if (bNewAiming)
	{
		AimedThrowable = GetCarriedThrowable();
	}
}

void UThrowComponent::ServerThrow_Implementation(FVector_NetQuantize Start, FVector_NetQuantizeNormal Direction)
{
	AIronveilCharacter* Character = GetCharacter();
	UInventoryComponent* Inventory = GetInventory();
	const TSubclassOf<UThrowableDefinition> ThrowableClass = GetCarriedThrowable();
	const double Now = GetWorld()->GetTimeSeconds();
	bAimingReplicated = false;
	if (!Character || !Character->MayUseHands() || !Inventory || !ThrowableClass || Now < NextThrowTime - ThrowCooldownSlack)
	{
		return;
	}
	if (FVector::DistSquared(Start, Character->GetPawnViewLocation()) > FMath::Square(MaxLaunchError) || Direction.IsNearlyZero())
	{
		UE_LOG(LogIronveil, Warning, TEXT("Throw from %s refused: launched %.0f cm from the eyes."), *GetNameSafe(Character),
			FVector::Dist(Start, Character->GetPawnViewLocation()));
		return;
	}
	const UThrowableDefinition* Throwable = GetDefault<UThrowableDefinition>(ThrowableClass);
	if (!Throwable->ProjectileClass || Inventory->RemoveItem(ThrowableClass, 1) != 1)
	{
		return;
	}
	// From when this one was due, so the slack never adds up to a faster throw.
	NextThrowTime = FMath::Max(Now, NextThrowTime) + ThrowCooldown;
	Character->InterruptHealing();

	// Level: it tumbles about its own middle and comes to rest flat (AIronveilGrenade::PlaceBody).
	const FTransform SpawnTransform(FRotator(0.f, Direction.Rotation().Yaw, 0.f), Start);
	AIronveilGrenade* Grenade = GetWorld()->SpawnActorDeferred<AIronveilGrenade>(Throwable->ProjectileClass, SpawnTransform, Character, Character,
		ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (Grenade)
	{
		Grenade->FinishSpawning(SpawnTransform);
		Grenade->Launch(ThrowableClass, Character->GetController(),
			Direction.GetSafeNormal() * Throwable->ThrowSpeed + Character->GetVelocity() * InheritedVelocity);
	}
	UE_LOG(LogIronveil, Verbose, TEXT("Throw: %s threw %s (%d left)."), *GetNameSafe(Character->GetController()), *GetNameSafe(ThrowableClass.Get()),
		Inventory->GetItemCount(ThrowableClass));
	MulticastThrown();
}

void UThrowComponent::MulticastThrown_Implementation()
{
	const AIronveilCharacter* Character = GetCharacter();
	// The thrower already showed it when it let go.
	if (Character && !Character->IsLocallyControlled() && GetNetMode() != NM_DedicatedServer)
	{
		ShowThrow();
	}
}

void UThrowComponent::OnRep_AimingReplicated()
{
	ShowAim(bAimingReplicated);
}

UAnimMontage* UThrowComponent::GetThrowMontage() const
{
	const AIronveilCharacter* Character = GetCharacter();
	const UEquipmentComponent* Equipment = Character ? Character->GetEquipment() : nullptr;
	const AIronveilWeapon* Weapon = Equipment ? Equipment->GetActiveWeapon() : nullptr;
	const UWeaponDefinition* Definition = Weapon ? Weapon->GetDefinition() : nullptr;
	if (Definition && !Definition->Presentation.ThrowMontage.IsNull())
	{
		return Definition->Presentation.ThrowMontage.LoadSynchronous();
	}
	return LoadObject<UAnimMontage>(nullptr, UnarmedThrowMontagePath, nullptr, LOAD_NoWarn);
}

void UThrowComponent::ShowAim(bool bShown)
{
	const AIronveilCharacter* Character = GetCharacter();
	UAnimInstance* Anim = (Character && GetNetMode() != NM_DedicatedServer) ? Character->GetMesh()->GetAnimInstance() : nullptr;
	if (Anim)
	{
		if (bShown)
		{
			// The montage starts at its Cock section, which runs on into the looping Hold.
			PlayingMontage = GetThrowMontage();
			if (PlayingMontage)
			{
				Anim->Montage_Play(PlayingMontage);
			}
		}
		else if (PlayingMontage)
		{
			Anim->Montage_Stop(0.2f, PlayingMontage);
		}
	}
	UpdateHeldGrenade(bShown);
}

void UThrowComponent::ShowThrow()
{
	ThrowPoseUntil = GetWorld()->GetTimeSeconds() + ThrowPoseSeconds;
	const AIronveilCharacter* Character = GetCharacter();
	UAnimInstance* Anim = (Character && GetNetMode() != NM_DedicatedServer) ? Character->GetMesh()->GetAnimInstance() : nullptr;
	if (Anim)
	{
		if (!PlayingMontage || !Anim->Montage_IsPlaying(PlayingMontage))
		{
			PlayingMontage = GetThrowMontage();
			if (PlayingMontage)
			{
				Anim->Montage_Play(PlayingMontage);
			}
		}
		if (PlayingMontage)
		{
			Anim->Montage_JumpToSection(ThrowSection, PlayingMontage);
		}
	}
	UpdateHeldGrenade(false);
}

void UThrowComponent::ApplyViewpoint(bool bHiddenFromOwner)
{
	if (HeldGrenade)
	{
		HeldGrenade->SetOwnerNoSee(bHiddenFromOwner);
	}
}

void UThrowComponent::UpdateHeldGrenade(bool bShown)
{
	const AIronveilCharacter* Character = GetCharacter();
	if (!HeldGrenade || !Character)
	{
		return;
	}
	if (bShown)
	{
		const bool bLeft = IsLeftHandThrow();
		const TSubclassOf<UThrowableDefinition> Carried = GetCarriedThrowable();
		const TSubclassOf<UThrowableDefinition> Throwable = Carried ? Carried : AimedThrowable;
		UStaticMesh* const Model = Throwable ? GetDefault<UThrowableDefinition>(Throwable)->WorldModel.LoadSynchronous() : nullptr;
		HeldGrenade->SetStaticMesh(Model);
		HeldGrenade->AttachToComponent(Character->GetMesh(), FAttachmentTransformRules::SnapToTargetNotIncludingScale, bLeft ? TEXT("hand_l") : TEXT("hand_r"));
		// Its fuze by the thumb. The hands' bones are each other's mirror: up along the left one is toward the little finger.
		HeldGrenade->SetRelativeTransform(AIronveilGrenade::CentreModel(Model, bLeft ? FRotator(0.f, 0.f, 180.f) : FRotator::ZeroRotator, bLeft ? HeldGrenadeOffset : -HeldGrenadeOffset));
	}
	HeldGrenade->SetHiddenInGame(!bShown || Character->IsViewedInFirstPerson());
}

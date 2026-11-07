#include "Items/ItemPickup.h"

#include "Characters/IronveilCharacter.h"
#include "Combat/ArmorComponent.h"
#include "Components/SphereComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Core/IronveilLog.h"
#include "Core/IronveilPlaceholderArt.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Controller.h"
#include "Items/AmmoDefinition.h"
#include "Items/ArmorDefinition.h"
#include "Items/BackpackDefinition.h"
#include "Items/HealingDefinition.h"
#include "Items/ThrowableDefinition.h"
#include "Net/UnrealNetwork.h"
#include "TimerManager.h"
#include "Weapons/EquipmentComponent.h"
#include "Weapons/IronveilWeapon.h"
#include "Weapons/WeaponDefinition.h"

namespace
{
	constexpr float PickupTriggerRadius = 90.f;
	constexpr float PickupHoverHeight = 10.f;
	constexpr float PickupBobHeight = 6.f;
	constexpr float PickupSpinDegreesPerSecond = 90.f;
	/** How long a dropped item stays before it disappears. */
	constexpr float DroppedPickupLifeSpan = 60.f;
	/** How long whoever dropped an item cannot take it back. */
	constexpr double DroppedIgnoreSeconds = 3.0;

	struct FPickupLook
	{
		UStaticMesh* Mesh = nullptr;
		FVector Scale = FVector(0.3f);
		FLinearColor Color = FLinearColor::White;
	};

	/** Placeholder look per kind of item, so a glance tells weapons, armour, healing and ammo apart. */
	FPickupLook GetPickupLook(const UClass* Item)
	{
		FPickupLook Look;
		Look.Mesh = IronveilPlaceholderArt::Cube();
		if (!Item)
		{
			return Look;
		}
		if (Item->IsChildOf(UWeaponDefinition::StaticClass()))
		{
			Look.Scale = FVector(0.6f, 0.15f, 0.15f);
			Look.Color = FLinearColor(0.95f, 0.55f, 0.08f);
		}
		else if (Item->IsChildOf(UArmorDefinition::StaticClass()))
		{
			Look.Mesh = IronveilPlaceholderArt::Cylinder();
			Look.Scale = FVector(0.4f, 0.4f, 0.5f);
			Look.Color = FLinearColor(0.10f, 0.35f, 0.90f);
		}
		else if (Item->IsChildOf(UHealingDefinition::StaticClass()))
		{
			Look.Scale = FVector(0.35f, 0.35f, 0.25f);
			Look.Color = FLinearColor(0.12f, 0.75f, 0.30f);
		}
		else if (Item->IsChildOf(UThrowableDefinition::StaticClass()))
		{
			Look.Mesh = IronveilPlaceholderArt::Sphere();
			Look.Scale = FVector(0.16f, 0.16f, 0.2f);
			Look.Color = FLinearColor(0.2f, 0.26f, 0.1f);
		}
		else if (Item->IsChildOf(UBackpackDefinition::StaticClass()))
		{
			Look.Scale = FVector(0.38f, 0.24f, 0.48f);
			Look.Color = FLinearColor(0.36f, 0.27f, 0.14f);
		}
		else
		{
			Look.Scale = FVector(0.25f, 0.25f, 0.2f);
			Look.Color = FLinearColor(0.55f, 0.50f, 0.25f);
		}
		return Look;
	}

	UInventoryComponent* GetInventoryOf(const AIronveilCharacter& Character)
	{
		const AController* Controller = Character.GetController();
		return Controller ? Controller->FindComponentByClass<UInventoryComponent>() : nullptr;
	}

	bool HasRoomFor(const UInventoryComponent& Inventory, TSubclassOf<UItemDefinition> Item)
	{
		const int32 Limit = Inventory.GetCarryLimit(Item);
		return Limit <= 0 || Inventory.GetItemCount(Item) < Limit;
	}
}

AIronveilItemPickup::AIronveilItemPickup()
{
	PrimaryActorTick.bCanEverTick = true;
	bReplicates = true;
	SetReplicatingMovement(false);

	// Overlaps pawns and blocks nothing, so it never stops shots, sight or the camera.
	Trigger = CreateDefaultSubobject<USphereComponent>(TEXT("Trigger"));
	Trigger->InitSphereRadius(PickupTriggerRadius);
	Trigger->SetCollisionProfileName(TEXT("OverlapAllDynamic"));
	Trigger->SetGenerateOverlapEvents(true);
	Trigger->SetCanEverAffectNavigation(false);
	SetRootComponent(Trigger);

	Pad = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Pad"));
	Pad->SetupAttachment(Trigger);
	Pad->SetStaticMesh(IronveilPlaceholderArt::Cylinder());
	Pad->SetRelativeLocation(FVector(0.f, 0.f, -PickupTriggerRadius * 0.5f));
	Pad->SetRelativeScale3D(FVector(0.9f, 0.9f, 0.02f));
	IronveilPlaceholderArt::MakeCosmetic(Pad);

	Visual = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Visual"));
	Visual->SetupAttachment(Trigger);
	Visual->SetStaticMesh(IronveilPlaceholderArt::Cube());
	Visual->SetRelativeLocation(FVector(0.f, 0.f, PickupHoverHeight));
	IronveilPlaceholderArt::MakeCosmetic(Visual);
}

void AIronveilItemPickup::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(AIronveilItemPickup, Contents);
	DOREPLIFETIME(AIronveilItemPickup, bAvailable);
}

void AIronveilItemPickup::SetContents(const FItemGrant& InContents, float InRespawnSeconds)
{
	Contents = InContents;
	RespawnSeconds = FMath::Max(InRespawnSeconds, 0.f);
}

void AIronveilItemPickup::BeginPlay()
{
	Super::BeginPlay();

	if (HasAuthority())
	{
		Trigger->OnComponentBeginOverlap.AddDynamic(this, &ThisClass::HandleBeginOverlap);
	}

	// Spinning and tinting are for people looking at it.
	const bool bDrawn = GetNetMode() != NM_DedicatedServer;
	SetActorTickEnabled(bDrawn);
	if (bDrawn)
	{
		const FPickupLook Look = GetPickupLook(Contents.Item.Get());
		IronveilPlaceholderArt::Tint(Pad, Look.Color * 0.35f);

		// Weapons show their real model; everything else keeps its placeholder shape.
		const UClass* ItemClass = Contents.Item.Get();
		const UWeaponDefinition* Weapon = (ItemClass && ItemClass->IsChildOf(UWeaponDefinition::StaticClass()))
			? GetDefault<UWeaponDefinition>(ItemClass) : nullptr;
		if (UStaticMesh* Model = Weapon ? Weapon->Presentation.WorldMesh.LoadSynchronous() : nullptr)
		{
			Visual->SetStaticMesh(Model);
			Visual->SetRelativeScale3D(FVector(Weapon->Presentation.WorldMeshScale));
		}
		else
		{
			Visual->SetStaticMesh(Look.Mesh);
			Visual->SetRelativeScale3D(Look.Scale);
			IronveilPlaceholderArt::Tint(Visual, Look.Color);
		}
	}
	ApplyAppearance();
}

void AIronveilItemPickup::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	SpinTime += DeltaSeconds;
	Visual->SetRelativeLocationAndRotation(
		FVector(0.f, 0.f, PickupHoverHeight + FMath::Sin(SpinTime * 2.0) * PickupBobHeight),
		FRotator(0.f, FMath::Fmod(SpinTime * PickupSpinDegreesPerSecond, 360.0), 0.f));
}

void AIronveilItemPickup::HandleBeginOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor, UPrimitiveComponent* OtherComponent,
	int32 OtherBodyIndex, bool bFromSweep, const FHitResult& SweepResult)
{
	TryGiveTo(Cast<AIronveilCharacter>(OtherActor), /*bAllowSwap*/ false);
}

bool AIronveilItemPickup::TryGiveTo(AIronveilCharacter* Character, bool bAllowSwap)
{
	if (!HasAuthority() || !bAvailable || !Character || !Character->IsAlive() || !Contents.Item)
	{
		return false;
	}
	if (Character == IgnoredCharacter.Get() && GetWorld()->GetTimeSeconds() < IgnoreUntil)
	{
		return false;
	}

	TArray<FItemGrant> Replaced;
	if (GiveItem(*Character, Contents.Item, Contents.Count, bAllowSwap, Replaced) <= 0)
	{
		return false;
	}
	// A swapped weapon or a bag taken off is left here, at the character's feet.
	for (const FItemGrant& Old : Replaced)
	{
		SpawnDropped(GetWorld(), Character->GetActorLocation() - FVector(0.f, 0.f, PickupTriggerRadius * 0.5f), Old);
	}
	UE_LOG(LogIronveil, Verbose, TEXT("Pickup: %s took %s."), *GetNameSafe(Character->GetController()), *GetNameSafe(Contents.Item.Get()));
	Consume();
	return true;
}

int32 AIronveilItemPickup::GiveItem(AIronveilCharacter& Character, TSubclassOf<UItemDefinition> ItemClass, int32 Count, bool bAllowSwap, TArray<FItemGrant>& OutReplaced)
{
	if (!ItemClass || Count <= 0 || !Character.IsAlive())
	{
		return 0;
	}
	const UItemDefinition* Item = GetDefault<UItemDefinition>(ItemClass);
	if (const UArmorDefinition* ArmorItem = Cast<UArmorDefinition>(Item))
	{
		// Armour is put on, not carried.
		UArmorComponent* Armor = Character.GetArmor();
		return Armor && Armor->AddArmor(ArmorItem->ArmorAmount * Count) > 0.f ? Count : 0;
	}
	UInventoryComponent* Inventory = GetInventoryOf(Character);
	if (!Inventory)
	{
		return 0;
	}
	if (const UWeaponDefinition* Weapon = Cast<UWeaponDefinition>(Item))
	{
		// The same weapon again is worth a magazine of its ammo.
		if (Inventory->GetItemCount(ItemClass) > 0)
		{
			return Weapon->AmmoType && GiveCarried(*Inventory, Weapon->AmmoType, Weapon->Firing.MagazineSize) > 0 ? 1 : 0;
		}
		const UEquipmentComponent* Equipment = Character.GetEquipment();
		const AIronveilWeapon* InSlot = Equipment ? Equipment->GetWeaponInSlot(Weapon->Slot) : nullptr;
		if (!InSlot)
		{
			return Inventory->AddItem(ItemClass, 1) > 0 ? 1 : 0;
		}
		if (!bAllowSwap)
		{
			return 0;
		}
		// Swapped in one change, so the new weapon takes the old one's place in hand.
		const TSubclassOf<UWeaponDefinition> Old = InSlot->GetDefinitionClass();
		if (!Inventory->SwapItem(Old, ItemClass, 1))
		{
			return 0;
		}
		FItemGrant& Replaced = OutReplaced.AddDefaulted_GetRef();
		Replaced.Item = Old;
		Replaced.Count = 1;
		return 1;
	}
	if (Item->IsA<UBackpackDefinition>())
	{
		// Worn, not carried: a better bag goes on and the old one comes off.
		TSubclassOf<UBackpackDefinition> OldBag;
		if (!Inventory->WearBag(TSubclassOf<UBackpackDefinition>(ItemClass.Get()), OldBag))
		{
			return 0;
		}
		if (OldBag)
		{
			FItemGrant& Replaced = OutReplaced.AddDefaulted_GetRef();
			Replaced.Item = OldBag;
			Replaced.Count = 1;
		}
		return 1;
	}
	return GiveCarried(*Inventory, ItemClass, Count);
}

int32 AIronveilItemPickup::GiveCarried(UInventoryComponent& Inventory, TSubclassOf<UItemDefinition> Item, int32 Count)
{
	const int32 Limit = Inventory.GetCarryLimit(Item);
	const int32 Room = Limit > 0 ? Limit - Inventory.GetItemCount(Item) : Count;
	const int32 Amount = FMath::Min(Count, Room);
	return Amount > 0 ? Inventory.AddItem(Item, Amount) : 0;
}

bool AIronveilItemPickup::NeedsSwapFor(const AIronveilCharacter* Character) const
{
	const UWeaponDefinition* Weapon = Contents.Item ? Cast<UWeaponDefinition>(Contents.Item->GetDefaultObject()) : nullptr;
	const UEquipmentComponent* Equipment = Character ? Character->GetEquipment() : nullptr;
	const AIronveilWeapon* InSlot = (Weapon && Equipment) ? Equipment->GetWeaponInSlot(Weapon->Slot) : nullptr;
	return InSlot && InSlot->GetDefinitionClass().Get() != Contents.Item.Get();
}

bool AIronveilItemPickup::IsUsefulTo(const AIronveilCharacter* Character) const
{
	if (!bAvailable || !Character || !Character->IsAlive() || !Contents.Item)
	{
		return false;
	}
	// The same rules TryGiveTo applies, without changing anything.
	const UItemDefinition* Item = GetDefault<UItemDefinition>(Contents.Item);
	if (Item->IsA<UArmorDefinition>())
	{
		const UArmorComponent* Armor = Character->GetArmor();
		return Armor && Armor->GetArmor() < Armor->GetMaxArmor();
	}
	const UInventoryComponent* Inventory = GetInventoryOf(*Character);
	if (!Inventory)
	{
		return false;
	}
	if (const UBackpackDefinition* BagItem = Cast<UBackpackDefinition>(Item))
	{
		return BagItem->Level > Inventory->GetBagLevel();
	}
	if (const UWeaponDefinition* Weapon = Cast<UWeaponDefinition>(Item))
	{
		if (Inventory->GetItemCount(Contents.Item) > 0)
		{
			return Weapon->AmmoType && HasRoomFor(*Inventory, Weapon->AmmoType);
		}
		const UEquipmentComponent* Equipment = Character->GetEquipment();
		return Equipment && !Equipment->GetWeaponInSlot(Weapon->Slot);
	}
	return HasRoomFor(*Inventory, Contents.Item);
}

AIronveilItemPickup* AIronveilItemPickup::FindNearestAvailable(const UWorld* World, const FVector& Location, float MaxDistance)
{
	AIronveilItemPickup* Nearest = nullptr;
	float NearestDistanceSquared = FMath::Square(MaxDistance);
	for (TActorIterator<AIronveilItemPickup> It(World); It; ++It)
	{
		const float DistanceSquared = FVector::DistSquared(It->GetActorLocation(), Location);
		if (It->IsAvailable() && DistanceSquared <= NearestDistanceSquared)
		{
			Nearest = *It;
			NearestDistanceSquared = DistanceSquared;
		}
	}
	return Nearest;
}

AIronveilItemPickup* AIronveilItemPickup::SpawnDropped(UWorld* World, const FVector& Location, const FItemGrant& InContents,
	const AIronveilCharacter* DroppedBy)
{
	if (!World || !InContents.Item)
	{
		return nullptr;
	}
	const FTransform Transform(Location);
	AIronveilItemPickup* Pickup = World->SpawnActorDeferred<AIronveilItemPickup>(StaticClass(), Transform, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (Pickup)
	{
		Pickup->SetContents(InContents, /*InRespawnSeconds*/ 0.f);
		// Before FinishSpawning, whose overlaps would otherwise hand it straight back.
		Pickup->IgnoredCharacter = DroppedBy;
		Pickup->IgnoreUntil = World->GetTimeSeconds() + DroppedIgnoreSeconds;
		Pickup->FinishSpawning(Transform);
		Pickup->SetLifeSpan(DroppedPickupLifeSpan);
	}
	return Pickup;
}

void AIronveilItemPickup::Consume()
{
	if (RespawnSeconds <= 0.f)
	{
		Destroy();
		return;
	}
	bAvailable = false;
	ApplyAppearance();
	GetWorldTimerManager().SetTimer(RespawnTimer, this, &ThisClass::Respawn, RespawnSeconds, false);
}

void AIronveilItemPickup::Respawn()
{
	bAvailable = true;
	ApplyAppearance();

	// Someone already standing on the spot gets it now; otherwise they would have to step off and back on.
	TArray<AActor*> Overlapping;
	Trigger->GetOverlappingActors(Overlapping, AIronveilCharacter::StaticClass());
	for (AActor* Actor : Overlapping)
	{
		if (TryGiveTo(Cast<AIronveilCharacter>(Actor), /*bAllowSwap*/ false))
		{
			break;
		}
	}
}

void AIronveilItemPickup::ApplyAppearance()
{
	Visual->SetVisibility(bAvailable);
	Pad->SetVisibility(bAvailable);
}

void AIronveilItemPickup::OnRep_Available()
{
	ApplyAppearance();
}

#include "Items/LootBox.h"

#include "Characters/IronveilCharacter.h"
#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Core/IronveilLog.h"
#include "Core/IronveilPlaceholderArt.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerState.h"
#include "Items/ItemPickup.h"
#include "Net/UnrealNetwork.h"

namespace
{
	// A military crate about knee high: 80 x 50 x 45 cm.
	const FVector CrateSize(80.f, 50.f, 40.f);
	constexpr float LidHeight = 5.f;
	/** How far down from the body to look for the ground under it. */
	constexpr float GroundSearch = 300.f;
}

AIronveilLootBox::AIronveilLootBox()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = true;
	bAlwaysRelevant = false;
	SetNetCullDistanceSquared(FMath::Square(15000.f));

	// Players walk round it, weapon traces pass over it; the HUD finds it by distance, not by trace.
	Collision = CreateDefaultSubobject<UBoxComponent>(TEXT("Collision"));
	Collision->InitBoxExtent(CrateSize * 0.5f);
	Collision->SetCollisionProfileName(TEXT("BlockAllDynamic"));
	Collision->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
	Collision->SetCanEverAffectNavigation(false);
	SetRootComponent(Collision);

	Crate = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Crate"));
	Crate->SetupAttachment(Collision);
	Crate->SetStaticMesh(IronveilPlaceholderArt::Cube());
	Crate->SetRelativeScale3D(CrateSize / IronveilPlaceholderArt::BasicShapeSize);
	IronveilPlaceholderArt::MakeCosmetic(Crate);

	Lid = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Lid"));
	Lid->SetupAttachment(Collision);
	Lid->SetStaticMesh(IronveilPlaceholderArt::Cube());
	Lid->SetRelativeLocation(FVector(0.f, 0.f, CrateSize.Z * 0.5f + LidHeight * 0.5f));
	Lid->SetRelativeScale3D(FVector(CrateSize.X + 4.f, CrateSize.Y + 4.f, LidHeight) / IronveilPlaceholderArt::BasicShapeSize);
	IronveilPlaceholderArt::MakeCosmetic(Lid);

	// A painted band round it, so a crate in the grass is easy to pick out.
	Band = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Band"));
	Band->SetupAttachment(Collision);
	Band->SetStaticMesh(IronveilPlaceholderArt::Cube());
	Band->SetRelativeScale3D(FVector(CrateSize.X + 1.f, CrateSize.Y + 1.f, 7.f) / IronveilPlaceholderArt::BasicShapeSize);
	IronveilPlaceholderArt::MakeCosmetic(Band);
}

void AIronveilLootBox::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AIronveilLootBox, Contents);
	DOREPLIFETIME(AIronveilLootBox, FallenName);
}

AIronveilLootBox* AIronveilLootBox::SpawnAt(UWorld* World, const FVector& BodyLocation, float Yaw, const TArray<FItemGrant>& InContents, const APlayerState* Fallen)
{
	if (!World || InContents.Num() == 0)
	{
		return nullptr;
	}
	// On the ground under the body, never in the air or under the floor.
	FVector Ground = BodyLocation;
	FHitResult Hit;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(IronveilLootBoxGround), /*bTraceComplex*/ false);
	if (World->LineTraceSingleByChannel(Hit, BodyLocation + FVector(0.f, 0.f, 50.f), BodyLocation - FVector(0.f, 0.f, GroundSearch), ECC_WorldStatic, Params))
	{
		Ground = Hit.ImpactPoint;
	}
	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AIronveilLootBox* Box = World->SpawnActor<AIronveilLootBox>(AIronveilLootBox::StaticClass(), FTransform(FRotator(0.f, Yaw, 0.f), Ground + FVector(0.f, 0.f, CrateSize.Z * 0.5f)), SpawnParams);
	if (Box)
	{
		Box->Contents = InContents;
		Box->FallenName = Fallen ? Fallen->GetPlayerName() : FString();
		Box->ContentsChanged();
		UE_LOG(LogIronveil, Log, TEXT("Loot box for %s with %d entries."), *Box->FallenName, InContents.Num());
	}
	return Box;
}

AIronveilLootBox* AIronveilLootBox::FindNearest(const UWorld* World, const FVector& Location, float MaxDistance)
{
	AIronveilLootBox* Nearest = nullptr;
	float NearestDistanceSquared = FMath::Square(MaxDistance);
	for (TActorIterator<AIronveilLootBox> It(World); It; ++It)
	{
		const float DistanceSquared = FVector::DistSquared(It->GetActorLocation(), Location);
		if (It->Contents.Num() > 0 && DistanceSquared < NearestDistanceSquared)
		{
			Nearest = *It;
			NearestDistanceSquared = DistanceSquared;
		}
	}
	return Nearest;
}

bool AIronveilLootBox::GiveEntry(AIronveilCharacter& Character, int32 Index)
{
	if (!HasAuthority() || !Contents.IsValidIndex(Index))
	{
		return false;
	}
	FItemGrant& Entry = Contents[Index];
	TArray<FItemGrant> Replaced;
	const int32 Taken = AIronveilItemPickup::GiveItem(Character, Entry.Item, Entry.Count, /*bAllowSwap*/ true, Replaced);
	if (Taken <= 0)
	{
		return false;
	}
	UE_LOG(LogIronveil, Verbose, TEXT("Loot box: %s took %d of %s."), *GetNameSafe(Character.GetController()), Taken, *GetNameSafe(Entry.Item.Get()));
	Entry.Count -= Taken;
	if (Entry.Count <= 0)
	{
		Contents.RemoveAt(Index);
	}
	// What the taker swapped out stays in the box for the next one.
	Contents.Append(Replaced);
	ContentsChanged();
	return true;
}

void AIronveilLootBox::OnRep_Contents()
{
	ContentsChanged();
}

void AIronveilLootBox::ContentsChanged()
{
	if (GetNetMode() != NM_DedicatedServer)
	{
		const bool bEmpty = Contents.Num() == 0;
		IronveilPlaceholderArt::Tint(Crate, bEmpty ? FLinearColor(0.09f, 0.09f, 0.08f) : FLinearColor(0.16f, 0.18f, 0.1f));
		IronveilPlaceholderArt::Tint(Lid, bEmpty ? FLinearColor(0.07f, 0.07f, 0.06f) : FLinearColor(0.13f, 0.15f, 0.08f));
		IronveilPlaceholderArt::Tint(Band, bEmpty ? FLinearColor(0.2f, 0.2f, 0.2f) : FLinearColor(0.85f, 0.55f, 0.12f));
	}
	OnContentsChanged.Broadcast(this);
}

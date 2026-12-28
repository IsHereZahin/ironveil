#include "Items/LootBox.h"

#include "Characters/IronveilCharacter.h"
#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Core/IronveilLog.h"
#include "Core/IronveilPlaceholderArt.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerState.h"
#include "Items/ItemPickup.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Net/UnrealNetwork.h"

namespace
{
	// What a military crate about knee high stops: its tub without the lid's 5 cm.
	const FVector CrateSize(80.f, 50.f, 40.f);
	/** How far down from the body to look for the ground under it. */
	constexpr float GroundSearch = 300.f;
	/** Who is shot out of the sky: how far down the ground may be, and how high over it their crate is then set down from. */
	constexpr float FallSearch = 200000.f;
	constexpr float SetDownFrom = 90.f;
	/** The crate stands this far to one side of the body, so the two do not lie in one another. */
	constexpr float BesideBody = 85.f;
	/** Ground there may lie at most this much higher or lower than the slope the body fell on has it there. */
	constexpr float BesideStep = 35.f;
	/** Searches start this far over the body's middle: a knocked-down player's lies close to the ground. */
	constexpr float SearchRise = 50.f;
	/** Ground at most this steep (the normal's height, about 45 degrees, as steep as anybody walks): the crate sits flat on it, else upright. */
	constexpr float MinRestingNormalZ = 0.7f;

	/** Where the body is, or, high in the air (under a canopy), just over the ground below it: the crate would hang on it up there. */
	FVector FindWhereItLands(const UWorld& World, const FVector& BodyLocation)
	{
		FHitResult Hit;
		const bool bHigh = World.LineTraceSingleByObjectType(Hit, BodyLocation, BodyLocation - FVector(0.f, 0.f, FallSearch), FCollisionObjectQueryParams(ECC_WorldStatic),
			FCollisionQueryParams(SCENE_QUERY_STAT(IronveilLootBoxFall), /*bTraceComplex*/ false)) && Hit.Distance > GroundSearch;
		return bHigh ? Hit.ImpactPoint + FVector(0.f, 0.f, SetDownFrom) : BodyLocation;
	}

	/** To the body's right or left, wherever a crate has room on the ground the body fell on; else under the body. */
	FVector FindRoomBeside(const UWorld& World, const FVector& BodyLocation, float Yaw)
	{
		const FCollisionQueryParams Params(SCENE_QUERY_STAT(IronveilLootBoxRoom), /*bTraceComplex*/ false);
		const FCollisionObjectQueryParams Solid(ECC_WorldStatic);
		const auto FindGround = [&World, &Params, &Solid](const FVector& Spot)
		{
			FHitResult Hit;
			return World.LineTraceSingleByObjectType(Hit, Spot, Spot - FVector(0.f, 0.f, GroundSearch + SearchRise), Solid, Params) ? TOptional<FHitResult>(Hit) : TOptional<FHitResult>();
		};
		const FVector Over = BodyLocation + FVector(0.f, 0.f, SearchRise);
		const TOptional<FHitResult> UnderBody = FindGround(Over);
		if (!UnderBody.IsSet())
		{
			return BodyLocation;
		}
		const FVector Up = UnderBody->ImpactNormal.Z < MinRestingNormalZ ? FVector::UpVector : FVector(UnderBody->ImpactNormal);
		const FVector Right = FRotationMatrix(FRotator(0.f, Yaw, 0.f)).GetScaledAxis(EAxis::Y);
		const FCollisionShape Room = FCollisionShape::MakeSphere(CrateSize.X * 0.5f);
		for (const float Side : { 1.f, -1.f })
		{
			// Along the slope: across a hill the ground beside the body is a good half metre higher or lower.
			FVector Shift = Right * (Side * BesideBody);
			Shift.Z = -(Shift | Up) / Up.Z;
			const TOptional<FHitResult> UnderCrate = FindGround(Over + Shift);
			if (UnderCrate.IsSet() && FMath::Abs(UnderCrate->ImpactPoint.Z - UnderBody->ImpactPoint.Z - Shift.Z) < BesideStep
				&& !World.SweepTestByObjectType(Over, Over + Shift, FQuat::Identity, Solid, Room, Params))
			{
				return BodyLocation + Shift;
			}
		}
		return BodyLocation;
	}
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
	// The model stands on its own floor.
	Crate->SetRelativeLocation(FVector(0.f, 0.f, -CrateSize.Z * 0.5f));
	IronveilPlaceholderArt::MakeCosmetic(Crate);
	CrateModel = FSoftObjectPath(TEXT("/Game/Items/Models/SM_Item_SupplyBox.SM_Item_SupplyBox"));
}

void AIronveilLootBox::BeginPlay()
{
	Super::BeginPlay();
	if (GetNetMode() != NM_DedicatedServer)
	{
		Crate->SetStaticMesh(CrateModel.LoadSynchronous());
		// A client has the contents by now; where the crate is made they come right after, and SpawnAt shows them.
		if (!HasAuthority())
		{
			UpdateLook();
		}
	}
}

void AIronveilLootBox::UpdateLook()
{
	// An empty one goes dull, its amber band too, so nobody walks over to it. Only then does it need a material of its own.
	if (Contents.Num() == 0 && Crate->GetStaticMesh())
	{
		if (UMaterialInstanceDynamic* const Look = Crate->CreateDynamicMaterialInstance(0))
		{
			Look->SetScalarParameterValue(TEXT("Shade"), 0.1f);
		}
	}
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
	// On the ground beside the body, never in the air or under the floor. Only the world's own ground counts: the
	// body lying there (or an item, or another player) would leave the crate resting on top of it, in the air.
	const FVector Place = FindRoomBeside(*World, FindWhereItLands(*World, BodyLocation), Yaw);
	FVector Ground = Place;
	FRotator Rotation(0.f, Yaw, 0.f);
	FHitResult Hit;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(IronveilLootBoxGround), /*bTraceComplex*/ false);
	if (World->LineTraceSingleByObjectType(Hit, Place + FVector(0.f, 0.f, SearchRise), Place - FVector(0.f, 0.f, GroundSearch),
		FCollisionObjectQueryParams(ECC_WorldStatic), Params))
	{
		Ground = Hit.ImpactPoint;
		// Flat on a gentle slope, as a crate dropped there would lie; upright on a steep one rather than tipped over.
		if (Hit.ImpactNormal.Z >= MinRestingNormalZ)
		{
			Rotation = FRotationMatrix::MakeFromZX(Hit.ImpactNormal, Rotation.Vector()).Rotator();
		}
	}
	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	const FVector Centre = Ground + Rotation.RotateVector(FVector(0.f, 0.f, CrateSize.Z * 0.5f));
	AIronveilLootBox* Box = World->SpawnActor<AIronveilLootBox>(AIronveilLootBox::StaticClass(), FTransform(Rotation, Centre), SpawnParams);
	if (Box)
	{
		Box->Contents = InContents;
		Box->FallenName = Fallen ? Fallen->GetPlayerName() : FString();
		Box->ContentsChanged();
		UE_LOG(LogIronveil, Log, TEXT("Loot box for %s with %d entries at %s, the body at %s."), *Box->FallenName, InContents.Num(), *Ground.ToCompactString(), *BodyLocation.ToCompactString());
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
	const int32 Taken = AIronveilItemPickup::GiveItem(Character, Entry, /*bAllowSwap*/ true, Replaced);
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
	UpdateLook();
	OnContentsChanged.Broadcast(this);
}

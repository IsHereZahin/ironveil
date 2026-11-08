#include "World/TestRangeBlockout.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "Core/IronveilPlaceholderArt.h"
#include "Definitions/IronveilStarterDefinitions.h"
#include "Engine/CollisionProfile.h"
#include "Engine/World.h"
#include "GameFramework/PlayerStart.h"
#include "Items/ItemPickup.h"
#include "World/TrainingTarget.h"

namespace
{
	/** PlayerStart capsules are centred about this far above the floor. */
	constexpr float SpawnHeight = 100.f;

	const FName PlayerSpawnTag(TEXT("Player"));
	const FName BotSpawnTag(TEXT("Bot"));
	const FName TeamASpawnTag(TEXT("TeamA"));
	const FName TeamBSpawnTag(TEXT("TeamB"));
	const FName FreeForAllSpawnTag(TEXT("FFA"));
}

ATestRangeBlockout::ATestRangeBlockout()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = false;

	Geometry = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("Geometry"));
	SetRootComponent(Geometry);
	Geometry->SetStaticMesh(IronveilPlaceholderArt::Cube());
	Geometry->SetMaterial(0, IronveilPlaceholderArt::GridMaterial());
	// Spawned at runtime with no baked lighting, so it must be movable to light correctly.
	Geometry->SetMobility(EComponentMobility::Movable);
	Geometry->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);

	TrainingTargetClass = ATrainingTarget::StaticClass();
	BuildDefaultLayout();
}

void ATestRangeBlockout::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);

	Geometry->ClearInstances();
	for (const FBlockoutBox& Box : Boxes)
	{
		Geometry->AddInstance(FTransform(Box.Rotation, Box.Center, Box.Size / IronveilPlaceholderArt::BasicShapeSize));
	}
}

void ATestRangeBlockout::BeginPlay()
{
	Super::BeginPlay();

	// Every machine builds the geometry locally, but markers and targets are server-owned gameplay objects.
	if (GetNetMode() != NM_Client)
	{
		SpawnGameplayMarkers();
	}
}

void ATestRangeBlockout::SpawnGameplayMarkers()
{
	UWorld* World = GetWorld();
	const FTransform& ActorTransform = GetActorTransform();

	FActorSpawnParameters SpawnParameters;
	SpawnParameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	SpawnParameters.ObjectFlags |= RF_Transient;

	auto SpawnStarts = [&](const TArray<FTransform>& Spawns, FName Tag)
	{
		for (const FTransform& Spawn : Spawns)
		{
			if (APlayerStart* Start = World->SpawnActor<APlayerStart>(APlayerStart::StaticClass(), Spawn * ActorTransform, SpawnParameters))
			{
				Start->PlayerStartTag = Tag;
			}
		}
	};
	SpawnStarts(PlayerSpawns, PlayerSpawnTag);
	SpawnStarts(BotSpawns, BotSpawnTag);
	SpawnStarts(TeamASpawns, TeamASpawnTag);
	SpawnStarts(TeamBSpawns, TeamBSpawnTag);
	SpawnStarts(FreeForAllSpawns, FreeForAllSpawnTag);

	if (TrainingTargetClass)
	{
		for (const FTransform& Spawn : TrainingTargetSpawns)
		{
			World->SpawnActor<ATrainingTarget>(TrainingTargetClass, Spawn * ActorTransform, SpawnParameters);
		}
	}

	for (const FBlockoutPickup& Placement : Pickups)
	{
		const FTransform PickupTransform(ActorTransform.TransformPosition(Placement.Location));
		if (AIronveilItemPickup* Pickup = World->SpawnActorDeferred<AIronveilItemPickup>(AIronveilItemPickup::StaticClass(), PickupTransform,
			nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn))
		{
			FItemGrant Contents;
			Contents.Item = Placement.Item;
			Contents.Count = Placement.Count;
			Pickup->SetContents(Contents, /*InRespawnSeconds*/ 25.f);
			Pickup->FinishSpawning(PickupTransform);
		}
	}
}

void ATestRangeBlockout::AddBox(const FVector& Center, const FVector& Size, const FRotator& Rotation)
{
	FBlockoutBox& Box = Boxes.AddDefaulted_GetRef();
	Box.Center = Center;
	Box.Size = Size;
	Box.Rotation = Rotation;
}

void ATestRangeBlockout::BuildDefaultLayout()
{
	// +X points from the player spawn (south) toward the enemy compound (north). Floor top is at Z = -5 so the
	// range sits just under any floor the host map already has at Z = 0.

	// Ground and perimeter.
	AddBox(FVector(0.f, 0.f, -55.f), FVector(9000.f, 7000.f, 100.f));
	AddBox(FVector(4550.f, 0.f, 295.f), FVector(100.f, 7000.f, 600.f));
	AddBox(FVector(-4550.f, 0.f, 295.f), FVector(100.f, 7000.f, 600.f));
	AddBox(FVector(0.f, 3550.f, 295.f), FVector(9200.f, 100.f, 600.f));
	AddBox(FVector(0.f, -3550.f, 295.f), FVector(9200.f, 100.f, 600.f));

	// Spawn area cover.
	AddBox(FVector(-3300.f, -600.f, 45.f), FVector(100.f, 400.f, 100.f));
	AddBox(FVector(-3300.f, 600.f, 45.f), FVector(100.f, 400.f, 100.f));

	// Training lane backstop (targets stand in front of it).
	AddBox(FVector(-2150.f, -2000.f, 145.f), FVector(50.f, 1400.f, 300.f));

	// Central cover field.
	AddBox(FVector(-1500.f, 300.f, 70.f), FVector(150.f));
	AddBox(FVector(-1200.f, -500.f, 70.f), FVector(150.f));
	AddBox(FVector(-900.f, 900.f, 45.f), FVector(200.f, 100.f, 100.f));
	AddBox(FVector(-600.f, 0.f, 95.f), FVector(100.f, 300.f, 200.f));
	AddBox(FVector(-300.f, -1100.f, 70.f), FVector(150.f));
	AddBox(FVector(0.f, 600.f, 120.f), FVector(400.f, 50.f, 250.f));
	AddBox(FVector(200.f, -300.f, 70.f), FVector(150.f));
	AddBox(FVector(900.f, -700.f, 70.f), FVector(150.f));
	AddBox(FVector(1100.f, 1300.f, 120.f), FVector(50.f, 400.f, 250.f));
	AddBox(FVector(1300.f, -1800.f, 70.f), FVector(300.f, 100.f, 150.f));

	// Raised platform (top at Z = 320) on pillars, reached by a 25 degree ramp from the south.
	AddBox(FVector(-200.f, 2200.f, 295.f), FVector(800.f, 800.f, 50.f));
	AddBox(FVector(-500.f, 1900.f, 130.f), FVector(100.f, 100.f, 270.f));
	AddBox(FVector(100.f, 1900.f, 130.f), FVector(100.f, 100.f, 270.f));
	AddBox(FVector(-500.f, 2500.f, 130.f), FVector(100.f, 100.f, 270.f));
	AddBox(FVector(100.f, 2500.f, 130.f), FVector(100.f, 100.f, 270.f));
	AddBox(FVector(-943.f, 2200.f, 145.f), FVector(757.f, 300.f, 30.f), FRotator(25.f, 0.f, 0.f));
	AddBox(FVector(150.f, 2200.f, 370.f), FVector(50.f, 600.f, 100.f));

	// Two-storey building (footprint X -800..400, Y -2600..-1600). Doorways on the south and north walls.
	AddBox(FVector(-800.f, -2425.f, 220.f), FVector(40.f, 350.f, 450.f));
	AddBox(FVector(-800.f, -1775.f, 220.f), FVector(40.f, 350.f, 450.f));
	AddBox(FVector(-800.f, -2100.f, 350.f), FVector(40.f, 300.f, 190.f));
	AddBox(FVector(400.f, -2425.f, 220.f), FVector(40.f, 350.f, 450.f));
	AddBox(FVector(400.f, -1775.f, 220.f), FVector(40.f, 350.f, 450.f));
	AddBox(FVector(400.f, -2100.f, 350.f), FVector(40.f, 300.f, 190.f));
	AddBox(FVector(-200.f, -1600.f, 220.f), FVector(1240.f, 40.f, 450.f));
	AddBox(FVector(-200.f, -2600.f, 220.f), FVector(1240.f, 40.f, 450.f));
	// Upper floor over the north half (top at Z = 315); the walls above it act as a shoulder-high parapet.
	AddBox(FVector(100.f, -2100.f, 300.f), FVector(600.f, 960.f, 30.f));
	AddBox(FVector(300.f, -1900.f, 360.f), FVector(100.f, 100.f, 90.f));
	// Stairs along the west wall: ten 31.5 cm steps rising toward the upper floor.
	for (int32 Step = 0; Step < 10; ++Step)
	{
		const float StepTop = 31.5f * (Step + 1);
		AddBox(FVector(-675.f + 50.f * Step, -2450.f, (StepTop - 5.f) * 0.5f), FVector(50.f, 200.f, StepTop + 5.f));
	}

	// Enemy compound: low walls with a central gap, interior cover and a tower reached by a 30 degree ramp.
	AddBox(FVector(1800.f, -800.f, 70.f), FVector(50.f, 800.f, 150.f));
	AddBox(FVector(1800.f, 800.f, 70.f), FVector(50.f, 800.f, 150.f));
	AddBox(FVector(2400.f, -1200.f, 70.f), FVector(150.f));
	AddBox(FVector(2500.f, 1100.f, 70.f), FVector(150.f));
	AddBox(FVector(2900.f, 0.f, 95.f), FVector(150.f, 400.f, 200.f));
	AddBox(FVector(3300.f, -1800.f, 400.f), FVector(500.f, 500.f, 40.f));
	AddBox(FVector(3100.f, -2000.f, 185.f), FVector(80.f, 80.f, 380.f));
	AddBox(FVector(3500.f, -2000.f, 185.f), FVector(80.f, 80.f, 380.f));
	AddBox(FVector(3100.f, -1600.f, 185.f), FVector(80.f, 80.f, 380.f));
	AddBox(FVector(3500.f, -1600.f, 185.f), FVector(80.f, 80.f, 380.f));
	AddBox(FVector(2687.f, -1800.f, 197.f), FVector(840.f, 250.f, 30.f), FRotator(30.f, 0.f, 0.f));

	const FRotator FaceNorth(0.f, 0.f, 0.f);
	const FRotator FaceSouth(0.f, 180.f, 0.f);

	PlayerSpawns.Add(FTransform(FaceNorth, FVector(-3800.f, -200.f, SpawnHeight)));
	PlayerSpawns.Add(FTransform(FaceNorth, FVector(-3800.f, 200.f, SpawnHeight)));

	BotSpawns.Add(FTransform(FaceSouth, FVector(2300.f, -300.f, SpawnHeight)));
	BotSpawns.Add(FTransform(FaceSouth, FVector(2300.f, 300.f, SpawnHeight)));
	BotSpawns.Add(FTransform(FaceSouth, FVector(2700.f, -800.f, SpawnHeight)));
	BotSpawns.Add(FTransform(FaceSouth, FVector(2700.f, 900.f, SpawnHeight)));
	BotSpawns.Add(FTransform(FaceSouth, FVector(3200.f, 400.f, SpawnHeight)));
	BotSpawns.Add(FTransform(FaceSouth, FVector(3300.f, -1800.f, 420.f + SpawnHeight)));

	// Teams: eight per side, two rows across each home end, clear of the spawn cover.
	for (const float Y : { -750.f, -250.f, 250.f, 750.f })
	{
		for (const float X : { -3900.f, -3600.f })
		{
			TeamASpawns.Add(FTransform(FaceNorth, FVector(X, Y, SpawnHeight)));
		}
		for (const float X : { 3900.f, 4200.f })
		{
			TeamBSpawns.Add(FTransform(FaceSouth, FVector(X, Y, SpawnHeight)));
		}
	}

	// Free-for-all: the corners, the edges and open ground between the cover, each spot facing the middle. The range is
	// open, so many participants see each other at once and the opening is a crossfire whichever way they face.
	const FVector2D FreeForAllPoints[] = {
		FVector2D(-3900.f, -2900.f), FVector2D(-3900.f, 2900.f), FVector2D(4100.f, -2900.f), FVector2D(4100.f, 2900.f),
		FVector2D(-3700.f, 0.f), FVector2D(4000.f, 0.f), FVector2D(0.f, -3000.f), FVector2D(0.f, 3000.f),
		FVector2D(-2000.f, 1500.f), FVector2D(-1100.f, -2900.f), FVector2D(1200.f, 2900.f), FVector2D(2500.f, -2900.f),
		FVector2D(2200.f, 0.f), FVector2D(600.f, 1500.f), FVector2D(-1600.f, -900.f), FVector2D(1500.f, 0.f)
	};
	for (const FVector2D& Point : FreeForAllPoints)
	{
		const FRotator FaceMiddle(0.f, FMath::RadiansToDegrees(FMath::Atan2(-Point.Y, -Point.X)), 0.f);
		FreeForAllSpawns.Add(FTransform(FaceMiddle, FVector(Point.X, Point.Y, SpawnHeight)));
	}

	// Pickups float about 45 cm above the floor (top at Z = -5).
	auto AddPickup = [this](const FVector& Location, TSubclassOf<UItemDefinition> Item, int32 Count)
	{
		FBlockoutPickup& Placement = Pickups.AddDefaulted_GetRef();
		Placement.Location = Location;
		Placement.Item = Item;
		Placement.Count = Count;
	};
	// A supply line straight ahead of each co-op human spawn: an SMG, then armour, then a medkit, then grenades.
	for (const float Y : { -200.f, 200.f })
	{
		AddPickup(FVector(-2750.f, Y, 40.f), UThrowableDef_FragGrenade::StaticClass(), 2);
		AddPickup(FVector(-2500.f, Y, 40.f), UBackpackDef_Level2::StaticClass(), 1);
		AddPickup(FVector(-3500.f, Y, 40.f), UWeaponDef_SMG::StaticClass(), 1);
		AddPickup(FVector(-3250.f, Y, 40.f), UArmorDef_VestLevel1::StaticClass(), 1);
		AddPickup(FVector(-3000.f, Y, 40.f), UHealingDef_Medkit::StaticClass(), 1);
	}
	// Spread over the range for Teams and free-for-all, on open ground (and one armour on the tower top).
	AddPickup(FVector(1500.f, 1500.f, 40.f), UWeaponDef_SMG::StaticClass(), 1);
	AddPickup(FVector(2000.f, -2400.f, 40.f), UWeaponDef_SMG::StaticClass(), 1);
	AddPickup(FVector(-500.f, -1900.f, 40.f), UArmorDef_HelmetLevel1::StaticClass(), 1);
	// In a corner of the tower top, clear of the bot spawn in its middle.
	AddPickup(FVector(3450.f, -1650.f, 465.f), UArmorDef_VestLevel2::StaticClass(), 1);
	AddPickup(FVector(2600.f, 300.f, 40.f), UHealingDef_Medkit::StaticClass(), 1);
	AddPickup(FVector(-2000.f, 2200.f, 40.f), UHealingDef_Medkit::StaticClass(), 1);
	AddPickup(FVector(-1000.f, 1500.f, 40.f), UAmmoDef_Rifle::StaticClass(), 60);
	AddPickup(FVector(3000.f, 1500.f, 40.f), UAmmoDef_Rifle::StaticClass(), 60);
	AddPickup(FVector(1000.f, -1300.f, 40.f), UAmmoDef_Pistol::StaticClass(), 36);
	AddPickup(FVector(-2600.f, -800.f, 40.f), UAmmoDef_Pistol::StaticClass(), 36);

	TrainingTargetSpawns.Add(FTransform(FaceNorth, FVector(-2350.f, -2500.f, -5.f)));
	TrainingTargetSpawns.Add(FTransform(FaceNorth, FVector(-2350.f, -2000.f, -5.f)));
	TrainingTargetSpawns.Add(FTransform(FaceNorth, FVector(-2350.f, -1500.f, -5.f)));
}

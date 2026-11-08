#include "IronveilArenaCommandlet.h"

#include "AI/NavigationSystemBase.h"
#include "ActorFactories/ActorFactory.h"
#include "AssetCompilingManager.h"
#include "Builders/CubeBuilder.h"
#include "Definitions/IronveilStarterDefinitions.h"
#include "EditorWorldUtils.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerStart.h"
#include "IronveilEditorAssets.h"
#include "Items/ItemPickup.h"
#include "Misc/PackageName.h"
#include "NavMesh/NavMeshBoundsVolume.h"
#include "NavigationPath.h"
#include "NavigationSystem.h"
#include "World/BlockoutGeometry.h"

namespace
{
	const FString ArenaPackage = TEXT("/Game/Maps/L_Arena");
	const TCHAR* TemplateMapPath = TEXT("/Engine/Maps/Templates/Template_Default.Template_Default");

	// Floor top at Z = 0. The playable field is 160 m square inside the perimeter wall.
	constexpr float FieldHalfSize = 8000.f;
	constexpr float PerimeterWallHeight = 600.f;
	constexpr float PerimeterWallThickness = 200.f;

	/** PlayerStart capsules are centred about this far above the floor. */
	constexpr float SpawnHeight = 100.f;
	/** Pickups float this far above what they rest on. */
	constexpr float PickupHeight = 45.f;
	constexpr float PickupRespawnSeconds = 25.f;

	constexpr float RampDegrees = 25.f;
	constexpr float RampThickness = 30.f;

	constexpr float CourtyardHalfSize = 1400.f;
	constexpr float CourtyardWallHeight = 350.f;
	constexpr float CourtyardWallThickness = 60.f;
	constexpr float CourtyardGateWidth = 600.f;
	constexpr float TowerHalfSize = 350.f;
	constexpr float TowerHeight = 300.f;

	constexpr float CompoundOffset = 4300.f;
	constexpr float CompoundHalfX = 800.f;
	constexpr float CompoundHalfY = 600.f;
	constexpr float CompoundWallHeight = 400.f;
	constexpr float CompoundWallThickness = 40.f;
	constexpr float CompoundRoofThickness = 40.f;
	constexpr float CompoundRoofTop = CompoundWallHeight + CompoundRoofThickness;
	constexpr float DoorWidth = 300.f;

	constexpr float TeamBaseX = 6300.f;
	constexpr float TeamSpawnX = 7000.f;
	constexpr float FreeForAllSpawnRadius = 7000.f;
	constexpr int32 FreeForAllSpawnCount = 16;

	const FName PlayerSpawnTag(TEXT("Player"));
	const FName BotSpawnTag(TEXT("Bot"));
	const FName TeamASpawnTag(TEXT("TeamA"));
	const FName TeamBSpawnTag(TEXT("TeamB"));
	const FName FreeForAllSpawnTag(TEXT("FFA"));

	struct FArenaSpawn
	{
		FVector Location;
		float Yaw;
		FName Tag;
	};

	struct FArenaPickup
	{
		FVector Location;
		TSubclassOf<UItemDefinition> Item;
		int32 Count;
	};

	/** Everything the map places, in world space. */
	struct FArenaLayout
	{
		TArray<FBlockoutStyledBox> Boxes;
		TArray<FArenaSpawn> Spawns;
		TArray<FArenaPickup> Pickups;

		void AddBox(EBlockoutStyle Style, const FVector& Center, const FVector& Size, const FRotator& Rotation = FRotator::ZeroRotator)
		{
			FBlockoutStyledBox& Entry = Boxes.AddDefaulted_GetRef();
			Entry.Style = Style;
			Entry.Box.Center = Center;
			Entry.Box.Size = Size;
			Entry.Box.Rotation = Rotation;
		}

		/** A box standing on the floor. */
		void AddBlock(EBlockoutStyle Style, const FVector2D& Center, const FVector& Size, float Yaw = 0.f)
		{
			AddBox(Style, FVector(Center.X, Center.Y, Size.Z * 0.5f), Size, FRotator(0.f, Yaw, 0.f));
		}

		/** A wall along X from CenterX - HalfLength to CenterX + HalfLength, with an optional gap in its middle. */
		void AddWallAlongX(EBlockoutStyle Style, float CenterX, float Y, float HalfLength, float Thickness, float Height, float GapWidth = 0.f)
		{
			if (GapWidth <= 0.f)
			{
				AddBlock(Style, FVector2D(CenterX, Y), FVector(HalfLength * 2.f, Thickness, Height));
				return;
			}
			const float SegmentLength = HalfLength - GapWidth * 0.5f;
			for (const float Side : { -1.f, 1.f })
			{
				AddBlock(Style, FVector2D(CenterX + Side * (GapWidth * 0.5f + SegmentLength * 0.5f), Y), FVector(SegmentLength, Thickness, Height));
			}
		}

		void AddWallAlongY(EBlockoutStyle Style, float X, float CenterY, float HalfLength, float Thickness, float Height, float GapWidth = 0.f)
		{
			if (GapWidth <= 0.f)
			{
				AddBlock(Style, FVector2D(X, CenterY), FVector(Thickness, HalfLength * 2.f, Height));
				return;
			}
			const float SegmentLength = HalfLength - GapWidth * 0.5f;
			for (const float Side : { -1.f, 1.f })
			{
				AddBlock(Style, FVector2D(X, CenterY + Side * (GapWidth * 0.5f + SegmentLength * 0.5f)), FVector(Thickness, SegmentLength, Height));
			}
		}

		/**
		 * A walkable slab from the floor up to Height, rising toward RiseYaw (degrees) and ending at TopEdge, the middle
		 * of its top edge. Its slope stays under what both the character and the navmesh can walk.
		 */
		void AddRamp(const FVector2D& TopEdge, float Height, float Width, float RiseYaw)
		{
			const float Angle = FMath::DegreesToRadians(RampDegrees);
			const float Length = Height / FMath::Sin(Angle);
			const FVector2D Rise(FMath::Cos(FMath::DegreesToRadians(RiseYaw)), FMath::Sin(FMath::DegreesToRadians(RiseYaw)));
			const FVector2D Low = TopEdge - Rise * Length * FMath::Cos(Angle);
			// The box centre sits half a thickness under the middle of its top surface.
			const FVector2D Center = Low + Rise * (Length * 0.5f * FMath::Cos(Angle) + RampThickness * 0.5f * FMath::Sin(Angle));
			const float CenterZ = Height * 0.5f - RampThickness * 0.5f * FMath::Cos(Angle);
			AddBox(EBlockoutStyle::Building, FVector(Center.X, Center.Y, CenterZ), FVector(Length, Width, RampThickness), FRotator(RampDegrees, RiseYaw, 0.f));
		}

		void AddSpawn(const FVector2D& Location, float Yaw, FName Tag, float FloorZ = 0.f)
		{
			Spawns.Add({ FVector(Location.X, Location.Y, FloorZ + SpawnHeight), Yaw, Tag });
		}

		void AddPickup(const FVector2D& Location, TSubclassOf<UItemDefinition> Item, int32 Count = 1, float FloorZ = 0.f)
		{
			Pickups.Add({ FVector(Location.X, Location.Y, FloorZ + PickupHeight), Item, Count });
		}
	};

	float YawToward(const FVector2D& From, const FVector2D& To)
	{
		return FMath::RadiansToDegrees(FMath::Atan2(To.Y - From.Y, To.X - From.X));
	}

	void BuildGroundAndPerimeter(FArenaLayout& Layout)
	{
		const float OuterSize = FieldHalfSize * 2.f + PerimeterWallThickness * 2.f;
		Layout.AddBox(EBlockoutStyle::Ground, FVector(0.f, 0.f, -50.f), FVector(OuterSize, OuterSize, 100.f));
		const float WallCenter = FieldHalfSize + PerimeterWallThickness * 0.5f;
		for (const float Side : { -1.f, 1.f })
		{
			Layout.AddBlock(EBlockoutStyle::Wall, FVector2D(Side * WallCenter, 0.f), FVector(PerimeterWallThickness, OuterSize, PerimeterWallHeight));
			Layout.AddBlock(EBlockoutStyle::Wall, FVector2D(0.f, Side * WallCenter), FVector(OuterSize, PerimeterWallThickness, PerimeterWallHeight));
		}
	}

	/** The middle of the map: a walled courtyard with a gate on each side and a tower everyone can see. */
	void BuildCourtyard(FArenaLayout& Layout)
	{
		const float HalfLength = CourtyardHalfSize + CourtyardWallThickness * 0.5f;
		for (const float Side : { -1.f, 1.f })
		{
			Layout.AddWallAlongX(EBlockoutStyle::Wall, 0.f, Side * CourtyardHalfSize, HalfLength, CourtyardWallThickness, CourtyardWallHeight, CourtyardGateWidth);
			Layout.AddWallAlongY(EBlockoutStyle::Wall, Side * CourtyardHalfSize, 0.f, HalfLength, CourtyardWallThickness, CourtyardWallHeight, CourtyardGateWidth);

			// Tall orange posts frame each gate, so the way in reads from across the map.
			for (const float Edge : { -1.f, 1.f })
			{
				const float Post = CourtyardGateWidth * 0.5f + 50.f;
				Layout.AddBlock(EBlockoutStyle::Accent, FVector2D(Edge * Post, Side * CourtyardHalfSize), FVector(100.f, 100.f, CourtyardWallHeight + 80.f));
				Layout.AddBlock(EBlockoutStyle::Accent, FVector2D(Side * CourtyardHalfSize, Edge * Post), FVector(100.f, 100.f, CourtyardWallHeight + 80.f));
			}
		}

		// The tower: a solid block reached by a ramp from the west, with a waist-high parapet round its top.
		Layout.AddBlock(EBlockoutStyle::Building, FVector2D::ZeroVector, FVector(TowerHalfSize * 2.f, TowerHalfSize * 2.f, TowerHeight));
		Layout.AddRamp(FVector2D(-TowerHalfSize, 0.f), TowerHeight, 300.f, 0.f);
		const float ParapetZ = TowerHeight + 50.f;
		const float ParapetEdge = TowerHalfSize - 15.f;
		Layout.AddBox(EBlockoutStyle::Cover, FVector(ParapetEdge, 0.f, ParapetZ), FVector(30.f, TowerHalfSize * 2.f, 100.f));
		for (const float Side : { -1.f, 1.f })
		{
			Layout.AddBox(EBlockoutStyle::Cover, FVector(0.f, Side * ParapetEdge, ParapetZ), FVector(TowerHalfSize * 2.f, 30.f, 100.f));
			// The west parapet leaves the top of the ramp open.
			Layout.AddBox(EBlockoutStyle::Cover, FVector(-ParapetEdge, Side * 275.f, ParapetZ), FVector(30.f, 150.f, 100.f));
		}

		// Cover inside the courtyard, clear of the ramp and the gates.
		for (const float X : { -900.f, 900.f })
		{
			for (const float Y : { -900.f, 900.f })
			{
				Layout.AddBlock(EBlockoutStyle::Cover, FVector2D(X, Y), FVector(150.f));
			}
		}
		Layout.AddBlock(EBlockoutStyle::Cover, FVector2D(0.f, 1000.f), FVector(400.f, 60.f, 120.f));
		Layout.AddBlock(EBlockoutStyle::Cover, FVector2D(0.f, -1000.f), FVector(400.f, 60.f, 120.f));
		Layout.AddBlock(EBlockoutStyle::Cover, FVector2D(1000.f, 0.f), FVector(60.f, 400.f, 120.f));
		Layout.AddBlock(EBlockoutStyle::Cover, FVector2D(-1150.f, 500.f), FVector(120.f));
		Layout.AddBlock(EBlockoutStyle::Cover, FVector2D(-1150.f, -500.f), FVector(120.f));
	}

	/**
	 * A roofed building in one quarter of the map (SignX, SignY pick the quarter). Doorways open on three sides; a ramp
	 * up the outer side reaches the roof, which has crates for cover.
	 */
	void BuildCompound(FArenaLayout& Layout, float SignX, float SignY)
	{
		const float CX = SignX * CompoundOffset;
		const float CY = SignY * CompoundOffset;
		const float HalfLengthX = CompoundHalfX + CompoundWallThickness * 0.5f;
		const float HalfLengthY = CompoundHalfY + CompoundWallThickness * 0.5f;

		// The outer Y wall has no doorway: the ramp climbs it.
		Layout.AddWallAlongX(EBlockoutStyle::Building, CX, CY - SignY * CompoundHalfY, HalfLengthX, CompoundWallThickness, CompoundWallHeight, DoorWidth);
		Layout.AddWallAlongX(EBlockoutStyle::Building, CX, CY + SignY * CompoundHalfY, HalfLengthX, CompoundWallThickness, CompoundWallHeight);
		Layout.AddWallAlongY(EBlockoutStyle::Building, CX - CompoundHalfX, CY, HalfLengthY, CompoundWallThickness, CompoundWallHeight, DoorWidth);
		Layout.AddWallAlongY(EBlockoutStyle::Building, CX + CompoundHalfX, CY, HalfLengthY, CompoundWallThickness, CompoundWallHeight, DoorWidth);
		Layout.AddBox(EBlockoutStyle::Building, FVector(CX, CY, CompoundWallHeight + CompoundRoofThickness * 0.5f),
			FVector(HalfLengthX * 2.f, HalfLengthY * 2.f, CompoundRoofThickness));

		// Inside: a half-height divider and two crates.
		Layout.AddBlock(EBlockoutStyle::Building, FVector2D(CX, CY), FVector(CompoundWallThickness, 600.f, CompoundWallHeight));
		Layout.AddBlock(EBlockoutStyle::Cover, FVector2D(CX - 450.f, CY + 300.f), FVector(120.f));
		Layout.AddBlock(EBlockoutStyle::Cover, FVector2D(CX + 450.f, CY - 300.f), FVector(120.f));

		// Roof access: a ramp straight up the outer side, its top edge meeting the roof's edge. Run straight on (not along
		// the wall), the climb has no side step onto the roof for anyone to catch on.
		Layout.AddRamp(FVector2D(CX + SignX * 500.f, CY + SignY * HalfLengthY), CompoundRoofTop, 300.f, SignY > 0.f ? -90.f : 90.f);

		Layout.AddBox(EBlockoutStyle::Cover, FVector(CX - 400.f, CY, CompoundRoofTop + 60.f), FVector(120.f));
		Layout.AddBox(EBlockoutStyle::Cover, FVector(CX + 300.f, CY - SignY * 300.f, CompoundRoofTop + 60.f), FVector(120.f));

		Layout.AddPickup(FVector2D(CX - 450.f, CY - 300.f), UHealingDef_Medkit::StaticClass());
		Layout.AddPickup(FVector2D(CX + 450.f, CY + 300.f), UAmmoDef_Rifle::StaticClass(), 60);
		Layout.AddPickup(FVector2D(CX - 450.f, CY + 300.f), UThrowableDef_FragGrenade::StaticClass(), 2);
		Layout.AddPickup(FVector2D(CX + 450.f, CY - 300.f), UBackpackDef_Level1::StaticClass(), 1);
		Layout.AddPickup(FVector2D(CX + 300.f, CY + SignY * 250.f), UArmorDef_VestLevel1::StaticClass(), 1, CompoundRoofTop);
	}

	/** A broken wall in front of each team's home end, with gaps to push out through. */
	void BuildTeamBase(FArenaLayout& Layout, float SignX)
	{
		const float X = SignX * TeamBaseX;
		struct FSegment { float CenterY; float Length; };
		for (const FSegment& Segment : { FSegment{ -1800.f, 1600.f }, FSegment{ 0.f, 800.f }, FSegment{ 1800.f, 1600.f } })
		{
			Layout.AddBlock(EBlockoutStyle::Wall, FVector2D(X, Segment.CenterY), FVector(60.f, Segment.Length, 180.f));
			Layout.AddBox(EBlockoutStyle::Accent, FVector(X, Segment.CenterY, 190.f), FVector(70.f, Segment.Length, 20.f));
		}
		Layout.AddPickup(FVector2D(SignX * 6600.f, 700.f), UHealingDef_Medkit::StaticClass());
		Layout.AddPickup(FVector2D(SignX * 6600.f, -700.f), UArmorDef_HelmetLevel1::StaticClass());
		Layout.AddPickup(FVector2D(SignX * 6600.f, 0.f), UAmmoDef_Rifle::StaticClass(), 60);
		Layout.AddPickup(FVector2D(SignX * 6600.f, 1400.f), UThrowableDef_FragGrenade::StaticClass(), 2);
		Layout.AddPickup(FVector2D(SignX * 6600.f, -1400.f), UBackpackDef_Level2::StaticClass(), 1);
	}

	/** Crates and low walls over the open ground, mirrored into every quarter so no side is favoured. */
	void BuildFieldCover(FArenaLayout& Layout)
	{
		for (const float SX : { -1.f, 1.f })
		{
			for (const float SY : { -1.f, 1.f })
			{
				Layout.AddBlock(EBlockoutStyle::Cover, FVector2D(SX * 2200.f, SY * 2200.f), FVector(150.f));
				Layout.AddBlock(EBlockoutStyle::Cover, FVector2D(SX * 2800.f, SY * 1200.f), FVector(60.f, 500.f, 130.f));
				Layout.AddBlock(EBlockoutStyle::Cover, FVector2D(SX * 1200.f, SY * 2800.f), FVector(500.f, 60.f, 130.f));
				Layout.AddBlock(EBlockoutStyle::Cover, FVector2D(SX * 3000.f, SY * 3000.f), FVector(200.f));
				Layout.AddBlock(EBlockoutStyle::Cover, FVector2D(SX * 3800.f, SY * 600.f), FVector(150.f));
				Layout.AddBlock(EBlockoutStyle::Cover, FVector2D(SX * 600.f, SY * 3800.f), FVector(150.f));
				Layout.AddBlock(EBlockoutStyle::Cover, FVector2D(SX * 5600.f, SY * 2800.f), FVector(300.f, 60.f, 130.f), SX * SY * 30.f);
				Layout.AddBlock(EBlockoutStyle::Cover, FVector2D(SX * 2800.f, SY * 5600.f), FVector(60.f, 300.f, 130.f), SX * SY * 30.f);
				Layout.AddBlock(EBlockoutStyle::Cover, FVector2D(SX * 5800.f, SY * 5800.f), FVector(150.f));
				// Corner stacks, capped in orange as landmarks.
				Layout.AddBlock(EBlockoutStyle::Cover, FVector2D(SX * 6600.f, SY * 6600.f), FVector(250.f));
				Layout.AddBox(EBlockoutStyle::Accent, FVector(SX * 6600.f, SY * 6600.f, 260.f), FVector(150.f, 150.f, 20.f));

				Layout.AddPickup(FVector2D(SX * 1900.f, SY * 1900.f), UHealingDef_Medkit::StaticClass());
			}
			Layout.AddBlock(EBlockoutStyle::Cover, FVector2D(SX * 2600.f, 0.f), FVector(60.f, 800.f, 140.f));
			Layout.AddBlock(EBlockoutStyle::Cover, FVector2D(SX * 5200.f, 0.f), FVector(200.f));
			Layout.AddBlock(EBlockoutStyle::Cover, FVector2D(0.f, SX * 2600.f), FVector(800.f, 60.f, 140.f));
			Layout.AddBlock(EBlockoutStyle::Cover, FVector2D(0.f, SX * 5500.f), FVector(200.f));

			Layout.AddPickup(FVector2D(SX * 3800.f, 0.f), UWeaponDef_SMG::StaticClass());
			Layout.AddPickup(FVector2D(0.f, SX * 4000.f), UWeaponDef_Pistol::StaticClass());
		}
	}

	void BuildCourtyardPickups(FArenaLayout& Layout)
	{
		Layout.AddPickup(FVector2D(150.f, 150.f), UArmorDef_VestLevel2::StaticClass(), 1, TowerHeight);
		Layout.AddPickup(FVector2D(150.f, -150.f), UWeaponDef_SMG::StaticClass(), 1, TowerHeight);
		Layout.AddPickup(FVector2D(700.f, 900.f), UHealingDef_Medkit::StaticClass());
		Layout.AddPickup(FVector2D(-700.f, 900.f), UWeaponDef_SMG::StaticClass());
		Layout.AddPickup(FVector2D(-700.f, -900.f), UAmmoDef_Rifle::StaticClass(), 60);
		Layout.AddPickup(FVector2D(900.f, -400.f), UAmmoDef_Pistol::StaticClass(), 36);
	}

	void BuildSpawns(FArenaLayout& Layout)
	{
		// Free-for-all: a ring round the field, each spot facing the middle behind a low wall of its own. The ring is
		// turned half a step so no spot lands in a compound.
		for (int32 Index = 0; Index < FreeForAllSpawnCount; ++Index)
		{
			const float Angle = (Index + 0.5f) * 360.f / FreeForAllSpawnCount;
			const FVector2D Direction(FMath::Cos(FMath::DegreesToRadians(Angle)), FMath::Sin(FMath::DegreesToRadians(Angle)));
			Layout.AddSpawn(Direction * FreeForAllSpawnRadius, Angle + 180.f, FreeForAllSpawnTag);
			Layout.AddBlock(EBlockoutStyle::Cover, Direction * (FreeForAllSpawnRadius - 400.f), FVector(60.f, 300.f, 120.f), Angle);
		}

		// Teams: a line of eight behind each team wall, facing the other end.
		for (int32 Index = 0; Index < 8; ++Index)
		{
			const float Y = -1400.f + 400.f * Index;
			Layout.AddSpawn(FVector2D(-TeamSpawnX, Y), 0.f, TeamASpawnTag);
			Layout.AddSpawn(FVector2D(TeamSpawnX, Y), 180.f, TeamBSpawnTag);
		}

		// Co-op: the humans at the west end, the bots holding the east.
		for (const float Y : { -200.f, 200.f })
		{
			Layout.AddSpawn(FVector2D(-7400.f, Y), 0.f, PlayerSpawnTag);
		}
		for (int32 Index = 0; Index < 6; ++Index)
		{
			Layout.AddSpawn(FVector2D(6800.f, -1000.f + 400.f * Index), 180.f, BotSpawnTag);
		}
	}

	FArenaLayout BuildArenaLayout()
	{
		FArenaLayout Layout;
		BuildGroundAndPerimeter(Layout);
		BuildCourtyard(Layout);
		BuildCourtyardPickups(Layout);
		for (const float SX : { -1.f, 1.f })
		{
			for (const float SY : { -1.f, 1.f })
			{
				BuildCompound(Layout, SX, SY);
			}
			BuildTeamBase(Layout, SX);
		}
		BuildFieldCover(Layout);
		BuildSpawns(Layout);
		return Layout;
	}

	/** Template_Default's sun, sky, clouds and fog, under our map's name. */
	UWorld* CopyTemplateWorld()
	{
		UWorld* Template = LoadObject<UWorld>(nullptr, TemplateMapPath);
		if (!Template)
		{
			UE_LOG(LogIronveilContent, Error, TEXT("Missing %s."), TemplateMapPath);
			return nullptr;
		}
		UPackage* Package = IronveilEditorAssets::MakeFreshPackage(ArenaPackage, FPackageName::GetMapPackageExtension());
		if (!Package)
		{
			return nullptr;
		}
		// The same duplicate the editor's Duplicate command makes of a map.
		FObjectDuplicationParameters Parameters = InitStaticDuplicateObjectParams(Template, Package, *FPackageName::GetShortName(ArenaPackage),
			RF_AllFlags, nullptr, EDuplicateMode::World);
		UWorld* Arena = Cast<UWorld>(StaticDuplicateObjectEx(Parameters));
		if (Arena)
		{
			Arena->SetFlags(RF_Public | RF_Standalone);
		}
		return Arena;
	}

	/** The template's floor would sit in our ground and its start would be used by no mode; the sky stays. */
	void RemoveTemplateFloorAndStart(UWorld& World)
	{
		TArray<AActor*> Doomed;
		for (TActorIterator<AActor> It(&World); It; ++It)
		{
			const AStaticMeshActor* MeshActor = Cast<AStaticMeshActor>(*It);
			const UStaticMesh* Mesh = MeshActor ? MeshActor->GetStaticMeshComponent()->GetStaticMesh() : nullptr;
			if (It->IsA<APlayerStart>() || (Mesh && Mesh->GetName().Contains(TEXT("Floor"))))
			{
				Doomed.Add(*It);
			}
		}
		for (AActor* Actor : Doomed)
		{
			UE_LOG(LogIronveilContent, Display, TEXT("Removing template actor %s."), *Actor->GetActorLabel());
			World.DestroyActor(Actor);
		}
	}

	void BuildNavigation(UWorld& World)
	{
		// Navigation is generated from the meshes' collision, so they must be ready first.
		FAssetCompilingManager::Get().FinishAllCompilation();
		FNavigationSystem::AddNavigationSystemToWorld(World, FNavigationSystemRunMode::EditorMode);
		if (UNavigationSystemV1* NavigationSystem = FNavigationSystem::GetCurrent<UNavigationSystemV1>(&World))
		{
			// The editor lifts this lock from a ticker once loading settles; a commandlet never ticks.
			NavigationSystem->RemoveNavigationBuildLock(ENavigationBuildLock::AsyncLoadLock, UNavigationSystemV1::ELockRemovalRebuildAction::NoRebuild);
		}
		FNavigationSystem::Build(World);
	}

	FActorSpawnParameters MakeSpawnParameters()
	{
		FActorSpawnParameters SpawnParameters;
		SpawnParameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		return SpawnParameters;
	}

	void PlaceLayout(UWorld& World, const FArenaLayout& Layout)
	{
		const FActorSpawnParameters SpawnParameters = MakeSpawnParameters();

		AIronveilBlockoutGeometry* Geometry = World.SpawnActor<AIronveilBlockoutGeometry>(AIronveilBlockoutGeometry::StaticClass(), FTransform::Identity, SpawnParameters);
		Geometry->SetActorLabel(TEXT("ArenaGeometry"));
		Geometry->SetBoxes(Layout.Boxes);

		for (const FArenaSpawn& Spawn : Layout.Spawns)
		{
			APlayerStart* Start = World.SpawnActor<APlayerStart>(APlayerStart::StaticClass(), FTransform(FRotator(0.f, Spawn.Yaw, 0.f), Spawn.Location), SpawnParameters);
			Start->PlayerStartTag = Spawn.Tag;
			Start->SetFolderPath(*FString::Printf(TEXT("Spawns/%s"), *Spawn.Tag.ToString()));
		}

		for (const FArenaPickup& Placement : Layout.Pickups)
		{
			AIronveilItemPickup* Pickup = World.SpawnActor<AIronveilItemPickup>(AIronveilItemPickup::StaticClass(), FTransform(Placement.Location), SpawnParameters);
			FItemGrant Contents;
			Contents.Item = Placement.Item;
			Contents.Count = Placement.Count;
			Pickup->SetContents(Contents, PickupRespawnSeconds);
			Pickup->SetFolderPath(TEXT("Pickups"));
		}

		// Covers the field and everything climbable; the navmesh is built inside it.
		ANavMeshBoundsVolume* Bounds = World.SpawnActor<ANavMeshBoundsVolume>(ANavMeshBoundsVolume::StaticClass(), FTransform(FVector(0.f, 0.f, 300.f)), SpawnParameters);
		UCubeBuilder* Builder = NewObject<UCubeBuilder>();
		Builder->X = FieldHalfSize * 2.f;
		Builder->Y = FieldHalfSize * 2.f;
		Builder->Z = 1200.f;
		UActorFactory::CreateBrushForVolumeActor(Bounds, Builder);
		Bounds->SetActorLabel(TEXT("ArenaNavBounds"));

		UE_LOG(LogIronveilContent, Display, TEXT("Placed %d boxes, %d spawns and %d pickups."), Layout.Boxes.Num(), Layout.Spawns.Num(), Layout.Pickups.Num());
	}

	/** Bots must be able to walk between the far ends, into every compound and up onto the tower and every roof. */
	bool CheckNavigation(UWorld& World)
	{
		struct FRoute { FString Name; FVector From; FVector To; };
		const FVector West(-TeamSpawnX, 0.f, 50.f);
		TArray<FRoute> Routes = {
			{ TEXT("team ends"), West, FVector(TeamSpawnX, 0.f, 50.f) },
			{ TEXT("tower top"), West, FVector(150.f, 0.f, TowerHeight + 50.f) },
		};
		for (const float SX : { -1.f, 1.f })
		{
			for (const float SY : { -1.f, 1.f })
			{
				const FVector2D Compound(SX * CompoundOffset, SY * CompoundOffset);
				const FString Where = FString::Printf(TEXT("compound %+.0f,%+.0f"), SX, SY);
				Routes.Add({ Where + TEXT(" inside"), West, FVector(Compound.X - 450.f, Compound.Y - 300.f, 50.f) });
				Routes.Add({ Where + TEXT(" roof"), West, FVector(Compound.X + 300.f, Compound.Y + SY * 250.f, CompoundRoofTop + 50.f) });
			}
		}

		bool bOk = true;
		for (const FRoute& Route : Routes)
		{
			const UNavigationPath* Path = UNavigationSystemV1::FindPathToLocationSynchronously(&World, Route.From, Route.To);
			const bool bFound = Path && Path->IsValid() && !Path->IsPartial();
			UE_LOG(LogIronveilContent, Display, TEXT("Navigation %s: %s (%.0f m)."), *Route.Name, bFound ? TEXT("ok") : TEXT("NO PATH"),
				Path ? Path->GetPathLength() / 100.f : 0.f);
			bOk &= bFound;
		}
		return bOk;
	}
}

UIronveilArenaCommandlet::UIronveilArenaCommandlet()
{
	IsClient = false;
	IsEditor = true;
	IsServer = false;
	LogToConsole = true;
}

int32 UIronveilArenaCommandlet::Main(const FString& Params)
{
	UWorld* Arena = CopyTemplateWorld();
	if (!Arena)
	{
		UE_LOG(LogIronveilContent, Error, TEXT("IronveilArena FAILED: could not copy the template map."));
		return 1;
	}

	bool bOk = true;
	{
		UWorld::InitializationValues WorldValues;
		WorldValues.RequiresHitProxies(false);
		WorldValues.ShouldSimulatePhysics(false);
		WorldValues.EnableTraceCollision(false);
		WorldValues.CreateNavigation(true);
		WorldValues.CreateAISystem(false);
		WorldValues.AllowAudioPlayback(false);
		WorldValues.CreatePhysicsScene(true);
		FScopedEditorWorld EditorWorld(Arena, WorldValues);
		UWorld& World = *EditorWorld.GetWorld();

		RemoveTemplateFloorAndStart(World);
		PlaceLayout(World, BuildArenaLayout());

		BuildNavigation(World);
		bOk &= CheckNavigation(World);
		bOk &= IronveilEditorAssets::SaveAsset(&World);
	}

	UE_LOG(LogIronveilContent, Display, TEXT("IronveilArena %s."), bOk ? TEXT("finished") : TEXT("FAILED"));
	return bOk ? 0 : 1;
}

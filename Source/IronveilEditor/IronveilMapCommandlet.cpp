#include "IronveilMapCommandlet.h"

#include "AI/NavigationSystemBase.h"
#include "ActorFactories/ActorFactory.h"
#include "AssetCompilingManager.h"
#include "Builders/CubeBuilder.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/LightComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "EditorWorldUtils.h"
#include "Engine/CollisionProfile.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerStart.h"
#include "GameFramework/WorldSettings.h"
#include "IronveilEditorAssets.h"
#include "IronveilMapArt.h"
#include "IronveilMapGeography.h"
#include "IronveilMapKit.h"
#include "IronveilMapPlaces.h"
#include "IronveilMeshBuilder.h"
#include "Misc/PackageName.h"
#include "NavMesh/NavMeshBoundsVolume.h"
#include "NavigationPath.h"
#include "NavigationSystem.h"
#include "World/IronveilMapInfo.h"

namespace
{
	const FString MapPackage = TEXT("/Game/Maps/L_BengalDelta");
	const TCHAR* TemplateMapPath = TEXT("/Engine/Maps/Templates/Template_Default.Template_Default");

	UWorld* CopyTemplateWorld()
	{
		UWorld* Template = LoadObject<UWorld>(nullptr, TemplateMapPath);
		UPackage* Package = Template ? IronveilEditorAssets::MakeFreshPackage(MapPackage, FPackageName::GetMapPackageExtension()) : nullptr;
		if (!Package)
		{
			return nullptr;
		}
		FObjectDuplicationParameters Parameters = InitStaticDuplicateObjectParams(Template, Package, *FPackageName::GetShortName(MapPackage), RF_AllFlags, nullptr, EDuplicateMode::World);
		UWorld* World = Cast<UWorld>(StaticDuplicateObjectEx(Parameters));
		if (World)
		{
			World->SetFlags(RF_Public | RF_Standalone);
		}
		return World;
	}

	/** The template's floor and start go; its lights become fully dynamic (nothing is baked) and the sun goes lower. */
	void PrepareTemplate(UWorld& World)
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
			World.DestroyActor(Actor);
		}
		for (TActorIterator<AActor> It(&World); It; ++It)
		{
			TArray<ULightComponent*> Lights;
			It->GetComponents(Lights);
			for (ULightComponent* Light : Lights)
			{
				Light->SetMobility(EComponentMobility::Movable);
				if (Light->IsA<UDirectionalLightComponent>())
				{
					// Late afternoon from the south-west: long shadows that show the shape of the land.
					It->SetActorRotation(FRotator(-38.f, 35.f, 0.f));
				}
			}
			TArray<USkyLightComponent*> SkyLights;
			It->GetComponents(SkyLights);
			for (USkyLightComponent* Sky : SkyLights)
			{
				Sky->SetMobility(EComponentMobility::Movable);
				Sky->bRealTimeCapture = true;
			}
		}
		if (AWorldSettings* Settings = World.GetWorldSettings())
		{
			Settings->bForceNoPrecomputedLighting = true;
		}
	}

	AStaticMeshActor* PlaceMesh(UWorld& World, UStaticMesh* Mesh, const FVector& Location, const FString& Label, const FString& Folder, bool bCollide)
	{
		FActorSpawnParameters Parameters;
		Parameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		AStaticMeshActor* Actor = World.SpawnActor<AStaticMeshActor>(AStaticMeshActor::StaticClass(), FTransform(Location), Parameters);
		UStaticMeshComponent* Component = Actor->GetStaticMeshComponent();
		Component->SetMobility(EComponentMobility::Static);
		Component->SetStaticMesh(Mesh);
		Component->SetCollisionProfileName(bCollide ? UCollisionProfile::BlockAll_ProfileName : UCollisionProfile::NoCollision_ProfileName);
		Actor->SetActorLabel(Label);
		Actor->SetFolderPath(*Folder);
		return Actor;
	}

	/** One water surface over the whole map and out to the horizon, at the water level. */
	UStaticMesh* BuildWaterPlane(UMaterialInterface* Material)
	{
		constexpr float Half = 400000.f;
		constexpr int32 Cells = 16;
		FIronveilMeshBuilder Mesh;
		TArray<int32> Indices;
		for (int32 Y = 0; Y <= Cells; ++Y)
		{
			for (int32 X = 0; X <= Cells; ++X)
			{
				Indices.Add(Mesh.AddVertex(FVector3f(-Half + 2.f * Half * X / Cells, -Half + 2.f * Half * Y / Cells, 0.f), FVector3f::UpVector));
			}
		}
		for (int32 Y = 0; Y < Cells; ++Y)
		{
			for (int32 X = 0; X < Cells; ++X)
			{
				const int32 Row = Cells + 1;
				Mesh.AddQuad(0, Indices[Y * Row + X], Indices[Y * Row + X + 1], Indices[(Y + 1) * Row + X + 1], Indices[(Y + 1) * Row + X], FVector3f::UpVector);
			}
		}
		return IronveilMeshAssets::SaveStaticMesh(IronveilMapArt::ArtRoot / TEXT("SM_BD_Water"), { &Mesh }, { 1.f }, { Material }, EIronveilMeshCollision::None);
	}

	void BuildNavigation(UWorld& World)
	{
		FAssetCompilingManager::Get().FinishAllCompilation();
		FNavigationSystem::AddNavigationSystemToWorld(World, FNavigationSystemRunMode::EditorMode);
		if (UNavigationSystemV1* NavigationSystem = FNavigationSystem::GetCurrent<UNavigationSystemV1>(&World))
		{
			NavigationSystem->RemoveNavigationBuildLock(ENavigationBuildLock::AsyncLoadLock, UNavigationSystemV1::ELockRemovalRebuildAction::NoRebuild);
		}
		const double Start = FPlatformTime::Seconds();
		FNavigationSystem::Build(World);
		UE_LOG(LogIronveilContent, Display, TEXT("Navigation built in %.0f s."), FPlatformTime::Seconds() - Start);
	}

	bool CheckNavigation(UWorld& World, const FIronveilMapGeography& Geography)
	{
		struct FRoute { const TCHAR* Name; FVector2D From; FVector2D To; };
		const FRoute Routes[] = {
			{ TEXT("brick fields to old town over the bridge"), { 600.0, 880.0 }, { 1150.0, 1150.0 } },
			{ TEXT("village to cantonment"), { 380.0, 1600.0 }, { 450.0, 1300.0 } },
			{ TEXT("old town to the port"), { 1150.0, 1150.0 }, { 1525.0, 470.0 } },
		};
		bool bOk = true;
		for (const FRoute& Route : Routes)
		{
			const UNavigationPath* Path = UNavigationSystemV1::FindPathToLocationSynchronously(&World, Geography.GroundAt(Route.From, 50.f), Geography.GroundAt(Route.To, 50.f));
			const bool bFound = Path && Path->IsValid() && !Path->IsPartial();
			UE_LOG(LogIronveilContent, Display, TEXT("Navigation %s: %s (%.0f m)."), Route.Name, bFound ? TEXT("ok") : TEXT("NO PATH"), Path ? Path->GetPathLength() / 100.f : 0.f);
			bOk &= bFound;
		}
		return bOk;
	}
}

UIronveilMapCommandlet::UIronveilMapCommandlet()
{
	IsClient = false;
	IsEditor = true;
	IsServer = false;
	LogToConsole = true;
}

int32 UIronveilMapCommandlet::Main(const FString& Params)
{
	const bool bNavigation = !Params.Contains(TEXT("-NoNavigation"));
	const double Start = FPlatformTime::Seconds();
	const FIronveilMapGeography Geography;
	UE_LOG(LogIronveilContent, Display, TEXT("Bengal Delta: geography ready (%.1f s)."), FPlatformTime::Seconds() - Start);

	const FVector2D WorldMin = FIronveilMapGeography::ToWorld2D(FVector2D(0.0, 0.0));
	const float WorldSize = static_cast<float>(FIronveilMapGeography::MapSize * 100.0);
	IronveilMapArt::FLibrary Art;
	UTexture2D* WaterMask = IronveilMapTerrain::BuildWaterMask(Geography);
	if (!IronveilMapArt::Build(WaterMask, WorldSize, WorldMin, Art))
	{
		UE_LOG(LogIronveilContent, Error, TEXT("IronveilMap FAILED: the art could not be made."));
		return 1;
	}
	TArray<IronveilMapTerrain::FTile> Tiles;
	bool bOk = IronveilMapTerrain::BuildTiles(Geography, Art.Terrain, Tiles);
	TArray<IronveilMapTerrain::FTile> Roads;
	bOk &= IronveilMapPlaces::BuildRoadMeshes(Geography, Art.Road, Art.DirtRoad, Roads);
	UStaticMesh* Water = BuildWaterPlane(Art.Water);
	bOk &= Water != nullptr;
	UE_LOG(LogIronveilContent, Display, TEXT("Bengal Delta: art, %d terrain tiles and %d roads ready (%.1f s)."), Tiles.Num(), Roads.Num(), FPlatformTime::Seconds() - Start);

	FIronveilMapMarks Marks;
	FIronveilMapKit Kit(Geography, Art, Marks);
	IronveilMapPlaces::Build(Kit);
	UTexture2D* Picture = IronveilMapPicture::Build(Geography, Marks, 2048);
	bOk &= Picture != nullptr;
	UE_LOG(LogIronveilContent, Display, TEXT("Bengal Delta: %d instances, %d pickups, map picture ready (%.1f s)."), Kit.NumInstances(), Kit.NumPickups(), FPlatformTime::Seconds() - Start);
	if (!bOk)
	{
		UE_LOG(LogIronveilContent, Error, TEXT("IronveilMap FAILED before the map was built."));
		return 1;
	}
	FAssetCompilingManager::Get().FinishAllCompilation();

	UWorld* Map = CopyTemplateWorld();
	if (!Map)
	{
		UE_LOG(LogIronveilContent, Error, TEXT("IronveilMap FAILED: could not copy the template map."));
		return 1;
	}
	{
		UWorld::InitializationValues WorldValues;
		WorldValues.RequiresHitProxies(false);
		WorldValues.ShouldSimulatePhysics(false);
		WorldValues.EnableTraceCollision(false);
		WorldValues.CreateNavigation(bNavigation);
		WorldValues.CreateAISystem(false);
		WorldValues.AllowAudioPlayback(false);
		WorldValues.CreatePhysicsScene(true);
		FScopedEditorWorld EditorWorld(Map, WorldValues);
		UWorld& World = *EditorWorld.GetWorld();
		PrepareTemplate(World);

		for (int32 Index = 0; Index < Tiles.Num(); ++Index)
		{
			const IronveilMapTerrain::FTile& Tile = Tiles[Index];
			PlaceMesh(World, Tile.Mesh, Tile.Location, FString::Printf(TEXT("BD_Terrain_%03d"), Index), TEXT("BengalDelta/Terrain"), Tile.bPlayable);
		}
		for (int32 Index = 0; Index < Roads.Num(); ++Index)
		{
			PlaceMesh(World, Roads[Index].Mesh, Roads[Index].Location + FVector(0.f, 0.f, 0.f), FString::Printf(TEXT("BD_Road_%02d"), Index), TEXT("BengalDelta/Roads"), false);
		}
		AStaticMeshActor* WaterActor = PlaceMesh(World, Water, FVector(0.f, 0.f, FIronveilMapGeography::WaterLevel), TEXT("BD_Water"), TEXT("BengalDelta"), false);
		WaterActor->GetStaticMeshComponent()->SetCastShadow(false);
		Kit.Place(World);

		FActorSpawnParameters Parameters;
		Parameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		AIronveilMapInfo* Info = World.SpawnActor<AIronveilMapInfo>(AIronveilMapInfo::StaticClass(), FTransform::Identity, Parameters);
		Info->MapName = FText::FromString(TEXT("Bengal Delta"));
		Info->MapTexture = Picture;
		Info->WorldMin = WorldMin;
		Info->WorldSize = WorldSize;
		Info->Places = IronveilMapPlaces::Places();
		Info->bHasWater = true;
		Info->WaterHeight = FIronveilMapGeography::WaterLevel;
		Info->SetActorLabel(TEXT("BD_MapInfo"));

		if (bNavigation)
		{
			ANavMeshBoundsVolume* Bounds = World.SpawnActor<ANavMeshBoundsVolume>(ANavMeshBoundsVolume::StaticClass(), FTransform(FVector(0.f, 0.f, 2000.f)), Parameters);
			UCubeBuilder* Builder = NewObject<UCubeBuilder>();
			Builder->X = WorldSize;
			Builder->Y = WorldSize;
			Builder->Z = 7000.f;
			UActorFactory::CreateBrushForVolumeActor(Bounds, Builder);
			Bounds->SetActorLabel(TEXT("BD_NavBounds"));
			BuildNavigation(World);
			bOk &= CheckNavigation(World, Geography);
		}
		bOk &= IronveilEditorAssets::SaveAsset(&World);
	}
	UE_LOG(LogIronveilContent, Display, TEXT("IronveilMap %s in %.0f s."), bOk ? TEXT("finished") : TEXT("FAILED"), FPlatformTime::Seconds() - Start);
	return bOk ? 0 : 1;
}

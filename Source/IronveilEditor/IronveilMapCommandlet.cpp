#include "IronveilMapCommandlet.h"

#include "AI/NavigationSystemBase.h"
#include "ActorFactories/ActorFactory.h"
#include "AssetCompilingManager.h"
#include "Builders/CubeBuilder.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/LightComponent.h"
#include "Components/SkyAtmosphereComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/VolumetricCloudComponent.h"
#include "Drop/IronveilDeparture.h"
#include "EditorWorldUtils.h"
#include "Engine/Brush.h"
#include "Engine/CollisionProfile.h"
#include "Engine/PostProcessVolume.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/TargetPoint.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerStart.h"
#include "GameFramework/WorldSettings.h"
#include "IronveilEditorAssets.h"
#include "IronveilMapArt.h"
#include "IronveilMapBunker.h"
#include "IronveilMapBunkerShowcase.h"
#include "IronveilMapFoliage.h"
#include "IronveilMapGeography.h"
#include "IronveilMapHouses.h"
#include "IronveilMapKit.h"
#include "IronveilMapLayout.h"
#include "IronveilMapPhotos.h"
#include "IronveilMapPlaces.h"
#include "IronveilMapShowcase.h"
#include "IronveilMapSlice.h"
#include "IronveilMapStripLand.h"
#include "IronveilMeshBuilder.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "NavMesh/NavMeshBoundsVolume.h"
#include "NavigationPath.h"
#include "NavigationSystem.h"
#include "World/IronveilGroundCover.h"
#include "World/IronveilMapInfo.h"

// Helpers in a named namespace: in full unity builds this file shares a unity file with the arena commandlet, whose
// anonymous namespace has helpers of the same names.
namespace IronveilMapCommandletDetail
{
	const FString MapPackage = TEXT("/Game/Maps/L_BengalDelta");
	const FString LobbyPackage = TEXT("/Game/Maps/L_Lobby");
	/** A development level: every house design side by side on flat ground, to inspect them (not shipped). */
	const FString HouseCatalogPackage = TEXT("/Game/Maps/Dev/L_HouseCatalog");
	/** Every reusable object of the map in rows on flat ground, to review and approve them (IronveilMapShowcase). */
	const FString ShowcasePackage = TEXT("/Game/Maps/Dev/L_AssetShowcase");
	/** The aircraft bunker's second place, turned and on falling land, to see that it stands anywhere (IronveilMapBunkerShowcase). */
	const FString BunkerShowcasePackage = TEXT("/Game/Maps/Dev/L_BunkerShowcase");
	/** Brackenford, the one-place vertical slice brought to shipped quality first (IronveilMapSlice). */
	const FString SlicePackage = TEXT("/Game/Maps/L_Brackenford");
	/** The main menu's scene: the hero on Brackenford's country road. */
	const FString SliceLobbyPackage = TEXT("/Game/Maps/L_BrackenfordLobby");
	const TCHAR* TemplateMapPath = TEXT("/Engine/Maps/Templates/Template_Default.Template_Default");

	UWorld* CopyTemplateWorld(const FString& PackageName)
	{
		UWorld* Template = LoadObject<UWorld>(nullptr, TemplateMapPath);
		UPackage* Package = Template ? IronveilEditorAssets::MakeFreshPackage(PackageName, FPackageName::GetMapPackageExtension()) : nullptr;
		if (!Package)
		{
			return nullptr;
		}
		FObjectDuplicationParameters Parameters = InitStaticDuplicateObjectParams(Template, Package, *FPackageName::GetShortName(PackageName), RF_AllFlags, nullptr, EDuplicateMode::World);
		UWorld* World = Cast<UWorld>(StaticDuplicateObjectEx(Parameters));
		if (World)
		{
			World->SetFlags(RF_Public | RF_Standalone);
		}
		return World;
	}

	/** How strongly the sky lights what the sun does not reach, and how much of the sun a shadow takes away. */
	constexpr float SkyFillIntensity = 2.2f;
	constexpr float SunShadowAmount = 0.85f;
	/** The sun's disc (degrees): a touch wider than the default's, for shadows a little soft at their far ends. */
	constexpr float SunSourceAngle = 1.f;
	/** Screen-space contact shadows, as a share of the screen: the small dark line where things meet the ground. */
	constexpr float SunContactShadowLength = 0.04f;
	/** The map's sun, also over the showcase and the catalog, so objects are judged under the light they stand in. */
	const FRotator MapSunRotation = IronveilMapArt::SunRotation;
	/** The atmosphere's haze (Mie scattering) over the template's: distant land paler, the horizon softer. */
	constexpr float SkyHazeScale = 2.2f;
	/** The sky drawn this much brighter than the atmosphere's own (its zenith a clear blue, not navy). */
	const FLinearColor SkyBrightness(1.4f, 1.4f, 1.4f);
	/** The height fog's own light over the sky's: distant land fades into a pale blue haze, not a dusky one. */
	const FLinearColor HazeLight(0.13f, 0.2f, 0.29f);
	/**
	 * The height fog thinner than the template's: the island still softens a little over its 1.5 km, and the far
	 * shore's hills 5 to 9 km off (SM_BD_FarHills) stay in sight through the haze instead of vanishing into it.
	 */
	constexpr float FogThinning = 0.45f;
	/**
	 * Brackenford's haze over the template's. From 100 m out, so the land a fight goes over is clear and from a roof or the
	 * hill the plots keep their relief (gate 3, 2026-12-25: from 40 m it lay over the map itself like a sheet); nearer than
	 * that the phone does not work it out either. It halves only every 200 m up, so the hills fade from foot to top and it can
	 * be thin over the land before them: halving every 50 m, twice as thick on the ground and from 120 m out, it turned the
	 * turf from warm yellow to grey-green within 30 m, with a border one could see (drop gate 1, 2026-12-25).
	 */
	constexpr float SliceFogScale = 0.64f;
	constexpr float SliceFogFalloff = 0.05f;
	constexpr float SliceFogStart = 10000.f;
	/**
	 * Brackenford's haze a little paler and bluer than the island's, so its wooded hills 300 m and more off fade toward a
	 * blue-grey (slice review 11, 2026-12-22: the far ridge stood olive and as sharp as the near fields).
	 */
	const FLinearColor SliceHaze(0.15f, 0.215f, 0.31f);

	/** The template's floor and start go; its lights become fully dynamic (nothing is baked) and the sun turns to SunRotation. */
	void PrepareTemplate(UWorld& World, const FRotator& SunRotation)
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
				if (UDirectionalLightComponent* Sun = Cast<UDirectionalLightComponent>(Light))
				{
					It->SetActorRotation(SunRotation);
					UE_LOG(LogIronveilContent, Display, TEXT("Lighting|sun intensity %.2f|shadow amount %.2f"), Sun->Intensity, Sun->ShadowAmount);
					Sun->SetShadowAmount(SunShadowAmount);
					// 2026-12-21 look-and-feel audit 1: a slightly softer sun edge and contact shadows, so walls, props and
					// the player sit on the ground instead of floating over the lifted shade.
					Sun->LightSourceAngle = SunSourceAngle;
					Sun->ContactShadowLength = SunContactShadowLength;
					Sun->MarkRenderStateDirty();
				}
			}
			TArray<USkyLightComponent*> SkyLights;
			It->GetComponents(SkyLights);
			for (USkyLightComponent* Sky : SkyLights)
			{
				Sky->SetMobility(EComponentMobility::Movable);
				Sky->bRealTimeCapture = true;
				// Indoors the sky is all the light there is (no global illumination on phones): faces turned down
				// (ceilings, eaves, the undersides of balconies) take the warm grey a floor and walls would bounce rather
				// than the sea's blue. The sky itself fills the shade a little cool (2026-12-22 slice review: shade in the
				// reference is blue-grey against the warm sun), never darker.
				Sky->bLowerHemisphereIsBlack = true;
				Sky->LowerHemisphereColor = FLinearColor(0.2f, 0.18f, 0.15f);
				Sky->SetLightColor(FLinearColor(0.95f, 0.98f, 1.04f));
				// A player in a tree's or a wall's shade, or indoors, must stay plain to see from out in the sun: the sky
				// fills every shadow strongly, so shade is a soft step down in light and never a dark hiding place.
				UE_LOG(LogIronveilContent, Display, TEXT("Lighting|sky intensity %.2f"), Sky->Intensity);
				Sky->SetIntensity(SkyFillIntensity);
			}
		}
		if (AWorldSettings* Settings = World.GetWorldSettings())
		{
			Settings->bForceNoPrecomputedLighting = true;
		}
	}

	/** A map's grade: what the camera does to the light that reaches it. */
	struct FGrade
	{
		float Contrast = 1.06f;
		/** Stops over the metered exposure. */
		float Exposure = -0.25f;
		float Vignette = 0.32f;
		float Saturation = 0.96f;
		/** The darkest and brightest average (EV100) the camera adapts to; no limits where the two are equal. */
		FVector2f Adaptation = FVector2f::ZeroVector;
	};

	/**
	 * Brackenford's: brighter than the island's by two thirds of a stop, so sunlit walls come near white and the shade stays
	 * readable, and hardly any vignette (gate 0, 2026-12-23: the picture was dull and its corners black; gate 1: still a
	 * third of a stop short. Tried in steps of 0.3: at 0.6 more the ground washed out).
	 */
	FGrade SliceGrade()
	{
		FGrade Grade;
		Grade.Contrast = 1.13f;
		Grade.Exposure = 0.45f;
		Grade.Vignette = 0.08f;
		// Measured there: 0 to 0.4 on the road and by the shop, -1.1 facing the sun, -2 in the wood, where the picture
		// burnt out to pale trunks and a yellow floor.
		Grade.Adaptation = FVector2f(-1.25f, 1.f);
		return Grade;
	}

	/**
	 * A gentle grade over the whole map: a touch more contrast, a slightly warm sun and a soft vignette, so the
	 * photographed ground and the generated plants sit together like one scene.
	 */
	void PlacePostProcess(UWorld& World, const FGrade& Grade = FGrade())
	{
		FActorSpawnParameters Parameters;
		Parameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		APostProcessVolume* Volume = World.SpawnActor<APostProcessVolume>(APostProcessVolume::StaticClass(), FTransform::Identity, Parameters);
		Volume->bUnbound = true;
		FPostProcessSettings& Settings = Volume->Settings;
		Settings.bOverride_ColorContrast = true;
		Settings.ColorContrast = FVector4(Grade.Contrast, Grade.Contrast, Grade.Contrast, 1.0);
		Settings.bOverride_ColorSaturation = true;
		Settings.ColorSaturation = FVector4(Grade.Saturation, Grade.Saturation, Grade.Saturation, 1.0);
		Settings.bOverride_WhiteTemp = true;
		Settings.WhiteTemp = 6100.f;
		Settings.bOverride_AutoExposureBias = true;
		Settings.AutoExposureBias = Grade.Exposure;
		if (Grade.Adaptation.X != Grade.Adaptation.Y)
		{
			Settings.bOverride_AutoExposureMinBrightness = true;
			Settings.AutoExposureMinBrightness = Grade.Adaptation.X;
			Settings.bOverride_AutoExposureMaxBrightness = true;
			Settings.AutoExposureMaxBrightness = Grade.Adaptation.Y;
		}
		Settings.bOverride_VignetteIntensity = true;
		Settings.VignetteIntensity = Grade.Vignette;
		Settings.bOverride_BloomIntensity = true;
		Settings.BloomIntensity = 0.4f;
		// No motion blur: it smears leaves swaying in the wind into the bright sky behind them (a crown's sunny edge
		// turned milky and see-through), and a shooter wants a sharp picture when the camera turns.
		Settings.bOverride_MotionBlurAmount = true;
		Settings.MotionBlurAmount = 0.f;
		Volume->SetActorLabel(TEXT("BD_PostProcess"));
		Volume->SetFolderPath(TEXT("BengalDelta"));
	}

	AStaticMeshActor* PlaceMesh(UWorld& World, UStaticMesh* Mesh, const FVector& Location, const FString& Label, const FString& Folder, bool bCollide);

	/**
	 * The reference's daytime sky (2026-12-21): the template's volumetric clouds go (phones never draw them) for the cloud
	 * dome (IronveilMapArt's photographed clouds, or drawn ones with a band round the horizon), so PC and phones show the
	 * same clouds; the far shore's hills close the sea
	 * round; the atmosphere's haze is thickened, so those hills fade toward a pale horizon, and the sky is drawn a little
	 * brighter, a clear daytime blue rather than a deep one.
	 */
	/** A map's air: its sky's brightness, the haze over its distance and how strongly the sky fills the shade. */
	struct FAir
	{
		float FogScale = FogThinning;
		/** How fast the haze thins with height, and where it begins (cm); below 0, as the template's. */
		float FogFalloff = -1.f;
		float FogStart = -1.f;
		FLinearColor Haze = HazeLight;
		FLinearColor Sky = SkyBrightness;
		float Fill = SkyFillIntensity;
		/** The island's far shore, 14,000 triangles: false where hills of the map's own stand in front of all of it. */
		bool bFarShore = true;
	};

	/**
	 * Brackenford's air: the haze of its valley (SliceFogScale, SliceHaze), and a sky lighter and less navy than the
	 * island's (gate 0, 2026-12-23: the upper sky was about sRGB 40, 68, 120 where a clear autumn day's is 95, 140, 195),
	 * its fill on the ground turned down by as much, so the shade keeps its depth.
	 */
	FAir SliceAir()
	{
		FAir Air;
		Air.FogScale = SliceFogScale;
		Air.FogFalloff = SliceFogFalloff;
		Air.FogStart = SliceFogStart;
		Air.Haze = SliceHaze;
		Air.Sky = FLinearColor(2.2f, 2.1f, 1.9f);
		Air.Fill = 1.5f;
		Air.bFarShore = false;
		return Air;
	}

	void PlaceSky(UWorld& World, const IronveilMapArt::FLibrary& Art, const FAir& Air = FAir())
	{
		TArray<AActor*> Doomed;
		for (TActorIterator<AActor> It(&World); It; ++It)
		{
			if (It->FindComponentByClass<UVolumetricCloudComponent>())
			{
				Doomed.Add(*It);
			}
			if (USkyAtmosphereComponent* Atmosphere = It->FindComponentByClass<USkyAtmosphereComponent>())
			{
				UE_LOG(LogIronveilContent, Display, TEXT("Lighting|atmosphere mie %.3f|rayleigh %.3f|sky luminance %s"), Atmosphere->MieScatteringScale, Atmosphere->RayleighScatteringScale,
					*Atmosphere->SkyLuminanceFactor.ToString());
				Atmosphere->SetMieScatteringScale(Atmosphere->MieScatteringScale * SkyHazeScale);
				Atmosphere->SetSkyLuminanceFactor(Air.Sky);
			}
			if (UExponentialHeightFogComponent* Fog = It->FindComponentByClass<UExponentialHeightFogComponent>())
			{
				UE_LOG(LogIronveilContent, Display, TEXT("Lighting|fog density %.4f|falloff %.3f|start %.0f|inscattering %s"), Fog->FogDensity, Fog->FogHeightFalloff,
					Fog->StartDistance, *Fog->FogInscatteringLuminance.ToString());
				Fog->SetFogInscatteringColor(Air.Haze);
				Fog->SetFogDensity(Fog->FogDensity * Air.FogScale);
				if (Air.FogFalloff >= 0.f)
				{
					Fog->SetFogHeightFalloff(Air.FogFalloff);
				}
				if (Air.FogStart >= 0.f)
				{
					Fog->SetStartDistance(Air.FogStart);
				}
			}
			if (USkyLightComponent* Fill = It->FindComponentByClass<USkyLightComponent>())
			{
				Fill->SetIntensity(Air.Fill);
			}
		}
		for (AActor* Actor : Doomed)
		{
			UE_LOG(LogIronveilContent, Display, TEXT("Lighting|volumetric clouds %s removed for the cloud dome"), *Actor->GetName());
			World.DestroyActor(Actor);
		}
		const auto PlaceSkyMesh = [&World](UStaticMesh* Mesh, const TCHAR* Label)
		{
			UStaticMeshComponent* Component = PlaceMesh(World, Mesh, FVector::ZeroVector, Label, TEXT("BengalDelta"), false)->GetStaticMeshComponent();
			Component->SetCastShadow(false);
			Component->bNeverDistanceCull = true;
			// Drawn before every other see-through surface (the water), which lies in front of it wherever they meet.
			Component->TranslucencySortPriority = -100;
		};
		if (Art.CloudDome)
		{
			PlaceSkyMesh(Art.CloudDome, TEXT("BD_CloudDome"));
		}
		if (Art.CloudBand)
		{
			PlaceSkyMesh(Art.CloudBand, TEXT("BD_CloudBand"));
		}
		if (Art.FarHills && Air.bFarShore)
		{
			PlaceSkyMesh(Art.FarHills, TEXT("BD_FarHills"));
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

	/** How far out a path's ribbon is drawn (cm): beyond it the terrain's own worn earth shows the path faintly. */
	constexpr float PathDrawDistance = 25000.f;

	/**
	 * The paths' ribbons: no collision (the terrain under them is what is walked), no shadow (they lie on the ground), and
	 * drawn only out to PathDrawDistance, so a phone pays for the few near the player and the coarser terrain far off
	 * never flickers through them.
	 */
	void PlacePaths(UWorld& World, const TArray<IronveilMapTerrain::FTile>& Paths, const TCHAR* Label, const TCHAR* Folder)
	{
		for (int32 Index = 0; Index < Paths.Num(); ++Index)
		{
			UStaticMeshComponent* Component = PlaceMesh(World, Paths[Index].Mesh, Paths[Index].Location, FString::Printf(TEXT("%s_%02d"), Label, Index), Folder, false)
				->GetStaticMeshComponent();
			Component->SetCastShadow(false);
			Component->LDMaxDrawDistance = PathDrawDistance;
		}
	}

	/** One water surface over the whole map and out to the horizon, at the water level. */
	UStaticMesh* BuildWaterPlane(UMaterialInterface* Material)
	{
		// Out past the far shore's hills (SM_BD_FarHills), so their feet stand in it from every height.
		constexpr float Half = 1200000.f;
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

	/**
	 * The sea bed out past the heightfield, a metre under its deepest (so the heightfield always lies over it), under the
	 * whole water plane: the open sea reads as deep water to the horizon, with no edge where the heightfield ends. The
	 * terrain's own material, with the deep sea's sand weight, so the two match where they meet.
	 */
	UStaticMesh* BuildSeaBed(UMaterialInterface* Material)
	{
		constexpr float Half = 1200000.f;
		constexpr float Depth = -900.f;
		constexpr int32 Cells = 16;
		const FLinearColor DeepSand(0.f, 1.f, 0.f, 0.f);
		FIronveilMeshBuilder Mesh;
		TArray<int32> Indices;
		for (int32 Y = 0; Y <= Cells; ++Y)
		{
			for (int32 X = 0; X <= Cells; ++X)
			{
				Indices.Add(Mesh.AddVertex(FVector3f(-Half + 2.f * Half * X / Cells, -Half + 2.f * Half * Y / Cells, Depth), FVector3f::UpVector, DeepSand));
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
		return IronveilMeshAssets::SaveStaticMesh(IronveilMapArt::ArtRoot / TEXT("SM_BD_SeaBed"), { &Mesh }, { 1.f }, { Material }, EIronveilMeshCollision::None);
	}

	void BuildMapNavigation(UWorld& World)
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

	/** The height (cm) of the lobby's sea, below its beach. */
	constexpr float LobbyWaterLevel = -45.f;

	/**
	 * L_Lobby, the main menu's scene: a round wooden stage on a beach at golden hour, palms, umbrellas and a boat on
	 * the sand, the sea behind. Target points tagged LobbyHero and LobbyCamera tell AFrontendHUD where to stand the
	 * hero and the camera.
	 */
	bool BuildLobby(const IronveilMapArt::FLibrary& Art, const FIronveilMapGeography& Geography, UStaticMesh* Water)
	{
		// The ground: flat sand round the stage, grass behind it, shelving into the sea in front of the camera's view.
		FIronveilMeshBuilder Ground(1);
		constexpr int32 Cells = 64;
		const FVector2D Min(-6000.f, -6000.f);
		const FVector2D Max(3000.f, 6000.f);
		TArray<int32> Indices;
		auto HeightAt = [](float X, float Y)
		{
			const float Beach = X < -1600.f ? (X + 1600.f) * 0.07f : 0.f;
			const float Rise = X > 900.f ? (X - 900.f) * 0.05f : 0.f;
			return FMath::Max(Beach, -400.f) + Rise + 4.f * FMath::Sin(X * 0.004f + Y * 0.003f);
		};
		for (int32 IY = 0; IY <= Cells; ++IY)
		{
			for (int32 IX = 0; IX <= Cells; ++IX)
			{
				const float X = FMath::Lerp(Min.X, Max.X, static_cast<float>(IX) / Cells);
				const float Y = FMath::Lerp(Min.Y, Max.Y, static_cast<float>(IY) / Cells);
				const float Sand = FMath::Clamp((1400.f - X) / 900.f, 0.f, 1.f);
				const float DX = HeightAt(X + 50.f, Y) - HeightAt(X - 50.f, Y);
				const float DY = HeightAt(X, Y + 50.f) - HeightAt(X, Y - 50.f);
				Indices.Add(Ground.AddVertex(FVector3f(X, Y, HeightAt(X, Y)), FVector3f(-DX / 100.f, -DY / 100.f, 1.f), FLinearColor(0.f, Sand, 0.f, 0.f)));
			}
		}
		for (int32 IY = 0; IY < Cells; ++IY)
		{
			for (int32 IX = 0; IX < Cells; ++IX)
			{
				const int32 Row = Cells + 1;
				Ground.AddQuad(0, Indices[IY * Row + IX], Indices[IY * Row + IX + 1], Indices[(IY + 1) * Row + IX + 1], Indices[(IY + 1) * Row + IX], FVector3f::UpVector);
			}
		}
		// The lobby's water lies below the map's, so its ground takes its wet band from there.
		UMaterialInterface* GroundLook = IronveilMapArt::MakeTerrainInstance(Art.Terrain, TEXT("MI_BD_LobbyTerrain"), LobbyWaterLevel);
		UStaticMesh* GroundMesh = GroundLook ? IronveilMeshAssets::SaveStaticMesh(TEXT("/Game/Maps/BengalDelta/Lobby/SM_BD_LobbyGround"), { &Ground }, { 1.f }, { GroundLook },
			EIronveilMeshCollision::None) : nullptr;
		UWorld* Lobby = GroundMesh ? CopyTemplateWorld(LobbyPackage) : nullptr;
		if (!Lobby)
		{
			return false;
		}

		FIronveilMapMarks Marks;
		FIronveilMapKit Kit(Geography, Art, Marks);
		// The stage: a round deck with a metal rim and steps, crates and sandbags either side.
		Kit.Cylinder(EMapSurface::Wood, FVector(0.f, 0.f, 15.f), 560.f, 30.f, FQuat::Identity, EMapCollision::None, EMapCull::Never);
		Kit.Cylinder(EMapSurface::Metal, FVector(0.f, 0.f, 4.f), 600.f, 12.f, FQuat::Identity, EMapCollision::None, EMapCull::Never);
		Kit.Box(EMapSurface::WoodDark, FVector(330.f, 0.f, 7.f), FVector(80.f, 220.f, 14.f), FQuat::Identity, EMapCollision::None, EMapCull::Never);
		for (const FVector& Crate : { FVector(-120.f, 380.f, 45.f), FVector(-60.f, 470.f, 45.f), FVector(-100.f, 420.f, 135.f) })
		{
			Kit.Box(EMapSurface::Wood, Crate, FVector(90.f), FQuat(FVector::UpVector, Crate.X * 0.01f), EMapCollision::None, EMapCull::Never);
		}
		for (int32 Bag = 0; Bag < 7; ++Bag)
		{
			const float Angle = FMath::DegreesToRadians(-120.f + Bag * 12.f);
			for (int32 Row = 0; Row < 2; ++Row)
			{
				Kit.Box(EMapSurface::Sandbag, FVector(FMath::Cos(Angle) * 470.f - 80.f, FMath::Sin(Angle) * 470.f, 15.f + Row * 30.f), FVector(70.f, 40.f, 30.f),
					FQuat(FVector::UpVector, Angle + PI * 0.5f), EMapCollision::None, EMapCull::Never);
			}
		}
		// Tall pines framing the stage (standing straight: the palms they replaced leaned), more along the beach, umbrellas
		// and loungers, a boat pulled up, rocks at the water.
		const FVector Palms[] = { { -500.f, 820.f, 0.f }, { -800.f, -900.f, 0.f }, { 250.f, 1250.f, 0.f }, { 150.f, -1300.f, 0.f }, { -1400.f, 400.f, 0.f },
			{ -1250.f, -1700.f, 0.f }, { -900.f, 2100.f, 0.f }, { 600.f, -2400.f, 0.f }, { 800.f, 2600.f, 0.f }, { -1700.f, -500.f, 0.f } };
		for (int32 Index = 0; Index < UE_ARRAY_COUNT(Palms); ++Index)
		{
			Kit.Mesh(EMapMesh::Palm, FTransform(FRotator(0.f, Index * 47.f, 0.f), Palms[Index], FVector(0.95f + 0.05f * (Index % 4))), EMapCollision::None, EMapCull::Never);
		}
		for (const FVector& Spot : { FVector(-900.f, -250.f, 0.f), FVector(-1100.f, 1100.f, 0.f), FVector(-700.f, -1500.f, 0.f) })
		{
			Kit.Mesh(EMapMesh::Umbrella, FTransform(FRotator(3.f, Spot.Y * 0.1f, 0.f), Spot), EMapCollision::None, EMapCull::Never);
			const FMapFrame Lounger(Spot + FVector(0.f, 140.f, 0.f), 180.f);
			Kit.Box(Lounger, EMapSurface::PaintWhite, FVector(0.f, 0.f, 25.f), FVector(70.f, 170.f, 12.f), FQuat::Identity, EMapCollision::None, EMapCull::Never);
			Kit.Box(Lounger, EMapSurface::PaintWhite, FVector(0.f, 90.f, 60.f), FVector(70.f, 60.f, 12.f), FQuat(FVector::ForwardVector, -0.9f), EMapCollision::None, EMapCull::Never);
		}
		{
			const FMapFrame Boat(FVector(-1750.f, 900.f, -20.f), 70.f);
			Kit.Box(Boat, EMapSurface::CanvasBlue, FVector(0.f, 0.f, 50.f), FVector(900.f, 200.f, 100.f), FQuat(FVector::ForwardVector, 0.1f), EMapCollision::None, EMapCull::Never);
			Kit.Box(Boat, EMapSurface::CanvasBlue, FVector(480.f, 0.f, 90.f), FVector(200.f, 120.f, 60.f), FQuat(FVector::RightVector, -0.4f), EMapCollision::None, EMapCull::Never);
			Kit.Box(Boat, EMapSurface::WoodDark, FVector(0.f, 0.f, 106.f), FVector(860.f, 170.f, 8.f), FQuat::Identity, EMapCollision::None, EMapCull::Never);
		}
		for (int32 Rock = 0; Rock < 6; ++Rock)
		{
			Kit.Mesh(EMapMesh::Rock, FTransform(FRotator(0.f, Rock * 61.f, 0.f), FVector(-2000.f - Rock * 120.f, -1400.f + Rock * 520.f, -60.f), FVector(1.2f + 0.3f * (Rock % 3))),
				EMapCollision::None, EMapCull::Never);
		}
		// Behind the camera's view: bushes, seen in the reflection and the edges of wide screens.
		for (const FVector& Spot : { FVector(900.f, 900.f, 0.f), FVector(1100.f, -700.f, 0.f), FVector(-300.f, 1700.f, 0.f), FVector(-250.f, -2000.f, 0.f) })
		{
			Kit.Mesh(EMapMesh::Bush2, FTransform(FRotator(0.f, Spot.X, 0.f), Spot), EMapCollision::None, EMapCull::Never);
		}
		for (int32 Tree = 0; Tree < 8; ++Tree)
		{
			Kit.Mesh(Tree % 2 ? EMapMesh::TreeBroad : EMapMesh::TreeRain, FTransform(FRotator(0.f, Tree * 40.f, 0.f), FVector(2200.f + (Tree % 3) * 300.f, -3200.f + Tree * 900.f, 60.f)),
				EMapCollision::None, EMapCull::Never);
		}

		{
			UWorld::InitializationValues WorldValues;
			WorldValues.RequiresHitProxies(false);
			WorldValues.ShouldSimulatePhysics(false);
			WorldValues.EnableTraceCollision(false);
			WorldValues.CreateNavigation(false);
			WorldValues.CreateAISystem(false);
			WorldValues.AllowAudioPlayback(false);
			WorldValues.CreatePhysicsScene(true);
			FScopedEditorWorld EditorWorld(Lobby, WorldValues);
			UWorld& World = *EditorWorld.GetWorld();
			// Golden hour from behind the camera's left: the hero lit from the front, long shadows toward the sea.
			PrepareTemplate(World, FRotator(-27.f, 205.f, 0.f));
			PlaceMesh(World, GroundMesh, FVector::ZeroVector, TEXT("BD_LobbyGround"), TEXT("Lobby"), false);
			AStaticMeshActor* WaterActor = PlaceMesh(World, Water, FVector(0.f, 0.f, LobbyWaterLevel), TEXT("BD_LobbyWater"), TEXT("Lobby"), false);
			WaterActor->GetStaticMeshComponent()->SetCastShadow(false);
			Kit.Place(World);

			FActorSpawnParameters Parameters;
			Parameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			// The hero on the stage, turned a little toward the menu card; the camera in front, framing them left of centre.
			ATargetPoint* Hero = World.SpawnActor<ATargetPoint>(ATargetPoint::StaticClass(), FTransform(FRotator(0.f, -34.f, 0.f), FVector(0.f, 0.f, 30.f)), Parameters);
			Hero->Tags.Add(TEXT("LobbyHero"));
			Hero->SetActorLabel(TEXT("LobbyHero"));
			const FVector CameraLocation(600.f, -70.f, 170.f);
			const FVector LookAt(0.f, -120.f, 105.f);
			ATargetPoint* Camera = World.SpawnActor<ATargetPoint>(ATargetPoint::StaticClass(), FTransform((LookAt - CameraLocation).Rotation(), CameraLocation), Parameters);
			Camera->Tags.Add(TEXT("LobbyCamera"));
			Camera->SetActorLabel(TEXT("LobbyCamera"));
			if (!IronveilEditorAssets::SaveAsset(&World))
			{
				return false;
			}
		}
		UE_LOG(LogIronveilContent, Display, TEXT("Lobby: %d instances."), Kit.NumInstances());
		return true;
	}

	/** The middle of the palace's levelled ground, in map metres: the catalog's flat ground. */
	FVector2D HouseCatalogOrigin()
	{
		return IronveilMapLayout::PalaceCenter;
	}

	/**
	 * Design Index's spot: rows of six 40 m apart, facing south; the manor behind the middle, all on the catalog's own flat
	 * ground at the palace's height.
	 */
	FVector2D HouseCatalogSpot(int32 Index)
	{
		if (Index >= static_cast<int32>(EHouseDesign::Manor))
		{
			return HouseCatalogOrigin() + FVector2D(0.0, 55.0);
		}
		return HouseCatalogOrigin() + FVector2D(-85.0 + (Index % 6) * 34.0, Index < 6 ? -20.0 : 20.0);
	}

	/** How far south of the catalog's origin the row of plants stands (map metres). */
	constexpr double PlantRowY = -52.0;

	/**
	 * Every tree, mangrove and shrub in one row south of the houses, each clear of the next, on the
	 * catalog's own ground (each mangrove over its roots): for pictures from near, middle and gameplay distances. Logs
	 * where each stands.
	 */
	void AddPlantRow(FIronveilMapKit& Kit, const FVector2D& Origin, float GroundHeight)
	{
		struct FPlant { EMapMesh Kind; const TCHAR* Name; };
		const FPlant Plants[] = {
			{ EMapMesh::TreeRain, TEXT("great spreading tree") }, { EMapMesh::Banyan, TEXT("giant spreading tree") },
			{ EMapMesh::TreeBroad, TEXT("upright tree") }, { EMapMesh::Pine, TEXT("pine") },
			{ EMapMesh::Birch2, TEXT("slim pale tree") }, { EMapMesh::Thorn2, TEXT("small bushy tree") }, { EMapMesh::Mangrove, TEXT("mangrove") },
			{ EMapMesh::Mangrove2, TEXT("two-stemmed mangrove") }, { EMapMesh::Fir, TEXT("fir") }, { EMapMesh::TallPine, TEXT("tall pine") },
			{ EMapMesh::Snag, TEXT("dead snag") }, { EMapMesh::Bush, TEXT("low shrub") }, { EMapMesh::Bush2, TEXT("tall shrub") } };
		constexpr double Gap = 3.0;
		double Total = 0.0;
		for (const FPlant& Plant : Plants)
		{
			Total += 2.0 * IronveilMapFoliage::CrownRadius(Plant.Kind) + Gap;
		}
		double X = -Total * 0.5;
		for (const FPlant& Plant : Plants)
		{
			const double Radius = IronveilMapFoliage::CrownRadius(Plant.Kind);
			X += Radius + Gap * 0.5;
			const FVector2D World = FIronveilMapGeography::ToWorld2D(Origin + FVector2D(X, PlantRowY));
			const bool bSolid = Plant.Kind != EMapMesh::Bush && Plant.Kind != EMapMesh::Bush2;
			Kit.Mesh(Plant.Kind, FTransform(FRotator::ZeroRotator, FVector(World, GroundHeight - 15.f)), bSolid ? EMapCollision::Block : EMapCollision::None,
				bSolid ? EMapCull::Tree : EMapCull::Small, nullptr, bSolid);
			if (Plant.Kind == EMapMesh::Mangrove || Plant.Kind == EMapMesh::Mangrove2)
			{
				Kit.Mesh(EMapMesh::MangroveRoots, FTransform(FRotator::ZeroRotator, FVector(World, GroundHeight)), EMapCollision::None, EMapCull::Small, nullptr, false);
			}
			UE_LOG(LogIronveilContent, Display, TEXT("Plant row: %s at world (%.0f, %.0f, %.0f), crown %.1f m."), Plant.Name, World.X, World.Y, GroundHeight, Radius);
			X += Radius + Gap * 0.5;
		}
	}

	/**
	 * L_HouseCatalog: the house designs in two rows of six, 40 m apart, on flat ground at the palace's height, the manor
	 * alone behind them, and a row of every plant south of them. For pictures with ironveil.ViewFrom.
	 */
	bool BuildHouseCatalog(const IronveilMapArt::FLibrary& Art, const FIronveilMapGeography& Geography)
	{
		UWorld* Catalog = CopyTemplateWorld(HouseCatalogPackage);
		if (!Catalog)
		{
			return false;
		}
		const FVector2D Origin = HouseCatalogOrigin();
		const float GroundHeight = Geography.HeightAt(Origin);
		// Flat ground for every design, at the palace's height (the land round the palace now rises and falls), so each
		// house, its floors and its walk routes stand on the catalog's own level ground.
		FIronveilMapGeography::FFlatGround FlatGround;
		FlatGround.Height = GroundHeight;
		const FIronveilMapGeography Flat(FlatGround);
		FIronveilMapMarks Marks;
		FIronveilMapKit Kit(Flat, Art, Marks);
		// World X runs along the map's metres Y and world Y along its X: 210 m north-south (to well south of the plant
		// row, for pictures from its far side) by 320 m east-west.
		Kit.Box(EMapSurface::Earth, FVector(FIronveilMapGeography::ToWorld2D(Origin + FVector2D(0.0, 5.0)), GroundHeight - 30.f), FVector(21000.f, 32000.f, 60.f),
			FQuat::Identity, EMapCollision::Block, EMapCull::Never);
		for (int32 Index = 0; Index < static_cast<int32>(EHouseDesign::Manor); ++Index)
		{
			IronveilMapHouses::Build(Kit, static_cast<EHouseDesign>(Index), HouseCatalogSpot(Index), -90.f, ELootTier::Basic, 9000 + Index * 7);
		}
		IronveilMapHouses::Build(Kit, EHouseDesign::Manor, HouseCatalogSpot(static_cast<int32>(EHouseDesign::Manor)), -90.f, ELootTier::Best, 9100);
		AddPlantRow(Kit, Origin, GroundHeight);
		{
			UWorld::InitializationValues WorldValues;
			WorldValues.RequiresHitProxies(false);
			WorldValues.ShouldSimulatePhysics(false);
			WorldValues.EnableTraceCollision(false);
			WorldValues.CreateNavigation(false);
			WorldValues.CreateAISystem(false);
			WorldValues.AllowAudioPlayback(false);
			WorldValues.CreatePhysicsScene(true);
			FScopedEditorWorld EditorWorld(Catalog, WorldValues);
			UWorld& World = *EditorWorld.GetWorld();
			PrepareTemplate(World, MapSunRotation);
			Kit.Place(World);
			FActorSpawnParameters Parameters;
			Parameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			const FVector2D Spawn = FIronveilMapGeography::ToWorld2D(Origin + FVector2D(0.0, -30.0));
			World.SpawnActor<APlayerStart>(APlayerStart::StaticClass(), FTransform(FRotator(0.f, 0.f, 0.f), FVector(Spawn.X, Spawn.Y, GroundHeight + 120.f)), Parameters);
			// The designs' ways in and up, for the walk check (ironveil.WalkRoutes) on this level.
			AIronveilMapInfo* Info = World.SpawnActor<AIronveilMapInfo>(AIronveilMapInfo::StaticClass(), FTransform::Identity, Parameters);
			Info->MapName = FText::FromString(TEXT("House Catalog"));
			Info->WorldMin = FIronveilMapGeography::ToWorld2D(FVector2D(0.0, 0.0));
			Info->WorldSize = static_cast<float>(FIronveilMapGeography::MapSize * 100.0);
			Info->WalkRoutes = Kit.GetRoutes();
			if (!IronveilEditorAssets::SaveAsset(&World))
			{
				return false;
			}
		}
		UE_LOG(LogIronveilContent, Display, TEXT("House catalog: %d designs, %d instances."), static_cast<int32>(EHouseDesign::Count), Kit.NumInstances());
		return true;
	}

	/**
	 * L_AssetShowcase: every reusable object the map is built from, in rows by kind on flat ground (IronveilMapShowcase),
	 * the roads and their junctions south of them, a patch of each ground cover. For reviewing an object without
	 * crossing the map: the same builders make it here and there.
	 */
	bool BuildShowcase(const IronveilMapArt::FLibrary& Art)
	{
		const FIronveilShowcaseList Items = IronveilMapShowcase::Items();
		const IronveilMapShowcase::FPlan Plan = IronveilMapShowcase::Lay(Items);
		const FIronveilMapGeography Ground(Plan.Ground);
		FIronveilMapMarks Marks;
		FIronveilMapKit Kit(Ground, Art, Marks);
		IronveilMapShowcase::Build(Kit, Plan, Items);
		TArray<IronveilMapTerrain::FTile> Roads;
		bool bOk = IronveilMapPlaces::BuildRoadMeshes(Ground, Art.Road, Art.LocalRoad, Art.DirtRoad, Roads, TEXT("/Game/Maps/Dev/Showcase/SM_SC_Road_"));
		TArray<IronveilMapTerrain::FTile> Paths;
		bOk &= IronveilMapTerrain::BuildPathMeshes(Ground, Art.Path, Paths, TEXT("/Game/Maps/Dev/Showcase/SM_SC_Path_"));
		FAssetCompilingManager::Get().FinishAllCompilation();
		UWorld* Showcase = CopyTemplateWorld(ShowcasePackage);
		if (!Showcase || !bOk)
		{
			return false;
		}
		UWorld::InitializationValues WorldValues;
		WorldValues.RequiresHitProxies(false);
		WorldValues.ShouldSimulatePhysics(false);
		WorldValues.EnableTraceCollision(false);
		WorldValues.CreateNavigation(false);
		WorldValues.CreateAISystem(false);
		WorldValues.AllowAudioPlayback(false);
		WorldValues.CreatePhysicsScene(true);
		FScopedEditorWorld EditorWorld(Showcase, WorldValues);
		UWorld& World = *EditorWorld.GetWorld();
		PrepareTemplate(World, MapSunRotation);
		for (int32 Index = 0; Index < Roads.Num(); ++Index)
		{
			PlaceMesh(World, Roads[Index].Mesh, Roads[Index].Location, FString::Printf(TEXT("SC_Road_%02d"), Index), TEXT("Showcase/Roads"), true);
		}
		PlacePaths(World, Paths, TEXT("SC_Path"), TEXT("Showcase/Paths"));
		Kit.Place(World);
		for (int32 Cover = 0; Cover < Plan.CoverPatches.Num() && Cover < Art.GroundCover.Num(); ++Cover)
		{
			for (int32 Clump = 0; Clump < Plan.CoverPatches[Cover].Num(); ++Clump)
			{
				AStaticMeshActor* Actor = PlaceMesh(World, Art.GroundCover[Cover], Ground.GroundAt(Plan.CoverPatches[Cover][Clump]), FString::Printf(TEXT("SC_Cover_%d_%02d"), Cover, Clump),
					TEXT("Showcase/GroundCover"), false);
				Actor->GetStaticMeshComponent()->SetCastShadow(false);
			}
		}
		FActorSpawnParameters Parameters;
		Parameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		// The player starts at the west end of the first row's walk, looking along it (world yaw 90 is map east).
		World.SpawnActor<APlayerStart>(APlayerStart::StaticClass(), FTransform(FRotator(0.f, 90.f, 0.f), Ground.GroundAt(Plan.Spawn, 120.f)), Parameters);
		AIronveilMapInfo* Info = World.SpawnActor<AIronveilMapInfo>(AIronveilMapInfo::StaticClass(), FTransform::Identity, Parameters);
		Info->MapName = FText::FromString(TEXT("Asset Showcase"));
		Info->WorldMin = FIronveilMapGeography::ToWorld2D(Plan.Bounds.Min);
		Info->WorldSize = static_cast<float>(FMath::Max(Plan.Bounds.GetSize().X, Plan.Bounds.GetSize().Y) * 100.0);
		// Every object's ways in and up, for the walk check (ironveil.WalkRoutes) on this level.
		Info->WalkRoutes = Kit.GetRoutes();
		PlacePostProcess(World);
		PlaceSky(World, Art);
		return IronveilEditorAssets::SaveAsset(&World);
	}

	/**
	 * L_BrackenfordLobby, the main menu's scene: the hero on the country road west of the junction, the camera looking
	 * east past them along the road, so the shop, the bus shelter and the wooded hills stand behind and the low sun
	 * comes over the camera's right shoulder. Target points tagged LobbyHero and LobbyCamera tell AFrontendHUD where.
	 */
	bool BuildSliceLobby(const FIronveilMapGeography& Ground, TFunctionRef<void(UWorld&)> Furnish)
	{
		UWorld* Lobby = CopyTemplateWorld(SliceLobbyPackage);
		if (!Lobby)
		{
			return false;
		}
		UWorld::InitializationValues WorldValues;
		WorldValues.RequiresHitProxies(false);
		WorldValues.ShouldSimulatePhysics(false);
		WorldValues.EnableTraceCollision(false);
		WorldValues.CreateNavigation(false);
		WorldValues.CreateAISystem(false);
		WorldValues.AllowAudioPlayback(false);
		WorldValues.CreatePhysicsScene(true);
		FScopedEditorWorld EditorWorld(Lobby, WorldValues);
		UWorld& World = *EditorWorld.GetWorld();
		Furnish(World);

		// Map metres; the lobby's camera keeps its own distance along the line between the two.
		const FVector2D HeroSpot(715.0, 711.5);
		const FVector2D CameraSpot(710.0, 711.0);
		FActorSpawnParameters Parameters;
		Parameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		for (const TPair<const TCHAR*, FVector2D>& Point : { TPair<const TCHAR*, FVector2D>(TEXT("LobbyHero"), HeroSpot), TPair<const TCHAR*, FVector2D>(TEXT("LobbyCamera"), CameraSpot) })
		{
			ATargetPoint* Target = World.SpawnActor<ATargetPoint>(ATargetPoint::StaticClass(), FTransform(Ground.GroundAt(Point.Value, 0.f)), Parameters);
			Target->Tags.Add(Point.Key);
			Target->SetActorLabel(Point.Key);
		}
		return IronveilEditorAssets::SaveAsset(&World);
	}

	/** The navigation mesh over a small map's players' land, from under its lowest ground to over the tallest thing on it (world cm). */
	void AddNavigation(UWorld& World, const FBox2D& Playable, double Low, double High, const TCHAR* Label)
	{
		FActorSpawnParameters Parameters;
		Parameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		// World X is map north, world Y map east.
		const FVector2D Middle = FIronveilMapGeography::ToWorld2D(Playable.GetCenter());
		ANavMeshBoundsVolume* Bounds = World.SpawnActor<ANavMeshBoundsVolume>(ANavMeshBoundsVolume::StaticClass(), FTransform(FVector(Middle, (Low + High) * 0.5)), Parameters);
		UCubeBuilder* Builder = NewObject<UCubeBuilder>();
		Builder->X = static_cast<float>(Playable.GetSize().Y * 100.0);
		Builder->Y = static_cast<float>(Playable.GetSize().X * 100.0);
		Builder->Z = static_cast<float>(High - Low);
		UActorFactory::CreateBrushForVolumeActor(Bounds, Builder);
		Bounds->SetActorLabel(Label);
		BuildMapNavigation(World);
	}

	/** Whether one gets to the bunker from a place: before its gate, into its hall by the small doors and over its crest; and that nobody is sent into its hollows. */
	void CheckBunkerNavigation(UWorld& World, const FIronveilMapGeography& Ground, const IronveilMapBunker::FSite& Bunker, const FVector& From)
	{
		auto OnFloor = [&Bunker](const FVector2D& Local) { return FVector(FIronveilMapGeography::ToWorld2D(Bunker.ToMap(Local)), Bunker.Level + 50.0); };
		const TPair<const TCHAR*, FVector> Goals[] = { { TEXT("the apron"), OnFloor(FVector2D(40.0, -6.0)) }, { TEXT("the hall"), OnFloor(FVector2D(-12.0, 9.0)) },
			{ TEXT("the crest"), Ground.GroundAt(Bunker.ToMap(FVector2D(-18.6, -3.0)), 50.f) } };
		for (const TPair<const TCHAR*, FVector>& Goal : Goals)
		{
			const UNavigationPath* Path = UNavigationSystemV1::FindPathToLocationSynchronously(&World, From, Goal.Value);
			const bool bFound = Path && Path->IsValid() && !Path->IsPartial();
			UE_LOG(LogIronveilContent, Display, TEXT("Navigation %s, %s: %s (%.0f m)."), Bunker.Name, Goal.Key, bFound ? TEXT("ok") : TEXT("NO PATH"), Path ? Path->GetPathLength() / 100.f : 0.f);
		}
		// Under the hall's floor, and over its roof.
		const UNavigationSystemV1* const Navigation = UNavigationSystemV1::GetCurrent(&World);
		for (const double Height : { -200.0, 1130.0 })
		{
			const FVector Hollow(FIronveilMapGeography::ToWorld2D(Bunker.ToMap(FVector2D(-18.0, 0.0))), Bunker.Level + Height);
			FNavLocation Found;
			const bool bOpen = Navigation && Navigation->ProjectPointToNavigation(Hollow, Found, FVector(100.0));
			UE_LOG(LogIronveilContent, Display, TEXT("Navigation %s, the hollow %.0f m over its floor: %s."), Bunker.Name, Height / 100.0, bOpen ? TEXT("OPEN") : TEXT("ok"));
		}
	}

	/**
	 * L_Brackenford: the vertical slice (IronveilMapSlice), a small map of its own on the same builders as the island:
	 * its relief and roads as the geography, 3 by 3 terrain tiles played on in the middle of a backdrop of hills, the
	 * buildings, fences, trees and ground cover, the walk routes and the navigation.
	 */
	bool BuildSlice(const IronveilMapArt::FLibrary& Art, bool bNavigation)
	{
		const double Start = FPlatformTime::Seconds();
		const FIronveilMapGeography Ground(IronveilMapSlice::Ground());
		const FBox2D Playable = IronveilMapSlice::PlayableArea();
		const FBox2D Square = IronveilMapSlice::PaintedSquare();
		// The place first, so the ground's texture knows where its trees stand.
		FIronveilMapMarks Marks;
		FIronveilMapKit Kit(Ground, Art, Marks);
		IronveilMapSlice::Build(Kit);
		// The wear over the painted square in a texture (about 15 cm a texel), finer than the terrain's grid can draw it, and over the
		// country round it in a coarser one: its fields' edges, gates and wheel marks, 44 cm a texel.
		// Under a grown tree (slice review 10, 2026-12-22: trunks stood on an even floor, lone trees on clean lawn): its
		// foot in its own shade and damp, a third darker within 1.5-2.5 m of the trunk, and its leaves fallen out to the
		// crown's edge, thinning there, and kept out of the woods' glades as the floor's own litter is (vegetation review
		// 11: the leaves under the crowns laid the glades over again; on the lawns it bites the odd ragged piece out of a
		// tree's ring).
		// And the dark foot of what stands heavily in a building's shade (gate 3, 2026-12-25: the shop's lorry seemed to hover):
		// soft, reaching half a metre past it, in the ground's own light, so it costs nothing drawn.
		// And under the old hedges' shrubs and stones their shade and what they have shed: on clean turf they looked, on the way
		// down, like leaves let fall in a line (drop review 2, 2026-12-27).
		const FVector SunWay = MapSunRotation.Vector();
		const TArray<FIronveilMapKit::FStructureFootprint> Heavy = Kit.HeavyInShade(-FVector2D(SunWay.Y, SunWay.X).GetSafeNormal());
		UE_LOG(LogIronveilContent, Display, TEXT("Brackenford: a dark foot under %d things in the buildings' shade."), Heavy.Num());
		auto UnderTrees = [&Ground, &Kit, &Heavy](const FVector2D& Metres)
		{
			double Foot = 0.0;
			for (const FIronveilMapKit::FStructureFootprint& Thing : Heavy)
			{
				const FVector2D Offset = Metres - Thing.Center;
				if (Offset.SizeSquared() < FMath::Square(Thing.HalfSize.Size() + 0.5))
				{
					const FVector2D Past(FMath::Abs(FVector2D::DotProduct(Offset, Thing.AxisX)) - Thing.HalfSize.X, FMath::Abs(FVector2D::CrossProduct(Thing.AxisX, Offset)) - Thing.HalfSize.Y);
					const double Outside = FVector2D(FMath::Max(Past.X, 0.0), FMath::Max(Past.Y, 0.0)).Size() + FMath::Min(FMath::Max(Past.X, Past.Y), 0.0);
					Foot = FMath::Max(Foot, 1.0 - FMath::SmoothStep(-0.2, 0.5, Outside));
				}
			}
			// What every tree over the place drops, not the nearest alone: half way to a smaller neighbour a big crown's litter ended in
			// a ruled line, and between two of them in a square corner (vegetation review, round 6, 2026-12-27).
			double Fallen = 0.0;
			double Trunk = 0.0;
			Kit.EachTreeNear(Metres, 12.0, [&](double Away, double Crown, EMapMesh Kind)
			{
				Trunk = FMath::Max(Trunk, 1.0 - FMath::SmoothStep(0.3, FMath::Clamp(Crown * 0.5, 1.5, 2.5), Away));
				// A dead snag has no leaves to drop.
				if (Crown > 0.0 && Kind != EMapMesh::Snag && Kind != EMapMesh::Snag2)
				{
					Fallen = FMath::Max(Fallen, 1.0 - FMath::SmoothStep(Crown * 0.5, Crown * 1.1, Away));
				}
			});
			Fallen *= 0.72 * (1.0 - 0.85 * IronveilMapSlice::Glade(Metres));
			const double Hedge = Kit.DarkFootAt(Metres);
			const double Light = (1.0 - 0.35 * Trunk) * (1.0 - 0.5 * Foot) * (1.0 - 0.4 * Hedge) * FMath::Lerp(IronveilMapSlice::GroundLight(Metres), 1.0, Ground.SettledAt(Metres));
			return FVector2D(Light, FMath::Max(Fallen, 0.6 * Hedge));
		};
		UTexture2D* GroundDetail = IronveilMapTerrain::BuildGroundDetail(Ground, Square, 1024, TEXT("/Game/Maps/Slice/T_Brackenford_Ground"), UnderTrees);
		const FBox2D Country = IronveilMapSlice::CountryArea();
		UTexture2D* GroundWide = IronveilMapTerrain::BuildGroundDetail(Ground, Country, 1024, TEXT("/Game/Maps/Slice/T_Brackenford_GroundWide"), UnderTrees);
		UMaterialInterface* TerrainLook = IronveilMapArt::MakeGroundDetailInstance(Art.TerrainDetail, GroundDetail, Square, GroundWide, Country, TEXT("/Game/Maps/Slice/MI_Brackenford_Terrain"));
		TArray<IronveilMapTerrain::FTile> Tiles;
		bool bOk = TerrainLook && IronveilMapTerrain::BuildTiles(Ground, TerrainLook, Tiles, TEXT("/Game/Maps/Slice/Terrain"), &Playable);
		TArray<IronveilMapTerrain::FTile> Roads;
		bOk &= IronveilMapPlaces::BuildRoadMeshes(Ground, Art.Road, Art.LocalRoad, Art.DirtRoad, Roads, TEXT("/Game/Maps/Slice/Roads/SM_SL_Road_"));
		TArray<IronveilMapTerrain::FTile> Paths;
		bOk &= IronveilMapTerrain::BuildPathMeshes(Ground, Art.Path, Paths, TEXT("/Game/Maps/Slice/Roads/SM_SL_Path_"));
		const FBox2D Pictured = IronveilMapSlice::PictureSquare();
		UTexture2D* Picture = IronveilMapPicture::Build(Ground, Marks, 2048, &Pictured, TEXT("/Game/Maps/Slice/T_Brackenford_Map"),
			FPaths::ProjectDir() / TEXT("Local/Sources/Slice/map_photo.png"));
		bOk &= Picture != nullptr;
		// Only now: the bunker's materials read the map's art, which has to be made and saved before they are loaded.
		const IronveilMapBunker::FSite& Bunker = IronveilMapSlice::Bunker();
		UStaticMesh* const Strip = IronveilMapBunker::BuildStrip(Ground, Bunker, TEXT("/Game/Maps/Slice/SM_BK_Strip"));
		bOk &= Strip != nullptr;
		bool bBunker = true;
		// The country round the square for the full map's edges, and the loading screen's wide view: both photographed in the
		// built map (Local/TestTools/map_photo.py).
		UTexture2D* WidePicture = IronveilMapPhotos::ImportFile(FPaths::ProjectDir() / TEXT("Local/Sources/Slice/map_photo_wide.png"), TEXT("T_Brackenford_MapWide"), 2048, IronveilMapPhotos::EUse::Screen);
		IronveilMapPhotos::ImportFile(FPaths::ProjectDir() / TEXT("Local/Sources/Slice/loading_photo.png"), TEXT("T_Brackenford_Loading"), 2400, IronveilMapPhotos::EUse::Screen);
		UE_LOG(LogIronveilContent, Display, TEXT("Brackenford: %d terrain tiles, %d roads, %d paths, %d instances, %d pickups (%.1f s)."), Tiles.Num(), Roads.Num(), Paths.Num(),
			Kit.NumInstances(), Kit.NumPickups(), FPlatformTime::Seconds() - Start);
		FAssetCompilingManager::Get().FinishAllCompilation();
		// All that is seen of the place, alike in the match's level and the lobby's.
		auto Furnish = [&](UWorld& World)
		{
			PrepareTemplate(World, MapSunRotation);
			for (int32 Index = 0; Index < Tiles.Num(); ++Index)
			{
				const IronveilMapTerrain::FTile& Tile = Tiles[Index];
				// No shadow: the ground lies under all else, and its slopes are shaded by the sun's own angle.
				PlaceMesh(World, Tile.Mesh, Tile.Location, FString::Printf(TEXT("SL_Terrain_%03d"), Index), TEXT("Brackenford/Terrain"), Tile.bPlayable)
					->GetStaticMeshComponent()->SetCastShadow(false);
			}
			for (int32 Index = 0; Index < Roads.Num(); ++Index)
			{
				PlaceMesh(World, Roads[Index].Mesh, Roads[Index].Location, FString::Printf(TEXT("SL_Road_%02d"), Index), TEXT("Brackenford/Roads"), true)
					->GetStaticMeshComponent()->SetCastShadow(false);
			}
			PlacePaths(World, Paths, TEXT("SL_Path"), TEXT("Brackenford/Paths"));
			Kit.Place(World);
			// In the lobby's level as well: both stand on the same land, which is sunk under its hill.
			bBunker &= IronveilMapBunker::Place(World, Bunker, TerrainLook, Strip, TEXT("Brackenford"));
			FActorSpawnParameters Parameters;
			Parameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			AIronveilGroundCover* GroundCover = World.SpawnActor<AIronveilGroundCover>(AIronveilGroundCover::StaticClass(), FTransform::Identity, Parameters);
			IronveilMapFoliage::BakeGroundCover(Kit, Art.GroundCover, *GroundCover, IronveilMapSlice::MeadowShare, IronveilMapSlice::TallShare);
			GroundCover->SetActorLabel(TEXT("SL_GroundCover"));
			GroundCover->SetFolderPath(TEXT("Brackenford"));
			// The slice's look under trial (review 2026-12-22): more haze past the map's own land (SliceFogStart), so the hills
			// fade into a pale distance, and a firmer grade. It reaches the island once the slice is approved.
			PlacePostProcess(World, SliceGrade());
			PlaceSky(World, Art, SliceAir());
		};
		bOk = bOk && BuildSliceLobby(Ground, Furnish);
		UWorld* Slice = bOk ? CopyTemplateWorld(SlicePackage) : nullptr;
		if (!Slice)
		{
			return false;
		}
		UWorld::InitializationValues WorldValues;
		WorldValues.RequiresHitProxies(false);
		WorldValues.ShouldSimulatePhysics(false);
		WorldValues.EnableTraceCollision(false);
		WorldValues.CreateNavigation(bNavigation);
		WorldValues.CreateAISystem(false);
		WorldValues.AllowAudioPlayback(false);
		WorldValues.CreatePhysicsScene(true);
		FScopedEditorWorld EditorWorld(Slice, WorldValues);
		UWorld& World = *EditorWorld.GetWorld();
		Furnish(World);

		FActorSpawnParameters Parameters;
		Parameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		World.SpawnActor<APlayerStart>(APlayerStart::StaticClass(), FTransform(FRotator(0.f, IronveilMapSlice::StartYaw(), 0.f), Ground.GroundAt(IronveilMapSlice::StartSpot(), 120.f)),
			Parameters);
		AIronveilMapInfo* Info = World.SpawnActor<AIronveilMapInfo>(AIronveilMapInfo::StaticClass(), FTransform::Identity, Parameters);
		Info->MapName = FText::FromString(TEXT("Brackenford"));
		Info->MapTexture = Picture;
		Info->WideMapTexture = WidePicture;
		Info->WideScale = 2.6f;
		Info->WorldMin = FIronveilMapGeography::ToWorld2D(Pictured.Min);
		Info->WorldSize = static_cast<float>(Pictured.GetSize().GetMax() * 100.0);
		Info->PlayBox = FBox2D(FIronveilMapGeography::ToWorld2D(Playable.Min), FIronveilMapGeography::ToWorld2D(Playable.Max));
		Info->Places = IronveilMapSlice::Places();
		Info->WalkRoutes = Kit.GetRoutes();
		Info->SetActorLabel(TEXT("SL_MapInfo"));

		if (bNavigation)
		{
			AddNavigation(World, Playable, -500.0, 5500.0, TEXT("SL_NavBounds"));
			// From the start along the country road to the field by the water tower, and into the farmhouse's yard.
			for (const FVector2D& To : { FVector2D(808.0, 770.0), FVector2D(733.0, 747.0) })
			{
				const UNavigationPath* Path = UNavigationSystemV1::FindPathToLocationSynchronously(&World, Ground.GroundAt(IronveilMapSlice::StartSpot(), 50.f), Ground.GroundAt(To, 50.f));
				const bool bFound = Path && Path->IsValid() && !Path->IsPartial();
				UE_LOG(LogIronveilContent, Display, TEXT("Navigation Brackenford to (%.0f, %.0f): %s (%.0f m)."), To.X, To.Y, bFound ? TEXT("ok") : TEXT("NO PATH"),
					Path ? Path->GetPathLength() / 100.f : 0.f);
				bOk &= bFound;
			}
			CheckBunkerNavigation(World, Ground, Bunker, Ground.GroundAt(IronveilMapSlice::StartSpot(), 50.f));
		}
		return bOk && bBunker && IronveilEditorAssets::SaveAsset(&World);
	}

	/**
	 * L_BunkerShowcase: the aircraft bunker a second time, by the same four calls, on a bare meadow of its own that falls out before the
	 * gate (IronveilMapBunkerShowcase). A match can be started on it as on Brackenford. No clumps of grass: those are baked for
	 * Brackenford's ground alone (IronveilMapGround::BakeCover).
	 */
	bool BuildBunkerShowcase(const IronveilMapArt::FLibrary& Art, bool bNavigation)
	{
		const FString Folder = TEXT("/Game/Maps/Dev/Bunker");
		const IronveilMapBunker::FSite& Bunker = IronveilMapBunkerShowcase::Bunker();
		const FBox2D Playable = IronveilMapBunkerShowcase::PlayableArea();
		const FBox2D Square = IronveilMapBunkerShowcase::PaintedSquare();
		const FBox2D Country = IronveilMapBunkerShowcase::CountryArea();
		const FIronveilMapGeography Ground(IronveilMapBunkerShowcase::Ground());
		FIronveilMapMarks Marks;
		FIronveilMapKit Kit(Ground, Art, Marks);
		IronveilMapBunker::Claim(Kit, Bunker);
		IronveilMapStripLand::Apron(Kit, Folder / TEXT("Buildings"), Bunker);

		UTexture2D* const GroundDetail = IronveilMapTerrain::BuildGroundDetail(Ground, Square, 1024, Folder / TEXT("T_BunkerShowcase_Ground"));
		UTexture2D* const GroundWide = IronveilMapTerrain::BuildGroundDetail(Ground, Country, 1024, Folder / TEXT("T_BunkerShowcase_GroundWide"));
		UMaterialInterface* const Land = IronveilMapArt::MakeGroundDetailInstance(Art.TerrainDetail, GroundDetail, Square, GroundWide, Country, Folder / TEXT("MI_BunkerShowcase_Terrain"));
		TArray<IronveilMapTerrain::FTile> Tiles;
		const bool bLand = Land && IronveilMapTerrain::BuildTiles(Ground, Land, Tiles, Folder / TEXT("Terrain"), &Playable);
		const FBox2D Pictured = Playable.ExpandBy(50.0);
		UTexture2D* const Picture = IronveilMapPicture::Build(Ground, Marks, 1024, &Pictured, Folder / TEXT("T_BunkerShowcase_Map"));
		// As on Brackenford after the map's art, which the bunker's materials read.
		UStaticMesh* const Strip = IronveilMapBunker::BuildStrip(Ground, Bunker, Folder / TEXT("SM_SC_Strip"));
		FAssetCompilingManager::Get().FinishAllCompilation();
		UWorld* const Showcase = bLand && Picture && Strip ? CopyTemplateWorld(BunkerShowcasePackage) : nullptr;
		if (!Showcase)
		{
			return false;
		}
		UWorld::InitializationValues WorldValues;
		WorldValues.RequiresHitProxies(false);
		WorldValues.ShouldSimulatePhysics(false);
		WorldValues.EnableTraceCollision(false);
		WorldValues.CreateNavigation(bNavigation);
		WorldValues.CreateAISystem(false);
		WorldValues.AllowAudioPlayback(false);
		WorldValues.CreatePhysicsScene(true);
		FScopedEditorWorld EditorWorld(Showcase, WorldValues);
		UWorld& World = *EditorWorld.GetWorld();
		PrepareTemplate(World, MapSunRotation);
		for (int32 Index = 0; Index < Tiles.Num(); ++Index)
		{
			const IronveilMapTerrain::FTile& Tile = Tiles[Index];
			PlaceMesh(World, Tile.Mesh, Tile.Location, FString::Printf(TEXT("SC_Terrain_%03d"), Index), TEXT("Bunker/Terrain"), Tile.bPlayable)->GetStaticMeshComponent()->SetCastShadow(false);
		}
		Kit.Place(World);
		const bool bBunker = IronveilMapBunker::Place(World, Bunker, Land, Strip, TEXT("Bunker"));
		PlacePostProcess(World, SliceGrade());
		PlaceSky(World, Art, SliceAir());

		// On the meadow to the left of the strip, looking at the gate.
		const FVector2D Start = Bunker.ToMap(FVector2D(95.0, -40.0));
		const FVector2D ToGate = FIronveilMapGeography::ToWorld2D(Bunker.Mouth) - FIronveilMapGeography::ToWorld2D(Start);
		FActorSpawnParameters Parameters;
		Parameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		World.SpawnActor<APlayerStart>(APlayerStart::StaticClass(), FTransform(FRotator(0.f, static_cast<float>(FMath::RadiansToDegrees(FMath::Atan2(ToGate.Y, ToGate.X))), 0.f), Ground.GroundAt(Start, 120.f)),
			Parameters);
		AIronveilMapInfo* const Info = World.SpawnActor<AIronveilMapInfo>(AIronveilMapInfo::StaticClass(), FTransform::Identity, Parameters);
		Info->MapName = FText::FromString(TEXT("Bunker Showcase"));
		Info->MapTexture = Picture;
		Info->WorldMin = FIronveilMapGeography::ToWorld2D(Pictured.Min);
		Info->WorldSize = static_cast<float>(Pictured.GetSize().GetMax() * 100.0);
		Info->PlayBox = FBox2D(FIronveilMapGeography::ToWorld2D(Playable.Min), FIronveilMapGeography::ToWorld2D(Playable.Max));
		Info->WalkRoutes = Kit.GetRoutes();
		if (bNavigation)
		{
			AddNavigation(World, Playable, Bunker.Level - 2000.0, Bunker.Level + 4000.0, TEXT("SC_NavBounds"));
			CheckBunkerNavigation(World, Ground, Bunker, Ground.GroundAt(Start, 50.f));
		}
		return bBunker && IronveilEditorAssets::SaveAsset(&World);
	}

	/** Everything goes that the template brings, its sun, sky, haze, floor and start: for a level streamed into another, whose light it stands in. */
	void EmptyTemplate(UWorld& World)
	{
		TArray<AActor*> Doomed;
		for (TActorIterator<AActor> It(&World); It; ++It)
		{
			// Every level has settings and a brush of its own.
			if (!It->IsA<AWorldSettings>() && !It->IsA<ABrush>())
			{
				Doomed.Add(*It);
			}
		}
		for (AActor* Actor : Doomed)
		{
			World.DestroyActor(Actor);
		}
		if (AWorldSettings* Settings = World.GetWorldSettings())
		{
			Settings->bForceNoPrecomputedLighting = true;
		}
	}

	bool CheckNavigation(UWorld& World, const FIronveilMapGeography& Geography)
	{
		struct FRoute { const TCHAR* Name; FVector2D From; FVector2D To; };
		using namespace IronveilMapLayout;
		const FRoute Routes[] = {
			{ TEXT("brick fields to old town"), On(BrickFields, { 520.0, 845.0 }), On(OldTown, { 1150.0, 1150.0 }) },
			{ TEXT("village to cantonment"), On(Village, { 262.0, 1205.0 }), On(Cantonment, { 450.0, 1300.0 }) },
			{ TEXT("old town to the port"), On(OldTown, { 1150.0, 1150.0 }), On(Port, { 1445.0, 330.0 }) },
			{ TEXT("the resort over the arch bridge to the palace"), ResortCenter + FVector2D(51.0, 30.0), PalaceCenter + FVector2D(0.0, 40.0) },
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

using namespace IronveilMapCommandletDetail;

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
	// The photographs come from Epic's Starter Content where this machine has it (-StarterContent=<its Content
	// folder>, or the engine's own samples); otherwise the copies already in the project are used.
	FString StarterContent;
	if (!FParse::Value(*Params, TEXT("StarterContent="), StarterContent))
	{
		StarterContent = FPaths::EngineDir() / TEXT("../Samples/StarterContent/Content");
	}
	IronveilMapPhotos::Mount(StarterContent);
	ON_SCOPE_EXIT
	{
		IronveilMapPhotos::Unmount();
	};
	// -SliceOnly builds just Brackenford, the vertical slice, with art of its own: the island keeps the art it has until
	// the slice's quality is approved for it.
	const bool bSliceOnly = Params.Contains(TEXT("-SliceOnly"));
	// -BunkerShowcase builds just the aircraft bunker's second place, with Brackenford's art, which its materials are made of.
	const bool bBunkerShowcase = Params.Contains(TEXT("-BunkerShowcase"));
	if (bSliceOnly || bBunkerShowcase)
	{
		IronveilMapArt::ArtRoot = IronveilMapArt::SliceArtRoot;
	}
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
	// -CatalogOnly builds just the house catalog, for inspecting the designs quickly.
	if (Params.Contains(TEXT("-CatalogOnly")))
	{
		const bool bCatalog = BuildHouseCatalog(Art, Geography);
		UE_LOG(LogIronveilContent, Display, TEXT("IronveilMap catalog %s in %.0f s."), bCatalog ? TEXT("finished") : TEXT("FAILED"), FPlatformTime::Seconds() - Start);
		return bCatalog ? 0 : 1;
	}
	if (bBunkerShowcase)
	{
		const bool bBuilt = BuildBunkerShowcase(Art, bNavigation);
		UE_LOG(LogIronveilContent, Display, TEXT("IronveilMap bunker showcase %s in %.0f s."), bBuilt ? TEXT("finished") : TEXT("FAILED"), FPlatformTime::Seconds() - Start);
		return bBuilt ? 0 : 1;
	}
	if (bSliceOnly)
	{
		const bool bSlice = BuildSlice(Art, bNavigation);
		UE_LOG(LogIronveilContent, Display, TEXT("IronveilMap slice %s in %.0f s."), bSlice ? TEXT("finished") : TEXT("FAILED"), FPlatformTime::Seconds() - Start);
		return bSlice ? 0 : 1;
	}
	TArray<IronveilMapTerrain::FTile> Tiles;
	bool bOk = IronveilMapTerrain::BuildTiles(Geography, Art.Terrain, Tiles);
	TArray<IronveilMapTerrain::FTile> Roads;
	bOk &= IronveilMapPlaces::BuildRoadMeshes(Geography, Art.Road, Art.LocalRoad, Art.DirtRoad, Roads);
	TArray<IronveilMapTerrain::FTile> Paths;
	bOk &= IronveilMapTerrain::BuildPathMeshes(Geography, Art.Path, Paths);
	UStaticMesh* Water = BuildWaterPlane(Art.Water);
	UStaticMesh* SeaBed = BuildSeaBed(Art.Terrain);
	bOk &= Water != nullptr && SeaBed != nullptr;
	UE_LOG(LogIronveilContent, Display, TEXT("Bengal Delta: art, %d terrain tiles, %d roads and %d paths ready (%.1f s)."), Tiles.Num(), Roads.Num(), Paths.Num(),
		FPlatformTime::Seconds() - Start);

	FIronveilMapMarks Marks;
	FIronveilMapKit Kit(Geography, Art, Marks);
	{
		// Every building the places raise from a spec of their own is recorded for the showcase.
		IronveilMapShowcase::FScopedRecording Recording;
		IronveilMapPlaces::Build(Kit);
	}
	// What the map holds of each kind held to a number (FIronveilMapKit::Allow): houses and buildings by design, the
	// one-of-a-kind objects, the bushes. A design over its number was left out where it was asked for again.
	{
		TArray<FString> Kinds;
		Kit.GetAllowed().GetKeys(Kinds);
		Kinds.Sort();
		for (const FString& Kind : Kinds)
		{
			const int32* Refused = Kit.GetRefused().Find(Kind);
			UE_LOG(LogIronveilContent, Display, TEXT("Map holds|%s|%d|left out %d"), *Kind, Kit.GetAllowed()[Kind], Refused ? *Refused : 0);
		}
		Kit.LogPlantMix();
	}
	// -ShowcaseOnly builds just the asset showcase (from the map's builders, the map itself not saved).
	if (Params.Contains(TEXT("-ShowcaseOnly")))
	{
		const bool bShowcase = BuildShowcase(Art);
		UE_LOG(LogIronveilContent, Display, TEXT("IronveilMap showcase %s in %.0f s."), bShowcase ? TEXT("finished") : TEXT("FAILED"), FPlatformTime::Seconds() - Start);
		return bShowcase ? 0 : 1;
	}
	UTexture2D* Picture = IronveilMapPicture::Build(Geography, Marks, 2048);
	bOk &= Picture != nullptr;
	UE_LOG(LogIronveilContent, Display, TEXT("Bengal Delta: %d instances, %d pickups, map picture ready (%.1f s)."), Kit.NumInstances(), Kit.NumPickups(), FPlatformTime::Seconds() - Start);
	if (!bOk)
	{
		UE_LOG(LogIronveilContent, Error, TEXT("IronveilMap FAILED before the map was built."));
		return 1;
	}
	FAssetCompilingManager::Get().FinishAllCompilation();

	UWorld* Map = CopyTemplateWorld(MapPackage);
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
		// Late afternoon from the south-west, 27 degrees up: long shadows that show the shape of the land.
		PrepareTemplate(World, MapSunRotation);

		for (int32 Index = 0; Index < Tiles.Num(); ++Index)
		{
			const IronveilMapTerrain::FTile& Tile = Tiles[Index];
			PlaceMesh(World, Tile.Mesh, Tile.Location, FString::Printf(TEXT("BD_Terrain_%03d"), Index), TEXT("BengalDelta/Terrain"), Tile.bPlayable);
		}
		for (int32 Index = 0; Index < Roads.Num(); ++Index)
		{
			// Walked on: feet stand on the asphalt, not on the levelled ground a few centimetres under it.
			PlaceMesh(World, Roads[Index].Mesh, Roads[Index].Location, FString::Printf(TEXT("BD_Road_%02d"), Index), TEXT("BengalDelta/Roads"), true);
		}
		PlacePaths(World, Paths, TEXT("BD_Path"), TEXT("BengalDelta/Paths"));
		AStaticMeshActor* WaterActor = PlaceMesh(World, Water, FVector(0.f, 0.f, FIronveilMapGeography::WaterLevel), TEXT("BD_Water"), TEXT("BengalDelta"), false);
		WaterActor->GetStaticMeshComponent()->SetCastShadow(false);
		UStaticMeshComponent* SeaBedComponent = PlaceMesh(World, SeaBed, FVector::ZeroVector, TEXT("BD_SeaBed"), TEXT("BengalDelta"), false)->GetStaticMeshComponent();
		SeaBedComponent->SetCastShadow(false);
		SeaBedComponent->bNeverDistanceCull = true;
		Kit.Place(World);

		FActorSpawnParameters Parameters;
		Parameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		AIronveilMapInfo* Info = World.SpawnActor<AIronveilMapInfo>(AIronveilMapInfo::StaticClass(), FTransform::Identity, Parameters);
		Info->MapName = FText::FromString(TEXT("Bengal Delta"));
		Info->MapTexture = Picture;
		// The picture shows the island and the sea round it, not the whole heightfield.
		Info->WorldMin = FIronveilMapGeography::MapToWorld2D(IronveilMapLayout::ViewMin);
		Info->WorldSize = static_cast<float>(IronveilMapLayout::ViewSize * 100.0);
		Info->Places = IronveilMapPlaces::Places();
		Info->bHasWater = true;
		Info->WaterHeight = FIronveilMapGeography::WaterLevel;
		Info->WalkRoutes = Kit.GetRoutes();
		Info->SetActorLabel(TEXT("BD_MapInfo"));

		AIronveilGroundCover* GroundCover = World.SpawnActor<AIronveilGroundCover>(AIronveilGroundCover::StaticClass(), FTransform::Identity, Parameters);
		IronveilMapFoliage::BakeGroundCover(Kit, Art.GroundCover, *GroundCover);
		GroundCover->SetActorLabel(TEXT("BD_GroundCover"));
		GroundCover->SetFolderPath(TEXT("BengalDelta"));
		PlacePostProcess(World);
		PlaceSky(World, Art);

		if (bNavigation)
		{
			// From under the river beds to over the highest hilltops' roofs (the north-east summit rises about 54 m).
			ANavMeshBoundsVolume* Bounds = World.SpawnActor<ANavMeshBoundsVolume>(ANavMeshBoundsVolume::StaticClass(), FTransform(FVector(0.f, 0.f, 4000.f)), Parameters);
			UCubeBuilder* Builder = NewObject<UCubeBuilder>();
			Builder->X = WorldSize;
			Builder->Y = WorldSize;
			Builder->Z = 12000.f;
			UActorFactory::CreateBrushForVolumeActor(Bounds, Builder);
			Bounds->SetActorLabel(TEXT("BD_NavBounds"));
			BuildMapNavigation(World);
			bOk &= CheckNavigation(World, Geography);
		}
		bOk &= IronveilEditorAssets::SaveAsset(&World);
	}
	bOk &= BuildLobby(Art, Geography, Water);
	bOk &= BuildShowcase(Art);
	bOk &= BuildSlice(Art, bNavigation);
	UE_LOG(LogIronveilContent, Display, TEXT("IronveilMap %s in %.0f s."), bOk ? TEXT("finished") : TEXT("FAILED"), FPlatformTime::Seconds() - Start);
	return bOk ? 0 : 1;
}

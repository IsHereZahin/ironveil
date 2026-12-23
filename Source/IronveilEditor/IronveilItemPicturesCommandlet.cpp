#include "IronveilItemPicturesCommandlet.h"

#include "AssetCompilingManager.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "Engine/TextureCube.h"
#include "Engine/TextureRenderTarget2D.h"
#include "HAL/IConsoleManager.h"
#include "ImageUtils.h"
#include "IronveilEditorAssets.h"
#include "Items/ArmorDefinition.h"
#include "Items/BackpackDefinition.h"
#include "Items/ItemDefinition.h"
#include "Misc/App.h"
#include "Misc/PackageName.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "PreviewScene.h"
#include "UI/ItemPresentation.h"
#include "UObject/UObjectIterator.h"
#include "Weapons/WeaponDefinition.h"

namespace IronveilItemPicturesDetail
{
	/** The photograph; the picture is cut out of it and scaled down, which is all the smoothing it needs. */
	constexpr int32 CaptureSize = 2048;
	constexpr int32 PictureHeight = 256;
	/** Every model is scaled to this length first, so the lights fall alike on a cartridge box and a rifle. */
	constexpr float ModelSize = 100.f;
	constexpr float CameraDistance = 600.f;
	constexpr float CameraFov = 18.f;
	/** Anything farther than this from the camera is the empty background. */
	constexpr float BackgroundDepth = CameraDistance * 2.f;
	/** Room left round the model, as a fraction of the picture. */
	constexpr float Margin = 0.05f;
	/** Where the exposure puts an item's own brightness, and how far it may be lifted or lowered. */
	constexpr float TargetLuminance = 0.24f;
	/** How much of the way there it goes: all of it would turn black steel and white plastic into the same grey. */
	constexpr float ExposureShare = 0.55f;
	constexpr float MinExposure = 0.3f;
	constexpr float MaxExposure = 14.f;

	struct FPhotograph
	{
		TArray<FLinearColor> Color;
		TArray<bool> Covered;
		FIntRect Bounds = FIntRect(MAX_int32, MAX_int32, MIN_int32, MIN_int32);
		float Exposure = 1.f;
	};

	/** How far a vest or a backpack stands turned away from the camera, in degrees: enough to show its depth. */
	constexpr float StandingTurn = 28.f;

	bool IsWornOnBody(const UItemDefinition& Item)
	{
		const UArmorDefinition* Armor = Cast<UArmorDefinition>(&Item);
		return Armor ? Armor->Slot == EArmorSlot::Vest : Item.IsA<UBackpackDefinition>();
	}

	/** A filmic curve: bright highlights roll off instead of clipping, darks keep their contrast. */
	float Tonemap(float X)
	{
		return FMath::Clamp((X * (2.51f * X + 0.03f)) / (X * (2.43f * X + 0.59f) + 0.14f), 0.f, 1.f);
	}

	UTextureRenderTarget2D* MakeTarget()
	{
		UTextureRenderTarget2D* Target = NewObject<UTextureRenderTarget2D>(GetTransientPackage());
		Target->ClearColor = FLinearColor::Black;
		Target->bAutoGenerateMips = false;
		Target->InitCustomFormat(CaptureSize, CaptureSize, PF_FloatRGBA, /*bForceLinearGamma*/ true);
		Target->UpdateResourceImmediate(true);
		return Target;
	}

	bool Read(UTextureRenderTarget2D* Target, TArray<FLinearColor>& Out)
	{
		FTextureRenderTargetResource* Resource = Target->GameThread_GetRenderTargetResource();
		return Resource && Resource->ReadLinearColorPixels(Out, FReadSurfaceDataFlags(RCM_MinMax, CubeFace_MAX)) && Out.Num() == CaptureSize * CaptureSize;
	}

	bool Photograph(USceneCaptureComponent2D* Capture, UTextureRenderTarget2D* Target, FPhotograph& Out)
	{
		Capture->CaptureSource = ESceneCaptureSource::SCS_SceneDepth;
		Capture->CaptureScene();
		TArray<FLinearColor> Depth;
		if (!Read(Target, Depth))
		{
			return false;
		}
		Capture->CaptureSource = ESceneCaptureSource::SCS_SceneColorHDRNoAlpha;
		// The first one warms the shaders and the shadows up; the second is kept.
		Capture->CaptureScene();
		Capture->CaptureScene();
		if (!Read(Target, Out.Color))
		{
			return false;
		}
		Out.Covered.SetNumUninitialized(Depth.Num());
		TArray<float> Luminances;
		for (int32 Index = 0; Index < Depth.Num(); ++Index)
		{
			const bool bCovered = Depth[Index].R > 1.f && Depth[Index].R < BackgroundDepth;
			Out.Covered[Index] = bCovered;
			if (bCovered)
			{
				const FIntPoint At(Index % CaptureSize, Index / CaptureSize);
				Out.Bounds.Include(At);
				Luminances.Add(Out.Color[Index].GetLuminance());
			}
		}
		if (Luminances.Num() == 0)
		{
			return false;
		}
		// By the brighter half of the item: a small white cross on it counts less than its body.
		Luminances.Sort();
		const float Typical = Luminances[FMath::Min(Luminances.Num() * 6 / 10, Luminances.Num() - 1)];
		Out.Exposure = FMath::Clamp(FMath::Pow(TargetLuminance / FMath::Max(Typical, 0.0001f), ExposureShare), MinExposure, MaxExposure);
		return true;
	}

	/** The item cut out and scaled into the middle of a picture Aspect times as wide as high. */
	TArray<FColor> Develop(const FPhotograph& Photo, int32 Width, int32 Height)
	{
		const FVector2D Size(Photo.Bounds.Width() + 1, Photo.Bounds.Height() + 1);
		const FVector2D Middle = FVector2D(Photo.Bounds.Min) + Size * 0.5;
		// Photograph pixels to one of the picture's.
		const double Step = FMath::Max(Size.X / (Width * (1.0 - 2.0 * Margin)), Size.Y / (Height * (1.0 - 2.0 * Margin)));

		TArray<FColor> Pixels;
		Pixels.SetNumUninitialized(Width * Height);
		FLinearColor Mean = FLinearColor::Black;
		int32 MeanCount = 0;
		TArray<int32> Empty;
		for (int32 Y = 0; Y < Height; ++Y)
		{
			for (int32 X = 0; X < Width; ++X)
			{
				const FVector2D From = Middle + FVector2D(X - Width * 0.5, Y - Height * 0.5) * Step;
				const FIntRect Area(FMath::FloorToInt(From.X), FMath::FloorToInt(From.Y), FMath::Max(FMath::FloorToInt(From.X) + 1, FMath::FloorToInt(From.X + Step)),
					FMath::Max(FMath::FloorToInt(From.Y) + 1, FMath::FloorToInt(From.Y + Step)));
				FLinearColor Sum = FLinearColor::Black;
				int32 Hits = 0;
				int32 Samples = 0;
				for (int32 V = Area.Min.Y; V < Area.Max.Y; ++V)
				{
					for (int32 U = Area.Min.X; U < Area.Max.X; ++U)
					{
						++Samples;
						if (U >= 0 && V >= 0 && U < CaptureSize && V < CaptureSize && Photo.Covered[V * CaptureSize + U])
						{
							// Averaged after the curve, or one glint would burn out its whole neighbourhood.
							const FLinearColor Lit = Photo.Color[V * CaptureSize + U] * Photo.Exposure;
							Sum += FLinearColor(Tonemap(Lit.R), Tonemap(Lit.G), Tonemap(Lit.B));
							++Hits;
						}
					}
				}
				const int32 Index = Y * Width + X;
				if (Hits == 0)
				{
					Empty.Add(Index);
					continue;
				}
				FLinearColor Color = Sum / static_cast<float>(Hits);
				Mean += Color;
				++MeanCount;
				Color.A = static_cast<float>(Hits) / Samples;
				Pixels[Index] = Color.ToFColorSRGB();
			}
		}
		// Clear texels carry the item's own colour, so filtering never draws a dark line round it.
		Mean /= static_cast<float>(FMath::Max(MeanCount, 1));
		Mean.A = 0.f;
		for (const int32 Index : Empty)
		{
			Pixels[Index] = Mean.ToFColorSRGB();
		}
		return Pixels;
	}

	bool SavePicture(const FString& PackageName, const TArray<FColor>& Pixels, int32 Width, int32 Height)
	{
		UPackage* Package = IronveilEditorAssets::MakeFreshPackage(PackageName, FPackageName::GetAssetPackageExtension());
		if (!Package)
		{
			return false;
		}
		UTexture2D* Texture = NewObject<UTexture2D>(Package, *FPackageName::GetShortName(PackageName), RF_Public | RF_Standalone);
		Texture->PreEditChange(nullptr);
		Texture->Source.Init(Width, Height, 1, 1, TSF_BGRA8, reinterpret_cast<const uint8*>(Pixels.GetData()));
		Texture->SRGB = true;
		Texture->CompressionSettings = TC_BC7;
		Texture->LODGroup = TEXTUREGROUP_UI;
		// Drawn from a third of its size up to about its own: with mips it stays clean in the small rows.
		Texture->MipGenSettings = TMGS_SimpleAverage;
		Texture->Filter = TF_Trilinear;
		Texture->NeverStream = true;
		Texture->AddressX = TA_Clamp;
		Texture->AddressY = TA_Clamp;
		Texture->PostEditChange();
		return IronveilEditorAssets::SaveAsset(Texture);
	}
}

UIronveilItemPicturesCommandlet::UIronveilItemPicturesCommandlet()
{
	IsClient = false;
	IsServer = false;
	IsEditor = true;
	LogToConsole = true;
}

int32 UIronveilItemPicturesCommandlet::Main(const FString& Params)
{
	using namespace IronveilItemPicturesDetail;

	if (!FApp::CanEverRender())
	{
		UE_LOG(LogIronveilContent, Error, TEXT("Item pictures need the renderer: run with -AllowCommandletRendering and without -nullrhi."));
		return 1;
	}
	// Only a client gets a scene that draws; a commandlet's worlds have an empty one.
	TGuardValue<bool> Client(GIsClient, true);
	// Plain shadow maps: the virtual ones are made over several frames, and each of these is a single one.
	if (IConsoleVariable* VirtualShadows = IConsoleManager::Get().FindConsoleVariable(TEXT("r.Shadow.Virtual.Enable")))
	{
		VirtualShadows->Set(0, ECVF_SetByCode);
	}

	FPreviewScene Scene(FPreviewScene::ConstructionValues().SetCreatePhysicsScene(false).SetTransactional(false).SetLightBrightness(4.f).SetSkyBrightness(1.2f));
	if (UTextureCube* Sky = LoadObject<UTextureCube>(nullptr, TEXT("/Engine/EditorMaterials/AssetViewer/EpicQuadPanorama_CC+EV1.EpicQuadPanorama_CC+EV1")))
	{
		Scene.SetSkyCubemap(Sky);
	}
	UDirectionalLightComponent* Rim = NewObject<UDirectionalLightComponent>(GetTransientPackage());
	Rim->Intensity = 5.f;
	Rim->CastShadows = false;
	Scene.AddComponent(Rim, FTransform::Identity);

	UTextureRenderTarget2D* Target = MakeTarget();
	USceneCaptureComponent2D* Capture = NewObject<USceneCaptureComponent2D>(GetTransientPackage());
	Capture->bCaptureEveryFrame = false;
	Capture->bCaptureOnMovement = false;
	Capture->TextureTarget = Target;
	Capture->FOVAngle = CameraFov;
	Capture->ShowFlags.SetAtmosphere(false);
	Capture->ShowFlags.SetFog(false);
	Capture->ShowFlags.SetAntiAliasing(false);
	Capture->ShowFlags.SetTemporalAA(false);
	Capture->ShowFlags.SetMotionBlur(false);
	Capture->ShowFlags.SetLumenGlobalIllumination(false);
	Capture->ShowFlags.SetLumenReflections(false);
	Scene.AddComponent(Capture, FTransform::Identity);

	// The definitions say which models there are; several can share one.
	TMap<FString, const UItemDefinition*> Items;
	for (TObjectIterator<UClass> It; It; ++It)
	{
		if (It->IsChildOf(UItemDefinition::StaticClass()) && !It->HasAnyClassFlags(CLASS_Abstract | CLASS_Deprecated | CLASS_NewerVersionExists))
		{
			const UItemDefinition* Item = GetDefault<UItemDefinition>(*It);
			const FString Picture = IronveilItemPresentation::GetPicturePath(*Item).GetLongPackageName();
			if (!Picture.IsEmpty())
			{
				Items.FindOrAdd(Picture, Item);
			}
		}
	}
	Items.KeySort(TLess<FString>());

	FString PngFolder;
	FParse::Value(*Params, TEXT("png="), PngFolder);

	int32 Failures = 0;
	for (const TPair<FString, const UItemDefinition*>& Entry : Items)
	{
		const UWeaponDefinition* Weapon = Cast<UWeaponDefinition>(Entry.Value);
		UStaticMesh* Model = (Weapon ? Weapon->Presentation.WorldMesh : Entry.Value->WorldModel).LoadSynchronous();
		if (!Model)
		{
			UE_LOG(LogIronveilContent, Warning, TEXT("%s has no model to photograph."), *Entry.Value->GetClass()->GetName());
			++Failures;
			continue;
		}
		FAssetCompilingManager::Get().FinishAllCompilation();
		UStaticMeshComponent* Component = NewObject<UStaticMeshComponent>(GetTransientPackage());
		Component->SetStaticMesh(Model);
		const FBox Bounds = Model->GetBoundingBox();
		const double Scale = ModelSize / FMath::Max(Bounds.GetSize().GetMax(), 0.01);
		const bool bWorn = IsWornOnBody(*Entry.Value);
		// A weapon's barrel runs along +Y; everything else lies with its length along X.
		const FRotator View = Weapon ? FRotator(-7.f, 10.f, 0.f) : bWorn ? FRotator(-14.f, -58.f, 0.f) : FRotator(-26.f, -58.f, 0.f);
		// Vests and backpacks lie on their backs with their tops along +X: stood up, turned a little from the camera.
		const FQuat Pose = bWorn ? FRotationMatrix::MakeFromXZ(FVector::UpVector, -FRotator(0.f, View.Yaw + StandingTurn, 0.f).Vector()).ToQuat() : FQuat::Identity;
		Scene.AddComponent(Component, FTransform(Pose, -Pose.RotateVector(Bounds.GetCenter()) * Scale, FVector(Scale)));
		Scene.UpdateCaptureContents();

		Capture->SetWorldTransform(FTransform(View, -View.Vector() * CameraDistance));
		// The key over the camera's left shoulder, the rim from behind on the right.
		Scene.SetLightDirection(FRotator(-42.f, View.Yaw + 40.f, 0.f));
		Rim->SetWorldRotation(FRotator(-28.f, View.Yaw - 150.f, 0.f));

		FPhotograph Photo;
		const int32 Width = Weapon ? PictureHeight * 2 : PictureHeight;
		TArray<FColor> Pixels;
		if (Photograph(Capture, Target, Photo))
		{
			Pixels = Develop(Photo, Width, PictureHeight);
		}
		const bool bSaved = Pixels.Num() > 0 && SavePicture(Entry.Key, Pixels, Width, PictureHeight);
		if (bSaved && !PngFolder.IsEmpty())
		{
			FImageUtils::SaveImageByExtension(*(PngFolder / FPackageName::GetShortName(Entry.Key) + TEXT(".png")), FImageView(Pixels.GetData(), Width, PictureHeight));
		}
		UE_LOG(LogIronveilContent, Display, TEXT("%s: %s, exposure %.2f, %dx%d pixels of it."), *Entry.Key, bSaved ? TEXT("saved") : TEXT("FAILED"), Photo.Exposure,
			Photo.Bounds.Width(), Photo.Bounds.Height());
		Failures += bSaved ? 0 : 1;
		Scene.RemoveComponent(Component);
	}
	UE_LOG(LogIronveilContent, Display, TEXT("%d item pictures, %d failed."), Items.Num() - Failures, Failures);
	return Failures == 0 ? 0 : 1;
}

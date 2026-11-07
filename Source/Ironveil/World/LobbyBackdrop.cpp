#include "World/LobbyBackdrop.h"

#include "Camera/CameraComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SpotLightComponent.h"
#include "Engine/ExponentialHeightFog.h"
#include "Engine/StaticMesh.h"
#include "EngineUtils.h"

namespace
{
	/** The haze thickens by this much, starting this far out, so the hero stays clear and the distance goes soft. */
	constexpr float BackdropHazeScale = 1.35f;
	constexpr float BackdropHazeStart = 900.f;

	/** Where the rims stand: behind the hero (away from the camera), to either side, above the head (cm). */
	constexpr float BackdropRimBehind = 360.f;
	constexpr float BackdropRimSide = 190.f;
	constexpr float BackdropRimHeight = 330.f;
	constexpr float BackdropShoulderHeight = 140.f;

	/** The lens: an aperture that keeps the hero's depth sharp, the sharp band past the hero, and the ramp to full blur. */
	constexpr float LobbyFstop = 4.f;
	constexpr float LobbySharpBehind = 450.f;
	constexpr float LobbyBlurRamp = 900.f;

	/** Dark planks this high over the sand are the pleasure boat's deck (the stage's own step lies on the ground). */
	constexpr float BackdropDeckHeight = 60.f;
}

USpotLightComponent* ALobbyBackdrop::MakeRim(AActor* Owner, const TCHAR* Name, const FLinearColor& Color, float Candelas)
{
	USpotLightComponent* Light = Owner->CreateDefaultSubobject<USpotLightComponent>(Name);
	Light->SetupAttachment(Owner->GetRootComponent());
	Light->SetMobility(EComponentMobility::Movable);
	Light->SetIntensityUnits(ELightUnits::Candelas);
	Light->SetIntensity(Candelas);
	Light->SetLightColor(Color);
	Light->SetAttenuationRadius(900.f);
	Light->SetInnerConeAngle(14.f);
	Light->SetOuterConeAngle(28.f);
	// No shadows: a lobby light costs next to nothing on a phone this way. A low specular share keeps the rim a soft
	// edge of light: at full strength the phone drew it as a white outline round the hero.
	Light->SetCastShadows(false);
	Light->SetSpecularScale(0.2f);
	return Light;
}

ALobbyBackdrop::ALobbyBackdrop()
{
	PrimaryActorTick.bCanEverTick = false;
	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Stage")));
	// Cool against the warm low sun in front; a fainter warm kick from the other side.
	CoolRim = MakeRim(this, TEXT("CoolRim"), FLinearColor(0.7f, 0.83f, 1.f), 170.f);
	WarmRim = MakeRim(this, TEXT("WarmRim"), FLinearColor(1.f, 0.76f, 0.52f), 100.f);
}

void ALobbyBackdrop::SetUp(const FVector& HeroSpot, const FVector& CameraDirection)
{
	const FVector Back = -CameraDirection.GetSafeNormal2D();
	const FVector Right = FVector::CrossProduct(FVector::UpVector, Back);
	const FVector Shoulders = HeroSpot + FVector(0.f, 0.f, BackdropShoulderHeight);
	for (const TPair<USpotLightComponent*, float>& Rim : { TPair<USpotLightComponent*, float>(CoolRim, 1.f), TPair<USpotLightComponent*, float>(WarmRim, -1.f) })
	{
		const FVector Spot = HeroSpot + Back * BackdropRimBehind + Right * (BackdropRimSide * Rim.Value) + FVector(0.f, 0.f, BackdropRimHeight);
		Rim.Key->SetWorldLocationAndRotation(Spot, (Shoulders - Spot).Rotation());
	}
	HideResortProps();
	ThickenHaze();
}

void ALobbyBackdrop::HideResortProps()
{
	// The generated beach (IronveilMap) groups its pieces by mesh and material, so the holiday props are whole groups:
	// the umbrellas, the white loungers and the blue boat; only the boat's deck shares its group with the stage step.
	for (TActorIterator<AActor> It(GetWorld()); It; ++It)
	{
		TInlineComponentArray<UStaticMeshComponent*> Meshes(*It);
		for (UStaticMeshComponent* Mesh : Meshes)
		{
			const FString MeshName = GetNameSafe(Mesh->GetStaticMesh());
			const FString MaterialName = GetNameSafe(Mesh->GetMaterial(0));
			if (MeshName.Contains(TEXT("Umbrella")) || MaterialName.Contains(TEXT("PaintWhite")) || MaterialName.Contains(TEXT("CanvasBlue")))
			{
				Mesh->SetVisibility(false);
				continue;
			}
			UInstancedStaticMeshComponent* Instances = Cast<UInstancedStaticMeshComponent>(Mesh);
			if (!Instances || !MaterialName.Contains(TEXT("WoodDark")))
			{
				continue;
			}
			for (int32 Index = 0; Index < Instances->GetInstanceCount(); ++Index)
			{
				FTransform Piece;
				if (Instances->GetInstanceTransform(Index, Piece, /*bWorldSpace*/ true) && Piece.GetLocation().Z > BackdropDeckHeight)
				{
					Piece.SetScale3D(FVector::ZeroVector);
					Instances->UpdateInstanceTransform(Index, Piece, /*bWorldSpace*/ true, /*bMarkRenderStateDirty*/ true);
				}
			}
		}
	}
}

void ALobbyBackdrop::ThickenHaze()
{
	for (TActorIterator<AExponentialHeightFog> It(GetWorld()); It; ++It)
	{
		if (UExponentialHeightFogComponent* Fog = It->GetComponent())
		{
			Fog->SetFogDensity(Fog->FogDensity * BackdropHazeScale);
			Fog->SetStartDistance(BackdropHazeStart);
		}
	}
}

void ALobbyBackdrop::ApplyLens(UCameraComponent& Camera, float FocusDistance)
{
	Camera.PostProcessBlendWeight = 1.f;
	FPostProcessSettings& Lens = Camera.PostProcessSettings;

	// Depth of field that blurs only the background: everything from the camera to a few metres behind the hero (the
	// stage, the floor round the feet, the hero mid-emote) stays sharp, and the beach beyond goes soft. No near blur
	// at all. On PC a moderate aperture does it; on phones the gaussian blur uses the same sharp band.
	Lens.bOverride_DepthOfFieldFocalDistance = true;
	Lens.DepthOfFieldFocalDistance = FocusDistance;
	Lens.bOverride_DepthOfFieldFstop = true;
	Lens.DepthOfFieldFstop = LobbyFstop;
	Lens.bOverride_DepthOfFieldMinFstop = true;
	Lens.DepthOfFieldMinFstop = LobbyFstop;
	Lens.bOverride_DepthOfFieldSensorWidth = true;
	Lens.DepthOfFieldSensorWidth = 36.f;
	Lens.bOverride_DepthOfFieldScale = true;
	Lens.DepthOfFieldScale = 1.f;
	// The sharp band reaches from the camera (no near region) to LobbySharpBehind past the hero.
	Lens.bOverride_DepthOfFieldFocalRegion = true;
	Lens.DepthOfFieldFocalRegion = LobbySharpBehind;
	Lens.bOverride_DepthOfFieldNearTransitionRegion = true;
	Lens.DepthOfFieldNearTransitionRegion = 0.f;
	Lens.bOverride_DepthOfFieldFarTransitionRegion = true;
	Lens.DepthOfFieldFarTransitionRegion = LobbyBlurRamp;
	Lens.bOverride_DepthOfFieldFarBlurSize = true;
	Lens.DepthOfFieldFarBlurSize = 5.f;
	Lens.bOverride_DepthOfFieldNearBlurSize = true;
	Lens.DepthOfFieldNearBlurSize = 0.f;
	// No motion blur: an emote's quick moves (and the camera's slow drift) must not smear the hero.
	Lens.bOverride_MotionBlurAmount = true;
	Lens.MotionBlurAmount = 0.f;
	Lens.bOverride_MobileHQGaussian = true;
	Lens.bMobileHQGaussian = true;

	// The grade: a little less colour and more contrast, cool shadows and warm highlights, a vignette.
	Lens.bOverride_ColorSaturation = true;
	Lens.ColorSaturation = FVector4(0.9f, 0.9f, 0.9f, 1.f);
	Lens.bOverride_ColorContrast = true;
	Lens.ColorContrast = FVector4(1.1f, 1.1f, 1.1f, 1.f);
	Lens.bOverride_ColorGainShadows = true;
	Lens.ColorGainShadows = FVector4(0.94f, 0.98f, 1.06f, 1.f);
	Lens.bOverride_ColorGainHighlights = true;
	Lens.ColorGainHighlights = FVector4(1.05f, 1.f, 0.93f, 1.f);
	Lens.bOverride_VignetteIntensity = true;
	Lens.VignetteIntensity = 0.55f;
	// Low bloom: on phones a strong one turned the rim lights into a white halo round the hero.
	Lens.bOverride_BloomIntensity = true;
	Lens.BloomIntensity = 0.15f;
}

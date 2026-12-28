#include "World/LobbyBackdrop.h"

#include "Camera/CameraComponent.h"
#include "Components/PrimitiveComponent.h"
#include "Components/SpotLightComponent.h"

namespace
{
	/**
	 * Where the lights stand (cm): how far behind the hero, seen from the camera (minus: on the camera's side), how far to
	 * the picture's right, how high. The sun comes over the camera's right shoulder and leaves the left of him in shade:
	 * one light beside him there, never far behind him (MakeLight), and one next to the camera at the height of his chin,
	 * which reaches in under the brows and is mirrored in both eyes.
	 */
	const FVector BackdropSideSpot(60.f, -400.f, 190.f);
	const FVector BackdropFillSpot(-420.f, -80.f, 140.f);
	/** What they are aimed at: high on the chest, so the cone holds the hero from head to foot. */
	constexpr float BackdropAimHeight = 105.f;

	/** The lens: an aperture that keeps the hero's depth sharp, the sharp band past the hero, and the ramp to full blur. */
	constexpr float LobbyFstop = 4.f;
	constexpr float LobbySharpBehind = 450.f;
	constexpr float LobbyBlurRamp = 900.f;
}

USpotLightComponent* ALobbyBackdrop::MakeLight(AActor* Owner, const TCHAR* Name, const FLinearColor& Color, float Candelas)
{
	USpotLightComponent* Light = Owner->CreateDefaultSubobject<USpotLightComponent>(Name);
	Light->SetupAttachment(Owner->GetRootComponent());
	Light->SetMobility(EComponentMobility::Movable);
	Light->SetIntensityUnits(ELightUnits::Candelas);
	Light->SetIntensity(Candelas);
	Light->SetLightColor(Color);
	Light->SetAttenuationRadius(900.f);
	Light->SetInnerConeAngle(16.f);
	Light->SetOuterConeAngle(24.f);
	// No shadows: a lobby light costs next to nothing on a phone this way. Its shine cannot be turned down there: the
	// phones' renderer takes every light's specular scale as one. A light from behind is mirrored at that flat angle by
	// every surface, skin and hair as well as cloth, in a pale band along the outline, so none stands there.
	Light->SetCastShadows(false);
	// The second channel, which nothing but the hero is in (LightUp).
	Light->SetLightingChannels(false, true, false);
	return Light;
}

ALobbyBackdrop::ALobbyBackdrop()
{
	PrimaryActorTick.bCanEverTick = false;
	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Stage")));
	// Both warm, as skin in this light is. At the hero they are about 1.5 lux each beside the sun's 5: the shaded half of
	// the face reads, and still is the shaded half.
	SideLight = MakeLight(this, TEXT("SideLight"), FLinearColor(1.f, 0.84f, 0.66f), 26.f);
	Fill = MakeLight(this, TEXT("Fill"), FLinearColor(1.f, 0.88f, 0.76f), 32.f);
}

void ALobbyBackdrop::SetUp(const FVector& HeroSpot, const FVector& CameraDirection)
{
	const FVector Back = -CameraDirection.GetSafeNormal2D();
	const FVector Right = FVector::CrossProduct(FVector::UpVector, Back);
	const FVector Aim = HeroSpot + FVector(0.f, 0.f, BackdropAimHeight);
	const auto Stand = [&](USpotLightComponent& Light, const FVector& Place)
	{
		const FVector Spot = HeroSpot + Back * Place.X + Right * Place.Y + FVector(0.f, 0.f, Place.Z);
		Light.SetWorldLocationAndRotation(Spot, (Aim - Spot).Rotation());
	};
	Stand(*SideLight, BackdropSideSpot);
	Stand(*Fill, BackdropFillSpot);
}

void ALobbyBackdrop::LightUp(UPrimitiveComponent& Part)
{
	Part.SetLightingChannels(true, true, false);
}

void ALobbyBackdrop::ApplyLens(UCameraComponent& Camera, float FocusDistance)
{
	Camera.PostProcessBlendWeight = 1.f;
	FPostProcessSettings& Lens = Camera.PostProcessSettings;

	// Depth of field that blurs only the background: everything from the camera to a few metres behind the hero (the
	// road round their feet, the hero mid-emote) stays sharp, and the place beyond goes soft. No near blur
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
	Lens.VignetteIntensity = 0.4f;
	// Low bloom: on phones a strong one put a white halo round the hero wherever the sky is behind them.
	Lens.bOverride_BloomIntensity = true;
	Lens.BloomIntensity = 0.15f;
}

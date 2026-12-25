#include "Drop/IronveilDropAir.h"

#include "Components/AudioComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Engine/ExponentialHeightFog.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundWave.h"
#include "UObject/SoftObjectPath.h"

namespace
{
	/** How much of the land straight below fades into the haze, by the height over it (cm). */
	const FVector2f HazeHeights(15000.f, 35000.f);
	constexpr float HazeAtTop = 0.12f;
	/** The fog is only set again for a change that can be seen: each time it is, the scene takes it up anew. */
	constexpr float HazeStep = 0.02f;
	/**
	 * The ground's haze, made for looking along it, would lie on the land below like a blue sheet: from these heights up it
	 * starts farther off and is greyer.
	 */
	const FVector2f ClearHeights(2000.f, 6000.f);
	constexpr float ClearUntil = 25000.f;
	const FLinearColor HighHaze(0.200f, 0.230f, 0.265f);
	/**
	 * On the ground shadows end some 200 m off, behind what stands between. From up here all the land lies open, and its
	 * woods without shadows looked laid on it: so many times farther, and casters this small on the screen kept. The whole
	 * drop costs the same with them (2026-12-25: 6.1 to 6.6 ms a frame either way).
	 */
	constexpr float ShadowsFarther = 2.2f;
	constexpr float SmallestCaster = 0.02f;

	/**
	 * The cloud layer, in shares of the plane's height: thickest between, thinning out over the edge either way. All of it
	 * is over the height the canopy may be opened from.
	 */
	constexpr float LayerTop = 0.95f;
	constexpr float LayerFoot = 0.85f;
	constexpr float LayerEdge = 0.05f;
	/** Above the layer: wisps at the edges of the screen only, the land and the player clear. */
	constexpr float WispsAbove = 0.22f;
	/**
	 * How far the cloud slides for each cm fallen and each degree the view turns; at 1 the near layer has passed by about
	 * three screens across and seven down. One and a half screens a second falling: faster only flickers.
	 */
	constexpr float DriftPerFall = 0.00006f;
	constexpr float DriftPerDegree = 0.0045f;

	/** The wind's loudness and pitch, by speed (cm/s). */
	const FVector2f WindSpeeds(900.f, 6000.f);
	const FVector2f WindVolumes(0.16f, 0.9f);
	const FVector2f WindPitches(0.8f, 1.3f);
	constexpr float ClothLoudness = 0.35f;
	/** How quickly the air's sounds follow (per second), and how long they take to die away on the ground. */
	constexpr float SoundRate = 5.f;
	constexpr float SoundFadeSeconds = 0.35f;
}

void UIronveilDropAir::Update(float DeltaSeconds, EIronveilDropStage Stage, float Height, float PlaneHeight, const FVector& Velocity, const FRotator& View)
{
	if (!bStarted)
	{
		bStarted = true;
		LastView = View;
		// Another part of the cloud every match.
		Cloud = FCloud();
		Cloud.Drift = FVector2f(FMath::FRand(), FMath::FRand());
	}
	ShowHaze(Height);

	const float Share = PlaneHeight > 0.f ? Height / PlaneHeight : 0.f;
	const float InLayer = FMath::SmoothStep(LayerFoot - LayerEdge, LayerFoot, Share) * (1.f - FMath::SmoothStep(LayerTop - LayerEdge, LayerTop, Share));
	const bool bFalling = Stage != EIronveilDropStage::Aboard;
	Cloud.Edge = FMath::Max(InLayer, WispsAbove * FMath::SmoothStep(LayerFoot - LayerEdge, LayerFoot, Share));
	const FRotator Turned = (View - LastView).GetNormalized();
	LastView = View;
	// Falling, it rushes up the screen; the plane flies through it slowly.
	const float Fall = bFalling ? -Velocity.Z : Velocity.Size2D() * 0.2f;
	Cloud.Drift += FVector2f(Turned.Yaw * DriftPerDegree, Fall * DeltaSeconds * DriftPerFall - Turned.Pitch * DriftPerDegree);
	// Whole screens make no difference, and small numbers stay exact.
	Cloud.Drift = FVector2f(FMath::Frac(Cloud.Drift.X), FMath::Frac(Cloud.Drift.Y));

	PlayWind(DeltaSeconds, Stage, Velocity.Size());
}

void UIronveilDropAir::ShowHaze(float Height)
{
	if (!bLookedForFog)
	{
		bLookedForFog = true;
		for (TActorIterator<AExponentialHeightFog> It(GetWorld()); It && !Fog; ++It)
		{
			Fog = It->GetComponent();
			FogDensity = ShownDensity = Fog->FogDensity;
			FogStart = Fog->StartDistance;
			FogColor = Fog->FogInscatteringLuminance;
		}
	}
	if (!Fog)
	{
		return;
	}
	const float Faded = HazeAtTop * FMath::GetMappedRangeValueClamped(HazeHeights, FVector2f(0.f, 1.f), Height);
	// What the fog must gain for the land straight below to lose that share: the density at the ground, thinning with
	// height (2 to the power of -falloff per 10 m), summed from the ground up to here.
	const float Falloff = FMath::Max(Fog->FogHeightFalloff, 0.001f) / 1000.f * FMath::Loge(2.f);
	const float Through = (1.f - FMath::Exp(-Falloff * FMath::Max(Height, 1.f))) / Falloff;
	const float Density = FogDensity - FMath::Loge(1.f - Faded) * 1000.f / Through;
	const bool bBack = Faded <= 0.f && ShownDensity != FogDensity;
	if (bBack || FMath::Abs(Density - ShownDensity) > HazeStep * ShownDensity)
	{
		ShownDensity = Faded <= 0.f ? FogDensity : Density;
		Fog->SetFogDensity(ShownDensity);
	}
	const float High = FMath::SmoothStep(ClearHeights.X, ClearHeights.Y, Height);
	if (FMath::Abs(High - ShownHigh) > HazeStep || (High != ShownHigh && (High <= 0.f || High >= 1.f)))
	{
		SetHigh(High);
	}
}

void UIronveilDropAir::SetHigh(float High)
{
	ShownHigh = High;
	Fog->SetStartDistance(FMath::Lerp(FogStart, FMath::Max(FogStart, ClearUntil), High));
	Fog->SetFogInscatteringColor(FMath::Lerp(FogColor, HighHaze, High));
	ShadowReach.Show(TEXT("r.Shadow.DistanceScale"), High, [](float Own) { return Own * ShadowsFarther; });
	SmallCasters.Show(TEXT("r.Shadow.RadiusThreshold"), High, [](float Own) { return FMath::Min(Own, SmallestCaster); });
}

void UIronveilDropAir::FHighSetting::Show(const TCHAR* Name, float High, TFunctionRef<float(float)> AtTop)
{
	IConsoleVariable* const Setting = IConsoleManager::Get().FindConsoleVariable(Name);
	if (!Setting)
	{
		return;
	}
	// Something else on it than what was put there: the player has changed the graphics on the way down, and that is now its own.
	const float Now = Setting->GetFloat();
	if (!bChanged || !FMath::IsNearlyEqual(Now, Shown))
	{
		Own = Now;
	}
	Shown = FMath::Lerp(Own, AtTop(Own), High);
	bChanged = High > 0.f;
	if (Shown != Now)
	{
		Setting->SetWithCurrentPriority(Shown);
	}
}

void UIronveilDropAir::PlayWind(float DeltaSeconds, EIronveilDropStage Stage, float Speed)
{
	// In the plane its engines are what is heard.
	const bool bFalling = Stage != EIronveilDropStage::Aboard;
	const bool bCanopy = Stage == EIronveilDropStage::Canopy;
	if (bFalling && !bWindAsked)
	{
		bWindAsked = true;
		Wind = MakeLoop(TEXT("S_Drop_Wind"));
	}
	if (bCanopy && !bClothAsked)
	{
		bClothAsked = true;
		Cloth = MakeLoop(TEXT("S_Drop_Cloth"));
	}
	WindVolume = FMath::FInterpTo(WindVolume, bFalling ? FMath::GetMappedRangeValueClamped(WindSpeeds, WindVolumes, Speed) : 0.f, DeltaSeconds, SoundRate);
	ClothVolume = FMath::FInterpTo(ClothVolume, bCanopy ? ClothLoudness : 0.f, DeltaSeconds, SoundRate);
	if (IsValid(Wind))
	{
		Wind->SetVolumeMultiplier(WindVolume);
		Wind->SetPitchMultiplier(FMath::GetMappedRangeValueClamped(WindSpeeds, WindPitches, Speed));
	}
	if (IsValid(Cloth))
	{
		Cloth->SetVolumeMultiplier(ClothVolume);
	}
}

UAudioComponent* UIronveilDropAir::MakeLoop(const TCHAR* Sound)
{
	USoundBase* const Loaded = Cast<USoundBase>(FSoftObjectPath(FString::Printf(TEXT("/Game/Items/Sounds/%s.%s"), Sound, Sound)).TryLoad());
	return Loaded ? UGameplayStatics::SpawnSound2D(this, Loaded, 0.01f, 1.f, 0.f, nullptr, /*bPersistAcrossLevelTransition*/ false, /*bAutoDestroy*/ true) : nullptr;
}

void UIronveilDropAir::End()
{
	if (!bStarted)
	{
		return;
	}
	bStarted = false;
	Cloud = FCloud();
	if (Fog && ShownDensity != FogDensity)
	{
		ShownDensity = FogDensity;
		Fog->SetFogDensity(FogDensity);
	}
	if (Fog && ShownHigh > 0.f)
	{
		SetHigh(0.f);
	}
	for (UAudioComponent* Loop : { Wind.Get(), Cloth.Get() })
	{
		if (IsValid(Loop))
		{
			Loop->FadeOut(SoundFadeSeconds, 0.f);
		}
	}
	Wind = nullptr;
	Cloth = nullptr;
	bWindAsked = bClothAsked = false;
	WindVolume = ClothVolume = 0.f;
}

void UIronveilDropAir::EndPlay(const EEndPlayReason::Type Reason)
{
	End();
	Super::EndPlay(Reason);
}

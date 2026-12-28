#include "Drop/IronveilDropAir.h"

#include "Components/AudioComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/PostProcessComponent.h"
#include "Drop/IronveilDropClock.h"
#include "Drop/IronveilDropClouds.h"
#include "Engine/ExponentialHeightFog.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "Math/RandomStream.h"
#include "Sound/SoundWave.h"
#include "UObject/SoftObjectPath.h"

namespace
{
	/**
	 * The ground's haze is made for looking along it. Seen through from above it took the green and the straw out of every
	 * field and left the land flat, bluish and even (drop review, 2026-12-25): between these heights over the ground (cm) it
	 * thins to this share of itself, and its own light gives up most of its blue: the sky adds enough on top. Greener than
	 * red, or the far hills turn lilac. At a third the farthest fields were as sharp as the nearest (drop gate 2, 2026-12-27);
	 * much more than this greys all of the land before it parts far from near.
	 */
	const FVector2f HazeHeights(2500.f, 12000.f);
	constexpr float HighHazeShare = 0.62f;
	const FLinearColor HighHaze(0.19f, 0.235f, 0.22f);
	/**
	 * Before the flight, the climb from the bunker goes up into cloud. The land close below lay nearer than the ground's haze
	 * begins: deep green up to the cloud, and grey-blue on its other side, seen from four times as high (review of the opening,
	 * round 1). So on the way up the haze thickens to so many times itself and comes in to just past the aircraft (cm), until
	 * the land has the colour the flight will see. It takes no more than this share of anything: the far hills stay shapes in it.
	 */
	constexpr double ClimbHazeBegins = IronveilDropClock::SeenFromAir;
	constexpr double ClimbHazeFull = IronveilDropClock::CloudFrom + 0.2;
	constexpr float ClimbHazeShare = 2.6f;
	constexpr float ClimbHazeFrom = 3500.f;
	constexpr float ClimbHazeMost = 0.75f;
	/**
	 * On the ground shadows end some 200 m off, behind what stands between. From up here all the land lies open, and its
	 * woods without shadows looked laid on it: between these heights they come to reach so many times farther, and casters
	 * this small on the screen are kept. The whole drop costs the same with them (2026-12-25: 6.1 to 6.6 ms a frame either way).
	 */
	const FVector2f ShadowHeights(2000.f, 6000.f);
	constexpr float ShadowsFarther = 2.2f;
	constexpr float SmallestCaster = 0.02f;
	/** Haze and shadows are only set again for a change that can be seen: each time they are, the scene takes them up anew. */
	constexpr float HighStep = 0.02f;

	bool IsHighStep(float Share, float Shown)
	{
		return FMath::Abs(Share - Shown) > HighStep || (Share != Shown && (Share <= 0.f || Share >= 1.f));
	}

	/**
	 * What the eye may take for the average brightness (EV100) until the feet are down. The map lets it go over more than two
	 * stops, for its woods and its roads; in the air a tilt of the view brings the sky in or takes it out, and the same land
	 * swung by a whole stop with it (drop's world, round 2, 2026-12-27). This is a quarter of a stop, about what it finds by
	 * itself on the road and by the shop: so the land lies at an even middle grey. Let go by height, from 30 m on, the eye went
	 * with it: under a canopy it sees nothing but dark meadow, which it lit up by half as much again and took back on the
	 * ground (round 3). Let go at the first step it moves by itself, a quarter of a stop in some seconds.
	 */
	const FVector2f HighBrightness(0.1f, 0.35f);
	/** Above the map's own settings; what a camera asks for itself still comes after both. */
	constexpr float EyePriority = 10.f;

	/** The clouds in the player's own way come up this long after the jump: until then the plane itself fills the picture. */
	constexpr float OwnCloudsAfter = 0.33f;

	/**
	 * The air rushing by: motes that stand still in it, each drawn as the way it goes across the picture in one shutter's
	 * time. So many of them in a box this wide round the eye (cm) that about ten show at once. As lines of the HUD and not a
	 * layer over the screen, they cost next to nothing.
	 */
	constexpr int32 MoteCount = 150;
	constexpr float MoteBox = 1400.f;
	constexpr float StreakShutter = 1.f / 45.f;
	/** How strong they are at the most, by the speed they come up over; and what a dive adds (cm/s). */
	constexpr float FallStreaks = 0.36f;
	const FVector2f FallStreakSpeeds(2400.f, 3300.f);
	constexpr float DiveStreaks = 0.07f;
	const FVector2f DiveStreakSpeeds(4000.f, 5800.f);
	/** Only at the sides, from the first share of the picture's half width on, in full from the second: the player and the land below them stay clear. */
	const FVector2f StreakSides(0.46f, 0.62f);
	/** Neither so near that one is a bar across the picture nor so far that it is a dot: how far ahead they come up, and go again (cm). */
	const FVector2f StreakNear(220.f, 340.f);
	const FVector2f StreakFar(600.f, 700.f);
	/** Half the picture's height over its distance, against half its width at 16:9, which a field of view is given for. */
	constexpr float HeightShare = 9.f / 16.f;

	/** The wind's loudness and pitch, by speed (cm/s). */
	const FVector2f WindSpeeds(900.f, 6000.f);
	const FVector2f WindVolumes(0.16f, 0.9f);
	const FVector2f WindPitches(0.8f, 1.3f);
	constexpr float ClothLoudness = 0.35f;
	/** How quickly the air's sounds follow (per second), and how long they take to die away on the ground. */
	constexpr float SoundRate = 5.f;
	constexpr float SoundFadeSeconds = 0.35f;
}

void UIronveilDropAir::Update(float DeltaSeconds, EIronveilDropStage Stage, float Height, double Plane, float PlaneHeight, const FVector& Velocity, const FRotator& View)
{
	bStarted = true;
	ShowClouds(DeltaSeconds, Stage, Plane, PlaneHeight, Velocity, View);
	ShowHaze(FMath::SmoothStep(HazeHeights.X, HazeHeights.Y, Height), 0.f);
	ShowShadows(Height);
	HoldEye();
	Rush = Stage == EIronveilDropStage::FreeFall ? FVector3f(Velocity) : FVector3f::ZeroVector;
	Gone += Rush * (DeltaSeconds / MoteBox);
	// Whole boxes make no difference, and small numbers stay exact.
	Gone = FVector3f(FMath::Frac(Gone.X), FMath::Frac(Gone.Y), FMath::Frac(Gone.Z));
	PlayWind(DeltaSeconds, Stage, Velocity.Size());
}

void UIronveilDropAir::Climb(double Seconds)
{
	// Long before the lens beside the strip thins the same haze (FIronveilLensHaze): what is given back must be the map's.
	FindFog();
	const float Thick = static_cast<float>(FMath::SmoothStep(ClimbHazeBegins, ClimbHazeFull, Seconds));
	if (Thick > 0.f)
	{
		bStarted = true;
		ShowHaze(0.f, Thick);
	}
}

void UIronveilDropAir::ShowClouds(float DeltaSeconds, EIronveilDropStage Stage, double Plane, float PlaneHeight, const FVector& Velocity, const FRotator& View)
{
	const APawn& Player = *CastChecked<APawn>(GetOwner());
	const FVector Body = Player.GetActorLocation();
	if (!Clouds)
	{
		// Aboard the plane, where a moment's work is not felt.
		Clouds = NewObject<UIronveilDropClouds>(GetWorld(), NAME_None, RF_Transient);
		Clouds->Hang(FVector(Body.X, Body.Y, Plane), PlaneHeight);
		Clouds->RegisterComponentWithWorld(GetWorld());
		FRandomStream Random(FMath::Rand());
		Motes.SetNumUninitialized(MoteCount);
		for (FVector3f& Mote : Motes)
		{
			Mote = FVector3f(Random.FRand(), Random.FRand(), Random.FRand());
		}
	}
	Clouds->ShowFrom(Body.Z);
	const float Before = FallingFor;
	FallingFor = Stage == EIronveilDropStage::FreeFall ? FallingFor + DeltaSeconds : 0.f;
	if (Before < OwnCloudsAfter && FallingFor >= OwnCloudsAfter)
	{
		Clouds->StandInTheWay(Body, Velocity, FVector2D(Player.GetLastMovementInputVector()), FRotator(0.0, View.Yaw, 0.0).RotateVector(FVector::RightVector));
	}
}

FIronveilAirStreaks UIronveilDropAir::GetStreaks(const FRotator& View, float FieldOfView, float Aspect) const
{
	FIronveilAirStreaks Streaks;
	const float Speed = static_cast<float>(Rush.Size());
	const float Strongest = FallStreaks * FMath::SmoothStep(FallStreakSpeeds.X, FallStreakSpeeds.Y, Speed) + DiveStreaks * FMath::SmoothStep(DiveStreakSpeeds.X, DiveStreakSpeeds.Y, Speed);
	if (Strongest <= 0.f)
	{
		return Streaks;
	}
	const FQuat4f Turned = FQuat4f(View.Quaternion()).Inverse();
	const float Scale = 1.f / (HeightShare * FMath::Tan(FMath::DegreesToRadians(FieldOfView) * 0.5f));
	const FVector3f Way = Turned.RotateVector(Rush) * StreakShutter;
	auto Seen = [Scale](const FVector3f& At) { return FVector2f(At.Y, At.Z) * (Scale / At.X); };
	for (const FVector3f& Mote : Motes)
	{
		const FVector3f Off = Mote - Gone;
		const FVector3f Now = Turned.RotateVector((FVector3f(FMath::Frac(Off.X), FMath::Frac(Off.Y), FMath::Frac(Off.Z)) - 0.5f) * MoteBox);
		const FVector3f Then = Now + Way;
		const float Ahead = (Now.X + Then.X) * 0.5f;
		if (FMath::Min(Now.X, Then.X) < StreakNear.X * 0.5f || Ahead < StreakNear.X || Ahead > StreakFar.Y)
		{
			continue;
		}
		const FVector2f From = Seen(Now);
		const FVector2f To = Seen(Then);
		const FVector2f Middle = (From + To) * 0.5f;
		const float Aside = FMath::Abs(Middle.X) / Aspect;
		const float Strength = Strongest * FMath::SmoothStep(StreakSides.X, StreakSides.Y, Aside) * FMath::SmoothStep(StreakNear.X, StreakNear.Y, Ahead) * (1.f - FMath::SmoothStep(StreakFar.X, StreakFar.Y, Ahead));
		if (Strength > 0.01f && Aside < 1.1f && FMath::Abs(Middle.Y) < 1.2f)
		{
			Streaks.Lines.Add({ From, To, Strength });
		}
	}
	return Streaks;
}

void UIronveilDropAir::FindFog()
{
	if (bLookedForFog)
	{
		return;
	}
	bLookedForFog = true;
	for (TActorIterator<AExponentialHeightFog> It(GetWorld()); It && !Fog; ++It)
	{
		Fog = It->GetComponent();
		FogDensity = Fog->FogDensity;
		FogColor = Fog->FogInscatteringLuminance;
		FogFrom = Fog->StartDistance;
		FogMost = Fog->FogMaxOpacity;
	}
}

void UIronveilDropAir::ShowHaze(float Thin, float Thick)
{
	FindFog();
	if (Fog && (IsHighStep(Thin, ShownThin) || IsHighStep(Thick, ShownThick)))
	{
		SetHaze(Thin, Thick);
	}
}

void UIronveilDropAir::SetHaze(float Thin, float Thick)
{
	ShownThin = Thin;
	ShownThick = Thick;
	Fog->SetFogDensity(FogDensity * FMath::Lerp(1.f, HighHazeShare, Thin) * FMath::Lerp(1.f, ClimbHazeShare, Thick));
	Fog->SetFogInscatteringColor(FMath::Lerp(FogColor, HighHaze, FMath::Max(Thin, Thick)));
	Fog->SetStartDistance(FMath::Lerp(FogFrom, FMath::Min(FogFrom, ClimbHazeFrom), Thick));
	Fog->SetFogMaxOpacity(FMath::Lerp(FogMost, FMath::Min(FogMost, ClimbHazeMost), Thick));
}

void UIronveilDropAir::ShowShadows(float Height)
{
	const float High = FMath::SmoothStep(ShadowHeights.X, ShadowHeights.Y, Height);
	if (IsHighStep(High, ShownHigh))
	{
		SetShadows(High);
	}
}

void UIronveilDropAir::SetShadows(float High)
{
	ShownHigh = High;
	ShadowReach.Show(TEXT("r.Shadow.DistanceScale"), High, [](float Own) { return Own * ShadowsFarther; });
	SmallCasters.Show(TEXT("r.Shadow.RadiusThreshold"), High, [](float Own) { return FMath::Min(Own, SmallestCaster); });
}

void UIronveilDropAir::HoldEye()
{
	if (Eye)
	{
		return;
	}
	Eye = NewObject<UPostProcessComponent>(GetWorld(), NAME_None, RF_Transient);
	Eye->bUnbound = true;
	Eye->Priority = EyePriority;
	Eye->Settings.bOverride_AutoExposureMinBrightness = true;
	Eye->Settings.AutoExposureMinBrightness = HighBrightness.X;
	Eye->Settings.bOverride_AutoExposureMaxBrightness = true;
	Eye->Settings.AutoExposureMaxBrightness = HighBrightness.Y;
	Eye->RegisterComponentWithWorld(GetWorld());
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
	FallingFor = 0.f;
	Rush = FVector3f::ZeroVector;
	if (Clouds)
	{
		Clouds->DestroyComponent();
		Clouds = nullptr;
	}
	if (Eye)
	{
		Eye->DestroyComponent();
		Eye = nullptr;
	}
	if (Fog && (ShownThin > 0.f || ShownThick > 0.f))
	{
		SetHaze(0.f, 0.f);
	}
	if (ShownHigh > 0.f)
	{
		SetShadows(0.f);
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

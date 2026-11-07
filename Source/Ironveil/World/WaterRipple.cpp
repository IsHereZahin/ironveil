#include "World/WaterRipple.h"

#include "Components/StaticMeshComponent.h"
#include "Core/IronveilPlaceholderArt.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Weapons/WeaponEffects.h"

namespace
{
	/** The water's colour where it is pushed up: a pale, slightly blue-green white. */
	const FLinearColor RippleColor(0.62f, 0.7f, 0.7f);
	/** A wake ring is left this far (cm) behind a running body, scaled down with pace. */
	constexpr float WakeTrail = 45.f;
}

AWaterRipple::AWaterRipple()
{
	PrimaryActorTick.bCanEverTick = true;
	bReplicates = false;
	Ring = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Ring"));
	Ring->SetStaticMesh(IronveilPlaceholderArt::Plane());
	IronveilPlaceholderArt::MakeCosmetic(Ring);
	Ring->SetCastShadow(false);
	SetRootComponent(Ring);
}

void AWaterRipple::Spawn(UWorld* World, const FVector& Surface, const FVector& Velocity, float Pace)
{
	if (!World || World->GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	const FVector Direction = Velocity.GetSafeNormal2D();
	const float Yaw = Direction.IsNearlyZero() ? FMath::FRandRange(0.f, 360.f) : Direction.Rotation().Yaw;
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	// The spreading ring: wider and stronger with pace, left a little behind a moving body and stretched along its
	// path, so a run through the water draws a wake.
	const FVector WakeAt = Surface - Direction * WakeTrail * Pace;
	if (AWaterRipple* Wake = World->SpawnActor<AWaterRipple>(AWaterRipple::StaticClass(), FTransform(FRotator(0.f, Yaw, 0.f), WakeAt), Params))
	{
		Wake->Start(28.f + 22.f * Pace, 110.f + 300.f * Pace, 1.2f + 0.6f * Pace, 0.2f + 0.28f * Pace, 1.f + 0.9f * Pace);
	}
	// The water churning against the legs: short-lived and tight, only while the body pushes through it.
	if (Pace > 0.15f)
	{
		if (AWaterRipple* Collar = World->SpawnActor<AWaterRipple>(AWaterRipple::StaticClass(), FTransform(FRotator(0.f, Yaw, 0.f), Surface + Direction * 12.f), Params))
		{
			Collar->Start(22.f, 48.f + 30.f * Pace, 0.35f, 0.28f + 0.22f * Pace, 1.25f);
		}
	}
}

void AWaterRipple::Start(float InStartRadius, float InEndRadius, float InLifetime, float InStrength, float InStretch)
{
	StartRadius = InStartRadius;
	EndRadius = InEndRadius;
	Lifetime = InLifetime;
	Strength = InStrength;
	Stretch = InStretch;
	if (UMaterialInterface* Base = IronveilWeaponEffects::RippleMaterial())
	{
		Look = UMaterialInstanceDynamic::Create(Base, this);
		Look->SetVectorParameterValue(TEXT("Color"), RippleColor);
		Look->SetScalarParameterValue(TEXT("Opacity"), 0.f);
		Ring->SetMaterial(0, Look);
	}
	else
	{
		Ring->SetVisibility(false);
	}
	SetLifeSpan(Lifetime + 0.1f);
	Tick(0.f);
}

void AWaterRipple::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	Age += DeltaSeconds;
	const float Fraction = FMath::Clamp(Age / Lifetime, 0.f, 1.f);
	// Spreads fast at first and slows, as a wave does; rises in an instant and fades away.
	const float Radius = FMath::Lerp(StartRadius, EndRadius, 1.f - FMath::Square(1.f - Fraction));
	const float Scale = Radius * 2.f / IronveilPlaceholderArt::BasicShapeSize;
	SetActorScale3D(FVector(Scale * Stretch, Scale, 1.f));
	if (Look)
	{
		Look->SetScalarParameterValue(TEXT("Opacity"), Strength * FMath::SmoothStep(0.f, 0.08f, Fraction) * FMath::Pow(1.f - Fraction, 1.6f));
	}
}

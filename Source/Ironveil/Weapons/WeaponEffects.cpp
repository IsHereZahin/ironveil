#include "Weapons/WeaponEffects.h"

#include "Camera/PlayerCameraManager.h"
#include "CollisionQueryParams.h"
#include "Components/DecalComponent.h"
#include "Components/MaterialBillboardComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Core/IronveilPlaceholderArt.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Sound/SoundBase.h"

namespace
{
	/** Loads a generated effect material by path; a missing one is not looked for again (an effect per shot). */
	UMaterialInterface* LoadEffectMaterial(const TCHAR* Path, bool& bMissing)
	{
		if (bMissing)
		{
			return nullptr;
		}
		// Once loaded, LoadObject finds the material in memory, so repeat calls are cheap.
		UMaterialInterface* Material = LoadObject<UMaterialInterface>(nullptr, Path, nullptr, LOAD_NoWarn);
		bMissing = Material == nullptr;
		return Material;
	}

	/** Loads a generated sound by path; a missing one is not looked for again. */
	USoundBase* LoadEffectSound(const TCHAR* Path, bool& bMissing)
	{
		if (bMissing)
		{
			return nullptr;
		}
		USoundBase* Sound = LoadObject<USoundBase>(nullptr, Path, nullptr, LOAD_NoWarn);
		bMissing = Sound == nullptr;
		return Sound;
	}

	/** Each impact and case sound is pitched up or down by up to this share. */
	constexpr float EffectPitchVariation = 0.08f;
	/** A case landing is a small sound under the gunfire. */
	constexpr float CaseVolume = 0.35f;

	/** Keeps Newest in Recent and removes the oldest beyond Limit. Each machine's own effects, so sustained fire stays cheap. */
	template <typename ActorT>
	void TrackWithLimit(TArray<TWeakObjectPtr<ActorT>>& Recent, ActorT* Newest, int32 Limit)
	{
		Recent.RemoveAll([](const TWeakObjectPtr<ActorT>& Entry) { return !Entry.IsValid(); });
		Recent.Add(Newest);
		while (Recent.Num() > Limit)
		{
			if (ActorT* Oldest = Recent[0].Get())
			{
				Oldest->Destroy();
			}
			Recent.RemoveAt(0);
		}
	}

	// Every world's effects share these lists; only the editor runs more than one world at once.
	TArray<TWeakObjectPtr<AWeaponImpact>> RecentImpacts;
	TArray<TWeakObjectPtr<AWeaponShellCasing>> RecentCasings;
	constexpr int32 MaxImpacts = 40;
	constexpr int32 MaxCasings = 24;

	// Impacts.
	constexpr float SurfacePuffLifetime = 0.55f;
	constexpr float BodyPuffLifetime = 0.3f;
	constexpr float SparkSeconds = 0.06f;
	constexpr float SparkSize = 10.f;
	/** Bullet holes stay this long, then fade over HoleFadeSeconds. */
	constexpr float HoleSeconds = 6.f;
	constexpr float HoleFadeSeconds = 2.f;
	/** The decal box, as half sizes: projection depth, then half the mark's width (hole and scorch, as games enlarge them). */
	const FVector HoleSize(3.f, 5.f, 5.f);
	/** How far the puff drifts off the surface, per second. */
	constexpr float PuffDrift = 25.f;

	// Spent cases.
	constexpr float CaseDiameter = 0.9f;
	constexpr float CaseLength = 2.8f;
	constexpr float CaseLifetime = 2.5f;
	/** The share of speed kept at each bounce. */
	constexpr float CaseBounce = 0.35f;
	constexpr float CaseRestSpeed = 40.f;
	constexpr int32 CaseMaxBounces = 3;
}

UMaterialInterface* IronveilWeaponEffects::MuzzleFlashMaterial()
{
	static bool bMissing = false;
	return LoadEffectMaterial(TEXT("/Game/Weapons/Effects/M_MuzzleFlash.M_MuzzleFlash"), bMissing);
}

UMaterialInterface* IronveilWeaponEffects::PuffMaterial()
{
	static bool bMissing = false;
	return LoadEffectMaterial(TEXT("/Game/Weapons/Effects/M_ImpactPuff.M_ImpactPuff"), bMissing);
}

UMaterialInterface* IronveilWeaponEffects::BulletHoleMaterial()
{
	static bool bMissing = false;
	return LoadEffectMaterial(TEXT("/Game/Weapons/Effects/M_BulletHole.M_BulletHole"), bMissing);
}

UMaterialInterface* IronveilWeaponEffects::BrassMaterial()
{
	static bool bMissing = false;
	return LoadEffectMaterial(TEXT("/Game/Weapons/Effects/M_Brass.M_Brass"), bMissing);
}

USoundBase* IronveilWeaponEffects::ImpactSound(bool bBody)
{
	static bool bSurfaceMissing = false;
	static bool bBodyMissing = false;
	return bBody
		? LoadEffectSound(TEXT("/Game/Weapons/Sounds/S_Impact_Body.S_Impact_Body"), bBodyMissing)
		: LoadEffectSound(TEXT("/Game/Weapons/Sounds/S_Impact_Surface.S_Impact_Surface"), bSurfaceMissing);
}

USoundBase* IronveilWeaponEffects::CaseSound()
{
	static bool bMissing = false;
	return LoadEffectSound(TEXT("/Game/Weapons/Sounds/S_Case_Bounce.S_Case_Bounce"), bMissing);
}

void IronveilWeaponEffects::PlaySound(const UObject* WorldContext, USoundBase* Sound, const FVector& Location, float Volume)
{
	if (Sound)
	{
		const float Pitch = FMath::FRandRange(1.f - EffectPitchVariation, 1.f + EffectPitchVariation);
		UGameplayStatics::PlaySoundAtLocation(WorldContext, Sound, Location, Volume, Pitch);
	}
}

bool IronveilWeaponEffects::IsNearLocalView(const UWorld* World, const FVector& Location, float MaxDistance)
{
	const APlayerController* Player = World ? World->GetFirstPlayerController() : nullptr;
	const APlayerCameraManager* Camera = Player ? Player->PlayerCameraManager.Get() : nullptr;
	return Camera && FVector::DistSquared(Camera->GetCameraLocation(), Location) <= FMath::Square(MaxDistance);
}

AWeaponImpact::AWeaponImpact()
{
	PrimaryActorTick.bCanEverTick = true;
	bReplicates = false;
	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));

	Puff = CreateDefaultSubobject<UMaterialBillboardComponent>(TEXT("Puff"));
	Puff->SetupAttachment(GetRootComponent());
	Puff->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Puff->CastShadow = false;

	Spark = CreateDefaultSubobject<UMaterialBillboardComponent>(TEXT("Spark"));
	Spark->SetupAttachment(GetRootComponent());
	Spark->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Spark->CastShadow = false;

	Hole = CreateDefaultSubobject<UDecalComponent>(TEXT("Hole"));
	Hole->SetupAttachment(GetRootComponent());
	Hole->DecalSize = HoleSize;
	// Small as it is, a hole stays drawn at any distance it is on screen (the default culls it a few metres away).
	Hole->FadeScreenSize = 0.f;
}

void AWeaponImpact::Initialize(const FHitResult& Hit, EWeaponImpactKind Kind)
{
	const FVector Normal = Hit.ImpactNormal.GetSafeNormal();
	const bool bBody = Kind == EWeaponImpactKind::Body;
	SetActorLocation(Hit.ImpactPoint);

	// Dust off a surface, a smaller and darker puff of blood off a body.
	PuffLifetime = bBody ? BodyPuffLifetime : SurfacePuffLifetime;
	PuffStartSize = bBody ? 10.f : 8.f;
	PuffEndSize = bBody ? 30.f : 45.f;
	if (UMaterialInterface* PuffBase = IronveilWeaponEffects::PuffMaterial())
	{
		PuffLook = UMaterialInstanceDynamic::Create(PuffBase, this);
		PuffLook->SetVectorParameterValue(TEXT("Color"), bBody ? FLinearColor(0.32f, 0.02f, 0.02f) : FLinearColor(0.55f, 0.52f, 0.47f));
		Puff->AddElement(PuffLook, nullptr, /*bSizeIsInScreenSpace*/ false, PuffStartSize, PuffStartSize, nullptr);
		Puff->SetRelativeLocation(Normal * 3.f);
	}

	// A surface throws a brief spark and keeps a bullet hole; a body does neither.
	UMaterialInterface* SparkLook = bBody ? nullptr : IronveilWeaponEffects::MuzzleFlashMaterial();
	SparkLifetime = SparkLook ? SparkSeconds : 0.f;
	if (SparkLook)
	{
		Spark->AddElement(SparkLook, nullptr, false, SparkSize, SparkSize, nullptr);
		Spark->SetRelativeLocation(Normal * 1.f);
	}
	UMaterialInterface* HoleLook = bBody ? nullptr : IronveilWeaponEffects::BulletHoleMaterial();
	if (HoleLook)
	{
		FRotator Facing = (-Normal).Rotation();
		Facing.Roll = FMath::FRandRange(0.f, 360.f);
		Hole->SetDecalMaterial(HoleLook);
		Hole->SetWorldRotation(Facing);
		Hole->SetFadeOut(HoleSeconds, HoleFadeSeconds, /*DestroyOwnerAfterFade*/ true);
	}
	else
	{
		Hole->SetHiddenInGame(true);
	}

	IronveilWeaponEffects::PlaySound(this, IronveilWeaponEffects::ImpactSound(bBody), Hit.ImpactPoint);
	SetLifeSpan(HoleLook ? HoleSeconds + HoleFadeSeconds + 0.5f : FMath::Max(PuffLifetime, SparkLifetime) + 0.1f);
	TrackWithLimit(RecentImpacts, this, MaxImpacts);
}

void AWeaponImpact::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	Age += DeltaSeconds;
	if (PuffLook && Age < PuffLifetime && Puff->Elements.Num() > 0)
	{
		// Grows fast, then slows, while it thins out.
		const float Fraction = Age / PuffLifetime;
		const float Size = FMath::Lerp(PuffStartSize, PuffEndSize, 1.f - FMath::Square(1.f - Fraction));
		Puff->Elements[0].BaseSizeX = Size;
		Puff->Elements[0].BaseSizeY = Size;
		Puff->MarkRenderStateDirty();
		Puff->AddRelativeLocation(Puff->GetRelativeLocation().GetSafeNormal() * PuffDrift * DeltaSeconds);
		PuffLook->SetScalarParameterValue(TEXT("Opacity"), 1.f - FMath::Pow(Fraction, 1.5f));
	}
	else if (Puff->IsVisible())
	{
		Puff->SetVisibility(false);
	}
	if (Age >= SparkLifetime && Spark->IsVisible())
	{
		Spark->SetVisibility(false);
	}
	if (Age >= FMath::Max(PuffLifetime, SparkLifetime))
	{
		SetActorTickEnabled(false);
	}
}

AWeaponShellCasing::AWeaponShellCasing()
{
	PrimaryActorTick.bCanEverTick = true;
	bReplicates = false;

	// The engine cylinder is 100 units across and tall, standing on its Z axis.
	Mesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Mesh"));
	SetRootComponent(Mesh);
	Mesh->SetStaticMesh(IronveilPlaceholderArt::Cylinder());
	Mesh->SetRelativeScale3D(FVector(CaseDiameter, CaseDiameter, CaseLength) / IronveilPlaceholderArt::BasicShapeSize);
	Mesh->SetCastShadow(false);
	IronveilPlaceholderArt::MakeCosmetic(Mesh);
}

void AWeaponShellCasing::Launch(const FVector& InVelocity, const FVector& InSpinAxis, float InSpinDegreesPerSecond)
{
	Velocity = InVelocity;
	SpinAxis = InSpinAxis.GetSafeNormal();
	SpinSpeed = InSpinDegreesPerSecond;
	if (UMaterialInterface* Brass = IronveilWeaponEffects::BrassMaterial())
	{
		Mesh->SetMaterial(0, Brass);
	}
	SetLifeSpan(CaseLifetime);
	TrackWithLimit(RecentCasings, this, MaxCasings);
}

void AWeaponShellCasing::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	Velocity.Z += GetWorld()->GetGravityZ() * DeltaSeconds;
	const FVector Start = GetActorLocation();
	const FVector End = Start + Velocity * DeltaSeconds;

	FCollisionQueryParams Params(SCENE_QUERY_STAT(IronveilShellCasing), /*bTraceComplex*/ false, this);
	Params.AddIgnoredActor(GetOwner());
	FHitResult Hit;
	if (GetWorld()->LineTraceSingleByChannel(Hit, Start, End, ECC_Visibility, Params))
	{
		SetActorLocation(Hit.ImpactPoint + Hit.ImpactNormal * (CaseDiameter * 0.5f));
		Velocity = FMath::GetReflectionVector(Velocity, Hit.ImpactNormal) * CaseBounce;
		SpinSpeed *= 0.5f;
		if (Bounces == 0)
		{
			IronveilWeaponEffects::PlaySound(this, IronveilWeaponEffects::CaseSound(), Hit.ImpactPoint, CaseVolume);
		}
		if (++Bounces >= CaseMaxBounces || Velocity.Size() < CaseRestSpeed)
		{
			// Comes to rest lying on its side.
			const FVector Along = FVector::CrossProduct(Hit.ImpactNormal, FMath::VRand()).GetSafeNormal();
			SetActorRotation(FRotationMatrix::MakeFromZ(Along.IsNearlyZero() ? FVector::ForwardVector : Along).Rotator());
			SetActorTickEnabled(false);
			return;
		}
	}
	else
	{
		SetActorLocation(End);
	}
	AddActorWorldRotation(FQuat(SpinAxis, FMath::DegreesToRadians(SpinSpeed * DeltaSeconds)));
}

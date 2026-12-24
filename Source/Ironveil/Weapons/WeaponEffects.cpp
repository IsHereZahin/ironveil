#include "Weapons/WeaponEffects.h"

#include "Camera/PlayerCameraManager.h"
#include "CollisionQueryParams.h"
#include "Components/DecalComponent.h"
#include "Components/MaterialBillboardComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Characters/IronveilCharacter.h"
#include "Core/IronveilPlaceholderArt.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Sound/SoundBase.h"
#include "TimerManager.h"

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

	/** Shows one square picture Size cm across on Billboard, in place of what it showed before; nothing without a look. */
	void ShowPicture(UMaterialBillboardComponent& Billboard, UMaterialInterface* Look, float Size, const FVector& Offset)
	{
		Billboard.SetVisibility(Look != nullptr);
		if (Look)
		{
			FMaterialSpriteElement Picture;
			Picture.Material = Look;
			Picture.BaseSizeX = Size;
			Picture.BaseSizeY = Size;
			Billboard.SetElements({ Picture });
			Billboard.SetRelativeLocation(Offset);
		}
	}

	// Impacts.
	constexpr float SurfacePuffLifetime = 0.55f;
	constexpr float BodyPuffLifetime = 0.3f;
	constexpr float SparkSeconds = 0.06f;
	constexpr float SparkSize = 10.f;
	/** Bullet holes stay this long, then fade over HoleFadeSeconds. */
	constexpr float HoleSeconds = 6.f;
	constexpr float HoleFadeSeconds = 2.f;
	/** The decal box, as half sizes: projection depth, then half the mark's width (as games enlarge them). */
	const FVector HoleSize(3.f, 5.f, 5.f);
	/** How far the puff drifts off the surface, per second. */
	constexpr float PuffDrift = 25.f;

	// Spent cases.
	/** The longest a case beside the eye is drawn, as a share of the screen's width: 34 of 2400 pixels. */
	constexpr float CaseShareOfScreen = 0.014f;
	constexpr float CaseLifetime = 2.5f;
	/** The share of speed kept at each bounce. */
	constexpr float CaseBounce = 0.35f;
	constexpr float CaseRestSpeed = 40.f;
	constexpr int32 CaseMaxBounces = 3;

	// Explosions.
	/** How soon a billow slows on its way out: the share left to go falls by e in this part of its life. */
	constexpr float PuffSlowing = 4.f;
	/** Puffs stay as thick as they are until this share of their life, then thin out. */
	constexpr float PuffFadeFrom = 0.3f;
	/** A burst this close above the ground throws earth and dust; higher up it is only fire and smoke. */
	constexpr float BlastGroundReach = 150.f;
	constexpr int32 DustPuffs = 8;
	/** The sheet's pictures (IronveilWeaponEffectsContent::Build draws them in this order). */
	constexpr int32 SmokePictures = 4;
	constexpr int32 FirstFirePicture = 4;
	constexpr int32 FirstEarthPicture = 6;
	/** What the sheet's material reads from each square (SetCustomPrimitiveDataFloat). */
	enum EBlastData : int32 { BlastRed, BlastGreen, BlastBlue, BlastOpacity, BlastPicture, BlastHeat, BlastFoot, BlastTurn };
	/** The burn: half sizes of the decal box (depth, then the mark), how long it stays, how long it fades. */
	const FVector ScorchSize(60.f, 230.f, 230.f);
	constexpr float ScorchSeconds = 14.f;
	constexpr float ScorchFadeSeconds = 4.f;
	/** The local player's camera jolts within this distance, harder the closer. */
	constexpr float BlastKickRange = 2500.f;
	constexpr float BlastKickStrength = 3.f;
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

UMaterialInterface* IronveilWeaponEffects::RippleMaterial()
{
	static bool bMissing = false;
	return LoadEffectMaterial(TEXT("/Game/Weapons/Effects/M_WaterRipple.M_WaterRipple"), bMissing);
}

UMaterialInterface* IronveilWeaponEffects::BulletHoleMaterial()
{
	static bool bMissing = false;
	return LoadEffectMaterial(TEXT("/Game/Weapons/Effects/M_BulletHole.M_BulletHole"), bMissing);
}

UMaterialInterface* IronveilWeaponEffects::BlastFlashMaterial()
{
	static bool bMissing = false;
	return LoadEffectMaterial(TEXT("/Game/Weapons/Effects/M_BlastFlash.M_BlastFlash"), bMissing);
}

UMaterialInterface* IronveilWeaponEffects::BlastMaterial()
{
	static bool bMissing = false;
	return LoadEffectMaterial(TEXT("/Game/Weapons/Effects/M_Blast.M_Blast"), bMissing);
}

UMaterialInterface* IronveilWeaponEffects::ScorchMaterial()
{
	static bool bMissing = false;
	return LoadEffectMaterial(TEXT("/Game/Weapons/Effects/M_Scorch.M_Scorch"), bMissing);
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

USoundBase* IronveilWeaponEffects::ExplosionSound()
{
	static bool bMissing = false;
	return LoadEffectSound(TEXT("/Game/Weapons/Sounds/S_Explosion.S_Explosion"), bMissing);
}

USoundBase* IronveilWeaponEffects::GrenadePinSound()
{
	static bool bMissing = false;
	return LoadEffectSound(TEXT("/Game/Weapons/Sounds/S_Grenade_Pin.S_Grenade_Pin"), bMissing);
}

USoundBase* IronveilWeaponEffects::GrenadeBounceSound()
{
	static bool bMissing = false;
	return LoadEffectSound(TEXT("/Game/Weapons/Sounds/S_Grenade_Bounce.S_Grenade_Bounce"), bMissing);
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

void AWeaponImpact::Show(const FHitResult& Hit, EWeaponImpactKind Kind)
{
	const FVector Normal = Hit.ImpactNormal.GetSafeNormal();
	const bool bBody = Kind == EWeaponImpactKind::Body;
	SetActorLocation(Hit.ImpactPoint);
	Age = 0.f;

	// Dust off a surface, a smaller and darker puff of blood off a body.
	PuffLifetime = bBody ? BodyPuffLifetime : SurfacePuffLifetime;
	PuffStartSize = bBody ? 10.f : 8.f;
	PuffEndSize = bBody ? 30.f : 45.f;
	if (UMaterialInterface* PuffBase = PuffLook ? nullptr : IronveilWeaponEffects::PuffMaterial())
	{
		PuffLook = UMaterialInstanceDynamic::Create(PuffBase, this);
	}
	if (PuffLook)
	{
		PuffLook->SetVectorParameterValue(TEXT("Color"), bBody ? FLinearColor(0.32f, 0.02f, 0.02f) : FLinearColor(0.55f, 0.52f, 0.47f));
		PuffLook->SetScalarParameterValue(TEXT("Opacity"), 1.f);
	}
	ShowPicture(*Puff, PuffLook, PuffStartSize, Normal * 3.f);

	// A surface throws a brief spark and keeps a bullet hole; a body does neither.
	UMaterialInterface* SparkLook = bBody ? nullptr : IronveilWeaponEffects::MuzzleFlashMaterial();
	SparkLifetime = SparkLook ? SparkSeconds : 0.f;
	ShowPicture(*Spark, SparkLook, SparkSize, Normal * 1.f);
	UMaterialInterface* HoleLook = bBody ? nullptr : IronveilWeaponEffects::BulletHoleMaterial();
	Hole->SetVisibility(HoleLook != nullptr);
	if (HoleLook)
	{
		FRotator Facing = (-Normal).Rotation();
		Facing.Roll = FMath::FRandRange(0.f, 360.f);
		Hole->SetDecalMaterial(HoleLook);
		Hole->SetWorldRotation(Facing);
		Hole->SetFadeOut(HoleSeconds, HoleFadeSeconds, /*DestroyOwnerAfterFade*/ false);
		// SetFadeOut also gives the decal a life span, at whose end the component destroys itself, whatever its last
		// argument says. This one is needed for a later shot: no life span, and Rest hides it once it has faded.
		Hole->SetLifeSpan(0.f);
	}

	IronveilWeaponEffects::PlaySound(this, IronveilWeaponEffects::ImpactSound(bBody), Hit.ImpactPoint);
	SetActorTickEnabled(true);
	GetWorldTimerManager().SetTimer(RestTimer, this, &ThisClass::Rest, HoleLook ? HoleSeconds + HoleFadeSeconds : FMath::Max(PuffLifetime, SparkLifetime) + 0.1f, false);
}

bool AWeaponImpact::IsShowing() const
{
	return GetWorldTimerManager().IsTimerActive(RestTimer);
}

void AWeaponImpact::Rest()
{
	Puff->SetVisibility(false);
	Spark->SetVisibility(false);
	Hole->SetVisibility(false);
	SetActorTickEnabled(false);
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

	Mesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Mesh"));
	SetRootComponent(Mesh);
	Mesh->SetCastShadow(false);
	IronveilPlaceholderArt::MakeCosmetic(Mesh);
}

void AWeaponShellCasing::Launch(const FCaseThrow& Throw)
{
	Rest();
	Shooter = Throw.Shooter;
	Bounces = 0;
	Velocity = Throw.Velocity;
	SpinAxis = Throw.SpinAxis.GetSafeNormal();
	SpinSpeed = Throw.SpinDegreesPerSecond;
	FullScale = Throw.Scale;
	bBesideTheEye = Throw.bBesideTheEye;
	Mesh->SetStaticMesh(Throw.Model);
	if (Throw.Model)
	{
		const FVector Extent = Throw.Model->GetBoundingBox().GetExtent();
		Length = Extent.Z * 2.f;
		HalfWidth = Extent.X;
	}
	SetActorTransform(FTransform(FQuat::Identity, Throw.From, FVector(FullScale)));
	FitToView();
	Mesh->SetVisibility(true);
	SetActorTickEnabled(true);
	GetWorldTimerManager().SetTimer(RestTimer, this, &ThisClass::Rest, CaseLifetime, false);
}

bool AWeaponShellCasing::IsShowing() const
{
	return GetWorldTimerManager().IsTimerActive(RestTimer);
}

void AWeaponShellCasing::Rest()
{
	// Forgets where it was, or the next case would blur across the picture from here.
	Mesh->ResetSceneVelocity();
	Mesh->SetVisibility(false);
	SetActorTickEnabled(false);
}

void AWeaponShellCasing::FitToView()
{
	const APlayerController* Player = bBesideTheEye ? GetWorld()->GetFirstPlayerController() : nullptr;
	const APlayerCameraManager* Camera = Player ? Player->PlayerCameraManager.Get() : nullptr;
	if (!Camera)
	{
		return;
	}
	const float Distance = FVector::Dist(Camera->GetCameraLocation(), GetActorLocation());
	const float ScreenWidth = 2.f * Distance * FMath::Tan(FMath::DegreesToRadians(Camera->GetFOVAngle() * 0.5f));
	SetActorScale3D(FVector(FMath::Min(FullScale, CaseShareOfScreen * ScreenWidth / Length)));
}

void AWeaponShellCasing::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	Velocity.Z += GetWorld()->GetGravityZ() * DeltaSeconds;
	const FVector Start = GetActorLocation();
	const FVector End = Start + Velocity * DeltaSeconds;

	FCollisionQueryParams Params(SCENE_QUERY_STAT(IronveilShellCasing), /*bTraceComplex*/ false, this);
	Params.AddIgnoredActor(Shooter.Get());
	FHitResult Hit;
	if (GetWorld()->LineTraceSingleByChannel(Hit, Start, End, ECC_Visibility, Params))
	{
		SetActorLocation(Hit.ImpactPoint + Hit.ImpactNormal * (HalfWidth * FullScale));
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
	FitToView();
	AddActorWorldRotation(FQuat(SpinAxis, FMath::DegreesToRadians(SpinSpeed * DeltaSeconds)));
}

AIronveilExplosionEffect::AIronveilExplosionEffect()
{
	PrimaryActorTick.bCanEverTick = true;
	bReplicates = false;
	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));
	Scorch = CreateDefaultSubobject<UDecalComponent>(TEXT("Scorch"));
	Scorch->SetupAttachment(GetRootComponent());
	Scorch->DecalSize = ScorchSize;
	Scorch->FadeScreenSize = 0.f;
}

void AIronveilExplosionEffect::Play()
{
	const FVector Location = GetActorLocation();

	// The burn lies on whatever is under the blast, and the dust runs out over it.
	FHitResult Ground;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(IronveilExplosionGround), /*bTraceComplex*/ false, this);
	const bool bOnGround = GetWorld()->LineTraceSingleByChannel(Ground, Location + FVector(0.f, 0.f, 50.f), Location - FVector(0.f, 0.f, BlastGroundReach), ECC_Visibility, Params);
	UMaterialInterface* Burn = IronveilWeaponEffects::ScorchMaterial();
	if (bOnGround && Burn)
	{
		FRotator Facing = (-Ground.ImpactNormal).Rotation();
		Facing.Roll = FMath::FRandRange(0.f, 360.f);
		Scorch->SetWorldLocationAndRotation(Ground.ImpactPoint, Facing);
		Scorch->SetDecalMaterial(Burn);
		Scorch->SetFadeOut(ScorchSeconds, ScorchFadeSeconds, /*DestroyOwnerAfterFade*/ false);
	}
	else
	{
		Scorch->SetHiddenInGame(true);
	}
	ComposeBurst(Location, bOnGround ? FVector(Ground.ImpactPoint) : Location, bOnGround ? FVector(Ground.ImpactNormal) : FVector::UpVector, bOnGround);
	ShowPuffs();

	IronveilWeaponEffects::PlaySound(this, IronveilWeaponEffects::ExplosionSound(), Location);

	// The local player feels a blast nearby.
	const APlayerController* Player = GetWorld()->GetFirstPlayerController();
	if (AIronveilCharacter* Viewer = Player ? Cast<AIronveilCharacter>(Player->GetPawn()) : nullptr)
	{
		const float Distance = FVector::Dist(Viewer->GetActorLocation(), Location);
		if (Distance < BlastKickRange)
		{
			Viewer->AddFireKick(BlastKickStrength * (1.f - Distance / BlastKickRange));
		}
	}
	SetLifeSpan(ScorchSeconds + ScorchFadeSeconds + 0.5f);
}

void AIronveilExplosionEffect::ComposeBurst(const FVector& Middle, const FVector& Foot, const FVector& Normal, bool bOnGround)
{
	GroundZ = bOnGround ? Foot.Z : -UE_BIG_NUMBER;
	const FVector Heart = Middle + FVector(0.f, 0.f, 70.f);
	auto Vary = [](float Value, float Share) { return Value * FMath::FRandRange(1.f - Share, 1.f + Share); };

	// The flash: a star wide enough to be seen from across the map, gone in a tenth of a second.
	if (UMaterialInterface* Star = IronveilWeaponEffects::BlastFlashMaterial())
	{
		FBlastPuff Flash;
		Flash.From = Heart;
		Flash.Life = 0.11f;
		Flash.StartWidth = 900.f;
		Flash.EndWidth = 520.f;
		AddPuff(Flash, Star, /*NearerToView*/ 250.f);
	}
	UMaterialInterface* Sheet = IronveilWeaponEffects::BlastMaterial();
	if (!Sheet)
	{
		return;
	}

	// The fire: billows that burst open together and are soot within half a second.
	const FLinearColor Soot(0.17f, 0.15f, 0.14f);
	for (int32 Index = 0; Index < 3; ++Index)
	{
		// Close together: they are seen as one ball, not three.
		const FVector2D Aside = FMath::RandPointInCircle(1.f) * 30.f;
		FBlastPuff Fire;
		Fire.From = Heart + FVector(Aside.X, Aside.Y, Index * 22.f - 10.f);
		Fire.Travel = FVector(Aside.X, Aside.Y, 55.f + Index * 30.f);
		Fire.Life = Vary(0.5f, 0.12f);
		Fire.StartWidth = 220.f;
		Fire.EndWidth = Vary(410.f, 0.1f);
		Fire.Color = Soot;
		Fire.Heat = Vary(1.9f, 0.1f);
		Fire.Picture = FirstFirePicture + Index % 2;
		Fire.Roll = FMath::FRandRange(-180.f, 180.f);
		AddPuff(Fire, Sheet, 120.f);
	}

	// The smoke that rises out of it.
	for (int32 Index = 0; Index < 2; ++Index)
	{
		const FVector2D Aside = FMath::RandPointInCircle(1.f) * 45.f;
		FBlastPuff Smoke;
		Smoke.From = Heart + FVector(Aside.X, Aside.Y, 20.f + Index * 70.f);
		Smoke.Travel = FVector(Aside.X * 1.5f, Aside.Y * 1.5f, 130.f + Index * 130.f);
		Smoke.Start = 0.12f + Index * 0.06f;
		Smoke.Life = Vary(2.2f, 0.1f);
		Smoke.StartWidth = 220.f;
		Smoke.EndWidth = Vary(480.f, 0.1f);
		Smoke.Color = FLinearColor(0.33f, 0.28f, 0.24f);
		Smoke.Opacity = 0.85f;
		Smoke.Picture = Index;
		Smoke.Roll = FMath::FRandRange(-20.f, 20.f);
		AddPuff(Smoke, Sheet, 0.f);
	}
	if (!bOnGround)
	{
		return;
	}

	// Earth thrown up through the fire, and the dust the blast drives out over the ground.
	const FLinearColor Earth(0.36f, 0.28f, 0.20f);
	for (int32 Index = 0; Index < 2; ++Index)
	{
		FBlastPuff Spray;
		Spray.From = Foot;
		Spray.Life = 0.7f + Index * 0.1f;
		Spray.StartWidth = 200.f + Index * 60.f;
		Spray.EndWidth = 430.f + Index * 80.f;
		Spray.Tallness = 1.1f - Index * 0.35f;
		Spray.Color = Earth;
		Spray.Picture = FirstEarthPicture + Index;
		Spray.bStanding = true;
		AddPuff(Spray, Sheet, Index == 0 ? 160.f : 20.f);
	}
	const FLinearColor Dust(0.62f, 0.50f, 0.36f);
	const FVector Along = FVector::CrossProduct(Normal, FVector::ForwardVector).GetSafeNormal();
	const float Turn = FMath::FRandRange(0.f, 360.f);
	for (int32 Index = 0; Index < DustPuffs; ++Index)
	{
		const FVector Out = Along.RotateAngleAxis(Turn + (Index + FMath::FRandRange(-0.25f, 0.25f)) * 360.f / DustPuffs, Normal);
		FBlastPuff Puff;
		Puff.From = Foot + Normal * 45.f + Out * 60.f;
		Puff.Travel = Out * Vary(235.f, 0.12f) + FVector(0.f, 0.f, 45.f);
		Puff.Life = Vary(1.5f, 0.15f);
		// Low and wide, each half over the next from the first moment to the last, so that they close into a ring.
		Puff.StartWidth = 180.f;
		Puff.EndWidth = Vary(420.f, 0.12f);
		Puff.Tallness = 0.62f;
		Puff.Color = Dust * FMath::FRandRange(0.9f, 1.08f);
		Puff.Opacity = 0.9f;
		Puff.Picture = Index % SmokePictures;
		Puff.Roll = FMath::FRandRange(-25.f, 25.f);
		AddPuff(Puff, Sheet, 0.f);
	}
}

void AIronveilExplosionEffect::AddPuff(const FBlastPuff& Puff, UMaterialInterface* Look, float NearerToView)
{
	UStaticMeshComponent* const Square = NewObject<UStaticMeshComponent>(this);
	Square->SetStaticMesh(IronveilPlaceholderArt::Plane());
	Square->SetMaterial(0, Look);
	Square->SetCastShadow(false);
	Square->SetReceivesDecals(false);
	// Fire is drawn over the smoke it bursts out of, however the two happen to lie.
	Square->SetTranslucencySortDistanceOffset(-NearerToView);
	IronveilPlaceholderArt::MakeCosmetic(Square);
	Square->SetupAttachment(GetRootComponent());
	Square->SetVisibility(false);
	Square->RegisterComponent();
	PuffMeshes.Add(Square);
	Puffs.Add(Puff);
}

void AIronveilExplosionEffect::ShowPuffs()
{
	const APlayerController* Player = GetWorld()->GetFirstPlayerController();
	const APlayerCameraManager* Camera = Player ? Player->PlayerCameraManager.Get() : nullptr;
	const FRotationMatrix View(Camera ? Camera->GetCameraRotation() : FRotator::ZeroRotator);
	const FVector Back = -View.GetUnitAxis(EAxis::X);
	const FVector Right = View.GetUnitAxis(EAxis::Y);
	// How much of a square's height stands up from the ground: all of it seen level, little of it seen from above.
	const float Upright = FMath::Max(static_cast<float>(View.GetUnitAxis(EAxis::Z).Z), 0.2f);

	for (int32 Index = 0; Index < Puffs.Num(); ++Index)
	{
		const FBlastPuff& Puff = Puffs[Index];
		UStaticMeshComponent* const Square = PuffMeshes[Index];
		const float Share = (Age - Puff.Start) / Puff.Life;
		const bool bShown = Share >= 0.f && Share < 1.f;
		Square->SetVisibility(bShown);
		if (!bShown)
		{
			continue;
		}
		// Bursts open and out, then hangs.
		const float Gone = (1.f - FMath::Exp(-PuffSlowing * Share)) / (1.f - FMath::Exp(-PuffSlowing));
		const float Width = FMath::Lerp(Puff.StartWidth, Puff.EndWidth, Gone);
		float Height = Width * Puff.Tallness;
		FVector Middle = Puff.From + Puff.Travel * Gone;
		// The engine's plane faces +Z, its picture's top toward -Y.
		FRotator Facing = FRotationMatrix::MakeFromZX(Back, Right).Rotator();
		if (Puff.bStanding)
		{
			// Up fast and back down, always upright, only turning about its foot to the viewer.
			Height *= FMath::Sin(UE_PI * FMath::Min(0.25f + Share * 0.75f, 1.f));
			Middle = Puff.From + FVector(0.f, 0.f, Height * 0.5f);
			Facing = FRotationMatrix::MakeFromYX(-FVector::UpVector, Right).Rotator();
		}
		Square->SetWorldTransform(FTransform(Facing, Middle, FVector(Width, Height, IronveilPlaceholderArt::BasicShapeSize) / IronveilPlaceholderArt::BasicShapeSize));

		const float Thin = 1.f - FMath::SmoothStep(PuffFadeFrom, 1.f, Share);
		Square->SetCustomPrimitiveDataFloat(BlastRed, Puff.Color.R);
		Square->SetCustomPrimitiveDataFloat(BlastGreen, Puff.Color.G);
		Square->SetCustomPrimitiveDataFloat(BlastBlue, Puff.Color.B);
		Square->SetCustomPrimitiveDataFloat(BlastOpacity, Puff.Opacity * Thin);
		Square->SetCustomPrimitiveDataFloat(BlastPicture, Puff.Picture);
		Square->SetCustomPrimitiveDataFloat(BlastHeat, Puff.Heat * FMath::Square(1.f - Share));
		// Where on the picture, from its top, the ground cuts it: it fades out above that instead of ending in a line.
		const float Foot = Puff.bStanding ? 2.f : 0.5f + static_cast<float>(FMath::Min((Middle.Z - GroundZ) / (Height * Upright), 2.0));
		Square->SetCustomPrimitiveDataFloat(BlastFoot, Foot);
		// The picture turns inside its square, so the square's lower edge stays the one toward the ground.
		Square->SetCustomPrimitiveDataFloat(BlastTurn, FMath::DegreesToRadians(Puff.Roll));
	}
}

void AIronveilExplosionEffect::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	Age += DeltaSeconds;
	ShowPuffs();
	const bool bOver = !Puffs.ContainsByPredicate([this](const FBlastPuff& Puff) { return Age < Puff.Start + Puff.Life; });
	if (bOver)
	{
		// Only the burn is left, and it fades by itself.
		SetActorTickEnabled(false);
	}
}

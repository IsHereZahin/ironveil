#include "Weapons/IronveilAreaEffect.h"

#include "Characters/IronveilCharacter.h"
#include "Combat/DamagePipeline.h"
#include "Combat/DamageTypes.h"
#include "Components/MaterialBillboardComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SphereComponent.h"
#include "Core/IronveilGameplayTags.h"
#include "Core/IronveilLog.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Controller.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Net/UnrealNetwork.h"
#include "TimerManager.h"
#include "Weapons/WeaponEffects.h"

namespace
{
	/** The cloud thickens over this long and thins out over the last FadeSeconds. */
	constexpr float SmokeGrowSeconds = 2.5f;
	constexpr float FadeSeconds = 3.f;
	constexpr int32 SmokePuffs = 14;
	constexpr int32 FirePuffs = 14;
	constexpr int32 FireSmokePuffs = 4;
	/** How high above the flames' ground a body still burns. */
	constexpr float BurnHeight = 180.f;
	constexpr float BurnInterval = 0.5f;
	/** The server keeps it a little past the end so every client sees it thin out. */
	constexpr float LingerSeconds = 1.f;
}

AIronveilAreaEffect::AIronveilAreaEffect()
{
	PrimaryActorTick.bCanEverTick = true;
	bReplicates = true;
	SetReplicatingMovement(false);
	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));
}

void AIronveilAreaEffect::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(AIronveilAreaEffect, Effect);
	DOREPLIFETIME(AIronveilAreaEffect, Radius);
	DOREPLIFETIME(AIronveilAreaEffect, Seconds);
}

void AIronveilAreaEffect::Setup(EThrowableEffect InEffect, float InRadius, float InSeconds, float InBurnDamagePerSecond, AController* InThrower)
{
	Effect = InEffect;
	Radius = FMath::Max(InRadius, 50.f);
	Seconds = FMath::Max(InSeconds, 1.f);
	BurnDamagePerSecond = InBurnDamagePerSecond;
	Thrower = InThrower;
}

void AIronveilAreaEffect::BeginPlay()
{
	Super::BeginPlay();

	if (Effect == EThrowableEffect::Smoke)
	{
		BuildSmoke();
	}
	else if (Effect == EThrowableEffect::Fire)
	{
		BuildFire();
	}
	if (HasAuthority())
	{
		SetLifeSpan(Seconds + LingerSeconds);
		if (Effect == EThrowableEffect::Fire && BurnDamagePerSecond > 0.f)
		{
			GetWorldTimerManager().SetTimer(BurnTimer, this, &ThisClass::Burn, BurnInterval, true, BurnInterval);
		}
	}
}

void AIronveilAreaEffect::BuildSmoke()
{
	// Invisible spheres hide whoever is in or behind the cloud from sight traces (bots), never from bullets.
	for (int32 Index = 0; Index < 3; ++Index)
	{
		USphereComponent* Blocker = NewObject<USphereComponent>(this);
		Blocker->InitSphereRadius(Radius * 0.62f);
		Blocker->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
		Blocker->SetCollisionResponseToAllChannels(ECR_Ignore);
		Blocker->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
		Blocker->SetCanEverAffectNavigation(false);
		Blocker->SetupAttachment(GetRootComponent());
		Blocker->SetRelativeLocation(FVector(0.f, 0.f, 120.f + Index * Radius * 0.35f));
		Blocker->RegisterComponent();
		SightBlockers.Add(Blocker);
	}
	if (GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	UMaterialInterface* PuffBase = IronveilWeaponEffects::PuffMaterial();
	if (!PuffBase)
	{
		return;
	}
	// Soft grey puffs heaped low and wide, a few higher, each a little different in shade.
	FRandomStream Random(GetUniqueID());
	for (int32 Index = 0; Index < SmokePuffs; ++Index)
	{
		const float Angle = Random.FRandRange(0.f, UE_TWO_PI);
		const float Distance = Radius * FMath::Sqrt(Random.FRand()) * 0.75f;
		const float Height = Random.FRandRange(60.f, Radius * 0.6f);
		const float Size = Radius * Random.FRandRange(0.8f, 1.25f);
		UMaterialBillboardComponent* Puff = NewObject<UMaterialBillboardComponent>(this);
		UMaterialInstanceDynamic* Look = UMaterialInstanceDynamic::Create(PuffBase, this);
		const float Shade = Random.FRandRange(0.55f, 0.72f);
		Look->SetVectorParameterValue(TEXT("Color"), FLinearColor(Shade, Shade, Shade * 0.98f));
		Look->SetScalarParameterValue(TEXT("Opacity"), 0.f);
		Puff->AddElement(Look, nullptr, /*bSizeIsInScreenSpace*/ false, Size, Size, nullptr);
		Puff->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Puff->CastShadow = false;
		Puff->SetupAttachment(GetRootComponent());
		Puff->SetRelativeLocation(FVector(FMath::Cos(Angle) * Distance, FMath::Sin(Angle) * Distance, Height));
		Puff->RegisterComponent();
		Puffs.Add(Puff);
		PuffLooks.Add(Look);
		PuffShapes.Add(FVector4f(Size, Random.FRandRange(-12.f, 12.f), Random.FRandRange(-12.f, 12.f), Random.FRandRange(4.f, 14.f)));
	}
}

void AIronveilAreaEffect::BuildFire()
{
	if (GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	UMaterialInterface* PuffBase = IronveilWeaponEffects::PuffMaterial();
	FRandomStream Random(GetUniqueID());
	for (int32 Index = 0; PuffBase && Index < FirePuffs + FireSmokePuffs; ++Index)
	{
		// Tongues of flame low over the patch, and dark smoke rolling up from it.
		const bool bSmoke = Index >= FirePuffs;
		const float Angle = UE_TWO_PI * Index / FirePuffs + Random.FRandRange(-0.3f, 0.3f);
		const float Distance = Index == 0 ? 0.f : Radius * Random.FRandRange(bSmoke ? 0.f : 0.25f, bSmoke ? 0.5f : 0.85f);
		const float Size = bSmoke ? Random.FRandRange(220.f, 320.f) : Random.FRandRange(65.f, 110.f);
		UMaterialBillboardComponent* Puff = NewObject<UMaterialBillboardComponent>(this);
		UMaterialInstanceDynamic* Look = UMaterialInstanceDynamic::Create(PuffBase, this);
		Look->SetVectorParameterValue(TEXT("Color"), bSmoke ? FLinearColor(0.06f, 0.055f, 0.05f)
			: FMath::Lerp(FLinearColor(1.f, 0.32f, 0.04f), FLinearColor(1.f, 0.7f, 0.18f), Random.FRand()));
		Puff->AddElement(Look, nullptr, false, Size, bSmoke ? Size : Size * 1.9f, nullptr);
		Puff->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Puff->CastShadow = false;
		Puff->SetupAttachment(GetRootComponent());
		Puff->SetRelativeLocation(FVector(FMath::Cos(Angle) * Distance, FMath::Sin(Angle) * Distance, bSmoke ? Random.FRandRange(220.f, 380.f) : Size * 0.85f));
		Puff->RegisterComponent();
		Puffs.Add(Puff);
		PuffLooks.Add(Look);
		// Size, flicker phase, flicker speed, and 1 for smoke.
		PuffShapes.Add(FVector4f(Size, Random.FRandRange(0.f, 10.f), Random.FRandRange(7.f, 13.f), bSmoke ? 1.f : 0.f));
	}
	FireLight = NewObject<UPointLightComponent>(this);
	FireLight->SetupAttachment(GetRootComponent());
	FireLight->SetRelativeLocation(FVector(0.f, 0.f, 90.f));
	FireLight->SetLightColor(FLinearColor(1.f, 0.5f, 0.18f));
	FireLight->SetAttenuationRadius(Radius * 3.f);
	FireLight->SetCastShadows(false);
	FireLight->SetIntensity(0.f);
	FireLight->RegisterComponent();
}

float AIronveilAreaEffect::GetStrength() const
{
	const float Rise = Effect == EThrowableEffect::Smoke ? SmokeGrowSeconds : 0.4f;
	const float In = FMath::Clamp(Age / Rise, 0.f, 1.f);
	const float Out = FMath::Clamp((Seconds - Age) / FadeSeconds, 0.f, 1.f);
	return FMath::Min(In, Out);
}

void AIronveilAreaEffect::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	Age += DeltaSeconds;
	const float Strength = GetStrength();
	// The cloud no longer hides anyone once it has thinned out.
	for (USphereComponent* Blocker : SightBlockers)
	{
		Blocker->SetCollisionEnabled(Strength > 0.35f ? ECollisionEnabled::QueryOnly : ECollisionEnabled::NoCollision);
	}
	for (int32 Index = 0; Index < Puffs.Num(); ++Index)
	{
		UMaterialBillboardComponent* Puff = Puffs[Index];
		const FVector4f& Shape = PuffShapes[Index];
		if (!Puff || Puff->Elements.Num() == 0)
		{
			continue;
		}
		if (Effect == EThrowableEffect::Smoke)
		{
			// Swelling as it thickens and drifting slowly.
			const float Size = Shape.X * (0.45f + 0.55f * FMath::Clamp(Age / SmokeGrowSeconds, 0.f, 1.f));
			Puff->Elements[0].BaseSizeX = Size;
			Puff->Elements[0].BaseSizeY = Size;
			Puff->AddRelativeLocation(FVector(Shape.Y, Shape.Z, Shape.W) * DeltaSeconds);
			PuffLooks[Index]->SetScalarParameterValue(TEXT("Opacity"), 0.85f * Strength);
		}
		else if (Shape.W > 0.5f)
		{
			// The fire's smoke rolls slowly upward, thin enough to see through.
			Puff->AddRelativeLocation(FVector(0.f, 0.f, 18.f * DeltaSeconds));
			PuffLooks[Index]->SetScalarParameterValue(TEXT("Opacity"), 0.4f * Strength);
		}
		else
		{
			// Flames lick up and down, each at its own pace.
			const float Flicker = 0.7f + 0.3f * FMath::Sin(Age * Shape.Z + Shape.Y);
			Puff->Elements[0].BaseSizeX = Shape.X * (0.85f + 0.15f * Flicker);
			Puff->Elements[0].BaseSizeY = Shape.X * 1.9f * Flicker;
			PuffLooks[Index]->SetScalarParameterValue(TEXT("Opacity"), 0.9f * Strength);
		}
		Puff->MarkRenderStateDirty();
	}
	if (FireLight)
	{
		FireLight->SetIntensity(9000.f * Strength * (0.8f + 0.2f * FMath::Sin(Age * 23.f)));
	}
}

void AIronveilAreaEffect::Burn()
{
	if (Age > Seconds)
	{
		GetWorldTimerManager().ClearTimer(BurnTimer);
		return;
	}
	const FVector Centre = GetActorLocation();
	for (TActorIterator<AIronveilCharacter> It(GetWorld()); It; ++It)
	{
		AIronveilCharacter* Target = *It;
		const FVector Feet = Target->GetActorLocation() - FVector(0.f, 0.f, Target->GetSimpleCollisionHalfHeight());
		if (!Target->IsAlive() || FVector::DistSquared2D(Feet, Centre) > FMath::Square(Radius) || FMath::Abs(Feet.Z - Centre.Z) > BurnHeight)
		{
			UE_LOG(LogIronveil, VeryVerbose, TEXT("Fire: %s out of the flames (%.0f cm away, %.0f cm up)."), *GetNameSafe(Target), FVector::Dist2D(Feet, Centre), Feet.Z - Centre.Z);
			continue;
		}
		UE_LOG(LogIronveil, Verbose, TEXT("Fire: %s burning."), *GetNameSafe(Target));
		FDamageSpec Spec;
		Spec.Amount = BurnDamagePerSecond * BurnInterval;
		Spec.DamageType = IronveilTags::Damage_Type_Fire;
		Spec.HitZone = IronveilTags::HitZone_Body;
		Spec.Instigator = Thrower;
		Spec.DamageCauser = this;
		Spec.Hit.ImpactPoint = Centre;
		Spec.Hit.Location = Target->GetActorLocation();
		UDamagePipeline::ApplyDamage(Target, Spec);
	}
}

bool AIronveilAreaEffect::IsInSmoke(const UWorld* World, const FVector& Location)
{
	for (TActorIterator<AIronveilAreaEffect> It(World); It; ++It)
	{
		if (It->Effect == EThrowableEffect::Smoke && It->GetStrength() > 0.35f && FVector::DistSquared(It->GetActorLocation(), Location) < FMath::Square(It->Radius))
		{
			return true;
		}
	}
	return false;
}

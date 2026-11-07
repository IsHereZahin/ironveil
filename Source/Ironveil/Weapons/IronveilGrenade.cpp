#include "Weapons/IronveilGrenade.h"

#include "Characters/IronveilCharacter.h"
#include "Combat/DamagePipeline.h"
#include "Components/SphereComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Core/IronveilCollision.h"
#include "Core/IronveilGameplayTags.h"
#include "Core/IronveilLog.h"
#include "Core/IronveilPlaceholderArt.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Controller.h"
#include "GameFramework/ProjectileMovementComponent.h"
#include "Items/ThrowableDefinition.h"
#include "TimerManager.h"
#include "Weapons/WeaponEffects.h"

namespace
{
	constexpr float GrenadeRadius = 4.5f;
	// Its bounce: what is left of the speed into a surface, of the speed along it, and below what speed it stops.
	constexpr float GrenadeBounciness = 0.22f;
	constexpr float GrenadeFriction = 0.85f;
	constexpr float GrenadeStopSpeed = 60.f;
	/** Bodies are thrown off at this angle above the ground (the flight's length then sets the speed). */
	constexpr float KnockbackLaunchDegrees = 35.f;
	/** The server keeps a torn-off grenade this long, so every client hears about it before it goes. */
	constexpr float TornOffLifeSpan = 2.f;
	/** A bounce this fast or faster is heard. */
	constexpr float BounceSoundSpeed = 150.f;
	constexpr double BounceSoundGap = 0.12;
}

AIronveilGrenade::AIronveilGrenade()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = true;
	SetReplicatingMovement(true);

	// The world stops it; players, sight, the camera and weapon traces pass through.
	Collision = CreateDefaultSubobject<USphereComponent>(TEXT("Collision"));
	Collision->InitSphereRadius(GrenadeRadius);
	Collision->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	Collision->SetCollisionObjectType(ECC_WorldDynamic);
	Collision->SetCollisionResponseToAllChannels(ECR_Block);
	Collision->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);
	Collision->SetCollisionResponseToChannel(ECC_Visibility, ECR_Ignore);
	Collision->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
	Collision->SetCollisionResponseToChannel(IronveilCollision::Weapon, ECR_Ignore);
	Collision->SetCanEverAffectNavigation(false);
	SetRootComponent(Collision);

	// Olive body, a grey fuze on top: about 7 cm across, a hand's worth.
	Body = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Body"));
	Body->SetupAttachment(Collision);
	Body->SetStaticMesh(IronveilPlaceholderArt::Sphere());
	Body->SetRelativeScale3D(FVector(6.5f, 6.5f, 8.f) / IronveilPlaceholderArt::BasicShapeSize);
	IronveilPlaceholderArt::MakeCosmetic(Body);
	Fuze = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Fuze"));
	Fuze->SetupAttachment(Collision);
	Fuze->SetStaticMesh(IronveilPlaceholderArt::Cylinder());
	Fuze->SetRelativeLocation(FVector(0.f, 0.f, 4.5f));
	Fuze->SetRelativeScale3D(FVector(2.2f, 2.2f, 2.f) / IronveilPlaceholderArt::BasicShapeSize);
	IronveilPlaceholderArt::MakeCosmetic(Fuze);

	Movement = CreateDefaultSubobject<UProjectileMovementComponent>(TEXT("Movement"));
	Movement->UpdatedComponent = Collision;
	Movement->InitialSpeed = 0.f;
	Movement->bShouldBounce = true;
	// Bounces low and rolls little, so it comes to rest close to where the arc said it would land.
	Movement->Bounciness = GrenadeBounciness;
	Movement->Friction = GrenadeFriction;
	Movement->BounceVelocityStopSimulatingThreshold = GrenadeStopSpeed;
	Movement->ProjectileGravityScale = 1.f;
}

void AIronveilGrenade::BeginPlay()
{
	Super::BeginPlay();

	Movement->OnProjectileBounce.AddDynamic(this, &ThisClass::HandleBounce);
	if (GetNetMode() != NM_DedicatedServer)
	{
		IronveilPlaceholderArt::Tint(Body, FLinearColor(0.11f, 0.14f, 0.07f));
		IronveilPlaceholderArt::Tint(Fuze, FLinearColor(0.42f, 0.42f, 0.4f));
	}
}

void AIronveilGrenade::Launch(TSubclassOf<UThrowableDefinition> InDefinition, AController* InThrower, const FVector& Velocity)
{
	Definition = InDefinition;
	Thrower = InThrower;
	Movement->Velocity = Velocity;
	const UThrowableDefinition* Throwable = Definition ? GetDefault<UThrowableDefinition>(Definition) : nullptr;
	GetWorldTimerManager().SetTimer(FuseTimer, this, &ThisClass::Explode, Throwable ? Throwable->FuseSeconds : 3.f, false);
}

void AIronveilGrenade::HandleBounce(const FHitResult& ImpactResult, const FVector& ImpactVelocity)
{
	const double Now = GetWorld()->GetTimeSeconds();
	if (GetNetMode() != NM_DedicatedServer && ImpactVelocity.Size() >= BounceSoundSpeed && Now - LastBounceSoundTime >= BounceSoundGap)
	{
		LastBounceSoundTime = Now;
		IronveilWeaponEffects::PlaySound(this, IronveilWeaponEffects::GrenadeBounceSound(), GetActorLocation(),
			FMath::Clamp(ImpactVelocity.Size() / 900.f, 0.25f, 1.f));
	}
}

void AIronveilGrenade::Explode()
{
	if (bExploded || !HasAuthority())
	{
		return;
	}
	bExploded = true;
	if (const UThrowableDefinition* Throwable = Definition ? GetDefault<UThrowableDefinition>(Definition) : nullptr)
	{
		ApplyBlastDamage(*Throwable);
	}
	if (GetNetMode() != NM_DedicatedServer)
	{
		ShowExplosion();
	}
	// Clients play it from TornOff; the server keeps the actor a moment so they all get that.
	Movement->StopMovementImmediately();
	TearOff();
	SetLifeSpan(TornOffLifeSpan);
}

void AIronveilGrenade::ApplyBlastDamage(const UThrowableDefinition& Throwable) const
{
	const FVector Centre = GetActorLocation() + FVector(0.f, 0.f, 20.f);
	FCollisionQueryParams Params(SCENE_QUERY_STAT(IronveilGrenadeBlast), /*bTraceComplex*/ false, this);
	for (TActorIterator<AIronveilCharacter> It(GetWorld()); It; ++It)
	{
		AIronveilCharacter* Target = *It;
		if (!Target->IsAlive())
		{
			continue;
		}
		FVector Low;
		FVector High;
		Target->GetTorsoLine(Low, High);
		const FVector Chest = FMath::Lerp(Low, High, 0.5f);
		const float Distance = FVector::Dist(Centre, Chest);
		if (Distance > FMath::Max(Throwable.Radius, Throwable.KnockbackRadius))
		{
			continue;
		}

		// The blast reaches a body it can see: the chest, else the top of the torso. Walls and other bodies shield.
		bool bReached = false;
		for (const FVector& Point : { Chest, High })
		{
			FHitResult Hit;
			const bool bBlocked = GetWorld()->LineTraceSingleByChannel(Hit, Centre, Point, IronveilCollision::Weapon, Params);
			if (!bBlocked || Hit.GetActor() == Target)
			{
				bReached = true;
				break;
			}
		}
		if (!bReached)
		{
			continue;
		}

		// Thrown away from the blast first (its push does not wait on the damage), harder the closer: the flight's
		// length falls off with the square of the distance, from MaxKnockbackDistance at the centre to none at the edge.
		if (Distance <= Throwable.KnockbackRadius && Throwable.MaxKnockbackDistance > 0.f)
		{
			const float Closeness = 1.f - Distance / Throwable.KnockbackRadius;
			const float Flight = Throwable.MaxKnockbackDistance * Closeness * Closeness;
			FVector Away = (Chest - Centre).GetSafeNormal2D();
			if (Away.IsNearlyZero())
			{
				Away = Target->GetActorForwardVector().GetSafeNormal2D() * -1.f;
			}
			const float Angle = FMath::DegreesToRadians(KnockbackLaunchDegrees);
			const float Gravity = FMath::Abs(GetWorld()->GetGravityZ());
			const float Speed = FMath::Sqrt(Flight * Gravity / FMath::Sin(2.f * Angle));
			Target->ApplyBlastLaunch(Away * Speed * FMath::Cos(Angle) + FVector::UpVector * Speed * FMath::Sin(Angle), Flight >= Throwable.KnockOverDistance);
		}
		if (Distance > Throwable.Radius)
		{
			continue;
		}

		const float Falloff = FMath::GetMappedRangeValueClamped(FVector2f(Throwable.FullDamageRadius, Throwable.Radius), FVector2f(1.f, 0.f), Distance);
		FDamageSpec Spec;
		Spec.Amount = FMath::Lerp(Throwable.MinDamage, Throwable.MaxDamage, Falloff);
		Spec.DamageType = IronveilTags::Damage_Type_Explosive;
		Spec.HitZone = IronveilTags::HitZone_Body;
		Spec.Instigator = Thrower;
		Spec.DamageCauser = const_cast<AIronveilGrenade*>(this);
		Spec.Hit.ImpactPoint = Centre;
		Spec.Hit.Location = Chest;
		const FDamageResult Result = UDamagePipeline::ApplyDamage(Target, Spec);
		UE_LOG(LogIronveil, Verbose, TEXT("Grenade: %s %.0f cm from the blast took %.1f."), *GetNameSafe(Target), Distance, Result.AppliedAmount);
	}
}

void AIronveilGrenade::PredictFlight(const UWorld* World, const AActor* Thrower, FVector Position, FVector Velocity, float FuseSeconds, TArray<FVector>& OutPath, FVector& OutRest, FVector& OutRestNormal)
{
	constexpr float Step = 1.f / 30.f;
	OutPath.Reset();
	OutPath.Add(Position);
	OutRest = Position;
	OutRestNormal = FVector::UpVector;
	if (!World)
	{
		return;
	}
	// The world stops it as it stops the grenade: everything but bodies, sight, the camera and weapon traces.
	FCollisionQueryParams Params(SCENE_QUERY_STAT(IronveilGrenadeFlight), /*bTraceComplex*/ false, Thrower);
	FCollisionResponseParams Response(ECR_Block);
	Response.CollisionResponse.SetResponse(ECC_Pawn, ECR_Ignore);
	Response.CollisionResponse.SetResponse(ECC_Visibility, ECR_Ignore);
	Response.CollisionResponse.SetResponse(ECC_Camera, ECR_Ignore);
	Response.CollisionResponse.SetResponse(IronveilCollision::Weapon, ECR_Ignore);
	const FCollisionShape Shape = FCollisionShape::MakeSphere(GrenadeRadius);
	const float Gravity = World->GetGravityZ();
	for (float Time = 0.f; Time < FuseSeconds; Time += Step)
	{
		const FVector Next = Position + Velocity * Step + FVector(0.f, 0.f, 0.5f * Gravity * Step * Step);
		Velocity.Z += Gravity * Step;
		FHitResult Hit;
		if (!World->SweepSingleByChannel(Hit, Position, Next, FQuat::Identity, ECC_WorldDynamic, Shape, Params, Response))
		{
			Position = Next;
			OutPath.Add(Position);
			continue;
		}
		// A bounce, as UProjectileMovementComponent makes it: the speed into the surface turned back and cut to
		// Bounciness, the speed along it cut by Friction; too slow, and it lies there.
		Position = Hit.Location;
		OutPath.Add(Position);
		const FVector Normal = Hit.ImpactNormal;
		const float Into = FVector::DotProduct(Velocity, Normal);
		if (Into < 0.f)
		{
			const FVector Back = Normal * -Into;
			Velocity += Back;
			Velocity *= FMath::Clamp(1.f - GrenadeFriction, 0.f, 1.f);
			Velocity += Back * GrenadeBounciness;
		}
		if (Velocity.Size() < GrenadeStopSpeed && Normal.Z > 0.5f)
		{
			OutRestNormal = Normal;
			break;
		}
		OutRestNormal = Normal;
	}
	OutRest = Position;
}

void AIronveilGrenade::TornOff()
{
	Super::TornOff();
	ShowExplosion();
	SetLifeSpan(TornOffLifeSpan);
}

void AIronveilGrenade::ShowExplosion()
{
	Body->SetHiddenInGame(true);
	Fuze->SetHiddenInGame(true);
	Movement->StopMovementImmediately();
	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	if (AIronveilExplosionEffect* Effect = GetWorld()->SpawnActor<AIronveilExplosionEffect>(GetActorLocation(), FRotator::ZeroRotator, SpawnParams))
	{
		Effect->Play();
	}
}

#include "Weapons/HitscanWeapon.h"

#include "Combat/DamagePipeline.h"
#include "Core/IronveilCollision.h"
#include "Core/IronveilLog.h"
#include "Engine/World.h"
#include "Weapons/WeaponDefinition.h"

void AHitscanWeapon::ExecuteShot(const FWeaponFireContext& Context)
{
	const UWeaponDefinition* Definition = GetDefinition();
	UWorld* World = GetWorld();
	if (!Definition || !World)
	{
		return;
	}

	FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(IronveilHitscan), /*bInTraceComplex*/ false, this);
	QueryParams.AddIgnoredActor(GetOwner());

	// Same seed -> same pellet directions on every machine that simulates this shot.
	const FRandomStream SpreadStream(Context.Seed);
	const float HalfAngleRadians = FMath::DegreesToRadians(Context.SpreadDegrees);
	const int32 Pellets = FMath::Max(Definition->Firing.PelletsPerShot, 1);

	for (int32 Pellet = 0; Pellet < Pellets; ++Pellet)
	{
		const FVector Direction = SpreadStream.VRandCone(Context.AimDirection, HalfAngleRadians);
		const FVector TraceEnd = Context.ViewOrigin + Direction * Definition->Firing.MaxRange;

		FHitResult Hit;
		const bool bHit = World->LineTraceSingleByChannel(Hit, Context.ViewOrigin, TraceEnd, IronveilCollision::Weapon, QueryParams);

		// Lines with the same seed are the same shot, so a shooter's log and the server's show whether they agreed.
		UE_LOG(LogIronveil, VeryVerbose, TEXT("%s shot %d traced %s on the %s."), *GetName(), Context.Seed,
			bHit ? *GetNameSafe(Hit.GetActor()) : TEXT("nothing"), HasAuthority() ? TEXT("server") : TEXT("client"));

		// Only the server's trace counts; clients trace for cosmetics. The server traces against lag-compensated
		// hitboxes (FLagCompensationScope in ServerFireShot).
		if (bHit && HasAuthority())
		{
			ApplyHit(Hit, *Definition);
		}

		PlayShotCosmetics(Context.MuzzleLocation, bHit ? FVector(Hit.ImpactPoint) : TraceEnd, bHit ? &Hit : nullptr);
	}
}

void AHitscanWeapon::ApplyHit(const FHitResult& Hit, const UWeaponDefinition& Definition)
{
	AActor* HitActor = Hit.GetActor();
	if (!HitActor)
	{
		return;
	}

	const FWeaponDamageStats& DamageStats = Definition.Damage;

	FDamageSpec Spec;
	Spec.HitZone = UDamagePipeline::ResolveHitZone(Hit);
	Spec.Amount = DamageStats.BaseDamage
		* DamageStats.GetFalloffMultiplier(Hit.Distance)
		* DamageStats.GetZoneMultiplier(Spec.HitZone);
	Spec.DamageType = DamageStats.DamageType;
	Spec.Instigator = GetInstigatorController();
	Spec.DamageCauser = this;
	Spec.Hit = Hit;

	UDamagePipeline::ApplyDamage(HitActor, Spec);
}

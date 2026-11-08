#include "Weapons/HitscanWeapon.h"

#include "Combat/DamagePipeline.h"
#include "Core/IronveilCollision.h"
#include "Core/IronveilLog.h"
#include "Engine/World.h"
#include "GameModes/IronveilGameState.h"
#include "Weapons/WeaponDefinition.h"

namespace
{
	/**
	 * A direction inside the spread cone, most of them near its middle: the angle off the aim is even from none to the
	 * half-angle, so half the rounds land inside half the spread (spread evenly over the cone's area, three quarters
	 * would land in its outer half and a held aim would feel random). Shotgun pellets keep the even pattern.
	 */
	FVector SpreadDirection(const FRandomStream& Stream, const FVector& Aim, float HalfAngleRadians, bool bEvenPattern)
	{
		if (bEvenPattern || HalfAngleRadians <= 0.f)
		{
			return Stream.VRandCone(Aim, HalfAngleRadians);
		}
		const float OffAxis = HalfAngleRadians * Stream.FRand();
		const float Around = UE_TWO_PI * Stream.FRand();
		FVector Up;
		FVector Side;
		Aim.FindBestAxisVectors(Up, Side);
		return (Aim * FMath::Cos(OffAxis) + (Up * FMath::Cos(Around) + Side * FMath::Sin(Around)) * FMath::Sin(OffAxis)).GetSafeNormal();
	}

	/** Teammates one pellet may pass through before it stops (a squad lined up in a corridor). */
	constexpr int32 MaxTeammatesPassedThrough = 4;

	/**
	 * The first thing a pellet hits, passing through teammates while friendly fire is off (no blood, no impact, no
	 * damage on them, and the enemy or wall behind is hit as if they were not there).
	 */
	bool TracePellet(const UWorld& World, const AActor* Shooter, const FVector& Start, const FVector& End, FCollisionQueryParams Params, FHitResult& OutHit)
	{
		for (int32 Pass = 0; Pass <= MaxTeammatesPassedThrough; ++Pass)
		{
			if (!World.LineTraceSingleByChannel(OutHit, Start, End, IronveilCollision::Weapon, Params))
			{
				return false;
			}
			if (!AIronveilGameState::IsShotProtected(Shooter, OutHit.GetActor()))
			{
				return true;
			}
			Params.AddIgnoredActor(OutHit.GetActor());
		}
		OutHit = FHitResult();
		return false;
	}
}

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
		const FVector Direction = SpreadDirection(SpreadStream, Context.AimDirection, HalfAngleRadians, Pellets > 1);
		const FVector TraceEnd = Context.ViewOrigin + Direction * Definition->Firing.MaxRange;

		FHitResult Hit;
		const bool bHit = TracePellet(*World, GetOwner(), Context.ViewOrigin, TraceEnd, QueryParams, Hit);

		// Lines with the same seed are the same shot, so a shooter's log and the server's show whether they agreed.
		UE_LOG(LogIronveil, VeryVerbose, TEXT("%s shot %d traced %s (%s) on the %s."), *GetName(), Context.Seed,
			bHit ? *GetNameSafe(Hit.GetActor()) : TEXT("nothing"), bHit ? *GetNameSafe(Hit.GetComponent()) : TEXT("-"), HasAuthority() ? TEXT("server") : TEXT("client"));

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

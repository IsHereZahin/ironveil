#pragma once

#include "CoreMinimal.h"
#include "Weapons/IronveilWeapon.h"
#include "HitscanWeapon.generated.h"

class UWeaponDefinition;

/** Instant-hit delivery: one trace per pellet along a seeded spread cone. Rifles, SMGs, pistols, shotguns, snipers. */
UCLASS()
class IRONVEIL_API AHitscanWeapon : public AIronveilWeapon
{
	GENERATED_BODY()

protected:
	virtual void ExecuteShot(const FWeaponFireContext& Context) override;

private:
	void ApplyHit(const FHitResult& Hit, const UWeaponDefinition& Definition);
};

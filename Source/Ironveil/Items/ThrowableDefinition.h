#pragma once

#include "CoreMinimal.h"
#include "Items/ItemDefinition.h"
#include "ThrowableDefinition.generated.h"

class AIronveilGrenade;

/**
 * A carried throwable (a grenade): aimed by holding its button, which shows the arc, and thrown on release
 * (AIronveilCharacter::StartThrowAim / ReleaseThrow). It bursts FuseSeconds after leaving the hand.
 */
UCLASS(Abstract)
class IRONVEIL_API UThrowableDefinition : public UItemDefinition
{
	GENERATED_BODY()

public:
	UThrowableDefinition();

	/** Speed as it leaves the hand, along the view tilted up by LaunchPitch. */
	UPROPERTY(EditDefaultsOnly, Category = "Throw", meta = (ClampMin = "100.0", Units = "cm/s"))
	float ThrowSpeed = 1700.f;

	/** How far above the crosshair a throw leaves, so aiming at a spot lobs onto it. */
	UPROPERTY(EditDefaultsOnly, Category = "Throw", meta = (ClampMin = "0.0", ClampMax = "45.0", Units = "deg"))
	float LaunchPitch = 8.f;

	UPROPERTY(EditDefaultsOnly, Category = "Throw", meta = (ClampMin = "0.1", Units = "s"))
	float FuseSeconds = 3.f;

	/**
	 * Damage at the centre and anywhere within FullDamageRadius; from there it falls off to MinDamage at Radius. The
	 * blast hurts everyone it reaches, the thrower and their teammates too.
	 */
	UPROPERTY(EditDefaultsOnly, Category = "Blast", meta = (ClampMin = "0.0"))
	float MaxDamage = 50.f;

	UPROPERTY(EditDefaultsOnly, Category = "Blast", meta = (ClampMin = "0.0"))
	float MinDamage = 50.f;

	UPROPERTY(EditDefaultsOnly, Category = "Blast", meta = (ClampMin = "0.0", Units = "cm"))
	float FullDamageRadius = 1000.f;

	UPROPERTY(EditDefaultsOnly, Category = "Blast", meta = (ClampMin = "1.0", Units = "cm"))
	float Radius = 1000.f;

	/** Anyone the blast reaches within this distance is thrown away from it, harder the closer they stand. */
	UPROPERTY(EditDefaultsOnly, Category = "Blast", meta = (ClampMin = "0.0", Units = "cm"))
	float KnockbackRadius = 1400.f;

	/** How far a body at the very centre is thrown (its flight's length over flat ground). */
	UPROPERTY(EditDefaultsOnly, Category = "Blast", meta = (ClampMin = "0.0", Units = "cm"))
	float MaxKnockbackDistance = 2000.f;

	/** A throw at least this long knocks the body over: it lands lying down and gets up again. */
	UPROPERTY(EditDefaultsOnly, Category = "Blast", meta = (ClampMin = "0.0", Units = "cm"))
	float KnockOverDistance = 350.f;

	/** The thrown actor; AIronveilGrenade by default. */
	UPROPERTY(EditDefaultsOnly, Category = "Throw")
	TSubclassOf<AIronveilGrenade> ProjectileClass;
};

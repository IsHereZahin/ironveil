#pragma once

#include "CoreMinimal.h"
#include "Items/ItemDefinition.h"
#include "ThrowableDefinition.generated.h"

class AIronveilGrenade;

/** What a throwable does when it goes off. */
UENUM()
enum class EThrowableEffect : uint8
{
	/** Blast damage and a push (UThrowableDefinition's Blast settings). */
	Frag,
	/** A cloud that hides everyone inside and behind it. */
	Smoke,
	/** A blinding flash for anyone looking its way. */
	Flash,
	/** A patch of fire that burns whoever stands in it. */
	Fire
};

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

	UPROPERTY(EditDefaultsOnly, Category = "Throw")
	EThrowableEffect Effect = EThrowableEffect::Frag;

	/** Bursts where it first lands (a fire bottle breaking) instead of rolling until its fuse runs out. */
	UPROPERTY(EditDefaultsOnly, Category = "Throw")
	bool bBurstsOnImpact = false;

	/** Smoke and fire: how far the cloud or the flames reach from where it went off. */
	UPROPERTY(EditDefaultsOnly, Category = "Area", meta = (ClampMin = "0.0", Units = "cm"))
	float AreaRadius = 600.f;

	/** Smoke and fire: how long the cloud hangs or the flames burn; a flash: the longest anyone stays blinded. */
	UPROPERTY(EditDefaultsOnly, Category = "Area", meta = (ClampMin = "0.0", Units = "s"))
	float EffectSeconds = 18.f;

	/** Fire: damage a second to anyone standing in the flames. */
	UPROPERTY(EditDefaultsOnly, Category = "Area", meta = (ClampMin = "0.0"))
	float BurnDamagePerSecond = 10.f;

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

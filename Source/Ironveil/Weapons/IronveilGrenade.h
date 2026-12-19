#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Items/ThrowableDefinition.h"
#include "IronveilGrenade.generated.h"

class AController;
class UProjectileMovementComponent;
class USphereComponent;
class UStaticMeshComponent;
class UThrowableDefinition;

/**
 * A thrown grenade. The server spawns and launches it (AIronveilCharacter::ServerThrow); it flies and bounces off the
 * world (not off players), replicating its movement, and bursts after its fuse. The burst is resolved on the server:
 * every character within the blast radius whose body or head the blast can reach (walls and other bodies shield) takes
 * damage falling off with distance, through UDamagePipeline, credited to the thrower. Then the server tears it off
 * and every machine plays the explosion where it last saw the grenade (AIronveilExplosionEffect).
 */
UCLASS()
class IRONVEIL_API AIronveilGrenade : public AActor
{
	GENERATED_BODY()

public:
	AIronveilGrenade();

	/** Server: arms the fuse and sets it flying. */
	void Launch(TSubclassOf<UThrowableDefinition> InDefinition, AController* InThrower, const FVector& Velocity);

	/** Server: the throwable it was thrown as, for the elimination report. */
	TSubclassOf<UThrowableDefinition> GetDefinitionClass() const { return Definition; }

	/**
	 * Where a grenade thrown from Start at Velocity goes, by the same rules as its own movement: gravity, a sphere of
	 * its size meeting the world, each bounce losing speed as its movement component does, until it comes to rest or
	 * the fuse runs out. OutPath is its flight (with every bounce), OutRest where it explodes.
	 */
	static void PredictFlight(const UWorld* World, const AActor* Thrower, FVector Start, FVector Velocity, float FuseSeconds, TArray<FVector>& OutPath, FVector& OutRest, FVector& OutRestNormal,
		bool bStopAtFirstHit = false);

	virtual void TornOff() override;

protected:
	virtual void BeginPlay() override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

private:
	UFUNCTION()
	void HandleBounce(const FHitResult& ImpactResult, const FVector& ImpactVelocity);

	void Explode();
	void ApplyBlastDamage(const UThrowableDefinition& Throwable) const;
	/** Server: blinds everyone who can see the flash, for longer the closer they are and the more they face it. */
	void ApplyFlash(const UThrowableDefinition& Throwable) const;
	/** Server: leaves the smoke cloud or the fire where it went off. */
	void SpawnAreaEffect(const UThrowableDefinition& Throwable) const;
	/** Tints the body for its kind: olive frag, grey smoke, black flashbang, red incendiary. */
	void ApplyLook();

	UFUNCTION()
	void OnRep_Effect();
	/** Every machine but a dedicated server: the explosion here, and the grenade gone. */
	void ShowExplosion();

	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<USphereComponent> Collision;

	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UStaticMeshComponent> Body;

	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UStaticMeshComponent> Fuze;

	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UProjectileMovementComponent> Movement;

	TSubclassOf<UThrowableDefinition> Definition;

	/** What it does when it goes off, so every machine shows the right thing. */
	UPROPERTY(ReplicatedUsing = OnRep_Effect)
	EThrowableEffect Effect = EThrowableEffect::Frag;
	TWeakObjectPtr<AController> Thrower;
	FTimerHandle FuseTimer;
	double LastBounceSoundTime = -1.0;
	bool bExploded = false;
};

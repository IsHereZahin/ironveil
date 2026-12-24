#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Items/ThrowableDefinition.h"
#include "IronveilGrenade.generated.h"

class AController;
class UMaterialInterface;
class UProjectileMovementComponent;
class USphereComponent;
class UStaticMesh;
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

	/** Where a throwable's model hangs so that its middle lies at At (in the parent's space), turned by Turn. */
	static FTransform CentreModel(const UStaticMesh* Model, const FRotator& Turn, const FVector& At);

	virtual void Tick(float DeltaSeconds) override;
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
	/** Every machine but a dedicated server: the model of what was thrown. */
	void ApplyLook();
	/** Lays the model round the grenade's middle, turned as far as it has tumbled. */
	void PlaceBody();
	EThrowableEffect GetEffect() const;

	UFUNCTION()
	void OnRep_Definition();
	/** Every machine but a dedicated server: the explosion here, and the grenade gone. */
	void ShowExplosion();

	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<USphereComponent> Collision;

	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UStaticMeshComponent> Body;

	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UProjectileMovementComponent> Movement;

	/** What was thrown, so every machine shows the right thing in the air and when it goes off. */
	UPROPERTY(ReplicatedUsing = OnRep_Definition)
	TSubclassOf<UThrowableDefinition> Definition;

	/** The burst's materials, held from the throw on, so nothing is left to load at the bang. */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInterface>> BurstLooks;

	/** Degrees the model has turned end over end; it comes to rest lying on its side. */
	float Tumble = 0.f;
	FVector LastSeenAt = FVector::ZeroVector;
	TWeakObjectPtr<AController> Thrower;
	FTimerHandle FuseTimer;
	double LastBounceSoundTime = -1.0;
	bool bExploded = false;
};

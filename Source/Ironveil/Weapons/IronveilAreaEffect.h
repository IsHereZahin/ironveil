#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Items/ThrowableDefinition.h"
#include "IronveilAreaEffect.generated.h"

class AController;
class UMaterialBillboardComponent;
class UMaterialInstanceDynamic;
class UPointLightComponent;
class USphereComponent;

/**
 * What a smoke or incendiary grenade leaves where it went off, for its EffectSeconds. The server spawns it and every
 * machine draws it. Smoke: a cloud of soft billboards that thickens, hangs and thins out, with invisible spheres that
 * block sight (the Visibility channel bots see along) but not bullets. Fire: flames and a flickering light over a
 * patch of ground; the server burns everyone standing in it, through UDamagePipeline, credited to the thrower.
 */
UCLASS(NotPlaceable)
class IRONVEIL_API AIronveilAreaEffect : public AActor
{
	GENERATED_BODY()

public:
	AIronveilAreaEffect();

	/** Server: call between SpawnActorDeferred and FinishSpawning. */
	void Setup(EThrowableEffect InEffect, float InRadius, float InSeconds, float InBurnDamagePerSecond, AController* InThrower);

	/** Is Location inside a smoke cloud now? (Sight checks that do not trace, such as the HUD's labels.) */
	static bool IsInSmoke(const UWorld* World, const FVector& Location);

	virtual void Tick(float DeltaSeconds) override;

protected:
	virtual void BeginPlay() override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

private:
	void BuildSmoke();
	void BuildFire();
	/** Server, every half second: damages everyone in the flames. */
	void Burn();
	/** 0 to 1: how thick the cloud or how high the flames are at Age. */
	float GetStrength() const;

	UPROPERTY(Replicated)
	EThrowableEffect Effect = EThrowableEffect::Smoke;

	UPROPERTY(Replicated)
	float Radius = 600.f;

	UPROPERTY(Replicated)
	float Seconds = 18.f;

	float BurnDamagePerSecond = 0.f;
	TWeakObjectPtr<AController> Thrower;
	FTimerHandle BurnTimer;
	float Age = 0.f;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialBillboardComponent>> Puffs;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInstanceDynamic>> PuffLooks;

	/** Each puff's full size and its drift, set when built. */
	TArray<FVector4f> PuffShapes;

	UPROPERTY(Transient)
	TArray<TObjectPtr<USphereComponent>> SightBlockers;

	UPROPERTY(Transient)
	TObjectPtr<UPointLightComponent> FireLight;
};

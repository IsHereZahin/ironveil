#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "WeaponEffects.generated.h"

class UDecalComponent;
class UMaterialBillboardComponent;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class USoundBase;
class UStaticMeshComponent;

/**
 * The weapon effects' art, drawn in code by the IronveilContent commandlet (/Game/Weapons/Effects) and loaded once by
 * path. Each is null where it was never generated, and the effect using it is then skipped.
 */
namespace IronveilWeaponEffects
{
	UMaterialInterface* MuzzleFlashMaterial();
	UMaterialInterface* PuffMaterial();
	/** The ring a wading character's movement spreads over the water (AWaterRipple). */
	UMaterialInterface* RippleMaterial();
	UMaterialInterface* BulletHoleMaterial();
	UMaterialInterface* BrassMaterial();

	/** The synthesized impact and case sounds (IronveilContent, /Game/Weapons/Sounds); null where never generated. */
	USoundBase* ImpactSound(bool bBody);
	USoundBase* CaseSound();
	/** Grenades: the blast, the pin pulled as the throw is aimed, and a bounce off the ground. */
	USoundBase* ExplosionSound();
	USoundBase* GrenadePinSound();
	USoundBase* GrenadeBounceSound();
	/** Plays Sound at Location with its pitch varied a little; nothing without a sound. */
	void PlaySound(const UObject* WorldContext, USoundBase* Sound, const FVector& Location, float Volume = 1.f);

	/** Close enough to this machine's view for a small effect to be worth spawning (spent cases on a phone). */
	bool IsNearLocalView(const UWorld* World, const FVector& Location, float MaxDistance);
}

/** What a shot hit, for its impact effect. */
enum class EWeaponImpactKind : uint8
{
	/** A wall, the floor, a crate: dust, a spark and a bullet hole. */
	Surface,
	/** A character's hitbox: a puff of blood, no hole. */
	Body
};

/**
 * One shot's impact: a puff (dust off a surface, blood off a body), a spark off a surface, and a bullet hole that fades
 * after a while. Cosmetic and local to each machine; past a limit the oldest impacts are removed, so sustained fire
 * never piles up decals on a phone.
 */
UCLASS(NotPlaceable)
class IRONVEIL_API AWeaponImpact : public AActor
{
	GENERATED_BODY()

public:
	AWeaponImpact();

	void Initialize(const FHitResult& Hit, EWeaponImpactKind Kind);

	virtual void Tick(float DeltaSeconds) override;

private:
	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UMaterialBillboardComponent> Puff;

	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UMaterialBillboardComponent> Spark;

	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UDecalComponent> Hole;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> PuffLook;

	float Age = 0.f;
	float PuffLifetime = 0.f;
	float PuffStartSize = 0.f;
	float PuffEndSize = 0.f;
	float SparkLifetime = 0.f;
};

/**
 * A spent case thrown from the ejection port: brass, spinning, bouncing once or twice off the ground, then gone.
 * Cosmetic and local; it moves itself (no physics body) and past a limit the oldest are removed.
 */
UCLASS(NotPlaceable)
class IRONVEIL_API AWeaponShellCasing : public AActor
{
	GENERATED_BODY()

public:
	AWeaponShellCasing();

	void Launch(const FVector& InVelocity, const FVector& InSpinAxis, float InSpinDegreesPerSecond);

	virtual void Tick(float DeltaSeconds) override;

private:
	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UStaticMeshComponent> Mesh;

	FVector Velocity = FVector::ZeroVector;
	FVector SpinAxis = FVector::UpVector;
	float SpinSpeed = 0.f;
	int32 Bounces = 0;
};

/**
 * A grenade's blast, cosmetic and local to each machine: a white flash, an orange fireball, a column of smoke rising
 * and spreading, a scorch on the ground that fades, the bang, and a jolt to the local player's camera when close.
 */
UCLASS(NotPlaceable)
class IRONVEIL_API AIronveilExplosionEffect : public AActor
{
	GENERATED_BODY()

public:
	AIronveilExplosionEffect();

	void Play();

	virtual void Tick(float DeltaSeconds) override;

private:
	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UMaterialBillboardComponent> Flash;

	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UMaterialBillboardComponent> Core;

	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UMaterialBillboardComponent> Fireball;

	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UMaterialBillboardComponent> Smoke;

	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UDecalComponent> Scorch;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> FireballLook;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> SmokeLook;

	float Age = 0.f;
};

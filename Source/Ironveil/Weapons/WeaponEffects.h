#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "WeaponEffects.generated.h"

class UDecalComponent;
class UMaterialBillboardComponent;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class USoundBase;
class UStaticMesh;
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
	/** A burst's flash, its billows of fire, smoke and dust and its thrown earth (one sheet), and the burn it leaves on the ground. */
	UMaterialInterface* BlastFlashMaterial();
	UMaterialInterface* BlastMaterial();
	UMaterialInterface* ScorchMaterial();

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
 * after a while. Cosmetic and local to each machine. Kept and shown again by UShotEffectsSubsystem, so everything about
 * the last impact is set anew by Show.
 */
UCLASS(NotPlaceable)
class IRONVEIL_API AWeaponImpact : public AActor
{
	GENERATED_BODY()

public:
	AWeaponImpact();

	void Show(const FHitResult& Hit, EWeaponImpactKind Kind);
	/** Still to be seen, its hole included; otherwise free for the next shot. */
	bool IsShowing() const;

	virtual void Tick(float DeltaSeconds) override;

private:
	void Rest();

	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UMaterialBillboardComponent> Puff;

	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UMaterialBillboardComponent> Spark;

	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UDecalComponent> Hole;

	/** The puff's colour and strength, made once. */
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> PuffLook;

	float Age = 0.f;
	float PuffLifetime = 0.f;
	float PuffStartSize = 0.f;
	float PuffEndSize = 0.f;
	float SparkLifetime = 0.f;

	FTimerHandle RestTimer;
};

/** One spent case leaving the weapon (AWeaponShellCasing::Launch). */
struct FCaseThrow
{
	/** The weapon's case (FWeaponPresentation::CaseMesh), standing on its Z axis with its middle at its pivot. */
	UStaticMesh* Model = nullptr;
	/** Whom it flies past without touching. */
	const AActor* Shooter = nullptr;
	/** The ejection port. */
	FVector From = FVector::ZeroVector;
	float Scale = 1.f;
	FVector Velocity = FVector::ZeroVector;
	FVector SpinAxis = FVector::UpVector;
	float SpinDegreesPerSecond = 0.f;
	/**
	 * Thrown by the player looking over the sights: the port is a hand's breadth from the eye, where a real case would
	 * fly past as large as the target, so it is never drawn larger than a small mark on the screen.
	 */
	bool bBesideTheEye = false;
};

/**
 * A spent case thrown from the ejection port, spinning, bouncing once or twice off the ground, then gone.
 * Cosmetic and local; it moves itself (no physics body). Kept and thrown again by UShotEffectsSubsystem, so everything
 * about the last case is set anew by Launch.
 */
UCLASS(NotPlaceable)
class IRONVEIL_API AWeaponShellCasing : public AActor
{
	GENERATED_BODY()

public:
	AWeaponShellCasing();

	void Launch(const FCaseThrow& Throw);
	/** Still flying or lying there; otherwise free for the next shot. */
	bool IsShowing() const;

	virtual void Tick(float DeltaSeconds) override;

private:
	void Rest();
	/** Beside the eye it is drawn only so large (FCaseThrow::bBesideTheEye); further off it has its own size. */
	void FitToView();

	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UStaticMeshComponent> Mesh;

	/** Its whole length and half its thickness (cm), at its own scale. */
	float Length = 1.f;
	float HalfWidth = 0.5f;
	float FullScale = 1.f;
	bool bBesideTheEye = false;
	FVector Velocity = FVector::ZeroVector;
	FVector SpinAxis = FVector::UpVector;
	float SpinSpeed = 0.f;
	int32 Bounces = 0;
	TWeakObjectPtr<const AActor> Shooter;

	FTimerHandle RestTimer;
};

/** One flat picture of a burst, turned to the viewer: where it goes and how it swells and thins (cm and seconds). */
struct FBlastPuff
{
	/** Its middle when it appears, and how far it has gone from there by the end, slowing down on the way. */
	FVector From = FVector::ZeroVector;
	FVector Travel = FVector::ZeroVector;
	float Start = 0.f;
	float Life = 1.f;
	float StartWidth = 100.f;
	float EndWidth = 200.f;
	/** Its height as a share of its width. */
	float Tallness = 1.f;
	FLinearColor Color = FLinearColor::White;
	float Opacity = 1.f;
	/** How brightly it burns when it appears; it cools as it grows. */
	float Heat = 0.f;
	/** Which picture of the sheet (IronveilWeaponEffectsContent), and how far it is turned in its square (degrees). */
	int32 Picture = 0;
	float Roll = 0.f;
	/** Thrown earth: it stands upright on From, rises and falls back, instead of travelling. */
	bool bStanding = false;
};

/**
 * A grenade's blast, cosmetic and local to each machine: a white flash, a short fireball in thrown earth, a ring of
 * dust running out over the ground and two billows of smoke above it, a burn on the ground that fades, the bang, and a
 * jolt to the local player's camera when close. All over but the burn in two and a half seconds. The pictures are
 * plain squares on one material, a draw each, cheap enough for a phone.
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
	/** What bursts over open ground (Normal its slope) or, without ground near, in the air. */
	void ComposeBurst(const FVector& Middle, const FVector& Foot, const FVector& Normal, bool bOnGround);
	void AddPuff(const FBlastPuff& Puff, UMaterialInterface* Look, float NearerToView);
	/** Each picture at its place, size and strength for Age, facing the local camera. */
	void ShowPuffs();

	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UDecalComponent> Scorch;

	/** One square for each entry of Puffs. */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMeshComponent>> PuffMeshes;

	TArray<FBlastPuff> Puffs;
	/** The height of the ground under the burst, where the billows' feet fade out. */
	float GroundZ = 0.f;
	float Age = 0.f;
};

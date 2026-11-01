#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "IronveilWeapon.generated.h"

class AIronveilCharacter;
class UEquipmentComponent;
class USoundBase;
class UStaticMeshComponent;
class UWeaponDefinition;

UENUM()
enum class EWeaponState : uint8
{
	Equipping,
	Idle,
	Reloading
};

/** Everything a delivery subclass needs to resolve one shot. */
struct FWeaponFireContext
{
	/** Where the shooter is looking from (camera or eyes) and toward, before spread. */
	FVector ViewOrigin = FVector::ZeroVector;
	FVector AimDirection = FVector::ForwardVector;

	/** Where tracers start; cosmetic only. */
	FVector MuzzleLocation = FVector::ZeroVector;

	/** Spread cone half-angle in degrees. */
	float SpreadDegrees = 0.f;

	/** Seeds the spread so the server can reproduce the exact pellet directions (Phase 2 validation). */
	int32 Seed = 0;
};

/**
 * Base weapon behaviour shared by every delivery type: fire modes, fire rate, magazine and reload, equip time,
 * spread and bloom, recoil, and cosmetics. Numbers come from a UWeaponDefinition; subclasses implement ExecuteShot
 * (hitscan now; projectile, melee and throwables later).
 */
UCLASS(Abstract)
class IRONVEIL_API AIronveilWeapon : public AActor
{
	GENERATED_BODY()

public:
	AIronveilWeapon();

	/** Server: called by UEquipmentComponent between SpawnActorDeferred and FinishSpawning. */
	void InitializeFromDefinition(TSubclassOf<UWeaponDefinition> InDefinition);

	void OnEquipped(AIronveilCharacter* InOwner);
	void OnUnequipped();

	// Phase 2: StartFire/StartReload predict locally and send a Server RPC; the server re-runs the same checks.
	void StartFire();
	void StopFire();
	void StartReload();

	bool CanReload() const;

	const UWeaponDefinition* GetDefinition() const;
	int32 GetMagazineAmmo() const { return MagazineAmmo; }
	int32 GetReserveAmmo() const;
	EWeaponState GetWeaponState() const { return WeaponState; }
	float GetReloadProgress() const;

	/** Current spread half-angle in degrees, including stance and bloom. */
	float GetCurrentSpread() const;

	virtual void Tick(float DeltaSeconds) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	/** Resolves one shot (all pellets). Apply damage only with authority. */
	virtual void ExecuteShot(const FWeaponFireContext& Context) PURE_VIRTUAL(AIronveilWeapon::ExecuteShot, );

	/** Cosmetic tracer and impact marker. Never runs on a dedicated server. */
	void PlayShotCosmetics(const FVector& Start, const FVector& End, bool bHitSomething) const;

	AIronveilCharacter* GetOwningCharacter() const { return OwningCharacter.Get(); }

	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<USceneComponent> WeaponRoot;

	/** Seen only by the owner, attached to the first-person camera. */
	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UStaticMeshComponent> FirstPersonMesh;

	/** Seen by everyone else, attached to the body. */
	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UStaticMeshComponent> ThirdPersonMesh;

	UPROPERTY(EditDefaultsOnly, Category = "Presentation")
	FVector FirstPersonHipOffset = FVector(38.f, 14.f, -14.f);

	UPROPERTY(EditDefaultsOnly, Category = "Presentation")
	FVector FirstPersonAimOffset = FVector(30.f, 0.f, -7.f);

	UPROPERTY(EditDefaultsOnly, Category = "Presentation", meta = (ClampMin = "0.0"))
	float AimOffsetInterpSpeed = 18.f;

private:
	void HandleRefireTimer();
	void FireShot();
	bool BuildFireContext(FWeaponFireContext& OutContext) const;
	void ApplyRecoil();
	void FinishReload();
	void FinishEquip();
	void ClearTimers();
	void PlaySound(const TSoftObjectPtr<USoundBase>& Sound) const;
	bool ShouldPlayCosmetics() const;
	FVector GetMuzzleLocation() const;
	UEquipmentComponent* GetEquipment() const;

	UPROPERTY(Replicated)
	TSubclassOf<UWeaponDefinition> DefinitionClass;

	UPROPERTY(Replicated)
	int32 MagazineAmmo = 0;

	UPROPERTY(Replicated)
	EWeaponState WeaponState = EWeaponState::Equipping;

	TWeakObjectPtr<AIronveilCharacter> OwningCharacter;

	FTimerHandle RefireTimer;
	FTimerHandle ReloadTimer;
	FTimerHandle EquipTimer;

	double LastShotTime = -1000.0;
	double ReloadStartTime = 0.0;
	float CurrentBloom = 0.f;
	int32 ShotCounter = 0;
	int32 BurstShotsRemaining = 0;
	bool bTriggerHeld = false;
};

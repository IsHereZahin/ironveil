#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "Items/ItemDefinition.h"
#include "WeaponDefinition.generated.h"

class AIronveilWeapon;
class UAmmoDefinition;
class UAnimInstance;
class UAnimMontage;
class USoundBase;
class UStaticMesh;

UENUM()
enum class EWeaponFireMode : uint8
{
	SemiAuto,
	Burst,
	FullAuto
};

/** Where a weapon is carried. A participant holds at most one weapon per slot. */
UENUM()
enum class EWeaponSlot : uint8
{
	Primary,
	Sidearm,
	Count UMETA(Hidden)
};

/** Rate of fire, magazine, timings and reach. */
USTRUCT()
struct IRONVEIL_API FWeaponFiringStats
{
	GENERATED_BODY()

	UPROPERTY(EditDefaultsOnly, Category = "Firing")
	EWeaponFireMode FireMode = EWeaponFireMode::FullAuto;

	UPROPERTY(EditDefaultsOnly, Category = "Firing", meta = (ClampMin = "1.0"))
	float RoundsPerMinute = 600.f;

	UPROPERTY(EditDefaultsOnly, Category = "Firing", meta = (ClampMin = "1", EditCondition = "FireMode == EWeaponFireMode::Burst"))
	int32 BurstCount = 3;

	UPROPERTY(EditDefaultsOnly, Category = "Firing", meta = (ClampMin = "1"))
	int32 MagazineSize = 30;

	UPROPERTY(EditDefaultsOnly, Category = "Firing", meta = (ClampMin = "1"))
	int32 AmmoPerShot = 1;

	/** Traces per shot; above 1 for shotguns. */
	UPROPERTY(EditDefaultsOnly, Category = "Firing", meta = (ClampMin = "1"))
	int32 PelletsPerShot = 1;

	UPROPERTY(EditDefaultsOnly, Category = "Firing", meta = (ClampMin = "0.0", Units = "s"))
	float ReloadDuration = 2.f;

	UPROPERTY(EditDefaultsOnly, Category = "Firing", meta = (ClampMin = "0.0", Units = "s"))
	float EquipDuration = 0.4f;

	UPROPERTY(EditDefaultsOnly, Category = "Firing", meta = (ClampMin = "100.0", Units = "cm"))
	float MaxRange = 15000.f;

	float GetShotInterval() const { return 60.f / FMath::Max(RoundsPerMinute, 1.f); }
};

/** Source-side damage: base amount, type, distance falloff and hit-zone multipliers. */
USTRUCT()
struct IRONVEIL_API FWeaponDamageStats
{
	GENERATED_BODY()

	UPROPERTY(EditDefaultsOnly, Category = "Damage", meta = (ClampMin = "0.0"))
	float BaseDamage = 20.f;

	UPROPERTY(EditDefaultsOnly, Category = "Damage", meta = (Categories = "Damage.Type"))
	FGameplayTag DamageType;

	/** Multiplier per hit zone; zones not listed use 1.0. */
	UPROPERTY(EditDefaultsOnly, Category = "Damage", meta = (Categories = "HitZone"))
	TMap<FGameplayTag, float> HitZoneMultipliers;

	UPROPERTY(EditDefaultsOnly, Category = "Damage", meta = (ClampMin = "0.0", Units = "cm"))
	float FalloffStartRange = 3000.f;

	UPROPERTY(EditDefaultsOnly, Category = "Damage", meta = (ClampMin = "0.0", Units = "cm"))
	float FalloffEndRange = 7000.f;

	UPROPERTY(EditDefaultsOnly, Category = "Damage", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float MinFalloffMultiplier = 0.7f;

	float GetZoneMultiplier(const FGameplayTag& Zone) const;
	float GetFalloffMultiplier(float Distance) const;
};

/** Spread cone (degrees, half-angle) and bloom that grows while firing. */
USTRUCT()
struct IRONVEIL_API FWeaponAccuracyStats
{
	GENERATED_BODY()

	UPROPERTY(EditDefaultsOnly, Category = "Accuracy", meta = (ClampMin = "0.0", Units = "deg"))
	float HipSpread = 1.8f;

	UPROPERTY(EditDefaultsOnly, Category = "Accuracy", meta = (ClampMin = "0.0", Units = "deg"))
	float AimSpread = 0.25f;

	UPROPERTY(EditDefaultsOnly, Category = "Accuracy", meta = (ClampMin = "0.0", Units = "deg"))
	float BloomPerShot = 0.2f;

	UPROPERTY(EditDefaultsOnly, Category = "Accuracy", meta = (ClampMin = "0.0", Units = "deg"))
	float MaxBloom = 2.f;

	UPROPERTY(EditDefaultsOnly, Category = "Accuracy", meta = (ClampMin = "0.0"))
	float BloomRecoveryPerSecond = 5.f;

	UPROPERTY(EditDefaultsOnly, Category = "Accuracy", meta = (ClampMin = "1.0"))
	float MovingMultiplier = 1.5f;

	UPROPERTY(EditDefaultsOnly, Category = "Accuracy", meta = (ClampMin = "1.0"))
	float AirborneMultiplier = 3.f;

	/** Crouching steadies the weapon. */
	UPROPERTY(EditDefaultsOnly, Category = "Accuracy", meta = (ClampMin = "0.1", ClampMax = "1.0"))
	float CrouchMultiplier = 0.75f;
};

/** View kick applied to the shooter. Cosmetic/feel only; spread is what decides where shots go. */
USTRUCT()
struct IRONVEIL_API FWeaponRecoilStats
{
	GENERATED_BODY()

	UPROPERTY(EditDefaultsOnly, Category = "Recoil", meta = (Units = "deg"))
	float PitchPerShot = 0.35f;

	/** Random yaw kick in [-YawRange, YawRange]. */
	UPROPERTY(EditDefaultsOnly, Category = "Recoil", meta = (ClampMin = "0.0", Units = "deg"))
	float YawRange = 0.12f;

	UPROPERTY(EditDefaultsOnly, Category = "Recoil", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float AimMultiplier = 0.6f;
};

/** Cosmetic references. Soft so a dedicated server never loads them. */
USTRUCT()
struct IRONVEIL_API FWeaponPresentation
{
	GENERATED_BODY()

	UPROPERTY(EditDefaultsOnly, Category = "Presentation")
	TSoftObjectPtr<USoundBase> FireSound;

	UPROPERTY(EditDefaultsOnly, Category = "Presentation")
	TSoftObjectPtr<USoundBase> ReloadSound;

	/** The model in the character's hand and on weapon pickups. Without one a tinted placeholder block is shown. */
	UPROPERTY(EditDefaultsOnly, Category = "Presentation")
	TSoftObjectPtr<UStaticMesh> WorldMesh;

	UPROPERTY(EditDefaultsOnly, Category = "Presentation", meta = (ClampMin = "0.1"))
	float WorldMeshScale = 1.f;

	/** Tint of the placeholder block when there is no WorldMesh. */
	UPROPERTY(EditDefaultsOnly, Category = "Presentation")
	FLinearColor PlaceholderColor = FLinearColor(0.08f, 0.08f, 0.09f);

	/** The character's animation blueprint while this weapon is in hand (how the body holds and carries it). */
	UPROPERTY(EditDefaultsOnly, Category = "Presentation")
	TSoftClassPtr<UAnimInstance> CharacterAnimClass;

	/** Upper-body montages, stretched to the weapon's reload and equip times. */
	UPROPERTY(EditDefaultsOnly, Category = "Presentation")
	TSoftObjectPtr<UAnimMontage> FireMontage;

	UPROPERTY(EditDefaultsOnly, Category = "Presentation")
	TSoftObjectPtr<UAnimMontage> ReloadMontage;

	UPROPERTY(EditDefaultsOnly, Category = "Presentation")
	TSoftObjectPtr<UAnimMontage> EquipMontage;

	/** Magnifications the scope steps through with Zoom; it opens at the first. Values above 1. */
	UPROPERTY(EditDefaultsOnly, Category = "Presentation")
	TArray<float> ScopeZoomLevels = { 1.5f };
};

/**
 * Everything that makes one weapon different from another. The actor class (WeaponClass) supplies behaviour such
 * as hitscan or projectile delivery; this definition supplies the numbers.
 */
UCLASS(Abstract)
class IRONVEIL_API UWeaponDefinition : public UItemDefinition
{
	GENERATED_BODY()

public:
	UWeaponDefinition();

	UPROPERTY(EditDefaultsOnly, Category = "Weapon")
	TSubclassOf<AIronveilWeapon> WeaponClass;

	UPROPERTY(EditDefaultsOnly, Category = "Weapon")
	EWeaponSlot Slot = EWeaponSlot::Primary;

	UPROPERTY(EditDefaultsOnly, Category = "Weapon")
	TSubclassOf<UAmmoDefinition> AmmoType;

	UPROPERTY(EditDefaultsOnly, Category = "Weapon")
	FWeaponFiringStats Firing;

	UPROPERTY(EditDefaultsOnly, Category = "Weapon")
	FWeaponDamageStats Damage;

	UPROPERTY(EditDefaultsOnly, Category = "Weapon")
	FWeaponAccuracyStats Accuracy;

	UPROPERTY(EditDefaultsOnly, Category = "Weapon")
	FWeaponRecoilStats Recoil;

	UPROPERTY(EditDefaultsOnly, Category = "Weapon")
	FWeaponPresentation Presentation;
};

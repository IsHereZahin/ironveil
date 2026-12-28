#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "Items/ItemDefinition.h"
#include "WeaponDefinition.generated.h"

class AIronveilWeapon;
class UAmmoDefinition;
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

	/** Bringing the weapon from where it is carried to the hand, ready to fire. */
	UPROPERTY(EditDefaultsOnly, Category = "Firing", meta = (ClampMin = "0.0", Units = "s"))
	float EquipDuration = 0.4f;

	/** Putting the weapon back where it is carried; the next weapon's equip time starts after it. */
	UPROPERTY(EditDefaultsOnly, Category = "Firing", meta = (ClampMin = "0.0", Units = "s"))
	float HolsterDuration = 0.3f;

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

	/** This many rounds of a burst fly before the spread opens, as Free Fire's crosshair stands still for its rifle's first five. */
	UPROPERTY(EditDefaultsOnly, Category = "Accuracy", meta = (ClampMin = "1"))
	int32 SteadyShots = 1;

	/**
	 * Free Fire's first round: once the weapon has settled (no bloom left and SettleSeconds since the last shot), the
	 * first shot's spread is scaled by this, so a tap goes where the crosshair is and only a held burst spreads. 1 for a
	 * shotgun, whose spread is its pellets' pattern.
	 */
	UPROPERTY(EditDefaultsOnly, Category = "Accuracy", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float FirstShotSpreadScale = 0.2f;

	UPROPERTY(EditDefaultsOnly, Category = "Accuracy", meta = (ClampMin = "0.0", Units = "s"))
	float SettleSeconds = 0.3f;

	/**
	 * Spread multiplier at a run (the character's walk-speed cap). Slower movement gets proportionally less, so
	 * stepping or walking while aiming costs little; as in Free Fire, a running player still hits at close range.
	 */
	UPROPERTY(EditDefaultsOnly, Category = "Accuracy", meta = (ClampMin = "1.0"))
	float MovingMultiplier = 1.4f;

	/** Spread multiplier at a full sprint; between a run and a sprint it climbs on from MovingMultiplier. */
	UPROPERTY(EditDefaultsOnly, Category = "Accuracy", meta = (ClampMin = "1.0"))
	float SprintMultiplier = 1.9f;

	UPROPERTY(EditDefaultsOnly, Category = "Accuracy", meta = (ClampMin = "1.0"))
	float AirborneMultiplier = 2.2f;

	/** Crouching steadies the weapon. */
	UPROPERTY(EditDefaultsOnly, Category = "Accuracy", meta = (ClampMin = "0.1", ClampMax = "1.0"))
	float CrouchMultiplier = 0.75f;

	/** Lying down steadies it more (instead of CrouchMultiplier). */
	UPROPERTY(EditDefaultsOnly, Category = "Accuracy", meta = (ClampMin = "0.1", ClampMax = "1.0"))
	float ProneMultiplier = 0.55f;

	/** Scales the project's shot assistance (UIronveilSettings::ShotAssist) for this weapon; 0 turns it off (a sniper rifle). */
	UPROPERTY(EditDefaultsOnly, Category = "Accuracy", meta = (ClampMin = "0.0", ClampMax = "2.0"))
	float ShotAssistScale = 1.f;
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

	/**
	 * The share of each kick the view settles back by itself, as Free Fire's guns do: a held burst stays near where it
	 * began instead of climbing over the target. The rest stays, so a long burst still rises a little.
	 */
	UPROPERTY(EditDefaultsOnly, Category = "Recoil", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float RecoveryShare = 0.85f;

	/** How fast it settles: the share of what is left that returns each second (as a rate). The rifle's is gone before its next round. */
	UPROPERTY(EditDefaultsOnly, Category = "Recoil", meta = (ClampMin = "0.0"))
	float RecoverySpeed = 14.f;

	/** How hard a shot pushes the shooter's picture, or the sight in front of his eye: 1 is a full push (AIronveilCharacter::AddFireKick). */
	UPROPERTY(EditDefaultsOnly, Category = "Recoil", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float ViewKick = 1.f;
};

/** Cosmetic references. Soft so a dedicated server never loads them. */
USTRUCT()
struct IRONVEIL_API FWeaponPresentation
{
	GENERATED_BODY()

	/** Played at the muzzle for every shot, a little higher or lower each time. Its attenuation makes it 3D. */
	UPROPERTY(EditDefaultsOnly, Category = "Presentation")
	TSoftObjectPtr<USoundBase> FireSound;

	UPROPERTY(EditDefaultsOnly, Category = "Presentation")
	TSoftObjectPtr<USoundBase> ReloadSound;

	/** The trigger pulled on an empty magazine with nothing to reload from. */
	UPROPERTY(EditDefaultsOnly, Category = "Presentation")
	TSoftObjectPtr<USoundBase> DryFireSound;

	/** When the hand takes the weapon from where it is carried, and when it puts it back. */
	UPROPERTY(EditDefaultsOnly, Category = "Presentation")
	TSoftObjectPtr<USoundBase> DrawSound;

	UPROPERTY(EditDefaultsOnly, Category = "Presentation")
	TSoftObjectPtr<USoundBase> HolsterSound;

	/** The model in the character's hand and on weapon pickups. Without one a tinted placeholder block is shown. */
	UPROPERTY(EditDefaultsOnly, Category = "Presentation")
	TSoftObjectPtr<UStaticMesh> WorldMesh;

	UPROPERTY(EditDefaultsOnly, Category = "Presentation", meta = (ClampMin = "0.1"))
	float WorldMeshScale = 1.f;

	/** The spent case it throws out with each shot, and how much larger than its model (one model serves alike calibres). */
	UPROPERTY(EditDefaultsOnly, Category = "Presentation")
	TSoftObjectPtr<UStaticMesh> CaseMesh;

	UPROPERTY(EditDefaultsOnly, Category = "Presentation", meta = (ClampMin = "0.1"))
	float CaseScale = 1.f;

	/** Tint of the placeholder block when there is no WorldMesh. */
	UPROPERTY(EditDefaultsOnly, Category = "Presentation")
	FLinearColor PlaceholderColor = FLinearColor(0.08f, 0.08f, 0.09f);

	/** The silhouette the HUD shows for this weapon: Rifle, Pistol or SMG (IronveilIcons::ForWeapon). */
	UPROPERTY(EditDefaultsOnly, Category = "Presentation")
	FName HudIcon = TEXT("Rifle");

	/** How the body holds this weapon: one of the body anim blueprint's hold styles (UIronveilAnimInstance::HoldStyles). */
	UPROPERTY(EditDefaultsOnly, Category = "Presentation")
	FName HoldStyle = TEXT("Rifle");

	/**
	 * How far the left hand goes from where the hold style's clip puts it, on to this weapon's guard, along the model's own
	 * axes (X to the gun's left, Y along the barrel, Z up). The clips hold the rifle and the pistol: those need none.
	 */
	UPROPERTY(EditDefaultsOnly, Category = "Presentation", meta = (Units = "cm"))
	FVector LeftHandShift = FVector::ZeroVector;

	/** Upper-body montages; the reload is stretched to the weapon's reload time. */
	UPROPERTY(EditDefaultsOnly, Category = "Presentation")
	TSoftObjectPtr<UAnimMontage> FireMontage;

	UPROPERTY(EditDefaultsOnly, Category = "Presentation")
	TSoftObjectPtr<UAnimMontage> ReloadMontage;

	/** The model without what a reload takes off it, about the same pivot. None when nothing comes off. */
	UPROPERTY(EditDefaultsOnly, Category = "Presentation")
	TSoftObjectPtr<UStaticMesh> OpenMesh;

	/** What the left hand carries during a reload, the magazine or a round, and where that sits in the weapon from the model's pivot. */
	UPROPERTY(EditDefaultsOnly, Category = "Presentation")
	TSoftObjectPtr<UStaticMesh> ReloadMesh;

	UPROPERTY(EditDefaultsOnly, Category = "Presentation")
	FTransform ReloadMeshSpot;

	/** Where the left hand (its bone, hand_l) is then, from the model's pivot along its axes. The reload's clip is made to it. */
	UPROPERTY(EditDefaultsOnly, Category = "Presentation")
	FTransform ReloadHand;

	/** When the hand takes it and when it lets it go, in turn, as shares of the reload. */
	UPROPERTY(EditDefaultsOnly, Category = "Presentation")
	TArray<float> ReloadHandTimes;

	/** Throwing a grenade with this weapon in the right hand: the left arm cocks, holds while aiming, then throws. */
	UPROPERTY(EditDefaultsOnly, Category = "Presentation")
	TSoftObjectPtr<UAnimMontage> ThrowMontage;

	/** The body bone the weapon rides on while carried but not in hand (across the back, in a thigh holster). */
	UPROPERTY(EditDefaultsOnly, Category = "Presentation")
	FName CarryBone;

	/**
	 * Where the model's pivot (its grip) sits while carried, in the body's rest pose and component space (X to the
	 * body's left, Y forward, Z up). It then moves with CarryBone. The hand reaches here to draw and put away.
	 */
	UPROPERTY(EditDefaultsOnly, Category = "Presentation")
	FTransform CarryTransform;

	/**
	 * A material slot of the body that already shows this weapon carried (a holstered pistol modelled on). On a body
	 * with it, that part stands in for the model while carried and is hidden while the weapon is out.
	 */
	UPROPERTY(EditDefaultsOnly, Category = "Presentation")
	FName CarriedBodyPart;

	/** Magnifications the scope steps through with Zoom; it opens at the first. Values above 1. */
	UPROPERTY(EditDefaultsOnly, Category = "Presentation")
	TArray<float> ScopeZoomLevels = { 1.5f };

	/**
	 * How far in front of the eye the sight stands while aiming over it: close for a stock at the shoulder, an arm's length for a
	 * pistol. The nearer, the larger the window the enemy is looked for in. Nearer than this, the charging handle and the folded
	 * sights of some guns would reach the camera at a full kick.
	 */
	UPROPERTY(EditDefaultsOnly, Category = "Presentation", meta = (ClampMin = "8.0", Units = "cm"))
	float SightDistance = 18.f;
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

	/** The attachment slots it has (IronveilAttachments::Bit of each EAttachmentSlot). */
	UPROPERTY(EditDefaultsOnly, Category = "Attachments")
	uint8 AttachmentSlots = 0;

	/** The strongest sight it takes (a pistol a red dot, a sniper rifle an 8x). */
	UPROPERTY(EditDefaultsOnly, Category = "Attachments", meta = (ClampMin = "1.0"))
	float MaxSightZoom = 4.f;
};

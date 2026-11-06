#include "Definitions/IronveilStarterDefinitions.h"

#include "Animation/AnimMontage.h"
#include "Engine/StaticMesh.h"
#include "Sound/SoundBase.h"
#include "Weapons/HitscanWeapon.h"

#define LOCTEXT_NAMESPACE "IronveilStarterDefinitions"

namespace
{
	// Epic's sample weapon models (Content/Weapons) and the animation assets the IronveilContent commandlet builds
	// (Content/Characters/Animations). Loaded by path, so DefaultGame.ini always cooks those folders.
	const TCHAR* RifleMeshPath = TEXT("/Game/Weapons/Rifle/Meshes/SM_Rifle.SM_Rifle");
	const TCHAR* PistolMeshPath = TEXT("/Game/Weapons/Pistol/Meshes/SM_Pistol.SM_Pistol");

	/** Points a weapon at one of the body's hold styles ("Rifle" or "Pistol") and that style's generated montages. */
	void UseAnimationSet(FWeaponPresentation& Presentation, const TCHAR* Set)
	{
		const FString Root = TEXT("/Game/Characters/Animations");
		Presentation.HoldStyle = Set;
		auto MontagePath = [&Root, Set](const TCHAR* Action)
		{
			return TSoftObjectPtr<UAnimMontage>(FSoftObjectPath(FString::Printf(TEXT("%s/AM_%s_%s.AM_%s_%s"), *Root, Set, Action, Set, Action)));
		};
		Presentation.FireMontage = MontagePath(TEXT("Fire"));
		Presentation.ReloadMontage = MontagePath(TEXT("Reload"));
		Presentation.ThrowMontage = MontagePath(TEXT("Throw"));
	}

	/** One of the synthesized weapon sounds the IronveilContent commandlet generates (Content/Weapons/Sounds). */
	TSoftObjectPtr<USoundBase> WeaponSound(const TCHAR* Name)
	{
		return TSoftObjectPtr<USoundBase>(FSoftObjectPath(FString::Printf(TEXT("/Game/Weapons/Sounds/%s.%s"), Name, Name)));
	}

	/** The fire sound, and the reload, dry-fire, draw and put-away sounds every weapon of a kind shares. */
	void UseSounds(FWeaponPresentation& Presentation, const TCHAR* Fire, const TCHAR* Reload)
	{
		Presentation.FireSound = WeaponSound(Fire);
		Presentation.ReloadSound = WeaponSound(Reload);
		Presentation.DryFireSound = WeaponSound(TEXT("S_DryFire"));
		Presentation.DrawSound = WeaponSound(TEXT("S_Draw"));
		Presentation.HolsterSound = WeaponSound(TEXT("S_Holster"));
	}

	// Carry spots, in the body's rest pose (X to the body's left, Y forward, Z up), fitted to the mannequins. The
	// models' pivots are their grips, with the barrel along +Y.

	/**
	 * Slung across the back: grip behind the right hip, muzzle up past the left shoulder, flat against the back. It
	 * rides on spine_04, the chest bone, so it turns as the upper back does.
	 */
	void CarryOnBack(FWeaponPresentation& Presentation)
	{
		Presentation.CarryBone = TEXT("spine_04");
		Presentation.CarryTransform = FTransform(FRotator(0.f, -90.f, -55.f), FVector(-8.f, -16.f, 118.f));
	}

	/** Muzzle down on the outside of the right thigh. */
	void CarryInThighHolster(FWeaponPresentation& Presentation)
	{
		Presentation.CarryBone = TEXT("thigh_r");
		Presentation.CarryTransform = FTransform(FRotator(0.f, 0.f, 90.f), FVector(-19.5f, -2.3f, 86.f));
	}
}

UAmmoDef_Rifle::UAmmoDef_Rifle()
{
	DisplayName = LOCTEXT("RifleAmmo", "Rifle Rounds");
	MaxCarried = 240;
}

UAmmoDef_Pistol::UAmmoDef_Pistol()
{
	DisplayName = LOCTEXT("PistolAmmo", "Pistol Rounds");
	MaxCarried = 150;
}

UWeaponDef_AssaultRifle::UWeaponDef_AssaultRifle()
{
	DisplayName = LOCTEXT("AssaultRifle", "Assault Rifle");
	WeaponClass = AHitscanWeapon::StaticClass();
	AmmoType = UAmmoDef_Rifle::StaticClass();

	Firing.FireMode = EWeaponFireMode::FullAuto;
	Firing.RoundsPerMinute = 600.f;
	Firing.MagazineSize = 30;
	Firing.ReloadDuration = 2.1f;
	Firing.EquipDuration = 0.4f;
	Firing.HolsterDuration = 0.35f;
	Firing.MaxRange = 15000.f;

	Damage.BaseDamage = 20.f;
	Damage.FalloffStartRange = 3000.f;
	Damage.FalloffEndRange = 7000.f;
	Damage.MinFalloffMultiplier = 0.7f;

	Accuracy.HipSpread = 1.3f;
	Accuracy.AimSpread = 0.15f;
	Accuracy.BloomPerShot = 0.14f;
	Accuracy.MaxBloom = 1.4f;
	Accuracy.BloomRecoveryPerSecond = 7.f;

	Recoil.PitchPerShot = 0.3f;
	Recoil.YawRange = 0.08f;
	Recoil.AimMultiplier = 0.6f;

	Presentation.WorldMesh = TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(RifleMeshPath));
	UseAnimationSet(Presentation, TEXT("Rifle"));
	CarryOnBack(Presentation);
	UseSounds(Presentation, TEXT("S_Rifle_Fire"), TEXT("S_Rifle_Reload"));
	Presentation.ScopeZoomLevels = { 2.f, 4.f };
}

UWeaponDef_Pistol::UWeaponDef_Pistol()
{
	DisplayName = LOCTEXT("Pistol", "Pistol");
	WeaponClass = AHitscanWeapon::StaticClass();
	AmmoType = UAmmoDef_Pistol::StaticClass();
	Slot = EWeaponSlot::Sidearm;

	Firing.FireMode = EWeaponFireMode::SemiAuto;
	Firing.RoundsPerMinute = 400.f;
	Firing.MagazineSize = 12;
	Firing.ReloadDuration = 1.5f;
	Firing.EquipDuration = 0.25f;
	Firing.HolsterDuration = 0.25f;
	Firing.MaxRange = 8000.f;

	Damage.BaseDamage = 26.f;
	Damage.FalloffStartRange = 2000.f;
	Damage.FalloffEndRange = 4500.f;
	Damage.MinFalloffMultiplier = 0.65f;

	Accuracy.HipSpread = 0.9f;
	Accuracy.AimSpread = 0.12f;
	Accuracy.BloomPerShot = 0.4f;
	Accuracy.MaxBloom = 1.8f;
	Accuracy.BloomRecoveryPerSecond = 8.f;

	Recoil.PitchPerShot = 0.8f;
	Recoil.YawRange = 0.18f;
	Recoil.AimMultiplier = 0.6f;

	Presentation.PlaceholderColor = FLinearColor(0.32f, 0.32f, 0.36f);
	Presentation.WorldMesh = TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(PistolMeshPath));
	UseAnimationSet(Presentation, TEXT("Pistol"));
	Presentation.HudIcon = TEXT("Pistol");
	CarryInThighHolster(Presentation);
	UseSounds(Presentation, TEXT("S_Pistol_Fire"), TEXT("S_Pistol_Reload"));
	Presentation.ScopeZoomLevels = { 1.25f };
}

UWeaponDef_SMG::UWeaponDef_SMG()
{
	DisplayName = LOCTEXT("SMG", "SMG");
	WeaponClass = AHitscanWeapon::StaticClass();
	AmmoType = UAmmoDef_Pistol::StaticClass();

	Firing.FireMode = EWeaponFireMode::FullAuto;
	Firing.RoundsPerMinute = 900.f;
	Firing.MagazineSize = 25;
	Firing.ReloadDuration = 1.8f;
	Firing.EquipDuration = 0.35f;
	Firing.HolsterDuration = 0.3f;
	Firing.MaxRange = 9000.f;

	Damage.BaseDamage = 15.f;
	Damage.FalloffStartRange = 1500.f;
	Damage.FalloffEndRange = 3500.f;
	Damage.MinFalloffMultiplier = 0.6f;

	Accuracy.HipSpread = 1.8f;
	Accuracy.AimSpread = 0.4f;
	Accuracy.BloomPerShot = 0.12f;
	Accuracy.MaxBloom = 1.8f;
	Accuracy.BloomRecoveryPerSecond = 8.f;

	Recoil.PitchPerShot = 0.22f;
	Recoil.YawRange = 0.12f;
	Recoil.AimMultiplier = 0.6f;

	Presentation.PlaceholderColor = FLinearColor(0.36f, 0.26f, 0.12f);
	// No SMG model exists yet: a shorter rifle reads as a different, lighter gun.
	Presentation.WorldMesh = TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(RifleMeshPath));
	Presentation.WorldMeshScale = 0.85f;
	UseAnimationSet(Presentation, TEXT("Rifle"));
	CarryOnBack(Presentation);
	UseSounds(Presentation, TEXT("S_SMG_Fire"), TEXT("S_Rifle_Reload"));
	Presentation.HudIcon = TEXT("SMG");
	Presentation.ScopeZoomLevels = { 1.5f };
}

UArmorDef_Plate::UArmorDef_Plate()
{
	DisplayName = LOCTEXT("ArmorPlate", "Armour Plate");
	ArmorAmount = 50.f;
}

UHealingDef_Medkit::UHealingDef_Medkit()
{
	DisplayName = LOCTEXT("Medkit", "Medkit");
	HealAmount = 50.f;
	UseDuration = 3.f;
}

UThrowableDef_FragGrenade::UThrowableDef_FragGrenade()
{
	DisplayName = LOCTEXT("FragGrenade", "Frag Grenade");
}

UBackpackDef_Level1::UBackpackDef_Level1()
{
	DisplayName = LOCTEXT("BackpackLevel1", "Backpack Lv1");
	Level = 1;
	CapacityMultiplier = 1.5f;
}

UBackpackDef_Level2::UBackpackDef_Level2()
{
	DisplayName = LOCTEXT("BackpackLevel2", "Backpack Lv2");
	Level = 2;
	CapacityMultiplier = 2.f;
}

UBackpackDef_Level3::UBackpackDef_Level3()
{
	DisplayName = LOCTEXT("BackpackLevel3", "Backpack Lv3");
	Level = 3;
	CapacityMultiplier = 2.5f;
}

#undef LOCTEXT_NAMESPACE

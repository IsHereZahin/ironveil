#include "Definitions/IronveilStarterDefinitions.h"

#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Engine/StaticMesh.h"
#include "Weapons/HitscanWeapon.h"

#define LOCTEXT_NAMESPACE "IronveilStarterDefinitions"

namespace
{
	// Epic's sample weapon models (Content/Weapons) and the animation assets the IronveilContent commandlet builds
	// (Content/Characters/Animations). Loaded by path, so DefaultGame.ini always cooks those folders.
	const TCHAR* RifleMeshPath = TEXT("/Game/Weapons/Rifle/Meshes/SM_Rifle.SM_Rifle");
	const TCHAR* PistolMeshPath = TEXT("/Game/Weapons/Pistol/Meshes/SM_Pistol.SM_Pistol");

	/** Points a weapon at one of the generated animation sets ("Rifle" or "Pistol"). */
	void UseAnimationSet(FWeaponPresentation& Presentation, const TCHAR* Set)
	{
		const FString Root = TEXT("/Game/Characters/Animations");
		Presentation.CharacterAnimClass = TSoftClassPtr<UAnimInstance>(FSoftObjectPath(FString::Printf(TEXT("%s/ABP_Ironveil%s.ABP_Ironveil%s_C"), *Root, Set, Set)));
		auto MontagePath = [&Root, Set](const TCHAR* Action)
		{
			return TSoftObjectPtr<UAnimMontage>(FSoftObjectPath(FString::Printf(TEXT("%s/AM_%s_%s.AM_%s_%s"), *Root, Set, Action, Set, Action)));
		};
		Presentation.FireMontage = MontagePath(TEXT("Fire"));
		Presentation.ReloadMontage = MontagePath(TEXT("Reload"));
		Presentation.EquipMontage = MontagePath(TEXT("Equip"));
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
	Firing.MaxRange = 15000.f;

	Damage.BaseDamage = 20.f;
	Damage.FalloffStartRange = 3000.f;
	Damage.FalloffEndRange = 7000.f;
	Damage.MinFalloffMultiplier = 0.7f;

	Accuracy.HipSpread = 1.8f;
	Accuracy.AimSpread = 0.25f;
	Accuracy.BloomPerShot = 0.2f;
	Accuracy.MaxBloom = 2.f;
	Accuracy.BloomRecoveryPerSecond = 5.f;

	Recoil.PitchPerShot = 0.35f;
	Recoil.YawRange = 0.12f;
	Recoil.AimMultiplier = 0.6f;

	Presentation.WorldMesh = TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(RifleMeshPath));
	UseAnimationSet(Presentation, TEXT("Rifle"));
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
	Firing.MaxRange = 8000.f;

	Damage.BaseDamage = 26.f;
	Damage.FalloffStartRange = 2000.f;
	Damage.FalloffEndRange = 4500.f;
	Damage.MinFalloffMultiplier = 0.65f;

	Accuracy.HipSpread = 1.2f;
	Accuracy.AimSpread = 0.2f;
	Accuracy.BloomPerShot = 0.5f;
	Accuracy.MaxBloom = 2.5f;
	Accuracy.BloomRecoveryPerSecond = 6.f;

	Recoil.PitchPerShot = 0.9f;
	Recoil.YawRange = 0.25f;
	Recoil.AimMultiplier = 0.6f;

	Presentation.PlaceholderColor = FLinearColor(0.32f, 0.32f, 0.36f);
	Presentation.WorldMesh = TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(PistolMeshPath));
	UseAnimationSet(Presentation, TEXT("Pistol"));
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
	Firing.MaxRange = 9000.f;

	Damage.BaseDamage = 15.f;
	Damage.FalloffStartRange = 1500.f;
	Damage.FalloffEndRange = 3500.f;
	Damage.MinFalloffMultiplier = 0.6f;

	Accuracy.HipSpread = 2.4f;
	Accuracy.AimSpread = 0.6f;
	Accuracy.BloomPerShot = 0.15f;
	Accuracy.MaxBloom = 2.5f;
	Accuracy.BloomRecoveryPerSecond = 6.f;

	Recoil.PitchPerShot = 0.25f;
	Recoil.YawRange = 0.18f;
	Recoil.AimMultiplier = 0.6f;

	Presentation.PlaceholderColor = FLinearColor(0.36f, 0.26f, 0.12f);
	// No SMG model exists yet: a shorter rifle reads as a different, lighter gun.
	Presentation.WorldMesh = TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(RifleMeshPath));
	Presentation.WorldMeshScale = 0.85f;
	UseAnimationSet(Presentation, TEXT("Rifle"));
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

#undef LOCTEXT_NAMESPACE

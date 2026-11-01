#include "Definitions/IronveilStarterDefinitions.h"

#include "Weapons/HitscanWeapon.h"

#define LOCTEXT_NAMESPACE "IronveilStarterDefinitions"

UAmmoDef_Rifle::UAmmoDef_Rifle()
{
	DisplayName = LOCTEXT("RifleAmmo", "Rifle Rounds");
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
}

#undef LOCTEXT_NAMESPACE

#include "Definitions/IronveilStarterDefinitions.h"

#include "Animation/AnimMontage.h"
#include "Engine/StaticMesh.h"
#include "Sound/SoundBase.h"
#include "Weapons/HitscanWeapon.h"

#define LOCTEXT_NAMESPACE "IronveilStarterDefinitions"

namespace
{
	using namespace IronveilAttachments;

	// The models the IronveilItems commandlet builds (Content/Items/Models) and the animation assets the IronveilContent
	// commandlet builds (Content/Characters/Animations) are loaded by path, so DefaultGame.ini always cooks those folders.

	/** An item's model, lying as it would on the ground. */
	TSoftObjectPtr<UStaticMesh> ItemModel(const TCHAR* Name)
	{
		return TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(FString::Printf(TEXT("/Game/Items/Models/SM_Item_%s.SM_Item_%s"), Name, Name)));
	}

	/** A gun's model: grip at the pivot, barrel along +Y. */
	TSoftObjectPtr<UStaticMesh> GunModel(const TCHAR* Name)
	{
		return TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(FString::Printf(TEXT("/Game/Items/Models/SM_Gun_%s.SM_Gun_%s"), Name, Name)));
	}

	/** A spent case's model: Rifle, Pistol or Shotgun, standing on its base's axis. */
	TSoftObjectPtr<UStaticMesh> CaseModel(const TCHAR* Name)
	{
		return TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(FString::Printf(TEXT("/Game/Items/Models/SM_Case_%s.SM_Case_%s"), Name, Name)));
	}

	/** Owner: the hold style, or the gun when the clip is made to it alone. */
	TSoftObjectPtr<UAnimMontage> WeaponMontage(const TCHAR* Owner, const TCHAR* Action)
	{
		return TSoftObjectPtr<UAnimMontage>(FSoftObjectPath(FString::Printf(TEXT("/Game/Characters/Animations/AM_%s_%s.AM_%s_%s"), Owner, Action, Owner, Action)));
	}

	/** Points a weapon at one of the body's hold styles ("Rifle" or "Pistol") and that style's generated montages; its kick is the gun's own. */
	void UseAnimationSet(FWeaponPresentation& Presentation, const TCHAR* Set, const TCHAR* Gun)
	{
		Presentation.HoldStyle = Set;
		Presentation.FireMontage = WeaponMontage(Gun, TEXT("Fire"));
		Presentation.ThrowMontage = WeaponMontage(Set, TEXT("Throw"));
	}

	/** How the left hand holds a long gun's magazine: from its left, the fingers round its front edge and the thumb along its side. */
	const FQuat HandOnMagazine(0.5981, 0.7303, 0.1551, -0.2913);

	/** The left hand pulls the magazine off, has it down to the belt and pushes a full one home. Turn and Wrist: hand_l on it, from the gun's pivot. */
	void ReloadByMagazine(FWeaponPresentation& Presentation, const TCHAR* Gun, const FQuat& Turn, const FVector& Wrist)
	{
		Presentation.ReloadMontage = WeaponMontage(Gun, TEXT("Reload"));
		Presentation.OpenMesh = GunModel(*FString::Printf(TEXT("%s_Open"), Gun));
		Presentation.ReloadMesh = GunModel(*FString::Printf(TEXT("%s_Magazine"), Gun));
		Presentation.ReloadHand = FTransform(Turn.GetNormalized(), Wrist);
		Presentation.ReloadHandTimes = { 0.13f, 0.74f };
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
	 * Slung across the back: grip behind the right hip, muzzle up past the left shoulder, flat against the back and flat
	 * enough across it that muzzle and sights stay a hand's breadth clear of the hair when he leans into a sprint, turns
	 * his head or lifts it to crawl, and do not cover it from the side. It rides on spine_04, the chest bone, so it turns as
	 * the upper back does.
	 */
	void CarryOnBack(FWeaponPresentation& Presentation)
	{
		Presentation.CarryBone = TEXT("spine_04");
		Presentation.CarryTransform = FTransform(FRotator(0.f, -92.f, -36.f), FVector(-6.f, -17.5f, 113.f));
	}

	/** Muzzle down on the outside of the right thigh. */
	void CarryInThighHolster(FWeaponPresentation& Presentation)
	{
		Presentation.CarryBone = TEXT("thigh_r");
		Presentation.CarryTransform = FTransform(FRotator(0.f, 0.f, 90.f), FVector(-20.f, -9.2f, 85.5f));
	}

	void MakeArmor(UArmorDefinition& Armor, EArmorSlot Slot, int32 Level, float Reduction, float Durability, const TCHAR* Model)
	{
		Armor.Slot = Slot;
		Armor.Level = Level;
		Armor.DamageReduction = Reduction;
		Armor.MaxDurability = Durability;
		Armor.WorldModel = ItemModel(Model);
	}

	/** Smoke, flash and fire hurt no one with a blast and throw no one about. */
	void WithoutBlast(UThrowableDefinition& Throwable)
	{
		Throwable.MaxDamage = 0.f;
		Throwable.MinDamage = 0.f;
		Throwable.KnockbackRadius = 0.f;
		Throwable.MaxKnockbackDistance = 0.f;
		Throwable.MaxStackSize = 3;
		Throwable.MaxCarried = 3;
	}

	void MakeSight(UAttachmentDefinition& Sight, std::initializer_list<float> Zoom, float AimSpread, const TCHAR* Model)
	{
		Sight.Slot = EAttachmentSlot::Sight;
		Sight.ZoomLevels = Zoom;
		Sight.AimSpreadMultiplier = AimSpread;
		Sight.WorldModel = ItemModel(Model);
		Sight.MountedModel = Sight.WorldModel;
	}
}

// --- Ammunition.

UAmmoDef_Rifle::UAmmoDef_Rifle()
{
	DisplayName = LOCTEXT("RifleAmmo", "5.56 mm");
	MaxCarried = 240;
	Color = FLinearColor(0.42f, 0.72f, 0.3f);
	WorldModel = ItemModel(TEXT("Ammo556"));
}

UAmmoDef_Pistol::UAmmoDef_Pistol()
{
	DisplayName = LOCTEXT("PistolAmmo", "9 mm");
	MaxCarried = 150;
	Color = FLinearColor(0.95f, 0.76f, 0.22f);
	WorldModel = ItemModel(TEXT("Ammo9mm"));
}

UAmmoDef_Rifle762::UAmmoDef_Rifle762()
{
	DisplayName = LOCTEXT("Rifle762Ammo", "7.62 mm");
	MaxCarried = 120;
	Color = FLinearColor(0.86f, 0.5f, 0.24f);
	WorldModel = ItemModel(TEXT("Ammo762"));
}

UAmmoDef_Shotgun::UAmmoDef_Shotgun()
{
	DisplayName = LOCTEXT("ShotgunAmmo", "12 Gauge");
	MaxCarried = 40;
	Color = FLinearColor(0.82f, 0.16f, 0.13f);
	WorldModel = ItemModel(TEXT("Ammo12G"));
}

UAmmoDef_Magnum::UAmmoDef_Magnum()
{
	DisplayName = LOCTEXT("MagnumAmmo", ".338 Magnum");
	MaxCarried = 30;
	Color = FLinearColor(0.36f, 0.56f, 0.92f);
	WorldModel = ItemModel(TEXT("Ammo338"));
}

// --- Weapons.

UWeaponDef_AssaultRifle::UWeaponDef_AssaultRifle()
{
	DisplayName = LOCTEXT("AssaultRifle", "Assault Rifle");
	WeaponClass = AHitscanWeapon::StaticClass();
	AmmoType = UAmmoDef_Rifle::StaticClass();

	Firing.FireMode = EWeaponFireMode::FullAuto;
	// Free Fire's rifles fire about 400 a minute: single rounds that can be heard and seen. Five still down an unarmoured body.
	Firing.RoundsPerMinute = 450.f;
	Firing.MagazineSize = 30;
	Firing.ReloadDuration = 2.1f;
	Firing.EquipDuration = 0.3f;
	Firing.HolsterDuration = 0.2f;
	Firing.MaxRange = 15000.f;

	Damage.BaseDamage = 23.f;
	Damage.FalloffStartRange = 3000.f;
	Damage.FalloffEndRange = 7000.f;
	Damage.MinFalloffMultiplier = 0.7f;

	Accuracy.HipSpread = 0.85f;
	Accuracy.AimSpread = 0.1f;
	Accuracy.BloomPerShot = 0.13f;
	Accuracy.MaxBloom = 0.8f;
	Accuracy.BloomRecoveryPerSecond = 9.f;
	Accuracy.SteadyShots = 5;

	Recoil.PitchPerShot = 0.3f;
	Recoil.YawRange = 0.08f;
	// Scoped, the sight jumps and the target stays where it is.
	Recoil.AimMultiplier = 0.35f;
	Recoil.ViewKick = 0.36f;

	Presentation.WorldMesh = GunModel(TEXT("Rifle"));
	Presentation.CaseMesh = CaseModel(TEXT("Rifle"));
	UseAnimationSet(Presentation, TEXT("Rifle"), TEXT("Rifle"));
	ReloadByMagazine(Presentation, TEXT("Rifle"), HandOnMagazine, FVector(5.4f, 8.7f, -6.9f));
	CarryOnBack(Presentation);
	UseSounds(Presentation, TEXT("S_Rifle_Fire"), TEXT("S_Rifle_Reload"));
	// Iron sights; a sight attachment brings more.
	Presentation.ScopeZoomLevels = { 1.3f };
	AttachmentSlots = AllSlots;
	MaxSightZoom = 4.f;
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
	Firing.EquipDuration = 0.2f;
	Firing.HolsterDuration = 0.12f;
	Firing.MaxRange = 8000.f;

	Damage.BaseDamage = 26.f;
	Damage.FalloffStartRange = 2000.f;
	Damage.FalloffEndRange = 4500.f;
	Damage.MinFalloffMultiplier = 0.65f;

	Accuracy.HipSpread = 0.6f;
	Accuracy.AimSpread = 0.08f;
	Accuracy.BloomPerShot = 0.22f;
	Accuracy.MaxBloom = 1.f;
	Accuracy.BloomRecoveryPerSecond = 10.f;

	Recoil.PitchPerShot = 0.55f;
	Recoil.YawRange = 0.12f;
	Recoil.AimMultiplier = 0.6f;

	Presentation.PlaceholderColor = FLinearColor(0.32f, 0.32f, 0.36f);
	Presentation.WorldMesh = GunModel(TEXT("Pistol"));
	Presentation.CaseMesh = CaseModel(TEXT("Pistol"));
	UseAnimationSet(Presentation, TEXT("Pistol"), TEXT("Pistol"));
	// Its foot on the open palm.
	ReloadByMagazine(Presentation, TEXT("Pistol"), FQuat(0.3500, 0.6628, -0.5130, -0.4184), FVector(8.2f, -7.2f, -8.3f));
	Presentation.HudIcon = TEXT("Pistol");
	Presentation.SightDistance = 30.f;
	CarryInThighHolster(Presentation);
	UseSounds(Presentation, TEXT("S_Pistol_Fire"), TEXT("S_Pistol_Reload"));
	Presentation.ScopeZoomLevels = { 1.2f };
	AttachmentSlots = Bit(EAttachmentSlot::Sight) | Bit(EAttachmentSlot::Muzzle) | Bit(EAttachmentSlot::Magazine);
	MaxSightZoom = 1.25f;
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
	Firing.EquipDuration = 0.26f;
	Firing.HolsterDuration = 0.18f;
	Firing.MaxRange = 9000.f;

	Damage.BaseDamage = 15.f;
	Damage.FalloffStartRange = 1500.f;
	Damage.FalloffEndRange = 3500.f;
	Damage.MinFalloffMultiplier = 0.6f;

	Accuracy.HipSpread = 1.f;
	Accuracy.AimSpread = 0.25f;
	Accuracy.BloomPerShot = 0.11f;
	Accuracy.MaxBloom = 0.9f;
	Accuracy.BloomRecoveryPerSecond = 10.f;
	Accuracy.SteadyShots = 6;

	Recoil.PitchPerShot = 0.2f;
	Recoil.YawRange = 0.09f;
	Recoil.AimMultiplier = 0.35f;
	Recoil.ViewKick = 0.28f;

	Presentation.PlaceholderColor = FLinearColor(0.36f, 0.26f, 0.12f);
	Presentation.WorldMesh = GunModel(TEXT("SMG"));
	Presentation.CaseMesh = CaseModel(TEXT("Pistol"));
	UseAnimationSet(Presentation, TEXT("Rifle"), TEXT("SMG"));
	// Behind the hand stop of its short guard.
	Presentation.LeftHandShift = FVector(0.1f, -5.3f, 1.6f);
	ReloadByMagazine(Presentation, TEXT("SMG"), FQuat(0.5628, 0.7648, 0.1312, -0.2848), FVector(5.9f, 6.8f, -6.1f));
	CarryOnBack(Presentation);
	UseSounds(Presentation, TEXT("S_SMG_Fire"), TEXT("S_Rifle_Reload"));
	Presentation.HudIcon = TEXT("SMG");
	Presentation.ScopeZoomLevels = { 1.25f };
	AttachmentSlots = AllSlots;
	MaxSightZoom = 2.f;
}

UWeaponDef_Shotgun::UWeaponDef_Shotgun()
{
	DisplayName = LOCTEXT("Shotgun", "Shotgun");
	WeaponClass = AHitscanWeapon::StaticClass();
	AmmoType = UAmmoDef_Shotgun::StaticClass();

	// Pumped between shots: slow, and every pellet is a shot of its own.
	Firing.FireMode = EWeaponFireMode::SemiAuto;
	Firing.RoundsPerMinute = 70.f;
	Firing.MagazineSize = 5;
	Firing.PelletsPerShot = 8;
	Firing.ReloadDuration = 3.4f;
	Firing.EquipDuration = 0.34f;
	Firing.HolsterDuration = 0.2f;
	Firing.MaxRange = 3500.f;

	Damage.BaseDamage = 11.f;
	Damage.FalloffStartRange = 500.f;
	Damage.FalloffEndRange = 1800.f;
	Damage.MinFalloffMultiplier = 0.25f;

	Accuracy.HipSpread = 3.2f;
	Accuracy.AimSpread = 2.4f;
	Accuracy.BloomPerShot = 0.5f;
	Accuracy.MaxBloom = 1.f;
	Accuracy.BloomRecoveryPerSecond = 4.f;
	Accuracy.MovingMultiplier = 1.3f;
	Accuracy.SprintMultiplier = 1.6f;
	// The spread is the pellets' pattern: every shot keeps it.
	Accuracy.FirstShotSpreadScale = 1.f;

	Recoil.PitchPerShot = 1.2f;
	Recoil.YawRange = 0.3f;
	Recoil.AimMultiplier = 0.7f;

	Presentation.PlaceholderColor = FLinearColor(0.2f, 0.14f, 0.08f);
	Presentation.WorldMesh = GunModel(TEXT("Shotgun"));
	Presentation.CaseMesh = CaseModel(TEXT("Shotgun"));
	Presentation.HudIcon = TEXT("Shotgun");
	UseAnimationSet(Presentation, TEXT("Rifle"), TEXT("Shotgun"));
	// Round the pump.
	Presentation.LeftHandShift = FVector(1.f, -1.1f, 1.9f);
	// Three shells from the belt, one after the other, up through the gate ahead of the trigger guard.
	Presentation.ReloadMontage = WeaponMontage(TEXT("Shotgun"), TEXT("Reload"));
	Presentation.ReloadMesh = Presentation.CaseMesh;
	Presentation.ReloadMeshSpot = FTransform(FQuat(FVector::XAxisVector, FMath::DegreesToRadians(-76.0)), FVector(0.f, 13.2f, 5.f));
	Presentation.ReloadHand = FTransform(FQuat(-0.0670, 0.7654, -0.5333, -0.3538).GetNormalized(), FVector(5.f, 15.7f, -6.f));
	Presentation.ReloadHandTimes = { 0.16f, 0.3f, 0.42f, 0.56f, 0.68f, 0.82f };
	CarryOnBack(Presentation);
	UseSounds(Presentation, TEXT("S_Rifle_Fire"), TEXT("S_Rifle_Reload"));
	Presentation.ScopeZoomLevels = { 1.15f };
	AttachmentSlots = Bit(EAttachmentSlot::Sight) | Bit(EAttachmentSlot::Stock);
	MaxSightZoom = 1.5f;
}

UWeaponDef_DMR::UWeaponDef_DMR()
{
	DisplayName = LOCTEXT("DMR", "DMR");
	WeaponClass = AHitscanWeapon::StaticClass();
	AmmoType = UAmmoDef_Rifle762::StaticClass();

	Firing.FireMode = EWeaponFireMode::SemiAuto;
	Firing.RoundsPerMinute = 240.f;
	Firing.MagazineSize = 10;
	Firing.ReloadDuration = 2.6f;
	Firing.EquipDuration = 0.38f;
	Firing.HolsterDuration = 0.25f;
	Firing.MaxRange = 20000.f;

	Damage.BaseDamage = 42.f;
	Damage.FalloffStartRange = 6000.f;
	Damage.FalloffEndRange = 14000.f;
	Damage.MinFalloffMultiplier = 0.75f;

	Accuracy.HipSpread = 0.9f;
	Accuracy.AimSpread = 0.05f;
	Accuracy.BloomPerShot = 0.22f;
	Accuracy.MaxBloom = 0.9f;
	Accuracy.BloomRecoveryPerSecond = 6.f;
	Accuracy.ShotAssistScale = 0.7f;

	Recoil.PitchPerShot = 0.6f;
	Recoil.YawRange = 0.12f;
	Recoil.AimMultiplier = 0.6f;

	Presentation.PlaceholderColor = FLinearColor(0.18f, 0.2f, 0.14f);
	Presentation.WorldMesh = GunModel(TEXT("DMR"));
	Presentation.CaseMesh = CaseModel(TEXT("Rifle"));
	Presentation.CaseScale = 1.15f;
	Presentation.HudIcon = TEXT("DMR");
	UseAnimationSet(Presentation, TEXT("Rifle"), TEXT("DMR"));
	Presentation.LeftHandShift = FVector(0.25f, -0.7f, 2.f);
	ReloadByMagazine(Presentation, TEXT("DMR"), HandOnMagazine, FVector(5.6f, 6.7f, -4.6f));
	CarryOnBack(Presentation);
	UseSounds(Presentation, TEXT("S_Rifle_Fire"), TEXT("S_Rifle_Reload"));
	Presentation.ScopeZoomLevels = { 1.5f };
	AttachmentSlots = Bit(EAttachmentSlot::Sight) | Bit(EAttachmentSlot::Muzzle) | Bit(EAttachmentSlot::Magazine) | Bit(EAttachmentSlot::Stock);
	MaxSightZoom = 8.f;
}

UWeaponDef_Sniper::UWeaponDef_Sniper()
{
	DisplayName = LOCTEXT("Sniper", "Sniper Rifle");
	WeaponClass = AHitscanWeapon::StaticClass();
	AmmoType = UAmmoDef_Magnum::StaticClass();

	// A bolt worked between shots.
	Firing.FireMode = EWeaponFireMode::SemiAuto;
	Firing.RoundsPerMinute = 45.f;
	Firing.MagazineSize = 5;
	Firing.ReloadDuration = 3.2f;
	Firing.EquipDuration = 0.45f;
	Firing.HolsterDuration = 0.28f;
	Firing.MaxRange = 30000.f;

	Damage.BaseDamage = 80.f;
	Damage.FalloffStartRange = 20000.f;
	Damage.FalloffEndRange = 30000.f;
	Damage.MinFalloffMultiplier = 0.85f;

	Accuracy.HipSpread = 2.4f;
	// Unscoped, even a settled first shot keeps half its spread: a no-scope stays a gamble.
	Accuracy.FirstShotSpreadScale = 0.5f;
	Accuracy.AimSpread = 0.02f;
	Accuracy.BloomPerShot = 2.f;
	Accuracy.MaxBloom = 3.f;
	Accuracy.BloomRecoveryPerSecond = 2.f;
	Accuracy.ShotAssistScale = 0.f;

	Recoil.PitchPerShot = 2.4f;
	Recoil.YawRange = 0.3f;
	Recoil.AimMultiplier = 0.7f;

	Presentation.PlaceholderColor = FLinearColor(0.12f, 0.14f, 0.1f);
	Presentation.WorldMesh = GunModel(TEXT("Sniper"));
	Presentation.CaseMesh = CaseModel(TEXT("Rifle"));
	Presentation.CaseScale = 1.5f;
	Presentation.HudIcon = TEXT("Sniper");
	UseAnimationSet(Presentation, TEXT("Rifle"), TEXT("Sniper"));
	// Behind the bipod.
	Presentation.LeftHandShift = FVector(0.3f, -0.6f, 0.3f);
	ReloadByMagazine(Presentation, TEXT("Sniper"), HandOnMagazine, FVector(5.4f, 8.4f, -1.2f));
	CarryOnBack(Presentation);
	UseSounds(Presentation, TEXT("S_Rifle_Fire"), TEXT("S_Rifle_Reload"));
	Presentation.ScopeZoomLevels = { 1.5f };
	AttachmentSlots = Bit(EAttachmentSlot::Sight) | Bit(EAttachmentSlot::Muzzle) | Bit(EAttachmentSlot::Magazine) | Bit(EAttachmentSlot::Stock);
	MaxSightZoom = 8.f;
}

// --- Armour.

UArmorDef_HelmetLevel1::UArmorDef_HelmetLevel1()
{
	DisplayName = LOCTEXT("HelmetLevel1", "Helmet Lv1");
	MakeArmor(*this, EArmorSlot::Helmet, 1, 0.3f, 80.f, TEXT("Helmet1"));
}

UArmorDef_HelmetLevel2::UArmorDef_HelmetLevel2()
{
	DisplayName = LOCTEXT("HelmetLevel2", "Helmet Lv2");
	MakeArmor(*this, EArmorSlot::Helmet, 2, 0.4f, 150.f, TEXT("Helmet2"));
}

UArmorDef_HelmetLevel3::UArmorDef_HelmetLevel3()
{
	DisplayName = LOCTEXT("HelmetLevel3", "Helmet Lv3");
	MakeArmor(*this, EArmorSlot::Helmet, 3, 0.55f, 230.f, TEXT("Helmet3"));
}

UArmorDef_VestLevel1::UArmorDef_VestLevel1()
{
	DisplayName = LOCTEXT("VestLevel1", "Vest Lv1");
	MakeArmor(*this, EArmorSlot::Vest, 1, 0.3f, 200.f, TEXT("Vest1"));
}

UArmorDef_VestLevel2::UArmorDef_VestLevel2()
{
	DisplayName = LOCTEXT("VestLevel2", "Vest Lv2");
	MakeArmor(*this, EArmorSlot::Vest, 2, 0.4f, 220.f, TEXT("Vest2"));
}

UArmorDef_VestLevel3::UArmorDef_VestLevel3()
{
	DisplayName = LOCTEXT("VestLevel3", "Vest Lv3");
	MakeArmor(*this, EArmorSlot::Vest, 3, 0.55f, 250.f, TEXT("Vest3"));
}

// --- Healing.

UHealingDef_Bandage::UHealingDef_Bandage()
{
	DisplayName = LOCTEXT("Bandage", "Bandage");
	HealAmount = 15.f;
	HealCap = 75.f;
	UseDuration = 2.5f;
	MaxStackSize = 10;
	MaxCarried = 10;
	WorldModel = ItemModel(TEXT("Bandage"));
}

UHealingDef_FirstAid::UHealingDef_FirstAid()
{
	DisplayName = LOCTEXT("FirstAid", "First Aid Kit");
	HealAmount = 75.f;
	HealCap = 75.f;
	UseDuration = 5.f;
	MaxStackSize = 3;
	MaxCarried = 3;
	WorldModel = ItemModel(TEXT("FirstAid"));
}

UHealingDef_Medkit::UHealingDef_Medkit()
{
	DisplayName = LOCTEXT("Medkit", "Med Kit");
	HealAmount = 100.f;
	HealCap = 100.f;
	UseDuration = 7.f;
	MaxStackSize = 2;
	MaxCarried = 2;
	WorldModel = ItemModel(TEXT("Medkit"));
}

UHealingDef_EnergyDrink::UHealingDef_EnergyDrink()
{
	DisplayName = LOCTEXT("EnergyDrink", "Energy Drink");
	HealAmount = 25.f;
	HealCap = 100.f;
	OverTimeSeconds = 12.f;
	UseDuration = 2.f;
	MaxStackSize = 5;
	MaxCarried = 5;
	WorldModel = ItemModel(TEXT("EnergyDrink"));
}

// --- Throwables.

UThrowableDef_FragGrenade::UThrowableDef_FragGrenade()
{
	DisplayName = LOCTEXT("FragGrenade", "Frag Grenade");
	WorldModel = ItemModel(TEXT("Frag"));
}

UThrowableDef_Smoke::UThrowableDef_Smoke()
{
	DisplayName = LOCTEXT("SmokeGrenade", "Smoke Grenade");
	WithoutBlast(*this);
	Effect = EThrowableEffect::Smoke;
	AreaRadius = 700.f;
	EffectSeconds = 20.f;
	FuseSeconds = 2.f;
	WorldModel = ItemModel(TEXT("Smoke"));
}

UThrowableDef_Flash::UThrowableDef_Flash()
{
	DisplayName = LOCTEXT("Flashbang", "Flashbang");
	WithoutBlast(*this);
	Effect = EThrowableEffect::Flash;
	// How far the flash reaches, and the longest anyone facing it up close stays blinded.
	AreaRadius = 1800.f;
	EffectSeconds = 4.5f;
	FuseSeconds = 2.f;
	WorldModel = ItemModel(TEXT("Flash"));
}

UThrowableDef_Incendiary::UThrowableDef_Incendiary()
{
	DisplayName = LOCTEXT("Incendiary", "Incendiary");
	WithoutBlast(*this);
	Effect = EThrowableEffect::Fire;
	// It breaks where it lands and sets the ground alight; the fuse is only the longest it can fly.
	bBurstsOnImpact = true;
	AreaRadius = 400.f;
	EffectSeconds = 8.f;
	BurnDamagePerSecond = 10.f;
	FuseSeconds = 4.f;
	WorldModel = ItemModel(TEXT("Incendiary"));
}

// --- Backpacks.

UBackpackDef_Level1::UBackpackDef_Level1()
{
	DisplayName = LOCTEXT("BackpackLevel1", "Backpack Lv1");
	Level = 1;
	CapacityMultiplier = 1.5f;
	WorldModel = ItemModel(TEXT("Backpack1"));
}

UBackpackDef_Level2::UBackpackDef_Level2()
{
	DisplayName = LOCTEXT("BackpackLevel2", "Backpack Lv2");
	Level = 2;
	CapacityMultiplier = 2.f;
	WorldModel = ItemModel(TEXT("Backpack2"));
}

UBackpackDef_Level3::UBackpackDef_Level3()
{
	DisplayName = LOCTEXT("BackpackLevel3", "Backpack Lv3");
	Level = 3;
	CapacityMultiplier = 2.5f;
	WorldModel = ItemModel(TEXT("Backpack3"));
}

// --- Attachments.

UAttachmentDef_RedDot::UAttachmentDef_RedDot()
{
	DisplayName = LOCTEXT("RedDot", "Red Dot Sight");
	MakeSight(*this, { 1.25f }, 0.9f, TEXT("RedDot"));
	// Its frame fills 39% of a 20:9 picture's height, as in Free Fire; true to size it would be 25%.
	ScaleAtEye = 1.5f;
}

UAttachmentDef_Holo::UAttachmentDef_Holo()
{
	DisplayName = LOCTEXT("Holo", "Holographic Sight");
	MakeSight(*this, { 1.5f }, 0.9f, TEXT("Holo"));
}

UAttachmentDef_Scope2x::UAttachmentDef_Scope2x()
{
	DisplayName = LOCTEXT("Scope2x", "2× Scope");
	MakeSight(*this, { 2.f }, 0.85f, TEXT("Scope2x"));
}

UAttachmentDef_Scope4x::UAttachmentDef_Scope4x()
{
	DisplayName = LOCTEXT("Scope4x", "4× Scope");
	MakeSight(*this, { 4.f }, 0.8f, TEXT("Scope4x"));
}

UAttachmentDef_Scope8x::UAttachmentDef_Scope8x()
{
	DisplayName = LOCTEXT("Scope8x", "8× Scope");
	// Adjustable: opens at 4x, Zoom steps up to 8x.
	MakeSight(*this, { 4.f, 8.f }, 0.75f, TEXT("Scope8x"));
}

UAttachmentDef_Suppressor::UAttachmentDef_Suppressor()
{
	DisplayName = LOCTEXT("Suppressor", "Suppressor");
	Slot = EAttachmentSlot::Muzzle;
	bSuppressor = true;
	HipSpreadMultiplier = 0.95f;
	RecoilPitchMultiplier = 0.9f;
	WorldModel = ItemModel(TEXT("Suppressor"));
	MountedModel = WorldModel;
}

UAttachmentDef_ExtendedMag::UAttachmentDef_ExtendedMag()
{
	DisplayName = LOCTEXT("ExtendedMag", "Extended Magazine");
	Slot = EAttachmentSlot::Magazine;
	MagazineMultiplier = 1.5f;
	WorldModel = ItemModel(TEXT("ExtendedMag"));
}

UAttachmentDef_VerticalGrip::UAttachmentDef_VerticalGrip()
{
	DisplayName = LOCTEXT("VerticalGrip", "Vertical Grip");
	Slot = EAttachmentSlot::Grip;
	RecoilPitchMultiplier = 0.75f;
	WorldModel = ItemModel(TEXT("VerticalGrip"));
	HandDrop = 8.f;
	MountedModel = WorldModel;
}

UAttachmentDef_AngledGrip::UAttachmentDef_AngledGrip()
{
	DisplayName = LOCTEXT("AngledGrip", "Angled Grip");
	Slot = EAttachmentSlot::Grip;
	RecoilYawMultiplier = 0.6f;
	AimSpreadMultiplier = 0.9f;
	WorldModel = ItemModel(TEXT("AngledGrip"));
	HandDrop = 5.f;
	MountedModel = WorldModel;
}

UAttachmentDef_TacticalStock::UAttachmentDef_TacticalStock()
{
	DisplayName = LOCTEXT("TacticalStock", "Tactical Stock");
	Slot = EAttachmentSlot::Stock;
	BloomMultiplier = 0.8f;
	HipSpreadMultiplier = 0.85f;
	WorldModel = ItemModel(TEXT("TacticalStock"));
}

TArray<TSubclassOf<UItemDefinition>> IronveilItems::AllItems()
{
	return {
		UWeaponDef_AssaultRifle::StaticClass(), UWeaponDef_SMG::StaticClass(), UWeaponDef_Shotgun::StaticClass(), UWeaponDef_DMR::StaticClass(),
		UWeaponDef_Sniper::StaticClass(), UWeaponDef_Pistol::StaticClass(),
		UAmmoDef_Rifle::StaticClass(), UAmmoDef_Pistol::StaticClass(), UAmmoDef_Rifle762::StaticClass(), UAmmoDef_Shotgun::StaticClass(), UAmmoDef_Magnum::StaticClass(),
		UArmorDef_HelmetLevel1::StaticClass(), UArmorDef_HelmetLevel2::StaticClass(), UArmorDef_HelmetLevel3::StaticClass(),
		UArmorDef_VestLevel1::StaticClass(), UArmorDef_VestLevel2::StaticClass(), UArmorDef_VestLevel3::StaticClass(),
		UBackpackDef_Level1::StaticClass(), UBackpackDef_Level2::StaticClass(), UBackpackDef_Level3::StaticClass(),
		UHealingDef_Bandage::StaticClass(), UHealingDef_FirstAid::StaticClass(), UHealingDef_Medkit::StaticClass(), UHealingDef_EnergyDrink::StaticClass(),
		UThrowableDef_FragGrenade::StaticClass(), UThrowableDef_Smoke::StaticClass(), UThrowableDef_Flash::StaticClass(), UThrowableDef_Incendiary::StaticClass(),
		UAttachmentDef_RedDot::StaticClass(), UAttachmentDef_Holo::StaticClass(), UAttachmentDef_Scope2x::StaticClass(), UAttachmentDef_Scope4x::StaticClass(),
		UAttachmentDef_Scope8x::StaticClass(), UAttachmentDef_Suppressor::StaticClass(), UAttachmentDef_ExtendedMag::StaticClass(),
		UAttachmentDef_VerticalGrip::StaticClass(), UAttachmentDef_AngledGrip::StaticClass(), UAttachmentDef_TacticalStock::StaticClass(),
	};
}

#undef LOCTEXT_NAMESPACE

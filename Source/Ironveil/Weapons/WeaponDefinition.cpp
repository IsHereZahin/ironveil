#include "Weapons/WeaponDefinition.h"

#include "Core/IronveilGameplayTags.h"

float FWeaponDamageStats::GetZoneMultiplier(const FGameplayTag& Zone) const
{
	const float* Multiplier = HitZoneMultipliers.Find(Zone);
	return Multiplier ? *Multiplier : 1.f;
}

float FWeaponDamageStats::GetFalloffMultiplier(float Distance) const
{
	if (FalloffEndRange <= FalloffStartRange)
	{
		return Distance <= FalloffStartRange ? 1.f : MinFalloffMultiplier;
	}

	const float Alpha = FMath::Clamp((Distance - FalloffStartRange) / (FalloffEndRange - FalloffStartRange), 0.f, 1.f);
	return FMath::Lerp(1.f, MinFalloffMultiplier, Alpha);
}

UWeaponDefinition::UWeaponDefinition()
{
	ItemType = IronveilTags::Item_Type_Weapon;
	MaxStackSize = 1;

	Damage.DamageType = IronveilTags::Damage_Type_Ballistic;
	Damage.HitZoneMultipliers.Add(IronveilTags::HitZone_Head, 2.f);
	Damage.HitZoneMultipliers.Add(IronveilTags::HitZone_Body, 1.f);
	Damage.HitZoneMultipliers.Add(IronveilTags::HitZone_Limb, 0.75f);
}

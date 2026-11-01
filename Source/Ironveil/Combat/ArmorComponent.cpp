#include "Combat/ArmorComponent.h"

#include "Combat/DamageTypes.h"
#include "Core/IronveilGameplayTags.h"
#include "GameFramework/Actor.h"
#include "Net/UnrealNetwork.h"

UArmorComponent::UArmorComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(true);
}

void UArmorComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(UArmorComponent, Armor);
}

float UArmorComponent::AddArmor(float Amount)
{
	if (!HasOwnerAuthority() || Amount <= 0.f)
	{
		return 0.f;
	}
	const float Before = Armor;
	SetArmor(FMath::Min(Armor + Amount, MaxArmor));
	return Armor - Before;
}

float UArmorComponent::Absorb(const FDamageSpec& Spec, float Amount)
{
	// Falling out of the world is not something armour stops.
	if (!HasOwnerAuthority() || Armor <= 0.f || Amount <= 0.f || Spec.DamageType.MatchesTag(IronveilTags::Damage_Type_World))
	{
		return 0.f;
	}
	const float Absorbed = FMath::Min(Amount * AbsorbFraction, Armor);
	SetArmor(Armor - Absorbed);
	return Absorbed;
}

bool UArmorComponent::HasOwnerAuthority() const
{
	const AActor* Owner = GetOwner();
	return Owner && Owner->HasAuthority();
}

void UArmorComponent::SetArmor(float NewArmor)
{
	if (!FMath::IsNearlyEqual(NewArmor, Armor))
	{
		Armor = FMath::Max(NewArmor, 0.f);
		OnArmorChanged.Broadcast(this);
	}
}

void UArmorComponent::OnRep_Armor()
{
	OnArmorChanged.Broadcast(this);
}

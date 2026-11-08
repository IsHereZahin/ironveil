#include "Combat/ArmorComponent.h"

#include "Combat/DamageTypes.h"
#include "Core/IronveilGameplayTags.h"
#include "GameFramework/Actor.h"
#include "Net/UnrealNetwork.h"

int32 FWornArmor::GetLevel() const
{
	const UArmorDefinition* Definition = GetDefinition();
	return Definition ? Definition->Level : 0;
}

float FWornArmor::GetMaxDurability() const
{
	const UArmorDefinition* Definition = GetDefinition();
	return Definition ? Definition->MaxDurability : 0.f;
}

float FWornArmor::GetDurabilityNormalized() const
{
	const float Max = GetMaxDurability();
	return Max > 0.f ? FMath::Clamp(Durability / Max, 0.f, 1.f) : 0.f;
}

UArmorComponent::UArmorComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(true);
}

void UArmorComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(UArmorComponent, Helmet);
	DOREPLIFETIME(UArmorComponent, Vest);
}

bool UArmorComponent::IsBetter(TSubclassOf<UArmorDefinition> Item, float Durability) const
{
	const UArmorDefinition* Definition = Item ? GetDefault<UArmorDefinition>(Item) : nullptr;
	if (!Definition)
	{
		return false;
	}
	const FWornArmor& Worn = GetPiece(Definition->Slot);
	const float Offered = Durability > 0.f ? FMath::Min(Durability, Definition->MaxDurability) : Definition->MaxDurability;
	// A higher level always; the same level only with more left in it.
	return !Worn.Item || Definition->Level > Worn.GetLevel() || (Definition->Level == Worn.GetLevel() && Offered > Worn.Durability + 1.f);
}

bool UArmorComponent::Wear(TSubclassOf<UArmorDefinition> Item, float Durability, FWornArmor& OutRemoved)
{
	OutRemoved = FWornArmor();
	if (!HasOwnerAuthority() || !IsBetter(Item, Durability))
	{
		return false;
	}
	const UArmorDefinition* Definition = GetDefault<UArmorDefinition>(Item);
	FWornArmor& Piece = GetPieceForEdit(Definition->Slot);
	OutRemoved = Piece;
	Piece.Item = Item;
	Piece.Durability = Durability > 0.f ? FMath::Min(Durability, Definition->MaxDurability) : Definition->MaxDurability;
	OnArmorChanged.Broadcast(this);
	return true;
}

float UArmorComponent::Absorb(const FDamageSpec& Spec, float Amount)
{
	// Falling out of the world is not something armour stops, and nothing covers the arms and legs.
	if (!HasOwnerAuthority() || Amount <= 0.f || Spec.DamageType.MatchesTag(IronveilTags::Damage_Type_World) || Spec.HitZone.MatchesTag(IronveilTags::HitZone_Limb))
	{
		return 0.f;
	}
	FWornArmor& Piece = Spec.HitZone.MatchesTag(IronveilTags::HitZone_Head) ? Helmet : Vest;
	const UArmorDefinition* Definition = Piece.GetDefinition();
	if (!Definition || Piece.Durability <= 0.f)
	{
		return 0.f;
	}
	const float Absorbed = Amount * Definition->DamageReduction;
	Piece.Durability -= Amount;
	if (Piece.Durability <= 0.f)
	{
		// Broken: it falls apart rather than lying on the ground with nothing left.
		Piece = FWornArmor();
	}
	OnArmorChanged.Broadcast(this);
	return Absorbed;
}

TArray<FWornArmor> UArmorComponent::RemoveAll()
{
	TArray<FWornArmor> Removed;
	if (!HasOwnerAuthority())
	{
		return Removed;
	}
	for (FWornArmor* Piece : { &Helmet, &Vest })
	{
		if (Piece->Item)
		{
			Removed.Add(*Piece);
			*Piece = FWornArmor();
		}
	}
	if (Removed.Num() > 0)
	{
		OnArmorChanged.Broadcast(this);
	}
	return Removed;
}

bool UArmorComponent::HasOwnerAuthority() const
{
	const AActor* Owner = GetOwner();
	return Owner && Owner->HasAuthority();
}

void UArmorComponent::OnRep_Armor()
{
	OnArmorChanged.Broadcast(this);
}

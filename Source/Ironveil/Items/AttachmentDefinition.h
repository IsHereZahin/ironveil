#pragma once

#include "CoreMinimal.h"
#include "Items/ItemDefinition.h"
#include "AttachmentDefinition.generated.h"

/** Where on a weapon an attachment goes. A weapon takes at most one per slot. */
UENUM()
enum class EAttachmentSlot : uint8
{
	Sight,
	Muzzle,
	Magazine,
	Grip,
	Stock,
	Count UMETA(Hidden)
};

/** The attachment slots a weapon has, as bits (1 << EAttachmentSlot). */
namespace IronveilAttachments
{
	constexpr uint8 Bit(EAttachmentSlot Slot) { return static_cast<uint8>(1u << static_cast<uint8>(Slot)); }
	constexpr uint8 AllSlots = Bit(EAttachmentSlot::Sight) | Bit(EAttachmentSlot::Muzzle) | Bit(EAttachmentSlot::Magazine) | Bit(EAttachmentSlot::Grip) | Bit(EAttachmentSlot::Stock);
}

/**
 * A weapon attachment, carried in the inventory and mounted by the server on a carried weapon that takes it
 * (UEquipmentComponent assigns them, the primary weapon first). Its multipliers apply to the weapon it is on.
 */
UCLASS(Abstract)
class IRONVEIL_API UAttachmentDefinition : public UItemDefinition
{
	GENERATED_BODY()

public:
	UAttachmentDefinition();

	UPROPERTY(EditDefaultsOnly, Category = "Attachment")
	EAttachmentSlot Slot = EAttachmentSlot::Sight;

	/** A sight's magnifications in place of the weapon's own; the scope opens at the first. */
	UPROPERTY(EditDefaultsOnly, Category = "Attachment", meta = (EditCondition = "Slot == EAttachmentSlot::Sight"))
	TArray<float> ZoomLevels;

	/**
	 * How much larger the sight is drawn for the player who looks over it, about its foot on the rail: true to size, a small
	 * sight's window is too small to find an enemy in on a phone. Larger, it also stands clear above the weapon's own iron sights.
	 * Everybody else sees it at its true size.
	 */
	UPROPERTY(EditDefaultsOnly, Category = "Attachment", meta = (ClampMin = "1.0", ClampMax = "2.0", EditCondition = "Slot == EAttachmentSlot::Sight"))
	float ScaleAtEye = 1.f;

	/** Spread while aiming down the sight. */
	UPROPERTY(EditDefaultsOnly, Category = "Attachment", meta = (ClampMin = "0.1", ClampMax = "2.0"))
	float AimSpreadMultiplier = 1.f;

	/** Spread from the hip and while moving. */
	UPROPERTY(EditDefaultsOnly, Category = "Attachment", meta = (ClampMin = "0.1", ClampMax = "2.0"))
	float HipSpreadMultiplier = 1.f;

	/** How much each shot adds to the spread. */
	UPROPERTY(EditDefaultsOnly, Category = "Attachment", meta = (ClampMin = "0.1", ClampMax = "2.0"))
	float BloomMultiplier = 1.f;

	UPROPERTY(EditDefaultsOnly, Category = "Attachment", meta = (ClampMin = "0.1", ClampMax = "2.0"))
	float RecoilPitchMultiplier = 1.f;

	UPROPERTY(EditDefaultsOnly, Category = "Attachment", meta = (ClampMin = "0.1", ClampMax = "2.0"))
	float RecoilYawMultiplier = 1.f;

	/** The magazine holds this many times as many rounds (rounded). */
	UPROPERTY(EditDefaultsOnly, Category = "Attachment", meta = (ClampMin = "1.0", ClampMax = "2.0"))
	float MagazineMultiplier = 1.f;

	/** A suppressor: quieter shots that carry less far, and no muzzle flash. */
	UPROPERTY(EditDefaultsOnly, Category = "Attachment")
	bool bSuppressor = false;

	/** How much lower than on the bare guard the left hand holds a grip mounted under it. */
	UPROPERTY(EditDefaultsOnly, Category = "Attachment", meta = (ClampMin = "0.0", Units = "cm", EditCondition = "Slot == EAttachmentSlot::Grip"))
	float HandDrop = 0.f;

	/** The model shown on the weapon, beside the one a pickup lies as (WorldModel). */
	UPROPERTY(EditDefaultsOnly, Category = "Attachment")
	TSoftObjectPtr<UStaticMesh> MountedModel;
};

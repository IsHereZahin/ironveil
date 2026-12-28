#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "GearWidgets.generated.h"

class UProgressBar;
class USizeBox;
class UTextBlock;
struct FIronveilWeaponSlotView;

/**
 * One carried weapon as the HUD shows it, the same on PC and on a phone, straight on the scene with no plate:
 *  - in hand: the magazine's count as the HUD's largest number, beside it the reserve over the fire mode, the weapon's
 *    silhouette and the attachments mounted at the right, and one line along the bottom that is the magazine itself. The
 *    line empties as it is fired, turns amber in the last quarter and fills again as a reload goes; an empty magazine says
 *    "Reload" in the accent of the reload button, and only one with nothing left to load says "No rounds" in red, in the
 *    same words as the fire button;
 *  - carried: a smaller silhouette with what is loaded beside it, in a narrower card.
 */
UCLASS()
class IRONVEIL_API UWeaponCardWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	/** A holstered weapon's card, as a share of the width it has in hand. */
	static constexpr float CarriedWidthShare = 0.6f;

	/** Builds the card at CardSize (layout units); call once, before it is shown. */
	void Setup(const FVector2D& CardSize);
	/** With bQuiet no reload button calls for the empty magazine, which is quiet, dimmed or away itself: what the card says of it is amber. */
	void SetView(const FIronveilWeaponSlotView& View, bool bReloading, float ReloadProgress, bool bQuiet = false);
	/** The weapon on the back is the one to take now: it stands as bright as the one in hand. */
	void SetCalling(bool bCalling);

private:
	UWidget* BuildInHand(const FVector2D& CardSize);
	UWidget* BuildCarried(const FVector2D& CardSize);
	void UpdateInHand(const FIronveilWeaponSlotView& View, bool bReloading, float ReloadProgress, bool bQuiet);

	UPROPERTY(Transient)
	TObjectPtr<USizeBox> Sized;

	UPROPERTY(Transient)
	TObjectPtr<UWidget> InHandPanel;

	UPROPERTY(Transient)
	TObjectPtr<UWidget> CarriedPanel;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> MagazineText;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> ReserveText;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> TagText;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> WeaponIcon;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UTextBlock>> AttachmentIcons;

	/** The magazine's line. */
	UPROPERTY(Transient)
	TObjectPtr<UProgressBar> MagazineBar;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> CarriedCount;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> CarriedIcon;

	FVector2D Size = FVector2D::ZeroVector;
	TOptional<bool> ShownActive;
	TCHAR ShownIcon = 0;
	TArray<TCHAR, TInlineAllocator<5>> ShownAttachments;
};

/**
 * The gear worn: the helmet and the vest, each its icon with its level beside it in its tier's colour and what is left of
 * it as a thin line under it, and the backpack's level. A missing piece shows as its icon alone, faint.
 */
UCLASS()
class IRONVEIL_API UGearStatusWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	/** Builds the chips; bWithBag adds the backpack's (the touch layout has its own backpack button). */
	void Setup(float ChipHeight, bool bWithBag);
	void SetView(int32 HelmetLevel, float HelmetLeft, int32 VestLevel, float VestLeft, int32 BagLevel);

private:
	struct FChip
	{
		TWeakObjectPtr<UTextBlock> Icon;
		TWeakObjectPtr<UTextBlock> Level;
		TWeakObjectPtr<UProgressBar> Bar;
		int32 ShownLevel = -1;
	};
	UWidget* MakeChip(FChip& Chip, TCHAR Glyph, float Height, bool bWithBar);
	void UpdateChip(FChip& Chip, int32 Level, float Left);

	FChip Helmet;
	FChip Vest;
	FChip Bag;
	bool bShowsBag = false;
};

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "GearWidgets.generated.h"

class UBorder;
class UHorizontalBox;
class UProgressBar;
class USizeBox;
class UTextBlock;
struct FIronveilWeaponSlotView;

/**
 * One carried weapon as the HUD shows it, the same on PC and on a phone:
 *  - the magazine's count large, the reserve beside it, the weapon's silhouette at the right;
 *  - under them its calibre and fire mode ("5.56 MM · AUTO") and the attachments mounted;
 *  - along the bottom the magazine itself, a pip a round: spent rounds dim, the rest white, amber in the last quarter
 *    and red for the last few; a reload fills the strip amber as it goes;
 *  - an empty magazine says so ("RELOAD", or "NO AMMO" with nothing left to load).
 * The weapon in hand is framed bright; the other is quieter and smaller in its text.
 */
UCLASS()
class IRONVEIL_API UWeaponCardWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	/** Builds the card at CardSize (layout units); call once, before it is shown. */
	void Setup(const FVector2D& CardSize);
	void SetView(const FIronveilWeaponSlotView& View, bool bReloading, float ReloadProgress);

private:
	void RebuildPips(int32 MagazineSize);
	void UpdatePips(int32 Loaded, bool bReloading, float ReloadProgress);

	UPROPERTY(Transient)
	TObjectPtr<UBorder> Frame;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> MagazineText;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> ReserveText;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> WeaponIcon;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> TagText;

	UPROPERTY(Transient)
	TObjectPtr<UHorizontalBox> AttachmentRow;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UTextBlock>> AttachmentIcons;

	UPROPERTY(Transient)
	TObjectPtr<UHorizontalBox> PipRow;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UBorder>> Pips;

	FVector2D Size = FVector2D::ZeroVector;
	/** Rounds each pip stands for (one, unless the magazine is very large). */
	int32 RoundsPerPip = 1;
	int32 BuiltMagazineSize = -1;
	TOptional<bool> ShownActive;
};

/**
 * The gear worn, as three chips: the helmet and the vest, each its icon, its level in its tier's colour (1 grey, 2 blue,
 * 3 violet) and what is left of it as a thin bar, and the backpack's level. A missing piece shows as an outline.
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
		TWeakObjectPtr<UBorder> Frame;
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

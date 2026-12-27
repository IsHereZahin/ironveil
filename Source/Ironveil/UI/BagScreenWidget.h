#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "BagScreenWidget.generated.h"

class UBorder;
class UButton;
class UImage;
class UItemDefinition;
class UProgressBar;
class UTextBlock;
class UVerticalBox;
class UWrapBox;

/** One kind of item in the bag, however many stacks it fills. */
struct FBagItemView
{
	TSubclassOf<UItemDefinition> Item;
	FText Name;
	TCHAR Icon = 0;
	int32 Count = 0;
	/** The most that can be carried with the bag worn; 0 for no limit. */
	int32 Limit = 0;
	/** Drop removes this many at a time (a magazine's worth of ammo, one of anything else). */
	int32 DropStep = 1;
	/** Use applies it now (a medkit). */
	bool bUsable = false;
	/** Why using it now would do nothing (healing at full health), and Use stands there switched off; empty when it helps. */
	FText NoUse;
	/** For a throwable, that means making it the one in hand. */
	bool bThrowable = false;
	/** Its category's colour and place in the bag (IronveilItemPresentation), and a short line about it. */
	FLinearColor Accent = FLinearColor::White;
	uint8 Category = 0;
	/** Its level's colour, or its category's when it has none: the line under its picture. */
	FLinearColor Tier = FLinearColor::White;
	FText Detail;
};

/** One attachment slot of a weapon: what is fitted there, or the slot's own pictogram when it is empty. */
struct FBagAttachmentSlotView
{
	TCHAR Glyph = 0;
	bool bFitted = false;
};

/** One weapon slot. */
struct FBagWeaponView
{
	TSubclassOf<UItemDefinition> Item;
	FText Name;
	TCHAR Icon = 0;
	int32 MagazineAmmo = 0;
	int32 ReserveAmmo = 0;
	/** The rounds it takes ("5.56 mm"). */
	FText Calibre;
	bool bInHand = false;
	/** The attachment slots it has, in slot order (sight, muzzle, magazine, grip, stock). */
	TArray<FBagAttachmentSlotView, TInlineAllocator<5>> AttachmentSlots;
};

/** One piece of armour worn. */
struct FBagArmorView
{
	/** 0 when none is worn. */
	int32 Level = 0;
	const UItemDefinition* Item = nullptr;
	FText Name;
	float Durability = 0.f;
	float MaxDurability = 0.f;
};

/** Everything the bag screen shows, gathered by AIronveilHUD from the local player's inventory and character. */
struct FBagView
{
	/** Primary, then sidearm; an empty slot has no Item. */
	FBagWeaponView Weapons[2];
	/** The helmet and the vest worn. */
	FBagArmorView Helmet;
	FBagArmorView Vest;
	int32 BagLevel = 0;
	const UItemDefinition* Bag = nullptr;
	float CapacityMultiplier = 1.f;
	TArray<FBagItemView> Items;
};

DECLARE_MULTICAST_DELEGATE(FBagClosedEvent);
DECLARE_MULTICAST_DELEGATE_TwoParams(FBagDropEvent, TSubclassOf<UItemDefinition> /*Item*/, int32 /*Count*/);
DECLARE_MULTICAST_DELEGATE_OneParam(FBagUseEvent, TSubclassOf<UItemDefinition> /*Item*/);

/**
 * The backpack screen (the touch backpack button, I, D-pad down): equipment on the left (both weapon slots with their
 * ammo and a Drop button, armour, the backpack worn), the carried items on the right as tiles with their counts and
 * limits, and an action bar for the selected tile (Use, Drop, Drop all). Code-built like the rest of the UI; it only
 * shows the view it is given and reports what the player asks for. AIronveilHUD sends the requests to the server.
 */
UCLASS()
class IRONVEIL_API UBagScreenWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	void Refresh(const FBagView& View);

	FBagClosedEvent OnClosed;
	FBagDropEvent OnDrop;
	FBagUseEvent OnUse;

protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

private:
	void BuildLayout();
	UWidget* BuildWeaponRow(int32 WeaponSlot);
	UWidget* BuildActionBar();
	void RebuildTiles(const FBagView& View);
	void SelectItem(TSubclassOf<UItemDefinition> Item);
	void UpdateTileLooks();
	void UpdateActionBar();
	const FBagItemView* FindItem(TSubclassOf<UItemDefinition> Item) const;

	UFUNCTION()
	void HandleCloseClicked();
	UFUNCTION()
	void HandleUseClicked();
	UFUNCTION()
	void HandleDropClicked();
	UFUNCTION()
	void HandleDropAllClicked();
	UFUNCTION()
	void HandleDropPrimaryClicked();
	UFUNCTION()
	void HandleDropSidearmClicked();
	UFUNCTION()
	void HandleTileClicked();

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> CapacityText;

	UPROPERTY(Transient)
	TObjectPtr<UButton> CloseButton;

	struct FWeaponRowWidgets
	{
		TWeakObjectPtr<UImage> Picture;
		TWeakObjectPtr<UTextBlock> Icon;
		TWeakObjectPtr<UTextBlock> Name;
		TWeakObjectPtr<UTextBlock> Ammo;
		TWeakObjectPtr<UTextBlock> Calibre;
		TWeakObjectPtr<UWidget> InHandChip;
		TWeakObjectPtr<UWidget> EmptyText;
		TWeakObjectPtr<UButton> DropButton;
		TWeakObjectPtr<UWidget> SlotRow;
		TArray<TWeakObjectPtr<UTextBlock>> SlotIcons;
	};
	FWeaponRowWidgets WeaponRows[2];

	/**
	 * A tile each for the helmet, the vest and the backpack: the piece's name, what is left of it (or what it
	 * carries), and for armour a bar in its tier's colour.
	 */
	struct FGearTileWidgets
	{
		TWeakObjectPtr<UImage> Picture;
		TWeakObjectPtr<UTextBlock> Icon;
		TWeakObjectPtr<UTextBlock> Name;
		TWeakObjectPtr<UTextBlock> Value;
		TWeakObjectPtr<UProgressBar> Bar;
	};
	enum EGearTile { HelmetTile, VestTile, BagTile, GearTileCount };
	FGearTileWidgets GearTiles[GearTileCount];
	UWidget* BuildGearTile(FGearTileWidgets& Tile, TCHAR Glyph);
	void UpdateGearTile(FGearTileWidgets& Tile, const UItemDefinition* Item, int32 Level, const FText& Name, const FText& Value, float Left) const;

	UPROPERTY(Transient)
	TObjectPtr<UWrapBox> TileBox;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> EmptyItemsText;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> SelectedNameText;

	/** What the selected item does ("Heals up to 75  ·  2.5 s"). */
	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> SelectedDetailText;

	UPROPERTY(Transient)
	TObjectPtr<UButton> UseButton;

	UPROPERTY(Transient)
	TObjectPtr<UButton> DropButton;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> DropLabel;

	UPROPERTY(Transient)
	TObjectPtr<UButton> DropAllButton;

	struct FTileWidgets
	{
		TSubclassOf<UItemDefinition> Item;
		TWeakObjectPtr<UButton> Button;
		TWeakObjectPtr<UBorder> Frame;
		TWeakObjectPtr<UTextBlock> Count;
		TWeakObjectPtr<UImage> Picture;
		TWeakObjectPtr<UTextBlock> Icon;
	};
	TArray<FTileWidgets> Tiles;

	/** Every button, for the pressed feel. */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UButton>> AllButtons;

	FBagView Shown;
	TSubclassOf<UItemDefinition> Selected;
	/** The item classes the tiles were built for, in order: tiles are rebuilt only when it changes. */
	TArray<TSubclassOf<UItemDefinition>> TileItems;
};

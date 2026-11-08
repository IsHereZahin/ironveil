#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "BagScreenWidget.generated.h"

class UBorder;
class UButton;
class UItemDefinition;
class UProgressBar;
class UTextBlock;
class UVerticalBox;
class UWrapBox;

/** One stack in the bag. */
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
	/** Its category's colour and place in the bag (IronveilItemPresentation), and a short line about it. */
	FLinearColor Accent = FLinearColor::White;
	uint8 Category = 0;
	FText CategoryName;
	FText Detail;
};

/** One weapon slot. */
struct FBagWeaponView
{
	TSubclassOf<UItemDefinition> Item;
	FText Name;
	TCHAR Icon = 0;
	int32 MagazineAmmo = 0;
	int32 ReserveAmmo = 0;
	bool bInHand = false;
	/** The attachments on it, listed ("Red Dot Sight, Suppressor"); empty for none. */
	FText Attachments;
};

/** Everything the bag screen shows, gathered by AIronveilHUD from the local player's inventory and character. */
struct FBagView
{
	/** Primary, then sidearm; an empty slot has no Item. */
	FBagWeaponView Weapons[2];
	float Armor = 0.f;
	float MaxArmor = 0.f;
	/** The helmet and vest worn and what is left of them ("Vest Lv2  180/220"), empty when not worn. */
	FText HelmetText;
	FText VestText;
	int32 BagLevel = 0;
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
	TObjectPtr<UTextBlock> LevelText;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> CapacityText;

	UPROPERTY(Transient)
	TObjectPtr<UButton> CloseButton;

	struct FWeaponRowWidgets
	{
		TWeakObjectPtr<UWidget> Row;
		TWeakObjectPtr<UTextBlock> Icon;
		TWeakObjectPtr<UTextBlock> Name;
		TWeakObjectPtr<UTextBlock> Attachments;
		TWeakObjectPtr<UTextBlock> Ammo;
		TWeakObjectPtr<UWidget> InHandChip;
		TWeakObjectPtr<UWidget> EmptyText;
		TWeakObjectPtr<UButton> DropButton;
	};
	FWeaponRowWidgets WeaponRows[2];

	UPROPERTY(Transient)
	TObjectPtr<UProgressBar> ArmorBar;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> ArmorText;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> BagText;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> ItemsCountText;

	UPROPERTY(Transient)
	TObjectPtr<UWrapBox> TileBox;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> EmptyItemsText;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> SelectedNameText;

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

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "LootHUDWidget.generated.h"

class AIronveilItemPickup;
class UBorder;
class UButton;
class UCanvasPanel;
class UCanvasPanelSlot;
class UTextBlock;
class UVerticalBox;

/** One item within reach, in the list to take by hand. */
struct FLootRowView
{
	TWeakObjectPtr<AIronveilItemPickup> Pickup;
	FText Name;
	int32 Count = 1;
	FText Detail;
	TCHAR Glyph = 0;
	FLinearColor Tier = FLinearColor::White;
	bool bUseless = false;
	bool bUpgrade = false;
	/** Taking it means dropping a carried weapon for it: the row says Swap, as the Interact prompt does. */
	bool bSwap = false;
};

/** What the loot layer shows this frame, gathered by AIronveilHUD. */
struct FLootHUDView
{
	TArray<FLootRowView> Nearby;
	/** Everything within reach, when there is more than the list shows. */
	int32 NearbyTotal = 0;
	/** On a phone the list's rows are tapped; on PC Interact takes the first. */
	bool bTouch = false;
};

/** A pickup notice: what was taken and how many ("+30"), or that it was put on. */
struct FLootToast
{
	TCHAR Glyph = 0;
	FText Name;
	/** "+30", or empty when Tag says it all. */
	FText Amount;
	/** "Equipped", "Ready": a small word in a chip, or empty. */
	FText Tag;
	FLinearColor Tier = FLinearColor::White;
};

DECLARE_MULTICAST_DELEGATE_OneParam(FNearbyTakeEvent, AIronveilItemPickup* /*Pickup*/);

/**
 * The loot layer over the HUD, in one style with the bag and the weapon cards. Items on the ground carry no floating
 * names, as in the mobile battle royales: they lie there as themselves, and walking up to them brings
 *  - the list of what is within reach to take by hand: a tile with the item's pictogram, its name and count, a line
 *    on what it is good for, "Better" when it is an upgrade, and Take (tap the row; on PC Interact takes the first);
 *  - pickup notices that slide in at the side and fade.
 * Code-built; it only draws the view it is given and reports which row was tapped.
 */
UCLASS()
class IRONVEIL_API ULootHUDWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	void Refresh(const FLootHUDView& View, float DeltaSeconds);

	void ShowToast(const FLootToast& Toast);

	/** The absolute X of the phone list's left edge while it shows (as last drawn), so the HUD can keep clear of it. */
	TOptional<float> GetTouchListLeftEdge() const;

	FNearbyTakeEvent OnTake;

	static constexpr int32 MaxRows = 5;

protected:
	virtual void NativeOnInitialized() override;

private:
	void BuildLayout();
	void UpdateRows(const FLootHUDView& View);
	void UpdateToasts(float DeltaSeconds);
	void TakeRow(int32 Index);

	UFUNCTION()
	void HandleRow0();
	UFUNCTION()
	void HandleRow1();
	UFUNCTION()
	void HandleRow2();
	UFUNCTION()
	void HandleRow3();
	UFUNCTION()
	void HandleRow4();

	UPROPERTY(Transient)
	TObjectPtr<UCanvasPanel> Root;

	struct FRowWidgets
	{
		TWeakObjectPtr<UButton> Button;
		TWeakObjectPtr<UBorder> Bar;
		TWeakObjectPtr<UBorder> Tile;
		TWeakObjectPtr<UTextBlock> Glyph;
		TWeakObjectPtr<UTextBlock> Name;
		TWeakObjectPtr<UTextBlock> Count;
		TWeakObjectPtr<UTextBlock> Detail;
		TWeakObjectPtr<UWidget> Upgrade;
		TWeakObjectPtr<UTextBlock> Action;
	};
	TArray<FRowWidgets> Rows;
	TArray<TWeakObjectPtr<AIronveilItemPickup>> RowPickups;

	UPROPERTY(Transient)
	TObjectPtr<UVerticalBox> RowBox;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> RowHeader;

	UPROPERTY(Transient)
	TObjectPtr<UCanvasPanelSlot> RowBoxSlot;

	UPROPERTY(Transient)
	TObjectPtr<UVerticalBox> ToastBox;

	UPROPERTY(Transient)
	TObjectPtr<UCanvasPanelSlot> ToastSlot;

	struct FToast
	{
		TWeakObjectPtr<UWidget> Widget;
		float Age = 0.f;
	};
	TArray<FToast> Toasts;

	bool bTouchLayout = false;
	bool bLayoutChosen = false;
};

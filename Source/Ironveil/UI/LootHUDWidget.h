#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "UI/ReachButton.h"
#include "LootHUDWidget.generated.h"

class AIronveilItemPickup;
class UBorder;
class UCanvasPanel;
class UCanvasPanelSlot;
class UImage;
class UItemDefinition;
class UScrollBox;
class USizeBox;
class UTextBlock;
class UVerticalBox;

/** One item within reach, in the list to take by hand. */
struct FLootRowView
{
	TWeakObjectPtr<AIronveilItemPickup> Pickup;
	FText Name;
	int32 Count = 1;
	FText Detail;
	/** Its picture, or this pictogram while there is none. */
	const UItemDefinition* Item = nullptr;
	TCHAR Glyph = 0;
	FLinearColor Tier = FLinearColor::White;
	bool bUseless = false;
	bool bUpgrade = false;
	/** What Interact takes: E on PC, the round button on a phone. Never something useless: the prompt would talk the player into it. */
	bool bInteract = false;
	/** Taking it means dropping a carried weapon for it: the row says Swap, as the Interact prompt does. */
	bool bSwap = false;
};

/** What the loot layer shows this frame, gathered by AIronveilHUD. */
struct FLootHUDView
{
	TArray<FLootRowView> Nearby;
	/** The bag or the map is over the game: the pickup notices wait out of sight. */
	bool bCovered = false;
	/** On a phone the list's rows are tapped; on PC Interact takes the marked one. */
	bool bTouch = false;
	/** The player is shooting: the list steps back so the fight shows through it. */
	bool bQuiet = false;
	/** The player looks through a sight: nothing but what they aim at. */
	bool bAiming = false;
	/** The player is badly hurt: what heals leads the list. */
	bool bHurt = false;
	/** Where the stick's lock marker stands, as shares of the screen, while it shows: the pickup notices step back where it lies on them. */
	TOptional<FBox2D> LockMarker;
};

/** A pickup notice: what was taken and how many ("+30"), or that it was put on. */
struct FLootToast
{
	TCHAR Glyph = 0;
	FText Name;
	/** "+30", or empty when Tag says it all. */
	FText Amount;
	/** "Equipped", "Ready": a small word after the name, or empty. */
	FText Tag;
	FLinearColor Tier = FLinearColor::White;
};

DECLARE_MULTICAST_DELEGATE_OneParam(FNearbyTakeEvent, AIronveilItemPickup* /*Pickup*/);
DECLARE_DELEGATE_OneParam(FNearbyRowTapped, int32 /*Index*/);

/** One row of the Nearby list: a button that knows which row it is. */
UCLASS()
class UNearbyRowButton : public UReachButton
{
	GENERATED_BODY()

public:
	int32 Index = INDEX_NONE;
	FNearbyRowTapped OnTapped;

	UFUNCTION()
	void HandleClicked() { OnTapped.ExecuteIfBound(Index); }
};

/**
 * The loot layer over the HUD, straight on the scene. Items on the ground carry no floating names, as in the mobile
 * battle royales: they lie there as themselves, and walking up to them brings
 *  - the list of what is within reach to take by hand: the item's pictogram, its name and count, a line on what it is
 *    good for and an arrow when it is an upgrade (tap the row; Interact takes the one that says so). Three show at a
 *    time, always whole; on a phone "+4 more" goes on to the next three, and a drag scrolls as well;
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

	/** The list shows rows, but not the one that Interact takes: whoever leafed on must read elsewhere what that is. */
	bool IsMarkedRowOutOfSight() const;

	FNearbyTakeEvent OnTake;

	/** "+4 more" was tapped: on to the next rows, and from the last ones back to the first. */
	UFUNCTION()
	void HandleMore();

	/** Where the list stands on a phone when it is full, in layout units of a safe area of that size. */
	static FBox2D GetTouchListBox(const FVector2D& AreaSize);

	/** Rows in sight: as many as stand clear of the throw and the interact button below, which a thumb takes without a look. */
	static constexpr int32 RowsInSight = 3;
	/** The most the list ever holds, nearest first; picking up brings the rest nearer. */
	static constexpr int32 MaxListed = 20;

protected:
	virtual void NativeOnInitialized() override;

private:
	void BuildLayout();
	void AddRow();
	void UpdateRows(const FLootHUDView& View);
	void UpdateToasts(const FLootHUDView& View, float DeltaSeconds);
	/** Does the lock marker lie on the notices, as both were last drawn? */
	bool IsUnderLockMarker(const FLootHUDView& View) const;
	void TakeRow(int32 Index);
	/** The first row in sight, and how many are still below the last one in sight. */
	int32 GetFirstRow() const;
	int32 CountRowsBelow() const;

	UPROPERTY(Transient)
	TObjectPtr<UCanvasPanel> Root;

	struct FRowWidgets
	{
		TWeakObjectPtr<UButton> Button;
		/** The picture on its line, which fades for an item of no use. */
		TWeakObjectPtr<UWidget> Tile;
		TWeakObjectPtr<UBorder> Ground;
		TWeakObjectPtr<UImage> Picture;
		TWeakObjectPtr<UTextBlock> Glyph;
		TWeakObjectPtr<UTextBlock> Name;
		TWeakObjectPtr<UTextBlock> Count;
		TWeakObjectPtr<UTextBlock> Detail;
		TWeakObjectPtr<UWidget> Upgrade;
		TWeakObjectPtr<UTextBlock> Action;
		/** The row wears the darker ground of an item of no use. */
		bool bUseless = false;
	};
	/** As many as the list has held so far. */
	TArray<FRowWidgets> Rows;
	TArray<TWeakObjectPtr<AIronveilItemPickup>> RowPickups;

	/** The whole list: the rows in their window, then "+4 more". */
	UPROPERTY(Transient)
	TObjectPtr<UVerticalBox> RowBox;

	UPROPERTY(Transient)
	TObjectPtr<USizeBox> RowWindow;

	UPROPERTY(Transient)
	TObjectPtr<UScrollBox> RowScroll;

	/** "+4 more" under the rows, "Back to the first" under the last of them; on a phone the whole line is a button. */
	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> MoreText;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> MoreArrow;

	UPROPERTY(Transient)
	TObjectPtr<UButton> MoreButton;

	/** How many the list holds now, and which of them Interact takes; INDEX_NONE without one. */
	int32 ListedRows = 0;
	int32 MarkedRow = INDEX_NONE;
	/** What the list held last time: anything new goes back to its head, where the best is, but taking a row leaves it be. */
	TArray<TWeakObjectPtr<AIronveilItemPickup>> ListedItems;
	bool bListedHurt = false;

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
	float ListOpacity = 1.f;
	float ToastOpacity = 1.f;
};

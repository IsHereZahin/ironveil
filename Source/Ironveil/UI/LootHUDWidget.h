#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "LootHUDWidget.generated.h"

class AIronveilItemPickup;
class UBorder;
class UButton;
class UCanvasPanel;
class UCanvasPanelSlot;
class UImage;
class UItemDefinition;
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
	/** What Interact takes on PC. Never something useless: the prompt would talk the player into it. */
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

/**
 * The loot layer over the HUD, straight on the scene. Items on the ground carry no floating names, as in the mobile
 * battle royales: they lie there as themselves, and walking up to them brings
 *  - the list of what is within reach to take by hand: the item's pictogram, its name and count, a line on what it is
 *    good for and an arrow when it is an upgrade (tap the row; on PC Interact takes the marked one). Three at a time,
 *    the rest on a phone behind "+4 more", which opens the list a screenful at a time: taking one brings up the next;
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

	/** "+4 more" was tapped: the next rows of the list, or from its end back to the first few. */
	UFUNCTION()
	void HandleMore();

	/** Rows while the player moves about, and once "+4 more" is tapped: as many as stand clear of the buttons below. */
	static constexpr int32 ClosedRows = 3;
	static constexpr int32 MaxRows = 5;
	/** The most the list ever holds, nearest first: four screenfuls, and picking up brings the rest nearer. */
	static constexpr int32 MaxListed = MaxRows * 4;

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
	UFUNCTION()
	void HandleRow5();

	UPROPERTY(Transient)
	TObjectPtr<UCanvasPanel> Root;

	struct FRowWidgets
	{
		TWeakObjectPtr<UButton> Button;
		/** Everything on the row's ground, which fades alone for an item of no use. */
		TWeakObjectPtr<UWidget> Content;
		TWeakObjectPtr<UBorder> Edge;
		TWeakObjectPtr<UImage> Picture;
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

	/** "+4 more" under the rows, "Show fewer" once the list is open; on a phone the whole line is a button. */
	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> MoreText;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> MoreArrow;

	UPROPERTY(Transient)
	TObjectPtr<UButton> MoreButton;

	/** The player opened the list. It closes by itself when they walk away or little is left. */
	bool bListOpen = false;
	/** Which screenful of the open list is up, and whether another follows it. */
	int32 ListPage = 0;
	bool bMoreFollow = false;
	/** What the list held last time, whatever its order: another screenful of a changed list would hide its best. */
	uint32 ListedItems = 0;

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
};

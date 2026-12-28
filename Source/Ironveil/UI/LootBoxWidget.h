#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Inventory/InventoryComponent.h"
#include "LootBoxWidget.generated.h"

class AIronveilCharacter;
class UButton;
class UImage;
class UItemDefinition;
class UTextBlock;
class UVerticalBox;
class ULootBoxWidget;

DECLARE_MULTICAST_DELEGATE_OneParam(FLootTakeEvent, int32 /*Index*/);
DECLARE_MULTICAST_DELEGATE(FLootClosedEvent);

/** One row's Take button: carries the row's index back to the widget. */
UCLASS()
class ULootRowHandler : public UObject
{
	GENERATED_BODY()

public:
	int32 Index = INDEX_NONE;
	TWeakObjectPtr<ULootBoxWidget> Owner;

	UFUNCTION()
	void HandleClicked();
};

/**
 * A fallen player's loot box, opened with Interact: what is in it, one row per item in the style of the HUD's
 * Nearby list (its pictogram over a line in its tier's colour, the name and count, what it is good for, an arrow when it
 * beats what is worn) with a Take button; the list scrolls when the box holds more than fits. The HUD keeps it in
 * step with the box and sends each Take to the server (AIronveilCharacter::TakeLoot); the box closes when it is
 * empty, out of reach, or on Close. Take all takes what helps the looker and leaves the rest.
 */
UCLASS()
class IRONVEIL_API ULootBoxWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	/** Rebuilds the rows when the contents differ from what is shown. */
	void Refresh(const FString& FallenName, const TArray<FItemGrant>& Contents, const AIronveilCharacter* InViewer);

	/** Puts Take all where the thumb is that has just opened the box, in layout units of the safe area; without this the panel stands in the middle. */
	void StandUnder(const FVector2D& Thumb, const FVector2D& ScreenSize);

	void HandleTake(int32 Index);

	UFUNCTION()
	void HandleTakeAll();

	/** Hiding it ends a Take all that was still waiting for the backpack. */
	virtual void SetVisibility(ESlateVisibility InVisibility) override;

	FLootTakeEvent OnTake;
	FLootClosedEvent OnClosed;

protected:
	virtual void NativeOnInitialized() override;
	/** Interact (E) or Escape closes it again, as they opened it. */
	virtual FReply NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent) override;

private:
	void BuildLayout();
	UWidget* BuildRow(int32 Index, const FItemGrant& Entry, const UItemDefinition& Item, uint8 Standing);
	/** What the looker's own gear makes of an entry (EStanding's bits): no room for it, a swap, of no use. */
	uint8 GetStanding(const FItemGrant& Entry) const;
	/** The most the looker can carry of it, once they carry that many; 0 while there is room. */
	int32 GetFullAt(const FItemGrant& Entry) const;
	/** The entries Take all would take, last first: taking one never moves those still to come. */
	TArray<int32> FindWanted() const;
	void UpdateTakeAll();
	void TakeWanted();

	UFUNCTION()
	void HandleClose();

	/** From the panel's top to the screen's lower edge: the panel takes of it what its rows need. */
	UPROPERTY(Transient)
	TObjectPtr<UWidget> PanelRoom;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> Title;

	/** "6 items" under the title. */
	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> CountText;

	UPROPERTY(Transient)
	TObjectPtr<UVerticalBox> Rows;

	UPROPERTY(Transient)
	TArray<TObjectPtr<ULootRowHandler>> Handlers;

	UPROPERTY(Transient)
	TObjectPtr<UButton> TakeAllButton;

	struct FRowArt
	{
		TSubclassOf<UItemDefinition> Item;
		TWeakObjectPtr<UImage> Picture;
		TWeakObjectPtr<UTextBlock> Glyph;
	};
	/** The rows' pictures, which may still be loading when the rows are made. */
	TArray<FRowArt> RowArt;

	/** Take all has put the better backpack on first and still has the rest to take, now that it fits. */
	bool bTakeRest = false;
	/** When Take all may be pressed again. */
	double TakeAllReadyAt = 0.0;

	TArray<FItemGrant> Shown;
	/** The rows' standing as built: what the looker carries can change while the box does not. */
	TArray<uint8> ShownStanding;
	/** What the rows say the looker's own weapons would give in rounds; unset for everything else. */
	TArray<TOptional<int32>> ShownRounds;
	bool bShownOnce = false;

	/** Who is looking, for what fits them. */
	TWeakObjectPtr<const AIronveilCharacter> Viewer;
};

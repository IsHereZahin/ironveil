#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Inventory/InventoryComponent.h"
#include "LootBoxWidget.generated.h"

class AIronveilCharacter;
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
 * Nearby list (a tile edged in the item's tier colour, the name and count, what it is good for, "Better" when it
 * beats what is worn) with a Take button; the list scrolls when the box holds more than fits. The HUD keeps it in
 * step with the box and sends each Take to the server (AIronveilCharacter::TakeLoot); the box closes when it is
 * empty, out of reach, or on Close.
 */
UCLASS()
class IRONVEIL_API ULootBoxWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	/** Rebuilds the rows when the contents differ from what is shown. */
	void Refresh(const FString& FallenName, const TArray<FItemGrant>& Contents, const AIronveilCharacter* InViewer);

	void HandleTake(int32 Index);

	FLootTakeEvent OnTake;
	FLootClosedEvent OnClosed;

protected:
	virtual void NativeOnInitialized() override;
	/** Interact (E) or Escape closes it again, as they opened it. */
	virtual FReply NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent) override;

private:
	void BuildLayout();
	UWidget* BuildRow(int32 Index, const FItemGrant& Entry, const UItemDefinition& Item);

	UFUNCTION()
	void HandleClose();

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> Title;

	/** "6 items" under the title. */
	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> CountText;

	UPROPERTY(Transient)
	TObjectPtr<UVerticalBox> Rows;

	UPROPERTY(Transient)
	TArray<TObjectPtr<ULootRowHandler>> Handlers;

	TArray<FItemGrant> Shown;
	bool bShownOnce = false;

	/** Who is looking, for what fits them. */
	TWeakObjectPtr<const AIronveilCharacter> Viewer;
};

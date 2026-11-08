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

/** One item on the ground, labelled where it lies. */
struct FLootLabelView
{
	FVector WorldLocation = FVector::ZeroVector;
	FText Name;
	FText Detail;
	FLinearColor Accent = FLinearColor::White;
	/** Nothing the player carries can use it: drawn dimmer. */
	bool bUseless = false;
};

/** One item within reach, in the list to take by hand. */
struct FLootRowView
{
	TWeakObjectPtr<AIronveilItemPickup> Pickup;
	FText Name;
	FText Detail;
	TCHAR Glyph = 0;
	FLinearColor Accent = FLinearColor::White;
	bool bUseless = false;
};

/** What the loot layer shows this frame, gathered by AIronveilHUD. */
struct FLootHUDView
{
	TArray<FLootLabelView> Labels;
	TArray<FLootRowView> Nearby;
	/** On a phone the list's rows are tapped; on PC Interact takes the first. */
	bool bTouch = false;
};

DECLARE_MULTICAST_DELEGATE_OneParam(FNearbyTakeEvent, AIronveilItemPickup* /*Pickup*/);

/**
 * The loot layer over the HUD: a small label over each item lying nearby (name, count and what it is good for, in its
 * category's colour, dimmed when nothing carried can use it), the list of what is within reach to take by hand (tap a
 * row; on PC Interact takes the first), and toasts for what was just picked up. Code-built; it only draws the view it
 * is given and reports which row was tapped.
 */
UCLASS()
class IRONVEIL_API ULootHUDWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	void Refresh(const FLootHUDView& View, float DeltaSeconds);

	/** "+30 5.56 mm" at the side of the screen for a moment. */
	void ShowToast(const FText& Text, const FLinearColor& Accent);

	FNearbyTakeEvent OnTake;

	static constexpr int32 MaxLabels = 8;
	static constexpr int32 MaxRows = 5;

protected:
	virtual void NativeOnInitialized() override;

private:
	void BuildLayout();
	void UpdateLabels(const FLootHUDView& View);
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

	struct FLabelWidgets
	{
		TWeakObjectPtr<UBorder> Panel;
		TWeakObjectPtr<UCanvasPanelSlot> Slot;
		TWeakObjectPtr<UBorder> Bar;
		TWeakObjectPtr<UTextBlock> Name;
		TWeakObjectPtr<UTextBlock> Detail;
	};
	TArray<FLabelWidgets> Labels;

	struct FRowWidgets
	{
		TWeakObjectPtr<UButton> Button;
		TWeakObjectPtr<UBorder> Bar;
		TWeakObjectPtr<UTextBlock> Glyph;
		TWeakObjectPtr<UTextBlock> Name;
		TWeakObjectPtr<UTextBlock> Detail;
		TWeakObjectPtr<UTextBlock> Action;
	};
	TArray<FRowWidgets> Rows;
	TArray<TWeakObjectPtr<AIronveilItemPickup>> RowPickups;

	UPROPERTY(Transient)
	TObjectPtr<UVerticalBox> RowBox;

	UPROPERTY(Transient)
	TObjectPtr<UCanvasPanelSlot> RowBoxSlot;

	UPROPERTY(Transient)
	TObjectPtr<UVerticalBox> ToastBox;

	struct FToast
	{
		TWeakObjectPtr<UWidget> Widget;
		float Age = 0.f;
	};
	TArray<FToast> Toasts;

	bool bTouchLayout = false;
};

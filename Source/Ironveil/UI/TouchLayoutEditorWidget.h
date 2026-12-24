#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "UI/InterfaceSettings.h"
#include "UI/IronveilUIStyle.h"
#include "TouchLayoutEditorWidget.generated.h"

class UButton;
class UCanvasPanel;
class UTextBlock;
class UTouchButtonWidget;

/**
 * The touch controls on an empty screen, each dragged to where the player's thumbs rest. It works on
 * UIronveilInterfaceSettings, so the HUD follows at once; Done writes them to the device and closes it.
 */
UCLASS()
class IRONVEIL_API UTouchLayoutEditorWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	/** Opens the editor over everything for Player. Without the left fire button in use, it is not offered either. */
	static UTouchLayoutEditorWidget* Open(APlayerController* Player, bool bWithLeftFire);

	/** Writes the layout to the device and goes. */
	void Close();
	FSimpleDelegate OnClosed;

protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;
	virtual FReply NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent) override;
	/** Nothing falls through to the game underneath. */
	virtual FReply NativeOnTouchStarted(const FGeometry& InGeometry, const FPointerEvent& InGestureEvent) override;
	virtual FReply NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;

private:
	void BuildLayout();
	void AddControl(EIronveilTouchSpot Spot);
	/** Follows a finger: Delta in screen pixels. */
	void Drag(EIronveilTouchSpot Spot, const FVector2D& Delta);
	/** The finger is up: the place is the player's now. */
	void Drop(EIronveilTouchSpot Spot);
	/** Puts every control where the settings have it. */
	void ShowSpots();
	/** Marks the controls that stand on each other. */
	void ShowOverlaps();
	/** The control last touched: lit, with its name beside it. EIronveilTouchSpot::Count for none. */
	void Choose(EIronveilTouchSpot Spot);
	/** Puts the name by the chosen control: over it, or under one near the top. */
	void PlaceName();

	UFUNCTION()
	void HandleResetClicked();

	UFUNCTION()
	void HandleDoneClicked();

	UPROPERTY(Transient)
	TObjectPtr<UCanvasPanel> Area;

	/** By EIronveilTouchSpot. */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UTouchButtonWidget>> Controls;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> HintText;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> ChosenName;

	EIronveilTouchSpot Chosen = EIronveilTouchSpot::Count;

	UPROPERTY(Transient)
	TObjectPtr<UButton> ResetButton;

	IronveilUIStyle::FSecondTap ResetTap;

	UPROPERTY(Transient)
	TObjectPtr<UButton> DoneButton;

	/** Where each finger wants its control, which may be past the edge the control itself stops at. */
	TArray<FVector2D> WantedAnchors;
	TArray<FVector2D> ShownAnchors;
};

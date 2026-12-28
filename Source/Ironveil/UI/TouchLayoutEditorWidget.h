#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "UI/InterfaceSettings.h"
#include "UI/IronveilUIStyle.h"
#include "UI/TouchHUDWidget.h"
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
	/** Puts every control where the settings have it, which is where the match will have it. */
	void ShowSpots();
	/** Zoom and what the player stands at share a place and are never there together: until they are parted, one control here stands for both. */
	bool DoesPickUpCarryZoom() const;
	/** Marks the controls that stand on each other. */
	void ShowOverlaps();
	/** The control last touched is lit. EIronveilTouchSpot::Count for none. */
	void Choose(EIronveilTouchSpot Spot);
	/** Puts a control's name under it, or beside it where another control or the screen's end is in the way. */
	void PlaceName(EIronveilTouchSpot Spot);
	/** Where it would lie there, in layout units, and whether nothing else does and the screen holds all of it. */
	FBox2D GetNameBox(int32 Index, UTouchButtonWidget::ECaptionPlace Place) const;
	bool IsFreeForName(int32 Index, const FBox2D& Name) const;

	UFUNCTION()
	void HandleResetClicked();

	UFUNCTION()
	void HandleDoneClicked();

	UPROPERTY(Transient)
	TObjectPtr<UCanvasPanel> Area;

	/** By EIronveilTouchSpot. */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UTouchButtonWidget>> Controls;

	/** The weapons, faint: they stand clear of the controls beside them. */
	UPROPERTY(Transient)
	TObjectPtr<UWidget> Weapons;

	/** The next kind of throwable, faint: it cannot be moved by itself, and goes with the grenade. */
	UPROPERTY(Transient)
	TObjectPtr<UTouchButtonWidget> NextThrow;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> HintText;

	/** The layout as it is set, and the area's size and the settings' revision it was worked out for. */
	IronveilTouchControls::FPlaces Places;
	FVector2D LaidOutSize = FVector2D::ZeroVector;
	int32 ShownRevision = INDEX_NONE;

	UPROPERTY(Transient)
	TObjectPtr<UButton> ResetButton;

	IronveilUIStyle::FSecondTap ResetTap;

	UPROPERTY(Transient)
	TObjectPtr<UButton> DoneButton;

	/** Where each finger wants its control, which may be past the edge the control itself stops at. */
	TArray<FVector2D> WantedAnchors;
	TArray<FVector2D> ShownAnchors;
	/** Where the names lie, for those that have found their place. */
	TArray<TOptional<FBox2D>> NameBoxes;
};

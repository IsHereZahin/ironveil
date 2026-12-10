#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "MapWidgets.generated.h"

class AIronveilMapInfo;
struct FIronveilMapPlace;
class UButton;
class UCanvasPanel;
class UCanvasPanelSlot;
class UImage;
class UTextBlock;
class UWidget;

/** Where the local player and their teammates are, for the minimap, compass and full map (gathered by AIronveilHUD). */
struct FMapView
{
	FVector PlayerLocation = FVector::ZeroVector;
	/** Which way the body faces (the arrow) and the view looks (the compass), degrees; 0 is north, 90 east. */
	float PlayerYaw = 0.f;
	float ViewYaw = 0.f;
	bool bHasPlayer = false;
	TArray<FVector> Teammates;
	/** The named place the player is in, if any. */
	FText PlaceName;
};

/**
 * The HUD's map layer, drawn only on maps with an AIronveilMapInfo: a square minimap in the top right corner, north
 * up, about 320 m across, with the player's arrow in the middle, teammates as blue dots and the place name under it;
 * and a compass along the top with the heading. It takes no input: on touch, a tap on the minimap reaches the touch
 * layer's map button.
 */
UCLASS()
class IRONVEIL_API UMapHUDWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	void SetMap(const AIronveilMapInfo* Info);
	void Refresh(const FMapView& View);
	/** Phones keep the top centre free for the compass; on PC it sits under the match timer. */
	void SetTouchLayout(bool bTouch);

	/** The minimap's square in layout units, and its offset from the top right corner (for the touch layer's button). */
	static constexpr float MinimapSize = 250.f;
	static const FVector2D MinimapOffset;

protected:
	virtual void NativeOnInitialized() override;

private:
	void BuildLayout();

	UPROPERTY(Transient)
	TObjectPtr<UImage> MapImage;

	UPROPERTY(Transient)
	TObjectPtr<UCanvasPanel> Markers;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> PlayerArrow;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> PlaceText;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UWidget>> TeammateDots;

	UPROPERTY(Transient)
	TObjectPtr<UCanvasPanel> CompassStrip;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> HeadingText;

	struct FCompassMark
	{
		float Angle;
		TWeakObjectPtr<UWidget> Widget;
		TWeakObjectPtr<UCanvasPanelSlot> Slot;
	};
	TArray<FCompassMark> CompassMarks;

	UCanvasPanelSlot* CompassSlot = nullptr;
	FVector2D WorldMin = FVector2D::ZeroVector;
	float WorldSize = 1.f;
};

/**
 * The full map (M, the touch minimap, holding the gamepad's View button): the whole map picture with an eight by eight
 * grid (A to H west to east, 1 to 8 north to south), every place's name, the player's arrow and teammates. It covers the
 * match like the bag screen; Close or the map key shuts it.
 */
UCLASS()
class IRONVEIL_API UFullMapWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	void SetMap(const AIronveilMapInfo* Info);
	void Refresh(const FMapView& View);

	TFunction<void()> OnClosed;

protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

private:
	void BuildLayout();
	/** Where a world location falls on the map square, in layout units from its top left corner. */
	FVector2D ToMap(const FVector& World) const;
	/** Adds one place name where it fits: inside the frame and clear of the boxes in Taken, which it then joins. */
	void AddPlaceLabel(const FIronveilMapPlace& Place, TArray<FBox2D>& Taken);

	UFUNCTION()
	void HandleCloseClicked();

	UPROPERTY(Transient)
	TObjectPtr<UImage> MapImage;

	UPROPERTY(Transient)
	TObjectPtr<UCanvasPanel> Labels;

	UPROPERTY(Transient)
	TObjectPtr<UCanvasPanel> Markers;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> PlayerArrow;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> TitleText;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> WhereText;

	/** The legend's teammate entry, shown only while there are teammates to mark. */
	UPROPERTY(Transient)
	TObjectPtr<UWidget> TeamLegend;

	UPROPERTY(Transient)
	TObjectPtr<UButton> CloseButton;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UWidget>> TeammateDots;

	FVector2D WorldMin = FVector2D::ZeroVector;
	float WorldSize = 1.f;
	bool bLabelsBuilt = false;
};

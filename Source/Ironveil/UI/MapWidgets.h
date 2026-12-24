#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Components/Widget.h"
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
	/** The whole map's name, for between its places. */
	FText MapName;
	/** The spot the player marked on the full map, if any (world X and Y). */
	TOptional<FVector2D> Marker;

	/** Which way the marker lies from the player (degrees, 0 north) and how far on the ground (metres). Only with a marker. */
	float GetMarkerBearing() const;
	int32 GetMarkerMetres() const;
};

/**
 * The compass: fine ticks and headings sliding under a fixed notch, fading out at both ends, with the bearing in the
 * middle. One leaf widget that paints itself in three batches, because a widget for every mark cost a canvas layout
 * each time the player turned.
 */
UCLASS()
class IRONVEIL_API UCompassWidget : public UWidget
{
	GENERATED_BODY()

public:
	/** Degrees; 0 is north, 90 east. */
	void SetHeading(float Degrees);
	/** The player's marker under the strip: its bearing and distance. Beyond the strip's ends it waits at the nearer one. */
	void SetMarker(float BearingDegrees, int32 Metres);
	void ClearMarker();

	virtual void ReleaseSlateResources(bool bReleaseChildren) override;

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;

private:
	TSharedPtr<class SIronveilCompass> Strip;
	float Heading = 0.f;
	float MarkerBearing = 0.f;
	int32 MarkerMetres = INDEX_NONE;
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
	TObjectPtr<UTextBlock> MarkerPin;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UWidget>> TeammateDots;

	UPROPERTY(Transient)
	TObjectPtr<UCompassWidget> Compass;

	/** Where the map picture's window was last centred, so it is set again only once the player has moved. */
	FVector2f ShownCenter = FVector2f(-1.f);
	FVector2D WorldMin = FVector2D::ZeroVector;
	float WorldSize = 1.f;
};

/**
 * The full map (M, the touch minimap, holding the gamepad's View button): the whole map picture with an eight by eight
 * grid (A to H west to east, 1 to 8 north to south), every place's name, the player's arrow and teammates. A tap on it
 * sets the player's own marker, which the minimap and the compass then show; a tap on the marker takes it away. It
 * covers the match like the bag screen; Close or the map key shuts it.
 */
UCLASS()
class IRONVEIL_API UFullMapWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	void SetMap(const AIronveilMapInfo* Info);
	void Refresh(const FMapView& View);

	TFunction<void()> OnClosed;
	/** The player set their marker (world X and Y), or took it away (unset). */
	TFunction<void(const TOptional<FVector2D>&)> OnMarkerChanged;

protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;
	virtual FReply NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
	virtual FReply NativeOnTouchStarted(const FGeometry& InGeometry, const FPointerEvent& InGestureEvent) override;

private:
	void BuildLayout();
	/** Where a world location falls on the map square, in layout units from its top left corner. */
	FVector2D ToMap(const FVector& World) const;
	/** A press at a screen position: on the map it sets or takes away the marker. */
	void PressMap(const FVector2D& ScreenPosition);
	void ShowMarker(const FMapView& View);
	/** Adds one place name where it fits: inside the frame and clear of the boxes in Taken, which it then joins. */
	void AddPlaceLabel(const FIronveilMapPlace& Place, TArray<FBox2D>& Taken);

	UFUNCTION()
	void HandleCloseClicked();

	UFUNCTION()
	void HandleRemoveMarkerClicked();

	UPROPERTY(Transient)
	TObjectPtr<UImage> MapImage;

	UPROPERTY(Transient)
	TObjectPtr<UCanvasPanel> Labels;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> MarkerPin;

	/** The legend's marker entry: how to set one, or how far off it is. */
	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> MarkerText;

	UPROPERTY(Transient)
	TObjectPtr<UButton> RemoveMarkerButton;

	UPROPERTY(Transient)
	TObjectPtr<UCanvasPanel> Markers;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> PlayerArrow;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> TitleText;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> WhereText;

	/** How far one square of the grid is on the ground. */
	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> ScaleText;

	/** The legend's teammate entry, shown only while there are teammates to mark. */
	UPROPERTY(Transient)
	TObjectPtr<UWidget> TeamLegend;

	UPROPERTY(Transient)
	TObjectPtr<UButton> CloseButton;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UWidget>> TeammateDots;

	FVector2D WorldMin = FVector2D::ZeroVector;
	float WorldSize = 1.f;
	TOptional<FVector2D> ShownMarker;
	bool bLabelsBuilt = false;
};

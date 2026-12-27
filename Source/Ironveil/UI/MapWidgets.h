#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Components/Widget.h"
#include "MapWidgets.generated.h"

class AIronveilMapInfo;
struct FIronveilMapPlace;
class UBorder;
class UButton;
class UCanvasPanel;
class UCanvasPanelSlot;
class UImage;
class UStackBox;
class UTextBlock;
class UWidget;

/** A teammate on the maps. */
struct FMapMate
{
	FVector Location = FVector::ZeroVector;
	FText Name;
	/** Their place in the team, 1 up (IronveilUIStyle::GetTeammateColor). */
	int32 Number = 0;
};

/** The match's plane, while the player waits for it on the airfield, is in it or on the way down from it. All in world X and Y. */
struct FMapFlight
{
	FVector2D Start = FVector2D::ZeroVector;
	/** Between these two places the door is open. */
	FVector2D DoorOpens = FVector2D::ZeroVector;
	FVector2D DoorCloses = FVector2D::ZeroVector;
	FVector2D Plane = FVector2D::ZeroVector;
	/** Degrees; 0 is north, 90 east. */
	float Heading = 0.f;
	/** The player still waits for it: the full map shows which way it will fly, to plan the jump by. */
	bool bAhead = false;
	/** The player is in it: the plane's mark stands for them. */
	bool bAboard = false;
	/** It has not flown off yet. */
	bool bPlaneThere = false;
	/** Its way fades from the maps once it has. */
	float Opacity = 1.f;
};

/** Where the local player and their teammates are, for the minimap, compass and full map (gathered by AIronveilHUD). */
struct FMapView
{
	FVector PlayerLocation = FVector::ZeroVector;
	/** Which way the body faces (the arrow) and the view looks (the compass), degrees; 0 is north, 90 east. */
	float PlayerYaw = 0.f;
	float ViewYaw = 0.f;
	bool bHasPlayer = false;
	TArray<FMapMate> Teammates;
	/** The named place the player is in, if any. */
	FText PlaceName;
	/** The whole map's name, for between its places. */
	FText MapName;
	/** The spot the player marked on the full map, if any (world X and Y). */
	TOptional<FVector2D> Marker;
	TOptional<FMapFlight> Flight;
	/** The player is on the airfield, far off the map: the full map marks it at its edge (UFullMapWidget::SetAirfield). */
	bool bOnAirfield = false;
	/** Under the canopy: where the player will come down as they fly now (world X and Y), and whether only the land's edge keeps them there. */
	TOptional<FVector2D> Landing;
	bool bLandingAtBorder = false;
	/** Something stands right under the compass (a callout, the death card): the marker's distance steps out of its way. */
	bool bUnderCompassTaken = false;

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

/** The plane's way over a map: a line across it, solid where players may still jump, faint before, after and behind the plane. */
UCLASS()
class IRONVEIL_API UFlightLineWidget : public UWidget
{
	GENERATED_BODY()

public:
	/** All in the widget's own units, from its top left corner. */
	void SetLine(const FVector2D& Start, const FVector2D& DoorOpens, const FVector2D& DoorCloses, const FVector2D& End, const FVector2D& Plane);

	virtual void ReleaseSlateResources(bool bReleaseChildren) override;

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;

private:
	TSharedPtr<class SIronveilFlightLine> Line;
};

/**
 * The HUD's map layer, drawn only on maps with an AIronveilMapInfo: a square minimap in the top right corner, north
 * up, about 320 m across (the whole map on the way down from the plane), with the player's arrow in the middle, teammates by number and the place name under it;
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

	/** The marker while it is in the window, and the pointer on the window's border towards one that is not. */
	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> MarkerPin;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> MarkerPointer;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> NorthText;

	UPROPERTY(Transient)
	TObjectPtr<UFlightLineWidget> FlightLine;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> PlaneMark;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> LandingRing;

	/** The teammates' number badges, and the two parts of each that change. */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UWidget>> TeammateBadges;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UImage>> TeammatePlates;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UTextBlock>> TeammateNumbers;

	UPROPERTY(Transient)
	TObjectPtr<UCompassWidget> Compass;

	/** Where the map picture's window was last centred, so it is set again only once the player has moved. */
	FVector2f ShownCenter = FVector2f(-1.f);
	/** Half the window's side, as a share of the map picture's; on touching down it closes in from the whole map to what is near. */
	float ShownHalf = 0.f;
	float HalfFrom = 0.f;
	float HalfTo = 0.f;
	float HalfEase = 1.f;
	FVector2D WorldMin = FVector2D::ZeroVector;
	float WorldSize = 1.f;
};

/**
 * The full map (M, the touch minimap, holding the gamepad's View button), over the whole screen: the map picture with
 * an eight by eight grid (A to H west to east, 1 to 8 north to south) and a line round it, the country beyond it dimmed,
 * every place's name, the player's arrow and the teammates by name. A finger drags it, two pinch it larger, and the
 * wheel and the buttons at the right do the same; a tap sets the player's own marker, which the minimap and the compass
 * then show, and a tap on the marker takes it away. While the players wait on the airfield it shows where that is and the
 * way the plane will take. It covers the match like the bag screen; Close or the map key shuts it.
 */
UCLASS()
class IRONVEIL_API UFullMapWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	void SetMap(const AIronveilMapInfo* Info);
	/** The airfield the players wait on, off the map (world X and Y). After SetMap. */
	void SetAirfield(const FText& Name, const FVector2D& Location);
	void Refresh(const FMapView& View);
	/** The map stands over the game, so it carries what may not be missed: before the flight the call to board, on the way down the door's time, who is still aboard and, on touch, the button. */
	void ShowDrop(const struct FIronveilHUDViewData& Data, bool bTouch);

	TFunction<void()> OnClosed;
	/** One of its two drop buttons was pressed: out of the door, or the canopy open. */
	TFunction<void()> OnDropPressed;
	/** The player set their marker (world X and Y), or took it away (unset). */
	TFunction<void(const TOptional<FVector2D>&)> OnMarkerChanged;

protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;
	virtual FReply NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
	virtual FReply NativeOnMouseMove(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
	virtual FReply NativeOnMouseButtonUp(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
	virtual FReply NativeOnMouseWheel(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
	virtual FReply NativeOnTouchStarted(const FGeometry& InGeometry, const FPointerEvent& InGestureEvent) override;
	virtual FReply NativeOnTouchMoved(const FGeometry& InGeometry, const FPointerEvent& InGestureEvent) override;
	virtual FReply NativeOnTouchEnded(const FGeometry& InGeometry, const FPointerEvent& InGestureEvent) override;
	virtual void NativeOnMouseCaptureLost(const FCaptureLostEvent& CaptureLostEvent) override;

private:
	/** A finger (or the mouse) on the map, where it last was on the board. */
	struct FHold
	{
		uint32 Pointer = 0;
		FVector2D At = FVector2D::ZeroVector;
	};

	/** Where the title and the legend stand: in two corners of the screen, on the airfield in those that its mark leaves free, or, on a screen with no room beside the map, there each on one line over and under it. */
	enum class EPanels : uint8 { Corners, AirfieldCorners, Lines };

	/** Something that keeps its size while the map under it grows: a name, with its step aside from its own spot. */
	struct FPinned
	{
		TWeakObjectPtr<UCanvasPanelSlot> Slot;
		FVector2D UV = FVector2D::ZeroVector;
		FVector2D Aside = FVector2D::ZeroVector;
	};

	void BuildLayout();
	UWidget* BuildAirfieldMark();
	/** The map's side on the board at the present zoom, in layout units. */
	double GetMapUnits() const;
	/** Where a world location falls on the map picture, 0 to 1. */
	FVector2D ToUV(const FVector2D& World) const;
	/** Between the map picture and the board (the whole screen). */
	FVector2D ToBoard(const FVector2D& UV) const;
	FVector2D FromBoard(const FVector2D& Spot) const;
	FVector2D GetBoardSpot(const FPointerEvent& Event) const;
	/** Keeps the map on the screen: it fills it, or stands in its middle where it is smaller. */
	void KeepOnBoard();
	/** Zooms so that what is under Focus (on the board) stays there. */
	void ZoomTo(double NewZoom, const FVector2D& Focus);
	/** Puts the pictures, the grid and the names where the view now has them. */
	void LayOut();
	/** Puts the arrow, the teammates and the marker there. */
	void PlacePeople();
	/** Where the door opens, or, where that is off the screen or under a panel or button, the next place on the line that can be seen. */
	void PlaceWayMark(const FBox2D& OnBoard);
	/** Just off the map, where the straight way from its middle to the airfield leaves it. */
	void PlaceAirfield();
	void PlacePanels(bool bOnAirfield);

	void HoldDown(uint32 Pointer, const FVector2D& Spot);
	void HoldMove(uint32 Pointer, const FVector2D& Spot);
	void HoldUp(uint32 Pointer, bool bTapCounts);
	/** A tap on the board: on the map it sets or takes away the marker. */
	void TapMap(const FVector2D& Spot);
	/** Adds one place name where it fits: inside the frame and clear of the boxes in Taken, which it then joins. */
	void AddPlaceLabel(const FIronveilMapPlace& Place, TArray<FBox2D>& Taken);

	UFUNCTION()
	void HandleCloseClicked();

	UFUNCTION()
	void HandleRemoveMarkerClicked();

	UFUNCTION()
	void HandleZoomInClicked();

	UFUNCTION()
	void HandleZoomOutClicked();

	UPROPERTY(Transient)
	TObjectPtr<UCanvasPanel> Board;

	UPROPERTY(Transient)
	TObjectPtr<UImage> WideImage;

	UPROPERTY(Transient)
	TObjectPtr<UImage> MapImage;

	/** The line round the map: left, top, right, bottom. */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UWidget>> FrameLines;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UWidget>> ColumnLines;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UWidget>> RowLines;

	/** Each letter and number on its own small dark plate. */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UWidget>> ColumnLetters;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UWidget>> RowNumbers;

	/** The teammates' number badges, and the two parts of each that change. */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UWidget>> TeammateBadges;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UImage>> TeammatePlates;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UTextBlock>> TeammateNumbers;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UTextBlock>> TeammateNames;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> MarkerPin;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> PlayerArrow;

	UPROPERTY(Transient)
	TObjectPtr<UFlightLineWidget> FlightLine;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> PlaneMark;

	/** Where the door will open, turned the way the plane will fly, and its entry in the legend: while the players wait for it. */
	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> WayMark;

	UPROPERTY(Transient)
	TObjectPtr<UWidget> WayLegend;

	/** The airfield's name, how far off it is and, at the lower right corner of them all, its sign; and the pointer from the sign on to the real place. */
	UPROPERTY(Transient)
	TObjectPtr<UWidget> AirfieldMark;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> AirfieldWay;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> AirfieldName;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> AirfieldDistance;

	/** "You are at Harrow Airfield". */
	FText AirfieldLine;
	FVector2D AirfieldLocation = FVector2D::ZeroVector;

	/** Where the player will come down, and its entry in the legend. */
	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> LandingRing;

	UPROPERTY(Transient)
	TObjectPtr<UWidget> LandingLegend;

	/** The legend's entries for the plane's way, shown only with it, and for the player's arrow, which the plane's mark stands for in it. */
	UPROPERTY(Transient)
	TObjectPtr<UWidget> FlightLegend;

	UPROPERTY(Transient)
	TObjectPtr<UWidget> YouLegend;

	/** Under the grid's line on the way down. */
	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> DropText;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> AboardText;

	/** Made with the first drop on touch. */
	UPROPERTY(Transient)
	TObjectPtr<class UTouchDropButtonWidget> DropButton;

	UPROPERTY(Transient)
	TObjectPtr<class UTouchDropButtonWidget> OpenButton;

	UPROPERTY(Transient)
	TObjectPtr<UCanvasPanel> SafeCanvas;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> TitleText;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> WhereText;

	/** The map's name and where the player is, and what the marks mean, with their entries: under one another, or side by side. */
	UPROPERTY(Transient)
	TObjectPtr<UBorder> TitlePanel;

	UPROPERTY(Transient)
	TObjectPtr<UStackBox> TitleEntries;

	UPROPERTY(Transient)
	TObjectPtr<UBorder> LegendPanel;

	UPROPERTY(Transient)
	TObjectPtr<UStackBox> LegendEntries;

	/** The legend's marker entry: how to set one, or how far off it is. */
	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> MarkerText;

	/** How far one square of the grid is on the ground. */
	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> ScaleText;

	/** The legend's teammate entry, shown only while there are teammates to mark. */
	UPROPERTY(Transient)
	TObjectPtr<UWidget> TeamLegend;

	UPROPERTY(Transient)
	TObjectPtr<UButton> CloseButton;

	UPROPERTY(Transient)
	TObjectPtr<UButton> RemoveMarkerButton;

	UPROPERTY(Transient)
	TObjectPtr<UButton> ZoomInButton;

	UPROPERTY(Transient)
	TObjectPtr<UButton> ZoomOutButton;

	TArray<FPinned> Names;
	TArray<FHold, TInlineAllocator<2>> Holds;
	/** Where the one finger down first touched, while it may still be a tap. */
	TOptional<FVector2D> TapStart;

	/** The last view given, so the marks can move with the map between two of them. */
	FMapView Shown;
	FVector2D WorldMin = FVector2D::ZeroVector;
	float WorldSize = 1.f;
	/** How many times as wide as the map the dimmed picture round it is; 0 without one. */
	double WideScale = 0.0;

	/** The view: how large, and which point of the map picture stands in the middle of the screen. */
	double Zoom = 1.0;
	FVector2D Center = FVector2D(0.5);
	FVector2D BoardSize = FVector2D::ZeroVector;
	EPanels Panels = EPanels::Corners;
	bool bLabelsBuilt = false;
};

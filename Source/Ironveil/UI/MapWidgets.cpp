#include "UI/MapWidgets.h"

#include "Blueprint/WidgetTree.h"
#include "Brushes/SlateColorBrush.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Image.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/SizeBox.h"
#include "Components/StackBox.h"
#include "Components/StackBoxSlot.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Engine/Texture2D.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "Rendering/DrawElements.h"
#include "Rendering/SlateRenderer.h"
#include "UI/IronveilUIResources.h"
#include "UI/IronveilUIStyle.h"
#include "UI/TouchHUDWidget.h"
#include "Widgets/SLeafWidget.h"
#include "World/IronveilMapInfo.h"

#define LOCTEXT_NAMESPACE "IronveilMap"

const FVector2D UMapHUDWidget::MinimapOffset(28.f, 22.f);

namespace
{
	/** The minimap shows this many metres across, but on a small map no more than this share of it, so it stays a closer look than the full map. */
	constexpr float MinimapMetres = 320.f;
	constexpr float MinimapLargestShare = 0.6f;
	/** The pictures are bright daylight; dimmed, the arrow, the names and the grid stand out on them. */
	const FLinearColor MinimapTint(0.6f, 0.56f, 0.57f);
	const FLinearColor FullMapTint(0.5f, 0.47f, 0.48f);
	/** The country beyond the map's edge: there to see, plainly not to go to. */
	const FLinearColor WideMapTint(0.17f, 0.165f, 0.175f);
	/** The player's arrow stays this far inside the minimap's edge. */
	constexpr float MinimapArrowInset = 17.f;
	const FLinearColor MapFrameColor = IronveilUIStyle::TextColor.CopyWithNewOpacity(0.4f);
	/** The map's side in the full map's own units, in which its names are laid out: about the size it opens at. */
	constexpr float FullMapSize = 990.f;
	/** Room left over and under the whole map when it is fully zoomed out. */
	constexpr float FullMapMargin = 45.f;
	/** Zoomed in, the map's sides can be pulled in this far, out from under the panels and buttons. */
	const FVector2D FullMapPull(440.f, 60.f);
	constexpr float FullMapLargestZoom = 3.5f;
	constexpr float ZoomButtonStep = 1.5f;
	constexpr float ZoomWheelStep = 1.2f;
	/** A finger that has gone no further than this has tapped; further, it drags the map. */
	constexpr float TapSlop = 16.f;
	constexpr int32 GridCells = 8;
	constexpr float LegendMarkWidth = 40.f;
	constexpr float MapPanelOpacity = 1.f;
	const FLinearColor GridLineColor = IronveilUIStyle::TextColor.CopyWithNewOpacity(0.14f);
	/** The dark plate under each of the grid's letters and numbers, and how far in from the map's edge it stands. */
	constexpr float GridPlateSize = 30.f;
	constexpr float GridPlateInset = 5.f;
	/** The buttons lie straight on the picture, which is as light as their words in places. */
	constexpr float MapButtonGround = 0.62f;
	constexpr float MapZoomSignSize = 32.f;
	constexpr float GridPlateOpacity = 0.6f;
	constexpr int32 MaxTeammateDots = 8;
	constexpr float MinimapBadgeSize = 24.f;
	constexpr float FullMapBadgeSize = 28.f;
	/** The player's own marker: amber, apart from the arrow's green and the teammates' colours. */
	const FLinearColor MarkerColor = IronveilUIStyle::CriticalColor;
	constexpr float MinimapPinSize = 26.f;
	/** A pin whose foot is nearer the top than this would be cut off by it. */
	constexpr double MinimapPinHeight = 34.0;
	/** The pointer towards a marker off the minimap, and how far in from the border its middle is. */
	constexpr float MinimapPointerSize = 28.f;
	constexpr double MinimapPointerInset = 17.0;
	const FVector2D MapPointerShape(0.66, 1.2);
	constexpr float MinimapPlaneSize = 30.f;
	constexpr float FullMapPlaneSize = 44.f;
	constexpr float FullMapWaySize = 34.f;
	/** The airfield's sign, the plane on it, and how far beyond the map's edge it stands: far enough not to look like a place in the map's own corner. */
	constexpr float AirfieldBadgeSize = 48.f;
	constexpr float AirfieldSignSize = 27.f;
	constexpr double AirfieldBeyond = 64.0;
	/** The pointer from the sign on to the real airfield, and how far its middle is from the sign's edge. */
	constexpr float AirfieldWaySize = 24.f;
	constexpr double AirfieldWayGap = 16.0;
	/** The panels and the buttons over the map keep this far from the screen's sides, and one from the other. */
	const FVector2D MapPanelInset(36.f, 45.f);
	constexpr float MapPanelGap = 14.f;
	const FMargin MapPanelPadding(24.f, 18.f);
	/** The room over each entry of the title panel, and round each of the legend's. */
	constexpr float MapTitleGaps[] = { 0.f, 6.f, 14.f, 4.f };
	const FMargin MapLegendGap(0.f, 6.f);
	/** With less room than this beside the whole map (3:2, 16:10, 4:3) the panels would lie on its land. */
	constexpr double MapPanelRoom = 430.0;
	/** There each is one line instead, in the margin over or under the map: its distance from the screen's edge, and the room round its entries. */
	constexpr float MapLineInset = 2.f;
	const FMargin MapLinePadding(4.f, 3.f);
	const FMargin MapLineGap(14.f, 0.f);
	/** The ring where the player will come down: about 12 and 20 pixels across on a 720-tall phone picture. */
	constexpr float MinimapLandingSize = 16.f;
	constexpr float FullMapLandingSize = 27.f;
	/** On touching down the small map closes in over this long (seconds). */
	constexpr float MinimapEaseSeconds = 0.4f;
	constexpr float MapDropFontSize = 26.f;
	/** The plane's way, in layout units: 2 pixels wide on a 576-tall phone picture, with a dark edge of one more. */
	constexpr float FlightLineWidth = 4.f;
	constexpr float FlightLineEdge = 2.f;
	constexpr float FlightLineShutOpacity = 0.35f;
	/** The N gives way to a pointer standing in its place. */
	constexpr double MinimapNorthHalfWidth = 26.0;
	constexpr float FullMapPinSize = 40.f;
	/** Over the picture, its grid and the plane's line: the places' names, then the others, then the player's own marks. */
	constexpr int32 FullMapNameLayer = 1;
	constexpr int32 FullMapPeopleLayer = 2;
	constexpr int32 FullMapOwnLayer = 3;
	/** The pin's tip is its foot; the glyph's square has this share of room under it. */
	constexpr float PinFoot = 0.94f;
	/** A press this near the pin takes it away rather than moving it. */
	constexpr float PinPressRadius = 34.f;

	FSlateFontInfo GetMapDropFont()
	{
		FSlateFontInfo Font = IronveilUIStyle::GetFont(IronveilUIStyle::ETextStyle::Label);
		Font.Size = MapDropFontSize;
		return Font;
	}

	USizeBox* MapSized(UWidgetTree* Tree, UWidget* Child, const FVector2D& Size)
	{
		USizeBox* Box = Tree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
		Box->SetWidthOverride(Size.X);
		Box->SetHeightOverride(Size.Y);
		Box->SetContent(Child);
		return Box;
	}

	/** Child inside a one-unit light line. */
	UBorder* WithMapFrame(UWidgetTree* Tree, UWidget* Child)
	{
		UBorder* Frame = IronveilUIStyle::MakeFill(Tree, MapFrameColor);
		Frame->SetPadding(FMargin(1.f));
		Frame->SetContent(Child);
		return Frame;
	}

	FSlateBrush MapBrush(UTexture2D* Texture, const FVector2D& Size, const FBox2f& UVRegion)
	{
		FSlateBrush Brush;
		Brush.SetResourceObject(Texture);
		Brush.ImageSize = FVector2f(Size);
		Brush.DrawAs = ESlateBrushDrawType::Image;
		Brush.SetUVRegion(UVRegion);
		return Brush;
	}

	/** Room kept round each place name, and between the names and the frame (clear of the grid's letters and numbers). */
	constexpr float LabelPadding = 4.f;
	constexpr float LabelFrameMargin = 42.f;

	/** A label's drawn size in layout units, from the font itself. */
	FVector2D MeasureMapLabel(const FString& Words, const FSlateFontInfo& Font)
	{
		if (!FSlateApplication::IsInitialized())
		{
			return FVector2D(Words.Len() * Font.Size * 0.6f, Font.Size * 1.4f);
		}
		return FSlateApplication::Get().GetRenderer()->GetFontMeasureService()->Measure(Words, Font);
	}

	/** Moves a label's centre so the whole label lies inside the map, off the grid's letters and numbers. */
	FVector2D ClampInsideMap(const FVector2D& Center, const FVector2D& Size)
	{
		const FVector2D Half = Size * 0.5f;
		const float Low = LabelFrameMargin;
		const float High = FullMapSize - LabelFrameMargin * 0.5f;
		return FVector2D(
			FMath::Clamp(Center.X, Low + Half.X, FMath::Max(Low + Half.X, High - Half.X)),
			FMath::Clamp(Center.Y, Low + Half.Y, FMath::Max(Low + Half.Y, High - Half.Y)));
	}

	/** 'A' to 'H' west to east and 1 to 8 north to south, for a point on the map (UV 0..1). */
	FText GridName(const FVector2D& UV)
	{
		const int32 Column = FMath::Clamp(FMath::FloorToInt(UV.X * GridCells), 0, GridCells - 1);
		const int32 Row = FMath::Clamp(FMath::FloorToInt(UV.Y * GridCells), 0, GridCells - 1);
		return FText::FromString(FString::Printf(TEXT("%c%d"), TEXT('A') + Column, Row + 1));
	}

	FText CompassLabel(int32 Angle)
	{
		switch (Angle)
		{
		case 0: return LOCTEXT("North", "N");
		case 45: return LOCTEXT("NorthEast", "NE");
		case 90: return LOCTEXT("East", "E");
		case 135: return LOCTEXT("SouthEast", "SE");
		case 180: return LOCTEXT("South", "S");
		case 225: return LOCTEXT("SouthWest", "SW");
		case 270: return LOCTEXT("West", "W");
		case 315: return LOCTEXT("NorthWest", "NW");
		default: return FText::AsNumber(Angle);
		}
	}

	FText CompassWords(float Degrees)
	{
		return CompassLabel(FMath::RoundToInt(FRotator::ClampAxis(Degrees) / 45.f) % 8 * 45);
	}

	UTextBlock* MakeMapPin(UWidgetTree* Tree, UCanvasPanel* Canvas, float Size)
	{
		UTextBlock* Pin = IronveilUIStyle::MakeHudIcon(Tree, IronveilIcons::Pin, Size, MarkerColor);
		UCanvasPanelSlot* PinSlot = Canvas->AddChildToCanvas(Pin);
		PinSlot->SetAutoSize(true);
		PinSlot->SetAlignment(FVector2D(0.5f, PinFoot));
		Pin->SetVisibility(ESlateVisibility::Collapsed);
		return Pin;
	}

	/** One of the grid's letters or numbers on its plate, placed later. */
	UWidget* AddGridMark(UWidgetTree* Tree, UCanvasPanel* Canvas, const FText& Words, const FVector2D& Alignment)
	{
		UBorder* Plate = Tree->ConstructWidget<UBorder>(UBorder::StaticClass());
		Plate->SetBrush(IronveilUIStyle::MakeRoundedBrush(IronveilUIStyle::BackdropColor.CopyWithNewOpacity(GridPlateOpacity), IronveilUIStyle::SmallCornerRadius));
		Plate->SetPadding(FMargin(0.f));
		Plate->SetHorizontalAlignment(HAlign_Center);
		Plate->SetVerticalAlignment(VAlign_Center);
		Plate->SetContent(IronveilUIStyle::MakeText(Tree, Words, IronveilUIStyle::ETextStyle::Caption, IronveilUIStyle::TextColor));
		UWidget* Mark = MapSized(Tree, Plate, FVector2D(GridPlateSize));
		UCanvasPanelSlot* MarkSlot = Canvas->AddChildToCanvas(Mark);
		MarkSlot->SetAutoSize(true);
		MarkSlot->SetAlignment(Alignment);
		return Mark;
	}
}

float FMapView::GetMarkerBearing() const
{
	const FVector2D Way = Marker.GetValue() - FVector2D(PlayerLocation);
	return FRotator::ClampAxis(FMath::RadiansToDegrees(FMath::Atan2(Way.Y, Way.X)));
}

int32 FMapView::GetMarkerMetres() const
{
	return FMath::RoundToInt(FVector2D::Distance(Marker.GetValue(), FVector2D(PlayerLocation)) / 100.f);
}

/** UCompassWidget's drawing. */
class SIronveilCompass : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SIronveilCompass) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs)
	{
		using namespace IronveilUIStyle;
		MarkFont = WithEdge(GetFont(ETextStyle::Label), MarkFontSize);
		BearingFont = WithEdge(GetFont(ETextStyle::NumberSmall), BearingFontSize);
		PinFont = WithEdge(UIronveilUIResources::GetFont(EIronveilFont::Icon, PinFontSize), PinFontSize);
		PinWords = UIronveilUIResources::GetIconText(IronveilIcons::Pin).ToString();
		const TSharedRef<FSlateFontMeasure> Measure = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
		for (int32 Angle = 0; Angle < 360; Angle += LabelStep)
		{
			FMark& Mark = Marks.AddDefaulted_GetRef();
			Mark.Words = CompassLabel(Angle).ToString();
			Mark.Size = Measure->Measure(Mark.Words, MarkFont);
		}
		PinSize = Measure->Measure(PinWords, PinFont);
		SetHeading(0.f);
	}

	/** No marker with a negative distance. */
	void SetMarker(float BearingDegrees, int32 Metres)
	{
		MarkerBearing = BearingDegrees;
		if (Metres != MarkerMetres)
		{
			MarkerMetres = Metres;
			if (Metres >= 0)
			{
				MarkerWords = FText::Format(LOCTEXT("MarkerMetres", "{0} m"), Metres).ToString();
				MarkerSize = FSlateApplication::Get().GetRenderer()->GetFontMeasureService()->Measure(MarkerWords, MarkFont);
			}
		}
		Invalidate(EInvalidateWidgetReason::Paint);
	}

	void SetHeading(float Degrees)
	{
		Heading = FRotator::ClampAxis(Degrees);
		const int32 Whole = FMath::RoundToInt(Heading) % 360;
		if (Whole != Bearing)
		{
			Bearing = Whole;
			BearingWords = FString::FromInt(Whole);
			BearingSize = FSlateApplication::Get().GetRenderer()->GetFontMeasureService()->Measure(BearingWords, BearingFont);
		}
		Invalidate(EInvalidateWidgetReason::Paint);
	}

	virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(Width, Height); }

	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
		FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override
	{
		const FLinearColor Tint = InWidgetStyle.GetColorAndOpacityTint();
		const float PixelsPerDegree = Width / DegreesShown;
		const int32 First = FMath::CeilToInt((Heading - DegreesShown * 0.5f) / TickStep);
		const int32 Last = FMath::FloorToInt((Heading + DegreesShown * 0.5f) / TickStep);
		for (int32 Step = First; Step <= Last; ++Step)
		{
			const int32 Angle = Step * TickStep;
			const float Delta = Angle - Heading;
			const float X = Width * 0.5f + Delta * PixelsPerDegree;
			// Full strength between the bearing in the middle and the ends, gone just before either.
			const float EndFade = 1.f - FMath::SmoothStep(DegreesShown * 0.5f - 22.f, DegreesShown * 0.5f - 2.f, FMath::Abs(Delta));
			const float TickStrength = EndFade * FMath::SmoothStep(4.f, 7.f, FMath::Abs(Delta));
			const int32 Wrapped = ((Angle % 360) + 360) % 360;
			const bool bLabelled = Wrapped % LabelStep == 0;
			const float TickHeight = bLabelled ? 11.f : 6.f;
			if (TickStrength > 0.02f)
			{
				const FLinearColor Ink = IronveilUIStyle::TextColor;
				PaintBox(OutDrawElements, LayerId, AllottedGeometry, X - 2.f, TickTop - 1.f, 4.f, TickHeight + 2.f,
					Tint * FLinearColor(0.f, 0.f, 0.f, 0.4f * TickStrength));
				PaintBox(OutDrawElements, LayerId + 1, AllottedGeometry, X - 1.f, TickTop, 2.f, TickHeight,
					Tint * Ink.CopyWithNewOpacity((bLabelled ? 0.95f : 0.6f) * TickStrength));
			}
			// Nearer than this a label crowds the bearing in the middle.
			const float LabelStrength = EndFade * FMath::SmoothStep(LabelClearFrom, LabelClearTo, FMath::Abs(Delta));
			if (bLabelled && LabelStrength > 0.02f)
			{
				const FMark& Mark = Marks[Wrapped / LabelStep];
				PaintWords(OutDrawElements, LayerId + 2, AllottedGeometry, Mark.Words, MarkFont, Mark.Size, X, LabelTop,
					Tint * IronveilUIStyle::TextColor.CopyWithNewOpacity(LabelStrength));
			}
		}
		// The notch in the accent, and the bearing under it.
		PaintBox(OutDrawElements, LayerId, AllottedGeometry, Width * 0.5f - 2.5f, 0.f, 5.f, NotchHeight + 1.f, Tint * FLinearColor(0.f, 0.f, 0.f, 0.45f));
		PaintBox(OutDrawElements, LayerId + 1, AllottedGeometry, Width * 0.5f - 1.5f, 0.f, 3.f, NotchHeight, Tint * IronveilUIStyle::AccentColor);
		PaintWords(OutDrawElements, LayerId + 2, AllottedGeometry, BearingWords, BearingFont, BearingSize, Width * 0.5f, BearingTop, Tint * IronveilUIStyle::TextColor);
		if (MarkerMetres >= 0)
		{
			// The marker hangs under the strip; one that is behind or far to a side waits, paler, at that end.
			const float Delta = FMath::FindDeltaAngleDegrees(Heading, MarkerBearing);
			const float Reach = DegreesShown * 0.5f - 6.f;
			const float X = Width * 0.5f + FMath::Clamp(Delta, -Reach, Reach) * PixelsPerDegree;
			const FLinearColor Ink = Tint * MarkerColor.CopyWithNewOpacity(FMath::Abs(Delta) > Reach ? 0.6f : 1.f);
			const float Across = PinSize.X + MarkerSize.X;
			PaintWords(OutDrawElements, LayerId + 2, AllottedGeometry, PinWords, PinFont, PinSize, X - Across * 0.5f + PinSize.X * 0.5f, MarkerTop - 1.f, Ink);
			PaintWords(OutDrawElements, LayerId + 2, AllottedGeometry, MarkerWords, MarkFont, MarkerSize, X + Across * 0.5f - MarkerSize.X * 0.5f, MarkerTop, Ink);
		}
		return LayerId + 3;
	}

private:
	static constexpr float Width = 720.f;
	static constexpr float Height = 44.f;
	static constexpr float DegreesShown = 120.f;
	static constexpr int32 TickStep = 5;
	static constexpr int32 LabelStep = 15;
	/** Degrees from the middle: 72 units, about 48 pixels on a 720-tall phone picture. */
	static constexpr float LabelClearFrom = 12.f;
	static constexpr float LabelClearTo = 14.f;
	static constexpr float TickTop = 2.f;
	static constexpr float LabelTop = 16.f;
	static constexpr float NotchHeight = 8.f;
	static constexpr float BearingTop = 9.f;
	static constexpr float MarkFontSize = 18.f;
	static constexpr float BearingFontSize = 23.f;
	static constexpr float PinFontSize = 20.f;
	/** Clear of the headings above it. */
	static constexpr float MarkerTop = 70.f;
	static constexpr float ShadowDrop = 2.f;
	static inline const FLinearColor EdgeColor = FLinearColor(0.003f, 0.0036f, 0.0036f, 0.85f);

	struct FMark
	{
		FString Words;
		FVector2D Size = FVector2D::ZeroVector;
	};

	static FSlateFontInfo WithEdge(FSlateFontInfo Font, float Size)
	{
		Font.Size = Size;
		Font.OutlineSettings.OutlineSize = 1;
		Font.OutlineSettings.OutlineColor = EdgeColor;
		return Font;
	}

	void PaintBox(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geometry, float X, float Y, float SizeX, float SizeY, const FLinearColor& Color) const
	{
		FSlateDrawElement::MakeBox(Out, Layer, Geometry.ToPaintGeometry(FVector2f(SizeX, SizeY), FSlateLayoutTransform(FVector2f(X, Y))), &Fill, ESlateDrawEffect::None, Color);
	}

	static void PaintWords(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geometry, const FString& Words, FSlateFontInfo Font, const FVector2D& Size, float CenterX, float Top, const FLinearColor& Color)
	{
		// The edge fades with the letters, and so does the shadow under them that keeps them legible over a white cloud.
		Font.OutlineSettings.OutlineColor.A *= Color.A;
		const float Left = CenterX - Size.X * 0.5f;
		FSlateDrawElement::MakeText(Out, Layer, Geometry.ToPaintGeometry(FVector2f(Size), FSlateLayoutTransform(FVector2f(Left, Top + ShadowDrop))),
			Words, Font, ESlateDrawEffect::None, Font.OutlineSettings.OutlineColor);
		FSlateDrawElement::MakeText(Out, Layer + 1, Geometry.ToPaintGeometry(FVector2f(Size), FSlateLayoutTransform(FVector2f(Left, Top))),
			Words, Font, ESlateDrawEffect::None, Color);
	}

	FSlateColorBrush Fill{ FLinearColor::White };
	FSlateFontInfo MarkFont;
	FSlateFontInfo BearingFont;
	TArray<FMark> Marks;
	FString BearingWords;
	FVector2D BearingSize = FVector2D::ZeroVector;
	FSlateFontInfo PinFont;
	FString PinWords;
	FVector2D PinSize = FVector2D::ZeroVector;
	FString MarkerWords;
	FVector2D MarkerSize = FVector2D::ZeroVector;
	float MarkerBearing = 0.f;
	int32 MarkerMetres = INDEX_NONE;
	float Heading = 0.f;
	int32 Bearing = INDEX_NONE;
};

TSharedRef<SWidget> UCompassWidget::RebuildWidget()
{
	Strip = SNew(SIronveilCompass);
	Strip->SetHeading(Heading);
	Strip->SetMarker(MarkerBearing, MarkerMetres);
	return Strip.ToSharedRef();
}

void UCompassWidget::ReleaseSlateResources(bool bReleaseChildren)
{
	Super::ReleaseSlateResources(bReleaseChildren);
	Strip.Reset();
}

void UCompassWidget::SetHeading(float Degrees)
{
	if (!FMath::IsNearlyEqual(Degrees, Heading, 0.02f))
	{
		Heading = Degrees;
		if (Strip)
		{
			Strip->SetHeading(Degrees);
		}
	}
}

void UCompassWidget::SetMarker(float BearingDegrees, int32 Metres)
{
	if (Metres != MarkerMetres || !FMath::IsNearlyEqual(BearingDegrees, MarkerBearing, 0.05f))
	{
		MarkerBearing = BearingDegrees;
		MarkerMetres = Metres;
		if (Strip)
		{
			Strip->SetMarker(BearingDegrees, Metres);
		}
	}
}

void UCompassWidget::ClearMarker()
{
	SetMarker(0.f, INDEX_NONE);
}

// -------------------------------------------------------------------------------------------------------------------

/** UFlightLineWidget's drawing. */
class SIronveilFlightLine : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SIronveilFlightLine) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs)
	{
		SetCanTick(false);
	}

	void Set(const TStaticArray<FVector2f, 5>& InSpots)
	{
		// Half a unit is about a quarter of a pixel: less than that is not worth painting again.
		for (int32 Index = 0; Index < Spots.Num(); ++Index)
		{
			if (!Spots[Index].Equals(InSpots[Index], 0.5f))
			{
				Spots = InSpots;
				Invalidate(EInvalidateWidgetReason::Paint);
				return;
			}
		}
	}

	virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D::ZeroVector; }

	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& Culling, FSlateWindowElementList& Out, int32 Layer, const FWidgetStyle& Style, bool bParentEnabled) const override
	{
		const FLinearColor Tint = Style.GetColorAndOpacityTint();
		const FVector2f Way = Spots[3] - Spots[0];
		const auto ShareOf = [&](int32 Index) { return FMath::Clamp(((Spots[Index] - Spots[0]) | Way) / FMath::Max(Way.SizeSquared(), 1.f), 0.f, 1.f); };
		const auto Stretch = [&](float From, float To, float Opacity)
		{
			if (To <= From)
			{
				return;
			}
			// Thickness is in screen pixels.
			const TArray<FVector2f> Ends = { Spots[0] + Way * From, Spots[0] + Way * To };
			FSlateDrawElement::MakeLines(Out, Layer, Geometry.ToPaintGeometry(), Ends, ESlateDrawEffect::None, Tint * FLinearColor(0.f, 0.f, 0.f, 0.5f * Opacity), true, (FlightLineWidth + 2.f * FlightLineEdge) * Geometry.Scale);
			FSlateDrawElement::MakeLines(Out, Layer + 1, Geometry.ToPaintGeometry(), Ends, ESlateDrawEffect::None, Tint * FLinearColor(1.f, 1.f, 1.f, Opacity), true, FlightLineWidth * Geometry.Scale);
		};
		// Bright is where a jump is still to be had: what the plane has behind it is as faint as what the shut door has.
		const float Shuts = ShareOf(2);
		const float Opens = FMath::Min(FMath::Max(ShareOf(1), ShareOf(4)), Shuts);
		Stretch(0.f, Opens, FlightLineShutOpacity);
		Stretch(Opens, Shuts, 1.f);
		Stretch(Shuts, 1.f, FlightLineShutOpacity);
		return Layer + 1;
	}

private:
	/** The start, where the door opens, where it shuts, the end, and the plane. */
	TStaticArray<FVector2f, 5> Spots{ InPlace, FVector2f::ZeroVector };
};

TSharedRef<SWidget> UFlightLineWidget::RebuildWidget()
{
	Line = SNew(SIronveilFlightLine);
	return Line.ToSharedRef();
}

void UFlightLineWidget::ReleaseSlateResources(bool bReleaseChildren)
{
	Super::ReleaseSlateResources(bReleaseChildren);
	Line.Reset();
}

void UFlightLineWidget::SetLine(const FVector2D& Start, const FVector2D& DoorOpens, const FVector2D& DoorCloses, const FVector2D& End, const FVector2D& Plane)
{
	if (Line)
	{
		TStaticArray<FVector2f, 5> Spots;
		Spots[0] = FVector2f(Start);
		Spots[1] = FVector2f(DoorOpens);
		Spots[2] = FVector2f(DoorCloses);
		Spots[3] = FVector2f(End);
		Spots[4] = FVector2f(Plane);
		Line->Set(Spots);
	}
}

namespace
{
	/** How far along a straight line it enters a box and leaves it again; a line that misses the box leaves before it enters. */
	struct FMapLineCrossing
	{
		double Enters = -UE_DOUBLE_BIG_NUMBER;
		double Leaves = UE_DOUBLE_BIG_NUMBER;
	};

	FMapLineCrossing CrossMapBox(const FVector2D& Spot, const FVector2D& Along, const FBox2D& Box)
	{
		FMapLineCrossing Crossing;
		for (int32 Axis = 0; Axis < 2; ++Axis)
		{
			if (FMath::IsNearlyZero(Along[Axis]))
			{
				continue;
			}
			const double ToMin = (Box.Min[Axis] - Spot[Axis]) / Along[Axis];
			const double ToMax = (Box.Max[Axis] - Spot[Axis]) / Along[Axis];
			Crossing.Enters = FMath::Max(Crossing.Enters, FMath::Min(ToMin, ToMax));
			Crossing.Leaves = FMath::Min(Crossing.Leaves, FMath::Max(ToMin, ToMax));
		}
		return Crossing;
	}

	/** Spot, or, while it is outside Room, where the straight line through it along Way enters or leaves Room. */
	FVector2D KeepOnLine(const FVector2D& Spot, const FVector2D& Way, const FBox2D& Room)
	{
		const FVector2D Along = Way.GetSafeNormal();
		const FMapLineCrossing Crossing = CrossMapBox(Spot, Along, Room);
		const FVector2D Kept = Crossing.Enters <= Crossing.Leaves ? Spot + Along * FMath::Clamp(0.0, Crossing.Enters, Crossing.Leaves) : Spot;
		return FVector2D(FMath::Clamp(Kept.X, Room.Min.X, Room.Max.X), FMath::Clamp(Kept.Y, Room.Min.Y, Room.Max.Y));
	}

	/** Spot, or, while it is under Cover, where the straight line through it along Way comes out from under Cover. */
	FVector2D OutFromUnder(const FVector2D& Spot, const FVector2D& Way, const FBox2D& Cover)
	{
		const FVector2D Along = Way.GetSafeNormal();
		return Cover.IsInside(Spot) ? Spot + Along * CrossMapBox(Spot, Along, Cover).Leaves : Spot;
	}

	/** Shows the flight on a map, or takes it away. ToSpot turns a world place into the map widget's own units; the plane waits on its line at the edge of Room while it is beyond it. */
	void ShowFlight(const TOptional<FMapFlight>& Flight, UFlightLineWidget* Line, UTextBlock* Plane, const FBox2D& Room, TFunctionRef<FVector2D(const FVector2D&)> ToSpot)
	{
		Line->SetVisibility(Flight.IsSet() && Flight->Opacity > 0.f ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
		Plane->SetVisibility(Flight.IsSet() && Flight->bPlaneThere ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
		if (!Flight.IsSet())
		{
			return;
		}
		const FVector2D LastStretch = Flight->DoorCloses + (Flight->DoorOpens - Flight->Start);
		Line->SetLine(ToSpot(Flight->Start), ToSpot(Flight->DoorOpens), ToSpot(Flight->DoorCloses), ToSpot(LastStretch), ToSpot(Flight->Plane));
		Line->SetRenderOpacity(Flight->Opacity);
		if (UCanvasPanelSlot* PlaneSlot = Cast<UCanvasPanelSlot>(Plane->Slot))
		{
			PlaneSlot->SetPosition(KeepOnLine(ToSpot(Flight->Plane), ToSpot(LastStretch) - ToSpot(Flight->Start), Room));
		}
		Plane->SetRenderTransformAngle(Flight->Heading);
	}

	UFlightLineWidget* AddFlightLine(UWidgetTree* Tree, UCanvasPanel* Canvas)
	{
		UFlightLineWidget* Line = Tree->ConstructWidget<UFlightLineWidget>(UFlightLineWidget::StaticClass());
		IronveilUIStyle::AddFullScreen(Canvas, Line);
		Line->SetVisibility(ESlateVisibility::Collapsed);
		return Line;
	}

	UTextBlock* AddPlaneMark(UWidgetTree* Tree, UCanvasPanel* Canvas, float Size)
	{
		UTextBlock* Mark = IronveilUIStyle::MakeHudIcon(Tree, IronveilIcons::Aircraft, Size, IronveilUIStyle::TextColor);
		UCanvasPanelSlot* MarkSlot = Canvas->AddChildToCanvas(Mark);
		MarkSlot->SetAutoSize(true);
		MarkSlot->SetAlignment(FVector2D(0.5f));
		Mark->SetVisibility(ESlateVisibility::Collapsed);
		return Mark;
	}

	UTextBlock* AddLandingRing(UWidgetTree* Tree, UCanvasPanel* Canvas, float Size)
	{
		UTextBlock* Ring = IronveilUIStyle::MakeHudIcon(Tree, IronveilIcons::Landing, Size, IronveilUIStyle::AccentColor);
		UCanvasPanelSlot* RingSlot = Canvas->AddChildToCanvas(Ring);
		RingSlot->SetAutoSize(true);
		RingSlot->SetAlignment(FVector2D(0.5f));
		Ring->SetVisibility(ESlateVisibility::Collapsed);
		return Ring;
	}

	/** In the colour of the mark over the picture. */
	void ShowLanding(const FMapView& View, UTextBlock* Ring)
	{
		Ring->SetVisibility(View.Landing.IsSet() ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
		IronveilUIStyle::SetColorIfNew(Ring, View.bLandingAtBorder ? IronveilUIStyle::CriticalColor : IronveilUIStyle::AccentColor);
	}
}

void UMapHUDWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	if (!WidgetTree->RootWidget)
	{
		BuildLayout();
	}
}

void UMapHUDWidget::BuildLayout()
{
	using namespace IronveilUIStyle;

	UCanvasPanel* Root = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("Root"));
	WidgetTree->RootWidget = Root;
	SetVisibility(ESlateVisibility::HitTestInvisible);
	UCanvasPanel* Safe = AddSafeCanvas(WidgetTree, Root);

	// The minimap: a framed, clipped window on the map picture.
	const float Inner = MinimapSize - 2.f;
	UOverlay* Window = WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass());
	Window->SetClipping(EWidgetClipping::ClipToBounds);
	MapImage = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass());
	MapImage->SetColorAndOpacity(MinimapTint);
	UOverlaySlot* ImageSlot = Window->AddChildToOverlay(MapImage);
	ImageSlot->SetHorizontalAlignment(HAlign_Fill);
	ImageSlot->SetVerticalAlignment(VAlign_Fill);
	Markers = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass());
	UOverlaySlot* MarkersSlot = Window->AddChildToOverlay(Markers);
	MarkersSlot->SetHorizontalAlignment(HAlign_Fill);
	MarkersSlot->SetVerticalAlignment(VAlign_Fill);
	FlightLine = AddFlightLine(WidgetTree, Markers);
	PlaneMark = AddPlaneMark(WidgetTree, Markers, MinimapPlaneSize);
	LandingRing = AddLandingRing(WidgetTree, Markers, MinimapLandingSize);
	for (int32 Index = 0; Index < MaxTeammateDots; ++Index)
	{
		const FNumberBadge Badge = MakeNumberBadge(WidgetTree, MinimapBadgeSize);
		UCanvasPanelSlot* BadgeSlot = Markers->AddChildToCanvas(Badge.Root);
		BadgeSlot->SetAutoSize(true);
		BadgeSlot->SetAlignment(FVector2D(0.5f));
		Badge.Root->SetVisibility(ESlateVisibility::Collapsed);
		TeammateBadges.Add(Badge.Root);
		TeammatePlates.Add(Badge.Plate);
		TeammateNumbers.Add(Badge.Number);
	}
	MarkerPin = MakeMapPin(WidgetTree, Markers, MinimapPinSize);
	MarkerPointer = MakeHudIcon(WidgetTree, IronveilIcons::ArrowUp, MinimapPointerSize, MarkerColor);
	// The glyph's three sides are equal, which would point three ways at once.
	MarkerPointer->SetRenderScale(MapPointerShape);
	UCanvasPanelSlot* PointerSlot = Markers->AddChildToCanvas(MarkerPointer);
	PointerSlot->SetAutoSize(true);
	PointerSlot->SetAlignment(FVector2D(0.5f));
	MarkerPointer->SetVisibility(ESlateVisibility::Collapsed);
	PlayerArrow = MakeHudIcon(WidgetTree, IronveilIcons::Heading, 24.f, AccentColor);
	UOverlaySlot* ArrowSlot = Window->AddChildToOverlay(PlayerArrow);
	ArrowSlot->SetHorizontalAlignment(HAlign_Center);
	ArrowSlot->SetVerticalAlignment(VAlign_Center);
	NorthText = MakeHudText(WidgetTree, LOCTEXT("MinimapNorth", "N"), ETextStyle::Caption, TextColor);
	UOverlaySlot* NorthSlot = Window->AddChildToOverlay(NorthText);
	NorthSlot->SetHorizontalAlignment(HAlign_Center);
	NorthSlot->SetVerticalAlignment(VAlign_Top);
	NorthSlot->SetPadding(FMargin(0.f, 3.f, 0.f, 0.f));

	UVerticalBox* Column = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	Column->AddChildToVerticalBox(WithMapFrame(WidgetTree, MapSized(WidgetTree, Window, FVector2D(Inner))));
	PlaceText = MakeHudText(WidgetTree, FText::GetEmpty(), ETextStyle::Label);
	UVerticalBoxSlot* PlaceSlot = Column->AddChildToVerticalBox(PlaceText);
	PlaceSlot->SetHorizontalAlignment(HAlign_Center);
	PlaceSlot->SetPadding(FMargin(0.f, 6.f, 0.f, 0.f));
	AddToCanvas(Safe, Column, FAnchors(1.f, 0.f), FVector2D(1.f, 0.f), FVector2D(-MinimapOffset.X, MinimapOffset.Y));

	Compass = WidgetTree->ConstructWidget<UCompassWidget>(UCompassWidget::StaticClass());
	AddToCanvas(AddMiddleCanvas(WidgetTree, Root), Compass, FAnchors(0.5f, 0.f), FVector2D(0.5f, 0.f), FVector2D(0.f, 14.f));
}

void UMapHUDWidget::SetMap(const AIronveilMapInfo* Info)
{
	if (!Info || !MapImage)
	{
		return;
	}
	WorldMin = Info->WorldMin;
	WorldSize = FMath::Max(Info->WorldSize, 1.f);
	MapImage->SetBrush(MapBrush(Info->MapTexture, FVector2D(MinimapSize), FBox2f(FVector2f(0.f), FVector2f(1.f))));
}

void UMapHUDWidget::Refresh(const FMapView& View)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(MapHUDWidget_Refresh);
	if (!MapImage || !View.bHasPlayer)
	{
		return;
	}
	const float Inner = MinimapSize - 2.f;
	// The window over the picture, centred on the player; at the map's edge it stops and the arrow walks on inside it, so
	// the window never shows what is not on the map.
	const FVector2f Player((View.PlayerLocation.Y - WorldMin.Y) / WorldSize, 1.f - (View.PlayerLocation.X - WorldMin.X) / WorldSize);
	// In the air the whole map is the choice to be made; on the ground, what is near.
	const float WantedHalf = View.Flight.IsSet() ? 0.5f : FMath::Min(MinimapMetres * 100.f / WorldSize, MinimapLargestShare) * 0.5f;
	if (WantedHalf != HalfTo)
	{
		// Only coming down closes in slowly: everything else begins with the map it needs.
		HalfEase = ShownHalf > WantedHalf ? 0.f : 1.f;
		HalfFrom = ShownHalf;
		HalfTo = WantedHalf;
	}
	else if (HalfEase < 1.f)
	{
		HalfEase = FMath::Min(HalfEase + (GetWorld() ? GetWorld()->GetDeltaSeconds() : MinimapEaseSeconds) / MinimapEaseSeconds, 1.f);
	}
	const float Half = HalfEase < 1.f ? FMath::InterpEaseInOut(HalfFrom, HalfTo, HalfEase, 2.f) : HalfTo;
	const FVector2f Center(FMath::Clamp(Player.X, Half, 1.f - Half), FMath::Clamp(Player.Y, Half, 1.f - Half));
	// A quarter of a screen pixel is the least anyone could see.
	if (Half != ShownHalf || !Center.Equals(ShownCenter, 0.25f * 2.f * Half / Inner))
	{
		ShownHalf = Half;
		ShownCenter = Center;
		FSlateBrush Brush = MapImage->GetBrush();
		Brush.SetUVRegion(FBox2f(Center - FVector2f(Half), Center + FVector2f(Half)));
		MapImage->SetBrush(Brush);
	}
	const float EdgeRoom = Inner * 0.5f - MinimapArrowInset;
	const FVector2D OnPicture((Player.X - Center.X) * Inner / (2.f * Half), (Player.Y - Center.Y) * Inner / (2.f * Half));
	const FVector2D FromMiddle(FMath::Clamp(OnPicture.X, -EdgeRoom, EdgeRoom), FMath::Clamp(OnPicture.Y, -EdgeRoom, EdgeRoom));
	PlayerArrow->SetRenderTranslation(FromMiddle);
	PlayerArrow->SetRenderTransformAngle(View.PlayerYaw);

	const float PixelsPerCm = Inner / (2.f * Half * WorldSize);
	const FVector2D PlayerSpot = FVector2D(Inner * 0.5f) + FromMiddle;
	// East is right, north up. From where the player really is, not from the arrow, which stops at the edge.
	const auto ToWindow = [&](const FVector2D& Offset)
	{
		return FVector2D(Inner * 0.5f) + OnPicture + FVector2D(Offset.Y, -Offset.X) * PixelsPerCm;
	};
	const auto Place = [](UWidget* Widget, const FVector2D& Spot)
	{
		if (UCanvasPanelSlot* PlacedSlot = Cast<UCanvasPanelSlot>(Widget->Slot))
		{
			PlacedSlot->SetPosition(Spot);
		}
	};
	const auto Show = [](UWidget* Widget, bool bShown)
	{
		Widget->SetVisibility(bShown ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	};
	const double PlaneRoom = MinimapPlaneSize * 0.5 + 2.0;
	ShowFlight(View.Flight, FlightLine, PlaneMark, FBox2D(FVector2D(PlaneRoom), FVector2D(Inner - PlaneRoom)),
		[&](const FVector2D& World) { return ToWindow(World - FVector2D(View.PlayerLocation)); });
	Show(PlayerArrow, !View.Flight.IsSet() || !View.Flight->bAboard);
	ShowLanding(View, LandingRing);
	if (View.Landing.IsSet())
	{
		Place(LandingRing, ToWindow(View.Landing.GetValue() - FVector2D(View.PlayerLocation)));
	}
	bool bPin = false;
	bool bPointer = false;
	bool bNorth = true;
	if (View.Marker.IsSet())
	{
		const FVector2D Spot = ToWindow(View.Marker.GetValue() - FVector2D(View.PlayerLocation));
		bPin = FBox2D(FVector2D(0.0, MinimapPinHeight), FVector2D(Inner)).IsInside(Spot);
		bPointer = !bPin;
		if (bPin)
		{
			Place(MarkerPin, Spot);
		}
		else
		{
			// On the border where the straight way from the player to the marker crosses it, pointing along that way: a pin
			// held at the edge would say the marker is there.
			const FVector2D Way = Spot - PlayerSpot;
			const auto Reach = [Inner](double From, double Along)
			{
				const double Room = Along > 0.0 ? Inner - MinimapPointerInset - From : From - MinimapPointerInset;
				return FMath::IsNearlyZero(Along) ? UE_DOUBLE_BIG_NUMBER : FMath::Max(Room, 0.0) / FMath::Abs(Along);
			};
			const FVector2D Border = PlayerSpot + Way * FMath::Min(Reach(PlayerSpot.X, Way.X), Reach(PlayerSpot.Y, Way.Y));
			Place(MarkerPointer, Border);
			MarkerPointer->SetRenderTransformAngle(View.GetMarkerBearing());
			bNorth = Border.Y > MinimapNorthHalfWidth || FMath::Abs(Border.X - Inner * 0.5) > MinimapNorthHalfWidth;
		}
	}
	Show(MarkerPin, bPin);
	Show(MarkerPointer, bPointer);
	Show(NorthText, bNorth);
	if (View.Marker.IsSet() && !View.bUnderCompassTaken)
	{
		Compass->SetMarker(View.GetMarkerBearing(), View.GetMarkerMetres());
	}
	else
	{
		Compass->ClearMarker();
	}
	for (int32 Index = 0; Index < TeammateBadges.Num(); ++Index)
	{
		const bool bShown = View.Teammates.IsValidIndex(Index);
		Show(TeammateBadges[Index], bShown);
		if (bShown)
		{
			const FMapMate& Mate = View.Teammates[Index];
			const FVector2D Spot = ToWindow(FVector2D(Mate.Location - View.PlayerLocation));
			// One beyond the edge waits on it.
			const double Side = MinimapBadgeSize * 0.5 + 2.0;
			Place(TeammateBadges[Index], FVector2D(FMath::Clamp(Spot.X, Side, Inner - Side), FMath::Clamp(Spot.Y, Side, Inner - Side)));
			IronveilUIStyle::SetNumberBadge(TeammatePlates[Index], TeammateNumbers[Index], Mate.Number, IronveilUIStyle::GetTeammateColor(Mate.Number));
		}
	}

	IronveilUIStyle::SetTextIfNew(PlaceText, View.PlaceName.IsEmpty() ? View.MapName : View.PlaceName);
	Compass->SetHeading(View.ViewYaw);
}

// -------------------------------------------------------------------------------------------------------------------

void UFullMapWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	if (!WidgetTree->RootWidget)
	{
		BuildLayout();
	}
}

void UFullMapWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	for (UButton* Button : { CloseButton, RemoveMarkerButton, ZoomInButton, ZoomOutButton })
	{
		IronveilUIStyle::UpdatePressFeedback(Button, InDeltaTime);
	}
	const FVector2D Size = Board->GetCachedGeometry().GetLocalSize();
	if (Size.X > 1.0 && !Size.Equals(BoardSize, 0.5))
	{
		BoardSize = Size;
		KeepOnBoard();
		PlacePanels(Shown.bOnAirfield);
		LayOut();
	}
}

FReply UFullMapWidget::NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	if (InMouseEvent.GetEffectingButton() == EKeys::LeftMouseButton)
	{
		HoldDown(InMouseEvent.GetPointerIndex(), GetBoardSpot(InMouseEvent));
		return FReply::Handled().CaptureMouse(TakeWidget());
	}
	return FReply::Handled();
}

FReply UFullMapWidget::NativeOnMouseMove(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	HoldMove(InMouseEvent.GetPointerIndex(), GetBoardSpot(InMouseEvent));
	return FReply::Handled();
}

FReply UFullMapWidget::NativeOnMouseButtonUp(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	if (InMouseEvent.GetEffectingButton() == EKeys::LeftMouseButton)
	{
		HoldUp(InMouseEvent.GetPointerIndex(), true);
		return FReply::Handled().ReleaseMouseCapture();
	}
	return FReply::Handled();
}

FReply UFullMapWidget::NativeOnMouseWheel(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	ZoomTo(Zoom * FMath::Pow(ZoomWheelStep, InMouseEvent.GetWheelDelta()), GetBoardSpot(InMouseEvent));
	return FReply::Handled();
}

FReply UFullMapWidget::NativeOnTouchStarted(const FGeometry& InGeometry, const FPointerEvent& InGestureEvent)
{
	HoldDown(InGestureEvent.GetPointerIndex(), GetBoardSpot(InGestureEvent));
	// Capture keeps this finger's moves and lift coming here even over a button.
	return FReply::Handled().CaptureMouse(TakeWidget());
}

FReply UFullMapWidget::NativeOnTouchMoved(const FGeometry& InGeometry, const FPointerEvent& InGestureEvent)
{
	HoldMove(InGestureEvent.GetPointerIndex(), GetBoardSpot(InGestureEvent));
	return FReply::Handled();
}

FReply UFullMapWidget::NativeOnTouchEnded(const FGeometry& InGeometry, const FPointerEvent& InGestureEvent)
{
	HoldUp(InGestureEvent.GetPointerIndex(), true);
	return FReply::Handled().ReleaseMouseCapture();
}

void UFullMapWidget::NativeOnMouseCaptureLost(const FCaptureLostEvent& CaptureLostEvent)
{
	Super::NativeOnMouseCaptureLost(CaptureLostEvent);
	HoldUp(CaptureLostEvent.PointerIndex, false);
}

void UFullMapWidget::HoldDown(uint32 Pointer, const FVector2D& Spot)
{
	if (Holds.Num() >= 2 || Holds.ContainsByPredicate([Pointer](const FHold& Hold) { return Hold.Pointer == Pointer; }))
	{
		return;
	}
	Holds.Add({ Pointer, Spot });
	TapStart = Holds.Num() == 1 ? TOptional<FVector2D>(Spot) : TOptional<FVector2D>();
}

void UFullMapWidget::HoldMove(uint32 Pointer, const FVector2D& Spot)
{
	FHold* const Hold = Holds.FindByPredicate([Pointer](const FHold& Other) { return Other.Pointer == Pointer; });
	if (!Hold)
	{
		return;
	}
	if (TapStart.IsSet())
	{
		if (FVector2D::Distance(TapStart.GetValue(), Spot) < TapSlop)
		{
			return;
		}
		// The drag starts here, so the map does not jump by the slop.
		TapStart.Reset();
		Hold->At = Spot;
		return;
	}
	const FVector2D Before = Hold->At;
	Hold->At = Spot;
	if (Holds.Num() == 1)
	{
		Center -= (Spot - Before) / GetMapUnits();
		KeepOnBoard();
		LayOut();
		return;
	}
	const FVector2D Other = (Hold == &Holds[0] ? Holds[1] : Holds[0]).At;
	const double Apart = FVector2D::Distance(Before, Other);
	// The point between the fingers goes where they go, and the map grows as far as they part.
	Center -= (Spot - Before) * 0.5 / GetMapUnits();
	ZoomTo(Apart > 1.0 ? Zoom * FVector2D::Distance(Spot, Other) / Apart : Zoom, (Spot + Other) * 0.5);
}

void UFullMapWidget::HoldUp(uint32 Pointer, bool bTapCounts)
{
	const int32 Index = Holds.IndexOfByPredicate([Pointer](const FHold& Hold) { return Hold.Pointer == Pointer; });
	if (Index == INDEX_NONE)
	{
		return;
	}
	const TOptional<FVector2D> Tapped = bTapCounts ? TapStart : TOptional<FVector2D>();
	Holds.RemoveAt(Index);
	TapStart.Reset();
	if (Tapped.IsSet())
	{
		TapMap(Tapped.GetValue());
	}
}

void UFullMapWidget::TapMap(const FVector2D& Spot)
{
	const FVector2D UV = FromBoard(Spot);
	if (!OnMarkerChanged || BoardSize.X <= 0.0 || UV.X < 0.0 || UV.Y < 0.0 || UV.X > 1.0 || UV.Y > 1.0)
	{
		return;
	}
	// The pin stands over its spot, so its middle is what a finger aims at.
	if (Shown.Marker.IsSet() && FVector2D::Distance(Spot, ToBoard(ToUV(Shown.Marker.GetValue())) - FVector2D(0.0, FullMapPinSize * 0.5)) < PinPressRadius)
	{
		OnMarkerChanged(TOptional<FVector2D>());
		return;
	}
	OnMarkerChanged(FVector2D(WorldMin.X + (1.0 - UV.Y) * WorldSize, WorldMin.Y + UV.X * WorldSize));
}

double UFullMapWidget::GetMapUnits() const
{
	return FMath::Max(BoardSize.Y - 2.0 * FullMapMargin, 1.0) * Zoom;
}

FVector2D UFullMapWidget::ToUV(const FVector2D& World) const
{
	return FVector2D((World.Y - WorldMin.Y) / WorldSize, 1.0 - (World.X - WorldMin.X) / WorldSize);
}

FVector2D UFullMapWidget::ToBoard(const FVector2D& UV) const
{
	return BoardSize * 0.5 + (UV - Center) * GetMapUnits();
}

FVector2D UFullMapWidget::FromBoard(const FVector2D& Spot) const
{
	return Center + (Spot - BoardSize * 0.5) / GetMapUnits();
}

FVector2D UFullMapWidget::GetBoardSpot(const FPointerEvent& Event) const
{
	return Board->GetCachedGeometry().AbsoluteToLocal(Event.GetScreenSpacePosition());
}

void UFullMapWidget::KeepOnBoard()
{
	const double Units = GetMapUnits();
	const auto Keep = [Units](double Middle, double Screen, double Pull)
	{
		// The least of the map there must be on either side of the screen's middle.
		const double Reach = (Screen * 0.5 - Pull) / Units;
		return Reach >= 0.5 ? 0.5 : FMath::Clamp(Middle, Reach, 1.0 - Reach);
	};
	Center = FVector2D(Keep(Center.X, BoardSize.X, FullMapPull.X), Keep(Center.Y, BoardSize.Y, FullMapPull.Y));
}

void UFullMapWidget::ZoomTo(double NewZoom, const FVector2D& Focus)
{
	const FVector2D Under = FromBoard(Focus);
	Zoom = FMath::Clamp(NewZoom, 1.0, static_cast<double>(FullMapLargestZoom));
	Center = Under - (Focus - BoardSize * 0.5) / GetMapUnits();
	KeepOnBoard();
	LayOut();
}

void UFullMapWidget::BuildLayout()
{
	using namespace IronveilUIStyle;

	UCanvasPanel* Root = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("Root"));
	WidgetTree->RootWidget = Root;
	UBorder* Ground = MakeFill(WidgetTree, FLinearColor(BackdropColor.R, BackdropColor.G, BackdropColor.B, 0.94f));
	Ground->SetVisibility(ESlateVisibility::Visible);
	AddFullScreen(Root, Ground);

	// The board: the pictures, the grid, the names and the marks, each put in its place by LayOut and PlacePeople.
	Board = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass());
	Board->SetClipping(EWidgetClipping::ClipToBounds);
	Board->SetVisibility(ESlateVisibility::HitTestInvisible);
	AddFullScreen(Root, Board);
	const auto AddPicture = [this](const FLinearColor& Tint)
	{
		UImage* Picture = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass());
		Picture->SetColorAndOpacity(Tint);
		Picture->SetVisibility(ESlateVisibility::Collapsed);
		Board->AddChildToCanvas(Picture);
		return Picture;
	};
	WideImage = AddPicture(WideMapTint);
	MapImage = AddPicture(FullMapTint);
	const auto AddLine = [this](TArray<TObjectPtr<UWidget>>& Lines, const FLinearColor& Color)
	{
		UBorder* Line = MakeFill(WidgetTree, Color);
		Board->AddChildToCanvas(Line);
		Lines.Add(Line);
	};
	for (int32 Index = 1; Index < GridCells; ++Index)
	{
		AddLine(ColumnLines, GridLineColor);
		AddLine(RowLines, GridLineColor);
	}
	for (int32 Side = 0; Side < 4; ++Side)
	{
		AddLine(FrameLines, MapFrameColor);
	}
	for (int32 Index = 0; Index < GridCells; ++Index)
	{
		ColumnLetters.Add(AddGridMark(WidgetTree, Board, FText::FromString(FString::Chr(TEXT('A') + Index)), FVector2D(0.5f, 0.f)));
		RowNumbers.Add(AddGridMark(WidgetTree, Board, FText::AsNumber(Index + 1), FVector2D(0.f, 0.5f)));
	}
	for (int32 Index = 0; Index < MaxTeammateDots; ++Index)
	{
		const FNumberBadge Badge = MakeNumberBadge(WidgetTree, FullMapBadgeSize);
		UCanvasPanelSlot* BadgeSlot = Board->AddChildToCanvas(Badge.Root);
		BadgeSlot->SetAutoSize(true);
		BadgeSlot->SetAlignment(FVector2D(0.5f));
		BadgeSlot->SetZOrder(FullMapPeopleLayer);
		Badge.Root->SetVisibility(ESlateVisibility::Collapsed);
		TeammateBadges.Add(Badge.Root);
		TeammatePlates.Add(Badge.Plate);
		TeammateNumbers.Add(Badge.Number);
		// White on any roof; the badge beside it carries the colour.
		UTextBlock* Name = MakeHudText(WidgetTree, FText::GetEmpty(), ETextStyle::Caption, TextColor);
		Name->SetVisibility(ESlateVisibility::Collapsed);
		UCanvasPanelSlot* NameSlot = Board->AddChildToCanvas(Name);
		NameSlot->SetAutoSize(true);
		NameSlot->SetAlignment(FVector2D(0.f, 0.5f));
		NameSlot->SetZOrder(FullMapPeopleLayer);
		TeammateNames.Add(Name);
	}
	FlightLine = AddFlightLine(WidgetTree, Board);
	PlaneMark = AddPlaneMark(WidgetTree, Board, FullMapPlaneSize);
	CastChecked<UCanvasPanelSlot>(PlaneMark->Slot)->SetZOrder(FullMapPeopleLayer);
	LandingRing = AddLandingRing(WidgetTree, Board, FullMapLandingSize);
	CastChecked<UCanvasPanelSlot>(LandingRing->Slot)->SetZOrder(FullMapOwnLayer);
	MarkerPin = MakeMapPin(WidgetTree, Board, FullMapPinSize);
	CastChecked<UCanvasPanelSlot>(MarkerPin->Slot)->SetZOrder(FullMapOwnLayer);
	PlayerArrow = MakeHudIcon(WidgetTree, IronveilIcons::Heading, 34.f, AccentColor);
	UCanvasPanelSlot* ArrowSlot = Board->AddChildToCanvas(PlayerArrow);
	ArrowSlot->SetAutoSize(true);
	ArrowSlot->SetAlignment(FVector2D(0.5f));
	ArrowSlot->SetZOrder(FullMapOwnLayer);
	WayMark = MakeHudIcon(WidgetTree, IronveilIcons::WayTo, FullMapWaySize);
	WayMark->SetVisibility(ESlateVisibility::Collapsed);
	UCanvasPanelSlot* WaySlot = Board->AddChildToCanvas(WayMark);
	WaySlot->SetAutoSize(true);
	WaySlot->SetAlignment(FVector2D(0.5f));
	WaySlot->SetZOrder(FullMapPeopleLayer);
	AirfieldMark = BuildAirfieldMark();
	AirfieldMark->SetVisibility(ESlateVisibility::Collapsed);
	UCanvasPanelSlot* AirfieldSlot = Board->AddChildToCanvas(AirfieldMark);
	AirfieldSlot->SetAutoSize(true);
	AirfieldSlot->SetAlignment(FVector2D(1.f));
	AirfieldSlot->SetZOrder(FullMapOwnLayer);
	AirfieldWay = MakeHudIcon(WidgetTree, IronveilIcons::ArrowUp, AirfieldWaySize, AccentColor);
	AirfieldWay->SetRenderScale(MapPointerShape);
	AirfieldWay->SetVisibility(ESlateVisibility::Collapsed);
	UCanvasPanelSlot* AirfieldWaySlot = Board->AddChildToCanvas(AirfieldWay);
	AirfieldWaySlot->SetAutoSize(true);
	AirfieldWaySlot->SetAlignment(FVector2D(0.5f));
	AirfieldWaySlot->SetZOrder(FullMapOwnLayer);

	UCanvasPanel* Safe = AddSafeCanvas(WidgetTree, Root);
	SafeCanvas = Safe;
	const auto AddPanel = [this, Safe](UWidget* Content, const FAnchors& Anchors, const FVector2D& Alignment, const FVector2D& Position)
	{
		UBorder* Panel = MakePanel(WidgetTree);
		// Darker than elsewhere: names and badges of the map pass under it and must not show through its words.
		FLinearColor Fill = PanelColor;
		Fill.A = MapPanelOpacity;
		Panel->SetBrush(MakeRoundedBrush(Fill, CornerRadius, Lighten(Fill, 0.1f), 1.f));
		Panel->SetPadding(MapPanelPadding);
		Panel->SetContent(Content);
		Panel->SetVisibility(ESlateVisibility::HitTestInvisible);
		AddToCanvas(Safe, Panel, Anchors, Alignment, Position);
		return Panel;
	};

	// Over it at the left: the map's name and where the player is at the top, what the marks mean at the bottom.
	const auto MakeEntries = [this]()
	{
		UStackBox* Entries = WidgetTree->ConstructWidget<UStackBox>(UStackBox::StaticClass());
		Entries->SetOrientation(Orient_Vertical);
		return Entries;
	};
	TitleEntries = MakeEntries();
	const auto AddTitleEntry = [this](UTextBlock* Line)
	{
		const float Gap = MapTitleGaps[TitleEntries->GetChildrenCount()];
		UStackBoxSlot* LineSlot = TitleEntries->AddChildToStackBox(Line);
		LineSlot->SetVerticalAlignment(VAlign_Center);
		LineSlot->SetPadding(FMargin(0.f, Gap, 0.f, 0.f));
		return Line;
	};
	TitleText = AddTitleEntry(MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Title));
	WhereText = AddTitleEntry(MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Body, MutedTextColor));
	DropText = AddTitleEntry(MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Label, TextColor));
	AboardText = AddTitleEntry(MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Label, TextColor));
	for (UTextBlock* Line : { DropText.Get(), AboardText.Get() })
	{
		Line->SetFont(GetMapDropFont());
		Line->SetVisibility(ESlateVisibility::Collapsed);
	}
	TitlePanel = AddPanel(TitleEntries, FAnchors(0.f, 0.f), FVector2D(0.f, 0.f), MapPanelInset);

	LegendEntries = MakeEntries();
	const auto AddLegend = [this](UWidget* Mark, const FText& Words) -> UTextBlock*
	{
		UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
		USizeBox* MarkBox = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
		MarkBox->SetWidthOverride(LegendMarkWidth);
		MarkBox->SetContent(Mark);
		Row->AddChildToHorizontalBox(MarkBox)->SetVerticalAlignment(VAlign_Center);
		UTextBlock* Text = MakeText(WidgetTree, Words, ETextStyle::Label, TextColor);
		UHorizontalBoxSlot* TextSlot = Row->AddChildToHorizontalBox(Text);
		TextSlot->SetVerticalAlignment(VAlign_Center);
		TextSlot->SetPadding(FMargin(14.f, 0.f, 0.f, 0.f));
		UStackBoxSlot* RowSlot = LegendEntries->AddChildToStackBox(Row);
		RowSlot->SetVerticalAlignment(VAlign_Center);
		RowSlot->SetPadding(MapLegendGap);
		return Text;
	};
	YouLegend = AddLegend(MakeIcon(WidgetTree, IronveilIcons::Heading, 24.f, AccentColor), LOCTEXT("LegendYou", "You"))->GetParent();
	// An empty plate: each teammate's own carries their number and colour.
	TeamLegend = AddLegend(MakeNumberBadge(WidgetTree, 22.f).Root, LOCTEXT("LegendTeam", "Teammates"))->GetParent();
	TeamLegend->SetVisibility(ESlateVisibility::Collapsed);
	FlightLegend = AddLegend(MakeIcon(WidgetTree, IronveilIcons::Aircraft, 26.f, TextColor), LOCTEXT("LegendFlight", "Jump while the plane is on the bright line"))->GetParent();
	FlightLegend->SetVisibility(ESlateVisibility::Collapsed);
	WayLegend = AddLegend(MakeIcon(WidgetTree, IronveilIcons::WayTo, 24.f, TextColor), LOCTEXT("LegendWay", "Jump along the bright line"))->GetParent();
	WayLegend->SetVisibility(ESlateVisibility::Collapsed);
	LandingLegend = AddLegend(MakeIcon(WidgetTree, IronveilIcons::Landing, 22.f, AccentColor), LOCTEXT("LegendLanding", "Where you will land"))->GetParent();
	LandingLegend->SetVisibility(ESlateVisibility::Collapsed);
	MarkerText = AddLegend(MakeIcon(WidgetTree, IronveilIcons::Pin, 26.f, MarkerColor), FText::GetEmpty());
	// A square of the map's grid: the number beside it is one square's side.
	UBorder* GridSquare = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
	FSlateBrush GridBrush = MakeRoundedBrush(FLinearColor::Transparent, 0.f, TextColor, 1.5f);
	// Nothing inside the line, so the line keeps its own opacity instead of taking the fill's.
	GridBrush.OutlineSettings.bUseBrushTransparency = false;
	GridSquare->SetBrush(GridBrush);
	UOverlay* GridMark = WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass());
	GridMark->AddChildToOverlay(MapSized(WidgetTree, GridSquare, FVector2D(22.f)))->SetHorizontalAlignment(HAlign_Center);
	ScaleText = AddLegend(GridMark, FText::GetEmpty());
	LegendPanel = AddPanel(LegendEntries, FAnchors(0.f, 1.f), FVector2D(0.f, 1.f), FVector2D(MapPanelInset.X, -MapPanelInset.Y));

	// At the right, under the thumb: close, the zoom and the marker.
	CloseButton = MakeButton(WidgetTree, LOCTEXT("Close", "Close"), EButtonStyle::Secondary, IronveilIcons::Close, 120.f);
	CloseButton->OnClicked.AddDynamic(this, &ThisClass::HandleCloseClicked);
	SetButtonGround(CloseButton, MapButtonGround);
	AddToCanvas(Safe, CloseButton, FAnchors(1.f, 0.f), FVector2D(1.f, 0.f), FVector2D(-36.f, 45.f));
	UVerticalBox* ZoomColumn = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	ZoomInButton = MakeButton(WidgetTree, FText::AsCultureInvariant(TEXT("+")), EButtonStyle::Secondary, 0, 24.f);
	ZoomInButton->OnClicked.AddDynamic(this, &ThisClass::HandleZoomInClicked);
	ZoomColumn->AddChildToVerticalBox(ZoomInButton);
	ZoomOutButton = MakeButton(WidgetTree, FText::AsCultureInvariant(TEXT("\u2212")), EButtonStyle::Secondary, 0, 24.f);
	ZoomOutButton->OnClicked.AddDynamic(this, &ThisClass::HandleZoomOutClicked);
	ZoomColumn->AddChildToVerticalBox(ZoomOutButton)->SetPadding(FMargin(0.f, 14.f, 0.f, 0.f));
	for (UButton* ZoomButton : { ZoomInButton.Get(), ZoomOutButton.Get() })
	{
		SetButtonGround(ZoomButton, MapButtonGround);
		SetButtonLabelSize(ZoomButton, MapZoomSignSize);
	}
	AddToCanvas(Safe, ZoomColumn, FAnchors(1.f, 0.5f), FVector2D(1.f, 0.5f), FVector2D(-36.f, 0.f));
	RemoveMarkerButton = MakeButton(WidgetTree, LOCTEXT("RemoveMarker", "Remove marker"), EButtonStyle::Secondary, IronveilIcons::Pin, 120.f);
	RemoveMarkerButton->OnClicked.AddDynamic(this, &ThisClass::HandleRemoveMarkerClicked);
	SetButtonGround(RemoveMarkerButton, MapButtonGround);
	AddToCanvas(Safe, RemoveMarkerButton, FAnchors(1.f, 1.f), FVector2D(1.f), FVector2D(-36.f, -45.f));
	RemoveMarkerButton->SetVisibility(ESlateVisibility::Collapsed);
}

UWidget* UFullMapWidget::BuildAirfieldMark()
{
	using namespace IronveilUIStyle;

	UVerticalBox* Column = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	const auto AddUnder = [Column](UWidget* Part, float Gap)
	{
		UVerticalBoxSlot* PartSlot = Column->AddChildToVerticalBox(Part);
		PartSlot->SetHorizontalAlignment(HAlign_Right);
		PartSlot->SetPadding(FMargin(0.f, Gap, 0.f, 0.f));
	};
	AirfieldName = MakeHudText(WidgetTree, FText::GetEmpty(), ETextStyle::Heading);
	AirfieldName->SetJustification(ETextJustify::Right);
	AddUnder(AirfieldName, 0.f);
	AirfieldDistance = MakeHudText(WidgetTree, FText::GetEmpty(), ETextStyle::Caption);
	AddUnder(AirfieldDistance, -2.f);
	AddUnder(MakeHudText(WidgetTree, LOCTEXT("YouAreHere", "You are here"), ETextStyle::Caption, AccentColor), -2.f);
	// The teammates' plate, larger and in the player's own colour, with the plane in the number's place.
	const FNumberBadge Sign = MakeNumberBadge(WidgetTree, AirfieldBadgeSize);
	Sign.Plate->SetColorAndOpacity(AccentColor);
	Sign.Number->SetFont(UIronveilUIResources::GetFont(EIronveilFont::Icon, AirfieldSignSize));
	Sign.Number->SetText(UIronveilUIResources::GetIconText(IronveilIcons::Aircraft));
	AddUnder(Sign.Root, 6.f);
	return Column;
}

void UFullMapWidget::SetAirfield(const FText& Name, const FVector2D& Location)
{
	AirfieldLocation = Location;
	AirfieldLine = FText::Format(LOCTEXT("WhereAirfield", "You are at {0}"), Name);
	AirfieldName->SetText(Name);
	FNumberFormattingOptions OneDecimal;
	OneDecimal.SetMinimumFractionalDigits(1).SetMaximumFractionalDigits(1);
	const double Metres = FVector2D::Distance(Location, WorldMin + FVector2D(WorldSize * 0.5)) / 100.0;
	AirfieldDistance->SetText(FText::Format(LOCTEXT("AirfieldAway", "{0} km away"), FText::AsNumber(Metres / 1000.0, &OneDecimal)));
}

void UFullMapWidget::SetMap(const AIronveilMapInfo* Info)
{
	if (!Info || !MapImage || bLabelsBuilt)
	{
		return;
	}
	bLabelsBuilt = true;
	WorldMin = Info->WorldMin;
	WorldSize = FMath::Max(Info->WorldSize, 1.f);
	const auto Show = [](UImage* Image, UTexture2D* Picture)
	{
		Image->SetBrush(MapBrush(Picture, FVector2D(FullMapSize), FBox2f(FVector2f(0.f), FVector2f(1.f))));
		Image->SetVisibility(ESlateVisibility::HitTestInvisible);
	};
	Show(MapImage, Info->MapTexture);
	if (Info->WideMapTexture && Info->WideScale > 1.f)
	{
		WideScale = Info->WideScale;
		Show(WideImage, Info->WideMapTexture);
	}
	TitleText->SetText(Info->MapName);
	ScaleText->SetText(FText::Format(LOCTEXT("GridScale", "One square is {0} m"), FMath::RoundToInt(WorldSize / GridCells / 100.f)));
	// Place names: the big places first, then the small ones, each kept inside the frame and clear of every name
	// already placed. Unplaced, names ran into each other and off the edge. A map of one place carries its name as the
	// title: a label would only cover its buildings.
	if (Info->Places.Num() > 1)
	{
		TArray<FBox2D> Taken;
		for (const bool bMajorPass : { true, false })
		{
			for (const FIronveilMapPlace& Place : Info->Places)
			{
				if (Place.bMajor == bMajorPass)
				{
					AddPlaceLabel(Place, Taken);
				}
			}
		}
	}
	LayOut();
}

void UFullMapWidget::AddPlaceLabel(const FIronveilMapPlace& Place, TArray<FBox2D>& Taken)
{
	using namespace IronveilUIStyle;

	// Long names (Ship-Breaking Yard) go on two lines.
	FString Words = Place.Name.ToString();
	if (Words.Len() > 12)
	{
		int32 Space = INDEX_NONE;
		Words.FindLastChar(TEXT(' '), Space);
		if (Space != INDEX_NONE)
		{
			Words[Space] = TEXT('\n');
		}
	}
	const ETextStyle Style = Place.bMajor ? ETextStyle::Heading : ETextStyle::Label;
	const FVector2D Size = MeasureMapLabel(Words, GetFont(Style)) + FVector2D(LabelPadding * 2.f);
	const FVector2D UV = ToUV(Place.Location);
	const FVector2D Anchor = UV * FullMapSize;

	// Its own spot first, then a step above, below and to either side, then two steps up and down.
	const float Step = Size.Y * 0.75f;
	const FVector2D Tries[] = { { 0.f, 0.f }, { 0.f, -Step }, { 0.f, Step }, { Size.X * 0.4f, 0.f }, { -Size.X * 0.4f, 0.f },
		{ 0.f, -Step * 2.f }, { 0.f, Step * 2.f } };
	TOptional<FVector2D> Chosen;
	for (const FVector2D& Try : Tries)
	{
		const FVector2D Middle = ClampInsideMap(Anchor + Try, Size);
		const FBox2D Box(Middle - Size * 0.5f, Middle + Size * 0.5f);
		if (!Taken.ContainsByPredicate([&Box](const FBox2D& Other) { return Other.Intersect(Box); }))
		{
			Chosen = Middle;
			Taken.Add(Box);
			break;
		}
	}
	if (!Chosen.IsSet())
	{
		if (!Place.bMajor)
		{
			// A small place with no room is left off rather than drawn over a bigger one.
			return;
		}
		Chosen = ClampInsideMap(Anchor, Size);
		Taken.Add(FBox2D(Chosen.GetValue() - Size * 0.5f, Chosen.GetValue() + Size * 0.5f));
	}

	UTextBlock* Name = MakeHudText(WidgetTree, FText::FromString(Words), Style, TextColor);
	Name->SetJustification(ETextJustify::Center);
	UCanvasPanelSlot* NameSlot = Board->AddChildToCanvas(Name);
	NameSlot->SetAutoSize(true);
	NameSlot->SetAlignment(FVector2D(0.5f));
	NameSlot->SetZOrder(FullMapNameLayer);
	Names.Add({ NameSlot, UV, Chosen.GetValue() - Anchor });
}

void UFullMapWidget::LayOut()
{
	if (BoardSize.X <= 0.0)
	{
		return;
	}
	const double Units = GetMapUnits();
	const FVector2D Low = ToBoard(FVector2D::ZeroVector);
	const FVector2D High = Low + FVector2D(Units);
	const auto Put = [](UWidget* Widget, const FVector2D& Position, const FVector2D& Size)
	{
		if (UCanvasPanelSlot* PlacedSlot = Widget ? Cast<UCanvasPanelSlot>(Widget->Slot) : nullptr)
		{
			PlacedSlot->SetPosition(Position);
			PlacedSlot->SetSize(Size);
		}
	};
	const auto Move = [](UWidget* Widget, const FVector2D& Position)
	{
		if (UCanvasPanelSlot* PlacedSlot = Widget ? Cast<UCanvasPanelSlot>(Widget->Slot) : nullptr)
		{
			PlacedSlot->SetPosition(Position);
		}
	};
	// Zoomed in, the grid's letters and numbers wait at the screen's edge for their column and row, clear of the title's line.
	const double LettersFrom = Panels == EPanels::Lines ? FullMapMargin : 0.0;
	Put(MapImage, Low, FVector2D(Units));
	Put(WideImage, ToBoard(FVector2D(0.5 - WideScale * 0.5)), FVector2D(Units * WideScale));
	const double Cell = Units / GridCells;
	for (int32 Index = 0; Index < ColumnLines.Num(); ++Index)
	{
		Put(ColumnLines[Index], FVector2D(FMath::RoundToDouble(Low.X + (Index + 1) * Cell), Low.Y), FVector2D(1.0, Units));
		Put(RowLines[Index], FVector2D(Low.X, FMath::RoundToDouble(Low.Y + (Index + 1) * Cell)), FVector2D(Units, 1.0));
	}
	constexpr double Line = 2.0;
	Put(FrameLines[0], Low - FVector2D(Line), FVector2D(Line, Units + 2.0 * Line));
	Put(FrameLines[1], FVector2D(Low.X, Low.Y - Line), FVector2D(Units, Line));
	Put(FrameLines[2], FVector2D(High.X, Low.Y - Line), FVector2D(Line, Units + 2.0 * Line));
	Put(FrameLines[3], FVector2D(Low.X, High.Y), FVector2D(Units, Line));
	for (int32 Index = 0; Index < GridCells; ++Index)
	{
		Move(ColumnLetters[Index], FVector2D(Low.X + (Index + 0.5) * Cell, FMath::Max(Low.Y, LettersFrom) + GridPlateInset));
		Move(RowNumbers[Index], FVector2D(FMath::Max(Low.X, 0.0) + GridPlateInset, Low.Y + (Index + 0.5) * Cell));
	}
	for (const FPinned& Name : Names)
	{
		if (UCanvasPanelSlot* NameSlot = Name.Slot.Get())
		{
			NameSlot->SetPosition(ToBoard(Name.UV) + Name.Aside);
		}
	}
	ZoomInButton->SetIsEnabled(Zoom < FullMapLargestZoom - 0.01);
	ZoomOutButton->SetIsEnabled(Zoom > 1.01);
	PlacePeople();
}

void UFullMapWidget::PlacePeople()
{
	const auto Move = [this](UWidget* Widget, const FVector2D& World)
	{
		if (UCanvasPanelSlot* PlacedSlot = Cast<UCanvasPanelSlot>(Widget->Slot))
		{
			PlacedSlot->SetPosition(ToBoard(ToUV(World)));
		}
	};
	Move(PlayerArrow, FVector2D(Shown.PlayerLocation));
	const int32 Mates = FMath::Min(TeammateBadges.Num(), Shown.Teammates.Num());
	TArray<FBox2D> Taken;
	const auto SpotOf = [this](int32 Index) { return ToBoard(ToUV(FVector2D(Shown.Teammates[Index].Location))); };
	for (int32 Index = 0; Index < Mates; ++Index)
	{
		Move(TeammateBadges[Index], FVector2D(Shown.Teammates[Index].Location));
		const FVector2D Half(FullMapBadgeSize * 0.5);
		Taken.Add(FBox2D(SpotOf(Index) - Half, SpotOf(Index) + Half));
	}
	for (const FPinned& Place : Names)
	{
		if (const UCanvasPanelSlot* PlaceSlot = Place.Slot.Get(); PlaceSlot && PlaceSlot->Content)
		{
			const FVector2D Middle = ToBoard(Place.UV) + Place.Aside;
			const FVector2D Half = PlaceSlot->Content->GetDesiredSize() * 0.5;
			Taken.Add(FBox2D(Middle - Half, Middle + Half));
		}
	}
	// A name stands right of its badge, else left of it; where a teammate or a place's name fills both, it is left off,
	// and the numbered badge says who it is.
	constexpr double NameAside = FullMapBadgeSize * 0.5 + 7.0;
	for (int32 Index = 0; Index < Mates; ++Index)
	{
		UTextBlock* Name = TeammateNames[Index];
		UCanvasPanelSlot* NameSlot = Cast<UCanvasPanelSlot>(Name->Slot);
		const FVector2D Size = Name->GetDesiredSize();
		bool bFits = false;
		for (const double Side : { 1.0, -1.0 })
		{
			const FVector2D Inner = SpotOf(Index) + FVector2D(NameAside * Side, 0.0);
			const FVector2D Outer = Inner + FVector2D(Size.X * Side, 0.0);
			const FBox2D Box(FVector2D(FMath::Min(Inner.X, Outer.X), Inner.Y - Size.Y * 0.5), FVector2D(FMath::Max(Inner.X, Outer.X), Inner.Y + Size.Y * 0.5));
			if (NameSlot && !Taken.ContainsByPredicate([&Box](const FBox2D& Other) { return Other.Intersect(Box); }))
			{
				Taken.Add(Box);
				NameSlot->SetAlignment(FVector2D(Side > 0.0 ? 0.0 : 1.0, 0.5));
				NameSlot->SetPosition(Inner);
				bFits = true;
				break;
			}
		}
		Name->SetRenderOpacity(bFits ? 1.f : 0.f);
	}
	if (Shown.Marker.IsSet())
	{
		Move(MarkerPin, Shown.Marker.GetValue());
	}
	if (Shown.Landing.IsSet())
	{
		Move(LandingRing, Shown.Landing.GetValue());
	}
	const FVector2D PlaneRoom(FullMapPlaneSize * 0.5);
	const FBox2D OnBoard(PlaneRoom, BoardSize - PlaneRoom);
	ShowFlight(Shown.Flight, FlightLine, PlaneMark, OnBoard, [this](const FVector2D& World) { return ToBoard(ToUV(World)); });
	if (Shown.Flight.IsSet() && Shown.Flight->bAhead)
	{
		PlaceWayMark(OnBoard);
	}
	if (Shown.bOnAirfield)
	{
		PlaceAirfield();
	}
}

void UFullMapWidget::PlaceWayMark(const FBox2D& OnBoard)
{
	const FVector2D Opens = ToBoard(ToUV(Shown.Flight->DoorOpens));
	const FVector2D Way = ToBoard(ToUV(Shown.Flight->DoorCloses)) - Opens;
	FVector2D Spot = KeepOnLine(Opens, Way, OnBoard);
	// A line that begins under one of the panels or buttons would lose its direction. Those at the right stand close together,
	// and the way out of one may lead under the next.
	const FGeometry& Ground = Board->GetCachedGeometry();
	const FVector2D Clear(FullMapWaySize);
	const UWidget* const Covers[] = { RemoveMarkerButton, ZoomInButton->GetParent(), CloseButton, LegendPanel, TitlePanel };
	for (const UWidget* Cover : Covers)
	{
		if (Cover->IsVisible())
		{
			const FGeometry& Covered = Cover->GetCachedGeometry();
			const FVector2D Low = Ground.AbsoluteToLocal(Covered.GetAbsolutePosition());
			const FVector2D High = Ground.AbsoluteToLocal(Covered.GetAbsolutePositionAtCoordinates(FVector2D(1.0)));
			Spot = OutFromUnder(Spot, Way, FBox2D(Low - Clear, High + Clear));
		}
	}
	CastChecked<UCanvasPanelSlot>(WayMark->Slot)->SetPosition(Spot);
	WayMark->SetRenderTransformAngle(Shown.Flight->Heading);
}

void UFullMapWidget::PlaceAirfield()
{
	const FVector2D Middle = ToBoard(FVector2D(0.5));
	const FVector2D Way = (ToBoard(ToUV(AirfieldLocation)) - Middle).GetSafeNormal();
	const double Whole = GetMapUnits() / Zoom;
	const auto BeyondEdge = [&Way](double Side) { return Way * (Side * 0.5 / FMath::Max(Way.GetAbsMax(), UE_DOUBLE_SMALL_NUMBER) + AirfieldBeyond); };
	const FVector2D Half(AirfieldBadgeSize * 0.5);
	// The sign is the lower right corner of what stands there. A name too long for the room at its left goes on two
	// lines, and what is still too wide moves in: as much at every zoom, so that it does not slide along the map's edge.
	const FVector2D SafeLow = Board->GetCachedGeometry().AbsoluteToLocal(SafeCanvas->GetCachedGeometry().GetAbsolutePosition());
	const double Room = FMath::Max(BoardSize.X * 0.5 + BeyondEdge(Whole).X + Half.X - SafeLow.X - MapPanelInset.X, 1.0);
	AirfieldName->SetWrapTextAt(static_cast<float>(Room));
	const FVector2D In(FMath::Max(AirfieldMark->GetDesiredSize().X - Room, 0.0), 0.0);
	// Zoomed in, it goes off the screen with the map's edge: kept on it, it would say "You are here" in the middle of a field.
	const FVector2D Sign = Middle + BeyondEdge(GetMapUnits()) + In;
	CastChecked<UCanvasPanelSlot>(AirfieldMark->Slot)->SetPosition(Sign + Half);
	CastChecked<UCanvasPanelSlot>(AirfieldWay->Slot)->SetPosition(Sign + Way * (AirfieldBadgeSize * 0.5 + AirfieldWayGap));
	AirfieldWay->SetRenderTransformAngle(FMath::RadiansToDegrees(FMath::Atan2(Way.X, -Way.Y)));
}

void UFullMapWidget::PlacePanels(bool bOnAirfield)
{
	using namespace IronveilUIStyle;

	const bool bNarrow = BoardSize.X > 0.0 && (BoardSize.X - BoardSize.Y) * 0.5 + FullMapMargin < MapPanelRoom;
	const EPanels Wanted = !bOnAirfield ? EPanels::Corners : bNarrow ? EPanels::Lines : EPanels::AirfieldCorners;
	if (Panels == Wanted)
	{
		return;
	}
	Panels = Wanted;
	const bool bLines = Panels == EPanels::Lines;
	const auto Stand = [bLines](UBorder* Panel, const FAnchors& Anchors, const FVector2D& Alignment, const FVector2D& Position)
	{
		UCanvasPanelSlot* PanelSlot = CastChecked<UCanvasPanelSlot>(Panel->Slot);
		PanelSlot->SetAnchors(Anchors);
		PanelSlot->SetAlignment(Alignment);
		PanelSlot->SetPosition(Position);
		Panel->SetPadding(bLines ? MapLinePadding : MapPanelPadding);
	};
	switch (Panels)
	{
	case EPanels::Corners:
		Stand(TitlePanel, FAnchors(0.f, 0.f), FVector2D(0.0, 0.0), MapPanelInset);
		Stand(LegendPanel, FAnchors(0.f, 1.f), FVector2D(0.0, 1.0), FVector2D(MapPanelInset.X, -MapPanelInset.Y));
		break;
	case EPanels::AirfieldCorners:
		// The legend keeps the place of the marker's button free under it, so that it does not jump when a marker is set.
		Stand(TitlePanel, FAnchors(0.f, 0.f), FVector2D(0.0, 0.0), MapPanelInset);
		Stand(LegendPanel, FAnchors(1.f, 1.f), FVector2D(1.0, 1.0), FVector2D(-MapPanelInset.X, -MapPanelInset.Y - ButtonMinHeight - MapPanelGap));
		break;
	case EPanels::Lines:
	{
		// From the map's left edge on: in the middle they would shift with every second of the clock among their words.
		const double FromMiddle = FullMapMargin - BoardSize.Y * 0.5;
		Stand(TitlePanel, FAnchors(0.5f, 0.f), FVector2D(0.0, 0.0), FVector2D(FromMiddle, MapLineInset));
		Stand(LegendPanel, FAnchors(0.5f, 1.f), FVector2D(0.0, 1.0), FVector2D(FromMiddle, -MapLineInset));
		break;
	}
	}
	for (UStackBox* Entries : { TitleEntries.Get(), LegendEntries.Get() })
	{
		Entries->SetOrientation(bLines ? Orient_Horizontal : Orient_Vertical);
		for (int32 Index = 0; Index < Entries->GetChildrenCount(); ++Index)
		{
			const FMargin Stacked = Entries == TitleEntries ? FMargin(0.f, MapTitleGaps[Index], 0.f, 0.f) : MapLegendGap;
			CastChecked<UStackBoxSlot>(Entries->GetChildAt(Index)->Slot)->SetPadding(bLines ? MapLineGap : Stacked);
		}
	}
	TitleText->SetFont(GetFont(bLines ? ETextStyle::Heading : ETextStyle::Title));
	DropText->SetFont(bLines ? GetFont(ETextStyle::Heading) : GetMapDropFont());
	SetButtonLabel(RemoveMarkerButton, bLines ? LOCTEXT("RemoveMarkerShort", "Remove") : LOCTEXT("RemoveMarker", "Remove marker"));
	// The grid's letters make room for the line over the map.
	LayOut();
}

void UFullMapWidget::Refresh(const FMapView& View)
{
	if (!PlayerArrow)
	{
		return;
	}
	Shown = View;
	// In the plane its mark stands for the player, and on the airfield that one's.
	const bool bArrow = View.bHasPlayer && !View.bOnAirfield && !(View.Flight.IsSet() && View.Flight->bAboard);
	PlayerArrow->SetVisibility(bArrow ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	YouLegend->SetVisibility(bArrow ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	FlightLegend->SetVisibility(View.Flight.IsSet() && View.Flight->bPlaneThere ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	const bool bAhead = View.Flight.IsSet() && View.Flight->bAhead;
	WayMark->SetVisibility(bAhead ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	WayLegend->SetVisibility(bAhead ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	const ESlateVisibility AirfieldSeen = View.bOnAirfield ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed;
	AirfieldMark->SetVisibility(AirfieldSeen);
	AirfieldWay->SetVisibility(AirfieldSeen);
	ShowLanding(View, LandingRing);
	LandingLegend->SetVisibility(View.Landing.IsSet() ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	PlayerArrow->SetRenderTransformAngle(View.PlayerYaw);
	for (int32 Index = 0; Index < TeammateBadges.Num(); ++Index)
	{
		const bool bShown = View.Teammates.IsValidIndex(Index);
		const ESlateVisibility Seen = bShown ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed;
		TeammateBadges[Index]->SetVisibility(Seen);
		TeammateNames[Index]->SetVisibility(Seen);
		if (bShown)
		{
			const FMapMate& Mate = View.Teammates[Index];
			const FLinearColor Color = IronveilUIStyle::GetTeammateColor(Mate.Number);
			IronveilUIStyle::SetNumberBadge(TeammatePlates[Index], TeammateNumbers[Index], Mate.Number, Color);
			IronveilUIStyle::SetTextIfNew(TeammateNames[Index], Mate.Name);
		}
	}
	TeamLegend->SetVisibility(View.Teammates.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::SelfHitTestInvisible);

	const bool bMarked = View.Marker.IsSet();
	MarkerPin->SetVisibility(bMarked ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	RemoveMarkerButton->SetVisibility(bMarked ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	PlacePanels(View.bOnAirfield);
	// From the airfield it is a jump away, not a walk: only where it stands counts.
	IronveilUIStyle::SetTextIfNew(MarkerText, !bMarked ? LOCTEXT("MarkerHint", "Tap to set your marker")
		: View.bOnAirfield ? FText::Format(LOCTEXT("MarkerGrid", "Marker {0}"), GridName(ToUV(View.Marker.GetValue())))
		: FText::Format(LOCTEXT("MarkerWhere", "Marker {0}, {1} m {2}"), GridName(ToUV(View.Marker.GetValue())), View.GetMarkerMetres(), CompassWords(View.GetMarkerBearing())));

	const FText Grid = GridName(ToUV(FVector2D(View.PlayerLocation)));
	IronveilUIStyle::SetTextIfNew(WhereText, View.bOnAirfield ? AirfieldLine
		: View.PlaceName.IsEmpty() ? FText::Format(LOCTEXT("WhereGrid", "Grid {0}"), Grid)
		: FText::Format(LOCTEXT("WherePlace", "{0}, grid {1}"), View.PlaceName, Grid));
	PlacePeople();
}

void UFullMapWidget::ShowDrop(const FIronveilHUDViewData& Data, bool bTouch)
{
	const bool bInTheAir = Data.bAlive && IsOverTheLand(Data.DropStage);
	const auto ShowLine = [](UTextBlock* Line, bool bShown, const FText& Words)
	{
		Line->SetVisibility(bShown ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
		if (bShown)
		{
			IronveilUIStyle::SetTextIfNew(Line, Words);
		}
	};
	ShowLine(DropText, (bInTheAir || Data.Departure == EIronveilDeparturePhase::Waiting) && !Data.DropNote.IsEmpty(), Data.DropNote);
	IronveilUIStyle::SetColorIfNew(DropText, Data.bDropNoteUrgent ? IronveilUIStyle::CriticalColor : IronveilUIStyle::TextColor);
	ShowLine(AboardText, bInTheAir && Data.DropAboard > 0, FText::Format(LOCTEXT("MapAboard", "{0} aboard"), Data.DropAboard));
	const auto ShowButton = [this, &Data](TObjectPtr<UTouchDropButtonWidget>& Button, UTouchDropButtonWidget::EPart Part, bool bShown, const FIronveilTouchState& State)
	{
		if (bShown && !Button)
		{
			UTouchDropButtonWidget* Made = UTouchDropButtonWidget::Add(WidgetTree, SafeCanvas, Part);
			Made->OnPressChanged = [this, Made](bool bPressed)
			{
				if (bPressed && OnDropPressed)
				{
					OnDropPressed();
					// It has gone with the map, and hears nothing of the finger's lift.
					Made->SetShown(false);
				}
			};
			Button = Made;
		}
		if (bShown)
		{
			Button->ShowDrop(Data, State);
		}
		else if (Button)
		{
			Button->SetShown(false);
		}
	};
	// Down is held, which the map cannot be left open for; a press that jumps or opens closes it.
	ShowButton(DropButton, UTouchDropButtonWidget::EPart::Down, bTouch && bInTheAir && (Data.bDropCalls || Data.DropWait > 0), IronveilTouchRules::EvaluateDrop(Data));
	const FIronveilTouchState Open = IronveilTouchRules::EvaluateOpenCanopy(Data);
	ShowButton(OpenButton, UTouchDropButtonWidget::EPart::Open, bTouch && Open.TakesTouch(), Open);
}

void UFullMapWidget::HandleZoomInClicked()
{
	ZoomTo(Zoom * ZoomButtonStep, BoardSize * 0.5);
}

void UFullMapWidget::HandleZoomOutClicked()
{
	ZoomTo(Zoom / ZoomButtonStep, BoardSize * 0.5);
}

void UFullMapWidget::HandleRemoveMarkerClicked()
{
	if (OnMarkerChanged)
	{
		OnMarkerChanged(TOptional<FVector2D>());
	}
}

void UFullMapWidget::HandleCloseClicked()
{
	if (OnClosed)
	{
		OnClosed();
	}
}

#undef LOCTEXT_NAMESPACE

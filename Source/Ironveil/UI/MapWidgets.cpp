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
	const FLinearColor FullMapTint(0.46f, 0.43f, 0.44f);
	/** The player's arrow stays this far inside the minimap's edge. */
	constexpr float MinimapArrowInset = 12.f;
	const FLinearColor MapFrameColor = IronveilUIStyle::TextColor.CopyWithNewOpacity(0.4f);
	constexpr float FullMapSize = 940.f;
	constexpr int32 GridCells = 8;
	constexpr float LegendMarkWidth = 40.f;
	const FLinearColor GridLineColor = IronveilUIStyle::TextColor.CopyWithNewOpacity(0.14f);
	constexpr int32 MaxTeammateDots = 8;
	/** The player's own marker: amber, apart from the arrow's green and the team's blue. */
	const FLinearColor MarkerColor = IronveilUIStyle::CriticalColor;
	constexpr float MinimapPinSize = 26.f;
	/** The N at the top of the minimap: a marker held at that edge stands under it. */
	constexpr float MinimapNorthHeight = 42.f;
	constexpr float FullMapPinSize = 40.f;
	/** The pin's tip is its foot; the glyph's square has this share of room under it. */
	constexpr float PinFoot = 0.94f;
	/** A press this near the pin takes it away rather than moving it. */
	constexpr float PinPressRadius = 34.f;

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
	constexpr float LabelFrameMargin = 30.f;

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

	UWidget* MakeMapDot(UWidgetTree* Tree, float Size, const FLinearColor& Color)
	{
		UImage* Dot = IronveilUIStyle::MakeImage(Tree, EIronveilUITexture::SoftDisc, FVector2D(Size), Color);
		Dot->SetVisibility(ESlateVisibility::Collapsed);
		return Dot;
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
			const float LabelStrength = EndFade * FMath::SmoothStep(8.f, 13.f, FMath::Abs(Delta));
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
		return LayerId + 2;
	}

private:
	static constexpr float Width = 720.f;
	static constexpr float Height = 44.f;
	static constexpr float DegreesShown = 120.f;
	static constexpr int32 TickStep = 5;
	static constexpr int32 LabelStep = 15;
	static constexpr float TickTop = 2.f;
	static constexpr float LabelTop = 16.f;
	static constexpr float NotchHeight = 8.f;
	static constexpr float BearingTop = 9.f;
	static constexpr float MarkFontSize = 18.f;
	static constexpr float BearingFontSize = 23.f;
	static constexpr float PinFontSize = 20.f;
	static constexpr float MarkerTop = 42.f;

	struct FMark
	{
		FString Words;
		FVector2D Size = FVector2D::ZeroVector;
	};

	static FSlateFontInfo WithEdge(FSlateFontInfo Font, float Size)
	{
		Font.Size = Size;
		Font.OutlineSettings.OutlineSize = 1;
		Font.OutlineSettings.OutlineColor = IronveilUIStyle::ShadowColor;
		return Font;
	}

	void PaintBox(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geometry, float X, float Y, float SizeX, float SizeY, const FLinearColor& Color) const
	{
		FSlateDrawElement::MakeBox(Out, Layer, Geometry.ToPaintGeometry(FVector2f(SizeX, SizeY), FSlateLayoutTransform(FVector2f(X, Y))), &Fill, ESlateDrawEffect::None, Color);
	}

	static void PaintWords(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geometry, const FString& Words, FSlateFontInfo Font, const FVector2D& Size, float CenterX, float Top, const FLinearColor& Color)
	{
		// The edge fades with the letters.
		Font.OutlineSettings.OutlineColor.A *= Color.A;
		FSlateDrawElement::MakeText(Out, Layer, Geometry.ToPaintGeometry(FVector2f(Size), FSlateLayoutTransform(FVector2f(CenterX - Size.X * 0.5f, Top))),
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
	for (int32 Index = 0; Index < MaxTeammateDots; ++Index)
	{
		UWidget* Dot = MakeMapDot(WidgetTree, 14.f, IronveilUIStyle::InfoColor);
		UCanvasPanelSlot* DotSlot = Markers->AddChildToCanvas(Dot);
		DotSlot->SetAutoSize(true);
		DotSlot->SetAlignment(FVector2D(0.5f));
		TeammateDots.Add(Dot);
	}
	MarkerPin = MakeMapPin(WidgetTree, Markers, MinimapPinSize);
	PlayerArrow = MakeHudIcon(WidgetTree, IronveilIcons::Heading, 24.f, AccentColor);
	UOverlaySlot* ArrowSlot = Window->AddChildToOverlay(PlayerArrow);
	ArrowSlot->SetHorizontalAlignment(HAlign_Center);
	ArrowSlot->SetVerticalAlignment(VAlign_Center);
	UTextBlock* North = MakeHudText(WidgetTree, LOCTEXT("MinimapNorth", "N"), ETextStyle::Caption, TextColor);
	UOverlaySlot* NorthSlot = Window->AddChildToOverlay(North);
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
	AddToCanvas(Safe, Compass, FAnchors(0.5f, 0.f), FVector2D(0.5f, 0.f), FVector2D(0.f, 14.f));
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
	if (!MapImage || !View.bHasPlayer)
	{
		return;
	}
	const float Inner = MinimapSize - 2.f;
	// The window over the picture, centred on the player; at the map's edge it stops and the arrow walks on inside it, so
	// the window never shows what is not on the map.
	const FVector2f Player((View.PlayerLocation.Y - WorldMin.Y) / WorldSize, 1.f - (View.PlayerLocation.X - WorldMin.X) / WorldSize);
	const float Half = FMath::Min(MinimapMetres * 100.f / WorldSize, MinimapLargestShare) * 0.5f;
	const FVector2f Center(FMath::Clamp(Player.X, Half, 1.f - Half), FMath::Clamp(Player.Y, Half, 1.f - Half));
	// A quarter of a screen pixel is the least anyone could see.
	if (!Center.Equals(ShownCenter, 0.25f * 2.f * Half / Inner))
	{
		ShownCenter = Center;
		FSlateBrush Brush = MapImage->GetBrush();
		Brush.SetUVRegion(FBox2f(Center - FVector2f(Half), Center + FVector2f(Half)));
		MapImage->SetBrush(Brush);
	}
	const float EdgeRoom = Inner * 0.5f - MinimapArrowInset;
	const FVector2D FromMiddle(FMath::Clamp((Player.X - Center.X) * Inner / (2.f * Half), -EdgeRoom, EdgeRoom),
		FMath::Clamp((Player.Y - Center.Y) * Inner / (2.f * Half), -EdgeRoom, EdgeRoom));
	PlayerArrow->SetRenderTranslation(FromMiddle);
	PlayerArrow->SetRenderTransformAngle(View.PlayerYaw);

	const float PixelsPerCm = Inner / (2.f * Half * WorldSize);
	const FVector2D PlayerSpot = FVector2D(Inner * 0.5f) + FromMiddle;
	// East is right, north up; what lies beyond the edge sits on it.
	const auto ToWindow = [&](const FVector2D& Offset, double Side, double Top)
	{
		return FVector2D(FMath::Clamp(PlayerSpot.X + Offset.Y * PixelsPerCm, Side, Inner - Side),
			FMath::Clamp(PlayerSpot.Y - Offset.X * PixelsPerCm, Top, Inner - 8.0));
	};
	MarkerPin->SetVisibility(View.Marker.IsSet() ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	if (View.Marker.IsSet())
	{
		if (UCanvasPanelSlot* PinSlot = Cast<UCanvasPanelSlot>(MarkerPin->Slot))
		{
			PinSlot->SetPosition(ToWindow(View.Marker.GetValue() - FVector2D(View.PlayerLocation), MinimapPinSize * 0.5, MinimapNorthHeight + MinimapPinSize));
		}
		Compass->SetMarker(View.GetMarkerBearing(), View.GetMarkerMetres());
	}
	else
	{
		Compass->ClearMarker();
	}
	for (int32 Index = 0; Index < TeammateDots.Num(); ++Index)
	{
		UWidget* Dot = TeammateDots[Index];
		if (!View.Teammates.IsValidIndex(Index))
		{
			Dot->SetVisibility(ESlateVisibility::Collapsed);
			continue;
		}
		if (UCanvasPanelSlot* DotSlot = Cast<UCanvasPanelSlot>(Dot->Slot))
		{
			DotSlot->SetPosition(ToWindow(FVector2D(View.Teammates[Index] - View.PlayerLocation), 8.0, 8.0));
		}
		Dot->SetVisibility(ESlateVisibility::HitTestInvisible);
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
	IronveilUIStyle::UpdatePressFeedback(CloseButton, InDeltaTime);
	IronveilUIStyle::UpdatePressFeedback(RemoveMarkerButton, InDeltaTime);
}

FReply UFullMapWidget::NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	PressMap(InMouseEvent.GetScreenSpacePosition());
	return FReply::Handled();
}

FReply UFullMapWidget::NativeOnTouchStarted(const FGeometry& InGeometry, const FPointerEvent& InGestureEvent)
{
	PressMap(InGestureEvent.GetScreenSpacePosition());
	return FReply::Handled();
}

void UFullMapWidget::PressMap(const FVector2D& ScreenPosition)
{
	const FGeometry& Geometry = Labels->GetCachedGeometry();
	const FVector2D Size = Geometry.GetLocalSize();
	const FVector2D Spot = Geometry.AbsoluteToLocal(ScreenPosition);
	if (!OnMarkerChanged || Size.X <= 0.0 || Spot.X < 0.0 || Spot.Y < 0.0 || Spot.X > Size.X || Spot.Y > Size.Y)
	{
		return;
	}
	// The pin stands over its spot, so its middle is what a finger aims at.
	if (ShownMarker.IsSet() && FVector2D::Distance(Spot, ToMap(FVector(ShownMarker.GetValue(), 0.0)) - FVector2D(0.0, FullMapPinSize * 0.5)) < PinPressRadius)
	{
		OnMarkerChanged(TOptional<FVector2D>());
		return;
	}
	const FVector2D UV = Spot / Size;
	OnMarkerChanged(FVector2D(WorldMin.X + (1.0 - UV.Y) * WorldSize, WorldMin.Y + UV.X * WorldSize));
}

void UFullMapWidget::BuildLayout()
{
	using namespace IronveilUIStyle;

	UCanvasPanel* Root = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("Root"));
	WidgetTree->RootWidget = Root;
	UBorder* Ground = MakeFill(WidgetTree, FLinearColor(BackdropColor.R, BackdropColor.G, BackdropColor.B, 0.94f));
	Ground->SetVisibility(ESlateVisibility::Visible);
	AddFullScreen(Root, Ground);
	UCanvasPanel* Safe = AddSafeCanvas(WidgetTree, Root);

	// The map square, framed, with the grid, names and markers over the picture.
	UOverlay* Square = WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass());
	Square->SetClipping(EWidgetClipping::ClipToBounds);
	MapImage = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass());
	MapImage->SetColorAndOpacity(FullMapTint);
	UOverlaySlot* ImageSlot = Square->AddChildToOverlay(MapImage);
	ImageSlot->SetHorizontalAlignment(HAlign_Fill);
	ImageSlot->SetVerticalAlignment(VAlign_Fill);
	Labels = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass());
	UOverlaySlot* LabelsSlot = Square->AddChildToOverlay(Labels);
	LabelsSlot->SetHorizontalAlignment(HAlign_Fill);
	LabelsSlot->SetVerticalAlignment(VAlign_Fill);
	Markers = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass());
	UOverlaySlot* MarkersSlot = Square->AddChildToOverlay(Markers);
	MarkersSlot->SetHorizontalAlignment(HAlign_Fill);
	MarkersSlot->SetVerticalAlignment(VAlign_Fill);
	for (int32 Index = 0; Index < MaxTeammateDots; ++Index)
	{
		UWidget* Dot = MakeMapDot(WidgetTree, 18.f, IronveilUIStyle::InfoColor);
		UCanvasPanelSlot* DotSlot = Markers->AddChildToCanvas(Dot);
		DotSlot->SetAutoSize(true);
		DotSlot->SetAlignment(FVector2D(0.5f));
		TeammateDots.Add(Dot);
	}
	MarkerPin = MakeMapPin(WidgetTree, Markers, FullMapPinSize);
	PlayerArrow = MakeHudIcon(WidgetTree, IronveilIcons::Heading, 32.f, AccentColor);
	UCanvasPanelSlot* ArrowSlot = Markers->AddChildToCanvas(PlayerArrow);
	ArrowSlot->SetAutoSize(true);
	ArrowSlot->SetAlignment(FVector2D(0.5f));

	AddToCanvas(Safe, WithMapFrame(WidgetTree, MapSized(WidgetTree, Square, FVector2D(FullMapSize))), FAnchors(0.5f), FVector2D(0.5f), FVector2D(0.f, 0.f));

	// Beside it: the map's name and where the player is at the top, what the marks mean at the bottom.
	UVerticalBox* Side = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	TitleText = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Title);
	Side->AddChildToVerticalBox(TitleText);
	WhereText = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Body, MutedTextColor);
	Side->AddChildToVerticalBox(WhereText)->SetPadding(FMargin(0.f, 6.f, 0.f, 0.f));
	AddToCanvas(Safe, Side, FAnchors(0.f, 0.f), FVector2D(0.f, 0.f), FVector2D(48.f, 62.f));

	UVerticalBox* Legend = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	const auto AddLegend = [this, Legend](UWidget* Mark, const FText& Words) -> UTextBlock*
	{
		UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
		USizeBox* MarkBox = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
		MarkBox->SetWidthOverride(LegendMarkWidth);
		MarkBox->SetContent(Mark);
		Row->AddChildToHorizontalBox(MarkBox)->SetVerticalAlignment(VAlign_Center);
		UTextBlock* Text = MakeText(WidgetTree, Words, ETextStyle::Label, MutedTextColor);
		UHorizontalBoxSlot* TextSlot = Row->AddChildToHorizontalBox(Text);
		TextSlot->SetVerticalAlignment(VAlign_Center);
		TextSlot->SetPadding(FMargin(14.f, 0.f, 0.f, 0.f));
		Legend->AddChildToVerticalBox(Row)->SetPadding(FMargin(0.f, 12.f, 0.f, 0.f));
		return Text;
	};
	AddLegend(MakeIcon(WidgetTree, IronveilIcons::Heading, 24.f, AccentColor), LOCTEXT("LegendYou", "You"));
	UOverlay* TeamDot = WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass());
	TeamDot->AddChildToOverlay(MakeImage(WidgetTree, EIronveilUITexture::SoftDisc, FVector2D(16.f), InfoColor))->SetHorizontalAlignment(HAlign_Center);
	TeamLegend = AddLegend(TeamDot, LOCTEXT("LegendTeam", "Teammates"))->GetParent();
	TeamLegend->SetVisibility(ESlateVisibility::Collapsed);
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
	AddToCanvas(Safe, Legend, FAnchors(0.f, 1.f), FVector2D(0.f, 1.f), FVector2D(48.f, -66.f));

	CloseButton = MakeButton(WidgetTree, LOCTEXT("Close", "Close"), EButtonStyle::Secondary, IronveilIcons::Close, 120.f);
	CloseButton->OnClicked.AddDynamic(this, &ThisClass::HandleCloseClicked);
	AddToCanvas(Safe, CloseButton, FAnchors(1.f, 0.f), FVector2D(1.f, 0.f), FVector2D(-48.f, 62.f));
	RemoveMarkerButton = MakeButton(WidgetTree, LOCTEXT("RemoveMarker", "Remove marker"), EButtonStyle::Secondary, IronveilIcons::Pin, 120.f);
	RemoveMarkerButton->OnClicked.AddDynamic(this, &ThisClass::HandleRemoveMarkerClicked);
	AddToCanvas(Safe, RemoveMarkerButton, FAnchors(1.f, 1.f), FVector2D(1.f), FVector2D(-48.f, -62.f));
	RemoveMarkerButton->SetVisibility(ESlateVisibility::Collapsed);
}

FVector2D UFullMapWidget::ToMap(const FVector& World) const
{
	const float U = (World.Y - WorldMin.Y) / WorldSize;
	const float V = 1.f - (World.X - WorldMin.X) / WorldSize;
	return FVector2D(U, V) * FullMapSize;
}

void UFullMapWidget::SetMap(const AIronveilMapInfo* Info)
{
	using namespace IronveilUIStyle;
	if (!Info || !MapImage || bLabelsBuilt)
	{
		return;
	}
	bLabelsBuilt = true;
	WorldMin = Info->WorldMin;
	WorldSize = FMath::Max(Info->WorldSize, 1.f);
	MapImage->SetBrush(MapBrush(Info->MapTexture, FVector2D(FullMapSize), FBox2f(FVector2f(0.f), FVector2f(1.f))));
	TitleText->SetText(Info->MapName);

	// The grid: eight squares each way over the picture , letters along the top, numbers down the side.
	const float Cell = FullMapSize / GridCells;
	for (int32 Line = 1; Line < GridCells; ++Line)
	{
		UBorder* Vertical = MakeFill(WidgetTree, GridLineColor);
		UCanvasPanelSlot* VerticalSlot = Labels->AddChildToCanvas(Vertical);
		VerticalSlot->SetPosition(FVector2D(FMath::RoundToFloat(Line * Cell), 0.f));
		VerticalSlot->SetSize(FVector2D(1.f, FullMapSize));
		UBorder* Horizontal = MakeFill(WidgetTree, GridLineColor);
		UCanvasPanelSlot* HorizontalSlot = Labels->AddChildToCanvas(Horizontal);
		HorizontalSlot->SetPosition(FVector2D(0.f, FMath::RoundToFloat(Line * Cell)));
		HorizontalSlot->SetSize(FVector2D(FullMapSize, 1.f));
	}
	for (int32 Index = 0; Index < GridCells; ++Index)
	{
		UTextBlock* Letter = MakeHudText(WidgetTree, FText::FromString(FString::Chr(TEXT('A') + Index)), ETextStyle::Caption, TextColor);
		UCanvasPanelSlot* LetterSlot = Labels->AddChildToCanvas(Letter);
		LetterSlot->SetAutoSize(true);
		LetterSlot->SetAlignment(FVector2D(0.5f, 0.f));
		LetterSlot->SetPosition(FVector2D((Index + 0.5f) * Cell, 6.f));
		UTextBlock* Number = MakeHudText(WidgetTree, FText::AsNumber(Index + 1), ETextStyle::Caption, TextColor);
		UCanvasPanelSlot* NumberSlot = Labels->AddChildToCanvas(Number);
		NumberSlot->SetAutoSize(true);
		NumberSlot->SetAlignment(FVector2D(0.f, 0.5f));
		NumberSlot->SetPosition(FVector2D(8.f, (Index + 0.5f) * Cell));
	}
	ScaleText->SetText(FText::Format(LOCTEXT("GridScale", "One square is {0} m"), FMath::RoundToInt(WorldSize / GridCells / 100.f)));
	// Place names: the big places first, then the small ones, each kept inside the frame and clear of every name
	// already placed. Unplaced, names ran into each other and off the edge.
	if (Info->Places.Num() <= 1)
	{
		// A map of one place carries its name as the title: a label would only cover its buildings.
		return;
	}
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
	const FVector2D Anchor = ToMap(FVector(Place.Location, 0.f));

	// Its own spot first, then a step above, below and to either side, then two steps up and down.
	const float Step = Size.Y * 0.75f;
	const FVector2D Tries[] = { { 0.f, 0.f }, { 0.f, -Step }, { 0.f, Step }, { Size.X * 0.4f, 0.f }, { -Size.X * 0.4f, 0.f },
		{ 0.f, -Step * 2.f }, { 0.f, Step * 2.f } };
	TOptional<FVector2D> Chosen;
	for (const FVector2D& Try : Tries)
	{
		const FVector2D Center = ClampInsideMap(Anchor + Try, Size);
		const FBox2D Box(Center - Size * 0.5f, Center + Size * 0.5f);
		if (!Taken.ContainsByPredicate([&Box](const FBox2D& Other) { return Other.Intersect(Box); }))
		{
			Chosen = Center;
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
	UCanvasPanelSlot* NameSlot = Labels->AddChildToCanvas(Name);
	NameSlot->SetAutoSize(true);
	NameSlot->SetAlignment(FVector2D(0.5f));
	NameSlot->SetPosition(Chosen.GetValue());
}

void UFullMapWidget::Refresh(const FMapView& View)
{
	if (!PlayerArrow)
	{
		return;
	}
	PlayerArrow->SetVisibility(View.bHasPlayer ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	if (UCanvasPanelSlot* ArrowSlot = Cast<UCanvasPanelSlot>(PlayerArrow->Slot))
	{
		ArrowSlot->SetPosition(ToMap(View.PlayerLocation));
	}
	PlayerArrow->SetRenderTransformAngle(View.PlayerYaw);
	for (int32 Index = 0; Index < TeammateDots.Num(); ++Index)
	{
		UWidget* Dot = TeammateDots[Index];
		const bool bShown = View.Teammates.IsValidIndex(Index);
		Dot->SetVisibility(bShown ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
		if (bShown)
		{
			if (UCanvasPanelSlot* DotSlot = Cast<UCanvasPanelSlot>(Dot->Slot))
			{
				DotSlot->SetPosition(ToMap(View.Teammates[Index]));
			}
		}
	}
	if (TeamLegend)
	{
		TeamLegend->SetVisibility(View.Teammates.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::SelfHitTestInvisible);
	}
	ShowMarker(View);
	const FText Grid = GridName(ToMap(View.PlayerLocation) / FullMapSize);
	IronveilUIStyle::SetTextIfNew(WhereText, View.PlaceName.IsEmpty()
		? FText::Format(LOCTEXT("WhereGrid", "Grid {0}"), Grid)
		: FText::Format(LOCTEXT("WherePlace", "{0}, grid {1}"), View.PlaceName, Grid));
}

void UFullMapWidget::ShowMarker(const FMapView& View)
{
	ShownMarker = View.Marker;
	const bool bSet = ShownMarker.IsSet();
	MarkerPin->SetVisibility(bSet ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	RemoveMarkerButton->SetVisibility(bSet ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	if (!bSet)
	{
		IronveilUIStyle::SetTextIfNew(MarkerText, LOCTEXT("MarkerHint", "Tap the map to set your marker"));
		return;
	}
	const FVector2D Spot = ToMap(FVector(ShownMarker.GetValue(), 0.0));
	if (UCanvasPanelSlot* PinSlot = Cast<UCanvasPanelSlot>(MarkerPin->Slot))
	{
		PinSlot->SetPosition(Spot);
	}
	IronveilUIStyle::SetTextIfNew(MarkerText, FText::Format(LOCTEXT("MarkerWhere", "Your marker, {0}, {1} m {2}"),
		GridName(Spot / FullMapSize), View.GetMarkerMetres(), CompassWords(View.GetMarkerBearing())));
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

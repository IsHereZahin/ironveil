#include "UI/MapWidgets.h"

#include "Blueprint/WidgetTree.h"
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
#include "Rendering/SlateRenderer.h"
#include "UI/IronveilUIResources.h"
#include "UI/IronveilUIStyle.h"
#include "World/IronveilMapInfo.h"

#define LOCTEXT_NAMESPACE "IronveilMap"

const FVector2D UMapHUDWidget::MinimapOffset(22.f, 18.f);

namespace
{
	/** Material Icons "navigation": an arrowhead pointing up, turned to the player's heading. */
	constexpr TCHAR ArrowGlyph = 0xE55D;
	constexpr TCHAR MapCloseGlyph = 0xE5CD;

	/** The minimap shows this many metres across. */
	constexpr float MinimapMetres = 320.f;
	constexpr float CompassWidth = 600.f;
	constexpr float CompassHeight = 46.f;
	/** The compass shows 90 degrees either side of the heading. */
	constexpr float CompassDegreesShown = 180.f;
	/** Marks fade out over this many degrees before each end, so none is ever cut off by the strip's edge. */
	constexpr float CompassFadeDegrees = 32.f;
	/** The backing's ends fade out over this width, so the strip has no hard box edges. */
	constexpr float CompassEdgeFade = 120.f;
	const FLinearColor CompassBackColor(0.f, 0.f, 0.f, 0.36f);
	constexpr float FullMapSize = 940.f;
	constexpr int32 GridCells = 8;
	constexpr int32 MaxTeammateDots = 8;

	const FLinearColor TeammateColor = FLinearColor::FromSRGBColor(FColor(104, 182, 222));

	USizeBox* MapSized(UWidgetTree* Tree, UWidget* Child, const FVector2D& Size)
	{
		USizeBox* Box = Tree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
		Box->SetWidthOverride(Size.X);
		Box->SetHeightOverride(Size.Y);
		Box->SetContent(Child);
		return Box;
	}

	/** Child with an L-shaped bracket at each corner, Length long, in the accent: the tactical frame's mark. */
	UOverlay* WithCornerBrackets(UWidgetTree* Tree, UWidget* Child, float Length)
	{
		constexpr float Thickness = 2.f;
		UOverlay* Framed = Tree->ConstructWidget<UOverlay>(UOverlay::StaticClass());
		Framed->AddChildToOverlay(Child);
		for (const EHorizontalAlignment Side : { HAlign_Left, HAlign_Right })
		{
			for (const EVerticalAlignment End : { VAlign_Top, VAlign_Bottom })
			{
				for (const bool bAcross : { true, false })
				{
					UBorder* Arm = IronveilUIStyle::MakeFill(Tree, IronveilUIStyle::AccentColor);
					UOverlaySlot* ArmSlot = Framed->AddChildToOverlay(MapSized(Tree, Arm, bAcross ? FVector2D(Length, Thickness) : FVector2D(Thickness, Length)));
					ArmSlot->SetHorizontalAlignment(Side);
					ArmSlot->SetVerticalAlignment(End);
				}
			}
		}
		return Framed;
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

	void MapShadowed(UTextBlock* Text)
	{
		Text->SetShadowOffset(FVector2D(1.5f, 1.5f));
		Text->SetShadowColorAndOpacity(FLinearColor(0.f, 0.f, 0.f, 0.85f));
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

	UWidget* MakeMapDot(UWidgetTree* Tree, float Size, const FLinearColor& Color)
	{
		UImage* Dot = IronveilUIStyle::MakeImage(Tree, EIronveilUITexture::SoftDisc, FVector2D(Size), Color);
		Dot->SetVisibility(ESlateVisibility::Collapsed);
		return Dot;
	}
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
	const float Inner = MinimapSize - 8.f;
	UOverlay* Window = WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass());
	Window->SetClipping(EWidgetClipping::ClipToBounds);
	MapImage = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass());
	UOverlaySlot* ImageSlot = Window->AddChildToOverlay(MapImage);
	ImageSlot->SetHorizontalAlignment(HAlign_Fill);
	ImageSlot->SetVerticalAlignment(VAlign_Fill);
	Markers = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass());
	UOverlaySlot* MarkersSlot = Window->AddChildToOverlay(Markers);
	MarkersSlot->SetHorizontalAlignment(HAlign_Fill);
	MarkersSlot->SetVerticalAlignment(VAlign_Fill);
	for (int32 Index = 0; Index < MaxTeammateDots; ++Index)
	{
		UWidget* Dot = MakeMapDot(WidgetTree, 14.f, TeammateColor);
		UCanvasPanelSlot* DotSlot = Markers->AddChildToCanvas(Dot);
		DotSlot->SetAutoSize(true);
		DotSlot->SetAlignment(FVector2D(0.5f));
		TeammateDots.Add(Dot);
	}
	PlayerArrow = MakeIcon(WidgetTree, ArrowGlyph, 30.f, AccentColor);
	MapShadowed(PlayerArrow);
	UOverlaySlot* ArrowSlot = Window->AddChildToOverlay(PlayerArrow);
	ArrowSlot->SetHorizontalAlignment(HAlign_Center);
	ArrowSlot->SetVerticalAlignment(VAlign_Center);
	UTextBlock* North = MakeText(WidgetTree, LOCTEXT("MinimapNorth", "N"), ETextStyle::Label, AccentColor);
	MapShadowed(North);
	UOverlaySlot* NorthSlot = Window->AddChildToOverlay(North);
	NorthSlot->SetHorizontalAlignment(HAlign_Center);
	NorthSlot->SetVerticalAlignment(VAlign_Top);
	NorthSlot->SetPadding(FMargin(0.f, 2.f, 0.f, 0.f));

	UBorder* Frame = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
	Frame->SetBrush(MakeRoundedBrush(FLinearColor(0.02f, 0.022f, 0.022f, 0.9f), SmallCornerRadius, Lighten(PanelColor, 0.28f), 1.f));
	Frame->SetPadding(FMargin(3.f));
	Frame->SetContent(MapSized(WidgetTree, Window, FVector2D(Inner)));

	UVerticalBox* Column = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	Column->AddChildToVerticalBox(WithCornerBrackets(WidgetTree, Frame, 18.f));
	PlaceText = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Label, TextColor);
	MapShadowed(PlaceText);
	UBorder* PlacePill = MakePanel(WidgetTree, EPanelStyle::Pill);
	PlacePill->SetPadding(FMargin(14.f, 4.f, 14.f, 4.f));
	PlacePill->SetContent(PlaceText);
	UVerticalBoxSlot* PillSlot = Column->AddChildToVerticalBox(PlacePill);
	PillSlot->SetHorizontalAlignment(HAlign_Center);
	PillSlot->SetPadding(FMargin(0.f, 8.f, 0.f, 0.f));
	AddToCanvas(Safe, Column, FAnchors(1.f, 0.f), FVector2D(1.f, 0.f), FVector2D(-MinimapOffset.X, MinimapOffset.Y));

	// The compass: a strip of headings sliding under a fixed centre mark.
	CompassStrip = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass());
	for (int32 Angle = 0; Angle < 360; Angle += 15)
	{
		const bool bCardinal = Angle % 45 == 0;
		UVerticalBox* Mark = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
		UBorder* Tick = MakeFill(WidgetTree, bCardinal ? TextColor : MutedTextColor);
		UVerticalBoxSlot* TickSlot = Mark->AddChildToVerticalBox(MapSized(WidgetTree, Tick, FVector2D(2.f, bCardinal ? 10.f : 6.f)));
		TickSlot->SetHorizontalAlignment(HAlign_Center);
		UTextBlock* Label = MakeText(WidgetTree, CompassLabel(Angle), bCardinal ? ETextStyle::Label : ETextStyle::Caption, Angle == 0 ? AccentColor : (bCardinal ? TextColor : MutedTextColor));
		MapShadowed(Label);
		UVerticalBoxSlot* LabelSlot = Mark->AddChildToVerticalBox(Label);
		LabelSlot->SetHorizontalAlignment(HAlign_Center);
		UCanvasPanelSlot* MarkSlot = CompassStrip->AddChildToCanvas(Mark);
		MarkSlot->SetAutoSize(true);
		MarkSlot->SetAlignment(FVector2D(0.5f, 0.f));
		CompassMarks.Add({ static_cast<float>(Angle), Mark, MarkSlot });
	}
	UOverlay* CompassWindow = WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass());
	CompassWindow->SetClipping(EWidgetClipping::ClipToBounds);
	// The backing: solid in the middle, fading to nothing at both ends, as the marks do.
	UHorizontalBox* CompassBack = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	UImage* LeftFade = MakeImage(WidgetTree, EIronveilUITexture::HorizontalFade, FVector2D(CompassEdgeFade, CompassHeight), CompassBackColor);
	LeftFade->SetRenderScale(FVector2D(-1.f, 1.f));
	CompassBack->AddChildToHorizontalBox(LeftFade);
	CompassBack->AddChildToHorizontalBox(MakeFill(WidgetTree, CompassBackColor))->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	CompassBack->AddChildToHorizontalBox(MakeImage(WidgetTree, EIronveilUITexture::HorizontalFade, FVector2D(CompassEdgeFade, CompassHeight), CompassBackColor));
	UOverlaySlot* BackSlot = CompassWindow->AddChildToOverlay(CompassBack);
	BackSlot->SetHorizontalAlignment(HAlign_Fill);
	BackSlot->SetVerticalAlignment(VAlign_Fill);
	UOverlaySlot* StripSlot = CompassWindow->AddChildToOverlay(CompassStrip);
	StripSlot->SetHorizontalAlignment(HAlign_Fill);
	StripSlot->SetVerticalAlignment(VAlign_Fill);
	StripSlot->SetPadding(FMargin(0.f, 4.f, 0.f, 0.f));
	UVerticalBox* CompassColumn = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	CompassColumn->AddChildToVerticalBox(MapSized(WidgetTree, CompassWindow, FVector2D(CompassWidth, CompassHeight)));
	UTextBlock* Pointer = MakeIcon(WidgetTree, IronveilIcons::ArrowUp, 26.f, AccentColor);
	UVerticalBoxSlot* PointerSlot = CompassColumn->AddChildToVerticalBox(Pointer);
	PointerSlot->SetHorizontalAlignment(HAlign_Center);
	PointerSlot->SetPadding(FMargin(0.f, -10.f, 0.f, -8.f));
	HeadingText = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Label, TextColor);
	MapShadowed(HeadingText);
	CompassColumn->AddChildToVerticalBox(HeadingText)->SetHorizontalAlignment(HAlign_Center);
	CompassSlot = AddToCanvas(Safe, CompassColumn, FAnchors(0.5f, 0.f), FVector2D(0.5f, 0.f), FVector2D(0.f, 74.f));
}

void UMapHUDWidget::SetTouchLayout(bool bTouch)
{
	if (CompassSlot)
	{
		CompassSlot->SetPosition(FVector2D(0.f, bTouch ? 10.f : 74.f));
	}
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
	const float Inner = MinimapSize - 8.f;
	// The window over the picture, centred on the player.
	const FVector2f Center((View.PlayerLocation.Y - WorldMin.Y) / WorldSize, 1.f - (View.PlayerLocation.X - WorldMin.X) / WorldSize);
	const float Half = MinimapMetres * 50.f / WorldSize;
	FSlateBrush Brush = MapImage->GetBrush();
	Brush.SetUVRegion(FBox2f(Center - FVector2f(Half), Center + FVector2f(Half)));
	MapImage->SetBrush(Brush);
	PlayerArrow->SetRenderTransformAngle(View.PlayerYaw);

	const float PixelsPerCm = Inner / (MinimapMetres * 100.f);
	for (int32 Index = 0; Index < TeammateDots.Num(); ++Index)
	{
		UWidget* Dot = TeammateDots[Index];
		if (!View.Teammates.IsValidIndex(Index))
		{
			Dot->SetVisibility(ESlateVisibility::Collapsed);
			continue;
		}
		const FVector Offset = View.Teammates[Index] - View.PlayerLocation;
		// East is right, north up; a teammate beyond the edge sits on it.
		const FVector2D Position(FMath::Clamp(Inner * 0.5f + static_cast<float>(Offset.Y) * PixelsPerCm, 8.f, Inner - 8.f),
			FMath::Clamp(Inner * 0.5f - static_cast<float>(Offset.X) * PixelsPerCm, 8.f, Inner - 8.f));
		if (UCanvasPanelSlot* DotSlot = Cast<UCanvasPanelSlot>(Dot->Slot))
		{
			DotSlot->SetPosition(Position);
		}
		Dot->SetVisibility(ESlateVisibility::HitTestInvisible);
	}

	PlaceText->SetText(View.PlaceName);
	PlaceText->GetParent()->SetVisibility(View.PlaceName.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);

	const float Heading = FRotator::ClampAxis(View.ViewYaw);
	const float PixelsPerDegree = CompassWidth / CompassDegreesShown;
	const float HalfShown = CompassDegreesShown * 0.5f;
	for (FCompassMark& Mark : CompassMarks)
	{
		const float Delta = FRotator::NormalizeAxis(Mark.Angle - Heading);
		// Full strength in the middle, fading out towards the ends and gone just before them.
		const float Strength = 1.f - FMath::SmoothStep(HalfShown - CompassFadeDegrees, HalfShown - 4.f, FMath::Abs(Delta));
		const bool bShown = Strength > 0.f;
		if (UWidget* Widget = Mark.Widget.Get())
		{
			Widget->SetVisibility(bShown ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
			Widget->SetRenderOpacity(Strength);
		}
		if (bShown && Mark.Slot.IsValid())
		{
			Mark.Slot->SetPosition(FVector2D(CompassWidth * 0.5f + Delta * PixelsPerDegree, 0.f));
		}
	}
	HeadingText->SetText(FText::AsNumber(FMath::RoundToInt(Heading) % 360));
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
}

void UFullMapWidget::BuildLayout()
{
	using namespace IronveilUIStyle;

	UCanvasPanel* Root = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("Root"));
	WidgetTree->RootWidget = Root;
	AddFullScreen(Root, MakeFill(WidgetTree, FLinearColor(BackdropColor.R, BackdropColor.G, BackdropColor.B, 0.9f)));
	UCanvasPanel* Safe = AddSafeCanvas(WidgetTree, Root);

	// The map square, framed, with the grid, names and markers over the picture.
	UOverlay* Square = WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass());
	Square->SetClipping(EWidgetClipping::ClipToBounds);
	MapImage = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass());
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
		UWidget* Dot = MakeMapDot(WidgetTree, 18.f, TeammateColor);
		UCanvasPanelSlot* DotSlot = Markers->AddChildToCanvas(Dot);
		DotSlot->SetAutoSize(true);
		DotSlot->SetAlignment(FVector2D(0.5f));
		TeammateDots.Add(Dot);
	}
	PlayerArrow = MakeIcon(WidgetTree, ArrowGlyph, 40.f, AccentColor);
	MapShadowed(PlayerArrow);
	UCanvasPanelSlot* ArrowSlot = Markers->AddChildToCanvas(PlayerArrow);
	ArrowSlot->SetAutoSize(true);
	ArrowSlot->SetAlignment(FVector2D(0.5f));

	UBorder* Frame = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
	Frame->SetBrush(MakeRoundedBrush(FLinearColor(0.02f, 0.022f, 0.022f, 1.f), SmallCornerRadius, Lighten(PanelColor, 0.28f), 1.f));
	Frame->SetPadding(FMargin(4.f));
	Frame->SetContent(MapSized(WidgetTree, Square, FVector2D(FullMapSize)));
	AddToCanvas(Safe, WithCornerBrackets(WidgetTree, Frame, 30.f), FAnchors(0.5f), FVector2D(0.5f), FVector2D(0.f, 0.f));

	// Beside it: the map's name, where the player is, and how to close it.
	UVerticalBox* Side = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	TitleText = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Title);
	Side->AddChildToVerticalBox(TitleText);
	WhereText = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Body, MutedTextColor);
	Side->AddChildToVerticalBox(WhereText)->SetPadding(FMargin(0.f, 8.f, 0.f, 0.f));
	UHorizontalBox* Legend = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	Legend->AddChildToHorizontalBox(MakeIcon(WidgetTree, ArrowGlyph, 24.f, AccentColor))->SetVerticalAlignment(VAlign_Center);
	Legend->AddChildToHorizontalBox(MakeText(WidgetTree, LOCTEXT("LegendYou", "You"), ETextStyle::Label))->SetPadding(FMargin(8.f, 0.f, 22.f, 0.f));
	UHorizontalBox* Team = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	UWidget* LegendDot = IronveilUIStyle::MakeImage(WidgetTree, EIronveilUITexture::SoftDisc, FVector2D(16.f), TeammateColor);
	Team->AddChildToHorizontalBox(LegendDot)->SetVerticalAlignment(VAlign_Center);
	Team->AddChildToHorizontalBox(MakeText(WidgetTree, LOCTEXT("LegendTeam", "Teammates"), ETextStyle::Label))->SetPadding(FMargin(8.f, 0.f, 0.f, 0.f));
	Legend->AddChildToHorizontalBox(Team)->SetVerticalAlignment(VAlign_Center);
	Team->SetVisibility(ESlateVisibility::Collapsed);
	TeamLegend = Team;
	Side->AddChildToVerticalBox(Legend)->SetPadding(FMargin(0.f, 26.f, 0.f, 0.f));
	AddToCanvas(Safe, Side, FAnchors(0.f, 0.f), FVector2D(0.f, 0.f), FVector2D(48.f, 48.f));

	CloseButton = MakeButton(WidgetTree, LOCTEXT("Close", "Close"), EButtonStyle::Secondary, MapCloseGlyph, 180.f);
	CloseButton->OnClicked.AddDynamic(this, &ThisClass::HandleCloseClicked);
	AddToCanvas(Safe, CloseButton, FAnchors(1.f, 0.f), FVector2D(1.f, 0.f), FVector2D(-48.f, 40.f));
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

	// The grid: eight squares each way over the picture (about 160 m on the Bengal Delta), letters along the top, numbers
	// down the side.
	const float Cell = FullMapSize / GridCells;
	for (int32 Line = 1; Line < GridCells; ++Line)
	{
		UBorder* Vertical = MakeFill(WidgetTree, FLinearColor(1.f, 1.f, 1.f, 0.22f));
		UCanvasPanelSlot* VerticalSlot = Labels->AddChildToCanvas(Vertical);
		VerticalSlot->SetPosition(FVector2D(Line * Cell - 0.75f, 0.f));
		VerticalSlot->SetSize(FVector2D(1.5f, FullMapSize));
		UBorder* Horizontal = MakeFill(WidgetTree, FLinearColor(1.f, 1.f, 1.f, 0.22f));
		UCanvasPanelSlot* HorizontalSlot = Labels->AddChildToCanvas(Horizontal);
		HorizontalSlot->SetPosition(FVector2D(0.f, Line * Cell - 0.75f));
		HorizontalSlot->SetSize(FVector2D(FullMapSize, 1.5f));
	}
	for (int32 Index = 0; Index < GridCells; ++Index)
	{
		UTextBlock* Letter = MakeText(WidgetTree, FText::FromString(FString::Chr(TEXT('A') + Index)), ETextStyle::Caption, TextColor);
		MapShadowed(Letter);
		UCanvasPanelSlot* LetterSlot = Labels->AddChildToCanvas(Letter);
		LetterSlot->SetAutoSize(true);
		LetterSlot->SetAlignment(FVector2D(0.5f, 0.f));
		LetterSlot->SetPosition(FVector2D((Index + 0.5f) * Cell, 6.f));
		UTextBlock* Number = MakeText(WidgetTree, FText::AsNumber(Index + 1), ETextStyle::Caption, TextColor);
		MapShadowed(Number);
		UCanvasPanelSlot* NumberSlot = Labels->AddChildToCanvas(Number);
		NumberSlot->SetAutoSize(true);
		NumberSlot->SetAlignment(FVector2D(0.f, 0.5f));
		NumberSlot->SetPosition(FVector2D(8.f, (Index + 0.5f) * Cell));
	}
	// Place names: the big places first, then the small ones, each kept inside the frame and clear of every name
	// already placed. Unplaced, names ran into each other ("Tailoring Workshop" over "BRICK FIELDS") and off the edge.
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
	const FVector2D Size = MeasureMapLabel(Place.bMajor ? Words.ToUpper() : Words, GetFont(Style)) + FVector2D(LabelPadding * 2.f);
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

	UTextBlock* Name = MakeText(WidgetTree, FText::FromString(Words), Style, TextColor);
	Name->SetJustification(ETextJustify::Center);
	MapShadowed(Name);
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
	const FText Grid = GridName(ToMap(View.PlayerLocation) / FullMapSize);
	WhereText->SetText(View.PlaceName.IsEmpty()
		? FText::Format(LOCTEXT("WhereGrid", "Grid {0}"), Grid)
		: FText::Format(LOCTEXT("WherePlace", "{0}, grid {1}"), View.PlaceName, Grid));
}

void UFullMapWidget::HandleCloseClicked()
{
	if (OnClosed)
	{
		OnClosed();
	}
}

#undef LOCTEXT_NAMESPACE

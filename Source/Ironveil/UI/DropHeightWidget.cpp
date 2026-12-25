#include "UI/DropHeightWidget.h"

#include "Brushes/SlateColorBrush.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "Rendering/DrawElements.h"
#include "UI/IronveilUIStyle.h"
#include "Widgets/SLeafWidget.h"

#define LOCTEXT_NAMESPACE "DropHeightWidget"

/** UDropHeightWidget's drawing. */
class SIronveilDropHeight : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SIronveilDropHeight) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs)
	{
		using namespace IronveilUIStyle;
		NumberFont = WithEdge(GetFont(ETextStyle::Number), NumberFontSize);
		MarkFont = WithEdge(GetFont(ETextStyle::Caption), MarkFontSize);
	}

	void Set(int32 InHeight, int32 InTop, int32 InOpenFrom, int32 InOpensAt, bool bInCanopyOpen)
	{
		if (InHeight == Height && InTop == Top && InOpenFrom == OpenFrom && InOpensAt == OpensAt && bInCanopyOpen == bCanopyOpen)
		{
			return;
		}
		Height = FMath::Max(InHeight, 0);
		OpenFrom = InOpenFrom;
		OpensAt = InOpensAt;
		bCanopyOpen = bInCanopyOpen;
		Top = FMath::Max(InTop, MarkStep);
		NumberWords = FText::Format(LOCTEXT("Metres", "{0} m"), Height).ToString();
		NumberSize = Measure(NumberWords, NumberFont);
		Invalidate(EInvalidateWidgetReason::Paint);
	}

	virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(Width, Tall); }

	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& CullingRect, FSlateWindowElementList& Out,
		int32 Layer, const FWidgetStyle& WidgetStyle, bool bParentEnabled) const override
	{
		using namespace IronveilUIStyle;
		const FLinearColor Tint = WidgetStyle.GetColorAndOpacityTint();
		const FLinearColor Ink = Tint * TextColor;
		// The scale: a dark bed, the ink over it, and a foot for the ground.
		Box(Out, Layer, Geometry, LineX - 2.5f, EndRoom - 1.f, 5.f, Tall - EndRoom * 2.f + 2.f, Tint * BarTrackColor);
		Box(Out, Layer + 1, Geometry, LineX - 1.f, EndRoom, 2.f, Tall - EndRoom * 2.f, Ink.CopyWithNewOpacity(Ink.A * 0.75f));
		Box(Out, Layer + 1, Geometry, LineX - 9.f, YAt(0) - 1.f, 18.f, 3.f, Ink);
		for (int32 Mark = MarkStep; Mark <= Top; Mark += MarkStep)
		{
			Box(Out, Layer, Geometry, LineX + 1.f, YAt(Mark) - 2.f, 9.f, 4.f, Tint * FLinearColor(0.f, 0.f, 0.f, 0.4f));
			Box(Out, Layer + 1, Geometry, LineX + 1.f, YAt(Mark) - 1.f, 8.f, 2.f, Ink.CopyWithNewOpacity(Ink.A * 0.7f));
		}
		// The two heights to know by heart, and no other number: where the canopy may be opened, and where it opens by itself.
		// Once it is open they are done with.
		for (const int32 Known : { OpenFrom, OpensAt })
		{
			if (!bCanopyOpen && Known > 0 && Known <= Top)
			{
				const FString Words = FString::FromInt(Known);
				Box(Out, Layer + 1, Geometry, LineX + 1.f, YAt(Known) - 1.5f, 16.f, 3.f, Ink);
				Text(Out, Layer + 2, Geometry, Words, MarkFont, FVector2f(LineX + 23.f, YAt(Known) - Measure(Words, MarkFont).Y * 0.5f), Ink);
			}
		}
		// Where the canopy may be opened, until it is.
		if (OpenFrom > OpensAt && !bCanopyOpen)
		{
			const float From = YAt(FMath::Min(OpenFrom, Top));
			Box(Out, Layer + 1, Geometry, LineX - 3.f, From, 6.f, YAt(OpensAt) - From, Tint * AccentColor);
			Box(Out, Layer + 2, Geometry, LineX - 9.f, YAt(OpensAt) - 1.f, 18.f, 3.f, Tint * AccentColor);
		}
		// The player: a mark on the scale's left, its number beside it.
		const float Y = YAt(Height);
		const bool bMayOpen = !bCanopyOpen && Height <= OpenFrom;
		const FLinearColor Own = bMayOpen ? Tint * AccentColor : Ink;
		Box(Out, Layer + 1, Geometry, LineX - 27.f, Y - 3.f, 24.f, 7.f, Tint * FLinearColor(0.f, 0.f, 0.f, 0.45f));
		Box(Out, Layer + 2, Geometry, LineX - 26.f, Y - 2.f, 22.f, 5.f, Own);
		// On a dark plate with a thin pale line round it: pale fields want the one, dark trees the other.
		constexpr float PlateRoom = 11.f;
		constexpr float PlateLine = 1.5f;
		const FVector2f PlateAt(LineX - 36.f - NumberSize.X - PlateRoom, Y - NumberSize.Y * 0.5f);
		const FVector2f PlateSize(NumberSize.X + PlateRoom * 2.f, NumberSize.Y);
		const FLinearColor Pale = Ink.CopyWithNewOpacity(Ink.A * 0.25f);
		Box(Out, Layer + 1, Geometry, PlateAt.X, PlateAt.Y, PlateSize.X, PlateSize.Y, Tint * FLinearColor(0.f, 0.f, 0.f, 0.45f));
		Box(Out, Layer + 2, Geometry, PlateAt.X, PlateAt.Y, PlateSize.X, PlateLine, Pale);
		Box(Out, Layer + 2, Geometry, PlateAt.X, PlateAt.Y + PlateSize.Y - PlateLine, PlateSize.X, PlateLine, Pale);
		Box(Out, Layer + 2, Geometry, PlateAt.X, PlateAt.Y + PlateLine, PlateLine, PlateSize.Y - 2.f * PlateLine, Pale);
		Box(Out, Layer + 2, Geometry, PlateAt.X + PlateSize.X - PlateLine, PlateAt.Y + PlateLine, PlateLine, PlateSize.Y - 2.f * PlateLine, Pale);
		Text(Out, Layer + 2, Geometry, NumberWords, NumberFont, FVector2f(LineX - 36.f - NumberSize.X, Y - NumberSize.Y * 0.5f), Own);
		return Layer + 4;
	}

private:
	static constexpr float Width = 200.f;
	static constexpr float Tall = 400.f;
	/** Left over above and below the scale, for the number at either end. */
	static constexpr float EndRoom = 24.f;
	static constexpr float LineX = 140.f;
	static constexpr float NumberFontSize = 30.f;
	static constexpr float MarkFontSize = 24.f;
	/** Metres between marks. */
	static constexpr int32 MarkStep = 50;

	float YAt(int32 Metres) const { return Tall - EndRoom - (Tall - EndRoom * 2.f) * FMath::Clamp(static_cast<float>(Metres) / Top, 0.f, 1.f); }

	static FSlateFontInfo WithEdge(FSlateFontInfo Font, float Size)
	{
		Font.Size = Size;
		Font.OutlineSettings.OutlineSize = 1;
		Font.OutlineSettings.OutlineColor = IronveilUIStyle::HudEdgeColor;
		return Font;
	}

	static FVector2f Measure(const FString& Words, const FSlateFontInfo& Font)
	{
		return FVector2f(FSlateApplication::Get().GetRenderer()->GetFontMeasureService()->Measure(Words, Font));
	}

	void Box(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geometry, float X, float Y, float SizeX, float SizeY, const FLinearColor& Color) const
	{
		FSlateDrawElement::MakeBox(Out, Layer, Geometry.ToPaintGeometry(FVector2f(SizeX, SizeY), FSlateLayoutTransform(FVector2f(X, Y))), &Fill, ESlateDrawEffect::None, Color);
	}

	static void Text(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geometry, const FString& Words, FSlateFontInfo Font, const FVector2f& At, const FLinearColor& Color)
	{
		// The edge fades with the letters.
		Font.OutlineSettings.OutlineColor.A *= Color.A;
		FSlateDrawElement::MakeText(Out, Layer, Geometry.ToPaintGeometry(Measure(Words, Font), FSlateLayoutTransform(At)), Words, Font, ESlateDrawEffect::None, Color);
	}

	FSlateColorBrush Fill{ FLinearColor::White };
	FSlateFontInfo NumberFont;
	FSlateFontInfo MarkFont;
	FString NumberWords;
	FVector2f NumberSize = FVector2f::ZeroVector;
	int32 Height = INDEX_NONE;
	int32 Top = MarkStep;
	int32 OpenFrom = 0;
	int32 OpensAt = 0;
	bool bCanopyOpen = false;
};

TSharedRef<SWidget> UDropHeightWidget::RebuildWidget()
{
	Scale = SNew(SIronveilDropHeight);
	return Scale.ToSharedRef();
}

void UDropHeightWidget::ReleaseSlateResources(bool bReleaseChildren)
{
	Super::ReleaseSlateResources(bReleaseChildren);
	Scale.Reset();
}

void UDropHeightWidget::SetHeights(int32 Height, int32 Top, int32 OpenFrom, int32 OpensAt, bool bCanopyOpen)
{
	if (Scale)
	{
		Scale->Set(Height, Top, OpenFrom, OpensAt, bCanopyOpen);
	}
}

#undef LOCTEXT_NAMESPACE

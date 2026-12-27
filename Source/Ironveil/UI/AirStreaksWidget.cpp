#include "UI/AirStreaksWidget.h"

#include "Drop/IronveilDropAir.h"
#include "Rendering/DrawElements.h"
#include "Widgets/SLeafWidget.h"

/** UAirStreaksWidget's drawing. */
class SIronveilAirStreaks : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SIronveilAirStreaks) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs)
	{
		SetCanTick(false);
	}

	void Set(const FIronveilAirStreaks& InStreaks)
	{
		if (Streaks.Lines.IsEmpty() && InStreaks.Lines.IsEmpty())
		{
			return;
		}
		Streaks = InStreaks;
		Invalidate(EInvalidateWidgetReason::Paint);
	}

	virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D::ZeroVector; }

	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& Culling, FSlateWindowElementList& Out,
		int32 Layer, const FWidgetStyle& Style, bool bParentEnabled) const override
	{
		const FVector2f Middle = FVector2f(Geometry.GetLocalSize()) * 0.5f;
		const FLinearColor Tint = Style.GetColorAndOpacityTint();
		for (const FIronveilAirStreaks::FLine& Line : Streaks.Lines)
		{
			TArray<FVector2f> Points;
			TArray<FLinearColor> Colors;
			for (int32 Point = 0; Point < UE_ARRAY_COUNT(Tapers); ++Point)
			{
				const FVector2f At = FMath::Lerp(Line.From, Line.To, static_cast<float>(Point) / (UE_ARRAY_COUNT(Tapers) - 1));
				Points.Add(Middle + FVector2f(At.X, -At.Y) * Middle.Y);
				Colors.Add(Air.CopyWithNewOpacity(Line.Strength * Tapers[Point]));
			}
			// One width for all, in screen pixels: so they go to the graphics chip together.
			FSlateDrawElement::MakeLines(Out, Layer, Geometry.ToPaintGeometry(), MoveTemp(Points), MoveTemp(Colors), ESlateDrawEffect::None, Tint, true, LineWidth * Geometry.Scale);
		}
		return Layer;
	}

private:
	/** Layout units: a little over 2 pixels on a 720-tall phone picture. */
	static constexpr float LineWidth = 3.4f;
	/** How much of a line's strength there is along it. */
	static constexpr float Tapers[] = { 0.f, 0.8f, 1.f, 0.8f, 0.f };
	/** Pale as the haze, not white: white lines are scratches on the lens. */
	const FLinearColor Air = FLinearColor(0.83f, 0.90f, 0.94f);

	FIronveilAirStreaks Streaks;
};

TSharedRef<SWidget> UAirStreaksWidget::RebuildWidget()
{
	Lines = SNew(SIronveilAirStreaks);
	return Lines.ToSharedRef();
}

void UAirStreaksWidget::ReleaseSlateResources(bool bReleaseChildren)
{
	Super::ReleaseSlateResources(bReleaseChildren);
	Lines.Reset();
}

void UAirStreaksWidget::Show(const FIronveilAirStreaks& Streaks)
{
	if (Lines)
	{
		Lines->Set(Streaks);
	}
}

#include "UI/LandingMarkWidget.h"

#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "Rendering/DrawElements.h"
#include "UI/IronveilUIStyle.h"
#include "Widgets/SLeafWidget.h"

#define LOCTEXT_NAMESPACE "LandingMarkWidget"

/** ULandingMarkWidget's drawing. */
class SIronveilLandingMark : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SIronveilLandingMark) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs)
	{
		SetCanTick(false);
		Font = IronveilUIStyle::GetFont(IronveilUIStyle::ETextStyle::Label);
		Font.Size = WordsFontSize;
		Font.OutlineSettings.OutlineSize = 1;
		Font.OutlineSettings.OutlineColor = IronveilUIStyle::HudEdgeColor;
	}

	void Set(const FIronveilLandingView& InView)
	{
		if (View.Strength <= 0.f && InView.Strength <= 0.f)
		{
			return;
		}
		if (InView.bPointer && (InView.Metres != View.Metres || Words.IsEmpty()))
		{
			Words = FText::Format(LOCTEXT("LandsAway", "Lands {0} m away"), InView.Metres).ToString();
			WordsSize = FVector2f(FSlateApplication::Get().GetRenderer()->GetFontMeasureService()->Measure(Words, Font));
		}
		View = InView;
		Invalidate(EInvalidateWidgetReason::Paint);
	}

	virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D::ZeroVector; }

	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& Culling, FSlateWindowElementList& Out,
		int32 Layer, const FWidgetStyle& Style, bool bParentEnabled) const override
	{
		if (View.Strength > 0.f)
		{
			const FLinearColor Tint = Style.GetColorAndOpacityTint() * FLinearColor(1.f, 1.f, 1.f, View.Strength);
			if (View.bPointer)
			{
				PaintPointer(Out, Layer, Geometry, Tint);
			}
			else
			{
				PaintRing(Out, Layer, Geometry, Tint);
			}
		}
		return Layer + 2;
	}

private:
	/** Layout units: 3 to 4 pixels on a 720-tall phone picture, with a dark edge of one more. */
	static constexpr float LineWidth = 5.f;
	static constexpr float LineEdge = 2.f;
	static constexpr float PointerRadius = 32.f;
	static constexpr int32 PointerPoints = 24;
	/** The arrow outside the pointer's ring: how far out its tip is, and its half width. */
	static constexpr float ArrowTip = 60.f;
	static constexpr float ArrowFoot = 43.f;
	static constexpr float ArrowHalf = 18.f;
	static constexpr float WordsFontSize = 26.f;
	static constexpr float WordsGap = 6.f;
	/** Beside the ring they stand to its right, unless it is farther right than this share of the screen, by the button. */
	static constexpr float WordsRightUntil = 0.62f;

	void Line(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geometry, const TArray<FVector2f>& Points, const FLinearColor& Tint) const
	{
		if (Points.Num() < 2)
		{
			return;
		}
		// Thickness is in screen pixels.
		FSlateDrawElement::MakeLines(Out, Layer, Geometry.ToPaintGeometry(), Points, ESlateDrawEffect::None, Tint * FLinearColor(0.f, 0.f, 0.f, 0.5f), true, (LineWidth + 2.f * LineEdge) * Geometry.Scale);
		FSlateDrawElement::MakeLines(Out, Layer + 1, Geometry.ToPaintGeometry(), Points, ESlateDrawEffect::None, Tint * (View.bAtBorder ? IronveilUIStyle::CriticalColor : IronveilUIStyle::AccentColor), true, LineWidth * Geometry.Scale);
	}

	void PaintRing(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geometry, const FLinearColor& Tint) const
	{
		const FVector2f Size(Geometry.GetLocalSize());
		TArray<FVector2f> Run;
		for (int32 Index = 0; Index < View.Ring.Num(); ++Index)
		{
			if (View.Behind[Index])
			{
				Line(Out, Layer, Geometry, Run, Tint);
				Run.Reset();
			}
			else
			{
				Run.Add(View.Ring[Index] * Size);
			}
		}
		Line(Out, Layer, Geometry, Run, Tint);
	}

	void PaintPointer(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geometry, const FLinearColor& Tint) const
	{
		const FVector2f Middle = View.PointerAt * FVector2f(Geometry.GetLocalSize());
		TArray<FVector2f> Points;
		Points.Reserve(PointerPoints + 1);
		for (int32 Index = 0; Index <= PointerPoints; ++Index)
		{
			const float Angle = UE_TWO_PI * Index / PointerPoints;
			Points.Add(Middle + FVector2f(FMath::Cos(Angle), FMath::Sin(Angle)) * PointerRadius);
		}
		Line(Out, Layer, Geometry, Points, Tint);
		const FVector2f Along = View.PointerWay;
		const FVector2f Across(-Along.Y, Along.X);
		Line(Out, Layer, Geometry, { Middle + Along * ArrowFoot + Across * ArrowHalf, Middle + Along * ArrowTip, Middle + Along * ArrowFoot - Across * ArrowHalf }, Tint);
		// How far, under the ring; with the arrow there, beside it: over it they lay on the player's own boots.
		const bool bBeside = Along.Y > 0.3f;
		const float Beside = View.PointerAt.X > WordsRightUntil ? -PointerRadius - WordsGap - WordsSize.X : PointerRadius + WordsGap;
		const FVector2f WordsAt = bBeside ? FVector2f(Beside, -WordsSize.Y * 0.5f) : FVector2f(-WordsSize.X * 0.5f, PointerRadius + WordsGap);
		FSlateFontInfo Faded = Font;
		Faded.OutlineSettings.OutlineColor.A *= Tint.A;
		FSlateDrawElement::MakeText(Out, Layer + 1, Geometry.ToPaintGeometry(WordsSize, FSlateLayoutTransform(Middle + WordsAt)), Words, Faded,
			ESlateDrawEffect::None, Tint * IronveilUIStyle::TextColor);
	}

	FIronveilLandingView View;
	FSlateFontInfo Font;
	FString Words;
	FVector2f WordsSize = FVector2f::ZeroVector;
};

TSharedRef<SWidget> ULandingMarkWidget::RebuildWidget()
{
	Mark = SNew(SIronveilLandingMark);
	return Mark.ToSharedRef();
}

void ULandingMarkWidget::ReleaseSlateResources(bool bReleaseChildren)
{
	Super::ReleaseSlateResources(bReleaseChildren);
	Mark.Reset();
}

void ULandingMarkWidget::Show(const FIronveilLandingView& View)
{
	if (Mark)
	{
		Mark->Set(View);
	}
}

#undef LOCTEXT_NAMESPACE

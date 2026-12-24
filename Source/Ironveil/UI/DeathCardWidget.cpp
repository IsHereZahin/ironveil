#include "UI/DeathCardWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Overlay.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "UI/IronveilUIMotion.h"
#include "UI/IronveilUIResources.h"
#include "UI/IronveilUIStyle.h"

#define LOCTEXT_NAMESPACE "IronveilDeathCard"

// A named namespace: the module builds in unity mode, where other files keep helpers of the same names.
namespace IronveilDeathCardDetail
{
	constexpr float IntroSeconds = 0.25f;
	constexpr float HoldSeconds = 5.f;
	constexpr float FadeSeconds = 0.4f;
	constexpr float Lifetime = IntroSeconds + HoldSeconds + FadeSeconds;
	/** It drops in from a little higher and a little smaller, out from under the compass. */
	constexpr float IntroDrop = 10.f;
	constexpr float IntroScale = 0.92f;
	/** The weapon's silhouette is short in its square glyph, so its line need not be as tall as the glyph. */
	constexpr float CauseGlyphSize = 42.f;
	constexpr float CauseGlyphOverhang = -14.f;
	/** Anything but a weapon fills its glyph, so it stands no taller than the words beside it. */
	constexpr float CauseMarkGlyphSize = 20.f;

	/** The parts with a dot between them. */
	FText JoinParts(const TArray<FText>& Parts)
	{
		return FText::Join(LOCTEXT("PartsSeparator", "  ·  "), Parts);
	}
}

void UDeathCardWidget::Setup()
{
	using namespace IronveilDeathCardDetail;
	using namespace IronveilUIStyle;

	UVerticalBox* Column = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	const auto AddLine = [Column](UWidget* Line, float Gap)
	{
		UVerticalBoxSlot* LineSlot = Column->AddChildToVerticalBox(Line);
		LineSlot->SetHorizontalAlignment(HAlign_Center);
		LineSlot->SetPadding(FMargin(0.f, Gap, 0.f, 0.f));
	};
	const auto AddToRow = [](UHorizontalBox* Row, UWidget* Child, const FMargin& ChildPadding)
	{
		UHorizontalBoxSlot* ChildSlot = Row->AddChildToHorizontalBox(Child);
		ChildSlot->SetVerticalAlignment(VAlign_Center);
		ChildSlot->SetPadding(ChildPadding);
	};

	UHorizontalBox* Header = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	AddToRow(Header, MakeHudIcon(WidgetTree, IronveilIcons::Kill, 20.f, DangerColor), FMargin(0.f, 0.f, 9.f, 0.f));
	// The words in ink: small red letters are lost on a blue sky, and the mark beside them is red already.
	HeaderText = MakeHudText(WidgetTree, FText::GetEmpty(), ETextStyle::Label);
	AddToRow(Header, HeaderText, FMargin(0.f));
	AddLine(Header, 0.f);
	NameText = MakeHudText(WidgetTree, FText::GetEmpty(), ETextStyle::Title);
	AddLine(NameText, -2.f);

	UHorizontalBox* Cause = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	CauseIcon = MakeHudIcon(WidgetTree, IronveilIcons::Kill, CauseGlyphSize);
	AddToRow(Cause, CauseIcon, FMargin(0.f, CauseGlyphOverhang, 12.f, CauseGlyphOverhang));
	CauseRow = Cause;
	CauseText = MakeHudText(WidgetTree, FText::GetEmpty(), ETextStyle::Label);
	AddToRow(Cause, CauseText, FMargin(0.f));
	AddLine(Cause, 6.f);
	FinishText = MakeHudText(WidgetTree, FText::GetEmpty(), ETextStyle::Label);
	AddLine(FinishText, 10.f);

	Column->SetRenderTransformPivot(FVector2D(0.5f, 0.f));
	Body = Column;
	// On the kill callout's plate: the words often stand on white cloud.
	WidgetTree->RootWidget = MakeStrip(WidgetTree, Column, FMargin(28.f, 20.f, 28.f, 25.f), 0.6f);
	SetVisibility(ESlateVisibility::Collapsed);
}

void UDeathCardWidget::Show(const FIronveilDeathCardView& View)
{
	using namespace IronveilDeathCardDetail;
	using namespace IronveilUIStyle;

	HeaderText->SetText(View.bHasEliminator ? LOCTEXT("EliminatedBy", "Eliminated by") : LOCTEXT("Eliminated", "Eliminated"));
	NameText->SetText(View.Headline);
	bPlacementLeads = !View.bHasEliminator;
	HeadlineWithoutPlace = View.Headline;
	const TCHAR CauseGlyph = View.CauseGlyph ? View.CauseGlyph : IronveilIcons::Kill;
	const bool bWeapon = IronveilIcons::IsWeapon(CauseGlyph);
	CauseIcon->SetText(UIronveilUIResources::GetIconText(CauseGlyph));
	FSlateFontInfo CauseFont = CauseIcon->GetFont();
	CauseFont.Size = bWeapon ? CauseGlyphSize : CauseMarkGlyphSize;
	CauseIcon->SetFont(CauseFont);
	if (UHorizontalBoxSlot* CauseIconSlot = Cast<UHorizontalBoxSlot>(CauseIcon->Slot))
	{
		const float Overhang = bWeapon ? CauseGlyphOverhang : 0.f;
		CauseIconSlot->SetPadding(FMargin(0.f, Overhang, 12.f, Overhang));
	}
	TArray<FText> Parts;
	Parts.Add(View.CauseName);
	if (View.DistanceMetres >= 0)
	{
		Parts.Add(FText::Format(LOCTEXT("Metres", "{0} m"), View.DistanceMetres));
	}
	if (View.bHasEliminator && View.bHeadshot)
	{
		Parts.Add(LOCTEXT("Headshot", "Headshot"));
	}
	Parts.RemoveAll([](const FText& Part) { return Part.IsEmpty(); });
	CauseText->SetText(IronveilDeathCardDetail::JoinParts(Parts));
	CauseRow->SetVisibility(Parts.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	SurvivedSeconds = View.SurvivedSeconds;

	ShownPlacement = INDEX_NONE;
	ShownPlacementOf = INDEX_NONE;
	Elapsed = 0.f;
	bShowing = true;
	SetRenderOpacity(0.f);
	SetVisibility(ESlateVisibility::HitTestInvisible);
}

void UDeathCardWidget::Advance(float DeltaSeconds, int32 Placement, int32 PlacementOf)
{
	using namespace IronveilDeathCardDetail;
	if (!bShowing)
	{
		return;
	}
	Elapsed += DeltaSeconds;
	if (Elapsed >= Lifetime)
	{
		bShowing = false;
		SetVisibility(ESlateVisibility::Collapsed);
		return;
	}
	const float Intro = FMath::Clamp(Elapsed / IntroSeconds, 0.f, 1.f);
	const float Fade = FMath::Clamp((Lifetime - Elapsed) / FadeSeconds, 0.f, 1.f);
	SetRenderOpacity(IronveilUIMotion::EaseOutCubic(Intro) * Fade);
	if (Body)
	{
		Body->SetRenderScale(FVector2D(FMath::Lerp(IntroScale, 1.f, IronveilUIMotion::EaseOutBack(Intro))));
		Body->SetRenderTranslation(FVector2D(0.f, -IntroDrop * (1.f - IronveilUIMotion::EaseOutCubic(Intro))));
	}
	ShowPlacement(Placement, PlacementOf);
}

void UDeathCardWidget::ShowPlacement(int32 Placement, int32 PlacementOf)
{
	// Only on a change: the placement can replicate a moment after the death report, and text is not reset per frame.
	if (Placement == ShownPlacement && PlacementOf == ShownPlacementOf)
	{
		return;
	}
	ShownPlacement = Placement;
	ShownPlacementOf = PlacementOf;
	if (bPlacementLeads)
	{
		// "Eliminated" over "You're Out" said one thing twice; the place is news.
		NameText->SetText(Placement <= 0 ? HeadlineWithoutPlace
			: PlacementOf > 0 ? FText::Format(LOCTEXT("HeadlinePlaceOf", "#{0} of {1}"), Placement, PlacementOf)
			: FText::Format(LOCTEXT("HeadlinePlace", "#{0}"), Placement));
	}
	TArray<FText> Parts;
	if (Placement > 0 && !bPlacementLeads)
	{
		Parts.Add(PlacementOf > 0 ? FText::Format(LOCTEXT("PlacedOf", "Placed #{0} of {1}"), Placement, PlacementOf)
			: FText::Format(LOCTEXT("Placed", "Placed #{0}"), Placement));
	}
	Parts.Add(FText::Format(LOCTEXT("Survived", "Survived {0}"), IronveilUIStyle::FormatClock(SurvivedSeconds)));
	FinishText->SetText(IronveilDeathCardDetail::JoinParts(Parts));
}

#undef LOCTEXT_NAMESPACE

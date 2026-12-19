#include "UI/DeathCardWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/SizeBox.h"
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
	constexpr float CardWidth = 680.f;
	constexpr float EdgeWidth = 3.f;
	constexpr float CellDividerHeight = 44.f;
	constexpr float IntroSeconds = 0.25f;
	constexpr float HoldSeconds = 5.f;
	constexpr float FadeSeconds = 0.4f;
	constexpr float Lifetime = IntroSeconds + HoldSeconds + FadeSeconds;
	/** It drops in from a little higher and a little smaller, out from under the compass. */
	constexpr float IntroDrop = 10.f;
	constexpr float IntroScale = 0.92f;
	const FLinearColor RuleColor(1.f, 1.f, 1.f, 0.1f);

	USizeBox* MakeBox(UWidgetTree* Tree, UWidget* Child, const FVector2D& BoxSize)
	{
		USizeBox* Box = Tree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
		if (BoxSize.X > 0.f)
		{
			Box->SetWidthOverride(BoxSize.X);
		}
		if (BoxSize.Y > 0.f)
		{
			Box->SetHeightOverride(BoxSize.Y);
		}
		Box->AddChild(Child);
		return Box;
	}

	UHorizontalBoxSlot* AddToRow(UHorizontalBox* Row, UWidget* Child, const FMargin& ChildPadding = FMargin(0.f))
	{
		UHorizontalBoxSlot* ChildSlot = Row->AddChildToHorizontalBox(Child);
		ChildSlot->SetVerticalAlignment(VAlign_Center);
		ChildSlot->SetPadding(ChildPadding);
		return ChildSlot;
	}

	/** Dark text on the amber chip needs no drop shadow. */
	UTextBlock* Unshadowed(UTextBlock* Text)
	{
		Text->SetShadowColorAndOpacity(FLinearColor::Transparent);
		return Text;
	}
}

void UDeathCardWidget::Setup()
{
	using namespace IronveilDeathCardDetail;
	using namespace IronveilUIStyle;

	UBorder* Card = MakePanel(WidgetTree, EPanelStyle::Card);
	Card->SetPadding(FMargin(0.f));
	UHorizontalBox* Frame = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	Card->SetContent(Frame);
	// The spectate panel's accent edge, in the colour of a death.
	Frame->AddChildToHorizontalBox(MakeBox(WidgetTree, MakeFill(WidgetTree, DangerColor), FVector2D(EdgeWidth, 0.f)))->SetVerticalAlignment(VAlign_Fill);
	UVerticalBox* Column = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	UHorizontalBoxSlot* ColumnSlot = Frame->AddChildToHorizontalBox(Column);
	ColumnSlot->SetPadding(FMargin(20.f, 12.f, 22.f, 14.f));
	ColumnSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));

	// Header: what happened, in red, and where the player finished.
	UHorizontalBox* Header = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	AddToRow(Header, MakeIcon(WidgetTree, IronveilIcons::Kill, 16.f, DangerColor), FMargin(0.f, 0.f, 8.f, 0.f));
	HeaderText = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Caption, DangerColor);
	AddToRow(Header, HeaderText)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	UHorizontalBox* Placement = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	AddToRow(Placement, MakeText(WidgetTree, LOCTEXT("Placed", "Placed"), ETextStyle::Caption, MutedTextColor), FMargin(0.f, 0.f, 8.f, 0.f));
	PlacementText = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::NumberSmall);
	AddToRow(Placement, PlacementText);
	PlacementOfText = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Caption, MutedTextColor);
	AddToRow(Placement, PlacementOfText, FMargin(6.f, 0.f, 0.f, 0.f));
	AddToRow(Header, Placement);
	PlacementGroup = Placement;
	Column->AddChildToVerticalBox(Header);

	// The eliminator's name, the one large word, and a chip when the blow was to the head.
	UHorizontalBox* NameRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	NameText = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Title);
	AddToRow(NameRow, NameText);
	UBorder* Chip = MakeFill(WidgetTree, AccentColor);
	Chip->SetPadding(FMargin(8.f, 2.f));
	UHorizontalBox* ChipRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	AddToRow(ChipRow, Unshadowed(MakeIcon(WidgetTree, IronveilIcons::Headshot, 14.f, OnAccentColor)), FMargin(0.f, 0.f, 6.f, 0.f));
	AddToRow(ChipRow, Unshadowed(MakeText(WidgetTree, LOCTEXT("Headshot", "Headshot"), ETextStyle::Caption, OnAccentColor)));
	Chip->SetContent(ChipRow);
	AddToRow(NameRow, Chip, FMargin(14.f, 0.f, 0.f, 0.f));
	HeadshotChip = Chip;
	Column->AddChildToVerticalBox(NameRow)->SetPadding(FMargin(0.f, 2.f, 0.f, 0.f));

	UVerticalBoxSlot* RuleSlot = Column->AddChildToVerticalBox(MakeBox(WidgetTree, MakeFill(WidgetTree, RuleColor), FVector2D(0.f, 1.f)));
	RuleSlot->SetPadding(FMargin(0.f, 10.f));
	RuleSlot->SetHorizontalAlignment(HAlign_Fill);

	// What did it, from how far, after how long: a caption over each value, one size for every value.
	UHorizontalBox* CauseValue = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	CauseIcon = MakeIcon(WidgetTree, IronveilIcons::Kill, 34.f, TextColor);
	AddToRow(CauseValue, CauseIcon, FMargin(0.f, 0.f, 10.f, 0.f));
	CauseText = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::NumberSmall);
	// A long name ends in an ellipsis inside its cell rather than running under the next one.
	CauseText->SetTextOverflowPolicy(ETextOverflowPolicy::Ellipsis);
	AddToRow(CauseValue, CauseText)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	UHorizontalBox* DistanceValue = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	DistanceText = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::NumberSmall);
	AddToRow(DistanceValue, DistanceText);
	// Label, not Caption: Caption would set the unit in capitals.
	UTextBlock* Unit = MakeText(WidgetTree, LOCTEXT("Metres", "m"), ETextStyle::Label, MutedTextColor);
	AddToRow(DistanceValue, Unit, FMargin(4.f, 0.f, 0.f, 0.f));
	DistanceUnit = Unit;
	SurvivedText = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::NumberSmall);

	UHorizontalBox* Cells = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	auto AddCell = [this, Cells](UWidget* Cell, float Weight, bool bDivider)
	{
		if (bDivider)
		{
			IronveilDeathCardDetail::AddToRow(Cells, IronveilDeathCardDetail::MakeBox(WidgetTree, IronveilUIStyle::MakeFill(WidgetTree, IronveilDeathCardDetail::RuleColor),
				FVector2D(1.f, IronveilDeathCardDetail::CellDividerHeight)), FMargin(18.f, 0.f));
		}
		FSlateChildSize CellSize(ESlateSizeRule::Fill);
		CellSize.Value = Weight;
		IronveilDeathCardDetail::AddToRow(Cells, Cell)->SetSize(CellSize);
	};
	UTextBlock* NewCauseCaption = nullptr;
	AddCell(BuildCell(0, FText::GetEmpty(), CauseValue, &NewCauseCaption), 1.5f, false);
	CauseCaption = NewCauseCaption;
	AddCell(BuildCell(IronveilIcons::Distance, LOCTEXT("Distance", "Distance"), DistanceValue), 1.f, true);
	AddCell(BuildCell(IronveilIcons::Timer, LOCTEXT("Survived", "Survived"), SurvivedText), 1.f, true);
	Column->AddChildToVerticalBox(Cells);

	USizeBox* Width = MakeBox(WidgetTree, Card, FVector2D(CardWidth, 0.f));
	Width->SetRenderTransformPivot(FVector2D(0.5f, 0.f));
	Body = Width;
	WidgetTree->RootWidget = Width;
	SetVisibility(ESlateVisibility::Collapsed);
}

UWidget* UDeathCardWidget::BuildCell(TCHAR CaptionIcon, const FText& Caption, UWidget* Value, UTextBlock** OutCaption)
{
	using namespace IronveilDeathCardDetail;
	using namespace IronveilUIStyle;

	UVerticalBox* Cell = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	UHorizontalBox* CaptionRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	if (CaptionIcon != 0)
	{
		AddToRow(CaptionRow, MakeIcon(WidgetTree, CaptionIcon, 16.f, MutedTextColor), FMargin(0.f, 0.f, 6.f, 0.f));
	}
	UTextBlock* CaptionText = MakeText(WidgetTree, Caption, ETextStyle::Caption, MutedTextColor);
	AddToRow(CaptionRow, CaptionText);
	Cell->AddChildToVerticalBox(CaptionRow);
	Cell->AddChildToVerticalBox(Value)->SetPadding(FMargin(0.f, 2.f, 0.f, 0.f));
	if (OutCaption)
	{
		*OutCaption = CaptionText;
	}
	return Cell;
}

void UDeathCardWidget::Show(const FIronveilDeathCardView& View)
{
	using namespace IronveilUIStyle;

	HeaderText->SetText(View.bHasEliminator ? LOCTEXT("EliminatedBy", "Eliminated by") : LOCTEXT("Eliminated", "Eliminated"));
	NameText->SetText(View.Headline);
	HeadshotChip->SetVisibility(View.bHasEliminator && View.bHeadshot ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	CauseCaption->SetText(View.bWeapon ? LOCTEXT("Weapon", "Weapon") : LOCTEXT("Cause", "Cause"));
	CauseIcon->SetText(UIronveilUIResources::GetIconText(View.CauseGlyph ? View.CauseGlyph : IronveilIcons::Kill));
	CauseText->SetText(View.CauseName);
	const bool bMeasured = View.DistanceMetres >= 0;
	DistanceText->SetText(bMeasured ? FText::AsNumber(View.DistanceMetres) : FText::FromString(TEXT("-")));
	DistanceText->SetColorAndOpacity(FSlateColor(bMeasured ? TextColor : MutedTextColor));
	DistanceUnit->SetVisibility(bMeasured ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	SurvivedText->SetText(FormatClock(View.SurvivedSeconds));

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
	PlacementGroup->SetVisibility(Placement > 0 ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	PlacementText->SetText(FText::Format(LOCTEXT("PlacementValue", "#{0}"), Placement));
	PlacementOfText->SetText(PlacementOf > 0 ? FText::Format(LOCTEXT("PlacementOf", "of {0}"), PlacementOf) : FText::GetEmpty());
}

#undef LOCTEXT_NAMESPACE

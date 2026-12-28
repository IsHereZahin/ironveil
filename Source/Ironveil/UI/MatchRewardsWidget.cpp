#include "UI/MatchRewardsWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/ProgressBar.h"
#include "Components/SizeBox.h"
#include "Components/Spacer.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "UI/IronveilUIMotion.h"
#include "UI/IronveilUIResources.h"
#include "UI/IronveilUIStyle.h"

#define LOCTEXT_NAMESPACE "IronveilMatchRewards"

// A named namespace: the module builds in unity mode, where other files keep helpers of the same names.
namespace IronveilMatchRewardsDetail
{
	const FMargin PanelInset(24.f, 18.f, 24.f, 18.f);
	constexpr float LineHeight = 44.f;
	constexpr float BadgeSide = 56.f;
	constexpr float LevelBarHeight = 6.f;
	// "Experience" and its total stand on one baseline. Every face of ours has it 1000/1200 down a line of text, and a point
	// is 4/3 units, so it lies 4/3 of the size under the line's top.
	constexpr float BaselinePerPoint = 4.f / 3.f;
	constexpr float HeaderBaseline = 51.f;
	// The reveal, after the results' own entrance: the lines one by one, the total counting up, then the level bar.
	constexpr float LinesStart = 0.25f;
	constexpr float LineStep = 0.07f;
	constexpr float LineFadeTime = 0.2f;
	constexpr float LineSlide = 12.f;
	constexpr float TotalStart = 0.5f;
	constexpr float TotalTime = 0.6f;
	constexpr float BarStart = 0.9f;
	constexpr float BarTime = 1.2f;
	constexpr float LevelUpPopTime = 0.3f;
	constexpr float RevealEnd = BarStart + BarTime + LevelUpPopTime;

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

	FText Signed(int32 Value)
	{
		return FText::Format(LOCTEXT("Signed", "+{0}"), FText::AsNumber(Value));
	}

	/** 0 before Start, 1 after Start + Duration, linear between. */
	float RevealPhase(float Time, float Start, float Duration)
	{
		return FMath::Clamp((Time - Start) / Duration, 0.f, 1.f);
	}
}

void UMatchRewardsWidget::Setup(float MinHeight, float PanelGap)
{
	using namespace IronveilMatchRewardsDetail;
	using namespace IronveilUIStyle;

	// Two grounds of one height, side by side: what the match earned, and where that leaves the player.
	UHorizontalBox* Page = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	const auto AddPanel = [this, Page](UWidget* Content, float Gap)
	{
		UBorder* Ground = MakePanel(WidgetTree, EPanelStyle::Card);
		Ground->SetPadding(PanelInset);
		Ground->SetContent(Content);
		UHorizontalBoxSlot* GroundSlot = Page->AddChildToHorizontalBox(Ground);
		GroundSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		GroundSlot->SetVerticalAlignment(VAlign_Fill);
		GroundSlot->SetPadding(FMargin(Gap, 0.f, 0.f, 0.f));
	};
	AddPanel(BuildEarnedColumn(), 0.f);
	AddPanel(BuildProgressColumn(), PanelGap);

	// A least height, not a fixed one: a day's operations finished in one match add lines.
	USizeBox* PageBox = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
	PageBox->SetMinDesiredHeight(MinHeight);
	PageBox->AddChild(Page);
	WidgetTree->RootWidget = PageBox;
	SetVisibility(ESlateVisibility::HitTestInvisible);
}

UWidget* UMatchRewardsWidget::BuildEarnedColumn()
{
	using namespace IronveilMatchRewardsDetail;
	using namespace IronveilUIStyle;

	UVerticalBox* Column = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	UHorizontalBox* Header = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	const auto AddToHeader = [Header](UTextBlock* Words)
	{
		UHorizontalBoxSlot* WordsSlot = AddToRow(Header, Words, FMargin(0.f, HeaderBaseline - Words->GetFont().Size * BaselinePerPoint, 0.f, 0.f));
		WordsSlot->SetVerticalAlignment(VAlign_Top);
		return WordsSlot;
	};
	AddToHeader(MakeText(WidgetTree, LOCTEXT("Experience", "Experience"), ETextStyle::Heading))->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	TotalText = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Number);
	AddToHeader(TotalText);
	Column->AddChildToVerticalBox(MakeBox(WidgetTree, Header, FVector2D(0.f, BadgeSide)))->SetPadding(FMargin(0.f, 0.f, 0.f, 12.f));
	LineList = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	Column->AddChildToVerticalBox(LineList);
	return Column;
}

UWidget* UMatchRewardsWidget::BuildLine(const FIronveilRewardLine& Line)
{
	using namespace IronveilMatchRewardsDetail;
	using namespace IronveilUIStyle;

	UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	AddToRow(Row, MakeText(WidgetTree, Line.Label, ETextStyle::Label));
	AddToRow(Row, MakeText(WidgetTree, Line.Detail, ETextStyle::Caption, MutedTextColor), FMargin(12.f, 0.f, 0.f, 0.f))->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	UTextBlock* Value = MakeText(WidgetTree, Signed(Line.XP), ETextStyle::NumberSmall);
	Value->SetJustification(ETextJustify::Right);
	AddToRow(Row, Value);
	return MakeBox(WidgetTree, Row, FVector2D(0.f, LineHeight));
}

UWidget* UMatchRewardsWidget::BuildProgressColumn()
{
	using namespace IronveilMatchRewardsDetail;
	using namespace IronveilUIStyle;

	UVerticalBox* Column = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());

	// The level in its box, as the lobby shows it beside the name, and the experience into it.
	UHorizontalBox* LevelRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	UBorder* Badge = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
	Badge->SetBrush(MakeFrameBrush(TextColor));
	Badge->SetPadding(FMargin(0.f));
	Badge->SetHorizontalAlignment(HAlign_Center);
	Badge->SetVerticalAlignment(VAlign_Center);
	LevelText = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::NumberSmall);
	Badge->SetContent(LevelText);
	Badge->SetRenderTransformPivot(FVector2D(0.5f));
	LevelBadge = Badge;
	AddToRow(LevelRow, MakeBox(WidgetTree, Badge, FVector2D(BadgeSide)));
	UVerticalBox* Words = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	UHorizontalBox* TitleRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	AddToRow(TitleRow, MakeText(WidgetTree, LOCTEXT("Level", "Level"), ETextStyle::Heading));
	UBorder* Chip = MakeFill(WidgetTree, AccentColor);
	Chip->SetPadding(FMargin(8.f, 2.f));
	UTextBlock* ChipText = MakeText(WidgetTree, LOCTEXT("LevelUp", "Level up"), ETextStyle::Caption, OnAccentColor);
	ChipText->SetShadowColorAndOpacity(FLinearColor::Transparent);
	Chip->SetContent(ChipText);
	Chip->SetRenderTransformPivot(FVector2D(0.f, 0.5f));
	AddToRow(TitleRow, Chip, FMargin(10.f, 0.f, 0.f, 0.f));
	LevelUpChip = Chip;
	Words->AddChildToVerticalBox(TitleRow);
	LevelXPText = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Label, MutedTextColor);
	Words->AddChildToVerticalBox(LevelXPText);
	AddToRow(LevelRow, Words, FMargin(14.f, 0.f, 0.f, 0.f));
	Column->AddChildToVerticalBox(LevelRow);

	LevelBar = WidgetTree->ConstructWidget<UProgressBar>(UProgressBar::StaticClass());
	StyleProgressBar(LevelBar);
	LevelBar->SetFillColorAndOpacity(AccentColor);
	Column->AddChildToVerticalBox(MakeBox(WidgetTree, LevelBar, FVector2D(0.f, LevelBarHeight)))->SetPadding(FMargin(0.f, 16.f, 0.f, 0.f));
	ToNextText = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Label, MutedTextColor);
	Column->AddChildToVerticalBox(ToNextText)->SetPadding(FMargin(0.f, 8.f, 0.f, 0.f));

	// The Iron stands at the card's foot, level with the last line of the card beside it, however tall that one is.
	USpacer* Room = WidgetTree->ConstructWidget<USpacer>(USpacer::StaticClass());
	Room->SetSize(FVector2D(1.f, 18.f));
	Column->AddChildToVerticalBox(Room)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	UBorder* Rule = MakeFill(WidgetTree, RuleColor);
	Column->AddChildToVerticalBox(MakeBox(WidgetTree, Rule, FVector2D(0.f, 1.f)))->SetPadding(FMargin(0.f, 0.f, 0.f, 10.f));
	UHorizontalBox* IronRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	AddToRow(IronRow, MakeIcon(WidgetTree, IronveilIcons::Iron, 26.f), FMargin(0.f, 0.f, 12.f, 0.f));
	IronText = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::NumberSmall);
	AddToRow(IronRow, IronText);
	AddToRow(IronRow, MakeText(WidgetTree, LOCTEXT("Iron", "Iron"), ETextStyle::Label), FMargin(8.f, 0.f, 0.f, 0.f))->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	IronBalanceText = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Label, MutedTextColor);
	AddToRow(IronRow, IronBalanceText);
	Column->AddChildToVerticalBox(MakeBox(WidgetTree, IronRow, FVector2D(0.f, LineHeight)));
	return Column;
}

void UMatchRewardsWidget::SetView(const FMatchRewardsView& View)
{
	Shown = View;
	RevealTime = 0.f;
	ShownLevel = 0;
	ShownXPValue = INDEX_NONE;
	LevelUpAt = -1.f;
	if (LineList)
	{
		LineList->ClearChildren();
		LineRows.Reset();
		for (const FIronveilRewardLine& Line : View.Lines)
		{
			// Only what earned something: a list of "+0" tells a player off for what they did not do.
			if (Line.XP <= 0)
			{
				continue;
			}
			UWidget* Row = BuildLine(Line);
			Row->SetRenderOpacity(0.f);
			LineList->AddChildToVerticalBox(Row);
			LineRows.Add(Row);
		}
	}
	if (IronText)
	{
		// As wide as its last figure from the start: the word after it must not be run into when a digit is added.
		IronText->SetText(IronveilMatchRewardsDetail::Signed(View.Iron));
		IronText->ForceLayoutPrepass();
		IronText->SetMinDesiredWidth(IronText->GetDesiredSize().X);
	}
	if (LevelUpChip)
	{
		// Hidden, not collapsed: its space stays, so nothing shifts when it pops.
		LevelUpChip->SetVisibility(ESlateVisibility::Hidden);
		LevelUpChip->SetRenderScale(FVector2D(1.f));
	}
	if (LevelBadge)
	{
		LevelBadge->SetRenderScale(FVector2D(1.f));
	}
	Advance(0.f);
}

void UMatchRewardsWidget::Advance(float DeltaSeconds)
{
	using namespace IronveilMatchRewardsDetail;
	// The reveal is done: no work per frame after it.
	if (!TotalText || RevealTime > RevealEnd)
	{
		return;
	}
	RevealTime += DeltaSeconds;

	for (int32 Index = 0; Index < LineRows.Num(); ++Index)
	{
		const float In = IronveilUIMotion::EaseOutCubic(RevealPhase(RevealTime, LinesStart + Index * LineStep, LineFadeTime));
		LineRows[Index]->SetRenderOpacity(In);
		LineRows[Index]->SetRenderTranslation(FVector2D(LineSlide * (1.f - In), 0.f));
	}

	const float Count = IronveilUIMotion::EaseOutCubic(RevealPhase(RevealTime, TotalStart, TotalTime));
	TotalText->SetText(Signed(FMath::RoundToInt(Shown.TotalXP * Count)));
	const int32 IronShown = FMath::RoundToInt(Shown.Iron * Count);
	IronText->SetText(Signed(IronShown));
	IronBalanceText->SetText(FText::Format(LOCTEXT("IronBalance", "Total {0}"), FText::AsNumber(Shown.IronBalance - Shown.Iron + IronShown)));

	const float Fill = IronveilUIMotion::EaseInOutSine(RevealPhase(RevealTime, BarStart, BarTime));
	ShowExperience(FMath::RoundToInt(FMath::Lerp(static_cast<float>(Shown.XPBefore), static_cast<float>(Shown.XPAfter), Fill)));
	if (LevelUpAt >= 0.f)
	{
		const float Pop = RevealPhase(RevealTime, LevelUpAt, LevelUpPopTime);
		LevelUpChip->SetRenderScale(FVector2D(FMath::Lerp(0.4f, 1.f, IronveilUIMotion::EaseOutBack(Pop))));
		LevelBadge->SetRenderScale(FVector2D(FMath::Lerp(1.25f, 1.f, IronveilUIMotion::EaseOutCubic(Pop))));
	}
}

void UMatchRewardsWidget::ShowExperience(int32 ShownXP)
{
	using namespace IronveilUIStyle;
	if (ShownXP == ShownXPValue)
	{
		return;
	}
	ShownXPValue = ShownXP;

	const FIronveilLevel Level = IronveilRewards::GetLevel(ShownXP);
	if (ShownLevel > 0 && Level.Level > ShownLevel)
	{
		LevelUpAt = RevealTime;
		LevelUpChip->SetVisibility(ESlateVisibility::HitTestInvisible);
	}
	ShownLevel = Level.Level;
	LevelText->SetText(FText::AsNumber(Level.Level));
	LevelXPText->SetText(FText::Format(LOCTEXT("LevelXP", "{0} / {1} XP"), FText::AsNumber(Level.XPInto), FText::AsNumber(Level.XPToNext)));
	LevelBar->SetPercent(Level.XPToNext > 0 ? static_cast<float>(Level.XPInto) / Level.XPToNext : 1.f);
	ToNextText->SetText(FText::Format(LOCTEXT("ToNextLevel", "{0} XP to level {1}"), FText::AsNumber(Level.XPToNext - Level.XPInto), FText::AsNumber(Level.Level + 1)));
}

#undef LOCTEXT_NAMESPACE

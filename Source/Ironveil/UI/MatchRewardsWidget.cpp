#include "UI/MatchRewardsWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/ProgressBar.h"
#include "Components/SizeBox.h"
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
	constexpr float PanelPaddingX = 22.f;
	constexpr float PanelPaddingY = 18.f;
	constexpr float EarnedWidth = 470.f;
	constexpr float ColumnGap = 24.f;
	constexpr float LineHeight = 30.f;
	constexpr float XPValueWidth = 72.f;
	constexpr float BadgeSide = 56.f;
	constexpr float LevelBarHeight = 10.f;
	// The reveal, after the results' own entrance: the lines one by one, the total counting up, then the level bar.
	constexpr float LinesStart = 0.55f;
	constexpr float LineStep = 0.07f;
	constexpr float LineFadeTime = 0.2f;
	constexpr float LineSlide = 12.f;
	constexpr float TotalStart = 0.9f;
	constexpr float TotalTime = 0.8f;
	constexpr float BarStart = 1.3f;
	constexpr float BarTime = 1.4f;
	constexpr float LevelUpPopTime = 0.3f;
	constexpr float RevealEnd = BarStart + BarTime + LevelUpPopTime;
	const FLinearColor RuleColor(1.f, 1.f, 1.f, 0.08f);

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

	void AddRule(UWidgetTree* Tree, UVerticalBox* Column, const FMargin& RulePadding)
	{
		UVerticalBoxSlot* RuleSlot = Column->AddChildToVerticalBox(MakeBox(Tree, IronveilUIStyle::MakeFill(Tree, RuleColor), FVector2D(0.f, 1.f)));
		RuleSlot->SetPadding(RulePadding);
		RuleSlot->SetHorizontalAlignment(HAlign_Fill);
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

void UMatchRewardsWidget::Setup(const FVector2D& PanelSize)
{
	using namespace IronveilMatchRewardsDetail;
	using namespace IronveilUIStyle;

	UBorder* Card = MakePanel(WidgetTree, EPanelStyle::Card);
	Card->SetPadding(FMargin(PanelPaddingX, PanelPaddingY));
	UHorizontalBox* Columns = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	Card->SetContent(Columns);
	UHorizontalBoxSlot* EarnedSlot = Columns->AddChildToHorizontalBox(MakeBox(WidgetTree, BuildEarnedColumn(), FVector2D(EarnedWidth, 0.f)));
	EarnedSlot->SetVerticalAlignment(VAlign_Top);
	UHorizontalBoxSlot* RuleSlot = Columns->AddChildToHorizontalBox(MakeBox(WidgetTree, MakeFill(WidgetTree, RuleColor), FVector2D(1.f, 0.f)));
	RuleSlot->SetPadding(FMargin(ColumnGap, 0.f));
	RuleSlot->SetVerticalAlignment(VAlign_Fill);
	const float ProgressWidth = PanelSize.X - 2.f * PanelPaddingX - EarnedWidth - 2.f * ColumnGap - 1.f;
	UHorizontalBoxSlot* ProgressSlot = Columns->AddChildToHorizontalBox(BuildProgressColumn(ProgressWidth));
	ProgressSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	ProgressSlot->SetVerticalAlignment(VAlign_Top);

	WidgetTree->RootWidget = MakeBox(WidgetTree, Card, PanelSize);
	SetVisibility(ESlateVisibility::HitTestInvisible);
}

UWidget* UMatchRewardsWidget::BuildEarnedColumn()
{
	using namespace IronveilMatchRewardsDetail;
	using namespace IronveilUIStyle;

	UVerticalBox* Column = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	// The headline number of the screen: the match's experience, large and amber.
	UHorizontalBox* Header = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	AddToRow(Header, MakeText(WidgetTree, LOCTEXT("Experience", "Experience"), ETextStyle::Caption, MutedTextColor))->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	TotalText = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Number, AccentColor);
	AddToRow(Header, TotalText);
	AddToRow(Header, MakeText(WidgetTree, LOCTEXT("XP", "XP"), ETextStyle::Caption, AccentColor), FMargin(6.f, 10.f, 0.f, 0.f));
	Column->AddChildToVerticalBox(Header);
	AddRule(WidgetTree, Column, FMargin(0.f, 6.f, 0.f, 4.f));
	LineList = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	Column->AddChildToVerticalBox(LineList);
	return Column;
}

UWidget* UMatchRewardsWidget::BuildLine(const FIronveilRewardLine& Line)
{
	using namespace IronveilMatchRewardsDetail;
	using namespace IronveilUIStyle;

	// A source that earned nothing keeps its line, muted, so the panel has the same shape every match.
	const FLinearColor LineColor = Line.XP > 0 ? TextColor : MutedTextColor;
	UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	AddToRow(Row, MakeText(WidgetTree, Line.Label, ETextStyle::Label, LineColor));
	AddToRow(Row, MakeText(WidgetTree, Line.Detail, ETextStyle::Caption, MutedTextColor), FMargin(12.f, 0.f, 0.f, 0.f))->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	UTextBlock* Value = MakeText(WidgetTree, Signed(Line.XP), ETextStyle::NumberSmall, LineColor);
	Value->SetJustification(ETextJustify::Right);
	AddToRow(Row, MakeBox(WidgetTree, Value, FVector2D(XPValueWidth, 0.f)));
	AddToRow(Row, MakeText(WidgetTree, LOCTEXT("XP", "XP"), ETextStyle::Caption, MutedTextColor), FMargin(6.f, 0.f, 0.f, 0.f));
	return MakeBox(WidgetTree, Row, FVector2D(0.f, LineHeight));
}

UWidget* UMatchRewardsWidget::BuildProgressColumn(float Width)
{
	using namespace IronveilMatchRewardsDetail;
	using namespace IronveilUIStyle;

	UVerticalBox* Column = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());

	// The level in an amber badge, as the lobby shows it beside the callsign, and the experience into it.
	UHorizontalBox* LevelRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	UOverlay* Badge = WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass());
	Badge->AddChildToOverlay(MakeBox(WidgetTree, MakeFill(WidgetTree, AccentColor), FVector2D(BadgeSide)));
	LevelText = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::NumberSmall, OnAccentColor);
	LevelText->SetShadowColorAndOpacity(FLinearColor::Transparent);
	UOverlaySlot* LevelSlot = Badge->AddChildToOverlay(LevelText);
	LevelSlot->SetHorizontalAlignment(HAlign_Center);
	LevelSlot->SetVerticalAlignment(VAlign_Center);
	Badge->SetRenderTransformPivot(FVector2D(0.5f));
	LevelBadge = Badge;
	AddToRow(LevelRow, Badge);
	UVerticalBox* Words = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	UHorizontalBox* TitleRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	AddToRow(TitleRow, MakeText(WidgetTree, LOCTEXT("Level", "Level"), ETextStyle::Caption, MutedTextColor));
	UBorder* Chip = MakeFill(WidgetTree, AccentColor);
	Chip->SetPadding(FMargin(8.f, 2.f));
	UTextBlock* ChipText = MakeText(WidgetTree, LOCTEXT("LevelUp", "Level up"), ETextStyle::Caption, OnAccentColor);
	ChipText->SetShadowColorAndOpacity(FLinearColor::Transparent);
	Chip->SetContent(ChipText);
	Chip->SetRenderTransformPivot(FVector2D(0.f, 0.5f));
	AddToRow(TitleRow, Chip, FMargin(10.f, 0.f, 0.f, 0.f));
	LevelUpChip = Chip;
	Words->AddChildToVerticalBox(TitleRow);
	UHorizontalBox* XPRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	LevelXPText = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::NumberSmall);
	AddToRow(XPRow, LevelXPText);
	LevelGoalText = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Caption, MutedTextColor);
	AddToRow(XPRow, LevelGoalText, FMargin(6.f, 4.f, 0.f, 0.f));
	Words->AddChildToVerticalBox(XPRow);
	AddToRow(LevelRow, Words, FMargin(14.f, 0.f, 0.f, 0.f));
	Column->AddChildToVerticalBox(LevelRow);

	LevelBar = WidgetTree->ConstructWidget<UProgressBar>(UProgressBar::StaticClass());
	StyleProgressBar(LevelBar);
	LevelBar->SetFillColorAndOpacity(AccentColor);
	Column->AddChildToVerticalBox(MakeBox(WidgetTree, LevelBar, FVector2D(Width, LevelBarHeight)))->SetPadding(FMargin(0.f, 14.f, 0.f, 0.f));
	ToNextText = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Caption, MutedTextColor);
	Column->AddChildToVerticalBox(ToNextText)->SetPadding(FMargin(0.f, 6.f, 0.f, 0.f));
	AddRule(WidgetTree, Column, FMargin(0.f, 16.f, 0.f, 14.f));

	// Iron and the Veil Pass side by side: what was earned, and what it adds up to.
	UHorizontalBox* Wallet = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	auto AddHolding = [this, Wallet](TCHAR Glyph, const FLinearColor& GlyphColor, const FText& Caption, UTextBlock*& OutValue, UTextBlock*& OutNote)
	{
		using namespace IronveilMatchRewardsDetail;
		using namespace IronveilUIStyle;
		UHorizontalBox* Holding = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
		AddToRow(Holding, MakeIcon(WidgetTree, Glyph, 30.f, GlyphColor), FMargin(0.f, 0.f, 10.f, 0.f));
		UVerticalBox* HoldingWords = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
		HoldingWords->AddChildToVerticalBox(MakeText(WidgetTree, Caption, ETextStyle::Caption, MutedTextColor));
		OutValue = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::NumberSmall);
		HoldingWords->AddChildToVerticalBox(OutValue);
		OutNote = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Caption, MutedTextColor);
		HoldingWords->AddChildToVerticalBox(OutNote);
		AddToRow(Holding, HoldingWords);
		AddToRow(Wallet, Holding)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	};
	UTextBlock* NewIron = nullptr;
	UTextBlock* NewIronBalance = nullptr;
	UTextBlock* NewPassTier = nullptr;
	UTextBlock* NewPassNote = nullptr;
	AddHolding(IronveilIcons::Iron, TextColor, LOCTEXT("Iron", "Iron"), NewIron, NewIronBalance);
	AddHolding(IronveilIcons::VeilPass, AccentColor, LOCTEXT("VeilPass", "Veil Pass"), NewPassTier, NewPassNote);
	IronText = NewIron;
	IronBalanceText = NewIronBalance;
	PassTierText = NewPassTier;
	PassNoteText = NewPassNote;
	Column->AddChildToVerticalBox(Wallet);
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
			UWidget* Row = BuildLine(Line);
			Row->SetRenderOpacity(0.f);
			LineList->AddChildToVerticalBox(Row);
			LineRows.Add(Row);
		}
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
	LevelXPText->SetText(FText::AsNumber(Level.XPInto));
	LevelGoalText->SetText(FText::Format(LOCTEXT("LevelGoal", "/ {0} XP"), FText::AsNumber(Level.XPToNext)));
	LevelBar->SetPercent(Level.XPToNext > 0 ? static_cast<float>(Level.XPInto) / Level.XPToNext : 1.f);
	ToNextText->SetText(FText::Format(LOCTEXT("ToNextLevel", "{0} XP to level {1}"), FText::AsNumber(Level.XPToNext - Level.XPInto), FText::AsNumber(Level.Level + 1)));

	const int32 Tier = IronveilRewards::GetPassTier(ShownXP);
	const int32 TiersGained = Tier - IronveilRewards::GetPassTier(Shown.XPBefore);
	const int32 ToNextTier = IronveilRewards::GetXPToNextPassTier(ShownXP);
	PassTierText->SetText(FText::Format(LOCTEXT("PassTier", "Tier {0}"), FText::AsNumber(Tier)));
	PassNoteText->SetText(TiersGained > 0 ? FText::Format(LOCTEXT("PassUp", "Up {0} {0}|plural(one=tier,other=tiers)"), TiersGained)
		: (ToNextTier > 0 ? FText::Format(LOCTEXT("PassNext", "Next in {0} XP"), FText::AsNumber(ToNextTier)) : LOCTEXT("PassTop", "Top tier")));
	PassNoteText->SetColorAndOpacity(FSlateColor(TiersGained > 0 ? AccentColor : MutedTextColor));
}

#undef LOCTEXT_NAMESPACE

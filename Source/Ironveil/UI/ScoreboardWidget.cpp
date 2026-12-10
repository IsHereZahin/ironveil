#include "UI/ScoreboardWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "UI/IronveilUIStyle.h"

#define LOCTEXT_NAMESPACE "IronveilScoreboard"

namespace
{
	constexpr float ScoreboardWidth = 720.f;
	constexpr float EliminationsColumnWidth = 110.f;
	constexpr float StatusColumnWidth = 130.f;
	constexpr float PingColumnWidth = 90.f;
	constexpr float TeamStripWidth = 5.f;
	constexpr float TeamStripHeight = 20.f;
	/** Ping is compared in steps this size, so normal jitter does not rebuild the rows every refresh. */
	constexpr int32 PingSignatureStepMs = 10;

	/** A fixed-width cell, so every row's columns line up. */
	USizeBox* MakeScoreboardCell(UWidgetTree* Tree, UWidget* Content, float Width)
	{
		USizeBox* Cell = Tree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
		Cell->SetWidthOverride(Width);
		Cell->AddChild(Content);
		return Cell;
	}

	FText GetScoreboardStatus(const FScoreboardRow& Row)
	{
		if (Row.Placement > 0)
		{
			return FText::Format(LOCTEXT("PlacementStatus", "#{0}"), Row.Placement);
		}
		if (Row.bAlive)
		{
			return LOCTEXT("AliveStatus", "Alive");
		}
		return Row.bEliminated ? LOCTEXT("EliminatedStatus", "Out") : LOCTEXT("WaitingStatus", "Waiting");
	}

	FText GetScoreboardPing(const FScoreboardRow& Row)
	{
		// No measured ping (a bot, or a player whose ping has not arrived yet): a dash, like an empty cell.
		return Row.PingMs >= 0 ? FText::Format(LOCTEXT("PingValue", "{0} ms"), Row.PingMs) : LOCTEXT("NoPing", "\u2013");
	}

	FString MakeScoreboardSignature(const FScoreboardView& View)
	{
		FString Signature = FString::Printf(TEXT("%s|%s|%s|%d"), *View.Title.ToString(), *View.Subtitle.ToString(), *View.Footer.ToString(), View.bLobby ? 1 : 0);
		for (const FScoreboardSection& Section : View.Sections)
		{
			Signature += FString::Printf(TEXT("#%s|%s|%s"), *Section.Heading.ToString(), *Section.Summary.ToString(), *Section.Color.ToString());
			for (const FScoreboardRow& Row : Section.Rows)
			{
				Signature += FString::Printf(TEXT(";%s|%d|%d|%d|%d%d%d"), *Row.Name, Row.Eliminations, Row.Placement,
					Row.PingMs / PingSignatureStepMs, Row.bAlive ? 1 : 0, Row.bEliminated ? 1 : 0, Row.bLocalPlayer ? 1 : 0);
			}
		}
		return Signature;
	}
}

void UScoreboardWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();

	if (!WidgetTree->RootWidget)
	{
		BuildDefaultLayout();
	}
}

void UScoreboardWidget::BuildDefaultLayout()
{
	using namespace IronveilUIStyle;

	USizeBox* Root = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("Root"));
	Root->SetWidthOverride(ScoreboardWidth);
	WidgetTree->RootWidget = Root;

	UBorder* Card = MakePanel(WidgetTree, EPanelStyle::Card);
	Card->SetPadding(FMargin(24.f, 18.f, 24.f, 20.f));
	Root->AddChild(Card);

	UVerticalBox* Column = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	Card->SetContent(Column);

	UHorizontalBox* TitleRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	UHorizontalBoxSlot* IconSlot = TitleRow->AddChildToHorizontalBox(MakeIcon(WidgetTree, IronveilIcons::Leaderboard, 26.f, AccentColor));
	IconSlot->SetVerticalAlignment(VAlign_Center);
	IconSlot->SetPadding(FMargin(0.f, 0.f, 12.f, 0.f));
	TitleText = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Heading);
	TitleRow->AddChildToHorizontalBox(TitleText)->SetVerticalAlignment(VAlign_Center);
	Column->AddChildToVerticalBox(TitleRow);

	SubtitleText = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Body, MutedTextColor);
	Column->AddChildToVerticalBox(SubtitleText)->SetPadding(FMargin(0.f, 2.f, 0.f, 0.f));

	RowList = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("RowList"));
	Column->AddChildToVerticalBox(RowList)->SetPadding(FMargin(0.f, 14.f, 0.f, 0.f));

	FooterText = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Label, MutedTextColor);
	Column->AddChildToVerticalBox(FooterText)->SetPadding(FMargin(0.f, 12.f, 0.f, 0.f));
}

void UScoreboardWidget::SetView(const FScoreboardView& View)
{
	const FString Signature = MakeScoreboardSignature(View);
	if (Signature == ShownSignature)
	{
		return;
	}
	ShownSignature = Signature;

	auto SetOptionalText = [](UTextBlock* Text, const FText& Value)
	{
		if (Text)
		{
			Text->SetText(Value);
			Text->SetVisibility(Value.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
		}
	};
	SetOptionalText(TitleText, View.Title);
	SetOptionalText(SubtitleText, View.Subtitle);
	SetOptionalText(FooterText, View.Footer);

	if (RowList)
	{
		RebuildRows(View);
	}
}

void UScoreboardWidget::RebuildRows(const FScoreboardView& View)
{
	RowList->ClearChildren();
	RowList->AddChildToVerticalBox(BuildColumnHeadings(View.bLobby))->SetPadding(FMargin(0.f, 0.f, 0.f, 4.f));

	for (const FScoreboardSection& Section : View.Sections)
	{
		if (!Section.Heading.IsEmpty())
		{
			RowList->AddChildToVerticalBox(BuildSectionHeading(Section))->SetPadding(FMargin(0.f, 10.f, 0.f, 4.f));
		}
		bool bShaded = false;
		for (const FScoreboardRow& Row : Section.Rows)
		{
			RowList->AddChildToVerticalBox(BuildRow(Row, Section.Color, View.bLobby, bShaded));
			bShaded = !bShaded;
		}
	}
}

UWidget* UScoreboardWidget::BuildColumnHeadings(bool bLobby)
{
	using namespace IronveilUIStyle;

	UHorizontalBox* Line = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	auto AddHeading = [this, Line](const FText& Caption, float Width)
	{
		UTextBlock* Heading = MakeText(WidgetTree, Caption, ETextStyle::Caption, MutedTextColor);
		if (Width > 0.f)
		{
			Heading->SetJustification(ETextJustify::Right);
			Line->AddChildToHorizontalBox(MakeScoreboardCell(WidgetTree, Heading, Width));
			return;
		}
		// The name column takes the free width; the strip and its gap come first in every row.
		UHorizontalBoxSlot* NameSlot = Line->AddChildToHorizontalBox(Heading);
		NameSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		NameSlot->SetPadding(FMargin(TeamStripWidth + 18.f, 0.f, 0.f, 0.f));
	};

	AddHeading(LOCTEXT("PlayerColumn", "Player"), 0.f);
	if (!bLobby)
	{
		AddHeading(LOCTEXT("EliminationsColumn", "Eliminations"), EliminationsColumnWidth);
		AddHeading(LOCTEXT("StatusColumn", "Status"), StatusColumnWidth);
	}
	AddHeading(LOCTEXT("PingColumn", "Ping"), PingColumnWidth);
	return Line;
}

UWidget* UScoreboardWidget::BuildSectionHeading(const FScoreboardSection& Section)
{
	using namespace IronveilUIStyle;

	UHorizontalBox* Line = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	UHorizontalBoxSlot* IconSlot = Line->AddChildToHorizontalBox(MakeIcon(WidgetTree, IronveilIcons::Flag, 18.f, Section.Color));
	IconSlot->SetVerticalAlignment(VAlign_Center);
	IconSlot->SetPadding(FMargin(2.f, 0.f, 10.f, 0.f));
	Line->AddChildToHorizontalBox(MakeText(WidgetTree, Section.Heading, ETextStyle::Label, Section.Color))->SetVerticalAlignment(VAlign_Center);
	UHorizontalBoxSlot* SummarySlot = Line->AddChildToHorizontalBox(MakeText(WidgetTree, Section.Summary, ETextStyle::Caption, MutedTextColor));
	SummarySlot->SetVerticalAlignment(VAlign_Center);
	SummarySlot->SetPadding(FMargin(12.f, 2.f, 0.f, 0.f));
	return Line;
}

UWidget* UScoreboardWidget::BuildRow(const FScoreboardRow& Row, const FLinearColor& TeamColor, bool bLobby, bool bShaded)
{
	using namespace IronveilUIStyle;

	// The local player's row is outlined in the accent colour; the others alternate a faint band for readability.
	UBorder* Band = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
	Band->SetBrush(Row.bLocalPlayer
		? MakeRoundedBrush(PanelRaisedColor, SmallCornerRadius, AccentColor, 1.5f)
		: MakeRoundedBrush(FLinearColor(1.f, 1.f, 1.f, bShaded ? 0.04f : 0.f), SmallCornerRadius));
	Band->SetPadding(FMargin(6.f, 4.f, 10.f, 4.f));
	UHorizontalBox* Line = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	Band->SetContent(Line);

	const float StripOpacity = Row.bEliminated ? 0.35f : 1.f;
	USizeBox* Strip = MakeScoreboardCell(WidgetTree, MakeFill(WidgetTree, FLinearColor(TeamColor.R, TeamColor.G, TeamColor.B, StripOpacity)), TeamStripWidth);
	Strip->SetHeightOverride(TeamStripHeight);
	UHorizontalBoxSlot* StripSlot = Line->AddChildToHorizontalBox(Strip);
	StripSlot->SetVerticalAlignment(VAlign_Center);
	StripSlot->SetPadding(FMargin(0.f, 0.f, 12.f, 0.f));

	const FLinearColor NameColor = Row.bLocalPlayer ? AccentColor : (Row.bEliminated ? MutedTextColor : TextColor);
	UHorizontalBoxSlot* NameSlot = Line->AddChildToHorizontalBox(MakeText(WidgetTree, FText::FromString(Row.Name), ETextStyle::Label, NameColor));
	NameSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	NameSlot->SetVerticalAlignment(VAlign_Center);

	auto AddValue = [this, Line](const FText& Value, const FLinearColor& Color, float Width)
	{
		UTextBlock* Text = MakeText(WidgetTree, Value, ETextStyle::Label, Color);
		Text->SetJustification(ETextJustify::Right);
		Line->AddChildToHorizontalBox(MakeScoreboardCell(WidgetTree, Text, Width))->SetVerticalAlignment(VAlign_Center);
	};
	if (!bLobby)
	{
		AddValue(FText::AsNumber(Row.Eliminations), Row.bEliminated ? MutedTextColor : TextColor, EliminationsColumnWidth);
		const FLinearColor StatusColor = Row.Placement == 1 ? AccentColor : (Row.bAlive ? HealthColor : MutedTextColor);
		AddValue(GetScoreboardStatus(Row), StatusColor, StatusColumnWidth);
	}
	AddValue(GetScoreboardPing(Row), MutedTextColor, PingColumnWidth);
	return Band;
}

#undef LOCTEXT_NAMESPACE

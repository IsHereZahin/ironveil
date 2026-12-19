#include "UI/MatchOverlayWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/CanvasPanel.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Image.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "UI/IronveilUIStyle.h"

#define LOCTEXT_NAMESPACE "IronveilMatchOverlay"

namespace
{
	constexpr float SpinnerDegreesPerSecond = 300.f;
	/** The band behind the menu and results: wider than any screen, so only its faded ends show at the sides. */
	constexpr float SheetBandWidth = 3200.f;
	constexpr float SheetPadding = 44.f;
	constexpr float SheetHairline = 2.f;

	// The results' grid: three stat cards stacked beside the Experience panel, the actions in a row under them.
	const FVector2D ResultsCardSize(300.f, 104.f);
	constexpr float ResultsGap = 16.f;
	constexpr float ResultsPanelWidth = 916.f;
	constexpr float ResultsButtonWidth = 250.f;
	constexpr float ResultsPrimaryButtonWidth = 300.f;

	/** A strip that is solid in the middle and fades out towards both ends. */
	UHorizontalBox* MakeFadedStrip(UWidgetTree* Tree, const FLinearColor& Color)
	{
		using namespace IronveilUIStyle;

		UHorizontalBox* Strip = Tree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
		for (int32 Part = 0; Part < 3; ++Part)
		{
			UWidget* Piece = Part == 1 ? static_cast<UWidget*>(MakeFill(Tree, Color))
				: static_cast<UWidget*>(MakeImage(Tree, EIronveilUITexture::HorizontalFade, FVector2D(256.f, 4.f), Color));
			if (Part == 0)
			{
				// The fade runs solid to clear from left to right; mirrored, the left end fades out instead.
				Piece->SetRenderTransformPivot(FVector2D(0.5f));
				Piece->SetRenderScale(FVector2D(-1.f, 1.f));
			}
			UHorizontalBoxSlot* PieceSlot = Strip->AddChildToHorizontalBox(Piece);
			PieceSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
			PieceSlot->SetVerticalAlignment(VAlign_Fill);
		}
		return Strip;
	}

	void SetShown(UWidget* Widget, bool bShown)
	{
		if (Widget)
		{
			Widget->SetVisibility(bShown ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
		}
	}

	/** Buttons must be Visible, not merely shown, to take clicks and touches. */
	void SetButtonShown(UWidget* Button, bool bShown)
	{
		if (Button)
		{
			Button->SetVisibility(bShown ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
		}
	}
}

void UMatchOverlayWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();

	if (!WidgetTree->RootWidget)
	{
		BuildDefaultLayout();
	}

	if (ResumeButton)
	{
		ResumeButton->OnClicked.AddDynamic(this, &ThisClass::HandleResumeClicked);
	}
	if (RestartButton)
	{
		RestartButton->OnClicked.AddDynamic(this, &ThisClass::HandleRestartClicked);
	}
	if (PlayAgainButton)
	{
		PlayAgainButton->OnClicked.AddDynamic(this, &ThisClass::HandleRestartClicked);
	}
	if (ResultsMainMenuButton)
	{
		ResultsMainMenuButton->OnClicked.AddDynamic(this, &ThisClass::HandleMainMenuClicked);
	}
	if (ResultsQuitButton)
	{
		ResultsQuitButton->OnClicked.AddDynamic(this, &ThisClass::HandleQuitClicked);
	}
	if (MainMenuButton)
	{
		MainMenuButton->OnClicked.AddDynamic(this, &ThisClass::HandleMainMenuClicked);
	}
	if (QuitButton)
	{
		QuitButton->OnClicked.AddDynamic(this, &ThisClass::HandleQuitClicked);
	}
	if (ScoreboardButton)
	{
		ScoreboardButton->OnClicked.AddDynamic(this, &ThisClass::HandleScoreboardClicked);
	}
	if (SummaryButton)
	{
		SummaryButton->OnClicked.AddDynamic(this, &ThisClass::HandleSummaryClicked);
	}
	if (SettingsButton)
	{
		SettingsButton->OnClicked.AddDynamic(this, &ThisClass::HandleSettingsClicked);
	}
	if (SettingsPanel)
	{
		SettingsPanel->OnChanged.AddUObject(this, &ThisClass::HandleSettingsChanged);
		SettingsPanel->OnDone.AddUObject(this, &ThisClass::HandleSettingsDone);
	}

	ApplyScreen(EScreen::None, EMatchOverlayMode::Hidden);
}

void UMatchOverlayWidget::BuildDefaultLayout()
{
	using namespace IronveilUIStyle;

	UCanvasPanel* Root = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("Root"));
	WidgetTree->RootWidget = Root;

	Backdrop = MakeFill(WidgetTree, BackdropColor);
	AddFullScreen(Root, Backdrop);
	AddFullScreen(Root, MakeImage(WidgetTree, EIronveilUITexture::RadialVignette, FVector2D(256.f), FLinearColor(0.f, 0.f, 0.f, 0.6f)));
	UCanvasPanel* Content = AddSafeCanvas(WidgetTree, Root);

	UVerticalBox* Column = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	// The menu and results sit on a dark band across the screen, edged with an accent hairline above and a faint one
	// below: a frame for the moment, where the bare column floated on the dimmed arena.
	UOverlay* SheetOverlay = WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass());
	USizeBox* BandBox = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
	BandBox->SetWidthOverride(SheetBandWidth);
	UVerticalBox* Band = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	BandBox->SetContent(Band);
	auto AddHairline = [this, Band](const FLinearColor& Color)
	{
		USizeBox* Line = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
		Line->SetHeightOverride(SheetHairline);
		Line->SetContent(MakeFadedStrip(WidgetTree, Color));
		Band->AddChildToVerticalBox(Line)->SetHorizontalAlignment(HAlign_Fill);
	};
	AddHairline(FLinearColor(AccentColor.R, AccentColor.G, AccentColor.B, 0.7f));
	UVerticalBoxSlot* BodySlot = Band->AddChildToVerticalBox(MakeFadedStrip(WidgetTree, FLinearColor(BackdropColor.R, BackdropColor.G, BackdropColor.B, 0.84f)));
	BodySlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	BodySlot->SetHorizontalAlignment(HAlign_Fill);
	AddHairline(FLinearColor(1.f, 1.f, 1.f, 0.12f));
	UOverlaySlot* BandSlot = SheetOverlay->AddChildToOverlay(BandBox);
	BandSlot->SetHorizontalAlignment(HAlign_Center);
	BandSlot->SetVerticalAlignment(VAlign_Fill);
	SheetBand = BandBox;
	UOverlaySlot* ColumnSlot = SheetOverlay->AddChildToOverlay(Column);
	ColumnSlot->SetHorizontalAlignment(HAlign_Center);
	ColumnSlot->SetVerticalAlignment(VAlign_Center);
	ColumnSlot->SetPadding(FMargin(0.f, SheetPadding));
	AddToCanvas(Content, SheetOverlay, FAnchors(0.5f), FVector2D(0.5f), FVector2D::ZeroVector);
	SheetOverlay->SetRenderTransformPivot(FVector2D(0.5f));
	Sheet = SheetOverlay;
	Column->SetRenderTransformPivot(FVector2D(0.5f));
	ContentColumn = Column;
	auto AddCentered = [Column](UWidget* Child, float TopPadding)
	{
		UVerticalBoxSlot* ChildSlot = Column->AddChildToVerticalBox(Child);
		ChildSlot->SetHorizontalAlignment(HAlign_Center);
		ChildSlot->SetPadding(FMargin(0.f, TopPadding, 0.f, 0.f));
	};

	// The title sits on a soft glow, coloured for victory or defeat.
	UOverlay* TitleStack = WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass());
	// Sized to the title so it does not push the layout apart; the render scale spreads the glow beyond it.
	TitleGlow = MakeImage(WidgetTree, EIronveilUITexture::Glow, FVector2D(460.f, 110.f), FLinearColor(1.f, 1.f, 1.f, 0.f));
	TitleGlow->SetRenderScale(FVector2D(1.8f, 2.2f));
	UOverlaySlot* GlowSlot = TitleStack->AddChildToOverlay(TitleGlow);
	GlowSlot->SetHorizontalAlignment(HAlign_Center);
	GlowSlot->SetVerticalAlignment(VAlign_Center);
	TitleText = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Title);
	TitleText->SetJustification(ETextJustify::Center);
	TitleText->SetRenderTransformPivot(FVector2D(0.5f));
	UOverlaySlot* TitleSlot = TitleStack->AddChildToOverlay(TitleText);
	TitleSlot->SetHorizontalAlignment(HAlign_Center);
	TitleSlot->SetVerticalAlignment(VAlign_Center);
	AddCentered(TitleStack, 0.f);

	Spinner = MakeImage(WidgetTree, EIronveilUITexture::SpinnerArc, FVector2D(72.f), AccentColor);
	AddCentered(Spinner, 18.f);

	SubtitleText = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Hero);
	SubtitleText->SetJustification(ETextJustify::Center);
	SubtitleText->SetRenderTransformPivot(FVector2D(0.5f));
	AddCentered(SubtitleText, 4.f);

	DetailText = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Body, MutedTextColor);
	DetailText->SetJustification(ETextJustify::Center);
	AddCentered(DetailText, 8.f);

	SummaryBody = BuildResultsSummary();
	AddCentered(SummaryBody, 28.f);

	// The lobby roster, and the results table behind the Scoreboard button.
	Roster = WidgetTree->ConstructWidget<UScoreboardWidget>(UScoreboardWidget::StaticClass(), TEXT("Roster"));
	AddCentered(Roster, 22.f);

	StatusText = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Label, AccentColor);
	StatusText->SetJustification(ETextJustify::Center);
	AddCentered(StatusText, 22.f);

	ResultsButtons = BuildResultsButtons();
	AddCentered(ResultsButtons, 32.f);

	SettingsPanel = WidgetTree->ConstructWidget<USettingsPanelWidget>(USettingsPanelWidget::StaticClass(), TEXT("SettingsPanel"));
	AddCentered(SettingsPanel, 24.f);

	constexpr float ButtonWidth = 340.f;
	ResumeButton = MakeButton(WidgetTree, LOCTEXT("Resume", "Resume"), EButtonStyle::Primary, IronveilIcons::Play, ButtonWidth);
	AddCentered(ResumeButton, 32.f);
	SettingsButton = MakeButton(WidgetTree, LOCTEXT("SettingsButton", "Settings"), EButtonStyle::Secondary, IronveilIcons::Settings, ButtonWidth);
	AddCentered(SettingsButton, 12.f);
	RestartButton = MakeButton(WidgetTree, LOCTEXT("Restart", "Restart match"), EButtonStyle::Secondary, IronveilIcons::Replay, ButtonWidth);
	AddCentered(RestartButton, 12.f);
	MainMenuButton = MakeButton(WidgetTree, LOCTEXT("MainMenu", "Main menu"), EButtonStyle::Secondary, IronveilIcons::Home, ButtonWidth);
	AddCentered(MainMenuButton, 12.f);
	QuitButton = MakeButton(WidgetTree, LOCTEXT("Quit", "Quit to desktop"), EButtonStyle::Secondary, IronveilIcons::Power, ButtonWidth);
	AddCentered(QuitButton, 12.f);
}

UWidget* UMatchOverlayWidget::BuildResultsSummary()
{
	// What the player did, in a column of cards, beside what it earned (the Experience panel): one block the eye
	// reads left to right. The scoreboard takes its place when asked for.
	UHorizontalBox* Body = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	UVerticalBox* Cards = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	auto AddCard = [this, Cards](TCHAR Icon, const FText& Caption, UTextBlock*& OutValue, UTextBlock*& OutDetail)
	{
		const float TopGap = Cards->GetChildrenCount() > 0 ? ResultsGap : 0.f;
		USizeBox* Box = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
		Box->SetWidthOverride(ResultsCardSize.X);
		Box->SetHeightOverride(ResultsCardSize.Y);
		Box->SetContent(BuildStatCard(Icon, Caption, OutValue, OutDetail));
		Cards->AddChildToVerticalBox(Box)->SetPadding(FMargin(0.f, TopGap, 0.f, 0.f));
	};
	UTextBlock* PlacementValueText = nullptr;
	UTextBlock* PlacementDetailText = nullptr;
	UTextBlock* EliminationsValueText = nullptr;
	UTextBlock* EliminationsDetailText = nullptr;
	UTextBlock* SurvivedValueText = nullptr;
	UTextBlock* SurvivedDetailText = nullptr;
	AddCard(IronveilIcons::Trophy, LOCTEXT("Placement", "Placement"), PlacementValueText, PlacementDetailText);
	AddCard(IronveilIcons::Medal, LOCTEXT("Eliminations", "Eliminations"), EliminationsValueText, EliminationsDetailText);
	AddCard(IronveilIcons::Timer, LOCTEXT("Survived", "Survived"), SurvivedValueText, SurvivedDetailText);
	PlacementValue = PlacementValueText;
	PlacementDetail = PlacementDetailText;
	EliminationsValue = EliminationsValueText;
	EliminationsDetail = EliminationsDetailText;
	SurvivedValue = SurvivedValueText;
	Body->AddChildToHorizontalBox(Cards)->SetVerticalAlignment(VAlign_Top);

	RewardsPanel = WidgetTree->ConstructWidget<UMatchRewardsWidget>(UMatchRewardsWidget::StaticClass());
	RewardsPanel->Setup(FVector2D(ResultsPanelWidth, ResultsCardSize.Y * 3.f + ResultsGap * 2.f));
	UHorizontalBoxSlot* PanelSlot = Body->AddChildToHorizontalBox(RewardsPanel);
	PanelSlot->SetPadding(FMargin(ResultsGap, 0.f, 0.f, 0.f));
	PanelSlot->SetVerticalAlignment(VAlign_Top);
	return Body;
}

UWidget* UMatchOverlayWidget::BuildResultsButtons()
{
	using namespace IronveilUIStyle;

	// Equal padding on both sides keeps the row centred when a button is hidden (Quit on phones, Play again for a
	// client of a server).
	UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	ResultsQuitButton = MakeButton(WidgetTree, LOCTEXT("Quit", "Quit to desktop"), EButtonStyle::Secondary, IronveilIcons::Power, ResultsButtonWidth);
	ResultsMainMenuButton = MakeButton(WidgetTree, LOCTEXT("MainMenu", "Main menu"), EButtonStyle::Secondary, IronveilIcons::Home, ResultsButtonWidth);
	ScoreboardButton = MakeButton(WidgetTree, LOCTEXT("ScoreboardButton", "Scoreboard"), EButtonStyle::Secondary, IronveilIcons::Leaderboard, ResultsButtonWidth);
	SummaryButton = MakeButton(WidgetTree, LOCTEXT("SummaryButton", "Summary"), EButtonStyle::Secondary, IronveilIcons::Trophy, ResultsButtonWidth);
	PlayAgainButton = MakeButton(WidgetTree, LOCTEXT("PlayAgain", "Play again"), EButtonStyle::Primary, IronveilIcons::Replay, ResultsPrimaryButtonWidth);
	for (UButton* Button : { ResultsQuitButton.Get(), ResultsMainMenuButton.Get(), ScoreboardButton.Get(), SummaryButton.Get(), PlayAgainButton.Get() })
	{
		UHorizontalBoxSlot* ButtonSlot = Row->AddChildToHorizontalBox(Button);
		ButtonSlot->SetVerticalAlignment(VAlign_Center);
		ButtonSlot->SetPadding(FMargin(ResultsGap * 0.5f, 0.f));
	}
	return Row;
}

UWidget* UMatchOverlayWidget::BuildStatCard(TCHAR Icon, const FText& Caption, UTextBlock*& OutValue, UTextBlock*& OutDetail)
{
	using namespace IronveilUIStyle;

	UBorder* Card = MakePanel(WidgetTree, EPanelStyle::Card);
	Card->SetPadding(FMargin(26.f, 14.f, 30.f, 16.f));
	UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	Card->SetContent(Row);

	UHorizontalBoxSlot* IconSlot = Row->AddChildToHorizontalBox(MakeIcon(WidgetTree, Icon, 34.f, AccentColor));
	IconSlot->SetVerticalAlignment(VAlign_Center);
	IconSlot->SetPadding(FMargin(0.f, 0.f, 16.f, 0.f));

	UVerticalBox* Text = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	Text->AddChildToVerticalBox(MakeText(WidgetTree, Caption, ETextStyle::Caption, MutedTextColor));
	UHorizontalBox* ValueRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	OutValue = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Number);
	ValueRow->AddChildToHorizontalBox(OutValue)->SetVerticalAlignment(VAlign_Bottom);
	OutDetail = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::NumberSmall, MutedTextColor);
	UHorizontalBoxSlot* DetailSlot = ValueRow->AddChildToHorizontalBox(OutDetail);
	DetailSlot->SetVerticalAlignment(VAlign_Bottom);
	DetailSlot->SetPadding(FMargin(8.f, 0.f, 0.f, 8.f));
	Text->AddChildToVerticalBox(ValueRow);
	UHorizontalBoxSlot* TextSlot = Row->AddChildToHorizontalBox(Text);
	TextSlot->SetVerticalAlignment(VAlign_Center);
	return Card;
}

void UMatchOverlayWidget::SetTitle(const FText& Title, const FLinearColor& Color, bool bLarge)
{
	if (TitleText)
	{
		TitleText->SetText(Title);
		TitleText->SetColorAndOpacity(FSlateColor(Color));
		FSlateFontInfo Font = IronveilUIStyle::GetFont(bLarge ? IronveilUIStyle::ETextStyle::Display : IronveilUIStyle::ETextStyle::Title);
		TitleText->SetFont(Font);
	}
}

void UMatchOverlayWidget::ShowPreMatch(int32 SecondsRemaining)
{
	const bool bScreenChanged = Screen != EScreen::Countdown;
	if (bScreenChanged)
	{
		SetTitle(LOCTEXT("PreMatchTitle", "Match Starting"), IronveilUIStyle::TextColor, false);
		if (DetailText)
		{
			DetailText->SetText(LOCTEXT("PreMatchDetail", "Eliminate every hostile. You have one life."));
		}
		if (SubtitleText)
		{
			SubtitleText->SetColorAndOpacity(FSlateColor(IronveilUIStyle::AccentColor));
			SubtitleText->SetFont(IronveilUIStyle::GetFont(IronveilUIStyle::ETextStyle::Hero));
		}
		ApplyScreen(EScreen::Countdown, EMatchOverlayMode::PreMatch);
	}

	// Each new second pops in.
	if (SubtitleText && (bScreenChanged || SecondsRemaining != ShownCountdown))
	{
		ShownCountdown = SecondsRemaining;
		SubtitleText->SetText(FText::AsNumber(FMath::Max(SecondsRemaining, 0)));
		CountdownPop.Restart();
	}
}

void UMatchOverlayWidget::ShowLobby(const FLobbyView& View)
{
	const bool bScreenChanged = Screen != EScreen::Lobby;
	if (bScreenChanged)
	{
		SetTitle(LOCTEXT("LobbyTitle", "Lobby"), IronveilUIStyle::TextColor, false);
		if (SubtitleText)
		{
			SubtitleText->SetColorAndOpacity(FSlateColor(IronveilUIStyle::TextColor));
			SubtitleText->SetFont(IronveilUIStyle::GetFont(IronveilUIStyle::ETextStyle::Heading));
		}
	}
	if (SubtitleText)
	{
		SubtitleText->SetText(View.Status);
	}
	if (DetailText)
	{
		DetailText->SetText(View.Heading);
	}
	if (Roster)
	{
		Roster->SetView(View.Roster);
	}

	// The spinner shows only while players are still missing; the same screen does not replay its entrance.
	if (bScreenChanged || View.bWaiting != bLobbyWaiting)
	{
		bLobbyWaiting = View.bWaiting;
		ApplyScreen(EScreen::Lobby, EMatchOverlayMode::PreMatch);
	}
}

void UMatchOverlayWidget::ShowMenu(bool bCanRestart)
{
	if (Screen == EScreen::Menu && bCanRestart == bMenuCanRestart)
	{
		return;
	}
	bMenuCanRestart = bCanRestart;
	SetTitle(LOCTEXT("MenuTitle", "Match Menu"), IronveilUIStyle::TextColor, false);
	if (DetailText)
	{
		DetailText->SetText(LOCTEXT("MenuDetail", "The match keeps running while this menu is open."));
	}
	ApplyScreen(EScreen::Menu, EMatchOverlayMode::Menu);
}

void UMatchOverlayWidget::ShowSettings(const FIronveilControlSettings& Settings, bool bShowTouchOptions)
{
	// The panel carries its own title and close button, like the lobby's.
	if (SettingsPanel)
	{
		SettingsPanel->SetSettings(Settings, bShowTouchOptions);
		SettingsPanel->SetNote(LOCTEXT("SettingsDetail", "Saved on this device. The match keeps running."));
	}
	ApplyScreen(EScreen::Settings, EMatchOverlayMode::Menu);
}

void UMatchOverlayWidget::ShowResults(const FMatchResultsView& Results)
{
	using namespace IronveilUIStyle;

	FText Title;
	FText Detail;
	FLinearColor Color = TextColor;
	if (!Results.bParticipant)
	{
		Title = LOCTEXT("MatchOver", "Match Over");
		Detail = LOCTEXT("SpectatorDetail", "You join the next match.");
	}
	else if (Results.bVictory)
	{
		Title = LOCTEXT("Victory", "Victory");
		Detail = Results.bFreeForAll ? LOCTEXT("VictoryFreeForAll", "Last one standing.") : LOCTEXT("VictoryTeam", "Your team won the match.");
		Color = AccentColor;
	}
	else if (Results.bFreeForAll)
	{
		// Every operator for themselves has no draw: you were knocked out, or you were still standing when time ran out.
		if (Results.bEliminated)
		{
			Title = LOCTEXT("Eliminated", "Eliminated");
			Detail = LOCTEXT("EliminatedDetail", "Drop in again and outlast them.");
			Color = DangerColor;
		}
		else
		{
			Title = LOCTEXT("TimeUp", "Time's Up");
			Detail = LOCTEXT("TimeUpDetail", "You were still standing when the clock ran out.");
			Color = InfoColor;
		}
	}
	else if (Results.bDraw)
	{
		Title = LOCTEXT("Draw", "Draw");
		Detail = LOCTEXT("DrawDetail", "No side came out ahead.");
		Color = InfoColor;
	}
	else
	{
		Title = LOCTEXT("Defeat", "Defeat");
		Detail = LOCTEXT("DefeatDetail", "Regroup and try again.");
		Color = DangerColor;
	}

	SetTitle(Title, Color, true);
	if (TitleGlow)
	{
		TitleGlow->SetColorAndOpacity(FLinearColor(Color.R, Color.G, Color.B, 0.35f));
	}
	if (DetailText)
	{
		DetailText->SetText(Detail);
	}
	ShownResults = Results;
	if (PlacementDetail)
	{
		PlacementDetail->SetText(Results.ParticipantCount > 0
			? FText::Format(LOCTEXT("PlacementOf", "of {0}"), Results.ParticipantCount)
			: FText::GetEmpty());
	}
	if (RewardsPanel)
	{
		// The panel keeps its place from the start, so the results do not shift when the grant lands a moment later.
		RewardsPanel->SetVisibility(!Results.bEarnsRewards ? ESlateVisibility::Collapsed
			: (Results.Rewards.IsSet() ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Hidden));
		if (Results.Rewards.IsSet())
		{
			RewardsPanel->SetView(Results.Rewards.GetValue());
		}
	}

	// Entering the results starts on the summary; a rebuild for late-arriving data keeps whichever view is open.
	if (Screen != EScreen::Results)
	{
		bResultsShowScoreboard = false;
	}
	ShownNextMatchSeconds = INDEX_NONE;
	SetStatus(Results.bWaitingForHost ? LOCTEXT("WaitingForHost", "The host starts the next match.") : FText::GetEmpty());

	// A rebuild for late-arriving placement or kills replays the reveal.
	Screen = EScreen::None;
	ApplyScreen(EScreen::Results, EMatchOverlayMode::Results);
	CountUpTween.Restart();
	UpdateResultsCountUp();
}

void UMatchOverlayWidget::SetResultsScoreboard(const FScoreboardView& View)
{
	if (Roster && Screen == EScreen::Results)
	{
		Roster->SetView(View);
	}
}

void UMatchOverlayWidget::SetNextMatchCountdown(int32 SecondsRemaining)
{
	if (SecondsRemaining < 0 || SecondsRemaining == ShownNextMatchSeconds)
	{
		return;
	}
	ShownNextMatchSeconds = SecondsRemaining;
	SetStatus(FText::Format(LOCTEXT("NextMatchIn", "Next match in {0} s"), SecondsRemaining));
}

void UMatchOverlayWidget::SetStatus(const FText& Status)
{
	if (StatusText)
	{
		StatusText->SetText(Status);
		SetShown(StatusText, Screen == EScreen::Results && !Status.IsEmpty());
	}
}

void UMatchOverlayWidget::Hide()
{
	ApplyScreen(EScreen::None, EMatchOverlayMode::Hidden);
}

void UMatchOverlayWidget::ApplyScreen(EScreen NewScreen, EMatchOverlayMode NewMode)
{
	const bool bChanged = NewScreen != Screen;
	Screen = NewScreen;
	Mode = NewMode;

	if (Mode == EMatchOverlayMode::Hidden)
	{
		SetVisibility(ESlateVisibility::Collapsed);
		return;
	}
	SetVisibility(IsInteractive() ? ESlateVisibility::Visible : ESlateVisibility::HitTestInvisible);

	if (Backdrop)
	{
		// The pre-match screens hide the arena; the menu and results let it show through around their band.
		const float Opacity = Mode == EMatchOverlayMode::PreMatch ? 0.9f : 0.5f;
		Backdrop->SetBrushColor(FLinearColor(IronveilUIStyle::BackdropColor.R, IronveilUIStyle::BackdropColor.G, IronveilUIStyle::BackdropColor.B, Opacity));
	}

	const bool bResults = Screen == EScreen::Results;
	SetShown(Spinner, Screen == EScreen::Lobby && bLobbyWaiting);
	SetShown(SubtitleText, Screen == EScreen::Lobby || Screen == EScreen::Countdown);
	// The results table is tall, so it replaces the sentence and the summary cards rather than adding to them.
	SetShown(TitleText, Screen != EScreen::Settings);
	SetShown(DetailText, Screen != EScreen::Settings && !(bResults && bResultsShowScoreboard));
	SetShown(SummaryBody, bResults && !bResultsShowScoreboard);
	SetShown(ResultsButtons, bResults);
	SetShown(Roster, Screen == EScreen::Lobby || (bResults && bResultsShowScoreboard));
	SetShown(StatusText, bResults && StatusText && !StatusText->GetText().IsEmpty());
	SetShown(TitleGlow, bResults);
	SetShown(SettingsPanel, Screen == EScreen::Settings);
	SetShown(SheetBand, Screen == EScreen::Menu || Screen == EScreen::Settings || Screen == EScreen::Results);
	SetButtonShown(ResumeButton, Screen == EScreen::Menu);
	SetButtonShown(SettingsButton, Screen == EScreen::Menu);
	SetButtonShown(RestartButton, Screen == EScreen::Menu && bMenuCanRestart);
	SetButtonShown(PlayAgainButton, bResults && ShownResults.bCanRestart);
	SetButtonShown(ScoreboardButton, bResults && !bResultsShowScoreboard);
	SetButtonShown(SummaryButton, bResults && bResultsShowScoreboard);
	// The menu's pair and the results' pair; the settings screen has its own Done button and nothing else. Phones have
	// no desktop to quit to: the system's own home and back gestures leave the app.
	constexpr bool bCanQuit = !PLATFORM_ANDROID && !PLATFORM_IOS;
	SetButtonShown(MainMenuButton, Screen == EScreen::Menu);
	SetButtonShown(QuitButton, Screen == EScreen::Menu && bCanQuit);
	SetButtonShown(ResultsMainMenuButton, bResults);
	SetButtonShown(ResultsQuitButton, bResults && bCanQuit);

	if (bChanged)
	{
		EntranceTween.Restart();
	}
}

void UMatchOverlayWidget::UpdateResultsCountUp()
{
	const float Alpha = IronveilUIMotion::EaseOutCubic(CountUpTween.Alpha());
	if (PlacementValue)
	{
		PlacementValue->SetText(ShownResults.Placement > 0
			? FText::Format(LOCTEXT("PlacementValue", "#{0}"), ShownResults.Placement)
			: FText::FromString(TEXT("-")));
	}
	if (EliminationsValue)
	{
		EliminationsValue->SetText(FText::AsNumber(FMath::RoundToInt(ShownResults.Eliminations * Alpha)));
	}
	if (SurvivedValue)
	{
		SurvivedValue->SetText(IronveilUIStyle::FormatClock(FMath::RoundToInt(ShownResults.SurvivedSeconds * Alpha)));
	}
}

void UMatchOverlayWidget::FitSheetToScreen()
{
	const UWidget* Area = Sheet ? Sheet->GetParent() : nullptr;
	if (!Area)
	{
		return;
	}
	// Layout ignores render scale, so the desired height stays the unscaled one and the fit does not feed back on itself.
	const float Available = Area->GetCachedGeometry().GetLocalSize().Y;
	const float Needed = Sheet->GetDesiredSize().Y;
	const float Scale = Available > 0.f && Needed > Available ? Available / Needed : 1.f;
	if (!FMath::IsNearlyEqual(Sheet->GetRenderTransform().Scale.X, Scale, 0.005f))
	{
		Sheet->SetRenderScale(FVector2D(Scale));
	}
}

void UMatchOverlayWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);

	if (Mode == EMatchOverlayMode::Hidden)
	{
		return;
	}

	FitSheetToScreen();

	if (!EntranceTween.IsFinished())
	{
		EntranceTween.Advance(InDeltaTime);
		if (ContentColumn)
		{
			const float Alpha = EntranceTween.Alpha();
			ContentColumn->SetRenderOpacity(IronveilUIMotion::EaseOutCubic(Alpha));
			ContentColumn->SetRenderScale(FVector2D(FMath::Lerp(0.94f, 1.f, IronveilUIMotion::EaseOutBack(Alpha))));
		}
		if (TitleText && Screen == EScreen::Results)
		{
			TitleText->SetRenderScale(FVector2D(FMath::Lerp(1.25f, 1.f, IronveilUIMotion::EaseOutCubic(EntranceTween.Alpha()))));
		}
	}

	if (Screen == EScreen::Countdown && SubtitleText && !CountdownPop.IsFinished())
	{
		CountdownPop.Advance(InDeltaTime);
		const float Alpha = CountdownPop.Alpha();
		SubtitleText->SetRenderScale(FVector2D(FMath::Lerp(1.45f, 1.f, IronveilUIMotion::EaseOutBack(Alpha))));
		SubtitleText->SetRenderOpacity(FMath::Clamp(Alpha * 3.f, 0.f, 1.f));
	}
	else if (Screen != EScreen::Countdown && SubtitleText)
	{
		SubtitleText->SetRenderScale(FVector2D(1.f));
		SubtitleText->SetRenderOpacity(1.f);
	}

	if (Screen == EScreen::Lobby && bLobbyWaiting && Spinner)
	{
		SpinnerAngle = FMath::Fmod(SpinnerAngle + SpinnerDegreesPerSecond * InDeltaTime, 360.f);
		Spinner->SetRenderTransformAngle(SpinnerAngle);
	}

	if (Screen == EScreen::Results && !CountUpTween.IsFinished())
	{
		CountUpTween.Advance(InDeltaTime);
		UpdateResultsCountUp();
	}
	if (Screen == EScreen::Results && RewardsPanel)
	{
		RewardsPanel->Advance(InDeltaTime);
	}

	IronveilUIStyle::UpdatePressFeedback(ResumeButton, InDeltaTime);
	IronveilUIStyle::UpdatePressFeedback(RestartButton, InDeltaTime);
	IronveilUIStyle::UpdatePressFeedback(PlayAgainButton, InDeltaTime);
	IronveilUIStyle::UpdatePressFeedback(MainMenuButton, InDeltaTime);
	IronveilUIStyle::UpdatePressFeedback(QuitButton, InDeltaTime);
	IronveilUIStyle::UpdatePressFeedback(ResultsMainMenuButton, InDeltaTime);
	IronveilUIStyle::UpdatePressFeedback(ResultsQuitButton, InDeltaTime);
	IronveilUIStyle::UpdatePressFeedback(ScoreboardButton, InDeltaTime);
	IronveilUIStyle::UpdatePressFeedback(SummaryButton, InDeltaTime);
	IronveilUIStyle::UpdatePressFeedback(SettingsButton, InDeltaTime);
}

void UMatchOverlayWidget::HandleResumeClicked()
{
	OnResumeRequested.Broadcast();
}

void UMatchOverlayWidget::HandleRestartClicked()
{
	OnRestartRequested.Broadcast();
}

void UMatchOverlayWidget::HandleMainMenuClicked()
{
	OnMainMenuRequested.Broadcast();
}

void UMatchOverlayWidget::HandleQuitClicked()
{
	OnQuitRequested.Broadcast();
}

void UMatchOverlayWidget::HandleScoreboardClicked()
{
	bResultsShowScoreboard = true;
	ApplyScreen(Screen, Mode);
}

void UMatchOverlayWidget::HandleSettingsClicked()
{
	OnSettingsRequested.Broadcast();
}

void UMatchOverlayWidget::HandleSettingsChanged(const FIronveilControlSettings& Settings)
{
	OnSettingsChanged.Broadcast(Settings);
}

void UMatchOverlayWidget::HandleSettingsDone()
{
	OnSettingsClosed.Broadcast();
}

void UMatchOverlayWidget::HandleSummaryClicked()
{
	bResultsShowScoreboard = false;
	ApplyScreen(Screen, Mode);
}

#undef LOCTEXT_NAMESPACE

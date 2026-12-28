#include "UI/MatchOverlayWidget.h"

#include "Blueprint/WidgetLayoutLibrary.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/CanvasPanel.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Image.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/ScaleBox.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/Texture2D.h"
#include "Misc/PackageName.h"
#include "UI/IronveilUIResources.h"
#include "UI/IronveilUIStyle.h"

#define LOCTEXT_NAMESPACE "IronveilMatchOverlay"

namespace
{
	constexpr float SpinnerDegreesPerSecond = 300.f;
	constexpr float SheetPadding = 44.f;
	constexpr float OverlaySlide = 24.f;

	// The match menu: a column down the left edge.
	constexpr float MenuInset = 96.f;
	constexpr float MenuButtonWidth = 380.f;

	// The results: how it went across the top, the match in four figures, what it earned, and the actions in a row below.
	// As wide as the screen gives room for between these two: a wide phone has the most.
	constexpr float ResultsMinWidth = 1160.f;
	constexpr float ResultsMaxWidth = 1480.f;
	constexpr float ResultsSideRoom = 120.f;
	constexpr float ResultsRewardsHeight = 224.f;
	/** Between the panels and between the buttons under them, which stand edge to edge. */
	constexpr float ResultsPanelGap = IronveilUIStyle::StackedButtonGap;
	constexpr float ResultsFigureHeight = 126.f;
	constexpr int32 LeadingOneSpacing = -65;
	constexpr float ResultsWeaponGlyphSize = 58.f;
	constexpr float ResultsCauseGlyphSize = 26.f;
	/** The empty part of a weapon's square glyph above and below its silhouette, taken out of the row. */
	constexpr float ResultsWeaponGlyphOverhang = -26.f;
	/** How far over and under its face a finger finds one of the results' buttons: more than StackedButtonReach, for with a full table of squads over them the whole sheet is drawn smaller (FitSheetToScreen). */
	constexpr float ResultsButtonReach = 44.f;
	constexpr float ResultsButtonsGap = 32.f;
	/** The results come up over the stick, under a thumb that was steering: a finger that comes down on their buttons within this time presses nothing. */
	constexpr float ResultsSettleSeconds = 0.4f;
	constexpr float ResultsButtonWidth = 210.f;
	constexpr float ResultsPrimaryButtonWidth = 256.f;

	float GetResultsWidth()
	{
		float LayoutWidth = 0.f;
		if (GEngine && GEngine->GameViewport)
		{
			const UGameViewportClient* Viewport = GEngine->GameViewport;
			FVector2D Screen = FVector2D::ZeroVector;
			Viewport->GetViewportSize(Screen);
			LayoutWidth = static_cast<float>(Screen.X / FMath::Max(UWidgetLayoutLibrary::GetViewportScale(Viewport), UE_KINDA_SMALL_NUMBER));
		}
		return FMath::Clamp(LayoutWidth - ResultsSideRoom * 2.f, ResultsMinWidth, ResultsMaxWidth);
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

	ResultsView = WidgetTree->ConstructWidget<UScaleBox>(UScaleBox::StaticClass());
	ResultsView->SetStretch(EStretch::ScaleToFill);
	ResultsView->SetClipping(EWidgetClipping::ClipToBounds);
	ResultsViewImage = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass());
	ResultsView->AddChild(ResultsViewImage);
	ResultsView->SetVisibility(ESlateVisibility::Collapsed);
	AddFullScreen(Root, ResultsView);
	Backdrop = MakeFill(WidgetTree, BackdropColor);
	AddFullScreen(Root, Backdrop);
	// Behind the menu only: solid at the left edge, clear by the middle, so the match stays in view beside it.
	MenuShade = MakeImage(WidgetTree, EIronveilUITexture::HorizontalFade, FVector2D(256.f, 4.f), BackdropColor);
	AddFullScreen(Root, MenuShade);
	UCanvasPanel* Content = AddSafeCanvas(WidgetTree, Root);

	UVerticalBox* Column = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	UOverlay* SheetOverlay = WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass());
	UOverlaySlot* ColumnSlot = SheetOverlay->AddChildToOverlay(Column);
	ColumnSlot->SetHorizontalAlignment(HAlign_Center);
	ColumnSlot->SetVerticalAlignment(VAlign_Center);
	ColumnSlot->SetPadding(FMargin(0.f, SheetPadding));
	AddToCanvas(Content, SheetOverlay, FAnchors(0.5f), FVector2D(0.5f), FVector2D::ZeroVector);
	SheetOverlay->SetRenderTransformPivot(FVector2D(0.5f));
	Sheet = SheetOverlay;
	Column->SetRenderTransformPivot(FVector2D(0.5f));
	ContentColumn = Column;
	auto AddCentered = [Column](UWidget* Child, float TopPadding, float BottomPadding = 0.f)
	{
		UVerticalBoxSlot* ChildSlot = Column->AddChildToVerticalBox(Child);
		ChildSlot->SetHorizontalAlignment(HAlign_Center);
		ChildSlot->SetPadding(FMargin(0.f, TopPadding, 0.f, BottomPadding));
	};

	TitleText = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Title);
	TitleText->SetJustification(ETextJustify::Center);
	AddCentered(TitleText, 0.f);

	Spinner = MakeImage(WidgetTree, EIronveilUITexture::SpinnerArc, FVector2D(72.f), TextColor);
	AddCentered(Spinner, 18.f);

	SubtitleText = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Hero);
	SubtitleText->SetJustification(ETextJustify::Center);
	SubtitleText->SetRenderTransformPivot(FVector2D(0.5f));
	AddCentered(SubtitleText, 4.f);

	DetailText = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Body, MutedTextColor);
	DetailText->SetJustification(ETextJustify::Center);
	AddCentered(DetailText, 8.f);

	SummaryBody = BuildResultsSummary();
	AddCentered(SummaryBody, 0.f);

	// The lobby roster, and the results table behind the Scoreboard button.
	Roster = WidgetTree->ConstructWidget<UScoreboardWidget>(UScoreboardWidget::StaticClass(), TEXT("Roster"));
	AddCentered(Roster, 22.f);

	StatusText = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Label, MutedTextColor);
	StatusText->SetJustification(ETextJustify::Center);
	AddCentered(StatusText, 22.f);

	ResultsButtons = BuildResultsButtons();
	// What a finger has of them reaches past the room their faces take in the column.
	AddCentered(ResultsButtons, ResultsButtonsGap - ResultsButtonReach, -ResultsButtonReach);

	SettingsPanel = WidgetTree->ConstructWidget<USettingsPanelWidget>(USettingsPanelWidget::StaticClass(), TEXT("SettingsPanel"));
	AddCentered(SettingsPanel, 24.f);

	// The match menu: the wordmark, then one column of actions within the left thumb's reach.
	UVerticalBox* Menu = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	auto AddToMenu = [Menu](UWidget* Child, float TopPadding)
	{
		UVerticalBoxSlot* ChildSlot = Menu->AddChildToVerticalBox(Child);
		ChildSlot->SetHorizontalAlignment(HAlign_Left);
		ChildSlot->SetPadding(FMargin(0.f, TopPadding, 0.f, 0.f));
	};
	AddToMenu(MakeWordmark(WidgetTree, 34.f), 0.f);
	AddToMenu(MakeText(WidgetTree, LOCTEXT("MenuDetail", "The match keeps running while this menu is open."), ETextStyle::Label, MutedTextColor), 14.f);
	// What a finger has of one ends where the next one's begins.
	const auto AddMenuButton = [this, AddToMenu](const FText& Label, EButtonStyle Style, TCHAR Icon, float TopPadding = 0.f)
	{
		UButton* Button = MakeButton(WidgetTree, Label, Style, Icon, MenuButtonWidth, ColumnButtonReach);
		SetButtonHeight(Button, ColumnButtonHeight);
		AddToMenu(Button, TopPadding);
		return Button;
	};
	ResumeButton = AddMenuButton(LOCTEXT("Resume", "Resume"), EButtonStyle::Primary, IronveilIcons::Play, 40.f - ColumnButtonReach);
	SettingsButton = AddMenuButton(LOCTEXT("SettingsButton", "Settings"), EButtonStyle::Secondary, IronveilIcons::Settings);
	RestartButton = AddMenuButton(LOCTEXT("Restart", "Restart match"), EButtonStyle::Secondary, IronveilIcons::Replay);
	MainMenuButton = AddMenuButton(LOCTEXT("MainMenu", "Main menu"), EButtonStyle::Secondary, IronveilIcons::Home);
	QuitButton = AddMenuButton(LOCTEXT("Quit", "Quit to desktop"), EButtonStyle::Secondary, IronveilIcons::Power);
	AddToCanvas(Content, Menu, FAnchors(0.f, 0.5f), FVector2D(0.f, 0.5f), FVector2D(MenuInset, 0.f));
	MenuColumn = Menu;
}

UWidget* UMatchOverlayWidget::BuildResultsSummary()
{
	using namespace IronveilUIStyle;

	UVerticalBox* Body = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());

	// The place is the headline, larger than anything else on the screen; how it ended beside it, who did it at the right.
	UHorizontalBox* Header = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	auto AddToHeader = [Header](UWidget* Child, const FMargin& ChildPadding, bool bFill)
	{
		UHorizontalBoxSlot* HeaderSlot = Header->AddChildToHorizontalBox(Child);
		HeaderSlot->SetVerticalAlignment(VAlign_Center);
		HeaderSlot->SetPadding(ChildPadding);
		HeaderSlot->SetSize(FSlateChildSize(bFill ? ESlateSizeRule::Fill : ESlateSizeRule::Automatic));
	};
	PlacementValue = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Hero);
	AddToHeader(PlacementValue, FMargin(0.f, 0.f, 36.f, 0.f), false);
	UVerticalBox* Words = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	ResultsTitleText = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Display);
	Words->AddChildToVerticalBox(ResultsTitleText);
	ResultsDetailText = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Body, MutedTextColor);
	Words->AddChildToVerticalBox(ResultsDetailText);
	AddToHeader(Words, FMargin(0.f), true);
	UVerticalBox* By = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	const auto AddToBy = [By](UWidget* Child, float TopPadding)
	{
		UVerticalBoxSlot* BySlot = By->AddChildToVerticalBox(Child);
		BySlot->SetHorizontalAlignment(HAlign_Right);
		BySlot->SetPadding(FMargin(0.f, TopPadding, 0.f, 0.f));
	};
	AddToBy(MakeText(WidgetTree, LOCTEXT("EliminatedBy", "Eliminated by"), ETextStyle::Label, DangerColor), 0.f);
	EliminatedByName = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Heading);
	AddToBy(EliminatedByName, 0.f);
	UHorizontalBox* ByRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	EliminatedByIcon = MakeIcon(WidgetTree, IronveilIcons::Kill, ResultsCauseGlyphSize, TextColor);
	UHorizontalBoxSlot* ByIconSlot = ByRow->AddChildToHorizontalBox(EliminatedByIcon);
	ByIconSlot->SetVerticalAlignment(VAlign_Center);
	EliminatedByText = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Label, MutedTextColor);
	UHorizontalBoxSlot* ByTextSlot = ByRow->AddChildToHorizontalBox(EliminatedByText);
	ByTextSlot->SetVerticalAlignment(VAlign_Center);
	ByTextSlot->SetPadding(FMargin(12.f, 0.f, 0.f, 0.f));
	AddToBy(ByRow, 6.f);
	EliminatedByBlock = By;
	AddToHeader(By, FMargin(36.f, 0.f, 0.f, 0.f), false);
	Body->AddChildToVerticalBox(Header);

	// The match in four figures, each on its own ground, edge to edge with what is under them.
	UHorizontalBox* Figures = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	const auto AddFigure = [this, Figures](TCHAR Icon, const FText& Caption) -> UTextBlock*
	{
		UBorder* Ground = MakePanel(WidgetTree, EPanelStyle::Card);
		Ground->SetPadding(FMargin(22.f, 8.f, 18.f, 12.f));
		Ground->SetVerticalAlignment(VAlign_Center);
		UHorizontalBox* Line = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
		UVerticalBox* Figure = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
		UTextBlock* Value = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Number);
		// Its digits' own widths: these stand still, and a narrow 1 in a fixed cell sits in from the caption's edge.
		Value->SetFont(UIronveilUIResources::GetFont(EIronveilFont::NarrowSemiBold, Value->GetFont().Size));
		Figure->AddChildToVerticalBox(Value)->SetPadding(FMargin(0.f, -6.f, 0.f, -4.f));
		Figure->AddChildToVerticalBox(MakeText(WidgetTree, Caption, ETextStyle::Label, MutedTextColor));
		UHorizontalBoxSlot* FigureSlot = Line->AddChildToHorizontalBox(Figure);
		FigureSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		FigureSlot->SetVerticalAlignment(VAlign_Center);
		Line->AddChildToHorizontalBox(MakeIcon(WidgetTree, Icon, 30.f, FaintTextColor))->SetVerticalAlignment(VAlign_Center);
		Ground->SetContent(Line);
		USizeBox* GroundBox = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
		GroundBox->SetHeightOverride(ResultsFigureHeight);
		GroundBox->SetContent(Ground);
		UHorizontalBoxSlot* GroundSlot = Figures->AddChildToHorizontalBox(GroundBox);
		GroundSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		GroundSlot->SetPadding(FMargin(Figures->GetChildrenCount() > 1 ? ResultsPanelGap : 0.f, 0.f, 0.f, 0.f));
		return Value;
	};
	EliminationsValue = AddFigure(IronveilIcons::Kill, LOCTEXT("Eliminations", "Eliminations"));
	DamageValue = AddFigure(IronveilIcons::Bolt, LOCTEXT("Damage", "Damage"));
	HeadshotsValue = AddFigure(IronveilIcons::Headshot, LOCTEXT("Headshots", "Headshots"));
	SurvivedValue = AddFigure(IronveilIcons::Timer, LOCTEXT("Survived", "Survived"));
	Body->AddChildToVerticalBox(Figures)->SetPadding(FMargin(0.f, 24.f, 0.f, 0.f));

	RewardsPanel = WidgetTree->ConstructWidget<UMatchRewardsWidget>(UMatchRewardsWidget::StaticClass());
	RewardsPanel->Setup(ResultsRewardsHeight, ResultsPanelGap);
	Body->AddChildToVerticalBox(RewardsPanel)->SetPadding(FMargin(0.f, ResultsPanelGap, 0.f, 0.f));

	ResultsBox = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
	ResultsBox->SetWidthOverride(ResultsMinWidth);
	ResultsBox->SetContent(Body);
	return ResultsBox;
}

UWidget* UMatchOverlayWidget::BuildResultsButtons()
{
	using namespace IronveilUIStyle;

	// The buttons share the cards' width, however many of them show (no Quit on phones, no Play again for a client of a
	// server), so four of them stand under the four figures. Only the main action wears an icon and the colour.
	UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	ResultsQuitButton = MakeButton(WidgetTree, LOCTEXT("Quit", "Quit to desktop"), EButtonStyle::Secondary, 0, ResultsButtonWidth, ResultsButtonReach);
	ResultsMainMenuButton = MakeButton(WidgetTree, LOCTEXT("MainMenu", "Main menu"), EButtonStyle::Secondary, 0, ResultsButtonWidth, ResultsButtonReach);
	ScoreboardButton = MakeButton(WidgetTree, LOCTEXT("ScoreboardButton", "Scoreboard"), EButtonStyle::Secondary, 0, ResultsButtonWidth, ResultsButtonReach);
	SummaryButton = MakeButton(WidgetTree, LOCTEXT("SummaryButton", "Summary"), EButtonStyle::Secondary, 0, ResultsButtonWidth, ResultsButtonReach);
	PlayAgainButton = MakeButton(WidgetTree, LOCTEXT("PlayAgain", "Play again"), EButtonStyle::Primary, IronveilIcons::Replay, ResultsPrimaryButtonWidth, ResultsButtonReach);
	CentreButtonContent(PlayAgainButton);
	for (UButton* Button : { ResultsQuitButton.Get(), ResultsMainMenuButton.Get(), ScoreboardButton.Get(), SummaryButton.Get(), PlayAgainButton.Get() })
	{
		if (Button != PlayAgainButton)
		{
			// They stand on a photograph here: on their usual breath of white a wall or an awning shows through the words.
			SetButtonGround(Button, 0.85f);
		}
		SetButtonHeight(Button, StackedButtonHeight);
		UHorizontalBoxSlot* ButtonSlot = Row->AddChildToHorizontalBox(Button);
		ButtonSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		ButtonSlot->SetVerticalAlignment(VAlign_Center);
		ButtonSlot->SetPadding(FMargin(ResultsPanelGap * 0.5f, 0.f));
		Button->OnPressed.AddDynamic(this, &ThisClass::HandleResultsPressed);
	}
	USizeBox* RowBox = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
	RowBox->SetWidthOverride(ResultsMinWidth + ResultsPanelGap);
	RowBox->SetContent(Row);
	return RowBox;
}

void UMatchOverlayWidget::SetTitle(const FText& Title)
{
	if (TitleText)
	{
		TitleText->SetText(Title);
	}
}

void UMatchOverlayWidget::ShowPreMatch(int32 SecondsRemaining)
{
	const bool bScreenChanged = Screen != EScreen::Countdown;
	if (bScreenChanged)
	{
		SetTitle(LOCTEXT("PreMatchTitle", "Match Starting"));
		if (DetailText)
		{
			DetailText->SetText(LOCTEXT("PreMatchDetail", "Eliminate every hostile. You have one life."));
		}
		if (SubtitleText)
		{
			SubtitleText->SetColorAndOpacity(FSlateColor(IronveilUIStyle::TextColor));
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
		SetTitle(LOCTEXT("LobbyTitle", "Waiting for Players"));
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
	if (!Results.bParticipant)
	{
		Title = LOCTEXT("MatchOver", "Match Over");
		Detail = LOCTEXT("SpectatorDetail", "You join the next match.");
	}
	else if (Results.bVictory)
	{
		Title = LOCTEXT("Victory", "Victory");
		Detail = Results.bFreeForAll ? LOCTEXT("VictoryFreeForAll", "Last one standing.") : LOCTEXT("VictoryTeam", "Your team won the match.");
	}
	else if (Results.bFreeForAll)
	{
		// Every operator for themselves has no draw: you were knocked out, or you were still standing when time ran out.
		if (Results.bEliminated)
		{
			Title = LOCTEXT("Eliminated", "Eliminated");
			Detail = LOCTEXT("EliminatedDetail", "Drop in again and outlast them.");
		}
		else
		{
			Title = LOCTEXT("TimeUp", "Time's Up");
			Detail = LOCTEXT("TimeUpDetail", "You were still standing when the clock ran out.");
		}
	}
	else if (Results.bDraw)
	{
		Title = LOCTEXT("Draw", "Draw");
		Detail = LOCTEXT("DrawDetail", "No side came out ahead.");
	}
	else
	{
		Title = LOCTEXT("Defeat", "Defeat");
		Detail = LOCTEXT("DefeatDetail", "Regroup and try again.");
	}

	SetTitle(Title);
	if (ResultsTitleText)
	{
		// Only a win is coloured: it is yours. Everything else stays in ink and lets the place speak.
		ResultsTitleText->SetText(Title);
		ResultsTitleText->SetColorAndOpacity(FSlateColor(Results.bParticipant && Results.bVictory ? AccentColor : TextColor));
	}
	if (ResultsDetailText)
	{
		// The place itself is the headline beside this.
		ResultsDetailText->SetText(Detail);
	}
	// Measured now: the screen's size is not known yet when this is built, before the first frame.
	ResultsBox->SetWidthOverride(GetResultsWidth());
	if (USizeBox* RowBox = Cast<USizeBox>(ResultsButtons))
	{
		// Half a gap stands outside the first and the last button, whichever those are: their faces end at the cards' edges.
		RowBox->SetWidthOverride(GetResultsWidth() + ResultsPanelGap);
	}
	ShownResults = Results;
	LoadResultsView(Results.View);
	if (EliminatedByBlock)
	{
		SetShown(EliminatedByBlock, !Results.EliminatedBy.IsEmpty());
		EliminatedByName->SetText(Results.EliminatedBy);
		EliminatedByText->SetText(Results.EliminatedByDetail);
		const TCHAR Glyph = Results.EliminatedByGlyph ? Results.EliminatedByGlyph : IronveilIcons::Kill;
		const bool bWeapon = IronveilIcons::IsWeapon(Glyph);
		EliminatedByIcon->SetText(UIronveilUIResources::GetIconText(Glyph));
		FSlateFontInfo GlyphFont = EliminatedByIcon->GetFont();
		GlyphFont.Size = bWeapon ? ResultsWeaponGlyphSize : ResultsCauseGlyphSize;
		EliminatedByIcon->SetFont(GlyphFont);
		if (UHorizontalBoxSlot* GlyphSlot = Cast<UHorizontalBoxSlot>(EliminatedByIcon->Slot))
		{
			GlyphSlot->SetPadding(FMargin(0.f, bWeapon ? ResultsWeaponGlyphOverhang : 0.f));
		}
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
		ResultsSettleLeft = ResultsSettleSeconds;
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

void UMatchOverlayWidget::LoadResultsView(const FSoftObjectPath& Path)
{
	if (bResultsViewAsked || !ResultsView || Path.IsNull())
	{
		return;
	}
	bResultsViewAsked = true;
	// A map may name its photograph before it has been taken.
	if (!FPackageName::DoesPackageExist(Path.GetLongPackageName()))
	{
		return;
	}
	Path.LoadAsync(FLoadSoftObjectPathAsyncDelegate::CreateWeakLambda(this, [this](const FSoftObjectPath&, UObject* Loaded)
	{
		UTexture2D* Photo = Cast<UTexture2D>(Loaded);
		if (!Photo)
		{
			return;
		}
		// Its own shape, which the box scales to cover the screen. Not GetSizeX: a texture still being built says 32.
		const FIntPoint Imported = Photo->GetImportedSize();
		ResultsViewImage->SetBrushFromTexture(Photo);
		ResultsViewImage->SetDesiredSizeOverride(Imported.X > 0 && Imported.Y > 0 ? FVector2D(Imported) : FVector2D(2400.f, 1080.f));
		bResultsViewReady = true;
		UpdateBackdrop();
	}));
}

void UMatchOverlayWidget::UpdateBackdrop()
{
	const bool bPhoto = Screen == EScreen::Results && bResultsViewReady;
	SetShown(ResultsView, bPhoto);
	if (Backdrop)
	{
		// The pre-match screens hide the arena. The results and settings dim it for reading; the menu barely does. The
		// photograph was chosen for this, so it is let through a little more than whatever the camera last faced.
		const float Opacity = Mode == EMatchOverlayMode::PreMatch ? 0.9f : Screen == EScreen::Menu ? 0.35f : bPhoto ? 0.72f : 0.8f;
		Backdrop->SetBrushColor(FLinearColor(IronveilUIStyle::BackdropColor.R, IronveilUIStyle::BackdropColor.G, IronveilUIStyle::BackdropColor.B, Opacity));
	}
}

void UMatchOverlayWidget::ApplyScreen(EScreen NewScreen, EMatchOverlayMode NewMode)
{
	const bool bChanged = NewScreen != Screen;
	if (bChanged)
	{
		EndMatchTap.Forget();
	}
	Screen = NewScreen;
	Mode = NewMode;

	if (Mode == EMatchOverlayMode::Hidden)
	{
		SetVisibility(ESlateVisibility::Collapsed);
		return;
	}
	SetVisibility(IsInteractive() ? ESlateVisibility::Visible : ESlateVisibility::HitTestInvisible);

	UpdateBackdrop();

	const bool bResults = Screen == EScreen::Results;
	SetShown(Spinner, Screen == EScreen::Lobby && bLobbyWaiting);
	SetShown(SubtitleText, Screen == EScreen::Lobby || Screen == EScreen::Countdown);
	// The results have their own headline; the results table is tall, so there the short title stands in for it.
	SetShown(TitleText, Screen == EScreen::Lobby || Screen == EScreen::Countdown || (bResults && bResultsShowScoreboard));
	SetShown(DetailText, Screen == EScreen::Lobby || Screen == EScreen::Countdown);
	SetShown(SummaryBody, bResults && !bResultsShowScoreboard);
	if (ResultsButtons)
	{
		// Never switched again while the results stand: a row whose visibility changed while the screen was being drawn was missing
		// from the picture. What it must not take in its first moment, HandleResultsPressed turns away.
		ResultsButtons->SetVisibility(bResults ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	}
	SetShown(Roster, Screen == EScreen::Lobby || (bResults && bResultsShowScoreboard));
	SetShown(StatusText, bResults && StatusText && !StatusText->GetText().IsEmpty());
	if (SettingsPanel && Screen != EScreen::Settings)
	{
		SettingsPanel->Leave();
	}
	SetShown(SettingsPanel, Screen == EScreen::Settings);
	SetShown(MenuShade, Screen == EScreen::Menu);
	SetShown(MenuColumn, Screen == EScreen::Menu);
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
		// Not known until it replicates, and never for someone who only watched: the words close up without it.
		PlacementValue->SetText(FText::Format(LOCTEXT("PlacementValue", "#{0}"), ShownResults.Placement));
		// Every figure is as wide as the next, so a leading 1 stands away from its sign; at this size it reads "# 1".
		FSlateFontInfo PlacementFont = IronveilUIStyle::GetFont(IronveilUIStyle::ETextStyle::Hero);
		PlacementFont.LetterSpacing = FString::FromInt(ShownResults.Placement).StartsWith(TEXT("1")) ? LeadingOneSpacing : PlacementFont.LetterSpacing;
		PlacementValue->SetFont(PlacementFont);
		SetShown(PlacementValue, ShownResults.Placement > 0);
	}
	if (EliminationsValue)
	{
		EliminationsValue->SetText(FText::AsNumber(FMath::RoundToInt(ShownResults.Eliminations * Alpha)));
	}
	if (DamageValue)
	{
		DamageValue->SetText(FText::AsNumber(FMath::RoundToInt(ShownResults.Damage * Alpha)));
	}
	if (HeadshotsValue)
	{
		HeadshotsValue->SetText(FText::AsNumber(FMath::RoundToInt(ShownResults.Headshots * Alpha)));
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
		// The menu comes in from its edge, everything else rises into place.
		const float Shown = IronveilUIMotion::EaseOutCubic(EntranceTween.Alpha());
		if (ContentColumn)
		{
			ContentColumn->SetRenderOpacity(Shown);
			ContentColumn->SetRenderTranslation(FVector2D(0.f, OverlaySlide * (1.f - Shown)));
		}
		if (MenuColumn)
		{
			MenuColumn->SetRenderOpacity(Shown);
			MenuColumn->SetRenderTranslation(FVector2D(-OverlaySlide * (1.f - Shown), 0.f));
		}
	}

	if (Screen == EScreen::Countdown && SubtitleText && !CountdownPop.IsFinished())
	{
		CountdownPop.Advance(InDeltaTime);
		const float Alpha = CountdownPop.Alpha();
		SubtitleText->SetRenderScale(FVector2D(FMath::Lerp(1.25f, 1.f, IronveilUIMotion::EaseOutCubic(Alpha))));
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

	if (Screen == EScreen::Results && ResultsSettleLeft > 0.f)
	{
		// A long first frame, with the photograph to load, does not use it up.
		ResultsSettleLeft -= FMath::Min(InDeltaTime, ResultsSettleSeconds * 0.1f);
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

	EndMatchTap.Advance(InDeltaTime);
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

void UMatchOverlayWidget::HandleResultsPressed()
{
	bResultsPressedEarly = ResultsSettleLeft > 0.f;
}

bool UMatchOverlayWidget::IsEarlyResultsTap() const
{
	return Screen == EScreen::Results && bResultsPressedEarly;
}

void UMatchOverlayWidget::HandleRestartClicked()
{
	if (IsEarlyResultsTap())
	{
		return;
	}
	// The results' buttons come here too; there the match is over and nothing is lost.
	if (Screen != EScreen::Menu || EndMatchTap.IsConfirmed(RestartButton, LOCTEXT("RestartConfirm", "Confirm restart")))
	{
		OnRestartRequested.Broadcast();
	}
}

void UMatchOverlayWidget::HandleMainMenuClicked()
{
	if (IsEarlyResultsTap())
	{
		return;
	}
	if (Screen != EScreen::Menu || EndMatchTap.IsConfirmed(MainMenuButton, LOCTEXT("MainMenuConfirm", "Confirm leave")))
	{
		OnMainMenuRequested.Broadcast();
	}
}

void UMatchOverlayWidget::HandleQuitClicked()
{
	if (!IsEarlyResultsTap())
	{
		OnQuitRequested.Broadcast();
	}
}

void UMatchOverlayWidget::HandleScoreboardClicked()
{
	if (IsEarlyResultsTap())
	{
		return;
	}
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

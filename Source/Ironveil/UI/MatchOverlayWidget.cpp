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
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "UI/IronveilUIStyle.h"

#define LOCTEXT_NAMESPACE "IronveilMatchOverlay"

namespace
{
	constexpr float SpinnerDegreesPerSecond = 300.f;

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
	if (MainMenuButton)
	{
		MainMenuButton->OnClicked.AddDynamic(this, &ThisClass::HandleMainMenuClicked);
	}
	if (QuitButton)
	{
		QuitButton->OnClicked.AddDynamic(this, &ThisClass::HandleQuitClicked);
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
	AddToCanvas(Content, Column, FAnchors(0.5f), FVector2D(0.5f), FVector2D::ZeroVector);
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

	// Results: placement and eliminations side by side.
	UHorizontalBox* Stats = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	UTextBlock* PlacementValueText = nullptr;
	UTextBlock* PlacementDetailText = nullptr;
	Stats->AddChildToHorizontalBox(BuildStatCard(IronveilIcons::Trophy, LOCTEXT("Placement", "Placement"), PlacementValueText, PlacementDetailText))
		->SetPadding(FMargin(0.f, 0.f, 10.f, 0.f));
	UTextBlock* EliminationsValueText = nullptr;
	UTextBlock* EliminationsDetailText = nullptr;
	Stats->AddChildToHorizontalBox(BuildStatCard(IronveilIcons::Medal, LOCTEXT("Eliminations", "Eliminations"), EliminationsValueText, EliminationsDetailText))
		->SetPadding(FMargin(10.f, 0.f, 0.f, 0.f));
	PlacementValue = PlacementValueText;
	PlacementDetail = PlacementDetailText;
	EliminationsValue = EliminationsValueText;
	EliminationsDetail = EliminationsDetailText;
	StatsRow = Stats;
	AddCentered(Stats, 28.f);

	constexpr float ButtonWidth = 340.f;
	ResumeButton = MakeButton(WidgetTree, LOCTEXT("Resume", "Resume"), EButtonStyle::Primary, IronveilIcons::Play, ButtonWidth);
	AddCentered(ResumeButton, 32.f);
	PlayAgainButton = MakeButton(WidgetTree, LOCTEXT("PlayAgain", "Play again"), EButtonStyle::Primary, IronveilIcons::Replay, ButtonWidth);
	AddCentered(PlayAgainButton, 32.f);
	RestartButton = MakeButton(WidgetTree, LOCTEXT("Restart", "Restart match"), EButtonStyle::Secondary, IronveilIcons::Replay, ButtonWidth);
	AddCentered(RestartButton, 12.f);
	MainMenuButton = MakeButton(WidgetTree, LOCTEXT("MainMenu", "Main menu"), EButtonStyle::Secondary, IronveilIcons::Home, ButtonWidth);
	AddCentered(MainMenuButton, 12.f);
	QuitButton = MakeButton(WidgetTree, LOCTEXT("Quit", "Quit to desktop"), EButtonStyle::Secondary, IronveilIcons::Power, ButtonWidth);
	AddCentered(QuitButton, 12.f);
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

void UMatchOverlayWidget::ShowWaitingForPlayers(int32 PlayersConnected, int32 PlayersNeeded)
{
	if (Screen != EScreen::Waiting)
	{
		SetTitle(LOCTEXT("WaitingTitle", "Waiting for Players"), IronveilUIStyle::TextColor, false);
		if (DetailText)
		{
			DetailText->SetText(LOCTEXT("WaitingDetail", "The match starts when enough players have joined."));
		}
		if (SubtitleText)
		{
			SubtitleText->SetColorAndOpacity(FSlateColor(IronveilUIStyle::TextColor));
			SubtitleText->SetFont(IronveilUIStyle::GetFont(IronveilUIStyle::ETextStyle::Heading));
		}
		ApplyScreen(EScreen::Waiting, EMatchOverlayMode::PreMatch);
	}
	if (SubtitleText)
	{
		SubtitleText->SetText(FText::Format(LOCTEXT("PlayersFormat", "{0} / {1} players"), PlayersConnected, FMath::Max(PlayersNeeded, 1)));
	}
}

void UMatchOverlayWidget::ShowMenu()
{
	if (Screen == EScreen::Menu)
	{
		return;
	}
	SetTitle(LOCTEXT("MenuTitle", "Match Menu"), IronveilUIStyle::TextColor, false);
	if (DetailText)
	{
		DetailText->SetText(LOCTEXT("MenuDetail", "The match keeps running while this menu is open."));
	}
	ApplyScreen(EScreen::Menu, EMatchOverlayMode::Menu);
}

void UMatchOverlayWidget::ShowResults(const FMatchResultsView& Results)
{
	using namespace IronveilUIStyle;

	const FLinearColor Color = Results.bVictory ? AccentColor : DangerColor;
	SetTitle(Results.bVictory ? LOCTEXT("Victory", "Victory") : LOCTEXT("Defeat", "Defeat"), Color, true);
	if (TitleGlow)
	{
		TitleGlow->SetColorAndOpacity(FLinearColor(Color.R, Color.G, Color.B, 0.35f));
	}
	if (DetailText)
	{
		DetailText->SetText(Results.bVictory
			? LOCTEXT("VictoryDetail", "Last team standing.")
			: LOCTEXT("DefeatDetail", "You were eliminated. Regroup and try again."));
	}
	ShownResults = Results;
	if (PlacementDetail)
	{
		PlacementDetail->SetText(Results.ParticipantCount > 0
			? FText::Format(LOCTEXT("PlacementOf", "of {0}"), Results.ParticipantCount)
			: FText::GetEmpty());
	}

	// A rebuild for late-arriving placement or kills replays the reveal.
	Screen = EScreen::None;
	ApplyScreen(EScreen::Results, EMatchOverlayMode::Results);
	CountUpTween.Restart();
	UpdateResultsCountUp();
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
		// The pre-match screens hide the arena; the menu and results let it show through.
		const float Opacity = Mode == EMatchOverlayMode::PreMatch ? 0.9f : 0.72f;
		Backdrop->SetBrushColor(FLinearColor(IronveilUIStyle::BackdropColor.R, IronveilUIStyle::BackdropColor.G, IronveilUIStyle::BackdropColor.B, Opacity));
	}

	SetShown(Spinner, Screen == EScreen::Waiting);
	SetShown(SubtitleText, Screen == EScreen::Waiting || Screen == EScreen::Countdown);
	SetShown(StatsRow, Screen == EScreen::Results);
	SetShown(TitleGlow, Screen == EScreen::Results);
	SetButtonShown(ResumeButton, Screen == EScreen::Menu);
	SetButtonShown(RestartButton, Screen == EScreen::Menu);
	SetButtonShown(PlayAgainButton, Screen == EScreen::Results);
	SetButtonShown(MainMenuButton, IsInteractive());
	SetButtonShown(QuitButton, IsInteractive());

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
}

void UMatchOverlayWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);

	if (Mode == EMatchOverlayMode::Hidden)
	{
		return;
	}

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

	if (Screen == EScreen::Waiting && Spinner)
	{
		SpinnerAngle = FMath::Fmod(SpinnerAngle + SpinnerDegreesPerSecond * InDeltaTime, 360.f);
		Spinner->SetRenderTransformAngle(SpinnerAngle);
	}

	if (Screen == EScreen::Results && !CountUpTween.IsFinished())
	{
		CountUpTween.Advance(InDeltaTime);
		UpdateResultsCountUp();
	}

	IronveilUIStyle::UpdatePressFeedback(ResumeButton, InDeltaTime);
	IronveilUIStyle::UpdatePressFeedback(RestartButton, InDeltaTime);
	IronveilUIStyle::UpdatePressFeedback(PlayAgainButton, InDeltaTime);
	IronveilUIStyle::UpdatePressFeedback(MainMenuButton, InDeltaTime);
	IronveilUIStyle::UpdatePressFeedback(QuitButton, InDeltaTime);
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

#undef LOCTEXT_NAMESPACE

#include "UI/MatchOverlayWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/CanvasPanel.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "UI/IronveilUIStyle.h"

#define LOCTEXT_NAMESPACE "IronveilMatchOverlay"

namespace
{
	void SetButtonVisible(UButton* Button, bool bVisible)
	{
		if (Button)
		{
			Button->SetVisibility(bVisible ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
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
	if (MainMenuButton)
	{
		MainMenuButton->OnClicked.AddDynamic(this, &ThisClass::HandleMainMenuClicked);
	}
	if (QuitButton)
	{
		QuitButton->OnClicked.AddDynamic(this, &ThisClass::HandleQuitClicked);
	}

	ApplyMode(EMatchOverlayMode::Hidden);
}

void UMatchOverlayWidget::BuildDefaultLayout()
{
	using namespace IronveilUIStyle;

	UCanvasPanel* Root = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("Root"));
	WidgetTree->RootWidget = Root;

	Backdrop = MakePanel(WidgetTree, FLinearColor(0.f, 0.f, 0.f, 0.6f));
	AddFullScreen(Root, Backdrop);

	UBorder* Panel = MakePanel(WidgetTree);
	Panel->SetPadding(FMargin(48.f, 36.f));
	AddToCanvas(Root, Panel, FAnchors(0.5f), FVector2D(0.5f), FVector2D::ZeroVector);

	UVerticalBox* Column = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	Panel->SetContent(Column);

	auto AddCentered = [Column](UWidget* Child, float TopPadding)
	{
		UVerticalBoxSlot* ChildSlot = Column->AddChildToVerticalBox(Child);
		ChildSlot->SetHorizontalAlignment(HAlign_Center);
		ChildSlot->SetPadding(FMargin(0.f, TopPadding, 0.f, 0.f));
	};

	TitleText = MakeText(WidgetTree, FText::GetEmpty(), 48, TextColor, /*bBold*/ true);
	AddCentered(TitleText, 0.f);
	SubtitleText = MakeText(WidgetTree, FText::GetEmpty(), 22);
	SubtitleText->SetJustification(ETextJustify::Center);
	AddCentered(SubtitleText, 8.f);
	DetailText = MakeText(WidgetTree, FText::GetEmpty(), 18, MutedTextColor);
	DetailText->SetJustification(ETextJustify::Center);
	AddCentered(DetailText, 6.f);

	ResumeButton = MakeButton(WidgetTree, LOCTEXT("Resume", "Resume"));
	AddCentered(ResumeButton, 28.f);
	RestartButton = MakeButton(WidgetTree, LOCTEXT("Restart", "Restart match"));
	AddCentered(RestartButton, 10.f);
	MainMenuButton = MakeButton(WidgetTree, LOCTEXT("MainMenu", "Main menu"));
	AddCentered(MainMenuButton, 10.f);
	QuitButton = MakeButton(WidgetTree, LOCTEXT("Quit", "Quit to desktop"));
	AddCentered(QuitButton, 10.f);
}

void UMatchOverlayWidget::SetContent(const FText& Title, const FLinearColor& TitleColor, const FText& Subtitle, const FText& Detail)
{
	if (TitleText)
	{
		TitleText->SetText(Title);
		TitleText->SetColorAndOpacity(FSlateColor(TitleColor));
	}
	if (SubtitleText)
	{
		SubtitleText->SetText(Subtitle);
	}
	if (DetailText)
	{
		DetailText->SetText(Detail);
		DetailText->SetVisibility(Detail.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	}
}

void UMatchOverlayWidget::ShowPreMatch(int32 SecondsRemaining)
{
	SetContent(LOCTEXT("PreMatchTitle", "Match Starting"), IronveilUIStyle::TextColor,
		FText::AsNumber(SecondsRemaining),
		LOCTEXT("PreMatchDetail", "Eliminate every hostile. You have one life."));
	ApplyMode(EMatchOverlayMode::PreMatch);
}

void UMatchOverlayWidget::ShowWaitingForPlayers()
{
	SetContent(LOCTEXT("WaitingTitle", "Waiting for Players"), IronveilUIStyle::TextColor,
		FText::GetEmpty(),
		LOCTEXT("WaitingDetail", "The match starts when enough players have joined."));
	ApplyMode(EMatchOverlayMode::PreMatch);
}

void UMatchOverlayWidget::ShowMenu()
{
	SetContent(LOCTEXT("MenuTitle", "Match Menu"), IronveilUIStyle::TextColor,
		LOCTEXT("MenuSubtitle", "The match keeps running while this menu is open."),
		FText::GetEmpty());
	ApplyMode(EMatchOverlayMode::Menu);
}

void UMatchOverlayWidget::ShowResults(const FText& Title, const FLinearColor& TitleColor, const FText& Subtitle, const FText& Detail)
{
	SetContent(Title, TitleColor, Subtitle, Detail);
	ApplyMode(EMatchOverlayMode::Results);
}

void UMatchOverlayWidget::Hide()
{
	ApplyMode(EMatchOverlayMode::Hidden);
}

void UMatchOverlayWidget::ApplyMode(EMatchOverlayMode NewMode)
{
	Mode = NewMode;

	switch (Mode)
	{
	case EMatchOverlayMode::Hidden:
		SetVisibility(ESlateVisibility::Collapsed);
		return;
	case EMatchOverlayMode::PreMatch:
		SetVisibility(ESlateVisibility::HitTestInvisible);
		break;
	case EMatchOverlayMode::Menu:
	case EMatchOverlayMode::Results:
		SetVisibility(ESlateVisibility::Visible);
		break;
	}

	if (Backdrop)
	{
		Backdrop->SetBrushColor(FLinearColor(0.f, 0.f, 0.f, Mode == EMatchOverlayMode::PreMatch ? 0.85f : 0.6f));
	}
	SetButtonVisible(ResumeButton, Mode == EMatchOverlayMode::Menu);
	SetButtonVisible(RestartButton, IsInteractive());
	SetButtonVisible(MainMenuButton, IsInteractive());
	SetButtonVisible(QuitButton, IsInteractive());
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

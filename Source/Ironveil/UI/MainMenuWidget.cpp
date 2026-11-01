#include "UI/MainMenuWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/CanvasPanel.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "UI/IronveilUIStyle.h"
#include "UI/TouchControls.h"

#define LOCTEXT_NAMESPACE "IronveilMainMenu"

void UMainMenuWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();

	// AFrontendHUD focuses this widget in UI-only input mode; focusability is read when the Slate widget is built.
	SetIsFocusable(true);

	if (!WidgetTree->RootWidget)
	{
		BuildDefaultLayout();
	}

	if (StartMatchButton)
	{
		StartMatchButton->OnClicked.AddDynamic(this, &ThisClass::HandleStartClicked);
	}
	if (QuitButton)
	{
		QuitButton->OnClicked.AddDynamic(this, &ThisClass::HandleQuitClicked);
	}
}

void UMainMenuWidget::BuildDefaultLayout()
{
	using namespace IronveilUIStyle;

	UCanvasPanel* Root = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("Root"));
	WidgetTree->RootWidget = Root;

	AddFullScreen(Root, MakePanel(WidgetTree, FLinearColor(0.03f, 0.035f, 0.045f, 1.f)));

	UVerticalBox* Column = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	AddToCanvas(Root, Column, FAnchors(0.5f), FVector2D(0.5f), FVector2D::ZeroVector);

	auto AddCentered = [Column](UWidget* Child, float TopPadding)
	{
		UVerticalBoxSlot* ChildSlot = Column->AddChildToVerticalBox(Child);
		ChildSlot->SetHorizontalAlignment(HAlign_Center);
		ChildSlot->SetPadding(FMargin(0.f, TopPadding, 0.f, 0.f));
	};

	AddCentered(MakeText(WidgetTree, LOCTEXT("Title", "Ironveil"), 72, TextColor, /*bBold*/ true), 0.f);
	AddCentered(MakeText(WidgetTree, LOCTEXT("Subtitle", "Prototype: test range"), 20, MutedTextColor), 4.f);

	StartMatchButton = MakeButton(WidgetTree, LOCTEXT("StartMatch", "Start match"));
	AddCentered(StartMatchButton, 48.f);
	QuitButton = MakeButton(WidgetTree, LOCTEXT("Quit", "Quit"));
	AddCentered(QuitButton, 12.f);

	const FText ControlsText = IronveilTouchControls::ShouldShow()
		? LOCTEXT("TouchControls", "Left stick move  |  Drag on the right to look  |  On-screen buttons fire, aim, sprint, jump and reload")
		: LOCTEXT("Controls", "WASD move  |  Mouse look  |  Shift sprint  |  Space jump  |  RMB aim  |  LMB fire  |  R reload  |  Esc or M menu");
	UTextBlock* Controls = MakeText(WidgetTree, ControlsText, 14, MutedTextColor);
	AddCentered(Controls, 48.f);
}

void UMainMenuWidget::HandleStartClicked()
{
	OnStartMatchRequested.Broadcast();
}

void UMainMenuWidget::HandleQuitClicked()
{
	OnQuitRequested.Broadcast();
}

#undef LOCTEXT_NAMESPACE

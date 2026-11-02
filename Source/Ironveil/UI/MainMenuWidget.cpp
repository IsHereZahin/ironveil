#include "UI/MainMenuWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/CanvasPanel.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Image.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "UI/IronveilUIStyle.h"
#include "UI/TouchHUDWidget.h"

#define LOCTEXT_NAMESPACE "IronveilMainMenu"

namespace
{
	constexpr float IntroDuration = 0.55f;
	constexpr float MenuLeftMargin = 140.f;
	constexpr float MenuButtonWidth = 380.f;
}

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

	// Keeps the menu readable over the moving scene: dark on the left where the menu sits, and along the bottom.
	const FLinearColor Shade(BackdropColor.R, BackdropColor.G, BackdropColor.B, 0.94f);
	AddFullScreen(Root, MakeImage(WidgetTree, EIronveilUITexture::HorizontalFade, FVector2D(256.f, 4.f), Shade));
	AddFullScreen(Root, MakeImage(WidgetTree, EIronveilUITexture::VerticalFade, FVector2D(4.f, 256.f), Shade * FLinearColor(1.f, 1.f, 1.f, 0.75f)));
	UCanvasPanel* Content = AddSafeCanvas(WidgetTree, Root);

	UVerticalBox* Column = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	AddToCanvas(Content, Column, FAnchors(0.f, 0.5f), FVector2D(0.f, 0.5f), FVector2D(MenuLeftMargin, -10.f));
	auto AddRow = [Column](UWidget* Child, float TopPadding)
	{
		UVerticalBoxSlot* RowSlot = Column->AddChildToVerticalBox(Child);
		RowSlot->SetHorizontalAlignment(HAlign_Left);
		RowSlot->SetPadding(FMargin(0.f, TopPadding, 0.f, 0.f));
	};

	UTextBlock* Eyebrow = MakeText(WidgetTree, LOCTEXT("Eyebrow", "Tactical arena shooter"), ETextStyle::Caption, AccentColor);
	AddRow(Eyebrow, 0.f);
	AddIntro(Eyebrow, 0.05f);

	UTextBlock* Wordmark = MakeText(WidgetTree, LOCTEXT("Title", "Ironveil"), ETextStyle::Hero);
	AddRow(Wordmark, 0.f);
	AddIntro(Wordmark, 0.12f);

	USizeBox* UnderlineSize = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
	UnderlineSize->SetWidthOverride(150.f);
	UnderlineSize->SetHeightOverride(6.f);
	UBorder* UnderlineBar = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
	UnderlineBar->SetBrush(FSlateRoundedBoxBrush(AccentColor, 3.f));
	UnderlineSize->AddChild(UnderlineBar);
	UnderlineSize->SetRenderTransformPivot(FVector2D(0.f, 0.5f));
	UnderlineSize->SetRenderScale(FVector2D(0.001f, 1.f));
	AddRow(UnderlineSize, 6.f);
	Underline = UnderlineSize;
	UnderlineTween = FUITween(0.6f, 0.3f);

	UTextBlock* Tagline = MakeText(WidgetTree, LOCTEXT("Tagline", "One life. Every shot counts. Be the last one standing."), ETextStyle::Body, MutedTextColor);
	AddRow(Tagline, 22.f);
	AddIntro(Tagline, 0.24f);

	StartMatchButton = MakeButton(WidgetTree, LOCTEXT("Play", "Play"), EButtonStyle::Primary, IronveilIcons::Play, MenuButtonWidth);
	AddRow(StartMatchButton, 56.f);
	AddIntro(StartMatchButton, 0.34f);

	QuitButton = MakeButton(WidgetTree, LOCTEXT("Quit", "Quit"), EButtonStyle::Secondary, IronveilIcons::Power, MenuButtonWidth);
	AddRow(QuitButton, 14.f);
	AddIntro(QuitButton, 0.42f);

	// Controls hint, bottom left.
	const bool bTouch = IronveilTouchControls::ShouldShow();
	UHorizontalBox* Hint = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	UHorizontalBoxSlot* HintIconSlot = Hint->AddChildToHorizontalBox(MakeIcon(WidgetTree, bTouch ? IronveilIcons::Touch : IronveilIcons::Keyboard, 22.f, MutedTextColor));
	HintIconSlot->SetVerticalAlignment(VAlign_Center);
	HintIconSlot->SetPadding(FMargin(0.f, 0.f, 10.f, 0.f));
	const FText HintText = bTouch
		? LOCTEXT("TouchControls", "Stick to move, push it up to lock sprint  ·  Drag the right side to look  ·  Drag Fire to aim while shooting")
		: LOCTEXT("Controls", "WASD move  ·  Mouse look  ·  Shift sprint  ·  Space jump  ·  RMB aim  ·  LMB fire  ·  R reload  ·  Esc menu");
	Hint->AddChildToHorizontalBox(MakeText(WidgetTree, HintText, ETextStyle::Label, MutedTextColor))->SetVerticalAlignment(VAlign_Center);
	AddToCanvas(Content, Hint, FAnchors(0.f, 1.f), FVector2D(0.f, 1.f), FVector2D(MenuLeftMargin, -48.f));
	AddIntro(Hint, 0.55f, 0.f);

	UTextBlock* Build = MakeText(WidgetTree, LOCTEXT("Build", "Prototype build"), ETextStyle::Caption, MutedTextColor);
	AddToCanvas(Content, Build, FAnchors(1.f, 1.f), FVector2D(1.f, 1.f), FVector2D(-56.f, -48.f));
	AddIntro(Build, 0.6f, 0.f);
}

void UMainMenuWidget::AddIntro(UWidget* Widget, float Delay, float Distance)
{
	FIntroItem& Item = IntroItems.AddDefaulted_GetRef();
	Item.Widget = Widget;
	Item.Tween = FUITween(IntroDuration, Delay);
	Item.Distance = Distance;
	Widget->SetRenderOpacity(0.f);
}

void UMainMenuWidget::NativeConstruct()
{
	Super::NativeConstruct();

	// Replays the intro each time the menu is shown.
	for (FIntroItem& Item : IntroItems)
	{
		Item.Tween.Restart();
	}
	UnderlineTween.Restart();
}

void UMainMenuWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);

	for (FIntroItem& Item : IntroItems)
	{
		UWidget* Widget = Item.Widget.Get();
		if (!Widget || Item.Tween.IsFinished())
		{
			continue;
		}
		Item.Tween.Advance(InDeltaTime);
		const float Eased = IronveilUIMotion::EaseOutCubic(Item.Tween.Alpha());
		Widget->SetRenderOpacity(Eased);
		Widget->SetRenderTranslation(FVector2D(-Item.Distance * (1.f - Eased), 0.f));
	}

	if (UWidget* UnderlineWidget = Underline.Get(); UnderlineWidget && !UnderlineTween.IsFinished())
	{
		UnderlineTween.Advance(InDeltaTime);
		UnderlineWidget->SetRenderScale(FVector2D(FMath::Max(IronveilUIMotion::EaseOutCubic(UnderlineTween.Alpha()), 0.001f), 1.f));
	}

	IronveilUIStyle::UpdatePressFeedback(StartMatchButton, InDeltaTime);
	IronveilUIStyle::UpdatePressFeedback(QuitButton, InDeltaTime);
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

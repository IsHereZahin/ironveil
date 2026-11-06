#include "UI/MainMenuWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Brushes/SlateRoundedBoxBrush.h"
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
#include "Core/IronveilSettings.h"
#include "Engine/Texture2D.h"
#include "Player/IronveilUserSettings.h"
#include "UI/IronveilUIStyle.h"
#include "UI/SettingsPanelWidget.h"
#include "UI/TouchHUDWidget.h"

#define LOCTEXT_NAMESPACE "IronveilMainMenu"

namespace
{
	constexpr float LobbyIntroDuration = 0.55f;
	constexpr float LobbyMargin = 48.f;
	constexpr float LobbyCardWidth = 600.f;
	constexpr float LobbyPictureSize = 210.f;
	constexpr float LobbySideButtonWidth = 300.f;

	/** Material Icons. */
	constexpr TCHAR LobbyMapGlyph = 0xE55B;      // map
	constexpr TCHAR LobbyHelpGlyph = 0xE887;     // help
	constexpr TCHAR LobbyCloseGlyph = 0xE5CD;    // close
	constexpr TCHAR LobbyBotsGlyph = 0xE7FC;     // people

	USizeBox* LobbySized(UWidgetTree* Tree, UWidget* Child, const FVector2D& Size)
	{
		USizeBox* Box = Tree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
		if (Size.X > 0.f)
		{
			Box->SetWidthOverride(Size.X);
		}
		if (Size.Y > 0.f)
		{
			Box->SetHeightOverride(Size.Y);
		}
		Box->SetContent(Child);
		return Box;
	}

	FText LobbyModeName(EIronveilTeamMode Mode)
	{
		switch (Mode)
		{
		case EIronveilTeamMode::Teams: return LOCTEXT("ModeTeams", "Teams");
		case EIronveilTeamMode::Coop: return LOCTEXT("ModeCoop", "Co-op");
		default: return LOCTEXT("ModeFreeForAll", "Solo");
		}
	}
}

void UMainMenuWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();

	// AFrontendHUD focuses this widget in UI-only input mode; focusability is read when the Slate widget is built.
	SetIsFocusable(true);
	const UIronveilSettings* Settings = GetDefault<UIronveilSettings>();
	SelectedMap = Settings->PlayableMaps.Num() > 0 ? 0 : INDEX_NONE;

	if (!WidgetTree->RootWidget)
	{
		BuildDefaultLayout();
	}
	ShowSelection();
}

void UMainMenuWidget::BuildDefaultLayout()
{
	using namespace IronveilUIStyle;

	UCanvasPanel* Root = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("Root"));
	WidgetTree->RootWidget = Root;

	// Shade the edges where the cards sit, keeping the hero on the stage clear in the middle.
	const FLinearColor Shade(BackdropColor.R, BackdropColor.G, BackdropColor.B, 0.78f);
	AddFullScreen(Root, MakeImage(WidgetTree, EIronveilUITexture::HorizontalFade, FVector2D(256.f, 4.f), Shade * FLinearColor(1.f, 1.f, 1.f, 0.7f)));
	UImage* RightShade = MakeImage(WidgetTree, EIronveilUITexture::HorizontalFade, FVector2D(256.f, 4.f), Shade);
	RightShade->SetRenderScale(FVector2D(-1.f, 1.f));
	AddFullScreen(Root, RightShade);
	AddFullScreen(Root, MakeImage(WidgetTree, EIronveilUITexture::VerticalFade, FVector2D(4.f, 256.f), Shade * FLinearColor(1.f, 1.f, 1.f, 0.6f)));
	UCanvasPanel* Content = AddSafeCanvas(WidgetTree, Root);

	// Top: the player's card at the left, the wordmark in the middle, quit at the right.
	UWidget* PlayerCard = BuildPlayerCard();
	AddToCanvas(Content, PlayerCard, FAnchors(0.f, 0.f), FVector2D(0.f, 0.f), FVector2D(LobbyMargin, 34.f));
	AddIntro(PlayerCard, 0.05f);

	UVerticalBox* Brand = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	UTextBlock* Wordmark = MakeText(WidgetTree, LOCTEXT("Title", "Ironveil"), ETextStyle::Title);
	Brand->AddChildToVerticalBox(Wordmark)->SetHorizontalAlignment(HAlign_Center);
	UBorder* Underline = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
	Underline->SetBrush(FSlateRoundedBoxBrush(AccentColor, 2.f));
	Brand->AddChildToVerticalBox(LobbySized(WidgetTree, Underline, FVector2D(90.f, 4.f)))->SetHorizontalAlignment(HAlign_Center);
	AddToCanvas(Content, Brand, FAnchors(0.5f, 0.f), FVector2D(0.5f, 0.f), FVector2D(0.f, 34.f));
	AddIntro(Brand, 0.1f, 0.f);

	QuitButton = MakeButton(WidgetTree, LOCTEXT("Quit", "Quit"), EButtonStyle::Secondary, IronveilIcons::Power, 160.f);
	QuitButton->OnClicked.AddDynamic(this, &ThisClass::HandleQuitClicked);
	AllButtons.Add(QuitButton);
	AddToCanvas(Content, QuitButton, FAnchors(1.f, 0.f), FVector2D(1.f, 0.f), FVector2D(-LobbyMargin, 40.f));
	AddIntro(QuitButton, 0.12f, -48.f);

	// Left: help and settings.
	UVerticalBox* Side = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	UButton* HowToPlayButton = MakeButton(WidgetTree, LOCTEXT("HowToPlay", "How to play"), EButtonStyle::Secondary, LobbyHelpGlyph, LobbySideButtonWidth);
	HowToPlayButton->OnClicked.AddDynamic(this, &ThisClass::HandleHowToPlay);
	AllButtons.Add(HowToPlayButton);
	Side->AddChildToVerticalBox(HowToPlayButton);
	UButton* SettingsButton = MakeButton(WidgetTree, LOCTEXT("Settings", "Settings"), EButtonStyle::Secondary, IronveilIcons::Settings, LobbySideButtonWidth);
	SettingsButton->OnClicked.AddDynamic(this, &ThisClass::HandleSettings);
	AllButtons.Add(SettingsButton);
	Side->AddChildToVerticalBox(SettingsButton)->SetPadding(FMargin(0.f, 14.f, 0.f, 0.f));
	AddToCanvas(Content, Side, FAnchors(0.f, 0.5f), FVector2D(0.f, 0.5f), FVector2D(LobbyMargin, 20.f));
	AddIntro(Side, 0.2f);

	// Right: the match card, and Start under it.
	UWidget* MatchCard = BuildMatchCard();
	AddToCanvas(Content, MatchCard, FAnchors(1.f, 0.5f), FVector2D(1.f, 0.5f), FVector2D(-LobbyMargin, -40.f));
	AddIntro(MatchCard, 0.25f, -48.f);
	UWidget* Start = BuildStartButton();
	AddToCanvas(Content, Start, FAnchors(1.f, 1.f), FVector2D(1.f, 1.f), FVector2D(-LobbyMargin, -42.f));
	AddIntro(Start, 0.35f, -48.f);

	// Bottom left: the controls in a line.
	const bool bTouch = IronveilTouchControls::ShouldShow();
	UHorizontalBox* Hint = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	UHorizontalBoxSlot* HintIconSlot = Hint->AddChildToHorizontalBox(MakeIcon(WidgetTree, bTouch ? IronveilIcons::Touch : IronveilIcons::Keyboard, 22.f, MutedTextColor));
	HintIconSlot->SetVerticalAlignment(VAlign_Center);
	HintIconSlot->SetPadding(FMargin(0.f, 0.f, 10.f, 0.f));
	const FText HintText = bTouch
		? LOCTEXT("TouchHint", "Stick to move  ·  Drag the right side to look  ·  Drag Fire to aim while shooting")
		: LOCTEXT("KeyHint", "WASD move  ·  Mouse look  ·  RMB aim  ·  LMB fire  ·  M map  ·  Esc menu");
	Hint->AddChildToHorizontalBox(MakeText(WidgetTree, HintText, ETextStyle::Label, MutedTextColor))->SetVerticalAlignment(VAlign_Center);
	AddToCanvas(Content, Hint, FAnchors(0.f, 1.f), FVector2D(0.f, 1.f), FVector2D(LobbyMargin, -48.f));
	AddIntro(Hint, 0.5f, 0.f);

	// Panels over everything, hidden until asked for.
	UBorder* ShadeFill = MakeFill(WidgetTree, FLinearColor(BackdropColor.R, BackdropColor.G, BackdropColor.B, 0.82f));
	AddFullScreen(Root, ShadeFill);
	ShadeFill->SetVisibility(ESlateVisibility::Collapsed);
	PanelShade = ShadeFill;
	HowToPlayPanel = BuildHowToPlay();
	AddToCanvas(Content, HowToPlayPanel, FAnchors(0.5f), FVector2D(0.5f), FVector2D::ZeroVector);
	HowToPlayPanel->SetVisibility(ESlateVisibility::Collapsed);
	SettingsPanel = WidgetTree->ConstructWidget<USettingsPanelWidget>(USettingsPanelWidget::StaticClass(), TEXT("SettingsPanel"));
	SettingsPanel->OnChanged.AddUObject(this, &ThisClass::HandleSettingsChanged);
	SettingsPanel->OnDone.AddUObject(this, &ThisClass::HandleSettingsDone);
	AddToCanvas(Content, SettingsPanel, FAnchors(0.5f), FVector2D(0.5f), FVector2D::ZeroVector);
	SettingsPanel->SetVisibility(ESlateVisibility::Collapsed);
}

UWidget* UMainMenuWidget::BuildPlayerCard()
{
	using namespace IronveilUIStyle;

	UBorder* Card = MakePanel(WidgetTree, EPanelStyle::Card);
	Card->SetPadding(FMargin(14.f, 12.f, 26.f, 12.f));
	UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	Card->SetContent(Row);

	UOverlay* Avatar = WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass());
	UImage* Disc = MakeImage(WidgetTree, EIronveilUITexture::SoftDisc, FVector2D(64.f), AccentColor);
	Avatar->AddChildToOverlay(Disc);
	UOverlaySlot* FaceSlot = Avatar->AddChildToOverlay(MakeIcon(WidgetTree, IronveilIcons::Person, 40.f, OnAccentColor));
	FaceSlot->SetHorizontalAlignment(HAlign_Center);
	FaceSlot->SetVerticalAlignment(VAlign_Center);
	Row->AddChildToHorizontalBox(Avatar)->SetVerticalAlignment(VAlign_Center);

	UVerticalBox* Text = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	PlayerNameText = MakeText(WidgetTree, LOCTEXT("DefaultName", "Player"), ETextStyle::Heading);
	Text->AddChildToVerticalBox(PlayerNameText);
	UHorizontalBox* Status = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	Status->AddChildToHorizontalBox(MakeImage(WidgetTree, EIronveilUITexture::SoftDisc, FVector2D(12.f), HealthColor))->SetVerticalAlignment(VAlign_Center);
	Status->AddChildToHorizontalBox(MakeText(WidgetTree, LOCTEXT("Ready", "Ready to deploy"), ETextStyle::Label, MutedTextColor))->SetPadding(FMargin(8.f, 0.f, 0.f, 0.f));
	Text->AddChildToVerticalBox(Status);
	UHorizontalBoxSlot* TextSlot = Row->AddChildToHorizontalBox(Text);
	TextSlot->SetVerticalAlignment(VAlign_Center);
	TextSlot->SetPadding(FMargin(16.f, 0.f, 0.f, 0.f));
	return Card;
}

UWidget* UMainMenuWidget::BuildMatchCard()
{
	using namespace IronveilUIStyle;

	UBorder* Card = MakePanel(WidgetTree, EPanelStyle::Card);
	Card->SetPadding(FMargin(28.f, 24.f, 28.f, 26.f));
	UVerticalBox* Column = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	Card->SetContent(LobbySized(WidgetTree, Column, FVector2D(LobbyCardWidth, 0.f)));

	// The map: its picture, then its name between the arrows and its description.
	UHorizontalBox* MapHeader = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	MapHeader->AddChildToHorizontalBox(MakeIcon(WidgetTree, LobbyMapGlyph, 24.f, AccentColor))->SetVerticalAlignment(VAlign_Center);
	MapHeader->AddChildToHorizontalBox(MakeText(WidgetTree, LOCTEXT("MapCaption", "Map"), ETextStyle::Caption, MutedTextColor))->SetPadding(FMargin(10.f, 0.f, 0.f, 0.f));
	Column->AddChildToVerticalBox(MapHeader);

	UHorizontalBox* MapRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	UOverlay* PictureFrame = WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass());
	UBorder* PictureBack = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
	PictureBack->SetBrush(MakeRoundedBrush(FLinearColor(0.02f, 0.03f, 0.05f, 1.f), SmallCornerRadius, Lighten(PanelColor, 0.3f), 1.5f));
	PictureFrame->AddChildToOverlay(PictureBack);
	MapPicture = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass());
	UOverlaySlot* PictureSlot = PictureFrame->AddChildToOverlay(MapPicture);
	PictureSlot->SetPadding(FMargin(3.f));
	PictureSlot->SetHorizontalAlignment(HAlign_Fill);
	PictureSlot->SetVerticalAlignment(VAlign_Fill);
	UTextBlock* Placeholder = MakeIcon(WidgetTree, LobbyMapGlyph, 80.f, MutedTextColor);
	UOverlaySlot* PlaceholderSlot = PictureFrame->AddChildToOverlay(Placeholder);
	PlaceholderSlot->SetHorizontalAlignment(HAlign_Center);
	PlaceholderSlot->SetVerticalAlignment(VAlign_Center);
	MapPlaceholder = Placeholder;
	MapRow->AddChildToHorizontalBox(LobbySized(WidgetTree, PictureFrame, FVector2D(LobbyPictureSize)));

	UVerticalBox* MapText = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	MapNameText = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Heading);
	MapText->AddChildToVerticalBox(MapNameText);
	MapDescriptionText = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Body, MutedTextColor);
	MapDescriptionText->SetAutoWrapText(true);
	UVerticalBoxSlot* DescriptionSlot = MapText->AddChildToVerticalBox(MapDescriptionText);
	DescriptionSlot->SetPadding(FMargin(0.f, 8.f, 0.f, 0.f));
	DescriptionSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	UHorizontalBox* Browse = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	UButton* Previous = MakeButton(WidgetTree, FText::GetEmpty(), EButtonStyle::Secondary, IronveilIcons::Previous, 0.f);
	Previous->OnClicked.AddDynamic(this, &ThisClass::HandlePreviousMap);
	AllButtons.Add(Previous);
	Browse->AddChildToHorizontalBox(Previous)->SetVerticalAlignment(VAlign_Center);
	MapCountText = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Label, MutedTextColor);
	UHorizontalBoxSlot* CountSlot = Browse->AddChildToHorizontalBox(MapCountText);
	CountSlot->SetVerticalAlignment(VAlign_Center);
	CountSlot->SetPadding(FMargin(14.f, 0.f, 14.f, 0.f));
	UButton* Next = MakeButton(WidgetTree, FText::GetEmpty(), EButtonStyle::Secondary, IronveilIcons::Next, 0.f);
	Next->OnClicked.AddDynamic(this, &ThisClass::HandleNextMap);
	AllButtons.Add(Next);
	Browse->AddChildToHorizontalBox(Next)->SetVerticalAlignment(VAlign_Center);
	MapText->AddChildToVerticalBox(Browse)->SetPadding(FMargin(0.f, 10.f, 0.f, 0.f));
	UHorizontalBoxSlot* MapTextSlot = MapRow->AddChildToHorizontalBox(MapText);
	MapTextSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	MapTextSlot->SetPadding(FMargin(20.f, 0.f, 0.f, 0.f));
	Column->AddChildToVerticalBox(MapRow)->SetPadding(FMargin(0.f, 14.f, 0.f, 0.f));

	Column->AddChildToVerticalBox(LobbySized(WidgetTree, MakeFill(WidgetTree, Lighten(PanelColor, 0.12f)), FVector2D(0.f, 1.f)))->SetPadding(FMargin(0.f, 22.f, 0.f, 20.f));

	// The mode: three chips, what the chosen one means, and who plays.
	UHorizontalBox* ModeHeader = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	ModeHeader->AddChildToHorizontalBox(MakeIcon(WidgetTree, LobbyBotsGlyph, 24.f, AccentColor))->SetVerticalAlignment(VAlign_Center);
	ModeHeader->AddChildToHorizontalBox(MakeText(WidgetTree, LOCTEXT("ModeCaption", "Mode"), ETextStyle::Caption, MutedTextColor))->SetPadding(FMargin(10.f, 0.f, 0.f, 0.f));
	Column->AddChildToVerticalBox(ModeHeader);
	UHorizontalBox* Modes = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	FreeForAllButton = MakeButton(WidgetTree, LobbyModeName(EIronveilTeamMode::FreeForAll), EButtonStyle::Secondary, 0, 0.f);
	TeamsButton = MakeButton(WidgetTree, LobbyModeName(EIronveilTeamMode::Teams), EButtonStyle::Secondary, 0, 0.f);
	CoopButton = MakeButton(WidgetTree, LobbyModeName(EIronveilTeamMode::Coop), EButtonStyle::Secondary, 0, 0.f);
	FreeForAllButton->OnClicked.AddDynamic(this, &ThisClass::HandleFreeForAll);
	TeamsButton->OnClicked.AddDynamic(this, &ThisClass::HandleTeams);
	CoopButton->OnClicked.AddDynamic(this, &ThisClass::HandleCoop);
	for (UButton* Chip : { FreeForAllButton.Get(), TeamsButton.Get(), CoopButton.Get() })
	{
		AllButtons.Add(Chip);
		UHorizontalBoxSlot* ChipSlot = Modes->AddChildToHorizontalBox(Chip);
		ChipSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		ChipSlot->SetPadding(FMargin(0.f, 0.f, Chip == CoopButton ? 0.f : 10.f, 0.f));
	}
	Column->AddChildToVerticalBox(Modes)->SetPadding(FMargin(0.f, 14.f, 0.f, 0.f));
	OpenStyle = FreeForAllButton->GetStyle();
	ChosenStyle = OpenStyle;
	ChosenStyle.Normal = MakeRoundedBrush(Lighten(PanelRaisedColor, 0.06f), SmallCornerRadius, AccentColor, 2.5f);
	ChosenStyle.Hovered = MakeRoundedBrush(Lighten(PanelRaisedColor, 0.12f), SmallCornerRadius, AccentColor, 2.5f);
	ModeDescriptionText = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Body, TextColor);
	ModeDescriptionText->SetAutoWrapText(true);
	Column->AddChildToVerticalBox(ModeDescriptionText)->SetPadding(FMargin(2.f, 16.f, 0.f, 0.f));
	MatchInfoText = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Label, MutedTextColor);
	Column->AddChildToVerticalBox(MatchInfoText)->SetPadding(FMargin(2.f, 8.f, 0.f, 0.f));
	return Card;
}

UWidget* UMainMenuWidget::BuildStartButton()
{
	using namespace IronveilUIStyle;

	// A big amber button: Start, and what it starts.
	StartMatchButton = MakeButton(WidgetTree, LOCTEXT("Start", "Start"), EButtonStyle::Primary, IronveilIcons::Play, 0.f);
	UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	Row->AddChildToHorizontalBox(MakeIcon(WidgetTree, IronveilIcons::Play, 52.f, OnAccentColor))->SetVerticalAlignment(VAlign_Center);
	UVerticalBox* Words = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	UTextBlock* StartText = MakeText(WidgetTree, LOCTEXT("StartLabel", "Start"), ETextStyle::Title, OnAccentColor);
	StartText->SetShadowColorAndOpacity(FLinearColor::Transparent);
	Words->AddChildToVerticalBox(StartText);
	StartDetailText = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Label, OnAccentColor);
	StartDetailText->SetShadowColorAndOpacity(FLinearColor::Transparent);
	Words->AddChildToVerticalBox(StartDetailText);
	UHorizontalBoxSlot* WordsSlot = Row->AddChildToHorizontalBox(Words);
	WordsSlot->SetVerticalAlignment(VAlign_Center);
	WordsSlot->SetPadding(FMargin(14.f, 0.f, 0.f, 0.f));
	StartMatchButton->SetContent(LobbySized(WidgetTree, Row, FVector2D(LobbyCardWidth - 8.f, 96.f)));
	StartMatchButton->OnClicked.AddDynamic(this, &ThisClass::HandleStartClicked);
	AllButtons.Add(StartMatchButton);
	return StartMatchButton;
}

UWidget* UMainMenuWidget::BuildHowToPlay()
{
	using namespace IronveilUIStyle;

	UBorder* Panel = MakePanel(WidgetTree, EPanelStyle::Card);
	Panel->SetPadding(FMargin(40.f, 30.f, 40.f, 34.f));
	UVerticalBox* Column = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	Panel->SetContent(LobbySized(WidgetTree, Column, FVector2D(860.f, 0.f)));
	Column->AddChildToVerticalBox(MakeText(WidgetTree, LOCTEXT("HowToPlayTitle", "How to Play"), ETextStyle::Title));
	const bool bTouch = IronveilTouchControls::ShouldShow();
	const FText Lines = bTouch
		? LOCTEXT("HowToPlayTouch",
			"Move with the stick on the left; push it past its top to lock a sprint.\n"
			"Drag anywhere on the right to look. Hold Fire and drag to aim while shooting.\n"
			"Scope, jump, crouch and prone are on the right; reload sits beside Fire.\n"
			"Tap a weapon card to draw it, tap it again to put it away. Hold the grenade to aim, let go to throw.\n"
			"The backpack button opens your bag. Tap the minimap for the full map.\n"
			"Pick up weapons, ammo, armour and medkits by walking over them. Be the last one standing.")
		: LOCTEXT("HowToPlayKeys",
			"WASD to move, the mouse to look, Shift to sprint, Space to jump.\n"
			"Right mouse button to aim through the scope, Z to zoom, left button to fire, R to reload.\n"
			"C to crouch, X to lie down, G (hold) to aim a grenade and let go to throw it.\n"
			"1 and 2 draw or put away your weapons, E picks up, H heals, I opens the bag.\n"
			"M opens the full map, Tab shows the scoreboard, Esc the match menu.\n"
			"Pick up weapons, ammo, armour and medkits by walking over them. Be the last one standing.");
	UTextBlock* Body = MakeText(WidgetTree, Lines, ETextStyle::Body, TextColor);
	Body->SetAutoWrapText(true);
	Body->SetLineHeightPercentage(1.35f);
	Column->AddChildToVerticalBox(Body)->SetPadding(FMargin(0.f, 18.f, 0.f, 24.f));
	UButton* Close = MakeButton(WidgetTree, LOCTEXT("Close", "Close"), EButtonStyle::Primary, LobbyCloseGlyph, 220.f);
	Close->OnClicked.AddDynamic(this, &ThisClass::HandleClosePanel);
	AllButtons.Add(Close);
	Column->AddChildToVerticalBox(Close)->SetHorizontalAlignment(HAlign_Right);
	return Panel;
}

void UMainMenuWidget::SetPlayerName(const FText& Name)
{
	if (PlayerNameText && !Name.IsEmpty())
	{
		PlayerNameText->SetText(Name);
	}
}

void UMainMenuWidget::ShowSelection()
{
	const UIronveilSettings* Settings = GetDefault<UIronveilSettings>();
	const FIronveilPlayableMap* Map = Settings->PlayableMaps.IsValidIndex(SelectedMap) ? &Settings->PlayableMaps[SelectedMap] : nullptr;
	UTexture2D* Picture = Map ? Cast<UTexture2D>(Map->Picture.TryLoad()) : nullptr;
	if (MapPicture)
	{
		FSlateBrush Brush;
		Brush.SetResourceObject(Picture);
		Brush.ImageSize = FVector2D(LobbyPictureSize);
		MapPicture->SetBrush(Brush);
		MapPicture->SetVisibility(Picture ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
		MapPlaceholder->SetVisibility(Picture ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	}
	const FText MapName = Map ? FText::FromString(Map->Name) : LOCTEXT("NoMap", "Arena");
	if (MapNameText)
	{
		MapNameText->SetText(MapName);
		MapDescriptionText->SetText(Map ? FText::FromString(Map->Description) : FText::GetEmpty());
		MapCountText->SetText(FText::Format(LOCTEXT("MapCount", "{0} / {1}"), SelectedMap + 1, FMath::Max(Settings->PlayableMaps.Num(), 1)));
	}
	if (FreeForAllButton)
	{
		FreeForAllButton->SetStyle(SelectedMode == EIronveilTeamMode::FreeForAll ? ChosenStyle : OpenStyle);
		TeamsButton->SetStyle(SelectedMode == EIronveilTeamMode::Teams ? ChosenStyle : OpenStyle);
		CoopButton->SetStyle(SelectedMode == EIronveilTeamMode::Coop ? ChosenStyle : OpenStyle);
	}
	const int32 MatchSize = Map ? Map->MatchSize : 16;
	const int32 CoopBots = Map ? Map->CoopBots : 6;
	FText ModeDescription;
	FText Info;
	switch (SelectedMode)
	{
	case EIronveilTeamMode::Teams:
		ModeDescription = LOCTEXT("TeamsDescription", "Two teams fight it out; the last team standing wins.");
		Info = FText::Format(LOCTEXT("TeamsInfo", "{0} players in two teams  ·  bots fill the empty places"), MatchSize);
		break;
	case EIronveilTeamMode::Coop:
		ModeDescription = LOCTEXT("CoopDescription", "You and your friends together against a squad of bots.");
		Info = FText::Format(LOCTEXT("CoopInfo", "{0} bots against you"), CoopBots);
		break;
	default:
		ModeDescription = LOCTEXT("FreeForAllDescription", "Every player for themselves: the last one standing wins.");
		Info = FText::Format(LOCTEXT("FreeForAllInfo", "{0} players  ·  bots fill the empty places"), MatchSize);
		break;
	}
	if (ModeDescriptionText)
	{
		ModeDescriptionText->SetText(ModeDescription);
		MatchInfoText->SetText(Info);
	}
	if (StartDetailText)
	{
		StartDetailText->SetText(FText::Format(LOCTEXT("StartDetail", "{0}  ·  {1}"), MapName, LobbyModeName(SelectedMode)));
	}
}

void UMainMenuWidget::SelectMode(EIronveilTeamMode Mode)
{
	SelectedMode = Mode;
	ShowSelection();
}

void UMainMenuWidget::ShowPanel(UWidget* Panel)
{
	HidePanels();
	PanelShade->SetVisibility(ESlateVisibility::Visible);
	Panel->SetVisibility(ESlateVisibility::Visible);
}

void UMainMenuWidget::HidePanels()
{
	PanelShade->SetVisibility(ESlateVisibility::Collapsed);
	HowToPlayPanel->SetVisibility(ESlateVisibility::Collapsed);
	SettingsPanel->SetVisibility(ESlateVisibility::Collapsed);
}

void UMainMenuWidget::AddIntro(UWidget* Widget, float Delay, float Distance)
{
	FIntroItem& Item = IntroItems.AddDefaulted_GetRef();
	Item.Widget = Widget;
	Item.Tween = FUITween(LobbyIntroDuration, Delay);
	Item.Distance = Distance;
	Widget->SetRenderOpacity(0.f);
}

void UMainMenuWidget::NativeConstruct()
{
	Super::NativeConstruct();

	// Replays the intro each time the lobby is shown.
	for (FIntroItem& Item : IntroItems)
	{
		Item.Tween.Restart();
	}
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
	for (UButton* Button : AllButtons)
	{
		IronveilUIStyle::UpdatePressFeedback(Button, InDeltaTime);
	}
}

void UMainMenuWidget::HandleStartClicked()
{
	OnStartMatchRequested.Broadcast();
}

void UMainMenuWidget::HandleQuitClicked()
{
	OnQuitRequested.Broadcast();
}

void UMainMenuWidget::HandlePreviousMap()
{
	const int32 Count = GetDefault<UIronveilSettings>()->PlayableMaps.Num();
	if (Count > 0)
	{
		SelectedMap = (SelectedMap - 1 + Count) % Count;
		ShowSelection();
	}
}

void UMainMenuWidget::HandleNextMap()
{
	const int32 Count = GetDefault<UIronveilSettings>()->PlayableMaps.Num();
	if (Count > 0)
	{
		SelectedMap = (SelectedMap + 1) % Count;
		ShowSelection();
	}
}

void UMainMenuWidget::HandleFreeForAll()
{
	SelectMode(EIronveilTeamMode::FreeForAll);
}

void UMainMenuWidget::HandleTeams()
{
	SelectMode(EIronveilTeamMode::Teams);
}

void UMainMenuWidget::HandleCoop()
{
	SelectMode(EIronveilTeamMode::Coop);
}

void UMainMenuWidget::HandleHowToPlay()
{
	ShowPanel(HowToPlayPanel);
}

void UMainMenuWidget::HandleSettings()
{
	// The same settings as in a match, saved on the device.
	SettingsPanel->SetSettings(UIronveilUserSettings::Load(), IronveilTouchControls::ShouldShow());
	PendingSettings.Reset();
	ShowPanel(SettingsPanel);
}

void UMainMenuWidget::HandleClosePanel()
{
	HidePanels();
}

void UMainMenuWidget::HandleSettingsChanged(const FIronveilControlSettings& Settings)
{
	PendingSettings = Settings;
}

void UMainMenuWidget::HandleSettingsDone()
{
	if (PendingSettings.IsSet())
	{
		UIronveilUserSettings::Save(PendingSettings.GetValue());
		PendingSettings.Reset();
	}
	HidePanels();
}

#undef LOCTEXT_NAMESPACE

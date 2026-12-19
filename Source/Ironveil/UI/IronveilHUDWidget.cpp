#include "UI/IronveilHUDWidget.h"

#include "Blueprint/WidgetLayoutLibrary.h"
#include "Blueprint/WidgetTree.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Components/Border.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Image.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/ProgressBar.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "UI/DeathCardWidget.h"
#include "UI/GearWidgets.h"
#include "UI/IronveilUIStyle.h"
#include "UI/ScoreboardWidget.h"

#define LOCTEXT_NAMESPACE "IronveilHUD"

namespace
{
	constexpr int32 MaxFeedLines = 5;
	constexpr float FeedLineLifetime = 6.f;
	constexpr float FeedFadeTime = 0.6f;
	constexpr float FeedIntroTime = 0.25f;
	constexpr float HitMarkerHitDuration = 0.22f;
	constexpr float HitMarkerKillDuration = 0.5f;
	constexpr float DamageFlashDuration = 0.5f;
	constexpr float DamageFlashMaxOpacity = 0.45f;
	constexpr float DamageIndicatorDuration = 1.6f;
	constexpr float LowHealthFraction = 0.3f;
	constexpr float CenterMessageDuration = 2.8f;
	constexpr float CenterMessageFadeTime = 0.5f;
	/** The callout lands big and settles: a short punch, then the badge pops and the line sweeps out. */
	constexpr float CallOutPunchTime = 0.22f;
	constexpr float CallOutPunchScale = 1.35f;
	constexpr float CallOutBadgeDelay = 0.08f;
	constexpr float CallOutBadgePopTime = 0.3f;
	constexpr float CallOutSweepDelay = 0.12f;
	constexpr float CallOutSweepTime = 0.4f;
	constexpr float CallOutBadgeSize = 72.f;
	constexpr float CallOutDiamondSize = 50.f;
	/** Room between the callout and the phone's Nearby list, and how quickly it slides when the list comes or goes. */
	constexpr float CallOutListGap = 24.f;
	constexpr float CallOutShiftSpeed = 12.f;
	constexpr float CrosshairBaseGap = 7.f;
	constexpr float CrosshairPixelsPerDegree = 8.f;
	constexpr float CrosshairBarLength = 11.f;
	constexpr float CrosshairBarThickness = 2.f;
	/** From this magnification the scope view is a full scope (lens and reticle); below it, a red dot. */
	constexpr float ScopeLensMinZoom = 3.f;
	constexpr float RedDotSize = 14.f;
	constexpr float HealthBarWidth = 300.f;
	constexpr float GhostHoldSeconds = 0.45f;
	constexpr float GhostDrainPerSecond = 0.7f;
	constexpr float ScreenMargin = 40.f;
	/** The match timer turns to the danger colour for the last stretch. */
	constexpr int32 TimerWarningSeconds = 30;
	/** Just under the compass (UMapHUDWidget: at 74 on PC and 10 on touch, about 80 tall). */
	constexpr float DeathCardTop = 170.f;
	constexpr float DeathCardTopTouch = 104.f;
	/** Weapon silhouettes are wide and short in their square, so they need more size than a pictogram to read. */
	constexpr float FeedCauseGlyphSize = 30.f;

	// Damage numbers: a burst's damage adds up where it hit, then rises and fades once the burst ends.
	constexpr int32 DamageNumberPoolSize = 12;
	constexpr float DamageNumberLifetime = 0.9f;
	constexpr float DamageNumberPopTime = 0.12f;
	constexpr float DamageNumberFadeTime = 0.3f;
	constexpr float DamageNumberRise = 54.f;
	constexpr float DamageNumberFontSize = 30.f;
	/** Headshot numbers are drawn this much larger, so the hit zone reads at a glance as well as by colour. */
	constexpr float DamageNumberHeadScale = 1.2f;
	/** A hit this soon after the last one on the same target adds to its number instead of starting a new one. */
	constexpr float DamageNumberMergeWindow = 0.55f;
	/** How close two hits must land (cm) to count as the same target: one body, not the next player over. */
	constexpr float DamageNumberMergeDistance = 150.f;
	const FLinearColor HeadshotNumberColor = FLinearColor::FromSRGBColor(FColor(236, 54, 42));
	const FLinearColor BodyNumberColor = FLinearColor::FromSRGBColor(FColor(244, 204, 64));
	/** The crosshair on an enemy, and the hit marker for a headshot or a kill. */
	const FLinearColor EnemyRedColor = FLinearColor::FromSRGBColor(FColor(232, 52, 44));
	const FLinearColor CrosshairColor(1.f, 1.f, 1.f, 0.95f);

	/** A light fill inside a one-unit dark outline, so thin shapes read on any background. */
	UBorder* MakeOutlined(UWidgetTree* Tree, const FLinearColor& Fill, UBorder*& OutFill)
	{
		UBorder* Outline = IronveilUIStyle::MakeFill(Tree, FLinearColor(0.f, 0.f, 0.f, 0.55f));
		Outline->SetPadding(FMargin(1.f));
		OutFill = IronveilUIStyle::MakeFill(Tree, Fill);
		Outline->SetContent(OutFill);
		return Outline;
	}

	USizeBox* MakeSized(UWidgetTree* Tree, UWidget* Child, const FVector2D& Size)
	{
		USizeBox* Box = Tree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
		Box->SetWidthOverride(Size.X);
		Box->SetHeightOverride(Size.Y);
		Box->AddChild(Child);
		return Box;
	}
}

void UIronveilHUDWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();

	if (!WidgetTree->RootWidget)
	{
		BuildDefaultLayout();
	}
	// The HUD never takes mouse input; menus are separate widgets.
	SetVisibility(ESlateVisibility::HitTestInvisible);
}

void UIronveilHUDWidget::BuildDefaultLayout()
{
	using namespace IronveilUIStyle;

	UCanvasPanel* Root = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("Root"));
	WidgetTree->RootWidget = Root;

	// Screen-centred effects sit outside the safe zone so they stay centred on the real screen.
	DamageVignette = MakeImage(WidgetTree, EIronveilUITexture::RadialVignette, FVector2D(256.f), DangerColor);
	AddFullScreen(Root, DamageVignette);
	DamageVignette->SetRenderOpacity(0.f);

	DamageIndicator = MakeImage(WidgetTree, EIronveilUITexture::DamageArc, FVector2D(560.f), DangerColor);
	AddToCanvas(Root, DamageIndicator, FAnchors(0.5f), FVector2D(0.5f), FVector2D::ZeroVector);
	DamageIndicator->SetRenderOpacity(0.f);

	BuildScope(Root);
	BuildCrosshair(Root);
	HitMarker = BuildHitMarker();
	AddToCanvas(Root, HitMarker, FAnchors(0.5f), FVector2D(0.5f), FVector2D::ZeroVector);
	HitMarker->SetRenderOpacity(0.f);
	BuildDamageNumbers(Root);

	FlashOverlay = MakeFill(WidgetTree, FLinearColor(1.f, 0.99f, 0.96f, 1.f));
	AddFullScreen(Root, FlashOverlay);
	FlashOverlay->SetVisibility(ESlateVisibility::Collapsed);

	// Above the crosshair, where the player is already looking.
	UBorder* PromptPill = MakePanel(WidgetTree, EPanelStyle::Pill);
	PromptPill->SetPadding(FMargin(16.f, 6.f, 18.f, 6.f));
	UHorizontalBox* PromptRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	PromptPill->SetContent(PromptRow);
	UHorizontalBoxSlot* PromptIconSlot = PromptRow->AddChildToHorizontalBox(MakeIcon(WidgetTree, IronveilIcons::PickUp, 18.f, AccentColor));
	PromptIconSlot->SetVerticalAlignment(VAlign_Center);
	PromptIconSlot->SetPadding(FMargin(0.f, 0.f, 10.f, 0.f));
	PickupPromptText = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Label);
	PromptRow->AddChildToHorizontalBox(PickupPromptText)->SetVerticalAlignment(VAlign_Center);
	PickupPromptPanel = PromptPill;
	AddToCanvas(Root, PromptPill, FAnchors(0.5f), FVector2D(0.5f, 1.f), FVector2D(0.f, -64.f));
	PromptPill->SetVisibility(ESlateVisibility::Collapsed);

	// Knocked down, or reviving: a title, a bar and a line under it, low in the middle where the eye rests.
	StatusPanel = MakePanel(WidgetTree, EPanelStyle::Card);
	StatusPanel->SetPadding(FMargin(20.f, 10.f, 20.f, 12.f));
	UVerticalBox* StatusColumn = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	StatusPanel->SetContent(StatusColumn);
	StatusTitle = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Heading, DangerColor);
	StatusColumn->AddChildToVerticalBox(StatusTitle)->SetHorizontalAlignment(HAlign_Center);
	StatusBar = WidgetTree->ConstructWidget<UProgressBar>(UProgressBar::StaticClass());
	StyleProgressBar(StatusBar);
	USizeBox* StatusBarBox = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
	StatusBarBox->SetWidthOverride(360.f);
	StatusBarBox->SetHeightOverride(10.f);
	StatusBarBox->SetContent(StatusBar);
	UVerticalBoxSlot* StatusBarSlot = StatusColumn->AddChildToVerticalBox(StatusBarBox);
	StatusBarSlot->SetPadding(FMargin(0.f, 8.f, 0.f, 6.f));
	StatusBarSlot->SetHorizontalAlignment(HAlign_Center);
	StatusCaption = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Caption, MutedTextColor);
	StatusColumn->AddChildToVerticalBox(StatusCaption)->SetHorizontalAlignment(HAlign_Center);
	AddToCanvas(Root, StatusPanel, FAnchors(0.5f, 0.68f), FVector2D(0.5f), FVector2D::ZeroVector);
	StatusPanel->SetVisibility(ESlateVisibility::Collapsed);

	UCanvasPanel* Content = AddSafeCanvas(WidgetTree, Root);

	// Centre callout for the player's own kills, knock-downs and death, under the alive count: a diamond badge with
	// the event's icon, a coloured eyebrow, the name as a headline and a line that sweeps out under it.
	UBorder* Banner = MakePanel(WidgetTree, EPanelStyle::Card);
	Banner->SetPadding(FMargin(16.f, 12.f, 34.f, 14.f));
	UHorizontalBox* BannerRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	Banner->SetContent(BannerRow);

	UOverlay* Badge = WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass());
	CenterBadge = MakeFill(WidgetTree, AccentColor);
	USizeBox* Diamond = MakeSized(WidgetTree, CenterBadge, FVector2D(CallOutDiamondSize));
	Diamond->SetRenderTransformPivot(FVector2D(0.5f));
	Diamond->SetRenderTransformAngle(45.f);
	UOverlaySlot* DiamondSlot = Badge->AddChildToOverlay(Diamond);
	DiamondSlot->SetHorizontalAlignment(HAlign_Center);
	DiamondSlot->SetVerticalAlignment(VAlign_Center);
	CenterIcon = MakeIcon(WidgetTree, IronveilIcons::Kill, 34.f, OnAccentColor);
	CenterIcon->SetShadowColorAndOpacity(FLinearColor::Transparent);
	UOverlaySlot* IconSlot = Badge->AddChildToOverlay(CenterIcon);
	IconSlot->SetHorizontalAlignment(HAlign_Center);
	IconSlot->SetVerticalAlignment(VAlign_Center);
	CenterBadgeBox = MakeSized(WidgetTree, Badge, FVector2D(CallOutBadgeSize));
	CenterBadgeBox->SetRenderTransformPivot(FVector2D(0.5f));
	BannerRow->AddChildToHorizontalBox(CenterBadgeBox)->SetVerticalAlignment(VAlign_Center);

	UVerticalBox* Words = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	CenterEyebrow = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Caption, AccentColor);
	Words->AddChildToVerticalBox(CenterEyebrow);
	CenterMessage = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Title);
	Words->AddChildToVerticalBox(CenterMessage)->SetPadding(FMargin(0.f, -2.f, 0.f, 4.f));
	CenterStripe = MakeFill(WidgetTree, AccentColor);
	CenterStripe->SetRenderTransformPivot(FVector2D(0.f, 0.5f));
	USizeBox* StripeBox = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
	StripeBox->SetHeightOverride(3.f);
	StripeBox->SetContent(CenterStripe);
	Words->AddChildToVerticalBox(StripeBox)->SetHorizontalAlignment(HAlign_Fill);
	UHorizontalBoxSlot* WordsSlot = BannerRow->AddChildToHorizontalBox(Words);
	WordsSlot->SetVerticalAlignment(VAlign_Center);
	WordsSlot->SetPadding(FMargin(14.f, 0.f, 0.f, 0.f));
	CenterBanner = Banner;
	AddToCanvas(Content, Banner, FAnchors(0.5f, 0.f), FVector2D(0.5f, 0.f), FVector2D(0.f, 150.f));
	Banner->SetRenderTransformPivot(FVector2D(0.5f));
	Banner->SetRenderOpacity(0.f);

	DeathCard = WidgetTree->ConstructWidget<UDeathCardWidget>(UDeathCardWidget::StaticClass());
	DeathCard->Setup();
	DeathCardSlot = AddToCanvas(Content, DeathCard, FAnchors(0.5f, 0.f), FVector2D(0.5f, 0.f), FVector2D(0.f, DeathCardTop));

	// Alive count, top centre.
	UBorder* AlivePill = MakePanel(WidgetTree, EPanelStyle::Pill);
	AlivePill->SetPadding(FMargin(18.f, 4.f, 22.f, 4.f));
	UHorizontalBox* AliveRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	AlivePill->SetContent(AliveRow);
	UHorizontalBoxSlot* GroupSlot = AliveRow->AddChildToHorizontalBox(MakeIcon(WidgetTree, IronveilIcons::Group, 20.f, MutedTextColor));
	GroupSlot->SetVerticalAlignment(VAlign_Center);
	GroupSlot->SetPadding(FMargin(0.f, 0.f, 10.f, 0.f));
	AliveText = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::NumberSmall);
	AliveRow->AddChildToHorizontalBox(AliveText)->SetVerticalAlignment(VAlign_Center);
	UHorizontalBoxSlot* AliveCaptionSlot = AliveRow->AddChildToHorizontalBox(MakeText(WidgetTree, LOCTEXT("Alive", "Alive"), ETextStyle::Caption, MutedTextColor));
	AliveCaptionSlot->SetVerticalAlignment(VAlign_Center);
	AliveCaptionSlot->SetPadding(FMargin(10.f, 2.f, 0.f, 0.f));

	// The match timer shares the pill, after a thin divider.
	UHorizontalBox* TimerGroup = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	UHorizontalBoxSlot* DividerSlot = TimerGroup->AddChildToHorizontalBox(MakeSized(WidgetTree, MakeFill(WidgetTree, Lighten(PanelColor, 0.25f)), FVector2D(1.f, 20.f)));
	DividerSlot->SetVerticalAlignment(VAlign_Center);
	DividerSlot->SetPadding(FMargin(16.f, 0.f, 14.f, 0.f));
	UHorizontalBoxSlot* TimerIconSlot = TimerGroup->AddChildToHorizontalBox(MakeIcon(WidgetTree, IronveilIcons::Timer, 20.f, MutedTextColor));
	TimerIconSlot->SetVerticalAlignment(VAlign_Center);
	TimerIconSlot->SetPadding(FMargin(0.f, 0.f, 8.f, 0.f));
	MatchTimerText = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::NumberSmall);
	TimerGroup->AddChildToHorizontalBox(MatchTimerText)->SetVerticalAlignment(VAlign_Center);
	AliveRow->AddChildToHorizontalBox(TimerGroup)->SetVerticalAlignment(VAlign_Center);
	MatchTimerGroup = TimerGroup;
	TimerGroup->SetVisibility(ESlateVisibility::Collapsed);

	// Touch screens: the player's kills in a pill of their own, beside the alive count.
	UBorder* NewKillsPill = MakePanel(WidgetTree, EPanelStyle::Pill);
	NewKillsPill->SetPadding(FMargin(18.f, 4.f, 22.f, 4.f));
	UHorizontalBox* KillsRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	NewKillsPill->SetContent(KillsRow);
	UHorizontalBoxSlot* SkullSlot = KillsRow->AddChildToHorizontalBox(MakeIcon(WidgetTree, IronveilIcons::Kill, 20.f, MutedTextColor));
	SkullSlot->SetVerticalAlignment(VAlign_Center);
	SkullSlot->SetPadding(FMargin(0.f, 0.f, 10.f, 0.f));
	KillsText = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::NumberSmall);
	KillsRow->AddChildToHorizontalBox(KillsText)->SetVerticalAlignment(VAlign_Center);
	KillsCaption = MakeText(WidgetTree, LOCTEXT("Kills", "Kills"), ETextStyle::Caption, MutedTextColor);
	UHorizontalBoxSlot* KillsCaptionSlot = KillsRow->AddChildToHorizontalBox(KillsCaption);
	KillsCaptionSlot->SetVerticalAlignment(VAlign_Center);
	KillsCaptionSlot->SetPadding(FMargin(10.f, 2.f, 0.f, 0.f));
	KillsPill = NewKillsPill;
	NewKillsPill->SetVisibility(ESlateVisibility::Collapsed);

	UHorizontalBox* MatchStats = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	MatchStats->AddChildToHorizontalBox(AlivePill);
	MatchStats->AddChildToHorizontalBox(NewKillsPill)->SetPadding(FMargin(10.f, 0.f, 0.f, 0.f));
	MatchStatsSlot = AddToCanvas(Content, MatchStats, FAnchors(0.5f, 0.f), FVector2D(0.5f, 0.f), FVector2D(0.f, 20.f));

	EliminationFeed = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("EliminationFeed"));
	FeedSlot = AddToCanvas(Content, EliminationFeed, FAnchors(1.f, 0.f), FVector2D(1.f, 0.f), FVector2D(-32.f, 24.f));

	HealthCard = BuildHealthCard();
	HealthSlot = AddToCanvas(Content, HealthCard, FAnchors(0.f, 1.f), FVector2D(0.f, 1.f), FVector2D(ScreenMargin, -ScreenMargin));
	AmmoCard = BuildAmmoCard();
	AmmoSlot = AddToCanvas(Content, AmmoCard, FAnchors(1.f, 1.f), FVector2D(1.f, 1.f), FVector2D(-ScreenMargin, -ScreenMargin));

	// Bottom centre is clear of the health and ammo cards and, on touch, of the controls.
	SpectatePanel = BuildSpectatePanel();
	AddToCanvas(Content, SpectatePanel, FAnchors(0.5f, 1.f), FVector2D(0.5f, 1.f), FVector2D(0.f, -ScreenMargin));
	SpectatePanel->SetVisibility(ESlateVisibility::Collapsed);

	// Added last so it draws over everything else. It hangs from just under the compass: centred, a full 16-player
	// list reached down onto the weapon cards and the spectator panel.
	Scoreboard = WidgetTree->ConstructWidget<UScoreboardWidget>(UScoreboardWidget::StaticClass(), TEXT("Scoreboard"));
	AddToCanvas(Content, Scoreboard, FAnchors(0.5f, 0.f), FVector2D(0.5f, 0.f), FVector2D(0.f, 112.f));
	Scoreboard->SetVisibility(ESlateVisibility::Collapsed);
}

UWidget* UIronveilHUDWidget::BuildSpectatePanel()
{
	using namespace IronveilUIStyle;

	// A slim panel low in the middle: an accent edge on the left, then the header, the name and state, the health,
	// what can be seen of them, and (teammates only) what they carry. Square, flat, no pills.
	UBorder* Card = MakePanel(WidgetTree, EPanelStyle::Card);
	Card->SetPadding(FMargin(0.f));
	UHorizontalBox* Frame = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	Card->SetContent(Frame);
	Frame->AddChildToHorizontalBox(MakeSized(WidgetTree, MakeFill(WidgetTree, AccentColor), FVector2D(3.f, 10.f)))->SetVerticalAlignment(VAlign_Fill);
	UVerticalBox* Column = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	UHorizontalBoxSlot* ColumnSlot = Frame->AddChildToHorizontalBox(Column);
	ColumnSlot->SetPadding(FMargin(18.f, 12.f, 20.f, 14.f));
	ColumnSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	InspectBody = Column;

	// First, how the player was eliminated (AIronveilHUD keeps the line from the death report).
	UHorizontalBox* KilledByRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	UHorizontalBoxSlot* KilledIconSlot = KilledByRow->AddChildToHorizontalBox(MakeIcon(WidgetTree, IronveilIcons::Kill, 16.f, DangerColor));
	KilledIconSlot->SetVerticalAlignment(VAlign_Center);
	KilledIconSlot->SetPadding(FMargin(0.f, 0.f, 8.f, 0.f));
	InspectKilledByText = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Label, TextColor);
	KilledByRow->AddChildToHorizontalBox(InspectKilledByText)->SetVerticalAlignment(VAlign_Center);
	Column->AddChildToVerticalBox(KilledByRow)->SetPadding(FMargin(0.f, 0.f, 0.f, 8.f));
	KilledByRow->SetVisibility(ESlateVisibility::Collapsed);
	InspectKilledByRow = KilledByRow;

	// Header: "SPECTATING", the relation tag (teammate or enemy) and the place in the list.
	UHorizontalBox* Header = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	UHorizontalBoxSlot* EyeSlot = Header->AddChildToHorizontalBox(MakeIcon(WidgetTree, IronveilIcons::Spectate, 16.f, MutedTextColor));
	EyeSlot->SetVerticalAlignment(VAlign_Center);
	EyeSlot->SetPadding(FMargin(0.f, 0.f, 8.f, 0.f));
	Header->AddChildToHorizontalBox(MakeText(WidgetTree, LOCTEXT("Spectating", "Spectating"), ETextStyle::Caption, MutedTextColor))->SetVerticalAlignment(VAlign_Center);
	InspectTagBack = MakeFill(WidgetTree, AccentColor);
	InspectTagBack->SetPadding(FMargin(8.f, 1.f, 8.f, 1.f));
	InspectTag = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Caption, OnAccentColor);
	InspectTagBack->SetContent(InspectTag);
	UHorizontalBoxSlot* TagSlot = Header->AddChildToHorizontalBox(InspectTagBack);
	TagSlot->SetVerticalAlignment(VAlign_Center);
	TagSlot->SetPadding(FMargin(12.f, 0.f, 0.f, 0.f));
	UHorizontalBoxSlot* GapSlot = Header->AddChildToHorizontalBox(MakeSized(WidgetTree, MakeFill(WidgetTree, FLinearColor::Transparent), FVector2D(20.f, 1.f)));
	GapSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	InspectCounter = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Caption, TextColor);
	Header->AddChildToHorizontalBox(InspectCounter)->SetVerticalAlignment(VAlign_Center);
	Column->AddChildToVerticalBox(Header);

	// The name, in the team's colour, and their state on the right.
	UHorizontalBox* NameRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	SpectatedNameText = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Heading);
	UHorizontalBoxSlot* NameSlot = NameRow->AddChildToHorizontalBox(SpectatedNameText);
	NameSlot->SetVerticalAlignment(VAlign_Bottom);
	NameSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	InspectStatus = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Caption, HealthColor);
	NameRow->AddChildToHorizontalBox(InspectStatus)->SetVerticalAlignment(VAlign_Center);
	UVerticalBoxSlot* NameRowSlot = Column->AddChildToVerticalBox(NameRow);
	NameRowSlot->SetPadding(FMargin(0.f, 6.f, 0.f, 0.f));

	// Health: a bar and the number beside it (the knock health in red while knocked down), armour under it.
	UHorizontalBox* HealthRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	UProgressBar* Bar = WidgetTree->ConstructWidget<UProgressBar>(UProgressBar::StaticClass());
	StyleProgressBar(Bar);
	Bar->SetFillColorAndOpacity(HealthColor);
	SpectatedHealthBar = Bar;
	UHorizontalBoxSlot* BarSlot = HealthRow->AddChildToHorizontalBox(MakeSized(WidgetTree, Bar, FVector2D(380.f, 8.f)));
	BarSlot->SetVerticalAlignment(VAlign_Center);
	BarSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	InspectHealthText = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::NumberSmall, TextColor);
	UHorizontalBoxSlot* HealthTextSlot = HealthRow->AddChildToHorizontalBox(MakeSized(WidgetTree, InspectHealthText, FVector2D(64.f, 30.f)));
	HealthTextSlot->SetVerticalAlignment(VAlign_Center);
	HealthTextSlot->SetPadding(FMargin(14.f, 0.f, 0.f, 0.f));
	UVerticalBoxSlot* HealthRowSlot = Column->AddChildToVerticalBox(HealthRow);
	HealthRowSlot->SetPadding(FMargin(0.f, 8.f, 0.f, 0.f));
	UProgressBar* WatchedArmorBar = WidgetTree->ConstructWidget<UProgressBar>(UProgressBar::StaticClass());
	StyleProgressBar(WatchedArmorBar);
	WatchedArmorBar->SetFillColorAndOpacity(InfoColor);
	SpectatedArmorBar = WatchedArmorBar;
	UVerticalBoxSlot* ArmorSlot = Column->AddChildToVerticalBox(MakeSized(WidgetTree, WatchedArmorBar, FVector2D(380.f, 3.f)));
	ArmorSlot->SetPadding(FMargin(0.f, 3.f, 78.f, 0.f));

	// What anyone could see: the weapon in hand, armour worn, eliminations.
	SpectatedDetailText = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Label, TextColor);
	UVerticalBoxSlot* DetailSlot = Column->AddChildToVerticalBox(SpectatedDetailText);
	DetailSlot->SetPadding(FMargin(0.f, 8.f, 0.f, 0.f));
	// The team's detail for a teammate, or a quiet note that the rest stays with them for anyone else.
	InspectTeamText = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Caption, MutedTextColor);
	InspectTeamText->SetAutoWrapText(true);
	UVerticalBoxSlot* TeamSlot = Column->AddChildToVerticalBox(InspectTeamText);
	TeamSlot->SetPadding(FMargin(0.f, 6.f, 0.f, 0.f));

	// How to move along, on a keyboard and gamepad (the phone has its own buttons beside the panel; see Update).
	{
		UHorizontalBox* HintRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
		auto AddHint = [HintRow](UWidget* Child, const FMargin& ChildPadding)
		{
			UHorizontalBoxSlot* ChildSlot = HintRow->AddChildToHorizontalBox(Child);
			ChildSlot->SetVerticalAlignment(VAlign_Center);
			ChildSlot->SetPadding(ChildPadding);
		};
		AddHint(MakeIcon(WidgetTree, IronveilIcons::Previous, 18.f, AccentColor), FMargin(0.f));
		AddHint(MakeText(WidgetTree, LOCTEXT("InspectPrevious", "Previous (aim)"), ETextStyle::Caption, TextColor), FMargin(2.f, 0.f, 24.f, 0.f));
		AddHint(MakeText(WidgetTree, LOCTEXT("InspectNext", "Next (fire)"), ETextStyle::Caption, TextColor), FMargin(0.f, 0.f, 2.f, 0.f));
		AddHint(MakeIcon(WidgetTree, IronveilIcons::Next, 18.f, AccentColor), FMargin(0.f));
		UVerticalBoxSlot* HintSlot = Column->AddChildToVerticalBox(HintRow);
		HintSlot->SetPadding(FMargin(0.f, 10.f, 0.f, 0.f));
		HintSlot->SetHorizontalAlignment(HAlign_Right);
		InspectHints = HintRow;
	}
	// A fixed width so the panel does not jump as names and numbers change; its height follows the content.
	USizeBox* Width = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
	Width->SetWidthOverride(560.f);
	Width->SetContent(Card);
	return Width;
}

UWidget* UIronveilHUDWidget::BuildHealthCard()
{
	using namespace IronveilUIStyle;

	UBorder* Card = MakePanel(WidgetTree, EPanelStyle::Card);
	Card->SetPadding(FMargin(18.f, 10.f, 20.f, 16.f));
	UVerticalBox* Column = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	Card->SetContent(Column);

	UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	HealthIcon = MakeIcon(WidgetTree, IronveilIcons::Health, 26.f, HealthColor);
	UHorizontalBoxSlot* IconSlot = Row->AddChildToHorizontalBox(HealthIcon);
	IconSlot->SetVerticalAlignment(VAlign_Center);
	IconSlot->SetPadding(FMargin(0.f, 0.f, 12.f, 0.f));
	HealthText = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Number);
	UHorizontalBoxSlot* HealthTextSlot = Row->AddChildToHorizontalBox(HealthText);
	HealthTextSlot->SetVerticalAlignment(VAlign_Center);
	HealthTextSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));

	// The healing item H would use and how many are carried, at the right of the health number.
	UHorizontalBox* MedkitRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	HealIconText = MakeIcon(WidgetTree, IronveilIcons::Medkit, 22.f, HealthColor);
	UHorizontalBoxSlot* MedkitIconSlot = MedkitRow->AddChildToHorizontalBox(HealIconText);
	MedkitIconSlot->SetVerticalAlignment(VAlign_Center);
	MedkitIconSlot->SetPadding(FMargin(0.f, 0.f, 6.f, 0.f));
	HealingItemsText = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::NumberSmall);
	MedkitRow->AddChildToHorizontalBox(HealingItemsText)->SetVerticalAlignment(VAlign_Center);
	UHorizontalBoxSlot* HealKeySlot = MedkitRow->AddChildToHorizontalBox(MakeText(WidgetTree, LOCTEXT("HealKey", "H"), ETextStyle::Caption, MutedTextColor));
	HealKeySlot->SetVerticalAlignment(VAlign_Center);
	HealKeySlot->SetPadding(FMargin(6.f, 0.f, 0.f, 0.f));
	HealingItemsChip = MedkitRow;
	Row->AddChildToHorizontalBox(MedkitRow)->SetVerticalAlignment(VAlign_Center);
	Column->AddChildToVerticalBox(Row);

	// The ghost bar shows through the main bar's transparent track.
	UOverlay* Bars = WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass());
	HealthGhostBar = WidgetTree->ConstructWidget<UProgressBar>(UProgressBar::StaticClass(), TEXT("HealthGhostBar"));
	StyleProgressBar(HealthGhostBar);
	HealthGhostBar->SetFillColorAndOpacity(FLinearColor(1.f, 1.f, 1.f, 0.85f));
	UOverlaySlot* GhostSlot = Bars->AddChildToOverlay(HealthGhostBar);
	GhostSlot->SetHorizontalAlignment(HAlign_Fill);
	GhostSlot->SetVerticalAlignment(VAlign_Fill);
	HealthBar = WidgetTree->ConstructWidget<UProgressBar>(UProgressBar::StaticClass(), TEXT("HealthBar"));
	StyleProgressBar(HealthBar, FLinearColor::Transparent);
	UOverlaySlot* BarSlot = Bars->AddChildToOverlay(HealthBar);
	BarSlot->SetHorizontalAlignment(HAlign_Fill);
	BarSlot->SetVerticalAlignment(VAlign_Fill);
	Column->AddChildToVerticalBox(MakeSized(WidgetTree, Bars, FVector2D(HealthBarWidth, 10.f)))->SetPadding(FMargin(0.f, 6.f, 0.f, 0.f));

	// Armour under health, and the healing use under that; each shows only while it has something to say.
	auto AddSmallBarRow = [this, Column](TCHAR Icon, const FLinearColor& Color, UProgressBar*& OutBar) -> UWidget*
	{
		UHorizontalBox* BarRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
		UHorizontalBoxSlot* BarIconSlot = BarRow->AddChildToHorizontalBox(MakeIcon(WidgetTree, Icon, 14.f, Color));
		BarIconSlot->SetVerticalAlignment(VAlign_Center);
		BarIconSlot->SetPadding(FMargin(0.f, 0.f, 8.f, 0.f));
		OutBar = WidgetTree->ConstructWidget<UProgressBar>(UProgressBar::StaticClass());
		StyleProgressBar(OutBar);
		OutBar->SetFillColorAndOpacity(Color);
		BarRow->AddChildToHorizontalBox(MakeSized(WidgetTree, OutBar, FVector2D(HealthBarWidth - 22.f, 6.f)))->SetVerticalAlignment(VAlign_Center);
		Column->AddChildToVerticalBox(BarRow)->SetPadding(FMargin(0.f, 6.f, 0.f, 0.f));
		BarRow->SetVisibility(ESlateVisibility::Collapsed);
		return BarRow;
	};
	// The gear worn under the bar: helmet, vest and backpack, each its level and what is left of it.
	GearStatus = WidgetTree->ConstructWidget<UGearStatusWidget>(UGearStatusWidget::StaticClass());
	GearStatus->Setup(30.f, /*bWithBag*/ true);
	Column->AddChildToVerticalBox(GearStatus)->SetPadding(FMargin(0.f, 8.f, 0.f, 0.f));
	UProgressBar* NewHealingBar = nullptr;
	HealingRow = AddSmallBarRow(IronveilIcons::Medkit, HealthColor, NewHealingBar);
	HealingBar = NewHealingBar;
	return Card;
}

UWidget* UIronveilHUDWidget::BuildAmmoCard()
{
	using namespace IronveilUIStyle;

	UVerticalBox* Column = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());

	// Over the card: the throwable G throws (T picks another) on the left, the other carried weapon on the right.
	UHorizontalBox* NameRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	UBorder* ThrowPanel = MakePanel(WidgetTree, EPanelStyle::Card);
	ThrowPanel->SetPadding(FMargin(8.f, 2.f, 10.f, 2.f));
	UHorizontalBox* ThrowRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	ThrowIconText = MakeIcon(WidgetTree, IronveilIcons::Grenade, 24.f, TextColor);
	ThrowRow->AddChildToHorizontalBox(ThrowIconText)->SetVerticalAlignment(VAlign_Center);
	ThrowCountText = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::NumberSmall, TextColor);
	FSlateFontInfo ThrowCountFont = GetFont(ETextStyle::NumberSmall);
	ThrowCountFont.Size = 18.f;
	ThrowCountText->SetFont(ThrowCountFont);
	UHorizontalBoxSlot* ThrowCountSlot = ThrowRow->AddChildToHorizontalBox(ThrowCountText);
	ThrowCountSlot->SetVerticalAlignment(VAlign_Center);
	ThrowCountSlot->SetPadding(FMargin(4.f, 0.f, 6.f, 0.f));
	ThrowRow->AddChildToHorizontalBox(MakeText(WidgetTree, LOCTEXT("ThrowKey", "G"), ETextStyle::Caption, MutedTextColor))->SetVerticalAlignment(VAlign_Center);
	ThrowPanel->SetContent(ThrowRow);
	ThrowChip = ThrowPanel;
	NameRow->AddChildToHorizontalBox(ThrowPanel)->SetVerticalAlignment(VAlign_Center);
	UHorizontalBoxSlot* GapSlot = NameRow->AddChildToHorizontalBox(MakeSized(WidgetTree, WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass()), FVector2D(16.f, 1.f)));
	GapSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	UHorizontalBox* OtherGroup = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	UHorizontalBoxSlot* SwapIconSlot = OtherGroup->AddChildToHorizontalBox(MakeIcon(WidgetTree, IronveilIcons::Swap, 14.f, MutedTextColor));
	SwapIconSlot->SetVerticalAlignment(VAlign_Center);
	SwapIconSlot->SetPadding(FMargin(0.f, 0.f, 4.f, 0.f));
	OtherWeaponText = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Caption, MutedTextColor);
	OtherGroup->AddChildToHorizontalBox(OtherWeaponText)->SetVerticalAlignment(VAlign_Center);
	OtherWeaponGroup = OtherGroup;
	NameRow->AddChildToHorizontalBox(OtherGroup)->SetVerticalAlignment(VAlign_Center);
	Column->AddChildToVerticalBox(NameRow)->SetPadding(FMargin(0.f, 0.f, 0.f, 6.f));

	WeaponCard = WidgetTree->ConstructWidget<UWeaponCardWidget>(UWeaponCardWidget::StaticClass());
	WeaponCard->Setup(FVector2D(360.f, 104.f));
	Column->AddChildToVerticalBox(WeaponCard);
	return Column;
}

void UIronveilHUDWidget::BuildCrosshair(UCanvasPanel* Root)
{
	// Four bars that open with spread, plus a centre dot.
	for (int32 Index = 0; Index < 5; ++Index)
	{
		const bool bDot = Index == 4;
		const bool bVertical = Index < 2;
		UBorder* Fill = nullptr;
		UBorder* Bar = MakeOutlined(WidgetTree, CrosshairColor, Fill);
		CrosshairFills.Add(Fill);
		UCanvasPanelSlot* BarSlot = Root->AddChildToCanvas(Bar);
		BarSlot->SetAnchors(FAnchors(0.5f));
		BarSlot->SetAlignment(FVector2D(0.5f));
		BarSlot->SetAutoSize(false);
		const FVector2D Size = bDot
			? FVector2D(CrosshairBarThickness)
			: (bVertical ? FVector2D(CrosshairBarThickness, CrosshairBarLength) : FVector2D(CrosshairBarLength, CrosshairBarThickness));
		BarSlot->SetSize(Size + FVector2D(2.f));
		CrosshairBars.Add(Bar);
		CrosshairSlots.Add(BarSlot);
	}
}

void UIronveilHUDWidget::BuildScope(UCanvasPanel* Root)
{
	using namespace IronveilUIStyle;

	// A soft darkening at the edges whenever scoped, so the view reads as looking down a sight.
	ScopeVignette = MakeImage(WidgetTree, EIronveilUITexture::RadialVignette, FVector2D(256.f), FLinearColor(0.f, 0.f, 0.f, 0.55f));
	AddFullScreen(Root, ScopeVignette);
	ScopeVignette->SetVisibility(ESlateVisibility::Collapsed);

	// The full scope: the lens in the middle, black to either side of it.
	UHorizontalBox* Lens = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	Lens->AddChildToHorizontalBox(MakeFill(WidgetTree, FLinearColor::Black))->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	ScopeLensBox = MakeSized(WidgetTree, MakeImage(WidgetTree, EIronveilUITexture::ScopeLens, FVector2D(1024.f)), FVector2D(1024.f));
	Lens->AddChildToHorizontalBox(ScopeLensBox)->SetVerticalAlignment(VAlign_Center);
	Lens->AddChildToHorizontalBox(MakeFill(WidgetTree, FLinearColor::Black))->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	ScopeLensPanel = Lens;
	AddFullScreen(Root, Lens);
	Lens->SetVisibility(ESlateVisibility::Collapsed);

	RedDot = MakeImage(WidgetTree, EIronveilUITexture::RedDot, FVector2D(RedDotSize));
	AddToCanvas(Root, RedDot, FAnchors(0.5f), FVector2D(0.5f), FVector2D::ZeroVector);
	RedDot->SetVisibility(ESlateVisibility::Collapsed);

	// The magnification, just below and right of the reticle's centre, clear of its lines.
	ScopeZoomText = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Label, TextColor);
	AddToCanvas(Root, ScopeZoomText, FAnchors(0.5f), FVector2D(0.f, 0.f), FVector2D(36.f, 28.f));
	ScopeZoomText->SetVisibility(ESlateVisibility::Collapsed);
}

void UIronveilHUDWidget::BuildDamageNumbers(UCanvasPanel* Root)
{
	using namespace IronveilUIStyle;

	// Bold figures with a dark outline, so yellow and red both read over sky, grass and walls.
	FSlateFontInfo Font = UIronveilUIResources::GetFont(EIronveilFont::DisplayBold, DamageNumberFontSize);
	Font.OutlineSettings.OutlineSize = 2;
	Font.OutlineSettings.OutlineColor = FLinearColor(0.f, 0.f, 0.f, 0.85f);
	for (int32 Index = 0; Index < DamageNumberPoolSize; ++Index)
	{
		UTextBlock* Number = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Number, BodyNumberColor);
		Number->SetFont(Font);
		Number->SetShadowOffset(FVector2D(0.f, 2.f));
		Number->SetRenderTransformPivot(FVector2D(0.5f));
		Number->SetVisibility(ESlateVisibility::Collapsed);
		// Placed in viewport units from the top left, where the projected hit lands.
		UCanvasPanelSlot* NumberSlot = Root->AddChildToCanvas(Number);
		NumberSlot->SetAnchors(FAnchors(0.f));
		NumberSlot->SetAlignment(FVector2D(0.5f));
		NumberSlot->SetAutoSize(true);
		DamageNumberTexts.Add(Number);
		DamageNumberSlots.Add(NumberSlot);
	}
	DamageNumbers.SetNum(DamageNumberPoolSize);
}

UWidget* UIronveilHUDWidget::BuildHitMarker()
{
	// Four diagonal ticks around the crosshair. Positions and angles: top left, top right, bottom left, bottom right.
	UOverlay* Ticks = WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass());
	const FVector2D Offsets[4] = { FVector2D(-11.f, -11.f), FVector2D(11.f, -11.f), FVector2D(-11.f, 11.f), FVector2D(11.f, 11.f) };
	const float Angles[4] = { -45.f, 45.f, 45.f, -45.f };
	for (int32 Index = 0; Index < 4; ++Index)
	{
		UBorder* Fill = nullptr;
		USizeBox* Tick = MakeSized(WidgetTree, MakeOutlined(WidgetTree, FLinearColor::White, Fill), FVector2D(4.f, 14.f));
		UOverlaySlot* TickSlot = Ticks->AddChildToOverlay(Tick);
		TickSlot->SetHorizontalAlignment(HAlign_Center);
		TickSlot->SetVerticalAlignment(VAlign_Center);
		Tick->SetRenderTransformPivot(FVector2D(0.5f));
		Tick->SetRenderTranslation(Offsets[Index]);
		Tick->SetRenderTransformAngle(Angles[Index]);
		HitMarkerTicks.Add(Fill);
	}

	USizeBox* Marker = MakeSized(WidgetTree, Ticks, FVector2D(64.f));
	Marker->SetRenderTransformPivot(FVector2D(0.5f));
	return Marker;
}

void UIronveilHUDWidget::SetMinimapShown(bool bShown)
{
	bMinimapShown = bShown;
	SetTouchLayout(bTouchLayout);
}

void UIronveilHUDWidget::SetTouchLayout(bool bTouch)
{
	bTouchLayout = bTouch;

	auto Place = [](UCanvasPanelSlot* CanvasSlot, const FVector2D& Anchor, const FVector2D& Position)
	{
		if (CanvasSlot)
		{
			CanvasSlot->SetAnchors(FAnchors(Anchor.X, Anchor.Y));
			CanvasSlot->SetAlignment(Anchor);
			CanvasSlot->SetPosition(Position);
		}
	};

	if (bTouch)
	{
		// The mobile-shooter layout (the user's reference in Local/Design): the alive and kill pills at the top left
		// with the kill feed under them. The touch controls show health under the weapon cards and the ammo on the
		// cards, so the health and ammo cards stay hidden.
		Place(MatchStatsSlot, FVector2D(0.f, 0.f), FVector2D(28.f, 20.f));
		Place(FeedSlot, FVector2D(0.f, 0.f), FVector2D(28.f, 80.f));
	}
	else
	{
		Place(MatchStatsSlot, FVector2D(0.5f, 0.f), FVector2D(0.f, 20.f));
		Place(HealthSlot, FVector2D(0.f, 1.f), FVector2D(ScreenMargin, -ScreenMargin));
		Place(AmmoSlot, FVector2D(1.f, 1.f), FVector2D(-ScreenMargin, -ScreenMargin));
		Place(FeedSlot, FVector2D(1.f, 0.f), FVector2D(-32.f, bMinimapShown ? 330.f : 24.f));
	}
	Place(DeathCardSlot, FVector2D(0.5f, 0.f), FVector2D(0.f, bTouch ? DeathCardTopTouch : DeathCardTop));
	if (KillsPill)
	{
		KillsPill->SetVisibility(bTouch ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
}

void UIronveilHUDWidget::Refresh(const FIronveilHUDViewData& Data, float DeltaSeconds)
{
	PulseClock += DeltaSeconds;

	UpdateHealth(Data, DeltaSeconds);
	UpdateItems(Data);
	UpdateAmmo(Data);
	if (AliveText)
	{
		AliveText->SetText(FText::AsNumber(Data.AliveParticipants));
	}
	if (KillsText)
	{
		KillsText->SetText(FText::AsNumber(Data.Kills));
		if (KillsCaption)
		{
			KillsCaption->SetText(Data.Kills == 1 ? LOCTEXT("Kill", "Kill") : LOCTEXT("Kills", "Kills"));
		}
	}
	UpdateMatchTimer(Data.MatchSecondsRemaining);
	UpdateSpectating(Data);

	UpdateStatus(Data);
	UpdateCrosshair(Data.SpreadDegrees, Data.bAlive && Data.bHasWeapon && !Data.bScoped && !Data.bKnockedDown, Data.bAimOnEnemy);
	UpdateScope(Data);
	UpdateTransientEffects(Data, DeltaSeconds);
	UpdateDamageNumbers(DeltaSeconds);
	UpdateFeed(DeltaSeconds);
	if (DeathCard)
	{
		DeathCard->Advance(DeltaSeconds, Data.OwnPlacement, Data.PlacementOf);
	}
	if (FlashOverlay)
	{
		FlashOverlay->SetVisibility(Data.FlashAmount > 0.01f ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
		FlashOverlay->SetRenderOpacity(Data.FlashAmount);
	}
}

void UIronveilHUDWidget::UpdateHealth(const FIronveilHUDViewData& Data, float DeltaSeconds)
{
	using namespace IronveilUIStyle;

	const bool bLow = Data.bAlive && Data.HealthNormalized <= LowHealthFraction;
	const FLinearColor HealthTint = bLow ? DangerColor : HealthColor;

	// Nothing to show before the first spawn or after death.
	if (HealthCard)
	{
		HealthCard->SetVisibility(Data.bAlive && !bTouchLayout ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Hidden);
	}
	if (HealthText)
	{
		HealthText->SetText(FText::AsNumber(FMath::CeilToInt(Data.Health)));
		HealthText->SetColorAndOpacity(FSlateColor(bLow ? DangerColor : TextColor));
	}
	if (HealthIcon)
	{
		HealthIcon->SetColorAndOpacity(FSlateColor(HealthTint));
	}
	if (HealthBar)
	{
		HealthBar->SetPercent(Data.HealthNormalized);
		HealthBar->SetFillColorAndOpacity(HealthTint);
	}

	// The ghost holds briefly after a hit, then drains down to the real value; healing moves it up at once.
	if (Data.HealthNormalized >= DisplayedGhostHealth)
	{
		DisplayedGhostHealth = Data.HealthNormalized;
		GhostHoldTimeLeft = 0.f;
	}
	else if (GhostHoldTimeLeft > 0.f)
	{
		GhostHoldTimeLeft -= DeltaSeconds;
	}
	else
	{
		DisplayedGhostHealth = FMath::Max(DisplayedGhostHealth - GhostDrainPerSecond * DeltaSeconds, Data.HealthNormalized);
	}
	if (HealthGhostBar)
	{
		HealthGhostBar->SetPercent(DisplayedGhostHealth);
	}
}

void UIronveilHUDWidget::UpdateItems(const FIronveilHUDViewData& Data)
{
	auto ShowIf = [](UWidget* Widget, bool bShown)
	{
		if (Widget)
		{
			Widget->SetVisibility(bShown ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
		}
	};

	if (GearStatus)
	{
		GearStatus->SetView(Data.HelmetLevel, Data.HelmetLeft, Data.VestLevel, Data.VestLeft, Data.BagLevel);
	}

	ShowIf(HealingItemsChip, Data.bAlive && Data.HealingItems > 0);
	if (HealingItemsText)
	{
		HealingItemsText->SetText(FText::AsNumber(Data.HealingItems));
	}
	if (HealIconText && Data.HealGlyph)
	{
		HealIconText->SetText(UIronveilUIResources::GetIconText(Data.HealGlyph));
	}

	ShowIf(HealingRow, Data.bAlive && Data.bHealing);
	if (HealingBar)
	{
		HealingBar->SetPercent(Data.HealingProgress);
	}

	ShowIf(OtherWeaponGroup, Data.bAlive && !Data.OtherWeaponName.IsEmpty());
	if (OtherWeaponText)
	{
		// The weapon on the back: its name and what it has loaded and in reserve, so a switch is never a surprise.
		FText Other = Data.OtherWeaponName;
		for (int32 Index = 0; Index < UE_ARRAY_COUNT(Data.WeaponSlots); ++Index)
		{
			const FIronveilWeaponSlotView& SlotView = Data.WeaponSlots[Index];
			if (SlotView.bCarried && !SlotView.bActive)
			{
				Other = FText::Format(LOCTEXT("OtherWeapon", "{0}  {1}  {2} / {3}"), FText::AsNumber(Index + 1), SlotView.Name, SlotView.MagazineAmmo, SlotView.ReserveAmmo);
			}
		}
		OtherWeaponText->SetText(Other);
	}

	// On touch the pick-up button names the weapon instead.
	ShowIf(PickupPromptPanel, Data.bAlive && !Data.PickupPrompt.IsEmpty() && !bTouchLayout);
	if (PickupPromptText)
	{
		PickupPromptText->SetText(Data.PickupPrompt);
	}
}

void UIronveilHUDWidget::UpdateMatchTimer(float SecondsRemaining)
{
	const bool bShown = SecondsRemaining >= 0.f;
	if (MatchTimerGroup)
	{
		MatchTimerGroup->SetVisibility(bShown ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
	if (!bShown || !MatchTimerText)
	{
		return;
	}

	const int32 Seconds = FMath::CeilToInt(SecondsRemaining);
	MatchTimerText->SetText(FText::FromString(FString::Printf(TEXT("%d:%02d"), Seconds / 60, Seconds % 60)));
	MatchTimerText->SetColorAndOpacity(FSlateColor(Seconds <= TimerWarningSeconds ? IronveilUIStyle::DangerColor : IronveilUIStyle::TextColor));
}

void UIronveilHUDWidget::UpdateSpectating(const FIronveilHUDViewData& Data)
{
	using namespace IronveilUIStyle;
	if (SpectatePanel)
	{
		SpectatePanel->SetVisibility(Data.bSpectating ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
	if (!Data.bSpectating)
	{
		InspectShownName = FText::GetEmpty();
		return;
	}

	// A new player: the panel's contents fade and slide in over a moment, the panel itself stays.
	if (!Data.SpectatedName.EqualTo(InspectShownName))
	{
		InspectShownName = Data.SpectatedName;
		InspectChangedAt = PulseClock;
	}
	if (InspectBody)
	{
		const float In = FMath::Clamp((PulseClock - InspectChangedAt) / 0.3f, 0.f, 1.f);
		const float Eased = 1.f - FMath::Square(1.f - In);
		InspectBody->SetRenderOpacity(Eased);
		InspectBody->SetRenderTranslation(FVector2D((1.f - Eased) * 18.f, 0.f));
	}

	if (InspectHints)
	{
		InspectHints->SetVisibility(bTouchLayout ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	}
	if (InspectKilledByRow && InspectKilledByText)
	{
		InspectKilledByText->SetText(Data.KilledByLine);
		InspectKilledByRow->SetVisibility(Data.KilledByLine.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	}
	if (InspectTag && InspectTagBack)
	{
		InspectTag->SetText(Data.bSpectatingTeammate ? LOCTEXT("InspectTeammate", "Teammate") : LOCTEXT("InspectEnemy", "Enemy"));
		InspectTagBack->SetBrushColor(Data.bSpectatingTeammate ? InfoColor : DangerColor);
	}
	if (InspectCounter)
	{
		InspectCounter->SetText(Data.SpectateCount > 1
			? FText::Format(LOCTEXT("InspectCounter", "{0} / {1}"), FText::AsNumber(Data.SpectateIndex), FText::AsNumber(Data.SpectateCount))
			: FText::GetEmpty());
	}
	if (SpectatedNameText)
	{
		SpectatedNameText->SetText(Data.SpectatedName);
		SpectatedNameText->SetColorAndOpacity(FSlateColor(Data.SpectatedColor));
	}
	if (InspectStatus)
	{
		InspectStatus->SetText(Data.bSpectatedKnockedDown ? LOCTEXT("InspectKnocked", "Knocked down") : LOCTEXT("InspectAlive", "Alive"));
		InspectStatus->SetColorAndOpacity(FSlateColor(Data.bSpectatedKnockedDown ? DangerColor : HealthColor));
	}
	// Health always shows; knocked down, the bar is the knock health bleeding away, in red.
	if (SpectatedHealthBar)
	{
		SpectatedHealthBar->SetPercent(Data.bSpectatedKnockedDown ? Data.SpectatedKnockNormalized : Data.SpectatedHealthNormalized);
		SpectatedHealthBar->SetFillColorAndOpacity(Data.bSpectatedKnockedDown || Data.SpectatedHealthNormalized < 0.3f ? DangerColor : HealthColor);
	}
	if (InspectHealthText)
	{
		InspectHealthText->SetText(FText::AsNumber(FMath::CeilToInt(Data.bSpectatedKnockedDown ? Data.SpectatedKnockHealth : Data.SpectatedHealth)));
		InspectHealthText->SetColorAndOpacity(FSlateColor(Data.bSpectatedKnockedDown ? DangerColor : TextColor));
	}
	// Armour: a teammate's exact level shows as a bar; anyone else's only as worn or not.
	if (SpectatedArmorBar)
	{
		SpectatedArmorBar->SetPercent(Data.SpectatedArmorNormalized);
		SpectatedArmorBar->SetVisibility(Data.bSpectatingTeammate && Data.SpectatedArmorNormalized > 0.f ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Hidden);
	}
	if (SpectatedDetailText)
	{
		const FText Weapon = Data.SpectatedWeapon.IsEmpty() ? LOCTEXT("InspectUnarmed", "Hands free") : Data.SpectatedWeapon;
		const FText Armour = Data.bSpectatedArmored ? LOCTEXT("InspectArmour", "Armour worn") : LOCTEXT("InspectNoArmour", "No armour");
		SpectatedDetailText->SetText(FText::Format(LOCTEXT("InspectVisible", "{0}   ·   {1}   ·   {2} {2}|plural(one=elimination,other=eliminations)"),
			Weapon, Armour, Data.SpectatedEliminations));
	}
	if (InspectTeamText)
	{
		if (Data.bSpectatedTeamDetail)
		{
			// No-break spaces hold each label to its value, so a narrow panel wraps only between items.
			InspectTeamText->SetText(FText::Format(LOCTEXT("InspectTeamDetail", "Ammo {0} | {1}  ·  Heals {2}  ·  Throwables {3}  ·  {4}"),
				FText::AsNumber(Data.SpectatedMagazineAmmo), FText::AsNumber(Data.SpectatedReserveAmmo), FText::AsNumber(Data.SpectatedHealingItems),
				FText::AsNumber(Data.SpectatedThrowables), Data.SpectatedBagLevel > 0 ? FText::Format(LOCTEXT("InspectBag", "Bag Lv{0}"), FText::AsNumber(Data.SpectatedBagLevel)) : LOCTEXT("InspectNoBag", "No bag")));
			InspectTeamText->SetColorAndOpacity(FSlateColor(TextColor));
		}
		else
		{
			InspectTeamText->SetText(Data.bSpectatingTeammate ? LOCTEXT("InspectTeamWaiting", "Team details arriving") : LOCTEXT("InspectHidden", "Enemy loadout hidden"));
			InspectTeamText->SetColorAndOpacity(FSlateColor(MutedTextColor));
		}
	}
}

void UIronveilHUDWidget::SetScoreboardVisible(bool bVisible)
{
	if (Scoreboard)
	{
		Scoreboard->SetVisibility(bVisible ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
}

void UIronveilHUDWidget::UpdateScoreboard(const FScoreboardView& View)
{
	if (Scoreboard)
	{
		Scoreboard->SetView(View);
	}
}

void UIronveilHUDWidget::UpdateAmmo(const FIronveilHUDViewData& Data)
{
	using namespace IronveilUIStyle;

	if (AmmoCard)
	{
		AmmoCard->SetVisibility(Data.bHasWeapon && Data.bAlive && !bTouchLayout ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Hidden);
	}
	if (!Data.bHasWeapon)
	{
		return;
	}

	// The weapon in hand's card says what needs doing itself (reload, no ammo, reloading).
	if (WeaponCard)
	{
		for (const FIronveilWeaponSlotView& SlotView : Data.WeaponSlots)
		{
			if (SlotView.bActive)
			{
				WeaponCard->SetView(SlotView, Data.bReloading, Data.ReloadProgress);
			}
		}
	}
	if (ThrowChip)
	{
		ThrowChip->SetVisibility(Data.Throwables > 0 ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Hidden);
		ThrowCountText->SetText(FText::AsNumber(Data.Throwables));
		if (Data.ThrowGlyph)
		{
			ThrowIconText->SetText(UIronveilUIResources::GetIconText(Data.ThrowGlyph));
		}
	}
}

void UIronveilHUDWidget::UpdateStatus(const FIronveilHUDViewData& Data)
{
	using namespace IronveilUIStyle;
	if (!StatusPanel)
	{
		return;
	}
	const bool bShown = Data.bAlive && (Data.bKnockedDown || Data.bReviving);
	StatusPanel->SetVisibility(bShown ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	if (!bShown)
	{
		return;
	}
	if (Data.bKnockedDown)
	{
		// The red bar is the knock health bleeding away; a teammate's revive fills a white one instead.
		StatusTitle->SetText(Data.bBeingRevived ? LOCTEXT("BeingRevived", "Being revived") : LOCTEXT("KnockedDown", "Knocked down"));
		StatusTitle->SetColorAndOpacity(FSlateColor(Data.bBeingRevived ? TextColor : DangerColor));
		StatusBar->SetPercent(Data.bBeingRevived ? Data.ReviveProgress : Data.KnockHealthNormalized);
		StatusBar->SetFillColorAndOpacity(Data.bBeingRevived ? TextColor : DangerColor);
		StatusCaption->SetText(Data.bBeingRevived ? LOCTEXT("StayDown", "Stay down, a teammate is on it")
			: FText::Format(LOCTEXT("Bleeding", "{0} HP left: crawl to cover and wait for a teammate"), FText::AsNumber(FMath::CeilToInt(Data.KnockHealth))));
	}
	else
	{
		StatusTitle->SetText(FText::Format(LOCTEXT("Reviving", "Reviving {0}"), Data.ReviveName));
		StatusTitle->SetColorAndOpacity(FSlateColor(AccentColor));
		StatusBar->SetPercent(Data.ReviveProgress);
		StatusBar->SetFillColorAndOpacity(AccentColor);
		StatusCaption->SetText(LOCTEXT("StopRevive", "Interact again to stop"));
	}
}

void UIronveilHUDWidget::UpdateCrosshair(float SpreadDegrees, bool bVisible, bool bOnEnemy)
{
	// White normally, red the moment the centre is on an enemy (and back as soon as it leaves).
	if (bOnEnemy != bCrosshairOnEnemy)
	{
		bCrosshairOnEnemy = bOnEnemy;
		for (UBorder* Fill : CrosshairFills)
		{
			if (Fill)
			{
				Fill->SetBrushColor(bOnEnemy ? EnemyRedColor : CrosshairColor);
			}
		}
	}

	const float Offset = CrosshairBaseGap + SpreadDegrees * CrosshairPixelsPerDegree + CrosshairBarLength * 0.5f;
	const FVector2D Positions[5] = {
		FVector2D(0.f, -Offset),
		FVector2D(0.f, Offset),
		FVector2D(-Offset, 0.f),
		FVector2D(Offset, 0.f),
		FVector2D::ZeroVector
	};

	for (int32 Index = 0; Index < CrosshairSlots.Num() && Index < 5; ++Index)
	{
		CrosshairSlots[Index]->SetPosition(Positions[Index]);
		CrosshairBars[Index]->SetVisibility(bVisible ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
}

void UIronveilHUDWidget::UpdateScope(const FIronveilHUDViewData& Data)
{
	const bool bScoped = Data.bAlive && Data.bScoped;
	const bool bLens = bScoped && Data.ScopeZoom >= ScopeLensMinZoom;
	const auto Show = [](UWidget* Widget, bool bVisible)
	{
		if (Widget)
		{
			Widget->SetVisibility(bVisible ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
		}
	};
	Show(ScopeVignette, bScoped && !bLens);
	Show(ScopeLensPanel, bLens);
	Show(RedDot, bScoped && !bLens);
	Show(ScopeZoomText, bScoped);

	if (bLens && ScopeLensBox)
	{
		const float ScreenHeight = GetCachedGeometry().GetLocalSize().Y;
		if (ScreenHeight > 0.f && !FMath::IsNearlyEqual(ScreenHeight, AppliedScopeLensSize, 1.f))
		{
			AppliedScopeLensSize = ScreenHeight;
			ScopeLensBox->SetWidthOverride(ScreenHeight);
			ScopeLensBox->SetHeightOverride(ScreenHeight);
		}
	}
	if (bScoped && ScopeZoomText && !FMath::IsNearlyEqual(Data.ScopeZoom, DisplayedScopeZoom))
	{
		DisplayedScopeZoom = Data.ScopeZoom;
		FNumberFormattingOptions Format;
		Format.MaximumFractionalDigits = 2;
		ScopeZoomText->SetText(FText::Format(LOCTEXT("ScopeZoom", "{0}×"), FText::AsNumber(Data.ScopeZoom, &Format)));
	}
}

void UIronveilHUDWidget::ShowHitMarker(bool bKilled, bool bHeadshot)
{
	if (!HitMarker)
	{
		return;
	}

	// White for the body, red for the head; a kill is red and pops larger.
	const FLinearColor Color = (bKilled || bHeadshot) ? EnemyRedColor : FLinearColor::White;
	for (UBorder* Tick : HitMarkerTicks)
	{
		if (Tick)
		{
			Tick->SetBrushColor(Color);
		}
	}
	HitMarkerDuration = bKilled ? HitMarkerKillDuration : HitMarkerHitDuration;
	HitMarkerPeakScale = bKilled ? 1.7f : 1.35f;
	HitMarkerTimeLeft = HitMarkerDuration;
}

void UIronveilHUDWidget::ShowDamageNumber(const FVector& WorldLocation, float Amount, bool bHeadshot, bool bKilled)
{
	if (DamageNumbers.Num() == 0 || Amount <= 0.f)
	{
		return;
	}

	// A burst on one target adds up into one number that stays on the target and punches with every hit. Separate
	// numbers per bullet piled into an unreadable clump ("2220 20") at automatic fire rates.
	for (int32 Index = 0; Index < DamageNumbers.Num(); ++Index)
	{
		FDamageNumberState& Existing = DamageNumbers[Index];
		if (Existing.bActive && Existing.PunchAge < DamageNumberMergeWindow
			&& FVector::DistSquared(Existing.WorldLocation, WorldLocation) < FMath::Square(DamageNumberMergeDistance))
		{
			Existing.Total += Amount;
			Existing.PunchAge = 0.f;
			// The rise waits until the burst ends, so the number does not crawl away while hits still land.
			Existing.Age = FMath::Min(Existing.Age, DamageNumberPopTime);
			Existing.bHeadshot |= bHeadshot;
			Existing.PeakScale = bKilled ? 1.9f : (Existing.bHeadshot ? 1.5f : 1.3f);
			UTextBlock* Merged = DamageNumberTexts[Index];
			Merged->SetText(FText::AsNumber(FMath::Max(1, FMath::RoundToInt(Existing.Total))));
			Merged->SetColorAndOpacity(FSlateColor(Existing.bHeadshot ? HeadshotNumberColor : BodyNumberColor));
			return;
		}
	}

	// A free slot, else the oldest number gives way.
	int32 Chosen = 0;
	for (int32 Index = 0; Index < DamageNumbers.Num(); ++Index)
	{
		if (!DamageNumbers[Index].bActive)
		{
			Chosen = Index;
			break;
		}
		if (DamageNumbers[Index].Age > DamageNumbers[Chosen].Age)
		{
			Chosen = Index;
		}
	}

	// Quick shots fan out over five places a little apart, so each bullet's number stays readable.
	const int32 Sequence = DamageNumbersShown++;
	FDamageNumberState& State = DamageNumbers[Chosen];
	State.WorldLocation = WorldLocation;
	State.Offset = FVector2D(((Sequence % 5) - 2) * 18.f, -18.f - ((Sequence / 5) % 3) * 12.f);
	State.Age = 0.f;
	State.PunchAge = 0.f;
	State.Total = Amount;
	State.PeakScale = bKilled ? 1.9f : (bHeadshot ? 1.7f : 1.45f);
	State.bHeadshot = bHeadshot;
	State.bActive = true;

	UTextBlock* Number = DamageNumberTexts[Chosen];
	Number->SetText(FText::AsNumber(FMath::Max(1, FMath::RoundToInt(Amount))));
	Number->SetColorAndOpacity(FSlateColor(bHeadshot ? HeadshotNumberColor : BodyNumberColor));
	Number->SetVisibility(ESlateVisibility::Hidden);
}

void UIronveilHUDWidget::UpdateDamageNumbers(float DeltaSeconds)
{
	APlayerController* Player = GetOwningPlayer();
	for (int32 Index = 0; Index < DamageNumbers.Num(); ++Index)
	{
		FDamageNumberState& State = DamageNumbers[Index];
		if (!State.bActive)
		{
			continue;
		}
		UTextBlock* Number = DamageNumberTexts[Index];
		State.Age += DeltaSeconds;
		State.PunchAge += DeltaSeconds;
		FVector2D Position;
		const bool bOnScreen = Player && UWidgetLayoutLibrary::ProjectWorldLocationToWidgetPosition(Player, State.WorldLocation, Position, /*bPlayerViewportRelative*/ false);
		if (State.Age >= DamageNumberLifetime)
		{
			State.bActive = false;
			Number->SetVisibility(ESlateVisibility::Collapsed);
			continue;
		}
		if (!bOnScreen)
		{
			Number->SetVisibility(ESlateVisibility::Hidden);
			continue;
		}

		// Pops in large, settles, drifts up and fades at the end.
		const float Life = State.Age / DamageNumberLifetime;
		const float Settle = IronveilUIMotion::EaseOutCubic(FMath::Clamp(State.PunchAge / DamageNumberPopTime, 0.f, 1.f));
		const float Scale = FMath::Lerp(State.PeakScale, 1.f, Settle) * (State.bHeadshot ? DamageNumberHeadScale : 1.f);
		DamageNumberSlots[Index]->SetPosition(Position + State.Offset - FVector2D(0.f, DamageNumberRise * IronveilUIMotion::EaseOutCubic(Life)));
		Number->SetRenderScale(FVector2D(Scale));
		Number->SetRenderOpacity(FMath::Clamp((DamageNumberLifetime - State.Age) / DamageNumberFadeTime, 0.f, 1.f));
		Number->SetVisibility(ESlateVisibility::HitTestInvisible);
	}
}

void UIronveilHUDWidget::ShowDamageTaken()
{
	DamageFlashTimeLeft = DamageFlashDuration;
	DamageIndicatorTimeLeft = DamageIndicatorDuration;
	GhostHoldTimeLeft = GhostHoldSeconds;
}

void UIronveilHUDWidget::ShowCenterMessage(TCHAR Icon, const FText& Eyebrow, const FText& Headline, const FLinearColor& Color)
{
	if (!CenterMessage)
	{
		return;
	}

	CenterMessage->SetText(Headline);
	if (CenterEyebrow)
	{
		CenterEyebrow->SetText(Eyebrow);
		CenterEyebrow->SetColorAndOpacity(FSlateColor(Color));
	}
	if (CenterIcon)
	{
		CenterIcon->SetText(UIronveilUIResources::GetIconText(Icon));
	}
	if (CenterBadge)
	{
		CenterBadge->SetBrushColor(Color);
	}
	if (CenterStripe)
	{
		CenterStripe->SetBrushColor(Color);
	}
	CenterMessageTimeLeft = CenterMessageDuration;
	if (CenterBanner)
	{
		// Measured with the new name now, so a callout that lands beside the Nearby list starts clear of it.
		CenterBanner->ForceLayoutPrepass();
		CalloutShift = GetCalloutTargetShift();
	}
}

void UIronveilHUDWidget::ShowDeathCard(const FIronveilDeathCardView& View)
{
	// A "You're down" callout still on screen gives way: the card sits just under where the callout would be.
	CenterMessageTimeLeft = 0.f;
	if (DeathCard)
	{
		DeathCard->Show(View);
	}
}

void UIronveilHUDWidget::KeepCalloutLeftOf(TOptional<float> AbsoluteX)
{
	CalloutRightLimit = AbsoluteX;
}

float UIronveilHUDWidget::GetCalloutTargetShift() const
{
	const UCanvasPanelSlot* BannerSlot = CenterBanner ? Cast<UCanvasPanelSlot>(CenterBanner->Slot) : nullptr;
	const UPanelWidget* Frame = CenterBanner ? CenterBanner->GetParent() : nullptr;
	if (!CalloutRightLimit.IsSet() || !BannerSlot || !Frame)
	{
		return 0.f;
	}
	// The callout's unshifted place comes from its slot and its wanted size, not from where it was last drawn: hidden
	// between messages, it is not drawn, and that place would still hold the previous name's width.
	const FGeometry& FrameGeometry = Frame->GetCachedGeometry();
	const float Width = CenterBanner->GetDesiredSize().X;
	const float Left = BannerSlot->GetAnchors().Minimum.X * FrameGeometry.GetLocalSize().X + BannerSlot->GetPosition().X
		- BannerSlot->GetAlignment().X * Width;
	const float Limit = FrameGeometry.AbsoluteToLocal(FVector2D(CalloutRightLimit.GetValue(), 0.f)).X - CallOutListGap;
	// It slides no further than the screen margin; a name too long for that keeps whatever overlap is left.
	return -FMath::Clamp(Left + Width - Limit, 0.f, FMath::Max(Left - ScreenMargin, 0.f));
}

void UIronveilHUDWidget::AddFeedEntry(const FIronveilFeedEntry& Entry)
{
	using namespace IronveilUIStyle;

	if (!EliminationFeed)
	{
		return;
	}

	if (FeedLines.Num() >= MaxFeedLines)
	{
		if (UWidget* Oldest = FeedLines[0].Widget.Get())
		{
			Oldest->RemoveFromParent();
		}
		FeedLines.RemoveAt(0);
	}

	const FLinearColor NameColor = Entry.bHighlight ? AccentColor : TextColor;
	UBorder* Pill = MakePanel(WidgetTree, EPanelStyle::Pill);
	if (Entry.bHighlight)
	{
		Pill->SetBrush(MakeRoundedBrush(PanelColor, 0.f, AccentColor, 1.5f));
	}
	Pill->SetPadding(FMargin(16.f, 5.f, 18.f, 5.f));
	UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	Pill->SetContent(Row);

	auto AddToRow = [Row](UWidget* Child, const FMargin& ChildPadding)
	{
		UHorizontalBoxSlot* ChildSlot = Row->AddChildToHorizontalBox(Child);
		ChildSlot->SetVerticalAlignment(VAlign_Center);
		ChildSlot->SetPadding(ChildPadding);
	};

	// What did it, between the names: the weapon's silhouette, then a target for a headshot.
	const TCHAR CauseGlyph = Entry.CauseGlyph ? Entry.CauseGlyph : IronveilIcons::Kill;
	if (!Entry.Eliminator.IsEmpty())
	{
		AddToRow(MakeText(WidgetTree, Entry.Eliminator, ETextStyle::Label, NameColor), FMargin(0.f));
		AddToRow(MakeIcon(WidgetTree, CauseGlyph, FeedCauseGlyphSize, TextColor), FMargin(10.f, 0.f, Entry.bHeadshot ? 4.f : 10.f, 0.f));
		if (Entry.bHeadshot)
		{
			AddToRow(MakeIcon(WidgetTree, IronveilIcons::Headshot, 18.f, AccentColor), FMargin(0.f, 0.f, 10.f, 0.f));
		}
		AddToRow(MakeText(WidgetTree, Entry.Victim, ETextStyle::Label, NameColor), FMargin(0.f));
	}
	else
	{
		AddToRow(MakeIcon(WidgetTree, CauseGlyph, FeedCauseGlyphSize, MutedTextColor), FMargin(0.f, 0.f, 10.f, 0.f));
		AddToRow(MakeText(WidgetTree, FText::Format(LOCTEXT("FeedNoEliminator", "{0} was eliminated"), Entry.Victim), ETextStyle::Label, NameColor), FMargin(0.f));
	}

	UVerticalBoxSlot* LineSlot = EliminationFeed->AddChildToVerticalBox(Pill);
	LineSlot->SetHorizontalAlignment(HAlign_Right);
	LineSlot->SetPadding(FMargin(0.f, 0.f, 0.f, 6.f));
	Pill->SetRenderOpacity(0.f);

	FFeedLine& Line = FeedLines.AddDefaulted_GetRef();
	Line.Widget = Pill;
	Line.TimeLeft = FeedLineLifetime;
	Line.Intro = FUITween(FeedIntroTime);
}

void UIronveilHUDWidget::UpdateFeed(float DeltaSeconds)
{
	for (int32 Index = FeedLines.Num() - 1; Index >= 0; --Index)
	{
		FFeedLine& Line = FeedLines[Index];
		UWidget* Widget = Line.Widget.Get();
		Line.TimeLeft -= DeltaSeconds;
		if (!Widget || Line.TimeLeft <= 0.f)
		{
			if (Widget)
			{
				Widget->RemoveFromParent();
			}
			FeedLines.RemoveAt(Index);
			continue;
		}

		// Slides in from the right, fades out at the end of its life.
		Line.Intro.Advance(DeltaSeconds);
		const float Intro = IronveilUIMotion::EaseOutCubic(Line.Intro.Alpha());
		Widget->SetRenderTranslation(FVector2D(40.f * (1.f - Intro), 0.f));
		Widget->SetRenderOpacity(Intro * FMath::Clamp(Line.TimeLeft / FeedFadeTime, 0.f, 1.f));
	}
}

void UIronveilHUDWidget::UpdateTransientEffects(const FIronveilHUDViewData& Data, float DeltaSeconds)
{
	if (HitMarker)
	{
		HitMarkerTimeLeft = FMath::Max(HitMarkerTimeLeft - DeltaSeconds, 0.f);
		const float Remaining = HitMarkerDuration > 0.f ? HitMarkerTimeLeft / HitMarkerDuration : 0.f;
		// Pops out large, then settles while it fades.
		HitMarker->SetRenderOpacity(FMath::Clamp(Remaining * 1.5f, 0.f, 1.f));
		HitMarker->SetRenderScale(FVector2D(FMath::Lerp(1.f, HitMarkerPeakScale, Remaining * Remaining)));
	}

	if (DamageVignette)
	{
		DamageFlashTimeLeft = FMath::Max(DamageFlashTimeLeft - DeltaSeconds, 0.f);
		const float Flash = DamageFlashMaxOpacity * DamageFlashTimeLeft / DamageFlashDuration;
		const bool bLowHealth = Data.bAlive && Data.HealthNormalized <= LowHealthFraction;
		const float LowHealthPulse = bLowHealth ? 0.2f + 0.25f * IronveilUIMotion::Pulse(PulseClock, 1.1f) : 0.f;
		DamageVignette->SetRenderOpacity(FMath::Max(Flash, LowHealthPulse));
	}

	if (DamageIndicator)
	{
		DamageIndicatorTimeLeft = FMath::Max(DamageIndicatorTimeLeft - DeltaSeconds, 0.f);
		const bool bShow = Data.bHasDamageDirection && DamageIndicatorTimeLeft > 0.f;
		DamageIndicator->SetRenderOpacity(bShow ? 0.9f * FMath::Clamp(DamageIndicatorTimeLeft / 0.6f, 0.f, 1.f) : 0.f);
		if (bShow)
		{
			DamageIndicator->SetRenderTransformAngle(Data.DamageDirectionDegrees);
		}
	}

	if (CenterBanner)
	{
		CenterMessageTimeLeft = FMath::Max(CenterMessageTimeLeft - DeltaSeconds, 0.f);
		const float Elapsed = CenterMessageDuration - CenterMessageTimeLeft;
		const float FadeIn = FMath::Clamp(Elapsed / 0.15f, 0.f, 1.f);
		const float FadeOut = FMath::Clamp(CenterMessageTimeLeft / CenterMessageFadeTime, 0.f, 1.f);
		CenterBanner->SetRenderOpacity(FadeIn * FadeOut);
		CenterBanner->SetVisibility(CenterMessageTimeLeft > 0.f ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Hidden);
		CenterBanner->SetRenderScale(FVector2D(FMath::Lerp(CallOutPunchScale, 1.f, IronveilUIMotion::EaseOutCubic(Elapsed / CallOutPunchTime))));
		// Slides, rather than jumps, when the Nearby list comes or goes under a callout.
		CalloutShift = FMath::FInterpTo(CalloutShift, GetCalloutTargetShift(), DeltaSeconds, CallOutShiftSpeed);
		CenterBanner->SetRenderTranslation(FVector2D(CalloutShift, 0.f));
		if (CenterBadgeBox)
		{
			const float BadgeAlpha = IronveilUIMotion::EaseOutBack((Elapsed - CallOutBadgeDelay) / CallOutBadgePopTime);
			CenterBadgeBox->SetRenderScale(FVector2D(FMath::Lerp(0.4f, 1.f, BadgeAlpha)));
		}
		if (CenterStripe)
		{
			const float SweepAlpha = IronveilUIMotion::EaseOutCubic((Elapsed - CallOutSweepDelay) / CallOutSweepTime);
			CenterStripe->SetRenderScale(FVector2D(FMath::Max(SweepAlpha, 0.001f), 1.f));
		}
	}
}

#undef LOCTEXT_NAMESPACE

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
#include "Characters/IronveilCharacter.h"
#include "Drop/IronveilDropAir.h"
#include "UI/AirStreaksWidget.h"
#include "UI/DeathCardWidget.h"
#include "UI/DropHeightWidget.h"
#include "UI/GearWidgets.h"
#include "UI/IronveilUIStyle.h"
#include "UI/LandingMarkWidget.h"
#include "UI/ScoreboardWidget.h"

#define LOCTEXT_NAMESPACE "IronveilHUD"

namespace
{
	void ShowIf(UWidget* Widget, bool bShown)
	{
		if (Widget)
		{
			Widget->SetVisibility(bShown ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
		}
	}

	constexpr int32 MaxFeedLines = 5;
	/** Under a squad panel the feed is shorter, so the two together stay clear of the left fire button. */
	constexpr int32 MaxFeedLinesWithSquad = 3;
	constexpr int32 MaxSquadRows = 4;
	constexpr float SquadBadgeColumn = 38.f;
	constexpr float SquadBadgeSize = 27.f;
	const FVector2D SquadBarSize(214.f, 5.f);
	/** A longer name ends in dots, so the state mark and the metres after it keep their place. */
	constexpr float SquadNameWidth = 128.f;
	constexpr float FeedLineLifetime = 6.f;
	constexpr float FeedFadeTime = 0.6f;
	constexpr float FeedIntroTime = 0.25f;
	constexpr float HitMarkerHitDuration = 0.22f;
	constexpr float HitMarkerKillDuration = 0.5f;
	constexpr float DamageFlashDuration = 0.5f;
	constexpr float DamageFlashMaxOpacity = 0.6f;
	constexpr float DamageIndicatorDuration = 1.6f;
	constexpr float LowHealthFraction = 0.3f;
	constexpr float CenterMessageDuration = 2.8f;
	constexpr float CenterMessageFadeTime = 0.5f;
	/** The callout lands a little big and settles, then the line sweeps out under it. */
	constexpr float CallOutPunchTime = 0.2f;
	constexpr float CallOutPunchScale = 1.18f;
	constexpr float CallOutSweepDelay = 0.1f;
	constexpr float CallOutSweepTime = 0.4f;
	constexpr float CallOutTop = 78.f;
	constexpr float CallOutStripeWidth = 120.f;
	/** The plate behind the callout: at least this wide inside, and no taller than it must be, for the fight goes on under it. */
	constexpr float CallOutMinWidth = 170.f;
	const FMargin CallOutPadding(24.f, 8.f, 24.f, 10.f);
	constexpr float CallOutBandOpacity = 0.6f;
	/** Room between the callout and the phone's Nearby list, and how quickly it slides when the list comes or goes. */
	constexpr float CallOutListGap = 24.f;
	constexpr float CallOutShiftSpeed = 12.f;
	/** The plate behind the team's rows; the last row brings its own room under it. */
	const FMargin SquadPlatePadding(12.f, 6.f, 12.f, 1.f);
	constexpr float SquadPlateOpacity = 0.45f;
	constexpr float CrosshairBaseGap = 7.f;
	constexpr float CrosshairPixelsPerDegree = 8.f;
	constexpr float CrosshairBarLength = 11.f;
	constexpr float CrosshairBarThickness = 2.f;
	constexpr float RedDotSize = 30.f;
	constexpr float ScopeDotSize = 8.5f;
	constexpr float HealthBarWidth = 360.f;
	constexpr float SpectateBarWidth = 210.f;
	constexpr float HealthBarHeight = 6.f;
	/** The gradient behind the bottom edge, as TopShadeHeight is at the top: every edge of the HUD reads over them. */
	constexpr float BottomScrimHeight = 230.f;
	/**
	 * In the air the whole horizon lies behind the top edge, and at full strength the shade was a storm front along it, at half
	 * still a dark band. At the bottom it took a third of the light off the clouds and the land a player falls toward (the
	 * drop's world, round 3). The words there have dark edges of their own.
	 */
	constexpr float TopShadeInTheAir = 0.25f;
	constexpr float BottomShadeInTheAir = 0.4f;
	/** They change over a good second: at once, the picture's edges darkened in the moment the feet touched the ground. */
	constexpr float ShadePerSecond = 0.6f;
	constexpr float GhostHoldSeconds = 0.45f;
	constexpr float GhostDrainPerSecond = 0.7f;
	constexpr float ScreenMargin = 40.f;
	/** The top edge's own margins: the match line and the kill feed on the left, the minimap on the right. */
	const FVector2D TopMargin(28.f, 20.f);
	constexpr float FeedTop = 66.f;
	/** The match's clock stays away until it matters, and turns red for the last stretch. */
	constexpr int32 TimerShownSeconds = 60;
	constexpr int32 TimerWarningSeconds = 15;
	/** Under the compass (UMapHUDWidget: at 14, 44 tall). */
	constexpr float DeathCardTop = 82.f;
	/** The drop's one line, close under the compass and over the open canopy; and under the marker's distance when that hangs there. */
	constexpr float DropNoteTop = 78.f;
	constexpr float DropNoteTopMarked = 114.f;
	constexpr float DropNoteFontSize = 26.f;
	constexpr float DropNoteIconSize = 26.f;
	constexpr float DropNotePlate = 0.45f;
	/** A thin pale line round it, or the plate is lost over dark trees. It takes its share of the plate's own strength. */
	const FLinearColor DropNoteLine(0.5f, 0.52f, 0.5f);
	/** The edge's line stays this long after the player has steered away, and fades over the last of it. */
	constexpr float DropEdgeStays = 1.2f;
	constexpr float DropEdgeFades = 0.2f;
	/** Its whole sentence is read by then; after it the arrow says enough. */
	constexpr float DropEdgeWordsFor = 3.f;
	constexpr float DropHeightEases = 0.3f;
	constexpr float ScoreboardTop = 80.f;
	/** Weapon silhouettes are wide and short in their square, so they need more size than a pictogram to read. */
	constexpr float FeedCauseGlyphSize = 34.f;
	/** Their square glyph is mostly empty above and below, so it may overlap the lines either side of its own. */
	constexpr float FeedGlyphOverhang = -10.f;
	/** Anything but a weapon (a skull, a grenade, a fall) fills its glyph, so it stands no taller than the names. */
	constexpr float FeedMarkGlyphSize = 17.f;

	// Damage numbers: one for every hit, short-lived, in a column beside the target.
	constexpr int32 DamageNumberPoolSize = 12;
	constexpr float DamageNumberLifetime = 0.55f;
	constexpr float DamageNumberPopTime = 0.1f;
	constexpr float DamageNumberFadeTime = 0.2f;
	constexpr float DamageNumberRise = 14.f;
	/**
	 * Rounds take the column's rows in turn, a row high enough for its number: the rifle comes round to one when its number is gone.
	 * Aside is how far beside the hit, and how much further every other row, in layout units.
	 */
	constexpr int32 DamageNumberRows = 5;
	constexpr float DamageNumberRowHeight = 28.f;
	const FVector2D DamageNumberAside(42.f, 20.f);
	constexpr float DamageNumberFontSize = 27.f;
	/** Headshot numbers are drawn this much larger, so the hit zone reads at a glance as well as by colour. */
	constexpr float DamageNumberHeadScale = 1.2f;
	/** One shot's pellets come within this and share a number; the fastest weapon's next round comes after it. */
	constexpr float DamageNumberMergeWindow = 0.035f;
	/** How close two hits must land (cm) to count as the same target: one body, not the next player over. */
	constexpr float DamageNumberMergeDistance = 150.f;
	/** The number plate of a teammate who is out: grey enough to say so, light enough for the figure on it. */
	const FLinearColor OutMateColor = FLinearColor::FromSRGBColor(FColor(150, 153, 150));
	/** The spectate and knocked-down panels' ground. */
	const FLinearColor InspectGroundColor(0.004f, 0.005f, 0.005f, 0.6f);
	/**
	 * How far over the bottom edge the knocked-down and the revive panel's foot stands: the weapons are gone from there
	 * then, so it takes their place and leaves the bodies clear.
	 */
	constexpr float StatusBottom = 26.f;
	const FLinearColor CrosshairColor = IronveilUIStyle::TextColor.CopyWithNewOpacity(0.95f);

	/** The body reads as plain ink, the head warmer, the last hit red. */
	FLinearColor GetDamageNumberColor(bool bHeadshot, bool bKilled)
	{
		return bKilled ? IronveilUIStyle::DangerColor : (bHeadshot ? IronveilUIStyle::CriticalColor : IronveilUIStyle::TextColor);
	}

	/** A light fill inside a one-unit dark outline, so thin shapes read on any background. */
	UBorder* MakeOutlined(UWidgetTree* Tree, const FLinearColor& Fill, UBorder*& OutFill)
	{
		UBorder* Outline = IronveilUIStyle::MakeFill(Tree, IronveilUIStyle::BarTrackColor);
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

	/** Health's bar: a dark track, the light fill, and three fine gaps that quarter it. */
	UOverlay* MakeHealthBar(UWidgetTree* Tree, UProgressBar*& OutGhost, UProgressBar*& OutBar)
	{
		using namespace IronveilUIStyle;
		UOverlay* Layers = Tree->ConstructWidget<UOverlay>(UOverlay::StaticClass());
		const auto AddLayer = [Layers](UWidget* Layer)
		{
			UOverlaySlot* LayerSlot = Layers->AddChildToOverlay(Layer);
			LayerSlot->SetHorizontalAlignment(HAlign_Fill);
			LayerSlot->SetVerticalAlignment(VAlign_Fill);
		};
		// The ghost bar shows through the main bar's transparent track.
		OutGhost = Tree->ConstructWidget<UProgressBar>(UProgressBar::StaticClass());
		StyleProgressBar(OutGhost, BarTrackColor);
		OutGhost->SetFillColorAndOpacity(TextColor.CopyWithNewOpacity(0.4f));
		AddLayer(OutGhost);
		OutBar = Tree->ConstructWidget<UProgressBar>(UProgressBar::StaticClass());
		StyleProgressBar(OutBar, FLinearColor::Transparent);
		OutBar->SetFillColorAndOpacity(HealthColor);
		AddLayer(OutBar);
		UHorizontalBox* Quarters = Tree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
		for (int32 Quarter = 0; Quarter < 4; ++Quarter)
		{
			Quarters->AddChildToHorizontalBox(Tree->ConstructWidget<UOverlay>(UOverlay::StaticClass()))->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
			if (Quarter < 3)
			{
				USizeBox* Gap = Tree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
				Gap->SetWidthOverride(2.f);
				Gap->SetContent(MakeFill(Tree, BackdropColor));
				Quarters->AddChildToHorizontalBox(Gap)->SetVerticalAlignment(VAlign_Fill);
			}
		}
		AddLayer(Quarters);
		return Layers;
	}
}

const FVector2D UIronveilHUDWidget::SpectateStripSize(840.f, 96.f);

float FHealthGhost::Advance(float Health, float DeltaSeconds)
{
	if (Health < LastHealth - UE_KINDA_SMALL_NUMBER)
	{
		HoldLeft = GhostHoldSeconds;
	}
	LastHealth = Health;
	if (Health >= Shown)
	{
		Shown = Health;
	}
	else if (HoldLeft > 0.f)
	{
		HoldLeft -= DeltaSeconds;
	}
	else
	{
		Shown = FMath::Max(Shown - GhostDrainPerSecond * DeltaSeconds, Health);
	}
	return Shown;
}

UWidget* UIronveilHUDWidget::MakeSegmentedHealthBar(UWidgetTree* Tree, UProgressBar*& OutGhost, UProgressBar*& OutBar)
{
	return MakeHealthBar(Tree, OutGhost, OutBar);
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

	// The air rushing past a falling player lies on the picture itself, under every word.
	AirStreaks = WidgetTree->ConstructWidget<UAirStreaksWidget>(UAirStreaksWidget::StaticClass());
	AddFullScreen(Root, AirStreaks);
	LandingMark = WidgetTree->ConstructWidget<ULandingMarkWidget>(ULandingMarkWidget::StaticClass());
	AddFullScreen(Root, LandingMark);

	// Behind everything: the picture darkens a little towards the top and bottom edges, where the HUD's words are.
	TopScrim = MakeImage(WidgetTree, EIronveilUITexture::VerticalFade, FVector2D(256.f), ScrimColor);
	TopScrim->SetRenderScale(FVector2D(1.f, -1.f));
	UCanvasPanelSlot* TopScrimSlot = Root->AddChildToCanvas(TopScrim);
	TopScrimSlot->SetAnchors(FAnchors(0.f, 0.f, 1.f, 0.f));
	TopScrimSlot->SetOffsets(FMargin(0.f, 0.f, 0.f, TopShadeHeight));
	BottomScrim = MakeImage(WidgetTree, EIronveilUITexture::VerticalFade, FVector2D(256.f), ScrimColor);
	UCanvasPanelSlot* BottomScrimSlot = Root->AddChildToCanvas(BottomScrim);
	BottomScrimSlot->SetAnchors(FAnchors(0.f, 1.f, 1.f, 1.f));
	BottomScrimSlot->SetOffsets(FMargin(0.f, -BottomScrimHeight, 0.f, BottomScrimHeight));

	// Screen-centred effects sit outside the safe zone so they stay centred on the real screen.
	DamageVignette = MakeImage(WidgetTree, EIronveilUITexture::RadialVignette, FVector2D(256.f), DamageEdgeColor);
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
	UHorizontalBox* PromptRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	UHorizontalBoxSlot* PromptIconSlot = PromptRow->AddChildToHorizontalBox(MakeHudIcon(WidgetTree, IronveilIcons::PickUp, 20.f, AccentColor));
	PromptIconSlot->SetVerticalAlignment(VAlign_Center);
	PromptIconSlot->SetPadding(FMargin(0.f, 0.f, 10.f, 0.f));
	PickupPromptText = MakeHudText(WidgetTree, FText::GetEmpty(), ETextStyle::Label);
	PromptRow->AddChildToHorizontalBox(PickupPromptText)->SetVerticalAlignment(VAlign_Center);
	PickupPromptPanel = PromptRow;
	AddToCanvas(Root, PromptRow, FAnchors(0.5f), FVector2D(0.5f, 1.f), FVector2D(0.f, -64.f));
	PromptRow->SetVisibility(ESlateVisibility::Collapsed);

	// Left of the falling body, clear of the open canopy and of the stick.
	DropHeight = WidgetTree->ConstructWidget<UDropHeightWidget>(UDropHeightWidget::StaticClass());
	AddToCanvas(Root, DropHeight, FAnchors(0.5f), FVector2D(1.f, 0.5f), FVector2D(-480.f, -75.f));
	DropHeight->SetVisibility(ESlateVisibility::Collapsed);
	// Under the compass and the marker's line below it.
	UVerticalBox* Notes = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	UWidget* NotePlate = nullptr;
	DropNoteText = AddDropNote(Notes, nullptr, TextColor, NotePlate);
	DropNotePanel = NotePlate;
	UWidget* EdgePlate = nullptr;
	DropEdgeArrow = MakeHudIcon(WidgetTree, IronveilIcons::WayTo, DropNoteIconSize, CriticalColor);
	DropEdgeText = AddDropNote(Notes, DropEdgeArrow, CriticalColor, EdgePlate);
	DropEdgePanel = EdgePlate;
	AddToCanvas(Root, Notes, FAnchors(0.5f, 0.f), FVector2D(0.5f, 0.f), FVector2D(0.f, DropNoteTop));
	DropNotes = Notes;

	// Knocked down, or reviving: a title with the knock health left, a bar and a line under it, below the player's own
	// body and on the spectate panel's dark ground, since what lies behind it is as often bright grass as shade.
	UVerticalBox* StatusColumn = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	UBorder* StatusGround = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
	StatusGround->SetBrush(MakeRoundedBrush(InspectGroundColor, SmallCornerRadius));
	StatusGround->SetPadding(FMargin(22.f, 12.f, 22.f, 14.f));
	StatusGround->SetContent(StatusColumn);
	StatusPanel = StatusGround;
	UHorizontalBox* StatusHead = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	StatusTitle = MakeHudText(WidgetTree, FText::GetEmpty(), ETextStyle::Heading, DangerColor);
	UHorizontalBoxSlot* StatusTitleSlot = StatusHead->AddChildToHorizontalBox(StatusTitle);
	StatusTitleSlot->SetVerticalAlignment(VAlign_Center);
	StatusTitleSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	StatusHeart = MakeHudIcon(WidgetTree, IronveilIcons::Health, 18.f, DangerColor);
	UHorizontalBoxSlot* StatusHeartSlot = StatusHead->AddChildToHorizontalBox(StatusHeart);
	StatusHeartSlot->SetVerticalAlignment(VAlign_Center);
	StatusHeartSlot->SetPadding(FMargin(24.f, 0.f, 7.f, 0.f));
	StatusNumber = MakeHudText(WidgetTree, FText::GetEmpty(), ETextStyle::NumberSmall);
	StatusHead->AddChildToHorizontalBox(StatusNumber)->SetVerticalAlignment(VAlign_Center);
	StatusColumn->AddChildToVerticalBox(StatusHead);
	StatusBar = WidgetTree->ConstructWidget<UProgressBar>(UProgressBar::StaticClass());
	StyleProgressBar(StatusBar, BarTrackColor);
	USizeBox* StatusBarBox = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
	StatusBarBox->SetMinDesiredWidth(360.f);
	StatusBarBox->SetHeightOverride(HealthBarHeight);
	StatusBarBox->SetContent(StatusBar);
	UVerticalBoxSlot* StatusBarSlot = StatusColumn->AddChildToVerticalBox(StatusBarBox);
	StatusBarSlot->SetPadding(FMargin(0.f, 6.f, 0.f, 0.f));
	StatusCaption = MakeHudText(WidgetTree, FText::GetEmpty(), ETextStyle::Label);
	StatusColumn->AddChildToVerticalBox(StatusCaption)->SetPadding(FMargin(0.f, 8.f, 0.f, 0.f));
	AddToCanvas(Root, StatusPanel, FAnchors(0.5f, 1.f), FVector2D(0.5f, 1.f), FVector2D(0.f, -StatusBottom));
	StatusPanel->SetVisibility(ESlateVisibility::Collapsed);

	// Under the compass, and like it over the sights.
	UCanvasPanel* Middle = AddMiddleCanvas(WidgetTree, Root);
	UCanvasPanel* Content = AddSafeCanvas(WidgetTree, Root);

	// Centre callout for the player's own kills, knock-downs and death, under the compass: what happened, the name as
	// a headline and a line that sweeps out under it.
	UVerticalBox* Banner = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	UHorizontalBox* EyebrowRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	CenterIcon = MakeHudIcon(WidgetTree, IronveilIcons::Kill, 20.f, AccentColor);
	EyebrowRow->AddChildToHorizontalBox(CenterIcon)->SetVerticalAlignment(VAlign_Center);
	CenterEyebrow = MakeHudText(WidgetTree, FText::GetEmpty(), ETextStyle::Label, AccentColor);
	UHorizontalBoxSlot* EyebrowSlot = EyebrowRow->AddChildToHorizontalBox(CenterEyebrow);
	EyebrowSlot->SetVerticalAlignment(VAlign_Center);
	EyebrowSlot->SetPadding(FMargin(9.f, 0.f, 0.f, 0.f));
	Banner->AddChildToVerticalBox(EyebrowRow)->SetHorizontalAlignment(HAlign_Center);
	CenterMessage = MakeHudText(WidgetTree, FText::GetEmpty(), ETextStyle::Heading);
	UVerticalBoxSlot* MessageSlot = Banner->AddChildToVerticalBox(CenterMessage);
	MessageSlot->SetHorizontalAlignment(HAlign_Center);
	MessageSlot->SetPadding(FMargin(0.f, -2.f, 0.f, 4.f));
	CenterStripe = MakeFill(WidgetTree, AccentColor);
	CenterStripe->SetRenderTransformPivot(FVector2D(0.5f));
	Banner->AddChildToVerticalBox(MakeSized(WidgetTree, CenterStripe, FVector2D(CallOutStripeWidth, 2.f)))->SetHorizontalAlignment(HAlign_Center);
	UHorizontalBox* RewardRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	RewardRow->AddChildToHorizontalBox(MakeHudText(WidgetTree, LOCTEXT("RewardPlus", "+"), ETextStyle::Label, AccentColor));
	CenterReward = MakeHudText(WidgetTree, FText::GetEmpty(), ETextStyle::Label);
	RewardRow->AddChildToHorizontalBox(CenterReward);
	CenterRewardRow = RewardRow;
	UVerticalBoxSlot* RewardSlot = Banner->AddChildToVerticalBox(RewardRow);
	RewardSlot->SetHorizontalAlignment(HAlign_Center);
	RewardSlot->SetPadding(FMargin(0.f, 3.f, 0.f, 0.f));
	RewardRow->SetVisibility(ESlateVisibility::Collapsed);
	// On an even band: the words often stand on white cloud, where a soft shade only looked like a smudge.
	USizeBox* BannerBox = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
	BannerBox->SetMinDesiredWidth(CallOutMinWidth);
	BannerBox->SetContent(Banner);
	UOverlay* BannerBand = MakeStrip(WidgetTree, BannerBox, CallOutPadding, CallOutBandOpacity);
	CenterBanner = BannerBand;
	AddToCanvas(Middle, BannerBand, FAnchors(0.5f, 0.f), FVector2D(0.5f, 0.f), FVector2D(0.f, CallOutTop));
	BannerBand->SetRenderTransformPivot(FVector2D(0.5f));
	BannerBand->SetRenderOpacity(0.f);

	DeathCard = WidgetTree->ConstructWidget<UDeathCardWidget>(UDeathCardWidget::StaticClass());
	DeathCard->Setup();
	AddToCanvas(Middle, DeathCard, FAnchors(0.5f, 0.f), FVector2D(0.5f, 0.f), FVector2D(0.f, DeathCardTop));

	// How the player was eliminated, once the card has gone: one quiet line in its place while they watch the rest.
	UHorizontalBox* KilledByRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	UHorizontalBoxSlot* KilledIconSlot = KilledByRow->AddChildToHorizontalBox(MakeHudIcon(WidgetTree, IronveilIcons::Kill, 18.f, DangerColor));
	KilledIconSlot->SetVerticalAlignment(VAlign_Center);
	KilledIconSlot->SetPadding(FMargin(0.f, 0.f, 9.f, 0.f));
	InspectKilledByText = MakeHudText(WidgetTree, FText::GetEmpty(), ETextStyle::Label);
	KilledByRow->AddChildToHorizontalBox(InspectKilledByText)->SetVerticalAlignment(VAlign_Center);
	InspectKilledByRow = MakeStrip(WidgetTree, KilledByRow, FMargin(CallOutPadding.Left, 9.f, CallOutPadding.Right, 10.f), CallOutBandOpacity);
	AddToCanvas(Middle, InspectKilledByRow, FAnchors(0.5f, 0.f), FVector2D(0.5f, 0.f), FVector2D(0.f, DeathCardTop));
	InspectKilledByRow->SetVisibility(ESlateVisibility::Collapsed);

	// The match in one plain line at the top left: who is left, the player's kills, and the clock once it matters.
	UHorizontalBox* MatchStats = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	const auto AddStat = [this, MatchStats](TCHAR Icon, UTextBlock*& OutNumber, float Gap) -> UHorizontalBox*
	{
		UHorizontalBox* Stat = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
		Stat->AddChildToHorizontalBox(MakeHudIcon(WidgetTree, Icon, 19.f))->SetVerticalAlignment(VAlign_Center);
		OutNumber = MakeHudText(WidgetTree, FText::GetEmpty(), ETextStyle::NumberSmall);
		UHorizontalBoxSlot* NumberSlot = Stat->AddChildToHorizontalBox(OutNumber);
		NumberSlot->SetVerticalAlignment(VAlign_Center);
		NumberSlot->SetPadding(FMargin(8.f, 0.f, 0.f, 0.f));
		MatchStats->AddChildToHorizontalBox(Stat)->SetPadding(FMargin(Gap, 0.f, 0.f, 0.f));
		return Stat;
	};
	const auto AddUnit = [this](UHorizontalBox* Stat, const FText& Word) -> UTextBlock*
	{
		UTextBlock* Unit = MakeHudText(WidgetTree, Word, ETextStyle::Label);
		UHorizontalBoxSlot* UnitSlot = Stat->AddChildToHorizontalBox(Unit);
		UnitSlot->SetVerticalAlignment(VAlign_Center);
		UnitSlot->SetPadding(FMargin(6.f, 2.f, 0.f, 0.f));
		return Unit;
	};
	UTextBlock* NewAliveText = nullptr;
	AddUnit(AddStat(IronveilIcons::Group, NewAliveText, 0.f), LOCTEXT("Alive", "alive"));
	AliveText = NewAliveText;
	UTextBlock* NewKillsText = nullptr;
	KillsCaption = AddUnit(AddStat(IronveilIcons::Kill, NewKillsText, 24.f), LOCTEXT("Kills", "kills"));
	KillsText = NewKillsText;
	// After what stays, so nothing moves up when the last player has jumped.
	UTextBlock* NewAboardText = nullptr;
	UHorizontalBox* AboardStat = AddStat(IronveilIcons::Aircraft, NewAboardText, 24.f);
	AddUnit(AboardStat, LOCTEXT("Aboard", "aboard"));
	AboardText = NewAboardText;
	AboardGroup = AboardStat;
	AboardGroup->SetVisibility(ESlateVisibility::Collapsed);
	UTextBlock* NewTimerText = nullptr;
	UHorizontalBox* TimerStat = AddStat(IronveilIcons::Timer, NewTimerText, 24.f);
	AddUnit(TimerStat, LOCTEXT("TimeLeft", "left"));
	MatchTimerGroup = TimerStat;
	MatchTimerText = NewTimerText;
	MatchTimerGroup->SetVisibility(ESlateVisibility::Collapsed);
	AddToCanvas(Content, MatchStats, FAnchors(0.f, 0.f), FVector2D(0.f, 0.f), TopMargin);
	MatchLine = MatchStats;

	// Under the match line: the team, when there is one, then the kill feed right below it.
	UVerticalBox* TopLeft = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	SquadPanel = MakeStrip(WidgetTree, BuildSquadPanel(), SquadPlatePadding, SquadPlateOpacity);
	UVerticalBoxSlot* SquadSlot = TopLeft->AddChildToVerticalBox(SquadPanel);
	SquadSlot->SetHorizontalAlignment(HAlign_Left);
	// The plate reaches out round the rows, which stay in line with the match line above them.
	SquadSlot->SetPadding(FMargin(-SquadPlatePadding.Left, -SquadPlatePadding.Top, 0.f, 8.f));
	SquadPanel->SetVisibility(ESlateVisibility::Collapsed);
	EliminationFeed = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("EliminationFeed"));
	TopLeft->AddChildToVerticalBox(EliminationFeed);
	AddToCanvas(Content, TopLeft, FAnchors(0.f, 0.f), FVector2D(0.f, 0.f), FVector2D(TopMargin.X, FeedTop));

	HealthCard = BuildHealthCard();
	AddToCanvas(Content, HealthCard, FAnchors(0.f, 1.f), FVector2D(0.f, 1.f), FVector2D(ScreenMargin, -ScreenMargin));
	AmmoCard = BuildAmmoCard();
	AddToCanvas(Content, AmmoCard, FAnchors(1.f, 1.f), FVector2D(1.f, 1.f), FVector2D(-ScreenMargin, -ScreenMargin));

	// Bottom centre is clear of the health and ammo cards and, on touch, of the controls.
	SpectatePanel = BuildSpectatePanel();
	AddToCanvas(Content, SpectatePanel, FAnchors(0.5f, 1.f), FVector2D(0.5f, 1.f), FVector2D(0.f, -SpectateStripInset));
	SpectatePanel->SetVisibility(ESlateVisibility::Collapsed);

	// Added last so it draws over everything else. It hangs from just under the compass: centred, a full 16-player
	// list reached down onto the weapons and the spectator panel.
	Scoreboard = WidgetTree->ConstructWidget<UScoreboardWidget>(UScoreboardWidget::StaticClass(), TEXT("Scoreboard"));
	AddToCanvas(Content, Scoreboard, FAnchors(0.5f, 0.f), FVector2D(0.5f, 0.f), FVector2D(0.f, ScoreboardTop));
	Scoreboard->SetVisibility(ESlateVisibility::Collapsed);
}

UWidget* UIronveilHUDWidget::BuildSquadPanel()
{
	using namespace IronveilUIStyle;

	UVerticalBox* Panel = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	for (int32 Index = 0; Index < MaxSquadRows; ++Index)
	{
		FSquadRow& Row = SquadRows.AddDefaulted_GetRef();
		UHorizontalBox* Line = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
		const FNumberBadge Badge = MakeNumberBadge(WidgetTree, SquadBadgeSize);
		UHorizontalBoxSlot* BadgeSlot = Line->AddChildToHorizontalBox(MakeSized(WidgetTree, Badge.Root, FVector2D(SquadBadgeColumn, 38.f)));
		BadgeSlot->SetVerticalAlignment(VAlign_Center);
		// Under the middle of the match line's own icon.
		BadgeSlot->SetPadding(FMargin(-6.f, 0.f, 6.f, 0.f));
		UVerticalBox* Words = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
		UHorizontalBox* NameLine = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
		UTextBlock* Name = MakeHudText(WidgetTree, FText::GetEmpty(), ETextStyle::Caption);
		Name->SetTextOverflowPolicy(ETextOverflowPolicy::Ellipsis);
		USizeBox* NameBox = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
		NameBox->SetMaxDesiredWidth(SquadNameWidth);
		NameBox->SetContent(Name);
		NameLine->AddChildToHorizontalBox(NameBox)->SetVerticalAlignment(VAlign_Center);
		UTextBlock* StateIcon = MakeHudIcon(WidgetTree, IronveilIcons::Revive, 17.f, CriticalColor);
		UHorizontalBoxSlot* StateSlot = NameLine->AddChildToHorizontalBox(StateIcon);
		StateSlot->SetVerticalAlignment(VAlign_Center);
		StateSlot->SetPadding(FMargin(7.f, 0.f, 0.f, 0.f));
		UTextBlock* Metres = MakeHudText(WidgetTree, FText::GetEmpty(), ETextStyle::Caption);
		UHorizontalBoxSlot* MetresSlot = NameLine->AddChildToHorizontalBox(Metres);
		MetresSlot->SetVerticalAlignment(VAlign_Center);
		MetresSlot->SetHorizontalAlignment(HAlign_Right);
		MetresSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		Words->AddChildToVerticalBox(NameLine);
		UProgressBar* Bar = WidgetTree->ConstructWidget<UProgressBar>(UProgressBar::StaticClass());
		StyleProgressBar(Bar, BarTrackColor);
		UVerticalBoxSlot* BarSlot = Words->AddChildToVerticalBox(MakeSized(WidgetTree, Bar, SquadBarSize));
		BarSlot->SetHorizontalAlignment(HAlign_Left);
		BarSlot->SetPadding(FMargin(0.f, 1.f, 0.f, 0.f));
		Line->AddChildToHorizontalBox(Words)->SetVerticalAlignment(VAlign_Center);
		Panel->AddChildToVerticalBox(Line)->SetPadding(FMargin(0.f, 0.f, 0.f, 6.f));
		Line->SetVisibility(ESlateVisibility::Collapsed);
		Row.Row = Line;
		Row.Plate = Badge.Plate;
		Row.Number = Badge.Number;
		Row.StateIcon = StateIcon;
		Row.Name = Name;
		Row.Metres = Metres;
		Row.Bar = Bar;
	}
	SquadMoreText = MakeHudText(WidgetTree, FText::GetEmpty(), ETextStyle::Caption);
	Panel->AddChildToVerticalBox(SquadMoreText)->SetPadding(FMargin(SquadBadgeColumn, 0.f, 0.f, 0.f));
	return Panel;
}

void UIronveilHUDWidget::UpdateSquad(const FIronveilHUDViewData& Data)
{
	using namespace IronveilUIStyle;

	if (!SquadPanel)
	{
		return;
	}
	const bool bShown = Data.Mates.Num() > 0 && !Data.bViewCovered;
	SquadPanel->SetVisibility(bShown ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	if (!bShown)
	{
		return;
	}
	for (int32 Index = 0; Index < SquadRows.Num(); ++Index)
	{
		FSquadRow& Row = SquadRows[Index];
		const bool bUsed = Data.Mates.IsValidIndex(Index);
		Row.Row->SetVisibility(bUsed ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
		if (!bUsed)
		{
			continue;
		}
		const FIronveilMateView& Mate = Data.Mates[Index];
		const bool bDown = Mate.State == EIronveilMateState::Down;
		const bool bRevived = Mate.State == EIronveilMateState::BeingRevived;
		const bool bOut = Mate.State == EIronveilMateState::Out;
		SetNumberBadge(Row.Plate.Get(), Row.Number.Get(), Mate.Number, bOut ? OutMateColor : GetTeammateColor(Mate.Number));
		// Amber for someone on the ground: red belongs to the enemy.
		SetTextIfNew(Row.StateIcon.Get(), UIronveilUIResources::GetIconText(bOut ? IronveilIcons::Kill : IronveilIcons::Revive));
		SetColorIfNew(Row.StateIcon.Get(), bDown ? CriticalColor : bRevived ? AccentColor : MutedTextColor);
		Row.StateIcon->SetVisibility(Mate.State == EIronveilMateState::Up ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
		SetTextIfNew(Row.Metres.Get(), bOut || Mate.Metres < 0 ? FText::GetEmpty() : FText::Format(LOCTEXT("MateMetres", "{0} m"), FText::AsNumber(Mate.Metres)));
		SetTextIfNew(Row.Name.Get(), FText::FromString(Mate.Name));
		SetColorIfNew(Row.Name.Get(), bDown ? CriticalColor : bOut ? MutedTextColor : TextColor);
		// Hidden, not collapsed: the names keep their lines.
		Row.Bar->SetVisibility(bOut || Mate.Share < 0.f ? ESlateVisibility::Hidden : ESlateVisibility::HitTestInvisible);
		Row.Bar->SetPercent(FMath::Max(Mate.Share, 0.f));
		Row.Bar->SetFillColorAndOpacity(bDown ? CriticalColor : bRevived ? AccentColor : Mate.Share <= LowHealthFraction ? DangerColor : HealthColor);
	}
	const int32 More = Data.Mates.Num() - SquadRows.Num();
	SquadMoreText->SetVisibility(More > 0 ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	if (More > 0)
	{
		SetTextIfNew(SquadMoreText, FText::Format(LOCTEXT("SquadMore", "+{0} more"), More));
	}
}

UWidget* UIronveilHUDWidget::BuildSpectatePanel()
{
	using namespace IronveilUIStyle;

	// One flat strip along the bottom edge, so the watched player stands clear of it: whom they watch over what may be seen
	// of them, and (teammates only) what they carry.
	UVerticalBox* Column = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	const auto AddToRow = [](UHorizontalBox* Row, UWidget* Child, const FMargin& ChildPadding) -> UHorizontalBoxSlot*
	{
		UHorizontalBoxSlot* ChildSlot = Row->AddChildToHorizontalBox(Child);
		ChildSlot->SetVerticalAlignment(VAlign_Center);
		ChildSlot->SetPadding(ChildPadding);
		return ChildSlot;
	};

	// The name, how they stand to the player and their state after it, the place in the list at the end.
	UHorizontalBox* NameRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	AddToRow(NameRow, MakeHudIcon(WidgetTree, IronveilIcons::Spectate, 21.f), FMargin(0.f, 0.f, 10.f, 0.f));
	SpectatedNameText = MakeHudText(WidgetTree, FText::GetEmpty(), ETextStyle::Heading);
	AddToRow(NameRow, SpectatedNameText, FMargin(0.f));
	InspectTag = MakeHudText(WidgetTree, FText::GetEmpty(), ETextStyle::Label);
	AddToRow(NameRow, InspectTag, FMargin(12.f, 0.f, 0.f, 0.f));
	InspectStatus = MakeHudText(WidgetTree, FText::GetEmpty(), ETextStyle::Label, CriticalColor);
	AddToRow(NameRow, InspectStatus, FMargin(12.f, 0.f, 0.f, 0.f))->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	// How to move along, on a keyboard and gamepad (the phone has its own buttons at the strip's ends).
	UHorizontalBox* HintRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	AddToRow(HintRow, MakeHudIcon(WidgetTree, IronveilIcons::Previous, 17.f), FMargin(0.f));
	AddToRow(HintRow, MakeHudText(WidgetTree, LOCTEXT("InspectPrevious", "Aim"), ETextStyle::Caption), FMargin(2.f, 0.f, 18.f, 0.f));
	AddToRow(HintRow, MakeHudText(WidgetTree, LOCTEXT("InspectNext", "Fire"), ETextStyle::Caption), FMargin(0.f, 0.f, 2.f, 0.f));
	AddToRow(HintRow, MakeHudIcon(WidgetTree, IronveilIcons::Next, 17.f), FMargin(0.f));
	InspectHints = HintRow;
	AddToRow(NameRow, HintRow, FMargin(0.f, 2.f, 20.f, 0.f));
	InspectCounter = MakeHudText(WidgetTree, FText::GetEmpty(), ETextStyle::Label);
	AddToRow(NameRow, InspectCounter, FMargin(0.f, 2.f, 0.f, 0.f));
	Column->AddChildToVerticalBox(NameRow);

	// Under it: health (the knock health while down) with a teammate's armour as a finer line below, the weapon in hand,
	// and at the end what they have.
	UHorizontalBox* StateRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	UVerticalBox* Bars = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	UProgressBar* Bar = WidgetTree->ConstructWidget<UProgressBar>(UProgressBar::StaticClass());
	StyleProgressBar(Bar, BarTrackColor);
	Bar->SetFillColorAndOpacity(HealthColor);
	SpectatedHealthBar = Bar;
	Bars->AddChildToVerticalBox(MakeSized(WidgetTree, Bar, FVector2D(SpectateBarWidth, HealthBarHeight)));
	UProgressBar* WatchedArmorBar = WidgetTree->ConstructWidget<UProgressBar>(UProgressBar::StaticClass());
	StyleProgressBar(WatchedArmorBar, BarTrackColor);
	WatchedArmorBar->SetFillColorAndOpacity(InfoColor);
	SpectatedArmorBar = WatchedArmorBar;
	Bars->AddChildToVerticalBox(MakeSized(WidgetTree, WatchedArmorBar, FVector2D(SpectateBarWidth, 3.f)))->SetPadding(FMargin(0.f, 3.f, 0.f, 0.f));
	AddToRow(StateRow, Bars, FMargin(0.f));
	InspectHealthText = MakeHudText(WidgetTree, FText::GetEmpty(), ETextStyle::NumberSmall);
	// Raised onto the line of the smaller words after it.
	AddToRow(StateRow, MakeSized(WidgetTree, InspectHealthText, FVector2D(52.f, 37.f)), FMargin(12.f, 0.f, 16.f, 6.f));
	SpectatedDetailText = MakeHudText(WidgetTree, FText::GetEmpty(), ETextStyle::Label);
	AddToRow(StateRow, SpectatedDetailText, FMargin(0.f))->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	const auto AddKit = [this, &AddToRow, StateRow](TCHAR Icon) -> UTextBlock*
	{
		UHorizontalBox* Kit = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
		AddToRow(Kit, MakeHudIcon(WidgetTree, Icon, 19.f), FMargin(0.f, 0.f, 6.f, 0.f));
		UTextBlock* Amount = MakeHudText(WidgetTree, FText::GetEmpty(), ETextStyle::Label);
		AddToRow(Kit, Amount, FMargin(0.f));
		AddToRow(StateRow, Kit, FMargin(20.f, 0.f, 0.f, 0.f));
		return Amount;
	};
	InspectAmmoText = AddKit(IronveilIcons::Ammo);
	InspectHealsText = AddKit(IronveilIcons::Medkit);
	InspectThrowsText = AddKit(IronveilIcons::Grenade);
	InspectKillsText = AddKit(IronveilIcons::Kill);
	Column->AddChildToVerticalBox(StateRow);

	// Its own dark ground: what lies behind it is as often dry grass or a white wall as shade.
	UBorder* Ground = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
	Ground->SetBrush(MakeRoundedBrush(InspectGroundColor, SmallCornerRadius));
	Ground->SetPadding(FMargin(22.f, 0.f));
	Ground->SetVerticalAlignment(VAlign_Center);
	Ground->SetContent(Column);
	InspectBody = Column;
	// A fixed size, so the strip does not jump as names and numbers change.
	return MakeSized(WidgetTree, Ground, SpectateStripSize);
}

UWidget* UIronveilHUDWidget::BuildHealthCard()
{
	using namespace IronveilUIStyle;

	UVerticalBox* Column = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	HealthIcon = MakeHudIcon(WidgetTree, IronveilIcons::Health, 22.f, HealthColor);
	UHorizontalBoxSlot* IconSlot = Row->AddChildToHorizontalBox(HealthIcon);
	IconSlot->SetVerticalAlignment(VAlign_Center);
	IconSlot->SetPadding(FMargin(0.f, 0.f, 8.f, 0.f));
	HealthText = MakeHudText(WidgetTree, FText::GetEmpty(), ETextStyle::NumberSmall);
	Row->AddChildToHorizontalBox(HealthText)->SetVerticalAlignment(VAlign_Center);
	// The gear worn: helmet, vest and backpack, each its level and what is left of it.
	GearStatus = WidgetTree->ConstructWidget<UGearStatusWidget>(UGearStatusWidget::StaticClass());
	GearStatus->Setup(34.f, /*bWithBag*/ true);
	UHorizontalBoxSlot* GearSlot = Row->AddChildToHorizontalBox(GearStatus);
	GearSlot->SetVerticalAlignment(VAlign_Center);
	GearSlot->SetPadding(FMargin(22.f, 0.f, 0.f, 0.f));
	GearSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));

	// The healing item H would use and how many are carried, at the end of the row.
	UHorizontalBox* MedkitRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	HealIconText = MakeHudIcon(WidgetTree, IronveilIcons::Medkit, 20.f);
	UHorizontalBoxSlot* MedkitIconSlot = MedkitRow->AddChildToHorizontalBox(HealIconText);
	MedkitIconSlot->SetVerticalAlignment(VAlign_Center);
	MedkitIconSlot->SetPadding(FMargin(0.f, 0.f, 6.f, 0.f));
	HealingItemsText = MakeHudText(WidgetTree, FText::GetEmpty(), ETextStyle::NumberSmall);
	MedkitRow->AddChildToHorizontalBox(HealingItemsText)->SetVerticalAlignment(VAlign_Center);
	UHorizontalBoxSlot* HealKeySlot = MedkitRow->AddChildToHorizontalBox(MakeHudText(WidgetTree, LOCTEXT("HealKey", "H"), ETextStyle::Caption));
	HealKeySlot->SetVerticalAlignment(VAlign_Center);
	HealKeySlot->SetPadding(FMargin(6.f, 0.f, 0.f, 0.f));
	HealingItemsChip = MedkitRow;
	Row->AddChildToHorizontalBox(MedkitRow)->SetVerticalAlignment(VAlign_Center);
	Column->AddChildToVerticalBox(Row);

	UProgressBar* NewGhostBar = nullptr;
	UProgressBar* NewHealthBar = nullptr;
	UWidget* Bars = MakeHealthBar(WidgetTree, NewGhostBar, NewHealthBar);
	HealthGhostBar = NewGhostBar;
	HealthBar = NewHealthBar;
	Column->AddChildToVerticalBox(MakeSized(WidgetTree, Bars, FVector2D(HealthBarWidth, HealthBarHeight)))->SetPadding(FMargin(0.f, 6.f, 0.f, 0.f));

	// A heal in use, under the health it will give back.
	HealingBar = WidgetTree->ConstructWidget<UProgressBar>(UProgressBar::StaticClass());
	StyleProgressBar(HealingBar, BarTrackColor);
	HealingBar->SetFillColorAndOpacity(AccentColor);
	HealingRow = MakeSized(WidgetTree, HealingBar, FVector2D(HealthBarWidth, 3.f));
	Column->AddChildToVerticalBox(HealingRow)->SetPadding(FMargin(0.f, 4.f, 0.f, 0.f));
	HealingRow->SetVisibility(ESlateVisibility::Collapsed);
	return Column;
}

UWidget* UIronveilHUDWidget::BuildAmmoCard()
{
	using namespace IronveilUIStyle;

	UVerticalBox* Column = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());

	// Over the weapon: the throwable G throws (T picks another) on the left, the other carried weapon on the right.
	UHorizontalBox* NameRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	UHorizontalBox* ThrowRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	ThrowIconText = MakeHudIcon(WidgetTree, IronveilIcons::Grenade, 22.f);
	ThrowRow->AddChildToHorizontalBox(ThrowIconText)->SetVerticalAlignment(VAlign_Center);
	ThrowCountText = MakeHudText(WidgetTree, FText::GetEmpty(), ETextStyle::NumberSmall);
	UHorizontalBoxSlot* ThrowCountSlot = ThrowRow->AddChildToHorizontalBox(ThrowCountText);
	ThrowCountSlot->SetVerticalAlignment(VAlign_Center);
	ThrowCountSlot->SetPadding(FMargin(4.f, 0.f, 6.f, 0.f));
	ThrowRow->AddChildToHorizontalBox(MakeHudText(WidgetTree, LOCTEXT("ThrowKey", "G"), ETextStyle::Caption))->SetVerticalAlignment(VAlign_Center);
	ThrowChip = ThrowRow;
	NameRow->AddChildToHorizontalBox(ThrowRow)->SetVerticalAlignment(VAlign_Center);
	UHorizontalBoxSlot* GapSlot = NameRow->AddChildToHorizontalBox(MakeSized(WidgetTree, WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass()), FVector2D(16.f, 1.f)));
	GapSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	UHorizontalBox* OtherGroup = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	UHorizontalBoxSlot* SwapIconSlot = OtherGroup->AddChildToHorizontalBox(MakeHudIcon(WidgetTree, IronveilIcons::Swap, 20.f));
	SwapIconSlot->SetVerticalAlignment(VAlign_Center);
	SwapIconSlot->SetPadding(FMargin(0.f, 0.f, 6.f, 0.f));
	OtherWeaponText = MakeHudText(WidgetTree, FText::GetEmpty(), ETextStyle::Caption);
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

	// The scope stands before the one picture of the world, as in Free Fire: nothing round it is black, so whoever comes from
	// the side is seen, and it costs a phone no more than its own square.
	const FVector2D ScopeSize(IronveilScopeArt::Width, IronveilScopeArt::Height);
	const FVector2D ScopeCentre(0.5f, IronveilScopeArt::CentreFromTop / IronveilScopeArt::Height);
	ScopeLensBox = MakeSized(WidgetTree, MakeImage(WidgetTree, EIronveilUITexture::ScopeLens, ScopeSize), ScopeSize);
	ScopeLensBox->SetRenderTransformPivot(ScopeCentre);
	AddToCanvas(Root, ScopeLensBox, FAnchors(0.5f), ScopeCentre, FVector2D::ZeroVector);
	ScopeLensBox->SetVisibility(ESlateVisibility::Collapsed);
	// Rounded by the shader: a texture's edge would be steps at this size, and this is what the player looks at.
	ScopeDot = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass());
	ScopeDot->SetBrush(FSlateRoundedBoxBrush(FLinearColor::White, 0.5f * ScopeDotSize, FVector2f(ScopeDotSize)));
	ScopeDot->SetColorAndOpacity(CrosshairColor);
	AddToCanvas(Root, ScopeDot, FAnchors(0.5f), FVector2D(0.5f), FVector2D::ZeroVector);
	ScopeDot->SetVisibility(ESlateVisibility::Collapsed);

	// The sight stands round the dot, its rail running off the bottom edge.
	RedDotSight = MakeImage(WidgetTree, EIronveilUITexture::RedDotSight, FVector2D(IronveilSightArt::Width, IronveilSightArt::Height));
	AddToCanvas(Root, RedDotSight, FAnchors(0.5f), FVector2D(0.5f, 0.f), FVector2D(0.f, -IronveilSightArt::DotFromTop));
	RedDotSight->SetVisibility(ESlateVisibility::Collapsed);
	RedDot = MakeImage(WidgetTree, EIronveilUITexture::RedDot, FVector2D(RedDotSize));
	AddToCanvas(Root, RedDot, FAnchors(0.5f), FVector2D(0.5f), FVector2D::ZeroVector);
	RedDot->SetVisibility(ESlateVisibility::Collapsed);

	// The magnification, just below and right of the reticle's centre, clear of its lines.
	ScopeZoomText = MakeHudText(WidgetTree, FText::GetEmpty(), ETextStyle::Label);
	AddToCanvas(Root, ScopeZoomText, FAnchors(0.5f), FVector2D(0.f, 0.f), FVector2D(36.f, 28.f));
	ScopeZoomText->SetVisibility(ESlateVisibility::Collapsed);
}

void UIronveilHUDWidget::BuildDamageNumbers(UCanvasPanel* Root)
{
	using namespace IronveilUIStyle;

	const FSlateFontInfo Font = UIronveilUIResources::GetFont(EIronveilFont::FiguresBold, DamageNumberFontSize);
	for (int32 Index = 0; Index < DamageNumberPoolSize; ++Index)
	{
		UTextBlock* Number = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Number);
		Number->SetFont(Font);
		ApplyHudEdge(Number);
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
		USizeBox* Tick = MakeSized(WidgetTree, MakeOutlined(WidgetTree, CrosshairColor, Fill), FVector2D(4.f, 14.f));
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

void UIronveilHUDWidget::SetTouchLayout(bool bTouch)
{
	// The touch controls show health, ammo and the pick-up themselves, so UpdateHealth, UpdateAmmo and UpdateItems keep
	// the HUD's own hidden; everything along the top edge stands in the same place on both.
	bTouchLayout = bTouch;
}

void UIronveilHUDWidget::Refresh(const FIronveilHUDViewData& Data, float DeltaSeconds)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(IronveilHUDWidget_Refresh);
	PulseClock += DeltaSeconds;

	UpdateHealth(Data, DeltaSeconds);
	UpdateItems(Data);
	UpdateDrop(Data, DeltaSeconds);
	UpdateAmmo(Data);
	if (MatchLine)
	{
		MatchLine->SetVisibility(Data.bViewCovered ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	}
	if (AliveText)
	{
		IronveilUIStyle::SetTextIfNew(AliveText, FText::AsNumber(Data.AliveParticipants));
	}
	if (KillsText)
	{
		IronveilUIStyle::SetTextIfNew(KillsText, FText::AsNumber(Data.Kills));
		IronveilUIStyle::SetTextIfNew(KillsCaption, Data.Kills == 1 ? LOCTEXT("Kill", "kill") : LOCTEXT("Kills", "kills"));
	}
	UpdateMatchTimer(Data.MatchSecondsRemaining);
	UpdateSpectating(Data);
	UpdateSquad(Data);

	UpdateStatus(Data);
	UpdateCrosshair(Data.SpreadDegrees, Data.bAlive && Data.bHasWeapon && !Data.bScoped && !Data.bKnockedDown && !Data.bLootOpen && !Data.bViewCovered, Data.bAimOnEnemy);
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
	// The number itself stays ink: low, the screen's edges are red too, and red on red was the one number no one could read.

	// Nothing to show before the first spawn or after death.
	if (HealthCard)
	{
		HealthCard->SetVisibility(Data.bAlive && !bTouchLayout && !Data.bViewCovered ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Hidden);
	}
	if (HealthText)
	{
		SetTextIfNew(HealthText, FText::AsNumber(FMath::CeilToInt(Data.Health)));
	}
	if (HealthIcon)
	{
		SetColorIfNew(HealthIcon, HealthTint);
	}
	if (HealthBar)
	{
		HealthBar->SetPercent(Data.HealthNormalized);
		HealthBar->SetFillColorAndOpacity(HealthTint);
	}

	const float Ghost = HealthGhost.Advance(Data.HealthNormalized, DeltaSeconds);
	if (HealthGhostBar)
	{
		HealthGhostBar->SetPercent(Ghost);
	}
}

void UIronveilHUDWidget::UpdateItems(const FIronveilHUDViewData& Data)
{
	if (GearStatus)
	{
		GearStatus->SetView(Data.HelmetLevel, Data.HelmetLeft, Data.VestLevel, Data.VestLeft, Data.BagLevel);
	}

	ShowIf(HealingItemsChip, Data.bAlive && Data.HealingItems > 0);
	if (HealingItemsText)
	{
		IronveilUIStyle::SetTextIfNew(HealingItemsText, FText::AsNumber(Data.HealingItems));
	}
	if (HealIconText && Data.HealGlyph)
	{
		IronveilUIStyle::SetTextIfNew(HealIconText, UIronveilUIResources::GetIconText(Data.HealGlyph));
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
		IronveilUIStyle::SetTextIfNew(OtherWeaponText, Other);
	}

	// On touch the pick-up button names the weapon instead.
	ShowIf(PickupPromptPanel, Data.bAlive && !Data.PickupPrompt.IsEmpty() && !bTouchLayout && !Data.bViewCovered);
	if (PickupPromptText)
	{
		IronveilUIStyle::SetTextIfNew(PickupPromptText, Data.PickupPrompt);
	}
}

UTextBlock* UIronveilHUDWidget::AddDropNote(UVerticalBox* Column, UTextBlock* Icon, const FLinearColor& Color, UWidget*& OutPlate)
{
	using namespace IronveilUIStyle;
	UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	if (Icon)
	{
		UHorizontalBoxSlot* IconSlot = Row->AddChildToHorizontalBox(Icon);
		IconSlot->SetVerticalAlignment(VAlign_Center);
		IconSlot->SetPadding(FMargin(0.f, 0.f, 12.f, 0.f));
	}
	UTextBlock* Words = MakeHudText(WidgetTree, FText::GetEmpty(), ETextStyle::Label, Color);
	FSlateFontInfo Font = Words->GetFont();
	Font.Size = DropNoteFontSize;
	Words->SetFont(Font);
	ApplyHudEdge(Words);
	Row->AddChildToHorizontalBox(Words)->SetVerticalAlignment(VAlign_Center);
	UBorder* Plate = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
	Plate->SetBrush(MakeRoundedBrush(FLinearColor(0.f, 0.f, 0.f, DropNotePlate), SmallCornerRadius, DropNoteLine, 1.5f));
	Plate->SetPadding(FMargin(20.f, 9.f, 20.f, 10.f));
	Plate->SetContent(Row);
	Plate->SetVisibility(ESlateVisibility::Collapsed);
	UVerticalBoxSlot* PlateSlot = Column->AddChildToVerticalBox(Plate);
	PlateSlot->SetHorizontalAlignment(HAlign_Center);
	PlateSlot->SetPadding(FMargin(0.f, 0.f, 0.f, 8.f));
	OutPlate = Plate;
	return Words;
}

void UIronveilHUDWidget::ShowAirStreaks(const FIronveilAirStreaks& Streaks)
{
	if (AirStreaks)
	{
		AirStreaks->Show(Streaks);
	}
}

void UIronveilHUDWidget::ShowLanding(const FIronveilLandingView& View)
{
	if (LandingMark)
	{
		LandingMark->Show(View);
	}
}

void UIronveilHUDWidget::UpdateDrop(const FIronveilHUDViewData& Data, float DeltaSeconds)
{
	const bool bInTheAir = Data.bAlive && IsOverTheLand(Data.DropStage);
	auto EaseShade = [DeltaSeconds](UImage* Scrim, float Shade)
	{
		if (Scrim && Scrim->GetRenderOpacity() != Shade)
		{
			Scrim->SetRenderOpacity(FMath::FInterpConstantTo(Scrim->GetRenderOpacity(), Shade, DeltaSeconds, ShadePerSecond));
		}
	};
	EaseShade(TopScrim, bInTheAir ? TopShadeInTheAir : 1.f);
	EaseShade(BottomScrim, bInTheAir ? BottomShadeInTheAir : 1.f);
	ShowIf(DropHeight, bInTheAir && !Data.bViewCovered);
	if (bInTheAir && DropHeight)
	{
		DropHeightEase = Data.DropStage == EIronveilDropStage::Aboard ? DropHeightEases : FMath::Max(DropHeightEase - DeltaSeconds, 0.f);
		const int32 Height = FMath::RoundToInt(FMath::Lerp(static_cast<float>(Data.DropHeight), static_cast<float>(Data.DropTop), DropHeightEase / DropHeightEases));
		DropHeight->SetHeights(Height, Data.DropTop, Data.DropOpenFrom, Data.DropOpensAt, Data.DropStage == EIronveilDropStage::Canopy);
	}
	DropEdgeLeft = !bInTheAir ? 0.f : Data.bDropAtEdge ? DropEdgeStays : FMath::Max(DropEdgeLeft - DeltaSeconds, 0.f);
	const bool bEdge = DropEdgeLeft > 0.f;
	DropEdgeFor = bEdge ? DropEdgeFor + DeltaSeconds : 0.f;
	// One call at a time: turning back comes first.
	ShowIf(DropNotePanel, bInTheAir && !bEdge && !Data.DropNote.IsEmpty() && !Data.bViewCovered);
	if (DropNoteText)
	{
		IronveilUIStyle::SetTextIfNew(DropNoteText, Data.DropNote);
		IronveilUIStyle::SetColorIfNew(DropNoteText, Data.bDropNoteUrgent ? IronveilUIStyle::CriticalColor : IronveilUIStyle::TextColor);
	}
	ShowIf(DropEdgePanel, bEdge && !Data.bViewCovered);
	if (DropEdgePanel && bEdge)
	{
		DropEdgeArrow->SetRenderTransformAngle(Data.DropWayBack);
		IronveilUIStyle::SetTextIfNew(DropEdgeText, DropEdgeFor < DropEdgeWordsFor ? LOCTEXT("DropEdge", "Edge of the map: turn back") : LOCTEXT("DropEdgeShort", "Turn back"));
		DropEdgePanel->SetRenderOpacity(FMath::Min(DropEdgeLeft / DropEdgeFades, 1.f));
	}
	if (UCanvasPanelSlot* NotesSlot = bInTheAir && DropNotes ? Cast<UCanvasPanelSlot>(DropNotes->Slot) : nullptr)
	{
		NotesSlot->SetPosition(FVector2D(0.f, Data.bMapMarked ? DropNoteTopMarked : DropNoteTop));
	}
	ShowIf(AboardGroup, Data.DropAboard > 0);
	if (AboardText)
	{
		IronveilUIStyle::SetTextIfNew(AboardText, FText::AsNumber(Data.DropAboard));
	}
}

void UIronveilHUDWidget::UpdateMatchTimer(float SecondsRemaining)
{
	const int32 Seconds = FMath::CeilToInt(SecondsRemaining);
	const bool bShown = SecondsRemaining >= 0.f && Seconds <= TimerShownSeconds;
	if (MatchTimerGroup)
	{
		MatchTimerGroup->SetVisibility(bShown ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
	if (!bShown || !MatchTimerText)
	{
		return;
	}

	IronveilUIStyle::SetTextIfNew(MatchTimerText, IronveilUIStyle::FormatClock(Seconds));
	IronveilUIStyle::SetColorIfNew(MatchTimerText, Seconds <= TimerWarningSeconds ? IronveilUIStyle::DangerColor : IronveilUIStyle::CriticalColor);
}

void UIronveilHUDWidget::UpdateSpectating(const FIronveilHUDViewData& Data)
{
	using namespace IronveilUIStyle;
	if (SpectatePanel)
	{
		SpectatePanel->SetVisibility(Data.bSpectating ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
	if (InspectKilledByRow && InspectKilledByText)
	{
		// The death card says the same and more while it is up.
		SetTextIfNew(InspectKilledByText, Data.KilledByLine);
		const bool bLineShown = !Data.bAlive && !Data.KilledByLine.IsEmpty() && !(DeathCard && DeathCard->IsShowing()) && !Data.bScoreboardShown && !Data.bViewCovered;
		InspectKilledByRow->SetVisibility(bLineShown ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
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
	if (InspectTag)
	{
		SetTextIfNew(InspectTag, Data.bSpectatingTeammate ? LOCTEXT("InspectTeammate", "Teammate") : LOCTEXT("InspectEnemy", "Enemy"));
	}
	if (InspectCounter)
	{
		SetTextIfNew(InspectCounter, Data.SpectateCount > 1
			? FText::Format(LOCTEXT("InspectCounter", "{0} / {1}"), FText::AsNumber(Data.SpectateIndex), FText::AsNumber(Data.SpectateCount))
			: FText::GetEmpty());
	}
	if (SpectatedNameText)
	{
		SetTextIfNew(SpectatedNameText, Data.SpectatedName);
		SetColorIfNew(SpectatedNameText, Data.SpectatedColor);
	}
	if (InspectStatus)
	{
		SetTextIfNew(InspectStatus, Data.bSpectatedKnockedDown ? LOCTEXT("InspectKnocked", "Knocked down") : FText::GetEmpty());
	}
	// Health always shows; knocked down, the bar is the knock health bleeding away, in red.
	if (SpectatedHealthBar)
	{
		SpectatedHealthBar->SetPercent(Data.bSpectatedKnockedDown ? Data.SpectatedKnockNormalized : Data.SpectatedHealthNormalized);
		SpectatedHealthBar->SetFillColorAndOpacity(Data.bSpectatedKnockedDown || Data.SpectatedHealthNormalized < LowHealthFraction ? DangerColor : HealthColor);
	}
	if (InspectHealthText)
	{
		SetTextIfNew(InspectHealthText, FText::AsNumber(FMath::CeilToInt(Data.bSpectatedKnockedDown ? Data.SpectatedKnockHealth : Data.SpectatedHealth)));
	}
	// Armour: a teammate's exact level shows as a bar; anyone else's only as worn or not.
	if (SpectatedArmorBar)
	{
		SpectatedArmorBar->SetPercent(Data.SpectatedArmorNormalized);
		SpectatedArmorBar->SetVisibility(Data.bSpectatingTeammate && Data.SpectatedArmorNormalized > 0.f ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Hidden);
	}
	if (SpectatedDetailText)
	{
		SetTextIfNew(SpectatedDetailText, Data.SpectatedWeapon.IsEmpty() ? LOCTEXT("InspectUnarmed", "Hands free") : Data.SpectatedWeapon);
	}
	const auto ShowKit = [](UTextBlock* Amount, bool bShown, const FText& Text)
	{
		if (Amount && Amount->GetParent())
		{
			SetTextIfNew(Amount, Text);
			Amount->GetParent()->SetVisibility(bShown ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
		}
	};
	ShowKit(InspectAmmoText, Data.bSpectatedTeamDetail && !Data.SpectatedWeapon.IsEmpty(),
		FText::Format(LOCTEXT("InspectAmmo", "{0} / {1}"), FText::AsNumber(Data.SpectatedMagazineAmmo), FText::AsNumber(Data.SpectatedReserveAmmo)));
	ShowKit(InspectHealsText, Data.bSpectatedTeamDetail, FText::AsNumber(Data.SpectatedHealingItems));
	ShowKit(InspectThrowsText, Data.bSpectatedTeamDetail, FText::AsNumber(Data.SpectatedThrowables));
	ShowKit(InspectKillsText, !Data.bSpectatedTeamDetail, FText::AsNumber(Data.SpectatedEliminations));
}

bool UIronveilHUDWidget::IsCalloutShowing() const
{
	return CenterMessageTimeLeft > 0.f || (DeathCard && DeathCard->IsShowing());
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
		// Before it is drawn: what it is going to lie on steps aside in the same frame (DoesScoreboardReach).
		IronveilUIStyle::MeasureNow(*Scoreboard, *Scoreboard->GetParent());
	}
}

bool UIronveilHUDWidget::DoesScoreboardReach(float FromBottom) const
{
	const UPanelWidget* Frame = Scoreboard ? Scoreboard->GetParent() : nullptr;
	return Frame && Scoreboard->IsVisible()
		&& ScoreboardTop + Scoreboard->GetDesiredSize().Y > Frame->GetCachedGeometry().GetLocalSize().Y - FromBottom;
}

void UIronveilHUDWidget::UpdateAmmo(const FIronveilHUDViewData& Data)
{
	using namespace IronveilUIStyle;

	if (AmmoCard)
	{
		AmmoCard->SetVisibility(Data.bHasWeapon && Data.bAlive && !bTouchLayout && !Data.bViewCovered ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Hidden);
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
		SetTextIfNew(ThrowCountText, FText::AsNumber(Data.Throwables));
		if (Data.ThrowGlyph)
		{
			SetTextIfNew(ThrowIconText, UIronveilUIResources::GetIconText(Data.ThrowGlyph));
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
	// Bleeding, the number is the knock health, behind the heart that marks health everywhere; under a revive it is the
	// seconds left of it, beside its bar.
	const bool bBleeding = Data.bKnockedDown && !Data.bBeingRevived;
	StatusHeart->SetVisibility(bBleeding ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	SetTextIfNew(StatusNumber, bBleeding ? FText::AsNumber(FMath::CeilToInt(Data.KnockHealth))
		: FText::Format(LOCTEXT("ReviveSeconds", "{0} s"), FText::AsNumber(FMath::Max(FMath::CeilToInt(Data.ReviveSecondsLeft), 1))));
	// Reviving, the button beside the panel says how to stop; the panel needs no second line.
	StatusCaption->SetVisibility(Data.bKnockedDown ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	if (Data.bKnockedDown)
	{
		// The red bar is the knock health bleeding away; a teammate's revive fills one in the accent instead.
		SetTextIfNew(StatusTitle, Data.bBeingRevived ? LOCTEXT("BeingRevived", "Being Revived") : LOCTEXT("KnockedDown", "Knocked Down"));
		SetColorIfNew(StatusTitle, Data.bBeingRevived ? AccentColor : TextColor);
		StatusBar->SetPercent(Data.bBeingRevived ? Data.ReviveProgress : Data.KnockHealthNormalized);
		StatusBar->SetFillColorAndOpacity(Data.bBeingRevived ? AccentColor : DangerColor);
		SetTextIfNew(StatusCaption, Data.bBeingRevived ? LOCTEXT("StayStill", "Stay still, a teammate is on it")
			: LOCTEXT("Bleeding", "Crawl to cover and wait for a teammate"));
	}
	else
	{
		SetTextIfNew(StatusTitle, FText::Format(LOCTEXT("Reviving", "Reviving {0}"), Data.ReviveName));
		SetColorIfNew(StatusTitle, TextColor);
		StatusBar->SetPercent(Data.ReviveProgress);
		StatusBar->SetFillColorAndOpacity(AccentColor);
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
				Fill->SetBrushColor(bOnEnemy ? IronveilUIStyle::DangerColor : CrosshairColor);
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
	const bool bLens = Data.bAlive && Data.bThroughLens;
	const auto Show = [](UWidget* Widget, bool bVisible)
	{
		if (Widget)
		{
			Widget->SetVisibility(bVisible ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
		}
	};
	Show(ScopeLensBox, bLens);
	// Over a sight mounted on the weapon only its dot is drawn. Bare iron sights have none while they look for somebody: the
	// front post is the aim, and a dot would stand in front of its bead. Once the post is on an enemy its tip lights up red.
	const bool bPostOnEnemy = bScoped && !bLens && Data.bOverSight && !Data.bSightMounted && Data.bAimOnEnemy;
	Show(ScopeDot, bLens || bPostOnEnemy);
	Show(RedDotSight, bScoped && !bLens && !Data.bOverSight);
	Show(RedDot, bScoped && !bLens && (!Data.bOverSight || Data.bSightMounted));
	// Through a lens only: over a sight there is nothing to read off.
	Show(ScopeZoomText, bLens);

	if (bLens && ScopeLensBox)
	{
		const float ScreenHeight = GetCachedGeometry().GetLocalSize().Y;
		if (ScreenHeight > 0.f && !FMath::IsNearlyEqual(ScreenHeight, AppliedScopeLensSize, 1.f))
		{
			AppliedScopeLensSize = ScreenHeight;
			ScopeLensBox->SetWidthOverride(IronveilScopeArt::Width * ScreenHeight / IronveilScopeArt::ScreenHeight);
			ScopeLensBox->SetHeightOverride(IronveilScopeArt::Height * ScreenHeight / IronveilScopeArt::ScreenHeight);
		}
		// The shot is seen at the scope: it jumps toward the eye and settles, and the target stays where it is.
		if (!FMath::IsNearlyEqual(Data.SightKick, AppliedSightKick, 0.001f))
		{
			AppliedSightKick = Data.SightKick;
			ScopeLensBox->SetRenderScale(FVector2D(1.f / (1.f - AppliedSightKick)));
		}
	}
	if (ScopeDot && Data.bAimOnEnemy != bScopeDotOnEnemy)
	{
		bScopeDotOnEnemy = Data.bAimOnEnemy;
		ScopeDot->SetColorAndOpacity(bScopeDotOnEnemy ? IronveilUIStyle::DangerColor : CrosshairColor);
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

	// Ink for the body, warmer for the head; a kill is red and pops larger.
	const FLinearColor Color = GetDamageNumberColor(bHeadshot, bKilled);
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

	// A shotgun's eight pellets make one number.
	for (int32 Index = 0; Index < DamageNumbers.Num(); ++Index)
	{
		FDamageNumberState& Existing = DamageNumbers[Index];
		if (Existing.bActive && Existing.PunchAge < DamageNumberMergeWindow
			&& FVector::DistSquared(Existing.WorldLocation, WorldLocation) < FMath::Square(DamageNumberMergeDistance))
		{
			Existing.Total += Amount;
			Existing.PunchAge = 0.f;
			Existing.bHeadshot |= bHeadshot;
			Existing.PeakScale = bKilled ? 1.7f : (Existing.bHeadshot ? 1.35f : 1.25f);
			UTextBlock* Merged = DamageNumberTexts[Index];
			Merged->SetText(FText::AsNumber(FMath::Max(1, FMath::RoundToInt(Existing.Total))));
			Merged->SetColorAndOpacity(FSlateColor(GetDamageNumberColor(Existing.bHeadshot, bKilled)));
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

	const int32 Row = DamageNumbersShown++ % DamageNumberRows;
	const FVector2D Offset(DamageNumberAside.X + (Row % 2) * DamageNumberAside.Y, (Row - DamageNumberRows / 2) * DamageNumberRowHeight);
	for (int32 Index = 0; Index < DamageNumbers.Num(); ++Index)
	{
		// The SMG comes round to a row before its last number is gone.
		FDamageNumberState& Before = DamageNumbers[Index];
		if (Before.bActive && Before.Offset.Equals(Offset) && FVector::DistSquared(Before.WorldLocation, WorldLocation) < FMath::Square(DamageNumberMergeDistance))
		{
			Before.bActive = false;
			DamageNumberTexts[Index]->SetVisibility(ESlateVisibility::Collapsed);
		}
	}
	FDamageNumberState& State = DamageNumbers[Chosen];
	State.WorldLocation = WorldLocation;
	State.Offset = Offset;
	State.Age = 0.f;
	State.PunchAge = 0.f;
	State.Total = Amount;
	State.PeakScale = bKilled ? 1.7f : (bHeadshot ? 1.35f : 1.25f);
	State.bHeadshot = bHeadshot;
	State.bActive = true;

	UTextBlock* Number = DamageNumberTexts[Chosen];
	Number->SetText(FText::AsNumber(FMath::Max(1, FMath::RoundToInt(Amount))));
	Number->SetColorAndOpacity(FSlateColor(GetDamageNumberColor(bHeadshot, bKilled)));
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

		// Pops in larger, settles, rises a little and fades at the end.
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
}

void UIronveilHUDWidget::ShowCenterMessage(TCHAR Icon, const FText& Eyebrow, const FText& Headline, const FLinearColor& Color, const FText& Reward)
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
		CenterIcon->SetColorAndOpacity(FSlateColor(Color));
	}
	if (CenterStripe)
	{
		CenterStripe->SetBrushColor(Color);
	}
	if (CenterReward && CenterRewardRow)
	{
		CenterReward->SetText(Reward);
		CenterRewardRow->SetVisibility(Reward.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	}
	CenterMessageTimeLeft = CenterMessageDuration;
	if (const UPanelWidget* Frame = CenterBanner ? CenterBanner->GetParent() : nullptr)
	{
		// Measured with the new name now, so a callout that lands beside the Nearby list starts clear of it.
		IronveilUIStyle::MeasureNow(*CenterBanner, *Frame);
		CalloutShift = GetCalloutTargetShift();
	}
}

void UIronveilHUDWidget::ShowDeathCard(const FIronveilDeathCardView& View)
{
	// A callout still on screen gives way: the card sits just under where the callout would be.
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

	const bool bUnderSquad = SquadPanel && SquadPanel->GetVisibility() != ESlateVisibility::Collapsed;
	if (FeedLines.Num() >= (bUnderSquad ? MaxFeedLinesWithSquad : MaxFeedLines))
	{
		if (UWidget* Oldest = FeedLines[0].Widget.Get())
		{
			Oldest->RemoveFromParent();
		}
		FeedLines.RemoveAt(0);
	}

	UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	auto AddToRow = [Row](UWidget* Child, const FMargin& ChildPadding)
	{
		UHorizontalBoxSlot* ChildSlot = Row->AddChildToHorizontalBox(Child);
		ChildSlot->SetVerticalAlignment(VAlign_Center);
		ChildSlot->SetPadding(ChildPadding);
	};
	auto MakeName = [this](const FText& Name, bool bYou)
	{
		return MakeHudText(WidgetTree, Name, ETextStyle::Label, bYou ? AccentColor : TextColor);
	};

	// What did it, between the names: the weapon's silhouette, then a target for a headshot.
	TCHAR CauseGlyph = Entry.CauseGlyph ? Entry.CauseGlyph : IronveilIcons::Kill;
	FLinearColor CauseColor = CauseGlyph == IronveilIcons::Kill ? DangerColor : TextColor;
	if (Entry.bKnockdown && CauseGlyph == IronveilIcons::Kill)
	{
		// Down is not out: the squad list's own mark and colour for it, never the skull.
		CauseGlyph = IronveilIcons::Revive;
		CauseColor = CriticalColor;
	}
	const bool bWeapon = IronveilIcons::IsWeapon(CauseGlyph);
	const float GlyphSize = bWeapon ? FeedCauseGlyphSize : FeedMarkGlyphSize;
	const float Overhang = bWeapon ? FeedGlyphOverhang : 0.f;
	if (!Entry.Eliminator.IsEmpty())
	{
		AddToRow(MakeName(Entry.Eliminator, Entry.bEliminatorIsYou), FMargin(0.f));
		AddToRow(MakeHudIcon(WidgetTree, CauseGlyph, GlyphSize, CauseColor), FMargin(10.f, Overhang, Entry.bHeadshot ? 4.f : 10.f, Overhang));
		if (Entry.bHeadshot)
		{
			AddToRow(MakeHudIcon(WidgetTree, IronveilIcons::Headshot, 17.f, CriticalColor), FMargin(0.f, 0.f, 10.f, 0.f));
		}
		AddToRow(MakeName(Entry.Victim, Entry.bVictimIsYou), FMargin(0.f));
		if (Entry.bKnockdown && CauseGlyph != IronveilIcons::Revive)
		{
			// With a weapon between the names, the mark after them says that this one is only down.
			AddToRow(MakeHudIcon(WidgetTree, IronveilIcons::Revive, FeedMarkGlyphSize, CriticalColor), FMargin(8.f, 0.f, 0.f, 0.f));
		}
	}
	else
	{
		AddToRow(MakeHudIcon(WidgetTree, CauseGlyph, GlyphSize, CauseColor), FMargin(0.f, Overhang, 10.f, Overhang));
		// A sentence stays in ink, about the player too: the accent on all of it read as good news.
		AddToRow(MakeName(FText::Format(Entry.bKnockdown ? LOCTEXT("FeedKnockedDown", "{0} was knocked down") : LOCTEXT("FeedNoEliminator", "{0} was eliminated"),
			Entry.Victim), /*bYou*/ false), FMargin(0.f));
	}

	UOverlay* ShadedRow = MakeShaded(WidgetTree, Row, LineShadeReach, LineShadeOpacity);
	UVerticalBoxSlot* LineSlot = EliminationFeed->AddChildToVerticalBox(ShadedRow);
	LineSlot->SetHorizontalAlignment(HAlign_Left);
	LineSlot->SetPadding(FMargin(0.f, 0.f, 0.f, 4.f));
	ShadedRow->SetRenderOpacity(0.f);

	FFeedLine& Line = FeedLines.AddDefaulted_GetRef();
	Line.Widget = ShadedRow;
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

		// Slides in from the edge, fades out at the end of its life.
		Line.Intro.Advance(DeltaSeconds);
		const float Intro = IronveilUIMotion::EaseOutCubic(Line.Intro.Alpha());
		Widget->SetRenderTranslation(FVector2D(-24.f * (1.f - Intro), 0.f));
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
		const float LowHealthPulse = bLowHealth ? 0.35f + 0.3f * IronveilUIMotion::Pulse(PulseClock, 1.1f) : 0.f;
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
		if (CenterStripe)
		{
			const float SweepAlpha = IronveilUIMotion::EaseOutCubic((Elapsed - CallOutSweepDelay) / CallOutSweepTime);
			CenterStripe->SetRenderScale(FVector2D(FMath::Max(SweepAlpha, 0.001f), 1.f));
		}
	}
}

#undef LOCTEXT_NAMESPACE

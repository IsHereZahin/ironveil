#include "UI/MainMenuWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Characters/LobbyHero.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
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
#include "GameFramework/PlayerController.h"
#include "InputCoreTypes.h"
#include "Player/IronveilProfile.h"
#include "Player/IronveilRewards.h"
#include "Player/IronveilUserSettings.h"
#include "UI/IronveilUIResources.h"
#include "UI/IronveilUIStyle.h"
#include "UI/LobbyWidgets.h"
#include "UI/SettingsPanelWidget.h"
#include "UI/TouchHUDWidget.h"

#define LOCTEXT_NAMESPACE "IronveilMainMenu"

namespace
{
	// Layout, in the screen's units (1080 tall).
	constexpr float LobbyMargin = 40.f;
	constexpr float LobbyTop = 26.f;
	constexpr float LobbyColumnTop = 140.f;
	constexpr float LobbyLeftWidth = 404.f;
	constexpr float LobbyRightWidth = 470.f;
	constexpr float LobbyGap = 14.f;
	constexpr float LobbyStartHeight = 118.f;
	constexpr float LobbyMapStripHeight = 164.f;
	constexpr float LobbyEventHeight = 196.f;
	constexpr float LobbySquadSlotSize = 72.f;

	// Motion.
	constexpr float LobbyIntroSeconds = 0.55f;
	constexpr float LobbyToastSeconds = 2.8f;
	constexpr float LobbyCarouselSeconds = 6.f;
	/** Degrees the hero turns per unit of horizontal drag: a drag across half a phone screen is half a turn. */
	constexpr float LobbyDegreesPerUnit = 0.32f;

	constexpr int32 LobbySquadSize = 4;
	/** The pass strip shows the tier within its block of ten. */
	constexpr int32 LobbyPassTicks = 10;

	/** The event carousel's slides. */
	enum class ELobbyEventClock : uint8 { Week, OutNow, Season };
	struct FLobbyEventSlide
	{
		FText Tag;
		FText Title;
		FText Line;
		/** Part of the map picture shown behind it (none: the emblem instead). */
		TOptional<FBox2f> PictureRegion;
		TCHAR Emblem = 0;
		ELobbyEventClock Clock = ELobbyEventClock::Week;
	};

	const TArray<FLobbyEventSlide>& LobbyEvents()
	{
		static const TArray<FLobbyEventSlide> Slides = {
			{ LOCTEXT("EventVeilbreakTag", "Limited event"), LOCTEXT("EventVeilbreakTitle", "Operation Veilbreak"),
				LOCTEXT("EventVeilbreakLine", "Finish the daily operations for extra experience."), FBox2f(FVector2f(0.f, 0.08f), FVector2f(1.f, 0.55f)), 0, ELobbyEventClock::Week },
			{ LOCTEXT("EventMapTag", "New map"), LOCTEXT("EventMapTitle", "Bengal Delta"),
				LOCTEXT("EventMapLine", "Rivers, old town alleys, a busy port and a mangrove forest."), FBox2f(FVector2f(0.f, 0.46f), FVector2f(1.f, 0.93f)), 0, ELobbyEventClock::OutNow },
			{ LOCTEXT("EventSeasonTag", "Season 01"), LOCTEXT("EventSeasonTitle", "First Deployment"),
				LOCTEXT("EventSeasonLine", "Every match earns experience and Iron toward your next level."), TOptional<FBox2f>(), IronveilIcons::Rank, ELobbyEventClock::Season },
		};
		return Slides;
	}

	FText LobbyModeName(EIronveilTeamMode Mode)
	{
		switch (Mode)
		{
		case EIronveilTeamMode::Teams: return LOCTEXT("ModeTeams", "Teams");
		case EIronveilTeamMode::Coop: return LOCTEXT("ModeCoop", "Co-op");
		default: return LOCTEXT("ModeSolo", "Solo");
		}
	}

	FText LobbyModeDescription(EIronveilTeamMode Mode)
	{
		switch (Mode)
		{
		case EIronveilTeamMode::Teams: return LOCTEXT("ModeTeamsLine", "Two teams drop in. The last team standing wins.");
		case EIronveilTeamMode::Coop: return LOCTEXT("ModeCoopLine", "You and your friends together against a squad of bots.");
		default: return LOCTEXT("ModeSoloLine", "Every operator for themselves. The last one standing wins.");
		}
	}

	constexpr EIronveilTeamMode LobbyModes[] = { EIronveilTeamMode::FreeForAll, EIronveilTeamMode::Teams, EIronveilTeamMode::Coop };

	/** "3d 06h" for days away, "5h 12m" for hours, "12m 40s" under an hour. */
	FText LobbyTimeLeft(const FTimespan& Left)
	{
		if (Left.GetDays() > 0)
		{
			return FText::FromString(FString::Printf(TEXT("%dd %02dh"), Left.GetDays(), Left.GetHours()));
		}
		if (Left.GetHours() > 0)
		{
			return FText::FromString(FString::Printf(TEXT("%dh %02dm"), Left.GetHours(), Left.GetMinutes()));
		}
		return FText::FromString(FString::Printf(TEXT("%dm %02ds"), Left.GetMinutes(), Left.GetSeconds()));
	}

	/** A text block in Style, at a different size. */
	UTextBlock* LobbyText(UWidgetTree* Tree, const FText& Text, IronveilUIStyle::ETextStyle Style, float Size, const FLinearColor& Color)
	{
		UTextBlock* Block = IronveilUIStyle::MakeText(Tree, Text, Style, Color);
		FSlateFontInfo Font = IronveilUIStyle::GetFont(Style);
		Font.Size = Size;
		Block->SetFont(Font);
		return Block;
	}

	/** Decoration: never takes a touch from what is under it. */
	template <typename WidgetType>
	WidgetType* LobbyPassive(WidgetType* Widget)
	{
		Widget->SetVisibility(ESlateVisibility::HitTestInvisible);
		return Widget;
	}

	/** A layout box that lets touches through to its children and past its empty space. */
	template <typename WidgetType>
	WidgetType* LobbyLayout(UWidgetTree* Tree)
	{
		WidgetType* Widget = Tree->ConstructWidget<WidgetType>(WidgetType::StaticClass());
		Widget->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
		return Widget;
	}

	UHorizontalBoxSlot* LobbyAddRow(UHorizontalBox* Row, UWidget* Child, const FMargin& Padding = FMargin(0.f), bool bFill = false)
	{
		UHorizontalBoxSlot* RowSlot = Row->AddChildToHorizontalBox(Child);
		RowSlot->SetVerticalAlignment(VAlign_Center);
		RowSlot->SetPadding(Padding);
		if (bFill)
		{
			RowSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		}
		return RowSlot;
	}

	UVerticalBoxSlot* LobbyAddColumn(UVerticalBox* Column, UWidget* Child, const FMargin& Padding = FMargin(0.f))
	{
		UVerticalBoxSlot* ColumnSlot = Column->AddChildToVerticalBox(Child);
		ColumnSlot->SetPadding(Padding);
		return ColumnSlot;
	}

	/** A thin progress bar: a dim track and a fill Fraction of Width long. */
	UWidget* LobbyBar(UWidgetTree* Tree, float Width, float Height, float Fraction, const FLinearColor& FillColor)
	{
		UOverlay* Bar = LobbyPassive(Tree->ConstructWidget<UOverlay>(UOverlay::StaticClass()));
		Bar->AddChildToOverlay(IronveilLobbyStyle::MakeRule(Tree, FVector2D(Width, Height), FLinearColor(1.f, 1.f, 1.f, 0.12f)));
		if (Fraction > 0.f)
		{
			UOverlaySlot* FillSlot = Bar->AddChildToOverlay(IronveilLobbyStyle::MakeRule(Tree, FVector2D(FMath::Max(Width * Fraction, Height * 2.f), Height), FillColor));
			FillSlot->SetHorizontalAlignment(HAlign_Left);
		}
		return Bar;
	}

	/** A box Width wide (0: free) and at least MinHeight tall, growing for longer text. */
	UWidget* LobbyAtLeast(UWidgetTree* Tree, UWidget* Child, float Width, float MinHeight)
	{
		USizeBox* Box = Tree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
		if (Width > 0.f)
		{
			Box->SetWidthOverride(Width);
		}
		Box->SetMinDesiredHeight(MinHeight);
		Box->SetContent(Child);
		return Box;
	}

	/** An image brush showing Region of Texture, drawn at Size. */
	FSlateBrush LobbyPictureBrush(UTexture2D* Texture, const FVector2D& Size, const FBox2f& Region)
	{
		FSlateBrush Brush;
		Brush.SetResourceObject(Texture);
		Brush.ImageSize = Size;
		Brush.SetUVRegion(Region);
		return Brush;
	}

	struct FLobbyFeatureNote
	{
		FText Title;
		FText Line;
	};

	FLobbyFeatureNote LobbyFeatureNote(ELobbyFeature Feature)
	{
		switch (Feature)
		{
		case ELobbyFeature::Profile: return { LOCTEXT("SoonProfile", "Profile and Career"), LOCTEXT("SoonProfileLine", "Career stats, badges and match history will be available soon.") };
		case ELobbyFeature::Armory: return { LOCTEXT("SoonArmory", "Armory"), LOCTEXT("SoonArmoryLine", "Loadouts, attachments and weapon skins will be available soon.") };
		case ELobbyFeature::Operators: return { LOCTEXT("SoonOperators", "Operators"), LOCTEXT("SoonOperatorsLine", "New operators and outfits will be available soon.") };
		case ELobbyFeature::Store: return { LOCTEXT("SoonStore", "Store"), LOCTEXT("SoonStoreLine", "Bundles, outfits and weapon skins will be available soon.") };
		case ELobbyFeature::Currency: return { LOCTEXT("SoonCurrency", "Iron and Veil"), LOCTEXT("SoonCurrencyLine", "Topping up your Iron and Veil will be available soon.") };
		case ELobbyFeature::VeilPass: return { LOCTEXT("SoonPass", "Veil Pass"), LOCTEXT("SoonPassLine", "Season rewards and the premium track will be available soon.") };
		case ELobbyFeature::Events: return { LOCTEXT("SoonEvents", "Events"), LOCTEXT("SoonEventsLine", "Event challenges and rewards will be available soon.") };
		case ELobbyFeature::Missions: return { LOCTEXT("SoonMissions", "Daily Operations"), LOCTEXT("SoonMissionsLine", "Progress counts across today's matches and pays out at the end of each.") };
		case ELobbyFeature::Inbox: return { LOCTEXT("SoonInbox", "Inbox"), LOCTEXT("SoonInboxLine", "Messages and gifts will be available soon.") };
		case ELobbyFeature::Friends: return { LOCTEXT("SoonFriends", "Friends and Clans"), LOCTEXT("SoonFriendsLine", "Friends, clans and invites will be available soon.") };
		case ELobbyFeature::Squad: return { LOCTEXT("SoonSquad", "Squad Invites"), LOCTEXT("SoonSquadLine", "Dropping in with a squad of friends will be available soon.") };
		case ELobbyFeature::Ranked: return { LOCTEXT("SoonRanked", "Ranked"), LOCTEXT("SoonRankedLine", "This mode will be available soon.") };
		case ELobbyFeature::IronRounds: return { LOCTEXT("SoonRounds", "Iron Rounds"), LOCTEXT("SoonRoundsLine", "This mode will be available soon.") };
		case ELobbyFeature::Training: return { LOCTEXT("SoonTraining", "Training Ground"), LOCTEXT("SoonTrainingLine", "This mode will be available soon.") };
		case ELobbyFeature::SearchLocked: return { LOCTEXT("SearchLocked", "Matchmaking"), LOCTEXT("SearchLockedLine", "Cancel the search to change the map or the mode.") };
		default: return { LOCTEXT("SoonGeneric", "Coming Soon"), LOCTEXT("SoonGenericLine", "This feature will be available soon.") };
		}
	}
}

// ---------------------------------------------------------------------------------------------------------------------
// Building.

void UMainMenuWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();

	// AFrontendHUD focuses this widget in UI-only input mode; focusability is read when the Slate widget is built.
	SetIsFocusable(true);
	const UIronveilSettings* Settings = GetDefault<UIronveilSettings>();
	SelectedMap = Settings->PlayableMaps.Num() > 0 ? 0 : INDEX_NONE;
	Profile = UIronveilProfile::Load();

	if (!WidgetTree->RootWidget)
	{
		BuildLayout();
	}
	ShowSelection();
	ShowEvent(0);
	UpdateClocks();
	UpdateStart(0.f);
}

void UMainMenuWidget::OnClick(UButton* Button, TFunction<void()> Action)
{
	// Any button closes the emote fan first, as a tap anywhere else on the screen does.
	ClickRelays.Add(ULobbyClickRelay::Bind(this, Button, [this, Action = MoveTemp(Action)]
	{
		EmoteWheel->Close();
		Action();
	}));
	AllButtons.Add(Button);
}

void UMainMenuWidget::BuildLayout()
{
	using namespace IronveilUIStyle;

	UCanvasPanel* Root = LobbyLayout<UCanvasPanel>(WidgetTree);
	WidgetTree->RootWidget = Root;

	// The open floor first, under everything: drags turn the hero, taps on them open the emotes.
	Stage = CreateWidget<ULobbyStageInput>(this, ULobbyStageInput::StaticClass());
	AddFullScreen(Root, Stage);
	Stage->OnDrag.AddUObject(this, &ThisClass::HandleStageDrag);
	Stage->OnRelease.AddUObject(this, &ThisClass::HandleStageRelease);
	Stage->OnTap.AddUObject(this, &ThisClass::HandleStageTap);

	// Darken the edges a little, where the cards sit, so text stays readable over the bright beach.
	const FLinearColor Shade = BackdropColor.CopyWithNewOpacity(0.62f);
	AddFullScreen(Root, LobbyPassive(MakeImage(WidgetTree, EIronveilUITexture::HorizontalFade, FVector2D(256.f, 4.f), Shade)));
	UImage* RightShade = LobbyPassive(MakeImage(WidgetTree, EIronveilUITexture::HorizontalFade, FVector2D(256.f, 4.f), Shade));
	RightShade->SetRenderScale(FVector2D(-1.f, 1.f));
	AddFullScreen(Root, RightShade);
	AddFullScreen(Root, LobbyPassive(MakeImage(WidgetTree, EIronveilUITexture::VerticalFade, FVector2D(4.f, 256.f), BackdropColor.CopyWithNewOpacity(0.5f))));

	UCanvasPanel* Content = AddSafeCanvas(WidgetTree, Root);
	Content->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	if (UWidget* SafeZone = Content->GetParent())
	{
		SafeZone->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	}

	// Top: who you are, where to go, what you have.
	UWidget* Identity = BuildIdentity();
	AddToCanvas(Content, Identity, FAnchors(0.f, 0.f), FVector2D(0.f, 0.f), FVector2D(LobbyMargin, LobbyTop));
	AddIntro(Identity, 0.05f, FVector2D(0.f, -28.f));
	UWidget* Sections = BuildSections();
	AddToCanvas(Content, Sections, FAnchors(0.5f, 0.f), FVector2D(0.5f, 0.f), FVector2D(0.f, LobbyTop + 8.f));
	AddIntro(Sections, 0.1f, FVector2D(0.f, -28.f));
	UWidget* Wallet = BuildWallet();
	AddToCanvas(Content, Wallet, FAnchors(1.f, 0.f), FVector2D(1.f, 0.f), FVector2D(-LobbyMargin, LobbyTop + 6.f));
	AddIntro(Wallet, 0.12f, FVector2D(0.f, -28.f));

	// Left: what's on.
	UVerticalBox* Left = LobbyLayout<UVerticalBox>(WidgetTree);
	LobbyAddColumn(Left, BuildEventCarousel());
	LobbyAddColumn(Left, BuildDailyOperations(), FMargin(0.f, LobbyGap, 0.f, 0.f));
	LobbyAddColumn(Left, BuildSeasonPass(), FMargin(0.f, LobbyGap, 0.f, 0.f));
	LobbyAddColumn(Left, BuildManualLink(), FMargin(0.f, LobbyGap, 0.f, 0.f));
	UWidget* LeftColumn = IronveilLobbyStyle::Sized(WidgetTree, Left, FVector2D(LobbyLeftWidth, 0.f));
	LeftColumn->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	AddToCanvas(Content, LeftColumn, FAnchors(0.f, 0.f), FVector2D(0.f, 0.f), FVector2D(LobbyMargin, LobbyColumnTop));
	AddIntro(LeftColumn, 0.18f, FVector2D(-56.f, 0.f));

	UWidget* Squad = BuildSquad();
	AddToCanvas(Content, Squad, FAnchors(0.f, 1.f), FVector2D(0.f, 1.f), FVector2D(LobbyMargin, -LobbyMargin));
	AddIntro(Squad, 0.3f, FVector2D(-40.f, 0.f));

	// Right: the match, and Start.
	UWidget* MatchCard = BuildMatchCard();
	AddToCanvas(Content, MatchCard, FAnchors(1.f, 0.f), FVector2D(1.f, 0.f), FVector2D(-LobbyMargin, LobbyColumnTop));
	AddIntro(MatchCard, 0.22f, FVector2D(56.f, 0.f));
	UWidget* Start = BuildStart();
	AddToCanvas(Content, Start, FAnchors(1.f, 1.f), FVector2D(1.f, 1.f), FVector2D(-LobbyMargin, -LobbyMargin));
	AddIntro(Start, 0.3f, FVector2D(56.f, 0.f));

	// Under the hero's feet: how to handle them.
	Hint = BuildHint();
	AddToCanvas(Content, Hint, FAnchors(0.5f, 1.f), FVector2D(0.5f, 1.f), FVector2D(0.f, -LobbyMargin - 8.f));
	AddIntro(Hint, 0.6f, FVector2D(0.f, 20.f));

	// Over the scene: the emote fan (full screen, in the stage's units) and the notes.
	EmoteWheel = CreateWidget<ULobbyEmoteWheel>(this, ULobbyEmoteWheel::StaticClass());
	AddFullScreen(Root, EmoteWheel);
	EmoteWheel->OnEmotePicked.AddUObject(this, &ThisClass::HandleEmotePicked);

	// Panels over everything, hidden until asked for.
	UBorder* ShadeFill = MakeFill(WidgetTree, BackdropColor.CopyWithNewOpacity(0.8f));
	AddFullScreen(Root, ShadeFill);
	ShadeFill->SetVisibility(ESlateVisibility::Collapsed);
	PanelShade = ShadeFill;
	UCanvasPanel* Panels = AddSafeCanvas(WidgetTree, Root);
	Panels->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	if (UWidget* PanelsZone = Panels->GetParent())
	{
		PanelsZone->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	}
	ModeSelectPanel = BuildModeSelect();
	ManualPanel = BuildManual();
	QuitPanel = BuildQuitConfirm();
	SettingsPanel = WidgetTree->ConstructWidget<USettingsPanelWidget>(USettingsPanelWidget::StaticClass(), TEXT("SettingsPanel"));
	SettingsPanel->OnChanged.AddUObject(this, &ThisClass::HandleSettingsChanged);
	SettingsPanel->OnDone.AddUObject(this, &ThisClass::HandleSettingsDone);
	SettingsFrame = IronveilLobbyStyle::MakeBrackets(WidgetTree, SettingsPanel, AccentColor, 22.f, 3.f, 8.f);
	for (UWidget* Panel : { ModeSelectPanel.Get(), ManualPanel.Get(), QuitPanel.Get(), SettingsFrame.Get() })
	{
		AddToCanvas(Panels, Panel, FAnchors(0.5f), FVector2D(0.5f), FVector2D::ZeroVector);
		Panel->SetVisibility(ESlateVisibility::Collapsed);
	}
	// The "Coming Soon" note on top of everything, so it shows over an open panel too.
	Toast = BuildToast();
	AddToCanvas(Panels, Toast, FAnchors(0.5f, 0.f), FVector2D(0.5f, 0.f), FVector2D(0.f, LobbyColumnTop - 18.f));
	Toast->SetVisibility(ESlateVisibility::Collapsed);
}

UWidget* UMainMenuWidget::BuildIdentity()
{
	using namespace IronveilUIStyle;

	// The avatar: the operator's emblem in a bracketed frame, the level in its corner.
	UOverlay* Avatar = LobbyPassive(WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass()));
	Avatar->AddChildToOverlay(IronveilLobbyStyle::Sized(WidgetTree, IronveilLobbyStyle::MakePanel(WidgetTree, PanelRaisedColor, 0.18f), FVector2D(74.f)));
	UOverlaySlot* EmblemSlot = Avatar->AddChildToOverlay(MakeIcon(WidgetTree, IronveilIcons::Operator, 50.f, TextColor));
	EmblemSlot->SetHorizontalAlignment(HAlign_Center);
	EmblemSlot->SetVerticalAlignment(VAlign_Center);
	UBorder* LevelBadge = IronveilLobbyStyle::MakePanel(WidgetTree, AccentColor, 0.f);
	LevelBadge->SetPadding(FMargin(7.f, 1.f, 7.f, 0.f));
	const FIronveilLevel Level = IronveilRewards::GetLevel(Profile->TotalXP);
	LevelBadge->SetContent(LobbyText(WidgetTree, FText::AsNumber(Level.Level), ETextStyle::NumberSmall, 17.f, OnAccentColor));
	UOverlaySlot* BadgeSlot = Avatar->AddChildToOverlay(LevelBadge);
	BadgeSlot->SetHorizontalAlignment(HAlign_Right);
	BadgeSlot->SetVerticalAlignment(VAlign_Bottom);

	UHorizontalBox* Row = LobbyPassive(WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass()));
	LobbyAddRow(Row, IronveilLobbyStyle::MakeBrackets(WidgetTree, Avatar, FLinearColor(1.f, 1.f, 1.f, 0.45f), 10.f, 2.f, 4.f));
	UVerticalBox* Words = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	PlayerNameText = MakeText(WidgetTree, LOCTEXT("DefaultName", "Operator"), ETextStyle::Heading);
	LobbyAddColumn(Words, PlayerNameText);
	UHorizontalBox* RankRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	LobbyAddRow(RankRow, MakeIcon(WidgetTree, IronveilIcons::Rank, 16.f, AccentColor));
	LobbyAddRow(RankRow, MakeText(WidgetTree, FText::Format(LOCTEXT("RankLine", "Recruit  ·  Level {0}"), Level.Level), ETextStyle::Caption, MutedTextColor), FMargin(8.f, 0.f, 0.f, 0.f));
	LobbyAddColumn(Words, RankRow, FMargin(0.f, 2.f, 0.f, 0.f));
	UHorizontalBox* ExperienceRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	LobbyAddRow(ExperienceRow, LobbyBar(WidgetTree, 190.f, 4.f, static_cast<float>(Level.XPInto) / Level.XPToNext, AccentColor));
	LobbyAddRow(ExperienceRow, MakeText(WidgetTree, FText::Format(LOCTEXT("Experience", "{0} / {1} XP"), FText::AsNumber(Level.XPInto), FText::AsNumber(Level.XPToNext)),
		ETextStyle::Caption, MutedTextColor), FMargin(10.f, 0.f, 0.f, 0.f));
	LobbyAddColumn(Words, ExperienceRow, FMargin(0.f, 8.f, 0.f, 0.f));
	LobbyAddRow(Row, Words, FMargin(16.f, 0.f, 0.f, 0.f));

	UButton* Card = IronveilLobbyStyle::MakeFlatButton(WidgetTree, Row, FLinearColor::Transparent, 0.f, FMargin(4.f));
	OnClick(Card, [this] { ShowComingSoon(ELobbyFeature::Profile); });
	return Card;
}

UWidget* UMainMenuWidget::BuildSections()
{
	using namespace IronveilUIStyle;

	struct FSection
	{
		FText Name;
		TOptional<ELobbyFeature> Feature;
	};
	const FSection Sections[] = {
		{ LOCTEXT("SectionPlay", "Play"), TOptional<ELobbyFeature>() },
		{ LOCTEXT("SectionArmory", "Armory"), ELobbyFeature::Armory },
		{ LOCTEXT("SectionOperators", "Operators"), ELobbyFeature::Operators },
		{ LOCTEXT("SectionStore", "Store"), ELobbyFeature::Store },
		{ LOCTEXT("SectionPass", "Veil Pass"), ELobbyFeature::VeilPass },
	};
	UHorizontalBox* Row = LobbyLayout<UHorizontalBox>(WidgetTree);
	for (const FSection& Section : Sections)
	{
		const bool bActive = !Section.Feature.IsSet();
		UVerticalBox* Tab = LobbyPassive(WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass()));
		UTextBlock* Label = LobbyText(WidgetTree, Section.Name, ETextStyle::Button, 20.f, bActive ? TextColor : MutedTextColor);
		LobbyAddColumn(Tab, Label)->SetHorizontalAlignment(HAlign_Center);
		// The open section is underlined; the rest keep the space, so nothing shifts.
		UVerticalBoxSlot* LineSlot = LobbyAddColumn(Tab, IronveilLobbyStyle::MakeRule(WidgetTree, FVector2D(0.f, 3.f), bActive ? AccentColor : FLinearColor::Transparent), FMargin(0.f, 7.f, 0.f, 0.f));
		LineSlot->SetHorizontalAlignment(HAlign_Fill);
		// The tab's words stay where they were; the hit area reaches below them to a thumb's height. Tabs sit edge to
		// edge, so the row stays clear of the wallet on a 16:9 screen.
		const FMargin TabPadding(12.f, 10.f, 12.f, 4.f);
		UWidget* TabArea = LobbyAtLeast(WidgetTree, Tab, 0.f, MinTouchTarget - TabPadding.GetTotalSpaceAlong<Orient_Vertical>());
		UButton* Button = IronveilLobbyStyle::MakeFlatButton(WidgetTree, TabArea, FLinearColor::Transparent, 0.f, TabPadding);
		if (Section.Feature.IsSet())
		{
			const ELobbyFeature Feature = Section.Feature.GetValue();
			OnClick(Button, [this, Feature] { ShowComingSoon(Feature); });
		}
		LobbyAddRow(Row, Button);
	}
	return Row;
}

UWidget* UMainMenuWidget::BuildWallet()
{
	using namespace IronveilUIStyle;

	UHorizontalBox* Row = LobbyLayout<UHorizontalBox>(WidgetTree);
	auto AddCurrency = [this, Row](TCHAR Icon, const FLinearColor& IconColor, int32 Amount)
	{
		UHorizontalBox* Pill = LobbyPassive(WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass()));
		LobbyAddRow(Pill, MakeIcon(WidgetTree, Icon, 22.f, IconColor));
		LobbyAddRow(Pill, LobbyText(WidgetTree, FText::AsNumber(Amount), ETextStyle::NumberSmall, 22.f, TextColor), FMargin(10.f, 0.f, 12.f, 0.f));
		UOverlay* Plus = WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass());
		Plus->AddChildToOverlay(IronveilLobbyStyle::Sized(WidgetTree, IronveilLobbyStyle::MakePanel(WidgetTree, PanelRaisedColor, 0.2f), FVector2D(30.f)));
		UOverlaySlot* PlusSlot = Plus->AddChildToOverlay(MakeIcon(WidgetTree, IronveilIcons::Add, 20.f, AccentColor));
		PlusSlot->SetHorizontalAlignment(HAlign_Center);
		PlusSlot->SetVerticalAlignment(VAlign_Center);
		LobbyAddRow(Pill, Plus);
		UButton* Button = IronveilLobbyStyle::MakeFlatButton(WidgetTree, IronveilLobbyStyle::Sized(WidgetTree, Pill, FVector2D(0.f, MinTouchTarget)), PanelColor, 0.14f, FMargin(14.f, 0.f, 10.f, 0.f));
		OnClick(Button, [this] { ShowComingSoon(ELobbyFeature::Currency); });
		LobbyAddRow(Row, Button, FMargin(0.f, 0.f, 8.f, 0.f));
	};
	AddCurrency(IronveilIcons::Iron, TextColor, Profile->Iron);
	AddCurrency(IronveilIcons::Veil, InfoColor, Profile->Veil);

	auto AddButton = [this, Row](TCHAR Icon, TFunction<void()> Action, float LeftGap)
	{
		UButton* Button = IronveilLobbyStyle::MakeIconButton(WidgetTree, Icon);
		OnClick(Button, MoveTemp(Action));
		LobbyAddRow(Row, Button, FMargin(LeftGap, 0.f, 0.f, 0.f));
	};
	AddButton(IronveilIcons::Mail, [this] { ShowComingSoon(ELobbyFeature::Inbox); }, 8.f);
	AddButton(IronveilIcons::Friends, [this] { ShowComingSoon(ELobbyFeature::Friends); }, 8.f);
	AddButton(IronveilIcons::Settings, [this] { OpenSettings(); }, 8.f);
	// Phones leave an app from the system, so only computers get a quit button.
	if (!PLATFORM_ANDROID && !PLATFORM_IOS)
	{
		AddButton(IronveilIcons::Power, [this] { ShowPanel(QuitPanel); }, 8.f);
	}
	return Row;
}

UWidget* UMainMenuWidget::BuildEventCarousel()
{
	using namespace IronveilUIStyle;

	UOverlay* Face = LobbyPassive(WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass()));
	Face->SetClipping(EWidgetClipping::ClipToBounds);
	// Behind: part of the map, darkened, or the season's emblem.
	EventPicture = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass());
	EventPicture->SetColorAndOpacity(FLinearColor(0.42f, 0.42f, 0.42f, 1.f));
	UOverlaySlot* PictureSlot = Face->AddChildToOverlay(EventPicture);
	PictureSlot->SetHorizontalAlignment(HAlign_Fill);
	PictureSlot->SetVerticalAlignment(VAlign_Fill);
	EventEmblem = MakeIcon(WidgetTree, IronveilIcons::Rank, 190.f, FLinearColor(1.f, 1.f, 1.f, 0.07f));
	UOverlaySlot* EmblemSlot = Face->AddChildToOverlay(EventEmblem);
	EmblemSlot->SetHorizontalAlignment(HAlign_Right);
	EmblemSlot->SetVerticalAlignment(VAlign_Center);
	EmblemSlot->SetPadding(FMargin(0.f, 0.f, -24.f, 0.f));

	// In front: the tag, title, line, and the clock with the slide markers.
	UVerticalBox* Words = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	UBorder* Tag = IronveilLobbyStyle::MakePanel(WidgetTree, AccentColor, 0.f);
	Tag->SetPadding(FMargin(8.f, 3.f, 8.f, 2.f));
	EventTagText = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Caption, OnAccentColor);
	EventTagText->SetShadowColorAndOpacity(FLinearColor::Transparent);
	Tag->SetContent(EventTagText);
	LobbyAddColumn(Words, Tag)->SetHorizontalAlignment(HAlign_Left);
	EventTitleText = LobbyText(WidgetTree, FText::GetEmpty(), ETextStyle::Title, 29.f, TextColor);
	LobbyAddColumn(Words, EventTitleText, FMargin(0.f, 10.f, 0.f, 0.f));
	EventLineText = LobbyText(WidgetTree, FText::GetEmpty(), ETextStyle::Body, 16.f, TextColor);
	EventLineText->SetAutoWrapText(true);
	LobbyAddColumn(Words, EventLineText, FMargin(0.f, 2.f, 40.f, 0.f));
	UHorizontalBox* Footer = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	LobbyAddRow(Footer, MakeIcon(WidgetTree, IronveilIcons::Timer, 16.f, AccentColor));
	EventTimerText = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Caption, TextColor);
	LobbyAddRow(Footer, EventTimerText, FMargin(6.f, 0.f, 0.f, 0.f), true);
	for (int32 Index = 0; Index < LobbyEvents().Num(); ++Index)
	{
		UBorder* Pip = IronveilLobbyStyle::MakeRule(WidgetTree, FVector2D(18.f, 3.f), MutedTextColor);
		EventPips.Add(Pip);
		LobbyAddRow(Footer, Pip, FMargin(5.f, 0.f, 0.f, 0.f));
	}
	UVerticalBoxSlot* FooterSlot = LobbyAddColumn(Words, Footer, FMargin(0.f, 0.f, 0.f, 0.f));
	FooterSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	FooterSlot->SetVerticalAlignment(VAlign_Bottom);
	UOverlaySlot* WordsSlot = Face->AddChildToOverlay(Words);
	WordsSlot->SetPadding(FMargin(18.f, 16.f, 18.f, 14.f));
	WordsSlot->SetHorizontalAlignment(HAlign_Fill);
	WordsSlot->SetVerticalAlignment(VAlign_Fill);
	EventContent = Words;

	UButton* Card = IronveilLobbyStyle::MakeFlatButton(WidgetTree, IronveilLobbyStyle::Sized(WidgetTree, Face, FVector2D(LobbyLeftWidth, LobbyEventHeight)), PanelColor, 0.16f);
	OnClick(Card, [this] { ShowComingSoon(ELobbyFeature::Events); });
	return Card;
}

UWidget* UMainMenuWidget::BuildDailyOperations()
{
	using namespace IronveilUIStyle;

	UVerticalBox* Column = LobbyPassive(WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass()));
	UHorizontalBox* Header = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	LobbyAddRow(Header, MakeIcon(WidgetTree, IronveilIcons::Missions, 22.f, AccentColor));
	LobbyAddRow(Header, MakeText(WidgetTree, LOCTEXT("Operations", "Daily Operations"), ETextStyle::Caption, TextColor), FMargin(10.f, 0.f, 0.f, 0.f), true);
	LobbyAddRow(Header, MakeIcon(WidgetTree, IronveilIcons::Timer, 15.f, MutedTextColor), FMargin(8.f, 0.f, 5.f, 0.f));
	OperationsResetText = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Caption, MutedTextColor);
	LobbyAddRow(Header, OperationsResetText);
	LobbyAddColumn(Column, Header);
	LobbyAddColumn(Column, IronveilLobbyStyle::MakeRule(WidgetTree, FVector2D(0.f, 1.f), FLinearColor(1.f, 1.f, 1.f, 0.1f)), FMargin(0.f, 12.f, 0.f, 4.f));

	// The same operations, counts and rewards the results pay out (IronveilRewards), from the saved profile.
	const TConstArrayView<FIronveilDailyOperation> Operations = IronveilRewards::GetDailyOperations();
	for (int32 Index = 0; Index < Operations.Num(); ++Index)
	{
		const FIronveilDailyOperation& Operation = Operations[Index];
		const int32 Count = FMath::Min(IronveilRewards::GetDailyCount(Profile->Daily, Operation.Metric), Operation.Goal);
		const bool bDone = (Profile->Daily.Completed & (1 << Index)) != 0;
		UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
		// The box is ticked once the operation has paid out; held to its 18 units, so the tick cannot widen the row.
		UOverlay* Box = LobbyPassive(WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass()));
		UOverlaySlot* FaceSlot = Box->AddChildToOverlay(IronveilLobbyStyle::MakePanel(WidgetTree, bDone ? AccentColor : PanelRaisedColor, 0.3f));
		FaceSlot->SetHorizontalAlignment(HAlign_Fill);
		FaceSlot->SetVerticalAlignment(VAlign_Fill);
		if (bDone)
		{
			UTextBlock* Check = MakeIcon(WidgetTree, IronveilIcons::Check, 16.f, OnAccentColor);
			Check->SetShadowColorAndOpacity(FLinearColor::Transparent);
			UOverlaySlot* CheckSlot = Box->AddChildToOverlay(Check);
			CheckSlot->SetHorizontalAlignment(HAlign_Center);
			CheckSlot->SetVerticalAlignment(VAlign_Center);
		}
		LobbyAddRow(Row, IronveilLobbyStyle::Sized(WidgetTree, Box, FVector2D(18.f)));
		UVerticalBox* Words = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
		LobbyAddColumn(Words, LobbyText(WidgetTree, Operation.Title, ETextStyle::Label, 15.f, TextColor));
		UHorizontalBox* Progress = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
		LobbyAddRow(Progress, LobbyBar(WidgetTree, 170.f, 3.f, static_cast<float>(Count) / Operation.Goal, AccentColor));
		const FText ProgressText = Operation.Metric == EIronveilDailyMetric::SurvivedMinutes
			? FText::Format(LOCTEXT("MissionProgressMinutes", "{0} / {1} min"), Count, Operation.Goal)
			: FText::Format(LOCTEXT("MissionProgress", "{0} / {1}"), Count, Operation.Goal);
		LobbyAddRow(Progress, MakeText(WidgetTree, ProgressText, ETextStyle::Caption, MutedTextColor), FMargin(10.f, 0.f, 0.f, 0.f));
		LobbyAddColumn(Words, Progress, FMargin(0.f, 6.f, 0.f, 0.f));
		LobbyAddRow(Row, Words, FMargin(12.f, 0.f, 0.f, 0.f), true);
		LobbyAddRow(Row, MakeText(WidgetTree, bDone ? LOCTEXT("MissionDone", "Done") : FText::Format(LOCTEXT("MissionReward", "+{0} XP"), Operation.XP),
			ETextStyle::Caption, bDone ? MutedTextColor : AccentColor));
		LobbyAddColumn(Column, Row, FMargin(0.f, 10.f, 0.f, 0.f));
	}

	UButton* Card = IronveilLobbyStyle::MakeFlatButton(WidgetTree, Column, PanelColor, 0.14f, FMargin(18.f, 14.f, 18.f, 16.f));
	OnClick(Card, [this] { ShowComingSoon(ELobbyFeature::Missions); });
	return Card;
}

UWidget* UMainMenuWidget::BuildSeasonPass()
{
	using namespace IronveilUIStyle;

	UHorizontalBox* Row = LobbyPassive(WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass()));
	LobbyAddRow(Row, MakeIcon(WidgetTree, IronveilIcons::VeilPass, 38.f, AccentColor));
	UVerticalBox* Words = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	LobbyAddColumn(Words, LobbyText(WidgetTree, LOCTEXT("PassTitle", "Veil Pass"), ETextStyle::Heading, 22.f, TextColor));
	const int32 Tier = IronveilRewards::GetPassTier(Profile->TotalXP);
	LobbyAddColumn(Words, MakeText(WidgetTree, FText::Format(LOCTEXT("PassTier", "Tier {0} / {1}"), Tier, IronveilRewards::PassTiers), ETextStyle::Caption, MutedTextColor));
	UHorizontalBox* Ticks = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	const int32 LitTicks = (Tier - 1) % LobbyPassTicks + 1;
	for (int32 Tick = 0; Tick < LobbyPassTicks; ++Tick)
	{
		LobbyAddRow(Ticks, IronveilLobbyStyle::MakeRule(WidgetTree, FVector2D(16.f, 4.f), Tick < LitTicks ? AccentColor : FLinearColor(1.f, 1.f, 1.f, 0.14f)), FMargin(0.f, 0.f, 4.f, 0.f));
	}
	LobbyAddColumn(Words, Ticks, FMargin(0.f, 8.f, 0.f, 0.f));
	LobbyAddRow(Row, Words, FMargin(14.f, 0.f, 0.f, 0.f), true);
	UBorder* Upgrade = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
	Upgrade->SetBrush(MakeRoundedBrush(AccentColor.CopyWithNewOpacity(0.16f), SmallCornerRadius, AccentColor.CopyWithNewOpacity(0.16f), 1.f));
	Upgrade->SetPadding(FMargin(10.f, 6.f, 10.f, 5.f));
	Upgrade->SetContent(MakeText(WidgetTree, LOCTEXT("PassUpgrade", "Upgrade"), ETextStyle::Caption, AccentColor));
	LobbyAddRow(Row, Upgrade, FMargin(10.f, 0.f, 0.f, 0.f));

	UButton* Card = IronveilLobbyStyle::MakeFlatButton(WidgetTree, Row, PanelColor, 0.14f, FMargin(16.f, 14.f, 16.f, 14.f));
	OnClick(Card, [this] { ShowComingSoon(ELobbyFeature::VeilPass); });
	return Card;
}

UWidget* UMainMenuWidget::BuildManualLink()
{
	using namespace IronveilUIStyle;

	UHorizontalBox* Row = LobbyPassive(WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass()));
	LobbyAddRow(Row, MakeIcon(WidgetTree, IronveilIcons::Manual, 26.f, TextColor));
	UVerticalBox* Words = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	LobbyAddColumn(Words, LobbyText(WidgetTree, LOCTEXT("ManualLink", "Field Manual"), ETextStyle::Heading, 19.f, TextColor));
	LobbyAddColumn(Words, MakeText(WidgetTree, LOCTEXT("ManualLinkLine", "Controls, tips and match rules"), ETextStyle::Label, MutedTextColor));
	LobbyAddRow(Row, Words, FMargin(14.f, 0.f, 0.f, 0.f), true);
	LobbyAddRow(Row, MakeIcon(WidgetTree, IronveilIcons::Next, 26.f, MutedTextColor));

	UButton* Card = IronveilLobbyStyle::MakeFlatButton(WidgetTree, Row, PanelColor, 0.14f, FMargin(16.f, 12.f, 12.f, 12.f));
	OnClick(Card, [this] { ShowPanel(ManualPanel); });
	return Card;
}

UWidget* UMainMenuWidget::BuildSquad()
{
	using namespace IronveilUIStyle;

	UVerticalBox* Column = LobbyLayout<UVerticalBox>(WidgetTree);
	UHorizontalBox* Header = LobbyPassive(WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass()));
	LobbyAddRow(Header, MakeText(WidgetTree, LOCTEXT("Squad", "Squad"), ETextStyle::Caption, MutedTextColor));
	LobbyAddRow(Header, MakeText(WidgetTree, FText::Format(LOCTEXT("SquadCount", "1 / {0}"), LobbySquadSize), ETextStyle::Caption, TextColor), FMargin(8.f, 0.f, 0.f, 0.f));
	LobbyAddColumn(Column, Header);

	UHorizontalBox* Slots = LobbyLayout<UHorizontalBox>(WidgetTree);
	// You, marked; then the open places, each an invitation.
	UOverlay* You = LobbyPassive(WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass()));
	You->AddChildToOverlay(IronveilLobbyStyle::Sized(WidgetTree, IronveilLobbyStyle::MakePanel(WidgetTree, PanelRaisedColor, 0.18f), FVector2D(LobbySquadSlotSize)));
	UOverlaySlot* YouIcon = You->AddChildToOverlay(MakeIcon(WidgetTree, IronveilIcons::Operator, 38.f, TextColor));
	YouIcon->SetHorizontalAlignment(HAlign_Center);
	YouIcon->SetVerticalAlignment(VAlign_Center);
	UOverlaySlot* YouMark = You->AddChildToOverlay(IronveilLobbyStyle::MakeRule(WidgetTree, FVector2D(0.f, 3.f), AccentColor));
	YouMark->SetHorizontalAlignment(HAlign_Fill);
	YouMark->SetVerticalAlignment(VAlign_Bottom);
	LobbyAddRow(Slots, You);
	for (int32 Index = 1; Index < LobbySquadSize; ++Index)
	{
		UOverlay* Open = LobbyPassive(WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass()));
		UOverlaySlot* InviteSlot = Open->AddChildToOverlay(MakeIcon(WidgetTree, IronveilIcons::Invite, 28.f, MutedTextColor));
		InviteSlot->SetHorizontalAlignment(HAlign_Center);
		InviteSlot->SetVerticalAlignment(VAlign_Center);
		UButton* Invite = IronveilLobbyStyle::MakeFlatButton(WidgetTree, IronveilLobbyStyle::Sized(WidgetTree, Open, FVector2D(LobbySquadSlotSize)), PanelColor.CopyWithNewOpacity(PanelColor.A * 0.7f), 0.16f);
		OnClick(Invite, [this] { ShowComingSoon(ELobbyFeature::Squad); });
		LobbyAddRow(Slots, Invite, FMargin(8.f, 0.f, 0.f, 0.f));
	}
	LobbyAddColumn(Column, Slots, FMargin(0.f, 8.f, 0.f, 0.f));
	return Column;
}

UWidget* UMainMenuWidget::BuildMatchCard()
{
	using namespace IronveilUIStyle;

	UVerticalBox* Column = LobbyLayout<UVerticalBox>(WidgetTree);

	// The header: what kind of match, and the way to the full mode list.
	UHorizontalBox* Header = LobbyLayout<UHorizontalBox>(WidgetTree);
	LobbyAddRow(Header, LobbyPassive(MakeText(WidgetTree, LOCTEXT("BattleRoyale", "Battle royale"), ETextStyle::Caption, AccentColor)), FMargin(0.f), true);
	UHorizontalBox* Change = LobbyPassive(WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass()));
	LobbyAddRow(Change, MakeText(WidgetTree, LOCTEXT("ChangeMode", "Change"), ETextStyle::Caption, TextColor));
	LobbyAddRow(Change, MakeIcon(WidgetTree, IronveilIcons::Next, 20.f, TextColor), FMargin(2.f, 0.f, 0.f, 0.f));
	// A small word, but a thumb-sized hit area round it; the header is that tall, so the words sit as before.
	const FMargin ChangePadding(10.f, 6.f, 4.f, 6.f);
	UWidget* ChangeArea = LobbyAtLeast(WidgetTree, Change, 0.f, MinTouchTarget - ChangePadding.GetTotalSpaceAlong<Orient_Vertical>());
	UButton* ChangeButton = IronveilLobbyStyle::MakeFlatButton(WidgetTree, ChangeArea, FLinearColor::Transparent, 0.f, ChangePadding);
	OnClick(ChangeButton, [this] { OpenModeSelect(); });
	LobbyAddRow(Header, ChangeButton);
	LobbyAddColumn(Column, Header, FMargin(18.f, 0.f, 10.f, 0.f));

	// The map: its picture with the name over it; tapping it opens the mode list too.
	UOverlay* Strip = LobbyPassive(WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass()));
	Strip->SetClipping(EWidgetClipping::ClipToBounds);
	Strip->AddChildToOverlay(IronveilLobbyStyle::MakeRule(WidgetTree, FVector2D(0.f), FLinearColor(0.02f, 0.025f, 0.025f, 1.f)));
	MapPicture = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass());
	MapPicture->SetColorAndOpacity(FLinearColor(0.7f, 0.7f, 0.7f, 1.f));
	UOverlaySlot* PictureSlot = Strip->AddChildToOverlay(MapPicture);
	PictureSlot->SetHorizontalAlignment(HAlign_Fill);
	PictureSlot->SetVerticalAlignment(VAlign_Fill);
	UTextBlock* Placeholder = MakeIcon(WidgetTree, 0xE55B, 90.f, FLinearColor(1.f, 1.f, 1.f, 0.12f)); // Material "map"
	UOverlaySlot* PlaceholderSlot = Strip->AddChildToOverlay(Placeholder);
	PlaceholderSlot->SetHorizontalAlignment(HAlign_Center);
	PlaceholderSlot->SetVerticalAlignment(VAlign_Center);
	MapPlaceholder = Placeholder;
	UBorder* Caption = MakeFill(WidgetTree, BackdropColor.CopyWithNewOpacity(0.72f));
	Caption->SetPadding(FMargin(18.f, 8.f, 18.f, 10.f));
	UVerticalBox* CaptionWords = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	MapNameText = LobbyText(WidgetTree, FText::GetEmpty(), ETextStyle::Title, 32.f, TextColor);
	LobbyAddColumn(CaptionWords, MapNameText);
	MapFactsText = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Caption, MutedTextColor);
	LobbyAddColumn(CaptionWords, MapFactsText);
	Caption->SetContent(CaptionWords);
	UOverlaySlot* CaptionSlot = Strip->AddChildToOverlay(Caption);
	CaptionSlot->SetHorizontalAlignment(HAlign_Fill);
	CaptionSlot->SetVerticalAlignment(VAlign_Bottom);
	UButton* StripButton = IronveilLobbyStyle::MakeFlatButton(WidgetTree, IronveilLobbyStyle::Sized(WidgetTree, Strip, FVector2D(0.f, LobbyMapStripHeight)), FLinearColor::Transparent, 0.f);
	OnClick(StripButton, [this] { OpenModeSelect(); });
	LobbyAddColumn(Column, StripButton);

	// The modes, side by side: the chosen one raised and underlined.
	UHorizontalBox* Modes = LobbyLayout<UHorizontalBox>(WidgetTree);
	for (const EIronveilTeamMode Mode : LobbyModes)
	{
		UVerticalBox* Face = LobbyPassive(WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass()));
		UTextBlock* Label = LobbyText(WidgetTree, LobbyModeName(Mode), ETextStyle::Button, 20.f, MutedTextColor);
		LobbyAddColumn(Face, Label, FMargin(0.f, 14.f, 0.f, 0.f))->SetHorizontalAlignment(HAlign_Center);
		UBorder* Mark = IronveilLobbyStyle::MakeRule(WidgetTree, FVector2D(0.f, 3.f), AccentColor);
		UVerticalBoxSlot* MarkSlot = LobbyAddColumn(Face, Mark);
		MarkSlot->SetHorizontalAlignment(HAlign_Fill);
		MarkSlot->SetVerticalAlignment(VAlign_Bottom);
		MarkSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		UButton* Chip = IronveilLobbyStyle::MakeFlatButton(WidgetTree, IronveilLobbyStyle::Sized(WidgetTree, Face, FVector2D(0.f, MinTouchTarget)), FLinearColor::Transparent, 0.f);
		OnClick(Chip, [this, Mode] { SelectMode(Mode); });
		ModeChips.Add(Chip);
		ModeChipLabels.Add(Label);
		ModeChipMarks.Add(Mark);
		LobbyAddRow(Modes, Chip, FMargin(0.f), true);
	}
	ChipOpenStyle = ModeChips[0]->GetStyle();
	ChipChosenStyle = ChipOpenStyle;
	ChipChosenStyle.SetNormal(MakeRoundedBrush(PanelRaisedColor, SmallCornerRadius));
	ChipChosenStyle.SetHovered(MakeRoundedBrush(Lighten(PanelRaisedColor, 0.05f), SmallCornerRadius));
	ChipChosenStyle.SetPressed(MakeRoundedBrush(Lighten(PanelRaisedColor, 0.1f), SmallCornerRadius));
	LobbyAddColumn(Column, Modes, FMargin(10.f, 10.f, 10.f, 0.f));

	ModeDescriptionText = LobbyText(WidgetTree, FText::GetEmpty(), ETextStyle::Body, 16.f, MutedTextColor);
	ModeDescriptionText->SetAutoWrapText(true);
	LobbyAddColumn(Column, LobbyPassive(ModeDescriptionText.Get()), FMargin(18.f, 12.f, 18.f, 16.f));

	// Visible: a touch on the card's own background stays on the card rather than turning the hero behind it.
	UBorder* Card = IronveilLobbyStyle::MakePanel(WidgetTree, PanelColor, 0.14f);
	Card->SetContent(IronveilLobbyStyle::Sized(WidgetTree, Column, FVector2D(LobbyRightWidth, 0.f)));
	return Card;
}

UWidget* UMainMenuWidget::BuildStart()
{
	using namespace IronveilUIStyle;

	UVerticalBox* Column = LobbyLayout<UVerticalBox>(WidgetTree);

	// Over the button: the squad's readiness, or the search.
	UHorizontalBox* Status = LobbyPassive(WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass()));
	UBorder* Dot = IronveilLobbyStyle::MakeRule(WidgetTree, FVector2D(8.f), HealthColor);
	StatusDot = Dot;
	LobbyAddRow(Status, Dot);
	StatusText = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Caption, TextColor);
	LobbyAddRow(Status, StatusText, FMargin(10.f, 0.f, 0.f, 0.f));
	LobbyAddColumn(Column, Status, FMargin(4.f, 0.f, 0.f, 12.f));

	// The button's three faces: ready, counting down, deploying.
	UOverlay* Face = LobbyPassive(WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass()));

	UHorizontalBox* Idle = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	UVerticalBox* IdleWords = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	UTextBlock* StartLabel = LobbyText(WidgetTree, LOCTEXT("Start", "Start"), ETextStyle::Display, 58.f, OnAccentColor);
	StartLabel->SetShadowColorAndOpacity(FLinearColor::Transparent);
	LobbyAddColumn(IdleWords, StartLabel);
	StartDetailText = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Caption, OnAccentColor);
	StartDetailText->SetShadowColorAndOpacity(FLinearColor::Transparent);
	LobbyAddColumn(IdleWords, StartDetailText, FMargin(2.f, -6.f, 0.f, 0.f));
	LobbyAddRow(Idle, IdleWords, FMargin(28.f, 0.f, 0.f, 0.f), true);
	UTextBlock* PlayIcon = MakeIcon(WidgetTree, IronveilIcons::Play, 60.f, OnAccentColor);
	PlayIcon->SetShadowColorAndOpacity(FLinearColor::Transparent);
	LobbyAddRow(Idle, PlayIcon, FMargin(0.f, 0.f, 22.f, 0.f));
	StartIdleContent = Idle;

	UHorizontalBox* Countdown = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	CountdownText = LobbyText(WidgetTree, FText::GetEmpty(), ETextStyle::Number, 76.f, AccentColor);
	CountdownText->SetRenderTransformPivot(FVector2D(0.5f));
	CountdownText->SetJustification(ETextJustify::Center);
	LobbyAddRow(Countdown, IronveilLobbyStyle::Sized(WidgetTree, CountdownText, FVector2D(84.f, 0.f)), FMargin(18.f, 0.f, 0.f, 0.f));
	UVerticalBox* CountdownWords = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	LobbyAddColumn(CountdownWords, MakeText(WidgetTree, LOCTEXT("MatchStartsIn", "Match starts in"), ETextStyle::Caption, MutedTextColor));
	CountdownPlayersText = LobbyText(WidgetTree, FText::GetEmpty(), ETextStyle::Heading, 22.f, TextColor);
	LobbyAddColumn(CountdownWords, CountdownPlayersText, FMargin(0.f, 2.f, 0.f, 0.f));
	LobbyAddRow(Countdown, CountdownWords, FMargin(14.f, 0.f, 0.f, 0.f), true);
	UVerticalBox* Cancel = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	LobbyAddColumn(Cancel, MakeIcon(WidgetTree, IronveilIcons::Close, 30.f, TextColor))->SetHorizontalAlignment(HAlign_Center);
	LobbyAddColumn(Cancel, MakeText(WidgetTree, LOCTEXT("Cancel", "Cancel"), ETextStyle::Caption, MutedTextColor))->SetHorizontalAlignment(HAlign_Center);
	LobbyAddRow(Countdown, Cancel, FMargin(0.f, 0.f, 24.f, 0.f));
	StartCountdownContent = Countdown;

	UVerticalBox* Deploy = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	LobbyAddColumn(Deploy, LobbyText(WidgetTree, LOCTEXT("Deploying", "Deploying"), ETextStyle::Title, 40.f, AccentColor));
	DeployDetailText = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Caption, MutedTextColor);
	LobbyAddColumn(Deploy, DeployDetailText);
	StartDeployContent = Deploy;

	for (UWidget* Content : { static_cast<UWidget*>(Idle), static_cast<UWidget*>(Countdown), static_cast<UWidget*>(Deploy) })
	{
		UOverlaySlot* ContentSlot = Face->AddChildToOverlay(Content);
		ContentSlot->SetHorizontalAlignment(HAlign_Fill);
		ContentSlot->SetVerticalAlignment(VAlign_Center);
		if (Content == Deploy)
		{
			ContentSlot->SetPadding(FMargin(28.f, 0.f, 0.f, 0.f));
		}
	}
	// The countdown's (or the load's) progress along the bottom edge.
	USizeBox* Progress = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
	Progress->SetWidthOverride(0.f);
	Progress->SetHeightOverride(4.f);
	Progress->SetContent(MakeFill(WidgetTree, AccentColor));
	StartProgress = Progress;
	UOverlaySlot* ProgressSlot = Face->AddChildToOverlay(LobbyPassive(Progress));
	ProgressSlot->SetHorizontalAlignment(HAlign_Left);
	ProgressSlot->SetVerticalAlignment(VAlign_Bottom);

	StartButton = IronveilLobbyStyle::MakeFlatButton(WidgetTree, IronveilLobbyStyle::Sized(WidgetTree, Face, FVector2D(LobbyRightWidth, LobbyStartHeight)), AccentColor, 0.25f);
	StartIdleStyle = StartButton->GetStyle();
	StartBusyStyle = StartIdleStyle;
	const FLinearColor Busy = BackdropColor.CopyWithNewOpacity(0.9f);
	StartBusyStyle.SetNormal(MakeRoundedBrush(Busy, SmallCornerRadius, Lighten(Busy, 0.2f), 1.f));
	StartBusyStyle.SetHovered(MakeRoundedBrush(Lighten(Busy, 0.04f), SmallCornerRadius, Lighten(Busy, 0.28f), 1.f));
	StartBusyStyle.SetPressed(MakeRoundedBrush(Lighten(Busy, 0.08f), SmallCornerRadius, Lighten(Busy, 0.32f), 1.f));
	OnClick(StartButton, [this] { HandleStartPressed(); });

	StartFrame = IronveilLobbyStyle::MakeBrackets(WidgetTree, StartButton, AccentColor, 18.f, 3.f, 6.f);
	LobbyAddColumn(Column, StartFrame);
	return Column;
}

UWidget* UMainMenuWidget::BuildHint()
{
	using namespace IronveilUIStyle;

	UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	LobbyAddRow(Row, MakeIcon(WidgetTree, IronveilIcons::Turntable, 26.f, TextColor));
	LobbyAddRow(Row, MakeText(WidgetTree, LOCTEXT("Hint", "Drag to turn  ·  Tap your operator for emotes"), ETextStyle::Caption, TextColor), FMargin(10.f, 0.f, 0.f, 0.f));
	UBorder* Backing = IronveilLobbyStyle::MakePanel(WidgetTree, PanelColor.CopyWithNewOpacity(0.55f), 0.f);
	Backing->SetPadding(FMargin(14.f, 8.f, 16.f, 8.f));
	Backing->SetContent(Row);
	return LobbyPassive(Backing);
}

UWidget* UMainMenuWidget::BuildToast()
{
	using namespace IronveilUIStyle;

	UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	UHorizontalBoxSlot* EdgeSlot = Row->AddChildToHorizontalBox(IronveilLobbyStyle::MakeRule(WidgetTree, FVector2D(4.f, 0.f), AccentColor));
	EdgeSlot->SetVerticalAlignment(VAlign_Fill);
	LobbyAddRow(Row, MakeIcon(WidgetTree, IronveilIcons::SprintLock, 26.f, AccentColor), FMargin(18.f, 0.f, 0.f, 0.f));
	UVerticalBox* Words = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	LobbyAddColumn(Words, MakeText(WidgetTree, LOCTEXT("ComingSoon", "Coming Soon"), ETextStyle::Caption, AccentColor));
	ToastTitleText = LobbyText(WidgetTree, FText::GetEmpty(), ETextStyle::Heading, 22.f, TextColor);
	LobbyAddColumn(Words, ToastTitleText, FMargin(0.f, 2.f, 0.f, 0.f));
	ToastLineText = LobbyText(WidgetTree, FText::GetEmpty(), ETextStyle::Body, 16.f, MutedTextColor);
	ToastLineText->SetAutoWrapText(true);
	LobbyAddColumn(Words, ToastLineText);
	LobbyAddRow(Row, Words, FMargin(16.f, 12.f, 24.f, 14.f), true);

	UBorder* Card = IronveilLobbyStyle::MakePanel(WidgetTree, BackdropColor.CopyWithNewOpacity(0.94f), 0.16f);
	Card->SetContent(IronveilLobbyStyle::Sized(WidgetTree, Row, FVector2D(600.f, 0.f)));
	return LobbyPassive(Card);
}

UWidget* UMainMenuWidget::BuildModeSelect()
{
	using namespace IronveilUIStyle;
	const UIronveilSettings* Settings = GetDefault<UIronveilSettings>();

	UVerticalBox* Column = LobbyLayout<UVerticalBox>(WidgetTree);
	UHorizontalBox* Header = LobbyLayout<UHorizontalBox>(WidgetTree);
	UVerticalBox* Titles = LobbyPassive(WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass()));
	LobbyAddColumn(Titles, MakeText(WidgetTree, LOCTEXT("MatchSetup", "Match setup"), ETextStyle::Caption, AccentColor));
	LobbyAddColumn(Titles, MakeText(WidgetTree, LOCTEXT("SelectMode", "Select Mode"), ETextStyle::Title));
	LobbyAddRow(Header, Titles, FMargin(0.f), true);
	UButton* Close = IronveilLobbyStyle::MakeIconButton(WidgetTree, IronveilIcons::Close);
	OnClick(Close, [this] { HidePanels(); });
	LobbyAddRow(Header, Close);
	LobbyAddColumn(Column, Header);
	LobbyAddColumn(Column, IronveilLobbyStyle::MakeRule(WidgetTree, FVector2D(0.f, 1.f), FLinearColor(1.f, 1.f, 1.f, 0.1f)), FMargin(0.f, 18.f, 0.f, 18.f));

	UHorizontalBox* Body = LobbyLayout<UHorizontalBox>(WidgetTree);

	// The maps.
	UVerticalBox* Maps = LobbyLayout<UVerticalBox>(WidgetTree);
	LobbyAddColumn(Maps, LobbyPassive(MakeText(WidgetTree, LOCTEXT("Maps", "Maps"), ETextStyle::Caption, MutedTextColor)));
	FButtonStyle CardStyle;
	for (int32 Index = 0; Index < FMath::Max(Settings->PlayableMaps.Num(), 1); ++Index)
	{
		const FIronveilPlayableMap* Map = Settings->PlayableMaps.IsValidIndex(Index) ? &Settings->PlayableMaps[Index] : nullptr;
		UHorizontalBox* Face = LobbyPassive(WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass()));
		UOverlay* Thumb = WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass());
		Thumb->AddChildToOverlay(IronveilLobbyStyle::MakeRule(WidgetTree, FVector2D(124.f), FLinearColor(0.02f, 0.025f, 0.025f, 1.f)));
		UTexture2D* Picture = Map ? Cast<UTexture2D>(Map->Picture.TryLoad()) : nullptr;
		if (Picture)
		{
			UImage* Image = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass());
			Image->SetBrush(LobbyPictureBrush(Picture, FVector2D(124.f), FBox2f(FVector2f(0.f), FVector2f(1.f))));
			Thumb->AddChildToOverlay(Image);
		}
		else
		{
			UOverlaySlot* IconSlot = Thumb->AddChildToOverlay(MakeIcon(WidgetTree, 0xE55B, 56.f, FLinearColor(1.f, 1.f, 1.f, 0.2f)));
			IconSlot->SetHorizontalAlignment(HAlign_Center);
			IconSlot->SetVerticalAlignment(VAlign_Center);
		}
		LobbyAddRow(Face, Thumb);
		UVerticalBox* Words = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
		LobbyAddColumn(Words, LobbyText(WidgetTree, Map ? FText::FromString(Map->Name) : LOCTEXT("ArenaName", "Arena"), ETextStyle::Heading, 24.f, TextColor));
		LobbyAddColumn(Words, MakeText(WidgetTree, FText::Format(LOCTEXT("MapPlayers", "{0} players"), Map ? Map->MatchSize : 16), ETextStyle::Caption, AccentColor), FMargin(0.f, 2.f, 0.f, 0.f));
		UTextBlock* Description = LobbyText(WidgetTree, Map ? FText::FromString(Map->Description) : FText::GetEmpty(), ETextStyle::Body, 15.f, MutedTextColor);
		Description->SetAutoWrapText(true);
		LobbyAddColumn(Words, Description, FMargin(0.f, 6.f, 0.f, 0.f));
		LobbyAddRow(Face, Words, FMargin(16.f, 0.f, 0.f, 0.f), true)->SetVerticalAlignment(VAlign_Top);
		UButton* Card = IronveilLobbyStyle::MakeFlatButton(WidgetTree, LobbyAtLeast(WidgetTree, Face, 430.f, 124.f), PanelRaisedColor.CopyWithNewOpacity(0.5f), 0.16f, FMargin(8.f));
		OnClick(Card, [this, Index] { PendingMap = Index; ShowModeSelectChoice(); });
		MapCards.Add(Card);
		LobbyAddColumn(Maps, Card, FMargin(0.f, 10.f, 0.f, 0.f));
	}
	CardOpenStyle = MapCards[0]->GetStyle();
	CardChosenStyle = CardOpenStyle;
	const FLinearColor ChosenFill = Lighten(PanelRaisedColor, 0.04f);
	CardChosenStyle.SetNormal(MakeRoundedBrush(ChosenFill, SmallCornerRadius, AccentColor.CopyWithNewOpacity(ChosenFill.A), 2.f));
	CardChosenStyle.SetHovered(MakeRoundedBrush(Lighten(ChosenFill, 0.05f), SmallCornerRadius, AccentColor.CopyWithNewOpacity(ChosenFill.A), 2.f));
	CardChosenStyle.SetPressed(MakeRoundedBrush(Lighten(ChosenFill, 0.1f), SmallCornerRadius, AccentColor.CopyWithNewOpacity(ChosenFill.A), 2.f));
	LobbyAddRow(Body, Maps)->SetVerticalAlignment(VAlign_Top);

	// The modes: the three playable ones, then those on the way.
	UVerticalBox* ModeList = LobbyLayout<UVerticalBox>(WidgetTree);
	LobbyAddColumn(ModeList, LobbyPassive(MakeText(WidgetTree, LOCTEXT("Modes", "Modes"), ETextStyle::Caption, MutedTextColor)));
	for (const EIronveilTeamMode Mode : LobbyModes)
	{
		UHorizontalBox* Face = LobbyPassive(WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass()));
		UBorder* Mark = IronveilLobbyStyle::MakePanel(WidgetTree, PanelRaisedColor, 0.3f);
		Mark->SetPadding(FMargin(5.f));
		Mark->SetContent(IronveilLobbyStyle::MakeRule(WidgetTree, FVector2D(10.f), FLinearColor::Transparent));
		ModeRowMarks.Add(Mark);
		LobbyAddRow(Face, Mark);
		UVerticalBox* Words = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
		LobbyAddColumn(Words, LobbyText(WidgetTree, LobbyModeName(Mode), ETextStyle::Heading, 22.f, TextColor));
		LobbyAddColumn(Words, LobbyText(WidgetTree, LobbyModeDescription(Mode), ETextStyle::Body, 15.f, MutedTextColor));
		LobbyAddRow(Face, Words, FMargin(16.f, 0.f, 0.f, 0.f), true);
		UTextBlock* Players = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Caption, MutedTextColor);
		ModeRowPlayers.Add(Players);
		LobbyAddRow(Face, Players, FMargin(12.f, 0.f, 0.f, 0.f));
		UButton* Row = IronveilLobbyStyle::MakeFlatButton(WidgetTree, IronveilLobbyStyle::Sized(WidgetTree, Face, FVector2D(0.f, 64.f)), PanelRaisedColor.CopyWithNewOpacity(0.5f), 0.16f, FMargin(16.f, 6.f));
		OnClick(Row, [this, Mode] { PendingMode = Mode; ShowModeSelectChoice(); });
		ModeRows.Add(Row);
		LobbyAddColumn(ModeList, Row, FMargin(0.f, 10.f, 0.f, 0.f));
	}
	LobbyAddColumn(ModeList, LobbyPassive(MakeText(WidgetTree, LOCTEXT("ModesSoon", "Coming soon"), ETextStyle::Caption, MutedTextColor)), FMargin(0.f, 22.f, 0.f, 0.f));
	struct FLockedMode
	{
		FText Name;
		FText Line;
		ELobbyFeature Feature;
	};
	const FLockedMode Locked[] = {
		{ LOCTEXT("Ranked", "Ranked"), LOCTEXT("RankedLine", "Climb the tiers each season, from Recruit up."), ELobbyFeature::Ranked },
		{ LOCTEXT("IronRounds", "Iron Rounds"), LOCTEXT("IronRoundsLine", "Four against four, round by round, with a buy phase."), ELobbyFeature::IronRounds },
		{ LOCTEXT("Training", "Training Ground"), LOCTEXT("TrainingLine", "Every weapon on the range, with no one shooting back."), ELobbyFeature::Training },
	};
	UHorizontalBox* LockedRow = LobbyLayout<UHorizontalBox>(WidgetTree);
	for (const FLockedMode& Mode : Locked)
	{
		UVerticalBox* Face = LobbyPassive(WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass()));
		UHorizontalBox* Title = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
		LobbyAddRow(Title, MakeIcon(WidgetTree, IronveilIcons::SprintLock, 18.f, MutedTextColor));
		LobbyAddRow(Title, LobbyText(WidgetTree, Mode.Name, ETextStyle::Heading, 16.f, MutedTextColor), FMargin(8.f, 0.f, 0.f, 0.f));
		LobbyAddColumn(Face, Title);
		UTextBlock* Line = LobbyText(WidgetTree, Mode.Line, ETextStyle::Body, 14.f, MutedTextColor.CopyWithNewOpacity(0.8f));
		Line->SetAutoWrapText(true);
		LobbyAddColumn(Face, Line, FMargin(0.f, 4.f, 0.f, 0.f));
		UButton* Button = IronveilLobbyStyle::MakeFlatButton(WidgetTree, LobbyAtLeast(WidgetTree, Face, 0.f, 88.f), PanelColor.CopyWithNewOpacity(0.35f), 0.1f, FMargin(14.f, 10.f));
		const ELobbyFeature Feature = Mode.Feature;
		OnClick(Button, [this, Feature] { ShowComingSoon(Feature); });
		LobbyAddRow(LockedRow, Button, FMargin(0.f, 0.f, &Mode == &Locked[UE_ARRAY_COUNT(Locked) - 1] ? 0.f : 10.f, 0.f), true);
	}
	LobbyAddColumn(ModeList, LockedRow, FMargin(0.f, 10.f, 0.f, 0.f));
	LobbyAddRow(Body, IronveilLobbyStyle::Sized(WidgetTree, ModeList, FVector2D(640.f, 0.f)), FMargin(28.f, 0.f, 0.f, 0.f))->SetVerticalAlignment(VAlign_Top);
	LobbyAddColumn(Column, Body);

	// Confirm, bottom right.
	UHorizontalBox* Footer = LobbyLayout<UHorizontalBox>(WidgetTree);
	LobbyAddRow(Footer, LobbyPassive(WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass())), FMargin(0.f), true);
	UButton* Back = MakeButton(WidgetTree, LOCTEXT("Back", "Back"), EButtonStyle::Secondary, 0, 180.f);
	OnClick(Back, [this] { HidePanels(); });
	LobbyAddRow(Footer, Back);
	UButton* Confirm = MakeButton(WidgetTree, LOCTEXT("Confirm", "Confirm"), EButtonStyle::Primary, IronveilIcons::Check, 240.f);
	OnClick(Confirm, [this] { ConfirmModeSelect(); });
	LobbyAddRow(Footer, Confirm, FMargin(12.f, 0.f, 0.f, 0.f));
	LobbyAddColumn(Column, Footer, FMargin(0.f, 26.f, 0.f, 0.f));

	UBorder* Panel = IronveilLobbyStyle::MakePanel(WidgetTree, BackdropColor.CopyWithNewOpacity(0.96f), 0.16f);
	Panel->SetPadding(FMargin(34.f, 26.f, 34.f, 30.f));
	Panel->SetContent(Column);
	return IronveilLobbyStyle::MakeBrackets(WidgetTree, Panel, AccentColor, 22.f, 3.f, 8.f);
}

UWidget* UMainMenuWidget::BuildManual()
{
	using namespace IronveilUIStyle;

	UVerticalBox* Column = LobbyLayout<UVerticalBox>(WidgetTree);
	UHorizontalBox* Header = LobbyLayout<UHorizontalBox>(WidgetTree);
	UVerticalBox* Titles = LobbyPassive(WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass()));
	LobbyAddColumn(Titles, MakeText(WidgetTree, LOCTEXT("ManualEyebrow", "Briefing"), ETextStyle::Caption, AccentColor));
	LobbyAddColumn(Titles, MakeText(WidgetTree, LOCTEXT("ManualTitle", "Field Manual"), ETextStyle::Title));
	LobbyAddRow(Header, Titles, FMargin(0.f), true);
	UButton* Close = IronveilLobbyStyle::MakeIconButton(WidgetTree, IronveilIcons::Close);
	OnClick(Close, [this] { HidePanels(); });
	LobbyAddRow(Header, Close);
	LobbyAddColumn(Column, Header);

	const bool bTouch = IronveilTouchControls::ShouldShow();
	const FText Lines = bTouch
		? LOCTEXT("ManualTouch",
			"Move with the stick on the left; push it past its top to lock a sprint.\n"
			"Drag anywhere on the right to look. Hold Fire and drag to aim while shooting.\n"
			"Scope, jump, crouch and prone are on the right; reload sits beside Fire.\n"
			"Tap a weapon card to draw it, tap it again to put it away. Hold the grenade to aim, let go to throw.\n"
			"The backpack button opens your bag. Tap the minimap for the full map.\n"
			"Pick up weapons, ammo, armour and medkits by walking over them. Be the last one standing.")
		: LOCTEXT("ManualKeys",
			"WASD to move, the mouse to look, Shift to sprint, Space to jump.\n"
			"Right mouse button to aim through the scope, Z to zoom, left button to fire, R to reload.\n"
			"C to crouch, X to lie down, G (hold) to aim a grenade and let go to throw it.\n"
			"1 and 2 draw or put away your weapons, E picks up, H heals, I opens the bag.\n"
			"M opens the full map, Tab shows the scoreboard, Esc the match menu.\n"
			"Pick up weapons, ammo, armour and medkits by walking over them. Be the last one standing.");
	UTextBlock* Body = MakeText(WidgetTree, Lines, ETextStyle::Body, TextColor);
	Body->SetAutoWrapText(true);
	Body->SetLineHeightPercentage(1.4f);
	LobbyAddColumn(Column, LobbyPassive(Body), FMargin(0.f, 22.f, 0.f, 26.f));
	UButton* Done = MakeButton(WidgetTree, LOCTEXT("Understood", "Understood"), EButtonStyle::Primary, IronveilIcons::Check, 240.f);
	OnClick(Done, [this] { HidePanels(); });
	LobbyAddColumn(Column, Done)->SetHorizontalAlignment(HAlign_Right);

	UBorder* Panel = IronveilLobbyStyle::MakePanel(WidgetTree, BackdropColor.CopyWithNewOpacity(0.96f), 0.16f);
	Panel->SetPadding(FMargin(38.f, 28.f, 38.f, 32.f));
	Panel->SetContent(IronveilLobbyStyle::Sized(WidgetTree, Column, FVector2D(920.f, 0.f)));
	return IronveilLobbyStyle::MakeBrackets(WidgetTree, Panel, AccentColor, 22.f, 3.f, 8.f);
}

UWidget* UMainMenuWidget::BuildQuitConfirm()
{
	using namespace IronveilUIStyle;

	UVerticalBox* Column = LobbyLayout<UVerticalBox>(WidgetTree);
	LobbyAddColumn(Column, LobbyPassive(MakeText(WidgetTree, LOCTEXT("QuitTitle", "Leave Ironveil?"), ETextStyle::Title)));
	UTextBlock* QuitLine = MakeText(WidgetTree, LOCTEXT("QuitLine", "Your settings are saved on this device. Come back any time."), ETextStyle::Body, MutedTextColor);
	QuitLine->SetAutoWrapText(true);
	LobbyAddColumn(Column, LobbyPassive(QuitLine), FMargin(0.f, 10.f, 0.f, 28.f));
	UHorizontalBox* Buttons = LobbyLayout<UHorizontalBox>(WidgetTree);
	UButton* Stay = MakeButton(WidgetTree, LOCTEXT("Stay", "Stay"), EButtonStyle::Primary, 0, 200.f);
	OnClick(Stay, [this] { HidePanels(); });
	LobbyAddRow(Buttons, Stay, FMargin(0.f), true);
	UButton* Quit = MakeButton(WidgetTree, LOCTEXT("Quit", "Quit"), EButtonStyle::Secondary, IronveilIcons::Power, 200.f);
	OnClick(Quit, [this] { OnQuitRequested.Broadcast(); });
	LobbyAddRow(Buttons, Quit, FMargin(12.f, 0.f, 0.f, 0.f), true);
	LobbyAddColumn(Column, Buttons);

	UBorder* Panel = IronveilLobbyStyle::MakePanel(WidgetTree, BackdropColor.CopyWithNewOpacity(0.96f), 0.16f);
	Panel->SetPadding(FMargin(40.f, 30.f, 40.f, 32.f));
	Panel->SetContent(IronveilLobbyStyle::Sized(WidgetTree, Column, FVector2D(600.f, 0.f)));
	return IronveilLobbyStyle::MakeBrackets(WidgetTree, Panel, AccentColor, 18.f, 3.f, 8.f);
}

// ---------------------------------------------------------------------------------------------------------------------
// State shown.

void UMainMenuWidget::SetPlayerName(const FText& Name)
{
	if (PlayerNameText && !Name.IsEmpty())
	{
		PlayerNameText->SetText(Name);
	}
}

void UMainMenuWidget::SetHero(ALobbyHero* InHero)
{
	Hero = InHero;
}

void UMainMenuWidget::ShowSelection()
{
	using namespace IronveilUIStyle;
	const UIronveilSettings* Settings = GetDefault<UIronveilSettings>();
	const FIronveilPlayableMap* Map = Settings->PlayableMaps.IsValidIndex(SelectedMap) ? &Settings->PlayableMaps[SelectedMap] : nullptr;
	UTexture2D* Picture = Map ? Cast<UTexture2D>(Map->Picture.TryLoad()) : nullptr;
	const FText MapName = Map ? FText::FromString(Map->Name) : LOCTEXT("NoMap", "Arena");
	const int32 MatchSize = Map ? Map->MatchSize : 16;

	if (MapPicture)
	{
		// A band across the middle of the square map picture, to fill the wide strip.
		const float Band = FMath::Clamp(LobbyMapStripHeight / LobbyRightWidth, 0.1f, 1.f);
		MapPicture->SetBrush(LobbyPictureBrush(Picture, FVector2D(LobbyRightWidth, LobbyMapStripHeight), FBox2f(FVector2f(0.f, 0.5f - Band * 0.5f), FVector2f(1.f, 0.5f + Band * 0.5f))));
		MapPicture->SetVisibility(Picture ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
		MapPlaceholder->SetVisibility(Picture ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
		MapNameText->SetText(MapName);
		const int32 Players = SelectedMode == EIronveilTeamMode::Coop ? (Map ? Map->CoopBots : 6) : MatchSize;
		MapFactsText->SetText(SelectedMode == EIronveilTeamMode::Coop
			? FText::Format(LOCTEXT("CoopFacts", "{0} bots  ·  Third person"), Players)
			: FText::Format(LOCTEXT("MatchFacts", "{0} players  ·  Third person"), Players));
		ModeDescriptionText->SetText(LobbyModeDescription(SelectedMode));
	}
	for (int32 Index = 0; Index < ModeChips.Num(); ++Index)
	{
		const bool bChosen = LobbyModes[Index] == SelectedMode;
		ModeChips[Index]->SetStyle(bChosen ? ChipChosenStyle : ChipOpenStyle);
		ModeChipLabels[Index]->SetColorAndOpacity(FSlateColor(bChosen ? TextColor : MutedTextColor));
		ModeChipMarks[Index]->SetVisibility(bChosen ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Hidden);
	}
	if (StartDetailText)
	{
		StartDetailText->SetText(FText::Format(LOCTEXT("StartDetail", "{0}  ·  {1}"), MapName, LobbyModeName(SelectedMode)));
	}
}

void UMainMenuWidget::ShowModeSelectChoice()
{
	const UIronveilSettings* Settings = GetDefault<UIronveilSettings>();
	const FIronveilPlayableMap* Map = Settings->PlayableMaps.IsValidIndex(PendingMap) ? &Settings->PlayableMaps[PendingMap] : nullptr;
	for (int32 Index = 0; Index < MapCards.Num(); ++Index)
	{
		MapCards[Index]->SetStyle(Index == PendingMap || (!Map && Index == 0) ? CardChosenStyle : CardOpenStyle);
	}
	for (int32 Index = 0; Index < ModeRows.Num(); ++Index)
	{
		const EIronveilTeamMode Mode = LobbyModes[Index];
		const bool bChosen = Mode == PendingMode;
		ModeRows[Index]->SetStyle(bChosen ? CardChosenStyle : CardOpenStyle);
		if (UBorder* Mark = Cast<UBorder>(ModeRowMarks[Index]))
		{
			if (UBorder* Fill = Cast<UBorder>(Mark->GetContent()))
			{
				Fill->SetBrushColor(bChosen ? IronveilUIStyle::AccentColor : FLinearColor::Transparent);
			}
		}
		const int32 Players = Mode == EIronveilTeamMode::Coop ? (Map ? Map->CoopBots : 6) : (Map ? Map->MatchSize : 16);
		ModeRowPlayers[Index]->SetText(Mode == EIronveilTeamMode::Coop ? FText::Format(LOCTEXT("RowBots", "{0} bots"), Players) : FText::Format(LOCTEXT("RowPlayers", "{0} players"), Players));
	}
}

void UMainMenuWidget::ShowEvent(int32 Index)
{
	const TArray<FLobbyEventSlide>& Slides = LobbyEvents();
	if (!Slides.IsValidIndex(Index) || !EventTitleText)
	{
		return;
	}
	const FLobbyEventSlide& Slide = Slides[Index];
	EventIndex = Index;
	EventTagText->SetText(Slide.Tag);
	EventTitleText->SetText(Slide.Title);
	EventLineText->SetText(Slide.Line);

	const UIronveilSettings* Settings = GetDefault<UIronveilSettings>();
	UTexture2D* Picture = Settings->PlayableMaps.Num() > 0 ? Cast<UTexture2D>(Settings->PlayableMaps[0].Picture.TryLoad()) : nullptr;
	const bool bPicture = Picture && Slide.PictureRegion.IsSet();
	if (bPicture)
	{
		EventPicture->SetBrush(LobbyPictureBrush(Picture, FVector2D(LobbyLeftWidth, LobbyEventHeight), Slide.PictureRegion.GetValue()));
	}
	EventPicture->SetVisibility(bPicture ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	EventEmblem->SetText(UIronveilUIResources::GetIconText(Slide.Emblem ? Slide.Emblem : IronveilIcons::Event));
	EventEmblem->SetVisibility(bPicture ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	for (int32 Pip = 0; Pip < EventPips.Num(); ++Pip)
	{
		if (UBorder* Mark = Cast<UBorder>(EventPips[Pip]))
		{
			Mark->SetBrushColor(Pip == Index ? IronveilUIStyle::AccentColor : FLinearColor(1.f, 1.f, 1.f, 0.3f));
		}
	}
	UpdateClocks();
}

void UMainMenuWidget::UpdateClocks()
{
	// Real clocks, from this device's time: the daily reset at midnight, the week's event ending Monday at midnight,
	// the season ending with the quarter.
	const FDateTime Now = FDateTime::Now();
	const FDateTime Today = Now.GetDate();
	if (OperationsResetText)
	{
		const FTimespan UntilReset = (Today + FTimespan::FromDays(1.0)) - Now;
		OperationsResetText->SetText(LobbyTimeLeft(UntilReset));
	}
	if (EventTimerText && LobbyEvents().IsValidIndex(EventIndex))
	{
		switch (LobbyEvents()[EventIndex].Clock)
		{
		case ELobbyEventClock::Week:
		{
			const int32 DaysToMonday = 7 - static_cast<int32>(Now.GetDayOfWeek());
			EventTimerText->SetText(FText::Format(LOCTEXT("EndsIn", "Ends in {0}"), LobbyTimeLeft((Today + FTimespan::FromDays(DaysToMonday)) - Now)));
			break;
		}
		case ELobbyEventClock::Season:
		{
			const int32 QuarterEndMonth = ((Now.GetMonth() - 1) / 3 + 1) * 3;
			const FDateTime SeasonEnd = QuarterEndMonth == 12 ? FDateTime(Now.GetYear() + 1, 1, 1) : FDateTime(Now.GetYear(), QuarterEndMonth + 1, 1);
			EventTimerText->SetText(FText::Format(LOCTEXT("SeasonEndsIn", "Season ends in {0}"), LobbyTimeLeft(SeasonEnd - Now)));
			break;
		}
		default:
			EventTimerText->SetText(LOCTEXT("OutNow", "Out now"));
			break;
		}
	}
}

void UMainMenuWidget::SetMatchView(const FLobbyMatchView& View)
{
	const bool bWasSearching = IsSearching();
	MatchView = View;
	if (IsSearching() && !bWasSearching)
	{
		// The search begins: the emotes and any open panel make way.
		EmoteWheel->Close();
		if (ModeSelectPanel->IsVisible())
		{
			HidePanels();
		}
	}
}

void UMainMenuWidget::UpdateStart(float DeltaSeconds)
{
	using namespace IronveilUIStyle;
	if (!StartButton)
	{
		return;
	}
	const ELobbyMatchState State = MatchView.State;
	StartIdleContent->SetVisibility(State == ELobbyMatchState::Idle ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	StartCountdownContent->SetVisibility(State == ELobbyMatchState::Countdown ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	StartDeployContent->SetVisibility(State == ELobbyMatchState::Deploying || State == ELobbyMatchState::Leaving ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	const bool bBusy = State != ELobbyMatchState::Idle;
	if (bBusy != bStartShowsBusy)
	{
		bStartShowsBusy = bBusy;
		StartButton->SetStyle(bBusy ? StartBusyStyle : StartIdleStyle);
	}

	const UIronveilSettings* Settings = GetDefault<UIronveilSettings>();
	const FText MapName = Settings->PlayableMaps.IsValidIndex(SelectedMap) ? FText::FromString(Settings->PlayableMaps[SelectedMap].Name) : LOCTEXT("NoMapName", "Arena");
	float Progress = 0.f;
	switch (State)
	{
	case ELobbyMatchState::Countdown:
	{
		const int32 Seconds = FMath::Max(FMath::CeilToInt(MatchView.SecondsLeft), 1);
		if (Seconds != ShownCountdown)
		{
			ShownCountdown = Seconds;
			CountdownText->SetText(FText::AsNumber(Seconds));
			CountdownPop = 1.f;
		}
		CountdownPlayersText->SetText(FText::Format(LOCTEXT("PlayersFound", "{0} / {1} players"), MatchView.PlayersFound, MatchView.MatchSize));
		Progress = 1.f - MatchView.SecondsLeft / FMath::Max(MatchView.CountdownSeconds, 0.01f);
		StatusText->SetText(FText::Format(LOCTEXT("StatusSearching", "Matchmaking  ·  {0}  ·  {1}"), MapName, LobbyModeName(SelectedMode)));
		break;
	}
	case ELobbyMatchState::Deploying:
	case ELobbyMatchState::Leaving:
	{
		const int32 Percent = FMath::RoundToInt(100.f * (State == ELobbyMatchState::Leaving ? 1.f : MatchView.LoadProgress));
		DeployDetailText->SetText(FText::Format(LOCTEXT("DeployDetail", "Loading {0}  ·  {1}%"), MapName, Percent));
		Progress = State == ELobbyMatchState::Leaving ? 1.f : MatchView.LoadProgress;
		StatusText->SetText(LOCTEXT("StatusFound", "Match found  ·  Get ready to drop"));
		break;
	}
	default:
		ShownCountdown = INDEX_NONE;
		StatusText->SetText(LOCTEXT("StatusReady", "Ready  ·  Bots fill empty places"));
		break;
	}
	if (USizeBox* Bar = Cast<USizeBox>(StartProgress))
	{
		Bar->SetWidthOverride(LobbyRightWidth * FMath::Clamp(Progress, 0.f, 1.f));
	}

	// The number pops as it changes; the frame breathes while searching.
	CountdownPop = FMath::Max(CountdownPop - DeltaSeconds * 4.f, 0.f);
	CountdownText->SetRenderScale(FVector2D(1.f + 0.28f * IronveilUIMotion::EaseOutCubic(CountdownPop)));
	const float Breath = State == ELobbyMatchState::Idle ? 0.f : IronveilUIMotion::Pulse(ScreenSeconds, 1.f);
	StartFrame->SetRenderOpacity(State == ELobbyMatchState::Idle ? 1.f : FMath::Lerp(0.45f, 1.f, Breath));
	StatusDot->SetRenderOpacity(State == ELobbyMatchState::Idle ? 1.f : FMath::Lerp(0.3f, 1.f, Breath));
	if (UBorder* Dot = Cast<UBorder>(StatusDot))
	{
		Dot->SetBrushColor(State == ELobbyMatchState::Idle ? HealthColor : AccentColor);
	}
}

void UMainMenuWidget::ShowComingSoon(ELobbyFeature Feature)
{
	const FLobbyFeatureNote Note = LobbyFeatureNote(Feature);
	ToastTitleText->SetText(Note.Title);
	ToastLineText->SetText(Note.Line);
	ToastSeconds = LobbyToastSeconds;
	Toast->SetVisibility(ESlateVisibility::HitTestInvisible);
}

void UMainMenuWidget::ShowPanel(UWidget* Panel)
{
	HidePanels();
	EmoteWheel->Close();
	PanelShade->SetVisibility(ESlateVisibility::Visible);
	Panel->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	Panel->SetRenderOpacity(0.f);
}

void UMainMenuWidget::HidePanels()
{
	PanelShade->SetVisibility(ESlateVisibility::Collapsed);
	for (UWidget* Panel : { ModeSelectPanel.Get(), ManualPanel.Get(), QuitPanel.Get(), SettingsFrame.Get() })
	{
		Panel->SetVisibility(ESlateVisibility::Collapsed);
	}
}

bool UMainMenuWidget::IsPanelOpen() const
{
	return PanelShade && PanelShade->IsVisible();
}

void UMainMenuWidget::AddIntro(UWidget* Widget, float Delay, const FVector2D& Offset)
{
	FIntroItem& Item = IntroItems.AddDefaulted_GetRef();
	Item.Widget = Widget;
	Item.Tween = FUITween(LobbyIntroSeconds, Delay);
	Item.Offset = Offset;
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
	bLeaving = false;
}

void UMainMenuWidget::PlayOutro()
{
	bLeaving = true;
	Outro.Restart();
	EmoteWheel->Close();
	HidePanels();
}

void UMainMenuWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	ScreenSeconds += InDeltaTime;

	// Intro in, or everything off the screen on the way to the match.
	if (bLeaving)
	{
		Outro.Advance(InDeltaTime);
	}
	const float Leave = bLeaving ? IronveilUIMotion::EaseInOutSine(Outro.Alpha()) : 0.f;
	for (FIntroItem& Item : IntroItems)
	{
		UWidget* Widget = Item.Widget.Get();
		if (!Widget || (Item.Tween.IsFinished() && !bLeaving))
		{
			continue;
		}
		Item.Tween.Advance(InDeltaTime);
		const float In = IronveilUIMotion::EaseOutCubic(Item.Tween.Alpha());
		Widget->SetRenderOpacity(In * (1.f - Leave));
		Widget->SetRenderTranslation(Item.Offset * ((1.f - In) + Leave * 1.6f));
	}

	// The open panel fades in.
	for (UWidget* Panel : { ModeSelectPanel.Get(), ManualPanel.Get(), QuitPanel.Get(), SettingsFrame.Get() })
	{
		if (Panel && Panel->IsVisible() && Panel->GetRenderOpacity() < 1.f)
		{
			Panel->SetRenderOpacity(FMath::Min(Panel->GetRenderOpacity() + InDeltaTime / 0.18f, 1.f));
		}
	}

	// The event carousel: hold, fade out, swap, fade in.
	EventSeconds += InDeltaTime;
	if (PendingEvent == INDEX_NONE && EventSeconds > LobbyCarouselSeconds && LobbyEvents().Num() > 1)
	{
		PendingEvent = (EventIndex + 1) % LobbyEvents().Num();
	}
	if (PendingEvent != INDEX_NONE)
	{
		EventFade = FMath::Max(EventFade - InDeltaTime / 0.22f, 0.f);
		if (EventFade <= 0.f)
		{
			ShowEvent(PendingEvent);
			PendingEvent = INDEX_NONE;
			EventSeconds = 0.f;
		}
	}
	else if (EventFade < 1.f)
	{
		EventFade = FMath::Min(EventFade + InDeltaTime / 0.32f, 1.f);
	}
	if (EventContent)
	{
		const float Shown = IronveilUIMotion::EaseOutCubic(EventFade);
		EventContent->SetRenderOpacity(Shown);
		EventContent->SetRenderTranslation(FVector2D(-16.f * (1.f - Shown), 0.f));
		EventPicture->SetRenderOpacity(FMath::Lerp(0.35f, 1.f, Shown));
	}

	// The clocks tick once a second.
	ClockSeconds += InDeltaTime;
	if (ClockSeconds >= 1.f)
	{
		ClockSeconds = FMath::Fmod(ClockSeconds, 1.f);
		UpdateClocks();
	}

	// The note: in, hold, out.
	if (ToastSeconds > 0.f)
	{
		ToastSeconds = FMath::Max(ToastSeconds - InDeltaTime, 0.f);
		const float In = FMath::Clamp((LobbyToastSeconds - ToastSeconds) / 0.18f, 0.f, 1.f);
		const float Out = FMath::Clamp(ToastSeconds / 0.3f, 0.f, 1.f);
		Toast->SetRenderOpacity(IronveilUIMotion::EaseOutCubic(In) * Out);
		Toast->SetRenderTranslation(FVector2D(0.f, -12.f * (1.f - IronveilUIMotion::EaseOutCubic(In))));
		if (ToastSeconds <= 0.f)
		{
			Toast->SetVisibility(ESlateVisibility::Collapsed);
		}
	}

	// The hint breathes until the player has turned the hero or played an emote, then goes.
	if (Hint && !bLeaving)
	{
		HintOpacity = bHintDismissed ? FMath::Max(HintOpacity - InDeltaTime / 0.5f, 0.f) : 1.f;
		const float Breath = bHintDismissed ? 1.f : FMath::Lerp(0.7f, 1.f, IronveilUIMotion::Pulse(ScreenSeconds, 2.4f));
		bool bIntroDone = true;
		for (const FIntroItem& Item : IntroItems)
		{
			bIntroDone &= Item.Widget.Get() != Hint || Item.Tween.IsFinished();
		}
		if (bIntroDone)
		{
			Hint->SetRenderOpacity(HintOpacity * Breath);
		}
	}

	UpdateStart(InDeltaTime);
	for (UButton* Button : AllButtons)
	{
		IronveilUIStyle::UpdatePressFeedback(Button, InDeltaTime);
	}
}

FReply UMainMenuWidget::NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent)
{
	// Back (the phone's back gesture, or Escape) closes what is open, one layer at a time.
	if (InKeyEvent.GetKey() == EKeys::Escape || InKeyEvent.GetKey() == EKeys::Android_Back)
	{
		if (IsPanelOpen())
		{
			HidePanels();
			return FReply::Handled();
		}
		if (EmoteWheel->IsOpen())
		{
			EmoteWheel->Close();
			return FReply::Handled();
		}
	}
	return Super::NativeOnKeyDown(InGeometry, InKeyEvent);
}

// ---------------------------------------------------------------------------------------------------------------------
// Actions.

void UMainMenuWidget::SelectMode(EIronveilTeamMode Mode)
{
	if (IsSearching())
	{
		ShowComingSoon(ELobbyFeature::SearchLocked);
		return;
	}
	SelectedMode = Mode;
	ShowSelection();
}

void UMainMenuWidget::OpenModeSelect()
{
	if (IsSearching())
	{
		ShowComingSoon(ELobbyFeature::SearchLocked);
		return;
	}
	PendingMap = SelectedMap;
	PendingMode = SelectedMode;
	ShowModeSelectChoice();
	ShowPanel(ModeSelectPanel);
}

void UMainMenuWidget::ConfirmModeSelect()
{
	SelectedMap = PendingMap;
	SelectedMode = PendingMode;
	ShowSelection();
	HidePanels();
}

void UMainMenuWidget::OpenSettings()
{
	// The same settings as in a match, saved on the device.
	SettingsPanel->SetSettings(UIronveilUserSettings::Load(), IronveilTouchControls::ShouldShow());
	SettingsPanel->SetNote(LOCTEXT("LobbySettingsNote", "Saved on this device."));
	PendingSettings.Reset();
	ShowPanel(SettingsFrame);
}

void UMainMenuWidget::HandleStartPressed()
{
	switch (MatchView.State)
	{
	case ELobbyMatchState::Idle:
		OnStartMatchRequested.Broadcast();
		break;
	case ELobbyMatchState::Countdown:
		OnCancelMatchRequested.Broadcast();
		break;
	default:
		// Deploying: the map is on its way; there is no backing out now.
		break;
	}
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

// ---------------------------------------------------------------------------------------------------------------------
// The hero.

void UMainMenuWidget::HandleStageDrag(float DeltaX)
{
	if (ALobbyHero* LobbyHero = Hero.Get())
	{
		// Dragging right carries the side facing the camera to the right.
		LobbyHero->AddTurn(-DeltaX * LobbyDegreesPerUnit);
		EmoteWheel->Close();
		DismissHint();
	}
}

void UMainMenuWidget::HandleStageRelease(float VelocityX)
{
	if (ALobbyHero* LobbyHero = Hero.Get())
	{
		LobbyHero->ReleaseTurn(-VelocityX * LobbyDegreesPerUnit);
	}
}

void UMainMenuWidget::HandleStageTap(const FVector2D& Position, const FVector2D& Size)
{
	if (EmoteWheel->IsOpen())
	{
		EmoteWheel->Close();
		return;
	}
	const ALobbyHero* LobbyHero = Hero.Get();
	const APlayerController* Player = GetOwningPlayer();
	int32 ViewportWidth = 0;
	int32 ViewportHeight = 0;
	if (!LobbyHero || !Player || Size.X <= 0.f || Size.Y <= 0.f)
	{
		return;
	}
	Player->GetViewportSize(ViewportWidth, ViewportHeight);
	const FVector2D Pixels = Position / Size * FVector2D(ViewportWidth, ViewportHeight);
	if (LobbyHero->IsUnderScreenPoint(*Player, Pixels))
	{
		OpenEmotes(Position, Size);
	}
}

void UMainMenuWidget::OpenEmotes(const FVector2D& Position, const FVector2D& Size)
{
	const ALobbyHero* LobbyHero = Hero.Get();
	const APlayerController* Player = GetOwningPlayer();
	if (!LobbyHero || !Player || bLeaving)
	{
		return;
	}
	// The fan opens from the chest, out to the side of the hero the finger landed on.
	int32 ViewportWidth = 0;
	int32 ViewportHeight = 0;
	Player->GetViewportSize(ViewportWidth, ViewportHeight);
	FVector2D Chest;
	if (ViewportWidth <= 0 || !Player->ProjectWorldLocationToScreen(LobbyHero->GetChestLocation(), Chest, /*bPlayerViewportRelative*/ true))
	{
		return;
	}
	const FVector2D ChestLocal = Chest / FVector2D(ViewportWidth, ViewportHeight) * Size;
	const bool bOnLeft = Position.X < ChestLocal.X - 8.f;
	EmoteWheel->Open(ChestLocal, Size, bOnLeft, [LobbyHero](ELobbyEmote Emote) { return LobbyHero->CanEmote(Emote); });
}

void UMainMenuWidget::HandleEmotePicked(ELobbyEmote Emote)
{
	if (ALobbyHero* LobbyHero = Hero.Get())
	{
		// Turn to the camera to perform it.
		LobbyHero->FaceFront();
		LobbyHero->PlayEmote(Emote);
		DismissHint();
	}
}

void UMainMenuWidget::DismissHint()
{
	bHintDismissed = true;
}

// ---------------------------------------------------------------------------------------------------------------------
// Scripted checks.

void UMainMenuWidget::RunTestAction(const TArray<FString>& Args)
{
	const FString Action = Args.IsValidIndex(0) ? Args[0].ToLower() : FString();
	const FString Value = Args.IsValidIndex(1) ? Args[1].ToLower() : FString();
	ALobbyHero* LobbyHero = Hero.Get();
	if (Action == TEXT("turn") && LobbyHero)
	{
		LobbyHero->AddTurn(FCString::Atof(*Value));
		LobbyHero->ReleaseTurn(0.f);
		DismissHint();
	}
	else if (Action == TEXT("fling") && LobbyHero)
	{
		LobbyHero->ReleaseTurn(FCString::Atof(*Value));
	}
	else if (Action == TEXT("tap") && Stage)
	{
		// A tap on the hero's chest, as a finger would land.
		const APlayerController* Player = GetOwningPlayer();
		int32 Width = 0;
		int32 Height = 0;
		FVector2D Chest;
		if (Player && LobbyHero && Player->ProjectWorldLocationToScreen(LobbyHero->GetChestLocation(), Chest, true))
		{
			Player->GetViewportSize(Width, Height);
			const FVector2D Size = Stage->GetCachedGeometry().GetLocalSize();
			HandleStageTap(Chest / FVector2D(FMath::Max(Width, 1), FMath::Max(Height, 1)) * Size, Size);
		}
	}
	else if (Action == TEXT("emote"))
	{
		HandleEmotePicked(static_cast<ELobbyEmote>(FMath::Clamp(FCString::Atoi(*Value), 0, static_cast<int32>(ELobbyEmote::Count) - 1)));
		EmoteWheel->Close();
	}
	else if (Action == TEXT("start"))
	{
		HandleStartPressed();
	}
	else if (Action == TEXT("open"))
	{
		if (Value == TEXT("modes"))
		{
			OpenModeSelect();
		}
		else if (Value == TEXT("manual"))
		{
			ShowPanel(ManualPanel);
		}
		else if (Value == TEXT("settings"))
		{
			OpenSettings();
		}
		else if (Value == TEXT("quit"))
		{
			ShowPanel(QuitPanel);
		}
	}
	else if (Action == TEXT("close"))
	{
		HidePanels();
	}
	else if (Action == TEXT("soon"))
	{
		ShowComingSoon(static_cast<ELobbyFeature>(FMath::Clamp(FCString::Atoi(*Value), 0, static_cast<int32>(ELobbyFeature::SearchLocked))));
	}
	else if (Action == TEXT("mode"))
	{
		SelectMode(LobbyModes[FMath::Clamp(FCString::Atoi(*Value), 0, 2)]);
	}
}

#undef LOCTEXT_NAMESPACE

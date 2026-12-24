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
#include "Components/Spacer.h"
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
	constexpr float LobbyMargin = 48.f;
	constexpr float LobbyTop = 40.f;
	constexpr float LobbyLeftWidth = 430.f;
	constexpr float LobbyRightWidth = 440.f;
	constexpr float LobbyStartHeight = 112.f;
	constexpr float LobbyMapTileSize = 96.f;
	constexpr float LobbyMapCardTileSize = 144.f;
	constexpr float LobbyWordmarkSize = 38.f;
	const FMargin LobbyOperationsPadding(20.f, 14.f, 20.f, 20.f);

	/** The dark edges under the words, as a share of the screen's width each. */
	constexpr float LobbyEdgeShadeWidth = 0.3f;
	constexpr float LobbyEdgeShadeOpacity = 0.5f;
	/** The mode tabs while they are locked. */
	constexpr float LobbyLockedOpacity = 0.4f;
	/** The quieter words that stand straight on the daylight scene: the panels' muted grey sinks into it. */
	const FLinearColor LobbySceneTextColor = IronveilUIStyle::TextColor.CopyWithNewOpacity(0.88f);

	// Motion.
	constexpr float LobbyIntroSeconds = 0.4f;
	constexpr float LobbyNoteSeconds = 2.8f;
	/** Degrees the hero turns per unit of horizontal drag: a drag across half a phone screen is half a turn. */
	constexpr float LobbyDegreesPerUnit = 0.32f;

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
		Bar->AddChildToOverlay(IronveilLobbyStyle::MakeRule(Tree, FVector2D(Width, Height), IronveilUIStyle::RuleColor));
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

	/**
	 * A map's square tile: its picture, or for a map without one a folded map. Sets OutPicture and OutMark, so a tile can
	 * be turned to another map later.
	 */
	UWidget* LobbyMapTile(UWidgetTree* Tree, float Size, UImage*& OutPicture, UTextBlock*& OutMark)
	{
		using namespace IronveilUIStyle;
		UOverlay* Tile = LobbyPassive(Tree->ConstructWidget<UOverlay>(UOverlay::StaticClass()));
		UOverlaySlot* FillSlot = Tile->AddChildToOverlay(IronveilLobbyStyle::MakePanel(Tree, PanelRaisedColor, 0.f));
		FillSlot->SetHorizontalAlignment(HAlign_Fill);
		FillSlot->SetVerticalAlignment(VAlign_Fill);
		OutMark = MakeIcon(Tree, IronveilIcons::Map, FMath::RoundToFloat(Size * 0.4f), MutedTextColor);
		UOverlaySlot* MarkSlot = Tile->AddChildToOverlay(OutMark);
		MarkSlot->SetHorizontalAlignment(HAlign_Center);
		MarkSlot->SetVerticalAlignment(VAlign_Center);
		OutPicture = Tree->ConstructWidget<UImage>(UImage::StaticClass());
		UOverlaySlot* PictureSlot = Tile->AddChildToOverlay(OutPicture);
		PictureSlot->SetHorizontalAlignment(HAlign_Fill);
		PictureSlot->SetVerticalAlignment(VAlign_Fill);
		return IronveilLobbyStyle::Sized(Tree, Tile, FVector2D(Size));
	}

	void LobbyShowMap(const FIronveilPlayableMap* Map, float Size, UImage* Picture, UTextBlock* Mark)
	{
		UTexture2D* Texture = Map ? Cast<UTexture2D>(Map->Picture.TryLoad()) : nullptr;
		if (Texture)
		{
			FSlateBrush Brush;
			Brush.SetResourceObject(Texture);
			Brush.ImageSize = FVector2D(Size);
			// The map from above is drawn pale for reading at full size; as a small tile it sits back a little.
			Brush.TintColor = FSlateColor(FLinearColor(0.62f, 0.62f, 0.62f, 1.f));
			Picture->SetBrush(Brush);
		}
		Picture->SetVisibility(Texture ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
		Mark->SetVisibility(Texture ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	}

	/** The names every place without a map entry falls back to: a fresh project's test arena. */
	FText LobbyMapName(const FIronveilPlayableMap* Map)
	{
		return Map ? FText::FromString(Map->Name) : LOCTEXT("ArenaName", "Arena");
	}

	FText LobbyPlayersLine(const FIronveilPlayableMap* Map, EIronveilTeamMode Mode)
	{
		return Mode == EIronveilTeamMode::Coop
			? FText::Format(LOCTEXT("BotCount", "{0} {0}|plural(one=bot,other=bots)"), Map ? Map->CoopBots : 6)
			: FText::Format(LOCTEXT("PlayerCount", "{0} {0}|plural(one=player,other=players)"), Map ? Map->MatchSize : 16);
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

	// Darken the outer edges, where the words sit. The middle keeps the daylight: the hero is what this screen shows.
	const FLinearColor Shade = BackdropColor.CopyWithNewOpacity(LobbyEdgeShadeOpacity);
	for (const bool bRight : { false, true })
	{
		UImage* EdgeShade = LobbyPassive(MakeImage(WidgetTree, EIronveilUITexture::HorizontalFade, FVector2D(256.f, 4.f), Shade));
		EdgeShade->SetRenderScale(FVector2D(bRight ? -1.f : 1.f, 1.f));
		UCanvasPanelSlot* EdgeSlot = Root->AddChildToCanvas(EdgeShade);
		EdgeSlot->SetAnchors(bRight ? FAnchors(1.f - LobbyEdgeShadeWidth, 0.f, 1.f, 1.f) : FAnchors(0.f, 0.f, LobbyEdgeShadeWidth, 1.f));
		EdgeSlot->SetOffsets(FMargin(0.f));
	}

	UCanvasPanel* Content = AddSafeCanvas(WidgetTree, Root);
	Content->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	if (UWidget* SafeZone = Content->GetParent())
	{
		SafeZone->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	}

	// Top: the game and who you are on the left, the few things to open on the right.
	UWidget* Identity = LobbyPassive(MakeShaded(WidgetTree, BuildIdentity(), FVector2D(200.f, 110.f), 0.4f));
	AddToCanvas(Content, Identity, FAnchors(0.f, 0.f), FVector2D(0.f, 0.f), FVector2D(LobbyMargin, LobbyTop));
	AddIntro(Identity, 0.f, FVector2D(-24.f, 0.f));
	UWidget* Tools = BuildTools();
	AddToCanvas(Content, Tools, FAnchors(1.f, 0.f), FVector2D(1.f, 0.f), FVector2D(-LobbyMargin + 20.f, LobbyTop - 16.f));
	AddIntro(Tools, 0.05f, FVector2D(24.f, 0.f));

	// Bottom left: the day's operations. Bottom right: the match, and Start under it.
	// The operations stand on a plate as dark as the map's: the road's white line runs under them.
	UWidget* Operations = LobbyPassive(MakeStrip(WidgetTree, BuildDailyOperations(), LobbyOperationsPadding, PanelColor.A));
	AddToCanvas(Content, Operations, FAnchors(0.f, 1.f), FVector2D(0.f, 1.f), FVector2D(LobbyMargin, -LobbyMargin));
	AddIntro(Operations, 0.1f, FVector2D(-24.f, 0.f));
	UVerticalBox* Match = LobbyLayout<UVerticalBox>(WidgetTree);
	LobbyAddColumn(Match, BuildMatchCard());
	LobbyAddColumn(Match, BuildStart(), FMargin(0.f, 16.f, 0.f, 0.f));
	UWidget* MatchColumn = IronveilLobbyStyle::Sized(WidgetTree, Match, FVector2D(LobbyRightWidth, 0.f));
	MatchColumn->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	AddToCanvas(Content, MatchColumn, FAnchors(1.f, 1.f), FVector2D(1.f, 1.f), FVector2D(-LobbyMargin, -LobbyMargin));
	AddIntro(MatchColumn, 0.12f, FVector2D(24.f, 0.f));

	// Under the hero's feet: how to handle them.
	Hint = BuildHint();
	AddToCanvas(Content, Hint, FAnchors(0.5f, 1.f), FVector2D(0.5f, 1.f), FVector2D(0.f, -LobbyMargin));
	AddIntro(Hint, 0.5f, FVector2D(0.f, 12.f));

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
	for (UWidget* Panel : { ModeSelectPanel.Get(), ManualPanel.Get(), QuitPanel.Get(), static_cast<UWidget*>(SettingsPanel.Get()) })
	{
		AddToCanvas(Panels, Panel, FAnchors(0.5f), FVector2D(0.5f), FVector2D::ZeroVector);
		Panel->SetVisibility(ESlateVisibility::Collapsed);
	}
	Note = BuildNote();
	AddToCanvas(Panels, Note, FAnchors(0.5f, 0.f), FVector2D(0.5f, 0.f), FVector2D(0.f, LobbyTop));
	Note->SetVisibility(ESlateVisibility::Collapsed);
}

UWidget* UMainMenuWidget::BuildIdentity()
{
	using namespace IronveilUIStyle;

	UVerticalBox* Column = LobbyPassive(WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass()));
	// The mark's first letter carries its own room on the left; taken off, it stands on the level box's edge.
	UTextBlock* Wordmark = MakeWordmark(WidgetTree, LobbyWordmarkSize);
	ApplyHudEdge(Wordmark);
	LobbyAddColumn(Column, Wordmark, FMargin(-46.f, 0.f, 0.f, 0.f));

	// The level in its own box, the name and the way to the next level beside it.
	const FIronveilLevel Level = IronveilRewards::GetLevel(Profile->TotalXP);
	UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	UBorder* LevelChip = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
	LevelChip->SetBrush(MakeFrameBrush(TextColor));
	LevelChip->SetPadding(FMargin(0.f));
	LevelChip->SetHorizontalAlignment(HAlign_Center);
	LevelChip->SetVerticalAlignment(VAlign_Center);
	LevelChip->SetContent(LobbyText(WidgetTree, FText::AsNumber(Level.Level), ETextStyle::NumberSmall, 22.f, TextColor));
	LobbyAddRow(Row, IronveilLobbyStyle::Sized(WidgetTree, LevelChip, FVector2D(56.f)));
	UVerticalBox* Words = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	PlayerNameText = MakeHudText(WidgetTree, LOCTEXT("DefaultName", "Operator"), ETextStyle::Heading);
	LobbyAddColumn(Words, PlayerNameText);
	UHorizontalBox* ExperienceRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	LobbyAddRow(ExperienceRow, LobbyBar(WidgetTree, 150.f, 3.f, static_cast<float>(Level.XPInto) / Level.XPToNext, AccentColor));
	// It lies on the clouds: full white, and a firmer cut than a caption's.
	UTextBlock* ExperienceText = MakeHudText(WidgetTree, FText::Format(LOCTEXT("Experience", "{0} / {1} XP"), FText::AsNumber(Level.XPInto), FText::AsNumber(Level.XPToNext)),
		ETextStyle::Caption, TextColor);
	ExperienceText->SetFont(UIronveilUIResources::GetFont(EIronveilFont::NarrowSemiBold, ExperienceText->GetFont().Size));
	ApplyHudEdge(ExperienceText);
	LobbyAddRow(ExperienceRow, ExperienceText, FMargin(12.f, 0.f, 0.f, 0.f));
	LobbyAddColumn(Words, ExperienceRow, FMargin(0.f, 4.f, 0.f, 0.f));
	LobbyAddRow(Row, Words, FMargin(14.f, 0.f, 0.f, 0.f));
	LobbyAddColumn(Column, Row, FMargin(0.f, 26.f, 0.f, 0.f));

	// The Iron earned so far, as the results count it.
	UHorizontalBox* IronRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	UTextBlock* IronIcon = MakeHudIcon(WidgetTree, IronveilIcons::Iron, 24.f, TextColor);
	IronIcon->SetJustification(ETextJustify::Center);
	LobbyAddRow(IronRow, IronveilLobbyStyle::Sized(WidgetTree, IronIcon, FVector2D(56.f, 0.f)));
	LobbyAddRow(IronRow, MakeHudText(WidgetTree, FText::AsNumber(Profile->Iron), ETextStyle::NumberSmall), FMargin(14.f, 0.f, 0.f, 0.f));
	LobbyAddRow(IronRow, MakeHudText(WidgetTree, LOCTEXT("Iron", "Iron"), ETextStyle::Label, LobbySceneTextColor), FMargin(8.f, 0.f, 0.f, 0.f));
	LobbyAddColumn(Column, IronRow, FMargin(0.f, 14.f, 0.f, 0.f));
	return Column;
}

UWidget* UMainMenuWidget::BuildTools()
{
	UHorizontalBox* Row = LobbyLayout<UHorizontalBox>(WidgetTree);
	auto AddButton = [this, Row](TCHAR Icon, TFunction<void()> Action)
	{
		UButton* Button = IronveilLobbyStyle::MakeIconButton(WidgetTree, Icon);
		OnClick(Button, MoveTemp(Action));
		LobbyAddRow(Row, Button);
	};
	AddButton(IronveilIcons::Manual, [this] { ShowPanel(ManualPanel); });
	AddButton(IronveilIcons::Settings, [this] { OpenSettings(); });
	// Phones leave an app from the system, so only computers get a quit button.
	if (!PLATFORM_ANDROID && !PLATFORM_IOS)
	{
		AddButton(IronveilIcons::Power, [this] { ShowPanel(QuitPanel); });
	}
	return Row;
}

UWidget* UMainMenuWidget::BuildDailyOperations()
{
	using namespace IronveilUIStyle;

	UVerticalBox* Column = LobbyPassive(WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass()));
	UHorizontalBox* Header = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	LobbyAddRow(Header, MakeHudText(WidgetTree, LOCTEXT("Operations", "Daily Operations"), ETextStyle::Heading), FMargin(0.f), true);
	OperationsResetText = MakeHudText(WidgetTree, FText::GetEmpty(), ETextStyle::Caption, LobbySceneTextColor);
	LobbyAddRow(Header, OperationsResetText);
	LobbyAddColumn(Column, Header);

	// The same operations, counts and rewards the results pay out (IronveilRewards), from the saved profile. One still to do
	// is a line of words over a thin bar the card's full width; one that is done steps back and needs no bar.
	const TConstArrayView<FIronveilDailyOperation> Operations = IronveilRewards::GetDailyOperations();
	for (int32 Index = 0; Index < Operations.Num(); ++Index)
	{
		const FIronveilDailyOperation& Operation = Operations[Index];
		const int32 Count = FMath::Min(IronveilRewards::GetDailyCount(Profile->Daily, Operation.Metric), Operation.Goal);
		const bool bDone = (Profile->Daily.Completed & (1 << Index)) != 0;
		UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
		LobbyAddRow(Row, MakeHudText(WidgetTree, Operation.Title, ETextStyle::Label, TextColor), FMargin(0.f), true);
		if (bDone)
		{
			LobbyAddRow(Row, MakeHudIcon(WidgetTree, IronveilIcons::Check, 18.f, AccentColor));
		}
		else
		{
			// Of what, the title says already ("Survive for 10 minutes").
			LobbyAddRow(Row, MakeHudText(WidgetTree, FText::Format(LOCTEXT("MissionProgress", "{0} / {1}"), Count, Operation.Goal), ETextStyle::Caption, LobbySceneTextColor),
				FMargin(14.f, 0.f, 0.f, 0.f));
			LobbyAddRow(Row, MakeHudText(WidgetTree, FText::Format(LOCTEXT("MissionReward", "+{0} XP"), Operation.XP), ETextStyle::Caption), FMargin(14.f, 0.f, 0.f, 0.f));
		}
		LobbyAddColumn(Column, Row, FMargin(0.f, 18.f, 0.f, bDone ? 0.f : 7.f));
		if (bDone)
		{
			Row->SetRenderOpacity(0.5f);
		}
		else
		{
			LobbyAddColumn(Column, LobbyBar(WidgetTree, LobbyLeftWidth, 3.f, static_cast<float>(Count) / Operation.Goal, AccentColor));
		}
	}
	return IronveilLobbyStyle::Sized(WidgetTree, Column, FVector2D(LobbyLeftWidth, 0.f));
}

UWidget* UMainMenuWidget::BuildMatchCard()
{
	using namespace IronveilUIStyle;

	UVerticalBox* Column = LobbyLayout<UVerticalBox>(WidgetTree);

	// The map, as one wide button to the full list.
	UHorizontalBox* Face = LobbyPassive(WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass()));
	UImage* Picture = nullptr;
	UTextBlock* TileMark = nullptr;
	LobbyAddRow(Face, LobbyMapTile(WidgetTree, LobbyMapTileSize, Picture, TileMark));
	MapPicture = Picture;
	MapMark = TileMark;
	UVerticalBox* Words = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	MapNameText = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Title);
	LobbyAddColumn(Words, MapNameText);
	MapFactsText = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Label, MutedTextColor);
	LobbyAddColumn(Words, MapFactsText);
	LobbyAddRow(Face, Words, FMargin(18.f, 0.f, 0.f, 0.f), true);
	MapNextMark = MakeIcon(WidgetTree, IronveilIcons::Next, 26.f, MutedTextColor);
	LobbyAddRow(Face, MapNextMark, FMargin(8.f, 0.f, 14.f, 0.f));
	UButton* MapButton = IronveilLobbyStyle::MakeFlatButton(WidgetTree, Face, PanelColor, 0.1f);
	OnClick(MapButton, [this] { OpenModeSelect(); });
	LobbyAddColumn(Column, MapButton);

	// The modes, side by side: the chosen one bright and underlined.
	UHorizontalBox* Modes = LobbyLayout<UHorizontalBox>(WidgetTree);
	for (const EIronveilTeamMode Mode : LobbyModes)
	{
		UOverlay* Chip = LobbyPassive(WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass()));
		UTextBlock* Label = MakeHudText(WidgetTree, LobbyModeName(Mode), ETextStyle::Button, LobbySceneTextColor);
		UOverlaySlot* LabelSlot = Chip->AddChildToOverlay(Label);
		LabelSlot->SetHorizontalAlignment(HAlign_Center);
		LabelSlot->SetVerticalAlignment(VAlign_Center);
		UBorder* Mark = IronveilLobbyStyle::MakeRule(WidgetTree, FVector2D(0.f, 3.f), TextColor);
		UOverlaySlot* MarkSlot = Chip->AddChildToOverlay(Mark);
		MarkSlot->SetHorizontalAlignment(HAlign_Fill);
		MarkSlot->SetVerticalAlignment(VAlign_Bottom);
		UButton* Button = IronveilLobbyStyle::MakeFlatButton(WidgetTree, IronveilLobbyStyle::Sized(WidgetTree, Chip, FVector2D(0.f, MinTouchTarget)), FLinearColor::Transparent, 0.f);
		OnClick(Button, [this, Mode] { SelectMode(Mode); });
		ModeChipLabels.Add(Label);
		ModeChipMarks.Add(Mark);
		LobbyAddRow(Modes, Button, FMargin(0.f), true);
	}
	UOverlay* ShadedModes = MakeShaded(WidgetTree, Modes, FVector2D(130.f, 50.f), 0.5f);
	ShadedModes->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	CastChecked<UOverlaySlot>(Modes->Slot)->SetHorizontalAlignment(HAlign_Fill);
	LobbyAddColumn(Column, ShadedModes, FMargin(0.f, 10.f, 0.f, 0.f));
	ModeStrip = Modes;
	return Column;
}

UWidget* UMainMenuWidget::BuildStart()
{
	using namespace IronveilUIStyle;

	// The button's three faces: ready, counting down, deploying.
	UOverlay* Face = LobbyPassive(WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass()));

	auto NoShadow = [](UTextBlock* Text)
	{
		Text->SetShadowColorAndOpacity(FLinearColor::Transparent);
		return Text;
	};
	UHorizontalBox* Idle = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	LobbyAddRow(Idle, NoShadow(LobbyText(WidgetTree, LOCTEXT("Start", "Start"), ETextStyle::Display, 44.f, OnAccentColor)), FMargin(28.f, 0.f, 0.f, 0.f), true);
	LobbyAddRow(Idle, NoShadow(MakeIcon(WidgetTree, IronveilIcons::Play, 44.f, OnAccentColor)), FMargin(0.f, 0.f, 24.f, 0.f));
	StartIdleContent = Idle;

	UHorizontalBox* Countdown = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	CountdownText = LobbyText(WidgetTree, FText::GetEmpty(), ETextStyle::Number, 58.f, TextColor);
	CountdownText->SetRenderTransformPivot(FVector2D(0.5f));
	CountdownText->SetJustification(ETextJustify::Center);
	LobbyAddRow(Countdown, IronveilLobbyStyle::Sized(WidgetTree, CountdownText, FVector2D(84.f, 0.f)), FMargin(12.f, 0.f, 0.f, 0.f));
	UVerticalBox* CountdownWords = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	LobbyAddColumn(CountdownWords, MakeText(WidgetTree, LOCTEXT("MatchStarting", "Match starting"), ETextStyle::Caption, MutedTextColor));
	CountdownPlayersText = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Heading);
	LobbyAddColumn(CountdownWords, CountdownPlayersText);
	LobbyAddRow(Countdown, CountdownWords, FMargin(10.f, 0.f, 0.f, 0.f), true);
	// Outlined with a cross, so it reads as the way out and not as one more line of the countdown.
	UBorder* CancelFrame = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
	CancelFrame->SetBrush(MakeFrameBrush(TextColor));
	CancelFrame->SetPadding(FMargin(14.f, 12.f, 18.f, 12.f));
	UHorizontalBox* CancelRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	LobbyAddRow(CancelRow, MakeIcon(WidgetTree, IronveilIcons::Close, 18.f, TextColor), FMargin(0.f, 0.f, 8.f, 0.f));
	LobbyAddRow(CancelRow, MakeText(WidgetTree, LOCTEXT("Cancel", "Cancel"), ETextStyle::Button));
	CancelFrame->SetContent(CancelRow);
	LobbyAddRow(Countdown, CancelFrame, FMargin(0.f, 0.f, 20.f, 0.f));
	StartCountdownContent = Countdown;

	UVerticalBox* Deploy = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	LobbyAddColumn(Deploy, MakeText(WidgetTree, LOCTEXT("Deploying", "Deploying"), ETextStyle::Title));
	DeployDetailText = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Label, MutedTextColor);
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
	// The countdown's (or the load's) progress along the bottom edge, stretched by its scale so it never lays out again.
	StartProgress = IronveilLobbyStyle::MakeRule(WidgetTree, FVector2D(LobbyRightWidth, 4.f), AccentColor);
	StartProgress->SetRenderTransformPivot(FVector2D(0.f, 0.5f));
	UOverlaySlot* ProgressSlot = Face->AddChildToOverlay(StartProgress);
	ProgressSlot->SetHorizontalAlignment(HAlign_Left);
	ProgressSlot->SetVerticalAlignment(VAlign_Bottom);

	StartButton = IronveilLobbyStyle::MakeFlatButton(WidgetTree, IronveilLobbyStyle::Sized(WidgetTree, Face, FVector2D(LobbyRightWidth, LobbyStartHeight)), AccentColor, 0.f);
	StartIdleStyle = StartButton->GetStyle();
	StartIdleStyle.SetPressed(MakeRoundedBrush(AccentPressedColor, SmallCornerRadius));
	StartButton->SetStyle(StartIdleStyle);
	StartBusyStyle = StartIdleStyle;
	StartBusyStyle.SetNormal(MakeRoundedBrush(PanelColor, SmallCornerRadius, Lighten(PanelColor, 0.14f), 1.f));
	StartBusyStyle.SetHovered(MakeRoundedBrush(Lighten(PanelColor, 0.05f), SmallCornerRadius, Lighten(PanelColor, 0.22f), 1.f));
	StartBusyStyle.SetPressed(MakeRoundedBrush(Lighten(PanelColor, 0.1f), SmallCornerRadius, Lighten(PanelColor, 0.28f), 1.f));
	OnClick(StartButton, [this] { HandleStartPressed(); });
	return StartButton;
}

UWidget* UMainMenuWidget::BuildHint()
{
	using namespace IronveilUIStyle;

	UHorizontalBox* Row = LobbyPassive(WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass()));
	LobbyAddRow(Row, MakeHudIcon(WidgetTree, IronveilIcons::Turntable, 24.f));
	LobbyAddRow(Row, MakeHudText(WidgetTree, LOCTEXT("Hint", "Drag to turn, tap for emotes"), ETextStyle::Label), FMargin(10.f, 0.f, 0.f, 0.f));
	return LobbyPassive(MakeShaded(WidgetTree, Row, FVector2D(110.f, 26.f), 0.6f));
}

UWidget* UMainMenuWidget::BuildNote()
{
	using namespace IronveilUIStyle;

	NoteText = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Label);
	UBorder* Card = IronveilLobbyStyle::MakePanel(WidgetTree, PanelColor, 0.14f);
	Card->SetPadding(FMargin(24.f, 14.f, 24.f, 14.f));
	Card->SetContent(NoteText);
	return LobbyPassive(Card);
}

UBorder* UMainMenuWidget::MakeDialog(UWidget* Content)
{
	// Nearly solid: a dialog is read, not looked through.
	UBorder* Panel = IronveilLobbyStyle::MakePanel(WidgetTree, IronveilUIStyle::BackdropColor.CopyWithNewOpacity(0.96f), 0.14f);
	Panel->SetPadding(FMargin(40.f, 32.f, 40.f, 36.f));
	Panel->SetContent(Content);
	return Panel;
}

UWidget* UMainMenuWidget::MakeDialogHeader(const FText& Title)
{
	UHorizontalBox* Header = LobbyLayout<UHorizontalBox>(WidgetTree);
	LobbyAddRow(Header, LobbyPassive(IronveilUIStyle::MakeText(WidgetTree, Title, IronveilUIStyle::ETextStyle::Title)), FMargin(0.f), true);
	UButton* Close = IronveilLobbyStyle::MakeIconButton(WidgetTree, IronveilIcons::Close);
	OnClick(Close, [this] { HidePanels(); });
	// The cross lines up with the panel's edge; its hit area reaches past it.
	LobbyAddRow(Header, Close, FMargin(0.f, -12.f, -20.f, -12.f));
	return Header;
}

UWidget* UMainMenuWidget::BuildModeSelect()
{
	using namespace IronveilUIStyle;
	const UIronveilSettings* Settings = GetDefault<UIronveilSettings>();

	UVerticalBox* Column = LobbyLayout<UVerticalBox>(WidgetTree);
	LobbyAddColumn(Column, MakeDialogHeader(LOCTEXT("SelectMode", "Map and Mode")));

	UHorizontalBox* Body = LobbyLayout<UHorizontalBox>(WidgetTree);

	// The maps.
	UVerticalBox* Maps = LobbyLayout<UVerticalBox>(WidgetTree);
	for (int32 Index = 0; Index < FMath::Max(Settings->PlayableMaps.Num(), 1); ++Index)
	{
		const FIronveilPlayableMap* Map = Settings->PlayableMaps.IsValidIndex(Index) ? &Settings->PlayableMaps[Index] : nullptr;
		UHorizontalBox* Face = LobbyPassive(WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass()));
		UImage* Picture = nullptr;
		UTextBlock* TileMark = nullptr;
		LobbyAddRow(Face, LobbyMapTile(WidgetTree, LobbyMapCardTileSize, Picture, TileMark));
		LobbyShowMap(Map, LobbyMapCardTileSize, Picture, TileMark);
		UVerticalBox* Words = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
		LobbyAddColumn(Words, MakeText(WidgetTree, LobbyMapName(Map), ETextStyle::Heading));
		UTextBlock* Description = LobbyText(WidgetTree, Map ? FText::FromString(Map->Description) : FText::GetEmpty(), ETextStyle::Body, 18.f, MutedTextColor);
		Description->SetAutoWrapText(true);
		LobbyAddColumn(Words, Description, FMargin(0.f, 2.f, 0.f, 0.f));
		LobbyAddRow(Face, Words, FMargin(18.f, 6.f, 12.f, 6.f), true);
		UButton* Card = IronveilLobbyStyle::MakeFlatButton(WidgetTree, LobbyAtLeast(WidgetTree, Face, 560.f, LobbyMapCardTileSize), PanelRaisedColor.CopyWithNewOpacity(0.35f), 0.f, FMargin(2.f));
		OnClick(Card, [this, Index] { PendingMap = Index; ShowModeSelectChoice(); });
		MapCards.Add(Card);
		LobbyAddColumn(Maps, Card, FMargin(0.f, Index > 0 ? 10.f : 0.f, 0.f, 0.f));
	}
	CardOpenStyle = MapCards[0]->GetStyle();
	CardChosenStyle = CardOpenStyle;
	const FLinearColor ChosenFill = PanelRaisedColor;
	CardChosenStyle.SetNormal(MakeRoundedBrush(ChosenFill, SmallCornerRadius, AccentColor.CopyWithNewOpacity(ChosenFill.A), 2.f));
	CardChosenStyle.SetHovered(MakeRoundedBrush(Lighten(ChosenFill, 0.05f), SmallCornerRadius, AccentColor.CopyWithNewOpacity(ChosenFill.A), 2.f));
	CardChosenStyle.SetPressed(MakeRoundedBrush(Lighten(ChosenFill, 0.1f), SmallCornerRadius, AccentColor.CopyWithNewOpacity(ChosenFill.A), 2.f));
	LobbyAddRow(Body, Maps)->SetVerticalAlignment(VAlign_Top);

	// The modes, and under them the way back.
	UVerticalBox* ModeList = LobbyLayout<UVerticalBox>(WidgetTree);
	for (const EIronveilTeamMode Mode : LobbyModes)
	{
		UVerticalBox* Words = LobbyPassive(WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass()));
		UHorizontalBox* Top = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
		LobbyAddRow(Top, MakeText(WidgetTree, LobbyModeName(Mode), ETextStyle::Heading), FMargin(0.f), true);
		UTextBlock* Players = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Label, MutedTextColor);
		ModeRowPlayers.Add(Players);
		LobbyAddRow(Top, Players);
		LobbyAddColumn(Words, Top);
		UTextBlock* ModeWords = LobbyText(WidgetTree, LobbyModeDescription(Mode), ETextStyle::Body, 18.f, MutedTextColor);
		ModeWords->SetAutoWrapText(true);
		LobbyAddColumn(Words, ModeWords, FMargin(0.f, 2.f, 0.f, 0.f));
		// The room round the words is the content's own: the map cards' style, shared with these rows, has next to none.
		UOverlay* Roomy = LobbyPassive(WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass()));
		UOverlaySlot* WordsSlot = Roomy->AddChildToOverlay(Words);
		WordsSlot->SetPadding(FMargin(20.f, 12.f, 20.f, 14.f));
		WordsSlot->SetHorizontalAlignment(HAlign_Fill);
		UButton* Row = IronveilLobbyStyle::MakeFlatButton(WidgetTree, Roomy, PanelRaisedColor.CopyWithNewOpacity(0.35f), 0.f, FMargin(2.f));
		OnClick(Row, [this, Mode] { PendingMode = Mode; ShowModeSelectChoice(); });
		ModeRows.Add(Row);
		LobbyAddColumn(ModeList, Row, FMargin(0.f, ModeRows.Num() > 1 ? 10.f : 0.f, 0.f, 0.f));
	}
	LobbyAddColumn(ModeList, WidgetTree->ConstructWidget<USpacer>(USpacer::StaticClass()))->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	UHorizontalBox* Footer = LobbyLayout<UHorizontalBox>(WidgetTree);
	UButton* Back = MakeButton(WidgetTree, LOCTEXT("Back", "Back"), EButtonStyle::Secondary, 0, 180.f);
	OnClick(Back, [this] { HidePanels(); });
	LobbyAddRow(Footer, Back, FMargin(0.f), true);
	UButton* Confirm = MakeButton(WidgetTree, LOCTEXT("Confirm", "Confirm"), EButtonStyle::Primary, 0, 240.f);
	OnClick(Confirm, [this] { ConfirmModeSelect(); });
	LobbyAddRow(Footer, Confirm, FMargin(12.f, 0.f, 0.f, 0.f), true);
	LobbyAddColumn(ModeList, Footer, FMargin(0.f, 24.f, 0.f, 0.f));
	LobbyAddRow(Body, IronveilLobbyStyle::Sized(WidgetTree, ModeList, FVector2D(520.f, 0.f)), FMargin(28.f, 0.f, 0.f, 0.f))->SetVerticalAlignment(VAlign_Fill);
	LobbyAddColumn(Column, Body, FMargin(0.f, 24.f, 0.f, 0.f));
	return MakeDialog(Column);
}

UWidget* UMainMenuWidget::BuildManual()
{
	using namespace IronveilUIStyle;

	UVerticalBox* Column = LobbyLayout<UVerticalBox>(WidgetTree);
	LobbyAddColumn(Column, MakeDialogHeader(LOCTEXT("ManualTitle", "Field Manual")));

	// One subject to a tile: its pictogram as the HUD draws it, its name, and what to do.
	struct FManualTile
	{
		TCHAR Glyph;
		FText Name;
		FText Words;
	};
	const bool bTouch = IronveilTouchControls::ShouldShow();
	const FManualTile Tiles[] = {
		{ IronveilIcons::Sprint, LOCTEXT("ManualMove", "Move"), bTouch
			? LOCTEXT("ManualMoveTouch", "Use the stick on the left. Push it past its top to lock a sprint.")
			: LOCTEXT("ManualMoveKeys", "WASD to move, Shift to sprint, Space to jump. C crouches, X lies down.") },
		{ IronveilIcons::Fire, LOCTEXT("ManualShoot", "Shoot"), bTouch
			? LOCTEXT("ManualShootTouch", "Drag on the right to look. Hold Fire and drag to aim while you shoot.")
			: LOCTEXT("ManualShootKeys", "The left button fires, the right one aims. Z zooms, R reloads.") },
		{ IronveilIcons::Swap, LOCTEXT("ManualWeapons", "Weapons"), bTouch
			? LOCTEXT("ManualWeaponsTouch", "Tap a weapon to draw it. Tap it again to put it away.")
			: LOCTEXT("ManualWeaponsKeys", "1 and 2 draw your weapons or put them away. H heals.") },
		{ IronveilIcons::Grenade, LOCTEXT("ManualGrenades", "Grenades"), bTouch
			? LOCTEXT("ManualGrenadesTouch", "Hold the grenade to aim the throw. Let go to throw it.")
			: LOCTEXT("ManualGrenadesKeys", "Hold G to aim the throw. Let go to throw it.") },
		{ IronveilIcons::PickUp, LOCTEXT("ManualLoot", "Loot"), bTouch
			? LOCTEXT("ManualLootTouch", "Walk over loot to pick it up. Tap a weapon in the list to swap it for yours.")
			: LOCTEXT("ManualLootKeys", "Walk over items to pick them up, or press E.") },
		{ IronveilIcons::Backpack, LOCTEXT("ManualBag", "Backpack and Map"), bTouch
			? LOCTEXT("ManualBagTouch", "The backpack button shows what you carry. Tap the minimap for the full map.")
			: LOCTEXT("ManualBagKeys", "I opens the backpack, M the full map. Tab shows the scoreboard, Esc the menu.") },
	};
	constexpr float ManualTileWidth = 480.f;
	constexpr float ManualTileGap = 40.f;
	UHorizontalBox* Line = nullptr;
	for (int32 Index = 0; Index < UE_ARRAY_COUNT(Tiles); ++Index)
	{
		if (Index % 2 == 0)
		{
			Line = LobbyLayout<UHorizontalBox>(WidgetTree);
			LobbyAddColumn(Column, Line, FMargin(0.f, Index == 0 ? 28.f : 26.f, 0.f, 0.f));
		}
		UHorizontalBox* Tile = LobbyPassive(WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass()));
		LobbyAddRow(Tile, MakeIcon(WidgetTree, Tiles[Index].Glyph, 34.f), FMargin(0.f, 4.f, 22.f, 0.f))->SetVerticalAlignment(VAlign_Top);
		UVerticalBox* Words = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
		LobbyAddColumn(Words, MakeText(WidgetTree, Tiles[Index].Name, ETextStyle::Heading));
		UTextBlock* Body = MakeText(WidgetTree, Tiles[Index].Words, ETextStyle::Body, MutedTextColor);
		Body->SetAutoWrapText(true);
		LobbyAddColumn(Words, Body, FMargin(0.f, 3.f, 0.f, 0.f));
		LobbyAddRow(Tile, Words, FMargin(0.f), true)->SetVerticalAlignment(VAlign_Top);
		LobbyAddRow(Line, IronveilLobbyStyle::Sized(WidgetTree, Tile, FVector2D(ManualTileWidth, 0.f)), FMargin(0.f, 0.f, Index % 2 == 0 ? ManualTileGap : 0.f, 0.f))->SetVerticalAlignment(VAlign_Top);
	}
	UButton* Done = MakeButton(WidgetTree, LOCTEXT("Understood", "Understood"), EButtonStyle::Primary, 0, 240.f);
	OnClick(Done, [this] { HidePanels(); });
	LobbyAddColumn(Column, Done, FMargin(0.f, 36.f, 0.f, 0.f))->SetHorizontalAlignment(HAlign_Right);

	return MakeDialog(IronveilLobbyStyle::Sized(WidgetTree, Column, FVector2D(ManualTileWidth * 2.f + ManualTileGap, 0.f)));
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

	return MakeDialog(IronveilLobbyStyle::Sized(WidgetTree, Column, FVector2D(600.f, 0.f)));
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
	if (MapPicture)
	{
		LobbyShowMap(Map, LobbyMapTileSize, MapPicture, MapMark);
		MapNameText->SetText(LobbyMapName(Map));
		MapFactsText->SetText(LobbyPlayersLine(Map, SelectedMode));
	}
	for (int32 Index = 0; Index < ModeChipLabels.Num(); ++Index)
	{
		const bool bChosen = LobbyModes[Index] == SelectedMode;
		ModeChipLabels[Index]->SetColorAndOpacity(FSlateColor(bChosen ? TextColor : LobbySceneTextColor));
		// The others keep a hairline, so the three read as one row.
		if (UBorder* Mark = Cast<UBorder>(ModeChipMarks[Index]))
		{
			Mark->SetBrushColor(bChosen ? TextColor : RuleColor);
		}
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
		ModeRowPlayers[Index]->SetText(LobbyPlayersLine(Map, Mode));
	}
}

void UMainMenuWidget::UpdateClocks()
{
	// The daily reset is midnight on this device's clock.
	const FDateTime Now = FDateTime::Now();
	if (OperationsResetText)
	{
		OperationsResetText->SetText(FText::Format(LOCTEXT("OperationsReset", "Resets in {0}"), LobbyTimeLeft((Now.GetDate() + FTimespan::FromDays(1.0)) - Now)));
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
		ModeStrip->SetRenderOpacity(bBusy ? LobbyLockedOpacity : 1.f);
		// The map is settled now: nothing opens from its card, so nothing may say it does.
		MapNextMark->SetVisibility(bBusy ? ESlateVisibility::Hidden : ESlateVisibility::HitTestInvisible);
	}

	const UIronveilSettings* Settings = GetDefault<UIronveilSettings>();
	const FText MapName = LobbyMapName(Settings->PlayableMaps.IsValidIndex(SelectedMap) ? &Settings->PlayableMaps[SelectedMap] : nullptr);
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
		break;
	}
	case ELobbyMatchState::Deploying:
	case ELobbyMatchState::Leaving:
	{
		const int32 Percent = FMath::RoundToInt(100.f * (State == ELobbyMatchState::Leaving ? 1.f : MatchView.LoadProgress));
		DeployDetailText->SetText(FText::Format(LOCTEXT("DeployDetail", "Loading {0}, {1}%"), MapName, Percent));
		Progress = State == ELobbyMatchState::Leaving ? 1.f : MatchView.LoadProgress;
		break;
	}
	default:
		ShownCountdown = INDEX_NONE;
		break;
	}
	StartProgress->SetRenderScale(FVector2D(FMath::Clamp(Progress, 0.f, 1.f), 1.f));

	// The number pops as it changes.
	CountdownPop = FMath::Max(CountdownPop - DeltaSeconds * 4.f, 0.f);
	CountdownText->SetRenderScale(FVector2D(1.f + 0.2f * IronveilUIMotion::EaseOutCubic(CountdownPop)));
}

void UMainMenuWidget::ShowNote(const FText& Text)
{
	NoteText->SetText(Text);
	NoteSeconds = LobbyNoteSeconds;
	Note->SetVisibility(ESlateVisibility::HitTestInvisible);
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
	SettingsPanel->Leave();
	for (UWidget* Panel : { ModeSelectPanel.Get(), ManualPanel.Get(), QuitPanel.Get(), static_cast<UWidget*>(SettingsPanel.Get()) })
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
	for (UWidget* Panel : { ModeSelectPanel.Get(), ManualPanel.Get(), QuitPanel.Get(), static_cast<UWidget*>(SettingsPanel.Get()) })
	{
		if (Panel && Panel->IsVisible() && Panel->GetRenderOpacity() < 1.f)
		{
			const float Shown = FMath::Min(Panel->GetRenderOpacity() + InDeltaTime / 0.2f, 1.f);
			Panel->SetRenderOpacity(Shown);
			Panel->SetRenderTranslation(FVector2D(0.f, 24.f * (1.f - IronveilUIMotion::EaseOutCubic(Shown))));
		}
	}

	// The clocks tick once a second.
	ClockSeconds += InDeltaTime;
	if (ClockSeconds >= 1.f)
	{
		ClockSeconds = FMath::Fmod(ClockSeconds, 1.f);
		UpdateClocks();
	}

	// The note: in, hold, out.
	if (NoteSeconds > 0.f)
	{
		NoteSeconds = FMath::Max(NoteSeconds - InDeltaTime, 0.f);
		const float In = FMath::Clamp((LobbyNoteSeconds - NoteSeconds) / 0.18f, 0.f, 1.f);
		const float Out = FMath::Clamp(NoteSeconds / 0.3f, 0.f, 1.f);
		Note->SetRenderOpacity(IronveilUIMotion::EaseOutCubic(In) * Out);
		Note->SetRenderTranslation(FVector2D(0.f, -12.f * (1.f - IronveilUIMotion::EaseOutCubic(In))));
		if (NoteSeconds <= 0.f)
		{
			Note->SetVisibility(ESlateVisibility::Collapsed);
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
			// Under a dialog the hero cannot be turned, and the words would show round the dialog's edge.
			Hint->SetRenderOpacity(IsPanelOpen() ? 0.f : HintOpacity * Breath);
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
		ShowNote(LOCTEXT("SearchLockedLine", "Cancel the countdown to change the map or the mode"));
		return;
	}
	SelectedMode = Mode;
	ShowSelection();
}

void UMainMenuWidget::OpenModeSelect()
{
	if (IsSearching())
	{
		ShowNote(LOCTEXT("SearchLockedLine", "Cancel the countdown to change the map or the mode"));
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
	ShowPanel(SettingsPanel);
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
	else if (Action == TEXT("page"))
	{
		SettingsPanel->ShowPage(static_cast<USettingsPanelWidget::EPage>(FMath::Clamp(FCString::Atoi(*Value), 0, static_cast<int32>(USettingsPanelWidget::EPage::Count) - 1)));
	}
	else if (Action == TEXT("layout"))
	{
		SettingsPanel->OpenLayoutEditor();
	}
	else if (Action == TEXT("close"))
	{
		HidePanels();
	}
	else if (Action == TEXT("soon"))
	{
		ShowNote(LOCTEXT("TestNote", "Cancel the countdown to change the map or the mode"));
	}
	else if (Action == TEXT("mode"))
	{
		SelectMode(LobbyModes[FMath::Clamp(FCString::Atoi(*Value), 0, 2)]);
	}
}

#undef LOCTEXT_NAMESPACE

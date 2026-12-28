#include "UI/SettingsPanelWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/ButtonSlot.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/ProgressBar.h"
#include "Components/ScrollBox.h"
#include "Components/SizeBox.h"
#include "Components/SizeBoxSlot.h"
#include "Components/Slider.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Components/WidgetSwitcher.h"
#include "UI/IronveilUIResources.h"
#include "UI/IronveilUIStyle.h"
#include "UI/LobbyWidgets.h"
#include "UI/TouchLayoutEditorWidget.h"

#define LOCTEXT_NAMESPACE "IronveilSettingsPanel"

namespace IronveilSettingsDetail
{
	constexpr float LabelWidth = 290.f;
	constexpr float ValueWidth = 96.f;
	/** With the value's column, four choices of a thumb's width side by side. */
	constexpr float ControlWidth = 480.f;
	constexpr float RowWidth = LabelWidth + ControlWidth + ValueWidth;
	/**
	 * The rows meet, so that no finger falls between two. They are lower than IronveilUIStyle::MatchTouchTarget on purpose: the
	 * longest page has seven of them, and a phone's screen leaves the page room for not even four of that height; at this one it
	 * shows five and a half. Nothing here is pressed in a hurry, and a slip is seen at once and put right by the next tap.
	 */
	constexpr float PanelRowHeight = 100.f;
	/** The longest page scrolls: the row cut through its words at the window's end shows that it goes on. */
	constexpr float TouchPageHeight = 550.f;
	constexpr int32 DesktopRowCount = 5;

	constexpr float SliderStep = 0.05f;
	/** The thumb as drawn; the whole row's height takes the finger. */
	constexpr float ThumbSize = 30.f;
	constexpr float SliderBarHeight = 6.f;

	/** On/off switches: a track the knob slides along. */
	constexpr float SwitchWidth = 72.f;
	constexpr float SwitchHeight = 36.f;
	constexpr float SwitchKnobSize = 26.f;
	constexpr float SwitchInset = 5.f;
	constexpr float SwitchTravel = SwitchWidth - SwitchKnobSize - SwitchInset * 2.f;
	constexpr float SwitchSlideSpeed = 18.f;
	/** What a finger can hit round the drawn switch: wider and taller than the track. */
	constexpr float SwitchHitWidth = 160.f;

	/** A choice as drawn; a finger finds it over the whole height of its row and up to the middle of the gap to the next. */
	constexpr float ChoiceHeight = 66.f;
	constexpr float ChoiceGap = 8.f;
	/** A tab as drawn; a finger finds it this far over its words and under its line as well. */
	constexpr float TabHeight = 66.f;
	constexpr float TabReach = (IronveilUIStyle::MatchTouchTarget - TabHeight) * 0.5f;
	constexpr float TabPadding = 12.f;
	/** A drag along a slider is one save, not sixty a second. */
	constexpr float InterfaceSaveDelay = 0.6f;

	FText FormatMultiplier(float Value)
	{
		FNumberFormattingOptions Format;
		Format.MinimumFractionalDigits = 2;
		Format.MaximumFractionalDigits = 2;
		return FText::AsNumber(Value, &Format);
	}

	USizeBox* MakeCell(UWidgetTree* Tree, UWidget* Child, float Width, float Height = 0.f)
	{
		USizeBox* Box = Tree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
		if (Width > 0.f)
		{
			Box->SetWidthOverride(Width);
		}
		if (Height > 0.f)
		{
			Box->SetHeightOverride(Height);
		}
		Box->AddChild(Child);
		return Box;
	}

	/** Child at its own size at the end of its cell, where the values and the switches line up. */
	UWidget* AtEnd(UWidgetTree* Tree, UWidget* Child)
	{
		UOverlay* Cell = Tree->ConstructWidget<UOverlay>(UOverlay::StaticClass());
		UOverlaySlot* ChildSlot = Cell->AddChildToOverlay(Child);
		ChildSlot->SetHorizontalAlignment(HAlign_Right);
		ChildSlot->SetVerticalAlignment(VAlign_Center);
		return Cell;
	}

	UVerticalBox* MakePage(UWidgetTree* Tree, const TArray<UWidget*>& Rows)
	{
		UVerticalBox* Page = Tree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
		for (UWidget* Row : Rows)
		{
			Page->AddChildToVerticalBox(Row);
		}
		return Page;
	}
}

void USettingsPanelWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();

	if (!WidgetTree->RootWidget)
	{
		BuildLayout();
	}
	LookSlider->OnValueChanged.AddDynamic(this, &ThisClass::HandleLookChanged);
	ScopeSlider->OnValueChanged.AddDynamic(this, &ThisClass::HandleScopeChanged);
	SizeSlider->OnValueChanged.AddDynamic(this, &ThisClass::HandleSizeChanged);
	OpacitySlider->OnValueChanged.AddDynamic(this, &ThisClass::HandleOpacityChanged);
	VolumeSlider->OnValueChanged.AddDynamic(this, &ThisClass::HandleVolumeChanged);
	ResetButton->OnClicked.AddDynamic(this, &ThisClass::HandleResetClicked);
	DoneButton->OnClicked.AddDynamic(this, &ThisClass::HandleDoneClicked);
	CloseButton->OnClicked.AddDynamic(this, &ThisClass::HandleDoneClicked);
	ShowPage(EPage::Controls);
	ShowValues();
}

// ---------------------------------------------------------------------------------------------------------------------
// Parts of a page.

UWidget* USettingsPanelWidget::BuildRow(const FText& Label, UWidget* Control, UTextBlock* Value)
{
	using namespace IronveilUIStyle;
	using namespace IronveilSettingsDetail;

	UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	Row->AddChildToHorizontalBox(MakeCell(WidgetTree, MakeText(WidgetTree, Label, ETextStyle::Label), LabelWidth))->SetVerticalAlignment(VAlign_Center);
	Row->AddChildToHorizontalBox(MakeCell(WidgetTree, Control, Value ? ControlWidth : ControlWidth + ValueWidth, PanelRowHeight))->SetVerticalAlignment(VAlign_Center);
	if (Value)
	{
		Row->AddChildToHorizontalBox(MakeCell(WidgetTree, Value, ValueWidth))->SetVerticalAlignment(VAlign_Center);
	}
	return Row;
}

UTextBlock* USettingsPanelWidget::MakeValueText()
{
	UTextBlock* Value = IronveilUIStyle::MakeText(WidgetTree, FText::GetEmpty(), IronveilUIStyle::ETextStyle::NumberSmall);
	Value->SetJustification(ETextJustify::Right);
	return Value;
}

UWidget* USettingsPanelWidget::BuildSlider(USlider*& OutSlider, float Min, float Max, float Step)
{
	using namespace IronveilUIStyle;
	using namespace IronveilSettingsDetail;

	OutSlider = WidgetTree->ConstructWidget<USlider>(USlider::StaticClass());
	FSlateBrush NoBar;
	NoBar.DrawAs = ESlateBrushDrawType::NoDrawType;
	// The switches' knob, a little larger: one shape for everything a finger slides here.
	FSlateBrush Thumb = MakeRoundedBrush(TextColor, SmallCornerRadius);
	Thumb.ImageSize = FVector2D(ThumbSize);
	FSliderStyle Style;
	Style.SetNormalBarImage(NoBar).SetHoveredBarImage(NoBar).SetDisabledBarImage(NoBar);
	Style.SetNormalThumbImage(Thumb).SetHoveredThumbImage(Thumb).SetDisabledThumbImage(Thumb);
	OutSlider->SetWidgetStyle(Style);
	OutSlider->SetMinValue(Min);
	OutSlider->SetMaxValue(Max);
	OutSlider->SetStepSize(Step);
	OutSlider->MouseUsesStep = true;

	// The bar runs from the thumb's middle at one end to its middle at the other, so it fills exactly up to the thumb.
	UProgressBar* Bar = WidgetTree->ConstructWidget<UProgressBar>(UProgressBar::StaticClass());
	StyleProgressBar(Bar);
	Bar->SetFillColorAndOpacity(AccentColor);
	SliderFills.Add(OutSlider, Bar);
	UOverlay* Body = WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass());
	UOverlaySlot* BarSlot = Body->AddChildToOverlay(MakeCell(WidgetTree, Bar, 0.f, SliderBarHeight));
	BarSlot->SetHorizontalAlignment(HAlign_Fill);
	BarSlot->SetVerticalAlignment(VAlign_Center);
	BarSlot->SetPadding(FMargin(ThumbSize * 0.5f, 0.f));
	UOverlaySlot* SliderSlot = Body->AddChildToOverlay(OutSlider);
	SliderSlot->SetHorizontalAlignment(HAlign_Fill);
	SliderSlot->SetVerticalAlignment(VAlign_Fill);
	return Body;
}

UWidget* USettingsPanelWidget::BuildSwitchRow(const FText& Label, UButton*& OutButton, int32& OutIndex)
{
	using namespace IronveilUIStyle;
	using namespace IronveilSettingsDetail;

	// The button only takes the touch: the switch draws itself, at its own size at the end of the larger hit area.
	UButton* Button = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass());
	FButtonStyle Bare;
	Bare.Normal.DrawAs = ESlateBrushDrawType::NoDrawType;
	Bare.Hovered.DrawAs = ESlateBrushDrawType::NoDrawType;
	Bare.Pressed.DrawAs = ESlateBrushDrawType::NoDrawType;
	Bare.Disabled.DrawAs = ESlateBrushDrawType::NoDrawType;
	Bare.NormalPadding = FMargin(0.f);
	Bare.PressedPadding = FMargin(0.f);
	Button->SetStyle(Bare);
	// A drag that begins on it moves the page; only a tap flips it.
	Button->SetTouchMethod(EButtonTouchMethod::PreciseTap);
	Button->SetRenderTransformPivot(FVector2D(1.f, 0.5f));

	UOverlay* Body = WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass());
	UBorder* Track = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
	Track->SetPadding(FMargin(0.f));
	UOverlaySlot* TrackSlot = Body->AddChildToOverlay(Track);
	TrackSlot->SetHorizontalAlignment(HAlign_Fill);
	TrackSlot->SetVerticalAlignment(VAlign_Fill);
	UBorder* Knob = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
	// White, so SetBrushColor gives the knob each state's colour.
	Knob->SetBrush(MakeRoundedBrush(FLinearColor::White, SmallCornerRadius));
	UOverlaySlot* KnobSlot = Body->AddChildToOverlay(MakeCell(WidgetTree, Knob, SwitchKnobSize, SwitchKnobSize));
	KnobSlot->SetHorizontalAlignment(HAlign_Left);
	KnobSlot->SetVerticalAlignment(VAlign_Center);
	KnobSlot->SetPadding(FMargin(SwitchInset, 0.f, 0.f, 0.f));
	if (UButtonSlot* BodySlot = Cast<UButtonSlot>(Button->AddChild(MakeCell(WidgetTree, Body, SwitchWidth, SwitchHeight))))
	{
		BodySlot->SetPadding(FMargin(0.f));
		BodySlot->SetHorizontalAlignment(HAlign_Right);
		BodySlot->SetVerticalAlignment(VAlign_Center);
	}

	OutIndex = SwitchTracks.Add(Track);
	SwitchKnobs.Add(Knob);
	SwitchSlide.Add(-1.f);
	SwitchOn.Add(false);
	AllButtons.Add(Button);
	OutButton = Button;
	return BuildRow(Label, AtEnd(WidgetTree, MakeCell(WidgetTree, Button, SwitchHitWidth, PanelRowHeight)));
}

UWidget* USettingsPanelWidget::BuildChoiceRow(const FText& Label, const TArray<FText>& Names, const TArray<int32>& Values, TFunction<void(int32)> OnPicked, FChoice& OutChoice)
{
	using namespace IronveilUIStyle;
	using namespace IronveilSettingsDetail;

	UHorizontalBox* Line = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	const float Width = (ControlWidth + ValueWidth - ChoiceGap * (Names.Num() - 1)) / FMath::Max(Names.Num(), 1);
	for (int32 Index = 0; Index < Names.Num(); ++Index)
	{
		UOverlay* Face = WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass());
		UOverlaySlot* NameSlot = Face->AddChildToOverlay(MakeText(WidgetTree, Names[Index], ETextStyle::Label));
		NameSlot->SetHorizontalAlignment(HAlign_Center);
		NameSlot->SetVerticalAlignment(VAlign_Center);
		Face->SetVisibility(ESlateVisibility::HitTestInvisible);
		UButton* Button = IronveilLobbyStyle::MakeFlatButton(WidgetTree, MakeCell(WidgetTree, Face, Width, ChoiceHeight), PanelRaisedColor.CopyWithNewOpacity(0.4f), 0.08f, FMargin(0.f),
			(PanelRowHeight - ChoiceHeight) * 0.5f, ChoiceGap * 0.5f);
		Button->SetTouchMethod(EButtonTouchMethod::PreciseTap);
		const int32 Value = Values[Index];
		ClickRelays.Add(ULobbyClickRelay::Bind(this, Button, [OnPicked, Value] { OnPicked(Value); }));
		UHorizontalBoxSlot* ButtonSlot = Line->AddChildToHorizontalBox(Button);
		// The first face begins where the sliders do.
		ButtonSlot->SetPadding(FMargin(Index > 0 ? 0.f : -ChoiceGap * 0.5f, 0.f, 0.f, 0.f));
		ButtonSlot->SetVerticalAlignment(VAlign_Center);
		OutChoice.Buttons.Add(Button);
		OutChoice.Values.Add(Value);
		AllButtons.Add(Button);
	}
	// The chosen one wears the same mint line as the chosen map and mode in the lobby.
	if (OutChoice.Buttons.Num() > 0)
	{
		ChoiceOpenStyle = OutChoice.Buttons[0]->GetStyle();
		ChoiceChosenStyle = ChoiceOpenStyle;
		const FSlateBrush Chosen = MakeRoundedBrush(PanelRaisedColor, SmallCornerRadius, AccentColor.CopyWithNewOpacity(PanelRaisedColor.A), 2.f);
		ChoiceChosenStyle.SetNormal(Chosen).SetHovered(Chosen).SetPressed(Chosen);
	}
	return BuildRow(Label, Line);
}

void USettingsPanelWidget::ShowChoice(const FChoice& Choice, int32 Value)
{
	for (int32 Index = 0; Index < Choice.Buttons.Num(); ++Index)
	{
		Choice.Buttons[Index]->SetStyle(Choice.Values[Index] == Value ? ChoiceChosenStyle : ChoiceOpenStyle);
	}
}

void USettingsPanelWidget::ShowSwitch(int32 Index, bool bOn)
{
	using namespace IronveilUIStyle;

	if (!SwitchTracks.IsValidIndex(Index))
	{
		return;
	}
	SwitchOn[Index] = bOn;
	if (SwitchSlide[Index] < 0.f)
	{
		SwitchSlide[Index] = bOn ? 1.f : 0.f;
	}
	// On is a filled mint track with the knob at its far end, off an empty one: told apart by shape as well as colour.
	SetBorderBrush(SwitchTracks[Index], bOn ? MakeRoundedBrush(AccentColor, SmallCornerRadius) : MakeFrameBrush(TextColor));
	SwitchKnobs[Index]->SetBrushColor(bOn ? OnAccentColor : MutedTextColor);
}

// ---------------------------------------------------------------------------------------------------------------------
// The layout.

void USettingsPanelWidget::BuildLayout()
{
	using namespace IronveilUIStyle;
	using namespace IronveilSettingsDetail;

	UBorder* Card = MakePanel(WidgetTree, EPanelStyle::Card);
	// Nearly solid, as every dialog: it is read, not looked through.
	Card->SetBrush(MakeRoundedBrush(BackdropColor.CopyWithNewOpacity(0.96f), CornerRadius, Lighten(BackdropColor, 0.14f), 1.f));
	Card->SetPadding(FMargin(40.f, 30.f, 40.f, 34.f));
	WidgetTree->RootWidget = Card;
	UVerticalBox* Column = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	Card->SetContent(Column);

	// The title sits inside the panel, with a close button, like every other dialog.
	UHorizontalBox* Header = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	UVerticalBox* Titles = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	Titles->AddChildToVerticalBox(MakeText(WidgetTree, LOCTEXT("SettingsTitle", "Settings"), ETextStyle::Title, TextColor));
	NoteText = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Label, MutedTextColor);
	Titles->AddChildToVerticalBox(NoteText)->SetPadding(FMargin(0.f, 4.f, 0.f, 0.f));
	UHorizontalBoxSlot* TitlesSlot = Header->AddChildToHorizontalBox(Titles);
	TitlesSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	CloseButton = IronveilLobbyStyle::MakeIconButton(WidgetTree, IronveilIcons::Close, MatchTouchTarget);
	AllButtons.Add(CloseButton);
	// The cross lines up with the panel's edge; its hit area reaches past it, and down to where the tabs' begins.
	UHorizontalBoxSlot* CloseSlot = Header->AddChildToHorizontalBox(CloseButton);
	CloseSlot->SetVerticalAlignment(VAlign_Top);
	CloseSlot->SetPadding(FMargin(0.f, -52.f, -56.f, -36.f));
	Column->AddChildToVerticalBox(Header);

	Column->AddChildToVerticalBox(BuildTabs())->SetPadding(FMargin(0.f, 6.f, 0.f, 0.f));

	Pages = WidgetTree->ConstructWidget<UWidgetSwitcher>(UWidgetSwitcher::StaticClass());
	Pages->AddChild(BuildControlsPage());
	Pages->AddChild(BuildLootPage());
	Pages->AddChild(BuildPicturePage());
	PageScroll = WidgetTree->ConstructWidget<UScrollBox>(UScrollBox::StaticClass());
	StyleScrollBox(PageScroll);
	PageScroll->AddChild(Pages);
	PageBox = MakeCell(WidgetTree, PageScroll, RowWidth);
	if (USizeBoxSlot* ScrollSlot = Cast<USizeBoxSlot>(PageScroll->Slot))
	{
		// The bar hangs outside the page, so the values end where the panel's lines do.
		ScrollSlot->SetPadding(FMargin(0.f, 0.f, -(ScrollBarWidth + ScrollBarGap), 0.f));
	}
	Column->AddChildToVerticalBox(PageBox);

	UHorizontalBox* Actions = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	ResetButton = MakeButton(WidgetTree, LOCTEXT("Reset", "Reset"), EButtonStyle::Secondary, 0, 200.f, StackedButtonReach);
	Actions->AddChildToHorizontalBox(ResetButton)->SetPadding(FMargin(0.f, 0.f, StackedButtonGap, 0.f));
	DoneButton = MakeButton(WidgetTree, LOCTEXT("Done", "Done"), EButtonStyle::Primary, 0, 240.f, StackedButtonReach);
	Actions->AddChildToHorizontalBox(DoneButton);
	SetButtonHeight(ResetButton, StackedButtonHeight);
	SetButtonHeight(DoneButton, StackedButtonHeight);
	AllButtons.Add(ResetButton);
	AllButtons.Add(DoneButton);
	UVerticalBoxSlot* ActionsSlot = Column->AddChildToVerticalBox(Actions);
	ActionsSlot->SetHorizontalAlignment(HAlign_Right);
	// What a finger has of the two reaches up to the page and down over the panel's own padding.
	ActionsSlot->SetPadding(FMargin(0.f, 0.f, 0.f, -StackedButtonReach));
}

UWidget* USettingsPanelWidget::BuildTabs()
{
	using namespace IronveilUIStyle;
	using namespace IronveilSettingsDetail;

	const FText Names[] = { LOCTEXT("TabControls", "Controls"), LOCTEXT("TabLoot", "Loot"), LOCTEXT("TabPicture", "Video and Sound") };
	const TCHAR Icons[] = { IronveilIcons::Settings, IronveilIcons::Backpack, IronveilIcons::Display };
	UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	for (int32 Index = 0; Index < static_cast<int32>(EPage::Count); ++Index)
	{
		UHorizontalBox* Words = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
		UTextBlock* Icon = MakeIcon(WidgetTree, Icons[Index], 24.f);
		UHorizontalBoxSlot* IconSlot = Words->AddChildToHorizontalBox(Icon);
		IconSlot->SetVerticalAlignment(VAlign_Center);
		IconSlot->SetPadding(FMargin(0.f, 0.f, 10.f, 0.f));
		UTextBlock* Name = MakeText(WidgetTree, Names[Index], ETextStyle::Button);
		Words->AddChildToHorizontalBox(Name)->SetVerticalAlignment(VAlign_Center);

		UOverlay* Face = WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass());
		UOverlaySlot* WordsSlot = Face->AddChildToOverlay(Words);
		WordsSlot->SetHorizontalAlignment(HAlign_Center);
		WordsSlot->SetVerticalAlignment(VAlign_Center);
		WordsSlot->SetPadding(FMargin(TabPadding, 0.f));
		UBorder* TabMark = IronveilLobbyStyle::MakeRule(WidgetTree, FVector2D(0.f, 3.f), TextColor);
		UOverlaySlot* MarkSlot = Face->AddChildToOverlay(TabMark);
		MarkSlot->SetHorizontalAlignment(HAlign_Fill);
		MarkSlot->SetVerticalAlignment(VAlign_Bottom);
		Face->SetVisibility(ESlateVisibility::HitTestInvisible);
		UButton* Tab = IronveilLobbyStyle::MakeFlatButton(WidgetTree, MakeCell(WidgetTree, Face, 0.f, TabHeight), FLinearColor::Transparent, 0.f, FMargin(0.f), TabReach);
		ClickRelays.Add(ULobbyClickRelay::Bind(this, Tab, [this, Index] { ShowPage(static_cast<EPage>(Index)); }));
		UHorizontalBoxSlot* TabSlot = Row->AddChildToHorizontalBox(Tab);
		TabSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		AllButtons.Add(Tab);
		TabLabels.Add(Name);
		TabIcons.Add(Icon);
		TabMarks.Add(TabMark);
	}
	return Row;
}

UWidget* USettingsPanelWidget::BuildControlsPage()
{
	using namespace IronveilUIStyle;
	using namespace IronveilSettingsDetail;

	const auto MakeSliderRow = [this](const FText& Label, float Min, float Max, TObjectPtr<USlider>& OutSlider, TObjectPtr<UTextBlock>& OutValue)
	{
		USlider* Slider = nullptr;
		UWidget* Body = BuildSlider(Slider, Min, Max, SliderStep);
		OutSlider = Slider;
		OutValue = MakeValueText();
		return BuildRow(Label, Body, OutValue);
	};
	TArray<UWidget*> Rows;
	Rows.Add(MakeSliderRow(LOCTEXT("LookSensitivity", "Look sensitivity"), FIronveilControlSettings::MinSensitivity, FIronveilControlSettings::MaxSensitivity, LookSlider, LookValueText));
	Rows.Add(MakeSliderRow(LOCTEXT("ScopeSensitivity", "Scope sensitivity"), FIronveilControlSettings::MinSensitivity, FIronveilControlSettings::MaxSensitivity, ScopeSlider, ScopeValueText));

	UButton* SwiftTurn = nullptr;
	TouchRows.Add(BuildSwitchRow(LOCTEXT("SwiftTurn", "Quick swipes turn further"), SwiftTurn, SwiftTurnSwitch));
	ClickRelays.Add(ULobbyClickRelay::Bind(this, SwiftTurn, [this]
	{
		Current.bSwiftTurn = !Current.bSwiftTurn;
		ReportChange();
	}));
	UButton* AimFollow = nullptr;
	TouchRows.Add(BuildSwitchRow(LOCTEXT("AimFollow", "View follows the enemy"), AimFollow, AimFollowSwitch));
	ClickRelays.Add(ULobbyClickRelay::Bind(this, AimFollow, [this]
	{
		Current.bAimFollow = !Current.bAimFollow;
		ReportChange();
	}));
	TouchRows.Add(MakeSliderRow(LOCTEXT("ControlSize", "Button size"), FIronveilInterfaceChoices::MinControlSize, FIronveilInterfaceChoices::MaxControlSize, SizeSlider, SizeValueText));
	TouchRows.Add(MakeSliderRow(LOCTEXT("ControlOpacity", "Button opacity"), FIronveilInterfaceChoices::MinControlOpacity, 1.f, OpacitySlider, OpacityValueText));
	UButton* LeftFire = nullptr;
	TouchRows.Add(BuildSwitchRow(LOCTEXT("LeftFire", "Left fire button"), LeftFire, LeftFireSwitch));
	ClickRelays.Add(ULobbyClickRelay::Bind(this, LeftFire, [this]
	{
		Current.bLeftFireButton = !Current.bLeftFireButton;
		ReportChange();
	}));
	UButton* Edit = MakeButton(WidgetTree, LOCTEXT("EditLayout", "Edit"), EButtonStyle::Secondary, IronveilIcons::Layout, 120.f, (PanelRowHeight - StackedButtonHeight) * 0.5f);
	CentreButtonContent(Edit);
	SetButtonHeight(Edit, StackedButtonHeight);
	Edit->SetTouchMethod(EButtonTouchMethod::PreciseTap);
	AllButtons.Add(Edit);
	ClickRelays.Add(ULobbyClickRelay::Bind(this, Edit, [this] { OpenLayoutEditor(); }));
	TouchRows.Add(BuildRow(LOCTEXT("ControlLayout", "Button layout"), AtEnd(WidgetTree, Edit)));
	for (UWidget* TouchRow : TouchRows)
	{
		Rows.Add(TouchRow);
	}
	return MakePage(WidgetTree, Rows);
}

UWidget* USettingsPanelWidget::BuildLootPage()
{
	using namespace IronveilSettingsDetail;

	const FText Labels[LootToggleCount] = {
		LOCTEXT("AutoPickup", "Pick up by walking over"), LOCTEXT("OnlyUsableAmmo", "Matching ammo only"),
		LOCTEXT("AutoAttachments", "Attachments that fit"), LOCTEXT("AutoHealing", "Healing items"), LOCTEXT("AutoThrowables", "Grenades"),
	};
	TArray<UWidget*> Rows;
	for (int32 Index = 0; Index < LootToggleCount; ++Index)
	{
		int32 SwitchIndex = INDEX_NONE;
		UButton* Toggle = nullptr;
		Rows.Add(BuildSwitchRow(Labels[Index], Toggle, SwitchIndex));
		FirstLootSwitch = Index == 0 ? SwitchIndex : FirstLootSwitch;
		ClickRelays.Add(ULobbyClickRelay::Bind(this, Toggle, [this, Index] { ToggleLoot(Index); }));
		LootButtons.Add(Toggle);
	}
	return MakePage(WidgetTree, Rows);
}

UWidget* USettingsPanelWidget::BuildPicturePage()
{
	using namespace IronveilSettingsDetail;

	TArray<UWidget*> Rows;
	Rows.Add(BuildChoiceRow(LOCTEXT("Detail", "Shadows and effects"),
		{ LOCTEXT("DetailLow", "Low"), LOCTEXT("DetailMedium", "Medium"), LOCTEXT("DetailHigh", "High"), LOCTEXT("DetailUltra", "Ultra") }, { 0, 1, 2, 3 },
		[this](int32 Value) { ChangeInterface([Value](FIronveilInterfaceChoices& Settings) { Settings.Detail = Value; }); }, DetailChoice));
	const auto Percent = [](int32 Value) { return FText::AsPercent(Value / 100.0); };
	Rows.Add(BuildChoiceRow(LOCTEXT("Resolution", "Scene resolution"), { Percent(70), Percent(85), Percent(100) }, { 70, 85, 100 },
		[this](int32 Value) { ChangeInterface([Value](FIronveilInterfaceChoices& Settings) { Settings.Resolution = Value; }); }, ResolutionChoice));

	TArray<FText> RateNames;
	TArray<int32> Rates;
	const auto AddRate = [&RateNames, &Rates](int32 Rate)
	{
		RateNames.Add(Rate > 0 ? FText::Format(LOCTEXT("FrameRateName", "{0} fps"), Rate) : LOCTEXT("FrameRateFree", "No limit"));
		Rates.Add(Rate);
	};
#if PLATFORM_ANDROID || PLATFORM_IOS
	// Only what this screen can show.
	const int32 Fastest = FPlatformMisc::GetMaxRefreshRate();
	AddRate(30);
	AddRate(60);
	for (const int32 Rate : { 90, 120 })
	{
		if (Rate <= Fastest)
		{
			AddRate(Rate);
		}
	}
#else
	AddRate(60);
	AddRate(120);
	AddRate(0);
#endif
	Rows.Add(BuildChoiceRow(LOCTEXT("FrameRate", "Frame rate"), RateNames, Rates,
		[this](int32 Value) { ChangeInterface([Value](FIronveilInterfaceChoices& Settings) { Settings.FrameRate = Value; }); }, FrameRateChoice));

	USlider* Slider = nullptr;
	UWidget* Body = BuildSlider(Slider, 0.f, 1.f, SliderStep);
	VolumeSlider = Slider;
	VolumeValueText = MakeValueText();
	Rows.Add(BuildRow(LOCTEXT("Volume", "Sound volume"), Body, VolumeValueText));

	UButton* Vibration = nullptr;
	TouchRows.Add(BuildSwitchRow(LOCTEXT("Vibration", "Vibration on touch"), Vibration, VibrationSwitch));
	Rows.Add(TouchRows.Last());
	ClickRelays.Add(ULobbyClickRelay::Bind(this, Vibration, [this]
	{
		ChangeInterface([](FIronveilInterfaceChoices& Settings) { Settings.bVibration = !Settings.bVibration; });
	}));

	UButton* Readout = nullptr;
	Rows.Add(BuildSwitchRow(LOCTEXT("PerformanceReadout", "Performance readout"), Readout, ReadoutSwitch));
	ClickRelays.Add(ULobbyClickRelay::Bind(this, Readout, [this]
	{
		ChangeInterface([](FIronveilInterfaceChoices& Settings) { Settings.bPerformanceReadout = !Settings.bPerformanceReadout; });
	}));
	return MakePage(WidgetTree, Rows);
}

void USettingsPanelWidget::ShowPage(EPage Page)
{
	using namespace IronveilUIStyle;

	ResetTap.Forget();
	ShownPage = Page;
	const int32 Shown = static_cast<int32>(Page);
	Pages->SetActiveWidgetIndex(Shown);
	PageScroll->ScrollToStart();
	for (int32 Index = 0; Index < TabLabels.Num(); ++Index)
	{
		const FLinearColor TabColor = Index == Shown ? TextColor : MutedTextColor;
		TabLabels[Index]->SetColorAndOpacity(FSlateColor(TabColor));
		TabIcons[Index]->SetColorAndOpacity(FSlateColor(TabColor));
		// The others keep a hairline, so the three read as one row.
		TabMarks[Index]->SetBrushColor(Index == Shown ? TextColor : RuleColor);
	}
}

void USettingsPanelWidget::OpenLayoutEditor()
{
	// The size and opacity just set go with it, and it saves by itself.
	SaveInterface();
	LayoutEditor = UTouchLayoutEditorWidget::Open(GetOwningPlayer(), Current.bLeftFireButton);
	if (LayoutEditor)
	{
		// Out of sight meanwhile: its rows would show through the editor's shade. What is inside, not the panel
		// itself, whose own opacity the lobby fades.
		WidgetTree->RootWidget->SetRenderOpacity(0.f);
		LayoutEditor->OnClosed.BindWeakLambda(this, [this] { WidgetTree->RootWidget->SetRenderOpacity(1.f); });
	}
}

void USettingsPanelWidget::Leave()
{
	ResetTap.Forget();
	SaveInterface();
	if (LayoutEditor)
	{
		if (LayoutEditor->IsInViewport())
		{
			LayoutEditor->Close();
		}
		LayoutEditor = nullptr;
	}
}

// ---------------------------------------------------------------------------------------------------------------------
// The values.

void USettingsPanelWidget::SetSettings(const FIronveilControlSettings& Settings, bool bShowTouchOptions)
{
	using namespace IronveilSettingsDetail;

	Current = Settings;
	Current.Clamp();
	for (UWidget* TouchRow : TouchRows)
	{
		TouchRow->SetVisibility(bShowTouchOptions ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	}
	PageBox->SetHeightOverride(bShowTouchOptions ? TouchPageHeight : DesktopRowCount * PanelRowHeight);
	ShowPage(EPage::Controls);
	ShowValues();
}

void USettingsPanelWidget::SetNote(const FText& Note)
{
	if (NoteText)
	{
		NoteText->SetText(Note);
		NoteText->SetVisibility(Note.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::SelfHitTestInvisible);
	}
}

void USettingsPanelWidget::ShowValues()
{
	using namespace IronveilSettingsDetail;

	const FIronveilInterfaceChoices& Interface = UIronveilInterfaceSettings::Get();
	bShowingValues = true;
	const auto ShowSlider = [this](USlider* Slider, float Value)
	{
		Slider->SetValue(Value);
		const float Range = Slider->GetMaxValue() - Slider->GetMinValue();
		if (const TObjectPtr<UProgressBar>* Bar = SliderFills.Find(Slider))
		{
			(*Bar)->SetPercent(Range > 0.f ? (Value - Slider->GetMinValue()) / Range : 0.f);
		}
	};
	ShowSlider(LookSlider, Current.LookSensitivity);
	ShowSlider(ScopeSlider, Current.ScopeSensitivity);
	ShowSlider(SizeSlider, Interface.ControlSize);
	ShowSlider(OpacitySlider, Interface.ControlOpacity);
	ShowSlider(VolumeSlider, Interface.Volume);
	bShowingValues = false;

	LookValueText->SetText(FormatMultiplier(Current.LookSensitivity));
	ScopeValueText->SetText(FormatMultiplier(Current.ScopeSensitivity));
	SizeValueText->SetText(FText::AsPercent(Interface.ControlSize));
	OpacityValueText->SetText(FText::AsPercent(Interface.ControlOpacity));
	VolumeValueText->SetText(FText::AsPercent(Interface.Volume));
	ShowSwitch(LeftFireSwitch, Current.bLeftFireButton);
	ShowSwitch(SwiftTurnSwitch, Current.bSwiftTurn);
	ShowSwitch(AimFollowSwitch, Current.bAimFollow);
	ShowSwitch(VibrationSwitch, Interface.bVibration);
	ShowSwitch(ReadoutSwitch, Interface.bPerformanceReadout);
	for (int32 Index = 0; Index < LootButtons.Num(); ++Index)
	{
		// With pickup by walking off, the other choices have nothing to decide: they show off (their choice is kept).
		const bool bEnabled = Index == 0 || Current.Loot.bAutoPickup;
		ShowSwitch(FirstLootSwitch + Index, bEnabled && LootFlag(Index));
		LootButtons[Index]->SetIsEnabled(bEnabled);
		LootButtons[Index]->SetRenderOpacity(bEnabled ? 1.f : 0.4f);
	}
	ShowChoice(DetailChoice, UIronveilInterfaceSettings::GetDetailInUse());
	ShowChoice(ResolutionChoice, UIronveilInterfaceSettings::GetResolutionInUse());
	ShowChoice(FrameRateChoice, UIronveilInterfaceSettings::GetFrameRateInUse());
}

bool& USettingsPanelWidget::LootFlag(int32 Index)
{
	switch (Index)
	{
	case 0: return Current.Loot.bAutoPickup;
	case 1: return Current.Loot.bOnlyUsableAmmo;
	case 2: return Current.Loot.bAutoAttachments;
	case 3: return Current.Loot.bAutoHealing;
	default: return Current.Loot.bAutoThrowables;
	}
}

void USettingsPanelWidget::ToggleLoot(int32 Index)
{
	bool& Flag = LootFlag(Index);
	Flag = !Flag;
	ReportChange();
}

void USettingsPanelWidget::ReportChange()
{
	ShowValues();
	OnChanged.Broadcast(Current);
}

void USettingsPanelWidget::ChangeInterface(TFunctionRef<void(FIronveilInterfaceChoices&)> Change)
{
	FIronveilInterfaceChoices Settings = UIronveilInterfaceSettings::Get();
	Change(Settings);
	UIronveilInterfaceSettings::Set(Settings, GetWorld());
	SaveDelay = IronveilSettingsDetail::InterfaceSaveDelay;
	ShowValues();
}

void USettingsPanelWidget::SaveInterface()
{
	if (SaveDelay >= 0.f)
	{
		SaveDelay = -1.f;
		UIronveilInterfaceSettings::Save();
	}
}

void USettingsPanelWidget::HandleLookChanged(float Value)
{
	if (!bShowingValues)
	{
		Current.LookSensitivity = Value;
		ReportChange();
	}
}

void USettingsPanelWidget::HandleScopeChanged(float Value)
{
	if (!bShowingValues)
	{
		Current.ScopeSensitivity = Value;
		ReportChange();
	}
}

void USettingsPanelWidget::HandleSizeChanged(float Value)
{
	if (!bShowingValues)
	{
		ChangeInterface([Value](FIronveilInterfaceChoices& Settings) { Settings.ControlSize = Value; });
	}
}

void USettingsPanelWidget::HandleOpacityChanged(float Value)
{
	if (!bShowingValues)
	{
		ChangeInterface([Value](FIronveilInterfaceChoices& Settings) { Settings.ControlOpacity = Value; });
	}
}

void USettingsPanelWidget::HandleVolumeChanged(float Value)
{
	if (!bShowingValues)
	{
		ChangeInterface([Value](FIronveilInterfaceChoices& Settings) { Settings.Volume = Value; });
	}
}

void USettingsPanelWidget::HandleResetClicked()
{
	// A layout takes minutes to arrange and one stray tap would undo it, so the button asks once.
	if (!ResetTap.IsConfirmed(ResetButton, LOCTEXT("ResetConfirm", "Confirm reset")))
	{
		return;
	}
	// The page being looked at, not the others: nobody expects their layout gone after resetting the volume.
	const FIronveilControlSettings Defaults;
	switch (ShownPage)
	{
	case EPage::Controls:
		Current.LookSensitivity = Defaults.LookSensitivity;
		Current.ScopeSensitivity = Defaults.ScopeSensitivity;
		Current.bLeftFireButton = Defaults.bLeftFireButton;
		Current.bSwiftTurn = Defaults.bSwiftTurn;
		Current.bAimFollow = Defaults.bAimFollow;
		ChangeInterface([](FIronveilInterfaceChoices& Settings)
		{
			const FIronveilInterfaceChoices Shipped;
			Settings.ControlSize = Shipped.ControlSize;
			Settings.ControlOpacity = Shipped.ControlOpacity;
			Settings.ControlSpots.Reset();
		});
		ReportChange();
		break;
	case EPage::Loot:
		Current.Loot = Defaults.Loot;
		ReportChange();
		break;
	default:
		ChangeInterface([](FIronveilInterfaceChoices& Settings)
		{
			const FIronveilInterfaceChoices Shipped;
			Settings.Detail = Shipped.Detail;
			Settings.Resolution = Shipped.Resolution;
			Settings.FrameRate = Shipped.FrameRate;
			Settings.Volume = Shipped.Volume;
			Settings.bVibration = Shipped.bVibration;
			Settings.bPerformanceReadout = Shipped.bPerformanceReadout;
		});
		break;
	}
}

void USettingsPanelWidget::HandleDoneClicked()
{
	SaveInterface();
	OnDone.Broadcast();
}

void USettingsPanelWidget::NativeDestruct()
{
	SaveInterface();
	Super::NativeDestruct();
}

void USettingsPanelWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);

	for (UButton* Button : AllButtons)
	{
		IronveilUIStyle::UpdatePressFeedback(Button, InDeltaTime);
	}
	for (int32 Index = 0; Index < SwitchKnobs.Num(); ++Index)
	{
		float& Slide = SwitchSlide[Index];
		Slide = FMath::FInterpTo(FMath::Max(Slide, 0.f), SwitchOn[Index] ? 1.f : 0.f, InDeltaTime, IronveilSettingsDetail::SwitchSlideSpeed);
		SwitchKnobs[Index]->SetRenderTranslation(FVector2D(Slide * IronveilSettingsDetail::SwitchTravel, 0.f));
	}
	ResetTap.Advance(InDeltaTime);
	if (SaveDelay >= 0.f && (SaveDelay -= InDeltaTime) <= 0.f)
	{
		SaveDelay = 0.f;
		SaveInterface();
	}
}

#undef LOCTEXT_NAMESPACE

#include "UI/SettingsPanelWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/ButtonSlot.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/SizeBox.h"
#include "Components/SizeBoxSlot.h"
#include "Components/Slider.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "UI/IronveilUIResources.h"
#include "UI/IronveilUIStyle.h"
#include "UI/LobbyWidgets.h"

#define LOCTEXT_NAMESPACE "IronveilSettingsPanel"

namespace
{
	constexpr float SettingsLabelWidth = 276.f;
	// Wide enough for two thumb-sized switches and a label between them on the loot lines.
	constexpr float SettingsControlWidth = 364.f;
	constexpr float SettingsValueWidth = 90.f;
	constexpr float SettingsSliderStep = 0.05f;
	/** Every row is a button's height, so a slider or a switch is as easy to hit as a button. */
	constexpr float SettingsRowHeight = IronveilUIStyle::ButtonMinHeight;
	/** Fingers need a big thumb; this is its diameter in layout units. */
	constexpr float SettingsThumbSize = 56.f;
	/** On/off switches: a track the knob slides along. */
	constexpr float SwitchWidth = 96.f;
	constexpr float SwitchHeight = 44.f;
	constexpr float SwitchKnobSize = 34.f;
	constexpr float SwitchInset = 5.f;
	constexpr float SwitchTravel = SwitchWidth - SwitchKnobSize - SwitchInset * 2.f;
	constexpr float SwitchSlideSpeed = 18.f;
	/** What a finger can hit round the drawn switch: wider and taller than the track, centred on it. */
	constexpr float SwitchHitWidth = 120.f;
	constexpr float SwitchHitHeight = SettingsRowHeight;
	// Between the left switch's hit area and the next label; the hit area's own margin adds to it on screen.
	constexpr float LootLineGap = 12.f;

	FText FormatMultiplier(float Value)
	{
		FNumberFormattingOptions Format;
		Format.MinimumFractionalDigits = 2;
		Format.MaximumFractionalDigits = 2;
		return FText::Format(LOCTEXT("Multiplier", "{0}×"), FText::AsNumber(Value, &Format));
	}

	USizeBox* MakeSettingsSized(UWidgetTree* Tree, UWidget* Child, float Width, float Height = 0.f)
	{
		USizeBox* Box = Tree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
		Box->SetWidthOverride(Width);
		if (Height > 0.f)
		{
			Box->SetHeightOverride(Height);
		}
		Box->AddChild(Child);
		return Box;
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
	LeftFireButton->OnClicked.AddDynamic(this, &ThisClass::HandleLeftFireClicked);
	if (LootButtons.Num() == LootToggleCount)
	{
		LootButtons[0]->OnClicked.AddDynamic(this, &ThisClass::HandleLoot0);
		LootButtons[1]->OnClicked.AddDynamic(this, &ThisClass::HandleLoot1);
		LootButtons[2]->OnClicked.AddDynamic(this, &ThisClass::HandleLoot2);
		LootButtons[3]->OnClicked.AddDynamic(this, &ThisClass::HandleLoot3);
		LootButtons[4]->OnClicked.AddDynamic(this, &ThisClass::HandleLoot4);
	}
	ResetButton->OnClicked.AddDynamic(this, &ThisClass::HandleResetClicked);
	DoneButton->OnClicked.AddDynamic(this, &ThisClass::HandleDoneClicked);
	CloseButton->OnClicked.AddDynamic(this, &ThisClass::HandleDoneClicked);
	ShowValues();
}

USlider* USettingsPanelWidget::MakeSensitivitySlider()
{
	using namespace IronveilUIStyle;

	USlider* Slider = WidgetTree->ConstructWidget<USlider>(USlider::StaticClass());
	FSlateBrush Bar = MakeRoundedBrush(FLinearColor(1.f, 1.f, 1.f, 0.2f), 0.f);
	FSlateBrush Thumb;
	Thumb.SetResourceObject(UIronveilUIResources::GetTexture(EIronveilUITexture::SoftDisc));
	Thumb.ImageSize = FVector2D(SettingsThumbSize);
	Thumb.TintColor = FSlateColor(AccentColor);
	FSliderStyle Style;
	Style.SetNormalBarImage(Bar).SetHoveredBarImage(Bar).SetDisabledBarImage(Bar);
	Style.SetNormalThumbImage(Thumb).SetHoveredThumbImage(Thumb).SetDisabledThumbImage(Thumb);
	Style.SetBarThickness(6.f);
	Slider->SetWidgetStyle(Style);
	Slider->SetMinValue(FIronveilControlSettings::MinSensitivity);
	Slider->SetMaxValue(FIronveilControlSettings::MaxSensitivity);
	Slider->SetStepSize(SettingsSliderStep);
	return Slider;
}

UButton* USettingsPanelWidget::MakeSwitch(int32& OutIndex)
{
	using namespace IronveilUIStyle;

	// The button only takes the touch: the switch draws itself.
	UButton* Button = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass());
	FButtonStyle Bare;
	Bare.Normal.DrawAs = ESlateBrushDrawType::NoDrawType;
	Bare.Hovered.DrawAs = ESlateBrushDrawType::NoDrawType;
	Bare.Pressed.DrawAs = ESlateBrushDrawType::NoDrawType;
	Bare.Disabled.DrawAs = ESlateBrushDrawType::NoDrawType;
	Bare.NormalPadding = FMargin(0.f);
	Bare.PressedPadding = FMargin(0.f);
	Button->SetStyle(Bare);
	Button->SetRenderTransformPivot(FVector2D(0.5f));

	// The switch is drawn at its own size in the middle of the larger hit area.
	UOverlay* Body = WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass());
	UBorder* Track = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
	Track->SetPadding(FMargin(0.f));
	UOverlaySlot* TrackSlot = Body->AddChildToOverlay(Track);
	TrackSlot->SetHorizontalAlignment(HAlign_Fill);
	TrackSlot->SetVerticalAlignment(VAlign_Fill);
	UTextBlock* State = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Caption, MutedTextColor);
	Body->AddChildToOverlay(State)->SetVerticalAlignment(VAlign_Center);
	UBorder* Knob = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
	Knob->SetBrush(MakeRoundedBrush(TextColor, SmallCornerRadius));
	UOverlaySlot* KnobSlot = Body->AddChildToOverlay(MakeSettingsSized(WidgetTree, Knob, SwitchKnobSize, SwitchKnobSize));
	KnobSlot->SetHorizontalAlignment(HAlign_Left);
	KnobSlot->SetVerticalAlignment(VAlign_Center);
	KnobSlot->SetPadding(FMargin(SwitchInset, 0.f, 0.f, 0.f));
	if (UButtonSlot* BodySlot = Cast<UButtonSlot>(Button->AddChild(MakeSettingsSized(WidgetTree, Body, SwitchWidth, SwitchHeight))))
	{
		BodySlot->SetPadding(FMargin(0.f));
		BodySlot->SetHorizontalAlignment(HAlign_Center);
		BodySlot->SetVerticalAlignment(VAlign_Center);
	}

	OutIndex = SwitchTracks.Add(Track);
	SwitchKnobs.Add(Knob);
	SwitchStates.Add(State);
	SwitchSlide.Add(-1.f);
	SwitchOn.Add(false);
	return Button;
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
	const FLinearColor OffTrack(0.f, 0.f, 0.f, 0.5f);
	SwitchTracks[Index]->SetBrush(bOn
		? MakeRoundedBrush(AccentColor, SmallCornerRadius, Lighten(AccentColor, 0.35f), 1.5f)
		: MakeRoundedBrush(OffTrack, SmallCornerRadius, Lighten(OffTrack, 0.3f), 1.5f));
	SwitchKnobs[Index]->SetBrushColor(bOn ? FLinearColor::White : MutedTextColor);
	// The word sits on the side the knob has left: ON at the left of a lit track, OFF at the right of a dark one.
	UTextBlock* State = SwitchStates[Index];
	State->SetText(bOn ? LOCTEXT("On", "On") : LOCTEXT("Off", "Off"));
	State->SetColorAndOpacity(FSlateColor(bOn ? OnAccentColor : MutedTextColor));
	if (UOverlaySlot* StateSlot = Cast<UOverlaySlot>(State->Slot))
	{
		StateSlot->SetHorizontalAlignment(bOn ? HAlign_Left : HAlign_Right);
		StateSlot->SetPadding(bOn ? FMargin(13.f, 2.f, 0.f, 0.f) : FMargin(0.f, 2.f, 11.f, 0.f));
	}
}

UWidget* USettingsPanelWidget::BuildRow(const FText& Label, UWidget* Control, UTextBlock*& OutValue)
{
	using namespace IronveilUIStyle;

	UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	Row->AddChildToHorizontalBox(MakeSettingsSized(WidgetTree, MakeText(WidgetTree, Label, ETextStyle::Label, TextColor), SettingsLabelWidth))
		->SetVerticalAlignment(VAlign_Center);
	Row->AddChildToHorizontalBox(MakeSettingsSized(WidgetTree, Control, SettingsControlWidth, SettingsRowHeight))->SetVerticalAlignment(VAlign_Center);
	OutValue = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::NumberSmall, AccentColor);
	OutValue->SetJustification(ETextJustify::Right);
	Row->AddChildToHorizontalBox(MakeSettingsSized(WidgetTree, OutValue, SettingsValueWidth))->SetVerticalAlignment(VAlign_Center);
	return Row;
}

void USettingsPanelWidget::BuildLayout()
{
	using namespace IronveilUIStyle;

	UBorder* Card = MakePanel(WidgetTree, EPanelStyle::Card);
	Card->SetPadding(FMargin(36.f, 24.f, 36.f, 28.f));
	WidgetTree->RootWidget = Card;
	UVerticalBox* Column = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	Card->SetContent(Column);

	// The title sits inside the panel, with a close button, like every other dialog.
	UHorizontalBox* Header = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	UVerticalBox* Titles = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	Titles->AddChildToVerticalBox(MakeText(WidgetTree, LOCTEXT("SettingsEyebrow", "Controls"), ETextStyle::Caption, AccentColor));
	Titles->AddChildToVerticalBox(MakeText(WidgetTree, LOCTEXT("SettingsTitle", "Settings"), ETextStyle::Title, TextColor));
	NoteText = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Label, MutedTextColor);
	Titles->AddChildToVerticalBox(NoteText)->SetPadding(FMargin(0.f, 4.f, 0.f, 0.f));
	UHorizontalBoxSlot* TitlesSlot = Header->AddChildToHorizontalBox(Titles);
	TitlesSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	CloseButton = IronveilLobbyStyle::MakeIconButton(WidgetTree, IronveilIcons::Close);
	Header->AddChildToHorizontalBox(CloseButton)->SetVerticalAlignment(VAlign_Top);
	Column->AddChildToVerticalBox(Header)->SetPadding(FMargin(0.f, 0.f, 0.f, 22.f));

	LookSlider = MakeSensitivitySlider();
	UTextBlock* LookValue = nullptr;
	Column->AddChildToVerticalBox(BuildRow(LOCTEXT("LookSensitivity", "Look sensitivity"), LookSlider, LookValue));
	LookValueText = LookValue;

	ScopeSlider = MakeSensitivitySlider();
	UTextBlock* ScopeValue = nullptr;
	Column->AddChildToVerticalBox(BuildRow(LOCTEXT("ScopeSensitivity", "Scope sensitivity"), ScopeSlider, ScopeValue))->SetPadding(FMargin(0.f, 4.f, 0.f, 0.f));
	ScopeValueText = ScopeValue;

	LeftFireButton = MakeSwitch(LeftFireSwitch);
	UTextBlock* UnusedValue = nullptr;
	USizeBox* LeftFireSwitchBox = MakeSettingsSized(WidgetTree, LeftFireButton, SwitchHitWidth, SwitchHitHeight);
	UWidget* Row = BuildRow(LOCTEXT("LeftFire", "Left fire button"), LeftFireSwitchBox, UnusedValue);
	// The control column is wider than a switch: keep it its own size, at the column's start.
	if (USizeBoxSlot* SwitchSlot = Cast<USizeBoxSlot>(LeftFireSwitchBox->Slot))
	{
		SwitchSlot->SetHorizontalAlignment(HAlign_Left);
		SwitchSlot->SetVerticalAlignment(VAlign_Center);
	}
	Column->AddChildToVerticalBox(Row)->SetPadding(FMargin(0.f, 4.f, 0.f, 0.f));
	LeftFireRow = Row;

	// Loot: what walking over items takes by itself, two toggles to a line.
	UTextBlock* LootHeading = MakeText(WidgetTree, LOCTEXT("LootHeading", "Loot"), ETextStyle::Caption, MutedTextColor);
	Column->AddChildToVerticalBox(LootHeading)->SetPadding(FMargin(0.f, 18.f, 0.f, 0.f));
	const FText LootLabels[LootToggleCount] = {
		LOCTEXT("AutoPickup", "Pick up by walking over"), LOCTEXT("OnlyUsableAmmo", "Matching ammo only"),
		LOCTEXT("AutoAttachments", "Attachments that fit"), LOCTEXT("AutoHealing", "Healing items"), LOCTEXT("AutoThrowables", "Grenades"),
	};
	UHorizontalBox* Line = nullptr;
	for (int32 Index = 0; Index < LootToggleCount; ++Index)
	{
		if (Index % 2 == 0)
		{
			Line = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
			Column->AddChildToVerticalBox(Line);
		}
		int32 SwitchIndex = INDEX_NONE;
		UButton* Toggle = MakeSwitch(SwitchIndex);
		FirstLootSwitch = Index == 0 ? SwitchIndex : FirstLootSwitch;
		// The left switch of a line under the left-fire switch; the right one closes the line at the panel's edge.
		const bool bLeftOfLine = Index % 2 == 0;
		const float LabelWidth = bLeftOfLine ? SettingsLabelWidth : SettingsControlWidth + SettingsValueWidth - SwitchHitWidth * 2.f - LootLineGap;
		Line->AddChildToHorizontalBox(MakeSettingsSized(WidgetTree, MakeText(WidgetTree, LootLabels[Index], ETextStyle::Label, TextColor), LabelWidth))
			->SetVerticalAlignment(VAlign_Center);
		Line->AddChildToHorizontalBox(MakeSettingsSized(WidgetTree, Toggle, SwitchHitWidth, SwitchHitHeight))->SetPadding(FMargin(0.f, 0.f, bLeftOfLine ? LootLineGap : 0.f, 0.f));
		LootButtons.Add(Toggle);
	}

	UHorizontalBox* Actions = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	ResetButton = MakeButton(WidgetTree, LOCTEXT("Reset", "Reset"), EButtonStyle::Secondary, IronveilIcons::Replay, 220.f);
	Actions->AddChildToHorizontalBox(ResetButton)->SetPadding(FMargin(0.f, 0.f, 16.f, 0.f));
	DoneButton = MakeButton(WidgetTree, LOCTEXT("Done", "Done"), EButtonStyle::Primary, IronveilIcons::Check, 260.f);
	Actions->AddChildToHorizontalBox(DoneButton);
	UVerticalBoxSlot* ActionsSlot = Column->AddChildToVerticalBox(Actions);
	ActionsSlot->SetHorizontalAlignment(HAlign_Right);
	ActionsSlot->SetPadding(FMargin(0.f, 28.f, 0.f, 0.f));
}

void USettingsPanelWidget::SetSettings(const FIronveilControlSettings& Settings, bool bShowTouchOptions)
{
	Current = Settings;
	Current.Clamp();
	if (LeftFireRow)
	{
		LeftFireRow->SetVisibility(bShowTouchOptions ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	}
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
	bShowingValues = true;
	if (LookSlider)
	{
		LookSlider->SetValue(Current.LookSensitivity);
	}
	if (ScopeSlider)
	{
		ScopeSlider->SetValue(Current.ScopeSensitivity);
	}
	bShowingValues = false;

	if (LookValueText)
	{
		LookValueText->SetText(FormatMultiplier(Current.LookSensitivity));
	}
	if (ScopeValueText)
	{
		ScopeValueText->SetText(FormatMultiplier(Current.ScopeSensitivity));
	}
	ShowSwitch(LeftFireSwitch, Current.bLeftFireButton);
	for (int32 Index = 0; Index < LootButtons.Num(); ++Index)
	{
		// With pickup by walking off, the other choices have nothing to decide: they show off (their choice is kept).
		const bool bEnabled = Index == 0 || Current.Loot.bAutoPickup;
		ShowSwitch(FirstLootSwitch + Index, bEnabled && LootFlag(Index));
		LootButtons[Index]->SetIsEnabled(bEnabled);
		LootButtons[Index]->SetRenderOpacity(bEnabled ? 1.f : 0.4f);
	}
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

void USettingsPanelWidget::HandleLoot0() { ToggleLoot(0); }
void USettingsPanelWidget::HandleLoot1() { ToggleLoot(1); }
void USettingsPanelWidget::HandleLoot2() { ToggleLoot(2); }
void USettingsPanelWidget::HandleLoot3() { ToggleLoot(3); }
void USettingsPanelWidget::HandleLoot4() { ToggleLoot(4); }

void USettingsPanelWidget::ReportChange()
{
	ShowValues();
	OnChanged.Broadcast(Current);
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

void USettingsPanelWidget::HandleLeftFireClicked()
{
	Current.bLeftFireButton = !Current.bLeftFireButton;
	ReportChange();
}

void USettingsPanelWidget::HandleResetClicked()
{
	Current = FIronveilControlSettings();
	ReportChange();
}

void USettingsPanelWidget::HandleDoneClicked()
{
	OnDone.Broadcast();
}

void USettingsPanelWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);

	IronveilUIStyle::UpdatePressFeedback(LeftFireButton, InDeltaTime);
	for (UButton* Toggle : LootButtons)
	{
		IronveilUIStyle::UpdatePressFeedback(Toggle, InDeltaTime);
	}
	IronveilUIStyle::UpdatePressFeedback(ResetButton, InDeltaTime);
	IronveilUIStyle::UpdatePressFeedback(DoneButton, InDeltaTime);
	IronveilUIStyle::UpdatePressFeedback(CloseButton, InDeltaTime);

	for (int32 Index = 0; Index < SwitchKnobs.Num(); ++Index)
	{
		float& Slide = SwitchSlide[Index];
		Slide = FMath::FInterpTo(FMath::Max(Slide, 0.f), SwitchOn[Index] ? 1.f : 0.f, InDeltaTime, SwitchSlideSpeed);
		SwitchKnobs[Index]->SetRenderTranslation(FVector2D(Slide * SwitchTravel, 0.f));
	}
}

#undef LOCTEXT_NAMESPACE

#include "UI/SettingsPanelWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/ButtonSlot.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/SizeBox.h"
#include "Components/Slider.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "UI/IronveilUIResources.h"
#include "UI/IronveilUIStyle.h"

#define LOCTEXT_NAMESPACE "IronveilSettingsPanel"

namespace
{
	constexpr float SettingsLabelWidth = 300.f;
	constexpr float SettingsControlWidth = 340.f;
	constexpr float SettingsValueWidth = 90.f;
	constexpr float SettingsSliderStep = 0.05f;
	/** Fingers need a big thumb; this is its diameter in layout units. */
	constexpr float SettingsThumbSize = 40.f;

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

UWidget* USettingsPanelWidget::BuildRow(const FText& Label, UWidget* Control, UTextBlock*& OutValue)
{
	using namespace IronveilUIStyle;

	UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	Row->AddChildToHorizontalBox(MakeSettingsSized(WidgetTree, MakeText(WidgetTree, Label, ETextStyle::Label, TextColor), SettingsLabelWidth))
		->SetVerticalAlignment(VAlign_Center);
	Row->AddChildToHorizontalBox(MakeSettingsSized(WidgetTree, Control, SettingsControlWidth, 56.f))->SetVerticalAlignment(VAlign_Center);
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

	LookSlider = MakeSensitivitySlider();
	UTextBlock* LookValue = nullptr;
	Column->AddChildToVerticalBox(BuildRow(LOCTEXT("LookSensitivity", "Look sensitivity"), LookSlider, LookValue));
	LookValueText = LookValue;

	ScopeSlider = MakeSensitivitySlider();
	UTextBlock* ScopeValue = nullptr;
	Column->AddChildToVerticalBox(BuildRow(LOCTEXT("ScopeSensitivity", "Scope sensitivity"), ScopeSlider, ScopeValue))->SetPadding(FMargin(0.f, 14.f, 0.f, 0.f));
	ScopeValueText = ScopeValue;

	// A plain secondary button whose label is the current value, so a tap flips it.
	LeftFireButton = MakeButton(WidgetTree, FText::GetEmpty(), EButtonStyle::Secondary, 0, 160.f);
	LeftFireButton->ClearChildren();
	UTextBlock* LeftFireLabel = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Button, TextColor);
	if (UButtonSlot* LabelSlot = Cast<UButtonSlot>(LeftFireButton->AddChild(LeftFireLabel)))
	{
		LabelSlot->SetHorizontalAlignment(HAlign_Center);
		LabelSlot->SetVerticalAlignment(VAlign_Center);
	}
	LeftFireValueText = LeftFireLabel;
	UTextBlock* UnusedValue = nullptr;
	UWidget* Row = BuildRow(LOCTEXT("LeftFire", "Left fire button"), LeftFireButton, UnusedValue);
	Column->AddChildToVerticalBox(Row)->SetPadding(FMargin(0.f, 14.f, 0.f, 0.f));
	LeftFireRow = Row;

	// Loot: what walking over items takes by itself, two toggles to a line.
	UTextBlock* LootHeading = MakeText(WidgetTree, LOCTEXT("LootHeading", "Loot"), ETextStyle::Caption, MutedTextColor);
	Column->AddChildToVerticalBox(LootHeading)->SetPadding(FMargin(0.f, 22.f, 0.f, 6.f));
	const FText LootLabels[LootToggleCount] = {
		LOCTEXT("AutoPickup", "Pick up by walking over"), LOCTEXT("OnlyUsableAmmo", "Only ammo for my guns"),
		LOCTEXT("AutoAttachments", "Attachments that fit"), LOCTEXT("AutoHealing", "Healing items"), LOCTEXT("AutoThrowables", "Grenades"),
	};
	UHorizontalBox* Line = nullptr;
	for (int32 Index = 0; Index < LootToggleCount; ++Index)
	{
		if (Index % 2 == 0)
		{
			Line = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
			Column->AddChildToVerticalBox(Line)->SetPadding(FMargin(0.f, Index == 0 ? 0.f : 8.f, 0.f, 0.f));
		}
		UButton* Toggle = MakeButton(WidgetTree, FText::GetEmpty(), EButtonStyle::Secondary, 0, 100.f);
		Toggle->ClearChildren();
		UTextBlock* Value = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Button, TextColor);
		if (UButtonSlot* ValueSlot = Cast<UButtonSlot>(Toggle->AddChild(Value)))
		{
			ValueSlot->SetHorizontalAlignment(HAlign_Center);
			ValueSlot->SetVerticalAlignment(VAlign_Center);
		}
		Line->AddChildToHorizontalBox(MakeSettingsSized(WidgetTree, MakeText(WidgetTree, LootLabels[Index], ETextStyle::Label, TextColor), 250.f))
			->SetVerticalAlignment(VAlign_Center);
		Line->AddChildToHorizontalBox(MakeSettingsSized(WidgetTree, Toggle, 100.f, 48.f))->SetPadding(FMargin(0.f, 0.f, 15.f, 0.f));
		LootButtons.Add(Toggle);
		LootValues.Add(Value);
	}

	UHorizontalBox* Actions = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	ResetButton = MakeButton(WidgetTree, LOCTEXT("Reset", "Reset"), EButtonStyle::Secondary, IronveilIcons::Replay, 220.f);
	Actions->AddChildToHorizontalBox(ResetButton)->SetPadding(FMargin(0.f, 0.f, 16.f, 0.f));
	DoneButton = MakeButton(WidgetTree, LOCTEXT("Done", "Done"), EButtonStyle::Primary, IronveilIcons::Play, 260.f);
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
	if (LeftFireValueText)
	{
		LeftFireValueText->SetText(Current.bLeftFireButton ? LOCTEXT("On", "On") : LOCTEXT("Off", "Off"));
	}
	for (int32 Index = 0; Index < LootValues.Num(); ++Index)
	{
		LootValues[Index]->SetText(LootFlag(Index) ? LOCTEXT("On", "On") : LOCTEXT("Off", "Off"));
		// With pickup by walking off, the other choices have nothing to decide.
		LootButtons[Index]->SetIsEnabled(Index == 0 || Current.Loot.bAutoPickup);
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
}

#undef LOCTEXT_NAMESPACE

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Player/IronveilUserSettings.h"
#include "UI/InterfaceSettings.h"
#include "UI/IronveilUIStyle.h"
#include "SettingsPanelWidget.generated.h"

class UBorder;
class UButton;
class UProgressBar;
class UScrollBox;
class USizeBox;
class USlider;
class UTextBlock;
class UVerticalBox;
class UWidget;
class UWidgetSwitcher;

DECLARE_MULTICAST_DELEGATE_OneParam(FOnControlSettingsChanged, const FIronveilControlSettings& /*Settings*/);

/**
 * The settings, on three pages: the controls (and on touch screens the buttons' size, opacity and layout), what walking
 * over loot takes, and the picture and sound. The control and loot choices are reported as they happen, so they can be
 * felt at once, and AIronveilHUD hands them to the controller; the rest goes through UIronveilInterfaceSettings, which
 * puts them to work and keeps them on the device.
 */
UCLASS()
class IRONVEIL_API USettingsPanelWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	void SetSettings(const FIronveilControlSettings& Settings, bool bShowTouchOptions);
	/** The line under the panel's title: where the settings are kept, and whether the match goes on meanwhile. */
	void SetNote(const FText& Note);
	/** The pages, in the order of their tabs. */
	enum class EPage : uint8 { Controls, Loot, Picture, Count };
	void ShowPage(EPage Page);
	/** The screen where every touch control is dragged to its place. */
	void OpenLayoutEditor();
	/** The panel is being hidden, with or without Done (the match can end meanwhile): saves, and takes the layout screen with it. */
	void Leave();

	FOnControlSettingsChanged OnChanged;
	FSimpleMulticastDelegate OnDone;

protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;
	virtual void NativeDestruct() override;

private:
	/** A row of buttons of which one is chosen. */
	struct FChoice
	{
		TArray<UButton*> Buttons;
		TArray<int32> Values;
	};

	void BuildLayout();
	UWidget* BuildTabs();
	UWidget* BuildControlsPage();
	UWidget* BuildLootPage();
	UWidget* BuildPicturePage();
	/** A label, and Control filling the rest of the row; Value (may be null) stands at its end. */
	UWidget* BuildRow(const FText& Label, UWidget* Control, UTextBlock* Value = nullptr);
	/** A slider over a bar that fills up to its thumb; the bar goes into SliderFills. */
	UWidget* BuildSlider(USlider*& OutSlider, float Min, float Max, float Step);
	UTextBlock* MakeValueText();
	/** A label with an on/off switch at the row's end; OutIndex is its switch. */
	UWidget* BuildSwitchRow(const FText& Label, UButton*& OutButton, int32& OutIndex);
	UWidget* BuildChoiceRow(const FText& Label, const TArray<FText>& Names, const TArray<int32>& Values, TFunction<void(int32)> OnPicked, FChoice& OutChoice);
	void ShowChoice(const FChoice& Choice, int32 Value);
	/** Shows a switch's state: the track fills, and the knob slides over, when it is on. */
	void ShowSwitch(int32 Index, bool bOn);
	void ShowValues();
	void ReportChange();
	/** A change of the picture, sound or touch layout: put to work now, written to the device a moment after the last one. */
	void ChangeInterface(TFunctionRef<void(FIronveilInterfaceChoices&)> Change);
	void SaveInterface();

	UFUNCTION()
	void HandleLookChanged(float Value);

	UFUNCTION()
	void HandleScopeChanged(float Value);

	UFUNCTION()
	void HandleSizeChanged(float Value);

	UFUNCTION()
	void HandleOpacityChanged(float Value);

	UFUNCTION()
	void HandleVolumeChanged(float Value);

	UFUNCTION()
	void HandleResetClicked();

	UFUNCTION()
	void HandleDoneClicked();

	void ToggleLoot(int32 Index);
	/** The loot preference a toggle flips: auto pickup, ammo only for my weapons, attachments, healing, throwables. */
	bool& LootFlag(int32 Index);
	static constexpr int32 LootToggleCount = 5;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UTextBlock>> TabLabels;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UTextBlock>> TabIcons;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UBorder>> TabMarks;

	UPROPERTY(Transient)
	TObjectPtr<UWidgetSwitcher> Pages;

	/** Keeps the panel one size on every page. */
	UPROPERTY(Transient)
	TObjectPtr<USizeBox> PageBox;

	/** Holds the pages: with a thumb's room to every row the longest is taller than the panel. */
	UPROPERTY(Transient)
	TObjectPtr<UScrollBox> PageScroll;

	UPROPERTY(Transient)
	TObjectPtr<USlider> LookSlider;

	UPROPERTY(Transient)
	TObjectPtr<USlider> ScopeSlider;

	UPROPERTY(Transient)
	TObjectPtr<USlider> SizeSlider;

	UPROPERTY(Transient)
	TObjectPtr<USlider> OpacitySlider;

	UPROPERTY(Transient)
	TObjectPtr<USlider> VolumeSlider;

	/** The sliders' bars, by slider. */
	UPROPERTY(Transient)
	TMap<TObjectPtr<USlider>, TObjectPtr<UProgressBar>> SliderFills;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> LookValueText;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> ScopeValueText;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> SizeValueText;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> OpacityValueText;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> VolumeValueText;

	/** The rows only a touch screen has. */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UWidget>> TouchRows;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UButton>> LootButtons;

	/** Every button of the panel, for the press feedback. */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UButton>> AllButtons;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UObject>> ClickRelays;

	FButtonStyle ChoiceOpenStyle;
	FButtonStyle ChoiceChosenStyle;
	FChoice DetailChoice;
	FChoice ResolutionChoice;
	FChoice FrameRateChoice;

	/** The switches' parts, by switch index: the left fire button's, the loot toggles' (LootFlag order), the performance readout's. */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UBorder>> SwitchTracks;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UBorder>> SwitchKnobs;

	/** Each knob's place, 0 (off) to 1 (on), easing towards SwitchOn; below 0 until first shown, so it starts in place. */
	TArray<float> SwitchSlide;
	TArray<bool> SwitchOn;
	int32 LeftFireSwitch = INDEX_NONE;
	int32 SwiftTurnSwitch = INDEX_NONE;
	int32 AimFollowSwitch = INDEX_NONE;
	int32 FirstLootSwitch = INDEX_NONE;
	int32 VibrationSwitch = INDEX_NONE;
	int32 ReadoutSwitch = INDEX_NONE;

	UPROPERTY(Transient)
	TObjectPtr<UButton> ResetButton;

	UPROPERTY(Transient)
	TObjectPtr<UButton> DoneButton;

	UPROPERTY(Transient)
	TObjectPtr<UButton> CloseButton;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> NoteText;

	UPROPERTY(Transient)
	TObjectPtr<class UTouchLayoutEditorWidget> LayoutEditor;

	FIronveilControlSettings Current;
	EPage ShownPage = EPage::Controls;
	/** Counts down to writing the interface settings; below 0 when there is nothing to write. */
	float SaveDelay = -1.f;
	IronveilUIStyle::FSecondTap ResetTap;
	/** Set while values are pushed into the sliders, so that does not count as the player changing them. */
	bool bShowingValues = false;
};

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Player/IronveilUserSettings.h"
#include "SettingsPanelWidget.generated.h"

class UButton;
class USlider;
class UTextBlock;
class UWidget;

DECLARE_MULTICAST_DELEGATE_OneParam(FOnControlSettingsChanged, const FIronveilControlSettings& /*Settings*/);

/**
 * The control settings: look and scope sensitivity, and (on touch screens) the left fire button. Presentation only:
 * it reports changes as they happen (so they can be felt at once) and AIronveilHUD hands them to the controller.
 */
UCLASS()
class IRONVEIL_API USettingsPanelWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	void SetSettings(const FIronveilControlSettings& Settings, bool bShowTouchOptions);

	FOnControlSettingsChanged OnChanged;
	FSimpleMulticastDelegate OnDone;

protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

private:
	void BuildLayout();
	UWidget* BuildRow(const FText& Label, UWidget* Control, UTextBlock*& OutValue);
	USlider* MakeSensitivitySlider();
	void ShowValues();
	void ReportChange();

	UFUNCTION()
	void HandleLookChanged(float Value);

	UFUNCTION()
	void HandleScopeChanged(float Value);

	UFUNCTION()
	void HandleLeftFireClicked();

	UFUNCTION()
	void HandleResetClicked();

	/** The loot toggles, in the order of LootFlag. */
	UFUNCTION()
	void HandleLoot0();
	UFUNCTION()
	void HandleLoot1();
	UFUNCTION()
	void HandleLoot2();
	UFUNCTION()
	void HandleLoot3();
	UFUNCTION()
	void HandleLoot4();
	void ToggleLoot(int32 Index);
	/** The loot preference a toggle flips: auto pickup, ammo only for my weapons, attachments, healing, throwables. */
	bool& LootFlag(int32 Index);
	static constexpr int32 LootToggleCount = 5;

	UFUNCTION()
	void HandleDoneClicked();

	UPROPERTY(Transient)
	TObjectPtr<USlider> LookSlider;

	UPROPERTY(Transient)
	TObjectPtr<USlider> ScopeSlider;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> LookValueText;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> ScopeValueText;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> LeftFireValueText;

	UPROPERTY(Transient)
	TObjectPtr<UWidget> LeftFireRow;

	UPROPERTY(Transient)
	TObjectPtr<UButton> LeftFireButton;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UButton>> LootButtons;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UTextBlock>> LootValues;

	UPROPERTY(Transient)
	TObjectPtr<UButton> ResetButton;

	UPROPERTY(Transient)
	TObjectPtr<UButton> DoneButton;

	FIronveilControlSettings Current;
	/** Set while values are pushed into the sliders, so that does not count as the player changing them. */
	bool bShowingValues = false;
};

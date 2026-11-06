#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "GameModes/IronveilGameState.h"
#include "Player/IronveilUserSettings.h"
#include "Styling/SlateTypes.h"
#include "UI/IronveilUIMotion.h"
#include "MainMenuWidget.generated.h"

class UBorder;
class UButton;
class UImage;
class USettingsPanelWidget;
class UTextBlock;
class UWidget;

/**
 * The lobby, laid over the hero on the stage that AFrontendHUD sets up, in the battle-royale style: the player's card
 * top left; How to Play and Settings on the left; a match card on the right to choose the map (its picture, name and
 * description, from UIronveilSettings::PlayableMaps) and the mode (solo, which is free-for-all; teams; co-op); and a big Start button
 * bottom right naming the choice. Presentation only: AFrontendHUD reads the choice and starts the match.
 */
UCLASS()
class IRONVEIL_API UMainMenuWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	FSimpleMulticastDelegate OnStartMatchRequested;
	FSimpleMulticastDelegate OnQuitRequested;

	void SetPlayerName(const FText& Name);
	/** An index into UIronveilSettings::PlayableMaps (none when the list is empty). */
	int32 GetSelectedMap() const { return SelectedMap; }
	EIronveilTeamMode GetSelectedMode() const { return SelectedMode; }

protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeConstruct() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

private:
	void BuildDefaultLayout();
	UWidget* BuildPlayerCard();
	UWidget* BuildMatchCard();
	UWidget* BuildStartButton();
	UWidget* BuildHowToPlay();
	/** Fades and slides a widget in after Delay seconds, as part of the intro. */
	void AddIntro(UWidget* Widget, float Delay, float Distance = 48.f);
	void ShowSelection();
	void ShowPanel(UWidget* Panel);
	void HidePanels();
	void SelectMode(EIronveilTeamMode Mode);

	UFUNCTION()
	void HandleStartClicked();
	UFUNCTION()
	void HandleQuitClicked();
	UFUNCTION()
	void HandlePreviousMap();
	UFUNCTION()
	void HandleNextMap();
	UFUNCTION()
	void HandleFreeForAll();
	UFUNCTION()
	void HandleTeams();
	UFUNCTION()
	void HandleCoop();
	UFUNCTION()
	void HandleHowToPlay();
	UFUNCTION()
	void HandleSettings();
	UFUNCTION()
	void HandleClosePanel();
	void HandleSettingsChanged(const FIronveilControlSettings& Settings);
	void HandleSettingsDone();

	UPROPERTY(Transient)
	TObjectPtr<UButton> StartMatchButton;

	UPROPERTY(Transient)
	TObjectPtr<UButton> QuitButton;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> PlayerNameText;

	UPROPERTY(Transient)
	TObjectPtr<UImage> MapPicture;

	UPROPERTY(Transient)
	TObjectPtr<UWidget> MapPlaceholder;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> MapNameText;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> MapDescriptionText;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> MapCountText;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> ModeDescriptionText;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> MatchInfoText;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> StartDetailText;

	UPROPERTY(Transient)
	TObjectPtr<UButton> FreeForAllButton;

	UPROPERTY(Transient)
	TObjectPtr<UButton> TeamsButton;

	UPROPERTY(Transient)
	TObjectPtr<UButton> CoopButton;

	/** Every button, for the pressed feel. */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UButton>> AllButtons;

	/** A dim backdrop under an open panel, and the panels. */
	UPROPERTY(Transient)
	TObjectPtr<UWidget> PanelShade;

	UPROPERTY(Transient)
	TObjectPtr<UWidget> HowToPlayPanel;

	UPROPERTY(Transient)
	TObjectPtr<USettingsPanelWidget> SettingsPanel;

	FButtonStyle ChosenStyle;
	FButtonStyle OpenStyle;

	int32 SelectedMap = INDEX_NONE;
	EIronveilTeamMode SelectedMode = EIronveilTeamMode::FreeForAll;
	TOptional<FIronveilControlSettings> PendingSettings;

	struct FIntroItem
	{
		TWeakObjectPtr<UWidget> Widget;
		FUITween Tween;
		float Distance = 0.f;
	};
	TArray<FIntroItem> IntroItems;
};

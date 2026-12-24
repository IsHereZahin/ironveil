#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Characters/LobbyHeroAnimInstance.h"
#include "GameModes/IronveilGameState.h"
#include "Player/IronveilUserSettings.h"
#include "Styling/SlateTypes.h"
#include "UI/IronveilUIMotion.h"
#include "MainMenuWidget.generated.h"

class ALobbyHero;
class UBorder;
class UButton;
class UCanvasPanel;
class UImage;
class UIronveilProfile;
class ULobbyEmoteWheel;
class ULobbyStageInput;
class USettingsPanelWidget;
class UTextBlock;
class UTexture2D;
class UWidget;

/** Where the lobby's match search stands, as the Start button shows it. */
enum class ELobbyMatchState : uint8
{
	/** Ready: Start begins the countdown. */
	Idle,
	/** Counting down to the match while its map loads in the background; Start cancels. */
	Countdown,
	/** The countdown has run out and the map is still loading. */
	Deploying,
	/** Leaving for the match. */
	Leaving
};

/** What the Start button shows; AFrontendHUD hands it over every frame. */
struct FLobbyMatchView
{
	ELobbyMatchState State = ELobbyMatchState::Idle;
	float SecondsLeft = 0.f;
	float CountdownSeconds = 1.f;
	int32 PlayersFound = 1;
	int32 MatchSize = 16;
	/** 0 to 1, the map's background load. */
	float LoadProgress = 0.f;
};

/**
 * The lobby: the battle-royale home screen laid round the hero standing on the stage (ALobbyHero, from AFrontendHUD).
 *
 * - Top left: the wordmark, the player's name and level. Top right: the field manual, settings and, on a computer, quit.
 * - Bottom left: the daily operations and how far along they are.
 * - Bottom right: the map (opens the Map and Mode panel), the three modes, and Start under them. Start counts down on
 *   the button itself while AFrontendHUD loads the map behind it; tapping it again cancels.
 * - The open floor in the middle turns the hero (drag) or opens the emotes (tap them).
 *
 * Only what works is shown; a feature gets its place here when it is built. Presentation only: AFrontendHUD owns the
 * scene, the search and the travel.
 */
UCLASS()
class IRONVEIL_API UMainMenuWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	FSimpleMulticastDelegate OnStartMatchRequested;
	FSimpleMulticastDelegate OnCancelMatchRequested;
	FSimpleMulticastDelegate OnQuitRequested;

	void SetPlayerName(const FText& Name);
	void SetHero(ALobbyHero* InHero);

	/** An index into UIronveilSettings::PlayableMaps (none when the list is empty). */
	int32 GetSelectedMap() const { return SelectedMap; }
	EIronveilTeamMode GetSelectedMode() const { return SelectedMode; }

	void SetMatchView(const FLobbyMatchView& View);

	/** Everything slides off the screen, for the cut to the match. Takes OutroSeconds. */
	void PlayOutro();
	static constexpr float OutroSeconds = 0.55f;

	/** Development checks drive the screen with these (the ironveil.Lobby console command). */
	void RunTestAction(const TArray<FString>& Args);

protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeConstruct() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;
	virtual FReply NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent) override;

private:
	// Building.
	void BuildLayout();
	UWidget* BuildIdentity();
	UWidget* BuildTools();
	UWidget* BuildDailyOperations();
	UWidget* BuildMatchCard();
	UWidget* BuildStart();
	UWidget* BuildHint();
	UWidget* BuildNote();
	UWidget* BuildModeSelect();
	UWidget* BuildManual();
	UWidget* BuildQuitConfirm();
	/** The panel every dialog sits in, and its title row with the cross that closes it. */
	UBorder* MakeDialog(UWidget* Content);
	UWidget* MakeDialogHeader(const FText& Title);

	/** A button that runs Action when clicked, kept alive by this widget. */
	void OnClick(UButton* Button, TFunction<void()> Action);
	/** Slides and fades Widget in from Offset after Delay, as part of the intro; it leaves the same way. */
	void AddIntro(UWidget* Widget, float Delay, const FVector2D& Offset);

	// State shown.
	void ShowSelection();
	void ShowModeSelectChoice();
	void UpdateClocks();
	void UpdateStart(float DeltaSeconds);
	/** A short line at the top of the screen for a moment, when a touch cannot do what it asked. */
	void ShowNote(const FText& Text);
	void ShowPanel(UWidget* Panel);
	void HidePanels();
	bool IsPanelOpen() const;
	bool IsSearching() const { return MatchView.State != ELobbyMatchState::Idle; }

	// Actions.
	void SelectMode(EIronveilTeamMode Mode);
	void OpenModeSelect();
	void ConfirmModeSelect();
	void OpenSettings();
	void HandleStartPressed();
	void HandleSettingsChanged(const FIronveilControlSettings& Settings);
	void HandleSettingsDone();

	// The hero.
	void HandleStageDrag(float DeltaX);
	void HandleStageRelease(float VelocityX);
	void HandleStageTap(const FVector2D& Position, const FVector2D& Size);
	void HandleEmotePicked(ELobbyEmote Emote);
	void OpenEmotes(const FVector2D& Position, const FVector2D& Size);
	void DismissHint();

	UPROPERTY(Transient)
	TWeakObjectPtr<ALobbyHero> Hero;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UObject>> ClickRelays;

	/** Every button, for the pressed feel. */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UButton>> AllButtons;

	UPROPERTY(Transient)
	TObjectPtr<ULobbyStageInput> Stage;

	UPROPERTY(Transient)
	TObjectPtr<ULobbyEmoteWheel> EmoteWheel;

	/** The player's progress on this device (level, Iron, the day's operations), read once when the lobby is built. */
	UPROPERTY(Transient)
	TObjectPtr<UIronveilProfile> Profile;

	// The player's card.
	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> PlayerNameText;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> OperationsResetText;

	// The match card.
	UPROPERTY(Transient)
	TObjectPtr<UImage> MapPicture;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> MapMark;

	/** The chevron on the map card, gone while a match is on its way. */
	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> MapNextMark;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> MapNameText;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> MapFactsText;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UTextBlock>> ModeChipLabels;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UWidget>> ModeChipMarks;

	/** The row of them, which steps back while a match is being joined and the mode can no longer change. */
	UPROPERTY(Transient)
	TObjectPtr<UWidget> ModeStrip;

	// Start.
	UPROPERTY(Transient)
	TObjectPtr<UButton> StartButton;

	UPROPERTY(Transient)
	TObjectPtr<UWidget> StartIdleContent;

	UPROPERTY(Transient)
	TObjectPtr<UWidget> StartCountdownContent;

	UPROPERTY(Transient)
	TObjectPtr<UWidget> StartDeployContent;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> CountdownText;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> CountdownPlayersText;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> DeployDetailText;

	UPROPERTY(Transient)
	TObjectPtr<UWidget> StartProgress;

	// Hint and note.
	UPROPERTY(Transient)
	TObjectPtr<UWidget> Hint;

	UPROPERTY(Transient)
	TObjectPtr<UWidget> Note;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> NoteText;

	// Panels.
	UPROPERTY(Transient)
	TObjectPtr<UWidget> PanelShade;

	UPROPERTY(Transient)
	TObjectPtr<UWidget> ModeSelectPanel;

	UPROPERTY(Transient)
	TObjectPtr<UWidget> ManualPanel;

	UPROPERTY(Transient)
	TObjectPtr<UWidget> QuitPanel;

	UPROPERTY(Transient)
	TObjectPtr<USettingsPanelWidget> SettingsPanel;

	/** The Map and Mode panel's map cards and mode rows, with the rows' player counts. */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UButton>> MapCards;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UButton>> ModeRows;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UTextBlock>> ModeRowPlayers;

	FButtonStyle StartIdleStyle;
	FButtonStyle StartBusyStyle;
	FButtonStyle CardOpenStyle;
	FButtonStyle CardChosenStyle;

	int32 SelectedMap = INDEX_NONE;
	EIronveilTeamMode SelectedMode = EIronveilTeamMode::FreeForAll;
	/** The Map and Mode panel's choice until Confirm. */
	int32 PendingMap = INDEX_NONE;
	EIronveilTeamMode PendingMode = EIronveilTeamMode::FreeForAll;
	TOptional<FIronveilControlSettings> PendingSettings;

	FLobbyMatchView MatchView;
	/** Whether Start wears its dark searching style rather than the mint ready one. */
	bool bStartShowsBusy = false;
	int32 ShownCountdown = INDEX_NONE;
	float CountdownPop = 0.f;
	double ScreenSeconds = 0.0;

	float NoteSeconds = 0.f;
	float HintOpacity = 1.f;
	bool bHintDismissed = false;
	float ClockSeconds = 0.f;

	struct FIntroItem
	{
		TWeakObjectPtr<UWidget> Widget;
		FUITween Tween;
		FVector2D Offset = FVector2D::ZeroVector;
	};
	TArray<FIntroItem> IntroItems;
	FUITween Outro = FUITween(OutroSeconds);
	bool bLeaving = false;
};

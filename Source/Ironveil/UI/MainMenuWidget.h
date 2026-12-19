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

/** The parts of the full game that are not built yet; picking one shows a "Coming Soon" note instead of a screen. */
enum class ELobbyFeature : uint8
{
	Profile,
	Armory,
	Operators,
	Store,
	Currency,
	VeilPass,
	Events,
	Missions,
	Inbox,
	Friends,
	Squad,
	Ranked,
	IronRounds,
	Training,
	/** Not a feature: the map and mode are locked while a match search runs. */
	SearchLocked
};

/**
 * The lobby: the battle-royale home screen laid round the hero standing on the stage (ALobbyHero, from AFrontendHUD).
 *
 * - Top: the player's card (callsign, rank, level), the main sections (Play, Armory, Operators, Store, Veil Pass), the
 *   currencies and the inbox, friends, settings and quit buttons.
 * - Left: live content: the event carousel, the daily operations, the season pass, the field manual.
 * - Right: the match: map and mode (switched on the card, or in the Select Mode panel), and Start at the bottom. Start
 *   counts down on the button itself while AFrontendHUD loads the map behind it; tapping it again cancels.
 * - Bottom left: the squad's slots. The open floor in the middle turns the hero (drag) or opens the emotes (tap them).
 *
 * Sections not built yet answer with a short "Coming Soon" note. Presentation only: AFrontendHUD owns the scene, the
 * search and the travel.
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
	UWidget* BuildSections();
	UWidget* BuildWallet();
	UWidget* BuildEventCarousel();
	UWidget* BuildDailyOperations();
	UWidget* BuildSeasonPass();
	UWidget* BuildManualLink();
	UWidget* BuildSquad();
	UWidget* BuildMatchCard();
	UWidget* BuildStart();
	UWidget* BuildHint();
	UWidget* BuildToast();
	UWidget* BuildModeSelect();
	UWidget* BuildManual();
	UWidget* BuildQuitConfirm();

	/** A button that runs Action when clicked, kept alive by this widget. */
	void OnClick(UButton* Button, TFunction<void()> Action);
	/** Slides and fades Widget in from Offset after Delay, as part of the intro; it leaves the same way. */
	void AddIntro(UWidget* Widget, float Delay, const FVector2D& Offset);

	// State shown.
	void ShowSelection();
	void ShowEvent(int32 Index);
	void ShowModeSelectChoice();
	void UpdateClocks();
	void UpdateStart(float DeltaSeconds);
	void ShowComingSoon(ELobbyFeature Feature);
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

	// The event carousel.
	UPROPERTY(Transient)
	TObjectPtr<UWidget> EventContent;

	UPROPERTY(Transient)
	TObjectPtr<UImage> EventPicture;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> EventEmblem;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> EventTagText;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> EventTitleText;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> EventLineText;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> EventTimerText;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UWidget>> EventPips;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> OperationsResetText;

	// The match card.
	UPROPERTY(Transient)
	TObjectPtr<UImage> MapPicture;

	UPROPERTY(Transient)
	TObjectPtr<UWidget> MapPlaceholder;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> MapNameText;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> MapFactsText;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> ModeDescriptionText;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UButton>> ModeChips;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UTextBlock>> ModeChipLabels;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UWidget>> ModeChipMarks;

	// Start.
	UPROPERTY(Transient)
	TObjectPtr<UButton> StartButton;

	UPROPERTY(Transient)
	TObjectPtr<UWidget> StartFrame;

	UPROPERTY(Transient)
	TObjectPtr<UWidget> StartIdleContent;

	UPROPERTY(Transient)
	TObjectPtr<UWidget> StartCountdownContent;

	UPROPERTY(Transient)
	TObjectPtr<UWidget> StartDeployContent;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> StartDetailText;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> CountdownText;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> CountdownPlayersText;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> DeployDetailText;

	UPROPERTY(Transient)
	TObjectPtr<UWidget> StartProgress;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> StatusText;

	UPROPERTY(Transient)
	TObjectPtr<UWidget> StatusDot;

	// Hint and toast.
	UPROPERTY(Transient)
	TObjectPtr<UWidget> Hint;

	UPROPERTY(Transient)
	TObjectPtr<UWidget> Toast;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> ToastTitleText;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> ToastLineText;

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

	/** The settings panel in the corner brackets the other lobby dialogs wear; this is what opens and closes. */
	UPROPERTY(Transient)
	TObjectPtr<UWidget> SettingsFrame;

	/** The Select Mode panel's map cards and mode rows, with the rows' radio marks and player counts. */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UButton>> MapCards;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UButton>> ModeRows;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UWidget>> ModeRowMarks;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UTextBlock>> ModeRowPlayers;

	FButtonStyle StartIdleStyle;
	FButtonStyle StartBusyStyle;
	FButtonStyle ChipOpenStyle;
	FButtonStyle ChipChosenStyle;
	FButtonStyle CardOpenStyle;
	FButtonStyle CardChosenStyle;

	int32 SelectedMap = INDEX_NONE;
	EIronveilTeamMode SelectedMode = EIronveilTeamMode::FreeForAll;
	/** The Select Mode panel's choice until Confirm. */
	int32 PendingMap = INDEX_NONE;
	EIronveilTeamMode PendingMode = EIronveilTeamMode::FreeForAll;
	TOptional<FIronveilControlSettings> PendingSettings;

	FLobbyMatchView MatchView;
	/** Whether Start wears its dark searching style rather than the amber ready one. */
	bool bStartShowsBusy = false;
	int32 ShownCountdown = INDEX_NONE;
	float CountdownPop = 0.f;
	double ScreenSeconds = 0.0;

	int32 EventIndex = 0;
	float EventSeconds = 0.f;
	/** 1 to 0 as an event slide fades out, then back up as the next one fades in. */
	float EventFade = 1.f;
	int32 PendingEvent = INDEX_NONE;

	float ToastSeconds = 0.f;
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

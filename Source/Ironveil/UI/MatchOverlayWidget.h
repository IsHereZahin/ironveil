#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "UI/IronveilUIMotion.h"
#include "UI/IronveilUIStyle.h"
#include "UI/MatchRewardsWidget.h"
#include "UI/ScoreboardWidget.h"
#include "UI/SettingsPanelWidget.h"
#include "UObject/SoftObjectPath.h"
#include "MatchOverlayWidget.generated.h"

class UBorder;
class UButton;
class UImage;
class UScaleBox;
class USizeBox;
class UTextBlock;
class UWidget;

UENUM()
enum class EMatchOverlayMode : uint8
{
	Hidden,
	PreMatch,
	Menu,
	Results
};

/** What the results screen shows for the local player. */
struct FMatchResultsView
{
	bool bVictory = false;
	/** The match ended without a winner (both sides gone, or level when time ran out). */
	bool bDraw = false;
	/** False for someone who joined mid-match and only watched. */
	bool bParticipant = true;
	bool bFreeForAll = false;
	/** This player was knocked out before the end (not standing when the match finished). */
	bool bEliminated = false;
	/** This player may start the next match (standalone, or the listen-server host). */
	bool bCanRestart = true;
	/** A listen-server client: the host starts the next match. */
	bool bWaitingForHost = false;
	/** 0 when not known yet (it can replicate after the match ends). */
	int32 Placement = 0;
	int32 ParticipantCount = 0;
	int32 Eliminations = 0;
	/** What this player's hits took off others, and how many of those hits were to the head, as this machine was told of them. */
	int32 Damage = 0;
	int32 Headshots = 0;
	/** Who or what put the player out, with the weapon's pictogram and "Assault Rifle · 42 m"; empty for one still standing. */
	FText EliminatedBy;
	FText EliminatedByDetail;
	TCHAR EliminatedByGlyph = 0;
	/** From the match's start to the player's elimination, or to the end for someone still standing. */
	int32 SurvivedSeconds = 0;
	/** The map's photograph, to stand behind the results; empty keeps the dimmed match. */
	FSoftObjectPath View;
	/** The match pays XP and Iron (a participant's, off the free-roam maps): the Experience panel keeps its place. */
	bool bEarnsRewards = false;
	/** Unset until the profile has been given this match; the Experience panel shows once it is set. */
	TOptional<FMatchRewardsView> Rewards;
};

/** What the lobby shows while a dedicated server gathers players. */
struct FLobbyView
{
	/** Mode and map, e.g. "Free-for-All · Test Range". */
	FText Heading;
	/** "Waiting for 1 more player" or "Match starts in 12". */
	FText Status;
	/** Still short of the players needed: shows the spinner. */
	bool bWaiting = false;
	FScoreboardView Roster;
};

/**
 * Full-screen match overlay: the lobby and pre-match countdown, the in-match menu and the results screen (with its
 * scoreboard). Presentation only: buttons raise events that AIronveilHUD turns into controller requests.
 */
UCLASS()
class IRONVEIL_API UMatchOverlayWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	void ShowPreMatch(int32 SecondsRemaining);
	/** Before the final countdown, while a dedicated server gathers players. Call every frame; it only redraws changes. */
	void ShowLobby(const FLobbyView& View);
	void ShowMenu(bool bCanRestart);
	/** The control settings over the match (an interactive Menu-mode screen). */
	void ShowSettings(const FIronveilControlSettings& Settings, bool bShowTouchOptions);
	void ShowResults(const FMatchResultsView& Results);
	/** The results screen's table. Call while the results are up; it only redraws changes. */
	void SetResultsScoreboard(const FScoreboardView& View);
	/** "Next match in N s" under the results; negative hides it. */
	void SetNextMatchCountdown(int32 SecondsRemaining);
	void Hide();

	EMatchOverlayMode GetMode() const { return Mode; }

	/** True while the overlay wants the mouse (menu and results). */
	bool IsInteractive() const { return Mode == EMatchOverlayMode::Menu || Mode == EMatchOverlayMode::Results; }

	FSimpleMulticastDelegate OnResumeRequested;
	FSimpleMulticastDelegate OnRestartRequested;
	FSimpleMulticastDelegate OnMainMenuRequested;
	FSimpleMulticastDelegate OnQuitRequested;
	/** The menu's Settings button. */
	FSimpleMulticastDelegate OnSettingsRequested;
	FOnControlSettingsChanged OnSettingsChanged;
	FSimpleMulticastDelegate OnSettingsClosed;

protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

private:
	enum class EScreen : uint8
	{
		None,
		Lobby,
		Countdown,
		Menu,
		Settings,
		Results
	};

	void BuildDefaultLayout();
	/** Shrinks the sheet, never enlarges it, so a column taller than the screen (16 results rows) still fits whole. */
	void FitSheetToScreen();
	/** Placement, result, eliminations and time survived across the top, the Experience panel under them. */
	UWidget* BuildResultsSummary();
	/** The results' actions in one row, the main one last (nearest the right thumb). */
	UWidget* BuildResultsButtons();
	void SetTitle(const FText& Title);
	/** Asks for the photograph once, in the background: the results never wait for it. */
	void LoadResultsView(const FSoftObjectPath& Path);
	void UpdateBackdrop();
	/** Shows the parts each screen uses and plays the entrance when the screen changes. */
	void ApplyScreen(EScreen NewScreen, EMatchOverlayMode NewMode);
	void UpdateResultsCountUp();
	void SetStatus(const FText& Status);

	/** A finger came down on one of the results' buttons. */
	UFUNCTION()
	void HandleResultsPressed();

	/** Whether the tap that has just ended began before the results' buttons take any. */
	bool IsEarlyResultsTap() const;

	UFUNCTION()
	void HandleResumeClicked();

	UFUNCTION()
	void HandleRestartClicked();

	UFUNCTION()
	void HandleMainMenuClicked();

	UFUNCTION()
	void HandleQuitClicked();

	UFUNCTION()
	void HandleScoreboardClicked();

	UFUNCTION()
	void HandleSummaryClicked();

	UFUNCTION()
	void HandleSettingsClicked();

	void HandleSettingsChanged(const FIronveilControlSettings& Settings);
	void HandleSettingsDone();

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UBorder> Backdrop;

	/** The map's photograph behind the results, filling the screen whatever its shape; hidden until it has loaded. */
	UPROPERTY(Transient)
	TObjectPtr<UScaleBox> ResultsView;

	UPROPERTY(Transient)
	TObjectPtr<UImage> ResultsViewImage;

	bool bResultsViewAsked = false;
	bool bResultsViewReady = false;

	/** The match menu: its shade from the left edge, and its column. */
	UPROPERTY(Transient)
	TObjectPtr<UImage> MenuShade;

	UPROPERTY(Transient)
	TObjectPtr<UWidget> MenuColumn;

	/** The centred column of every other screen; scaled down when it is taller than the screen (a full results table). */
	UPROPERTY(Transient)
	TObjectPtr<UWidget> Sheet;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> TitleText;

	/** The countdown number, or the player count while waiting. */
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> SubtitleText;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> DetailText;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UButton> ResumeButton;

	/** In the match menu. */
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UButton> RestartButton;

	/** On the results screen; also requests a restart. */
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UButton> PlayAgainButton;

	/** The results' own Main menu and Quit, in their row of buttons; the menu keeps MainMenuButton and QuitButton. */
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UButton> ResultsMainMenuButton;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UButton> ResultsQuitButton;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UButton> MainMenuButton;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UButton> QuitButton;

	/** In the match menu: opens the control settings. */
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UButton> SettingsButton;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<USettingsPanelWidget> SettingsPanel;

	/** On the results screen: swaps the summary for the scoreboard, and back. */
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UButton> ScoreboardButton;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UButton> SummaryButton;

	/** The lobby roster, and the results scoreboard. */
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UScoreboardWidget> Roster;

	/** Under the results: when the next match starts, or who starts it. */
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> StatusText;

	UPROPERTY(Transient)
	TObjectPtr<UWidget> ContentColumn;

	UPROPERTY(Transient)
	TObjectPtr<UImage> Spinner;

	/** The results' summary: how it went, over the Experience panel. */
	UPROPERTY(Transient)
	TObjectPtr<UWidget> SummaryBody;

	/** Sets the summary's width, once the screen's is known. */
	UPROPERTY(Transient)
	TObjectPtr<USizeBox> ResultsBox;

	UPROPERTY(Transient)
	TObjectPtr<UMatchRewardsWidget> RewardsPanel;

	/** The results' actions, in one row under the summary. */
	UPROPERTY(Transient)
	TObjectPtr<UWidget> ResultsButtons;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> ResultsTitleText;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> ResultsDetailText;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> SurvivedValue;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> PlacementValue;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> EliminationsValue;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> DamageValue;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> HeadshotsValue;

	/** Who put the player out, at the right of the headline; away for a survivor. */
	UPROPERTY(Transient)
	TObjectPtr<UWidget> EliminatedByBlock;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> EliminatedByName;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> EliminatedByIcon;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> EliminatedByText;

	EMatchOverlayMode Mode = EMatchOverlayMode::Hidden;
	EScreen Screen = EScreen::None;
	FUITween EntranceTween = FUITween(0.2f);
	FUITween CountdownPop = FUITween(0.45f);
	FUITween CountUpTween = FUITween(0.6f, 0.2f);
	int32 ShownCountdown = INDEX_NONE;
	int32 ShownNextMatchSeconds = INDEX_NONE;
	FMatchResultsView ShownResults;
	float SpinnerAngle = 0.f;
	/** Restart and Main menu both end the running match. */
	IronveilUIStyle::FSecondTap EndMatchTap;
	bool bLobbyWaiting = false;
	bool bMenuCanRestart = true;
	bool bResultsShowScoreboard = false;
	/** Until the results' buttons take a tap. */
	float ResultsSettleLeft = 0.f;
	/** The finger on them came down before that: its tap does nothing, whenever it ends. */
	bool bResultsPressedEarly = false;
};

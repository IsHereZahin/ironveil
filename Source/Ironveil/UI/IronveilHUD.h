#pragma once

#include "CoreMinimal.h"
#include "GameFramework/HUD.h"
#include "UI/IronveilHUDWidget.h"
#include "UI/MatchOverlayWidget.h"
#include "IronveilHUD.generated.h"

class AIronveilGameState;
class AIronveilPlayerController;
class UBagScreenWidget;
class UItemDefinition;
class UTouchHUDWidget;
struct FBagView;
struct FCombatFeedback;
struct FIronveilControlSettings;
struct FEliminationReport;

/**
 * Local-only UI root for a match and the presenter between gameplay and widgets: it reads character, weapon and
 * match state, turns events into feedback, decides which overlay is up, and owns the input mode (game vs. UI).
 * Widgets never touch gameplay; gameplay never touches widgets.
 */
UCLASS()
class IRONVEIL_API AIronveilHUD : public AHUD
{
	GENERATED_BODY()

public:
	AIronveilHUD();

	virtual void Tick(float DeltaSeconds) override;

	void ToggleMatchMenu();
	/** The settings screen, over the match. From the menu it returns to the menu; from the touch gear, to the game. */
	void OpenSettings(bool bFromMenu);

	/** The scoreboard shows while held (keyboard) or toggled on (gamepad, touch). */
	void SetScoreboardHeld(bool bHeld);
	void ToggleScoreboard();

	/** True while an overlay (pre-match, menu, results) or the bag screen owns the screen. */
	bool IsBlockingGameplayInput() const;

	/** The backpack screen: opens while alive in a match, closes on a second press. */
	void ToggleBag();
	bool IsBagOpen() const;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void DrawHUD() override;

private:
	AIronveilPlayerController* GetIronveilController() const;
	void BindToGameState();
	FIronveilHUDViewData GatherViewData() const;
	/** Every participant, grouped by team (or one ranked list in free-for-all); bLobby gives the roster style. */
	FScoreboardView GatherScoreboard(bool bLobby) const;
	FLobbyView GatherLobbyView() const;
	/** Standalone players and listen-server hosts run the match; the clients of a server do not. */
	bool CanRequestRestart() const;
	void UpdateScoreboard(float DeltaSeconds);
	void UpdateOverlay();
	void ShowResults();
	void ApplyInputMode(bool bInteractive);
	FBagView GatherBagView() const;
	void CloseBag();
	void HandleBagDrop(TSubclassOf<UItemDefinition> Item, int32 Count);
	void HandleBagUse(TSubclassOf<UItemDefinition> Item);
	void ShowTouchControls(APlayerController* PlayerController);

	void HandleHitConfirmed(const FCombatFeedback& Feedback);
	void HandleDamageTaken(const FCombatFeedback& Feedback);
	void HandleElimination(const FEliminationReport& Report);
	void HandleResume();
	void HandleRestart();
	void HandleMainMenu();
	void HandleQuit();
	void HandleSettingsRequested();
	void HandleSettingsChanged(const FIronveilControlSettings& Settings);
	void HandleSettingsClosed();

	/**
	 * Teams and co-op: a marker over every living teammate, as battle royales show them, so teammates stand out at
	 * any range. Free-for-all has no teammates. Drawn on the canvas, under the widgets.
	 */
	void DrawTeammateMarkers();
	/** While the local player aims a grenade: the path it would fly, and a ring the size of its blast where it lands. */
	void DrawThrowArc();

	UPROPERTY(EditDefaultsOnly, Category = "UI")
	TSubclassOf<UIronveilHUDWidget> HUDWidgetClass;

	/** Teammates closer than this also show their name over the marker. */
	UPROPERTY(EditDefaultsOnly, Category = "UI", meta = (ClampMin = "0.0", Units = "cm"))
	float TeammateNameRange = 6000.f;

	UPROPERTY(EditDefaultsOnly, Category = "UI")
	TSubclassOf<UMatchOverlayWidget> OverlayWidgetClass;

	UPROPERTY(Transient)
	TObjectPtr<UIronveilHUDWidget> HUDWidget;

	UPROPERTY(Transient)
	TObjectPtr<UMatchOverlayWidget> OverlayWidget;

	/** Only on touch devices (see IronveilTouchControls::ShouldShow). */
	UPROPERTY(Transient)
	TObjectPtr<UTouchHUDWidget> TouchWidget;

	UPROPERTY(Transient)
	TObjectPtr<UBagScreenWidget> BagWidget;

	TWeakObjectPtr<AIronveilGameState> BoundGameState;
	FDelegateHandle EliminationHandle;
	FString ShownResultsSignature;
	/** For the damage-direction arc. */
	FVector LastDamageSource = FVector::ZeroVector;
	bool bHasLastDamageSource = false;
	bool bMenuRequested = false;
	/** The settings were opened from the menu, so closing them goes back there. */
	bool bSettingsReturnToMenu = false;
	bool bInteractiveInputApplied = false;
	bool bScoreboardHeld = false;
	bool bScoreboardToggled = false;
	float ScoreboardRefreshTimeLeft = 0.f;
};

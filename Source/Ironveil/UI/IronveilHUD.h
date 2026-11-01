#pragma once

#include "CoreMinimal.h"
#include "GameFramework/HUD.h"
#include "UI/IronveilHUDWidget.h"
#include "IronveilHUD.generated.h"

class AIronveilGameState;
class AIronveilPlayerController;
class UMatchOverlayWidget;
class UTouchControlLabelsWidget;
struct FCombatFeedback;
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

	/** True while an overlay (pre-match, menu, results) owns the screen. */
	bool IsBlockingGameplayInput() const;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	AIronveilPlayerController* GetIronveilController() const;
	void BindToGameState();
	FIronveilHUDViewData GatherViewData() const;
	void UpdateOverlay();
	void ShowResults();
	void ApplyInputMode(bool bInteractive);
	void ShowTouchControls(APlayerController* PlayerController);

	void HandleHitConfirmed(const FCombatFeedback& Feedback);
	void HandleDamageTaken(const FCombatFeedback& Feedback);
	void HandleElimination(const FEliminationReport& Report);
	void HandleResume();
	void HandleRestart();
	void HandleMainMenu();
	void HandleQuit();

	UPROPERTY(EditDefaultsOnly, Category = "UI")
	TSubclassOf<UIronveilHUDWidget> HUDWidgetClass;

	UPROPERTY(EditDefaultsOnly, Category = "UI")
	TSubclassOf<UMatchOverlayWidget> OverlayWidgetClass;

	UPROPERTY(Transient)
	TObjectPtr<UIronveilHUDWidget> HUDWidget;

	UPROPERTY(Transient)
	TObjectPtr<UMatchOverlayWidget> OverlayWidget;

	/** Only on touch devices (see IronveilTouchControls::ShouldShow). */
	UPROPERTY(Transient)
	TObjectPtr<UTouchControlLabelsWidget> TouchLabelsWidget;

	TWeakObjectPtr<AIronveilGameState> BoundGameState;
	FDelegateHandle EliminationHandle;
	FString ShownResultsSignature;
	/** For the damage-direction arc. */
	FVector LastDamageSource = FVector::ZeroVector;
	bool bHasLastDamageSource = false;
	bool bMenuRequested = false;
	bool bInteractiveInputApplied = false;
};

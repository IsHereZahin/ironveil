#pragma once

#include "CoreMinimal.h"
#include "Combat/CombatFeedback.h"
#include "GameFramework/PlayerController.h"
#include "IronveilPlayerController.generated.h"

class AIronveilCharacter;
class AIronveilHUD;
class UInventoryComponent;
class UIronveilInputConfig;
struct FDamageResult;
struct FInputActionValue;

DECLARE_MULTICAST_DELEGATE_OneParam(FCombatFeedbackEvent, const FCombatFeedback& /*Feedback*/);

/**
 * A human participant. Binds input and translates it into character intents, re-broadcasts combat feedback for
 * the HUD, and carries requests (restart, leave) to the rules. Owns the participant's inventory, which therefore
 * replicates to this player only.
 */
UCLASS(config = Game)
class IRONVEIL_API AIronveilPlayerController : public APlayerController, public ICombatFeedbackReceiver
{
	GENERATED_BODY()

public:
	AIronveilPlayerController();

	UInventoryComponent* GetInventory() const { return Inventory; }

	// ICombatFeedbackReceiver. Called on the server and forwarded to the owning client.
	virtual void ReceiveHitConfirmed(const FDamageResult& Result) override;
	virtual void ReceiveDamageTaken(const FDamageResult& Result) override;

	// Exec as well, so the same requests can be made from the console (unattended network tests).
	/** Sent to the server; the game mode decides whether a restart is allowed. Phase 4 adds host/vote rules. */
	UFUNCTION(Exec)
	void RequestRestartMatch();
	/** Leaves the match. On a listen server the host's game is the match, so every client returns to the menu too. */
	UFUNCTION(Exec)
	void ReturnToMainMenu();
	void QuitToDesktop();

	/** Engine path used when the host leaves; routed through IronveilTravel so the configured frontend map is used. */
	virtual void ClientReturnToMainMenuWithTextReason_Implementation(const FText& ReturnReason) override;

	virtual void PreClientTravel(const FString& PendingURL, ETravelType TravelType, bool bIsSeamlessTravel) override;

	/** Releases held actions (fire, aim, sprint) when UI takes over input mid-press. */
	void ReleaseCharacterInputs();

	/** True while this player has no living character of their own: eliminated, or waiting for the next match. */
	bool IsWithoutLivingCharacter() const;

	/** Local client only. */
	FCombatFeedbackEvent OnHitConfirmed;
	FCombatFeedbackEvent OnDamageTaken;

	/** Touches the on-screen controls do not capture: a drag on the right of the screen turns the view. */
	virtual bool InputTouch(const FTouchId TouchId, const ETouchType::Type Type, const FVector2D& TouchLocation, const float Force, const uint64 Timestamp) override;

protected:
	virtual void SetupInputComponent() override;
	virtual void AcknowledgePossession(APawn* P) override;

private:
	/** Development builds: runs the timed console commands in ironveil.TestCommands for this life's pawn. */
	void ScheduleTestCommands();
	UIronveilInputConfig* ResolveInputConfig();
	AIronveilHUD* GetIronveilHUD() const;
	bool IsGameplayInputAllowed() const;

	/** The possessed character when gameplay input is allowed, otherwise null. */
	AIronveilCharacter* GetControllableCharacter() const;

	void HandleMove(const FInputActionValue& Value);
	void HandleLook(const FInputActionValue& Value);
	void HandleJumpStarted();
	void HandleJumpCompleted();
	void HandleSprintStarted();
	void HandleSprintCompleted();
	void HandleAimStarted();
	void HandleAimCompleted();
	void HandleFireStarted();
	void HandleFireCompleted();
	void HandleReload();
	void HandleMenu();
	void HandleAimToggle();
	void HandleSprintToggle();
	void HandleScoreboardStarted();
	void HandleScoreboardCompleted();
	void HandleScoreboardToggle();
	void HandleNextWeapon();
	void HandleEquipPrimary();
	void HandleEquipSidearm();
	void HandleInteract();
	void HandleHeal();
	void HandleCrouch();
	void HandleZoom();
	/** Turning slows with the scope's magnification, so aim feels the same at every zoom. */
	float GetLookScale() const;
	bool HandleLookTouch(const FTouchId TouchId, ETouchType::Type Type, const FVector2D& TouchLocation);

	/** Without a living character, Fire watches the next living player and Aim the previous one. */
	void RequestSpectateCycle(int32 Direction);

	UFUNCTION(Server, Reliable)
	void ServerSpectateCycle(int8 Direction);

	// Cosmetic feedback, so unreliable: a lost hit marker is not worth a resend.
	UFUNCTION(Client, Unreliable)
	void ClientHitConfirmed(const FCombatFeedback& Feedback);

	UFUNCTION(Client, Unreliable)
	void ClientDamageTaken(const FCombatFeedback& Feedback);

	UFUNCTION(Server, Reliable)
	void ServerRequestRestart();

	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UInventoryComponent> Inventory;

	/** Optional authored input (DA_InputConfig). Left empty, UIronveilInputConfig::CreateDefault is used. */
	UPROPERTY(EditDefaultsOnly, Category = "Input")
	TObjectPtr<UIronveilInputConfig> InputConfig;

	UPROPERTY(Transient)
	TObjectPtr<UIronveilInputConfig> ActiveInputConfig;

	/** Degrees per unit of look input. Overridable in DefaultGame.ini without recompiling. */
	UPROPERTY(Config, EditDefaultsOnly, Category = "Input", meta = (ClampMin = "0.01"))
	float LookSensitivity = 2.5f;

	/** Degrees the view turns for a drag the full height of the screen. Overridable in DefaultGame.ini. */
	UPROPERTY(Config, EditDefaultsOnly, Category = "Input|Touch", meta = (ClampMin = "1.0"))
	float TouchLookSensitivity = 120.f;

	/** Touches that start right of this fraction of the screen width (and miss the controls) turn the view. */
	UPROPERTY(Config, EditDefaultsOnly, Category = "Input|Touch", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float TouchLookStartFraction = 0.35f;

	/** The finger currently turning the view, if any. */
	TOptional<FTouchId> LookTouch;
	FVector2D LastLookTouchLocation = FVector2D::ZeroVector;

	/** The pawn ironveil.TestCommands last ran for; possession can be acknowledged more than once per pawn. */
	TWeakObjectPtr<APawn> TestCommandsPawn;
};

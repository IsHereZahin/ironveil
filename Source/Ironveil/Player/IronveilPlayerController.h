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

DECLARE_MULTICAST_DELEGATE_OneParam(FCombatFeedbackEvent, const FDamageResult& /*Result*/);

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

	// ICombatFeedbackReceiver. Phase 2: these run on the server and forward to the owning client via Client RPCs.
	virtual void ReceiveHitConfirmed(const FDamageResult& Result) override;
	virtual void ReceiveDamageTaken(const FDamageResult& Result) override;

	/** Phase 2: becomes a Server RPC; the game mode decides whether a restart is allowed. */
	void RequestRestartMatch();
	void ReturnToMainMenu();
	void QuitToDesktop();

	/** Releases held actions (fire, aim, sprint) when UI takes over input mid-press. */
	void ReleaseCharacterInputs();

	/** Local client only. */
	FCombatFeedbackEvent OnHitConfirmed;
	FCombatFeedbackEvent OnDamageTaken;

protected:
	virtual void SetupInputComponent() override;

private:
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
};

#pragma once

#include "CoreMinimal.h"
#include "Combat/AimFollow.h"
#include "Combat/CombatFeedback.h"
#include "GameFramework/PlayerController.h"
#include "Input/IronveilStickProcessor.h"
#include "Player/IronveilUserSettings.h"
#include "IronveilPlayerController.generated.h"

class AIronveilCharacter;
class AIronveilHUD;
class UInventoryComponent;
class UItemDefinition;
class UIronveilInputConfig;
struct FDamageResult;
struct FInputActionValue;

DECLARE_MULTICAST_DELEGATE_OneParam(FCombatFeedbackEvent, const FCombatFeedback& /*Feedback*/);

/**
 * A teammate's supplies, which their inventory (replicated to its owner only) does not show anyone else. The server
 * sends these to the members of the same team only, so an enemy's client never receives them.
 */
USTRUCT()
struct FTeammateStatus
{
	GENERATED_BODY()

	UPROPERTY()
	TObjectPtr<APlayerState> Member = nullptr;

	UPROPERTY()
	int32 MagazineAmmo = 0;

	UPROPERTY()
	int32 ReserveAmmo = 0;

	UPROPERTY()
	int32 HealingItems = 0;

	UPROPERTY()
	int32 Throwables = 0;

	UPROPERTY()
	int32 BagLevel = 0;
};

/** What an on-screen touch button asks for (see UTouchHUDWidget). */
enum class EIronveilTouchAction : uint8
{
	Fire,
	Scope,
	Zoom,
	/** Also out of the plane, and under it the canopy's opening. */
	Jump,
	/** Held to come down faster, in the fall and under the canopy; it never opens it. */
	Dive,
	Crouch,
	Prone,
	Reload,
	Heal,
	PickUp,
	EquipPrimary,
	EquipSidearm,
	/** Held to aim a grenade, released to throw it. */
	Throw,
	/** Opens or closes the backpack screen. */
	Bag,
	/** Opens or closes the full map (the minimap's tap). */
	Map,
	Scoreboard,
	Menu,
	/** While inspecting (spectating): the previous or next player. */
	InspectPrevious,
	InspectNext,
	/** Puts the grenade that is being aimed away again and turns the view back to where it was (MarkThrowView). */
	CancelThrow,
	/** Puts it away because something else was pressed; the view stays as it is. */
	StowThrow,
	/** As if the throw had not been pressed: the finger only swiped over the button. The turn of the view stands, an aim over the sight comes back up. */
	UndoThrow,
	/** Changes over to the next kind of throwable carried. */
	NextThrowable
};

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
	/** Opens the control settings over the match (the touch gear, and the menu's Settings button, do the same). */
	UFUNCTION(Exec)
	void ShowSettings();
	void QuitToDesktop();

	/** Engine path used when the host leaves; routed through IronveilTravel so the configured frontend map is used. */
	virtual void ClientReturnToMainMenuWithTextReason_Implementation(const FText& ReturnReason) override;

	virtual void PreClientTravel(const FString& PendingURL, ETravelType TravelType, bool bIsSeamlessTravel) override;

	/** Releases held actions (fire, aim, sprint) when UI takes over input mid-press. */
	void ReleaseCharacterInputs();

	/** The bag screen's Drop: the server takes up to Count of Item out of the inventory and leaves it in front of the player. */
	void RequestDropItem(TSubclassOf<UItemDefinition> Item, int32 Count);

	/** True while this player has no living character of their own: eliminated, or waiting for the next match. */
	bool IsWithoutLivingCharacter() const;

	/** Local client only. */
	FCombatFeedbackEvent OnHitConfirmed;
	FCombatFeedbackEvent OnDamageTaken;

	/** Touches the on-screen controls do not capture: a drag on the right of the screen turns the view. */
	virtual bool InputTouch(const FTouchId TouchId, const ETouchType::Type Type, const FVector2D& TouchLocation, const float Force, const uint64 Timestamp) override;

	// The touch layer's way in. It calls the same handlers as keys and buttons, so the rules (menus open, spectating
	// while dead) apply to touch exactly as to everything else.
	/**
	 * The move stick's finger (UTouchStickWidget). The touch HUD sends it on every touch event, which on a phone arrive
	 * before the world ticks, and once a frame as a fallback; PlayerTick turns it into movement before the body moves.
	 */
	void SetTouchStick(const FIronveilStickSample& Sample);
	/** The touch sprint button (FIronveilStickProcessor::ToggleSprint). */
	void ToggleTouchSprint();
	/** Death, or a menu taking the screen: lets go of the stick and ends its sprint. */
	void ResetTouchStick();
	/** The stick's state, for the lock marker and the sprint button. */
	const FIronveilStickProcessor& GetTouchStick() const { return TouchStick; }
	/** A finger dragged this many screen pixels on a control that also aims (the fire buttons). */
	void AddTouchLook(const FVector2D& DeltaPixels);
	/** While a throw is aimed: this is the view CancelThrow comes back to. The start of the throw marks one by itself. */
	void MarkThrowView();
	/** Touches that start right of this share of the screen's width turn the view; left of it they are the stick's. */
	float GetTouchLookStartFraction() const { return TouchLookStartFraction; }
	void HandleTouchAction(EIronveilTouchAction Action, bool bPressed);

	/** The player's saved control preferences, loaded on first use. */
	const FIronveilControlSettings& GetControlSettings() const;

	/** Server: the team's supplies, for this player's inspection screen (teammates only). */
	UFUNCTION(Client, Unreliable)
	void ClientTeamStatus(const TArray<FTeammateStatus>& Statuses);

	/** The last supplies the server sent for Member, or null if Member is not a teammate. */
	const FTeammateStatus* FindTeammateStatus(const APlayerState* Member) const;
	/** Applies new preferences at once (a slider being dragged); SaveControlSettings keeps them. */
	void SetControlSettings(const FIronveilControlSettings& NewSettings);

	/**
	 * What walking over loot takes by itself for this player: the saved settings on their own machine, the last ones
	 * they sent on the server.
	 */
	const FIronveilLootPreferences& GetLootPreferences() const;
	void SaveControlSettings() const;

protected:
	virtual void SetupInputComponent() override;
	virtual void AcknowledgePossession(APawn* P) override;
	virtual void PlayerTick(float DeltaTime) override;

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
	void HandleDiveStarted();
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
	void HandleProne();
	void HandleZoom();
	void HandleThrowStarted();
	void HandleNextThrowable();
	void HandleThrowCompleted();
	void HandleThrowCancelled();
	void HandleThrowStowed();
	void HandleThrowUndone();
	void HandleBag();
	void HandleMap();
	/** The player's sensitivity, and slower turning through the scope so aim feels the same at every zoom. */
	float GetLookScale() const;
	bool HandleLookTouch(const FTouchId TouchId, ETouchType::Type Type, const FVector2D& TouchLocation);
	/** Turns the view for a drag of DeltaPixels on screen (drag-to-look and drag-to-aim). */
	void ApplyTouchLook(float DeltaTime);
	/** Turns the view after the enemy a thumb is firing at, this frame's part of it. */
	void FollowAim(float DeltaTime);
	/** Turns the view back after a throw was called off, this frame's part of it. What the player turns meanwhile adds to it. */
	void ReturnThrowView(float DeltaTime);
	/** Moves the character by the touch stick for this frame (PlayerTick, before the pawn's movement ticks). */
	void ApplyTouchStick();
	FIronveilStickContext MakeTouchStickContext(const AIronveilCharacter* IronveilCharacter) const;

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

	UFUNCTION(Server, Reliable)
	void ServerDropItem(TSubclassOf<UItemDefinition> Item, int32 Count);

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

	/** Degrees the view turns for a slow drag the full height of the screen. Overridable in DefaultGame.ini. */
	UPROPERTY(Config, EditDefaultsOnly, Category = "Input|Touch", meta = (ClampMin = "1.0"))
	float TouchLookSensitivity = 130.f;

	/**
	 * A quick swipe turns further than a slow drag of the same length, so one flick brings the view round while small
	 * corrections stay fine: the factor a drag reaches at TouchSwiftSpeed (the player can turn it off in Settings).
	 */
	UPROPERTY(Config, EditDefaultsOnly, Category = "Input|Touch", meta = (ClampMin = "1.0"))
	float TouchSwiftGain = 1.9f;

	/** The same through a scope, where a wild jump of the view would cost the target. */
	UPROPERTY(Config, EditDefaultsOnly, Category = "Input|Touch", meta = (ClampMin = "1.0"))
	float TouchSwiftGainScoped = 1.35f;

	/** Screen heights a second: up to X a drag is slow, from Y on it has the whole gain. */
	UPROPERTY(Config, EditDefaultsOnly, Category = "Input|Touch")
	FVector2D TouchSwiftSpeed = FVector2D(0.6f, 3.f);

	/** Touches that start right of this fraction of the screen width (and miss the controls) turn the view. */
	UPROPERTY(Config, EditDefaultsOnly, Category = "Input|Touch", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float TouchLookStartFraction = 0.35f;

	/** The finger currently turning the view, if any. */
	TOptional<FTouchId> LookTouch;
	FVector2D LastLookTouchLocation = FVector2D::ZeroVector;
	/** Screen pixels the fingers dragged since the last frame, turned into this frame's view by ApplyTouchLook. */
	FVector2D PendingTouchLook = FVector2D::ZeroVector;
	/** The drag's speed in screen heights a second, evened out over a few frames: only the gain reads it, never the view itself. */
	float TouchLookSpeed = 0.f;

	FIronveilAimFollow AimFollow;

	/** Where the view goes back to when the throw being aimed is called off, what of that way is left, and for how long. */
	FRotator ThrowView = FRotator::ZeroRotator;
	FRotator ThrowViewRest = FRotator::ZeroRotator;
	float ThrowViewSeconds = 0.f;
	/** The player looked over the sight as the throw began (UndoThrow). */
	bool bAimedBeforeThrow = false;

	/** The touch move stick's rules and state: the touch HUD feeds it, ApplyTouchStick runs it. */
	FIronveilStickProcessor TouchStick;
	/** The stick's sprint as last applied to the character, so sprint starts and stops once each. */
	bool bTouchSprintApplied = false;
	/** Fire is held, from any input (touch, mouse, pad): a sprint that starts by itself would stop it. */
	bool bFireHeld = false;

	/** Loaded from UIronveilUserSettings the first time anything needs it. */
	mutable TOptional<FIronveilControlSettings> ControlSettings;

	/** Server: the loot preferences this player's machine last sent. */
	FIronveilLootPreferences ServerLootPreferences;

	/** Sends the saved loot preferences to the server (a remote client only; a host reads its own). */
	void SendLootPreferences();

	UFUNCTION(Server, Reliable)
	void ServerSetLootPreferences(uint8 Bits);

	/** The pawn ironveil.TestCommands last ran for; possession can be acknowledged more than once per pawn. */
	TWeakObjectPtr<APawn> TestCommandsPawn;

	/** The team's supplies as the server last sent them. */
	TArray<FTeammateStatus> TeamStatuses;
};

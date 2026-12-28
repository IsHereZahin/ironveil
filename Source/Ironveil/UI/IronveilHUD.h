#pragma once

#include "CoreMinimal.h"
#include "GameFramework/HUD.h"
#include "UI/DeathCardWidget.h"
#include "UI/IronveilHUDWidget.h"
#include "UI/MatchOverlayWidget.h"
#include "IronveilHUD.generated.h"

class AIronveilCharacter;
class AIronveilGameState;
class AIronveilWeapon;
class AIronveilPlayerController;
class AIronveilMapInfo;
class AIronveilLootBox;
class UBagScreenWidget;
class UDepartureWidget;
class UFont;
class ULootBoxWidget;
class ULootHUDWidget;
class AIronveilItemPickup;
struct FLootHUDView;
class UFullMapWidget;
class UItemDefinition;
class UMapHUDWidget;
class UPerformanceReadoutWidget;
struct FMapView;
class UIronveilCharacterMovementComponent;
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

	/** What Interact does for a character here and now, and what with. */
	struct FInteraction
	{
		EIronveilInteraction Kind = EIronveilInteraction::None;
		/** The loot box it opens. */
		AIronveilLootBox* Box = nullptr;
		/** The item it takes: the one the button and the list's row name, whatever else lies nearer. */
		AIronveilItemPickup* Pickup = nullptr;
		/** "Swap for Marksman Rifle", and "Swap". */
		FText Caption;
		FText Word;
	};
	FInteraction FindInteraction(const AIronveilCharacter& Character) const;

	/** A fallen player's loot box, listed with Take buttons while it stays in reach. */
	void OpenLootBox(AIronveilLootBox* Box);
	void CloseLootBox();
	bool IsLootOpen() const;

	/** The full map, on maps that have one (AIronveilMapInfo): opens during a match, closes on a second press. */
	void ToggleFullMap();
	bool IsFullMapOpen() const;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void DrawHUD() override;

private:
	AIronveilPlayerController* GetIronveilController() const;
	void BindToGameState();
	FIronveilHUDViewData GatherViewData() const;
	/** On the way down from the plane: the height, and what the one button does now. */
	void GatherDropData(const UIronveilCharacterMovementComponent& Movement, FIronveilHUDViewData& Data) const;
	/** Is the view's centre on a living enemy within the weapon's range (traced as the weapon aims)? */
	bool IsAimOnEnemy(const APlayerController& PlayerController, const AIronveilCharacter& Character, const AIronveilWeapon& Weapon) const;
	/** Every participant, grouped by team (or one ranked list in free-for-all); bLobby gives the roster style. */
	FScoreboardView GatherScoreboard(bool bLobby) const;
	FLobbyView GatherLobbyView() const;
	/** Standalone players and listen-server hosts run the match; the clients of a server do not. */
	bool CanRequestRestart() const;
	bool IsScoreboardShown() const;
	void UpdateScoreboard(float DeltaSeconds);
	void UpdateOverlay();
	void ShowResults();
	/** Adds this match to the saved profile, once a match, when the results know enough to price it. */
	void GrantMatchRewards(const FMatchResultsView& Results);
	void ApplyInputMode(bool bInteractive);
	FBagView GatherBagView() const;
	void CloseBag();
	void HandleLootTake(int32 Index);
	/** Labels over the items nearby and the list of those in reach. */
	FLootHUDView GatherLootView() const;
	void HandleNearbyTake(AIronveilItemPickup* Pickup);
	/**
	 * Toasts for what was just picked up or put on, found by comparing what the player carries and wears with the
	 * last frame (on the owner's screen; the server never says).
	 */
	void UpdatePickupToasts();
	void UpdateLootBox(const FIronveilHUDViewData& Data);
	FMapView GatherMapView() const;
	/** Where a match that opens at the bunker is by the clock. */
	EIronveilDeparturePhase FindDeparturePhase() const;
	void UpdateDeparturePhase();
	/** The opening's own screen: there from the pre-match screen on, gone once the flight is over the land. */
	void UpdateDeparture(float DeltaSeconds);
	void MakeDepartureWidget();
	/** How much of the match's screen shows: it comes up as the cloud over the end of the opening clears. */
	double GetMatchScreenShare() const;
	void BringUpMatchScreen();
	void CloseFullMap();
	/** Sets or takes away the player's marker, and finds the ground under it for the pin in the world. */
	void SetMapMarker(const TOptional<FVector2D>& Marker);
	void ShowMapLayer(APlayerController* PlayerController);
	/** Puts one of our screens on the viewport, and has RestateLayers follow it. */
	void AddScreen(UUserWidget& Screen, int32 Order);
	/** The frame after a screen was added: takes the layers hidden in that same frame out of the touches' way. */
	void RestateLayers();
	/** Puts the performance readout on the screen or takes it off, as the settings say. */
	void UpdatePerformanceReadout();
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
	 * Teams and co-op: over every living teammate their number on a plate in their colour and how far off they are, and
	 * their name while they are near. Free-for-all has no teammates. Drawn on the canvas, under the widgets.
	 */
	void DrawWorldTags();
	struct FTeammateTag;
	void GatherTeammateTags(TArray<FTeammateTag>& OutTags) const;
	void DrawTeammateTag(const FTeammateTag& Tag);
	/**
	 * The player's own marker standing in the world: an amber pin and how far off it is. It stands on top of a teammate's tag
	 * that would hide it, and the distance is left off over a tag or where no words go.
	 */
	void DrawMapMarker(const TArray<FBox2D>& TagBoxes, const TArray<FBox2D>& NoWords);
	/** The font object the canvas needs to draw any words at all. */
	UFont* GetCanvasFont();
	/** The rest of the viewer's team for the squad panel: those who need help first, then the ones up, then the fallen. */
	void GatherMates(TArray<FIronveilMateView>& OutMates) const;
	/** The air rushing past the player's own body in free fall. */
	void ShowAirStreaks();
	/** Under the player's own canopy: the ring on the ground where they will come down, or the way to it. */
	void ShowLandingSpot();
	void GatherLandingView(const AIronveilCharacter& Character, const FVector& ViewLocation, const FRotator& ViewRotation, struct FIronveilLandingView& OutView) const;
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

	UPROPERTY(Transient)
	TObjectPtr<ULootBoxWidget> LootWidget;

	/** Over the HUD and the touch controls: item labels, the nearby list and pickup toasts. */
	UPROPERTY(Transient)
	TObjectPtr<ULootHUDWidget> LootLayer;

	/** The healing item the player picked over the best one, until that use is over. */
	UPROPERTY(Transient)
	TSubclassOf<UHealingDefinition> ChosenHeal;

	/** What the local player carried and wore last frame, for the toasts; unset until they have a body. */
	TMap<TObjectPtr<UClass>, int32> LastCarried;
	TWeakObjectPtr<APawn> LastCarriedPawn;

	TWeakObjectPtr<AIronveilLootBox> OpenBox;

	/** The minimap and compass, on maps with an AIronveilMapInfo. */
	UPROPERTY(Transient)
	TObjectPtr<UMapHUDWidget> MapWidget;

	UPROPERTY(Transient)
	TObjectPtr<UFullMapWidget> FullMapWidget;

	/** Only while it is switched on in the settings. */
	UPROPERTY(Transient)
	TObjectPtr<UPerformanceReadoutWidget> PerformanceReadout;

	/** Only until a match's flight is over the land. */
	UPROPERTY(Transient)
	TObjectPtr<UDepartureWidget> DepartureWidget;

	/** The frame in which the last screen was added, until RestateLayers has dealt with it. */
	TOptional<uint64> ScreenAddedAt;

	EIronveilDeparturePhase DeparturePhase = EIronveilDeparturePhase::None;
	/** The second of the opening at which the waiting players were last counted. A clock a little behind the server's begins below 0. */
	int32 DepartureCountedAt = MIN_int32;

	TWeakObjectPtr<const AIronveilMapInfo> MapInfo;
	/** The spot the local player marked on the full map (world X and Y); theirs alone, and gone with the match. */
	TOptional<FVector2D> MapMarker;
	/** The same on the ground (or on the roof) there. */
	FVector MapMarkerGround = FVector::ZeroVector;

	TWeakObjectPtr<AIronveilGameState> BoundGameState;
	FDelegateHandle EliminationHandle;
	FString ShownResultsSignature;
	/** The local player's own elimination this match: the death card, the spectate line and the results' time survived. */
	TOptional<FIronveilDeathCardView> OwnDeath;
	FText OwnDeathLine;
	/** Canvas text draws nothing without a font object, even when the font it draws with is given as a Slate font. */
	UPROPERTY(Transient)
	TObjectPtr<UFont> CanvasFont;
	/** This match's rewards, added to the saved profile once (one HUD a match: a restart travels to a new one). */
	TOptional<FMatchRewardsView> GrantedRewards;
	/** This match's hits, for the results: a HUD lives as long as its match (a restart travels). */
	float DamageDealt = 0.f;
	int32 HeadshotHits = 0;
	/** When the results opened (real seconds), so the grant waits a moment, never long, for a late placement. */
	double ResultsOpenedAt = 0.0;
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
	/** The landing mark was a pointer in the last picture, not the ring. */
	bool bLandingPointed = false;
	/** The Nearby list steps back for this much longer after a shot. */
	float ShotQuietLeft = 0.f;
	int32 LastMagazineAmmo = 0;
};

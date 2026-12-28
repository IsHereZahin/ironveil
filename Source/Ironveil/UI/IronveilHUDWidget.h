#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Drop/IronveilDropStage.h"
#include "Templates/SubclassOf.h"
#include "UI/IronveilUIMotion.h"
#include "IronveilHUDWidget.generated.h"

class UBorder;
class UCanvasPanel;
class UCanvasPanelSlot;
class UDeathCardWidget;
class UHealingDefinition;
class UImage;
class UProgressBar;
class UScoreboardWidget;
class USizeBox;
class UTextBlock;
class UVerticalBox;
class UWidget;
struct FIronveilDeathCardView;
struct FScoreboardView;

/** One carried weapon, for the touch layout's weapon cards. */
struct FIronveilWeaponSlotView
{
	bool bCarried = false;
	bool bActive = false;
	FText Name;
	/** The weapon's silhouette glyph (IronveilIcons). */
	TCHAR Icon = 0;
	int32 MagazineAmmo = 0;
	int32 MagazineSize = 0;
	int32 ReserveAmmo = 0;
	/** The rounds it takes ("5.56 mm") and how it fires ("Auto", "Single", "Burst"). */
	FText Calibre;
	FText FireMode;
	/** The glyphs of the attachments mounted on it, in slot order. */
	TArray<TCHAR, TInlineAllocator<5>> AttachmentGlyphs;
};

/** How a teammate stands, for the squad panel. */
enum class EIronveilMateState : uint8
{
	Up,
	Down,
	/** On the ground with a teammate's hands on them. */
	BeingRevived,
	Out
};

/** One line of the squad panel. */
struct FIronveilMateView
{
	FString Name;
	/** Their place in the team, 1 up: the same number and colour on both maps and over their head. */
	int32 Number = 0;
	/** How far off they are, below 0 when it is not known. */
	int32 Metres = -1;
	EIronveilMateState State = EIronveilMateState::Up;
	/** Health, or while down what is left of the knock health, or how far the revive is: 0 to 1. Below 0 when it is not known (too far off to be sent). */
	float Share = -1.f;
};

/** One kind of healing item carried, for the heal button's picker. */
struct FIronveilHealView
{
	TSubclassOf<UHealingDefinition> Item;
	TCHAR Glyph = 0;
	FText Name;
	int32 Count = 0;
	/** It would do something now (not at full health, nor past what it heals up to). */
	bool bUseful = false;
};

/** How far the opening of a match at the bunker is, for whoever plays or watches it; None once its flight is over the land, and in every other match. */
enum class EIronveilDeparturePhase : uint8
{
	None,
	/** On the apron: the players move about, look round and plan their jump, and have nothing to fight with. */
	Waiting,
	/** From the call to board until the flight is over the land: they only watch. */
	Boarding
};

/** What Interact does here and now (AIronveilHUD::FindInteraction). */
enum class EIronveilInteraction : uint8
{
	None,
	StopRevive,
	Revive,
	OpenLootBox,
	SwapPickup,
	/** An item in reach that walking over did not take (by the player's auto-loot choices). */
	TakePickup
};

/** Everything the in-match HUD displays. Gathered from gameplay by AIronveilHUD; the widget only renders it. */
struct FIronveilHUDViewData
{
	EIronveilDeparturePhase Departure = EIronveilDeparturePhase::None;
	/** The match's screen can be seen: after the opening it comes up out of the cloud, and what nobody sees yet takes no touch. */
	bool bScreenUp = true;

	bool bAlive = false;
	float Health = 0.f;
	float HealthNormalized = 0.f;
	float Armor = 0.f;
	float ArmorNormalized = 0.f;
	/** The armour worn, piece by piece: its level (0 for none) and the share of its durability left. */
	int32 HelmetLevel = 0;
	float HelmetLeft = 0.f;
	int32 VestLevel = 0;
	float VestLeft = 0.f;

	/** The healing item a use now would take: its glyph and how many of it are carried; the use in progress. */
	int32 HealingItems = 0;
	TCHAR HealGlyph = 0;
	/** A use now would heal something. */
	bool bHealUseful = false;
	/** The other kinds carried, to choose from instead. */
	TArray<FIronveilHealView> OtherHeals;
	bool bHealing = false;
	float HealingProgress = 0.f;

	bool bHasWeapon = false;
	FText WeaponName;
	/** The carried weapon not in hand, empty when there is none. */
	FText OtherWeaponName;
	/** Shown above the crosshair while a weapon pickup in reach needs Interact to swap. */
	FText PickupPrompt;
	/** The weapon that pickup would give, for the touch pick-up button; empty when there is none. */
	FText SwapPickupName;
	/** Primary, then sidearm. */
	FIronveilWeaponSlotView WeaponSlots[2];
	int32 MagazineAmmo = 0;
	int32 MagazineSize = 0;
	int32 ReserveAmmo = 0;
	bool bReloading = false;
	float ReloadProgress = 0.f;
	/** On its way into the hands: it neither fires nor reloads yet. */
	bool bWeaponDrawing = false;
	float SpreadDegrees = 0.f;
	/** The view's centre is on a living enemy within the weapon's range: the crosshair turns red. */
	bool bAimOnEnemy = false;

	/** Knocked down: the knock health bleeding out, and a teammate's revive when one is under way. */
	bool bKnockedDown = false;
	float KnockHealth = 0.f;
	float KnockHealthNormalized = 0.f;
	bool bBeingRevived = false;
	/** Reviving a teammate: their name and how far along it is. */
	bool bReviving = false;
	FText ReviveName;
	float ReviveProgress = 0.f;
	/** Of the revive given or received. */
	float ReviveSecondsLeft = 0.f;

	/**
	 * What Interact does here and now: in full for a line of words, in one word and a pictogram for the touch button. While the row
	 * of the item it takes is out of sight in the Nearby list, the item's name stands in the word's place.
	 */
	EIronveilInteraction Interaction = EIronveilInteraction::None;
	FText InteractCaption;
	FText InteractWord;
	TCHAR InteractGlyph = 0;
	/** Which thing it would act on (the actor's own number), to tell two of the same kind apart; 0 for none. */
	uint32 InteractTarget = 0;
	/** It would help a teammate on the ground: amber, as they are marked everywhere else. Under way it is the accent, as the bar of it. */
	bool bInteractHelps = false;

	/** Facing something vaultable within reach: a jump now goes over or through it. */
	bool bCanVault = false;

	/** On the way aboard and down from the plane: weapons and stances wait until the ground. */
	EIronveilDropStage DropStage = EIronveilDropStage::None;
	/** What the drop button does up there (jump, down) and its pictogram; empty while it does nothing. */
	FText DropCaption;
	TCHAR DropGlyph = 0;
	/** The door is still shut: seconds until a press does something, 0 when it does already. */
	int32 DropWait = 0;
	/** The plane's door is open: a press now leaves it. */
	bool bDropCalls = false;
	/** The button is down and at work: diving, or steering down hard under the canopy. */
	bool bDropHeld = false;
	/** Low enough to open the canopy by hand. The touch layer has a button for that alone, a key does both. */
	bool bCanOpenCanopy = false;
	/** One line the player should know at this moment: the door, the canopy, a landing at the map's edge, before the flight the call to board; in amber when they must act now. */
	FText DropNote;
	bool bDropNoteUrgent = false;
	/** The player steers out over the land's edge, and the wind holds them back; and how far to the right the land's middle is of the way they look (degrees). */
	bool bDropAtEdge = false;
	float DropWayBack = 0.f;
	/** Their marker's distance hangs under the compass. */
	bool bMapMarked = false;
	/** How many are still in the plane. */
	int32 DropAboard = 0;
	/** From the feet to what is straight below (in the plane: its own height), and the plane's height, in metres. */
	int32 DropHeight = 0;
	int32 DropTop = 0;
	/** The canopy may be opened by hand from the first height down, and opens by itself at the second (metres). */
	int32 DropOpenFrom = 0;
	int32 DropOpensAt = 0;

	/** A flashbang's white-out: 1 blinded, fading to 0. */
	float FlashAmount = 0.f;

	/** Thrown by a blast and not yet back on their feet: the body answers nothing. */
	bool bBlownOver = false;
	/** In water too deep to run or lie down in. */
	bool bWading = false;

	bool bAiming = false;
	bool bSprinting = false;
	/** The stick asks for a sprint, which the body follows a moment later. */
	bool bSprintAsked = false;
	/** Crouched but not lying down. */
	bool bCrouched = false;
	bool bProne = false;
	/** Told to stand up, but under a roof too low for it: the body rises by itself further on. */
	bool bNoRoomToStand = false;

	/** Looking along the sights (the eye camera) at this magnification. */
	bool bScoped = false;
	float ScopeZoom = 1.f;
	/** Through a glass that magnifies: it covers the screen, and what stands on it makes room. Over iron sights and a dot nothing has to. */
	bool bThroughLens = false;
	/** A shot's kick: the scope stands this share nearer to the eye (AIronveilCharacter::GetSightKick). */
	float SightKick = 0.f;
	/** Aiming over the weapon itself: nothing of a sight is drawn, only the dot an optic shows. */
	bool bOverSight = false;
	bool bSightMounted = false;
	/** The weapon in hand has more than one magnification, so Zoom does something. */
	bool bScopeCanZoom = false;

	/** Where the last damage came from, relative to the view: 0 is straight ahead, positive is to the right. */
	bool bHasDamageDirection = false;
	float DamageDirectionDegrees = 0.f;

	bool bMatchRunning = false;
	/** It is decided, and the results follow in a moment: there is nobody left to fight. */
	bool bMatchOver = false;
	int32 AliveParticipants = 0;
	/** The local player's eliminations this match. */
	int32 Kills = 0;
	/** Once the local player is out: their placement (0 until known: teams are placed when the match ends) and of how many. */
	int32 OwnPlacement = 0;
	int32 PlacementOf = 0;
	/** Once the local player is out: "Eliminated by <name> · <weapon> · N m", under the compass once the death card has gone. */
	FText KilledByLine;

	/** The rest of the team in a team mode, in the panel's order; empty in a free-for-all. */
	TArray<FIronveilMateView> Mates;

	/** The throwable the next throw uses: how many of it are carried, its glyph and its name; and whether one is being aimed (the arc is drawn on the HUD canvas). */
	int32 Throwables = 0;
	TCHAR ThrowGlyph = 0;
	FText ThrowName;
	bool bThrowAiming = false;
	/** The kind the throwable after this one is, for the button that changes over to it; 0 while no other is carried. */
	TCHAR NextThrowGlyph = 0;

	/** The backpack worn, 0 without one. */
	int32 BagLevel = 0;

	/** The scoreboard is over the middle of the screen, so what it would lie on steps aside. */
	bool bScoreboardShown = false;
	/** With so many rows that it hangs down over the health and the weapons. */
	bool bScoreboardLow = false;
	/** A fallen player's supplies are open over the middle of the view: the crosshair would stand on their list. */
	bool bLootOpen = false;
	/** The bag or the full map covers the view: the match line would show through behind its title. */
	bool bViewCovered = false;

	/** Negative when the match has no time limit. */
	float MatchSecondsRemaining = -1.f;

	/** Watching another participant after being eliminated (or while waiting for the next match). */
	bool bSpectating = false;
	FText SpectatedName;
	FLinearColor SpectatedColor = FLinearColor::White;
	int32 SpectatedEliminations = 0;
	float SpectatedHealthNormalized = 0.f;
	float SpectatedArmorNormalized = 0.f;

	/** Inspection: this player's place among those that can be inspected (1-based), and how many there are. */
	int32 SpectateIndex = 0;
	int32 SpectateCount = 0;
	/** A teammate gets the team's detail; anyone else only what could be seen of them in the field. */
	bool bSpectatingTeammate = false;
	float SpectatedHealth = 0.f;
	bool bSpectatedKnockedDown = false;
	float SpectatedKnockHealth = 0.f;
	float SpectatedKnockNormalized = 0.f;
	/** The weapon in their hands (anyone can see it). */
	FText SpectatedWeapon;
	/** Teammates only, from the server's team status: their weapon's ammo and what they carry. */
	bool bSpectatedTeamDetail = false;
	int32 SpectatedMagazineAmmo = 0;
	int32 SpectatedReserveAmmo = 0;
	int32 SpectatedHealingItems = 0;
	int32 SpectatedThrowables = 0;
};

/** What a hit took from the health bar: it stays a moment, then drains down to the real value. Healing moves it up at once. */
struct FHealthGhost
{
	/** The share to show under the bar for health at this share, DeltaSeconds after the last call. */
	float Advance(float Health, float DeltaSeconds);

private:
	float Shown = 1.f;
	float LastHealth = 1.f;
	float HoldLeft = 0.f;
};

/** One kill-feed line. */
struct FIronveilFeedEntry
{
	/** Empty when nobody gets the credit (world damage, a fall). */
	FText Eliminator;
	FText Victim;
	bool bHeadshot = false;
	/** Down, not out: the line says so. */
	bool bKnockdown = false;
	/** The local player's own name is drawn in the accent colour. */
	bool bEliminatorIsYou = false;
	bool bVictimIsYou = false;
	/** The weapon's or throwable's silhouette between the names, or the cause's pictogram (a fall, fire); 0 draws the skull. */
	TCHAR CauseGlyph = 0;
};

/**
 * In-match HUD: crosshair (opens with spread), hit marker, health with a trailing damage bar, ammo and reload,
 * alive count, elimination feed, centre banners, an edge vignette and a damage-direction arc. Builds a default layout
 * in C++ when no designer layout exists; a Widget Blueprint subclass can replace it by naming its widgets like the
 * BindWidgetOptional members below.
 */
UCLASS()
class IRONVEIL_API UIronveilHUDWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	/** How far down from the top edge the HUD's shade reaches, in layout units; the names over teammates' heads keep out of it. */
	static constexpr float TopShadeHeight = 180.f;

	void Refresh(const FIronveilHUDViewData& Data, float DeltaSeconds);

	void ShowHitMarker(bool bKilled, bool bHeadshot);
	/** One shot's damage, floating up from where it hit: ink for the body, warmer for the head, red for the last hit. */
	void ShowDamageNumber(const FVector& WorldLocation, float Amount, bool bHeadshot, bool bKilled);
	void ShowDamageTaken();
	void AddFeedEntry(const FIronveilFeedEntry& Entry);
	/** The centre callout for the player's own kills and knock-downs: an icon, what happened, a headline and what it earned ("60 XP", or nothing). */
	void ShowCenterMessage(TCHAR Icon, const FText& Eyebrow, const FText& Headline, const FLinearColor& Color, const FText& Reward = FText::GetEmpty());
	/** The death summary under the compass; it takes the place of the centre callout for the player's own death. */
	void ShowDeathCard(const FIronveilDeathCardView& View);
	/**
	 * Keeps the centre callout's right edge left of this absolute X (the phone's Nearby list), or centred when unset,
	 * so a kill's name and the loot it dropped both stay readable.
	 */
	void KeepCalloutLeftOf(TOptional<float> AbsoluteX);

	/** A callout or the death card stands under the compass now, where the map marker's distance would be. */
	bool IsCalloutShowing() const;

	/** Where the player will come down, drawn on the picture under every word. */
	void ShowLanding(const struct FIronveilLandingView& View);

	/** The air rushing past a falling player, thin lines at the picture's sides, under every word. */
	void ShowAirStreaks(const struct FIronveilAirStreaks& Streaks);

	/** The strip along the bottom while spectating; the touch arrows stand at its ends. Low enough to leave the watched player's legs in sight, and high enough to keep the arrows out of the phone's own strip for swiping home. */
	static const FVector2D SpectateStripSize;
	static constexpr float SpectateStripInset = 64.f;

	/** The in-match scoreboard, over the middle of the screen. */
	void SetScoreboardVisible(bool bVisible);
	void UpdateScoreboard(const FScoreboardView& View);
	/** Does the scoreboard that is shown hang down into the lowest so many layout units of the screen? */
	bool DoesScoreboardReach(float FromBottom) const;

	/**
	 * The touch layout: the touch controls show health, armour, the weapons and the pick-up button, so this layer keeps
	 * only the match line, the kill feed and what happens in the middle.
	 */
	void SetTouchLayout(bool bTouch);

	/** Health's bar for both layouts: a ghost that trails a hit, the light fill, and three fine gaps that quarter it. */
	static UWidget* MakeSegmentedHealthBar(UWidgetTree* Tree, UProgressBar*& OutGhost, UProgressBar*& OutBar);

protected:
	virtual void NativeOnInitialized() override;

private:
	void BuildDefaultLayout();
	UWidget* BuildHealthCard();
	UWidget* BuildAmmoCard();
	void BuildCrosshair(UCanvasPanel* Root);
	/** The scope view: a red dot at low magnification, the full scope from ScopeLensMinZoom up, and the zoom level. */
	void BuildScope(UCanvasPanel* Root);
	UWidget* BuildHitMarker();
	void BuildDamageNumbers(UCanvasPanel* Root);
	UWidget* BuildSpectatePanel();

	void UpdateHealth(const FIronveilHUDViewData& Data, float DeltaSeconds);
	/** Armour, medkits, healing, the other weapon and the pickup prompt. */
	void UpdateItems(const FIronveilHUDViewData& Data);
	/** The height bar, and the cloud over the picture. */
	void UpdateDrop(const FIronveilHUDViewData& Data, float DeltaSeconds);
	/** One line on a dark plate under the compass, after Icon if there is one; OutPlate is what to show and hide. */
	UTextBlock* AddDropNote(class UVerticalBox* Column, UTextBlock* Icon, const FLinearColor& Color, UWidget*& OutPlate);
	void UpdateMatchTimer(float SecondsRemaining);
	void UpdateSpectating(const FIronveilHUDViewData& Data);
	UWidget* BuildSquadPanel();
	void UpdateSquad(const FIronveilHUDViewData& Data);
	void UpdateAmmo(const FIronveilHUDViewData& Data);
	void UpdateStatus(const FIronveilHUDViewData& Data);
	void UpdateCrosshair(float SpreadDegrees, bool bVisible, bool bOnEnemy);
	void UpdateDamageNumbers(float DeltaSeconds);
	void UpdateScope(const FIronveilHUDViewData& Data);
	void UpdateTransientEffects(const FIronveilHUDViewData& Data, float DeltaSeconds);
	void UpdateFeed(float DeltaSeconds);
	/** How far left the centre callout must slide to end clear of CalloutRightLimit (0 or negative, layout units). */
	float GetCalloutTargetShift() const;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UProgressBar> HealthBar;

	/** Behind HealthBar: drains a moment after a hit, so the lost chunk stays visible. */
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UProgressBar> HealthGhostBar;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> HealthText;

	/** The helmet, vest and backpack worn, under the health bar. */
	UPROPERTY(Transient)
	TObjectPtr<class UGearStatusWidget> GearStatus;

	/** The healing item H would use, and how many healing items are carried. */
	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> HealIconText;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> HealingItemsText;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UProgressBar> HealingBar;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> OtherWeaponText;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> PickupPromptText;

	/** On the way down from the plane. */
	UPROPERTY(Transient)
	TObjectPtr<class UDropHeightWidget> DropHeight;
	UPROPERTY(Transient)
	TObjectPtr<UWidget> DropNotePanel;
	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> DropNoteText;
	UPROPERTY(Transient)
	TObjectPtr<UWidget> DropEdgePanel;
	/** The way back to the middle of the land. */
	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> DropEdgeArrow;
	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> DropEdgeText;
	UPROPERTY(Transient)
	TObjectPtr<UWidget> DropNotes;
	/** Seconds the edge's line still stays, fading out over the last of them, and how long it has been up. */
	float DropEdgeLeft = 0.f;
	float DropEdgeFor = 0.f;
	/** Out of the plane the height goes from the plane's own to the player's over the ground in this many seconds more. */
	float DropHeightEase = 0.f;
	UPROPERTY(Transient)
	TObjectPtr<class ULandingMarkWidget> LandingMark;
	UPROPERTY(Transient)
	TObjectPtr<UWidget> AboardGroup;
	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> AboardText;
	UPROPERTY(Transient)
	TObjectPtr<class UAirStreaksWidget> AirStreaks;

	/** The gradients behind the top and the bottom edge, lighter while in the air. */
	UPROPERTY(Transient)
	TObjectPtr<UImage> TopScrim;
	UPROPERTY(Transient)
	TObjectPtr<UImage> BottomScrim;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UProgressBar> SpectatedArmorBar;

	/** The weapon in hand: ammo, silhouette, calibre and fire mode, the magazine's rounds, the attachments, the reload. */
	UPROPERTY(Transient)
	TObjectPtr<class UWeaponCardWidget> WeaponCard;

	/** The throwable G throws (T changes it): its pictogram and how many. */
	UPROPERTY(Transient)
	TObjectPtr<UWidget> ThrowChip;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> ThrowIconText;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> ThrowCountText;

	/** Who is left, the player's kills and the clock, in one line at the top left. */
	UPROPERTY(Transient)
	TObjectPtr<UWidget> MatchLine;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> AliveText;

	/** The local player's eliminations, beside the alive count. */
	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> KillsText;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> KillsCaption;

	/** Time left in the match, beside the kills; shown for the last minute only. */
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> MatchTimerText;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UWidget> SpectatePanel;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> SpectatedNameText;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> SpectatedDetailText;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UProgressBar> SpectatedHealthBar;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UScoreboardWidget> Scoreboard;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UWidget> HitMarker;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UWidget> CenterBanner;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> CenterMessage;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UVerticalBox> EliminationFeed;

	/** The team under the match line: a number, a name, how far off and a health bar each, and a mark on who is down or out. */
	struct FSquadRow
	{
		TWeakObjectPtr<UWidget> Row;
		TWeakObjectPtr<UImage> Plate;
		TWeakObjectPtr<UTextBlock> Number;
		TWeakObjectPtr<UTextBlock> StateIcon;
		TWeakObjectPtr<UTextBlock> Name;
		TWeakObjectPtr<UTextBlock> Metres;
		TWeakObjectPtr<UProgressBar> Bar;
	};
	TArray<FSquadRow> SquadRows;

	UPROPERTY(Transient)
	TObjectPtr<UWidget> SquadPanel;

	/** "+3 more", under the rows of a big team. */
	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> SquadMoreText;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UImage> DamageVignette;

	/** A flashbang's white-out over the whole screen. */
	UPROPERTY(Transient)
	TObjectPtr<UBorder> FlashOverlay;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UImage> DamageIndicator;

	/** Sized to the screen's height each time that changes (IronveilScopeArt). */
	UPROPERTY(Transient)
	TObjectPtr<USizeBox> ScopeLensBox;

	/** The scope's aiming point: the crosshair's own light, and red on an enemy like it. */
	UPROPERTY(Transient)
	TObjectPtr<UImage> ScopeDot;

	UPROPERTY(Transient)
	TObjectPtr<UImage> RedDotSight;

	UPROPERTY(Transient)
	TObjectPtr<UImage> RedDot;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> ScopeZoomText;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UWidget>> CrosshairBars;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UCanvasPanelSlot>> CrosshairSlots;

	/** The crosshair's light fills inside their outlines, recoloured while it is on an enemy. */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UBorder>> CrosshairFills;

	/** A small pool of damage numbers, reused oldest first. */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UTextBlock>> DamageNumberTexts;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UCanvasPanelSlot>> DamageNumberSlots;

	struct FDamageNumberState
	{
		FVector WorldLocation = FVector::ZeroVector;
		/** Its row in the column beside the target. */
		FVector2D Offset = FVector2D::ZeroVector;
		float Age = 0.f;
		/** Time since the last pellet added to this number; the pop restarts from it. */
		float PunchAge = 0.f;
		/** Damage of every pellet in this number. */
		float Total = 0.f;
		float PeakScale = 1.f;
		bool bHeadshot = false;
		bool bActive = false;
	};
	TArray<FDamageNumberState> DamageNumbers;

	/** The four ticks of the hit marker, recoloured for kills and headshots. */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UBorder>> HitMarkerTicks;

	/** The line that sweeps out under the callout's headline. */
	UPROPERTY(Transient)
	TObjectPtr<UBorder> CenterStripe;

	/** "+60 XP" under the line: only the plus has the accent's colour. */
	UPROPERTY(Transient)
	TObjectPtr<UWidget> CenterRewardRow;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> CenterReward;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> CenterEyebrow;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> CenterIcon;

	UPROPERTY(Transient)
	TObjectPtr<UDeathCardWidget> DeathCard;

	/** How the player was eliminated, in a line under the compass while they watch the rest of the match. */
	UPROPERTY(Transient)
	TObjectPtr<UWidget> InspectKilledByRow;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> InspectKilledByText;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> HealthIcon;

	UPROPERTY(Transient)
	TObjectPtr<UWidget> AmmoCard;

	UPROPERTY(Transient)
	TObjectPtr<UWidget> HealthCard;

	/** The timer and its icon. */
	UPROPERTY(Transient)
	TObjectPtr<UWidget> MatchTimerGroup;

	// Rows hidden while they have nothing to show.
	UPROPERTY(Transient)
	TObjectPtr<UWidget> HealingItemsChip;

	UPROPERTY(Transient)
	TObjectPtr<UWidget> HealingRow;

	UPROPERTY(Transient)
	TObjectPtr<UWidget> OtherWeaponGroup;

	UPROPERTY(Transient)
	TObjectPtr<UWidget> PickupPromptPanel;

	struct FFeedLine
	{
		TWeakObjectPtr<UWidget> Widget;
		float TimeLeft = 0.f;
		FUITween Intro;
	};
	TArray<FFeedLine> FeedLines;

	FHealthGhost HealthGhost;
	float HitMarkerTimeLeft = 0.f;
	float HitMarkerDuration = 0.f;
	float HitMarkerPeakScale = 1.f;
	int32 DamageNumbersShown = 0;
	bool bCrosshairOnEnemy = false;
	bool bScopeDotOnEnemy = false;
	float AppliedSightKick = 0.f;
	float DamageFlashTimeLeft = 0.f;
	float DamageIndicatorTimeLeft = 0.f;
	float CenterMessageTimeLeft = 0.f;
	/** The absolute X the centre callout must end left of, while the phone's Nearby list shows. */
	TOptional<float> CalloutRightLimit;
	float CalloutShift = 0.f;
	float AppliedScopeLensSize = 0.f;
	float DisplayedScopeZoom = 0.f;
	double PulseClock = 0.0;
	bool bTouchLayout = false;

	/** The knock-down and revive lines, low in the middle of the screen. */
	UPROPERTY(Transient)
	TObjectPtr<UWidget> StatusPanel;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> StatusTitle;

	/** The knock health left, running down beside the title behind its heart, or the seconds left of a revive. */
	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> StatusNumber;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> StatusHeart;

	UPROPERTY(Transient)
	TObjectPtr<UProgressBar> StatusBar;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> StatusCaption;

	// The spectator's strip: who, where in the list, their state and what may be shown of them.
	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> InspectTag;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> InspectCounter;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> InspectStatus;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> InspectHealthText;

	/** What the watched player has, each behind its icon: a teammate's rounds, healing items and throwables, anyone else's eliminations. */
	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> InspectAmmoText;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> InspectHealsText;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> InspectThrowsText;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> InspectKillsText;

	UPROPERTY(Transient)
	TObjectPtr<UWidget> InspectBody;

	UPROPERTY(Transient)
	TObjectPtr<UWidget> InspectHints;

	/** When the inspected player last changed (on PulseClock), for the panel's short fade and slide. */
	float InspectChangedAt = -1.f;
	FText InspectShownName;
};

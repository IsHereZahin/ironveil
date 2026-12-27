#pragma once

#include "CoreMinimal.h"
#include "AIController.h"
#include "Combat/CombatFeedback.h"
#include "Drop/IronveilDropPilot.h"
#include "Perception/AIPerceptionTypes.h"
#include "IronveilBotController.generated.h"

class AIronveilCharacter;
class AIronveilItemPickup;
class UAIPerceptionComponent;
class UHealthComponent;
class UAISenseConfig_Hearing;
class UAISenseConfig_Sight;
class UInventoryComponent;
class UStateTree;
class UStateTreeAIComponent;

/** What a bot can be doing, highest priority first. The StateTree ST_Bot picks one; each is run by the controller. */
UENUM()
enum class EIronveilBotActivity : uint8
{
	/** Badly hurt or reloading in a fight: back off to a spot the enemy cannot see (crouching behind low cover). */
	TakeCover,
	/** Fight the nearest visible enemy: aim, burst-fire, and keep a good range while moving. */
	Engage,
	/** Use a medkit when hurt and nobody has been in sight for a moment. */
	Heal,
	/** Walk to a nearby pickup that would help (armour, medkits, ammo). */
	Loot,
	/**
	 * Move around the map: toward gunfire it heard, toward the rough area of an enemy once nobody has been seen for a
	 * while (so a match never stalls), or otherwise anywhere, drifting toward the middle.
	 */
	Roam
};

/**
 * A bot participant. Possesses the same AIronveilCharacter as humans and drives it through the same intents.
 *
 * Decisions: the StateTree ST_Bot (built by the IronveilContent commandlet, editable in the editor) chooses an activity
 * with FIronveilBotActivityCondition and runs it with FIronveilBotActivityTask. Both only call into this controller,
 * which owns perception, aiming and movement. Without the asset the controller makes the same priority choice itself.
 * Movement uses the navmesh when the map has one (L_Arena); without it bots hold their ground and turn, as before.
 *
 * Tuning is config-driven: override any value under [/Script/Ironveil.IronveilBotController] in DefaultGame.ini.
 */
UCLASS(config = Game)
class IRONVEIL_API AIronveilBotController : public AAIController, public ICombatFeedbackReceiver
{
	GENERATED_BODY()

public:
	AIronveilBotController();

	UInventoryComponent* GetInventory() const { return Inventory; }

	/**
	 * How well this bot fights, from 0 (weakest) to 1 (as tuned below). Lower skill reacts later, misses by more,
	 * settles its aim more slowly and pauses longer between bursts. Set by the game mode (?BotSkill) when it spawns.
	 */
	void SetSkill(float InSkill);

	/** This life starts in the plane: come down on Spot, and think of nothing else until then. */
	void PlanDrop(const FVector& Spot);

	// The activity interface the StateTree nodes use.
	bool CanStartActivity(EIronveilBotActivity Activity) const;
	/** False when it cannot start now. */
	bool BeginActivity(EIronveilBotActivity Activity);
	/** False once the activity is over (done, failed, or a higher-priority one can start). */
	bool TickActivity(EIronveilBotActivity Activity, float DeltaSeconds);
	void EndActivity(EIronveilBotActivity Activity);

	virtual void Tick(float DeltaSeconds) override;
	virtual void InitPlayerState() override;
	virtual FVector GetFocalPointOnActor(const AActor* Actor) const override;

	// ICombatFeedbackReceiver: being shot makes the bot turn toward the attacker.
	virtual void ReceiveDamageTaken(const FDamageResult& Result) override;

protected:
	virtual void BeginPlay() override;
	virtual void OnPossess(APawn* InPawn) override;
	virtual void OnUnPossess() override;

private:
	AIronveilCharacter* GetBotCharacter() const;
	bool IsMatchInProgress() const;
	bool HasNavigation() const;
	APawn* SelectTarget() const;
	void SetTarget(APawn* NewTarget);
	/** The attack slots allow fighting Target now (UIronveilBotAttackSlots): always for bots, rationed for humans. */
	bool MayAttack(const APawn& Target) const;
	/** Gives back the attack slot this bot holds, if any. */
	void ReleaseAttackSlot();
	/** On the way down from the plane: steers, and logs how near the spot it landed. */
	void UpdateDrop(AIronveilCharacter& Bot);
	/** On the airfield before the flight: strolls about, stands, looks round, until it is sent aboard. */
	void UpdateWaiting(AIronveilCharacter& Bot);
	/** Starts or stops the StateTree with the match and the bot's life; runs the built-in choice when there is none. */
	void UpdateBrain(float DeltaSeconds);
	void StopBrain(const TCHAR* Reason);
	void HandlePawnDeath(const FDamageResult& KillingBlow);
	void RunFallbackBrain(float DeltaSeconds);
	bool IsHigherPriorityAvailable(EIronveilBotActivity Activity) const;

	void UpdateAimAndFire(AIronveilCharacter* Bot);
	void UpdateEngageMovement(AIronveilCharacter* Bot);
	void UpdateIdleTurn(AIronveilCharacter* Bot, float DeltaSeconds);
	void Disengage(AIronveilCharacter* Bot);
	AIronveilItemPickup* FindPickupGoal() const;
	/** Useful (the pickup would be taken) and needed: ammo only for a carried weapon that is running low. */
	bool IsWorthLooting(const AIronveilItemPickup& Pickup, const AIronveilCharacter& Bot) const;
	/** Hurt badly, or reloading, while an enemy is in sight. */
	bool NeedsCover(const AIronveilCharacter& Bot) const;
	/** The cover spot found recently enough to trust (searched at most every CoverSearchInterval). */
	bool HasCoverSpot() const;
	/** The nearest reachable spot, not closer to Threat, that Threat cannot see; bOutCrouch when only crouching hides. */
	bool FindCover(const APawn& Threat, FVector& OutSpot, bool& bOutCrouch) const;
	/** The nearest living enemy, wherever it is: the rough goal of a hunt. */
	APawn* FindHuntTarget() const;
	/** Gunfire heard recently enough to go and look. */
	bool HasLead() const;
	/** Where the next roam goes and why (for the log). */
	bool StartRoamMove(const AIronveilCharacter& Bot, const TCHAR*& OutKind);

	UFUNCTION()
	void HandleTargetPerceptionUpdated(AActor* Actor, FAIStimulus Stimulus);
	/** A navigable point near Desired, or Desired itself without navigation data. */
	bool ProjectToNavigation(const FVector& Desired, FVector& OutLocation) const;
	bool IsMoving() const;

	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UAIPerceptionComponent> Perception;

	UPROPERTY()
	TObjectPtr<UAISenseConfig_Sight> SightConfig;

	/** Gunfire (reported by the weapons on the server) is heard through walls within its range. */
	UPROPERTY()
	TObjectPtr<UAISenseConfig_Hearing> HearingConfig;

	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UInventoryComponent> Inventory;

	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UStateTreeAIComponent> Brain;

	/** The decision tree (ST_Bot). Loaded by path, so DefaultGame.ini always cooks its folder. */
	UPROPERTY(EditDefaultsOnly, Category = "Bot")
	TSoftObjectPtr<UStateTree> BrainTree;

	/** Delay between first seeing a target and opening fire (at full skill; see SetSkill). */
	UPROPERTY(Config, EditDefaultsOnly, Category = "Bot|Combat", meta = (ClampMin = "0.0", Units = "s"))
	float ReactionTime = 0.6f;

	/** Aim error radius when a target is first acquired; shrinks to AimErrorMin over AimSettleTime. */
	UPROPERTY(Config, EditDefaultsOnly, Category = "Bot|Combat", meta = (ClampMin = "0.0", Units = "cm"))
	float AimErrorAtAcquire = 160.f;

	UPROPERTY(Config, EditDefaultsOnly, Category = "Bot|Combat", meta = (ClampMin = "0.0", Units = "cm"))
	float AimErrorMin = 40.f;

	UPROPERTY(Config, EditDefaultsOnly, Category = "Bot|Combat", meta = (ClampMin = "0.01", Units = "s"))
	float AimSettleTime = 3.f;

	UPROPERTY(Config, EditDefaultsOnly, Category = "Bot|Combat", meta = (ClampMin = "0.05", Units = "s"))
	float AimErrorRerollInterval = 0.35f;

	UPROPERTY(Config, EditDefaultsOnly, Category = "Bot|Combat", meta = (ClampMin = "0.05", Units = "s"))
	float BurstDuration = 0.6f;

	UPROPERTY(Config, EditDefaultsOnly, Category = "Bot|Combat", meta = (ClampMin = "0.05", Units = "s"))
	float BurstPause = 0.7f;

	/** Engaging: farther than this the bot closes in, nearer than EngageRetreatDistance it backs off; between, it strafes. */
	UPROPERTY(Config, EditDefaultsOnly, Category = "Bot|Combat", meta = (ClampMin = "0.0", Units = "cm"))
	float EngageApproachDistance = 2500.f;

	UPROPERTY(Config, EditDefaultsOnly, Category = "Bot|Combat", meta = (ClampMin = "0.0", Units = "cm"))
	float EngageRetreatDistance = 700.f;

	UPROPERTY(Config, EditDefaultsOnly, Category = "Bot|Movement", meta = (ClampMin = "0.1", Units = "s"))
	float StrafeIntervalMin = 0.8f;

	UPROPERTY(Config, EditDefaultsOnly, Category = "Bot|Movement", meta = (ClampMin = "0.1", Units = "s"))
	float StrafeIntervalMax = 2.f;

	/** How far to the side a strafe step goes (navmesh maps). */
	UPROPERTY(Config, EditDefaultsOnly, Category = "Bot|Movement", meta = (ClampMin = "0.0", Units = "cm"))
	float StrafeStepDistance = 450.f;

	/** Degrees per second the bot sweeps while it sees nobody and has nowhere to go. */
	UPROPERTY(Config, EditDefaultsOnly, Category = "Bot|Movement", meta = (ClampMin = "0.0"))
	float IdleTurnRate = 35.f;

	/** Roaming picks a random reachable point this far from a spot pulled RoamCentrePull of the way to the map's centre. */
	UPROPERTY(Config, EditDefaultsOnly, Category = "Bot|Movement", meta = (ClampMin = "100.0", Units = "cm"))
	float RoamRadius = 3500.f;

	UPROPERTY(Config, EditDefaultsOnly, Category = "Bot|Movement", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float RoamCentrePull = 0.4f;

	/** A move that makes no progress for this long is given up, so a bot never stays stuck. */
	UPROPERTY(Config, EditDefaultsOnly, Category = "Bot|Movement", meta = (ClampMin = "0.5", Units = "s"))
	float StuckTime = 2.5f;

	/** Pickups farther than this are not worth the walk. */
	UPROPERTY(Config, EditDefaultsOnly, Category = "Bot|Items", meta = (ClampMin = "0.0", Units = "cm"))
	float LootRadius = 4000.f;

	/** Ammo is fetched only while a carried weapon has fewer than this many magazines left in reserve. */
	UPROPERTY(Config, EditDefaultsOnly, Category = "Bot|Items", meta = (ClampMin = "0.0"))
	float LootAmmoMagazines = 2.f;

	/** Heal below this share of health, once nobody has been in sight for HealCalmTime. */
	UPROPERTY(Config, EditDefaultsOnly, Category = "Bot|Items", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float HealBelowHealth = 0.65f;

	UPROPERTY(Config, EditDefaultsOnly, Category = "Bot|Items", meta = (ClampMin = "0.0", Units = "s"))
	float HealCalmTime = 2.f;

	/** In a fight below this share of health the bot looks for cover (then heals there if it carries a medkit). */
	UPROPERTY(Config, EditDefaultsOnly, Category = "Bot|Tactics", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float TakeCoverBelowHealth = 0.4f;

	/** How long a bot stays in cover before fighting on, and how long before it will run for cover again. */
	UPROPERTY(Config, EditDefaultsOnly, Category = "Bot|Tactics", meta = (ClampMin = "0.0", Units = "s"))
	float CoverHoldTime = 3.f;

	UPROPERTY(Config, EditDefaultsOnly, Category = "Bot|Tactics", meta = (ClampMin = "0.0", Units = "s"))
	float CoverCooldown = 5.f;

	/** With no enemy seen, heard or felt for this long, roaming heads for the area of the nearest enemy. */
	UPROPERTY(Config, EditDefaultsOnly, Category = "Bot|Tactics", meta = (ClampMin = "1.0", Units = "s"))
	float HuntAfterSeconds = 15.f;

	/** A hunt aims anywhere within this distance of the enemy, so bots find the area, not the exact spot. */
	UPROPERTY(Config, EditDefaultsOnly, Category = "Bot|Tactics", meta = (ClampMin = "0.0", Units = "cm"))
	float HuntSpread = 1500.f;

	/** How long heard gunfire stays worth walking to. */
	UPROPERTY(Config, EditDefaultsOnly, Category = "Bot|Tactics", meta = (ClampMin = "0.0", Units = "s"))
	float InvestigateTime = 10.f;

	TWeakObjectPtr<APawn> CurrentTarget;
	double TargetAcquiredTime = 0.0;
	double TargetLostTime = -1000.0;
	double NextAimRerollTime = 0.0;
	double NextBurstToggleTime = 0.0;
	double NextStrafeChangeTime = 0.0;
	FVector AimErrorOffset = FVector::ZeroVector;
	float StrafeDirection = 0.f;
	bool bBursting = false;

	TOptional<FVector> PendingThreatLocation;
	double ThreatFocusUntil = 0.0;

	/** The player whose attack slot this bot holds; kept for a while after losing sight, so it can go and look. */
	TWeakObjectPtr<const APawn> SlotTarget;
	double SlotHeldUntil = 0.0;
	/** Whoever shot this bot last, and until when that lets it fight back beyond the usual one attacker. */
	TWeakObjectPtr<const APawn> ProvokedBy;
	double ProvokedUntil = 0.0;

	// The activity in progress, for the fallback brain and for stuck checks.
	TOptional<EIronveilBotActivity> FallbackActivity;
	double ActivityStartTime = 0.0;
	double ActivityPauseUntil = 0.0;
	double LastProgressTime = 0.0;
	FVector LastProgressLocation = FVector::ZeroVector;
	TWeakObjectPtr<AIronveilItemPickup> LootGoal;
	/** Last time an enemy was seen, heard or hit us; hunting starts HuntAfterSeconds after it. */
	double LastEnemyContactTime = 0.0;
	TOptional<FVector> InvestigateLocation;
	double InvestigateUntil = 0.0;
	bool bRoamingToLead = false;
	/** The enemy a hunt is heading for; the hunt is called off once that player's attack slots fill up. */
	TWeakObjectPtr<const APawn> HuntPrey;
	double NextTakeCoverTime = 0.0;
	bool bCrouchInCover = false;
	mutable TOptional<FVector> CachedCoverSpot;
	mutable bool bCachedCoverCrouch = false;
	mutable double NextCoverSearchTime = 0.0;
	/** Pickups a bot recently failed to reach, ignored for a while. */
	TMap<TWeakObjectPtr<AIronveilItemPickup>, double> IgnoredPickups;
	FIronveilDropPilot DropPilot;
	bool bDropping = false;
	/** Waiting on the airfield: where it is strolling to, how fast, and until when it stands and looks round once there. */
	FVector StrollTo = FVector::ZeroVector;
	float StrollPace = 0.f;
	double StandsUntil = 0.0;

	TWeakObjectPtr<UHealthComponent> WatchedHealth;
	FDelegateHandle PawnDeathHandle;
	bool bHasBrainTree = false;
	bool bBrainRunning = false;
};

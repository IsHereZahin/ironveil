#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "IronveilCharacter.generated.h"

class AIronveilLootBox;
class AIronveilWeapon;
class UAnimInstance;
class UAnimMontage;
class UAnimSequenceBase;
class UArmorComponent;
class UCameraComponent;
class UCapsuleComponent;
class UDamageType;
class UEquipmentComponent;
class AIronveilItemPickup;
class UHealingDefinition;
class UHealthComponent;
class UIronveilCharacterMovementComponent;
class ULagCompensationComponent;
class UMaterialInstanceDynamic;
class USkeletalMesh;
class USphereComponent;
class USpringArmComponent;
class UThrowComponent;
class UWeaponCarryComponent;
enum class EWeaponSlot : uint8;
struct FDamageResult;

/**
 * The one pawn class for humans and bots. It owns the body (the animated mannequin, the cameras, hitboxes) and
 * exposes *intents* (move, sprint, crouch, aim, fire, reload, switch weapon, heal, interact). Controllers decide when
 * to call them; components do the work.
 *
 * The local player sees it in third person over the right shoulder; scoping switches to the eye camera.
 */
UCLASS()
class IRONVEIL_API AIronveilCharacter : public ACharacter
{
	GENERATED_BODY()

public:
	AIronveilCharacter(const FObjectInitializer& ObjectInitializer);

	// Intents. Called by AIronveilPlayerController (humans) and AIronveilBotController (bots).
	/** X = strafe right, Y = forward, both relative to the control yaw. */
	void MoveInput(const FVector2D& Input);
	void StartSprint();
	void StopSprint();
	/** Crouch, or stand back up. Sprinting and jumping also stand the character up; from prone it crouches. */
	void ToggleCrouch();
	/** Lie down (from any stance), or get up to a crouch. Jump also gets up to a crouch, and sprint stands. */
	void ToggleProne();
	void StartAim();
	void StopAim();
	/** While scoped, steps to the weapon's next magnification. */
	void CycleScopeZoom();
	void StartFire();
	void StopFire();
	void Reload();
	/** Draws the slot's weapon; asking for the weapon already in hand puts it away instead, leaving the hands free. */
	void EquipWeaponSlot(EWeaponSlot Slot);
	void EquipNextWeapon();
	/** Grenades: hold to aim (the pin comes out and the arc shows), release to throw. See UThrowComponent. */
	void StartThrowAim();
	void ReleaseThrow();
	void CancelThrowAim();
	/**
	 * Starts using a carried healing item: Preferred when it is carried and would help, else the one that heals the
	 * most now (the quicker on a tie). The server checks it can be used and times it.
	 */
	void StartHealing(TSubclassOf<UHealingDefinition> Preferred = nullptr);
	/**
	 * The healing item a use now would take: Preferred when it is carried and would help, otherwise the one that heals
	 * the most (the quicker of two that heal the same); none when nothing would help. The owner's client can ask it too,
	 * for the heal button's icon: the inventory replicates to its owner.
	 */
	TSubclassOf<UHealingDefinition> FindHealingItem(TSubclassOf<UHealingDefinition> Preferred) const;
	/** Takes or swaps for the nearest pickup in reach; the server looks for it, so a client cannot name one. */
	void Interact();

	/** Takes (or swaps for) Pickup, picked from the nearby list; the server checks it is within reach. */
	void TakePickup(AIronveilItemPickup* Pickup);

	/** Server: a flashbang blinded this player for Seconds (bots hold their fire; a player's screen goes white). */
	void ApplyFlash(float Seconds);
	/** Server: still blinded by a flash. */
	bool IsFlashed() const;
	/** On the player's own machine: how white their screen is now, 1 at first, fading to 0. */
	float GetFlashAmount() const;

	/** Firing, sprinting, reloading, switching and death interrupt healing. Decided on the server; predicted on the owner. */
	void InterruptHealing();
	bool IsHealing() const { return HealEndTime > 0.0; }
	/**
	 * Healing, or asked to on this machine so lately that the server's start may still be on its way: an owning client
	 * only learns of its heal through HealEndTime, a round trip and a replication later.
	 */
	bool IsHealingOrStarting() const;
	/** 0 to 1 through the current use. */
	float GetHealingProgress() const;
	float GetInteractRange() const { return InteractRange; }

	bool IsAlive() const;

	/**
	 * Free to fight: alive, not knocked down, not lying where a blast threw them, not busy reviving a teammate. Every
	 * action (shooting, aiming, reloading, switching, throwing, healing, stance changes, sprint, jump) checks it.
	 */
	bool CanAct() const;

	/** Down, crawling and bleeding out until a teammate revives them (UHealthComponent::IsKnockedDown). */
	bool IsKnockedDown() const;

	/** Thrown by a blast and not yet back on their feet. */
	bool IsBlownOver() const { return bBlownOver; }

	/** Reviving a knocked-down teammate (Interact next to them starts and stops it). */
	bool IsReviving() const { return ReviveTarget != nullptr; }
	AIronveilCharacter* GetReviveTarget() const { return ReviveTarget; }

	/** 0 to 1 through the revive this character is giving, or (knocked down) receiving. */
	float GetReviveProgress() const;
	/** Seconds left of that revive. */
	float GetReviveSecondsLeft() const { return (1.f - GetReviveProgress()) * ReviveSeconds; }

	/** The knocked-down teammate within reach this character could revive now, or null. */
	AIronveilCharacter* FindRevivable() const;

	/** Whoever is reviving this knocked-down character, or null. */
	AIronveilCharacter* FindReviver() const;

	/**
	 * Server: thrown by a blast with Velocity, through the movement (no teleport: the owner flies the same arc). With
	 * bKnockOver the character lands lying down and gets up after BlastGetUpSeconds.
	 */
	void ApplyBlastLaunch(const FVector& Velocity, bool bKnockOver);

	/** Asks the server for entry Index of a loot box in reach. */
	void TakeLoot(AIronveilLootBox* Box, int32 Index);

	/** Cosmetic: both hands planted and pushing through, as the vault carries the body over. */
	void PlayVaultAnimation();

	/**
	 * The torso as a line from the hips to the top of the chest, along the body hitbox: where shot assistance bends
	 * shots toward. It follows the stance with the hitbox, and the server's lag-compensation rewind moves it too.
	 */
	void GetTorsoLine(FVector& OutLow, FVector& OutHigh) const;
	/** The middle of the head hitbox, where shot assistance bends a shot that just misses high (rewound like the torso). */
	FVector GetHeadCentre() const;
	bool IsAiming() const { return bIsAiming; }
	bool IsSprinting() const;
	/** Lying down. The owner and the server know it from the moves; other machines from bIsProneReplicated. */
	bool IsProne() const;

	/** The magnification the player's scope shows now, or 1 when not scoped. */
	float GetScopeZoom() const;

	/** Server: mirrors the aim flag a remote player's saved moves carry (see UIronveilCharacterMovementComponent). */
	void SetAimingFromMovement(bool bNewAiming) { bIsAiming = bNewAiming; }

	UHealthComponent* GetHealth() const { return Health; }
	UArmorComponent* GetArmor() const { return Armor; }
	UEquipmentComponent* GetEquipment() const { return Equipment; }
	UWeaponCarryComponent* GetWeaponCarry() const { return WeaponCarry; }
	UThrowComponent* GetThrow() const { return Throw; }
	UIronveilCharacterMovementComponent* GetIronveilMovement() const;

	/**
	 * True when the player controlling this character on this machine is looking through the scope: their own body
	 * and weapon are hidden from them. Otherwise, and for everyone else (spectators included), the body is seen.
	 */
	bool IsViewedInFirstPerson() const { return bIsAiming && IsLocallyControlled() && IsPlayerControlled(); }
	/** From this magnification the view is through a scope's lens; below it, over the weapon's sight in the player's own hands. */
	static constexpr float ScopeLensMinZoom = 3.f;
	/** Looking over the weapon itself, held up in front of the eye (this machine's player only). */
	bool IsAimingOverSight() const { return bSightViewApplied; }
	/** Through a lens nothing of the body or its weapon is in the way. */
	bool IsBodyHiddenFromPlayer() const { return IsViewedInFirstPerson() && !bSightViewApplied; }

	/** The camera the local player sees from now (the scope's eye camera while scoped), and the shoulder camera's boom. */
	const UCameraComponent* GetActiveCamera() const;
	const USpringArmComponent* GetCameraBoom() const;

	/** A weapon becomes the one in hand (its draw may still be under way). */
	void HandleWeaponEquipped(const AIronveilWeapon& Weapon);

	/** Cosmetic, the local player's view only: a shot's kick (1 = a full one) pushes the camera back a little and settles. */
	void AddFireKick(float Strength);

	/** Cosmetic: plays an upper-body montage, stretched to Duration seconds when given. */
	void PlayWeaponMontage(const TSoftObjectPtr<UAnimMontage>& Montage, float Duration = 0.f);

	/** Jumping while crouched stands up instead. */
	virtual void Jump() override;
	virtual void Landed(const FHitResult& Hit) override;
	virtual void OnStartCrouch(float HalfHeightAdjust, float ScaledHalfHeightAdjust) override;
	virtual void OnEndCrouch(float HalfHeightAdjust, float ScaledHalfHeightAdjust) override;

	virtual void Tick(float DeltaSeconds) override;
	virtual void PossessedBy(AController* NewController) override;
	virtual void UnPossessed() override;
	virtual void OnRep_PlayerState() override;
	virtual void FellOutOfWorld(const UDamageType& DamageType) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

protected:
	virtual void BeginPlay() override;
	virtual void NotifyControllerChanged() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	/** Over the sight the weapon is nearer than the usual near plane, so that comes closer too. */
	virtual void CalcCamera(float DeltaTime, FMinimalViewInfo& OutResult) override;

private:
	/** Applies IsBodyHiddenFromPlayer to the body and the held weapon on this machine. */
	void ApplyViewpoint();
	/** Starts or ends aiming over the weapon's own sight. */
	void SetSightView(bool bShown);
	/**
	 * Brings the body round the eye so that the sight of the weapon in its hands stands on the view's axis. The shot and
	 * the camera stay where they are: only the drawn body moves, right after its bones have, so nothing trails a frame.
	 */
	void PlaceBodyBehindSight();
	/** The local player's cameras: third person or scope, the scope's zoom, and the view height through crouching. */
	void UpdateLocalView(float DeltaSeconds);
	/** Dead: draws the camera back and over the body. */
	void UpdateDeathView(float DeltaSeconds);
	/** Hitboxes follow the stance. They are fixed shapes, so the server never needs to animate the body. */
	void ApplyHitboxStance();
	void HandleDeath(const FDamageResult& KillingBlow);
	void HandleKnockedDownChanged(UHealthComponent* HealthComponent, bool bKnockedDown);
	void StartRevive(AIronveilCharacter& Target);
	void StopRevive();
	/** Server, every tick: the revive goes on while both stay put, and ends with the teammate back up. */
	void UpdateRevive();
	/** Server: up again after a blast threw this character over. */
	void GetUpAfterBlast();
	/** Cosmetic: rings spreading on the water round a wading character, more and wider the faster they go. */
	void UpdateWaterRipples(float DeltaSeconds);

	UFUNCTION(Client, Reliable)
	void ClientBlastLaunch(FVector_NetQuantize10 Velocity, bool bKnockOver);

	UFUNCTION(Server, Reliable)
	void ServerTakeLoot(AIronveilLootBox* Box, int32 Index);

	UFUNCTION()
	void OnRep_BlownOver();
	void HandleDeathStateChanged(UHealthComponent* HealthComponent, bool bIsDead);
	void PlayDeath();
	/** Every machine but a dedicated server: gives the body over to its own weight, pushed on (Push over 0) or back as it was falling. */
	void FallLimp(float Push);
	/** Mannequin, team colour and starting animation. Skipped on a dedicated server, which draws nothing. */
	void ApplyAppearance();
	void SetAiming(bool bNewAiming);

	/** Server: checks the use is allowed and starts its timer. */
	void BeginHealing();
	void FinishHealing();
	/** Server: what an item would heal now, within its cap (0 when it cannot help). */
	float GetHealingGain(const UHealingDefinition& Item) const;
	/** Server: one step of a drink's health coming in over time. */
	void TickHealOverTime();
	double GetServerTime() const;

	UFUNCTION(Server, Reliable)
	void ServerStartHealing(TSubclassOf<UHealingDefinition> Preferred);

	UFUNCTION(Server, Reliable)
	void ServerInterruptHealing();

	UFUNCTION(Client, Reliable)
	void ClientFlashed(float Seconds);

	UFUNCTION(Server, Reliable)
	void ServerInteract();

	UFUNCTION(Server, Reliable)
	void ServerTakePickup(AIronveilItemPickup* Pickup);

	/** Over-the-shoulder view, the normal camera. */
	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<USpringArmComponent> CameraBoom;

	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UCameraComponent> ThirdPersonCamera;

	/** At the eyes; active only while scoped. */
	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UCameraComponent> FirstPersonCamera;

	/** Hitboxes are the only parts of a character that block weapon traces; their tags give the hit zone. */
	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UCapsuleComponent> BodyHitbox;

	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<USphereComponent> HeadHitbox;

	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UHealthComponent> Health;

	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UArmorComponent> Armor;

	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UEquipmentComponent> Equipment;

	/** Where the carried weapons are on the body, and the hand moving them. Cosmetic. */
	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UWeaponCarryComponent> WeaponCarry;

	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UThrowComponent> Throw;

	/** Server: past positions, so remote players' shots are judged against the hitboxes they saw. */
	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<ULagCompensationComponent> LagCompensation;

	/** Field of view of the third-person camera, and the scope's 1x reference. */
	UPROPERTY(EditDefaultsOnly, Category = "Camera", meta = (ClampMin = "30.0", ClampMax = "120.0"))
	float HipFieldOfView = 90.f;

	UPROPERTY(EditDefaultsOnly, Category = "Camera", meta = (ClampMin = "0.0"))
	float FieldOfViewInterpSpeed = 14.f;

	/** A full shot kick: how far it pushes the shoulder camera back, how much it widens the view, how fast it settles. */
	UPROPERTY(EditDefaultsOnly, Category = "Camera", meta = (ClampMin = "0.0", Units = "cm"))
	float FireKickPullback = 6.f;

	UPROPERTY(EditDefaultsOnly, Category = "Camera", meta = (ClampMin = "0.0", Units = "deg"))
	float FireKickFieldOfView = 1.5f;

	UPROPERTY(EditDefaultsOnly, Category = "Camera", meta = (ClampMin = "0.0"))
	float FireKickRecovery = 16.f;

	/** How quickly the view follows the eyes down and up when crouching. */
	UPROPERTY(EditDefaultsOnly, Category = "Camera", meta = (ClampMin = "0.0"))
	float ViewHeightInterpSpeed = 10.f;

	/** The mannequins; each player gets one by player number, so a match shows both. */
	UPROPERTY(EditDefaultsOnly, Category = "Appearance")
	TArray<TSoftObjectPtr<USkeletalMesh>> BodyMeshes;

	/** The body's animation blueprint: every weapon's hold, and the hands changing weapon. */
	UPROPERTY(EditDefaultsOnly, Category = "Appearance")
	TSoftClassPtr<UAnimInstance> BodyAnimClass;

	/** Falls played on death, picked by whether the body was moving backwards. */
	UPROPERTY(EditDefaultsOnly, Category = "Appearance")
	TSoftObjectPtr<UAnimSequenceBase> DeathForwardAnimation;

	UPROPERTY(EditDefaultsOnly, Category = "Appearance")
	TSoftObjectPtr<UAnimSequenceBase> DeathBackwardAnimation;

	/** How long a bot's body stays after death. Human bodies stay so the death view has something to show. */
	UPROPERTY(EditDefaultsOnly, Category = "Death", meta = (ClampMin = "0.0", Units = "s"))
	float BotCorpseLifeSpan = 8.f;

	/** How close a pickup must be for Interact; checked on the server. */
	UPROPERTY(EditDefaultsOnly, Category = "Items", meta = (ClampMin = "50.0", Units = "cm"))
	float InteractRange = 160.f;

	/** Set locally by the controlling machine; the server also learns it from saved moves and replicates it to others. */
	UPROPERTY(Replicated)
	bool bIsAiming = false;

	/** The knocked-down teammate this character is reviving (server-set). */
	UPROPERTY(Replicated)
	TObjectPtr<AIronveilCharacter> ReviveTarget;

	/** When the revive began, on the server's clock (AGameStateBase::GetServerWorldTimeSeconds). */
	UPROPERTY(Replicated)
	double ReviveStartTime = 0.0;

	UPROPERTY(ReplicatedUsing = OnRep_BlownOver)
	bool bBlownOver = false;

	/** The blast's flight has ended on the ground; the character lies until GetUpTimer. */
	bool bBlownOverLanded = false;
	FTimerHandle GetUpTimer;

	UPROPERTY(EditDefaultsOnly, Category = "Knockdown", meta = (ClampMin = "0.5", Units = "s"))
	float ReviveSeconds = 5.f;

	/** How close a teammate must be to revive (and stay while reviving). */
	UPROPERTY(EditDefaultsOnly, Category = "Knockdown", meta = (ClampMin = "50.0", Units = "cm"))
	float ReviveRange = 220.f;

	/** Health a revived player gets back up with. */
	UPROPERTY(EditDefaultsOnly, Category = "Knockdown", meta = (ClampMin = "1.0"))
	float ReviveHealth = 20.f;

	/** How long a character a blast threw over lies before getting up. */
	UPROPERTY(EditDefaultsOnly, Category = "Knockdown", meta = (ClampMin = "0.2", Units = "s"))
	float BlastGetUpSeconds = 1.4f;

	UPROPERTY(EditDefaultsOnly, Category = "Animation")
	TSoftObjectPtr<UAnimMontage> VaultMontage = TSoftObjectPtr<UAnimMontage>(FSoftObjectPath(TEXT("/Game/Characters/Animations/AM_Vault.AM_Vault")));

	/** Seconds until the next ring on the water. */
	float RippleClock = 0.f;

	UPROPERTY(Replicated)
	bool bIsProneReplicated = false;

	/** The stance the hitboxes and eye height were last placed for, so they move once per change. */
	bool bProneApplied = false;

	/** Eyes above the floor while lying down (a little over the head, so the third-person view clears low cover). */
	UPROPERTY(EditDefaultsOnly, Category = "Camera", meta = (ClampMin = "0.0", Units = "cm"))
	float ProneEyeHeightAboveFloor = 42.f;

	/** Server time the current healing use completes; 0 while not healing. */
	UPROPERTY(Replicated)
	double HealEndTime = 0.0;

	UPROPERTY(Replicated)
	float HealDuration = 0.f;

	/** Server: the item the current use will consume. */
	TSubclassOf<UHealingDefinition> HealingItem;
	FTimerHandle HealTimer;

	/** Server: health still to come from a drink, the rate it comes at and the most it may bring health to. */
	/** Server: blinded until then. */
	double FlashedUntil = 0.0;
	/** The owner's screen: the flash started then and lasts this long. */
	double LocalFlashStart = -100.0;
	float LocalFlashSeconds = 0.f;

	/** Server: the item asked for by the use being started (null to choose). */
	TSubclassOf<UHealingDefinition> PreferredHealingItem;
	/** This machine's last StartHealing, in world seconds (IsHealingOrStarting). */
	double LocalHealRequestTime = -100.0;

	float HealOverTimeLeft = 0.f;
	float HealOverTimeRate = 0.f;
	float HealOverTimeCap = 0.f;
	FTimerHandle HealOverTimeTimer;

	/** One per mannequin material, carrying the team colour. */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInstanceDynamic>> BodyMaterials;

	/** Local player only: which of the weapon's scope magnifications is in use. */
	int32 ScopeZoomIndex = 0;
	/** Local player only: the current shot kick (see AddFireKick) and the scope's field of view before it. */
	float FireKick = 0.f;
	float ScopeFieldOfView = 0.f;
	/** Local player only: the cameras' height above the floor, easing toward the eyes' real height. */
	float ViewHeight = -1.f;
	/** Local player only: how far the camera has drawn back over the player's own body, 0 to 1. */
	float DeathView = 0.f;
	bool bScopeViewApplied = false;
	bool bSightViewApplied = false;
	/** Local player only: 0 as the weapon starts to come up to the eye, 1 once it is there. */
	float SightRaise = 0.f;
	FDelegateHandle BonesFinalizedHandle;
	bool bDeathPlayed = false;
};

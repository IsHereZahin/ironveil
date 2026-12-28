#pragma once

#include "CoreMinimal.h"
#include "Characters/IronveilBodyFacing.h"
#include "Characters/IronveilDeathView.h"
#include "Characters/IronveilFallGround.h"
#include "Characters/IronveilHitPose.h"
#include "Characters/IronveilSightSway.h"
#include "Drop/IronveilDeparture.h"
#include "Drop/IronveilDropPoses.h"
#include "Drop/IronveilDropStage.h"
#include "Drop/IronveilDropView.h"
#include "Drop/IronveilFalling.h"
#include "Drop/IronveilLandingSpot.h"
#include "Drop/IronveilTouchdown.h"
#include "GameFramework/Character.h"
#include "IronveilCharacter.generated.h"

class AIronveilLootBox;
class AIronveilWeapon;
class UAnimInstance;
class UAnimMontage;
class UArmorComponent;
class UCameraComponent;
class UCapsuleComponent;
class UContactShadeComponent;
class UDamageType;
class UEquipmentComponent;
class AIronveilItemPickup;
class UHealingDefinition;
class UHealthComponent;
class UIronveilCameraArm;
class UIronveilCanopyComponent;
class UIronveilPackComponent;
class UIronveilCharacterMovementComponent;
class UIronveilDropAir;
class UIronveilHitPlaces;
class ULagCompensationComponent;
class UMaterialInstanceDynamic;
class USkeletalMesh;
class USphereComponent;
class USpringArmComponent;
class UStaticMeshComponent;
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
	/** Firing would only click: the weapon in hand has no rounds, nor any to spare. */
	bool IsWeaponOutOfRounds() const;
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

	/**
	 * Firing, sprinting, reloading, switching and death interrupt healing. Decided on the server; predicted on the owner, for
	 * whom that also calls off a heal asked for so lately that the server has not answered yet.
	 */
	void InterruptHealing();
	/** On the owner's machine a heal called off there is over at once, whatever still arrives about it. */
	bool IsHealing() const { return HealEndTime > 0.0 && HealAskedAt > HealCalledOffAt; }
	/**
	 * Healing, or asked to on this machine so lately that the server's start may still be on its way: an owning client
	 * only learns of its heal through HealEndTime, a round trip and a replication later. What the player's own screen shows.
	 */
	bool IsHealingOrStarting() const;
	/** 0 to 1 through the current use, from the press on the player's own machine. */
	float GetHealingProgress() const;
	/** Server: when the heal that runs was asked for, as the asking machine knows the server's time. Of a heal and a reload the later one stands. */
	double GetHealAskedAt() const { return HealAskedAt; }
	float GetInteractRange() const { return InteractRange; }
	/**
	 * How far an item on the ground can lie and still be taken: the touch button, the Nearby list and the server all go by
	 * this one, so what one of them offers the others do too. Like every reach here it is measured from the middle of the
	 * body, some 45 cm above the item. What lies at the feet is mostly taken by walking over it.
	 */
	float GetPickupReach() const { return InteractRange + PickupReachBeyond; }

	bool IsAlive() const;

	/**
	 * Free to fight: alive, not knocked down, not lying where a blast threw them, not busy reviving a teammate. Every
	 * action (shooting, aiming, reloading, switching, throwing, healing, stance changes, sprint, jump) checks it.
	 */
	bool CanAct() const;
	/** CanAct, with a match to fight in: not while waiting for the plane (IsOffDuty). Everything the hands do checks it. */
	bool CanFight() const { return CanAct() && !IsOffDuty(); }

	/** Down, crawling and bleeding out until a teammate revives them (UHealthComponent::IsKnockedDown). */
	bool IsKnockedDown() const;

	/** Where this character is on the way down from the plane; None on their feet. */
	EIronveilDropStage GetDropStage() const;
	/** The local player's, under their canopy: where they will come down. */
	const FIronveilLandingSpot& GetLandingSpot() const { return LandingSpot; }
	/** Server: starts this life in the plane (AIronveilBattleRoyaleGameMode). */
	void BoardPlane();
	/** Server: sends them from the bunker's apron to their seat in the transport, on every machine by the same clock. */
	void GoAboard(const FIronveilBoarder& Way);
	/** Their way aboard; not set before it, nor in a match that begins in the plane. */
	const FIronveilBoarder& GetBoarder() const { return Boarder; }
	/** Waiting before the bunker or on the way aboard: free to run about there, with nothing in the hands and nobody to fight. */
	bool IsOffDuty() const;
	/** What the server grants a machine that asks: no weapon is drawn before the match, on the way aboard or in the plane. */
	bool MayDraw() const;
	/** The same for a shot, a reload, a throw or a bandage: not on the way down either. */
	bool MayUseHands() const;
	/** Every machine: shows and collides as the way down now asks. The movement calls it when its mode changes. */
	void HandleDropStageChanged();
	/** What the fall and the landing do to the drawn body besides the clip it shows (UIronveilAnimInstance puts it on). */
	FIronveilBodyTouch GetDropTouch() const;
	const FIronveilTouchdown& GetTouchdown() const { return Touchdown; }
	/** The haze, cloud and wind of the local player's way down; null before the first jump. */
	const UIronveilDropAir* GetDropAir() const { return DropAir; }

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

	/**
	 * The torso as a line from the hips to the top of the chest, along the body hitbox: where shot assistance bends
	 * shots toward. It follows the stance with the hitbox, and the server's lag-compensation rewind moves it too.
	 */
	void GetTorsoLine(FVector& OutLow, FVector& OutHigh) const;
	/** The middle of the head hitbox, where shot assistance bends a shot that just misses high (rewound like the torso). */
	FVector GetHeadCentre() const;
	bool IsAiming() const { return bIsAiming; }
	/** Aiming, just after a shot, or throwing: the weapon is up in whatever stance, and the body faces the view. */
	bool IsFighting() const;
	bool IsSprinting() const;

	/** Where the drawn body faces, and whether it runs that way with the weapon carried (FIronveilBodyFacing). */
	const FIronveilBodyFacing& GetBodyFacing() const { return BodyFacing; }
	/** Turns the body for this frame. The movement component calls it once the frame's move is done, on every machine. */
	void UpdateBodyFacing(float DeltaSeconds);
	/** A shot was fired from this body's hands (on whichever machine sees it): it faces the view for a moment. */
	void NoteShotFired();
	/** So shortly after a shot that the legs still go at the pace of firing. */
	bool IsSlowedByFire() const;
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
	/**
	 * From this magnification the view is through a scope's lens; below it, over the weapon's sight in the player's own hands.
	 * Every scope with a tube is on this side: its glass is a solid part of the model, and would stand before the enemy.
	 */
	static constexpr float ScopeLensMinZoom = 2.f;
	/** Looking over the weapon itself, held up in front of the eye (this machine's player only). */
	bool IsAimingOverSight() const { return bSightViewApplied; }
	/** Through a lens nothing of the body or its weapon is in the way, nor with the camera so near that the head would fill the picture. */
	bool IsBodyHiddenFromPlayer() const { return (IsViewedInFirstPerson() || bCameraInBody) && !bSightViewApplied; }
	/** The camera of this machine that looks along this player, their own or a spectator's, is so near: the camera manager decides, for everybody alike. */
	void SetCameraInBody(bool bIn);

	/** The camera the local player sees from now (the scope's eye camera while scoped), and the shoulder camera's boom. */
	const UCameraComponent* GetActiveCamera() const;
	const USpringArmComponent* GetCameraBoom() const;
	const UIronveilCameraArm& GetCameraArm() const;

	/** A weapon becomes the one in hand (its draw may still be under way). */
	void HandleWeaponEquipped(const AIronveilWeapon& Weapon);

	/** Cosmetic, the local player's view only: a shot's kick (1 = a full one) pushes the camera back a little and settles. */
	void AddFireKick(float Strength);
	/** How much nearer to the eye that kick has the sight or the scope, as a share of its distance. */
	float GetSightKick() const;

	/** Cosmetic: plays an upper-body montage, stretched to Duration seconds when given. */
	void PlayWeaponMontage(const TSoftObjectPtr<UAnimMontage>& Montage, float Duration = 0.f);
	/** Lets the arms go back to the hold, when what that montage shows has been called off. */
	void StopWeaponMontage(const TSoftObjectPtr<UAnimMontage>& Montage);

	/** Jumping while crouched stands up instead. */
	virtual void Jump() override;
	/** On the way down the button works while it is held, so it is not let go after a single move. */
	virtual void ClearJumpInput(float DeltaTime) override;
	virtual void Restart() override;
	virtual void Landed(const FHitResult& Hit) override;
	virtual void OnStartCrouch(float HalfHeightAdjust, float ScaledHalfHeightAdjust) override;
	virtual void OnEndCrouch(float HalfHeightAdjust, float ScaledHalfHeightAdjust) override;

	virtual void Tick(float DeltaSeconds) override;
	virtual void PossessedBy(AController* NewController) override;
	virtual void UnPossessed() override;
	virtual void OnRep_PlayerState() override;
	virtual void FellOutOfWorld(const UDamageType& DamageType) override;
	virtual void PostNetReceiveLocationAndRotation() override;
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
	/** The weapon coming up to the eye and stirring there. */
	void UpdateSight(float DeltaSeconds);
	/** The arms are still down by the body as the weapon is put before the eye: their sleeves would lie across the lens, so for these few pictures only the weapon is drawn. */
	bool AreArmsBehindSight() const;
	/** Over the sight the body is drawn without its head, and its shadow on the ground would have none either: a stand-in gives it one. */
	void SetHeadShadow(bool bShown);
	/**
	 * Brings the body round the eye so that the sight of the weapon in its hands stands on the view's axis. The shot and
	 * the camera stay where they are: only the drawn body moves, right after its bones have, so nothing trails a frame.
	 */
	void PlaceBodyBehindSight();
	/** The local player's cameras: third person or scope, the scope's zoom, and the view height through crouching. */
	void UpdateLocalView(float DeltaSeconds);
	/** The local player's shoulder camera on the way down: round the plane, behind the falling body, under the canopy. */
	void UpdateDropView(float DeltaSeconds);
	/** Turns the local player's view down to what matters as each stage begins, until they look round themselves. */
	void UpdateDropLook(float DeltaSeconds);
	/** The stick under the canopy as a way to fly: ahead where the player looks, to a side a turn, back the brakes. */
	FVector GetCanopySteering(const FVector2D& Stick) const;
	/** The haze, cloud and wind the local player falls through. */
	void UpdateDropAir(float DeltaSeconds);
	/** Lays the drawn body flat in free fall and turns the canopy with it. Returns the tilt over its facing. */
	FQuat UpdateDropPose(float DeltaSeconds);
	/** On this machine, high over the ground: a body, or its wing, about to pass right by the eye, or between it and the player looked at or that one's wing. */
	bool IsInViewersWay() const;
	/** The middle of the canopy they hang under, if they do. */
	TOptional<FVector> GetWingMiddle() const;
	/** Is not drawn for as long as that is so. */
	void KeepOutOfViewersWay();
	/** The same on the way to the seat and in it: as the floor under the feet lies. */
	FQuat UpdateBoardingPose();
	/** The canopy, the pack and the drop's moves, read and made while there is time: waiting for the transport, or aboard. */
	void GetReadyToDrop();
	/** The pack and the canopy in it, on the body from the waiting on. */
	void WearPack(bool bOpen);
	/** The way the body faces over the land, however fast its player steers there (FIronveilFalling); not set on the ground. */
	TOptional<float> UpdateDropFacing(float DeltaSeconds);
	/** The clip of the drop it shows, and how it comes down on the ground and stands up again (FIronveilTouchdown): in every view, over the sight too. */
	void UpdateDropMoves(float DeltaSeconds);
	void UpdateTouchdown(float DeltaSeconds);
	/** Another machine's player, down already by the server's word but still drawn on the last of the way: a moment behind, as all of theirs. */
	bool IsStillComingDown() const;
	/** How far another machine's player is drawn over where they are (cm). */
	float GetDrawnOver() const;
	/** Anything of this body's own, for no two to move alike. */
	uint32 GetDropSeed() const;
	/** The owner's machine: gets aboard once it knows that this life starts there. */
	void BoardIfStartingAboard();
	/** The owner's machine, every tick: sets off for the seat once it has been given one. */
	void GoAboardWhenSent();

	UFUNCTION()
	void OnRep_StartsAboard();

	/** Dead: draws the camera back and over the body. */
	void UpdateDeathView(float DeltaSeconds);
	/**
	 * How far the shoulder camera is still under or over where the feet have come to: it follows them up and down a
	 * moment late, so that a jump lifts the body in the picture and not the whole view, and steps do not shake it. Over a
	 * wall it goes with the hips instead.
	 */
	float UpdateViewRise(float DeltaSeconds);
	/** The hitboxes and the eyes' height go with the stance. */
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
	/** bLongAgo: this machine only now hears of it, and finds the body lying. */
	void PlayDeath(bool bLongAgo);
	/** Every machine but a dedicated server: down to the ground out of the stance and the speed (Going) it had, flat where there is level room to lie, else limp. */
	void FallOver(const FVector& Going, bool bOnGround, bool bLongAgo);
	/** Every tick of a body in a clip: turns it over to the ground's slope and rides it down on that, and keeps it there however its player looks round. */
	void UpdateFall(float DeltaSeconds);
	/** Where it lies: known from the moment of death where a clip lays it down, else where it is now. */
	FIronveilDeathView::FLying GetLying() const;
	/** Every machine but a dedicated server: gives the body over to its own weight. False without the bodies for it. */
	bool GoLimp();
	/** Limp on the ground, pushed on (Push over 0) or back as it was falling. */
	void FallLimp(float Push);
	/** Shot on the way down: limp out of the pose it is in, on at the speed it had (Going), slowly over and over. */
	void FallFromAir(const FVector& Going);
	/** The body, its team colour and starting animation. Skipped on a dedicated server, which draws nothing. */
	void ApplyAppearance();
	/** Dyes the uniform for whoever looks on this machine: their own body, their team's or an enemy's. */
	void ApplyUniformColor();
	void SetAiming(bool bNewAiming);

	/** Server: checks the use is allowed and starts its timer. */
	void BeginHealing();
	void FinishHealing();
	/** Server: what an item would heal now, within its cap (0 when it cannot help). */
	float GetHealingGain(const UHealingDefinition& Item) const;
	/** Server: one step of a drink's health coming in over time. */
	void TickHealOverTime();
	double GetServerTime() const;

	/** AskedAt is the server's time of the press, as the asking machine knows it. It only puts that player's own heals and reloads in order. */
	UFUNCTION(Server, Reliable, WithValidation)
	void ServerStartHealing(TSubclassOf<UHealingDefinition> Preferred, double AskedAt);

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

	/**
	 * Into a scope the view's angle narrows evenly over this time, and widens again on the way out while the camera draws back
	 * over the shoulder: a straight line from the first picture on, as in Free Fire, and sooner there than its 0.18 to 0.2 s.
	 */
	UPROPERTY(EditDefaultsOnly, Category = "Camera", meta = (ClampMin = "0.01", Units = "s"))
	float ScopeSeconds = 0.12f;

	/** A full shot kick from the hip: how far it pushes the shoulder camera back, how much it widens the view, how fast it settles. */
	UPROPERTY(EditDefaultsOnly, Category = "Camera", meta = (ClampMin = "0.0", Units = "cm"))
	float FireKickPullback = 6.f;

	UPROPERTY(EditDefaultsOnly, Category = "Camera", meta = (ClampMin = "0.0", Units = "deg"))
	float FireKickFieldOfView = 1.5f;

	UPROPERTY(EditDefaultsOnly, Category = "Camera", meta = (ClampMin = "0.0"))
	float FireKickRecovery = 16.f;

	/** How quickly the view follows the eyes down and up when crouching. */
	UPROPERTY(EditDefaultsOnly, Category = "Camera", meta = (ClampMin = "0.0"))
	float ViewHeightInterpSpeed = 16.f;

	/** The body every player wears. */
	UPROPERTY(EditDefaultsOnly, Category = "Appearance")
	TSoftObjectPtr<USkeletalMesh> BodyMesh;

	/** The body's animation blueprint: every weapon's hold, and the hands changing weapon. */
	UPROPERTY(EditDefaultsOnly, Category = "Appearance")
	TSoftClassPtr<UAnimInstance> BodyAnimClass;

	/** Falls played on death, picked by how the body was moving (FallOver); how far each reaches is with that code. */
	UPROPERTY(EditDefaultsOnly, Category = "Appearance")
	TSoftObjectPtr<UAnimMontage> DeathForwardAnimation;

	UPROPERTY(EditDefaultsOnly, Category = "Appearance")
	TSoftObjectPtr<UAnimMontage> DeathRunningAnimation;

	UPROPERTY(EditDefaultsOnly, Category = "Appearance")
	TSoftObjectPtr<UAnimMontage> DeathBackwardAnimation;

	UPROPERTY(EditDefaultsOnly, Category = "Appearance")
	TSoftObjectPtr<UAnimMontage> DeathLyingAnimation;

	/** How long a bot's body stays after death. Human bodies stay so the death view has something to show. */
	UPROPERTY(EditDefaultsOnly, Category = "Death", meta = (ClampMin = "0.0", Units = "s"))
	float BotCorpseLifeSpan = 8.f;

	/** How close a pickup must be for Interact; checked on the server. */
	UPROPERTY(EditDefaultsOnly, Category = "Items", meta = (ClampMin = "50.0", Units = "cm"))
	float InteractRange = 160.f;

	/** So much further may an item be that is asked for by name: a pile spreads. */
	static constexpr float PickupReachBeyond = 100.f;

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

	/** Seconds until the next ring on the water. */
	float RippleClock = 0.f;

	UPROPERTY(Replicated)
	bool bIsProneReplicated = false;

	/** The stance the hitboxes and eye height were last placed for, so they move once per change. */
	bool bProneApplied = false;

	/** Eyes above the floor while lying down, where the prone clips have them. */
	UPROPERTY(EditDefaultsOnly, Category = "Camera", meta = (ClampMin = "0.0", Units = "cm"))
	float ProneEyeHeightAboveFloor = 40.5f;

	/** Server time the current healing use completes; 0 while not healing. */
	UPROPERTY(Replicated)
	double HealEndTime = 0.0;

	/** The request the server has answered last, granted or not (ServerStartHealing's AskedAt); only the owner is told. */
	UPROPERTY(Replicated)
	double HealAskedAt = 0.0;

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
	/** An owning client's last StartHealing: in world seconds, as sent to the server, and how long that item takes (IsHealingOrStarting). */
	double LocalHealRequestTime = -100.0;
	double LocalHealAskedAt = 0.0;
	float LocalHealDuration = 0.f;
	/** An owning client has called off everything it asked for up to here: the server may still tell it that such a heal began. */
	double HealCalledOffAt = -1.0;

	float HealOverTimeLeft = 0.f;
	float HealOverTimeRate = 0.f;
	float HealOverTimeCap = 0.f;
	FTimerHandle HealOverTimeTimer;

	/** Aiming, just after a shot, throwing, or in a stance that follows the view: the body faces where the player looks. */
	bool ShouldBodyFaceView() const;
#if !UE_BUILD_SHIPPING
	/** ironveil.DrawHitboxes 2: how far the head's hitbox is off the drawn skull. */
	void LogHitFit() const;
#endif
	/** How far the player looks up (degrees), the same on every machine. */
	double GetViewPitch() const;
	/** Where the head is now, by the clips' measures (HitPlaces). Every machine, the server too, which animates no body. */
	void UpdateHitPose(float DeltaSeconds);
	/** Puts the hitboxes over the body as it is turned and leaning, or lies along the ground. */
	void PlaceHitboxes();
	/** The scope's field of view for this frame. */
	void UpdateScopeZoom(float DeltaSeconds);

	/** Turns a body that lies down to the ground under it, or on a slope one end is in it and the other over it. The server too, for the hitboxes. */
	void UpdateLyingSlope(float DeltaSeconds);

	FIronveilBodyFacing BodyFacing;
	UPROPERTY(Transient)
	TObjectPtr<const UIronveilHitPlaces> HitPlaces;
	FIronveilHitPose HitPose;
	/** From level to how the body lies on the ground, in the world. */
	FQuat LyingSlope = FQuat::Identity;
	/** Whether the player crouched when they last lay down by the button; the owner's machine only. */
	bool bLayDownCrouched = false;
	/** World seconds of the last shot this machine saw from this character. */
	double LastShotFiredTime = -100.0;
	/** The weapon is still up from that shot. */
	bool bHeldUpAfterShot = false;

	/** This life starts in the plane. The owner's machine is told; the others see it by the replicated movement mode. */
	UPROPERTY(ReplicatedUsing = OnRep_StartsAboard)
	bool bStartsAboard = false;
	UPROPERTY(Replicated)
	FIronveilBoarder Boarder;
	/** The stage this machine last dressed the body for. */
	EIronveilDropStage ShownDropStage = EIronveilDropStage::None;
	UPROPERTY(Transient)
	TObjectPtr<UIronveilDropAir> DropAir;
	/** The move the drawn body makes in the air, and how far it leans into its steering. */
	UPROPERTY(Transient)
	FIronveilDropPoses DropPoses;
	FRotator DropLean = FRotator::ZeroRotator;
	/** How it lies on the wind, while it is over the land at all, and how it comes down on it. */
	FIronveilFalling DropFall;
	bool bFallBegun = false;
	FIronveilTouchdown Touchdown;
	/** How long this machine has already held back a landing it was told of (IsStillComingDown). */
	float LandingHeldFor = 0.f;
	/** Seconds in this stage, and whether it began at the plane's ramp. */
	float DropStageFor = 0.f;
	bool bOffTheRamp = false;
	/** Local player only: the camera is on its way between the drop's views and the shoulder's. */
	bool bDropView = false;
	FIronveilDropView DropEye;
	/** Local player only: seconds since the landing, and where the camera then was. */
	float LandedFor = 0.f;
	float LandedArm = 0.f;
	FVector LandedOffset = FVector::ZeroVector;
	/** Local player only: the stage the view was last turned for, whether it still is, where to, and how it was left. */
	EIronveilDropStage LookStage = EIronveilDropStage::None;
	bool bTurningLook = false;
	float LookTarget = 0.f;
	/** Where it turned before that, and how long ago it changed. */
	float LastLookTarget = 0.f;
	float LookTurnedFor = 0.f;
	FRotator LastLook = FRotator::ZeroRotator;
	/** Local player only: seconds the player has left the view alone, and whether it comes round after the canopy. */
	float LookLeftFor = 0.f;
	bool bLookFollows = false;
	/** Made aboard the plane. */
	UPROPERTY(Transient)
	TObjectPtr<UIronveilCanopyComponent> Canopy;
	/** What it is packed in, on the body until just after the landing. */
	UPROPERTY(Transient)
	TObjectPtr<UIronveilPackComponent> Pack;
	/** Local player only. */
	FIronveilLandingSpot LandingSpot;

	/** One for each of the body's materials that takes the team colour, and the colour they have now. */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInstanceDynamic>> BodyMaterials;

	/** The dark patch under the feet; none on a dedicated server. */
	UPROPERTY(Transient)
	TObjectPtr<UContactShadeComponent> ContactShade;
	FLinearColor UniformColor = FLinearColor::Transparent;

	/** The one of BodyMaterials with the hair and the skin, whose dyed part is no team's. */
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> HeadMaterial;

	/** The number the body's own look was picked by (FOwnLook); INDEX_NONE wears the character as designed. */
	int32 OwnLookNumber = INDEX_NONE;

	/** Local player only: which of the weapon's scope magnifications is in use. */
	int32 ScopeZoomIndex = 0;
	/** Local player only: the current shot kick (see AddFireKick). */
	float FireKick = 0.f;
	/** Local player only: the scope's field of view, where it goes, and how fast (degrees a second). */
	float ScopeFieldOfView = 0.f;
	float ScopeFieldOfViewTo = 0.f;
	float ScopeFieldOfViewSpeed = 0.f;
	/** Local player only: how much of the way out of a scope is left, 1 to 0, and the field of view it began with. */
	float ScopeLeaving = 0.f;
	float ScopeLeftFieldOfView = 0.f;
	/** Local player only: the cameras' height above the floor, easing toward the eyes' real height. */
	float ViewHeight = -1.f;
	/** Local player only: how far the picture is turned from the way the player looks (the drop's shake, a hair). Their aim is not. */
	FRotator ViewTilt = FRotator::ZeroRotator;
	/** Local player only: the height in the world the shoulder camera takes the feet to be at (see UpdateViewRise). */
	TOptional<float> ViewFeet;
	/** Local player only: where the body is in its clip over a wall (UIronveilAnimInstance::GetVaultTime). */
	float ViewVaultTime = 0.f;
	/** Local player only: how much longer the view gives with the knees after it (seconds). */
	float ViewLandedLeft = 0.f;
	/** Local player only: the camera over the player's own body. */
	FIronveilDeathView DeathView;
	bool bScopeViewApplied = false;
	/** The camera that looks along this player has been pushed so near that their body is left out of its picture. */
	bool bCameraInBody = false;
	bool bSightViewApplied = false;
	/** Local player only: 0 as the weapon starts to come up to the eye, 1 once it is there. */
	float SightRaise = 0.f;
	/** Local player only: how the weapon stirs before the eye. */
	FIronveilSightSway SightSway;
	FDelegateHandle BonesFinalizedHandle;
	/** Local player only: made the first time they aim over a sight. */
	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> HeadShadow;
	bool bDeathPlayed = false;

	/** Dead, and going down or lying by a clip. */
	struct FFall
	{
		FIronveilFallGround Ground;
		/** How long since, how long the clip takes, and from when to when the body turns to the ground's slope (seconds). */
		float Age = 0.f;
		float Lasts = 0.f;
		FVector2f Turns = FVector2f::ZeroVector;
		/** The height of the body's own base in the capsule: at the start, and lying on the ground. */
		double From = 0.0;
		double To = 0.0;
		/** Where it comes to rest; unset if its own weight will finish the fall. */
		TOptional<FIronveilDeathView::FLying> Rest;
	};
	TOptional<FFall> Fall;
};

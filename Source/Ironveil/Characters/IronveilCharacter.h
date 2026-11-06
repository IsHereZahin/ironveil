#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "IronveilCharacter.generated.h"

class AIronveilWeapon;
class UAnimInstance;
class UAnimMontage;
class UAnimSequenceBase;
class UArmorComponent;
class UCameraComponent;
class UCapsuleComponent;
class UDamageType;
class UEquipmentComponent;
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
	/** Starts using a carried healing item. The server checks it can be used and times it. */
	void StartHealing();
	/** Takes or swaps for the nearest pickup in reach; the server looks for it, so a client cannot name one. */
	void Interact();

	/** Firing, sprinting, reloading, switching and death interrupt healing. Decided on the server; predicted on the owner. */
	void InterruptHealing();
	bool IsHealing() const { return HealEndTime > 0.0; }
	/** 0 to 1 through the current use. */
	float GetHealingProgress() const;
	float GetInteractRange() const { return InteractRange; }

	bool IsAlive() const;

	/**
	 * The torso as a line from the hips to the top of the chest, along the body hitbox: where shot assistance bends
	 * shots toward. It follows the stance with the hitbox, and the server's lag-compensation rewind moves it too.
	 */
	void GetTorsoLine(FVector& OutLow, FVector& OutHigh) const;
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

	/** A weapon becomes the one in hand (its draw may still be under way). */
	void HandleWeaponEquipped(const AIronveilWeapon& Weapon);

	/** Cosmetic, the local player's view only: a shot's kick (1 = a full one) pushes the camera back a little and settles. */
	void AddFireKick(float Strength);

	/** Cosmetic: plays an upper-body montage, stretched to Duration seconds when given. */
	void PlayWeaponMontage(const TSoftObjectPtr<UAnimMontage>& Montage, float Duration = 0.f);

	/** Jumping while crouched stands up instead. */
	virtual void Jump() override;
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

private:
	/** Applies IsViewedInFirstPerson to the body and the held weapon on this machine. */
	void ApplyViewpoint();
	/** The local player's cameras: third person or scope, the scope's zoom, and the view height through crouching. */
	void UpdateLocalView(float DeltaSeconds);
	/** Hitboxes follow the stance. They are fixed shapes, so the server never needs to animate the body. */
	void ApplyHitboxStance();
	void HandleDeath(const FDamageResult& KillingBlow);
	void HandleDeathStateChanged(UHealthComponent* HealthComponent, bool bIsDead);
	void PlayDeath();
	/** Mannequin, team colour and starting animation. Skipped on a dedicated server, which draws nothing. */
	void ApplyAppearance();
	void SetAiming(bool bNewAiming);

	/** Server: checks the use is allowed and starts its timer. */
	void BeginHealing();
	void FinishHealing();
	TSubclassOf<UHealingDefinition> FindHealingItem() const;
	double GetServerTime() const;

	UFUNCTION(Server, Reliable)
	void ServerStartHealing();

	UFUNCTION(Server, Reliable)
	void ServerInterruptHealing();

	UFUNCTION(Server, Reliable)
	void ServerInteract();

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
	bool bScopeViewApplied = false;
	bool bDeathPlayed = false;
};

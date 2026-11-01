#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "IronveilCharacter.generated.h"

class UArmorComponent;
class UCameraComponent;
class UCapsuleComponent;
class UDamageType;
class UEquipmentComponent;
class UHealingDefinition;
class UHealthComponent;
class UIronveilCharacterMovementComponent;
class ULagCompensationComponent;
class USphereComponent;
class UStaticMeshComponent;
enum class EWeaponSlot : uint8;
struct FDamageResult;

/**
 * The one pawn class for humans and bots. It owns the body (camera, placeholder visuals, hitboxes) and exposes
 * *intents* (move, sprint, aim, fire, reload, switch weapon, heal, interact). Controllers decide when to call them;
 * components do the work.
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
	void StartAim();
	void StopAim();
	void StartFire();
	void StopFire();
	void Reload();
	void EquipWeaponSlot(EWeaponSlot Slot);
	void EquipNextWeapon();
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
	bool IsAiming() const { return bIsAiming; }
	bool IsSprinting() const;

	/** Server: mirrors the aim flag a remote player's saved moves carry (see UIronveilCharacterMovementComponent). */
	void SetAimingFromMovement(bool bNewAiming) { bIsAiming = bNewAiming; }

	UHealthComponent* GetHealth() const { return Health; }
	UArmorComponent* GetArmor() const { return Armor; }
	UEquipmentComponent* GetEquipment() const { return Equipment; }
	UCameraComponent* GetFirstPersonCamera() const { return FirstPersonCamera; }
	UIronveilCharacterMovementComponent* GetIronveilMovement() const;

	/**
	 * True when the player controlling this character on this machine looks out through its eyes: the body is hidden
	 * from them and the weapon shows in first person. Everyone else, spectators included, sees it from outside.
	 */
	bool IsViewedInFirstPerson() const { return IsLocallyControlled() && IsPlayerControlled(); }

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
	void HandleDeath(const FDamageResult& KillingBlow);
	void HandleDeathStateChanged(UHealthComponent* HealthComponent, bool bIsDead);
	void PlayDeath();
	void UpdateDeathPresentation();
	void ApplyTeamColor();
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

	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UCameraComponent> FirstPersonCamera;

	/** Parent of the placeholder body so it can be toppled as one piece on death. */
	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<USceneComponent> VisualRoot;

	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UStaticMeshComponent> BodyMesh;

	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UStaticMeshComponent> HeadMesh;

	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UStaticMeshComponent> VisorMesh;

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

	/** Server: past positions, so remote players' shots are judged against the hitboxes they saw. */
	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<ULagCompensationComponent> LagCompensation;

	UPROPERTY(EditDefaultsOnly, Category = "Camera", meta = (ClampMin = "30.0", ClampMax = "120.0"))
	float HipFieldOfView = 90.f;

	UPROPERTY(EditDefaultsOnly, Category = "Camera", meta = (ClampMin = "20.0", ClampMax = "120.0"))
	float AimFieldOfView = 65.f;

	UPROPERTY(EditDefaultsOnly, Category = "Camera", meta = (ClampMin = "0.0"))
	float FieldOfViewInterpSpeed = 14.f;

	/** How long a bot's body stays after death. Human bodies stay so the death view has something to show. */
	UPROPERTY(EditDefaultsOnly, Category = "Death", meta = (ClampMin = "0.0", Units = "s"))
	float BotCorpseLifeSpan = 8.f;

	/** How close a pickup must be for Interact; checked on the server. */
	UPROPERTY(EditDefaultsOnly, Category = "Items", meta = (ClampMin = "50.0", Units = "cm"))
	float InteractRange = 160.f;

	/** Set locally by the controlling machine; the server also learns it from saved moves and replicates it to others. */
	UPROPERTY(Replicated)
	bool bIsAiming = false;

	/** Server time the current healing use completes; 0 while not healing. */
	UPROPERTY(Replicated)
	double HealEndTime = 0.0;

	UPROPERTY(Replicated)
	float HealDuration = 0.f;

	/** Server: the item the current use will consume. */
	TSubclassOf<UHealingDefinition> HealingItem;
	FTimerHandle HealTimer;

	bool bDeathPlayed = false;
	bool bPlayingDeath = false;
	double DeathStartTime = 0.0;
	float DefaultCameraHeight = 0.f;
};

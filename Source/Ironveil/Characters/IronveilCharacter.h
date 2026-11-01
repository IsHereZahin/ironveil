#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "IronveilCharacter.generated.h"

class UCameraComponent;
class UCapsuleComponent;
class UDamageType;
class UEquipmentComponent;
class UHealthComponent;
class UIronveilCharacterMovementComponent;
class USphereComponent;
class UStaticMeshComponent;
struct FDamageResult;

/**
 * The one pawn class for humans and bots. It owns the body (camera, placeholder visuals, hitboxes) and exposes
 * *intents* (move, sprint, aim, fire, reload). Controllers decide when to call them; components do the work.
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

	bool IsAlive() const;
	bool IsAiming() const { return bIsAiming; }
	bool IsSprinting() const;

	UHealthComponent* GetHealth() const { return Health; }
	UEquipmentComponent* GetEquipment() const { return Equipment; }
	UCameraComponent* GetFirstPersonCamera() const { return FirstPersonCamera; }
	UIronveilCharacterMovementComponent* GetIronveilMovement() const;

	virtual void Tick(float DeltaSeconds) override;
	virtual void PossessedBy(AController* NewController) override;
	virtual void UnPossessed() override;
	virtual void OnRep_PlayerState() override;
	virtual void FellOutOfWorld(const UDamageType& DamageType) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

protected:
	virtual void BeginPlay() override;

private:
	void HandleDeath(const FDamageResult& KillingBlow);
	void UpdateDeathPresentation();
	void ApplyTeamColor();
	void SetAiming(bool bNewAiming);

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
	TObjectPtr<UEquipmentComponent> Equipment;

	UPROPERTY(EditDefaultsOnly, Category = "Camera", meta = (ClampMin = "30.0", ClampMax = "120.0"))
	float HipFieldOfView = 90.f;

	UPROPERTY(EditDefaultsOnly, Category = "Camera", meta = (ClampMin = "20.0", ClampMax = "120.0"))
	float AimFieldOfView = 65.f;

	UPROPERTY(EditDefaultsOnly, Category = "Camera", meta = (ClampMin = "0.0"))
	float FieldOfViewInterpSpeed = 14.f;

	/** How long a bot's body stays after death. Human bodies stay so the death view has something to show. */
	UPROPERTY(EditDefaultsOnly, Category = "Death", meta = (ClampMin = "0.0", Units = "s"))
	float BotCorpseLifeSpan = 8.f;

	/** Phase 2: set on the server from a predicted input and replicated so others see the aim pose and spread. */
	UPROPERTY(Replicated)
	bool bIsAiming = false;

	bool bPlayingDeath = false;
	double DeathStartTime = 0.0;
	float DefaultCameraHeight = 0.f;
};

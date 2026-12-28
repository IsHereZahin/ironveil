#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "ThrowComponent.generated.h"

class AIronveilCharacter;
class UAnimMontage;
class UInventoryComponent;
class UStaticMeshComponent;
class UThrowableDefinition;

/**
 * Throwing grenades: hold to aim, release to throw. On the controlling machine StartAim pulls the pin (the arm cocks
 * the grenade beside the head and the HUD draws the arc), and Release throws it. The server checks the throw (alive,
 * a grenade carried, not too soon, launched from the thrower's own shoulder), takes the grenade from the inventory
 * and launches it; the grenade then replicates itself (AIronveilGrenade).
 *
 * A weapon in the right hand stays there and the left hand throws; with the hands free the right hand throws. Other
 * machines see the aim and the throw from the replicated aiming flag and a multicast.
 */
UCLASS(ClassGroup = (Weapons), meta = (BlueprintSpawnableComponent))
class IRONVEIL_API UThrowComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UThrowComponent();

	void StartAim();
	void Release();
	void Cancel();

	bool IsAiming() const { return bAiming; }
	/** From the cock to the end of the throw: the throwing arm is busy (the left hand leaves the weapon's grip). */
	bool IsThrowPoseActive() const;

	/** The throwable chosen (or the first carried when none is), on the owning client and the server, and how many. */
	TSubclassOf<UThrowableDefinition> GetCarriedThrowable() const;
	int32 GetCarriedCount() const;

	/** Chooses which carried throwable the next throw uses (the bag's Ready, or cycling with a key). */
	void SelectThrowable(TSubclassOf<UThrowableDefinition> Throwable);
	/** The next kind carried after the one chosen, in the game's item order; null while no other kind is carried. */
	TSubclassOf<UThrowableDefinition> GetNextThrowable() const;
	/** Chooses that one, if there is one. */
	void SelectNextThrowable();

	/**
	 * Where a throw made now would leave the hand and how fast, for the carried throwable: from beside the throwing
	 * shoulder along the view, tilted up by its launch pitch. The HUD draws the arc from this.
	 */
	bool GetLaunch(FVector& OutStart, FVector& OutVelocity) const;
	/** The blast radius of the carried throwable, for the landing ring; 0 without one. */
	float GetBlastRadius() const;

	/** Seconds from the throw to the blast, for the predicted flight. */
	float GetFuseSeconds() const;
	/** The carried throwable bursts where it first lands (the arc then ends there). */
	bool BurstsOnImpact() const;

	/** What is in the hand to be thrown is left out of its own player's picture with the body. */
	void ApplyViewpoint(bool bHiddenFromOwner);

protected:
	virtual void BeginPlay() override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

private:
	AIronveilCharacter* GetCharacter() const;
	UInventoryComponent* GetInventory() const;
	bool IsLeftHandThrow() const;
	UAnimMontage* GetThrowMontage() const;
	void SetAiming(bool bNewAiming);
	/** Server: tells the other machines. */
	void ReplicateAiming(bool bNewAiming);
	/** Cosmetic, every machine but a dedicated server: the cocked arm and the grenade in the hand, or neither. */
	void ShowAim(bool bShown);
	void ShowThrow();
	void UpdateHeldGrenade(bool bShown);

	UFUNCTION(Server, Reliable)
	void ServerSetAiming(bool bNewAiming);

	UFUNCTION(Server, Reliable)
	void ServerSelectThrowable(TSubclassOf<UThrowableDefinition> Throwable);

	UFUNCTION(Server, Reliable)
	void ServerThrow(FVector_NetQuantize Start, FVector_NetQuantizeNormal Direction);

	UFUNCTION(NetMulticast, Unreliable)
	void MulticastThrown();

	UFUNCTION()
	void OnRep_AimingReplicated();

	/** Seen by the other machines; the owner knows its own aim already. */
	UPROPERTY(ReplicatedUsing = OnRep_AimingReplicated)
	bool bAimingReplicated = false;

	/** What is in the hand while aiming, for the machines that do not know the thrower's bag. */
	UPROPERTY(Replicated)
	TSubclassOf<UThrowableDefinition> AimedThrowable;

	/** The grenade shown in the throwing hand while aiming. */
	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> HeldGrenade;

	UPROPERTY(Transient)
	TObjectPtr<UAnimMontage> PlayingMontage;

	/** Shortest time between two throws (the server holds it). */
	UPROPERTY(EditDefaultsOnly, Category = "Throw", meta = (ClampMin = "0.0", Units = "s"))
	float ThrowCooldown = 1.f;

	/** How long the throw's arm movement lasts after release. */
	UPROPERTY(EditDefaultsOnly, Category = "Throw", meta = (ClampMin = "0.0", Units = "s"))
	float ThrowPoseSeconds = 0.55f;

	/** The kind chosen to throw next, on the owner and the server. */
	TSubclassOf<UThrowableDefinition> SelectedThrowable;

	bool bAiming = false;
	double ThrowPoseUntil = 0.0;
	double NextThrowTime = 0.0;
	/** The same on the thrower's own machine. */
	double NextReleaseTime = 0.0;
};

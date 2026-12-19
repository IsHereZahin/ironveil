#pragma once

#include "CoreMinimal.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "IronveilCharacterMovementComponent.generated.h"

class AIronveilMapInfo;

/**
 * Adds sprint, aim and prone speeds on top of the engine's predicted character movement.
 * bWantsToSprint / bIsAiming / bWantsToProne travel as compressed flags in FSavedMove_Ironveil, so the server replays
 * them with each move and corrections stay in sync. Prone is a deeper crouch: it keeps the crouched capsule and only
 * applies while crouched. In a map's water (AIronveilMapInfo) the character wades: slower, with no sprint and no
 * lying down. The water is part of the map, so the owner and the server agree on it without sending anything.
 *
 * Vaulting: a jump while running at a low wall, a fence or a window opening climbs over or through it instead. The
 * character rises beside it, tucks into the crouched capsule, passes over the top and drops on the far side (a custom
 * movement mode). Both the owner and the server find the same obstacle from the same move, so it needs no message of
 * its own; the saved moves carry its progress for replays.
 *
 * Speeds, acceleration, friction and the jump come from UIronveilMovementTuning (DefaultGame.ini). Development builds
 * log the local player's every move with ironveil.MoveLog 1, to measure the feel (see OnMovementUpdated).
 */
UCLASS()
class IRONVEIL_API UIronveilCharacterMovementComponent : public UCharacterMovementComponent
{
	GENERATED_BODY()

public:
	UIronveilCharacterMovementComponent();

	virtual float GetMaxSpeed() const override;
	/** Full acceleration in every stance but prone, which builds more gently. Never depends on the speed (see the cpp). */
	virtual float GetMaxAcceleration() const override;
	/** The engine's, then the sprint's build-up above run speed (SprintRampAcceleration). */
	virtual void CalcVelocity(float DeltaTime, float Friction, bool bFluid, float BrakingDeceleration) override;
	/** Stronger on the way down (FallGravityScale). A pure function of the move's own state, so replays match. */
	virtual float GetGravityZ() const override;
	virtual FNetworkPredictionData_Client* GetPredictionData_Client() const override;

	void SetWantsToSprint(bool bNewWantsToSprint) { bWantsToSprint = bNewWantsToSprint; }
	bool WantsToSprint() const { return bWantsToSprint; }
	bool IsSprinting() const;

	void SetAiming(bool bNewAiming) { bIsAiming = bNewAiming; }
	bool IsAiming() const { return bIsAiming; }

	void SetWantsToProne(bool bNewWantsToProne) { bWantsToProne = bNewWantsToProne; }
	bool WantsToProne() const { return bWantsToProne; }
	/** Lying down: wanting to, while crouched. */
	bool IsProne() const { return bWantsToProne && IsCrouching(); }

	/** On the ground with the feet under the map's water, deeper than WadingDepth. */
	bool IsWading() const;

	/**
	 * Facing something vaultable within reach (a low wall, a window): a jump now goes over or through it. Run on the
	 * owner for the HUD's vault icon; the jump finds the same obstacle the same way.
	 */
	bool CanVaultNow() const;

	/** Climbing over or through something (see the class comment). */
	bool IsVaulting() const;

	/** Where a vault goes and how far along it is, for saved moves. */
	struct FVaultState
	{
		FVector Start = FVector::ZeroVector;
		/** Risen beside the obstacle, high enough for the tucked body to pass over its top. */
		FVector Top = FVector::ZeroVector;
		/** Past the far side, where the character drops. */
		FVector End = FVector::ZeroVector;
		float Elapsed = 0.f;
		/** Tucked into the crouched capsule until the feet touch the ground again. */
		bool bTuck = false;
	};
	const FVaultState& GetVaultState() const { return Vault; }
	void SetVaultState(const FVaultState& State) { Vault = State; }

	/** How hard a landing was, from the height the character fell (see GetLandingTier). */
	enum class ELandingTier : uint8
	{
		Soft,
		Medium,
		Hard,
	};
	static ELandingTier GetLandingTier(float FallHeight);

	/** Development builds: ironveil.MoveLog is on, so movement and the body's pose log what they do. */
	static bool IsMoveLogOn();

	// The constructor fills these from UIronveilMovementTuning, with the engine's own speeds, accelerations and jump.
	UPROPERTY(EditDefaultsOnly, Category = "Ironveil Movement", meta = (ClampMin = "0.0", Units = "cm/s"))
	float SprintSpeed;

	UPROPERTY(EditDefaultsOnly, Category = "Ironveil Movement", meta = (ClampMin = "0.0", Units = "cm/s"))
	float AimWalkSpeed;

	/** Crawling, whether aiming or not. */
	UPROPERTY(EditDefaultsOnly, Category = "Ironveil Movement", meta = (ClampMin = "0.0", Units = "cm/s"))
	float ProneSpeed;

	/** From run speed up to sprint speed, at any frame rate (see CalcVelocity). */
	UPROPERTY(EditDefaultsOnly, Category = "Ironveil Movement", meta = (ClampMin = "1.0", Units = "cm/s^2"))
	float SprintRampAcceleration;

	UPROPERTY(EditDefaultsOnly, Category = "Ironveil Movement", meta = (ClampMin = "1.0", Units = "cm/s^2"))
	float ProneAcceleration;

	/** Gravity is scaled by this while falling downward. */
	UPROPERTY(EditDefaultsOnly, Category = "Ironveil Movement", meta = (ClampMin = "1.0", ClampMax = "3.0"))
	float FallGravityScale;

	/** Knocked down: a slow crawl on the elbows. */
	UPROPERTY(EditDefaultsOnly, Category = "Character Movement: Knockdown", meta = (ClampMin = "0", Units = "cm/s"))
	float KnockedCrawlSpeed = 70.f;

	/** Speeds are scaled by this in water (rivers are waist-deep, the beach's shallows knee-deep). */
	UPROPERTY(EditDefaultsOnly, Category = "Ironveil Movement", meta = (ClampMin = "0.1", ClampMax = "1.0"))
	float WadingSpeedScale = 0.5f;

	/** How far under the water the feet must be before it slows the character (puddle-deep edges do not). */
	UPROPERTY(EditDefaultsOnly, Category = "Ironveil Movement", meta = (ClampMin = "0.0", Units = "cm"))
	float WadingDepth = 30.f;

	/** What can be vaulted: its top this far above the feet (a knee-high wall up to a chest-high window sill). */
	UPROPERTY(EditDefaultsOnly, Category = "Ironveil Movement|Vault", meta = (ClampMin = "0.0", Units = "cm"))
	float VaultMinHeight = 40.f;

	UPROPERTY(EditDefaultsOnly, Category = "Ironveil Movement|Vault", meta = (ClampMin = "0.0", Units = "cm"))
	float VaultMaxHeight = 140.f;

	/** How far in front of the capsule the obstacle may be. */
	UPROPERTY(EditDefaultsOnly, Category = "Ironveil Movement|Vault", meta = (ClampMin = "0.0", Units = "cm"))
	float VaultReach = 80.f;

	/**
	 * Standing beside a window rather than square in front of it still offers the vault: the opening may be this far
	 * to either side, along the wall, and the vault slides the body across to it as it rises.
	 */
	UPROPERTY(EditDefaultsOnly, Category = "Ironveil Movement|Vault", meta = (ClampMin = "0.0", Units = "cm"))
	float VaultSideReach = 80.f;

	/** ...and the player may face the wall this far off square (degrees); the vault goes straight through it. */
	UPROPERTY(EditDefaultsOnly, Category = "Ironveil Movement|Vault", meta = (ClampMin = "0.0", ClampMax = "80.0", Units = "deg"))
	float VaultMaxAngle = 45.f;

	/** The tucked body passes this far over the obstacle's top. */
	UPROPERTY(EditDefaultsOnly, Category = "Ironveil Movement|Vault", meta = (ClampMin = "0.0", Units = "cm"))
	float VaultClearance = 12.f;

	UPROPERTY(EditDefaultsOnly, Category = "Ironveil Movement|Vault", meta = (ClampMin = "0.05", Units = "s"))
	float VaultRiseTime = 0.2f;

	UPROPERTY(EditDefaultsOnly, Category = "Ironveil Movement|Vault", meta = (ClampMin = "1.0", Units = "cm/s"))
	float VaultCrossSpeed = 430.f;

protected:
	virtual void UpdateFromCompressedFlags(uint8 Flags) override;
	virtual bool ClientUpdatePositionAfterServerUpdate() override;
	virtual void UpdateCharacterStateBeforeMovement(float DeltaSeconds) override;
	virtual bool DoJump(bool bReplayingMoves, float DeltaTime) override;
	virtual void PhysCustom(float DeltaTime, int32 Iterations) override;
	virtual bool CanCrouchInCurrentState() const override;
	virtual void OnMovementModeChanged(EMovementMode PreviousMovementMode, uint8 PreviousCustomMode) override;
	virtual void ProcessLanded(const FHitResult& Hit, float RemainingTime, int32 Iterations) override;
	virtual void OnMovementUpdated(float DeltaSeconds, const FVector& OldLocation, const FVector& OldVelocity) override;

private:
	/** Starts a vault if there is something to vault right in front; false leaves the jump a plain jump. */
	bool TryStartVault();
	/**
	 * The obstacle in front and the way over it, from the current position and facing: straight ahead, or (beside a
	 * window, or facing a wall at an angle) through the nearest opening along the wall within VaultSideReach.
	 */
	bool FindVault(FVector& OutTop, FVector& OutEnd) const;
	/** Whether a body at From can vault along Direction (level): over what it finds within reach, with room to pass. */
	bool ProbeVault(const FVector& From, const FVector& Direction, FVector& OutTop, FVector& OutEnd) const;
	void PhysVault(float DeltaTime);
	void EndVault();

	/** The speed for the stance (sprint, prone, aim, crouch or walk), before water slows it. */
	float GetStanceSpeed() const;

#if !UE_BUILD_SHIPPING
	/** The local player's own moves, not a replay after a correction and not a bot's: what ironveil.MoveLog records. */
	bool ShouldLogMove() const;
	/** One line per move (see the cpp for its fields). */
	void LogMove() const;
#endif

	bool bWantsToSprint = false;
	bool bIsAiming = false;
	bool bWantsToProne = false;

	FVaultState Vault;

	/**
	 * The highest the body (the capsule's centre) has been since it left the ground: a fall's height is measured from
	 * here to where it lands, so it does not depend on the frame rate, and a mid-air crouch does not move it.
	 */
	float FallTopZ = 0.f;

	/** The map's info, looked up once (its water level). */
	mutable TWeakObjectPtr<const AIronveilMapInfo> MapInfo;
	mutable bool bMapInfoLookedUp = false;
};

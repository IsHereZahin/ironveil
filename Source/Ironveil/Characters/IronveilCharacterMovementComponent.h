#pragma once

#include "CoreMinimal.h"
#include "Drop/IronveilDeparture.h"
#include "Drop/IronveilDropStage.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "IronveilCharacterMovementComponent.generated.h"

class AIronveilMapInfo;

/**
 * Adds sprint, aim, firing and prone speeds on top of the engine's predicted character movement.
 * bWantsToSprint / bIsAiming / bWantsToProne / bIsFiring travel as compressed flags in FSavedMove_Ironveil, so the server replays
 * them with each move and corrections stay in sync. Prone is a deeper crouch: it keeps the crouched capsule and only
 * applies while crouched. In a map's water (AIronveilMapInfo) the character wades: slower, with no sprint and no
 * lying down. The water is part of the map, so the owner and the server agree on it without sending anything.
 *
 * Vaulting: a jump while running at a low wall, a fence or a window opening climbs over or through it instead. Tucked
 * into the crouched capsule, the character rises while it runs on, passes over the top without stopping and is put down
 * on the far side, still running (a custom movement mode). Both the owner and the server find the same obstacle from the same move, so it needs no message of
 * its own; the saved moves carry its progress for replays.
 *
 * The jump from the plane (IronveilCharacterMovementDrop.cpp) is three more custom modes: aboard, where the body rides
 * the match's flight, free fall and canopy. The jump button leaves the plane, takes the body down and opens the canopy.
 * A fourth, boarding, comes before them: from the bunker's apron into a seat, all of it by the clock (IronveilDeparture).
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
	/** After the frame's move (and the smoothing of another machine's player), turns the drawn body to suit it. */
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	void SetWantsToSprint(bool bNewWantsToSprint) { bWantsToSprint = bNewWantsToSprint; }
	bool WantsToSprint() const { return bWantsToSprint; }
	bool IsSprinting() const;

	void SetAiming(bool bNewAiming) { bIsAiming = bNewAiming; }
	bool IsAiming() const { return bIsAiming; }

	/** Firing, or just after a shot: slowed to FireWalkSpeed. The owner's machine knows it by the shots, the server by the moves. */
	void SetFiring(bool bNewFiring) { bIsFiring = bNewFiring; }
	bool IsFiring() const { return bIsFiring; }
	/**
	 * Server: a remote player's shot was accepted. An honest machine sends a move that says it is firing between any two of
	 * its shots, whatever its connection; one that never does would run on at full speed, and is slowed here instead.
	 */
	void NoteShotSeen() { ++SilentShots; }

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

	/**
	 * The player pressed jump: the next move jumps, or vaults. The press is kept a moment, so a tap shorter than a frame and
	 * one just before the feet touch the ground both count. For the machine that controls the body.
	 */
	void AskToJump() { JumpAskLeft = JumpAskSeconds; }

	/** Climbing over or through something (see the class comment). */
	bool IsVaulting() const;

	/** Where a vault goes, worked out as it begins, and how far along it is, for saved moves. */
	struct FVaultState
	{
		/** The feet as it began. */
		FVector From = FVector::ZeroVector;
		/** From there to straight in front of the opening, made up on the way up. */
		FVector Aside = FVector::ZeroVector;
		/** Level, straight over. */
		FVector Way = FVector::ForwardVector;
		/** On the top, where the left palm goes; zero for none. */
		FVector Palm = FVector::ZeroVector;
		/** How far the feet go up to pass over the top. */
		float Rise = 0.f;
		/** Along the way: the near face, the far one, and where the body is clear of that. */
		float Face = 0.f;
		float Back = 0.f;
		float Past = 0.f;
		/** How much further off a face that is not square to the way keeps a round body (1 for square). */
		float Slant = 1.f;
		float Elapsed = 0.f;
		/** How far along the way the body was once it had risen. */
		float RisenAt = 0.f;
		/** When it started down (as Elapsed; below zero: not yet), and how far below the top the ground is where it comes down (0: too far for a step). */
		float DownAt = -1.f;
		float Fall = 0.f;
		/** Tucked into the crouched capsule until the feet touch the ground again. */
		bool bTuck = false;
	};
	const FVaultState& GetVaultState() const { return Vault; }
	void SetVaultState(const FVaultState& State) { Vault = State; }
	/** 0 to 1 while the body rises, 1 to 2 while it passes over the top, 2 to 3 on the way down. */
	float GetVaultProgress() const;
	/** From the top of what it goes over the body is down in this long (seconds), faster than it would fall. */
	static constexpr float VaultDownSeconds = 0.18f;
	/** Vaulting, or coming down from it: until the feet are on the ground again. */
	bool IsGoingOver() const { return bGoingOver; }
	/** In the crouched capsule only to go over something: the player did not crouch, and nothing keeps him from standing. */
	bool IsTucked() const;
	/** Told to stand up, the body found no room over it. It tries again with every move, so it rises by itself further on. */
	bool LacksRoomToStand() const { return bLacksRoomToStand; }

	/** Where this body is on its way down from the plane; None on its feet. */
	EIronveilDropStage GetDropStage() const;
	/** Puts the body in the plane, wherever it is. The server's and the owner's machines both do it. */
	void BoardPlane();
	/** Sends the body to its seat (AIronveilCharacter::GetBoarder), from wherever it stands. Both machines do it. */
	void GoAboard();
	/** On the way to the seat, or in it: where the body now is. */
	const FIronveilBoarderPose& GetBoardingPose() const { return BoardingPose; }
	/** Aboard with the door open: a jump now leaves the plane. */
	bool MayJumpFromPlane() const;
	/** Nobody steers this body: it is to leave by the ramp's left (-1) or right (1) edge, not down its middle as players do. */
	void LeaveBySide(float Side) { RampSide = Side; }
	float GetRampSide() const { return RampSide; }
	/** How long before this server time the body went out of the plane, by the place it did; far back if it has not. */
	double GetSecondsOut(double ServerTime) const;
	/** From the feet to whatever is straight below: ground, a roof, a tree's trunk. NothingBelow past the land's edge. */
	float GetHeightAboveGround() const;
	/** Where nothing is found below, the ground counts as this far down (cm): high enough that nothing opens. */
	static constexpr float NothingBelow = 100000.f;
	/** Coming down, the player steers out over the land's edge, where the wind holds the body back. */
	bool IsSteeringOverBorder() const;
	/** The land a body may come down on, in world X and Y (cm); an invalid box without a map. */
	FBox2D GetLand() const;
	/** In the air the jump button is held, not only pressed: it stays down until the player lets go of it. */
	bool IsJumpHeldInDrop() const;

	/** What the way down needs besides the engine's own state, for saved moves. */
	struct FDropState
	{
		/** Where the body went out of the door. */
		FVector LeftAt = FVector::ZeroVector;
		/** The button, as the last move had it, whether that press has done its work (jumped, opened), and whether it was one that only dives. */
		bool bHeld = false;
		bool bSpent = false;
		bool bOnlyDives = false;
	};
	const FDropState& GetDropState() const { return Drop; }
	/**
	 * The jump button now held is one that only takes the body down, never opens the canopy: the touch layer has a button for
	 * each. A key does both, and says so by leaving this off. Sent to the server with every move.
	 */
	void SetOnlyDives(bool bInOnlyDives) { bOnlyDives = bInOnlyDives; }
	bool IsOnlyDiving() const { return bOnlyDives; }
	/** The player's stick in the world, 0 to 1 far out. */
	FVector2D GetDropStick() const;
	void SetDropState(const FDropState& State) { Drop = State; }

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

	/** Standing, while firing from the hip and just after. */
	UPROPERTY(EditDefaultsOnly, Category = "Ironveil Movement", meta = (ClampMin = "0.0", Units = "cm/s"))
	float FireWalkSpeed;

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

	/** ...and this much farther for each cm/s toward it: the body is up by the time a run has taken it there, and a jump a step early is still the vault that was meant. */
	UPROPERTY(EditDefaultsOnly, Category = "Ironveil Movement|Vault", meta = (ClampMin = "0.0", Units = "s"))
	float VaultReachPerSpeed = 0.1f;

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

	/** Up onto the top: this long, and longer the higher it is. */
	UPROPERTY(EditDefaultsOnly, Category = "Ironveil Movement|Vault", meta = (ClampMin = "0.05", Units = "s"))
	float VaultRiseTime = 0.1f;

	UPROPERTY(EditDefaultsOnly, Category = "Ironveil Movement|Vault", meta = (ClampMin = "0.0"))
	float VaultRiseTimePerCm = 0.0009f;

	/** The speed over the ground, from the first moment to the far side. */
	UPROPERTY(EditDefaultsOnly, Category = "Ironveil Movement|Vault", meta = (ClampMin = "1.0", Units = "cm/s"))
	float VaultSpeed = 600.f;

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
	/** The custom movement modes. */
	static constexpr uint8 CustomMoveVault = 1;
	static constexpr uint8 CustomMoveAboard = 2;
	static constexpr uint8 CustomMoveFreeFall = 3;
	static constexpr uint8 CustomMoveCanopy = 4;
	static constexpr uint8 CustomMoveBoarding = 5;

	/** Out of the door, if it is open. The server takes where the player's own machine had the plane, within reason. */
	bool LeavePlane(bool bReplayingMoves, float DeltaTime);
	/** The player's own machine: whoever is still aboard when the door shuts jumps, as if they had pressed the button. */
	void JumpWhenDoorShuts();
	void PhysAboard(float DeltaTime);
	void PhysBoarding();
	/** The server, for a player on another machine: to their seat between two of their moves too, and down from the plane when no move comes. */
	void CarryRemotePlayer(float DeltaTime);
	void PhysDrop(float DeltaTime, int32 Iterations);
	/** Under the canopy and near the ground: aside from what is too steep to stand on, the closer the faster (cm/s). */
	FVector GetSpeedOffSteeps() const;

	/** Hands a jump asked for (AskToJump) to the engine as soon as the body stands on something to jump from. */
	void TakeAskedJump(float DeltaTime);
	/** Starts a vault if there is something to vault right in front; false leaves the jump a plain jump. */
	bool TryStartVault();
	/**
	 * The obstacle in front and the way over it, from the current position and facing: straight ahead, or (beside a
	 * window, or facing a wall at an angle) through the nearest opening along the wall within VaultSideReach.
	 */
	bool FindVault(FVaultState& Out) const;
	/** Whether a body at From can vault along Direction (level): over what it finds within reach, with room to pass. */
	bool ProbeVault(const FVector& From, const FVector& Direction, FVaultState& Out) const;
	/** What stands in front of these feet between knee and chest, also where a fence is open between its rails. */
	bool FindVaultWall(const FVector& Feet, const FVector& Forward, float Reach, FHitResult& Out) const;

	/** VaultReach at the speed the body now goes toward Forward. */
	float GetVaultReach(const FVector& Forward) const;
	void PhysVault(float DeltaTime, int32 Iterations);
	/** Lets the body fall from here, on over the far side: DownSpeed (cm/s) it already has. */
	void EndVault(float DownSpeed);
	/** Along the way: a run's, faster over something deep, and past the far edge slowing down already unless the stick is held. */
	float GetVaultOnSpeed(float Along) const;
	/** From the top down to the ground where the body will be by then; 0 for a real drop. */
	float FindVaultFall() const;
	float GetVaultRiseSeconds() const { return VaultRiseTime + VaultRiseTimePerCm * Vault.Rise; }
	/** How far along its way the vault starts down: from the far face on, but not before the body has had time to pass over. */
	float GetVaultTurn() const;
	/** How far below the top the feet are to be by now, so far along. */
	float GetVaultDrop(float Along) const;

	/** The speed for the stance (sprint, prone, aim, firing, crouch or walk), before water slows it. */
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
	bool bOnlyDives = false;
	bool bLacksRoomToStand = false;
	bool bIsFiring = false;
	/** Server: a remote player's shots since their last move that said it was firing. */
	int32 SilentShots = 0;

	/** How long a press on jump waits for the ground. */
	static constexpr float JumpAskSeconds = 0.15f;
	float JumpAskLeft = 0.f;

	FVaultState Vault;
	bool bGoingOver = false;
	FDropState Drop;
	float RampSide = 0.f;
	FIronveilBoarderPose BoardingPose;
	/** World seconds at which this machine sent the body to its seat, and how far it then stood from where it should. */
	double BoardingSince = 0.0;
	TOptional<FVector> BoardingOffset;

	/**
	 * The highest the body (the capsule's centre) has been since it left the ground: a fall's height is measured from
	 * here to where it lands, so it does not depend on the frame rate, and a mid-air crouch does not move it.
	 */
	float FallTopZ = 0.f;

	/** The map's info, looked up once (its water level, its borders). */
	const AIronveilMapInfo* GetMapInfo() const;
	mutable TWeakObjectPtr<const AIronveilMapInfo> MapInfo;
	mutable bool bMapInfoLookedUp = false;
};
